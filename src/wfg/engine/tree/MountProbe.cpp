/*
    This file is part of Go.dot — https://github.com/pob31/go.dot

    Copyright (C) 2026 Pierre-Olivier Boulant

    Go.dot is free software: you can redistribute it and/or modify it under the
    terms of the GNU General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later
    version. Go.dot is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
    or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
    (LICENSE, at the repository root) for more details.

    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include <wfg/engine/tree/MountProbe.h>

#include <wfg/engine/Engine.h>
#include <wfg/engine/oscquery/OscQueryClient.h>
#include <wfg/engine/pair/Hold.h>

#include <algorithm>
#include <chrono>
#include <utility>
#include <vector>

namespace wfg::tree
{
    MountProbe::~MountProbe()
    {
        stop();
    }

    bool MountProbe::start()
    {
        if (running.load (std::memory_order_relaxed))
            return false;

        stopping.store (false, std::memory_order_relaxed);
        running.store (true, std::memory_order_relaxed);

        thread = std::thread ([this] { run(); });
        return true;
    }

    void MountProbe::stop()
    {
        if (! running.load (std::memory_order_relaxed))
            return;

        /*  Raised UNDER THE LOCK (PR 5.7, found while copying this shape into
            `MediaAnalyser`). `run` tests the flag holding the lock and lets go
            of it only by going to sleep, so a flag raised under the same lock
            is either seen by that test or raised after the sleep began, when
            the notify wakes it. Raised without the lock it could land between
            the test and the sleep, the notify would find nobody waiting, and
            the join below would wait for ever - a Ctrl-C that never returns,
            once in a long while. */
        {
            const std::lock_guard<std::mutex> lock { guard };
            stopping.store (true, std::memory_order_relaxed);
        }

        wake.notify_all();

        if (thread.joinable())
            thread.join();

        running.store (false, std::memory_order_relaxed);

        const std::lock_guard<std::mutex> lock { guard };
        queued.clear();
        inFlight.clear();
    }

    //==============================================================================
    std::string MountProbe::keyOf (const Question& question)
    {
        return (question.observation ? "o " : "v ") + question.address;
    }

    bool MountProbe::ask (const Question& question)
    {
        if (question.host.empty() || question.queryPort <= 0 || question.address.empty())
            return false;

        //  A held machine asks its devices nothing (RD.1, AGG).
        if (pair::isHeld (hold))
            return false;

        {
            const std::lock_guard<std::mutex> lock { guard };

            /*  ONE QUESTION PER ADDRESS. The Runner asks again on every tick a
                verified cue is waiting, which is fifty times a second; a queue
                that accepted all of them would spend the rest of the show
                answering the first second. */
            if (! inFlight.insert (keyOf (question)).second)
                return false;

            unanswered.erase (keyOf (question));

            /*  A VERIFY BEFORE ANY OBSERVATION (audit 2026-12-26, B51): the first
                holds a list up and has five seconds, the second is asked by the
                dozen after every GO - and one device away, two seconds a
                question, used up the patience of a cue on another. */
            if (question.observation)
                queued.push_back (question);
            else
                queued.insert (std::find_if (queued.begin(), queued.end(),
                                             [] (const Question& waiting) { return waiting.observation; }), question);
        }

        wake.notify_one();
        return true;
    }

    bool MountProbe::wentUnanswered (const Question& question) const
    {
        const std::lock_guard<std::mutex> lock { guard };
        return unanswered.contains (keyOf (question));
    }

    std::size_t MountProbe::outstanding() const
    {
        const std::lock_guard<std::mutex> lock { guard };
        return inFlight.size();
    }

    //==============================================================================
    void MountProbe::run()
    {
        for (;;)
        {
            Question question;

            {
                std::unique_lock<std::mutex> lock { guard };

                wake.wait (lock, [this] { return stopping.load (std::memory_order_relaxed)
                                                 || ! queued.empty(); });

                if (stopping.load (std::memory_order_relaxed))
                    return;

                /*  PAST A DEVICE THAT HAS JUST SAID NOTHING, while another's waits
                    (audit 2026-12-27, osc-8): two seconds for each message of a cue
                    to a desk that is off were a healthy desk's whole patience.
                    Among the verifies, or among the observations: never one of the
                    second ahead of one of the first. */
                const auto now = std::chrono::steady_clock::now();
                auto next = queued.begin();

                for (auto at = queued.begin(); at != queued.end() && at->observation == queued.front().observation; ++at)
                    if (const auto quiet = silentUntil.find (at->mountId); quiet == silentUntil.end() || quiet->second <= now)
                    {
                        next = at;
                        break;
                    }

                question = *next;
                queued.erase (next);
            }

            /*  OUTSIDE THE LOCK, because this is the part that takes seconds.
                Holding it here would make `ask` - which runs on the tick thread
                - block behind a device that has gone away, which is the whole
                thing this class exists to prevent. */
            const auto asked = std::chrono::steady_clock::now();
            const auto patience = timeoutMs.load (std::memory_order_relaxed);
            const auto value = oscquery::OscQueryClient::readValue (
                                 question.host, question.queryPort, question.address,
                                 question.typeTag, patience);

            //  Silent is having said nothing for as long as it is given; one that says at once it has no such value is there.
            const auto silent = ! value.has_value()
                                  && std::chrono::steady_clock::now() - asked >= std::chrono::milliseconds (patience / 2);

            {
                const std::lock_guard<std::mutex> lock { guard };
                inFlight.erase (keyOf (question));

                //  A verify's alone: nobody waits for one observation, and they are as many as the show has addresses.
                if (! question.observation && (! value.has_value() || value->empty()))
                    unanswered.insert (keyOf (question));

                if (silent)
                    silentUntil[question.mountId] = std::chrono::steady_clock::now() + std::chrono::seconds (10);
                else
                    silentUntil.erase (question.mountId);

                /*  AND THE REST OF A SILENT DEVICE'S SWEEP IS LET GO (B51): it has
                    just said, by saying nothing for two seconds, what each of
                    the others would. The next GO asks again. */
                if (question.observation && silent)
                    for (auto at = queued.begin(); at != queued.end();)
                    {
                        if (! at->observation || at->mountId != question.mountId)
                        {
                            ++at;
                            continue;
                        }

                        inFlight.erase (keyOf (*at));
                        at = queued.erase (at);
                    }
            }

            /*  NOTHING IS SUBMITTED WHEN NOTHING ANSWERED, and that is
                deliberate rather than a gap. A device that did not reply has not
                told us anything, and a log record saying so would be a record of
                the network rather than of the show - §3.15 keeps those out. What
                a silence means is the CUE's business: it waits, and its own
                timeout is what turns silence into a failure with a reason.

                A reply that arrived is a state transition and goes in the log,
                whether or not it is the value anybody hoped for. */
            if (! value.has_value() || value->empty())
                continue;

            if (engine == nullptr)
                continue;

            /*  THE SAME RECORD FOR BOTH, WITH A FLAG. An observation is the
                same fact - "the target says this node holds that" - reached for
                a different reason, and a second command name would have meant
                two handlers, two replay paths and two ways for the table to
                learn the same thing. The trailing argument says which store it
                lands in, and is absent for a verify so that every log written
                before this existed still replays. */
            std::vector<osc::Value> args { osc::Value::string (question.mountId),
                                           osc::Value::string (question.address),
                                           value->front() };

            /*  A NODE OF SEVERAL ARGUMENTS ANSWERS SEVERAL (namespace draft §45),
                and the rest follow the two trailing flags, which must then be
                spelled: a verify says it is not an observation, and a count of
                -1 says it carries none. After them rather than after the first
                value, so every log written before this replays as it was. */
            const auto more = value->size() > 1;

            if (question.observation || more)
            {
                args.push_back (osc::Value::boolean (question.observation));

                /*  AND THE WRITES IT WAS ASKED AFTER (OU), so the handler can
                    tell an answer from before Go.dot's last write here - asked
                    a tick before it, answered a tick after - from one since. */
                if (question.observation && question.writesWhenAsked >= 0)
                    args.push_back (osc::Value::int64 (question.writesWhenAsked));
                else if (more)
                    args.push_back (osc::Value::int64 (-1));
            }

            if (more)
                args.insert (args.end(), value->begin() + 1, value->end());

            engine->submit ("mount:" + question.mountId, "mount.readback", std::move (args));
        }
    }
}

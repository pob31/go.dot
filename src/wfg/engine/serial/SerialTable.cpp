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

#include <wfg/engine/serial/SerialTable.h>

#include <wfg/engine/serial/Angles.h>

#include <wfg/engine/mqtt/Packet.h>

#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/pair/Hold.h>

#include <algorithm>
#include <deque>

namespace wfg::serial
{
    namespace
    {
        constexpr std::size_t maxLine = 4096;
        constexpr std::size_t maxWaiting = 512;
        constexpr auto firstPause = std::chrono::milliseconds (500);
        constexpr auto longestPause = std::chrono::milliseconds (8000);
        constexpr auto readWait = std::chrono::milliseconds (10);

        /*  The framings that carry packets rather than lines (PC.11; DP.6). */
        bool readsPackets (const std::string& framing) noexcept
        {
            return framing == "slip" || framing == "length" || framing == "raw" || framing == "mqtt";
        }

        /*  What ends a line sent: a new line, or nothing under `angles`, whose
            frames end at their `>` (§124, BER), nor after a greeting on a link
            of packets - a Sennheiser receiver's subscription, a datagram whole
            (BES). */
        std::string lineEnd (const std::string& framing)
        {
            return framing == "angles" || readsPackets (framing) ? std::string {} : std::string ("\n");
        }

        /*  One packet as the port's framing puts it on the wire: SLIP's
            frame, a four-byte big-endian size and the bytes (OSC 1.0 over a
            stream), or the bytes themselves. */
        std::string framed (const std::string& framing, const std::vector<std::uint8_t>& packet)
        {
            if (framing == "slip")
                return slip::encode (packet);

            std::string out;

            if (framing == "length")
            {
                const auto size = static_cast<std::uint32_t> (packet.size());
                out.push_back (static_cast<char> ((size >> 24) & 0xFFu));
                out.push_back (static_cast<char> ((size >> 16) & 0xFFu));
                out.push_back (static_cast<char> ((size >> 8) & 0xFFu));
                out.push_back (static_cast<char> (size & 0xFFu));
            }

            out.append (reinterpret_cast<const char*> (packet.data()), packet.size());
            return out;
        }
    }

    struct SerialTable::Worker
    {
        Wanted wanted;
        Opener opener;
        std::atomic<bool> rx { true };
        std::atomic<bool> tx { true };
        std::atomic<bool> stopping { false };
        std::atomic<bool> finished { false };
        std::atomic<bool> reopenAsked { false };

        mutable std::mutex lock;
        std::condition_variable woken;
        std::deque<std::string> lines;      // read, waiting for the tick
        std::deque<std::vector<std::uint8_t>> packets;   // the same, on a SLIP port
        slip::Decoder decoder;
        AngleCutter angles;
        std::deque<std::string> outgoing;   // handed, waiting for the port
        PortState state;
        bool open = false;
        std::string partial;

        //  How much of a packet too large to keep is still to arrive, and be let go by (AG12).
        std::size_t skipping = 0;

        std::thread thread;

        void run()
        {
            auto pause = firstPause;
            std::unique_ptr<Link> link;

            while (! stopping)
            {
                if (link == nullptr)
                {
                    setState ("opening", {});
                    std::string problem;
                    link = opener (wanted.path, wanted.baud, problem);
                    if (link == nullptr)
                    {
                        setState ("retrying", problem.empty() ? std::string ("it would not open") : problem);
                        waitFor (pause);
                        pause = std::min (pause * 2, longestPause);
                        continue;
                    }
                    pause = firstPause;
                    {
                        const std::lock_guard<std::mutex> held (lock);
                        partial.clear();
                        skipping = 0;
                        decoder = slip::Decoder {};
                        angles = AngleCutter {};
                        outgoing.clear();
                        open = true;
                        ++state.openings;

                        /*  THE GREETING FIRST (DP.8), before anything the tick
                            hands over: a console that wants a login before it
                            listens gets it on every opening, when tx is on. */
                        if (! wanted.greeting.empty() && tx)
                            outgoing.push_back (wanted.greeting + lineEnd (wanted.framing));
                    }
                    setState ("open", {});
                }

                const auto got = link->read (readWait);
                bool failed = ! got.has_value();

                /*  ASKED TO OPEN AGAIN (MQ.3): the far end is there as far as
                    the socket knows and gone as far as its protocol does. */
                if (reopenAsked.exchange (false))
                    failed = true;

                if (got.has_value() && ! got->empty() && rx)
                    heard (*got);

                if (! failed)
                {
                    std::deque<std::string> toSend;
                    {
                        const std::lock_guard<std::mutex> held (lock);
                        toSend.swap (outgoing);
                    }
                    for (const auto& line : toSend)
                        if (! link->write (line))
                        {
                            failed = true;
                            break;
                        }
                }

                if (failed)
                {
                    const auto why = link->problem();
                    link.reset();
                    {
                        const std::lock_guard<std::mutex> held (lock);
                        open = false;
                    }
                    setState ("retrying", why.empty() ? std::string ("the port went away") : why);
                    waitFor (pause);
                    pause = std::min (pause * 2, longestPause);
                }
            }

            link.reset();
            {
                const std::lock_guard<std::mutex> held (lock);
                open = false;
            }
            setState ("closed", {});
            finished = true;
        }

        void keep (std::vector<std::uint8_t> packet)
        {
            if (packets.size() < maxWaiting)
                packets.push_back (std::move (packet));
            else
                ++state.dropped;
        }

        /*  A STREAM CUT BY LENGTH (DP.6): four bytes of size, big-endian, then
            the packet; `partial` holds what has arrived of the next one. A
            size that cannot be a packet - nought, or more than a frame - means
            the stream is out of step with its framing, which no amount of
            reading mends: what is held is dropped and counted once, and the
            next bytes are read as a fresh start. */
        void heardByLength (const std::string& bytes)
        {
            partial.append (bytes);

            while (partial.size() >= 4)
            {
                const auto byteAt = [this] (std::size_t at)
                {
                    return static_cast<std::uint32_t> (static_cast<std::uint8_t> (partial[at]));
                };
                const auto size = static_cast<std::size_t> ((byteAt (0) << 24) | (byteAt (1) << 16)
                                                            | (byteAt (2) << 8) | byteAt (3));

                if (size == 0 || size > slip::largestFrame)
                {
                    partial.clear();
                    ++state.dropped;
                    return;
                }

                if (partial.size() < 4 + size)
                    return;

                keep (std::vector<std::uint8_t> (partial.begin() + 4,
                                                 partial.begin() + static_cast<std::ptrdiff_t> (4 + size)));
                partial.erase (0, 4 + size);
            }
        }

        /*  A STREAM CUT BY MQTT'S OWN LENGTH (namespace draft §67, ANE; MQ.3):
            each packet says how long it is in its fixed header, and the
            codec reads that; a length that cannot be one means the stream
            is out of step, which no reading mends - dropped, counted, and
            the next bytes read as a fresh start, as `length` does. */
        void heardByMqtt (const std::string& bytes)
        {
            /*  THE REST OF A PACKET TOO LARGE TO KEEP IS PASSED OVER, NOT READ
                (audit 2026-12-24, AG12; namespace draft §184). One over 64 KB
                was dropped by throwing away what had arrived of it - and the
                rest of it, still on its way, was then read as the start of a
                packet. It is not one, so the stream was out of step with
                itself until the broker gave the connection up, some thirty
                seconds a time; and a RETAINED message that size did it at
                every connection. Its header says exactly how long it is, so
                exactly that much is let go by, wherever the reads cut it. */
            if (skipping > 0)
            {
                const auto gone = std::min (skipping, bytes.size());
                skipping -= gone;
                partial.append (bytes, gone, std::string::npos);
            }
            else
            {
                partial.append (bytes);
            }

            for (;;)
            {
                std::string problem;
                const auto whole = mqtt::frameLength (reinterpret_cast<const std::uint8_t*> (partial.data()),
                                                      partial.size(), problem);
                if (! problem.empty())
                {
                    partial.clear();
                    ++state.dropped;
                    return;
                }

                if (whole > slip::largestFrame)
                {
                    ++state.dropped;

                    if (partial.size() >= whole)
                    {
                        partial.erase (0, whole);
                        continue;
                    }

                    skipping = whole - partial.size();
                    partial.clear();
                    return;
                }
                if (whole == 0 || partial.size() < whole)
                    return;

                keep (std::vector<std::uint8_t> (partial.begin(), partial.begin() + static_cast<std::ptrdiff_t> (whole)));
                partial.erase (0, whole);
            }
        }

        void heard (const std::string& bytes)
        {
            const std::lock_guard<std::mutex> held (lock);

            if (wanted.framing == "slip")
            {
                for (auto& packet : decoder.feed (bytes))
                    keep (std::move (packet));
                return;
            }

            if (wanted.framing == "length")
            {
                heardByLength (bytes);
                return;
            }

            if (wanted.framing == "raw")
            {
                keep (std::vector<std::uint8_t> (bytes.begin(), bytes.end()));
                return;
            }

            if (wanted.framing == "mqtt")
            {
                heardByMqtt (bytes);
                return;
            }

            /*  A SHURE RECEIVER'S FRAMES (§124, BER), each a line. */
            if (wanted.framing == "angles")
            {
                const auto droppedBefore = angles.dropped;

                for (auto& frame : angles.feed (bytes, maxLine))
                {
                    if (lines.size() < maxWaiting)
                        lines.push_back (std::move (frame));
                    else
                        ++state.dropped;
                }

                state.dropped += angles.dropped - droppedBefore;
                return;
            }

            for (const char c : bytes)
            {
                if (c == '\n' || partial.size() >= maxLine)
                {
                    if (! partial.empty() && partial.back() == '\r')
                        partial.pop_back();
                    if (lines.size() < maxWaiting)
                        lines.push_back (partial);
                    else
                        ++state.dropped;
                    partial.clear();
                    if (c == '\n')
                        continue;
                }
                partial.push_back (c);
            }
        }

        void setState (const char* now, std::string problem)
        {
            const std::lock_guard<std::mutex> held (lock);
            state.state = now;
            state.problem = std::move (problem);
        }

        void waitFor (std::chrono::milliseconds pause)
        {
            std::unique_lock<std::mutex> held (lock);
            woken.wait_for (held, pause, [this] { return stopping.load(); });
        }

        void stop()
        {
            {
                const std::lock_guard<std::mutex> held (lock);
                stopping = true;
            }
            woken.notify_all();
        }
    };

    SerialTable::SerialTable (Opener openerToUse) : opener (std::move (openerToUse)) {}

    SerialTable::~SerialTable()
    {
        for (auto& [id, worker] : workers)
            worker->stop();
        for (auto& worker : retired)
            worker->stop();
        for (auto& [id, worker] : workers)
            if (worker->thread.joinable())
                worker->thread.join();
        for (auto& worker : retired)
            if (worker->thread.joinable())
                worker->thread.join();
    }

    void SerialTable::retire (std::shared_ptr<Worker> worker)
    {
        worker->stop();
        retired.push_back (std::move (worker));
    }

    void SerialTable::reap()
    {
        for (auto at = retired.begin(); at != retired.end();)
        {
            if ((*at)->finished)
            {
                if ((*at)->thread.joinable())
                    (*at)->thread.join();
                at = retired.erase (at);
            }
            else
            {
                ++at;
            }
        }
    }

    void SerialTable::reconcile (const std::vector<Wanted>& wanted)
    {
        const std::lock_guard<std::mutex> held (lock);
        reap();

        for (auto at = workers.begin(); at != workers.end();)
        {
            const auto found = std::find_if (wanted.begin(), wanted.end(),
                                             [&at] (const Wanted& w) { return w.id == at->first; });
            const auto& was = at->second->wanted;
            if (found == wanted.end() || found->path.empty() || found->path != was.path
                  || found->baud != was.baud || found->framing != was.framing
                  || found->greeting != was.greeting || found->session != was.session)
            {
                retire (at->second);
                at = workers.erase (at);
            }
            else
            {
                at->second->rx = found->rx;
                at->second->tx = found->tx;
                ++at;
            }
        }

        for (const auto& w : wanted)
        {
            if (w.path.empty() || workers.count (w.id) != 0)
                continue;

            auto worker = std::make_shared<Worker>();
            worker->wanted = w;
            worker->opener = opener;
            worker->rx = w.rx;
            worker->tx = w.tx;
            worker->thread = std::thread ([raw = worker.get()] { raw->run(); });
            workers.emplace (w.id, std::move (worker));
        }
    }

    std::vector<std::pair<std::string, std::vector<std::string>>> SerialTable::takeLines (std::size_t perPort)
    {
        std::vector<std::pair<std::string, std::vector<std::string>>> out;
        const std::lock_guard<std::mutex> held (lock);
        for (auto& [id, worker] : workers)
        {
            std::vector<std::string> taken;
            {
                const std::lock_guard<std::mutex> workerHeld (worker->lock);
                while (! worker->lines.empty() && taken.size() < perPort)
                {
                    taken.push_back (std::move (worker->lines.front()));
                    worker->lines.pop_front();
                }
            }
            if (! taken.empty())
                out.emplace_back (id, std::move (taken));
        }
        return out;
    }

    bool SerialTable::send (const std::string& id, const std::string& line)
    {
        /*  HELD, AND SENT (namespace draft §58, RD.1; AGG): before the port is
            looked up - this machine may not have it, or have it closed - and
            without taking the table's lock. */
        if (pair::isHeld (hold))
            return true;

        const std::lock_guard<std::mutex> held (lock);
        const auto found = workers.find (id);
        if (found == workers.end() || ! found->second->tx)
            return false;

        auto& worker = *found->second;
        const std::lock_guard<std::mutex> workerHeld (worker.lock);
        if (! worker.open || readsPackets (worker.wanted.framing))
            return false;
        if (worker.outgoing.size() >= maxWaiting)
        {
            ++worker.state.dropped;
            return false;
        }
        worker.outgoing.push_back (line + lineEnd (worker.wanted.framing));
        return true;
    }

    std::vector<std::pair<std::string, std::vector<std::vector<std::uint8_t>>>> SerialTable::takePackets (std::size_t perPort)
    {
        std::vector<std::pair<std::string, std::vector<std::vector<std::uint8_t>>>> out;
        const std::lock_guard<std::mutex> held (lock);
        for (auto& [id, worker] : workers)
        {
            std::vector<std::vector<std::uint8_t>> taken;
            {
                const std::lock_guard<std::mutex> workerHeld (worker->lock);
                while (! worker->packets.empty() && taken.size() < perPort)
                {
                    taken.push_back (std::move (worker->packets.front()));
                    worker->packets.pop_front();
                }
            }
            if (! taken.empty())
                out.emplace_back (id, std::move (taken));
        }
        return out;
    }

    bool SerialTable::sendPacket (const std::string& id, const std::vector<std::uint8_t>& packet)
    {
        //  Held, and sent, as `send` is.
        if (pair::isHeld (hold))
            return true;

        const std::lock_guard<std::mutex> held (lock);
        const auto found = workers.find (id);
        if (found == workers.end() || ! found->second->tx)
            return false;

        auto& worker = *found->second;
        const std::lock_guard<std::mutex> workerHeld (worker.lock);
        if (! worker.open || ! readsPackets (worker.wanted.framing))
            return false;
        if (worker.outgoing.size() >= maxWaiting)
        {
            ++worker.state.dropped;
            return false;
        }
        worker.outgoing.push_back (framed (worker.wanted.framing, packet));
        return true;
    }

    PortState SerialTable::stateOf (const std::string& id) const
    {
        const std::lock_guard<std::mutex> held (lock);
        const auto found = workers.find (id);
        if (found == workers.end())
            return {};
        const std::lock_guard<std::mutex> workerHeld (found->second->lock);
        return found->second->state;
    }

    void SerialTable::note (const std::string& id, const std::string& problem)
    {
        const std::lock_guard<std::mutex> held (lock);
        const auto found = workers.find (id);
        if (found == workers.end())
            return;
        const std::lock_guard<std::mutex> workerHeld (found->second->lock);
        if (found->second->state.state == "open")
            found->second->state.problem = problem;
    }

    void SerialTable::reopen (const std::string& id)
    {
        const std::lock_guard<std::mutex> held (lock);
        const auto found = workers.find (id);
        if (found != workers.end())
            found->second->reopenAsked = true;
    }

    //==========================================================================
    void HeardLines::note (const std::string& id, const std::string& line, std::int64_t tick)
    {
        heard.push_back ({ id, line, tick });
        last[id] = line;
        if (heard.size() > 4096)
            heard.erase (heard.begin(), heard.begin() + static_cast<std::ptrdiff_t> (heard.size() - 4096));
    }

    std::vector<std::pair<std::string, std::string>> HeardLines::after (std::int64_t tick) const
    {
        std::vector<std::pair<std::string, std::string>> out;
        for (const auto& h : heard)
            if (h.tick > tick)
                out.emplace_back (h.id, h.line);
        return out;
    }

    std::string HeardLines::lastLine (const std::string& id) const
    {
        const auto found = last.find (id);
        return found == last.end() ? std::string {} : found->second;
    }

    void HeardLines::forgetBefore (std::int64_t tick)
    {
        heard.erase (std::remove_if (heard.begin(), heard.end(), [tick] (const Heard& h) { return h.tick < tick; }),
                     heard.end());
    }

    std::vector<Word> wordsOfLine (const std::string& line)
    {
        std::vector<Word> out;
        std::string word;
        const auto flush = [&]
        {
            if (word.empty())
                return;
            Word w;
            w.text = word;
            if (const auto number = osc::parseDouble (word))
            {
                w.isNumber = true;
                w.number = *number;
            }
            out.push_back (std::move (w));
            word.clear();
        };
        for (const char c : line)
        {
            if (c == ' ' || c == ',' || c == '\t' || c == '\r' || c == ';')
                flush();
            else
                word.push_back (c);
        }
        flush();
        return out;
    }
}

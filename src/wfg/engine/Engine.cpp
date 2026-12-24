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

#include <wfg/engine/Engine.h>
#include <wfg/engine/command/Answer.h>

#include <algorithm>

namespace wfg
{
    Engine::Engine()
    {
        /*  The first command, and the shape every later one follows: a name, a
            sentence, a signature, a handler that returns what it applied.

            `noop` is not a placeholder. A log needs a record that provably
            changed nothing, so that "the engine was alive at tick N" and "the
            engine did something at tick N" are different statements - and the
            replay harness needs a command it can exercise before there is a
            document to mutate. */
        registry.add ({ "noop",
                        "Does nothing, and records that it did.",
                        {},
                        false,
                        [] (CommandContext&, const std::vector<osc::Value>&)
                        {
                            return Outcome::ok ({});
                        } });
    }

    Engine::~Engine() = default;

    //==============================================================================
    bool Engine::submit (std::string origin, std::string command, std::vector<osc::Value> args)
    {
        Event event;
        event.origin = std::move (origin);
        event.command = std::move (command);
        event.args = std::move (args);
        return submit (std::move (event));
    }

    std::string Engine::lastError() const
    {
        const std::lock_guard<std::mutex> lock (errorMutex);
        return lastErrorText;
    }

    //==============================================================================
    void Engine::record (const LogRecord& r)
    {
        if (r.kind != LogRecord::Kind::applied)
        {
            errors.fetch_add (1, std::memory_order_relaxed);

            /*  The text a client reads back at /godot/engine/lastError. It names
                the tick and sequence so an operator can find the record in the
                log, and the origin so two clients arguing over one node can tell
                whose write was refused. */
            std::string text = std::to_string (r.tick) + " " + std::to_string (r.seq)
                             + " " + r.origin + " " + r.reason;

            if (! r.command.empty())
                text += " " + r.command;

            /*  AND WHERE, when one command wrote several addresses and the
                reason cannot say which refused (`node.setMany`, namespace
                draft §30.11): after the command, to the end of the line. */
            if (! r.detail.empty())
                text += " " + r.detail;

            const std::lock_guard<std::mutex> lock (errorMutex);
            lastErrorText = std::move (text);
        }

        if (logging && eventLog.isOpen())
            eventLog.write (r);
    }

    //==============================================================================
    LogRecord Engine::applyEvent (std::int64_t tickIndex, const Event& event, const Command*& found)
    {
        LogRecord r;
        r.tick = tickIndex;
        r.origin = event.origin;
        r.command = event.command;

        //  A relay's ticket, whatever comes of it: an `R` answers a relay as surely as an `A` (RD.7, AGJ).
        r.ticket = event.ticket;

        const auto* command = registry.find (event.command);
        found = command;

        if (command == nullptr)
        {
            /*  The arguments are kept on the record even though nothing ran:
                a rejected write is most useful when you can see what was in it.
                Replay re-submits them and expects the same refusal. */
            r.kind = LogRecord::Kind::rejected;
            r.reason = reason::unknownCommand;
            r.args = event.args;
            return r;
        }

        auto check = CommandRegistry::checkArgs (*command, event.args);

        if (! check.ok)
        {
            r.kind = LogRecord::Kind::rejected;
            r.reason = std::move (check.reason);
            r.args = event.args;
            return r;
        }

        CommandContext context;
        if (admissionCheck)
        {
            const auto refusal = admissionCheck (event.command);
            if (! refusal.empty())
            {
                r.kind = LogRecord::Kind::rejected;
                r.reason = refusal;
                r.args = std::move (check.args);
                return r;
            }
        }
        if (holdCheck)
        {
            const auto refusal = holdCheck (event.command, event.origin);
            if (! refusal.empty())
            {
                r.kind = LogRecord::Kind::rejected;
                r.reason = refusal;
                r.args = std::move (check.args);
                return r;
            }
        }
        context.tick = tickIndex;
        context.origin = &event.origin;

        /*  HERE, AND NOT ONE LINE HIGHER. The arguments have passed their check,
            so this command is going to run; above the check, a datagram about to
            be refused for arity would still be announced as an applied one. The
            arguments handed over are `check.args` - the coerced list the handler
            is about to be given - and not `event.args`, which is what was
            submitted. See Engine.h. */
        if (beforeApply)
            beforeApply (*command, event, check.args, tickIndex);

        auto outcome = command->handler (context, check.args);

        if (afterApply)
            afterApply();

        if (! outcome.applied)
        {
            r.kind = LogRecord::Kind::rejected;
            r.reason = std::move (outcome.reason);
            r.detail = std::move (outcome.detail);
            r.args = std::move (check.args);
            return r;
        }

        /*  AS APPLIED, not as submitted. A handler that generated an id returns
            it here, in the argument the caller left out, so that replaying this
            record produces the same id without the engine ever having to make a
            random number twice. */
        r.kind = LogRecord::Kind::applied;
        r.args = std::move (outcome.appliedArgs);
        return r;
    }

    //==============================================================================
    Engine::TickResult Engine::processTick (std::int64_t tickIndex)
    {
        tick.store (tickIndex, std::memory_order_relaxed);

        TickResult result;
        result.tick = tickIndex;

        queue.drainInto (draining);

        for (auto& entry : draining)
        {
            LogRecord r;
            const Command* command = nullptr;
            Answer* answer = nullptr;

            if (auto* event = std::get_if<Event> (&entry))
            {
                r = applyEvent (tickIndex, *event, command);
                answer = event->answer.get();
            }
            else
            {
                const auto& drop = std::get<Drop> (entry);

                r.kind = LogRecord::Kind::dropped;
                r.tick = tickIndex;
                r.origin = drop.origin;
                r.reason = drop.reason;

                if (! drop.payload.empty())
                {
                    osc::Blob blob;
                    blob.bytes = drop.payload;
                    r.args.push_back (osc::Value::blob (std::move (blob)));
                }
            }

            r.seq = seq.fetch_add (1, std::memory_order_relaxed);

            switch (r.kind)
            {
                case LogRecord::Kind::applied:
                    ++result.applied;

                    /*  One origin, or none. Empty is safe as the "no single
                        cause" value because no real origin is empty - every one
                        is `ws:<ip>:<port>`, `udp:<ip>:<port>`, `cli` or
                        `replay` - so it can never match a client and withhold
                        a push from it. */
                    if (result.applied == 1)
                        result.soleOrigin = r.origin;
                    else if (result.soleOrigin != r.origin)
                        result.soleOrigin.clear();

                    break;

                case LogRecord::Kind::rejected: ++result.rejected; break;
                case LogRecord::Kind::dropped:  ++result.dropped;  break;
            }

            record (r);

            /*  After the log, so what the hook is shown is already the session's
                history (Engine.h, `setAfterRecord`). */
            if (afterRecord)
                afterRecord (r, command);

            //  And to whoever is waiting for it, last: it never waits back (§159, BOB).
            if (answer != nullptr)
                answer->post (r);
        }

        /*  WHAT THE QUEUE LET GO OF SINCE THE LAST TICK, SAID (audit 2026-12-24,
            A5). `droppedCount` had no caller: a flood cost events and the
            session's log, which is what anybody reads afterwards, held no
            word of it. One `dropped` record with how many, of the engine's
            own origin - never replayed, as no dropped record is. */
        if (const auto droppedNow = queue.droppedCount(); droppedNow != droppedSaid)
        {
            LogRecord r;
            r.kind = LogRecord::Kind::dropped;
            r.tick = tickIndex;
            r.origin = origin::engine;
            r.reason = "queue-full";
            r.args.push_back (osc::Value::int32 (static_cast<std::int32_t> (std::min<std::uint64_t> (droppedNow - droppedSaid,
                                                                                                    2147483647u))));
            r.seq = seq.fetch_add (1, std::memory_order_relaxed);
            droppedSaid = droppedNow;

            ++result.dropped;
            record (r);

            if (afterRecord)
                afterRecord (r, nullptr);
        }

        draining.clear();
        return result;
    }
}

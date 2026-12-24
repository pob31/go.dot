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

#pragma once

/*
    The engine, seen from outside: submit work, advance the tick, read the
    result. Everything else in src/wfg/engine is an implementation detail of
    these few calls.

    THE ONE RULE THIS CLASS EXISTS TO ENFORCE (PRD 3.15, 4.11): every mutation
    of engine state is a named command, submitted as an event, applied by the
    tick thread in arrival order, and written to the log with the tick it landed
    on. There is no setter anywhere else. A subsystem that wants to change
    something registers a command and submits it like everyone else.

    THREADS.
      submit()       any thread, never blocks on the model, lock-bounded.
      processTick()  the tick thread, and only ever one thread. It owns the
                     model: it is the only writer and the only direct reader.
      the rest       const, cheap, safe from any thread (counters are atomic).

    This header names no JUCE or Tracktion type, and must not start: Phase 5's
    UI client and Phase 9's out-of-process plugin scanner link this library, and
    a vendor type in this surface drags 31 translation units of headers into
    each of them. Vendor types live on the implementation side of it.
*/

#include <wfg/engine/command/CommandRegistry.h>
#include <wfg/engine/command/EventQueue.h>
#include <wfg/engine/log/EventLog.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace wfg
{
    class Engine
    {
    public:
        Engine();
        ~Engine();

        Engine (const Engine&) = delete;
        Engine& operator= (const Engine&) = delete;

        //======================================================================
        /** The command set. Registration is construction-time only; see
            CommandRegistry for why there is no unregister. */
        CommandRegistry& commands() noexcept              { return registry; }
        const CommandRegistry& commands() const noexcept  { return registry; }

        //======================================================================
        /** Any thread. False when the queue was full and an older entry was
            dropped to make room. */
        bool submit (Event event)
        {
            /*  ONE LOAD for an engine that is not a following backup, which is
                every engine but one (`setGate`) - an acquire, so a thread that
                sees the gate closed sees the gate that was set before it was;
                on x86 it is the same instruction as a relaxed one. */
            if (gated.load (std::memory_order_acquire) && gate && gate (event))
                return true;

            return queue.submit (std::move (event));
        }

        bool submit (Drop drop)    { return queue.submit (std::move (drop)); }

        /** Convenience for the CLI, tests and internal work. */
        bool submit (std::string origin, std::string command, std::vector<osc::Value> args = {});

        /*  THE GATE A BACKUP FOLLOWING ITS MAIN PUTS IN FRONT OF THE QUEUE
            (namespace draft §58, RD.6; AFT, AGD). While it is closed
            (`setGated`), every event submitted is shown to it first, on the
            thread that submits it, and an event it TAKES - true - never
            reaches the queue: a command one of this machine's clients gave is
            passed on to the main, which applies it and streams it back; one a
            device sent is the main's, whose copy arrives in the stream. What
            it leaves - the engine's own, the main's records, this machine's
            own settings - is queued as ever.

            Here and not at the transports, because there are six of them -
            the WebSocket, UDP, the window, a surface, a serial port, a patch -
            and every one already ends in `submit`; a transport added next
            year is gated without knowing there is a gate. Drops are never
            shown to it: a packet that never became a command changes nothing.

            `setGate` once, before the gate is first closed - serve sets it as
            it wires the link, and nothing else ever does; the switch is an
            atomic, flipped on the tick the backup starts or stops following,
            and released so a thread that reads it closed reads that gate.
            The gate must never block: it decides from the event alone and
            queues what it passes on (pair::FollowGate). */
        using Gate = std::function<bool (Event& event)>;

        void setGate (Gate gateToUse) { gate = std::move (gateToUse); }
        void setGated (bool closed) noexcept { gated.store (closed, std::memory_order_release); }
        bool isGated() const noexcept { return gated.load (std::memory_order_relaxed); }

        //======================================================================
        /*  What one tick did. Returned rather than logged-and-forgotten so a
            test can assert on it without parsing the log, and so the CLI can
            report a failure the moment it happens. */
        struct TickResult
        {
            std::int64_t tick = 0;
            std::size_t applied = 0;
            std::size_t rejected = 0;
            std::size_t dropped = 0;

            /*  The origin of every event applied this tick, WHEN THERE WAS
                EXACTLY ONE. Empty when nothing was applied, and empty when two
                or more origins wrote.

                It exists for echo suppression, and the emptiness in the
                multiple case is the careful part. A push is withheld from the
                client that caused it, because its fader is already there. With
                two writers in one tick there is no single cause, and blaming
                either one would withhold a change it did NOT make - a surface
                left showing a stale value with nothing to correct it, which is
                worse than the extra message suppression was saving.

                So: suppress when the cause is unambiguous, and send to
                everybody when it is not. The cost of being wrong that way is
                one redundant push. Per-address attribution is what would remove
                even that, and it belongs with Phase 6's real surfaces rather
                than here. */
            std::string soleOrigin;

            std::size_t total() const noexcept { return applied + rejected + dropped; }
        };

        /*  Tick thread only. Drains everything submitted since the last call and
            applies it, in arrival order, stamping each with this tick index.

            Deliberately takes the index rather than reading a clock: the tick
            thread derives it from the sample counter, the replay tool takes it
            from the log, and a test names it outright. Nothing in here reads a
            wall clock, which is what makes a replay reproducible. */
        TickResult processTick (std::int64_t tick);

        /** The last tick index processTick was given. */
        std::int64_t currentTick() const noexcept { return tick.load (std::memory_order_relaxed); }

        /** Records written so far, all kinds. Also the next sequence number. */
        std::uint64_t sequence() const noexcept { return seq.load (std::memory_order_relaxed); }

        //======================================================================
        /*  Rejections, surfaced for clients: OSC has no reply channel and the
            OSCQuery proposal defines none, so a client that writes something
            unacceptable can only find out by reading it back. These become
            /godot/engine/errorCount and /godot/engine/lastError. */
        std::uint64_t errorCount() const noexcept { return errors.load (std::memory_order_relaxed); }
        std::string lastError() const;

        //======================================================================
        EventLog& log() noexcept { return eventLog; }

        /** Turns logging off, for a replay that must not record itself. */
        void setLogging (bool shouldLog) noexcept { logging = shouldLog; }
        bool isLogging() const noexcept { return logging; }

        //======================================================================
        /*  Run on the tick thread immediately BEFORE each applied command's
            handler, and after its arguments have passed the signature check.

            It exists so that one applied command is one undo transaction
            without every handler having to know there is a stack (namespace
            draft §14.9). Where it fires is load-bearing twice over. ABOVE the
            argument check, a datagram about to be rejected for arity would
            still open a transaction and split a run of edits the operator
            experienced as one drag - and would do so identically on replay,
            since a rejected record is a rejected record, so the divergence
            would be between the live stack and nothing at all: invisible to the
            one check built to catch it. And the arguments handed over are the
            COERCED ones, which is what the handler is about to see; a hook
            keying on the submitted list would key on a value nobody applied.

            Vendor-free, like everything else on this surface, and shaped after
            TickThread::setBeforeTick for the same reason: a hook is easier to
            reason about when the two in the same wiring look alike. */
        using BeforeApply = std::function<void (const Command& command,
                                                const Event& event,
                                                const std::vector<osc::Value>& args,
                                                std::int64_t tick)>;

        void setBeforeApply (BeforeApply hook) { beforeApply = std::move (hook); }

        /*  AND ITS OTHER END: run on the tick thread straight after each
            command's handler returns, applied or refused - wherever
            `beforeApply` ran. It closes what that hook opened for the one
            command and no more: an agent's step (namespace draft §159, BNY),
            which must be whole and listed the moment its command is done, not
            when the next command happens to come. Null by default. */
        using AfterApply = std::function<void()>;
        void setAfterApply (AfterApply hook) { afterApply = std::move (hook); }

        /*  RUN ON THE TICK THREAD AFTER EVERY RECORD IS WRITTEN (namespace draft
            §58, RD.5): the record exactly as the log has it - its arguments as
            applied, its refusal's reason - and the registry's entry for its
            command, so whoever reads it can ask what kind of command it was
            without looking it up a second time. Null for a packet that never
            became a command (`X`) and for a command nobody registered.

            Every record, applied, refused and dropped, in the order the log
            has them, and AFTER the log write: what the hook sees is already
            the session's history. It is the redundancy link's door - the main
            sends what travels down to its backup from here - and it is null by
            default, and stays null in a replay and in every rig: one test of a
            function per record is all an engine without a link pays. */
        using AfterRecord = std::function<void (const LogRecord& record, const Command* command)>;

        void setAfterRecord (AfterRecord hook) { afterRecord = std::move (hook); }

        // A short asynchronous audio restart defers gestures until its logged
        // completion. The same predicate runs on replay; no hardware is consulted.
        void setAdmissionCheck (std::function<std::string (const std::string&)> check)
        { admissionCheck = std::move (check); }

        /*  WHETHER THAT CHECK WOULD LET A COMMAND IN NOW (2026-10-02, K5,
            namespace draft §23.16): for a hook holding back a record it owes
            until the outage that would refuse it is over - the values a clock
            move gave back, put back once the desk may be written again. Tick
            thread only, as the check itself is. */
        bool admits (const std::string& command) const
        {
            return ! admissionCheck || admissionCheck (command).empty();
        }

        /*  THE SHOW HELD (PRD §3.34): a second gate, after the first, told
            who asked as well as what - Pause refuses what starts a cue from a
            hand, a device or a client, and lets the engine's own records in,
            the ones the show's last tenth of a second owes as it ramps down.
            Handler state only, like the first: a replay refuses the same. */
        using HoldCheck = std::function<std::string (const std::string& command, const std::string& origin)>;

        void setHoldCheck (HoldCheck check) { holdCheck = std::move (check); }

    private:
        LogRecord applyEvent (std::int64_t tickIndex, const Event& event, const Command*& found);
        void record (const LogRecord& r);

        CommandRegistry registry;
        EventQueue queue;
        EventLog eventLog;

        std::vector<Entry> draining;          // reused; tick thread only
        std::uint64_t droppedSaid = 0;        // what of `queue.droppedCount()` the log has been told (A5)
        BeforeApply beforeApply;
        AfterApply afterApply;
        AfterRecord afterRecord;
        std::function<std::string (const std::string&)> admissionCheck;
        HoldCheck holdCheck;

        Gate gate;
        std::atomic<bool> gated { false };

        std::atomic<std::int64_t> tick { -1 };
        std::atomic<std::uint64_t> seq { 0 };
        std::atomic<std::uint64_t> errors { 0 };
        bool logging = true;

        mutable std::mutex errorMutex;
        std::string lastErrorText;
    };
}

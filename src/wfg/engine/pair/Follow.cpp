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

#include <wfg/engine/pair/Follow.h>

#include <wfg/engine/command/Command.h>
#include <wfg/engine/command/CommandRegistry.h>
#include <wfg/engine/command/Recovery.h>
#include <wfg/engine/pair/MachineLocal.h>
#include <wfg/engine/pair/Position.h>
#include <wfg/engine/pair/Summary.h>
#include <wfg/engine/timecode/CodeWatch.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <utility>

namespace wfg::pair
{
    namespace
    {
        bool startsWith (std::string_view text, std::string_view prefix) noexcept
        {
            return text.size() >= prefix.size() && text.substr (0, prefix.size()) == prefix;
        }

        //  `trigger.heard <trigger> <sample>` (namespace draft §168, Runner's registry).
        constexpr std::string_view soundHeardCommand = "trigger.heard";
        constexpr std::size_t soundHeardSampleArg = 1;

        std::string spelledAtoms (const std::vector<osc::Value>& values)
        {
            std::string out;

            for (const auto& value : values)
            {
                if (! out.empty())
                    out += ' ';

                out += value.toAtom();
            }

            return out;
        }
    }

    //==========================================================================
    Gate gateFor (std::string_view from, const Command* command, const std::vector<osc::Value>& args)
    {
        /*  THE ENGINE'S OWN AND THE MAIN'S, FIRST: they are what following is
            made of, and the commonest - a `main:` record is every one of the
            main's, an `engine` one every decision this machine makes for
            itself (AGE). */
        if (from == origin::engine || from == origin::replay || startsWith (from, origin::fromMain))
            return Gate::apply;

        /*  THIS MACHINE'S OWN SETTINGS, whoever asked (RD.3): its interface,
            its plugin scan, its pairing - never mirrored, so never passed on
            either. An operator on the backup's page choosing its interface is
            choosing the backup's. */
        if (command != nullptr && isMachineLocal (*command, args))
            return Gate::apply;

        /*  AN INCOMING CODE'S TURNS, BY NAME (namespace draft §60, TG.5; AGD,
            AIP): `ltc:<input>`, `mtc:<port>` and the wall clock - named here
            rather than left to the unknown below, where they were ignored only
            for want of a name until TG.5 gave them records. The code reaches
            both machines: the backup keeps watching it, so a takeover finds it
            locked, but applies only the main's turns, so a code fires a member
            once. */
        if (startsWith (from, "ltc:") || startsWith (from, "mtc:") || from == "clock")
            return Gate::ignore;

        /*  AND A SOUND'S, BY NAME (namespace draft §168, BRL): `sound:<trigger>`,
            a crossing this machine's own detector heard. The sound reaches both
            machines, but a press is the main's to make: the backup applies the
            main's `trigger.heard`, its sample moved onto this clock below, so a
            clap presses a pad once - the same pad, on the same sample. */
        if (startsWith (from, "sound:"))
            return Gate::ignore;

        /*  THIS MACHINE'S CLIENTS (AFT): applied on the main, streamed back. */
        if (from == origin::window || from == origin::cli || from == "pd" || from == "editor"
              || startsWith (from, "ws:") || startsWith (from, "surface:"))
            return Gate::passOn;

        /*  A DEVICE'S, AND ANYTHING UNKNOWN (AGD): `udp:`, `mount:`, `serial:`,
            `link:`, `midi:`, a patch's `process:`, a script's `script:` (§66), a binding's `binding:`
            (§74) - the main heard it too, and its copy arrives in the stream. */
        return Gate::ignore;
    }

    std::vector<std::uint8_t> relayOf (const Event& event, std::uint64_t ticket)
    {
        /*  THE LOG'S OWN LINE, so the main reads a relay with the reader that
            already reads its stream and its logs: every atom - a blob, a
            French machine's 0.5, an int64 against an int32 - comes back as it
            went. Tick and sequence say nothing here; the main stamps its own. */
        LogRecord line;
        line.kind = LogRecord::Kind::applied;
        line.origin = event.origin;
        line.command = event.command;
        line.args = event.args;

        std::vector<osc::Value> said { osc::Value::string (line.toLine()) };

        //  THE TICKET, beside the line and never in it (RD.7, AGJ).
        if (ticket != 0)
            said.push_back (osc::Value::int64 (static_cast<std::int64_t> (ticket)));

        return wire::encode (wire::relay, std::move (said));
    }

    Settled settle (std::vector<Event> unconfirmed)
    {
        Settled out;

        for (auto& event : unconfirmed)
        {
            if (recovery::isStop (event.command) || recovery::isHold (event.command))
                out.applied.push_back (std::move (event));
            else
                ++out.dropped;
        }

        return out;
    }

    //==========================================================================
    FollowGate::FollowGate (const CommandRegistry& commandsToRead, PassOn passOnToUse, std::uint64_t firstTicket)
        : commands (commandsToRead), passOn (std::move (passOnToUse)),
          nextTicket (firstTicket == 0 ? 1 : firstTicket)
    {
    }

    void FollowGate::confirm (std::uint64_t ticket)
    {
        if (ticket == 0)
            return;

        const std::lock_guard<std::mutex> held { ledgerLock };

        //  Nearly always the oldest: the leader answers in the order it was asked.
        for (auto at = pending.begin(); at != pending.end(); ++at)
        {
            if (at->ticket == ticket)
            {
                pending.erase (at);
                return;
            }
        }
    }

    std::vector<Event> FollowGate::takeUnconfirmed (LinkClock::time_point now, double maxAgeSeconds)
    {
        std::deque<Pending> taken;

        {
            const std::lock_guard<std::mutex> held { ledgerLock };
            taken.swap (pending);
        }

        std::vector<Event> out;

        for (auto& entry : taken)
        {
            if (std::chrono::duration<double> (now - entry.at).count() > maxAgeSeconds)
            {
                unconfirmedCount.fetch_add (1, std::memory_order_relaxed);
                continue;
            }

            out.push_back (std::move (entry.event));
        }

        return out;
    }

    void FollowGate::expire (LinkClock::time_point now, double maxAgeSeconds)
    {
        const std::lock_guard<std::mutex> held { ledgerLock };

        while (! pending.empty() && std::chrono::duration<double> (now - pending.front().at).count() > maxAgeSeconds)
        {
            pending.pop_front();
            unconfirmedCount.fetch_add (1, std::memory_order_relaxed);
        }
    }

    std::size_t FollowGate::unanswered() const
    {
        const std::lock_guard<std::mutex> held { ledgerLock };
        return pending.size();
    }

    bool FollowGate::take (Event& event)
    {
        /*  The registry is read-only once serve has registered everything, and
            a backup follows only once it is linked - long after - so the look-up
            is safe from any thread. */
        const auto* command = commands.find (event.command);

        switch (gateFor (event.origin, command, event.args))
        {
            case Gate::apply:
                return false;

            case Gate::ignore:
                ignoredCount.fetch_add (1, std::memory_order_relaxed);
                return true;

            case Gate::passOn:
            {
                /*  A TICKET, AND A PLACE IN THE LEDGER BEFORE IT GOES (RD.7,
                    AGJ): the leader's answer may come back before this returns.
                    Kept whether or not it could be sent - see the ledger's
                    note in Follow.h. */
                const auto ticket = nextTicket.fetch_add (1, std::memory_order_relaxed);

                {
                    const std::lock_guard<std::mutex> held { ledgerLock };
                    pending.push_back ({ ticket, event, LinkClock::now() });
                }

                if (passOn && passOn (relayOf (event, ticket)))
                    passedOnCount.fetch_add (1, std::memory_order_relaxed);
                else
                    lostCount.fetch_add (1, std::memory_order_relaxed);

                return true;
            }
        }

        return false;
    }

    //==========================================================================
    Follower::Follower (Submit submitToUse)
        : submit (std::move (submitToUse))
    {
        beats.reserve (16);
    }

    void Follower::setTickSeconds (double seconds) noexcept
    {
        if (std::isfinite (seconds) && seconds > 0.0)
            tickSeconds = seconds;
    }

    void Follower::start()
    {
        following = true;
        inFlight.clear();       // a new follow inherits no list (audit 2026-12-02)
        resyncing = false;
        fixed = false;
        delta = 0;
        slotOffset = 0;
        beatsMeasured = 0;
        earliestSeen = latestSeen = clocks = 0.0;
        provisional = false;
        hasStood = false;
        standingPasses = 0;
        seatAskedAt.reset();
        seatUnread = false;
        mappedAt.reset();
        mappedOffPasses = 0;
        moved = 0;
        movedSinceSeat = 0;

        lateCount = 0;
        differenceCount = 0;
        differsText.clear();
        firstDifference.clear();

        /*  NOT the leader's words on its clocks held so far (RD.9): its first
            comes in the bundle that welcomes this follow, read before the beat
            that starts it - held, it goes in at its slot like the records. A
            follow that ended forgot them (`stop`). */
        hasLeaderClock = false;
    }

    void Follower::stop()
    {
        following = false;
        submitDue (0, true);
        fixed = false;
        beats.clear();
        clocksHeld.clear();
        hasLeaderClock = false;
    }

    void Follower::clockSaid (const wire::ClockSaid& said)
    {
        /*  A few seconds of them at most, said every half second: more is a
            follow whose ticks have stopped reading them. */
        if (clocksHeld.size() >= 64)
            clocksHeld.pop_front();

        clocksHeld.push_back (said);
    }

    void Follower::beat (std::int64_t mainTick, LinkClock::time_point arrival)
    {
        //  Measured only until the offset is fixed; afterwards a beat says nothing new.
        if (! fixed || provisional)
            beats.push_back ({ mainTick, arrival });
    }

    void Follower::tickOffsetMapped (double clocksNow) noexcept
    {
        /*  UNDER THE SMALLEST MARGIN A RECORD HAS, which is a tick (audit
            2026-12-27, pair-3): moved only past a tick and a half, a clock
            that went by one to one and a half left everything the leader says
            arriving after its slot, for good, and Realign seats the runs and
            measures nothing. */
        constexpr auto apart = 0.75;
        constexpr auto passes = 25;

        if (! fixed || provisional || ! std::isfinite (clocksNow))
        {
            mappedAt.reset();
            mappedOffPasses = 0;
            return;
        }

        if (! mappedAt.has_value())
            mappedAt = clocksNow;

        if (std::abs (clocksNow - *mappedAt) <= apart)
        {
            mappedOffPasses = 0;
            return;
        }

        if (++mappedOffPasses < passes)
            return;

        const auto shift = static_cast<std::int64_t> (std::llround (clocksNow - *mappedAt));
        slotOffset += shift;
        clocks += static_cast<double> (shift);
        earliestSeen += static_cast<double> (shift);
        latestSeen += static_cast<double> (shift);
        moved += shift;
        movedSinceSeat += shift;

        /*  BY WHAT IT MOVED, and not to where the clocks are (audit 2026-12-27,
            pair-drift): the fraction left over was forgotten each time, half a
            tick a correction, always the same way on two crystals that drift,
            and an hour or two of them used the margin up. */
        *mappedAt += static_cast<double> (shift);
        mappedOffPasses = 0;
    }

    bool Follower::wantsSeat (bool inStepNow) noexcept
    {
        if (movedSinceSeat == 0 || (inStepNow && std::abs (movedSinceSeat) <= playheadToleranceTicks))
            return false;

        movedSinceSeat = 0;
        return true;
    }

    void Follower::record (const LogRecord& mainRecord)
    {
        held.push_back ({ mainRecord, false });
    }

    void Follower::position (std::int64_t leaderTick, std::string text)
    {
        Held seat;
        seat.seat = true;
        seat.record.kind = LogRecord::Kind::applied;
        seat.record.tick = leaderTick;
        seat.record.origin = std::string (origin::engine);
        seat.record.command = "pair.seat";
        seat.record.args = { osc::Value::string (std::move (text)) };
        held.push_back (std::move (seat));
    }

    bool Follower::seatHeld() const noexcept
    {
        return std::any_of (held.begin(), held.end(), [] (const Held& entry) { return entry.seat; });
    }

    bool Follower::seatOverdue (LinkClock::time_point now, bool awaited) noexcept
    {
        if (! awaited)
        {
            seatAskedAt.reset();
            return false;
        }

        if (! seatAskedAt.has_value() || seatHeld())
        {
            seatAskedAt = now;
            return false;
        }

        if (seatUnread || now - *seatAskedAt < std::chrono::seconds (2))
            return false;

        seatAskedAt = now;
        return true;
    }

    void Follower::beforeTick (std::int64_t localTick, LinkClock::time_point due, double roundTripSeconds,
                               bool frozen)
    {
        if (! following)
        {
            beats.clear();
            return;
        }

        /*  A POSITION TAKEN AGAINST A TICK THAT STANDS (`provisional`): this
            machine's own or the leader's. */
        const auto fixForNow = [this, localTick]
        {
            const auto seat = std::find_if (held.begin(), held.end(), [] (const Held& entry) { return entry.seat; });
            slotOffset = localTick - seat->record.tick;
            clocks = static_cast<double> (slotOffset - 1);
            delta = 1;
            fixed = true;
            provisional = true;
            beatsMeasured = 0;
            standingPasses = 0;
        };

        if (frozen)
        {
            beats.clear();

            /*  ITS OWN TICK STANDS AS THE FOLLOW BEGINS (audit 2026-12-27,
                pair-4): nothing can be measured until it moves, and only the
                leader's Play would move it, which waited behind the position
                for an offset. A main taken over in a pause stayed in it, and
                played on from it when it led again. */
            if (! fixed && seatHeld())
                fixForNow();

            //  Both sending, there is no position to wait for, nor a slot its commands need (02-pair F8).
            if (fixed || bothSending)
                submitDue (localTick, true, false);

            hasStood = true;
            return;
        }

        /*  THE COUNT STOOD, AND BOTH SEND (audit 2027-01-02, C53): the other's went on,
            and where this one follows the clocks' map says by how much, which is made
            for nobody here. Measured again, from the beats: an interface lost for five
            seconds had put each of the other's commands five seconds off, its Esc too. */
        if (std::exchange (hasStood, false) && bothSending && fixed && ! provisional)
        {
            provisional = true;
            beatsMeasured = 0;
            earliestSeen = latestSeen = 0.0;
        }

        if (! fixed || provisional)
        {
            const auto anyBeat = ! beats.empty();

            /*  EACH BEAT AS A FRACTIONAL TICK OF THIS MACHINE'S CLOCK: the tick
                that was due at `due`, and how far before or after that moment
                it arrived, less the main's tick it beat for. */
            for (const auto& arrival : beats)
            {
                const auto into = std::chrono::duration<double> (arrival.at - due).count() / tickSeconds;
                const auto e = static_cast<double> (localTick) + into - static_cast<double> (arrival.mainTick);

                earliestSeen = beatsMeasured == 0 ? e : std::min (earliestSeen, e);
                latestSeen = beatsMeasured == 0 ? e : std::max (latestSeen, e);
                ++beatsMeasured;
            }

            beats.clear();

            if (beatsMeasured >= measuredBeats && (roundTripSeconds > 0.0 || beatsMeasured >= 3 * measuredBeats))
            {
                /*  A WHOLE TICK AFTER THE LATEST ARRIVAL SEEN, so a record a tick
                    of jitter later than any measured still makes its slot. */
                const auto before = slotOffset;
                slotOffset = static_cast<std::int64_t> (std::ceil (latestSeen - 1.0e-9)) + 1;

                if (provisional)
                {
                    moved += slotOffset - before;
                    movedSinceSeat += bothSending ? 0 : slotOffset - before;        // no position is asked for there
                }

                provisional = false;

                /*  THE CLOCKS' OWN OFFSET: the earliest arrival, less the wire's
                    half of the round trip - what is left is the local tick at
                    the moment a main's tick began, and the main's work before
                    its beat left, which is small and makes Δ read a little
                    short rather than long. */
                clocks = earliestSeen - (std::max (0.0, roundTripSeconds) / 2.0) / tickSeconds;
                delta = std::max (1, static_cast<int> (std::lround (static_cast<double> (slotOffset) - clocks)));
                fixed = true;
            }

            /*  A POSITION WAITS AND THE LEADER'S TICK STANDS, for a second:
                seated against it as it stands (`provisional`). And where both
                send, what the machine that stands is told goes in as it comes,
                its Esc among it, until its ticks can be measured (02-pair F8). */
            standingPasses = anyBeat || fixed || ! (seatHeld() || bothSending) ? 0 : standingPasses + 1;

            if (standingPasses >= 50)
            {
                if (seatHeld())
                    fixForNow();
                else
                    submitDue (localTick, true, false);
            }
        }

        if (fixed)
        {
            /*  THE LEADER'S WORD ON ITS CLOCKS AT ITS SLOT (RD.9), before the
                records of this tick go in - the launches they cause are
                placed with the lead the leader placed its own with. */
            while (! clocksHeld.empty() && clocksHeld.front().tick + slotOffset <= localTick)
            {
                leaderClockNow = std::move (clocksHeld.front());
                hasLeaderClock = true;
                clocksHeld.pop_front();
            }

            submitDue (localTick, false);
        }
    }

    void Follower::submitDue (std::int64_t localTick, bool all, bool countLate)
    {
        /*  A PASS AFTER THE QUEUE DROPPED ONE (audit 2026-12-02): every record
            of the passes before has been written by now, so the list starts
            again from nothing, lined up with what comes back from here on. */
        if (resyncing)
        {
            inFlight.clear();
            resyncing = false;
        }

        while (! held.empty())
        {
            auto& entry = held.front();
            auto& next = entry.record;

            /*  ITS SLOT, or at once when it has passed: every record of one main
                tick shares a slot, so they go in together, in the main's order. */
            if (! all)
            {
                const auto slot = next.tick + slotOffset;

                if (slot > localTick)
                    break;

                if (slot < localTick && ! entry.seat)
                    ++lateCount;
            }
            else if (! entry.seat && countLate)
            {
                ++lateCount;
            }

            /*  THE LEADER'S POSITION (RD.8), on this machine's clock: every tick
                in it moved by the offset its records are applied at, so a run
                the leader launched at its tick T was launched here at T plus
                the offset, as a record of T would have been. */
            if (entry.seat)
            {
                auto rebased = fixed && ! next.args.empty() && next.args[0].isString()
                                 ? rebasedText (next.args[0].getString(), slotOffset, clockMap)
                                 : std::nullopt;

                held.pop_front();

                if (! rebased.has_value())
                {
                    ++droppedSeats;
                    seatUnread = fixed;
                    continue;
                }

                ++seatCount;
                seatUnread = false;
                movedSinceSeat = 0;

                if (submit)
                    submit ({ std::string (origin::engine), "pair.seat", { osc::Value::string (std::move (*rebased)) } });

                continue;
            }

            /*  A MAIN'S CODE MAP, ON THIS MACHINE'S CLOCK (namespace draft §60,
                TG.5; AIP): its anchor's sample moved onto this machine's - the
                leader's own moment once the clock map is trusted (RD.9), as
                far behind as the record's tick until then - in the record kept
                to compare too, so the record logged here holds this machine's
                sample - a replay of it never maps - and is what the main's
                says, mapped. Not when no offset was ever fixed: the main's
                ticks cannot be read as this machine's then. */
            if (next.command == timecode::codeheard::command && fixed
                  && next.args.size() > timecode::codeheard::sampleArg
                  && next.args[timecode::codeheard::sampleArg].isInt64())
            {
                auto& sample = next.args[timecode::codeheard::sampleArg];
                sample = osc::Value::int64 (clockMap.sampleOnThisClock (sample.getInt64(), slotOffset, sampleRate));
            }

            /*  AND A MAIN'S SOUND, the same way (namespace draft §168, BRL): the
                crossing's sample in `trigger.heard <trigger> <sample>` moved onto
                this machine's clock, so the clip the backup presses starts the
                lead after the sound as the main's does. */
            if (next.command == soundHeardCommand && fixed && next.args.size() > soundHeardSampleArg
                  && next.args[soundHeardSampleArg].isInt64())
            {
                auto& sample = next.args[soundHeardSampleArg];
                sample = osc::Value::int64 (clockMap.sampleOnThisClock (sample.getInt64(), slotOffset, sampleRate));
            }

            const auto mainTick = next.tick;

            Event event;
            event.origin.reserve (origin::fromMain.size() + next.origin.size());
            event.origin.append (origin::fromMain);
            event.origin.append (next.origin);
            event.command = next.command;
            event.args = next.args;

            if (! resyncing)
                inFlight.push_back (std::move (next));

            held.pop_front();

            /*  A FULL QUEUE MAKES ROOM BY DROPPING ITS OLDEST, which writes no
                record: the list could no longer be lined up with what comes
                back, and every later comparison was off by one for the rest of
                the session. Nothing is compared until the next pass.

                AND IT IS SAID (proofread 2026-12-02): what the queue dropped
                was waiting to be applied here - most likely one of the main's
                own records of this pass - and never will be. Passing over the
                comparison alone left that unsaid; the five-tick summaries
                tell a lost GO or a lost edit, and nothing told a lost live
                value or a send to a device. Counted as a difference, so the
                operator reads it where every other one is read. */
            if (submit && ! submit (std::move (event)))
            {
                resyncing = true;
                ++differenceCount;

                if (firstDifference.empty())
                    firstDifference = "at the main's tick " + std::to_string (mainTick)
                                    + " this machine's queue was full and dropped a record waiting in it, never applied here";

                sayDifferences();
            }
        }
    }

    void Follower::applied (const LogRecord& written)
    {
        if (resyncing || ! startsWith (written.origin, origin::fromMain) || inFlight.empty())
            return;

        const auto mainRecord = std::move (inFlight.front());
        inFlight.pop_front();

        compare (mainRecord, written);
    }

    void Follower::compare (const LogRecord& mainRecord, const LogRecord& written)
    {
        const auto sameKind = mainRecord.kind == written.kind;
        const auto sameReason = mainRecord.reason == written.reason;
        const auto sameArgs = mainRecord.args == written.args;

        if (sameKind && sameReason && sameArgs)
            return;

        ++differenceCount;

        if (firstDifference.empty())
        {
            std::string what;

            if (! sameKind)
                what = mainRecord.kind == LogRecord::Kind::applied
                         ? "applied there, refused here (" + written.reason + ")"
                         : "refused there (" + mainRecord.reason + "), applied here";
            else if (! sameReason)
                what = "refused there (" + mainRecord.reason + "), here (" + written.reason + ")";
            else
                what = "applied as [" + spelledAtoms (mainRecord.args) + "] there and [" + spelledAtoms (written.args) + "] here";

            firstDifference = mainRecord.command + " at the main's tick " + std::to_string (mainRecord.tick) + ": " + what;
        }

        sayDifferences();
    }

    void Follower::sayDifferences()
    {
        differsText = std::to_string (differenceCount)
                    + (differenceCount == 1 ? " record" : " records")
                    + " applied otherwise than on the main; the first, " + firstDifference;
    }
}

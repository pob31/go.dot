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
    One group in flight: what the scheduler is holding while a group runs.

    A GROUP ORGANISES TIME, ORDER AND LIFETIME AND OWNS NO OUTPUT (§4.12). So
    this carries no level, no track and no media - only the position it has
    reached among its members and what it is waiting for. Everything a member
    does belongs to the member's own run.

    IT HOLDS NO DOCUMENT REFERENCE, deliberately, and reads `mode` and
    `advance` from the show at every boundary rather than copying them once.
    §3.6: "Toggleable during tech; a mid-run change takes effect at the next
    member boundary." A copy would make that sentence false, and a designer
    flipping a group from manual to auto during a plotting session would find
    it took effect tomorrow. The WAITS are copied, because a wait is a duration
    the run instantiated (§4.10) rather than a rule it obeys.

    A VALUE THE RUNNER HOLDS, like FadeJob and OscJob: it owns nothing, touches
    nothing, and everything it decides it decides by submitting.
*/

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace wfg::cue
{
    /*  Where a group run has got to. §3.6 gives a group a header, its members
        and a footer, in that order, and the footer BLOCKS - the group is not
        done until the footer's cues report done, so a following scene that
        reallocates the same channels waits for the release rather than racing
        it.
    */
    namespace groupPhase
    {
        /** Before anything: the group's own pre-wait. */
        inline constexpr const char* entering = "entering";

        /*  THE HORIZON REACHED THE GROUP AND NOBODY HAS PRESSED GO.

            PRD §3.12's anticipation, as a phase rather than a second mechanism:
            it runs the PREPARABLE part of the group's header - the arms, the
            claims, the values a target will let us read before we write - as a
            sequence, exactly as `header` does, and leaves the rest alone. What
            is preparable is decided per parameter and not per cue, so a header
            of eight cues can be half prepared and say so.

            It is a phase and not a state of its own machinery because a header
            is a cue list and running a cue list in order is what a phase is.
            Everything `beginPhase` and `finishPhase` already know applies. */
        inline constexpr const char* preparing = "preparing";

        /*  AND THEN IT WAITS, doing nothing, until a GO adopts it or the
            pointer moves away and revokes it.

            THE PHASE EXISTS BECAUSE `finishPhase` ENDS A GROUP FROM ANY PHASE
            IT DOES NOT KNOW. Without it, a prepared group would finish its
            preparation, fall through to the footer and end itself on the tick
            its horizon completed - a scene that ran its own exit before anybody
            asked for it. So the hold is explicit and `finishPhase` routes into
            it by name. Nothing is scheduled here and nothing is waited on; the
            job is a placeholder holding what the horizon built. */
        inline constexpr const char* prepared = "prepared";

        /*  Its header: an ordinary cue list that runs before the members, as a
            sequence whatever the group's own mode is.

            A SEQUENCE ALWAYS, because a header is preparation and preparation
            has an order: §3.12 puts prepare/commit here, and "pre-position
            sources, preload media, pre-arm bindings for eight cues" is a list
            of steps rather than a set of things to fire at once. The group's
            `mode` describes what it does with its MEMBERS. */
        inline constexpr const char* header = "header";

        /** Its members, scheduled per its mode. */
        inline constexpr const char* members = "members";

        /*  Its footer, which BLOCKS: the group is not done until the footer's
            cues report done (§3.6), so a following scene that reallocates the
            same interface channels waits for the release rather than racing it.

            It runs on the way out however the group is leaving - the end of its
            members, a stop cue aimed at it, Esc, or its parent stopping, which
            stops it rather than killing it (2026-09-30, namespace draft §23).
            What skips it is a kill - `run.kill`, a double Esc, or any group
            above it that was killed, read from above rather than waited for -
            which is the emergency path and asks nothing of the cue, and which
            cuts a footer already running. A group stopped while it was only
            `preparing` or `prepared` has none: it is revoked, what it pre-sent
            put back, because it never took anything to release - once what
            somebody asked for inside it has been ended. */
        inline constexpr const char* footer = "footer";

        /*  There is deliberately no `complete`. One was declared here and never
            assigned anywhere: a job that is done sets `retired` and is swept
            out of the scheduler's list on the same tick, so a phase meaning
            "finished" would be a state nothing could ever observe. A constant
            nobody writes is a constant somebody eventually reads. */
    }

    //==============================================================================
    /*  THE RUNS A GROUP'S JOB HAS TAKEN, kept in the order they were taken
        AND looked up by name (audit 2026-12-24, A4; namespace draft §184).

        It was a list alone, and every tick asked of every run the group had
        ever had whether it was in it - a search of the whole list each time.
        A group left looping has had every member of every round: the work
        grew as the square of its history, a preshow loop of a few songs never
        noticing and an all-day installation or a fast loop of network cues
        filling a tick at some 3500 members. The order is still kept, for the
        line a backup is seated from (`pair::Position`, `jobtaken`); the names
        beside it answer the question in one step. One object so that the two
        cannot come apart: nothing outside it can change either. */
    class TakenRuns
    {
    public:
        void push_back (const std::string& runId)
        {
            if (names.insert (runId).second)
                order.push_back (runId);
        }

        bool has (const std::string& runId) const
        {
            return names.find (runId) != names.end();
        }

        void remove (const std::string& runId)
        {
            if (names.erase (runId) > 0)
                order.erase (std::remove (order.begin(), order.end(), runId), order.end());
        }

        //  As a list, in the order taken.
        const std::vector<std::string>& list() const noexcept { return order; }
        operator const std::vector<std::string>& () const noexcept { return order; }

        bool operator== (const std::vector<std::string>& other) const { return order == other; }
        bool operator== (const TakenRuns& other) const { return order == other.order; }

        TakenRuns& operator= (std::vector<std::string> runIds)
        {
            order.clear();
            names.clear();

            for (auto& runId : runIds)
                push_back (runId);

            return *this;
        }

    private:
        std::vector<std::string> order;
        std::unordered_set<std::string> names;
    };

    struct GroupJob
    {
        /** The group's own run. Its cue is the Group, its children are the
            members' runs. */
        std::string run;

        /** From `groupPhase`. */
        std::string phase { groupPhase::entering };

        /*  How far along the member list it has got, for a sequence. One past
            the last member means every member has been launched - which is not
            the same as every member having FINISHED, and the difference is what
            a blocking parent waits on. */
        std::size_t nextMember = 0;

        /*  How many of this group's children have been told to begin.

            SPAWNING IS NOT LAUNCHING, which is the distinction that makes an
            auto sequence able to pay the disk in advance - and it means a
            timeline group, which schedules everything at entry, has to do both.
            It spawns on one tick and launches on the next, and this is what
            stops it launching the same member every tick afterwards: a media
            child stays `armed` from its launch until the sound starts, so
            "still armed" is not the question. "Not yet told" is. */
        std::size_t launched = 0;

        /*  The member currently waited on, in a sequence. Empty in a timeline
            group, where nothing is waited on individually because everything
            was scheduled at entry. */
        std::string awaiting;

        /*  THE RUNS OF THE PHASE IN PROGRESS, in the order they appeared.

            Not "the children of the group run", which is a different set and
            the wrong one: a group collects its header's runs, its members' and
            its footer's under one parent - that is what makes killing it take
            the whole scene - and a phase that reasoned about all of them would
            launch a header cue's run as if it were a member.

            Nor "the children whose cue is in this phase", which is right until
            a group LOOPS: round two plays the same cues as round one, so the
            finished runs of round one would answer to that test and the round
            would look over before it began.

            So the runs are taken once each, as they appear, by whichever
            phase was running the cue they belong to. `taken` is every one
            this job has ever taken; `phaseRuns` is the ones this phase has. */
        std::vector<std::string> phaseRuns;
        TakenRuns taken;

        //  The phase whose beginning has looked at every child, settled ones too; after it, only the open ones.
        std::string lookedOverFor;

        bool hasTaken (const std::string& runId) const
        {
            return taken.has (runId);
        }

        /*  The cues of the phase in progress, and how far along them it is.

            Reused by the header, the members and the footer rather than three
            sets of fields, because all three are the same job: a list of cues,
            spawned in order, waited on. What differs is only which list, and a
            timeline group's members are the one case that launches them all at
            once instead of one at a time. */
        std::vector<std::string> phaseCues;

        /*  THE HEADER CUES WHOSE PREPARATION WAS THEIR EXECUTION, and which the
            header phase therefore leaves out when the group is entered.

            §13.6: prepared is not run, EXCEPT where the prepare was the whole
            of it. An anticipatable network cue pre-sent and read back equal has
            nothing left for GO to do - the value is at the target - so it drops
            out of the header's list. A media cue's prepare is an ARM, with the
            sound still to come, so it stays in the list and is launched there,
            adopting the run its prepare created rather than spawning a second
            beside it.

            A pre-send that came back `disagreed` is in this list too. It ran,
            badly, and its run says so in the log; sending it again at entry
            would be a second attempt nobody asked for, at a moment when the
            operator's hand is already down. */
        std::vector<std::string> prepared;

        /*  The member the operator asked for when they entered the group, for
            a manual sequence.

            ENTERING FIRES THE MEMBER THE POINTER WAS ON, and it is usually the
            first - the pointer descends to member one and GO there is what
            creates the group. It is not always: `standby.set` can put the
            pointer on member three of a group that is not running, and firing
            member one instead would start a scene somewhere the operator did
            not ask for.

            It waits for the HEADER, which is why this is remembered rather than
            fired at once: §3.6 runs the header before the members, and the GO
            that entered the group is the same GO that fires the member. */
        std::string enterAt;

        //======================================================================
        /*  A TIME GROUP'S CODE (namespace draft §60, TG.7; AIH, AIR): the last
            frame of the day its code has crossed while running forwards, in its
            map's unit, -1 before a running code was first seen. A member whose
            time falls after it and inside the next two seconds is loaded; one
            the code crosses is started. A `jumped` turn puts it where the jump
            landed, so a jump past a member never starts it, and the code running
            into the time again after a jump back starts it a second time. Read
            and moved by the hook alone (`Runner::timeTick`), and carried in a
            position's `crossed` line (RD.8), so a follower seated while a code
            runs fires what the leader had still to fire and nothing again. */
        std::int64_t codeCrossed = -1;

        /*  How many times the group's source had jumped when the hook last
            looked (`Runner::codeJumps`), -1 for not yet: a count that moved is a
            `jumped` turn applied since. THIS MACHINE'S OWN COUNT, never carried
            - a job a seat hands over reads -1 and takes this machine's count as
            it stands, with no jump read into it. */
        std::int64_t codeTurns = -1;

        /*  The unit the crossed frame counts in, `num / den` (CodeMap's): a code
            whose rate became clearer is counted again from where it is. */
        std::int64_t codeUnitNum = 0;
        std::int64_t codeUnitDen = 0;

        /*  THE MEMBERS LOADED FOR TIMES THE CODE HAS STILL TO CROSS, by cue: one
            run each for this pass of the code, never a second while it waits -
            and a member stays here, once crossed, until its run has been asked
            for, so a member loaded in the very tick its time was crossed is
            started all the same, late, and says so. */
        std::vector<std::string> codeAhead;

        /*  A SCENE PLACED ON THE CODE (namespace draft §60, TG.7, AIV): the
            Go.dot sample it starts on - its members at their offsets from there,
            each on its own sample - or nought for a scene that is not. A scene
            whose every member's start the walk knows is entered as soon as it is
            loaded, two seconds ahead, so its members are loaded ahead too; each
            is loaded two seconds before its own start and asked for a launch
            horizon ahead of it, once the scene is COMMITTED - its start come
            within a launch horizon while its code still wants it. Until then
            its sample is its parent's to move (a code re-anchored), nothing of
            it has been heard, and a stop gives it back with no footer. */
        /*  THE NEXT MEMBER OF A PLACED JOIN (namespace draft §69, GJ.5): an
            automatic sequence's Gapless or Crossfade arms the member after the
            one it awaits a load lead before its launch, and places that launch
            on a sample worked out from the outgoing member's end. `aheadCue`
            once its spawn is asked for, `aheadRun` once the run is there;
            `aheadStart` the sample last worked out for it, kept for when the
            outgoing member's end can no longer be read (it has ended). Cleared
            when the launch is placed, which is when the incoming member becomes
            the one awaited. */
        std::string aheadCue;
        std::string aheadRun;
        std::int64_t aheadStart = 0;

        std::int64_t codeSample = 0;
        int codeRate = 0;                   // the samples a second `codeSample` counts
        bool codeCommitted = false;

        /** Finished and waiting to be forgotten. */
        bool retired = false;
    };
}

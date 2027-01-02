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
    WHAT THE SHOW WOULD BE, AT A POSITION SOMEBODY NAMED.

    PRD §3.13. An operator says "take it back to cue 12" and what they mean is a
    state: which cues are sounding and how far in, what values the desk should
    be holding, which faders are partway through a move. Reconstructing that is
    what makes a rehearsal jump possible at all, and it is a function of the
    document rather than of anything that happened.

    THE COORDINATE IS A CUE AND AN OFFSET, NEVER A WALL TIME. A manual list has
    no time in it - between two GOs there is however long the actor took - so
    "the state at 04:12" is a question the document cannot answer. What it can
    answer is *cue C has been running for `offset` seconds*, with **-1 meaning
    before C has fired at all**: standby on C, nothing of C done. That is the
    position an operator actually asks for, and it is what a step in the list's
    history is.

    ONE FORWARD PASS, AND §3.13 SAYS BACKWARD. The section's step 1 is "walk
    back through the list accumulating the last writer of each parameter", which
    describes the ANSWER rather than the direction - and the direction turns out
    to matter. A backward walk cannot know when it is finished, because the set
    of parameters the show writes is not known until the whole list has been
    read; so it walks to the top in the general case and pays for the machinery
    of stopping early without ever stopping early. A forward pass from the top
    accumulates last-writers into a map, tracks lifetimes as it goes, and
    answers both halves in one sweep at O(cues). The state it computes is
    identical, and the wording is a PRD amendment to propose rather than a
    disagreement about behaviour.

    WHAT A STRUCTURAL WAYPOINT BOUNDS, WHICH IS HALF OF WHAT IT LOOKS LIKE.
    §3.13 makes group boundaries structural waypoints so the walk "can stop at
    one rather than going to the top of the show". That is true of WHAT IS
    RUNNING and false of WHAT VALUES ARE SET: when a group completes, its footer
    has run and nothing it started is still going - that is what blocking
    footers buy - but the values its cues wrote are still there. So the run half
    starts at the last completed boundary and the VALUE HALF IS THE FULL PASS,
    which is cheap because it is one map and one sweep. Saying so is what keeps
    somebody from later optimising the value half to stop at a boundary and
    quietly losing a level somebody set in act one.

    THE CONFUSED LIST IS THE FEATURE AND NOT THE APOLOGY. §3.24: "a confused
    solver that says so is better than one that guesses." Four things the walk
    cannot know - an infinite range fired at an earlier manual step, a shuffled
    group drawn on a night nobody recorded, a media file whose length will not
    read, a manual loop the operator was inside - and each of them lands
    somewhere stated and says which.

    THREADING: none of its own, and no side effects at all. Tick thread, or a
    test with no engine anywhere.
*/

#include <wfg/engine/cue/ListState.h>
#include <wfg/engine/midi/MidiMessages.h>
#include <wfg/engine/osc/OscValue.h>

#include <juce_data_structures/juce_data_structures.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace wfg::doc { class ShowDocument; }
namespace wfg::tree { class MountTable; }

namespace wfg::cue
{
    /** Where the operator is pointing: a cue, and how far into it. */
    struct Aim
    {
        std::string list;
        std::string cue;

        /*  Seconds into the cue, or -1 for BEFORE it has fired - standby on it,
            nothing of it done. The two are genuinely different positions and an
            operator asks for both: "back to cue 12" is -1, and "back to where
            we were in the underscore" is a number. */
        double offset = -1.0;

        /*  WHAT IS SWITCHED ON AND OFF, AS IT REALLY IS (audit 2027-01-02, C13),
            for a scene that is running: each cue whose state is not its row's.
            None, and the enable and disable cues before the place are read for
            it, as if each had been fired - which a scrub of a scene fired from
            its own row took for the truth, and dropped a member that played. */
        const std::map<std::string, bool>* switches = nullptr;
    };

    /*  WHERE A PLANNED RUN IS IN ITS OWN LIFE.

        A jump into the middle of a scene has to build the WHOLE scene, not only
        the part making a noise: a timeline group whose second member is sounding
        has a first that is over and a third still to come, and the scheduler
        that takes the tree over will look for both. A member that is missing is
        a member the group will spawn a second time, and one that is missing
        from the FINISHED end is a group that thinks it has not started. */
    namespace planned
    {
        /** Making a noise now, `offset` seconds into its own material. */
        inline constexpr const char* sounding = "sounding";

        /** Over before the aim. Its run exists, done, so its group knows. */
        inline constexpr const char* finished = "finished";

        /** Not started yet: `startsIn` seconds from the jump. */
        inline constexpr const char* due = "due";

        /*  OVER, AND IN ITS POST-WAIT for `startsIn` seconds more (K9's
            review, 2026-10-03, namespace draft §23.18): a member of a round
            sought between its end and the end of the wait written after it.
            Its sequence goes on - or its round ends - when the wait has run,
            not at once. */
        inline constexpr const char* postWait = "postWait";
    }

    /*  A VALUE OF A PICTURE THAT A FADE CUE HAD MOVED by the instant (second
        reading 2026-12-28), as the fade writes it - `opacity`, `scale`, a row's
        own unit - and how much of the way it had gone: from where the fade before
        it had left the value, or from the cue's row. A movie's speed is not
        solved, as a sound's is not (§22.5, EE). */
    struct PlannedPictureMove
    {
        std::string name;
        double to = 0.0;
        double part = 1.0;
    };

    /** One cue in the plan, and where it should have got to. */
    struct PlannedRun
    {
        std::string cue;

        /** Its groups, outermost first. Empty for a cue at the top of a list. */
        std::vector<std::string> ancestors;

        /*  WHICH RUN OF THE CUE, for a backup's seat and nothing else (audit
            2027-01-02, C52): a scene fired again while it goes has two, and both play.
            With it, `ancestors` names runs as well. */
        std::string run;

        const std::string& key() const noexcept { return run.empty() ? cue : run; }

        /*  Seconds into the cue's own material. Set for a `finished` message,
            fade or scene member of a timed chain too (namespace draft §115):
            how long before the instant it started, which is the order the
            chain's writers are read in - a seat reads nothing of it. */
        double offset = 0.0;

        /*  A SOUND HELD BACK (namespace draft §70, AOV): seconds of its delay
            still to come at the instant - its file at `offset` from then - or
            nought once the delay is behind it. -1 where the plan did not reckon
            it (a run read off its playhead), which leaves the run its own. */
        double heldFor = -1.0;

        /*  Which of the cue's ranges, counting from nought, and which pass of
            it. -1 and 1 for a cue with no ranges, which plays its file once. */
        int range = -1;
        int pass = 1;

        /** From `planned`. */
        std::string when = planned::sounding;

        /** Seconds from the jump until it starts. Only for `due`. */
        double startsIn = 0.0;

        /*  FOR A SCENE THAT PLAYS ROUNDS (K9's review, 2026-10-03, §23.18):
            which round the plan is in, counting from one, and the second of
            `offset` at which that round began, or -1 for "when its own pre-wait
            ended" - what the seat writes as its round and dates its round from.
            A scene placed past every round it has is `finished`. */
        int round = 1;
        double roundFrom = -1.0;

        /*  HOW LONG BEFORE THE INSTANT A PICTURE BEGAN, seconds (second reading
            2026-12-28): `offset` is a movie's second of its file, as a sound's
            is, and the fade-in it came up over is counted from its beginning.
            And how long before it a patch or a script did (`hadBegun`). Below
            nought for anything else. And what the fades since then had moved of a
            picture, in the order they began. */
        double since = -1.0;
        std::vector<PlannedPictureMove> moves;

        /*  UP ALREADY AS A LOAD WAS MADE, and left as it is by the GO that lets go of it
            (audit 2027-01-02, C49): a movie at its last frame, or going round for ever. */
        bool isLeft = false;

        /*  ON ITS WAY OUT by a stop the scene sought did not make (audit 2027-01-02, C19):
            its run stands as it is, and goes. */
        bool isLeaving = false;
    };

    /*  WHETHER A PATCH OR A SCRIPT IN A PLAN HAD BEGUN BEFORE THE INSTANT, by half a
        tick or more (second reading 2026-12-28). A load goes on with one that is
        running and begins no other: what it sends as it begins is an event. */
    bool hadBegun (const PlannedRun& run) noexcept;

    /*  One value the desk should be holding, and who put it there.

        EVENT-KIND NODES ARE NOT IN THIS LIST (§3.13 step 4). A jump is a
        statement about state, and re-sending a value whose meaning is "do this
        now" would fire the pyro again on the way past. */
    struct PlannedValue
    {
        std::string address;
        osc::Values value;      // every argument of the message (namespace draft §45)

        /** The cue that wrote it last, so a client can say where it came from. */
        std::string writer;

        /*  BEING WRITTEN BY A RUN THE PLAN SEATS SOUNDING (namespace draft
            §115): a curve the instant lands inside goes on from there under
            its own run, so the value is the last writer's - nothing before it
            is sent - and not sent by the jump itself, which would land a
            tick-old value over the moving curve. */
        bool live = false;
    };

    /*  ONE MIDI MESSAGE THE PORT SHOULD HAVE HEARD LAST (namespace draft §115;
        the author's choice, 2026-10-25): a control change, a programme change,
        a bend, a pressure or a dump is state a desk holds, re-sent by a jump
        as an OSC value is - unconditionally, since MIDI has no read-back. A
        NOTE IS AN EVENT (§3.13 step 4) and is never here: the cue is in the
        confused list instead. `spec.data2` is a fade's value at the instant. */
    struct PlannedMidi
    {
        std::string port;
        midi::MessageSpec spec;
        std::string writer;
        bool live = false;
    };

    /*  A level that is not where its cue says, because a fade moved it.

        `base + Σ trims`, which is PR 3.12's shape: a fade that completed before
        the aim contributes its whole change, and one the aim lands inside
        contributes the part of it that has happened. */
    struct PlannedTrim
    {
        std::string cue;
        double decibels = 0.0;

        /** The fade or the stop that says so. */
        std::string by {};

        /** And what those before it said, in the order they began: for who asks for a scene's own. */
        std::vector<std::pair<std::string, double>> before {};
    };

    /** Something the walk could not know, and what it did instead. */
    struct Confusion
    {
        std::string cue;
        std::string reason;
        std::string took;
    };

    /*  Why a solve was confused. A short vocabulary, because each of these
        sends a different person to look at a different thing. */
    namespace confusion
    {
        /** A range that plays for ever, fired at an earlier manual step. */
        inline constexpr const char* endlessRange = "endless-range";

        /*  A timecode cue that runs until it is stopped, fired at an earlier
            manual step (namespace draft §59, TC.7): how far its code has got
            is how long somebody held the scene. */
        inline constexpr const char* endlessCode = "endless-code";

        /** A shuffled group whose order was drawn on a night nobody recorded. */
        inline constexpr const char* drawnOrder = "drawn-order";

        /** A media file whose length this build could not read. */
        inline constexpr const char* unknownLength = "unknown-length";

        /** A looping group: standby says which member and nothing says which
            round. */
        inline constexpr const char* unknownRound = "unknown-round";

        /*  A MIDI note before the instant (namespace draft §115): an event,
            not a value, so a jump does not play it again. */
        inline constexpr const char* eventKind = "event-kind";
    }

    //==============================================================================
    struct Plan
    {
        Aim aim;

        /** Where the pointer should land: positionally after the target (§3.5). */
        std::string standby;

        std::vector<PlannedRun> runs;
        std::vector<PlannedValue> values;
        std::vector<PlannedMidi> midi;
        std::vector<PlannedTrim> trims;
        std::vector<Confusion> confused;

        /*  What the enable and disable cues before the place have switched, by
            cue: true for on, false for off (namespace draft §27, PK). A load to
            time makes the override marks say this and nothing else. */
        std::map<std::string, bool> switched;

        /** Whether the aim named anything this list holds. */
        bool ok = false;

        /*  HOW IT WAS ANSWERED (2026-09-19). `order` is the reading above:
            everything before the target at its end state, the target's own
            chain at the offset. `history` is the reading from what happened:
            the list's steps place every cue fired before the instant at the
            second it had reached, so a bed started three GOs ago is three GOs
            of real time in, not "over" - the author's own reframing, that a
            load to time is a position in the list's HISTORY. Chosen by whether
            the aimed cue has a step; a cue never fired this session has no
            history to read and gets the order. */
        std::string how = "order";

        /*  The wall tick the plan describes, when it was read from history:
            the aimed cue's step plus the offset. -1 for the order reading,
            which has no clock. The jump retimes the history against it. */
        std::int64_t instant = -1;

        /** The plan as JSON, for `/godot/list/<id>/solve`. */
        std::string toJson() const;
    };

    //==============================================================================
    /*  The whole of it: a document, the media lengths, the mounted namespaces
        and an aim.

        `durations` may be nullptr - a replay, a test, a bundle with no media
        folder - and then every media length is unknown, which is a confused
        entry rather than a guess. `mounts` may be nullptr too, and then no node
        is known to be event-kind: every value is planned, which is the
        direction that re-fires something, so a caller with a mount table is
        expected to hand it over. Both absences are stated in the plan. */
    Plan solve (const doc::ShowDocument& document,
                const std::map<std::string, double>* durations,
                const tree::MountTable* mounts,
                const Aim& aim);

    /*  THE SAME QUESTION READ FROM WHAT HAPPENED (2026-09-19).

        The list's steps, newest last, say when every cue was fired. The aimed
        cue's most recent step plus the offset is an INSTANT; every step at or
        before it is a cue that had been going for (instant - step) seconds
        then - sounding if its material lasts that long, over otherwise, a
        scene with its members placed by the same clock - and every step after
        it had not happened. A stop step ends its target's run from then on; a
        fade step's trim is whole once its duration has passed and
        proportional inside it; an osc step's value is written, last writer
        by time. The pointer lands after the last GO step in the instant's
        past, as a GO would have left it.

        A cue with no step falls back to `solve`, and says so in `how`. */
    Plan solveHistory (const doc::ShowDocument& document,
                       const std::map<std::string, double>* durations,
                       const tree::MountTable* mounts,
                       const Aim& aim,
                       const std::vector<Step>& steps);

    /** History when the aim's cue has a step in `steps`, the order otherwise; `steps` may be null. */
    Plan solveAim (const doc::ShowDocument& document,
                   const std::map<std::string, double>* durations,
                   const tree::MountTable* mounts,
                   const Aim& aim,
                   const std::vector<Step>* steps);

    //==============================================================================
    /*  ONE ROUND OF A SCENE, SOLVED AS IF IT PLAYED ONCE (K9, 2026-10-02,
        namespace draft §23.18; the author's ruling).

        The walk times a scene's members only when nothing in the way of the
        arithmetic is unknown - one round, every member, in the written order,
        no header. A RUNNING scene knows the rest: which round it is in and
        which members that round plays, in which order (`Run::round`, written by
        `run.round`'s handler), and that its header is over once a round has
        begun. So the round in progress is the scene asked again as if it
        played that round once: the same group, its members in the round's
        order and only those, one round, no header, no pre-wait - the walk and
        `planTarget` unchanged, asked of a copy, so a member of a round lands
        exactly where a member of a scene that plays once would.

        `seconds` is seconds into the round. The runs are the round's members
        and what they hold, with their ancestors from the scene down (the scene
        first); the scene itself is the caller's. `length` is the round's on the
        clock when every member's is known. `starts` is where each cue the walk
        timed begins in the round, for a jump that aims at one. */
    struct RoundPlan
    {
        std::vector<PlannedRun> runs;

        /*  What the round's messages had said by the second (namespace draft
            §115), as a plan's: the last writer among the members placed before
            it. No mount table is asked here, so an event-kind node is the
            caller's to leave out. */
        std::vector<PlannedValue> values;
        std::vector<PlannedMidi> midi;

        /*  And what its fades had done to its cues' levels by then (second reading
            2026-12-28), as a plan's: a scrub of a scene that loops brought a sound
            back at full that a fade had taken down. */
        std::vector<PlannedTrim> trims;

        std::optional<double> length;
        std::map<std::string, double> starts;
        std::vector<Confusion> confused;

        /*  The second into the round it was solved at: the one asked for,
            clamped to the round's end, where every member is over. Below
            nought - a jump into the scene's own pre-wait - its members are due. */
        double at = 0.0;

        /*  WHICH ROUND, when the caller asked for the second to be wrapped
            into the scene's rounds (a jump, or a scene inside another): the
            round's length is known, so a second past it is in a later round.
            `over` when it is past every round the scene has. */
        int round = 1;
        bool over = false;
    };

    RoundPlan solveRound (const doc::ShowDocument& document,
                          const std::map<std::string, double>* durations,
                          const juce::ValueTree& group,
                          const std::vector<std::string>& round,
                          double seconds,
                          const std::map<std::string, bool>* switches = nullptr);

    /*  WHETHER THE WALK TIMES THIS GROUP'S MEMBERS AS IT IS WRITTEN - a
        timeline or an automatic sequence, one round, every member, in order,
        no header - which is the shape a seek seats from the static solve, in
        its own pre-wait too. Its pair, `roundSolvable`, is the wider shape a
        RUNNING scene can be placed in by `solveRound`: a timeline or an
        automatic sequence, whatever its loops, selection, play or header. A
        manual group and a sampler bank are neither. */
    bool walkTimes (const juce::ValueTree& group);
    bool roundSolvable (const juce::ValueTree& group);

    //==============================================================================
    /*  THE PERSISTENT MODE (§3.29, §13.11): what a list's persistent section
        says should be true at its standby, as a plan.

        Not a second mechanism. The section's cues are the thing that should be
        running at all times, so each becomes a planned run (media, midi) or a
        planned value (osc) - EXCEPT where a stop cue placed before the standby
        names it, which is the document holding the decision to end it (§4.10)
        and is exactly what the last-writer walk of `solve` sees for a stop, so
        it needs no special case here either: the same rows, the same reading.

        A fade, a stop, a group or a memo in the section is not in the plan;
        `ShowDocument::warnings` says why. A disabled cue is not either. An
        event-kind node is excluded as it is from every plan. What the Runner
        does with the plan - relaunch what is not live, re-send what the desk
        does not hold - is the Runner's half. */
    Plan solvePersistent (const doc::ShowDocument& document,
                          const std::map<std::string, double>* durations,
                          const tree::MountTable* mounts,
                          const std::string& listId,
                          const std::string& standbyCue,
                          bool ranOut = false);
}

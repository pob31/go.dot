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
    A run: the live instance of a launched cue.

    WHY RUNS EXIST IN PHASE 2 AT ALL, when the plan could have waited. Because a
    fade has to target a live level and a stop has to target a live instance,
    and neither of those is the cue. The document says what somebody DECIDED -
    a media cue's `level` is the level it was authored at - and the run says
    what is HAPPENING. PRD §4.10 is the whole reason they are two things: a
    fade writes `/godot/run/<id>/level` and leaves the document alone, so the
    show still says what the designer chose after a night of riding faders.

    ONE CUE CAN HAVE SEVERAL RUNS, which is why the identifier is a run's own
    rather than the cue's: a group's members, a refired cue and a cue a Doh!
    left sounding each have theirs.

    THE TICK THREAD OWNS THIS, exclusively. Every field is written by a command
    handler and read by the tree's publish, both on that thread. Nothing here is
    atomic and nothing needs to be; the audio side reports what it did by
    SUBMITTING a command, not by reaching in.

    NOTHING HERE IS PERSISTED. Every row is `persist = none`. A run is what the
    machine happened to be doing, which §4.10 keeps out of the document - and a
    show reloaded is a show with nothing running, which is the truth.

    A FINISHED RUN STAYS A WHILE as `done`, keeping its address, so a client
    that asked what happened can still be told; it settles and is pruned later
    (`RunTable`'s note says when).
*/

#include <wfg/engine/audio/DynSettings.h>
#include <wfg/engine/audio/EqSettings.h>
#include <wfg/engine/audio/KeySource.h>
#include <wfg/engine/audio/MixdownSettings.h>
#include <wfg/engine/clock/RateClock.h>
#include <wfg/engine/cue/FadeJob.h>
#include <wfg/engine/document/LevelLane.h>

#include <bit>
#include <utility>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace wfg::cue
{
    /*  A KIND WHOSE RUN IS A PROGRAM ON THE PROCESS HOST (namespace draft §51,
        §66): a process cue's patch or a script cue's script. Both run from GO
        until something stops them, a second GO does nothing, Esc ends them at
        once, the persistent section starts them again, and what they send is
        routed alike; only the text they run, and what runs it, differ. */
    inline bool isProcessLike (std::string_view kind) noexcept
    {
        return kind == "process" || kind == "script";
    }

    /*  The states a run passes through, spelled as the parameter table spells
        them. They are strings on the wire because that is what a client reads;
        the enum is what the engine switches on.
    */
    namespace runState
    {
        /*  THE HORIZON REACHED IT AND NO GO HAS HAPPENED.

            PRD §3.12: preparation begins when the pointer approaches, not when
            the operator's hand comes down, so a scene's arms, claims and
            pre-sends are paid while somebody is still reading the next line.
            The run exists from that moment because everything it does - a
            voice, a slot, a value written to somebody's desk - has to be
            revocable, and revoking needs something to name.

            A PREPARING RUN IS NOT LIVE, and that is the whole of what this
            state means to everything else. `liveRunOf` skips it, so refire, the
            pointer's wrap test and the scheduler's already-running question all
            keep the meanings they had; the two places that DO want it ask
            `preparedRunOf` by name. A prepared run that is never adopted is
            revoked, and one that is adopted becomes an ordinary run of the GO
            that took it. */
        inline constexpr const char* preparing = "preparing";

        /*  Its pre-wait is running and nothing has fired yet.

            A STATE AND NOT A GAP. A cue with a two-second pre-wait is a cue
            somebody can see coming, so it has an address and a state from the
            moment GO is pressed rather than appearing when it finally makes a
            sound. It is also what a group waits on: a member in its pre-wait is
            a member that has not finished. */
        inline constexpr const char* waiting = "waiting";

        /** Its track is reserved and its media is being made ready. */
        inline constexpr const char* armed = "armed";

        /** The launch has been placed, or has happened. */
        inline constexpr const char* playing = "playing";

        /** A stop has been asked for and has not landed yet. */
        inline constexpr const char* stopping = "stopping";

        /*  Its own work is over and its post-wait is running.

            §3.6: a post-wait is "how long after completion this cue reports done
            to its parent", so the run is genuinely not finished yet - a sequence
            group holding on it must keep holding. Publishing it as `done` and
            keeping a private timer would tell every client the opposite of what
            the group is doing. */
        inline constexpr const char* postWait = "postWait";

        /** It finished, or it was stopped. Its track is free. */
        inline constexpr const char* done = "done";

        /** It never played, and `error` says why. Its track is free. */
        inline constexpr const char* failed = "failed";
    }

    /*  What a run did LESS of than it meant to, while still going.

        A separate vocabulary from `runError` on purpose, and the separation is
        the point rather than tidiness. An error is a run that did not do what
        it said; a warning is a run that did something smaller and carried on.
        Folding them together would make a cue that played dry look like a cue
        that did not play - and an operator who learns that the state meaning
        "stopped" sometimes means "fine" has learned to ignore it.
    */
    namespace runWarning
    {
        /*  An exclusive rack channel was busy, so the cue plays dry.

            §3.9e calls this DEGRADE and gives it to the rack alone: a voice
            fails at entry, a processor input waits, and a rack channel carries
            on without its processing. The show continuing is the entire point
            of the policy, and §3.9c's edit-time analysis is what keeps it from
            happening on the night. */
        inline constexpr const char* noChannel = "no-channel";

        /*  The horizon prepared this run and the pointer moved away before a
            GO. Phase 4's revocation (PR 4.5); declared here so the enum does
            not grow under a client that has already read it.

            OR THE SCENE THAT HELD IT WAS STOPPED BEFORE IT BEGAN (2026-09-30,
            namespace draft §23): a group stopped or killed while it was only
            being made ready is given back the same way - what it pre-sent put
            back, no footer - because it has not taken anything a footer would
            give back. */
        inline constexpr const char* revoked = "revoked";

        /*  The cue ran and nothing left the machine, because the device it is
            aimed at has its `tx` turned off - or, for a MIDI cue, its port
            does.

            A WARNING AND NOT A FAILURE, and the difference is the point of it.
            The request was legal, the cue did everything it was asked to do,
            and the one thing it did not do is the thing somebody deliberately
            switched off: a designer rehearsing in a room with no lighting desk
            turns the desk off and plays the show. Reporting that as an error
            would fill a running pane with red for a decision the operator took
            five minutes ago, and teach them to ignore the state that means
            something is actually wrong. In words, never colour alone (4.8). */
        inline constexpr const char* notSent = "not-sent";

        /*  THE CUE RAN AND SENT NOTHING, because what it sends had already
            reached a device left to its operator under a GO that Doh! took
            back (2026-10-01, PRD §3.32, namespace draft §24): the corrected GO
            runs it with a first GO's timing - its waits, its place in the
            scene - and sends nothing, so the device acts once in all. Ended
            the way `not-sent` ends, and for the same reason a warning and not
            a failure: the cue did what it was asked, and the one thing it did
            not do is what the show said not to. */
        inline constexpr const char* leftToOperator = "left-to-operator";

        /*  A TIME GROUP'S MEMBER THAT CHASES ITS CODE WAS SOUGHT, NOT JUMPED
            (namespace draft §60, TG.8, AIT): the code was in another of its
            slices, and a crossfaded jump moves a voice only inside the slice it
            plays, so it was stopped and started again where the code is - with
            the gap a seek makes, which a jump never has. The member is where the
            code says; what is said is the gap. */
        inline constexpr const char* sought = "sought";
    }

    /*  How far ahead a cue has been got ready. `/godot/cue/<id>/prepare`.

        ON THE RUN AND PUBLISHED ON THE CUE, which is the one place in this
        engine where those two differ, and it is what the operator needs: the
        row is where somebody is looking. The run is where it is KEPT because
        preparation is something a run is doing - it is not a fact about the
        show, and PRD §4.10 keeps what the machine happens to be doing out of
        the document.

        Empty means `idle`, which is the resting state and is not a failure: a
        MIDI cue can never be prepared and reads idle for ever. */
    namespace preparedness
    {
        /** The horizon is working. */
        inline constexpr const char* preparing = "preparing";

        /*  Waiting for a slot somebody else holds - §3.9e's word, on the row
            where the operator is looking, in words rather than colour (§4.8). */
        inline constexpr const char* pending = "pending";

        /*  Something in the block could not be got ready ahead and will happen
            at entry. §3.6's own term for a member that is not anticipatable,
            and also what a cue whose file is missing leaves behind. */
        inline constexpr const char* partial = "partial";

        /** Everything that could be prepared was, with nothing to verify. */
        inline constexpr const char* armed = "armed";

        /*  MADE READY AT A SECOND BY A LOAD TO TIME (namespace draft §117): the
            standby's block built from the solver's plan - a sound armed part
            way into its file, a scene held with its members where they would
            be - waiting, silent, for the GO that releases it. A prepared block
            in every other respect: Esc spares it, the pointer moving away gives
            it back, and a client reads it as a run it may scrub. */
        inline constexpr const char* loaded = "loaded";

        /*  Every pre-sent value read back equal - the only one of these that
            says the desk AGREES. Nothing reaches it until a network cue can be
            read before it is written (§13.6). */
        inline constexpr const char* verified = "verified";
    }

    /*  Why a run failed, spelled once so the engine and a client agree.

        These are not command rejection reasons: a GO that fails this way was
        APPLIED - it was a legal thing to ask for at a moment when it could not
        be done - and the log says so. A rejection means the request was
        malformed; a failed run means the show is not in a state to honour it.
    */
    namespace runError
    {
        /** Every track was busy. A playing track is never stolen. */
        inline constexpr const char* noTrack = "no-track";

        /** The cue names a file the bundle does not have. */
        inline constexpr const char* mediaMissing = "media-missing";

        /*  A PAD ON A TAKE THERE IS NONE OF (namespace draft §105): the channel
            it names records no take tonight - no recorder, none set aside, or
            no such channel. */
        inline constexpr const char* noTake = "no-take";

        /*  THE FILE IS THERE AND IS NOT AUDIO this build can decode (namespace
            draft §99, AXU): said apart from a missing one, because the remedy
            is a different file, not finding this one. */
        inline constexpr const char* notAudio = "not-audio";

        /*  A RANGE, OR A START OFFSET, BEGINS AT OR PAST THE END OF THE FILE,
            or a range ends before it begins (§99, AXU): nothing of it can play.
            A range that only ENDS past the end is no failure - it plays to the
            end (AXR). The remedy is the range, in the cue's own table. */
        inline constexpr const char* rangeOutside = "range-outside";

        /*  A SOUND WHOSE EDIT HAS NO RENDER YET (namespace draft §55, ADM): the
            cue plays the render of its sections while its edit is open, and
            the renderer has not made one of the edit as it now is. The
            standby is armed again by itself once it lands. */
        inline constexpr const char* rendering = "rendering";

        /** The cue names a bus, or a width, the rig cannot honour. */
        inline constexpr const char* badRoute = "bad-route";

        /*  The cue has more ranges than the graph has launcher slots.

            The slot count is fixed when the graph is built, from the widest cue
            in the show as it stood then (§3.25), so this is what a range ADDED
            during the show gets: the cue cannot be armed until the show is
            reloaded and the graph rebuilt around the new width. It is the run
            that fails and never the edit - the range is a decision somebody
            made, and the document keeps it. */
        inline constexpr const char* noSlot = "no-slot";

        /*  A fade or a stop names a cue that is not in this show at all.

            DIFFERENT FROM A TARGET THAT IS NOT RUNNING, which PRD §3.8 makes a
            silent no-op on purpose: fading something that already finished is
            what an operator does when a cue ended sooner than they expected,
            and it is not a mistake. This one is - the pointer names nothing,
            and it names nothing whether or not anybody presses GO.

            It fails the run and never the load, for the reason `no-port` does:
            `object.delete` repairs nothing referential by design, and
            yesterday's saved show has to open tomorrow. `wfg validate` is where
            a person is told about it before the night it matters. */
        inline constexpr const char* badTarget = "bad-target";

        /*  A MIDI cue names a port nothing was bound to.

            The show says "Lights" and this machine was never told which cable
            that is, which is a fact about the building rather than about the
            show (PRD 4.10) - so it fails the RUN and never the load, and the
            show travels to a rig that has not been patched yet and still
            opens. */
        inline constexpr const char* noPort = "no-port";

        /*  A MIDI cue's own fields do not make a message anybody could send: a
            channel outside one to sixteen, a velocity past 127, a sysex dump
            whose hex is not hex or whose framing is half there.

            The schema refuses each of those when the document is written, so
            this is the second net - the one that catches a value that arrived
            over the wire. */
        inline constexpr const char* badMessage = "bad-message";

        /*  A message could not be put on the wire.

            Distinct from every refusal above it because it is the only one that
            is not about the show: the cue was right, the node was right, and
            the socket would not take the bytes. It is also the only failure a
            `sent` wait can produce that a `none` wait cannot - which is the
            entire practical difference between the two, and the reason `sent`
            is worth having. */
        inline constexpr const char* sendFailed = "send-failed";

        /*  A MIC CUE THAT CANNOT PLAY (Phase 9b, namespace draft §18.5), each
            said by `wfg validate` before the show as well: it takes no input,
            or one the show does not have; its channel is missing or shared - a
            mic cue holds its channel alone; its input is not as wide as its
            channel takes; or the channel was declared after the graph was
            built, and waits for Load now. */
        inline constexpr const char* noInput = "no-input";
        inline constexpr const char* badChannel = "bad-channel";
        inline constexpr const char* badWidth = "bad-width";
        inline constexpr const char* notBuilt = "not-built";
    }

    //==============================================================================
    /*  ONE ENTRY OF THE SET AS A CUE SWITCHES IT IN (Phase 9a, PR 9a.8): which
        slot of the voice, whether it is in, and the values the cue sets -
        sorted by index, only the ones somebody wrote; the rest rest at the
        entry's preset. A plain value, for ArmRequest's reason. */
    struct FxSetting
    {
        int slot = 0;
        std::string fxId;

        /*  WHICH PLUGIN (namespace draft §133, stage 4): the entry of the
            set this insert names. A voice's place is no longer one plugin's
            for good - `slot` is the insert's place in the cue's own chain -
            so the voice is told which plugin to be lent a copy of. Empty for
            a place the cue has nothing in, and on a rack channel, whose
            slots are still its chain's. */
        std::string pluginId;

        bool enabled = false;
        std::vector<std::pair<int, float>> values;

        /*  THE CUE'S WHOLE STATE for this entry (the author's decision of
            2026-09-25): the row's name under the bundle's plugins/, and the
            same resolved to a path on disk for the voice. Empty for the
            preset's own state. */
        std::string stateFile;
        std::string statePath;

        /*  HOW WIDE THE CUE IS AT THIS INSERT (2026-09-26, cue/InsertChain.h):
            the channels it sends - nought when the insert passes it dry - and
            how many come back, wider when the plugin makes a mono cue stereo.
            -1 when nobody worked it out, which the voice reads as its own
            width both ways. */
        int feed = -1;
        int back = -1;

        /*  WHAT ITS PLUGIN LISTENS TO ON ITS SIDECHAIN (namespace draft §141):
            the insert's `key` as the graph finds it tonight - an input's
            logical inputs, an aux's row, the cue itself - or none. */
        audio::KeySource key;

        /** Field-wise, the floats by bit pattern (-Wfloat-equal). */
        bool sameAs (const FxSetting& other) const noexcept
        {
            if (slot != other.slot || enabled != other.enabled || fxId != other.fxId
                 || pluginId != other.pluginId || stateFile != other.stateFile || values.size() != other.values.size()
                 || feed != other.feed || back != other.back || key != other.key)
                return false;

            for (std::size_t i = 0; i < values.size(); ++i)
                if (values[i].first != other.values[i].first
                     || std::bit_cast<std::uint32_t> (values[i].second)
                          != std::bit_cast<std::uint32_t> (other.values[i].second))
                    return false;

            return true;
        }
    };

    /*  A PLUGIN THE SHOW'S CUES PLAY THROUGH, for the audio side to have a
        copy ready of (namespace draft §133, stage 4): an entry of the set by
        its id, and what a child is made from. The runner sends the list when
        it changes, those nearest the standby first (BGG). */
    struct InsertKind
    {
        std::string pluginId;
        std::string identifier;
        std::string name;
        std::string presetPath;

        bool operator== (const InsertKind& other) const noexcept
        {
            return pluginId == other.pluginId && identifier == other.identifier
                     && name == other.name && presetPath == other.presetPath;
        }
    };

    /*  NO SAMPLE, where one may lie below nought: what a backup is seated in can
        have begun before this machine's own count did (audit 2027-01-02, C20, C23),
        and "nought or less" read such a start as one that had not happened. */
    inline constexpr std::int64_t noSample = std::numeric_limits<std::int64_t>::min();

    struct Run
    {
        /** Generated, and logged as applied like every generated identifier. */
        std::string id;

        /** The cue this instantiates, and that cue's kind. */
        std::string cue;
        std::string kind;

        /*  THE FILE THIS RUN IS PLAYING, as the document writes it - bundle-
            relative, the key `audio::MediaInfo` files its records under - or
            empty for every kind but media.

            THE RUN'S OWN COPY, and not a lookup through `cue` each time it is
            asked, because the question outlives the cue: undoing a delete can
            leave a run sounding whose cue is gone (§14.9), and it must still be
            able to say what it plays. Copied in `Runner::armMedia` ABOVE the
            null-player return, beside the slot claim and for the claim's
            reason: which file a cue names is a fact about the document, not
            about the audio side - so a replay, which has no Player, carries it
            exactly as a hosted session does. PR 5.8 reads it for the timbre
            lookup; nothing publishes it yet. */
        std::string media;

        /*  A PAD ON THE LIVE TAKE (namespace draft §105, AZR): the sampling
            channel whose take it plays instead of a file, copied at the first
            arm beside `media` and for its reason. Empty for a file. */
        std::string take;

        std::string state { runState::armed };

        /*  The fixed track it plays on, or -1 before one is reserved and after
            it is given back. Media only: a fade occupies no track. */
        int track = -1;

        /*  Seconds into the file. A READOUT, never a model input and never
            logged - §3.15's rule that transitions are events and continuous
            values are not. */
        double position = 0.0;

        /*  AND HOW FAR THE SLICE PLAYING NOW HAS GOT (2026-10-02, K8's review,
            namespace draft §23.17): seconds of the file since the slice's first
            pass began, the passes NOT wrapped - so the third pass of a two-
            second loop, half a second in, reads 4.5 where `position` reads the
            in-point and a half. What an Esc pausing a looping bed remembers, so
            it carries on inside its loop and in the same pass. A readout like
            `position`, beside which it is computed; nought for a run playing no
            slice. */
        double slicePlayed = 0.0;

        /*  WHERE IN THE FILE THE THING PLAYING NOW BEGAN, in seconds, which is
            the origin `position` is measured FROM and the half of it that
            cannot be counted from the sample clock.

            For an ordinary media run it is the offset the voice was armed with
            - the run's own, if somebody jumped, and the cue's `startOffset`
            otherwise - and for a run playing a range it is that range's `in`.
            A `RangeSpec` is not on the run at all: it is re-read from the
            document at every boundary (`Runner::rangesOf`), which is decision
            L's edit-at-next-iteration and is exactly right for the boundary and
            exactly wrong for a readout. So the number is COPIED here when it
            changes - at the arm, and at each boundary - rather than looked up
            per tick: the alternative is a walk of a cue's children and a
            document read per range, for every run, fifty times a second, on the
            thread §4.1's GO path shares.

            Scheduler bookkeeping for a readout, like `rangeStartedAtSample`, so
            nothing publishes it and no replay reproduces it. */
        double positionOrigin = 0.0;

        /*  THE LEVEL IT IS PLAYING AT, in dB, and since PR 3.12 it is a SUM
            rather than a value anybody wrote:

                level = ownLevel + every ancestor run's ownLevel

            §3.6: a fade aimed at a group is a TRIM over its members, not a
            write, and nested trims compose. So a media cue sitting at -3 inside
            a group trimmed to -6 plays at -9, and when the group's trim comes
            back the cue is at -3 again without anything having remembered it.

            It is the same rule for a group run, which has no sound of its own:
            its `level` is the trim in force on its members, being its own plus
            whatever its parents are trimming. One rule for both kinds, so a
            client reading `/godot/run/<id>/level` never has to ask which it has.

            Recomputed on the tick thread every tick and NEVER logged - §3.15
            keeps continuous readouts out of the log, and a replay recomputes it
            from the GO and the document. */
        double level = 0.0;

        /*  WHAT THIS RUN'S OWN FADES HAVE WRITTEN, which is the only level
            anybody actually sets.

            For a media run it starts at the cue's authored `level` and is what
            a fade aimed at that cue moves. For a group run it starts at nought
            - a trim of nothing - and is what a fade aimed at the GROUP moves.

            A FADE TAKES OVER FROM THIS AND NOT FROM `level`, which is the whole
            of what makes trims compose rather than accumulate: a second fade on
            a member inside a trimmed group starts from where the member was,
            not from where the trim had put it, so the trim is not folded into
            the base and counted twice. With no group above, the two are the
            same number and every fade Phase 2 wrote behaves exactly as it did. */
        double ownLevel = 0.0;

        /*  THE CUE'S LEVEL AS THIS RUN LAST READ IT, and whether a level fade
            held it at the last pass (namespace draft §74, ARG): an edit of the
            cue's `level` while it sounds moves `ownLevel` by what the edit moved
            the decision - so what a fade or a join has done to the run is kept -
            as an edit of its speed moves `ownRate` (DW). Set at the arm;
            `Runner::applyLevelEdits` reads it. Never logged: the edit is. */
        double levelSeen = 0.0;
        bool levelHeld = false;

        /*  WHAT A HAND IS ADDING, in dB (Phase 6): the fader or the pad on the
            strip this run holds, written through `node.set` on
            `/godot/run/<id>/trim` and by nothing else. A term of the same sum
            as `ownLevel`, and deliberately a SEPARATE term: a fade moves
            `ownLevel` and the hand moves this, so a fade running under a
            finger neither fights it nor forgets it, and when the fade arrives
            the hand's contribution is still exactly what the hand left.

            Nought for every run nobody is riding, which is every run until a
            sampler strip holds one. Never logged as a level - the writes that
            set it are logged, which is what a replay needs. */
        double trim = 0.0;

        /*  WHAT A FADE BEFORE THE INSTANT HAD DONE TO THIS CUE'S LEVEL, in dB,
            when a plan seated the run (namespace draft §115; PRD §3.13 step
            1): the solver's trim, whole for a fade that had completed and the
            part of it that had happened for one the instant lands inside.
            Written before the arm and folded into the level the arm hands the
            voice, so `ownLevel` starts where the fade had left it and nothing
            slews on the way. Nought for every run a GO makes. Never logged:
            the jump is, and a replay solves the same trim. */
        double seatedTrimDb = 0.0;

        /*  WHOSE FADE LAST TOOK ITS LEVEL: the scenes that fade is in, by cue, or nothing
            where none has (audit 2027-01-02, C19). A fade says where a level goes, so the
            last one to take it is the whole of the account. A hand that puts a scene
            elsewhere puts its sounds where the scene's own fades have them at that second,
            and leaves alone one that a fade from outside the scene has taken: a bed a later
            GO dipped came back at full under the dialogue. Handler state, as the fade is. */
        std::optional<std::vector<std::string>> levelTakenIn;

        /** And a scene's, whose it was before a fade of its own on itself took it: taken back by a hand moving it out of that fade. */
        std::optional<std::vector<std::string>> takenBeforeOwnFade;

        /*  THE CUE'S LEVEL LANE (namespace draft §20): a volume curve over the
            FILE, and the fourth term of this run's sum, beside `ownLevel`,
            `trim` and the DCAs. A term of THIS run's sum and of nobody else's:
            a group has no lane, and nothing inherits one (§4.12).

            `lane` is the points as `doc::readLevelLane` read them - at the arm,
            and again whenever the show's revision moves, so an edit reaches a
            sounding cue on the next tick (decision DB). `laneDb` is what they
            ask for this tick, read by `Runner::applyLanes` at the second of the
            file the voice will be at one slew from now (DC). Both a media run's
            only; nought and empty for every other kind. Never logged: the
            document is, and the sample clock a replay does not have is what
            says where in the file a voice was. */
        std::vector<doc::LanePoint> lane;
        double laneDb = 0.0;

        /*  WHAT A SEQUENCE'S JOIN DOES TO THIS RUN'S LEVEL (namespace draft §69,
            AOD): a fade-in from its own launch, a fade-out to wherever it was
            given, or both - a fifth term of the sum, beside `ownLevel`, `trim`,
            the DCAs and the lane, and walked into its children's sums as a
            group's own terms are, so a movie's locked sounds follow it. Never a
            fade job: a fade cue aimed at the run still moves `ownLevel`, and
            nothing it does takes this away.

            `joinIn` rises from the run's launch sample over `joinSamples`;
            `joinOut` falls from `joinOutFrom` over the same length. Both shaped by
            `joinCurve`, the sound edit's rule (§55). `joinDb` is what they give at
            the sample one tick ahead - the level the voice ramps to over the
            tick - worked out by `Runner::applyJoins`, and frozen once the run is
            on its way out, so a stop's own fade takes it down from where it is.
            Set by the hook that decides a join; never logged - the decision is
            (`run.joined`), and the samples a replay does not have are what say
            where a fade was. Off and nought for every other run. */
        bool joinIn = false;
        bool joinOut = false;
        std::int64_t joinOutFrom = 0;
        std::int64_t joinSamples = 0;
        double joinCurve = 0.0;
        double joinDb = 0.0;

        /*  WHERE THE FADE-IN STARTS when it is not the launch: a fade-out a Doh
            took back, rising again the way it fell (AOH). Nought is the launch. */
        std::int64_t joinInFrom = 0;

        /*  A MANUAL SEQUENCE'S JOIN (§69, GJ.4). `joinTriggered`: this member's
            launch has acted on the ones before it, once. `joinOutBy`: the
            member whose launch gave this one its fade-out, so a Doh of that GO
            can give it back. `joinStopAt`: the sample its fade-out has reached
            silence by, when it is stopped; `joinStopSent` once it has been. */
        bool joinTriggered = false;
        std::string joinOutBy;

        /*  THE SAMPLE A PICTURE CAME UP ON (§69, GJ.6), as `launchedAtSample` is
            a sound's: where its fade-in starts and where a manual act's next
            picture takes the place of the ones before it. Nought until shown. */
        std::int64_t shownAtSample = 0;

        /*  A RANGE'S CROSSFADED WRAP (namespace draft §69, AOJ, GJ.10): the
            crossfade, in samples, of the range sounding now - nought where its
            wraps are gapless - and the sample of the last wrap placed. With a
            crossfade a pass is shorter by it (`passSamples`), each wrap is a
            faded jump back to the in-point placed on the slot a horizon ahead,
            and the last pass plays to the out-point. */
        std::int64_t rangeFade = 0;
        std::int64_t wrapPlacedAt = 0;
        std::int64_t joinStopAt = 0;
        bool joinStopSent = false;

        /*  ITS LEVEL IS OWED TO THE VOICE AGAIN (namespace draft §69): set when
            the arm lands. A level worked out before the run had a track was
            recorded and not sent - nothing can be sent to a voice that is not
            there yet - and the host then applied the arm's own level; so the
            next pass sends it whether or not it changed. */
        bool levelOwed = false;

        /*  AND ITS EQ, DYNAMICS, MIXDOWN AND INSERTS (audit 2026-12-24, A60;
            namespace draft §184), for the level's own reason. The arm carries
            the cue as it stood when the arm was asked for, and the host puts
            that on the voice when the arm is done. An edit made while it was
            arming was sent to a voice not yet made up, and the arm's own
            settings then landed over it: the cue's row showed the new value,
            the Runner believed the voice had it, and the sound had the old for
            the whole cue - one run in eighteen of the EQ's driver, and likely
            the Windows `phase9a-fx` red. So what a pass sends to a run whose
            arm has not landed is owed again, and sent once more, whole, on the
            first pass after it lands. A cue nobody edits while it arms owes
            nothing and is sent nothing. */
        bool eqOwed = false;
        bool fxOwed = false;

        /*  What the arm carried and the cue let go of while it was arming, as
            (slot, parameter): put back to the preset once it lands (audit
            2026-12-26, B97). */
        std::vector<std::pair<int, int>> fxWithdrawn;

        /*  AND ITS SENDS' LANES (namespace draft §28): each a curve over the
            same file, by the bus its send feeds - the key a fade's moved
            send uses, so the two are found the same way (§26 PB). Read with
            the level lane, and `sendLaneDb` is what they ask for this tick,
            read one COEFFICIENT slew ahead (PZ): an offset on each send,
            added in `resolveRouting` after the lock's ride and the fade's
            moved value. A send with no lane has no entry; a media run's only. */
        std::map<std::string, std::vector<doc::LanePoint>> sendLanes;
        std::map<std::string, double> sendLaneDb;

        /*  AND ITS EQ'S AND DYNAMICS' LANES (namespace draft 153), by row -
            `eqB1Gain` - each the value itself over the file, and what they ask
            for this tick: the row's value while a curve is drawn, newer than a
            fade's moved value and the lock's ride (`movedWithLanes`). A row
            with no lane has no entry; a media run's only. */
        std::map<std::string, std::vector<doc::LanePoint>> paramLanes;
        std::map<std::string, double> paramLaneValue;

        /*  WHERE THE LANE IS READ BEFORE THE VOICE IS: the second of the file
            the voice will start at - the start offset, the second somebody
            jumped to, or the in-point of the slice it enters - recorded at the
            arm. `positionOrigin` is not it for a cue with slices, which the
            launch sets and the arm leaves at nought, and a lane read there
            would start a voice at the level of a second it never plays. */
        double laneStart = 0.0;

        /*  THE SLICE A VOICE IS STILL IN between a boundary's placement and its
            crossing. `advanceRanges` moves the slice's clock when it PLACES the
            boundary, a little early, which is right for the playhead - it waits
            at the incoming in-point - and wrong for a level, which would take
            the incoming slice's value before the sound had left the outgoing
            one. So the outgoing clock is kept here until the crossing: its
            origin, where it began and how long a pass of it is. `noSample` in
            `laneOutgoingAt` is "no boundary pending". */
        double laneOutgoingOrigin = 0.0;
        std::int64_t laneOutgoingAt = noSample;
        std::int64_t laneOutgoingPass = 0;

        /*  And, when the outgoing clock is a slice moved under itself (§33),
            its first pass and the file's second that pass began at; nought
            for an unmoved one. Kept for the same crossing. */
        std::int64_t laneOutgoingFirst = 0;
        double laneOutgoingFirstFrom = 0.0;

        /*  THE SPEED (namespace draft §22), a media run's only; one, and the
            identity, for every other kind.

            `ownRate` is what the voice plays at, as decided: the cue's `rate`
            at the arm, moved by an edit of it while the cue sounds (DW) and by
            a speed fade, which then holds it until it ends. `rateHeld` is
            whether one held it at the last pass, so the pass that finds it let
            go reads the cue again (`applyRates`).
            `rateSeen` is the cue's `rate` as last read, which is how an edit is
            told from nothing. `ratePlaced` is the last speed placed on the
            voice, and `rateNow` the readout: the speed at this tick's sample.
            `stretch` is the cue's mode at the arm (DV).

            `rateClock` is the run's speed as breakpoints on the SAMPLE axis -
            the same breakpoints placed on the voice, so the playhead, the lane
            and a range's boundary are read off the arithmetic the audio thread
            plays by (§22.4). Where the file had got to at the launch, at the
            slice's start and at the outgoing slice's start are kept, because
            the clock lets go of its past. Never logged: the document is, and
            the edits and fades that move a speed are. */
        double ownRate = 1.0;
        double rateSeen = 1.0;
        double ratePlaced = 1.0;
        double rateNow = 1.0;
        bool stretch = false;
        bool rateHeld = false;
        RateClock rateClock;
        double launchSource = 0.0;
        double rangeSource = 0.0;
        double laneOutgoingSource = 0.0;

        /*  BACKWARDS (namespace draft §41, WX, the author's pick): a speed below
            nought plays the file the other way. The clock above still counts
            the speed's SIZE - the reader goes on forwards, so the resampler and
            the stretcher read one unbroken stream - and `direction` is which
            way the file goes now. A run that turns, or bounces between a
            slice's points, is "bent": its file position is read from the last
            turn - `turnFile`, the file's second there, and `turnSource`, the
            clock's count there - rather than from the launch. `turned` says it
            has once played backwards, after which Go.dot ends it itself
            (`turnEndPlaced`, the stop it placed); `pieceStart` and `pieceEnd`
            are the file's seconds a cue with no ranges plays between. */
        int direction = 1;
        bool turned = false;
        bool bent = false;
        double turnFile = 0.0;
        double turnSource = 0.0;
        double pieceStart = 0.0;
        double pieceEnd = 0.0;
        std::int64_t turnEndPlaced = 0;

        /*  HOW LOUD IT LEFT ITS TRACK over the last tick, in dB below full
            scale (author, 2026-09-25: "On the sampler fader displays of the
            D700 can we have a post fader level meter too?"): the loudest
            sample the track's output stage sent, after its EQ, its inserts,
            the level and the hand's trim - so after the fader. `silentDb`
            while it has no voice sounding. A READOUT like `position`: taken
            on the tick thread from the player, never logged, and nought a
            replay could reproduce. */
        static constexpr double silentDb = -120.0;
        double meter = silentDb;

        /*  A PROCESS CUE'S PATCH, OR A SCRIPT CUE'S SCRIPT (§66), AS ITS HOST
            LAST SAW IT (namespace draft §51):
            starting, running, late or stuck; how many ticks it has been late;
            how many of its sends were dropped past the cap. READOUTS like the
            meter: written by the tick hook from the host, never logged, empty
            and nought in a replay - which runs no patch. A stuck patch is also
            a record, `process.stuck`, because it ends the run. */
        std::string processState;
        int processLate = 0;
        std::uint64_t processDropped = 0;

        /*  AND WHAT IT SAYS (PC.3): the last line its [print] - or Pd's own
            complaint - printed, and the last value on each name it sends to or
            hears, a line each, for the canvas. Readouts, as above. */
        std::string processSaid;
        std::string processPorts;

        /*  WHERE A TIMECODE RUN'S CODE HAS GOT TO (namespace draft §59): the
            label it reads now, `;` before the frames at drop-frame. Its start
            from the GO that fired it - a handler sets that, so a replay reads
            it too - and moved on by the tick hook once the code is placed, a
            READOUT like the meter: never logged, and left at its start in a
            replay, which runs no hook. Empty for every other kind. */
        std::string timecode;

        /*  THE EQ THE VOICE WAS LAST GIVEN (Phase 9a): the cue's twenty-three rows
            as they were carried by the arm, and as `Runner::applyEq` last
            pushed them. Kept on the run so a tick after an edit can say
            what changed for THIS run and push only that, and a tick with no
            edit compares nothing at all. Never logged: the rows are. */
        audio::EqSettings eq;

        /*  And its mixdown as the voice was last given it (namespace draft
            156), for the same question: what changed since. */
        audio::MixdownSettings mixdown;

        /*  Its dynamics stage and key as last given (namespace draft §141), as
            `eq`; and the deepest reduction the stage applied over the last
            tick, in dB - a READOUT like `meter`, never logged. */
        audio::DynSettings dyn;
        audio::KeySource dynKey;
        double reduction = 0.0;

        /*  THE INSERTS THE VOICE WAS LAST GIVEN (Phase 9a, PR 9a.8): one per
            entry of the show's set in chain order, as the arm carried them and
            as `Runner::applyFx` last pushed them. Kept for `eq`'s reason. */
        std::vector<FxSetting> fx;

        /*  WHAT A FADE MOVED TONIGHT (namespace draft §26, 2026-10-03): this
            run's sends, EQ numbers and plugin values a fade has carried
            somewhere, by entry - `send/<bus>`, `eq/<row>`, `fx/<plugin>/<n>` -
            held until the run ends (OZ). Over the document and the lock's
            ride, in `resolveRouting`, `eqOf` and `fxOf`. Never logged: the GO
            that fired the fade is, and a replay moves them again. */
        std::map<std::string, double> moved;

        /*  A SAMPLER MEMBER'S STRIP (PRD §3.27, Phase 6): the fader or pad this
            run holds - or waits for, while another group's clip finishes on
            it. The claim itself is in `claims` and `pending` like any slot's;
            this says which one is the strip, so a press can find the run and
            a readout can say which fader a sound is under. Empty on every run
            that is not a sampler member. */
        std::string strip;

        /*  Whether this run is a member of a sampler group, which changes one
            refusal: a member that finds every track busy WAITS for a voice
            (decision Z, 2026-09-23) - the word `voice` in `pending` - instead
            of failing `no-track` at entry as a cue fired by GO does. */
        bool sampler = false;

        /*  A MOVIE'S SOUND ARMED WITH ITS BANK (namespace draft §49, ABA): under
            a movie that is a sampler member, it waits for a voice as a member
            does - `voice` in `pending`, its movie reading pending too (ABH) -
            rather than failing `no-track`. It holds no strip: its movie does. */
        bool waitsForVoice = false;

        /*  EVERY VOICE WAS TAKEN AND ONE WAS BEING CUT (audit 2026-12-26, B101):
            armed again until it is free. */
        bool waitsForCutVoice = false;

        /*  A PAD IS DOWN ON IT: pressed and not yet released, for a clip whose
            `release` is hold. While it is held a press from any other origin
            is a no-op, and so is that origin's release (PRD §3.27): the hand
            that started it owns it. */
        bool held = false;
        std::string heldBy;

        /*  SOLOED ON ITS STRIP (author, 2026-09-25: "The solo switch could be
            engaged on a track to prevent other faders in the bank to
            trigger"): while it holds, a press on any other strip of its bank
            - a touch, a pad, a fire by name - starts nothing. It lets go by
            itself when the clip stops (`soloCanHold`), so a solo left on
            never outlives the clip it protected. Run-local, as `held` is: a
            performance, never an edit to the show. */
        bool solo = false;

        /*  ON A SAMPLER GROUP'S RUN: taken over by another sampler group
            arming with `takeover=group`. A closing group launches nothing
            new, plays out what is playing and ends each idle member so its
            strip hands over at once - eviction is a close, not a kill
            (§3.9e) - and completes, footer and all, when its last member has
            ended. */
        bool closing = false;

        /*  ON A SAMPLER GROUP'S RUN: the strips another group has taken from
            it under `takeover=strip`. The group re-arms nothing on them, and
            a group that has lost every strip completes. A refresh - GO on the
            group again - claims them back. */
        std::vector<std::string> lostStrips;

        /*  ON A POOL'S RUN (namespace draft §168, BQT): the run that holds the
            pool's strip, its members armed under it - one holder a strip, as
            for a single clip. Where the pool is in its members and the clip
            its last press started, so the next press plays the next member
            and `earlier` knows what to take out. RUNTIME ONLY (§4.10, BQW): a
            bank armed afresh makes a fresh pool run, at its first member; the
            document never holds where a pool had got to. */
        struct Pool
        {
            bool on = false;                ///< this run is a pool's
            std::size_t next = 0;           ///< the member, by its place among the pool's, the next press plays
            std::string lastStarted;        ///< the member run the last press started, or empty
            std::string lastStartedCue;     ///< that member's cue, which outlives its run (§168, P.3)

            /*  A SHUFFLED POOL'S QUEUE (§168, BQV): the members its next
                presses play, in order - what is left of the round in progress
                and the round drawn after it. Appended to by `run.round`'s
                handler and taken from by a press, so a replay, which draws
                nothing, plays the order the night played. Empty while the pool
                plays its members in their order. */
            std::vector<std::string> round;

            /*  THE HOOK'S OWN: the round it has asked for, by the run's
                `iteration` that round will be - so a draw on its way to the
                handler is not asked for twice. Never read by a handler. */
            int roundsAsked = 0;

            /*  A READOUT, mirrored by the hook a tick at a time and never
                logged: every member once, in the order the next presses play
                them - published as the pool run's `round`, so the run pane
                says which plays next. */
            std::vector<std::string> upcoming;
        };

        Pool pool {};

        /*  How many blocks the launch was late by, when GO arrived before the
            arm had finished. Zero is the ordinary case and the number is worth
            having: it is the difference between "GO is instant" as a claim and
            as a measurement. */
        int late = 0;

        /** From `runError`, when `state` is failed. Empty otherwise. */
        std::string error;

        //======================================================================
        /*  RANGES (§3.24). A media cue may carry a list of regions of its file,
            each armed into a launcher slot of its own, and what it plays is the
            list rather than the whole recording.

            The two published values are of DIFFERENT KINDS, and the difference
            is §3.15's: entering a range is a transition, so it is an event and
            a logged command; which pass of it is playing is a continuous
            readout, so it is computed and never logged. A four-hour bed would
            otherwise write a record every few seconds for something nobody
            decided. */

        /*  Which range is playing, from nought - or -1 for a run that is not in
            one, which is every kind but media and a media cue with no ranges.

            Written by `run.range`'s handler, which is what makes it reproduce:
            the scheduler submits that record when it PLACES the boundary, so a
            replay is told which range every run was in at every tick without
            any audio to look at. */
        int range = -1;

        /*  Which pass of that range, from one; nought when there is no range. A
            READOUT, like `position`: computed from the sample counter on the
            tick thread and never logged. */
        int rangeIteration = 0;

        /*  The sample the current range's FIRST pass began at - the launch for
            range nought, and the placed boundary for every range after it.

            Scheduler bookkeeping rather than model state, like
            `launchedAtSample`: the pass arithmetic is a division from here, and
            a replay never does it because it has no sample counter. BELOW NOUGHT
            for a slice carried on that began before the count did; `noSample`
            before any. */
        std::int64_t rangeStartedAtSample = noSample;

        /** Whether a slice's clock runs: one of the cue's ranges was entered. */
        bool inASlice() const noexcept { return rangeStartedAtSample != noSample; }

        /*  How many passes the current range was asked for when it was entered,
            and how long one pass is in samples. Both RE-READ at every boundary
            rather than copied at launch, which is decision L's
            edit-at-next-iteration (author, 2026-09-06): a `loops` changed while
            the range plays is honoured from the next boundary. */
        int passesWanted = 1;
        std::int64_t passSamples = 0;

        /*  The boundary this run has already placed, or -1. Placing the same
            instant twice would queue a second stop onto a handle that already
            has one, and LaunchHandle keeps ONE queued state - the second would
            replace the first, which for a stop-and-play pair means the play
            gets thrown away. */
        std::int64_t boundaryPlacedAt = -1;

        /*  An `advance` was asked for: the range playing now finishes the pass
            it is on and then leaves, whatever its loop count said. §3.24's verb,
            and the only way out of a range that loops for ever.

            Cleared when the boundary is placed, because a second advance during
            the same pass is the same instruction and not two of them. */
        bool advanceRequested = false;

        /*  WHICH SLICE THE ADVANCE IS AIMED AT, by its place in the playlist,
            and -1 for the one after this (author, 2026-09-22: a transport cue
            may name a slice as well as ask for the next).

            A BED IS SENT TO ITS OUTRO FROM WHEREVER IT HAS GOT TO, which on a
            loop that never ends is the difference between a gesture and a
            wait: stepping through four slices to reach the fifth means four
            passes of whatever each of them is. The pass it is on still
            finishes first - that is what makes an advance graceful and it is
            the same boundary either way; only the destination differs. */
        int advanceTo = -1;

        /*  AND THE CUE TO FIRE AS THE PASS ENDS (namespace draft §100, AYN; the
            author, 2026-10-20, of a vamp: "the following cue triggered when the
            loop completes"): the cue after the transport cue that asked, the
            list it is in when it is a list's - fired there as GO would fire it,
            standby moving past it - and the GO it fires under, for Doh!. Empty
            when the advance asked for nothing more. */
        std::string thenNextCue;
        std::string thenNextList;
        std::uint64_t thenNextCause = 0;

        /*  The last range's end has been placed, so the silence that follows is
            the cue finishing rather than a gap between two ranges.

            WITHOUT THIS A RANGED CUE ENDS AT ITS FIRST BOUNDARY. `observeEdges`
            ends a run on the edge from sounding to not, and at a boundary the
            outgoing slot stops in the same block the incoming one starts - but
            the tick that polls them is 20 ms wide and a block is a fraction of
            that, so a poll can fall between and see neither playing. The run
            would report itself done with two ranges still to play. */
        bool rangesFinished = false;

        /*  THE SLICES AS THE VOICE PLAYS THEM (namespace draft §33, the
            author's ruling of 2026-10-06: a loop end moved while the loop
            sounds is heard at once).

            `armedSlices` is each slot's clip as the arm wrote it, which is
            never written again while the cue sounds - a clip's loop range is
            on Tracktion's restart list. `playingSlices` is what each slot
            plays now: the clip's, or where a move has put it. Every piece of
            arithmetic that says where the sound is reads these, never the
            document, which can be ahead of the voice by a tick or by an arm.
            Both filled at the arm; a media run's only. */
        struct SlicePoints
        {
            double in = 0.0;
            double out = 0.0;
            bool pingPong = false;      ///< the slice bounces between its points (§41)
        };

        std::vector<SlicePoints> armedSlices;
        std::vector<SlicePoints> playingSlices;

        /*  The range sounding now, by its identifier: an edit to it moves the
            slot under it; deleting it lets it finish its pass (decision L). */
        std::string soundingSlice;

        /*  ITS BOUNCE TURNED ON OR OFF in the document and not yet in the
            voice (namespace draft §41, BCX): `Runner::flipBounce` places it
            once it can be placed with no step. Cleared when the slice is left. */
        bool bounceOwed = false;

        /*  THE CLOCK OF A SLICE THAT WAS MOVED UNDER ITSELF. A move lands
            wherever the file is - part-way into a pass - so the first pass of
            the moved loop runs from there to its new out, and only the passes
            after it are the loop's length. `firstPassSamples` is that first
            run, in samples, from `rangeStartedAtSample`, beginning at the
            file's second `firstPassFrom`; nought is "no move", and the first
            pass is then an ordinary one from the in-point - which is every
            slice that nobody moved. `passesBefore` are the passes of the slice
            played before the move, still counted towards its `loops`. */
        std::int64_t firstPassSamples = 0;
        double firstPassFrom = 0.0;
        int passesBefore = 0;

        /*  WHERE THE SLOT'S READER COUNTS from, at `rangeStartedAtSample`: in
            seconds of the file, counted on through every pass as patch 0002's
            loop reader counts - the clip's in-point when a slice is entered,
            and where a move landed after one. A move is placed in those terms. */
        double readerAtSliceStart = 0.0;

        /*  The last move placed on the sounding slot, and the reader position
            it was placed at, until the reader's word on it is in: a move the
            reader met late moves the clock to where it applied it. */
        std::uint64_t loopMove = 0;
        double loopMoveFrom = 0.0;
        std::int64_t loopMovePlacedAt = 0;

        /*  The show's revision this run's slices were last compared at. */
        std::uint64_t slicesRevision = 0;

        /*  AN ARMED CUE WHOSE POINTS WERE EDITED before its GO: armed again
            once the edits stop (namespace draft §33), from the tick they last
            moved. -1 for none. */
        std::int64_t rearmEditedAt = -1;
        double armedStartOffset = 0.0;

        /*  AND A PAD'S SLICE AS ITS VOICE WAS GIVEN IT AT THE ARM (namespace
            draft 181, BUW): in, out and passes, which the voice keeps until
            it is armed again - so an armed pad whose slice or whose passes
            were edited is found behind, as a file's points are. */
        double armedTakeIn = 0.0;
        double armedTakeOut = 0.0;
        int armedTakeLoops = 1;

        /*  The first pass of the slice playing now, in samples, and the file's
            second it starts at: a moved slice's own, an unmoved one's the
            ordinary pass from the in-point. */
        std::int64_t firstPass() const noexcept         { return firstPassSamples > 0 ? firstPassSamples : passSamples; }
        double firstFrom() const noexcept               { return firstPassSamples > 0 ? firstPassFrom : positionOrigin; }

        //======================================================================
        /*  THE TREE. A group run is the live instance of a group, and its
            members are runs of their own with it as their parent.

            RUNS AND NOT CUES, because the same cue can be a member of a group
            that is running twice - a shuffled loop plays it in round three and
            again in round five - and "which one finished" has to have an
            answer. §3.6's completion table is read off this: a sequence group
            advances when its current child is `done`, and is itself done when
            the last one is.

            The parent is an identifier rather than a pointer for the reason
            everything else here is: `RunTable` is a vector and a vector moves. */
        std::string parent;
        std::vector<std::string> children;

        /*  WHICH PART OF ITSELF A GROUP RUN IS IN - its own entry, its header,
            its members, its footer - mirrored here from the job that holds it
            so a client can watch it.

            A READOUT, like `position` and `rangeIteration`, and not a model
            input: the scheduler decides the phase and this is a copy for
            looking at. So it is never logged, and a replay - which runs no
            scheduler at all - leaves it empty, exactly as it leaves the other
            two. Empty on every run that is not a group.

            §12.2 drew this node and nothing ever published it; the console has
            been rendering an empty string in its place since the day the group
            scheduler landed. */
        std::string phase;

        //======================================================================
        /*  THE SLOTS THIS RUN HOLDS, AND THE ONES IT IS STILL WAITING FOR.

            PRD §3.9e's shared rules, and they are the whole of what the four
            slot kinds have in common: a claim on a busy slot is neither a
            failure nor a race - it lands when the holder's run ends - and the
            claimant shows *pending* meanwhile, in words rather than colour.

            KEPT ON THE RUN AND NOT IN A TABLE OF THEIR OWN, which is the same
            answer the voice allocator already gives: `isTrackBusy` asks the
            runs whether anybody holds a track rather than keeping a second
            record of it, because a second record is a second thing to keep in
            step and the one that is wrong is always the copy. Who holds a slot
            is therefore a scan, and it is the same scan on a replay.

            A VOICE IS NOT IN HERE. It is `track`, where it has been since
            Phase 2. One mechanism does not oblige one data structure.

            Both are released when the run reaches `done` or `failed`, which is
            exactly when `holdsTrack()` stops being true - so the claim's
            release and the voice's are one rule in two places, rather than two
            rules that will one day disagree. */
        std::vector<std::string> claims;
        std::vector<std::string> pending;

        /*  Something this run did less of than it meant to, and carried on.

            NOT A WEAKER `error`. An error is a run that did not do what it
            said; a warning is a run that did something smaller and is still
            going. `no-channel` is a cue that lost an exclusive rack channel and
            played dry, which §3.9e calls DEGRADE and which is the entire point
            of that policy: reporting it as a failure would either stop the
            scene or teach an operator to ignore the state that means stopped. */
        std::string warning;

        /*  HOW FAR AHEAD THIS RUN HAS BEEN GOT READY, from `preparedness`, or
            empty for `idle`.

            Published at `/godot/cue/<cue>/prepare` rather than on the run,
            because the row is where the operator is looking. Cleared when the
            run stops being a preparation and becomes a performance - which is
            GO, and is the moment the answer stops being about the future. */
        std::string prepare;

        /*  WHAT THE TARGET HELD BEFORE THIS RUN WROTE TO IT, and where.

            The other half of §13.1's bargain: a value pre-sent ahead of a GO
            has to be restorable, and this is the thing it is restored TO. Read
            off the target before the write - `OscJob::reading` - and kept here
            because the job is gone long before the pointer moves away.

            Spelled as a log ATOM rather than held as a typed value, which is
            the same grammar the document and the log use: a restore is sent as
            an ordinary `node.set`, so what a replay reproduces is the write
            rather than a private field of the engine's.

            Empty for every run that pre-sent nothing, which is nearly all of
            them. */
        std::string restoreAddress;
        std::string restoreAtom;

        /*  AND WHAT IT WROTE THERE, as the mounted tree took it (2026-10-02,
            K5's review, namespace draft §23.16): a put-back after a clock move
            or a settings operation is made only while the tree still holds
            this - a value somebody wrote since is newer, and is left. A hook's
            field, as the two above; empty in a replay. */
        std::string preSentAtom;

        /*  WHERE IN THE FILE THIS RUN BEGINS, BECAUSE SOMEBODY JUMPED THERE.

            §3.13's load-to-time: an operator asks for the show as it was two
            minutes into a scene, and the cue that was playing has to start two
            minutes in. ENGINE STATE AND NEVER THE DOCUMENT (§4.10) - the show
            says where a cue starts, and `media/startOffset` is that decision;
            this is where an operator jumped to, which is a fact about a
            rehearsal.

            Nought means "wherever the cue says", which is every run that was
            not made by a jump. */
        double startOffset = 0.0;

        /*  AND WHICH RANGE IT ENTERS. A cue with ranges is a playlist over one
            file (§3.24) and each range is armed into its own launcher slot, so
            landing in the middle of a scene means launching slot `r` rather
            than slot nought - which is what every launch did before there was
            anywhere else to jump to. */
        int startRange = 0;

        /*  AND HOW FAR INTO IT (2026-10-02, K8's review, namespace draft
            §23.17): seconds of the slice's file since its first pass began, the
            passes not wrapped - `slicePlayed` as an Esc found it. A bed Esc
            paused inside a looping slice carries on there: the arm starts the
            slice's clip that far into its loop, and the launch dates the
            slice's start back by it, so the pass count, the playhead, the lane
            and the boundary all go on from the pass it was in. Nought for every
            run an assertion did not carry on. */
        double sliceFrom = 0.0;

        /*  WHERE ITS ARM BEGAN, in seconds of the file (K8's review): the run's
            own offset when a jump, a seek or a resume gave it one, and the
            cue's `startOffset` as it was when the run was made otherwise.
            Written by the handlers that make and move a run, never read off the
            document later - an edit of the cue's offset while the run sounds is
            the next run's (§4.10). What a pause counts from when it has no
            playhead to read. */
        double armedOrigin = 0.0;

        /*  ARRIVES OVER A DE-CLICK (K8's review; namespace draft §24, GQ): a
            run made to carry a sound on mid-file - the resume of a bed Esc
            paused - is armed at silence and brought up to its level over a
            tenth of a second from the tick its launch is placed, so the cut
            into the middle of a waveform is not heard as a click. Set by the
            handler that makes the run. `deClickTo` - the level it comes up to -
            and `deClickOwed` are the arm's and the scheduler's bookkeeping,
            never logged: levels are not, and the ramp submits nothing. */
        bool deClick = false;

        /*  CARRIED ON BY A PERSISTENT ASSERTION (K8; namespace draft §151, BKK):
            `startOffset`, `startRange` and `sliceFrom` are where Esc paused it.
            A movie's job reads its playhead from them rather than from the cue,
            and hands them to its locked sounds. Set by the handler that makes the
            run. */
        bool resumed = false;
        double deClickTo = 0.0;
        bool deClickOwed = false;

        /*  A RUN DOH! CARRIES ON (2026-10-02, D2, namespace draft §24): made at
            the point a Doh paused its cue - the standby's arm of it, or the
            seat the corrected GO makes - with no pre-wait, and arriving over
            the de-click above at `arrivalDb`, the level it had at the press
            rather than its cue's, then carrying on into `arrivalThen`, the rest
            of a fade its scene had moving then (HG). Written by the handler
            that makes the run, before its arm, so the arrival is the run's own
            whatever launches it - the corrected GO, a seek, a fire by name. A
            run with `resumes` and no launch evidence is a RESUME ARM, and only
            that: what a later drop of the resume revokes. A mic run takes the
            de-click as its gate's fade-in, its input being its arrival. */
        bool resumes = false;
        std::optional<double> arrivalDb;
        std::optional<FadeSegment> arrivalThen;

        /*  HOW LONG IT TAKES TO ARRIVE, in ticks - nought for the de-click
            (2026-10-03, Doh! D3, namespace draft §24.13): a cue the GO had
            STOPPED, made again by a Doh where it would be now, fades back in
            over the panic fade (the author, 2026-09-30, (d)); a mic's gate
            opens over the same. Written with `resumes`, by the handler that
            makes the run. */
        int arrivalTicks = 0;

        //======================================================================
        /*  THE WAITS, IN TICKS, COPIED FROM THE CUE WHEN THE RUN IS CREATED.

            Copied rather than looked up, so that editing a cue under a run that
            is already waiting changes the NEXT run and not this one - the same
            rule §4.10 applies to every other authored value a run instantiates.
            (A group's mode and advance are deliberately not copied: §3.6 says a
            mid-run toggle takes effect at the next member boundary, which means
            reading them there.)

            In ticks rather than seconds because that is the clock every
            deadline in the engine is kept in, and converting once at creation
            is one place to be wrong instead of one per tick. */
        int preWaitTicks = 0;
        int postWaitTicks = 0;

        /*  When the wait it is in comes due, as an ABSOLUTE tick.

            The `FadeJob::stopsAtTick` shape, for the reason that one gives:
            nothing between here and there can move it. Meaningful only while
            `state` is `waiting` or `postWait`.

            It is computed in a command HANDLER, from the command's own tick,
            and never from the Runner's idea of the current tick - a handler
            runs during a replay and the hooks do not, so the Runner's tick is
            zero there and a deadline built on it would be due immediately. */
        std::int64_t dueTick = 0;

        //======================================================================
        /*  ROUNDS. A group plays its members in rounds - one round is one pass
            through them - and `loops` says how many. Everything here belongs to
            a group run and is left at its default by every other kind.

            THE ROUND IS MATERIALISED RATHER THAN COMPUTED, which is what makes
            a shuffled show reproduce. It is drawn once, written into the log as
            `run.round`, and read back from there on replay - so the random
            number generator is consulted on the night and never again. */
        std::vector<std::string> round;

        /** Which round is in progress, counting from one; 0 before the first. */
        int iteration = 0;

        /*  WHEN THE ROUND IN PROGRESS BEGAN, AND WHEN THE FIRST ONE DID, as
            ticks (K9, 2026-10-02, namespace draft §23.18). Stamped by
            `run.round`'s handler from its own tick - the one place a round
            begins, live and on replay - and by the seat that puts a run in a
            round without drawing one, which moves them with the scene's own
            `launchRequestedAtTick` when it re-dates the scene. What a seek of
            a scene the walk cannot time reads: the round's second is the
            scene's second less the first, and a scene with a header has not
            reached its members before the second. Nought before any round. */
        std::int64_t roundStartedAtTick = 0;
        std::int64_t firstRoundAtTick = 0;

        /*  How many rounds this run will play, copied from the group when it
            started - so an edit to `loops` changes the next run and not this
            one, the same rule the waits follow. Zero is for ever. */
        int iterations = 1;

        /*  The members dropped from this run, and it is RUN-LOCAL by design
            (§3.6): what an operator does at 22:40 when one of eight ambiences
            is wrong tonight. It evaporates with the run, because it is not an
            edit to the show - tomorrow the cue is back. */
        std::vector<std::string> pruned;

        /*  What the rounds are drawn from. The group's own seed when it has
            one, and a fresh one otherwise - drawn when the run starts and
            written into the log, so a shuffled night reproduces exactly and is
            still different from the next one. */
        std::int32_t seed = 0;

        /*  A boundary this run is to stop at, or empty: "member" for the end of
            the one playing now, "iteration" for the end of this round.

            ENGINE STATE AND PUBLISHED NOWHERE, like the three below it. It is
            set by a stop that asked for a graceful exit and read at the next
            boundary; a client watching the group sees the group still playing,
            which is exactly what is happening. */
        std::string stopAfter;

        /*  WHERE A GROUP RUN IS TO START, when the pointer was not on its
            first member. A cue identifier, and always one of this group's own
            members - so descending three levels sets it on three runs, each
            naming the member that the level below is inside of.

            ON THE RUN RATHER THAN ON THE JOB, which is the point. GO creates a
            run for every manual group between the pointer and the list, because
            the record has to carry all of them and a replay never draws an
            identifier of its own - but it FIRES only the outermost, and each of
            the others is started by its parent's job at the moment §3.6 puts
            it, which is after that parent's header. A job that does not exist
            yet cannot be told where to enter; the run it will belong to can.

            Empty means the first member, which is the ordinary case: the
            pointer descends to member one and GO there is what created the
            group. */
        std::string enterAt;

        /** A GO has happened and the launch has not been placed yet. */
        bool launchRequested = false;

        /*  The tick that GO was applied on, so that lateness can be MEASURED.

            `run.late` has been declared, documented and tested since PR 2.3 and
            nothing has ever produced it, because `launchIfDue` has no way to
            know what the launch instant SHOULD have been - it computes one from
            the tick it happens to run on, which is by construction never late.
            The difference between that tick and this one, in blocks, is the
            number the command was written for. */
        std::int64_t launchRequestedAtTick = 0;

        /*  The tick it reached `done` or `failed`, or -1 while it has not.

            Set in the handler that finishes the run, so it is the same number
            live and on replay. Retention reads it - see `retentionTicks`. */
        std::int64_t endedAtTick = -1;

        /** The audio side has confirmed a voice and made the media ready. */
        bool armConfirmed = false;

        /*  A MIC RUN'S FADE-IN, copied at its arm (Phase 9b): how long its
            channel's gate takes to open at the launch. */
        double fadeIn = 0.0;

        /*  A MIC RUN WAITING FOR ITS CHANNEL, armed with no track (decision
            CM): set when the claim queued, cleared when the tick asks for the
            arm again once the claim has landed - which it asks once. */
        bool waitsForChannel = false;

        /*  A MIC RUN ON A SAMPLING CHANNEL (Phase 9c): GO asked for before the
            channel was its to act on - `onGo` is acted on when the claim lands
            - and the `through` last told the audio side, -1 for never. */
        bool takeOnGoPending = false;
        int throughSent = -1;

        /** The sample the launch was placed at. Zero before it is placed. */
        std::int64_t launchedAtSample = 0;

        /*  THE STREAM HELD BACK (namespace draft §70): how many samples after
            it is due this run's sound, or its picture, is placed - the cue's
            `delay` and `delayBy`, a locked sound's its movie's (AOR). Read
            once, the first time either is placed, and kept for the run's life,
            so a seek, a speed change, a chase and a resume keep the same lag
            (AOT). At most one of the two is ever more than nought. */
        bool delayRead = false;
        std::int64_t soundDelay = 0;
        std::int64_t pictureDelay = 0;

        /*  A TIMELINE GROUP'S LINE-UP (namespace draft §140, BHH, the author's:
            "a timeline group property with a toggle in the inspector"), on the
            GROUP's run: the longest delay the plugins of any one member declare,
            in session samples. Read once, when the first member is placed, and
            kept for the run's life - a plugin that loads half way through a
            timeline does not move the members still to come against the ones
            already sounding. A fact of this machine, never in the document. */
        bool lineUpRead = false;
        std::int64_t lineUp = 0;

        /*  HOW FAR AHEAD OF THE RECORD CLOCK ITS LAUNCH WAS PLACED, seconds
            (namespace draft §58, RD.9): a follower's sound placed on its
            leader's sample sounds this much before its own tick grid would
            have put it, the delay the leader's records are applied at; a
            summary laid against the leader's takes it back off the playhead
            (`Runner::summaryNow`). Nought for every launch that was not mapped
            - a leader's, a lone machine's, a follower's before its map was
            trusted - and on a replay, which places none. A sound whose sample was
            decided before its launch - a seat's, one moved into its file - has
            it decided with that sample (`recordLagFixed`), whatever the map
            says by the time the launch is placed. */
        double recordLag = 0.0;
        bool recordLagFixed = false;

        /*  NOT BEFORE THIS SAMPLE (namespace draft §58, RD.8): a sound a
            follower was seated with is armed cold, and armed at the second the
            leader's sound will have reached at this sample - a few ticks on,
            time for its disk to answer - so it is launched here and not as soon
            as it is ready, and starts where the leader's is. Nought for every
            other run; nought again once the launch is placed. A hook's, as the
            launch is: a replay places none.

            AND A TIME GROUP'S MEMBER ON THE CODE'S SAMPLE (namespace draft §60,
            TG.7): asked for a launch horizon and two ticks ahead of the sample
            the code reaches its time on, and launched there - a picture's
            appearance placed there too (`advanceVideo`), and a movie's locked
            sounds with it. */
        std::int64_t launchNotBefore = 0;

        /*  THE SAMPLE A SOUND CROSSED ITS LEVEL ON, WHEN A SOUND PRESSED IT
            (namespace draft §168, BQO): the `trigger.heard` record's own, set
            by the press it made - a launch asked for, or a restart - and -1 for
            a press of any other kind, which sets it back. `launchIfDue` places
            the launch a constant lead after it (`Runner::soundLeadSamples`), so
            the delay from the sound to the clip is the same every time rather
            than whatever tick the crossing fell in. Handler state, from the
            record: a replay holds the same sample, and the same lead after it
            is the same launch. Kept after the launch, as what pressed it. */
        std::int64_t heardSample = -1;

        /*  ON THE BEAT GRID (namespace draft §122, BEB-BEC): the cue's
            `quantise`, copied at the fire as the waits are; `gridBeat` the beat
            of the grid this run waits for, -1 for none; `onGrid` that it was
            launched on the grid, which is what keeps the grid live; and
            `anchorsGrid` that its launch is the grid's anchor. Handler state,
            every one: the wait they lengthen is a pre-wait, so a replay waits the
            same ticks; the sample a hook places the launch on is the hook's. */
        std::string quantise;
        double gridBeat = -1.0;
        bool onGrid = false;
        bool anchorsGrid = false;

        /*  How far into itself one that anchors the grid starts, in seconds of the
            room: the bars count from its top, and not from where a load or a Doh! has it
            begin (audit 2027-01-02, C47). Nought for one that starts at its top. */
        double gridSeconds = 0.0;

        /*  A SOUND THAT FOLLOWS THE TEMPO (namespace draft §123, BEK): the
            cue's `followTempo`, copied at the arm beside its rate, and the
            factor the grid's tempo over the show's puts on its speed, set each
            tick by `gridTick` - one for a sound that does not follow, so its
            voice is bit for bit what it always was. */
        bool followTempo = false;
        double tempoFactor = 1.0;

        /*  ITS `launchNotBefore` IS A SEAT'S, NOT YET MISSED (RD.8): a sound
            whose cold arm answers after that sample is moved into its file by
            the lateness (`launchIfDue`), rather than started late from the
            offset the sample was worked out for; a timecode is moved on by
            whole frames. Set again by the move while tries are left, cleared
            by the launch. */
        bool seatSample = false;

        /*  HOW MANY TIMES IT HAS BEEN MOVED for that (`launchIntoFile`;
            namespace draft §197, BXO): each move arms it again, and the disk or
            the machine that was late once may be again. Nought once launched. */
        int seatTries = 0;

        /*  THE COUNT WHEN ITS ARM WAS LAST ASKED FOR, by a seat or by that move:
            how long the disk took is what the next move leaves it. Nought where
            neither asked. */
        std::int64_t seatAskedSample = 0;

        /*  WHERE A CODE PLACED THIS RUN'S START (namespace draft §60, TG.7):
            the Go.dot sample a time group's code says it begins on - a member's
            time and its pre-wait, or a scene member's offset from there - set by
            the hook that asks for it, before the record that fires it, and kept
            after the launch is placed, so the launch can be measured against
            it: one that lands later says so (`run.late`), as a cold GO does. A
            scene placed on the code hands it to its job (`GroupJob::codeSample`)
            when it fires. Nought for every run the code did not place - a GO, a
            name, a seat - and on a replay, which places nothing. */
        std::int64_t codeSample = 0;

        /*  HOW A TIME GROUP'S MEMBER KEEPS UP WITH ITS CODE (namespace draft
            §60, TG.8; `run/chaseError`, `run/chaseState`): how far it was out of
            step when the hook last measured it, in milliseconds, ahead when
            positive, and the word for what it is doing - `free` for a member
            that plays on at its own speed, `inStep`, `catching`, or `jumped` on
            the tick it jumped. READOUTS, written by the tick hook from the code's
            line and Go.dot's own clock, never logged: a replay, which measures
            nothing, leaves them where a run starts them. Empty and nought for a
            run no time group holds. */
        double chaseError = 0.0;
        std::string chaseState;

        /*  AND HOW FAST IT IS MADE TO RUN TO KEEP UP (namespace draft §60,
            TG.9; AIF, AIG, AIS): what its own speed is multiplied by on the
            voice - a sound's `ownRate`, a movie's rate - while it chases by
            `varispeed` or `timestretch`: the code's speed, times a correction
            of at most `sync/chaseRate` while it catches up (timecode/Chase.h).
            A FACTOR AND NOT A SPEED, so that a speed fade on the cue keeps
            moving `ownRate` as it always has and the chase rides on top of it,
            multiplied rather than replacing it - and so that a run nobody
            chases, at one, places exactly the speed it always did, bit for bit.
            One for a free runner, a jump chaser and a code that has stopped
            (AIG: a chaser keeps playing at its own speed). `chaseCorrecting` is
            the law's hysteresis, carried from one tick to the next: whether it
            is catching up, or holding the code's speed inside the tolerance.
            Both derived each tick from the code's logged line and the run's own
            clock, never logged, so a backup applying the same lines and a
            replay (which places no speed at all) agree with what was heard. */
        double chaseFactor = 1.0;
        bool chaseCorrecting = false;

        /*  Whether the last poll saw it sounding. The edge from true to false
            is what ends a run - a launcher clip stops itself at the end of its
            length, so this is the ordinary finish as well as how a stop is
            noticed. */
        bool sawPlaying = false;

        /*  Whether this run was KILLED rather than stopped, which for a group
            decides whether its footer runs.

            §4.4 draws the distinction before Phase 10 builds the keys for it.
            Esc is graceful: it stops what is running and RUNS FOOTERS, "the
            same code path as normal completion, entered early - a group aborted
            at 04:12 releases its channels and kills its LFOs exactly as it
            would have at 06:00". Double Esc is immediate and skips them.

            A stop cue is the first; `run.kill` is the second. Both write
            `stopping`, because both are true statements about the run - so the
            state alone cannot say which was meant, and this is what does.

            A GROUP PASSES THE DIFFERENCE DOWN (2026-09-30, namespace draft
            §23): stopped, it stops its members and they run their footers;
            with this set, it kills them. It used to kill them either way, so
            Esc ran the footer of the outermost scene and of nothing inside it.
            And it is READ FROM ABOVE by the hooks (`Runner::underAKill`): a
            member's own mark arrives a tick after its group's, and in that tick
            it is already being killed. */
        bool skipFooter = false;

        /*  WHETHER `run.kill` ENDED IT, which `skipFooter` alone cannot say
            because a double Esc (`run.killAll`) sets that too and never this.
            The persistent assertion reads it (§3.29, decision S): a kill on a
            persistent run suspends the assertion for the session, until a
            load-to-time re-solves - so the operator never fights the machine
            over a bed they just stopped - while a double Esc suspends nothing
            and the next GO restores the section. Written by the handler, so a
            replay has it.

            ONE EXCEPTION, KNOWN AND NOT YET RULED ON (namespace draft §23.2): a
            group a double Esc kills still ends its members with `run.kill`, so
            they carry this mark - and a persistent cue sounding as one of them
            would be suspended by the double Esc. */
        bool killed = false;

        /*  Started by the persistent assertion rather than by anybody. Published
            as `run/asserted`, so a running pane can tell a sound the operator
            started from one the machine put back. */
        bool asserted = false;

        /*  WHETHER A `run.seek` SENT NOW WOULD MOVE IT (K9, 2026-10-02,
            namespace draft §23.18), published as `run/seekable` so the clients
            offer a scrub exactly where the engine honours one rather than each
            keeping its own copy of the rule. A READOUT, like `phase`: mirrored
            every tick by a hook from `Runner::seekableNow`, the function the
            seek's handler asks, never logged, and false through a replay. */
        bool seekable = false;

        /*  THE ROUND A SCRUB IS HELD TO (2026-10-05, namespace draft §30.6, S8),
            published as `run/roundFrom` and `run/roundLength` so a client draws
            a running scene's strip over the round it is in and keeps the hand
            inside what `seekGroup` will honour (K9's round). Seconds of the
            scene's own clock, as `position` reads it: where the round in
            progress began, and how long it is - nought when the round cannot be
            solved, a member's length unknown or the scene not one a seek would
            move. A READOUT like `seekable`: solved by a hook once a round, never
            logged, nought through a replay. The last four say which round the
            numbers were solved for, so a round is solved once and not every
            tick. */
        double roundFrom = 0.0;
        double roundLength = 0.0;
        std::int64_t roundSolvedAt = -1;
        std::int64_t roundSolvedLaunch = -1;
        int roundSolvedIteration = -1;
        std::uint64_t roundSolvedRevision = 0;

        /*  Whether the tick thread has already told the audio side to stop this
            run's voice.

            ONCE, not every tick it reads `stopping`. Tracktion takes a repeated
            stop on a stopped voice quietly, so the repetition would be harmless
            in the show - but a stop is an OBSERVABLE, and a Player that counted
            two of them is a Player whose tests cannot say whether the second
            one was meant. Issuing it once is also the only version that can be
            described in one sentence. */
        bool stopIssued = false;

        /*  Whether that stop was a KILL, for the one case where a stop is not
            the end of it (namespace draft §23.2, 2026-09-30): Esc's stop
            lands, the input shuts and the reverb rings on, and then the second
            press arrives. The kill must still reach the audio side - a double
            Esc promises nothing is left ringing (CN) - and it must reach it
            once, for the same reason the stop does. Hook state, like the
            stop's. */
        bool killIssued = false;

        //======================================================================
        /*  DOH! (2026-10-01, PRD §3.32, namespace draft §24): what a GO
            made, what it caused, and what taking it back did. Every field here
            is written by a HANDLER or by a logged record and nowhere else, so
            a replay - which runs no hook - reaches the same answers: the Doh's
            decisions read these and never what the audio side happened to be
            doing (§24's replay rule). */

        /*  WHICH GO MADE OR ADOPTED THIS RUN, by the serial the `go` handler
            counts - nought for a run no GO made. Stamped at creation (a run
            made under a tagged parent inherits its parent's) and at adoption
            (a prepared block, an armed arm, a member the GO asked for, with
            its whole subtree). The horizon's own work carries nought whatever
            its parent carries: a preparation is nobody's GO. */
        std::uint64_t goSerial = 0;

        /*  WHICH GO SET THIS RUN OFF WITHOUT MAKING IT: the footer of an older
            manual group whose last member that GO fired, made while the GO is
            still the one Doh! would take back. Read first - `goOfRun` - so
            what the release did is taken back with the GO that caused it. */
        std::uint64_t causedBy = 0;

        /*  WHEN THE HORIZON MADE THIS RUN: the count of GOs applied by then,
            or -1 on every run the horizon did not make. A preparation made
            after GO `S` reads `S` or more, wherever it sits - which is how the
            Doh gives the horizon's work back instead of taking it down. */
        std::int64_t preparedAfterGo = -1;

        /*  TAKEN BACK BY DOH!: brought down with no footer and no post-wait,
            never killed - a mic's tail rings, as under Esc - and passed over by
            every reader that would otherwise launch, wait on or re-arm it.
            Not `skipFooter`, which since 2026-09-30 means CUT. */
        bool takenBack = false;

        /*  THE TICK `run.started` WAS APPLIED ON, or -1: whether this run was
            ever heard, read from a logged record and so the same in a replay. */
        std::int64_t startedAtTick = -1;

        /*  WHETHER A STOP WAS ASKED OF IT, BY WHOM, AND WHETHER AGAIN. A
            handler-only account of "being stopped": `state == stopping` is
            written by hooks too (a fade-and-stop handing its target back), so
            it cannot be read as a decision. `stopAskedBy` is the GO whose run
            asked (nought for a command, Esc, an untagged run); the first ask is
            kept, and a second sets `askedAgain`. Written only through
            `askStop`; cleared by the handlers that give a run back. */
        bool stopAsked = false;
        std::uint64_t stopAskedBy = 0;
        bool askedAgain = false;

        /*  A MIC'S INPUT TOLD TO FADE WITH ITS STOP (audit 2027-01-02, C55): the sound's
            side only, a hook's. Opened after that, as a backup's is when it joins during
            the fade, it is told again once it has opened (`closeGatesOfStops`). */
        bool gateClosing = false;

        /*  WHETHER THE STOP ASKED OF IT WAS AN ABORT, which owes no post-wait
            (2026-10-02, K2, namespace draft §23.13, JX). Esc, a double Esc, the
            pane's stop or kill, and the stop a stopping scene's job sends each
            member set it - `stopEveryRoot`, `beginPanicFade`, the `run.stop`
            and `run.kill` handlers. A cue's AUTHORED ending does not: a stop
            cue aimed at a cue, a fade that ends in a stop, a speed fade's stop,
            a sampler clip's release, `advance` or a boundary verb on something
            with no boundary - the cue ends the way the show was written, and
            its post-wait is still the gap written after it (PRD §3.6, "pre-wait
            and post-wait win"). `run.ended` reads it. Handler-only, like the
            ask, and cleared with it. */
        bool stopEndsWait = false;

        /*  THE TICK ITS POST-WAIT BEGAN, or -1. A stop writes `stopping` over
            the wait, and the `run.ended` after it began the post-wait again
            from nought; with this it carries on to the deadline it had, or ends
            under an abort. Written by `run.ended`. */
        std::int64_t postWaitBegan = -1;

        /*  THE TICK THE DOH HANDED THIS RUN BACK ON - a group it brought back
            to life - or -1. Records its own hooks submitted in that tick, on
            the state the Doh has just undone, are applied and ignored. A seek
            that re-seats a scene marks it the same way (K9's review,
            2026-10-03, namespace draft §23.18, MS): its old job's decisions in
            that tick are on a round the seek has just seated again. */
        std::int64_t unadoptedAt = -1;

        /*  ENDED BY A SEEK OF ITS SCENE while it was going, and not by itself or
            by a stop (second reading 2026-12-28): a patch or a script so ended is
            begun again where the scene is sought to a second that has it going. */
        bool cutBySeek = false;

        /*  A SCENE'S LEVEL WITHOUT ITS OWN FADES ON ITSELF, where a seek has put it as
            far down one as the second sought had it: what a hand moving it out of
            that fade gives back (second reading 2026-12-28). None where no seek has. */
        std::optional<double> levelBeforeOwnFade;

        /*  WHAT IT WOULD SEND HAD ALREADY REACHED A DEVICE LEFT TO ITS OPERATOR
            under a GO that a Doh took back: the run keeps a first GO's timing
            and sends nothing, ending `left-to-operator`. Set at creation or
            adoption, once per cue, from what the Doh left. */
        bool sendsLeft = false;

        /*  THE DEVICE THE DOCUMENT ROUTED THIS RUN'S SEND TO WHEN IT FIRED - a
            Mount for an osc run, a Port for a midi one - that device declared
            with its `tx` on; empty for none. Decided at the send, so a device
            edited or removed before a Doh does not move what had left. */
        std::string sentTo;

        /*  AN OSC RUN A DOUBLE ESC KILLED IN THE VERY DRAIN THAT LAUNCHED IT:
            its message was still queued when the press dropped it, so it never
            left. Stamped by the press's own handler (`Runner::dropOutputs`,
            since 2026-10-02, H4, namespace draft §23.10 and §24, L31), from the
            run's kind, its launch tick and the kill marks - never from whether
            a sender was there, so a replay stamps the same runs. */
        bool sendDropped = false;

        /*  A STOP ASKED, through the one door every handler that asks one uses:
            `stopping`, and the account above - the first ask kept, a second
            one remembered as such. */
        void askStop (std::uint64_t by) noexcept
        {
            if (stopAsked)
            {
                askedAgain = true;
            }
            else
            {
                stopAsked = true;
                stopAskedBy = by;
            }

            state = runState::stopping;
        }

        bool isFinished() const noexcept
        {
            return state == runState::done || state == runState::failed;
        }

        /*  Whether a solo on it holds: until the clip stops - its end, a stop,
            a kill, a release - and not after. */
        bool soloCanHold() const noexcept
        {
            return ! isFinished() && ! stopIssued && state != runState::stopping
                     && state != runState::postWait;
        }

        /** Whether this run is a group's, and so has children rather than a
            voice. A group organises time, order and lifetime and owns no
            output of its own (§4.12). */
        bool isGroup() const noexcept { return kind == "group"; }

        /** Whether it is holding on a wait, either end. */
        bool isWaiting() const noexcept
        {
            return state == runState::waiting || state == runState::postWait;
        }

        /** Whether it is holding a track, and so whether that track is busy. */
        bool holdsTrack() const noexcept
        {
            return track >= 0 && ! isFinished();
        }

        /*  MADE READY IN CASE, AND NOT ASKED FOR: a horizon's block, still being
            got ready or holding, or a cue armed ahead - the standby's arm, or
            one a surface asked for - that no GO has reached yet.

            THE `prepare` MARK IS THE WHOLE OF THE SECOND HALF, for the reason
            `armStandby` gives: `askedFor` clears it the moment anybody asks for
            the cue, so a run somebody fired is never in this set however
            recently it was armed. The mark is the difference between "made
            ready in case" and "wanted".

            AND NOTHING BESIDE IT. Every road to a launch clears the mark - a
            GO, a fire by name, a group adopting the run, and a seek, the one
            that did not until 2026-09-30 - so the test reads the mark alone. It
            read `launchRequested` beside it, which the launching hook clears
            again: a run could leave this set in a session and stay in it on
            that session's replay, which runs no hooks.

            ABOUT THE RUN ALONE. A block of these can still hold something
            somebody asked for - a member fired by name, launched where the
            horizon armed it - so whatever spares or gives back a block asks
            `RunTable::askedForUnder` as well.

            Esc and a double Esc leave these alone (2026-09-30, namespace draft
            §23): they stop what is running, a preparation is not running, and
            the pointer has not moved - so it is still wanted, and the next GO
            is as instant as it would have been. */
        bool onlyPrepared() const noexcept
        {
            return state == runState::preparing
                     || (state == runState::armed && ! prepare.empty());
        }
    };

    //==============================================================================
    /*  HOW LONG A FINISHED RUN KEEPS ITS ADDRESS, in ticks. Five seconds.

        Gogo is the pure present tense (PRD §7) and a four-hour show would
        otherwise publish four hours of finished runs on every one of its
        720 000 ticks. Five seconds is long enough for a client polling at the
        tick rate to see the `done` it was waiting for, and for a person to read
        it.

        IT RETIRES FROM THE TREE AND NOT FROM THE TABLE, and the difference is
        the whole reason this is a constant here rather than an erase somewhere.
        Pruning the table would make the model depend on a hook, and hooks do not
        run during a replay: a `run.kill` arriving six seconds after its run
        finished would be REJECTED live (the run is gone) and APPLIED on replay
        (it is not), which is a session that does not reproduce itself. Nothing
        else can tell the difference - `liveRunOf` and `lowestFreeTrack` both
        skip finished runs already - so what is left is a tree that stops
        growing, which was the only real problem.

        AND FROM THE TICK'S VIEW, still not from the table (2026-10-13, namespace
        draft §31.5, M68). The tree stopped growing; the tick did not. Every
        pass the Runner's hook makes walked every run of the session, and six
        of them looked each one up again by a linear search - quadratic in the
        runs an evening makes, two seconds a tick at five thousand in the Debug
        build, which is what M64 heard as members launching late. A run that
        ended more than this long ago now leaves `RunTable::current`, the runs
        the tick reads, at the end of the hook's pass (`RunTable::settle`), and
        stays in `all`, where every handler, a replay, Doh!'s history and a seat
        still find it.
    */
    inline constexpr int retentionTicks = 250;

    //==============================================================================
    /*  Every run of this session, in the order they were created.

        A VECTOR AND NOT A MAP, deliberately. The tree publishes them in address
        order every tick and the count is small - a show is hundreds of cues,
        not millions - so the lookup this saves would cost the ordering the
        publish needs, and an ordering computed per tick from a map would be the
        thing that showed up in a profile.

        A VECTOR WITH AN INDEX BESIDE IT (2026-10-13, namespace draft §31.5,
        M68). The count is small at any moment and not over an evening: every
        fade, member and OSC cue makes a run, a show makes thousands, and the
        table keeps them all, so a replay agrees. The vector stays - creation
        order is the slots' queue and the order every pass walks in - and three
        things are kept in step with it: where each run is by name, so `find`
        is not a walk; the newest run of each cue; and `current`, the runs the
        tick still reads - every unfinished one and each finished one for its
        retention - which `settle` trims and which every per-tick pass walks in
        place of `all`.

        A SETTLED RUN IS FROZEN. Every road to changing a run is a `find` on a
        table that is not const (the vector itself is handed out const), so
        that `find` puts a settled run back into `current` before handing it
        over - a Doh! that revives a group ended six seconds ago, a seat, an
        adoption - and the next `settle` takes it out again if it is still
        over. Which is what lets the children of a run be kept by parent for
        the settled ones: nothing moves a settled run's parent without
        thawing it first.

        Tick thread only.
    */
    class RunTable
    {
    public:
        /*  THE RUNS THE TICK STILL READS, in creation order: a view, walked
            with a range-for as `all()` is, of every run that is not finished
            and of each finished one until it settles.

            WHAT IT GUARANTEES IS THE UNFINISHED ONES, and nothing about which
            finished ones it still holds - one ended a minute ago and found by
            name since is back in it until the next `settle`. So a pass that
            walks it in place of `all()` must do nothing for a finished run that
            it would not already have done in the retention the run spent in
            here: skip finished runs, or settle something about them once.

            A RUN PUT BACK WHILE A VIEW IS BEING WALKED (a `find` of a settled
            one from inside the loop) goes on the end, and this loop still
            reaches it - its end is read as it is reached - and the order is
            mended for the next view. Making a run inside the loop is as unsafe
            as it is inside a walk of `all()`: the vector moves. */
        class Current
        {
        public:
            class Iterator
            {
            public:
                using iterator_category = std::forward_iterator_tag;
                using value_type = Run;
                using difference_type = std::ptrdiff_t;
                using pointer = const Run*;
                using reference = const Run&;

                Iterator() = default;

                const Run& operator*() const { return table->runs[table->open[at]]; }
                const Run* operator->() const { return &**this; }

                Iterator& operator++()
                {
                    ++at;
                    return *this;
                }

                Iterator operator++ (int)
                {
                    auto was = *this;
                    ++at;
                    return was;
                }

                bool operator== (const Iterator& other) const { return position() == other.position(); }
                bool operator!= (const Iterator& other) const { return position() != other.position(); }

            private:
                friend class Current;

                Iterator (const RunTable* owner, std::size_t place, bool last)
                    : table (owner), at (place), isEnd (last) {}

                //  The end is wherever `open` ends when it is compared, so a run put back during the walk is reached.
                std::size_t position() const { return isEnd ? table->open.size() : at; }

                const RunTable* table = nullptr;
                std::size_t at = 0;
                bool isEnd = false;
            };

            explicit Current (const RunTable& owner);
            Current (const Current& other);
            Current& operator= (const Current&) = delete;
            ~Current();

            Iterator begin() const { return { table, 0, false }; }
            Iterator end() const { return { table, 0, true }; }
            std::size_t size() const noexcept { return table->open.size(); }

        private:
            const RunTable* table;
        };

        Current current() const { return Current { *this }; }

        /*  SETTLES WHAT IS OVER: takes out of `current` every finished run that
            ended more than `retentionTicks` before this tick - the rule the
            tree retires a run's address by, so the tree never asks for one
            the view has lost.

            CALLED BY THE RUNNER AT THE END OF ITS HOOK'S PASS, never at its
            start: every pass has then seen a run finished at least once before
            it settles, so what a pass does once for an ended run - a flag put
            down, a readout zeroed - is done, however long the hook was not
            run. Nothing else calls it, so a replay, which runs no hooks, walks
            every run in `current` - the same answers, more slowly. */
        void settle (std::int64_t tick);

        /*  The newest run of this cue - finished or not, prepared or not - or
            nothing: the last one `create` made, which is what the tree's
            preparedness reads to tell whether a failed arm still speaks for
            its cue. */
        const Run* newestOf (const std::string& cueId) const;
        /*  Adds a run in `armed` with no track. The caller supplies the id,
            because generating it is the command layer's business and the log
            has to carry it.

            IT RETURNS NOTHING, and that is a fix rather than an omission. It
            returned `Run&` first, and the second create moved the vector out
            from under the first caller's reference - a use-after-free that a
            test found by crashing, and that would have found the Runner later
            and less kindly. Every caller looks a run up by identifier, which is
            what the command handlers were all doing anyway. */
        void create (std::string id, std::string cueId, std::string kind,
                     std::string parentRun = {});

        /*  Every child of a group run, in the order they were spawned -
            FINISHED ONES INCLUDED, which is what every caller that asks "is it
            over" tests for itself (2026-09-30: this said "unfinished", and the
            code has never skipped a finished child). Answered by scanning
            rather than by trusting the parent's own list, because the two could
            disagree and only one of them is what the runs actually say. */
        std::vector<const Run*> childrenOf (const std::string& parentRun) const;

        /*  The same, of the runs the tick still reads alone: what a pass made
            every tick asks, so that a scene that has looped all evening costs
            what it did in its first round. */
        std::vector<const Run*> openChildrenOf (const std::string& parentRun) const;

        /*  WHETHER ANYBODY ASKED FOR SOMETHING UNDER THIS RUN: an unfinished
            descendant with no `prepare` mark. A block the horizon made ready
            holds only marked runs - its pre-sends, its arms, the groups nested
            in it - until somebody reaches in: a member fired by name, launched
            where it was armed; a group in it fired by name; a seek. Esc spares,
            and a revocation gives back, only a block where nobody has
            (2026-09-30, namespace draft §23.3). */
        bool askedForUnder (const std::string& runId) const;

        /*  Every run under this one, at any depth, outermost first.

            What a REVOCATION walks: a horizon prepares a block whose runs are
            parented level to level, so putting back what it pre-set means
            reaching all of them and not only the first rank. Depth first in
            creation order, so the answer is the same on a replay. */
        std::vector<const Run*> descendantsOf (const std::string& parentRun) const;

        /** Whether every child of this group run has finished. An empty group
            is complete, which is the honest answer and not a special case. */
        bool allChildrenFinished (const std::string& parentRun) const;

        /*  Whether this group run has ever spawned a run for that cue -
            finished or not.

            What tells a manual group that is WAITING for its next GO from one
            that is OVER. The two look identical from the outside: no child is
            running either way. */
        bool hasChildFor (const std::string& parentRun, const std::string& cueId) const;

        /*  The run of that name, or null - by the index, not by a walk. The
            first made under the name if a name was ever made twice, as the
            walk answered.

            THE ONE THAT IS NOT CONST THAWS: a settled run handed out to be
            changed goes back into `current` first (the class's note says
            why). The const one hands out what it finds and moves nothing. */
        Run* find (const std::string& id);
        const Run* find (const std::string& id) const;

        /*  The newest UNFINISHED run of this cue, or nothing.

            IT SKIPS A `preparing` RUN, which is not a special case but the
            definition of the word: a prepared run is a promise about a GO that
            has not happened. Five callers depend on that reading - the descent
            that creates a group's ancestors, the pointer's wrap test at the end
            of a manual group, the standby arm, the adoption in `spawnChild` and
            the refire path - and every one of them would do the wrong thing if
            a horizon's work looked like a running scene. */
        const Run* liveRunOf (const std::string& cueId) const;

        /*  The prepared run of this cue, or nothing. The other half of the
            answer above, asked by name rather than found by accident: the two
            adopters - a GO that enters a prepared group, and a parent group
            spawning a child the horizon already made - want exactly the run
            `liveRunOf` is hiding from everybody else. */
        const Run* preparedRunOf (const std::string& cueId) const;

        /** Whether any unfinished run holds this track. */
        bool isTrackBusy (int track) const;

        /*  The lowest track no unfinished run holds, from a rig of `trackCount`
            tracks, or -1 when every one is busy.

            LOWEST RATHER THAN ROUND-ROBIN, and it matters for reading a log: a
            show replayed puts the same cue on the same track, so two logs of
            one session compare line for line. A playing track is never stolen. */
        int lowestFreeTrack (int trackCount) const;

        /*  The run holding this slot, or null. The `isTrackBusy` question asked
            of a declared slot instead of a track, and answered the same way:
            by looking, rather than by consulting a record kept beside the
            runs. */
        const Run* holderOf (const std::string& slotId) const;

        /*  The runs waiting for it, oldest claim first. Creation order IS the
            queue: a run is made when the log said so, so the order two runs
            claimed a slot in is the order the log made them, and a replay hands
            the slot to the same one. */
        std::vector<const Run*> waitersFor (const std::string& slotId) const;

        /*  Gives up every slot this run holds, and hands each one to the head
            of its queue.

            CALLED WHERE A RUN REACHES `done` OR `failed`, which is the same
            moment `holdsTrack()` stops being true - so a slot and a voice are
            freed by one rule written in two places rather than by two rules.
            `run.failed` matters most and is the one a reading misses: it sets
            `failed` and sends no `run.ended` at all, so a media cue that dies
            on a missing file AFTER taking its claims would otherwise hold them
            for the session.

            NO RECORD OF ITS OWN. Every step is already inside a command a
            replay has - the claim was issued in an arm and the release is in
            the handler that ended the run - and handing a slot to the head of a
            queue decides nothing: it is a fact about the queue rather than a
            choice about the show. That is why there is no `claim.land`. */
        void releaseSlotsOf (const std::string& runId);

        /*  SAID OF EVERY SLOT A RUN LETS GO (Phase 9c): the slot, the run that
            held it, and the run it went to next, or nothing. A sampling
            channel's take is held as its cue lets go, and a cue that was
            waiting for it acts on its GO then - both inside the release, which
            a replay makes too. */
        std::function<void (const std::string& slotId, const std::string& fromRun,
                            const std::string& toRun)> onRelease;

        const std::vector<Run>& all() const noexcept { return runs; }

        void clear();

        /*  A RUN TAKEN OUT OF THE TABLE, and out of its parent's children - what
            no road but one takes (namespace draft §58, RD.8): a follower seated
            at its leader's position holds the leader's run table, and a run of
            its own the position does not hold, ended there, is gone from it, so
            the leader's run can be made under the same name and every name the
            engine draws from then on finds the same names taken on both
            machines. A handler's (`pair.seat`), so a replay takes out the same
            runs. Its children keep their parent's name, as a run whose parent
            is pruned would. */
        void remove (const std::string& id);

        /*  Every one of these taken out, as `remove` takes one, and the index
            made again once rather than once a run: a seat takes out every run
            the leader's position does not hold, thousands of an evening's. */
        void remove (const std::set<std::string>& ids);

    private:
        //  Back into `current`, and out of its parent's settled children.
        void thaw (std::size_t place);

        //  The indexes made again from the vector, keeping which runs had settled.
        void reindex (const std::vector<char>& settledBefore);

        //  `open` in creation order again, after a run was put back while a view was out.
        void reorder() const;

        std::vector<Run> runs;

        //  Where each run is in `runs`, by name: the first made under it.
        std::unordered_map<std::string, std::size_t> placeOf;

        //  Where the newest run of each cue is.
        std::unordered_map<std::string, std::size_t> newestPlaceOf;

        /*  The places `current` holds: every run not settled, in creation order
            but while a view is out and a run was put back (`unsorted`). */
        mutable std::vector<std::size_t> open;
        mutable bool unsorted = false;
        mutable int viewsOut = 0;

        //  Per place: whether that run has settled.
        std::vector<char> settled;

        //  The settled runs under each parent, in creation order.
        std::unordered_map<std::string, std::vector<std::size_t>> settledChildren;
    };
}

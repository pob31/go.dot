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
    GO, and everything that has to be true for it to make a sound on time.

    THE SHAPE. A cue reaching standby is ARMED: a voice is reserved and its
    media is made ready, which is slow, touches a Tracktion ValueTree and
    therefore happens on the message thread. GO is then only a placed instant -
    two atomic stores - which is what lets PRD §4.1 say GO never blocks and mean
    it. The work is done before the operator's hand moves, not after.

    THE LAUNCH INSTANT IS A SAMPLE, DECIDED BY GO.DOT. Not "as soon as
    possible": a launch placed at a beat that has already passed does not simply
    start late, because Tracktion renders the block in hand from the head of the
    file and only back-dates the blocks after it - so the cue is late AND has a
    hole in it. Placing it far enough ahead is therefore a correctness
    requirement, and how far is arithmetic rather than taste. See
    launchLatencyTicks.

    WHY THE RUNNER OBSERVES RATHER THAN IS TOLD. Tracktion has no callback that
    would reach the tick thread safely, so the Runner polls the launch handles
    once a tick and turns edges into commands: run.started, run.ended. It does
    it BEFORE the tick's commands are drained, so what it saw is applied on the
    tick it saw it - from the after hook the log would say every cue started one
    tick after it did, faithfully, for ever.

    NOTHING HERE TOUCHES TRACKTION DIRECTLY. The Runner holds a Player, which is
    the whole of the audio side as the cue layer sees it: no Tracktion type, and
    a null Player is a complete implementation. That is what makes `wfg replay`
    reproduce a performance on a machine with no sound card - the Runner runs,
    the same commands are applied, and only the sound is missing.
*/

#include <wfg/engine/audio/DynSettings.h>
#include <wfg/engine/audio/EqSettings.h>
#include <wfg/engine/audio/MixdownSettings.h>
#include <wfg/engine/audio/EditRenderTable.h>
#include <wfg/engine/audio/MediaInfo.h>
#include <wfg/engine/audio/SoundDetector.h>
#include <wfg/engine/clock/ShowHold.h>
#include <wfg/engine/command/CommandRegistry.h>
#include <wfg/engine/cue/BeatClock.h>
#include <wfg/engine/cue/GroupJoin.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/FadeJob.h>
#include <wfg/engine/cue/SeatedPicture.h>
#include <wfg/engine/cue/GroupJob.h>
#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/cue/ListState.h>
#include <wfg/engine/cue/CurveJob.h>
#include <wfg/engine/cue/CurveTable.h>
#include <wfg/engine/midi/MidiMessages.h>
#include <wfg/engine/tree/MountListener.h>
#include <wfg/engine/cue/OscJob.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunNames.h>
#include <wfg/engine/cue/Solver.h>
#include <wfg/engine/cue/LaneRecording.h>
#include <wfg/engine/cue/LaneTable.h>
#include <wfg/engine/cue/TakeTable.h>
#include <wfg/engine/cue/TextFields.h>
#include <wfg/engine/cue/TriggerIndex.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/pair/ClockMap.h>
#include <wfg/engine/pair/Hold.h>
#include <wfg/engine/pair/Position.h>
#include <wfg/engine/pair/Summary.h>
#include <wfg/engine/plugin/PluginTable.h>
#include <wfg/engine/plugin/Catalogue.h>
#include <wfg/engine/process/ProcessHost.h>
#include <wfg/engine/serial/SerialTable.h>
#include <wfg/engine/timecode/CodeMap.h>
#include <wfg/engine/timecode/LtcDecoder.h>
#include <wfg/engine/timecode/Timecode.h>
#include <wfg/engine/video/VideoSink.h>

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace wfg
{
    class Engine;
}

namespace wfg::audio
{
    class MediaLocator;
}

namespace wfg::midi
{
    struct MidiSink;
}

namespace wfg::tree
{
    class TouchTable;
    class MountProbe;
    class MountSender;
    class MountTable;
    class TreeSnapshot;
}

namespace wfg::video
{
    class ShowFonts;
}

namespace wfg::cue
{
    class DcaTable;
    class LiveEdits;

    /*  HOW FAR AHEAD A LAUNCH MUST BE PLACED, in ticks.

        Derivation, because the number is not obvious and the cost of getting it
        wrong is a hole in every cue:

          - The tick thread wakes when the sample counter has REACHED a tick, so
            what it observes can be up to blockSize - 1 samples past it.
          - A block may already be in flight when the launch is queued, so the
            instant must clear one whole block beyond that.
          - The audio thread reads the queue through a try-lock and simply does
            not see a queued launch on a block where it fails, so a second block
            must be cleared too.

        Requiring `ticks * samplesPerTick - (blockSize - 1) >= 2 * blockSize`
        gives `ticks >= ceil((3 * blockSize - 1) / samplesPerTick)`, and one more
        tick is added as a guard against a tick thread that overslept.

        The plan's rule - one tick plus the blocks a tick spans - agrees at
        small block sizes and is WRONG from 1024 up, where it leaves less than
        one block of clearance. Measured rather than argued: at 48 kHz with
        1024-sample blocks it gives 1857 samples of lead where 2048 are needed.
    */
    int launchLatencyTicks (int blockSize, int samplesPerTick) noexcept;

    /*  Seconds as the document spells them, in ticks as the engine counts them.

        ONE PLACE, because there were two and they were both the literal 50. A
        tick rate that is a constant in TickClock and a magic number in the cue
        layer is a rate that only appears to be defined in one place, and the
        rounding rule - nearest, so a 0.02 s wait is one tick rather than none -
        is worth stating once as well.

        Negative seconds are not a wait. The schema already refuses them
        (`preWait` and `postWait` are `0..`), so this is the second net rather
        than the first. */
    int ticksFor (double seconds) noexcept;

    /*  An OSC cue's patience, in ticks, from its `timeout` in seconds.

        ZERO IS "THE FIRST REPLY OR NOTHING" (the schema's words), and that is
        one question's round trip - half a second, the window `askTarget`
        keeps one question outstanding for - and not no time at all (audit
        2026-12-02). As nought ticks, a verified cue failed `timeout` on its
        first visit, before the code that asks the device was reached: the
        device was never asked, and every verified chain stopped there. */
    int oscPatienceTicks (double seconds) noexcept;

    //==============================================================================
    /*  One coefficient of a cue's output stage: from one of the cue's own
        channels to one HARDWARE output channel, at a gain.

        ABSOLUTE OUTPUT CHANNELS, resolved before this struct exists. The
        document says a destination in terms of a bus, because a bus is where
        the author said a channel exists and a show moved to another rig
        re-points buses rather than every cue. The Runner does that resolution -
        it has the document - so the audio side never has to know what a bus is.
    */
    struct Coefficient
    {
        int input = 0;
        int output = 0;
        float gain = 0.0f;
    };

    /*  One region of the cue's file: §3.24's range, as the audio side needs
        it. Seconds, because that is what the document says and what a file
        length is; the graph converts. */
    struct RangeSpec
    {
        double in = 0.0;
        double out = 0.0;

        /** Passes before playback moves on. Zero is for ever. */
        int loops = 1;

        /*  WHETHER IT BOUNCES (namespace draft §41): out and back between its
            points, a pass each way, rather than from its in-point again. */
        bool pingPong = false;

        /*  WHETHER IT RUNS TO THE END (namespace draft §99): `out` is then the
            length of what the cue plays, as far as the show knows it, and the
            arm takes the file's own to the sample. */
        bool toEnd = false;

        /*  Which range it is, by its identifier: a slice moved while it sounds
            is followed by this rather than by its place in the list, which an
            edit elsewhere in the list can change under it (namespace draft
            §33). Empty where a range is made up rather than read. */
        std::string id;
    };

    //==============================================================================
    /*  WHERE A CHASER SHOULD BE (namespace draft §60, TG.8; AIF, AIN): pure, so
        it can be asked of made-up numbers, and asked the same way by the hook
        that steers a chasing member and by the handler that seats one at a
        locate.

        A time group's member that chases is held to its code: `seconds` of the
        code after the moment its time comes - its time, less the pre-wait it
        counts from there, or a scene member's offset from its scene - it should
        be that far into its material, at its own speed (`rate`, the file's
        seconds a second). `chasePlaceOf` says where that is: before its time,
        past its end, or in its file - which slice, which pass of it, and which
        second - by the arithmetic `placeInRanges` does for a load to time, but
        with a slice that loops for ever followed pass by pass, since the code,
        and not a person, says how long it has been playing. A cue with no
        slices is its file from its start offset; one whose length the show
        does not know never ends. */
    namespace chase
    {
        struct Place
        {
            bool before = false;        // the member's time not reached yet
            bool over = false;          // its material played out by then
            int range = -1;             // the slice it is in, -1 for a cue with none
            int pass = 1;               // which pass of that slice, from one
            double file = 0.0;          // the file's second it is at
            double progress = 0.0;      // the file's seconds played since it began, every pass counted

            bool sounding() const noexcept { return ! before && ! over; }
        };

        Place chasePlaceOf (const std::vector<RangeSpec>& ranges, double startOffset,
                            std::optional<double> fileLength, double rate, double seconds);

        /*  Seconds of the code from the start of frame `frame` to where the
            code is at Go.dot's sample `sample`, the nearer way round the day -
            negative while the frame is still ahead. In the code's own seconds,
            its frames at its unit's rate, the wall clock's milliseconds a
            thousand to the second. */
        double codeSecondsSince (const timecode::CodeMap& map, std::int64_t frame, std::int64_t sample) noexcept;
    }

    /*  Everything the audio side needs to make one cue ready.

        A VALUE, carrying no document reference, because it crosses a thread
        boundary: the tick thread fills it in and the message thread acts on it,
        and a reference into a ValueTree that the tick thread may edit meanwhile
        is exactly the bug that would be found on a show night.
    */
    struct ArmRequest
    {
        std::string runId;
        int track = -1;
        std::string mediaFile;

        /*  THE FILE BY ITS NAME, when the disk had not said where it is by the
            time the arm was made (proofread 2026-12-28, 04-sound 1): `mediaFile`
            is then only its place in the show's own `media/`, and the sounds of a
            performance are in the one around it. Looked for in `lookIn` by the
            audio side, on the message thread, where the file is opened anyway.
            Both empty when the place is known. */
        std::string lookFor;
        std::string lookIn;

        /** The cue's authored level, in dB. Not what a fade will write. */
        double levelDb = 0.0;

        /*  How far into the file it starts, in seconds - the cue's own
            `startOffset`, which had a row and a grammar and no reader at all
            until PR 4.1.

            Carried in the request like the level rather than read at the far
            end, because the far end is the message thread and the document is
            the tick thread's. It applies only to a cue with no ranges: the
            document refuses an offset beside a range list, since a cue with
            ranges plays its ranges and the offset belongs in the first one's
            `in`. Phase 4's load-to-time writes the same field from the RUN
            rather than from the cue, which is why it is a value here and not a
            second lookup. */
        double startOffset = 0.0;

        /** Where it goes. Empty is legal and means a cue routed nowhere yet. */
        std::vector<Coefficient> routing;

        /*  The cue's ranges, in playlist order, EMPTY BEING THE ORDINARY CASE:
            a cue with no ranges plays its whole file, which is most cues and is
            all of Phase 2.

            Copied into the request rather than read at the boundary, because
            the arm crosses to the message thread and a reference into a
            document the tick thread may edit meanwhile is the bug that gets
            found on a show night. The RE-READING §3.24 asks for - a `loops`
            edit taking effect at the next iteration - happens on the tick
            thread at each boundary, and re-arms through a fresh request. */
        std::vector<RangeSpec> ranges;

        /*  THE SLICE THE RUN ENTERS FIRST, and how far into its loop that
            slice's clip starts, in seconds (2026-10-02, K8's review, namespace
            draft §23.17): a bed Esc paused inside a looping slice carries on at
            the same point of its loop. Nought for every other arm - a slice
            launches at its in-point, as it always has. Only the first slice
            takes it; every slice after is entered at its in-point. */
        int startSlot = 0;
        double sliceOffset = 0.0;

        /*  The cue's EQ, read through the schema at the arm (Phase 9a) and
            applied while the voice is silent, as the routing is. A value for
            the reason everything else here is one. */
        audio::EqSettings eq;

        /*  The cue's mixdown (namespace draft 156, BMM), snapped at the arm
            as the EQ is: off for every cue that is not a multichannel cue
            mixed down. */
        audio::MixdownSettings mixdown;

        /*  Go.dot's own dynamics (namespace draft §141), and what it listens
            to, resolved as an insert's key is: snapped at the arm with the EQ. */
        audio::DynSettings dyn;
        audio::KeySource dynKey;

        /*  And its inserts, one per entry of the set in chain order (PR
            9a.8): switched in or not, and the values the cue sets. */
        std::vector<FxSetting> fx;

        /*  A LIVE INPUT (Phase 9b, namespace draft §18.5): no file - the
            source is `inputWidth` logical inputs from `firstInput`, through the
            rack channel whose track this is, and `fx` is that channel's chain.
            The gate stays shut until the launch. */
        bool live = false;
        int firstInput = -1;
        int inputWidth = 1;

        /*  A PAD ON THE LIVE TAKE (namespace draft §105, AZR): no file - the
            sampling channel whose take it plays, and the slice, its first
            range's in, out and passes (nought for ever; an out not after the in
            is the whole take). `ranges` is empty: the slice is the voice's to
            play, not the launcher's. */
        std::string takeChannel;
        double takeIn = 0.0;
        double takeOut = 0.0;
        int takeLoops = 1;

        /*  THE CUE'S MODE (namespace draft §22.2): timestretch when true, the
            speed then changing how long the sound takes and not its pitch;
            varispeed when false. Read at the arm and applied there, because a
            mode is on Tracktion's rebuild list (DV). The speed itself is not in
            the request: it is placed on the voice at the launch, and moves
            after it (Player::placeRate). */
        bool stretch = false;
    };

    /*  The audio side, as the cue layer sees it.

        NAMES NO TRACKTION TYPE, deliberately: this header is included by the
        command layer and by tests, and a null implementation is a complete one.
        A show replayed with no Player still creates runs, still advances
        standby, still writes the same log - it just makes no sound.
    */
    class Player
    {
    public:
        virtual ~Player() = default;

        /** The polyphony ceiling. Zero when the show has no audio. */
        virtual int trackCount() const = 0;

        /*  Makes a track ready to play a cue, and RETURNS IMMEDIATELY. The work
            is a graph rebuild and a wait on the disk, so it happens somewhere
            else; the implementation reports completion by submitting
            `audio.armed <run> <track>`, which is what moves the run on.

            Called from the tick thread. It must not block there. */
        virtual void requestArm (const ArmRequest&) = 0;

        /** How many ranges of one cue the graph can hold. One with no ranges. */
        virtual int slotCount() const = 0;

        /*  Places a launch at one of Go.dot's own sample positions. Tick
            thread, and the whole of what GO does to the audio side.

            The slot is which RANGE this is - nought for a cue with none, which
            is what Phase 2 did without having to say so. */
        virtual bool launchAtSample (int track, int slot, std::int64_t sample) = 0;

        /*  Stops a track's cue now, whichever of its ranges is sounding. Tick
            thread.

            TRACK-WIDE ON PURPOSE. A stop cue stops the CUE; which range it had
            reached is not something the caller knows, and making it ask would
            put the range job's bookkeeping into every stop path. */
        virtual bool stop (int track) = 0;

        /*  Stops it at one of Go.dot's own sample positions, the way a launch
            is placed. Tick thread.

            Tracktion treats a queued stop exactly as it treats a queued play -
            a beat inside the block splits the block to the sample, a beat
            already past stops for the whole block - so a stop is as placeable
            as a start, which is what lets a hard stop land where the show says
            rather than wherever the next block happened to begin. */
        virtual bool stopAtSample (int track, int slot, std::int64_t sample) = 0;

        /*  The level a track's cue is playing at, in dB. Tick thread, once per
            tick while a fade runs, and one relaxed atomic store. */
        virtual void setLevelDb (int track, double levelDb) = 0;

        /*  AN OUTPUT'S GAIN, in dB, on the logical channels it occupies
            (namespace draft §38): its trim and its DCA's, after everything
            that reaches it. Tick thread, every tick, a relaxed store a channel;
            the audio side ramps to it. Nothing by default - a show replayed
            with no audio side has no outputs to trim. */
        virtual void setOutputGainDb (int firstChannel, int width, double gainDb)
        {
            (void) firstChannel;
            (void) width;
            (void) gainDb;
        }

        /*  LTC, DRAWN BY THE AUDIO SIDE (namespace draft §59, TC.3). Program
            `program` - a number the Runner gives each run, never nought - has
            frame `startFrame` of `rate` begin on Go.dot's sample `zeroSample`,
            and replaces whatever program the line is drawing then: a takeover
            or a jump, with the line never quiet between (AHL). Placed ahead,
            as a launch is. False when nothing can play it - a replay, a test's
            player, a host not running - which is every player's answer but
            HostPlayer's. Tick thread, never blocking. */
        virtual bool placeTimecode (std::uint64_t, std::int64_t, std::int64_t, timecode::Rate) { return false; }

        /*  AND HOW IT ENDS (AHK): at the first frame boundary at or after
            `atSample`, or exactly there with `cut` - a double Esc. An
            `atSample` of nought or less is as soon as can be: an Esc is decided
            on the tick and never placed ahead. A stop for a program whose start
            has not come yet takes that start back. Tick thread.

            FALSE WHEN IT WAS NOT TAKEN - the audio side's queue full - and the
            Runner posts it again on the next tick until it is (TC.4): an Esc
            is never lost. True by default: a player with no audio side drew
            nothing, and owes no stop. */
        virtual bool stopTimecode (std::uint64_t, std::int64_t, bool) { return true; }

        /*  Where LTC plays and how loud: a logical output channel, -1 for
            none, and its peak in dBFS (AHH, AHI). Tick thread. */
        virtual void setTimecodeOutput (int, double) {}

        /*  A number that moves at every audio restart, which ends every
            timecode run (AHU); and the starts, stops and cuts that reached the
            audio side after their sample (`sync/ltcLate`). Nought for a player
            with no audio side. */
        virtual std::uint64_t timecodeGeneration() const { return 0; }
        virtual std::uint32_t timecodeLate() const { return 0; }

        /*  LTC COMING IN (namespace draft §60, TG.3; AIM): the logical input
            the audio side reads the code on, -1 for none. Tick thread, every
            tick, as the output is: a player handed in since is told without
            waiting for an edit. Nothing by default - a replay hears nothing. */
        virtual void setTimecodeInput (int) {}

        /*  THE FRAMES THE AUDIO SIDE READ SINCE THE LAST TAKE, oldest first,
            into `heard` - cleared first, and the caller's, reserved once so a
            tick allocates nothing. Nothing by default: a player with no audio
            side hears no code. Tick thread (TG.5 reads them). */
        virtual void takeHeardLtc (std::vector<timecode::LtcHeard>& heard) { heard.clear(); }

        /*  A VOICE'S SPEED, placed ahead (namespace draft §22.4): from the last
            breakpoint the voice holds, its speed moves in a straight line to
            `rate` at `sample` - one is the file's own - and two at one sample
            are a step. The Runner places each change a launch horizon ahead,
            as it places a launch, so what a block plays is decided before it
            plays. Tick thread, never blocking.

            The default does nothing, which is a voice at one: a replay, and
            every rig that plays no speed. */
        virtual bool placeRate (int, std::int64_t, double) { return true; }

        /*  THAT GO.DOT ENDS THIS TRACK'S CLIPS ITSELF (namespace draft §41): a
            clip that has played backwards no longer ends where its source has
            played its length, and the Runner places its stop. Cleared at the
            next arm. Nothing by default. */
        virtual void endsOutside (int, bool) {}

        /*  A SLICE'S LOOP POINTS MOVED UNDER IT (namespace draft §33): from the
            slot's reader position `from` on - seconds of the file, counted on
            through every pass - the file is at `fileAt`, plays to `loopOut` and
            loops `loopIn`..`loopOut`; a `crossfade` is a jump, faded. The Runner
            places it a launch horizon ahead, as it places a boundary. Returns
            the move's number, or nought for a player that does not move loops -
            a replay's, a test's - and then the Runner's clock stays where the
            voice is. Tick thread, never blocking for long. */
        struct LoopMove
        {
            double from = 0.0;
            double fileAt = 0.0;
            double loopIn = 0.0;
            double loopOut = 0.0;
            double crossfade = 0.0;
            int direction = 1;          ///< -1: the file backwards from `from` on (§41)
            bool pingPong = false;      ///< the loop bounces between its points (§41)
        };

        virtual std::uint64_t placeLoop (int, int, const LoopMove&) { return 0; }

        /*  And a move the slot's reader met only after it had read past its
            `from`, applied from where the reader was instead: which move, from
            where, and the file's second there. Nothing by default. */
        struct LoopTaken
        {
            std::uint64_t move = 0;
            double from = 0.0;
            double fileAt = 0.0;
        };

        virtual std::optional<LoopTaken> loopTaken (int, int) { return std::nullopt; }

        /*  The fastest a time-stretched cue can play at this graph's rate:
            the stretcher's buffer is its latency long, and it takes 256 x
            speed frames a chunk. The Runner holds a stretched cue's speed to
            it, so its clock and the voice's agree. */
        virtual double stretchSpeedLimit() const { return 20.0; }

        /*  How far ahead of what is heard a time-stretched voice at `speed`
            reads its file, in samples heard - its stretcher's latency and a
            chunk. A jump placed on its reader nearer than this lands late by
            the difference, so a chaser's jump is placed beyond it (TG.11's
            faults, namespace draft §60.7). Nought by default: a player whose
            voices read nothing ahead - a replay's, a test's. */
        virtual double stretchLeadSamples (double) const { return 0.0; }

        /*  Where a SOUNDING cue's channels go, changed under it. Tick thread,
            on an edit and never per tick.

            SEPARATE FROM AN ARM, and the separation is the whole point. An arm
            happens while the voice is silent, so it snaps every smoother to its
            target; doing that here would take a fade that is halfway down and
            put it back wherever the document says, in the middle of the sound.
            This writes the coefficients and touches neither the level nor the
            smoothers, so the 50 ms slew carries the change - which is what
            makes a send fader something you can move against the sound rather
            than something you set and then fire the cue to hear.

            Every cell is written, the silent ones included: whatever the last
            routing reached has to be taken back, and clearing first and setting
            after would leave the whole matrix at nought for any block that fell
            between the two passes. */
        virtual void setRouting (int track, const std::vector<Coefficient>&) = 0;

        /*  A sounding cue's EQ, changed under it (Phase 9a). Tick thread, on an
            edit and never per tick; on the audio side it is atomics. A no-op
            by default rather than pure, so a Player that plays no EQ - a
            replay's, a test's - is still a complete configuration. */
        virtual void setEq (int, const audio::EqSettings&) {}

        /*  A sounding cue's mixdown, changed under it (namespace draft 156):
            a level of its grid, or the aim of an Ambisonic field turned by
            hand. Tick thread, on an edit; atomics and a glide on the audio
            side. A no-op by default, as setEq. */
        virtual void setMixdown (int, const audio::MixdownSettings&) {}

        /*  A sounding cue's inserts, changed under it (Phase 9a, PR 9a.8):
            one entry switched in or out, one value moved - or `-1`, which
            is "back to the preset". Tick thread, on an edit and never per
            tick; atomics on the audio side. No-ops by default, as setEq. */
        virtual void setFxEnabled (int, int, bool) {}
        virtual void setFxParameter (int, int, int, float) {}

        /*  THE BEAT CLOCK, when it moves (namespace draft §123, BEI): what every
            hosted plugin's playhead reads. Nothing by default: a replay, and
            every rig with no plugin. */
        virtual void setBeatClock (const BeatClockState&) {}

        /*  How wide the cue is at one insert, changed under it (2026-09-26):
            the channels it sends and how many come back (FxSetting). Tick
            thread; atomics on the audio side. A no-op by default. */
        virtual void setFxShape (int, int, int, int) {}

        /*  What one insert's plugin hears on its sidechain, changed under it
            (namespace draft §141): picked, changed or taken off on a cue that
            is armed or sounding, or an input repacked under it. Tick thread;
            a word on the audio side. A no-op by default. */
        virtual void setFxKey (int, int, const audio::KeySource&) {}

        /*  A sounding cue's dynamics stage of Go.dot's own (namespace draft
            §141), its settings and its key changed under it, as setEq; and the
            deepest reduction it applied over its last block, a meter's, taken
            a tick at a time. No-ops and nought by default, as setEq. */
        virtual void setDyn (int, const audio::DynSettings&) {}
        virtual void setDynKey (int, const audio::KeySource&) {}
        virtual float dynReductionDb (int) { return 0.0f; }

        /*  A cue's whole state for one entry changed after its arm and before
            its launch (the author's decision of 2026-09-25): load that one
            instead, and hold the launch until it is in. The tick thread; a
            player that hosts no plugin has nothing to do. */
        virtual void requestFxState (int, int, const std::string&) {}

        /*  AN INSERT A CUE CAME TO HAVE, OR LOST, UNDER ITS RUN (namespace
            draft §133, stage 3): made on a cue already armed or sounding, or
            taken off it. A voice holds a copy of a plugin only for an insert
            its cue has, so this is the arm's own work for that one insert,
            asked again - a copy lent with the cue's switch, values and state,
            or given back - and a launch waits for it as it waits for an arm.
            The tick thread; nothing by default. */
        virtual void holdFx (int, const FxSetting&) {}

        /*  THE PLUGINS THE SHOW PLAYS THROUGH (namespace draft §133, stage 4,
            BGG): every entry of the set, those the cues nearest the standby
            use first. The audio side makes a child for any it has none for -
            in the background, so a plugin added on a cue needs no rebuilt
            graph - and forgets the entries no longer listed. The tick thread,
            when the list changes; nothing by default. */
        virtual void prepareInserts (const std::vector<InsertKind>&) {}

        /*  Whether that track's cue is sounding, out of any of its slots.
            Tick thread. Track-wide for the reason `stop` is: the question is
            about the cue. */
        virtual bool isPlaying (int track) const = 0;

        /*  The loudest sample the track's output stage has sent since the
            last take, linear, and counting starts again (2026-09-25, a strip's
            post-fader meter). Tick thread, once a tick for each sounding
            track; one atomic exchange on the audio side. Silence by default,
            so a replay's player and a test's are still complete. */
        virtual float takeOutputPeak (int) { return 0.0f; }

        /*  THE INPUTS' SIDE (Phase 9b, namespace draft §18.2): how many logical
            inputs the interface hands the graph, and the loudest sample on one
            since the last take, linear, the count starting again - the
            soundcheck's meter, taken once a tick. None, and silence, by
            default: the answer for a player with no interface. */
        /*  THE LIVE RACK (Phase 9b, namespace draft §18.5). The track a rack
            channel was built as, or -1 for one the graph does not have; a mic
            cue's launch, its channel's gate opened at a sample over its
            fade-in; a stop's fade taken by the input, the tail left to ring;
            and a kill, which is silence at once with nothing left ringing - on
            a rack channel its input shut, and on a voice (2026-10-01, §23.6)
            its stop with its output silenced and its EQ emptied, and its
            inserts too unless it was silent already, where it used to be the
            stop alone. Defaults a test's player is complete with: the default
            kill is the stop. */
        virtual int rackTrackOf (const std::string&) const { return -1; }

        /*  THE AUXES (namespace draft §93): where an aux's input begins in a
            track's routing - a coefficient aimed at it plus c is a send into
            channel c of that aux - or -1 for an aux the graph was built
            without, and for a player with no aux at all. An aux's own track is
            `rackTrackOf`. A double Esc's sweep shuts every aux
            (`resetEffects`); the next GO opens them again. */
        virtual int auxColumnOf (const std::string&) const { return -1; }
        virtual void openAux (int) {}
        virtual bool isAuxOpen (int) const { return true; }
        virtual bool openLive (int track, std::int64_t sample, double) { return launchAtSample (track, 0, sample); }
        virtual void shutLive (int, double) {}
        virtual bool kill (int track) { return stop (track); }

        /*  A DOUBLE ESC'S SWEEP OF GO.DOT'S OWN PROCESSING (PRD §4.4, namespace
            draft §23.6), asked once a press, on the tick thread: every voice
            silenced, every EQ in the graph emptied and every rack channel's
            inserts reset - those of runs that have already ended among them;
            one still sounding by its own kill, a tick later; a voice's inserts
            by its silence and its next arm - but nothing on the tracks in
            `ready`, which the press leaves armed for the next GO. Nothing by
            default, so a replay's player and a test's are complete. */
        virtual void resetEffects (const std::vector<int>&) {}

        virtual int inputCount() const { return 0; }
        virtual float takeInputPeak (int) { return 0.0f; }

        /*  SOUND TRIGGERS (namespace draft §168): a slot of the host's table
            given what it listens to, its two levels as linear gains and the
            serial its crossings carry (nought frees it); every slot held high
            on Play (BRK); a slot's loudest since the last take; the crossings
            heard since the last take, into a vector the caller reserved. Tick
            thread. Nothing by default: a replay's player and a test's hear
            nothing, and the crossings a replay needs are in its log. */
        virtual void setSoundTrigger (int, const audio::KeySource&, float, float, std::uint32_t) {}
        virtual void holdSoundTriggersHigh() {}
        virtual float takeSoundTriggerPeak (int) { return 0.0f; }
        virtual std::size_t takeSoundsHeard (std::vector<audio::SoundHeard>& out) { out.clear(); return 0; }

        /*  A SAMPLING CHANNEL'S TAKE (Phase 9c, namespace draft §19.6): a press
            placed at one of Go.dot's samples, its loop points in seconds; whether
            the channel sounds its input as well as its loop; what the audio
            thread did by itself since the last ask, for `take.closed`; and where
            each loop is playing, for the picture. Tick thread. Defaults a player
            with no recorder is complete with - a replay's, a test's. */
        struct TakeReport
        {
            std::string channel;
            std::string how;            ///< pressed, full, held
            double seconds = 0.0;
        };

        virtual bool postTake (const std::string&, TakeVerb, std::int64_t, double, double) { return false; }
        virtual void setTakeThrough (const std::string&, bool) {}
        virtual std::vector<TakeReport> takeReports (const std::vector<std::string>&) { return {}; }
        virtual double takePlayhead (const std::string&) const { return 0.0; }

        /*  KEEP (Phase 9c, §19.8): a channel's closed take made a file under
            the show's media, off the tick thread - `stem` the channel's name,
            which the file is called after - and what finished since the last
            ask, for `take.kept`: the file, or why there is none. */
        struct KeptReport
        {
            std::string channel;
            std::string file;
            std::string error;
        };

        virtual bool keepTake (const std::string&, const std::string&, const std::string&) { return false; }
        virtual std::vector<KeptReport> keptTakes() { return {}; }

        /*  Whether the media for that track is actually ready to sound.

            SEPARATE FROM THE ARM BEING ACCEPTED, and the separation is the
            point. Assigning a voice and rebuilding the graph is quick; getting
            the file mapped into the audio cache is a disk, and firing a cue
            before that plays silence for as long as the disk takes with the run
            reporting itself as playing throughout. Asked once a tick rather
            than waited on, so nothing blocks. */
        virtual bool isArmReady (int track) const = 0;

        /** Go.dot's sample counter, now. Tick thread. */
        virtual std::int64_t samplesElapsed() const = 0;

        /** Samples per audio block, for the launch-instant arithmetic. */
        virtual int blockSize() const = 0;

        /*  Samples a second, which is what turns a range's seconds into the
            boundary arithmetic. Zero with no graph.

            IT IS THE AUDIO SIDE'S NUMBER AND NOT THE SCHEDULE'S. `samplesPerTick`
            times the tick rate would give the same answer while the two agree,
            and would give a wrong one the moment a show ran at a tick rate the
            cue layer had not been told about - which is the kind of thing that
            is discovered by a range being a hundredth too long. */
        virtual int sampleRate() const = 0;

        /** How many channels a track carries, which is a cue's input width. */
        virtual int channelsPerTrack() const = 0;
    };

    //==============================================================================
    /*  Owns what happens between a cue and a sound.

        Tick thread only, all of it. The Player is null by default, which is a
        working configuration and not a degraded one.
    */
    class Runner
    {
    public:
        Runner (const doc::ShowDocument& document, RunTable& runs,
                doc::IdRegistry& runIds, Focus& focus);

        /** Lets go of the run table's release listener, which calls into this. */
        ~Runner();

        /*  Null is legal and means a show with no audio side. Each one handed
            in is a new audio side, which a timecode run on the old one's line
            never reaches (namespace draft §59, AHU): counted, so a new host
            whose generator counts its generations from the start again is
            still told apart. */
        void setPlayer (Player* player) noexcept
        {
            audio = player;
            ++playerEpoch;
        }

        /*  THE PICTURE SIDE (Phase 8a, namespace draft 35): null is legal and
            means a show that draws nothing - a replay, a rig - as a null
            Player is one that plays nothing. */
        void setVideo (video::Sink* sink) noexcept
        {
            videoSink = sink;

            //  A new picture side has been told nothing to read ahead yet.
            preloadsSent.clear();
            revisionPrepared = 0;
            banksPrepared = 0;
        }

        /*  THE FIELDS A TEXT CUE'S BLANKS ARE FILLED FROM (namespace draft 61,
            AKM): serve's and a replay's, null in a rig that has none - its
            blanks then show nothing. When a value moves, every text cue up is
            drawn again, its look restated. */
        void setTextFields (TextFields* fields) noexcept
        {
            textFields = fields;
        }

        /*  THE FONTS THE SHOW CARRIES (namespace draft §62, AKZ), as its
            folders were last read: a text cue of a family they hold is drawn
            from the family's own file. Set on the tick's thread; when they
            change, every text cue up is drawn again. Null: by name only. */
        void setFonts (std::shared_ptr<const video::ShowFonts> carried) noexcept
        {
            fonts = std::move (carried);
            ++fontsRevision;
        }

        /*  THE CLOCK A VIDEO POINT IS PLACED ON, now: the audio's samples when
            there is a player, the tick's otherwise, -1 with no tick schedule -
            what the renderer is told, so it reads the points on their own
            clock. And that clock's rate. Tick thread. */
        std::int64_t videoClockNow() const noexcept;
        int videoSampleRate() const noexcept;

        /*  THE TAKES' ACCOUNT (Phase 9c), which the take verbs move too: a
            transport cue's press, a mic cue's GO and its channel let go move it
            here, and the hook places the presses. None, and a sampling
            channel's takes are left alone. */
        void setTakes (TakeTable* table) noexcept { takes = table; }

        /*  THE FADERS FLIPPED TO A CUE (namespace draft §34, after §20.9): the
            table `lane.*` moves, which the hook `recordLane` reads each tick -
            every lane's ride, and during a pass each armed hand sampled
            against the file's clock. Absent - a replay, a tree dump - nothing
            is recorded, and the lanes a pass ended in arrive from the log
            instead. */
        void setLanes (LaneTable* table) noexcept { lanes = table; }

        /*  THE OSC CURVES ARMED FOR RECORDING (namespace draft 45, O.9), which
            the pass's hook samples into and `advanceCurves` reads to leave a
            curve the device is reporting unsent. */
        void setCurves (CurveTable* table) noexcept { curveTable = table; }

        /*  A PASS ON AN OSC CUE'S CURVES: the cue fired, its clock moved to
            `from`, the run made or found - `curve.record`'s, as
            `startLanePass` is `lane.record`'s. Empty when nothing could fire. */
        std::string startCurvePass (Engine& engine, std::int64_t tick, const std::string& cueId,
                                    double from, const std::string& runId);

        /*  WHAT TO LISTEN TO (O.10, YB): the addresses of the armed curves, by
            device, for each device that can be asked over OSCQuery and whose
            `rx` is on - nothing while no curve is armed, or under the lock. */
        tree::MountListener::Wanted listenWanted() const;
        void resetAudioPreparation() { armedStandby.clear(); }

        /*  WHAT A CLOCK MOVE GAVE BACK, handed to the hooks to put back
            (2026-10-02, K5, namespace draft §23.16; the author's ruling 6d).
            `audio.clockMoved` revokes the prepared runs in its handler - it
            must, before the show is rebuilt on the new graph - and a handler
            cannot put back what they pre-sent: the `node.set`s would reach a
            replay twice, once from the log and once from itself. So it hands
            the runs it revoked here, and `armStandby` writes their values back
            once the engine would take a write again - the outage over - and
            then makes the standby ready afresh, after them. Hook state: a
            replay takes the `node.set`s from the log and never reads this.
            The settings operations (`audio.apply`, `audio.setup`,
            `plugin.load`) hand theirs over the same way since K5's extension. */
        void putBackWhenWritable (const std::vector<std::string>& revokedRuns);

        /*  The runs, for the one caller outside the Runner that has to ask
            about them: `go`, whose cursor has to know whether a manual group
            still has rounds to play before it lets the pointer out of it.
            Const, because the table's one writer is the command handler and
            that is the whole point of the arrangement. */
        const RunTable& runTable() const noexcept { return runs; }

        /*  Each logical input's loudest sample over the last tick, in decibels,
            -120 for silence - taken from the player once a tick, and empty with
            no player (Phase 9b). What the tree publishes as each named input's
            meter. */
        const std::vector<double>& inputMetersDb() const noexcept { return inputMeters; }
        Player* player() const noexcept          { return audio; }

        /*  EACH SOUND TRIGGER THAT HOLDS A DETECTOR, AND ITS METER (namespace
            draft §168, BRJ): the follower's loudest over the last tick, in
            decibels, -120 for silence - taken once a tick whether or not its
            bank is armed, so the meter moves while somebody sets the levels.
            Empty with no player. What the tree publishes as `trigger/meter`;
            a sound trigger not here reads -120. */
        const std::vector<std::pair<std::string, double>>& soundMetersDb() const noexcept { return soundMeters; }

        /*  THE LEAD A SOUND'S CLIP IS PLACED AFTER ITS CROSSING (namespace draft
            §168.3, BQO), in samples: a constant of the tick and the block, so
            the delay is the same every time. Long enough that the sample it
            names is never in the past when the launch is placed - see the
            definition for the arithmetic. Nought with no player. */
        std::int64_t soundLeadSamples() const noexcept;

        /*  A SOUND PRESSED ITS CUE (namespace draft §168, BQO, BRL): `trigger.
            heard`'s, as `trigger.fire` presses a sampler member or a pool -
            `pressMember`, with no velocity (BQR) - and the launch it asks for,
            or the restart, placed a lead after `sample`, the crossing's.
            Answers the refusal word, or empty. */
        std::string pressBySound (Engine& engine, std::int64_t tick, const std::string& cueId,
                                  const std::string& origin, std::int64_t sample);

        /** How many samples make a tick. Set once, from the tick schedule. */
        void setSamplesPerTick (int samples) noexcept { samplesPerTick = samples; }

        //======================================================================
        /*  WHERE A LAUNCH GOES ON THE AUDIO SIDE'S COUNT (namespace draft §58,
            RD.9; AFS, AGF), as serve says it each tick from the pair. Left as
            it is made - alone, unpaired, a replay, every rig - every launch is
            placed as it always was: the launch latency ahead of the count as
            the tick that places it found it.

            A MACHINE THAT LEADS WITH A FOLLOWER places every launch on its own
            tick grid (`onTicks`): the tick it was decided on, the launch
            latency and the EXTRA LEAD (AFS) further on - the follower's Δ,
            which it measured and said, so a follower Δ behind has the launch
            in time - a pure function of the tick, which the follower can work
            out too.

            A MACHINE THAT FOLLOWS, once its clock map is trusted (`mapped`),
            places a launch decided on local tick k where the leader placed
            the same launch: the leader's tick k - `offsetTicks` on the
            leader's grid, its lead on (said in the stream's order, so a lead
            that moves moves for the same launches on both), read on this
            machine's count through the map - the same sample, as near as the
            three lines know it. Until the map is trusted it places it as it
            always did, the launch latency ahead, and adds the extra lead its
            leader adds (`extraLeadTicks`), so each sound stays on the record
            clock, Δ behind the leader's - RD.8's, and what every summary is
            laid against. */
        struct LaunchPlacing
        {
            std::int64_t tickZero = 0;          // where this machine's tick nought sits on the audio side's count
            bool gridKnown = false;             // serve said it: a tick handled late can be told (§197, `samplesBehind`)
            int extraLeadTicks = 0;             // AFS: a leader's Δ, or what an unmapped follower's leader adds
            bool onTicks = false;               // a leader with a follower: launches on the tick grid
            bool mapped = false;                // a follower: launches on the leader's samples
            pair::ClockMap map;
            std::int64_t offsetTicks = 0;       // local tick = the leader's tick + this
            std::int64_t leaderTickZero = 0;
            int leaderSamplesPerTick = 0;
            int leaderLeadTicks = 0;            // the leader's launch latency and extra lead
        };

        void setLaunchPlacing (const LaunchPlacing& placing) { placingNow = placing; }
        const LaunchPlacing& launchPlacing() const noexcept { return placingNow; }

        /*  THE ONE PLACE A TICK BECOMES A SAMPLE (RD.9): where local tick
            `localTick` sits on the audio side's count - on a mapped follower,
            where the leader's tick of the same moment of the record clock sits,
            read through the map; otherwise this machine's own grid. A seat's
            sounds are launched here (`seatAt`), and through `launchTarget`
            every launch a tick decides. */
        std::int64_t sampleOfTick (std::int64_t localTick) const noexcept;

        /*  HOW FAR THE COUNT HAS GONE PAST TICK `tick` ON THIS MACHINE'S OWN
            GRID (namespace draft §197, BXN): under a block where the tick thread
            is on time, a second and more where the machine is behind and works
            through its ticks. Nought where nobody said where the grid sits - no
            player, a replay, most rigs. A sound's playhead is read off the
            count, so a playhead said to be tick `tick`'s has this taken off. */
        std::int64_t samplesBehind (std::int64_t tick) const noexcept;

        /*  THE SAMPLE A LAUNCH DECIDED ON `tick` STARTS ON, `ticksAhead` the
            launch latency and `now` the count as the tick found it - for a GO,
            a group's member, a follow-on, a code fired with a sound alike,
            since every one of them comes through `launchIfDue`. */
        std::int64_t launchTarget (std::int64_t tick, std::int64_t now, int ticksAhead) const noexcept;

        /*  HOW FAR AHEAD OF THE RECORD CLOCK a sound placed on the leader's
            samples sounds, in seconds: a follower applies the leader's records
            a fixed delay late, and its own tick k sits that much later than
            the leader's tick of the same record moment. What a summary made to
            be laid against the leader's takes back off such a sound's
            playhead (`summaryNow`); nought unless mapped. */
        double recordLagSeconds (std::int64_t tick) const noexcept;

        /*  LAUNCHES A MAPPED FOLLOWER COULD NOT PLACE ON THE LEADER'S SAMPLE,
            its tick having found that sample too close or gone: a sound moved
            into its file by the lateness and launched on a later sample of the
            leader's (RD.9), or, where it cannot be moved, launched as soon as
            it could. Counted since the Runner was made; serve says those of
            this link in `pair/late`. */
        std::int64_t lateLaunches() const noexcept { return lateLaunchCount; }

        /*  Where the show's media lives: the bundle's `media/` folder.

            A cue names its file RELATIVE to that, because a show travels
            between machines and an absolute path is a fact about the one it was
            authored on. Resolving it here rather than in the audio side keeps
            the Player free of any idea what a bundle is - it is handed a path
            that exists, or the run fails before it gets there. */
        void setMediaFolder (std::string folder) { mediaFolder = std::move (folder); }

        /*  WHO LOOKS FOR A FILE ON THE DISK (audit 2026-12-24, A7; namespace
            draft §188, BWW): a locator, on a thread of its own, told the same
            folder by whoever sets the one above. Without one - a replay, a
            unit rig - the tick thread asks the disk itself, as it always did.
            Not owned; outlives the Runner or is taken away first. */
        void setMediaLocator (audio::MediaLocator* locatorToAsk) noexcept { mediaLocator = locatorToAsk; }

        /*  Where a cue's plugin states live: the bundle's `plugins/` folder,
            which a cue's `fx/stateFile` names a file under - as `media/` is to
            `media/file`, and for the same reason. */
        void setPluginsFolder (std::string folder) { pluginsFolder = std::move (folder); }

        /*  Where a MIDI cue's bytes go. Null is legal and is what a replay has:
            the run is created and finishes on the ticks the log says, and
            nothing reaches a port - exactly as a mount table's absence leaves a
            network cue's record reproducing with nothing on the wire. */
        void setMidiSink (midi::MidiSink* sink) noexcept { midiOut = sink; }

        /*  WHETHER THE AUDIO IS OUT (PRD §6.2), asked by `go.doh`'s handler so
            a press accepted in an outage can say at once what waits for the
            clock (Doh! D4's review, OJ). Handler state: the answer is the audio
            status the `audio.connection` records write, which a replay
            re-applies - `registerAudioSettingsCommands` hands it in, for `serve`
            and `replay` alike. Unset is never out. */
        void setOutage (std::function<bool()> isOut) { outage = std::move (isOut); }

        /*  THE PROCESS CUES' PATCHES (namespace draft §51): what runs each running
            process cue's Pure Data patch, one to a thread. Null - a replay, a rig,
            a tree dump - and a process run plays and ends as the log says, with no
            patch run: what a patch made Go.dot do is in the log as its own records. */
        void setProcesses (process::ProcessHost* host) noexcept { processHost = host; }

        /*  THE TREE AS LAST PUBLISHED, for the rows of the show a patch hears
            ([r /godot/...]): handed in by serve after each publish, as the
            surfaces are. Tick thread. */
        void noteSnapshot (std::shared_ptr<const tree::TreeSnapshot> snapshot) { lastSnapshot = std::move (snapshot); }

        /*  WHAT ARRIVED ON THE MIDI PORTS (PC.3), for the patches whose cue
            listens on a port: filled by the input thread, taken once a tick. */
        void setProcessMidi (process::MidiInbox* inbox) noexcept { processMidi = inbox; }

        /*  THE SHOW'S SERIAL PORTS, OPEN (namespace draft §51, ACR; PC.10): where
            a patch's line to `/godot/serial/<id>/out` goes. Serve only; null -
            a replay, a rig - and the line goes nowhere, as a device write does. */
        void setSerialPorts (serial::SerialTable* ports) noexcept { serialPorts = ports; }

        /*  A LINE A SERIAL PORT READ, as `serial.heard` applies it: what the
            patches hear at the next tick and the tree's last line - in a replay
            too, which opens no port. */
        void noteSerialLine (const std::string& port, const std::string& line, std::int64_t tick)
        {
            serialHeard.note (port, line, tick);
        }

        const serial::HeardLines& heardLines() const noexcept { return serialHeard; }

        /*  THE SPACEMOUSE'S SIX AXES THIS TICK (PC.3), or none when the puck is
            not live - handed in by serve before `beforeTick`, for a patch that
            hears `/godot/puck`. And whether one does: serve opens the puck for
            it as for an armed curve. */
        void notePuck (std::optional<std::array<double, 6>> axes) noexcept { puckAxes = axes; }
        bool processesWantPuck() const noexcept { return puckWanted; }

        /*  `process.send`'s handler (PC.3): atoms for a name a running patch
            hears, handed over at the next tick. False when the run is not a
            running process cue. */
        bool queuePatchInput (const std::string& runId, process::Input input);

        /*  WHAT EACH DCA IS TRIMMING BY (PRD §3.28), added to the level of
            every run whose cue - or whose group's cue - is marked with it, and
            moved by a fade that names one. Null where nothing was handed in, in
            which case every DCA trims nothing: the Runner's arithmetic is
            unchanged for a show that declares none. */
        void setDcas (DcaTable* table) noexcept { dcas = table; }

        /*  THE EQ AND SENDS A LOCKED SHOW IS RIDING (LiveEdits.h, 2026-09-25):
            asked before the show wherever a cue's EQ or routing is read - at
            the arm, and for a sounding cue whenever the layer moves. Null
            where nothing was handed in, which is every tool but serve and
            replay. */
        void setLiveEdits (const LiveEdits* layer) noexcept { liveLayer = layer; }

        /** The same layer to be written, by a seat alone: the leader's in place of this machine's (BXV). */
        void setLiveEditsForSeat (LiveEdits* layer) noexcept { liveLayerToSeat = layer; }

        /*  WHICH SET ENTRY IS WHICH SLOT OF THE GRAPH (2026-09-26): a cue's
            inserts are sent by slot, and the slots are the graph's, fixed when
            it was built - never counted off the set as it stands now. Null, or
            a table with no graph, and the set's own order is the slots, which
            is what a replay and a test rig have. */
        void setPlugins (const plugin::PluginTable* table) noexcept { pluginTable = table; }

        /** The catalogues a fade on a plugin value reads a default from (§26). */
        void setCatalogues (const plugin::CatalogueStore* store) noexcept { catalogues = store; }

        /*  WHO IS HOLDING WHICH NODE, for the fader edges (PRD §3.9a): a
            fader-start counts only from a fader released at the bottom, and a
            fader-stop only when the hand lets go there, and the touch table is
            where "released" is known. Read in the tick hook, which is the
            thread that owns it. Null in a replay, which runs no hooks and so
            reads no edges: the presses and releases they caused are records. */
        void setTouches (const tree::TouchTable* table) noexcept { touches = table; }

        //======================================================================
        /*  SAMPLER STRIPS (PRD §3.27, Phase 6). A press and a release on a
            strip, applied - the handlers of `strip.press` and `strip.release`,
            which a surface, the virtual panel, the page and the fader edges
            below all send. Answer a refusal word, or empty when applied
            (which includes a press on a strip with nothing on it: a pad hit
            between banks is not a mistake).

            `velocity` is 1 to 127, or -1 for a press that carries none - a
            fader lifted, a button, a cue fired by name. */
        std::string pressStrip (Engine& engine, std::int64_t tick, const std::string& stripId,
                                int velocity, const std::string& origin);
        std::string releaseStrip (Engine& engine, std::int64_t tick, const std::string& stripId,
                                  const std::string& origin);

        /*  A sampler member waiting for a voice takes one: `run.arm`'s
            handler. The hook sends it when a track has come free; anyone may,
            as with every engine-origin command. */
        void armAgain (Engine& engine, const std::string& runId);

        /*  A SAMPLER MEMBER FIRED BY NAME - `cue.fire`, a trigger, a start
            cue from the live recorder - is a press on the strip it holds.
            Answers the refusal word when there is none (`needs-strip`), or
            empty when the press was made; and whether the cue was a sampler
            member at all, so every other cue fires as it always did. */
        bool isSamplerMember (const std::string& cueId) const;
        std::string pressMember (Engine& engine, std::int64_t tick, const std::string& cueId,
                                 const std::string& origin, int velocity = -1);

        /*  AND LET GO OF BY NAME (namespace draft §74, AQU): `cue.release`, a
            key trigger's key coming up. A hold member stops, as its strip's
            release stops it; anything else lets go of nothing. Never a refusal:
            a hand coming up off a key is not a mistake. */
        void releaseMember (Engine& engine, std::int64_t tick, const std::string& cueId,
                            const std::string& origin);

        /*  WHETHER A STRIP MEMBER IS A CUE THAT NEITHER SOUNDS NOR SHOWS - an
            OSC, MIDI or script cue, a group, a fade - which only a cart's bank
            holds (namespace draft §74, AQN): pressed, it is fired; its fader
            rides nothing and starts nothing. NOT A POOL (namespace draft §168,
            BQT): a group too, but one whose press plays its next member - fired
            as a macro, it would be a sequence nobody steps. */
        static bool firedFromAStrip (const Run& run) noexcept
        {
            return run.kind != "media" && run.kind != "video" && ! run.pool.on;
        }

        /*  A TIME GROUP'S MEMBER (namespace draft §60): a cue whose parent is a
            time group - not its header's or its footer's, whose parent is the
            section. Its code starts it (TG.7, `timeTick`); `cue.fire` and
            `trigger.fire` start it by hand while its group is armed. */
        bool isTimeMember (const std::string& cueId) const;

        /*  A TIME GROUP'S MEMBER FIRED BY NAME OR BY A TRIGGER WHILE ITS GROUP
            IS ARMED (namespace draft §60, AJB, the implementer's call): an
            operator's manual start for when the code has failed - begun now,
            from its top, free-running, as if the code had reached its time, its
            pre-wait counting from the press as it counts from its time. A run
            of its own under the armed group, named from the group's run as the
            code's are, or `runId` when a record hands one in; empty when the
            group is not armed - `needs-go`, TG.2's answer, as a sampler member
            with no bank armed is `needs-strip`. The code's own loading for that
            member is left alone: it starts again when the code reaches its time.
            A handler's. */
        std::string fireTimeMember (Engine& engine, std::int64_t tick, const std::string& cueId,
                                    const std::string& runId);

        //======================================================================
        /*  WHERE EACH INCOMING CODE IS (namespace draft §60, TG.5; AIO, AIP):
            its map - an anchor frame, the sample it fell on, a speed, a state
            (timecode/CodeMap.h) - by its source, `ltc:<input>`, `mtc:<port>`
            or `clock`. `code.heard` is the ONE place it is learnt: a watcher
            in serve says a turn, the record's handler keeps the map it says,
            and a replay applying the records - no decoder, no MIDI - reaches
            the same maps; a backup keeps its main's, moved onto its own clock
            by the follower. TG.7 fires members on it and TG.8 and TG.9 chase
            it; TG.5 keeps it and the readouts read it. Handler state, carried
            in a position and set by a seat (RD.8).

            `jumped` says the record's turn was one (TG.7): the source's count
            of jumps moves, which is how a time group's hook learns that the
            code appeared, came back or located since it last looked. */
        void noteCodeHeard (const std::string& source, const timecode::CodeMap& map, bool jumped = false);
        const timecode::CodeMap* codeMapOf (const std::string& source) const;
        const std::map<std::string, timecode::CodeMap>& codeMaps() const noexcept { return codesHeard; }

        /*  THE CHASERS RE-SEATED WHERE THE CODE IS (namespace draft §60, TG.8;
            AIG, AIH): what a `jumped` turn's `code.heard` does after it keeps the
            map - for every time group armed on `source` - and what `code.seat`
            does for the one group `groupRun` a hook found armed while its code
            ran. Decided at the code's place a seat's lead after `sample` (the
            record's own: the anchor a turn names, the sample a hook read), so a
            replay decides alike:

              - a chaser that should be playing there and is: brought into step
                where it is - a jump, a cut, a seek across slices - never
                started again;
              - one that should be playing and is not: seated at its offset, as
                load to time seats a cue (`seatPlan`), a scene with its members
                (`seekGroup`, or the round solved where none stands), a movie
                fired and sought; what was loaded or asked for it from its top
                let go first;
              - one that should not be playing - its time ahead, its material
                over - and is: ended as a jump ends what it abandons;
              - at a locate (`locate`), a member of any kind asked for its
                sample and not yet playing is cut, never having sounded: its
                time on the old line no longer stands, and if it is still
                ahead the group's hook loads it again.

            Free runners playing are never touched (AIH). Answers every run name
            it drew, in order, from `supplied` first, as a jump does. Handler
            state only, and the document: a replay applying the records seats
            the same runs under the same names. */
        std::vector<std::string> seatChasersOnCode (Engine& engine, std::int64_t tick, const std::string& source,
                                                    const std::string& groupRun, std::int64_t sample, bool locate,
                                                    const std::vector<std::string>& supplied);

        /*  Whether a group run was seated on its code already (`codeSeated`). */
        bool seatedOnCode (const std::string& groupRun) const { return codeSeated.count (groupRun) > 0; }

        /*  WHAT `sync/ltcIn*` OR `sync/mtcIn*` READS for a source the show names
            (empty for none), at Go.dot's sample `now`: serve's, once a tick,
            only for a source that is named - the publish of a show with none
            is what it was. */
        timecode::CodeReadout codeReadout (const std::string& source, std::int64_t now) const;

        /*  The sampler strips of every surface, in the order a group fills
            them: surfaces in document order, then each strip's index. Read
            once per show revision. */
        const std::vector<std::string>& samplerStrips();

        /*  THE HAND'S EDGES ON FADER STRIPS, in one place each.

            A START IS A TOUCH (author, 2026-09-23): the fader has flown to the
            member's `initialLevel` and waits there, and a hand landing on it
            starts the clip at wherever the fader is. `touchDwellTicks` is how
            many ticks a touch must last before it counts - nought, so it counts
            on the tick it arrives. It is a number because the D700's faders
            report touches nobody meant: 58 of 81 in one capture landed within
            150 ms of a nearby button press, a hand reaching past (PRD §3.16).
            If reaching for the master section fires samples, this is what the
            bench raises, at the price of that much latency on every start.

            A STOP is §3.9a's fader-stop: a hold clip's trim at or below
            `parkedDb` with nobody touching it - released at the bottom. */
        struct FaderEdge
        {
            static constexpr double parkedDb = -118.0;
            static constexpr int touchDwellTicks = 0;
        };

        /*  The level a velocity or a pressure byte asks for, on one scale:
            127 is 0 dB, 1 is `floor`, straight between them in dB; nought is
            the floor too (a pressure of nought is ignored before it gets
            here). One function for both, because a pad is a fader without a
            motor and both bytes are where its fader would be. */
        static double levelForByte (int byte, double floor) noexcept;

        /*  A FADER SOMEBODY PULLED TO THE BOTTOM, lifted for a sound somebody
            asked to hear: the run's trim, at or below `parkedDb`, goes to the
            cue's `initialLevel`, or to unity when that is the bottom too. What
            a press that is not the touch does (`pressStrip`), and what a level
            lane's pass does at its start (`startLanePass`, namespace draft
            §30.4) - a pass at -120 dB records a ride nobody can hear. A trim
            above the bottom is left where the hand put it. */
        void liftParkedFader (Run& run, const juce::ValueTree& cue) const;

        /** The published `/godot/engine/launchLatencyTicks`, or 0 with no audio. */
        int latencyTicks() const noexcept;

        /*  Called on the tick thread immediately before the tick's commands are
            drained, so that what it observed is applied on the tick it observed
            it. Everything it wants to change, it changes by submitting. */
        void beforeTick (Engine& engine, std::int64_t tick);

        //======================================================================
        /*  What `go` and `cue.fire` do, once the command layer has decided
            which cue. Returns the run identifier that was launched or created,
            empty when the cue is not one that plays.

            `runId` is the identifier to use when one has to be created - the
            command layer draws it so that the log record carries it.

            `tick` IS THE COMMAND'S OWN TICK and not the Runner's, because a
            pre-wait is a deadline and a deadline computed during a replay must
            land where it landed live. The hooks that set `currentTick` do not
            run in a replay; `CommandContext::tick` is right in both. */
        std::string fire (Engine& engine, std::int64_t tick, const std::string& cueId,
                          const std::string& runId);

        /*  What GO does, which is more than firing a cue once the pointer can
            be inside a group.

            A member of a manual sequence group is not a cue that plays on its
            own: it plays AS PART OF the group, so the group's run has to exist
            to be its parent, its header has to have run, and its footer will
            run when the members are done. If the operator's pointer is three
            levels down and none of those groups is live, GO creates the whole
            chain - outermost first - and then the member.

            THE IDENTIFIERS ARE SUPPLIED OR DRAWN, in that order, which is what
            makes it replayable: a `go` record carries EVERY identifier it
            created rather than only one, and a replay hands them back in the
            same order. The record is variadic because the number is a property
            of how deep the pointer was, not a constant. */
        std::vector<std::string> fireStandby (Engine& engine, std::int64_t tick,
                                              const juce::ValueTree& list,
                                              const std::string& cueId,
                                              const std::vector<std::string>& supplied);

        /*  Arms a cue without firing it: the standby path. Same return. */
        std::string arm (Engine& engine, std::int64_t tick, const std::string& cueId,
                         const std::string& runId);

        /*  THE HORIZON REACHING A BLOCK: what `run.prepare` calls.

            PRD §3.12. The pointer landing on a cue is the moment to get ready,
            and getting ready is more than an arm when the cue sits inside a
            scene: every group between the pointer and the list is created,
            OUTERMOST FIRST and each parented to the level above, its run in
            state `preparing` and its job in the phase of the same name - which
            runs whatever of that group's header can be run ahead. Then what the
            innermost would launch first is armed underneath it.

            OUTERMOST FIRST BECAUSE THAT IS THE ORDER A GO WOULD RUN THEM IN. A
            chain prepared inside-out would position a source and then have an
            outer header move it again, and the desk would end up holding the
            wrong one of two correct values.

            IT DOES NOT REACH THE NEXT SIBLING GROUP. §3.12 extends the horizon
            "from one row to a block", and two scenes prepared at once would
            hold two scenes' worth of slots - in a mechanism whose whole subject
            is that slots are scarce.

            Identifiers supplied or drawn, in that order, exactly as
            `fireStandby` does and for the same reason: the record carries every
            one it made and a replay hands them back. */
        std::vector<std::string> prepareStandby (Engine& engine, std::int64_t tick,
                                                 const juce::ValueTree& list,
                                                 const std::string& cueId,
                                                 const std::vector<std::string>& supplied);

        /*  THE LOAD: what `list.loadToTime` calls, and what `list.aim` and
            `run.seek` call again while the list is loaded (namespace draft
            §117, 2026-10-25). Until then it was the jump itself.

            PRD §3.13. An operator asks for the show as it was, and this makes
            it ready - the standby cue held at the second, silent, the values
            every cue before it had set sent - for the GO that plays it from
            there (`releaseHeld`). One record whose applied arguments carry
            every run identifier it drew, in the order it drew them, because a
            replay never draws one of its own.

            IT ENDS WHAT THE JUMP ABANDONS BEFORE IT BUILDS ANYTHING, the way
            `run.kill` ends a run: every descendant, AND NO FOOTER. A footer is
            arbitrary and need not be an inverse - which is exactly why §3.13
            recomputes forward rather than unwinding - so running one here would
            be arbitrary work fighting the values the jump is about to send, and
            a footer that blocks on a fade would make the jump wait for it. The
            claims come back in the same drain, so the plan's land rather than
            queue behind runs this has just ended.

            TWO THINGS IT DOES NOT TOUCH: the runs of OTHER lists, because a
            jump is scoped to its own list and two lists can be live at once - a
            slot held by another list is precisely the "something else" a
            pending claim means - and, when it exists, the persistent section,
            whose cues are re-asserted rather than restarted.

            Returns every identifier it drew. */
        std::vector<std::string> loadToTime (Engine& engine, doc::ShowDocument& editable,
                                             std::int64_t tick, const std::string& listId,
                                             const std::vector<std::string>& supplied);

        /*  WHAT A LOAD TO TIME HOLDS, PER LIST (namespace draft §117; the
            author, 2026-10-25: "something like in QLab ... scrub upcoming
            cues to skip running a section and at the same time reset the data
            of the runs before it"). The standby cue made ready at a second:
            the plan it was built from, and the runs the hold made - sounds
            armed part way in and not launched, scenes held in the `prepared`
            phase. GO releases it (`releaseHeld`); a new aim at the loaded cue
            builds it again at the new second; the pointer walking away gives
            it back as any block left behind. Handler state: a replay holds and
            releases the same runs. */
        struct Held
        {
            std::string cue;
            double offset = -1.0;
            Plan plan;
            std::vector<std::string> runs;

            /*  WHAT WAS GOING, HAS NO SECOND, AND GOES ON THROUGH THE LOAD - a
                mic, a backdrop, a patch - by cue. Not the hold's: given back or
                released, it is left as it is. */
            std::map<std::string, std::string> standing;

            /** The tick the hold was made on: the history stood still from then. */
            std::int64_t at = 0;

            /*  LOADED PAST ITS END, with nothing of it left to make ready (audit
                2027-01-02, C51): a hold all the same, whose GO plays nothing and moves the
                pointer on, as one never fired tonight has had it. */
            bool isOver = false;
        };

        /** The hold a GO on `standby` would release, or null. */
        const Held* heldFor (const std::string& listId, const std::string& standby) const;

        /** Whether the list's hold is on this cue: a new aim there is a scrub. */
        bool isHeldAt (const std::string& listId, const std::string& cueId) const;

        /** Whether this run is one a hold made. */
        bool isHeld (const std::string& runId) const;

        /*  WHAT A FIRE BY NAME DOES WITH A LOAD (audit 2027-01-02, C51). Of the cue that is
            loaded, it plays it from its second: true, the names it drew left in `heldNames`,
            which the record carries and a replay hands back. Of one the load only holds
            ready beside it - a scene of an earlier step - that one is taken out of the load
            and ended, and the fire starts it from its top. */
        bool fireHeld (Engine& engine, std::int64_t tick, const std::string& cueId);

        /*  A LOAD WHOSE LIST STANDS ON ANOTHER CUE NOW IS FORGOTTEN, by the handler that moved
            it, its block given back there and then: left to the hook, a replay, which runs
            none, still had it, and a fire by name played from its second there. */
        void forgetLeftLoads (std::int64_t tick);

        /*  And one that has made ready the act, or the scene, another cue of it is fired in:
            the act is that cue's now, and a load let go of later took it down. */
        void forgetLoadsAround (std::int64_t tick, const juce::ValueTree& cue);
        void setHeldNames (std::vector<std::string> names) { heldNames = std::move (names); }
        std::vector<std::string> takeHeldNames() { return std::exchange (heldNames, {}); }

        /*  THE RELEASE, what `go` does on a loaded standby: the held runs are
            asked for - launched where they were armed, the scenes carried on
            from their second, the members still to come made due - and the
            pointer lands after the target as a jump's did. Returns the
            identifiers it drew. With no document, what a fire by name does of it:
            the pointer, the history and the Doh! are then not its to touch. */
        std::vector<std::string> releaseHeld (Engine& engine, doc::ShowDocument* editable, std::int64_t tick,
                                              const std::string& listId, const std::vector<std::string>& supplied,
                                              std::uint64_t serial);

        /*  A SCRUB OF A HELD RUN (`run.seek`): the second asked for, read as a
            second of the loaded cue, becomes the list's aim and the hold is
            built again there. Returns the identifiers it drew. */
        std::vector<std::string> seekHeld (Engine& engine, doc::ShowDocument& editable, std::int64_t tick,
                                           const std::string& runId, double seconds,
                                           const std::vector<std::string>& supplied);

        /*  A SEEK: what `run.seek` calls (author, 2026-09-18: "I'd like to be
            able to scrub active cues and groups").

            A MEDIA RUN moves to that second of its file: the voice is stopped
            and asked for again at the new offset, on the same track, at the
            level it was playing at, and the run stays the run it was - same
            identifier, same row, same fade aimed at it. Answers false for a
            run that is not media or is over.

            A GROUP RUN is re-seated at that second of its own timeline: what
            it held is ended the way a jump ends what it abandons - no footer -
            and its members are built again under the SAME group run, each
            over, sounding at its offset or waiting for its due tick, from the
            solver's own answer for the scene at that second. That is how a
            member already finished comes back when the hand scrubs to before
            it. Nothing beside the group is touched: a bed the operator started
            earlier keeps sounding as it was. Returns every identifier it drew,
            in order, for the record. A group the walk cannot time - a manual
            sequence, a loop, a shuffle - returns nothing and changes nothing.

            (K9, 2026-10-02, namespace draft §23.18:) A SCENE THE WALK CANNOT
            TIME IS SOUGHT IN THE ROUND IT IS IN, once one has begun: a timeline
            or an automatic sequence that loops, shuffles, plays some of its
            members or has a header. `seconds` are the scene's own, as its
            `position` reads; the round's second is that less where the round
            began, clamped to the round, and a second inside a header changes
            nothing. A manual group and a sampler bank still change nothing.

            (2026-10-05, namespace draft §30.4:) A MEDIA RUN WITH RANGES LANDS AT
            THE SECOND ASKED, inside the range that holds it, by K8's
            `sliceFrom` - not at that range's in-point. In the range it was
            already in it keeps the pass it was on when `keepPass` says so (a
            scrub); every other landing is the range's first pass. A second in
            a gap between ranges is the next range's start, and one at or past
            the last out-point is a hair inside the last range's end - never
            the top of the file. */
        bool seekMedia (Engine& engine, std::int64_t tick, const std::string& runId,
                        double seconds, bool keepPass);

        /*  A MOVIE SOUGHT (namespace draft §47, AAC): its playhead stepped to
            `seconds` of the file a horizon ahead, landing by §30.4's rules over
            its Ranges as a sound's does - inside a range at that second, on the
            pass it was on when `keepPass` asks; in a gap at the next range's
            in point; past the last out point a hair inside it; with none,
            within the file - and the sounds locked to it sought to the same
            second. Until those sounds are playing again the picture holds the
            frame it was sought to, and runs on from the sample they start on,
            so picture and sound leave the seek together. False for a video run
            that is not a movie - a fill, a picture, a capture has no second to
            go to. */
        bool seekMovie (Engine& engine, std::int64_t tick, const std::string& runId,
                        double seconds, bool keepPass, bool soundsToo = true);

        /*  A LEVEL LANE'S PASS STARTS (namespace draft §20.9; 2026-10-05,
            §30.4): what `lane.record` calls. The cue is fired as `cue.fire`
            fires it, and the run it hands back plays from `from` - nought being
            the cue's own start, its start offset or its first range's in-point
            - whatever it was doing: one already sounding (a sampler member
            muted at the bottom of its fader plays on) is moved there, and one
            still on its way out from the last pass's stop is taken back from
            it, as a seek takes it. A fader pulled to the bottom is lifted as a
            press lifts it (`liftParkedFader`), so the pass is heard. Returns
            the run, empty when the cue does not play. */
        std::string startLanePass (Engine& engine, std::int64_t tick, const std::string& cueId,
                                   double from, const std::string& runId);

        /*  WHETHER A RUN CAN CARRY A PASS IT DID NOT START (namespace draft
            169): what `lane.join` asks. A live media run of that cue that
            nothing has taken back - not whether it sounds this very tick,
            which the hook that sends the command has looked at, and which a
            replay need not reproduce to the tick. */
        bool joinsLanePass (const std::string& runId, const std::string& cueId) const;

        std::vector<std::string> seekGroup (Engine& engine, std::int64_t tick,
                                            const std::string& runId, double seconds,
                                            const std::vector<std::string>& supplied);

        /*  WHETHER A SEEK SENT NOW WOULD MOVE THIS RUN (K9): the gate both
            `seekGroup` and `seekMedia` keep, read from handler state and the
            document alone, so the handler may ask it. A media run that is not
            over and Doh! has not taken back; a group run the machine paces - a
            timeline or an automatic sequence - that the walk times as written
            (in its own pre-wait too), or that has begun a round. Published as
            `run/seekable` through `mirrorSeekable`, so the clients offer the
            scrub where this says yes and nowhere else. */
        bool seekableNow (const Run& run) const;

        /*  Whether a seek on this scene takes the walk's road - fired to play
            once, its round the members as written - rather than its round's
            (K9's review, MX): the run's own record, and the walk's shape. */
        bool seeksAsWritten (const Run& run, const juce::ValueTree& group) const;

        /*  Where the media lengths live, for the solve behind a jump.

            Held by pointer and not owned, as the parameter tree holds it, and
            for the same reason: a length learned after the show opened swaps
            the map, so what is held is the POINTER TO THE OWNER and the map is
            asked for where it is used. A test may hand in a map of its own
            instead, and `wfg replay` hands in the lengths its log recorded.
            Absent - a replay with none, a test, a bundle with no media folder -
            every length is unknown, which the solver reports as a confused
            entry rather than a guess. */
        void setMediaDurations (const std::map<std::string, double>* durationsToRead) noexcept
        {
            fixedDurations = durationsToRead;
            durations = durationsToRead;
        }

        /*  THE RENDERS OF THE OPEN EDITS (namespace draft §55, ADM, ADP), asked
            for at the top of each tick as the lengths are and held for that
            tick. A snapshot that moved is a render that landed: the standby
            is made ready again when its edit was waiting for one, and an
            armed cue whose played file changed is armed again. Nothing
            handed in - a replay, a test - is no renders: an open edit then
            plays nothing and is as long as its sections. */
        void setEditRenders (std::function<std::shared_ptr<const audio::EditRenders>()> source)
        {
            renderSource = std::move (source);
        }

        /** The object that learns them, when there is one. */
        void setMediaInfo (const audio::MediaInfo* infoToRead) noexcept
        {
            mediaInfo = infoToRead;
        }

        /*  THE POINTER MOVED AWAY BEFORE ANYBODY PRESSED ANYTHING: what
            `run.revoke` calls.

            ANTICIPATION IS ONLY AS GOOD AS ITS REVOCATION (§13.1), and this is
            the second half of the bargain. A horizon reserves voices and claims
            slots on the strength of where the pointer is; a pointer that has
            gone somewhere else makes every one of those a resource held for a
            scene nobody is about to run - and §3.9e's whole subject is that
            they are scarce.

            THE HANDLER FINISHES THE RUNS ITSELF rather than asking `run.ended`
            to, and that is deliberate. No existing path ends an armed,
            never-launched run: `observeEdges` ends one on `sawPlaying &&
            ! playing`, and a run that never played never saw either. PR 4.1
            closed that leak for `run.kill`; this is the same finish, reached
            from the other side. And it carries a REASON - `warning = revoked` -
            which `run.ended` has nowhere to put, since `error` is documented as
            failed-only and a revocation is not a failure.

            Depth first, children before parents, so nothing watching ever sees
            a finished group with live members underneath it. */
        void revokePrepared (std::int64_t tick, const std::string& runId);

        /*  A run whose pre-wait has elapsed, doing what firing it would have
            done had there been no wait. What the `run.fire` command calls.

            SEPARATE FROM `fire` because by now the run exists, its identifier
            is in the log, and its cue may have been edited since - so this
            takes a RUN and not a cue, and re-reads nothing that was already
            decided. */
        void fireNow (Engine& engine, std::int64_t tick, const std::string& runId);

        /*  A group spawning one of its members: the child run is created,
            armed if it is media, and left ready. What `run.spawn` calls.

            SPAWNING IS NOT LAUNCHING, and the two are separate records because
            they are separate moments. An auto sequence spawns the next member
            while the current one is still playing - which is what pays the disk
            before the chain reaches it - and launches it when the current one
            reports done. Returns the child's run identifier.

            `fromItsRecord` is `run.spawn`'s own call (namespace draft §24, GZ):
            a spawn a group's job decided before a Doh! that brought the group
            back to life in that same tick is born done. Every other road - a GO,
            the horizon - is decided after the Doh, and spawns as ever. */
        std::string spawnChild (Engine& engine, const std::string& parentRun,
                                const std::string& cueId, const std::string& runId,
                                std::int64_t tick, bool fromItsRecord = false);

        /*  A run that was spawned and is now to begin: its pre-wait starts, or
            it fires at once when it has none. What `run.launch` calls. */
        void launchRun (Engine& engine, std::int64_t tick, const std::string& runId);

        /** Every group in flight. Diagnostics and tests; the Runner drives them. */
        const std::vector<GroupJob>& groups() const noexcept { return scheduled; }

        /*  WHERE EACH LIST IS BEING POINTED, and where the last jump landed.

            On the Runner because it is the tick thread's own state about cues -
            PRD §4.10 keeps it out of the document, and a show reopened tomorrow
            correctly has no aim. The parameter tree reads it to publish
            `list/aim`, `list/solve` and `list/statePosition`; `list.aim` writes
            the aim, and `list.loadToTime` writes the state position and retimes
            the history. */
        ListState& listState() noexcept { return lists; }
        const ListState& listState() const noexcept { return lists; }

        /** Whether a run launched on the beat grid still sounds (namespace draft §122, BEC). */
        bool gridLive() const;

        //======================================================================
        /*  THE BEAT GRID (namespace draft §122, BEC; §123, BEH): a clock -
            tempo, ramp and bar, counted in seconds from the anchor - anchored
            by a quantised GO while no run launched on the grid still sounds,
            that GO starting at once and the bars counting from it, and moved
            by a transport cue's tempo verb, the beat it is on kept, stepped or
            ramped. Handler state, so a replay waits the same ticks, but for
            the anchor's SAMPLE: the hook's, set when the anchoring run launches,
            from which a quantised sound's own sample is placed
            (`gridSampleOf`). `tempoSet` says a tempo verb spoke before any
            anchor; until then the show's `sync/bpm` and `sync/beatsPerBar`. */
        struct BeatGrid
        {
            bool anchored = false;
            bool tempoSet = false;
            std::int64_t anchorTick = 0;
            BeatClock clock;
            std::string anchorRun;
            std::int64_t anchorSample = noSample;
        };

        /** The grid as it stands, for a test to read. */
        const BeatGrid& beatGrid() const noexcept;

        /*  WHETHER A SHOWING MOVIE PLAYS THIS FILE, by its name relative to the
            media folder (namespace draft §55.5, ADP): a render a newer one has
            replaced waits while a picture is up on it, as a sounding run keeps
            its file. Tick thread. */
        bool namesMovieFile (const std::string& relativeFile) const;

        /*  The list a cue belongs to, by climbing to the top, or empty.

            Asked by the handlers that append a step - a cue fired by name or by
            a trigger names the cue and not its list - and by the jump, which is
            scoped to one list. */
        std::string listOfCue (const std::string& cueId) const;

        /** How many observation questions have been asked. Diagnostics, and M21. */
        std::uint64_t observationsAsked() const noexcept { return asked; }

        /*  WHERE A PAUSED BED CARRIES ON FROM (2026-10-02, K8, namespace draft
            §23.17): a second of its file for a cue with no slices; for a cue
            with slices, the slice it was in and - since K8's review - how far
            into it, in seconds of the file since the slice's first pass began,
            the passes not wrapped, so a looping slice carries on inside its
            loop and in the same pass. What `run.assert` carries when the
            assertion puts back a bed Esc paused. */
        struct ResumePoint
        {
            double from = 0.0;
            int range = -1;
        };

        /*  Fires a persistent cue the assertion found missing, and marks the run
            as the machine's rather than anybody's. `run.assert`'s handler. With
            a resume point, a media run is armed there rather than at the top. */
        std::string assertCue (Engine& engine, std::int64_t tick, const std::string& cueId,
                               const std::string& runId,
                               std::optional<ResumePoint> resume = std::nullopt);

        /*  ESC ON THE PERSISTENT SECTION (2026-10-02, K8, the author's ruling;
            PRD §3.29, §4.4): called by `run.stopAll`'s handler before anything
            is brought down.

            - Every persistent media run it finds sounding - not finished, not
              already asked to stop, not taken back by Doh! - is PAUSED: which
              run it was, and the file it played. WHERE it had got to is its
              playhead at the press (the author, 2026-10-02, K8's review), read
              by a hook on the next tick (`notePausedPlayheads`) and carried on
              the `run.assert` record, so a replay - which has no playhead -
              arms the same second from the log. What this handler writes
              beside it is the second for a session with no playhead to read
              (no audio side): counted from the tick `run.started` was applied
              on at the cue's own speed, from where the run's arm began. A mic
              run is remembered with nothing to carry on from: its resume is a
              relaunch.
            - The persistent pass a step before the press opened is taken back,
              as the double Esc's is (§23.10): the next step is what puts the
              section back, and its pass carries the paused beds on.

            Handler state, so a replay pauses the same runs; the pass is hook
            state, which a replay never reads. Nothing is submitted. */
        void pausePersistent (std::int64_t tick);

        /*  WHETHER AN ESC WAS APPLIED EARLIER IN THIS DRAIN (K8): a pass a hook
            decided before the press can drain behind it, and `run.assert` asks
            this, as it asks `killedInDrain`, and does nothing. */
        bool escapedInDrain (std::int64_t tick) const noexcept { return escapedAtTick >= 0 && escapedAtTick == tick; }

        /*  Whether Esc left a persistent cue paused at a second to carry on
            from, and where: the playhead when one was read, the handler's count
            otherwise. Tests. */
        std::optional<ResumePoint> pausedAt (const std::string& cueId) const;

        /** Whether a persistent cue is suspended for this session. Tests and the console. */
        bool isSuspended (const std::string& cueId) const
        {
            return suspended.find (cueId) != suspended.end();
        }

        /*  Whether this cue is a group whose members the OPERATOR advances -
            a sequence, set to manual, which is what both attributes default to.

            Asked by `cue.fire` and, from PR 3.7, by a trigger: firing one by
            name would leave it waiting for a GO that is never coming. */
        bool isManualGroup (const juce::ValueTree& cue) const;

        /** Whether the run table has this identifier. What `run.fire` asks
            before it acts, so that an unknown one is REJECTED rather than
            quietly doing nothing. */
        bool knowsRun (const std::string& runId) const { return runs.find (runId) != nullptr; }

        /*  How wide a media cue is after the inserts it switches in
            (cue/InsertChain.h): what its routing reads (2026-09-26). */
        int chainChannelsOf (const juce::ValueTree& cue) const;

        /*  AN INSERT'S KEY, FOUND (namespace draft §141, BHW): the word the
            document holds - empty, `self`, an aux's id or an input's id - as
            the graph reads it tonight. An input becomes the logical inputs it
            spans now; an aux its place among the show's auxes; anything the
            show has not got, no key - silence, said by the problem mark
            (BHV). */
        audio::KeySource keySourceOf (const std::string& word) const;

        /*  Where a cue's destinations land on the rig, resolved through the
            buses the show declares.

            Public because it is worth testing on its own: it is the one piece
            of arithmetic between "the designer said main and foldback" and "the
            matrix multiplies these numbers", and getting it wrong sends a cue
            somewhere nobody asked for.

            `problem` is empty when it resolved. It is filled in rather than
            thrown because a cue that cannot be routed fails its RUN - the
            request was legal and the show cannot honour it - and never the
            load.

            `moved` is a run's values a fade moved (namespace draft §26): a
            send it holds is heard at that level, and a bus the cue has no
            send into is a send of the run alone. Null at an arm.
            `laneOffsets` is what the run's send lanes ask for, by bus
            (namespace draft §28): added to each send's level after the
            lock's ride and the fade's moved value (PY). Null for none. */
        std::vector<Coefficient> resolveRouting (const juce::ValueTree& cue,
                                                 int trackChannels,
                                                 std::string& problem,
                                                 int chainChannels = 0,
                                                 const std::map<std::string, double>* moved = nullptr,
                                                 const std::map<std::string, double>* laneOffsets = nullptr) const;

        /*  HOW FAR AHEAD A SEND'S LANE IS READ (namespace draft §28, PZ): one
            coefficient glide, `audio::CueMatrix::slewSeconds` - repeated here
            because the cue layer names no audio type, and checked equal to it
            by `GoTests`. */
        static constexpr double sendLaneLeadSeconds = 0.05;

        /** Every fade in flight. Diagnostics and tests; the Runner drives them. */
        const std::vector<FadeJob>& fades() const noexcept { return running; }

        /*  THE OSC CUES WHOSE CURVES ARE PLAYING (namespace draft 45), for a
            test and a readout. A finished one stays until the next GO tidies. */
        const std::vector<CurveJob>& curves() const noexcept { return curving; }

        /*  Whether a run's curves are playing - which is what makes it seekable
            and what keeps the voiceless playhead from overwriting its clock. */
        bool isCurving (const std::string& runId) const;

        /*  Whether a MIDI cue's fade is playing (namespace draft 100): the run is
            the fade's to end, as a curve's is. */
        bool isMidiFading (const std::string& runId) const;

        /*  A SEEK OF A CURVE RUN: its clock reads `seconds` from this tick,
            within its duration, and the next tick writes what the curves say
            there. Handler-safe: it moves state a replay rebuilds the same way. */
        void seekCurves (const std::string& runId, double seconds, std::int64_t tick);

        /*  A JUMP OF A TIMECODE RUN (namespace draft §59, TC.7): `run.seek` on
            one, or a follower's seat moving one it already runs. Its code goes
            on from the frame `seconds` falls in, counted from its start at the
            rate it fired at: the job's offset moved there, its placement
            undone, and the next tick places it again a launch horizon ahead -
            under the same program, which replaces itself on the line and on
            the lane, so the run takes nothing over from itself, LTC carries on
            from the new frame and MTC sends a full frame (AHL). A jump past its
            length ends the run, as its length running out would. Handler-safe:
            the offset and the readout are what a replay reaches too, and the
            rest is the hook's. False for a run that is not a timecode run
            playing, or one Doh! took back. */
        bool seekTimecode (const std::string& runId, double seconds);

        /*  ESC, THE GRACEFUL WAY, AS A FADE (author, 2026-09-28: "a 'Panic'
            fade duration that fades out all playing cues. It seems the Panic
            cuts everything with no fade time").

            What `run.stopAll` does to the sound before it asks every root to
            stop: every run that is sounding is faded to silence over the show's
            `audio/panicFade` and stopped when it gets there - the job a stop
            cue's `fade` verb runs, one per voice, with no cue behind it. A
            group is asked to stop as it always was; its members are already
            fading, so its footer runs when they have gone, which is §4.4's
            "same code path as normal completion, entered early" at the speed
            the show chose. Nought is the cut Esc used to be.

            A run already on its way out keeps its own stop when that lands
            first. `tick` is the command's own, for the reason `fire`'s is. */
        void beginPanicFade (std::int64_t tick);

        /*  ONE VOICE BROUGHT DOWN THE WAY ESC BRINGS IT DOWN: from where its
            level is to silence over `ticks`, then stopped - a mic cue's input
            shut instead, its tail left to ring. Esc's per-voice job, shared with
            Doh!'s own fade (§24). Nothing is pushed when a stop due sooner
            already holds the voice; the caller asks the stop. */
        void panicShapedFade (const std::string& runId, std::int64_t tick, int ticks, double seconds);

        /** Each mic's input whose stop is under way and has not been told so since it opened: a hook. */
        void closeGatesOfStops (std::int64_t tick);

        /*  AND A DOUBLE ESC DURING IT (§4.4, "drops all actions"): every job
            that is holding a voice for a stop still to come lets go, so the
            runs `run.killAll` marks are cut on this tick by `enforceStops`
            rather than faded to the end. Without it the second Esc would be
            waited out - and, for a stop cue's fade, the target was put back to
            `playing` by the killed fade and never stopped at all. */
        void dropStopFades();

        /*  AND THE SWEEP THAT GOES WITH IT (2026-10-01, namespace draft §23.6):
            the audio side asked, once a press, to silence every voice and
            empty every effect Go.dot's graph holds - but nothing on the voices
            this press leaves armed for the next GO, which it is told. A Player
            call and nothing else - no record, no change to a run - so a replay,
            which has no Player, is the same with it or without. */
        void resetEffects();

        /*  AND WHAT IS STILL WAITING TO LEAVE (2026-10-02, H4, namespace draft
            §23.10): the double Esc's half that reaches the wire, called by its
            handler after the run table's half has marked the roots, so it
            knows which runs the press killed and which it spared.

            - The network sender's queue is emptied - a value a rate cap holds
              back included - but for the pre-sends of what the press leaves
              ready (the standby's prepared scene), which go on their turn.
            - The MIDI sink drops every cue message not yet gone and ends each
              note a cue started (`MidiSink::dropQueued`).
            - A start cue's fire still to be submitted is dropped.
            - Every osc run the press killed in the very drain that launched it
              is marked `sendDropped` (§24, HQ, L31): its message was queued
              there and is gone, so it never left.

            - The persistent pass a GO before the press opened is taken back:
              the next GO restores the section (PRD §3.29).

            The mark is decided from handler state alone - the run's kind, its
            launch tick against `tick`, the kill marks - so a replay, which has
            no sender and no sink, marks the same runs. Nothing is submitted
            and the press's record is not changed. */
        void dropOutputs (std::int64_t tick);

        /*  A DOUBLE ESC FLIPS THE FADERS BACK (2026-10-02, K4, namespace draft
            §23.15, the author: "double Esc would throw away the fader
            association"; §34). What `lane.free` does, from the press's
            handler: every strip rides what it rode before, the cue and its REC
            choices are forgotten, and a pass under way is dropped with its
            rides (DM) - nothing is written, and no `lane.stop` follows, there
            being no pass left to end. Handler state only, so a replay frees it
            in the same record. Every other end of a pass leaves the faders
            flipped (2026-10-06, UM). */
        void freeLane() noexcept;

        /*  WHETHER A DOUBLE ESC WAS APPLIED EARLIER IN THIS DRAIN (the review
            of H4, 2026-10-02, namespace draft §23.10). The engine's own fires
            that a hook decided before the press - a start cue's target, the
            persistent pass - can drain behind it in the same tick, and would
            start something fresh after the press that drops every action; their
            handlers ask this and do nothing. Handler state: the press's handler
            writes it, so a replay asks the same. */
        bool killedInDrain (std::int64_t tick) const noexcept { return killedAtTick >= 0 && killedAtTick == tick; }

        /*  THE LEAST TIME BETWEEN TWO GOs (PRD §3.7's GO debounce, a show
            setting since 2026-09-28): whether a GO at `tick` falls inside the
            show's `list/goDebounce` of the last GO that fired something. The
            handler asks, and says `too-soon` when it does; `beginGo` notes the
            GO that fired (since 2026-10-01; `noteGo` did until then). Handler
            state, so a replay - which runs the handler - refuses the same GOs
            the night did. */
        bool goTooSoon (std::int64_t tick) const;

        //======================================================================
        /*  DOH! - TAKING BACK THE LAST GO (PRD §3.32, namespace draft §24;
            D1, 2026-10-01).

            THE GO RECORD. Every GO that fires something - past the empty
            standby and the GO debounce - is counted, and the count is its
            SERIAL: what it makes and what it adopts carry it (`Run::goSerial`),
            so the Doh finds that GO's runs in one scan. `beginGo` opens the
            record before the fire and `endGo` closes it after, both in the `go`
            handler and both from handler state alone, so a replay - which runs
            the handler and no hook - keeps the same record.

            `goDoh` is the command's handler: the refusal word, or empty when
            applied. It decides from handler state and logged records only - the
            replay rule of §24 - and submits nothing; it moves the pointer back,
            the list's `finished`, the GO debounce and the history, brings what
            the GO started down (heard, over the panic fade; not heard, at once),
            gives back what the horizon made after it, brings back to life an
            older act the GO ended, and remembers what the GO had sent to a
            device left to its operator, which the corrected GO then sends
            nothing of. */
        void beginGo (std::int64_t tick, const std::string& listId, const std::string& standby,
                      bool finishedBefore);

        /*  `carriedOn` is the run a resume launched or brought back (D2): the
            list's resume is spent on it rather than revoked. */
        void endGo (std::int64_t tick, const std::vector<std::string>& made,
                    const std::string& carriedOn = {});
        std::uint64_t goInHand() const noexcept { return currentGo; }

        /*  THE CUE THE LAST GO FIRED, for Shift+F's flag (namespace draft
            §63, ALO): the standby that GO found - a member, when the pointer
            stood inside a group - or empty before any GO. Unlike Doh!'s record
            it is kept through a Doh!, a jump and a trigger: the cue a GO fired
            too early is the very one somebody wants to look at afterwards.
            Handler state, set by `beginGo`, so a replay flags the same cue. */
        const std::string& cueLastGone() const noexcept { return lastGoneCue; }

        /*  `supplied` and `drawn` (D3): the identifiers its put-back makes - a
            cue the GO stopped, made again where it would be now; a scene, a
            bank fired again - drawn in that order, and carried on the applied
            record so a replay makes the same. */
        std::string goDoh (Engine& engine, doc::ShowDocument& editable, std::int64_t tick,
                           const std::vector<std::string>& supplied, std::vector<std::string>& drawn);

        /*  THE ONE WRITE A FIRE MAKES ON THE DOCUMENT ITSELF (namespace draft
            §27): an enable or disable cue's switch, and the standby a cue
            switched off is stood on moving off it. The runner otherwise holds
            the document read-only, and a fire is deep inside a handler with no
            writable one to hand; deferring the switch to the next tick, as a
            start cue's fire is, would let a cue fired in the same tick run on
            the old answer. Given once, by `registerGoCommands`. A fire is a
            logged record, so a replay switches the same cues. */
        void setOverrideDocument (doc::ShowDocument& editable) noexcept { overrideDocument = &editable; }

        /*  A JUMP CUE'S MOVE, as `standby.jump`'s handler makes it (§27, PM):
            standby onto `target` on its list, and with `andGo` that cue fired as
            GO fires it under `cause`, the GO that fired the jump cue. Answers a
            refusal, or empty; `made` is every identifier the fire drew, in
            order, which a replay hands back as `supplied`. */
        std::string jumpStandby (Engine& engine, doc::ShowDocument& editable, std::int64_t tick,
                                 const std::string& listId, const std::string& target,
                                 bool andGo, std::uint64_t cause,
                                 const std::vector<std::string>& supplied, std::vector<std::string>& made);

        /*  A SCENE THE GO STOPPED, PUT BACK ONCE IT HAS ENDED (2026-10-03, D3,
            namespace draft §24.13): `go.dohRelaunch`'s handler. The hook submits
            it the tick it sees the scene's run finished; the handler relaunches
            the scene at the second it would have reached now and draws the
            identifiers the record carries - and does nothing when no pending
            put-back names the run any more (a GO on its list came first). */
        void dohRelaunch (Engine& engine, std::int64_t tick, const std::string& groupRun,
                          const std::vector<std::string>& supplied, std::vector<std::string>& drawn);

        //======================================================================
        /*  CARRYING ON WHAT A DOH PAUSED (2026-10-02, D2, PRD §3.32, namespace
            draft §24): what a GO started that had been HEARD - a media or mic
            cue, a scene - is paused by the Doh, and the next GO on that cue
            carries it on from where it was at the press, arriving over a 0.1 s
            de-click (the author, 2026-09-30). What the list's mark holds of it
            is its ROOT: the run paused, where its file had got to - the
            playhead the press's own tick read, reported by a hook on the next
            tick (`go.dohPlayhead`), the handler's count until then and with no
            audio side - its level, and for a scene the plan it is seated
            from. All handler state, so a replay carries the same on.

            `markFor` is the mark on a list whose root the standby names, or
            nothing; `resumeStandby` is the `go` handler's road when there is
            one: in place inside the Doh fade, warm through the arm the standby
            made at the point, cold or as a re-seated scene otherwise. */
        struct SeatResume
        {
            /*  How what a seat carries on arrives: each sounding media cue at
                the level it had at the press over the de-click, carrying on
                into the rest of a fade of its own scene still moving then
                (HG), inside the slice it was in at the point its playhead had
                reached (K8's `sliceFrom`); each sounding mic and group seated
                at the level it had. */
            std::map<std::string, double> levels;
            std::map<std::string, FadeSegment> carryOn;
            std::map<std::string, double> sliceFrom;

            //  And whose fade had taken each (`Run::levelTakenIn`).
            std::map<std::string, std::vector<std::string>> takenIn;

            /*  A carried plain fade on a sounding mic, pushed as a job of its
                own once the mic is seated: the mic's arrival is its gate, not a
                job, so there is nothing for it to ride. */
            std::map<std::string, FadeSegment> micFades;

            /*  How many ticks each sounding cue takes to arrive, nought for the
                de-click (2026-10-03, D3): a cue the GO had STOPPED, put back by
                a Doh, fades back in over the panic fade (the author, 2026-09-30,
                (d)) - a sound and a mic's gate alike. */
            int arrivalTicks = 0;

            /*  Whether the plan's own fades go on under it (audit 2027-01-02, C10):
                in a scene the GO stopped, put back at its second, those that ride
                no sound's arrival - on a picture, a scene, a DCA. */
            bool fadesGoOn = false;
        };

        /*  THE REST OF EACH FADE OF A SCENE'S OWN SOUNDS the second lands inside,
            taken off the plan and into how each sound arrives (`carryOn`,
            `micFades`): a fade fired beside an arrival takes it over (HG). */
        void fadesRideArrivals (std::vector<PlannedRun>& plan, SeatResume& arrival) const;

        //  The mics' of them, each a job of its own once its mic is seated.
        void beginMicFades (const SeatResume& arrival, const std::map<std::string, std::string>& runFor);

        /*  WHAT IS SWITCHED ON AND OFF IN A SCENE THAT RUNS, as it is (audit
            2027-01-02, C13): the members of its round on, its others off, and the
            live marks of the rest. What a scrub and a put-back read, where a jump
            reads the enable and disable cues of the list. */
        std::map<std::string, bool> switchesIn (const Run& scene) const;

        /*  THE MEMBERS OF A SCENE WHOSE LEVEL A FADE FROM OUTSIDE IT HAS TAKEN (audit
            2027-01-02, C19; `Run::levelTakenIn`), by cue, with the scenes that fade is in: a
            scrub leaves each where that fade has it, or is taking it, written into the trims
            it seats them at - but one the hand has carried over a fade of the scene's own on
            it, which takes it then as it does played through. */
        using TakenIn = std::map<std::string, std::vector<std::string>>;
        struct TakenLevel
        {
            double decibels = 0.0;
            std::vector<std::string> in;
        };

        TakenIn keepTakenLevels (const std::map<std::string, TakenLevel>& levels, std::vector<PlannedRun>& wanted,
                                 double from, double to, std::vector<PlannedTrim>& trims) const;

        //  Of the trims a plan has, those of a scene's own writers on what is in it.
        std::vector<PlannedTrim> trimsWithin (const std::vector<PlannedTrim>& trims, const juce::ValueTree& scene) const;

        //  A level, by where the last fade to take it leaves it; and the scenes a run is in, and a cue, by cue.
        double levelToBe (const Run& run) const;
        std::vector<std::string> scenesAbove (const Run& run) const;
        std::vector<std::string> scenesAbove (const juce::ValueTree& cue) const;
        bool takenFromOutside (const Run& run, const std::string& sceneCue) const;

        /*  The members of a scene so taken, as they are: what a GO that stops it notes for
            a Doh! to put it back by. */
        std::map<std::string, TakenLevel> takenLevelsIn (const Run& scene) const;

        //  Whether a stop that is not of this scene's own is taking a member of it down.
        bool goesByAnother (const Run& member, const std::string& sceneRun) const;

        struct DohRoot
        {
            /*  A TIMECODE ROOT (TC.7, AHS): a code Go.dot was sending as its own
                output, paused at a frame boundary by the Doh - no fade (AHK) -
                and re-seated by the corrected GO from that frame, `offset`
                seconds past its start. Never carried on in place: its run ends
                with its code, on the tick after the press. */
            /*  Or nothing of the cue itself can be carried on, and its GO was a load's
                (audit 2027-01-02, C15): the corrected GO is that load's again. */
            enum class Kind { media, mic, tree, timecode, loaded };

            Kind kind = Kind::media;
            std::string cue, run;

            /*  The older live manual group it sat in - the act a member was
                fired into - or empty at the top of the list. */
            std::string underRun;

            /*  A media root: where in its file it carries on from, or the slice
                it was in and how far into it (K8's `sliceFrom`). A timecode
                root: how far past its start its code had got, in seconds of
                whole frames. */
            double offset = 0.0;
            int range = -1;
            double sliceFrom = 0.0;

            double levelDb = 0.0;
            std::optional<std::vector<std::string>> levelTakenIn;
            std::int64_t landsAt = 0;

            /*  A scene: one row per cue of it, how each sounding cue arrives,
                and the run of each media cue sounding, whose playhead the hook
                reports. */
            std::vector<PlannedRun> plan;
            SeatResume arrival;
            std::map<std::string, std::string> heardRuns;

            /*  WHAT A LOAD'S GO HAD BROUGHT UP BESIDE IT (audit 2027-01-02, C15),
                one scene with nothing above it, or none. */
            std::vector<DohRoot> beside;

            /*  And of that, what cannot be carried on from where it was - a playlist going
                round, an act or a scene with one in it: seated as the load had it, whose
                rows these are, every one of them, for a Doh! after this one too. */
            std::vector<std::string> asLoaded;
            std::vector<PlannedRun> loadedRuns;
            std::vector<PlannedTrim> loadedTrims;
        };

        /*  What plays already - started again by somebody since, or never the GO's - is not
            made beside itself: at the top of the list it goes on alone, and a cue of a scene
            goes on in it, its run the scene's again. */
        void takeUpWhatPlays (std::vector<PlannedRun>& plan, std::map<std::string, std::string>& runFor) const;

        /*  And what had gone on through the load in a scene the Doh! paused, which it left
            going and is no part of what it paused: in the scene's rows again. */
        void putInWhatWentOn (std::vector<PlannedRun>& plan, const std::vector<PlannedRun>& loaded,
                              std::map<std::string, std::string>& runFor) const;

        //  Runs a load had ready, ended in the handler that gives them back.
        void giveBackLoaded (const std::vector<std::string>& held, std::int64_t tick);

        void bringAlong (DohRoot& root, const std::string& runId, std::uint64_t serial, std::int64_t tick,
                         const std::vector<std::string>& leftCues, int fadeTicks) const;

        //  Where a paused run had got to, into the scene that holds it.
        void playheadInto (DohRoot& root, const std::string& runId, double from, int range);

        struct DohMark
        {
            /*  The cue whose GO a Doh took back, when the mark carries a root:
                the cue the next GO carries on; and when. `stepTick` is the
                erased `g`'s tick, as a seek may have moved it. */
            std::string cue;
            std::int64_t goTick = -1, dohTick = -1, stepTick = -1;

            //  Whether the GO it undid had let go of a load (audit 2027-01-02, C9).
            bool wasLoaded = false;
            std::optional<DohRoot> root;

            /*  WHAT A DOH LEFT WITH DEVICES' OPERATORS, ON ONE LIST (D1): per
                marked cue - the cue whose GO the Doh took back - the cues of
                that GO whose sends were left. Each entry lives by its marked
                cue (§24, HP): a GO that reaches the cue consumes it, a GO past
                it, a jump or a deliberate fire forgets it, a GO before it keeps
                it. */
            std::map<std::string, std::vector<std::string>> left;
        };

        const DohMark* markFor (const std::string& listId, const std::string& standby) const;

        /** The list's mark, or nothing. Tests. */
        const DohMark* markOf (const std::string& listId) const
        {
            const auto found = marks.find (listId);
            return found == marks.end() ? nullptr : &found->second;
        }

        struct Resumed
        {
            std::vector<std::string> made;
            bool resumed = false;
            std::string carriedOn;

            /*  THE STEP IS WRITTEN ALREADY (namespace draft §117): a release
                dates the loaded cue's step itself - the cue's own step moved
                when the hold was read from the history, a new one otherwise. */
            bool stepped = false;

            bool wasLoaded = false;     ///< the GO the Doh undid had let go of a load (`DohMark`)
            std::optional<std::int64_t> backTo;     ///< when it says it was fired, if not as long ago as it was paused
        };

        Resumed resumeStandby (Engine& engine, std::int64_t tick, const juce::ValueTree& list,
                               const DohMark& mark, const std::vector<std::string>& supplied);

        //  The cue the mark is for, without what a load had brought up beside it.
        Resumed resumeRootOf (Engine& engine, std::int64_t tick, const juce::ValueTree& list,
                              const DohMark& mark, const std::vector<std::string>& supplied);

        /*  WHERE A RUN THE DOH PAUSED HAD GOT TO, read off its playhead by the
            hook on the tick after the press: `go.dohPlayhead`'s handler, which
            writes it into the root - and starts the cue from its top instead
            when the length the log knows says it was all but over there. */
        void notePlayheadOf (std::int64_t tick, const std::string& runId,
                             double from, int range);

        /*  A SEEK OF THE RESUME ARM (GN, namespace draft §24.12): the hand put the cue somewhere and
            it plays there, so the resume is spent - not revoked - and what was
            left with devices' operators stays. Asked before the seek launches
            it. */
        void seekingRun (std::int64_t tick, const std::string& runId);

        /*  WHETHER A RECORD DECIDED BEFORE A DOH, ON THE STATE IT UNDID, IS ONE
            TO IGNORE (GZ): a run the Doh handed back in this very tick. */
        bool handedBackIn (const std::string& runId, std::int64_t tick) const;

        /*  THE LENGTHS THE LOG'S HEADER RECORDED (§24, GM), which a Doh's
            decisions read so that a session and its replay agree to the bit:
            `serve` hands them in after writing the header; with none - a test,
            or a replay, which hands its own in as the media durations - the
            media durations are read. */
        void setLoggedDurations (std::map<std::string, double> lengths)
        {
            loggedDurations = std::move (lengths);
            haveLoggedDurations = true;
        }

        /*  WHAT ELSE THE RECORD HEARS. A fire by name or a trigger on its list
            - a pad's included, and a hand on a pad of the bank the GO armed -
            makes the Doh refuse (the author, 2026-09-30, evening): the GO is
            being played on. An engine fire whose cause is the record's own GO
            is that GO's (a start cue). Esc since the GO leaves the runs to Esc. */
        void noteFireOnList (const std::string& cueId, const std::string& from, std::uint64_t cause);
        void noteEscape() noexcept;

        /*  THE SHOW HELD (PRD §3.34, Pause / Play; the author, 2026-10-25:
            "a pause button to hold all actions until toggled back to play").
            The flag is handler state, in the list state, so a replay holds the
            same ticks; what stands the sound and the count still is the block
            source's hold (clock/ShowHold.h), asked through `holdRequest` -
            serve's, and nobody's in a replay or a rig, where the flag alone
            decides what is refused. `atOnce` skips the de-click: nothing
            sounds to be de-clicked. */
        using HoldRequest = std::function<void (ShowHold::Want want, bool atOnce)>;

        void setHoldRequest (HoldRequest request) { holdRequest = std::move (request); }
        bool showPaused() const noexcept { return lists.paused(); }

        /*  `run.pauseAll`'s and `run.playAll`'s: false when there was nothing
            to do - already held, or not held - which is applied and nothing,
            so a second press from a tablet a pass behind changes nothing. */
        bool pauseShow();
        bool playShow();

        /*  ESC OR DOUBLE ESC WHILE THE SHOW IS HELD (PRD §3.34; the author,
            2026-10-25: both work, the pause ends, and not a sample of what was
            paused is heard again). Called by both stops' handlers BEFORE the
            run table's half: the flag goes, every voice that sounded when the
            show was held is killed, and the block source is asked to run the
            graph MUTED - so the stops land and the footers run with nothing
            heard - until those voices are quiet, when this runner's hook opens
            it. The panic fade is not begun: nothing is heard to fade. */
        void stopWhileHeld (std::int64_t tick);

        /*  Whether a command is refused while the show is held when a hand,
            a device or a client asks it (PRD §3.34): everything that starts a
            cue or moves a run on, the author's "everything that starts a cue"
            (2026-10-25), and a change of the audio settings, which would
            rebuild a graph standing still. */
        static bool refusedWhilePaused (const std::string& command);

        /*  A START CUE'S TARGET FIRED UNDER THE GO THAT FIRED THE START CUE:
            `cue.fire`'s cause, set around the fire so what the target makes
            carries that GO, and tested first - a cause a Doh took back fires
            nothing. */
        bool causeTakenBack (std::uint64_t cause) const { return takenBackSerials.count (cause) > 0; }
        void setFireCause (std::uint64_t cause) noexcept { currentGo = cause; }

        /*  A FIRE OF A CUE A DOH LEFT WITH A DEVICE'S OPERATOR (§24, HP): by
            name or by a trigger it is a deliberate send, and the cue is no
            longer held back; by a GO's start cue it is that GO reaching it.

            AND IT SPENDS A RESUME OF THE CUE (D2): fired by name, by a trigger
            or by a start cue, it starts from its top, the arm at the point
            revoked first. */
        void markFire (std::int64_t tick, const std::string& cueId,
                       const std::string& from, std::uint64_t cause);

        /*  A JUMP ON THE LIST RETIMES THE HISTORY THE GO LIVED IN: the record
            is forgotten, and so is everything a Doh left on that list - its
            resume revoked. */
        void forgetGoOnJump (std::int64_t tick, const std::string& listId);

        /*  Which GO a run belongs to: the GO whose effect made it (a footer an
            older act ran because of it) before the GO that made or adopted it. */
        std::uint64_t goOfRun (const std::string& runId) const;

        /*  The mounted namespaces and the socket that serves them, which is
            what a network cue needs and nothing else does.

            BOTH NULL IS A COMPLETE CONFIGURATION, exactly as a null Player is:
            `wfg replay` has no socket and must still create the run, advance
            standby and write the same log - only the datagram is missing. They
            are two pointers and not one because a table with no sender is also
            real (a tree dump reads mounts and sends nothing), while a sender
            with no table has nothing to address. */
        void setMounts (tree::MountTable* table, tree::MountSender* sender,
                        tree::MountProbe* probe = nullptr) noexcept
        {
            mounts = table;
            sender_ = sender;
            asker = probe;
        }

        /*  THE MACHINE'S HOLD (namespace draft §58, RD.1; AGG). The sends
            themselves are held where they leave - the device sender, the MIDI
            sender, the serial table - and answered as sent there, so a cue's
            run ends as it would have; what the Runner does with it is not ask:
            `askTarget` puts no question to a device while it holds, and a cue
            that would have waited for a device's answer asks `deviceAnswer`
            where that answer will come from. Null - every rig, a replay - is
            never held. */
        void setHold (const pair::Hold* holdToUse) noexcept { machineHold = holdToUse; }

        /** Every network cue in flight. Diagnostics and tests. */
        const std::vector<OscJob>& sends() const noexcept { return sending; }

        /*  WHETHER A CUE WAITS FOR THIS NODE TO BE READ BACK (namespace draft
            §57, AFL; DP.10): serve asks it of every report a device makes, and
            turns the one somebody waits on into the read-back as well as the
            observation. Tick thread. */
        bool awaitsReadback (const std::string& mountId, const std::string& address) const;

        /*  THE NAMES THIS RUNNER GIVES WHAT IT MAKES (namespace draft §58,
            RD.2, AGE): derived from their cause, so two machines applying the
            same records name every run alike. Its salt is drawn once, when the
            Runner is made; RD.8 seats a backup's with the main's. Tick thread. */
        RunNames& runNames() noexcept { return namer; }
        const RunNames& runNames() const noexcept { return namer; }

        //======================================================================
        /*  WHERE THIS MACHINE IS, AND BEING SEATED WHERE ANOTHER IS (namespace
            draft §58, RD.8; pair/Position.h). Defined in cue/RunnerSeat.cpp.

            `positionNow` is the leader's, made at the end of its tick for a
            follower that starts following or asks again: the rows `state.xml`
            keeps, what each list keeps beside them, every live run with what
            it carries and the jobs carrying them on, tonight's trims, the
            names - true at `tick`, after the stream's record `counter`.

            `seatAt` is `pair.seat`'s handler on the follower - a handler, so a
            replay of the session seats the same: the rows written through the
            document's own door, Doh!'s books forgotten as a jump forgets them,
            every run of its own the position does not hold ended the way a
            jump ends what it abandons - no footer, no post-wait, no fade, no
            value put back, its voice stopped - and taken out of the table,
            and the leader's built under the leader's names, through `seatPlan`
            for scenes and sounds, at their playheads. `tick` is the drain's;
            the position's own ticks are this machine's already (rebased by
            the follower before it submits). */
        pair::Position positionNow (std::int64_t tick, std::uint64_t counter) const;
        void seatAt (Engine& engine, doc::ShowDocument& editable, std::int64_t tick, const pair::Position& at);

        /*  WHAT THE LAST SEAT COULD NOT MAKE AS THE LEADER HAS IT, a sentence
            each - a cue missing from this show, a sound whose file is not on
            this machine, a run of a kind the seat ends rather than carries on.
            Read by serve after the seat, for `pair/differs`. Handler state. */
        const std::vector<std::string>& seatNotes() const noexcept { return seatSaid; }

        /*  WHAT AN OPERATOR WOULD LOOK AT, every five ticks on a leader and on
            a follower to compare (pair/Summary.h): each list's standby and each
            live run's state and playhead.

            `onRecordClock` - a follower's own, to lay against its leader's -
            takes the record lag back off each sound placed on the leader's
            samples (RD.9, `recordLagSeconds`), so a playhead reads as it would
            had the sound started on this machine's own tick grid, where the
            leader's records are applied. */
        pair::Summary summaryNow (std::int64_t tick, std::uint64_t counter, bool onRecordClock = false) const;

        /** A cue as the operator reads it: its number and name, or its name, or its identifier. */
        std::string labelOf (const std::string& cueId) const { return cueLabel (cueId); }

        /*  HOW FAR AHEAD A SEATED SOUND IS LAUNCHED, beyond the launch latency,
            in ticks: a fifth of a second for its cold arm to answer - a disk, a
            graph - so that it starts on the sample its offset was worked out
            for and not whenever it is ready (`Run::launchNotBefore`). One that
            takes longer is moved into its file by its lateness
            (`Run::seatSample`), up to `seatTriesMost` times, each leaving it as
            long as its disk last took; a slice, or one played backwards,
            starts late, and the summary says by how much. */
        static constexpr int seatLeadTicks = 10;
        static constexpr int seatTriesMost = 4;

        /*  The ticks after a seat before the leader's summaries are compared:
            its sounds' launch, and a tick each side. */
        int seatSettleTicks() const noexcept { return latencyTicks() + seatLeadTicks + 3; }

        /*  HANDS OUT THE NAME OF A RUN ABOUT TO BE MADE under `parentRun` (empty
            for none) for `cueId`: the next one a record supplied, in the order
            they were drawn, or one derived from that cause. Every site that
            makes several runs in one handler - a GO's descent, a jump, a seek,
            the horizon, a Doh's put-back - builds one over its own record.

            THE CAUSE IS THE PARENT, at every site, and `root:<cue>` for a run
            with none (RD.2, AGE): the run a new one is made under is the one
            thing both machines share for certain - named alike by the same
            rule one level up - and how many runs of a cue it has made is a fact
            of the run table. A GO's serial was the other candidate and was not
            taken: a GO makes runs at several depths at once, and a member a
            group spawns minutes later belongs to that GO too, so counting by
            serial would tie a name to when the hook happened to ask. */
        using NameDraw = std::function<std::string (const std::string& parentRun, const std::string& cueId)>;

        //  A scene a Doh! paused, seated again (§24.12), and its run under `root.cue`.
        std::string seatPaused (Engine& engine, std::int64_t tick, const DohRoot& root,
                                std::map<std::string, std::string>& runFor, const NameDraw& nextId);

    private:
        std::string armInternal (Engine& engine, std::int64_t tick,
                                 const std::string& cueId,
                                 const std::string& runId, bool fireAtOnce);

        /*  A CUE'S ATTRIBUTE, WITH ITS DEFAULT APPLIED.

            Not `cue[Identifier (name)]`, which is what every one of these reads
            used to be and is wrong in a way that only shows on a cue somebody
            has not filled in. The canonical writer OMITS an attribute holding
            its default and the reader leaves it absent, so an untouched cue has
            no such property at all - and asking the ValueTree answers with the
            type's zero. For most rows in the table that IS the default and it
            looks like it works. For `fade/@level` (-120) and `osc/@timeout` (5)
            it is not, and both are quiet: a fade nobody filled in would have
            gone UP to unity, and a verified cue would have given up before it
            asked.

            `ShowDocument::getAttribute` resolves the row and supplies the
            default, which is what having one door is for. */
        std::string textOf (const juce::ValueTree& cue, const char* name) const;

        /*  A FADE CUE'S SHAPES (namespace draft §158): `curve`, `curveIntensity`
            and `curveShape` for what rises, and `fallCurve`, `fallIntensity`
            and `fallShape` for what falls - "same" for none of its own - and
            the `law` a level moves straight in. */
        FadeShapes shapesOf (const juce::ValueTree& fade) const;
        double numberOf (const juce::ValueTree& cue, const char* name) const;

        /*  What a process cue or a script cue runs (§51, §66): a patch's text
            or a script's source; and in what - empty for a patch, a script's
            `language` row for a script. */
        std::string processTextOf (const juce::ValueTree& cue) const;
        std::string processLanguageOf (const juce::ValueTree& cue) const;

        /*  A group's `mode` and `advance` through the same door, for the
            questions GroupMode.h names (namespace draft §60, TG.2) - asked by
            what they mean, never by comparing the words here. Two empty words
            for a node that is not there, which every question answers no to
            but `isManual`, and `isManualGroup` asks validity first. */
        GroupMode groupMode (const juce::ValueTree& cue) const;

        /*  A media cue's ranges, in playlist order, empty when it has none.

            READ AT THE ARM, and copied into the request. §3.24 says an edit
            takes effect at the next iteration, which is a re-read at the
            boundary rather than a live reference - and a live reference into
            the document would be the tick thread handing the message thread a
            tree it may edit meanwhile.

            EACH OUT POINT AS IT PLAYS (namespace draft §99, AXQ-AXR): the end of
            what the cue plays for a range that runs to it, and no further than
            that for any other - so the stop placed at the range's end is never
            after the end of the loop the arm made, which would play the loop's
            first moments again. */
        std::vector<RangeSpec> rangesOf (const juce::ValueTree& cue) const;

        /*  A PAD ON THE LIVE TAKE (namespace draft §105, AZR): the sampling
            channel a media cue plays instead of its file, empty for none; and
            its slice, the first range as written - which `rangesOf` does not
            hand the launcher for such a cue, the slice being its voice's. */
        static std::string takeChannelOf (const juce::ValueTree& cue);
        RangeSpec takeSliceOf (const juce::ValueTree& cue) const;

        /*  HOW LONG WHAT THE CUE PLAYS IS, for its ranges' ends: the log's
            lengths, which a replay reads too, else the lengths learned since -
            a bounce frozen in this session is in no header; nought when nobody
            knows. */
        double rangeLengthOf (const juce::ValueTree& cue) const;

        /** The cue's twenty-three EQ rows, read through the schema so a saved
            flat EQ - which the writer omits - reads as flat. */
        audio::EqSettings eqOf (const juce::ValueTree& cue,
                                const std::map<std::string, double>* moved = nullptr) const;

        /*  The cue's dynamics stage of Go.dot's own (namespace draft §141),
            through the schema for eqOf's reason, a lock's ride and a fade's
            numbers first as the EQ's; and its key, resolved as an insert's. */
        audio::DynSettings dynOf (const juce::ValueTree& cue,
                                  const std::map<std::string, double>* moved = nullptr) const;
        audio::KeySource dynKeyOf (const juce::ValueTree& cue) const;

        /*  The cue's inserts against the show's set, in chain order: one
            FxSetting per entry, disabled and empty where the cue has no Fx
            for it (PR 9a.8). Through the schema for eqOf's reason. */
        std::vector<FxSetting> fxOf (const juce::ValueTree& cue,
                                     const std::map<std::string, double>* moved = nullptr) const;

        /*  Counts the pass a ranged run is on and places the boundary out of
            it, once, when it comes into the placement horizon.

            Tick thread, below the null-player gate, because everything it does
            is arithmetic on the sample counter. A replay reaches the same
            answers by re-injecting the `run.range` records this submits - and
            reaches no answer at all about which PASS, which is right: a pass is
            a readout and §3.15 says readouts do not replay. */
        void advanceRanges (Engine& engine);

        /*  Where the playhead is IN THE FILE, for every run that is sounding,
            so a client can draw one over a waveform (§3.30).

            A PASS OF ITS OWN, and not a line inside `advanceRanges`: that loop
            continues on `range < 0`, which is every kind but media and every
            media cue with NO ranges - the ordinary media cue, and the only run
            the coloured bar is ever drawn over. Paid there, the debt would have
            been paid for every case except the one that needed it.

            Tick thread, below the null-player gate, because it is arithmetic on
            the sample counter and there is no counter without a Player. A
            replay leaves `position` at nought exactly as it leaves
            `rangeIteration`, which is §3.15: a readout is not an event. */
        void updatePositions (std::int64_t tick);

        /*  THE PICTURES (Phase 8a, namespace draft 35.4): every video run's
            layer brought up a launch horizon ahead, the points of its fade-in
            placed with it, its fade-out placed when Esc asks for one, and its
            layer taken off when the run ends. Above the audio gate: a show
            with no player still shows pictures, on the tick's own clock. */
        void advanceVideo (Engine& engine, std::int64_t tick);

        /*  A video run taken to black over `ticks` and then ended: Esc's, and
            Doh!'s for a picture seen (VK). */
        void fadeOutVideo (const std::string& runId, std::int64_t tick, int ticks);

        /*  WHAT THE NEXT GO STARTS, READ AHEAD OF IT (VX; namespace draft §48):
            its stills and movies handed to the picture side, and every cue got
            ready - its sounds too - written as `ListState::ahead`. Made again
            only when the show changed (a standby, the focus, an edit) or the
            lengths a backwards movie starts from did; and while a file is
            missing, looked for again once a second, so one put back is found. */
        void prepareStandbyVideo();
        std::vector<video::Preload> preloadsSent;
        std::uint64_t revisionPrepared = 0;
        const std::map<std::string, double>* durationsPrepared = nullptr;
        const audio::EditRenders* rendersPrepared = nullptr;
        bool aheadMissing = false;

        /*  A FILE READ AHEAD THAT THE DISK HAS NOT ANSWERED FOR (A7): not sent,
            not said missing, and the list made again when the locator has an
            answer it did not have - or a second on, as for one missing. */
        bool aheadUnknown = false;
        std::uint64_t locatorPrepared = 0;

        /*  WHICH GROUPS ARE LIVE, as a number (namespace draft §49, ABF): an
            armed bank's pictures are read ahead, and the list is made again
            when a bank arms, closes or loses a strip - keyed on the banks and
            not on their members' runs, which end and are armed again a tick
            apart. */
        std::uint64_t banksPrepared = 0;
        std::uint64_t banksKey();
        std::int64_t aheadLookedTick = -1;

        /*  Where a video point lands: Go.dot's sample now, plus a launch
            horizon - the audio clock when there is one, the tick's otherwise
            - and -1 when there is no clock to place it on at all. */
        std::int64_t videoSampleAhead() const noexcept;
        int videoLeadTicks() const noexcept;
        std::int64_t videoSamplesFor (double seconds) const noexcept;

        /*  The inputs' peaks, taken once a tick into `inputMeters`. */
        void takeInputMeters();
        std::vector<double> inputMeters;

        /*  SOUND TRIGGERS (namespace draft §168, ST.2 and ST.3).

            THE SLOTS: what each of the host's detectors was last told - the
            trigger it hears for, the cue that trigger sits on, what it listens
            to (packed), its two levels in dB and the serial it was told them
            under, nought while free. Told again only when one of those moves,
            under a new serial, so a crossing heard under the old ones is let go
            by its serial. Machine state, never the document's (PRD §4.10). */
        struct SoundSlot
        {
            std::string trigger;
            std::string cue;
            std::uint32_t source = 0;
            double startLevel = 0.0;
            double resetLevel = 0.0;
            std::uint32_t serial = 0;
            std::uint32_t since = 0;    ///< the first serial this trigger had here (audit 2026-12-26, B99)
        };

        /*  THE HOOK (ST.3), once a tick with a player: the slots brought up to
            the show (`applySoundTriggers`, only when the show moved or the
            player did), each slot's meter taken, and every crossing heard
            turned into `trigger.heard` or `trigger.release` - origin
            `sound:<trigger>` (BRL) - while the trigger's bank is armed and the
            show is not paused (BRG). A press it sent is remembered, so a fall
            lets go only of what it pressed, and a bank that stops listening
            with one outstanding is let go of then. */
        void hearSounds (Engine& engine);
        void applySoundTriggers();

        //  Play after Pause, or a stop that ends one: every detector held high (BRK).
        void holdSoundsHigh();

        /*  WHETHER A CUE A SOUND TRIGGER SITS ON IS LISTENED FOR NOW (BRG): a
            member or a pool of a sampler group whose run is armed - a cart's
            bank all show - and not closing or stopping. */
        bool soundBankArmed (const std::string& cueId) const;

        std::array<SoundSlot, static_cast<std::size_t> (soundTriggerSlots)> soundSlots {};
        std::uint64_t soundRevision = ~std::uint64_t { 0 };
        const Player* soundPlayer = nullptr;
        std::uint32_t soundSerialNext = 0;
        std::vector<audio::SoundHeard> soundsHeard;
        std::set<std::string> soundPressed;
        std::vector<std::pair<std::string, double>> soundMeters;

        /*  RAISED BY PLAY AFTER PAUSE (BRK): the next take's rises were heard
            before the hold - the detectors were told to hold high as Play was
            applied - and are let go; its falls are kept, so a hold clip pressed
            before the pause is still let go of. */
        bool soundsHoldOwed = false;

        /*  THE CROSSING'S SAMPLE, for the length of one `pressBySound`: what
            the press it makes writes into its run's `heardSample`, -1 for every
            other press. */
        std::int64_t pressHeardSample = -1;

        /*  Recomputes every live run's effective level from its own and its
            ancestors', and hands the media ones to the audio side.

            ONE PLACE, AFTER THE FADES, and that is the point of it existing at
            all rather than each fade writing the voice itself. A fade knows what
            IT changed; only something that walks the tree knows what that means
            for a member three levels down whose own fade is not running. Written
            as a pass, a group trim reaches every descendant on the tick it
            moves, including the ones nothing else is touching. */
        void applyLevels();

        /*  A CUE'S LEVEL EDITED WHILE IT SOUNDS (namespace draft §74, ARG):
            heard on the next tick, as an edit of its speed (DW), its lanes
            (DB), its EQ and its sends are. On a revision change each sounding
            media or mic run moves `ownLevel` by what the edit moved the cue's
            `level`; a level fade aimed at the run holds it, and the edit lands
            as the fade lets go. A binding riding a cue's level is heard this
            way, and so is the tablet's level and the master dial's. */
        void applyLevelEdits();
        void applyRouting();

        /*  EVERY OUTPUT'S GAIN (namespace draft §38): its own trim plus the
            trim of its DCA and of every DCA that one sits inside, handed to the
            audio side each tick. A DCA counts at each place (WQ): a cue marked
            with it is trimmed by it in `applyLevels`, and the output it plays
            through again here. Pushed every tick rather than on a change, so
            an audio side brought up again - a rate change, a device back -
            has its outputs' gains on its first tick without being told. */
        void applyOutputLevels();

        /*  The DCAs from `first` up its nesting, outermost last, bounded by how
            many DCAs the show has: one walk for a cue's mark and an output's. */
        std::vector<std::string> dcaNestingFrom (std::string first) const;

        /*  WHAT EACH SOUNDING MEDIA CUE'S LEVEL LANE ASKS FOR THIS TICK
            (namespace draft §20.4), into `Run::laneDb` for `applyLevels` to add.
            Just before it, below nothing: with no Player there is no sample
            clock, no second of any file, and every lane's term stays nought.
            The points are re-read when the show's revision moves - `applyEq`'s
            gate - and read at the second the voice will be at one slew ahead. */
        void applyLanes();

        /*  WHAT EACH JOINED RUN'S FADE-IN AND FADE-OUT LET THROUGH ONE TICK
            AHEAD (namespace draft §69, AOD), into `Run::joinDb` for
            `applyLevels` to add - to the run and to its children. After the
            fades and before the lanes; frozen on a run on its way out. */
        void applyJoins();

        /*  A RANGE'S CROSSFADED WRAP (§69, AOJ, GJ.10): the crossfade a range
            entered now gets, in samples - nought for a gapless one, or one
            Go.dot cannot count the passes of - and the faded jump back to its
            in-point placed before each wrap but the last. */
        std::int64_t rangeFadeFor (const Run& run, const RangeSpec& slice, std::int64_t rate) const;
        void placeWrap (Run& run, std::int64_t heardTo, std::int64_t now, std::int64_t lead, int wanted,
                        bool moved, bool atSpeed);

        /*  A GROUP'S JOIN, read from its rows (namespace draft §69): Let play for
            anything that is not a sequence, whatever the row says - a timeline,
            a sampler and a time group have no boundaries of this kind. */
        join::Setting joinSettingOf (const juce::ValueTree& group) const;

        /*  A MANUAL SEQUENCE'S GAPLESS AND CROSSFADE (§69, GJ.4), after the
            launches: a member that sounds or shows, placed on its sample, takes
            the place of every earlier member of its act still sounding - cut at
            that sample, or faded out from it over the length - and they are
            stopped once silent. A fade-out whose GO a Doh took back rises again
            the way it fell (AOH). */
        void joinManual (Engine& engine);

        //  Whether a member of this kind takes the place of the ones before it, and gives its place.
        static bool joinsByKind (const std::string& kind) noexcept;

        /*  AN AUTOMATIC SEQUENCE'S GAPLESS AND CROSSFADE (§69, GJ.5), asked by
            `advanceGroups` before its own boundary: true while a placed join
            holds this group's next boundary - its next member armed ahead and
            its launch placed on the outgoing member's end, less the crossfade,
            plus the two waits between them. False leaves the boundary to the
            scheduler's own path, which is Let play: no join, the first member,
            the round's end, an end Go.dot cannot read ahead (AOE). */
        bool joinTick (Engine& engine, GroupJob& job, const juce::ValueTree& group);

        /*  The sample a sounding member's file runs out on, read off its speed
            clock, when Go.dot can know it ahead: a sound with no ranges, playing
            forwards, of a known length. Nothing otherwise (AOE). */
        std::optional<std::int64_t> knownEndOf (const Run& run) const;

        /*  Whether two runs are members of one sequence run whose join is
            Gapless or Crossfade, the earlier still unfinished: a claim the one
            holds is granted to the other beside it (§69). */
        bool sharesAJoin (const Run& holder, const Run& run) const;

        /*  WHAT A JOIN LEAVES OF A PICTURE'S OPACITY at `sample` (§69, AOA): its
            fade-in, in a picture's straight line; and its fade-out only where
            the picture taking its place lies under it - one coming up on top
            dissolves over it, held whole underneath until it goes, which is a
            dissolve rather than two pictures each half there. */
        double videoJoinFactorAt (const Run& run, std::int64_t sample) const;

        //  Let play's next member armed a load lead before the outgoing one's end (§69, AOF).
        void letPlayAhead (Engine& engine, GroupJob& job, std::int64_t now);

        /*  THE MEMBER ARMED AHEAD, once its cue is no longer the round's next one
            - deleted, or pruned (audit 2026-12-27, cue-8) - and its run given
            back: false while the spawn asked for it has still to land. */
        bool leftTheRound (const GroupJob& job) const;
        bool giveBackAhead (Engine& engine, GroupJob& job);

        /*  EVERY SOUNDING MEDIA CUE'S SPEED (namespace draft §22.4): the cue's
            `rate` re-read when the show's revision moves - unless a speed fade
            holds the run - and any change placed on the voice a launch horizon
            ahead, held until then and ramped over a tick, on the run's own
            clock and the Player's alike, so the two never disagree. Between the
            launch and the range boundaries, which read that clock. `rateNow` is
            the readout. WHAT IS PLACED IS `ownRate` TIMES THE RUN'S CHASE FACTOR
            (namespace draft §60, TG.9): one for every run no time group steers,
            so the speed placed is the speed decided, bit for bit, and a chaser's
            catch-up rides on a speed fade rather than replacing it. */
        void applyRates();

        /*  A SLICE'S IN OR OUT EDITED WHILE IT SOUNDS (namespace draft §33,
            the author's ruling of 2026-10-06): heard at once. On a revision
            change each sounding ranged run's slices are compared with what its
            slots play; a move of the one sounding is placed on its slot a
            launch horizon ahead - the file carries on where it is if it is
            inside the new loop, or jumps to the new in-point, faded, if the new
            out is behind it - and the run's clock moves with it. A slice not
            sounding takes its new points when it is entered. An armed cue not
            yet launched is armed again once its edits stop. Tick thread, after
            the speed and before the boundaries. */
        void applySlices (Engine& engine, std::int64_t tick);
        void moveSoundingSlice (Run& run, const RangeSpec& wanted, std::int64_t now);

        /*  Whether an armed run's slots hold other slices than its cue has
            now - points, bounce, how many - or, with none, another offset:
            what an arm made before an edit no longer plays. */
        bool armIsBehind (const Run& run, const juce::ValueTree& cue) const;

        /*  AND ITS BOUNCE TURNED ON OR OFF WHILE IT SOUNDS (namespace draft
            §41, BCX): heard with no step - on, a horizon ahead; off, a horizon
            ahead while the file goes the run's way, else where it next turns
            that way. Placed once the slot has reached every move before it.
            True when it was placed. */
        bool flipBounce (Run& run, std::int64_t now, std::int64_t lead);

        /*  BACKWARDS AND BOUNCING (namespace draft §41). Where the run's reader
            is - forwards always, at the speed's size - and where its file is, at
            a sample; a turn of its direction placed on its slot at a sample; a
            slice's start placed when it is entered backwards or bouncing; and
            the end of a cue with no ranges that has played backwards, which
            Go.dot places itself. */
        double readerSecondAt (const Run& run, double sample) const;
        double fileSecondAt (const Run& run, double sample) const;
        void turnRun (Run& run, double sample, int direction);
        void anchorSlice (Run& run, int slot, double sample, double readerAt, const Run::SlicePoints& slice);
        void endTurnedRuns();

        /*  THE PASS (§20.9), just after `applyLanes` and before the sum: the
            ride's value while nobody holds it, the hand's level as the voice's
            lane term from the first touch (latch, DH), a sample of it per tick
            where the voice is, and - when the pass ends - the lane it leaves,
            written in one engine `node.set` (DK). */
        void recordLane (Engine& engine);

        /*  A sounding cue's EQ, kept up with the document (Phase 9a): the
            routing pass's shape, gated on the same revision, pushing only
            the runs whose twenty-three rows differ from what the voice holds. */
        void applyEq();
        void applyFx();

        /*  THE PLUGINS THE SHOW PLAYS THROUGH, told to the audio side when
            they change, nearest the standby first (namespace draft §133,
            stage 4): the tick thread, with applyFx. */
        void prepareInserts();
        std::vector<InsertKind> insertsSent;
        std::uint64_t insertsRevision = ~std::uint64_t { 0 };

    public:
        /*  WHICH PLUGINS ARE STILL COMING UP (namespace draft §133, stage 5,
            BGI). A fact about this machine, and so not read where a GO is
            judged: `watchPlugins` says it in a record of the log whenever it
            changes (`plugin.loading`, the entries by id), the record's handler
            keeps it here, and the GO's rule reads only this - so a replay,
            which has no plugin and no table, refuses what the session
            refused, from the log alone. */
        void setPluginsLoading (const std::string& stillLoading);

        /*  Whether that cue - or what it starts first, as the standby arms it -
            has an insert switched in whose plugin is still loading. */
        bool waitsForPlugins (const juce::ValueTree& cue) const;

    private:
        void watchPlugins (Engine& engine);
        std::set<std::string> pluginsLoading;
        std::string loadingSaid;
        std::uint64_t loadingRevision = ~std::uint64_t { 0 };
        std::uint64_t loadingShowRevision = ~std::uint64_t { 0 };

        /*  What arming the standby means when the pointer is on a GROUP.

            §3.6's chain has to be gapless, and the disk is 0.4 s for a local
            file (§11.8): a group whose first member is armed only when GO
            arrives pays that after the operator's hand has come down. So the
            pointer arms what the group WOULD LAUNCH FIRST - the first member of
            a sequence, or every member of a timeline that starts at offset
            zero - and recursively, because that member may itself be a group.

            A vector rather than one identifier, because a timeline group starts
            several things at once and arming one of them would be a scene that
            is gapless in one channel. */
        std::vector<std::string> armablesFor (const juce::ValueTree& cue) const;

        /*  WHAT A GO ON THIS CUE STARTS FIRST, as the cues themselves: the cue
            when it is not a group; for a group, the first enabled member of a
            sequence or every member of a timeline with no pre-wait, recursively;
            nothing for a sampler group, whose members a hand starts. Walked once
            here so the two that ask cannot disagree about a scene: `armablesFor`
            keeps its sounds, the read-ahead its pictures and movies (namespace
            draft §48, AAL). */
        std::vector<juce::ValueTree> launchedFirst (const juce::ValueTree& cue) const;

        /*  Every group a pointer at this cue stands in, outermost first, with
            the cue itself last when it is a group, or nothing when it is in
            none: the chain `prepareStandby` builds or descends through, by
            identifier. What a horizon prepares, and therefore what a moving
            pointer leaves behind - its first is the outermost group of the
            block the pointer is in. (It answered with that first alone, as
            `horizonRootFor`, until a block under a running act could be left
            behind too: 2026-10-01, namespace draft §23.9.) */
        std::vector<std::string> horizonGroupsFor (const juce::ValueTree& list,
                                                   const std::string& cueId) const;

        /*  WHETHER THE POINTER HAS LEFT THIS PREPARATION BEHIND, `horizon` being
            `horizonGroupsFor` of the cue it is on. A run made ready in case and
            not the pointer's own: at the top of a list, when it is not the
            block the pointer is in; under another run (2026-10-01, namespace
            draft §23.9), when it is a block nobody adopted whose scene is not
            one the pointer stands in, and its parent is neither being stopped
            nor a preparation left behind too - or an arm under a manual group
            playing its members, which takes only what a GO asks for (ID). What
            `armStandby` gives back. */
        bool leftBehind (const Run& run, const std::string& standby,
                         const std::vector<std::string>& horizon) const;

        /*  The groups between a cue and its list, outermost first, with the cue
            itself last when it is a group. What a GO would create, and
            therefore what a horizon prepares.

            Shared by `fireStandby` and `prepareStandby` so the two cannot come
            to disagree about the shape of a descent - which they would, since
            adoption is the act of one recognising the other's work. */
        std::vector<juce::ValueTree> descentTo (const juce::ValueTree& list,
                                                const std::string& cueId) const;

        /*  Whether this cue has anything that can be done before GO, and what.

            PER PARAMETER AND NEVER PER CUE (§3.12): a media cue's arm and
            claims always; an osc cue only where its node is `anticipatable` AND
            its mount can be asked, because a value on a mount that cannot
            answer has nothing to put back; a midi cue never, because MIDI has
            no read-back at all. A fade, a stop and a memo have nothing to
            prepare - a fade cannot take over a level before it is time to. */
        bool isPreparable (const juce::ValueTree& cue) const;

        /*  The cues of a group's header that have a preparation, in header
            order. Empty for a group with no header, or one whose header is
            entirely un-anticipatable - which is a `partial` block and not a
            failure. */
        std::vector<std::string> preparableIn (const juce::ValueTree& group) const;

        /*  EVERY CUE THE BLOCK WOULD PREPARE IF IT COULD - the derived lines
            first, then the written header's, deduplicated. `preparableIn` is
            this filtered by `isPreparable`, and `settledWord` compares the two
            sizes to decide `partial`, so both have to be drawn from one list or
            the comparison is between different questions. It was: the word was
            compared with the WRITTEN header alone, and a scene whose header is
            entirely derived - which is what §13.7's whole shape encourages -
            read `partial` for ever with nothing wrong with it. */
        std::vector<std::string> blockCuesIn (const juce::ValueTree& group) const;

        /*  The cues under this node whose `preset` names the group, in document
            order - §13.7's derived header lines. A walk of the group's own
            subtree rather than of the show, because a `preset` names an
            ANCESTOR and anything that could name this group is under it. */
        void collectPresetsOf (const juce::ValueTree& node, const std::string& groupId,
                               std::vector<std::string>& out) const;

        /*  Starts a prepared group's `preparing` phase, or answers false when
            there is nothing to prepare and the job should go straight to the
            hold.

            `drawId` HANDS OUT THE IDENTIFIERS, supplied by a replay or drawn
            fresh, because this is reached from a command HANDLER and a handler
            never submits (§12.1). It creates the children itself and the
            `run.prepare` record carries every one of them, exactly as `go`
            carries the runs a press makes. Submitting `run.spawn` from here
            instead put those records in the log twice on a replay: once from
            the log and once from the handler re-running. */
        bool beginPreparation (Engine& engine, GroupJob& job, const juce::ValueTree& group,
                               const NameDraw& drawId,
                               std::vector<std::string>& used, std::int64_t tick,
                               const std::set<std::string>& leaveOut);

        /*  The sounds of a standing block's header that had no file, made ready
            again (audit 2027-01-02, C4). Identifiers as `beginPreparation`'s. */
        void prepareWhatLackedItsFile (Engine& engine, const std::string& blockRun, const juce::ValueTree& group,
                                       const NameDraw& drawId, std::vector<std::string>& used, std::int64_t tick);

        /*  Whether everything a `preparing` phase issued has arrived: a media
            arm armed, a network cue finished. */
        bool preparationSettled (const GroupJob& job) const;

        /** Which word from `preparedness` a settled preparation ended on. */
        const char* settledWord (const GroupJob& job, const juce::ValueTree& group) const;

        /*  The write half of a network cue, which a prepared one reaches only
            after the read has come back. Fills in what a `verified` wait needs
            and queues the datagram. */
        void writeOscNow (OscJob& job);

        /*  A prepared group run becoming a live one: the run turns `playing`,
            it is told where the pointer entered, and its job leaves the hold.

            ONE FUNCTION FOR THREE DOORS, because GO reaches a prepared group
            three ways - through `fireStandby`'s descent when the pointer is
            inside it, through `armInternal` when the pointer is on it, and
            through `fireKind` when its own parent's job launches it - and three
            copies of this would be three things to keep in step in the one
            place where being out of step means a scene created twice. (And a
            fourth since 2026-10-01, namespace draft §23.9: `fireStandby`'s
            member path, when the pointer is on the row of a scene made ready
            under an act that is running, or under the block of a group the same
            GO enters - adopted as the descent adopts a block under a running
            group, left for that group's job to launch.)

            `enters` IS THE WHOLE OF THE THIRD DOOR. Only the OUTERMOST group a
            press touches starts; the rest are told where the pointer entered
            and left standing, exactly as `fireStandby` has always left the
            groups it created. An inner group that started here would spawn its
            member on the next tick while its parent was still running the
            header that is supposed to come first - the scene beginning from the
            inside out. */
        void adoptPrepared (const std::string& runId, const std::string& entersAt,
                            bool enters, std::int64_t tick);

        /*  Whether `runId` is `ofRun` itself or one of its ancestors, by
            walking `parent` upwards. What "held under a run in the spawning
            run's own ancestry" means, written down. */
        bool inAncestryOf (const std::string& runId, const std::string& ofRun) const;

        /*  A group's phase brought into line with its round and with the show:
            what was pruned or deleted before its turn is out, and the place in
            it stays on the same cue. */
        void keepPhaseCurrent (GroupJob& job, const Run& run, const juce::ValueTree& group);

        /** Whether any group job has taken charge of this run. */
        bool claimedByAJob (const std::string& runId) const;

        /*  SOMEBODY ASKED FOR THIS RUN: it stops being a promise about a GO
            that has not happened and becomes a cue that is going to sound.

            It clears `prepare`, and that is not only a readout. A phase takes
            charge of the children of its own cues and LAUNCHES them, and a run
            the horizon armed ahead is a child of exactly that shape - so
            without a mark, a manual group would start the member the pointer
            was merely sitting on, with nobody having pressed anything. The mark
            is `prepare` itself, which already means "this is ready for a GO
            that has not happened", and this is the moment that stops being
            true. */
        void askedFor (const std::string& runId);

        /*  The kind's own fire path, once every wait is out of the way: a media
            cue asks for a voice, a fade or a stop takes over a level, a network
            cue writes a node, a memo has nothing to do and says so next tick. */
        void fireKind (Engine& engine, std::int64_t tick, const juce::ValueTree& cue,
                       const std::string& kind, const std::string& runId);

        /*  A media cue reserving a voice and asking for its media. Reports
            `run.failed` when the show cannot honour it, which it may do because
            it is reached from a hook or from a handler that a replay runs with
            no audio side - see the note in armInternal. */
        void armMedia (Engine& engine, const juce::ValueTree& cue,
                       const std::string& runId);

        /*  A MIC CUE CLAIMING ITS CHANNEL AND TAKING ITS TRACK (Phase 9b,
            namespace draft §18.5): the claim first, as a media cue's are; then,
            with an audio side, what would fail it in words, the wait when the
            channel is held - armed with no track - and the arm on the
            channel's own track. */
        void armMic (Engine& engine, const juce::ValueTree& cue, const std::string& runId);

        /*  A mic run whose channel has come free asks to be armed, once:
            `run.arm`, the sampler's door. The tick's, with an audio side. */
        void armWaitingMics (Engine& engine);

        /*  THE TAKES' HOOK (Phase 9c): the presses asked for placed at the
            launch latency, what the audio thread did by itself reported as
            `take.closed`, the playheads read, and each channel's `through` as
            the cue holding it says. Below the null-player gate. */
        void serviceTakes (Engine& engine);

        /*  A MIC CUE'S GO ON ITS SAMPLING CHANNEL (decision CF): what its
            `onGo` says, once the cue both has GO and holds the channel. */
        void takeOnGo (const std::string& runId, const std::string& channelId);

        /*  THE GO HALF OF IT, for either road a GO reaches a mic run by - fired
            cold (`fireKind`), or armed ahead by the standby and launched
            (`armInternal`, 2026-09-30): now when the run holds its channel,
            and when the claim lands otherwise. Nothing on a channel that does
            not sample, or with no take table. */
        void applyTakeOnGo (const juce::ValueTree& cue, const std::string& runId);

        /** A channel let go, the take held; and a waiting cue's GO acted on. */
        void takeReleased (const std::string& slotId, const std::string& toRun);

        /*  The half of an arm below the track: the routing, the offset, the
            ranges and the request itself, for a run that already holds its
            voice. `armMedia` reaches it after choosing a track; a seek reaches
            it for the track the run has. The level is handed in because the
            two disagree about it: an arm plays the cue's authored level, a
            seek keeps the one a fade had brought the run to. */
        void requestArmOn (Engine& engine, const juce::ValueTree& cue, Run& run,
                           double levelDb, int liveFirstInput = -1, int liveWidth = 1);

        /*  A BUNDLE-RELATIVE FILE NAME AS THE PATH THE AUDIO SIDE OPENS, AND
            WHETHER THE FILE IS THERE (A7). `known` false is the locator's "the
            disk has not answered": the caller goes on with the path and leaves
            the verdict to whoever opens the file. Without a locator the disk is
            asked here and the answer is always known. */
        struct MediaFound
        {
            std::string path;
            bool known = true;
            bool there = false;
        };

        MediaFound mediaFoundAt (const std::string& named) const;

        /*  A state file's name resolved under the plugins folder - string
            work, no disk. One that would climb out of it resolves to a file
            that is not there, so the load fails in words. */
        std::string statePathOf (const std::string& named) const;

        /*  Builds the runs a plan names, outermost first, under the groups
            `runFor` already holds, and the jobs that carry them on. A jump
            hands in an empty map; a group seek hands in the scene's own run
            and the runs above it, so they stand and only what is inside is
            made again. */
        void seatPlan (Engine& engine, std::int64_t tick,
                       const std::vector<PlannedRun>& wanted,
                       std::map<std::string, std::string>& runFor,
                       const NameDraw& nextId,
                       const SeatResume* resume = nullptr,
                       const std::vector<PlannedTrim>* trims = nullptr,
                       bool hold = false);

        /*  WHAT A SEAT DOES WITH WHAT IS NOT A SOUND (second reading 2026-12-28).
            `hasASecond`: whether a cue can be put at one - not a still, a live
            input, a patch, a script, a mic watched, a bank or an act a person
            steps through, which are simply up. `standsThrough`: whether such a
            run, or a movie's, is going now, and may go on as it is through a jump
            or a seek; from handler state, so a replay keeps the same ones.
            `putUnder`: under the run its scene has now. `seatPicture`: one just
            fired, its fade-in as far behind it as the plan says, a movie at its
            second; `seatMovie`: a movie to its second, on its pass. */
        bool hasASecond (const juce::ValueTree& cue) const;

        /*  And whether a movie from an earlier step is where the plan has it, whatever
            second that is: holding its last frame, or going round for ever - with no sound
            of its own, which a load ends. From the show and the plan alone. */
        bool staysWhereItIs (const juce::ValueTree& cue, const PlannedRun& wants) const;
        bool standsThrough (const Run& run) const;
        void putUnder (const std::string& runId, const std::string& parentRun);
        void seatPicture (Engine& engine, std::int64_t tick, const std::string& runId, const PlannedRun& wants,
                          int arrivalTicks);
        void seatMovie (Engine& engine, std::int64_t tick, const std::string& runId, const PlannedRun& wants);

        /*  The pre-wait of a scene whose own clock began after it, in seconds, for
            the solver, which counts a scene from its entry; nought otherwise. */
        double waitBehindItsClock (const Run& scene) const;

        /** The holds, by list (namespace draft §117). */
        std::map<std::string, Held> holdings;
        void forgetLoads (std::int64_t tick, const std::function<bool (const std::string& listId, const Held& held)>& isLeft);
        std::vector<std::string> heldNames;     ///< in and out of a fire by name (`fireHeld`)

        /*  THE SECOND A SEAT FIRES A MESSAGE CUE AT (namespace draft §115),
            while `seatPlan` fires one the instant landed inside: an OSC cue's
            curves write their value there and run on from it, a MIDI fade is
            dated back by it - and a fade or a stop that fades takes what is left
            of its time (`restOfFade`; second reading 2026-12-28). -1 for every
            other fire - a GO, a scene's spawn - which starts at its top. */
        double seatingAt = -1.0;

        /** A fade's length, or a fading stop's: what is left of it, while a seat fires it part way. */
        double restOfFade (const juce::ValueTree& cue) const;

        /*  The slots a cue's `Feed` and `Insert` children name, claimed for its
            run (PRD §3.9b, §3.9e).

            ISSUED ABOVE THE NULL-PLAYER RETURN in `armMedia`, the way §12.1's
            hooks sit above `beforeTick`'s: a claim is derived from the document
            alone - the cue's children against the declared pool - so it needs
            no Player, and `wfg replay` and `wfg serve` without `--hosted` take
            it exactly as a hosted session does. What stays below that return is
            the half that does need one. */
        void claimSlotsFor (const juce::ValueTree& cue, const std::string& runId);

        /*  A fade or a stop cue firing. Both act on a run that already exists,
            which is what makes them different from a media cue: they create a
            run of their own to report what they did, and they change one that
            somebody else started.

            NO ENGINE, and that is the signature carrying a rule rather than an
            omission. These three run inside a command handler, and a handler
            that reported would produce a record twice on replay - once from the
            log and once from itself. Not being able to reach the engine is how
            that stays true when somebody adds the next case. */
        /*  `tick` is the command's own (2026-10-03, Doh! D3): what a stop's
            arrival is counted from, the same number live, where the hooks have
            just set `currentTick` to it, and in a replay, where they never do. */
        void fireFade (const juce::ValueTree& cue, const std::string& runId, std::int64_t tick);
        void fireStop (const juce::ValueTree& cue, const std::string& runId, std::int64_t tick);

        /** Which slice a transport cue's `range` names, as a playlist place, or -1. */
        int advanceTargetOf (const juce::ValueTree& cue, const Run& run) const;

        /*  A network cue firing: one write to a mounted node, queued for the
            end of this tick. No Engine here either, and for the same reason. */
        void fireOsc (const juce::ValueTree& cue, const std::string& runId, std::int64_t tick);
        void fireMidi (const juce::ValueTree& cue, const std::string& runId, std::int64_t tick);

        /*  A TIMECODE CUE FIRING (namespace draft §59): `playing` from its GO,
            and a job built that says what the code is - its format, the rate
            copied now (AHM), where it starts and how long it runs - for the
            tick hook to place. No Engine, for fireOsc's reason. `tick` is the
            GO's, which the sounds fired with it carry as theirs (AHN). */
        void fireTimecode (const juce::ValueTree& cue, const std::string& runId, std::int64_t tick);

        /*  What the fades already on a target meant, once they have been
            resolved and removed. Two answers, deliberately: which runs are over
            is a question about LIFETIME, and which stop is inherited is a
            question about TIME. */
        struct Takeover
        {
            bool keepStopping = false;
            std::int64_t stopsAtTick = 0;
        };

        Takeover resolveTakeover (const std::string& targetId);

        /*  `points` is a drawn curve, or empty for the two words; a stop
            passes it empty, having no curve to draw (§14.6). `stopLagTicks`
            holds a stop of its own back that many ticks past the level's
            arrival: a fade that also moves the speed stops once the speed has
            been heard too (§22.6, ED). `targetCueId` is the cue whose level
            moves; `selfRunId` is the fade or stop cue's own run, made already
            by `armInternal` - a run says which cue it instantiates, and the
            fade's is not its target's. `ticksGone` is how much of the fade is
            behind it already, for a sound that comes up under it. `onRun` is the
            one run to move, where the newest of the cue's may be another. */
        void beginFade (std::int64_t tick,
                        const std::string& targetCueId,
                        const std::string& selfRunId,
                        double toDb, double seconds, const FadeShapes&, bool stopWhenDone,
                        std::vector<doc::FadePoint> points,
                        int stopLagTicks = 0, int ticksGone = 0, const std::string& onRun = {});

        /*  A FADE ON A SPEED (namespace draft §22.6): the target's own speed,
            from wherever it stands to `toRate`, straight or S in the ratio. A
            media cue's only: aimed at a group, a mic cue or a cue not running
            it moves nothing (EC). Its takeover key is `rate:` and the run, so
            it takes over a speed fade and never a level fade. `alone` is a fade
            that moves the speed only: then it says what became of a target
            that is not there, and carries the fade's stop, which lands once the
            speed has reached the voice - a horizon and a tick after its last
            breakpoint (ED). With the level moving too, the level's job does
            both. Answers whether a job now moves the speed. */
        bool beginRateFade (std::int64_t tick,
                            const std::string& targetCueId, const std::string& selfRunId,
                            double toRate, double seconds, const FadeShapes&, bool stopWhenDone,
                            bool alone);

        /*  A FADE ON WHAT THE TARGET OWNS (namespace draft §26): one job per
            entry - a send, an EQ number, a plugin value - each from where the
            run's value is to where the fade says, in its own domain, keyed
            `move:`, the run and the entry. A media or a mic run only; anything
            else is §3.8's silent no-op, said once when `alone`. The first job
            carries the stop when asked. Answers whether any job began. */
        bool beginMoveFades (std::int64_t tick,
                             const std::string& targetCueId, const std::string& selfRunId,
                             const std::vector<FadeMove>& moves, double seconds, const FadeShapes&,
                             bool stopWhenDone, bool alone);

        /*  Where a run's entry stands now: what a fade moved it to, else what
            the lock rides, else the cue's own - a send it has not got at
            silence, a plugin value it has not set at the catalogue's default. */
        double movedValueNow (const Run& run, const std::string& entry) const;

        /*  The same for any element holding a sound - a cue's, or an aux's
            (namespace draft §93) - with what has moved it tonight. `level` is
            the element's own level. */
        double movedValueOf (const std::string& cueId, const std::map<std::string, double>& moved,
                             const std::string& entry) const;

        /*  A FADE AIMED AT AN AUX (`fade/aux`, namespace draft §93, AVU): its
            level and the entries listed move from wherever they stand tonight
            to where the fade says, one job each under the fade's one report.
            No run to find and nothing to stop: the show holds an aux. */
        void beginAuxFade (std::int64_t tick, const std::string& auxId, const std::string& selfRunId,
                           bool levelOn, double toDb, const std::vector<FadeMove>& moves,
                           double seconds, const FadeShapes& curve, std::vector<doc::FadePoint> points);

        /*  THE AUXES' OWN SOUND, ONE TICK (namespace draft §93): every aux the
            graph was built with given its level, routing, EQ and inserts - the
            show's, with what a fade has moved tonight on top - where they
            changed. An aux a double Esc shut stays so until the next GO, which
            opens it again at the show's values (AWA). */
        void applyAuxes();

        /*  WHAT THE RUNNER HOLDS OF AN AUX: the track it was built as and the
            audio side that built it, what fades have moved tonight, what was
            last sent, and whether a double Esc shut it - with the GO it was
            shut under, so the next one opens it. */
        struct AuxState
        {
            int track = -1;
            std::uint64_t epoch = 0;
            std::map<std::string, double> moved;
            double level = 0.0;
            bool levelSent = false;
            std::vector<FxSetting> fx;
            bool fxSent = false;
            std::uint64_t routingAt = 0, eqAt = 0, fxAt = 0;
            bool shut = false;
            std::uint64_t shutUnderGo = 0;
        };

        std::map<std::string, AuxState> auxes;
        std::uint64_t auxMovedRevision = 1;

        /** Every move job on a run let go - Esc's, for what it leaves where it is (PD). */
        void releaseMovesOf (const std::string& runId);

        /** A moved entry in words, for Doh!'s list: "send to Reverb", "EQ band 2 gain". */
        std::string moveWords (const std::string& entry) const;

        /*  A FADE AIMED AT A DCA (`fade/dca`, Phase 6): the DCA's trim moves
            from wherever it stands to `toDb`. No run to find and nothing to
            stop - a DCA has no sound of its own - and it takes over from a
            fade already moving the same DCA, from where that one had got to. */
        void beginDcaFade (std::int64_t tick,
                           const std::string& dcaId, const std::string& selfRunId,
                           double toDb, double seconds, const FadeShapes&,
                           std::vector<doc::FadePoint> points);

        /*  THE DCAS ABOVE A CUE, nearest first: its own mark, the DCA that one
            sits inside, and so on up - read off the document once per show
            revision into `dcaMarks` and summed per run per tick. Empty for a
            cue marked with nothing. */
        const std::vector<std::string>& dcaChainOf (const std::string& cueId);

        /*  A CUE'S DCA MARK AS THE RUNNER READS IT (namespace draft §50): the
            DCAs above it, nearest first, and what the mark carries - the
            picture's curve in % and the sound's offset in dB (ABT). Null for a
            cue marked with nothing, or with a DCA the show does not declare. */
        struct DcaMarkSpec
        {
            std::vector<std::string> chain;
            double curve = 0.0;
            double offsetDb = 0.0;
        };

        const DcaMarkSpec* dcaMarkOf (const std::string& cueId);

        /*  What a mark adds to the level of every run it reaches: its DCAs'
            trims, and its offset - which never lifts silence (ABV). */
        double dcaTermsOf (const std::string& cueId);

        /*  A DCA BACK TO NOUGHT WHEN ITS CUES ARE DONE (the author, 2026-10-25:
            "When some cues are assigned to a DCA, once they have all completed,
            the DCA should return to 0dB so it's reset for the next use. The DCA
            reset should not happen if there's a finger on the fader (touch) or
            at the time of the next Go"; namespace draft §116).

            Once a tick, before the levels: the DCAs some live run reaches - its
            cue's mark and its groups', nesting included. A DCA that had one
            and has none now goes back to nought, in that tick - not at the next
            GO, so a hand that sets it between the end and the next GO is kept.
            Not when a finger is on its fader then: that hand is setting it for
            next time, and nothing comes back to it later. Not while a fade is
            moving it: when the fade is done. Not after a Doh! since it was
            first reached: Doh! puts back what the GO changed, and the hand's
            setting from before that GO with it. Not after a double Esc since:
            nothing Go.dot started writes anything after that press (PRD §4.4),
            and the DCA is left where the hand left it - a plain Esc, the same
            path as an ending entered early, frees it as an ending does. And
            never a DCA an output or a canvas rides (§38.7, §38.8): there it is
            the room's level, not a cue's. A set, not a hand's write, so the
            next fade on it begins from nought. */
        void resetDcasLetGo (std::int64_t tick);

    public:
        /** A double Esc pressed at `tick`: no DCA its runs reached goes back to nought (`resetDcasLetGo`). */
        void noteImmediateStop (std::int64_t tick) noexcept { lastImmediateStopTick = tick; }

    private:
        std::int64_t lastImmediateStopTick = -1;

        //  The DCAs a live run reaches, each with the tick it was first reached since it was last free.
        std::map<std::string, std::int64_t> dcasInUse;

        //  The DCAs an output or a canvas rides, read once per show revision.
        std::set<std::string> dcasOfRooms;
        std::uint64_t dcasOfRoomsRevision = 0;
        bool dcasOfRoomsRead = false;

        void advanceFades (Engine& engine, std::int64_t tick);

        /*  THE OSC CUES' CURVES, ONE TICK (namespace draft 45, O.4): each
            message whose values a curve moves is written where they changed,
            and a cue at the end of its duration is handed to `advanceSends` to
            be done by its wait. A hook, before `advanceSends`. */
        void advanceCurves (Engine& engine, std::int64_t tick);

        /*  THE MIDI FADES, ONE TICK (namespace draft 100, AXY): each fading
            cue's value where its fade has reached, sent when it is not the value
            last sent; a fade at its end handed to `advanceSends` to be done by
            its wait; Esc ends one where it is. A hook, before `advanceSends`. */
        void advanceMidiFades (Engine& engine, std::int64_t tick);

        /*  THE PROCESS CUES, ONE TICK (namespace draft §51): a run stopping is
            ended, and every running one's patch is handed what arrived - what
            devices reported since the last tick, the rows it hears - and what it
            sent is done: written to a device as a cue's write is, or submitted
            with the origin `process:<run>`. A hook, after the curves. */
        void advanceProcesses (Engine& engine, std::int64_t tick);
        void applyProcessSends (Engine& engine, const std::string& runId, const std::string& cueId,
                                const std::vector<process::Sent>& sent);

        /*  THE TIMECODE CUES, ONE TICK (namespace draft §59): a job not yet
            placed on the tick is placed, taking its output over from the run
            that held it (AHC, AHL) - LTC with no audio side to draw it,
            `not-sent` (AHR), and MTC with no MIDI sender, as a replay has it;
            with an audio side, LTC and MTC alike are placed on a sample by
            `launchTimecode`. With a MIDI sender and NO audio side (TC.6), an
            MTC run is placed here, on the tick's own count of samples - the
            clock the MIDI sender's lane is fed without audio - a launch lead
            ahead, so MTC works on a machine with no interface. Every placed
            one says where its code has got to, one whose length has run is
            ended, and one whose clock has gone from under it - an audio
            restart, another player handed in - is ended as its sound would
            be (AHU). A run stopping or killed is let go - its code stopped at
            its next frame boundary or cut (AHK), and the run ended by
            `advanceWaits`' sweep of the stopping runs no job claims, as a
            process cue's is. A hook, after the processes. */
        struct TimecodeJob;
        void advanceTimecode (Engine& engine, std::int64_t tick);

        /*  WHERE A TIMECODE RUN STARTS, decided once: on `zeroSample` - the
            first sample of its first frame, on the line the audio side draws -
            or on this tick when it is below nought, and over the run of the
            same format that held the output, which ends. The one function the
            takeover is decided in. Hook-side, as it submits. */
        void placeTimecode (Engine& engine, TimecodeJob& job, std::int64_t tick, std::int64_t zeroSample);

        /*  TIMECODE PLACED ON THE SAME SAMPLE AS THE SOUNDS (TC.4, TC.6, AHN),
            from `launchIfDue` after its media loop and with its `now` and lead:
            on the target that loop gives a launch, or on the sample a sound of
            its group fired with it was launched on in this very call, once that
            sound's disk has answered. LTC goes to the audio side, MTC to the
            MIDI sender's lane - one loop, one target, a branch each. Refused
            here, once: LTC when the show's output cannot carry it
            (`bad-route`), MTC when the show names no declared port for it or
            the port has nothing behind it (`no-port`), either when its start
            never read (`bad-message`). */
        void launchTimecode (Engine& engine, std::int64_t tick, std::int64_t now, std::int64_t blockSize,
                             std::int64_t lead, std::int64_t placed);

        /*  A MAPPED FOLLOWER'S SOUND WHOSE SAMPLE HAS GONE (RD.9): moved into
            its file by as much as it is late and launched on a later sample of
            the leader's, a seat's lead on, as a seated sound is - so it plays
            where the leader's does. True when it was; false for a sound that
            cannot be moved (not a plain forward file), which is then launched
            as soon as it can be.

            THE LATER SAMPLE IS AHEAD OF THE COUNT, NOT ONLY OF THE TICK
            (namespace draft §197, BXO): a machine behind in its ticks finds the
            sample of a tick a seat's lead on gone already. */
        bool launchIntoFile (Engine& engine, std::int64_t tick, Run& run, std::int64_t wanted, int ticksAhead);

        /*  Why an LTC run cannot be drawn (AHR), or empty: the show's output
            for it missing, not an output, or wider than one channel; or its
            start unreadable. Read when the run starts (AHM). */
        std::string ltcRefusal (const TimecodeJob& job) const;

        /*  THE PORT MTC LEAVES ON (AHA): the show's `sync/mtcOut` when it
            names a declared `<Port>`, else empty - which refuses the run
            `no-port` (AHR). Read when the run starts (AHM). */
        std::string mtcPortOf() const;

        /*  REFUSED ONCE (AHR), either format: `run.failed` with the word
            the other runs use, and the job finished. Reads an MTC job's port
            into it on the way. Answers whether it was refused. */
        bool refuseTimecode (Engine& engine, TimecodeJob& job);

        /*  AN MTC RUN PUT ON THE MIDI SENDER'S LANE (TC.6): its program
            started on `zeroSample` of the clock it is placed on - the audio's
            samples, or with no audio side the tick's count (`onTickClock`) -
            at `sampleRate`, the takeover decided, `run.started` said, and a
            length's stop posted with it. A port with nothing behind it fails
            the run `no-port`, unless the port's `tx` is off - then nothing was
            ever to leave, and the run is `not-sent` and counted on the tick,
            as a MIDI cue on a port switched off asks nothing of the port. */
        void startMtc (Engine& engine, TimecodeJob& job, Run& run, std::int64_t tick,
                       std::int64_t zeroSample, int sampleRate, bool onTickClock);

        /*  Where the clock a placed code counts by stands now: the audio's
            samples, or the tick's count for MTC placed with no audio side.
            And whether that clock has gone from under it - another player
            handed in, or the audio side's generator made ready again, which
            restarts its count (AHU). */
        std::int64_t timecodeClockNow (const TimecodeJob& job) const;
        bool timecodeClockGone (const TimecodeJob& job) const;

        /*  TX ON THE MTC PORT (AHR), followed each tick while an MTC run
            holds the lane, and when one is placed: the lane muted while the
            port the holder sends on has `tx` off - the run warned `not-sent`
            once, and running its course - and unmuted when it is back on, the
            lane picking the code up with a full frame (TC.5). A port's `tx`
            read once per show revision (`mtcTxOff`). */
        void followMtcTx();
        bool mtcTxOff (const std::string& port);

        /*  A JOB'S CODE LET GO OF ITS OUTPUT: stopped at its next frame
            boundary, or cut where it stands (AHK) - once, never for a job a
            later run took the output over from. LTC's is owed until the audio
            side takes it; MTC's goes to the MIDI sender's lane, which always
            takes it. */
        void releaseTimecode (TimecodeJob& job, bool cut);
        void postTimecodeStop (const TimecodeJob& job, std::int64_t atSample, bool cut);

        /*  What the audio side would not take yet - a stop or a cut posted
            into a full queue - posted again, every tick, until it is taken or
            the line it was for has gone with an audio restart. */
        void retryTimecodeStops();

        /*  THE PASS, ONE TICK (O.9): each armed curve takes the device's newest
            report or the hand's ride, latched from the first, sampled on the
            cue's clock; at the end the curves are spliced, judged and written
            in one `node.setMany`. A hook, before `advanceCurves`. */
        void recordCurves (Engine& engine, std::int64_t tick);

        /*  An OSC cue's messages and the curves on them, read off the document:
            its own message first, then each further one, in order. */
        std::vector<CurveTarget> curveTargetsOf (const juce::ValueTree& cue) const;

        /*  The duration a cue's curves play: its row, or the longest curve's
            last point where that is nought. */
        double curveDurationOf (const juce::ValueTree& cue, const std::vector<CurveTarget>& targets) const;

        /*  One message's values written by a curve: into the tree through the
            device's door, onto the wire where its device is spoken to. False,
            and `why` set, when the door refused. */
        bool writeCurve (CurveJob& job, CurveTarget& target, const osc::Values& values,
                         std::int64_t tick, std::string& why);

        /*  What names a cue's message to the sender (namespace draft §195):
            nothing on a described setting, whose address is one value; the run
            and the message's place in its cue on a command or on a device
            nobody described, where one address may be told several things. */
        std::string messageLineOf (const std::string& address, const std::string& runId, std::size_t place) const;

        void advanceSends (Engine& engine);
        void advanceWaits (Engine& engine, std::int64_t tick);
        void armStandby (Engine& engine);
        void advanceGroups (Engine& engine);

        /*  `Run::seekable`, a readout, written every tick from `seekableNow`
            for every run not over (K9). A hook's: nothing is logged. */
        void mirrorSeekable();

        /*  `Run::roundFrom` and `Run::roundLength` (namespace draft §30.6, S8):
            for a scene a seek would move, where the round it is in began and
            how long it is, solved by `solveRound` once a round - again only
            when the round, the scene's start or the show changes. Nought
            everywhere else. A hook's, after `mirrorSeekable`: nothing is
            logged. */
        void mirrorRound();

        /*  A PREPARATION GIVEN BACK, as records: every value the block under
            `runId` pre-sent is written back with an ordinary `node.set`, and
            then `run.revoke` ends the block and everything in it. The pointer
            moving away does it (`armStandby`), and so does a group stopped
            while it was only being made ready (`advanceGroups`, 2026-09-30).

            HOOKS ONLY. It submits, and a handler that submitted would put the
            records in a replay twice - once from the log and once from itself.
            The handlers that revoke - `audio.clockMoved` and the settings
            operations `audio.apply`, `audio.setup` and `plugin.load` - call
            `revokePrepared` and put nothing back themselves; since K5
            (2026-10-02) they hand what they revoked to `putBackWhenWritable`,
            whose hook puts it back (`advancePutBacks`).

            AND THE BLOCK'S NETWORK JOBS ARE SETTLED HERE, so that a pre-send
            whose answer is read later in this same tick writes nothing. */
        void submitRevocation (Engine& engine, const std::string& runId);

        /*  ITS FIRST HALF ON ITS OWN: the values put back and the network jobs
            settled, and no `run.revoke` yet - for a scene Doh! gives back
            while something it set going still moves under it (namespace draft
            §24). Each restore is submitted once, so asking again is safe. */
        void submitRestores (Engine& engine, const std::string& runId);

        /*  ONE PASS OVER THE PUT-BACKS OWED (2026-10-02, K5's review, namespace
            draft §23.16): each pre-sent value put back while the desk still
            holds what the pre-send wrote, kept owed until a later pass sees it
            landed, and let go once it has, or once somebody else wrote the
            address. True when it submitted a `node.set`. Hook-side. */
        bool advancePutBacks (Engine& engine);

        /*  WHETHER A JOB OF THE RUNNER'S STILL DRIVES A RUN: a fade's, a
            network cue's, a group's own, or the end a memo is owed. What no job
            drives, nothing will end unless it is asked to stop. Hook state, read
            by a hook to shape what it submits. */
        bool drivenByAJob (const Run& run) const;

        /*  ONE MEMBER OF A STOPPING GROUP, ended the way the group is ending:
            `run.stop` when it was stopped, `run.kill` when it was killed, once
            a member rather than once a tick, and `run.done` for a post-wait a
            kill finds (namespace draft §23.2) - its voice killed beside it, the
            chain's tail with it (§23.6). Hook-side, as it submits. */
        void endMember (Engine& engine, const Run& member, bool graceful);

        /*  WHAT SOMEBODY ASKED FOR INSIDE A BLOCK THAT NEVER STARTED, ended the
            way the block is (`endMember`), and answering whether any of it is
            still unfinished - which holds the block's revocation back
            (namespace draft §23.3). */
        bool endAskedForIn (Engine& engine, const std::string& blockRun, bool graceful);

        /*  WHETHER A RUN IS UNDER A KILL: any run above it that skips its
            footer. A killed group reaches its members through its own job, a
            tick after the press, and a member is being killed in that tick all
            the same (namespace draft §23.2). */
        bool underAKill (const Run& run) const;

        /*  WHETHER A FADE-AND-STOP IS STILL FADING A GROUP DOWN (2026-10-02,
            K3, namespace draft §23.14): a job that ends in a stop holds it - a
            stop cue's `fade`, a fade cue that stops when done - its stop not
            yet due, and no abort on the group or above it. While it holds,
            the group's job plays the scene on under the fading level instead
            of stopping its members. Hook state, read by a hook. */
        bool fadingToItsStop (const Run& group) const;

        /*  WHETHER A RUN, OR ANY UNFINISHED RUN ABOVE IT, IS `stopping`
            (2026-10-02, K3's review, namespace draft §23.14, KU): a scene on
            its way out, or one inside such a scene. The standby's two walks
            neither descend into one nor adopt a block made under one - a fresh
            run is built instead, as for a scene Esc is fading down. */
        bool goingOut (const Run& run) const;

        /*  WHETHER A KILL HAS REACHED A RUN AND STILL STANDS: its own
            (`skipFooter`, which only `run.kill` and a double Esc write, with
            the stop it asked - a seek withdraws that) or one above it. Since
            H4 (namespace draft §23.10) what keeps a run from launching, firing
            or writing after the press: nothing a kill has reached starts
            anything. Handler state, so a handler may decide by it. */
        bool beingKilled (const Run& run) const;

        /*  Whether a run of a movie's sound is playing, or about to, by itself:
            not one made ready, going out, or taken back. */
        bool playsOn (const Run& run) const;

        /*  WHETHER A RUN HANGS FROM A ROOT THE DOUBLE ESC SPARES: one only made
            ready, nobody having reached into it - the rule `stopEveryRoot`
            spares by (§23.3). What its pre-sends have queued goes out (§23.10). */
        bool sparedByThePress (const std::string& runId) const;

        /*  A SAMPLER GROUP'S MEMBERS PHASE, every tick: arm every member that
            has no run onto its strip, let a closing group finish, end the idle
            members on strips another group took, and hand a voice to a member
            waiting for one. Decides and submits, as every hook does. */
        void samplerTick (Engine& engine, GroupJob& job, const juce::ValueTree& group,
                          const Run& groupRun);

        /*  A TIME GROUP'S MEMBERS PHASE, every tick (namespace draft §60, TG.7;
            cue/RunnerTime.cpp): its source's map read, and while the code runs
            forwards each member whose time falls in the next two seconds loaded
            (AIQ) and asked for a launch horizon and two ticks ahead of the
            sample the code reaches it on - the launch placed on exactly that
            sample - its crossed frame moved on, and a jump read as one. Decides
            and submits, as every hook does. */
        void timeTick (Engine& engine, GroupJob& job, const juce::ValueTree& group, const Run& groupRun);

        /*  A SCENE PLACED ON THE CODE, every tick of its members phase (AIV):
            each member loaded two seconds before its own start and, once the
            scene is committed, asked for on its own sample - in place of the
            timeline's spawn-everything and the sequence's one-after-another. */
        void placedTick (Engine& engine, GroupJob& job, const juce::ValueTree& group, const Run& groupRun);

        /*  A RUN THE CODE LOADED, ASKED FOR WHEN ITS START COMES WITHIN REACH:
            a sound, a mic or a code fired a launch horizon and two ticks ahead
            with its launch on `start`; a picture likewise, its appearance on
            `start`; a placeable scene entered at once, uncommitted, and committed
            once `start` is within a launch horizon (`mayCommit`: its parent
            wants it now); any other scene entered within a launch horizon of
            its start, as written. Answers whether it asked. */
        bool askOnCode (Engine& engine, Run& pending, std::int64_t start, std::int64_t now, bool mayCommit,
                        bool placeable);

        /*  Whether a run is still waiting on the code: loaded and never fired,
            or a scene placed on the code and not yet committed. */
        bool awaitsTheCode (const Run& run) const;

        /*  A picture the code loaded and has not asked for yet - under a time
            group, or under a scene placed on its code - which the read-ahead
            makes ready, as it makes the standby's (namespace draft §48). */
        bool pictureLoadedForTheCode (const Run& run);

        //  The job carrying a group run, or null.
        GroupJob* jobOf (const std::string& runId);

        /*  A TIME GROUP ARMED WHILE ITS CODE RUNS (namespace draft §60, TG.8,
            AIH): where the group first reads a running code, the chasers whose
            time the code has already passed - and which should be playing now -
            are seated at their offsets, by `code.seat`, a record the hook submits
            with the sample it read the code at, so a replay seats the same. Not
            for a group a `jumped` turn has seated already: a locate seats inside
            its own `code.heard` record (`seatChasersOnCode`), and the hook leaves
            it. Free runners are never seated, only started when the code runs
            into their time. */
        void seatChasersAt (Engine& engine, const Run& groupRun, std::int64_t now);

        /*  Fader-start and fader-stop on every sampler strip whose endpoint
            is a fader: the edges of §3.9a, read off each holder's `trim` and
            the touch table, and submitted as `strip.press` / `strip.release`. */
        void samplerEdges (Engine& engine);

        /*  A SOLO IN A BANK (2026-09-25): whether any clip of the sampler
            group run `groupRunId` is soloed and still held, and, every tick,
            the solos let go of whose clips have stopped - above the null
            player's gate, so a replay lets go the same. */
        bool bankSoloed (const std::string& groupRunId) const;
        void releaseSolos();

        /*  Takes a strip for a sampler member, or queues for it behind the
            run holding it - which is how a takeover waits for a playing clip
            to finish rather than cutting it off. */
        void claimStripFor (Run& run, const std::string& stripId);

        /*  Which strip member `cueId` of `group` lands on: its place among the
            group's media members, counted onto `samplerStrips()`. Empty past
            the last strip. */
        std::string stripForMember (const juce::ValueTree& group, const std::string& cueId);

        /*  A sampler group's arming, in the handler: `takeover=group` closes
            every other armed sampler group. Asked when the group fires and at
            every refresh. */
        void takeOverFrom (const std::string& groupRunId, const juce::ValueTree& group);

        /*  The short fade to silence a hold clip's release and a play-out
            clip's `stop` second press both make, then the stop. A fade job
            with no cue of its own behind it. */
        void beginReleaseFade (const std::string& runId, double seconds, std::int64_t tick);

        /*  A PICTURE'S RELEASE (namespace draft §49): taken to black over the
            same `releaseFade` and then ended, as Esc takes one - and a movie's
            locked sounds faded with it over the same seconds. A dB fade would
            leave its opacity alone and let the sweep cut it a tick later. */
        void releaseVideo (const std::string& runId, double seconds, std::int64_t tick);

        /*  Starts a group's header, members or footer, and answers whether
            there was anything to start. False lets the caller fall through to
            the next phase, so a group with no header does not spend a tick in
            one. */
        bool beginPhase (Engine& engine, GroupJob& job, const juce::ValueTree& group,
                         const char* phase);

        /*  The end of a round: starts the next one, or moves the group on.

            A round ending is not the group ending, which is what `loops` buys -
            and the count is of ROUNDS rather than of playbacks (§3.6), so three
            loops of "two of five" is six cues. Only the members loop; a header
            and a footer are preparation and release, and running either twice
            would undo something that was only done once. */
        void endOfRound (Engine& engine, GroupJob& job, const juce::ValueTree& group);

        /** Moves a group on to its next phase, or ends it. */
        void finishPhase (Engine& engine, GroupJob& job, const juce::ValueTree& group);

        /** The cues a group runs, in order: its enabled children. */
        std::vector<std::string> membersOf (const juce::ValueTree& group) const;

        /*  A MOVIE'S OWN SOUNDS (namespace draft 37.5, WJ): the media cues
            locked to it, in document order - which its GO fires with it, on
            the same sample, and its standby arms with it. `followsAMovie`: a
            media cue whose `lockedTo` names a video cue that is there, which
            no GO and no group fires on its own. */
        std::vector<std::string> soundsLockedTo (const std::string& movieCue) const;
        bool followsAMovie (const juce::ValueTree& cue) const;

        /*  A RUN'S STREAM HELD BACK (namespace draft §70): fills `soundDelay`
            or `pictureDelay` from its cue's rows - a locked sound's from its
            movie's - once, at the session's rate. */
        void readDelay (Run& run);

        /*  WHAT A TIMELINE GROUP'S LINE-UP HOLDS THIS RUN BACK BY (namespace
            draft §140), session samples, nought for a run no lined-up timeline
            owns: a sound by the longest plugin delay among the group's members
            less its own, a picture by the longest. Fills the group run's
            `lineUp` the first time any member asks. */
        std::int64_t lineUpHold (const Run& run);

        /*  Whether a movie run has a locked sound held back still to end - its
            tail playing on past the movie's last frame (namespace draft §70). */
        bool heldSoundsPlaying (const std::string& movieRun) const;

        /*  ONE WALK OF THE SHOW PER EDIT, not one per movie per tick: every
            movie's locked sounds, made again when the document's revision moves
            - an override switching a sound on or off moves it too - since a
            bank asks for its movies' every tick (namespace draft §49). */
        mutable std::map<std::string, std::vector<std::string>> lockedSounds;
        mutable std::uint64_t lockedSoundsAt = 0;

        /*  The sounds of a movie run fired with it: adopted when the standby
            armed them, else made under an identifier drawn from the movie
            run's and the cue's - so a replay, which re-supplies the movie's,
            makes the same - and launched in the same tick. */
        void fireLockedSounds (Engine& engine, std::int64_t tick, const std::string& movieCue,
                               const std::string& movieRun);

        /*  And ended with it: stopped when it was stopped, killed when it was. */
        void endLockedSounds (Engine& engine, const std::string& movieRun);

        /*  A MOVIE MEMBER'S SOUNDS, in the bank's tick (namespace draft §49, ABA,
            ABH): made under it as it is armed on its strip, its row reading
            pending while one waits for a voice, and its press let go - a
            `run.fire` - once each is ready to start on the picture's sample.
            Records, so a replay has the same spawns and the same fire. */
        void movieMemberTick (Engine& engine, const Run& movie, bool stripHeld);

        /*  A POOL ON A STRIP (namespace draft §168, BQS-BRE). The pool's run
            holds the strip; its members wait armed under it.

            `pressRun` and `releaseRun` are the bodies a press and a release
            on one member's run always were - start it, or answer its
            `secondPress`; let a hold clip go - asked by a strip's holder, by
            a pool for the member it picked, and by a pool member's own
            trigger. `pressPool` picks the pool's next ready member (BQY),
            takes the one it started before out when `earlier` says so (BQP),
            presses the pick and moves the pool on. `releasePool` lets go of
            what that hand holds there. */
        std::string pressRun (Engine& engine, std::int64_t tick, Run& run, int velocity,
                              const std::string& origin);
        std::string pressPool (Engine& engine, std::int64_t tick, Run& pool, int velocity,
                               const std::string& origin);
        void releaseRun (std::int64_t tick, Run& run, const std::string& origin);
        void releasePool (std::int64_t tick, const Run& pool, const std::string& origin);

        /*  The strip's holder a press may play, or null - the guards every
            press passes first, whatever then plays: a closing bank, a strip
            another bank took, a solo held elsewhere in the bank. */
        Run* pressableHolder (const std::string& stripId);

        /*  The run of the pool `cueId` is a member of that holds the pool's
            strip, or empty: not a pool's member, or its pool is on no strip. */
        std::string poolRunOfMember (const std::string& cueId) const;

        /*  A pool's run made again under the same bank run takes up where the
            last one had got to (§168, BQW): only a new arm starts it afresh. */
        void carryPoolOn (Run& pool);

        /*  Whether a pool's run, or any of its members, holds a solo (§168): a
            solo on a pool's clip holds its bank as one on the pool does. */
        bool poolSoloed (const Run& pool) const;

        /*  A pool's members a press can play, in their order: its enabled
            sounds and pictures (namespace draft §168, BQS). */
        std::vector<std::string> poolMembersOf (const juce::ValueTree& pool) const;

        /*  Whether anything of a pool's is going: a member asked for,
            playing, waiting or on its way out. A pool that is not is idle, as
            an armed clip nobody pressed is. */
        bool poolSounding (const std::string& poolRun) const;

        /*  A POOL'S MEMBERS IN ITS BANK'S TICK (§168, BQT, BQX): each armed
            under the pool's run while it holds its strip, and again the tick
            after its run ends. Their voices are handed out with the bank's. */
        void poolTick (Engine& engine, const Run& pool);
        bool waitsForItsFile (const std::string& parentRun, const std::string& cueId) const;

        /*  A POOL'S RUN THAT IS STOPPING ends its members the way it is
            ending, and itself once they have: it has no job to do that for it,
            never having been fired (§168). Every tick, before the groups. */
        void advancePools (Engine& engine);

        /*  Whether a press on this movie member waits for its sounds rather than
            bringing it up at once: it has sounds locked to it. The document's
            answer, so the press's handler decides the same on replay. */
        bool pressWaitsForSounds (const Run& movie, const juce::ValueTree& cue) const;

        /*  A movie member's sounds whose movie never came up and is gone -
            killed idle, closed, taken back - are ended: armed under a run that
            will never fire them, they would hold their voices for good. */
        void endOrphanedSounds (Engine& engine);

        /*  Draws this group run's next round and REPORTS IT, returning what it
            drew so the caller can schedule against it at once.

            The report is the point. A shuffled round is a decision taken with a
            random number generator, and a decision nobody wrote down is a
            session that cannot reproduce - so `run.round` carries the seed and
            every identifier in the order they were drawn, and a replay reads
            the round back rather than drawing one. The generator is consulted
            on the night and never again.

            Empty when there is nothing left to play: every member disabled or
            pruned away, or a group with none. §3.6 says an emptied round
            completes the group rather than spinning. */
        std::vector<std::string> drawRound (Engine& engine, const juce::ValueTree& group,
                                            const std::string& runId);

        //  The round drawRound would draw now, drawn and not submitted: its seed and its members (§69, GJ.5).
        std::pair<std::int32_t, std::vector<std::string>> roundFor (const juce::ValueTree& group, const std::string& runId);

        void enforceStops();

        /*  `heardOnly`: only the runs a sound has just pressed (namespace draft
            §168), from `trigger.heard`'s own handler, so they are placed in the
            tick the crossing was taken in rather than the next. */
        void launchIfDue (Engine& engine, std::int64_t tick, bool heardOnly = false);
        void observeEdges (Engine& engine);

        const doc::ShowDocument& document;
        RunTable& runs;
        doc::IdRegistry& ids;
        Focus& focus;

        /*  AFTER `runs` AND `ids`, which it reads and reserves in: members are
            made in the order they are declared. */
        RunNames namer { runs, ids };

        Player* audio = nullptr;
        video::Sink* videoSink = nullptr;
        TakeTable* takes = nullptr;
        int samplesPerTick = 0;

        //  RD.9's: where launches go, as serve last said, and those a follower placed late.
        LaunchPlacing placingNow;
        std::int64_t lateLaunchCount = 0;

        /*  Seconds the count had gone past the tick `updatePositions` last ran on
            (`samplesBehind`), which every playhead it wrote carries. */
        double playheadsBehind = 0.0;
        std::string mediaFolder;
        audio::MediaLocator* mediaLocator = nullptr;

        /** The standby's file, asked for before the disk had answered (audit 2026-12-26, B115). */
        std::string notFoundYet;
        std::string pluginsFolder;

        std::vector<FadeJob> running;

        /*  Runs with nothing left to do, ending on the next tick.

            A MEMO IS THE WHOLE POPULATION and it is here rather than nowhere
            because §3.6 needs every kind of cue to report done: a sequence group
            whose second member is a note to the operator has to know when to
            move to the third. It ends on the tick AFTER it fired, exactly as a
            network cue with `wait: none` does, because that is when a report is
            allowed to leave and not because anything was waited for. */
        std::vector<std::string> finishing;

        /*  THE TARGETS OF START CUES THAT FIRED THIS TICK, fired by name on
            the next `beforeTick` - a hook, so a replay, which runs no hooks,
            fires none of them itself and takes the `cue.fire` records the
            session logged. The one-tick lag is the cost of the record. */
        std::vector<std::pair<std::string, std::uint64_t>> startsToFire;

        /*  THE MOVES OF JUMP CUES THAT FIRED THIS TICK (namespace draft §27),
            submitted as `standby.jump` on the next `beforeTick`, the start
            cue's road and for its reason. Landing a tick later also lands it
            after the GO that fired the jump cue has advanced the pointer, so
            the jump's placement is the one that stands. */
        struct JumpToMake
        {
            std::string list, target;
            bool andGo = false;
            std::uint64_t cause = 0;
        };

        std::vector<JumpToMake> jumpsToMake;

        /*  THE SAMPLE A VAMP'S PASS ENDS ON, by the GO its follow fires under
            (namespace draft §100, AYN): read by `jumpStandby` when that jump
            lands, and given to what it fires. */
        std::map<std::uint64_t, std::int64_t> vampFloors;

        /*  The cue after `cue` where standby could stand next, or empty. */
        std::string cueAfter (const juce::ValueTree& cue) const;

        /*  The vamp's follow, decided: its jump-and-Go queued, its sample kept. */
        void followTheVamp (Run& run, std::int64_t endsAt);

        /*  How many groups deep a cue's first sound is: none for a cue that is not a group. */
        int groupsBefore (const std::string& cueId) const;

        /*  See `setOverrideDocument`. Null in a runner nobody registered commands for,
            and then an enable or disable cue switches nothing. */
        doc::ShowDocument* overrideDocument = nullptr;

        //  See `setHoldRequest`.
        HoldRequest holdRequest;

        /*  See `stopWhileHeld`: the tick of the stop and the voices it killed,
            watched by the hook until they are quiet. Machine state: a replay,
            with nobody to ask, never sets it. */
        std::int64_t heldStopAt = -1;
        std::vector<int> heldSilenced;
        void openAfterHeldStop (std::int64_t tick);

        /*  An enable or disable cue's switch of its target (§27, PK), noted on
            the GO it belongs to for Doh! (PS), stepping the standby off a cue
            switched off (PQ). */
        void switchOverride (const juce::ValueTree& cue, const std::string& runId);

        /*  One per group run in flight. A vector like every other job list
            here, and drained by the same `remove_if` on a retired flag. */
        ListState lists;

        /*  What the last `pair.seat` could not make as the leader has it
            (`seatNotes`). Handler state. */
        std::vector<std::string> seatSaid;

        /*  The runs a position carries, in the table's order: every live one
            the horizon did not only make ready, and the finished ones a live
            scene counts among its members (RunnerSeat.cpp). */
        std::vector<const Run*> carriedRuns() const;

        /*  A sound's playhead as the record clock reads it: seconds into its
            own material for a sound, into its scene for a group, since its GO
            for anything else - into the slice, passes and all, for one that
            plays a slice; for a run in a wait, minus the seconds still to run. */
        double playheadOf (const Run& run, std::int64_t tick) const;

        const audio::MediaInfo* mediaInfo = nullptr;
        const std::map<std::string, double>* fixedDurations = nullptr;

        /*  Refreshed at the top of each tick from `mediaInfo`, and held for
            that tick so nothing swaps it mid-solve. */
        std::shared_ptr<const std::map<std::string, double>> durationsHeld;
        const std::map<std::string, double>* durations = nullptr;

        std::function<std::shared_ptr<const audio::EditRenders>()> renderSource;
        std::shared_ptr<const audio::EditRenders> rendersHeld;
        const audio::EditRenders* renders = nullptr;
        std::vector<GroupJob> scheduled;

        /*  The cue the standby was last seen on, so that arming it is asked for
            ONCE rather than on every tick it sits there.

            Engine state and not a model input: a replay never sets it, because
            a replay runs no hooks - and it does not need to, because the arm it
            would have asked for is a record in the log. */
        std::string armedStandby;

        /*  BLOCKS THE POINTER LEFT WITH SOMETHING PLAYING IN THEM - a member
            fired by name - which are given back once that has gone
            (`armStandby`, namespace draft §23.3). Hook state: the revocation
            it leads to is a record in the log. */
        std::vector<std::string> blocksToGiveBack;

        /*  Sounds the pointer has left that a movie in its pre-wait will take as
            it comes up (audit 2027-01-02, C7); given back if it never does. */
        std::vector<std::string> soundsKeptForMovies;
        bool keptForAWaitingMovie (const Run& sound) const;

        /*  RUNS A CLOCK MOVE OR A SETTINGS OPERATION (`audio.apply`,
            `audio.setup`, `plugin.load`) REVOKED, whose pre-sent values are
            still to be put back - or were submitted and not yet seen to land
            (`putBackWhenWritable`, `advancePutBacks`, namespace draft §23.16).
            Hook state, as the one above; a double Esc drops it (LP). */
        std::vector<std::string> owedPutBacks;

        /*  WHETHER `armStandby` HOLDS EVERY PREPARATION until the engine takes
            a write (K5's review, LM): set by a hand-over, kept through a double
            Esc so the standby is still made ready again (LC), and let go on the
            pass that finds nothing more owed. Hook state. */
        bool waitingForWrites = false;

        /*  THE TICK THE STANDBY MAY BE MADE READY AGAIN after those values went
            back (2026-10-02, K5's extension, §23.16, LE): five ticks, a tenth
            of a second, for the desk to apply the put-back before a fresh
            pre-send asks it what it holds. Hook state: the `run.prepare` it
            delays is a logged record either way. */
        static constexpr std::int64_t putBackSettleTicks = 5;
        std::int64_t prepareAfterPutBack = -1;

        /*  The tick being processed, so a stop fired inside a command
            handler can be scheduled against the same clock the tick hook
            reads. Set by beforeTick, which runs before the handlers do. */
        std::int64_t currentTick = 0;

        /*  The tick of the last GO that fired something, or none yet. */
        std::int64_t lastGoTick = -1;

        /*  And the cue it fired, which nothing takes back (`cueLastGone`). */
        std::string lastGoneCue;

        std::vector<OscJob> sending;

        /*  The OSC cues whose curves are playing (namespace draft 45). */
        std::vector<CurveJob> curving;

        /*  A MIDI CUE'S FADE PLAYING (namespace draft 100, AXY): its message,
            where its value goes from and to and how, and what was last sent. The
            send job of its GO is handed over to it, as a curve's is; `quiet` is a
            fade that times the cue and sends nothing - its port off, a Doh!
            leaving it, a replay with no cable - and `done` the job it hands back. */
        struct MidiFadeJob
        {
            std::string self;
            std::string cue;
            std::string port;
            midi::MessageSpec spec;
            int from = 0;
            int to = 0;
            double seconds = 0.0;
            bool sCurve = false;
            std::int64_t originTick = 0;
            int last = 0;
            bool quiet = false;
            bool finished = false;
            OscJob done;
        };

        std::vector<MidiFadeJob> midiFading;

        /*  THE PROCESS CUES RUNNING (namespace draft §51): which run, which cue,
            and its patch as of which document revision. */
        struct ProcessJob
        {
            std::string self;
            std::string cue;
            std::string patch;          // a patch's text, or a script's source
            std::string language;       // empty for a patch; a script's (§66)
            std::uint64_t revision = 0;
            bool finished = false;
            bool failed = false;
        };
        std::vector<ProcessJob> processing;
        process::ProcessHost* processHost = nullptr;
        std::shared_ptr<const tree::TreeSnapshot> lastSnapshot;
        process::MidiInbox* processMidi = nullptr;
        std::optional<std::array<double, 6>> puckAxes;
        bool puckWanted = false;

        /*  What `process.send` handed each run, until the hook passes it on -
            handler state, capped per run so a replay, which runs no hook,
            holds a bounded amount. */
        std::map<std::string, std::vector<process::Input>> patchInputs;

        /*  The tick up to which heard values have been handed to the patches. */
        std::int64_t processHeardTick = -1;

        /*  THE TIMECODE CUES RUNNING (namespace draft §59): ONE PER RUN, made
            by `fireTimecode` in the handler - so a replay makes it too - and
            carried on by the tick hook. Not a run: it draws no name of its own
            (RD.2), and it owns no ending - a timecode run is ended by being
            asked, as a process run is, so neither the sweep's ownership test
            nor `drivenByAJob` counts it.

            What the code is was read at GO and kept: the rate is the show's at
            that moment (AHM), so an edit of /godot/sync/frameRate reaches the
            next run and never moves a code a receiver is locked to. The start
            is the cue's label normalised against that rate (AHF), as a frame
            number of the day. `offset` is where a jump or a load to time puts
            the code past its start (TC.7), nought until then. */
        struct TimecodeJob
        {
            std::string self;               // the run
            std::string cue;
            std::string format;             // "mtc" or "ltc"
            timecode::Rate rate = timecode::Rate::fps25;
            std::int64_t startFrame = 0;
            std::int64_t offsetFrames = 0;
            std::int64_t lengthFrames = 0;  // nought: until stopped (AHB)

            /*  Why the code cannot leave (AHR), reported once there are outputs
                to report it (TC.4, TC.6): `no-port` and `bad-route` are
                theirs; `bad-message`, a start no door should have let in, is
                the one GO can already tell. Empty is nothing wrong. */
            std::string failure;

            /*  MTC's (TC.6): the port it leaves on, read when it starts (AHM);
                and the port of the run it took the lane over from, whose code
                still leaves until this one's zero - so a `tx` switched off
                there keeps the lane muted until then. */
            std::string port;
            std::string takenFromPort;

            /*  The tick its GO was applied on: what a sound fired with it
                carries as `launchRequestedAtTick`, which is how the code knows
                which of its group's sounds it is to start with (AHN). */
            std::int64_t firedAtTick = 0;

            //  Where it started: on which tick, and whether it has.
            bool placed = false;
            std::int64_t placedAtTick = -1;

            /*  ON ITS OUTPUT (TC.4, TC.6): the sample the code's first frame
                begins on, -1 for a code counted on the tick; the program the
                audio side or the MIDI sender's lane knows it by, never nought
                there (TC.3, TC.5); and whether a later run of its format took
                the output over - whose end must then never silence the code
                the other now holds. */
            std::int64_t launchSample = -1;
            std::uint64_t program = 0;
            bool handedOver = false;

            /*  WHAT ITS CLOCK WAS WHEN IT WAS PLACED: the rate of the samples
                it counts by, and the generation and the player it was posted
                under - a restart moves either, and ends the run (AHU). MTC
                placed with no audio side counts the tick's own samples
                (`onTickClock`), which only a player handed in moves. */
            int sampleRate = 0;
            std::uint64_t generation = 0;
            std::uint64_t epoch = 0;
            bool onTickClock = false;

            /*  WHERE ITS LENGTH ENDS IT (AHB), on the line: the first sample of
                the frame after its last, posted as a stop when it was placed.
                -1 for a code that runs until it is stopped. */
            std::int64_t stopSample = -1;

            bool released = false;          // its stop or cut posted: nothing more for the line
            bool endAsked = false;          // its length ran, `run.ended` submitted
            bool finished = false;

            /*  A JUMP PAST ITS LENGTH (TC.7): set by the handler, so the next
                tick ends the run as its length running out would - a record -
                and stops its code at its next frame boundary. */
            bool jumpedPast = false;

            bool onLine() const noexcept { return launchSample >= 0 && program != 0; }
        };

        std::vector<TimecodeJob> timecoding;

        /*  WHERE A CODE DOH! TOOK BACK STOPPED (TC.7, AHS), in seconds past its
            start: noted by the hook as it posts the code's stop - the first
            frame boundary at or after where the line stood, which is where the
            stop lands - and reported on `go.dohPlayhead` by `noteDohPlayheads`
            in the same tick, for the root the corrected GO resumes it from.
            Only for a run a Doh's playhead is owed for; emptied as it is read. */
        std::map<std::string, double> timecodeStoppedAt;

        /*  WHERE A TIMECODE RUN HAS GOT TO AS A HANDLER CAN COUNT IT (TC.7):
            the second past its start it was placed at (`armedOrigin`) and the
            ticks since `run.started`. The hook's own reading replaces it on the
            tick after a Doh (`go.dohPlayhead`). And whether a code has run its
            length by `seconds` past its start, by the cue's `length` - nought
            never has (AHB). */
        double countedTimecodeSeconds (const Run& run, std::int64_t tick) const;
        bool timecodeOverAt (const juce::ValueTree& cue, double seconds) const;

        /*  A TIMECODE RUN SEATED AT `offset` SECONDS PAST ITS START (TC.7): its
            job built as `fireTimecode` builds one, the offset in whole frames,
            not placed - a load to time, a scene a Doh re-seats, a follower's
            seat - and over already when that is past its length. */
        void seatTimecode (const juce::ValueTree& cue, Run& run, double offset, std::int64_t tick);

        /*  What a timecode run's code is, read when it fires or is seated: its
            format, the show's rate now (AHM), its start and its length. */
        TimecodeJob timecodeJobOf (const juce::ValueTree& cue, const std::string& runId, std::int64_t tick) const;

        /*  THE PROGRAMS A CODE IS DRAWN OR SENT UNDER, one a run and never
            nought (TC.3, TC.5): a count, since a program is each machine's
            own and no other ever needs the same number. And the player
            handed in, counted (AHU). */
        std::uint64_t timecodePrograms = 0;
        std::uint64_t playerEpoch = 0;

        /*  THE MTC LANE'S MUTE AS LAST TOLD (TC.6), so it is told only when
            it changes; and each port's `tx` as read at one show revision -
            one string compare a tick while nothing is edited. */
        bool mtcMuted = false;
        std::uint64_t mtcTxRevision = 0;
        std::vector<std::pair<std::string, bool>> mtcTxSeen;

        /*  A STOP OR A CUT THE AUDIO SIDE WOULD NOT TAKE YET, posted again
            each tick by `retryTimecodeStops` - for the generation and the
            player it was meant for, and dropped once the line is gone. */
        struct TimecodeStop
        {
            std::uint64_t program = 0;
            std::int64_t atSample = 0;
            bool cut = false;
            std::uint64_t generation = 0;
            std::uint64_t epoch = 0;
        };

        std::vector<TimecodeStop> timecodeStopsOwed;

        /*  WHICH RUN HOLDS EACH OUTPUT, MTC's and LTC's, by identifier: the one
            a run of the same format placed after it takes over (AHC). Hook
            state - the takeover it decides is a `run.ended` the log keeps. */
        std::string mtcHolder;
        std::string ltcHolder;
        std::string& timecodeHolder (const std::string& format) { return format == "ltc" ? ltcHolder : mtcHolder; }

        /*  The serial ports' lines, as `serial.heard` noted them, and where a
            patch's lines go out (PC.10). */
        serial::HeardLines serialHeard;
        serial::SerialTable* serialPorts = nullptr;

        /*  WHERE A MOVIE STARTS (§37, WL; §41): the second its playhead is put
            at by GO, how fast and which way it goes, the first range it plays,
            and where a movie with no ranges plays back to. Read by GO and by the
            read-ahead alike (namespace draft §48), so the frame read before GO is
            the frame GO shows. */
        struct MovieStart
        {
            double seconds = 0.0;
            double rate = 1.0;
            std::string rangeId;
            double pieceStart = 0.0;
        };

        MovieStart movieStartOf (const juce::ValueTree& cue) const;

        /*  ONE PER VIDEO RUN that is up or coming up (Phase 8a): its layer,
            the points placed for it, and - while Esc takes it down - the tick
            its fade-out ends, until which the job owns the run's ending, as a
            fade job owns its own. The sweep in `advanceWaits` reads that. */
        struct VideoJob
        {
            std::string self;
            video::LayerSpec spec;
            double opacity = 1.0;           // the cue's own, read at GO
            double fadeInSeconds = 0.0;
            bool placed = false;            // brought up on the picture side
            std::vector<video::Point> points;

            /*  THE SAMPLE IT COMES UP ON (namespace draft §70): a horizon ahead,
                and its picture delay later. No point is placed before it - the
                renderer reads points in the order of their samples - so a ride
                or an edit inside the delay lands on it, and Esc there takes the
                picture away before it was ever seen. */
            std::int64_t upAt = -1;

            /*  AND THE ONE ITS OWN FADE-IN ENDS ON: before it the picture is not
                where its cue has it, and a Doh! brings it back there, not to
                where a fade of the GO caught it. Spent once a fade has it. */
            std::int64_t risenAt = -1;

            int fadeOutTicks = -1;          // asked by Esc, not yet placed
            std::int64_t endsAtTick = -1;   // the fade-out's last tick
            bool removed = false;

            /*  THE GEOMETRY'S POINTS, a vector per value (§36, VS) - the
                opacity's are `points` above - so a fade starts from where the
                picture is. */
            std::array<std::vector<video::Point>, video::propertyCount> moved;

            /*  WHERE THE LEADER'S IS, for a picture a seat brings up (BYB):
                each value a fade has moved there, true at `seatedTick` of this
                machine's, taken up as the picture is placed. */
            std::vector<SeatedPicture::Value> seated;
            std::int64_t seatedTick = 0;

            /*  A MOVIE'S PLAYHEAD (namespace draft 37, VZ, WA, WB): where in
                the file it is at `movieAt`, the sample of its last point; how
                fast it moves; how many passes it plays and how many it has.
                `movieFile` is the document's name for it, the key its length
                is found under. */
            bool movie = false;
            std::string movieFile;
            double movieLength = 0.0;       // as the show knew it at GO: the edit's, or the file's (nought until read)
            double moviePosition = 0.0;
            std::int64_t movieAt = -1;
            double rate = 1.0;
            bool movieEnded = false;

            /*  AT ITS END, ITS SOUNDS HELD BACK STILL PLAYING (namespace draft
                §70, AOP): the run's `run.ended` waits for them, so the cue ends
                with its later stream and their tails are not cut. */
            bool endOwed = false;

            /*  A PICTURE HELD BACK: each speed asked, with the sample it was
                asked for, until a delay has passed it (namespace draft §70). */
            std::vector<std::pair<std::int64_t, double>> speedsAsked;

            /*  ITS RANGES (namespace draft 37.5, WL), as a sound's: the cue's,
                read again every tick so an edit is seen at once (TZ); the one
                playing, by identifier, and which pass of it. No range: the
                file once, from the start offset. */
            std::string cue;
            std::string rangeId;
            int pass = 0;

            /*  BACKWARDS AND BOUNCING (namespace draft §41): `bounce` is -1
                while a ping-pong range plays back from its out-point, and the
                file then goes the other way from the speed's; `pieceStart` is
                where a movie with no ranges plays back to - its start offset. */
            int bounce = 1;
            double pieceStart = 0.0;

            /*  AT ITS END AND HOLDING ITS LAST FRAME (§151.7, BKR): up, and its run
                playing, until something stops it or a seek moves it on. */
            bool holding = false;

            /*  WHAT THE DCAS ABOVE IT LEAVE OF ITS OPACITY (namespace draft
                37.5, WE), as last placed: all of it until one says less. */
            double dcaFactor = 1.0;

            /*  A SEEK'S LOCKED SOUNDS (namespace draft §47, AAC): the runs
                sought with it and not yet launched again, the picture held
                until they are - for at most `movieSoundWaitTicks`. */
            std::vector<std::string> soundsSought;
            int soundWaitTicks = 0;

            /*  The range index last reported with `run.range`, -1 for none. */
            int rangeReported = -1;

            /*  A PLAYING PICTURE FOLLOWS ITS EDITS (namespace draft §47, AAE):
                each moving value's row as last taken from the document -
                the opacity 0..1, the geometry in its own units - and whether
                an edit waits for a fade on it to let go. */
            std::array<double, video::propertyCount> rowSeen {};
            bool editWaiting = false;
        };

        std::vector<VideoJob> showing;

        //  The picture a run shows, if it is up (§69, GJ.6).
        const VideoJob* showingJobOf (const std::string& runId) const;

        /*  A PICTURE WHERE THE PLAN'S FADES HAD LEFT IT (second reading 2026-12-28):
            one about to come up, there; one that goes on through a seek or a load,
            stepped there a horizon ahead. */
        void placePictureMoves (VideoJob& job, const PlannedRun& wants, std::int64_t tick);

        /*  A FADE CUE MOVING A PICTURE (§36, VS): the values it moves and
            where to, from where they were when it began, over its ticks and
            along its curve - a point a tick, a horizon ahead. */
        struct VideoFade
        {
            std::string self;               // the fade cue's run
            std::string target;             // the video run it moves
            std::vector<std::pair<video::Property, double>> to;
            std::array<double, video::propertyCount> from {};

            /*  A MOVIE'S SPEED, moved on the Runner's side: the playhead is
                placed from it (WA). */
            bool movesRate = false;
            double rateTo = 1.0;
            double rateFrom = 1.0;
            std::int64_t startTick = 0;
            int ticks = 0;
            FadeShapes shape;               // §158: what rises, what falls
            bool stopWhenDone = false;
            bool begun = false;
            bool done = false;

            /*  DOH!'S, putting back what a GO's fade moved (namespace draft
                §94): it has no run of its own, so it neither waits on one nor
                reports one ended. */
            bool putBack = false;

            //  Whether its end is its cue's: not one of several under one stop (B8).
            bool reports = true;

            //  A picture that came up during it (audit 2026-12-27, cue-7), and its own fade-in.
            std::int64_t risesFrom = 0;
            int risesOver = 0;
        };

        std::vector<VideoFade> videoFades;

        /*  WHAT A SEAT CARRIES OF THE PICTURES (BYB): where one is, what moves
            it, and whether this machine's own is where the leader's is. */
        SeatedPicture seatedPictureOf (const VideoJob& job, std::int64_t tick) const;
        static SeatedPictureFade seatedFadeOf (const VideoFade& fade);
        bool pictureStands (const std::string& runId, const pair::Position& at, std::int64_t tick) const;

        /*  A video run's value of one property at `sample`, as the points the
            Runner placed say: the cue's own number before any. */
        double videoValueOf (const VideoJob& job, video::Property property, std::int64_t sample) const noexcept;

        /*  A point placed for a video run, on the job and on the picture side. */
        void placeVideoPoint (VideoJob& job, video::Property property, const video::Point& point);

        /*  THE DCAS ON A PICTURE (namespace draft 37.5, WE; §50, ABO, ABW): for
            each mark - on the run's cue and on each run's above it - its DCAs'
            trims summed in dB and turned into a factor along the fader's
            travel, bent by the mark's curve; the marks' factors multiplied, and
            a sampler member's hand with them. One with none marked. */
        double videoDcaFactorOf (const Run& run);

        /*  And followed: a point a horizon ahead on the tick the factor moves,
            after one holding where it was, so a fader at rest for a minute
            does not glide over that minute to where it went. */
        void followVideoDcas (VideoJob& job, const Run& run);

        /*  EVERY CANVAS'S LEVEL (namespace draft §38, WT): its own level times
            what its DCA, and every DCA that one sits inside, leaves of it along
            the fader's travel - the picture's law (37.5, WE). Handed to the
            video side on the tick one moves, every canvas at once. */
        void followCanvasLevels();

        /*  A fade cue aimed at a video cue: true when it was one, and handled. */
        bool fireVideoFade (const juce::ValueTree& fade, const std::string& runId, std::int64_t tick);

        /*  A picture taken down to black by `job`'s cue over `job`'s time - and
            gone at the end of it, its locked sounds faded beside it, when it
            `stops` (BXS). */
        void takeDownPicture (VideoFade job, const std::string& targetRun, std::int64_t tick, bool stops);

        /*  A movie's own sounds down to silence over `job`'s time and stopped, by
            its cue, which reports once: what every fade that stops the movie
            does (the author, 2026-12-27). */
        void takeDownSoundsOf (const std::string& movieRun, const VideoFade& job, std::int64_t tick);

        /*  The rest of the fade taking a scene to its stop, for a picture that
            comes up during it (audit 2026-12-27, cue-7); nothing when no scene
            above it is on its way out. */
        std::optional<VideoFade> goingDownWithItsScene (const VideoJob& picture, std::int64_t tick);

        //  A fade's opacity at a tick, the picture's own fade-in in it.
        static double opacityOf (const VideoFade& fade, std::int64_t tick);

        /*  Every picture up in a scene that is being faded to its stop, over the
            same time, by the cue doing it: the scene's own fade reports. */
        void takeDownPicturesOf (const std::string& sceneRun, const std::string& selfRunId, std::int64_t tick,
                                 int ticks, const FadeShapes& shape);

        /*  A fade of a video run begun: noted for a Doh!, what it moves taken
            from the fades before it. */
        void startVideoFade (VideoFade job, const std::string& targetRun, std::int64_t tick);

        /*  What a fade of the GO moves on a picture the GO did not start, noted
            for a Doh!: as the fade begins for a picture that is up, as it comes
            up for one the fade was waiting for (audit 2027-01-02, C2). */
        void notePictureMoved (const VideoFade& job, const VideoJob& shown, std::int64_t tick);

        void advanceVideoFades (Engine& engine, std::int64_t tick);

        /*  A movie's playhead a horizon ahead, its loops wrapped and its end
            reached (VZ, WB). */
        void advanceMovie (Engine& engine, VideoJob& job);

        /*  A PLAYING PICTURE TOLD WHAT ITS CUE SAYS NOW (namespace draft §47,
            AAE): the author, 2026-10-09, a playing cue's picture follows its
            edits at once, as a playing sound's EQ does. On a tick the show
            moved - or while an edit waits for a fade - the cue is read again:
            its look (blend, colour, fit, flips, grade and curves, mask) is
            restated on the layer; its opacity and geometry step to the row's
            new number a horizon ahead, or, where a fade or a ramp moves that
            value, when it lets go - so a fade never jumps. Which canvas, layer,
            source, file or insert stays the GO's. Under the lock no edit is
            taken, so nothing moves. */
        void applyPictureEdits (VideoJob& job, bool reread);
        std::uint64_t pictureRevision = 0;

        //  The fields' revision last seen: a value moved draws every text cue up again (61).
        TextFields* textFields = nullptr;      ///< read, and replaced whole by a seat (RD.8)
        std::uint64_t fieldsRevision = 0;
        std::shared_ptr<const video::ShowFonts> fonts;     ///< the show's carried fonts (§62)
        std::uint64_t fontsRevision = 0;
        std::uint64_t fontsSeen = 0;

        /*  A MOVIE'S PLAYHEAD AS ITS RUN READS IT (namespace draft §47, AAC):
            the file's second at the clock's now, the speed it goes at, the
            range it is in and which pass - what a sound's run reads, so the
            panel draws a movie's playhead where the picture is. */
        void publishMoviePlayhead (Engine& engine, VideoJob& job, Run& run);

        /*  Whether a run is a movie's: its playhead is its own (above), never
            the seconds since its GO. */
        bool isMovieRun (const std::string& runId) const noexcept;

        /*  Which picture came up later, for two on one layer - a step apart, so that
            one a scrub makes again goes under what had come up over it (`seatPlan`). */
        std::uint64_t videoOrder = 0;
        static constexpr std::uint64_t videoOrderStep = 1024;

        tree::MountTable* mounts = nullptr;
        tree::MountSender* sender_ = nullptr;

        /*  ONE DOOR FOR A QUESTION (DP.10): OSCQuery through the probe's
            thread, or on the wire through the sender for a device that
            answers at its own address - asked again no sooner than half a
            second after the last time, per address, since the wire has no
            thread dropping duplicates. */
        bool askTarget (const std::string& mountId, const std::string& host, int queryPort,
                        const std::string& address, const std::string& typeTag,
                        bool observation, std::int64_t writesWhenAsked);

        /** The host and the query port a device is asked at now: of one that is two machines, the one that leads. */
        std::pair<std::string, int> whereToAsk (const std::string& mountId) const;
        std::map<std::string, std::uint64_t> wireAskedAt;
        std::uint64_t askClock = 0;
        midi::MidiSink* midiOut = nullptr;
        std::function<bool()> outage;
        DcaTable* dcas = nullptr;
        const LiveEdits* liveLayer = nullptr;
        LiveEdits* liveLayerToSeat = nullptr;
        const plugin::PluginTable* pluginTable = nullptr;
        const tree::TouchTable* touches = nullptr;

        /*  THE SAMPLER ROSTER, read once per show revision: every sampler
            strip in fill order, and which of them are pads. */
        std::vector<std::string> samplerRoster;
        std::set<std::string> gateStrips;
        std::uint64_t rosterRevision = 0;
        bool rosterRead = false;

        /*  WHAT THE FADER EDGES REMEMBER BETWEEN TICKS, per strip: which run
            was under it; whether a hand was on it a tick ago, and for how many
            ticks - the release edge is a hand that WAS there, and a start is a
            touch that has lasted; and whether this touch already started
            something, so one touch starts one clip. Hook-side memory, never a
            model input: the decisions it makes are records. */
        struct StripEdgeState
        {
            std::string holder;
            bool wasTouched = false;
            int touchedTicks = 0;
            bool fired = false;
            double lastTrim = -120.0;
        };

        std::map<std::string, StripEdgeState> stripEdges;

        /*  The DCA mark of every cue that has one - its chain and what it
            carries - keyed by cue, and the show revision it was read at.
            Rebuilt when the show changes - a mark, a nesting or a mapping
            edited - and never on a tick that changed nothing. */
        std::map<std::string, DcaMarkSpec> dcaMarks;
        std::uint64_t dcaChainsRevision = 0;
        std::uint64_t dcaChainsLayer = 0;     // the live layer's revision it was read at (§50, ABQ)
        bool dcaChainsRead = false;

        /*  EACH OUTPUT AS `applyOutputLevels` READS IT, at the revision it was
            read at: its channels, its own trim and its DCA nesting. */
        struct OutputGainSource
        {
            int firstChannel = 0;
            int width = 1;
            double trimDb = 0.0;
            std::vector<std::string> dcaChain;
        };

        std::vector<OutputGainSource> outputGainSources;
        std::uint64_t outputGainsRevision = 0;
        std::uint64_t outputGainsLayer = 0;   // the live layer's revision it was read at (§109, BBN)
        bool outputGainsRead = false;

        /*  WHERE LTC PLAYS AND HOW LOUD (namespace draft §59, AHH, AHI), read
            with the outputs: the logical channel of the show's one-channel LTC
            output, -1 for none or one that cannot carry it, and its level. */
        int ltcChannel = -1;
        double ltcLevelDb = -18.0;

        /*  AND WHERE LTC COMES IN (namespace draft §60, AIM), read with them:
            the logical input of the show's one-channel `sync/ltcIn`, -1 for
            none or one wider than a channel. */
        int ltcInChannel = -1;

        //  Each incoming code's map, by source, as `code.heard` last said it (TG.5).
        std::map<std::string, timecode::CodeMap> codesHeard;

        /*  HOW MANY TIMES EACH SOURCE HAS JUMPED (namespace draft §60, TG.7):
            appeared, came back or located - each `jumped` record applied counts
            one, so a time group's hook tells a jump from the code running on
            without the record in hand. Handler state, this machine's own; a
            seat leaves it, and the jobs it hands over take it as it stands. */
        std::map<std::string, std::int64_t> codeJumps;

        std::int64_t codeJumpsOf (const std::string& source) const;

        //======================================================================
        /*  WHAT A TIME GROUP MEANS ON ITS CODE (namespace draft §60, TG.7),
            read once a revision of the show rather than once a tick: its
            source, the show's frame rate its labels are read at (AIL), its
            members - each one's `at`, pre-wait and kind - and, for every cue
            under it whose start the walk can know, that start in seconds from
            the moment its member's time is reached (AIV): a scene's members at
            their offsets, a nested scene's in turn. A scene is PLACEABLE when
            every member of it has one; the walk's own rules say when - a
            timeline or an automatic sequence, one round, every member, in order,
            no header, and an automatic sequence's lengths known. */
        struct TimeMember
        {
            std::string cue;
            std::string at;
            std::string kind;
            double preWait = 0.0;

            /*  How it keeps up with the code once it plays (AIF): `free`,
                `jump`, `varispeed` or `timestretch`, the row's word, empty read
                as `free`. A scene member's descendants follow its word (AIV). */
            std::string chase;
        };

        struct TimePlan
        {
            std::uint64_t revision = 0;
            const std::map<std::string, double>* durations = nullptr;

            std::string source;                         // `ltc:<input>`, `mtc:<port>`, `clock`, or empty
            timecode::Rate showRate = timecode::Rate::fps25;
            std::vector<TimeMember> members;

            std::map<std::string, double> starts;       // a cue's start, seconds after its member's time
            std::map<std::string, std::string> topOf;   // the member a cue is under (itself for a member)
            std::set<std::string> placeable;            // the scenes placed on the code
        };

        std::map<std::string, TimePlan> timePlans;

        const TimePlan& timePlanOf (const juce::ValueTree& timeGroup);

        //  The time group a cue is under, at any depth, or an invalid tree.
        juce::ValueTree timeGroupAbove (const juce::ValueTree& cue) const;

        //======================================================================
        /*  CHASING BY A JUMP (namespace draft §60, TG.8; AIF, AIN, AIT), every
            tick after the speeds are placed: each time group's member that chases
            by `jump` - and every run under a scene that does (AIV) - measured
            against its code a launch horizon ahead, its error and its state
            published; one more than `sync/chaseTolerance` out of step while the
            code runs forwards jumps to where the code says, over
            `sync/chaseCrossfade` (`chaseJump`). A movie cuts and its locked
            sounds jump with it; a sound whose code lands in another of its slices
            is sought there, with the gap a seek makes, and says so (`sought`).
            Free runners are marked `free` and left alone; the code stopped, every
            chaser plays on (AIG).
            AND CATCHING UP (TG.9; AIF, AIS, AIU, AIV): a chaser by `varispeed` or
            `timestretch` is steered instead - its run's `chaseFactor`, the code's
            speed times the correction timecode/Chase.h's law gives, multiplied
            into its own speed where `applyRates` and the launch place it on the
            voice, and into a movie's rate where its time ring is placed - and
            jumps only past `sync/chaseJump`. A movie's locked sounds take the
            movie's factor; a scene's sounding media each their own, by the
            member's method. The code stopped or gone, every factor is one again:
            a chaser plays on at its own speed (AIG). */
        void chaseTick (Engine& engine);

        /*  THE SETTINGS A CHASE READS, from the show's `sync` rows, in seconds
            and fractions; `stretchSettle` is where a stretched voice's catch-up
            ends, one of the stretcher's chunks at the interface's rate (AJC). */
        struct ChaseSettings
        {
            double tolerance = 0.010;   // out of step before a chaser acts
            double catchUp = 0.25;      // out of step before a catch-up chaser jumps instead
            double crossfade = 0.010;   // a jump's crossfade
            double rate = 0.01;         // the most a catch-up adds to the code's speed
            double stretchSettle = 0.001;
        };

        ChaseSettings chaseSettings() const;

        /*  THE CHASE A RUN PLAYS UNDER (AIU, AIV): the `chase` word of the time
            group's member it is, or is under - itself, a scene's sound under the
            scene, a movie's locked sound under the movie - found by its runs'
            parents, so a locked sound kept elsewhere in the show finds its movie.
            Empty for a run no time group holds. Read at the arm, where the
            voice's mode is chosen. */
        std::string chaseMethodOf (const Run& run) const;

        /*  Where a run that chases on behalf of `member` should be at `sample`:
            the member's time on the map, less the run's own start under it -
            the member's pre-wait, or a descendant's offset from the walk (AIV).
            Nothing when its time does not read on the map, its start is not
            known, or it plays backwards or not at all. */
        std::optional<chase::Place> chaseTargetOf (const juce::ValueTree& cue, const TimeMember& member,
                                                   const TimePlan& plan, const timecode::CodeMap& map,
                                                   std::int64_t sample, double start,
                                                   const std::map<std::string, double>* lengths) const;

        /*  How far a sound is out of step at `sample`, in the code's seconds,
            ahead when positive: its file where its clock says against where the
            code says - inside one slice the near way round a loop, across two by
            what each has played. Nothing for a run whose clock says nothing yet. */
        std::optional<double> chaseErrorOf (const Run& run, std::int64_t sample, const chase::Place& target,
                                            double rate, const std::vector<RangeSpec>& ranges) const;

        /*  THE CROSSFADED JUMP (AIT; §33's CD): inside the slice the sound is
            playing, or in a cue with no slices, the voice reads on from the
            target over `crossfade`, from `sample` - a move on its slot's reader,
            placed a launch horizon ahead as a slice move is - and the run's
            clock is told where the file is from there. False when it cannot: a
            move not reached yet on that voice (two segments only live in a
            voice, so one jump at a time), no voice, a player that moves no
            loops, a slice of another. */
        bool chaseJump (Run& run, std::int64_t sample, const chase::Place& target, double crossfade);

        /*  A MOVIE CUT TO THE CODE'S SECOND (AIT): a step on its time ring at
            `sample`, as `seekMovie` places one, its playhead's range and pass
            following. */
        void cutMovie (VideoJob& job, std::int64_t sample, const chase::Place& target,
                       const std::vector<RangeSpec>& ranges);

        /*  One run measured against where the code says `targetCue` should be
            - its own cue, or a locked sound's movie - and, out of step by more
            than its method allows, brought back: a sound by a jump, a movie by
            a cut. `byJump` is false for a catch-up method, which jumps only
            past `catchUp` and below it is steered (TG.9): its `chaseFactor` set
            by timecode/Chase.h's law, or, for a locked sound (`leader` its
            movie's run), the movie's own, so the two keep together. Its error
            and its state written, readouts both. A sound whose code is in
            another of its slices, a second or more away, is sought there by a
            `run.seek` the hook submits; from a handler (`inHandler`), which
            submits nothing, it is left - the locate has sought it already if
            its slice moved. Answers whether it moved anything. */
        bool steerChaser (Engine& engine, Run& run, const juce::ValueTree& targetCue, const TimeMember& member,
                          const TimePlan& plan, const timecode::CodeMap& map, double start,
                          const ChaseSettings& settings, bool byJump, bool inHandler, const Run* leader = nullptr);

        /*  A RUN A LOCATE ENDS (AIH): it, and everything under it, ended as a
            jump ends what it abandons - no footer, its voice stopped, a picture
            taken down a horizon ahead. */
        void endChaser (const std::string& runId, std::int64_t tick);

        /*  THE GROUP RUNS A `jumped` TURN OR A FIRST SIGHT HAS SEATED, so the
            hook does not seat them again (`seatChasersAt`). Handler state. */
        std::set<std::string> codeSeated;

        /*  EACH CANVAS AS `followCanvasLevels` READS IT, at the revision it was
            read at, and what was last handed to the video side. */
        struct CanvasLevelSource
        {
            std::string id;
            double level = 1.0;
            double curve = 0.0;     ///< `dcaCurve`, % (namespace draft §109, BBK)
            std::vector<std::string> dcaChain;
        };

        std::vector<CanvasLevelSource> canvasLevelSources;
        std::uint64_t canvasLevelsRevision = 0;
        std::uint64_t canvasLevelsLayer = 0;  // the live layer's revision it was read at (§109, BBN)
        bool canvasLevelsRead = false;
        std::vector<std::pair<std::string, double>> canvasLevelsSent;

        /*  Who asks a target what a value is. Null everywhere a replay or
            a tree dump runs, and a verified cue there finishes on its own
            records rather than on an answer nobody went and got. */
        tree::MountProbe* asker = nullptr;

        /*  The machine's hold (`setHold`), and the one question a cue waiting
            for a device's answer asks of it: WHERE THAT ANSWER WILL COME FROM.

            THE SEAM RD.6 CHANGES. In RD.1 a held machine has no main to hear
            from, so the answer is `none`: a `verified` cue ends `done` once its
            held write is answered sent, as a `sent` wait would - without the
            `not-sent` warning a device switched off earns, because nothing was
            switched off - and a pre-send asking what the desk held takes what
            this machine last wrote there for the answer. RD.6's following
            backup answers `fromElsewhere` instead, and its cues wait for the
            main's streamed `mount.readback` exactly as the main's wait for the
            device: `Hold::answer` is where that changes, and every place below
            that reads `deviceAnswer` already says what to do with it. */
        const pair::Hold* machineHold = nullptr;
        pair::Hold::Answer deviceAnswer() const noexcept;

        /*  THE OBSERVATION SWEEP: what the world was, at each step.

            §13.10. A step is a place the show was, and a place is only worth
            going back to if what was there is known - so at every applied
            trigger each target that can be asked is asked about every address
            this show writes to it, once. The answers are `mount.readback`
            records with the observation flag, so the log carries what the desk
            held at that step and a replay reads it back out.

            RATE-CAPPED PER MOUNT rather than per step, because steps are the
            operator's business and can come in threes: one sweep a second is
            what §13.10 promised and what M21 priced. A step during the cap is
            not queued for later - the next step gets a fresh sweep, and an
            observation of a moment that has passed is worth less than the cost
            of asking for it. */
        void observeAfterStep (std::int64_t tick);

        /** The addresses this show writes, by mount, rebuilt when the show changes. */
        const std::map<std::string, std::vector<std::string>>& writtenAddresses() const;

        mutable std::map<std::string, std::vector<std::string>> addressesWritten;
        mutable std::uint64_t addressesFor = 0;

        std::uint64_t stepsSeen = 0, asked = 0;
        std::map<std::string, std::int64_t> observedAt;

        /*  The show revision `applyRouting` last pushed at. Nought is "never",
            so the first tick after a load pushes once and every tick after it
            does nothing until somebody edits. */
        std::uint64_t routingRevision = 0;

        /** The show revision `applyEq` last pushed at; `routingRevision`'s twin. */
        std::uint64_t eqRevision = 0;

        /** The show revision `applyLanes` last read the lanes at; the same twin. */
        std::uint64_t laneRevision = 0;

        /** The show revision `applyRates` last read the speeds at; the same twin. */
        std::uint64_t rateRevision = 0;

        /** And `applyLevelEdits` the levels. */
        std::uint64_t levelRevision = 0;

        /*  THE PASS'S OWN BOOKS (§20.9, §34): the table `lane.*` moves; for
            each lane of the flipped cue, the ride so far - a segment per
            stretch between a loop's wraps or a punch-in's touches - the lane as
            the show has it, which the ride is spliced into, the send it is on
            and the number it is an offset on; the cue and show revision those
            were read at; and the run whose pass has been written, so the tick
            between the write and its `lane.stop` landing does not write it
            twice. */
        struct LaneBook
        {
            std::vector<RideSegment> ride;
            std::vector<doc::LanePoint> lane;

            /*  The send the lane is on, empty for the level's and for a mix the
                cue does not send to - whose lane is silence (UQ). */
            std::string sendId;
            bool sends = false;

            /*  What the lane is an offset on: the cue's written level, or the
                send's; nought for a mix with no send, which is the level the
                send it is given is made at. */
            double written = 0.0;

            /*  Latched, last tick: a touch that has just begun starts a new
                segment, so a punch-in after a punch-out is not joined to it by
                a straight line over the stretch between (UP). */
            bool wasTouched = false;

            /*  A SEND'S PAN LANE (namespace draft 152), keyed `<mix>/pan`: its
                numbers are a lean within -1..1 rather than decibels, `written`
                the send's pan or balance as its shape hears it, and a mix the
                cue does not send to, or a send with no lean, has none. */
            bool pan = false;

            /*  A SEND INTO AN AUX (§177), whose rides live under its slot. */
            bool aux = false;

            /*  AN EQ'S OR DYNAMICS' LANE (namespace draft 153), keyed by its row:
                the value itself within the row's range [low, high], never an
                offset - `lane` is the curve, or the row as written held from the
                file's start when none is drawn, so a splice joins what plays. */
            bool param = false;
            double low = 0.0, high = 0.0;
            bool frequency = false;
        };

        LaneTable* lanes = nullptr;
        CurveTable* curveTable = nullptr;

        /*  The run of the curve pass whose end has been submitted, waiting for
            the `curve.stop` that says so - an end said once. */
        std::string curvePassEnded;
        std::map<std::string, LaneBook> laneBooks;
        std::string rideLaneCue;
        std::uint64_t rideLaneRevision = 0;
        std::string rideWritten;

        /*  THE RUN A PASS HAS BEEN ASKED OF, OR HAS HAD (namespace draft 169):
            a flipped cue that plays is a pass, asked for once a run by the
            hook's `lane.join`, and never again for the same run - a pass that
            ended while its cue played on (the faders left it, its lanes were
            refused) is over. Empty again once nothing of the cue plays. */
        std::string joinAsked;

        /*  THE MIXES A HAND HOLDS in the pass's run (§34): `applyLanes` leaves
            their offsets alone, so the hand's stays the one heard and the
            routing is not rebuilt every tick by a lane and a hand taking turns. */
        std::set<std::string> heldBuses;

        /*  And the live layer's, beside each: a turn under the lock moves the
            layer and not the show. */
        std::uint64_t routingLiveRevision = 0;
        std::uint64_t eqLiveRevision = 0;
        std::uint64_t fxRevision = 0;

        /*  And the plugin table's (2026-09-26): a plugin coming up says what
            it takes, which can change how wide a sounding cue is. */
        std::uint64_t routingPluginRevision = 0;
        std::uint64_t fxPluginRevision = 0;
        std::uint64_t fxLiveRevision = 0;

        /*  AND WHAT FADES MOVED (namespace draft §26): bumped on every tick a
            fade writes a run's send, EQ number or plugin value, so a voice
            follows its fade at the tick rate and nothing is read while no such
            fade is under way. One counter for the three, with one seen-value
            each. */
        std::uint64_t movedRevision = 0;
        std::uint64_t routingMovedRevision = 0;

        /*  AND WHAT THE SENDS' LANES ASK FOR (namespace draft §28): bumped
            when a sounding run's send lanes move by more than a hundredth of a
            decibel, so the matrix follows a lane at the tick rate and costs
            nothing where every lane is flat. */
        std::uint64_t sendLaneRevision = 0;
        std::uint64_t routingSendLaneRevision = 0;
        std::uint64_t eqMovedRevision = 0;

        /*  AND WHAT THE EQ'S AND DYNAMICS' LANES ASK FOR (153): bumped when a
            sounding run's value moves by more than `paramLaneWorth`, which is
            what `applyEq` follows them by; and the rows a hand holds in a pass,
            which the lanes leave alone, as `heldBuses`. */
        std::uint64_t paramLaneRevision = 0;
        std::uint64_t eqParamLaneRevision = 0;
        std::set<std::string> heldParams;
        std::uint64_t fxMovedRevision = 0;

        /*  THE MACHINE'S PLUGIN CATALOGUES, for where a fade on a parameter
            the cue never set begins: the parameter's default. Null when none
            is given; such a fade then starts where it ends. */
        const plugin::CatalogueStore* catalogues = nullptr;

        /*  THE PERSISTENT ASSERTION (§3.29, §13.11): after every applied
            trigger, what the section declares is checked against what is
            actually happening, and `run.assert` puts back what is not.

            AFTER A TRIGGER AND NOT EVERY TICK, which is the PRD's own reason:
            "a tick-rate check makes a stop impossible, a trigger-rate check is
            human-paced". An operator who kills a bed has until their next press
            to decide something else, and the kill is remembered anyway.

            AND AFTER THE SWEEP HAS ANSWERED, when it can: the same step asks
            each askable desk what it holds (§13.10), and an assertion that ran
            before the answers arrived would compare the plan against last
            second's world. It waits for the observations the step asked for,
            and gives up waiting after half a second - a desk that has gone
            quiet must not stop the section asserting. */
        void assertPersistent (Engine& engine, std::int64_t tick);

    public:
        /*  THE PERSISTENT SECTION ASKED AGAIN BY HAND (`persistent.assert`,
            namespace draft §143, the author 2026-11-23: "Imagine we have to
            relaunch a reverb in the middle of a section when no cue is
            happening ... without disturbing the standby pointer"). The kills
            on the list's persistent cues are lifted - decision S's suspension
            is the operator's, and this is the operator taking it back - and the
            next tick's pass puts back what the section declares, as a step's
            pass does: a cue still running is left alone, a stop cue the show
            placed before the pointer still holds, a bed Esc paused carries on.
            Standby does not move. Handler half; the pass is the hook's. False
            when `listId` names no list. */
        bool askPersistent (const std::string& listId, std::int64_t tick);

        /*  A MIC TAKEN OFF THE WATCH LIST (`watch.stop`, namespace draft §161,
            BOR): the radio cue's live runs killed, as the pane's kill - in the
            persistent section, the cue suspended until it is asked again by
            hand (decision S). Handler half. Nothing is sent. */
        void stopWatching (const std::string& cueId);

    private:

        std::uint64_t assertedFor = 0;
        std::int64_t assertDue = -1;

        /*  A CART'S SAMPLER GROUPS (namespace draft §74, AQT) are armed by the
            step's pass like any persistent cue, and ALSO by a pass of their own
            when the show opens and after any edit - so a bank made while
            programming has its pads at once - which arms only a bank it has
            never armed. A bank a stop took down waits for the next step, as a
            bed does (§3.29). The show revision that pass last looked at; the
            banks it has armed; and whether the pass now due is that one. */
        std::uint64_t cartsLookedAt = std::numeric_limits<std::uint64_t>::max();
        std::set<std::string> cartBanksArmed;
        bool cartsOnlyPass = false;

        /** Whether the cue is a sampler group at a cart's top level. */
        bool isCartBank (const std::string& cueId) const;

        /*  The tick of the last double Esc applied, or -1: `killedInDrain`. */
        std::int64_t killedAtTick = -1;

        /*  And of the last Esc, or -1: `escapedInDrain` (K8). */
        std::int64_t escapedAtTick = -1;

        /*  THE BEDS ESC PAUSED (K8, namespace draft §23.17), by cue: the run it
            took down and where it carries on from - `resumes` false for a mic
            run, and for a media run never heard, which starts from its top.
            Written by Esc's handler (`pausePersistent`); dropped by the fire
            that makes the cue's next run - the resume itself, or anybody's -
            by a double Esc (`dropOutputs`) and by a load-to-time, which
            re-solves the world. Handler state: a replay keeps the same, and
            never reads it, because `run.assert` carries the resume point. */
        struct PausedBed
        {
            std::string run;
            bool resumes = false;
            ResumePoint at;

            /*  The file it played (K8's review): a cue given another file while
                it was paused starts the new one from its top. */
            std::string media;
        };

        std::map<std::string, PausedBed> paused;

        /*  WHERE EACH PAUSED BED'S PLAYHEAD WAS AT THE PRESS (the author,
            2026-10-02, K8's review), by the run Esc took down: the readout the
            press's own tick made off the sample clock - before the drain that
            applied the press, and so before the panic fade had moved it on -
            read by `notePausedPlayheads` on the next tick, before the readout
            moves again. Exact through a speed fade, an edit of the speed, a
            speed held at nought, a stretched cue and the launch latency, none
            of which the document knows. HOOK STATE: no handler reads it; the
            second rides the logged `run.assert`, so a replay arms what the
            session armed. Pruned when the pause it belongs to has gone. */
        std::map<std::string, ResumePoint> playheads;

        /*  The hook that reads them. */
        void notePausedPlayheads();

        /*  THE DE-CLICK (K8's review; namespace draft §24, GQ): every run made
            to arrive over one, whose launch has now been placed, is given a
            straight fade from silence to its level over `deClickTicks` - a
            level job that reports nothing, stops nothing and submits nothing,
            so a replay, which runs no hook, is unchanged. Built once, for the
            paused bed here and for Doh!'s resume. */
        static constexpr int deClickTicks = 5;
        void deClickLaunched();

        /*  BEDS A PASS FOUND STILL FADING UNDER THE ESC THAT PAUSED THEM (K8):
            a fire of a cue whose run is on its way out is ignored (decision N),
            so the pass owes them, and `assertPersistent` puts each back on the
            tick its old run has ended. Hook state, emptied by Esc, a double
            Esc and a load-to-time. */
        std::set<std::string> owed;

        /*  The resume point `assertCue` hands the run it is about to make. */
        std::optional<ResumePoint> resumeNext;

        /*  WHERE A CARRIED-ON MOVIE IS (§151, BKK), handed by `fireLockedSounds`
            to the sound `spawnChild` is about to arm, and taken back after the
            one call: the movie's `startOffset`, `startRange` and `sliceFrom`. */
        struct CarriedPoint
        {
            double startOffset = 0.0;
            int startRange = 0;
            double sliceFrom = 0.0;
        };

        std::optional<CarriedPoint> carryNextSound;

        /*  WHAT A FILM'S OWN SOUNDS ARE CALLED WHILE A SEAT FIRES IT, by cue: the
            leader's runs that still sound under its film. One not here is over
            there, and is not made (RunnerSeat.cpp; `fireLockedSounds`). */
        std::optional<std::map<std::string, std::string>> seatedSounds;

        /*  The hook's half of putting a persistent cue back: `run.assert`,
            carrying where a paused bed carries on from - unless the log knows
            its file is all but over there, when it starts from the top. */
        void submitAssert (Engine& engine, const std::string& cueId);

        /*  Whether a run of the cue was killed since the last load-to-time, or
            since the operator last asked its section again: decision S's
            suspension, read off the run table. */
        bool killedSinceLift (const std::string& cueId) const;

        /** Whether the cue sits in a list's persistent section. */
        bool inPersistentSection (const std::string& cueId) const;

        /** A media cue's speed as its document says, nought to twenty. */
        double documentSpeedOf (const juce::ValueTree& cue) const;

        /*  Cues the operator killed, which stay killed for the session (decision
            S). Cleared by a load-to-time, which is a new answer to the same
            question and is the operator asking again. */
        std::set<std::string> suspended;

        /*  When the last load-to-time lifted the suspensions. A kill BEFORE it
            is a kill the operator has already asked to undo; the run table
            keeps every run for ever, so without this the same killed run would
            re-suspend the cue on the next step and the lift would do nothing. */
        std::int64_t liftedAt = -1;

        /*  AND WHEN THE OPERATOR LAST ASKED A CUE'S SECTION AGAIN (namespace
            draft §143, the author: "clicking the stand-by pointer of the
            persistent section could start it"), by cue: a kill before it is
            lifted for that cue alone. Handler state, as `liftedAt` is. */
        std::map<std::string, std::int64_t> liftedFor;

        /*  How many times the operator has asked, and how many passes have
            answered: the hook runs a pass when they differ, as it does when a
            step has been taken - and that pass leaves nothing alone for a Doh
            (`askedPass`), the operator having asked for the section by hand. */
        std::uint64_t persistentAsked = 0;
        std::uint64_t persistentAnswered = 0;
        bool askedPass = false;

        /*  Fades taken over by another fade since the last tick, whose runs
            have still to be ended. A queue rather than a submission at the
            takeover, because only the tick hook reports - see advanceFades. */
        std::vector<std::string> supersededRuns;

        /*  THE CUES THAT END WITH THE LAST PICTURE THEY TAKE DOWN: a scene's fade
            taken over while its pictures still went (`resolveTakeover`). */
        std::set<std::string> endsWithItsPictures;

        //======================================================================
        /*  DOH!'S BOOKS (namespace draft §24). Handler state, every field -
            written by the `go`, `go.doh`, `cue.fire`, `trigger.fire`,
            `list.loadToTime` and Esc handlers - except where it says hook. */

        /*  A PREPARATION A GO ADOPTED, AS IT WAS BEFORE (2026-10-02, D2, namespace draft §24.12):
            taken in the GO's own handler at each door that adopts - a prepared
            block, an armed arm, a member the horizon armed under a running
            act - so a Doh of a GO nobody heard can hand it back exactly: the
            same runs, in the same states, under the same parents, their jobs
            as they were. `parentGroup` is the running act whose job takes it,
            or empty. */
        struct RunBefore
        {
            std::string id, state, prepare, parent, enterAt;
            bool launchRequested = false;
            std::int64_t launchRequestedAtTick = 0, dueTick = 0;
            std::vector<std::string> round;
            int iteration = 0;
            std::int32_t seed = 0;
            std::int64_t roundStartedAtTick = 0, firstRoundAtTick = 0;
        };

        struct Adoption
        {
            std::string root, parentGroup;
            std::vector<RunBefore> runs;
            std::vector<GroupJob> jobs;
        };

        /*  The snapshot, taken before the adoption changes anything - and only
            for the GO the record is open for, once per block. */
        void snapshotAdoption (const std::string& runId, const std::string& parentGroup);

        /*  THE LAST GO, as the Doh would take it back. */
        struct GoRecord
        {
            std::uint64_t serial = 0;           ///< nought: nothing to take back
            std::int64_t tick = -1;
            std::string list, cue;              ///< the list it moved, the standby it fired
            bool finishedBefore = false;
            std::int64_t lastGoTickBefore = -1;
            bool escapedAfter = false;          ///< Esc or double Esc since
            bool firedAfter = false;            ///< a fire, a trigger or a pad of its bank since
            std::vector<std::string> made;
            std::vector<std::string> broughtUp; ///< beside the cue it was for, by a load to time
            std::vector<PlannedRun> loadedRuns; ///< and that load's rows, and its trims
            std::vector<PlannedTrim> loadedTrims;
            std::int64_t loadedTicks = 0;       ///< and how far into its cue it was: as long before this GO as the cue reads as fired
            std::vector<std::string> touched;   ///< older manual groups it reached (§24, HE)
            std::optional<DohMark> markBefore;  ///< the list's mark as this GO found it

            /*  The entries of the mark this GO filed - marked cue, cues - so
                `endGo` can undo a filing no run of the marked cue took. */
            std::map<std::string, std::vector<std::string>> filed;

            /*  What it adopted, as it was (D2). */
            std::vector<Adoption> adoptions;

            /*  What its enable and disable cues switched, each cue's mark as
                this GO found it - `file`, `on` or `off` - the first switch of a
                cue only, so a Doh! puts back the overrides as they were before the GO
                (namespace draft §27, PS). */
            std::vector<std::pair<std::string, std::string>> overridesBefore;
        };

        /*  The cues a corrected GO sends nothing of, by its serial. */
        struct LeftSends
        {
            std::string list;
            std::set<std::string> cues;
        };

        /*  ONE RUN MADE, AND STAMPED: which GO it is, whether it is the
            horizon's, whether an older act made it because of the GO, and
            whether it sends nothing a device's operator was left with. Every
            road that makes a run in a handler comes through here. */
        void createRun (const std::string& id, const std::string& cueId, const std::string& kind,
                        const std::string& parentRun);

        /*  A RUN A GO ADOPTS, WITH EVERYTHING UNDER IT: a prepared block, an
            arm it launches, a member it asks for, a run taken under a tagged
            group. */
        void stampSubtree (const std::string& runId, std::uint64_t serial);

        /*  The cue's left entry, consumed by this run once. */
        void claimSendsLeft (Run& run);

        /*  A press that did something on a strip: a pad of the bank the last
            GO armed is that GO being played (§24, GI). */
        void notePlayed (const Run& member);

        /*  Whether a run was ever launched: launch evidence, read from fields
            handlers and records write - never from a hook's. */
        static bool hasLaunchEvidence (const Run& run) noexcept;

        /*  The newest unfinished run of a cue that is neither a preparation nor
            taken back: what decision N asks about, so a GO on a cue whose old
            voice a Doh is fading out starts it again. */
        const Run* liveUntakenRunOf (const std::string& cueId) const;

        /*  Whether anything under a GO's root was heard (§24's one predicate):
            a media or mic run of that GO with `run.started`, or a MIDI run of it
            launched to a port that plays sound. */
        bool heardUnder (const std::string& rootId, std::uint64_t serial) const;

        /*  Whether a group the GO reached is one an older act's reaction to the
            GO comes from (§24, HE). */
        bool isReached (const Run& group) const;
        bool isFooterCueOf (const Run& group, const std::string& cueId) const;

        /*  A run ended here and now, the way the jump's sweep ends one: no
            footer, no post-wait, its voice stopped, its slots and its jobs let
            go. */
        void endHere (const std::string& runId, std::int64_t tick);

        /*  What counts as having left for a device (§24, HQ). */
        bool countsAsSent (const Run& run) const;

        /*  The GO debounce, read for two Doh presses; and the window. */
        bool dohTooSoon (std::int64_t tick) const;
        bool dohTooLate (std::int64_t tick) const;

        /*  The list's row order, read from the document: whether a GO on
            `fired` is past `marked`, and whether a GO on `standby` reaches it. */
        bool isInside (const std::string& cueId, const std::string& ancestorId) const;
        bool reaches (const std::string& standby, const std::string& marked) const;
        bool isPast (const std::string& listId, const std::string& fired, const std::string& marked) const;

        BeatGrid grid;
        BeatClockState clockGiven;      ///< what the audio side last had (§123, BEI)

        double showBpm() const;
        int showBeatsPerBar() const;
        double gridSeconds (std::int64_t tick) const noexcept;
        double tempoNow (std::int64_t tick) const;
        int barNow() const;
        BeatClockState clockState (std::int64_t tick) const;
        double gridBeatAt (std::int64_t tick) const noexcept;
        std::int64_t gridSampleOf (double beat) const noexcept;
        static int quantiseBeatsOf (const std::string& quantise, int beatsPerBar) noexcept;

        /*  A quantised run at its fire: anchors the grid, or lengthens its
            pre-wait to the grid's next boundary and notes the beat. */
        void quantiseLaunch (Run& run, std::int64_t tick);

        /*  The grid anchored by a run that starts at a tick, so many seconds of the room into
            itself; and how many those are for a sound that is not at its top. */
        void anchorGrid (Run& run, std::int64_t tick, double seconds);
        double secondsInto (const Run& run) const;

        /*  The hook's side, each tick: the anchor's sample for an anchor that
            places no launch of its own, a quantised group's start on its beat,
            and the readout. */
        void gridTick (std::int64_t tick);

        std::uint64_t goCount = 0, currentGo = 0;
        GoRecord goRecord;
        std::set<std::uint64_t> takenBackSerials;
        std::int64_t lastDohTick = -1;
        std::string lastDohList;
        std::map<std::string, DohMark> marks;
        std::map<std::uint64_t, LeftSends> leftByGo;

        /*  THE DOH'S OWN PERSISTENT PASS (§24, HN): the step count its `d`
            opened, and the persistent OSC and MIDI cues of devices left to
            their operators, which that pass does not re-assert - nor anything
            at all after an Esc between the GO and the Doh, which a Doh never
            undoes (`persistentAllLeft`). Written by the handler, read by the
            hook. */
        std::uint64_t persistentLeftAt = 0;
        std::set<std::string> persistentLeft;
        bool persistentAllLeft = false;

        /*  HOOK MEMORY: a taken-back run whose voice the standby's preparation
            waits for before it arms the cue again. */
        std::string waitingForVoice;

        /*  THE MARKS, CHANGED THROUGH THESE AND NOTHING ELSE (GN, namespace draft §24.12): the resume
            dropped - its arm at the point revoked, but for the run that spent
            it - and the standby asked to make the cue ready again; a whole mark
            dropped, what was left with devices' operators with it; a mark set,
            the one it replaces dropped first. */
        void dropRoot (std::int64_t tick, const std::string& listId,
                       const std::string& carriedOn = {});
        void dropMark (std::int64_t tick, const std::string& listId);
        void setMark (std::int64_t tick, const std::string& listId, DohMark mark);

        /*  The `list/resume` readout, from the list's mark. */
        void publishResume (const std::string& listId);

        /*  A resume arm of a root: unfinished, `resumes`, no launch evidence,
            under the root's act, or at the top for a root at the top. */
        bool isResumeArm (const Run& run, const DohRoot& root) const;

        /*  The root of a mark on any list that names this cue as a sound to
            carry on, for the arm that makes it ready at its point. */
        const DohRoot* soundRootOf (const std::string& cueId) const;

        /*  The resume fields a run made ready at a root's point is given
            before its arm: no pre-wait, the de-click, the level, the point. */
        void armAtRoot (Run& run, const DohRoot& root, const juce::ValueTree& cue) const;

        /*  WHETHER A PAUSED SOUND STILL HAS SOMETHING TO PLAY AT `at` seconds
            of its file (GM): a slice always does; else, by the length the
            log knows, until half a second of the clock from its end. */
        bool notOver (const juce::ValueTree& cue, int range, double at) const;

        /*  Where the paused run's file had got to, as the handler can count
            it: from its arm's origin at the cue's own speed since it was heard
            (K8's fallback, `armedOrigin`), or the slice it was in. */
        ResumePoint countedPoint (const Run& run, std::int64_t tick) const;

        /*  The root a heard GO leaves for the next GO on its cue, built from
            handler state at the press (namespace draft §24.12); nothing when it cannot be
            carried on - the next GO starts it from its top. */
        std::optional<DohRoot> rootFor (const std::string& rootId, std::uint64_t serial, std::int64_t tick,
                                        const std::vector<std::string>& leftCues, int fadeTicks) const;

        /*  THE UN-ADOPT (namespace draft §24.12): a preparation the GO adopted and nobody heard,
            handed back as it was. */
        void unadopt (Engine& engine, std::int64_t tick, const Adoption& adoption, std::uint64_t serial);

        /*  A run seated or brought back under a running act joins the act's
            job as a member it has launched (namespace draft §24.12). */
        void adoptIntoParentJob (const std::string& groupRun, const std::string& runId);

        const std::map<std::string, double>* handlerDurations() const noexcept
        {
            return haveLoggedDurations ? &loggedDurations : durations;
        }

        std::map<std::string, double> loggedDurations;
        bool haveLoggedDurations = false;

        /*  HANDLER-WRITTEN, HOOK-READ: the runs a Doh paused whose playhead the
            hook reports on the next tick (`go.dohPlayhead`); and that hook. */
        std::vector<std::string> playheadsOwed;
        void noteDohPlayheads (Engine& engine);

        /*  Set for the length of `prepareStandby`: what is made then is the
            horizon's, nobody's GO. */
        bool makingForHorizon = false;

        //======================================================================
        /*  WHAT A GO CHANGED ELSEWHERE, AND HOW DOH! PUTS IT BACK (2026-10-03,
            D3, PRD §3.32, namespace draft §24.13).

            Captured while the GO's record is open, at the moment each change is
            made, keyed on the GO a run answers to (`goOfRun`: what it caused
            before what made it, so an act's footer the GO set off is captured
            with the GO's own). Two kinds, and the replay rule keeps them apart:
            what changes a run, an identifier or the history is HANDLER-EXACT -
            the stops, the flags, the banks it closed, the takes - and what only
            shapes a job, a level or a write a hook makes is HOOK-CONSUMED - the
            desk's values, the levels. The desk is decided in a hook, on the tick
            after the press (`flushDohWrites`); the rest in `go.doh`'s handler. */

        /*  A DESK ADDRESS THE GO WROTE: what it held before the GO's first
            write, what the last one put there as the tree took it, the desk's
            first answer after that write (its echo, which a desk that quantises
            makes different), the cue that wrote it last and its device - and,
            once the Doh has read that cue's setting, whether it is left to its
            operator. Hook-consumed: read by the flush, never by a handler's
            decision. */
        struct DeskBefore
        {
            std::string address, device;
            std::optional<osc::Values> before;
            osc::Values lastWritten;
            std::optional<osc::Values> echo;
            std::string lastWriter;
            bool leftToOperator = false;
        };

        /*  A LEVEL, A SPEED OR A DCA TRIM A FADE OF THE GO MOVED on something
            the GO did not start: the job's key, the run it holds (none for a
            DCA), where it stood before the GO's first fade on it, where the
            GO's last fade on it was actually going (a mic's stop leaves its
            level where it is), the command tick, and the fade that was moving
            it before the GO, if one was. Hook-consumed. */
        struct LevelTouch
        {
            std::string key, heldRun, dca;
            bool movesRate = false;

            /*  Or one of the run's own numbers a fade moved (namespace draft
                §26, PE): its entry, and the domain it travels in. */
            std::string move;
            MoveDomain moveDomain = MoveDomain::linear;

            /*  Or an aux's (namespace draft §93): its identifier, `move` the
                entry - `level` among them. */
            std::string aux;

            /*  Or a picture's (namespace draft §94): the `video` pair a fade on
                a video cue moved - `opacity`, `scale`, `offsetX`, `offsetY`,
                `rotation`, `blur` or `rate` - in the picture side's own units,
                the opacity 0..1. `heldRun` is the video run. */
            std::string picture;

            /*  And the fade that was moving that value when the GO took it over
                (audit 2026-12-26, B11): where it was going, when it would have
                been there, its shape, and whether it stops the picture - that
                stop still comes by itself (BVG). */
            struct PictureMove
            {
                double to = 0.0;
                std::int64_t endsAt = 0;
                FadeShapes shape;
                bool stops = false;
            };

            std::optional<PictureMove> pictureBefore;
            double from = 0.0, goTo = 0.0;
            std::int64_t atTick = 0;
            std::optional<FadeJob> superseded;
            std::optional<std::vector<std::string>> levelTakenIn;       ///< a run's level: whose it was before (C19)
        };

        /*  A STOP THE GO ISSUED on a run not its own: when it lands, counted
            from the command's tick without the launch latency a replay does not
            have; whether a stop was asked of the target before it (by
            `stopAsked`, never `state`); whether it was in its pre-wait and when
            that would have run out; its level. Handler-exact - `jobStopsAt` and
            `levelBefore` excepted, which only shape a job. */
        struct GoStop
        {
            std::string target, source, targetKind;
            std::int64_t goTick = 0, landsAt = 0, jobStopsAt = 0;
            bool wasStopping = false, wasWaiting = false;
            std::int64_t dueTick = 0;
            double levelBefore = 0.0;

            /*  In its post-wait when the stop reached it, its sound over; and
                whether the stop is a fade - a scene's job waits for one before
                it touches a member (K3), so it can still be called off (D3's
                review). Handler state, both. */
            bool wasPostWait = false;
            bool fades = false;

            /*  Whose its level was, and its members' that something outside it had taken
                (audit 2027-01-02, C19). */
            std::optional<std::vector<std::string>> levelTakenIn {};
            std::map<std::string, TakenLevel> members {};
        };

        /*  An advance or a boundary stop the GO asked of a run, as it was. */
        struct FlagBefore
        {
            std::string run;
            bool advanceRequested = false;
            int advanceTo = -1;
            std::string stopAfter;
        };

        /*  A PRESS THE GO MADE ON A SAMPLING CHANNEL'S TAKE: the account before
            and after it, which is all an inverse needs and all that says
            whether the take is still where the GO left it. */
        struct TakeBefore
        {
            std::string channel;
            TakeVerb verb = TakeVerb::record;
            std::string stateBefore, stateAfter;
            int layersBefore = 0, layersAfter = 0;
        };

        /*  THE RECORD'S D3 HALF, with the record's lifetime: opened by
            `beginGo`, spent by the Doh, forgotten by a jump on its list. */
        struct GoChanges
        {
            std::vector<DeskBefore> desk;
            bool deskOverflow = false;
            std::vector<LevelTouch> levels;
            std::vector<GoStop> stops;
            std::vector<FlagBefore> flags;
            std::vector<std::string> closedSamplers;
            std::vector<std::pair<std::string, std::string>> lostStrips;
            std::vector<TakeBefore> takes;

            /*  What it sent that nothing can read back - an OSC event, a write
                to an opaque device: (cue, device), once each. */
            std::vector<std::pair<std::string, std::string>> unputtable;
        };

        GoChanges goChanges;

        /*  Bounded, belt and braces: a scene that runs long after its GO keeps
            capturing until the next GO, and a Doh that late is refused. */
        static constexpr std::size_t changesKept = 256;

        /*  Whether a run answers to the GO the record is open for. */
        bool ofTheOpenGo (const std::string& runId) const;

        /*  THE CAPTURES, each where its change is made: a level, a speed or a
            trim a fade of the GO moved; a stop the GO issued, and the act its
            target sits in reached; a hard stop a transport cue fell back to; an
            advance or a boundary stop asked; a press on a take. */
        void noteLevelTouch (const std::string& key, const std::string& heldRun, const std::string& dca,
                             bool movesRate, double from, double goTo, std::int64_t tick,
                             const std::optional<FadeJob>& superseded);
        void noteGoStop (const GoStop& stop, const std::string& targetParent);
        void noteHardStop (const Run& target, const std::string& source, std::int64_t tick);
        void noteFlag (const Run& target, const std::string& source);
        void noteTake (const std::string& source, const std::string& channel, TakeVerb verb, const Take& before);

        /*  THE DESK'S HALF OF `writeOscNow`: before a write, the echo of the
            GO's last write to the address kept (the write is about to forget
            it) and, for a write of the GO's, what the address held; after it,
            what the GO wrote. */
        void deskBeforeWrite (const OscJob& job, const std::string& address,
                              std::optional<osc::Values>& held, bool& captured);
        void deskAfterWrite (const OscJob& job, const std::string& address,
                             const std::optional<osc::Values>& held,
                             const std::string& mountId, const osc::Values& values);

        /*  A SCENE THE GO STOPPED THAT HAD NOT ENDED AT THE DOH, put back once
            it has (§24.13): handler state - the hook only watches for the end,
            and `go.dohRelaunch` carries the decision. `left` is its OSC and
            MIDI cues left to their operators, read at the Doh. */
        struct PendingRelaunch
        {
            std::string list, groupRun;
            std::int64_t goTick = 0, dohTick = 0;
            double levelBefore = 0.0;
            std::set<std::string> left;
            std::map<std::string, TakenLevel> members;
        };

        std::vector<PendingRelaunch> pendingRelaunches;

        /*  HOOK MEMORY: the scenes whose `go.dohRelaunch` has been submitted. */
        std::set<std::string> relaunchAsked;

        /*  WHAT A HANDLER LEAVES FOR THE FLUSH TO SEND (§24.1: a handler never
            submits): the Doh's desk entries, the values a jump or a relaunch
            wants on the desk, and the report's sentences. Stamped with the tick
            it was filled on - a fill finding an older stamp clears it first, so
            a replay, which never flushes, does not grow it. Hook-consumed. */
        struct DohStash
        {
            std::int64_t tick = -1;
            std::string list;
            std::vector<DeskBefore> desk;
            std::vector<std::pair<std::string, osc::Values>> values;

            /*  THE MIDI STATE A JUMP OR A SEEK WANTS ON ITS PORTS (namespace
                draft §115): sent as a Doh's MIDI rollback is, straight onto the
                port where its `tx` is on. Nothing to compare against - MIDI has
                no read-back - so every one is sent. */
            std::vector<PlannedMidi> midi;

            std::vector<std::string> items;
            bool report = false;

            /*  THE ROLLBACKS A DOH DECIDED (2026-10-03, OV-OX): one per device,
                its kind ("osc" or "midi"), the device and the line - sent by
                the flush before the desk's put-back. */
            struct Rollback
            {
                std::string kind, device, text;
            };

            std::vector<Rollback> rollbacks;

            /*  Filled by a Doh's own press, not only by a relaunch: its report
                REPLACES the readout, an empty one clearing it; a relaunch's alone
                is APPENDED to what the readout holds (D4's review, OJ, OK). */
            bool fromDoh = false;
        };

        DohStash stash;
        DohStash& stashFor (std::int64_t tick);

        /*  HOOK MEMORY: what this tick's give-backs put back on the desk, by
            address - filled by `submitRestores`, whichever hook called it, read
            by the flush, which runs after them. */
        std::map<std::string, osc::Values> restoredThisTick;

        /*  THE HOOK THAT SENDS IT (§24.13), after `armStandby` in `beforeTick`. */
        void flushDohWrites (Engine& engine);

        /*  Set while a put-back makes runs: nobody's GO (GY's rule). */
        bool makingForPutBack = false;

        /*  What a plan's values and MIDI messages leave for the flush: the ones
            a seated run is not about to write itself (`live`). */
        void stashPlanned (std::int64_t tick, const std::vector<PlannedValue>& values,
                           const std::vector<PlannedMidi>& midi, bool everything = false);

        /*  WHAT ONE PUT-BACK HAS IN HAND: the press's tick, the GO's serial and
            list, the panic fade it fades over, the identifiers it may draw, the
            report's sentences so far, and the GO's runs. */
        struct PutBack
        {
            std::int64_t tick = 0;
            std::uint64_t serial = 0;
            std::string list;
            int fadeTicks = 0;
            double fadeSeconds = 0.0;
            NameDraw nextId;
            std::vector<std::string> items;
            std::set<std::string> goRuns;
        };

        void putBackLevels (PutBack& back, const GoChanges& changes);

        /*  One picture's value a GO's fade moved, put back by a fade of Doh!'s
            own - or left, and said, when another hand has it (§94). */
        void putBackPicture (PutBack& back, const LevelTouch& touch);
        void putBackStops (Engine& engine, PutBack& back, const GoChanges& changes);
        void putBackFlagsBanksTakes (Engine& engine, PutBack& back, const GoChanges& changes);

        /*  A CUE THE GO STOPPED, MADE AGAIN WHERE IT WOULD BE NOW: a sound at
            the second it would have reached, fading in over the panic fade; a
            cue it stopped in its pre-wait with the rest of that wait; a timed
            scene at its second, its values re-sent where its cues take back.
            Answers whether anything was made. */
        bool relaunchStopped (Engine& engine, PutBack& back, const GoStop& stop,
                              const std::optional<FadeJob>& before);
        bool relaunchScene (Engine& engine, PutBack& back, const std::string& groupRun,
                            const std::set<std::string>& left, double levelBefore, std::int64_t goTick,
                            const std::map<std::string, TakenLevel>& members);

        /*  WHERE A RELAUNCH SITS: at the top of its list, or under running acts
            a person runs (D3's review, OC). Fills the acts above it, outermost
            first, each cue's run, and the nearest; answers whether it may sit
            there at all. */
        bool underActsAPersonRuns (const std::string& parentRun, std::vector<std::string>& above,
                                   std::map<std::string, std::string>& runFor, std::string& act) const;

        /*  A SAMPLER BANK ARMED AGAIN BY A PUT-BACK, nobody's GO: its header
            passed over (OD), the strips it had lost before the GO still lost,
            under `parent` while that runs. It closes no other bank - one that
            lived beside it before the GO lives beside it again. Answers its
            identifier, drawn whether or not the cue is still there. */
        std::string armBankAgain (Engine& engine, PutBack& back, const std::string& bankCue,
                                  const std::string& parent, const std::vector<std::string>& lostStrips);

        /*  A CLIP A BANK HELD WHEN THE GO STOPPED IT (namespace draft §77),
            copied before anything is made - making a run can move the table:
            its strip and its hand, its trim and its level, and where it would
            be now. */
        struct StoppedClip
        {
            std::string cue, strip, heldBy;
            bool held = false;
            double trim = 0.0, levelDb = 0.0;
            ResumePoint point;
            std::optional<FadeSegment> carryOn;
        };

        /*  A clip's copy, at the level it would come back to; where it would be
            at `tick`, counted from its own start. */
        StoppedClip stoppedClipOf (const Run& clip, std::int64_t tick, double levelDb) const;

        /*  WHERE A STOPPED CUE'S LEVEL WOULD BE AT `tick`: the fade moving it
            before the GO carried on, the rest of that fade in `rest`; else
            where it was. */
        double levelWouldBe (const GoStop& stop, const std::optional<FadeJob>& before, std::int64_t tick,
                             std::optional<FadeSegment>& rest) const;

        /*  A BANK THE GO'S STOP CUE DISARMED, armed again, and each clip its
            stop ended while it sounded back on its strip where it would be now
            (namespace draft §77). */
        bool relaunchBank (Engine& engine, PutBack& back, const std::string& bankRun,
                           double levelBefore, std::int64_t goTick);

        /*  A CLIP OF A BANK STILL ARMED that the GO's stop cue stopped on its
            own, back on its strip where it would be now (§77). */
        bool relaunchMember (Engine& engine, PutBack& back, const GoStop& stop,
                             const std::optional<FadeJob>& before);

        /*  Whether a stopped clip comes back: not if it would have ended by
            now, nor a hold clip whose hand has let go of its strip since the
            GO. What it says when not. */
        bool clipComesBack (PutBack& back, const StoppedClip& clip, std::int64_t goTick) const;

        /*  The clip made again under `bankRun`, on its strip, launched where it
            would be now and fading in over the panic fade. */
        void relaunchClip (Engine& engine, PutBack& back, const std::string& bankRun, const StoppedClip& clip);

        /*  WHEN A HAND LAST LET GO OF A STRIP, by strip and by origin: the tick
            its release was applied, whether or not anything held the strip then
            - a hold clip a Doh would bring back comes back only if its hand has
            not let go since the GO (§77). Handler state: `strip.release` and a
            release by name write it. Not carried by a follower's seat. */
        std::map<std::pair<std::string, std::string>, std::int64_t> lettingGo;

        /*  The newest live run of a cue other than `except`, as decision N
            would see it: what a relaunch would play beside. */
        const Run* liveOtherRunOf (const std::string& cueId, const std::string& except) const;

        /*  The OSC and MIDI cues under a scene whose setting is leave. */
        std::set<std::string> leftCuesUnder (const std::string& sceneCue) const;

        /*  A cue's name as the operator reads it, and a device's. */
        std::string cueLabel (const std::string& cueId) const;
        std::string deviceLabel (const std::string& kind, const std::string& deviceId) const;
    };

    //==============================================================================
    /*  Adds `go` and `cue.fire`, both bound to `runner`.

        `go` fires the focused list's standby and ADVANCES it (§3.5);
        `cue.fire` fires a named cue and leaves standby alone (§4.11), which is
        what a button on a surface does.
    */
    void registerGoCommands (CommandRegistry& registry, Engine& engine, Runner& runner,
                             doc::ShowDocument& document, Focus& focus);

    /*  THE COMMANDS THAT CAN MOVE A STANDBY LET GO OF THE LOAD IT LEAVES
        (`Runner::forgetLeftLoads`). Called by `registerGoCommands` for those that are
        there by then, and by `wfg replay`, which registers them after it, once they are. */
    void letGoOfLeftLoads (CommandRegistry& registry, Runner& runner);
}

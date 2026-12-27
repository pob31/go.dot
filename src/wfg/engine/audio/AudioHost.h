/* This file is part of Go.dot — https://github.com/pob31/go.dot
 *
 * Copyright (C) 2026 Pierre-Olivier Boulant
 *
 * Go.dot is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. Go.dot is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
 * (LICENSE, at the repository root) for more details.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <wfg/engine/audio/CueMatrix.h>
#include <wfg/engine/audio/DynSettings.h>
#include <wfg/engine/audio/EqSettings.h>
#include <wfg/engine/audio/MixdownSettings.h>
#include <wfg/engine/audio/KeySource.h>
#include <wfg/engine/audio/LoopVoice.h>
#include <wfg/engine/audio/SoundDetector.h>
#include <wfg/engine/audio/TakeWriter.h>
#include <wfg/engine/plugin/PluginScan.h>
#include <wfg/engine/plugin/PluginTable.h>
#include <wfg/engine/plugin/ProxyHost.h>
#include <wfg/engine/plugin/ProxyLane.h>
#include <wfg/engine/clock/SampleClock.h>
#include <wfg/engine/clock/ShowHold.h>
#include <wfg/engine/timecode/LtcDecoder.h>
#include <wfg/engine/timecode/LtcGenerator.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

/*  Tracktion Engine, stood up with no audio hardware, and the sample counter it
    advances.

    THIS HEADER NAMES NO TRACKTION TYPE, and the reason is not tidiness. Two
    traps live in those headers and both are recorded in Console.cpp:
    tracktion_engine.h bare-`#undef`s `__TEXT`, and tracktion_engine_playback.cpp
    `#undef`s and redefines `VERSION` mid-translation-unit. A pimpl keeps both
    inside one .cpp instead of leaking into every test that wants to pump a
    block. It also keeps the compile cost where it is paid once.

    WHY A HOST AT ALL, RATHER THAN CALLING TRACKTION FROM THE ENGINE. Because
    PRD §3.25 inverts the usual arrangement: Go.dot owns time and Tracktion is a
    player it commands. The tick thread owns the model and must never touch a
    Tracktion ValueTree - every one of those writes asserts the message thread -
    so the two live behind a seam from the first line rather than being
    separated later, when there would be call sites to find.

    WHAT THIS CLASS DOES NOT DO YET. It opens no device: the hosted interface is
    driven by whoever calls processBlock(), which in tests is the test and in
    PR 2.7 will be a real audio callback. It generates no Edit. Both arrive in
    their own commits; this one answers the first question, which is whether the
    engine comes up at all in our build without touching the user's machine.
*/
namespace wfg::audio
{
    class CueDyn;
    class CueEq;
    class CueMixdown;
    class Looper;

    /** How the hosted audio interface is opened. No defaults: a rate Go.dot
        chose for itself is a rate nobody chose, which is the same reason
        `wfg serve` refuses to guess one. */
    struct HostSettings
    {
        int sampleRate = 0;
        int blockSize = 0;

        /** Hardware output channels the graph is built to fill. */
        int outputChannels = 0;
        int inputChannels = 0;
    };

    /** One plugin of the show's set, as the document declares it (Phase 9a). */
    struct PluginSpec
    {
        std::string id;
        std::string identifier;
        std::string name;

        /** A preset file, resolved under the bundle, or empty. */
        std::string presetPath;

        /*  ON A SAMPLING CHANNEL (Phase 9c, decision BZ): before the recorder,
            printed into the take, rather than after the player. Ignored on a
            channel with no recorder and on the set's entries. */
        bool beforeRecorder = false;
    };

    /*  ONE RACK CHANNEL, as the document declares it (Phase 9b, namespace
        draft §18.2): a track of its own after the voices, with its own chain.
        Its name is for the words a failure says; its plugins are in the order
        of the chain, each a proxy between the EQ and the output stage. */
    struct RackChannelSpec
    {
        std::string id;
        std::string name;
        std::vector<PluginSpec> plugins;

        /*  THE RECORDER (Phase 9c, namespace draft §19.2): the longest take, in
            seconds - nought for a channel with none - and the passes it keeps
            on top of it. */
        double takeSeconds = 0.0;
        int layers = 4;

        /*  AN AUX (namespace draft §93): a shared channel, whose input is the
            sum of what the tracks send it rather than a live input - one
            channel for a mono aux, two for a stereo one. Its chain, EQ and
            output stage are a rack channel's; its take is always none. */
        bool aux = false;
        int auxWidth = 2;
    };

    /*  What the proxies need from outside the host (Phase 9a, §17.6): the
        table their state is written to, how to launch a child, and who hears
        of a failure. Set before buildEdit; a host with none builds its proxies
        and starts no child, and every entry stays `unloaded`. */
    struct ProxyServices
    {
        plugin::PluginTable* table = nullptr;

        /** Where a child's catalogue report goes (PR 9a.7); may be null. */
        plugin::CatalogueStore* catalogues = nullptr;
        plugin::ProxyLaunch launch;
        std::function<void (const std::string& pluginId, const std::string& problem)> onFailed;
        std::function<void()> onChanged;

        /** A spell of late blocks began or ended (namespace draft §139, BHE): the entry, its count, its words. */
        std::function<void (const std::string& pluginId, std::uint32_t blocks, const std::string& words)> onLate;

        /** A spell of late blocks is over, and where its time went, in one line for the log (namespace draft §148). */
        std::function<void (const std::string& note)> onLateNote {};

        /*  THIS MACHINE'S LIST, for the description each child makes its
            plugin from (2026-09-26): Go.dot's own known.xml as serve holds
            it, asked at every start of a host. Empty in a test rig, which
            then falls back to whatever Tracktion's own list holds. */
        std::function<std::string (const std::string& identifier)> describe;
    };

    /** The shape of the show's audio, read out of the document's <Audio>. */
    struct EditSpec
    {
        /** The polyphony ceiling: N tracks is N simultaneous cues (PRD §3.25). */
        int tracks = 0;

        /** Channels per track, and so the width of a cue's source. */
        int channelsPerTrack = 2;

        /*  HOW WIDE THE PLUGIN PLACES' PLUGINS ARE ASKED TO BE (namespace
            draft 156, BMQ): what the show declares, where the voices above
            were built wider for a file sent to the matrix. Nought is the
            voices' own width, which is every graph before the matrix and
            every one a test builds by hand. */
        int pluginChannels = 0;

        /*  SLOTS PER TRACK, which is how many RANGES of one file a media cue
            can hold (§3.24): every range is a clip in a slot of its own, armed
            looping, and Go.dot places the boundary between them.

            A property of the SHOW, like the track count, fixed when the graph
            is built and never after (§3.25) - because the graph's shape is what
            the node identities are derived from, and changing it under a
            running show is the rebuild nobody can afford. A range added beyond
            this during a show has no slot and is refused until the show is
            reloaded.

            One is the Phase 2 shape and stays the default: a cue with no ranges
            plays as it always has. */
        int slots = 1;

        /*  THE SHOW'S PLUGIN SET, in `plugins/order` (Phase 9a, decision AE):
            one proxy per entry on every voice, between the EQ and the output
            stage, fixed with the graph like everything else here. */
        std::vector<PluginSpec> plugins;

        /*  HOW MANY INSERT PLACES A VOICE CARRIES (namespace draft §133, stage
            4): a cue's inserts fill them in the cue's own order, whichever
            plugins they are. Nought is "as many as the set has entries" - a
            rig put together by hand, which says its plugins and nothing more;
            serve asks for at least four and as many as the show's longest
            chain, eight at most (cue/InsertChain.h). */
        int insertPlaces = 0;

        /*  THE LIVE RACK (Phase 9b, decisions BX and CK): one track per rack
            channel, AFTER the voices and outside their count, each with the
            live input stage at its head and its own chain. */
        std::vector<RackChannelSpec> rack;

        /** The proxies' spin limit; nought means the rule (§17.6). */
        std::int64_t proxyDeadlineMicroseconds = 0;
    };

    /*  Somewhere for a block to go once the graph has produced it.

        The audio thread calls this, once per block, after the graph has run and
        before the sample counter moves. Two uses: a test asserting that a cue
        reached the outputs it named, and PR 2.8's WAV render, which is how CI
        hears anything at all. In a show there is no sink and the blocks go
        straight to the device. */
    struct BlockSink
    {
        virtual ~BlockSink() = default;

        /** The audio thread. Allocating here would break §4.2 for everyone. */
        virtual void blockProduced (const float* const* channels,
                                    int numChannels, int numSamples) noexcept = 0;
    };

    //==============================================================================
    namespace cardsound { struct Region; }

    class AudioHost
    {
    public:
        /*  `storageFolder` is where Tracktion writes its own preferences and
            cache. It is a parameter and not a default because a test that wrote
            into the real application-data directory would leave a trace of
            itself on the machine that ran it, and because two tests running at
            once would then share one. */
        explicit AudioHost (std::string storageFolder);
        ~AudioHost();

        AudioHost (const AudioHost&) = delete;
        AudioHost& operator= (const AudioHost&) = delete;

        /** Brings the engine up and opens the hosted interface. False if the
            settings are unusable or the engine could not be created; `lastError`
            says which. Message thread. */
        bool start (const HostSettings& settings);

        /** Message thread. Safe to call without a matching start. */
        void stop();

        bool isRunning() const noexcept;

        /** Why the last start failed, empty if it did not. */
        const std::string& lastError() const noexcept;

        /*  One block through the graph, advancing the sample counter by exactly
            the block size.

            THE AUDIO THREAD CALLS THIS, from PR 2.7. Today it is called by a
            test, which is what makes a test deterministic: the graph advances
            when the test says so and not when a device interrupt says so.
            Either way it is the only thing that moves the clock. */
        void processBlock();
        void processBlock (const float* const* inputs, int numInputs);

        /*  THE MOMENT THE NEXT BLOCK IS FOR (namespace draft §58, RD.9;
            clock/BlockStamp.h), in nanoseconds of `std::chrono::steady_clock`:
            the device callback's entry, or the hosted pump's deadline. Said by
            the audio thread just before `processBlock`, which stamps the
            block's first sample with it - once, and only for a block it runs.
            A block with nothing said is not stamped: a test driving blocks by
            hand stamps none. The audio thread's; a plain store. */
        void setBlockTime (std::int64_t hostNanos) noexcept;

        /*  WHEN THE DEVICE ASKED FOR THE NEXT BLOCK (namespace draft §139,
            BHB), on the same clock: the callback's entry as it was read, or
            the hosted pump's own reading once it has woken - never a deadline,
            which may already be past. From it the block's plugins are given
            their time: every lane's wait ends a share of the block period
            after this moment at the latest. Said by the audio thread just
            before `processBlock`, for that block only; with nothing said - a
            test driving blocks by hand - each lane has its own cap and no
            more is asked of it. */
        void setBlockEntry (std::int64_t hostNanos) noexcept;

        /** Blocks processed since the last start. Any thread. */
        std::int64_t blocksProcessed() const noexcept;

        /*  Where each block goes after the graph has produced it. Null for none,
            which is what a show uses. Set it with the audio stopped: it is read
            on the audio thread without synchronisation, because a pointer that
            changed mid-block is a question nobody should have to ask. */
        void setBlockSink (BlockSink* sink) noexcept;

        /*  THE SHOW HELD (PRD §3.34; clock/ShowHold.h): the Pause the block
            sources ask before every block, and the de-click this applies to
            what leaves. Not owned - serve's, which outlives every driver it
            makes - and null for none, which is every test that drives blocks
            by hand. Set with the audio stopped, as the sink is. */
        void setHold (ShowHold* hold) noexcept;

        /*  THE AUDIO THREAD, before anything else a block does: whether the
            graph runs. A block source that hears false runs nothing, captures
            nothing and advances nothing - the count stands, held. True when no
            hold was given. */
        bool beginBlock() noexcept;

        /*  The sample counter, for TickThread. It only ever moves forward: the
            type is an AudioClockSource and not a ManualClock precisely so that
            nothing on this path can rewind it. */
        const SampleClock& clock() const noexcept;

        /** The settings the interface was opened with. Zeroed when stopped. */
        const HostSettings& settings() const noexcept;

        /*  How many wave output devices the engine sees, and how wide the first
            one is. Go.dot describes exactly one, spanning the whole rig, so
            these answer 1 and the hardware channel count - and a test that
            reads something else has found the device layout being carved into
            stereo pairs behind our back. */
        int waveOutputDeviceCount() const noexcept;
        int waveOutputDeviceWidth() const noexcept;

        /*  Builds the Edit the show plays through: a fixed set of tracks, each
            with one launcher slot, Go.dot's own output plugin, and a route to
            the one wide device. Message thread, once, at load - PRD §3.25 fixes
            the graph here and nothing after this changes its shape.

            False if the engine is not running or the spec is unusable;
            `lastError` says which. */
        bool buildEdit (const EditSpec& spec);

        /*  HOW MANY VOICES the generated Edit has - the tracks a media cue
            plays on, and so the polyphony ceiling. The rack's tracks come after
            them and are not counted (Phase 9b, decision CK). Zero before an
            Edit is built. */
        int trackCount() const noexcept;

        /** Every track, the voices and then the rack's channels. */
        int allTrackCount() const noexcept;

        /*  The track a rack channel was built as, or -1 for one the graph was
            built without (declared since, until Load now). An aux's too. */
        int rackTrackOf (const std::string& channelId) const noexcept;

        /*  THE AUXES (namespace draft §93). Where an aux's input begins in a
            track's routing: past the rig's outputs, so a coefficient aimed at
            `auxColumnOf (id) + c` is a send into channel c of that aux. -1 for
            an aux the graph was built without, or no aux. Any thread. */
        int auxColumnOf (const std::string& channelId) const noexcept;

        /** How many aux input channels the graph was built with, in all. */
        int auxColumnCount() const noexcept;

        /*  AN AUX'S OWN SOUND AS A KEY (namespace draft §141, SC.3): its row
            of the key bus as the last block left it, `samples` from the
            block's start into `left` and `right`. Answers 2, or nought for an
            id that is no aux of this graph or a row its aux said is silent.
            Between blocks only - for tests; no effect reads it this way. */
        int auxKeyOf (const std::string& channelId, float* left, float* right, int samples) const noexcept;

        /** Whether this track is an aux's. Any thread. */
        bool isAuxTrack (int trackIndex) const noexcept;

        /*  AN AUX'S INPUT (AWA): shut at a double Esc - in a millisecond, its
            level to silence behind its ramp - and opened again at the next GO,
            its EQ cleared and its plugins reset first so nothing of the old
            tail is there. Tick thread; atomics. Nothing on a track that is not
            an aux's. */
        void shutAux (int trackIndex) noexcept;
        void openAux (int trackIndex) noexcept;

        /** Open, or still ramping shut. False for a track that is not an aux's. */
        bool isAuxOpen (int trackIndex) const noexcept;

        /*  A track's sends into the auxes - the matrix its aux tap holds, from
            its channels to every aux input channel, below the level its output
            stage is told. Null for an index no track answers to, and on a graph
            with no aux. */
        CueMatrix* trackAuxMatrix (int trackIndex) noexcept;

        /*  A SAMPLING CHANNEL'S TAKE (Phase 9c, namespace draft §19.2): its
            recorder, which the host keeps beside the Edit so that a rebuilt
            graph - a media arm, Load now, another interface - finds the take it
            had while the channel's shape holds. Null for a channel with no
            recorder or none by that id; by a rack track's index as well, for a
            stop that knows only the track. Shared, and under a lock of its own,
            because the tick thread posts to it while Load now may be setting
            takes aside on the message thread: a take let go of lives on until
            the last press aimed at it has gone. One thread posts to it; the
            host alone prepares it, in buildEdit. */
        std::shared_ptr<Looper> takeOf (const std::string& channelId);
        std::shared_ptr<Looper> takeOfTrack (int trackIndex);

        /*  EVERY SAMPLING CHANNEL'S RECORDER, by its channel's id, as the store
            holds them now - for the take's picture (9c.4), which reads their
            peaks on the window's thread. Copied out under the store's lock. */
        std::vector<std::pair<std::string, std::shared_ptr<const Looper>>> allTakes();

        /*  KEEP (Phase 9c, §19.8): a channel's take queued for the writer
            beside the takes, which makes it a file under `mediaFolder`/takes
            named after `stem`; and what it has finished since the last ask.
            False for a channel with no recorder. Tick thread. */
        bool keepTake (const std::string& channelId, const std::string& stem, const std::string& mediaFolder);
        std::vector<TakeWriter::Done> keptTakes();

        /*  THE RACK CHANNEL'S INPUT STAGE (Phase 9b, namespace draft §18.4):
            which logical input it takes and how many, and its gate - opened at
            a sample of Go.dot's count (-1 for at once) over a ramp of so many
            seconds (a mic cue's fade-in, five milliseconds at the least), and
            shut over one (a stop's fade, or the five milliseconds). Tick
            thread; atomics. Nothing on a voice. */
        void setRackSource (int trackIndex, int firstInput, int width) noexcept;
        void openRackGate (int trackIndex, std::int64_t sample, double rampSeconds = 0.005) noexcept;
        void shutRackGate (int trackIndex, double rampSeconds = 0.005) noexcept;

        /*  A KILL (namespace draft §18.5, decision CN): the input shut in a
            millisecond, the output stage's level to silence behind its own
            ramp, the channel's EQ cleared and its plugins reset so that the
            next cue does not open onto a tail left inside them - and no
            ring-out: the channel is free at once. Tick thread. */
        void killRack (int trackIndex) noexcept;

        /*  A VOICE'S KILL (2026-10-01, namespace draft §23.6): every slot
            stopped at the next block, the output stage taken to silence behind
            its one-tick ramp, the EQ's delay lines cleared and - on a voice
            still heard - every insert reset before its next block, so what a
            delay or a reverb on the voice was still holding is not heard after
            a double Esc or the pane's kill, where a stop lets it ring.

            THE LEVEL GOES TOO, and it is not belt and braces. The clip's own
            stop is a ten-sample fade, and it reaches the EQ and the inserts
            after their reset, which seeds a little tail again; and an AU or an
            LV2 plugin is not reset at all, since JUCE's reset does nothing for
            either. Silence at the output stage is what makes the voice silent
            one tick later whatever its chain holds.

            NO INSERT RESET ON A VOICE ALREADY SILENT (GE): one a double Esc's
            sweep took to silence a tick before, or a fade to nothing. Nothing
            of its inserts can be heard, and a scene's worth of resets at once
            is the burst that fails a plugin every voice shares; its next arm
            resets them.

            NOT A BYPASS. Every insert stays switched as the cue left it, and
            the next arm puts the level back and resets again. Tick thread;
            atomics. False for a rack channel's track, which is killRack's,
            and for an index no voice answers to. */
        bool killTrack (int trackIndex) noexcept;

        /*  A DOUBLE ESC'S SWEEP (PRD §4.4: it "kills all internal processing
            including live effects"; namespace draft §23.6), once a press, over
            every track the graph was built with, a run's or nobody's:

            - EVERY VOICE TAKEN TO SILENCE behind its one-tick ramp: the tail
              of a cue that has already ended goes with the rest, inserts and
              all, and so does a voice no run owns, which nothing else would
              reach.
            - EVERY EQ CLEARED on a track that is not sounding, and EVERY INSERT
              RESET on a rack channel that is not - a voice's inserts are left
              to its silence and its next arm (GE), since one child resets a
              plugin's lanes on every voice in a row and a burst of them fails
              it. A track that is sounding - a clip playing, a gate open - is
              left to its own kill a tick later, which empties it under the
              silence this has begun: emptied now, under the sound, it would
              click.
            - NOTHING AT ALL on the tracks in `ready`, which the press leaves
              armed for the next GO (§23.3). Nothing arms them again before it
              launches them, so the level their arm set is the only one they
              will have.

            A rack channel's level is left as it is: a sounding mic cue is
            killRack's, and a channel no cue holds is armed by none. Tick
            thread; atomics. */
        void resetEffects (const std::vector<int>& ready) noexcept;

        /** Whether this track is a rack channel's rather than a voice. Any thread. */
        bool isRackTrack (int trackIndex) const noexcept;

        /*  A PAD ON THE LIVE TAKE (namespace draft §105, AZR): the voice given
            a sampling channel's take to play from `inSeconds` to `outSeconds`
            of it, so many passes (nought for ever) - in place of its clips,
            until the next file is armed on it. Message thread, the voice
            silent; false when the channel has no take set aside tonight. */
        bool setTrackTake (int trackIndex, const std::string& channelId,
                           double inSeconds, double outSeconds, int loops);

        /*  Whether the voice plays a take now; and its launch, stop (-1 for the
            next block) and kill, at samples of Go.dot's count. Tick thread;
            atomics. */
        bool isTakeTrack (int trackIndex) const noexcept;
        bool launchTrackTake (int trackIndex, std::int64_t sample) noexcept;
        bool stopTrackTake (int trackIndex, std::int64_t sample) noexcept;

        /*  Whether a rack channel's gate lets anything through - open, or still
            ramping shut. False for a voice. Any thread. */
        bool isRackPassing (int trackIndex) const noexcept;

        /*  WHETHER A RACK CHANNEL STILL SOUNDS: its gate passing, or - after a
            shut that was not a kill - its plugins still ringing, until what
            reaches the output stage has been quiet for a quarter of a second
            or ten seconds have passed since the shut (decision CG). What a mic
            run's `isPlaying` is, so a stopped cue ends when its tail has, and
            the channel frees then. Tick thread. */
        bool isRackSounding (int trackIndex) const noexcept;

        static constexpr double rackQuietSeconds = 0.25;
        static constexpr double rackTailCapSeconds = 10.0;

        /** How many channels each of those tracks carries - a cue's input width. */
        int editChannelsPerTrack() const noexcept;

        /*  Builds the playback graph a second time, offline, and asks whether
            every node in it has a unique identifier.

            WHY THIS EXISTS. Tracktion derives a node's id by hash-combining the
            ids of the items it is built from, and that combine barely mixes its
            value argument - this project reported it upstream after observing
            duplicate ids at 24 of 63 track counts, where two nodes on unrelated
            tracks then adopt one another's state across a graph rebuild. It is
            a debug assertion in Tracktion and silent in release.

            So Go.dot checks its own generated Edit rather than trusting either
            the hash or the report. Message thread, at load, on a graph that is
            thrown away. */
        struct NodeIdReport
        {
            /** Every node an id lookup can reach: the outer graph and, inside
                it, every internal node - which is where a launcher slot's node
                lives and nowhere else. */
            int nodes = 0;

            /*  The outer graph alone - what Tracktion's own assertion sees.
                Reported beside `nodes` because the difference between them IS
                the launcher, and a slot count that did not move it would mean
                the extra slots never reached the graph. */
            int outerNodes = 0;

            /*  Nodes carrying id 0 - built from no EditItem, so with no identity
                to collide with. Tracktion's own assertion ignores them, and so
                does `duplicates`. Counted separately because a check that
                ignores most of the graph is not the check it appears to be. */
            int zeroIds = 0;

            /** Non-zero ids that appear more than once. Any is a defect. */
            int duplicates = 0;

            /*  Duplicates whose two nodes are also of the same runtime type -
                the ones that would actually adopt each other's state, since
                the lookup that carries state across a rebuild filters by type
                as well as by id. A duplicate that is not one of these is a
                near miss; one of these is the bug itself. */
            int typedDuplicates = 0;

            bool ok() const noexcept { return duplicates == 0; }
        };

        /** Builds the graph offline and counts what is in it. */
        NodeIdReport inspectNodeIds() const;

        /*  One region of one file, which is what §3.24 calls a range and what
            the graph calls a slot.

            A VALUE WITH NO DOCUMENT IN IT, like ArmRequest and for the same
            reason: it crosses from the tick thread to the message thread, and a
            reference into a tree the tick thread may edit meanwhile is the bug
            that gets found on a show night. */
        struct RangeSpec
        {
            double in = 0.0;
            double out = 0.0;

            /** Passes before playback moves on. Zero is for ever. */
            int loops = 1;

            /*  RUNS TO THE END of the file, to the sample (namespace draft §99):
                `out` is then only what the show thought the length was. */
            bool toEnd = false;
        };

        /*  WHY AN ARM WAS REFUSED (namespace draft §99, AXU), so the run says
            the cause rather than "missing" for all of them: the file is not
            there; it is there and is not audio; a range or a start offset
            begins at or past its end, or a range ends before it begins; more
            ranges than the graph has slots; anything else - no graph. */
        enum class ArmRefusal { none, missing, notAudio, outside, noSlot, other };

        /*  Points a track's resident clip at a media file. This is the seed of
            what PR 2.3 will call arming a cue: the clip stays, its source
            changes. Message thread, and it costs one graph rebuild - `source`
            is on Tracktion's restart list, which the plan budgets for.

            The slot is which of the track's launcher slots to point, which is
            which RANGE of the cue this is. Slot nought is the whole file, and
            is what a cue with no ranges plays.

            `stretch` is the cue's `rateMode` (namespace draft §22.2): false
            resamples, so a speed moves the pitch with it; true time-stretches,
            so a speed leaves the pitch where it was. Only a speed other than
            one tells them apart.

            False if the index or the file is no good. */
        bool setTrackSource (int trackIndex, int slot, const std::string& mediaFile,
                             bool stretch = false);

        /*  Arms a whole cue: its file into as many slots as it has ranges, each
            clip LOOPING its own region, and every slot past them put back on
            the silent placeholder so the last cue's ranges cannot linger.

            EVERY RANGE CLIP IS ARMED LOOPING, and that is the mechanism rather
            than a setting. A launcher slot captures a stop duration when the
            graph is built - the clip's length in beats for a clip that does not
            loop, nothing at all for one that does - and it queues that stop
            every block, ahead of the wrap. So a clip armed looping plays its
            section for ever inside WaveNodeRealTime with no click suppressor at
            the boundary, and a clip armed not-looping cannot be made to loop
            afterwards, because the queued stop pre-empts the wrap.

            Go.dot then places every boundary itself, as a stop on the live slot
            and a play on the next, both at a sample it computed. Which is why
            the clips loop for ever and Go.dot decides when they do not.

            An empty range list is the Phase 2 shape: the whole file in slot
            nought, not looping. More ranges than the graph has slots is a
            refusal - `false`, with `lastError` saying so - because the slot
            count is fixed when the graph is built (§3.25).

            `startOffset` is how far into the file the cue begins, in seconds,
            and it applies ONLY to that empty-range shape: the document refuses
            an offset beside a range list, because a cue with ranges plays its
            ranges and the offset belongs in the first one's `in`. An offset at
            or past the end of the file is a refusal, asked here for the reason
            a range's bounds are - this is where the file is finally open.

            `stretch` is the cue's mode, as for setTrackSource, and every slot
            of the cue takes it.

            `sliceOffset` is how far into its loop the clip of slot `startSlot`
            starts, in seconds (2026-10-02, K8's review): a bed Esc paused
            inside a looping slice carries on at the same point of the loop. The
            clip's own offset, which inside a loop is read from the loop's start
            and wraps with it. Nought - every arm but a resume's - leaves every
            slot launching at its in-point, as before.

            Message thread. One rebuild for the lot, rather than one per range. */
        bool setTrackRanges (int trackIndex, const std::string& mediaFile,
                             const std::vector<RangeSpec>& ranges,
                             double startOffset = 0.0, bool stretch = false,
                             int startSlot = 0, double sliceOffset = 0.0);

        /*  What the last `setTrackRanges` that refused refused for, the first
            cause it met; `none` after one that armed. `lastError` says it in a
            sentence. A RANGE THAT ENDS PAST THE END IS NO REFUSAL: it plays to
            the end of the file and no further (§99, AXR). */
        ArmRefusal lastArmRefusal() const noexcept;

        /*  A CUE'S SPEED, PLACED AHEAD (namespace draft §22.4): from the last
            breakpoint the voice holds, its speed moves in a straight line to
            `rate` at `atSample` - a speed of one being the file's own. Two calls
            at one sample make a step. The tick thread places each change a
            launch horizon ahead, as it places a launch, and the audio thread
            reads the voice's breakpoints every block, so what a block plays is
            decided before it plays.

            Every launched slot of the track follows it: a cue's ranges are one
            voice with one speed. A voice nobody moves is at one, and a cue at
            one plays exactly as it did before there was a speed.

            Tick thread, lock-free. False when the track has no voice, the rate
            is below nought, or the queue is full. */
        bool placeTrackRate (int trackIndex, std::int64_t atSample, double rate) noexcept;

        /*  THAT GO.DOT ENDS THIS TRACK'S CLIPS ITSELF (namespace draft §41): a
            clip that has played backwards. Cleared at the next arm. */
        void setTrackEndsOutside (int trackIndex, bool outside) noexcept;

        /*  AN OUTPUT'S GAIN (namespace draft §38): `gainDb` on the logical
            output channels `firstChannel` to `firstChannel + width - 1`, applied
            after the graph has mixed every cue and send onto them and before
            the block leaves for the interface. -120 dB and below is silence.
            The audio thread ramps to it over 20 ms, so a fader moved or a trim
            typed is never a click.

            Tick thread, lock-free: a relaxed store a channel. Channels the
            interface was not opened with are passed over. */
        void setOutputGainDb (int firstChannel, int width, double gainDb) noexcept;

        /*  THE SOUND A DECKLINK CARD EMBEDS (namespace draft §71, APJ): the
            ring each block's logical outputs are copied into, after their
            trim, DCA and LTC, for the renderer to put on a card; null for
            none. Any thread, one store; the region must outlive every block
            after it is set - Console's, made before any driver. */
        void setCardSound (cardsound::Region* region) noexcept;

        /*  How many of a track's breakpoints arrived after the moment they were
            for had played, and were placed at the block instead - the horizon
            exists so that this stays nought. Any thread. */
        std::uint32_t trackRateLateCount (int trackIndex) const noexcept;

        /*  LTC, DRAWN ON THE AUDIO THREAD (namespace draft §59, TC.3): a start,
            a stop or a cut for the generator, which applies it on its sample -
            LtcGenerator.h says exactly how. Tick thread, lock-free: a queue of
            thirty-two one way, drained every block. False when the host is not
            running or the queue is full, so nothing would play it. */
        bool postTimecode (const timecode::LtcGenerator::Command& command) noexcept;

        /*  WHERE LTC PLAYS AND HOW LOUD (AHH, AHI): a logical output channel,
            -1 for none, and the code's peak in dBFS, -120 and below silence.
            The code replaces whatever that channel carries, after the output's
            trim and DCA. Any thread: two relaxed stores. */
        void setTimecodeOutput (int channel, double levelDb) noexcept;

        /*  Readouts, any thread: the starts, stops and cuts that reached the
            audio side after their sample (`sync/ltcLate`); the program the line
            is drawing, nought for none; and how many times the generator has
            been prepared - at every start and stop of the host, so a change is
            an audio restart, which ends every timecode run (AHU). */
        std::uint32_t timecodeLate() const noexcept;
        std::uint64_t timecodeProgram() const noexcept;
        std::uint64_t timecodeGeneration() const noexcept;

        /*  LTC COMING IN (namespace draft §60, TG.3; AIM): the logical input
            the code is read on, -1 for none. The audio thread reads it once a
            block, right after the input tap is filled, and decodes that
            channel of the tap - LtcDecoder.h says how; nothing is decoded on
            -1 or on an input the interface was not opened with, and an input
            changed starts the reading again. Any thread: one relaxed store. */
        void setTimecodeInput (int channel) noexcept;

        /*  THE FRAMES READ SINCE THE LAST TAKE, oldest first, and the `lost`
            the code's silence owes, into `heard` - cleared first, and the
            caller's: reserved once, so the tick thread allocates nothing here
            in a show's steady state. Each carries the sample its bit 0 began
            on in Go.dot's count, and the generation it was read under. Tick
            thread: a queue of sixty-four one way. */
        void takeHeardLtc (std::vector<timecode::LtcHeard>& heard);

        /*  Readouts, any thread: the frames dropped because the queue above
            was full, never reset; and how many times the decoder has been
            prepared - at every start and stop of the host, as the generator
            is, so a change is an audio restart. */
        std::uint32_t ltcInDropped() const noexcept;
        std::uint64_t ltcInGeneration() const noexcept;

        /*  A SLOT'S LOOP POINTS MOVED WHILE IT PLAYS (namespace draft §33): from
            the segment's reader position on, the slot's clip reads the file
            from `fileAt` and loops the new in and out, with no rebuild - its
            own loop range is on Tracktion's restart list, so it is never
            written. Returns the move's generation, or nought when the track or
            slot does not exist. Tick thread; every arm of the track clears its
            slots' moves.

            And what the slot's reader did with a move it met late - after it
            had read past the segment's start - which the Runner reads to put
            its clock where the sound is. Any thread. */
        std::uint64_t placeTrackLoop (int trackIndex, int slotIndex, const LoopVoice::Segment& segment);
        std::optional<LoopVoice::Adoption> trackLoopAdoption (int trackIndex, int slotIndex) const noexcept;

        /*  The fastest a time-stretched cue can play at this graph's rate:
            the stretcher takes 256 x speed frames a chunk, into a buffer as
            long as its latency, so the limit is that latency over 256 - about
            28 at 48 kHz, but under twenty below about 34 kHz. The Runner holds
            a stretched cue's speed to it, so both clocks agree. Nought before
            a graph. Any thread. */
        double stretchSpeedLimit() const noexcept;

        /*  HOW FAR AHEAD OF WHAT IS HEARD a time-stretched voice at `speed`
            reads its file, in samples heard: the stretcher's latency, and up to
            a chunk it has made and not yet played. A move on its slot's reader
            placed nearer than this is met only after the reader has read past
            it, and lands that much late (namespace draft §60, TG.11's faults).
            Nought before a graph. Any thread. */
        double stretchLeadSamples (double speed) const noexcept;

        /** How many slots every track was built with: the show's widest cue. */
        int slotCount() const noexcept;

        /*  Waits until the track's source is mapped into the audio file cache,
            pumping blocks while it waits. False if it never became ready.

            A wave clip is silent until the cache holds a mapped Reader for its
            file, and the cache only maps a file while something holds one - so
            this is not a sleep, it is a sleep with the graph running. Firing a
            cue before this returns plays silence for as long as the disk takes,
            with the run reporting itself as playing throughout. PR 2.3's arm
            calls it from standby.

            Message thread: it sleeps, so it is never on the GO path. */
        bool waitForTrackSourceReady (int trackIndex, int timeoutMilliseconds);

        /*  Whether the cache holds a mapped reader for the track's source - the
            same question waitForTrackSourceReady waits on, ASKED rather than
            waited on.

            It exists because the waiting version pumps blocks itself, which is
            right when nothing else is pumping and a data race when something
            is. A show has a pump thread, so the arm asks once a tick and gets
            on with the tick. Any thread. */
        bool isTrackSourceReady (int trackIndex) const;

        /*  Whether a slot's clip will play through a time-stretcher, asked
            with the predicate Tracktion builds the graph with. False for a cue
            in varispeed however many stretchers are compiled in: that is what
            patch 0001 and the engine behaviour are for (namespace draft
            §22.3), and a test that asks this is how a build that lost either
            finds out. False for a slot with no clip.

            Message thread: it reads Tracktion's model. */
        bool isTrackStretched (int trackIndex, int slot = 0) const;

        /*  Points a track's output stage at a set of destinations: absolute
            hardware channels and their gains, plus the cue's level in dB.

            Clears the whole matrix first, because a voice is reused - whatever
            the previous cue on it was routed to would otherwise still be there,
            and a cue would play out of a speaker belonging to the one before
            it. Snapped rather than slewed: an arm happens while the voice is
            silent, and sliding up from the last cue's coefficients would be a
            fade nobody asked for at the wrong moment.

            The triples are {input, output, gain}. A plain array rather than a
            named struct because this header names no type from the cue layer
            and the cue layer names none from here. */
        void setTrackRouting (int trackIndex, double levelDb,
                              const std::vector<std::array<double, 3>>& coefficients);

        /*  Starts a track's clip as soon as the next block, unquantised.

            A DIAGNOSTIC, not the GO path. It reaches the clip - which costs two
            heap allocations - and it places no instant, so where the sound
            starts depends on which block happened to be next. M1 uses it
            because M1 asks where a cue goes and not when.

            Message thread. GO uses launchTrackAt. */
        bool launchTrack (int trackIndex, int slot = 0);

        //======================================================================
        /*  THE GO PATH. Everything below is callable from the tick thread while
            a show is running: it allocates nothing, takes no lock the audio
            thread can block on, and touches no Tracktion ValueTree.

            What makes that possible is that buildEdit resolved the launch
            handles once, on the message thread, and cached them. Reaching a
            clip costs two heap allocations every time - getAudioTracks does an
            unconditional ensureStorageAllocated, and getClipSlots returns an
            array by value - which is fine in a diagnostic and not fine at
            50 Hz on the thread that owns the model. */

        /*  Turns one of Go.dot's own future sample positions into the beat to
            launch at.

            NOT A CONVERSION GO.DOT DERIVED. The offset between Go.dot's sample
            counter and Tracktion's beat axis is MEASURED once per block, in the
            callback, where the two numbers describe the same instant - see the
            note on the anchor in AudioHost.cpp. Any thread; meaningless before
            the first block has gone through, and anchoredAtSample says so. */
        double beatsAtSample (std::int64_t sample) const noexcept;

        /** The sample the anchor was last taken at. Zero before the first block. */
        std::int64_t anchoredAtSample() const noexcept;

        /*  Tracktion's own sample counter minus Go.dot's - one block in a
            healthy run. Published rather than asserted because a CHANGE in it
            means Tracktion skipped blocks (a suspended device, a CPU-overload
            mute, a resync), and that is the number to look at when a show has
            drifted and nobody knows why. */
        std::int64_t referenceSkewSamples() const noexcept;

        /*  Queues a track's clip to start at a beat. Tick thread.

            A BEAT THAT HAS ALREADY PASSED DOES NOT SIMPLY START LATE. Tracktion
            plays one block from the head of the file and only then jumps
            forward by the lateness, so the cue is late AND has a hole in it -
            verified in tracktion_LaunchHandle.cpp, where the block being
            rendered takes the block's own start while the state stored for the
            blocks after it is back-dated. That is why the launch instant is
            placed well ahead rather than as soon as possible, and why lateness
            is counted rather than tolerated.

            False when there is no such track, slot or graph. */
        bool launchTrackAt (int trackIndex, int slot, double monotonicBeat) noexcept;

        /*  Stops a track's clip at a beat, or at the next block when none is
            given. Tick thread.

            BEST EFFORT WHEN THE CLIP HAS NOT STARTED YET, and a caller has to
            know it: cancelling a queued launch reads Tracktion's queue through
            a try-lock that answers "nothing queued" when the audio thread
            happens to hold it, which is indistinguishable from there really
            being nothing. So a cancel can silently not happen. Go.dot keeps its
            own record of what it launched and confirms on the next tick rather
            than trusting the answer. */
        bool stopTrackAt (int trackIndex, int slot, double monotonicBeat) noexcept;

        /*  Stops EVERY slot of the track, at the next block. What a stop cue
            means: the cue stops, and which of its ranges happened to be
            sounding is not something the caller should have to know. Its EQ
            and its inserts are left to ring out; a kill is killTrack. */
        bool stopTrack (int trackIndex) noexcept;

        /*  What a track's launch handle says right now, as a plain value.

            Tick thread, and safe: an atomic acquire load plus a seqlock read,
            both wait-free absent a concurrent write. It names no Tracktion type,
            so the vendor-free surface stays vendor-free. */
        struct TrackPlayState
        {
            bool valid = false;      ///< false when there is no such track
            bool playing = false;

            /** Beats played since it started. Zero when it is not playing. */
            double playedBeats = 0.0;
        };

        TrackPlayState trackPlayState (int trackIndex, int slot = 0) const noexcept;

        /*  Whether a track's clip is playing, and how long its source is. PR 2.3
            needs the first to notice a cue has finished; both are here now
            because a silent output has several possible causes and guessing
            between them is not a diagnosis. */
        /*  ANY SLOT, because the question is whether the CUE is sounding and
            a ranged cue sounds out of whichever slot its current range is in.
            The slot-wise question is trackPlayState, which the range job asks
            because it is the one caller that knows which range it is on. */
        bool isTrackPlaying (int trackIndex) const;
        double trackSourceLengthSeconds (int trackIndex, int slot = 0) const;

        /*  How many slots hold a resident clip. Should equal the track count
            times the slot count: a slot with no clip means no launcher node for
            it, and an empty FIRST slot takes the track's whole output stage out
            of the playback graph with it, silently. */
        int residentClipCount() const;

        /*  A track's output stage - its level and routing coefficients. This is
            what a media cue writes when it is armed, and what a fade writes at
            50 Hz. Null for an index no track answers to. */
        CueMatrix* trackMatrix (int trackIndex) noexcept;

        /*  A track's EQ stage, sitting before its output stage: what a media
            cue's twenty-three eq rows write (Phase 9a). Null for an index no
            track answers to. */
        CueEq* trackEq (int trackIndex) noexcept;

        /*  The tick thread, on an edit to a sounding cue: atomics, one
            relaxed store per number that changed. */
        void setTrackEq (int trackIndex, const EqSettings& settings) noexcept;

        /*  An arm: the cue's settings put in place and the delay lines
            cleared at the next block, while the voice is silent. Message
            thread, beside setTrackRouting. */
        void snapTrackEq (int trackIndex, const EqSettings& settings) noexcept;

        /*  A VOICE'S MIXDOWN (namespace draft 156, BMM): the stage at its
            head that sums a file wider than two to one channel or two. Null
            for a track that is not a voice. `set` glides to the grid, for a
            cue that is sounding; `snap` begins the next block at it, for an
            arm; a width of nought switches it off, which is every cue that
            is not a multichannel cue mixed down. And how many channels the
            head of the voice has been handed at most, which a test asks. */
        CueMixdown* trackMixdown (int trackIndex) noexcept;
        void setTrackMixdown (int trackIndex, const MixdownSettings& settings) noexcept;
        void snapTrackMixdown (int trackIndex, const MixdownSettings& settings) noexcept;
        int trackHeadChannelsSeen (int trackIndex) const noexcept;

        /*  A track's dynamics stage of Go.dot's own (namespace draft §141),
            after its EQ: what a cue's dyn* rows write, as the EQ's. Null for
            an index no track answers to. Set on an edit, snapped (set and
            cleared) at an arm; its key a word, as an insert's. */
        CueDyn* trackDyn (int trackIndex) noexcept;
        void setTrackDyn (int trackIndex, const DynSettings& settings) noexcept;
        void snapTrackDyn (int trackIndex, const DynSettings& settings) noexcept;
        void setTrackDynKey (int trackIndex, const KeySource& key) noexcept;

        /** The deepest reduction its last block applied, in dB, nought or below. Any thread. */
        float trackDynReduction (int trackIndex) const noexcept;

        //======================================================================
        /*  THE SANDBOX (Phase 9a, §17.6). One proxy per set entry on every
            voice, one child process per entry; the host owns both, because
            the lanes live in the Edit and the children must be gone before
            it is. */

        /** Before buildEdit. */
        void setProxyServices (ProxyServices services);

        /** How many entries the graph was built with. */
        int proxyCount() const noexcept;

        /*  A host by its place in the list, or null past the end: the set's
            first, one for each distinct plugin and preset among its entries
            (namespace draft §133, stage 3), then the rack's, then whatever
            more copies were made since, in the order they were. */
        plugin::ProxyHost* proxy (int index) noexcept;

        /*  The host an entry of the set is played through - its plugin's
            first - or null. By the entry's id; by a number, the entry the
            graph was BUILT with at that place in the set. */
        plugin::ProxyHost* proxyOfEntry (const std::string& pluginId) noexcept;
        plugin::ProxyHost* proxyOfSlot (int slot) noexcept;

        /*  THE POOL, counted (namespace draft §133, stage 3), for the console's
            line and the tests: how many copies of that entry's plugin there
            are in all, and how many of them a voice holds now. Message thread. */
        int pooledCopies (const std::string& pluginId) const noexcept;
        int pooledCopiesLent (const std::string& pluginId) const noexcept;
        int pooledCopies (int slot) const noexcept;
        int pooledCopiesLent (int slot) const noexcept;

        /** How many insert places each voice was built with. */
        int insertPlaces() const noexcept;

        /*  THE PLUGINS THE SHOW PLAYS THROUGH NOW (namespace draft §133,
            stage 4): every entry of the set, in the order a copy should be
            ready. One that is a plugin the pool has no child for gets one,
            started at once and loading in the background - no graph is
            rebuilt for a plugin added on a cue; one that is a plugin it has
            is one more entry that child stands for; one no longer listed is
            forgotten, its child left for the next build. Message thread.
            Nothing without a graph that has voices. */
        void prepareInserts (const std::vector<PluginSpec>& entries);

        /** A voice's lane for an entry, or null. Any thread. */
        plugin::ProxyLane* proxyLane (int trackIndex, int slot) noexcept;

        /*  A VOICE'S INSERT PLACE RE-POINTED (namespace draft §133, stage 2):
            which lane that place plays through - the voice's own for that
            slot (`proxyLane`), a pooled copy's, or null for nothing there.
            Message thread, while audio runs or not. The answer is the fence's
            stamp: the lane that was there may be in use for the block in
            flight, and is free - to lend elsewhere, to stop its child - once
            `insertFencePassed` says so. A track or slot that is not a voice's
            changes nothing; the stamp is good all the same. */
        std::uint64_t setTrackInsertTarget (int trackIndex, int slot, plugin::ProxyLane* lane) noexcept;

        /** What that place plays through now, or null: none, or no such place. */
        plugin::ProxyLane* trackInsertTarget (int trackIndex, int slot) const noexcept;

        /** Whether every block that could have read the place's old lane has ended. */
        bool insertFencePassed (std::uint64_t stamp) const noexcept;

        /*  The tick thread, on an edit to a sounding cue: the cue's switch
            for one entry, and one value. Atomics, nothing else. */
        void setTrackFxEnabled (int trackIndex, int slot, bool enabled) noexcept;
        void setTrackFxParameter (int trackIndex, int slot, int parameter, float normalised) noexcept;

        /*  THE BEAT CLOCK (namespace draft §123, BEI), from the tick thread
            when it moves: taken whole by the audio thread at each block's start
            and put in every plugin's region for its playhead. */
        void setBeatClock (const cue::BeatClockState& state) noexcept;

        /*  How wide the cue is at one insert (2026-09-26): the channels it
            sends and how many come back. Any thread; atomics on the lane. */
        void setTrackFxShape (int trackIndex, int slot, int feed, int back) noexcept;

        /*  WHAT ONE INSERT'S PLUGIN HEARS ON ITS SIDECHAIN (namespace draft
            §141): an input, an aux, the cue itself, or nothing. Set before the
            arm's snap, so the copy a voice is lent is laid out for it, and
            again on an edit to a sounding cue. Tick or message thread; one
            word on the place and, when the key comes or goes, a reset asked of
            the plugin's child. */
        void setTrackFxKey (int trackIndex, int slot, const KeySource& key) noexcept;

        /*  The whole state an insert's plugin is to hold, as a file: the cue's,
            moved while it is armed or sounding. Said to its claim while it waits
            for its copy (audit 2026-12-27, audio-8). Message thread. */
        void setTrackFxState (int trackIndex, int slot, const std::string& statePath);

        /*  An arm: the cue's switch and every value for one entry, and the
            instance reset before its next block. Message thread, beside
            snapTrackEq. */
        void snapTrackFx (int trackIndex, int slot, bool enabled,
                          const std::vector<std::pair<int, float>>& values,
                          const std::string& statePath = {}, bool held = true,
                          const std::string& pluginId = {}, const std::string& fxId = {});

        /*  THE LANE PLAYING AN INSERT NOW, for its plugin's window (namespace
            draft §146): the one the last arm or hold gave the Fx `fxId`, its
            child asked to keep its blocks for the next second. Message
            thread, as every graph change is, so the lane cannot go from under
            the caller before it has read it; null when no voice holds it. */
        plugin::region::TapView tapFor (const std::string& fxId) noexcept;

        /*  The tick thread, at every launch: every entry this voice has
            switched in holds the state its cue asked for - two atomics a
            lane, nothing else. */
        bool isTrackFxSettled (int trackIndex) noexcept;

        /** Message thread, every ten milliseconds: HostPlayer's timer. */
        void pollProxies();

        /** `plugin.restart`: false with a sentence for an id not in the set. */
        bool restartProxy (const std::string& pluginId, std::string& problem);

        /*  After a scan (2026-09-26): every entry of the set that read
            `missing` asked again, since the scan may have found its plugin -
            the host re-reads its description and brings its child up. An
            entry in any other state is left as it is. Message thread. */
        void startMissingProxies();

        /*  The loudest sample the track's output plugin saw arriving and
            leaving, since the last reset.

            These exist because a silent output has several possible causes -
            the clip never started, the clip stopped early, the matrix is wrong,
            the graph never reaches the device - and a test that can only see the
            far end cannot tell them apart. They are how M1 established that a
            cue was routed correctly and still went quiet halfway through.
            Written on the audio thread as relaxed stores; read from anywhere. */
        float trackInputPeak (int trackIndex) const;
        void resetTrackPeaks (int trackIndex);

        /*  The output peak TAKEN - read and set back to nought in one
            exchange - which is what a strip's post-fader meter asks for once a
            tick (2026-09-25). The input peak is left to the diagnostics. */
        float takeTrackOutputPeak (int trackIndex);

        //======================================================================
        /*  THE INPUT TAP (Phase 9b, namespace draft §18.4). Every block's
            logical inputs, copied into a buffer set aside at `start` - inside
            Go.dot's own part of the block and BEFORE Tracktion is called,
            because the buffer Tracktion is handed is its outputs as well and is
            cleared before it renders. Zeros where a block brings no inputs, so
            a block pumped without any never repeats the last one.

            How many logical inputs the tap holds: what the interface was
            opened with, which is the input patch's length when there is one. */
        int inputChannelCount() const noexcept;

        /*  The loudest sample on one logical input since the last take, linear,
            and the count starts again - the soundcheck's meter, taken once a
            tick. Nought for an input the tap does not hold. */
        float takeInputPeak (int channel) noexcept;

        /*  SOUND TRIGGERS (namespace draft §168, ST.1): a fixed table of
            detectors, each listening to an input, an aux or an output as an
            effect's key does, run once a block after the whole graph - so an
            input, an aux and an output are all heard in the block they sound
            in - and saying where their level rose through a start level and
            fell below a reset level. Thirty-two a show (BRJ); a slot is given
            to a trigger by the tick.

            `setSoundTrigger`, the tick: what the slot listens to, its two
            levels as linear gains, and the serial every crossing heard under
            them carries - nought frees the slot, and it listens to nothing.
            `holdSoundTriggersHigh`, the tick, on Play after Pause: every slot
            presses only once its source has fallen below reset (BRK).
            `takeSoundTriggerPeak`, the tick: a slot's loudest since the last
            take, linear. `takeSoundsHeard`, the tick: every crossing waiting,
            oldest first, into a vector the caller reserved. */
        static constexpr int soundTriggerSlots = 32;

        void setSoundTrigger (int slot, const KeySource& source, float startGain, float resetGain,
                              std::uint32_t serial) noexcept;
        void holdSoundTriggersHigh() noexcept;
        float takeSoundTriggerPeak (int slot) noexcept;
        std::size_t takeSoundsHeard (std::vector<SoundHeard>& out);
        std::uint32_t soundsDropped() const noexcept;

        /*  One logical input's samples for the block being processed, for the
            rack's input stage to read during it - the AUDIO THREAD, inside
            `processBlock`, and nowhere else. Null for an input the tap does not
            hold. */
        const float* inputTapChannel (int channel) const noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };
}

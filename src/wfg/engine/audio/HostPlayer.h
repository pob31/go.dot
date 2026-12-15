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
    The cue layer's Player, over a real Tracktion graph.

    THE THREAD SEAM, and the whole reason this class exists rather than the
    Runner calling AudioHost directly.

    Arming writes a Tracktion ValueTree - it points a clip at a file, which
    rebuilds the playback graph - and every one of those writes asserts the
    message thread. GO does not: it is two atomic stores under a spin mutex the
    audio thread only try-locks. So the two halves of what the cue layer asks
    for run on different threads, and this is the only place that knows it.

    requestArm therefore RETURNS IMMEDIATELY and posts the work. It does not
    wait for the disk either: assigning a voice is quick and getting a file
    mapped into the audio cache is not, so the two are reported separately -
    `audio.armed` says the voice is yours, and isArmReady answers, once a tick,
    whether the sound would actually come out. A launch placed in the gap plays
    silence for as long as the disk takes with the run reporting itself as
    playing, which is the worst shape a failure can have.

    IT SUBMITS RATHER THAN WRITING. When the posted work completes it hands the
    result back as a command, on whatever thread it finished on, and the tick
    thread applies it in order like anything a client sent. That is what keeps
    the model single-writer, and what puts the arm in the log where a replay can
    reproduce it.
*/

#include <wfg/engine/audio/AudioHost.h>
#include <wfg/engine/cue/Runner.h>

#include <juce_events/juce_events.h>

#include <mutex>
#include <atomic>
#include <variant>
#include <vector>

namespace wfg
{
    class Engine;
}

namespace wfg::audio
{
    class HostPlayer final : public cue::Player,
                             private juce::Timer
    {
    public:
        /*  Neither reference may outlive the player. `engine` is submitted to
            from the message thread, which EventQueue allows from any thread but
            the audio one. */
        HostPlayer (AudioHost& host, Engine& engine);
        ~HostPlayer() override;

        //======================================================================
        int trackCount() const override;
        int blockSize() const override;
        int channelsPerTrack() const override;
        std::int64_t samplesElapsed() const override;

        void requestArm (const cue::ArmRequest&) override;

        int slotCount() const override;
        int sampleRate() const override;
        bool launchAtSample (int track, int slot, std::int64_t sample) override;
        bool stop (int track) override;
        bool stopAtSample (int track, int slot, std::int64_t sample) override;
        void setLevelDb (int track, double levelDb) override;
        void setOutputGainDb (int firstChannel, int width, double gainDb) override;

        /*  LTC (namespace draft §59, TC.3): handed to AudioHost's generator,
            a queue of thirty-two one way. */
        bool placeTimecode (std::uint64_t program, std::int64_t zeroSample, std::int64_t startFrame,
                            timecode::Rate rate) override;
        bool stopTimecode (std::uint64_t program, std::int64_t atSample, bool cut) override;
        void setTimecodeOutput (int channel, double levelDb) override;
        std::uint64_t timecodeGeneration() const override;
        std::uint32_t timecodeLate() const override;

        /*  LTC IN (namespace draft §60, TG.3): AudioHost's decoder, on the
            input the Runner names, and the frames it read. */
        void setTimecodeInput (int channel) override;
        void takeHeardLtc (std::vector<timecode::LtcHeard>& heard) override;

        bool placeRate (int track, std::int64_t sample, double rate) override;
        std::uint64_t placeLoop (int track, int slot, const LoopMove& move) override;
        void endsOutside (int track, bool outside) override;
        std::optional<LoopTaken> loopTaken (int track, int slot) override;
        double stretchSpeedLimit() const override;
        double stretchLeadSamples (double speed) const override;
        void setRouting (int track, const std::vector<cue::Coefficient>&) override;
        void setEq (int track, const EqSettings&) override;
        void setMixdown (int track, const MixdownSettings&) override;
        void setFxEnabled (int track, int slot, bool enabled) override;
        void setFxParameter (int track, int slot, int parameter, float normalised) override;
        void setBeatClock (const cue::BeatClockState& state) override;
        void setFxShape (int track, int slot, int feed, int back) override;
        void setFxKey (int track, int slot, const KeySource& key) override;
        void setDyn (int track, const DynSettings& settings) override;
        void setDynKey (int track, const KeySource& key) override;
        float dynReductionDb (int track) override;
        void requestFxState (int track, int slot, const std::string& path) override;
        void holdFx (int track, const cue::FxSetting& fx) override;
        void prepareInserts (const std::vector<cue::InsertKind>& kinds) override;

        /*  THE LIVE RACK (Phase 9b): a rack channel's track is played through
            its gate - opened at the launch's sample over the cue's fade-in,
            shut over a stop's fade or five milliseconds, and its tail left to
            ring out - and a kill is silence at once. On a voice, a kill was
            the stop alone until 2026-10-01 (namespace draft §23.6), and left
            the voice's EQ and inserts ringing at the cue's level: it is the
            stop now with the output silenced and those emptied - the inserts
            unless the voice was silent already - killTrack. */
        int rackTrackOf (const std::string& channelId) const override;
        int auxColumnOf (const std::string& channelId) const override;
        void openAux (int track) override;
        bool isAuxOpen (int track) const override;
        bool openLive (int track, std::int64_t sample, double fadeInSeconds) override;
        void shutLive (int track, double seconds) override;
        bool kill (int track) override;
        bool isPlaying (int track) const override;
        bool isArmReady (int track) const override;
        float takeOutputPeak (int track) override;
        int inputCount() const override;
        float takeInputPeak (int channel) override;
        void setSoundTrigger (int slot, const KeySource& source, float startGain, float resetGain,
                              std::uint32_t serial) override;
        void holdSoundTriggersHigh() override;
        float takeSoundTriggerPeak (int slot) override;
        std::size_t takeSoundsHeard (std::vector<SoundHeard>& out) override;

        /*  A double Esc's sweep, once a press: AudioHost::resetEffects. It
            posts nothing to a take - a double Esc unmakes nothing that was
            recorded (§19.3). */
        void resetEffects (const std::vector<int>& ready) override;

        /*  A SAMPLING CHANNEL'S TAKE (Phase 9c): a press handed to the channel's
            recorder at its sample, the points turned into samples at the rate;
            `through`; what the recorder did by itself, its lengths in seconds;
            and where its loop is. A stop or a kill of a rack track holds its
            take as well, as the gate shuts - the loop does not play on under a
            tail ringing out. */
        bool postTake (const std::string& channel, cue::TakeVerb verb, std::int64_t sample,
                       double inSeconds, double outSeconds) override;
        void setTakeThrough (const std::string& channel, bool through) override;
        std::vector<TakeReport> takeReports (const std::vector<std::string>& channels) override;
        double takePlayhead (const std::string& channel) const override;
        bool keepTake (const std::string& channel, const std::string& stem, const std::string& mediaFolder) override;
        std::vector<KeptReport> keptTakes() override;

        /*  Performs every queued arm. MESSAGE THREAD - it writes a Tracktion
            ValueTree, which every one of those writes asserts.

            Public, and called by a timer this class starts, because
            JUCE_MODAL_LOOPS_PERMITTED is 0 in this project - a modal loop in a
            show engine is a hang - so a posted lambda would be work nothing
            could drive or observe. A test drives it directly; a show lets the
            timer do it. */
        void serviceArms();

    private:
        void timerCallback() override;

        AudioHost& audioHost;
        Engine& engine;

        /*  The channels a track carries, learned when the Edit was built. Held
            rather than asked for because a cue's routing is resolved against it
            on the tick thread, and reaching into the Edit from there is exactly
            what this class exists to prevent. */
        int trackChannels = 2;

        /*  States asked for between an arm and its launch, for the message
            thread: the lane was already told one is coming. */
        struct StateWanted { int track = 0, slot = 0; std::string path; };

        /*  An insert its cue came to have or lost after the arm (namespace
            draft §133, stage 3), and how many of them the message thread has
            yet to see to: no arm is ready while one is outstanding, so a
            launch due in those ten milliseconds does not go out dry. */
        struct FxHeld { int track = 0; cue::FxSetting fx; };
        std::atomic<int> holdsQueued { 0 };

        /** The plugins the show plays through, as the runner last said them (stage 4). */
        struct InsertsWanted { std::vector<cue::InsertKind> kinds; };

        /*  EVERYTHING THE MESSAGE THREAD IS ASKED FOR, IN ONE QUEUE, in the
            order the tick thread asked it. An arm snaps its cue's whole states
            onto the voice, and a state asked for after it - an undo in
            standby - has to land after it. Two queues, the states applied
            first, let an arm and a newer state in one ten-millisecond batch end
            on the arm's older state (handoff 2026-09-26, finding 3). */
        std::mutex queueMutex;
        std::vector<std::variant<cue::ArmRequest, StateWanted, FxHeld, InsertsWanted>> queued;

        /** One arm, on the message thread: the file, the routing, the EQ, the inserts. */
        void serviceArm (const cue::ArmRequest& request);
    };
}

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

#include <wfg/engine/audio/HostPlayer.h>

#include <wfg/engine/Engine.h>
#include <wfg/engine/audio/Looper.h>
#include <wfg/engine/audio/MediaInfo.h>

#include <cmath>

namespace wfg::audio
{
    HostPlayer::HostPlayer (AudioHost& hostToDrive, Engine& engineToReportTo)
        : audioHost (hostToDrive), engine (engineToReportTo)
    {
        trackChannels = audioHost.editChannelsPerTrack();

        /*  A TIMER RATHER THAN callAsync, and the reason is a project decision
            rather than a preference: JUCE_MODAL_LOOPS_PERMITTED is 0 here,
            because a modal loop in a show engine is a hang. A posted lambda
            would then be work whose completion nothing could drive or observe -
            not by a test, and not by anything that wanted to know whether the
            arm had happened yet.

            So the queue is explicit and serviceArms() is a real function.
            Started here because a HostPlayer is built on the message thread,
            which is the one Tracktion's ValueTree writes assert. */
        startTimer (10);
    }

    HostPlayer::~HostPlayer()
    {
        stopTimer();
    }

    //==============================================================================
    int HostPlayer::trackCount() const          { return audioHost.trackCount(); }
    int HostPlayer::blockSize() const           { return audioHost.settings().blockSize; }
    int HostPlayer::channelsPerTrack() const    { return trackChannels; }

    std::int64_t HostPlayer::samplesElapsed() const
    {
        return audioHost.clock().samplesElapsed();
    }

    //==============================================================================
    void HostPlayer::requestArm (const cue::ArmRequest& request)
    {
        /*  The tick thread, taking a lock - which is allowed here and forbidden
            three functions down. PRD §4.2 is about the AUDIO thread, and §4.1
            is about the GO path; an arm is neither. It happens while the
            operator is reading the next line, and the lock is held for a
            push_back. */
        const std::lock_guard<std::mutex> lock { queueMutex };
        queued.emplace_back (request);
    }

    void HostPlayer::serviceArms()
    {
        std::vector<std::variant<cue::ArmRequest, StateWanted, FxHeld, InsertsWanted>> work;

        {
            const std::lock_guard<std::mutex> lock { queueMutex };
            work.swap (queued);
        }

        /*  IN THE ORDER IT WAS ASKED FOR, arms and states alike: the last word
            on what a lane holds is the last one the tick thread said. */
        for (const auto& item : work)
        {
            if (const auto* wanted = std::get_if<StateWanted> (&item))
            {
                audioHost.setTrackFxState (wanted->track, wanted->slot, wanted->path);
            }
            else if (const auto* kinds = std::get_if<InsertsWanted> (&item))
            {
                std::vector<PluginSpec> entries;

                for (const auto& kind : kinds->kinds)
                {
                    PluginSpec entry;
                    entry.id = kind.pluginId;
                    entry.identifier = kind.identifier;
                    entry.name = kind.name;
                    entry.presetPath = kind.presetPath;
                    entries.push_back (std::move (entry));
                }

                audioHost.prepareInserts (entries);
            }
            else if (const auto* held = std::get_if<FxHeld> (&item))
            {
                //  The key first: the copy lent below is laid out for it (§141).
                audioHost.setTrackFxKey (held->track, held->fx.slot, held->fx.key);
                audioHost.snapTrackFx (held->track, held->fx.slot, held->fx.enabled, held->fx.values,
                                       held->fx.statePath, ! held->fx.fxId.empty(), held->fx.pluginId,
                                       held->fx.fxId);
                audioHost.setTrackFxShape (held->track, held->fx.slot, held->fx.feed, held->fx.back);
                holdsQueued.fetch_sub (1, std::memory_order_release);
            }
            else
            {
                serviceArm (std::get<cue::ArmRequest> (item));
            }
        }
    }

    void HostPlayer::serviceArm (const cue::ArmRequest& request)
    {
        /*  THE VALUETREE WRITE, on the thread Tracktion asserts. Pointing
            the clip at the file rebuilds the playback graph, which is why
            this is not on the GO path. */
        /*  RANGES AND NO RANGES ARE THE SAME CALL, and the empty list is
            the Phase 2 shape: the whole file into slot nought. With ranges
            it is a clip per range, each armed LOOPING so the launcher
            builds no stop duration for it - see setTrackRanges, where the
            reason that is the mechanism rather than a setting is written
            down. */
        std::vector<audio::AudioHost::RangeSpec> ranges;
        ranges.reserve (request.ranges.size());

        for (const auto& range : request.ranges)
            ranges.push_back ({ range.in, range.out, range.loops, range.toEnd });

        /*  A FILE THE DISK HAD NOT PLACED IN THE TIME A TICK HAS is looked for
            here, where it is opened (proofread 2026-12-28, 04-sound 1). Armed in
            the show's own `media/`, a performance's sounds - which are in the one
            around it - came up `media-missing` on a slow disk, all but the few it
            had answered for, and a GO played those. */
        const auto mediaFile = request.lookFor.empty() ? request.mediaFile
                                                       : resolveMediaPath (request.lookIn, request.lookFor);

        /*  A LIVE INPUT HAS NO FILE (Phase 9b): its source is which logical
            inputs its channel's stage takes, two atomics, and nothing about the
            graph moves - the gate stays shut until the launch. */
        if (request.live)
            audioHost.setRackSource (request.track, request.firstInput, request.inputWidth);
        else if (! request.takeChannel.empty())
        {
            /*  A PAD ON THE LIVE TAKE (namespace draft §105, AZR): the voice
                plays the slice instead of its clips, and a channel with no
                take tonight is said, as a missing file is. */
            if (! audioHost.setTrackTake (request.track, request.takeChannel, request.takeIn,
                                          request.takeOut, request.takeLoops))
            {
                engine.submit (origin::engine, "run.failed",
                               { osc::Value::string (request.runId),
                                 osc::Value::string (cue::runError::noTake) });
                return;
            }
        }
        else if (! audioHost.setTrackRanges (request.track, mediaFile, ranges,
                                             request.startOffset, request.stretch,
                                             request.startSlot, request.sliceOffset))
        {
            /*  THE CAUSE, SAID (namespace draft §99, AXU). Until 0.1.9 a file
                that is not there, one that is not audio and a range not inside
                it were all `media-missing` - and a cue whose sound sat in the
                show's media folder said "missing" to an author who could see
                it there (2026-10-20). Each is its own word now; `lastError`
                still says it in a sentence. */
            const auto word = [] (audio::AudioHost::ArmRefusal refusal)
            {
                switch (refusal)
                {
                    case audio::AudioHost::ArmRefusal::notAudio: return cue::runError::notAudio;
                    case audio::AudioHost::ArmRefusal::outside:  return cue::runError::rangeOutside;
                    case audio::AudioHost::ArmRefusal::noSlot:   return cue::runError::noSlot;
                    case audio::AudioHost::ArmRefusal::none:
                    case audio::AudioHost::ArmRefusal::missing:
                    case audio::AudioHost::ArmRefusal::other:    break;
                }

                return cue::runError::mediaMissing;
            };

            engine.submit (origin::engine, "run.failed",
                           { osc::Value::string (request.runId),
                             osc::Value::string (word (audioHost.lastArmRefusal())) });
            return;
        }

        std::vector<std::array<double, 3>> coefficients;
        coefficients.reserve (request.routing.size());

        for (const auto& c : request.routing)
            coefficients.push_back ({ static_cast<double> (c.input),
                                      static_cast<double> (c.output),
                                      static_cast<double> (c.gain) });

        audioHost.setTrackRouting (request.track, request.levelDb, coefficients);

        /*  And the cue's EQ, snapped with the routing while the voice is
            silent, its delay lines cleared at the next block so the
            previous cue's tail is not in them (Phase 9a). */
        audioHost.snapTrackEq (request.track, request.eq);

        /*  And its mixdown (namespace draft 156), snapped while the voice is
            silent - off, for every cue that is not a multichannel cue mixed
            down, which is also what clears the last cue's from the voice. */
        audioHost.snapTrackMixdown (request.track, request.mixdown);

        /*  And Go.dot's own dynamics (namespace draft §141), its key first,
            snapped with the EQ and cleared at the next block for its reason. */
        audioHost.setTrackDynKey (request.track, request.dynKey);
        audioHost.snapTrackDyn (request.track, request.dyn);

        /*  And its inserts: each entry switched in or out with the values
            the cue sets, the instance reset before its next block (Phase
            9a, PR 9a.8). */
        for (const auto& fx : request.fx)
        {
            /*  ITS KEY FIRST (namespace draft §141): the place holds it, and
                the copy the snap lends is asked for its sidechain by it. */
            audioHost.setTrackFxKey (request.track, fx.slot, fx.key);
            audioHost.snapTrackFx (request.track, fx.slot, fx.enabled, fx.values, fx.statePath,
                                   ! fx.fxId.empty(), fx.pluginId, fx.fxId);
            audioHost.setTrackFxShape (request.track, fx.slot, fx.feed, fx.back);
        }

        /*  The voice is yours. Whether the sound would come out YET is a
            different question, asked separately through isArmReady - the
            graph is ready long before the disk is, and a launch in that gap
            plays silence with the run reporting itself as playing. */
        engine.submit (origin::engine, "audio.armed",
                       { osc::Value::string (request.runId),
                         osc::Value::int32 (request.track) });
    }

    void HostPlayer::timerCallback()
    {
        serviceArms();

        /*  And the sandbox's judgement, on the same ten milliseconds: whether
            each child is up, answering, or to be marked failed (Phase 9a). */
        audioHost.pollProxies();
    }

    //==============================================================================
    int HostPlayer::slotCount() const  { return audioHost.slotCount(); }
    int HostPlayer::sampleRate() const { return audioHost.settings().sampleRate; }

    bool HostPlayer::launchAtSample (int track, int slot, std::int64_t sample)
    {
        /*  A rack channel has no launcher slot: its launch is its gate. */
        if (audioHost.isRackTrack (track))
            return openLive (track, sample, 0.0);

        //  A pad on the take: its voice, at the sample itself (§105).
        if (audioHost.isTakeTrack (track))
            return audioHost.launchTrackTake (track, sample);

        /*  The tick thread, and the whole of what GO does to the audio side:
            one sample turned into a beat through the anchor, then two stores. */
        return audioHost.launchTrackAt (track, slot, audioHost.beatsAtSample (sample));
    }

    bool HostPlayer::stop (int track)
    {
        /*  A RACK CHANNEL'S STOP SHUTS ITS INPUT, and its plugins ring out
            until they are quiet (decision CG); `isPlaying` says when. */
        if (audioHost.isRackTrack (track))
        {
            audioHost.shutRackGate (track);

            //  AND ITS TAKE HELD, so the tail that rings out is the plugins' and not the loop's.
            if (const auto take = audioHost.takeOfTrack (track))
                take->post ({ Looper::Verb::hold, -1, 0, 0 });

            return true;
        }

        if (audioHost.isTakeTrack (track))
            audioHost.stopTrackTake (track, -1);

        return audioHost.stopTrack (track);
    }

    bool HostPlayer::stopAtSample (int track, int slot, std::int64_t sample)
    {
        if (audioHost.isRackTrack (track))
            return stop (track);

        if (audioHost.isTakeTrack (track))
            return audioHost.stopTrackTake (track, sample);

        return audioHost.stopTrackAt (track, slot, audioHost.beatsAtSample (sample));
    }

    int HostPlayer::rackTrackOf (const std::string& channelId) const
    {
        return audioHost.rackTrackOf (channelId);
    }

    int HostPlayer::auxColumnOf (const std::string& channelId) const
    {
        return audioHost.auxColumnOf (channelId);
    }

    void HostPlayer::openAux (int track)
    {
        audioHost.openAux (track);
    }

    bool HostPlayer::isAuxOpen (int track) const
    {
        return audioHost.isAuxOpen (track);
    }

    bool HostPlayer::openLive (int track, std::int64_t sample, double fadeInSeconds)
    {
        if (! audioHost.isRackTrack (track))
            return false;

        audioHost.openRackGate (track, sample, fadeInSeconds);
        return true;
    }

    void HostPlayer::shutLive (int track, double seconds)
    {
        audioHost.shutRackGate (track, seconds);
    }

    bool HostPlayer::kill (int track)
    {
        if (audioHost.isRackTrack (track))
        {
            audioHost.killRack (track);

            /*  A double Esc stops everything that sounds and unmakes nothing
                that was recorded (§19.3): the take held, not emptied. */
            if (const auto take = audioHost.takeOfTrack (track))
                take->post ({ Looper::Verb::hold, -1, 0, 0 });

            return true;
        }

        /*  A VOICE'S KILL EMPTIES THE VOICE (2026-10-01, namespace draft
            §23.6): the stop, the output silenced, and the EQ and the inserts
            after it emptied - the inserts on a voice still heard - where a stop
            lets them ring. It was the stop alone, so a double Esc left a cue's
            reverb ringing at its level. */
        return audioHost.killTrack (track);
    }

    void HostPlayer::resetEffects (const std::vector<int>& ready)
    {
        audioHost.resetEffects (ready);
    }

    //==============================================================================
    bool HostPlayer::postTake (const std::string& channel, cue::TakeVerb verb, std::int64_t sample,
                               double inSeconds, double outSeconds)
    {
        const auto take = audioHost.takeOf (channel);

        if (take == nullptr)
            return false;

        /*  THE ACCOUNT'S VERBS ARE THE RECORDER'S, in the same order
            (cue/TakeTable.h), and its points are seconds the recorder wants
            in samples. */
        const auto rate = static_cast<double> (sampleRate());
        Looper::Command command;
        command.verb = static_cast<Looper::Verb> (static_cast<int> (verb));
        command.at = sample;
        command.in = static_cast<std::int64_t> (std::llround (inSeconds * rate));
        command.out = static_cast<std::int64_t> (std::llround (outSeconds * rate));
        return take->post (command);
    }

    void HostPlayer::setTakeThrough (const std::string& channel, bool through)
    {
        if (const auto take = audioHost.takeOf (channel))
            take->setThrough (through);
    }

    std::vector<cue::Player::TakeReport> HostPlayer::takeReports (const std::vector<std::string>& channels)
    {
        std::vector<TakeReport> out;
        const auto rate = static_cast<double> (std::max (1, sampleRate()));

        for (const auto& channel : channels)
        {
            const auto take = audioHost.takeOf (channel);

            if (take == nullptr)
                continue;

            Looper::Event event;

            while (take->nextEvent (event))
            {
                /*  A LAYER REFUSED is the account's to say, and it refuses
                    first; the recorder saying so too is left unreported. */
                if (event.kind == Looper::Event::Kind::layersFull)
                    continue;

                TakeReport report;
                report.channel = channel;
                report.how = event.kind == Looper::Event::Kind::full ? "full"
                           : event.into == TakeState::held           ? "held"
                                                                     : "pressed";
                report.seconds = static_cast<double> (event.length) / rate;
                out.push_back (std::move (report));
            }
        }

        return out;
    }

    double HostPlayer::takePlayhead (const std::string& channel) const
    {
        const auto take = audioHost.takeOf (channel);
        const auto rate = sampleRate();

        return take != nullptr && rate > 0 ? static_cast<double> (take->playhead()) / rate : 0.0;
    }

    bool HostPlayer::keepTake (const std::string& channel, const std::string& stem, const std::string& mediaFolder)
    {
        return audioHost.keepTake (channel, stem, mediaFolder);
    }

    std::vector<cue::Player::KeptReport> HostPlayer::keptTakes()
    {
        std::vector<KeptReport> out;

        for (auto& each : audioHost.keptTakes())
            out.push_back ({ std::move (each.channel), std::move (each.file), std::move (each.error) });

        return out;
    }

    void HostPlayer::setLevelDb (int track, double levelDb)
    {
        /*  The tick thread, fifty times a second while a fade runs. One relaxed
            atomic store; the audio side interpolates between the values. */
        if (auto* matrix = audioHost.trackMatrix (track))
            matrix->setLevelDb (static_cast<float> (levelDb));
    }

    void HostPlayer::setOutputGainDb (int firstChannel, int width, double gainDb)
    {
        //  The tick thread, every tick: a relaxed store a channel (namespace draft §38).
        audioHost.setOutputGainDb (firstChannel, width, gainDb);
    }

    bool HostPlayer::placeTimecode (std::uint64_t program, std::int64_t zeroSample, std::int64_t startFrame,
                                    timecode::Rate rate)
    {
        /*  The tick thread, at a timecode run's start or jump (namespace draft
            §59): one command into the generator's queue, which the audio thread
            drains every block. Nothing waits. */
        return audioHost.postTimecode (timecode::LtcGenerator::Command::start (program, zeroSample, startFrame, rate));
    }

    bool HostPlayer::stopTimecode (std::uint64_t program, std::int64_t atSample, bool cut)
    {
        using Command = timecode::LtcGenerator::Command;

        /*  The queue's answer, passed through (TC.4): a full queue - which
            only an audio thread that has stopped draining it can leave - takes
            nothing, and the Runner posts the stop again on the next tick. */
        return audioHost.postTimecode (cut ? Command::cut (program, atSample) : Command::stop (program, atSample));
    }

    void HostPlayer::setTimecodeOutput (int channel, double levelDb)
    {
        audioHost.setTimecodeOutput (channel, levelDb);
    }

    std::uint64_t HostPlayer::timecodeGeneration() const
    {
        return audioHost.timecodeGeneration();
    }

    std::uint32_t HostPlayer::timecodeLate() const
    {
        return audioHost.timecodeLate();
    }

    void HostPlayer::setTimecodeInput (int channel)
    {
        //  The tick thread, every tick: one relaxed store (namespace draft §60).
        audioHost.setTimecodeInput (channel);
    }

    void HostPlayer::takeHeardLtc (std::vector<timecode::LtcHeard>& heard)
    {
        /*  The tick thread: the decoder's queue drained into the caller's
            vector, which it reserved once. Nothing waits. */
        audioHost.takeHeardLtc (heard);
    }

    bool HostPlayer::placeRate (int track, std::int64_t sample, double rate)
    {
        /*  The tick thread, at a launch and at each change of speed (namespace
            draft §22.4). A queue of sixty-four one way; nothing waits. */
        return audioHost.placeTrackRate (track, sample, rate);
    }

    void HostPlayer::endsOutside (int track, bool outside)
    {
        audioHost.setTrackEndsOutside (track, outside);
    }

    std::uint64_t HostPlayer::placeLoop (int track, int slot, const LoopMove& move)
    {
        /*  The tick thread, on an edit of a sounding slice's in or out
            (namespace draft §33). A seqlock's write, under a mutex only the
            arm's clear shares. */
        return audioHost.placeTrackLoop (track, slot, { 0, move.from, move.fileAt,
                                                        move.loopIn, move.loopOut, move.crossfade,
                                                        move.direction, move.pingPong });
    }

    std::optional<cue::Player::LoopTaken> HostPlayer::loopTaken (int track, int slot)
    {
        if (const auto took = audioHost.trackLoopAdoption (track, slot))
            return LoopTaken { took->generation, took->from, took->fileAt };

        return std::nullopt;
    }

    double HostPlayer::stretchSpeedLimit() const
    {
        return audioHost.stretchSpeedLimit();
    }

    double HostPlayer::stretchLeadSamples (double speed) const
    {
        return audioHost.stretchLeadSamples (speed);
    }

    void HostPlayer::setRouting (int track, const std::vector<cue::Coefficient>& coefficients)
    {
        auto* matrix = audioHost.trackMatrix (track);

        if (matrix == nullptr)
            return;

        /*  ONE PASS, EVERY CELL, each written once with the value it is to
            end at. Clearing the matrix and then filling it - which is what an
            arm does - would leave every target at nought in between, and a
            block processed in that window would start every smoother sliding
            towards silence and back. An arm can afford it because the voice is
            not sounding; this cannot, because the whole reason it exists is
            that the voice is.

            The search is linear in a list of a few dozen coefficients, over a
            matrix of a couple of thousand cells, on an edit rather than on a
            tick. */
        for (int input = 0; input < matrix->numInputs(); ++input)
            for (int output = 0; output < matrix->numOutputs(); ++output)
            {
                auto gain = 0.0f;

                for (const auto& coefficient : coefficients)
                    if (coefficient.input == input && coefficient.output == output)
                    {
                        gain = coefficient.gain;
                        break;
                    }

                matrix->setGain (input, output, gain);
            }

        /*  AND ITS SENDS INTO THE AUXES (namespace draft §93), the outputs past
            the rig's: the same pass over the aux tap's matrix. */
        if (auto* sends = audioHost.trackAuxMatrix (track))
            for (int input = 0; input < sends->numInputs(); ++input)
                for (int column = 0; column < sends->numOutputs(); ++column)
                {
                    auto gain = 0.0f;

                    for (const auto& coefficient : coefficients)
                        if (coefficient.input == input && coefficient.output == matrix->numOutputs() + column)
                        {
                            gain = coefficient.gain;
                            break;
                        }

                    sends->setGain (input, column, gain);
                }
    }

    void HostPlayer::setMixdown (int track, const MixdownSettings& settings)
    {
        //  The tick thread, on an edit: relaxed stores, and the audio side glides.
        audioHost.setTrackMixdown (track, settings);
    }

    void HostPlayer::setEq (int track, const EqSettings& settings)
    {
        /*  The tick thread, on an edit: relaxed stores into the voice's EQ,
            one per number that moved, and a release per section so the
            audio thread rebuilds only those. No message thread anywhere. */
        audioHost.setTrackEq (track, settings);
    }

    void HostPlayer::setFxEnabled (int track, int slot, bool enabled)
    {
        audioHost.setTrackFxEnabled (track, slot, enabled);
    }

    void HostPlayer::setFxParameter (int track, int slot, int parameter, float normalised)
    {
        audioHost.setTrackFxParameter (track, slot, parameter, normalised);
    }

    void HostPlayer::setBeatClock (const cue::BeatClockState& state)
    {
        audioHost.setBeatClock (state);
    }

    void HostPlayer::setFxShape (int track, int slot, int feed, int back)
    {
        audioHost.setTrackFxShape (track, slot, feed, back);
    }

    void HostPlayer::setFxKey (int track, int slot, const KeySource& key)
    {
        audioHost.setTrackFxKey (track, slot, key);
    }

    void HostPlayer::setDyn (int track, const DynSettings& settings)
    {
        audioHost.setTrackDyn (track, settings);
    }

    void HostPlayer::setDynKey (int track, const KeySource& key)
    {
        audioHost.setTrackDynKey (track, key);
    }

    float HostPlayer::dynReductionDb (int track)
    {
        return audioHost.trackDynReduction (track);
    }

    /*  ANY SLOT, as the Player's contract says (2026-09-26). This asked slot
        nought, which a ranged cue leaves behind at its first boundary: the
        Runner forgives the silence of a range that is not finished, and so it
        was masked until the last range's end had been placed - and then a cue
        whose last range was on another slot read silent and ended early,
        freeing a voice that was still sounding. */
    bool HostPlayer::isPlaying (int track) const
    {
        /*  A rack channel plays while its gate passes and while its tail rings. */
        if (audioHost.isRackTrack (track))
            return audioHost.isRackSounding (track);

        return audioHost.isTrackPlaying (track);
    }

    float HostPlayer::takeOutputPeak (int track)
    {
        return audioHost.takeTrackOutputPeak (track);
    }

    int HostPlayer::inputCount() const
    {
        return audioHost.inputChannelCount();
    }

    float HostPlayer::takeInputPeak (int channel)
    {
        return audioHost.takeInputPeak (channel);
    }

    //  Sound triggers (namespace draft §168, ST.1): the host's table, as it is.
    void HostPlayer::setSoundTrigger (int slot, const KeySource& source, float startGain, float resetGain,
                                      std::uint32_t serial)
    {
        audioHost.setSoundTrigger (slot, source, startGain, resetGain, serial);
    }

    void HostPlayer::holdSoundTriggersHigh()
    {
        audioHost.holdSoundTriggersHigh();
    }

    float HostPlayer::takeSoundTriggerPeak (int slot)
    {
        return audioHost.takeSoundTriggerPeak (slot);
    }

    std::size_t HostPlayer::takeSoundsHeard (std::vector<SoundHeard>& out)
    {
        return audioHost.takeSoundsHeard (out);
    }

    bool HostPlayer::isArmReady (int track) const
    {
        /*  READY IS THE DISK AND THE STATES: a cue whose plugin is still
            taking its whole state would sound through the last cue's
            (the author's decision of 2026-09-25) - so it waits, and is late
            by the load rather than wrong, and `run.late` says by how much. */
        return (audioHost.isRackTrack (track) || audioHost.isTrackSourceReady (track))
                 && holdsQueued.load (std::memory_order_acquire) == 0
                 && audioHost.isTrackFxSettled (track);
    }

    void HostPlayer::prepareInserts (const std::vector<cue::InsertKind>& kinds)
    {
        //  The tick thread; in the one queue, so an arm asked after it finds its plugin known.
        const std::lock_guard<std::mutex> lock { queueMutex };
        queued.emplace_back (InsertsWanted { kinds });
    }

    void HostPlayer::holdFx (int track, const cue::FxSetting& fx)
    {
        //  The tick thread: counted NOW, so a launch due this tick waits; the work is the message thread's.
        holdsQueued.fetch_add (1, std::memory_order_release);

        const std::lock_guard<std::mutex> lock { queueMutex };
        queued.emplace_back (FxHeld { track, fx });
    }

    void HostPlayer::requestFxState (int track, int slot, const std::string& path)
    {
        /*  The tick thread: the lane counts it NOW, so a launch due this tick
            waits; the path goes to the message thread, under the same short
            lock an arm takes. */
        if (auto* lane = audioHost.proxyLane (track, slot))
            lane->expectState();

        const std::lock_guard<std::mutex> lock { queueMutex };
        queued.emplace_back (StateWanted { track, slot, path });
    }
}

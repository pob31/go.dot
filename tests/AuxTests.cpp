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

/*  THE AUXES (namespace draft §93): a shared channel fed by the sends of the
    tracks, through the real host - Tracktion's graph, the aux taps, the silent
    aux sends that order the graph, the aux inputs - with an impulse on a rack
    channel's live input as the source, so where it lands says how late it is.

    What the spike had to settle (A.1), and these keep settled:

    - A send down the list is heard IN THE SAME BLOCK as the direct out: a rack
      channel into the first aux, and that aux into the one after it.
    - A send back up the list - a loop - is heard EXACTLY ONE BLOCK later, and
      never at an offset inside it.
    - A send is below the level of the track it leaves, as every send is.
    - A double Esc's sweep silences an aux, and the next GO opens it again.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/audio/AudioHost.h>
#include <wfg/engine/audio/CueDyn.h>
#include <wfg/engine/audio/CueMatrix.h>
#include <wfg/engine/audio/KeySource.h>
#include <wfg/engine/audio/SoundDetector.h>
#include <wfg/engine/rt/RtCheck.h>

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>
#include <string>
#include <vector>

using namespace wfg;

namespace
{
    struct ScopedStorage
    {
        ScopedStorage()
            : folder (juce::File::getSpecialLocation (juce::File::tempDirectory)
                        .getChildFile ("wfg-aux-test-" + juce::Uuid().toDashedString()))
        {
        }

        ~ScopedStorage() { folder.deleteRecursively(); }

        std::string path() const { return folder.getFullPathName().toStdString(); }

        juce::File folder;
    };

    struct HostRig
    {
        ScopedStorage storage;
        audio::AudioHost host { storage.path() };
    };

    /*  Every sample of every output, kept for the case to read. Sized before
        the blocks run, so the audio side writes into memory it already has. */
    struct RecordingSink final : audio::BlockSink
    {
        RecordingSink (int channels, int samples)
            : recorded (static_cast<std::size_t> (channels), std::vector<float> (static_cast<std::size_t> (samples), 0.0f))
        {
        }

        void blockProduced (const float* const* channels, int numChannels, int numSamples) noexcept override
        {
            for (int channel = 0; channel < numChannels && channel < static_cast<int> (recorded.size()); ++channel)
                for (int n = 0; n < numSamples; ++n)
                    if (const auto at = written + static_cast<std::size_t> (n); at < recorded[static_cast<std::size_t> (channel)].size())
                        recorded[static_cast<std::size_t> (channel)][at] = channels[channel][n];

            written += static_cast<std::size_t> (numSamples);
        }

        /** The first sample of a channel above `threshold`, or -1. */
        int firstAbove (int channel, float threshold = 0.01f) const
        {
            const auto& samples = recorded[static_cast<std::size_t> (channel)];

            for (std::size_t n = 0; n < samples.size() && n < written; ++n)
                if (std::abs (samples[n]) > threshold)
                    return static_cast<int> (n);

            return -1;
        }

        float at (int channel, int sample) const
        {
            return recorded[static_cast<std::size_t> (channel)][static_cast<std::size_t> (sample)];
        }

        float peak (int channel) const
        {
            auto loudest = 0.0f;

            for (const auto sample : recorded[static_cast<std::size_t> (channel)])
                loudest = std::max (loudest, std::abs (sample));

            return loudest;
        }

        std::vector<std::vector<float>> recorded;
        std::size_t written = 0;
    };

    constexpr int rate = 48000;
    constexpr int block = 128;

    /*  A rig of one voice, one rack channel `MIC` on input 0, and the auxes
        named - each stereo - and six outputs: the mic's direct out on 0 and
        each aux's own out on the pair after it. */
    void buildRig (HostRig& rig, const std::vector<std::string>& auxes, int outputs = 6, int auxWidth = 2)
    {
        audio::HostSettings settings;
        settings.sampleRate = rate;
        settings.blockSize = block;
        settings.outputChannels = outputs;
        settings.inputChannels = 2;
        REQUIRE (rig.host.start (settings));

        audio::EditSpec spec;
        spec.tracks = 1;
        spec.channelsPerTrack = 2;

        audio::RackChannelSpec mic;
        mic.id = "MC000001";
        mic.name = "Mic";
        spec.rack.push_back (mic);

        for (const auto& id : auxes)
        {
            audio::RackChannelSpec aux;
            aux.id = id;
            aux.name = "Aux " + id;
            aux.aux = true;
            aux.auxWidth = auxWidth;
            spec.rack.push_back (aux);
        }

        INFO ("build error: " << rig.host.lastError());
        REQUIRE (rig.host.buildEdit (spec));
    }

    /*  Runs `blocks` blocks of input, an impulse of `height` on input 0 at
        `impulseAt` and silence everywhere else. */
    void pump (HostRig& rig, int blocks, int impulseAt, float height = 1.0f)
    {
        std::vector<float> first (block, 0.0f), second (block, 0.0f);
        const float* inputs[] { first.data(), second.data() };

        for (int b = 0; b < blocks; ++b)
        {
            std::fill (first.begin(), first.end(), 0.0f);
            const auto start = static_cast<int> (rig.host.clock().samplesElapsed());

            if (impulseAt >= start && impulseAt < start + block)
                first[static_cast<std::size_t> (impulseAt - start)] = height;

            rig.host.processBlock (inputs, 2);
        }
    }

    using Coefficients = std::vector<std::array<double, 3>>;
}

TEST_CASE ("aux: a send into the first aux is heard in the same block as the direct out")
{
    HostRig rig;
    buildRig (rig, { "AX000001" });

    const auto mic = rig.host.rackTrackOf ("MC000001");
    const auto aux = rig.host.rackTrackOf ("AX000001");
    REQUIRE (mic == 1);
    REQUIRE (aux == 2);
    CHECK (rig.host.isRackTrack (aux));
    CHECK (rig.host.isAuxTrack (aux));
    CHECK_FALSE (rig.host.isAuxTrack (mic));
    CHECK (rig.host.auxColumnCount() == 2);

    //  Past the rig's six outputs.
    const auto column = static_cast<double> (rig.host.auxColumnOf ("AX000001"));
    REQUIRE (juce::exactlyEqual (column, 6.0));
    CHECK (rig.host.auxColumnOf ("MC000001") == -1);
    REQUIRE (rig.host.trackAuxMatrix (mic) != nullptr);

    //  The mic: direct out on 0, and into the aux's left at half.
    rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, 0, 1.0 }, { 0, column, 0.5 } });
    //  The aux: its left out on 2.
    rig.host.setTrackRouting (aux, 0.0, Coefficients { { 0, 2, 1.0 } });

    rig.host.setRackSource (mic, 0, 1);
    rig.host.openRackGate (mic, -1);

    RecordingSink sink { 6, 40 * block };
    rig.host.setBlockSink (&sink);

    //  Mid-block, so a block's delay and an offset inside one are told apart.
    const auto impulseAt = 20 * block + 37;
    pump (rig, 40, impulseAt);
    rig.host.setBlockSink (nullptr);

    REQUIRE (sink.firstAbove (0) == impulseAt);
    CHECK (sink.at (0, impulseAt) == doctest::Approx (1.0f));

    //  THE SAME SAMPLE, at the send's half.
    CHECK (sink.firstAbove (2) == impulseAt);
    CHECK (sink.at (2, impulseAt) == doctest::Approx (0.5f));

    //  Nowhere else.
    CHECK (sink.peak (1) == 0.0f);
    CHECK (sink.peak (3) == 0.0f);
}

TEST_CASE ("aux: down the list in the same block, back up the list one block late")
{
    HostRig rig;
    buildRig (rig, { "AX000001", "AX000002" });

    const auto mic = rig.host.rackTrackOf ("MC000001");
    const auto first = rig.host.rackTrackOf ("AX000001");
    const auto second = rig.host.rackTrackOf ("AX000002");
    const auto firstColumn = static_cast<double> (rig.host.auxColumnOf ("AX000001"));
    const auto secondColumn = static_cast<double> (rig.host.auxColumnOf ("AX000002"));
    REQUIRE (juce::exactlyEqual (firstColumn, 6.0));
    REQUIRE (juce::exactlyEqual (secondColumn, 8.0));

    rig.host.setRackSource (mic, 0, 1);
    rig.host.openRackGate (mic, -1);

    SUBCASE ("the mic into the first aux, the first into the second: the same block")
    {
        rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, 0, 1.0 }, { 0, firstColumn, 1.0 } });
        rig.host.setTrackRouting (first, 0.0, Coefficients { { 0, secondColumn, 0.5 } });
        rig.host.setTrackRouting (second, 0.0, Coefficients { { 0, 4, 1.0 } });

        RecordingSink sink { 6, 40 * block };
        rig.host.setBlockSink (&sink);
        const auto impulseAt = 20 * block + 61;
        pump (rig, 40, impulseAt);
        rig.host.setBlockSink (nullptr);

        REQUIRE (sink.firstAbove (0) == impulseAt);
        CHECK (sink.firstAbove (4) == impulseAt);
        CHECK (sink.at (4, impulseAt) == doctest::Approx (0.5f));
    }

    SUBCASE ("the mic into the second aux, the second back into the first: one block late")
    {
        rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, 0, 1.0 }, { 0, secondColumn, 1.0 } });
        rig.host.setTrackRouting (second, 0.0, Coefficients { { 0, firstColumn, 0.5 } });
        rig.host.setTrackRouting (first, 0.0, Coefficients { { 0, 2, 1.0 } });

        RecordingSink sink { 6, 40 * block };
        rig.host.setBlockSink (&sink);
        const auto impulseAt = 20 * block + 61;
        pump (rig, 40, impulseAt);
        rig.host.setBlockSink (nullptr);

        REQUIRE (sink.firstAbove (0) == impulseAt);
        CHECK (sink.firstAbove (2) == impulseAt + block);
        CHECK (sink.at (2, impulseAt + block) == doctest::Approx (0.5f));
    }

    SUBCASE ("an aux into itself: one block late, each pass")
    {
        rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, 0, 1.0 }, { 0, firstColumn, 1.0 } });
        rig.host.setTrackRouting (first, 0.0, Coefficients { { 0, 2, 1.0 }, { 0, firstColumn, 0.5 } });

        RecordingSink sink { 6, 40 * block };
        rig.host.setBlockSink (&sink);
        const auto impulseAt = 20 * block + 61;
        pump (rig, 40, impulseAt);
        rig.host.setBlockSink (nullptr);

        CHECK (sink.at (2, impulseAt) == doctest::Approx (1.0f));
        CHECK (sink.at (2, impulseAt + block) == doctest::Approx (0.5f));
        CHECK (sink.at (2, impulseAt + 2 * block) == doctest::Approx (0.25f));
    }
}

TEST_CASE ("aux: a send is below the level of the track it leaves")
{
    HostRig rig;
    buildRig (rig, { "AX000001" });

    const auto mic = rig.host.rackTrackOf ("MC000001");
    const auto aux = rig.host.rackTrackOf ("AX000001");
    const auto column = static_cast<double> (rig.host.auxColumnOf ("AX000001"));

    //  The mic at -6 dB: its direct out and its send both a half lower.
    rig.host.setTrackRouting (mic, -6.0206, Coefficients { { 0, 0, 1.0 }, { 0, column, 1.0 } });
    rig.host.setTrackRouting (aux, 0.0, Coefficients { { 0, 2, 1.0 } });
    rig.host.setRackSource (mic, 0, 1);
    rig.host.openRackGate (mic, -1);

    RecordingSink sink { 6, 40 * block };
    rig.host.setBlockSink (&sink);
    const auto impulseAt = 20 * block + 5;
    pump (rig, 40, impulseAt);
    rig.host.setBlockSink (nullptr);

    CHECK (sink.at (0, impulseAt) == doctest::Approx (0.5f).epsilon (0.001));
    CHECK (sink.at (2, impulseAt) == doctest::Approx (0.5f).epsilon (0.001));
}

TEST_CASE ("aux: a double Esc's sweep shuts an aux, and opening it again lets its sends through")
{
    HostRig rig;
    buildRig (rig, { "AX000001" });

    const auto mic = rig.host.rackTrackOf ("MC000001");
    const auto aux = rig.host.rackTrackOf ("AX000001");
    const auto column = static_cast<double> (rig.host.auxColumnOf ("AX000001"));

    rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, column, 1.0 } });
    rig.host.setTrackRouting (aux, 0.0, Coefficients { { 0, 2, 1.0 } });
    rig.host.setRackSource (mic, 0, 1);
    rig.host.openRackGate (mic, -1);

    CHECK (rig.host.isAuxOpen (aux));

    rig.host.resetEffects ({});
    CHECK (rig.host.trackMatrix (aux)->levelDb() <= audio::CueMatrix::silenceDb);

    {
        RecordingSink sink { 6, 20 * block };
        rig.host.setBlockSink (&sink);
        pump (rig, 20, 10 * block + 3);
        rig.host.setBlockSink (nullptr);

        CHECK_FALSE (rig.host.isAuxOpen (aux));
        CHECK (sink.peak (2) == 0.0f);
    }

    rig.host.openAux (aux);
    rig.host.trackMatrix (aux)->setLevelDb (0.0f);
    CHECK (rig.host.isAuxOpen (aux));

    {
        RecordingSink sink { 6, 20 * block };
        rig.host.setBlockSink (&sink);
        const auto start = static_cast<int> (rig.host.clock().samplesElapsed());
        pump (rig, 20, start + 10 * block + 3);
        rig.host.setBlockSink (nullptr);

        CHECK (sink.peak (2) == doctest::Approx (1.0f));
    }
}

TEST_CASE ("key: an aux's own sound is written as a key, at its level, with no outputs at all")
{
    /*  Namespace draft 141, SC.3 (BHL): an aux with no outputs is a key nobody
        hears. Its tap writes it - after its EQ and inserts, at its level - into
        its row of the key bus, two channels; a row at nought says silent. */
    HostRig rig;
    buildRig (rig, { "AX000001" });

    const auto mic = rig.host.rackTrackOf ("MC000001");
    const auto aux = rig.host.rackTrackOf ("AX000001");
    const auto column = static_cast<double> (rig.host.auxColumnOf ("AX000001"));

    //  The mic into the aux's left at a half; the aux routed nowhere.
    rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, column, 0.5 } });
    rig.host.setRackSource (mic, 0, 1);
    rig.host.openRackGate (mic, -1);

    std::vector<float> left (block, 0.0f), right (block, 0.0f);

    SUBCASE ("at the aux's level: unity, then six decibels down")
    {
        rig.host.setTrackRouting (aux, 0.0, Coefficients {});
        pump (rig, 20, 19 * block + 10);

        REQUIRE (rig.host.auxKeyOf ("AX000001", left.data(), right.data(), block) == 2);
        CHECK (left[10] == doctest::Approx (0.5f));
        CHECK (left[9] == 0.0f);
        CHECK (left[11] == 0.0f);
        CHECK (right[10] == 0.0f);                   // a stereo aux: side to side

        rig.host.setTrackRouting (aux, -6.0206, Coefficients {});
        const auto start = static_cast<int> (rig.host.clock().samplesElapsed());
        pump (rig, 20, start + 19 * block + 10);

        REQUIRE (rig.host.auxKeyOf ("AX000001", left.data(), right.data(), block) == 2);
        CHECK (left[10] == doctest::Approx (0.25f).epsilon (0.001));
    }

    SUBCASE ("an aux at nought is no key")
    {
        rig.host.setTrackRouting (aux, static_cast<double> (audio::CueMatrix::silenceDb), Coefficients {});
        pump (rig, 20, 19 * block + 10);
        CHECK (rig.host.auxKeyOf ("AX000001", left.data(), right.data(), block) == 0);
    }

    SUBCASE ("a double Esc's sweep shuts it: no key, until it opens again")
    {
        rig.host.setTrackRouting (aux, 0.0, Coefficients {});
        rig.host.resetEffects ({});
        pump (rig, 20, 10 * block + 3);
        CHECK (rig.host.auxKeyOf ("AX000001", left.data(), right.data(), block) == 0);

        rig.host.openAux (aux);
        rig.host.trackMatrix (aux)->setLevelDb (0.0f);
        const auto start = static_cast<int> (rig.host.clock().samplesElapsed());
        pump (rig, 20, start + 19 * block + 10);

        REQUIRE (rig.host.auxKeyOf ("AX000001", left.data(), right.data(), block) == 2);
        CHECK (left[10] == doctest::Approx (0.5f));
    }

    //  Not a key of what is no aux.
    CHECK (rig.host.auxKeyOf ("MC000001", left.data(), right.data(), block) == 0);
    CHECK (rig.host.auxKeyOf ("AX000009", left.data(), right.data(), block) == 0);
}

TEST_CASE ("key: a mono aux is a key on both sides")
{
    //  Namespace draft 141 (BHT): a mono key into a stereo sidechain is sent to both sides.
    HostRig rig;
    buildRig (rig, { "AX000001" }, 6, 1);

    const auto mic = rig.host.rackTrackOf ("MC000001");
    const auto aux = rig.host.rackTrackOf ("AX000001");
    const auto column = static_cast<double> (rig.host.auxColumnOf ("AX000001"));
    CHECK (rig.host.auxColumnCount() == 1);

    rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, column, 0.5 } });
    rig.host.setTrackRouting (aux, 0.0, Coefficients {});
    rig.host.setRackSource (mic, 0, 1);
    rig.host.openRackGate (mic, -1);
    pump (rig, 20, 19 * block + 33);

    std::vector<float> left (block, 0.0f), right (block, 0.0f);
    REQUIRE (rig.host.auxKeyOf ("AX000001", left.data(), right.data(), block) == 2);
    CHECK (left[33] == doctest::Approx (0.5f));
    CHECK (right[33] == doctest::Approx (0.5f));
}

TEST_CASE ("aux: a show with no aux builds no tap, no aux send and no column")
{
    HostRig rig;

    audio::HostSettings settings;
    settings.sampleRate = rate;
    settings.blockSize = block;
    settings.outputChannels = 2;
    REQUIRE (rig.host.start (settings));

    audio::EditSpec spec;
    spec.tracks = 2;
    REQUIRE (rig.host.buildEdit (spec));

    CHECK (rig.host.auxColumnCount() == 0);
    CHECK (rig.host.trackAuxMatrix (0) == nullptr);
    CHECK (rig.host.auxColumnOf ("AX000001") == -1);
    CHECK (rig.host.inspectNodeIds().ok());
}

TEST_CASE ("M83: what four stereo auxes cost a block of a 64-voice graph")
{
    /*  Namespace draft §93, A.1. The same graph built twice - 64 voices and
        four rack channels, then the same with four stereo auxes - and a
        thousand blocks of 128 timed through each. Said, not asserted: the
        figure is Release's on a quiet machine, and a Debug or a loaded runner
        says something else. Every voice sends nothing, which is a show's
        usual state and the one the silent slots are for; the auxes carry an
        impulse a block from a rack channel. */
    const auto timeBlocks = [] (bool withAuxes)
    {
        HostRig rig;

        audio::HostSettings settings;
        settings.sampleRate = rate;
        settings.blockSize = block;
        settings.outputChannels = 16;
        settings.inputChannels = 2;
        REQUIRE (rig.host.start (settings));

        audio::EditSpec spec;
        spec.tracks = 64;
        spec.channelsPerTrack = 2;

        for (int i = 0; i < 4; ++i)
        {
            audio::RackChannelSpec channel;
            channel.id = "MC00000" + std::to_string (i + 1);
            spec.rack.push_back (channel);
        }

        if (withAuxes)
            for (int i = 0; i < 4; ++i)
            {
                audio::RackChannelSpec aux;
                aux.id = "AX00000" + std::to_string (i + 1);
                aux.aux = true;
                spec.rack.push_back (aux);
            }

        REQUIRE (rig.host.buildEdit (spec));

        if (withAuxes)
        {
            const auto mic = rig.host.rackTrackOf ("MC000001");
            rig.host.setRackSource (mic, 0, 1);
            rig.host.openRackGate (mic, -1);
            rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, 0, 1.0 },
                                                               { 0, static_cast<double> (rig.host.auxColumnOf ("AX000001")), 1.0 } });

            for (int i = 0; i < 4; ++i)
                rig.host.setTrackRouting (rig.host.rackTrackOf ("AX00000" + std::to_string (i + 1)), 0.0,
                                          Coefficients { { 0, static_cast<double> (2 * i), 1.0 } });
        }

        pump (rig, 50, 0);

        const auto started = juce::Time::getHighResolutionTicks();
        pump (rig, 1000, 0);
        const auto ticks = juce::Time::getHighResolutionTicks() - started;

        return juce::Time::highResolutionTicksToSeconds (ticks) * 1.0e6 / 1000.0;
    };

    const auto without = timeBlocks (false);
    const auto with = timeBlocks (true);

    MESSAGE ("M83: a block of 128 at 48 kHz, 64 voices and 4 rack channels: "
             << without << " us without auxes, " << with << " us with four stereo auxes (budget "
             << 1.0e6 * block / rate << " us)");

    CHECK (with > 0.0);
}

TEST_CASE ("dyn: a mic channel's own stage in the graph - off to the bit, a compressor on itself, a gate keyed by a silent input")
{
    /*  Namespace draft 141, SC.7: Go.dot's own dynamics after the EQ on every
        track, here a rack channel's, fed a 1 kHz sine at a half on input 0. */
    HostRig rig;
    buildRig (rig, {});

    const auto mic = rig.host.rackTrackOf ("MC000001");
    rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, 0, 1.0 } });
    rig.host.setRackSource (mic, 0, 1);
    rig.host.openRackGate (mic, -1);

    //  Blocks of the sine on input 0; what left on output 0 in the last of them.
    const auto play = [&rig] (int blocks)
    {
        std::vector<float> first (block, 0.0f), second (block, 0.0f);
        const float* inputs[] { first.data(), second.data() };
        RecordingSink sink { 6, blocks * block };
        rig.host.setBlockSink (&sink);

        for (int b = 0; b < blocks; ++b)
        {
            const auto start = rig.host.clock().samplesElapsed();

            for (int n = 0; n < block; ++n)
                first[static_cast<std::size_t> (n)]
                    = 0.5f * static_cast<float> (std::sin (2.0 * 3.141592653589793 * 1000.0
                                                           * static_cast<double> (start + n) / rate));

            rig.host.processBlock (inputs, 2);
        }

        rig.host.setBlockSink (nullptr);

        auto loudest = 0.0f;

        for (int n = (blocks - 20) * block; n < blocks * block; ++n)
            loudest = std::max (loudest, std::abs (sink.at (0, n)));

        return loudest;
    };

    REQUIRE (rig.host.trackDyn (mic) != nullptr);
    CHECK_FALSE (rig.host.trackDyn (mic)->isOn());

    SUBCASE ("off: the sine as it came in")
    {
        CHECK (play (100) == doctest::Approx (0.5f).epsilon (0.001));
        CHECK (rig.host.trackDynReduction (mic) == 0.0f);
    }

    SUBCASE ("a compressor hearing itself: four to one over minus twenty")
    {
        audio::DynSettings s;
        s.on = true;
        s.thresholdDb = -20.0f;
        s.ratio = 4.0f;
        s.attackMs = 1.0f;
        s.releaseMs = 500.0f;
        s.kneeDb = 0.0f;
        rig.host.snapTrackDyn (mic, s);

        CHECK (play (200) == doctest::Approx (0.5f * 0.30f).epsilon (0.1));
        CHECK (rig.host.trackDynReduction (mic) == doctest::Approx (-10.5f).epsilon (0.1));
    }

    SUBCASE ("a gate keyed by input 1, which is silent: shut to its range")
    {
        audio::DynSettings s;
        s.on = true;
        s.compOn = false;
        s.gateOn = true;
        s.gateRangeDb = -40.0f;
        s.gateReleaseMs = 20.0f;
        rig.host.snapTrackDyn (mic, s);

        audio::KeySource key;
        key.kind = audio::KeySource::Kind::input;
        key.first = 1;
        key.width = 1;
        rig.host.setTrackDynKey (mic, key);

        CHECK (play (200) == doctest::Approx (0.005f).epsilon (0.05));

        //  Keyed by its own input instead: open.
        key.first = 0;
        rig.host.setTrackDynKey (mic, key);
        CHECK (play (200) == doctest::Approx (0.5f).epsilon (0.001));
    }

    SUBCASE ("a compressor keyed by an output (§141, BIB): a silent one takes nothing off, the one it plays on does")
    {
        audio::DynSettings s;
        s.on = true;
        s.thresholdDb = -20.0f;
        s.ratio = 4.0f;
        s.attackMs = 1.0f;
        s.releaseMs = 500.0f;
        s.kneeDb = 0.0f;
        rig.host.snapTrackDyn (mic, s);

        //  Output 4, which nothing plays on: no reduction at all.
        audio::KeySource key;
        key.kind = audio::KeySource::Kind::output;
        key.first = 4;
        key.width = 2;
        rig.host.setTrackDynKey (mic, key);

        CHECK (play (100) == doctest::Approx (0.5f).epsilon (0.001));
        CHECK (rig.host.trackDynReduction (mic) == 0.0f);

        /*  Output 0, which the channel itself plays on - a loop a block long,
            which runs and stays finite (BIH): the compressor hears what it
            sent the block before and takes level off. */
        key.first = 0;
        key.width = 1;
        rig.host.setTrackDynKey (mic, key);

        const auto loudest = play (200);
        CHECK (std::isfinite (loudest));
        CHECK (loudest < 0.45f);
        CHECK (loudest > 0.05f);
        CHECK (rig.host.trackDynReduction (mic) < -1.0f);
    }
}

TEST_CASE ("key: every kind of key is one word and back - an output the fifth, wider firsts refused (§141, BIB)")
{
    using Kind = audio::KeySource::Kind;

    for (const auto kind : { Kind::input, Kind::aux, Kind::self, Kind::output })
        for (const auto first : { 0, 1, 63, 1000, audio::KeySource::firstLimit - 1 })
            for (const auto width : { 0, 1, 2, 8, 63 })
            {
                audio::KeySource key;
                key.kind = kind;
                key.first = first;
                key.width = width;

                const auto back = audio::KeySource::unpacked (key.packed());
                CHECK (back.kind == kind);
                CHECK (back.first == first);
                CHECK (back.width == width);
            }

    //  No key, a negative first or one past the limit is the word nought; a wider width is held to the most.
    CHECK (audio::KeySource {}.packed() == 0u);

    audio::KeySource past;
    past.kind = Kind::output;
    past.first = audio::KeySource::firstLimit;
    CHECK (past.packed() == 0u);

    past.first = -1;
    CHECK (past.packed() == 0u);

    audio::KeySource wide;
    wide.kind = Kind::output;
    wide.width = 200;
    CHECK (audio::KeySource::unpacked (wide.packed()).width == audio::KeySource::maxWidth);

    //  A kind no build knows reads as no key.
    CHECK (audio::KeySource::unpacked (7u << 29).isNone());
    CHECK (audio::KeySource::unpacked (0u).isNone());
}

TEST_CASE ("M88: what Go.dot's own dynamics cost a block of a graph with 32 rack channels sounding")
{
    /*  Namespace draft 141, SC.9: the stage in the real graph. Thirty-two rack
        channels open on input 0, a 1 kHz sine at a half, each straight out -
        then the same with every channel's stage a compressor and a gate, and
        with them keyed by input 1. A thousand blocks of 128 timed each way.
        Said, not asserted, as M83. */
    const auto timeBlocks = [] (int mode)
    {
        HostRig rig;

        audio::HostSettings settings;
        settings.sampleRate = rate;
        settings.blockSize = block;
        settings.outputChannels = 2;
        settings.inputChannels = 2;
        REQUIRE (rig.host.start (settings));

        audio::EditSpec spec;
        spec.tracks = 1;
        spec.channelsPerTrack = 2;

        for (int i = 0; i < 32; ++i)
        {
            audio::RackChannelSpec channel;
            channel.id = "MC" + juce::String (i + 1).paddedLeft ('0', 6).toStdString();
            spec.rack.push_back (channel);
        }

        REQUIRE (rig.host.buildEdit (spec));

        audio::DynSettings stage;
        stage.on = true;
        stage.gateOn = true;

        audio::KeySource key;
        key.kind = audio::KeySource::Kind::input;
        key.first = 1;
        key.width = 1;

        for (const auto& channel : spec.rack)
        {
            const auto track = rig.host.rackTrackOf (channel.id);
            rig.host.setRackSource (track, 0, 1);
            rig.host.openRackGate (track, -1);
            rig.host.setTrackRouting (track, -30.0, Coefficients { { 0, 0, 1.0 } });

            if (mode > 0)
                rig.host.snapTrackDyn (track, stage);

            if (mode > 1)
                rig.host.setTrackDynKey (track, key);
        }

        std::vector<float> first (block, 0.0f), second (block, 0.0f);
        const float* inputs[] { first.data(), second.data() };

        const auto play = [&] (int blocks)
        {
            for (int b = 0; b < blocks; ++b)
            {
                const auto start = rig.host.clock().samplesElapsed();

                for (int n = 0; n < block; ++n)
                    first[static_cast<std::size_t> (n)] = second[static_cast<std::size_t> (n)]
                        = 0.5f * static_cast<float> (std::sin (2.0 * 3.141592653589793 * 1000.0
                                                               * static_cast<double> (start + n) / rate));

                rig.host.processBlock (inputs, 2);
            }
        };

        play (50);
        const auto started = juce::Time::getHighResolutionTicks();
        play (1000);
        const auto ticks = juce::Time::getHighResolutionTicks() - started;
        return juce::Time::highResolutionTicksToSeconds (ticks) * 1.0e6 / 1000.0;
    };

    const auto off = timeBlocks (0);
    const auto on = timeBlocks (1);
    const auto keyed = timeBlocks (2);

    MESSAGE ("M88: a block of 128 at 48 kHz, 32 rack channels sounding: " << off << " us with the stage off, "
             << on << " us with a compressor and a gate on every channel, " << keyed
             << " us keyed by an input (budget " << 1.0e6 * block / rate << " us)");

    CHECK (on > 0.0);
}

//==============================================================================
namespace
{
    audio::KeySource soundSource (audio::KeySource::Kind kind, int first, int width)
    {
        audio::KeySource key;
        key.kind = kind;
        key.first = first;
        key.width = width;
        return key;
    }

    //  Minus twenty and minus thirty decibels, the defaults of a sound trigger (§168, BRF).
    constexpr float startGain = 0.1f;
    constexpr float resetGain = 0.031622777f;
}

TEST_CASE ("sound trigger: the host hears an input, an aux nobody routes and an output, each on its own sample (§168, ST.1)")
{
    /*  Namespace draft 168, BQO and BRN: a detector a slot, run after the
        whole graph, so each kind is placed on the sample of the block it
        sounds in - an input as it arrives, an aux after its tap, an output as
        it leaves. A click of a half on input 0 at sample 10 of block 10. */
    HostRig rig;
    buildRig (rig, { "AX000001" });

    const auto mic = rig.host.rackTrackOf ("MC000001");
    const auto aux = rig.host.rackTrackOf ("AX000001");
    const auto column = static_cast<double> (rig.host.auxColumnOf ("AX000001"));
    const auto clickAt = 10 * block + 10;

    std::vector<audio::SoundHeard> heard;
    heard.reserve (audio::SoundOutbox::size);

    SUBCASE ("an input, with no cue playing it")
    {
        rig.host.setSoundTrigger (0, soundSource (audio::KeySource::Kind::input, 0, 1), startGain, resetGain, 1u);

        rt::resetCounts();
        pump (rig, 60, clickAt, 0.5f);
        CHECK (rt::violations() == 0);

        REQUIRE (rig.host.takeSoundsHeard (heard) == 2);
        CHECK (heard[0].rise);
        CHECK (heard[0].slot == 0u);
        CHECK (heard[0].serial == 1u);
        CHECK (heard[0].sample == clickAt);
        CHECK_FALSE (heard[1].rise);
    }

    SUBCASE ("an aux routed to no output, after its level (BRN)")
    {
        //  The mic into the aux at a half, the aux to nowhere: heard all the same.
        rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, column, 0.5 } });
        rig.host.setTrackRouting (aux, 0.0, Coefficients {});
        rig.host.setRackSource (mic, 0, 1);
        rig.host.openRackGate (mic, -1);

        rig.host.setSoundTrigger (3, soundSource (audio::KeySource::Kind::aux, 0, 2), startGain, resetGain, 7u);
        pump (rig, 60, clickAt, 0.5f);

        REQUIRE (rig.host.takeSoundsHeard (heard) == 2);
        CHECK (heard[0].rise);
        CHECK (heard[0].slot == 3u);
        CHECK (heard[0].serial == 7u);
        CHECK (heard[0].sample == clickAt);        // the aux ran in this block, so this block's sample
    }

    SUBCASE ("an output, as it leaves")
    {
        rig.host.setTrackRouting (mic, 0.0, Coefficients { { 0, 0, 1.0 } });
        rig.host.setRackSource (mic, 0, 1);
        rig.host.openRackGate (mic, -1);

        rig.host.setSoundTrigger (5, soundSource (audio::KeySource::Kind::output, 0, 1), startGain, resetGain, 2u);
        pump (rig, 60, clickAt, 0.5f);

        REQUIRE (rig.host.takeSoundsHeard (heard) == 2);
        CHECK (heard[0].rise);
        CHECK (heard[0].sample == clickAt);
    }

    SUBCASE ("an input too quiet for the start presses nothing, and its meter says how loud it was")
    {
        rig.host.setSoundTrigger (0, soundSource (audio::KeySource::Kind::input, 0, 1), startGain, resetGain, 1u);
        pump (rig, 20, clickAt, 0.05f);

        CHECK (rig.host.takeSoundsHeard (heard) == 0);
        CHECK (rig.host.takeSoundTriggerPeak (0) == doctest::Approx (0.05f));
        CHECK (rig.host.takeSoundTriggerPeak (0) == doctest::Approx (0.0f));
    }

    SUBCASE ("a slot let go listens to nothing")
    {
        rig.host.setSoundTrigger (0, soundSource (audio::KeySource::Kind::input, 0, 1), startGain, resetGain, 1u);
        rig.host.setSoundTrigger (0, soundSource (audio::KeySource::Kind::input, 0, 1), startGain, resetGain, 0u);
        pump (rig, 60, clickAt, 0.5f);

        CHECK (rig.host.takeSoundsHeard (heard) == 0);
    }

    SUBCASE ("held high, a loud source must fall before it presses (BRK)")
    {
        rig.host.setSoundTrigger (0, soundSource (audio::KeySource::Kind::input, 0, 1), startGain, resetGain, 1u);
        rig.host.holdSoundTriggersHigh();

        //  Loud on the first block heard after Play: no rise, only the fall it waits for.
        pump (rig, 60, static_cast<int> (rig.host.clock().samplesElapsed()), 0.5f);

        REQUIRE (rig.host.takeSoundsHeard (heard) == 1);
        CHECK_FALSE (heard[0].rise);
    }

    //  Out of the table: nothing, never a fault.
    rig.host.setSoundTrigger (audio::AudioHost::soundTriggerSlots, soundSource (audio::KeySource::Kind::input, 0, 1),
                              startGain, resetGain, 1u);
    CHECK (rig.host.takeSoundTriggerPeak (-1) == doctest::Approx (0.0f));
}

TEST_CASE ("sound trigger: an aux in a show with no aux is silence (§168, BRN)")
{
    HostRig rig;
    buildRig (rig, {});

    rig.host.setSoundTrigger (0, soundSource (audio::KeySource::Kind::aux, 0, 2), startGain, resetGain, 1u);
    pump (rig, 30, 10 * block, 1.0f);

    std::vector<audio::SoundHeard> heard;
    CHECK (rig.host.takeSoundsHeard (heard) == 0);
    CHECK (rig.host.takeSoundTriggerPeak (0) == doctest::Approx (0.0f));
}

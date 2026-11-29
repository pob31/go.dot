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

/*
    CueMixdown, the arithmetic - namespace draft 156, MC.3.

    These run without a Tracktion engine, as CueMatrix's and CueEq's do. The
    case that matters most is the first: a stage that is off and moved one
    sample by one bit would break every render driver in the tree. The rest
    are what a mixdown is - a sum by levels of any sign into one channel or
    two, the file's other channels cleared, and a level changed under a
    sounding cue arriving as a glide.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/audio/CueMixdown.h>

#include "TestSupport.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace wfg;

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 64;

    /** Long enough for a 50 ms glide at 48 kHz to have ended, with margin. */
    constexpr int blocksToSettle = 64;

    /*  A voice's buffer the stage sums in place, a constant in each channel
        so a sample says which channels made it and at what level. */
    struct Voice
    {
        Voice (int numChannels, int numSamples) : buffer (numChannels, numSamples)
        {
            buffer.clear();
        }

        void fill (const std::vector<float>& levels)
        {
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                for (int n = 0; n < buffer.getNumSamples(); ++n)
                    buffer.setSample (channel, n, static_cast<std::size_t> (channel) < levels.size()
                                                      ? levels[static_cast<std::size_t> (channel)] : 0.0f);
        }

        void through (audio::CueMixdown& mixdown)
        {
            mixdown.process (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples());
        }

        float last (int channel) const  { return buffer.getSample (channel, buffer.getNumSamples() - 1); }
        float first (int channel) const { return buffer.getSample (channel, 0); }

        juce::AudioBuffer<float> buffer;
    };

    audio::MixdownSettings grid (int inputs, int width, std::vector<float> gains)
    {
        audio::MixdownSettings settings;
        settings.inputs = inputs;
        settings.width = width;
        settings.gains = std::move (gains);
        return settings;
    }
}

//==============================================================================
TEST_CASE ("mixdown: off, the voice is not touched by a bit")
{
    /*  Every cue that is not a multichannel cue mixed down. The samples are
        compared as bits, awkward values among them - a denormal, a negative
        nought - because "the same" here means the same. */
    audio::CueMixdown mixdown;
    mixdown.prepare (rate, block);

    Voice voice { 6, block };
    const std::vector<float> awkward { 0.5f, -0.25f, 1.0e-39f, -0.0f, 0.999999f, 3.0f };
    voice.fill (awkward);

    CHECK_FALSE (mixdown.isOn());
    voice.through (mixdown);

    for (int channel = 0; channel < 6; ++channel)
        for (int n = 0; n < block; ++n)
            CHECK (std::bit_cast<std::uint32_t> (voice.buffer.getSample (channel, n))
                     == std::bit_cast<std::uint32_t> (awkward[static_cast<std::size_t> (channel)]));

    //  And switched off again after a grid, it is off as it was.
    mixdown.snap (grid (6, 2, std::vector<float> (12, 1.0f)));
    mixdown.snap ({});
    voice.through (mixdown);

    CHECK (std::bit_cast<std::uint32_t> (voice.last (5)) == std::bit_cast<std::uint32_t> (3.0f));
}

TEST_CASE ("mixdown: six channels summed to two by their levels, and the other four cleared")
{
    /*  5.1 in a WAV's order to stereo: left and right at unity, the centre
        and the surrounds at 0.707 onto their side, the LFE left out. */
    audio::CueMixdown mixdown;
    mixdown.prepare (rate, block);

    const float h = 0.707f;
    mixdown.snap (grid (6, 2, { 1.0f, 0.0f,      // L
                                0.0f, 1.0f,      // R
                                h,    h,         // C
                                0.0f, 0.0f,      // LFE
                                h,    0.0f,      // Ls
                                0.0f, h }));     // Rs

    CHECK (mixdown.isOn());
    CHECK (mixdown.width() == 2);
    CHECK (mixdown.inputs() == 6);
    CHECK (mixdown.gain (2, 1) == doctest::Approx (h));

    Voice voice { 6, block };
    voice.fill ({ 0.1f, 0.2f, 0.3f, 0.9f, 0.05f, 0.4f });
    voice.through (mixdown);

    //  Snapped: at its levels from the first sample, as an arm on a silent voice wants.
    CHECK (voice.first (0) == doctest::Approx (0.1f + h * 0.3f + h * 0.05f));
    CHECK (voice.last (0) == doctest::Approx (0.1f + h * 0.3f + h * 0.05f));
    CHECK (voice.last (1) == doctest::Approx (0.2f + h * 0.3f + h * 0.4f));

    //  The file's other channels do not travel down the voice beside their mixdown.
    for (int channel = 2; channel < 6; ++channel)
        for (int n = 0; n < block; ++n)
            CHECK (juce::exactlyEqual (voice.buffer.getSample (channel, n), 0.0f));
}

TEST_CASE ("mixdown: a level below nought takes away - an Ambisonic pair, whose two sides sum to W")
{
    /*  AmbiX to stereo, two cardioids back to back: L = W/2 + Y/2, R = W/2 -
        Y/2. A source hard left has Y equal to W: full on the left and silent
        on the right. And the two sides summed are W, whatever the field. */
    audio::CueMixdown mixdown;
    mixdown.prepare (rate, block);

    mixdown.snap (grid (4, 2, { 0.5f,  0.5f,     // W
                                0.5f, -0.5f,     // Y
                                0.0f,  0.0f,     // Z
                                0.0f,  0.0f })); // X

    Voice hardLeft { 4, block };
    hardLeft.fill ({ 0.6f, 0.6f, 0.0f, 0.0f });
    hardLeft.through (mixdown);

    CHECK (hardLeft.last (0) == doctest::Approx (0.6f));
    CHECK (std::abs (hardLeft.last (1)) < 1.0e-6f);

    Voice anywhere { 4, block };
    anywhere.fill ({ 0.4f, -0.15f, 0.3f, 0.2f });
    anywhere.through (mixdown);

    CHECK (anywhere.last (0) + anywhere.last (1) == doctest::Approx (0.4f));
}

TEST_CASE ("mixdown: to mono, one channel is written and every other cleared")
{
    audio::CueMixdown mixdown;
    mixdown.prepare (rate, block);

    //  A mono grid is a row of one level a channel.
    mixdown.snap (grid (3, 1, { 1.0f, 1.0f, 0.5f }));
    CHECK (mixdown.width() == 1);

    Voice voice { 3, block };
    voice.fill ({ 0.1f, 0.2f, 0.4f });
    voice.through (mixdown);

    CHECK (voice.last (0) == doctest::Approx (0.5f));
    CHECK (juce::exactlyEqual (voice.last (1), 0.0f));
    CHECK (juce::exactlyEqual (voice.last (2), 0.0f));
}

TEST_CASE ("mixdown: a level changed under a sounding cue glides, and a snap does not")
{
    /*  An aim turned by hand while the cue sounds: no sample jumps by more
        than a glide's step, and it settles exactly on the level asked. */
    audio::CueMixdown mixdown;
    mixdown.prepare (rate, block);
    mixdown.snap (grid (2, 2, { 1.0f, 0.0f, 0.0f, 1.0f }));

    Voice voice { 2, block };
    voice.fill ({ 0.5f, 0.5f });
    voice.through (mixdown);
    CHECK (voice.last (0) == doctest::Approx (0.5f));

    //  The left channel taken off the left side: glided to.
    mixdown.set (grid (2, 2, { 0.0f, 0.0f, 0.0f, 1.0f }));

    auto previous = 0.5f;
    auto steepest = 0.0f;

    for (int n = 0; n < blocksToSettle; ++n)
    {
        voice.fill ({ 0.5f, 0.5f });
        voice.through (mixdown);

        for (int at = 0; at < block; ++at)
        {
            const auto now = voice.buffer.getSample (0, at);
            steepest = std::max (steepest, std::abs (now - previous));
            previous = now;
        }
    }

    CHECK (steepest > 0.0f);
    CHECK (steepest < 0.5f / 100.0f);          // fifty milliseconds is 2400 samples at this rate
    CHECK (juce::exactlyEqual (voice.last (0), 0.0f));
    CHECK (voice.last (1) == doctest::Approx (0.5f));

    //  Snapped back: whole at the first sample.
    mixdown.snap (grid (2, 2, { 1.0f, 0.0f, 0.0f, 1.0f }));
    voice.fill ({ 0.5f, 0.5f });
    voice.through (mixdown);
    CHECK (voice.first (0) == doctest::Approx (0.5f));
}

TEST_CASE ("mixdown: a block larger than it was prepared for, and a grid wider than the buffer, are not walked past")
{
    audio::CueMixdown mixdown;
    mixdown.prepare (rate, 16);
    mixdown.snap (grid (6, 2, std::vector<float> (12, 0.25f)));

    //  Four channels where the grid has six rows, and a block four times the one prepared.
    Voice voice { 4, 64 };
    voice.fill ({ 0.4f, 0.4f, 0.4f, 0.4f });
    voice.through (mixdown);

    CHECK (voice.first (0) == doctest::Approx (0.4f));
    CHECK (voice.last (0) == doctest::Approx (0.4f));
    CHECK (voice.last (1) == doctest::Approx (0.4f));
    CHECK (juce::exactlyEqual (voice.last (3), 0.0f));

    //  Rows and gains the grid does not have are nought, not what lay beyond them.
    mixdown.snap (grid (2, 2, { 1.0f }));
    CHECK (juce::exactlyEqual (mixdown.gain (0, 1), 0.0f));
    CHECK (juce::exactlyEqual (mixdown.gain (1, 0), 0.0f));
    CHECK (juce::exactlyEqual (mixdown.gain (99, 0), 0.0f));
}

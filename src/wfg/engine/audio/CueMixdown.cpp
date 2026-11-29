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

#include <wfg/engine/audio/CueMixdown.h>

#include <algorithm>
#include <cstddef>

namespace wfg::audio
{
    CueMixdown::CueMixdown()
    {
        for (auto& target : targets)
            target.store (0.0f, std::memory_order_relaxed);

        prepare (48000.0, 0);
    }

    void CueMixdown::prepare (double sampleRate, int maxBlockSize)
    {
        /*  Allocated here and nowhere else: the one buffer the audio thread
            sums into, since the sides it writes are among the channels it
            reads. */
        scratch.setSize (maxWidth, std::max (0, maxBlockSize), false, true, false);

        const auto rate = sampleRate > 0.0 ? sampleRate : 1.0;

        for (std::size_t at = 0; at < cells; ++at)
        {
            smoothers[at].reset (rate, slewSeconds);
            smoothers[at].setCurrentAndTargetValue (targets[at].load (std::memory_order_relaxed));
        }
    }

    void CueMixdown::set (const MixdownSettings& settings) noexcept
    {
        const auto on = settings.on();
        const auto width = on ? std::clamp (settings.width, 1, maxWidth) : 0;
        const auto inputs = on ? std::clamp (settings.inputs, 0, maxInputs) : 0;

        /*  Every cell, so a grid made narrower or shorter leaves nothing of
            the one before it; the settings' own row width, which may be one
            where a cell row here is always two. */
        for (int input = 0; input < maxInputs; ++input)
            for (int side = 0; side < maxWidth; ++side)
            {
                auto value = 0.0f;

                if (input < inputs && side < width)
                {
                    const auto at = static_cast<std::size_t> (input) * static_cast<std::size_t> (settings.width)
                                      + static_cast<std::size_t> (side);

                    if (at < settings.gains.size())
                        value = settings.gains[at];
                }

                targets[cell (input, side)].store (value, std::memory_order_relaxed);
            }

        inputsTarget.store (inputs, std::memory_order_relaxed);
        widthTarget.store (width, std::memory_order_release);
    }

    void CueMixdown::snap (const MixdownSettings& settings) noexcept
    {
        set (settings);
        snapsAsked.fetch_add (1, std::memory_order_release);
    }

    float CueMixdown::gain (int input, int side) const noexcept
    {
        if (input < 0 || input >= maxInputs || side < 0 || side >= maxWidth)
            return 0.0f;

        return targets[cell (input, side)].load (std::memory_order_relaxed);
    }

    void CueMixdown::process (float* const* channels, int numChannels, int numSamples) noexcept WFG_AUDIO_THREAD
    {
        const auto width = std::clamp (widthTarget.load (std::memory_order_acquire), 0, maxWidth);

        /*  OFF: nothing read, nothing written. The voice is the voice it was
            before this stage existed. */
        if (width <= 0)
        {
            wasOn = false;
            return;
        }

        if (channels == nullptr || numChannels <= 0 || numSamples <= 0)
            return;

        const auto inputs = std::min ({ inputsTarget.load (std::memory_order_relaxed), numChannels, maxInputs });
        const auto sides = std::min (width, numChannels);

        /*  WHERE THE LEVELS START. An arm snaps them, the voice being silent;
            and a stage that was off has no level to glide from - its
            smoothers hold whatever the last mixdown left. Otherwise they
            glide. */
        const auto asked = snapsAsked.load (std::memory_order_acquire);
        const auto snapNow = asked != snapsSeen || ! wasOn;

        snapsSeen = asked;
        wasOn = true;

        for (int input = 0; input < inputs; ++input)
            for (int side = 0; side < sides; ++side)
            {
                const auto at = cell (input, side);
                const auto target = targets[at].load (std::memory_order_relaxed);

                if (snapNow)
                    smoothers[at].setCurrentAndTargetValue (target);
                else
                    smoothers[at].setTargetValue (target);
            }

        /*  In chunks no longer than the scratch buffer, rather than trusting
            a block to be no larger than prepare() was told: it should not be,
            and one that was would otherwise walk off the end of it. */
        const auto chunk = scratch.getNumSamples();

        if (chunk <= 0)
            return;

        for (int done = 0; done < numSamples;)
        {
            const auto frames = std::min (chunk, numSamples - done);

            for (int side = 0; side < sides; ++side)
            {
                auto* sum = scratch.getWritePointer (side);
                juce::FloatVectorOperations::clear (sum, frames);

                for (int input = 0; input < inputs; ++input)
                {
                    const auto* source = channels[input];

                    if (source == nullptr)
                        continue;

                    auto& smoother = smoothers[cell (input, side)];

                    if (smoother.isSmoothing())
                    {
                        for (int n = 0; n < frames; ++n)
                            sum[n] += source[done + n] * smoother.getNextValue();
                    }
                    else if (const auto steady = smoother.getCurrentValue(); ! juce::exactlyEqual (steady, 0.0f))
                    {
                        juce::FloatVectorOperations::addWithMultiply (sum, source + done, steady, frames);
                    }
                }
            }

            /*  Written only now: a side is also one of the channels read. */
            for (int side = 0; side < sides; ++side)
                if (channels[side] != nullptr)
                    juce::FloatVectorOperations::copy (channels[side] + done, scratch.getReadPointer (side), frames);

            done += frames;
        }

        /*  AND THE REST CLEARED: the file's other channels do not travel down
            the voice beside their own mixdown. */
        for (int channel = sides; channel < numChannels; ++channel)
            if (channels[channel] != nullptr)
                juce::FloatVectorOperations::clear (channels[channel], numSamples);
    }
}

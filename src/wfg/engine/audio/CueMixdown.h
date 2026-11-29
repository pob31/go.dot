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

#include <juce_audio_basics/juce_audio_basics.h>

#include <wfg/engine/audio/MixdownSettings.h>
#include <wfg/engine/rt/RtCheck.h>

#include <array>
#include <atomic>

/*  A voice's mixdown stage (namespace draft 156, BMM): a file wider than two
    summed to one channel or two by a grid of levels, at the HEAD of the voice
    - before the EQ, the dynamics and every plugin place.

    WHY AT THE HEAD. So that everything after it is handed a mono or a stereo
    cue and learns nothing new: a stereo reverb is fed two channels, a send
    has its pan or its width, a fade moves them, a surface shows its usual
    pages. Multiplied into the output matrix instead, the EQ and every plugin
    would have run on six channels, and a rig with fewer outputs than the file
    has channels would have dropped the rest before the matrix saw them
    (CueOutputPlugin copies as many inputs as it has outputs).

    WHAT IT DOES TO THE BUFFER. Reads as many of the file's channels as the
    grid has rows for, writes the sum to the first one or two, and CLEARS
    every channel after them - the file's other channels must not travel down
    the voice beside their own mixdown.

    OFF IS NOT TOUCHED. With no mixdown set, process() returns before it reads
    a sample: a voice whose cue is not a multichannel cue mixed down renders
    bit for bit what it rendered before this stage existed, which every render
    driver in the tree asserts.

    THREADS, as CueMatrix: every setter is callable from any thread and makes
    relaxed atomic stores; process() is the audio thread and allocates
    nothing, takes no lock and makes no syscall (PRD 4.2) - everything it
    touches is sized in prepare(), or is a member.

    SLEWED, LINEARLY, over CueMatrix's own fifty milliseconds, so a level
    changed under a sounding cue - an aim turned by hand - is a glide and not
    a step. Linear and never multiplicative, for CueMatrix's reason: half of
    these levels pass through nought. An arm snaps instead (snapToTargets),
    the voice being silent.
*/
namespace wfg::audio
{
    class CueMixdown
    {
    public:
        /** As many of a file's channels as any stage after this one carries. */
        static constexpr int maxInputs = 64;

        /** Mono or stereo: what a mixdown is to. */
        static constexpr int maxWidth = 2;

        static constexpr double slewSeconds = 0.05;

        CueMixdown();

        /** Sizes everything process() touches. Message thread; allocates. */
        void prepare (double sampleRate, int maxBlockSize);

        /*  The grid. Any thread. A width of nought, or no rows, switches the
            stage off; rows past maxInputs and gains past the grid are not
            read. Slewed towards from the next block. */
        void set (const MixdownSettings& settings) noexcept;

        /** set(), and the next block begins AT these levels: an arm, while the voice is silent. */
        void snap (const MixdownSettings& settings) noexcept;

        /** Whether a mixdown is set. Any thread. */
        bool isOn() const noexcept       { return widthTarget.load (std::memory_order_relaxed) > 0; }

        int width() const noexcept       { return widthTarget.load (std::memory_order_relaxed); }
        int inputs() const noexcept      { return inputsTarget.load (std::memory_order_relaxed); }

        /** The level a channel of the file is asked to arrive at, on a side. Any thread. */
        float gain (int input, int side) const noexcept;

        /*  The audio thread. `channels` is the voice's buffer, in place: as
            many of them as the file has, the first one or two written, the
            rest cleared. Off, nothing is read or written. */
        void process (float* const* channels, int numChannels, int numSamples) noexcept WFG_AUDIO_THREAD;

    private:
        static constexpr std::size_t cells = static_cast<std::size_t> (maxInputs) * static_cast<std::size_t> (maxWidth);

        static std::size_t cell (int input, int side) noexcept
        {
            return static_cast<std::size_t> (input) * static_cast<std::size_t> (maxWidth) + static_cast<std::size_t> (side);
        }

        std::array<std::atomic<float>, cells> targets;
        std::atomic<int> widthTarget { 0 };
        std::atomic<int> inputsTarget { 0 };

        /*  A snap asked for, counted, so one asked between two blocks is one
            the next block honours and no later one repeats. */
        std::atomic<int> snapsAsked { 0 };

        //  The audio thread's own.
        std::array<juce::LinearSmoothedValue<float>, cells> smoothers;
        juce::AudioBuffer<float> scratch;
        int snapsSeen = 0;
        bool wasOn = false;

        JUCE_DECLARE_NON_COPYABLE (CueMixdown)
    };
}

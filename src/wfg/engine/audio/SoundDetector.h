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
    A SOUND THAT PRESSES A CUE, HEARD (namespace draft §168, ST.0).

    One detector a sound trigger: it follows the level of whatever its trigger
    listens to - an input, an aux, an output, found for each block by the host
    through a KeyReader as an effect's key is (§141) - and says when that level
    rises through the trigger's start level and when it falls back below its
    reset level. Saying is all it does. Whether a rise presses anything is the
    tick's to decide (BQO): its bank armed, the show not paused, the trigger
    switched on. Nothing starts a sound here.

    THE LEVEL IS A PEAK FOLLOWER (BRI): up at once, down over 20 ms. A raw
    sample falls through any reset at every zero crossing - a low note would
    press and let go a hundred times a second - and an average would answer a
    snare's attack a few milliseconds late. The follower reads the loudest of
    the block's channels at each sample, so a stereo source presses when
    either side does.

    TWO LEVELS, ONE STATE (BRF, BRH). Low, the follower reaching the start
    level is a RISE, said with the sample it happened on, and the detector is
    high. High, the follower falling below the reset level is a FALL, and the
    detector is low again, ready. A reset above the start is read as the start
    (the problem is said elsewhere, by the trigger's validation): the two then
    act as one level, and the follower's 20 ms is the only thing between a
    press and the next.

    ALWAYS LISTENING (BRJ): the host runs every detector whose trigger exists,
    armed or not, so the meter moves while somebody sets the levels before the
    bank is armed - and so a source that is loud when its bank arms is ALREADY
    high and presses only once it has fallen and risen again (BRK), with no
    special case. Pause is the one place that needs one: the graph does not run
    while held, and a source that was quiet at Pause and loud at Play would
    rise on Play's first block. `holdHigh` asks for the detector to be treated
    as high from its next block - the tick asks on Play - so it presses only
    after a fall, as BRK says.

    THE OUTBOX is the LtcDecoder's shape: a single producer (the audio thread,
    every detector of the host writing into the one outbox it is given) and a
    single consumer (the tick), two atomics and no lock. Full, it drops the
    NEWEST crossing and counts it. Each entry carries the detector's slot and
    the SERIAL its levels were set under, so a crossing heard under levels the
    tick has since replaced - or by a slot since given to another trigger -
    is recognised and let go rather than acted on.

    THE AUDIO THREAD (PRD §4.2): `process` allocates nothing, locks nothing,
    throws nothing and logs nothing. Levels arrive as linear gains through
    relaxed atomics, read once a block; the peak leaves through one atomic the
    tick exchanges for nought. STD ONLY, so the tests drive it without JUCE.
*/

#include <wfg/engine/rt/RtCheck.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wfg::audio
{
    /*  ONE CROSSING: which detector, under which levels, on which sample of
        Go.dot's count, and which way. */
    struct SoundHeard
    {
        std::uint32_t slot = 0;
        std::uint32_t serial = 0;
        std::int64_t sample = 0;
        bool rise = false;
    };

    //==============================================================================
    /*  THE CROSSINGS OF EVERY DETECTOR OF ONE HOST, on their way to the tick. */
    class SoundOutbox
    {
    public:
        static constexpr std::size_t size = 256;

        /*  THE AUDIO THREAD: one crossing in, or counted when the outbox is
            full - the newest dropped, so what waits stays in order. */
        void post (const SoundHeard& heard) noexcept WFG_AUDIO_THREAD
        {
            const auto tail = outTail.load (std::memory_order_relaxed);

            if (tail - outHead.load (std::memory_order_acquire) >= static_cast<std::uint32_t> (size))
            {
                dropped.fetch_add (1, std::memory_order_relaxed);
                return;
            }

            entries[tail % static_cast<std::uint32_t> (size)] = heard;
            outTail.store (tail + 1, std::memory_order_release);
        }

        /*  THE TICK THREAD: every crossing waiting, oldest first, into `out`,
            which is cleared first and is the caller's - reserved once, so a
            show's steady state allocates nothing here. How many. */
        std::size_t take (std::vector<SoundHeard>& out)
        {
            out.clear();

            auto head = outHead.load (std::memory_order_relaxed);
            const auto tail = outTail.load (std::memory_order_acquire);

            for (; head != tail; ++head)
                out.push_back (entries[head % static_cast<std::uint32_t> (size)]);

            outHead.store (head, std::memory_order_release);
            return out.size();
        }

        /** Any thread: crossings a full outbox let go of, never reset. */
        std::uint32_t droppedCount() const noexcept { return dropped.load (std::memory_order_relaxed); }

    private:
        std::array<SoundHeard, size> entries {};
        std::atomic<std::uint32_t> outHead { 0 }, outTail { 0 };
        std::atomic<std::uint32_t> dropped { 0 };
    };

    //==============================================================================
    class SoundDetector
    {
    public:
        /*  How long the follower takes to come down, in seconds (BRI): to a
            third or so of where it was (1/e) in this time, as an RC does. */
        static constexpr double releaseSeconds = 0.020;

        /*  Message thread, before blocks run, and again when the rate changes:
            the follower's fall for this rate, and the detector low and quiet. */
        void prepare (double sampleRate) noexcept
        {
            const auto rate = sampleRate > 0.0 ? sampleRate : 48000.0;
            fall = static_cast<float> (std::exp (-1.0 / (releaseSeconds * rate)));
            follower = 0.0f;
            high = false;
            heldSeen = heldAsked.load (std::memory_order_relaxed);
        }

        /*  Any thread but the audio one: the two levels, linear, and the
            serial every crossing heard under them carries. A serial of
            nought listens to nothing - the slot is free. */
        void setLevels (float startGain, float resetGain, std::uint32_t serialToUse) noexcept
        {
            startLevel.store (startGain, std::memory_order_relaxed);
            resetLevel.store (resetGain, std::memory_order_relaxed);
            serial.store (serialToUse, std::memory_order_release);
        }

        std::uint32_t currentSerial() const noexcept { return serial.load (std::memory_order_acquire); }

        /*  Any thread: treat the source as high from the next block, so it
            presses only after it has fallen below reset (BRK) - asked on Play
            after Pause. A count rather than a flag, so two asks between two
            blocks are not lost and the audio thread never writes it. */
        void holdHigh() noexcept { heldAsked.fetch_add (1, std::memory_order_relaxed); }

        /*  The tick: the follower's loudest over the time since the last take,
            linear, and nought for the next. */
        float takePeak() noexcept { return peak.exchange (0.0f, std::memory_order_relaxed); }

        /*  THE AUDIO THREAD: one block of the source - `channels` pointers of
            `samples` each, none to listen to silence - whose first sample is
            `blockStart` on Go.dot's count. Crossings go to `outbox` as
            detector `slot`. */
        void process (const float* const* channels, int numChannels, int samples,
                      std::int64_t blockStart, std::uint32_t slot, SoundOutbox& outbox) noexcept WFG_AUDIO_THREAD
        {
            const auto underSerial = serial.load (std::memory_order_acquire);

            if (underSerial == 0 || samples <= 0)
                return;

            if (const auto asked = heldAsked.load (std::memory_order_relaxed); asked != heldSeen)
            {
                heldSeen = asked;
                high = true;
            }

            const auto start = startLevel.load (std::memory_order_relaxed);
            const auto reset = std::min (resetLevel.load (std::memory_order_relaxed), start);

            auto loudest = 0.0f;

            for (int n = 0; n < samples; ++n)
            {
                auto here = 0.0f;

                for (int channel = 0; channel < numChannels; ++channel)
                    if (const auto* data = channels[channel]; data != nullptr)
                        here = std::max (here, std::abs (data[n]));

                follower = here > follower ? here : follower * fall;
                loudest = std::max (loudest, follower);

                if (! high && follower >= start)
                {
                    high = true;
                    outbox.post ({ slot, underSerial, blockStart + n, true });
                }
                else if (high && follower < reset)
                {
                    high = false;
                    outbox.post ({ slot, underSerial, blockStart + n, false });
                }
            }

            /*  Denormals: a follower falling for ever towards nought would
                reach them in a few seconds of silence. Go.dot sets flush to
                zero on the audio thread, but a test may not, and nought is the
                same answer. */
            if (follower < 1.0e-9f)
                follower = 0.0f;

            if (loudest > peak.load (std::memory_order_relaxed))
                peak.store (loudest, std::memory_order_relaxed);
        }

    private:
        //  The audio thread's own.
        float fall = 0.0f;
        float follower = 0.0f;
        bool high = false;
        std::uint32_t heldSeen = 0;

        //  Written elsewhere, read here once a block.
        std::atomic<float> startLevel { 1.0f }, resetLevel { 1.0f };
        std::atomic<std::uint32_t> serial { 0 };
        std::atomic<std::uint32_t> heldAsked { 0 };

        //  Read by the tick.
        std::atomic<float> peak { 0.0f };
    };
}

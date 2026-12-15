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

/*
    A SOUND THAT PRESSES A CUE, HEARD (namespace draft §168, ST.0): the
    detector alone, pure - a rise said on its own sample, the reset level
    between two presses, a reset above the start read as the start, the
    follower's 20 ms, a held source that must fall first, levels replaced and a
    slot let go, a full outbox counted, the meter, and every block under the
    real-time check.

    Every rig runs blocks of 128 from sample nought at 48 kHz, as the host's
    smallest block does, so a crossing written at sample `s` of the source
    lands inside a block as a real one would.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/audio/SoundDetector.h>
#include <wfg/engine/rt/RtCheck.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

using namespace wfg;

namespace
{
    constexpr double rate = 48000.0;
    constexpr int block = 128;

    float gainOf (double decibels)
    {
        return static_cast<float> (std::pow (10.0, decibels / 20.0));
    }

    /*  A detector with a trigger's levels, fed a whole source in blocks of
        128, every block under the real-time check. */
    struct Rig
    {
        audio::SoundDetector detector;
        audio::SoundOutbox outbox;
        std::vector<audio::SoundHeard> heard;
        std::int64_t at = 0;

        explicit Rig (double startDb = -20.0, double resetDb = -30.0, std::uint32_t serial = 1)
        {
            detector.prepare (rate);
            detector.setLevels (gainOf (startDb), gainOf (resetDb), serial);
            heard.reserve (audio::SoundOutbox::size);
        }

        void feed (const std::vector<float>& left, const std::vector<float>* right = nullptr)
        {
            for (std::size_t first = 0; first < left.size(); first += block)
            {
                const auto samples = static_cast<int> (std::min<std::size_t> (block, left.size() - first));
                const float* channels[2] { left.data() + first,
                                           right != nullptr ? right->data() + first : nullptr };

                const rt::ScopedRealtimeCheck inside { rt::Region::ours };
                detector.process (channels, right != nullptr ? 2 : 1, samples, at, 7u, outbox);
                at += samples;
            }
        }

        std::vector<audio::SoundHeard> take()
        {
            outbox.take (heard);
            return heard;
        }
    };

    //  Silence, then a click of `level` for `length` samples at `onset`.
    std::vector<float> clickAt (std::size_t total, std::size_t onset, std::size_t length, float level)
    {
        std::vector<float> samples (total, 0.0f);

        for (std::size_t n = onset; n < std::min (total, onset + length); ++n)
            samples[n] = (n % 2 == 0) ? level : -level;

        return samples;
    }
}

TEST_CASE ("sound trigger: a rise is said on the sample it crosses, and its fall once below reset (§168, BRF, BRI)")
{
    const auto violationsBefore = rt::violations();

    Rig rig;
    rig.feed (clickAt (4800, 1000, 64, 0.5f));      // -6 dB, a sixty-four-sample click

    const auto heard = rig.take();
    REQUIRE (heard.size() == 2);

    CHECK (heard[0].rise);
    CHECK (heard[0].sample == 1000);
    CHECK (heard[0].slot == 7u);
    CHECK (heard[0].serial == 1u);

    /*  The follower comes down from 0.5 to the reset's 0.0316 over about
        2.76 time constants of 20 ms: some 55 ms, or 2,650 samples, after the
        click's last sample. */
    CHECK_FALSE (heard[1].rise);
    const auto fallAfter = heard[1].sample - (1000 + 63);
    CHECK (fallAfter > 2400);
    CHECK (fallAfter < 2900);

    CHECK (rt::violations() == violationsBefore);
}

TEST_CASE ("sound trigger: a sound that stays above reset presses once, however long it rings (§168, BRH)")
{
    Rig rig;

    //  A sound well above start, then dropping to -25 dB - between the two levels - for half a second.
    auto source = clickAt (48000, 1000, 2000, 0.5f);

    for (std::size_t n = 3000; n < 27000; ++n)
        source[n] = (n % 2 == 0) ? gainOf (-25.0) : -gainOf (-25.0);

    rig.feed (source);
    const auto heard = rig.take();

    REQUIRE (heard.size() == 2);
    CHECK (heard[0].rise);
    CHECK (heard[0].sample == 1000);
    CHECK_FALSE (heard[1].rise);
    CHECK (heard[1].sample > 27000);                // only once the ringing stops
}

TEST_CASE ("sound trigger: a second click after the fall presses again, one before it does not (§168, BRF)")
{
    Rig rig;

    auto source = clickAt (48000, 1000, 32, 0.5f);

    //  Inside the 55 ms the follower takes to fall: no second press.
    for (std::size_t n = 2000; n < 2032; ++n)
        source[n] = 0.5f;

    //  Well after it: a second press.
    for (std::size_t n = 20000; n < 20032; ++n)
        source[n] = 0.5f;

    rig.feed (source);
    const auto heard = rig.take();

    REQUIRE (heard.size() == 4);
    CHECK (heard[0].rise);
    CHECK (heard[0].sample == 1000);
    CHECK_FALSE (heard[1].rise);
    CHECK (heard[2].rise);
    CHECK (heard[2].sample == 20000);
    CHECK_FALSE (heard[3].rise);
}

TEST_CASE ("sound trigger: the loudest channel is the level, so either side of a pair presses (§168, BRI)")
{
    Rig rig;

    const std::vector<float> left (4800, 0.0f);
    const auto right = clickAt (4800, 640, 16, 0.5f);

    rig.feed (left, &right);
    const auto heard = rig.take();

    REQUIRE_FALSE (heard.empty());
    CHECK (heard[0].rise);
    CHECK (heard[0].sample == 640);
}

TEST_CASE ("sound trigger: a reset above the start is read as the start (§168, BRF)")
{
    Rig rig (-20.0, -10.0);                         // reset louder than start

    rig.feed (clickAt (48000, 1000, 32, 0.5f));
    const auto heard = rig.take();

    /*  One level: the click rises through -20 dB and the follower falls
        back below -20 dB - not -10 dB, which would have let go of it on the
        click's own way up. */
    REQUIRE (heard.size() == 2);
    CHECK (heard[0].rise);
    CHECK_FALSE (heard[1].rise);

    const auto fallAfter = heard[1].sample - (1000 + 31);
    CHECK (fallAfter > 1000);                       // about 32 ms at 20 ms a third, from -6 dB to -20 dB
    CHECK (fallAfter < 1800);
}

TEST_CASE ("sound trigger: a quiet source says nothing, and a slot with serial nought listens to nothing (§168, BRJ)")
{
    Rig quiet;
    quiet.feed (clickAt (4800, 1000, 64, gainOf (-24.0)));
    CHECK (quiet.take().empty());

    Rig freeSlot (-20.0, -30.0, 0);
    freeSlot.feed (clickAt (4800, 1000, 64, 0.5f));
    CHECK (freeSlot.take().empty());
    CHECK (freeSlot.detector.takePeak() == doctest::Approx (0.0f));
}

TEST_CASE ("sound trigger: held high on Play, a loud source presses only after it has fallen (§168, BRK)")
{
    Rig rig;

    rig.feed (std::vector<float> (1280, 0.0f));     // quiet at Pause...
    rig.detector.holdHigh();                        // ...Play asks for high

    auto source = clickAt (24000, 0, 600, 0.5f);    // loud on Play's first block
    for (std::size_t n = 12000; n < 12032; ++n)
        source[n] = 0.5f;                           // and a click after it has fallen

    rig.feed (source);
    const auto heard = rig.take();

    REQUIRE (heard.size() == 3);
    CHECK_FALSE (heard[0].rise);                    // the fall it had to wait for
    CHECK (heard[1].rise);
    CHECK (heard[1].sample == 1280 + 12000);
    CHECK_FALSE (heard[2].rise);
}

TEST_CASE ("sound trigger: crossings carry the serial they were heard under (§168, ST.0)")
{
    Rig rig;

    rig.feed (clickAt (4800, 100, 32, 0.5f));
    rig.detector.setLevels (gainOf (-20.0), gainOf (-30.0), 2u);
    rig.feed (clickAt (4800, 100, 32, 0.5f));

    const auto heard = rig.take();
    REQUIRE (heard.size() == 4);
    CHECK (heard[0].serial == 1u);
    CHECK (heard[1].serial == 1u);
    CHECK (heard[2].serial == 2u);
    CHECK (heard[2].sample == 4800 + 100);
    CHECK (heard[3].serial == 2u);
}

TEST_CASE ("sound trigger: a full outbox drops the newest crossing and counts it (§168, ST.0)")
{
    Rig rig (-20.0, -20.0);

    //  Far more clicks than the outbox holds, nothing taken between them.
    const auto clicks = audio::SoundOutbox::size;     // each one a rise and a fall
    std::vector<float> source (clicks * 4000, 0.0f);

    for (std::size_t c = 0; c < clicks; ++c)
        for (std::size_t n = 0; n < 16; ++n)
            source[c * 4000 + n] = 0.5f;

    rig.feed (source);

    CHECK (rig.outbox.droppedCount() == static_cast<std::uint32_t> (clicks));

    const auto heard = rig.take();
    REQUIRE (heard.size() == audio::SoundOutbox::size);
    CHECK (heard.front().rise);
    CHECK (heard.front().sample == 0);              // the oldest kept
}

TEST_CASE ("sound trigger: the meter is the follower's loudest since it was last read (§168, BRJ)")
{
    Rig rig;

    rig.feed (clickAt (1280, 300, 8, 0.25f));
    CHECK (rig.detector.takePeak() == doctest::Approx (0.25f));
    CHECK (rig.detector.takePeak() == doctest::Approx (0.0f));

    rig.feed (std::vector<float> (128, 0.0f));
    CHECK (rig.detector.takePeak() < 0.25f);         // falling, not held
}

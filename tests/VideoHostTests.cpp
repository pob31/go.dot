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

/*  PHASE 8a'S RENDERER AND WHAT IT IS TOLD (namespace draft 35.4, 35.7).

    Three parts with no screen and no process: the region's protocol laid out
    in plain memory - a layer shown, pointed, removed and let go, the
    configuration written and read back, text cut to its field; the clock
    estimate on a made-up clock - jitter averaged out, a drift followed, a jump
    taken as a new start; and the compositor's arithmetic - the stack's order
    and the blend in display space.

    And the whole loop, for real: the host starts a renderer with no window -
    this test binary, under the verb the engine uses - which reads the scene
    off the region at the clock the host writes, and says what colour the
    middle of a canvas is. Asked to leave, it is started again, and draws the
    same picture again from the same region (VC).
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "HapMovieWriter.h"
#include "TestSupport.h"

#include <wfg/client/model/Text.h>
#include <wfg/engine/Engine.h>
#include <wfg/engine/audio/MediaAnalyser.h>
#include <wfg/engine/audio/MediaInfo.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/DcaTable.h>
#include <wfg/engine/cue/ListState.h>
#include <wfg/engine/cue/LiveRows.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/log/EventLog.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/ParameterTree.h>
#include <wfg/engine/tree/TreeCommands.h>
#include <wfg/engine/tree/Touches.h>
#include <wfg/engine/document/Bundle.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/video/Compositor.h>
#include <wfg/engine/video/Displays.h>
#include <wfg/engine/video/Ffmpeg.h>
#include <wfg/engine/video/Geometry.h>
#include <wfg/engine/video/Key.h>
#include <wfg/engine/video/Mapping.h>
#include <wfg/engine/video/Movie.h>
#include <wfg/engine/video/MovieEditRender.h>
#include <wfg/engine/video/PipedChild.h>
#include <wfg/engine/video/RegionSink.h>
#include <wfg/engine/video/Strip.h>
#include <wfg/engine/clock/ClockEstimate.h>
#include <wfg/engine/video/VideoClock.h>
#include <wfg/engine/video/VideoHost.h>
#include <wfg/engine/video/VideoRamp.h>
#include <wfg/engine/video/VideoRegion.h>

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

using namespace wfg;

namespace
{
    /*  A region in plain memory, zeroed and stamped as the host stamps one. */
    struct Memory
    {
        Memory() : bytes (video::region::regionBytes(), 0)
        {
            region = new (bytes.data()) video::region::Region {};
            video::region::stamp (*region);
        }

        std::vector<char> bytes;
        video::region::Region* region = nullptr;
    };

    std::vector<video::region::LayerReading> layersOf (const video::region::Region& r)
    {
        std::vector<video::region::LayerReading> out;

        for (const auto& slot : r.layers)
        {
            video::region::LayerReading layer;

            if (video::region::readLayer (slot, layer))
                out.push_back (std::move (layer));
        }

        return out;
    }

    video::LayerSpec fill (const char* id, const char* canvas, int layer, std::uint64_t order, std::uint32_t paint)
    {
        video::LayerSpec spec;
        spec.id = id;
        spec.canvas = canvas;
        spec.layer = layer;
        spec.order = order;
        spec.source = "fill";
        spec.paint = paint;
        return spec;
    }
}

//==============================================================================
TEST_CASE ("video region: a layer shown, pointed, removed and let go, as the renderer reads it")
{
    Memory memory;
    auto& r = *memory.region;
    REQUIRE (video::region::looksValid (r));

    video::RegionSink sink { r };

    sink.show (fill ("RUN00001", "CANVAS01", 2, 7, 0x2040A0));
    sink.opacity ("RUN00001", { 1000, 0.0 });
    sink.opacity ("RUN00001", { 49000, 1.0 });

    auto layers = layersOf (r);
    REQUIRE (layers.size() == 1);
    CHECK (layers[0].id == "RUN00001");
    CHECK (layers[0].canvas == "CANVAS01");
    CHECK (layers[0].layer == 2);
    CHECK (layers[0].order == 7u);
    CHECK (layers[0].source == video::region::Source::fill);
    CHECK (layers[0].paint == 0x2040A0u);
    REQUIRE (layers[0].ring (video::Property::opacity).count == 2);
    CHECK (layers[0].ring (video::Property::opacity).points[1].sample == 49000);
    CHECK (layers[0].removeAt == video::region::notRemoved);
    CHECK (video::opacityOf (layers[0], 25000) == doctest::Approx (0.5));

    /*  A POINT FOR A LAYER NOBODY SHOWED goes nowhere. */
    sink.opacity ("NOBODY01", { 0, 1.0 });
    CHECK (layersOf (r).size() == 1);

    /*  REMOVED AT A SAMPLE: still there until then, gone from it, and held
        until the clock has passed it by the margin. */
    sink.remove ("RUN00001", 90000);
    layers = layersOf (r);
    REQUIRE (layers.size() == 1);
    CHECK (layers[0].removeAt == 90000);
    CHECK (video::opacityOf (layers[0], 89999) == doctest::Approx (1.0));
    CHECK (video::opacityOf (layers[0], 90000) == doctest::Approx (0.0));

    sink.release (100000, 48000);
    CHECK (layersOf (r).size() == 1);
    sink.release (140000, 48000);
    CHECK (layersOf (r).empty());
    CHECK (sink.held() == 0);

    /*  REMOVED NOW, and a clear: both let go at once. */
    sink.show (fill ("RUN00002", "CANVAS01", 0, 8, 0xFFFFFF));
    sink.show (fill ("RUN00003", "CANVAS01", 0, 9, 0x000000));
    sink.remove ("RUN00002", -1);
    CHECK (layersOf (r).size() == 1);
    sink.clear();
    CHECK (layersOf (r).empty());

    /*  THE RING HOLDS THE LAST POINTS, oldest first. */
    sink.show (fill ("RUN00004", "CANVAS01", 0, 10, 0xFFFFFF));

    for (int n = 0; n < 300; ++n)
        sink.opacity ("RUN00004", { n * 960, 1.0 });

    layers = layersOf (r);
    REQUIRE (layers.size() == 1);
    const auto& opacities = layers[0].ring (video::Property::opacity);
    CHECK (opacities.count == video::region::pointsPerLayer);
    CHECK (opacities.points[0].sample == (300 - static_cast<int> (video::region::pointsPerLayer)) * 960);
    CHECK (opacities.points[video::region::pointsPerLayer - 1].sample == 299 * 960);

    /*  A RING PER VALUE: three hundred points of a scale fade push out no
        opacity point - the picture stays where its own last point left it. */
    sink.show (fill ("RUN00005", "CANVAS01", 0, 11, 0xFFFFFF));
    sink.opacity ("RUN00005", { 0, 0.75 });

    for (int n = 0; n < 300; ++n)
        sink.move ("RUN00005", video::Property::scale, { n * 960, 100.0 + n });

    for (const auto& layer : layersOf (r))
        if (layer.id == "RUN00005")
        {
            CHECK (layer.ring (video::Property::opacity).count == 1);
            CHECK (video::opacityOf (layer, 1000000) == doctest::Approx (0.75));
            CHECK (video::valueOf (layer, video::Property::scale, 299 * 960, 100.0) == doctest::Approx (399.0));
        }
}

TEST_CASE ("video region: a count a writer died holding is put right by the next writer's first write, and the readout reads again (audit 2026-12-24, A31)")
{
    /*  The audit: "A renderer killed in the middle of a write leaves that
        readout unreadable." The region is one file for every renderer the
        engine starts; the count the dead one left odd made the next one's
        writes begin even and end odd, for good. */
    std::atomic<std::uint32_t> seq { 0 };
    int value = 0;
    int read = -1;
    const auto reads = [&] { return video::region::readConsistent (seq, [&] { read = value; }, 4); };

    //  An ordinary write: odd while it is made, even after, and read.
    video::region::beginWrite (seq);
    CHECK ((seq.load() & 1u) == 1u);
    CHECK_FALSE (reads());
    value = 7;
    video::region::endWrite (seq);
    CHECK ((seq.load() & 1u) == 0u);
    REQUIRE (reads());
    CHECK (read == 7);

    //  A WRITER KILLED BETWEEN THE TWO: the count stays odd, and a reader is refused what was half written.
    video::region::beginWrite (seq);
    value = 8;
    const auto left = seq.load();
    CHECK ((left & 1u) == 1u);
    CHECK_FALSE (reads());

    //  THE NEXT WRITER, on the same count: odd while it writes - not even - and even when it is done.
    video::region::beginWrite (seq);
    CHECK (seq.load() == left);
    CHECK_FALSE (reads());
    value = 9;
    video::region::endWrite (seq);
    CHECK (seq.load() == left + 1u);
    REQUIRE (reads());
    CHECK (read == 9);

    //  And from then on as ever: a second write of that writer's is read too.
    video::region::beginWrite (seq);
    value = 10;
    video::region::endWrite (seq);
    REQUIRE (reads());
    CHECK (read == 10);
}

TEST_CASE ("video region: the configuration written whole and read back, and text cut to its field")
{
    Memory memory;
    auto& r = *memory.region;

    std::vector<video::region::CanvasReading> canvases { { "CANVAS01", 3840, 2160 }, { "CANVAS02", 1920, 1080 } };
    std::vector<video::region::OutputReading> outputs { { "OUTPUT01", "CANVAS01", "Face", "EPSON PJ", "\\\\?\\DISPLAY#EPS", true, false, {}, {}, {} } };

    video::region::writeConfig (r, canvases, outputs);

    video::region::ConfigReading read;
    REQUIRE (video::region::readConfig (r, read));
    REQUIRE (read.canvases.size() == 2);
    CHECK (read.canvases[0].width == 3840);
    CHECK (read.canvases[1].id == "CANVAS02");
    REQUIRE (read.outputs.size() == 1);
    CHECK (read.outputs[0].display == "EPSON PJ");
    CHECK (read.outputs[0].canvas == "CANVAS01");
    CHECK (read.outputs[0].enabled);
    CHECK_FALSE (read.outputs[0].grid);

    //  The alignment grid (§68, ANX), read back as written.
    outputs[0].grid = true;
    video::region::writeConfig (r, canvases, outputs);
    REQUIRE (video::region::readConfig (r, read));
    CHECK (read.outputs[0].grid);
    CHECK_FALSE (read.outputs[0].testPattern);

    /*  A NAME LONGER THAN ITS FIELD is cut, never run over. */
    char field[8];
    video::region::writeText (field, "a much longer name");
    CHECK (video::region::readText (field) == "a much ");

    /*  And the clock pair, read whole. */
    video::region::writeClock (r, 123456, 987654321, 48000);
    const auto clock = video::region::readClock (r);
    CHECK (clock.sample == 123456);
    CHECK (clock.nanos == 987654321);
    CHECK (clock.sampleRate == 48000);
    CHECK (clock.heldAt == -1);

    /*  AND WHERE THE SHOW WILL STAND, held (PRD §3.34): said with the pair. */
    video::region::writeClock (r, 123456, 987654321, 48000, 130000);
    CHECK (video::region::readClock (r).heldAt == 130000);
}

TEST_CASE ("video region: a freshly stamped region is not held - a zeroed field would read held at nought")
{
    auto region = std::make_unique<video::region::Region>();
    std::memset (static_cast<void*> (region.get()), 0, sizeof (video::region::Region));
    video::region::stamp (*region);
    CHECK (video::region::readClock (*region).heldAt == -1);
}

TEST_CASE ("video clock: forgotten after a hold, the line starts again from the next pair - not a pause slewed out over seconds")
{
    /*  PRD §3.34. The count stood 0.2 s while the steady clock went on: a
        quarter of a second is under the jump that starts a line again, so
        without `forget` the estimate would read 0.2 s ahead and creep back. */
    video::ClockEstimate estimate;
    constexpr int rate = 48000;

    for (std::int64_t at = 0; at <= 1'000'000'000; at += 20'000'000)
        estimate.feed (at * rate / 1'000'000'000, at, rate);

    estimate.forget();
    CHECK_FALSE (estimate.hasStarted());

    //  Held from 1 s to 1.2 s: the count goes on from 48000 at 1.2 s.
    estimate.feed (48000, 1'200'000'000, rate);
    CHECK (estimate.sampleAt (1'200'000'000) == 48000);
    CHECK (estimate.sampleAt (1'220'000'000) == 48960);
}

TEST_CASE ("video region: a layer read while it is being written is the one that was there, and never another cue's (proofread 2026-12-28, 03-pictures 6)")
{
    Memory memory;
    auto& r = *memory.region;
    video::RegionSink sink (r);
    auto& slot = r.layers[0];

    //  The identifier a reader sees there, "" for none.
    const auto seen = [&slot] (video::region::LayerKeeper& keeper)
    {
        const auto* layer = keeper.read (slot);
        return layer != nullptr ? layer->id : std::string {};
    };

    video::region::LayerKeeper keeper;
    CHECK (seen (keeper) == "");

    sink.show (fill ("RUN00001", "CANVAS01", 0, 1, 0xFFFFFF));
    CHECK (seen (keeper) == "RUN00001");

    //  In the middle of an edit: as it was; and as it is, once written.
    video::region::beginWrite (slot.seq);
    slot.paint.store (0x102030u, std::memory_order_relaxed);
    REQUIRE (seen (keeper) == "RUN00001");
    CHECK (keeper.read (slot)->paint == 0xFFFFFFu);

    //  A renderer started again in the middle of it has nothing to go by.
    video::region::LayerKeeper fresh;
    CHECK (seen (fresh) == "");

    video::region::endWrite (slot.seq);
    REQUIRE (seen (keeper) == "RUN00001");
    CHECK (keeper.read (slot)->paint == 0x102030u);

    SUBCASE ("let go of, and another cue half written into its place: nothing")
    {
        sink.remove ("RUN00001", -1);
        video::region::beginWrite (slot.seq);
        slot.used.store (1, std::memory_order_relaxed);
        CHECK (seen (keeper) == "");
        video::region::writeText (slot.id, "RUN00002");
        CHECK (seen (keeper) == "");
        video::region::endWrite (slot.seq);
        CHECK (seen (keeper) == "RUN00002");
    }

    SUBCASE ("seen free, it is forgotten")
    {
        sink.clear();
        CHECK (seen (keeper) == "");
        sink.show (fill ("RUN00001", "CANVAS01", 0, 1, 0xFFFFFF));
        video::region::beginWrite (slot.seq);
        CHECK (seen (keeper) == "");
        video::region::endWrite (slot.seq);
    }

    SUBCASE ("the list to read ahead, asked for while it is written, is left as it was")
    {
        video::region::writePrepared (r, { { "/show/media/still.png" } });
        std::vector<video::Preload> items;
        std::uint32_t under = 0;
        REQUIRE (video::region::readPrepared (r, items, under));
        const auto before = under;

        video::region::beginWrite (r.preparedSeq);
        r.preparedCount.store (0, std::memory_order_relaxed);
        CHECK_FALSE (video::region::readPrepared (r, items, under));
        CHECK (items.size() == 1);
        CHECK (under == before);

        video::region::endWrite (r.preparedSeq);
        CHECK (video::region::readPrepared (r, items, under));
        CHECK (items.empty());
        CHECK (under != before);
    }
}

TEST_CASE ("video region: what to read ahead and what the renderer holds of it, both ways, cut to the region's room")
{
    Memory memory;
    auto& r = *memory.region;

    /*  FORTY NAMED, THIRTY-TWO KEPT, in their order - a movie with its second
        and its way (namespace draft §48). */
    std::vector<video::Preload> items;

    for (int n = 0; n < 40; ++n)
        items.push_back ({ "/show/media/still" + std::to_string (n) + ".png" });

    items[1] = { "/show/media/clip.mov", true, 2.5, -1 };

    video::region::writePrepared (r, items);

    std::uint32_t under = 0;
    const auto read = video::region::readPrepared (r, &under);
    REQUIRE (read.size() == static_cast<std::size_t> (video::region::maxPrepared));
    CHECK (under == r.preparedSeq.load());
    CHECK (read[0].path == "/show/media/still0.png");
    CHECK_FALSE (read[0].movie);
    CHECK (read[1].movie);
    CHECK (read[1].seconds == doctest::Approx (2.5));
    CHECK (read[1].direction == -1);
    CHECK (read.back().path == "/show/media/still31.png");

    /*  THE ANSWER, whole, naming the list it answers; a problem longer than
        its field is cut. */
    const std::string longProblem (400, 'x');
    video::region::writeHeld (r, under, { { "/show/media/still0.png", video::region::HeldState::ready },
                                          { "/show/media/clip.mov", video::region::HeldState::failed, longProblem } });

    std::vector<video::region::HeldReading> held;
    std::uint32_t answers = 0;
    REQUIRE (video::region::readHeld (r, held, answers));
    CHECK (answers == under);
    REQUIRE (held.size() == 2);
    CHECK (held[0].state == video::region::HeldState::ready);
    CHECK (held[1].state == video::region::HeldState::failed);
    CHECK (held[1].problem.size() == static_cast<std::size_t> (video::region::textChars - 1));

    /*  A LIST WRITTEN SINCE is a question the answer above is not to. */
    video::region::writePrepared (r, { { "/show/media/other.png" } });
    CHECK (r.preparedSeq.load() != answers);
}

TEST_CASE ("video clock: jitter averaged out, a drift followed, a jump taken as a new start")
{
    /*  A CLOCK READ BY A THREAD THAT WAKES WHEN IT WAKES, off a counter that
        moves a block at a time: each pair up to a 256-sample block late and up
        to two milliseconds off its time. The estimate stays within a fraction
        of a block of the truth. */
    video::ClockEstimate estimate;

    constexpr int rate = 48000;
    const auto truth = [] (std::int64_t nanos, double ratio)
    {
        return static_cast<std::int64_t> (static_cast<double> (nanos) * 1.0e-9 * rate * ratio);
    };

    std::uint32_t seed = 12345;
    const auto random = [&seed] { seed = seed * 1664525u + 1013904223u; return static_cast<double> (seed >> 8) / 16777216.0; };

    std::int64_t nanos = 1'000'000'000;

    for (int tick = 0; tick < 2000; ++tick, nanos += 20'000'000)
    {
        const auto readAt = nanos + static_cast<std::int64_t> (random() * 2.0e6);
        const auto counter = truth (readAt, 1.0) / 256 * 256;
        estimate.feed (counter, readAt, rate);
    }

    const auto error = std::abs (static_cast<double> (estimate.sampleAt (nanos) - truth (nanos, 1.0)));
    CHECK (error < 256.0);

    /*  A SECOND CRYSTAL 100 ppm FAST: followed, not slid away from. */
    video::ClockEstimate drifting;

    for (std::int64_t at = 0; at < 120'000'000'000LL; at += 20'000'000)
        drifting.feed (truth (at, 1.0001), at, rate);

    CHECK (std::abs (static_cast<double> (drifting.sampleAt (120'000'000'000LL) - truth (120'000'000'000LL, 1.0001))) < 64.0);

    /*  A JUMP OF A SECOND is not noise: the line starts again from it. */
    drifting.feed (truth (120'020'000'000LL, 1.0001) + rate, 120'020'000'000LL, rate);
    CHECK (std::abs (static_cast<double> (drifting.sampleAt (120'020'000'000LL)
                                          - (truth (120'020'000'000LL, 1.0001) + rate))) < 2.0);

    /*  Before any pair, nothing. */
    CHECK (video::ClockEstimate {}.sampleAt (0) == -1);
}

TEST_CASE ("clock line: the moment a sample plays inverts the sample at a moment, to within a sample")
{
    /*  MOVED TO clock/ AND READ BACKWARDS (namespace draft §59, TC.5; AHP):
        MTC is due on a sample and waited for as a moment. The video's name
        for the line is the same class. */
    static_assert (std::is_same_v<video::ClockEstimate, wfg::ClockEstimate>);

    CHECK (wfg::ClockEstimate {}.nanosAt (0) == -1);

    constexpr int rate = 48000;
    const auto truth = [] (std::int64_t nanos, double ratio)
    {
        return static_cast<std::int64_t> (static_cast<double> (nanos) * 1.0e-9 * rate * ratio);
    };

    /*  A steady clock days into the machine's life, a drifting crystal and
        jittered reads - the line the lane will keep - and every sample over
        twenty seconds of it read back to its moment and forwards again. */
    wfg::ClockEstimate estimate;
    std::uint32_t seed = 4242;
    const auto random = [&seed] { seed = seed * 1664525u + 1013904223u; return static_cast<double> (seed >> 8) / 16777216.0; };

    const std::int64_t base = 3LL * 86'400'000'000'000LL;           // three days of uptime

    for (std::int64_t at = 0; at < 20'000'000'000LL; at += 20'000'000)
    {
        const auto readAt = at + static_cast<std::int64_t> (random() * 2.0e6);
        estimate.feed (truth (readAt, 1.00005) / 256 * 256, base + readAt, rate);
    }

    for (std::int64_t sample = 0; sample < 20 * rate; sample += 997)
    {
        const auto moment = estimate.nanosAt (sample);
        REQUIRE (moment > 0);
        CHECK (std::llabs (estimate.sampleAt (moment) - sample) <= 1);
    }

    //  And one sample on is one sample's worth of nanoseconds on, at the line's own slope.
    const auto step = static_cast<double> (estimate.nanosAt (480'000) - estimate.nanosAt (432'000)) / 48'000.0;
    CHECK (std::abs (step - 1.0e9 / estimate.samplesPerSecond()) < 1.0);
}

TEST_CASE ("video compositor: the stack in its order, each layer laid over in display space")
{
    Memory memory;
    video::RegionSink sink { *memory.region };

    /*  WHITE AT HALF OVER BLACK: the middle grey of the numbers the colour is
        written in, 128 - display space, as VD says. */
    sink.show (fill ("RUN00001", "C1", 0, 1, 0xFFFFFF));
    sink.opacity ("RUN00001", { 0, 0.5 });

    auto layers = layersOf (*memory.region);
    CHECK (video::fillsAt (video::stackOf (layers, "C1"), 100) == 0x808080u);

    /*  HIGHER IS ON TOP, whatever came up first; and of two on one layer the
        later is on top (VI). */
    sink.show (fill ("RUN00002", "C1", 5, 2, 0xFF0000));
    sink.opacity ("RUN00002", { 0, 1.0 });
    sink.show (fill ("RUN00003", "C1", 1, 3, 0x00FF00));
    sink.opacity ("RUN00003", { 0, 1.0 });

    layers = layersOf (*memory.region);
    CHECK (video::fillsAt (video::stackOf (layers, "C1"), 100) == 0xFF0000u);

    sink.show (fill ("RUN00004", "C1", 5, 4, 0x0000FF));
    sink.opacity ("RUN00004", { 0, 1.0 });
    layers = layersOf (*memory.region);
    CHECK (video::fillsAt (video::stackOf (layers, "C1"), 100) == 0x0000FFu);

    /*  ANOTHER CANVAS is another stack, and an empty one is black. */
    CHECK (video::fillsAt (video::stackOf (layers, "C2"), 100) == 0x000000u);

    /*  Before a layer's first point it is not there. */
    sink.show (fill ("RUN00005", "C2", 0, 5, 0xFFFFFF));
    sink.opacity ("RUN00005", { 1000, 1.0 });
    layers = layersOf (*memory.region);
    CHECK (video::fillsAt (video::stackOf (layers, "C2"), 999) == 0x000000u);
    CHECK (video::fillsAt (video::stackOf (layers, "C2"), 1000) == 0xFFFFFFu);
}

//==============================================================================
namespace
{
    juce::File videoBundle()
    {
        const juce::File folder { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) + "/bundles/video" };

        REQUIRE_MESSAGE (folder.isDirectory(), "missing fixture bundle: " << folder.getFullPathName());
        return folder;
    }

    /*  THE ENGINE'S TICK, played by the test: Go.dot's samples as the machine's
        own time has gone by since the start, at 48 kHz, written fifty times a
        second as the tick thread writes them. */
    struct TestClock
    {
        std::int64_t now() const
        {
            const auto elapsed = std::chrono::steady_clock::now() - began;
            return std::chrono::duration_cast<std::chrono::microseconds> (elapsed).count() * 48 / 1000;
        }

        std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
    };

    /*  Ticks the host until `done`, or gives up. */
    template <typename Done>
    bool tickUntil (video::VideoHost& host, const TestClock& clock, Done done, int milliseconds = 20000)
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds (milliseconds);

        while (std::chrono::steady_clock::now() < until)
        {
            host.tick (clock.now(), 48000);

            if (done())
                return true;

            std::this_thread::sleep_for (std::chrono::milliseconds (20));
        }

        return done();
    }

    std::uint32_t probeOf (const video::region::Region& r, int canvas, std::int64_t& sample)
    {
        std::uint32_t colour = 0;

        video::region::readConsistent (r.probeSeq, [&]
        {
            colour = r.probe[canvas].load (std::memory_order_relaxed);
            sample = r.probeSample.load (std::memory_order_relaxed);
        });

        return colour;
    }
}

TEST_CASE ("video host: a renderer with no window draws the scene the region holds, and draws it again when started again")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-test-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        REQUIRE (host.isOpen());

        /*  NO OUTPUT, NO RENDERER: the fixture has one, switched on, so one
            is started. */
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        /*  IDENTIFY reaches the region at once, outlives an edit of the show -
            it is tonight's, held by the host - and goes when switched off. */
        {
            host.identify ("VD000021", true);
            video::region::ConfigReading config;
            REQUIRE (video::region::readConfig (r, config));
            REQUIRE (config.outputs.size() == 1);
            CHECK (config.outputs.front().testPattern);
            CHECK (host.identifying ("VD000021"));

            REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/name", "Face left").ok);
            host.configure (document);
            REQUIRE (video::region::readConfig (r, config));
            CHECK (config.outputs.front().name == "Face left");
            CHECK (config.outputs.front().testPattern);

            host.identify ("VD000021", false);
            REQUIRE (video::region::readConfig (r, config));
            CHECK_FALSE (config.outputs.front().testPattern);
        }

        /*  THE GRID (§68, ANX) the same way: at once, through an edit of the
            show, apart from Identify, and gone when switched off. */
        {
            host.grid ("VD000021", true);
            video::region::ConfigReading config;
            REQUIRE (video::region::readConfig (r, config));
            REQUIRE (config.outputs.size() == 1);
            CHECK (config.outputs.front().grid);
            CHECK_FALSE (config.outputs.front().testPattern);
            CHECK (host.gridding ("VD000021"));
            CHECK_FALSE (host.gridding ("VD000099"));

            REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/name", "Face right").ok);
            host.configure (document);
            REQUIRE (video::region::readConfig (r, config));
            CHECK (config.outputs.front().name == "Face right");
            CHECK (config.outputs.front().grid);

            host.grid ("VD000021", false);
            REQUIRE (video::region::readConfig (r, config));
            CHECK_FALSE (config.outputs.front().grid);
            CHECK_FALSE (host.gridding ("VD000021"));
        }

        /*  THE PROJECTORS PUT AWAY (§39, the author's request of 2026-10-08):
            at once, through an edit of the show, the renderer saying why its
            output has no window - and never under the lock, which shows
            every projector whatever was asked. Asked still, they go away
            again at the unlock. */
        {
            const auto said = [&host]
            {
                const auto readouts = host.readouts();
                const auto* output = readouts.output ("VD000021");
                return output != nullptr ? output->problem : std::string {};
            };

            video::region::ConfigReading config;
            host.hideProjectors (true);
            REQUIRE (video::region::readConfig (r, config));
            CHECK (config.outputs.front().hidden);
            CHECK (host.projectorsHidden());
            CHECK (tickUntil (host, clock, [&said] { return said() == "put away while the show is unlocked"; }));

            REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/name", "Face right").ok);
            host.configure (document);
            REQUIRE (video::region::readConfig (r, config));
            CHECK (config.outputs.front().hidden);

            REQUIRE (document.setAttribute ("/godot/document/locked", "true").ok);
            host.configure (document);
            REQUIRE (video::region::readConfig (r, config));
            CHECK_FALSE (config.outputs.front().hidden);
            CHECK (host.projectorsHidden());
            CHECK (tickUntil (host, clock, [&said] { return said() != "put away while the show is unlocked"; }));

            host.hideProjectors (true);
            REQUIRE (video::region::readConfig (r, config));
            CHECK_FALSE (config.outputs.front().hidden);

            REQUIRE (document.setAttribute ("/godot/document/locked", "false").ok);
            host.configure (document);
            REQUIRE (video::region::readConfig (r, config));
            CHECK (config.outputs.front().hidden);

            host.hideProjectors (false);
            REQUIRE (video::region::readConfig (r, config));
            CHECK_FALSE (config.outputs.front().hidden);
            CHECK_FALSE (host.projectorsHidden());
            CHECK (tickUntil (host, clock, [&said] { return said() != "put away while the show is unlocked"; }));
        }

        /*  A FILL OF #2040A0 PUT UP NOW, on the fixture's canvas - the first in
            the configuration - and the renderer says the middle of it is that
            colour, at a sample after the point. */
        const auto at = clock.now();
        host.sink().show (fill ("RUN00001", "VD000011", 0, 1, 0x2040A0));
        host.sink().opacity ("RUN00001", { at, 1.0 });

        std::int64_t seen = -1;
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x2040A0u && seen >= at; }));

        /*  WHAT IT SHOWS, AS ONE COLOUR (namespace draft §38, WR): the layer's
            and the canvas's, read back by the engine by their names. */
        CHECK (tickUntil (host, clock, [&host]
                          {
                              const auto said = host.readouts();
                              const auto has = [] (const auto& tints, const char* id, std::uint32_t rgb)
                              {
                                  return std::find (tints.begin(), tints.end(),
                                                    std::pair<std::string, std::uint32_t> { id, rgb }) != tints.end();
                              };

                              return has (said.layerTints, "RUN00001", 0x2040A0u)
                                       && has (said.canvasTints, "VD000011", 0x2040A0u);
                          }));

        /*  A CANVAS AT HALF (WT): the whole composite towards black. */
        host.sink().canvasLevels ({ { "VD000011", 0.5 } });
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x102050u; }));
        host.sink().canvasLevels ({ { "VD000011", 1.0 } });
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x2040A0u; }));

        /*  THE OUTPUT SAYS WHY IT IS NOT BOUND: the renderer has no window. */
        CHECK (tickUntil (host, clock, [&host]
                          {
                              const auto said = host.readouts();
                              const auto* output = said.output ("VD000021");
                              return output != nullptr && ! output->bound
                                       && output->problem.find ("no window") != std::string::npos;
                          }));

        /*  ASKED TO LEAVE - as a crash would leave it gone - it is started
            again, and the same picture is drawn again from the same region:
            the engine held the scene, not the renderer (VC). */
        r.shouldExit.store (1, std::memory_order_release);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "failed"; }));

        r.probe[0].store (0, std::memory_order_relaxed);
        CHECK (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x2040A0u; }));

        /*  AND BLACK AGAIN WHEN THE LAYER GOES. */
        host.sink().remove ("RUN00001", clock.now());
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x000000u; }));
    }

    folder.deleteRecursively();
}

//==============================================================================
/*  ON THE BENCH ONLY (§35.7): a real window, on a real display, drawn by
    OpenGL - what CI has no screen for. Skipped unless WFG_VIDEO_BENCH is set.
    It lists the displays the renderer finds; with WFG_VIDEO_BENCH_DISPLAY set
    to one of their names it puts the fixture's output on that display, brings
    a fill up over a second and holds it three seconds, and says how the frames
    went - the numbers the author reads, rather than a judgement by eye. */
TEST_CASE ("video bench: a real window on a real display, its frames counted")
{
    if (juce::SystemStats::getEnvironmentVariable ("WFG_VIDEO_BENCH", {}).isEmpty())
        return;

    const auto chosen = juce::SystemStats::getEnvironmentVariable ("WFG_VIDEO_BENCH_DISPLAY", {}).toStdString();

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-bench");

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    if (! chosen.empty())
        REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/display", chosen).ok);

    TestClock clock;
    video::VideoHost host { spec };
    host.configure (document);

    REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));
    tickUntil (host, clock, [&host] { return ! host.readouts().displays.empty(); }, 3000);

    for (const auto& display : host.readouts().displays)
        MESSAGE ("display: " << display.name << "  [" << display.id << "]");

    if (chosen.empty())
        return;

    REQUIRE (tickUntil (host, clock, [&host]
                        {
                            const auto said = host.readouts();
                            const auto* output = said.output ("VD000021");
                            return output != nullptr && output->bound;
                        }, 5000));

    /*  COUNTED FROM THE FIRST FRAME DRAWN, not from the window: the graphics
        card may be waking from its sleep (a laptop's second card takes two
        seconds), which is no frame late. */
    const auto framesOf = [&host]
    {
        const auto said = host.readouts();
        const auto* output = said.output ("VD000021");
        return output != nullptr ? output->framesPresented : std::uint64_t {};
    };

    const auto bound = juce::Time::getMillisecondCounterHiRes();
    REQUIRE (tickUntil (host, clock, [&framesOf] { return framesOf() > 0; }, 10000));
    MESSAGE ("the first frame " << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - bound)
                                << " ms after the window was made");

    const auto first = framesOf();
    const auto at = clock.now();
    host.sink().show (fill ("RUN00001", "VD000011", 0, 1, 0x2040A0));
    host.sink().opacity ("RUN00001", { at, 0.0 });
    host.sink().opacity ("RUN00001", { at + 48000, 1.0 });

    tickUntil (host, clock, [] { return false; }, 4000);

    const auto said = host.readouts();
    const auto* output = said.output ("VD000021");
    REQUIRE (output != nullptr);

    MESSAGE ("frames " << output->framesPresented - first << " in four seconds, late " << output->framesLate
                       << ", jitter " << output->jitterMs << " ms");
    CHECK (output->framesPresented - first > 100u);

    host.sink().remove ("RUN00001", clock.now() + 48000);
    tickUntil (host, clock, [] { return false; }, 1500);
}

//==============================================================================
/*  A PROJECTOR'S WINDOW NEVER COVERS ITS DISPLAY EXACTLY (§39, the author's
    report of 2026-10-08): the driver takes such a window for a full-screen
    program and every screen goes black as it switches. It reaches one pixel
    past an edge no other display touches. */
TEST_CASE ("video displays: a projector's window reaches a pixel past an edge nothing else is on")
{
    const auto at = [] (int x, int y, int width, int height)
    {
        video::DisplayInfo display;
        display.physicalX = x;
        display.physicalY = y;
        display.physicalWidth = width;
        display.physicalHeight = height;
        return display;
    };

    const auto is = [] (const video::Overhang& overhang, int left, int top, int right, int bottom)
    {
        return overhang.left == left && overhang.top == top && overhang.right == right && overhang.bottom == bottom;
    };

    //  The author's two: a laptop and a screen to its left, set a little higher.
    const auto laptop = at (0, 0, 2560, 1440);
    const auto screen = at (-2560, -169, 2560, 1440);
    CHECK (is (video::overhangAmong (screen, { laptop, screen }), 0, 0, 0, 1));
    CHECK (is (video::overhangAmong (laptop, { laptop, screen }), 0, 0, 0, 1));

    //  One display under another: the upper reaches right, the lower below.
    const auto upper = at (0, 0, 1920, 1080);
    const auto lower = at (0, 1080, 1920, 1080);
    CHECK (is (video::overhangAmong (upper, { upper, lower }), 0, 0, 1, 0));
    CHECK (is (video::overhangAmong (lower, { upper, lower }), 0, 0, 0, 1));

    //  Under and right taken: above.
    const auto right = at (1920, 1080, 1920, 1080);
    CHECK (is (video::overhangAmong (lower, { lower, right, at (0, 2160, 1920, 1080) }), 0, 1, 0, 0));

    //  Walled in on every side: below all the same, over a neighbour's top row.
    const auto middle = at (0, 0, 100, 100);
    const std::vector<video::DisplayInfo> wall { middle, at (0, 100, 100, 100), at (100, 0, 100, 100),
                                                 at (0, -100, 100, 100), at (-100, 0, 100, 100) };
    CHECK (is (video::overhangAmong (middle, wall), 0, 0, 0, 1));

    //  No pixels known: nothing.
    CHECK (is (video::overhangAmong (video::DisplayInfo {}, { laptop }), 0, 0, 0, 0));
}

//==============================================================================
/*  PICTURES AND THEIR GEOMETRY (namespace draft 36): where a picture lies -
    fitted, scaled, turned, moved, flipped - and what the canvas shows there,
    worked out by the same function the GPU draws by. */
namespace
{
    /*  A PICTURE OF THE TEST'S OWN, 400 by 200: its left half red, its right
        half blue, with a green square at its very middle. */
    struct TwoHalves final : video::PictureSampler
    {
        bool sizeOf (const std::string& path, int& width, int& height) const override
        {
            if (path != "two-halves.png")
                return false;

            width = 400;
            height = 200;
            return true;
        }

        bool colourAt (const std::string& path, double u, double v,
                       double& red, double& green, double& blue, double& alpha) const override
        {
            if (path != "two-halves.png")
                return false;

            red = green = blue = 0.0;
            alpha = 1.0;

            if (std::abs (u - 0.5) < 0.02 && std::abs (v - 0.5) < 0.04)
                green = 255.0;
            else if (u < 0.5)
                red = 255.0;
            else
                blue = 255.0;

            return true;
        }
    };

    video::LayerSpec picture (const char* id, std::uint64_t order)
    {
        video::LayerSpec spec;
        spec.id = id;
        spec.canvas = "C1";
        spec.order = order;
        spec.source = "picture";
        spec.file = "two-halves.png";
        return spec;
    }
}

TEST_CASE ("video geometry: fit, fill and stretch; scale, offset, a clockwise turn and the flips")
{
    video::Placement place;
    place.canvasWidth = 1920.0;
    place.canvasHeight = 1080.0;
    place.pictureWidth = 1000.0;
    place.pictureHeight = 1000.0;

    double halfWidth = 0.0, halfHeight = 0.0;

    /*  FIT: the whole square, its shape kept - as high as the canvas. FILL:
        the canvas covered - as wide. STRETCH: the canvas exactly (VO). */
    place.fit = 0;
    place.halfSize (halfWidth, halfHeight);
    CHECK (halfWidth == doctest::Approx (540.0));
    CHECK (halfHeight == doctest::Approx (540.0));

    place.fit = 1;
    place.halfSize (halfWidth, halfHeight);
    CHECK (halfWidth == doctest::Approx (960.0));
    CHECK (halfHeight == doctest::Approx (960.0));

    place.fit = 2;
    place.halfSize (halfWidth, halfHeight);
    CHECK (halfWidth == doctest::Approx (960.0));
    CHECK (halfHeight == doctest::Approx (540.0));

    /*  SCALE in % of the fitted size, OFFSET in % of the canvas, up is up
        (VQ, VT). */
    place.fit = 0;
    place.scale = 50.0;
    place.offsetX = 25.0;
    place.offsetY = 10.0;

    double x = 0.0, y = 0.0;
    place.toCanvas (1.0, 1.0, x, y);
    CHECK (x == doctest::Approx (270.0 + 480.0));
    CHECK (y == doctest::Approx (270.0 + 108.0));

    /*  A QUARTER TURN CLOCKWISE takes the picture's top edge to its right. */
    place.scale = 100.0;
    place.offsetX = 0.0;
    place.offsetY = 0.0;
    place.rotation = 90.0;
    place.toCanvas (0.0, 1.0, x, y);
    CHECK (x == doctest::Approx (540.0));
    CHECK (y == doctest::Approx (0.0).epsilon (1e-9));

    /*  AND BACK: every point of the canvas to the texture, the flips mirroring
        the texture and not the place. */
    double u = 0.0, v = 0.0;
    REQUIRE (place.toTexture (540.0 - 1.0, 0.0, u, v));
    CHECK (u == doctest::Approx (0.5).epsilon (0.01));
    CHECK (v > 0.99);

    place.flipV = true;
    REQUIRE (place.toTexture (540.0 - 1.0, 0.0, u, v));
    CHECK (v < 0.01);

    CHECK_FALSE (place.toTexture (900.0, 0.0, u, v));
}

TEST_CASE ("video compositor: a picture sampled where it lies, and a fill scaled to a panel")
{
    Memory memory;
    video::RegionSink sink { *memory.region };
    const TwoHalves sampler;

    /*  FIT ON A 1920 BY 1080 CANVAS: 400 by 200 becomes 1920 by 960; its
        middle is green, left of it red, right blue, above it black (bars). */
    sink.show (picture ("RUN00001", 1));
    sink.opacity ("RUN00001", { 0, 1.0 });

    auto layers = layersOf (*memory.region);
    auto stack = video::stackOf (layers, "C1");

    CHECK (video::colourAt (stack, 10, 1920.0, 1080.0, 0.0, 0.0, &sampler) == 0x00FF00u);
    CHECK (video::colourAt (stack, 10, 1920.0, 1080.0, -400.0, 0.0, &sampler) == 0xFF0000u);
    CHECK (video::colourAt (stack, 10, 1920.0, 1080.0, 400.0, 0.0, &sampler) == 0x0000FFu);
    CHECK (video::colourAt (stack, 10, 1920.0, 1080.0, 0.0, 500.0, &sampler) == 0x000000u);

    /*  MOVED A QUARTER OF THE CANVAS LEFT by a fade's points: the middle of
        the canvas now shows the picture's right half (VS - the value read off
        its own points). */
    sink.move ("RUN00001", video::Property::offsetX, { 100, 0.0 });
    sink.move ("RUN00001", video::Property::offsetX, { 200, -25.0 });

    layers = layersOf (*memory.region);
    stack = video::stackOf (layers, "C1");
    CHECK (video::colourAt (stack, 150, 1920.0, 1080.0, 0.0, 0.0, &sampler) == 0x0000FFu);
    CHECK (video::colourAt (stack, 250, 1920.0, 1080.0, 0.0, 0.0, &sampler) == 0x0000FFu);
    CHECK (video::colourAt (stack, 50, 1920.0, 1080.0, 0.0, 0.0, &sampler) == 0x00FF00u);

    /*  FLIPPED, the halves trade places. */
    auto flipped = picture ("RUN00002", 2);
    flipped.flipH = true;
    sink.clear();
    sink.show (flipped);
    sink.opacity ("RUN00002", { 0, 1.0 });

    layers = layersOf (*memory.region);
    stack = video::stackOf (layers, "C1");
    CHECK (video::colourAt (stack, 10, 1920.0, 1080.0, -400.0, 0.0, &sampler) == 0x0000FFu);

    /*  A FILL AT HALF ITS SCALE IS A PANEL (VW): the middle painted, a corner
        not. A picture not read yet shows nothing. */
    video::LayerSpec panel;
    panel.id = "RUN00003";
    panel.canvas = "C2";
    panel.order = 3;
    panel.source = "fill";
    panel.paint = 0xFFFFFF;
    panel.scale = 50.0;
    sink.show (panel);
    sink.opacity ("RUN00003", { 0, 1.0 });

    layers = layersOf (*memory.region);
    stack = video::stackOf (layers, "C2");
    CHECK (video::colourAt (stack, 10, 1920.0, 1080.0, 0.0, 0.0, nullptr) == 0xFFFFFFu);
    CHECK (video::colourAt (stack, 10, 1920.0, 1080.0, 700.0, 400.0, nullptr) == 0x000000u);

    auto unread = picture ("RUN00004", 4);
    unread.file = "nowhere.png";
    sink.show (unread);
    sink.opacity ("RUN00004", { 0, 1.0 });
    layers = layersOf (*memory.region);
    /*  The flipped picture under it still shows its middle. */
    CHECK (video::colourAt (video::stackOf (layers, "C1"), 10, 1920.0, 1080.0, 0.0, 0.0, &sampler) == 0x00FF00u);
}

TEST_CASE ("video host: a picture read off the disk by a renderer with no window, and shown where its geometry puts it")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-picture-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    /*  A REAL PNG: left half red, right half blue. */
    const auto png = folder.getChildFile ("halves.png");
    {
        juce::Image image (juce::Image::ARGB, 64, 32, true, juce::SoftwareImageType());
        juce::Graphics g (image);
        g.fillAll (juce::Colours::red);
        g.setColour (juce::Colour (0xFF0000FF));
        g.fillRect (32, 0, 32, 32);

        juce::FileOutputStream out (png);
        REQUIRE (out.openedOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (image, out));
    }

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        /*  READ AHEAD, then shown: the middle of the canvas is the picture's
            middle - and a quarter canvas to the left, its right half. */
        host.sink().prepare ({ { png.getFullPathName().toStdString() } });

        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "picture";
        layer.file = png.getFullPathName().toStdString();
        layer.offsetX = -10.0;

        const auto at = clock.now();
        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { at, 1.0 });

        std::int64_t seen = -1;
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x0000FFu; }));

        host.sink().move ("RUN00001", video::Property::offsetX, { clock.now(), 10.0 });
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFF0000u; }));
    }

    folder.deleteRecursively();
}

TEST_CASE ("video host: a text cue drawn by a renderer with no window, its words moved by its geometry and restated in a new colour (§61)")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-text-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        /*  A CAPITAL I, bold and most of the canvas tall: its stroke lies on
            the canvas's middle, where the probe looks, whatever the font. */
        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "text";
        layer.paint = 0xFFFFFF;
        layer.text.words = "I";
        layer.text.fontSize = 80.0;
        layer.text.bold = true;

        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { clock.now(), 1.0 });

        std::int64_t seen = -1;
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFFFFFFu; }));

        //  Moved a third of the canvas aside: the middle is black.
        host.sink().move ("RUN00001", video::Property::offsetX, { clock.now(), 33.0 });
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x000000u; }));

        //  Back, and its colour changed while it is up: drawn again, red.
        host.sink().move ("RUN00001", video::Property::offsetX, { clock.now(), 0.0 });
        layer.paint = 0xFF0000;
        host.sink().restate (layer);
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFF0000u; }));

        /*  THE CONFIGURATION BEING WRITTEN, for as long as this takes (audit
            2026-12-27, gpu-7): the renderer goes on with the last it read whole,
            its canvases and their size with it, and not with none. */
        video::region::beginWrite (r.config.seq);
        host.sink().move ("RUN00001", video::Property::offsetX, { clock.now(), 33.0 });
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x000000u; }));
        host.sink().move ("RUN00001", video::Property::offsetX, { clock.now(), 0.0 });
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFF0000u; }));
        video::region::endWrite (r.config.seq);
    }

    folder.deleteRecursively();
}

TEST_CASE ("video host: a renderer with no window blurs the edge on its canvas's middle when a blur cue lies over it (§61, AKN)")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-blur-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        //  White on the right half, black on the left: the middle is the edge.
        video::LayerSpec half;
        half.id = "RUN00001";
        half.canvas = "VD000011";
        half.order = 1;
        half.source = "mask";
        half.paint = 0xFFFFFF;
        half.shape.count = 4;
        const float xs[4] { 0.5f, 1.0f, 1.0f, 0.5f };
        const float ys[4] { 0.0f, 0.0f, 1.0f, 1.0f };

        for (int n = 0; n < 4; ++n)
        {
            half.shape.x[n] = xs[n];
            half.shape.y[n] = ys[n];
        }

        host.sink().show (half);
        host.sink().opacity ("RUN00001", { clock.now(), 1.0 });

        //  And a blur over it: the middle grey, as much white as black.
        video::LayerSpec blur;
        blur.id = "RUN00002";
        blur.canvas = "VD000011";
        blur.layer = 1;
        blur.order = 2;
        blur.source = "blur";
        blur.blur = 120.0;
        host.sink().show (blur);
        host.sink().opacity ("RUN00002", { clock.now(), 1.0 });

        std::int64_t seen = -1;
        std::uint32_t colour = 0;
        int probes = 0;

        /*  SAID BEFORE THE WAIT, so a run that never sees the grey says what it
            saw instead: the colour last read, how many probes came, and the
            renderer's state (macOS CI missed it once in C, 2026-10-14 - and
            one run in five on the Mac farm, until the probe was drawn before
            its write and not inside it: namespace draft 164, BPY). */
        INFO ("the middle last read " << colour << " over " << probes << " probe(s); the renderer "
                                      << host.readouts().renderer);
        CHECK (tickUntil (host, clock, [&]
        {
            const auto before = seen;
            colour = probeOf (r, 0, seen);
            probes += seen != before ? 1 : 0;
            const auto red = static_cast<int> ((colour >> 16) & 0xffu);
            return red > 96 && red < 160;
        }));

        CHECK (((colour >> 16) & 0xffu) == (colour & 0xffu));
    }

    folder.deleteRecursively();
}

namespace
{
    /*  A STILL THE SIZE OF A PROJECTOR'S PICTURE, noise all over - a real
        decode - with a block of `centre` in its middle, where the probe looks. */
    juce::File noiseStill (const juce::File& folder, const juce::String& name, std::uint32_t centre, int width, int height)
    {
        juce::Image image (juce::Image::RGB, width, height, false, juce::SoftwareImageType());
        juce::Random random (static_cast<juce::int64> (centre) + width);

        {
            const juce::Image::BitmapData pixels (image, juce::Image::BitmapData::writeOnly);

            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x)
                    pixels.setPixelColour (x, y, juce::Colour (static_cast<juce::uint32> (random.nextInt()) | 0xFF000000u));
        }

        {
            juce::Graphics g (image);
            g.setColour (juce::Colour (centre | 0xFF000000u));
            g.fillRect (width / 2 - 64, height / 2 - 64, 128, 128);
        }

        const auto file = folder.getChildFile (name);
        juce::FileOutputStream out (file);
        REQUIRE (out.openedOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (image, out));
        return file;
    }

    /*  WHAT CI HOLDS A PICTURE READ AHEAD TO: seen within a quarter of a
        second of its sample. The guarantee is that it was ready before it was
        shown, which each case waits for; this bound only says it then came up.
        Sixty milliseconds held on this machine and on Windows and Linux CI, and
        failed on the hosted macOS runner at 63 to 79 ms (CI run 37911881791),
        whose timer noise is larger than the effect - a still cold was seen
        sooner than one read ahead there. The numbers themselves are M54's, from
        the bench and the MESSAGE lines. */
    constexpr std::int64_t seenSoonEnough = 48 * 250;

    /*  FROM THE SAMPLE A LAYER IS SHOWN AT TO THE FIRST PROBE THAT SEES IT, in
        samples at 48 kHz - asked every millisecond, so the answer is the
        renderer's and not this loop's. -1 if it never comes. */
    std::int64_t lagToFirstSight (video::VideoHost& host, const TestClock& clock, const video::region::Region& r,
                                  std::int64_t shownAt, std::uint32_t colour)
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (10);
        auto lastTick = std::chrono::steady_clock::now();

        while (std::chrono::steady_clock::now() < until)
        {
            if (std::chrono::steady_clock::now() - lastTick >= std::chrono::milliseconds (20))
            {
                host.tick (clock.now(), 48000);
                lastTick = std::chrono::steady_clock::now();
            }

            std::int64_t sample = -1;

            if (probeOf (r, 0, sample) == colour && sample >= shownAt)
                return sample - shownAt;

            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }

        return -1;
    }
}

TEST_CASE ("video host: M65, how long new words take from the region to a frame drawn by a renderer with no window (bench, §61)")
{
    /*  A MEASUREMENT, NOT A CHECK: run with WFG_VIDEO_BENCH set. A text
        cue's words changed - as a field moved, restated - and the time until
        the renderer's probe sees them: its poll, the drawing, the frame. The
        engine's own share, a tick at most, is in front of it. */
    if (juce::SystemStats::getEnvironmentVariable ("WFG_VIDEO_BENCH", {}).isEmpty())
        return;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-m65-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;
    std::vector<double> lags;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "text";
        layer.paint = 0xFFFFFF;
        layer.text.fontSize = 80.0;
        layer.text.bold = true;
        layer.text.outline = 4.0;
        layer.text.outlineBlur = 20.0;
        layer.text.words = "I";

        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { clock.now(), 1.0 });

        std::int64_t seen = -1;
        REQUIRE (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFFFFFFu; }));

        //  Forty changes: a space, then the I again - black, then white, on the middle.
        for (int n = 0; n < 40; ++n)
        {
            const auto lit = n % 2 == 1;
            layer.text.words = lit ? std::string ("I") : std::string ("  .");
            const auto at = clock.now();
            host.sink().restate (layer);
            const auto lag = lagToFirstSight (host, clock, r, at, lit ? 0xFFFFFFu : 0x000000u);
            REQUIRE (lag >= 0);
            lags.push_back (static_cast<double> (lag) / 48.0);
        }
    }

    folder.deleteRecursively();

    std::sort (lags.begin(), lags.end());
    MESSAGE ("M65, new words to the frame that shows them: median " << lags[lags.size() / 2] << " ms, 95th "
             << lags[lags.size() * 95 / 100] << " ms, worst " << lags.back() << " ms over " << lags.size() << " changes");
}

TEST_CASE ("video host: a renderer with no window reads ahead what it is named, says what it holds, and shows a still read ahead at once")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-ahead-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    /*  M54a's stills (namespace draft §48): a projector's size, or 4K on the
        bench. */
    const auto bench = juce::SystemStats::getEnvironmentVariable ("WFG_VIDEO_BENCH", {}).isNotEmpty();
    const auto width = bench ? 3840 : 1920;
    const auto height = bench ? 2160 : 1080;
    const auto ahead = noiseStill (folder, "ahead.png", 0x00FF00, width, height);
    const auto cold = noiseStill (folder, "cold.png", 0xFF00FF, width, height);
    const auto missing = folder.getChildFile ("missing.png");

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        /*  NAMED, THEN HELD - and the one that is not there said so, in words. */
        host.sink().prepare ({ { ahead.getFullPathName().toStdString() }, { missing.getFullPathName().toStdString() } });

        REQUIRE (tickUntil (host, clock, [&host]
                            {
                                const auto readouts = host.readouts();
                                return readouts.heldCurrent && readouts.held.size() == 2
                                         && readouts.held[0].state == video::region::HeldState::ready
                                         && readouts.held[1].state == video::region::HeldState::failed;
                            }));

        CHECK (host.readouts().held[1].problem == "not found");

        /*  AND THE ROWS SAY SO (§48, AAR), through the tree as a window reads
            it: the still held ready reads armed, the one the renderer could not
            find partial, and why. */
        {
            Engine engine;
            cue::RunTable runs;
            cue::ListState lists;
            lists.setAhead ({ { "VD000002", "picture", ahead.getFullPathName().toStdString() },
                              { "VD000003", "picture", missing.getFullPathName().toStdString() } });

            tree::MountTable mounts;
            tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
            parameters.setListState (&lists);
            parameters.setVideo (&host);
            parameters.markStale();

            tree::EngineState state;
            const auto snapshot = parameters.publish (0, state);
            REQUIRE (snapshot != nullptr);
            CHECK (client::model::text (*snapshot, "/godot/cue/VD000002/prepare") == "armed");
            CHECK (client::model::text (*snapshot, "/godot/cue/VD000003/prepare") == "partial");
            CHECK (client::model::text (*snapshot, "/godot/cue/VD000003/prepareError") == "media-missing");
        }

        /*  SHOWN, READ AHEAD: seen on the renderer's first pass at or after its
            sample. Then one never named, read only once it is on a layer. */
        const auto shownAt = clock.now() + 960;
        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "picture";
        layer.file = ahead.getFullPathName().toStdString();
        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { shownAt, 1.0 });

        const auto aheadLag = lagToFirstSight (host, clock, r, shownAt, 0x00FF00);

        const auto coldAt = clock.now() + 960;
        layer.id = "RUN00002";
        layer.order = 2;
        layer.file = cold.getFullPathName().toStdString();
        host.sink().show (layer);
        host.sink().opacity ("RUN00002", { coldAt, 1.0 });

        const auto coldLag = lagToFirstSight (host, clock, r, coldAt, 0xFF00FF);

        MESSAGE ("M54a, a ", width, "x", height, " still: read ahead ", static_cast<double> (aheadLag) / 48.0,
                 " ms after its sample; cold ", static_cast<double> (coldLag) / 48.0, " ms");

        /*  A still read ahead is never waited for by a decode; the bound is CI's
            (see `seenSoonEnough`). The cold one is only reported. */
        REQUIRE (aheadLag >= 0);
        CHECK (aheadLag < seenSoonEnough);
        CHECK (coldLag >= 0);
    }

    folder.deleteRecursively();
}

//==============================================================================
namespace
{
    /*  A PLAYER WHOSE CLOCK IS THE TEST'S (M55b): the Runner places a picture
        on the samples the renderer is told - the machine's own time, as
        `TestClock` keeps it - and nothing sounds. */
    struct ClockPlayer final : cue::Player
    {
        explicit ClockPlayer (const TestClock& clockToRead) : clock (clockToRead) {}

        int trackCount() const override                      { return 2; }
        std::int64_t samplesElapsed() const override         { return clock.now(); }
        int blockSize() const override                       { return 128; }
        int channelsPerTrack() const override                { return 2; }
        int slotCount() const override                       { return 1; }
        int sampleRate() const override                      { return 48000; }
        void requestArm (const cue::ArmRequest&) override    {}
        bool launchAtSample (int, int, std::int64_t) override { return true; }
        bool stop (int) override                             { return true; }
        bool stopAtSample (int, int, std::int64_t) override  { return true; }
        void setLevelDb (int, double) override               {}
        void setRouting (int, const std::vector<cue::Coefficient>&) override {}
        bool isPlaying (int) const override                  { return false; }
        bool isArmReady (int) const override                 { return false; }

        const TestClock& clock;
    };

    /*  THE RENDERER'S SINK, and the sample each layer was first put up on:
        what a press asked for, which the lag is measured from. */
    struct FirstSample final : video::Sink
    {
        explicit FirstSample (video::Sink& inner) : to (inner) {}

        void show (const video::LayerSpec& spec) override                  { to.show (spec); }
        void restate (const video::LayerSpec& spec) override               { to.restate (spec); }
        void remove (const std::string& id, std::int64_t sample) override  { to.remove (id, sample); }
        void clear() override                                              { to.clear(); }
        void prepare (const std::vector<video::Preload>& items) override   { to.prepare (items); }

        void canvasLevels (const std::vector<std::pair<std::string, double>>& levels) override
        {
            to.canvasLevels (levels);
        }

        void move (const std::string& id, video::Property property, const video::Point& point) override
        {
            if (property == video::Property::opacity && first.count (id) == 0)
                first[id] = point.sample;

            to.move (id, property, point);
        }

        video::Sink& to;
        std::map<std::string, std::int64_t> first;
    };
}

TEST_CASE ("video host: M55b, a still on an armed bank's strip is seen at once when pressed, one never read only once it is read (§49)")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-bank-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    const auto bench = juce::SystemStats::getEnvironmentVariable ("WFG_VIDEO_BENCH", {}).isNotEmpty();
    const auto width = bench ? 3840 : 1920;
    const auto height = bench ? 2160 : 1080;
    const auto ahead = noiseStill (folder, "member.png", 0x00FF00, width, height);
    const auto cold = noiseStill (folder, "cold.png", 0xFF00FF, width, height);

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    /*  THE VIDEO FIXTURE, and a bank last in its list: one still on the first
        strip of a virtual panel. And a still before the bank, fired by name and
        read only then - GO leaves the standby past the bank, on nothing. */
    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    std::vector<std::string> strips;
    REQUIRE (document.createSurface ("virtual", "Panel", {}, {}, strips).ok);

    const auto elsewhere = document.createCue ("VD000001", 2, "video", "Cold", {},
                                               { { "source", "picture" }, { "file", cold.getFullPathName().toStdString() },
                                                 { "canvas", "VD000011" } });
    REQUIRE (elsewhere.ok);

    const auto bank = document.createCue ("VD000001", 3, "group", "Bank");
    REQUIRE (bank.ok);
    REQUIRE (document.setAttribute ("/godot/cue/" + bank.id + "/mode", "sampler").ok);

    const auto member = document.createCue (bank.id, 0, "video", "Member", {},
                                            { { "source", "picture" }, { "file", ahead.getFullPathName().toStdString() },
                                              { "canvas", "VD000011" } });
    REQUIRE (member.ok);
    REQUIRE (document.setAttribute ("/godot/list/goDebounce", "0").ok);

    Engine engine;
    engine.log().openInMemory ({});
    cue::RunTable runs;
    cue::DcaTable dcas;
    tree::TouchTable touches;
    doc::IdRegistry runIds { doc::IdRegistry::withSeed (55) };
    cue::Focus focus;
    cue::Runner runner { document, runs, runIds, focus };

    doc::registerDocumentCommands (engine.commands(), document, {}, cue::liveWriteFor (runs, dcas, document));
    cue::registerCueCommands (engine.commands(), document, focus);
    cue::registerRunCommands (engine.commands(), runs);
    cue::registerGoCommands (engine.commands(), engine, runner, document, focus);
    tree::registerTreeCommands (engine.commands(), touches);

    TestClock clock;
    ClockPlayer audio { clock };
    runner.setPlayer (&audio);
    runner.setSamplesPerTick (960);
    runner.setDcas (&dcas);
    runner.setTouches (&touches);

    {
        video::VideoHost host { spec };
        host.configure (document);

        FirstSample sink { host.sink() };
        runner.setVideo (&sink);

        std::int64_t tick = 1;

        /*  THE ENGINE AND THE RENDERER, ticked together on the machine's clock
            until `done`. */
        const auto run = [&] (auto done)
        {
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (20);

            while (std::chrono::steady_clock::now() < until)
            {
                runner.beforeTick (engine, tick);
                engine.processTick (tick++);
                host.tick (clock.now(), 48000);

                if (done())
                    return true;

                std::this_thread::sleep_for (std::chrono::milliseconds (20));
            }

            return done();
        };

        REQUIRE (run ([&host] { return host.readouts().renderer == "running"; }));
        auto& r = *host.regionForTests();

        //  GO ARMS THE BANK, and its still is read ahead before any hand moves (ABF).
        REQUIRE (document.setAttribute (cue::standbyAddressOf ("VD000001"), bank.id).ok);
        REQUIRE (engine.submit ("cli", "go", {}));

        const auto memberPath = ahead.getFullPathName().toStdString();

        REQUIRE (run ([&host, &memberPath]
                      {
                          const auto readouts = host.readouts();
                          const auto* held = readouts.heldOf (memberPath);
                          return held != nullptr && held->state == video::region::HeldState::ready;
                      }));

        //  PRESSED: up a horizon on, and seen on the renderer's first pass from there.
        const auto* armed = runs.liveRunOf (member.id);
        REQUIRE (armed != nullptr);
        const auto memberRun = armed->id;

        REQUIRE (engine.submit ("window", "strip.press", { osc::Value::string (strips[0]) }));
        REQUIRE (run ([&sink, &memberRun] { return sink.first.count (memberRun) > 0; }));

        const auto aheadLag = lagToFirstSight (host, clock, r, sink.first[memberRun], 0x00FF00);

        //  FIRED BY NAME, never read: seen once it is.
        REQUIRE (engine.submit ("window", "cue.fire", { osc::Value::string (elsewhere.id) }));
        REQUIRE (run ([&runs, &sink, &elsewhere]
                      {
                          const auto* fired = runs.liveRunOf (elsewhere.id);
                          return fired != nullptr && sink.first.count (fired->id) > 0;
                      }));

        const auto coldLag = lagToFirstSight (host, clock, r, sink.first[runs.liveRunOf (elsewhere.id)->id], 0xFF00FF);

        MESSAGE ("M55b, a ", width, "x", height, " still on a strip: read ahead with its bank ", static_cast<double> (aheadLag) / 48.0,
                 " ms after its sample; cold ", static_cast<double> (coldLag) / 48.0, " ms");

        REQUIRE (aheadLag >= 0);
        CHECK (aheadLag < seenSoonEnough);
        CHECK (coldLag >= 0);

        runner.setVideo (nullptr);
    }

    folder.deleteRecursively();
}

TEST_CASE ("video host: a HAP movie read by a renderer with no window, its frame chosen by the playhead's points")
{
    using namespace wfg::testing::hapmovie;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-movie-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    /*  THREE FRAMES A SECOND APART: red, blue, green - one plain, one Snappy. */
    std::vector<Bytes> frames;
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0xFF0000)));
    frames.push_back (section (0xBB, snappyLiterals (solidDxt1 (16, 8, 0x0000FF))));
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0x00FF00)));
    const auto movie = writeMovie (folder, "three.mov", hapMovie (16, 8, frames, 1));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "movie";
        layer.file = movie.getFullPathName().toStdString();

        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { clock.now(), 1.0 });
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 0.2 });

        std::int64_t seen = -1;
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFF0000u; }));

        /*  THE PLAYHEAD MOVED to a second and a half: the second frame. */
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 1.5 });
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x0000FFu; }));

        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 2.5 });
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x00FF00u; }));
    }

    folder.deleteRecursively();
}

TEST_CASE ("video host: a movie slow to probe holds up no HAP movie that is playing (audit 2026-12-24, A29)")
{
    /*  One thread opened, probed and read every movie, so a probe that took
        four seconds - a file on a share that had stopped answering - held the
        frames of every movie playing for as long (namespace draft §186, BWN).
        Here a HAP movie plays, a file that is not a movie is named beside it
        with its probe made to take four seconds, and the HAP's playhead is
        moved to a frame not yet read: it is shown inside a second. */
    using namespace wfg::testing::hapmovie;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-slow-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    //  Twenty frames, a second each: ten red, ten blue - far more than is read ahead of a playhead.
    std::vector<Bytes> frames;

    for (int n = 0; n < 20; ++n)
        frames.push_back (section (0xAB, solidDxt1 (16, 8, n < 10 ? 0xFF0000 : 0x0000FF)));

    const auto movie = writeMovie (folder, "twenty.mov", hapMovie (16, 8, frames, 1));

    const auto slow = folder.getChildFile ("slow.mp4");
    REQUIRE (slow.replaceWithText ("not a movie; its probe is what takes the time"));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    //  The renderer takes the environment it is started with.
    const auto setVariable = [] (const char* value)
    {
       #if defined (_WIN32)
        _putenv_s ("WFG_VIDEO_TEST_SLOW_PROBE", value != nullptr ? value : "");     // empty takes it away
       #else
        if (value != nullptr)
            setenv ("WFG_VIDEO_TEST_SLOW_PROBE", value, 1);
        else
            unsetenv ("WFG_VIDEO_TEST_SLOW_PROBE");
       #endif
    };

    setVariable ("4000");

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "movie";
        layer.file = movie.getFullPathName().toStdString();

        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { clock.now(), 1.0 });
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 0.2 });

        std::int64_t seen = -1;
        REQUIRE (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFF0000u; }));

        //  The slow one named to read ahead, and time for its probe to have begun.
        host.sink().prepare ({ { slow.getFullPathName().toStdString(), true, 0.0, 1 } });
        tickUntil (host, clock, [] { return false; }, 400);

        //  The playhead to the sixteenth frame, which nothing has read.
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 15.5 });
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x0000FFu; }, 1500));

        //  And the probe was still under way when it was: the slow file is neither ready nor failed yet.
        const auto readouts = host.readouts();
        REQUIRE (readouts.held.size() == 1u);
        CHECK (readouts.held[0].state == video::region::HeldState::reading);
    }

    setVariable (nullptr);
    folder.deleteRecursively();
}

TEST_CASE ("video host: the monitor's pictures, drawn while a movie plays and its tile is asked for every pass, hold up nothing else the renderer does (§83)")
{
    /*  The author, 2026-10-18: "When the video monitor is on, it steals the
        picture from the canvas output." The monitor's previews and the picked
        cue's tile were drawn a pixel at a time on the renderer's own thread -
        tens of milliseconds a tenth of a second, the tile asked for again on
        every pass while its cue plays - and held up the ticks that tell the
        stores where each playhead is. Drawn on a thread of their own, the
        probe, written on every one of those ticks, keeps coming. */
    using namespace wfg::testing::hapmovie;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-monitor-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    std::vector<Bytes> frames;
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0xFF0000)));
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0x0000FF)));
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0x00FF00)));
    const auto movie = writeMovie (folder, "three.mov", hapMovie (16, 8, frames, 1));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "movie";
        layer.file = movie.getFullPathName().toStdString();

        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { clock.now(), 1.0 });
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 0.2 });

        std::int64_t seen = -1;
        REQUIRE (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFF0000u; }));

        /*  THE PROBE'S WORST GAP over three seconds, the first one let go by:
            the renderer's ticks as this machine keeps them, ticked as the window
            ticks it, and with the monitor open the cue's tile asked for on every
            pass, as the window asks while it plays. */
        const auto worstGap = [&] (bool monitoring, int& tiles)
        {
            const auto began = std::chrono::steady_clock::now();
            auto lastChange = began;
            auto lastTick = began - std::chrono::milliseconds (20);
            std::int64_t lastSample = -1;
            double worstMs = 0.0;
            tiles = 0;

            while (std::chrono::steady_clock::now() - began < std::chrono::seconds (3))
            {
                const auto now = std::chrono::steady_clock::now();

                if (now - lastTick >= std::chrono::milliseconds (20))
                {
                    lastTick = now;

                    if (monitoring)
                    {
                        host.showTile (layer, 0.2, 1.0);
                        ++tiles;
                    }

                    host.tick (clock.now(), 48000);
                }

                std::int64_t sample = -1;
                probeOf (r, 0, sample);

                if (sample != lastSample)
                {
                    //  After the first second, once the monitor's drawing is under way.
                    if (lastSample >= 0 && now - began > std::chrono::seconds (1))
                        worstMs = std::max (worstMs, std::chrono::duration<double, std::milli> (now - lastChange).count());

                    lastSample = sample;
                    lastChange = now;
                }

                std::this_thread::sleep_for (std::chrono::milliseconds (2));
            }

            return worstMs;
        };

        auto tiles = 0;
        const auto closedMs = worstGap (false, tiles);

        host.setMonitoring (true);
        const auto worstGapMs = worstGap (true, tiles);

        //  The monitor did draw: its tile is there.
        CHECK (host.cueTile().width > 0);
        MESSAGE ("the probe's worst gap: " << closedMs << " ms with the monitor closed, " << worstGapMs
                 << " ms with it drawing, over " << tiles << " tile requests");

        /*  The renderer's ticks are 10 ms apart; a monitor drawn on them stalled
            them for a tile's and the previews' time - well over a tenth of a
            second in a debug build (328 ms, against 14.5 ms drawn apart). A
            hosted runner short of cores keeps them worse with no monitor at
            all (CI's macOS, 2026-10-18: 101 ms over 89 requests of 150), so
            the bar is this machine's own gap with the monitor closed, and a
            tile's draw-time over it - never under a tenth of a second. */
        CHECK (worstGapMs < std::max (100.0, closedMs + 60.0));
        CHECK (probeOf (r, 0, seen) == 0xFF0000u);

        host.setMonitoring (false);
    }

    folder.deleteRecursively();
}

TEST_CASE ("video host: a HAP movie named to read ahead is opened and read from the second GO starts it at, beside one a layer plays")
{
    using namespace wfg::testing::hapmovie;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-movie-ahead-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    std::vector<Bytes> frames;
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0xFF0000)));
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0x0000FF)));
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0x00FF00)));
    const auto movie = writeMovie (folder, "three.mov", hapMovie (16, 8, frames, 1));
    const auto path = movie.getFullPathName().toStdString();

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        const auto readyAt = [&host] (std::size_t n)
        {
            const auto readouts = host.readouts();
            return readouts.heldCurrent && readouts.held.size() > n
                     && readouts.held[n].state == video::region::HeldState::ready;
        };

        /*  NAMED AT A SECOND AND A HALF: open, the frame there and those after
            it read, and ready - before any layer plays it. */
        host.sink().prepare ({ { path, true, 1.5, 1 } });
        REQUIRE (tickUntil (host, clock, [&] { return readyAt (0); }));

        /*  A LAYER PLAYING ITS START WHILE IT IS NAMED AT TWO AND A HALF: both
            heads held - the red under the layer, and still ready for GO. */
        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "movie";
        layer.file = path;

        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { clock.now(), 1.0 });
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 0.2 });

        std::int64_t seen = -1;
        REQUIRE (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFF0000u; }));

        host.sink().prepare ({ { path, true, 2.5, 1 } });
        REQUIRE (tickUntil (host, clock, [&] { return readyAt (0); }));
        CHECK (probeOf (r, 0, seen) == 0xFF0000u);

        /*  AND A SECOND LAYER FROM THERE shows green on its first pass. */
        const auto shownAt = clock.now() + 960;
        layer.id = "RUN00002";
        layer.order = 2;
        host.sink().show (layer);
        host.sink().opacity ("RUN00002", { shownAt, 1.0 });
        host.sink().move ("RUN00002", video::Property::time, { shownAt, 2.5 });

        const auto lag = lagToFirstSight (host, clock, r, shownAt, 0x00FF00);
        REQUIRE (lag >= 0);
        CHECK (lag < seenSoonEnough);

        /*  A MOVIE THAT IS NOT THERE is said so. */
        host.sink().prepare ({ { folder.getChildFile ("gone.mov").getFullPathName().toStdString(), true, 0.0, 1 } });
        REQUIRE (tickUntil (host, clock, [&host]
                            {
                                const auto readouts = host.readouts();
                                return readouts.heldCurrent && readouts.held.size() == 1
                                         && readouts.held[0].state == video::region::HeldState::failed;
                            }));
        CHECK (host.readouts().held[0].problem == "not found");
    }

    folder.deleteRecursively();
}

TEST_CASE ("video host: M54a, a projector-sized HAP movie read ahead is seen at once, and one never named only once it is read")
{
    using namespace wfg::testing::hapmovie;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-m54-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    /*  TEN FRAMES OF 1920 BY 1080 at 25 a second - a megabyte each, as a DXT1
        HAP frame of that size is - all one colour, a different file each. */
    const auto movieOf = [&folder] (const char* name, std::uint32_t colour)
    {
        std::vector<Bytes> frames;

        for (int n = 0; n < 10; ++n)
            frames.push_back (section (0xAB, solidDxt1 (1920, 1080, colour)));

        return writeMovie (folder, name, hapMovie (1920, 1080, frames, 25));
    };

    const auto ahead = movieOf ("ahead.mov", 0x00FF00);
    const auto cold = movieOf ("cold.mov", 0xFF00FF);

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        host.sink().prepare ({ { ahead.getFullPathName().toStdString(), true, 0.0, 1 } });
        REQUIRE (tickUntil (host, clock, [&host]
                            {
                                const auto readouts = host.readouts();
                                return readouts.heldCurrent && readouts.held.size() == 1
                                         && readouts.held[0].state == video::region::HeldState::ready;
                            }));

        const auto showAt = [&] (const char* id, std::uint64_t order, const juce::File& file)
        {
            const auto at = clock.now() + 960;
            video::LayerSpec layer;
            layer.id = id;
            layer.canvas = "VD000011";
            layer.order = order;
            layer.source = "movie";
            layer.file = file.getFullPathName().toStdString();
            host.sink().show (layer);
            host.sink().opacity (id, { at, 1.0 });
            host.sink().move (id, video::Property::time, { at, 0.0 });
            return at;
        };

        const auto aheadAt = showAt ("RUN00001", 1, ahead);
        const auto aheadLag = lagToFirstSight (host, clock, r, aheadAt, 0x00FF00);

        const auto coldAt = showAt ("RUN00002", 2, cold);
        const auto coldLag = lagToFirstSight (host, clock, r, coldAt, 0xFF00FF);

        MESSAGE ("M54a, a 1920x1080 HAP movie: read ahead ", static_cast<double> (aheadLag) / 48.0,
                 " ms after its sample; cold ", static_cast<double> (coldLag) / 48.0, " ms");

        REQUIRE (aheadLag >= 0);
        CHECK (aheadLag < seenSoonEnough);
        CHECK (coldLag >= 0);
    }

    folder.deleteRecursively();
}

/*  A MOVIE THAT IS NOT HAP, PLAYED AS A PREVIEW (namespace draft 37.5, WF;
    37.6, F.6): an MPEG-4 movie FFmpeg makes - a second red, a second blue, a
    second green - read by a renderer with no window through FFmpeg, its frame
    chosen by the playhead, forwards and back. Skipped where FFmpeg is not. */
TEST_CASE ("video host: a movie that is not HAP plays as a preview through FFmpeg, its frame chosen by the playhead")
{
    const auto tools = video::ffmpeg::find();

    if (! tools.found())
        return;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-preview-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();
    const auto movie = folder.getChildFile ("three.mp4");

    video::PipedChild maker;
    REQUIRE (maker.start ({ tools.ffmpeg, "-nostdin", "-v", "error", "-y",
                            "-f", "lavfi", "-i", "color=c=red:s=64x32:r=25:d=1",
                            "-f", "lavfi", "-i", "color=c=blue:s=64x32:r=25:d=1",
                            "-f", "lavfi", "-i", "color=c=lime:s=64x32:r=25:d=1",
                            "-filter_complex", "[0][1][2]concat=n=3:v=1:a=0",
                            "-c:v", "mpeg4", "-q:v", "1", movie.getFullPathName().toStdString() }));
    maker.readAll();
    REQUIRE (maker.wait (60000) == 0);

    CHECK (video::movie::durationOf (movie.getFullPathName().toStdString()) == doctest::Approx (3.0).epsilon (0.05));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    const auto is = [] (std::uint32_t colour, int channel)
    {
        const int parts[3] { static_cast<int> ((colour >> 16) & 0xffu), static_cast<int> ((colour >> 8) & 0xffu),
                             static_cast<int> (colour & 0xffu) };

        for (int c = 0; c < 3; ++c)
            if (c == channel ? parts[c] < 180 : parts[c] > 80)
                return false;

        return true;
    };

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "movie";
        layer.file = movie.getFullPathName().toStdString();

        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { clock.now(), 1.0 });
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 0.2 });

        std::int64_t seen = -1;
        CHECK (tickUntil (host, clock, [&] { return is (probeOf (r, 0, seen), 0); }));

        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 2.5 });
        CHECK (tickUntil (host, clock, [&] { return is (probeOf (r, 0, seen), 1); }));

        /*  AND BACK: the decoder started again from there. */
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 1.5 });
        CHECK (tickUntil (host, clock, [&] { return is (probeOf (r, 0, seen), 2); }));

        /*  NAMED TO READ AHEAD while no layer plays it (namespace draft §48,
            AAQ): probed, its decoder started at the second GO will start it
            at, and ready - then a layer from there is blue at once. */
        host.sink().remove ("RUN00001", clock.now());
        host.sink().prepare ({ { movie.getFullPathName().toStdString(), true, 1.5, 1 } });

        REQUIRE (tickUntil (host, clock, [&host]
                            {
                                const auto readouts = host.readouts();
                                return readouts.heldCurrent && readouts.held.size() == 1
                                         && readouts.held[0].state == video::region::HeldState::ready;
                            }));

        layer.id = "RUN00002";
        host.sink().show (layer);
        host.sink().opacity ("RUN00002", { clock.now(), 1.0 });
        host.sink().move ("RUN00002", video::Property::time, { clock.now(), 1.5 });
        CHECK (tickUntil (host, clock, [&] { return is (probeOf (r, 0, seen), 2); }, 2000));
    }

    folder.deleteRecursively();
}

//==============================================================================
TEST_CASE ("video grade: contrast, saturation, gamma, hue and the curves, in their order")
{
    video::Grade grade;
    video::bakeCurves (grade, {}, {});
    CHECK (grade.isIdentity());

    double r = 0.8, g = 0.4, b = 0.2;
    video::applyGrade (grade, r, g, b);
    CHECK (r == doctest::Approx (0.8));
    CHECK (g == doctest::Approx (0.4));
    CHECK (b == doctest::Approx (0.2));

    /*  NO SATURATION IS GREY at the colour's luma; NO CONTRAST is mid-grey. */
    grade.saturation = 0.0;
    r = 1.0; g = 0.0; b = 0.0;
    video::applyGrade (grade, r, g, b);
    CHECK (r == doctest::Approx (0.2126));
    CHECK (g == doctest::Approx (0.2126));

    grade.saturation = 100.0;
    grade.contrast = 0.0;
    r = 0.9; g = 0.1; b = 0.3;
    video::applyGrade (grade, r, g, b);
    CHECK (r == doctest::Approx (0.5));
    CHECK (b == doctest::Approx (0.5));

    /*  GAMMA TWO lifts a quarter to a half; the ends stay. */
    grade.contrast = 100.0;
    grade.gamma = 2.0;
    r = 0.25; g = 0.0; b = 1.0;
    video::applyGrade (grade, r, g, b);
    CHECK (r == doctest::Approx (0.5));
    CHECK (g == doctest::Approx (0.0));
    CHECK (b == doctest::Approx (1.0));

    /*  A THIRD OF A TURN takes a grey-balanced red round to green. */
    grade.gamma = 1.0;
    grade.hue = 120.0;
    r = 1.0; g = 0.0; b = 0.0;
    video::applyGrade (grade, r, g, b);
    CHECK (g > r);
    CHECK (g > b);

    /*  THE CURVES: the luminosity curve inverts, the red curve then halves -
        black in comes out red at half. */
    grade.hue = 0.0;
    video::bakeCurves (grade, video::curveFrom ({ 0.0, 1.0, 1.0, 0.0 }),
                       { video::curveFrom ({ 0.0, 0.0, 1.0, 0.5 }), {}, {} });
    CHECK (grade.hasCurves);
    r = 0.0; g = 0.0; b = 1.0;
    video::applyGrade (grade, r, g, b);
    CHECK (r == doctest::Approx (0.5).epsilon (0.01));
    CHECK (g == doctest::Approx (1.0));
    CHECK (b == doctest::Approx (0.0));
}

TEST_CASE ("video compositor: a picture's grade applied where it is sampled, and never a fill's")
{
    Memory memory;
    video::RegionSink sink { *memory.region };
    const TwoHalves sampler;

    auto layer = picture ("RUN00001", 1);
    layer.grade.saturation = 0.0;
    video::bakeCurves (layer.grade, {}, {});
    sink.show (layer);
    sink.opacity ("RUN00001", { 0, 1.0 });

    auto layers = layersOf (*memory.region);
    REQUIRE (layers.size() == 1);
    CHECK (layers[0].grade.saturation == doctest::Approx (0.0));

    /*  THE RED HALF, IN BLACK AND WHITE: grey at red's luma. */
    const auto grey = video::colourAt (video::stackOf (layers, "C1"), 10, 1920.0, 1080.0, -400.0, 0.0, &sampler);
    CHECK ((grey >> 16) == ((grey >> 8) & 0xffu));
    CHECK ((grey >> 16) == doctest::Approx (54.0).epsilon (0.05));

    video::LayerSpec fill;
    fill.id = "RUN00002";
    fill.canvas = "C2";
    fill.order = 2;
    fill.source = "fill";
    fill.paint = 0xFF0000;
    fill.grade.saturation = 0.0;
    sink.show (fill);
    sink.opacity ("RUN00002", { 0, 1.0 });

    layers = layersOf (*memory.region);
    CHECK (video::colourAt (video::stackOf (layers, "C2"), 10, 1920.0, 1080.0, 0.0, 0.0, nullptr) == 0xFF0000u);
}

TEST_CASE ("video compositor: a fill's colour moves channel by channel on its own points, from its paint (§155)")
{
    Memory memory;
    video::RegionSink sink { *memory.region };

    video::LayerSpec fill;
    fill.id = "RUN00001";
    fill.canvas = "C1";
    fill.order = 1;
    fill.source = "fill";
    fill.paint = 0xFF0000;
    sink.show (fill);
    sink.opacity ("RUN00001", { 0, 1.0 });
    sink.move ("RUN00001", video::Property::paintRed, { 0, 255.0 });
    sink.move ("RUN00001", video::Property::paintRed, { 1000, 0.0 });
    sink.move ("RUN00001", video::Property::paintBlue, { 0, 0.0 });
    sink.move ("RUN00001", video::Property::paintBlue, { 1000, 255.0 });

    const auto layers = layersOf (*memory.region);
    REQUIRE (layers.size() == 1);

    CHECK (video::paintAt (layers[0], -10) == 0xFF0000u);
    CHECK (video::paintAt (layers[0], 1000) == 0x0000FFu);
    CHECK (video::colourAt (video::stackOf (layers, "C1"), 1000, 1920.0, 1080.0, 0.0, 0.0, nullptr) == 0x0000FFu);

    //  Half way, half of each: the green the fade never named stays at nought.
    const auto middle = video::paintAt (layers[0], 500);
    CHECK (((middle >> 16) & 0xffu) == doctest::Approx (128.0).epsilon (0.02));
    CHECK (((middle >> 8) & 0xffu) == 0u);
    CHECK ((middle & 0xffu) == doctest::Approx (128.0).epsilon (0.02));
}

TEST_CASE ("video compositor: a grade's numbers move on their own points, from the written grade, the curves kept (§155)")
{
    Memory memory;
    video::RegionSink sink { *memory.region };
    const TwoHalves sampler;

    //  Written as nothing at all: a fade's points alone make it grade.
    auto layer = picture ("RUN00001", 1);
    video::bakeCurves (layer.grade, {}, {});
    sink.show (layer);
    sink.opacity ("RUN00001", { 0, 1.0 });
    sink.move ("RUN00001", video::Property::saturation, { 0, 100.0 });
    sink.move ("RUN00001", video::Property::saturation, { 1000, 0.0 });

    const auto layers = layersOf (*memory.region);
    REQUIRE (layers.size() == 1);

    //  Before its points, at the written grade; the red half still red.
    CHECK (video::gradeAt (layers[0], -10).saturation == doctest::Approx (100.0));
    const auto red = video::colourAt (video::stackOf (layers, "C1"), 0, 1920.0, 1080.0, -400.0, 0.0, &sampler);
    CHECK ((red >> 16) > 250u);
    CHECK (((red >> 8) & 0xffu) < 5u);

    //  Half way, half the colour; at the end, grey at red's luma.
    CHECK (video::gradeAt (layers[0], 500).saturation == doctest::Approx (50.0));
    const auto grey = video::colourAt (video::stackOf (layers, "C1"), 1000, 1920.0, 1080.0, -400.0, 0.0, &sampler);
    CHECK ((grey >> 16) == ((grey >> 8) & 0xffu));
    CHECK ((grey >> 16) == doctest::Approx (54.0).epsilon (0.05));

    //  The other three numbers stay where the cue wrote them.
    CHECK (video::gradeAt (layers[0], 1000).contrast == doctest::Approx (100.0));
    CHECK (video::gradeAt (layers[0], 1000).gamma == doctest::Approx (1.0));
    CHECK (video::gradeAt (layers[0], 1000).hue == doctest::Approx (0.0));
}

TEST_CASE ("video key: brightness as opacity, a hard edge, turned round, and nothing when there is no key (§61)")
{
    video::Key key;
    double r = 0.3, g = 0.3, b = 0.3, a = 1.0;

    //  No key: nothing changes.
    video::applyKey (key, 0xFF0000, r, g, b, a);
    CHECK (a == doctest::Approx (1.0));
    CHECK (r == doctest::Approx (0.3));

    /*  LUMA AT ITS DEFAULTS (level 50, softness 100) is exactly brightness as
        opacity, the colour kept; turned round, the dark is kept. */
    key.mode = video::KeyMode::luma;
    video::applyKey (key, 0xFF0000, r, g, b, a);
    CHECK (a == doctest::Approx (0.3));
    CHECK (r == doctest::Approx (0.3));

    key.invert = true;
    r = g = b = 0.3;
    a = 1.0;
    video::applyKey (key, 0, r, g, b, a);
    CHECK (a == doctest::Approx (0.7));

    //  A point already half clear keeps half of what the key leaves.
    key.invert = false;
    r = g = b = 0.8;
    a = 0.5;
    video::applyKey (key, 0, r, g, b, a);
    CHECK (a == doctest::Approx (0.4));

    //  Softness nought: a step at the level.
    key.softness = 0.0;
    r = g = b = 0.49;
    a = 1.0;
    video::applyKey (key, 0, r, g, b, a);
    CHECK (a == doctest::Approx (0.0));
    r = g = b = 0.51;
    a = 1.0;
    video::applyKey (key, 0, r, g, b, a);
    CHECK (a == doctest::Approx (1.0));
}

TEST_CASE ("video key: a green screen cleared, grey and red kept, its spill taken off with the brightness kept; a blue one too (§61)")
{
    video::Key key;
    key.mode = video::KeyMode::colour;
    key.spill = 0.0;

    const auto keyed = [&key] (double r, double g, double b)
    {
        double a = 1.0;
        video::applyKey (key, 0, r, g, b, a);
        return a;
    };

    //  At the defaults the key colour is clear and grey solid, whatever its brightness.
    CHECK (keyed (0.0, 1.0, 0.0) == doctest::Approx (0.0));
    CHECK (keyed (0.5, 0.5, 0.5) == doctest::Approx (1.0));
    CHECK (keyed (0.1, 0.1, 0.1) == doctest::Approx (1.0));
    CHECK (keyed (1.0, 0.0, 0.0) == doctest::Approx (1.0));

    //  A shadow across the screen - the same green, half as bright - is still the screen.
    CHECK (keyed (0.0, 0.5, 0.0) == doctest::Approx (0.0));

    //  A darker, duller green is too, at the panel's tight setting; skin and near-black are not.
    key.level = 40.0;
    key.softness = 10.0;
    CHECK (keyed (0.05, 0.6, 0.05) == doctest::Approx (0.0));
    CHECK (keyed (0.8, 0.6, 0.5) == doctest::Approx (1.0));
    CHECK (keyed (0.02, 0.05, 0.02) == doctest::Approx (1.0));

    //  THE SPILL: a grey with green in it loses the green, its brightness kept.
    key.spill = 100.0;
    double r = 0.45, g = 0.55, b = 0.45, a = 1.0;
    const auto before = video::keying::lumaOf (r, g, b);
    video::applyKey (key, 0, r, g, b, a);
    CHECK (g < 0.55);
    CHECK (video::keying::lumaOf (r, g, b) == doctest::Approx (before).epsilon (1.0e-6));

    //  Spill nought: the colour is untouched.
    key.spill = 0.0;
    r = 0.45;
    g = 0.55;
    b = 0.45;
    video::applyKey (key, 0, r, g, b, a);
    CHECK (g == doctest::Approx (0.55));

    //  A colour leaning away from the key (magenta, from green) loses nothing to the spill.
    key.spill = 100.0;
    r = 0.6;
    g = 0.4;
    b = 0.6;
    video::applyKey (key, 0, r, g, b, a);
    CHECK (g == doctest::Approx (0.4).epsilon (1.0e-6));

    //  Blue is a key colour as green is.
    key.colour = 0x0000FF;
    key.spill = 0.0;
    key.level = 50.0;
    key.softness = 100.0;
    CHECK (keyed (0.0, 0.0, 1.0) == doctest::Approx (0.0));
    CHECK (keyed (0.0, 1.0, 0.0) == doctest::Approx (1.0));
}

TEST_CASE ("video key: a matte shows the cue's paint, cut by the picture's brightness (§61)")
{
    video::Key key;
    key.mode = video::KeyMode::matte;

    double r = 1.0, g = 1.0, b = 1.0, a = 1.0;
    video::applyKey (key, 0xFF0000, r, g, b, a);
    CHECK (r == doctest::Approx (1.0));
    CHECK (g == doctest::Approx (0.0));
    CHECK (b == doctest::Approx (0.0));
    CHECK (a == doctest::Approx (1.0));

    r = g = b = 0.0;
    a = 1.0;
    video::applyKey (key, 0x00FF00, r, g, b, a);
    CHECK (g == doctest::Approx (1.0));
    CHECK (a == doctest::Approx (0.0));
}

namespace
{
    /*  A PICTURE IN FOUR QUARTERS, left to right: a green screen; a grey
        subject; white, half see-through; dark grey. 400 by 200. */
    struct Quarters final : video::PictureSampler
    {
        bool sizeOf (const std::string& path, int& width, int& height) const override
        {
            if (path != "quarters.png")
                return false;

            width = 400;
            height = 200;
            return true;
        }

        bool colourAt (const std::string& path, double u, double,
                       double& red, double& green, double& blue, double& alpha) const override
        {
            if (path != "quarters.png")
                return false;

            alpha = 1.0;

            if (u < 0.25)       { red = 0.0;   green = 255.0; blue = 0.0; }
            else if (u < 0.5)   { red = green = blue = 128.0; }
            else if (u < 0.75)  { red = green = blue = 255.0; alpha = 0.5; }
            else                { red = green = blue = 32.0; }

            return true;
        }
    };

    /*  The quarters' middles on a 1920 by 1080 canvas, the picture fitted to
        its width. */
    constexpr double screenX = -720.0, subjectX = -240.0, halfClearX = 240.0, darkX = 720.0;

    std::uint32_t keyedAt (const video::LayerSpec& spec, double x)
    {
        Memory memory;
        video::RegionSink sink { *memory.region };
        const Quarters sampler;

        //  A blue fill beneath, so what is see-through shows.
        sink.show (fill ("RUN00001", "C1", 0, 1, 0x0000FF));
        sink.opacity ("RUN00001", { 0, 1.0 });
        sink.show (spec);
        sink.opacity (spec.id, { 0, 1.0 });

        const auto layers = layersOf (*memory.region);
        return video::colourAt (video::stackOf (layers, "C1"), 10, 1920.0, 1080.0, x, 0.0, &sampler);
    }

    video::LayerSpec quarters()
    {
        video::LayerSpec spec;
        spec.id = "RUN00002";
        spec.canvas = "C1";
        spec.layer = 1;
        spec.order = 2;
        spec.source = "picture";
        spec.file = "quarters.png";
        return spec;
    }

    double channelOf (std::uint32_t rgb, int shift)
    {
        return static_cast<double> ((rgb >> shift) & 0xffu);
    }
}

TEST_CASE ("video compositor: a picture's own alpha, switched off, and keyed by brightness, as a shape or by its green (§61)")
{
    auto spec = quarters();

    //  AS IT WAS: the half see-through white lets half the blue through.
    auto colour = keyedAt (spec, halfClearX);
    CHECK (channelOf (colour, 16) == doctest::Approx (128.0).epsilon (0.02));
    CHECK (channelOf (colour, 0) == doctest::Approx (255.0));
    CHECK (keyedAt (spec, screenX) == 0x00FF00u);

    //  ITS ALPHA SWITCHED OFF: solid, and premultiplied - grey where it was half clear (AKE).
    spec.useAlpha = false;
    colour = keyedAt (spec, halfClearX);
    CHECK (channelOf (colour, 16) == doctest::Approx (128.0).epsilon (0.02));
    CHECK (channelOf (colour, 0) == doctest::Approx (128.0).epsilon (0.02));
    spec.useAlpha = true;

    //  A GREEN SCREEN: the screen clear to the blue beneath, the grey subject kept.
    spec.key.mode = video::KeyMode::colour;
    CHECK (keyedAt (spec, screenX) == 0x0000FFu);
    CHECK (keyedAt (spec, subjectX) == 0x808080u);

    //  BRIGHTNESS: the dark quarter mostly clear, its colour kept where it shows.
    spec.key.mode = video::KeyMode::luma;
    const auto dark = 32.0 / 255.0;
    colour = keyedAt (spec, darkX);
    CHECK (channelOf (colour, 0) == doctest::Approx (255.0 * (1.0 - dark) + 32.0 * dark).epsilon (0.02));
    CHECK (channelOf (colour, 16) == doctest::Approx (32.0 * dark).epsilon (0.2));

    /*  BRIGHTNESS AS A SHAPE: the grey subject is half the red paint, over the
        blue - and a matte is not graded. */
    spec.key.mode = video::KeyMode::matte;
    spec.paint = 0xFF0000;
    spec.grade.saturation = 0.0;
    colour = keyedAt (spec, subjectX);
    CHECK (channelOf (colour, 16) == doctest::Approx (128.0).epsilon (0.02));
    CHECK (channelOf (colour, 8) == doctest::Approx (0.0));
    CHECK (channelOf (colour, 0) == doctest::Approx (127.0).epsilon (0.02));
}

TEST_CASE ("video region: a layer's alpha switch and key written, read back and restated (§61)")
{
    Memory memory;
    auto& r = *memory.region;
    video::RegionSink sink { r };

    auto spec = quarters();
    spec.useAlpha = false;
    spec.key.mode = video::KeyMode::colour;
    spec.key.colour = 0x0000FF;
    spec.key.level = 40.0;
    spec.key.softness = 10.0;
    spec.key.spill = 75.0;
    spec.key.invert = true;
    sink.show (spec);

    auto layers = layersOf (r);
    REQUIRE (layers.size() == 1);
    CHECK_FALSE (layers[0].useAlpha);
    CHECK (layers[0].key.mode == video::KeyMode::colour);
    CHECK (layers[0].key.colour == 0x0000FFu);
    CHECK (layers[0].key.level == doctest::Approx (40.0));
    CHECK (layers[0].key.softness == doctest::Approx (10.0));
    CHECK (layers[0].key.spill == doctest::Approx (75.0));
    CHECK (layers[0].key.invert);

    //  A playing cue's key edited: restated, its look and nothing else (§47, AAE).
    spec.useAlpha = true;
    spec.key.mode = video::KeyMode::luma;
    spec.key.invert = false;
    sink.restate (spec);

    layers = layersOf (r);
    REQUIRE (layers.size() == 1);
    CHECK (layers[0].useAlpha);
    CHECK (layers[0].key.mode == video::KeyMode::luma);
    CHECK_FALSE (layers[0].key.invert);
}

TEST_CASE ("video region: a carried font's face file, its place in a collection and the styles Go.dot adds, written, read back and restated (§62, AKZ)")
{
    Memory memory;
    auto& r = *memory.region;
    video::RegionSink sink { r };

    auto spec = quarters();
    spec.source = "text";
    spec.text.words = "Act One";
    spec.text.font = "DejaVu Sans Mono";
    spec.text.bold = true;
    spec.text.italic = true;
    spec.text.align = video::TextAlign::right;
    spec.text.alignV = video::TextAlignV::bottom;
    spec.text.fontFile = "/shows/Lazzi/fonts/Pair.ttc";
    spec.text.fontFace = 1;
    spec.text.embolden = true;
    spec.text.slant = true;
    sink.show (spec);

    auto layers = layersOf (r);
    REQUIRE (layers.size() == 1);
    CHECK (layers[0].text.fontFile == "/shows/Lazzi/fonts/Pair.ttc");
    CHECK (layers[0].text.fontFace == 1);
    CHECK (layers[0].text.embolden);
    CHECK (layers[0].text.slant);
    CHECK (layers[0].text.bold);
    CHECK (layers[0].text.italic);
    CHECK (layers[0].text.align == video::TextAlign::right);
    CHECK (layers[0].text.alignV == video::TextAlignV::bottom);
    CHECK (video::sameTextLook (layers[0].text, spec.text));

    //  The family no longer carried: drawn by name, restated.
    spec.text.fontFile.clear();
    spec.text.fontFace = 0;
    spec.text.embolden = false;
    spec.text.slant = false;
    spec.order += 7;        // and where it lies, as a backup's seat may say (audit 2027-01-02, C22)
    sink.restate (spec);

    layers = layersOf (r);
    REQUIRE (layers.size() == 1);
    CHECK (layers[0].order == spec.order);
    CHECK (layers[0].text.fontFile.empty());
    CHECK (layers[0].text.fontFace == 0);
    CHECK_FALSE (layers[0].text.embolden);
    CHECK_FALSE (layers[0].text.slant);
    CHECK (layers[0].text.bold);
}

namespace
{
    /*  A CANVAS OF 160 BY 90, its right half white - a white mask over the
        right half, on black - for a blur to soften. */
    video::LayerSpec rightHalf (const char* id, std::uint64_t order)
    {
        auto spec = fill (id, "C1", 0, order, 0xFFFFFF);
        spec.source = "mask";
        spec.shape.count = 4;
        const float xs[4] { 0.5f, 1.0f, 1.0f, 0.5f };
        const float ys[4] { 0.0f, 0.0f, 1.0f, 1.0f };

        for (int n = 0; n < 4; ++n)
        {
            spec.shape.x[n] = xs[n];
            spec.shape.y[n] = ys[n];
        }

        return spec;
    }

    video::LayerSpec blurCue (const char* id, int layer, std::uint64_t order, double radius)
    {
        auto spec = fill (id, "C1", layer, order, 0x000000);
        spec.source = "blur";
        spec.blur = radius;
        return spec;
    }

    struct Drawn
    {
        std::vector<double> rgb;
        int width = 160, height = 90;

        double red (int column, int row) const { return rgb[video::pyramid::indexOf (column, row, width, 0)]; }
    };

    Drawn drawnWhole (const std::vector<video::LayerSpec>& specs, const std::vector<double>& opacities = {})
    {
        Memory memory;
        video::RegionSink sink { *memory.region };

        for (std::size_t n = 0; n < specs.size(); ++n)
        {
            sink.show (specs[n]);
            sink.opacity (specs[n].id, { 0, n < opacities.size() ? opacities[n] : 1.0 });
        }

        const auto layers = layersOf (*memory.region);
        Drawn out;
        video::compositeInto (video::stackOf (layers, "C1"), 10, 160.0, 90.0, out.width, out.height, nullptr, out.rgb);
        return out;
    }
}

TEST_CASE ("video compositor: drawn whole, a canvas with no blur is what each point says, to the byte (§61)")
{
    Memory memory;
    video::RegionSink sink { *memory.region };
    const Quarters sampler;

    auto picture = quarters();
    picture.scale = 80.0;
    picture.rotation = 12.0;
    picture.key.mode = video::KeyMode::colour;
    picture.blend = "screen";
    sink.show (fill ("RUN00001", "C1", 0, 1, 0x204080));
    sink.show (picture);
    auto panel = rightHalf ("RUN00003", 3);
    panel.blend = "multiply";
    panel.paint = 0xFFC080;
    sink.show (panel);

    for (const auto* id : { "RUN00001", "RUN00002", "RUN00003" })
        sink.opacity (id, { 0, 0.8 });

    const auto layers = layersOf (*memory.region);
    const auto stack = video::stackOf (layers, "C1");
    constexpr int width = 96, height = 54;

    std::vector<double> rgb;
    video::compositeInto (stack, 10, 1920.0, 1080.0, width, height, &sampler, rgb);
    CHECK_FALSE (video::blurs (stack));

    int differ = 0;

    for (int row = 0; row < height; ++row)
        for (int column = 0; column < width; ++column)
        {
            const auto x = ((column + 0.5) / width - 0.5) * 1920.0;
            const auto y = (0.5 - (row + 0.5) / height) * 1080.0;

            if (video::colourAt (stack, 10, 1920.0, 1080.0, x, y, &sampler) != video::colourIn (rgb, column, row, width, 1.0))
                ++differ;
        }

    CHECK (differ == 0);
}

TEST_CASE ("video compositor: a blur cue softens what lies beneath it, inside or outside its outline, at its opacity, under what lies above (§61, AKN)")
{
    //  Sharp: the edge between black and white at the middle.
    const auto sharp = drawnWhole ({ rightHalf ("RUN00001", 1) });
    CHECK (sharp.red (78, 45) == doctest::Approx (0.0));
    CHECK (sharp.red (81, 45) == doctest::Approx (255.0));

    //  Blurred, no outline: the whole canvas - grey either side of the edge, the far sides as they were.
    const auto blurred = drawnWhole ({ rightHalf ("RUN00001", 1), blurCue ("RUN00002", 1, 2, 30.0) });
    CHECK (blurred.red (78, 45) > 60.0);
    CHECK (blurred.red (81, 45) < 195.0);
    CHECK (blurred.red (2, 45) == doctest::Approx (0.0).epsilon (0.01));
    CHECK (blurred.red (157, 45) == doctest::Approx (255.0).epsilon (0.01));

    //  A wider radius reaches further.
    const auto wider = drawnWhole ({ rightHalf ("RUN00001", 1), blurCue ("RUN00002", 1, 2, 90.0) });
    CHECK (wider.red (60, 45) > blurred.red (60, 45) + 10.0);

    //  At half its opacity: halfway between sharp and blurred.
    const auto half = drawnWhole ({ rightHalf ("RUN00001", 1), blurCue ("RUN00002", 1, 2, 30.0) }, { 1.0, 0.5 });
    CHECK (half.red (78, 45) == doctest::Approx ((sharp.red (78, 45) + blurred.red (78, 45)) / 2.0).epsilon (0.01));

    //  Its outline the top half: the bottom stays sharp; turned inside out, the top does.
    auto top = blurCue ("RUN00002", 1, 2, 30.0);
    top.shape.count = 4;
    const float xs[4] { 0.0f, 1.0f, 1.0f, 0.0f };
    const float ys[4] { 0.0f, 0.0f, 0.5f, 0.5f };

    for (int n = 0; n < 4; ++n)
    {
        top.shape.x[n] = xs[n];
        top.shape.y[n] = ys[n];
    }

    const auto upper = drawnWhole ({ rightHalf ("RUN00001", 1), top });
    CHECK (upper.red (78, 10) > 60.0);
    CHECK (upper.red (78, 80) == doctest::Approx (0.0));

    top.shape.invert = true;
    const auto lower = drawnWhole ({ rightHalf ("RUN00001", 1), top });
    CHECK (lower.red (78, 10) == doctest::Approx (0.0));
    CHECK (lower.red (78, 80) > 60.0);

    //  What lies above it is not blurred: a white panel on top, its edge sharp.
    auto above = rightHalf ("RUN00003", 3);
    above.layer = 2;
    const auto over = drawnWhole ({ fill ("RUN00004", "C1", 0, 1, 0x000000), blurCue ("RUN00002", 1, 2, 30.0), above });
    CHECK (over.red (78, 45) == doctest::Approx (0.0));
    CHECK (over.red (81, 45) == doctest::Approx (255.0));

    //  A radius of nought, or no opacity, blurs nothing.
    const auto none = drawnWhole ({ rightHalf ("RUN00001", 1), blurCue ("RUN00002", 1, 2, 0.0) });
    CHECK (none.red (78, 45) == doctest::Approx (0.0));
}

TEST_CASE ("video compositor: a blur cue's radius moved by a fade's points, and two blur cues blurring more than one (§61, AKN)")
{
    Memory memory;
    video::RegionSink sink { *memory.region };

    sink.show (rightHalf ("RUN00001", 1));
    sink.opacity ("RUN00001", { 0, 1.0 });
    sink.show (blurCue ("RUN00002", 1, 2, 0.0));
    sink.opacity ("RUN00002", { 0, 1.0 });

    //  From nought at sample 0 to 60 at sample 1000.
    sink.move ("RUN00002", video::Property::blur, { 0, 0.0 });
    sink.move ("RUN00002", video::Property::blur, { 1000, 60.0 });

    const auto layers = layersOf (*memory.region);
    const auto stack = video::stackOf (layers, "C1");
    std::vector<double> start, middle, end;
    video::compositeInto (stack, 0, 160.0, 90.0, 160, 90, nullptr, start);
    video::compositeInto (stack, 500, 160.0, 90.0, 160, 90, nullptr, middle);
    video::compositeInto (stack, 1000, 160.0, 90.0, 160, 90, nullptr, end);

    const auto redAt = [] (const std::vector<double>& rgb, int column) { return rgb[video::pyramid::indexOf (column, 45, 160, 0)]; };
    CHECK (redAt (start, 70) == doctest::Approx (0.0));
    CHECK (redAt (middle, 70) > 1.0);
    CHECK (redAt (end, 70) > redAt (middle, 70));

    //  Two of thirty blur more than one.
    const auto once = drawnWhole ({ rightHalf ("RUN00001", 1), blurCue ("RUN00002", 1, 2, 30.0) });
    const auto twice = drawnWhole ({ rightHalf ("RUN00001", 1), blurCue ("RUN00002", 1, 2, 30.0), blurCue ("RUN00003", 1, 3, 30.0) });
    CHECK (twice.red (70, 45) > once.red (70, 45));
}

TEST_CASE ("video compositor: M66, what a blur cue costs the monitor - a preview and a tile drawn whole on the processor (bench, §61)")
{
    //  A MEASUREMENT, NOT A CHECK: run with WFG_VIDEO_BENCH set.
    if (juce::SystemStats::getEnvironmentVariable ("WFG_VIDEO_BENCH", {}).isEmpty())
        return;

    for (const auto radius : { 20.0, 100.0, 400.0 })
        for (const auto& [width, height] : { std::pair { 256, 144 }, std::pair { 512, 288 } })
        {
            Memory memory;
            video::RegionSink sink { *memory.region };
            sink.show (rightHalf ("RUN00001", 1));
            sink.opacity ("RUN00001", { 0, 1.0 });
            sink.show (blurCue ("RUN00002", 1, 2, radius));
            sink.opacity ("RUN00002", { 0, 1.0 });

            const auto layers = layersOf (*memory.region);
            const auto stack = video::stackOf (layers, "C1");
            std::vector<double> rgb;

            const auto began = std::chrono::steady_clock::now();

            for (int n = 0; n < 10; ++n)
                video::compositeInto (stack, 10, 1920.0, 1080.0, width, height, nullptr, rgb);

            const auto each = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - began).count() / 10.0;
            MESSAGE ("M66 monitor, " << width << "x" << height << " of a 1080p canvas, radius " << radius << " px: " << each << " ms");
        }
}

TEST_CASE ("video compositor: normal, add, screen and multiply, in display space")
{
    /*  GREY (128) UNDER, AND A HALF-RED LAYER OVER IT AT FULL OPACITY, each
        blend on its own canvas - the numbers the GPU's equations give. */
    Memory memory;
    video::RegionSink sink { *memory.region };

    const auto put = [&sink] (const char* id, const char* canvas, std::uint64_t order, std::uint32_t paint,
                              const char* blend)
    {
        video::LayerSpec spec;
        spec.id = id;
        spec.canvas = canvas;
        spec.order = order;
        spec.source = "fill";
        spec.paint = paint;
        spec.blend = blend;
        sink.show (spec);
        sink.opacity (id, { 0, 1.0 });
    };

    const char* blends[] { "normal", "add", "screen", "multiply" };
    const char* canvases[] { "N", "A", "S", "M" };

    for (int n = 0; n < 4; ++n)
    {
        put ((std::string ("GREY000") + std::to_string (n)).c_str(), canvases[n], 1, 0x808080, "normal");
        put ((std::string ("OVER000") + std::to_string (n)).c_str(), canvases[n], 2, 0x800000, blends[n]);
    }

    const auto layers = layersOf (*memory.region);
    const auto at = [&layers] (const char* canvas) { return video::fillsAt (video::stackOf (layers, canvas), 10); };

    CHECK (at ("N") == 0x800000u);      // normal: covered
    CHECK (at ("A") == 0xFF8080u);      // add: 128 + 128, clamped
    CHECK (at ("S") == 0xC08080u);      // screen: 1 - (1 - .5)(1 - .5) = .75
    CHECK (at ("M") == 0x400000u);      // multiply: .5 x .5, and nought where red has none
}

TEST_CASE ("video mask: a shape filled even-odd, its edge feathered, turned inside out")
{
    video::mask::Shape square;
    const float xs[] { 0.25f, 0.75f, 0.75f, 0.25f }, ys[] { 0.25f, 0.25f, 0.75f, 0.75f };

    for (int n = 0; n < 4; ++n)
    {
        square.x[n] = xs[n];
        square.y[n] = ys[n];
    }

    square.count = 4;

    /*  (u, v) as a texture is addressed, v from the bottom. */
    CHECK (video::mask::coverAt (square, 0.5, 0.5, 1920.0, 1080.0) == doctest::Approx (1.0));
    CHECK (video::mask::coverAt (square, 0.1, 0.5, 1920.0, 1080.0) == doctest::Approx (0.0));
    CHECK (video::mask::coverAt (square, 0.5, 0.9, 1920.0, 1080.0) == doctest::Approx (0.0));

    /*  FEATHERED 100 PIXELS: half at the edge, full fifty inside it. */
    square.feather = 100.0f;
    CHECK (video::mask::coverAt (square, 0.25, 0.5, 1920.0, 1080.0) == doctest::Approx (0.5).epsilon (0.01));
    CHECK (video::mask::coverAt (square, (480.0 + 50.0) / 1920.0, 0.5, 1920.0, 1080.0) == doctest::Approx (1.0));
    CHECK (video::mask::coverAt (square, (480.0 - 25.0) / 1920.0, 0.5, 1920.0, 1080.0) == doctest::Approx (0.25).epsilon (0.01));

    square.feather = 0.0f;
    square.invert = true;
    CHECK (video::mask::coverAt (square, 0.5, 0.5, 1920.0, 1080.0) == doctest::Approx (0.0));
    CHECK (video::mask::coverAt (square, 0.1, 0.5, 1920.0, 1080.0) == doctest::Approx (1.0));

    /*  NO SHAPE covers nothing - everything, inverted. */
    video::mask::Shape none;
    CHECK (video::mask::coverAt (none, 0.5, 0.5, 1920.0, 1080.0) == doctest::Approx (0.0));
    none.invert = true;
    CHECK (video::mask::coverAt (none, 0.5, 0.5, 1920.0, 1080.0) == doctest::Approx (1.0));
}

TEST_CASE ("video compositor: a black mask laid over a white fill blacks out its shape and nothing else")
{
    Memory memory;
    video::RegionSink sink { *memory.region };

    video::LayerSpec white;
    white.id = "RUN00001";
    white.canvas = "C1";
    white.order = 1;
    white.source = "fill";
    white.paint = 0xFFFFFF;
    sink.show (white);
    sink.opacity ("RUN00001", { 0, 1.0 });

    video::LayerSpec door;
    door.id = "RUN00002";
    door.canvas = "C1";
    door.layer = 5;
    door.order = 2;
    door.source = "mask";
    door.paint = 0x000000;

    const float xs[] { 0.4f, 0.6f, 0.6f, 0.4f }, ys[] { 0.2f, 0.2f, 1.0f, 1.0f };

    for (int n = 0; n < 4; ++n)
    {
        door.shape.x[n] = xs[n];
        door.shape.y[n] = ys[n];
    }

    door.shape.count = 4;
    sink.show (door);
    sink.opacity ("RUN00002", { 0, 1.0 });

    const auto layers = layersOf (*memory.region);
    const auto stack = video::stackOf (layers, "C1");

    /*  THE DOOR'S MIDDLE IS BLACK; beside it, and above its top, still white.
        (x, y) from the canvas's middle, y up. */
    CHECK (video::colourAt (stack, 10, 1920.0, 1080.0, 0.0, -200.0, nullptr) == 0x000000u);
    CHECK (video::colourAt (stack, 10, 1920.0, 1080.0, 400.0, -200.0, nullptr) == 0xFFFFFFu);
    CHECK (video::colourAt (stack, 10, 1920.0, 1080.0, 0.0, 400.0, nullptr) == 0xFFFFFFu);
}

//==============================================================================
TEST_CASE ("video mapping: the mesh nobody moved fills the display, a corner pinned moves, the surface runs through its points")
{
    /*  THE IDENTITY, at every size. */
    for (const auto& size : { std::pair { 2, 2 }, std::pair { 3, 3 }, std::pair { 5, 4 } })
    {
        const auto mesh = video::Mesh::identity (size.first, size.second);
        CHECK (mesh.isIdentity());

        for (const auto& [s, t] : { std::pair { 0.0, 0.0 }, std::pair { 0.37, 0.81 }, std::pair { 1.0, 0.5 } })
        {
            double x = 0.0, y = 0.0;
            video::meshAt (mesh, s, t, x, y);
            CHECK (x == doctest::Approx (s));
            CHECK (y == doctest::Approx (t));
        }
    }

    /*  A KEYSTONE: the top-right corner pulled in. The corner lands where it
        was put; the opposite one does not move. */
    auto keystone = video::Mesh::identity();
    keystone.x[1] = 0.8f;
    keystone.y[1] = 0.1f;
    CHECK_FALSE (keystone.isIdentity());

    double x = 0.0, y = 0.0;
    video::meshAt (keystone, 1.0, 0.0, x, y);
    CHECK (x == doctest::Approx (0.8));
    CHECK (y == doctest::Approx (0.1));

    video::meshAt (keystone, 0.0, 1.0, x, y);
    CHECK (x == doctest::Approx (0.0));
    CHECK (y == doctest::Approx (1.0));

    /*  A 3 x 3 GRID with its middle point raised: the surface passes through
        it, and moves smoothly on either side. */
    auto bowed = video::Mesh::identity (3, 3);
    bowed.y[4] = 0.4f;

    video::meshAt (bowed, 0.5, 0.5, x, y);
    CHECK (x == doctest::Approx (0.5));
    CHECK (y == doctest::Approx (0.4));

    double yLeft = 0.0, yRight = 0.0;
    video::meshAt (bowed, 0.45, 0.5, x, yLeft);
    video::meshAt (bowed, 0.55, 0.5, x, yRight);
    CHECK (yLeft == doctest::Approx (yRight));
    CHECK (yLeft > 0.4);
    CHECK (yLeft < 0.5);

    /*  A GRID THE WRONG SIZE is the identity. */
    video::Mesh broken;
    broken.columns = 3;
    broken.rows = 3;
    broken.x = { 0.0f };
    broken.y = { 0.0f };
    video::meshAt (broken, 0.3, 0.6, x, y);
    CHECK (x == doctest::Approx (0.3));
    CHECK (y == doctest::Approx (0.6));
}

TEST_CASE ("video mapping: an output's ASC CDL, and the identity when it is not set")
{
    const auto none = video::Cdl::from ({});
    CHECK (none.isIdentity());

    /*  SLOPE HALF ON RED, OFFSET A TENTH ON GREEN, POWER TWO ON BLUE. */
    const auto cdl = video::Cdl::from ({ 0.5, 1.0, 1.0, 0.0, 0.1, 0.0, 1.0, 1.0, 2.0, 1.0 });
    CHECK_FALSE (cdl.isIdentity());

    double r = 0.8, g = 0.5, b = 0.5;
    video::applyCdl (cdl, r, g, b);
    CHECK (r == doctest::Approx (0.4));
    CHECK (g == doctest::Approx (0.6));
    CHECK (b == doctest::Approx (0.25));

    /*  SATURATION NOUGHT is grey at luma. */
    const auto grey = video::Cdl::from ({ 1, 1, 1, 0, 0, 0, 1, 1, 1, 0 });
    r = 1.0; g = 0.0; b = 0.0;
    video::applyCdl (grey, r, g, b);
    CHECK (r == doctest::Approx (0.2126));
    CHECK (g == doctest::Approx (0.2126));
}

TEST_CASE ("video mapping: the alignment grid - sixteen columns, square-ish rows, thin lines, thicker centre lines, an outline (§68, ANX)")
{
    CHECK (video::gridRows (1920, 1080) == 9);
    CHECK (video::gridRows (1920, 1200) == 10);
    CHECK (video::gridRows (1080, 1920) == 28);
    CHECK (video::gridRows (4000, 10) == 1);

    CHECK (video::gridLine (1920, 1080) == 3);
    CHECK (video::gridLine (3840, 2160) == 5);
    CHECK (video::gridLine (64, 36) == 1);
    CHECK (video::gridLine (0, 0) == 1);

    const auto bars = video::gridBars (1920, 1080);

    //  Fifteen inner columns, eight inner rows, the two centre lines and the four edges.
    CHECK (video::gridLineBars (1920, 1080).size() == 15u + 8u + 2u + 4u);

    const auto covered = [&bars] (int x, int y)
    {
        return std::any_of (bars.begin(), bars.end(), [x, y] (const video::GridBar& bar)
                            { return x >= bar.x && x < bar.x + bar.w && y >= bar.y && y < bar.y + bar.h; });
    };

    //  On a line, on the outline, at the centre; and a cell's middle left clear.
    CHECK (covered (120, 500));         // the first inner column, 1920 / 16
    CHECK (covered (700, 120));         // the first inner row, 1080 / 9
    CHECK (covered (0, 500));
    CHECK (covered (1919, 500));
    CHECK (covered (700, 0));
    CHECK (covered (700, 1079));
    CHECK (covered (962, 300));         // the centre line, twice as thick
    CHECK_FALSE (covered (60, 60));
    CHECK_FALSE (covered (1000, 650));

    //  Every bar inside the picture, and the centre ones twice a line's thickness.
    for (const auto& bar : bars)
    {
        CHECK (bar.x >= 0);
        CHECK (bar.y >= 0);
        CHECK (bar.x + bar.w <= 1920);
        CHECK (bar.y + bar.h <= 1080);
    }

    const auto lines = video::gridLineBars (1920, 1080);
    CHECK (std::count_if (lines.begin(), lines.end(), [] (const video::GridBar& bar) { return bar.w == 6 || bar.h == 6; }) == 2);

    /*  AND ITS CIRCLES (the author, 2026-11-23): the full height, centred, and
        a third of the height across in each corner, touching its edges. */
    CHECK (covered (421, 540));         // the big one's left, 960 - 540
    CHECK (covered (1498, 540));        // and its right
    CHECK (covered (960, 1));           // its foot
    CHECK (covered (960, 1078));        // its top
    CHECK (covered (180, 358));         // the bottom-left corner's top, 2 x 1080 / 6
    CHECK (covered (1740, 1078));       // the top-right corner's top
    CHECK (covered (1918, 900));        // the top-right corner's right
    CHECK_FALSE (covered (180, 180));   // the corner circle's middle
    CHECK_FALSE (covered (700, 650));   // inside the big one, off every line

    //  A run the same as the row below's is grown rather than drawn again.
    CHECK (video::gridCircleBars (1920, 1080).size() < 4u * 1080u);

    //  A portrait canvas: the full-height circle outgrows the width and is cut at its sides.
    for (const auto& bar : video::gridBars (1080, 1920))
    {
        CHECK (bar.x >= 0);
        CHECK (bar.x + bar.w <= 1080);
        CHECK (bar.y + bar.h <= 1920);
    }

    //  A tiny canvas still gets lines a pixel wide.
    for (const auto& bar : video::gridBars (16, 9))
        CHECK ((bar.w >= 1 && bar.h >= 1));
}

TEST_CASE ("video mapping: Identify is a frame in the output's colour and its number, and no cross (the author, 2026-11-23)")
{
    /*  "The identify and grid do double duty": a white frame and a white cross
        was most of an alignment grid. Now each output says its own number in
        its own colour, so every wall can be identified at once. */
    const auto inside = [] (const video::GridBar& bar, int width, int height)
    {
        return bar.x >= 0 && bar.y >= 0 && bar.w > 0 && bar.h > 0 && bar.x + bar.w <= width && bar.y + bar.h <= height;
    };

    const auto covered = [] (const std::vector<video::GridBar>& bars, int x, int y)
    {
        return std::any_of (bars.begin(), bars.end(), [x, y] (const video::GridBar& bar)
                            { return x >= bar.x && x < bar.x + bar.w && y >= bar.y && y < bar.y + bar.h; });
    };

    const auto one = video::identifyPattern (1, 1920, 1080);

    //  A frame of four edges, thick enough to find from the back of the room.
    REQUIRE (one.frame.size() == 4u);
    CHECK (covered (one.frame, 0, 540));
    CHECK (covered (one.frame, 1919, 540));
    CHECK (covered (one.frame, 960, 0));
    CHECK (covered (one.frame, 960, 1079));
    CHECK (covered (one.frame, 17, 540));      // a sixtieth of the shorter side, 18 px at 1080
    CHECK_FALSE (covered (one.frame, 200, 540));

    //  A "1" is two segments, both on the right of the digit; no cross through the middle of the wall.
    CHECK (one.digits.size() == 2u);
    CHECK_FALSE (covered (one.digits, 100, 540));
    CHECK_FALSE (covered (one.digits, 960, 100));

    //  "12" is the two segments and the five of a 2; "8" all seven.
    CHECK (video::identifyPattern (12, 1920, 1080).digits.size() == 7u);
    CHECK (video::identifyPattern (8, 1920, 1080).digits.size() == 7u);

    //  Every bar inside the picture, and the digits on their plate.
    for (const auto number : { 1, 8, 12, 99, 128 })
        for (const auto& [width, height] : { std::pair { 1920, 1080 }, std::pair { 1080, 1920 }, std::pair { 64, 36 } })
        {
            CAPTURE (number);
            CAPTURE (width);
            const auto pattern = video::identifyPattern (number, width, height);

            for (const auto& bar : pattern.frame)
                CHECK (inside (bar, width, height));

            CHECK (inside (pattern.plate, width, height));

            for (const auto& bar : pattern.digits)
            {
                CHECK (bar.x >= pattern.plate.x);
                CHECK (bar.y >= pattern.plate.y);
                CHECK (bar.x + bar.w <= pattern.plate.x + pattern.plate.w);
                CHECK (bar.y + bar.h <= pattern.plate.y + pattern.plate.h);
            }
        }

    //  Eight colours, each its own, and the ninth output round again to the first's.
    const auto apart = [] (const float (&a)[3], const float (&b)[3])
    {
        return std::abs (a[0] - b[0]) + std::abs (a[1] - b[1]) + std::abs (a[2] - b[2]);
    };

    float colours[8][3] {};

    for (auto number = 1; number <= 8; ++number)
    {
        auto& rgb = colours[number - 1];
        video::identifyColour (number, rgb);

        //  Never white, which is the grid's.
        CHECK ((rgb[0] < 0.99f || rgb[1] < 0.99f || rgb[2] < 0.99f));

        for (auto before = 0; before < number - 1; ++before)
            CHECK (apart (rgb, colours[before]) > 0.3f);
    }

    float ninth[3] {};
    video::identifyColour (9, ninth);
    CHECK (apart (ninth, colours[0]) < 1.0e-6f);
}

TEST_CASE ("video host: an output's mesh and CDL reach the region with its configuration")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-mapping-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = "no renderer is started by this test";

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);
    REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/mesh", "0 0 0.9 0.1 0 1 1 1").ok);
    REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/cdl", "1 1 1 0 0 0 1 1 1 0.5").ok);
    REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/enabled", "false").ok);

    {
        video::VideoHost host { spec };
        host.configure (document);

        video::region::ConfigReading config;
        REQUIRE (video::region::readConfig (*host.regionForTests(), config));
        REQUIRE (config.outputs.size() == 1);

        const auto& output = config.outputs.front();
        CHECK (output.mesh.columns == 2);
        CHECK (output.mesh.rows == 2);
        REQUIRE (output.mesh.x.size() == 4);
        CHECK (output.mesh.x[1] == doctest::Approx (0.9f));
        CHECK (output.mesh.y[1] == doctest::Approx (0.1f));
        CHECK_FALSE (output.mesh.isIdentity());
        CHECK (output.cdl.saturation == doctest::Approx (0.5));

        /*  A MESH THE WRONG SIZE for its grid is the identity. */
        REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/mesh", "0 0 1 1").ok);
        host.configure (document);
        REQUIRE (video::region::readConfig (*host.regionForTests(), config));
        CHECK (config.outputs.front().mesh.isIdentity());
    }

    folder.deleteRecursively();
}

//==============================================================================
TEST_CASE ("video region: a canvas's level reaches the renderer by the canvas's name")
{
    /*  Namespace draft §38, WT: the engine writes every canvas's level, the
        renderer reads one by name each frame - 1 when no slot names it. */
    Memory memory;
    auto& region = *memory.region;
    video::RegionSink writer { region };

    CHECK (video::region::canvasLevelOf (region, "VD000011") == doctest::Approx (1.0));
    writer.canvasLevels ({ { "VD000011", 0.25 }, { "VD000012", 0.75 } });
    CHECK (video::region::canvasLevelOf (region, "VD000011") == doctest::Approx (0.25));
    CHECK (video::region::canvasLevelOf (region, "VD000012") == doctest::Approx (0.75));
    CHECK (video::region::canvasLevelOf (region, "VD0000ZZ") == doctest::Approx (1.0));
    writer.canvasLevels ({ { "VD000012", 0.5 } });
    CHECK (video::region::canvasLevelOf (region, "VD000011") == doctest::Approx (1.0));
}

TEST_CASE ("video region: the renderer's tints reach the engine by name, and a slot let go says nothing")
{
    Memory memory;
    auto& region = *memory.region;

    CHECK (video::region::readTints (region.layerTints).empty());

    video::region::writeTint (region.layerTints[0], "RUN00001", 0x2040A0u);
    video::region::writeTint (region.layerTints[1], "RUN00002", 0xFFFFFFu);
    video::region::writeTint (region.canvasTints[0], "CANVAS01", 0x101010u);

    const auto layers = video::region::readTints (region.layerTints);
    REQUIRE (layers.size() == 2);
    CHECK (layers[0] == std::pair<std::string, std::uint32_t> { "RUN00001", 0x2040A0u });
    CHECK (video::region::readTints (region.canvasTints).size() == 1);

    video::region::writeTint (region.layerTints[1], {}, 0);
    CHECK (video::region::readTints (region.layerTints).size() == 1);
}

//==============================================================================
/*  NAMESPACE DRAFT 40 (WY): several canvases on one output, each through a
    warp of its own; and the canvases drawn small for the video monitor. */
TEST_CASE ("video host: an output's zones reach the region bottom first, by their canvas, blend, opacity and warp (§40)")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-zones-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = "no renderer is started by this test";

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);
    REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/enabled", "false").ok);

    const auto left = document.createZone ("VD000021", "VD000011");
    const auto right = document.createZone ("VD000021", {});
    REQUIRE (left.ok);
    REQUIRE (right.ok);

    //  Not on a canvas, nor on anything but an output.
    CHECK_FALSE (document.createZone ("VD000011", {}).ok);
    CHECK_FALSE (document.createZone ("VD000021", "VD000021").ok);

    REQUIRE (document.setAttribute ("/godot/zone/" + left.id + "/blend", "add").ok);
    REQUIRE (document.setAttribute ("/godot/zone/" + left.id + "/opacity", "50").ok);
    REQUIRE (document.setAttribute ("/godot/zone/" + left.id + "/mesh", "0 0 0.5 0 0 1 0.5 1").ok);

    {
        video::VideoHost host { spec };
        host.configure (document);

        video::region::ConfigReading config;
        REQUIRE (video::region::readConfig (*host.regionForTests(), config));
        REQUIRE (config.outputs.size() == 1);

        const auto& zones = config.outputs.front().zones;
        REQUIRE (zones.size() == 2);
        CHECK (zones[0].canvas == "VD000011");
        CHECK (zones[0].blend == video::region::Blend::add);
        CHECK (zones[0].opacity == doctest::Approx (0.5));
        REQUIRE (zones[0].mesh.x.size() == 4);
        CHECK (zones[0].mesh.x[1] == doctest::Approx (0.5f));
        CHECK_FALSE (zones[0].mesh.isIdentity());

        //  A new zone is the whole output, normal and solid, until moved.
        CHECK (zones[1].canvas.empty());
        CHECK (zones[1].blend == video::region::Blend::normal);
        CHECK (zones[1].opacity == doctest::Approx (1.0));
        CHECK (zones[1].mesh.isIdentity());

        //  Taken away, it goes from the region with the next configuration.
        REQUIRE (document.remove (right.id).ok);
        host.configure (document);
        REQUIRE (video::region::readConfig (*host.regionForTests(), config));
        CHECK (config.outputs.front().zones.size() == 1);
    }

    folder.deleteRecursively();
}

TEST_CASE ("video host: while a monitor watches, a renderer with no window draws every canvas small, its shape kept (§40)")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-monitor-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        REQUIRE (host.isOpen());
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        const auto at = clock.now();
        host.sink().show (fill ("RUN00001", "VD000011", 0, 1, 0x2040A0));
        host.sink().opacity ("RUN00001", { at, 1.0 });

        //  Nobody watching: nothing is drawn for anybody.
        for (int n = 0; n < 30; ++n)
            tickUntil (host, clock, [] { return false; }, 10);

        CHECK (host.canvasPictures().empty());

        host.setMonitoring (true);

        std::vector<video::VideoHost::CanvasPicture> pictures;
        CHECK (tickUntil (host, clock, [&]
                          {
                              pictures = host.canvasPictures();
                              return ! pictures.empty() && pictures.front().rgb.size() >= 3
                                       && pictures.front().rgb[0] == 0x20 && pictures.front().rgb[1] == 0x40
                                       && pictures.front().rgb[2] == 0xA0;
                          }));

        REQUIRE_FALSE (pictures.empty());
        CHECK (pictures.front().canvasId == "VD000011");
        CHECK (pictures.front().width <= video::region::previewWidth);
        CHECK (pictures.front().height <= video::region::previewHeight);
        CHECK (pictures.front().rgb.size() == static_cast<std::size_t> (3 * pictures.front().width * pictures.front().height));

        host.setMonitoring (false);
    }

    folder.deleteRecursively();
}

#if JUCE_WINDOWS
//==============================================================================
/*  AN OUTPUT SENT OVER SPOUT, THE WHOLE WAY (namespace draft §44, YA; N.1): the
    show sets the fixture's output to spout under a name; the host writes it to
    the region; a renderer with no window draws it on its render thread, on
    WARP where the machine has no graphics card, and Spout shares it; this
    process - as another program would - finds it by that name and reads the
    fill the engine put up. Spout's headers last: they bring windowsx.h's
    macros. */
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <spout/SpoutDX.h>

TEST_CASE ("video host: an output set to spout is sent by a renderer with no window, and another program reads it (N.1)")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-spout-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    const auto name = "Go.dot spout test " + std::to_string (GetCurrentProcessId());
    REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/kind", "spout").ok);
    REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/sendName", name).ok);
    REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/frameRate", "30").ok);

    /*  BOTH ON WARP: Spout shares a picture only between programs on the
        same graphics card, and this one's receiver is made on WARP. */
    SetEnvironmentVariableA ("WFG_VIDEO_SOFTWARE", "1");

    TestClock clock;
    video::VideoHost host { spec };
    host.configure (document);

    REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));
    SetEnvironmentVariableA ("WFG_VIDEO_SOFTWARE", nullptr);

    REQUIRE (tickUntil (host, clock, [&host]
                        {
                            const auto said = host.readouts();
                            const auto* output = said.output ("VD000021");
                            return output != nullptr && output->bound && output->framesPresented > 3;
                        }, 15000));

    host.sink().show (fill ("RUN00001", "VD000011", 0, 1, 0x50A020));
    host.sink().opacity ("RUN00001", { clock.now() - 48000, 1.0 });

    /*  ANOTHER PROGRAM: its own device, the sender found by its name. */
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    REQUIRE (SUCCEEDED (D3D11CreateDevice (nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                           D3D11_SDK_VERSION, &device, nullptr, &context)));

    std::uint32_t received = 0xFFFFFFFFu;

    {
        spoutDX receiver;
        REQUIRE (receiver.OpenDirectX11 (device));
        receiver.SetReceiverName (name.c_str());

        tickUntil (host, clock, [&]
        {
            if (! receiver.ReceiveTexture() || receiver.IsUpdated())
                return false;

            auto* texture = receiver.GetSenderTexture();

            if (texture == nullptr)
                return false;

            D3D11_TEXTURE2D_DESC desc {};
            texture->GetDesc (&desc);
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.MiscFlags = 0;

            ID3D11Texture2D* staging = nullptr;

            if (FAILED (device->CreateTexture2D (&desc, nullptr, &staging)))
                return false;

            context->CopyResource (staging, texture);
            D3D11_MAPPED_SUBRESOURCE mapped {};

            if (SUCCEEDED (context->Map (staging, 0, D3D11_MAP_READ, 0, &mapped)))
            {
                const auto* pixel = static_cast<const std::uint8_t*> (mapped.pData) + (desc.Height / 2) * mapped.RowPitch + 4 * (desc.Width / 2);
                const auto bgra = desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM;
                received = (static_cast<std::uint32_t> (pixel[bgra ? 2 : 0]) << 16) | (static_cast<std::uint32_t> (pixel[1]) << 8)
                         | static_cast<std::uint32_t> (pixel[bgra ? 0 : 2]);
                context->Unmap (staging, 0);
            }

            staging->Release();

            //  The fill, once it has reached the picture sent.
            return std::abs (static_cast<int> ((received >> 8) & 0xffu) - 0xA0) <= 2;
        }, 10000);

        receiver.ReleaseReceiver();
        receiver.CloseDirectX11();
    }

    context->Release();
    device->Release();

    INFO ("received " << received);
    CHECK (std::abs (static_cast<int> ((received >> 16) & 0xffu) - 0x50) <= 2);
    CHECK (std::abs (static_cast<int> ((received >> 8) & 0xffu) - 0xA0) <= 2);
    CHECK (std::abs (static_cast<int> (received & 0xffu) - 0x20) <= 2);

    const auto said = host.readouts();
    const auto* output = said.output ("VD000021");
    REQUIRE (output != nullptr);
    CHECK (output->bound);
    CHECK (output->problem.empty());
}
/*  AN INSERT'S SEND, BEFORE ANY CUE (namespace draft §47, AAK): declared with
    nothing named to come back from and no output switched on, its send is up -
    black - for another program to find and patch to, and stays up: it used to
    be made again every two seconds while no return was named, and Spout listed
    it only once a cue had gone through. */
TEST_CASE ("video host: an insert's send is there before any cue goes through it, black, and stays with nothing named to come back (§47)")
{
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-insert-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);
    REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/enabled", "false").ok);

    const auto name = "Go.dot insert test " + std::to_string (GetCurrentProcessId()) + " (send)";
    REQUIRE (document.createVideoInsert ("Spout insert 1", "spout", name, {}).ok);

    SetEnvironmentVariableA ("WFG_VIDEO_SOFTWARE", "1");

    TestClock clock;
    video::VideoHost host { spec };
    host.configure (document);

    //  No output on: the insert alone keeps the renderer running.
    REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));
    SetEnvironmentVariableA ("WFG_VIDEO_SOFTWARE", nullptr);

    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    REQUIRE (SUCCEEDED (D3D11CreateDevice (nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                           D3D11_SDK_VERSION, &device, nullptr, &context)));

    {
        spoutDX receiver;
        REQUIRE (receiver.OpenDirectX11 (device));
        receiver.SetReceiverName (name.c_str());

        //  Found, with no cue through it.
        CHECK (tickUntil (host, clock, [&] { return receiver.ReceiveTexture() && receiver.GetSenderTexture() != nullptr; }, 10000));

        //  And still there five seconds on, whatever the missing return does.
        auto lost = 0;
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (5);

        while (std::chrono::steady_clock::now() < until)
        {
            host.tick (clock.now(), 48000);

            if (! receiver.ReceiveTexture())
                ++lost;

            std::this_thread::sleep_for (std::chrono::milliseconds (100));
        }

        CHECK (lost == 0);

        receiver.ReleaseReceiver();
        receiver.CloseDirectX11();
    }

    context->Release();
    device->Release();

    //  The state says which side is missing, in words.
    CHECK (tickUntil (host, clock, [&host]
                      {
                          const auto said = host.readouts();
                          const auto* insert = said.insert (said.inserts.empty() ? std::string {} : said.inserts.front().id);
                          return insert != nullptr && insert->problem == "nothing named to come back from";
                      }, 5000));

    folder.deleteRecursively();
}
#endif

TEST_CASE ("video host: a layer restated takes its new look and keeps its points, its place and its removal (§47)")
{
    /*  A PLAYING CUE EDITED (namespace draft §47, AAE): `restate` writes the
        look and nothing else - where the layer is in its fades and when it
        goes are as they were, which `show` would have started again. */
    Memory memory;
    auto& r = *memory.region;
    video::RegionSink sink { r };

    auto spec = fill ("RUN00001", "CANVAS01", 2, 7, 0x2040A0);
    sink.show (spec);
    sink.opacity ("RUN00001", { 1000, 0.0 });
    sink.opacity ("RUN00001", { 49000, 1.0 });
    sink.move ("RUN00001", video::Property::scale, { 2000, 150.0 });
    sink.remove ("RUN00001", 90000);

    spec.paint = 0xFF0000;
    spec.blend = "screen";
    spec.offsetX = 25.0;
    spec.grade.hue = 30.0;
    spec.shape.count = 3;
    spec.shape.x[1] = 0.5f;
    sink.restate (spec);

    const auto layers = layersOf (r);
    REQUIRE (layers.size() == 1);
    CHECK (layers[0].paint == 0xFF0000u);
    CHECK (layers[0].blend == video::region::Blend::screen);
    CHECK (layers[0].offsetX == doctest::Approx (25.0));
    CHECK (layers[0].grade.hue == doctest::Approx (30.0));
    CHECK (layers[0].shape.count == 3);
    CHECK (layers[0].shape.x[1] == doctest::Approx (0.5f));

    //  Its points, its place in the stack, its removal: untouched.
    CHECK (layers[0].ring (video::Property::opacity).count == 2);
    CHECK (layers[0].ring (video::Property::scale).count == 1);
    CHECK (layers[0].layer == 2);
    CHECK (layers[0].order == 7u);
    CHECK (layers[0].removeAt == 90000);

    //  And a layer nobody showed is restated nowhere.
    auto other = fill ("NOBODY01", "CANVAS01", 1, 1, 0x000000);
    sink.restate (other);
    CHECK (layersOf (r).size() == 1);
}

TEST_CASE ("video host: the analyser reads a picture's size and a movie's, for the picture panel's frame (§47)")
{
    /*  THE PICTURE PANEL (namespace draft §47, AAG) draws a fitted picture's
        frame in its own shape: the analyser, which every file a video cue
        names now reaches, reads a still's size by decoding it and a movie's
        from its index. */
    //  Its own name in this process: the C and fr_FR shards run this case side by side (2026-10-13).
    auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                    .getChildFile ("wfg-picture-sizes-" + juce::Uuid().toDashedString());
    REQUIRE (folder.createDirectory());

    {
        juce::Image still (juce::Image::RGB, 40, 30, true, juce::SoftwareImageType());
        juce::FileOutputStream out (folder.getChildFile ("logo.png"));
        REQUIRE (out.openedOk());
        REQUIRE (juce::PNGImageFormat().writeImageToStream (still, out));
    }

    using namespace wfg::testing::hapmovie;
    writeMovie (folder, "clip.mov", hapMovie (16, 8, { section (0xAB, solidDxt1 (16, 8, 0xFF8000)) }, 25));

    doc::ShowDocument document;
    const auto mediaFolder = folder.getFullPathName().toStdString();
    audio::MediaInfo info { document, mediaFolder };
    audio::MediaAnalyser analyser { info, mediaFolder };

    CHECK (analyser.queue ("logo.png"));
    CHECK (analyser.queue ("clip.mov"));
    REQUIRE (analyser.start());

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (60);

    while (analyser.outstanding() > 0 && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for (std::chrono::milliseconds (10));

    const auto records = info.snapshot();

    REQUIRE (records->count ("logo.png") == 1u);
    CHECK (records->at ("logo.png").width == 40);
    CHECK (records->at ("logo.png").height == 30);
    CHECK (records->at ("logo.png").pyramid == nullptr);      // a picture has no waveform

    REQUIRE (records->count ("clip.mov") == 1u);
    CHECK (records->at ("clip.mov").width == 16);
    CHECK (records->at ("clip.mov").height == 8);
    CHECK (records->at ("clip.mov").seconds > 0.0);

    /*  AND ITS STRIP (§47, AAI): found, published on its record, and kept
        beside the analysis of sounds to be read back. */
    REQUIRE (records->at ("clip.mov").strip != nullptr);
    CHECK (records->at ("clip.mov").strip->thumbnails.size() == 1u);
    CHECK (folder.getChildFile (".timbre").findChildFiles (juce::File::findFiles, false, "*.tms").size() == 1);

    analyser.stop();
    folder.deleteRecursively();
}

TEST_CASE ("video host: while the monitor watches, the picked cue is drawn alone in its canvas's shape, with no output switched on (§47)")
{
    /*  THE PICKED CUE'S TILE (namespace draft §47, AAH): the cue as it would
        look on its canvas, playing or not - here a red fill at half its size,
        so the middle is red and the corners black. A show with no output
        switched on has no renderer, until a monitor watches. */
    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-tile-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);
    REQUIRE (document.setAttribute ("/godot/videoOutput/VD000021/enabled", "false").ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        REQUIRE (host.isOpen());
        host.configure (document);

        //  No output on and nobody watching: no renderer.
        tickUntil (host, clock, [] { return false; }, 300);
        CHECK (host.readouts().renderer != "running");

        host.setMonitoring (true);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto look = fill ("VD000002", "VD000011", 0, 1, 0xC03010);
        look.scale = 50.0;
        host.showTile (look, 0.0, 1.0);

        const auto pixel = [] (const video::VideoHost::CueTile& tile, int x, int y)
        {
            const auto* at = tile.rgb.data() + 3 * (y * tile.width + x);
            return (static_cast<std::uint32_t> (at[0]) << 16) | (static_cast<std::uint32_t> (at[1]) << 8) | at[2];
        };

        video::VideoHost::CueTile tile;
        CHECK (tickUntil (host, clock, [&]
                          {
                              tile = host.cueTile();
                              return tile.width > 0 && tile.height > 0
                                       && pixel (tile, tile.width / 2, tile.height / 2) == 0xC03010u;
                          }));

        REQUIRE (tile.width > 0);
        CHECK (tile.width == video::region::tileWidth);       // the canvas's shape, 16 by 9
        CHECK (tile.height == video::region::tileHeight);
        CHECK (pixel (tile, 2, 2) == 0u);
        CHECK (pixel (tile, tile.width - 3, tile.height - 3) == 0u);

        //  Let go: nothing to read.
        host.hideTile();
        CHECK (host.cueTile().width == 0);

        host.setMonitoring (false);
    }

    folder.deleteRecursively();
}

TEST_CASE ("video host: the picked movie's tile shows the frame at the second asked, while the same movie plays another (§47)")
{
    /*  A MOVIE'S TILE (namespace draft §47, AAH): the frame under an in point
        being dragged, say, while the movie plays somewhere else on the canvas -
        the tile reads the file through a store of its own, so neither pulls the
        other's frame away. Red, blue, green, a second each. */
    using namespace wfg::testing::hapmovie;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-tile-movie-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    std::vector<Bytes> frames;
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0xFF0000)));
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0x0000FF)));
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0x00FF00)));
    const auto movie = writeMovie (folder, "three.mov", hapMovie (16, 8, frames, 1));

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));
        host.setMonitoring (true);

        auto& r = *host.regionForTests();

        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "movie";
        layer.file = movie.getFullPathName().toStdString();

        //  Playing at its first frame.
        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { clock.now(), 1.0 });
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 0.2 });

        std::int64_t seen = -1;
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFF0000u; }));

        //  Its tile asked at a second and a half: the second frame, and the canvas still on the first.
        auto look = layer;
        look.id = "VD000060";
        host.showTile (look, 1.5, 1.0);

        video::VideoHost::CueTile tile;
        CHECK (tickUntil (host, clock, [&]
                          {
                              tile = host.cueTile();

                              if (tile.width <= 0 || tile.height <= 0)
                                  return false;

                              const auto* at = tile.rgb.data() + 3 * ((tile.height / 2) * tile.width + tile.width / 2);
                              return at[0] == 0x00 && at[1] == 0x00 && at[2] == 0xFF;
                          }));

        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0xFF0000u; }));

        host.hideTile();
        host.setMonitoring (false);
    }

    folder.deleteRecursively();
}

//==============================================================================
/*  A MOVIE'S EDIT, RENDERED AND PLAYED (namespace draft §55.5): the render is
    a HAP movie like any other to the renderer with no window, its shots in
    the edit's order and its dissolve between them. */

TEST_CASE ("video host: a movie's edit rendered is played by a renderer with no window, the shots in their new order and the dissolve between them (§55.5)")
{
    using namespace wfg::testing::hapmovie;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-edit-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    /*  THREE SECONDS AT TEN A SECOND: red, green, blue. */
    std::vector<Bytes> frames;
    const std::uint32_t colours[3] { 0xFF0000, 0x00FF00, 0x0000FF };

    for (int n = 0; n < 30; ++n)
        frames.push_back (section (0xAB, solidDxt1 (16, 8, colours[n / 10])));

    const auto movie = writeMovie (folder, "three.mov", hapMovie (16, 8, frames, 10));

    /*  THE BLUE SECOND THEN THE GREEN, four frames of dissolve between. */
    doc::Section blue, green;
    blue.id = "B";  blue.in = 2.0;  blue.out = 3.0;
    blue.fadeIn = 0.0; blue.fadeOut = 0.4;
    green.id = "G"; green.in = 1.0; green.out = 2.0; green.fadeIn = 0.4; green.fadeOut = 0.0;

    const auto render = folder.getChildFile ("edit.mov");
    const auto result = video::movie::renderMovieEdit (movie.getFullPathName().toStdString(), { blue, green },
                                                       render.getFullPathName().toStdString());
    REQUIRE_MESSAGE (result.ok, result.problem);

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    {
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "movie";
        layer.file = render.getFullPathName().toStdString();

        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { clock.now(), 1.0 });
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 0.5 });

        std::int64_t seen = -1;
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x0000FFu; }));

        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 1.5 });
        CHECK (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x00FF00u; }));

        /*  INSIDE THE DISSOLVE, at 0.95 s: blue five eighths, and the red the
            incoming green's section runs back into three eighths. */
        const auto closeTo = [] (std::uint32_t colour, int wantRed, int wantGreen, int wantBlue, int within)
        {
            return std::abs (static_cast<int> ((colour >> 16) & 0xffu) - wantRed) <= within
                && std::abs (static_cast<int> ((colour >> 8) & 0xffu) - wantGreen) <= within
                && std::abs (static_cast<int> (colour & 0xffu) - wantBlue) <= within;
        };

        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 0.95 });
        CHECK (tickUntil (host, clock, [&] { return closeTo (probeOf (r, 0, seen), 96, 0, 159, 12); }));
    }

    folder.deleteRecursively();
}

TEST_CASE ("video host: a movie played, stopped and named again from its start shows its start at the next GO (namespace draft §89)")
{
    using namespace wfg::testing::hapmovie;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-again-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    std::vector<Bytes> frames;
    frames.push_back (section (0xAB, solidDxt1 (16, 8, 0xFF0000)));

    for (int n = 1; n < 250; ++n)
        frames.push_back (section (0xAB, solidDxt1 (16, 8, 0x0000FF)));

    const auto movie = writeMovie (folder, "long.mov", hapMovie (16, 8, frames, 25));
    const auto path = movie.getFullPathName().toStdString();

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;

    /*  The author, 2026-10-18 (namespace draft §89): stopped by Esc and
        named again from its start - with the stopped run's layer gone, and
        still up as Esc fades it - the next GO's layer shows its start at
        once, the frames there read again beside the old playhead. */
    for (const bool oldStillUp : { false, true })
    {
        CAPTURE (oldStillUp);
        video::VideoHost host { spec };
        host.configure (document);
        REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

        auto& r = *host.regionForTests();

        const auto readyAt = [&host]
        {
            const auto readouts = host.readouts();
            return readouts.heldCurrent && ! readouts.held.empty()
                     && readouts.held[0].state == video::region::HeldState::ready;
        };

        host.sink().prepare ({ { path, true, 0.0, 1 } });
        REQUIRE (tickUntil (host, clock, readyAt));

        video::LayerSpec layer;
        layer.id = "RUN00001";
        layer.canvas = "VD000011";
        layer.order = 1;
        layer.source = "movie";
        layer.file = path;

        auto shownAt = clock.now() + 960;
        host.sink().show (layer);
        host.sink().opacity ("RUN00001", { shownAt, 1.0 });
        host.sink().move ("RUN00001", video::Property::time, { shownAt, 0.0 });
        auto lag = lagToFirstSight (host, clock, r, shownAt, 0xFF0000);
        REQUIRE (lag >= 0);

        //  GO moved the standby on: the list no longer names it. It plays on, six seconds in.
        host.sink().prepare ({});
        host.sink().move ("RUN00001", video::Property::time, { clock.now(), 6.0 });
        std::int64_t seen = -1;
        REQUIRE (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x0000FFu; }));

        //  Esc, then the standby back on it: named again from its start.
        if (! oldStillUp)
            host.sink().remove ("RUN00001", clock.now());

        host.sink().prepare ({ { path, true, 0.0, 1 } });
        const auto readied = tickUntil (host, clock, readyAt);
        CHECK (readied);

        //  GO again: a new layer from the start shows red at once.
        layer.id = "RUN00002";
        layer.order = 2;
        shownAt = clock.now() + 960;
        host.sink().show (layer);
        host.sink().opacity ("RUN00002", { shownAt, 1.0 });
        host.sink().move ("RUN00002", video::Property::time, { shownAt, 0.0 });
        host.sink().prepare ({});
        lag = lagToFirstSight (host, clock, r, shownAt, 0xFF0000);
        CHECK (lag >= 0);
        CHECK (lag < seenSoonEnough);
    }

    folder.deleteRecursively();
}

/*  THE AUTHOR'S BENCH OF 2026-10-18 (namespace draft §91): a movie in the list,
    GO, Esc or a stop, the standby straight back on it, GO - black, "not before
    a rather long time", and in a group never. The engine's part was whole in
    his logs; the renderer's movie store had let go of the file's record in the
    same pass the layer named it again, and nothing made the record again while
    the file stayed open. Twelve times over, the movie's start is seen at once
    at every GO, whether the run before it ended at once or went Esc's road
    with the standby put back while its slot still lingered. */
TEST_CASE ("video host: a movie stopped and named again, then started as the list drops it, is seen at once, every time (namespace draft §91)")
{
    using namespace wfg::testing::hapmovie;

    juce::TemporaryFile work;
    const auto folder = work.getFile().getSiblingFile ("godot-video-every-time-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    folder.createDirectory();

    /*  SIXTEEN FRAMES OF 1920 BY 1080 at two a second - a megabyte each, so
        the reader's loops are long enough to straddle a pass of the renderer's
        - the first red, the rest blue; six seconds in is the thirteenth. */
    std::vector<Bytes> frames;
    frames.push_back (section (0xAB, solidDxt1 (1920, 1080, 0xFF0000)));

    for (int n = 1; n < 16; ++n)
        frames.push_back (section (0xAB, solidDxt1 (1920, 1080, 0x0000FF)));

    const auto movie = writeMovie (folder, "again.mov", hapMovie (1920, 1080, frames, 2));
    const auto path = movie.getFullPathName().toStdString();

    video::HostSpec spec;
    spec.workFolder = folder.getFullPathName().toStdString();
    spec.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
    spec.leadingArgs = { "video-render" };
    spec.headless = true;

    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    TestClock clock;
    video::VideoHost host { spec };
    host.configure (document);
    REQUIRE (tickUntil (host, clock, [&host] { return host.readouts().renderer == "running"; }));

    auto& r = *host.regionForTests();

    const auto readyAt = [&host]
    {
        const auto readouts = host.readouts();
        return readouts.heldCurrent && ! readouts.held.empty()
                 && readouts.held[0].state == video::region::HeldState::ready;
    };

    //  A tenth of a second of ticks: passes enough for the renderer to let go of what nobody names.
    const auto settle = [&host, &clock]
    {
        const auto from = clock.now();
        tickUntil (host, clock, [&clock, from] { return clock.now() > from + 4800; });
    };

    const video::Preload fromItsStart { path, true, 0.0, 1 };

    //  The standby on the movie, before the first GO.
    host.sink().prepare ({ fromItsStart });
    REQUIRE (tickUntil (host, clock, readyAt));

    int unseen = 0;
    int late = 0;

    for (int cycle = 0; cycle < 12; ++cycle)
    {
        CAPTURE (cycle);
        const auto id = "RUN000" + std::to_string (10 + cycle);

        /*  GO: the layer, its points, and the list that no longer names its
            file - the standby moved on - written in one breath, as the Runner
            writes them in one tick. */
        video::LayerSpec layer;
        layer.id = id;
        layer.canvas = "VD000011";
        layer.order = static_cast<std::uint64_t> (cycle + 1);
        layer.source = "movie";
        layer.file = path;

        const auto shownAt = clock.now() + 960;
        host.sink().show (layer);
        host.sink().opacity (id, { shownAt, 1.0 });
        host.sink().move (id, video::Property::time, { shownAt, 0.0 });
        host.sink().prepare ({});

        const auto lag = lagToFirstSight (host, clock, r, shownAt, 0xFF0000);
        CHECK (lag >= 0);
        CHECK (lag < seenSoonEnough);
        unseen += lag < 0 ? 1 : 0;
        late += lag >= seenSoonEnough ? 1 : 0;

        if (lag < 0)
        {
            /*  NEVER SEEN: everything let go and a moment given, so the next
                cycle starts from nothing and is its own. */
            host.sink().remove (id, -1);
            settle();
            host.sink().prepare ({ fromItsStart });
            REQUIRE (tickUntil (host, clock, readyAt));
            continue;
        }

        //  It plays on, six seconds in.
        host.sink().move (id, video::Property::time, { clock.now(), 6.0 });
        std::int64_t seen = -1;
        REQUIRE (tickUntil (host, clock, [&] { return probeOf (r, 0, seen) == 0x0000FFu; }));

        if (cycle % 2 == 0)
        {
            /*  ENDED AT ONCE - a stop, or its own end - a moment, and the
                standby put back on it: named again from its start. */
            host.sink().remove (id, -1);
            settle();
            host.sink().prepare ({ fromItsStart });
            REQUIRE (tickUntil (host, clock, readyAt));
        }
        else
        {
            /*  ESC'S ROAD: removed at its sample, the slot let go a second
                after - and the standby put back on it BEFORE that, "before a
                rather long time". Its start is read ahead again all the same,
                and the slot is gone before the next GO. */
            const auto removedAt = clock.now();
            host.sink().remove (id, removedAt);
            host.sink().prepare ({ fromItsStart });
            REQUIRE (tickUntil (host, clock, readyAt));
            REQUIRE (tickUntil (host, clock, [&clock, removedAt] { return clock.now() > removedAt + 48000 * 3 / 2; }));
        }
    }

    MESSAGE ("twelve GOs after a stop, the movie's start: ", unseen, " never seen, ", late, " seen late");

    folder.deleteRecursively();
}

TEST_CASE ("video displays: an output whose projector has gone stays dark, whatever the one left is called, and has its own again when it is back (audit 2026-12-27, gpu-2)")
{
    using Seats = video::DisplaySeats;

    //  What the machine lists: each by its socket, the twins told apart.
    const auto with = [] (std::initializer_list<std::pair<const char*, const char*>> plugged)
    {
        std::vector<video::DisplayInfo> out;

        for (const auto& [name, id] : plugged)
        {
            video::DisplayInfo display;
            display.name = name;
            display.id = id;
            out.push_back (display);
        }

        video::tellTwinsApart (out);
        return out;
    };

    const auto onto = [] (const Seats::Seat& seat, const std::vector<video::DisplayInfo>& displays)
    { return seat.display < 0 ? std::string ("dark") : displays[static_cast<std::size_t> (seat.display)].id; };

    const std::vector<Seats::Wish> both { { "O1", "EPSON PJ", "" }, { "O2", "EPSON PJ #2", "" } };
    const auto all = with ({ { "Desk", "s0" }, { "EPSON PJ", "s1" }, { "EPSON PJ", "s2" } });
    const auto onlyB = with ({ { "Desk", "s0" }, { "EPSON PJ", "s2" } });
    const auto onlyA = with ({ { "Desk", "s0" }, { "EPSON PJ", "s1" } });
    const auto none = with ({ { "Desk", "s0" } });

    SUBCASE ("the first goes and comes back, then the second, then both")
    {
        Seats seats;

        const auto look = [&] (const std::vector<video::DisplayInfo>& now)
        { const auto s = seats.seat (both, now); return onto (s[0], now) + " " + onto (s[1], now); };

        CHECK (look (all) == "s1 s2");
        CHECK (look (onlyB) == "dark s2");
        CHECK (look (onlyB) == "dark s2");
        CHECK (seats.seat (both, onlyB)[0].why == "its display is gone; the EPSON PJ that is here is another one");
        CHECK (look (all) == "s1 s2");
        CHECK (look (onlyA) == "s1 dark");
        CHECK (look (none) == "dark dark");
        CHECK (look (onlyB) == "dark s2");
        CHECK (look (all) == "s1 s2");

        //  Nor when nobody has the other: its output is switched off, and it was away when this one went.
        look (onlyB);
        CHECK (seats.seat ({ { "O1", "EPSON PJ", "", false }, both[1] }, onlyA)[1].display == -1);
    }

    SUBCASE ("Go.dot started before the first: the names settle it once both are there")
    {
        Seats seats;
        const auto first = seats.seat (both, onlyB);
        CHECK (first[1].display == -1);
        const auto then = seats.seat (both, all);
        CHECK (onto (then[0], all) == "s1");
        CHECK (onto (then[1], all) == "s2");
    }

    SUBCASE ("a monitor of the desktop's own model, switched off, does not put the output over the desktop")
    {
        Seats seats;
        const std::vector<Seats::Wish> one { { "O1", "DELL #2", "" } };
        const auto two = with ({ { "DELL", "d1" }, { "DELL", "d2" } });
        CHECK (onto (seats.seat (one, two)[0], two) == "d2");
        CHECK (seats.seat (one, with ({ { "DELL", "d1" } }))[0].display == -1);
    }

    SUBCASE ("moved to another socket, or replaced by another of the model, it is found")
    {
        Seats seats;
        seats.seat (both, all);
        const auto moved = with ({ { "Desk", "s0" }, { "EPSON PJ", "s2" }, { "EPSON PJ", "s7" } });
        const auto now = seats.seat (both, moved);
        CHECK (onto (now[0], moved) == "s7");
        CHECK (onto (now[1], moved) == "s2");
    }

    /*  AND SEEN GONE IN BETWEEN, as a hand moving a cable is (proofread
        2026-12-28, A7): the one nobody touched was called a guess meanwhile, and
        both outputs were on the one that had moved. */
    SUBCASE ("the first out, looked at, and in a socket after the other's")
    {
        Seats seats;
        seats.seat (both, all);
        CHECK (onto (seats.seat (both, onlyB)[1], onlyB) == "s2");
        const auto moved = with ({ { "Desk", "s0" }, { "EPSON PJ", "s2" }, { "EPSON PJ", "s7" } });

        for (int look = 0; look < 2; ++look)
        {
            const auto now = seats.seat (both, moved);
            CHECK (onto (now[0], moved) == "s7");
            CHECK (onto (now[1], moved) == "s2");
        }
    }

    SUBCASE ("the second out, looked at, and in a socket before the first's")
    {
        Seats seats;
        seats.seat (both, all);
        seats.seat (both, onlyA);
        const auto moved = with ({ { "Desk", "s0" }, { "EPSON PJ", "r9" }, { "EPSON PJ", "s1" } });
        const auto now = seats.seat (both, moved);
        CHECK (onto (now[0], moved) == "s1");
        CHECK (onto (now[1], moved) == "r9");
    }

    SUBCASE ("a second of the model for an output of its own: not the first's, whatever that one is called now (A8)")
    {
        Seats seats;
        seats.seat ({ both[0] }, onlyB);
        seats.seat ({ both[0] }, all);
        const auto now = seats.seat (both, all);
        CHECK (onto (now[0], all) == "s2");
        CHECK (onto (now[1], all) == "s1");
        CHECK (onto (seats.seat (both, all)[1], all) == "s1");
    }

    /*  SWITCHED OFF AND ON, as the sentence says or for any other reason (second
        reading, 2026-12-28): never onto another output's projector, nor over the
        desktop. */
    SUBCASE ("switched off while lit, its projector unplugged, and on again: dark, not over the other's picture")
    {
        Seats seats;
        const std::vector<Seats::Wish> firstOff { { "O1", "EPSON PJ", "", false }, both[1] };
        seats.seat (both, all);
        seats.seat (firstOff, all);
        seats.seat (firstOff, onlyB);

        const auto now = seats.seat (both, onlyB);
        CHECK (onto (now[0], onlyB) == "dark");
        CHECK (onto (now[1], onlyB) == "s2");

        //  And left dark, off and on once more: the same, and nothing is advised that would do nothing.
        CHECK (now[0].why == "its display is gone; the EPSON PJ that is here is another one");
        seats.seat (firstOff, onlyB);
        CHECK (onto (seats.seat (both, onlyB)[0], onlyB) == "dark");
        CHECK (onto (seats.seat (both, all)[0], all) == "s1");
    }

    SUBCASE ("the other one switched off, its projector given away, and on again: one picture on each, or none")
    {
        Seats seats;
        const std::vector<Seats::Wish> secondOff { both[0], { "O2", "EPSON PJ #2", "", false } };
        const std::vector<Seats::Wish> bothOff { { "O1", "EPSON PJ", "", false }, { "O2", "EPSON PJ #2", "", false } };
        seats.seat (both, all);
        CHECK (onto (seats.seat (secondOff, onlyB)[0], onlyB) == "dark");
        seats.seat (bothOff, onlyB);
        CHECK (onto (seats.seat (secondOff, onlyB)[0], onlyB) == "s2");

        const auto now = seats.seat (both, onlyB);
        CHECK (onto (now[0], onlyB) == "s2");
        CHECK (onto (now[1], onlyB) == "dark");
        CHECK (now[1].why == "the EPSON PJ has another output on it");

        const auto back = seats.seat (both, all);
        CHECK (onto (back[0], all) == "s1");
        CHECK (onto (back[1], all) == "s2");
    }

    SUBCASE ("three of a model, its own gone and the other two free: off and on gives it one of them")
    {
        Seats seats;
        const std::vector<Seats::Wish> one { { "O1", "EPSON PJ #3", "" } }, off { { "O1", "EPSON PJ #3", "", false } };
        const auto three = with ({ { "Desk", "s0" }, { "EPSON PJ", "s1" }, { "EPSON PJ", "s2" }, { "EPSON PJ", "s3" } });
        CHECK (onto (seats.seat (one, three)[0], three) == "s3");
        const auto dark = seats.seat (one, all)[0];
        CHECK (dark.display == -1);
        CHECK (dark.why.find ("switch this output off and on") != std::string::npos);
        seats.seat (off, all);
        CHECK (onto (seats.seat (one, all)[0], all) == "s1");
    }

    SUBCASE ("the desktop's monitor, of the projector's model, switched on once the projector has gone, is not taken")
    {
        Seats seats;
        const std::vector<Seats::Wish> one { { "O1", "DELL", "" } };
        const auto projector = with ({ { "Desk", "s0" }, { "DELL", "d2" } });
        CHECK (onto (seats.seat (one, projector)[0], projector) == "d2");
        auto monitor = with ({ { "DELL", "d1" } });
        monitor[0].isMain = true;
        CHECK (onto (seats.seat (one, monitor)[0], monitor) == "dark");
    }

    SUBCASE ("given a spare in place of its own, it does not go to the desk's monitor when that has its name")
    {
        Seats seats;
        const std::vector<Seats::Wish> one { { "O1", "DELL #3", "" } }, off { { "O1", "DELL #3", "", false } };
        const auto desk = [] (std::vector<video::DisplayInfo> displays, const char* id)
        {
            for (auto& display : displays)
                display.isMain = display.id == id;

            return displays;
        };

        const auto three = desk (with ({ { "DELL", "d1" }, { "DELL", "d5" }, { "DELL", "d7" } }), "d5");
        CHECK (onto (seats.seat (one, three)[0], three) == "d7");
        const auto two = desk (with ({ { "DELL", "d1" }, { "DELL", "d5" } }), "d5");
        CHECK (onto (seats.seat (one, two)[0], two) == "dark");
        seats.seat (off, two);
        CHECK (onto (seats.seat (one, two)[0], two) == "d1");

        const auto more = desk (with ({ { "DELL", "d1" }, { "DELL", "d3" }, { "DELL", "d5" } }), "d5");
        CHECK (onto (seats.seat (one, more)[0], more) == "d1");
    }

    SUBCASE ("switched off and on while it is lit, it has its own, whatever has been plugged in since")
    {
        Seats seats;
        seats.seat ({ both[0] }, onlyB);
        seats.seat ({ both[0] }, all);
        seats.seat ({ { "O1", "EPSON PJ", "", false } }, all);
        CHECK (onto (seats.seat ({ both[0] }, all)[0], all) == "s2");
    }

    SUBCASE ("its own gone, and the one that is left is the one the desktop is on: off and on does not cover it")
    {
        Seats seats;
        const std::vector<Seats::Wish> one { { "O1", "DELL", "" } }, off { { "O1", "DELL", "", false } };
        auto two = with ({ { "DELL", "d1" }, { "DELL", "d2" } });
        two[1].isMain = true;
        CHECK (onto (seats.seat (one, two)[0], two) == "d1");
        auto left = with ({ { "DELL", "d2" } });
        left[0].isMain = true;
        CHECK (seats.seat (one, left)[0].why == "its display is gone; the DELL that is here is another one");
        seats.seat (off, left);
        CHECK (onto (seats.seat (one, left)[0], left) == "dark");
    }

    SUBCASE ("a new output asking for a projector another is on by another name, and no spare: dark, and why")
    {
        Seats seats;
        seats.seat ({ both[1] }, all);
        const auto now = seats.seat (both, onlyB);
        CHECK (onto (now[0], onlyB) == "dark");
        CHECK (onto (now[1], onlyB) == "s2");
        CHECK (now[0].why == "the EPSON PJ has another output on it");
    }

    SUBCASE ("the names changed over: it says so, and choosing the name it has now settles it")
    {
        Seats seats;
        CHECK (seats.seat ({ both[0] }, onlyB)[0].why.empty());
        const auto now = seats.seat ({ both[0] }, all);
        CHECK (onto (now[0], all) == "s2");
        CHECK (now[0].why == "it is on the EPSON PJ #2 now; choose that one for it, or it goes to the EPSON PJ the next time the show is opened");

        const auto chosen = seats.seat ({ { "O1", "EPSON PJ #2", "" } }, all);
        CHECK (onto (chosen[0], all) == "s2");
        CHECK (chosen[0].why.empty());

        //  Not while the other is only away: the name is nobody else's then.
        Seats others;
        others.seat (both, all);
        CHECK (others.seat (both, onlyB)[1].why.empty());
    }

    SUBCASE ("a renderer started again goes on where the one before it was, lit or dark")
    {
        Seats first;
        first.seat ({ both[0] }, onlyB);
        const auto before = first.seat (both, all);
        Seats next;
        next.remember ("O1", "EPSON PJ", before[0].unit);
        next.remember ("O2", "EPSON PJ #2", before[1].unit);
        const auto after = next.seat (both, all);
        CHECK (onto (after[0], all) == onto (before[0], all));
        CHECK (onto (after[1], all) == onto (before[1], all));
        CHECK (onto (after[0], all) == "s2");

        const auto dark = first.seat (both, onlyA);
        CHECK (onto (dark[0], onlyA) == "dark");
        Seats last;
        last.remember ("O1", "EPSON PJ", dark[0].unit);
        CHECK (onto (last.seat ({ both[0] }, onlyA)[0], onlyA) == "dark");
        CHECK (onto (last.seat ({ both[0] }, all)[0], all) == "s2");
    }

    SUBCASE ("the only output: its renderer stops as it is switched off, and the next one does what that one would have (audit 2027-01-02, C36)")
    {
        const std::vector<Seats::Wish> one { both[0] };

        for (const bool heard : { true, false })
        {
            CAPTURE (heard);
            Seats first;
            first.seat (one, all);
            auto dark = first.seat (one, onlyB)[0];
            REQUIRE (onto (dark, onlyB) == "dark");
            REQUIRE ((dark.how & Seats::wasDark) != 0);

            //  Switched off: the renderer heard it before it stopped, or the host says so for it.
            const auto how = heard ? first.seat ({ { "O1", "EPSON PJ", "", false } }, onlyB)[0].how : dark.how | Seats::wasAskedAgain;
            CHECK ((how & Seats::wasAskedAgain) != 0);

            Seats next;
            next.remember ("O1", "EPSON PJ", dark.unit, how);
            CHECK (onto (next.seat (one, onlyB)[0], onlyB) == "s2");
        }

        //  One that died in the middle of it stays dark, and says the same.
        Seats first;
        first.seat (one, all);
        const auto dark = first.seat (one, onlyB)[0];
        Seats next;
        next.remember ("O1", "EPSON PJ", dark.unit, dark.how);
        CHECK (next.seat (one, onlyB)[0].why == dark.why);
    }

    SUBCASE ("opened over the desktop, switched off and on by a renderer of its own each time, it goes to its own (audit 2027-01-02, C36)")
    {
        const std::vector<Seats::Wish> one { { "O1", "DELL", "" } };
        auto desk = with ({ { "DELL", "d2" } });
        desk[0].isMain = true;
        Seats first;
        const auto over = first.seat (one, desk)[0];
        REQUIRE (onto (over, desk) == "d2");

        auto two = with ({ { "DELL", "d1" }, { "DELL", "d2" } });
        two[1].isMain = true;
        Seats next;
        next.remember ("O1", "DELL", over.unit, over.how);
        CHECK (onto (next.seat (one, two)[0], two) == "d1");
    }

    SUBCASE ("the desk's monitor off, the system calls the projector the main display: it stays on it")
    {
        Seats seats;
        const std::vector<Seats::Wish> one { { "O1", "EPSON PJ", "" } };
        seats.seat (one, onlyB);
        seats.seat (one, all);
        auto night = with ({ { "EPSON PJ", "s1" }, { "EPSON PJ", "s2" } });
        night[1].isMain = true;
        CHECK (onto (seats.seat (one, night)[0], night) == "s2");
        CHECK (onto (seats.seat (one, all)[0], all) == "s2");
    }

    SUBCASE ("left dark, switched off and on, it takes the one that is there (A9)")
    {
        Seats seats;
        seats.seat (both, all);
        const auto dark = seats.seat ({ both[0] }, onlyB)[0];
        CHECK (dark.display == -1);
        CHECK (dark.why == "its display is gone; the EPSON PJ that is here is another one - to use it, switch this output off and on");
        seats.seat ({ { "O1", "EPSON PJ", "", false } }, onlyB);
        CHECK (onto (seats.seat ({ both[0] }, onlyB)[0], onlyB) == "s2");
    }

    SUBCASE ("two outputs on one projector go together to its new socket")
    {
        Seats seats;
        const std::vector<Seats::Wish> two { { "O1", "EPSON PJ", "" }, { "O3", "EPSON PJ", "" } };
        seats.seat (two, onlyA);
        const auto moved = with ({ { "Desk", "s0" }, { "EPSON PJ", "s7" } });
        const auto now = seats.seat (two, moved);
        CHECK (onto (now[0], moved) == "s7");
        CHECK (onto (now[1], moved) == "s7");
    }

    SUBCASE ("found over the desktop, its own monitor off, it goes to its own when that is on")
    {
        Seats seats;
        const std::vector<Seats::Wish> one { { "O1", "DELL", "" } };
        auto desk = with ({ { "DELL", "d2" } });
        desk[0].isMain = true;
        CHECK (onto (seats.seat (one, desk)[0], desk) == "d2");
        auto two = with ({ { "DELL", "d1" }, { "DELL", "d2" } });
        two[1].isMain = true;
        CHECK (onto (seats.seat (one, two)[0], two) == "d1");
        CHECK (onto (seats.seat (one, two)[0], two) == "d1");
    }

    SUBCASE ("every socket called anew at once: by the names")
    {
        Seats seats;
        seats.seat (both, all);
        const auto docked = with ({ { "Desk", "t0" }, { "EPSON PJ", "t1" }, { "EPSON PJ", "t2" } });
        const auto now = seats.seat (both, docked);
        CHECK (onto (now[0], docked) == "t1");
        CHECK (onto (now[1], docked) == "t2");
    }

    SUBCASE ("a second of the model plugged in takes nothing from the first (B36)")
    {
        Seats seats;
        const std::vector<Seats::Wish> one { { "O1", "EPSON PJ", "" } };
        CHECK (onto (seats.seat (one, onlyB)[0], onlyB) == "s2");
        CHECK (onto (seats.seat (one, all)[0], all) == "s2");
    }

    SUBCASE ("given another display, or none and then the same again, it goes by the name")
    {
        Seats seats;
        seats.seat (both, all);
        CHECK (seats.seat (both, onlyB)[0].display == -1);
        CHECK (onto (seats.seat ({ { "O1", "Desk", "" } }, onlyB)[0], onlyB) == "s0");
        CHECK (onto (seats.seat ({ { "O1", "EPSON PJ", "" } }, onlyB)[0], onlyB) == "s2");
    }

    SUBCASE ("on a Mac, where two of a model have one identifier and a name of the system's own each")
    {
        Seats seats;
        const std::vector<Seats::Wish> mac { { "O1", "EPSON PJ (1)", "" }, { "O2", "EPSON PJ (2)", "" } };
        video::DisplayInfo a, b;
        a.id = b.id = "CG:4:9:0";
        a.unit = "UUID-A";
        b.unit = "UUID-B";
        a.name = "EPSON PJ (1)";
        b.name = "EPSON PJ (2)";
        const auto two = seats.seat (mac, { a, b });
        CHECK (two[0].display == 0);
        CHECK (two[1].display == 1);
        b.name = "EPSON PJ";
        const auto left = seats.seat (mac, { b });
        CHECK (left[0].display == -1);
        CHECK (left[1].display == 0);
    }

    SUBCASE ("on a Mac, a second of the model takes the name from both, and the one that is lit says it will be dark (audit 2027-01-02, C70)")
    {
        Seats seats;
        const std::vector<Seats::Wish> one { { "O1", "EPSON PJ", "" } };
        video::DisplayInfo a, b;
        a.id = b.id = "CG:4:9:0";
        a.unit = "UUID-A";
        b.unit = "UUID-B";
        a.name = "EPSON PJ";
        CHECK (seats.seat (one, { a })[0].why.empty());
        a.name = "EPSON PJ (1)";
        b.name = "EPSON PJ (2)";
        const auto now = seats.seat (one, { a, b })[0];
        CHECK (now.display == 0);
        CHECK (now.why == "it is on the EPSON PJ (1) now; choose that one for it, or it is dark the next time the show is opened");

        //  As it says: nothing has that name then.
        Seats again;
        CHECK (again.seat (one, { a, b })[0].display == -1);
    }
}

TEST_CASE ("video displays: two with one identifier are found by their names, however often they are looked for (audit 2026-12-27, gpu-3)")
{
    video::DisplayInfo desk, first, second;
    desk.name = "Desk";
    desk.id = "CG:1:1:5";
    first.name = "EPSON PJ (1)";
    second.name = "EPSON PJ (2)";
    first.id = second.id = "CG:4:9:0";
    const std::vector<video::DisplayInfo> displays { desk, first, second };
    std::string why;

    for (const auto* known : { "", "CG:4:9:0" })
    {
        CHECK (video::findDisplay (displays, "EPSON PJ (1)", known, why) == 1);
        CHECK (video::findDisplay (displays, "EPSON PJ (2)", known, why) == 2);
    }

    //  Neither by that name: none, and said.
    CHECK (video::findDisplay (displays, "EPSON PJ", "CG:4:9:0", why) == -1);
    CHECK_FALSE (why.empty());

    //  One alone with it is found whatever it is called now.
    CHECK (video::findDisplay ({ desk, second }, "EPSON PJ", "CG:4:9:0", why) == 1);
}

TEST_CASE ("video displays: two that call themselves the same are told apart, alike at every start (audit 2026-12-26, B36)")
{
    video::DisplayInfo left, right, desk;
    left.name = right.name = "NEC P525";
    left.id = "socket-b";
    right.id = "socket-a";
    desk.name = "Desk";
    desk.id = "socket-c";

    std::vector<video::DisplayInfo> displays { left, desk, right };
    video::tellTwinsApart (displays);
    CHECK (displays[0].name == "NEC P525 #2");
    CHECK (displays[1].name == "Desk");
    CHECK (displays[2].name == "NEC P525");

    //  The one an output was on is found by what this machine calls it, whatever its name is now.
    std::string why;
    CHECK (video::findDisplay (displays, "NEC P525", "socket-b", why) == 0);
    CHECK (video::findDisplay (displays, "NEC P525", {}, why) == 2);
}

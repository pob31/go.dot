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
    The QLab walk (namespace draft §46.2, ZS-ZX): one rule a case, each on a
    workspace written out as facts - a group's mode, a chain somebody set, a
    sound's matrix and ranges, a fade absolute or relative, a message and its
    device, a stop, a kind with no equivalent - and what the plan says of it,
    including what the report is told.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/cue/FadeShape.h>
#include <wfg/engine/import/OutputNames.h>
#include <wfg/engine/import/QlabWalk.h>
#include <wfg/engine/osc/OscValue.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

using namespace wfg::import;
using namespace wfg::import::qlab;

namespace
{
    int ids = 0;

    Cue cue (const std::string& type, const std::string& name = {})
    {
        Cue c;
        c.type = type;
        c.id = "Q-" + std::to_string (++ids);
        c.name = name;
        return c;
    }

    Cue group (const std::string& name, int mode, std::vector<Cue> children)
    {
        auto g = cue ("Group", name);
        g.groupMode = mode;
        g.children = std::move (children);
        return g;
    }

    Cue network (const std::string& message, const std::string& patch = "S21")
    {
        auto c = cue ("OSC");
        c.message = message;
        c.networkPatch = patch;
        return c;
    }

    double gain (double db) { return std::pow (10.0, db / 20.0); }

    Workspace workspaceOf (std::vector<Cue> top, int major = 5)
    {
        Workspace w;
        w.major = major;
        w.minVolume = -80.0;

        auto list = group ("Main", 0, std::move (top));
        w.lists.push_back (std::move (list));

        AudioPatch audio;
        audio.id = "A";
        audio.name = "Desk";
        audio.outputs = 4;
        audio.outputNames = { { 1, "FOH L" }, { 2, "FOH R" }, { 3, "Mon 1" } };
        w.audioPatches.push_back (audio);

        w.networkPatches.push_back ({ "S21", "S21", "osc", "192.168.1.221", 8024, false, 0, {} });
        w.networkPatches.push_back ({ "WFS", "WFS", "osc", "192.168.1.32", 8051, false, 0, {} });
        w.networkPatches.push_back ({ "SELF", "localhost", "osc", "localhost", 53000, false, 0, {} });
        w.networkPatches.push_back ({ "TEXT", "Text", "com.figure53.plaintext", "10.0.0.1", 9000, false, 0, {} });
        return w;
    }

    std::string attribute (const Item& item, const std::string& name)
    {
        for (const auto& [row, value] : item.attributes)
            if (row == name)
                return value;

        return {};
    }

    bool said (const Plan& plan, const std::string& words)
    {
        return std::any_of (plan.notes.begin(), plan.notes.end(),
                            [&words] (const Note& note) { return note.text.find (words) != std::string::npos; });
    }

    const std::vector<Item>& top (const Plan& plan)
    {
        REQUIRE (plan.lists.size() == 1);
        return plan.lists[0].items;
    }
}

TEST_CASE ("qlab walk: a group's mode is the decision (ZS)")
{
    auto enter = group ("1 - Doors", 1, { cue ("Memo", "a"), cue ("Memo", "b") });
    auto playlist = group ("Doors open", 6, { cue ("Memo", "c"), cue ("Memo", "d") });
    playlist.playlistLoop = true;
    playlist.playlistShuffle = true;
    playlist.playlistCrossfade = true;
    auto timeline = group ("Machinery", 3, { cue ("Memo", "e") });
    auto random = group ("Any", 4, { cue ("Memo", "f"), cue ("Memo", "g") });
    auto firstOfOne = group ("Reverb", 2, { cue ("Memo", "h") });
    auto firstOfTwo = group ("THE END", 2, { cue ("Memo", "/!\\ REALLY ? /!\\"), group ("Mute all", 6, {}) });

    const auto plan = walk (workspaceOf ({ enter, playlist, timeline, random, firstOfOne, firstOfTwo }));
    const auto& items = top (plan);
    REQUIRE (items.size() == 6);

    CHECK (attribute (items[0], "mode") == "sequence");
    CHECK (attribute (items[0], "advance") == "manual");

    CHECK (attribute (items[1], "advance") == "auto");
    CHECK (attribute (items[1], "loops") == "0");
    CHECK (attribute (items[1], "selection") == "shuffle");
    //  Its crossfade is the sequence's join (§69, AOI): no length in the workspace, so two seconds, said.
    CHECK (attribute (items[1], "join") == "crossfade");
    CHECK (attribute (items[1], "joinLength") == "2");
    CHECK (said (plan, "the workspace gave no length, so two seconds"));

    CHECK (attribute (items[2], "mode") == "timeline");

    CHECK (attribute (items[3], "selection") == "shuffle");
    CHECK (attribute (items[3], "play") == "1");

    CHECK (attribute (items[4], "advance") == "auto");

    //  The warning before the mutes stays a warning: a GO between them.
    CHECK (attribute (items[5], "advance") == "manual");
    CHECK (said (plan, "start first with several members"));

    CHECK (plan.cues == 6 + 2 + 2 + 1 + 2 + 1 + 2);
}

TEST_CASE ("qlab walk: a chain somebody set becomes a group of its own (ZS)")
{
    SUBCASE ("auto-follows: an automatic sequence, one GO for the chain")
    {
        auto a = cue ("Memo", "one"), b = cue ("Memo", "two"), c = cue ("Memo", "three"), d = cue ("Memo", "alone");
        a.continueMode = 2;
        b.continueMode = 2;
        const auto plan = walk (workspaceOf ({ group ("Preset", 1, { a, b, c, d }) }), {});

        const auto& scene = top (plan)[0];
        REQUIRE (scene.children.size() == 2);
        CHECK (scene.children[0].key == "chain:" + a.id);
        CHECK (scene.children[0].name == "Chain from one");
        CHECK (attribute (scene.children[0], "advance") == "auto");
        CHECK (scene.children[0].children.size() == 3);
        CHECK (scene.children[1].name == "alone");
        CHECK (said (plan, "a chain of auto-follows"));
    }

    SUBCASE ("auto-continues: a timeline whose offsets are the waits")
    {
        auto a = cue ("Memo", "one"), b = cue ("Memo", "two"), c = cue ("Memo", "three");
        a.continueMode = 1;
        a.postWait = 2.0;
        b.continueMode = 1;
        b.preWait = 0.5;
        b.postWait = 1.0;
        const auto plan = walk (workspaceOf ({ a, b, c }));

        const auto& chained = top (plan)[0];
        CHECK (attribute (chained, "mode") == "timeline");
        REQUIRE (chained.children.size() == 3);
        CHECK (attribute (chained.children[0], "preWait").empty());
        CHECK (attribute (chained.children[1], "preWait") == "2.5");
        CHECK (attribute (chained.children[2], "preWait") == "3.5");
    }

    SUBCASE ("in a playlist, QLab's own: no chain")
    {
        auto a = cue ("Memo", "one");
        a.continueMode = 1;
        const auto plan = walk (workspaceOf ({ group ("Doors", 6, { a, cue ("Memo", "two") }) }));
        CHECK (top (plan)[0].children.size() == 2);
    }
}

TEST_CASE ("qlab walk: a sound - its level, speed, ranges and routes (ZT, ZU)")
{
    auto sound = cue ("Audio");
    sound.file.relativePath = "audio/ambiances_19.WAV";
    sound.audioPatch = "A";
    sound.rate = 0.55;
    sound.pitchFollowsRate = false;
    sound.startTime = 22.0;
    sound.endTime = 595.25;
    sound.fileDuration = 600.0;
    sound.infiniteLoop = true;
    sound.levels = { { 0, 0, gain (-6.0) }, { 0, 1, 1.0 }, { 0, 2, gain (-6.0) }, { 0, 3, 1.0 },
                     { 1, 0, 1.0 }, { 1, 1, 1.0 }, { 2, 0, 1.0 }, { 2, 2, 1.0 },
                     { 3, 3, 1.0 } };    // a row QLab keeps for an input the file does not have

    WalkOptions options;
    options.channels[sound.id] = 2;
    const auto plan = walk (workspaceOf ({ sound }), options);
    const auto& item = top (plan)[0];

    CHECK (item.kind == "media");
    CHECK (item.name == "ambiances_19.WAV");
    CHECK (attribute (item, "level") == "-6");
    CHECK (attribute (item, "rate") == "0.55");
    CHECK (attribute (item, "rateMode") == "timestretch");

    REQUIRE (item.ranges.size() == 1);
    CHECK (item.ranges[0].in == doctest::Approx (22.0));
    CHECK (item.ranges[0].out == doctest::Approx (595.25));
    CHECK (item.ranges[0].loops == 0);

    /*  OUTPUTS 1 AND 2 ARE A STEREO MIX (namespace draft §113, BCF): input 1
        to output 1, input 2 to output 2 at -6 - a diagonal, which is one level
        and one balance exactly - and nothing from row 3, which is not one of
        this file's inputs. */
    CHECK (item.routes.empty());
    REQUIRE (item.sends.size() == 1);
    CHECK (item.sends[0].bus == "out:A:1-2");
    CHECK (std::abs (item.sends[0].levelDb) < 1.0e-3);
    CHECK (item.sends[0].balance == doctest::Approx (-(1.0 - gain (-6.0))).epsilon (1e-4));
    CHECK (item.sends[0].width == doctest::Approx (1.0));
    CHECK_FALSE (item.sends[0].swap);

    REQUIRE (plan.buses.size() == 1);
    CHECK (plan.buses[0].name == "FOH L / FOH R");
    CHECK (plan.buses[0].channel == 0);
    CHECK (plan.buses[0].width == 2);

    SUBCASE ("pairing off: a mono direct bus an output, and routes as before")
    {
        options.pairOutputs = false;
        const auto apart = walk (workspaceOf ({ sound }), options);
        const auto& single = top (apart)[0];

        CHECK (single.sends.empty());
        REQUIRE (single.routes.size() == 2);
        CHECK (single.routes[0].bus == "out:A:1");
        CHECK (single.routes[0].gains == std::vector<double> { 1.0, 0.0 });
        CHECK (single.routes[1].bus == "out:A:2");
        CHECK (single.routes[1].gains[1] == doctest::Approx (gain (-6.0)).epsilon (1e-5));

        REQUIRE (apart.buses.size() == 2);
        CHECK (apart.buses[0].name == "FOH L");
        CHECK (apart.buses[0].channel == 0);
        CHECK (apart.buses[0].width == 1);
        CHECK (apart.buses[1].name == "FOH R");
        CHECK (apart.buses[1].channel == 1);
    }

    SUBCASE ("a mono file hard left is a pan, equal cross terms a width, and a matrix of no such shape stays a route")
    {
        auto left = cue ("Audio", "Left");
        left.audioPatch = "A";
        left.levels = { { 1, 0, 1.0 }, { 1, 1, 1.0 } };

        auto wide = cue ("Audio", "Wide");
        wide.audioPatch = "A";
        wide.levels = { { 1, 0, 1.0 }, { 2, 0, 1.0 }, { 1, 1, gain (-6.0) }, { 1, 2, gain (-6.0) },
                        { 2, 1, gain (-6.0) }, { 2, 2, gain (-6.0) } };

        auto odd = cue ("Audio", "Odd");
        odd.audioPatch = "A";
        odd.levels = { { 1, 0, 1.0 }, { 2, 0, 1.0 }, { 1, 1, 1.0 }, { 1, 2, 1.0 }, { 2, 2, 1.0 } };

        WalkOptions three;
        three.channels[left.id] = 1;
        three.channels[wide.id] = 2;
        three.channels[odd.id] = 2;

        const auto shapes = walk (workspaceOf ({ left, wide, odd }), three);
        const auto& items = top (shapes);
        REQUIRE (items.size() == 3);

        REQUIRE (items[0].sends.size() == 1);
        CHECK (items[0].sends[0].pan == doctest::Approx (-1.0));
        CHECK (std::abs (items[0].sends[0].levelDb) < 1.0e-3);

        REQUIRE (items[1].sends.size() == 1);
        CHECK (items[1].sends[0].width == doctest::Approx (0.0));
        CHECK (items[1].sends[0].balance == doctest::Approx (0.0));
        CHECK (std::abs (items[1].sends[0].levelDb) < 0.05);

        CHECK (items[2].sends.empty());
        REQUIRE (items[2].routes.size() == 1);
        CHECK (items[2].routes[0].bus == "out:A:1-2");
        CHECK (items[2].routes[0].gains == std::vector<double> { 1.0, 1.0, 0.0, 1.0 });
    }
}

TEST_CASE ("qlab walk: a wide file with a channel QLab silenced is not the matrix - the LFE at -inf stays silent (audit 2026-12-02, A5)")
{
    /*  The diagonal test looked only at the outputs some channel reached, so a
        row heard nowhere never looked for its own output and the file passed:
        the matrix plays every channel at unity, the LFE among them. */
    auto workspace = workspaceOf ({});
    workspace.audioPatches[0].outputs = 8;

    //  A 5.1 one channel an output from output 1, its LFE (row 4) at -inf.
    auto lfeOff = cue ("Audio", "No LFE");
    lfeOff.audioPatch = "A";
    lfeOff.levels = { { 1, 1, 1.0 }, { 2, 2, 1.0 }, { 3, 3, 1.0 }, { 5, 5, 1.0 }, { 6, 6, 1.0 } };

    //  The same with only its last channel silenced.
    auto lastOff = cue ("Audio", "No last");
    lastOff.audioPatch = "A";
    lastOff.levels = { { 1, 1, 1.0 }, { 2, 2, 1.0 }, { 3, 3, 1.0 }, { 4, 4, 1.0 }, { 5, 5, 1.0 } };

    //  And whole, which is still the matrix.
    auto whole = cue ("Audio", "Whole");
    whole.audioPatch = "A";

    for (int channel = 1; channel <= 6; ++channel)
        whole.levels.push_back ({ channel, channel, 1.0 });

    WalkOptions options;

    for (const auto* one : { &lfeOff, &lastOff, &whole })
        options.channels[one->id] = 6;

    workspace.lists[0].children = { lfeOff, lastOff, whole };
    const auto plan = walk (workspace, options);
    const auto& items = top (plan);
    REQUIRE (items.size() == 3);

    CHECK (items[0].matrixFrom == 0);
    CHECK_FALSE (items[0].routes.empty());
    CHECK (items[1].matrixFrom == 0);
    CHECK_FALSE (items[1].routes.empty());
    CHECK (items[2].matrixFrom == 1);
}

TEST_CASE ("qlab walk: a file wider than two by its crosspoints - folded is a mixdown, one channel an output the matrix, anything else a route (namespace draft 156)")
{
    /*  The author's pick, 2026-11-29: "By its crosspoints". Six channels, the
        workspace's patch eight outputs wide. */
    auto workspace = workspaceOf ({});
    workspace.audioPatches[0].outputs = 8;

    //  Folded onto outputs 1-2 by a 5.1 law of QLab's own, the LFE left out.
    auto folded = cue ("Audio", "Folded");
    folded.audioPatch = "A";
    folded.levels = { { 1, 1, 1.0 }, { 2, 2, 1.0 }, { 3, 1, gain (-3.0) }, { 3, 2, gain (-3.0) },
                      { 5, 1, gain (-3.0) }, { 6, 2, gain (-3.0) } };

    //  Folded onto output 3 alone: a mono direct out.
    auto mono = cue ("Audio", "Mono");
    mono.audioPatch = "A";
    mono.levels = { { 1, 3, gain (-6.0) }, { 2, 3, gain (-6.0) }, { 3, 3, 1.0 } };

    //  One channel an output from output 3, all at -6 dB, the cue's master at -2.
    auto bed = cue ("Audio", "Bed");
    bed.audioPatch = "A";
    bed.levels = { { 0, 0, gain (-2.0) } };

    for (int channel = 1; channel <= 6; ++channel)
        bed.levels.push_back ({ channel, channel + 2, gain (-6.0) });

    //  Neither: channels 1-2 on outputs 1-2, channels 3-6 on outputs 5-8.
    auto split = cue ("Audio", "Split");
    split.audioPatch = "A";
    split.levels = { { 1, 1, 1.0 }, { 2, 2, 1.0 }, { 3, 5, 1.0 }, { 4, 6, 1.0 }, { 5, 7, 1.0 }, { 6, 8, 1.0 } };

    WalkOptions options;

    for (const auto* one : { &folded, &mono, &bed, &split })
        options.channels[one->id] = 6;

    workspace.lists[0].children = { folded, mono, bed, split };
    const auto plan = walk (workspace, options);
    const auto& items = top (plan);
    REQUIRE (items.size() == 4);

    SUBCASE ("folded onto a pair: a mixdown by QLab's own levels, sent at unity into the pair")
    {
        const auto& item = items[0];
        CHECK (item.mixdownWidth == 2);
        REQUIRE (item.mixdown.size() == 12u);
        CHECK (item.mixdown[0] == doctest::Approx (1.0));
        CHECK (item.mixdown[3] == doctest::Approx (1.0));
        CHECK (item.mixdown[4] == doctest::Approx (gain (-3.0)).epsilon (1e-5));
        CHECK (item.mixdown[6] == doctest::Approx (0.0));               // the LFE
        CHECK (item.mixdown[11] == doctest::Approx (gain (-3.0)).epsilon (1e-5));
        CHECK (item.routes.empty());
        REQUIRE (item.sends.size() == 1);
        CHECK (item.sends[0].bus == "out:A:1-2");
        CHECK (std::abs (item.sends[0].levelDb) < 1.0e-6);
        CHECK (item.matrixFrom == 0);
    }

    SUBCASE ("folded onto one output of a pair: still that pair, its other side silent")
    {
        const auto& item = items[1];
        CHECK (item.mixdownWidth == 2);
        REQUIRE (item.mixdown.size() == 12u);
        CHECK (item.mixdown[0] == doctest::Approx (gain (-6.0)).epsilon (1e-5));
        CHECK (item.mixdown[1] == doctest::Approx (0.0));
        REQUIRE (item.sends.size() == 1);
        CHECK (item.sends[0].bus == "out:A:3-4");
    }

    SUBCASE ("one channel an output: the matrix from QLab's output 3, the cue's level carrying the crosspoints'")
    {
        const auto& item = items[2];
        CHECK (item.matrixFrom == 3);
        CHECK (item.mixdown.empty());
        CHECK (item.routes.empty());
        CHECK (item.sends.empty());
        CHECK (attribute (item, "level") == "-8");
    }

    SUBCASE ("anything else keeps its routes, and says so")
    {
        const auto& item = items[3];
        CHECK (item.matrixFrom == 0);
        CHECK (item.mixdown.empty());
        CHECK_FALSE (item.routes.empty());
        CHECK (said (plan, "neither folded onto one output or a pair nor one channel an output"));
        CHECK (plan.routedWidest == 6);
    }

    //  THE MATRIX: QLab's outputs 3-8, each on its interface channel unless a bus has it.
    REQUIRE (plan.matrix.made());
    CHECK (plan.matrix.first == 3);
    REQUIRE (plan.matrix.channels.size() == 6u);

    //  Outputs 3-4 are the mono cue's pair and 5-8 the split cue's: every one shared, left unpatched.
    CHECK (plan.matrix.channels[0] == -1);
    CHECK (said (plan, "the matrix is QLab's outputs 3-8"));
    CHECK (said (plan, "the matrix's are left unpatched there"));

    SUBCASE ("with nothing else on its outputs, the matrix is on QLab's own interface channels")
    {
        auto alone = workspaceOf ({});
        alone.audioPatches[0].outputs = 8;
        alone.lists[0].children = { bed };

        WalkOptions just;
        just.channels[bed.id] = 6;

        const auto only = walk (alone, just);
        REQUIRE (only.matrix.made());
        CHECK (only.matrix.first == 3);
        CHECK (only.matrix.channels == std::vector<int> { 2, 3, 4, 5, 6, 7 });
        CHECK (only.buses.empty());
        CHECK (only.routedWidest == 2);
        CHECK_FALSE (said (only, "left unpatched"));
    }
}

TEST_CASE ("qlab walk: a sound's slices, an untouched matrix, a file not found")
{
    auto sliced = cue ("Audio", "Siren");
    sliced.startTime = 0.7;
    sliced.endTime = 22.7;
    sliced.slices = { { 20.2, 3, false }, { 2.7, 1, false } };
    sliced.lastSlice = { 0.0, 1, true };
    sliced.levels = { { 0, 0, 1.0 } };

    auto missing = cue ("Audio", "Gone");
    missing.levels = { { 1, 1, 1.0 } };

    WalkOptions options;
    options.channels[sliced.id] = 1;
    const auto plan = walk (workspaceOf ({ sliced, missing }), options);

    const auto& siren = top (plan)[0];
    REQUIRE (siren.ranges.size() == 3);
    CHECK (siren.ranges[0].in == doctest::Approx (0.7));
    CHECK (siren.ranges[0].out == doctest::Approx (2.7));
    CHECK (siren.ranges[1].out == doctest::Approx (20.2));
    CHECK (siren.ranges[1].loops == 3);
    CHECK (siren.ranges[2].out == doctest::Approx (22.7));
    CHECK (siren.ranges[2].loops == 0);

    /*  ON THE FIRST OUTPUT'S PAIR of its own patch, both sides (audit
        2026-12-26, B67). */
    REQUIRE (siren.sends.size() == 1);
    REQUIRE (plan.buses.size() == 1);
    CHECK (siren.sends[0].bus == plan.buses[0].key);
    CHECK (plan.buses[0].outputs == std::vector<int> { 1, 2 });
    CHECK (siren.sends[0].pan == doctest::Approx (0.0));
    CHECK (said (plan, "outputs 1 2 of its own patch"));

    CHECK (top (plan)[1].routes.empty());
    CHECK (top (plan)[1].sends.empty());
    CHECK (said (plan, "its file was not found"));
}

TEST_CASE ("qlab walk: an unnamed fade aimed at itself, or two at each other, is named and walked (found by tests/fuzz)")
{
    //  Each took its name from its target's, for ever: a stack overflow.
    auto self = cue ("Fade");
    self.target = self.id;

    auto one = cue ("Stop");
    auto two = cue ("Fade");
    one.target = two.id;
    two.target = one.id;

    const auto plan = walk (workspaceOf ({ self, one, two }));
    const auto& items = top (plan);
    REQUIRE (items.size() == 3);

    for (const auto& item : items)
    {
        CHECK_FALSE (item.name.empty());
        CHECK (item.name.size() < 200);
    }
}

TEST_CASE ("qlab walk: a level for an output numbered past any QLab's is left out and said, the rest of the cue routed (found by tests/fuzz)")
{
    /*  Seed 907 of `fuzz_qlab`, 2026-12-25, and thirty-seven more of the
        first sixty seeds tried that were not CI's one (audit 2026-12-24,
        A71). A crosspoint at column 2147483647: pairing it with "the output
        after it" was a signed overflow, and its bus sat on that channel of
        the interface. */
    auto sound = cue ("Audio");
    sound.file.relativePath = "audio/storm.wav";
    sound.audioPatch = "A";
    sound.fileDuration = 10.0;
    sound.levels = { { 0, 0, 1.0 }, { 1, 0, 1.0 }, { 2, 0, 1.0 },
                     { 1, 1, 1.0 }, { 2, 2, 1.0 },
                     { 1, 2147483647, 1.0 }, { 2, 2147483646, 1.0 } };

    WalkOptions options;
    options.channels[sound.id] = 2;
    const auto plan = walk (workspaceOf ({ sound }), options);

    CHECK (said (plan, "numbered past"));
    REQUIRE (top (plan).size() == 1);
    CHECK (top (plan)[0].kind == "media");

    //  What is left is the pair 1-2, as without them.
    CHECK (top (plan)[0].routes.size() + top (plan)[0].sends.size() >= 1u);
    REQUIRE_FALSE (plan.buses.empty());

    //  No bus anywhere near that channel: only what the real outputs made.
    for (const auto& bus : plan.buses)
        for (const auto output : bus.outputs)
            CHECK (output <= 4);
}

TEST_CASE ("qlab walk: fades - absolute, relative on a group as its trim, relative on a cue a memo (ZV)")
{
    auto sound = cue ("Audio", "Ambience");
    sound.levels = { { 0, 0, 0.0 } };

    auto in = cue ("Fade");
    in.target = sound.id;
    in.duration = 1.0;
    in.fadeLevels = { { 0, 0, 1.0e-4, gain (-30.0) } };

    auto linear = in;
    linear.id = "Q-linear";
    linear.shape.type = 3;

    auto machinery = group ("Machinery", 3, { sound, in, linear });

    const auto relative = [&machinery] (const std::string& id, double db, bool stop)
    {
        auto f = cue ("Fade");
        f.id = id;
        f.target = machinery.id;
        f.absolute = false;
        f.duration = 3.0;
        f.stopTargetWhenDone = stop;
        f.fadeLevels = { { 0, 0, 1.0, db <= -150.0 ? 0.0 : gain (db) } };
        f.shape.type = 2;
        f.shape.parameter = 0.45;
        return f;
    };

    auto onCue = cue ("Fade");
    onCue.target = sound.id;
    onCue.absolute = false;
    onCue.fadeLevels = { { 0, 0, 1.0, gain (-2.0) } };

    const auto plan = walk (workspaceOf ({ machinery, relative ("R1", -9.0, false), relative ("R2", 3.0, false),
                                           relative ("R3", -200.0, true), onCue }));
    const auto& items = top (plan);

    const auto& fadeIn = items[0].children[1];
    CHECK (fadeIn.kind == "fade");
    CHECK (fadeIn.target == "cue:" + sound.id);
    CHECK (fadeIn.name == "fade Ambience");
    CHECK (attribute (fadeIn, "level") == "-30");
    CHECK (attribute (fadeIn, "curve") == "sCurve");
    CHECK (attribute (items[0].children[2], "curve").empty());

    CHECK (attribute (items[1], "level") == "-9");
    CHECK (attribute (items[2], "level") == "-6");
    CHECK (attribute (items[3], "level") == "-120");
    CHECK (attribute (items[3], "stopWhenDone") == "true");
    CHECK (said (plan, "summed in show order"));

    //  QLab's parametric curve comes over as it is, at its intensity (namespace draft 158.5).
    CHECK (attribute (items[1], "curve") == "parametric");
    CHECK (attribute (items[1], "curveIntensity") == "0.45");
    CHECK (attribute (items[1], "law") == "slider");

    CHECK (items[4].kind == "memo");
    CHECK (items[4].name.rfind ("[QLab] ", 0) == 0);
    CHECK (said (plan, "a relative fade on one cue"));
    CHECK (plan.placeholders == 1);

    /*  AN ABSOLUTE FADE OF THE GROUP SETS THE TRIM a later relative one adds
        to (audit 2026-12-02): -10, then -3 more, is -13 - not -3 from 0 dB. */
    auto absolute = cue ("Fade");
    absolute.id = "A1";
    absolute.target = machinery.id;
    absolute.absolute = true;
    absolute.fadeLevels = { { 0, 0, 1.0, gain (-10.0) } };

    const auto after = walk (workspaceOf ({ machinery, absolute, relative ("R4", -3.0, false) }));
    const auto& afterItems = top (after);
    CHECK (attribute (afterItems[1], "level") == "-10");
    CHECK (attribute (afterItems[2], "level") == "-13");
}

TEST_CASE ("qlab walk: messages - atoms, devices, a #v# fade as a curve (ZW)")
{
    auto fader = network ("/channel/114/fader #v#");
    fader.networkFadeType = 1;
    fader.fadeFrom = -18.0;
    fader.fadeTo = 0.0;
    fader.duration = 5.0;
    fader.shape.type = 3;

    auto eased = fader;
    eased.id = "Q-eased";
    eased.shape.type = 1;

    const auto plan = walk (workspaceOf ({
        network ("/channel/118/mute \\F"),
        network ("/wfs/input/21/positionXYZ -3.0 1.0 3."),
        network ("/channel/114/fader 0."),
        network ("/wfs/input/21/lfo/xyz 0 0 90 1 8 1 5.0 1.0 3.0", "WFS"),
        fader,
        eased,
        network ("/cue/1/start", "SELF"),
        network ("hello", "TEXT"),
        network ("/no/patch", "NOPE") }));

    const auto& items = top (plan);

    /*  BOTH PATCHES SEND UNDER /wfs, so since §100 (AYK) each device is named
        under a prefix of its own, taken off before a message leaves. */
    CHECK (attribute (items[0], "address") == "/S21/channel/118/mute");
    CHECK (attribute (items[0], "value") == "F");
    CHECK (attribute (items[1], "address") == "/S21/wfs/input/21/positionXYZ");
    CHECK (attribute (items[3], "address") == "/WFS/wfs/input/21/lfo/xyz");
    CHECK (attribute (items[1], "value") == "f:-3 f:1 f:3");
    CHECK (attribute (items[2], "value") == "f:0");
    CHECK (attribute (items[3], "value") == "i:0 i:0 i:90 i:1 i:8 i:1 f:5 f:1 f:3");

    CHECK (attribute (items[4], "value") == "f:-18");
    CHECK (attribute (items[4], "duration") == "5");
    REQUIRE (items[4].curves.size() == 1);
    CHECK (items[4].curves[0].arg == 0);
    REQUIRE (items[4].curves[0].points.size() == 2);
    CHECK (items[4].curves[0].points[1].first == doctest::Approx (5.0));
    CHECK (items[4].curves[0].points[1].second == doctest::Approx (0.0));

    //  The S-curve as measured, a raised cosine, sampled at seventeen points (158.5).
    REQUIRE (items[5].curves[0].points.size() == 17);
    CHECK (items[5].curves[0].points[4].second == doctest::Approx (-18.0 + 18.0 * (0.5 - 0.5 * std::cos (0.25 * 3.141592653589793))).epsilon (1e-4));
    CHECK (said (plan, "QLab's fade shape, sampled at seventeen points"));

    CHECK (items[6].kind == "memo");
    CHECK (said (plan, "it is sent to QLab itself"));
    CHECK (items[7].kind == "memo");
    CHECK (items[8].kind == "memo");
    CHECK (plan.placeholders == 3);

    //  Two devices, each under its own name.
    REQUIRE (plan.devices.size() == 2);
    CHECK (plan.devices[0].name == "S21");
    CHECK (plan.devices[0].host == "192.168.1.221");
    CHECK (plan.devices[0].port == 8024);
    CHECK (plan.devices[0].prefix == "/S21");
    CHECK (plan.devices[0].removePrefix);
    CHECK (plan.devices[1].name == "WFS");
    CHECK (plan.devices[1].prefix == "/WFS");
    CHECK_FALSE (said (plan, "two network patches send under /wfs"));
}

TEST_CASE ("qlab walk: devices that share no address keep their roots as prefixes (ZW)")
{
    const auto plan = walk (workspaceOf ({ network ("/channel/118/mute \\F"),
                                           network ("/wfs/input/21/attenuation 0.", "WFS") }));
    const auto& items = top (plan);

    CHECK (attribute (items[0], "address") == "/channel/118/mute");
    REQUIRE (plan.devices.size() == 2);
    CHECK (plan.devices[0].prefix == "/channel");
    CHECK_FALSE (plan.devices[0].removePrefix);
    CHECK (plan.devices[1].prefix == "/wfs");
}

TEST_CASE ("qlab walk: QLab 4's commands and UDP messages are memos, its OSC messages cues")
{
    auto command = network ("/cue/5/start", "S21");
    command.messageType = 1;
    auto udp = network ("hello", "S21");
    udp.messageType = 3;

    const auto plan = walk (workspaceOf ({ command, udp, network ("/channel/1/mute \\T") }, 4));
    CHECK (top (plan)[0].kind == "memo");
    CHECK (said (plan, "a QLab command"));
    CHECK (top (plan)[1].kind == "memo");
    CHECK (top (plan)[2].kind == "osc");
}

TEST_CASE ("qlab walk: start, stop, goto, arm and the kinds with no equivalent (ZX, ZP)")
{
    auto memo = cue ("Memo", "Target");
    auto start = cue ("Start");
    start.target = memo.id;
    auto stop = cue ("Stop");
    stop.target = memo.id;
    auto go = cue ("Goto");
    go.target = memo.id;
    auto arm = cue ("Arm");
    arm.target = memo.id;
    auto lost = cue ("Stop", "aimed at nothing");
    lost.target = "nowhere";
    auto script = cue ("Script", "a script");
    script.source = "tell application \"QLab\"";
    auto video = cue ("Camera", "Projection");
    video.notes = "Act 2";
    video.hotkeyTrigger = true;
    video.midiTrigger = true;
    video.armed = false;
    auto wait = cue ("Wait");
    wait.duration = 4.0;

    const auto plan = walk (workspaceOf ({ memo, start, stop, go, arm, lost, script, video, wait }));
    const auto& items = top (plan);

    CHECK (items[1].kind == "start");
    CHECK (items[1].target == "cue:" + memo.id);
    CHECK (items[1].name == "start Target");
    CHECK (attribute (items[2], "verb") == "hard");
    CHECK (attribute (items[3], "verb") == "jump");
    CHECK (attribute (items[4], "verb") == "enable");
    CHECK (said (plan, "lasts for this run of the show"));

    CHECK (items[5].kind == "memo");
    CHECK (said (plan, "its target is not imported"));

    CHECK (items[6].kind == "memo");
    CHECK (attribute (items[6], "notes").find ("tell application") != std::string::npos);
    CHECK (said (plan, "a script is never run"));

    //  A camera a capture cue since §100, on a video input with no camera chosen; its triggers its own.
    CHECK (items[7].kind == "video");
    CHECK (items[7].name == "Projection");
    CHECK (attribute (items[7], "source") == "capture");
    CHECK (items[7].videoInput == "camera:default");
    CHECK (attribute (items[7], "notes") == "Act 2");
    CHECK (attribute (items[7], "enabled") == "false");
    CHECK (said (plan, "QLab fired it by a key Go.dot has no name for"));
    REQUIRE (items[7].triggers.size() == 1);
    CHECK (items[7].triggers[0].kind == "midi");

    CHECK (items[8].kind == "memo");
    CHECK (attribute (items[8], "preWait") == "4");

    CHECK (plan.placeholders == 2);
}

TEST_CASE ("qlab walk: a message split and typed as QLab spells it")
{
    CHECK (splitMessage ("/a/b 1 \"two words\" 3.") == std::vector<std::string> { "/a/b", "1", "\"two words\"", "3." });
    CHECK (splitMessage ("  /a   b ") == std::vector<std::string> { "/a", "b" });

    CHECK (atomFor ("\\T") == "T");
    CHECK (atomFor ("\\F") == "F");
    CHECK (atomFor ("\\I") == "I");
    CHECK (atomFor ("\\N") == "N");
    CHECK (atomFor ("21") == "i:21");
    CHECK (atomFor ("-3") == "i:-3");
    CHECK (atomFor ("8000000000") == "h:8000000000");
    CHECK (atomFor ("0.") == "f:0");
    CHECK (atomFor ("-.5") == "f:-0.5");
    CHECK (atomFor ("-18.") == "f:-18");
    CHECK (atomFor ("left") == "s:\"left\"");
    CHECK (atomFor ("\"left wing\"") == "s:\"left wing\"");
    CHECK (atomFor ("1.2.3") == "s:\"1.2.3\"");

    /*  Past an int64 it is a double, never a throw (audit 2026-12-02, A6):
        std::stoll's out_of_range ended the whole app as the workspace was read. */
    CHECK (atomFor ("9223372036854775807") == "h:9223372036854775807");
    CHECK (atomFor ("99999999999999999999") == wfg::osc::Value::float64 (1.0e20).toAtom());
    CHECK (atomFor ("-99999999999999999999") == wfg::osc::Value::float64 (-1.0e20).toAtom());

    CHECK (decibels (0.0, -80.0) == doctest::Approx (-120.0));
    CHECK (decibels (gain (-81.0), -80.0) == doctest::Approx (-120.0));
    CHECK (decibels (gain (-30.0), -80.0) == doctest::Approx (-30.0));
    CHECK (decibels (gain (20.0), -80.0) == doctest::Approx (12.0));
}

TEST_CASE ("qlab walk: a playlist's crossfade keeps its length as the sequence's join (§69, AOI)")
{
    auto playlist = group ("Walk-in", 6, { cue ("Memo", "a"), cue ("Memo", "b") });
    playlist.playlistCrossfade = true;
    playlist.playlistCrossfadeDuration = 3.5;

    auto plain = group ("Plain", 6, { cue ("Memo", "c") });

    const auto plan = walk (workspaceOf ({ playlist, plain }));
    const auto& items = top (plan);
    REQUIRE (items.size() == 2);

    CHECK (attribute (items[0], "join") == "crossfade");
    CHECK (attribute (items[0], "joinLength") == "3.5");
    CHECK (said (plan, "at its length"));

    //  A playlist with no crossfade lets its members play, as before.
    CHECK (attribute (items[1], "join").empty());
}

//==============================================================================
/*  QF.8: QLAB'S PICTURES AND WORDS WALKED (namespace draft §62, ALF-ALK):
    stages to canvases, video cues to pictures and movies, text cues to text
    cues, their fades to fades of the picture. Units, signs and numbers the
    probe workspace (§62.6) is to settle are as §62 writes them, provisional. */

namespace
{
    Cue picture (const std::string& file, const std::string& stage)
    {
        auto c = cue ("Video");
        c.file.relativePath = file;
        c.file.absolutePath = "/Volumes/Show/" + file;
        c.stage = stage;
        return c;
    }

    Workspace withStages (std::vector<Cue> top)
    {
        auto w = workspaceOf (std::move (top));
        w.stages = { { "VIEW-1", "Stage 1", 1920, 1080, { "Output 1" }, false, false },
                     { "VIEW-T", "triptyque", 5760, 1080, { "Gauche", "Centre", "Droite" }, true, false } };
        return w;
    }

    std::array<double, 4> aboutTheScreen (double degrees)
    {
        const auto half = degrees * 3.14159265358979323846 / 360.0;
        return { 0.0, 0.0, std::sin (half), std::cos (half) };
    }

    std::string n (double value, int decimals) { return wfg::import::number (value, decimals); }
}

TEST_CASE ("qlab walk: every stage a canvas of its size with its outputs; a picture on its stage, or on a screen's canvas (§62, ALF)")
{
    auto still = picture ("video/black.png", "VIEW-T");
    still.placement.fillStyle = 2;
    auto onScreen = picture ("video/a.png", "");
    onScreen.lastSeenScreen = "Built-in Retina Display";
    onScreen.lastSeenWidth = 3024;
    onScreen.lastSeenHeight = 1964;
    auto lost = picture ("video/b.png", "NOWHERE");

    const auto plan = walk (withStages ({ still, onScreen, lost }));

    REQUIRE (plan.canvases.size() == 4);
    CHECK (plan.canvases[0].key == "stage:VIEW-1");
    CHECK (plan.canvases[0].name == "Stage 1");
    CHECK (plan.canvases[0].width == 1920);
    CHECK (plan.canvases[0].outputs == std::vector<std::string> { "Output 1" });
    CHECK (plan.canvases[1].name == "triptyque");
    CHECK (plan.canvases[1].width == 5760);
    CHECK (plan.canvases[1].outputs.size() == 3u);
    CHECK (plan.canvases[2].key == "screen:Built-in Retina Display");
    CHECK (plan.canvases[2].width == 3024);
    CHECK (plan.canvases[2].height == 1964);
    CHECK (plan.canvases[3].key == "screen:Screen");
    CHECK (plan.canvases[3].width == 1920);

    const auto& items = top (plan);
    CHECK (items[0].kind == "video");
    CHECK (attribute (items[0], "source") == "picture");
    CHECK (items[0].canvas == "stage:VIEW-T");
    CHECK (attribute (items[0], "fit") == "stretch");
    CHECK (items[0].file.relativePath == "video/black.png");
    CHECK (items[1].canvas == "screen:Built-in Retina Display");
    CHECK (items[2].canvas == "screen:Screen");

    CHECK (said (plan, "a canvas of 1920 by 1080 called Screen"));
    CHECK (said (plan, "triptyque's edge blends are not imported"));
    CHECK (said (plan, "each QLab stage is a canvas"));

    //  Each projector once: each shows the stage drawn to it alone, else the first drawn to it.
    REQUIRE (plan.outputs.size() == 6u);
    CHECK (plan.outputs[0].name == "Output 1");
    CHECK (plan.outputs[0].canvas == "stage:VIEW-1");
    CHECK (plan.outputs[1].canvas == "screen:Built-in Retina Display");
    CHECK (plan.outputs[2].canvas == "screen:Screen");
    CHECK (plan.outputs[3].name == "Gauche");
    CHECK (plan.outputs[3].canvas == "stage:VIEW-T");

    SUBCASE ("QLab 4: a cue on no surface the workspace has is on its default surface")
    {
        auto w = workspaceOf ({ picture ("video/c.png", "0") }, 4);
        w.stages = { { "77", "Surface 1", 1680, 1050, { "Color LCD" }, false, false } };
        w.defaultStage = "77";
        const auto four = walk (w);
        REQUIRE (four.canvases.size() == 1);
        CHECK (top (four)[0].canvas == "stage:77");
    }
}

TEST_CASE ("qlab walk: a projector QLab drew several stages to is one output, showing the stage drawn to it alone; the stage spanning it said (§62, ALF)")
{
    auto w = workspaceOf ({ picture ("video/a.png", "VIEW-L") });
    w.stages = { { "VIEW-T", "triptyque", 5760, 1080, { "Gauche", "Centre", "Droite" }, false, false },
                 { "VIEW-L", "gauche", 1920, 1080, { "Gauche" }, false, false },
                 { "VIEW-C", "centre", 1920, 1080, { "Centre" }, false, false } };
    const auto plan = walk (w);

    REQUIRE (plan.outputs.size() == 3u);
    CHECK (plan.outputs[0].name == "Gauche");
    CHECK (plan.outputs[0].canvas == "stage:VIEW-L");
    CHECK (plan.outputs[1].name == "Centre");
    CHECK (plan.outputs[1].canvas == "stage:VIEW-C");
    CHECK (plan.outputs[2].name == "Droite");
    CHECK (plan.outputs[2].canvas == "stage:VIEW-T");
    CHECK (said (plan, "the stage triptyque was drawn to Gauche, Centre, which show another canvas here"));
}

TEST_CASE ("qlab walk: a picture placed - offsets a % of its canvas, a picture at its own size scaled from it, a turn, opacity, layer; what Go.dot has not got said (§62, ALG)")
{
    auto native = picture ("video/tableau.mov", "VIEW-1");
    native.placement.fullScreen = false;
    native.placement.scaleX = native.placement.scaleY = 0.81;
    native.placement.translationX = 10.0;
    native.placement.translationY = 30.0;
    native.placement.opacity = 0.0;
    native.placement.layer = 0.0;

    auto half = native;
    half.id = "Q-half";

    auto unread = native;
    unread.id = "Q-unread";

    auto turned = picture ("video/still.png", "VIEW-1");
    turned.placement.quaternion = aboutTheScreen (30.0);
    turned.placement.layer = 1000.0;
    turned.placement.opacity = 0.5;
    turned.placement.blendMode = 3;
    turned.placement.originX = 12.0;
    turned.placement.cropLeft = 4.0;
    turned.hasEffects = true;

    auto tilted = picture ("video/still.png", "VIEW-1");
    tilted.placement.quaternion = std::array<double, 4> { 0.2, 0.0, 0.0, 0.98 };
    tilted.placement.scaleX = 1.0;
    tilted.placement.scaleY = 0.5;

    WalkOptions options;
    options.pictureSizes[native.id] = { 1920, 1080 };
    options.pictureSizes[half.id] = { 960, 540 };

    const auto plan = walk (withStages ({ native, half, unread, turned, tilted }), options);
    const auto& items = top (plan);

    CHECK (attribute (items[0], "source") == "movie");
    CHECK (attribute (items[0], "offsetX") == n (10.0 / 1920.0 * 100.0, 4));
    CHECK (attribute (items[0], "offsetY") == n (30.0 / 1080.0 * 100.0, 4));
    CHECK (attribute (items[0], "scale") == n (81.0, 4));             // its own size is the canvas's: 0.81 of it
    CHECK (attribute (items[0], "opacity") == "0");
    CHECK (attribute (items[0], "layer").empty());
    CHECK (attribute (items[0], "fit").empty());
    CHECK (attribute (items[1], "scale") == n (40.5, 4));             // half the canvas, fitted to it twice over
    CHECK (attribute (items[2], "scale") == n (81.0, 4));
    CHECK (said (plan, "its own size, which is not known here"));

    CHECK (attribute (items[3], "rotation") == n (-30.0, 3));         // QLab counter-clockwise, Go.dot clockwise
    CHECK (attribute (items[3], "layer") == "999");
    CHECK (attribute (items[3], "opacity") == "50");
    CHECK (said (plan, "QLab's blend mode 3 is drawn normally"));
    CHECK (said (plan, "QLab moved its origin"));
    CHECK (said (plan, "QLab cropped it"));
    CHECK (said (plan, "its video effects are not imported"));

    CHECK (said (plan, "QLab tilted it in depth"));
    CHECK (said (plan, "% across and 50 % up and down"));
}

TEST_CASE ("qlab walk: a movie's timing its Ranges, its held last frame kept and its sound said (§62, ALH; §151.7)")
{
    auto movie = picture ("video/CH1.mov", "VIEW-1");
    movie.startTime = 2.5;
    movie.endTime = 30.0;
    movie.playCount = 3;
    movie.holdLastFrame = true;
    movie.rate = 0.5;
    movie.levels = { { 0, 0, gain (-6.0) } };

    const auto plan = walk (withStages ({ movie }));
    const auto& item = top (plan)[0];
    CHECK (attribute (item, "source") == "movie");
    CHECK (attribute (item, "rate") == "0.5");
    REQUIRE (item.ranges.size() == 1u);
    CHECK (item.ranges[0].in == doctest::Approx (2.5));
    CHECK (item.ranges[0].out == doctest::Approx (30.0));
    CHECK (item.ranges[0].loops == 3);
    CHECK (attribute (item, "holdLast") == "true");
    CHECK_FALSE (said (plan, "QLab held its last frame"));

    //  And one that did not hold has no switch thrown.
    movie.holdLastFrame = false;
    const auto plain = walk (withStages ({ movie }));
    CHECK (attribute (top (plain)[0], "holdLast").empty());
    CHECK (said (plan, "its sound played in QLab, at -6 dB"));
}

TEST_CASE ("qlab walk: a text cue - its words, braces doubled; its first run's font found here or read from its name, size, colour, alignment, spacing, width, outline (§62, ALI, ALK)")
{
    auto title = cue ("Titles", "Score");
    title.stage = "VIEW-1";
    title.words = "Score {home}";
    TextRun run;
    run.length = 12;
    run.font = "HelveticaNeue-Bold";
    run.size = 96.0;
    run.colour = { 1.0, 0.5, 0.0, 0.5, true };
    run.alignment = 0;
    run.lineHeightMultiple = 1.5;
    run.strokeWidth = -3.0;
    run.strokeColour = { 0.0, 0.0, 0.0, 1.0, true };
    title.runs = { run };
    title.fixedWidth = 960.0;
    title.lastSeenFontNames = { "Helvetica Neue Bold" };

    auto glow = cue ("Titles", "Glow");
    glow.stage = "VIEW-1";
    glow.words = "Act One, Act Two";
    TextRun arial;
    arial.length = 7;
    arial.font = "Arial-BoldMT";
    arial.size = 48.0;
    arial.colour = { 1.0, 1.0, 1.0, 1.0, true };
    arial.alignment = 2;
    arial.shadow = true;
    arial.shadowBlur = 6.0;
    arial.shadowX = 3.0;
    arial.shadowY = -3.0;
    arial.background = { 0.0, 0.0, 1.0, 1.0, true };
    auto red = arial;
    red.start = 7;
    red.length = 9;
    red.colour = { 1.0, 0.0, 0.0, 1.0, true };
    glow.runs = { arial, red };

    auto four = cue ("Titles", "Four");
    four.stage = "VIEW-1";
    four.words = "Fin";
    TextRun avenir;
    avenir.length = 3;
    avenir.font = "Avenir-HeavyOblique";
    avenir.size = 54.0;
    four.runs = { avenir };

    WalkOptions options;
    options.fontOf = [] (const std::string& postScript) -> std::optional<FontFace>
    {
        if (postScript == "Arial-BoldMT")
            return FontFace { "Arial", true, false };
        return std::nullopt;
    };

    const auto plan = walk (withStages ({ title, glow, four }), options);
    const auto& items = top (plan);

    const auto& t = items[0];
    CHECK (t.kind == "video");
    CHECK (t.canvas == "stage:VIEW-1");
    CHECK (attribute (t, "source") == "text");
    CHECK (attribute (t, "words") == "Score {{home}}");
    CHECK (attribute (t, "font") == "Helvetica Neue");
    CHECK (attribute (t, "bold") == "true");
    CHECK (attribute (t, "italic").empty());
    CHECK (attribute (t, "fontSize") == n (96.0 / 1080.0 * 100.0, 4));
    CHECK (attribute (t, "paint") == "#FF8000");
    CHECK (attribute (t, "opacity") == "50");                         // its colour's alpha
    CHECK (attribute (t, "align") == "left");
    CHECK (attribute (t, "lineSpacing") == "150");
    CHECK (attribute (t, "wrap") == "50");
    CHECK (attribute (t, "outline") == n (3.0 / 100.0 * 96.0 / 2.0, 2));
    CHECK (attribute (t, "outlineColour") == "#000000");
    CHECK (said (plan, "its font HelveticaNeue-Bold is not installed on this machine"));

    const auto& g = items[1];
    CHECK (attribute (g, "font") == "Arial");
    CHECK (attribute (g, "bold") == "true");
    CHECK (attribute (g, "align").empty());                           // centre, Go.dot's own
    CHECK (attribute (g, "wrap") == "0");                             // no fixed width: no box
    CHECK (attribute (g, "outline") == "1");
    CHECK (attribute (g, "outlineBlur") == "6");
    CHECK (said (plan, "its offset of 3, -3 points is not imported"));
    CHECK (said (plan, "its background colour is not imported"));
    CHECK (said (plan, "the first run's look is used for all of them"));

    const auto& f = items[2];
    CHECK (attribute (f, "font") == "Avenir");
    CHECK (attribute (f, "bold") == "true");
    CHECK (attribute (f, "italic") == "true");
    CHECK (attribute (f, "paint") == "#000000");

    REQUIRE (plan.fonts.size() == 3u);
    CHECK (plan.fonts[0].postScript == "HelveticaNeue-Bold");
    CHECK (plan.fonts[0].family == "Helvetica Neue");
    CHECK (plan.fonts[0].where == "missing");
    CHECK (plan.fonts[1].family == "Arial");
    CHECK (plan.fonts[1].where == "installed");
    CHECK (plan.fonts[2].family == "Avenir");
}

TEST_CASE ("qlab walk: a fade of a picture - its opacity, a move, a scale from its own size, a turn; a relative move added; one that moves nothing a memo (§62, ALJ)")
{
    auto movie = picture ("video/CH2.mov", "VIEW-1");
    movie.placement.fullScreen = false;
    movie.placement.scaleX = movie.placement.scaleY = 0.81;
    movie.placement.translationX = 10.0;
    movie.placement.translationY = 30.0;
    movie.placement.opacity = 0.0;

    auto in = cue ("Fade");
    in.target = movie.id;
    in.duration = 4.0;
    in.fadesOpacity = true;
    in.fadesTranslation = true;
    in.fadesScale = true;
    in.fadesRotation = true;
    in.placement.opacity = 1.0;
    in.placement.translationX = 96.0;
    in.placement.translationY = -54.0;
    in.placement.scaleX = 0.5;
    in.placement.quaternion = aboutTheScreen (90.0);
    in.shape.type = 3;
    in.stopTargetWhenDone = true;

    auto nudge = cue ("Fade");
    nudge.target = movie.id;
    nudge.fadesTranslation = true;
    nudge.geoMode = 1;
    nudge.placement.translationX = 86.0;
    nudge.placement.translationY = 24.0;
    nudge.fadeLevels = { { 0, 0, 1.0, gain (-20.0) } };

    auto effects = cue ("Fade");
    effects.target = movie.id;
    effects.fadesEffects = true;

    auto soundOnly = cue ("Fade");
    soundOnly.target = movie.id;
    soundOnly.fadeLevels = { { 0, 0, 1.0, gain (-60.0) } };

    WalkOptions options;
    options.pictureSizes[movie.id] = { 1920, 1080 };

    const auto plan = walk (withStages ({ movie, in, nudge, effects, soundOnly }), options);
    const auto& items = top (plan);

    CHECK (items[1].kind == "fade");
    CHECK (items[1].target == "cue:" + movie.id);
    CHECK (attribute (items[1], "video") == "offsetX:" + n (5.0, 4) + " offsetY:" + n (-5.0, 4) + " opacity:100 rotation:"
                                             + n (-90.0, 3) + " scale:50");
    CHECK (attribute (items[1], "stopWhenDone") == "true");
    CHECK (attribute (items[1], "curve").empty());                     // linear
    CHECK (attribute (items[1], "duration") == "4");

    //  Relative: added to where the movie was put, 10 and 30.
    CHECK (attribute (items[2], "video") == "offsetX:" + n (5.0, 4) + " offsetY:" + n (5.0, 4));
    CHECK (attribute (items[2], "curve") == "sCurve");
    CHECK (said (plan, "a relative move in QLab"));
    CHECK (said (plan, "it fades the movie's sound too"));

    CHECK (items[3].kind == "memo");
    CHECK (said (plan, "it moves nothing a Go.dot fade of a picture moves"));
    CHECK (items[4].kind == "memo");
    CHECK (said (plan, "it fades only the movie's sound"));
}

namespace
{
    Cue midiCue (const std::string& name, int status, int byte1, int byte2)
    {
        auto c = cue ("MIDI", name);
        c.midi.patch = "PATCH-MIDI";
        c.midi.status = status;
        c.midi.channel = 2;
        c.midi.byte1 = byte1;
        c.midi.byte2 = byte2;
        return c;
    }

    Cue rawMidi (const std::string& name, const std::string& raw)
    {
        auto c = cue ("MIDI", name);
        c.midi.messageType = 3;
        c.midi.raw = raw;
        return c;
    }

    bool has (const Trigger& trigger, const std::string& row, const std::string& value)
    {
        return std::find (trigger.attributes.begin(), trigger.attributes.end(),
                          std::pair<std::string, std::string> { row, value }) != trigger.attributes.end();
    }
}

TEST_CASE ("qlab walk: MIDI cues - each voice type, a fade, MIDI Show Control, raw bytes; a port per patch (§100)")
{
    auto fader = midiCue ("Elsa fader", 3, 14, 0);
    fader.midi.fade = true;
    fader.midi.endValue = 102;
    fader.duration = 0.9;
    fader.shape.type = 2;           // parametric: nearer the S-curve, said

    auto linear = fader;
    linear.id = "Q-linear";
    linear.name = "linear";
    linear.shape.type = 0;          // as Hécube's are stored: two points, straight (158.5)

    auto bend = midiCue ("Bend", 6, 0, 0);
    bend.midi.byteCombo = 12000;

    auto msc = cue ("MIDI", "Lights GO");
    msc.midi.messageType = 2;
    msc.midi.deviceId = 1;
    msc.midi.commandFormat = 1;
    msc.midi.command = 1;
    msc.midi.qNumber = "12.5";
    msc.midi.qList = "2";

    auto w = workspaceOf ({ midiCue ("Elsa off", 3, 1, 0), fader, linear, midiCue ("Note", 1, 60, 100),
                            midiCue ("Program", 4, 12, 0), midiCue ("Pressure", 5, 90, 0), bend, msc,
                            rawMidi ("Mute", "90 20 7F"), rawMidi ("Two", "B0 07 64 0A 40"),
                            rawMidi ("Sysex", "F0 7E 7F 06 01 F7"), rawMidi ("Broken", "90 2X"),
                            rawMidi ("Typed", "f0 7e  7f,06 01") });
    w.midiPatches.push_back ({ "PATCH-MIDI", "Desk MIDI", "USB MIDI Interface" });

    const auto plan = walk (w);
    const auto& items = top (plan);

    CHECK (items[0].kind == "midi");
    CHECK (attribute (items[0], "type") == "controlChange");
    CHECK (attribute (items[0], "channel") == "2");
    CHECK (attribute (items[0], "data1") == "1");
    CHECK (attribute (items[0], "data2").empty());
    CHECK (attribute (items[0], "fadeTo").empty());
    CHECK (items[0].port == "midi:PATCH-MIDI");

    CHECK (attribute (items[1], "fadeTo") == "102");
    CHECK (attribute (items[1], "fadeTime") == "0.9");
    CHECK (attribute (items[1], "fadeCurve") == "sCurve");
    CHECK (said (plan, "fade shape taken as Go.dot's S-curve"));
    CHECK (attribute (items[2], "fadeCurve").empty());

    CHECK (attribute (items[3], "type") == "noteOn");
    CHECK (attribute (items[3], "data1") == "60");
    CHECK (attribute (items[3], "data2") == "100");
    CHECK (attribute (items[4], "type") == "programChange");
    CHECK (attribute (items[4], "data1") == "12");
    CHECK (attribute (items[5], "type") == "channelPressure");
    CHECK (attribute (items[5], "data2") == "90");
    CHECK (attribute (items[6], "type") == "pitchBend");
    CHECK (attribute (items[6], "data2") == "12000");

    CHECK (attribute (items[7], "type") == "sysex");
    CHECK (attribute (items[7], "sysex") == "F0 7F 01 02 01 01 31 32 2E 35 00 32 F7");

    CHECK (attribute (items[8], "type") == "noteOn");
    CHECK (attribute (items[8], "channel") == "1");
    CHECK (attribute (items[8], "data1") == "32");
    CHECK (attribute (items[8], "data2") == "127");

    //  Two messages, running status: a timeline of two MIDI cues.
    CHECK (items[9].kind == "group");
    CHECK (attribute (items[9], "mode") == "timeline");
    REQUIRE (items[9].children.size() == 2);
    CHECK (attribute (items[9].children[1], "data1") == "10");
    CHECK (attribute (items[9].children[1], "data2") == "64");

    CHECK (attribute (items[10], "type") == "sysex");
    CHECK (attribute (items[10], "sysex") == "F0 7E 7F 06 01 F7");

    CHECK (items[11].kind == "memo");
    CHECK (said (plan, "its bytes are not hex Go.dot can read"));

    //  Written as a manual prints it, its F7 added (said).
    CHECK (attribute (items[12], "sysex") == "F0 7E 7F 06 01 F7");
    CHECK (said (plan, "did not end with F7: one is added"));

    //  One port for the patch the voice cues name, one for the cues that name none.
    REQUIRE (plan.ports.size() == 2);
    CHECK (plan.ports[0].name == "Desk MIDI");
    CHECK (plan.ports[0].device == "USB MIDI Interface");
    CHECK (plan.ports[1].key == "midi:default");
}

TEST_CASE ("qlab walk: a hotkey, a MIDI trigger and a wall clock become Go.dot's triggers; what cannot is said (§100)")
{
    auto keyed = cue ("Memo", "Keyed");
    keyed.hotkeyTrigger = true;
    keyed.hotkey.character = 'e';
    keyed.hotkey.keyCode = 14;
    keyed.hotkey.control = true;

    auto kept = cue ("Memo", "Kept");
    kept.hotkeyTrigger = true;
    kept.hotkey.character = 'z';
    kept.hotkey.command = true;

    auto function = cue ("Memo", "F6");
    function.hotkeyTrigger = true;
    function.hotkey.character = 0xF709;
    function.hotkey.keyCode = 97;
    function.hotkey.function = true;

    auto heard = cue ("Memo", "Heard");
    heard.midiTrigger = true;
    heard.midiTriggerSpec = { 144, 0, 112, 127, 0, 0 };

    auto anyVelocity = cue ("Memo", "Any velocity");
    anyVelocity.midiTrigger = true;
    anyVelocity.midiTriggerSpec = { 0x91, 2, 60, 0, 0, 0 };

    //  P.U.N.K's pad: a hit above 20, a release below it; and a comparison not read.
    auto hit = cue ("Memo", "Hit");
    hit.midiTrigger = true;
    hit.midiTriggerSpec = { 144, 0, 32, 20, 0, 3 };
    auto release = cue ("Memo", "Release");
    release.midiTrigger = true;
    release.midiTriggerSpec = { 144, 0, 32, 20, 0, 2 };
    auto unread = cue ("Memo", "Unread");
    unread.midiTrigger = true;
    unread.midiTriggerSpec = { 144, 0, 33, 20, 0, 1 };

    auto clock = cue ("Memo", "Clock");
    clock.wallClockTrigger = true;
    clock.wallHours = 19;
    clock.wallMinutes = 30;
    clock.wallSeconds = 5;
    clock.wallDays = 0x7E;

    auto w = workspaceOf ({ keyed, kept, function, heard, anyVelocity, clock, hit, release, unread });
    w.lists[0].midiTrigger = true;

    const auto plan = walk (w);
    const auto& items = top (plan);

    REQUIRE (items[0].triggers.size() == 1);
    CHECK (items[0].triggers[0].kind == "key");
    CHECK (has (items[0].triggers[0], "key", "Mod+E"));
    CHECK (said (plan, "Control is Go.dot's Mod"));

    CHECK (items[1].triggers.empty());
    CHECK (said (plan, "QLab fired it by Mod+Z, a key Go.dot keeps for itself"));

    REQUIRE (items[2].triggers.size() == 1);
    CHECK (has (items[2].triggers[0], "key", "F6"));

    REQUIRE (items[3].triggers.size() == 1);
    CHECK (items[3].triggers[0].kind == "midi");
    CHECK (has (items[3].triggers[0], "type", "noteOn"));
    CHECK (has (items[3].triggers[0], "number", "112"));
    CHECK (has (items[3].triggers[0], "data", "127"));

    //  A note on of velocity nought is any velocity; the channel kept.
    REQUIRE (items[4].triggers.size() == 1);
    CHECK (has (items[4].triggers[0], "data", "-1"));
    CHECK (has (items[4].triggers[0], "channel", "2"));

    REQUIRE (items[5].triggers.size() == 1);
    CHECK (items[5].triggers[0].kind == "clock");
    CHECK (has (items[5].triggers[0], "at", "19:30:05"));
    CHECK (said (plan, "on some days of the week only"));

    CHECK (said (plan, "QLab fired the cue list itself by a trigger"));

    REQUIRE (items[6].triggers.size() == 1);
    CHECK (has (items[6].triggers[0], "data", "21"));
    CHECK (has (items[6].triggers[0], "compare", "atLeast"));
    REQUIRE (items[7].triggers.size() == 1);
    CHECK (has (items[7].triggers[0], "data", "19"));
    CHECK (has (items[7].triggers[0], "compare", "atMost"));
    REQUIRE (items[8].triggers.size() == 1);
    CHECK (has (items[8].triggers[0], "data", "-1"));
    CHECK (said (plan, "compared its value in a way Go.dot does not read (1)"));
}

TEST_CASE ("qlab walk: an Eos and QLab machines are OSC devices; each QLab named under its own prefix (§100, AYK)")
{
    auto w = workspaceOf ({ network ("/eos/cue/11/fire", "EOS"), network ("/go", "MAC1"), network ("/go", "MAC2"),
                            network ("/select/1", "MAC1"), network ("/channel/1/fader 0.") });
    w.networkPatches.push_back ({ "EOS", "EOS 5 CF", "com.etc.eos.2", "192.168.6.101", 5000, false, 1, {} });
    w.networkPatches.push_back ({ "MAC1", "MacMini_Justice1", "com.figure53.qlab.5", "192.168.1.211", 53000, false, 0, "2001" });
    w.networkPatches.push_back ({ "MAC2", "MacMini Justice 2", "com.figure53.qlab.5", "192.168.1.212", 53000, false, 0, {} });

    const auto plan = walk (w);
    const auto& items = top (plan);

    CHECK (items[0].kind == "osc");
    CHECK (attribute (items[0], "address") == "/eos/cue/11/fire");
    CHECK (attribute (items[1], "address") == "/MacMini_Justice1/go");
    CHECK (attribute (items[2], "address") == "/MacMini_Justice_2/go");
    CHECK (attribute (items[3], "address") == "/MacMini_Justice1/select/1");
    CHECK (attribute (items[4], "address") == "/channel/1/fader");

    REQUIRE (plan.devices.size() == 4);
    CHECK (plan.devices[0].prefix == "/eos");
    CHECK_FALSE (plan.devices[0].removePrefix);
    CHECK (plan.devices[1].prefix == "/MacMini_Justice1");
    CHECK (plan.devices[1].removePrefix);
    CHECK (plan.devices[1].port == 53000);
    CHECK (plan.devices[2].prefix == "/MacMini_Justice_2");

    CHECK (said (plan, "QLab sent the patch EOS 5 CF to 2 destinations"));
    CHECK (said (plan, "with its passcode"));
    CHECK (plan.placeholders == 0);
}

TEST_CASE ("qlab walk: a cart is a Go.dot cart (§100, AYM)")
{
    auto w = workspaceOf ({ cue ("Memo", "show") });
    w.lists.push_back (group ("Pads", 5, { cue ("Memo", "pad") }));

    const auto plan = walk (w);
    REQUIRE (plan.lists.size() == 2);
    CHECK_FALSE (plan.lists[0].cart);
    CHECK (plan.lists[1].cart);
    CHECK (said (plan, "a cart: a Go.dot cart"));
}

TEST_CASE ("qlab walk: a hotkey spelled, MSC's bytes, raw hex read (§100)")
{
    HotKey key;
    key.character = 'a';
    key.option = true;
    key.shift = true;
    CHECK (keyFor (key) == "Alt+Shift+A");

    key = {};
    key.character = '7';
    key.numericPad = true;
    CHECK (keyFor (key) == "Num7");

    key = {};
    key.keyCode = 123;
    CHECK (keyFor (key) == "ArrowLeft");

    key = {};
    key.character = '#';
    CHECK (keyFor (key).empty());

    MidiMessage m;
    m.command = 8;                  // ALL_OFF: no data
    m.deviceId = 127;
    m.commandFormat = 16;
    CHECK (mscBytes (m) == "F0 7F 7F 02 10 08 F7");

    m.command = 6;                  // SET control 300 to 1000
    m.controlNumber = 300;
    m.controlValue = 1000;
    CHECK (mscBytes (m) == "F0 7F 7F 02 10 06 2C 02 68 07 F7");

    CHECK (hexBytes ("90 20 7f") == std::vector<int> { 0x90, 0x20, 0x7F });
    CHECK (hexBytes ("f0,7e") == std::vector<int> { 0xF0, 0x7E });
    CHECK_FALSE (hexBytes ("123").has_value());
    CHECK_FALSE (hexBytes ("G0").has_value());
}

TEST_CASE ("qlab walk: a devamp that fires the next cue as its loop ends is an advance with thenNext (§100, AYN)")
{
    auto bed = cue ("Audio", "Bed");
    auto devamp = cue ("Devamp");
    devamp.target = bed.id;
    devamp.fireNextAtLoopEnd = true;
    devamp.stopTargetWhenDone = true;
    auto plain = cue ("Devamp");
    plain.target = bed.id;

    const auto plan = walk (workspaceOf ({ bed, devamp, plain }));
    const auto& items = top (plan);

    CHECK (attribute (items[1], "verb") == "advance");
    CHECK (attribute (items[1], "thenNext") == "true");
    CHECK (attribute (items[2], "thenNext").empty());
    CHECK (said (plan, "QLab stopped its target as the loop ended"));
}

TEST_CASE ("output names: a processor's a direct out, a left and a right a stereo mix, a centre or a mix's own name a mono mix (namespace draft 157)")
{
    const auto find = [] (const std::vector<OutputGuess>& guesses, int output) -> const OutputGuess*
    {
        for (const auto& guess : guesses)
            if (std::find (guess.outputs.begin(), guess.outputs.end(), output) != guess.outputs.end())
                return &guess;

        return nullptr;
    };

    SUBCASE ("a front of house in English: L and R a pair, C the centre, a sub alone")
    {
        const auto guesses = guessOutputs ({ { 1, "FOH L" }, { 2, "FOH R" }, { 3, "FOH C" }, { 4, "Sub" } });
        REQUIRE (guesses.size() == 3);

        CHECK (guesses[0].outputs == std::vector<int> { 1, 2 });
        CHECK (guesses[0].mix);
        CHECK_FALSE (guesses[0].doubt);

        CHECK (guesses[1].outputs == std::vector<int> { 3 });
        CHECK (guesses[1].mix);
        CHECK_FALSE (guesses[1].doubt);     // beside an L and an R, C is the centre

        CHECK (guesses[2].outputs == std::vector<int> { 4 });
        CHECK (guesses[2].mix);
    }

    SUBCASE ("in French: G and D a pair; J and C a pair, C being Cour; C alone the centre, in doubt")
    {
        const auto guesses = guessOutputs ({ { 1, "Face G" }, { 2, "Face D" }, { 3, "Lointain J" }, { 4, "Lointain C" },
                                             { 5, "Face C" }, { 7, "Lointain" } });

        REQUIRE (find (guesses, 1) != nullptr);
        CHECK (find (guesses, 1)->outputs == std::vector<int> { 1, 2 });

        REQUIRE (find (guesses, 3) != nullptr);
        CHECK (find (guesses, 3)->outputs == std::vector<int> { 3, 4 });
        CHECK (find (guesses, 3)->mix);
        CHECK (find (guesses, 3)->why.find ("Jardin and Cour") != std::string::npos);

        //  Face C: beside Face G and D, the centre - no doubt.
        REQUIRE (find (guesses, 5) != nullptr);
        CHECK (find (guesses, 5)->outputs == std::vector<int> { 5 });
        CHECK_FALSE (find (guesses, 5)->doubt);

        //  A mix's own name alone: a mono mix.
        REQUIRE (find (guesses, 7) != nullptr);
        CHECK (find (guesses, 7)->mix);

        const auto alone = guessOutputs ({ { 3, "Face C" } });
        REQUIRE (alone.size() == 1);
        CHECK (alone[0].mix);
        CHECK (alone[0].doubt);
        CHECK (alone[0].why.find ("Cour") != std::string::npos);
    }

    SUBCASE ("a pair is its left then its right, wherever they are, and a side alone is in doubt")
    {
        const auto guesses = guessOutputs ({ { 1, "Surround D" }, { 4, "Surround G" }, { 6, "Upstage L" } });
        REQUIRE (guesses.size() == 2);
        CHECK (guesses[0].outputs == std::vector<int> { 4, 1 });
        CHECK (guesses[1].outputs == std::vector<int> { 6 });
        CHECK (guesses[1].doubt);
    }

    SUBCASE ("after a processor: each a direct out, a left and a right a stereo direct out")
    {
        const auto guesses = guessOutputs ({ { 1, "WFS 1" }, { 2, "WFS 2" }, { 3, "L-ISA L" }, { 4, "L-ISA R" },
                                             { 5, "Holophonix 12" }, { 6, "Fletcher" }, { 7, "Soundscape 3" } });

        for (const auto output : { 1, 2, 5, 6, 7 })
        {
            REQUIRE (find (guesses, output) != nullptr);
            CHECK (find (guesses, output)->outputs == std::vector<int> { output });
            CHECK_FALSE (find (guesses, output)->mix);
            CHECK (find (guesses, output)->why.find ("processor") != std::string::npos);
        }

        REQUIRE (find (guesses, 3) != nullptr);
        CHECK (find (guesses, 3)->outputs == std::vector<int> { 3, 4 });
        CHECK_FALSE (find (guesses, 3)->mix);
    }

    SUBCASE ("an interface's own names say nothing")
    {
        CHECK (guessOutputs ({ { 1, "DVS OUT 1" }, { 2, "DVS OUT 2" }, { 3, "Mon 1" }, { 4, "HDSPe MADI (23462969) 4" },
                               { 5, "Dante Virtual Soundcard 5" } }).empty());
    }
}

TEST_CASE ("qlab walk: outputs made as their names say - direct outs for a processor, a mono mix - unless somebody chose otherwise (namespace draft 157)")
{
    auto workspace = workspaceOf ({});
    workspace.audioPatches[0].outputs = 8;
    workspace.audioPatches[0].outputNames = { { 1, "WFS 1" }, { 2, "WFS 2" }, { 3, "Lointain" }, { 5, "Face L" },
                                              { 6, "Face R" } };

    //  A mono file on both WFS inputs, at 0 and -6 dB.
    auto both = cue ("Audio", "Both");
    both.audioPatch = "A";
    both.levels = { { 1, 0, 1.0 }, { 1, 1, 1.0 }, { 1, 2, gain (-6.0) } };

    //  A mono file on Lointain, at -3 dB.
    auto far = cue ("Audio", "Far");
    far.audioPatch = "A";
    far.levels = { { 1, 0, 1.0 }, { 1, 3, gain (-3.0) } };

    //  A stereo file on Face, straight.
    auto face = cue ("Audio", "Face");
    face.audioPatch = "A";
    face.levels = { { 1, 0, 1.0 }, { 2, 0, 1.0 }, { 1, 5, 1.0 }, { 2, 6, 1.0 } };

    workspace.lists[0].children = { both, far, face };

    WalkOptions options;
    options.channels[both.id] = 1;
    options.channels[far.id] = 1;
    options.channels[face.id] = 2;

    const auto plan = walk (workspace, options);
    const auto& items = top (plan);
    REQUIRE (items.size() == 3);

    //  Two mono direct outs, the sound routed to each - not one stereo mix 1-2.
    REQUIRE (plan.buses.size() == 4);
    CHECK (plan.buses[0].key == "out:A:1");
    CHECK_FALSE (plan.buses[0].mix);
    CHECK (plan.buses[1].key == "out:A:2");
    CHECK_FALSE (plan.buses[1].mix);
    CHECK (items[0].sends.empty());
    REQUIRE (items[0].routes.size() == 2);
    CHECK (items[0].routes[1].gains[0] == doctest::Approx (gain (-6.0)).epsilon (1e-5));

    //  Lointain alone, a mono mix - its send the level, not a stereo pair 3-4.
    CHECK (plan.buses[2].key == "out:A:3");
    CHECK (plan.buses[2].mix);
    CHECK (plan.buses[2].width == 1);
    CHECK (plan.buses[2].channels == std::vector<int> { 2 });
    REQUIRE (items[1].sends.size() == 1);
    CHECK (items[1].sends[0].bus == "out:A:3");
    CHECK (items[1].sends[0].levelDb == doctest::Approx (-3.0).epsilon (1e-4));

    //  Face, the pair 5-6, with why.
    CHECK (plan.buses[3].key == "out:A:5-6");
    CHECK (plan.buses[3].mix);
    CHECK (plan.buses[3].why.find ("a left and a right") != std::string::npos);
    REQUIRE (items[2].sends.size() == 1);

    SUBCASE ("somebody's choice wins over the name: the WFS outputs a stereo mix after all")
    {
        WalkOptions chosen = options;
        chosen.layout.push_back ({ "A", { 1, 2 }, true, {}, {}, false });

        const auto again = walk (workspace, chosen);
        REQUIRE (! again.buses.empty());
        CHECK (again.buses[0].key == "out:A:1-2");
        CHECK (again.buses[0].mix);
        CHECK (again.buses[0].why == "chosen at the import");
        REQUIRE (top (again)[0].sends.size() == 1);
    }

    SUBCASE ("and pairing off, every output its own direct out whatever its name")
    {
        WalkOptions apart = options;
        apart.pairOutputs = false;

        const auto single = walk (workspace, apart);
        CHECK (std::none_of (single.buses.begin(), single.buses.end(), [] (const Bus& bus) { return bus.mix || bus.width != 1; }));
    }
}

TEST_CASE ("qlab walk: QLab's fade shapes and Audio Domain as measured - S, parametric, linear through its points, a custom curve as a Bezier, a falling shape of its own (namespace draft 158.5)")
{
    auto sound = cue ("Audio", "Bed");
    sound.levels = { { 0, 0, 0.0 } };

    const auto fadeOf = [&sound] (const std::string& id, int type, double parameter, int domain)
    {
        auto f = cue ("Fade");
        f.id = id;
        f.target = sound.id;
        f.duration = 10.0;
        f.fadeLevels = { { 0, 0, 1.0, gain (-40.0) } };
        f.shape.type = type;
        f.shape.parameter = parameter;
        f.downShape.type = type;
        f.downShape.parameter = parameter;
        f.domain = domain;
        return f;
    };

    auto s = fadeOf ("Q-s", 1, 1.0, 1);
    auto para = fadeOf ("Q-p", 2, 2.0, 0);
    auto straight = fadeOf ("Q-l", 3, 1.0, 2);
    straight.shape.points = { { 0.0, 0.0 }, { 1.0, 1.0 } };
    straight.downShape.points = { { 0.0, 1.0 }, { 1.0, 0.0 } };

    //  Linear with a point between its ends: custom through it; its own falling points.
    auto drawn = fadeOf ("Q-d", 3, 1.0, 1);
    drawn.shape.points = { { 0.0, 0.0 }, { 0.5, 0.8 }, { 1.0, 1.0 } };
    drawn.downShape.points = { { 0.0, 1.0 }, { 0.5, 0.6 }, { 1.0, 0.0 } };

    //  QLab's custom curve, type 0: a Bezier curve its points steer - (0.5, 0.8) reaches 0.65 at half time.
    auto bezier = fadeOf ("Q-b", 0, 1.0, -1);
    bezier.shape.points = drawn.shape.points;
    bezier.downShape.points = { { 0.0, 1.0 }, { 0.5, 0.2 }, { 1.0, 0.0 } };    // 0.8 of the way down: the same shape

    auto odd = fadeOf ("Q-o", 4, 1.0, 1);

    const auto plan = walk (workspaceOf ({ sound, s, para, straight, drawn, bezier, odd }));
    const auto& items = top (plan);
    REQUIRE (items.size() == 7);

    CHECK (attribute (items[1], "curve") == "sCurve");
    CHECK (attribute (items[1], "law") == "slider");

    CHECK (attribute (items[2], "curve") == "parametric");
    CHECK (attribute (items[2], "curveIntensity") == "2");
    CHECK (attribute (items[2], "law") == "gain");

    CHECK (attribute (items[3], "curve").empty());           // linear, the default
    CHECK (attribute (items[3], "law").empty());         // QLab's Decibel is Go.dot's own
    CHECK (attribute (items[3], "fallCurve").empty());

    CHECK (attribute (items[4], "curve") == "custom");
    CHECK (attribute (items[4], "curveShape") == "0.5 0.8");
    CHECK (attribute (items[4], "fallCurve") == "custom");
    CHECK (attribute (items[4], "fallShape") == "0.5 0.4");

    CHECK (attribute (items[5], "curve") == "custom");
    CHECK (attribute (items[5], "law") == "slider");     // not said: QLab's default
    const auto drawnShape = wfg::cue::readShapePoints (attribute (items[5], "curveShape"));
    REQUIRE (drawnShape.has_value());
    wfg::cue::FadeShape shape;
    shape.kind = wfg::cue::FadeShape::Kind::custom;
    shape.points = *drawnShape;
    CHECK (shape.along (0.5) == doctest::Approx (0.65).epsilon (0.01));
    CHECK (attribute (items[5], "fallCurve").empty());      // no falling shape of its own

    CHECK (attribute (items[6], "curve").empty());
    CHECK (said (plan, "is none QLab 5 draws: taken as linear"));
}

TEST_CASE ("qlab walk: a sound left on QLab's routing goes to the first outputs, whatever the others use (audit 2026-12-26, B67)")
{
    auto bed = cue ("Audio", "Bed");
    auto monitor = cue ("Audio", "Monitor");
    monitor.audioPatch = bed.audioPatch = "A";
    monitor.levels = { { 1, 3, 1.0 } };

    WalkOptions options;
    options.channels[bed.id] = 2;
    options.channels[monitor.id] = 1;
    const auto plan = walk (workspaceOf ({ bed, monitor }), options);

    const auto& items = top (plan);
    REQUIRE (items[0].sends.size() == 1);
    CHECK (items[0].sends[0].bus == "out:A:1-2");
    CHECK (items[0].sends[0].levelDb == doctest::Approx (0.0));
    CHECK (items[0].routes.empty());
}

TEST_CASE ("qlab walk: what QLab did and Go.dot does not is said on its cue, and a mic keeps its level (audit 2026-12-26, B68)")
{
    auto music = cue ("Audio", "Second music");
    music.fadeAndStopOthers = 1;
    music.fadeAndStopOthersTime = 3.0;
    music.ownFade = true;
    music.audioEffects = 2;

    auto voice = cue ("Mic", "Voice");
    voice.levels = { { 0, 0, gain (-15.0) } };
    voice.duckOthers = 2;
    voice.duckLevel = -12.0;
    voice.duckTime = 0.5;
    voice.secondTriggerAction = 1;

    WalkOptions options;
    options.channels[music.id] = 2;
    const auto plan = walk (workspaceOf ({ music, voice }), options);

    CHECK (said (plan, "faded and stopped its peers as it started, over 3 s"));
    CHECK (said (plan, "its own fade envelope"));
    CHECK (said (plan, "its 2 audio effects are not imported"));
    CHECK (said (plan, "ducked the rest of its list while it played, to -12 dB over 0.5 s"));
    CHECK (said (plan, "second trigger action 1"));
    CHECK (attribute (top (plan)[1], "level") == "-15");

    const auto plain = walk (workspaceOf ({ cue ("Memo", "Nothing of it") }));
    CHECK (plain.notes.empty());
}

TEST_CASE ("qlab walk: a network fade moves every #v# of its message (audit 2026-12-26, B147)")
{
    auto pan = network ("/pan #v# #v#");
    pan.networkFadeType = 1;
    pan.fadeFrom = 0.0;
    pan.fadeTo = 1.0;
    pan.duration = 5.0;

    const auto plan = walk (workspaceOf ({ pan }));
    const auto& item = top (plan)[0];
    REQUIRE (item.curves.size() == 2);
    CHECK (item.curves[0].arg == 0);
    CHECK (item.curves[1].arg == 1);
    CHECK (item.curves[0].points == item.curves[1].points);
}

TEST_CASE ("qlab walk: a start-first group whose cues follow one another is one GO, and is not said to need more (audit 2026-12-26, B149)")
{
    auto a = network ("/a");
    auto b = network ("/b");
    auto c = network ("/c");
    a.continueMode = b.continueMode = 1;

    const auto linked = walk (workspaceOf ({ group ("Linked", 2, { a, b, c }) }, 4));
    CHECK (attribute (top (linked)[0], "advance") == "auto");
    CHECK_FALSE (said (linked, "needs its own GO here"));

    a.continueMode = b.continueMode = 0;
    const auto apart = walk (workspaceOf ({ group ("Apart", 2, { a, b, c }) }, 4));
    CHECK (attribute (top (apart)[0], "advance") == "manual");
    CHECK (said (apart, "needs its own GO here"));
}

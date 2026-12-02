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
    Which radio mics are watched, and how each is (namespace draft §161, BOS,
    BOT; RW.4): the window's reading of /godot/watch and of the runs, from a
    snapshot made by hand. Every edge of the author's thresholds; a receiver
    gone quiet, unreachable, never heard; a pack off; why each is watched; and
    the words in no locale's spelling.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/client/model/Foot.h>
#include <wfg/client/model/NewCueMenus.h>
#include <wfg/client/model/Radios.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

using namespace wfg;
using namespace wfg::client::model;

namespace
{
    struct Rows
    {
        std::vector<tree::Node> nodes;

        Rows& at (const std::string& address, osc::Values values)
        {
            //  A row said again replaces what it said: a snapshot holds one node per address.
            for (auto& node : nodes)
                if (node.address == address)
                {
                    node.values = std::move (values);
                    return *this;
                }

            tree::Node node;
            node.address = address;
            node.values = std::move (values);
            nodes.push_back (std::move (node));
            return *this;
        }

        Rows& text (const std::string& address, const std::string& value) { return at (address, { osc::Value::string (value) }); }
        Rows& number (const std::string& address, double value) { return at (address, { osc::Value::float32 (static_cast<float> (value)) }); }
        Rows& tick (const std::string& address, std::int64_t value) { return at (address, { osc::Value::int64 (value) }); }
        Rows& yes (const std::string& address, bool value) { return at (address, { osc::Value::boolean (value) }); }

        tree::TreeSnapshot snapshot (std::int64_t now)
        {
            auto sorted = nodes;
            std::sort (sorted.begin(), sorted.end(), [] (const tree::Node& a, const tree::Node& b) { return a.address < b.address; });
            return tree::TreeSnapshot (now, nullptr, nullptr, std::move (sorted));
        }
    };

    //  A receiver heard on tick 1000, its author's thresholds, and channel 2 well.
    Rows wellReceiver()
    {
        Rows rows;
        rows.text ("/godot/mount/SH1/name", "Shure rack")
            .tick ("/godot/watch/SH1/heardTick", 1000)
            .number ("/godot/watch/SH1/battery", 50).number ("/godot/watch/SH1/minutes", 120)
            .number ("/godot/watch/SH1/rf", -75).number ("/godot/watch/SH1/silent", 5)
            .tick ("/godot/watch/SH1/channel/2/heardTick", 990)
            .text ("/godot/watch/SH1/channel/2/name", "Lead")
            .text ("/godot/watch/SH1/channel/2/pack", "on")
            .number ("/godot/watch/SH1/channel/2/batteryPercent", 80)
            .at ("/godot/watch/SH1/channel/2/rf", { osc::Value::float32 (-62.0f), osc::Value::nil(), osc::Value::float32 (-70.0f) });
        return rows;
    }

    RadioStatus statusOf (Rows rows, std::int64_t now)
    {
        const auto snapshot = rows.snapshot (now);
        const auto devices = readRadioDevices (snapshot);
        const auto channel = readRadioChannel (snapshot, "SH1", "2");
        return radioStatus (devices.empty() ? nullptr : &devices.front(), channel ? &*channel : nullptr, now);
    }
}

TEST_CASE ("radio watch: a channel heard is read whole - its antennas in order, the one not heard empty")
{
    auto rows = wellReceiver();
    const auto snapshot = rows.snapshot (1000);

    const auto devices = readRadioDevices (snapshot);
    REQUIRE (devices.size() == 1);
    CHECK (devices[0].name == "Shure rack");
    CHECK (devices[0].heardTick == 1000);

    const auto channel = readRadioChannel (snapshot, "SH1", "2");
    REQUIRE (channel);
    CHECK (channel->name == std::optional<std::string> ("Lead"));
    CHECK (channel->packOn == std::optional<bool> (true));
    REQUIRE (channel->rf.size() == 3);
    CHECK (! channel->rf[1]);
    REQUIRE (channel->bestRf());
    CHECK (*channel->bestRf() > -62.5);
    CHECK (! channel->batteryMinutes);

    CHECK (readRadioChannels (snapshot, "SH1").size() == 1);
    CHECK (! readRadioChannel (snapshot, "SH1", "3"));
}

TEST_CASE ("radio watch: OK, LOW and gone at each of the author's thresholds")
{
    CHECK (statusOf (wellReceiver(), 1000).word == "OK");

    //  Exactly at a threshold is well; under it is low.
    CHECK (statusOf (wellReceiver().number ("/godot/watch/SH1/channel/2/batteryPercent", 50), 1000).level == RadioLevel::ok);
    {
        const auto low = statusOf (wellReceiver().number ("/godot/watch/SH1/channel/2/batteryPercent", 49), 1000);
        CHECK (low.level == RadioLevel::low);
        CHECK (low.word == "LOW");
        REQUIRE (low.reasons.size() == 1);
        CHECK (low.reasons[0].find ("Battery 49 %") == 0);
    }

    //  Two hours left keeps a battery under half well; under two hours too, it is low.
    CHECK (statusOf (wellReceiver().number ("/godot/watch/SH1/channel/2/batteryPercent", 30)
                                    .number ("/godot/watch/SH1/channel/2/batteryMinutes", 120), 1000).level == RadioLevel::ok);
    CHECK (statusOf (wellReceiver().number ("/godot/watch/SH1/channel/2/batteryPercent", 30)
                                    .number ("/godot/watch/SH1/channel/2/batteryMinutes", 119), 1000).level == RadioLevel::low);

    //  Bars alone: half of them is well.
    {
        auto bars = wellReceiver();
        bars.nodes.erase (std::remove_if (bars.nodes.begin(), bars.nodes.end(),
                                          [] (const tree::Node& n) { return n.address.ends_with ("batteryPercent"); }),
                          bars.nodes.end());
        CHECK (statusOf (bars, 1000).level == RadioLevel::ok);   // no battery told at all: not held against it
        CHECK (statusOf (Rows (bars).number ("/godot/watch/SH1/channel/2/batteryBars", 3)
                                    .number ("/godot/watch/SH1/channel/2/batteryBarsMax", 5), 1000).level == RadioLevel::ok);
        CHECK (statusOf (Rows (bars).number ("/godot/watch/SH1/channel/2/batteryBars", 2)
                                    .number ("/godot/watch/SH1/channel/2/batteryBarsMax", 5), 1000).level == RadioLevel::low);
    }

    //  The best antenna decides RF: -75 is well, -76 low.
    CHECK (statusOf (wellReceiver().at ("/godot/watch/SH1/channel/2/rf", { osc::Value::float32 (-75.0f) }), 1000).level
             == RadioLevel::ok);
    {
        auto weak = statusOf (wellReceiver().at ("/godot/watch/SH1/channel/2/rf",
                                                 { osc::Value::float32 (-76.0f), osc::Value::float32 (-90.0f) }), 1000);
        CHECK (weak.level == RadioLevel::low);
        REQUIRE (weak.reasons.size() == 1);
        CHECK (weak.reasons[0] == "RF -76 dBm at the best antenna: under -75 dBm.");
    }

    CHECK (statusOf (wellReceiver().yes ("/godot/watch/SH1/channel/2/interference", true), 1000).level == RadioLevel::low);
    CHECK (statusOf (wellReceiver().yes ("/godot/watch/SH1/channel/2/interference", false), 1000).level == RadioLevel::ok);
    CHECK (statusOf (wellReceiver().yes ("/godot/watch/SH1/channel/2/batteryLow", true), 1000).level == RadioLevel::low);

    //  A MUTE IS A WARNING (the author, 2026-12-02): the pack's switch or the receiver's output, each said.
    {
        const auto pack = statusOf (wellReceiver().yes ("/godot/watch/SH1/channel/2/packMute", true), 1000);
        CHECK (pack.level == RadioLevel::low);
        CHECK (pack.reasons == std::vector<std::string> { "The pack is muted: its own switch." });
        const auto rx = statusOf (wellReceiver().yes ("/godot/watch/SH1/channel/2/rxMute", true), 1000);
        CHECK (rx.level == RadioLevel::low);
        CHECK (rx.reasons == std::vector<std::string> { "The receiver's output is muted." });
        CHECK (statusOf (wellReceiver().yes ("/godot/watch/SH1/channel/2/rxMute", false)
                                        .yes ("/godot/watch/SH1/channel/2/packMute", false), 1000).level == RadioLevel::ok);
    }
}

TEST_CASE ("radio watch: NO PACK and NO RX - a pack off, a channel never told, a receiver quiet, unreachable or unknown")
{
    {
        const auto off = statusOf (wellReceiver().text ("/godot/watch/SH1/channel/2/pack", "off"), 1000);
        CHECK (off.level == RadioLevel::gone);
        CHECK (off.word == "NO PACK");
    }
    {
        auto rows = wellReceiver();
        const auto snapshot = rows.snapshot (1000);
        const auto devices = readRadioDevices (snapshot);
        CHECK (radioStatus (&devices.front(), nullptr, 1000).word == "NO PACK");
    }

    //  Five seconds of silence is still there; past it the receiver is out of reach.
    CHECK (statusOf (wellReceiver(), 1000 + 250).word == "OK");
    {
        const auto quiet = statusOf (wellReceiver(), 1000 + 251);
        CHECK (quiet.word == "NO RX");
        CHECK (quiet.reasons[0] == "Shure rack has said nothing for 5 s.");
    }

    CHECK (statusOf (wellReceiver().text ("/godot/mount/SH1/problem", "no port"), 1000).word == "NO RX");
    CHECK (statusOf (wellReceiver().text ("/godot/mount/SH1/link", "retrying"), 1000).word == "NO RX");
    CHECK (statusOf (wellReceiver().tick ("/godot/watch/SH1/heardTick", -1), 1000).word == "NO RX");
    CHECK (radioStatus (nullptr, nullptr, 1000).word == "NO RX");
}

TEST_CASE ("radio watch: watched from its GO, persistent, and a little ahead - each radio cue once, others never")
{
    auto rows = wellReceiver();
    rows.text ("/godot/list/order", "L1")
        .text ("/godot/list/L1/persistent", "P1")
        .text ("/godot/list/L1/standby", "AHEAD")
        .text ("/godot/run/order", "R1 R2 R3 R4 R5")
        //  A running radio cue, one the section asserted, one stopped, one being made ready, a sound.
        .text ("/godot/run/R1/kind", "radio").text ("/godot/run/R1/state", "playing").text ("/godot/run/R1/cue", "LEAD")
        .text ("/godot/run/R2/kind", "radio").text ("/godot/run/R2/state", "playing").text ("/godot/run/R2/cue", "HOST")
        .yes ("/godot/run/R2/asserted", true)
        .text ("/godot/run/R3/kind", "radio").text ("/godot/run/R3/state", "done").text ("/godot/run/R3/cue", "GONE")
        .text ("/godot/run/R4/kind", "radio").text ("/godot/run/R4/state", "preparing").text ("/godot/run/R4/cue", "NEXT")
        .text ("/godot/run/R5/kind", "media").text ("/godot/run/R5/state", "playing").text ("/godot/run/R5/cue", "BED");

    for (const char* cue : { "LEAD", "HOST", "GONE", "NEXT", "AHEAD" })
        rows.text (std::string ("/godot/cue/") + cue + "/kind", "radio")
            .text (std::string ("/godot/cue/") + cue + "/device", "SH1")
            .text (std::string ("/godot/cue/") + cue + "/channel", "2")
            .text (std::string ("/godot/cue/") + cue + "/parent", "L1");
    rows.text ("/godot/cue/HOST/parent", "P1").text ("/godot/cue/HOST/name", "Host")
        .text ("/godot/cue/BED/kind", "media")
        //  A radio cue naming nothing watches nothing.
        .text ("/godot/cue/EMPTY/kind", "radio").text ("/godot/list/L2/standby", "EMPTY");

    const auto snapshot = rows.snapshot (1000);
    const auto watched = watchedRadios (snapshot);
    REQUIRE (watched.size() == 4);
    CHECK (watched[0].cueId == "LEAD");
    CHECK (watched[0].why == WatchWhy::running);
    CHECK (watched[1].cueId == "HOST");
    CHECK (watched[1].why == WatchWhy::persistent);
    CHECK (watched[2].cueId == "NEXT");
    CHECK (watched[2].why == WatchWhy::ahead);
    CHECK (watched[3].cueId == "AHEAD");
    CHECK (watched[3].why == WatchWhy::ahead);

    //  Tiles: the persistent first, then the rest as watched; a tile's name is its cue's, else its channel's.
    const auto tiles = radioTiles (snapshot);
    REQUIRE (tiles.size() == 4);
    CHECK (tiles[0].watched.cueId == "HOST");
    CHECK (tiles[0].name == "Host");
    CHECK (tiles[1].name == "Lead");
    CHECK (tiles[1].device == "Shure rack 2");
    CHECK (tiles[1].status.word == "OK");
    CHECK (worstOf (tiles) == RadioLevel::ok);
    CHECK (worstOf ({}) == RadioLevel::ok);
}

TEST_CASE ("radio watch: numbers are said whole, in no locale's spelling")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));
    CHECK (minutesText (45) == "45 min");
    CHECK (minutesText (70) == "1 h 10");
    CHECK (minutesText (125) == "2 h 05");
    CHECK (rfText (-78.4) == "-78 dBm");
    CHECK (rfText (std::nullopt) == "\xe2\x80\x94");

    RadioChannel channel;
    channel.batteryPercent = 64.4;
    channel.batteryMinutes = 70;
    CHECK (batteryText (channel) == "64 %  1 h 10");
    channel = {};
    channel.batteryBars = 3;
    channel.batteryBarsMax = 5;
    CHECK (batteryText (channel) == "3/5 bars");
    CHECK (whyText (WatchWhy::ahead) == "ahead");
}

TEST_CASE ("radio watch: a watched radio cue's row mark is its level's shape, word, tone and reasons; an unwatched one has none")
{
    RadioTile well;
    well.watched = { "LEAD", "SH1", "2", WatchWhy::running };
    well.device = "Shure rack 2";
    well.status = { RadioLevel::ok, "OK", {} };

    RadioTile flat;
    flat.watched = { "BAND", "SH1", "3", WatchWhy::persistent };
    flat.device = "Shure rack 3";
    flat.status = { RadioLevel::low, "LOW", { "Battery 20 %: under 50 % and under 2 h 00." } };

    RadioTile off;
    off.watched = { "HOST", "SH1", "4", WatchWhy::ahead };
    off.device = "Shure rack 4";
    off.status = { RadioLevel::gone, "NO PACK", { "No pack is heard." } };

    const auto marks = radioMarks ({ well, flat, off });
    REQUIRE (marks.size() == 3);
    CHECK (marks.at ("LEAD").icon == Icon::radioOk);
    CHECK (marks.at ("LEAD").tone == Mark::Tone::ok);
    CHECK (marks.at ("LEAD").meaning == "Shure rack 2, watched (running): all well.");
    CHECK (marks.at ("BAND").icon == Icon::radioLow);
    CHECK (marks.at ("BAND").tone == Mark::Tone::low);
    CHECK (marks.at ("BAND").meaning == "Shure rack 3, watched (persistent)\nBattery 20 %: under 50 % and under 2 h 00.");
    CHECK (marks.at ("HOST").icon == Icon::radioGone);
    CHECK (marks.at ("HOST").text == "NO PACK");
    CHECK (marks.at ("HOST").tone == Mark::Tone::failed);
    CHECK (radioMarks ({}).empty());

    //  Every other mark is drawn as it always was.
    CHECK (Mark {}.tone == Mark::Tone::byIcon);
    CHECK (iconFor ("radio") == Icon::radio);
}

TEST_CASE ("radio watch: the radio panel at the foot is pinned until shut - a pick neither moves nor shuts it")
{
    auto rows = wellReceiver();
    rows.text ("/godot/cue/MED1/kind", "media").text ("/godot/cue/MED1/parent", "L1")
        .text ("/godot/cue/RAD1/kind", "radio").text ("/godot/cue/RAD1/parent", "L1");
    const auto snapshot = rows.snapshot (1000);

    const Subject radios { Subject::Kind::radios, {} };
    CHECK (wordFor (Subject::Kind::radios) == "radios");
    CHECK (subjectKindFor ("radios") == Subject::Kind::radios);
    CHECK_FALSE (followsPick (Subject::Kind::radios));
    CHECK (partForPanel (Subject::Kind::radios).empty());
    CHECK (iconForPanel ("radios") == Icon::radio);

    //  A sound picked, then a radio cue: the panel stays as it is, on no cue.
    const std::map<std::string, Subject::Kind> lastOfType { { "media", Subject::Kind::waveform } };
    CHECK (footAfterPick (snapshot, radios, "MED1", lastOfType, false) == radios);
    CHECK (footAfterPick (snapshot, radios, "RAD1", lastOfType, false) == radios);

    //  It fits no cue, so a pick never opens it, and no type of cue is left on it.
    CHECK_FALSE (panelFits (snapshot, Subject::Kind::radios, "RAD1"));
    CHECK (footAfterPick (snapshot, {}, "RAD1", { { "radio", Subject::Kind::radios } }, true) == Subject {});
}

TEST_CASE ("radio watch: the + radio list offers each receiver's channels by name, and says where a receiver is made")
{
    auto rows = wellReceiver();
    const auto choices = radioChoices (rows.snapshot (1000));
    REQUIRE (choices.size() == 2);
    CHECK (choices[0].label == "channel 2 - Lead");
    CHECK (choices[0].kind == "radio");
    CHECK (choices[0].section == "Shure rack");
    CHECK (choices[0].settings == Settings { { "device", "SH1" }, { "channel", "2" } });
    CHECK (choices[1].settings.empty());
    CHECK (opensList ("radio"));

    const auto lines = radioMenu (choices, "at the end of the list");
    CHECK (std::none_of (lines.begin(), lines.end(), [] (const MenuLine& l) { return l.text.find ("No receiver") == 0; }));

    //  No receiver: the last line alone, and the words saying where one is made.
    Rows none;
    const auto bare = radioChoices (none.snapshot (0));
    REQUIRE (bare.size() == 1);
    const auto said = radioMenu (bare, "at the end of the list");
    CHECK (std::any_of (said.begin(), said.end(), [] (const MenuLine& l) { return l.text.find ("No receiver heard yet") == 0; }));
}

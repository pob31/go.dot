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
    A radio mic's two halves read from what its receiver said (namespace draft
    §161, BOW, BOX; RW.1): the watch map a preset's root carries, read; each
    receiver range's channel read from canned observations, its unknowns
    empty and never nought; every role of every shipped preset a node that
    preset has.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/json/JsonValue.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/Watch.h>

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace wfg;
using namespace wfg::tree;

namespace
{
    std::string presetText (const std::string& slug)
    {
        std::ifstream in (std::string (WFG_REPO_ROOT) + "/presets/devices/" + slug + ".json", std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }

    MountDeclaration receiverAt (const std::string& id, const std::string& prefix, const std::string& slug)
    {
        MountDeclaration d;
        d.id = id;
        d.prefix = prefix;
        d.namespaceFile = "presets/" + slug + ".json";
        d.host = "127.0.0.1";
        d.port = 2202;
        return d;
    }

    osc::Value i (int v) { return osc::Value::int32 (v); }
    osc::Value d (double v) { return osc::Value::float64 (v); }
    osc::Value s (const char* v) { return osc::Value::string (v); }

    const MountTable::WatchedChannel* channel (const std::vector<MountTable::WatchedChannel>& all, const std::string& key)
    {
        for (const auto& c : all)
            if (c.key == key)
                return &c;
        return nullptr;
    }

    bool about (const std::optional<double>& v, double wanted)
    {
        return v.has_value() && *v > wanted - 1e-9 && *v < wanted + 1e-9;
    }
}

TEST_CASE ("watch: a map's thresholds, channels and roles are read; what is not a role is said")
{
    const auto parsed = json::parse (R"({
        "THRESHOLDS": { "BATTERY_PERCENT": 40, "RF_DBM": -80 },
        "CHANNELS": [ { "KEY": "1", "ROLES": { "batteryBars": { "PATH": "/1/B", "MAX": 5, "UNKNOWN": [255] },
                                                "rf": [ { "PATH": "/1/R/1" }, { "PATH": "/1/R/2" } ],
                                                "colour": { "PATH": "/1/C" },
                                                "packMute": { "PATH": "/1/M", "WHEN": ["MUTE", 1] } } },
                      { "KEY": "1", "ROLES": {} },
                      { "ROLES": {} } ]
    })");
    REQUIRE (parsed.value);

    std::vector<std::string> warnings;
    const auto map = watch::parse (*parsed.value, warnings);

    CHECK (about (map.thresholds.batteryPercent, 40.0));
    CHECK (about (map.thresholds.batteryMinutes, 120.0));   // the author's default kept
    CHECK (about (map.thresholds.rfDbm, -80.0));
    CHECK (about (map.thresholds.silentSeconds, 5.0));

    REQUIRE (map.channels.size() == 1);
    const auto& roles = map.channels[0].roles;
    REQUIRE (roles.batteryBars);
    CHECK (about (roles.batteryBars->max, 5.0));
    CHECK (roles.rf.size() == 2);
    REQUIRE (roles.packMute);
    CHECK (roles.packMute->when.size() == 2);

    //  A role Go.dot does not read, a key named twice, a channel with no key: each said, none guessed.
    CHECK (warnings.size() == 3);
}

TEST_CASE ("watch: hours and minutes are read, and a time not told is nothing")
{
    CHECK (about (watch::hoursAndMinutes ("1:05"), 65.0));
    CHECK (about (watch::hoursAndMinutes ("0:40"), 40.0));
    CHECK (! watch::hoursAndMinutes ("-:--"));
    CHECK (! watch::hoursAndMinutes (""));
    CHECK (! watch::hoursAndMinutes ("12"));
}

TEST_CASE ("watch: an Axient Digital channel - battery, four antennas, the pack, interference")
{
    MountTable table;
    REQUIRE (table.load (receiverAt ("SHURE001", "/shure1", "shure-axient-digital"),
                         presetText ("shure-axient-digital")).ok);

    REQUIRE (table.watchingMounts() == std::vector<std::string> { "SHURE001" });
    REQUIRE (table.watchOf ("SHURE001") != nullptr);

    const auto before = table.watchRevision();
    table.noteObservation ("/shure1/1/CHAN_NAME", { s ("Lead") }, 10, -1);
    table.noteObservation ("/shure1/1/TX_BATT_CHARGE_PERCENT", { i (80) }, 11, -1);
    table.noteObservation ("/shure1/1/TX_BATT_MINS", { i (65534) }, 11, -1);   // still calculating
    table.noteObservation ("/shure1/1/TX_BATT_BARS", { i (4) }, 11, -1);
    table.noteObservation ("/shure1/1/TX_MODEL", { s ("AD2") }, 11, -1);
    table.noteObservation ("/shure1/1/INTERFERENCE_STATUS", { s ("DETECTED") }, 12, -1);
    table.noteObservation ("/shure1/1/RSSI/1", { i (-62) }, 13, -1);
    table.noteObservation ("/shure1/1/RSSI/3", { i (-90) }, 13, -1);
    table.noteObservation ("/shure1/1/AUDIO_MUTE", { osc::Value::boolean (true) }, 13, -1);
    table.noteObservation ("/shure1/1/TX_MUTE_MODE_STATUS", { s ("ON") }, 13, -1);
    CHECK (table.watchRevision() > before);

    const auto readings = table.watchReadings ("SHURE001");
    REQUIRE (readings.size() == 4);
    const auto* one = channel (readings, "1");
    REQUIRE (one != nullptr);
    const auto& r = one->reading;

    CHECK (r.name == std::optional<std::string> ("Lead"));
    CHECK (about (r.batteryPercent, 80.0));
    CHECK (! r.batteryMinutes);   // 65534 is the receiver not knowing yet, never a number of minutes
    CHECK (about (r.batteryBars, 4.0));
    CHECK (about (r.batteryBarsMax, 5.0));
    CHECK (r.noPack == std::optional<bool> (false));
    CHECK (r.interference == std::optional<bool> (true));
    REQUIRE (r.rf.size() == 4);
    CHECK (about (r.rf[0], -62.0));
    CHECK (! r.rf[1]);
    CHECK (about (r.rf[2], -90.0));
    CHECK (r.heardTick == 13);

    //  Two mutes: the receiver's output, which an unmute writes where it is, and the pack's switch.
    CHECK (r.rxMute == std::optional<bool> (true));
    CHECK (r.rxMuteAddress == "/shure1/1/AUDIO_MUTE");
    CHECK (r.packMute == std::optional<bool> (false));

    //  The pack gone: the receiver says UNKNOWN for its model and 255 for its battery.
    table.noteObservation ("/shure1/1/TX_MODEL", { s ("UNKNOWN") }, 20, -1);
    table.noteObservation ("/shure1/1/TX_BATT_BARS", { i (255) }, 20, -1);
    const auto later = table.watchReadings ("SHURE001");
    const auto& gone = channel (later, "1")->reading;
    CHECK (gone.noPack == std::optional<bool> (true));
    CHECK (! gone.batteryBars);

    //  A channel never heard is all empty, and heard on no tick.
    const auto& four = channel (readings, "4")->reading;
    CHECK (! four.batteryPercent);
    CHECK (! four.noPack);
    CHECK (four.heardTick == -1);
}

TEST_CASE ("watch: what no watch map reads leaves the revision alone; a device heard moves it")
{
    MountTable table;
    REQUIRE (table.load (receiverAt ("SHURE001", "/shure1", "shure-ulxd"), presetText ("shure-ulxd")).ok);

    const auto before = table.watchRevision();
    table.noteObservation ("/shure1/1/FREQUENCY", { i (578350) }, 5, -1);
    CHECK (table.watchRevision() == before);

    table.noteObservation ("/shure1/2/BATT_BARS", { i (2) }, 5, -1);
    CHECK (table.watchRevision() > before);

    const auto quiet = table.watchRevision();
    CHECK (table.lastHeardTickOf ("SHURE001") == -1);
    table.noteHeard ("SHURE001", "/shure1/1/FREQUENCY", 7);
    CHECK (table.lastHeardTickOf ("SHURE001") == 7);
    CHECK (table.watchRevision() > quiet);
}

TEST_CASE ("watch: a Digital 6000 - both channels' meters in one list, a battery in words and h:mm")
{
    MountTable table;
    REQUIRE (table.load (receiverAt ("D6K00001", "/em", "sennheiser-d6000"), presetText ("sennheiser-d6000")).ok);

    //  Channel 1's nine, then channel 2's: RF1, RF1 peak, RF2, RF2 peak, div, div, LQI, AF, AF peak.
    osc::Values mm;
    for (int v : { 165, 170, 135, 140, 1, 0, 255, 201, 210, 255, 255, 255, 255, 0, 0, 0, 0, 0 })
        mm.push_back (i (v));
    table.noteObservation ("/em/mm", mm, 3, -1);
    table.noteObservation ("/em/rx1/skx/battery", { s ("30%"), s ("1:05") }, 3, -1);
    table.noteObservation ("/em/rx2/skx/battery", { s ("low"), s ("-:--") }, 3, -1);
    table.noteObservation ("/em/rx2/active_warnings", { s ("LowSignal"), s ("NoLink") }, 3, -1);
    table.noteObservation ("/em/rx1/active_warnings", { s ("LowBattery") }, 3, -1);

    const auto readings = table.watchReadings ("D6K00001");
    REQUIRE (readings.size() == 2);
    const auto& one = channel (readings, "1")->reading;
    const auto& two = channel (readings, "2")->reading;

    REQUIRE (one.rf.size() == 2);
    CHECK (about (one.rf[0], -45.0));    // (165 - 255) / 2
    CHECK (about (one.rf[1], -60.0));    // (135 - 255) / 2
    CHECK (about (one.audio, -27.0));    // (201 + 1) / 2 - 128
    CHECK (about (one.batteryPercent, 30.0));
    CHECK (about (one.batteryMinutes, 65.0));
    CHECK (one.batteryLow == std::optional<bool> (true));
    CHECK (one.noPack == std::optional<bool> (false));

    CHECK (about (two.rf[0], 0.0));
    CHECK (about (two.batteryPercent, 10.0));
    CHECK (! two.batteryMinutes);
    CHECK (two.noPack == std::optional<bool> (true));
}

TEST_CASE ("watch: a Spectera's packs are whatever it has spoken of, each by its mtUid")
{
    MountTable table;
    auto declaration = receiverAt ("SPEC0001", "/spectera", "sennheiser-spectera");
    declaration.port = 443;
    REQUIRE (table.load (declaration, presetText ("sennheiser-spectera")).ok);

    const auto before = table.watchRevision();
    table.noteObservation ("/spectera/api/mts/paired/all/7/name", { s ("Lead Vox") }, 4, -1);
    table.noteObservation ("/spectera/api/mts/paired/all/7/batteryFillLevel", { i (64) }, 4, -1);
    table.noteObservation ("/spectera/api/mts/paired/all/7/rssi", { d (-58.5) }, 5, -1);
    table.noteObservation ("/spectera/api/mts/paired/all/7/state", { s ("Connected") }, 5, -1);
    table.noteObservation ("/spectera/api/mts/paired/all/70/state", { s ("Disconnected") }, 6, -1);
    CHECK (table.watchRevision() > before);

    const auto readings = table.watchReadings ("SPEC0001");
    REQUIRE (readings.size() == 2);
    const auto& seven = channel (readings, "7")->reading;
    CHECK (seven.name == std::optional<std::string> ("Lead Vox"));
    CHECK (about (seven.batteryPercent, 64.0));
    REQUIRE (seven.rf.size() == 1);
    CHECK (about (seven.rf[0], -58.5));
    CHECK (seven.noPack == std::optional<bool> (false));
    CHECK (seven.heardTick == 5);

    CHECK (channel (readings, "70")->reading.noPack == std::optional<bool> (true));
}

TEST_CASE ("watch: an EW-DX over SSC - the pack's absence is its channel's NoLink")
{
    MountTable table;
    auto declaration = receiverAt ("EWDX0001", "/ewdx", "sennheiser-ewdx-ssc");
    declaration.port = 45;
    REQUIRE (table.load (declaration, presetText ("sennheiser-ewdx-ssc")).ok);

    table.noteObservation ("/ewdx/m/rx3/rssi", { d (-71.5) }, 2, -1);
    table.noteObservation ("/ewdx/mates/tx3/battery/gauge", { i (45) }, 2, -1);
    table.noteObservation ("/ewdx/rx3/warnings", { s ("LowSignal") }, 2, -1);

    const auto readings = table.watchReadings ("EWDX0001");
    const auto& three = channel (readings, "3")->reading;
    CHECK (about (three.rf[0], -71.5));
    CHECK (about (three.batteryPercent, 45.0));
    CHECK (three.noPack == std::optional<bool> (false));
}

TEST_CASE ("watch: every role of every shipped radio preset reads a node that preset has")
{
    for (const char* slug : { "shure-axient-digital", "shure-ulxd", "shure-slxd", "sennheiser-ewdx-ssc",
                              "sennheiser-d6000", "sennheiser-ewdx", "sennheiser-spectera" })
    {
        CAPTURE (slug);
        const auto declaration = receiverAt ("R0000001", "/r", slug);
        const auto loaded = readNamespace (declaration, presetText (slug));
        REQUIRE (loaded.ok);
        REQUIRE (! loaded.watch.empty());

        //  Nothing in the map refused.
        for (const auto& warning : loaded.warnings)
            CHECK_MESSAGE (warning.rfind ("WATCH", 0) != 0, warning);

        const auto has = [&loaded] (const std::string& address)
        {
            for (const auto& node : loaded.nodes)
                if (node.address == address)
                    return true;
            return false;
        };

        for (const auto& c : loaded.watch.channels)
        {
            CHECK (! c.roles.empty());
            for (const auto& address : c.roles.addresses (loaded.watchBase))
                CHECK_MESSAGE (has (address), address);
        }

        //  A collection is a part that takes what it does not list.
        if (! loaded.watch.collection.empty())
            CHECK (has (loaded.watchBase + loaded.watch.collection));
    }
}

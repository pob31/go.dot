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
    A RADIO MIC'S TWO HALVES, READ FROM WHAT ITS RECEIVER SAID (namespace draft
    §161, BOW, BOX; RW.1).

    A wireless mic is the pack the performer wears - its battery, whether it is
    on at all - and the receiver channel at the rack: how strong the signal is at
    each antenna, the audio, a mute, interference. Every maker words these apart:
    a Shure AD4 says TX_BATT_CHARGE_PERCENT and RSSI per antenna, a Digital 6000
    packs both channels' meters into eighteen numbers, a Spectera keys each pack
    by the id the base station gave it. A preset's root carries a WATCH map that
    says, per channel, where each of these ROLES is heard and how to read it; this
    file reads the map and, given what was heard, one channel's reading.

    Pure: no table, no tree, no socket. What was heard comes through a lookup, so
    the tests hand it canned observations and the table hands it its own.

    The map's shape, in a preset's GODOT:

        "WATCH": {
          "THRESHOLDS": { "BATTERY_PERCENT": 50, "BATTERY_MINUTES": 120, "RF_DBM": -75, "SILENT_SECONDS": 5 },
          "CHANNELS":   [ { "KEY": "1", "ROLES": { "batteryPercent": { "PATH": "/1/TX_BATT_CHARGE_PERCENT",
                                                                         "UNKNOWN": [255] },
                                                   "rf": [ { "PATH": "/1/RSSI/1" }, { "PATH": "/1/RSSI/2" } ], ... } },
                          ... ],
          "COLLECTION": { "PATH": "/api/mts/paired/all", "ROLES": { "batteryPercent": { "PATH": "batteryFillLevel" } } }
        }

    A PATH under CHANNELS is the device's own, under its root, as IDS and CARRY
    are; under COLLECTION it is inside one element, whose key is the part after
    the collection's path. A role reads argument INDEX (nought by default) of the
    value heard there, takes a word through MAP or `h:mm` through FORMAT, then
    SCALE and OFFSET; a value in UNKNOWN is as if never heard. A flag role -
    noPack, packMute, rxMute, interference, batteryLow - is true when any argument is one of
    its WHEN, or, with no WHEN, when the value is itself true or non-zero.
*/

#include <wfg/engine/osc/OscValue.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wfg::json
{
    class Value;
}

namespace wfg::tree::watch
{
    /** A value a role names - in UNKNOWN or WHEN - as a number or as words. */
    struct Match
    {
        bool isNumber = false;
        double number = 0.0;
        std::string text;

        bool matches (const osc::Value& heard) const;
    };

    struct Role
    {
        std::string path;
        int index = 0;
        double scale = 1.0;
        double offset = 0.0;
        std::vector<std::pair<std::string, double>> words;   // MAP
        bool hoursMinutes = false;                           // FORMAT "h:mm"
        std::vector<Match> unknown;
        std::vector<Match> when;
        double max = 0.0;                                    // MAX: a battery's full count of bars
    };

    /** The roles a channel is read by; any may be missing. */
    struct Roles
    {
        std::optional<Role> name;
        std::optional<Role> batteryPercent;
        std::optional<Role> batteryMinutes;
        std::optional<Role> batteryBars;
        std::optional<Role> batteryLow;
        std::optional<Role> audio;
        std::optional<Role> packMute;   // the performer's switch, on the pack
        std::optional<Role> rxMute;     // the receiver's audio output, which Go.dot can also set
        std::optional<Role> interference;
        std::optional<Role> noPack;
        std::vector<Role> rf;   // one per antenna, in the receiver's order

        bool empty() const noexcept;

        /** Every address a role reads, under `base`: what the table watches for. */
        std::vector<std::string> addresses (const std::string& base) const;
    };

    /*  WHEN A MIC IS WELL, LOW OR GONE (BOT): the preset's, and a show may set
        its own per device. Defaults are the author's (2026-12-02). */
    struct Thresholds
    {
        double batteryPercent = 50.0;
        double batteryMinutes = 120.0;
        double rfDbm = -75.0;
        double silentSeconds = 5.0;
    };

    struct Channel
    {
        std::string key;
        Roles roles;
    };

    struct Map
    {
        Thresholds thresholds;
        std::vector<Channel> channels;
        std::string collection;   // a collection's path, under the device's root; empty when none
        Roles element;            // its roles, inside one element

        bool empty() const noexcept { return channels.empty() && collection.empty(); }
    };

    /*  The map from a preset's GODOT.WATCH. What it cannot read it leaves out and
        says why in `warnings`: a preset is the engine's to trust, never to guess. */
    Map parse (const json::Value& watch, std::vector<std::string>& warnings);

    /*  ONE CHANNEL AS IT WAS LAST HEARD. A role never heard, or heard as one of
        its unknowns, is empty - never nought, which would read as a flat battery. */
    struct Reading
    {
        std::optional<std::string> name;
        std::optional<double> batteryPercent;
        std::optional<double> batteryMinutes;
        std::optional<double> batteryBars;
        double batteryBarsMax = 0.0;
        std::optional<bool> batteryLow;
        std::optional<double> audio;
        std::optional<bool> packMute;
        std::optional<bool> rxMute;

        /** Where the receiver's output mute is, under the device's prefix: what an unmute writes. Empty when none. */
        std::string rxMuteAddress;
        std::optional<bool> interference;
        std::optional<bool> noPack;
        std::vector<std::optional<double>> rf;

        /** The newest tick any of its roles was heard on; -1 when none was. */
        std::int64_t heardTick = -1;
    };

    /*  Exact, and said without `==` on a double (-Wfloat-equal): what the
        table compares to tell a reading that moved from one that did not. */
    bool same (const Reading& a, const Reading& b) noexcept;
    bool same (const Thresholds& a, const Thresholds& b) noexcept;

    /** What was heard at an address, and on which tick; nullptr and -1 when nothing was. */
    using Lookup = std::function<std::pair<const osc::Values*, std::int64_t> (const std::string& address)>;

    /** A channel's reading: each role's PATH under `base` (the device's prefix, or one element's). */
    Reading read (const Roles& roles, const std::string& base, const Lookup& heard);

    /** "1:05" as 65 minutes; nullopt for "-:--" and anything not hours and minutes. */
    std::optional<double> hoursAndMinutes (const std::string& text);
}

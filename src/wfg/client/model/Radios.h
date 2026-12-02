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
    RADIO MICS, WATCHED (namespace draft §161, BOR-BOY; RW.4): which mics the
    show is watching now, and whether each is well.

    A WIRELESS MIC IS TWO HALVES: the pack the performer wears - its battery,
    whether it is on at all - and the receiver channel at the rack - how strong
    the signal arrives. The engine publishes what each receiver last said under
    /godot/watch (RW.2); this reads it, and the runs, and says:

    - WHICH ARE WATCHED. A radio cue's mic is watched while its run is live -
      from its GO until it is stopped, and always from the persistent section -
      and "a little in advance" (the author, 2026-12-02): while the cue is a
      list's standby, or a run the anticipation window is preparing.

    - HOW EACH IS, in three levels, each with its own word and shape as well as
      colour (§4.8): OK; LOW - the battery under half (or under two hours left),
      the best antenna under -75 dBm, interference, a mute (the author,
      2026-12-02: "MUTE should be a warning in orange"); and gone - NO PACK when the
      receiver says none is there or never said anything of the channel, NO RX
      when the receiver itself is out of reach or has gone quiet. The numbers are
      the device's thresholds, its preset's (the author's defaults).

    Pure: a snapshot in, values out. The panel, the strip, the row marks and the
    problems all read this, so they cannot disagree.
*/

#include <wfg/client/model/Icons.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace wfg::tree { class TreeSnapshot; }

namespace wfg::client::model
{
    enum class RadioLevel { ok, low, gone };

    /** Why a mic is on the watch list - said on its tile (words owed to the author). */
    enum class WatchWhy { running, persistent, ahead };

    struct RadioThresholds
    {
        double batteryPercent = 50.0;
        double batteryMinutes = 120.0;
        double rfDbm = -75.0;
        double silentSeconds = 5.0;
    };

    /** A receiver with a watch map, as published at /godot/watch/<id>/ and /godot/mount/<id>/. */
    struct RadioDevice
    {
        std::string id;
        std::string name;        // what the show calls it; its id when it has no name
        RadioThresholds thresholds;
        std::int64_t heardTick = -1;
        std::string problem;     // why it cannot be reached, in a sentence; empty while it can
    };

    /** One channel or pack as last heard. Every role is empty until the receiver says it. */
    struct RadioChannel
    {
        std::string key;
        std::optional<std::string> name;
        std::optional<bool> packOn;
        std::optional<double> batteryPercent;
        std::optional<double> batteryMinutes;
        std::optional<double> batteryBars;
        double batteryBarsMax = 0.0;
        std::optional<bool> batteryLow;
        std::optional<double> audio;
        std::optional<bool> packMute;     // the performer's switch
        std::optional<bool> rxMute;       // the receiver's output
        std::string rxMuteAddress;        // where an unmute writes; empty when the receiver has none
        std::optional<bool> interference;
        std::vector<std::optional<double>> rf;   // dBm per antenna
        std::int64_t heardTick = -1;

        /** The strongest antenna heard, or nothing. */
        std::optional<double> bestRf() const;
    };

    struct WatchedRadio
    {
        std::string cueId;
        std::string mount;
        std::string channel;
        WatchWhy why = WatchWhy::running;
    };

    struct RadioStatus
    {
        RadioLevel level = RadioLevel::gone;
        std::string word;                    // OK, LOW, NO PACK, NO RX
        std::vector<std::string> reasons;    // whole sentences, the worst first
    };

    /** Each receiver with a watch map, in id order. */
    std::vector<RadioDevice> readRadioDevices (const tree::TreeSnapshot& snapshot);

    /** One channel of a receiver, or nothing when the receiver publishes no such channel. */
    std::optional<RadioChannel> readRadioChannel (const tree::TreeSnapshot& snapshot, const std::string& mount,
                                                  const std::string& channel);

    /** A receiver's channels as published, in the engine's order. */
    std::vector<RadioChannel> readRadioChannels (const tree::TreeSnapshot& snapshot, const std::string& mount);

    /*  THE MICS WATCHED NOW: each radio cue once, with why - a live run first
        (persistent when the section asserted it), else ahead (a standby, a run
        being prepared). In the runs' order, then the lists'. A radio cue naming
        no device or channel is left out: it watches nothing. */
    std::vector<WatchedRadio> watchedRadios (const tree::TreeSnapshot& snapshot);

    /*  HOW A MIC IS (BOT): from its receiver and channel as last heard, at the
        snapshot's tick. A null device is a receiver the show does not have, or
        one with no watch map; a null channel, one it publishes nothing for. */
    RadioStatus radioStatus (const RadioDevice* device, const RadioChannel* channel, std::int64_t nowTick);

    //==========================================================================
    /*  ONE TILE'S WORTH: what the panel and the strip draw for a watched mic. */
    struct RadioTile
    {
        WatchedRadio watched;
        std::string number;            // the cue's number
        std::string name;              // the cue's name, or the channel's, or the device and channel
        std::string device;            // the receiver's name and the channel: "Shure rack 2"
        RadioStatus status;
        std::optional<RadioChannel> channel;
        RadioThresholds thresholds;    // its receiver's, for a bar drawn against them
    };

    /*  EVERY WATCHED MIC AS A TILE: the persistent section's first, then the
        rest in the order watchedRadios gives them. */
    std::vector<RadioTile> radioTiles (const tree::TreeSnapshot& snapshot);

    /** The worst level among them; ok when there are none. */
    RadioLevel worstOf (const std::vector<RadioTile>& tiles);

    /*  EACH WATCHED RADIO CUE'S ROW MARK (BOY): its shape - a tick, a battery
        with one bar, a pack struck through - its word, its reasons for the
        tooltip and its tone, by cue. A radio cue not watched has none: a
        scene that is over says nothing about a pack nobody wears now. Laid over
        the readiness cell, which a radio cue has no other use for. */
    std::map<std::string, Mark> radioMarks (const std::vector<RadioTile>& tiles);

    /** The shape of a level: radioOk, radioLow, radioGone. */
    Icon iconForLevel (RadioLevel level);

    //==========================================================================
    /*  NUMBERS AS A TILE SAYS THEM, whole and in no locale's spelling. */
    std::string batteryText (const RadioChannel& channel);   // "64 %  1 h 10", "3/5 bars", "—"
    std::string rfText (const std::optional<double>& dbm);   // "-62 dBm", "—"
    std::string minutesText (double minutes);                // "1 h 10", "45 min"
    std::string whyText (WatchWhy why);                      // "running", "persistent", "ahead"
}

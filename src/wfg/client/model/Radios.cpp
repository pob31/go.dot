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

#include <wfg/client/model/Radios.h>

#include <wfg/client/model/Text.h>
#include <wfg/engine/clock/TickClock.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <cmath>
#include <set>

namespace wfg::client::model
{
    namespace
    {
        //  The engine's tick, as the transport's Doh! window counts it.
        constexpr double ticksPerSecond = static_cast<double> (TickClock::rateHz);

        const tree::Node* nodeAt (const tree::TreeSnapshot& snapshot, const std::string& address)
        {
            return snapshot.find (address);
        }

        std::optional<double> numberAt (const tree::TreeSnapshot& snapshot, const std::string& address)
        {
            const auto* node = nodeAt (snapshot, address);
            if (node == nullptr)
                return std::nullopt;

            const auto value = node->soleValue();
            if (! value || ! value->isNumber())
                return std::nullopt;

            return value->asDouble();
        }

        std::int64_t tickAt (const tree::TreeSnapshot& snapshot, const std::string& address)
        {
            const auto number = numberAt (snapshot, address);
            return number ? static_cast<std::int64_t> (std::llround (*number)) : -1;
        }

        std::optional<bool> flagAt (const tree::TreeSnapshot& snapshot, const std::string& address)
        {
            switch (flag (snapshot, address))
            {
                case Flag::yes:    return true;
                case Flag::no:     return false;
                case Flag::unsaid: return std::nullopt;
            }
            return std::nullopt;
        }

        std::string whole (double value)
        {
            return std::to_string (static_cast<long long> (std::llround (value)));
        }

        int severity (RadioLevel level)
        {
            switch (level)
            {
                case RadioLevel::ok:   return 0;
                case RadioLevel::low:  return 1;
                case RadioLevel::gone: return 2;
            }
            return 2;
        }

        //  The cue's list, and whether a persistent section holds it, walking up its parents.
        bool inPersistentSection (const tree::TreeSnapshot& snapshot, const std::string& cueId)
        {
            std::string at = text (snapshot, "/godot/cue/" + cueId + "/parent");
            for (int depth = 0; depth < 64 && ! at.empty(); ++depth)
            {
                for (const auto& list : words (text (snapshot, "/godot/list/order")))
                    if (text (snapshot, "/godot/list/" + list + "/persistent") == at)
                        return true;

                at = text (snapshot, "/godot/cue/" + at + "/parent");
            }
            return false;
        }
    }

    std::optional<double> RadioChannel::bestRf() const
    {
        std::optional<double> best;
        for (const auto& antenna : rf)
            if (antenna && (! best || *antenna > *best))
                best = antenna;
        return best;
    }

    std::vector<RadioDevice> readRadioDevices (const tree::TreeSnapshot& snapshot)
    {
        std::vector<RadioDevice> out;
        std::set<std::string> seen;

        for (const auto* node : snapshot.under ("/godot/watch/"))
        {
            const std::string_view rest = std::string_view (node->address).substr (std::string_view ("/godot/watch/").size());
            const auto slash = rest.find ('/');
            if (slash == std::string_view::npos)
                continue;

            const std::string id { rest.substr (0, slash) };
            if (! seen.insert (id).second)
                continue;

            const auto base = "/godot/watch/" + id + "/";
            RadioDevice device;
            device.id = id;
            device.name = text (snapshot, "/godot/mount/" + id + "/name");
            if (device.name.empty())
                device.name = id;
            device.heardTick = tickAt (snapshot, base + "heardTick");

            if (const auto v = numberAt (snapshot, base + "battery")) device.thresholds.batteryPercent = *v;
            if (const auto v = numberAt (snapshot, base + "minutes")) device.thresholds.batteryMinutes = *v;
            if (const auto v = numberAt (snapshot, base + "rf"))      device.thresholds.rfDbm = *v;
            if (const auto v = numberAt (snapshot, base + "silent"))  device.thresholds.silentSeconds = *v;

            const auto mount = "/godot/mount/" + id + "/";
            device.problem = text (snapshot, mount + "problem");
            if (device.problem.empty() && text (snapshot, mount + "link") == "retrying")
            {
                device.problem = text (snapshot, mount + "linkProblem");
                if (device.problem.empty())
                    device.problem = "the connection is being tried again";
            }

            out.push_back (std::move (device));
        }

        return out;
    }

    std::optional<RadioChannel> readRadioChannel (const tree::TreeSnapshot& snapshot, const std::string& mount,
                                                  const std::string& channel)
    {
        const auto base = "/godot/watch/" + mount + "/channel/" + channel + "/";
        const auto* heard = nodeAt (snapshot, base + "heardTick");
        if (heard == nullptr)
            return std::nullopt;

        RadioChannel out;
        out.key = channel;
        out.heardTick = tickAt (snapshot, base + "heardTick");

        if (const auto* name = nodeAt (snapshot, base + "name"))
            out.name = text (name);
        if (const auto* pack = nodeAt (snapshot, base + "pack"))
            out.packOn = text (pack) == "on";

        out.batteryPercent = numberAt (snapshot, base + "batteryPercent");
        out.batteryMinutes = numberAt (snapshot, base + "batteryMinutes");
        out.batteryBars = numberAt (snapshot, base + "batteryBars");
        if (const auto most = numberAt (snapshot, base + "batteryBarsMax"))
            out.batteryBarsMax = *most;
        out.batteryLow = flagAt (snapshot, base + "batteryLow");
        out.audio = numberAt (snapshot, base + "audio");
        out.packMute = flagAt (snapshot, base + "packMute");
        out.rxMute = flagAt (snapshot, base + "rxMute");
        out.rxMuteAddress = text (snapshot, base + "rxMuteAddress");
        out.interference = flagAt (snapshot, base + "interference");

        if (const auto* rf = nodeAt (snapshot, base + "rf"))
            for (const auto& value : rf->values)
                out.rf.push_back (value.isNumber() ? std::optional<double> (value.asDouble()) : std::nullopt);

        return out;
    }

    std::vector<RadioChannel> readRadioChannels (const tree::TreeSnapshot& snapshot, const std::string& mount)
    {
        std::vector<RadioChannel> out;
        const auto prefix = "/godot/watch/" + mount + "/channel/";
        std::set<std::string> seen;

        for (const auto* node : snapshot.under (prefix))
        {
            const std::string_view rest = std::string_view (node->address).substr (prefix.size());
            const auto slash = rest.find ('/');
            if (slash == std::string_view::npos)
                continue;

            const std::string key { rest.substr (0, slash) };
            if (seen.insert (key).second)
                if (auto channel = readRadioChannel (snapshot, mount, key))
                    out.push_back (std::move (*channel));
        }

        return out;
    }

    std::vector<WatchedRadio> watchedRadios (const tree::TreeSnapshot& snapshot)
    {
        std::vector<WatchedRadio> out;
        std::set<std::string> taken;

        const auto add = [&] (const std::string& cueId, WatchWhy why)
        {
            if (cueId.empty() || taken.count (cueId) != 0)
                return;

            const auto base = "/godot/cue/" + cueId + "/";
            if (text (snapshot, base + "kind") != "radio")
                return;

            WatchedRadio watched { cueId, text (snapshot, base + "device"), text (snapshot, base + "channel"), why };
            if (watched.mount.empty() || watched.channel.empty())
                return;

            taken.insert (cueId);
            out.push_back (std::move (watched));
        };

        //  Live runs first: from the GO until it is stopped.
        std::vector<std::string> preparing;
        for (const auto& run : words (text (snapshot, "/godot/run/order")))
        {
            const auto base = "/godot/run/" + run + "/";
            if (text (snapshot, base + "kind") != "radio")
                continue;

            const auto state = text (snapshot, base + "state");
            const auto cueId = text (snapshot, base + "cue");

            if (state == "playing" || state == "waiting" || state == "armed")
                add (cueId, flag (snapshot, base + "asserted") == Flag::yes || inPersistentSection (snapshot, cueId)
                                ? WatchWhy::persistent : WatchWhy::running);
            else if (state == "preparing")
                preparing.push_back (cueId);
        }

        //  A little in advance: what the anticipation window is making ready, then each list's standby.
        for (const auto& cueId : preparing)
            add (cueId, WatchWhy::ahead);

        for (const auto& list : words (text (snapshot, "/godot/list/order")))
            add (text (snapshot, "/godot/list/" + list + "/standby"), WatchWhy::ahead);

        return out;
    }

    RadioStatus radioStatus (const RadioDevice* device, const RadioChannel* channel, std::int64_t nowTick)
    {
        RadioStatus out;

        //  THE RECEIVER FIRST: a mic on a receiver out of reach is gone, whatever it said last.
        if (device == nullptr)
        {
            out.level = RadioLevel::gone;
            out.word = "NO RX";
            out.reasons.push_back ("This receiver is not one Go.dot watches: no such device, or its preset has no watch map.");
            return out;
        }

        if (! device->problem.empty())
        {
            out.level = RadioLevel::gone;
            out.word = "NO RX";
            out.reasons.push_back (device->name + " cannot be reached: " + device->problem + ".");
            return out;
        }

        if (device->heardTick < 0)
        {
            out.level = RadioLevel::gone;
            out.word = "NO RX";
            out.reasons.push_back (device->name + " has said nothing yet. Is its Rx on?");
            return out;
        }

        const auto quiet = static_cast<double> (nowTick - device->heardTick) / ticksPerSecond;
        if (quiet > device->thresholds.silentSeconds)
        {
            out.level = RadioLevel::gone;
            out.word = "NO RX";
            out.reasons.push_back (device->name + " has said nothing for " + whole (quiet) + " s.");
            return out;
        }

        //  THEN THE PACK: none there, or nothing ever said of this channel.
        if (channel == nullptr || channel->heardTick < 0)
        {
            out.level = RadioLevel::gone;
            out.word = "NO PACK";
            out.reasons.push_back (device->name + " has said nothing of this channel.");
            return out;
        }

        if (channel->packOn == std::optional<bool> (false))
        {
            out.level = RadioLevel::gone;
            out.word = "NO PACK";
            out.reasons.push_back ("No pack is heard: switched off, its battery dead, or out of range.");
            return out;
        }

        //  THEN WHAT IS GETTING LOW (BOT): a battery the receiver cannot read is not held against it.
        const auto& t = device->thresholds;

        const auto percentWell = channel->batteryPercent ? std::optional<bool> (*channel->batteryPercent >= t.batteryPercent)
                                                         : std::nullopt;
        const auto minutesWell = channel->batteryMinutes ? std::optional<bool> (*channel->batteryMinutes >= t.batteryMinutes)
                                                         : std::nullopt;
        std::optional<bool> barsWell;
        if (channel->batteryBars && channel->batteryBarsMax > 0.0)
            barsWell = *channel->batteryBars / channel->batteryBarsMax >= 0.5;

        bool batteryLow = false;
        if (percentWell || minutesWell)
            batteryLow = ! (percentWell.value_or (false) || minutesWell.value_or (false));
        else if (barsWell)
            batteryLow = ! *barsWell;

        if (batteryLow)
        {
            std::string said = "Battery";
            if (channel->batteryPercent)
                said += " " + whole (*channel->batteryPercent) + " %";
            if (channel->batteryMinutes)
                said += (channel->batteryPercent ? ", " : " ") + minutesText (*channel->batteryMinutes) + " left";
            if (! channel->batteryPercent && ! channel->batteryMinutes && channel->batteryBars)
                said += " " + whole (*channel->batteryBars) + " of " + whole (channel->batteryBarsMax) + " bars";
            out.reasons.push_back (said + ": under " + whole (t.batteryPercent) + " % and under "
                                   + minutesText (t.batteryMinutes) + ".");
        }
        else if (channel->batteryLow == std::optional<bool> (true))
            out.reasons.push_back ("The receiver says the battery is low.");

        if (const auto best = channel->bestRf(); best && *best < t.rfDbm)
            out.reasons.push_back ("RF " + rfText (best) + " at the best antenna: under " + whole (t.rfDbm) + " dBm.");

        if (channel->interference == std::optional<bool> (true))
            out.reasons.push_back ("The receiver reports interference.");

        //  A MUTE IS A WARNING (the author, 2026-12-02): a pack muted by accident before an entrance.
        if (channel->packMute == std::optional<bool> (true))
            out.reasons.push_back ("The pack is muted: its own switch.");
        if (channel->rxMute == std::optional<bool> (true))
            out.reasons.push_back ("The receiver's output is muted.");

        out.level = out.reasons.empty() ? RadioLevel::ok : RadioLevel::low;
        out.word = out.reasons.empty() ? "OK" : "LOW";
        return out;
    }

    std::vector<RadioTile> radioTiles (const tree::TreeSnapshot& snapshot)
    {
        const auto devices = readRadioDevices (snapshot);
        std::vector<RadioTile> persistent, rest;

        for (const auto& watched : watchedRadios (snapshot))
        {
            RadioTile tile;
            tile.watched = watched;
            tile.channel = readRadioChannel (snapshot, watched.mount, watched.channel);

            const RadioDevice* device = nullptr;
            for (const auto& d : devices)
                if (d.id == watched.mount)
                    device = &d;

            tile.status = radioStatus (device, tile.channel ? &*tile.channel : nullptr, snapshot.tick());
            if (device != nullptr)
                tile.thresholds = device->thresholds;

            const auto base = "/godot/cue/" + watched.cueId + "/";
            tile.number = text (snapshot, base + "number");
            tile.device = (device != nullptr ? device->name : watched.mount) + " " + watched.channel;
            tile.name = text (snapshot, base + "name");
            if (tile.name.empty() && tile.channel && tile.channel->name)
                tile.name = *tile.channel->name;
            if (tile.name.empty())
                tile.name = tile.device;

            (watched.why == WatchWhy::persistent ? persistent : rest).push_back (std::move (tile));
        }

        persistent.insert (persistent.end(), std::make_move_iterator (rest.begin()), std::make_move_iterator (rest.end()));
        return persistent;
    }

    RadioLevel worstOf (const std::vector<RadioTile>& tiles)
    {
        auto worst = RadioLevel::ok;
        for (const auto& tile : tiles)
            if (severity (tile.status.level) > severity (worst))
                worst = tile.status.level;
        return worst;
    }

    Icon iconForLevel (RadioLevel level)
    {
        switch (level)
        {
            case RadioLevel::ok:   return Icon::radioOk;
            case RadioLevel::low:  return Icon::radioLow;
            case RadioLevel::gone: return Icon::radioGone;
        }
        return Icon::radioGone;
    }

    std::map<std::string, Mark> radioMarks (const std::vector<RadioTile>& tiles)
    {
        std::map<std::string, Mark> out;

        for (const auto& tile : tiles)
        {
            std::string meaning = tile.device + ", watched (" + whyText (tile.watched.why) + ")";
            if (tile.status.reasons.empty())
                meaning += ": all well.";
            else
                for (const auto& reason : tile.status.reasons)
                    meaning += "\n" + reason;

            Mark mark { iconForLevel (tile.status.level), tile.status.word, meaning };
            mark.tone = tile.status.level == RadioLevel::ok  ? Mark::Tone::ok
                      : tile.status.level == RadioLevel::low ? Mark::Tone::low
                                                             : Mark::Tone::failed;
            out[tile.watched.cueId] = std::move (mark);
        }

        return out;
    }

    std::string minutesText (double minutes)
    {
        const auto m = std::llround (std::max (0.0, minutes));
        if (m < 60)
            return std::to_string (m) + " min";

        const auto rest = m % 60;
        return std::to_string (m / 60) + " h " + (rest < 10 ? "0" : "") + std::to_string (rest);
    }

    std::string rfText (const std::optional<double>& dbm)
    {
        return dbm ? whole (*dbm) + " dBm" : std::string ("\xe2\x80\x94");
    }

    std::string batteryText (const RadioChannel& channel)
    {
        std::string out;
        if (channel.batteryPercent)
            out = whole (*channel.batteryPercent) + " %";
        if (channel.batteryMinutes)
            out += (out.empty() ? "" : "  ") + minutesText (*channel.batteryMinutes);
        if (out.empty() && channel.batteryBars)
            out = whole (*channel.batteryBars) + "/" + whole (channel.batteryBarsMax) + " bars";
        return out.empty() ? std::string ("\xe2\x80\x94") : out;
    }

    std::string whyText (WatchWhy why)
    {
        switch (why)
        {
            case WatchWhy::running:    return "running";
            case WatchWhy::persistent: return "persistent";
            case WatchWhy::ahead:      return "ahead";
        }
        return {};
    }
}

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

#include <wfg/client/model/Devices.h>

#include <wfg/client/model/Text.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/PresetTable.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <cctype>
#include <cstddef>
#include <map>
#include <string>
#include <algorithm>
#include <string_view>
#include <vector>

namespace wfg::client::model
{
    namespace
    {
        constexpr std::string_view devicePrefix = "/godot/mount/";

        /*  `reading` and not `text`, which is the free function this file also
            calls: GCC's -Wshadow reports a parameter shadowing a global
            declaration, and the repo's convention is to rename the parameter
            rather than the thing it hid. */
        int number (const std::string& reading, int fallback)
        {
            try
            {
                std::size_t used = 0;
                const auto value = std::stoi (reading, &used);
                return used == 0 ? fallback : value;
            }
            catch (...)
            {
                return fallback;
            }
        }

    }

    std::vector<std::string> DeviceRow::prefixes() const
    {
        return tree::prefixesOf (prefix);
    }

    std::string DeviceRow::firstPrefix() const
    {
        const auto roots = prefixes();
        return roots.empty() ? std::string {} : roots.front();
    }

    std::string DeviceRow::dohWord() const
    {
        return doh == "takeBack" ? "Undo(h)" : "Meh";
    }

    std::string DeviceRow::label() const
    {
        return name.empty() ? prefix : name;
    }

    std::vector<DeviceRow> readDevices (const tree::TreeSnapshot& snapshot)
    {
        /*  ONE PASS over the tree, gathering by identifier, the way
            `readOutputs` and `inspect` do: `childrenOf` walks the whole tree
            per call and is banned for it. */
        std::map<std::string, DeviceRow> found;

        for (const auto* node : snapshot.under (devicePrefix))
        {
            if (node->address.rfind (devicePrefix, 0) != 0)
                continue;

            const auto rest = node->address.substr (devicePrefix.size());
            const auto slash = rest.find ('/');

            if (slash == std::string::npos)
                continue;

            const auto id = rest.substr (0, slash);
            const auto name = rest.substr (slash + 1);

            /*  A mount's SLOTS are published under their own owner, not under
                this one, so anything with a second slash here is not a row of
                the device itself and is passed over. */
            if (name.find ('/') != std::string::npos)
                continue;

            auto& row = found[id];
            row.id = id;

            if (name == "name")            row.name = text (node);
            else if (name == "prefix")     row.prefix = text (node);
            else if (name == "host")       row.host = text (node);
            else if (name == "secondHost") row.secondHost = text (node);
            else if (name == "leader")     row.leader = text (node);
            else if (name == "queryPort")  row.queryPort = number (text (node), 0);
            else if (name == "port")       row.port = number (text (node), 0);
            else if (name == "rx")         row.rx = text (node) == "true";
            else if (name == "tx")         row.tx = text (node) == "true";
            else if (name == "bundles")    row.bundles = text (node) == "true";
            else if (name == "perTick")    row.perTick = number (text (node), 20);
            else if (name == "namespace")  row.namespaceFile = text (node);
            else if (name == "sent")       row.sent = number (text (node), 0);
            else if (name == "heard")      row.heard = number (text (node), 0);
            else if (name == "listen")     row.listen = text (node).empty() ? std::string ("off") : text (node);
            else if (name == "problem")    row.problem = text (node);
            else if (name == "transport")  row.transport = text (node).empty() ? std::string ("udp") : text (node);
            else if (name == "serial")     row.serial = text (node);
            else if (name == "framing")    row.framing = text (node).empty() ? std::string ("length") : text (node);
            else if (name == "link")       row.link = text (node).empty() ? std::string ("off") : text (node);
            else if (name == "linkProblem") row.linkProblem = text (node);
            else if (name == "certificate") row.certificate = text (node);
            else if (name == "pin")        row.pin = text (node);
            else if (name == "midiPort")   row.midiPort = text (node);
            else if (name == "midiChannel") row.midiChannel = number (text (node), 1);
            else if (name == "wire")       row.wire = text (node).empty() ? std::string ("osc") : text (node);
            else if (name == "topics")     row.topics = text (node).empty() ? std::string ("#") : text (node);

            /*  FAIL-SAFE, as the engine reads it (PRD §3.32): only the exact
                word takes back; anything else leaves to the operator. */
            else if (name == "doh")        row.doh = text (node) == "takeBack" ? "takeBack" : "leave";
            else if (name == "dohRollback") row.dohRollback = text (node);
            else if (name == "preset")       row.preset = text (node);
            else if (name == "presetUpdate") row.presetUpdate = text (node);
        }

        std::vector<DeviceRow> rows;
        rows.reserve (found.size());

        for (auto& [id, row] : found)
            rows.push_back (std::move (row));

        return rows;
    }

    std::string RemoteRow::address() const
    {
        auto at = origin.rfind ("ws:", 0) == 0 ? origin.substr (3) : origin;
        const auto colon = at.rfind (':');

        if (colon != std::string::npos)
            at = at.substr (0, colon);

        /*  AN IPv4 ADDRESS IN IPv6'S CLOTHES: the server listens on both, so a
            tablet on 192.168.1.20 is `::ffff:192.168.1.20` to it (seen on the
            author's tablet, 2026-10-15). A person reads the four numbers. */
        if (at.rfind ("::ffff:", 0) == 0 && at.find ('.') != std::string::npos)
            at = at.substr (7);

        return at;
    }

    std::vector<RemoteRow> readRemotes (const std::string& text)
    {
        std::vector<RemoteRow> rows;
        std::size_t start = 0;

        while (start <= text.size())
        {
            auto end = text.find ('\n', start);
            if (end == std::string::npos)
                end = text.size();

            const auto line = text.substr (start, end - start);
            const auto first = line.find ('\t');
            const auto second = first == std::string::npos ? std::string::npos : line.find ('\t', first + 1);

            if (second != std::string::npos)
            {
                RemoteRow row { line.substr (0, first), line.substr (first + 1, second - first - 1), line.substr (second + 1) };

                const auto already = std::any_of (rows.begin(), rows.end(),
                                                  [&row] (const RemoteRow& r) { return r.id == row.id; });

                if (! row.id.empty() && ! already)
                    rows.push_back (std::move (row));
            }

            start = end + 1;
        }

        return rows;
    }

    std::vector<PresetRow> readPresets (const tree::TreeSnapshot& snapshot)
    {
        static constexpr const char* presetPrefix = "/godot/preset/";
        std::map<std::string, PresetRow> found;

        for (const auto* node : snapshot.under (presetPrefix))
        {
            if (node->address.rfind (presetPrefix, 0) != 0)
                continue;

            const auto rest = node->address.substr (std::string (presetPrefix).size());
            const auto slash = rest.find ('/');

            if (slash == std::string::npos)
                continue;

            const auto slug = rest.substr (0, slash);
            const auto name = rest.substr (slash + 1);

            if (name.find ('/') != std::string::npos)
                continue;

            auto& row = found[slug];
            row.slug = slug;

            if (name == "vendor")          row.vendor = text (node);
            else if (name == "model")      row.model = text (node);
            else if (name == "version")    row.version = number (text (node), 0);
            else if (name == "transport")  row.transport = text (node).empty() ? std::string ("udp") : text (node);
            else if (name == "wire")       row.wire = text (node).empty() ? std::string ("osc") : text (node);
            else if (name == "framing")    row.framing = text (node).empty() ? std::string ("length") : text (node);
            else if (name == "port")       row.port = number (text (node), 0);
            else if (name == "roots")      row.roots = text (node);
            else if (name == "nodeCount")  row.nodeCount = number (text (node), 0);
            else if (name == "problem")    row.problem = text (node);
            else if (name == "origin")     row.origin = text (node).empty() ? std::string ("shipped") : text (node);
        }

        std::vector<PresetRow> rows;
        rows.reserve (found.size());

        for (auto& [slug, row] : found)
            rows.push_back (std::move (row));

        /*  YOURS FIRST (namespace draft §76), THEN BY VENDOR AND MODEL: the
            chooser draws a heading for yours and one per vendor, and the
            table's own order is by slug, which is nobody's. */
        std::sort (rows.begin(), rows.end(), [] (const PresetRow& a, const PresetRow& b)
                   {
                       if (a.yours() != b.yours()) return a.yours();
                       if (a.vendor != b.vendor) return a.vendor < b.vendor;
                       if (a.model != b.model)   return a.model < b.model;
                       return a.slug < b.slug;
                   });
        return rows;
    }

    std::vector<FoundRow> readFound (const std::string& reading)
    {
        std::vector<FoundRow> rows;
        std::size_t start = 0;

        while (start < reading.size())
        {
            auto end = reading.find ('\n', start);
            if (end == std::string::npos)
                end = reading.size();

            const auto line = reading.substr (start, end - start);
            const auto first = line.find ('\t');
            const auto second = first == std::string::npos ? std::string::npos : line.find ('\t', first + 1);

            if (second != std::string::npos)
            {
                FoundRow row;
                row.name = line.substr (0, first);
                row.host = line.substr (first + 1, second - first - 1);
                row.queryPort = number (line.substr (second + 1), 0);

                if (! row.host.empty() && row.queryPort > 0)
                    rows.push_back (std::move (row));
            }

            start = end + 1;
        }

        return rows;
    }

    Discovery readDiscovery (const tree::TreeSnapshot& snapshot)
    {
        Discovery discovery;
        discovery.found = readFound (text (snapshot, "/godot/network/found"));
        discovery.mode = text (snapshot, "/godot/network/discovery");
        discovery.problem = text (snapshot, "/godot/network/discoveryProblem");

        if (discovery.mode.empty())
            discovery.mode = "off";

        return discovery;
    }

    std::string deviceAt (const FoundRow& server, const std::vector<DeviceRow>& rows)
    {
        for (const auto& row : rows)
            if (row.host == server.host && row.queryPort == server.queryPort && server.queryPort > 0)
                return row.id;

        return {};
    }

    PresetBank readPresetBank (const tree::TreeSnapshot& snapshot)
    {
        PresetBank bank;
        bank.folder = text (snapshot, "/godot/network/presetsFolder");
        bank.problem = text (snapshot, "/godot/network/presetsProblem");
        bank.saved = text (snapshot, "/godot/network/presetsSaved");
        return bank;
    }

    bool canBeSavedAsPreset (const DeviceRow& row)
    {
        return ! row.opaque() && (row.transport == "udp" || row.transport == "tcp" || row.transport == "midi");
    }

    std::string presetNameFor (const DeviceRow& row)
    {
        if (! row.preset.empty())
            return row.preset.substr (0, row.preset.find ('@'));

        return tree::presetSlugFrom (row.name.empty() ? row.prefix : row.name);
    }

    std::string kindWordOf (const DeviceRow& row, const std::vector<PresetRow>& presets)
    {
        /*  A broker is its own kind (namespace draft §67, ANJ): no preset
            makes one, and its addresses are its topics. */
        if (row.transport == "mqtt")
            return "MQTT";

        if (! row.preset.empty())
        {
            const auto slug = row.preset.substr (0, row.preset.find ('@'));

            /*  A PRESET OF YOURS SAYS SO (namespace draft §76, ASC), in the
                word rather than a colour (4.8), and FIRST: the cell cuts a long
                label at its end, and the word is what must survive. */
            for (const auto& preset : presets)
                if (preset.slug == slug)
                    return (preset.yours() ? "Yours: " : "") + preset.label();

            return slug;
        }

        return row.opaque() ? "OSC" : "described";
    }

    std::string deviceOf (const std::string& address, const std::vector<DeviceRow>& rows)
    {
        std::string bestId;
        std::size_t covered = 0;

        for (const auto& row : rows)
        {
            /*  THE ENGINE'S OWN FUNCTION, across every root this device
                declares. The longest match wins, which is what makes nesting
                mean something and what `MountTable::mountOf` now does with the
                same call. */
            const auto length = tree::prefixMatchLength (address, row.prefix);

            if (length > covered)
            {
                covered = length;
                bestId = row.id;
            }
        }

        return bestId;
    }

    std::string retarget (const std::string& address, const std::vector<DeviceRow>& rows,
                          const std::string& deviceId)
    {
        const auto currentId = deviceOf (address, rows);

        /*  AIMING A CUE WHERE IT ALREADY POINTS CHANGES NOTHING, and with one
            root that was too obvious to write down: strip `/desk`, put `/desk`
            back. With several it stops being obvious and starts being wrong -
            a cue on `/digico/snapshots/fire` would come back as
            `/channel/snapshots/fire`, because the rewrite lands on the FIRST
            root and the cue was on the third.

            Two things break without this line. The menu finds the device a cue
            is on by matching a choice against the cue's own address, so the
            entry for its own device would never match and nothing would look
            selected. And re-picking the device already shown would silently
            move the cue to another vocabulary. */
        if (! deviceId.empty() && deviceId == currentId)
            return address;

        /*  What is under the current device's root, which is what the new one
            will carry. An address aimed at nothing is already that. */
        std::string tail = address;

        for (const auto& row : rows)
            if (row.id == currentId)
                tail = address.substr (tree::prefixMatchLength (address, row.prefix));

        /*  AIMED AT NOTHING, deliberately. It leaves an address the engine
            will refuse when the cue fires, and that is the honest inverse of
            putting a prefix on: somebody taking a cue off a device has to be
            able to say so, and `wfg validate` is what says it out loud
            afterwards. Silently keeping the old prefix would be a menu that
            lies about what it did. */
        if (deviceId.empty())
            return tail;

        for (const auto& row : rows)
            if (row.id == deviceId)
                return row.firstPrefix() + tail;

        /*  A device that is not there any more. The address is left exactly as
            it was rather than half rewritten: a menu that cannot find what it
            was asked for should change nothing. */
        return address;
    }

    std::vector<std::pair<std::string, std::string>>
        targetChoices (const std::string& address, const std::vector<DeviceRow>& rows)
    {
        std::vector<std::pair<std::string, std::string>> choices;
        choices.reserve (rows.size() + 1);

        /*  EMPTY IS A CHOICE AND NOT AN ABSENCE, the same rule the output menu
            follows, and first so it is where a hand goes looking for it. */
        choices.push_back ({ retarget (address, rows, {}), "(none)" });

        for (const auto& row : rows)
        {
            if (row.prefixes().empty())
                continue;

            choices.push_back ({ retarget (address, rows, row.id), row.label() });
        }

        return choices;
    }

    std::vector<std::pair<std::string, std::string>> deviceOnSerial (const std::string& deviceId,
                                                                     const std::string& serialId)
    {
        return { { "/godot/serial/" + serialId + "/framing", "slip" },
                 { "/godot/mount/" + deviceId + "/serial", serialId },
                 { "/godot/mount/" + deviceId + "/transport", "serial" } };
    }

    std::vector<std::pair<std::string, std::string>> deviceOnNetwork (const std::string& deviceId)
    {
        return { { "/godot/mount/" + deviceId + "/transport", "udp" } };
    }

    bool waitsForTrust (const DeviceRow& row)
    {
        const auto digits = [] (const std::string& text)
        {
            std::string out;
            for (const char c : text)
                if (std::isxdigit (static_cast<unsigned char> (c)) != 0)
                    out.push_back (static_cast<char> (std::toupper (static_cast<unsigned char> (c))));
            return out;
        };

        return row.transport == "https" && ! row.certificate.empty() && digits (row.certificate) != digits (row.pin);
    }

    std::vector<std::pair<std::string, std::string>> deviceOnTcp (const std::string& deviceId)
    {
        return { { "/godot/mount/" + deviceId + "/transport", "tcp" } };
    }

    std::vector<std::pair<std::string, std::string>> deviceOnMidiPort (const std::string& deviceId,
                                                                       const std::string& portId)
    {
        return { { "/godot/mount/" + deviceId + "/midiPort", portId },
                 { "/godot/mount/" + deviceId + "/wire", "midi" },
                 { "/godot/mount/" + deviceId + "/transport", "midi" } };
    }

    std::vector<std::pair<std::string, std::string>> deviceOnMqtt (const std::string& deviceId, bool onGodotsBroker)
    {
        std::vector<std::pair<std::string, std::string>> writes {
            { "/godot/mount/" + deviceId + "/wire", "mqtt" },
            { "/godot/mount/" + deviceId + "/transport", "mqtt" } };

        if (onGodotsBroker)
            writes.push_back ({ "/godot/mount/" + deviceId + "/host", "" });

        return writes;
    }
}

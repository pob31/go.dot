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

#include <wfg/client/model/Surfaces.h>

#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/cue/ParamLanes.h>
#include <wfg/engine/cue/SendRides.h>
#include <wfg/client/model/Rack.h>

#include <wfg/client/model/Text.h>
#include <wfg/client/model/TimeText.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/surface/DcaColour.h>
#include <wfg/engine/surface/StreamDeckReport.h>
#include <wfg/engine/surface/SurfaceProfile.h>
#include <wfg/engine/tree/Node.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wfg::client::model
{
    namespace
    {
        constexpr std::string_view surfacePrefix = "/godot/surface/";
        constexpr std::string_view slotPrefix = "/godot/slot/";
        constexpr std::string_view dcaPrefix = "/godot/dca/";

        constexpr std::string_view surfaceOrderAddress = "/godot/surface/order";
        constexpr std::string_view surfaceAimAddress = "/godot/surface/aim";
        constexpr std::string_view dcaOrderAddress = "/godot/dca/order";

        /*  THE FIVE PROFILES, and the words a person reads for each. One table
            for the menu and for a surface nobody has named, so the two cannot
            call one box two things. The order is the menu's: the panel first,
            because it is the one that works with nothing plugged in. */
        const std::vector<std::pair<std::string, std::string>>& profiles()
        {
            static const std::vector<std::pair<std::string, std::string>> table
            {
                { "virtual",  "Virtual panel" },
                { "mcu",      "Mackie Control" },
                { "d700",     "Asparion D700" },
                { "midiPads", "Pads" },
                { "streamDeck", "Stream Deck" },
            };

            return table;
        }

        /*  THE NODE'S OWN TYPED VALUE, read rather than parsed back out of
            text: the tree already knows a trim is a double and a count is an
            integer, and a second reading of the same fact is a second place for
            the two to disagree. A node that is absent, or is not the type its
            row declares, answers the fallback - which is the row's own default
            at every call below. */
        double numberOf (const tree::Node* node, double fallback)
        {
            if (node == nullptr)
                return fallback;

            const auto sole = node->soleValue();
            return sole.has_value() && sole->isNumber() ? sole->asDouble() : fallback;
        }

        int integerOf (const tree::Node* node, int fallback)
        {
            if (node == nullptr)
                return fallback;

            const auto sole = node->soleValue();

            if (! sole.has_value() || ! sole->isNumber())
                return fallback;

            return sole->isInt32() ? sole->getInt32() : static_cast<int> (sole->asDouble());
        }

        bool isTrue (const tree::Node* node, bool fallback)
        {
            if (node == nullptr)
                return fallback;

            const auto sole = node->soleValue();
            return sole.has_value() && sole->isBool() ? sole->getBool() : fallback;
        }

        /*  WHERE A NODE SITS UNDER ONE OF THE THREE PREFIXES: the identifier in
            the middle, and the row's own name after it. False for the
            container's own rows - `order` has no identifier in the middle - and
            for anything a level deeper, which belongs to something else. */
        bool splitAddress (const std::string& address, std::string_view prefix,
                           std::string& id, std::string& name)
        {
            if (address.rfind (prefix, 0) != 0)
                return false;

            const auto rest = address.substr (prefix.size());
            const auto slash = rest.find ('/');

            if (slash == std::string::npos)
                return false;

            name = rest.substr (slash + 1);

            if (name.find ('/') != std::string::npos)
                return false;

            id = rest.substr (0, slash);
            return true;
        }

        /*  IN THE ORDER THE SHOW DECLARES THEM, which is document order and the
            order a sampler group fills strips in - and never the identifiers'
            alphabet, which is an accident of what the engine drew. Anything the
            order does not name goes last rather than vanishing: a row nobody
            can see is a row nobody can delete. */
        template <typename Row>
        std::vector<Row> inOrder (std::map<std::string, Row>& found, const std::vector<std::string>& order)
        {
            std::vector<Row> rows;
            rows.reserve (found.size());

            for (const auto& id : order)
            {
                const auto at = found.find (id);

                if (at == found.end())
                    continue;

                rows.push_back (std::move (at->second));
                found.erase (at);
            }

            for (auto& entry : found)
                rows.push_back (std::move (entry.second));

            return rows;
        }
    }

    //==============================================================================
    std::string SurfaceRow::label() const
    {
        if (! name.empty())
            return name;

        for (const auto& choice : profiles())
            if (choice.first == profile)
                return choice.second;

        return profile.empty() ? id : profile;
    }

    std::string SurfaceRow::stateWord() const
    {
        /*  IN WORDS, NEVER COLOUR ALONE (§4.8), and the order is what matters.

            OFF FIRST, because it is the one somebody decided: a surface
            switched off is off whatever its cables are doing, and a row that
            said "connected" over it would be the window hiding a switch the
            operator threw. Then the one question the rest answer - is anything
            talking to it - where a virtual surface always is, being this
            client's own panel, and the engine publishes it so. A problem is the
            ENGINE'S sentence and is never rewritten here: a client inventing
            its own words for a refusal is a second place for them to be wrong. */
        if (! enabled)
            return "off";

        //  Working, with one of its lines away (B44): both are said.
        if (connected && ! problem.empty())
            return "connected, but " + problem;

        if (connected || profile == "virtual" || profile.empty())
            return "connected";

        if (! problem.empty())
            return problem;

        return "not connected";
    }

    std::string StripRow::wordShown() const
    {
        if (word.empty())
            return "free";

        /*  A POOL'S STRIP SAYS WHICH OF ITS CLIPS IT IS PLAYING (namespace
            draft §168): the panel has the room the scribble's seven characters
            do not, so the word stays and the clip follows it. */
        if (pool && ! clip.empty() && (word == "playing" || word == "held"))
            return word + " \xc2\xb7 " + clip;

        return word;
    }

    std::string StripRow::label() const
    {
        /*  NEVER BLANK, AND NEVER CUT HERE. How many characters fit is the
            caller's to know - seven on a scribble strip, more on a panel - and
            an authored short name exists precisely so that nothing has to be
            cut by the machine (PRD §3.16). The em dash is a free strip, which
            is a thing to show rather than an absence. */
        if (role == "dca")
        {
            if (! dcaName.empty())
                return dcaName;

            return dca.empty() ? "—" : dca;
        }

        //  A binding's fader (§162): "BIND" until the window names its binding.
        if (role == "binding")
            return binding.empty() ? "—" : "BIND";

        if (cue.empty())
            return "—";

        if (! cueShortName.empty())
            return cueShortName;

        if (! cueName.empty())
            return cueName;

        return cueNumber.empty() ? cue : cueNumber;
    }

    std::string DcaRow::label() const
    {
        if (! shortName.empty())
            return shortName;

        return name.empty() ? id : name;
    }

    //==============================================================================
    std::vector<SurfaceRow> readSurfaces (const tree::TreeSnapshot& snapshot)
    {
        /*  ONE PASS, gathering by identifier, as `readPorts` and
            `readDevices` do: `childrenOf` walks the whole tree per call and is
            banned for it. */
        std::map<std::string, SurfaceRow> found;
        std::string order;

        for (const auto* node : snapshot.under (surfacePrefix))
        {
            if (node->address == surfaceOrderAddress)
            {
                order = text (node);
                continue;
            }

            std::string id, name;

            if (! splitAddress (node->address, surfacePrefix, id, name))
                continue;

            auto& row = found[id];
            row.id = id;

            if (name == "name")              row.name = text (node);
            else if (name == "profile")      row.profile = text (node);
            else if (name == "ports")        row.ports = words (text (node));
            else if (name == "preset")       row.preset = text (node);
            else if (name == "enabled")      row.enabled = isTrue (node, true);
            else if (name == "strips")       row.strips = integerOf (node, 0);
            else if (name == "connected")    row.connected = isTrue (node, false);
            else if (name == "problem")      row.problem = text (node);
            else if (name == "serial")       row.serial = text (node);
            else if (name == "channel")      row.channel = integerOf (node, 0);
            else if (name == "firstNote")    row.firstNote = integerOf (node, 36);
            else if (name == "device")       row.device = text (node);
            else if (name == "cart")         row.cart = text (node);
            else if (name == "showKeys")     row.showKeys = isTrue (node, false);
            else if (name == "brightness")   row.brightness = integerOf (node, 70);
            else if (name == "model")        row.model = text (node);
            else if (name == "keys")         row.keys = text (node);
        }

        return inOrder (found, words (order));
    }

    namespace
    {
        std::vector<std::string> splitOn (const std::string& text, char separator)
        {
            std::vector<std::string> out;
            std::size_t from = 0;

            for (;;)
            {
                const auto at = text.find (separator, from);
                out.push_back (text.substr (from, at == std::string::npos ? std::string::npos : at - from));

                if (at == std::string::npos)
                    return out;

                from = at + 1;
            }
        }
    }

    std::vector<DeckKeyRow> deckKeysOf (const std::string& keysText)
    {
        std::vector<DeckKeyRow> out;

        if (keysText.empty())
            return out;

        for (const auto& line : splitOn (keysText, '\n'))
        {
            auto fields = splitOn (line, '\t');
            fields.resize (6);

            DeckKeyRow key;
            const auto space = fields[0].find (' ');
            key.action = fields[0].substr (0, space);
            key.cue = space == std::string::npos ? std::string {} : fields[0].substr (space + 1);

            //  A learnt key says its trigger before its cue (§104).
            if (key.action == "learnt")
            {
                const auto between = key.cue.find (' ');
                key.trigger = key.cue.substr (0, between);
                key.cue = between == std::string::npos ? std::string {} : key.cue.substr (between + 1);
            }
            key.top = fields[1];
            key.label = fields[2];
            key.bottom = fields[3];
            key.colour = fields[4];
            key.lit = fields[5] == "lit";
            key.dim = fields[5] == "dim";
            out.push_back (std::move (key));
        }

        return out;
    }

    std::vector<std::pair<std::string, std::string>> deckChoices (const tree::TreeSnapshot& snapshot,
                                                                  const std::string& current)
    {
        std::vector<std::pair<std::string, std::string>> out { { std::string {}, "First free deck" } };
        auto currentListed = current.empty();
        const auto listing = text (snapshot.find ("/godot/engine/streamDecks"));

        for (const auto& line : listing.empty() ? std::vector<std::string> {} : splitOn (listing, '\n'))
        {
            const auto space = line.find (' ');

            if (space == std::string::npos)
                continue;

            const auto word = line.substr (0, space);
            const auto serial = line.substr (space + 1);
            const auto spec = surface::deckSpecFor (std::string_view (word));
            const auto name = spec.has_value() ? std::string (spec->name) : word;

            out.push_back ({ serial, name + " \xc2\xb7 " + serial });
            currentListed = currentListed || serial == current;
        }

        if (! currentListed)
            out.push_back ({ current, current + " (not plugged in)" });

        return out;
    }

    std::vector<std::pair<std::string, std::string>> cartChoices (const tree::TreeSnapshot& snapshot)
    {
        std::vector<std::pair<std::string, std::string>> out { { std::string {}, "The show's first cart" } };

        for (const auto& list : words (text (snapshot.find ("/godot/list/order"))))
        {
            if (text (snapshot.find ("/godot/list/" + list + "/kind")) != "cart")
                continue;

            const auto name = text (snapshot.find ("/godot/list/" + list + "/name"));
            out.push_back ({ list, name.empty() ? list : name });
        }

        return out;
    }

    std::pair<int, int> deckGrid (const std::string& modelWord)
    {
        if (const auto spec = surface::deckSpecFor (std::string_view (modelWord)))
            return { spec->columns, spec->rows };

        return { 5, 3 };
    }

    bool hasMasterDial (const tree::TreeSnapshot& snapshot)
    {
        for (const auto& surface : readSurfaces (snapshot))
            if (surface.enabled && (surface.profile == "d700" || surface.profile == "mcu"))
                return true;

        return false;
    }

    const LaneFaderReading* LaneRecordReading::faderOf (const std::string& key) const
    {
        for (const auto& fader : faders)
            if (fader.key == key)
                return &fader;

        return nullptr;
    }

    std::vector<std::string> LaneRecordReading::armedNames() const
    {
        std::vector<std::string> out;

        for (const auto& fader : faders)
            if (fader.armed)
                out.push_back (fader.name);

        return out;
    }

    std::optional<std::string> laneKeyOfRide (const std::string& target)
    {
        if (target == "/godot/surface/laneRide")
            return std::string ("level");

        //  A mix's under its bus, an aux's under its slot (§177).
        if (const auto ride = cue::sendRideOf (target); ride.has_value() && ride->row == "laneRide")
            return ride->key;

        return std::nullopt;
    }

    LaneRecordReading readLaneRecord (const tree::TreeSnapshot& snapshot)
    {
        LaneRecordReading out;
        out.cue = text (snapshot, "/godot/surface/lane");
        out.flipped = ! out.cue.empty();
        out.recording = out.flipped && isYes (flag (snapshot, "/godot/surface/laneRecording"));

        const auto armed = words (text (snapshot, "/godot/surface/laneRec"));
        const auto isArmed = [&armed] (const std::string& key)
        {
            return std::find (armed.begin(), armed.end(), key) != armed.end();
        };

        /*  THE LANES IN STRIP ORDER (§34, UN): the level, then the show's mixes
            as `/godot/audio/mixes` lists them, then its auxes in the rack's
            order (§177) - each by the name a person reads, and riding the
            number as it is heard. */
        std::map<std::string, std::string> auxNames;
        std::vector<std::string> auxes;

        for (const auto& channel : readRack (snapshot).channels)
            if (channel.aux)
            {
                auxes.push_back (channel.id);
                auxNames[channel.id] = channel.name;
            }

        const auto nameOf = [&snapshot, &auxNames] (const std::string& key)
        {
            if (key == "level")
                return std::string ("Level");

            /*  A send's pan lane (namespace draft 152, BKX), `<mix>/pan`: the
                mix's name and the word. */
            //  An EQ's or dynamics' row, or their RECs (153), by the menus' names.
            if (key == "eq")
                return std::string ("EQ");

            if (key == "dyn")
                return std::string ("Dyn");

            if (const auto* param = cue::paramLaneOf (key))
                return std::string (param->name);

            constexpr std::string_view pan = "/pan";
            const auto isPan = key.size() > pan.size() && key.compare (key.size() - pan.size(), pan.size(), pan) == 0;
            const auto mix = isPan ? key.substr (0, key.size() - pan.size()) : key;
            const auto aux = auxNames.find (mix);
            const auto name = aux != auxNames.end() ? aux->second : text (snapshot, "/godot/bus/" + mix + "/name");

            return (name.empty() ? mix : name) + (isPan ? " pan" : "");
        };

        auto keys = words (text (snapshot, "/godot/audio/mixes"));
        keys.insert (keys.begin(), "level");
        keys.insert (keys.end(), auxes.begin(), auxes.end());

        for (const auto& key : keys)
        {
            LaneFaderReading fader;
            fader.key = key;
            fader.name = nameOf (key);
            fader.armed = out.flipped && isArmed (key);

            const auto aux = auxNames.count (key) != 0;
            const auto address = key == "level" ? std::string ("/godot/surface/laneRide")
                                                : cue::sendLaneRideAddress (key, aux);

            if (key != "level")
                fader.leanAt = cue::sendPanRideAddress (key, aux);

            if (out.flipped)
                if (const auto ride = osc::parseDouble (text (snapshot, address)))
                {
                    fader.hasRide = true;
                    fader.rideDb = *ride;
                }

            //  And the knob's, a send's lean, where the cue sends here with one (152).
            if (out.flipped && key != "level")
                if (const auto lean = osc::parseDouble (text (snapshot, fader.leanAt)))
                {
                    fader.hasLean = true;
                    fader.lean = *lean;
                }

            out.faders.push_back (std::move (fader));
        }

        //  The EQ's and the dynamics' RECs, and the knobs' rides (153).
        for (const auto* family : { "eq", "dyn" })
        {
            LaneFaderReading fader;
            fader.key = family;
            fader.name = nameOf (family);
            fader.armed = out.flipped && isArmed (family);
            out.faders.push_back (std::move (fader));
        }

        out.shown = out.flipped ? text (snapshot, "/godot/surface/laneShown") : std::string {};

        if (out.flipped)
            for (const auto& lane : cue::paramLanes)
                if (const auto value = osc::parseDouble (text (snapshot, cue::paramRideAddress (lane.row))))
                    out.paramRides[std::string (lane.row)] = *value;

        /*  "<tick> <cue> <how> [<points> <from> <to> [<lane>...]]", the
            engine's spelling: numbers as the log writes them, a full stop in
            every locale, and the lanes by key, named here. */
        if (const auto fields = words (text (snapshot, "/godot/surface/lanePass")); fields.size() >= 3)
        {
            const auto tick = osc::parseDouble (fields[0]);

            if (tick.has_value())
            {
                out.pass.tick = static_cast<std::int64_t> (*tick);
                out.pass.cue = fields[1];
                out.pass.how = fields[2];

                if (fields.size() >= 6)
                {
                    const auto points = osc::parseDouble (fields[3]);
                    const auto from = osc::parseDouble (fields[4]);
                    const auto to = osc::parseDouble (fields[5]);

                    if (points.has_value() && from.has_value() && to.has_value())
                    {
                        out.pass.points = static_cast<int> (*points);
                        out.pass.from = *from;
                        out.pass.to = *to;
                        out.pass.spans = true;
                    }

                    for (std::size_t at = 6; at < fields.size(); ++at)
                    {
                        out.pass.lanes.push_back (nameOf (fields[at]));
                        out.pass.keys.push_back (fields[at]);
                    }
                }
            }
        }

        return out;
    }

    namespace
    {
        /*  A SECOND TO THE TENTH, as the waveform's ruler writes it - 12.0, or
            2:32.8 once there are minutes - in whole numbers, so no locale has
            a say in the decimal point. */
        std::string tenthsText (double seconds)
        {
            //  In the show's format (§151, BKM): `0:12.0` from nought.
            if (clockShown())
                return clockTime (std::max (0.0, seconds), 1);

            const auto tenths = static_cast<long long> (std::llround (std::max (0.0, seconds) * 10.0));
            const auto whole = tenths / 10;
            const auto tenth = std::to_string (tenths % 10);

            if (whole < 60)
                return std::to_string (whole) + "." + tenth;

            const auto rest = whole % 60;

            return std::to_string (whole / 60) + ":" + (rest < 10 ? "0" : "")
                     + std::to_string (rest) + "." + tenth;
        }
    }

    std::string lanePassWords (const LanePass& pass)
    {
        if (pass.tick < 0 || pass.how.empty())
            return {};

        const std::string name = laneRecorderName;

        if (pass.how == "kept")
        {
            if (! pass.spans)
                return name + ": written";

            const auto minutes = std::llround (std::max (0.0, pass.to) * 10.0) >= 600;
            const auto span = tenthsText (pass.from) + "\xe2\x80\x93" + tenthsText (pass.to)
                                + (minutes ? "" : " s");

            /*  AND WHICH LANES (§34): "Autom.: Level, Face - 7 points, …". */
            std::string lanes;

            for (const auto& lane : pass.lanes)
                lanes += (lanes.empty() ? "" : ", ") + lane;

            return name + ": " + (lanes.empty() ? std::string {} : lanes + " - ")
                     + std::to_string (pass.points) + (pass.points == 1 ? " point, " : " points, ") + span;
        }

        if (pass.how == "untouched")
            return name + ": nothing written - no armed fader was touched while the cue played";

        if (pass.how == "locked")
            return name + ": nothing written - the show is locked";

        if (pass.how == "dropped")
            return name + ": nothing written - the pass was dropped";

        return name + ": " + pass.how;
    }

    std::vector<StripRow> readStrips (const tree::TreeSnapshot& snapshot)
    {
        /*  ONE PASS for the strips themselves, which live among the other
            slots - a processor input, a rack channel - and are told apart by
            the `kind` the engine derives from the element. */
        std::map<std::string, StripRow> found;
        std::set<std::string> strips;
        std::map<std::string, surface::DcaLight> lights;
        bool lightsRead = false;

        //  And what each DCA's knob reaches, with what is assigned to it (namespace draft §50).
        std::map<std::string, std::vector<surface::DcaMark>> marks;
        std::map<std::string, surface::DcaContents> contents;
        bool marksRead = false;

        for (const auto* node : snapshot.under (slotPrefix))
        {
            std::string id, name;

            if (! splitAddress (node->address, slotPrefix, id, name))
                continue;

            auto& row = found[id];
            row.id = id;

            if (name == "kind")
            {
                if (text (node) == "strip")
                    strips.insert (id);
            }
            else if (name == "surface")      row.surface = text (node);
            else if (name == "index")        row.index = integerOf (node, 0);
            else if (name == "role")         row.role = text (node);
            else if (name == "dca")          row.dca = text (node);
            else if (name == "binding")      row.binding = text (node);
            else if (name == "endpoint")     row.endpoint = text (node);
            else if (name == "target")       row.target = text (node);
            else if (name == "word")         row.word = text (node);
            else if (name == "cue")          row.cue = text (node);
            else if (name == "holder")       row.holder = text (node);
        }

        std::vector<StripRow> rows;
        rows.reserve (strips.size());

        for (auto& entry : found)
            if (strips.count (entry.first) != 0)
                rows.push_back (std::move (entry.second));

        /*  WHAT A COLUMN DRAWS BESIDE WHAT THE ENGINE SAID, looked up where it
            lives rather than gathered in the pass above: a show has hundreds of
            cues and a desk has sixteen strips, so a handful of binary searches
            per strip is cheaper than holding four rows of every cue in the show
            on the chance that one of them is on a strip. */
        for (auto& row : rows)
        {
            if (! row.cue.empty())
            {
                const auto cueBase = "/godot/cue/" + row.cue + "/";

                row.cueName = shownCueName (snapshot, row.cue);
                row.cueShortName = text (snapshot, cueBase + "shortName");
                row.cueNumber = text (snapshot, cueBase + "number");
                row.cueColour = text (snapshot, cueBase + "colour");
            }

            /*  THE HOLDER'S, NOT THE CUE'S: what the clip sounds like where it
                has got to (PRD §3.30), and whether a pad is down on it. Both
                belong to a run, and a strip with only a waiter on it has
                neither. */
            if (! row.holder.empty())
            {
                const auto runBase = "/godot/run/" + row.holder + "/";

                row.timbre = text (snapshot, runBase + "timbre");
                row.tint = text (snapshot, runBase + "tint");
                row.held = isTrue (snapshot.find (runBase + "held"), false);
            }

            /*  A POOL'S STRIP NAMES THE CLIP ITS LAST PRESS STARTED (namespace
                draft §168, P.3): the pool's run's `member`, which outlives the
                clip's own run - the panel says it while the strip sounds, as
                the Mackie scribble does. */
            if (! row.cue.empty())
                row.pool = cue::isPool (cue::GroupMode { text (snapshot, "/godot/cue/" + row.cue + "/mode"), {} });

            if (row.pool && ! row.holder.empty())
                if (const auto member = text (snapshot, "/godot/run/" + row.holder + "/member"); ! member.empty())
                {
                    const auto shortName = text (snapshot, "/godot/cue/" + member + "/shortName");
                    row.clip = shortName.empty() ? shownCueName (snapshot, member) : shortName;
                }

            /*  A DCA STRIP IS CALLED WHAT ITS DCA IS, the short name first: that
                is what a scribble strip shows, and a short name is written for
                exactly that (§3.16). The ROLE decides and not the row - a
                sampler strip may still carry the `dca` somebody set before
                changing its role, and the engine reads it only on a dca strip. */
            if (row.role == "dca" && ! row.dca.empty())
            {
                const auto dcaBase = std::string (dcaPrefix) + row.dca + "/";
                const auto authored = text (snapshot, dcaBase + "shortName");

                row.dcaName = authored.empty() ? text (snapshot, dcaBase + "name") : authored;

                /*  AND WHAT IT RIDES, AS ONE COLOUR (namespace draft §38, WR):
                    the bridge's blend, worked out once for every DCA. */
                if (! lightsRead)
                {
                    lights = surface::dcaLights (snapshot);
                    lightsRead = true;
                }

                if (const auto lit = lights.find (row.dca); lit != lights.end() && lit->second.colour.has_value())
                {
                    const auto shown = lit->second.loudestRun.empty() ? surface::restingLight (lit->second)
                                                                      : *lit->second.colour;
                    constexpr char digits[] = "0123456789ABCDEF";
                    std::string hex = "#";

                    for (const auto component : { shown.red, shown.green, shown.blue })
                    {
                        const auto byte = std::clamp (component * 2, 0, 255);
                        hex += digits[byte >> 4];
                        hex += digits[byte & 0xf];
                    }

                    row.dcaColour = hex;
                }

                /*  AND WHAT THE KNOB ABOVE IT REACHES (namespace draft §50): the
                    bridge's rule, so the window's knob and a desk's write the
                    same marks. */
                if (! marksRead)
                {
                    marks = surface::dcaMarksUnder (snapshot);
                    contents = surface::dcaContents (snapshot);
                    marksRead = true;
                }

                if (const auto under = marks.find (row.dca); under != marks.end())
                    row.dcaMarks = under->second;

                if (const auto assigned = contents.find (row.dca); assigned != contents.end())
                {
                    row.dcaPictures = assigned->second.picture;
                    row.dcaSound = assigned->second.sound;
                }
            }

            /*  WHAT IS UNDER THE FADER NOW, read off the node the fader rides -
                a run's trim, or a DCA's - so a panel draws the value the engine
                holds rather than the last one this hand sent. A strip riding
                nothing has no level, which is not a level of silence, and a
                column says so by drawing no position at all. */
            if (row.target.empty())
                continue;

            if (const auto* riding = snapshot.find (row.target); riding != nullptr)
            {
                if (const auto sole = riding->soleValue(); sole.has_value() && sole->isNumber())
                {
                    row.hasLevel = true;
                    row.levelDb = sole->asDouble();
                }
            }
        }

        /*  SURFACE ORDER, THEN INDEX: the order a sampler group fills strips
            in, left to right across every surface (/godot/surface/order's own
            description), so the panel's columns are in the order the strips
            are used. A strip whose surface the order does not name goes last,
            by surface and then by index, rather than vanishing. */
        const auto surfaceOrder = words (text (snapshot, surfaceOrderAddress));
        std::map<std::string, std::size_t> placeOf;

        for (std::size_t at = 0; at < surfaceOrder.size(); ++at)
            placeOf.emplace (surfaceOrder[at], at);

        const auto place = [&placeOf, &surfaceOrder] (const std::string& surfaceId)
        {
            const auto known = placeOf.find (surfaceId);
            return known != placeOf.end() ? known->second : surfaceOrder.size();
        };

        std::stable_sort (rows.begin(), rows.end(),
                          [&place] (const StripRow& a, const StripRow& b)
                          {
                              if (place (a.surface) != place (b.surface))
                                  return place (a.surface) < place (b.surface);

                              if (a.surface != b.surface)
                                  return a.surface < b.surface;

                              if (a.index != b.index)
                                  return a.index < b.index;

                              return a.id < b.id;
                          });

        return rows;
    }

    std::vector<StripRow> stripsOf (const std::vector<StripRow>& strips, const std::string& surfaceId)
    {
        std::vector<StripRow> out;

        for (const auto& strip : strips)
            if (strip.surface == surfaceId)
                out.push_back (strip);

        /*  Sorted here as well, although `readStrips` already did: a caller
            that filtered or rebuilt the list its own way still gets the order
            the hardware has, and sixteen rows cost nothing to sort. */
        std::stable_sort (out.begin(), out.end(),
                          [] (const StripRow& a, const StripRow& b) { return a.index < b.index; });

        return out;
    }

    std::vector<DcaRow> readDcas (const tree::TreeSnapshot& snapshot)
    {
        std::map<std::string, DcaRow> found;
        std::string order;

        for (const auto* node : snapshot.under (dcaPrefix))
        {
            if (node->address == dcaOrderAddress)
            {
                order = text (node);
                continue;
            }

            std::string id, name;

            if (! splitAddress (node->address, dcaPrefix, id, name))
                continue;

            auto& row = found[id];
            row.id = id;

            if (name == "name")              row.name = text (node);
            else if (name == "shortName")    row.shortName = text (node);
            else if (name == "dca")          row.parent = text (node);
            else if (name == "trim")         row.trimDb = numberOf (node, 0.0);
        }

        return inOrder (found, words (order));
    }

    std::vector<std::pair<std::string, std::string>> dcaChoices (const std::vector<DcaRow>& dcas)
    {
        std::vector<std::pair<std::string, std::string>> choices;
        choices.reserve (dcas.size() + 1);

        /*  EMPTY IS A CHOICE AND NOT AN ABSENCE, as it is for a port and for an
            output: a cue marked with no DCA is what every cue is until somebody
            assigns one, and it has to be possible to go back to. First, because
            that is where a hand goes looking for it. */
        choices.push_back ({ "", "(none)" });

        /*  THE WHOLE NAME IN A MENU, and the short one only when there is no
            other. A short name is written for a seven-character scribble strip
            (§3.16), which is why `label()` puts it first; a menu has the room
            for "Ambiences" that a strip does not. The key is the identifier
            either way, because that is what the row stores - renaming a DCA
            must never unassign the cues marked with it. */
        for (const auto& dca : dcas)
            choices.push_back ({ dca.id, dca.name.empty() ? dca.label() : dca.name });

        return choices;
    }

    std::vector<RoleChoice> roleChoices (const StripRow& strip, const std::vector<DcaRow>& dcas,
                                         const std::vector<BindingChoice>& bindings)
    {
        /*  THE ROLE DECIDES, as it does for the engine: anything but a dca or
            a binding strip is a sampler strip, whatever `dca` it may still
            carry from before - the engine reads `dca` on a dca strip only. */
        const auto riding = strip.role == "dca";
        const auto bound = strip.role == "binding" && strip.endpoint != "gate";

        std::vector<RoleChoice> choices;
        choices.reserve (dcas.size() + 2);

        RoleChoice sampler;
        sampler.role = "sampler";
        sampler.label = "Sampler";
        sampler.now = ! riding && ! bound;
        choices.push_back (sampler);

        auto found = ! riding && ! bound;

        /*  EACH DCA BY ITS WHOLE NAME, as `dcaChoices` names it: a menu has
            the room a scribble strip does not, and the key is the identifier,
            so renaming a DCA never takes it off its fader. */
        for (const auto& dca : dcas)
        {
            RoleChoice choice;
            choice.role = "dca";
            choice.dca = dca.id;
            choice.label = "DCA: " + (dca.name.empty() ? dca.label() : dca.name);
            choice.now = riding && strip.dca == dca.id;

            found = found || choice.now;
            choices.push_back (choice);
        }

        /*  NO DCA TO OFFER IS SAID, AND SAYS WHERE ONE COMES FROM: ADD DCA, in
            the bar of the DCA list under this one. Greyed, because there is
            nothing to choose - a DCA strip with no DCA rides nothing. */
        if (dcas.empty())
        {
            RoleChoice none;
            none.label = "No DCA yet: ADD DCA below makes one";
            none.enabled = false;
            choices.push_back (none);
        }

        /*  WHAT IT IS NOW, WHEN NO ITEM ABOVE IS: a DCA strip riding none, or
            one naming a DCA the show no longer declares - shown in the words
            the cell draws, so choosing anything else reads as a change. */
        if (! found && ! bound)
        {
            RoleChoice current;
            current.role = "dca";
            current.dca = strip.dca;
            current.label = strip.dca.empty() ? std::string ("DCA: none chosen")
                                              : "DCA: " + strip.dca + "  (not declared)";
            current.now = true;
            choices.push_back (current);
        }

        /*  A FADER AS A BINDING'S CONTROL (§162), after the DCAs: each binding
            of the show, then a new one, then - a binding strip naming none, or
            one the show no longer declares - what it is now. A pad is a
            sampler's or a DCA's; its notes are taken by a binding's Learn on
            the Bindings page instead. */
        if (strip.endpoint != "gate")
        {
            for (const auto& binding : bindings)
            {
                RoleChoice choice;
                choice.role = "binding";
                choice.binding = binding.id;
                choice.label = binding.label;
                choice.now = bound && strip.binding == binding.id;

                found = found || choice.now;
                choices.push_back (choice);
            }

            RoleChoice fresh;
            fresh.role = "binding";
            fresh.makes = true;
            fresh.label = "Binding: a new one";
            choices.push_back (fresh);
        }

        if (! found && bound)
        {
            RoleChoice current;
            current.role = "binding";
            current.binding = strip.binding;
            current.label = strip.binding.empty() ? std::string ("Binding: none chosen")
                                                  : "Binding: " + strip.binding + "  (not declared)";
            current.now = true;
            choices.push_back (current);
        }

        return choices;
    }

    std::string roleWords (const StripRow& strip, const std::vector<DcaRow>& dcas,
                           const std::vector<BindingChoice>& bindings)
    {
        for (const auto& choice : roleChoices (strip, dcas, bindings))
            if (choice.now)
                return choice.label;

        return strip.role;
    }

    std::vector<std::pair<std::string, std::string>> roleWrites (const StripRow& strip,
                                                                 const RoleChoice& choice)
    {
        std::vector<std::pair<std::string, std::string>> writes;

        if (! choice.enabled || choice.role.empty() || strip.id.empty() || choice.makes)
            return writes;

        const auto base = std::string (slotPrefix) + strip.id + "/";

        /*  THE ROLE FIRST. A strip made a DCA strip rides its DCA from the
            write that names it; the other way round, `dca` would be written on
            a sampler strip, where it means nothing, and the role would land on
            a row already riding - two states, one of them wrong, either way.
            Role first leaves a moment of "unassigned", which is what it is. */
        if (strip.role != choice.role)
            writes.push_back ({ base + "role", choice.role });

        //  Sampler clears the DCA: `choice.dca` is empty for it.
        if (strip.dca != choice.dca)
            writes.push_back ({ base + "dca", choice.dca });

        /*  AND THE BINDING (§162): named on a binding strip, cleared on any
            other; the binding is told its control is a fader, in the same step. */
        if (strip.binding != choice.binding)
            writes.push_back ({ base + "binding", choice.binding });

        if (choice.role == "binding" && ! choice.binding.empty())
            writes.push_back ({ "/godot/binding/" + choice.binding + "/source", "strip" });

        return writes;
    }

    std::string stripDriving (const std::string& bindingId, const std::vector<StripRow>& strips,
                              const std::vector<SurfaceRow>& surfaces)
    {
        for (const auto& strip : strips)
        {
            if (bindingId.empty() || strip.role != "binding" || strip.binding != bindingId)
                continue;

            std::string surface = strip.surface;

            for (const auto& row : surfaces)
                if (row.id == strip.surface)
                    surface = row.label();

            return surface + " \xc2\xb7 " + (strip.endpoint == "gate" ? "pad " : "fader ") + std::to_string (strip.index + 1);
        }

        return {};
    }

    std::string fadersRiding (const std::string& dcaId, const std::vector<StripRow>& strips,
                              const std::vector<SurfaceRow>& surfaces)
    {
        /*  ONE SURFACE AT A TIME, in the order the strips come - surface
            order, then index, as `readStrips` gives them - and each strip
            counted from one, as it is printed on the desk. */
        struct Riders
        {
            std::string surface;
            bool pads = false;
            std::vector<int> numbers;
        };

        std::vector<Riders> riders;

        for (const auto& strip : strips)
        {
            if (dcaId.empty() || strip.role != "dca" || strip.dca != dcaId)
                continue;

            auto on = std::find_if (riders.begin(), riders.end(),
                                    [&strip] (const Riders& entry) { return entry.surface == strip.surface; });

            if (on == riders.end())
            {
                riders.push_back ({ strip.surface, strip.endpoint == "gate", {} });
                on = std::prev (riders.end());
            }

            on->numbers.push_back (strip.index + 1);
        }

        if (riders.empty())
            return "no fader";

        //  "3", "3 and 7", "3, 5 and 7".
        const auto numbered = [] (const std::vector<int>& numbers)
        {
            std::string line;

            for (std::size_t at = 0; at < numbers.size(); ++at)
            {
                if (at > 0)
                    line += at + 1 == numbers.size() ? " and " : ", ";

                line += std::to_string (numbers[at]);
            }

            return line;
        };

        /*  THE SURFACE IS NAMED ONLY WHEN THERE IS ANOTHER to tell it from:
            with one, "fader 3" can only be on it, and a name in front of every
            entry is noise. */
        const auto named = surfaces.size() > 1;
        std::string out;

        for (const auto& entry : riders)
        {
            const auto several = entry.numbers.size() > 1;
            std::string phrase;

            if (named)
            {
                auto surfaceLabel = entry.surface;

                for (const auto& surface : surfaces)
                    if (surface.id == entry.surface)
                        surfaceLabel = surface.label();

                phrase = surfaceLabel + " · " + (entry.pads ? (several ? "pads" : "pad")
                                                            : (several ? "faders" : "fader"));
            }
            else
                phrase = entry.pads ? (several ? "Pads" : "Pad") : (several ? "Faders" : "Fader");

            out += (out.empty() ? "" : "; ") + phrase + " " + numbered (entry.numbers);
        }

        return out;
    }

    std::optional<int> stripMovePosition (int from, int gap, int count)
    {
        if (from < 0 || from >= count || gap < 0 || gap > count)
            return std::nullopt;

        const auto to = gap > from ? gap - 1 : gap;

        if (to == from)
            return std::nullopt;

        return to;
    }

    std::vector<std::pair<std::string, std::string>> stripChoices (const tree::TreeSnapshot& snapshot,
                                                                   const std::string& cueId)
    {
        const auto base = "/godot/cue/" + cueId + "/";
        const auto pin = text (snapshot, base + "strip");
        const auto now = text (snapshot, base + "stripNow");

        const auto strips = readStrips (snapshot);
        const auto surfaces = readSurfaces (snapshot);

        /*  "Asparion D700 · fader 3", "Pads · pad 5": the surface, then the
            strip as its hardware is counted, from one - and fader or pad,
            since the author asked for both in one menu. */
        const auto stripWords = [&surfaces] (const StripRow& strip)
        {
            std::string surface = strip.surface;

            for (const auto& row : surfaces)
                if (row.id == strip.surface)
                    surface = row.label();

            return surface + " · " + (strip.endpoint == "gate" ? "pad " : "fader ")
                   + std::to_string (strip.index + 1);
        };

        const auto cueWords = [&snapshot] (const std::string& id)
        {
            auto name = shownCueName (snapshot, id);

            if (name.empty())
                name = text (snapshot, "/godot/cue/" + id + "/number");

            return "\"" + (name.empty() ? id : name) + "\"";
        };

        //  What the list put on each strip before this member's group: <strip> <cue> pairs.
        std::map<std::string, std::string> before;
        {
            const auto pairs = words (text (snapshot, base + "stripsBefore"));

            for (std::size_t at = 0; at + 1 < pairs.size(); at += 2)
                before[pairs[at]] = pairs[at + 1];
        }

        const auto isPoolCue = [&snapshot] (const std::string& id)
        {
            return cue::isPool (cue::GroupMode { text (snapshot, "/godot/cue/" + id + "/mode"), {} });
        };

        /*  Where the other members of this group are played from now - of its
            bank, for a pool's member, whose own siblings are on no strip
            (namespace draft §168, BQT); its own pool among them. And the
            movies a sound is locked to, which a pool does not hold (BRC). */
        const auto parent = text (snapshot, base + "parent");
        const auto inPool = ! parent.empty() && isPoolCue (parent);
        const auto bank = inPool ? text (snapshot, "/godot/cue/" + parent + "/parent") : parent;

        std::map<std::string, std::string> sibling;
        std::set<std::string> carrying;

        if (! bank.empty())
            for (const auto& member : words (text (snapshot, "/godot/cue/" + bank + "/order")))
            {
                if (const auto movie = text (snapshot, "/godot/cue/" + member + "/lockedTo"); ! movie.empty())
                    carrying.insert (movie);

                if (member != cueId)
                    if (const auto on = text (snapshot, "/godot/cue/" + member + "/stripNow"); ! on.empty())
                        sibling[on] = member;
            }

        /*  A STRIP ANOTHER MEMBER HAS MAKES A POOL WITH IT (§168, BQQ), when a
            pool may hold both: a sound or a picture on its own, or a pool. */
        const auto poolable = [&snapshot, &carrying] (const std::string& id)
        {
            const auto kind = text (snapshot, "/godot/cue/" + id + "/kind");

            return (kind == "media" || kind == "video") && text (snapshot, "/godot/cue/" + id + "/lockedTo").empty()
                     && carrying.count (id) == 0;
        };

        const auto pools = ! isPoolCue (cueId) && poolable (cueId);

        std::vector<std::pair<std::string, std::string>> choices;

        /*  AUTOMATIC FIRST, AND IT SAYS WHERE THAT IS: a member on no pin is
            on the next strip free in member order, and the menu names it so
            the choice between "wherever" and "here" is made knowing both. A
            pool's member chosen automatic leaves its pool. */
        std::string automatic = "automatic";

        if (inPool)
            automatic += ", out of " + cueWords (parent);
        else if (! pin.empty())
            automatic += ", on the next strip free";
        else if (now.empty())
            automatic += " \xe2\x80\x94 no strip left";
        else
        {
            for (const auto& strip : strips)
                if (strip.id == now)
                    automatic += " \xe2\x80\x94 " + stripWords (strip);
        }

        choices.push_back ({ "", automatic });

        auto pinListed = pin.empty();

        for (const auto& strip : strips)
        {
            if (strip.role != "sampler")
                continue;

            if (strip.id == pin)
                pinListed = true;

            auto label = stripWords (strip) + " \xe2\x80\x94 ";

            if (const auto found = sibling.find (strip.id); found != sibling.end())
            {
                if (found->second == parent)
                    label += cueWords (parent) + ", its pool";
                else if (pools && (isPoolCue (found->second) || poolable (found->second)))
                    label += "pools with " + cueWords (found->second);
                else if (isPoolCue (cueId) && poolable (found->second))
                    label += "takes in " + cueWords (found->second);
                else
                    label += cueWords (found->second) + " in this group";
            }
            else if (const auto earlier = before.find (strip.id); earlier != before.end())
                label += "previously " + cueWords (earlier->second);
            else
                label += "free";

            choices.push_back ({ strip.id, label });
        }

        /*  A PIN THAT NAMES NO SAMPLER STRIP - deleted since, or made a DCA
            strip - is still shown as what is written, with what it does:
            nothing, the member is placed automatically. A menu that could not
            show the current value would read as an empty one. */
        if (! pinListed)
            choices.push_back ({ pin, pin + " \xe2\x80\x94 not a sampler strip: played from the next strip free" });

        return choices;
    }

    std::vector<std::pair<std::string, std::string>> profileChoices()
    {
        return profiles();
    }

    //==========================================================================
    bool hasExtensions (const std::string& profile)
    {
        return profile == "mcu" || profile == "d700";
    }

    bool takesPorts (const std::string& profile)
    {
        return hasExtensions (profile) || profile == "midiPads";
    }

    std::vector<SurfaceLine> surfaceLines (const std::vector<SurfaceRow>& surfaces)
    {
        std::vector<SurfaceLine> out;

        for (std::size_t at = 0; at < surfaces.size(); ++at)
        {
            out.push_back ({ at, 0 });

            if (hasExtensions (surfaces[at].profile))
                for (std::size_t bank = 1; bank < surfaces[at].ports.size(); ++bank)
                    out.push_back ({ at, bank });
        }

        return out;
    }

    std::string extensionWords (std::size_t bank)
    {
        if (bank == 0)
            return {};

        //  Eight faders a line: the first extension's are nine to sixteen.
        return "Extension " + std::to_string (bank) + " \xc2\xb7 faders " + std::to_string (bank * 8 + 1)
                 + "\xe2\x80\x93" + std::to_string (bank * 8 + 8);
    }

    std::string portOf (const SurfaceRow& surface, std::size_t bank)
    {
        if (bank >= surface.ports.size() || surface.ports[bank] == wfg::surface::unsetPort)
            return {};

        return surface.ports[bank];
    }

    namespace
    {
        //  The lines as `ports` is written: a master alone with no port is no ports at all.
        std::string portsLine (const std::vector<std::string>& lines)
        {
            if (lines.size() == 1 && lines.front() == wfg::surface::unsetPort)
                return {};

            std::string line;

            for (const auto& each : lines)
                line += (line.empty() ? "" : " ") + each;

            return line;
        }
    }

    std::string portsWithLine (const SurfaceRow& surface, std::size_t bank, const std::string& port)
    {
        auto lines = surface.ports;

        if (lines.size() <= bank)
            lines.resize (bank + 1, std::string (wfg::surface::unsetPort));

        lines[bank] = port.empty() ? std::string (wfg::surface::unsetPort) : port;
        return portsLine (lines);
    }

    std::string portsWithoutLine (const SurfaceRow& surface, std::size_t bank)
    {
        auto lines = surface.ports;

        if (bank < lines.size())
            lines.erase (lines.begin() + static_cast<std::ptrdiff_t> (bank));

        return portsLine (lines);
    }

    std::vector<AddChoice> addChoices (const std::vector<SurfaceRow>& surfaces)
    {
        std::vector<AddChoice> out;

        for (const auto& [word, label] : profiles())
        {
            const auto first = hasExtensions (word)
                                   ? std::find_if (surfaces.begin(), surfaces.end(),
                                                   [&word] (const SurfaceRow& row) { return row.profile == word; })
                                   : surfaces.end();

            if (first != surfaces.end())
                out.push_back ({ word, first->id, label + " extension" });
            else
                out.push_back ({ word, {}, label });
        }

        return out;
    }

    bool stripOnAFader (const SurfaceRow& surface, int index)
    {
        if (surface.profile != "d700")
            return true;

        const auto lines = std::max<std::size_t> (surface.ports.size(), 1);
        return index >= 0 && static_cast<std::size_t> (index) < lines * 8;
    }

    //==========================================================================
    std::vector<SurfacePage> readSurfacePages (const tree::TreeSnapshot& snapshot)
    {
        std::vector<SurfacePage> out;
        const auto aim = text (snapshot, std::string (surfaceAimAddress));
        const auto order = text (snapshot, std::string (surfaceOrderAddress));
        std::size_t at = 0;

        while (at < order.size())
        {
            const auto start = order.find_first_not_of (' ', at);

            if (start == std::string::npos)
                break;

            const auto end = order.find (' ', start);
            const auto id = order.substr (start, end == std::string::npos ? std::string::npos : end - start);
            at = end == std::string::npos ? order.size() : end;

            const auto base = std::string (surfacePrefix) + id + "/";

            SurfacePage page;
            page.aim = aim;
            page.surface = id;
            page.word = text (snapshot, base + "page");
            page.up = page.word == "eq" || page.word == "send" || page.word == "fx" || page.word == "loop"
                      || page.word == "pan" || page.word == "width" || page.word == "dyn";
            page.index = static_cast<int> (osc::parseDouble (text (snapshot, base + "pageIndex")).value_or (0.0));
            page.count = static_cast<int> (osc::parseDouble (text (snapshot, base + "pageCount")).value_or (1.0));
            page.edited = text (snapshot, base + "edited");
            page.moves = static_cast<int> (osc::parseDouble (text (snapshot, base + "moves")).value_or (0.0));
            out.push_back (std::move (page));
        }

        return out;
    }

    SurfacePage readSurfacePage (const tree::TreeSnapshot& snapshot)
    {
        for (auto& page : readSurfacePages (snapshot))
            if (page.up)
                return page;

        SurfacePage out;
        out.aim = text (snapshot, std::string (surfaceAimAddress));
        return out;
    }

    SurfacePage followSurfaces (SurfaceHold& hold, const std::vector<SurfacePage>& pages, bool windowMoved)
    {
        if (windowMoved)
            hold.surface.clear();

        std::map<std::string, int> seen;

        for (const auto& page : pages)
        {
            /*  A COUNT THAT ROSE is a hand. One first seen is not, and one
                that fell is a surface started again - reconnected, or
                declared anew - whose hands have done nothing yet. */
            const auto before = hold.movesSeen.find (page.surface);

            if (before != hold.movesSeen.end() && page.moves > before->second && page.up)
                hold.surface = page.surface;

            seen[page.surface] = page.moves;
        }

        hold.movesSeen = std::move (seen);

        for (const auto& page : pages)
            if (page.surface == hold.surface && page.up)
                return page;

        //  Its page put down, its surface gone: the foot is the window's again.
        hold.surface.clear();

        SurfacePage none;

        if (! pages.empty())
            none.aim = pages.front().aim;

        return none;
    }
}

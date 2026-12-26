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

#include <wfg/client/model/Bindings.h>

#include <wfg/client/model/Text.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/tree/TreeSnapshot.h>

namespace wfg::client::model
{
    namespace
    {
        const std::string dot { "\xc2\xb7" };

        int integerAt (const tree::TreeSnapshot& snapshot, const std::string& address, int otherwise)
        {
            const auto number = osc::parseDouble (text (snapshot, address));
            return number.has_value() ? static_cast<int> (*number) : otherwise;
        }

        //  A cue as a row names it: its number, then what it is called.
        std::string cueWords (const tree::TreeSnapshot& snapshot, const std::string& cueId)
        {
            const auto number = text (snapshot, "/godot/cue/" + cueId + "/number");
            const auto name = shownCueName (snapshot, cueId);
            const auto called = name.empty() ? cueId : name;
            return number.empty() ? called : number + " " + called;
        }
    }

    std::vector<BindingRow> readBindings (const tree::TreeSnapshot& snapshot)
    {
        std::vector<BindingRow> rows;

        for (const auto& id : words (text (snapshot, "/godot/binding/order")))
        {
            const auto base = "/godot/binding/" + id + "/";
            const auto row = [&snapshot, &base] (const char* name) { return text (snapshot, base + name); };

            BindingRow binding;
            binding.id = id;
            binding.name = row ("name");
            binding.cue = row ("cue");
            binding.enabled = row ("enabled") != "false";
            binding.source = row ("source") == "osc" || row ("source") == "strip" ? row ("source") : std::string ("midi");
            binding.port = row ("port");
            binding.channel = integerAt (snapshot, base + "channel", 0);
            binding.type = row ("type").empty() ? std::string ("controlChange") : row ("type");
            binding.number = integerAt (snapshot, base + "number", 0);
            binding.address = row ("address");
            binding.argument = integerAt (snapshot, base + "argument", 0);
            binding.control = row ("control").empty() ? std::string ("absolute") : row ("control");
            binding.target = row ("target");
            binding.pickup = row ("pickup") != "false";
            binding.feedback = row ("feedback") == "true";
            binding.command = row ("command").empty() ? std::string ("go") : row ("command");
            binding.fromCue = row ("fromCue");

            //  The curve as the engine reads it: own with ownRange off is a line (§162).
            const auto curve = row ("curve");
            binding.curve = curve == "linear" || curve == "faderDb" ? curve
                          : (row ("ownRange") == "false" ? std::string ("linear") : std::string ("own"));
            binding.inLow = row ("inLow");
            binding.inHigh = row ("inHigh");
            binding.outLow = row ("outLow");
            binding.outHigh = row ("outHigh");
            binding.speed = row ("speed");
            binding.deadZone = row ("deadZone");
            binding.invert = row ("invert") == "true";
            rows.push_back (std::move (binding));
        }

        return rows;
    }

    std::string movedByWords (const BindingRow& row, const std::vector<PortRow>& ports)
    {
        if (row.source == "osc")
        {
            if (row.address.empty())
                return "nothing yet";

            return "OSC " + row.address + (row.argument > 0 ? " " + dot + " argument " + std::to_string (row.argument + 1)
                                                            : std::string {});
        }

        auto port = std::string ("any port");

        if (! row.port.empty())
        {
            port = row.port;

            for (const auto& each : ports)
                if (each.id == row.port && ! each.name.empty())
                    port = each.name;
        }

        std::string what;

        if (row.type == "controlChange14")
            what = "CC " + std::to_string (row.number) + "+" + std::to_string (row.number + 32) + " (14 bits)";
        else if (row.type == "noteVelocity")
            what = "note " + std::to_string (row.number);
        else if (row.type == "pitchBend")
            what = "pitch bend";
        else if (row.type == "channelPressure")
            what = "pressure";
        else
            what = "CC " + std::to_string (row.number);

        return port + " " + dot + " " + (row.channel > 0 ? "ch " + std::to_string (row.channel) + " " + dot + " " : std::string {})
                 + what;
    }

    std::string howWords (const std::string& control)
    {
        if (control == "relative") return "Relative";
        if (control == "rate")     return "Rate";
        if (control == "command")  return "Button";
        return "Absolute";
    }

    std::string nextControl (const std::string& control)
    {
        if (control == "absolute") return "relative";
        if (control == "relative") return "rate";
        if (control == "rate")     return "command";
        return "absolute";
    }

    const std::vector<ControlChoice>& controlChoices()
    {
        static const std::vector<ControlChoice> choices {
            { "absolute", "Absolute", "a fader or a knob - where it is sets the value" },
            { "relative", "Relative", "an endless encoder - each turn steps the value" },
            { "rate",     "Rate",     "a pedal or a joystick - how far it is pushed sets how fast" },
            { "command",  "Button",   "a pad, a key or a switch - a press runs GO, Esc, Doh!..." },
        };

        return choices;
    }

    const std::vector<CommandChoice>& curveChoices()
    {
        static const std::vector<CommandChoice> choices {
            { "own",     "Its own range and law" },
            { "linear",  "A straight line from Low to High" },
            { "faderDb", "A fader in dB, High at the top" },
        };

        return choices;
    }

    ScaleFields scaleFieldsFor (const BindingRow& row)
    {
        ScaleFields fields;

        if (row.control == "command")
            return fields;

        fields.invert = true;

        if (row.control == "relative")
            return fields;

        fields.curve = true;
        fields.out = row.curve != "own";
        fields.in = row.control == "absolute";
        fields.rate = row.control == "rate";
        return fields;
    }

    const std::vector<CommandChoice>& commandChoices()
    {
        static const std::vector<CommandChoice> choices {
            { "go",              "GO" },
            { "goFrom",          "GO from a cue" },
            { "esc",             "Esc" },
            { "escEsc",          "Esc Esc" },
            { "doh",             "Doh!" },
            { "pausePlay",       "Pause / Play" },
            { "standbyPrevious", "Standby up" },
            { "standbyNext",     "Standby down" },
        };

        return choices;
    }

    std::vector<GoFromChoice> goFromChoices (const tree::TreeSnapshot& snapshot)
    {
        std::vector<GoFromChoice> out;

        for (const auto& list : words (text (snapshot, "/godot/list/order")))
        {
            const auto base = "/godot/list/" + list + "/";

            if (text (snapshot, base + "kind") == "cart")
                continue;

            const auto name = text (snapshot, base + "name");

            for (const auto& cue : words (text (snapshot, base + "order")))
                out.push_back ({ name.empty() ? list : name, cue, cueWords (snapshot, cue) });
        }

        return out;
    }

    std::string targetAddressOf (const BindingRow& row)
    {
        if (row.target.empty())
            return {};

        if (row.target.front() == '/')
            return row.target;

        if (row.cue.empty() || row.target.find ('/') != std::string::npos)
            return {};

        return "/godot/cue/" + row.cue + "/" + row.target;
    }

    std::string bindingProblem (const BindingRow& row, const tree::TreeSnapshot& snapshot)
    {
        if (! row.enabled)
            return {};

        if (row.control == "command")
            return row.command == "goFrom" && ! row.fromCue.empty()
                     && snapshot.find ("/godot/cue/" + row.fromCue + "/kind") == nullptr
                       ? std::string ("the cue its GO is from is no longer in the show") : std::string {};

        if (row.target.empty())
            return {};

        const auto address = targetAddressOf (row);

        if (const auto* node = address.empty() ? nullptr : snapshot.find (address))
        {
            static constexpr std::string_view numbers = "ihfd";

            return node->typeTags.empty() || (node->typeTags.size() == 1 && numbers.find (node->typeTags.front()) != std::string_view::npos)
                     ? std::string {} : "it moves nothing: " + address + " is not one number";
        }

        //  A plugin's own number, `/godot/fx/<insert>/p<n>`: there while its plugin is.
        static constexpr std::string_view inserts = "/godot/fx/";

        if (address.rfind (inserts, 0) == 0)
        {
            const auto insert = address.substr (0, address.find ('/', inserts.size()));

            if (snapshot.find (insert + "/plugin") != nullptr)
                return text (snapshot, "/godot/plugin/" + text (snapshot, insert + "/plugin") + "/state") == "loading"
                         ? std::string {} : "it moves nothing: the plugin whose number that is is not loaded";
        }

        return "it moves nothing: there is no " + (address.empty() ? row.target : address) + " here now";
    }

    std::string movesWords (const BindingRow& row, const tree::TreeSnapshot& snapshot)
    {
        //  A BUTTON (§162): the command it runs, and the cue a GO is from.
        if (row.control == "command")
        {
            if (row.command == "goFrom")
                return row.fromCue.empty() ? std::string ("GO from - no cue yet")
                                           : "GO from " + cueWords (snapshot, row.fromCue);

            for (const auto& choice : commandChoices())
                if (row.command == choice.word)
                    return choice.label;

            return "GO";
        }

        if (row.target.empty())
            return "nothing yet";

        //  A row of its own cue, by name: what copies with the cue.
        if (row.target.front() != '/')
            return row.cue.empty() ? row.target : "its " + row.target;

        const std::string cuePrefix { "/godot/cue/" };

        if (row.target.rfind (cuePrefix, 0) == 0)
        {
            const auto rest = row.target.substr (cuePrefix.size());
            const auto slash = rest.find ('/');

            if (slash != std::string::npos)
                return cueWords (snapshot, rest.substr (0, slash)) + " " + dot + " " + rest.substr (slash + 1);
        }

        return row.target;
    }

    std::string liveWords (const BindingRow& row, const tree::TreeSnapshot& snapshot)
    {
        return row.cue.empty() ? std::string ("all show") : "while " + cueWords (snapshot, row.cue) + " runs";
    }

    std::vector<BindingRow> bindingsOn (const std::vector<BindingRow>& rows, const std::string& address)
    {
        std::vector<BindingRow> on;

        for (const auto& row : rows)
            if (! address.empty() && targetAddressOf (row) == address)
                on.push_back (row);

        return on;
    }

    std::string bindingLearning (const tree::TreeSnapshot& snapshot)
    {
        return text (snapshot, "/godot/engine/bindingLearn");
    }
}

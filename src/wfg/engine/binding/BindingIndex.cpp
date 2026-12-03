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

#include <wfg/engine/binding/BindingIndex.h>

#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/osc/OscValue.h>

#include <algorithm>

namespace wfg::binding
{
    namespace
    {
        const juce::Identifier idProperty { "id" };

        /*  A ROW AS THE SHOW SAYS IT, through `getAttribute` - the canonical
            text, its default when the show leaves it out - as the trigger
            index reads its rows. Not off the element: a flag is held there as
            a typed value, whose text is not the word. */
        std::string rowOf (const doc::ShowDocument& document, const std::string& id, const char* row)
        {
            return document.getAttribute ("/godot/binding/" + id + "/" + row).value_or (std::string {});
        }

        int integerOf (const doc::ShowDocument& document, const std::string& id, const char* row, int otherwise)
        {
            const auto number = osc::parseDouble (rowOf (document, id, row));
            return number.has_value() ? static_cast<int> (*number) : otherwise;
        }

        double numberOf (const doc::ShowDocument& document, const std::string& id, const char* row, double otherwise)
        {
            return osc::parseDouble (rowOf (document, id, row)).value_or (otherwise);
        }

        bool flagOf (const doc::ShowDocument& document, const std::string& id, const char* row, bool otherwise)
        {
            const auto text = rowOf (document, id, row);
            return text.empty() ? otherwise : text == "true";
        }

        MidiType typeOf (const std::string& word) noexcept
        {
            if (word == "controlChange14")  return MidiType::controlChange14;
            if (word == "noteVelocity")     return MidiType::noteVelocity;
            if (word == "pitchBend")        return MidiType::pitchBend;
            if (word == "channelPressure")  return MidiType::channelPressure;
            return MidiType::controlChange;
        }

        Control controlOf (const std::string& word) noexcept
        {
            if (word == "relative") return Control::relative;
            if (word == "rate")     return Control::rate;
            if (word == "command")  return Control::command;
            return Control::absolute;
        }

        Command commandOf (const std::string& word) noexcept
        {
            if (word == "goFrom")           return Command::goFrom;
            if (word == "esc")              return Command::esc;
            if (word == "escEsc")           return Command::escEsc;
            if (word == "doh")              return Command::doh;
            if (word == "pausePlay")        return Command::pausePlay;
            if (word == "standbyPrevious")  return Command::standbyPrevious;
            if (word == "standbyNext")      return Command::standbyNext;
            return Command::go;
        }
    }

    std::string Binding::targetAddress() const
    {
        if (target.empty())
            return {};

        if (target.front() == '/')
            return target;

        /*  A ROW OF ITS CUE BY NAME (AQY): only a binding of a cue has one to
            name, and only a plain word names a row. */
        if (cue.empty() || target.find ('/') != std::string::npos)
            return {};

        return "/godot/cue/" + cue + "/" + target;
    }

    std::shared_ptr<const BindingIndex> BindingIndex::build (const doc::ShowDocument& document)
    {
        auto index = std::make_shared<BindingIndex>();
        const auto container = document.root().getChildWithName ("Bindings");

        for (const auto& node : container)
        {
            if (node.getType().toString() != "Binding")
                continue;

            Binding binding;
            binding.id = node[idProperty].toString().toStdString();

            if (binding.id.empty())
                continue;

            //  The defaults are the table's (docs/parameters/godot-parameters.csv, `binding`).
            const auto& id = binding.id;
            binding.name = rowOf (document, id, "name");
            binding.cue = rowOf (document, id, "cue");
            binding.enabled = flagOf (document, id, "enabled", true);
            const auto source = rowOf (document, id, "source");
            binding.source = source == "osc" ? Source::osc : source == "strip" ? Source::strip : Source::midi;
            binding.port = rowOf (document, id, "port");
            binding.channel = integerOf (document, id, "channel", 0);
            binding.type = typeOf (rowOf (document, id, "type"));
            binding.number = integerOf (document, id, "number", 0);
            binding.address = rowOf (document, id, "address");
            binding.argument = integerOf (document, id, "argument", 0);
            binding.control = controlOf (rowOf (document, id, "control"));
            binding.target = rowOf (document, id, "target");
            binding.scale.inLow = numberOf (document, id, "inLow", 0.0);
            binding.scale.inHigh = numberOf (document, id, "inHigh", 1.0);
            binding.scale.ownRange = flagOf (document, id, "ownRange", true);

            /*  THE CURVE (§162): own, a line, a fader's dB. A show written before
                the row said a line by ownRange off, which still means one. */
            if (const auto curve = rowOf (document, id, "curve"); curve == "linear")
                binding.scale.curve = Curve::linear;
            else if (curve == "faderDb")
                binding.scale.curve = Curve::faderDb;
            else
                binding.scale.curve = binding.scale.ownRange ? Curve::own : Curve::linear;

            binding.scale.ownRange = binding.scale.curve == Curve::own;
            binding.scale.outLow = numberOf (document, id, "outLow", 0.0);
            binding.scale.outHigh = numberOf (document, id, "outHigh", 1.0);
            binding.scale.invert = flagOf (document, id, "invert", false);
            binding.scale.speed = numberOf (document, id, "speed", 0.5);
            binding.scale.deadZone = numberOf (document, id, "deadZone", 0.1);
            binding.pickup = flagOf (document, id, "pickup", true);

            //  A surface's fader has a motor: it is sent the value, and picks nothing up (§162).
            if (binding.source == Source::strip)
                binding.pickup = false;
            binding.feedback = flagOf (document, id, "feedback", false);
            binding.command = commandOf (rowOf (document, id, "command"));
            binding.fromCue = rowOf (document, id, "fromCue");

            index->bindings.push_back (std::move (binding));
        }

        return index;
    }

    const Binding* BindingIndex::find (const std::string& id) const
    {
        for (const auto& binding : bindings)
            if (binding.id == id)
                return &binding;

        return nullptr;
    }

    std::optional<MidiArrival> decodeMidi (const std::uint8_t* bytes, std::size_t size) noexcept
    {
        if (bytes == nullptr || size < 2)
            return std::nullopt;

        const auto status = bytes[0] & 0xF0;
        MidiArrival arrival;
        arrival.channel = (bytes[0] & 0x0F) + 1;

        switch (status)
        {
            case 0x90:
                if (size < 3)
                    return std::nullopt;

                //  A note-on of velocity nought is a note-off.
                arrival.kind = bytes[2] == 0 ? MidiArrival::Kind::noteOff : MidiArrival::Kind::noteOn;
                arrival.number = bytes[1] & 0x7F;
                arrival.value = bytes[2] & 0x7F;
                return arrival;

            case 0x80:
                if (size < 3)
                    return std::nullopt;

                arrival.kind = MidiArrival::Kind::noteOff;
                arrival.number = bytes[1] & 0x7F;
                arrival.value = 0;
                return arrival;

            case 0xB0:
                if (size < 3)
                    return std::nullopt;

                arrival.kind = MidiArrival::Kind::controlChange;
                arrival.number = bytes[1] & 0x7F;
                arrival.value = bytes[2] & 0x7F;
                return arrival;

            case 0xD0:
                arrival.kind = MidiArrival::Kind::channelPressure;
                arrival.value = bytes[1] & 0x7F;
                return arrival;

            case 0xE0:
                if (size < 3)
                    return std::nullopt;

                arrival.kind = MidiArrival::Kind::pitchBend;
                arrival.value = (bytes[1] & 0x7F) | ((bytes[2] & 0x7F) << 7);
                return arrival;

            default:
                return std::nullopt;
        }
    }

    std::vector<const Binding*> matchMidi (const BindingIndex& index, const std::string& port,
                                           const MidiArrival& arrival)
    {
        std::vector<const Binding*> out;

        for (const auto& binding : index.bindings)
        {
            if (! binding.enabled || binding.source != Source::midi)
                continue;

            if (! binding.port.empty() && binding.port != port)
                continue;

            if (binding.channel != 0 && binding.channel != arrival.channel)
                continue;

            auto fits = false;

            switch (binding.type)
            {
                case MidiType::controlChange:
                    fits = arrival.kind == MidiArrival::Kind::controlChange && arrival.number == binding.number;
                    break;

                case MidiType::controlChange14:
                    fits = arrival.kind == MidiArrival::Kind::controlChange
                             && (arrival.number == binding.number || arrival.number == binding.number + 32);
                    break;

                case MidiType::noteVelocity:
                    fits = arrival.number == binding.number
                             && (arrival.kind == MidiArrival::Kind::noteOn
                                   || (arrival.kind == MidiArrival::Kind::noteOff && binding.control == Control::command));
                    break;

                case MidiType::pitchBend:
                    fits = arrival.kind == MidiArrival::Kind::pitchBend;
                    break;

                case MidiType::channelPressure:
                    fits = arrival.kind == MidiArrival::Kind::channelPressure;
                    break;
            }

            if (fits)
                out.push_back (&binding);
        }

        return out;
    }

    std::vector<const Binding*> matchOsc (const BindingIndex& index, const std::string& address)
    {
        std::vector<const Binding*> out;

        for (const auto& binding : index.bindings)
            if (binding.enabled && binding.source == Source::osc && ! binding.address.empty()
                  && binding.address == address)
                out.push_back (&binding);

        return out;
    }

    double midiFraction (MidiType type, int value) noexcept
    {
        const auto wide = type == MidiType::controlChange14 || type == MidiType::pitchBend;
        const auto top = wide ? 16383.0 : 127.0;

        return std::clamp (static_cast<double> (value) / top, 0.0, 1.0);
    }
}

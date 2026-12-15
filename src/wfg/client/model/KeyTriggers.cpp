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

#include <wfg/client/model/KeyTriggers.h>

#include <wfg/client/model/Problems.h>
#include <wfg/client/model/Text.h>
#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/cue/KeyChord.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/tree/Node.h>
#include <wfg/engine/tree/TreeSnapshot.h>

namespace wfg::client::model
{
    std::vector<KeyTrigger> readKeyTriggers (const tree::TreeSnapshot& snapshot)
    {
        std::vector<KeyTrigger> out;

        constexpr std::string_view prefix = "/godot/trigger/";
        constexpr std::string_view kindRow = "/kind";

        for (const auto* node : snapshot.all())
        {
            const std::string_view address = node->address;

            if (address.size() <= prefix.size() + kindRow.size()
                  || address.substr (0, prefix.size()) != prefix
                  || address.substr (address.size() - kindRow.size()) != kindRow
                  || (text (node) != "key" && text (node) != "deck"))
                continue;

            KeyTrigger trigger;
            trigger.id = std::string (address.substr (prefix.size(), address.size() - prefix.size() - kindRow.size()));

            const auto base = std::string (prefix) + trigger.id + "/";
            trigger.cue = text (snapshot, base + "cue");
            trigger.key = text (snapshot, base + "key");
            trigger.enabled = flag (snapshot, base + "enabled") != Flag::no;
            trigger.kind = text (node);

            if (trigger.kind == "deck")
            {
                trigger.surface = text (snapshot, base + "surface");
                trigger.button = static_cast<int> (osc::parseDouble (text (snapshot, base + "button")).value_or (0.0));
                trigger.surfaceName = text (snapshot, "/godot/surface/" + trigger.surface + "/name");
            }

            out.push_back (std::move (trigger));
        }

        return out;
    }

    std::vector<std::string> triggersForKey (const std::vector<KeyTrigger>& triggers, std::string_view key)
    {
        std::vector<std::string> out;

        if (key.empty() || cue::isReservedChord (key))
            return out;

        for (const auto& trigger : triggers)
            if (trigger.enabled && trigger.kind == "key" && trigger.key == key)
                out.push_back (trigger.id);

        return out;
    }

    const KeyTrigger* keyTriggerOf (const std::vector<KeyTrigger>& triggers, const std::string& cueId)
    {
        for (const auto& trigger : triggers)
            if (trigger.cue == cueId)
                return &trigger;

        return nullptr;
    }

    void addKeyLine (Inspection& inspection, const std::vector<KeyTrigger>& triggers)
    {
        if (inspection.count != 1 || inspection.cueId.empty())
            return;

        Field field;
        field.name = "key";
        field.label = "Key";
        field.control = Control::keyCapture;
        field.writable = true;
        field.description = "The key that fires this cue, on this computer and on the page, or a key of a"
                            " Stream Deck: press the button, then the key. On a cue of a show list it is a"
                            " GO from this cue - the cue fires and the standby moves past it. A hold member"
                            " plays while the key is down.";

        if (const auto* trigger = keyTriggerOf (triggers, inspection.cueId))
        {
            field.address = "/godot/trigger/" + trigger->id + "/key";
            field.value = trigger->kind == "deck"
                            ? (trigger->surfaceName.empty() ? std::string ("Stream Deck") : trigger->surfaceName)
                                + " key " + std::to_string (trigger->button + 1)
                            : trigger->key;
        }

        inspection.blocks.push_back ({ "key", { std::move (field) } });
    }

    //==============================================================================
    bool onABank (const tree::TreeSnapshot& snapshot, const std::string& cueId)
    {
        const auto modeOf = [&snapshot] (const std::string& id)
        {
            return cue::GroupMode { text (snapshot, "/godot/cue/" + id + "/mode"), {} };
        };

        auto bank = text (snapshot, "/godot/cue/" + cueId + "/parent");

        //  A clip of a pool is pressed through its bank as the pool is (§168, BRA).
        if (! bank.empty() && text (snapshot, "/godot/cue/" + bank + "/kind") == "group" && cue::isPool (modeOf (bank)))
            bank = text (snapshot, "/godot/cue/" + bank + "/parent");

        return ! bank.empty() && text (snapshot, "/godot/cue/" + bank + "/kind") == "group"
                 && cue::isSampler (modeOf (bank));
    }

    void addSoundLines (Inspection& inspection, const tree::TreeSnapshot& snapshot, const ObjectIndex& index)
    {
        if (inspection.count != 1 || inspection.cueId.empty())
            return;

        std::vector<const ObjectIndex::Heard*> own;

        for (const auto& heard : index.soundTriggers)
            if (heard.cue == inspection.cueId)
                own.push_back (&heard);

        /*  THE DOOR (namespace draft §168): a cue of a bank with no sound
            trigger yet is offered what it could listen to, in a drawer that
            starts shut - most pads are pressed by a hand, and a drawer of one
            row on each would be in the way. */
        if (own.empty())
        {
            if (! onABank (snapshot, inspection.cueId))
                return;

            Field field;
            field.name = "source";
            field.label = "listens to";
            field.control = Control::soundSource;
            field.writable = true;
            field.choices = soundSourceChoices (snapshot, {});
            field.description = "A sound that presses this cue: a level crossing upwards on an input, an aux or an"
                                " output presses it, as a pad does, and falling back below a lower level lets it go."
                                " Choosing what it listens to makes the cue a sound trigger.";

            inspection.blocks.push_back ({ "sound trigger", { std::move (field) }, true });
            return;
        }

        auto count = 0;

        for (const auto* heard : own)
        {
            const auto trigger = inspectTrigger (snapshot, heard->id);

            if (trigger.blocks.empty())
                continue;

            /*  ITS SOUND'S ROWS: whether it listens and its three, in the
                trigger's order. Its kind is not asked here - this drawer is the
                cue's sound; a trigger made something else is the page's - nor
                the rows of the kinds it is not, which the trigger's own
                inspection greys. */
            Block block { ++count == 1 ? std::string ("sound trigger") : "sound trigger " + std::to_string (count), {} };

            for (const auto& field : trigger.blocks.front().fields)
            {
                if (field.name == "kind" || ! field.applies)
                    continue;

                block.fields.push_back (field);

                //  A trigger's `enabled` beside the cue's own: worded as what it does. Mine, owed.
                if (field.name == "enabled")
                    block.fields.back().label = "listening";
            }

            /*  THE METER UNDER ITS TWO LEVELS, read with the inspector's own
                refresh and no faster: the peak follower's loudest over the
                last tick, published whether or not the bank is armed (BRJ). */
            {
                Field meter;
                meter.name = "meter";
                meter.label = "hears";
                meter.control = Control::levelMeter;
                meter.address = "/godot/trigger/" + heard->id + "/meter";
                meter.value = text (snapshot, meter.address);
                meter.unit = "dB";
                meter.description = "What it hears now, -60 to 0 dB: the solid mark is where it presses, the hollow"
                                    " one where it is ready again. Drag a mark to set its level.";

                block.fields.push_back (std::move (meter));
            }

            /*  WHAT THE ENGINE SAYS IS WRONG WITH IT (namespace draft §168), in
                words on its own drawer as on the cue's row: the problems' words,
                each sentence in the tooltip. */
            if (! heard->problems.empty())
            {
                Field said;
                said.name = "problem";
                said.label = "problem";

                for (const auto& problem : heard->problems)
                {
                    said.value += (said.value.empty() ? "" : ", ") + problem.word;
                    said.description += (said.description.empty() ? "" : "\n") + problem.sentence;
                }

                block.fields.push_back (std::move (said));
            }

            inspection.blocks.push_back (std::move (block));
        }
    }
}

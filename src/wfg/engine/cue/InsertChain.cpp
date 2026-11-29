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

#include <wfg/engine/cue/InsertChain.h>

#include <wfg/engine/cue/ShowWalk.h>

#include <algorithm>

namespace wfg::cue
{
    InsertChain chainOf (int fileChannels, int trackChannels,
                         const std::vector<bool>& switchedIn, const std::vector<InsertShape>& shapes)
    {
        InsertChain out;
        const auto voice = std::max (1, trackChannels);
        auto width = std::clamp (fileChannels, 1, voice);

        for (std::size_t slot = 0; slot < switchedIn.size(); ++slot)
        {
            InsertStep step;
            step.switchedIn = switchedIn[slot];

            if (step.switchedIn)
            {
                const auto shape = slot < shapes.size() ? shapes[slot] : InsertShape {};

                if (! shape.known)
                {
                    /*  Nothing said yet: counted as taking the cue at its width,
                        which is how wide the voice stays - silent, the lane not
                        called (CU), until the plugin is up and says. */
                    step.feed = width;
                    step.back = width;
                }
                else if (width > shape.inputs)
                {
                    step.dryWhy = "this cue is " + std::to_string (width) + " channels wide here and the plugin takes "
                                  + std::to_string (shape.inputs) + ": it plays dry";
                }
                else if (shape.outputs < width)
                {
                    step.dryWhy = "the plugin gives back " + std::to_string (shape.outputs) + " channels and this cue is "
                                  + std::to_string (width) + " wide here: it plays dry rather than narrower";
                }
                else
                {
                    /*  WIDER ONLY WHEN THE CUE FILLS THE PLUGIN'S INPUTS - all of
                        them, or a mono cue fed into every one. A stereo cue in
                        the first two inputs of a plugin as wide as an eight-
                        channel voice comes back stereo: its other outputs are
                        what silence made, and taking them would fold the cue
                        down at a quarter wherever it is sent. */
                    step.feed = width;
                    step.back = width == shape.inputs || width == 1 ? std::min (shape.outputs, voice) : width;
                    width = step.back;
                    out.latencySamples += shape.latencySamples;
                }
            }

            out.steps.push_back (std::move (step));
        }

        out.channels = width;
        return out;
    }

    std::vector<std::string> ownChainOf (const juce::ValueTree& mediaCue)
    {
        std::vector<std::string> inSet;

        for (const auto entry : mediaCue.getRoot().getChildWithName ("Audio").getChildWithName ("Plugins"))
            if (entry.hasType ("Plugin"))
                inSet.push_back (entry.getProperty ("id").toString().toStdString());

        std::vector<std::string> out;

        for (const auto child : mediaCue)
        {
            if (! child.hasType ("Fx") || static_cast<int> (out.size()) >= insertPlacesAtMost)
                continue;

            const auto entryId = child.getProperty ("plugin").toString().toStdString();

            if (std::find (inSet.begin(), inSet.end(), entryId) != inSet.end()
                  && std::find (out.begin(), out.end(), entryId) == out.end())
                out.push_back (entryId);
        }

        return out;
    }

    std::vector<InsertShape> shapesOf (const std::vector<std::string>& slotIds, const plugin::PluginTable* table)
    {
        std::vector<InsertShape> out (slotIds.size());

        if (table == nullptr)
            return out;

        for (std::size_t slot = 0; slot < slotIds.size(); ++slot)
        {
            const auto status = table->statusOf (slotIds[slot]);

            if (status.state == "loaded" && status.inputs > 0 && status.outputs > 0)
                out[slot] = { true, status.inputs, status.outputs, status.latencySamples };
        }

        return out;
    }

    namespace
    {
        /*  A child of `Audio` by its container's element and its own id. */
        juce::ValueTree audioChild (const juce::ValueTree& anyNode, const char* container,
                                    const char* element, const juce::String& id)
        {
            if (id.isEmpty())
                return {};

            for (const auto holder : anyNode.getRoot().getChildWithName ("Audio"))
                if (holder.hasType (container))
                    for (const auto child : holder)
                        if (child.hasType (element) && child.getProperty ("id").toString() == id)
                            return child;

            return {};
        }
    }

    int sourceChannelsOf (const juce::ValueTree& cue)
    {
        static const Reader schema;

        if (cue.hasType ("Mic"))
        {
            const auto input = audioChild (cue, "Inputs", "Input", cue.getProperty ("input").toString());
            return input.isValid() ? std::max (1, static_cast<int> (schema.integer (input, "input", "width"))) : 1;
        }

        /*  AN AUX (namespace draft §93): what it takes in - one channel for a
            mono aux and a mono-to-stereo one, two for a stereo one. */
        if (cue.hasType ("Channel"))
            return schema.text (cue, "rackChannel", "class") == "stereo" ? 2 : 1;

        /*  A PAD ON THE LIVE TAKE (namespace draft §105): a take is two wide,
            whatever the file it does not play says. */
        if (cue.hasType ("Media") && cue.getProperty ("take").toString().isNotEmpty())
            return 2;

        /*  MIXED DOWN (namespace draft 156, BMM): one channel or two from the
            head of its voice on, whatever its file has - so its chain, its
            direct out and its sends meet a mono or a stereo cue. With no
            grid yet it is still its file's width, and refused as that. */
        if (const auto mix = mixdownOf (cue); mix.on())
            return mix.width;

        return static_cast<int> (schema.integer (cue, "media", "channels"));
    }

    audio::MixdownSettings mixdownOf (const juce::ValueTree& cue)
    {
        static const Reader schema;

        audio::MixdownSettings out;

        if (multichannelOf (cue) != MultiMode::mixdown)
            return out;

        const auto width = std::clamp (static_cast<int> (schema.integer (cue, "media", "mixdownWidth")), 1, 2);

        juce::StringArray tokens;
        tokens.addTokens (cue.getProperty ("mixdown").toString(), " ", {});
        tokens.removeEmptyStrings();

        if (tokens.isEmpty() || tokens.size() % width != 0)
            return out;

        out.width = width;
        out.inputs = tokens.size() / width;
        out.gains.reserve (static_cast<std::size_t> (tokens.size()));

        //  JUCE's own reading of a number, which is no locale's.
        for (const auto& token : tokens)
            out.gains.push_back (static_cast<float> (token.getDoubleValue()));

        return out;
    }

    MultiMode multichannelOf (const juce::ValueTree& cue)
    {
        static const Reader schema;

        if (! cue.hasType ("Media"))
            return MultiMode::off;

        const auto word = schema.text (cue, "media", "multichannel");

        return word == "matrix" ? MultiMode::matrix
             : word == "mixdown" ? MultiMode::mixdown
                                 : MultiMode::off;
    }

    int fileChannelsOf (const juce::ValueTree& cue)
    {
        static const Reader schema;

        return cue.hasType ("Media") ? static_cast<int> (schema.integer (cue, "media", "channels")) : 0;
    }

    int voiceChannelsFor (const juce::ValueTree& showRoot)
    {
        static const Reader schema;

        const auto audio = showRoot.getChildWithName ("Audio");

        /*  Through the schema's default, as every read of this row is: the
            canonical writer leaves out a value equal to it. */
        const auto declared = std::max (1, static_cast<int> (audio.getProperty ("channelsPerTrack", 2)));

        auto matrixWidth = 0;

        for (const auto bus : audio)
            if (bus.hasType ("Bus") && bus.getProperty ("kind").toString() == "matrix")
                matrixWidth = static_cast<int> (schema.integer (bus, "bus", "width"));

        if (matrixWidth <= 0)
            return std::min (declared, voiceChannelsAtMost);

        /*  What fits of each: its file's channels, from the output it
            starts at to the matrix's last. */
        auto widest = 0;

        const auto walk = [&widest, matrixWidth] (const juce::ValueTree& at, auto&& recurse) -> void
        {
            for (const auto child : at)
            {
                if (multichannelOf (child) == MultiMode::matrix)
                {
                    const auto start = std::max (0, static_cast<int> (schema.integer (child, "media", "matrixStart")) - 1);
                    widest = std::max (widest, std::min (fileChannelsOf (child), std::max (0, matrixWidth - start)));
                }

                recurse (child, recurse);
            }
        };

        walk (showRoot.getChildWithName ("Lists"), walk);

        return std::clamp (std::max (declared, widest), 1, voiceChannelsAtMost);
    }

    InsertChain chainOfCue (const juce::ValueTree& cue, const plugin::PluginTable* table, int trackChannels)
    {
        static const Reader schema;

        /*  A MIC CUE'S CHAIN IS ITS CHANNEL'S (Phase 9b): the plugins as the
            graph built that channel - as declared, with no graph - its own
            inserts switched in or not, its input's width at the head, on a
            track two channels wide whatever the class. */
        if (cue.hasType ("Mic") || cue.hasType ("Channel"))
        {
            /*  And an aux's is its own (namespace draft §93): the channel is the
                thing that carries the Fx. */
            const auto channel = cue.hasType ("Channel")
                                   ? cue
                                   : audioChild (cue, "Rack", "Channel", cue.getProperty ("channel").toString());
            const auto channelId = channel.getProperty ("id").toString().toStdString();

            std::vector<std::string> declared;

            for (const auto entry : channel)
                if (entry.hasType ("Plugin"))
                    declared.push_back (entry.getProperty ("id").toString().toStdString());

            const auto slots = table != nullptr && table->rackBuilt (channelId) ? table->builtRackOf (channelId)
                                                                                : declared;
            std::vector<bool> switchedIn (slots.size(), false);

            for (std::size_t slot = 0; slot < slots.size(); ++slot)
            {
                if (std::find (declared.begin(), declared.end(), slots[slot]) == declared.end())
                    continue;

                for (const auto child : cue)
                    if (child.hasType ("Fx") && child.getProperty ("plugin").toString().toStdString() == slots[slot])
                    {
                        switchedIn[slot] = schema.flag (child, "fx", "enabled");
                        break;
                    }
            }

            return chainOf (sourceChannelsOf (cue), rackTrackChannels, switchedIn, shapesOf (slots, table));
        }

        /*  A MEDIA CUE'S CHAIN IS ITS OWN (namespace draft §133, stage 4): its
            inserts in the order of its Fx children, a step for each. */
        const auto slots = ownChainOf (cue);
        std::vector<bool> switchedIn (slots.size(), false);

        for (std::size_t slot = 0; slot < slots.size(); ++slot)
        {
            for (const auto child : cue)
                if (child.hasType ("Fx") && child.getProperty ("plugin").toString().toStdString() == slots[slot])
                {
                    switchedIn[slot] = schema.flag (child, "fx", "enabled");
                    break;
                }
        }

        //  As wide as it is at the head of its voice: its file's channels, or its mixdown's one or two.
        const auto mix = mixdownOf (cue);

        return chainOf (mix.on() ? mix.width : static_cast<int> (schema.integer (cue, "media", "channels")),
                        trackChannels, switchedIn, shapesOf (slots, table));
    }
}

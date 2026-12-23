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

#include <wfg/client/model/Take.h>

#include <wfg/client/model/Rack.h>
#include <wfg/client/model/Ranges.h>
#include <wfg/client/model/Text.h>
#include <wfg/client/model/TimeText.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace wfg::client::model
{
    namespace
    {
        /*  A number off the tree's own text, never a locale question - and
            never a throw on a malformed reading. `reading` rather than `text`
            for OutputList's reason: GCC's -Wshadow. */
        double numberOf (const std::string& reading, double fallback)
        {
            return osc::parseDouble (reading).value_or (fallback);
        }

        std::string layersWords (int count)
        {
            return std::to_string (count) + (count == 1 ? " layer" : " layers");
        }
    }

    TakeReading readTake (const tree::TreeSnapshot& snapshot, const std::string& cueId)
    {
        TakeReading reading;
        reading.cueId = cueId;

        const auto base = "/godot/cue/" + cueId + "/";

        const auto kind = text (snapshot, base + "kind");

        /*  A PAD (namespace draft 181): a sound whose `take` names the channel
            whose live take it plays. The panel opens on it as on a mic cue,
            on that channel's take. */
        const auto padChannel = kind == "media" ? text (snapshot, base + "take") : std::string {};
        reading.pad = ! padChannel.empty();

        if (kind != "mic" && ! reading.pad)
        {
            reading.notice = "Only a mic cue on a sampling channel has a take.";
            return reading;
        }

        reading.channelId = reading.pad ? padChannel : text (snapshot, base + "channel");

        if (reading.channelId.empty())
        {
            reading.notice = "This mic cue plays through no FX rack, so there is no take to show.";
            return reading;
        }

        const auto slot = "/godot/slot/" + reading.channelId + "/";
        reading.channelName = text (snapshot, slot + "name");

        if (reading.channelName.empty())
            reading.channelName = reading.channelId;

        reading.capacity = numberOf (text (snapshot, slot + "takeSeconds"), 0.0);

        if (reading.capacity <= 0.0)
        {
            reading.notice = reading.pad
                               ? reading.channelName + " records no take, so this pad has nothing to play: give it"
                                 " a longest take in Show settings > Rack, then Load now."
                               : reading.channelName + " records nothing: give it a longest take in the"
                                 " Rack tab, then Load now.";
            return reading;
        }

        reading.present = true;

        /*  THE PAD'S OWN: its first range is its slice, as the engine reads it
            (`Runner::takeSliceOf`), and that range's `loops` how many times. */
        if (reading.pad)
            if (const auto ranges = readRanges (snapshot, cueId); ! ranges.empty())
            {
                const auto& slice = ranges.front();

                reading.rangeId = slice.id;
                reading.sliceIn = slice.in;
                reading.sliceOut = slice.out;
                reading.sliceToEnd = slice.toEnd;
                reading.passes = slice.loops;
            }

        if (const auto word = text (snapshot, slot + "take"); ! word.empty())
            reading.state = word;

        reading.length = numberOf (text (snapshot, slot + "takeLength"), 0.0);
        reading.layers = static_cast<int> (numberOf (text (snapshot, slot + "takeLayers"), 0.0));
        reading.maxLayers = static_cast<int> (numberOf (text (snapshot, slot + "layers"), 4.0));
        reading.loopIn = numberOf (text (snapshot, slot + "loopIn"), 0.0);
        reading.loopOut = numberOf (text (snapshot, slot + "loopOut"), 0.0);
        reading.playhead = numberOf (text (snapshot, slot + "playhead"), 0.0);
        reading.problem = text (snapshot, slot + "takeProblem");

        /*  WHO HOLDS THE CHANNEL, and whether what holds it is a mic cue
            sounding - the engine's own test for Rec, Loop and a layer. */
        reading.holderRun = text (snapshot, slot + "holder");

        if (! reading.holderRun.empty())
        {
            const auto run = "/godot/run/" + reading.holderRun + "/";
            const auto holderCue = text (snapshot, run + "cue");

            reading.holderName = shownCueName (snapshot, holderCue);
            reading.channelSounds = text (snapshot, run + "kind") == "mic"
                                      && text (snapshot, run + "state") == "playing";
        }

        if (const auto word = text (snapshot, base + "onGo"); ! word.empty())
            reading.onGo = word;

        reading.through = isYes (flag (snapshot, base + "through"));
        reading.keeping = isYes (flag (snapshot, slot + "keeping"));
        reading.kept = text (snapshot, slot + "kept");
        reading.locked = isYes (flag (snapshot, "/godot/document/locked"));
        return reading;
    }

    std::string passesWords (int passes)
    {
        return passes == 0 ? std::string ("for ever, until it is stopped")
             : passes == 1 ? std::string ("once")
                           : std::to_string (passes) + " times";
    }

    double padEdgeSeconds (const TakeReading& take, bool inPoint, double wanted)
    {
        constexpr auto apart = 0.01;
        const auto end = take.length > 0.0 ? take.length : take.sliceEnd();

        if (inPoint)
            return std::clamp (wanted, 0.0, std::max (0.0, take.sliceEnd() - apart));

        return std::clamp (wanted, take.sliceIn + apart, std::max (take.sliceIn + apart, end));
    }

    std::string takePanelWords (const TakeReading& take)
    {
        if (! take.present)
            return take.notice;

        /*  A PAD SAYS WHAT IT PLAYS (namespace draft 181): which part of whose
            take, and how many times - the three buttons' state in words, since
            a lit button alone would be colour saying it (PRD 4.8). */
        if (take.pad)
        {
            const auto whose = take.channelName + "'s take";
            const auto unclosed = take.state == "empty" || take.state == "recording";

            auto line = "Plays " + (take.wholeTake() || (unclosed && take.sliceToEnd)
                                         ? "the whole of " + whose
                                         : tenthsOfSeconds (take.sliceIn) + " to "
                                               + (take.sliceToEnd && unclosed ? std::string ("the end")
                                                                          : tenthsOfSeconds (take.sliceEnd()))
                                               + " of " + whose)
                         + ", " + passesWords (take.passes) + ".";

            if (take.state == "empty")
                line += " No take yet: it plays silence until " + take.channelName + " has recorded one.";
            else if (take.state == "recording")
                line += " The take is still recording: it plays what there is when it is fired.";

            if (take.locked)
                line += " The show is locked: unlock it to change the slice or the repeats.";

            return line;
        }

        std::string said;

        if (take.state == "empty")
            said = "Empty: Rec records up to " + secondsWords (take.capacity) + ".";
        else if (take.state == "recording")
            said = "Recording, up to " + secondsWords (take.capacity) + ": Rec again loops it.";
        else if (take.state == "looping")
            said = "Looping " + tenthsOfSeconds (take.length) + ", "
                   + std::to_string (take.layers) + " of " + layersWords (take.maxLayers) + " on it.";
        else if (take.state == "overdubbing")
            said = "Laying a layer on " + tenthsOfSeconds (take.length) + ": Rec again closes it.";
        else if (take.state == "held")
            said = "Held: " + tenthsOfSeconds (take.length) + ", silent until Rec or Loop.";
        else
            said = take.state;

        /*  EVERY LAYER IN USE - §19.3's sentence, which the engine's refusal
            of the next Rec does not say anywhere a hand would see. */
        if (take.layersFull() && (take.state == "looping" || take.state == "held"))
            said += " " + take.channelName + " holds its " + layersWords (take.maxLayers) + ": Undo one or Clear.";

        /*  AND WHAT KEEP DID: writing now, or the file it wrote last. */
        if (take.keeping)
            said += " Keeping it as a file...";
        else if (! take.kept.empty())
            said += " Kept as " + take.kept + ".";

        if (! take.problem.empty())
            said += " " + take.problem + (take.problem.back() == '.' ? "" : ".");

        return said;
    }

    std::string takePressWhy (const TakeReading& take)
    {
        //  A pad records nothing (namespace draft 181): it has no Rec to explain.
        if (! take.present || take.channelSounds || take.pad)
            return {};

        if (take.holderRun.empty())
            return "Nothing sounds on " + take.channelName + ": GO a mic cue on it to record.";

        return (take.holderName.empty() ? std::string ("The cue holding it") : take.holderName)
               + " holds " + take.channelName + " and is not sounding yet.";
    }

    std::string takeNextStep (const TakeReading& take)
    {
        if (! take.present)
            return {};

        const auto& state = take.state;

        if (take.pad)
        {
            if (state == "empty")
                return "Nothing to play yet: GO a mic cue on " + take.channelName + " and press Rec in its Take panel.";

            if (take.locked)
                return "Fire it from a sampler group, a cart or a key.";

            return std::string (take.mayDragSlice() ? "Drag the in and out edges to choose the slice. " : "")
                     + "Once, Repeat or For ever say how it plays. Fire it from a sampler group, a cart or a key.";
        }

        if (! take.channelSounds)
        {
            if (! take.hasTake())
                return "Step 1: GO a mic cue on " + take.channelName + ". Then Rec starts a take.";

            return "GO a mic cue on " + take.channelName + " to loop this take or add to it."
                   " Pad from loop and Keep work as it is.";
        }

        if (state == "empty")
            return "Step 2: Rec starts the take. Rec again will close it and loop it.";

        if (state == "recording")
            return "Step 2: Rec again closes the take and loops it. Undo abandons it.";

        if (state == "overdubbing")
            return "Step 3: Rec again closes the layer. Undo abandons it.";

        const auto rest = std::string (" Step 4: drag the in and out edges to loop a part; Pad from loop makes a cue"
                                       " that plays that part.");

        if (state == "held")
            return "Loop plays it again; Rec loops it and lays a layer." + rest;

        if (take.layersFull())
            return "Undo takes the last layer off." + rest;

        return "Step 3: Rec lays a layer on top." + rest;
    }

    std::string takeHelpWords()
    {
        return "SAMPLING LIVE ON A CHANNEL\n"
               "1  GO a mic cue that plays through this FX rack. Rec, Loop and Overdub record what it hears,\n"
               "    so they wait for one to sound.\n"
               "2  Rec starts the take. Rec again closes it, and it loops at once.\n"
               "3  Rec while it loops lays a layer on top; Rec again closes the layer.\n"
               "    Undo takes the last layer off. Clear empties the channel.\n"
               "4  Drag the in and out edges to loop a part of the take. It plays on as you move them.\n"
               "5  The take outlives its mic cue: it is then held, silent. GO a mic cue on the channel again\n"
               "    and Loop plays it. That cue's onGo says what its GO does with the take: wait, loop it, or clear it.\n"
               "\n"
               "PLAYING SLICES OF THE TAKE, AND LAYERING THEM\n"
               "\xe2\x80\xa2  Pad from loop makes a cue that plays the take between the two edges, once.\n"
               "    Move the edges and press it again for another slice: each pad keeps its own.\n"
               "\xe2\x80\xa2  Pick a pad and open its Take panel: drag its edges to move its slice,\n"
               "    and choose Once, Repeat or For ever. Slice from loop gives it the loop's points.\n"
               "\xe2\x80\xa2  Put pads in a sampler group to play them from pads and faders, in a cart, or give one a key.\n"
               "    Each pad is a sound of its own, so several play together, over the loop.\n"
               "\n"
               "KEEPING IT\n"
               "\xe2\x80\xa2  The take stays until Clear, or until the show is closed. Keep writes it with its layers\n"
               "    as a file in the show; Keep as cue also adds a cue that loops that file.\n"
               "\xe2\x80\xa2  The pads then play the kept file, with the same slices.\n"
               "\n"
               "A plugin set \"before the recorder\" is recorded into the take; one \"after the player\" is heard\n"
               "on the loop only (Show settings > Rack). On a controller, the transport's Rec is this Rec\n"
               "on the cue it is aimed at, and its Loop key puts the loop's in, out and slide on the knobs.";
    }

    std::string loopPointAddress (const std::string& channelId, bool inPoint)
    {
        return "/godot/slot/" + channelId + (inPoint ? "/loopIn" : "/loopOut");
    }

    std::string tenthsOfSeconds (double seconds)
    {
        //  In the show's format (§151, BKM): `0:12.3`.
        if (clockShown())
            return clockTime (std::max (0.0, seconds), 1);

        const auto tenths = std::llround (std::max (0.0, seconds) * 10.0);
        return std::to_string (tenths / 10) + "." + std::to_string (tenths % 10) + " s";
    }
}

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
    A SAMPLING CHANNEL'S TAKE, AS THE TAKE PANEL READS IT (Phase 9c, stage
    9c.4, namespace draft §19.7).

    A MIC CUE'S, NOT A CHANNEL'S. The panel opens on the cue somebody picked,
    as every editor at the foot does, and reads the take of the channel that
    cue plays through: the take belongs to the channel for the session (§19.3),
    so a later mic cue on the same channel opens on the same take - scene 5
    finding the loop of scene 2 is what the picture shows.

    EVERYTHING IS READ, NEVER WORKED OUT: the state word, the length, the
    layers, the points and the playhead are the channel's rows, which the
    engine's account of the take publishes; the recorder's size and layer
    count are the channel's own. The peaks are not here: they come through the
    third door (audio/TakePictures.h), and the panel lays them under this.

    WHETHER THE CUE CAN PRESS. Rec, Loop and a layer record a cue's input, so
    the engine refuses them `not-running` unless a mic cue is sounding on the
    channel; the panel says which cue holds it, so a greyed Rec is explained
    rather than a mystery. Undo and Clear need no cue.

    AND A PAD'S (namespace draft 181). A pad is a sound whose `take` names the
    channel: the panel opens on it too, on the same picture, and what it reads
    beside the take is the pad's own - the slice it plays, which is its first
    range, and how many times. Those are rows of the show, written through the
    ordinary doors and refused under the lock, where the loop's points are
    tonight's.

    std only, and a pure reading of the snapshot the window already holds.
*/

#include <string>

namespace wfg::tree { class TreeSnapshot; }

namespace wfg::client::model
{
    struct TakeReading
    {
        /** Whether this is a mic cue on a channel with a recorder; a sentence when it is not. */
        bool present = false;
        std::string notice;

        std::string cueId;
        std::string channelId;
        std::string channelName;

        /** empty, recording, looping, overdubbing or held: the channel's own word. */
        std::string state = "empty";

        /** The take's length, the longest the channel records, and where the loop is: seconds. */
        double length = 0.0;
        double capacity = 0.0;
        double loopIn = 0.0;
        double loopOut = 0.0;
        double playhead = 0.0;

        /** The layers on the take, and how many the channel keeps. */
        int layers = 0;
        int maxLayers = 0;

        /** The last thing the take refused or did by itself, in a sentence. */
        std::string problem;

        /*  WHO HOLDS THE CHANNEL: a run, the name of its cue, and whether it
            is a mic cue sounding - the engine's own test for Rec, Loop and a
            layer, which press the channel's take whichever mic cue holds it. */
        std::string holderRun;
        std::string holderName;
        bool channelSounds = false;

        /** The cue's own rows: what its GO does with a take, and whether its input is heard too. */
        std::string onGo = "wait";
        bool through = false;

        /*  KEEP (§19.8): whether a file is being written from the take now,
            the file the last Keep wrote, and whether the show is locked -
            which leaves Keep and refuses Keep as cue, a change of the show. */
        bool keeping = false;
        std::string kept;
        bool locked = false;

        /** Whether a Keep would be applied: a closed take, and no Keep still writing. */
        bool mayKeep() const noexcept
        {
            return present && state != "empty" && state != "recording" && ! keeping;
        }

        bool hasTake() const noexcept   { return state != "empty"; }

        /*  A PAD FROM THE LOOP (namespace draft §105): a change of the show, so
            not under the lock; any take there is, recording or closed. */
        bool mayPad() const noexcept    { return present && ! pad && hasTake() && ! locked; }
        bool isRecording() const noexcept { return state == "recording"; }
        bool layersFull() const noexcept { return maxLayers > 0 && layers >= maxLayers; }

        /*  A PAD ON THE TAKE (namespace draft 181): `cueId` is then a sound
            whose `take` is the channel, and these are its own - its first
            range, which is its slice, and how many times it plays it: one,
            a count, or nought for ever, as a range's `loops` says it. With no
            range, or one that runs to the end, it plays the whole take as far
            as it has got when it is fired. */
        bool pad = false;
        std::string rangeId;
        double sliceIn = 0.0;
        double sliceOut = 0.0;
        bool sliceToEnd = true;
        int passes = 1;

        /** Whether the pad plays the whole take: no range, or one from nought to the end. */
        bool wholeTake() const noexcept { return sliceToEnd && ! (sliceIn > 0.0); }

        /*  WHERE THE SLICE ENDS, AS IT IS DRAWN AND SAID: the take's end for
            one that runs to it, and never past a closed take's end. */
        double sliceEnd() const noexcept
        {
            if (sliceToEnd)
                return length;

            return length > 0.0 && sliceOut > length ? length : sliceOut;
        }

        /*  A CHANGE OF THE SHOW, so not under the lock - the slice dragged,
            Once, Repeat and For ever. A take still recording has no end to
            drag an edge against. */
        bool mayEditPad() const noexcept   { return present && pad && ! locked; }
        bool mayDragSlice() const noexcept { return mayEditPad() && state != "empty" && state != "recording" && length > 0.0; }

        /*  WHETHER THE LOOP'S POINTS WOULD GIVE THE PAD ANOTHER SLICE: a
            closed take, and points that are not the slice it has. */
        bool mayTakeLoop() const noexcept
        {
            const auto differs = [] (double a, double b) { return a - b > 0.0005 || b - a > 0.0005; };

            return mayDragSlice() && loopOut > loopIn
                && (rangeId.empty() || sliceToEnd || differs (sliceIn, loopIn) || differs (sliceOut, loopOut));
        }

        /*  HOW MUCH TIME THE PICTURE SPANS: the longest take while nothing is
            closed, so a recording grows across it from the left; the take
            itself once it is. */
        double span() const noexcept
        {
            return state == "empty" || state == "recording" ? capacity : length;
        }
    };

    TakeReading readTake (const tree::TreeSnapshot&, const std::string& cueId);

    /*  WHAT THE TAKE IS DOING, IN A SENTENCE - never a colour alone (PRD
        §4.8): "Recording, 3.2 s of 10 s." "Looping 4.2 s, 1 of 4 layers."
        "Held: 4.2 s, silent until Rec or Loop." And, when every layer is in
        use, §19.3's own sentence: "Looper holds its 4 layers: Undo one or
        Clear." */
    std::string takePanelWords (const TakeReading&);

    /*  WHY REC IS NOT OFFERED, or nothing when it is: nothing sounding on the
        channel, or another cue holding it. */
    std::string takePressWhy (const TakeReading&);

    /** The take's door for a point, which a drag or the master dial writes. */
    std::string loopPointAddress (const std::string& channelId, bool inPoint);

    /** Seconds to a tenth, locale-free: "4.2 s". */
    std::string tenthsOfSeconds (double seconds);

    /*  WHAT TO DO NEXT, IN ONE LINE under the picture (namespace draft 181;
        the author, 2026-12-23: "add guidance for using the live sampler in
        the UI"): the step the take is at, numbered as the card numbers them -
        GO a mic cue, Rec, Rec again, a layer, the edges, a pad. For a pad,
        what its panel is for. Nothing where the notice already says it. */
    std::string takeNextStep (const TakeReading&);

    /*  EVERY STEP, the card the panel's "?" opens: sampling on the channel,
        playing slices of the take from pads, and keeping it. UTF-8. The words
        are the implementer's, the author's to change. */
    std::string takeHelpWords();

    /*  HOW MANY TIMES A PAD PLAYS ITS SLICE, in words: "once", "3 times",
        "for ever, until it is stopped". */
    std::string passesWords (int passes);

    /*  WHAT A DRAG OF A PAD'S EDGE WRITES: the second it is let onto, kept
        inside the take and a hundredth of a second from the other edge - a
        slice turned inside out would be a gesture that refused itself. */
    double padEdgeSeconds (const TakeReading&, bool inPoint, double wanted);
}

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
    A media cue's level lane, as points somebody drags over its waveform
    (namespace draft §20.5).

    THE SAME RULES THE ENGINE JUDGES BY, restated because the boundary forbids
    reaching for them - `model/Curve`'s arrangement exactly: `doc::readLevelLane`
    is the one judge (the write door, `validate`, the Runner), `doc::` is a token
    this half of the program may not name, and the test that keeps the two
    honest asserts every string this writes against the real `readLevelLane`.

    WHAT MAKES A RUN OF DOUBLES A LANE:

      - they pair up as (seconds, level): seconds of the FILE from its start,
        and a level that is an offset on the cue's own (decision CZ);
      - the seconds are nought or more and climb strictly;
      - every level is one a cue may be written at, -120..12.

    NEITHER END IS FIXED, which is the difference from a fade's curve: a lane
    may start and stop anywhere in the file, and beyond its first and last
    points it holds what they say. An EMPTY list is no lane - the cue as
    written - and ONE point is a constant offset.

    THE VERTICAL AXIS IS A FADER'S (decision DD), `model/Fader`'s law, the one
    every strip in this window already moves on: unity high up, the bottom
    fifth for the sixty decibels nobody rides. A lane is a fader somebody drew
    over time, so it is drawn on the throw a hand already knows.

    NOTHING HERE WRITES. Each verb answers what the lane WOULD become, and the
    window sends it - one `node.set` of the whole list per gesture, on release.
*/

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace wfg::tree { class TreeSnapshot; }

namespace wfg::client::model
{
    /** One point: a second of the file, and the offset on the cue's level there. */
    struct LanePoint
    {
        double seconds = 0.0;
        double levelDb = 0.0;
    };

    /*  ONE CURVE COPIED (namespace draft §174, the author's, 2026-12-19: "copy/
        paste an automation curve from one send to another send"), kept by the
        window: what kind of curve it is - `level` for a cue's level or a
        send's, `pan` for a send's pan or balance, else the EQ's or dynamics'
        row (`eqB1Gain`) - what it was called and on which cue, and its points.
        It goes only onto a curve of the same kind (BTQ, his pick): the numbers
        are decibels on one, a lean on another, hertz on a third. */
    struct CurveClip
    {
        std::string kind;
        std::string name;
        std::string cueName;
        std::vector<LanePoint> points;
    };

    /** Whether a curve of `kind` takes the clip. */
    inline bool curveFits (const CurveClip& clip, const std::string& kind) { return ! clip.kind.empty() && clip.kind == kind; }

    /** The address a lane is written at: `/godot/cue/<id>/levelLane`. */
    std::string laneAddress (const std::string& cueId);

    /*  The address a SEND's lane is written at (namespace draft §28):
        `/godot/send/<id>/levelLane`. The same rules, on a send's level. */
    std::string sendLaneAddress (const std::string& sendId);

    /*  The address a send's PAN lane is written at (namespace draft 152):
        `/godot/send/<id>/panLane` - offsets within -1..1 on its lean. */
    std::string panLaneAddress (const std::string& sendId);

    /*  WHAT A LANE'S NUMBERS ARE (namespace draft 152, BKZ): decibels on a
        level, drawn on the fader's throw; or a LEAN within -1..1, drawn
        straight, the right at the top and the centre half way. Every verb
        below that reads a height or bounds a number takes one; a level is the
        default, as every lane was before a pan had one. */
    struct LaneAxis
    {
        enum class Kind { level, lean, param };

        Kind kind = Kind::level;

        /*  AN EQ'S OR DYNAMICS' ROW (namespace draft 153): its range, whether
            it is a frequency - drawn on an octave's scale - and its value as
            written, which is where a lane with no points sits and where a
            dragged point snaps. */
        double low = 0.0, high = 1.0;
        bool frequency = false;
        double rest = 0.0;

        static LaneAxis param (double low, double high, bool frequency, double rest)
        {
            return { Kind::param, low, high, frequency, rest };
        }

        /*  The same KIND of axis: a level, a lean, or a parameter - which is all a
            caller asks; its numbers are its own (and doubles are not compared). */
        bool operator== (const LaneAxis& other) const noexcept { return kind == other.kind; }

        static const LaneAxis level;
        static const LaneAxis lean;
    };

    inline const LaneAxis LaneAxis::level { LaneAxis::Kind::level, 0.0, 1.0, false, 0.0 };
    inline const LaneAxis LaneAxis::lean { LaneAxis::Kind::lean, -1.0, 1.0, false, 0.0 };

    /*  What a lane asks for at a second on its axis: `laneLevelAt`, except a
        parameter's lane with no points, which is its row as written (153). */
    double laneValueAt (const std::vector<LanePoint>&, double seconds, const LaneAxis&);

    /*  A parameter's number as the window writes it, with its unit - "2.00
        kHz", "120 Hz", "-6.0 dB", "10 ms", "4.0" - and one typed back: a
        number, a unit after it allowed, "k" for a thousand (153). */
    std::string paramText (double value, const std::string& unit);
    std::optional<double> paramFrom (const std::string& typed, const std::string& unit);

    /** The height of a number on an axis, 0 at the bottom to 1 at the top, and its inverse. */
    double laneHeightOn (LaneAxis, double value);
    double laneValueOn (LaneAxis, double height);

    /** The number nought sits at on an axis' height: unity, or the centre. */
    double laneRestHeight (LaneAxis);

    /*  A lean as the window writes it: "C", "L 30", "R 100" - the pan pages'
        words (§113, BCI) - and one somebody typed: those, or a number within
        -1..1. `nullopt` for anything else. */
    std::string leanText (double lean);
    std::optional<double> leanFrom (const std::string& typed);

    /*  The lane the tree publishes for a media cue, in order. Empty for none,
        for a cue that is not media, and for a list that is not pairs. */
    std::vector<LanePoint> readLane (const tree::TreeSnapshot&, const std::string& cueId);

    /*  The lane the tree publishes at an address - a cue's or a send's - in
        order. Empty for none and for a list that is not pairs. */
    std::vector<LanePoint> readLaneAt (const tree::TreeSnapshot&, const std::string& address);

    /*  What the lane asks for at a second of the file: straight in dB between
        points, held beyond both ends, nought for no lane - what the engine
        plays (`doc::laneLevelDb`). */
    double laneLevelAt (const std::vector<LanePoint>&, double seconds);

    /*  Where on the picture, from 0 at the bottom to 1 at the top, a level is
        drawn, and what a height means: the fader's throw (DD), SMOOTHED (the
        author, 2026-10-25: "Can't the scale be more progressive than with a
        sharp change like this ... No problem if it doesn't follow the fader
        curve precisely"). The fader's four points - silence, -60 dB, unity,
        +12 - joined by a curve with no corner rather than by straight lines,
        so a ramp straight in dB, which is what plays, is drawn without the
        bend it had where it crossed -60. Each the other's exact inverse. */
    double laneHeightFor (double levelDb);
    double laneLevelForHeight (double height);

    /*  WHICH POINT is under the pointer, or npos. Both axes in the picture's
        own units - seconds of the view and heights of the bar - each divided
        by what counts as near on it, so a point is picked by how close it
        LOOKS and not by which axis has the bigger numbers. */
    std::size_t nearestLanePoint (const std::vector<LanePoint>&, double seconds, double height,
                                  double secondsTolerance, double heightTolerance,
                                  LaneAxis = LaneAxis::level);

    /** Whether the pointer is on the drawn line, near enough to add a point to it. */
    bool onLaneLine (const std::vector<LanePoint>&, double seconds, double height,
                     double heightTolerance, LaneAxis = LaneAxis::level);

    /*  WHERE A DRAGGED POINT WOULD LAND: held strictly between its neighbours
        in time - two points at one second are a jump, which the door refuses -
        nought or later, no later than the file's end when that is known, and
        a level clamped to what a cue may be written at. */
    LanePoint dragLanePoint (const std::vector<LanePoint>&, std::size_t at,
                             double seconds, double levelDb, double fileLength,
                             LaneAxis = LaneAxis::level);

    /*  THE LANE WITH THAT POINT MOVED, which is the list a drag or a typed
        number sends: `dragLanePoint`'s answer put in its place. */
    std::vector<LanePoint> withLanePoint (const std::vector<LanePoint>&, std::size_t at,
                                          double seconds, double levelDb, double fileLength,
                                          LaneAxis = LaneAxis::level);

    /*  THE LANE WITH ONE MORE POINT, at that second, ON THE LINE it already
        draws there - so adding a point changes nothing until somebody moves
        it, which is what makes adding one safe while listening. On a lane
        that has none it is one point at nought: a constant offset of nothing,
        which is still the cue as written. `nullopt` where there is already a
        point at that instant, or the second is outside the file. */
    std::optional<std::vector<LanePoint>> insertLanePoint (const std::vector<LanePoint>&,
                                                           double seconds, double fileLength,
                                                           const LaneAxis& = LaneAxis::level);

    /*  THE LANE WITHOUT ONE. Any point may go, the ends included - a lane has
        no ends it must keep - and taking the last one away is no lane. */
    std::vector<LanePoint> removeLanePoint (const std::vector<LanePoint>&, std::size_t at);

    /*  The text `node.set` is given, in the spelling `osc::formatDouble`
        writes so a French locale reads it back: a tenth of a millisecond and
        a hundredth of a decibel. Empty for no lane. */
    std::string writeLane (const std::vector<LanePoint>&);

    /** Why this is not a lane, in words; empty when it is one (or is none). */
    std::string whyNotALane (const std::vector<LanePoint>&, LaneAxis = LaneAxis::level);

    /*  A level somebody typed: "-6", "-6.5 dB", "+3", or "silence". `nullopt`
        for anything else, so a slip of the keyboard moves nothing. */
    std::optional<double> levelFrom (const std::string& typed);
}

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
    WHAT A FADE MOVES BESIDE THE LEVEL AND THE SPEED (namespace draft §26,
    2026-10-03): its target's sends, EQ numbers and plugin values, as three
    lists on the fade - `fade/sends` (`bus:dB`), `fade/eq` (`row:value`) and
    `fade/fx` (`plugin/index:value`, normalised). Being in a list is being
    moved (OY); the tick box in the fade's mixer is presence.

    ONE NAME FOR AN ENTRY EVERYWHERE: `send/<bus>`, `eq/<row>`,
    `fx/<plugin>/<index>` - what the run holds a moved value under, what a
    takeover key ends with, and the tail of the door a hand writes one entry
    through, `/godot/cue/<fade>/moves/<entry>` (PF).

    std only, so the desktop client's model reads the lists with the engine's
    own parser.
*/

#include <wfg/engine/cue/FadeShape.h>

#include <map>
#include <string>
#include <vector>

namespace wfg::cue
{
    /*  HOW A VALUE TRAVELS (PA): straight in dB for a send and a band's gain,
        straight in the logarithm for a frequency and a Q, straight in the
        number for a plugin's 0..1. */
    enum class MoveDomain { decibels, logarithm, linear };

    struct FadeMove
    {
        std::string entry;      ///< `send/<bus>`, `eq/<row>`, `dyn/<row>`, `fx/<plugin>/<index>`
        double value = 0.0;
        MoveDomain domain = MoveDomain::linear;
    };

    /*  A list as the row spells it, `key:value` pairs: the key is everything
        before the LAST colon, so a plugin's `entry/index` reads whole. A pair
        that does not read is skipped, as `parseFxValues` skips one. */
    std::map<std::string, double> parseMoveList (const std::string& text);

    /** The row's spelling, sorted, each value through the canonical formatter. */
    std::string formatMoveList (const std::map<std::string, double>& values);

    /*  The EQ rows a fade may move: the numbers, never a switch or a shape
        (PB) - `eqHpfFreq`, `eqLpfFreq`, `eqB<n>Freq`, `eqB<n>Gain`, `eqB<n>Q`. */
    bool isMovableEqRow (const std::string& row);

    /** The range an EQ row takes, for the door's refusal and the job's clamp. */
    void eqRowRange (const std::string& row, double& lowest, double& highest);

    /** The domain of an EQ row: a gain in dB, the rest logarithmic. */
    MoveDomain eqRowDomain (const std::string& row);

    /*  THE DYNAMICS ROWS A FADE MAY MOVE (namespace draft §141, BIF): the
        stage's thirteen numbers - the compressor's six, the gate's five, the
        key filter's two - never a switch, the detector or the key. */
    bool isMovableDynRow (const std::string& row);

    /** The range a dynamics row takes (godot-parameters.csv, sound/dyn*), for the door and the job. */
    void dynRowRange (const std::string& row, double& lowest, double& highest);

    /*  The domain of a dynamics row: a threshold, the knee, the make-up and the
        gate's range in dB; the ratio, the times and the key's cuts in their
        logarithm, so a sweep spends as long on each doubling. */
    MoveDomain dynRowDomain (const std::string& row);

    /*  A SEND'S PLACE A FADE MAY MOVE (namespace draft §113, BCK): its pan,
        its width or its balance - `fade/places`, `<bus>/<row>:value`, the
        entry `place/<bus>/<row>`. The swap is a switch and stays. A pan and a
        balance run -1..1, a width 0..1, straight in the number. */
    bool isMovablePlaceRow (const std::string& row);
    void placeRowRange (const std::string& busAndRow, double& lowest, double& highest);

    /** Every entry of the lists, in a stable order: sends, EQ, plugins, places, dynamics. */
    std::vector<FadeMove> readFadeMoves (const std::string& sends, const std::string& eq,
                                         const std::string& fx, const std::string& places,
                                         const std::string& dyn);

    /*  THE PICTURE'S ROWS A FADE MOVES (namespace draft §36, VS; §94): the
        `video` pairs - opacity, scale, offsetX, offsetY, rotation, a movie's
        rate, a blur cue's blur, the grade's contrast, saturation, gamma and
        hue, and a fill's or a mask's colour as paintRed, paintGreen and
        paintBlue, 0..255 each (§155) - and the range each takes, in the row's
        own units (godot-parameters.csv, the video rows). */
    bool isMovableVideoRow (const std::string& row);
    void videoRowRange (const std::string& row, double& lowest, double& highest);

    /*  An entry split into what it names: `kind` is send, eq, fx or video;
        `name` the bus, the row or the plugin entry; `index` the parameter,
        for fx. False for anything else. */
    bool splitMoveEntry (const std::string& entry, std::string& kind, std::string& name, int& index);

    /** The fade attribute an entry kind lives in: sends, eq, dyn, fx, video, places. */
    const char* moveListAttribute (const std::string& kind);

    /** The value along a move: `progress` 0..1, shaped by `sCurve` when asked. */
    double moveValueAt (double from, double to, double progress, bool sCurve, MoveDomain);

    /*  And along any shape a fade cue can take (§158): how far along is the
        shape's, the domain the entry's. */
    double moveValueAt (double from, double to, double progress, const FadeShape& shape, MoveDomain);

    /*  A MIDI FADE'S SECOND BYTE `seconds` into it (namespace draft §100, AXY;
        §115): `from` towards `to` over `duration`, straight or eased, rounded
        to the nearest, `to` once the time has run - or at once with no time.
        The one formula the tick's fade and the solver's reading share, so a
        load to time inside the fade lands where the fade would have been. */
    int midiFadeValueAt (int from, int to, double seconds, double duration, bool sCurve) noexcept;
}

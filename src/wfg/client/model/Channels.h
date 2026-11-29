/* This file is part of Go.dot — https://github.com/pob31/go.dot
 *
 * Copyright (C) 2026 Pierre-Olivier Boulant
 *
 * Go.dot is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. Go.dot is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
 * (LICENSE, at the repository root) for more details.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

/*
    A MULTICHANNEL CUE AS ITS PANEL DRAWS IT (namespace draft 156, MC.5).

    The author, 2026-11-29: "The multichannel files (>2ch) can be mixed down
    to mono or stereo ... This requires a matrix. Some files might benefit
    from a graph to show orientation." and "sent as they are ... to the matrix
    starting from a given channel." The panel is those two ways of playing,
    one shown at a time: the grid a mixdown is made by, with a graph of where
    the file's channels sit - or, for an Ambisonic field, where the pair
    faces, which a hand turns - and, for the matrix, the output the file
    starts at and where each of its channels lands.

    WHAT A GESTURE MEANS IS HERE, AS NUMBERS AND TEXT, so a test can type a
    level or turn an aim and read what would be written, with no window: a
    cell typed is the grid's whole text with that one level changed; an aim
    dragged is the grid `cue::mixdown::aimed` makes, written to the same one
    address, so a drag coalesces as any run of `node.set` on an address does.

    A LEVEL IS READ AND TYPED IN DECIBELS, with nothing for nought and a mark
    for a level below it: a sound desk's way of saying a multiplier. The
    document holds the multiplier (cue/Mixdown.h).

    std only, as every model file is.
*/

#include <wfg/engine/cue/Mixdown.h>

#include <optional>
#include <string>
#include <vector>

namespace wfg::tree { class TreeSnapshot; }

namespace wfg::client::model
{
    /** One channel of the file in the grid: what it is called, and its level into each side. */
    struct ChannelRow
    {
        std::string label;
        double left = 0.0;      ///< into the left, or into the one when the mixdown is mono
        double right = 0.0;
    };

    /*  Where a channel sits on the graph: a circle of radius one about the
        listener, x to the right and y ahead - the front at the top. */
    struct ChannelPlace
    {
        std::string label;
        double x = 0.0;
        double y = 0.0;
        bool height = false;
        bool lfe = false;       ///< has no place: listed beside the circle
    };

    /** A layout as the menu offers it: its word, what the line reads, and whether the file has the channels for it. */
    struct LayoutChoice
    {
        std::string word;
        std::string label;
        bool fits = false;
    };

    struct ChannelsReading
    {
        bool valid = false;             ///< a sound cue is there
        std::string cueId;
        std::string way;                ///< off, mixdown or matrix: `media/multichannel`
        int fileChannels = 0;

        //  Sent to the matrix.
        int matrixStart = 1;            ///< counted from one, as the outputs are named
        int matrixOutputs = 0;          ///< nought when the show has no matrix
        int landing = 0;                ///< how many of the file's channels land on it

        //  Mixed down.
        std::string layout;             ///< `media/layout`, "none" for nobody having said
        int width = 2;
        bool laidOut = false;           ///< a grid is there
        std::vector<ChannelRow> rows;   ///< a row a channel of the file
        bool field = false;             ///< an Ambisonic field: an aim, and no place a channel
        cue::mixdown::Aim aim;
        std::vector<ChannelPlace> places;
        std::vector<LayoutChoice> layouts;

        /** What the panel says under its controls: what is heard, or what is missing. */
        std::string says;
    };

    ChannelsReading readChannels (const tree::TreeSnapshot& snapshot, const std::string& cueId);

    /*  A LEVEL IN WORDS: "0 dB", "-3 dB", to the tenth where it is not a
        whole number, and "off" for nought. The magnitude alone - whether it
        is turned over is `isInverted`, which a cell says with a mark. */
    std::string gainWord (double gain);
    bool isInverted (double gain) noexcept;

    /*  AND TYPED: a number of decibels, with or without "dB" and with a
        comma or a point; "off", "-" or nothing for nought. It keeps the sign
        the level had - turning one over is its own gesture. Nothing when
        what was typed is no level. */
    std::optional<double> gainTyped (const std::string& typed, double was);

    /*  `media/mixdown` AS TEXT, with one level changed - the row a channel of
        the file counted from nought, the side 0 for the left (or the one) and
        1 for the right - or turned to an aim. A reading with no grid yet has
        one as long as the file is wide, all nought, to change. Empty when
        the row or the side is not in the grid, or the layout is no field. */
    std::string gridWith (const ChannelsReading& reading, int row, int side, double gain);
    std::string gridAimed (const ChannelsReading& reading, double degrees);

    /*  THE GRAPH'S TWO DIRECTIONS. Where a direction is drawn - degrees
        anticlockwise from straight ahead, onto the circle - and the aim a
        pointer names from the circle's middle, x to the right and y ahead:
        straight ahead is nought, to the left a quarter turn. `step` rounds
        it, for a hand that holds Shift; nought does not. */
    ChannelPlace placeAt (double azimuth, double radius = 1.0);
    double aimToward (double x, double y, double step = 0.0);

    /** An aim in words: "straight ahead", "30° to the left", "behind". */
    std::string aimWords (const cue::mixdown::Aim& aim, int width);
}

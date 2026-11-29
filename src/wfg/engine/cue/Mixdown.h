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

#include <string>
#include <string_view>
#include <vector>

/*  HOW A FILE WIDER THAN TWO IS MIXED DOWN (namespace draft 156; the author,
    2026-11-29: "The multichannel files (>2ch) can be mixed down to mono or
    stereo and sent to the direct out and mix channels. This requires a
    matrix. Some files might benefit from a graph to show orientation.").

    THE GRID IS WHAT IS HEARD: a level for each channel of the file into the
    left and into the right, or into the one - `media/mixdown`, the file's
    channels by the width, row by row. THE LAYOUT IS WHAT THE CHANNELS ARE:
    the word a preset was picked by - `media/layout` - which says where each
    channel sits around the listener, for the graph. A preset fills the grid
    from the layout, and the grid is then the user's to change, number by
    number (BMC, BMN).

    THE SURROUND PRESETS ARE ITU-R BS.775's (Table 2, read 2026-11-29 in
    BS.775-3): to stereo, left and right at unity, the centre and each
    surround at 0.7071 onto its side; to mono, the pair summed 3 dB down -
    0.7071 L + 0.7071 R + C + 0.5 Ls + 0.5 Rs, the table's own line. The LFE
    is left out, as that text's five signals leave it. What the table does
    not hold follows its rule and is ours: a second pair of surrounds and the
    heights at 0.7071 onto their side, a single rear channel at 0.7071 into
    both. Nothing is normalised (BMP): the cue's level is where a file loud
    in every channel is managed.

    AN AMBISONIC FIELD is two cardioids back to back (BMO): L = W/2 + Y/2,
    R = W/2 - Y/2 in AmbiX, which sum to W; turned by an aim a,
    L = W/2 + (Y cos a - X sin a)/2. To mono it is W, every direction alike -
    or, aimed, the cardioid W/2 + (X cos a + Y sin a)/2. FuMa is the same
    with W read from the first channel at root two, X the second and Y the
    third. THE AIM IS READ BACK FROM THE GRID (`aimOf`) and never stored
    beside it: a grid changed by hand out of the shape of an aimed pair has
    none, and says so.

    A channel's order is the FILE's - a WAV's own, which Tracktion keeps - so
    a layout is named by its channels in that order, and there is one layout
    an order.

    Pure arithmetic and tables, no JUCE: the Runner turns a grid into the
    voice's mixdown, the document's commands fill one, and the window draws
    the graph and the grid's labels from the same file. */
namespace wfg::cue::mixdown
{
    /*  Where one channel of a file sits, seen from above: degrees from
        straight ahead, anticlockwise - left is positive, as an Ambisonic
        field counts them. */
    struct Place
    {
        std::string_view label;     // "L", "Rs", "LFE": what the grid's row and the graph call it
        double azimuth = 0.0;
        bool main = false;          // the front pair: at unity into its own side
        bool height = false;        // overhead: drawn on the graph's inner ring
        bool lfe = false;           // left out of a mixdown, and of the graph's ring
    };

    struct Layout
    {
        std::string_view word;      // `media/layout`'s value
        std::string_view title;     // "5.1", for a menu
        std::string_view order;     // "L R C LFE Ls Rs": its channels in the file's order
        bool field = false;         // an Ambisonic field: no place a channel, and an aim
        int needs = 0;              // the fewest channels a file of it has
        std::vector<Place> places;  // a channel each, in the file's order; none for a field
    };

    /** Every layout a preset exists for, in the order a menu offers them. */
    const std::vector<Layout>& layouts();

    /** One of them by its word, or null - `none` and the empty word among those. */
    const Layout* layoutNamed (std::string_view word);

    /*  The grid a layout's preset fills, for a file of `fileChannels`
        channels: that many rows of `width` gains. Channels of the file past
        the layout's own are nought - a master's objects, a field's higher
        orders - and are the user's to level. Empty for no such layout, a
        width that is not one or two, or a file with fewer channels than the
        layout needs. A field's is aimed straight ahead; to mono it is W. */
    std::vector<double> preset (std::string_view word, int width, int fileChannels);

    /*  A field's grid turned to an aim, in degrees anticlockwise from
        straight ahead: the stereo pair's own front, or the way a mono
        cardioid points. Empty for a layout that is no field. */
    std::vector<double> aimed (std::string_view word, int width, int fileChannels, double degrees);

    struct Aim
    {
        /*  none: no field, or a grid changed by hand out of shape. allRound:
            a mono mixdown of W alone, with no direction to it. aimed: the
            angle in `degrees`, -180 to 180. */
        enum class Kind { none, allRound, aimed };

        Kind kind = Kind::none;
        double degrees = 0.0;
    };

    /** A field's aim, read back from its grid. */
    Aim aimOf (std::string_view word, int width, const std::vector<double>& grid);

    /*  What a row of the grid is called: the layout's own name for that
        channel of the file - "Ls", "W" - or its number, counted from one,
        past the layout's channels and with no layout. */
    std::string rowLabel (std::string_view word, int channel);
}

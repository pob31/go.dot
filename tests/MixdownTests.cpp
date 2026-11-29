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

/*
    A multichannel cue's mixdown, the tables and the aim - namespace draft
    156, MC.4.

    Pure arithmetic, so it is checked as arithmetic: the surround presets
    against ITU-R BS.775's own Table 2, line for line; an Ambisonic pair
    against what it is - two cardioids back to back, whose sides sum to W
    wherever they face; FuMa against the conversion XOA checked against two
    sources; and the aim read back from every grid `aimed` makes, which is
    the only place an aim lives.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/cue/Mixdown.h>
#include <juce_core/juce_core.h>

#include "TestSupport.h"

#include <cmath>
#include <string>
#include <vector>

using namespace wfg;

namespace
{
    namespace mixdown = cue::mixdown;

    /*  A grid applied to one frame of a file: what each side hears. */
    std::vector<double> through (const std::vector<double>& grid, int width, const std::vector<double>& frame)
    {
        std::vector<double> out (static_cast<std::size_t> (width), 0.0);

        for (std::size_t channel = 0; channel < frame.size(); ++channel)
            for (int side = 0; side < width; ++side)
            {
                const auto at = channel * static_cast<std::size_t> (width) + static_cast<std::size_t> (side);

                if (at < grid.size())
                    out[static_cast<std::size_t> (side)] += grid[at] * frame[channel];
            }

        return out;
    }

    //  A row of a stereo grid, as "left right" to four places, for a line that reads as the table does.
    std::string row (const std::vector<double>& grid, int channel)
    {
        const auto at = static_cast<std::size_t> (channel) * 2;
        return juce::String (grid[at], 4).toStdString() + " " + juce::String (grid[at + 1], 4).toStdString();
    }
}

//==============================================================================
TEST_CASE ("mixdown presets: 5.1 to stereo and to mono are ITU-R BS.775's own lines")
{
    /*  Table 2 of BS.775-3, columns L R C LS RS, a WAV's order putting the
        LFE fourth:
            Stereo   L = 1.0000 L + 0.7071 C + 0.7071 LS
                     R = 1.0000 R + 0.7071 C + 0.7071 RS
            Mono     C = 0.7071 L + 0.7071 R + 1.0000 C + 0.5000 LS + 0.5000 RS
        and the LFE in neither. */
    const auto stereo = mixdown::preset ("5.1", 2, 6);
    REQUIRE (stereo.size() == 12u);

    CHECK (row (stereo, 0) == "1.0000 0.0000");     // L
    CHECK (row (stereo, 1) == "0.0000 1.0000");     // R
    CHECK (row (stereo, 2) == "0.7071 0.7071");     // C
    CHECK (row (stereo, 3) == "0.0000 0.0000");     // LFE
    CHECK (row (stereo, 4) == "0.7071 0.0000");     // Ls
    CHECK (row (stereo, 5) == "0.0000 0.7071");     // Rs

    const auto mono = mixdown::preset ("5.1", 1, 6);
    CHECK (mono == std::vector<double> { 0.7071, 0.7071, 1.0, 0.0, 0.5, 0.5 });

    //  The film's order is the same levels on other rows.
    const auto film = mixdown::preset ("5.1film", 2, 6);
    REQUIRE (film.size() == 12u);
    CHECK (row (film, 0) == "1.0000 0.0000");       // L
    CHECK (row (film, 1) == "0.7071 0.7071");       // C
    CHECK (row (film, 2) == "0.0000 1.0000");       // R
    CHECK (row (film, 3) == "0.7071 0.0000");       // Ls
    CHECK (row (film, 4) == "0.0000 0.7071");       // Rs
    CHECK (row (film, 5) == "0.0000 0.0000");       // LFE
}

TEST_CASE ("mixdown presets: every layout keeps its front pair at unity, each other channel on its side, and the LFE out")
{
    for (const auto& layout : mixdown::layouts())
    {
        INFO ("layout " << layout.word);

        CHECK (mixdown::layoutNamed (layout.word) == &layout);
        CHECK_FALSE (layout.title.empty());
        CHECK_FALSE (layout.order.empty());

        //  Fewer channels than it has: no grid at all, never part of one.
        CHECK (mixdown::preset (layout.word, 2, layout.needs - 1).empty());
        CHECK (mixdown::preset (layout.word, 3, layout.needs).empty());

        const auto stereo = mixdown::preset (layout.word, 2, layout.needs);
        const auto mono = mixdown::preset (layout.word, 1, layout.needs);
        REQUIRE (stereo.size() == static_cast<std::size_t> (layout.needs) * 2);
        REQUIRE (mono.size() == static_cast<std::size_t> (layout.needs));

        if (layout.field)
        {
            CHECK (layout.places.empty());
            continue;
        }

        REQUIRE (layout.places.size() == static_cast<std::size_t> (layout.needs));

        for (std::size_t channel = 0; channel < layout.places.size(); ++channel)
        {
            const auto& place = layout.places[channel];
            const auto left = stereo[channel * 2];
            const auto right = stereo[channel * 2 + 1];

            INFO ("channel " << std::string (place.label));

            if (place.lfe)
            {
                CHECK (left + right + mono[channel] == doctest::Approx (0.0));
                continue;
            }

            //  A channel to the left of the listener is on the left side only, and so the right.
            if (place.azimuth > 1.0 && place.azimuth < 179.0)
            {
                CHECK (left == doctest::Approx (place.main ? 1.0 : 0.7071));
                CHECK (right == doctest::Approx (0.0));
            }
            else if (place.azimuth < -1.0)
            {
                CHECK (right == doctest::Approx (place.main ? 1.0 : 0.7071));
                CHECK (left == doctest::Approx (0.0));
            }
            else
            {
                CHECK (left == doctest::Approx (0.7071));
                CHECK (right == doctest::Approx (0.7071));
            }

            //  And mono is the pair summed, 3 dB down.
            CHECK (mono[channel] == doctest::Approx ((left + right) * 0.7071).epsilon (0.001));
        }
    }

    CHECK (mixdown::layoutNamed ("none") == nullptr);
    CHECK (mixdown::layoutNamed ("") == nullptr);
    CHECK (mixdown::preset ("none", 2, 6).empty());
}

TEST_CASE ("mixdown presets: a file with more channels than its layout has them at nought, a master's objects after its bed")
{
    /*  An ADM master: the 7.1.2 bed in its first ten channels, then a
        channel an object - which start silent in the grid and are the
        user's to level by hand (BMF). */
    const auto grid = mixdown::preset ("7.1.2", 2, 14);
    REQUIRE (grid.size() == 28u);

    CHECK (row (grid, 4) == "0.7071 0.0000");       // Ls
    CHECK (row (grid, 7) == "0.0000 0.7071");       // Rb
    CHECK (row (grid, 8) == "0.7071 0.0000");       // Lt, a height, onto its side
    CHECK (row (grid, 9) == "0.0000 0.7071");

    for (int object = 10; object < 14; ++object)
        CHECK (row (grid, object) == "0.0000 0.0000");

    CHECK (mixdown::rowLabel ("7.1.2", 8) == "Lt");
    CHECK (mixdown::rowLabel ("7.1.2", 10) == "11");
    CHECK (mixdown::rowLabel ("none", 0) == "1");
    CHECK (mixdown::rowLabel ("ambix", 1) == "Y");
    CHECK (mixdown::rowLabel ("fuma", 1) == "X");
    CHECK (mixdown::rowLabel ("ambix", 4) == "5");
}

TEST_CASE ("mixdown presets: an Ambisonic field to stereo is two cardioids back to back, whose sides sum to W")
{
    /*  AmbiX: W Y Z X. A source hard left has Y equal to W - full on the
        left, silent on the right; one straight ahead, X equal to W and no Y,
        is 6 dB down on each side. And the two sides summed are W, whatever
        the field holds and wherever the pair faces. */
    const auto ahead = mixdown::preset ("ambix", 2, 4);
    REQUIRE (ahead.size() == 8u);
    CHECK (row (ahead, 0) == "0.5000 0.5000");      // W
    CHECK (row (ahead, 1) == "0.5000 -0.5000");     // Y
    CHECK (row (ahead, 2) == "0.0000 0.0000");      // Z
    CHECK (row (ahead, 3) == "0.0000 0.0000");      // X

    //  No -0 in a grid: nought has no sign in a document.
    for (const auto level : ahead)
        CHECK_FALSE ((juce::exactlyEqual (level, 0.0) && std::signbit (level)));

    const std::vector<double> hardLeft { 0.8, 0.8, 0.0, 0.0 };
    const std::vector<double> centre { 0.8, 0.0, 0.0, 0.8 };

    CHECK (through (ahead, 2, hardLeft)[0] == doctest::Approx (0.8));
    CHECK (through (ahead, 2, hardLeft)[1] == doctest::Approx (0.0));
    CHECK (through (ahead, 2, centre)[0] == doctest::Approx (0.4));
    CHECK (through (ahead, 2, centre)[1] == doctest::Approx (0.4));

    const std::vector<double> anything { 0.6, -0.2, 0.33, 0.41 };

    for (const auto degrees : { 0.0, 30.0, 90.0, -45.0, 180.0, 123.4 })
    {
        INFO ("aim " << degrees);

        const auto grid = mixdown::aimed ("ambix", 2, 4, degrees);
        const auto heard = through (grid, 2, anything);

        CHECK (heard[0] + heard[1] == doctest::Approx (0.6));
    }

    //  Faced to the left, what was hard left is ahead of the pair: 6 dB down on each side.
    const auto turned = mixdown::aimed ("ambix", 2, 4, 90.0);
    CHECK (through (turned, 2, hardLeft)[0] == doctest::Approx (0.4));
    CHECK (through (turned, 2, hardLeft)[1] == doctest::Approx (0.4));

    //  And faced backwards, left and right change places.
    const auto behind = mixdown::aimed ("ambix", 2, 4, 180.0);
    CHECK (through (behind, 2, hardLeft)[0] == doctest::Approx (0.0).epsilon (0.001));
    CHECK (through (behind, 2, hardLeft)[1] == doctest::Approx (0.8));

    //  A higher order is its first four channels: the rest are nought.
    const auto third = mixdown::preset ("ambix", 2, 16);
    REQUIRE (third.size() == 32u);
    CHECK (row (third, 9) == "0.0000 0.0000");

    //  To mono, W: every direction at the level it was encoded.
    CHECK (mixdown::preset ("ambix", 1, 4) == std::vector<double> { 1.0, 0.0, 0.0, 0.0 });
}

TEST_CASE ("mixdown presets: FuMa is AmbiX with W from the first channel at root two, X the second and Y the third")
{
    /*  XOA's table (Source/DSP/AmbiConventions.h, fumaToAmbixTable, checked
        there against two sources): FuMa W to ACN 0 times root two, FuMa X to
        ACN 3, FuMa Y to ACN 1, FuMa Z to ACN 2. So a FuMa frame through the
        FuMa grid is its AmbiX frame through the AmbiX one, at every aim. */
    const std::vector<double> fuma { 0.3, 0.25, -0.4, 0.1 };                          // W X Y Z
    const std::vector<double> ambix { 0.3 * std::sqrt (2.0), -0.4, 0.1, 0.25 };       // W Y Z X

    for (const auto width : { 1, 2 })
        for (const auto degrees : { 0.0, 60.0, -135.0 })
        {
            INFO ("width " << width << " aim " << degrees);

            const auto heardFuma = through (mixdown::aimed ("fuma", width, 4, degrees), width, fuma);
            const auto heardAmbix = through (mixdown::aimed ("ambix", width, 4, degrees), width, ambix);

            for (std::size_t side = 0; side < heardFuma.size(); ++side)
                CHECK (heardFuma[side] == doctest::Approx (heardAmbix[side]));
        }

    CHECK (mixdown::preset ("fuma", 1, 4)[0] == doctest::Approx (std::sqrt (2.0)));
}

TEST_CASE ("mixdown aim: read back from the grid, which is the only place it lives")
{
    using Kind = mixdown::Aim::Kind;

    for (const auto* word : { "ambix", "fuma" })
        for (const auto width : { 1, 2 })
            for (const auto degrees : { 0.0, 15.0, 90.0, -90.0, 179.0, -120.5 })
            {
                INFO (word << " width " << width << " aim " << degrees);

                const auto aim = mixdown::aimOf (word, width, mixdown::aimed (word, width, 9, degrees));

                CHECK (aim.kind == Kind::aimed);
                CHECK (aim.degrees == doctest::Approx (degrees).epsilon (0.001));
            }

    //  A full turn is where it started, and an angle is read back between -180 and 180.
    CHECK (mixdown::aimOf ("ambix", 2, mixdown::aimed ("ambix", 2, 4, 370.0)).degrees == doctest::Approx (10.0));
    CHECK (mixdown::aimOf ("ambix", 2, mixdown::aimed ("ambix", 2, 4, 270.0)).degrees == doctest::Approx (-90.0));

    //  To mono, W alone faces nowhere.
    CHECK (mixdown::aimOf ("ambix", 1, mixdown::preset ("ambix", 1, 4)).kind == Kind::allRound);
    CHECK (mixdown::aimOf ("fuma", 1, mixdown::preset ("fuma", 1, 4)).kind == Kind::allRound);

    //  A grid changed by hand out of the shape of an aimed pair has no aim, and says so.
    auto byHand = mixdown::preset ("ambix", 2, 4);
    byHand[2] = 0.3;                                 // Y into the left, no longer the right's mirror
    CHECK (mixdown::aimOf ("ambix", 2, byHand).kind == Kind::none);

    auto withZ = mixdown::preset ("ambix", 2, 4);
    withZ[4] = 0.2;                                  // some of Z: not a pair on the horizon
    CHECK (mixdown::aimOf ("ambix", 2, withZ).kind == Kind::none);

    //  And nothing that is not a field has one.
    CHECK (mixdown::aimOf ("5.1", 2, mixdown::preset ("5.1", 2, 6)).kind == Kind::none);
    CHECK (mixdown::aimed ("5.1", 2, 6, 30.0).empty());
    CHECK (mixdown::aimOf ("ambix", 2, {}).kind == Kind::none);
}

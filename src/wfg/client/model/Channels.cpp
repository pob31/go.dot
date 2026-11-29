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

#include <wfg/client/model/Channels.h>

#include <wfg/client/model/OutputList.h>
#include <wfg/client/model/Text.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>

namespace wfg::client::model
{
    namespace
    {
        constexpr double pi = 3.14159265358979323846;

        int wholeOf (const std::string& reading, int fallback)
        {
            const auto value = osc::parseDouble (reading);
            return value.has_value() ? static_cast<int> (std::lround (*value)) : fallback;
        }

        /*  The grid as numbers, a level a cell: what the reading holds, or as
            many noughts as the file is wide where nobody has filled one. */
        std::vector<double> gridOf (const ChannelsReading& reading)
        {
            const auto width = static_cast<std::size_t> (std::clamp (reading.width, 1, 2));
            std::vector<double> grid (reading.rows.size() * width, 0.0);

            for (std::size_t row = 0; row < reading.rows.size(); ++row)
            {
                grid[row * width] = reading.rows[row].left;

                if (width == 2)
                    grid[row * width + 1] = reading.rows[row].right;
            }

            return grid;
        }

        std::string textOf (const std::vector<double>& grid)
        {
            std::string out;

            for (const auto level : grid)
            {
                if (! out.empty())
                    out += ' ';

                //  No sign on a nought: a document reads "0".
                out += osc::formatDouble (std::abs (level) < 1.0e-9 ? 0.0 : level);
            }

            return out;
        }
    }

    ChannelPlace placeAt (double azimuth, double radius)
    {
        const auto a = azimuth * pi / 180.0;

        ChannelPlace place;
        place.x = -std::sin (a) * radius;     // to the left is anticlockwise, and left on the page
        place.y = std::cos (a) * radius;
        return place;
    }

    double aimToward (double x, double y, double step)
    {
        if (std::abs (x) < 1.0e-9 && std::abs (y) < 1.0e-9)
            return 0.0;

        auto degrees = std::atan2 (-x, y) * 180.0 / pi;

        if (step > 0.0)
            degrees = std::round (degrees / step) * step;

        if (degrees > 180.0)   degrees -= 360.0;
        if (degrees <= -180.0) degrees += 360.0;

        return std::abs (degrees) < 1.0e-9 ? 0.0 : degrees;
    }

    std::string aimWords (const cue::mixdown::Aim& aim, int width)
    {
        using Kind = cue::mixdown::Aim::Kind;

        if (aim.kind == Kind::allRound)
            return "every direction alike";

        if (aim.kind != Kind::aimed)
            return {};

        const auto whole = static_cast<int> (std::lround (std::abs (aim.degrees)));
        const auto what = width == 1 ? std::string ("points ") : std::string ("faces ");

        if (whole == 0)
            return what + "straight ahead";

        if (whole == 180)
            return what + "behind";

        return what + std::to_string (whole) + "\xc2\xb0 to the " + (aim.degrees > 0.0 ? "left" : "right");
    }

    bool isInverted (double gain) noexcept
    {
        return gain < -1.0e-9;
    }

    std::string gainWord (double gain)
    {
        const auto size = std::abs (gain);

        if (size < 1.0e-6)
            return "off";

        //  To the tenth, built from whole numbers so no locale's comma gets in.
        const auto tenths = static_cast<long> (std::lround (20.0 * std::log10 (size) * 10.0));
        const auto whole = (tenths < 0 ? -tenths : tenths) / 10;
        const auto part = (tenths < 0 ? -tenths : tenths) % 10;

        return std::string (tenths < 0 ? "-" : tenths > 0 ? "+" : "") + std::to_string (whole)
                 + (part != 0 ? "." + std::to_string (part) : std::string {}) + " dB";
    }

    std::optional<double> gainTyped (const std::string& typed, double was)
    {
        std::string kept;

        for (const auto letter : typed)
            if (letter != ' ' && letter != '\t')
                kept += letter == ',' ? '.' : static_cast<char> (std::tolower (static_cast<unsigned char> (letter)));

        if (kept.empty() || kept == "off" || kept == "-" || kept == "\xe2\x80\x94")
            return 0.0;

        if (kept.size() > 2 && kept.compare (kept.size() - 2, 2, "db") == 0)
            kept.erase (kept.size() - 2);

        if (! kept.empty() && kept.front() == '+')
            kept.erase (0, 1);

        const auto decibels = osc::parseDouble (kept);

        if (! decibels.has_value() || *decibels > 24.0)
            return std::nullopt;

        //  Silence as this document spells it everywhere.
        if (*decibels <= -120.0)
            return 0.0;

        return (isInverted (was) ? -1.0 : 1.0) * std::pow (10.0, *decibels / 20.0);
    }

    std::string gridWith (const ChannelsReading& reading, int row, int side, double gain)
    {
        const auto width = std::clamp (reading.width, 1, 2);

        if (row < 0 || static_cast<std::size_t> (row) >= reading.rows.size() || side < 0 || side >= width)
            return {};

        auto grid = gridOf (reading);
        grid[static_cast<std::size_t> (row) * static_cast<std::size_t> (width) + static_cast<std::size_t> (side)] = gain;
        return textOf (grid);
    }

    std::string gridAimed (const ChannelsReading& reading, double degrees)
    {
        return textOf (cue::mixdown::aimed (reading.layout, std::clamp (reading.width, 1, 2), reading.fileChannels, degrees));
    }

    ChannelsReading readChannels (const tree::TreeSnapshot& snapshot, const std::string& cueId)
    {
        ChannelsReading out;
        const auto base = "/godot/cue/" + cueId + "/";

        if (cueId.empty() || text (snapshot, base + "kind") != "media")
            return out;

        out.valid = true;
        out.cueId = cueId;
        out.way = text (snapshot, base + "multichannel");
        out.fileChannels = wholeOf (text (snapshot, base + "channels"), 0);
        out.matrixStart = std::max (1, wholeOf (text (snapshot, base + "matrixStart"), 1));
        out.layout = text (snapshot, base + "layout");
        out.width = std::clamp (wholeOf (text (snapshot, base + "mixdownWidth"), 2), 1, 2);

        if (out.way.empty())
            out.way = "off";

        if (out.layout.empty())
            out.layout = "none";

        out.matrixOutputs = matrixOutputCount (readOutputs (snapshot));
        out.landing = std::clamp (out.matrixOutputs - (out.matrixStart - 1), 0, std::max (0, out.fileChannels));

        //  The grid: a list, so asked value by value.
        std::vector<double> grid;

        if (const auto* node = snapshot.find (base + "mixdown"))
            for (const auto& value : node->values)
                grid.push_back (osc::parseDouble (text (value)).value_or (0.0));

        const auto width = static_cast<std::size_t> (out.width);
        out.laidOut = ! grid.empty() && grid.size() % width == 0;

        /*  A row a channel of the file - or of the grid, where it has more
            rows than the file is said to have channels - so every level
            written is one somebody can see. */
        const auto rows = std::max (static_cast<std::size_t> (std::max (0, out.fileChannels)),
                                    out.laidOut ? grid.size() / width : std::size_t { 0 });

        for (std::size_t row = 0; row < rows; ++row)
        {
            ChannelRow one;
            one.label = cue::mixdown::rowLabel (out.layout, static_cast<int> (row));

            if (out.laidOut && row * width < grid.size())
            {
                one.left = grid[row * width];

                if (width == 2)
                    one.right = grid[row * width + 1];
            }

            out.rows.push_back (std::move (one));
        }

        const auto* layout = cue::mixdown::layoutNamed (out.layout);
        out.field = layout != nullptr && layout->field;

        if (out.field && out.laidOut)
            out.aim = cue::mixdown::aimOf (out.layout, out.width, grid);

        if (layout != nullptr)
            for (const auto& place : layout->places)
            {
                //  Overhead is nearer the listener on the page: the inner ring.
                auto drawn = placeAt (place.azimuth, place.height ? 0.55 : 1.0);
                drawn.label = std::string (place.label);
                drawn.height = place.height;
                drawn.lfe = place.lfe;
                out.places.push_back (std::move (drawn));
            }

        for (const auto& one : cue::mixdown::layouts())
            out.layouts.push_back ({ std::string (one.word),
                                     std::string (one.title) + " - " + std::string (one.order),
                                     out.fileChannels >= one.needs });

        //  What it says under its controls.
        const auto channels = std::to_string (out.fileChannels) + (out.fileChannels == 1 ? " channel" : " channels");

        if (out.way == "matrix")
        {
            if (out.matrixOutputs <= 0)
                out.says = "This show has no matrix: Show settings, Outputs.";
            else if (out.landing <= 0)
                out.says = "The matrix has " + std::to_string (out.matrixOutputs) + " outputs: nothing of this file lands on it.";
            else
            {
                out.says = (out.landing == 1 ? std::string ("Channel 1 lands on Matrix ")
                                             : "Channels 1-" + std::to_string (out.landing) + " land on Matrix ")
                             + std::to_string (out.matrixStart)
                             + (out.landing == 1 ? std::string {} : "-" + std::to_string (out.matrixStart + out.landing - 1)) + ".";

                if (out.landing < out.fileChannels)
                    out.says += " The last " + std::to_string (out.fileChannels - out.landing) + " are past its last output: not heard.";
            }
        }
        else if (out.way == "mixdown")
        {
            if (! out.laidOut)
                out.says = "This file has " + channels + ": pick what they are, and it is mixed down by that.";
            else if (out.field && out.aim.kind == cue::mixdown::Aim::Kind::none)
                out.says = "Its levels were set by hand: it no longer faces one way. Pick the layout again to aim it.";
            else if (out.field && out.aim.kind == cue::mixdown::Aim::Kind::allRound)
                out.says = "W alone: " + aimWords (out.aim, out.width) + ". Drag on the circle to point it.";
            else if (out.field)
                out.says = (out.width == 1 ? "The microphone " : "The pair ") + aimWords (out.aim, out.width) + ".";
            else
                out.says = channels + " mixed down to " + (out.width == 1 ? "one." : "two.");
        }

        return out;
    }
}

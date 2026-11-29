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

#include <wfg/engine/cue/Mixdown.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace wfg::cue::mixdown
{
    namespace
    {
        constexpr double pi = 3.14159265358979323846;
        constexpr double rootHalf = 0.7071;      // BS.775's own four figures, not the square root's fifteen
        constexpr double rootTwo = 1.4142135623730951;

        constexpr Place front (std::string_view label, double azimuth)
        {
            return { label, azimuth, true, false, false };
        }

        constexpr Place around (std::string_view label, double azimuth)
        {
            return { label, azimuth, false, false, false };
        }

        constexpr Place above (std::string_view label, double azimuth)
        {
            return { label, azimuth, false, true, false };
        }

        constexpr Place lfe()
        {
            return { "LFE", 0.0, false, false, true };
        }

        /*  Which channels of a field's file carry W, X and Y, and what W is
            multiplied by to be AmbiX's: FuMa's W is 3 dB down. Z is not
            read - a mixdown to a pair on the horizon has no up. */
        struct Field
        {
            int w = 0, x = 0, y = 0;
            double wGain = 1.0;
        };

        bool fieldOf (std::string_view word, Field& out)
        {
            if (word == "ambix")
            {
                out = { 0, 3, 1, 1.0 };
                return true;
            }

            if (word == "fuma")
            {
                out = { 0, 1, 2, rootTwo };
                return true;
            }

            return false;
        }

        double radians (double degrees)       { return degrees * pi / 180.0; }

        /*  -180 to 180, so an aim read back is the angle a hand would name. */
        double wrapped (double degrees)
        {
            auto out = std::fmod (degrees, 360.0);

            if (out > 180.0)   out -= 360.0;
            if (out <= -180.0) out += 360.0;

            return out;
        }

        bool about (double a, double b)        { return std::abs (a - b) <= 1.0e-3; }

        /*  A level as a grid holds it: what a cosine leaves of nought at a
            quarter turn is nought, and nought has no sign - so a grid reads
            "0" where the arithmetic said -0 or 6e-17. */
        double tidy (double level)
        {
            return std::abs (level) < 1.0e-9 ? 0.0 : level;
        }
    }

    const std::vector<Layout>& layouts()
    {
        /*  ITU-R BS.775's angles for the five, +-30 and +-110; a square for
            the quad; +-90 and +-150 where there are two pairs of surrounds.
            The heights are drawn above the place their name gives them. */
        static const std::vector<Layout> all
        {
            { "ambix", "Ambisonic, AmbiX", "W Y Z X", true, 4, {} },
            { "fuma",  "Ambisonic, FuMa",  "W X Y Z", true, 4, {} },

            { "lcr", "LCR", "L R C", false, 3,
              { front ("L", 30), front ("R", -30), around ("C", 0) } },

            { "quad", "4.0, quad", "L R Ls Rs", false, 4,
              { front ("L", 45), front ("R", -45), around ("Ls", 135), around ("Rs", -135) } },

            { "lcrs", "4.0, LCRS", "L R C S", false, 4,
              { front ("L", 30), front ("R", -30), around ("C", 0), around ("S", 180) } },

            { "5.1", "5.1", "L R C LFE Ls Rs", false, 6,
              { front ("L", 30), front ("R", -30), around ("C", 0), lfe(), around ("Ls", 110), around ("Rs", -110) } },

            { "5.1film", "5.1, film order", "L C R Ls Rs LFE", false, 6,
              { front ("L", 30), around ("C", 0), front ("R", -30), around ("Ls", 110), around ("Rs", -110), lfe() } },

            { "7.1", "7.1", "L R C LFE Lb Rb Ls Rs", false, 8,
              { front ("L", 30), front ("R", -30), around ("C", 0), lfe(),
                around ("Lb", 150), around ("Rb", -150), around ("Ls", 90), around ("Rs", -90) } },

            { "5.1.2", "5.1.2", "L R C LFE Ls Rs Lt Rt", false, 8,
              { front ("L", 30), front ("R", -30), around ("C", 0), lfe(), around ("Ls", 110), around ("Rs", -110),
                above ("Lt", 90), above ("Rt", -90) } },

            { "5.1.4", "5.1.4", "L R C LFE Ls Rs Ltf Rtf Ltb Rtb", false, 10,
              { front ("L", 30), front ("R", -30), around ("C", 0), lfe(), around ("Ls", 110), around ("Rs", -110),
                above ("Ltf", 45), above ("Rtf", -45), above ("Ltb", 135), above ("Rtb", -135) } },

            { "7.1.2", "7.1.2, an Atmos bed", "L R C LFE Ls Rs Lb Rb Lt Rt", false, 10,
              { front ("L", 30), front ("R", -30), around ("C", 0), lfe(),
                around ("Ls", 90), around ("Rs", -90), around ("Lb", 150), around ("Rb", -150),
                above ("Lt", 90), above ("Rt", -90) } },

            { "7.1.4", "7.1.4", "L R C LFE Ls Rs Lb Rb Ltf Rtf Ltb Rtb", false, 12,
              { front ("L", 30), front ("R", -30), around ("C", 0), lfe(),
                around ("Ls", 90), around ("Rs", -90), around ("Lb", 150), around ("Rb", -150),
                above ("Ltf", 45), above ("Rtf", -45), above ("Ltb", 135), above ("Rtb", -135) } },
        };

        return all;
    }

    const Layout* layoutNamed (std::string_view word)
    {
        for (const auto& layout : layouts())
            if (layout.word == word)
                return &layout;

        return nullptr;
    }

    std::vector<double> aimed (std::string_view word, int width, int fileChannels, double degrees)
    {
        Field field;

        if (! fieldOf (word, field) || (width != 1 && width != 2) || fileChannels < 4)
            return {};

        std::vector<double> grid (static_cast<std::size_t> (fileChannels) * static_cast<std::size_t> (width), 0.0);
        const auto at = [width] (int channel, int side)
        {
            return static_cast<std::size_t> (channel) * static_cast<std::size_t> (width) + static_cast<std::size_t> (side);
        };

        const auto a = radians (degrees);

        if (width == 1)
        {
            //  A cardioid that way: W/2 + (X cos a + Y sin a)/2.
            grid[at (field.w, 0)] = 0.5 * field.wGain;
            grid[at (field.x, 0)] = tidy (0.5 * std::cos (a));
            grid[at (field.y, 0)] = tidy (0.5 * std::sin (a));
            return grid;
        }

        /*  Two cardioids back to back, a quarter turn either side of the
            aim: L = W/2 + (Y cos a - X sin a)/2, and R its mirror. */
        const auto y = tidy (0.5 * std::cos (a));
        const auto x = tidy (-0.5 * std::sin (a));

        grid[at (field.w, 0)] = 0.5 * field.wGain;
        grid[at (field.w, 1)] = 0.5 * field.wGain;
        grid[at (field.y, 0)] = y;
        grid[at (field.y, 1)] = tidy (-y);
        grid[at (field.x, 0)] = x;
        grid[at (field.x, 1)] = tidy (-x);

        return grid;
    }

    std::vector<double> preset (std::string_view word, int width, int fileChannels)
    {
        const auto* layout = layoutNamed (word);

        if (layout == nullptr || (width != 1 && width != 2) || fileChannels < layout->needs)
            return {};

        if (layout->field)
        {
            if (width == 2)
                return aimed (word, width, fileChannels, 0.0);

            //  To mono, W alone: every direction at the level it was encoded.
            Field field;
            fieldOf (word, field);

            std::vector<double> grid (static_cast<std::size_t> (fileChannels), 0.0);
            grid[static_cast<std::size_t> (field.w)] = field.wGain;
            return grid;
        }

        std::vector<double> grid (static_cast<std::size_t> (fileChannels) * static_cast<std::size_t> (width), 0.0);

        for (std::size_t channel = 0; channel < layout->places.size(); ++channel)
        {
            const auto& place = layout->places[channel];

            if (place.lfe)
                continue;

            /*  Onto its own side, and one in the middle - straight ahead or
                straight behind - into both. */
            const auto middle = about (place.azimuth, 0.0) || about (std::abs (place.azimuth), 180.0);
            const auto left = middle || place.azimuth > 0.0;
            const auto right = middle || place.azimuth < 0.0;

            if (width == 2)
            {
                const auto gain = place.main ? 1.0 : rootHalf;

                grid[channel * 2] = left ? gain : 0.0;
                grid[channel * 2 + 1] = right ? gain : 0.0;
                continue;
            }

            /*  To mono, the pair summed and 3 dB down, which is the table's
                own line: 0.7071 for the front pair, 1 for the middle, 0.5
                for everything else. */
            grid[channel] = place.main ? rootHalf : middle ? 1.0 : 0.5;
        }

        return grid;
    }

    Aim aimOf (std::string_view word, int width, const std::vector<double>& grid)
    {
        Field field;

        if (! fieldOf (word, field) || (width != 1 && width != 2))
            return {};

        const auto rows = grid.size() / static_cast<std::size_t> (width);

        if (rows < 4 || grid.size() % static_cast<std::size_t> (width) != 0)
            return {};

        const auto at = [&grid, width] (int channel, int side)
        {
            return grid[static_cast<std::size_t> (channel) * static_cast<std::size_t> (width) + static_cast<std::size_t> (side)];
        };

        //  Nothing on any channel but W, X and Y: Z, and every order above the first.
        for (std::size_t channel = 0; channel < rows; ++channel)
        {
            const auto index = static_cast<int> (channel);

            if (index == field.w || index == field.x || index == field.y)
                continue;

            for (int side = 0; side < width; ++side)
                if (! about (at (index, side), 0.0))
                    return {};
        }

        if (width == 1)
        {
            if (about (at (field.w, 0), field.wGain) && about (at (field.x, 0), 0.0) && about (at (field.y, 0), 0.0))
                return { Aim::Kind::allRound, 0.0 };

            if (! about (at (field.w, 0), 0.5 * field.wGain)
                  || ! about (std::hypot (at (field.x, 0), at (field.y, 0)), 0.5))
                return {};

            return { Aim::Kind::aimed, wrapped (std::atan2 (at (field.y, 0), at (field.x, 0)) * 180.0 / pi) };
        }

        //  W into both sides alike, and the right the left's mirror.
        if (! about (at (field.w, 0), 0.5 * field.wGain) || ! about (at (field.w, 1), 0.5 * field.wGain)
              || ! about (at (field.y, 1), -at (field.y, 0)) || ! about (at (field.x, 1), -at (field.x, 0))
              || ! about (std::hypot (at (field.x, 0), at (field.y, 0)), 0.5))
            return {};

        return { Aim::Kind::aimed, wrapped (std::atan2 (-at (field.x, 0), at (field.y, 0)) * 180.0 / pi) };
    }

    std::string rowLabel (std::string_view word, int channel)
    {
        if (const auto* layout = layoutNamed (word); layout != nullptr && channel >= 0)
        {
            if (layout->field)
            {
                //  The first order's four letters, in the file's order.
                if (channel < 4)
                    return std::string (1, layout->order[static_cast<std::size_t> (channel) * 2]);
            }
            else if (static_cast<std::size_t> (channel) < layout->places.size())
            {
                return std::string (layout->places[static_cast<std::size_t> (channel)].label);
            }
        }

        return std::to_string (channel + 1);
    }
}

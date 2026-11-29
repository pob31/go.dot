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
    A multichannel cue's mixdown, as a value (namespace draft 156).

    How a file wider than two becomes one channel or two: a level for each of
    its channels into the left and into the right, or into the one. The
    document holds it as `media/mixdown`, the file's channels by the width,
    row by row; this is the same grid as one struct, which is what crosses
    from the tick thread to the audio side - in an ArmRequest at arm, and
    through CueMixdown::set while the cue sounds, so a hand turning an
    Ambisonic field's aim is heard as it turns.

    NAMES NO JUCE OR TRACKTION TYPE, as EqSettings names none, and for its
    reasons.

    OFF BY CONSTRUCTION. A width of nought is no mixdown: the voice's head is
    not touched, which is every cue that is not a multichannel cue mixed down.

    EQUALITY IS BITWISE on the floats, as EqSettings' is: "did anything change
    since the last push" wants the bits and not a tolerance.
*/

#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wfg::audio
{
    struct MixdownSettings
    {
        /** How many channels of the file the grid has a row for. */
        int inputs = 0;

        /** One or two: mono or stereo. Nought is no mixdown at all. */
        int width = 0;

        /** `inputs` rows of `width` gains: channel 0's to the left, to the
            right, then channel 1's. Plain multipliers, and any sign: half an
            Ambisonic pair's levels are below nought. */
        std::vector<float> gains;

        bool on() const noexcept { return width > 0 && inputs > 0; }

        bool operator== (const MixdownSettings& other) const noexcept
        {
            if (inputs != other.inputs || width != other.width || gains.size() != other.gains.size())
                return false;

            for (std::size_t at = 0; at < gains.size(); ++at)
                if (std::bit_cast<std::uint32_t> (gains[at]) != std::bit_cast<std::uint32_t> (other.gains[at]))
                    return false;

            return true;
        }

        bool operator!= (const MixdownSettings& other) const noexcept { return ! (*this == other); }
    };
}

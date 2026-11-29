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
    THE BUILT-IN EQ'S AND DYNAMICS' NUMBERS THAT TAKE A LANE (namespace draft
    §153, the author's "every number"): each a row of the cue's (`eqB1Gain`),
    its curve over the file at `<row>Lane` - the value itself, not an offset
    (his pick) - and, while the faders are flipped, the knob riding it at
    `/godot/surface/<row>Ride`. A switch or a shape takes none: one flipping
    mid-cue is a click. The two families are armed by one REC each, `eq` and
    `dyn` (his pick); only what a knob moves is written.

    The rows' ranges and units are the parameter table's; this list says only
    which rows, in the order the window's menus show them.
*/

#include <array>
#include <string>
#include <string_view>

namespace wfg::cue
{
    struct ParamLane
    {
        std::string_view row;
        std::string_view family;    ///< `eq` or `dyn`: the REC that arms it
        std::string_view name;      ///< what the window's menu calls it
        bool frequency = false;     ///< a frequency, thinned on an octave's scale rather than in hertz
    };

    inline constexpr std::array<ParamLane, 27> paramLanes { {
        { "eqHpfFreq",        "eq",  "High-pass frequency", true },
        { "eqLpfFreq",        "eq",  "Low-pass frequency",  true },
        { "eqB1Freq",         "eq",  "Band 1 frequency",    true },
        { "eqB1Gain",         "eq",  "Band 1 gain",         false },
        { "eqB1Q",            "eq",  "Band 1 Q",            false },
        { "eqB2Freq",         "eq",  "Band 2 frequency",    true },
        { "eqB2Gain",         "eq",  "Band 2 gain",         false },
        { "eqB2Q",            "eq",  "Band 2 Q",            false },
        { "eqB3Freq",         "eq",  "Band 3 frequency",    true },
        { "eqB3Gain",         "eq",  "Band 3 gain",         false },
        { "eqB3Q",            "eq",  "Band 3 Q",            false },
        { "eqB4Freq",         "eq",  "Band 4 frequency",    true },
        { "eqB4Gain",         "eq",  "Band 4 gain",         false },
        { "eqB4Q",            "eq",  "Band 4 Q",            false },
        { "dynThreshold",     "dyn", "Compressor threshold", false },
        { "dynRatio",         "dyn", "Compressor ratio",     false },
        { "dynAttack",        "dyn", "Compressor attack",    false },
        { "dynRelease",       "dyn", "Compressor release",   false },
        { "dynKnee",          "dyn", "Compressor knee",      false },
        { "dynMakeup",        "dyn", "Compressor makeup",    false },
        { "dynGateThreshold", "dyn", "Gate threshold",       false },
        { "dynGateRange",     "dyn", "Gate range",           false },
        { "dynGateAttack",    "dyn", "Gate attack",          false },
        { "dynGateHold",      "dyn", "Gate hold",            false },
        { "dynGateRelease",   "dyn", "Gate release",         false },
        { "dynKeyLowCut",     "dyn", "Key low cut",          true },
        { "dynKeyHighCut",    "dyn", "Key high cut",         true },
    } };

    /** The two RECs that arm them (BKS's row gains them). */
    inline constexpr std::string_view eqLaneKey = "eq";
    inline constexpr std::string_view dynLaneKey = "dyn";

    /** The entry of a row that takes a lane, or null. */
    inline const ParamLane* paramLaneOf (std::string_view row) noexcept
    {
        for (const auto& lane : paramLanes)
            if (lane.row == row)
                return &lane;

        return nullptr;
    }

    inline bool isParamLane (std::string_view row) noexcept { return paramLaneOf (row) != nullptr; }

    /** The row a parameter's curve is written at, `<row>Lane`. */
    inline std::string paramLaneRow (std::string_view row) { return std::string (row) + "Lane"; }

    /** The knob's ride while flipped, `/godot/surface/<row>Ride`, and its row's name. */
    inline std::string paramRideRow (std::string_view row) { return std::string (row) + "Ride"; }
    inline std::string paramRideAddress (std::string_view row) { return "/godot/surface/" + paramRideRow (row); }

    /** The parameter a ride's row rides, or empty: `eqB1GainRide` is `eqB1Gain`'s. */
    inline std::string paramOfRideRow (std::string_view rideRow)
    {
        constexpr std::string_view leaf = "Ride";

        if (rideRow.size() <= leaf.size() || rideRow.substr (rideRow.size() - leaf.size()) != leaf)
            return {};

        const auto row = rideRow.substr (0, rideRow.size() - leaf.size());
        return isParamLane (row) ? std::string (row) : std::string {};
    }
}

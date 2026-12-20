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
    WHERE A FLIPPED SEND FADER'S RIDES LIVE (namespace draft §34, 152; §177):
    a mix's under its bus, `/godot/bus/<mix>/laneRide` and `/panRide`, an
    aux's under its own slot, `/godot/slot/<aux>/laneRide` and `/panRide` -
    each where the rest of what it is lives, so a reader listing the show's
    buses never meets an aux posing as one. The lane's key is the
    identifier either way: the send's `bus` row names a mix or an aux alike.

    Built and read here only, by the engine that publishes and writes them
    and by the surfaces and the window that ride them. std only.
*/

#include <optional>
#include <string>
#include <string_view>

namespace wfg::cue
{
    /** `/godot/bus/<key>/` for a mix, `/godot/slot/<key>/` for an aux. */
    inline std::string sendRideBase (std::string_view key, bool aux)
    {
        return std::string (aux ? "/godot/slot/" : "/godot/bus/") + std::string (key) + "/";
    }

    inline std::string sendLaneRideAddress (std::string_view key, bool aux)
    {
        return sendRideBase (key, aux) + "laneRide";
    }

    inline std::string sendPanRideAddress (std::string_view key, bool aux)
    {
        return sendRideBase (key, aux) + "panRide";
    }

    struct SendRide
    {
        std::string key;        ///< the mix's or the aux's identifier
        std::string row;        ///< `laneRide` or `panRide`
        bool aux = false;
    };

    /** A send's ride read back from its address, or nothing for any other node. */
    inline std::optional<SendRide> sendRideOf (std::string_view address)
    {
        for (const auto aux : { false, true })
        {
            const std::string_view prefix = aux ? "/godot/slot/" : "/godot/bus/";

            if (address.substr (0, prefix.size()) != prefix)
                continue;

            const auto rest = address.substr (prefix.size());
            const auto slash = rest.find ('/');

            if (slash == 0 || slash == std::string_view::npos)
                return std::nullopt;

            const auto row = rest.substr (slash + 1);

            if (row != "laneRide" && row != "panRide")
                return std::nullopt;

            return SendRide { std::string (rest.substr (0, slash)), std::string (row), aux };
        }

        return std::nullopt;
    }
}

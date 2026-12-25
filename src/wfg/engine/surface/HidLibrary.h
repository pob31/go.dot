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
    HIDAPI, HELD BY WHOEVER USES IT (namespace draft §95).

    hidapi has one `hid_init` and one `hid_exit` for the whole process, and
    `hid_exit` frees what every open device depends on. Two readers - the
    SpaceMouse's and the Stream Decks' - each starting and stopping on their
    own would pull the library out from under the other. So each holds it
    while its thread runs: the first hold initialises it, the last let-go
    exits it - both on a thread of the library's own, which is there from the
    one to the other, because on macOS the two must be the same thread and
    it must still exist (namespace draft §192, BXF; HidLibrary.cpp).

    Any thread; std only behind the header.
*/

#include <mutex>

namespace wfg::surface
{
    class HidLibrary
    {
    public:
        HidLibrary();
        ~HidLibrary();

        HidLibrary (const HidLibrary&) = delete;
        HidLibrary& operator= (const HidLibrary&) = delete;

        /*  ONE THREAD AT A TIME LISTS OR OPENS (audit 2026-12-24, A43). On
            macOS hidapi keeps one device manager for the process and brings
            it up to date on the run loop of whichever thread asks, so the
            SpaceMouse's thread and the Stream Decks', each looking for its
            own once a second, could walk the manager's set together - one
            handed entries the other was half-way through making. Held for a
            listing, from `hid_enumerate` to `hid_free_enumeration`, and for
            an open by path; never for a read or a write, which are one
            device's own and may wait. */
        static std::mutex& listing();
    };
}

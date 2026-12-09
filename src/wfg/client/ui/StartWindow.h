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
    THE START WINDOW (namespace draft §167, the author, 2026-12-09): New show...,
    Open show..., and the shows this machine opened last - what a launch with no
    show to open shows (engine/Console.h, `StartHost`).

    It replaces the empty show the launchers used to open from Go.dot's own
    folder. A tester made a performance from that show, and the performance,
    and every movie he converted to HAP for it, went into a folder Windows
    hides (%APPDATA%\Go.dot\Untitled) - with nothing on the screen to say so.
    Here a show is made in a folder somebody chose, and saved there, before
    anything is put in it.

    No engine runs behind it, so no key here does anything to a show: Esc is
    not PANIC in this window, because there is nothing to stop.
*/

#include <wfg/engine/Console.h>

#include <memory>

namespace wfg::client::ui
{
    /** The start window, as the console wants it handed over (Console.h, `StartFactory`). */
    std::unique_ptr<wfg::Client> makeStartWindow (const StartHost& host);
}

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
    HOW LONG AGO THE KEY NOW BEING HANDLED WAS PRESSED (audit 2027-01-02, C73).

    Esc and Esc again are told apart by the time between them, and a window that is
    busy handles both when it is free, in one breath: two presses a second apart were
    an Esc Esc, which cuts everything and runs no footer. The system says when each was
    pressed - Windows with the message, the Mac with the event. JUCE's key press has no
    time, and on Linux nothing here has one.

    STD ONLY, so that <windows.h> and AppKit stay in the .cpp and the .mm.
*/

namespace wfg::app
{
    /*  Milliseconds since the key or the button whose press the message thread is
        handling went down; nought where the system does not say, or says what cannot
        be. Message thread. */
    double pressAgeMs() noexcept;
}

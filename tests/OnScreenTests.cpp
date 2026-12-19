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

/*
    A window that comes back off the desktop is brought into view
    (app/OnScreen.h; the author, 2026-12-19). The arithmetic alone: two
    displays side by side, the second taken away, and the windows left
    where it was.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/app/OnScreen.h>

namespace
{
    using Area = juce::Rectangle<int>;

    const Area mainDisplay { 0, 0, 1920, 1040 };         // a task bar's height off the bottom
    const Area secondDisplay { 1920, 0, 1920, 1080 };
}

TEST_CASE ("on screen: a window in view is left exactly where it is")
{
    const Area window { 300, 200, 800, 600 };
    CHECK (wfg::app::intoView (window, { mainDisplay, secondDisplay }) == window);

    //  On the second display, while it is there.
    const Area there { 2400, 300, 900, 700 };
    CHECK (wfg::app::intoView (there, { mainDisplay, secondDisplay }) == there);
}

TEST_CASE ("on screen: a window half off an edge, its title strip in reach, is not fought")
{
    //  Most of it past the right edge, 200 pixels of its top still on the display.
    const Area window { 1720, 100, 900, 600 };
    CHECK (wfg::app::intoView (window, { mainDisplay }) == window);

    //  Hanging off the bottom, its top on the display.
    const Area low { 400, 900, 800, 600 };
    CHECK (wfg::app::intoView (low, { mainDisplay }) == low);
}

TEST_CASE ("on screen: a window left on a display that is gone comes back onto the one asked for")
{
    const Area window { 2400, 300, 900, 700 };
    const auto moved = wfg::app::intoView (window, { mainDisplay }, mainDisplay);

    CHECK (moved.getWidth() == 900);
    CHECK (moved.getHeight() == 700);
    CHECK (mainDisplay.contains (moved));
    CHECK (moved.getCentre() == mainDisplay.getCentre());
}

TEST_CASE ("on screen: with no display asked for, the nearest one takes it")
{
    const Area third { -1280, 0, 1280, 1024 };           // a display to the left of the main one
    const Area window { 4200, 100, 600, 400 };           // past the second display, which is gone
    const auto moved = wfg::app::intoView (window, { third, mainDisplay });

    CHECK (mainDisplay.contains (moved));
}

TEST_CASE ("on screen: a window larger than the display it comes to is shrunk to fit")
{
    const Area window { 1950, 0, 2400, 1200 };
    const auto moved = wfg::app::intoView (window, { mainDisplay }, mainDisplay);

    CHECK (moved == mainDisplay);
}

TEST_CASE ("on screen: a window whose title is above every display is pulled down onto it")
{
    //  Its centre on the display, its title strip above the top: kept across, brought down.
    const Area window { 500, -100, 800, 600 };
    const auto moved = wfg::app::intoView (window, { mainDisplay });

    CHECK (moved == Area { 500, 0, 800, 600 });
}

TEST_CASE ("on screen: a sliver of title on a display is not enough")
{
    //  Only 40 pixels of its top on the main display, at its right edge.
    const Area window { 1880, 100, 900, 600 };
    const auto moved = wfg::app::intoView (window, { mainDisplay }, mainDisplay);

    CHECK (moved != window);
    CHECK (mainDisplay.contains (moved));
}

TEST_CASE ("on screen: no displays known leaves the window alone")
{
    const Area window { 5000, 5000, 400, 300 };
    CHECK (wfg::app::intoView (window, {}) == window);
}

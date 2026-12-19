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
    A WINDOW THAT COMES BACK OFF THE DESKTOP IS BROUGHT INTO VIEW (the author,
    2026-12-19: "If the plugin's window is beyond the current desktop bounds,
    bring it back into view. This could happen if it's moved to a secondary
    display. This also affects the show settings window ... It might affect
    other child windows.").

    A window hidden on a display that has since gone - unplugged, or mirrored
    onto another - keeps its old place, and is shown there again: outside every
    display, where no hand can reach it. The system moves the windows it can
    see when a display goes; not the hidden ones. So each of Go.dot's windows
    is looked at as it is shown, and the plugin's window once a second too.

    IN VIEW is mine (2026-12-19, to be confirmed): its title strip - the top
    32 pixels of the window, frame included - on one display by at least 120
    pixels across (a third of a narrower window) and 16 down. A window that
    passes is left exactly where it is: one a hand parked half off an edge is
    not fought. One that fails goes to the display asked for - the one under
    the show's window - or else the display nearest it: shrunk to fit if it
    must be, kept where it was against that display if its centre is on it,
    and centred on it otherwise.
*/

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

namespace wfg::app
{
    /** The top of a window, frame included, that a hand needs to reach. */
    inline constexpr int titleStrip = 32;

    /** How much of that strip a display must show across, and down. */
    inline constexpr int inViewAcross = 120;
    inline constexpr int inViewDown = 16;

    /*  WHERE A WINDOW AT `window` (its outer frame, in the desktop's logical
        pixels) should be, given the displays' usable areas: `window` itself
        when it is in view. `preferred`, when not empty, is the area to bring
        it into; otherwise the area nearest it. Pure arithmetic, so it can be
        tested without a screen. */
    juce::Rectangle<int> intoView (juce::Rectangle<int> window,
                                   const std::vector<juce::Rectangle<int>>& areas,
                                   juce::Rectangle<int> preferred = {});

    /*  THE SAME FOR A WINDOW ON THE DESKTOP, as it is shown: the system's
        displays read now, its native frame counted, and its bounds set only
        when they change. `near`, when given and on the desktop, names the
        display to bring it to - the show's own window. Message thread. */
    void bringIntoView (juce::Component& window, const juce::Component* near = nullptr);
}

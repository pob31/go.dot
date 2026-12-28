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
    THE SHOW'S OWN KEYS IN A WINDOW THAT IS NOT THE MAIN ONE (audit 2026-12-24,
    A57; namespace draft §184).

    ASQ says Space and Esc are "GO and PANIC in every window". Esc was: each
    secondary window - Show settings, the video monitor, the network monitor,
    an OSC grid, a surface - answers it itself. Space did nothing in any of
    them, nor F8 nor F9, so an operator with the settings window in front
    pressed GO and nothing went.

    A window that has not used a key hands Space, F8 and F9 here, and here they
    go to the main window's own key handling: the same GO, the same latch
    against a held key, the same Pause and Doh!. A box being typed in has taken
    its space long before the window is asked. One process has one main window,
    which sets the hook when it is made and takes it away when it goes.

    AND THE SAVE KEY (proofread 2026-12-28, 09-window W10): an output renamed in
    Show settings and Ctrl/Cmd+S pressed there saved nothing and said nothing.
*/

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace wfg::client::ui::showKeys
{
    using Handler = std::function<bool (const juce::KeyPress&)>;

    //  The main window's key handling, or nothing while there is no main window.
    inline Handler& mainWindow()
    {
        static Handler hook;
        return hook;
    }

    //  Space, F8 or F9, unmodified, or Ctrl/Cmd+S, handed to the main window: whether it was one of them and was answered.
    inline bool pass (const juce::KeyPress& key)
    {
        const auto isOne = key == juce::KeyPress (juce::KeyPress::spaceKey)
                             || key == juce::KeyPress (juce::KeyPress::F8Key)
                             || key == juce::KeyPress (juce::KeyPress::F9Key)
                             || key == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0);

        return isOne && mainWindow() != nullptr && mainWindow() (key);
    }
}

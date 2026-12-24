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
    ONE ACTION PER KEY-DOWN, for the keys whose repeat is a second action
    nobody asked for (audit 2026-12-24, A49; namespace draft §183).

    JUCE hands a held key's repeats to `keyPressed` as it hands the press
    itself, and Space had nothing in the way: held for a second on a list of
    memos it was three GOs, one each time the engine's half-second debounce ran
    out. The transport strip and the cue list both answer Space, so the latch
    is one object the two share (`juce::SharedResourcePointer<KeyOnce>`): a key
    held while the focus moves from one to the other is still one press.

    IT LOOKS AT THE KEYBOARD ITSELF TO OPEN AGAIN, on a timer of its own, and
    does not wait to be told. `keyStateChanged` reaches whichever component has
    the focus, and a latch opened only there would stay shut if the key came up
    over a text box or another window - and the next Space would be swallowed,
    which for GO is the one failure worse than a second GO. So while a key is
    latched the keyboard is asked forty times a second whether it is still
    down, and the latch opens within that of its coming up, wherever the focus
    is.

    A PRESS WITH NO KEY DOWN IS A PRESS: one handed on by a plugin's window in
    its helper, or by a test, has no key in this process to be a repeat of.
*/

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <iterator>
#include <set>

namespace wfg::client::ui
{
    class KeyOnce final : private juce::Timer
    {
    public:
        KeyOnce() = default;
        ~KeyOnce() override { stopTimer(); }

        /*  Whether this `keyPressed` is the key going down, and not the
            keyboard repeating one already answered. */
        bool firstPress (int keyCode)
        {
            if (! down (keyCode))
            {
                held.erase (keyCode);
                return true;
            }

            if (! held.insert (keyCode).second)
                return false;

            startTimer (25);
            return true;
        }

        /*  Asked again now, for a caller that has just been told a key moved. */
        void look()
        {
            for (auto at = held.begin(); at != held.end();)
                at = down (*at) ? std::next (at) : held.erase (at);

            if (held.empty())
                stopTimer();
        }

        /*  What says whether a key is down: the keyboard, unless a test
            stands in for it. */
        std::function<bool (int keyCode)> isDown;

    private:
        bool down (int keyCode) const
        {
            return isDown ? isDown (keyCode) : juce::KeyPress::isKeyCurrentlyDown (keyCode);
        }

        void timerCallback() override { look(); }

        std::set<int> held;
    };
}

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
    A BUTTON A HAND PRESSES ONCE, however many of its fingers land on it
    (proofread 2026-12-28, 09-window W3): GO, PANIC, Doh! and Pause.

    On a touch screen each finger is a mouse of its own to JUCE, and its button
    keeps one state for them all: the first to lift was a click, and the second,
    if it had moved by a pixel since, put the button down again and was another.
    Two fingers slapped on PANIC were Esc Esc, which skips the footers.

    A HAND IS ONE PRESS, by the page's own rule (clients/console/gestures/
    press.js): made by the first of its fingers to lift still on the button, and
    whatever is on it then has nothing more to say. A finger that lands beside
    one of those, sooner than a second press may follow a first, is of the same
    hand. One that has rested there longer keeps nobody out, so a press is never
    lost to a forearm on the glass or to a lift the system never told of.

    One finger pressed twice, however quickly, is two presses, as the mouse's
    are.
*/

#include <wfg/client/model/Panic.h>
#include <wfg/client/ui/PointerKeys.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>
#include <map>

namespace wfg::client::ui
{
    class PressButton final : public juce::TextButton
    {
    public:
        using juce::TextButton::TextButton;

        void mouseDown (const juce::MouseEvent& event) override
        {
            const auto key = pointerKeyOf (event.source);
            const auto now = juce::Time::getMillisecondCounter();
            auto spent = false;

            for (const auto& [other, finger] : fingers)
                spent = spent || (other != key && finger.spent
                                    && now - finger.landed < static_cast<std::uint32_t> (model::Panic::doublePressMs));

            fingers[key] = { now, spent };
            juce::TextButton::mouseDown (event);
        }

        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (const auto finger = fingers.find (pointerKeyOf (event.source)); finger == fingers.end() || ! finger->second.spent)
                juce::TextButton::mouseDrag (event);
        }

        void mouseUp (const juce::MouseEvent& event) override
        {
            const auto finger = fingers.find (pointerKeyOf (event.source));
            const auto spent = finger != fingers.end() && finger->second.spent;

            if (finger != fingers.end())
                fingers.erase (finger);

            if (spent)
            {
                juce::TextButton::mouseExit (event);
                return;
            }

            /*  WHERE THIS FINGER IS, said again: another landing beside it, or
                leaving, has moved the one state the button has - and a stop
                would have been lost. The mouse is asked where it is as it moves. */
            if (event.source.isTouch() || event.source.isPen())
                juce::TextButton::mouseDrag (event);

            if (isDown())
                for (auto& [other, left] : fingers)
                    left.spent = true;

            juce::TextButton::mouseUp (event);      // last: the press itself, whatever it does
        }

    private:
        struct Finger
        {
            std::uint32_t landed = 0;
            bool spent = false;         ///< its hand's press has been made
        };

        std::map<int, Finger> fingers;
    };
}

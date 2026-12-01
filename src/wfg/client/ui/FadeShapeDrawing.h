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
    A FADE'S CUSTOM SHAPE, DRAWN (namespace draft §158): the time across, how
    far along the way up - from the bottom-left corner to the top-right, or,
    for the falling shape, from the top-left down to the bottom-right, as QLab
    draws its two curves. The ends are fixed; between them a click adds a
    point, a drag moves one, a double-click takes it off. What it says is
    handed back as the row's text, "t v t v ...", once the hand lets go - a
    record per gesture, not per pixel.
*/

#include <wfg/client/model/Theme.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::ui
{
    class FadeShapeDrawing final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        FadeShapeDrawing (const model::Theme& theme, bool falling);

        /*  THE ROW'S TEXT, shown - unless a hand is moving a point, which the
            poll must not take from under it. */
        void show (const std::string& text);

        /** Greyed and deaf, for a row that does not apply. */
        void setLive (bool live);

        std::function<void (const std::string& text)> onChange;

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        juce::Rectangle<float> plot() const;
        juce::Point<float> toScreen (double t, double v) const;
        std::pair<double, double> fromScreen (juce::Point<float>) const;
        int pointNear (juce::Point<float>) const;
        void handBack();

        const model::Theme& theme;
        bool falling = false;
        bool live = true;
        std::vector<std::pair<double, double>> points;     ///< (time, how far), between the ends
        int dragging = -1;
    };
}

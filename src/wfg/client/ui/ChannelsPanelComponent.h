/* This file is part of Go.dot — https://github.com/pob31/go.dot
 *
 * Copyright (C) 2026 Pierre-Olivier Boulant
 *
 * Go.dot is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. Go.dot is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
 * (LICENSE, at the repository root) for more details.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

/*
    A multichannel cue's two ways of playing, at the foot (namespace draft
    156, MC.5). The author's layout, asked 2026-11-29: the grid on the left,
    the graph on the right; a level read and typed in decibels, with a mark
    where it is turned over; and for the matrix a number and a sentence.

    ACROSS THE TOP, WHICH WAY: "Mixed down" and "To the matrix", one lit and
    marked - a cue plays one way or the other (BMA).

    MIXED DOWN. A line of what the file's channels are - the layout, whose
    menu fills the grid from its preset in one step - and whether it is mixed
    to stereo or to mono. Under it, on the left, THE GRID: a row a channel of
    the file, named as its layout names it, with its level into the left and
    into the right. A cell is clicked and typed into, in decibels, or turned
    with the wheel; a level turned over wears a mark, "inv", which a click
    flips - half an Ambisonic pair's are. On the right, THE GRAPH, seen from
    above with the front at the top: where each channel sits about the
    listener, by name; or, for an Ambisonic field, the pair - an arrow each
    for its left and its right - which a hand drags round to turn (Shift, by
    fifteen degrees). An LFE has no place and is said beside the circle.

    TO THE MATRIX. The output of the matrix the file starts at, a number, and
    one sentence: where its channels land, and how many do not.

    UNDER BOTH, WHAT IS HEARD OR WHAT IS MISSING, in words.

    EVERY GESTURE IS A NAMED COMMAND: a level, an aim, the way and the start
    are `node.set` on the cue's own rows - an aim dragged writes one address,
    so the drag is one step of undo - and a layout chosen is `media.mixdown`.
    What each writes is model/Channels.h's, tested there with no window.
*/

#include <wfg/client/ui/MenuHold.h>
#include <wfg/client/ui/TypedBox.h>
#include <wfg/client/model/Foot.h>
#include <wfg/client/model/Theme.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wfg::client::ui
{
    class ChannelsPanelComponent final : public juce::Component
    {
    public:
        struct Actions
        {
            /** One `node.set` on one of the cue's rows. */
            std::function<void (const std::string& address, const std::string& text)> set;

            /** `media.mixdown`: the grid filled from a layout's preset, to one channel or two. */
            std::function<void (const std::string& cueId, const std::string& layout, int width)> preset;

            /** A sentence for the panel's head. */
            std::function<void (const juce::String&)> say;
        };

        ChannelsPanelComponent (const model::Theme&, Actions);
        ~ChannelsPanelComponent() override;

        void applyTheme (const model::Theme&);

        /** The reading for this pass. */
        void show (const model::FootReading&);

        /** What is typed in a cell of the grid, written to the show and the cell left open: a save asks (proofread 2026-12-28, W10). */
        void commitTyping();

        void paint (juce::Graphics&) override;
        void resized() override;

        /*  FOR A TEST, without inventing a mouse: the controls, what the
            panel says under them, and the three gestures a pointer makes on
            the grid and the graph. */
        juce::TextButton& mixdownButton() noexcept   { return mixedDown; }
        juce::TextButton& matrixButton() noexcept    { return toMatrix; }
        juce::TextButton& stereoButton() noexcept    { return stereo; }
        juce::TextButton& monoButton() noexcept      { return mono; }
        juce::ComboBox& layoutMenu() noexcept        { return layouts; }
        juce::Slider& startBar() noexcept            { return start; }
        juce::String words() const                   { return juce::String::fromUTF8 (reading.channels.says.c_str()); }

        /** A level typed into a cell: the row a channel of the file from nought, the side 0 or 1. */
        void typeLevel (int row, int side, const juce::String& typed);

        /** A cell's level turned over. */
        void flip (int row, int side);

        /** The aim a pointer names at `x`, `y` from the graph's middle, x to the right and y ahead. */
        void aimToward (double x, double y, bool stepped);

    private:
        struct Grid;
        struct Graph;

        int scaled (int value) const;
        std::string rowsBase() const;
        void write (const std::string& row, const std::string& text);
        void chooseWay (const char* way);
        void chooseWidth (int width);
        void chooseLayout();
        bool mixedDownNow() const noexcept;
        bool matrixNow() const noexcept;

        model::Theme theme;
        Actions actions;
        model::FootReading reading;

        juce::TextButton mixedDown, toMatrix, stereo, mono;
        juce::ComboBox layouts;
        MenuHold layoutHold;                ///< a pick is left alone by the pass (audit 2026-12-26, B151)
        std::vector<std::string> layoutWords;
        juce::Label layoutLabel, toLabel, startLabel, saying;
        juce::Slider start { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
        typedBox::Answer<double> startAnswer;

        std::unique_ptr<Grid> grid;
        std::unique_ptr<Graph> graph;
        juce::Viewport gridScroll;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelsPanelComponent)
    };
}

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

#include <wfg/client/ui/ChannelsPanelComponent.h>

#include <wfg/client/model/Channels.h>
#include <wfg/client/ui/Look.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::ui
{
    namespace
    {
        //  The mark a lit button wears before its word: lit is not the colour alone (PRD 4.8).
        juce::String marked (const char* word, bool lit)
        {
            return lit ? juce::String::fromUTF8 ("\xe2\x97\x8f ") + word : juce::String (word);
        }
    }

    //==============================================================================
    /*  THE GRID: a row a channel of the file, a cell a side. Drawn, not built
        of boxes - a sixteen-channel field is thirty-two cells, and the one
        being typed into is the only one that needs a box. */
    struct ChannelsPanelComponent::Grid final : public juce::Component, public juce::SettableTooltipClient
    {
        explicit Grid (ChannelsPanelComponent& ownerToUse) : owner (ownerToUse)
        {
            setTooltip ("Click a level to type it, in dB - \"off\" for none - or turn it with the wheel"
                        " (Shift: finer). Click \"inv\" beside a level to turn it over.");

            addChildComponent (editor);
            editor.setEditable (false, false, false);
            /*  Return or a click away writes it; Escape puts the cell's own
                text back, and text that is as it was opened writes nothing. */
            editor.onEditorHide = [this]
            {
                const auto typed = editor.getText();
                const auto row = editingRow;
                const auto side = editingSide;

                editingRow = -1;
                editor.setVisible (false);

                if (row >= 0 && typed != openedWith)
                    owner.typeLevel (row, side, typed);
            };
        }

        int rowHeight() const      { return owner.scaled (22); }
        int labelWidth() const     { return owner.scaled (52); }
        int cellWidth() const      { return owner.scaled (96); }
        int markWidth() const      { return owner.scaled (30); }
        int sides() const          { return std::clamp (owner.reading.channels.width, 1, 2); }

        int wantedHeight() const
        {
            return rowHeight() * (1 + static_cast<int> (owner.reading.channels.rows.size()));
        }

        int wantedWidth() const
        {
            return labelWidth() + sides() * cellWidth();
        }

        juce::Rectangle<int> cellAt (int row, int side) const
        {
            return { labelWidth() + side * cellWidth(), rowHeight() * (row + 1), cellWidth(), rowHeight() };
        }

        //  Which cell a point is in: the row and the side, or -1.
        std::pair<int, int> hit (juce::Point<int> where) const
        {
            const auto row = where.y / std::max (1, rowHeight()) - 1;
            const auto side = where.x >= labelWidth() ? (where.x - labelWidth()) / std::max (1, cellWidth()) : -1;

            if (row < 0 || static_cast<std::size_t> (row) >= owner.reading.channels.rows.size()
                  || side < 0 || side >= sides())
                return { -1, -1 };

            return { row, side };
        }

        double levelAt (int row, int side) const
        {
            const auto& one = owner.reading.channels.rows[static_cast<std::size_t> (row)];
            return side == 0 ? one.left : one.right;
        }

        void paint (juce::Graphics& g) override
        {
            const auto& theme = owner.theme;
            const auto& rows = owner.reading.channels.rows;

            g.setFont (Look::font (theme, 12.0f));
            g.setColour (Look::colour (theme, "ink-dim"));

            //  What each column is.
            if (sides() == 2)
            {
                g.drawText ("Left", cellAt (-1, 0).reduced (owner.scaled (6), 0), juce::Justification::centredLeft);
                g.drawText ("Right", cellAt (-1, 1).reduced (owner.scaled (6), 0), juce::Justification::centredLeft);
            }
            else
            {
                g.drawText ("Mono", cellAt (-1, 0).reduced (owner.scaled (6), 0), juce::Justification::centredLeft);
            }

            for (std::size_t at = 0; at < rows.size(); ++at)
            {
                const auto row = static_cast<int> (at);
                const auto band = juce::Rectangle<int> (0, rowHeight() * (row + 1), getWidth(), rowHeight());

                g.setColour (Look::colour (theme, at % 2 == 0 ? "panel-in" : "panel"));
                g.fillRect (band.withTrimmedBottom (1));

                g.setColour (Look::colour (theme, "ink"));
                g.drawText (juce::String::fromUTF8 (rows[at].label.c_str()),
                            band.withWidth (labelWidth()).reduced (owner.scaled (6), 0),
                            juce::Justification::centredLeft, true);

                for (int side = 0; side < sides(); ++side)
                {
                    const auto level = levelAt (row, side);
                    auto cell = cellAt (row, side).reduced (owner.scaled (6), 0);
                    const auto word = model::gainWord (level);

                    //  "off" fainter than a level, the word itself saying which.
                    g.setColour (Look::colour (theme, word == "off" ? "ink-off" : "ink"));
                    g.drawText (juce::String (word), cell.withTrimmedRight (markWidth()), juce::Justification::centredLeft);

                    if (model::isInverted (level))
                    {
                        g.setColour (Look::colour (theme, "ink-dim"));
                        g.drawText ("inv", cell.removeFromRight (markWidth()), juce::Justification::centredLeft);
                    }
                }
            }
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            const auto [row, side] = hit (event.getPosition());

            if (row < 0)
                return;

            //  Its mark, at the cell's right: turned over, or back.
            if (event.x >= cellAt (row, side).getRight() - markWidth() - owner.scaled (6)
                  && model::isInverted (levelAt (row, side)))
            {
                owner.flip (row, side);
                return;
            }

            open (row, side, wordAt (row, side));
        }

        //  A cell's level as it is typed: its number alone, without the unit.
        juce::String wordAt (int row, int side) const
        {
            return juce::String (model::gainWord (levelAt (row, side))).upToFirstOccurrenceOf (" ", false, false);
        }

        void open (int row, int side, const juce::String& word)
        {
            editingRow = row;
            editingSide = side;
            openedWith = word;

            editor.setFont (Look::font (owner.theme, 12.0f));
            editor.setColour (juce::Label::backgroundColourId, Look::colour (owner.theme, "panel-in"));
            editor.setColour (juce::Label::textColourId, Look::colour (owner.theme, "ink"));
            editor.setBounds (cellAt (row, side));
            editor.setText (openedWith, juce::dontSendNotification);
            editor.setVisible (true);
            editor.showEditor();
        }

        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            const auto [row, side] = hit (event.getPosition());

            if (row < 0 || juce::approximatelyEqual (wheel.deltaY, 0.0f))
            {
                juce::Component::mouseWheelMove (event, wheel);
                return;
            }

            const auto level = levelAt (row, side);

            //  Nothing to turn from: a level that is off is typed.
            if (std::abs (level) < 1.0e-6)
                return;

            const auto step = (event.mods.isShiftDown() ? 0.1 : 0.5) * (wheel.deltaY > 0.0f ? 1.0 : -1.0);
            const auto decibels = std::round ((20.0 * std::log10 (std::abs (level)) + step) * 10.0) / 10.0;

            owner.typeLevel (row, side, juce::String (decibels, 1));
        }

        ChannelsPanelComponent& owner;
        juce::Label editor;
        juce::String openedWith;
        int editingRow = -1;
        int editingSide = 0;
    };

    /*  Closed as Return closes it, which writes it, and opened again on what it
        wrote: a cell of this grid is put away with its words, so it is not one the
        window's own rule can leave open (ui/TypedBox.h). */
    void ChannelsPanelComponent::commitTyping()
    {
        const auto* box = grid->editor.getCurrentTextEditor();
        const auto row = grid->editingRow;
        const auto side = grid->editingSide;

        if (box == nullptr || row < 0 || static_cast<std::size_t> (row) >= reading.channels.rows.size()
              || box->getText() == grid->openedWith)
            return;

        const auto typed = box->getText();
        const auto picked = box->getHighlightedRegion();
        const auto reads = model::gainTyped (typed.toStdString(), grid->levelAt (row, side)).has_value();

        static_cast<juce::Component&> (grid->editor).inputAttemptWhenModal();
        grid->open (row, side, reads ? typed : grid->wordAt (row, side));

        if (auto* again = grid->editor.getCurrentTextEditor())
            again->setHighlightedRegion (picked);
    }

    //==============================================================================
    /*  THE GRAPH: seen from above, the front at the top, the listener in the
        middle. Every channel by its name, never a dot alone (PRD 4.8). */
    struct ChannelsPanelComponent::Graph final : public juce::Component, public juce::SettableTooltipClient
    {
        explicit Graph (ChannelsPanelComponent& ownerToUse) : owner (ownerToUse) {}

        //  The circle's room: all of it but a line at the foot, where what has no place is said.
        juce::Rectangle<float> room() const
        {
            return getLocalBounds().withTrimmedBottom (owner.scaled (16)).toFloat()
                     .reduced (static_cast<float> (owner.scaled (24)), static_cast<float> (owner.scaled (18)));
        }

        juce::Point<float> middle() const   { return room().getCentre(); }

        float radius() const
        {
            return std::max (4.0f, 0.5f * std::min (room().getWidth(), room().getHeight()));
        }

        //  A place on the circle, x to the right and y ahead, as a point on the page.
        juce::Point<float> onPage (double x, double y, float scale = 1.0f) const
        {
            return { middle().x + static_cast<float> (x) * radius() * scale,
                     middle().y - static_cast<float> (y) * radius() * scale };
        }

        bool turns() const
        {
            const auto& channels = owner.reading.channels;
            return channels.field && channels.way == "mixdown" && channels.laidOut;
        }

        void arrow (juce::Graphics& g, double azimuth, const char* name) const
        {
            const auto tip = model::placeAt (azimuth, 0.86);
            const auto label = model::placeAt (azimuth, 1.0);

            g.drawArrow ({ middle(), onPage (tip.x, tip.y) }, static_cast<float> (owner.scaled (2)),
                         static_cast<float> (owner.scaled (9)), static_cast<float> (owner.scaled (9)));
            g.drawText (name, juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (owner.scaled (24)),
                                                      static_cast<float> (owner.scaled (16)))
                                .withCentre (onPage (label.x, label.y, 1.12f)),
                        juce::Justification::centred);
        }

        void paint (juce::Graphics& g) override
        {
            const auto& theme = owner.theme;
            const auto& channels = owner.reading.channels;
            const auto ink = Look::colour (theme, "ink");
            const auto faint = Look::colour (theme, "ink-dim");
            const auto r = radius();

            g.setFont (Look::font (theme, 12.0f));

            //  The circle about the listener, and which way is ahead.
            g.setColour (Look::colour (theme, "rule"));
            g.drawEllipse (juce::Rectangle<float> (2.0f * r, 2.0f * r).withCentre (middle()), 1.0f);

            //  Inside the circle, under its top: a channel's own name stands outside it there.
            g.setColour (faint);
            g.drawText ("front", juce::Rectangle<float> (static_cast<float> (owner.scaled (60)), static_cast<float> (owner.scaled (14)))
                                   .withCentre ({ middle().x, middle().y - 0.74f * r }), juce::Justification::centred);
            g.fillEllipse (juce::Rectangle<float> (static_cast<float> (owner.scaled (6)), static_cast<float> (owner.scaled (6)))
                             .withCentre (middle()));

            if (channels.way != "mixdown")
                return;

            if (channels.field)
            {
                using Kind = cue::mixdown::Aim::Kind;

                if (! channels.laidOut)
                    return;

                g.setColour (ink);

                if (channels.aim.kind == Kind::none)
                {
                    g.setColour (faint);
                    g.drawText ("set by hand", getLocalBounds().withTrimmedTop (getHeight() - owner.scaled (18)),
                                juce::Justification::centred);
                    return;
                }

                if (channels.aim.kind == Kind::allRound)
                {
                    //  W alone: every direction alike, drawn as that.
                    g.drawEllipse (juce::Rectangle<float> (1.2f * r, 1.2f * r).withCentre (middle()),
                                   static_cast<float> (owner.scaled (2)));
                    g.drawText ("all round", getLocalBounds().withTrimmedTop (getHeight() - owner.scaled (18)),
                                juce::Justification::centred);
                    return;
                }

                const auto aim = channels.aim.degrees;

                if (channels.width == 1)
                {
                    arrow (g, aim, "M");
                }
                else
                {
                    //  Back to back, a quarter turn either side of where the pair faces.
                    arrow (g, aim + 90.0, "L");
                    arrow (g, aim - 90.0, "R");

                    //  And where it faces, a mark on the circle: the thing a hand drags.
                    const auto facing = model::placeAt (aim, 1.0);
                    g.fillEllipse (juce::Rectangle<float> (static_cast<float> (owner.scaled (9)), static_cast<float> (owner.scaled (9)))
                                     .withCentre (onPage (facing.x, facing.y)));
                }

                return;
            }

            //  A surround layout: each channel where it sits, overhead on the inner ring.
            juce::String noPlace;

            for (const auto& place : channels.places)
            {
                const auto name = juce::String::fromUTF8 (place.label.c_str());

                if (place.lfe)
                {
                    noPlace = name + ": not in the mix";
                    continue;
                }

                const auto at = onPage (place.x, place.y);

                g.setColour (place.height ? faint : ink);
                g.fillEllipse (juce::Rectangle<float> (static_cast<float> (owner.scaled (5)), static_cast<float> (owner.scaled (5)))
                                 .withCentre (at));

                //  Its name outside the dot, away from the middle.
                const auto away = (at - middle());
                const auto length = std::max (1.0f, away.getDistanceFromOrigin());
                const auto out = at + away * (static_cast<float> (owner.scaled (14)) / length);

                g.drawText (name, juce::Rectangle<float> (static_cast<float> (owner.scaled (34)), static_cast<float> (owner.scaled (16)))
                                    .withCentre (out), juce::Justification::centred);
            }

            if (noPlace.isNotEmpty())
            {
                g.setColour (faint);
                g.drawText (noPlace, getLocalBounds().withTrimmedTop (getHeight() - owner.scaled (18)),
                            juce::Justification::centred);
            }
        }

        void point (const juce::MouseEvent& event)
        {
            if (! turns())
                return;

            const auto from = event.position - middle();
            owner.aimToward (static_cast<double> (from.x), static_cast<double> (-from.y), event.mods.isShiftDown());
        }

        void mouseDown (const juce::MouseEvent& event) override   { point (event); }
        void mouseDrag (const juce::MouseEvent& event) override   { point (event); }

        ChannelsPanelComponent& owner;
    };

    //==============================================================================
    ChannelsPanelComponent::ChannelsPanelComponent (const model::Theme& themeToUse, Actions actionsToUse)
        : theme (themeToUse), actions (std::move (actionsToUse))
    {
        grid = std::make_unique<Grid> (*this);
        graph = std::make_unique<Graph> (*this);

        for (auto* button : { &mixedDown, &toMatrix, &stereo, &mono })
        {
            button->setClickingTogglesState (false);
            button->setWantsKeyboardFocus (false);
            addAndMakeVisible (*button);
        }

        mixedDown.setTooltip ("The file's channels summed to one channel or two by the grid below, and from there a"
                              " mono or a stereo cue: its direct out, its sends, its EQ and plug-ins.");
        toMatrix.setTooltip ("Every channel of the file, through the cue's EQ and dynamics, onto consecutive outputs"
                             " of the show's matrix. No direct out and no sends.");
        stereo.setTooltip ("Mixed down to two channels.");
        mono.setTooltip ("Mixed down to one channel.");

        mixedDown.onClick = [this] { chooseWay ("mixdown"); };
        toMatrix.onClick = [this] { chooseWay ("matrix"); };
        stereo.onClick = [this] { chooseWidth (2); };
        mono.onClick = [this] { chooseWidth (1); };

        layoutLabel.setText ("Layout", juce::dontSendNotification);
        toLabel.setText ("to", juce::dontSendNotification);
        startLabel.setText ("From matrix output", juce::dontSendNotification);

        for (auto* label : { &layoutLabel, &toLabel, &startLabel, &saying })
        {
            label->setJustificationType (juce::Justification::centredLeft);
            addAndMakeVisible (*label);
        }

        layouts.setTextWhenNothingSelected ("what its channels are...");
        layouts.setTooltip ("What the file's channels are, in the file's own order. Choosing one fills the grid"
                            " from its preset, which is then yours to change.");
        layouts.onChange = [this] { chooseLayout(); };
        addAndMakeVisible (layouts);

        start.setRange (1.0, 2.0, 1.0);
        start.setValue (1.0, juce::dontSendNotification);
        start.setWantsKeyboardFocus (false);
        start.setTooltip ("The output of the matrix the file's first channel lands on. Its second lands on the"
                          " next, and so on.");
        start.onValueChange = [this]
        {
            startAnswer.wrote();
            write ("matrixStart", std::to_string (static_cast<int> (std::lround (start.getValue()))));
        };
        addAndMakeVisible (start);

        gridScroll.setViewedComponent (grid.get(), false);
        gridScroll.setScrollBarsShown (true, false);
        addAndMakeVisible (gridScroll);
        addAndMakeVisible (*graph);

        applyTheme (theme);
    }

    ChannelsPanelComponent::~ChannelsPanelComponent() = default;

    int ChannelsPanelComponent::scaled (int value) const
    {
        return juce::roundToInt (static_cast<double> (value) * theme.type);
    }

    std::string ChannelsPanelComponent::rowsBase() const
    {
        return "/godot/cue/" + reading.channels.cueId + "/";
    }

    bool ChannelsPanelComponent::mixedDownNow() const noexcept { return reading.channels.way == "mixdown"; }
    bool ChannelsPanelComponent::matrixNow() const noexcept    { return reading.channels.way == "matrix"; }

    void ChannelsPanelComponent::applyTheme (const model::Theme& themeToUse)
    {
        theme = themeToUse;

        for (auto* label : { &layoutLabel, &toLabel, &startLabel })
        {
            label->setFont (Look::font (theme, 12.0f));
            label->setColour (juce::Label::textColourId, Look::colour (theme, "ink-dim"));
        }

        saying.setFont (Look::font (theme, 12.0f));
        saying.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));

        start.setColour (juce::Slider::textBoxTextColourId, Look::colour (theme, "ink"));
        start.setColour (juce::Slider::textBoxBackgroundColourId, Look::colour (theme, "panel-in"));
        start.setColour (juce::Slider::textBoxOutlineColourId, Look::colour (theme, "rule"));

        resized();
        repaint();
    }

    void ChannelsPanelComponent::write (const std::string& row, const std::string& text)
    {
        if (actions.set && ! reading.channels.cueId.empty())
            actions.set (rowsBase() + row, text);
    }

    void ChannelsPanelComponent::chooseWay (const char* way)
    {
        //  The lit one pressed again stays: a cue plays one way or the other.
        if (reading.channels.way != way)
            write ("multichannel", way);
    }

    void ChannelsPanelComponent::chooseWidth (int width)
    {
        const auto& channels = reading.channels;

        if (channels.width == width)
            return;

        /*  Its layout's preset again, at the new width: one channel or two is
            the shape of every row, so the grid is made anew - and said, since
            a level set by hand goes with it. */
        if (channels.layout != "none" && actions.preset)
        {
            actions.preset (channels.cueId, channels.layout, width);

            if (actions.say && channels.laidOut)
                actions.say ("The grid was filled again from its layout, for " + juce::String (width == 1 ? "mono" : "stereo") + ".");

            return;
        }

        //  No layout said: an empty grid takes either width, one written by hand is emptied first.
        if (channels.laidOut)
            write ("mixdown", {});

        write ("mixdownWidth", std::to_string (width));
    }

    void ChannelsPanelComponent::chooseLayout()
    {
        const auto picked = layouts.getSelectedItemIndex();

        if (picked < 0 || static_cast<std::size_t> (picked) >= layoutWords.size() || ! actions.preset)
            return;

        //  The one it has already: nothing to fill the grid from again.
        if (layoutWords[static_cast<std::size_t> (picked)] == reading.channels.layout && reading.channels.laidOut)
            return;

        actions.preset (reading.channels.cueId, layoutWords[static_cast<std::size_t> (picked)], reading.channels.width);
    }

    void ChannelsPanelComponent::typeLevel (int row, int side, const juce::String& typed)
    {
        const auto& rows = reading.channels.rows;

        if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
            return;

        const auto was = side == 0 ? rows[static_cast<std::size_t> (row)].left : rows[static_cast<std::size_t> (row)].right;
        const auto level = model::gainTyped (typed.toStdString(), was);

        if (! level.has_value())
        {
            if (actions.say)
                actions.say ("\"" + typed + "\" is no level: a number of dB, or \"off\".");

            return;
        }

        if (const auto text = model::gridWith (reading.channels, row, side, *level); ! text.empty())
            write ("mixdown", text);
    }

    void ChannelsPanelComponent::flip (int row, int side)
    {
        const auto& rows = reading.channels.rows;

        if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
            return;

        const auto was = side == 0 ? rows[static_cast<std::size_t> (row)].left : rows[static_cast<std::size_t> (row)].right;

        if (const auto text = model::gridWith (reading.channels, row, side, -was); ! text.empty())
            write ("mixdown", text);
    }

    void ChannelsPanelComponent::aimToward (double x, double y, bool stepped)
    {
        if (! reading.channels.field || ! reading.channels.laidOut)
            return;

        if (const auto text = model::gridAimed (reading.channels, model::aimToward (x, y, stepped ? 15.0 : 0.0));
            ! text.empty())
            write ("mixdown", text);
    }

    void ChannelsPanelComponent::show (const model::FootReading& readingToShow)
    {
        const auto before = reading.channels;
        reading = readingToShow;

        const auto& channels = reading.channels;
        const auto mixed = mixedDownNow();
        const auto matrix = matrixNow();

        mixedDown.setButtonText (marked ("Mixed down", mixed));
        toMatrix.setButtonText (marked ("To the matrix", matrix));
        mixedDown.setToggleState (mixed, juce::dontSendNotification);
        toMatrix.setToggleState (matrix, juce::dontSendNotification);

        stereo.setButtonText (marked ("Stereo", mixed && channels.width == 2));
        mono.setButtonText (marked ("Mono", mixed && channels.width == 1));
        stereo.setToggleState (mixed && channels.width == 2, juce::dontSendNotification);
        mono.setToggleState (mixed && channels.width == 1, juce::dontSendNotification);

        /*  THE MENU, made again only when what it offers has changed - a
            menu rebuilt every pass shuts under the hand that opened it. */
        std::vector<std::string> offered;
        juce::StringArray lines;

        for (const auto& one : channels.layouts)
        {
            offered.push_back (one.word);
            lines.add (juce::String::fromUTF8 (one.label.c_str()));
        }

        const auto layoutHeld = layoutHold.holds (layouts, channels.cueId);

        if (! layoutHeld && (offered != layoutWords || before.fileChannels != channels.fileChannels))
        {
            layoutWords = offered;
            layouts.clear (juce::dontSendNotification);

            for (int at = 0; at < lines.size(); ++at)
            {
                layouts.addItem (lines[at], at + 1);
                layouts.setItemEnabled (at + 1, channels.layouts[static_cast<std::size_t> (at)].fits);
            }
        }

        const auto chosen = static_cast<int> (std::find (layoutWords.begin(), layoutWords.end(), channels.layout)
                                                - layoutWords.begin());

        if (! layoutHeld)
            layouts.setSelectedItemIndex (chosen < static_cast<int> (layoutWords.size()) ? chosen : -1,
                                          juce::dontSendNotification);

        //  The start: as many outputs as the matrix has, one where the show has none.
        const auto outputs = std::max (1, channels.matrixOutputs);

        if (static_cast<int> (std::lround (start.getMaximum())) != outputs)
            start.setRange (1.0, static_cast<double> (std::max (outputs, 2)), 1.0);

        if (! start.isMouseButtonDown (true))
            typedBox::follow (start, static_cast<double> (std::clamp (channels.matrixStart, 1, std::max (outputs, 2))),
                              startAnswer);

        saying.setText (juce::String::fromUTF8 (channels.says.c_str()), juce::dontSendNotification);

        for (auto* part : std::initializer_list<juce::Component*> { &layoutLabel, &layouts, &toLabel, &stereo, &mono,
                                                                    &gridScroll, graph.get() })
            part->setVisible (mixed);

        for (auto* part : std::initializer_list<juce::Component*> { &startLabel, &start })
            part->setVisible (matrix);

        graph->setTooltip (channels.field ? juce::String ("Drag round the circle to turn where the pair faces; Shift, by 15 degrees.")
                                          : juce::String ("Where each channel of the file sits about the listener, seen from above."));

        if (before.rows.size() != channels.rows.size() || before.width != channels.width || before.way != channels.way)
            resized();

        grid->repaint();
        graph->repaint();
    }

    void ChannelsPanelComponent::paint (juce::Graphics& g)
    {
        //  Neither way chosen: an audio cue like any other, and the panel says how it becomes one.
        if (mixedDownNow() || matrixNow() || ! reading.channels.valid)
            return;

        g.setFont (Look::font (theme, 12.0f));
        g.setColour (Look::colour (theme, "ink-dim"));
        g.drawFittedText ("This cue plays to its direct out and its sends as it is. Choose above to mix its file's"
                          " channels down, or to send them to the matrix.",
                          getLocalBounds().withTrimmedTop (scaled (40)).reduced (scaled (10), 0).withHeight (scaled (40)),
                          juce::Justification::topLeft, 2);
    }

    void ChannelsPanelComponent::resized()
    {
        auto area = getLocalBounds().reduced (scaled (8), scaled (4));

        /*  THE GRAPH ON THE RIGHT, AT THE PANEL'S FULL HEIGHT (the author's
            layout, 2026-11-29): a foot panel is wide and low, and a circle
            wants all the height there is - so it stands beside the controls
            and the grid, not under them. */
        if (graph != nullptr)
        {
            const auto wide = std::clamp (area.getHeight() + scaled (60), scaled (160), std::max (scaled (160), area.getWidth() / 2));

            graph->setBounds (area.removeFromRight (wide));
            area.removeFromRight (scaled (10));
        }

        auto ways = area.removeFromTop (scaled (26));
        mixedDown.setBounds (ways.removeFromLeft (scaled (130)).reduced (0, 1));
        ways.removeFromLeft (scaled (6));
        toMatrix.setBounds (ways.removeFromLeft (scaled (130)).reduced (0, 1));

        area.removeFromTop (scaled (4));

        auto line = area.removeFromTop (scaled (26));

        /*  What is heard or missing: under the grid when mixed down, and
            straight under the number when sent to the matrix, where there is
            nothing between them. */
        if (matrixNow())
            saying.setBounds (area.withTrimmedTop (scaled (4)).withHeight (scaled (20)));
        else
            saying.setBounds (area.removeFromBottom (scaled (20)));

        //  To the matrix: the number, on the same line the layout takes.
        auto matrixLine = line;
        startLabel.setBounds (matrixLine.removeFromLeft (scaled (136)));
        start.setBounds (matrixLine.removeFromLeft (scaled (120)).reduced (0, 1));

        //  Mixed down: the layout, and one channel or two.
        layoutLabel.setBounds (line.removeFromLeft (scaled (50)));
        layouts.setBounds (line.removeFromLeft (std::clamp (line.getWidth() - scaled (190), scaled (120), scaled (300)))
                             .reduced (0, 1));
        line.removeFromLeft (scaled (10));
        toLabel.setBounds (line.removeFromLeft (scaled (20)));
        stereo.setBounds (line.removeFromLeft (scaled (76)).reduced (0, 1));
        line.removeFromLeft (scaled (4));
        mono.setBounds (line.removeFromLeft (scaled (76)).reduced (0, 1));

        area.removeFromTop (scaled (4));

        //  The grid under them, on the left: as wide as its columns, scrolled where the file is long.
        if (grid != nullptr)
        {
            gridScroll.setBounds (area.withWidth (std::min (area.getWidth(),
                                                            grid->wantedWidth() + gridScroll.getScrollBarThickness() + scaled (4))));
            grid->setSize (grid->wantedWidth(), grid->wantedHeight());
        }
    }
}

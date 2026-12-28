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

#include <wfg/client/ui/CueListComponent.h>
#include <wfg/engine/audio/CompressedSound.h>

#include <wfg/client/model/Text.h>
#include <wfg/client/model/TimeText.h>

#include <wfg/client/model/Video.h>
#include <wfg/client/model/Flags.h>
#include <wfg/client/model/Icons.h>
#include <wfg/client/model/NewCue.h>
#include <wfg/client/model/LoadToTime.h>
#include <wfg/client/model/NewCueMenus.h>
#include <wfg/client/model/Patch.h>
#include <wfg/client/model/Timecode.h>

#include <wfg/client/ui/Icons.h>
#include <wfg/client/ui/Look.h>

#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/process/ScriptText.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <array>
#include <iterator>
#include <memory>
#include <utility>

namespace wfg::client::ui
{
    void CueListComponent::revealCue (const std::string& id)
    {
        for (std::size_t index = 0; index < rows.size(); ++index)
            if (rows[index].id == id)
            { list.scrollToEnsureRowIsOnscreen (static_cast<int> (index)); return; }
    }

    void CueListComponent::revealRows (int first, int last)
    {
        auto* view = list.getViewport();

        if (view == nullptr)
            return;

        //  The bottom asked first and the top second, so the top wins when both cannot.
        const auto height = juce::jmax (1, list.getRowHeight());
        const auto shown = view->getMaximumVisibleHeight();
        const auto was = view->getViewPositionY();
        auto top = was;

        if ((last + 1) * height > top + shown)
            top = (last + 1) * height - shown;

        if (first * height < top)
            top = first * height;

        if (top != was)
            view->setViewPosition (view->getViewPositionX(), juce::jmax (0, top));
    }
    namespace
    {
        /*  THE COLUMNS, as fractions of the width left after the number and
            the times, which are fixed. The author asked for preWait, duration
            and postWait as columns on the page and they are the same three
            here, in the same order - "something logical time wise", their
            words, and the order somebody works in rather than the alphabet. */
        constexpr int numberChars = 6;

        /*  THE PARK GUTTER, where the pointer stands and the one place a click
            parks it (namespace draft §97). Twice the two it was, and with a
            ground of its own: at two it read as the list's margin, and a
            friend of the author's trying Go.dot for the first time did not
            find it (2026-10-20) - "this one important detail is not obvious".
            Every carving that steps past the gutter asks `gutterSpanChars`.

            THREE GREY AND ONE OF AIR (the author, 2026-10-20: "the column can
            be a bit narrower and in exchange add a little padding before cue.
            So the grey C isn't stuck to the grey background"). The grey is
            the column and the one place a click parks; the unit after it is
            the row's own ground, so a number never touches the grey. The two
            add to the four the column first had, so nothing else moved. */
        constexpr int gutterChars = 3;
        constexpr int gutterGapChars = 1;
        constexpr int gutterSpanChars = gutterChars + gutterGapChars;

        /*  TWICE THE SIZE THEY WERE (author, 2026-09-18: "you can enlarge these
            triangles two fold"). A twist is the one control on a row and it was
            drawn at the size of a word beside it. The glyph's ink is about half
            its em, so a cell one indent wide still holds it - and the number
            lives here rather than at three call sites so the three twists in
            this window cannot come to differ. */
        constexpr float twistHeight = 22.0f;
        constexpr int timeChars = 6;
        constexpr int kindChars = 8;

        /*  HOW READY THE CUE IS, a mark in a cell of its own just left of the
            kind (namespace draft §48, AAS): where the eye going down the kinds
            finds it, and never moved by a long name. */
        constexpr int readyChars = 3;

        /*  A FLAGGED CUE'S FLAG, in a cell of its own directly left of the kind
            (the author, 2026-10-15: "Can the flag icon be placed to the left of
            the cue type"; namespace draft §63, ALQ): one column down the list,
            whatever the name, and the readiness cell one step further left. */
        constexpr int flagChars = 2;

        /*  CUT, COPY AND PASTE AS THREE PICTURES ON ONE LINE, at the head of
            the list's right-click (the author, 2026-10-17: "These actions can
            be shown as three glyphs instead of text"). Each says its word and
            its keys in a tooltip (PRD §4.8). A press on a picture closes the
            menu with that verb, so the line is three items side by side; one
            that cannot act now is drawn faint and takes no press. A release
            counts only over the picture it was pressed on, so the button that
            opened the menu can never choose for the hand. */
        class ClipboardGlyphs final : public juce::PopupMenu::CustomComponent,
                                      public juce::TooltipClient
        {
        public:
            ClipboardGlyphs (double typeToUse, std::array<bool, 3> mayToUse, std::shared_ptr<int> chosenToUse)
                : juce::PopupMenu::CustomComponent (false),
                  type (typeToUse), may (mayToUse), chosen (std::move (chosenToUse))
            {
            }

            //  In the Edit menu's order.
            static constexpr int cut = 0, copy = 1, paste = 2;

            void getIdealSize (int& idealWidth, int& idealHeight) override
            {
                idealHeight = juce::roundToInt (36.0 * type);
                idealWidth = idealHeight * 4;
            }

            void paint (juce::Graphics& g) override
            {
                const auto side = static_cast<float> (getHeight()) * 0.55f;

                for (int at = 0; at < 3; ++at)
                {
                    const auto cell = cellBounds (at);

                    if (at == hovered && may[static_cast<std::size_t> (at)])
                    {
                        g.setColour (findColour (juce::PopupMenu::highlightedBackgroundColourId));
                        g.fillRoundedRectangle (cell.reduced (3.0f), 4.0f);
                    }

                    const auto ink = findColour (juce::PopupMenu::textColourId)
                                         .withMultipliedAlpha (may[static_cast<std::size_t> (at)] ? 1.0f : 0.35f);

                    icons::draw (g, at == cut ? model::Icon::cut : at == copy ? model::Icon::copy : model::Icon::paste,
                                 cell.withSizeKeepingCentre (side, side), ink);
                }
            }

            juce::String getTooltip() override
            {
                if (hovered < 0)
                    return {};

                const auto key = hovered == cut ? 'x' : hovered == copy ? 'c' : 'v';
                const auto word = hovered == cut ? "Cut" : hovered == copy ? "Copy" : "Paste";

                return juce::String (word) + " ("
                     + juce::KeyPress (key, juce::ModifierKeys::commandModifier, 0).getTextDescriptionWithIcons() + ")";
            }

            void mouseMove (const juce::MouseEvent& event) override  { hover (cellAt (event.x)); }
            void mouseExit (const juce::MouseEvent&) override         { hover (-1); }
            void mouseDown (const juce::MouseEvent& event) override  { pressed = cellAt (event.x); }

            void mouseUp (const juce::MouseEvent& event) override
            {
                const auto at = cellAt (event.x);

                if (at < 0 || at != pressed || ! may[static_cast<std::size_t> (at)] || ! contains (event.getPosition()))
                    return;

                *chosen = at;
                triggerMenuItem();
            }

        private:
            double type = 1.0;
            std::array<bool, 3> may;
            std::shared_ptr<int> chosen;
            int hovered = -1, pressed = -1;

            juce::Rectangle<float> cellBounds (int at) const
            {
                const auto width = static_cast<float> (getWidth()) / 3.0f;
                return { width * static_cast<float> (at), 0.0f, width, static_cast<float> (getHeight()) };
            }

            int cellAt (int x) const
            {
                return getWidth() > 0 ? juce::jlimit (0, 2, x * 3 / getWidth()) : -1;
            }

            void hover (int at)
            {
                if (at == hovered)
                    return;

                hovered = at;
                repaint();
            }
        };

        /*  ONE FILE ONTO ONE MEDIA CUE NAMES ITS FILE, which is asked before
            anything else a dropped file could mean. More than one file could
            not, and a cue of another kind has no file to name. */
        bool namesItsFile (const juce::StringArray& files, const model::Row& entry)
        {
            return files.size() == 1 && entry.rowKind == model::RowKind::cue && entry.kind == "media";
        }

        juce::String sectionWord (model::Section section)
        {
            switch (section)
            {
                case model::Section::persistent: return "persistent";
                case model::Section::header:     return "header";
                case model::Section::footer:     return "footer";
                case model::Section::member:     break;
            }

            return {};
        }
    }

    CueListComponent::CueListComponent (const model::Theme& themeToUse, Actions actionsToUse)
        : actions (std::move (actionsToUse)), theme (themeToUse)
    {
        list.setRowHeight (rowHeight());
        list.setWantsKeyboardFocus (false);     // the arrows are this component's
        list.getViewport()->setScrollBarsShown (true, false);
        addAndMakeVisible (list);
        addAndMakeVisible (pointerHeading);

        /*  THE CELL EDITOR rides on the list's own scrolling surface, so a
            box opened over a row stays over it when the list scrolls. Enter
            commits, Esc cancels - both inside the box, so neither reaches the
            shell and Esc is never PANIC - and the focus leaving commits too,
            which is what a click elsewhere does. */
        editor.setSelectAllWhenFocused (true);
        editor.setMultiLine (false);
        editor.onReturnKey = [this] { commitEdit(); };
        editor.onEscapeKey = [this] { cancelEdit(); };
        /*  A FOCUS LOSS THAT ARRIVES LATE IS NOT ONE. The editor's callback is
            posted, not called: it lands on the next pass of the message
            loop. An arrow moving the edit hides the box (posting the loss),
            opens it again on the next row with the focus, and only then is
            the stale loss delivered - and it used to commit and shut the new
            box, which is why the arrows seemed to do nothing (traced
            2026-09-18). A loss reported while the box has the focus is
            that stale one, and is ignored. */
        editor.onFocusLost = [this]
        {
            if (editing() && ! editor.hasKeyboardFocus (true))
                commitEdit();
        };

        if (auto* surface = list.getViewport()->getViewedComponent())
            surface->addChildComponent (editor);

        setWantsKeyboardFocus (true);
        applyTheme (theme);
    }

    int CueListComponent::rowHeight() const noexcept
    {
        return juce::roundToInt (theme.row * theme.type);
    }

    /*  THE LEFT EDGE EVERY RAIL IS MEASURED FROM: past the padding, the park
        gutter and the number column, which is where a row's own indented part
        begins. Both painters removed exactly these three by hand and got the
        same answer; asking once is what stops the next edit to either from
        being the one that separates them. */
    int CueListComponent::railsOrigin() const noexcept
    {
        const auto unit = juce::roundToInt (theme.type * 7.0);

        return unit / 2 + gutterSpanChars * unit + numberChars * unit;
    }

    /** Where the rail of the Nth enclosing container stands. Level 1 is the outermost. */
    int CueListComponent::railAt (int level) const noexcept
    {
        const auto indent = juce::roundToInt (theme.type * 7.0) * 2;

        return railsOrigin() + (level - 1) * indent + indent / 2;
    }

    /*  THE RAILS OF WHATEVER HOLDS THIS ROW, and it is asked of the row's
        DEPTH alone - so a cue, a group and a section's band all draw the same
        line in the same place, which is the whole of what makes the bracket
        read as one shape rather than as several that nearly line up. */
    void CueListComponent::paintRails (const model::Row& entry, int row, juce::Graphics& g,
                                       int height)
    {
        const auto indent = juce::roundToInt (theme.type * 7.0) * 2;
        const auto middle = height / 2;

        g.setColour (Look::colour (theme, "rule"));

        for (int level = 1; level <= entry.depth; ++level)
        {
            /*  Does this level's run end on this row? The walk lays a
                container's rows out contiguously, so the next row shallower
                than the level is where that level closes. */
            const auto next = static_cast<std::size_t> (row) + 1;
            const auto closes = next >= rows.size() || rows[next].depth < level;

            g.fillRect (railAt (level), 0, 1, closes ? middle : height);

            if (closes)
                g.fillRect (railAt (level), middle, indent / 2, 1);
        }
    }

    void CueListComponent::applyTheme (const model::Theme& themeToUse)
    {
        theme = themeToUse;

        list.setRowHeight (rowHeight());
        list.setColour (juce::ListBox::backgroundColourId, Look::colour (theme, "panel-cue"));
        list.setColour (juce::ListBox::outlineColourId, Look::colour (theme, "rule"));
        pointerHeading.setTheme (theme);

        resized();
        repaint();
    }

    void CueListComponent::paintGutterGround (juce::Graphics& g, int height) const
    {
        const auto unit = juce::roundToInt (theme.type * 7.0);

        g.setColour (Look::colour (theme, "gutter"));
        g.fillRect (unit / 2, 0, gutterChars * unit, height);
    }

    juce::String CueListComponent::pointerWords()
    {
        return juce::String::fromUTF8 ("\xe2\x96\xb6 marks the cue GO fires next: the standby. Click in this"
                                       " column on any cue to move the \xe2\x96\xb6 there; \xe2\x86\x91 and"
                                       " \xe2\x86\x93 move it one cue at a time. Its row is lit amber, and its"
                                       " name stands beside the GO button.");
    }

    juce::String CueListComponent::noStandbyWords()
    {
        return juce::String::fromUTF8 ("no standby: click in the \xe2\x96\xb6 column beside a cue to park it there");
    }

    void CueListComponent::PointerHeading::setTheme (const model::Theme& themeToUse)
    {
        theme = themeToUse;
        setTooltip (pointerWords());
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        repaint();
    }

    void CueListComponent::PointerHeading::paint (juce::Graphics& g)
    {
        /*  THE SAME GLYPH IN THE SAME AMBER as the one on the standby's row,
            so the heading names its column by showing what stands in it - and
            on the gutter's ground, so it reads as the head of that column. */
        g.fillAll (Look::colour (theme, "gutter"));
        g.setColour (Look::colour (theme, "standby"));
        g.setFont (Look::font (theme, 13.0f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6")),
                    getLocalBounds(), juce::Justification::centred, false);
    }

    void CueListComponent::PointerHeading::mouseUp (const juce::MouseEvent& event)
    {
        /*  A CLICK KEEPS THE WORDS UP (the author, 2026-10-20: a hover tip and
            a card on a click), for whoever did not wait for the tooltip. The
            card is the tooltip's sentences, wrapped, on the heading's ground;
            a click anywhere else puts it away. */
        if (! event.mouseWasClicked() || event.mods.isPopupMenu())
            return;

        class Card final : public juce::Component
        {
        public:
            explicit Card (const model::Theme& themeToUse) : theme (themeToUse)
            {
                const auto width = juce::roundToInt (320.0 * theme.type);

                layout.createLayout (text(), static_cast<float> (width - margin() * 2));
                setSize (width, juce::roundToInt (layout.getHeight()) + margin() * 2);
            }

            void paint (juce::Graphics& g) override
            {
                g.fillAll (Look::colour (theme, "panel-high"));
                layout.draw (g, getLocalBounds().reduced (margin()).toFloat());
            }

        private:
            int margin() const { return juce::roundToInt (10.0 * theme.type); }

            juce::AttributedString text() const
            {
                juce::AttributedString said;
                said.append ("The standby pointer\n", Look::font (theme, 14.0f).boldened(),
                             Look::colour (theme, "standby"));
                said.append (pointerWords(), Look::font (theme, 13.0f), Look::colour (theme, "ink"));
                return said;
            }

            model::Theme theme;
            juce::TextLayout layout;
        };

        juce::CallOutBox::launchAsynchronously (std::make_unique<Card> (theme), getScreenBounds(), nullptr);
    }

    bool CueListComponent::isChosen (const std::string& id) const
    {
        return ! id.empty() && std::find (chosen.begin(), chosen.end(), id) != chosen.end();
    }

    //==========================================================================
    //  Editing in place
    void CueListComponent::setEditable (bool editableToUse)
    {
        const auto locking = editable && ! editableToUse;
        editable = editableToUse;

        if (! editable && editing())
            cancelEdit();

        /*  LOCKED, THE POINTER IS BROUGHT BACK INTO VIEW, once: open for
            editing the list stayed where the hand was working (see `show`). */
        if (locking && standbyRow >= 0 && standbyRow < static_cast<int> (rows.size()))
            revealRows (standbyRow, standbyRow);
    }

    CueListComponent::Cells CueListComponent::cellsFor (const model::Row& entry, int width, int height) const
    {
        /*  THE SAME CARVING THE PAINTER DOES, in the same order, so the box
            lands on the words: the gutter, the three times from the right,
            the kind, the number from the left, the depth's indent and the
            group's mark, and the name is what is left. */
        const auto unit = juce::roundToInt (theme.type * 7.0);
        const auto pad = unit / 2;
        const auto indent = unit * 2;

        auto area = juce::Rectangle<int> (0, 0, width, height).reduced (pad, 0);
        area.removeFromLeft (gutterSpanChars * unit);

        Cells cells;
        cells.postWait = area.removeFromRight (timeChars * unit);
        cells.duration = area.removeFromRight (timeChars * unit);
        cells.preWait = area.removeFromRight (timeChars * unit);
        area.removeFromRight (kindChars * unit);
        area.removeFromRight (flagChars * unit);
        area.removeFromRight (readyChars * unit);
        cells.number = area.removeFromLeft (numberChars * unit);
        area.removeFromLeft (entry.depth * indent);
        area.removeFromLeft (indent);

        //  A group's mode picture, in the cell after its twist, and the air after either picture.
        if (entry.isGroup)
            area.removeFromLeft (indent);

        area.removeFromLeft (pad);

        cells.name = area;
        return cells;
    }

    juce::Rectangle<int> CueListComponent::rectOf (const Cells& cells, model::EditCell cell) const
    {
        switch (cell)
        {
            case model::EditCell::number:   return cells.number;
            case model::EditCell::name:     return cells.name;
            case model::EditCell::preWait:  return cells.preWait;
            case model::EditCell::duration: return cells.duration;
            case model::EditCell::postWait: return cells.postWait;
            case model::EditCell::none:     break;
        }

        return {};
    }

    model::EditCell CueListComponent::cellAt (const model::Row& entry, int x, int width, int height) const
    {
        const auto cells = cellsFor (entry, width, height);

        for (const auto cell : { model::EditCell::number, model::EditCell::name, model::EditCell::preWait,
                                 model::EditCell::duration, model::EditCell::postWait })
            if (rectOf (cells, cell).getHorizontalRange().contains (x))
                return cell;

        return model::EditCell::none;
    }

    void CueListComponent::listBoxItemDoubleClicked (int row, const juce::MouseEvent& event)
    {
        /*  The list box's own count, kept for the case where nothing moved
            between the clicks; `listBoxItemClicked` counts across a relayout. */
        if (! editable || row < 0 || row >= static_cast<int> (rows.size()))
            return;

        const auto& entry = rows[static_cast<std::size_t> (row)];

        if (entry.rowKind != model::RowKind::cue || entry.derived)
            return;

        //  The first click's cell when it was this cue's, for the same reason as above.
        const auto rowWidth = event.eventComponent != nullptr ? event.eventComponent->getWidth() : list.getWidth();
        const auto aimed = lastClickId == entry.id && lastClickCell != model::EditCell::none
                             ? lastClickCell
                             : cellAt (entry, event.x, rowWidth, rowHeight());

        openCell (row, aimed);
    }

    void CueListComponent::openCell (int row, model::EditCell cell)
    {
        if (row < 0 || row >= static_cast<int> (rows.size()) || cell == model::EditCell::none)
            return;

        const auto& entry = rows[static_cast<std::size_t> (row)];

        //  Already open on this very cell: a second count of the same clicks.
        if (editing() && editRow == row && editCell == cell)
            return;

        /*  A COLUMN THAT IS NOT THIS CUE'S TO WRITE says so rather than opening
            a box that would be refused: a media cue's duration is its file's. */
        if (model::editAttributeFor (cell, entry).empty())
        {
            if (actions.say)
                actions.say (cell == model::EditCell::duration
                               ? (entry.kind == "media" ? juce::String ("an audio cue's duration is its file's")
                                                        : juce::String ("a ") + entry.kind + " has no duration to set")
                               : juce::String ("not a value this cue has"));
            return;
        }

        beginEdit (row, cell);
    }

    void CueListComponent::beginEdit (int row, model::EditCell cell)
    {
        if (editing())
            commitEdit();

        const auto& entry = rows[static_cast<std::size_t> (row)];
        const auto attribute = model::editAttributeFor (cell, entry);

        if (attribute.empty())
            return;

        editRow = row;
        editCell = cell;
        editId = entry.id;
        editAttribute = attribute;

        const auto text = cell == model::EditCell::number   ? entry.number
                        : cell == model::EditCell::name     ? entry.ownName
                        : cell == model::EditCell::preWait  ? entry.preWait
                        : cell == model::EditCell::duration ? entry.duration
                                                            : entry.postWait;

        editor.setFont (Look::font (theme, 13.0f));
        editor.setColour (juce::TextEditor::backgroundColourId, Look::colour (theme, "panel-in"));
        editor.setColour (juce::TextEditor::textColourId, Look::colour (theme, "ink"));
        editor.setColour (juce::TextEditor::outlineColourId, Look::colour (theme, "picked"));
        editor.setColour (juce::TextEditor::focusedOutlineColourId, Look::colour (theme, "picked"));
        editor.setJustification (cell == model::EditCell::name || cell == model::EditCell::number
                                   ? juce::Justification::centredLeft : juce::Justification::centredRight);
        editor.setText (juce::String (text), juce::dontSendNotification);
        editOpenedWith = editor.getText().toStdString();

        /*  AN UNNAMED CUE'S BOX STARTS EMPTY and shows, greyed, what the cue
            is called while it stays so (namespace draft §53): typing names it,
            and a box emptied again gives it back its automatic name. */
        const auto standIn = cell == model::EditCell::name && entry.ownName.empty() ? entry.name : std::string {};
        editor.setTextToShowWhenEmpty (juce::String (standIn), Look::colour (theme, "ink-dim"));

        placeEditor();
        editor.setVisible (true);
        editor.toFront (true);      // above the row components made after it
        editor.selectAll();

        if (actions.editingBegan)
            actions.editingBegan();
    }

    void CueListComponent::placeEditor()
    {
        if (! editing())
            return;

        //  Relative to the list's scrolling surface, which is where the box lives.
        const auto rowArea = list.getRowPosition (editRow, false);
        const auto cells = cellsFor (rows[static_cast<std::size_t> (editRow)], rowArea.getWidth(), rowArea.getHeight());
        editor.setBounds (rectOf (cells, editCell).translated (rowArea.getX(), rowArea.getY()).reduced (0, 1));
    }

    void CueListComponent::commitEdit()
    {
        if (! editing())
            return;

        writeEdit();

        editRow = -1;
        editCell = model::EditCell::none;
        editor.setVisible (false);

        grabKeyboardFocus();   // the arrows and Space are the shell's again
    }

    void CueListComponent::commitTyping()
    {
        if (! editing())
            return;

        writeEdit();

        //  Said once: the box's own let-go, when it comes, finds nothing left to write.
        editOpenedWith = editor.getText().toStdString();
    }

    void CueListComponent::writeEdit()
    {
        const auto& attribute = editAttribute;
        const auto text = editor.getText().toStdString();

        /*  Written only when it changed: leaving a box as it was is not a
            decision, and a `node.set` that says nothing new is a record for
            the undo stack to hold for nobody. */
        const auto& entry = rows[static_cast<std::size_t> (juce::jlimit (0, static_cast<int> (rows.size()) - 1, editRow))];
        const auto was = attribute == "number"   ? entry.number
                       : attribute == "name"     ? entry.ownName
                       : attribute == "preWait"  ? entry.preWait
                       : attribute == "duration" ? entry.duration
                       : attribute == "length"   ? entry.duration     // a timecode cue's time (§59)
                       : attribute == "at"       ? entry.duration     // a time group's member's (§60)
                                                 : entry.postWait;

        /*  A TIME TYPED AS A CLOCK (§151, BKM) - `1:23.5`, as the column shows
            it in that format - is written as its seconds, the row's number. A
            clock that is not a time is sent as typed, and refused as it was. */
        auto written = text;

        if (attribute != "number" && attribute != "name" && model::typedAsClock (text))
            if (const auto seconds = model::typedTime (text))
                written = model::writtenNumber (*seconds, "s");

        /*  NOR A BOX NOBODY TYPED IN, whatever the cue says by now (audit
            2026-12-26, B164): it put back what another hand had just changed. */
        if (text != was && text != editOpenedWith && actions.setValue)
            actions.setValue ("/godot/cue/" + editId + "/" + attribute, written);
    }

    void CueListComponent::cancelEdit()
    {
        editRow = -1;
        editCell = model::EditCell::none;
        editor.setVisible (false);
        grabKeyboardFocus();
    }

    void CueListComponent::moveEdit (int rowStep, int cellStep)
    {
        if (! editing())
            return;

        auto row = editRow;
        auto cell = editCell;

        commitEdit();

        /*  ALONG THE ROW: the next cell this cue may write, skipping one it
            may not (a memo's duration). DOWN THE LIST: the next cue row,
            skipping bands and derived lines, in the same column. */
        static constexpr model::EditCell order[] { model::EditCell::number, model::EditCell::name,
                                                   model::EditCell::preWait, model::EditCell::duration,
                                                   model::EditCell::postWait };

        if (cellStep != 0)
        {
            auto at = 0;

            for (; at < 5; ++at)
                if (order[at] == cell)
                    break;

            const auto& entry = rows[static_cast<std::size_t> (row)];

            for (at += cellStep; at >= 0 && at < 5; at += cellStep)
            {
                if (! model::editAttributeFor (order[at], entry).empty())
                {
                    beginEdit (row, order[at]);
                    return;
                }
            }

            return;
        }

        for (row += rowStep; row >= 0 && row < static_cast<int> (rows.size()); row += rowStep)
        {
            const auto& entry = rows[static_cast<std::size_t> (row)];

            if (entry.rowKind != model::RowKind::cue || entry.derived)
                continue;

            if (model::editAttributeFor (cell, entry).empty())
                continue;

            list.scrollToEnsureRowIsOnscreen (row);

            //  The pick follows the box, so the inspector is about the cue being written.
            if (actions.pick)
                actions.pick (entry.id, false, false);

            beginEdit (row, cell);
            return;
        }
    }

    bool CueListComponent::CellEditor::keyPressed (const juce::KeyPress& key)
    {
        /*  THE ARROWS MOVE BETWEEN CELLS, committing as they go (author,
            2026-09-18: "arrows allow to navigate in neighbouring fields while
            validating any edits"); Tab and shift-Tab go along the row too.

            LEFT AND RIGHT MOVE THE CARET FIRST (author, 2026-10-02: "could
            the jump only occur when the cursor reaches the start or end of
            the line?"): they leave the box only from a caret already at that
            end with nothing highlighted. The box opens with its text
            highlighted, so the first press collapses it, as anywhere else. */
        const auto caretOnly = getHighlightedRegion().isEmpty();
        const auto atStart = caretOnly && getCaretPosition() <= 0;
        const auto atEnd   = caretOnly && getCaretPosition() >= getTotalNumChars();

        if (key == juce::KeyPress (juce::KeyPress::upKey))    { owner.moveEdit (-1, 0); return true; }
        if (key == juce::KeyPress (juce::KeyPress::downKey))  { owner.moveEdit (+1, 0); return true; }
        if (key == juce::KeyPress (juce::KeyPress::leftKey)  && atStart) { owner.moveEdit (0, -1); return true; }
        if (key == juce::KeyPress (juce::KeyPress::rightKey) && atEnd)   { owner.moveEdit (0, +1); return true; }
        if (key == juce::KeyPress (juce::KeyPress::tabKey))   { owner.moveEdit (0, +1); return true; }
        if (key == juce::KeyPress (juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0))
                                                              { owner.moveEdit (0, -1); return true; }

        return juce::TextEditor::keyPressed (key);
    }

    void CueListComponent::show (const model::ShowModel& model, const std::string& standbyId,
                                 const std::vector<std::string>& chosenIds)
    {
        /*  THE STRUCTURE, at show-change rate: while the rows are the same
            objects, `updateContent` - which relays out every one of them - has
            nothing to do.

            KEYED ON THE WALK AND NOT ON THE REVISION, which is a fix rather
            than a tidy. `builtAt()` is the SHOW's revision, and a fold does not
            move it - nor should it, since collapsing a section is not a change
            to the show. So a folded section rebuilt the model and this view
            never noticed: the bands drew their twist the other way round and
            nothing else happened (author, 2026-09-18: "the containers for the
            groups, headers and footers don't collapse. They're always
            expanded").

            `rebuilds()` counts walks, so it moves for every reason the rows
            can change - an edit, a different list, a fold - and asks this view
            one question instead of three. */
        const auto listMoved = model.list() != drawnList;
        const auto structureMoved = model.rebuilds() != drawnWalk || listMoved
                                 || stepsVersion != drawnSteps;
        const auto hintWas = hintsNoStandby();

        if (structureMoved)
        {
            rows = model.rows();
            drawnWalk = model.rebuilds();
            drawnList = model.list();
            drawnSteps = stepsVersion;
            cart = model.isCart();
            parkable = std::any_of (rows.begin(), rows.end(),
                                    [] (const model::Row& row) { return ! row.parksOn().empty(); });

            /*  THE STEPS GO UNDER THE AIMED CUE'S OWN ROW - after its members
                and bands when it is a group, so they read as what happened
                after the scene fired rather than as members of it. */
            if (! steps.empty() && ! stepsUnder.empty())
            {
                auto at = rows.size();

                for (std::size_t n = 0; n < rows.size(); ++n)
                    if (rows[n].rowKind == model::RowKind::cue && rows[n].id == stepsUnder
                         && ! rows[n].derived)
                    {
                        at = n + 1;

                        while (at < rows.size() && rows[at].depth > rows[n].depth
                                 && rows[at].rowKind != model::RowKind::step)
                            ++at;

                        break;
                    }

                if (at <= rows.size())
                    rows.insert (rows.begin() + static_cast<long> (at), steps.begin(), steps.end());
            }

            list.updateContent();

            /*  AND EVERY ROW IS ASKED TO PAINT, because `updateContent` alone
                repaints only the rows whose INDEX or selection changed - and
                a move keeps both: the same number of rows, at the same
                indices, with different cues in them. The author dragged a cue
                and saw nothing until a click on another row repainted that
                one (2026-09-18: "the display only updates after clicking on
                another cue"). A whole repaint here is at show-change rate,
                which is when somebody edited; the rule against `repaint()`
                is for the tick-rate branch below. */
            list.repaint();

            /*  A BOX OPEN OVER A ROW FOLLOWS ITS CUE through a rebuild, and
                shuts if the cue is gone. */
            if (editing())
            {
                const auto at = rowIndexOf (editId);

                if (at < 0)
                    cancelEdit();
                else
                {
                    editRow = at;
                    placeEditor();
                }
            }
        }

        /*  AND THE POINTER, at tick rate: two rows change decoration and two
            rows are asked to paint. Not `repaint()`, which on a five-hundred
            row list at twenty-five passes a second is the whole budget spent
            on a triangle that moved. */
        if (standbyId != standby || structureMoved)
        {
            const auto wasAt = standbyRow;
            const auto pointerMoved = standbyId != standby;

            standby = standbyId;
            standbyRow = rowIndexOf (standbyId);

            if (! structureMoved)
            {
                if (wasAt >= 0)        list.repaintRow (wasAt);
                if (standbyRow >= 0)   list.repaintRow (standbyRow);
            }

            /*  AND IT IS BROUGHT INTO VIEW, because a pointer that has moved
                somewhere the operator cannot see is worse than no pointer: the
                list scrolls itself only when the standby moves, never while
                somebody is reading.

                A GROUP IS BROUGHT INTO VIEW WHOLE, as much of it as fits (the
                author, 2026-10-21: "if a group is selected next we only see
                the title and not the contents of it"): its title and every
                row under it, and one longer than the window from its title.

                A REBUILD ALONE BRINGS IT BACK ONLY UNDER THE LOCK (the author,
                2026-10-24: "In editing mode when a cue is modified the view
                jumps to the standby play head which leads to a lot of
                scrolling back to the place where editing"). Open for editing,
                an edit leaves the list where the hand is working; the pointer
                moving, or another list shown, still brings it into view. */
            const auto reveal = pointerMoved || listMoved || ! editable;

            if (reveal && standbyRow >= 0 && list.getHeight() > 0)
            {
                auto last = standbyRow;

                if (rows[static_cast<std::size_t> (standbyRow)].isGroup)
                    while (last + 1 < static_cast<int> (rows.size())
                             && rows[static_cast<std::size_t> (last + 1)].depth
                                  > rows[static_cast<std::size_t> (standbyRow)].depth)
                        ++last;

                revealRows (standbyRow, last);
            }
        }

        /*  AND WHICH CUE IS PICKED, which moves as often as somebody clicks and
            costs the same two rows. THE STANDBY AND THE SELECTION ARE DIFFERENT
            THINGS - where GO will act, against what the inspector is about -
            and §4.8 wants them told apart by more than a hue: one is a mark in
            the gutter and a bar down the left edge, the other is a wash across
            the row. */
        if (chosenIds != chosen)
        {
            /*  The rows that were picked and the rows that are, each asked
                to paint; a selection is a handful of rows and a shift-click
                over fifty is still fifty repaints at a hand's rate. */
            for (const auto& id : chosen)
                if (const auto at = rowIndexOf (id); at >= 0 && ! structureMoved)
                    list.repaintRow (at);

            chosen = chosenIds;

            for (const auto& id : chosen)
                if (const auto at = rowIndexOf (id); at >= 0 && ! structureMoved)
                    list.repaintRow (at);
        }

        /*  AND THE HEADING, only when its hint comes or goes (§97): once when
            the pointer is cleared and once when a cue is parked, a strip one
            heading high - not at tick rate, and never the whole list. */
        if (hintsNoStandby() != hintWas)
            repaint (0, 0, getWidth(), headingHeight());
    }

    bool CueListComponent::hintsNoStandby() const noexcept
    {
        return standby.empty() && ! cart && parkable;
    }

    int CueListComponent::getNumRows()
    {
        return static_cast<int> (rows.size());
    }

    void CueListComponent::paintListBoxItem (int row, juce::Graphics& g,
                                             int width, int height, bool)
    {
        if (row < 0 || row >= static_cast<int> (rows.size()))
            return;

        const auto& entry = rows[static_cast<std::size_t> (row)];

        if (entry.rowKind == model::RowKind::step)
        {
            paintStep (entry, g, width, height);
            return;
        }

        /*  AN EMPTY LINE AT AN END OF THE LIST (§92): nothing in it, and the
            drop's line across its middle while the hand is on it - the cue
            would go there, first or last. */
        if (entry.rowKind == model::RowKind::landing)
        {
            if (row == dropRow)
            {
                const auto tone = Look::colour (theme, dropTone.c_str());

                g.setColour (tone.withAlpha (0.12f));
                g.fillRect (0, 0, width, height);
                g.setColour (tone);
                g.fillRect (0, height / 2 - 1, width, 2);
            }

            return;
        }

        if (entry.rowKind == model::RowKind::band)
        {
            paintBand (entry, row, g, width, height);

            //  A drop INTO the section lights its band, as a drop onto a group lights the group.
            if (row == dropRow && dropWouldLink)
            {
                const auto tone = Look::colour (theme, dropTone.c_str());

                g.setColour (tone.withAlpha (0.22f));
                g.fillRect (0, 0, width, height);
                g.setColour (tone);
                g.drawRect (0, 0, width, height, 1);
            }

            /*  AND A GROUP'S FIRST PLACE UNDER IT (model::firstPlaceFor): the
                line at the members' indent, as under a cue's row. */
            else if (row == dropRow && dropWouldInsert)
            {
                const auto from = dropDepth < 0
                                    ? 0
                                    : juce::jlimit (0, width - 2,
                                                    railsOrigin() + dropDepth * juce::roundToInt (theme.type * 7.0) * 2);

                g.setColour (Look::colour (theme, dropTone.c_str()));
                g.fillRect (from, height - 2, width - from, 2);
            }

            return;
        }

        const auto isStandby = row == standbyRow;
        const auto isPicked = isChosen (rows[static_cast<std::size_t> (row)].id);

        const auto ink = Look::colour (theme, entry.runsNow() ? "ink" : "ink-off");
        const auto faint = Look::colour (theme, "ink-faint");
        const auto standbyColour = Look::colour (theme, "standby");

        /*  A SECTION READS AS A BAND AND ANYTHING INSIDE SOMETHING READS AS
            RECESSED - the page's `.row[data-in]` ground, which is the other
            half of what makes a container legible there. Two different
            questions drawn two different ways: a header is not a member, and
            drawing them alike is what made the page's own header lines
            ambiguous until they got a frame. */
        /*  THREE GROUNDS AND NOT A STRIPE. A header, a footer or a
            persistent cue is a different KIND of row and says so in its own
            tone; anything inside a container is recessed; everything else is
            the panel.

            NOTHING ALTERNATES (author, 2026-09-18: "the lines for each group
            can stay the same colour and not alternating"). A zebra is a way of
            following a row across a wide table, and it was fighting the two
            distinctions above - which carry meaning, where the stripe carried
            only parity. */
        g.fillAll (Look::colour (theme, entry.section != model::Section::member
                                          ? "panel-section-cue" : "panel-cue"));
        paintGutterGround (g, height);

        if (isPicked)
        {
            g.setColour (Look::colour (theme, "picked").withAlpha (0.16f));
            g.fillRect (0, 0, width, height);
        }

        /*  THE DIFF, while the undo panel is up: a cue that reads differently
            from when it opened is washed and marked with a delta, one that
            was not there with a plus - a shape beside the colour (§4.8), in
            the gutter where nothing else is drawn but the park. */
        const auto changed = std::find (changedIds.begin(), changedIds.end(), entry.id) != changedIds.end();
        const auto added = ! changed && std::find (addedIds.begin(), addedIds.end(), entry.id) != addedIds.end();

        if (changed || added)
        {
            const auto mark = Look::colour (theme, added ? "live" : "waiting");
            g.setColour (mark.withAlpha (0.14f));
            g.fillRect (0, 0, width, height);
            g.setColour (mark);
            g.setFont (Look::font (theme, 13.0f));
            g.drawText (juce::String (juce::CharPointer_UTF8 (added ? "+" : "\xce\x94")),
                        juce::Rectangle<int> (juce::roundToInt (theme.type * 7.0) / 2, 0,
                                              juce::roundToInt (theme.type * 7.0) * 2, height),
                        juce::Justification::centred, false);
        }

        /*  WHERE A FILE WOULD LAND, SAID WHILE THE HAND IS STILL IN THE AIR.
            Two answers and two shapes: letting go ON a media cue names that
            cue's file, so the whole row lights; letting go on a member makes
            new cues after it, so a line is drawn under it. Guessing afterwards
            which of the two happened is the thing this is here to prevent.

            AND A THIRD CASE DRAWN AS NEITHER. A header, a footer, a persistent
            cue and a band take the files to the end of their container's
            members, because that is the only place a create can put them, so
            no line is drawn under a row the cue will not appear under. */
        if (row == dropRow)
        {
            /*  AND THE TONE SAYS WHICH OF THE FOUR (author, 2026-09-21): into a
                group, aimed at a fade, prepared by a group's header, or into a
                footer. The sentence under the list says the same thing in
                words, so the colour is the fast half of a pair and not the
                only carrier (§4.8). */
            const auto tone = Look::colour (theme, dropTone.c_str());

            g.setColour (tone);

            /*  TWO CLIPS MADE ONE POOL (namespace draft §168): a frame within a
                frame round the row - two held as one - so the shape alone tells
                it from "into a group", which is one frame, and from "after",
                which is a line under the row (§4.8, law 8: never the tone
                alone). The sentence under the list says it in words too. */
            if (dropWouldPool)
            {
                g.setColour (tone.withAlpha (0.16f));
                g.fillRect (0, 0, width, height);
                g.setColour (tone);
                g.drawRect (0, 0, width, height, 2);
                g.drawRect (juce::Rectangle<int> (0, 0, width, height).reduced (4), 1);
            }
            else if (dropWouldLink)
            {
                g.setColour (tone.withAlpha (0.22f));
                g.fillRect (0, 0, width, height);
                g.setColour (tone);
                g.drawRect (0, 0, width, height, 1);
            }
            else if (dropWouldInsert)
            {
                /*  STARTING WHERE THE CUE WOULD LAND: at the indent of its
                    depth, so a line reaching further left than the row is a
                    cue leaving the groups that row ends (2026-09-25). */
                const auto from = dropDepth < 0
                                    ? 0
                                    : juce::jlimit (0, width - 2,
                                                    railsOrigin() + dropDepth * juce::roundToInt (theme.type * 7.0) * 2);

                g.fillRect (from, height - 2, width - from, 2);
            }
        }

        if (isStandby)
        {
            g.setColour (standbyColour.withAlpha (0.16f));
            g.fillRect (0, 0, width, height);
            g.setColour (standbyColour);
            g.fillRect (0, 0, 3, height);
        }

        const auto unit = juce::roundToInt (theme.type * 7.0);
        const auto pad = unit / 2;

        auto area = juce::Rectangle<int> (0, 0, width, height).reduced (pad, 0);

        /*  THE GUTTER, WHICH IS THE ONLY PLACE A CLICK PARKS (author,
            2026-09-18: "so far selection on the full line sets the stand-by and
            not the far left of each row"). The page has had it this way since
            Didi was drawn - `commands.json` says park is "a row's left edge" -
            because the rest of the row is going to mean SELECT the moment the
            inspector exists, and a gesture that has to be taken back from the
            whole row later is one people will have learned by then.

            The pointer's own mark lives here too, at the far left where the
            eye runs down looking for it, rather than beside the name where it
            moved with the indent. */
        const auto gutter = area.removeFromLeft (gutterChars * unit);
        area.removeFromLeft (gutterGapChars * unit);    // the air before the number (§97)

        if (isStandby)
        {
            g.setColour (standbyColour);
            g.setFont (Look::font (theme, 13.0f));
            g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6")),
                        gutter, juce::Justification::centred, false);
        }

        //  The times, on the right, in the order somebody works in.
        g.setFont (Look::font (theme, 12.0f));

        for (const auto* when : { &entry.postWait, &entry.duration, &entry.preWait })
        {
            auto cell = area.removeFromRight (timeChars * unit);
            g.setColour (faint);

            /*  A TIME GROUP'S MEMBER'S TIME IS A LABEL (namespace draft §60),
                eleven characters where a number is five: squeezed to fit the
                cell rather than cut, since the frames at its end are the part
                that tells two members apart. */
            if (when == &entry.duration && entry.memberOfTimeGroup)
                g.drawFittedText (*when, cell.reduced (pad / 2, 0), juce::Justification::centredRight, 1, 0.5f);
            else
                g.drawText (*when, cell.reduced (pad / 2, 0), juce::Justification::centredRight, false);
        }

        /*  WHAT THE ROW IS, IN A WORD: a group's mode - "time" for a time
            group (namespace draft §60), model/Timecode.h's word - a transport
            cue's verb (2026-09-27: "stop", "round", "rec" - the list that made
            it told them apart, so the row does too), a timecode cue's code -
            MTC or LTC (namespace draft §59, AHD) - else the kind. */
        auto kindCell = area.removeFromRight (kindChars * unit);
        g.setColour (faint);
        g.drawText (entry.isGroup && ! entry.mode.empty() ? juce::String (model::groupModeWord (entry.mode))
                      : ! entry.verb.empty()               ? juce::String (model::verbWord (entry.verb, entry.andGo))
                      : entry.followsMovie                 ? juce::String ("sound")
                      : ! entry.multichannel.empty()       ? juce::String ("multi")
                      : entry.kind == "timecode"           ? juce::String (model::formatWord (entry.format))
                                                           : juce::String (model::kindWord (entry.kind)),
                    kindCell, juce::Justification::centredRight, true);

        /*  HOW READY IT IS FOR GO (namespace draft §48, AAS): the mark's shape
            in its cell - getting ready, ready, partly, missing - in the faint
            ink, and what is wrong in the colours that mean trouble; the word
            itself after the name below, and the whole sentence on hover. */
        /*  FLAGGED (namespace draft §63, ALQ): the flag in its own cell just
            left of the kind, in its own colour, at full strength even on a
            disabled row, since it is about the work and not the playing; its
            shape and the row's tooltip say it in words too (§4.8). */
        const auto flagCell = area.removeFromRight (flagChars * unit);

        if (entry.rowKind == model::RowKind::cue && ! entry.derived && flagged.count (entry.id) > 0)
        {
            const auto side = juce::jmin (static_cast<float> (unit) * 1.9f, 12.0f * static_cast<float> (theme.type));
            icons::draw (g, model::Icon::flag, flagCell.toFloat().withSizeKeepingCentre (side, side),
                         Look::colour (theme, "flag"));
        }

        const auto readyCell = area.removeFromRight (readyChars * unit);
        const auto* ready = [this, &entry]() -> const model::Mark*
        {
            const auto found = readiness.find (entry.id);
            return found != readiness.end() && entry.rowKind == model::RowKind::cue ? &found->second : nullptr;
        }();

        if (ready != nullptr)
        {
            const auto side = juce::jmin (static_cast<float> (unit) * 1.9f, 12.0f * static_cast<float> (theme.type));
            /*  MISSING AND WHAT IS MISSING (namespace draft §64) in the failure
                colour, each its own shape - a ring struck through, a triangle -
                and its word after the name. */
            /*  AND A WATCHED RADIO MIC BY HOW IT IS (namespace draft §161, BOY):
                green, orange, red - each beside a shape and a word of its own. */
            using Tone = model::Mark::Tone;
            const auto tone = ready->tone == Tone::ok     ? Look::colour (theme, "live")
                            : ready->tone == Tone::low    ? Look::colour (theme, "stopping")
                            : ready->tone == Tone::failed ? Look::colour (theme, "failed")
                            : ready->icon == model::Icon::missing || ready->icon == model::Icon::warning
                                ? Look::colour (theme, "failed")
                            : ready->icon == model::Icon::partly ? Look::colour (theme, "waiting")
                                                                 : faint;

            icons::draw (g, ready->icon, readyCell.toFloat().withSizeKeepingCentre (side, side), tone);
        }

        //  The number, then the name, indented by how deep the cue sits.
        auto numberCell = area.removeFromLeft (numberChars * unit);
        g.setColour (isStandby ? standbyColour : faint);
        g.setFont (Look::font (theme, 12.0f));

        /*  A DUAL CUE'S SECOND LINE (namespace draft 37.5, WM): the sound of
            the movie above, joined to it by a rule from the movie's number -
            a shape as well as the word in the kind column (§4.8) - and no
            number of its own, since the pair is one cue to GO. */
        if (entry.soundOfAbove || entry.soundBelow)
        {
            const auto x = numberCell.getX() + unit / 2;
            g.setColour (Look::colour (theme, "rule"));

            if (entry.soundBelow)
                g.fillRect (x, (height / 2) + unit / 2, 1, height - (height / 2) - unit / 2);

            if (entry.soundOfAbove)
            {
                g.fillRect (x, 0, 1, (height / 2));
                g.fillRect (x, (height / 2), unit, 1);
            }
        }

        if (! entry.soundOfAbove)
            g.drawText (entry.number, numberCell, juce::Justification::centredLeft, false);

        /*  WHAT HOLDS WHAT, DRAWN AS THE PAGE DRAWS IT (author, 2026-09-18:
            "containers are not as clear as on the webview"). Indentation alone
            says a row is further right; it does not say what it is inside.

            THE FRAME IS A RAIL AND TWO CORNERS AND NEVER A BOX - styles.css's
            own words, and for the same reason here as there: this is one flat
            list of rows and there is nothing around a group to put a border
            on. So each contained row draws the same one-pixel rule down its
            left; the container's own row starts that rule under itself; and
            the last row inside turns it right and stops it. Rows of four kinds
            drawing one shape, which holds together only because all of them
            measure the rail from `railsOrigin()` rather than each from its own
            arithmetic. */
        const auto indent = unit * 2;
        const auto middle = height / 2;

        paintRails (entry, row, g, height);

        /*  And a container opens its children's rail under itself, so the eye
            can follow one line from the group to the last thing inside it. */
        if (entry.isGroup)
        {
            g.setColour (Look::colour (theme, "rule"));
            g.fillRect (railAt (entry.depth + 1), middle, 1, height - middle);
        }

        area.removeFromLeft (entry.depth * indent);

        /*  A GROUP SAYS SO WITH A SHAPE as well as with its mode in words and
            its rail (§4.8): three tellings, not one, and none of them colour. */
        auto markCell = area.removeFromLeft (indent);
        g.setColour (faint);
        g.setFont (Look::font (theme, twistHeight));
        /*  A GROUP'S TWIST POINTS DOWN WHEN IT IS OPEN AND RIGHT WHEN IT IS
            SHUT, which is the one convention a file tree has taught everybody
            already - and the same shape a section's band uses, so the two kinds
            of container fold the same way. */
        /*  CENTRED, so the tip of the triangle stands on the rail its
            children come down (author, 2026-09-18: "the expanded bracket could
            have the vertical line aligned with the tip of the triangle when
            it's pointing down"). The cell is exactly one indent wide and its
            centre IS `railAt (depth + 1)`, so centring the glyph is the whole
            of the alignment - no second arithmetic to keep in step. */
        if (entry.isGroup)
            g.drawText (juce::String (juce::CharPointer_UTF8 (entry.shut ? "\xe2\x96\xb8" : "\xe2\x96\xbe")),
                        markCell, juce::Justification::centred, false);

        /*  WHAT THE ROW IS, AS A PICTURE BEFORE ITS NAME (author, 2026-09-30:
            icons for the "type of cue or group ... to make things more
            recognisable at a glance"). A cue's stands where a group's twist
            does - the one cell a cue left empty - and a group's mode stands
            in the cell after its twist, which is where its members' own
            pictures stand one level in: down any container the pictures form
            one column and the names another.

            IN ITS KIND'S ACCENT, which is only ever this small: the washes and
            bars are the state's. A disabled cue's and a preset line's are
            dimmed with the rest of the row. The kind column still says the
            same thing in a word (§4.8). */
        {
            const auto iconCell = entry.isGroup ? area.removeFromLeft (indent) : markCell;
            const auto side = juce::jmin (static_cast<float> (indent) * 0.82f, 13.0f * static_cast<float> (theme.type));
            auto tint = Look::colour (theme, model::accentFor (entry.kind, entry.mode).c_str());

            if (! entry.runsNow() || entry.derived)
                tint = tint.withMultipliedAlpha (0.45f);

            icons::draw (g, entry.multichannel.empty() ? model::iconFor (entry.kind, entry.mode, entry.verb)
                                                        : model::Icon::multichannel,
                         iconCell.toFloat().withSizeKeepingCentre (side, side), tint);

            //  And a little air between the picture and the name.
            area.removeFromLeft (pad);
        }

        /*  THE CUE'S OWN COLOUR, somebody's decision (`colour`, "a #RRGGBB
            decoration"), as a tab at the left of the gutter - clear of the
            standby's bar at the very edge and of its pointer in the middle.
            A decoration and never a carrier: nothing is only said by it. */
        if (const auto own = model::colourFromHex (entry.colour); own.has_value())
        {
            const auto tabHeight = juce::roundToInt (static_cast<float> (height) * 0.56f);

            g.setColour (juce::Colour (static_cast<juce::uint32> (*own)));
            g.fillRoundedRectangle (juce::Rectangle<int> (gutter.getX() + 1, (height - tabHeight) / 2, 4, tabHeight)
                                        .toFloat(), 2.0f);
        }

        /*  A GROUP'S NAME IS THE ONE AN EYE RUNS DOWN LOOKING FOR, so it is
            larger and brighter than its members' and carries its behaviour
            beside it as SHAPES (author, 2026-09-18: "we could have a style for
            group label so they are easy to read and they can have icons
            showing their behaviour, loop, sequential/random").

            THE MARKS ARE NOT THE ONLY TELLING (§4.8): the mode is already a
            word in the kind column, and every one of these is in the inspector
            in full. What they buy is a group whose behaviour can be read
            without picking it. */
        /*  A DERIVED HEADER LINE READS AS A READING: dimmed, italic, and the
            word "preset" after it rather than "header", because the cue is
            not in the header - the header will prepare it, which is what the
            page's italics say too. */
        g.setColour (entry.derived ? Look::colour (theme, "ink-dim") : ink);
        g.setFont (entry.derived ? Look::font (theme, 13.0f).italicised()
                                 : Look::font (theme, entry.isGroup ? 14.0f : 13.0f));

        const auto word = entry.derived ? juce::String ("preset") : sectionWord (entry.section);
        const auto name = entry.name.empty() ? juce::String ("(unnamed)") : juce::String (entry.name);

        const auto said = word.isEmpty() ? name : name + "   " + word;

        g.drawText (said, area, juce::Justification::centredLeft, true);

        /*  AND WHAT IS SET ON IT, as marks after whatever the row said -
            its name and its section's word both, so a group in a header does
            not draw its loop over "header". Every cue now, not only groups
            (author, 2026-09-30: "and their important settings"): a speed, a
            level lane, a DCA, a fade that stops what it faded. Drawn in the
            faint ink, one after another, and cut at the kind column rather
            than written over it. */
        auto marks = model::marksFor (entry);

        //  First, what keeps it from being ready, in a word (§48, AAS): "missing".
        if (ready != nullptr && ! ready->text.empty())
            marks.insert (marks.begin(), model::Mark { model::Icon::none, ready->text, ready->meaning });

        if (! marks.empty())
        {
            auto room = area.withTrimmedLeft (juce::jmin (area.getWidth(),
                                                          juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(),
                                                                                                      said) + unit));
            const auto markHeight = juce::roundToInt (12.0f * static_cast<float> (theme.type));
            const auto markFont = Look::font (theme, 11.5f);

            room = room.withSizeKeepingCentre (room.getWidth(), juce::jmin (room.getHeight(), markHeight));

            for (const auto& mark : marks)
            {
                if (room.getWidth() < markHeight)
                    break;

                const auto used = icons::drawMark (g, mark, room, faint, markFont);
                room.removeFromLeft (juce::jmin (room.getWidth(), used + pad + pad / 2));
            }
        }

        //  A rule under every row, as the page draws one.
        g.setColour (Look::colour (theme, "rule").withAlpha (0.5f));
        g.fillRect (0, height - 1, width, 1);
    }

    void CueListComponent::paintBand (const model::Row& entry, int row, juce::Graphics& g,
                                      int width, int height)
    {
        /*  A SECTION'S HEAD: the word, how many lines it holds, and a twist -
            three tellings, and not one of them a colour (§4.8). The page's
            band, in a list box rather than a stylesheet.

            THE FRAME IS ITS TOP EDGE, and the rule runs from the rail of
            whatever holds the section so that the two meet rather than nearly
            meet. A SECTION ADDS NO INDENT: its rows carry its own depth, not
            one more, because a footer is not further inside its group than the
            group's members are - so the band draws exactly the rails one of
            those rows draws, through itself, and has no line of its own.

            IT USED TO HAVE ONE, at its own depth times the indent, which is
            one half-indent right of where those rows put theirs: the bracket
            around a footer stood a few pixels off the rail it was supposed to
            continue, and did so at every depth but the outermost - where there
            is no rail to disagree with (author, 2026-09-18: "the expanded
            bracket is not always well aligned"). */
        const auto unit = juce::roundToInt (theme.type * 7.0);
        const auto pad = unit / 2;
        const auto indent = unit * 2;

        /*  AN EMPTY PERSISTENT BAND IS DRAWN LIGHT (namespace draft §30, S5).
            It heads every list now, with nothing under it in most shows, and a
            full band there would be the heaviest thing on an empty list. The
            list box gives every row one height, so "thin" is drawn rather than
            measured: the plain ground of a cue row, the top rule and no rail
            dropping into rows that are not there, the word in the dimmer ink,
            and in place of a count of nothing, what the band is for. */
        const auto hint = model::emptyBandWords (entry);
        const auto light = ! hint.empty();

        g.fillAll (Look::colour (theme, light ? "panel-cue" : "panel-section"));
        paintGutterGround (g, height);

        auto area = juce::Rectangle<int> (0, 0, width, height).reduced (pad, 0);
        area.removeFromLeft (gutterSpanChars * unit + numberChars * unit);

        paintRails (entry, row, g, height);

        /*  A RAIL AND A CORNER, which is the shape every container in this
            list is drawn with. The corner is where the section's own rail
            stands - the one its rows come down, since they sit one level in -
            so the top edge starts exactly there and the rail drops from it.

            FULL HEIGHT AND NOT FROM THE MIDDLE, which is what a group's row
            does: a group's members begin BELOW it, so its rail starts halfway
            down, but a band IS the top of its section and the frame has to
            read as starting at its own top edge. Half a rail and a nearly
            invisible fill is what made these disappear. */
        const auto corner = railAt (entry.depth + 1);

        g.setColour (Look::colour (theme, "rule"));
        g.fillRect (corner, 0, width - corner - pad, 1);

        if (! entry.shut && ! light)
            g.fillRect (corner, 0, 1, height);

        auto text = area.withTrimmedLeft (entry.depth * indent);

        /*  THE TWIST IS A SHAPE: pointing down when the section is open and
            right when it is shut, which is the one convention every file tree
            has taught everybody already. */
        /*  Centred on the rail, for the reason a cue row's twist is - and on
            its own patch of ground, so the rail it stands on runs behind it
            rather than through the glyph. */
        auto twist = text.removeFromLeft (indent);

        g.setColour (Look::colour (theme, light ? "panel-cue" : "panel-section"));
        g.fillRect (twist.reduced (0, 1));

        g.setColour (Look::colour (theme, "ink-dim"));
        g.setFont (Look::font (theme, twistHeight));
        g.drawText (juce::String (juce::CharPointer_UTF8 (entry.shut ? "\xe2\x96\xb8" : "\xe2\x96\xbe")),
                    twist, juce::Justification::centred, false);

        text.removeFromLeft (pad);

        //  The word reads at a glance or the band is a stripe nobody can name.
        auto word = juce::String (entry.name).toUpperCase();
        g.setColour (Look::colour (theme, light ? "ink-dim" : "ink"));
        g.setFont (Look::font (theme, 11.0f));
        const auto wordWidth = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), word) + pad;
        g.drawText (word, text.removeFromLeft (wordWidth), juce::Justification::centredLeft, false);

        //  An empty persistent band says what it is for, where a count of nothing would be.
        if (light)
        {
            g.setColour (Look::colour (theme, "ink-faint"));
            g.drawText (juce::String (hint), text, juce::Justification::centredLeft, true);

            juce::ignoreUnused (row);
            return;
        }

        /*  AND THE COUNT SAYS HOW MUCH: how many lines the section holds, or
            how many are hidden while it is shut. The dimmer grey, which is the
            only thing in a head that ranks the two. */
        g.setColour (Look::colour (theme, "ink-faint"));
        g.drawText (juce::String (static_cast<int> (entry.count))
                      + (entry.shut ? " hidden" : ""),
                    text, juce::Justification::centredLeft, false);

        juce::ignoreUnused (row);
    }

    void CueListComponent::listBoxItemClicked (int row, const juce::MouseEvent& event)
    {
        /*  A CLICK IN THE GUTTER PARKS THE POINTER, and only there. At M3 this
            is the only way into a list whose standby is clear - `standby.next`
            stays put from nowhere, which is the engine's decision and a
            reasonable one, since an arrow should not invent a starting point.

            THE REST OF THE ROW IS LEFT ALONE ON PURPOSE. It will mean SELECT
            when the inspector arrives, and a gesture taken back from the whole
            row later is one somebody will have learned by then; the page has
            parked from the left edge since Didi was drawn, and
            `commands.json` says so in as many words. */
        if (row < 0 || row >= static_cast<int> (rows.size()))
            return;

        const auto& entry = rows[static_cast<std::size_t> (row)];

        /*  A RIGHT-CLICK: cut, copy and paste, and on a cue the Copy for a
            patch of namespace draft §65 (AMJ). A cue clicked that was not
            picked is picked first (2026-10-17), as every list does, so the
            three act on the row under the hand; one already picked keeps the
            rest picked with it. Nothing is parked by it. */
        if (event.mods.isPopupMenu())
        {
            const auto cueId = entry.rowKind == model::RowKind::cue ? entry.id : std::string {};

            if (! cueId.empty() && std::find (chosen.begin(), chosen.end(), cueId) == chosen.end() && actions.pick)
            {
                actions.pick (cueId, false, false);
                arrowsPick = true;
            }

            popUpMenu (cueId, ! cueId.empty() || ! chosen.empty());
            return;
        }

        /*  A BAND IS ALL TARGET. The head is small and the twist smaller, and
            a word missed by a pixel should still open the section - which is
            the page's own reasoning about its `[data-fold]` head. */
        if (entry.rowKind == model::RowKind::band)
        {
            /*  BUT THE POINTER COLUMN OF THE PERSISTENT BAND STARTS ITS SECTION
                AGAIN (namespace draft §143, the author, 2026-11-23: "clicking
                the stand-by pointer of the persistent section could start it"),
                as it does on any of its cues below. */
            const auto pointerColumn = juce::roundToInt (theme.type * 7.0) * gutterChars
                                         + juce::roundToInt (theme.type * 7.0) / 2;

            if (entry.section == model::Section::persistent && event.x <= pointerColumn
                  && entry.count > 0 && actions.assertPersistent)
            {
                actions.assertPersistent();
                return;
            }

            if (actions.fold)
                actions.fold (entry.bandKey);

            return;
        }

        /*  A STEP ROW RE-AIMS at its moment; the pointer's own row is where
            the aim already is and takes nothing. */
        if (entry.rowKind == model::RowKind::step)
        {
            if (! entry.pointer && actions.reaim)
                actions.reaim (entry.offset);

            return;
        }

        const auto unit = juce::roundToInt (theme.type * 7.0);

        /*  A GROUP'S TWIST FOLDS IT, and only the twist: the rest of the row
            picks like any other, because a group is a cue somebody can inspect
            as well as a container they can shut. */
        if (entry.isGroup)
        {
            const auto indent = unit * 2;
            const auto twistFrom = unit / 2 + gutterSpanChars * unit + numberChars * unit + entry.depth * indent;

            if (event.x >= twistFrom && event.x < twistFrom + indent)
            {
                if (actions.fold)
                    actions.fold (entry.bandKey);

                return;
            }
        }

        /*  THE GUTTER PARKS AND THE ROW PICKS, which is the two meanings a
            click has to carry and the reason the whole row could not be one of
            them. The page splits them the same way, and it is why the row body
            was left inert until there was an inspector for it to speak to. */
        if (event.x > gutterChars * unit + unit / 2)
        {
            /*  WITH WHAT THE HAND HELD: shift extends from the anchor, ctrl/⌘
                toggles, and the selection model reads them (model/Selection.h).
                `isCommandDown` is ctrl here and ⌘ on the Mac, which is the
                key each platform's lists use. */
            /*  THE DOUBLE-CLICK IS COUNTED HERE, NOT BY THE ROW: the first click
                on an unpicked cue opens the inspector, which narrows the list
                and relays its rows out between the two clicks, so the second
                lands on a fresh row component and the list box's own count
                starts again (author, 2026-09-18: "difficult to edit other
                cues in the cue list than the first one" - the first was
                already picked, and nothing moved). Two plain clicks on the
                same cell inside the system's double-click time open it. */
            /*  AND THE CELL IS THE FIRST CLICK'S. The inspector opening on that
                click narrows the list, and the columns - carved from the right
                - shift under a pointer that has not moved; the second click
                then reads as another column, or none. What the hand aimed at
                is what it aimed at first. */
            /*  The row component's own width, not the list's: the list is a
                scrollbar wider, and the cells are carved from the right. */
            const auto rowWidth = event.eventComponent != nullptr ? event.eventComponent->getWidth() : list.getWidth();
            const auto now = juce::Time::getMillisecondCounter();
            const auto cell = cellAt (entry, event.x, rowWidth, rowHeight());
            const auto plain = ! event.mods.isShiftDown() && ! event.mods.isCommandDown();
            const auto second = plain && lastClickId == entry.id
                             && now - lastClickAt <= static_cast<juce::uint32> (juce::MouseEvent::getDoubleClickTimeout());
            const auto aimed = second ? lastClickCell : cell;

            lastClickId = entry.id;
            lastClickCell = aimed;
            lastClickAt = now;

            if (second && editable && ! entry.derived && aimed != model::EditCell::none)
            {
                lastClickAt = 0;    // a third click is a first again
                openCell (row, aimed);
                return;
            }

            /*  AN OSC CUE DOUBLE-CLICKED AWAY FROM THE CELLS THAT OPEN FOR TYPING
                shows its messages as a grid, in a window of their own (the
                author, 2026-10-17; namespace draft §80) - under the lock too,
                where the grid is read only. */
            if (second && aimed == model::EditCell::none && entry.kind == "osc" && actions.showGrid)
            {
                lastClickAt = 0;
                actions.showGrid (entry.id);
                return;
            }

            if (actions.pick)
                actions.pick (entry.id, event.mods.isShiftDown(), event.mods.isCommandDown());

            arrowsPick = true;
            return;
        }

        /*  AND A ROW THAT CANNOT TAKE THE POINTER SAYS SO rather than being
            sent and refused - or, since 2026-09-26, sends its GROUP. The first
            thing the author did with the cue list was click a footer's row and
            a persistent one and get `error: 5411 26 window not-a-stop
            standby.set` where an answer should have been; this client answered
            with a sentence for all three sections. Now a header's or a footer's
            line parks on the group it runs with, which is what the author asked
            for ("move the pointer to the group instead of showing an error"),
            and only a persistent bed - which has no group - is still told.

            A CLIENT THAT KNOWS THE RULE ASKS IT FIRST. `Row::parksOn` is that
            rule, in the model where a test can reach it. */
        const auto target = entry.parksOn();

        if (target.empty())
        {
            /*  A PERSISTENT CUE'S POINTER COLUMN STARTS ITS SECTION AGAIN
                (namespace draft §143): the pointer still cannot stand there - a
                persistent cue runs from the moment the show starts - and the
                click is the operator asking the section to be as it declares,
                a bed they killed or a reverb gone, without moving standby. */
            if (entry.section == model::Section::persistent)
            {
                if (actions.assertPersistent)
                    actions.assertPersistent();
                else if (actions.say)
                    actions.say (juce::String (entry.name.empty() ? entry.id : entry.name)
                                   + " runs from the moment the show starts, so the pointer cannot"
                                     " stand there");
            }

            return;
        }

        arrowsPick = false;

        if (actions.park)
            actions.park (target);
    }

    //==========================================================================
    /*  MEDIA ARRIVING FROM OUTSIDE THE WINDOW, which is decision Y and the one
        thing the page cannot be given later: a browser is handed a dropped
        file's NAME and BYTES and never its path, so it can only offer to copy
        one in, while this is handed the path and can do either.

        TWO GESTURES, TOLD APART BY WHAT IS UNDER THE POINTER. On a media cue,
        letting go NAMES that cue's file - which is what somebody means when
        they drag a replacement onto a cue that already has one. Anywhere else,
        it MAKES cues, one per file, where `model::fileDropAt` says: into a
        group, first in an open one, or after a row. The difference is drawn
        while the drag is in the air rather than explained afterwards. */
    int CueListComponent::rowUnder (int y) const
    {
        const auto inList = y - list.getY() + list.getViewport()->getViewPositionY();
        const auto at = inList / juce::jmax (1, rowHeight());

        return at >= 0 && at < static_cast<int> (rows.size()) ? at : -1;
    }

    int CueListComponent::rowIndexOf (const std::string& id) const
    {
        if (id.empty())
            return -1;

        for (std::size_t n = 0; n < rows.size(); ++n)
            if (rows[n].rowKind == model::RowKind::cue && rows[n].id == id && ! rows[n].derived)
                return static_cast<int> (n);

        return -1;
    }

    void CueListComponent::refreshRowIndices()
    {
        const auto was = standbyRow;
        standbyRow = rowIndexOf (standby);

        if (standbyRow != was)
        {
            if (was >= 0 && was < static_cast<int> (rows.size()))
                list.repaintRow (was);

            if (standbyRow >= 0)
                list.repaintRow (standbyRow);
        }

        if (editing())
        {
            if (const auto at = rowIndexOf (editId); at < 0)
                cancelEdit();
            else if (at != editRow)
            {
                editRow = at;
                placeEditor();
            }
        }
    }

    double CueListComponent::fractionDown (int y) const
    {
        const auto inList = y - list.getY() + list.getViewport()->getViewPositionY();
        const auto height = juce::jmax (1, rowHeight());

        return static_cast<double> (((inList % height) + height) % height) / static_cast<double> (height);
    }

    bool CueListComponent::isInterestedInFileDrag (const juce::StringArray& files)
    {
        /*  ASKED OF THE SAME FORMAT READERS THE ENGINE USES, so the window
            cannot come to accept a file the show would then fail on: both
            sides are `registerBasicFormats`, and a format added to one is
            added to the other. */
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        /*  AND WHAT ONLY FFMPEG READS (namespace draft 156, MC.6): a Dolby
            Digital Plus or TrueHD stream, brought in as a WAV by it. */
        for (const auto& path : files)
            if (formats.findFormatForFileExtension (juce::File (path).getFileExtension()) != nullptr
                  || model::isVisualFile (path.toStdString())
                  || wfg::audio::isFfmpegSound (path.toStdString()))
                return true;

        return false;
    }

    void CueListComponent::fileDragEnter (const juce::StringArray& files, int x, int y)
    {
        fileDragMove (files, x, y);
    }

    void CueListComponent::fileDragMove (const juce::StringArray& files, int x, int y)
    {
        const auto was = dropRow;
        const auto wasLink = dropWouldLink;
        const auto wasInsert = dropWouldInsert;
        const auto wasDepth = dropDepth;

        dropRow = rowUnder (y);
        dropWouldLink = false;
        dropWouldInsert = false;
        dropWouldPool = false;
        dropDepth = -1;
        dropTone = "drop-into";

        std::string words;

        if (dropRow >= 0)
        {
            const auto& entry = rows[static_cast<std::size_t> (dropRow)];

            if (namesItsFile (files, entry))
            {
                dropWouldLink = true;
                words = "becomes the file of " + (entry.name.empty() ? entry.id : entry.name);
            }
            else
            {
                /*  Drawn as it will land: the row lit for into a group, a line
                    from the depth the cues land at, and nothing where the
                    line would promise a place a create cannot reach. */
                const auto drop = model::fileDropAt (rows, static_cast<std::size_t> (dropRow),
                                                     fractionDown (y), depthUnder (x));
                dropWouldLink = drop.lit;
                dropWouldInsert = ! drop.lit && drop.depth >= 0;
                dropDepth = drop.depth;
                words = drop.words;
            }
        }

        if (dropRow != was || dropWouldLink != wasLink || dropWouldInsert != wasInsert || dropDepth != wasDepth)
        {
            if (was >= 0)      list.repaintRow (was);
            if (dropRow >= 0)  list.repaintRow (dropRow);

            if (actions.say && ! words.empty())
                actions.say (juce::String (words));
        }
    }

    void CueListComponent::fileDragExit (const juce::StringArray&)
    {
        const auto was = dropRow;

        dropRow = -1;
        dropWouldLink = false;
        dropWouldInsert = false;
        dropWouldPool = false;
        dropDepth = -1;
        dropTone = "drop-into";

        if (was >= 0)
            list.repaintRow (was);
    }

    void CueListComponent::filesDropped (const juce::StringArray& files, int x, int y)
    {
        const auto at = rowUnder (y);

        dropRow = -1;
        dropWouldLink = false;
        dropWouldInsert = false;
        dropWouldPool = false;
        dropDepth = -1;
        dropTone = "drop-into";
        repaint();

        if (files.isEmpty())
            return;

        if (at >= 0)
        {
            const auto& entry = rows[static_cast<std::size_t> (at)];

            if (namesItsFile (files, entry))
            {
                if (actions.linkMedia)
                    actions.linkMedia (entry.id, files[0]);

                return;
            }

            /*  WHERE THE DRAWING SAID (model::fileDropAt): into a group, first
                in an open one, after a row - by MEMBER position, the only one
                a create speaks in. A row with no container to name falls to
                the end of the list, as a drop on nothing does. */
            const auto drop = model::fileDropAt (rows, static_cast<std::size_t> (at),
                                                 fractionDown (y), depthUnder (x));

            if (actions.importMedia)
                actions.importMedia (drop.parent.empty() ? drawnList : drop.parent, drop.index, files);

            return;
        }

        /*  AND NOTHING UNDER THE POINTER MEANS THE END OF THE LIST, which is
            where a drop into empty space obviously belongs. It says -1 rather
            than a row count standing in for the end: these rows are what is
            DRAWN - bands, and the members of every open group - so their
            number is not the list's member count and would name a position
            inside it. The window holds the tree and can name the end exactly;
            this does not have to guess. */
        if (actions.importMedia)
            actions.importMedia (drawnList, -1, files);
    }

    //==========================================================================
    /*  THE ROW DRAG (model/Reorder.h). The description is the cue's identifier
        and nothing else: a drag that carried a row index would name a row
        that may have moved by the time it lands, and a drag that carried a
        name would name two cues. */
    juce::var CueListComponent::getDragSourceDescription (const juce::SparseSet<int>& rowsToDescribe)
    {
        if (rowsToDescribe.isEmpty())
            return {};

        const auto at = rowsToDescribe[0];

        if (at < 0 || at >= static_cast<int> (rows.size()))
            return {};

        /*  NOTHING IS PICKED UP FROM A LOCKED SHOW (the author, 2026-12-17: "a
            locked show would still allow moving cues in the cue list"). The
            engine refused the move and the client refused it before sending,
            but only at the drop: until then the row lifted, the bands opened
            and the landing line said where it would go, which reads as a move
            being made. Every place a row can be let go - this list, a patch,
            a script - is an edit, so under the lock there is nothing to carry. */
        if (! editable)
            return {};

        const auto& entry = rows[static_cast<std::size_t> (at)];

        //  Only a cue can be picked up. A band is a heading, not a thing.
        if (entry.rowKind != model::RowKind::cue || entry.id.empty())
            return {};

        /*  A DERIVED HEADER LINE IS THE MARK, NOT THE CUE: dragging it moves
            or clears the preset (model/Reorder.h), so it says so. */
        if (entry.derived)
            return juce::var (juce::String (presetLinePrefix) + juce::String (entry.id));

        return juce::var (juce::String (entry.id));
    }

    bool CueListComponent::isPresetLine (const SourceDetails& details)
    {
        return details.description.isString()
            && details.description.toString().startsWith (presetLinePrefix);
    }

    std::string CueListComponent::draggedIdOf (const SourceDetails& details)
    {
        const auto text = details.description.toString();
        return (isPresetLine (details) ? text.fromFirstOccurrenceOf (presetLinePrefix, false, false) : text)
                 .toStdString();
    }

    const model::Row* CueListComponent::rowById (const std::string& id) const
    {
        /*  THE CUE'S OWN ROW FIRST: a derived header line carries the same id
            and is drawn before it, and a drag or a drop reasoning from the
            line's place would get the cue's container wrong. The line itself
            answers only when the cue's own row is folded away. */
        for (const auto& row : rows)
            if (row.rowKind == model::RowKind::cue && row.id == id && ! row.derived)
                return &row;

        for (const auto& row : rows)
            if (row.rowKind == model::RowKind::cue && row.id == id)
                return &row;

        return nullptr;
    }

    bool CueListComponent::isInterestedInDragSource (const SourceDetails& details)
    {
        /*  One of this list's own rows, and still one of them - and not once
            the show is locked, so a drag already in the air when the lock
            lands loses its bands and its line at the next move. */
        return editable
            && details.description.isString()
            && rowById (draggedIdOf (details)) != nullptr;
    }

    int CueListComponent::depthUnder (int x) const noexcept
    {
        const auto indent = juce::jmax (1, juce::roundToInt (theme.type * 7.0) * 2);
        const auto inRow = x - list.getX() - railsOrigin();

        return inRow < 0 ? 0 : inRow / indent;
    }

    model::Drop CueListComponent::dropAt (const SourceDetails& details, int& rowOut, int* depthOut) const
    {
        rowOut = rowUnder (details.localPosition.y);

        if (depthOut != nullptr)
            *depthOut = -1;

        /*  BELOW THE LAST ROW IS THE BOTTOM OF THE LAST ROW (2026-09-25), so a
            group at the end of the list can be left too: dropped there, the
            hand's x says how far out - into the last group, or after it at the
            end of the list. Before, nothing was under the hand and nothing
            happened. */
        auto pastTheEnd = false;

        if (rowOut < 0 && ! rows.empty())
        {
            const auto inList = details.localPosition.y - list.getY()
                                  + list.getViewport()->getViewPositionY();

            if (inList >= static_cast<int> (rows.size()) * juce::jmax (1, rowHeight()))
            {
                rowOut = static_cast<int> (rows.size()) - 1;

                //  Below the last place's empty line is below the last row, as it was before that line.
                if (rowOut > 0 && rows[static_cast<std::size_t> (rowOut)].rowKind == model::RowKind::landing)
                    --rowOut;

                pastTheEnd = true;
            }
        }

        const auto draggedId = draggedIdOf (details);
        const auto onLanding = rowOut >= 0 && ! pastTheEnd
                                 && rows[static_cast<std::size_t> (rowOut)].rowKind == model::RowKind::landing;

        /*  A preset line dragged: the mark moves or goes, and letting go on
            no row at all is one of the answers. */
        if (isPresetLine (details))
        {
            const auto* own = rowById (draggedId);
            return model::presetLineDropFor (rowOut >= 0 && ! onLanding ? &rows[static_cast<std::size_t> (rowOut)] : nullptr,
                                             draggedId, own != nullptr ? own->preset : std::string {}, rows);
        }

        const auto* dragged = rowById (draggedId);

        if (rowOut < 0 || dragged == nullptr)
            return {};

        /*  AN EMPTY LINE AT AN END (§92): the list's own first or last member
            position, whatever the keys held - a move, and nothing else. */
        if (onLanding)
        {
            model::Drop drop;
            drop.kind = model::DropKind::after;
            drop.container = drawnList;
            drop.index = rows[static_cast<std::size_t> (rowOut)].bandKey == landingFirstKey ? 0 : -1;
            return drop;
        }

        /*  How far down the row the pointer is, which is what tells "on"
            from "after" - asked as a dropped file asks it. */
        const auto fraction = pastTheEnd ? 1.0 : fractionDown (details.localPosition.y);

        /*  ALT HELD MEANS THE PRESET, not a move (author, 2026-09-18: "drag
            and drop with alt onto a group label adds this cue to the header").
            Read from the keyboard's current state, since a drag carries no
            modifiers of its own. */
        const auto mods = juce::ModifierKeys::getCurrentModifiers();

        //  Shift with alt on a group title: into its footer (made first if it has none).
        if (mods.isAltDown() && mods.isShiftDown())
            return model::footerDropFor (rows[static_cast<std::size_t> (rowOut)], *dragged);

        if (mods.isAltDown())
            return model::presetDropFor (rows[static_cast<std::size_t> (rowOut)], *dragged, rows);

        if (rows[static_cast<std::size_t> (rowOut)].rowKind == model::RowKind::step)
            return {};

        /*  AND HOW FAR LEFT THE HAND IS says how far out of the groups this
            row ends the cue lands (author, 2026-09-25: "It's hard to move a
            cue out of group to place it right below it"). */
        int landed = -1;
        auto drop = model::dropAtDepth (rows, static_cast<std::size_t> (rowOut), *dragged, fraction,
                                        depthUnder (details.localPosition.x), &landed);

        if (depthOut != nullptr)
            *depthOut = landed;

        /*  A POOL IS MADE ONE CLIP AT A TIME (namespace draft §168): carried
            with others picked, the dragged clip would pool alone while the rest
            looked carried, so the drop is refused in words instead - the list
            is the one that knows what is picked (model::poolOneAtATime). */
        if (drop.kind == model::DropKind::pool && chosen.size() > 1 && isChosen (draggedId))
        {
            drop = {};
            drop.refused = model::poolOneAtATime (chosen.size());
        }

        /*  A GROUP'S FIRST PLACE TAKEN FROM ITS FIRST MEMBER'S TOP (model::
            firstPlaceFor): the line goes above that row, which is under the
            one before it - the title, or the header's band. */
        if (drop.kind == model::DropKind::after && drop.index == 0 && rowOut > 0
              && rows[static_cast<std::size_t> (rowOut)].rowKind == model::RowKind::cue
              && rows[static_cast<std::size_t> (rowOut)].parent == drop.container)
            --rowOut;

        return drop;
    }

    void CueListComponent::itemDragEnter (const SourceDetails& details)
    {
        /*  Thirty times a second, which is cheap - the body is a hit test
            over rows already in memory - and only for as long as a hand is
            over this list holding something. */
        lastMods = juce::ModifierKeys::getCurrentModifiers();
        startTimerHz (30);
        itemDragMove (details);
    }

    void CueListComponent::timerCallback()
    {
        const auto now = juce::ModifierKeys::getCurrentModifiers();
        auto askAgain = now != lastMods;

        lastMods = now;

        //  A list that scrolled under a still hand has another row under it.
        if (lastDrag.sourceComponent != nullptr && scrollWhileDragging())
            askAgain = true;

        if (askAgain && lastDrag.sourceComponent != nullptr)
            itemDragMove (lastDrag);
    }

    bool CueListComponent::scrollWhileDragging()
    {
        auto* viewport = list.getViewport();

        if (viewport == nullptr)
            return false;

        /*  WHERE THE HAND IS IN THE VIEWPORT'S OWN TERMS - above its top when
            it is over the headings, which scrolls up as the edge itself does. */
        const auto at = lastDrag.localPosition - list.getPosition() - viewport->getPosition();
        const auto edge = juce::jmax (8, rowHeight());

        return viewport->autoScroll (juce::jlimit (edge, juce::jmax (edge, viewport->getWidth() - edge - 1), at.x),
                                     at.y, edge, juce::jmax (4, edge / 2));
    }

    void CueListComponent::itemDragMove (const SourceDetails& details)
    {
        const auto was = dropRow;
        const auto wasLink = dropWouldLink;
        const auto wasInsert = dropWouldInsert;
        const auto wasTone = dropTone;
        const auto wasDepth = dropDepth;

        //  Kept so the timer can ask the same question again without the hand moving.
        lastDrag = details;

        /*  THE EMPTY LINES AT THE ENDS FIRST (§92): the first one moves every
            row below it, and the bands and the hit test have to see that. */
        if (! isPresetLine (details))
            showLandings (rowUnder (details.localPosition.y),
                          details.localPosition.y < list.getY() && list.getViewport()->getViewPositionY() <= 0);

        /*  THE BANDS FIRST, because they change what is under the pointer:
            hovering a group's name grows its missing header and footer, and
            the hit test below has to see them. */
        {
            const auto over = rowUnder (details.localPosition.y);
            const auto* row = over >= 0 && static_cast<std::size_t> (over) < rows.size()
                                ? &rows[static_cast<std::size_t> (over)] : nullptr;

            if (row == nullptr)
                showEmptyBands ({}, false);
            else if (row->isGroup)
                showEmptyBands (row->id, true);

            /*  STICKY WHILE THE HAND IS ANYWHERE INSIDE THE GROUP (the author,
                2026-10-17: the footer "disappears if you move away from the top
                of the group. It should appear when hovering inside the bounds
                of the group"): its members, its sections, its bands. They went
                the moment the hand left the title, on its way to the footer. */
            else if (! bandsFor.empty() && insideBandsGroup (over))
            {
                /*  ...and a group inside it not shown yet - the hand gone from one
                    nested group down into the next - grows its footers too, all of
                    them below the hand (§84). */
                if (! row->parent.empty()
                      && std::find (bandsChain.begin(), bandsChain.end(), row->parent) == bandsChain.end())
                    growFooters (row->parent);
            }

            /*  AND A GROUP ENTERED BELOW ITS TITLE grows its footer alone: the
                footer comes after everything the group holds, below the hand,
                so nothing under the hand moves. The header still wants the
                title, where it appears just under the hand. */
            else
                showEmptyBands (row->parent, false);
        }

        auto at = -1;
        auto depth = -1;
        const auto drop = dropAt (details, at, &depth);
        dropDepth = drop.kind == model::DropKind::after ? depth : -1;

        /*  THE SAME TWO SHAPES A FILE GETS: a line under the row for "after",
            the whole row lit for "on" - into a group, or aimed at a fade. */
        dropRow = drop.kind == model::DropKind::none || drop.kind == model::DropKind::clearPreset ? -1 : at;
        dropWouldInsert = drop.kind == model::DropKind::after;
        dropWouldLink = drop.kind == model::DropKind::into || drop.kind == model::DropKind::target
                     || drop.kind == model::DropKind::preset || drop.kind == model::DropKind::footer
                     || drop.kind == model::DropKind::header || drop.kind == model::DropKind::persistent;
        const auto wasPool = dropWouldPool;
        dropWouldPool = drop.kind == model::DropKind::pool;
        dropTone = model::dropTone (drop.kind);

        /*  A DROP THE PERSISTENT SECTION WOULD IGNORE IS REFUSED IN WORDS
            (namespace draft §30, S5). Nothing is lit, so the sentence is the
            whole answer: said once as the hand arrives, and taken back when it
            moves on to somewhere that has nothing to say. Somewhere that does
            say something says it below, over this. */
        if (drop.kind == model::DropKind::none && ! drop.refused.empty())
        {
            if (drop.refused != refusalSaid && actions.say)
                actions.say (juce::String (drop.refused));

            refusalSaid = drop.refused;
        }
        else if (! refusalSaid.empty())
        {
            refusalSaid.clear();

            if (dropRow < 0 && actions.say)
                actions.say ({});
        }

        //  Out of the header: said even over nothing, since that is where the hand is.
        if (drop.kind == model::DropKind::clearPreset && actions.say)
            actions.say (juce::String (model::describe (drop, model::Row {}, false)));

        if (dropRow != was || dropWouldLink != wasLink || dropWouldInsert != wasInsert
              || dropWouldPool != wasPool || dropTone != wasTone || dropDepth != wasDepth)
        {
            if (was >= 0)      list.repaintRow (was);
            if (dropRow >= 0)  list.repaintRow (dropRow);

            if (actions.say && dropRow >= 0)
            {
                /*  Whether the cue would land in a TIMELINE group, whose order
                    on screen is not its order in time - said now, because the
                    author reordered one and read the result as a fault. */
                const auto* container = rowById (drop.container);
                const auto intoTimeline = container != nullptr
                                            && cue::isTimeline (cue::GroupMode { container->mode, container->advance });

                /*  A mark or a header or footer move is said with the GROUP's
                    name, which a band's own row does not carry (§30, S6). */
                const auto& named = model::groupNamedBy (drop, rows[static_cast<std::size_t> (at)], rows);

                if (rows[static_cast<std::size_t> (at)].rowKind == model::RowKind::landing)
                    actions.say (drop.index == 0 ? "first in the list" : "last in the list");
                else
                    actions.say (juce::String (model::describe (drop, named, intoTimeline)));
            }
        }
    }

    /*  THE BANDS A GROUP WOULD HAVE, shown while a drag is over its name.

        AN EMPTY SECTION DRAWS NO BAND (`ShowModel`: "an empty header is not a
        thing an operator needs told about"), which is right when nobody is
        holding a cue and leaves nothing to aim at when somebody is. So the two
        lines appear for the group under the hand and go when the hand does.

        THE GROUP WHOSE TITLE ROW IS UNDER THE POINTER, which is what makes
        nesting answer itself: a title row belongs to exactly one group, so
        there is never a question of which group's header is meant. To reach an
        outer group's header from inside a nested one, hover the outer group's
        own name - the same gesture, one row up.

        AND THE ROWS BELOW THE TITLE MOVE, which is why the HEADER waits for the
        TITLE row: nothing above the insertion shifts, so the pointer stays on
        the thing it was pointing at. The footer goes after everything the
        group holds, so any row of the group may grow it (2026-10-17). */
    void CueListComponent::showEmptyBands (const std::string& groupId, bool withHeader)
    {
        //  The same group: only a header asked for and not yet there changes anything.
        if (groupId == bandsFor && (groupId.empty() || ! withHeader || bandsWithHeader))
            return;

        bandsFor = groupId;
        bandsWithHeader = withHeader;
        bandsChain.clear();

        /*  Whatever was spliced in last time goes with the group it was for -
            and only that. The persistent band has no section behind it and
            nothing under it in most shows too, which is the same mark these
            carry, but the model draws it for every list and it is not this
            sweep's to take (namespace draft §30, S5). */
        rows.erase (std::remove_if (rows.begin(), rows.end(),
                                    [] (const model::Row& row)
                                    { return row.rowKind == model::RowKind::band && row.sectionId.empty()
                                              && row.count == 0
                                              && row.section != model::Section::persistent; }),
                    rows.end());

        growFooters (bandsFor);

        if (bandsChain.empty())
        {
            bandsFor.clear();
            bandsWithHeader = false;
        }

        //  And the header of the group whose title is under the hand, just under it.
        if (withHeader && ! bandsChain.empty() && ! hasBand (bandsFor, model::Section::header))
            if (const auto at = std::find_if (rows.begin(), rows.end(), [this] (const model::Row& row) { return row.id == bandsFor; });
                at != rows.end())
            {
                const auto depth = at->depth;
                rows.insert (at + 1, emptyBand (bandsFor, depth + 1, model::Section::header, "Header"));
            }

        list.updateContent();
        list.repaint();
        refreshRowIndices();
    }

    bool CueListComponent::hasBand (const std::string& groupOf, model::Section which) const
    {
        /*  ONLY THE SECTIONS THAT ARE NOT THERE. One that already has cues in it
            has a band of its own, drawn by the model, and a second would be two
            answers to one question. */
        return std::any_of (rows.begin(), rows.end(), [&groupOf, which] (const model::Row& row)
                            { return row.rowKind == model::RowKind::band && row.parent == groupOf && row.section == which; });
    }

    model::Row CueListComponent::emptyBand (const std::string& groupOf, int depth, model::Section which, const char* word)
    {
        model::Row band;
        band.rowKind = model::RowKind::band;
        band.section = which;
        band.depth = depth;
        band.parent = groupOf;
        band.name = word;
        band.count = 0;         //  what marks it as one of ours
        band.bandKey = groupOf + "/" + word;
        return band;
    }

    model::Row CueListComponent::landing (bool first)
    {
        model::Row row;
        row.rowKind = model::RowKind::landing;
        row.section = model::Section::member;
        row.bandKey = first ? landingFirstKey : landingLastKey;     //  which end it is
        return row;
    }

    int CueListComponent::landingRow (bool first) const
    {
        const std::string key = first ? landingFirstKey : landingLastKey;

        for (std::size_t n = 0; n < rows.size(); ++n)
            if (rows[n].rowKind == model::RowKind::landing && rows[n].bandKey == key)
                return static_cast<int> (n);

        return -1;
    }

    int CueListComponent::firstLandingPlace() const
    {
        //  Under the persistent band, which is the list's first row (ShowModel), else the very top.
        return ! rows.empty() && rows.front().rowKind == model::RowKind::band
                 && rows.front().section == model::Section::persistent ? 1 : 0;
    }

    void CueListComponent::showLandings (int over, bool above)
    {
        auto changed = false;

        //  The last place: always, after everything, which moves nothing.
        if (landingRow (false) < 0)
        {
            rows.push_back (landing (false));
            changed = true;
        }

        /*  The first place: opened by a hand on the persistent band or the
            headings above it - never by the first cue's own row, which would
            slide away from under the hand - and kept while the hand is over
            the band, the line or the row the line pushed down. */
        const auto place = firstLandingPlace();
        const auto first = landingRow (true);

        if (first < 0 && (above || (over >= 0 && over < place)))
        {
            rows.insert (rows.begin() + place, landing (true));
            changed = true;
        }
        else if (first >= 0 && ! above && (over < 0 || over > first + 1))
        {
            rows.erase (rows.begin() + first);
            changed = true;
        }

        if (changed)
        {
            list.updateContent();
            list.repaint();
            refreshRowIndices();
        }
    }

    void CueListComponent::removeLandings()
    {
        const auto before = rows.size();

        rows.erase (std::remove_if (rows.begin(), rows.end(),
                                    [] (const model::Row& row) { return row.rowKind == model::RowKind::landing; }),
                    rows.end());

        if (rows.size() != before)
        {
            list.updateContent();
            list.repaint();
            refreshRowIndices();
        }
    }

    void CueListComponent::growFooters (const std::string& groupId)
    {
        /*  THE GROUP AND EVERY GROUP IT SITS IN (the author, 2026-10-18:
            "Moving a cue over a nested group should show the outer groups'
            footers too. Sometimes it is hard to reach the footer of an outer
            group when the last item is itself a group"; namespace draft §84):
            innermost first, each footer past everything its group contains -
            the inner's first, so an outer one's lands after it, and all of them
            below a hand inside the innermost: nothing under the hand moves. */
        auto grew = false;

        for (auto id = groupId; ! id.empty();)
        {
            const auto title = std::find_if (rows.begin(), rows.end(), [&id] (const model::Row& row) { return row.id == id; });

            if (title == rows.end() || ! title->isGroup)
                break;

            const auto outer = title->parent;
            const auto depth = title->depth;

            if (std::find (bandsChain.begin(), bandsChain.end(), id) == bandsChain.end())
                bandsChain.push_back (id);

            if (! hasBand (id, model::Section::footer))
            {
                auto after = title + 1;

                while (after != rows.end() && after->depth > depth)
                    ++after;

                rows.insert (after, emptyBand (id, depth + 1, model::Section::footer, "Footer"));
                grew = true;
            }

            id = outer;
        }

        if (grew)
        {
            list.updateContent();
            list.repaint();
            refreshRowIndices();
        }
    }

    bool CueListComponent::insideBandsGroup (int row) const
    {
        if (bandsChain.empty() || row < 0 || static_cast<std::size_t> (row) >= rows.size())
            return false;

        /*  THE OUTERMOST GROUP'S ROWS - its title and every row after it drawn
            deeper, the bands among them - so the hand can go down past an inner
            group's footer to an outer one's without the bands moving under it. */
        const auto& outermost = bandsChain.back();

        for (std::size_t title = 0; title < rows.size(); ++title)
        {
            if (rows[title].id != outermost || ! rows[title].isGroup)
                continue;

            auto end = title + 1;

            while (end < rows.size() && rows[end].depth > rows[title].depth)
                ++end;

            return static_cast<std::size_t> (row) >= title && static_cast<std::size_t> (row) < end;
        }

        return false;
    }

    void CueListComponent::itemDragExit (const SourceDetails&)
    {
        const auto was = dropRow;

        stopTimer();
        lastDrag = SourceDetails { juce::var(), nullptr, {} };
        showEmptyBands ({}, false);
        removeLandings();

        dropRow = -1;
        dropWouldLink = false;
        dropWouldInsert = false;
        dropWouldPool = false;
        dropDepth = -1;
        dropTone = "drop-into";
        refusalSaid.clear();

        if (was >= 0)
            list.repaintRow (was);

        if (actions.say)
            actions.say ({});
    }

    void CueListComponent::itemDropped (const SourceDetails& details)
    {
        auto at = -1;
        const auto drop = dropAt (details, at);
        const auto dragged = draggedIdOf (details);

        stopTimer();
        lastDrag = SourceDetails { juce::var(), nullptr, {} };

        dropRow = -1;
        dropWouldLink = false;
        dropWouldInsert = false;
        dropWouldPool = false;
        dropDepth = -1;
        dropTone = "drop-into";
        refusalSaid.clear();

        //  The bands were the hand's, and the hand has gone - and the empty lines at the ends with it.
        showEmptyBands ({}, false);
        removeLandings();

        repaint();

        if (actions.say)
            actions.say ({});

        switch (drop.kind)
        {
            /*  A REFUSED DROP SAYS WHY ONCE MORE, after the hand has let go:
                the sentence it was given in the air was cleared with every
                other one above, and a cue that did not move with nothing at
                the foot to say so reads as a drop that failed. */
            case model::DropKind::none:
                if (actions.say && ! drop.refused.empty())
                    actions.say (juce::String (drop.refused));
                return;

            case model::DropKind::after:
            case model::DropKind::into:
                if (actions.move)
                    actions.move (dragged, drop.container, drop.index);
                return;

            case model::DropKind::target:
                if (actions.setTarget)
                    actions.setTarget (drop.cueId, dragged);
                return;

            case model::DropKind::preset:
                if (actions.setPreset)
                    actions.setPreset (dragged, drop.cueId);
                return;

            case model::DropKind::footer:
                if (actions.moveToFooter)
                    actions.moveToFooter (dragged, drop.cueId);
                return;

            case model::DropKind::header:
                if (actions.moveToHeader)
                    actions.moveToHeader (dragged, drop.cueId);
                return;

            case model::DropKind::clearPreset:
                if (actions.setPreset)
                    actions.setPreset (dragged, {});
                return;

            case model::DropKind::persistent:
                if (actions.moveToPersistent)
                    actions.moveToPersistent (dragged, drop.container);
                return;

            //  Pooled with a clip of its bank, or into a pool (namespace draft §168).
            case model::DropKind::pool:
                if (actions.pool)
                    actions.pool (dragged, drop.cueId);
                return;
        }
    }

    void CueListComponent::backgroundClicked (const juce::MouseEvent& event)
    {
        /*  EMPTY SPACE MEANS NOTHING IS PICKED (author, 2026-09-18: "clicking
            on empty space in the cuelist could also close the inspector"). The
            close box says the same thing at the other end of the window; this
            is the gesture somebody makes without thinking about it, which is
            the one worth having. */
        if (actions.pick)
            actions.pick ({}, false, false);

        //  And a right-click there offers Paste, which lands at the end of the list.
        if (event.mods.isPopupMenu())
            popUpMenu ({}, false);
    }

    void CueListComponent::addRowMenuLines (juce::PopupMenu& menu, const std::vector<model::RowMenuLine>& lines,
                                            int firstId)
    {
        using Kind = model::RowMenuLine::Kind;

        /*  A SUBMENU IS A RUN OF LINES UNDER ONE TITLE: gathered while the title
            holds, and hung on the menu when it changes or the lines end. */
        juce::PopupMenu sub;
        std::string title;

        const auto hang = [&menu, &sub, &title]
        {
            if (! title.empty())
                menu.addSubMenu (juce::String::fromUTF8 (title.c_str()), sub);

            sub = juce::PopupMenu();
            title.clear();
        };

        for (std::size_t at = 0; at < lines.size(); ++at)
        {
            const auto& line = lines[at];

            if (line.under != title)
            {
                hang();
                title = line.under;
            }

            auto& into = title.empty() ? menu : sub;
            const auto said = juce::String::fromUTF8 (line.text.c_str());

            switch (line.kind)
            {
                case Kind::header:     into.addSectionHeader (said); break;
                case Kind::separator:  into.addSeparator(); break;

                //  A sentence, not a choice: greyed, and never answered.
                case Kind::note:       into.addItem (-1, said, false); break;

                case Kind::item:
                    into.addItem (firstId + static_cast<int> (at), said, true, line.ticked);
                    break;
            }
        }

        hang();
    }

    void CueListComponent::popUpMenu (const std::string& cueId, bool picked)
    {
        const auto chosenGlyph = std::make_shared<int> (-1);

        juce::PopupMenu menu;
        menu.addCustomItem (1, std::make_unique<ClipboardGlyphs> (theme.type,
                                                                  std::array<bool, 3> { picked && editable, picked, editable },
                                                                  chosenGlyph),
                            nullptr, "Cut, copy or paste");

        /*  AND WHAT THE CUE UNDER THE HAND CAN BE MADE TO DO (namespace draft
            §175): the window's lines, asked now - the click has picked the row
            by this point - and kept for the answer, which names one by its
            place among them. */
        const auto lines = std::make_shared<std::vector<model::RowMenuLine>> (
            ! cueId.empty() && actions.menuLines ? actions.menuLines (cueId) : std::vector<model::RowMenuLine> {});

        if (! lines->empty())
        {
            menu.addSeparator();
            addRowMenuLines (menu, *lines, firstRowMenuId);
        }

        /*  COPY FOR A PATCH (namespace draft §65, AMJ): the box that fires the
            cue by its id, which a patch needs and the list does not show. */
        if (! cueId.empty())
        {
            const auto words = juce::String::fromUTF8 (model::wordsToFireCue (cueId).c_str());
            const auto line = juce::String::fromUTF8 (process::scriptLineToFireCue ("javascript", cueId).c_str());
            const auto luaLine = juce::String::fromUTF8 (wfg::process::scriptLineToFireCue ("lua", cueId).c_str());

            menu.addSeparator();

            //  An OSC cue's messages as a grid (namespace draft §80).
            if (const auto* row = rowById (cueId); row != nullptr && row->kind == "osc" && actions.showGrid)
            {
                menu.addItem ("Show its messages as a grid",
                              [safe = juce::Component::SafePointer<CueListComponent> (this), cueId]
                              {
                                  if (safe != nullptr && safe->actions.showGrid)
                                      safe->actions.showGrid (cueId);
                              });
                menu.addSeparator();
            }

            menu.addItem ("Copy for a patch", [words] { juce::SystemClipboard::copyTextToClipboard (words); });
            //  And the line a script fires it with (namespace draft §66, AMV).
            menu.addItem ("Copy for a script", [line] { juce::SystemClipboard::copyTextToClipboard (line); });
            menu.addItem ("Copy for a Lua script", [luaLine] { juce::SystemClipboard::copyTextToClipboard (luaLine); });
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                            [safe = juce::Component::SafePointer<CueListComponent> (this), chosenGlyph, lines] (int result)
                            {
                                if (safe == nullptr)
                                    return;

                                //  One of the window's lines, by its place among them.
                                if (result >= firstRowMenuId)
                                {
                                    const auto at = static_cast<std::size_t> (result - firstRowMenuId);

                                    if (at < lines->size() && safe->actions.menuChosen)
                                        safe->actions.menuChosen ((*lines)[at]);

                                    return;
                                }

                                if (result != 1)
                                    return;

                                const std::function<void()>* verb = nullptr;

                                switch (*chosenGlyph)
                                {
                                    case ClipboardGlyphs::cut:   verb = &safe->actions.cut;   break;
                                    case ClipboardGlyphs::copy:  verb = &safe->actions.copy;  break;
                                    case ClipboardGlyphs::paste: verb = &safe->actions.paste; break;
                                    default: break;
                                }

                                if (verb != nullptr && *verb)
                                    (*verb)();
                            });
    }

    int CueListComponent::headingHeight() const noexcept
    {
        return juce::roundToInt (rowHeight() * 0.7);
    }

    void CueListComponent::paintHeadings (juce::Graphics& g, juce::Rectangle<int> area)
    {
        const auto unit = juce::roundToInt (theme.type * 7.0);
        const auto pad = unit / 2;

        g.setColour (Look::colour (theme, "panel-high"));
        g.fillRect (area);

        g.setColour (Look::colour (theme, "rule"));
        g.fillRect (area.getX(), area.getBottom() - 1, area.getWidth(), 1);

        auto row = area.reduced (pad, 0);
        row.removeFromLeft (gutterSpanChars * unit);   // the park gutter: its heading is the pointerHeading component

        g.setColour (Look::colour (theme, "ink-off"));
        g.setFont (Look::font (theme, 10.0f));

        /*  THE SAME THREE WIDTHS AND THE SAME ORDER the rows take them off in,
            which is what keeps a label over its own column: post, duration,
            pre from the right, then the kind. */
        /*  FITTED AND NOT CLIPPED. A heading has to fit its column or it is
            not a heading: "DURATION" came out as "DURATIO" at the width the
            time columns are, and a word with its last letter missing reads as
            a fault rather than as a label (author's screenshot, 2026-09-18).
            Squeezed rather than shortened, because the author asked for these
            words and the abbreviation would be mine. */
        for (const auto* label : { "POST", "DURATION", "PRE" })
        {
            auto cell = row.removeFromRight (timeChars * unit).reduced (pad / 2, 0);
            g.drawFittedText (label, cell, juce::Justification::centredRight, 1, 0.6f);
        }

        g.drawFittedText ("KIND", row.removeFromRight (kindChars * unit),
                          juce::Justification::centredRight, 1, 0.6f);

        //  The flag's and the readiness cells have no heading: their marks say what they are when hovered.
        row.removeFromRight (flagChars * unit);
        row.removeFromRight (readyChars * unit);

        g.drawFittedText ("CUE", row.removeFromLeft (numberChars * unit),
                          juce::Justification::centredLeft, 1, 0.6f);

        /*  NOTHING PARKED, SAID WHERE THE EYE IS (namespace draft §97, the
            author's AXI): across the name column's heading, in the standby's
            amber, while GO has nothing to fire and a cue could take the
            pointer. The web console says the same under its transport. */
        if (hintsNoStandby())
        {
            g.setColour (Look::colour (theme, "standby"));
            g.drawFittedText (noStandbyWords(), row.reduced (pad, 0),
                              juce::Justification::centredLeft, 1, 0.6f);
        }
    }

    void CueListComponent::setSteps (const std::string& underCue, std::vector<model::Row> stepsToShow)
    {
        const auto same = underCue == stepsUnder && stepsToShow.size() == steps.size()
                       && std::equal (stepsToShow.begin(), stepsToShow.end(), steps.begin(),
                                      [] (const model::Row& a, const model::Row& b)
                                      {
                                          return a.id == b.id && a.pointer == b.pointer
                                              && a.undone == b.undone && a.name == b.name
                                              && std::abs (a.offset - b.offset) < 1.0e-9;
                                      });

        if (same)
            return;

        stepsUnder = underCue;
        steps = std::move (stepsToShow);
        ++stepsVersion;
    }

    void CueListComponent::setDiff (std::vector<std::string> changed, std::vector<std::string> added)
    {
        if (changed == changedIds && added == addedIds)
            return;

        changedIds = std::move (changed);
        addedIds = std::move (added);
        list.repaint();
    }

    void CueListComponent::setReadiness (std::map<std::string, model::Mark> marks)
    {
        if (marks == readiness)
            return;

        /*  AT TICK RATE, SO ROW BY ROW: the cues whose mark came, went or
            changed are asked to paint, and no others - a standby moving takes
            one scene's marks away and puts the next one's up. */
        std::vector<std::string> moved;

        for (const auto& [id, mark] : readiness)
            if (const auto now = marks.find (id); now == marks.end() || ! (now->second == mark))
                moved.push_back (id);

        for (const auto& entry : marks)
            if (readiness.count (entry.first) == 0)
                moved.push_back (entry.first);

        readiness = std::move (marks);

        for (int at = 0; at < static_cast<int> (rows.size()); ++at)
        {
            const auto& entry = rows[static_cast<std::size_t> (at)];

            if (entry.rowKind == model::RowKind::cue && std::find (moved.begin(), moved.end(), entry.id) != moved.end())
                list.repaintRow (at);
        }
    }

    void CueListComponent::setFlags (std::set<std::string> flaggedNow)
    {
        if (flaggedNow == flagged)
            return;

        std::vector<std::string> moved;
        std::set_symmetric_difference (flagged.begin(), flagged.end(), flaggedNow.begin(), flaggedNow.end(),
                                       std::back_inserter (moved));

        flagged = std::move (flaggedNow);

        for (int at = 0; at < static_cast<int> (rows.size()); ++at)
        {
            const auto& entry = rows[static_cast<std::size_t> (at)];

            if (entry.rowKind == model::RowKind::cue && std::find (moved.begin(), moved.end(), entry.id) != moved.end())
                list.repaintRow (at);
        }
    }

    juce::String CueListComponent::getTooltipForRow (int row)
    {
        /*  WHAT THE READINESS MARK MEANS, in a sentence (§48, AAS) - the only
            thing on a row that wants one: the rest says itself. */
        if (row < 0 || row >= static_cast<int> (rows.size()))
            return {};

        const auto& entry = rows[static_cast<std::size_t> (row)];

        if (entry.rowKind != model::RowKind::cue)
            return {};

        /*  AND THE FLAG'S, when it wears one (namespace draft §63, ALQ):
            first, since it is the one somebody put there on purpose. */
        juce::String said;

        if (! entry.derived && flagged.count (entry.id) > 0)
            said = juce::String::fromUTF8 (model::flagMark().meaning.c_str());

        if (const auto found = readiness.find (entry.id); found != readiness.end())
            said += (said.isEmpty() ? juce::String() : juce::String ("; "))
                      + juce::String::fromUTF8 (found->second.meaning.c_str());

        return said;
    }

    void CueListComponent::paintStep (const model::Row& entry, juce::Graphics& g,
                                      int width, int height)
    {
        /*  A READING UNDER A CUE: recessed like anything inside something,
            a step's offset into the cue where a number would be, then its
            name and how it was fired; the pointer in the picked colour with a
            line across, since it is the one row that is a position and not
            an event. Past the instant, a step is dim: a load would take it
            back. */
        const auto unit = juce::roundToInt (theme.type * 7.0);
        const auto indent = unit * 2;
        const auto picked = Look::colour (theme, "picked");

        g.fillAll (Look::colour (theme, "panel-in"));
        paintGutterGround (g, height);

        auto area = juce::Rectangle<int> (0, 0, width, height).reduced (unit / 2, 0);
        area.removeFromLeft (gutterSpanChars * unit + entry.depth * indent);

        if (entry.pointer)
        {
            g.setColour (picked);
            g.fillRect (area.getX(), height / 2 - 1, area.getWidth(), 2);
            g.setFont (Look::font (theme, 12.0f));

            const auto words = juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6 ")) + "aim  "
                                 + juce::String (entry.name);
            const auto box = area.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), words) + unit);
            g.setColour (Look::colour (theme, "panel-in"));
            g.fillRect (box);
            g.setColour (picked);
            g.drawText (words, box, juce::Justification::centredLeft, false);
            return;
        }

        const auto ink = Look::colour (theme, entry.undone ? "ink-off" : "ink-dim");
        const auto faint = Look::colour (theme, entry.undone ? "ink-off" : "ink-faint");

        g.setColour (faint);
        g.setFont (Look::font (theme, 12.0f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x86\xb3 ")) + juce::String (model::offsetText (entry.offset)),
                    area.removeFromLeft (unit * 9), juce::Justification::centredLeft, false);

        g.setColour (faint);
        g.drawText (juce::String (entry.number) + (entry.undone ? "  (a load undoes this)" : ""),
                    area.removeFromRight (unit * 16), juce::Justification::centredRight, false);

        g.setColour (ink);
        g.setFont (Look::font (theme, 13.0f).italicised());
        g.drawText (juce::String (entry.name), area, juce::Justification::centredLeft, true);

        g.setColour (Look::colour (theme, "rule").withAlpha (0.3f));
        g.fillRect (0, height - 1, width, 1);
    }

    void CueListComponent::paint (juce::Graphics& g)
    {
        g.fillAll (Look::colour (theme, "panel-cue"));
        paintHeadings (g, getLocalBounds().removeFromTop (headingHeight()));
    }

    void CueListComponent::resized()
    {
        auto area = getLocalBounds();
        const auto unit = juce::roundToInt (theme.type * 7.0);

        //  The gutter's heading, in the cell paintHeadings leaves for it, the rule under it kept.
        pointerHeading.setBounds (unit / 2, 0, gutterChars * unit, juce::jmax (0, headingHeight() - 1));

        area.removeFromTop (headingHeight());   // the labels, which never scroll
        list.setBounds (area);
        placeEditor();
    }

    bool CueListComponent::keyPressed (const juce::KeyPress& key)
    {
        /*  THE ARROWS MOVE THE POINTER: down is next, up is previous, exactly
            as the page binds them and as gestures/commands.json records -
            unless a pick has taken them, below. */
        /*  CTRL/⌘-ARROWS MOVE THE PRESET, plain arrows the pointer (author,
            2026-09-18: "ctrl+upArrow and downArrow, since this way we can
            move the preload/preset up or down nested groups"). Asked before
            the plain arrows, since a plain KeyPress compare ignores nothing. */
        if (key == juce::KeyPress (juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0))
        {
            if (actions.presetStep) actions.presetStep (+1);
            return true;
        }

        if (key == juce::KeyPress (juce::KeyPress::downKey, juce::ModifierKeys::commandModifier, 0))
        {
            if (actions.presetStep) actions.presetStep (-1);
            return true;
        }

        /*  OPEN FOR EDITING, AFTER A CLICK THAT PICKED, THE ARROWS STEP THE
            PICK (the author, 2026-10-24: "This is handier when editing cues
            than making the playhead jump to the previous/next standby
            position"). A click in the gutter gives them back to the pointer,
            and under the lock they are the pointer's whatever was clicked. */
        const auto stepPick = editable && arrowsPick && actions.pickStep != nullptr;

        if (key == juce::KeyPress (juce::KeyPress::downKey))
        {
            if (stepPick)                  actions.pickStep (+1);
            else if (actions.standbyNext)  actions.standbyNext();

            return true;
        }

        if (key == juce::KeyPress (juce::KeyPress::upKey))
        {
            if (stepPick)                      actions.pickStep (-1);
            else if (actions.standbyPrevious)  actions.standbyPrevious();

            return true;
        }

        //  Once per key-down, as the transport strip's is (audit 2026-12-24, A49).
        if (key == juce::KeyPress (juce::KeyPress::spaceKey))
        {
            if (goKey->firstPress (juce::KeyPress::spaceKey) && actions.go)
                actions.go();

            return true;
        }

        /*  CTRL/⌘-BACKSPACE DELETES THE PICKED CUE (author, 2026-09-18). With
            the modifier, so a Backspace meant for a field that has just lost
            the focus does not take a cue with it; and only when something is
            picked, since a delete aimed at nothing is nothing. Undo is one
            keystroke, so it does not ask. */
        if (key == juce::KeyPress (juce::KeyPress::backspaceKey,
                                   juce::ModifierKeys::commandModifier, 0))
        {
            if (! chosen.empty() && actions.removeChosen)
                actions.removeChosen();

            return true;
        }

        //  Ctrl/⌘-A picks every cue the list draws.
        if (key == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
        {
            if (actions.pickAll)
                actions.pickAll();

            return true;
        }

        /*  F FLAGS THE PICKED CUES AND SHIFT+F THE CUE THE LAST GO FIRED (the
            author, 2026-10-15: "Use 'f' on the keyboard to mark the cue and
            [shift]+F to mark the last cue that was triggers (Go command)";
            namespace draft §63, ALM). With no other modifier, so Ctrl/⌘-F stays
            free for a find; once per key-down (`flagKeyDown`); and under the
            lock too, since a flag is a state row a locked show takes. A field
            being typed into keeps its F: it holds the focus, and a text box
            answers a letter before this list is asked. */
        const auto plainF = key == juce::KeyPress ('f', 0, 0);
        const auto shiftF = key == juce::KeyPress ('f', juce::ModifierKeys::shiftModifier, 0);

        if (plainF || shiftF)
        {
            if (! flagKeyDown)
            {
                flagKeyDown = true;

                if (shiftF)
                {
                    if (actions.flagLastGo) actions.flagLastGo();
                }
                else if (actions.flagChosen)
                {
                    actions.flagChosen();
                }
            }

            return true;
        }

        return false;
    }

    bool CueListComponent::keyStateChanged (bool)
    {
        /*  F IS UP, so the next press flags again. Asked of the keyboard rather
            than read off this call, which says only that SOME key moved. */
        if (flagKeyDown && ! juce::KeyPress::isKeyCurrentlyDown ('f'))
            flagKeyDown = false;

        goKey->look();

        return false;
    }
}

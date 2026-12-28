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
    The cue list: the show as rows, and the pointer at the one GO will fire.

    A juce::ListBox, so only the rows on screen are painted however long the
    show is, and the rows themselves come from model::ShowModel - which is
    rebuilt when the show changes and not when the operator moves (M0). This
    class does the other half: it draws, and it repaints as little as it can.

    THE TWO RATES, which is the whole performance design and is one line:
    `updateContent()` at show-change rate, `repaintRow()` at tick rate,
    `repaint()` never. A GO moves the standby twenty times in a chain and
    nothing is rebuilt; what changes is two rows' decoration, and only those
    two are asked to paint again.

    COLOUR IS NEVER THE SOLE CARRIER (PRD §4.8). The standby row carries a
    pointer glyph and its number is drawn in the standby colour; a disabled cue
    is dimmed AND its name is struck; a group says its mode in words. Somebody
    reading this list on a projector with the colour wrong still knows where GO
    will go. The column the glyph stands in has a ground of its own and a ▶ for
    a heading that says, hovered or clicked, what it is and how it moves; and
    while nothing is parked the heading says so (namespace draft §97).

    WHAT THIS DOES NOT DO YET: selection, dragging, editing a cell. Those are
    M5 and after, and each wants a round of the author's eye before it is
    built. What it does carry is the standby arrows, because a pointer nobody
    can move is a pointer nobody can judge.
*/

#include <wfg/client/model/Icons.h>
#include <wfg/client/model/Reorder.h>
#include <wfg/client/model/RowMenu.h>
#include <wfg/client/model/ShowModel.h>
#include <wfg/client/model/Theme.h>
#include <wfg/client/ui/KeyOnce.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace wfg::client::ui
{
    class CueListComponent final : public juce::Component,
                                   public juce::FileDragAndDropTarget,
                                   public juce::DragAndDropTarget,
                                   private juce::ListBoxModel,
                                   private juce::Timer
    {
    public:
        struct Actions
        {
            std::function<void()> standbyNext;
            std::function<void()> standbyPrevious;

            /*  THE ARROWS STEP THE PICK instead, +1 down and -1 up, while the
                show is open for editing and the last click on a row picked a
                cue rather than parked the pointer (the author, 2026-10-24). */
            std::function<void (int direction)> pickStep;
            std::function<void (const std::string&)> park;
            std::function<void()> go;

            /*  THE PERSISTENT SECTION STARTED AGAIN, standby where it is (namespace
                draft §143, the author): a click in the pointer column on the
                section's band or on one of its cues. */
            std::function<void()> assertPersistent;

            /** A sentence for the reader, when a gesture is declined before it is sent. */
            std::function<void (const juce::String&)> say;

            /** Opens or shuts a section, by the key its head carries. */
            std::function<void (const std::string&)> fold;

            /*  A CLICK ON A ROW'S BODY, with what the hand held: shift extends
                from the anchor, ctrl/⌘ toggles, neither picks this one alone
                (model/Selection.h). Empty id with neither means nothing. */
            std::function<void (const std::string&, bool extend, bool toggle)> pick;

            /*  MEDIA ARRIVING FROM OUTSIDE (decision Y): files dropped to be
                made into cues at a member position, or one file dropped onto
                a cue that should name it instead. The window does the copying
                and the commands; this pane only says where the hand let go.

                `index` is a MEMBER position in `parent`, which is the index a
                create speaks in, or **-1 for the end** - which this pane
                cannot name itself, having only the rows it drew. */
            std::function<void (const std::string& parent, int index,
                                const juce::StringArray& files)> importMedia;
            std::function<void (const std::string& cueId,
                                const juce::String& file)> linkMedia;

            /*  A ROW DRAGGED IN THE LIST (model/Reorder.h): moved after or
                into another, or dropped on a fade or a stop to become what it
                aims at. This pane says what the hand did; the window sends
                the one command each means. */
            std::function<void (const std::string& id, const std::string& parent, int index)> move;
            std::function<void (const std::string& aimedCue, const std::string& atCue)> setTarget;

            /*  A CLIP DROPPED ON THE MIDDLE OF ANOTHER CLIP OF ITS BANK, OR OF A
                POOL (namespace draft §168): `cue.pool <cueId> <onto>`, `onto`
                the clip or the pool (model::poolDropFor). */
            std::function<void (const std::string& cueId, const std::string& onto)> pool;

            /** Deletes what is picked: ctrl/⌘-Backspace. One `object.delete` each; undo brings them back. */
            std::function<void()> removeChosen;

            /** Picks every cue the list draws: ctrl/⌘-A. */
            std::function<void()> pickAll;

            /*  CUT, COPY AND PASTE FROM A RIGHT-CLICK (the author, 2026-10-17):
                the Edit menu's three, on what is picked - a row clicked that
                was not picked is picked first, and a click on empty space
                picks nothing, so a paste lands at the end of the list. */
            std::function<void()> cut, copy, paste;

            /*  WHAT ELSE A RIGHT-CLICK ON A CUE OFFERS (the author, 2026-12-20;
                namespace draft §175): the lines model/RowMenu.h decides - a
                group's type, a preload, a fade or a stop made for the cue, its
                file, its loop - asked when the menu opens, after the click has
                picked its row, and the line clicked handed back. */
            std::function<std::vector<model::RowMenuLine> (const std::string& cueId)> menuLines;
            std::function<void (const model::RowMenuLine&)> menuChosen;

            /*  AN OSC CUE'S MESSAGES AS A GRID, in a window of their own (the
                author, 2026-10-17; namespace draft §80): a double click on the
                cue away from its typing cells, or its right-click. */
            std::function<void (const std::string& cueId)> showGrid;

            /*  F FLAGS OR UNFLAGS THE PICKED CUES, SHIFT+F FLAGS THE CUE THE
                LAST GO FIRED (the author, 2026-10-15; namespace draft §63,
                ALM). Under the lock too: a flag is a state row. */
            std::function<void()> flagChosen;
            std::function<void()> flagLastGo;

            /*  THE PRESET: a cue marked as prepared by an ancestor group's
                header. Alt-drop on the group says which, and so does a plain
                drop of a member on its group's header band (namespace draft
                §30, QZ); ctrl/⌘-up and -down step the mark outward and inward
                through the ancestors. */
            std::function<void (const std::string& cueId, const std::string& group)> setPreset;
            std::function<void (int direction)> presetStep;

            /*  Into the group's footer, made first if it has none: shift+alt
                drop on the group title. */
            std::function<void (const std::string& cueId, const std::string& group)> moveToFooter;

            /** The same for a group's header, made first if it has none. */
            std::function<void (const std::string& cueId, const std::string& group)> moveToHeader;

            /*  INTO A LIST'S PERSISTENT SECTION, made first if it has none: a
                drop on the persistent band, which is drawn for every list
                (namespace draft §30, S5). */
            std::function<void (const std::string& cueId, const std::string& listId)> moveToPersistent;

            /** One value edited in place: the node's address and the text typed. */
            std::function<void (const std::string& address, const std::string& text)> setValue;

            /*  A BOX OPENED, so the window holds the inspector shut (author,
                2026-09-18: "don't open the inspector on a double click"). */
            std::function<void()> editingBegan;

            /*  A CLICK ON A STEP ROW re-aims at that step's offset into the
                aimed cue (load to time, 2026-09-19): the rows under the cue
                are the moments the list took, and pointing at one is the
                quickest way to say "as it was when that fired". */
            std::function<void (double offset)> reaim;
        };

        CueListComponent (const model::Theme& theme, Actions actions);

        /*  The rows, where the pointer is, and which cues are picked. Cheap
            when none of the three has moved. */
        void show (const model::ShowModel& model, const std::string& standbyId,
                   const std::vector<std::string>& chosenIds);

        void applyTheme (const model::Theme& theme);
        void revealCue (const std::string& id);

        /** Whether a double-click may open a cell for editing, and a row may be
            picked up and dragged: neither while the show is locked. */
        void setEditable (bool editable);

        /** What is typed in an open cell, written to the show and the cell left open: a save asks (proofread 2026-12-28, W10). */
        void commitTyping();

        /*  THE STEPS UNDER THE AIMED CUE, while the window is loading to time
            (author, 2026-09-18: "the cue list items can be spaced vertically
            to show the various intermediary steps"). Rows the model never
            built, inserted under `underCue`'s own row at the next `show`;
            an empty vector takes them out. They are readings, not cues: no
            pick, no drop, no box opens on one. */
        void setSteps (const std::string& underCue, std::vector<model::Row> stepsToShow);

        /*  The row the standby mark is drawn on, and the cue a row is - as
            drawn, steps and landing lines counted. Public for a test. */
        int standbyRowShown() const noexcept { return standbyRow; }
        std::string idAtRow (int row) const
        {
            return row >= 0 && row < static_cast<int> (rows.size()) ? rows[static_cast<std::size_t> (row)].id : std::string {};
        }

        /*  WHAT STANDING ELSEWHERE IN THE UNDO HISTORY CHANGED (2026-09-19):
            the cues that read differently from when the panel opened, and
            the ones that were not there. Marked on their rows while the
            panel is up; empty takes the marks off. */
        void setDiff (std::vector<std::string> changedIds, std::vector<std::string> addedIds);

        /*  HOW READY EACH CUE IS FOR GO (namespace draft §48, AAM): a mark per
            cue identifier, in a cell of its own beside the kind. At tick rate,
            so only the rows whose mark moved are asked to paint. */
        void setReadiness (std::map<std::string, model::Mark> marks);

        /*  THE FLAGGED CUES (namespace draft §63, ALQ), by identifier, read
            every pass: a flag is a state row and moves no revision, so the
            rows are not built again for one. A flag left of the kind of each,
            and only the rows whose flag came or went are asked to paint. */
        void setFlags (std::set<std::string> flaggedNow);

        /*  WHAT THE POINTER IS AND HOW IT MOVES, in sentences (namespace draft
            §97): the heading glyph's tooltip and the card a click on it
            opens. One place, so the two cannot come to say different things. */
        static juce::String pointerWords();

        /*  AND WHAT THE HEADING SAYS WHILE NOTHING IS PARKED, across the
            name column's heading - gone the moment a cue is. */
        static juce::String noStandbyWords();

        /** The glyph over the gutter, which carries the tooltip and opens the card. */
        juce::Component& pointerHeadingForTest() noexcept { return pointerHeading; }

        void paint (juce::Graphics& g) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress& key) override;

        /*  OPENS F'S LATCH once F is up: the Shell hands every key's release
            here, as it does the transport's for F9. */
        bool keyStateChanged (bool isKeyDown) override;

    private:
        int getNumRows() override;
        juce::String getTooltipForRow (int row) override;
        void paintListBoxItem (int row, juce::Graphics& g, int width, int height,
                               bool rowIsSelected) override;
        void listBoxItemClicked (int row, const juce::MouseEvent& event) override;
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent& event) override;
        void backgroundClicked (const juce::MouseEvent& event) override;

        /*  THE RIGHT-CLICK'S MENU: cut, copy and paste as three pictures, and
            for a cue (`cueId`, empty off one) the lines that fire it. `picked`
            is whether anything is picked now - said by the caller, since what
            this list holds as picked arrives a pass after a pick. */
        void popUpMenu (const std::string& cueId, bool picked);

    public:
        /*  THE LINES OF model/RowMenu.h AS A MENU, added to `menu`: a line under
            a title goes in the submenu of that name, a ticked line is ticked,
            a greyed sentence takes no click. A line to click answers with its
            place in `lines` plus `firstId`. Apart from showing it, so a test
            can look at what would be shown. */
        static void addRowMenuLines (juce::PopupMenu& menu, const std::vector<model::RowMenuLine>& lines,
                                     int firstId);

        /*  Where the window's lines begin among the menu's answers: 1 is the
            three pictures, and nought is JUCE's "closed without a click". */
        static constexpr int firstRowMenuId = 100;

    private:

        /*  ROWS `first` TO `last` BROUGHT INTO VIEW, as few rows scrolled as
            that takes; a span taller than the window is shown from `first`. */
        void revealRows (int first, int last);

        /*  EDITING IN PLACE (author, 2026-09-18): a double-click on the
            number, the name or one of the three times opens a box over that
            cell. Enter or a click elsewhere commits and dismisses; Esc
            cancels - inside the box, so PANIC never hears it; the arrows
            commit and move to the neighbouring cell, up and down through the
            cues, left and right along the row. One box, moved about, added to
            the list's own scrolling surface so it rides with the rows. */
        struct Cells
        {
            juce::Rectangle<int> number, name, preWait, duration, postWait;
        };

        Cells cellsFor (const model::Row& entry, int width, int height) const;
        model::EditCell cellAt (const model::Row& entry, int x, int width, int height) const;
        juce::Rectangle<int> rectOf (const Cells& cells, model::EditCell cell) const;

        /** Opens a cell, or says why it cannot be written. */
        void openCell (int row, model::EditCell cell);
        void beginEdit (int row, model::EditCell cell);
        void placeEditor();
        void commitEdit();
        void writeEdit();
        void cancelEdit();
        void moveEdit (int rowStep, int cellStep);
        bool editing() const noexcept { return editRow >= 0; }

        class CellEditor final : public juce::TextEditor
        {
        public:
            explicit CellEditor (CueListComponent& ownerToUse) : owner (ownerToUse) {}
            bool keyPressed (const juce::KeyPress& key) override;

        private:
            CueListComponent& owner;
        };

        bool isInterestedInFileDrag (const juce::StringArray& files) override;
        void fileDragEnter (const juce::StringArray& files, int x, int y) override;
        void fileDragMove (const juce::StringArray& files, int x, int y) override;
        void fileDragExit (const juce::StringArray& files) override;
        void filesDropped (const juce::StringArray& files, int x, int y) override;

        /*  THE ROW DRAG. The list starts it (`getDragSourceDescription` names
            the cue), the shell carries it, and this pane is where it lands:
            the same rows, the same feedback shapes a dropped file uses - a
            line under for "after", the whole row lit for "on". */
        juce::var getDragSourceDescription (const juce::SparseSet<int>& rowsToDescribe) override;
        bool isInterestedInDragSource (const SourceDetails& details) override;
        void itemDragEnter (const SourceDetails& details) override;
        void itemDragMove (const SourceDetails& details) override;
        void itemDragExit (const SourceDetails& details) override;
        void itemDropped (const SourceDetails& details) override;

        /** What letting go of the dragged row at this point would do. */
        model::Drop dropAt (const SourceDetails& details, int& rowOut, int* depthOut = nullptr) const;

        /*  The level the pointer's x is over, counted as the rails are: nought
            left of the first rail's column, one over it, and so on - what
            chooses how far out a drop at the end of a group lands. */
        int depthUnder (int x) const noexcept;
        const model::Row* rowById (const std::string& id) const;

        /*  A dragged DERIVED header line carries the cue's id behind this
            prefix, so the drop knows it is moving the mark and not the cue. */
        static constexpr const char* presetLinePrefix = "preset:";
        static bool isPresetLine (const SourceDetails& details);
        static std::string draggedIdOf (const SourceDetails& details);

        int rowUnder (int y) const;

        /*  A CUE'S ROW IN THIS LIST, as drawn: the Load to Time steps and a
            drag's landing lines spliced in count, where ShowModel::indexOf
            counts the model's rows alone (audit 2026-12-02, B6). -1 when it
            is not drawn. */
        int rowIndexOf (const std::string& id) const;

        /*  The standby's and the open box's rows found again, after a splice
            that did not go through show(). */
        void refreshRowIndices();

        /*  How far down the row under `y` the pointer is, 0 at its top and 1
            at its bottom: what tells "on" from "after", for a row and a file. */
        double fractionDown (int y) const;

        /*  WHERE THE RAILS STAND, asked in one place because four kinds of row
            draw the same shape and the shape only holds if they agree: a
            contained row draws the rule down its left, a container starts that
            rule under itself, the last row inside turns it right, and a
            section's band carries it through. They disagreed once - a band sat
            one indent right of the rows it headed, because a section's members
            share their band's depth and the band was measuring as though they
            were one deeper (author, 2026-09-18: "the expanded bracket is not
            always well aligned"). */
        int railsOrigin() const noexcept;
        int railAt (int level) const noexcept;
        void paintRails (const model::Row& entry, int row, juce::Graphics& g, int height);
        void paintBand (const model::Row& entry, int row, juce::Graphics& g, int width, int height);

        /*  THE COLUMN LABELS, drawn by this component and not by the list, so
            they stay put while the rows scroll under them (author,
            2026-09-18: "we're missing Pre/Duration/Post for the column labels
            at the top of the cuelist. These should stay visible when
            scrolling"). Laid out from the same three widths the rows use, so
            a label and its column cannot come apart. */
        void paintHeadings (juce::Graphics& g, juce::Rectangle<int> area);
        int headingHeight() const noexcept;

        /*  THE GUTTER'S OWN GROUND (namespace draft §97), laid on every kind
            of row right after its ground, so the column runs unbroken down
            the list and the washes still paint over it. */
        void paintGutterGround (juce::Graphics& g, int height) const;

        /*  THE POINTER COLUMN'S HEADING (namespace draft §97, the author's
            AXG-AXH): the standby's ▶ over the gutter, a tooltip on the hover
            and a card on a click, saying what the pointer is and how it
            moves. A component of its own because a ListBox's tooltip is asked
            per row, never per column, and the heading is not a row. */
        class PointerHeading final : public juce::Component,
                                     public juce::SettableTooltipClient
        {
        public:
            void setTheme (const model::Theme& themeToUse);
            void paint (juce::Graphics& g) override;
            void mouseUp (const juce::MouseEvent& event) override;

        private:
            model::Theme theme;
        };

        Actions actions;
        model::Theme theme;
        juce::ListBox list { "cues", this };
        PointerHeading pointerHeading;

        /*  A COPY, not a pointer into the model: the model is rebuilt whole
            when the show moves, and a view holding references into the vector
            it replaces is the oldest bug in this shape. Copying five hundred
            rows happens at show-change rate, which is when somebody typed - so
            the cost is paid where nobody can feel it. */
        std::vector<model::Row> rows;

        /** The step rows to insert, and under which cue; a counter so `show` notices a change. */
        std::string stepsUnder;
        std::vector<model::Row> steps;
        std::uint64_t stepsVersion = 0;
        std::uint64_t drawnSteps = 0;

        void paintStep (const model::Row& entry, juce::Graphics& g, int width, int height);

        std::vector<std::string> changedIds;
        std::vector<std::string> addedIds;
        std::map<std::string, model::Mark> readiness;
        std::set<std::string> flagged;

        /*  ONE FLAG PER KEY-DOWN: JUCE repeats a held key's `keyPressed`, and
            a held F would flag and unflag the picked cues as fast as it
            repeated. Shut by the first press, opened by `keyStateChanged`. */
        bool flagKeyDown = false;

        /*  AND ONE GO PER SPACE (audit 2026-12-24, A49), the latch the
            transport strip shares: see KeyOnce.h. */
        juce::SharedResourcePointer<KeyOnce> goKey;

        /*  WHAT THE LAST CLICK ON A ROW DID (the author, 2026-10-24): picked a
            cue, so the plain arrows step the pick while the show is open for
            editing, or parked the pointer, so they move the standby - which
            is what they do before any click, and always under the lock. */
        bool arrowsPick = false;
        std::string standby;
        int standbyRow = -1;

        /*  WHETHER THE HEADING SAYS "no standby" (§97): nothing parked, the
            list not a cart, and some row that could take the pointer. */
        bool cart = false;
        bool parkable = false;
        bool hintsNoStandby() const noexcept;
        std::vector<std::string> chosen;     ///< the picked cues, as the selection holds them
        bool isChosen (const std::string& id) const;

        CellEditor editor { *this };
        /*  The last plain click, for counting a double-click across a relayout
            (see listBoxItemClicked). */
        std::string lastClickId;
        model::EditCell lastClickCell = model::EditCell::none;
        juce::uint32 lastClickAt = 0;

        int editRow = -1;
        model::EditCell editCell = model::EditCell::none;
        std::string editId;                  ///< the cue the open box is about, so a rebuild can follow it
        std::string editAttribute;
        std::string editOpenedWith;     ///< what the box showed as it opened (audit 2026-12-26, B164)
        bool editable = true;
        /*  THE GROUP WHOSE EMPTY BANDS ARE SHOWING, while a drag is over it
            (author, 2026-09-22: "showing temporarily the bands while dragging
            over a group might be best"; 2026-10-17: "It should appear when
            hovering inside the bounds of the group not just the top line").
            Empty the rest of the time, which is every moment nobody is
            dragging. `bandsWithHeader`: the header's band too, which only the
            group's title row asks for. */
        std::string bandsFor;
        bool bandsWithHeader = false;

        /*  `bandsFor` and every group it sits in, innermost first: each shows its
            empty footer (namespace draft §84), and the bands stay while the hand
            is anywhere inside the outermost. */
        std::vector<std::string> bandsChain;

        /*  Grows `rows` the empty bands of `groupId` - its footer, and its
            header when `withHeader` - or takes them away again. */
        void showEmptyBands (const std::string& groupId, bool withHeader);

        /** Whether drawn row `row` lies inside the outermost group of `bandsChain`: its title, what it holds, its bands. */
        bool insideBandsGroup (int row) const;

        /*  The empty footers of `groupId` and every group it sits in, added to
            what shows and to `bandsChain` (§84); a band's existence, and one made. */
        void growFooters (const std::string& groupId);
        bool hasBand (const std::string& groupOf, model::Section which) const;
        static model::Row emptyBand (const std::string& groupOf, int depth, model::Section which, const char* word);

        /*  THE EMPTY LINES AT THE TWO ENDS OF THE LIST, while a cue is dragged
            (the author, 2026-10-19: "show an empty line at the top or bottom
            when at the end of the list so it's easier to drag a cue in the
            first or last position"; namespace draft §92). The last one is
            there for the whole drag: it goes after everything, so nothing
            moves. The first one opens under the persistent band only while the
            hand is at the top - over the band or the headings - since it pushes
            every row below it down by one; once open it stays while the hand
            is over the band, the line or the row it pushed down.
            `over` is the drawn row under the pointer, -1 for none, and `above`
            whether the pointer is over the headings, above every row. */
        static constexpr const char* landingFirstKey = "landing/first";
        static constexpr const char* landingLastKey = "landing/last";
        void showLandings (int over, bool above);
        void removeLandings();
        int landingRow (bool first) const;
        int firstLandingPlace() const;
        static model::Row landing (bool first);

        /*  THE LIST SCROLLS WHILE A HAND HOLDS A CUE AT ITS TOP OR ITS BOTTOM
            EDGE (§92), within a row of it, faster the nearer the edge - asked
            by the drag's timer, so a hand held still at the edge keeps it
            going. Whether it moved. */
        bool scrollWhileDragging();

        /*  WHAT A DRAG IS DOING, re-asked while the hand holds still.

            A drag carries no modifiers of its own, so `dropAt` reads the
            keyboard's live state - and it is only called when the POINTER
            moves. Hold a cue over a group and press alt and nothing happened
            until the hand twitched, which reads as the modifier not working at
            all (author, 2026-09-22: "the drag operation didn't work at first
            (alt and shift+alt modifiers)"). So while a drag is over this list
            the answer is re-asked on a timer from the last position the
            pointer was at, and a changed modifier lands without a twitch.
            The same timer scrolls the list at its edges (`scrollWhileDragging`). */
        void timerCallback() override;

        SourceDetails lastDrag { juce::var(), nullptr, {} };
        juce::ModifierKeys lastMods;

        int dropRow = -1;            ///< the row a file drag is over, or -1

        /*  THE DEPTH THE DRAGGED CUE WOULD LAND AT, where the line under
            `dropRow` starts (2026-09-25): the row's own, or further out when
            the hand has moved left to take the cue out of the groups that row
            ends. -1 draws the line the whole width, as a dropped file's is. */
        int dropDepth = -1;
        bool dropWouldInsert = false;   ///< whether letting go really inserts after that row
        bool dropWouldLink = false;  ///< whether letting go there names a cue's file, or lands ON the row

        /*  WHETHER LETTING GO THERE POOLS THE DRAGGED CLIP WITH THE ROW (namespace
            draft §168): drawn as a frame within a frame round the row, never as
            the line "after" draws - a shape of its own beside its tone (§4.8). */
        bool dropWouldPool = false;

        /*  WHICH OF THE FOUR THINGS LETTING GO WOULD DO, as a theme token
            (`model::dropTone`). A dropped FILE keeps the plain one: naming a
            cue's file is the only thing a file landing on a row can mean, so
            there is nothing for a colour to tell apart. */
        std::string dropTone = "drop-into";

        /*  THE REFUSAL LAST SAID WHILE A DRAG WAS IN THE AIR (namespace draft
            §30, S5): a cue the persistent section would ignore, held over it.
            Kept so the sentence is said once as the hand arrives and taken back
            when it moves somewhere that has nothing to say, rather than left at
            the foot under a drop that is no longer refused. */
        std::string refusalSaid;
        std::size_t drawnWalk = 0;
        std::string drawnList;

        int rowHeight() const noexcept;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CueListComponent)
    };
}

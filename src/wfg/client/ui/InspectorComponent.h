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
    The inspector: one cue's parameters, and the only place this client types.

    EVERY CONTROL IS BUILT FROM THE NODE and none of them from a table of field
    names: the type tags decide whether it is a switch or a box, the range
    decides its bounds, the closed set of values decides that it is a choice,
    and the description is what it says when somebody hovers it. That is
    §14.2's generic inspector, and it is what lets a row added to the parameter
    table appear here with no line written in this file.

    A COMMIT IS ONE `node.set` AND NOTHING ELSE. Typing changes nothing until
    the field is left or Return is pressed - the page learned that the hard way
    (a save sent from inside a field wrote the show WITHOUT the value still
    being typed) - and what goes out is the address the node carries, never one
    assembled here.

    WHAT IS BEHIND THE FOLD is whatever the engine is reporting rather than
    what anybody decided: read-only rows, by their own ACCESS and never by
    name. The author asked for that on the page in those terms, and a row that
    becomes writable leaves the fold by itself.
*/

#include <wfg/client/model/Icons.h>
#include <wfg/client/model/Inspector.h>
#include <wfg/client/model/Theme.h>
#include <wfg/client/ui/Icons.h>
#include <wfg/client/ui/TypedBox.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::ui
{
    /*  WHAT A SOUND TRIGGER HEARS, AND ITS TWO LEVELS (namespace draft §168):
        a level bar from -60 to 0 dB, the follower's level filled in, the part
        above the start level in a second shade - and two marks, a solid tick
        where a rising sound presses and a hollow, dashed one where it is ready
        again. Shapes and places, never a colour alone (§4.8): the numbers are
        the rows beside it, and a mark says its own on hover.

        A MARK DRAGGED IS ONE WRITE, on letting go, as a waveform's handle is
        (§55.9): one step to undo per drag. The reset is kept at or under the
        start while it is dragged, and the start at or over the reset - a reset
        above the start is a problem the engine says (BRF), never one a drag
        makes. The level dragged to is shown until the show says it back. */
    class SoundMeterComponent final : public juce::Component,
                                      public juce::TooltipClient
    {
    public:
        explicit SoundMeterComponent (const model::Theme& theme);

        static constexpr double floorDb = -60.0;
        static constexpr double topDb = 0.0;

        enum class Mark { none, start, reset };

        /** What the show says now: the meter, the two levels, and whether the row means anything. */
        void show (double levelNow, double startSaid, double resetSaid, bool isLive);

        double meterDb() const noexcept { return meter; }
        double startDb() const noexcept { return start; }
        double resetDb() const noexcept { return reset; }

        /*  WHERE A LEVEL IS DRAWN, and the level a place stands for - whole
            half decibels, inside the scale. */
        float xOf (double db) const;
        double dbAt (float x) const;

        /** The mark a press at `x` would take, or none: the nearer, within a few pixels. */
        Mark markNear (float x) const;

        /*  A PRESS, A DRAG AND A LETTING GO: what the mouse forwards to, and
            what a test drives without inventing a mouse event. `pressAt` says
            whether a mark was taken. */
        bool pressAt (float x);
        void dragTo (float x);
        void letGo();

        /** A mark dragged to a level: once a drag, on letting go, and only when it moved. */
        std::function<void (Mark mark, double db)> onCommit;

        void paint (juce::Graphics& g) override;
        void mouseDown (const juce::MouseEvent& event) override;
        void mouseDrag (const juce::MouseEvent& event) override;
        void mouseUp (const juce::MouseEvent& event) override;
        void mouseMove (const juce::MouseEvent& event) override;
        juce::String getTooltip() override;

    private:
        const model::Theme& look;
        double meter = -120.0, start = -20.0, reset = -30.0;
        bool live = true;

        Mark held = Mark::none;
        bool moved = false;

        //  A level let go of, shown until the show says it back - or a second and a half has gone.
        Mark sent = Mark::none;
        double sentDb = 0.0;
        juce::uint32 sentAt = 0;

        juce::Rectangle<float> barArea() const;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoundMeterComponent)
    };

    class InspectorComponent final : public juce::Component
    {
    public:
        struct Actions
        {
            /** One committed field: the node's own address, and the text typed into it. */
            std::function<void (const std::string& address, const std::string& text)> set;

            /*  ONE FIELD COMMITTED OVER SEVERAL CUES (namespace draft §30.11):
                every picked cue's own address for the row, and the one text -
                one gesture, so one `node.setMany`, one step to undo. */
            std::function<void (const std::vector<std::string>& addresses, const std::string& text)> setAll;

            /*  SEVERAL ROWS AS ONE GESTURE, each its own value: an OSC cue's
                target menu moving the cue and every further message to one
                device (namespace draft 45), one `node.setMany`. */
            std::function<void (const std::vector<std::pair<std::string, std::string>>& writes)> setMany;

            /*  What a choice on an OSC cue's target writes beside the cue's own
                address (namespace draft §88): asked when the choice is made, of
                the tree as it is then. */
            std::function<std::vector<std::pair<std::string, std::string>> (const model::Field& target,
                                                                            const std::string& choice)> alongside;

            /*  ASKS THE MACHINE FOR A FILE, which is the one thing a
                browser cannot do (decision Y) and so the one control here
                that is the desktop's alone. It is an ACCELERATOR and never a
                sole route: the same field takes a typed name and sends the
                same `node.set`, which is what keeps §14.16's third rule. */
            std::function<void (const std::string& cueId)> chooseFile;

            /*  THE MOVIE'S WAY TO HAP (§39): the button beside its file, pressed
                - the window answers with the Show menu's own list, under it. */
            std::function<void (const std::string& cueId, juce::Component& under)> convertToHap;

            /*  A FIELD THAT NAMES A CUE, committed as typed: a number, a name
                or an identifier. The window resolves it to the identifier the
                document stores and says so when it cannot. Every picked cue's
                address for the row, one for one cue - written as one gesture. */
            std::function<void (const std::vector<std::string>& addresses, const std::string& text)> setCueRef;

            /*  OPENS THE PANEL AT THE FOOT on this cue, named by the subject
                the field carries. The inspector does not know what a foot
                panel is and must not: it passes on a word and a cue, and the
                window turns the pair into a `Subject`. */
            std::function<void (const std::string& cueId, const std::string& subject)> openPanel;

            /** Picks nothing, which is what closes this panel. */
            std::function<void()> close;

            /*  A CLICK OR A TOUCH ON A NUMBER puts it on the surfaces' master
                dial (author, 2026-09-26), by the address the node gave. */
            std::function<void (const std::string& address)> dial;

            /*  THE KEY LINE (namespace draft §74): a key chosen for the cue -
                written to its key trigger's row when it has one (`address`),
                made with one otherwise - and the key taken away. */
            std::function<void (const std::string& cueId, const std::string& address, const std::string& key)> setKey;
            std::function<void (const std::string& triggerId)> clearKey;

            /*  A STREAM DECK KEY LEARNT TOO (namespace draft §104): told the cue
                when the Key line starts listening, and nothing when it stops. */
            std::function<void (const std::string& cueId)> learnDeckKey;

            /*  THE SOUND DRAWER (namespace draft §168): a source chosen on a
                cue with no sound trigger yet makes one listening to it. Its
                cross takes the trigger away through `clearKey`, the same door
                the Key line's does - a trigger deleted as any object is. */
            std::function<void (const std::string& cueId, const std::string& source)> makeSoundTrigger;

            /*  A CONTROL BOUND TO A NUMBER (namespace draft §74, BD.11): a
                binding made on its address - for the whole show, or while
                `cueId` runs - and the next control moved learned. The bindings
                already on an address, as their identifiers and what moves them,
                and one taken off. */
            std::function<void (const std::string& address, const std::string& cueId)> bind;
            std::function<std::vector<std::pair<std::string, std::string>> (const std::string& address)> boundTo;
            std::function<void (const std::string& bindingId)> unbind;
        };

        InspectorComponent (const model::Theme& theme, Actions actions);
        ~InspectorComponent() override;

        /** The cue to show. Cheap when it is the one already drawn. */
        void show (const model::Inspection& inspection);

        void applyTheme (const model::Theme& theme);

        /*  WHICH PANEL THE FOOT HAS OPEN AND ON WHICH CUE, by the subject's
            word: the panel bar's button for it is lit while it is this cue's
            (author, 2026-09-30: the toggles "at the top"). Empty for none. */
        void showFoot (const std::string& subject, const std::string& cueId);

        /*  THE NUMBER THE MASTER DIAL TURNS, as the tree says: its line wears
            a dial before its name and a frame round its value - a mark and a
            line, never a colour alone (§4.8). Empty marks nothing. */
        void showDial (const std::string& address);

        /*  THE RIGHT-CLICK ON A NUMBER (namespace draft §74, BD.11): what it
            offers - a control bound to it, and the bindings on it taken off -
            for a number of one cue that the dial could take; nothing for
            anything else. Shown by the right-click; public for the suite. */
        std::optional<juce::PopupMenu> bindMenuFor (const juce::Component* hit);

        /*  WHETHER THE FILE ROW OFFERS "-> HAP", and in what words: a movie
            played as a preview, or one converting ("HAP 42 %"). The window
            works it out; the panel only draws it (§39). */
        struct HapOffer
        {
            bool shown = false;
            juce::String words { juce::CharPointer_UTF8 ("\xe2\x86\x92 HAP") };
            juce::String tooltip;
        };

        void showHap (const HapOffer& offer);

        void paint (juce::Graphics& g) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent& event) override;
        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;

        /*  WHILE THE KEY LINE IS LISTENING, every key is its (namespace draft
            §74): the next one is the cue's key, Esc lets it go, and a key the
            show keeps is refused in words. Otherwise nothing is taken here. */
        bool keyPressed (const juce::KeyPress& key) override;

        /*  THE KEY LINE'S BUTTON PRESSED: what its click does, and what a test
            drives. Then `keyPressed` takes the next key. */
        void listenForKey();

        /** Whether the key line is waiting for a key. */
        bool listeningForKey() const noexcept { return keyListener != nullptr; }

        /*  WHAT IS BEING TYPED IN A LONG BOX - a cue's notes - WRITTEN NOW, TO
            THE CUE IT WAS TYPED FOR (audit 2026-12-24, A52; namespace draft
            §184). Such a box writes when the keys leave it. When the panel was
            pointed at another cue without that happening - a cue made from the
            Mac's own menu bar, which takes no focus - the text was still in
            the box, and its let-go wrote it to the new cue; and a save meanwhile
            saved a show without it. Called before the panel changes cue and
            before a save; it writes nothing that is not being typed. */
        void commitTyping();

        /*  A PRESS THAT LANDED ON `hit`: what mouseDown forwards to, and what a
            test drives without inventing a mouse event. */
        void pressedOn (const juce::Component* hit);

        /*  THE WHEEL OVER A NUMBER (namespace draft §74, AQP): what a value's
            box forwards its wheel to, and what a test drives. `deltaY` in
            JUCE's units, `fine` with Shift held. True when the box keeps the
            wheel - it turned the number, or holds part of a notch towards it -
            and false when the panel should scroll instead. `pointer` is where
            the pointer is on the screen; given, a box the panel scrolled under
            a pointer that has not moved since is passed by. */
        bool wheeledOn (const juce::Component* hit, float deltaY, bool fine,
                        std::optional<juce::Point<float>> pointer = std::nullopt);

        /*  THE PANEL SCROLLED, with the pointer at `pointer` on the screen and
            at `atMs` on the millisecond counter: what a wheel no box took
            records, and what a test drives to stand for a scroll. */
        void scrolledUnder (juce::Point<float> pointer, double atMs);

        /*  THE SOUND DRAWER'S METER (namespace draft §168), the `which`-th of
            those drawn, or null - for the suite, which drags its marks. */
        SoundMeterComponent* soundMeter (std::size_t which = 0) const;

    private:
        struct Line;
        class NumberBox;

        /*  THE BOX BEING TYPED IN, carried over a rebuild of the same cue's rows:
            its row, what it holds, what was last written from it. */
        struct OpenBox
        {
            std::string row;
            std::size_t nth = 0;
            typedBox::Kept box;
            std::string written;
            typedBox::Answer<std::string> answer;
        };

        std::optional<OpenBox> openBox() const;
        void openAgain (const OpenBox& open);

        /*  THE WHEEL'S OWN STATE. What it last wrote and when, so a notch
            builds on the one before it while the poll has not yet brought that
            back; what is left of a notch; and when and under which point of
            the screen the panel last scrolled, so a scroll passing over a box
            keeps scrolling, however long it pauses, until the pointer moves. */
        static constexpr double wheelHoldMs = 1000.0;
        static constexpr double scrollLatchMs = 400.0;
        static constexpr float pointerStillPx = 4.0f;
        std::string wheelAddress;
        double wheelValue = 0.0;
        double wheelAtMs = -1.0e9;
        double scrolledAtMs = -1.0e9;
        std::optional<juce::Point<float>> scrolledWhere;
        float wheelCarried = 0.0f;
        bool wheelTaken = false;

        /*  THE KEY LINE LISTENING, or null; and what it says while it does. */
        Line* keyListener = nullptr;
        std::string listenedFrom;      // what the Key line showed when it began to listen (§104)
        void stopListening();
        static juce::String keyWords (const model::Field& field);

        /*  A DRAWER'S HEAD: its twist, its icon, its name, and while it is
            shut how many rows are in it. Pressing it opens or shuts it. */
        class DrawerHead;

        /** A line's name, with the dial's mark when the dial is on it. */
        juce::String nameOf (const model::Field& field) const;
        void markDial();
        std::string dialed;
        HapOffer hapOffer;

        void rebuild (const model::Inspection& inspection);
        void layOut();

        /*  EACH METER TOLD WHAT ITS TRIGGER HEARS AND ITS TWO LEVELS, read off
            the rows beside it as the last refill left them (§168). */
        void showMeters();

        /*  THE DRAWERS (author, 2026-09-30: "we can also make more drawers
            for things"): every block of rows is one, and the details are one
            more. What a hand chose is remembered by the drawer's heading for
            as long as the window is open, so shutting "when" on one cue shuts
            it on the next. A drawer nobody has touched is open - unless every
            row in it means nothing for this cue, like a sampler's rows on a
            cue that is not in a sampler group, which start shut with their
            count showing. The details start shut, as the fold always did. */
        std::map<std::string, bool> drawerChosen;
        std::set<std::string> shutAtFirst;      ///< the blocks that start shut (§136), for the cue drawn
        bool isShut (const std::string& drawer) const;
        void toggleDrawer (const std::string& drawer);

        /** The drawers' shut states as a string, for noticing that a refill changed one. */
        std::string drawerStates() const;

        /*  THE PANEL BAR: one button per panel this cue has at the foot, at
            the head of the inspector and out of the scrolling, lit while its
            panel is open on this cue. Rebuilt only when the set changes. */
        std::vector<std::unique_ptr<IconButton>> panelButtons;
        std::vector<std::string> panelWords;
        std::vector<std::string> panelCues;     ///< the cue each opens on; empty for the inspector's (§47, AAD)
        std::string panelLabels;
        void rebuildPanels (const std::vector<model::Field>& panels, bool several);
        void lightPanels();
        int panelBarHeight() const noexcept;
        std::string footWord, footCue;

        /*  WHAT THE HEAD IS DRAWN WITH beside its words: the cue's icon in its
            kind's accent, and the cue's own colour as a tab, when it has one. */
        model::Icon headIcon = model::Icon::none;
        std::string headAccent;
        std::string headColour;
        void readHead (const model::Inspection& inspection);
        juce::Rectangle<int> headIconBox;

        /** The drawers' states as last laid out, so a refill relays only when one moved. */
        std::string laidDrawers;

        /*  ONE COMMIT, N WRITES: a field over several cues carries every
            cue's address and each is written, which is what a batch edit is
            (§4.11: N decisions). One cue is one write. */
        void commitField (const model::Field& field, const std::string& text);
        void commitCueRef (const model::Field& field, const std::string& text);

        /** What a box shows for a field: its value, or that the cues disagree. */
        static juce::String shown (const model::Field& field);

        /*  Whether the box shows what an empty row stands for rather than a
            value: drawn in the faint ink, and committed unchanged it writes
            nothing. */
        static bool standsIn (const model::Field& field)
        {
            return ! field.mixed && field.value.empty() && ! field.placeholder.empty();
        }

        /*  Which item of a `busRef` menu stands for what the row currently
            says, counting from one as a ComboBox does. Nought when the stored
            identifier is in the menu nowhere - an output deleted out from
            under a cue - which leaves the menu showing nothing rather than
            silently picking the first one. */
        /** A part of an address typed into a path's box, or empty when it is not one. */
        static std::string typedPart (const juce::String& text);
        static int idForChoice (const model::Field& field);

        Actions actions;
        model::Theme theme;

        juce::Viewport viewport;
        juce::Component content;
        juce::Label heading;
        std::unique_ptr<DrawerHead> detailsHead;
        juce::TextButton closeButton { "x" };

        std::vector<std::unique_ptr<Line>> lines;

        //  This `show` pointed the same panel at another cue: its long boxes take that cue's text whoever has the keys (A52).
        bool pointedElsewhere = false;
        std::string drawnCue;

        /*  The cue the panel bar opens on and is lit for: `drawnCue` for one
            cue, the anchor over several (namespace draft §30.11). */
        std::string panelCue;

        /*  THE SHAPE OF THE PANEL AND NOT THE CUE IN IT, which is what stops
            it blinking (author, 2026-09-22: "is there a way so that the
            inspector when being rebuilt doesn't disappear and reappear?").

            Picking one media cue and then another used to tear every row down
            and build it again, because the key was the cue's identifier - and
            two media cues have exactly the same rows, in the same order, with
            different values in them. So the key is the SHAPE: each row's name,
            its control and whether it can be written. Same shape, same panel,
            and the values are set the way a poll sets them.

            The cost is that the lines outlive the cue they were built for, so
            nothing may capture that cue by value - see the buttons, which read
            `drawnCue` when they are pressed rather than remembering it. */
        std::string drawnShape;

        /** The panel's shape, for deciding rebuild against refill. */
        static std::string shapeOf (const model::Inspection&);

        /** What the head says: the cue's name and kind, or that nothing is picked. */
        static juce::String headingFor (const model::Inspection&);
        std::string drawnKind;

        int rowHeight() const noexcept;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InspectorComponent)
    };
}

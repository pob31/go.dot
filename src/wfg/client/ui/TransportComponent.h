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
    The transport: the strip the operator's eye rests on between cues.

    Which show and whether the file holds it, where the clock is, which cue GO
    would fire, what undo would take back, whether the audio is running, and
    the last thing the engine refused - with the gestures that answer each:
    GO, save, revert, undo, redo and the recovery offer; the lock is shown in
    words, and set from the menu.

    It is handed a TransportReading and never a snapshot: the model decides
    what the words are, this decides where they go. A label's setText repaints
    only when the text changed, so at twenty-five passes a second the only
    thing that redraws is the tick.

    COLOUR IS NEVER THE SOLE CARRIER (PRD §4.8). The dirty dot comes with the
    words "unsaved changes", the standby's yellow with "standby in <list>", a
    refusal's red with "error:", the lock's state with the word "locked", Doh!'s
    fading pink with the cue it names, the seconds in its tooltip and a button
    that is disabled once its window is over - and
    every disabled button has a sentence beside it saying which thing is
    unavailable, because a greyed control reports only THAT something is.

    WHAT THIS DOES NOT OFFER. While the show is locked there is no save
    gesture here - not the button and not the accelerator (§9, decision W, as
    reaffirmed 2026-09-17). The engine would accept one; this client does not
    ask, because usually nobody saves a show mid-performance.
*/

#include <wfg/client/model/Problems.h>
#include <wfg/client/model/Theme.h>
#include <wfg/client/model/Transport.h>
#include <wfg/client/ui/Icons.h>
#include <wfg/client/ui/KeyOnce.h>
#include <wfg/client/ui/PressButton.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace wfg::client::ui
{
    class TransportComponent final : public juce::Component,
                                     private juce::Timer
    {
    public:
        /*  One per gesture, each ending in exactly one engine command - which
            is what makes §4.11 structural here rather than aspirational: a
            button that wanted two would have to be two buttons, or one
            command that does not exist yet. */
        struct Actions
        {
            std::function<void()> go;

            /*  PANIC, and Esc: one press is §4.4's graceful abort, a second
                within the window is the immediate one. Which of the two is
                the window's to read (model/Panic.h); this only says a press
                happened. */
            std::function<void()> panic;

            /*  DOH! (PRD §3.32): the last GO taken back. Its own button,
                left of PANIC with a row of air between them, and F9 - once
                per key-down. */
            std::function<void()> doh;

            /*  PAUSE / PLAY (PRD §3.34): `true` holds the show, `false` lets it
                go - what the button's word says, which is the reading's, so a
                press made on a reading a pass behind cannot undo itself. Its
                own button, left of Doh!, and F8 - once per key-down. */
            std::function<void (bool hold)> pause;
            std::function<void()> undo;
            std::function<void()> redo;

            /*  THE SAVE KEY, while the show is not locked: whether anything is
                there to be written is the window's to say, which knows what is
                typed in a box and not yet in the show. */
            std::function<void()> save;
            std::function<void()> revert;
            std::function<void()> recover;
            std::function<void()> discardRecovery;
            std::function<void()> reloadTheme;

            /*  THE PAIR'S BANNER BUTTON (namespace draft §58, RD.11): one of
                the operator's five - "Make this the main", "Take over",
                "Realign", "Take the main's show" - whichever answers the alarm
                the banner says. One command each (model/Pair.h, `eventFor`). */
            std::function<void (model::PairAct)> pair;

            /*  WHAT IS MISSING (namespace draft §64; the author, 2026-10-15:
                "Clicking on one of these icons opens the show settings to the
                relevant tab"): a warning's page, opened; and the missing files'
                warning, which has no page, picking the next cue whose file is
                missing (the author's choice). */
            std::function<void (const std::string& page)> openSettings;
            std::function<void()> revealMissing;
        };

        TransportComponent (const model::Theme& theme, Actions actions);

        /** The reading to show. Cheap when nothing changed. */
        void show (const model::TransportReading& reading);

        /** Fonts and colours from the theme; the window's look-and-feel carries the rest. */
        void applyTheme (const model::Theme& theme);

        /** A sentence for the foot - a theme file's refusal, mostly. Empty clears it. */
        void setNotice (const juce::String& notice);

        /*  WHAT IS MISSING, PAGE BY PAGE (namespace draft §64): a button on the
            title line for each page with a problem - its icon and how many, its
            sentences as its tooltip - which opens Show settings on that page;
            the missing files' button picks the next such cue. The pair's alarm
            is left to its banner. Cheap when nothing changed. */
        void showProblems (const std::vector<model::PageProblems>& pages);

        /*  A NEWER GO.DOT IS OUT (namespace draft §78, ASQ): its words on the
            title line - "Go.dot 1.2.3 is out" - left of the warnings, and what a
            press does. Quiet: the page's colour and never a pop-up, the words
            saying what it is (§4.8). Empty words take it away. */
        void showUpdate (const juce::String& words, std::function<void()> onPress);

        /*  THE RADIO MICS WATCHED (namespace draft §161, BOU): one button on the
            title line, nearest the clock, while any mic is watched - green when
            all are well too (the author, 2026-12-02: "toggled by the global
            warning icon even if it's green") - its shape the worst level's, how
            many beside it, each mic's word in the tooltip. A press opens or
            shuts the radio panel. No mic watched takes it away. */
        void showRadios (model::Icon icon, juce::Colour tone, int count, const juce::String& tooltip,
                         std::function<void()> onPress);

        /** Revert's question, asked before the revert; the button and the menu both come here. */
        void askThenRevert();

        /*  How tall this wants to be, which changes by three rows and a half
            when the recovery banner appears. The shell asks rather than
            assuming, and `onHeightChanged` tells it when to ask again. */
        int preferredHeight() const noexcept;

        std::function<void()> onHeightChanged;

        void paint (juce::Graphics& g) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress& key) override;

        /*  F9 LET GO OPENS DOH!'S LATCH AGAIN (PRD §3.32): JUCE repeats
            `keyPressed` while a key is held, so a held F9 is one Doh!. The
            Shell forwards this as it forwards the presses. */
        bool keyStateChanged (bool isKeyDown) override;

        /*  A REFUSAL FADES (the author, 2026-10-24: "Can the errors reported
            next to the session name fade out after a while. There are some
            that stay for a while and you can['t] tell what caused them or if
            they're stale"): whole for `errorHoldMs`, fading over `errorFadeMs`,
            then gone until another is said - the same one said again too. What
            is still true stays: a save that failed, the audio clock gone. */
        static constexpr juce::uint32 errorHoldMs = 8000;
        static constexpr juce::uint32 errorFadeMs = 2000;

        /** The refusal's age moved on by `ms`, as the clock would, for a test. */
        void ageErrorForTest (juce::uint32 ms);

    private:
        Actions actions;
        model::Theme theme;
        model::TransportReading last;
        bool shownOnce = false;
        bool bannerShowing = false;

        //  What the refusal line said, and when it began to say it; whether it has faded.
        juce::String errorKey;
        juce::uint32 errorSince = 0;
        bool errorFaded = false;
        void timerCallback() override;

        /*  THE PAIR (RD.11): what this computer is, in the author's words
            (AGM), on the title line after the show's name and the lock, and
            nothing when it is not paired; and under the title line, after the
            recovery offer when both are up, the banner for what needs a hand -
            "Two mains!" and "Make this the main", a backup waiting for its main
            and "Take over", a follower not in step and "Realign", a show that
            differs and "Take the main's show" - the engine's own sentence
            (`pair/alarm`), and one button, greyed with the reason in words
            when it would be refused. */
        bool pairShowing = false;

        //  The warnings shown (§64), and their buttons, on the title line before the clock.
        std::vector<model::PageProblems> problemsShown;
        std::vector<std::unique_ptr<IconButton>> problemButtons;

        //  A newer Go.dot (§78), on the title line left of the warnings; null when there is none.
        std::unique_ptr<IconButton> updateButton;

        //  The radio mics watched (§161), nearest the clock; null while none is.
        std::unique_ptr<IconButton> radiosButton;
        model::Icon radiosIcon = model::Icon::none;
        juce::Colour radiosTone;
        std::optional<model::PairAct> pairAct;
        juce::Rectangle<int> pairArea;
        juce::Label pairLabel, pairHeading, pairSentence;
        juce::TextButton pairButton;

        /*  The saved/unsaved line and the undo/redo line both went on the
            author's word (2026-09-18), for the headroom and because a dimmed
            button and a tooltip say the same things where somebody is already
            looking. `statusLabel` carries only the lock word now. */
        /*  NO TICK (author, 2026-09-30: "Do we need to show the ticks?"): a
            counter moving fifty times a second is a reading for whoever is
            debugging the engine, and the log and the tree both carry it. What
            an operator needs from that corner - which clock, at what rate -
            stays. */
        juce::Label showLabel, clockLabel, rateLabel,
                    listLabel, standbyLabel, notesLabel, statusLabel, errorLabel, noticeLabel,
                    dialLabel;
        /*  GO and PANIC, and the banner's two. Save, revert, undo, redo and
            the lock left for the menu (author, 2026-09-18: "we can remove the
            redundant buttons"); their keys stay, and ask the reading. */
        PressButton goButton { "GO" }, panicButton { "PANIC" };
        juce::TextButton recoverButton { "recover" }, discardButton { "discard" };

        /*  DOH! (PRD §3.32; the author, 2026-09-30): to the left of PANIC on
            GO's row - the third level beside the other two, and as far from GO
            as PANIC is - with a row of air between the two since 2026-10-02 (the
            author: "to avoid a total disaster"). It names the GO it would take
            back while the show's window is open, in its own colour, fading as
            the window runs out, and is disabled once it is over (`dressDoh`). */
        PressButton dohButton { "Doh!" };

        /*  PAUSE / PLAY (PRD §3.34; the author, 2026-10-25: "Next to Doh, can
            we add a pause button to hold all actions until toggled back to
            play?"): left of Doh!, the same height, its word the state's -
            "Pause" while the show runs, "Play" while it is held - and its
            ground a colour of its own while held, the word carrying it (§4.8). */
        PressButton pauseButton { "Pause" };

        /*  SPACE'S LATCH, and F8's and F9's, shared with the cue list, which answers Space too (audit
            2026-12-24, A49): a held Space is one GO, whichever of the two
            has the keys and whether or not they change hands meanwhile. */
        juce::SharedResourcePointer<KeyOnce> goKey;

        int rowHeight() const noexcept;
        juce::Rectangle<int> bannerArea() const;

        /** Which of the foot's labels shows: the notice in front of the error while there is one. */
        void settleFoot();

        /*  THE DOH NOTICE (D4): the last Doh's report on the notice's row, cut
            to the row and whole in its tooltip; empty clears it. `dohShown` is
            what it put there, so a newer refusal clears only the report and
            never a sentence set since. */
        void showDohNotice (const juce::String& notice);
        juce::String dohShown;

        /** GO in the audio's colours, and its caption when there is no audio. */
        void dressGo();

        /** Doh! in its own colour while the window is open, fading, then idle and disabled. */
        void dressDoh();
        void dressPause();
        void pressPause();

        /** The pair's words on the title line and its banner, from the reading. */
        void dressPair (const model::PairReading& pair);

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TransportComponent)
    };
}

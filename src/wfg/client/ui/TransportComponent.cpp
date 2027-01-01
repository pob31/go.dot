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

#include <wfg/client/ui/TransportComponent.h>

#include <wfg/client/ui/Look.h>
#include <wfg/client/model/SettingsPages.h>

#include <wfg/engine/plugin/ChildLaunch.h>

#include <initializer_list>
#include <optional>
#include <string>
#include <utility>

namespace wfg::client::ui
{
    namespace
    {
        juce::String text (const std::string& s) { return juce::String (s); }

        /*  WHAT THE BANNER SAYS, and it is the question itself rather than a
            heading over two buttons - which is why neither button asks again
            (the page makes the same argument for its own banner). Shorter than
            the page's: a window has less room than a tab, and the sentences
            that survive are the ones that say what each button DOES. */
        constexpr const char* recoveryText =
            "Unsaved work was found beside this show. An earlier session ended before anybody "
            "saved it, and the engine kept it in the bundle's recovery folder rather than in the "
            "show file.\n"
            "Recover puts that work on screen, changes made here included, and leaves it unsaved. "
            "Discard deletes it for good and changes nothing on screen. Until one is chosen both "
            "are kept, and saving the show does not count as an answer.";
    }

    TransportComponent::TransportComponent (const model::Theme& themeToUse, Actions actionsToUse)
        : actions (std::move (actionsToUse)), theme (themeToUse)
    {
        for (auto* label : { &showLabel, &clockLabel, &rateLabel,
                             &listLabel, &standbyLabel, &notesLabel, &statusLabel, &errorLabel,
                             &noticeLabel, &dialLabel, &pairLabel })
        {
            label->setJustificationType (juce::Justification::centredLeft);
            label->setMinimumHorizontalScale (1.0f);
            addAndMakeVisible (label);
        }

        for (auto* label : { &clockLabel, &rateLabel })
            label->setJustificationType (juce::Justification::centredRight);

        /*  NO BUTTON TAKES THE KEYBOARD, so Space stays this component's. A
            focused button would turn Space into a second route to whichever
            one the focus happened to be resting on - which on this strip could
            be `revert`. */
        struct { juce::TextButton* button; std::function<void()>* action; } wiring[]
        {
            { &goButton,      &actions.go },
            { &panicButton,   &actions.panic },
            { &dohButton,     &actions.doh },
            { &recoverButton, &actions.recover },
            { &discardButton, &actions.discardRecovery },
        };

        for (auto& [button, action] : wiring)
        {
            button->setWantsKeyboardFocus (false);
            button->onClick = [action] { if (*action) (*action)(); };
            addAndMakeVisible (button);
        }

        //  Pause / Play sends what its word says (PRD §3.34).
        pauseButton.setWantsKeyboardFocus (false);
        pauseButton.onClick = [this] { pressPause(); };
        addAndMakeVisible (pauseButton);
        /*  THE PAIR'S BANNER (RD.11): hidden until the engine says something
            needs a hand, its button pressing whichever of the operator's five
            the banner is about - and, like every button here, never the
            keyboard's. */
        for (auto* label : { &pairHeading, &pairSentence })
        {
            label->setMinimumHorizontalScale (1.0f);
            addChildComponent (label);
        }

        pairHeading.setJustificationType (juce::Justification::centredLeft);
        pairSentence.setJustificationType (juce::Justification::topLeft);

        pairButton.setWantsKeyboardFocus (false);
        pairButton.onClick = [this] { if (pairAct.has_value() && actions.pair) actions.pair (*pairAct); };
        addChildComponent (pairButton);

        /*  THE TWO PRESSED WITHOUT LOOKING ARE READ FROM FURTHEST AWAY
            (author, 2026-09-18): GO at twice the button type, PANIC at one and
            a half. */
        goButton.getProperties().set (Look::fontScale(), 2.0);
        panicButton.getProperties().set (Look::fontScale(), 1.5);

        /*  Doh! a little larger than the type: pressed in a hurry too, but
            read before it is pressed - it names the GO it would take back. */
        dohButton.getProperties().set (Look::fontScale(), 1.2);
        pauseButton.getProperties().set (Look::fontScale(), 1.2);

        setWantsKeyboardFocus (true);
        applyTheme (theme);
    }

    int TransportComponent::rowHeight() const noexcept
    {
        return juce::roundToInt (theme.row * theme.type);
    }

    void TransportComponent::applyTheme (const model::Theme& themeToUse)
    {
        theme = themeToUse;

        const auto ink = Look::colour (theme, "ink");
        const auto dim = Look::colour (theme, "ink-dim");
        const auto faint = Look::colour (theme, "ink-faint");

        showLabel.setFont (Look::font (theme, 16.0f));
        showLabel.setColour (juce::Label::textColourId, ink);

        for (auto* label : { &clockLabel, &rateLabel })
        {
            label->setFont (Look::font (theme, 13.0f));
            label->setColour (juce::Label::textColourId, dim);
        }

        listLabel.setFont (Look::font (theme, 13.0f));
        listLabel.setColour (juce::Label::textColourId, faint);

        standbyLabel.setFont (Look::font (theme, 22.0f));
        standbyLabel.setColour (juce::Label::textColourId, Look::colour (theme, "standby"));

        /*  THE NOTES BESIDE THE NAME, in the reading colour and not the
            standby's: what to look out for before GO, wrapped over the two
            rows the name has, since this is the field that is written long. */
        notesLabel.setFont (Look::font (theme, 13.0f));
        notesLabel.setColour (juce::Label::textColourId, Look::colour (theme, "ink-dim"));
        notesLabel.setJustificationType (juce::Justification::topLeft);
        notesLabel.setMinimumHorizontalScale (1.0f);

        /*  PANIC IN THE REFUSAL'S RED, and the word on it carries the meaning
            (§4.8): the colour is for the hand that already knows. The tooltip
            says both levels, because the second is the one nobody reads about
            first. */
        panicButton.setColour (juce::TextButton::buttonColourId, Look::colour (theme, "failed"));
        panicButton.setTooltip ("Esc: every cue stops and the footers run. "
                                "Esc again within a second: everything is dropped, no footers.");

        statusLabel.setFont (Look::font (theme, 13.0f));
        statusLabel.setColour (juce::Label::textColourId, dim);

        dialLabel.setFont (Look::font (theme, 13.0f));
        dialLabel.setColour (juce::Label::textColourId, dim);
        dialLabel.setJustificationType (juce::Justification::centredRight);
        dialLabel.setTooltip ("What the surface's master dial turns: the number last clicked or "
                              "touched here. The dial's click lets go; its double click puts the "
                              "number back to its default.");

        errorLabel.setFont (Look::font (theme, 13.0f));
        errorLabel.setColour (juce::Label::textColourId, Look::colour (theme, "failed"));

        noticeLabel.setFont (Look::font (theme, 13.0f));
        noticeLabel.setColour (juce::Label::textColourId, Look::colour (theme, "waiting"));

        /*  WHAT THIS COMPUTER IS, in the reading ink and a word, never a
            colour alone (§4.8); the banner's heading in the banner's own
            colour, set with the banner (`dressPair`), and its sentence in the
            colour the recovery offer is written in. */
        pairLabel.setFont (Look::font (theme, 13.0f));
        pairLabel.setColour (juce::Label::textColourId, ink);
        pairHeading.setFont (Look::font (theme, 15.0f).boldened());
        pairSentence.setFont (Look::font (theme, 12.0f));
        pairSentence.setColour (juce::Label::textColourId, dim);

        dressGo();
        dressDoh();
        resized();
        repaint();
    }

    void TransportComponent::show (const model::TransportReading& reading)
    {
        if (shownOnce && reading == last)
            return;

        const auto wasShowing = bannerShowing;
        bannerShowing = model::isYes (reading.recovery);

        showLabel.setText (text (reading.show)
                             + (reading.dirty == model::Flag::yes ? "   ● unsaved" : ""),
                           juce::dontSendNotification);
        clockLabel.setText (text (reading.clock), juce::dontSendNotification);
        rateLabel.setText (text (reading.rate), juce::dontSendNotification);
        listLabel.setText (reading.listId.empty() ? juce::String ("no list")
                                                  : "standby in " + text (reading.listName),
                           juce::dontSendNotification);
        standbyLabel.setText (text (reading.standbyLine()), juce::dontSendNotification);
        notesLabel.setText (text (reading.standbyNotes), juce::dontSendNotification);

        statusLabel.setText (text (reading.lockLine()), juce::dontSendNotification);

        /*  WHAT THE MASTER DIAL TURNS (2026-09-26), said wherever that number
            is on screen or not: it stays on its cue when the pick moves. */
        dialLabel.setText (reading.dial.empty() ? juce::String()
                                                : juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x89 ")) + text (reading.dial),
                           juce::dontSendNotification);

        /*  THE WRITER'S OWN SENTENCE COMES FIRST when there is one: a write
            that failed belongs to a command that was APPLIED, so it is not
            `lastError` and the operator needs it more - the show they think is
            on disk is not. */
        const auto errorNow = ! reading.writeError.empty() ? "write failed: " + text (reading.writeError)
                                                           : text (reading.errorLine());

        /*  AND A REFUSAL FADES (errorHoldMs): a sentence that is news, keyed on
            the record too, so the same refusal said again is said afresh. A
            write that failed and the clock gone are no news but a state, and
            stand while they are true. */
        const auto lasts = ! reading.writeError.empty() || reading.status == "noClock" || reading.showPaused();
        const auto key = errorNow + "\n" + text (reading.lastError);

        if (key != errorKey)
        {
            errorKey = key;
            errorSince = juce::Time::getMillisecondCounter();
            errorFaded = false;
            errorLabel.setAlpha (1.0f);
        }

        const auto said = errorFaded && ! lasts ? juce::String() : errorNow;

        if (said.isNotEmpty() && ! lasts)
        {
            if (! isTimerRunning())
                startTimerHz (30);
        }
        else
        {
            stopTimer();
            errorLabel.setAlpha (1.0f);
        }

        /*  ANY NEWER SENTENCE ON THE LINE TAKES IT BACK FROM THE DOH NOTICE
            (D4's review, OP) - a write that failed, the audio gone, a moved
            clock, as much as a refusal: standing in front of the line, the
            notice hid them all for as long as it stood. Only what the report
            put there gives way; a sentence set since is not this rule's. */
        const auto lineMoved = shownOnce && said != errorLabel.getText();
        errorLabel.setText (said, juce::dontSendNotification);

        /*  The whole record is still one hover away: what the strip drops is
            the tick and the sequence, which an operator who just pressed the
            thing does not need and a reader of the log does. */
        errorLabel.setTooltip (said.isEmpty() ? juce::String() : text (reading.lastError));

        /*  WARNINGS SIT ON THE FOOT LINE, where a theme's refusal also lands:
            both are things the engine or the file said about this session that
            no other line has a place for. A notice set by hand wins until the
            next reading changes them, which is the same rule the page's strip
            follows for its own hint. */
        if (reading.warningLine() != last.warningLine() || ! shownOnce)
        {
            noticeLabel.setText (text (reading.warningLine()), juce::dontSendNotification);
            noticeLabel.setTooltip ({});
            dohShown.clear();
        }

        /*  THE DOH NOTICE (D4, namespace draft §24.14): what the last Doh put
            back and what it left, in front of the line ONCE - when the engine's
            readout changes, a relaunch's later report included - so a sentence
            put there since, an Esc's say, is not pushed aside by the same report
            on every pass. Whatever list has the focus: the reading opens with the
            report's list when it is another. And a refusal newer than the report
            takes the line back, which the reading answers by having no notice. */
        /*  (D4's review, OP and OQ: and any newer sentence on the error line
            takes it back too, above; and while it is shown it follows its own
            words - a focus moved onto or off the report's list, the list
            renamed - redrawn in place, never brought back once it gave way.) */
        const auto dohNow = text (reading.dohNotice());
        const auto holdsDoh = dohShown.isNotEmpty() && noticeLabel.getText() == dohShown;

        if (reading.dohReport != last.dohReport || ! shownOnce)
        {
            if (dohNow.isNotEmpty())
                showDohNotice (dohNow);
            else if (holdsDoh)
                showDohNotice ({});
        }
        else if (holdsDoh && lineMoved)
            showDohNotice ({});
        else if (holdsDoh && dohNow != text (last.dohNotice()))
            showDohNotice (dohNow);

        /*  AND FROM ANY OTHER NOTICE (audit 2026-12-24, A48; namespace draft
            §184). The rule above gave the line back from the Doh! report
            alone. A notice set by hand - "1 cue copied" - or the warnings'
            own line stood in front of the error line for as long as it stood,
            so a refusal that came after it, or a write that failed, was never
            seen: copy a cue, press Space twice, and the second GO's refusal
            was behind "1 cue copied". A sentence newer than the notice is
            what the line is for. The warnings come back once the refusal has
            faded (`timerCallback`). */
        if (lineMoved && said.isNotEmpty() && noticeLabel.getText().isNotEmpty())
        {
            noticeLabel.setText ({}, juce::dontSendNotification);
            noticeLabel.setTooltip ({});
            dohShown.clear();
        }

        const auto audioMoved = ! shownOnce || reading.status != last.status;
        const auto pairWas = pairShowing;
        const auto seatWas = pairLabel.getText();

        dressPair (reading.pair);

        last = reading;
        shownOnce = true;
        settleFoot();

        if (audioMoved)
            dressGo();

        /*  EVERY READING: the tick moves on each one, and the fade with it. */
        dressDoh();
        dressPause();

        if (bannerShowing != wasShowing || pairShowing != pairWas)
        {
            recoverButton.setVisible (bannerShowing);
            discardButton.setVisible (bannerShowing);

            /*  THE SHELL FIRST: this component's height changes with the
                banner, so laying itself out before its parent has resized it
                would lay out against the old height. */
            if (onHeightChanged)
                onHeightChanged();

            resized();
            repaint();
        }
        else if (pairLabel.getText() != seatWas)
        {
            //  The title line makes room for the words, as it does for the lock's.
            resized();
        }
    }

    void TransportComponent::dressPair (const model::PairReading& pair)
    {
        pairLabel.setText (juce::String (pair.seatWords()), juce::dontSendNotification);
        pairLabel.setTooltip (pair.paired() ? juce::String (pair.seatSentence()) : juce::String());

        const auto alarmingWas = pairShowing && last.pair.bannerAlarming();
        pairShowing = pair.bannerShowing();
        pairAct = pairShowing ? pair.bannerAct() : std::nullopt;

        for (auto* part : std::initializer_list<juce::Component*> { &pairHeading, &pairSentence })
            part->setVisible (pairShowing);

        if (! pairShowing)
        {
            pairButton.setVisible (false);
            return;
        }

        /*  "TWO MAINS!" IN THE REFUSAL'S RED, every other alarm in the
            standby's amber, as the recovery offer is: the words say which
            (§4.8), the colour is for the eye that already knows. */
        const auto alarming = pair.bannerAlarming();
        pairHeading.setColour (juce::Label::textColourId, Look::colour (theme, alarming ? "failed" : "standby"));
        pairHeading.setText (juce::String (pair.bannerHeading()), juce::dontSendNotification);

        /*  THE ENGINE'S SENTENCE, bounded twice: the model clips it, and the
            label, two lines high, shows what fits - the whole of it on hover. */
        const auto sentence = juce::String (pair.bannerSentence());
        pairSentence.setText (sentence, juce::dontSendNotification);
        pairSentence.setTooltip (sentence);

        pairButton.setVisible (pairAct.has_value());

        if (pairAct.has_value())
        {
            const auto offered = pair.offer (*pairAct);
            pairButton.setButtonText (juce::String (pair.buttonWords (*pairAct)));
            pairButton.setEnabled (offered.open);
            pairButton.setTooltip (juce::String (offered.words));
            pairButton.setColour (juce::TextButton::textColourOffId,
                                  Look::colour (theme, alarming ? "failed" : "standby"));
        }

        if (alarming != alarmingWas)
            repaint (pairArea);
    }

    void TransportComponent::showProblems (const std::vector<model::PageProblems>& pages)
    {
        std::vector<model::PageProblems> wanted;

        for (const auto& page : pages)
            if (page.page != model::settingsPages::redundancy)
                wanted.push_back (page);

        if (wanted == problemsShown)
            return;

        problemsShown = std::move (wanted);

        for (auto& button : problemButtons)
            removeChildComponent (button.get());

        problemButtons.clear();

        for (const auto& page : problemsShown)
        {
            /*  HOW MANY, BESIDE THE PAGE'S ICON: the files' warning counts its
                cues, a page its problems. The page is named in the tooltip,
                first, with what pressing does - the icon is the page's own, and
                the count and the words say it beside the colour (§4.8). */
            const auto count = page.page.empty() ? page.cues.size() : page.sentences.size();
            auto button = std::make_unique<IconButton> (page.icon, juce::String (static_cast<int> (count)));
            button->setColours (Look::colour (theme, "ink"), Look::colour (theme, "panel-high"),
                                Look::colour (theme, "failed"));
            button->setTextHeight (12.0f * static_cast<float> (theme.type));
            button->setWantsKeyboardFocus (false);
            button->setComponentID ("problem:" + juce::String (page.page));

            /*  THE COMPUTER'S OWN (namespace draft §108) opens the system's
                settings, where Low Power Mode or Battery saver is switched
                off and the laptop's charge is seen: the Mac's Battery, Windows'
                Power & battery, and on Linux GNOME's or KDE's power settings,
                whichever is found. */
            const auto computer = page.page == model::settingsPages::thisComputer;
            const auto mac = (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX) != 0;
            const auto windows = (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::Windows) != 0;

            juce::StringArray said;
            said.add (page.page.empty()
                        ? juce::String ("Cues that need something - press to pick the next one:")
                        : computer
                        ? juce::String (page.page) + (mac ? " - press to open the Mac's Battery settings:"
                                                      : windows ? " - press to open Windows' Power & battery settings:"
                                                      : " - press to open the system's power settings:")
                        : juce::String (page.page) + " - press to open Show settings on it:");

            for (std::size_t at = 0; at < page.sentences.size() && at < 8; ++at)
                said.add (juce::String::fromUTF8 (page.sentences[at].c_str()));

            if (page.sentences.size() > 8)
                said.add ("and " + juce::String (static_cast<int> (page.sentences.size() - 8)) + " more");

            button->setTooltip (said.joinIntoString ("\n"));
            button->onClick = [this, which = page.page, computer, mac, windows]
            {
                if (which.empty())
                {
                    if (actions.revealMissing)
                        actions.revealMissing();
                }
                else if (computer)
                {
                    if (mac)
                        juce::URL ("x-apple.systempreferences:com.apple.Battery-Settings.extension").launchInDefaultBrowser();
                    else if (windows)
                        juce::URL ("ms-settings:powersleep").launchInDefaultBrowser();
                    else
                    {
                        juce::ChildProcess settings;
                        plugin::inheritNothing();       // not Go.dot's ports with it (B50)

                        if (! settings.start ("gnome-control-center power"))
                            settings.start ("systemsettings kcm_powerdevilprofilesconfig");
                    }
                }
                else if (actions.openSettings)
                    actions.openSettings (which);
            };

            addAndMakeVisible (*button);
            problemButtons.push_back (std::move (button));
        }

        resized();
    }

    void TransportComponent::showUpdate (const juce::String& words, std::function<void()> onPress)
    {
        if (words.isEmpty())
        {
            if (updateButton != nullptr)
            {
                removeChildComponent (updateButton.get());
                updateButton.reset();
                resized();
            }

            return;
        }

        if (updateButton == nullptr)
        {
            updateButton = std::make_unique<IconButton> (model::Icon::info, words);
            updateButton->setColours (Look::colour (theme, "ink"), Look::colour (theme, "panel-high"),
                                      Look::colour (theme, "picked"));
            updateButton->setTextHeight (12.0f * static_cast<float> (theme.type));
            updateButton->setWantsKeyboardFocus (false);
            updateButton->setComponentID ("update");
            addAndMakeVisible (*updateButton);
        }

        updateButton->setButtonText (words);
        updateButton->setTooltip (words + " - press to see what is new, or to be told again only of the next one");
        updateButton->onClick = std::move (onPress);
        resized();
    }

    void TransportComponent::showRadios (model::Icon icon, juce::Colour tone, int count, const juce::String& tooltip,
                                         std::function<void()> onPress)
    {
        if (count <= 0)
        {
            if (radiosButton != nullptr)
            {
                removeChildComponent (radiosButton.get());
                radiosButton.reset();
                resized();
            }

            return;
        }

        const auto made = radiosButton == nullptr;

        if (made)
        {
            radiosButton = std::make_unique<IconButton> (icon, juce::String (count));
            radiosButton->setTextHeight (12.0f * static_cast<float> (theme.type));
            radiosButton->setWantsKeyboardFocus (false);
            radiosButton->setComponentID ("radios");
            addAndMakeVisible (*radiosButton);
        }

        radiosButton->onClick = std::move (onPress);

        //  Read every pass, drawn again only when what it says moved.
        if (! made && icon == radiosIcon && tone == radiosTone && tooltip == radiosButton->getTooltip()
              && radiosButton->getButtonText() == juce::String (count))
            return;

        radiosIcon = icon;
        radiosTone = tone;
        radiosButton->setIcon (icon);
        radiosButton->setColours (Look::colour (theme, "ink"), Look::colour (theme, "panel-high"), tone);
        radiosButton->setTooltip (tooltip);

        if (made || radiosButton->getButtonText() != juce::String (count))
        {
            radiosButton->setButtonText (juce::String (count));
            resized();
        }
        else
            radiosButton->repaint();
    }

    void TransportComponent::setNotice (const juce::String& notice)
    {
        /*  CLIPPED, WHATEVER THE CALLER THINKS IT IS SENDING. This label is one
            row high, and laying a quarter of a megabyte of text into one row
            is work without end - which is not a guess: the window spun exactly
            there the first time a show with eighteen hundred warnings was
            opened in it. The model summarises before this is reached
            (TransportReading::warningLine), and this is the second wall, for
            the day a sentence arrives from somewhere that has not thought
            about it. */
        constexpr int longest = 300;

        noticeLabel.setText (notice.length() > longest
                               ? notice.substring (0, longest) + "..."
                               : notice,
                             juce::dontSendNotification);
        noticeLabel.setTooltip ({});
        dohShown.clear();
        settleFoot();
    }

    void TransportComponent::timerCallback()
    {
        const auto age = juce::Time::getMillisecondCounter() - errorSince;

        if (age < errorHoldMs)
        {
            errorLabel.setAlpha (1.0f);
            return;
        }

        if (age < errorHoldMs + errorFadeMs)
        {
            errorLabel.setAlpha (1.0f - static_cast<float> (age - errorHoldMs) / static_cast<float> (errorFadeMs));
            return;
        }

        //  Gone, until the line has something new to say.
        stopTimer();
        errorFaded = true;
        errorLabel.setText ({}, juce::dontSendNotification);
        errorLabel.setTooltip ({});
        errorLabel.setAlpha (1.0f);

        //  And the warnings a refusal stood in front of have the line again (A48).
        if (noticeLabel.getText().isEmpty() && ! last.warningLine().empty())
        {
            noticeLabel.setText (text (last.warningLine()), juce::dontSendNotification);
            settleFoot();
        }
    }

    void TransportComponent::ageErrorForTest (juce::uint32 ms)
    {
        errorSince -= ms;

        if (isTimerRunning())
            timerCallback();
    }

    void TransportComponent::showDohNotice (const juce::String& notice)
    {
        /*  ONE ROW, AND THE REPORT CAN BE LONGER: a lighting desk and its cues,
            the cues Go.dot put back, what it could not. The row shows what fits
            - cut, as `setNotice` cuts - and the whole sentence is the tooltip,
            bounded too, for the same reason. Empty clears it, the error behind
            it then in view. */
        constexpr int longest = 300, longestTip = 4000;

        dohShown = notice.length() > longest ? notice.substring (0, longest) + "..." : notice;
        noticeLabel.setText (dohShown, juce::dontSendNotification);
        noticeLabel.setTooltip (notice.length() > longestTip ? notice.substring (0, longestTip) + "..." : notice);
        settleFoot();
    }

    void TransportComponent::settleFoot()
    {
        //  The notice in front of the error while there is one; the lock word only while locked.
        const auto noticing = noticeLabel.getText().isNotEmpty();

        noticeLabel.setVisible (noticing);
        errorLabel.setVisible (! noticing);
        resized();
    }

    void TransportComponent::dressGo()
    {
        /*  BRIGHT YELLOW AND BLACK WHILE THE AUDIO RUNS, GREY WHILE IT DOES
            NOT (author, 2026-09-25), and the grey says why under the word
            (§4.8). Grey is not disabled: GO still fires. */
        const auto running = last.audioRunning();

        goButton.setColour (juce::TextButton::buttonColourId,
                            Look::colour (theme, running ? "go" : "go-idle"));
        goButton.setColour (juce::TextButton::textColourOffId,
                            Look::colour (theme, running ? "go-ink" : "ink-dim"));
        goButton.getProperties().set (Look::caption(), juce::String (last.goLine()));
        goButton.setTooltip (running ? "Space: fires the standby cue"
                                     : "Space: fires the standby cue. The audio is not running, "
                                       "so an audio cue will not be heard - Show settings, Audio.");
        goButton.repaint();
    }

    void TransportComponent::dressDoh()
    {
        /*  THE GO THAT DOH! WOULD TAKE BACK, while the window is open: "Doh! 12",
            IN ITS OWN COLOUR (the author, 2026-10-02: "I would display the
            button in a distinctive colour and fade out when the Doh! timer is
            over"), fading to the idle grey over the window's last seconds and
            disabled once it is over. All of it read off the engine's tick in
            the reading, so the fade moves one step a reading and the button
            goes idle on the tick a press would start being refused - never on
            a clock of this window's own.

            COLOUR IS NEVER THE SOLE CARRIER (§4.8): the caption names the cue
            while it can be taken back, the tooltip says the seconds left, and
            over is a disabled button. F9 and the Show menu still send a press
            whatever the button says - the engine is the judge, and its refusal
            is a sentence on the transport line.

            AND IT STAYS A BUTTON WHILE A PAUSED CUE WAITS FOR THE NEXT GO
            (2026-10-02, Doh! D2): idle in its look, but a second press is the
            author's way to start that cue from the top instead, and the tooltip
            says so - where the engine says a press would forget it
            (`dohForget`, D2's review, MY), not wherever the focused list holds a
            resume. */
        const auto look = last.dohLook();
        const auto open = last.dohClickable();
        const auto mix = static_cast<float> (1.0 - look.strength);

        const auto ground = Look::colour (theme, "doh").interpolatedWith (Look::colour (theme, "go-idle"), mix);
        const auto letters = Look::colour (theme, "go-ink").interpolatedWith (Look::colour (theme, "ink-dim"), mix);

        if (dohButton.findColour (juce::TextButton::buttonColourId) != ground)
            dohButton.setColour (juce::TextButton::buttonColourId, ground);

        if (dohButton.findColour (juce::TextButton::textColourOffId) != letters)
            dohButton.setColour (juce::TextButton::textColourOffId, letters);

        if (const auto caption = text (last.dohCaption()); dohButton.getButtonText() != caption)
            dohButton.setButtonText (caption);

        if (const auto tip = text (last.dohTip()); dohButton.getTooltip() != tip)
            dohButton.setTooltip (tip);

        if (dohButton.isEnabled() != open)
            dohButton.setEnabled (open);
    }

    void TransportComponent::dressPause()
    {
        /*  THE WORD IS THE STATE (§4.8): "Pause" on the idle ground while the
            show runs, "Play" on the held colour while it is held - and the
            transport line says "Paused" in words beside it. */
        const auto held = last.showPaused();
        const auto ground = held ? Look::colour (theme, "paused") : Look::colour (theme, "go-idle");
        const auto letters = held ? Look::colour (theme, "go-ink") : Look::colour (theme, "ink");

        if (pauseButton.findColour (juce::TextButton::buttonColourId) != ground)
            pauseButton.setColour (juce::TextButton::buttonColourId, ground);

        if (pauseButton.findColour (juce::TextButton::textColourOffId) != letters)
            pauseButton.setColour (juce::TextButton::textColourOffId, letters);

        if (const auto caption = text (last.pauseCaption()); pauseButton.getButtonText() != caption)
            pauseButton.setButtonText (caption);

        if (const auto tip = text (last.pauseTip()); pauseButton.getTooltip() != tip)
            pauseButton.setTooltip (tip);
    }

    void TransportComponent::pressPause()
    {
        if (actions.pause)
            actions.pause (! last.showPaused());
    }

    int TransportComponent::preferredHeight() const noexcept
    {
        const auto row = rowHeight();

        /*  The rows `resized` lays out, counted in the same order: the padding,
            the title line, the buttons, the sentences, the banner when there is
            one, the standby, the status and the foot. Written as the sum rather
            than measured afterwards, so the two cannot drift without this
            number visibly changing. */
        const auto rows = row                       // padding, top and bottom
                        + row                       // show, lock, error or notice, dial, clock, rate
                        + row / 2
                        + (bannerShowing ? row * 4 : 0)
                        + (pairShowing ? row * 3 : 0)
                        + row * 2;                  // the standby, and GO

        return rows;
    }

    juce::Rectangle<int> TransportComponent::bannerArea() const
    {
        if (! bannerShowing)
            return {};

        const auto row = rowHeight();
        const auto pad = row / 2;

        //  Under the title line and its half-row of air, as `resized` places it.
        return { pad, pad + row * 2, getWidth() - 2 * pad, row * 3 };
    }

    void TransportComponent::paint (juce::Graphics& g)
    {
        g.fillAll (Look::colour (theme, "ground"));

        const auto row = rowHeight();
        const auto pad = row / 2;

        g.setColour (Look::colour (theme, "rule"));
        g.fillRect (pad, pad + row, getWidth() - 2 * pad, 1);

        if (const auto banner = bannerArea(); ! banner.isEmpty())
        {
            /*  AMBER, AND THE WORDS SAY IT TOO (§4.8): work found beside the
                show is the same amber the standby wears, because both are
                "something is waiting for you" rather than "something is
                wrong". */
            g.setColour (Look::colour (theme, "panel-high"));
            g.fillRect (banner);

            g.setColour (Look::colour (theme, "standby"));
            g.fillRect (banner.getX(), banner.getY(), 2, banner.getHeight());

            g.setColour (Look::colour (theme, "ink-dim"));
            g.setFont (Look::font (theme, 12.0f));
            g.drawFittedText (recoveryText,
                              banner.reduced (pad, pad / 2).withTrimmedRight (row * 7),
                              juce::Justification::topLeft, 6, 1.0f);
        }

        /*  THE PAIR'S BANNER, the recovery offer's shape: the same ground, a
            stripe down its left edge - red for two machines both sending, amber
            for the rest - and the heading saying which in words. */
        if (pairShowing && ! pairArea.isEmpty())
        {
            g.setColour (Look::colour (theme, "panel-high"));
            g.fillRect (pairArea);

            g.setColour (Look::colour (theme, last.pair.bannerAlarming() ? "failed" : "standby"));
            g.fillRect (pairArea.getX(), pairArea.getY(), 2, pairArea.getHeight());
        }
    }

    void TransportComponent::resized()
    {
        const auto row = rowHeight();
        const auto pad = row / 2;

        auto area = getLocalBounds().reduced (pad);

        /*  ONE LINE ACROSS THE TOP CARRIES EVERYTHING THAT IS SAID RATHER
            THAN PRESSED (author, 2026-09-30: "Is the gap beneath the Go
            button ... still needed? We lose a lot of vertical height"). The
            show and whether it is locked on the left, which clock and rate on
            the right, and between them what used to have a row of its own
            under GO and was empty most of the time: the last refusal or the
            notice in front of it, and what the master dial turns. The error
            takes what is left and is cut rather than wrapped; its whole
            record is its tooltip. */
        auto top = area.removeFromTop (row);
        rateLabel.setBounds (top.removeFromRight (row * 5));
        clockLabel.setBounds (top.removeFromRight (row * 3));

        /*  WHAT IS MISSING (namespace draft §64): a button per page, before the
            clock, in the settings window's order from the left - taken from
            the room the refusal and the notice share, which is cut and not
            wrapped. */
        //  THE RADIO MICS (§161), nearest the clock: a performer's pack is the most urgent thing it can say.
        if (radiosButton != nullptr)
        {
            radiosButton->setBounds (top.removeFromRight (radiosButton->idealWidth (row - 6)).reduced (0, 3));
            top.removeFromRight (pad / 2);
        }

        for (auto at = problemButtons.size(); at-- > 0;)
        {
            auto& button = *problemButtons[at];
            button.setBounds (top.removeFromRight (button.idealWidth (row - 6)).reduced (0, 3));
            top.removeFromRight (pad / 2);
        }

        //  A NEWER GO.DOT (§78), left of the warnings: what is wrong stays nearer the clock.
        if (updateButton != nullptr)
        {
            updateButton->setBounds (top.removeFromRight (updateButton->idealWidth (row - 6)).reduced (0, 3));
            top.removeFromRight (pad / 2);
        }

        const auto showWidth = juce::GlyphArrangement::getStringWidthInt (showLabel.getFont(), showLabel.getText())
                                 + pad;
        showLabel.setBounds (top.removeFromLeft (juce::jmin (showWidth, juce::jmax (row * 6, top.getWidth() / 3))));

        if (statusLabel.getText().isNotEmpty())
            statusLabel.setBounds (top.removeFromLeft (row * 4));
        else
            statusLabel.setBounds ({});

        /*  AND WHAT THIS COMPUTER IS IN ITS PAIR, right after (RD.11): always
            there while a role is set, so a glance at the title line says which
            machine this is - and no room taken on a machine that is not paired. */
        if (pairLabel.getText().isNotEmpty())
            pairLabel.setBounds (top.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (pairLabel.getFont(),
                                                                                                  pairLabel.getText())
                                                     + row));
        else
            pairLabel.setBounds ({});

        if (dialLabel.getText().isNotEmpty())
            dialLabel.setBounds (top.removeFromRight (juce::jmin (row * 14, top.getWidth() / 2)));
        else
            dialLabel.setBounds ({});

        top.removeFromLeft (pad);
        errorLabel.setBounds (top);
        noticeLabel.setBounds (top);

        /*  The row of show-wide buttons that stood here went to the menu
            (2026-09-18); the half-row of air it left stays, so the banner and
            GO keep their distance from the title line. */
        area.removeFromTop (row / 2);

        if (bannerShowing)
        {
            auto banner = area.removeFromTop (row * 4).withTrimmedTop (row / 2).withTrimmedBottom (row / 2);
            auto choice = banner.removeFromRight (row * 7).reduced (pad, pad);
            recoverButton.setBounds (choice.removeFromTop (row).reduced (1));
            choice.removeFromTop (pad / 2);
            discardButton.setBounds (choice.removeFromTop (row).reduced (1));
        }

        /*  THE PAIR'S BANNER UNDER IT, three rows less the half row of air
            below: the heading, two lines of the sentence, and the one button
            on the right where the recovery offer puts its own. */
        if (pairShowing)
        {
            pairArea = area.removeFromTop (row * 3).withTrimmedBottom (row / 2);

            auto inside = pairArea.reduced (pad, pad / 4);
            auto choice = inside.removeFromRight (row * 8);
            pairButton.setBounds (choice.withSizeKeepingCentre (choice.getWidth(), row).reduced (1));
            inside.removeFromRight (pad);

            pairHeading.setBounds (inside.removeFromTop (row));
            pairSentence.setBounds (inside);
        }
        else
        {
            pairArea = {};
        }

        /*  GO ON THE LEFT AND THE CUE IT WILL FIRE BESIDE IT (author,
            2026-09-18: "the Go button should be on the left with the standby
            cue name to its right"). The hand goes to one place and the eye
            reads outward from it, which is the order the two things are used
            in - rather than reading a name and then travelling back across the
            window to the button. */
        auto middle = area.removeFromTop (row * 2);
        goButton.setBounds (middle.removeFromLeft (row * 3).reduced (2));
        middle.removeFromLeft (pad);

        /*  PANIC AT THE FAR RIGHT OF THE SAME ROW, as far from GO as the row
            allows: the two are the same height because both are pressed
            without looking, and apart because one of them must never be hit
            by a hand reaching for the other. */
        panicButton.setBounds (middle.removeFromRight (row * 3).reduced (2));

        /*  AND DOH! TO ITS LEFT (PRD §3.32), the same height: the three
            levels of §4.4 side by side, at the end of the row away from GO -
            BUT A ROW'S WIDTH OF AIR BETWEEN THE TWO (the author, 2026-10-02:
            more padding "to avoid a total disaster"). D1 left four pixels, and
            a hand reaching for one of a recovery and an emergency in a hurry
            must not find the other. The air is twice what GO has beside it,
            and nothing is ever laid in it. */
        middle.removeFromRight (row);
        dohButton.setBounds (middle.removeFromRight (row * 2).reduced (2));
        middle.removeFromRight (pad);

        /*  AND PAUSE / PLAY TO DOH!'S LEFT (PRD §3.34; the author: "Next to
            Doh"), the same height and width: the show held is a hand on all of
            it, as the three stops are, and away from GO with them. */
        pauseButton.setBounds (middle.removeFromRight (row * 2).reduced (2));
        middle.removeFromRight (pad);

        /*  THE NAME ON THE LEFT HALF, THE NOTES ON THE RIGHT: the eye reads
            outward from GO through the name into what to look out for. The
            notes take what the name does not need, and both rows of it. */
        auto names = middle.removeFromLeft (juce::jmax (row * 8, middle.getWidth() / 2));
        listLabel.setBounds (names.removeFromTop (row * 3 / 4));
        standbyLabel.setBounds (names);
        middle.removeFromLeft (pad);
        notesLabel.setBounds (middle);

        /*  AND NOTHING UNDER IT. The foot row that stood here (author,
            2026-09-18, already cut from two rows to one) is gone: its lock
            word, error, notice and dial line are on the top line now, and the
            cue list starts under GO. */
    }

    void TransportComponent::askThenRevert()
    {
        /*  REVERT ASKS AND THE OTHERS DO NOT, and that is not an
            inconsistency - it is the page's argument, which holds here for the
            same reason. Undo is why a delete stopped asking; revert is exactly
            what takes undo away. It reloads the show from disk and clears the
            history in the same command, so afterwards there is nothing to
            press ctrl-Z on, and what goes is not one edit but everything since
            the last save. The question says what will be lost rather than
            asking whether anybody is sure, because "are you sure?" is a
            question nobody reads.

            Discard, in the banner, is as final and does not ask twice: the
            banner it sits in is already the question, written out. */
        const auto show = last.show.empty() ? juce::String ("the show") : juce::String (last.show);

        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                        .withIconType (juce::MessageBoxIconType::WarningIcon)
                                        .withTitle ("Revert " + show + " to what was last saved?")
                                        .withMessage ("Everything changed since then is thrown away, "
                                                      "and undo cannot bring it back: reverting "
                                                      "clears the undo history as well.")
                                        .withButton ("Revert", 1)
                                        .withButton ("Keep editing", 0)
                                        .withAssociatedComponent (this),
                                      [safe = juce::Component::SafePointer<TransportComponent> (this)]
                                      (int result)
                                      {
                                          // The first button answers 1, the code it is given above.
                                          if (result == 1 && safe != nullptr && safe->actions.revert)
                                              safe->actions.revert();
                                      });
    }

    bool TransportComponent::keyPressed (const juce::KeyPress& key)
    {
        /*  SPACE IS GO, ONCE PER KEY-DOWN (audit 2026-12-24, A49). A held
            Space repeated, and each repeat that outlived the engine's
            debounce was another cue: three in a second on a list of
            memos. The repeat is still this component's key - answered,
            so it goes nowhere else - and does nothing. */
        if (key == juce::KeyPress (juce::KeyPress::spaceKey))
        {
            if (goKey->firstPress (juce::KeyPress::spaceKey) && actions.go)
                actions.go();

            return true;
        }

        if (key == juce::KeyPress (juce::KeyPress::F5Key))
        {
            if (actions.reloadTheme) actions.reloadTheme();
            return true;
        }

        /*  ESC IS PANIC (PRD §4.4), and a second Esc is the second level -
            the window reads the timing. Unmodified only: an Esc with a
            modifier held is not the key the law names. */
        if (key == juce::KeyPress (juce::KeyPress::escapeKey))
        {
            if (actions.panic) actions.panic();
            return true;
        }

        /*  F9 IS DOH! (PRD §3.32), ONCE PER KEY-DOWN. JUCE repeats a held
            key's `keyPressed`, and nothing here filtered that - Space, F5 and
            Esc still do not - so a held F9 would have been a string of Dohs.
            The latch is Space's (KeyOnce), which asks the keyboard itself
            whether the key is still down: a press handed on from another window
            comes up there and never here, and the one this strip kept for
            itself then swallowed every later F8 and F9 (audit 2026-12-26, B70).
            The engine's own debounce covers a bounce, a second surface and a
            second person. */
        if (key == juce::KeyPress (juce::KeyPress::F9Key))
        {
            if (goKey->firstPress (juce::KeyPress::F9Key) && actions.doh)
                actions.doh();

            return true;
        }

        /*  F8 IS PAUSE / PLAY (PRD §3.34; the author's key, 2026-10-25), once
            per key-down as F9 is: a held key that repeated would hold the show
            and let it go and hold it again. */
        if (key == juce::KeyPress (juce::KeyPress::F8Key))
        {
            if (goKey->firstPress (juce::KeyPress::F8Key))
                pressPause();

            return true;
        }

        /*  THE ACCELERATORS FOLLOW THEIR BUTTONS, every one of them: a key
            that fired a gesture the strip is not offering would be a second
            route to something this client has decided not to ask for - which
            is exactly what "show mode does not offer a save" must not mean in
            practice. So each one asks the reading what its menu item asks,
            and that keeps the two in step with no second rule to maintain. */
        const auto mod = juce::ModifierKeys::commandModifier;

        if (key == juce::KeyPress ('z', mod, 0))
        {
            if (model::isYes (last.canUndo) && actions.undo) actions.undo();
            return true;
        }

        if (key == juce::KeyPress ('z', mod | juce::ModifierKeys::shiftModifier, 0))
        {
            if (model::isYes (last.canRedo) && actions.redo) actions.redo();
            return true;
        }

        /*  BUT NOT WHETHER THERE IS ANYTHING TO SAVE (proofread 2026-12-28,
            09-window W1): what is typed in a box is in no reading yet, and on a
            show with nothing else unsaved the key wrote neither the words nor
            the show. The window asks that, once it has written them. */
        if (key == juce::KeyPress ('s', mod, 0))
        {
            if (last.mayOfferSave() && actions.save) actions.save();
            return true;
        }

        return false;
    }

    bool TransportComponent::keyStateChanged (bool isKeyDown)
    {
        juce::ignoreUnused (isKeyDown);

        goKey->look();

        /*  Nothing is consumed: every other key's change is somebody else's. */
        return false;
    }
}

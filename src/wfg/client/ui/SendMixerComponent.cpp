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

#include <wfg/client/ui/SendMixerComponent.h>

#include <wfg/client/ui/PointerKeys.h>

#include <wfg/client/ui/PlaceBar.h>

#include <wfg/client/model/Fader.h>
#include <wfg/client/ui/Look.h>
#include <wfg/engine/osc/OscValue.h>

#include <spatcore/ui/TypedValue.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::ui
{
    namespace
    {
        constexpr int stripWidth = 68;
        constexpr int gap = 6;

        int scaled (int base, const model::Theme& theme)
        {
            return juce::roundToInt (static_cast<float> (base) * theme.type);
        }
    }

    //==============================================================================
    /*  ONE STRIP: a name, a throw, a number, and - where the document holds a
        `Send` - a cross to take it away. The master strip is the same object
        with no bus and no cross, because the two behave identically under the
        hand and only differ in what they write. */
    struct SendMixerComponent::Strip final : public juce::Component,
                                             public juce::SettableTooltipClient
    {
        /*  `at` IS THE MIXER'S INDEX AND NOT THE SEND'S: nought is the
            master and the sends run from one. One numbering for the whole
            component, because two - a strip index and a send index, differing
            by one - is the arithmetic that eventually writes a level to the
            wrong destination. `send()` is the one place that converts. */
        Strip (SendMixerComponent& ownerToUse, std::size_t atToUse)
            : owner (ownerToUse), at (atToUse), isMaster (atToUse == 0)
        {
            value.setEditable (false, true, false);
            value.setJustificationType (juce::Justification::centred);
            addAndMakeVisible (value);

            /*  A PRESS ON THE VALUE COUNTS AS ONE ON THE STRIP for the master
                dial (2026-09-26) - and for nothing else: the drags, the double
                click and the wheel stay the throw's. */
            value.addMouseListener (this, false);

            value.onTextChange = [this]
            {
                /*  TYPED IS AS GOOD AS DRAGGED, and it is read the way a
                    person types it (spatcore's typed reader, WFS-DIY's): a
                    comma is a decimal point, "-6 dB" is -6 and the unit is not
                    a mistake. A refusal leaves the number where it was rather
                    than writing nought, which is what `value_or` would have
                    done to a mistyped level - nought is full level. */
                const auto typed = value.getText().trim();

                /*  OVER SEVERAL CUES A TYPED NUMBER SETS THEM ALL TO IT (the
                    author's RA, namespace draft §30.11) - and a drag moves
                    them all by the same amount, below. */
                const auto wanted = [this] (double decibels)
                {
                    if (owner.many())
                    {
                        owner.askedSends.clear();
                        owner.levelsSet (at, decibels);
                    }
                    else
                    {
                        owner.levelWanted (at, decibels);
                    }
                };

                if (typed.equalsIgnoreCase ("-inf") || typed.equalsIgnoreCase ("inf"))
                {
                    wanted (model::silenceDb);
                    return;
                }

                if (const auto parsed = spatcore::ui::typed::number (typed))
                    wanted (static_cast<double> (*parsed));
                else
                    owner.refresh();
            };

            if (! isMaster)
            {
                drop.setButtonText ("x");
                drop.setWantsKeyboardFocus (false);
                drop.setTooltip ("Takes this send away. The mix channel stays; this cue stops "
                                 "arriving at it.");
                drop.onClick = [this] { owner.removeAt (at); };

                /*  THE SEND'S SWITCH (2026-09-25): off keeps its level and
                    takes it out of the mix - the press of its rotary on a
                    surface's Send page. */
                onSwitch.setButtonText ("on");
                onSwitch.setWantsKeyboardFocus (false);
                onSwitch.setTooltip ("Whether this send is in the mix - off keeps its level");
                onSwitch.onClick = [this] { owner.switchAt (at, onSwitch.getToggleState()); };

                /*  WHERE THE SEND SITS IN ITS MIX (namespace draft §113): a
                    lean - a mono cue's pan, a stereo cue's balance - under the
                    fader where the shape has one; a stereo cue into a stereo
                    mix has its width and its swap beside it. Double-click
                    puts a slider back to its rest, as the D700's press does. */
                leanBar = std::make_unique<PlaceBar> (owner.theme, PlaceBar::Kind::lean);
                widthBar = std::make_unique<PlaceBar> (owner.theme, PlaceBar::Kind::width);
                leanBar->onChange = [this] (double wanted) { owner.placeAt (at, send().leanRow(), placeText (wanted)); };
                widthBar->onChange = [this] (double wanted) { owner.placeAt (at, "width", placeText (wanted)); };

                swapButton.setButtonText ("L/R");
                swapButton.setClickingTogglesState (false);
                swapButton.setWantsKeyboardFocus (false);
                swapButton.setTooltip ("Exchanges the left and right sides on the way into this mix");
                swapButton.onClick = [this] { owner.placeAt (at, "swap", send().swap ? "false" : "true"); };
            }
        }

        /** A place's number as the row takes it: two decimals, no locale. */
        static std::string placeText (double value)
        {
            return osc::formatDouble (std::round (value * 100.0) / 100.0);
        }

        /*  THE PLACE ROW WHERE THE SHAPE HAS ONE: the lean for a pan, a stereo
            or a fold; the width and the swap for a stereo alone. */
        void showPlace (bool lean, bool wide)
        {
            auto changed = false;

            const auto want = [this, &changed] (juce::Component& child, bool wanted)
            {
                if (wanted == (child.getParentComponent() != nullptr))
                    return;

                if (wanted)
                    addAndMakeVisible (child);
                else
                    removeChildComponent (&child);

                changed = true;
            };

            want (*leanBar, lean);
            want (*widthBar, wide);
            want (swapButton, wide);

            if (changed)
                resized();
        }

        /** The place rows shown: the lean, and the width with its swap for a stereo cue into a stereo mix. */
        int placeRows() const noexcept
        {
            return (leanBar != nullptr && leanBar->getParentComponent() != nullptr ? 1 : 0)
                   + (widthBar != nullptr && widthBar->getParentComponent() != nullptr ? 1 : 0);
        }

        const model::SendStrip& send() const { return owner.reading.sends[at - 1]; }

        /*  THE CROSS ONLY WHERE THERE IS SOMETHING TO TAKE AWAY: a strip at
            silence with no `Send` behind it has nothing to delete, and a cross
            on it would look like an offer to remove the mix channel, which is
            the Outputs tab's business and not this panel's. */
        void showCross (bool wanted)
        {
            if (wanted == (drop.getParentComponent() != nullptr))
                return;

            if (wanted)
                addAndMakeVisible (drop);
            else
                removeChildComponent (&drop);

            resized();
        }

        /*  AND THE SWITCH WHERE THERE IS A SEND TO SWITCH, beside the cross -
            a send riding live has the switch and no cross, since it is not in
            the show to be taken away yet. */
        void showSwitch (bool wanted)
        {
            if (wanted == (onSwitch.getParentComponent() != nullptr))
                return;

            if (wanted)
                addAndMakeVisible (onSwitch);
            else
                removeChildComponent (&onSwitch);

            resized();
        }

        /** Where the throw is drawn, which is what a drag is measured against. */
        juce::Rectangle<int> throwArea() const
        {
            auto area = getLocalBounds().reduced (scaled (gap, owner.theme), 0);
            area.removeFromTop (scaled (26, owner.theme));    // the name and its width word
            area.removeFromBottom (scaled (isMaster ? 20 : 40, owner.theme));  // value, and the cross

            //  And the send's place under the value, where its shape has one (§113).
            area.removeFromBottom (scaled (18 * placeRows(), owner.theme));

            //  Over several cues, a line under it for "mixed" (§30.11).
            if (owner.many())
                area.removeFromBottom (scaled (12, owner.theme));

            return area;
        }

        /** Under the throw, over several cues: where "mixed" is said. */
        juce::Rectangle<int> captionArea() const
        {
            const auto track = throwArea();
            return { track.getX(), track.getBottom(), track.getWidth(), scaled (12, owner.theme) };
        }

        /*  THE QUIETEST AND THE LOUDEST LEVEL AT THIS STRIP over the picked
            cues: their own levels on the master, the sends that exist on a
            mix. */
        std::pair<double, double> spread() const
        {
            if (! isMaster)
                return { send().lowestDb, send().loudestDb };

            const auto& levels = owner.reading.cueLevels;

            if (levels.empty())
                return { owner.reading.cueLevel, owner.reading.cueLevel };

            const auto [low, high] = std::minmax_element (levels.begin(), levels.end());
            return { *low, *high };
        }

        /*  WHERE THE FADER IS DRAWN, which is the HAND while a hand is on it
            and the document the rest of the time.

            A drag is a conversation with a round trip in it: the level goes
            out as a command, the tick thread applies it, and the reading comes
            back a pass later. Drawn from the reading throughout, the cap
            lags the pointer - and on the first move of a SILENT strip it does
            worse than lag, because what comes back first is the new send's
            own default of nought. That is the jump the author saw. So while
            the hand is down the strip draws what the hand asked for, and the
            document catches up underneath it. */
        double levelHere() const
        {
            if (dragging)
                return shown;

            return isMaster ? owner.reading.cueLevel : send().levelDb;
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            /*  AN AUX'S NAME OPENS THE AUX (namespace draft §93): its own
                sends, where it goes and how loud - the panel moves onto it. */
            if (! isMaster && event.eventComponent == this && send().channelWord == "Aux" && owner.actions.openAux
                  && event.position.y < static_cast<float> (scaled (26, owner.theme)))
            {
                owner.actions.openAux (send().busId);
                return;
            }

            owner.dialAt (at);

            if (event.eventComponent != this)
                return;

            owner.pointerDown (at, pointerKeyOf (event.source), event.position, draggingPointers());
        }

        void mouseUp (const juce::MouseEvent& event) override
        {
            if (event.eventComponent != this)
                return;

            owner.pointerUp (at, pointerKeyOf (event.source));
        }

        void mouseDrag (const juce::MouseEvent& event) override
        {
            if (event.eventComponent != this)
                return;

            owner.pointerMoved (at, pointerKeyOf (event.source), event.position, event.mods.isShiftDown());
        }

        /*  A HAND TAKES THE STRIP (namespace draft §125, BFB): one hand a
            strip, so another pointer on a strip being ridden takes nothing;
            the levels it will write are held (`node.touch`) before the first
            of them, so two strips ridden together are one step to undo. */
        void take (int pointerToUse, juce::Point<float> position)
        {
            held = levelHere();
            shown = held;
            dragging = true;
            dragFrom = position.y;
            pointer = pointerToUse;
            byFinger = model::isFinger (pointerToUse);
            finger = model::FingerDrag (model::fractionForDb (held), -static_cast<double> (position.y));

            /*  AND OVER SEVERAL CUES, where each one stood when the hand went
                down: every frame of the drag moves them from there, never from
                the last frame, so a level the bottom held comes back to its
                own place on the way up (§30.11). */
            if (owner.many())
            {
                grabbed = owner.levelsAt (at);

                for (const auto& level : grabbed)
                    hold (level.first);
            }
            else
            {
                hold (owner.levelAddressAt (at));
            }
        }

        /*  A LEVEL THIS HAND WILL WRITE, held before its first write - and a
            send made while the hand is on its silent strip is held as it
            arrives (`SendMixerComponent::show`). */
        void hold (const std::string& address)
        {
            if (! address.empty() && touched.insert (address).second && owner.actions.touch)
                owner.actions.touch (address);
        }

        /*  THE HAND COMES OFF: what it held is let go, and the reading takes
            over again. By now the level that was asked for has been applied
            and published; if it has not, the next pass corrects the cap
            rather than this holding a number the document never accepted. */
        void letGo()
        {
            dragging = false;
            pointer = -1;

            const auto released = touched;
            touched.clear();

            if (owner.actions.release)
                for (const auto& address : released)
                    owner.actions.release (address);
        }

        void moveTo (juce::Point<float> position, bool fine)
        {
            const auto area = throwArea();

            if (area.getHeight() <= 0)
                return;

            if (byFinger)
            {
                /*  A FINGER: the page's finger (§125, BFF) - from where it
                    landed, the distance off the strip sideways dividing the
                    travel. */
                const auto off = model::outsideBand (static_cast<double> (position.x), 0.0,
                                                     static_cast<double> (getWidth()));
                shown = model::dbForFraction (finger.moveTo (-static_cast<double> (position.y), off,
                                                             static_cast<double> (area.getHeight())));
            }
            else
            {
                /*  MEASURED FROM WHERE THE HAND WENT DOWN rather than from
                    where the pointer is, so a press does not jump the fader to
                    the pointer. Shift divides the movement by ten, which is
                    the fine-drag every other drag in this window has. */
                const auto moved = (dragFrom - position.y) / static_cast<float> (area.getHeight());
                const auto scale = fine ? 0.1f : 1.0f;

                shown = model::dbForFraction (model::fractionForDb (held) + static_cast<double> (moved * scale));
            }

            //  A strip that closes a feedback loop goes no higher than it stands (§176, BUE).
            if (! isMaster && send().loops())
                shown = std::min (shown, send().levelDb);

            /*  OVER SEVERAL CUES THE SAME NUMBER OF DECIBELS FOR ALL (RA): the
                cap is the lead's, and every cue that sends here moves by what
                the lead has moved. A mix none of them sent to is made on every
                one at the hand's level, as one cue's silent strip is. */
            if (! owner.many())
                owner.levelWanted (at, shown);
            else if (! grabbed.empty())
                owner.levelsMoved (grabbed, shown - held);
            else
                owner.levelsSet (at, shown);

            owner.refresh();
        }

        void mouseDoubleClick (const juce::MouseEvent& event) override
        {
            //  The value's own double click is its editor's.
            if (event.eventComponent != this)
                return;

            //  Unity, which is where a strip is when nobody has decided otherwise.
            if (owner.many())
            {
                owner.askedSends.clear();
                owner.levelsSet (at, 0.0);
            }
            else
            {
                owner.levelWanted (at, 0.0);
            }
        }

        void mouseWheelMove (const juce::MouseEvent& event,
                             const juce::MouseWheelDetails& wheel) override
        {
            if (event.eventComponent != this)
                return;

            const auto clicks = juce::roundToInt (wheel.deltaY * 10.0f);

            if (clicks == 0)
                return;

            const auto stepped = model::stepDb (levelHere(), clicks, event.mods.isShiftDown());

            //  A turn of the wheel is a small drag: the same step for every cue (RA).
            if (! owner.many())
            {
                owner.levelWanted (at, stepped);
            }
            else if (const auto now = owner.levelsAt (at); ! now.empty())
            {
                owner.levelsMoved (now, stepped - levelHere());
            }
            else
            {
                owner.askedSends.clear();
                owner.levelsSet (at, stepped);
            }
        }

        void paint (juce::Graphics& g) override
        {
            /*  Named for what it is rather than `theme`, which is the
                owner's member and which a local of that name hides - GCC's
                -Wshadow and MSVC's C4458 both say so, and this file is inside
                the class that declares it. */
            const auto& look = owner.theme;
            const auto area = getLocalBounds();

            g.setColour (Look::colour (look, isMaster ? "panel-in" : "panel"));
            g.fillRect (area);

            //  The name, and under it what the output is - mono, stereo, its channels.
            auto head = area.reduced (scaled (gap, look), 0)
                            .withHeight (scaled (26, look));

            g.setColour (Look::colour (look, "ink"));
            g.setFont (Look::font (look, 12.0f));
            /*  THE DIAL'S MARK before the name of the strip whose level the
                master dial turns (2026-09-26). */
            const auto dialHere = ! owner.dialed.empty() && owner.levelAddressAt (at) == owner.dialed;

            g.drawFittedText ((dialHere ? juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x89 ")) : juce::String())
                                + (isMaster ? juce::String (owner.reading.cueKind == "aux" ? "Aux level" : "Cue level")
                                            : juce::String (send().name)
                                                + (send().channelWord == "Aux" ? juce::String::fromUTF8 (" \xe2\x80\xba") : juce::String())),
                              head.removeFromTop (scaled (14, look)), juce::Justification::centred, 1);

            g.setColour (Look::colour (look, "ink-faint"));
            g.setFont (Look::font (look, 10.0f));

            /*  "live" beside what the output is, while a locked show rides
                this send (2026-09-25): heard, and not saved until kept. */
            /*  OVER SEVERAL CUES, A MIX ONLY SOME OF THEM SEND TO SAYS HOW MANY
                (§30.11): a drag moves those, and a number typed gives the rest
                a send too. */
            const auto someOf = ! isMaster && owner.many() && send().having() < owner.reading.cues.size();

            /*  A FEEDBACK LOOP SAYS SO in the place of what the output is
                (§176, BUE): the hatch below is the shape, this is the word. */
            const auto loop = ! isMaster && send().loops();

            if (loop)
                g.setColour (Look::colour (look, "failed"));

            g.drawFittedText (isMaster ? juce::String ("a DCA over everything below")
                                       : loop ? juce::String ("feedback loop")
                                       : someOf ? juce::String (std::to_string (send().having()) + " of "
                                                                  + std::to_string (owner.reading.cues.size()) + " cues"
                                                                  + (send().live ? " - live" : ""))
                                                : juce::String (send().widthWord + " " + send().channelWord
                                                                  + (send().live ? " - live" : "")),
                              head, juce::Justification::centred, 1);

            //  The throw: a groove, a mark at unity, and the cap where the level is.
            const auto track = throwArea();
            const auto middle = track.getCentreX();

            g.setColour (Look::colour (look, "rule"));
            g.fillRect (juce::Rectangle<int> (middle - 1, track.getY(), 2, track.getHeight()));

            const auto placeOf = [&track] (double decibels)
            {
                return track.getBottom()
                         - juce::roundToInt (model::fractionForDb (decibels)
                                               * static_cast<double> (track.getHeight()));
            };

            /*  UNITY IS MARKED, because it is the one place on the throw that
                means something on its own and the taper does not put it where
                a ruler would. */
            g.setColour (Look::colour (look, "ink-off"));
            g.drawHorizontalLine (placeOf (0.0), static_cast<float> (track.getX()),
                                  static_cast<float> (track.getRight()));

            const auto level = levelHere();
            const auto cap = placeOf (level);

            /*  OVER SEVERAL CUES, THE SPREAD BEHIND THE CAP (§30.11): a band
                from the quietest to the loudest of them, the lead's cap on it,
                and the word "mixed" under the throw when they differ - the band
                is a shape and the word says it again (§4.8). */
            if (owner.many())
            {
                const auto [lowest, loudest] = spread();

                if (loudest - lowest > 0.005)
                {
                    const auto top = placeOf (loudest);
                    const auto bottom = placeOf (lowest);

                    g.setColour (Look::colour (look, "ink-off").withMultipliedAlpha (0.45f));
                    g.fillRect (juce::Rectangle<int> (track.getX() + 2, top - 1, track.getWidth() - 4, bottom - top + 2));

                    g.setColour (Look::colour (look, "ink-faint"));
                    g.setFont (Look::font (look, 10.0f));
                    g.drawFittedText ("mixed", captionArea(), juce::Justification::centred, 1);
                }
            }

            /*  A SILENT STRIP WITH NOTHING BEHIND IT is drawn dimmer, and the
                word under it says which it is - a send at silence and no send
                at all sound the same, and what differs is only whether there
                is an object to delete. */
            /*  AND A SEND SWITCHED OUT is dimmed the same way - the switch
                under it says which. */
            const auto live = isMaster || (send().present() && send().on);

            g.setColour (Look::colour (look, live ? "accent" : "ink-off"));
            g.fillRect (juce::Rectangle<int> (track.getX(), cap - 3, track.getWidth(), 6));

            /*  AND WHERE THE HAND MAY NOT GO, HATCHED (namespace draft §176,
                BUE): above the cap of a strip that closes a feedback loop -
                the whole throw, where there is no send to lower. */
            if (loop && cap - 3 > track.getY())
            {
                const auto barred = juce::Rectangle<int> (track.getX(), track.getY(), track.getWidth(),
                                                          cap - 3 - track.getY()).toFloat();
                const auto step = static_cast<float> (scaled (7, look));

                g.saveState();
                g.reduceClipRegion (barred.toNearestInt());
                g.setColour (Look::colour (look, "ink-off"));

                for (auto x = barred.getX() - barred.getHeight(); x < barred.getRight(); x += step)
                    g.drawLine (x, barred.getBottom(), x + barred.getHeight(), barred.getY(), 1.0f);

                g.restoreState();
            }
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (scaled (gap, owner.theme), 0);

            /*  Asked of the component rather than of the strip's kind: only
                a strip with a send to remove has one, and `throwArea` takes
                the same row back whether it is there or not so the throws all
                end at the same height. */
            if (drop.getParentComponent() != nullptr || onSwitch.getParentComponent() != nullptr)
            {
                auto row = area.removeFromBottom (scaled (18, owner.theme));

                if (drop.getParentComponent() != nullptr)
                    drop.setBounds (row.removeFromRight (scaled (20, owner.theme)));

                if (onSwitch.getParentComponent() != nullptr)
                    onSwitch.setBounds (row);
            }

            value.setBounds (area.removeFromBottom (scaled (18, owner.theme)));

            //  The width and its swap under the lean, each a row (§113).
            if (widthBar != nullptr && widthBar->getParentComponent() != nullptr)
            {
                auto row = area.removeFromBottom (scaled (18, owner.theme));
                swapButton.setBounds (row.removeFromRight (scaled (30, owner.theme)));
                row.removeFromRight (scaled (2, owner.theme));
                widthBar->setBounds (row);
            }

            if (leanBar != nullptr && leanBar->getParentComponent() != nullptr)
                leanBar->setBounds (area.removeFromBottom (scaled (18, owner.theme)));
        }

        SendMixerComponent& owner;
        std::size_t at;
        bool isMaster;

        juce::Label value;
        juce::TextButton drop;
        juce::ToggleButton onSwitch;
        std::unique_ptr<PlaceBar> leanBar, widthBar;    // the send's place (§113)
        juce::TextButton swapButton;

        double held = 0.0;      ///< where the level was when the hand went down
        double shown = 0.0;     ///< where the hand has asked for it to be
        bool dragging = false;
        float dragFrom = 0.0f;

        //  The hand on this strip (§125): its pointer, a finger's gearing, what it holds.
        int pointer = -1;
        bool byFinger = false;
        model::FingerDrag finger;
        std::set<std::string> touched;

        /*  Over several cues, every level at this strip when the hand went
            down, by address (§30.11). */
        std::vector<std::pair<std::string, double>> grabbed;
    };

    //==============================================================================
    std::string SendMixerComponent::levelAddressAt (std::size_t at) const
    {
        if (reading.subject.objectId.empty())
            return {};

        if (at == 0)
            return reading.rowAt ("level");

        //  A silent strip with no send behind it has no level to turn yet.
        if (at - 1 >= reading.sends.size() || reading.sends[at - 1].sendId.empty())
            return {};

        return "/godot/send/" + reading.sends[at - 1].sendId + "/level";
    }

    void SendMixerComponent::dialAt (std::size_t at)
    {
        if (actions.dial)
            if (const auto address = levelAddressAt (at); ! address.empty())
                actions.dial (address);
    }

    //==============================================================================
    void SendMixerComponent::pointerDown (std::size_t at, int pointer, juce::Point<float> position, int dragging)
    {
        for (const auto stale : turns.sweep (dragging))
            for (auto& strip : strips)
                if (strip->dragging && strip->pointer == stale)
                    strip->letGo();

        if (! turns.down (pointer) || at >= strips.size())
            return;

        auto& strip = *strips[at];

        //  ONE STRIP, ONE HAND (§125, BFB): a strip being ridden is not taken from its hand.
        if (strip.dragging)
            return;

        /*  THE SENDS A GESTURE OVER SEVERAL CUES ASKED TO BE MADE are
            forgotten when the first hand goes down, not every hand: a second
            finger landing must not have the first one's drag ask again. */
        const auto first = std::none_of (strips.begin(), strips.end(),
                                         [] (const auto& other) { return other->dragging; });

        if (first)
            askedSends.clear();

        strip.take (pointer, position);
        strip.repaint();
    }

    void SendMixerComponent::pointerMoved (std::size_t at, int pointer, juce::Point<float> position, bool fine)
    {
        if (at >= strips.size() || ! turns.owns (pointer))
            return;

        auto& strip = *strips[at];

        if (! strip.dragging || strip.pointer != pointer)
            return;

        strip.moveTo (position, fine);
    }

    void SendMixerComponent::pointerUp (std::size_t at, int pointer)
    {
        turns.up (pointer);

        if (at >= strips.size())
            return;

        auto& strip = *strips[at];

        if (! strip.dragging || strip.pointer != pointer)
            return;

        strip.letGo();
        refresh();
    }

    juce::Rectangle<int> SendMixerComponent::throwOf (std::size_t at) const
    {
        return at < strips.size() ? strips[at]->throwArea() : juce::Rectangle<int> {};
    }

    void SendMixerComponent::releaseHolds()
    {
        for (auto& strip : strips)
            if (strip->dragging)
                strip->letGo();

        turns.clear();
    }

    void SendMixerComponent::showDial (const std::string& address)
    {
        if (address == dialed)
            return;

        dialed = address;

        for (auto& strip : strips)
            strip->repaint();
    }

    //==============================================================================
    SendMixerComponent::SendMixerComponent (const model::Theme& themeToUse, Actions actionsToUse)
        : theme (themeToUse), actions (std::move (actionsToUse))
    {
        applyTheme (theme);
    }

    SendMixerComponent::~SendMixerComponent()
    {
        //  A hand still on a strip lets go of what it held: nothing else will (§125).
        releaseHolds();
    }

    void SendMixerComponent::applyTheme (const model::Theme& themeToUse)
    {
        theme = themeToUse;

        for (auto& strip : strips)
        {
            strip->value.setFont (Look::font (theme, 12.0f));
            strip->value.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
            strip->value.setColour (juce::Label::backgroundColourId,
                                    Look::colour (theme, "panel-in"));
        }

        repaint();
    }

    std::string SendMixerComponent::shapeOf() const
    {
        /*  THE IDENTITY OF THE DESK AND NOT ITS LEVELS. Rebuilt when a mix
            channel appears or goes, or when a send is made or deleted -
            retyped when a fader moves. Rebuilding on a level would take the
            focus out of the box somebody is typing a number into, twenty-five
            times a second. */
        /*  THE MIX CHANNELS AND NOT THE SENDS. A send appearing or going is
            NOT a change of shape: the strip was already there, drawn at
            silence, and the only visible difference is whether it has a cross.
            Rebuilding on it would destroy the very component the hand is
            dragging, mid-drag - which is exactly what raising a silent fader
            does, so the first move of every new send killed itself. */
        std::string out = reading.subject.objectId + "!" + reading.notice;

        for (const auto& strip : reading.sends)
            out += "|" + strip.busId;

        return out;
    }

    void SendMixerComponent::show (const model::FootReading& readingToUse)
    {
        const auto was = shapeOf();
        reading = readingToUse;

        if (shapeOf() != was)
            rebuild();
        else
            refresh();

        /*  AND THE LEVEL THE HAND WAS ASKING FOR, now that the object it
            needed exists. The `send.create` went out on the drag; the level
            goes out here, on the first pass where the tree has the new send in
            it - the same two-step the importer uses to make a cue and then
            fill it in. Outside the rebuild branch, because a send arriving is
            no longer a change of shape. */
        /*  ONE PENDING SEND PER MIX (§125): two fingers raising two silent
            strips at once wait for two sends, each with its own level. And a
            hand still on the strip holds the new send's level before writing
            it, so the ride goes on as one step. */
        const auto waiting = awaiting;

        for (const auto& [busId, wanted] : waiting)
            for (std::size_t at = 0; at < reading.sends.size(); ++at)
                if (reading.sends[at].busId == busId && reading.sends[at].present())
                {
                    awaiting.erase (busId);

                    if (at + 1 < strips.size() && strips[at + 1]->dragging)
                        strips[at + 1]->hold ("/godot/send/" + reading.sends[at].sendId + "/level");

                    levelWanted (at + 1, wanted);
                    break;
                }
    }

    void SendMixerComponent::rebuild()
    {
        releaseHolds();
        strips.clear();
        removeAllChildren();

        /*  NOTHING TO DRAW MEANS A SENTENCE AND NOT AN EMPTY DESK. The
            reading has already worked out which of the three it is; here it
            is only a matter of not drawing strips over the top of it. */
        if (! reading.notice.empty())
            return;

        //  The master first, then one per mix channel in the output list's order.
        strips.push_back (std::make_unique<Strip> (*this, 0u));

        for (std::size_t at = 0; at < reading.sends.size(); ++at)
            strips.push_back (std::make_unique<Strip> (*this, at + 1));

        for (auto& strip : strips)
            addAndMakeVisible (*strip);

        applyTheme (theme);
        refresh();
        resized();
    }

    void SendMixerComponent::refresh()
    {
        for (auto& strip : strips)
        {
            /*  THE CROSS FOLLOWS THE SEND rather than the strip, and it is
                here rather than in the constructor because a send arriving is
                no longer a rebuild: there is something to delete now, so there
                is a cross, and the strip it belongs to has not moved. */
            /*  OVER SEVERAL CUES, NO CROSS (§30.11, TK): taking six sends away
                would be six deletes, six steps of Undo, for one press - a drag
                to the bottom or the switch is the gesture there. The switch
                stands for every cue that sends here, and says how many are on
                when they differ. */
            const auto several = many();

            strip->showCross (! strip->isMaster && strip->send().present() && ! strip->send().live && ! several);
            strip->showSwitch (! strip->isMaster && (several ? strip->send().having() > 0 : strip->send().present()));

            if (! strip->isMaster)
            {
                const auto having = several ? strip->send().having() : std::size_t { 0 };
                const auto on = several ? strip->send().onCount() : std::size_t { 0 };
                const auto split = several && on != 0 && on != having;

                strip->onSwitch.setToggleState (several ? having > 0 && on == having : strip->send().on,
                                                juce::dontSendNotification);
                strip->onSwitch.setButtonText (split ? "on " + juce::String (on) + " of " + juce::String (having)
                                                     : juce::String ("on"));

                /*  A FEEDBACK LOOP (namespace draft §176, BUE): its switch may go
                    off and not back on, and the strip says why under the hand.
                    Words mine, owed the author's. */
                const auto& here = strip->send();
                strip->onSwitch.setEnabled (! (here.loops() && ! here.on));
                strip->setTooltip (! here.loops() ? juce::String()
                                   : juce::String (here.loop == "self"
                                                     ? "Feedback loop: this is the aux itself - a send into it would make it hear itself."
                                                     : "Feedback loop: " + here.name + " already comes back into this aux - a send"
                                                       " into it would make this aux hear itself.")
                                       + (here.present() ? " This send was there before: it can be lowered, switched off"
                                                           " or taken away, never raised."
                                                         : " No send is made here."));

                /*  THE PLACE ROW (namespace draft §113), over one cue with a
                    send here whose shape hears a lean - and over several cues
                    none, their shapes being each their own. */
                const auto& shape = strip->send().placement;
                const auto placed = ! several && strip->send().present();
                strip->showPlace (placed && (shape == "pan" || shape == "stereo" || shape == "fold"),
                                  placed && shape == "stereo");
                strip->leanBar->setValue (strip->send().lean());
                strip->leanBar->setLit (strip->send().on);
                strip->widthBar->setValue (strip->send().width);
                strip->widthBar->setLit (strip->send().on);
                strip->swapButton.setToggleState (strip->send().swap, juce::dontSendNotification);
            }

            if (strip->value.isBeingEdited())
                continue;

            strip->value.setText (model::faderText (strip->levelHere()),
                                  juce::dontSendNotification);
            strip->repaint();
        }
    }

    void SendMixerComponent::switchAt (std::size_t at, bool on)
    {
        if (at == 0 || at - 1 >= reading.sends.size())
            return;

        /*  OVER SEVERAL CUES, EVERY SEND THERE IS TO THE ONE STATE, as one
            write (§30.11). A cue with no send into this mix is given none: a
            send made by a switch would be born at the row's nought, full level,
            on a cue nobody raised (TM). */
        if (many())
        {
            std::vector<std::pair<std::string, std::string>> writes;

            for (const auto& share : reading.sends[at - 1].each)
                if (share.present())
                    writes.emplace_back ("/godot/send/" + share.sendId + "/on", on ? "true" : "false");

            if (! writes.empty() && actions.setMany)
                actions.setMany (writes);

            return;
        }

        if (! reading.sends[at - 1].present() || ! actions.set)
            return;

        //  A feedback loop goes off and stays off (§176, BUE).
        if (on && reading.sends[at - 1].loops() && ! reading.sends[at - 1].on)
            return;

        actions.set ("/godot/send/" + reading.sends[at - 1].sendId + "/on", on ? "true" : "false");
    }

    void SendMixerComponent::placeAt (std::size_t at, const std::string& row, const std::string& text)
    {
        if (at == 0 || at - 1 >= reading.sends.size() || row.empty() || ! actions.set)
            return;

        if (! reading.sends[at - 1].present())
            return;

        actions.set ("/godot/send/" + reading.sends[at - 1].sendId + "/" + row, text);
    }

    std::vector<std::pair<std::string, double>> SendMixerComponent::levelsAt (std::size_t at) const
    {
        std::vector<std::pair<std::string, double>> out;

        if (at == 0)
        {
            for (std::size_t index = 0; index < reading.cues.size() && index < reading.cueLevels.size(); ++index)
                out.emplace_back ("/godot/cue/" + reading.cues[index] + "/level", reading.cueLevels[index]);

            return out;
        }

        if (at - 1 >= reading.sends.size())
            return out;

        for (const auto& share : reading.sends[at - 1].each)
            if (share.present())
                out.emplace_back ("/godot/send/" + share.sendId + "/level", share.levelDb);

        return out;
    }

    std::vector<std::string> SendMixerComponent::missingAt (std::size_t at) const
    {
        std::vector<std::string> out;

        if (at == 0 || at - 1 >= reading.sends.size())
            return out;

        for (const auto& share : reading.sends[at - 1].each)
            if (! share.present())
                out.push_back (share.cueId);

        return out;
    }

    void SendMixerComponent::levelsMoved (const std::vector<std::pair<std::string, double>>& from, double decibels)
    {
        if (! from.empty() && actions.setMany)
            actions.setMany (model::levelsMovedBy (from, decibels));
    }

    void SendMixerComponent::levelsSet (std::size_t at, double decibels)
    {
        std::vector<std::string> addresses;

        for (const auto& held : levelsAt (at))
            addresses.push_back (held.first);

        if (! addresses.empty() && actions.setMany)
            actions.setMany (model::levelsSetTo (addresses, decibels));

        /*  AND A SEND FOR EVERY CUE THAT HAS NONE INTO THIS MIX, born at the
            level asked for (TM) - each its own `send.create`, so its own step
            of Undo: a send is an object, and making one is not a value the set
            above could carry. Asked once a gesture. */
        if (at == 0 || at - 1 >= reading.sends.size() || ! actions.createSend)
            return;

        const auto busId = reading.sends[at - 1].busId;

        for (const auto& cueId : missingAt (at))
            if (askedSends.insert (cueId + " " + busId).second)
                actions.createSend (cueId, busId, std::round (std::clamp (decibels, model::silenceDb, model::loudestDb) * 10.0) / 10.0);
    }

    void SendMixerComponent::levelWanted (std::size_t at, double decibels)
    {
        auto level = std::clamp (decibels, model::silenceDb, model::loudestDb);

        //  Nought is the master strip; the sends are one along from it.
        if (at == 0)
        {
            if (actions.set)
                actions.set (reading.rowAt ("level"),
                             osc::formatDouble (std::round (level * 10.0) / 10.0));

            return;
        }

        const auto which = at - 1;

        if (which >= reading.sends.size())
            return;

        const auto& strip = reading.sends[which];

        /*  A STRIP THAT CLOSES A FEEDBACK LOOP (namespace draft §176, BUE): no
            send is made there, and one already there goes no higher than it
            stands - the document's own rule, kept here so a hand is not
            answered with a refusal for every frame of a drag. */
        if (strip.loops())
        {
            if (! strip.present())
                return;

            level = std::min (level, strip.levelDb);
        }

        /*  RAISING A STRIP THAT IS NOT THERE YET MAKES IT. The document holds
            a `Send` only where somebody set one, so the first move of a silent
            fader is two writes: the object, then the level once the tree has
            published it. Held here rather than sent blind, because the
            identifier the level has to be addressed to does not exist yet. */
        if (! strip.present())
        {
            if (actions.createSend)
            {
                /*  ONCE PER DRAG, not once per mouse-move. A drag sends fifty
                    of these a second and the document refuses every duplicate
                    after the first - correctly, but it would put fifty
                    refusals in the log for one gesture. The level keeps
                    catching up; only the making of the object is once. */
                const auto asked = awaiting.count (strip.busId) != 0;

                awaiting[strip.busId] = level;

                /*  BORN AT THE LEVEL ASKED FOR, rounded as every level
                    here is, so the voice never passes through the row's
                    default of nought on its way (2026-09-25). The write
                    below, once the send exists, carries the hand on from
                    wherever it has got to since. */
                if (! asked)
                    actions.createSend (reading.subject.objectId, strip.busId,
                                        std::round (level * 10.0) / 10.0);
            }

            return;
        }

        if (actions.set)
            actions.set ("/godot/send/" + strip.sendId + "/level",
                         osc::formatDouble (std::round (level * 10.0) / 10.0));
    }

    void SendMixerComponent::removeAt (std::size_t at)
    {
        if (at == 0)
            return;                 // the master is not a send and has no cross

        const auto which = at - 1;

        if (which < reading.sends.size() && reading.sends[which].present() && actions.removeSend)
            actions.removeSend (reading.sends[which].sendId);
    }

    void SendMixerComponent::paint (juce::Graphics& g)
    {
        g.fillAll (Look::colour (theme, "panel"));

        if (! reading.notice.empty())
        {
            g.setColour (Look::colour (theme, "ink-dim"));
            g.setFont (Look::font (theme, 13.0f));
            g.drawFittedText (juce::String (reading.notice),
                              getLocalBounds().reduced (scaled (12, theme), scaled (6, theme)),
                              juce::Justification::centred, 3);
            return;
        }

        /*  A RULE BETWEEN THE MASTER AND THE SENDS, because they are different
            kinds of number: one is what the cue is, the others are where it
            also goes. */
        if (! strips.empty())
        {
            const auto x = strips.front()->getRight() + scaled (gap, theme) / 2;

            g.setColour (Look::colour (theme, "rule"));
            g.fillRect (juce::Rectangle<int> (x, 0, 1, getHeight()));
        }
    }

    void SendMixerComponent::resized()
    {
        auto area = getLocalBounds().reduced (scaled (gap, theme));
        const auto width = scaled (stripWidth, theme);

        for (auto& strip : strips)
        {
            strip->setBounds (area.removeFromLeft (width));
            area.removeFromLeft (scaled (gap, theme));
        }
    }
}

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

#include <wfg/client/ui/InspectorComponent.h>

#include <wfg/client/model/Text.h>
#include <wfg/client/model/TimeText.h>

#include <wfg/client/ui/FadeShapeDrawing.h>
#include <wfg/client/ui/KeyNames.h>
#include <wfg/client/ui/Look.h>
#include <wfg/client/ui/MenuHold.h>

#include <wfg/engine/osc/OscValue.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace wfg::client::ui
{
    /*  A DRAWER'S HEAD, drawn rather than made of a label and a button: one
        thing to press, carrying three tellings of one state - the twist's
        direction, the rows under it or not, and while shut how many there are
        (§4.8: a shape and a number, never a colour alone). The icon says which
        drawer it is before the word does. */
    class InspectorComponent::DrawerHead final : public juce::Component,
                                                 public juce::SettableTooltipClient
    {
    public:
        explicit DrawerHead (const model::Theme& themeToUse) : look (themeToUse)
        {
            setWantsKeyboardFocus (false);
            setMouseClickGrabsKeyboardFocus (false);
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }

        void set (const juce::String& wordToUse, model::Icon iconToUse, const std::string& accentToUse,
                  bool shutToUse, int countToUse, bool idleToUse)
        {
            if (wordToUse == word && iconToUse == icon && accentToUse == accent && shutToUse == shut
                  && countToUse == count && idleToUse == idle)
                return;

            word = wordToUse;
            icon = iconToUse;
            accent = accentToUse;
            shut = shutToUse;
            count = countToUse;
            idle = idleToUse;

            setTooltip (shut ? "Opens this drawer" : "Shuts this drawer");
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto area = getLocalBounds();
            const auto height = area.getHeight();

            //  A band, and a rule along its top: a drawer reads as the front of something.
            g.setColour (Look::colour (look, "panel-high").withAlpha (over ? 0.95f : 0.6f));
            g.fillRect (area);
            g.setColour (Look::colour (look, "rule"));
            g.fillRect (area.removeFromTop (1));

            area.removeFromLeft (height / 5);

            /*  THE TWIST, DRAWN: right when shut, down when open, as every
                other thing in this window that opens does. */
            {
                const auto twist = area.removeFromLeft (height * 2 / 3).toFloat();
                const auto side = static_cast<float> (height) * 0.2f;
                const auto c = twist.getCentre();

                juce::Path triangle;

                if (shut)
                    triangle.addTriangle (c.x - side * 0.6f, c.y - side, c.x - side * 0.6f, c.y + side,
                                          c.x + side * 0.9f, c.y);
                else
                    triangle.addTriangle (c.x - side, c.y - side * 0.6f, c.x + side, c.y - side * 0.6f,
                                          c.x, c.y + side * 0.9f);

                g.setColour (Look::colour (look, "ink-dim"));
                g.fillPath (triangle);
            }

            const auto iconSide = static_cast<float> (height) * 0.62f;
            icons::draw (g, icon, area.removeFromLeft (height).toFloat().withSizeKeepingCentre (iconSide, iconSide),
                         Look::colour (look, accent.c_str()));

            area.removeFromLeft (height / 6);

            const auto font = Look::font (look, 11.5f);
            const auto text = word.toUpperCase();

            g.setFont (font);
            g.setColour (Look::colour (look, idle ? "ink-off" : "ink-dim"));
            g.drawText (text, area, juce::Justification::centredLeft, true);

            /*  SHUT, IT SAYS HOW MUCH IS IN IT - and when none of it means
                anything for this cue, says that too, which is why it shut. */
            if (shut && count > 0)
            {
                area.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (font, text) + height / 3);

                g.setFont (Look::font (look, 11.0f));
                g.setColour (Look::colour (look, "ink-off"));
                g.drawText (juce::String (count) + (count == 1 ? " row" : " rows")
                              + (idle ? juce::String (", not for this cue") : juce::String()),
                            area, juce::Justification::centredLeft, true);
            }
        }

        void mouseEnter (const juce::MouseEvent&) override { over = true; repaint(); }
        void mouseExit (const juce::MouseEvent&) override { over = false; repaint(); }


    private:
        const model::Theme& look;
        juce::String word;
        model::Icon icon = model::Icon::none;
        std::string accent = "ink-faint";
        bool shut = false, idle = false, over = false;
        int count = 0;
    };

    /*  A VALUE'S BOX, which keeps the wheel when what it holds is a number the
        wheel turns (namespace draft §74, AQP) and passes it on otherwise - up
        to the viewport, which scrolls. */
    class InspectorComponent::NumberBox final : public juce::Label
    {
    public:
        std::function<bool (const juce::MouseEvent&, const juce::MouseWheelDetails&)> onWheel;

        void mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
        {
            if (onWheel != nullptr && onWheel (event, wheel))
                return;

            juce::Label::mouseWheelMove (event, wheel);
        }
    };

    /*  THE KEY LINE'S BUTTON, which says when the focus leaves it: a click
        anywhere else stops it listening (namespace draft §74). */
    class KeyButton final : public juce::TextButton
    {
    public:
        std::function<void()> onFocusLost;

        void focusLost (FocusChangeType cause) override
        {
            juce::TextButton::focusLost (cause);

            if (onFocusLost != nullptr)
                onFocusLost();
        }
    };

    /*  ONE ROW OF THE PANEL: a name, and whatever the node says its value
        should be edited with. A heading carries no field and draws itself. */
    struct InspectorComponent::Line
    {
        model::Field field;
        bool isHeading = false;
        bool isDetail = false;
        juce::String headingText;

        /*  WHICH DRAWER THE LINE IS IN - its block's heading, or "details" -
            and, for a heading, the drawer's own head. */
        std::string drawer;
        std::unique_ptr<DrawerHead> head;

        juce::Label name;
        NumberBox box;                      ///< editable in place, for text and numbers
        juce::ToggleButton toggle;          ///< a `T` row is a switch, not a word to type
        juce::ComboBox choice;              ///< a closed set of values is a choice, not typing
        MenuHold menuHold;                  ///< the poll leaves `choice` alone while a hand is in it
        juce::uint32 loopsTouchedAt = 0;    ///< and the loop's boxes a moment after a click on them (B161)
        typedBox::Answer<std::string> answer;   ///< what the show says while `box` is open

        /*  THE LOOP CONTROL, which is three questions and one integer: does it
            repeat at all, for ever or a set number of times, and how many.
            Written as the author asked for it (2026-09-18): "First [x]Loop if
            checked [x] infinite if unchecked [123] loops". */
        juce::ToggleButton repeats { "loop" }, forever { "for ever" };

        /** The file control's other half: the box takes a name, this goes looking. */
        juce::TextButton browse { "..." };

        /*  AND A MOVIE PLAYED AS A PREVIEW, ITS WAY TO HAP (namespace draft
            §39, the author's niggle of 2026-10-07: "a '-> HAP' button to
            convert a preview video would be nice next to the file
            reference"). Shown only while the window says so (`showHap`). */
        juce::TextButton hap { juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92 HAP")) };

        /*  The direct-out menu's other half: a door to the send mixer, beside
            the output the cue lands on rather than on a row of its own
            (author, 2026-09-22: "add a button next to this drop down menu").
            The two belong together - where a cue goes, and how much of it goes
            everywhere else, are one question asked twice. */
        juce::TextButton sends { "Sends" };

        /*  A DOOR RATHER THAN A DECISION: the button that opens the panel at
            the foot on this cue. It spans the row instead of sitting in the
            value column, because everything in that column is a number or a
            word the document keeps and this is neither. */
        juce::TextButton opener;

        /*  THE TALL BOX for a field written at length - notes - several
            lines, wrapped, Return starting a new one, committed when the
            focus leaves (author, 2026-09-18: "the edit field in the
            inspector is too limited for this"). */
        juce::TextEditor editor;

        /*  THE KEY LINE (namespace draft §74): the button that takes the next
            key, and the cross that takes the key away. */
        KeyButton capture;
        juce::TextButton clearKey { "x" };

        /*  A FADE'S CUSTOM SHAPE, drawn (namespace draft §158): made for a
            `shape` row alone, four rows tall. */
        std::unique_ptr<FadeShapeDrawing> drawing;

        /*  A SOUND TRIGGER'S METER, its two levels marked (namespace draft
            §168): made for a `levelMeter` row alone. */
        std::unique_ptr<SoundMeterComponent> meter;
    };

    namespace
    {
        /*  THE CUE AN ADDRESS IS A ROW OF, `/godot/cue/<id>/<row>`, or empty. */
        std::string cueOfAddress (const std::string& address)
        {
            const std::string prefix = "/godot/cue/";

            if (address.rfind (prefix, 0) != 0)
                return {};

            const auto slash = address.find ('/', prefix.size());
            return slash == std::string::npos ? std::string {} : address.substr (prefix.size(), slash - prefix.size());
        }

        /*  ONE INTEGER, THREE QUESTIONS, and the mapping written out once so
            that reading it and writing it cannot drift:

                0   for ever      the ambience bed
                1   no repeat     plays its round and is done
                N   N rounds

            The engine's own word for zero is "for ever", which is what makes
            `loops` unlike every other count in the show and is exactly what a
            bare box could not say. */
        constexpr int loopsForever = 0;
        constexpr int loopsOnce = 1;

        int loopsFrom (const std::string& value)
        {
            const auto number = osc::parseDouble (value);
            return number.has_value() ? static_cast<int> (*number) : loopsOnce;
        }
    }

    //==========================================================================
    //  A sound trigger's meter (namespace draft §168)
    SoundMeterComponent::SoundMeterComponent (const model::Theme& theme) : look (theme)
    {
        setWantsKeyboardFocus (false);
        setMouseClickGrabsKeyboardFocus (false);
    }

    void SoundMeterComponent::show (double levelNow, double startSaid, double resetSaid, bool isLive)
    {
        /*  WHAT WAS LET GO OF, UNTIL THE SHOW SAYS IT BACK: the poll in flight
            when a mark was dropped still carries the old level, and a mark
            jumping back for a frame reads as a drag that did not take. Given a
            second and a half, as the page gives a box (views/values.js). */
        if (sent != Mark::none)
        {
            const auto said = sent == Mark::start ? startSaid : resetSaid;

            if (std::abs (said - sentDb) < 0.01 || juce::Time::getMillisecondCounter() - sentAt > 1500u)
                sent = Mark::none;
            else if (sent == Mark::start)
                startSaid = sentDb;
            else
                resetSaid = sentDb;
        }

        //  A mark in a hand stays where the hand has it.
        if (held == Mark::start)
            startSaid = start;
        else if (held == Mark::reset)
            resetSaid = reset;

        if (std::abs (levelNow - meter) < 0.001 && std::abs (startSaid - start) < 0.001
              && std::abs (resetSaid - reset) < 0.001 && isLive == live)
            return;

        meter = levelNow;
        start = startSaid;
        reset = resetSaid;
        live = isLive;
        repaint();
    }

    juce::Rectangle<float> SoundMeterComponent::barArea() const
    {
        //  Room at each end for a mark's head at the scale's edge.
        return getLocalBounds().toFloat().reduced (5.0f, 1.0f);
    }

    float SoundMeterComponent::xOf (double db) const
    {
        const auto bar = barArea();
        const auto at = juce::jlimit (0.0, 1.0, (db - floorDb) / (topDb - floorDb));

        return bar.getX() + static_cast<float> (at) * bar.getWidth();
    }

    double SoundMeterComponent::dbAt (float x) const
    {
        const auto bar = barArea();
        const auto at = bar.getWidth() > 0.0f ? (x - bar.getX()) / bar.getWidth() : 0.0f;
        const auto db = floorDb + juce::jlimit (0.0, 1.0, static_cast<double> (at)) * (topDb - floorDb);

        return std::round (db * 2.0) / 2.0;
    }

    SoundMeterComponent::Mark SoundMeterComponent::markNear (float x) const
    {
        constexpr float reach = 6.0f;

        const auto toStart = std::abs (x - xOf (start));
        const auto toReset = std::abs (x - xOf (reset));

        if (toStart > reach && toReset > reach)
            return Mark::none;

        //  Both within reach, on top of each other: the nearer, the start on a tie.
        return toStart <= toReset ? Mark::start : Mark::reset;
    }

    bool SoundMeterComponent::pressAt (float x)
    {
        if (! live)
            return false;

        held = markNear (x);
        moved = false;

        return held != Mark::none;
    }

    void SoundMeterComponent::dragTo (float x)
    {
        if (held == Mark::none)
            return;

        const auto db = dbAt (x);

        if (held == Mark::start)
        {
            const auto kept = std::max (db, reset);
            moved = moved || std::abs (kept - start) > 0.001;
            start = kept;
        }
        else
        {
            const auto kept = std::min (db, start);
            moved = moved || std::abs (kept - reset) > 0.001;
            reset = kept;
        }

        repaint();
    }

    void SoundMeterComponent::letGo()
    {
        const auto mark = std::exchange (held, Mark::none);

        if (mark == Mark::none || ! moved)
            return;

        moved = false;
        sent = mark;
        sentDb = mark == Mark::start ? start : reset;
        sentAt = juce::Time::getMillisecondCounter();

        if (onCommit != nullptr)
            onCommit (mark, sentDb);
    }

    void SoundMeterComponent::mouseDown (const juce::MouseEvent& event) { pressAt (event.position.x); }
    void SoundMeterComponent::mouseDrag (const juce::MouseEvent& event) { dragTo (event.position.x); }
    void SoundMeterComponent::mouseUp (const juce::MouseEvent&)         { letGo(); }

    void SoundMeterComponent::mouseMove (const juce::MouseEvent& event)
    {
        setMouseCursor (live && markNear (event.position.x) != Mark::none ? juce::MouseCursor::LeftRightResizeCursor
                                                                          : juce::MouseCursor::NormalCursor);
    }

    juce::String SoundMeterComponent::getTooltip()
    {
        const auto said = [] (double db) { return juce::String (model::shownNumber (db, "dB")) + " dB"; };

        switch (markNear (static_cast<float> (getMouseXYRelative().x)))
        {
            case Mark::start: return "Presses above " + said (start) + " - drag to move";
            case Mark::reset: return "Ready again below " + said (reset) + " - drag to move";
            case Mark::none:  break;
        }

        return meter <= -119.5 ? juce::String ("Hears nothing") : "Hears " + said (meter);
    }

    void SoundMeterComponent::paint (juce::Graphics& g)
    {
        const auto bar = barArea();
        const auto alpha = live ? 1.0f : 0.4f;

        g.setColour (Look::colour (look, "panel-in").withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (bar, 2.0f);

        //  The level: under the start in a quiet ink, over it in a second shade.
        const auto lane = bar.reduced (0.0f, bar.getHeight() * 0.22f);
        const auto levelX = xOf (meter);
        const auto startX = xOf (start);

        if (levelX > lane.getX())
        {
            g.setColour (Look::colour (look, "ink-faint").withMultipliedAlpha (alpha));
            g.fillRect (lane.withRight (std::min (levelX, startX)));

            if (levelX > startX)
            {
                g.setColour (Look::colour (look, "live").withMultipliedAlpha (alpha));
                g.fillRect (lane.withLeft (startX).withRight (levelX));
            }
        }

        //  The scale, a tick every 12 dB.
        g.setColour (Look::colour (look, "rule").withMultipliedAlpha (alpha));

        for (auto db = floorDb + 12.0; db < topDb; db += 12.0)
            g.fillRect (juce::Rectangle<float> (xOf (db) - 0.5f, bar.getBottom() - 3.0f, 1.0f, 3.0f));

        const auto ink = Look::colour (look, "ink").withMultipliedAlpha (alpha);
        const auto head = 4.5f;

        /*  THE RESET: a dashed line under a hollow head - where it is ready
            again, drawn first so the start's solid mark is over it. */
        {
            const auto x = xOf (reset);
            const float dashes[] { 2.5f, 2.0f };

            g.setColour (ink);
            g.drawDashedLine (juce::Line<float> (x, bar.getY() + head * 1.5f, x, bar.getBottom()), dashes, 2, 1.0f);

            juce::Path triangle;
            triangle.addTriangle (x - head, bar.getY(), x + head, bar.getY(), x, bar.getY() + head * 1.5f);
            g.strokePath (triangle, juce::PathStrokeType (1.0f));
        }

        //  THE START: a solid line under a filled head - where it presses.
        {
            g.setColour (ink);
            g.fillRect (juce::Rectangle<float> (startX - 1.0f, bar.getY() + head, 2.0f, bar.getHeight() - head));

            juce::Path triangle;
            triangle.addTriangle (startX - head, bar.getY(), startX + head, bar.getY(), startX, bar.getY() + head * 1.5f);
            g.fillPath (triangle);
        }
    }

    InspectorComponent::InspectorComponent (const model::Theme& themeToUse, Actions actionsToUse)
        : actions (std::move (actionsToUse)), theme (themeToUse)
    {
        heading.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (heading);

        /*  THE FOLD THE AUTHOR ASKED FOR, on the page in these words: "we could
            hide the internal stuff like the various UIDs, hash and other things
            that are not really necessary for the user". */
        /*  A WAY OUT (author, 2026-09-18: "we also need a way to deselect and
            close the Inspector. There can be a [x] close box icon at the top of
            the inspector"). It clears the SELECTION rather than hiding a pane,
            which is the honest thing: this panel is here because a cue is
            picked, so the way to be rid of it is to pick nothing - and the two
            list panes take the width back by themselves. */
        closeButton.setWantsKeyboardFocus (false);
        closeButton.onClick = [this] { if (actions.close) actions.close(); };
        addAndMakeVisible (closeButton);

        /*  THE FOLD'S HEAD LIVES AMONG THE LINES, not at the foot of the
            pane: the author found it "sitting at the bottom of the window"
            (2026-09-18), a screen away from the fields it folds. It stands
            where the details begin, so opening it puts them right under it.
            Since 2026-09-30 it is one drawer among the others, drawn as they
            are and twisting the way they do. */
        detailsHead = std::make_unique<DrawerHead> (theme);
        content.addAndMakeVisible (*detailsHead);

        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);

        /*  EVERY PRESS ON A LINE IS HEARD HERE TOO, before the box takes it
            to edit: a click or a touch on a number is what puts it on the
            master dial (mouseDown, below). */
        content.addMouseListener (this, true);

        applyTheme (theme);
    }

    juce::String InspectorComponent::nameOf (const model::Field& field) const
    {
        const auto name = juce::String (field.label.empty() ? field.name : field.label);

        if (dialed.empty() || field.address != dialed)
            return name;

        return juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x89 ")) + name;
    }

    void InspectorComponent::markDial()
    {
        for (auto& line : lines)
        {
            if (line->isHeading)
                continue;

            const auto on = ! dialed.empty() && line->field.address == dialed;
            line->name.setText (nameOf (line->field), juce::dontSendNotification);
            line->box.setColour (juce::Label::outlineColourId,
                                 on ? Look::colour (theme, "picked") : juce::Colours::transparentBlack);
        }
    }

    void InspectorComponent::showHap (const HapOffer& offer)
    {
        if (offer.shown == hapOffer.shown && offer.words == hapOffer.words && offer.tooltip == hapOffer.tooltip)
            return;

        const auto relayOut = offer.shown != hapOffer.shown;
        hapOffer = offer;

        if (relayOut)
            resized();
        else
            for (auto& line : lines)
                if (line->hap.isVisible())
                {
                    line->hap.setButtonText (hapOffer.words);
                    line->hap.setTooltip (hapOffer.tooltip);
                }
    }

    void InspectorComponent::showDial (const std::string& address)
    {
        if (address == dialed)
            return;

        dialed = address;
        markDial();
    }

    /*  A PRESS ON A LINE'S NAME OR ITS VALUE puts that number on the master
        dial (author, 2026-09-26: "any click or touch"), and anything else here
        is left to the control it landed on. Only a number the dial can turn
        is sent; the window decides nothing else about it. */
    void InspectorComponent::mouseDown (const juce::MouseEvent& event)
    {
        if (event.mods.isPopupMenu())
            if (auto menu = bindMenuFor (event.eventComponent))
            {
                menu->showMenuAsync (juce::PopupMenu::Options().withMousePosition());
                return;
            }

        pressedOn (event.eventComponent);
    }

    std::optional<juce::PopupMenu> InspectorComponent::bindMenuFor (const juce::Component* hit)
    {
        if (hit == nullptr || ! actions.bind)
            return std::nullopt;

        for (auto& line : lines)
        {
            if (hit != &line->name && hit != &line->box && ! line->box.isParentOf (hit))
                continue;

            /*  ONE CUE'S NUMBER: over several picked cues there is no one
                number for a control to move. */
            const auto& field = line->field;

            if (! model::mayDial (field) || ! field.addresses.empty() || field.address.empty())
                return std::nullopt;

            const auto address = field.address;
            const auto own = "/godot/cue/" + drawnCue + "/";
            const auto ofThisCue = ! drawnCue.empty() && address.rfind (own, 0) == 0
                                     && address.find ('/', own.size()) == std::string::npos;

            juce::PopupMenu menu;
            menu.addItem ("Bind a control to it", [this, address] { actions.bind (address, {}); });

            /*  ONE OF THIS CUE'S OWN ROWS may be bound for its runs alone, by
                the row's name, so the binding goes where the cue is copied. */
            if (ofThisCue)
                menu.addItem ("Bind a control to it while this cue runs",
                              [this, address, cue = drawnCue] { actions.bind (address, cue); });

            if (actions.boundTo)
            {
                const auto bound = actions.boundTo (address);

                if (! bound.empty())
                    menu.addSeparator();

                for (const auto& [id, words] : bound)
                    menu.addItem ("Unbind " + juce::String::fromUTF8 (words.c_str()),
                                  [this, bindingId = id] { if (actions.unbind) actions.unbind (bindingId); });
            }

            return menu;
        }

        return std::nullopt;
    }

    /*  HEARD FOR EVERY WHEEL MOVEMENT OVER THE PANEL - the listener on
        `content` - after the box under it has had it. One no box took is a
        scroll, and starts the latch `wheeledOn` reads; what this did before is
        done after, as it was. */
    void InspectorComponent::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
    {
        if (std::exchange (wheelTaken, false))
            return;

        scrolledUnder (event.getScreenPosition().toFloat(), juce::Time::getMillisecondCounterHiRes());
        juce::Component::mouseWheelMove (event, wheel);
    }

    void InspectorComponent::scrolledUnder (juce::Point<float> pointer, double atMs)
    {
        scrolledAtMs = atMs;
        scrolledWhere = pointer;
    }

    bool InspectorComponent::wheeledOn (const juce::Component* hit, float deltaY, bool fine,
                                        std::optional<juce::Point<float>> pointer)
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();

        /*  A SCROLL PASSING OVER A BOX KEEPS SCROLLING. A wheel that moved the
            panel a moment ago is somebody reading down it, and a number it
            happens to cross on the way must not move. */
        if (now - scrolledAtMs < scrollLatchMs)
            return false;

        /*  ONLY A NUMBER THE POINTER WAS PUT ON TURNS (the author, 2026-12-17:
            "Can the values change only when the scroll is initiated on a
            value box?"). A box the panel brought under a pointer that has not
            moved since is one the scroll reached, not one somebody chose, so a
            scroll read a notch at a time - pauses longer than the latch above
            between notches - goes on scrolling. A nudge of the pointer, a few
            pixels, hands the wheel back to the box under it. */
        if (pointer.has_value() && scrolledWhere.has_value())
        {
            if (pointer->getDistanceFrom (*scrolledWhere) < pointerStillPx)
                return false;

            scrolledWhere.reset();      // moved: coming back to that spot is a choice too
        }

        for (auto& line : lines)
        {
            if (line->isHeading || hit != &line->box)
                continue;

            const auto& field = line->field;

            /*  ONE CUE'S NUMBER, AND NOT WHILE IT IS BEING TYPED INTO. Over
                several cues the wheel scrolls as it always did: the cues hold
                different values, and a notch from each is a gesture of its own. */
            if (! model::mayDial (field) || field.control != model::Control::text
                  || ! field.addresses.empty() || line->box.isBeingEdited())
                return false;

            if (wheelAddress != field.address)
            {
                wheelAddress = field.address;
                wheelCarried = 0.0f;
                wheelAtMs = -1.0e9;
            }

            wheelTaken = true;
            const auto steps = model::wheelNotches (deltaY, wheelCarried);

            if (steps == 0)
                return true;

            /*  ON WHAT THE LAST NOTCH WROTE, while the poll may not have brought
                it back yet; on what the box shows once it has had time to. */
            auto from = osc::parseDouble (field.value);

            if (now - wheelAtMs < wheelHoldMs)
                from = wheelValue;

            if (! from.has_value())
                return true;

            const auto text = model::wheelTurned (field, *from, steps, fine);

            if (! text.has_value())
                return true;

            wheelValue = osc::parseDouble (*text).value_or (*from);
            wheelAtMs = now;
            commitField (field, *text);
            return true;
        }

        return false;
    }

    //==========================================================================
    //  The key line (namespace draft §74)
    juce::String InspectorComponent::keyWords (const model::Field& field)
    {
        return field.value.empty() ? juce::String ("Choose a key") : juce::String (field.value);
    }

    void InspectorComponent::listenForKey()
    {
        for (auto& line : lines)
            if (! line->isHeading && line->field.control == model::Control::keyCapture)
            {
                keyListener = line.get();
                keyListener->capture.setButtonText ("Press a key or a Stream Deck key - Esc cancels");
                keyListener->capture.setWantsKeyboardFocus (true);
                listenedFrom = keyListener->field.value;

                if (keyListener->capture.isShowing())
                    keyListener->capture.grabKeyboardFocus();

                //  And the decks listen with it (§104).
                if (actions.learnDeckKey)
                    actions.learnDeckKey (drawnCue);

                return;
            }
    }

    void InspectorComponent::stopListening()
    {
        auto* line = std::exchange (keyListener, nullptr);

        if (line == nullptr)
            return;

        if (actions.learnDeckKey)
            actions.learnDeckKey ({});

        line->capture.setButtonText (keyWords (line->field));
        line->capture.setWantsKeyboardFocus (false);

        /*  THE FOCUS BACK WHERE GO HEARS IT: the nearest component above that
            rests the keys - the shell, whose keys are GO's and the panes'. */
        if (line->capture.hasKeyboardFocus (false))
            for (auto* above = getParentComponent(); above != nullptr; above = above->getParentComponent())
                if (above->getWantsKeyboardFocus())
                {
                    above->grabKeyboardFocus();
                    break;
                }
    }

    bool InspectorComponent::keyPressed (const juce::KeyPress& key)
    {
        if (keyListener == nullptr)
            return false;

        /*  ESC LETS IT GO, AND STOPS NOTHING: while the line listens, the key
            is the line's, as Esc inside the list's own editor is the editor's. */
        if (key == juce::KeyPress (juce::KeyPress::escapeKey))
        {
            stopListening();
            return true;
        }

        const auto chord = chordOfKey (key);

        /*  REFUSED IN WORDS, and still listening: a key no spelling has, and a
            key the show keeps (AQK, AQW). */
        if (! chord.has_value())
        {
            keyListener->capture.setButtonText ("Not a key a cue can have - try another");
            return true;
        }

        if (cue::isReservedChord (*chord))
        {
            keyListener->capture.setButtonText (juce::String (*chord) + " is the show's own - try another");
            return true;
        }

        const auto address = keyListener->field.address;
        stopListening();

        if (actions.setKey)
            actions.setKey (drawnCue, address, *chord);

        return true;
    }

    void InspectorComponent::pressedOn (const juce::Component* hit)
    {
        if (hit == nullptr)
            return;

        /*  A PRESS ON A DRAWER'S HEAD opens or shuts it - heard here, with
            every other press on the panel, rather than by the head itself,
            so a test can press one as it presses a number. */
        if (hit == detailsHead.get())
        {
            toggleDrawer ("details");
            return;
        }

        for (auto& line : lines)
            if (line->head != nullptr && hit == line->head.get())
            {
                toggleDrawer (line->drawer);
                return;
            }

        for (auto& line : lines)
        {
            if (hit != &line->name && hit != &line->box && ! line->box.isParentOf (hit))
                continue;

            if (actions.dial && model::mayDial (line->field))
                actions.dial (line->field.address);

            return;
        }
    }

    InspectorComponent::~InspectorComponent() = default;

    int InspectorComponent::rowHeight() const noexcept
    {
        return juce::roundToInt (theme.row * theme.type);
    }

    //==========================================================================
    //  The drawers
    bool InspectorComponent::isShut (const std::string& drawer) const
    {
        if (const auto chosen = drawerChosen.find (drawer); chosen != drawerChosen.end())
            return chosen->second;

        //  The details start shut, as the fold always did - and a drawer its block says starts shut (§136).
        if (drawer == "details" || shutAtFirst.count (drawer) > 0)
            return true;

        /*  A DRAWER NOBODY HAS TOUCHED IS OPEN, unless not one of its rows
            means anything for this cue - greyed, every one - when it starts
            shut and says so on its head. Opening it by hand keeps it open. */
        auto rows = 0, idle = 0;

        for (const auto& line : lines)
            if (! line->isHeading && line->drawer == drawer)
            {
                ++rows;

                if (! line->field.applies)
                    ++idle;
            }

        return rows > 0 && idle == rows;
    }

    void InspectorComponent::toggleDrawer (const std::string& drawer)
    {
        drawerChosen[drawer] = ! isShut (drawer);
        layOut();
    }

    std::string InspectorComponent::drawerStates() const
    {
        std::string out;

        for (const auto& line : lines)
        {
            if (line->isHeading)
                out += line->drawer + (isShut (line->drawer) ? "=shut;" : "=open;");
            else if (! line->field.applies)
                out += "~";     // a row that went grey can change what a shut head says
        }

        return out + (isShut ("details") ? "details=shut" : "details=open");
    }

    //==========================================================================
    //  The panel bar
    int InspectorComponent::panelBarHeight() const noexcept
    {
        const auto row = rowHeight();
        return panelButtons.empty() ? 0 : row + row / 3;
    }

    void InspectorComponent::rebuildPanels (const std::vector<model::Field>& panels, bool several)
    {
        std::vector<std::string> words;

        for (const auto& panel : panels)
            words.push_back (panel.value);

        /*  THE LABELS TOO, since over several cues they say how many (§30.11)
            and the same two buttons over one cue and over six are not the same
            buttons. */
        std::string labels;

        for (const auto& panel : panels)
            labels += panel.label + "|" + panel.address + "|";

        if (words == panelWords && labels == panelLabels)
            return;

        panelLabels = labels;
        panelCues.clear();

        /*  WHICH CUE EACH OPENS ON: its own (namespace draft §47, AAD) - a
            movie's strip on the movie, its sound's EQ on the sound - or, for a
            panel that names none, the inspector's. */
        for (const auto& panel : panels)
            panelCues.push_back (panel.address);

        for (auto& button : panelButtons)
            removeChildComponent (button.get());

        panelButtons.clear();
        panelWords = words;

        for (const auto& panel : panels)
        {
            /*  THE WORD IS THE LABEL'S FIRST: "Waveform, in and out points"
                reads "Waveform" on the button and in full on the tooltip. */
            const auto label = juce::String (panel.label);
            const auto word = label.upToFirstOccurrenceOf (",", false, false).trim();

            auto button = std::make_unique<IconButton> (model::iconForPanel (panel.value), word);

            /*  OVER SEVERAL CUES the label says how many it acts on (namespace
                draft §30.11), and "on this cue" would contradict it. */
            button->setTooltip ((several ? "Opens at the foot of the window: "
                                         : "Opens at the foot of the window, on this cue: ")
                                  + label + ". Pressed again, shuts it.");

            //  The subject is the button's; which cue it opens on is read when pressed.
            button->onClick = [this, subject = panel.value, own = panel.address]
            {
                if (actions.openPanel)
                    actions.openPanel (own.empty() ? panelCue : own, subject);
            };

            addAndMakeVisible (*button);
            panelButtons.push_back (std::move (button));
        }

        applyTheme (theme);
    }

    void InspectorComponent::lightPanels()
    {
        for (std::size_t at = 0; at < panelButtons.size() && at < panelWords.size(); ++at)
        {
            const auto& own = at < panelCues.size() && ! panelCues[at].empty() ? panelCues[at] : panelCue;

            panelButtons[at]->setToggleState (! footWord.empty() && panelWords[at] == footWord
                                                && ! own.empty() && footCue == own,
                                              juce::dontSendNotification);
        }
    }

    void InspectorComponent::showFoot (const std::string& subject, const std::string& cueId)
    {
        if (subject == footWord && cueId == footCue)
            return;

        footWord = subject;
        footCue = cueId;
        lightPanels();
    }

    //==========================================================================
    //  The head
    void InspectorComponent::readHead (const model::Inspection& inspection)
    {
        const auto valueOf = [&inspection] (const char* name)
        {
            for (const auto& block : inspection.blocks)
                for (const auto& field : block.fields)
                    if (field.name == name)
                        return field.mixed ? std::string {} : field.value;

            return std::string {};
        };

        const auto way = valueOf ("multichannel");
        const auto icon = way == "mixdown" || way == "matrix"
                            ? model::Icon::multichannel
                            : model::iconFor (inspection.kind, valueOf ("mode"), valueOf ("verb"));
        const auto accent = model::accentFor (inspection.kind, valueOf ("mode"));   // a time group's own (§60)
        const auto colour = valueOf ("colour");

        if (icon == headIcon && accent == headAccent && colour == headColour)
            return;

        headIcon = icon;
        headAccent = accent;
        headColour = colour;
        repaint (headIconBox.expanded (8));
    }

    void InspectorComponent::applyTheme (const model::Theme& themeToUse)
    {
        theme = themeToUse;

        heading.setFont (Look::font (theme, 14.0f));
        heading.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));

        viewport.setColour (juce::ScrollBar::thumbColourId, Look::colour (theme, "rule"));

        for (auto& line : lines)
        {
            line->name.setFont (Look::font (theme, 12.0f));
            line->name.setColour (juce::Label::textColourId,
                                  Look::colour (theme, line->isDetail ? "ink-off" : "ink-faint"));

            line->box.setFont (Look::font (theme, 12.0f));
            line->box.setColour (juce::Label::textColourId,
                                 Look::colour (theme, line->isDetail || standsIn (line->field) ? "ink-off" : "ink"));
            line->box.setColour (juce::Label::backgroundColourId,
                                 line->field.writable ? Look::colour (theme, "panel-in")
                                                      : juce::Colours::transparentBlack);
        }

        /*  THE PANEL BAR IN THE CUE'S ACCENT, so the bar over a media cue and
            the bar over a fade are told apart at the same glance the icon in
            the head is. */
        for (auto& button : panelButtons)
        {
            button->setColours (Look::colour (theme, "ink"), Look::colour (theme, "panel-high"),
                                Look::colour (theme, headAccent.empty() ? "ink-faint" : headAccent.c_str()));
            button->setTextHeight (Look::font (theme, 12.0f).getHeight());
        }

        resized();
        repaint();
    }

    void InspectorComponent::commitTyping()
    {
        for (auto& line : lines)
        {
            if (line == nullptr || line->isHeading || line->field.control != model::Control::longText
                  || ! line->field.writable || ! line->editor.hasKeyboardFocus (true))
                continue;

            const auto text = line->editor.getText().toStdString();

            if ((line->field.mixed && text == "(mixed)") || text == line->field.value)
                continue;

            commitField (line->field, text);

            //  Said once: the box's own let-go, when it comes, finds nothing left to write.
            line->field.value = text;
        }
    }

    std::optional<InspectorComponent::OpenBox> InspectorComponent::openBox() const
    {
        std::vector<std::string> before;

        for (const auto& line : lines)
        {
            if (line->isHeading)
                continue;

            //  Its row by its name and the place it writes, and which of those it is: a path's menus share both.
            const auto row = line->field.name + " " + line->field.address;
            const auto nth = static_cast<std::size_t> (std::count (before.begin(), before.end(), row));
            before.push_back (row);

            const auto* label = &line->box == typedBox::openLabel() || typedBox::openIn (line->choice) ? typedBox::openLabel() : nullptr;

            if (label != nullptr)
                if (const auto kept = typedBox::keep (*label))
                    return OpenBox { row, nth, *kept, line->field.value, line->answer };

            if (line->field.control == model::Control::longText && line->editor.hasKeyboardFocus (true))
                return OpenBox { row, nth, { {}, line->editor.getText(), line->editor.getHighlightedRegion() },
                                 line->field.value, line->answer };
        }

        return std::nullopt;
    }

    void InspectorComponent::openAgain (const OpenBox& open)
    {
        auto nth = open.nth;

        for (auto& line : lines)
        {
            if (line->isHeading || line->field.name + " " + line->field.address != open.row || ! line->field.writable)
                continue;

            if (nth-- > 0)
                continue;

            if (line->field.control == model::Control::longText)
            {
                line->editor.setText (open.box.typed, juce::dontSendNotification);
                line->field.value = open.written;       // what was written from it, which is not typed twice
                line->editor.grabKeyboardFocus();
                line->editor.setHighlightedRegion (open.box.picked);
                return;
            }

            if (line->choice.getParentComponent() == nullptr)
            {
                line->answer = open.answer;
                typedBox::open (line->box, open.box);
            }
            else if (line->choice.isTextEditable())
            {
                for (auto* child : line->choice.getChildren())
                    if (auto* label = dynamic_cast<juce::Label*> (child))
                        typedBox::open (*label, open.box);
            }

            return;
        }
    }

    void InspectorComponent::show (const model::Inspection& inspection)
    {
        /*  WHAT IS BEING TYPED GOES TO THE CUE IT WAS TYPED FOR, before the
            panel is another cue's (A52). */
        const auto otherCue = inspection.cueId != drawnCue;

        if (otherCue || shapeOf (inspection) != drawnShape)
            commitTyping();

        /*  AND A MENU OPEN OR JUST PICKED FROM IS THE OTHER CUE'S (audit
            2026-12-26, B75): held through the change, the row kept the last
            cue's address under this one's name, and the next pick went to it. */
        if (otherCue)
            for (auto& line : lines)
                if (line != nullptr)
                {
                    if (line->choice.isPopupActive())
                        line->choice.hidePopup();

                    line->menuHold.letGo();
                }

        /*  THE HEAD AND THE PANEL BAR FIRST, whichever way the rows go: both
            are about which cue this is, not about its rows. */
        const auto accentWas = headAccent;
        readHead (inspection);
        rebuildPanels (inspection.panels, inspection.count > 1);

        if (headAccent != accentWas)
            applyTheme (theme);

        /*  REBUILT ONLY WHEN THE CUE OR ITS SHAPE CHANGES. A value moving is a
            `setText` on a line that already exists; a different cue is a
            different panel. Counting the fields catches the case that matters
            in between - a kind changing under the same identifier, which adds
            and removes rows. */
        if (shapeOf (inspection) != drawnShape)
        {
            /*  THE BOX BEING TYPED IN IS THE SAME CUE'S AFTER IT, opened again on
                its row: a row that came or went took it away, and the letters
                after it went to the window, where a Space is GO (second reading
                2026-12-28). */
            const auto open = otherCue ? std::nullopt : openBox();

            rebuild (inspection);

            if (open.has_value())
                openAgain (*open);

            showMeters();
            lightPanels();
            return;
        }

        /*  THE SAME PANEL, POINTED SOMEWHERE ELSE. Everything a row writes is
            addressed, and the address is the cue's - so the identifier moves
            here, before the values do, and the buttons read it when pressed. */
        drawnCue = inspection.cueId;
        panelCue = inspection.panelCue.empty() ? inspection.cueId : inspection.panelCue;
        lightPanels();
        pointedElsewhere = otherCue;

        heading.setText (headingFor (inspection), juce::dontSendNotification);

        //  The same panel: only the values can have moved.
        std::size_t at = 0;

        const auto update = [this, &at] (const model::Field& field)
        {
            while (at < lines.size() && lines[at]->isHeading)
                ++at;

            if (at >= lines.size())
                return;

            auto& line = *lines[at++];

            /*  NEVER WHILE SOMEBODY IS TYPING IN IT. A poll that overwrote a
                half-typed value would lose exactly the keystrokes somebody was
                in the middle of, which is the one thing a panel like this must
                not do.

                UNLESS THE MASTER DIAL IS TURNING IT and nothing has been typed
                (namespace draft §39, the author's niggle of 2026-10-07: "the
                master rotary as touch-and-turn isn't working as expected"). A
                touch on the value opens it for typing AND puts it on the dial,
                and the number then stood still on the screen while the dial
                moved it. The editor still holding the words it opened with
                has nothing to lose: it closes, and the box follows the dial. */
            if (line.box.isBeingEdited())
            {
                const auto* editor = line.box.getCurrentTextEditor();
                const auto untouched = editor != nullptr && editor->getText() == line.box.getText();

                //  Nor for the answer to what a save has just written from it, whatever it says (09-window W1).
                const auto answered = line.answer.isIts (field.value);

                if (! (untouched && ! answered && ! dialed.empty() && line.field.address == dialed
                       && field.value != line.field.value))
                    return;

                line.box.hideEditor (true);
            }

            line.answer.shut (field.value);

            /*  NOR WHILE A HAND IS IN ITS MENU, or has just picked from it
                (MenuHold.h): the pick is on its way, and the old value put
                back now is what `onChange` would send. */
            /*  Nor while a number is being typed into a path's box (2026-10-25): while
                it is open, and not while the keyboard rests there, where JUCE leaves it
                after Return - and for as long after as after a pick, since what was
                typed goes out a message later too (second reading 2026-12-28). */
            if (line.menuHold.holds (line.choice.isPopupActive()
                                       || (line.choice.isTextEditable() && typedBox::openIn (line.choice)),
                                     juce::Time::getMillisecondCounter()))
                return;

            switch (line.field.control)
            {
                case model::Control::toggle:
                    line.toggle.setToggleState (field.value == "true", juce::dontSendNotification);
                    break;

                case model::Control::choice:
                    /*  A WORDED CHOICE CAN CHANGE ITS WORDS while the cue stays
                        picked - Doh!'s first item says what the device says
                        now - so its menu is compared and refilled as the
                        show's menus below are, and selected by key. */
                    if (! field.choices.empty())
                    {
                        if (line.field.choices != field.choices)
                        {
                            line.choice.clear (juce::dontSendNotification);

                            auto item = 1;

                            for (const auto& choice : field.choices)
                                line.choice.addItem (juce::String (choice.second), item++);
                        }

                        line.choice.setSelectedId (idForChoice (field), juce::dontSendNotification);
                        break;
                    }

                    line.choice.setText (shown (field), juce::dontSendNotification);
                    break;

                case model::Control::busRef:
                case model::Control::deviceRef:
                case model::Control::pathRef:
                case model::Control::portRef:
                case model::Control::dcaRef:
                case model::Control::stripRef:
                case model::Control::inputRef:
                case model::Control::channelRef:
                case model::Control::canvasRef:
                case model::Control::groupRef:
                case model::Control::movieRef:
                case model::Control::videoInputRef:
                case model::Control::videoInsertRef:
                    /*  THE ITEMS THEMSELVES CAN HAVE MOVED, which no other
                        control here has to think about: a `choice`'s options
                        come from the parameter table and are fixed for the
                        life of the program, while these come from the SHOW -
                        an output renamed, added, deleted, or its mark changing
                        from free to taken as a cue is moved; a DCA made or
                        renamed in the Surfaces tab while this cue stays picked.
                        The field count does not change when any of that
                        happens, so the panel is not rebuilt and the menu would
                        go on offering last week's names.

                        Compared rather than repopulated blindly, because
                        refilling a ComboBox twenty-five times a second would
                        shut it under anybody trying to use it. */
                    if (line.field.choices != field.choices)
                    {
                        line.field.choices = field.choices;
                        line.choice.clear (juce::dontSendNotification);

                        //  Named `item` and not `at`: this panel already has one.
                        auto item = 1;

                        for (const auto& choice : field.choices)
                            line.choice.addItem (juce::String (choice.second), item++);
                    }

                    line.choice.setSelectedId (idForChoice (field), juce::dontSendNotification);
                    line.choice.setEditableText (field.control == model::Control::pathRef && field.typable);
                    break;

                case model::Control::loopCount:
                {
                    /*  THE THREE TOGETHER, and only when the engine's answer
                        differs from what they already say - otherwise a poll
                        twenty-five times a second would fight a hand that had
                        just unticked a box. */
                    /*  AGAINST WHAT THEY SAY NOW (audit 2026-12-26, B161), not
                        against the last count read: a click a locked show
                        refused left the boxes saying what the engine never
                        took, on this cue and on the next one with the same
                        count. A click on its way is left alone for a moment. */
                    const auto count = loopsFrom (field.value);
                    const auto said = ! line.repeats.getToggleState() ? loopsOnce
                                    : line.forever.getToggleState()   ? loopsForever
                                                                      : juce::jmax (2, line.box.getText().getIntValue());
                    const auto another = field.address != line.field.address;
                    const auto onItsWay = ! another && (line.box.isBeingEdited()
                                                          || juce::Time::getMillisecondCounter() - line.loopsTouchedAt < 750);

                    if (count != said && ! onItsWay)
                    {
                        line.repeats.setToggleState (count != loopsOnce, juce::dontSendNotification);
                        line.forever.setToggleState (count == loopsForever, juce::dontSendNotification);
                        line.forever.setEnabled (count != loopsOnce);

                        if (count > loopsOnce)
                            line.box.setText (juce::String (count), juce::dontSendNotification);

                        line.box.setVisible (count > loopsOnce);
                    }

                    break;
                }

                case model::Control::longText:
                    /*  NOT WHILE SOMEBODY IS TYPING IN IT: the poll arrives up
                        to twenty-five times a second, and a note half-written
                        put back to what the tree says is the one thing this
                        panel must not do. */
                    /*  BUT ALWAYS WHEN THE PANEL HAS BECOME ANOTHER CUE'S
                        (A52): what was typed has been written to the cue it
                        was for, and left in the box it would be written to
                        this one when the keys leave. */
                    if (pointedElsewhere || ! line.editor.hasKeyboardFocus (true))
                        line.editor.setText (shown (field), juce::dontSendNotification);

                    line.box.setText (shown (field), juce::dontSendNotification);
                    break;

                case model::Control::opener:
                    //  Nothing to poll: it holds no value and writes none.
                    break;

                case model::Control::shape:
                    if (line.drawing != nullptr)
                    {
                        line.drawing->show (field.value);
                        line.drawing->setLive (field.applies);
                    }

                    break;

                case model::Control::keyCapture:
                    /*  A DECK'S KEY TAKEN WHILE IT LISTENED (§104): the key it
                        shows moved, so the listening is over. */
                    if (keyListener == &line && field.value != listenedFrom)
                        stopListening();

                    //  Its words, unless it is listening; and the cross while there is a key.
                    if (keyListener != &line)
                        line.capture.setButtonText (keyWords (field));

                    line.clearKey.setVisible (! field.value.empty());
                    break;

                case model::Control::soundSource:
                    //  The show's menus' way (above): its items refilled only when they moved (§168).
                    if (line.field.choices != field.choices)
                    {
                        line.choice.clear (juce::dontSendNotification);

                        auto item = 1;

                        for (const auto& choice : field.choices)
                            line.choice.addItem (juce::String (choice.second), item++);
                    }

                    line.choice.setSelectedId (idForChoice (field), juce::dontSendNotification);
                    line.clearKey.setVisible (! field.address.empty());
                    break;

                case model::Control::levelMeter:
                    //  Told after the refill, with its two levels beside it (`showMeters`).
                    break;

                case model::Control::file:
                case model::Control::cueRef:
                case model::Control::text:
                default:
                    line.box.setText (shown (field), juce::dontSendNotification);
                    line.box.setColour (juce::Label::textColourId,
                                        Look::colour (theme, line.isDetail || standsIn (field) ? "ink-off" : "ink"));
                    break;
            }

            /*  THE WHOLE ROW AND NOT ONLY ITS VALUE, now that a line outlives
                the cue it was built for: the address is what a commit writes
                to, `choices` is the menu of a rig that may have changed, and
                `applies` is whether this cue is one the row means anything
                for. Keeping the value and dropping the rest would be a panel
                that showed one cue and wrote to another. */
            const auto wasControl = line.field.control;

            line.field = field;
            line.field.control = wasControl;

            /*  AND ITS NAME, which until 2026-09-22 nothing here touched
                because a row's name could not change: `shapeOf` keys on it,
                so a different name meant a different panel and a rebuild.

                A MIDI cue broke that. What its two payload rows are CALLED now
                follows the message type - note and velocity, controller and
                value, program - which is a value, and a value is exactly what
                this refill exists to carry. Without this line the panel showed
                the first cue's words over the second cue's numbers: pick two
                program changes and a note-on and the note-on's labels stuck to
                everything after it (author, looking at it). */
            line.name.setText (nameOf (field), juce::dontSendNotification);
            line.name.setTooltip (juce::String (field.description));
            line.box.setColour (juce::Label::outlineColourId,
                                ! dialed.empty() && field.address == dialed
                                    ? Look::colour (theme, "picked") : juce::Colours::transparentBlack);

            /*  AND WHETHER THE ROW MEANS ANYTHING FOR THIS CUE. Set in the
                layout as well, which is where it was set alone - and a refill
                does not resize, so a panel that only swapped values left a
                dead row live and a live row dead. */
            line.toggle.setEnabled (field.applies);
            line.choice.setEnabled (field.applies);
            line.box.setEnabled (field.applies);
        };

        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
                update (field);

        for (const auto& field : inspection.details)
            update (field);

        showMeters();

        /*  A ROW GOING GREY CAN SHUT A DRAWER NOBODY TOUCHED, or open one:
            picking a sampler member after a cue outside any group keeps the
            panel and changes what its sampler rows mean. Relaid only then. */
        if (drawerStates() != laidDrawers)
            layOut();
    }

    void InspectorComponent::commitField (const model::Field& field, const std::string& typed)
    {
        /*  A TIME TYPED AS A CLOCK (§151, BKM) - `1:23.5`, as the box shows it
            in that format - is written as its seconds, the row's number. */
        auto text = typed;

        if (field.unit == "s" && model::typedAsClock (typed))
            if (const auto seconds = model::typedTime (typed))
                text = model::writtenNumber (*seconds, "s");

        /*  AND A COMMA FOR THE POINT IN EVERY NUMBER, not the seconds alone
            (audit 2026-12-26, B163): 0,5 was taken in Pre-wait and refused in
            Level, by a word that did not name the comma. */
        if (field.unit != "s" && field.typeTags.size() == 1
              && (field.typeTags == "f" || field.typeTags == "d" || field.typeTags == "i" || field.typeTags == "h")
              && model::typedNumber (typed).has_value())
            text = model::withPoint (typed);

        /*  A CHOICE THAT MOVES MORE THAN ITS OWN ROW (namespace draft 45): the
            cue's address and each further message's, together. */
        if (! field.alongsideCue.empty() && field.addresses.empty() && actions.setMany && actions.alongside)
        {
            if (const auto along = actions.alongside (field, text); ! along.empty())
            {
                std::vector<std::pair<std::string, std::string>> writes { { field.address, text } };
                writes.insert (writes.end(), along.begin(), along.end());
                actions.setMany (writes);
                return;
            }
        }

        if (field.addresses.empty())
        {
            if (actions.set)
                actions.set (field.address, text);

            return;
        }

        /*  OVER SEVERAL CUES, ONE GESTURE (namespace draft §30.11, RA): the
            same text to every picked cue's own row, as one write the engine
            applies whole or not at all, and one press of Undo takes back. It
            was one `node.set` a cue, and as many presses. */
        if (actions.setAll)
            actions.setAll (field.addresses, text);
    }

    void InspectorComponent::commitCueRef (const model::Field& field, const std::string& text)
    {
        if (actions.setCueRef)
            actions.setCueRef (field.addresses.empty() ? std::vector<std::string> { field.address }
                                                       : field.addresses,
                               text);
    }

    juce::String InspectorComponent::shown (const model::Field& field)
    {
        /*  "(mixed)" IN THE BOX rather than an empty one: an empty box says
            "nothing", and what is true is that the cues say different things.
            Typing over it writes the one value to all of them. */
        if (field.mixed)
            return "(mixed)";

        /*  AN EMPTY BOX THAT STANDS FOR SOMETHING says what (Doh!'s rollback,
            2026-10-03): the line the Doh would send, greyed - and editable as
            it stands, the author's "the previous message is in the field and
            can be edited too". */
        return juce::String (field.value.empty() ? field.placeholder : field.value);
    }

    std::string InspectorComponent::typedPart (const juce::String& text)
    {
        /*  WHAT WAS TYPED, without the menu's " ›" if it was left on, and only
            as one part of an address: no slash, no space, nothing empty. */
        auto part = text.upToFirstOccurrenceOf (juce::String (juce::CharPointer_UTF8 (" \xe2\x80\xba")), false, false)
                        .trim();

        if (part.isEmpty() || part.containsAnyOf ("/ \t"))
            return {};

        return part.toStdString();
    }

    int InspectorComponent::idForChoice (const model::Field& field)
    {
        /*  CUES THAT DISAGREE SELECT NOTHING, which the comment at the foot
            always said and the loop below could not do: a mixed field's value
            is empty, and empty is exactly the key "(none)" has - so eight cues
            on three DCAs read as eight cues on none, and picking "(none)" to
            clear them all sent nothing, the menu thinking it was already
            there. Asked first, before any key can match. */
        if (field.mixed)
            return 0;

        for (std::size_t at = 0; at < field.choices.size(); ++at)
            if (field.choices[at].first == field.value)
                return static_cast<int> (at) + 1;

        /*  NOTHING SELECTED rather than the first item, which would be this
            panel quietly telling somebody their cue plays out of an output
            they never chose. A mixed selection lands here too, and an empty
            menu is the honest drawing of "they do not agree". */
        return 0;
    }

    juce::String InspectorComponent::headingFor (const model::Inspection& inspection)
    {
        if (inspection.cueId.empty())
            return "nothing picked";

        return juce::String (inspection.cueName.empty() ? inspection.cueId : inspection.cueName)
                 + "   " + juce::String (inspection.kind);
    }

    std::string InspectorComponent::shapeOf (const model::Inspection& inspection)
    {
        /*  WHAT WOULD HAVE TO BE BUILT DIFFERENTLY, and nothing else: a row's
            name, which control draws it, and whether it can be written. A
            value is not in it, and neither is the cue - those are what the
            refill is for. */
        std::string out;

        const auto add = [&out] (const model::Field& field)
        {
            out += field.name + ":" + std::to_string (static_cast<int> (field.control))
                     + (field.writable ? "w;" : "r;");
        };

        for (const auto& block : inspection.blocks)
        {
            out += "[" + block.heading + "]";

            for (const auto& field : block.fields)
                add (field);
        }

        out += "|";

        for (const auto& field : inspection.details)
            add (field);

        return out;
    }

    void InspectorComponent::rebuild (const model::Inspection& inspection)
    {
        //  The key line listening goes with its line (namespace draft §74), and the decks' with it (§104).
        if (keyListener != nullptr && actions.learnDeckKey)
            actions.learnDeckKey ({});

        keyListener = nullptr;

        lines.clear();
        content.removeAllChildren();

        /*  The fold's head lives among the lines (above), so clearing them
            took it too - and it vanished the first time a cue was picked
            (author, 2026-09-18: "the detail button has disappeared"). Put
            back before the lines are, so it is there for `layOut` to place. */
        content.addAndMakeVisible (*detailsHead);

        drawnCue = inspection.cueId;
        panelCue = inspection.panelCue.empty() ? inspection.cueId : inspection.panelCue;
        drawnShape = shapeOf (inspection);
        drawnKind = inspection.kind;

        heading.setText (headingFor (inspection),
                         juce::dontSendNotification);

        detailsHead->setVisible (! inspection.details.empty());

        const auto addLine = [this] (const model::Field& field, bool detail, const std::string& drawer)
        {
            auto line = std::make_unique<Line>();
            line->field = field;
            line->answer.shut (field.value);
            line->isDetail = detail;
            line->drawer = drawer;

            line->box.onWheel = [this, raw = line.get()] (const juce::MouseEvent& event,
                                                          const juce::MouseWheelDetails& wheel)
            {
                return wheeledOn (&raw->box, wheel.deltaY, event.mods.isShiftDown(),
                                  event.getScreenPosition().toFloat());
            };

            line->name.setText (nameOf (field), juce::dontSendNotification);
            line->name.setTooltip (juce::String (field.description));
            content.addAndMakeVisible (line->name);

            if (field.control == model::Control::opener)
            {
                /*  THE WHOLE ROW IS THE BUTTON, and the name label steps aside
                    - there is no value to line up against, and a label plus a
                    button reading "Open" would be two things to read where one
                    will do. */
                line->name.setVisible (false);

                line->opener.setButtonText (juce::String (field.label));
                line->opener.setWantsKeyboardFocus (false);
                line->opener.setTooltip ("Opens at the foot of the window, on this cue");

                /*  THE SUBJECT IS REMEMBERED AND THE CUE IS NOT. Which panel
                    this row opens is a property of the row and cannot change
                    while the row exists; WHICH cue it opens on is whatever is
                    picked now, because two cues of one kind share these lines. */
                const auto subject = field.value;

                line->opener.onClick = [this, subject]
                {
                    if (actions.openPanel)
                        actions.openPanel (panelCue, subject);
                };

                content.addAndMakeVisible (line->opener);
            }
            else if (field.control == model::Control::keyCapture)
            {
                /*  THE KEY THAT FIRES THIS CUE (namespace draft §74): the
                    button listens for the next key, the cross takes the key
                    away. What the trigger is called is read when pressed, off
                    the line as the last poll left it. */
                auto* raw = line.get();

                line->capture.setButtonText (keyWords (field));
                line->capture.setTooltip (juce::String (field.description));
                line->capture.setWantsKeyboardFocus (false);
                line->capture.onClick = [this] { listenForKey(); };
                line->capture.onFocusLost = [this] { if (keyListener != nullptr) stopListening(); };

                line->clearKey.setWantsKeyboardFocus (false);
                line->clearKey.setTooltip ("Takes the key away");
                line->clearKey.onClick = [this, raw]
                {
                    const std::string prefix = "/godot/trigger/";
                    const auto& address = raw->field.address;

                    if (actions.clearKey && address.rfind (prefix, 0) == 0)
                        actions.clearKey (address.substr (prefix.size(), address.find ('/', prefix.size()) - prefix.size()));
                };

                content.addAndMakeVisible (line->capture);
                content.addChildComponent (line->clearKey);
                line->clearKey.setVisible (! field.value.empty());
            }
            else if (field.control == model::Control::soundSource && field.writable)
            {
                /*  WHAT A SOUND TRIGGER LISTENS TO (namespace draft §168): a
                    menu of the show's, written as its identifier - and on a cue
                    with no sound trigger yet, the choice makes one, as the Key
                    line's first key does. The cross takes the trigger away. */
                auto item = 1;

                for (const auto& choice : field.choices)
                    line->choice.addItem (juce::String (choice.second), item++);

                line->choice.setSelectedId (idForChoice (field), juce::dontSendNotification);
                line->choice.setWantsKeyboardFocus (false);

                auto* raw = line.get();

                line->choice.onChange = [this, raw]
                {
                    const auto at_ = raw->choice.getSelectedId() - 1;

                    if (at_ < 0 || at_ >= static_cast<int> (raw->field.choices.size()))
                        return;

                    const auto& source = raw->field.choices[static_cast<std::size_t> (at_)].first;

                    if (! raw->field.address.empty())
                        commitField (raw->field, source);
                    else if (! source.empty() && actions.makeSoundTrigger)
                        actions.makeSoundTrigger (drawnCue, source);
                };

                line->clearKey.setWantsKeyboardFocus (false);
                line->clearKey.setTooltip ("Takes the sound trigger away");
                line->clearKey.onClick = [this, raw]
                {
                    const std::string prefix = "/godot/trigger/";
                    const auto& address = raw->field.address;

                    if (actions.clearKey && address.rfind (prefix, 0) == 0)
                        actions.clearKey (address.substr (prefix.size(), address.find ('/', prefix.size()) - prefix.size()));
                };

                content.addAndMakeVisible (line->choice);
                content.addChildComponent (line->clearKey);
                line->clearKey.setVisible (! field.address.empty());
            }
            else if (field.control == model::Control::levelMeter)
            {
                /*  ITS METER (namespace draft §168): a mark let go of is written
                    to the level row beside it, under the same trigger - one
                    write a drag, through the commit every row uses. */
                auto* raw = line.get();

                line->meter = std::make_unique<SoundMeterComponent> (theme);
                line->meter->onCommit = [this, raw] (SoundMeterComponent::Mark mark, double db)
                {
                    const std::string meterRow = "meter";
                    const auto& address = raw->field.address;

                    if (address.size() < meterRow.size())
                        return;

                    const auto wanted = address.substr (0, address.size() - meterRow.size())
                                          + (mark == SoundMeterComponent::Mark::start ? "startLevel" : "resetLevel");

                    for (const auto& other : lines)
                        if (! other->isHeading && other->field.address == wanted)
                        {
                            commitField (other->field, osc::formatDouble (db));
                            return;
                        }
                };

                content.addAndMakeVisible (*line->meter);
            }
            else if (field.boolean && field.writable)
            {
                line->toggle.setToggleState (field.value == "true", juce::dontSendNotification);
                line->toggle.setWantsKeyboardFocus (false);

                auto* raw = line.get();

                line->toggle.onClick = [this, raw]
                {
                    commitField (raw->field, raw->toggle.getToggleState() ? "true" : "false");
                };

                content.addAndMakeVisible (line->toggle);
            }
            else if (! field.options.empty() && field.writable && ! field.choices.empty())
            {
                /*  A CLOSED SET THE MODEL PUTS IN WORDS (Doh!'s row, PRD
                    §3.32, 2026-10-01): the menu reads the words and writes their
                    keys, which are still exactly the values the tree declares -
                    the device menus' way of committing, by position. */
                auto at = 1;

                for (const auto& choice : field.choices)
                    line->choice.addItem (juce::String (choice.second), at++);

                line->choice.setSelectedId (idForChoice (field), juce::dontSendNotification);
                line->choice.setWantsKeyboardFocus (false);

                auto* raw = line.get();

                line->choice.onChange = [this, raw]
                {
                    const auto at_ = raw->choice.getSelectedId() - 1;

                    if (at_ >= 0 && at_ < static_cast<int> (raw->field.choices.size()))
                        commitField (raw->field,
                                     raw->field.choices[static_cast<std::size_t> (at_)].first);
                };

                content.addAndMakeVisible (line->choice);
            }
            else if (! field.options.empty() && field.writable)
            {
                /*  A CLOSED SET IS A CHOICE AND NOT TYPING. The tree publishes
                    the legal values, so the window offers exactly those and a
                    typo becomes impossible rather than refused. */
                auto at = 1;

                for (const auto& option : field.options)
                    line->choice.addItem (juce::String (option), at++);

                line->choice.setText (shown (field), juce::dontSendNotification);
                line->choice.setWantsKeyboardFocus (false);

                auto* raw = line.get();

                line->choice.onChange = [this, raw]
                {
                    commitField (raw->field, raw->choice.getText().toStdString());
                };

                content.addAndMakeVisible (line->choice);
            }
            else if ((field.control == model::Control::busRef
                        || field.control == model::Control::deviceRef
                        || field.control == model::Control::pathRef
                        || field.control == model::Control::portRef
                        || field.control == model::Control::dcaRef
                        || field.control == model::Control::stripRef
                        || field.control == model::Control::inputRef
                        || field.control == model::Control::channelRef
                        || field.control == model::Control::canvasRef
                        || field.control == model::Control::groupRef
                        || field.control == model::Control::movieRef
                        || field.control == model::Control::videoInputRef
                        || field.control == model::Control::videoInsertRef)
                       && field.writable)
            {
                /*  A MENU THE SHOW WROTE, not one the parameter table
                    declares: the legal values are the outputs of THIS rig, so
                    they arrive with the reading rather than with the schema.
                    The item's index is the position in `choices`, which is how
                    the identifier is found again on the way back - the name is
                    what a designer reads and never what gets written. A DCA's
                    menu is the same menu over a different list, and commits
                    the same way: the identifier, to the row it is drawn on,
                    once per picked cue. */
                auto at = 1;

                for (const auto& choice : field.choices)
                    line->choice.addItem (juce::String (choice.second), at++);

                line->choice.setSelectedId (idForChoice (field), juce::dontSendNotification);
                line->choice.setWantsKeyboardFocus (false);

                /*  A PATH'S NUMBER TYPED (the author, 2026-10-25: "Could the cue
                    number be entered from the keyboard instead of picking an
                    item out of 200"): the box takes typing as well as the
                    menu, and what is typed goes between the address before it
                    and the rest after it (model::PathStep::typable). */
                line->choice.setEditableText (field.control == model::Control::pathRef && field.typable);

                auto* raw = line.get();

                line->choice.onChange = [this, raw]
                {
                    const auto at_ = raw->choice.getSelectedId() - 1;

                    if (at_ >= 0 && at_ < static_cast<int> (raw->field.choices.size()))
                    {
                        commitField (raw->field,
                                     raw->field.choices[static_cast<std::size_t> (at_)].first);
                        return;
                    }

                    if (raw->field.typable)
                        if (const auto typed = typedPart (raw->choice.getText()); ! typed.empty())
                            commitField (raw->field, raw->field.typedBefore + "/" + typed + raw->field.typedAfter);
                };

                content.addAndMakeVisible (line->choice);

                /*  AND THE DOOR TO THE MIX BESIDE IT - for an OUTPUT only.

                    A DEVICE HAS NO SEND LEVELS. What a network cue writes is
                    one value at one address; a button opening a mixer on it
                    would be a door onto an empty room. The two menus share
                    everything above this line because both are lists the SHOW
                    wrote rather than lists the parameter table declares, and
                    they part company here. */
                if (field.control == model::Control::busRef)
                {
                    /*  It opens on the cue this panel is about, through the
                        same door the waveform opener uses, so the panel at the
                        foot has exactly one way in. */
                    /*  READ WHEN PRESSED AND NOT REMEMBERED. A line now
                        outlives the cue it was built for - two cues of one
                        kind share a panel - so a button holding the identifier
                        it was made with would open the panel on whichever cue
                        happened to be picked when the row was first drawn. */
                    line->sends.setWantsKeyboardFocus (false);
                    line->sends.setTooltip ("Send levels from this cue into the show's mix channels");
                    line->sends.onClick = [this] { if (actions.openPanel) actions.openPanel (panelCue, "sends"); };

                    content.addAndMakeVisible (line->sends);
                }
            }
            else if (field.control == model::Control::shape)
            {
                auto* raw = line.get();
                line->drawing = std::make_unique<FadeShapeDrawing> (theme, field.name == "fallShape");
                line->drawing->show (field.value);
                line->drawing->setLive (field.applies);
                line->drawing->onChange = [this, raw] (const std::string& text) { commitField (raw->field, text); };
                content.addAndMakeVisible (*line->drawing);
            }
            else if (field.control == model::Control::loopCount)
            {
                const auto count = loopsFrom (field.value);

                line->repeats.setToggleState (count != loopsOnce, juce::dontSendNotification);
                line->forever.setToggleState (count == loopsForever, juce::dontSendNotification);
                line->box.setText (juce::String (count > loopsOnce ? count : 2),
                                   juce::dontSendNotification);
                line->box.setEditable (true, true, false);

                for (auto* button : { &line->repeats, &line->forever })
                    button->setWantsKeyboardFocus (false);

                auto* raw = line.get();

                /*  WHAT THE THREE SAY TOGETHER, in one place so that no pair of
                    them can mean something the third contradicts: not looping
                    is one round, looping for ever is nought, and looping a
                    number of times is that number - never less than two, since
                    "loop once" is what the unchecked box already says. */
                const auto commit = [this, raw]
                {
                    raw->loopsTouchedAt = juce::Time::getMillisecondCounter();
                    raw->answer.wrote();        // the show's answer to it does not shut the box (second reading 2026-12-28)
                    const auto typed = juce::jmax (2, raw->box.getText().getIntValue());

                    /*  `wanted` and not `count`, which is the value this row
                        was DRAWN with and is still in scope: GCC's -Wshadow is
                        right that two of them one inside the other is a
                        reader's trap, whatever the compiler this box has says. */
                    const auto wanted = ! raw->repeats.getToggleState() ? loopsOnce
                                      : raw->forever.getToggleState()   ? loopsForever
                                                                        : typed;

                    raw->forever.setEnabled (raw->repeats.getToggleState());
                    raw->box.setVisible (raw->repeats.getToggleState()
                                           && ! raw->forever.getToggleState());

                    commitField (raw->field, std::to_string (wanted));
                };

                line->repeats.onClick = commit;
                line->forever.onClick = commit;
                line->box.onTextChange = commit;

                line->forever.setEnabled (line->repeats.getToggleState());

                content.addAndMakeVisible (line->repeats);
                content.addAndMakeVisible (line->forever);
                content.addAndMakeVisible (line->box);
            }
            else
            {
                line->box.setText (shown (field), juce::dontSendNotification);

                if (field.control == model::Control::longText && field.writable)
                {
                    auto* raw = line.get();

                    line->editor.setMultiLine (true, true);
                    line->editor.setReturnKeyStartsNewLine (true);
                    line->editor.setScrollbarsShown (true);
                    line->editor.setText (shown (field), juce::dontSendNotification);
                    line->editor.setTooltip (juce::String (field.description));

                    /*  COMMITTED WHEN THE FOCUS LEAVES, which is when a note is
                        finished: a note is prose, and a write per line would be
                        a record per sentence down the log. Leaving "(mixed)"
                        as it was writes nothing. */
                    line->editor.onFocusLost = [this, raw]
                    {
                        const auto text = raw->editor.getText().toStdString();

                        if (raw->field.mixed && text == "(mixed)")
                            return;

                        if (text != raw->field.value)
                            commitField (raw->field, text);
                    };

                    content.addAndMakeVisible (line->editor);
                }

                /*  AND A WAY TO GO LOOKING, beside the box and never instead of
                    it. `JUCE_MODAL_LOOPS_PERMITTED` is 0 here, so the chooser
                    is launched and answered later; the window owns it, because
                    a panel rebuilt while a dialogue is open would take its
                    owner with it. */
                if (field.control == model::Control::file && field.writable)
                {
                    //  Read when pressed, for the reason the sends button is.
                    line->browse.setWantsKeyboardFocus (false);
                    line->browse.setTooltip ("Choose the media this cue plays");
                    /*  THE FIELD'S OWN CUE, which over a movie and its sound
                        (namespace draft §47, AAD) is not always the one the
                        inspector is about. */
                    const auto fileCue = cueOfAddress (field.address);

                    line->browse.onClick = [this, fileCue]
                    {
                        if (actions.chooseFile)
                            actions.chooseFile (fileCue.empty() ? drawnCue : fileCue);
                    };

                    content.addAndMakeVisible (line->browse);

                    line->hap.setWantsKeyboardFocus (false);
                    line->hap.onClick = [this, button = &line->hap, fileCue]
                    {
                        if (actions.convertToHap)
                            actions.convertToHap (fileCue.empty() ? drawnCue : fileCue, *button);
                    };

                    content.addChildComponent (line->hap);
                }

                /*  ONE CLICK, NOT TWO. This wanted a double-click at first, and
                    the author met that the way anybody would: they picked a
                    group, typed a loop count into it, pressed Return and
                    watched the show loop for ever - because no editor had ever
                    opened and nothing was sent. The log said so plainly: not
                    one `node.set` for that field, while the `selection` row
                    beside it worked, because a closed set of values is a
                    dropdown and a dropdown opens on one click.

                    A PANEL WHOSE FIELDS NEED A DIFFERENT NUMBER OF CLICKS
                    DEPENDING ON THEIR TYPE is a panel nobody can learn. The
                    page's are live inputs; so are these. */
                line->box.setEditable (field.writable, field.writable, false);
                line->box.setTooltip (juce::String (field.description)
                                        + (field.unit.empty() ? juce::String()
                                                              : "  (" + juce::String (field.unit) + ")")
                                        + (field.control == model::Control::cueRef
                                             ? "  Type a cue's number, name or identifier, "
                                               "or drag a cue onto this one in the list."
                                             : ""));

                if (field.writable)
                {
                    const auto namesACue = field.control == model::Control::cueRef;
                    auto* raw = line.get();

                    /*  ON COMMIT, NOT ON EVERY KEYSTROKE: `onTextChange` fires
                        when the editor is dismissed, which is Return or the
                        focus leaving - so a cue is not renamed letter by
                        letter down the log.

                        A FIELD THAT NAMES A CUE goes by the other door, where
                        what was typed is resolved to an identifier first. */
                    line->box.onTextChange = [this, raw, namesACue]
                    {
                        const auto text = raw->box.getText().toStdString();

                        //  Leaving "(mixed)" as it was is not a decision, and writes nothing.
                        if (raw->field.mixed && text == "(mixed)")
                            return;

                        //  Nor is leaving the greyed line as it stood.
                        if (standsIn (raw->field) && text == raw->field.placeholder)
                            return;

                        raw->answer.wrote();

                        if (namesACue)
                            commitCueRef (raw->field, text);
                        else
                            commitField (raw->field, text);
                    };
                }

                content.addAndMakeVisible (line->box);
            }

            lines.push_back (std::move (line));
        };

        shutAtFirst.clear();

        for (const auto& block : inspection.blocks)
        {
            if (block.shut)
                shutAtFirst.insert (block.heading);

            /*  EVERY BLOCK IS A DRAWER, headed by what opens and shuts it. The
                head is remembered by the block's heading, so the drawer a hand
                shut stays shut on the next cue that has one. */
            auto head = std::make_unique<Line>();
            head->isHeading = true;
            head->headingText = juce::String (block.heading);
            head->drawer = block.heading;
            head->head = std::make_unique<DrawerHead> (theme);
            content.addAndMakeVisible (*head->head);
            lines.push_back (std::move (head));

            for (const auto& field : block.fields)
                addLine (field, false, block.heading);
        }

        for (const auto& field : inspection.details)
            addLine (field, true, "details");

        applyTheme (theme);
        layOut();
    }

    void InspectorComponent::showMeters()
    {
        for (auto& line : lines)
        {
            if (line->meter == nullptr)
                continue;

            const std::string meterRow = "meter";
            const auto& address = line->field.address;
            const auto base = address.size() >= meterRow.size() ? address.substr (0, address.size() - meterRow.size())
                                                                 : std::string {};

            const auto levelOf = [this, &base] (const char* row, double fallback)
            {
                for (const auto& other : lines)
                    if (! other->isHeading && other->field.address == base + row)
                        return osc::parseDouble (other->field.value).value_or (fallback);

                return fallback;
            };

            line->meter->show (osc::parseDouble (line->field.value).value_or (-120.0),
                               levelOf ("startLevel", -20.0), levelOf ("resetLevel", -30.0), line->field.applies);
        }
    }

    SoundMeterComponent* InspectorComponent::soundMeter (std::size_t which) const
    {
        for (const auto& line : lines)
            if (line->meter != nullptr && which-- == 0)
                return line->meter.get();

        return nullptr;
    }

    void InspectorComponent::layOut()
    {
        const auto row = rowHeight();
        const auto pad = row / 3;
        const auto width = juce::jmax (120, viewport.getWidth() - 16);
        const auto nameWidth = juce::jmax (60, width * 2 / 5);

        auto y = pad / 2;
        auto detailsPlaced = false;
        auto shut = false;

        /*  A DRAWER'S HEAD across the whole width, with a little air above it,
            saying whether it is shut, how many rows it holds, and whether any
            of them means anything for this cue. */
        const auto placeHead = [this, &y, &shut, row, pad, width] (DrawerHead& head, const std::string& drawer)
        {
            auto rowsIn = 0, idle = 0;

            for (const auto& other : lines)
                if (! other->isHeading && other->drawer == drawer)
                {
                    ++rowsIn;

                    if (! other->field.applies)
                        ++idle;
                }

            shut = isShut (drawer);

            const auto mode = [this]
            {
                for (const auto& other : lines)
                    if (other->field.name == "mode")
                        return other->field.value;

                return std::string {};
            }();

            //  A time group's own accent on its drawer, as on its icon (namespace draft §60).
            const auto accent = drawer == "what it does" ? model::accentFor (drawnKind, mode) : std::string ("ink-faint");

            head.set (juce::String (drawer), model::iconForDrawer (drawer, drawnKind, mode), accent,
                      shut, rowsIn, rowsIn > 0 && idle == rowsIn);

            const auto gap = pad / 2;
            head.setBounds (0, y + gap, width + pad, row);
            y += gap + row + (shut ? 0 : pad / 2);
        };

        for (auto& line : lines)
        {
            /*  The details' head leads the first detail line, open or shut,
                so it is always just under the last ordinary drawer. */
            if (line->isDetail && ! detailsPlaced && detailsHead->isVisible())
            {
                placeHead (*detailsHead, "details");
                detailsPlaced = true;
            }

            if (line->isHeading && line->head != nullptr)
            {
                placeHead (*line->head, line->drawer);
                continue;
            }

            const auto hidden = shut;

            line->name.setVisible (! hidden);
            /*  ASKED OF THE CONTROL AND NOT OF THE OTHER COMPONENTS' VISIBILITY,
                which is what this used to do and was a pass behind: each row
                knows which control it is, so each says so directly. */
            /*  EVERY MENU, and not the first two. The device and port menus
                were built in `rebuild` and then hidden here, because this list
                stopped at the output's: a row drew its name and nothing beside
                it, and a menu nobody could see was the one control on the line.
                The DCA menu would have joined them. */
            const auto isMenu = line->field.control == model::Control::choice
                                  || line->field.control == model::Control::busRef
                                  || line->field.control == model::Control::deviceRef
                                  || line->field.control == model::Control::pathRef
                                  || line->field.control == model::Control::portRef
                                  || line->field.control == model::Control::dcaRef
                                  || line->field.control == model::Control::stripRef
                                  || line->field.control == model::Control::inputRef
                                  || line->field.control == model::Control::channelRef
                                  || line->field.control == model::Control::canvasRef
                                  || line->field.control == model::Control::groupRef
                                  || line->field.control == model::Control::movieRef
                                  || line->field.control == model::Control::videoInputRef
                                  || line->field.control == model::Control::videoInsertRef
                                  || line->field.control == model::Control::soundSource;

            line->box.setVisible (! hidden && ! line->isHeading
                                    && line->field.control != model::Control::toggle
                                    && ! isMenu);
            line->toggle.setVisible (! hidden && line->toggle.getParentComponent() != nullptr
                                       && line->field.control == model::Control::toggle);
            line->choice.setVisible (! hidden && line->choice.getParentComponent() != nullptr
                                       && isMenu);
            line->sends.setVisible (! hidden && line->sends.getParentComponent() != nullptr
                                      && line->field.control == model::Control::busRef);

            /*  GREYED WHERE THE ROW IS LEGAL BUT MEANS NOTHING FOR THIS CUE -
                a fold on a mono file. Still drawn, still labelled: an absence
                reads as "this program cannot do that", which is a different
                and wrong sentence. */
            line->toggle.setEnabled (line->field.applies);
            line->choice.setEnabled (line->field.applies);

            /*  THE BOX TOO, which it never was: a greyed row whose control is
                a text field - a MIDI cue's velocity under a program change -
                stayed white and typeable, so the one kind of row this rule
                exists for was the one it did not reach. */
            line->box.setEnabled (line->field.applies);
            line->repeats.setVisible (! hidden
                                        && line->field.control == model::Control::loopCount);
            line->forever.setVisible (! hidden
                                        && line->field.control == model::Control::loopCount);
            line->browse.setVisible (! hidden && line->browse.getParentComponent() != nullptr
                                       && line->field.control == model::Control::file);
            line->hap.setVisible (line->browse.isVisible() && hapOffer.shown);
            line->hap.setButtonText (hapOffer.words);
            line->hap.setTooltip (hapOffer.tooltip);

            const auto opens = line->field.control == model::Control::opener;

            line->opener.setVisible (! hidden && opens);

            if (opens)
            {
                line->name.setVisible (false);
                line->box.setVisible (false);
            }

            /*  The key line's button stands in for the box (namespace draft §74). */
            const auto keys = line->field.control == model::Control::keyCapture;

            /*  And the Sound drawer's menu its cross, once there is a trigger
                to take away (namespace draft §168). */
            const auto heard = line->field.control == model::Control::soundSource;

            line->capture.setVisible (! hidden && keys);
            line->clearKey.setVisible (! hidden && ((keys && ! line->field.value.empty())
                                                      || (heard && ! line->field.address.empty())));

            if (keys)
                line->box.setVisible (false);

            //  The meter stands in for the box on its row (§168).
            if (line->meter != nullptr)
            {
                line->meter->setVisible (! hidden);
                line->box.setVisible (false);
            }

            /*  THE DRAWING stands in for the box on a shape row (§158). */
            if (line->drawing != nullptr)
            {
                line->drawing->setVisible (! hidden);
                line->drawing->setLive (line->field.applies);
                line->box.setVisible (false);
            }

            /*  The tall box stands in for the one-line box when it exists. */
            const auto tall = line->field.control == model::Control::longText
                                && line->editor.getParentComponent() != nullptr;

            line->editor.setVisible (! hidden && tall);

            if (tall)
                line->box.setVisible (false);

            if (hidden)
                continue;

            if (opens)
            {
                line->opener.setBounds (pad, y + 1, width - pad, row - 2);
                y += row;
                continue;
            }

            line->name.setBounds (pad, y, nameWidth, row);

            auto boxArea = juce::Rectangle<int> (pad + nameWidth, y,
                                                 width - nameWidth - pad, row).reduced (1);

            if (line->field.control == model::Control::loopCount)
            {
                /*  Loop, for ever, and how many - in the order they are asked,
                    with the count last because it is the one that only
                    sometimes applies and is hidden when it does not. */
                const auto third = boxArea.getWidth() / 3;

                line->repeats.setBounds (boxArea.removeFromLeft (third));
                line->forever.setBounds (boxArea.removeFromLeft (third));
                line->box.setBounds (boxArea);
                line->box.setVisible (line->repeats.getToggleState()
                                        && ! line->forever.getToggleState());
            }
            else
            {
                if (line->browse.isVisible())
                    line->browse.setBounds (boxArea.removeFromRight (juce::jmin (row + row / 2,
                                                                                 boxArea.getWidth() / 3)));

                if (line->hap.isVisible())
                    line->hap.setBounds (boxArea.removeFromRight (juce::jmin (row * 4, boxArea.getWidth() / 3)));

                /*  Taken off the right of the value column, as the file row's
                    browse button is, so a menu and its door share one line and
                    the panel keeps one column of values. */
                if (line->sends.isVisible())
                    line->sends.setBounds (boxArea.removeFromRight (juce::jmin (row * 3,
                                                                                boxArea.getWidth() / 2)));

                /*  THE KEY LINE: its cross kept at the right whether or not
                    there is a key yet, so a key arriving by a poll needs no
                    layout to show it. */
                if (keys)
                {
                    line->clearKey.setBounds (boxArea.removeFromRight (row));
                    line->capture.setBounds (boxArea);
                }

                //  The Sound drawer's cross the same, at the right of its menu (§168).
                if (heard && ! line->field.address.empty())
                    line->clearKey.setBounds (boxArea.removeFromRight (row));

                if (line->meter != nullptr)
                    line->meter->setBounds (boxArea);

                line->box.setBounds (boxArea);
                line->toggle.setBounds (boxArea);
                line->choice.setBounds (boxArea);

                //  Three rows for a note, the name staying on the first.
                if (line->editor.isVisible())
                {
                    line->editor.setBounds (boxArea.withHeight (row * 3 - 2));
                    y += row * 2;
                }

                //  Four for a drawn shape (§158).
                if (line->drawing != nullptr && line->drawing->isVisible())
                {
                    line->drawing->setBounds (boxArea.withHeight (row * 4 - 2));
                    y += row * 3;
                }
            }

            y += row;
        }

        content.setSize (juce::jmax (width, viewport.getWidth()), y + pad);
        laidDrawers = drawerStates();
    }

    void InspectorComponent::paint (juce::Graphics& g)
    {
        /*  ITS OWN GROUND, which is the page's `--panel-inspect`: the pane an
            operator is reading about ONE thing should not look like the pane
            listing all of them. */
        g.fillAll (Look::colour (theme, "panel-inspect"));

        g.setColour (Look::colour (theme, "rule"));
        g.fillRect (0, 0, 1, getHeight());

        /*  THE CUE'S ICON BEFORE ITS NAME, in its kind's accent - the same
            picture its row wears in the list, so the eye carries one across
            to the other - and its own colour as a tab before that. */
        if (headIcon != model::Icon::none)
            icons::draw (g, headIcon, headIconBox.toFloat().reduced (2.0f),
                         Look::colour (theme, headAccent.c_str()));

        if (const auto own = model::colourFromHex (headColour); own.has_value())
        {
            const auto tab = headIconBox.withX (headIconBox.getX() - 7).withWidth (4)
                                 .withSizeKeepingCentre (4, headIconBox.getHeight() * 3 / 4);

            g.setColour (juce::Colour (static_cast<juce::uint32> (*own)));
            g.fillRoundedRectangle (tab.toFloat(), 2.0f);
        }
    }

    void InspectorComponent::resized()
    {
        const auto row = rowHeight();

        auto area = getLocalBounds().reduced (row / 3, 0);

        auto top = area.removeFromTop (row + row / 3).withTrimmedTop (row / 3);
        closeButton.setBounds (top.removeFromRight (row).reduced (2));
        headIconBox = top.removeFromLeft (row).reduced (2);
        top.removeFromLeft (row / 6);
        heading.setBounds (top);

        /*  THE PANEL BAR, UNDER THE NAME AND OVER THE ROWS - where the eye
            lands first, and out of the scrolling so it is there whichever
            drawer somebody has scrolled to. Laid by `layPanelRun`, which the
            foot's head lays its own run with, under this one (§96). */
        if (! panelButtons.empty())
        {
            const auto bar = area.removeFromTop (panelBarHeight()).reduced (0, row / 6);
            layPanelRun (panelButtons, bar, row, bar.getHeight());
        }

        viewport.setBounds (area);
        layOut();
    }
}

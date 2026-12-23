/* Go.dot — Copyright (C) 2026 Pierre-Olivier Boulant
   SPDX-License-Identifier: GPL-3.0-or-later */
#include <wfg/client/ui/TakePanelComponent.h>

#include <wfg/client/model/Ranges.h>
#include <wfg/client/model/Take.h>
#include <wfg/client/ui/Look.h>
#include <wfg/engine/osc/OscValue.h>

#include <algorithm>
#include <cmath>

namespace wfg::client::ui
{
    namespace
    {
        /** How near an edge a press takes it, in pixels either side. */
        constexpr int edgeReach = 6;
    }

    TakePanelComponent::TakePanelComponent (const model::Theme& themeToUse, Actions actionsToUse)
        : theme (themeToUse), actions (std::move (actionsToUse))
    {
        for (auto* button : { &rec, &loop, &overdub, &undo, &clear, &keep, &keepAsCue, &pad })
            addAndMakeVisible (*button);

        /*  A PAD ON THE LIVE TAKE (namespace draft §105, AZQ-AZR): a cue after
            this one that plays the take between the loop's points as they
            stand - the whole take while it still records - and goes on reading
            it until Keep moves it onto the file. */
        pad.onClick = [this] { if (take.present && actions.pad) actions.pad (take.channelId, take.cueId); };
        pad.setTooltip ("Add a cue after this one that plays the live take between the loop's points -"
                        " put it in a sampler bank, a cart or on a key");

        /*  KEEP (§19.8): the take made a file in the show's media; as a cue, a
            media cue after this one that loops it between the points. */
        keep.onClick = [this] { if (take.present && actions.keep) actions.keep (take.channelId, false, take.cueId); };
        keepAsCue.onClick = [this] { if (take.present && actions.keep) actions.keep (take.channelId, true, take.cueId); };
        keep.setTooltip ("Write the take and its layers into the show's media, as a file");
        keepAsCue.setTooltip ("Write the take into the show's media, and add a cue after this one that loops it");

        /*  THE FIVE PRESSES, each the command of its name on the channel -
            what the D700's Rec and a transport cue send too, so the log says
            the same thing whichever hand it was. */
        rec.onClick = [this] { pressed ("record"); };
        loop.onClick = [this] { pressed ("loop"); };
        overdub.onClick = [this] { pressed ("overdub"); };
        undo.onClick = [this] { pressed ("undo"); };
        clear.onClick = [this] { pressed ("clear"); };

        /*  WHAT EACH PRESS DOES, under the pointer (namespace draft 181): the
            table of 19.3 a state at a time is the line under the picture;
            these say the button whatever the state. */
        rec.setTooltip ("Starts the take; again closes it and loops it; while it loops, lays a layer on top");
        loop.setTooltip ("Closes the take or the layer being recorded and loops it, or plays a take that is held silent");
        overdub.setTooltip ("Starts a layer on top of the take, or closes the one being laid");
        undo.setTooltip ("Takes the last layer off, or abandons what is being recorded");
        clear.setTooltip ("Empties the channel: the take and every layer");

        /*  A PAD'S OWN (namespace draft 181): how many times it plays its
            slice - a range's `loops`, one, a count, or nought for ever - and
            the loop's points taken as that slice. */
        for (auto* button : { &once, &repeat, &forEver, &fromLoop })
        {
            button->setWantsKeyboardFocus (false);
            addChildComponent (*button);
        }

        once.setTooltip ("Plays its slice once through");
        repeat.setTooltip ("Plays its slice the number of times in the box");
        forEver.setTooltip ("Loops its slice until something stops it");
        fromLoop.setTooltip ("Gives this pad the part of the take between the loop's in and out points as they stand:"
                             " move the loop in the mic cue's Take panel to hear a part, then take it here");

        once.onClick = [this] { setPasses (1); };
        repeat.onClick = [this] { setPasses (juce::jmax (2, repeatCount)); };
        forEver.onClick = [this] { setPasses (0); };
        fromLoop.onClick = [this] { sliceFromLoop(); };

        count.setEditable (true, true, false);
        count.setJustificationType (juce::Justification::centred);
        count.setTooltip ("How many times Repeat plays the slice");
        count.setText ("2", juce::dontSendNotification);
        count.onTextChange = [this]
        {
            //  A count from two up is a repeat; one typed is once through, as the waveform's box reads it.
            const auto typed = juce::jlimit (1, 999, count.getText().getIntValue());

            if (typed > 1)
                repeatCount = typed;

            setPasses (typed);
        };
        addChildComponent (count);

        /*  THE STEPS, ON A CARD (namespace draft 181): sampling, pads and
            Keep, a click away from where they are done. */
        help.setTooltip ("How to sample live, play slices of the take from pads, and keep it");
        help.setWantsKeyboardFocus (false);
        help.onClick = [this] { showHelp(); };
        addAndMakeVisible (help);

        applyTheme (theme);
        updateButtons();
    }

    void TakePanelComponent::applyTheme (const model::Theme& themeToUse)
    {
        theme = themeToUse;
        count.setFont (Look::font (theme, 13.0f));
        count.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
        count.setColour (juce::Label::backgroundColourId, Look::colour (theme, "panel-in"));
        count.setColour (juce::Label::outlineColourId, Look::colour (theme, "ink-off"));
        resized();
        repaint();
    }

    void TakePanelComponent::show (const model::FootReading& reading,
                                   std::shared_ptr<const audio::TakePictureSet> set)
    {
        take = reading.take;
        pictures = std::move (set);

        if (! take.present || take.state == "empty" || take.state == "recording")
            grabbed = hover = Edge::none;

        /*  ON A PAD, THE PAD'S CONTROLS in place of the presses and Keep
            (namespace draft 181): one row, laid out again when the cue under
            the panel changes from one to the other. */
        if (take.pad != padShown)
        {
            padShown = take.pad;
            grabbed = hover = Edge::none;

            for (auto* button : { &rec, &loop, &overdub, &undo, &clear, &keep, &keepAsCue, &pad })
                button->setVisible (! padShown);

            for (auto* button : { &once, &repeat, &forEver, &fromLoop })
                button->setVisible (padShown);

            count.setVisible (padShown);
            resized();
        }

        updateButtons();
        repaint();
    }

    void TakePanelComponent::updateButtons()
    {
        /*  REC, LOOP AND A LAYER RECORD A CUE'S INPUT, so they want a mic cue
            sounding on the channel - the engine's own rule, offered only where
            it would be applied, and the sentence says why when it is not. */
        const auto sounds = take.present && take.channelSounds;
        const auto& state = take.state;

        rec.setEnabled (sounds);
        loop.setEnabled (sounds && (state == "recording" || state == "overdubbing" || state == "held"));
        overdub.setEnabled (sounds && state != "empty");
        undo.setEnabled (take.present && ! take.keeping
                         && (take.layers > 0 || state == "recording" || state == "overdubbing"));
        clear.setEnabled (take.present && take.hasTake() && ! take.keeping);

        //  A change of the show, which the lock refuses; the file alone is not one.
        keep.setEnabled (take.mayKeep());
        keepAsCue.setEnabled (take.mayKeep() && ! take.locked);
        pad.setEnabled (take.mayPad());

        /*  A PAD'S: which of the three it is, lit - and said in the sentence
            and marked by the bar under it, since a colour alone says nothing
            (PRD 4.8). The count keeps the last number of repeats asked for. */
        const auto editable = take.mayEditPad();

        if (take.pad && take.passes > 1)
            repeatCount = take.passes;

        once.setToggleState (take.pad && take.passes == 1, juce::dontSendNotification);
        repeat.setToggleState (take.pad && take.passes > 1, juce::dontSendNotification);
        forEver.setToggleState (take.pad && take.passes == 0, juce::dontSendNotification);

        for (auto* button : { &once, &repeat, &forEver })
            button->setEnabled (editable);

        count.setEnabled (editable);

        if (! count.isBeingEdited())
            count.setText (juce::String (repeatCount), juce::dontSendNotification);

        fromLoop.setEnabled (take.mayTakeLoop());
    }

    void TakePanelComponent::setPasses (int passes)
    {
        if (! take.mayEditPad())
            return;

        if (! take.rangeId.empty())
        {
            if (passes != take.passes && actions.set != nullptr)
                actions.set (model::rangeAddress (take.rangeId, "loops"), std::to_string (passes));
        }
        else if (passes != 1 && actions.slice != nullptr)
        {
            /*  NO RANGE YET: the whole take, to its end, born with the
                passes - one record, one step of undo. Its out is the take as
                long as it is now, or as long as it may get. */
            const auto out = take.length > 0.0 ? take.length : take.capacity > 0.0 ? take.capacity : 1.0;
            actions.slice (take.cueId, 0.0, out, true, passes);
        }

        if (actions.say != nullptr)
            actions.say ("plays " + juce::String (model::passesWords (passes)));
    }

    void TakePanelComponent::sliceFromLoop()
    {
        if (! take.mayTakeLoop())
            return;

        if (take.rangeId.empty())
        {
            if (actions.slice != nullptr)
                actions.slice (take.cueId, take.loopIn, take.loopOut, false, take.passes);
        }
        else if (actions.setMany != nullptr)
        {
            actions.setMany ({ { model::rangeAddress (take.rangeId, "in"), osc::formatDouble (take.loopIn) },
                               { model::rangeAddress (take.rangeId, "out"), osc::formatDouble (take.loopOut) } });
        }

        if (actions.say != nullptr)
            actions.say ("slice " + juce::String (model::tenthsOfSeconds (take.loopIn)) + " to "
                           + juce::String (model::tenthsOfSeconds (take.loopOut)));
    }

    void TakePanelComponent::pressed (const char* verb)
    {
        if (take.present && actions.press != nullptr)
            actions.press (verb, take.channelId);
    }

    //==============================================================================
    void TakePanelComponent::resized()
    {
        const auto row = juce::roundToInt (theme.row * theme.type);
        auto strip = getLocalBounds().removeFromTop (row).reduced (10, 3);
        const auto width = juce::roundToInt (58.0 * theme.type);
        const auto gap = juce::roundToInt (4.0 * theme.type);

        //  The steps' card at the very end, on a mic cue and on a pad alike.
        help.setBounds (strip.removeFromRight (strip.getHeight()));
        strip.removeFromRight (gap);

        if (padShown)
        {
            /*  A PAD'S ROW (namespace draft 181): how it plays on the left,
                where the presses are on a mic cue, and the loop's points taken
                on the right, where Pad from loop is. */
            once.setBounds (strip.removeFromLeft (width));
            strip.removeFromLeft (gap);
            repeat.setBounds (strip.removeFromLeft (width));
            strip.removeFromLeft (gap);
            count.setBounds (strip.removeFromLeft (juce::roundToInt (40.0 * theme.type)));
            strip.removeFromLeft (gap);
            forEver.setBounds (strip.removeFromLeft (juce::roundToInt (66.0 * theme.type)));

            fromLoop.setBounds (strip.removeFromRight (juce::roundToInt (112.0 * theme.type)));

            wordsLeft = forEver.getRight();
            wordsRight = fromLoop.getX();
            return;
        }

        for (auto* button : { &rec, &loop, &overdub, &undo, &clear })
        {
            button->setBounds (strip.removeFromLeft (width));
            strip.removeFromLeft (gap);
        }

        //  Keep at the far end, apart from the presses: it changes no sound.
        keepAsCue.setBounds (strip.removeFromRight (juce::roundToInt (96.0 * theme.type)));
        strip.removeFromRight (gap);
        keep.setBounds (strip.removeFromRight (width));
        strip.removeFromRight (gap);
        pad.setBounds (strip.removeFromRight (juce::roundToInt (104.0 * theme.type)));

        wordsLeft = clear.getRight();
        wordsRight = pad.getX();
    }

    juce::Rectangle<int> TakePanelComponent::wordsArea() const
    {
        const auto row = juce::roundToInt (theme.row * theme.type);
        auto strip = getLocalBounds().removeFromTop (row).reduced (10, 0);
        strip.setLeft (wordsLeft + juce::roundToInt (12.0 * theme.type));
        strip.setRight (wordsRight - juce::roundToInt (12.0 * theme.type));
        return strip;
    }

    juce::Rectangle<int> TakePanelComponent::stepArea() const
    {
        //  Under the picture, between the two times the ruler says at its ends.
        const auto area = pictureArea();
        const auto margin = juce::roundToInt (72.0 * theme.type);

        return juce::Rectangle<int> (area.getX(), area.getBottom() + 2, area.getWidth(),
                                     juce::roundToInt (14.0 * theme.type)).reduced (margin, 0);
    }

    void TakePanelComponent::showHelp()
    {
        juce::CallOutBox::launchAsynchronously (makeHelpCard(), help.getScreenBounds(), nullptr);
    }

    std::unique_ptr<juce::Component> TakePanelComponent::makeHelpCard() const
    {
        /*  As wide as its longest line and as tall as its lines, in the font it
            is drawn in - never squeezed, never wrapped into a different list
            (the waveform's card, namespace draft 169). */
        const auto text = helpText();
        const auto font = Look::font (theme, 13.0f);
        const auto lines = juce::StringArray::fromLines (text);
        auto widest = 0;

        for (const auto& line : lines)
            widest = juce::jmax (widest, juce::GlyphArrangement::getStringWidthInt (font, line));

        auto words = std::make_unique<juce::Label> (juce::String(), text);
        words->setFont (font);
        words->setMinimumHorizontalScale (1.0f);
        words->setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
        words->setColour (juce::Label::backgroundColourId, Look::colour (theme, "panel-in"));
        words->setJustificationType (juce::Justification::topLeft);
        words->setBorderSize (juce::BorderSize<int> (10));
        words->setSize (widest + 28, juce::roundToInt (font.getHeight() * 1.2f * static_cast<float> (lines.size())) + 24);

        return words;
    }

    juce::String TakePanelComponent::helpText()
    {
        return juce::String::fromUTF8 (model::takeHelpWords().c_str());
    }

    juce::Rectangle<int> TakePanelComponent::pictureArea() const
    {
        const auto row = juce::roundToInt (theme.row * theme.type);
        return getLocalBounds().withTrimmedTop (row + 4)
                               .withTrimmedBottom (juce::roundToInt (16.0 * theme.type))
                               .reduced (10, 2);
    }

    double TakePanelComponent::secondsAt (int x) const
    {
        const auto area = pictureArea();
        const auto span = take.span();

        if (span <= 0.0 || area.getWidth() <= 0)
            return 0.0;

        return juce::jlimit (0.0, span, static_cast<double> (x - area.getX()) / area.getWidth() * span);
    }

    int TakePanelComponent::xOf (double seconds) const
    {
        const auto area = pictureArea();
        const auto span = take.span();

        if (span <= 0.0)
            return area.getX();

        return area.getX() + juce::roundToInt (juce::jlimit (0.0, span, seconds) / span * area.getWidth());
    }

    double TakePanelComponent::pointOf (Edge edge) const
    {
        /*  WHERE THE HAND HAS IT, while it is held: the tree says where the
            door put it a tick later, and an edge that trailed the pointer by a
            pass would feel like a rubber band. */
        if (edge == grabbed && sentSeconds >= 0.0)
            return sentSeconds;

        //  A pad's edges are its slice's (namespace draft 181), the loop's on a mic cue.
        if (take.pad)
            return edge == Edge::in ? take.sliceIn : take.sliceEnd();

        return edge == Edge::in ? take.loopIn : take.loopOut;
    }

    TakePanelComponent::Edge TakePanelComponent::edgeAt (juce::Point<int> where) const
    {
        /*  ONLY A CLOSED TAKE HAS A LOOP to move the edges of; a recording is
            still finding its length. */
        if (! take.present || take.state == "empty" || take.state == "recording" || take.span() <= 0.0
              || ! pictureArea().expanded (edgeReach, 0).contains (where))
            return Edge::none;

        //  A pad's slice is the show's, so not under the lock; the loop's points are tonight's.
        if (take.pad && ! take.mayDragSlice())
            return Edge::none;

        const auto toIn = std::abs (where.x - xOf (pointOf (Edge::in)));
        const auto toOut = std::abs (where.x - xOf (pointOf (Edge::out)));

        if (std::min (toIn, toOut) > edgeReach)
            return Edge::none;

        return toIn < toOut ? Edge::in : Edge::out;
    }

    //==============================================================================
    void TakePanelComponent::paint (juce::Graphics& g)
    {
        /*  WHAT IT IS DOING, IN WORDS FIRST: the state, the length and the
            layers, and why Rec is not offered when it is not. */
        auto said = model::takePanelWords (take);

        if (const auto why = model::takePressWhy (take); ! why.empty())
            said += "  " + why;

        g.setColour (Look::colour (theme, "ink-dim"));
        g.setFont (Look::font (theme, 13.0f));
        g.drawFittedText (juce::String::fromUTF8 (said.c_str()), wordsArea(),
                          juce::Justification::centredLeft, 2);

        if (! take.present)
            return;

        const auto area = pictureArea();

        g.setColour (Look::colour (theme, "panel-in"));
        g.fillRect (area);

        paintLoop (g, area);
        paintPicture (g, area);

        //  The time along the bottom: nought, and what the picture spans.
        const auto ruler = juce::Rectangle<int> (area.getX(), area.getBottom() + 2, area.getWidth(),
                                                 juce::roundToInt (14.0 * theme.type));
        g.setColour (Look::colour (theme, "ink-off"));
        g.setFont (Look::font (theme, 11.0f));
        g.drawText ("0 s", ruler, juce::Justification::centredLeft, false);
        g.drawText (juce::String (model::tenthsOfSeconds (take.span())), ruler,
                    juce::Justification::centredRight, false);

        /*  AND WHAT TO DO NEXT (namespace draft 181), between the two: the
            step the take is at, in a line. */
        if (const auto step = model::takeNextStep (take); ! step.empty())
        {
            g.setColour (Look::colour (theme, "ink-dim"));
            g.setFont (Look::font (theme, 12.0f));
            g.drawFittedText (juce::String::fromUTF8 (step.c_str()), stepArea(), juce::Justification::centred, 1, 0.7f);
        }
    }

    void TakePanelComponent::paintOverChildren (juce::Graphics& g)
    {
        /*  WHICH OF ONCE, REPEAT AND FOR EVER THE PAD IS, by a bar under it:
            a place, where the lit button alone would be a colour (PRD 4.8). */
        if (! padShown || ! take.present)
            return;

        const auto& chosen = take.passes == 0 ? forEver : take.passes == 1 ? once : repeat;

        g.setColour (Look::colour (theme, "picked"));
        g.fillRect (chosen.getBounds().removeFromBottom (2).reduced (3, 0));
    }

    void TakePanelComponent::paintLoop (juce::Graphics& g, juce::Rectangle<int> area) const
    {
        if (take.state == "empty" || take.state == "recording" || take.span() <= 0.0)
            return;

        const auto x0 = xOf (pointOf (Edge::in)), x1 = xOf (pointOf (Edge::out));

        //  The loop: shaded, under the peaks.
        g.setColour (Look::colour (theme, "picked").withAlpha (0.16f));
        g.fillRect (juce::Rectangle<int> (x0, area.getY(), juce::jmax (1, x1 - x0), area.getHeight()));
    }

    void TakePanelComponent::paintPicture (juce::Graphics& g, juce::Rectangle<int> area) const
    {
        const auto* picture = pictures != nullptr ? pictures->of (take.channelId) : nullptr;
        const auto span = take.span();

        if (picture != nullptr && picture->bins > 0 && picture->sampleRate > 0 && span > 0.0)
        {
            const auto middle = area.getCentreY();
            const auto half = area.getHeight() / 2.0;
            const auto secondsPerBin = static_cast<double> (picture->binSamples) / picture->sampleRate;
            const auto laying = take.state == "overdubbing" ? picture->slots - 1 : -1;

            const auto takeInk = Look::colour (theme, "ink-dim");
            const auto layerInk = Look::colour (theme, "picked");
            const auto layingInk = Look::colour (theme, "live");

            /*  A COLUMN OF PIXELS AT A TIME: the loudest of the bins under it
                in each slot, stacked - the take at the bottom, each layer on
                it - and mirrored about the middle. */
            for (int x = 0; x < area.getWidth(); ++x)
            {
                const auto from = static_cast<double> (x) / area.getWidth() * span;
                const auto to = static_cast<double> (x + 1) / area.getWidth() * span;
                const auto first = static_cast<int> (std::floor (from / secondsPerBin));

                if (first >= picture->bins)
                    break;

                const auto last = juce::jlimit (first, picture->bins - 1,
                                                static_cast<int> (std::ceil (to / secondsPerBin)) - 1);
                auto stacked = 0.0;

                for (int slot = 0; slot < picture->slots; ++slot)
                {
                    auto loudest = 0.0f;

                    for (int bin = first; bin <= last; ++bin)
                        loudest = std::max (loudest, picture->peak (slot, bin));

                    if (loudest <= 0.0f)
                        continue;

                    const auto under = stacked;
                    stacked = std::min (1.0, stacked + static_cast<double> (loudest));

                    const auto low = juce::roundToInt (under * half);
                    const auto high = juce::roundToInt (stacked * half);
                    const auto tall = juce::jmax (1, high - low);

                    g.setColour (slot == 0 ? takeInk : slot == laying ? layingInk : layerInk);
                    g.fillRect (area.getX() + x, middle - high, 1, tall);
                    g.fillRect (area.getX() + x, middle + low, 1, tall);
                }
            }

            //  WHERE A RECORDING HAS GOT TO: its growing edge, in the live colour.
            if (take.state == "recording")
            {
                g.setColour (layingInk);
                g.fillRect (xOf (picture->seconds()), area.getY(), 2, area.getHeight());
            }
        }
        else
        {
            g.setColour (Look::colour (theme, "ink-off"));
            g.setFont (Look::font (theme, 12.0f));
            g.drawFittedText (take.state == "empty" ? "no take yet" : "the take's picture is not here yet",
                              area, juce::Justification::centred, 1);
        }

        if (take.state == "empty" || take.state == "recording" || span <= 0.0)
            return;

        /*  THE EDGES, over the peaks: a line each, brighter under the hand,
            with where it stands in words beside it. */
        g.setFont (Look::font (theme, 11.0f));

        for (const auto edge : { Edge::in, Edge::out })
        {
            const auto seconds = pointOf (edge);
            const auto x = xOf (seconds);
            const auto lit = edge == grabbed || (grabbed == Edge::none && edge == hover);

            g.setColour (Look::colour (theme, lit ? "picked" : "ink"));
            g.fillRect (x - (lit ? 1 : 0), area.getY(), lit ? 3 : 2, area.getHeight());

            const auto label = juce::String (edge == Edge::in ? "in " : "out ")
                               + juce::String (model::tenthsOfSeconds (seconds));
            const auto labelWidth = juce::roundToInt (64.0 * theme.type);
            const auto box = edge == Edge::in
                                 ? juce::Rectangle<int> (x + 4, area.getY() + 2, labelWidth, 14)
                                 : juce::Rectangle<int> (x - 4 - labelWidth, area.getY() + 2, labelWidth, 14);

            g.drawText (label, box, edge == Edge::in ? juce::Justification::centredLeft
                                                     : juce::Justification::centredRight, false);
        }

        /*  THE PLAYHEAD, going round - the loop's, so not on a pad's panel,
            where it would read as the pad's own place in its slice. */
        if (! take.pad && (take.state == "looping" || take.state == "overdubbing"))
        {
            g.setColour (Look::colour (theme, "standby"));
            g.fillRect (xOf (take.playhead), area.getY(), 2, area.getHeight());
        }
    }

    //==============================================================================
    void TakePanelComponent::mouseMove (const juce::MouseEvent& event)
    {
        const auto now = edgeAt (event.getPosition());

        setMouseCursor (now != Edge::none ? juce::MouseCursor::LeftRightResizeCursor
                                          : juce::MouseCursor::NormalCursor);

        if (now != hover)
        {
            hover = now;
            repaint();
        }
    }

    void TakePanelComponent::mouseExit (const juce::MouseEvent&)
    {
        if (hover != Edge::none)
        {
            hover = Edge::none;
            repaint();
        }
    }

    void TakePanelComponent::mouseDown (const juce::MouseEvent& event)
    {
        grabbed = edgeAt (event.getPosition());
        sentSeconds = -1.0;

        //  A pad's slice is not the dial's: the dial turns the take's live rows (rule BQ as amended).
        if (take.pad)
            return;

        /*  A PRESS ON AN EDGE PUTS IT ON THE MASTER DIAL too (rule BQ,
            amended by §19.7): the point is a number a hand may write. */
        if (grabbed != Edge::none && actions.dial != nullptr)
            actions.dial (model::loopPointAddress (take.channelId, grabbed == Edge::in));
    }

    void TakePanelComponent::mouseDrag (const juce::MouseEvent& event)
    {
        if (grabbed == Edge::none || actions.set == nullptr)
            return;

        /*  ONE WRITE PER MILLISECOND MOVED, not one per pixel event: the
            door clamps it to the take and keeps the two a loop apart. */
        auto seconds = std::round (secondsAt (event.x) * 1000.0) / 1000.0;

        /*  A PAD'S EDGE (namespace draft 181) is kept inside the take and off
            the other edge here, since no door does it for a row of the show;
            and it is written on its range - or, on a pad that has none yet,
            only drawn until the hand lets go, when the range is made. */
        if (take.pad)
            seconds = model::padEdgeSeconds (take, grabbed == Edge::in, seconds);

        if (std::abs (seconds - sentSeconds) < 0.0005)
            return;

        sentSeconds = seconds;

        if (! take.pad)
            actions.set (model::loopPointAddress (take.channelId, grabbed == Edge::in), osc::formatDouble (seconds));
        else if (! take.rangeId.empty())
            actions.set (model::rangeAddress (take.rangeId, grabbed == Edge::in ? "in" : "out"), osc::formatDouble (seconds));
        else
            repaint();

        if (actions.say != nullptr)
            actions.say (juce::String (grabbed == Edge::in ? "in at " : "out at ")
                           + juce::String (model::tenthsOfSeconds (seconds)));
    }

    void TakePanelComponent::mouseUp (const juce::MouseEvent&)
    {
        /*  A PAD THAT HAD NO RANGE IS GIVEN ONE where the hand left the edge
            (namespace draft 181): from there to the take's end for the in
            edge, from nought to there for the out - one record. */
        if (take.pad && take.rangeId.empty() && grabbed != Edge::none && sentSeconds >= 0.0
              && take.mayDragSlice() && actions.slice != nullptr)
        {
            if (grabbed == Edge::in)
                actions.slice (take.cueId, sentSeconds, take.length, true, take.passes);
            else
                actions.slice (take.cueId, 0.0, sentSeconds, false, take.passes);
        }

        grabbed = Edge::none;
        repaint();
    }
}

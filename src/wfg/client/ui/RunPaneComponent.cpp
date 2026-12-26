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

#include <wfg/client/ui/RunPaneComponent.h>

#include <wfg/client/model/Text.h>
#include <wfg/client/model/Timecode.h>
#include <wfg/client/ui/Look.h>
#include <wfg/engine/audio/Timbre.h>

#include <algorithm>
#include <utility>

namespace wfg::client::ui
{
    namespace
    {
        /*  THE SCALE OF A SCRUB OVER SOMETHING WITH NO MEASURED END: a scene
            nothing under which is known, a timecode run that goes until it is
            stopped (namespace draft §59) - a minute across the strip, which is
            a scale rather than a claim: the head is not held to it. */
        constexpr double unmeasuredSeconds = 60.0;

        /*  THE CURSOR OF A STRIP THAT WILL NOT SCRUB (2026-10-05, namespace
            draft §30.6), the universal "not here": a ring and the bar across
            it, ink over a light edge so it reads on the dark pane and the
            light one alike. Shape alone, no colour that means anything (§4.8).
            The platform's own set has no such cursor. */
        juce::MouseCursor drawRefusedCursor()
        {
            constexpr int size = 24;
            juce::Image image (juce::Image::ARGB, size, size, true);

            {
                juce::Graphics g (image);
                const auto ring = juce::Rectangle<float> (3.0f, 3.0f, 18.0f, 18.0f);
                const auto centre = ring.getCentre();
                const auto bar = juce::Line<float> (centre.translated (-6.0f, -6.0f), centre.translated (6.0f, 6.0f));

                g.setColour (juce::Colours::white);
                g.drawEllipse (ring, 4.5f);
                g.drawLine (bar, 4.5f);
                g.setColour (juce::Colours::black);
                g.drawEllipse (ring, 2.0f);
                g.drawLine (bar, 2.0f);
            }

            return juce::MouseCursor (image, size / 2, size / 2);
        }
    }

    RunPaneComponent::RunPaneComponent (const model::Theme& themeToUse, Actions actionsToUse)
        : actions (std::move (actionsToUse)), theme (themeToUse), refused (drawRefusedCursor())
    {
        viewport.setViewedComponent (&canvas, false);
        viewport.setScrollBarsShown (true, false);
        viewport.setWantsKeyboardFocus (false);
        canvas.setWantsKeyboardFocus (false);
        addAndMakeVisible (viewport);
        addAndMakeVisible (errorToggle);
        addAndMakeVisible (clearErrors);
        addChildComponent (errorList);
        errorList.setWantsKeyboardFocus (false);
        errorToggle.setWantsKeyboardFocus (false);
        clearErrors.setWantsKeyboardFocus (false);
        errorToggle.setClickingTogglesState (true);
        errorToggle.onClick = [this] { updateErrors(); };
        clearErrors.setTooltip ("Dismiss all recorded cue errors");
        clearErrors.onClick = [this] { errorLog.clear(); updateErrors(); };
        errorList.setOutlineThickness (0);
        updateErrors();

        applyTheme (theme);
    }

    int RunPaneComponent::rowHeight() const noexcept
    {
        /*  HALF AGAIN AS TALL AS A CUE ROW, because a run row is two things
            now: the line of words it always was, and the strip under it that
            says what is sounding and how far through it is. The extra is the
            strip's, so the words keep the height they were judged at.

            ROWS WERE ALL ONE HEIGHT while this was a `juce::ListBox`, which
            requires it. They are not now, and the reason is in the header:
            a picture wants room and a line does not.

            EACH ROW IS ITS OWN HEIGHT since 2026-09-18 ("only the active cues
            with the waveform should be taller, not the OSC, MIDI, fade cues"):
            this is the height of the WORDS, and `heightOf` adds a band to it
            for a row that has a picture to put there. A waveform is a PICTURE
            and wants its own band; a cursor is one MARK and lies behind the
            words. The words keep their own height either way, so the picture
            cannot squeeze the line above it. */
        return juce::roundToInt (theme.row * theme.type);
    }

    int RunPaneComponent::getNumRows() { return static_cast<int> (errorLog.errors().size()); }

    juce::String RunPaneComponent::getNameForRow (int row)
    {
        if (row < 0 || row >= getNumRows()) return {};
        const auto& error = errorLog.errors()[static_cast<std::size_t> (getNumRows() - row - 1)];
        return juce::String (error.cueName.empty() ? error.cueId : error.cueName)
             + " — " + juce::String (error.error);
    }

    void RunPaneComponent::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
    {
        g.fillAll (Look::colour (theme, selected ? "panel-in" : "panel-runs"));
        g.setColour (Look::colour (theme, "ink"));
        g.setFont (Look::font (theme, 12.0f));
        g.drawFittedText (getNameForRow (row), 8, 3, width - 48, height - 6,
                         juce::Justification::centredLeft, 2);
    }

    void RunPaneComponent::inspectError (int row)
    {
        if (! editing || row < 0 || row >= getNumRows() || ! actions.inspectError) return;
        actions.inspectError (errorLog.errors()[static_cast<std::size_t> (getNumRows() - row - 1)].cueId);
    }
    juce::Component* RunPaneComponent::refreshComponentForRow (int row, bool, juce::Component* existing)
    {
        auto* controls = static_cast<ErrorControls*> (existing);
        if (! controls) controls = new ErrorControls (*this);
        controls->row = row;
        controls->close.setTitle ("Dismiss " + getNameForRow (row));
        return controls;
    }
    void RunPaneComponent::dismissError (int row)
    {
        if (row < 0 || row >= getNumRows()) return;
        errorLog.dismiss (static_cast<std::size_t> (getNumRows() - row - 1));
        updateErrors();
    }
    void RunPaneComponent::listBoxItemClicked (int row, const juce::MouseEvent&) { inspectError (row); }
    void RunPaneComponent::returnKeyPressed (int row) { inspectError (row); }

    void RunPaneComponent::updateErrors()
    {
        errorToggle.setButtonText (juce::String (errorToggle.getToggleState() ? "v Errors (" : "> Errors (")
                                   + juce::String (getNumRows()) + ")");
        clearErrors.setEnabled (getNumRows() > 0);
        errorList.updateContent();
        resized(); repaint();
    }

    void RunPaneComponent::applyTheme (const model::Theme& themeToUse)
    {
        theme = themeToUse;
        errorList.setColour (juce::ListBox::backgroundColourId, Look::colour (theme, "panel-runs"));
        errorList.setRowHeight (juce::jmax (36, rowHeight() * 2));

        resized();
        repaint();
    }

    int RunPaneComponent::stripHeight() const noexcept
    {
        /*  FOUR TIMES WHAT IT WAS (author, 2026-09-18: "you can make the
            waveform on the running cues panel four times their current
            height"). It was a third of a row, which was enough for a shape and
            not enough to read one: an envelope needs room before an operator
            can tell an attack from a swell.

            Added only to a row with a picture to draw, which is what keeps a
            wait, a fade or an OSC cue one line high. */
        return juce::roundToInt (theme.row * theme.type * 2.0);
    }

    int RunPaneComponent::heightOf (const model::RunRow& entry) const
    {
        return rowHeight() + (hasWaveform (entry) ? stripHeight() : 0)
                 + (! bigRun.empty() && entry.id == bigRun ? bigHeight() : 0);
    }

    int RunPaneComponent::heightOfRow (int index) const
    {
        return index >= 0 && index < static_cast<int> (rows.size())
                 ? heightOf (rows[static_cast<std::size_t> (index)]) : 0;
    }

    int RunPaneComponent::bigHeight() const noexcept
    {
        /*  THREE LINES OF THE ROW, a figure read from the back of a room - and
            no more, so the rest of the pane stays in reach. Mine (BKP). */
        return rowHeight() * 3;
    }

    RunPaneComponent::TimeCells RunPaneComponent::timeCellsOf (const model::RunRow& entry, int width) const
    {
        /*  THE SAME CUTS `paintRow` MAKES, in its order: the kill cross off the
            right, the remaining time beside it; the state off the left, the
            elapsed time beside it. */
        const auto unit = juce::roundToInt (theme.type * 7.0);
        const auto pad = unit / 2;
        const auto font = Look::font (theme, 12.0f);

        auto area = juce::Rectangle<int> (0, 0, width, rowHeight()).reduced (pad, 0);
        area.removeFromLeft (pad);
        area.removeFromRight (unit * 3);

        const auto measure = [&font, unit] (const std::string& words)
        {
            return words.empty() ? 0
                                 : juce::jmax (unit * 5, juce::GlyphArrangement::getStringWidthInt (
                                                             font, juce::String (juce::CharPointer_UTF8 (words.c_str()))) + unit);
        };

        TimeCells cells;
        cells.remaining = area.removeFromRight (measure (entry.remainingWords()));
        area.removeFromLeft (unit * 6);
        cells.elapsed = area.removeFromLeft (measure (entry.elapsedWords()));
        return cells;
    }

    void RunPaneComponent::paintBigTime (const model::RunRow& entry, juce::Graphics& g,
                                         juce::Rectangle<int> band, juce::Colour tint)
    {
        const auto remaining = bigWhich == "remaining";
        const auto words = remaining ? entry.remainingWords() : entry.elapsedWords();
        const auto unit = juce::roundToInt (theme.type * 7.0);

        /*  WHICH OF THE TWO IT IS, in a word beside it - never the figure's
            colour alone (§4.8). The words are mine. */
        auto inner = band.reduced (unit, 0);
        auto said = inner.removeFromLeft (unit * 9);

        g.setColour (Look::colour (theme, "ink-dim"));
        g.setFont (Look::font (theme, 11.0f));
        g.drawText (remaining ? "remaining" : "elapsed", said, juce::Justification::centredLeft, false);

        /*  THE FIGURE, AS LARGE AS THE BAND TAKES IT and fitted to the width the
            column has: a wide pane reads it from further away. */
        g.setColour (remaining ? tint : Look::colour (theme, "ink"));
        g.setFont (Look::font (theme, 12.0f).withHeight (static_cast<float> (band.getHeight()) * 0.86f));
        g.drawFittedText (juce::String (juce::CharPointer_UTF8 (words.c_str())), inner,
                          juce::Justification::centredRight, 1, 0.5f);
    }

    juce::String RunPaneComponent::elapsedOf (int index) const
    {
        if (index < 0 || index >= static_cast<int> (rows.size()))
            return {};

        return juce::String (juce::CharPointer_UTF8 (rows[static_cast<std::size_t> (index)].elapsedWords().c_str()));
    }

    juce::String RunPaneComponent::remainingOf (int index) const
    {
        if (index < 0 || index >= static_cast<int> (rows.size()))
            return {};

        return juce::String (juce::CharPointer_UTF8 (rows[static_cast<std::size_t> (index)].remainingWords().c_str()));
    }

    void RunPaneComponent::enlargeTime (const std::string& runId, const std::string& which)
    {
        if (runId.empty() || (which != "elapsed" && which != "remaining"))
        {
            bigRun.clear();
            bigWhich.clear();
        }
        else
        {
            bigRun = runId;
            bigWhich = which;
        }

        layOutRows();
        canvas.repaint();
    }

    bool RunPaneComponent::canEnlarge (const std::string& which) const
    {
        if (bigWhich == which && ! bigRun.empty())
            return true;

        return std::any_of (rows.begin(), rows.end(), [&which] (const model::RunRow& row)
        {
            return row.state != "done" && row.state != "failed"
                     && ! (which == "remaining" ? row.remainingWords() : row.elapsedWords()).empty();
        });
    }

    bool RunPaneComponent::enlargeNewest (const std::string& which)
    {
        if (bigWhich == which && ! bigRun.empty())
        {
            enlargeTime ({}, {});
            return true;
        }

        //  The newest: the last drawn, the pane being in the order things happened.
        for (auto at = rows.rbegin(); at != rows.rend(); ++at)
            if (at->state != "done" && at->state != "failed"
                  && ! (which == "remaining" ? at->remainingWords() : at->elapsedWords()).empty())
            {
                enlargeTime (at->id, which);
                return true;
            }

        return false;
    }

    int RunPaneComponent::topOf (int index) const
    {
        auto y = 0;

        for (auto at = 0; at < index && at < static_cast<int> (rows.size()); ++at)
            y += heightOf (rows[static_cast<std::size_t> (at)]);

        return y;
    }

    int RunPaneComponent::rowAt (int y) const
    {
        auto top = 0;

        for (auto at = 0; at < static_cast<int> (rows.size()); ++at)
        {
            const auto bottom = top + heightOf (rows[static_cast<std::size_t> (at)]);

            if (y >= top && y < bottom)
                return at;

            top = bottom;
        }

        return -1;
    }

    void RunPaneComponent::layOutRows()
    {
        /*  The canvas is as wide as the viewport shows and as tall as the rows
            add up to; a pane taller than its viewport scrolls. */
        canvas.setSize (juce::jmax (1, viewport.getMaximumVisibleWidth()),
                        juce::jmax (1, topOf (static_cast<int> (rows.size()))));
    }

    void RunPaneComponent::Canvas::paint (juce::Graphics& g)
    {
        for (auto at = 0; at < static_cast<int> (owner.rows.size()); ++at)
        {
            const auto top = owner.topOf (at);
            const auto height = owner.heightOf (owner.rows[static_cast<std::size_t> (at)]);

            juce::Graphics::ScopedSaveState state (g);
            g.setOrigin (0, top);
            g.reduceClipRegion (0, 0, getWidth(), height);

            /*  A RUN THAT IS DONE IS DRAWN DIMMED for the seconds the engine
                keeps publishing it (author, 2026-09-18: "done cues in the
                active cues list can be greyed/dimmed"), so what is still
                sounding stands out from what has just stopped without
                anybody reading the state word. A failure is not dimmed: it
                is the row somebody needs to read. */
            const auto done = owner.rows[static_cast<std::size_t> (at)].state == "done";

            if (done)
                g.beginTransparencyLayer (0.4f);

            owner.paintRow (at, g, getWidth(), height);

            if (done)
                g.endTransparencyLayer();
        }
    }

    void RunPaneComponent::Canvas::mouseDown (const juce::MouseEvent& event)
    {
        owner.pressed (event);
    }

    void RunPaneComponent::Canvas::mouseDrag (const juce::MouseEvent& event)
    {
        owner.dragged (event);
    }

    void RunPaneComponent::Canvas::mouseUp (const juce::MouseEvent& event)
    {
        owner.released (event);
    }

    void RunPaneComponent::Canvas::mouseMove (const juce::MouseEvent& event)
    {
        owner.hovered (event);
    }

    void RunPaneComponent::Canvas::mouseExit (const juce::MouseEvent&)
    {
        owner.unhovered();
    }

    bool RunPaneComponent::overCross (int x) const
    {
        const auto unit = juce::roundToInt (theme.type * 7.0);
        return x >= canvas.getWidth() - unit * 3;
    }

    void RunPaneComponent::hovered (const juce::MouseEvent& event)
    {
        const auto index = rowAt (event.y);

        //  Not over the big time's band, which has no cross (§151, BKP).
        const auto onBig = index >= 0 && rows[static_cast<std::size_t> (index)].id == bigRun
                             && event.y >= topOf (index) + heightOfRow (index) - bigHeight();
        const auto over = index >= 0 && ! onBig && overCross (event.x)
                            ? rows[static_cast<std::size_t> (index)].id
                            : std::string {};

        /*  AND WHETHER THE HEAD UNDER THE POINTER CAN BE TAKEN, said with
            the cursor before the press: a strip that scrubs shows the
            left-right arrows, so nobody finds out by dragging a row that
            does nothing. The strip and not the whole row, since the cross
            at its right end is the other gesture. */
        std::string strip;

        /*  AND A STRIP THAT WILL NOT SCRUB SAYS SO (2026-10-05, namespace draft
            §30.6): a drag on a manual act or a sampler bank did nothing at all
            - a plain cursor, no ghost, no word - and the author could not tell
            a strip that does not scrub from one that had not heard the hand.
            Its cursor is a ring with a bar across it, and the tooltip says
            why. */
        std::string refusal;

        if (index >= 0 && over.empty())
        {
            const auto& entry = rows[static_cast<std::size_t> (index)];

            if (! onBig && stripFor (entry, canvas.getWidth(), heightOf (entry) - (entry.id == bigRun ? bigHeight() : 0))
                    .translated (0, topOf (index)).contains (event.getPosition()))
            {
                if (scrubbable (entry))
                    strip = entry.id;
                else
                    refusal = refusalOf (entry);
            }
        }

        if (over == hoverKill && strip == hoverScrub && refusal == hoverRefusal)
            return;

        hoverKill = over;
        hoverScrub = strip;
        hoverRefusal = refusal;
        canvas.setMouseCursor (! hoverKill.empty() ? juce::MouseCursor (juce::MouseCursor::PointingHandCursor)
                               : ! hoverScrub.empty() ? juce::MouseCursor (juce::MouseCursor::LeftRightResizeCursor)
                               : ! hoverRefusal.empty() ? refused
                                                        : juce::MouseCursor (juce::MouseCursor::NormalCursor));
        canvas.repaint();
    }

    std::string RunPaneComponent::refusalOf (const model::RunRow& entry) const
    {
        if (! entry.scrubRefusal.empty())
            return entry.scrubRefusal;

        /*  A SOUND THE ENGINE WOULD MOVE whose length nobody has measured yet:
            a file imported this session, before its analysis arrives. */
        if (entry.kind == "media" && entry.state == "playing" && entry.seekable
             && ! spanOf (entry).known())
            return "Its length is not known yet \xe2\x80\x94 it cannot be scrubbed";

        return {};
    }

    void RunPaneComponent::unhovered()
    {
        if (hoverKill.empty() && hoverScrub.empty() && hoverRefusal.empty())
            return;

        hoverKill.clear();
        hoverScrub.clear();
        hoverRefusal.clear();

        if (! scrub.active())
            canvas.setMouseCursor (juce::MouseCursor::NormalCursor);

        canvas.repaint();
    }

    bool RunPaneComponent::wouldStop (const model::RunRow& entry) const
    {
        if (hoverKill.empty())
            return false;

        /*  Up the parent chain to the hovered run, or to the top. A dozen
            rows, so a walk per row per repaint is nothing; bounded by the row
            count so a cycle the engine would never publish cannot hang it. */
        const auto* at = &entry;

        for (std::size_t steps = 0; at != nullptr && steps <= rows.size(); ++steps)
        {
            if (at->id == hoverKill)
                return true;

            const auto parent = at->parentRun;
            at = nullptr;

            if (parent.empty())
                break;

            for (const auto& row : rows)
                if (row.id == parent)
                {
                    at = &row;
                    break;
                }
        }

        return false;
    }

    bool RunPaneComponent::hasWaveform (const model::RunRow& entry) const
    {
        /*  ARMED IS NOT SOUNDING (author, 2026-09-18: "the audio files are also
            showing when setting the standby cue"). Parking the pointer on a
            media cue arms it, which reserves a voice and maps the file so that
            GO is instant - and that reservation is a run, which is right and is
            why it shows at all. What it is not is a cue making a noise, and a
            picture of the whole file under a row that is merely READY says
            more than the row means. It gets the cursor instead, which costs no
            height, and the picture arrives when the sound does. */
        /*  AND DONE IS NOT SOUNDING EITHER (author, 2026-09-18: "hide the
            waveform right away and only keep the name on a thinner strip like
            regular cues"): the picture goes the tick the sound does, and the
            row drops to one line for the seconds it is still shown. */
        if (media == nullptr || entry.kind != "media" || entry.file.empty()
              || ! entry.launched() || entry.state == "done")
        {
            return false;
        }

        const auto found = media->find (entry.file);

        return found != media->end() && found->second.pyramid != nullptr;
    }

    double RunPaneComponent::lengthOf (const model::RunRow& entry) const
    {
        if (entry.length > 0.0)
            return entry.length;

        if (media == nullptr || entry.file.empty())
            return 0.0;

        const auto found = media->find (entry.file);

        if (found == media->end())
            return 0.0;

        if (found->second.seconds > 0.0)
            return found->second.seconds;

        //  Failing that, the pyramid knows how many samples it saw.
        if (found->second.pyramid != nullptr && found->second.pyramid->sampleRate > 0)
            return static_cast<double> (found->second.pyramid->samples)
                     / static_cast<double> (found->second.pyramid->sampleRate);

        return 0.0;
    }

    const std::vector<model::Column>& RunPaneComponent::columnsFor (const std::string& file,
                                                                    int width,
                                                                    double from, double to)
    {
        static const std::vector<model::Column> none;

        if (media == nullptr || file.empty() || width <= 0)
            return none;

        if (width != barsWidth)
        {
            bars.clear();
            barsWidth = width;
        }

        /*  THE FILE AND THE STRETCH OF IT, because a strip no longer shows the
            whole recording: two cues over one file with different in and out
            points are two pictures, and one key for both would hand the second
            cue the first one's bar. Rounded to the millisecond so an edit
            somebody is dragging does not mint a new entry per pixel. */
        const auto key = file + "@" + std::to_string (juce::roundToInt (from * 1000.0))
                              + ":" + std::to_string (juce::roundToInt (to * 1000.0));

        if (const auto drawn = bars.find (key); drawn != bars.end())
            return drawn->second;

        const auto found = media->find (file);

        /*  NOT ANALYSED YET IS NOT CACHED, because it is a state the analyser
            thread is about to leave: caching the empty answer would leave the
            bar blank for the life of the window. */
        if (found == media->end() || found->second.pyramid == nullptr)
            return none;

        /*  A WINDOW THAT NOBODY HAS SAID ANYTHING ABOUT IS THE WHOLE FILE,
            which is what every strip was before ranges were drawn and is still
            the right answer for a cue that plays straight through. */
        if (! (to > from))
            return bars.emplace (key, model::waveform (*found->second.pyramid, found->second.peaks.get(), width))
                       .first->second;

        return bars.emplace (key, model::waveform (*found->second.pyramid, found->second.peaks.get(),
                                                   width, from, to))
                   .first->second;
    }

    /*  HOW FAR THROUGH THE STRETCH IT PLAYS a run has got, in [0, 1].

        The engine's `position` is a FILE position with the range wrap already
        in it, so a looping slice is back at its in-point on every pass; drawn
        against the played stretch, that is the head returning to the start of
        the slice, which is what the author asked to see (2026-09-21: *"for
        slices looping have cursor go back to the beginning of each slice as
        they play loops"*). */
    double RunPaneComponent::throughOf (const model::RunRow& entry) const
    {
        /*  (2026-10-05, namespace draft §30.6:) AND A SCENE'S over the round it
            is in, once the engine has solved one: its `position` counts across
            every round, and a head drawn against anything longer than a round
            sat pinned at the right edge from round two on. */
        const auto span = spanOf (entry);

        if (span.known())
            return model::playhead (entry.seconds, span.from, span.to);

        return 0.0;
    }

    /*  A HEAD ONLY OVER A KNOWN STRETCH, once the run has been let go: a sound
        whose length is measured, a scene in a round the engine solved, and a
        timecode run with a length - one that runs until it is stopped has no
        end to be part-way to (namespace draft §59), so its row is the label
        alone. */
    bool RunPaneComponent::headFor (const model::RunRow& entry) const
    {
        return (entry.launched() || entry.held()) && spanOf (entry).known();
    }

    juce::String RunPaneComponent::clockFor (const model::RunRow& entry)
    {
        return juce::String (entry.clockWords());
    }

    int RunPaneComponent::clockWidth (const model::RunRow& entry, const juce::Font& font) const
    {
        const auto unit = juce::roundToInt (theme.type * 7.0);
        return juce::jmax (unit * 5, juce::GlyphArrangement::getStringWidthInt (font, clockFor (entry)) + unit);
    }

    juce::String RunPaneComponent::ghostWordsFor (const model::RunRow& entry) const
    {
        /*  THE SECOND A RELEASE SENDS, as a clock - and for a timecode run the
            label it would land on (namespace draft §59, TC.8): its start plus
            the whole frames the second falls in, as the Runner counts a jump,
            and as the desk chasing it would read it. At the show's rate: the
            run's own copy of the rate is not published, and the two differ
            only when the rate was changed while the code ran. */
        auto words = juce::String (model::clockText (ghostSecond()));

        if (entry.kind == "timecode")
            if (const auto label = model::labelAt (entry.codeFrom, entry.codeRate, ghostSecond()); ! label.empty())
                words = juce::String (label);

        if (const auto gearing = model::rateText (scrub.rate()); ! gearing.empty())
            words += "  " + juce::String (juce::CharPointer_UTF8 ("\xc3\x97")) + juce::String (gearing);

        return words;
    }

    juce::String RunPaneComponent::ghostClock() const
    {
        if (! scrub.active())
            return {};

        for (const auto& row : rows)
            if (row.id == scrubRun)
                return ghostWordsFor (row);

        return {};
    }

    juce::String RunPaneComponent::clockOf (int index) const
    {
        if (index < 0 || index >= static_cast<int> (rows.size()))
            return {};

        return clockFor (rows[static_cast<std::size_t> (index)]);
    }

    juce::String RunPaneComponent::besideOf (int index) const
    {
        if (index < 0 || index >= static_cast<int> (rows.size()))
            return {};

        return juce::String (besideFor (rows[static_cast<std::size_t> (index)]));
    }

    std::string RunPaneComponent::besideFor (const model::RunRow& entry)
    {
        /*  A SAMPLER RUN'S OWN WORDS, at the right end of its line beside the
            position: a group's count of its members, a member's strip and what
            the strip is doing (§16.7). AND A MIC RUN'S (Phase 9b): the channel
            it is on, or that it waits for one or rings out - in the same place,
            by the same rule; and a time group's code and a chaser's step
            (namespace draft §60, TG.10), which the model puts in the same words. */
        auto beside = entry.samplerWords.empty() ? entry.liveWords : entry.samplerWords;

        /*  AND ITS COUNTS (2026-10-05, namespace draft §30.6; PRD §3.6 and
            §3.24, "current count visible on the strip"): "R2 2/2" on a sound
            with ranges, "round 2/3" on a scene - so a head that leaps back to
            a slice's in-point, or a scene's to its round's start, is read as
            the next pass and not as a fault. */
        if (const auto counts = model::countWords (entry); ! counts.empty())
            beside = beside.empty() ? counts : beside + " \xc2\xb7 " + counts;

        //  AND A SPEED THAT IS NOT ONE (namespace draft §22.7), after whatever else the run says: "×0.5".
        if (const auto speed = model::speedText (entry.rate); ! speed.empty())
            beside = beside.empty() ? speed : beside + " \xc2\xb7 " + speed;

        return beside;
    }

    bool RunPaneComponent::drawsHead (int index) const
    {
        if (index < 0 || index >= static_cast<int> (rows.size()))
            return false;

        const auto& entry = rows[static_cast<std::size_t> (index)];

        //  A wait draws its countdown and no head, whatever it knows (paintStrip).
        return ! entry.isWaiting() && headFor (entry);
    }

    model::StripSpan RunPaneComponent::spanOf (const model::RunRow& entry) const
    {
        /*  A scene with no solved round has none, and draws no head - as
            before: its scrub falls back to the old gearing (`pressed`). */
        return model::stripSpan (entry, entry.kind == "group" ? 0.0 : lengthOf (entry));
    }

    /*  WHAT GOES UNDER THE WORDS, which is one of three things and never two
        of them at once:

          a WAIT   - a bar in one colour, travelling the way that wait travels
          a SOUND  - the file's own waveform, coloured by what it sounds like
          anything else - a plain cursor on a shaded ground, in the run's colour

        The third is the author's (2026-09-18: "for non media files, ie without
        the coloured waveform, we should have just a cursor underneath the strip
        of the cue name"), and it is also where a media cue lands while its
        analysis is still being made: a waveform that is not ready yet is not a
        cue with nothing happening, so the cursor answers until the bar can. */
    void RunPaneComponent::paintStrip (const model::RunRow& entry, juce::Graphics& g,
                                       juce::Rectangle<int> strip, juce::Colour tint,
                                       bool layered)
    {
        if (entry.isWaiting())
        {
            paintCountdown (entry, g, strip, layered);
            return;
        }

        if (! layered && paintWaveform (entry, g, strip))
            return;

        paintCursor (entry, g, strip, tint, layered);
    }

    /*  A SHADED GROUND AND A CURSOR ON IT. The ground is what makes the strip a
        strip when there is no waveform to fill it, and the cursor is where the
        run has got to - drawn only when a LENGTH is known, because a cursor
        pinned at nought would be saying "the start" about something that has no
        measured end. */
    void RunPaneComponent::paintCursor (const model::RunRow& entry, juce::Graphics& g,
                                        juce::Rectangle<int> strip, juce::Colour tint,
                                        bool layered)
    {
        /*  BEHIND THE WORDS OR UNDER THEM. Layered, it draws no ground of its
            own - the row's is what it sits on - and everything is faint enough
            that a name reads over it; given a band, it can be solid. */
        if (! layered)
        {
            g.setColour (Look::colour (theme, "panel-in"));
            g.fillRect (strip);
        }

        /*  A SCENE'S HEAD TOO, over the round it is in, whenever the engine has
            solved one (2026-10-05, namespace draft §30.6) - a group's row drew
            no head at all, since a group has no length of its own, and the
            ghost of a grab was the only head it ever showed. */
        if (! headFor (entry))
            return;

        const auto through = throughOf (entry);
        const auto x = strip.getX() + juce::roundToInt (through * (strip.getWidth() - 1));

        /*  What is behind it, faintly, so the cursor reads as having come from
            somewhere rather than as a mark somebody put there. */
        g.setColour (tint.withAlpha (layered ? 0.14f : 0.25f));
        g.fillRect (strip.getX(), strip.getY(), x - strip.getX(), strip.getHeight());

        g.setColour (tint.withAlpha (layered ? 0.55f : 1.0f));
        g.fillRect (x, strip.getY(), 2, strip.getHeight());
    }

    /*  Answers whether it drew anything: a file the analyser has not been round
        to yet has no columns, and the caller falls back to a cursor rather than
        leaving the strip blank. */
    bool RunPaneComponent::paintWaveform (const model::RunRow& entry, juce::Graphics& g,
                                          juce::Rectangle<int> strip)
    {
        const auto& columns = columnsFor (entry.file, strip.getWidth(),
                                          entry.playFrom, entry.playTo);

        if (columns.empty())
            return false;

        /*  ON THE ROW'S OWN GROUND, with no fill of its own (author,
            2026-09-18: "the waveform background can be transparent showing the
            cell colour"). What separates the picture from the panel is the
            black trace along its edge below - which is the one place in this
            window a colour is not a token, because it is doing a job rather
            than saying anything. */
        const auto middle = strip.getCentreY();
        const auto half = strip.getHeight() / 2.0;

        const auto count = static_cast<int> (columns.size());

        /*  HOW FAR THIS COLUMN REACHES from the middle, in whole pixels,
            because the outline below has to land on the same edge the fill
            does - and a fill drawn in floats and an edge drawn in integers
            would disagree by a fraction all the way along. */
        const auto reach = [&columns, half] (int at)
        {
            return juce::jmax (1, juce::roundToInt (columns[static_cast<std::size_t> (at)].peak
                                                      * half));
        };

        /*  ONE LINE PER COLUMN, mirrored about the middle so it reads as a
            waveform rather than as a bar chart, and coloured by what that
            slice of the file SOUNDS like (§3.30). A minimum of one pixel, so
            silence is a line rather than a gap: a file that has not started is
            not a file that is missing. */
        for (auto at = 0; at < count; ++at)
        {
            const auto& column = columns[static_cast<std::size_t> (at)];

            g.setColour (juce::Colour::fromHSV (static_cast<float> (column.hue / 360.0),
                                                static_cast<float> (column.saturation),
                                                static_cast<float> (0.25 + column.lightness * 0.6),
                                                1.0f));

            const auto far = reach (at);

            g.fillRect (strip.getX() + at, middle - far, 1, far * 2);
        }

        /*  AND THE EDGE OF THE SHAPE, traced (author, 2026-09-18: "outline as a
            line not the whole background, just the edge the waveform shape").
            A box around the strip said where the picture was; this says what
            SHAPE it is, which is the thing an envelope is read for.

            Two pixels per column and a riser to its neighbour, so the line is
            continuous over a step rather than a row of dashes wherever the
            level changes quickly. */
        g.setColour (juce::Colours::black);

        for (auto at = 0; at < count; ++at)
        {
            const auto far = reach (at);
            const auto x = strip.getX() + at;

            g.fillRect (x, middle - far, 1, 1);
            g.fillRect (x, middle + far - 1, 1, 1);

            if (at == 0)
                continue;

            const auto before = reach (at - 1);
            const auto rise = juce::jmax (far, before) - juce::jmin (far, before);

            g.fillRect (x, middle - juce::jmax (far, before), 1, rise);
            g.fillRect (x, middle + juce::jmin (far, before), 1, rise);
        }

        /*  AND WHERE IT HAS GOT TO. Nought when the length is not known, which
            is a cue imported in this session - its duration arrives when the
            show is next opened - so the head sits at the left rather than
            sliding across a bar nobody has measured. */
        const auto known = spanOf (entry).known();
        const auto through = throughOf (entry);

        /*  WHERE ONE SLICE ENDS AND THE NEXT BEGINS, when the cue has more
            than one. Faint, because they are not the subject - but without
            them a playhead that leaps backwards at the end of a loop reads as
            a fault rather than as a repeat, and the marks are what turn the
            jump into something somebody can follow. */
        if (entry.ranges.size() > 1 && entry.playTo > entry.playFrom)
        {
            g.setColour (Look::colour (theme, "standby").withAlpha (0.45f));

            for (std::size_t at = 0; at + 1 < entry.ranges.size(); ++at)
            {
                const auto edge = model::playhead (entry.ranges[at].out,
                                                   entry.playFrom, entry.playTo);

                g.fillRect (strip.getX() + juce::roundToInt (edge * (strip.getWidth() - 1)),
                            strip.getY(), 1, strip.getHeight());
            }
        }

        if ((entry.launched() || entry.held()) && known)
        {
            /*  A HEAD THAT READS ON ANY COLOUR: two pixels of ink between one
                of black each side, since one pixel of ink over a yellow or a
                green frame vanished (author, 2026-09-18: "the cursor on the
                active cue waveform doesn't show or gets too slim to stay
                visible"). Black for the same reason the edge trace is: a job,
                not a token. */
            const auto x = strip.getX() + juce::roundToInt (through * (strip.getWidth() - 3));

            g.setColour (juce::Colours::black);
            g.fillRect (x, strip.getY(), 4, strip.getHeight());
            g.setColour (Look::colour (theme, "ink"));
            g.fillRect (x + 1, strip.getY(), 2, strip.getHeight());
        }

        return true;
    }

    void RunPaneComponent::paintCountdown (const model::RunRow& entry, juce::Graphics& g,
                                           juce::Rectangle<int> strip, bool layered)
    {
        /*  ONE COLOUR, TWO DIRECTIONS (author, 2026-09-18: "pre (right to
            left) and post (left to right) wait times can be one colour").

            A PRE-WAIT arrives at the cue: it empties right to left, so the
            moving edge travels towards the moment the thing fires, and an
            empty bar is a cue about to go. A POST-WAIT leaves the cue behind:
            it fills left to right, and a full bar is a run that is done. The
            MOTION is what tells them apart, which is exactly why one hue is
            enough - and why a hue would have been the weaker telling anyway
            (§4.8). */
        const auto left = model::countdown (entry.remaining, entry.waitTotal);
        const auto width = juce::roundToInt ((model::runsLeftToRight (entry.state) ? 1.0 - left
                                                                                   : left)
                                               * strip.getWidth());

        if (! layered)
        {
            g.setColour (Look::colour (theme, "panel-in"));
            g.fillRect (strip);
        }

        g.setColour (Look::colour (theme, "waiting").withAlpha (layered ? 0.18f : 0.75f));
        g.fillRect (strip.getX(), strip.getY(), width, strip.getHeight());
    }

    void RunPaneComponent::show (std::vector<model::RunRow> runs,
                                 std::shared_ptr<const audio::MediaRecords> mediaToUse)
    {
        media = std::move (mediaToUse);
        if (errorLog.observe (runs)) updateErrors();

        /*  A SCRUB IN PROGRESS RIDES THE PASS. The pointer against an edge of
            the window keeps the head sliding, and this - twenty-five times a
            second by the theme - is the clock it slides on; a run that has
            ended under the hand, or gone from the pane, lets the head go. */
        if (scrub.active())
        {
            const auto still = std::find_if (runs.begin(), runs.end(),
                                             [this] (const model::RunRow& row)
                                             { return row.id == scrubRun; });

            if (still == runs.end() || ! scrubbable (*still))
            {
                endScrub();
                scrubEndedInHand = true;
            }
            else if (scrubPush != 0)
            {
                scrub.push (scrubPush, 1.0 / juce::jmax (1.0, theme.refreshHz), scrubDistance);
                sendScrub (false);
            }
        }

        /*  THE WHOLE LIST OR NOTHING. A run's position moves every tick, so
            comparing row by row to find what changed would cost more than
            redrawing the dozen rows a busy pane holds - which is the opposite
            of the cue list's answer, and right for the opposite reason. What
            is still worth avoiding is `updateContent()` when the SET of runs
            has not changed, because that relays out every row. */
        const auto sameRuns = runs.size() == rows.size()
                           && std::equal (runs.begin(), runs.end(), rows.begin(),
                                          [] (const model::RunRow& a, const model::RunRow& b)
                                          { return a.id == b.id; });

        rows = std::move (runs);

        /*  THE BIG TIME ENDS WITH ITS CUE (§151, BKP, the author's pick): gone
            from the pane, done or failed, and the pane is as it was. */
        if (! bigRun.empty())
        {
            const auto still = std::find_if (rows.begin(), rows.end(),
                                             [this] (const model::RunRow& row) { return row.id == bigRun; });

            if (still == rows.end() || still->state == "done" || still->state == "failed")
            {
                bigRun.clear();
                bigWhich.clear();
            }
        }

        /*  The heights can change without the set changing - a media run's
            analysis arriving gives it a band - so the canvas is re-measured
            every pass. It is a sum over a dozen rows. */
        layOutRows();
        canvas.repaint();

        if (! sameRuns)
            repaint();          // the empty-pane sentence comes and goes with the set
    }

    void RunPaneComponent::paintRow (int index, juce::Graphics& g, int width, int height)
    {
        if (index < 0 || index >= static_cast<int> (rows.size()))
            return;

        const auto& entry = rows[static_cast<std::size_t> (index)];

        const auto unit = juce::roundToInt (theme.type * 7.0);
        const auto pad = unit / 2;

        g.fillAll (Look::colour (theme, "panel-runs"));

        /*  THE BIG TIME TAKES A BAND AT THE FOOT OF ITS ROW (§151, BKP): the
            row above it as it always is, the figure under it across the column. */
        const auto big = ! bigRun.empty() && entry.id == bigRun;
        auto bigBand = juce::Rectangle<int> {};

        if (big)
        {
            bigBand = { 0, height - bigHeight(), width, bigHeight() };
            height -= bigHeight();
        }

        /*  WHERE THE STRIP GOES, and there are two answers. A WAVEFORM takes
            a band of its own under the words, which is what the taller row
            exists for. Anything else lies BEHIND them across the whole row -
            drawn before them, so the name reads over it - and costs no height.

            Both stop short of the kill cross, so nothing runs under the one
            control in this pane. */
        const auto layered = ! hasWaveform (entry);
        const auto strip = stripFor (entry, width, height);

        if (! layered)
            height -= stripHeight();

        /*  THE STATE IS THE ROW'S LEFT EDGE AS WELL AS ITS MARK, so a pane
            read at a glance from across a booth still sorts what is sounding
            from what is waiting. Shape first, colour second (§4.8). */
        const auto colourFor = [this] (const std::string& state)
        {
            if (state == "playing")  return Look::colour (theme, "live");
            if (state == "armed")    return Look::colour (theme, "standby");
            if (state == "stopping") return Look::colour (theme, "stopping");
            if (state == "failed")   return Look::colour (theme, "failed");
            if (state == "done")     return Look::colour (theme, "ink-off");

            return Look::colour (theme, "waiting");
        };

        /*  A FADE IS NEITHER A SOUND NOR A WAIT and carries its own colour
            wherever it appears, because it is the one kind that changes
            something already sounding rather than starting or ending anything. */
        const auto tint = entry.kind == "fade" ? Look::colour (theme, "fade")
                                               : colourFor (entry.state);

        paintStrip (entry, g, strip, tint, layered);

        if (scrub.active() && entry.id == scrubRun)
            paintScrub (entry, g, strip);

        /*  WHAT THE HOVERED CROSS WOULD STOP is washed in the stopping colour
            and outlined, this row and every descendant: the answer to "what
            happens if I press this" given before the press, in a shape as
            well as a colour (§4.8). */
        const auto marked = wouldStop (entry);

        if (marked)
        {
            const auto stopping = Look::colour (theme, "stopping");
            g.setColour (stopping.withAlpha (0.18f));
            g.fillRect (0, 0, width, height);
            g.setColour (stopping);
            g.drawRect (0, 0, width, height, 1);
        }

        g.setColour (tint);
        g.fillRect (0, 0, 3, height);

        auto area = juce::Rectangle<int> (0, 0, width, height).reduced (pad, 0);
        area.removeFromLeft (pad);

        /*  THE KILL, at the right edge where the cross is drawn. Only a click
            on the cross sends it: a run stopped by a click that landed
            anywhere on the row is a cue an operator did not mean to stop. */
        /*  Wider and larger than it was, with room to its left, because it is
            the one control in this pane and it was asking for a small hand
            (author, 2026-09-18: "the X can be a bit larger too with some more
            spacing to its left"). */
        auto killCell = area.removeFromRight (unit * 3);
        g.setColour (Look::colour (theme, entry.id == hoverKill ? "stopping"
                                           : marked ? "ink" : "ink-off"));
        g.setFont (Look::font (theme, 16.0f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("\xc3\x97")),
                    killCell, juce::Justification::centred, false);

        /*  Where it has got to, when it has been let go - and for a timecode
            run its code's own label, `01:00:12:04` (namespace draft §59),
            which is wider than a sound's seconds: the cell grows to it rather
            than cutting the frames off, which are the part that moves. */
        /*  AND SINCE §151 (BKO) WHAT IS LEFT takes this place, a minus and the
            time to the end - nothing where there is none, a mic or a loop for
            ever - and elapsed goes on the left, after the state. */
        const auto cells = timeCellsOf (entry, width);
        g.setFont (Look::font (theme, 12.0f));

        const auto remainingWords = entry.remainingWords();
        g.setColour (Look::colour (theme, big && bigWhich == "remaining" ? "ink" : "ink-faint"));
        g.drawText (juce::String (juce::CharPointer_UTF8 (remainingWords.c_str())), cells.remaining,
                    juce::Justification::centredRight, false);
        area.removeFromRight (cells.remaining.getWidth());

        /*  The mark, or the word for every state that is not one of the two.

            FITTED, because "preparing" did not fit and came out as "prepari..."
            - and a truncated state is the one thing on this row somebody reads
            to know what is happening (author's screenshot, 2026-09-18). A mark
            is a glyph and never needs it; only the words do. */
        auto stateCell = area.removeFromLeft (unit * 6);

        //  Elapsed, after the state (§151, BKO).
        {
            const auto elapsedWords = entry.elapsedWords();
            g.setColour (Look::colour (theme, big && bigWhich == "elapsed" ? "ink" : "ink-faint"));
            g.setFont (Look::font (theme, 12.0f));
            g.drawText (juce::String (juce::CharPointer_UTF8 (elapsedWords.c_str())), cells.elapsed,
                        juce::Justification::centredLeft, false);
            area.removeFromLeft (cells.elapsed.getWidth());
        }

        g.setColour (tint);
        g.setFont (Look::font (theme, entry.mark().empty() ? 11.0f : 13.0f));

        if (entry.mark().empty())
            g.drawFittedText (juce::String (entry.state), stateCell,
                              juce::Justification::centredLeft, 1, 0.6f);
        else
            g.drawText (juce::String (juce::CharPointer_UTF8 (entry.mark().c_str())),
                        stateCell, juce::Justification::centredLeft, false);

        area.removeFromLeft (entry.depth * unit);

        /*  THE RUN'S OWN WORDS beside its position (`besideFor`, which a test
            reads too). Measured, and never more than half the line, so the
            name keeps the room it is read by. */
        const auto beside = besideFor (entry);

        if (! beside.empty())
        {
            const auto said = juce::String (beside);

            g.setFont (Look::font (theme, 12.0f));

            const auto wide = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), said) + unit;
            const auto cell = area.removeFromRight (juce::jmin (wide, area.getWidth() / 2));

            g.setColour (Look::colour (theme, "ink-dim"));
            g.drawText (said, cell, juce::Justification::centredRight, true);
        }

        /*  THE CUE'S NAME, because a run identifier is eight characters the
            engine drew and nobody recognises. A failure says why, in place of
            the name it would otherwise repeat from the row above. */
        g.setColour (Look::colour (theme, entry.error.empty() ? "ink" : "failed"));
        g.setFont (Look::font (theme, 13.0f));

        auto name = entry.cueName.empty() ? juce::String (entry.cueId)
                                          : juce::String (entry.cueName);

        /*  THE CUE THE ROTARIES ARE ON (2026-09-25): a knob before its name,
            and the name underlined - a mark and a line, never a colour alone
            (§4.8). A click on the name put it there. */
        if (entry.aimed)
            name = juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x8e ")) + name;

        //  AND WHAT IT DID WITHOUT, in words (audit 2026-12-26, B170): nothing sent, or no rack channel.
        const auto without = model::runWarningWords (entry.warning);

        g.drawText (! entry.error.empty() ? name + "  " + juce::String (entry.error)
                    : ! without.empty()   ? name + "  - " + juce::String (without)
                                          : name,
                    area, juce::Justification::centredLeft, true);

        if (entry.aimed)
        {
            const auto wide = juce::jmin (area.getWidth(),
                                          juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), name));
            g.fillRect (area.getX(), area.getCentreY() + juce::roundToInt (theme.type * 7.0), wide, 1);
        }

        if (big)
        {
            paintBigTime (entry, g, bigBand, tint);
            height += bigHeight();
        }

        g.setColour (Look::colour (theme, "rule").withAlpha (0.5f));
        g.fillRect (0, height - 1, width, 1);
    }

    void RunPaneComponent::clicked (const juce::MouseEvent& event)
    {
        clickAt (event.x, event.y);
    }

    void RunPaneComponent::clickAt (int x, int y)
    {
        const auto index = rowAt (y);

        if (index < 0)
            return;

        const auto& entry = rows[static_cast<std::size_t> (index)];

        /*  THE KILL, at the right edge where the cross is drawn. Only a click
            on the cross sends it: a run stopped by a click that landed
            anywhere on the row is a cue an operator did not mean to stop. */
        const auto unit = juce::roundToInt (theme.type * 7.0);

        /*  THE BIG TIME, PRESSED, IS PUT BACK (§151, BKP) - first, and right
            across: no cross is drawn on its band, so none is pressed there. */
        const auto top = topOf (index);

        if (! bigRun.empty() && entry.id == bigRun && y >= top + heightOf (entry) - bigHeight())
        {
            enlargeTime ({}, {});
            return;
        }

        if (x >= canvas.getWidth() - unit * 3)
        {
            //  Only the run whose cross was pressed, and only for a press on a cross (B159).
            if (actions.kill && (! pressedInPane || crossPressed == entry.id))
                actions.kill (entry.id);

            return;
        }

        //  A time cell on the name line makes that time big, or puts it back when it already is.

        if (y < top + rowHeight())
        {
            const auto cells = timeCellsOf (entry, canvas.getWidth());
            const auto at = juce::Point<int> (x, y - top);
            const auto which = cells.elapsed.contains (at)   ? std::string ("elapsed")
                             : cells.remaining.contains (at) ? std::string ("remaining")
                                                             : std::string {};

            if (! which.empty())
            {
                if (entry.id == bigRun && which == bigWhich)
                    enlargeTime ({}, {});
                else
                    enlargeTime (entry.id, which);

                return;
            }
        }

        /*  THE NAME AIMS A SURFACE'S ROTARIES at the cue (author, 2026-09-25:
            "a way to edit other running media cues like clicking on the label
            over the waveform"), and on the one already aimed lets go. The
            name's line, above the waveform's band - a press on the band is a
            scrub, and a scrub that did not move is a grab and nothing else. */
        const auto onNameLine = y < topOf (index) + rowHeight();

        if ((entry.kind == "media" || entry.kind == "mic") && onNameLine && actions.aim)
            actions.aim (entry.aimed ? std::string {} : entry.cueId);
    }

    juce::Rectangle<int> RunPaneComponent::stripFor (const model::RunRow& entry, int width,
                                                     int height) const
    {
        const auto unit = juce::roundToInt (theme.type * 7.0);
        const auto pad = unit / 2;

        /*  WHERE THE STRIP GOES, and there are two answers. A WAVEFORM takes
            a band of its own under the words, which is what the taller row
            exists for. Anything else lies BEHIND them across the whole row -
            drawn before them, so the name reads over it - and costs no height.

            Both stop short of the kill cross, so nothing runs under the one
            control in this pane. One function for the painter and the hit
            test, so a scrub lands on the pixels the head is drawn over. */
        if (! hasWaveform (entry))
            return juce::Rectangle<int> (0, 0, width, height).reduced (pad, 1)
                       .withTrimmedRight (unit * 3);

        return juce::Rectangle<int> (0, height - stripHeight(), width, stripHeight())
                   .reduced (pad + unit, 1);
    }

    //==============================================================================
    bool RunPaneComponent::scrubbable (const model::RunRow& entry) const
    {
        /*  A SOUND WITH A KNOWN LENGTH, OR A SCENE THE ENGINE CAN PLACE A
            SECOND IN. A media run in its pre-wait, or armed and not let go,
            has no head to move; a fade, a wait or a message has no material;
            a manual sequence has an operator between its members and no
            second to seek to. What is left is what `run.seek` accepts - which
            the engine says, run by run (`run/seekable`, K9): a scene that
            loops is sought within its round, one with a header once the
            header is over, and the pane offers neither before then. */
        /*  AND A RUN A LOAD TO TIME HOLDS (namespace draft §117): armed or
            being got ready, with its head where the load put it; its scrub
            is the loaded second's cursor. */
        if (! entry.seekable || (entry.state != "playing" && ! entry.held()))
            return false;

        if (entry.kind == "media")
            return (entry.launched() || entry.held()) && spanOf (entry).known();

        /*  A TIMECODE RUN (namespace draft §59, TC.8): `run.seek` moves its
            code since TC.7, and the engine's `seekable` says when. One with a
            length is held to it, as a sound to its file; one that runs until
            it is stopped has nothing to hold it to but its start, and is
            geared as a scene with no known length is. */
        if (entry.kind == "timecode")
            return entry.launched() || entry.held();

        return entry.kind == "group";
    }

    double RunPaneComponent::extentOf (const model::RunRow& entry) const
    {
        /*  HOW LONG A SCENE IS, FOR THE GEARING: the longest thing it is
            playing, since a scene has no file of its own to measure. A minute
            when nothing under it is known, which is a scale rather than a
            claim - the head is not clamped to it. */
        auto longest = 0.0;

        for (const auto& row : rows)
        {
            const auto* at = &row;

            for (std::size_t steps = 0; at != nullptr && steps <= rows.size(); ++steps)
            {
                if (at->parentRun.empty())
                {
                    at = nullptr;
                    break;
                }

                if (at->parentRun == entry.id)
                    break;

                const auto parent = at->parentRun;
                at = nullptr;

                for (const auto& candidate : rows)
                    if (candidate.id == parent)
                    {
                        at = &candidate;
                        break;
                    }
            }

            if (at != nullptr)
                longest = juce::jmax (longest, lengthOf (row));
        }

        return longest > 0.0 ? longest : unmeasuredSeconds;
    }

    double RunPaneComponent::secondsPerPixel (const model::RunRow& entry, int stripWidth) const
    {
        /*  THE STRETCH THE STRIP IS SHOWING, which since 2026-09-21 is the
            part of the file between the first in-point and the last out-point
            rather than the whole recording. A gearing measured against the
            whole file would move the sound a different distance from the one
            the hand travelled over the picture. (2026-10-05, namespace draft
            §30.6:) For a scene, the round it is in when the engine has solved
            one; else the longest thing it plays, as before. */
        const auto span = spanOf (entry);
        const auto seconds = span.known()              ? span.length()
                           : entry.kind == "group"     ? extentOf (entry)
                           : entry.kind == "timecode"  ? unmeasuredSeconds
                                                       : lengthOf (entry);

        return seconds / static_cast<double> (juce::jmax (1, stripWidth - 1));
    }

    void RunPaneComponent::pressed (const juce::MouseEvent& event)
    {
        scrubEndedInHand = false;
        const auto index = rowAt (event.y);

        /*  WHICH RUN'S CROSS THE BUTTON WENT DOWN ON (audit 2026-12-26, B159),
            or none: a row that leaves above moves the next one's cross under a
            hand that has not moved. */
        pressedInPane = true;
        crossPressed = index >= 0 && overCross (event.x) ? rows[static_cast<std::size_t> (index)].id : std::string {};

        if (index < 0 || overCross (event.x) || ! actions.seek)
            return;

        const auto& entry = rows[static_cast<std::size_t> (index)];

        /*  A PRESS ON THE BIG TIME IS A CLICK AND NEVER A GRAB (§151, BKP). One
            on a time cell may be either - the strip of a one-line row lies under
            the cells too - so it is noted, and a release that has not moved is
            the click (`released`). */
        {
            const auto top = topOf (index);
            const auto cells = timeCellsOf (entry, canvas.getWidth());
            const auto at = juce::Point<int> (event.x, event.y - top);

            if (entry.id == bigRun && event.y >= top + heightOf (entry) - bigHeight())
                return;

            pressedOnTime = event.y < top + rowHeight() && (cells.elapsed.contains (at) || cells.remaining.contains (at));
            pressedAt = event.getPosition();
        }

        const auto strip = stripFor (entry, canvas.getWidth(), heightOf (entry) - (entry.id == bigRun ? bigHeight() : 0))
                               .translated (0, topOf (index));

        if (! scrubbable (entry) || ! strip.contains (event.getPosition()))
            return;

        /*  THE HAND TAKES THE HEAD WHERE IT IS, not where the pointer landed:
            a press is a grab, and a grab that jumped the sound to the pixel
            under the finger would be a seek nobody meant. From here every
            pixel of travel moves it. The gearing halves every strip height
            above or below the strip - a band for a waveform, a line for a
            row - so the same reach means the same precision on both. */
        /*  HELD TO WHAT THE STRIP SHOWS, WHICH IS WHAT THE ENGINE HONOURS
            (2026-10-05, namespace draft §30.6): a sound to the stretch its
            ranges play - a second outside them lands at the next range's start
            or a hair inside the last (S2) - and a scene to the round it is in
            (K9's LW). The ghost head of a sound with ranges was drawn and
            clamped against the whole file while the strip showed its ranges,
            and moved a tenth as far as the hand; a scene's was clamped to
            nothing, while the seek it sent was clamped to the round. A scene
            with no solved round keeps its old gearing, a scale and not a
            claim, and no clamp.

            AND A SCENE IS SOUGHT ONCE, ON RELEASE (the author's RB): each seek
            ends every member and seats them again, so a seek a fifth of a
            second was a string of restarts and flickering rows. The ghost
            follows the hand; nothing is sent until it lets go. A sound keeps
            scrubbing live. */
        const auto span = spanOf (entry);
        const auto scene = entry.kind == "group";

        /*  AND A TIMECODE RUN IS SOUGHT ONCE, ON RELEASE, as a scene is (TC.8):
            each seek relocates its code - a full frame on MTC, a jump on the
            LTC line - and a desk chasing it relocates with it, firing what it
            passes on the way. The ghost follows the hand and its box says the
            label a release lands on; one jump is sent, where the hand let go. */
        const auto code = entry.kind == "timecode";

        model::Scrub::Setup setup;
        setup.position = entry.seconds;
        setup.from = span.known() ? span.from : 0.0;
        setup.to = span.known() ? span.to : 0.0;
        setup.secondsPerPixel = secondsPerPixel (entry, strip.getWidth());
        setup.unit = hasWaveform (entry) ? stripHeight() : rowHeight();
        setup.x = event.position.x;
        setup.onRelease = scene || code;

        scrub.begin (setup);
        scrubRun = entry.id;
        scrubStrip = strip;
        scrubDistance = 0.0;
        scrubPush = 0;

        /*  The scale frozen at the grab: the hand's scale stays under it. A
            code that runs until it is stopped has no stretch, so its ghost is
            drawn over the minute around where it was taken - pinned at the
            right edge of a minute from nought, a code an hour in would never
            have moved under the hand. */
        scrubFrom = span.known() ? span.from
                  : code         ? juce::jmax (0.0, entry.seconds - unmeasuredSeconds / 2.0)
                                 : 0.0;
        scrubTo = span.known() ? span.to
                : code         ? scrubFrom + unmeasuredSeconds
                               : extentOf (entry);
        scrubInRound = scene && span.known();

        canvas.setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        canvas.repaint();
    }

    void RunPaneComponent::dragged (const juce::MouseEvent& event)
    {
        if (! scrub.active())
            return;

        /*  ABOVE OR BELOW THE STRIP, in pixels, is the gearing; inside it is
            nought and 1:1. Measured from the strip the head was taken from,
            not from whatever row the pointer is over now. */
        const auto y = event.position.y;
        scrubDistance = juce::jmax (0.0f,
                                    static_cast<float> (scrubStrip.getY()) - y,
                                    y - static_cast<float> (scrubStrip.getBottom()));

        scrub.moveTo (event.position.x, scrubDistance);

        /*  AGAINST THE WINDOW'S EDGE, the head keeps sliding that way until
            the pointer comes back. The WINDOW's edge and not the pane's: the
            pane's left edge is the middle of the window, and a drag that
            crossed it would be a hand reaching for coarse travel, not one
            asking for more. */
        scrubPush = 0;

        if (auto* top = getTopLevelComponent())
        {
            const auto inWindow = event.getEventRelativeTo (top).position.x;

            if (inWindow <= 0.0f)
                scrubPush = -1;
            else if (inWindow >= static_cast<float> (top->getWidth() - 1))
                scrubPush = 1;
        }

        sendScrub (false);
        canvas.repaint();
    }

    void RunPaneComponent::released (const juce::MouseEvent& event)
    {
        const juce::ScopeGuard over { [this] { pressedInPane = false; crossPressed.clear(); } };

        /*  THE END OF A SCRUB WHOSE RUN HAS ENDED IS THE END OF IT (audit
            2026-12-26, B74): taken for a click, it stopped the cue whose cross
            the pointer had come to rest on. */
        if (std::exchange (scrubEndedInHand, false))
        {
            pressedOnTime = false;
            return;
        }

        if (! scrub.active())
        {
            clicked (event);
            return;
        }

        /*  A TIME CELL PRESSED AND LET GO WHERE IT WAS PRESSED is a click on the
            time (§151, BKP), not a grab: nothing is sought. */
        if (pressedOnTime && event.getPosition().getDistanceFrom (pressedAt) <= 3)
        {
            pressedOnTime = false;
            endScrub();
            clicked (event);
            return;
        }

        pressedOnTime = false;

        /*  Letting go sends where the head settled - once, whether or not the
            throttle would have - and a press that never moved sends nothing:
            a grab is not a seek. */
        sendScrub (true);
        endScrub();
    }

    void RunPaneComponent::sendScrub (bool letGo)
    {
        if (! scrub.active() || ! actions.seek)
            return;

        const auto send = letGo ? scrub.settle()
                                : scrub.due (juce::Time::getMillisecondCounterHiRes());

        if (send)
            actions.seek (scrubRun, ghostSecond());
    }

    double RunPaneComponent::ghostThrough() const
    {
        return scrubTo > scrubFrom ? juce::jlimit (0.0, 1.0, (scrub.target() - scrubFrom) / (scrubTo - scrubFrom))
                                   : 0.0;
    }

    double RunPaneComponent::ghostSecond() const
    {
        if (! scrub.active())
            return 0.0;

        /*  THE SECOND SENT IS THE GHOST'S PLACE IN THE ROUND THE SCENE IS IN
            NOW (namespace draft §30.6): a round that turned under a held ghost
            would otherwise send a second of the round just gone, which the
            engine clamps to the new round's start (K9's LW) - the hand let go
            three seconds into a round and the scene went back to its top. */
        if (scrubInRound)
            for (const auto& row : rows)
                if (row.id == scrubRun && row.roundLength > 0.0)
                    return row.roundFrom + (scrub.target() - scrubFrom);

        return scrub.target();
    }

    int RunPaneComponent::ghostX() const
    {
        if (! scrub.active())
            return -1;

        return scrubStrip.getX() + juce::roundToInt (ghostThrough() * (scrubStrip.getWidth() - 3));
    }

    void RunPaneComponent::endScrub()
    {
        scrub.end();
        scrubRun.clear();
        scrubPush = 0;
        canvas.setMouseCursor (! hoverScrub.empty() ? juce::MouseCursor::LeftRightResizeCursor
                                                    : juce::MouseCursor::NormalCursor);
        canvas.repaint();
    }

    void RunPaneComponent::paintScrub (const model::RunRow& entry, juce::Graphics& g,
                                       juce::Rectangle<int> strip)
    {
        /*  THE GHOST HEAD: where the hand has put it, drawn in the picked
            colour between two pixels of black so it reads over any frame of
            the waveform, beside the engine's own head, which stays where the
            sound is until the seek lands. Its clock and gearing sit in a
            small box next to it, on the strip's own ground, so a long track
            can be read to the tenth while it is being scrubbed. */
        /*  OVER THE STRETCH THE STRIP SHOWED AT THE GRAB (2026-10-05,
            namespace draft §30.6): the part of a file its ranges play, the
            round a scene is in. It was drawn against the whole file - a tenth
            as far as the hand on a cue with ranges - and a scene's against a
            length read again every paint, so the scale moved under a still
            hand. The clock says the second a release sends. */
        const auto x = strip.getX() + juce::roundToInt (ghostThrough() * (strip.getWidth() - 3));

        const auto picked = Look::colour (theme, "picked");

        g.setColour (juce::Colours::black);
        g.fillRect (x, strip.getY(), 4, strip.getHeight());
        g.setColour (picked);
        g.fillRect (x + 1, strip.getY(), 2, strip.getHeight());

        const auto words = ghostWordsFor (entry);

        g.setFont (Look::font (theme, 12.0f));

        const auto textWidth = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), words) + 8;
        const auto boxHeight = juce::jmin (strip.getHeight(), 16);
        auto box = juce::Rectangle<int> (x + 6, strip.getY(), textWidth, boxHeight);

        if (box.getRight() > strip.getRight())
            box.setX (juce::jmax (strip.getX(), x - 6 - textWidth));

        /*  A ROW WITH NO BAND has its words where the box would go, so the
            box sits at the strip's right end instead, beside the position
            the engine publishes - the two numbers a scrubbing hand compares. */
        if (! hasWaveform (entry))
            box = juce::Rectangle<int> (strip.getRight() - clockWidth (entry, g.getCurrentFont()) - 4 - textWidth,
                                        strip.getY(), textWidth, strip.getHeight());

        g.setColour (Look::colour (theme, "panel-runs").withAlpha (0.85f));
        g.fillRect (box);
        g.setColour (picked);
        g.drawText (words, box, juce::Justification::centred, false);
    }

    void RunPaneComponent::paint (juce::Graphics& g)
    {
        g.fillAll (Look::colour (theme, "panel-runs"));

        /*  AN EMPTY PANE SAYS SO. A blank rectangle and a pane that has stopped
            answering look identical, and the difference matters most at the
            moment somebody is wondering why nothing is happening. */
        if (rows.empty())
        {
            g.setColour (Look::colour (theme, "ink-off"));
            g.setFont (Look::font (theme, 12.0f));
            g.drawText ("nothing running", viewport.getBounds(), juce::Justification::centred, false);
        }
    }

    void RunPaneComponent::resized()
    {
        auto area = getLocalBounds();
        auto header = area.removeFromTop (juce::jmax (28, rowHeight()));
        clearErrors.setBounds (header.removeFromRight (65).reduced (3));
        errorToggle.setBounds (header.reduced (3));
        const bool expanded = errorToggle.getToggleState() && getNumRows() > 0;
        errorList.setVisible (expanded);
        if (expanded)
            errorList.setBounds (area.removeFromTop (juce::jmin (area.getHeight() / 2,
                                                               getNumRows() * errorList.getRowHeight())));
        viewport.setBounds (area);
        layOutRows();
    }
}

/* Go.dot — Copyright (C) 2026 Pierre-Olivier Boulant
   SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

/*
    A SAMPLING CHANNEL'S TAKE, AT THE FOOT (Phase 9c, stage 9c.4, namespace
    draft §19.7): the picture of the take and every layer on it, growing as it
    records; the loop between its in and out, whose edges a hand drags; the
    playhead going round; and the presses - Rec, Loop, Overdub, Undo, Clear -
    as the named commands they are, so the D700's Rec and a transport cue and
    this panel are the same five verbs.

    THE PICTURE IS THE RECORDER'S, NOT THIS COMPONENT'S. Its peaks come through
    the take pictures' door (audio/TakePictures.h), a column per so many
    chunks, the take first and each layer after it; the state, the length, the
    layers, the points and the playhead are the channel's rows
    (`model::readTake`). Nothing here measures anything.

    LAYERS ARE STACKED, the take at the bottom of each column and each layer
    on top of it, because what a loop sounds like is their sum - and a layer
    being laid is drawn in the live colour. Colour never says it alone (PRD
    §4.8): the sentence over the picture counts the layers.

    A DRAGGED EDGE IS THE TAKE'S DOOR: one `node.set` on the channel's
    `loopIn` or `loopOut` each time the second it stands on changes by a
    millisecond - logged, replayed, never a step of the history, allowed under
    the lock, because the points belong to tonight's take (decision CQ). A
    press on an edge also puts it on the master dial (rule BQ, amended).

    ON A PAD IT IS THE PAD'S PANEL (namespace draft 181). A pad is a sound that
    plays a slice of the take, and has no file to draw a waveform of: the same
    picture, with the pad's slice shaded on it and its two edges to drag, and
    in place of the presses, how it plays - Once, Repeat and a count, For ever
    - and Slice from loop, which gives it the loop's points as they stand. All
    of those are rows of the show, written through the ordinary doors and not
    offered under the lock, where the loop's points are tonight's.

    AND IT SAYS WHAT TO DO NEXT (the author, 2026-12-23: "add guidance for
    using the live sampler in the UI"): one line under the picture, the step
    the take is at, and a "?" that opens every step on a card - as the
    waveform's does for recording a curve (namespace draft 169).
*/

#include <wfg/client/model/Foot.h>
#include <wfg/client/model/Theme.h>
#include <wfg/engine/audio/TakePictures.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::ui
{
    class TakePanelComponent final : public juce::Component
    {
    public:
        struct Actions
        {
            /** One `node.set`: a loop point dragged. */
            std::function<void (const std::string& address, const std::string& text)> set;

            /** `take.<verb> <channel>`: record, loop, overdub, undo or clear. */
            std::function<void (const std::string& verb, const std::string& channelId)> press;

            /** `take.keep`: the take made a file, and with `asCue` a cue after this one that loops it. */
            std::function<void (const std::string& channelId, bool asCue, const std::string& afterCue)> keep;

            /** `take.pad`: a cue after this one that plays the live take between the loop's points (§105). */
            std::function<void (const std::string& channelId, const std::string& afterCue)> pad;

            /** A press on an edge: that point on the surfaces' master dial. */
            std::function<void (const std::string& address)> dial;

            /** Several rows in one step of undo: a pad given the loop's two points (181). */
            std::function<void (const std::vector<std::pair<std::string, std::string>>& writes)> setMany;

            /*  `range.create`: a pad that had no range given its slice, born
                with its passes - `toEnd` for one that runs to the take's end. */
            std::function<void (const std::string& cueId, double in, double out, bool toEnd, int passes)> slice;

            /** A sentence in the panel's head, or nothing to clear it. */
            std::function<void (const juce::String&)> say;
        };

        TakePanelComponent (const model::Theme&, Actions);

        void applyTheme (const model::Theme&);

        /** The reading for this pass, and the pictures taken with it. */
        void show (const model::FootReading&, std::shared_ptr<const audio::TakePictureSet>);

        void paint (juce::Graphics&) override;
        void resized() override;

        void mouseMove (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void paintOverChildren (juce::Graphics&) override;

        /** The card the "?" opens, as text. */
        static juce::String helpText();

    private:
        enum class Edge { none, in, out };

        juce::Rectangle<int> wordsArea() const;
        juce::Rectangle<int> pictureArea() const;

        double secondsAt (int x) const;
        int xOf (double seconds) const;
        double pointOf (Edge) const;
        Edge edgeAt (juce::Point<int>) const;

        void paintPicture (juce::Graphics&, juce::Rectangle<int>) const;
        void paintLoop (juce::Graphics&, juce::Rectangle<int>) const;
        void updateButtons();
        void pressed (const char* verb);

        /** The line under the picture, between its two times. */
        juce::Rectangle<int> stepArea() const;

        /** A pad's passes written: on its range, or on one made for it over the whole take. */
        void setPasses (int passes);

        /** A pad given the loop's points as its slice. */
        void sliceFromLoop();

        void showHelp();
        std::unique_ptr<juce::Component> makeHelpCard() const;

        model::Theme theme;
        Actions actions;

        model::TakeReading take;
        std::shared_ptr<const audio::TakePictureSet> pictures;

        juce::TextButton rec { "Rec" }, loop { "Loop" }, overdub { "Overdub" },
                         undo { "Undo" }, clear { "Clear" }, keep { "Keep" }, keepAsCue { "Keep as cue" },
                         pad { "Pad from loop" };

        /*  A PAD'S OWN (namespace draft 181): how many times it plays its
            slice, and the loop's points taken as that slice. The count is
            what Repeat writes, and is kept when Once or For ever is chosen,
            so Repeat again finds it. */
        juce::TextButton once { "Once" }, repeat { "Repeat" }, forEver { "For ever" },
                         fromLoop { "Slice from loop" }, help { "?" };
        juce::Label count;
        int repeatCount = 2;
        bool padShown = false;
        int wordsLeft = 0, wordsRight = 0;

        Edge hover = Edge::none;
        Edge grabbed = Edge::none;
        double sentSeconds = -1.0;
    };
}

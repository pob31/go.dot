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
    EVERY WATCHED RADIO MIC IN ONE PLACE (namespace draft §161, BOU, BOV; RW.6,
    RW.7). The author, 2026-12-02: *"One cue per microphone is going to fill up
    the screen ... I would use a foot panel to gather the various microphone
    info and add a warning icon like for other: green when batteries are fresh
    and Rx radio level is good, orange when below average and red when there's
    a missing transmitter info."*

    TWO SHAPES, ONE READING (model/Radios.h):

    - AT THE FOOT, a tile per mic, wrapping into rows: the cue's number and name,
      the mark and its word, why it is watched; then Tx - the battery as bars
      and as per cent and time left - and Rx - a bar and dBm per antenna, the
      audio, INTERF when the receiver says so; MUTE Tx when the pack is muted,
      and UNMUTE Rx, a button, when the receiver's output is. A tile clicked
      picks its cue; its × stops watching it (`watch.stop`).

    - IN SHOW MODE, A STRIP of the least height the window can give it (the
      author: "would use the minimum amount of window height"): one chip per
      mic, the worst first - its mark, its name, its battery and its best RF.
      A chip's tooltip is its tile in words; its × stops watching.

    Colour is never the only telling (§4.8): every level has its own shape and
    its own word beside its colour, and every number is written.
*/

#include <wfg/client/model/Radios.h>
#include <wfg/client/model/Theme.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <vector>

namespace wfg::client::ui
{
    class RadiosPanelComponent final : public juce::Component, public juce::TooltipClient
    {
    public:
        struct Actions
        {
            /** Picks the radio cue whose tile was clicked. */
            std::function<void (const std::string& cueId)> pick;

            /** `watch.stop` on the cue: its mic leaves the watch list. */
            std::function<void (const std::string& cueId)> stopWatching;

            /*  THE RECEIVER'S OUTPUT UNMUTED (the author, 2026-12-02: "The short
                cut to unmute Rx would be good"): `node.set <address> F` on the
                receiver's own mute - the one thing the panel writes. */
            std::function<void (const std::string& address)> unmuteReceiver;
        };

        RadiosPanelComponent (const model::Theme&, Actions, bool strip);

        void applyTheme (const model::Theme&);

        /** What a click and a × do, given after it is made (the strip is the Shell's, its actions the window's). */
        void setActions (Actions);

        /** The mics to draw. Cheap when nothing changed. */
        void show (const std::vector<model::RadioTile>& tiles);

        /** The height the strip wants at this width: one row of chips, or two when they do not fit. */
        int stripHeight (int width) const;

        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        juce::String getTooltip() override;

    private:
        struct Placed
        {
            juce::Rectangle<int> area;
            juce::Rectangle<int> stop;
            juce::Rectangle<int> unmute;    // where "UNMUTE Rx" is pressed, when the receiver's output is muted
            std::size_t tile = 0;
        };

        std::vector<Placed> layout (int width) const;
        void paintTile (juce::Graphics&, const model::RadioTile&, const Placed&) const;
        void paintChip (juce::Graphics&, const model::RadioTile&, const Placed&) const;
        juce::Colour toneOf (model::RadioLevel) const;
        void paintUnmute (juce::Graphics&, juce::Rectangle<int> where) const;
        int unit() const;

        model::Theme theme;
        Actions actions;
        bool strip;
        std::vector<model::RadioTile> tiles;
        int hovered = -1;
    };
}

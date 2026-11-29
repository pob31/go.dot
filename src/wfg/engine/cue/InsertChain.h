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
    HOW WIDE A CUE IS AFTER ITS INSERTS (2026-09-26, the author's decision:
    a plugin can make a mono cue stereo).

    A cue enters its voice as wide as its file. Every insert it switches in,
    in the set's order, either takes it - the cue no wider than the plugin's
    main inputs, the plugin's outputs at least as wide as the cue - and the
    cue comes out as wide as the plugin's outputs (never wider than the
    voice) when it filled the plugin's inputs, all of them or, mono, fed into
    every one; as wide as it went in otherwise. Or the insert passes it dry,
    whole, with a sentence saying why. A mono cue
    through a stereo reverb comes out stereo; the routing then reads that
    width rather than the file's (Runner::resolveRouting), so where the cue
    is sent somewhere with room for two sides it plays in stereo, and where
    there is room for one the sides are summed at a half each. A cue is
    never made narrower than its file. An insert switched out changes
    nothing, and the cue sounds exactly as it did before any of this.

    An insert whose plugin has not said what it takes - loading, missing,
    failed, or no table at all, as in a replay - is counted as taking the cue
    at its width and giving it back so: the routing is then the routing of
    before, which is what such a voice plays anyway (the lane is not called).

    The rule is `chainOf`, std-only and testable with plain numbers; the rest
    reads it off a cue, the show's set and the plugin table, the same way the
    runner sends a cue's inserts (slots are the graph's when there is one).
*/

#include <wfg/engine/audio/MixdownSettings.h>
#include <wfg/engine/plugin/PluginTable.h>

#include <juce_data_structures/juce_data_structures.h>

#include <string>
#include <vector>

namespace wfg::cue
{
    /** What one slot's plugin said it takes; `known` false when it has not. */
    struct InsertShape
    {
        bool known = false;
        int inputs = 0;
        int outputs = 0;
        int latencySamples = 0;
    };

    struct InsertStep
    {
        /** The cue switches this insert in. */
        bool switchedIn = false;

        /*  The channels the cue sends it - nought when it passes dry (switched
            out, or it will not take the cue) - and how many come back. */
        int feed = 0;
        int back = 0;

        /** Why a switched-in insert passes this cue dry, in one sentence. */
        std::string dryWhy;
    };

    struct InsertChain
    {
        std::vector<InsertStep> steps;

        /** How wide the cue is after its inserts: what the routing reads. */
        int channels = 0;

        /** What the inserts that take it declare between them, uncompensated. */
        int latencySamples = 0;
    };

    /*  THE RULE. `fileChannels` the cue's own width, `trackChannels` the
        voice's; one entry per slot in `switchedIn` and `shapes`. */
    InsertChain chainOf (int fileChannels, int trackChannels,
                         const std::vector<bool>& switchedIn, const std::vector<InsertShape>& shapes);

    /*  HOW MANY INSERTS A MEDIA CUE MAY HAVE (namespace draft §133, stage 4):
        a voice carries insert places, built with the graph, and a cue's
        inserts fill them in the cue's own order. Eight at most, whatever the
        graph was built with; `fx.create` refuses a ninth (`chain-full`). */
    constexpr int insertPlacesAtMost = 8;

    /*  A MEDIA CUE'S OWN CHAIN (namespace draft §133, stage 4, the author,
        2026-11-18): the entries of the set its inserts name, IN THE ORDER OF
        ITS Fx CHILDREN - which is the order they sound in, and the place on
        the voice each is sent by. An Fx naming what is not an entry of the
        set is left out, as is a second naming an entry already there and
        anything past the eighth. It was the set's order, the same for every
        cue (decision AE). */
    std::vector<std::string> ownChainOf (const juce::ValueTree& mediaCue);

    /** Each slot's shape off the table; unknown for an entry not loaded, or with no table. */
    std::vector<InsertShape> shapesOf (const std::vector<std::string>& slotIds, const plugin::PluginTable* table);

    /*  One media cue's chain, read off the document the way the runner sends
        its inserts: which of the slots it switches in, their shapes, its
        file's width and the voice's. */
    InsertChain chainOfCue (const juce::ValueTree& cue, const plugin::PluginTable* table, int trackChannels);

    /*  HOW MANY CHANNELS A CUE'S SOURCE HAS: a media cue's file's, as its
        `channels` row says; a mic cue's named input's width (Phase 9b), one
        for a mic that names none. */
    int sourceChannelsOf (const juce::ValueTree& cue);

    /*  WHICH WAY A MULTICHANNEL CUE PLAYS (namespace draft 156, BMA):
        `media/multichannel`. `off` is the audio cue as it always was, and
        every element that is not a media cue. */
    enum class MultiMode { off, mixdown, matrix };

    MultiMode multichannelOf (const juce::ValueTree& cue);

    /*  HOW MANY CHANNELS THE CUE'S FILE HAS, whatever the cue makes of them:
        `media/channels`, nought where nobody has said. `sourceChannelsOf` is
        what the cue PRESENTS to its chain and its outputs, which a mixdown
        makes one or two; this is the file's, for what reads the file. */
    int fileChannelsOf (const juce::ValueTree& cue);

    /*  A CUE'S MIXDOWN, AS THE VOICE TAKES IT (namespace draft 156, BMM):
        `media/mixdown` in rows of `media/mixdownWidth`, for a cue that is
        mixed down and has a grid - off for every other cue, and for a grid
        that is not whole rows. A cue whose mixdown is on presents its width,
        one channel or two, to its chain and its outputs (`sourceChannelsOf`). */
    audio::MixdownSettings mixdownOf (const juce::ValueTree& cue);

    /*  HOW WIDE THE VOICES ARE BUILT (namespace draft 156, BMQ), of a show's
        root: `audio/channelsPerTrack`, or the widest file a cue sends to the
        matrix when that is more - no wider than the matrix itself, since
        nothing past its last output is heard, and never above
        `voiceChannelsAtMost`. Derived, as a voice's insert places are from the
        show's longest chain, so a wide file needs no setting found and
        changed; the plugin places stay at what the show declares. */
    inline constexpr int voiceChannelsAtMost = 64;

    int voiceChannelsFor (const juce::ValueTree& showRoot);

    /** A rack channel's track is two channels wide, whatever its class (AudioHost). */
    inline constexpr int rackTrackChannels = 2;
}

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

#include <wfg/engine/audio/CueMixdown.h>

/*  AN audio/-INTERNAL HEADER, for CueOutputPlugin.h's reason: it names
    Tracktion types, because the thing it declares IS a Tracktion plugin. Only
    files under src/wfg/engine/audio/ and their tests should include it. */
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <tracktion_engine/tracktion_engine.h>

#include <array>
#include <atomic>

/*
    A voice's mixdown stage, as a Tracktion plugin (namespace draft 156, BMM):
    CueMixdown wrapped so it sits FIRST in the track's chain, before the take
    reader, the EQ and everything after.

    EqPlugin's shape line for line, with one difference that is the whole
    point of it. A voice is two channels wide in almost every show, and the
    file a multichannel cue mixes down is six, or sixteen. The clip's node is
    as wide as its FILE, and a plugin's node is as wide as the larger of its
    own buses and `getNumOutputChannelsGivenInputs` of what arrives - so this
    stage, answering "as many as arrive", is handed every channel of the file
    on a voice built for two, and the voice need be no wider for a mixdown.
    What it leaves is the first one or two channels and silence in the rest,
    which every stage after it passes over.

    OFF, IT RETURNS BEFORE IT TOUCHES THE BUFFER: every cue that is not a
    multichannel cue mixed down.
*/
namespace wfg::audio
{
    class MixdownPlugin final : public tracktion::engine::Plugin
    {
    public:
        explicit MixdownPlugin (tracktion::engine::PluginCreationInfo);
        ~MixdownPlugin() override;

        /** The name Tracktion stores in the Edit and looks the type up by. */
        static const char* xmlTypeName;

        /** The ValueTree to hand `PluginList::insertPlugin`; the voice's width rides on it. */
        static juce::ValueTree create (int numChannels);

        /** The grid and its atomics. Any thread; see CueMixdown. */
        CueMixdown& mixdown() noexcept              { return cueMixdown; }
        const CueMixdown& mixdown() const noexcept  { return cueMixdown; }

        /** The widest buffer a block has handed it since it was made: what a test asks. */
        int widestSeen() const noexcept             { return widest.load (std::memory_order_relaxed); }

        //======================================================================
        juce::String getName() const override;
        juce::String getPluginType() override;
        juce::String getSelectableDescription() override;

        void initialise (const tracktion::engine::PluginInitialisationInfo&) override;
        void deinitialise() override;
        void applyToBuffer (const tracktion::engine::PluginRenderContext&) override;

        BusLayout getBusses() const override;
        int getNumOutputChannelsGivenInputs (int numInputs) override;

        bool producesAudioWhenNoAudioInput() override    { return false; }
        double getLatencySeconds() override              { return 0.0; }
        bool canSidechain() override                     { return false; }
        bool shouldMeasureCpuUsage() const noexcept override { return false; }
        bool canBeAddedToClip() override                 { return false; }
        bool canBeAddedToRack() override                 { return false; }
        void restorePluginStateFromValueTree (const juce::ValueTree&) override {}

    private:
        int channels = 2;
        CueMixdown cueMixdown;
        std::atomic<int> widest { 0 };

        /*  The channel pointers for one call: as many as a file may have, a
            member, so nothing is sized on the audio thread. */
        std::array<float*, CueMixdown::maxInputs> pointers {};

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixdownPlugin)
    };
}

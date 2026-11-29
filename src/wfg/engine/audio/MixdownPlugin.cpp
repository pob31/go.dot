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

#include <wfg/engine/audio/MixdownPlugin.h>

#include <wfg/engine/rt/RtCheck.h>

#include <algorithm>

namespace wfg::audio
{
    namespace te = tracktion::engine;

    namespace
    {
        /*  Our own property name on the plugin's state tree, prefixed because
            it sits in the same tree as Tracktion's own. */
        const juce::Identifier channelsProperty { "wfgChannels" };
    }

    //==============================================================================
    const char* MixdownPlugin::xmlTypeName = "godotCueMixdown";

    juce::ValueTree MixdownPlugin::create (int numChannels)
    {
        return te::createValueTree (te::IDs::PLUGIN,
                                    te::IDs::type, xmlTypeName,
                                    channelsProperty, std::max (1, numChannels));
    }

    //==============================================================================
    MixdownPlugin::MixdownPlugin (te::PluginCreationInfo info)
        : te::Plugin (info)
    {
        const auto stored = static_cast<int> (state.getProperty (channelsProperty, 2));
        channels = std::clamp (stored > 0 ? stored : 2, 1, CueMixdown::maxInputs);
    }

    MixdownPlugin::~MixdownPlugin()
    {
        /*  Required of every Selectable, in the innermost subclass. */
        notifyListenersOfDeletion();
    }

    //==============================================================================
    juce::String MixdownPlugin::getName() const                { return "Go.dot Cue Mixdown"; }
    juce::String MixdownPlugin::getPluginType()                { return xmlTypeName; }
    juce::String MixdownPlugin::getSelectableDescription()     { return getName(); }

    te::Plugin::BusLayout MixdownPlugin::getBusses() const
    {
        /*  As EqPlugin: the input side `none()`, and present; the output the
            voice's width, which the override below is what sizes the buffer. */
        return BusLayout::singleInOut (te::ChannelConfiguration::none(),
                                       te::ChannelConfiguration::discreteChannels (channels));
    }

    int MixdownPlugin::getNumOutputChannelsGivenInputs (int numInputs)
    {
        /*  THE LINE THIS STAGE EXISTS BY. As many as arrive: a six-channel
            file on a voice built for two is handed whole, where a stage that
            answered the voice's width would be handed its first two. */
        return std::max (channels, numInputs);
    }

    //==============================================================================
    void MixdownPlugin::initialise (const te::PluginInitialisationInfo& info)
    {
        /*  Message thread, and the only place this object allocates. */
        cueMixdown.prepare (info.sampleRate, info.blockSizeSamples);
    }

    void MixdownPlugin::deinitialise()
    {
    }

    //==============================================================================
    void MixdownPlugin::applyToBuffer (const te::PluginRenderContext& context)
    {
        /*  Go.dot's code, running inside Tracktion's block (PRD 4.2): counted
            as ours, so an allocation here is a defect and not a dependency's. */
        const rt::ScopedRealtimeCheck goDotsOwnPlugin { rt::Region::ours };

        if (context.destBuffer == nullptr || context.bufferNumSamples <= 0)
            return;

        auto& destination = *context.destBuffer;
        const auto usable = std::min (destination.getNumChannels(), CueMixdown::maxInputs);

        if (usable > widest.load (std::memory_order_relaxed))
            widest.store (usable, std::memory_order_relaxed);

        //  Off: the buffer is not looked at.
        if (! cueMixdown.isOn() || usable <= 0)
        {
            cueMixdown.process (nullptr, 0, 0);
            return;
        }

        for (int channel = 0; channel < usable; ++channel)
            pointers[static_cast<std::size_t> (channel)]
                = destination.getWritePointer (channel, context.bufferStartSample);

        cueMixdown.process (pointers.data(), usable, context.bufferNumSamples);
    }
}

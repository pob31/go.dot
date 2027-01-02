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

#include <wfg/engine/plugin/ProxyLane.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace wfg::plugin
{
    namespace
    {
        /*  THE BOUNDED SPIN (§17.6). No condition variable, no semaphore, no
            sleep: those enter the kernel and PRD §4.2 forbids that on the
            audio thread. True once the child has answered `seq`; false when
            `end` has passed and it has not. The clock is read once in
            sixty-four turns. */
        bool answeredInTime (const region::Lane& lane, std::uint64_t seq,
                             std::chrono::steady_clock::time_point end) noexcept
        {
            for (int turns = 0; lane.responseSeq.load (std::memory_order_acquire) < seq;)
            {
                if (++turns >= 64)
                {
                    turns = 0;

                    if (std::chrono::steady_clock::now() > end)
                        return false;
                }
            }

            return true;
        }

        /** Every sample of the first `channels` channels a hundred decibels down or more. */
        bool isSilence (const float* const* channelData, int channels, int numSamples) noexcept
        {
            for (int channel = 0; channel < channels; ++channel)
            {
                const auto* samples = channelData[channel];

                for (int n = 0; n < numSamples; ++n)
                    if (samples[n] > ProxyLane::restThreshold || samples[n] < -ProxyLane::restThreshold)
                        return false;
            }

            return true;
        }

        /** A reset the child was asked for and has not said it made. */
        bool resetIsOwed (const region::Lane& lane) noexcept
        {
            return lane.resetDoneSeq.load (std::memory_order_acquire) != lane.resetSeq.load (std::memory_order_acquire);
        }
    }

    ProxyLane::ProxyLane()
    {
        for (auto& value : shadow)
            value.store (region::useBaseline, std::memory_order_relaxed);
    }

    //==============================================================================
    void ProxyLane::bind (region::Header* headerToUse, region::Lane* laneToUse, float* audioToUse,
                          int channels, int maxSamples) noexcept
    {
        if (laneToUse == nullptr || audioToUse == nullptr || channels <= 0 || maxSamples <= 0)
            return;

        header = headerToUse;
        audio = audioToUse;
        keyArea = audioToUse + static_cast<std::size_t> (channels) * static_cast<std::size_t> (maxSamples);
        regionChannels = channels;
        regionMaxSamples = maxSamples;

        /*  ITS QUEUE (namespace draft §149), as the region was made: none,
            and this lane can only wait. Nothing of an earlier child's is
            still out, and it is as late as the build resolved. */
        queueSlots = headerToUse != nullptr ? static_cast<int> (headerToUse->queueSlots.load (std::memory_order_relaxed)) : 0;
        emptyQueue();
        queueNumber = laneToUse->queueSeq.load (std::memory_order_relaxed);
        lateNow.store (lateBase.load (std::memory_order_relaxed), std::memory_order_relaxed);

        //  Whether its cue has a key (§141), for the child that lays the instance out.
        laneToUse->keyWanted.store (static_cast<std::uint32_t> (keyed.load (std::memory_order_relaxed)),
                                    std::memory_order_relaxed);

        //  What ten seconds is here (BHF); a region that names no rate is taken at 48 kHz.
        const auto rate = headerToUse != nullptr ? headerToUse->sampleRate.load (std::memory_order_relaxed) : 0u;
        restAfterSamples = static_cast<std::int64_t> (restAfterSeconds * static_cast<double> (rate > 0 ? rate : 48000u));

        /*  The shadow first, then the pointer with release, then the shadow
            once more: a store that landed between the first copy and the
            publish went only to the shadow, and the second copy carries it
            across; one that lands after the publish is written to the region
            by its own thread as well. Either way the child sees it. */
        for (int i = 0; i < region::maxParams; ++i)
            laneToUse->params[i].store (shadow[i].load (std::memory_order_relaxed), std::memory_order_relaxed);

        lane.store (laneToUse, std::memory_order_release);

        for (int i = 0; i < region::maxParams; ++i)
            laneToUse->params[i].store (shadow[i].load (std::memory_order_relaxed), std::memory_order_relaxed);

        laneToUse->paramRevision.fetch_add (1, std::memory_order_release);
    }

    void ProxyLane::unbind() noexcept
    {
        lane.store (nullptr, std::memory_order_release);
        resetOwed = false;
        header = nullptr;
        audio = nullptr;
        keyArea = nullptr;
        regionChannels = 0;
        regionMaxSamples = 0;
        queueSlots = 0;
    }

    bool ProxyLane::isBound() const noexcept
    {
        return lane.load (std::memory_order_acquire) != nullptr;
    }

    region::TapView ProxyLane::askTap() noexcept
    {
        auto* bound = lane.load (std::memory_order_acquire);

        if (bound == nullptr)
            return {};

        bound->tapPulse.fetch_add (1, std::memory_order_relaxed);
        return { bound, region::tapOf (bound, regionChannels, regionMaxSamples) };
    }

    void ProxyLane::setDeadlineMicroseconds (std::int64_t microseconds) noexcept
    {
        //  Fixed: the floor is the cap, so no callback's end comes before it.
        setAllowance (microseconds, microseconds);
    }

    void ProxyLane::setAllowance (std::int64_t capMicroseconds, std::int64_t floorMicroseconds) noexcept
    {
        const auto cap = std::max<std::int64_t> (1, capMicroseconds);
        deadlineUs.store (cap, std::memory_order_relaxed);
        floorUs.store (std::clamp<std::int64_t> (floorMicroseconds, 1, cap), std::memory_order_relaxed);
    }

    std::int64_t ProxyLane::floorMicroseconds() const noexcept
    {
        return floorUs.load (std::memory_order_relaxed);
    }

    std::int64_t ProxyLane::deadlineMicroseconds() const noexcept
    {
        return deadlineUs.load (std::memory_order_relaxed);
    }

    //==============================================================================
    void ProxyLane::setEnabled (bool shouldBeEnabled) noexcept
    {
        /*  SWITCHED IN, IT STARTS FROM SILENCE (2026-09-28). An insert out of
            the chain is not called, so whatever it last held - the tail of the
            last cue that went through it on this voice, a delay line frozen
            the moment it was switched out - would otherwise be the first thing
            heard. The reset is asked for before the switch lands, so the first
            block the child is called for already comes after it. */
        if (shouldBeEnabled && enabled.load (std::memory_order_relaxed) == 0)
            dryWhileReset.store (askReset(), std::memory_order_relaxed);

        /*  With release, and read with acquire by the audio thread: a block
            that sees the switch sees the reset asked for before it, and waits
            for it (namespace draft §139, BHC). */
        enabled.store (shouldBeEnabled ? 1 : 0, std::memory_order_release);
    }

    void ProxyLane::setKeyed (bool shouldBeKeyed) noexcept
    {
        const auto now = shouldBeKeyed ? 1 : 0;

        if (keyed.exchange (now, std::memory_order_relaxed) == now)
            return;

        /*  Stored before the reset is asked, with release by the ask: the
            child reads it once it sees the count move. A lane not switched in
            is laid out at the reset its switch-in asks; one switched in now -
            a key picked under a sounding cue (BHS) - passes as it was while
            the instance is laid out again. */
        if (auto* bound = lane.load (std::memory_order_acquire))
        {
            bound->keyWanted.store (static_cast<std::uint32_t> (now), std::memory_order_relaxed);

            if (enabled.load (std::memory_order_relaxed) != 0)
                dryWhileReset.store (askReset(), std::memory_order_relaxed);
        }
    }

    bool ProxyLane::isKeyed() const noexcept
    {
        return keyed.load (std::memory_order_relaxed) != 0;
    }

    int ProxyLane::keyOffered() const noexcept
    {
        return header != nullptr ? static_cast<int> (header->keyInputs.load (std::memory_order_relaxed)) : 0;
    }

    int ProxyLane::keyHeld() const noexcept
    {
        auto* bound = lane.load (std::memory_order_acquire);
        return bound != nullptr ? static_cast<int> (bound->keyHeld.load (std::memory_order_acquire)) : 0;
    }

    bool ProxyLane::isEnabled() const noexcept
    {
        return enabled.load (std::memory_order_relaxed) != 0;
    }

    void ProxyLane::setCallEnabled (bool shouldBeCalled) noexcept
    {
        /*  Release: a lane given back to the call has the state it is to be
            given back counted already, and the audio thread reads this first. */
        callEnabled.store (shouldBeCalled ? 1 : 0, std::memory_order_release);
    }

    bool ProxyLane::isCallEnabled() const noexcept
    {
        return callEnabled.load (std::memory_order_relaxed) != 0;
    }

    void ProxyLane::setParameter (int index, float normalised) noexcept
    {
        if (index < 0 || index >= region::maxParams)
            return;

        const auto value = normalised < 0.0f ? region::useBaseline : std::min (1.0f, normalised);
        shadow[index].store (value, std::memory_order_relaxed);

        if (auto* bound = lane.load (std::memory_order_acquire))
        {
            bound->params[index].store (value, std::memory_order_relaxed);
            bound->paramRevision.fetch_add (1, std::memory_order_release);
        }
    }

    float ProxyLane::parameter (int index) const noexcept
    {
        if (index < 0 || index >= region::maxParams)
            return region::useBaseline;

        return shadow[index].load (std::memory_order_relaxed);
    }

    void ProxyLane::setValues (const std::vector<std::pair<int, float>>& values) noexcept
    {
        for (auto& value : shadow)
            value.store (region::useBaseline, std::memory_order_relaxed);

        for (const auto& [index, normalised] : values)
            if (index >= 0 && index < region::maxParams)
                shadow[index].store (normalised < 0.0f ? region::useBaseline : std::min (1.0f, normalised),
                                     std::memory_order_relaxed);

        if (auto* bound = lane.load (std::memory_order_acquire))
        {
            for (int i = 0; i < region::maxParams; ++i)
                bound->params[i].store (shadow[i].load (std::memory_order_relaxed), std::memory_order_relaxed);

            bound->paramRevision.fetch_add (1, std::memory_order_release);
        }
    }

    void ProxyLane::requestReset() noexcept
    {
        askReset();
    }

    std::uint32_t ProxyLane::askReset() noexcept
    {
        std::uint32_t asked = 0;

        if (auto* bound = lane.load (std::memory_order_acquire))
            asked = bound->resetSeq.fetch_add (1, std::memory_order_release) + 1u;

        //  And the fades start over: nothing of the last cue's is faded from.
        clearRequests.fetch_add (1, std::memory_order_relaxed);
        return asked;
    }

    bool ProxyLane::resetOverdue (std::uint32_t nowMs) noexcept
    {
        auto* bound = lane.load (std::memory_order_acquire);

        if (bound == nullptr || ! resetIsOwed (*bound))
        {
            resetOwed = false;
            return false;
        }

        /*  Timed from the poll that first saw one owed, and not started over
            by another asked meanwhile: a child that makes none of them is
            stuck however often it is asked. */
        if (! resetOwed)
        {
            resetOwed = true;
            resetOwedSince = nowMs;
            return false;
        }

        return nowMs - resetOwedSince > stateLoadLimitMs;
    }

    //==============================================================================
    void ProxyLane::wantState (const std::string& path)
    {
        wantedStatePath = path;
        pathStateSeq = wantedStateSeq.fetch_add (1, std::memory_order_acq_rel) + 1;
    }

    void ProxyLane::expectState() noexcept
    {
        wantedStateSeq.fetch_add (1, std::memory_order_acq_rel);
    }

    bool ProxyLane::stateSettled() const noexcept
    {
        auto* bound = lane.load (std::memory_order_acquire);

        if (enabled.load (std::memory_order_relaxed) == 0
             || callEnabled.load (std::memory_order_relaxed) == 0
             || bound == nullptr)
            return true;

        /*  A RESET STILL TO BE MADE is waited for as a state is (namespace
            draft §139, BHC): the lane is silent until it is, and a cue
            launched through it meanwhile would lose its first moments. */
        if (resetIsOwed (*bound))
            return false;

        return settledStateSeq.load (std::memory_order_acquire) >= wantedStateSeq.load (std::memory_order_acquire);
    }

    ProxyLane::StateNews ProxyLane::serviceState (std::uint32_t nowMs)
    {
        StateNews news;
        auto* bound = lane.load (std::memory_order_acquire);

        if (bound == nullptr)
            return news;

        if (stateInFlight)
        {
            if (bound->stateDoneSeq.load (std::memory_order_acquire) < flightStateSeq)
            {
                news.late = nowMs - flightSentAt > stateLoadLimitMs;
                return news;
            }

            /*  ANSWERED. A load that failed left the instance on the preset's
                own state, so that is what the lane holds - and it is not
                tried again until the next arm asks. */
            news.arrived = true;
            news.failed = bound->stateFailed.load (std::memory_order_relaxed) != 0;
            news.loadMs = static_cast<double> (bound->stateLoadMicros.load (std::memory_order_relaxed)) / 1000.0;
            news.latencySamples = static_cast<int> (bound->latencySamples.load (std::memory_order_relaxed));

            if (news.failed)
            {
                bound->stateProblem[region::problemChars - 1] = 0;
                news.problem = bound->stateProblem;
            }

            heldStatePath = news.failed ? std::string() : flightStatePath;
            stateInFlight = false;
            settledStateSeq.store (flightStateSeq, std::memory_order_release);
            return news;
        }

        const auto wanted = wantedStateSeq.load (std::memory_order_acquire);

        if (wanted <= settledStateSeq.load (std::memory_order_relaxed))
            return news;

        /*  A STATE ANNOUNCED AND NOT YET NAMED: the tick thread counted it,
            and its path is still on the way from the message thread's queue.
            Neither settled nor sent until it arrives, so no launch slips
            through on the path before it. */
        if (wanted != pathStateSeq)
            return news;

        //  HELD ALREADY: nothing to load, and the arm need not wait.
        if (wantedStatePath == heldStatePath)
        {
            settledStateSeq.store (wanted, std::memory_order_release);
            return news;
        }

        std::memset (bound->statePath, 0, sizeof (bound->statePath));
        std::snprintf (bound->statePath, sizeof (bound->statePath), "%s", wantedStatePath.c_str());

        flightStatePath = wantedStatePath;
        flightStateSeq = wanted;
        flightSentAt = nowMs;
        stateInFlight = true;
        bound->stateRequestSeq.store (wanted, std::memory_order_release);
        return news;
    }

    void ProxyLane::forgetState()
    {
        /*  WHAT THE NEW CHILD IS TO BE GIVEN BACK (CU): the state this lane
            held when its child went down. Not when one was loading - that may
            be what took the child down, and the cue it was for plays on the
            preset's own - and not when a newer one is still to be sent: that
            goes to the new child as it would have gone to the old. */
        const auto pending = stateInFlight
                               || settledStateSeq.load (std::memory_order_acquire)
                                    < wantedStateSeq.load (std::memory_order_acquire);
        restoreStatePath = pending ? std::string() : heldStatePath;

        //  And a reset the last child owed is not the new one's to be late for.
        resetOwed = false;

        if (stateInFlight)
        {
            stateInFlight = false;
            settledStateSeq.store (flightStateSeq, std::memory_order_release);
        }

        heldStatePath.clear();

        //  And what it was sent and never gave back is nobody's (audit 2026-12-26, B112).
        childrenLost.fetch_add (1, std::memory_order_release);

        if (auto* bound = lane.load (std::memory_order_acquire))
            bound->stateDoneSeq.store (bound->stateRequestSeq.load (std::memory_order_acquire),
                                       std::memory_order_release);
    }

    void ProxyLane::restoreState()
    {
        /*  Unless something was asked for since - an arm on the voice while
            the plugin was down: the last word on what a lane holds is the last
            one said. The preset's own state is what a new child holds already,
            so an empty path asks for nothing. */
        const auto newer = settledStateSeq.load (std::memory_order_acquire)
                             < wantedStateSeq.load (std::memory_order_acquire);

        if (! restoreStatePath.empty() && ! newer)
            wantState (restoreStatePath);

        restoreStatePath.clear();
    }

    //==============================================================================
    void ProxyLane::setShape (int feed, int back) noexcept
    {
        shapeFeed.store (feed, std::memory_order_relaxed);
        shapeBack.store (back, std::memory_order_relaxed);
    }

    void ProxyLane::silenceFrom (float* const* channelData, int channels, int from, int numSamples) noexcept
    {
        /*  DOWN TO SILENCE OVER A MILLISECOND (CV), from where the last answer
            left each channel, then nothing: a dip and not a click, and never
            the dry block the caller's buffer still holds. Already silent, it is
            silence throughout. Every channel the plugin would have given back
            is silenced, a widening insert's added side with the rest. */
        const auto fade = std::min (numSamples - from, fadeSamples);

        for (int channel = 0; channel < channels; ++channel)
        {
            auto* out = channelData[channel] + from;
            const auto kept = channel < maxFadedChannels;
            const auto index = static_cast<std::size_t> (kept ? channel : 0);
            const auto startAt = silenced || ! kept ? 0.0f : lastSample[index];

            for (int n = 0; n < fade; ++n)
                out[n] = startAt * (1.0f - static_cast<float> (n + 1) / static_cast<float> (fade));

            std::fill (out + fade, out + (numSamples - from), 0.0f);

            if (kept)
                lastSample[index] = 0.0f;
        }

        silenced = true;
    }

    void ProxyLane::process (float* const* channelData, int numChannels, int numSamples) noexcept
    {
        process (channelData, numChannels, numSamples, nullptr, 0, nullptr, 0);
    }

    void ProxyLane::process (float* const* channelData, int numChannels, int numSamples,
                             const BlockClock* clock, std::int64_t blockStart) noexcept
    {
        process (channelData, numChannels, numSamples, clock, blockStart, nullptr, 0);
    }

    void ProxyLane::publishClock (const cue::BeatClockState& state) noexcept
    {
        if (header == nullptr)
            return;

        /*  A SEQLOCK IN THE HEADER (BEI): odd while these are written, even once
            they hold; the child reads again on an odd count or one that moved. */
        const auto odd = header->gridSeq.load (std::memory_order_relaxed) + 1u;
        header->gridSeq.store (odd, std::memory_order_release);

        //  The fence `AudioHost::setBeatClock` has, for its reason (audit 2026-12-24, A3).
        std::atomic_thread_fence (std::memory_order_release);

        //  Its sign kept: below nought on a backup started after the bars began (audit 2027-01-02, C23).
        header->gridAnchorSample.store (static_cast<std::uint64_t> (state.anchorSample), std::memory_order_relaxed);
        header->gridAnchorBeat.store (state.clock.anchorBeat, std::memory_order_relaxed);
        header->gridBpmFrom.store (state.clock.bpmFrom, std::memory_order_relaxed);
        header->gridBpmTo.store (state.clock.bpmTo, std::memory_order_relaxed);
        header->gridRampStart.store (state.clock.rampStart, std::memory_order_relaxed);
        header->gridRampLength.store (state.clock.rampLength, std::memory_order_relaxed);
        header->gridShape.store (state.clock.shape, std::memory_order_relaxed);
        header->gridBeatsPerBar.store (static_cast<std::uint32_t> (std::max (1, state.clock.beatsPerBar)),
                                       std::memory_order_relaxed);
        header->gridPlaying.store (state.playing ? 1u : 0u, std::memory_order_relaxed);
        header->gridSeq.store (odd + 1u, std::memory_order_release);
    }

    void ProxyLane::process (float* const* channelData, int numChannels, int numSamples,
                             const BlockClock* clock, std::int64_t blockStart,
                             const float* const* key, int keyChannels) noexcept
    {
        if (enabled.load (std::memory_order_acquire) == 0 || channelData == nullptr || numSamples <= 0)
            return;

        /*  THE CUE'S WIDTH HERE (setShape): what is sent, and what is taken
            back - never more than the voice or the region carries. Nought
            sent is an insert this cue passes dry, whole: a configuration, said
            on the insert, and not a failure. */
        const auto feedSaid = shapeFeed.load (std::memory_order_relaxed);
        const auto backSaid = shapeBack.load (std::memory_order_relaxed);

        if (feedSaid == 0)
            return;

        //  A NEW CUE ON THE VOICE: nothing of the last one's to fade from - and awake, not yet heard (BHF).
        if (const auto asked = clearRequests.load (std::memory_order_relaxed); asked != clearsSeen)
        {
            clearsSeen = asked;
            lastSample.fill (0.0f);
            silenced = false;
            quietSamples = 0;
            heardSinceReset = false;
            resting.store (0, std::memory_order_relaxed);
        }

        auto* bound = lane.load (std::memory_order_acquire);

        /*  A PLUGIN THIS MACHINE DOES NOT HAVE is never bound: the cue has it
            switched in and nothing can play it as the cue says, so the voice
            is silent (CU) - all of it, the plugin's shape being unknown. */
        if (bound == nullptr)
        {
            silenceFrom (channelData, numChannels, 0, numSamples);
            return;
        }

        /*  A CUE WIDER THAN THE LANE CARRIES PASSES DRY, WHOLE (namespace
            draft 156, BMQ): a voice built wider than the plugin places, for a
            file sent to the matrix. Its first channels through the plugin
            and the rest beside it would be half a cue wet. */
        if (feedSaid > regionChannels)
            return;

        const auto width = std::min (numChannels, regionChannels);
        const auto channels = feedSaid > 0 ? std::min (feedSaid, width) : width;
        const auto back = backSaid > 0 ? std::max (channels, std::min (backSaid, width)) : channels;

        if (channels <= 0)
            return;

        /*  FAILED, OR STILL TAKING A WHOLE STATE (CU): not called, and silent
            until the plugin holds the cue's state again - after a relaunch,
            the state it held when it went down. The host's switch is read
            first, with acquire: a lane given back to the call has that state
            counted already, so no block slips through on the preset's own. */
        if (callEnabled.load (std::memory_order_acquire) == 0
             || settledStateSeq.load (std::memory_order_acquire) < wantedStateSeq.load (std::memory_order_acquire))
        {
            silenceFrom (channelData, back, 0, numSamples);
            return;
        }

        /*  ANOTHER CHILD THAN THE LAST BLOCK WAS SENT TO (audit 2026-12-26, B112).
            What the cue sent the one that went down still lies in the shared
            memory untouched, and the new one marks it all answered as it comes
            up: played, it was up to eight buffers of the cue's dry sound from
            before the failure, at full level, where a failed insert is silent. */
        if (const auto lost = childrenLost.load (std::memory_order_acquire); lost != childrenLostSeen)
        {
            childrenLostSeen = lost;
            emptyQueue();
            primeDry = false;
            lateNow.store (lateBase.load (std::memory_order_relaxed), std::memory_order_relaxed);
        }

        /*  BEING RESET (namespace draft §139, BHC): the same. A reset is not
            a block's work - a VST3's is a whole deactivation, milliseconds of
            it - so the child makes it apart from its answering and says when
            it has; asked to answer a block through it, every cue's first
            blocks were late, and eight of them failed the plugin. */
        const auto resetAsked = bound->resetSeq.load (std::memory_order_acquire);

        if (bound->resetDoneSeq.load (std::memory_order_acquire) != resetAsked)
        {
            /*  SWITCHED IN UNDER A SOUNDING CUE, and this the reset the switch
                asked for: the block as it was while the insert was out, a
                moment longer - a step from dry to wet when the plugin is
                ready, where silence would be a hole at every audition. Any
                other reset finds the insert in, and is never the dry block. */
            if (dryWhileReset.load (std::memory_order_relaxed) == resetAsked)
            {
                passedDryFor = resetAsked;
                return;
            }

            silenceFrom (channelData, back, 0, numSamples);
            return;
        }

        /*  AT REST (namespace draft §139, BHF): the cue this lane played is
            over and its tail rang out ten seconds ago, so silence in is
            silence out and nobody is asked. Sound arriving wakes it, and is
            played through it in this very block. */
        /*  THE KEY (namespace draft §141): as many channels as the region
            carries, and only to a lane whose plugin was asked for its
            sidechain - an unkeyed one is sent none, and pays nothing. */
        const auto keyCount = key != nullptr && keyed.load (std::memory_order_relaxed) != 0
                                ? std::clamp (keyChannels, 0, region::keyChannelsMax) : 0;
        const auto silentIn = isSilence (channelData, channels, numSamples)
                                && (keyCount == 0 || isSilence (key, keyCount, numSamples));

        if (silentIn && heardSinceReset && quietSamples >= restAfterSamples)
        {
            for (int channel = 0; channel < back; ++channel)
                std::fill_n (channelData[channel], numSamples, 0.0f);

            if (resting.load (std::memory_order_relaxed) == 0)
                resting.store (1, std::memory_order_relaxed);

            //  And at rest it is as late as the build resolved, no more (§149, BKD); what was out is nobody's.
            emptyQueue();
            lateNow.store (lateBase.load (std::memory_order_relaxed), std::memory_order_relaxed);
            return;
        }

        if (! silentIn)
            heardSinceReset = true;

        if (resting.load (std::memory_order_relaxed) != 0)
            resting.store (0, std::memory_order_relaxed);

        /*  HOW LONG THIS BLOCK MAY WAIT. To the callback's end (namespace
            draft §149, BJY), and never less than the floor, which is what
            every lane had before there was an allowance. Until §149 a lane
            had a share of its own as well (§139, BHB: three tenths of the
            block period, from when it began), so that one slow plugin could
            not take the others' time; a plugin that is late is now played
            later, where it costs the callback no waiting, and the share only
            made a lone plugin late sooner. It still says which a late block
            was: a lane that began with less than that share left was
            `starved` - other plugins used the time, and this one is not
            failed for it. Where nobody said when the callback ends - a test
            driving blocks by hand - or the limit was fixed by hand, the
            lane's own limit is all there is, as before. */
        const auto started = std::chrono::steady_clock::now();
        const auto capUs = deadlineUs.load (std::memory_order_relaxed);
        const auto leastUs = floorUs.load (std::memory_order_relaxed);
        auto end = started + std::chrono::microseconds (capUs);
        auto cutShort = false;

        if (clock != nullptr && clock->budgetEndNanos > 0)
        {
            const auto least = started + std::chrono::microseconds (leastUs);
            const auto byCallback = std::max (least, std::chrono::steady_clock::time_point (
                                                         std::chrono::duration_cast<std::chrono::steady_clock::duration> (
                                                             std::chrono::nanoseconds (clock->budgetEndNanos))));

            cutShort = byCallback < end;

            if (cutShort || leastUs < capUs)
                end = byCallback;
        }

        const auto late = [this, cutShort]
        {
            if (cutShort)
            {
                starvedCount.fetch_add (1, std::memory_order_relaxed);
                return;
            }

            missCount.fetch_add (1, std::memory_order_relaxed);
            consecutive.fetch_add (1, std::memory_order_relaxed);
        };

        //  THE CLOCK, when it moved since the header last had it (BEI).
        if (clock != nullptr && clock->seq != clockSeqSent)
        {
            publishClock (clock->state);
            clockSeqSent = clock->seq;
        }

        /*  PLAYED LATER (namespace draft §149). A reset made since the queue
            was last filled empties it (BKC) and gives back what the lane had
            been given (BKD); what the build resolved is taken when it is
            more, or when nothing is out. Then, later than nought: sent and
            not waited for, and what was answered that long ago played. */
        if (queueSlots > 0)
        {
            if (queueReset != resetAsked)
            {
                emptyQueue();
                queueReset = resetAsked;
                lateNow.store (lateBase.load (std::memory_order_relaxed), std::memory_order_relaxed);
                /*  The first silence of a lane played later passes as it
                    came only where this reset's blocks did - an insert
                    switched in under a sounding cue (BHC), a step and no
                    hole. A cue's own start is silence: never the dry block
                    where a plugin's sound is due (CV). */
                primeDry = passedDryFor == resetAsked;
            }

            if (const auto set = lateSet.load (std::memory_order_acquire); set != lateSetSeen)
            {
                lateSetSeen = set;

                if (const auto base = lateBase.load (std::memory_order_relaxed);
                    base > lateNow.load (std::memory_order_relaxed) || sentCount == 0)
                    lateNow.store (base, std::memory_order_relaxed);
            }

            if (lateNow.load (std::memory_order_relaxed) > 0)
            {
                processLater (bound, channelData, channels, back, numSamples, blockStart, key, keyCount, silentIn);
                return;
            }
        }

        /*  AN ANSWER STILL OWED (BHC). The child answers in the audio it was
            sent, so a request it was late for leaves that audio its own until
            it answers: written over now, the plugin would be given its own
            output with this block's input on top of it. Waited for inside
            this block's limit and thrown away - it answers a block long gone
            - and if it does not come this block is late too, nothing sent. */
        if (const auto owed = bound->requestSeq.load (std::memory_order_relaxed);
            ! answeredInTime (*bound, owed, end))
        {
            late();
            silenceFrom (channelData, back, 0, numSamples);
            return;
        }

        /*  A BLOCK LONGER THAN THE REGION CARRIES is sent in pieces under the
            one deadline (2026-09-26), where it used to be cut short with its
            tail left dry. The pieces follow one another, so the plugin hears
            the block in order. */
        for (int offset = 0; offset < numSamples;)
        {
            const auto samples = std::min (numSamples - offset, regionMaxSamples);

            for (int channel = 0; channel < channels; ++channel)
                std::copy_n (channelData[channel] + offset, samples, audio + channel * regionMaxSamples);

            for (int channel = 0; channel < keyCount; ++channel)
                std::copy_n (key[channel] + offset, samples, keyArea + channel * regionMaxSamples);

            bound->keyChannels.store (static_cast<std::uint32_t> (keyCount), std::memory_order_relaxed);
            bound->numChannels.store (static_cast<std::uint32_t> (channels), std::memory_order_relaxed);
            bound->numSamples.store (static_cast<std::uint32_t> (samples), std::memory_order_relaxed);
            bound->blockStartSample.store (static_cast<std::uint64_t> (std::max<std::int64_t> (0, blockStart + offset)),
                                           std::memory_order_relaxed);

            /*  WHEN IT WAS ASKED (namespace draft §148), for the child to measure
                its own wait against: the steady clock, read as the waits below
                read it - no call into the system. */
            bound->requestNanos.store (region::steadyNanos(), std::memory_order_relaxed);

            const auto seq = bound->requestSeq.load (std::memory_order_relaxed) + 1;
            bound->requestSeq.store (seq, std::memory_order_release);
            blockCount.fetch_add (1, std::memory_order_relaxed);

            if (! answeredInTime (*bound, seq, end))
            {
                /*  LATE: the rest of the block silent over the quick fade (CV),
                    never the dry block still in the caller's buffer - on a
                    wet-only reverb that is the original signal, loud and out of
                    place. Counted for the host, which fails a plugin eight
                    blocks late in a row - or as starved, when it was the
                    callback's end and not the lane's own cap that cut it. */
                late();
                silenceFrom (channelData, back, offset, numSamples);

                /*  GIVEN MORE AT ONCE (namespace draft §149, BJV): this block
                    is waited for one more buffer instead of thrown away. The
                    request stands on the lane; from the next block on the
                    lane sends through its queue and plays this answer first,
                    then everything after it in order. Only a block sent
                    whole: one in pieces has no single answer to keep. */
                if (offset == 0 && samples == numSamples && queueSlots > 0
                      && lateGrows.load (std::memory_order_relaxed) != 0)
                {
                    emptyQueue();
                    pushSent (Sent::Kind::waited, seq, numSamples);
                    queueReset = resetAsked;
                    lateNow.store (numSamples, std::memory_order_relaxed);
                    movedCount.fetch_add (1, std::memory_order_relaxed);
                }

                return;
            }

            /*  A RESET ASKED FOR WHILE THIS BLOCK WAS OUT (BHC): the child
                parks a lane to reset it and answers what it is asked
                meanwhile with the audio as it came, so this answer may be the
                dry block - and the cue it belonged to is being cleared out
                anyway. Silent from here, neither late nor answered. */
            if (bound->resetSeq.load (std::memory_order_acquire) != resetAsked)
            {
                silenceFrom (channelData, back, offset, numSamples);
                return;
            }

            /*  ANSWERED, and taken in place - the first answer after silence
                rising over the same quick fade, so a return is no click either. */
            const auto rise = silenced ? std::min (samples, fadeSamples) : 0;

            for (int channel = 0; channel < back; ++channel)
            {
                auto* out = channelData[channel] + offset;
                std::copy_n (audio + channel * regionMaxSamples, samples, out);

                for (int n = 0; n < rise; ++n)
                    out[n] *= static_cast<float> (n + 1) / static_cast<float> (rise);

                if (channel < maxFadedChannels)
                    lastSample[static_cast<std::size_t> (channel)] = out[samples - 1];
            }

            silenced = false;
            offset += samples;
        }

        answeredCount.fetch_add (1, std::memory_order_relaxed);
        consecutive.store (0, std::memory_order_relaxed);

        //  Silence in, and silence back: so much nearer its rest (BHF). Anything else, and the count begins again.
        quietSamples = silentIn && isSilence (channelData, back, numSamples) ? quietSamples + numSamples : 0;
    }

    bool ProxyLane::isResting() const noexcept
    {
        return resting.load (std::memory_order_relaxed) != 0;
    }

    //==============================================================================
    //  PLAYED LATER (namespace draft §149).
    void ProxyLane::setLate (int samples, bool mayBeGivenMore) noexcept
    {
        const auto base = std::max (0, samples);
        lateBase.store (base, std::memory_order_relaxed);
        lateGrows.store (mayBeGivenMore ? 1 : 0, std::memory_order_relaxed);

        /*  More than it is: said at once, for whoever reads the delay before
            the next block. Less is the audio thread's to take, when nothing
            is out (BKD). A block that grows the lane at this very moment may
            have its step written over - it will find its answer missing
            again and take it again. */
        if (base > lateNow.load (std::memory_order_relaxed))
            lateNow.store (base, std::memory_order_relaxed);

        lateSet.fetch_add (1, std::memory_order_release);
    }

    int ProxyLane::lateSamples() const noexcept
    {
        return queueSlots > 0 ? lateNow.load (std::memory_order_relaxed) : 0;
    }

    std::uint32_t ProxyLane::movedLater() const noexcept
    {
        return movedCount.load (std::memory_order_relaxed);
    }

    void ProxyLane::emptyQueue() noexcept
    {
        sentHead = 0;
        sentCount = 0;
        headPlayed = 0;
        outstanding = 0;
    }

    void ProxyLane::pushSent (Sent::Kind kind, std::uint64_t number, int samples) noexcept
    {
        if (sentCount >= sentRoom)
            return;     // never: the queue's own room is less than this

        sent[static_cast<std::size_t> ((sentHead + sentCount) % sentRoom)] = { kind, number, samples };
        ++sentCount;
        outstanding += samples;
    }

    void ProxyLane::playedOfHead (int samples) noexcept
    {
        headPlayed += samples;
        outstanding -= samples;

        if (sentCount > 0 && headPlayed >= sent[static_cast<std::size_t> (sentHead)].samples)
        {
            sentHead = (sentHead + 1) % sentRoom;
            --sentCount;
            headPlayed = 0;
        }
    }

    bool ProxyLane::answeredYet (const region::Lane& bound, const Sent& entry) const noexcept
    {
        switch (entry.kind)
        {
            case Sent::Kind::queued:    return bound.queueDone.load (std::memory_order_acquire) >= entry.number;
            case Sent::Kind::waited:    return bound.responseSeq.load (std::memory_order_acquire) >= entry.number;
            case Sent::Kind::hole:      break;
        }

        return true;
    }

    const float* ProxyLane::audioOfSent (region::Lane* bound, const Sent& entry) const noexcept
    {
        switch (entry.kind)
        {
            case Sent::Kind::queued:
                return region::audioOf (region::slotAt (bound, regionChannels, regionMaxSamples,
                                                        static_cast<int> (entry.number % static_cast<std::uint64_t> (queueSlots))));
            case Sent::Kind::waited:    return audio;
            case Sent::Kind::hole:      break;
        }

        return nullptr;
    }

    /*  ONE PIECE INTO THE QUEUE, and not waited for. False when there is no
        slot to put it in: the request that last lay in the slot is not yet
        answered, or not yet played - a child that has fallen as far behind
        as the queue is long. */
    bool ProxyLane::sendLater (region::Lane* bound, float* const* channelData, int channels, int offset, int samples,
                               std::int64_t blockStart, const float* const* key, int keyCount) noexcept
    {
        const auto number = queueNumber + 1;
        auto queuedOut = 0;

        for (int i = 0; i < sentCount; ++i)
            if (sent[static_cast<std::size_t> ((sentHead + i) % sentRoom)].kind == Sent::Kind::queued)
                ++queuedOut;

        if (queuedOut >= queueSlots || sentCount >= sentRoom
              || bound->queueDone.load (std::memory_order_acquire) + static_cast<std::uint64_t> (queueSlots) < number)
            return false;

        auto* slot = region::slotAt (bound, regionChannels, regionMaxSamples,
                                     static_cast<int> (number % static_cast<std::uint64_t> (queueSlots)));
        auto* into = region::audioOf (slot);

        for (int channel = 0; channel < channels; ++channel)
            std::copy_n (channelData[channel] + offset, samples, into + channel * regionMaxSamples);

        auto* keyInto = region::keyOf (slot, regionChannels, regionMaxSamples);

        for (int channel = 0; channel < keyCount; ++channel)
            std::copy_n (key[channel] + offset, samples, keyInto + channel * regionMaxSamples);

        slot->keyChannels.store (static_cast<std::uint32_t> (keyCount), std::memory_order_relaxed);
        slot->numChannels.store (static_cast<std::uint32_t> (channels), std::memory_order_relaxed);
        slot->numSamples.store (static_cast<std::uint32_t> (samples), std::memory_order_relaxed);
        slot->blockStartSample.store (static_cast<std::uint64_t> (std::max<std::int64_t> (0, blockStart + offset)),
                                      std::memory_order_relaxed);
        slot->requestNanos.store (region::steadyNanos(), std::memory_order_relaxed);
        bound->queueSeq.store (number, std::memory_order_release);

        queueNumber = number;
        blockCount.fetch_add (1, std::memory_order_relaxed);
        pushSent (Sent::Kind::queued, number, samples);
        return true;
    }

    void ProxyLane::processLater (region::Lane* bound, float* const* channelData, int channels, int back, int numSamples,
                                  std::int64_t blockStart, const float* const* key, int keyCount, bool silentIn) noexcept
    {
        const auto late = lateNow.load (std::memory_order_relaxed);

        /*  FURTHER BEHIND THAN IT IS LATE - blocks went by silent while it
            was as late as a lane goes: what is oldest and answered is let go
            of, until the lane is where it would have been. Before this block
            is sent: the slot it needs may be one of theirs. */
        for (auto behind = outstanding - late;
             behind > 0 && sentCount > 0 && answeredYet (*bound, sent[static_cast<std::size_t> (sentHead)]);)
        {
            const auto drop = static_cast<int> (std::min<std::int64_t> (
                                  behind, sent[static_cast<std::size_t> (sentHead)].samples - headPlayed));
            playedOfHead (drop);
            behind -= drop;
        }

        /*  SENT, in pieces when it is longer than the region carries. What
            cannot be sent takes its place in the order as the silence it
            will be, so that everything else keeps its moment. */
        auto unsent = false;

        for (int offset = 0; offset < numSamples;)
        {
            const auto samples = std::min (numSamples - offset, regionMaxSamples);

            if (unsent || ! sendLater (bound, channelData, channels, offset, samples, blockStart, key, keyCount))
            {
                unsent = true;
                pushSent (Sent::Kind::hole, 0, samples);
            }

            offset += samples;
        }

        const auto due = static_cast<int> (std::clamp<std::int64_t> (outstanding - late, 0, numSamples));
        const auto quietNow = [this, silentIn, numSamples]
        {
            quietSamples = silentIn ? quietSamples + numSamples : 0;
        };

        /*  NOT YET: the first blocks of a cue through a lane played later are
            the delay itself (BKC) - silence, or the block as it came where
            the reset was a switch-in's under a sounding cue (BHC). */
        if (due == 0)
        {
            if (! primeDry)
                silenceFrom (channelData, back, 0, numSamples);

            quietNow();
            return;
        }

        //  IS IT THERE? Everything due, oldest first.
        auto there = true;
        auto need = due;

        for (int i = 0; i < sentCount && need > 0; ++i)
        {
            const auto& entry = sent[static_cast<std::size_t> ((sentHead + i) % sentRoom)];

            if (! answeredYet (*bound, entry))
            {
                there = false;
                break;
            }

            need -= entry.samples - (i == 0 ? headPlayed : 0);
        }

        if (! there)
        {
            /*  GIVEN MORE AT ONCE (BJV): one more buffer, this one silent,
                and the next plays what was missing - unless the lane may not
                be given more, or is as late as a lane goes (BKB), and then it
                is a late block as it always was. Counted either way: eight
                in a row still fail a plugin (BHD). */
            missCount.fetch_add (1, std::memory_order_relaxed);
            consecutive.fetch_add (1, std::memory_order_relaxed);

            if (lateGrows.load (std::memory_order_relaxed) != 0
                  && late + numSamples <= lateBuffersMost * regionMaxSamples)
            {
                lateNow.store (late + numSamples, std::memory_order_relaxed);
                movedCount.fetch_add (1, std::memory_order_relaxed);
            }

            primeDry = false;
            silenceFrom (channelData, back, 0, numSamples);
            quietSamples = 0;
            return;
        }

        if (unsent)
        {
            missCount.fetch_add (1, std::memory_order_relaxed);
            consecutive.fetch_add (1, std::memory_order_relaxed);
        }

        /*  PLAYED: what leads it silent (the last of a first silence), then
            what is due, across as many answers as it takes, rising over the
            quick fade when it follows silence. */
        const auto lead = numSamples - due;

        if (lead > 0 && ! primeDry)
            silenceFrom (channelData, back, 0, lead);

        primeDry = false;
        const auto rise = silenced ? std::min (due, fadeSamples) : 0;

        for (int written = lead; written < numSamples && sentCount > 0;)
        {
            const auto& entry = sent[static_cast<std::size_t> (sentHead)];
            const auto take = std::min (numSamples - written, entry.samples - headPlayed);
            const auto* from = audioOfSent (bound, entry);

            for (int channel = 0; channel < back; ++channel)
            {
                auto* out = channelData[channel] + written;

                if (from != nullptr)
                    std::copy_n (from + channel * regionMaxSamples + headPlayed, take, out);
                else
                    std::fill_n (out, take, 0.0f);
            }

            written += take;
            playedOfHead (take);
        }

        for (int channel = 0; channel < back; ++channel)
        {
            auto* out = channelData[channel] + lead;

            for (int n = 0; n < rise; ++n)
                out[n] *= static_cast<float> (n + 1) / static_cast<float> (rise);

            if (channel < maxFadedChannels)
                lastSample[static_cast<std::size_t> (channel)] = channelData[channel][numSamples - 1];
        }

        silenced = false;
        answeredCount.fetch_add (1, std::memory_order_relaxed);

        if (! unsent)
            consecutive.store (0, std::memory_order_relaxed);

        quietSamples = silentIn && isSilence (channelData, back, numSamples) ? quietSamples + numSamples : 0;
    }

    ProxyLane::Worst ProxyLane::takeWorst() noexcept
    {
        Worst worst;

        if (auto* bound = lane.load (std::memory_order_acquire); bound != nullptr)
        {
            worst.pickupMicros = bound->pickupMaxMicros.exchange (0, std::memory_order_relaxed);
            worst.workMicros = bound->workMaxMicros.exchange (0, std::memory_order_relaxed);
            worst.core = bound->worstCore.exchange (0, std::memory_order_relaxed);
        }

        return worst;
    }

    //==============================================================================
    std::uint64_t ProxyLane::blocks() const noexcept             { return blockCount.load (std::memory_order_relaxed); }
    std::uint64_t ProxyLane::answered() const noexcept           { return answeredCount.load (std::memory_order_relaxed); }
    std::uint32_t ProxyLane::misses() const noexcept             { return missCount.load (std::memory_order_relaxed); }
    std::uint32_t ProxyLane::consecutiveMisses() const noexcept  { return consecutive.load (std::memory_order_relaxed); }
    std::uint32_t ProxyLane::starved() const noexcept            { return starvedCount.load (std::memory_order_relaxed); }

    void ProxyLane::clearMisses() noexcept
    {
        consecutive.store (0, std::memory_order_relaxed);
    }
}

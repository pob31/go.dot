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

#include <wfg/engine/audio/DeviceLayer.h>
#include <wfg/engine/audio/AudioSettings.h>
#include <wfg/engine/audio/OutputTestSignal.h>
#include <wfg/engine/audio/RecoveryGate.h>
#include <wfg/engine/plugin/WorkgroupShare.h>
#include <wfg/engine/app/RealtimeRights.h>

#include <juce_audio_devices/juce_audio_devices.h>
#include <spatcore/io/DeviceHost.h>
#include <spatcore/rt/AudioWorkgroupCoordinator.h>

#include <algorithm>
#include <atomic>
#include <chrono>

#if defined (__linux__)
 #include <unistd.h>
#endif

namespace wfg::audio
{
    namespace
    {
        /*  A manager with its device types scanned, and nothing opened.

            The scan has to happen before the types can be listed OR set:
            `setCurrentAudioDeviceType` on an unscanned manager takes a
            no-device-type early exit, opens nothing, and returns an EMPTY error
            string - which is the worst possible combination, because it reads
            as success. spatcore's DeviceHost documents the same trap and this is
            the same call. */
        void scanTypes (juce::AudioDeviceManager& manager)
        {
            manager.getAvailableDeviceTypes();          // populates, does not open
        }
    }

    //==============================================================================
    std::vector<DeviceDescription> availableDevices()
    {
        std::vector<DeviceDescription> out;

        juce::AudioDeviceManager manager;
        scanTypes (manager);

        const auto& types = manager.getAvailableDeviceTypes();
        const auto defaultType = manager.getCurrentAudioDeviceType();

        for (auto* type : types)
        {
            if (type == nullptr)
                continue;

            /*  A rescan rather than a cached list: a device plugged in since
                the manager was built is a device somebody is about to ask for
                by name, and finding out it is not there because a list was
                stale is the least useful failure available. */
            type->scanForDevices();

            for (const auto& name : type->getDeviceNames (false))
            {
                /*  A DEVICE WITH NO NAME IS NOT LISTED (namespace draft 134,
                    BGT): nobody can ask for it - `--device=` and the settings
                    page name a device - and it is not a device anybody has.
                    macOS lists one for a moment round a device session, an
                    aggregate CoreAudio is still making or taking apart: the
                    same one whose missing clock device was a crash in JUCE
                    (BGS). Met on GitHub's macOS runner, 2026-11-20. */
                if (name.isEmpty())
                    continue;

                DeviceDescription described;
                described.type = type->getTypeName().toStdString();
                described.name = name.toStdString();
                described.isDefaultType = type->getTypeName() == defaultType;

                /*  OPENED TO BE ASKED, and closed again. A device type can
                    list a name without knowing anything about its channels or
                    rates; only the device object knows, and creating one is the
                    only way to get it. This is why `wfg devices` is slow and
                    why nothing calls it in a loop.

                    A device that will not open at all is still LISTED, with
                    zeroes: "it is there and I could not open it" is a different
                    thing to tell somebody than "it is not there", and it is the
                    one that sends them to look at the driver. */
                std::unique_ptr<juce::AudioIODevice> device {
                    type->createDevice (name, name) };

                if (device != nullptr)
                {
                    described.inputChannels = device->getInputChannelNames().size();
                    described.outputChannels = device->getOutputChannelNames().size();

                    for (const auto rate : device->getAvailableSampleRates())
                        described.sampleRates.push_back (rate);

                    for (const auto size : device->getAvailableBufferSizes())
                        described.bufferSizes.push_back (size);
                }

                out.push_back (std::move (described));
            }
        }

        return out;
    }

    //==============================================================================
    struct DeviceAudioDriver::Impl final : public juce::AudioIODeviceCallback
    {
        explicit Impl (std::string folder) : audioHost (std::move (folder)) {}

        ~Impl() override { closeDevice(); }

        //======================================================================
        /*  Where the graph's block goes: straight into the buffers the device
            handed the callback.

            The pointers are written and read on the AUDIO THREAD and on no
            other, which is what makes them safe without a lock - the callback
            sets them, calls the graph, and the graph calls back into here
            before the callback returns. AudioHost's own note about setting a
            sink with the audio stopped is about a sink CHANGING; this one is
            installed once and only its contents move. */
        struct DeviceSink final : BlockSink
        {
            void blockProduced (const float* const* channels, int numChannels,
                                int numSamples) noexcept override
            {
                if (destination == nullptr)
                    return;

                const auto frames = std::min (numSamples, destinationFrames);
                patchOutputs (patch, channels, numChannels, destination, destinationChannels, frames);
                test.render (destination, destinationChannels, frames);
                if (observer != nullptr)
                    observer->blockProduced (destination, destinationChannels, frames);
            }

            float* const* destination = nullptr;
            int destinationChannels = 0;
            int destinationFrames = 0;
            std::vector<int> patch;
            BlockSink* observer = nullptr;
            OutputTestSignal test;
        };

        //======================================================================
        void audioDeviceAboutToStart (juce::AudioIODevice* device) override
        {
            /*  THE OBSERVED RATE, and it is read here rather than remembered
                from the request because this is the first moment the truth
                exists. A Dante interface follows its clock domain; a driver may
                round a buffer size; an exclusive-mode device may refuse both.
                What the device says here is what the show runs at. */
            observedRate.store (device->getCurrentSampleRate(), std::memory_order_relaxed);
            observedBlock.store (device->getCurrentBufferSizeSamples(), std::memory_order_relaxed);
            recovery.started (! sameInterface (*device) ? Verdict::foreign
                              : sameClock (*device)     ? Verdict::same
                                                        : Verdict::moved);

            /*  A NEW START IS NOT A GAP: the interval from the last call of the
                device that stopped to the first of this one is the reopen, not
                the interface going quiet. Three blocks or 10 ms, whichever is
                longer, is the most the next call may be late by before it
                counts - a block late is a click, and the gaps worth a note are
                the ones an operator hears as silence. */
            lastCallbackAt.store (0, std::memory_order_relaxed);
            recovery.rightSize();
            starts.fetch_add (1, std::memory_order_relaxed);
            const auto blockSeconds = device->getCurrentBufferSizeSamples()
                                    / std::max (1.0, device->getCurrentSampleRate());
            gapThreshold.store (juce::Time::secondsToHighResolutionTicks (std::max (0.010, 3.0 * blockSeconds)),
                                std::memory_order_relaxed);

            /*  And the plugin children too, across the process boundary
                (2026-10-22; plugin/WorkgroupShare.h). */
            if (workgroups != nullptr)
            {
                workgroups->set (device->getWorkgroup());
                plugin::shareAudioWorkgroup (device->getWorkgroup());
            }

            /*  And whichever thread calls next is a thread not yet raised
                (callbackThread, below): a device that restarted has a new one. */
            callbackThread.store (0, std::memory_order_relaxed);
        }

        /*  The audio thread's: a value raised, never lowered, against a reader
            that takes it back to nought. */
        static void raiseTo (std::atomic<std::int64_t>& held, std::int64_t value) noexcept
        {
            auto seen = held.load (std::memory_order_relaxed);

            while (value > seen && ! held.compare_exchange_weak (seen, value, std::memory_order_relaxed))
            {
            }
        }

        /*  How long this callback took, kept on every way out of it. A counter
            read - QueryPerformanceCounter, mach_absolute_time, a vDSO
            clock_gettime - at either end: no lock, no allocation. */
        struct Answering
        {
            Impl& owner;
            std::int64_t enteredAt;

            ~Answering()
            {
                raiseTo (owner.callbackLongest, juce::Time::getHighResolutionTicks() - enteredAt);
            }
        };

        /*  THE SAME INTERFACE is its driver type and its name, and nothing
            more (decision DH): a Dante or MADI interface at double speed
            offers half the channels it had, and it is still the box the show
            was playing through - its clock moved, not the hardware. */
        bool sameInterface (juce::AudioIODevice& device) const
        {
            return device.getTypeName() == pinnedType
                && device.getName() == pinnedSetup.outputDeviceName;
        }

        /*  THE SAME CLOCK: the rate, block and both channel layouts the show
            was brought up on. The rate in the int domain `granted.sampleRate`
            was stored in, by the same cast (`bringUp`), so the round trip
            compares exactly. */
        bool sameClock (juce::AudioIODevice& device) const
        {
            return static_cast<int> (device.getCurrentSampleRate()) == granted.sampleRate
                && device.getCurrentBufferSizeSamples() == granted.blockSize
                && device.getActiveInputChannels() == pinnedSetup.inputChannels
                && device.getActiveOutputChannels() == pinnedSetup.outputChannels;
        }

        void audioDeviceStopped() override
        {
            recovery.stopped();
            stops.fetch_add (1, std::memory_order_relaxed);

            /*  Left, so the tick thread is not kept in the workgroup of a
                device that has gone. Not in audioDeviceError, which a driver
                may call from its own audio thread: a stale workgroup is
                harmless, a lock there is not. */
            if (workgroups != nullptr)
            {
                workgroups->set ({});
                plugin::shareAudioWorkgroup ({});
            }
        }

        void audioDeviceError (const juce::String&) override
        {
            recovery.stopped();
            errors.fetch_add (1, std::memory_order_relaxed);
        }

        void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                               float* const* outputChannelData,
                                               int numOutputChannels,
                                               int numSamples,
                                               const juce::AudioIODeviceCallbackContext&) override
        {
            /*  Cleared first and unconditionally. Every early return below is a
                block the graph did not fill, and a device buffer that is not
                written is whatever was in it last time - which on a PA is a
                loop of the last 3 ms, at full level, for as long as it lasts. */
            const Answering answering { *this, juce::Time::getHighResolutionTicks() };

           #if defined (__linux__)
            /*  WHO THIS THREAD IS, said once so the message thread can give it
                the real-time class (DeviceAudioDriver::raiseCallbackThread;
                app/RealtimeRights.h, 2026-10-24): JUCE starts the ALSA thread
                as an ordinary one, and names it with more than the fifteen
                bytes the kernel takes, so the name is dropped and the thread
                cannot be found from outside. gettid is a register read in
                glibc's cache after the first call and a syscall that cannot
                block before it; once per device start. */
            if (callbackThread.load (std::memory_order_relaxed) == 0)
                callbackThread.store (static_cast<long> (gettid()), std::memory_order_relaxed);
           #endif

            /*  AND THE SAME MOMENT ON THE STEADY CLOCK the link times everything
                on (namespace draft §58, RD.9; clock/BlockStamp.h), for the
                block's stamp: read here, at the entry, which is when the device
                asked for the block. A counter read as the line above is - no
                lock, no allocation. */
            const auto askedAt = std::chrono::duration_cast<std::chrono::nanoseconds> (
                                     std::chrono::steady_clock::now().time_since_epoch()).count();

            if (const auto previous = lastCallbackAt.exchange (answering.enteredAt, std::memory_order_relaxed);
                previous != 0 && answering.enteredAt - previous > gapThreshold.load (std::memory_order_relaxed))
            {
                gaps.fetch_add (1, std::memory_order_relaxed);
                raiseTo (gapLongest, answering.enteredAt - previous);
            }

            for (int channel = 0; channel < numOutputChannels; ++channel)
                if (outputChannelData[channel] != nullptr)
                    juce::FloatVectorOperations::clear (outputChannelData[channel], numSamples);

            if (! recovery.callback()) return;

            if (numSamples != audioHost.settings().blockSize)
            {
                /*  THE DEVICE CHANGED ITS MIND ABOUT THE BLOCK SIZE. Some
                    drivers do, mid-stream. The graph is sized for one number
                    and rendering a different one would read past buffers that
                    were allocated for it, so this reports and stays silent
                    rather than guessing.

                    And a size that stays wrong for a tenth of a second is the
                    interface's clock moved (audit 2026-12-24, A1; BWI): JACK
                    made smaller under a running client goes on calling, so
                    nothing else would ever say the show had stopped moving. */
                mismatches.fetch_add (1, std::memory_order_relaxed);
                recovery.otherSize (answering.enteredAt, oddSizePatience.load (std::memory_order_relaxed));
                return;
            }

            recovery.rightSize();

            /*  THE SHOW HELD (PRD §3.34): once the de-click has reached
                nought, no block is run, captured or counted - the outputs stay
                the silence written above and the count stands, as it stands
                through an outage. Atomics only (clock/ShowHold.h). */
            if (! audioHost.beginBlock()) return;

            sink.destination = outputChannelData;
            sink.destinationChannels = numOutputChannels;
            sink.destinationFrames = numSamples;

            patchInputs (inputPatch, inputChannelData, numInputChannels,
                         inputScratch.getArrayOfWritePointers(), inputScratch.getNumChannels(), numSamples);

            /*  WHAT THE INPUTS HEARD, as the device handed them, on the sample
                this block will be (RD.9b, audio/InputCapture.h): copied into a
                ring made before the device started, or dropped and counted. A
                block the graph does not run is not captured, so the file's
                frames and the count stay one axis. */
            if (capture != nullptr)
                capture->write (inputChannelData, numInputChannels, numSamples, audioHost.clock().samplesElapsed());

            audioHost.setBlockTime (askedAt);
            audioHost.setBlockEntry (askedAt);      // and the plugins' time is counted from it (§139, BHB)
            audioHost.processBlock (inputScratch.getArrayOfReadPointers(), inputScratch.getNumChannels());

            sink.destination = nullptr;

            const auto count = delivered.fetch_add (1, std::memory_order_relaxed) + 1;

            /*  WHERE THE DEVICE'S CLOCK TOOK OVER, recorded once. The tick
                clock rebases at the tick boundary after this sample, so that a
                session which started hosted and moved onto hardware does not
                have a discontinuity in the middle of a tick. */
            if (count == 1)
                switchAt.store (audioHost.clock().samplesElapsed(),
                                std::memory_order_relaxed);
        }

        //======================================================================
        void closeDevice()
        {
            manager.removeAudioCallback (this);
            manager.closeAudioDevice();
            audioHost.setBlockSink (nullptr);
            audioHost.stop();
        }

        juce::AudioDeviceManager manager;
        spatcore::io::DeviceHost policy { manager };

        AudioHost audioHost;
        DeviceSink sink;
        InputCapture* capture = nullptr;     // set in bringUp, with no callback running
        std::vector<int> inputPatch;
        juce::AudioBuffer<float> inputScratch;
        int hardwareInputs = 0, hardwareOutputs = 0;

        /*  THE INTERFACE'S OWN DELAYS, as its driver reports them at open
            (Phase 9b, namespace draft §18.7): what a mic cue is late by before
            any plugin, said in words beside the budget. */
        int inputLatency = 0, outputLatency = 0;

        HostSettings granted;
        std::string openedName;
        std::string bufferSizes;
        std::string error;

        std::atomic<double> observedRate { 0.0 };
        std::atomic<int> observedBlock { 0 };
        std::atomic<std::int64_t> delivered { 0 };
        std::atomic<std::int64_t> switchAt { 0 };
        std::atomic<std::int64_t> mismatches { 0 };

        /*  The calls' timing (2026-10-06), in high-resolution ticks: when the
            last call came (nought when none has since a start), how late one
            may be before it is a gap, and what `takeCallbackTiming` takes
            back to nought - the gaps, the longest, the longest answer. */
        std::atomic<std::int64_t> lastCallbackAt { 0 }, gapThreshold { 0 };

        /*  How long blocks of another size may go on before they are the
            clock moved (A1): a tenth of a second, in the same ticks. */
        std::atomic<std::int64_t> oddSizePatience { juce::Time::secondsToHighResolutionTicks (0.1) };
        std::atomic<std::int64_t> gaps { 0 }, gapLongest { 0 }, callbackLongest { 0 };
        std::atomic<std::int64_t> stops { 0 }, errors { 0 }, starts { 0 };
        spatcore::rt::AudioWorkgroupCoordinator* workgroups = nullptr;

        /*  The device's callback thread by its kernel id, from its first
            block (Linux; zero before it and after a start), and the one the
            message thread last raised, with what it got. */
        std::atomic<long> callbackThread { 0 };
        long callbackThreadRaised = 0;
        app::RealtimeBy callbackThreadBy = app::RealtimeBy::pending;

        bool running = false;
        RecoveryGate recovery;
        juce::AudioDeviceManager::AudioDeviceSetup pinnedSetup;
        juce::String pinnedType;
        double nextRetry = 0;

        /*  Whether this outage has asked the interface for the clock the show
            ran on yet: a moved clock is followed only once it has refused. */
        bool askedThisOutage = false;

        bool bringUp (juce::AudioIODevice& device, const Request& request);
    };

    /*  THE ENGINE BROUGHT UP ON AN OPEN DEVICE, and the callback started: the
        second half of `open`, and the whole of `followClock`. False with
        `error` set; the caller closes. */
    bool DeviceAudioDriver::Impl::bringUp (juce::AudioIODevice& device, const Request& request)
    {
        HostSettings settings;
        settings.sampleRate = static_cast<int> (device.getCurrentSampleRate());
        settings.blockSize = device.getCurrentBufferSizeSamples();
        settings.outputChannels = device.getActiveOutputChannels().countNumberOfSetBits();
        hardwareInputs = device.getActiveInputChannels().countNumberOfSetBits();
        hardwareOutputs = settings.outputChannels;
        for (const auto channel : request.inputPatch)
            if (channel >= hardwareInputs)
            { error = "The input patch names an unavailable hardware input"; return false; }
        for (const auto channel : request.outputPatch)
            if (channel >= hardwareOutputs)
            { error = "The output patch names an unavailable hardware output"; return false; }
        settings.inputChannels = request.inputPatch.empty() ? hardwareInputs
                                                           : static_cast<int> (request.inputPatch.size());
        if (request.logicalOutputs > 0) settings.outputChannels = request.logicalOutputs;
        inputPatch = request.inputPatch;
        sink.patch = request.outputPatch;
        sink.observer = request.outputObserver;
        inputScratch.setSize (settings.inputChannels, settings.blockSize);

        /*  THE CAPTURE PREPARED BEFORE THE CALLBACK IS ADDED (RD.9b): its ring
            and file made here, on the message thread, on what the device
            gave. One that will not prepare - inputs the interface does not
            have, a file that cannot be written, another shape than the one it
            began on - is left out and keeps the reason; the device opens. */
        capture = request.inputCapture != nullptr
                      && request.inputCapture->prepare (hardwareInputs, settings.sampleRate, settings.blockSize)
                    ? request.inputCapture
                    : nullptr;

        if (settings.outputChannels <= 0)
        {
            error = "\"" + device.getName().toStdString()
                      + "\" opened with no output channels";
            return false;
        }

        /*  THE ENGINE IS BROUGHT UP ON WHAT THE DEVICE GAVE, never on what was
            asked for. This line is the whole of PRD §6.2's "the rate is
            observed": everything downstream - the tick clock's samples per
            tick, the Edit's tempo, the launch-tick arithmetic - is computed
            from the number the driver reported, so a device that opened at
            44.1 when it was asked for 48 makes a show that is in tune. */
        if (! audioHost.start (settings))
        {
            error = audioHost.lastError();
            return false;
        }

        if (! audioHost.buildEdit (request.edit))
        {
            error = audioHost.lastError();
            audioHost.stop();
            return false;
        }

        granted = settings;

        /*  PINNED FROM THE DEVICE, not from the manager's copy alone: the
            manager keeps the rate it was ASKED for, which after a clock the
            interface would not give up is the old one - and the pin is both
            what a return is compared with and what a reopen asks for. */
        pinnedSetup = manager.getAudioDeviceSetup();
        pinnedSetup.sampleRate = device.getCurrentSampleRate();
        pinnedSetup.bufferSize = settings.blockSize;
        pinnedSetup.useDefaultInputChannels = false;
        pinnedSetup.useDefaultOutputChannels = false;
        pinnedSetup.inputChannels = device.getActiveInputChannels();
        pinnedSetup.outputChannels = device.getActiveOutputChannels();
        pinnedType = device.getTypeName();
        sink.test.prepare (settings.sampleRate, settings.blockSize);
        openedName = device.getName().toStdString();
        inputLatency = std::max (0, device.getInputLatencyInSamples());
        outputLatency = std::max (0, device.getOutputLatencyInSamples());
        bufferSizes.clear();
        for (const auto size : device.getAvailableBufferSizes())
        {
            if (! bufferSizes.empty()) bufferSizes += ' ';
            bufferSizes += std::to_string (size);
        }

        audioHost.setBlockSink (&sink);
        manager.addAudioCallback (this);
        // The open has already validated its format. Reopens must first prove
        // that callbacks and clock have returned through serviceRecovery.
        recovery.resume (true);
        askedThisOutage = false;
        running = true;
        return true;
    }

    //==============================================================================
    DeviceAudioDriver::DeviceAudioDriver (std::string storageFolder)
        : impl (std::make_unique<Impl> (std::move (storageFolder)))
    {
    }

    app::RealtimeBy DeviceAudioDriver::raiseCallbackThread() noexcept
    {
        const auto thread = impl->callbackThread.load (std::memory_order_relaxed);

        if (thread != 0 && thread != impl->callbackThreadRaised)
        {
            impl->callbackThreadRaised = thread;
            impl->callbackThreadBy = app::takeRealtimeOf (thread, app::RealtimeRank::sound);
        }

        return impl->callbackThreadBy;
    }

    DeviceAudioDriver::~DeviceAudioDriver()
    {
        /*  Whatever this driver published goes with it: the tick thread leaves
            the workgroup at its next turn rather than staying in it. */
        if (impl->workgroups != nullptr)
        {
            impl->workgroups->set ({});
            plugin::shareAudioWorkgroup ({});
        }
    }

    void DeviceAudioDriver::setWorkgroups (spatcore::rt::AudioWorkgroupCoordinator* coordinator) noexcept
    {
        impl->workgroups = coordinator;
    }

    DeviceAudioDriver::CallbackTiming DeviceAudioDriver::takeCallbackTiming() noexcept
    {
        const auto ms = [] (std::int64_t ticks)
        {
            return 1000.0 * juce::Time::highResolutionTicksToSeconds (ticks);
        };

        CallbackTiming timing;
        timing.gaps = impl->gaps.exchange (0, std::memory_order_relaxed);
        timing.longestGapMs = ms (impl->gapLongest.exchange (0, std::memory_order_relaxed));
        timing.longestCallbackMs = ms (impl->callbackLongest.exchange (0, std::memory_order_relaxed));
        timing.stops = impl->stops.exchange (0, std::memory_order_relaxed);
        timing.errors = impl->errors.exchange (0, std::memory_order_relaxed);
        timing.starts = impl->starts.exchange (0, std::memory_order_relaxed);
        return timing;
    }

    bool DeviceAudioDriver::open (const Request& request)
    {
        close();
        impl->error.clear();

        /*  INITIALISED FIRST, ALWAYS, EVEN WHEN A NAME WAS GIVEN.

            This was a bug for exactly as long as it took to run the test.
            `openNamedDevice` sets the device type and then names the device,
            and on a manager that has never been initialised the second half
            answers "No such device" for a device the enumeration had just
            listed by that exact name. spatcore's policy assumes a manager an
            application has already brought up - its own consumers restore from
            saved state on launch - and reading the header rather than its call
            sites is what missed it.

            So: bring the manager up with no device open (`selectDefaultOnFailure
            = false`, so a machine with nothing does not sit through a full
            rescan), and only then ask for one by name. The empty-name case is
            the same call with the default allowed. */
        scanTypes (impl->manager);

        const auto wantsDefault = request.deviceName.empty();

        if (const auto brought = impl->manager.initialise (0, 512, nullptr, wantsDefault);
            brought.isNotEmpty() && wantsDefault)
        {
            impl->error = brought.toStdString();
            return false;
        }

        //  A type with no name is that type's default: asked alone it was dropped, and another type's device opened (§210).
        if (! wantsDefault || request.inputDeviceName.has_value() || ! request.deviceType.empty())
        {
            /*  THE CHOSEN TYPE'S OWN DEVICE LIST, SCANNED, and this is the
                second half of the same trap.

                spatcore's `ensureDeviceTypesScanned` touches the TYPE list,
                which is what stops setAudioDeviceSetup taking its silent
                no-device-type exit. It does not scan the devices WITHIN a type,
                and JUCE only does that lazily on paths that happen to ask. So a
                device this build had just enumerated by name came back as "No
                such device" from the very next call - the list it was looked up
                in was empty.

                One line, and it is here rather than in spatcore because
                spatcore's own consumers restore from saved state on launch and
                never take this path. */
            if (! request.deviceType.empty())
                impl->manager.setCurrentAudioDeviceType (juce::String (request.deviceType), true);

            if (auto* type = impl->manager.getCurrentDeviceTypeObject())
                type->scanForDevices();

            /*  NAMED AS AN INPUT ONLY IF IT IS ONE, which is the rule
                spatcore's setDeviceAllChannels does not have.

                That function sets the input device name and the output device
                name to the same string unconditionally. It is right for the
                interfaces it was written for - a WFS rig's RME is one device
                with both halves - and wrong for anything that only plays: this
                machine's built-in output has no inputs at all, so naming it as
                one made JUCE look the name up in an empty list and answer "No
                such device" for a device the enumeration had just printed.

                The FIX IS NOT "never ask for inputs" (author, 2026-09-06). A
                rack has them, and on Windows most users will be on ASIO, where
                there is one device for both directions and no separate
                selection to make - so refusing inputs there would be refusing
                half of the only device on offer. The rule is that a device is
                named as an input when it HAS inputs, which is true of an
                interface and false of a pair of speakers, and needs no flag.

                The POLICY is still spatcore's and is the part worth reusing:
                explicit channel masks with both `useDefault…Channels` flags
                cleared, because while either is set setAudioDeviceSetup throws
                the caller's mask away and substitutes a count frozen at the
                last initialise. That is the half nobody discovers by reading
                the API. */
            auto hasInputs = false;

            if (auto* type = impl->manager.getCurrentDeviceTypeObject())
                hasInputs = type->getDeviceNames (true)
                              .contains (juce::String (request.deviceName));
            if (request.inputDeviceName.has_value()) hasInputs = ! request.inputDeviceName->empty();

            auto setup = impl->manager.getAudioDeviceSetup();

            setup.inputDeviceName = hasInputs ? juce::String (request.deviceName)
                                              : juce::String {};
            if (request.inputDeviceName.has_value())
                setup.inputDeviceName = juce::String (*request.inputDeviceName);
            if (! request.deviceName.empty()) setup.outputDeviceName = juce::String (request.deviceName);
            setup.useDefaultInputChannels = false;
            setup.useDefaultOutputChannels = false;
            setup.inputChannels.clear();
            setup.outputChannels.clear();

            if (hasInputs)
                setup.inputChannels.setRange (0, 512, true);

            setup.outputChannels.setRange (0, 512, true);

            /*  Zero means "the device's own", which is the only pair certain to
                be valid: the previous device's rate and block size may be
                nothing this one supports. */
            setup.sampleRate = 0;
            setup.bufferSize = 0;

            if (const auto problem = impl->manager.setAudioDeviceSetup (setup, true);
                problem.isNotEmpty())
            {
                impl->error = problem.toStdString();
                return false;
            }
        }

        /*  Trimmed to what the device really has, now that it exists to be
            asked. The mask above was provisional - 512 channels is not a claim,
            it is "as many as there are" before anybody knows how many that is.

            BOTH DIRECTIONS, because a device that has inputs was opened with
            them: PRD §3.25 makes Tracktion a commanded player and Phase 2
            records nothing, but the rack will have inputs and an ASIO device
            hands you both halves whether or not today's show wants one. Holding
            them open now is what makes that a show-document question later
            rather than a device-layer one. */
        if (auto* opened = impl->manager.getCurrentAudioDevice())
        {
            const auto current = impl->manager.getAudioDeviceSetup();
            auto setup = current;

            setup.useDefaultInputChannels = false;
            setup.useDefaultOutputChannels = false;
            setup.inputChannels.clear();
            setup.outputChannels.clear();
            setup.inputChannels.setRange (0, opened->getInputChannelNames().size(), true);
            setup.outputChannels.setRange (0, opened->getOutputChannelNames().size(), true);

            /*  Compared against what was REQUESTED rather than against the
                device's active masks: a device that declines to open everything
                it was asked for would otherwise be reopened on every call, for
                ever. spatcore's note, and its reasoning. */
            if (setup.inputChannels != current.inputChannels
                  || setup.outputChannels != current.outputChannels)
                if (const auto trimmed = impl->manager.setAudioDeviceSetup (setup, true);
                    trimmed.isNotEmpty())
                {
                    impl->error = trimmed.toStdString();
                    return false;
                }
        }

        auto* device = impl->manager.getCurrentAudioDevice();

        if (device == nullptr)
        {
            impl->error = request.deviceName.empty()
                            ? "this machine has no audio device to open"
                            : "no device called \"" + request.deviceName + "\"";
            return false;
        }

        /*  A buffer size is a REQUEST, and the device answers. Asking through
            the setup rather than assuming means the number below is the one the
            driver granted, which may be neither what was asked nor a power of
            two. */
        if (request.blockSize > 0)
        {
            auto setup = impl->manager.getAudioDeviceSetup();
            setup.bufferSize = request.blockSize;

            if (const auto refused = impl->manager.setAudioDeviceSetup (setup, true);
                refused.isNotEmpty())
            {
                impl->error = refused.toStdString();
                return false;
            }

            device = impl->manager.getCurrentAudioDevice();

            if (device == nullptr)
            {
                impl->error = "the device closed itself when asked for a buffer of "
                                + std::to_string (request.blockSize);
                return false;
            }
        }

        if (impl->bringUp (*device, request))
            return true;

        close();
        return false;
    }

    void DeviceAudioDriver::close()
    {
        impl->closeDevice();
        impl->granted = {};
        impl->openedName.clear();
        impl->inputLatency = impl->outputLatency = 0;
        impl->bufferSizes.clear();
        impl->running = false;
    }

    //==============================================================================
    bool DeviceAudioDriver::isRunning() const noexcept          { return impl->running; }
    const std::string& DeviceAudioDriver::lastError() const noexcept { return impl->error; }
    const HostSettings& DeviceAudioDriver::settings() const noexcept { return impl->granted; }
    const std::string& DeviceAudioDriver::deviceName() const noexcept { return impl->openedName; }
    AudioHost& DeviceAudioDriver::host() noexcept               { return impl->audioHost; }
    int DeviceAudioDriver::inputChannels() const noexcept { return impl->hardwareInputs; }
    int DeviceAudioDriver::outputChannels() const noexcept { return impl->hardwareOutputs; }
    int DeviceAudioDriver::inputLatency() const noexcept { return impl->inputLatency; }
    int DeviceAudioDriver::outputLatency() const noexcept { return impl->outputLatency; }
    const std::string& DeviceAudioDriver::availableBufferSizes() const noexcept { return impl->bufferSizes; }
    void DeviceAudioDriver::setOutputTest (const OutputTestSettings& settings) noexcept { impl->sink.test.set (settings); }

    bool DeviceAudioDriver::recoveryPaused() const noexcept { return impl->recovery.paused(); }
    bool DeviceAudioDriver::resumeConnection() noexcept { return impl->recovery.resume(); }

    void DeviceAudioDriver::reconnect()
    {
        impl->recovery.stopped();
        impl->manager.removeAudioCallback (impl.get());
        impl->manager.closeAudioDevice();
        impl->nextRetry = 0;
    }

    DeviceAudioDriver::Recovery DeviceAudioDriver::serviceRecovery()
    {
        Recovery out;
        if (! impl->running) return out;
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto observation = impl->recovery.observe (now);
        if (! impl->recovery.paused()) impl->askedThisOutage = false;

        /*  ASKED ONCE BEFORE IT IS FOLLOWED (decision DF). A clock that moved
            is first asked to come back - the reopen below asks for the setup
            the show ran on, its rate among it - and only a clock the interface
            insists on is followed. A USB interface power-cycled mid-show comes
            back at its own default, takes the old rate again, and the paused
            show goes on; a Dante interface whose domain moved cannot, and says
            so by coming back moved a second time. JUCE's own ASIO reset asks
            for the old rate too, so this is the library's rule kept, not a
            new one. */
        const auto askFirst = observation.moved && ! impl->askedThisOutage;

        if ((observation.retry || askFirst) && now >= impl->nextRetry)
        {
            impl->nextRetry = now + 1000.0;
            impl->askedThisOutage = true;
            // Never tear down AudioHost here: it owns the paused launch handles,
            // range state, routing and sample counter. No second ASIO instance.
            impl->manager.removeAudioCallback (impl.get());
            impl->manager.closeAudioDevice();
            for (auto* type : impl->manager.getAvailableDeviceTypes())
                if (type->getTypeName() == impl->pinnedType) type->scanForDevices();
            impl->manager.setCurrentAudioDeviceType (impl->pinnedType, false);
            auto setup = impl->pinnedSetup;
            const auto problem = impl->manager.setAudioDeviceSetup (setup, false);
            impl->error = problem.toStdString();
            impl->manager.addAudioCallback (impl.get());

            // What it came back as is judged from the next look, once steady.
            return out;
        }

        out.ready = observation.ready;
        out.moved = observation.moved && impl->askedThisOutage;

        if (out.moved)
            if (auto* device = impl->manager.getCurrentAudioDevice())
            {
                out.sampleRate = static_cast<int> (device->getCurrentSampleRate());
                out.blockSize = device->getCurrentBufferSizeSamples();
            }

        return out;
    }

    DeviceAudioDriver::Follow DeviceAudioDriver::followClock (const Request& request)
    {
        auto* device = impl->manager.getCurrentAudioDevice();

        if (! impl->running || device == nullptr || ! device->isPlaying()
              || ! impl->recovery.paused()
              || ! impl->sameInterface (*device) || impl->sameClock (*device))
            return Follow::nothing;

        /*  The callback out first, which is JUCE's promise that the audio
            thread is not inside the graph while it is taken down; the device
            itself stays open and running, feeding nobody, until the engine is
            back on it. */
        impl->manager.removeAudioCallback (impl.get());
        impl->audioHost.setBlockSink (nullptr);
        impl->audioHost.stop();
        impl->running = false;
        impl->error.clear();

        if (impl->bringUp (*device, request))
            return Follow::followed;

        close();
        return Follow::failed;
    }

    void DeviceAudioDriver::addDeviceType (std::unique_ptr<juce::AudioIODeviceType> type)
    {
        /*  The platform's own first: JUCE creates them only into an EMPTY
            list, so a type added to a manager that has not scanned yet would
            be the only one it ever had. */
        scanTypes (impl->manager);
        impl->manager.addAudioDeviceType (std::move (type));
    }

    std::int64_t DeviceAudioDriver::blocksDelivered() const noexcept
    {
        return impl->delivered.load (std::memory_order_relaxed);
    }

    std::int64_t DeviceAudioDriver::switchSample() const noexcept
    {
        return impl->switchAt.load (std::memory_order_relaxed);
    }
}

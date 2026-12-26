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

#include <wfg/engine/midi/PortBinder.h>

#include <wfg/engine/midi/MidiInputs.h>
#include <wfg/engine/midi/MidiSender.h>
#include <wfg/engine/midi/MidiService.h>

#include <algorithm>
#include <utility>

namespace wfg::midi
{
    PortBinder::PortBinder (MidiInputs& inputsToUse, MidiSender& outputsToUse) noexcept
        : inputs (inputsToUse), outputs (outputsToUse)
    {
    }

    //==========================================================================
    PortBound PortBinder::bindOne (const PortWish& wish)
    {
        PortBound out;
        out.id = wish.id;

        std::vector<std::string> troubles;

        /*  THE INPUT SIDE, AND IT IS OPENED AS THE PORT: what arrives is
            stamped with the show's own word for the cable, so a trigger names
            "Lights" and goes on firing when somebody moves the interface to
            another socket. */
        if (! wish.inputDevice.empty())
        {
            std::string why;

            if (inputs.openAs (wish.inputDevice, wish.inputDeviceId, wish.id, out.inputMatched, why))
            {
                out.binding.bound = true;
                out.inputOpen = true;
            }
            else
            {
                out.inputMatched.clear();       // found and would not open: nothing to write down
                troubles.push_back (why);
            }
        }

        if (! wish.outputDevice.empty())
        {
            std::string why;

            if (outputs.bind (wish.id, wish.label, wish.outputDevice, wish.outputDeviceId,
                              out.outputMatched, why))
            {
                out.binding.bound = true;
                out.binding.deviceId = out.outputMatched;
                out.outputBound = true;
            }
            else
            {
                out.binding.bound = false;
                out.outputMatched.clear();
                troubles.push_back (why);
            }
        }

        for (const auto& trouble : troubles)
        {
            if (! out.binding.problem.empty())
                out.binding.problem += "; ";

            out.binding.problem += trouble;
        }

        return out;
    }

    void PortBinder::release (const std::string& portId)
    {
        inputs.close (portId);
        outputs.unbind (portId);
    }

    //==========================================================================
    std::vector<PortBound> PortBinder::bindAll (const std::vector<PortWish>& wishes)
    {
        std::vector<PortBound> results;
        results.reserve (wishes.size());

        for (const auto& wish : wishes)
            if (! wish.id.empty())
                results.push_back (bindOne (wish));

        remember (results);

        /*  REMEMBERED WITH THE IDENTIFIERS IT MATCHED, which the caller writes
            into the document before the tick thread runs. Remembered without
            them, the first show edit would read a port whose identifier had
            "changed" and close and reopen every device the show has. */
        applied = wishes;

        for (auto& wish : applied)
            for (const auto& result : results)
                if (result.id == wish.id)
                {
                    if (! result.inputMatched.empty())
                        wish.inputDeviceId = result.inputMatched;

                    if (! result.outputMatched.empty())
                        wish.outputDeviceId = result.outputMatched;
                }

        handed = applied;

        {
            const std::lock_guard<std::mutex> lock { mailbox };
            wanted = applied;
            appliedSeq = wantedSeq;
        }

        return results;
    }

    bool PortBinder::want (std::vector<PortWish> wishes)
    {
        if (wishes == handed)
            return false;

        handed = wishes;

        const std::lock_guard<std::mutex> lock { mailbox };
        wanted = std::move (wishes);
        ++wantedSeq;
        return true;
    }

    void PortBinder::rebind()
    {
        std::vector<PortWish> target;

        {
            const std::lock_guard<std::mutex> lock { mailbox };

            if (wantedSeq == appliedSeq)
                return;

            target = wanted;
            appliedSeq = wantedSeq;
        }

        const auto find = [] (const std::vector<PortWish>& in, const std::string& id)
        {
            return std::find_if (in.begin(), in.end(),
                                 [&id] (const PortWish& wish) { return wish.id == id; });
        };

        std::vector<PortBound> results;
        std::vector<const PortWish*> opening;

        //  Every port the show no longer declares, or declares on other devices: closed first.
        for (const auto& was : applied)
        {
            const auto now = find (target, was.id);

            if (now == target.end())
            {
                release (was.id);

                PortBound forgotten;
                forgotten.id = was.id;
                forgotten.gone = true;
                results.push_back (std::move (forgotten));
            }
            else if (! now->sameDevices (was))
            {
                release (was.id);
            }
        }

        //  Then opened: what changed, and what is new.
        for (const auto& wish : target)
        {
            if (wish.id.empty())
                continue;

            const auto was = find (applied, wish.id);

            if (was == applied.end() || ! was->sameDevices (wish))
                opening.push_back (&wish);
        }

        for (const auto* wish : opening)
            results.push_back (bindOne (*wish));

        applied = std::move (target);

        if (results.empty())
            return;

        remember (results);

        {
            const std::lock_guard<std::mutex> lock { mailbox };

            for (auto& result : results)
                finished.push_back (std::move (result));
        }

        anyFinished.store (true, std::memory_order_release);
    }

    void PortBinder::remember (const std::vector<PortBound>& results)
    {
        for (const auto& result : results)
        {
            if (result.gone)
            {
                lastBound.erase (result.id);
                lastInputOpen.erase (result.id);
                lastOutputBound.erase (result.id);
            }
            else
            {
                lastBound[result.id] = result.binding.bound;
                lastInputOpen[result.id] = result.inputOpen;
                lastOutputBound[result.id] = result.outputBound;
            }
        }
    }

    PortBinder::RetrySides PortBinder::sidesToRetry (bool namesInput, bool namesOutput, bool inputOpen, bool outputBound,
                                                     bool inputThere, bool outputThere) noexcept
    {
        if (! namesInput || ! namesOutput)
            return RetrySides::both;

        const auto keepsInput = inputOpen && inputThere;
        const auto keepsOutput = outputBound && outputThere;

        if (keepsOutput && ! keepsInput)
            return RetrySides::input;

        if (keepsInput && ! keepsOutput)
            return RetrySides::output;

        return RetrySides::both;
    }

    //==========================================================================
    namespace
    {
        /*  WHETHER A PORT'S DEVICE IS IN THE LIST (audit 2026-12-26, B48): by the
            identifier it was bound by, and by the name only where no other port
            is bound to the device of that name. By either, the twin of two
            interfaces of one make answered for the one unplugged, which was
            neither let go of nor opened again when it came back. */
        bool there (const std::vector<PortWish>& all, const PortWish& wish, bool input, const std::vector<Device>& devices)
        {
            const auto& id = input ? wish.inputDeviceId : wish.outputDeviceId;
            const auto& name = input ? wish.inputDevice : wish.outputDevice;

            const auto anotherPorts = [&all, &wish, input] (const Device& device)
            {
                return std::any_of (all.begin(), all.end(), [&] (const PortWish& other)
                                    { return other.id != wish.id
                                               && (input ? other.inputDeviceId : other.outputDeviceId) == device.identifier; });
            };

            return std::any_of (devices.begin(), devices.end(), [&] (const Device& device)
            {
                return (! id.empty() && device.identifier == id)
                         || (! name.empty() && device.name == name && (id.empty() || ! anotherPorts (device)));
            });
        }
    }

    std::vector<std::string> PortBinder::portsToRetry (const std::vector<PortWish>& applied,
                                                       const std::map<std::string, bool>& bound,
                                                       const std::vector<Device>& inputs,
                                                       const std::vector<Device>& outputs,
                                                       const std::map<std::string, bool>& inputOpen)
    {

        std::vector<std::string> out;

        for (const auto& wish : applied)
        {
            const auto namesInput = ! wish.inputDevice.empty() || ! wish.inputDeviceId.empty();
            const auto namesOutput = ! wish.outputDevice.empty() || ! wish.outputDeviceId.empty();

            if (wish.id.empty() || (! namesInput && ! namesOutput))
                continue;

            const auto found = bound.find (wish.id);
            const auto isBound = found != bound.end() && found->second;

            if (! isBound)
            {
                out.push_back (wish.id);
                continue;
            }

            const auto inputGone = namesInput && ! there (applied, wish, true, inputs);
            const auto outputGone = namesOutput && ! there (applied, wish, false, outputs);

            /*  AND A BOUND PORT WHOSE INPUT IS BACK (proofread 2026-12-02): bound
                is the output's word, so a port that kept its output while its
                input was unplugged read as whole the moment the input's
                device was there again, and no rescan opened it. */
            const auto open = inputOpen.find (wish.id);
            const auto inputBack = namesInput && namesOutput && ! inputGone
                                     && open != inputOpen.end() && ! open->second;

            if (inputGone || outputGone || inputBack)
                out.push_back (wish.id);
        }

        return out;
    }

    void PortBinder::rescan()
    {
        rescanWith ({ MidiInputs::availableDevices(), MidiSender::availableDevices(), pluggedSoundDevices() });
    }

    void PortBinder::devicesChanged()
    {
        const auto same = [] (const std::vector<Device>& a, const std::vector<Device>& b)
        {
            return std::equal (a.begin(), a.end(), b.begin(), b.end(), [] (const Device& one, const Device& other)
            {
                return one.name == other.name && one.identifier == other.identifier;
            });
        };

        auto inputsNow = MidiInputs::availableDevices();
        auto outputsNow = MidiSender::availableDevices();

        if (lastLook.has_value() && same (lastLook->first, inputsNow) && same (lastLook->second, outputsNow))
            return;

        rescanWith ({ std::move (inputsNow), std::move (outputsNow), pluggedSoundDevices() });
    }

    void PortBinder::rescanWith (DeviceLists found)
    {
        lastLook = std::make_pair (found.inputs, found.outputs);
        std::vector<PortBound> results;


        const auto was = [] (const std::map<std::string, bool>& kept, const std::string& id)
        {
            const auto remembered = kept.find (id);
            return remembered != kept.end() && remembered->second;
        };

        for (const auto& id : portsToRetry (applied, lastBound, found.inputs, found.outputs, lastInputOpen))
            for (const auto& wish : applied)
                if (wish.id == id)
                {
                    /*  A PORT KEEPS THE SIDE THAT WORKS (audit 2026-12-02, as the
                        header promises): only the other side is closed and
                        opened again. Closing both reopened a working output at
                        every rescan while its input was unplugged - a cue fired
                        in between found no port, and the notes it had sounding
                        were forgotten by the ledger. Which side works is asked
                        of each side (sidesToRetry), not of the one word
                        `bound`, which is the output's. */
                    const auto namesInput = ! wish.inputDevice.empty() || ! wish.inputDeviceId.empty();
                    const auto namesOutput = ! wish.outputDevice.empty() || ! wish.outputDeviceId.empty();
                    const auto inputThere = namesInput && there (applied, wish, true, found.inputs);
                    const auto outputThere = namesOutput && there (applied, wish, false, found.outputs);
                    const auto sides = sidesToRetry (namesInput, namesOutput, was (lastInputOpen, id), was (lastOutputBound, id),
                                                     inputThere, outputThere);

                    if (sides != RetrySides::both)
                    {
                        const auto keptOutput = sides == RetrySides::input;
                        auto half = wish;

                        if (! inputThere && ! wish.inputDeviceId.empty())
                            half.inputDevice.clear();

                        if (! outputThere && ! wish.outputDeviceId.empty())
                            half.outputDevice.clear();

                        if (keptOutput)
                        {
                            half.outputDevice.clear();
                            half.outputDeviceId.clear();
                            inputs.close (id);
                        }
                        else
                        {
                            half.inputDevice.clear();
                            half.inputDeviceId.clear();
                            outputs.unbind (id);
                        }

                        auto result = bindOne (half);

                        if (keptOutput)
                        {
                            //  The output never moved: still bound, still the device it was.
                            result.binding.bound = true;
                            result.binding.deviceId = wish.outputDeviceId;
                            result.outputMatched = wish.outputDeviceId;
                            result.outputBound = true;
                        }
                        else
                        {
                            //  The input never moved: still open, whatever came of the output.
                            result.inputMatched = wish.inputDeviceId;
                            result.inputOpen = true;
                        }

                        results.push_back (std::move (result));
                        continue;
                    }

                    /*  AND NEVER ONTO THE TWIN: a side whose own device is away is
                        asked for by its identifier alone. */
                    auto own = wish;

                    if (namesInput && ! inputThere && ! wish.inputDeviceId.empty())
                        own.inputDevice.clear();

                    if (namesOutput && ! outputThere && ! wish.outputDeviceId.empty())
                        own.outputDevice.clear();

                    release (id);
                    results.push_back (bindOne (own));
                }

        remember (results);

        {
            const std::lock_guard<std::mutex> lock { mailbox };

            for (auto& result : results)
                finished.push_back (std::move (result));

            scanned = std::move (found);
        }

        if (! results.empty())
            anyFinished.store (true, std::memory_order_release);

        anyScanned.store (true, std::memory_order_release);
    }

    std::optional<PortBinder::DeviceLists> PortBinder::takeDevices()
    {
        if (! anyScanned.exchange (false, std::memory_order_acq_rel))
            return std::nullopt;

        const std::lock_guard<std::mutex> lock { mailbox };
        return std::exchange (scanned, std::nullopt);
    }

    std::vector<PortBound> PortBinder::take()
    {
        if (! anyFinished.exchange (false, std::memory_order_acq_rel))
            return {};

        const std::lock_guard<std::mutex> lock { mailbox };
        return std::exchange (finished, {});
    }
}

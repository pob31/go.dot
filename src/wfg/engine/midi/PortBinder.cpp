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

#include <wfg/engine/command/Command.h>
#include <wfg/engine/command/CommandRegistry.h>
#include <wfg/engine/midi/MidiInputs.h>
#include <wfg/engine/midi/MidiSender.h>
#include <wfg/engine/midi/MidiService.h>

#include <algorithm>
#include <string_view>
#include <utility>

namespace wfg::midi
{
    PortBinder::PortBinder (MidiInputs& inputsToUse, MidiSender& outputsToUse) noexcept
        : inputs (inputsToUse), outputs (outputsToUse)
    {
    }

    //==========================================================================
    PortBound PortBinder::bindOne (const LookedFor& wish)
    {
        PortBound out;
        out.id = wish.id;

        std::vector<std::string> troubles;

        /*  A DEVICE ASKED FOR BY ITS IDENTIFIER ALONE, and not here (audit
            2026-12-27, process-1): said by the name the show has for it. With the
            name taken off it was not asked for at all, and a port whose cable
            had come out had nothing to say. */
        const auto sayWhich = [&troubles] (const std::string& others, const std::string& why)
        {
            troubles.push_back (others.empty() ? why : others);
        };

        /*  THE INPUT SIDE, AND IT IS OPENED AS THE PORT: what arrives is
            stamped with the show's own word for the cable, so a trigger names
            "Lights" and goes on firing when somebody moves the interface to
            another socket. */
        if (! wish.inputDevice.empty() || ! wish.inputDeviceId.empty())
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
                sayWhich (wish.inputWhy, why);
            }
        }

        if (! wish.outputDevice.empty() || ! wish.outputDeviceId.empty())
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
                sayWhich (wish.outputWhy, why);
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
        const auto results = bindThese (wishes, wishes);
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
        if (wishes == handed && pickedNow.empty())
            return false;

        handed = wishes;

        const std::lock_guard<std::mutex> lock { mailbox };
        wanted = std::move (wishes);
        wantedAgain.insert (pickedNow.begin(), pickedNow.end());
        pickedNow.clear();
        ++wantedSeq;
        return true;
    }

    bool PortBinder::sameSide (const PortWish& was, const PortWish& now, bool output, const std::string& onId)
    {
        const auto& wasId = output ? was.outputDeviceId : was.inputDeviceId;
        const auto& nowId = output ? now.outputDeviceId : now.inputDeviceId;

        return (output ? was.outputDevice == now.outputDevice : was.inputDevice == now.inputDevice)
                 && (wasId == nowId || (wasId.empty() && nowId == onId));
    }

    void PortBinder::picked (const std::string& portId, bool output)
    {
        pickedNow.insert ({ portId, output });
    }

    void PortBinder::rebind()
    {
        std::vector<PortWish> target;
        Sides again;

        {
            const std::lock_guard<std::mutex> lock { mailbox };

            if (wantedSeq == appliedSeq)
                return;

            target = wanted;
            again = std::exchange (wantedAgain, {});
            appliedSeq = wantedSeq;
        }

        const auto find = [] (const std::vector<PortWish>& in, const std::string& id)
        {
            return std::find_if (in.begin(), in.end(),
                                 [&id] (const PortWish& wish) { return wish.id == id; });
        };

        //  A side put on another device, or on nothing and picked again (`picked`).
        const auto isAnew = [this, &again] (const PortWish& was, const PortWish& now, bool output)
        {
            const auto& sides = output ? lastOutputBound : lastInputOpen;
            const auto state = sides.find (now.id);
            const auto& ids = output ? lastOutputId : lastInputId;
            const auto on = ids.find (now.id);
            const auto same = sameSide (was, now, output, on != ids.end() ? on->second : std::string {});

            return ! same || (again.count ({ now.id, output }) > 0 && (state == sides.end() || ! state->second));
        };

        std::vector<PortBound> results;
        std::vector<PortWish> opening;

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
            else
            {
                const auto inputAnew = isAnew (was, *now, false);
                const auto outputAnew = isAnew (was, *now, true);

                if (inputAnew || outputAnew)
                    release (was.id);

                //  What such a side was on says nothing of what it is to be on.
                if (inputAnew)
                    lastInputId.erase (was.id);

                if (outputAnew)
                    lastOutputId.erase (was.id);
            }
        }

        //  Then opened: what changed, and what is new.
        for (const auto& wish : target)
        {
            if (wish.id.empty())
                continue;

            const auto was = find (applied, wish.id);

            if (was == applied.end() || isAnew (*was, wish, false) || isAnew (*was, wish, true))
                opening.push_back (wish);
        }

        for (auto& result : bindThese (asOpen (target), opening))
            results.push_back (std::move (result));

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
                lastInputId.erase (result.id);
                lastOutputId.erase (result.id);
            }
            else
            {
                lastBound[result.id] = result.binding.bound;
                lastInputOpen[result.id] = result.inputOpen;
                lastOutputBound[result.id] = result.outputBound;

                //  One that found nothing leaves what it was on, which is what it is looked for by.
                if (! result.inputMatched.empty())
                    lastInputId[result.id] = result.inputMatched;

                if (! result.outputMatched.empty())
                    lastOutputId[result.id] = result.outputMatched;
            }
        }
    }

    std::vector<PortWish> PortBinder::asOpen (std::vector<PortWish> ports) const
    {
        for (auto& wish : ports)
        {
            if (const auto on = lastInputId.find (wish.id); on != lastInputId.end())
                wish.inputDeviceId = on->second;

            if (const auto on = lastOutputId.find (wish.id); on != lastOutputId.end())
                wish.outputDeviceId = on->second;
        }

        return ports;
    }

    //==========================================================================
    namespace
    {
        /*  WHICH PORTS ARE LOOKED FOR FIRST: those that know their devices, and then
            those that go by a name alone (second reading, 2026-12-28). Two ports put
            on one device on purpose, one of them picked again since and its
            identifier not written down yet: opened first, by the name, it made the
            device another port's for the one whose identifier was an old one, and
            that one stayed dead. */
        bool knowsItsDevices (const PortWish& wish)
        {
            return (wish.inputDevice.empty() || ! wish.inputDeviceId.empty())
                && (wish.outputDevice.empty() || ! wish.outputDeviceId.empty());
        }

        std::vector<PortWish> knownFirst (std::vector<PortWish> ports)
        {
            std::stable_partition (ports.begin(), ports.end(), knowsItsDevices);
            return ports;
        }
    }

    LookedFor PortBinder::lookedForBy (const std::vector<PortWish>& all, PortWish asked, const std::vector<Device>& inputs,
                                       const std::vector<Device>& outputs, const Beside& beside, bool places)
    {
        LookedFor wish { std::move (asked), {}, {} };

        const auto side = [&all, &wish, places] (std::string PortWish::* name, std::string PortWish::* id, std::string& why,
                                                 const std::vector<Device>& devices,
                                                 const std::map<std::string, std::vector<std::string>>& others)
        {
            if ((wish.*name).empty() || (wish.*id).empty()
                  || std::any_of (devices.begin(), devices.end(), [&] (const Device& device)
                                  { return PortTable::isIts (device, wish.*name, wish.*id, places); }))
                return;

            const auto known = others.find (wish.id);

            const auto anotherUnit = [&] (const Device& device)
            {
                return std::any_of (all.begin(), all.end(), [&] (const PortWish& other)
                                    { return other.id != wish.id && PortTable::isIts (device, other.*name, other.*id, places); })
                         || (known != others.end()
                               && std::find (known->second.begin(), known->second.end(), device.identifier) != known->second.end());
            };

            const auto named = [&] (const Device& device) { return device.name == wish.*name; };

            const auto nameHere = std::any_of (devices.begin(), devices.end(), named);

            //  By its name, unless that is another unit's, or nobody's now that they are numbered anew.
            if (nameHere
                  && std::none_of (devices.begin(), devices.end(), [&] (const Device& device) { return named (device) && anotherUnit (device); }))
                return;

            /*  ITS OWN IN ANOTHER SOCKET, where that can be known (proofread
                2026-12-28, C1): the one of its make that was not there beside
                it. Windows numbers two of a make as it lists them, "X" and
                "X-2", so its own can come back under the other's name. Or, its
                own not seen since Go.dot started, the only one of its make that
                is no other port's (05-network 6): it was left dead beside it. */
            if (known != others.end() || nameHere)
            {
                const Device* own = nullptr;
                auto several = false;

                for (const auto& device : devices)
                    if (sameMake (device.name, wish.*name) && ! anotherUnit (device))
                    {
                        several = own != nullptr;
                        own = &device;
                    }

                if (own != nullptr && ! several)
                {
                    wish.*id = own->identifier;
                    return;
                }
            }

            if (! nameHere)
                return;

            /*  WHAT IS HERE OF ITS NAME IS SAID, and whether picking it again would
                put the port there (second reading 2026-12-28): not where another
                port is on it, nor where there are several. */
            const auto isOn = [&] (const PortWish& other)
            {
                return other.id != wish.id && std::any_of (devices.begin(), devices.end(), [&] (const Device& device)
                                                           { return named (device) && PortTable::isIts (device, other.*name, other.*id, places); });
            };

            const auto user = std::find_if (all.begin(), all.end(), isOn);

            if (user != all.end())
                why = PortTable::othersAreHere (wish.*name, user->label.empty() ? user->id : user->label);
            else if (std::count_if (devices.begin(), devices.end(), named) > 1)
                why = PortTable::othersAreHere (wish.*name, {});
            else
                why = PortTable::anotherIsHere (wish.*name);

            (wish.*name).clear();

            //  By its identifier alone, then; but not by a place that another device has taken.
            if (std::any_of (devices.begin(), devices.end(), [&] (const Device& device) { return device.identifier == wish.*id; }))
                wish.*id = "-";
        };

        side (&PortWish::inputDevice, &PortWish::inputDeviceId, wish.inputWhy, inputs, beside.inputs);
        side (&PortWish::outputDevice, &PortWish::outputDeviceId, wish.outputWhy, outputs, beside.outputs);
        return wish;
    }

    namespace
    {
        //  The names each port was looked for by, which its identifiers are written down against (audit 2027-01-02, C33).
        void sayWhatFor (std::vector<PortBound>& results, const std::vector<PortWish>& wishes)
        {
            for (auto& result : results)
                for (const auto& wish : wishes)
                    if (wish.id == result.id)
                    {
                        result.inputFor = wish.inputDevice;
                        result.outputFor = wish.outputDevice;
                    }
        }
    }

    std::vector<PortBound> PortBinder::bindThese (const std::vector<PortWish>& all, const std::vector<PortWish>& opening)
    {
        if (opening.empty())
            return {};

        const auto inputsNow = MidiInputs::availableDevices();
        const auto outputsNow = MidiSender::availableDevices();
        auto ports = all;
        noteBeside (ports, inputsNow, outputsNow, beside);

        auto results = openInTurn (ports, opening, inputsNow, outputsNow, beside,
                                   [this] (const LookedFor& lookedFor) { return bindOne (lookedFor); });

        /*  AND WHAT IS BESIDE EACH NOW THAT IT IS ON ITS DEVICE (second reading
            2026-12-28): one just chosen had no identifier to be known by before,
            and pulled out before the next look, it went onto its twin. */
        noteBeside (ports, inputsNow, outputsNow, beside);

        sayWhatFor (results, all);
        return results;
    }

    std::vector<PortBound> PortBinder::openInTurn (std::vector<PortWish>& ports, const std::vector<PortWish>& opening,
                                                   const std::vector<Device>& inputs, const std::vector<Device>& outputs, const Beside& beside,
                                                   const std::function<PortBound (const LookedFor&)>& openOne, bool places)
    {
        std::vector<PortBound> results;

        //  As `ports` has them: the identifier a port was last on is there, and not in what the show says.
        std::vector<PortWish> inTurn;

        for (const auto& asked : opening)
            for (const auto& wish : ports)
                if (! wish.id.empty() && wish.id == asked.id)
                {
                    inTurn.push_back (wish);
                    break;
                }

        for (const auto& asked : knownFirst (std::move (inTurn)))
            for (const auto& wish : ports)
                if (wish.id == asked.id)
                {
                    results.push_back (openOne (lookedForBy (ports, wish, inputs, outputs, beside, places)));
                    nowOn (ports, results.back());
                    break;
                }

        return results;
    }

    void PortBinder::nowOn (std::vector<PortWish>& all, const PortBound& found)
    {
        const auto side = [&all, &found] (std::string PortWish::* id, const std::string& matched)
        {
            const auto own = std::find_if (all.begin(), all.end(), [&found] (const PortWish& wish) { return wish.id == found.id; });

            if (matched.empty() || own == all.end())
                return;

            //  Two ports put on one device move with it together: neither is another's to the other.
            const auto before = (*own).*id;

            for (auto& wish : all)
                if (wish.id == found.id || (! before.empty() && wish.*id == before))
                    wish.*id = matched;
        };

        side (&PortWish::inputDeviceId, found.inputMatched);
        side (&PortWish::outputDeviceId, found.outputMatched);
    }

    void PortBinder::noteBeside (const std::vector<PortWish>& all, const std::vector<Device>& inputsNow,
                                 const std::vector<Device>& outputsNow, Beside& beside, bool places)
    {
        const auto side = [places] (const std::string& port, const std::string& name, const std::string& id,
                                    const std::vector<Device>& devices, std::map<std::string, std::vector<std::string>>& into)
        {
            const auto own = std::find_if (devices.begin(), devices.end(),
                                           [&] (const Device& device) { return PortTable::isIts (device, name, id, places); });

            if (own == devices.end())
                return;

            auto& seen = into[port];

            /*  KEPT FROM ONE LOOK TO THE NEXT (proofread 2026-12-28, C1): a twin
                away while this one is there is still another unit when it is back.
                On Linux an identifier is a place, which the next device to come
                takes, so there only the last look counts, and only those of its
                name, which nothing numbers anew there. */
            if (places)
                seen.clear();

            std::erase (seen, id);

            /*  WHATEVER WAS THERE BESIDE IT, by any name. Asked for its own name
                only, Windows never had one - its twin is "X-2" there - and the
                port of an interface pulled out went onto the other. */
            for (const auto& device : devices)
                if (device.identifier != id && (! places || device.name == own->name)
                      && std::find (seen.begin(), seen.end(), device.identifier) == seen.end())
                    seen.push_back (device.identifier);
        };

        for (const auto& wish : all)
        {
            side (wish.id, wish.inputDevice, wish.inputDeviceId, inputsNow, beside.inputs);
            side (wish.id, wish.outputDevice, wish.outputDeviceId, outputsNow, beside.outputs);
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
        /*  WHETHER A PORT'S DEVICE IS IN THE LIST (audits 2026-12-26, B48, and
            2026-12-27, process-3): by the identifier it was bound by, and by the
            name only where it has none. By either, a twin - one the show uses or
            one it does not - answered for the interface unplugged, whose port
            kept a dead handle and was not opened again when it came back. */
        bool there (const PortWish& wish, bool input, const std::vector<Device>& devices, bool places = identifiersArePlaces)
        {
            const auto& id = input ? wish.inputDeviceId : wish.outputDeviceId;
            const auto& name = input ? wish.inputDevice : wish.outputDevice;

            return std::any_of (devices.begin(), devices.end(), [&] (const Device& device)
                                { return id.empty() ? ! name.empty() && device.name == name : PortTable::isIts (device, name, id, places); });
        }
    }

    std::vector<std::string> PortBinder::portsToRetry (const std::vector<PortWish>& applied,
                                                       const std::map<std::string, bool>& bound,
                                                       const std::vector<Device>& inputs,
                                                       const std::vector<Device>& outputs,
                                                       const std::map<std::string, bool>& inputOpen, bool places)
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

            const auto inputGone = namesInput && ! there (wish, true, inputs, places);
            const auto outputGone = namesOutput && ! there (wish, false, outputs, places);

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
        auto held = asOpen (applied);
        noteBeside (held, found.inputs, found.outputs, beside);

        const auto was = [] (const std::map<std::string, bool>& kept, const std::string& id)
        {
            const auto remembered = kept.find (id);
            return remembered != kept.end() && remembered->second;
        };

        const auto retry = portsToRetry (held, lastBound, found.inputs, found.outputs, lastInputOpen);
        std::vector<std::string> inTurn;

        for (const auto& wish : knownFirst (held))
            if (std::find (retry.begin(), retry.end(), wish.id) != retry.end())
                inTurn.push_back (wish.id);

        for (const auto& id : inTurn)
            for (const auto& wish : held)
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
                    const auto inputThere = namesInput && there (wish, true, found.inputs);
                    const auto outputThere = namesOutput && there (wish, false, found.outputs);

                    //  Never onto the twin, and by the name where the interface has moved.
                    const auto lookedFor = lookedForBy (held, wish, found.inputs, found.outputs, beside);
                    const auto sides = sidesToRetry (namesInput, namesOutput, was (lastInputOpen, id), was (lastOutputBound, id),
                                                     inputThere, outputThere);

                    if (sides != RetrySides::both)
                    {
                        const auto keptOutput = sides == RetrySides::input;
                        auto half = lookedFor;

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
                            result.outputKept = true;
                        }
                        else
                        {
                            //  The input never moved: still open, whatever came of the output.
                            result.inputMatched = wish.inputDeviceId;
                            result.inputOpen = true;
                            result.inputKept = true;
                        }

                        nowOn (held, result);
                        results.push_back (std::move (result));
                        continue;
                    }

                    release (id);
                    results.push_back (bindOne (lookedFor));
                    nowOn (held, results.back());
                }

        //  And what is beside each now, as `bindThese` has it: two of a model come on together at one look.
        noteBeside (held, found.inputs, found.outputs, beside);
        sayWhatFor (results, held);
        remember (results);

        {
            const std::lock_guard<std::mutex> lock { mailbox };

            for (auto& result : results)
                finished.push_back (std::move (result));

            scanned = std::move (found);
        }

        //  The lists first: what a port says (`stuckFor` in tree/ParameterTree.cpp) is read against them.
        anyScanned.store (true, std::memory_order_release);

        if (! results.empty())
            anyFinished.store (true, std::memory_order_release);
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

    //==========================================================================
    void hearPicks (CommandRegistry& registry, PortBinder& binder)
    {
        const auto* plain = registry.find ("node.set");

        if (plain == nullptr)
            return;

        auto wrapped = *plain;
        wrapped.handler = [&binder, before = plain->handler] (CommandContext& context, const std::vector<osc::Value>& args)
        {
            auto outcome = before (context, args);

            constexpr std::string_view prefix = "/godot/port/";

            if (outcome.applied && args.size() > 1 && args[0].isString() && args[1].isString() && ! args[1].getString().empty()
                  && args[0].getString().rfind (prefix, 0) == 0)
            {
                const std::string_view rest = std::string_view (args[0].getString()).substr (prefix.size());
                const auto slash = rest.find ('/');
                const auto row = slash == std::string_view::npos ? std::string_view {} : rest.substr (slash + 1);

                if (row == "inputDevice" || row == "outputDevice")
                    binder.picked (std::string (rest.substr (0, slash)), row == "outputDevice");
            }

            return outcome;
        };

        registry.add (std::move (wrapped));
    }
}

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

/*  A DECLARED MIDI PORT PUT ON ITS DEVICES - WHEN THE SHOW OPENS, AND AGAIN
    WHEN SOMEBODY CHANGES IT WHILE THE SHOW RUNS.

    Found by the author on 2026-09-25, with the D700 on the desk: two ports
    added in the MIDI tab, both halves of each set to the D700, and both read
    "unbound" for as long as the session lasted - with no sentence, because
    nothing had failed. Nothing had been tried. A port was put on its device
    once, as the show opened, and never again (Phase 6's M-B debt).

    THREE THREADS, EACH DOING ONLY WHAT IT MAY.
    - The TICK thread reads the document, so it says what the show now wants
      (`want`), and later takes what came of it (`take`) into the port table
      the tree and the surfaces read. It never opens a device: enumerating
      MIDI devices blocks for milliseconds on Windows, and GO never blocks.
    - The MESSAGE thread opens and closes devices (`rebind`), as it did at
      start, where the same work has always run.
    - The mailbox between them is two vectors under one short lock.

    ONLY WHAT CHANGED IS TOUCHED. A port whose devices are what they were
    keeps its open device, so renaming a port or editing another one never
    drops a byte on the wire. What changed is closed first, all of it, and
    opened second - two ports swapping devices would otherwise each find the
    other's device still held, and Windows MIDI is one program, one owner.

    THE IDENTIFIER MATCHED IS NOT WRITTEN BACK HERE, which the tick thread does
    as it takes what came of a binding (audit 2027-01-02, C33): a device chosen
    in the window had none in the show until the next start, and with two of a
    make that start went by the name alone, onto the other port's. Written down,
    it is the same wish (`sameSide`), and the device stays open.
*/

#pragma once

#include <wfg/engine/midi/PortTable.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace wfg
{
    class CommandRegistry;
}

namespace wfg::midi
{
    class MidiInputs;
    class MidiSender;

    /** What the show says one port should be put on. */
    struct PortWish
    {
        std::string id;
        std::string label;            ///< the port's name, for the sentences
        std::string inputDevice;
        std::string inputDeviceId;
        std::string outputDevice;
        std::string outputDeviceId;

        /** The same devices: a port whose only change is its name is not reopened. */
        bool sameDevices (const PortWish& other) const noexcept
        {
            return inputDevice == other.inputDevice && inputDeviceId == other.inputDeviceId
                && outputDevice == other.outputDevice && outputDeviceId == other.outputDeviceId;
        }

        bool operator== (const PortWish&) const = default;
    };

    /*  WHAT A PORT IS LOOKED FOR BY (`PortBinder::lookedForBy`), and for a side whose
        name was taken off, what it says: its own is out, and what is here of its
        name is not it. */
    struct LookedFor : PortWish
    {
        std::string inputWhy, outputWhy;
    };

    /** What came of one port. */
    struct PortBound
    {
        std::string id;
        PortTable::Binding binding;
        std::string inputMatched;     ///< the identifiers found, for the caller to write down
        std::string outputMatched;
        std::string inputFor;         ///< and the names they were found for: the show may have another by now
        std::string outputFor;
        bool gone = false;            ///< the show no longer declares it: forget it
        bool inputOpen = false;       ///< each side as it came out, for the next rescan:
        bool outputBound = false;     ///< `binding.bound` is one word for the two
        bool inputKept = false;       ///< and a side that was not touched: what it says is who was there is still there
        bool outputKept = false;
    };

    class PortBinder
    {
    public:
        PortBinder (MidiInputs& inputs, MidiSender& outputs) noexcept;

        /*  At start, on the thread that opens devices, before the tick thread
            runs: every port put on its devices now, and remembered as done -
            with the identifiers matched, which the caller must write into the
            document as `inputDeviceId` / `outputDeviceId`. */
        std::vector<PortBound> bindAll (const std::vector<PortWish>& wishes);

        /*  TICK THREAD: what the show declares now. True when it differs from
            the last thing handed over, or a device was picked since - which is
            when the caller asks the message thread to `rebind`. */
        bool want (std::vector<PortWish> wishes);

        /*  TICK THREAD: a port's device was picked, whether or not it is the one it
            had (second reading 2026-12-28). For a side that is on nothing, the
            same device picked again is the one of its name that is here (namespace
            draft §204, BYZ); and the document says nothing of it where the port's
            identifier was not written down yet. A side that is on its device is
            left alone. `hearPicks` calls it. */
        void picked (const std::string& portId, bool output);

        /*  WHETHER A SIDE IS ASKED FOR WHAT IT WAS, the identifier of what it is on
            (`onId`) written down since it was chosen among the same. */
        static bool sameSide (const PortWish& was, const PortWish& now, bool output, const std::string& onId);

        /** TICK THREAD: whether a pick waits for `want`, which a show that did not change would not ask. */
        bool pickWaits() const noexcept { return ! pickedNow.empty(); }

        /** MESSAGE THREAD: the ports whose devices changed, closed and opened again. */
        void rebind();

        /*  TICK THREAD: what `rebind` finished since the last time, for the
            port table. Empty, with no lock taken, on every tick nothing did. */
        std::vector<PortBound> take();

        /*  MESSAGE THREAD, on `midi.rescan` (namespace draft §64): this
            machine's devices listed again, and the ports `portsToRetry` names
            closed and opened again - one with no device finds the device
            plugged in since, one whose device has gone says so. What came of
            it reaches the tick thread through `take`, and the lists through
            `takeDevices`. */
        void rescan();

        /*  MESSAGE THREAD, WHEN THE SYSTEM SAYS ITS MIDI DEVICES CHANGED
            (audit 2026-12-24, A40; namespace draft §186, BWJ). An interface
            unplugged and plugged back between two looks was in the list at
            both, so `portsToRetry` left its port alone - bound, by a handle to
            a device that had gone: dead, and shown as bound, until somebody
            rescanned while it was out and again once it was back. The system
            tells JUCE when the list changes, and that is the look that was
            missing: one as the device goes, which lets go of its port and says
            so, and one as it returns, which opens it.

            Only when the lists really differ from the last look's: opening a
            port can itself be announced as a change on some systems, and a
            port that would not open must not have that ask for the next try.
            The rule is still `portsToRetry`'s - a cable that works is never
            closed - so this is a rescan nobody had to ask for, and nothing
            else. */
        void devicesChanged();

        /** What one look found. */
        struct DeviceLists
        {
            std::vector<Device> inputs, outputs;

            /*  And what Windows says is plugged in and working (midi/
                MidiService.h): read in the same look, on the same thread. */
            std::vector<std::string> plugged;
        };

        /*  TICK THREAD: the lists the last `rescan` found, once; nothing, with
            no lock taken, while none has finished. */
        std::optional<DeviceLists> takeDevices();

        /*  WHICH PORTS A RESCAN TRIES AGAIN - the whole rule, with no device
            opened, so a test can hand it lists. A port that is not bound and
            names a device; and a bound one one of whose devices is gone: by the
            identifier it is open on, and by the name only where it has none
            (audit 2026-12-27, process-3) - its handle is dead whatever else has
            that name, and once let go of it is looked for by the name. A bound
            port whose device is there is never touched, so a rescan in the
            middle of a show drops no byte on a working cable - not even when a
            second device of the same name has been plugged in beside it. */
        static std::vector<std::string> portsToRetry (const std::vector<PortWish>& applied,
                                                      const std::map<std::string, bool>& bound,
                                                      const std::vector<Device>& inputs,
                                                      const std::vector<Device>& outputs,
                                                      const std::map<std::string, bool>& inputOpen = {},
                                                      bool places = identifiersArePlaces);

        /*  WHICH SIDE OF A PORT IT TRIES AGAIN IS TRIED (proofread 2026-12-02),
            said apart so a test can ask with no device opened. A port that
            names both and holds one of them on a device that is there keeps
            that side and tries the other alone: a rescan never closes a cable
            that works. That was true only of a port marked bound, and `bound`
            is the output's word - so with the output unplugged and the input
            working, the first rescan kept the input and every one after it
            closed and reopened it, a trigger or a frame of timecode arriving
            meanwhile lost. `portsToRetry` takes the inputs known open for the
            other half of it: a bound port whose input came back is tried, for
            that input alone. */
        /*  WHAT A PORT IS LOOKED FOR BY, the one rule for a start, an edit and a
            rescan (audits 2026-12-26, B48, and 2026-12-27, process-1 and -2): its
            identifiers first; and by its names when they are gone, which finds
            an interface moved to another socket - but NEVER A DEVICE ANOTHER
            PORT IS BOUND TO, nor one that was here beside this port's own
            (`beside`), which is another unit of the same make. Where one of that
            make is here that was not, it is this port's own in another socket,
            and is asked for by the identifier it has there; so is the only one
            that is no other port's. Otherwise such a side comes back with its
            name taken off: asked for by its identifier alone, it is found when
            its own device is back, and says until then that it is not here.

            `places`, here and below, is `midi::identifiersArePlaces`, passed in
            by a test. */
        struct Beside
        {
            std::map<std::string, std::vector<std::string>> inputs, outputs;       ///< by port, the identifiers seen
        };

        /*  Every device there beside each port's own, added to what was seen
            there before: a unit away for a moment is another one still. */
        static void noteBeside (const std::vector<PortWish>& all, const std::vector<Device>& inputs,
                                const std::vector<Device>& outputs, Beside& beside, bool places = identifiersArePlaces);

        static LookedFor lookedForBy (const std::vector<PortWish>& all, PortWish wish, const std::vector<Device>& inputs,
                                      const std::vector<Device>& outputs, const Beside& beside, bool places = identifiersArePlaces);

        /*  EVERY ONE OF `opening`, IN TURN, each looked for as `lookedForBy` says
            and handed to `openOne` - WHAT ONE HAS FOUND BEING ANOTHER'S FOR THE
            NEXT (proofread 2026-12-28, 05-network 6), written into `ports`.
            Compared with the identifiers as they stood before, two ports whose
            identifiers were both of another day both opened the one interface
            that was on, and both wrote it down. */
        static std::vector<PortBound> openInTurn (std::vector<PortWish>& ports, const std::vector<PortWish>& opening,
                                                  const std::vector<Device>& inputs, const std::vector<Device>& outputs, const Beside& beside,
                                                  const std::function<PortBound (const LookedFor&)>& openOne,
                                                  bool places = identifiersArePlaces);

        enum class RetrySides { both, input, output };

        static RetrySides sidesToRetry (bool namesInput, bool namesOutput, bool inputOpen, bool outputBound,
                                        bool inputThere, bool outputThere) noexcept;

    private:
        /*  Every one of `opening`, each looked for as `lookedForBy` says among
            the devices of this machine now. */
        std::vector<PortBound> bindThese (const std::vector<PortWish>& all, const std::vector<PortWish>& opening);
        PortBound bindOne (const LookedFor& wish);

        //  What a port has found, written into the list the next is looked for with.
        static void nowOn (std::vector<PortWish>& all, const PortBound& found);
        void release (const std::string& portId);

        MidiInputs& inputs;
        MidiSender& outputs;

        std::mutex mailbox;
        std::vector<PortWish> wanted;         // under `mailbox`
        std::uint64_t wantedSeq = 0;          // under `mailbox`
        std::vector<PortBound> finished;      // under `mailbox`
        std::atomic<bool> anyFinished { false };
        std::optional<DeviceLists> scanned;   // under `mailbox`
        std::atomic<bool> anyScanned { false };

        //  A side of a port: its identifier, and whether it is the output.
        using Sides = std::set<std::pair<std::string, bool>>;
        Sides wantedAgain;                    // under `mailbox`: the sides picked since the last rebinding

        std::vector<PortWish> handed;         // the tick thread's own
        Sides pickedNow;                      // the tick thread's own
        std::vector<PortWish> applied;        // the message thread's own
        std::uint64_t appliedSeq = 0;         // the message thread's own
        std::map<std::string, bool> lastBound; // the message thread's own: what each port came to
        std::map<std::string, bool> lastInputOpen;   // and each side of it, apart
        std::map<std::string, bool> lastOutputBound;

        /*  WHAT EACH SIDE IS OPEN ON, OR WAS LAST, which after an edit is not what
            the show says: the identifier is written down at the next start only.
            Kept while the device is out (second reading 2026-12-28): forgotten
            then, a port whose device was chosen since the show was opened had its
            name alone to be looked for by, and went onto the twin. Until the side
            is put on another device. */
        std::map<std::string, std::string> lastInputId, lastOutputId;

        //  `ports` with those identifiers.
        std::vector<PortWish> asOpen (std::vector<PortWish> ports) const;
        Beside beside;

        //  The message thread's own: what came of each port, remembered for the next rescan.
        void remember (const std::vector<PortBound>& results);

        //  And the lists the last look found, for `devicesChanged`; none before the first.
        std::optional<std::pair<std::vector<Device>, std::vector<Device>>> lastLook;
        void rescanWith (DeviceLists found);
    };

    /*  `node.set` HEARD BY THE BINDER as well: a port's `inputDevice` or
        `outputDevice` set to a device, though to the one it had, is `picked`. */
    void hearPicks (CommandRegistry& registry, PortBinder& binder);
}

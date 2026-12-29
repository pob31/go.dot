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
    The boxes this show talks to, as a list somebody can read and edit.

    One row per declared device, which in the document is a Mount. The word in
    the window is DEVICE because that is what it is to an operator - a lighting
    desk at an address, a processor on the show LAN - and `mount` is what the
    engine calls the thing that holds its address space. They are one object;
    the plainer word won.

    A DEVICE EITHER DESCRIBES ITSELF OR IT DOES NOT, and that is the only kind
    there is. A described one shipped with an OSCQuery namespace file: its nodes
    are known, so a cue aimed at one is checked before the show and the value is
    coerced to the declared type. An opaque one is a desk somebody typed an
    address into: nothing is published under its prefix and the value goes out
    exactly as it was written. The second is the ordinary case and is what the
    window makes (PRD §3.22).

    WHAT A CUE CARRIES IS THE WHOLE ADDRESS, prefix included, and that is why
    `retarget` exists. Aiming a cue at another device is not a field somebody
    sets: it is a rewrite of the address the cue already holds, swapping the
    leading segment for the new device's. One truth in the file - the address -
    rather than an address and a pointer that can disagree with it.

    A DEVICE MAY ANSWER AT SEVERAL ROOTS. A DiGiCo S21 reached directly speaks
    `/channel/…`, `/console/…` and `/digico/…`, with nothing above them, so its
    `prefix` row holds all three separated by spaces. Which one an address
    matched is `wfg::tree::prefixMatchLength`'s answer - THE ENGINE'S OWN
    FUNCTION, called here rather than restated, because a menu that worked out
    the device differently from the engine that sends the message would name
    one box and write to another. It was restated once and they disagreed.

    std only, and a pure reading: it takes the snapshot the window already holds
    and answers with plain strings, so every rule here is tested with no window,
    no engine and no network.
*/

#include <string>
#include <utility>
#include <vector>

namespace wfg::tree { class TreeSnapshot; }

namespace wfg::client::model
{
    struct DeviceRow
    {
        std::string id;

        /** What the show calls it. Empty is ordinary; `label()` covers it. */
        std::string name;

        /*  The addresses this device answers at, as the row spells them:
            "/desk", or "/channel /console /digico" for a desk with several
            roots. `prefixes()` splits it. */
        std::string prefix;

        /** The roots, split. Empty for a device nobody has finished writing. */
        std::vector<std::string> prefixes() const;

        /** The first root, which is what a rewrite puts in front. */
        std::string firstPrefix() const;

        std::string host;
        int queryPort = 0;          ///< where it answers OSCQuery; nought for nowhere (§56, §76)

        /*  ITS OTHER MACHINE, when it is two (namespace draft §208): a main
            processor and its backup. Empty for a device that is one machine.
            `leader` is the one reached now, as host:port, and is not the
            show's: it is what the engine says the two machines are doing. */
        std::string secondHost;
        std::string leader;

        /** Of a device that is two machines, the host that leads and the other one. */
        std::string leadingHost() const
        {
            const auto colon = leader.rfind (':');
            return secondHost.empty() || leader.empty() ? host : leader.substr (0, colon);
        }

        std::string followingHost() const
        {
            return secondHost.empty() ? std::string {} : (leadingHost() == secondHost ? host : secondHost);
        }

        /** Zero means the document declares none, which is a device that cannot work. */
        int port = 0;

        /** Whether what it sends is accepted, and whether it is sent to. */
        bool rx = false;
        bool tx = true;

        /** Whether what one tick sends it leaves as one bundle (namespace draft 45). */
        bool bundles = false;
        int perTick = 20;           ///< datagrams it is given a tick (namespace draft §88, AUT)

        /** Empty for an opaque device, which is most of them. */
        std::string namespaceFile;

        /** How many messages have left for it since the show opened. */
        int sent = 0;

        /*  How many reports it has been heard making (O.8), and what Go.dot's
            LISTEN on its OSCQuery socket is doing (O.10): off, connecting,
            listening, unsupported or unreachable - the engine's words. */
        int heard = 0;
        std::string listen = "off";

        /*  Why the engine cannot use it as declared, in the engine's own
            sentence, and empty when it can. Never rewritten here: a client that
            invented its own words for a refusal would be a second place for
            them to be wrong. */
        std::string problem;

        /*  WHAT DOH! DOES WITH WHAT A CUE SENT HERE (PRD §3.32, the author,
            2026-10-01): "leave" - to its operator, the default for every
            device - or "takeBack". */
        std::string doh { "leave" };

        /*  ITS GENERAL GO-BACK COMMAND for Doh! (2026-10-03, OV-OX): what takes
            back a cue sent here that nothing reads back, unless the cue has
            its own - an address and a value, as a cue's rows spell them. Empty
            leaves each cue to the previous command. */
        std::string dohRollback;

        /*  "Meh" or "Undo(h)", in words: what the row's Doh! cell says - the
            author's words of 2026-10-02 for `leave` and `takeBack`. */
        std::string dohWord() const;

        /** A device with no description file. See the header. */
        bool opaque() const { return namespaceFile.empty(); }
        /*  THE PRESET IT WAS MADE FROM (namespace draft §57, AFO), as
            `<slug>@<version>`, and the newer version installed beside the
            binary when there is one; both empty for a device made by hand. */
        std::string preset;
        std::string presetUpdate;

        /*  HOW IT IS REACHED (namespace draft §51, PC.11): `udp` at its host and
            port, `serial` - OSC over SLIP on the serial port `serial` names -
            or `tcp` (namespace draft §57, AFJ; DP.6): a connection to its host
            and port, the stream cut by `framing` - `length`, a size before
            each packet, or `slip`. */
        std::string transport = "udp";
        std::string serial;
        std::string framing = "length";

        /*  WHAT THE CONNECTION IS DOING when it is reached over one, in the
            engine's word - off, closed, opening, open, retrying - and why it
            is not open, in its sentence; off and empty for any other device. */
        std::string link = "off";
        std::string linkProblem;

        /*  A BASE STATION OVER HTTPS (namespace draft §124, BET): the
            certificate it last presented and the one the show trusts, each
            its SHA-256 as hex pairs. */
        std::string certificate;
        std::string pin;

        /*  AND ON A MIDI PORT (namespace draft §57, DP.9): the declared port a
            `midi` transport sends on, by identifier, and the channel its
            nodes count from. */
        std::string midiPort;
        int midiChannel = 1;

        /*  AND ON AN MQTT BROKER (namespace draft §67, ANA, ANJ): the wire
            (`mqtt` with the transport), and the topic filters it subscribes
            to, space-separated, `#` for everything. The broker is `host` and
            `port`; an empty host is Go.dot's own broker. */
        std::string wire = "osc";
        std::string topics = "#";

        /*  What to put in a menu or a list: the name, or the prefix when there
            is none. A device is never a blank row - somebody has to be able to
            point at it before they have finished naming it. */
        std::string label() const;

        /*  WHOLE, so the Network tab redraws when anything it shows moves.
            Its comparison was a list of fields, and Bundles and Per tick were
            not on it: a click went to the engine while the box went on
            showing the old state, and the second click turned it back off. */
        bool operator== (const DeviceRow&) const = default;
    };

/*  WHAT PUTS A DEVICE ON A SERIAL PORT, or back on the network (PC.11), as
        the writes of one step: its transport and port - and the port made to
        read OSC packets, which a device on it needs. */
    std::vector<std::pair<std::string, std::string>> deviceOnSerial (const std::string& deviceId,
                                                                     const std::string& serialId);
    std::vector<std::pair<std::string, std::string>> deviceOnNetwork (const std::string& deviceId);

    /*  AND OVER A CONNECTION (DP.6): its transport, the host and port it
        already has; the framing stays what the row says - length for a device
        typed by hand, what the preset said for one made from a preset. */
    std::vector<std::pair<std::string, std::string>> deviceOnTcp (const std::string& deviceId);

    /*  WHETHER A DEVICE OVER HTTPS WAITS TO BE TRUSTED (§124, BET): it has
        presented a certificate the show's pin is not - none yet, or another.
        Compared as hex digits alone, whatever the case and the colons. */
    bool waitsForTrust (const DeviceRow& row);

    /*  AND ON A MIDI PORT (DP.9): its transport, the port, and the midi wire,
        the only one a port carries. */
    std::vector<std::pair<std::string, std::string>> deviceOnMidiPort (const std::string& deviceId,
                                                                       const std::string& portId);

    /*  AND ON AN MQTT BROKER (namespace draft §67, ANJ): its transport and
        the mqtt wire, the only one a broker carries; on Go.dot's own broker,
        the host emptied as well, which is what names it (AND). */
    std::vector<std::pair<std::string, std::string>> deviceOnMqtt (const std::string& deviceId, bool onGodotsBroker);

    /*  GO.DOT'S OWN BROKER AS THE NETWORK TAB SHOWS IT (namespace draft §67,
        AND, ANJ): the show's switch and port, and what the broker is doing
        tonight - the engine's words, filled by whoever reads the snapshot. */
    struct BrokerRow
    {
        bool on = false;
        int port = 1883;
        std::string state = "off";      // off, listening, problem
        std::string problem;
        int clients = 0;
    };

        /** Every declared device, in identifier order. */
    std::vector<DeviceRow> readDevices (const tree::TreeSnapshot&);

    /*  Which device an address is aimed at, by identifier, or empty for an
        address under none of them.

        THE LONGEST PREFIX WINS, across every root every device declares, and
        the match ends on a separator: "/desktop" is not under "/desk". It is
        the engine's own `prefixMatchLength` doing the work rather than a copy
        of it - see the header above. */
    std::string deviceOf (const std::string& address, const std::vector<DeviceRow>&);

    /*  AN INSTALLED PRESET (namespace draft §57, AFN), as serve publishes it
        under /godot/preset/<slug>: what the Network tab's chooser offers,
        and what a device's Kind cell is named by. */
    struct PresetRow
    {
        std::string slug;
        std::string vendor;
        std::string model;
        int version = 0;
        std::string transport = "udp";
        std::string wire = "osc";
        std::string framing = "length";
        int port = 0;
        std::string roots;
        int nodeCount = 0;
        /** Why it cannot be used, in the engine's sentence; empty when it can. */
        std::string problem;
        /** `shipped`, or `yours` from the user's own folder (namespace draft §76, ART). */
        std::string origin = "shipped";

        bool usable() const { return problem.empty(); }
        bool yours() const { return origin == "yours"; }

        /*  The vendor, then the model - once: a model that begins with the
            vendor's name ("HOLOPHONIX processor", a device saved under its own
            name) is said alone rather than with the name twice. */
        std::string label() const { return model.rfind (vendor, 0) == 0 ? model : vendor + " " + model; }
    };

    /*  Every installed preset: yours first, then by vendor and model. One pass,
        as `readDevices`. */
    std::vector<PresetRow> readPresets (const tree::TreeSnapshot& snapshot);

    /*  YOUR PRESETS' FOLDER AND WHAT IT LAST SAID (namespace draft §76):
        `network/presetsFolder`, `presetsProblem`, `presetsSaved`. */
    struct PresetBank
    {
        std::string folder;
        std::string problem;
        std::string saved;
    };

    PresetBank readPresetBank (const tree::TreeSnapshot& snapshot);

    /*  AN OSCQUERY SERVER ANNOUNCED ON THE NETWORK (namespace draft §76,
        ARW), as `/godot/network/found` lists it: a line each, its name, a
        tab, its address, a tab, its query port. What FOUND offers. */
    struct FoundRow
    {
        std::string name;
        std::string host;
        int queryPort = 0;
    };

    std::vector<FoundRow> readFound (const std::string& reading);

    /*  HOW GO.DOT IS ASKING THE NETWORK, and what it found: `network/found`,
        `network/discovery` (off, browsing, unicast), `network/discoveryProblem`. */
    struct Discovery
    {
        std::vector<FoundRow> found;
        std::string mode = "off";
        std::string problem;
    };

    Discovery readDiscovery (const tree::TreeSnapshot& snapshot);

    /*  The device already made from a server, by its address and query
        port, or empty: FOUND marks it, and picking it again moves nothing
        but its description. */
    std::string deviceAt (const FoundRow& server, const std::vector<DeviceRow>& rows);

    /*  WHETHER A DEVICE CAN BE SAVED AS A PRESET (§76, ARY): it has a
        description, and it is reached in a way a preset names - a datagram,
        a connection, a MIDI port. And the name it would be saved under: the
        preset it came from, else its own name made one (the engine's rule,
        `tree::presetSlugFrom`). */
    bool canBeSavedAsPreset (const DeviceRow& row);
    std::string presetNameFor (const DeviceRow& row);

    /*  A REMOTE CONNECTED TO THIS MACHINE (namespace draft §68, ANT), as
        `/godot/network/remotes` lists it: one a line, the connection's origin,
        the identifier the remote drew at install, the name somebody gave it,
        tab-separated. The Network tab's Find takes the identifier. */
    struct RemoteRow
    {
        std::string origin;     // ws:<ip>:<port>
        std::string id;
        std::string name;

        /** Where it is, for a person: the address without `ws:` and the port. */
        std::string address() const;
    };

    /*  Every remote in the row's order; a line that is not three fields is
        not one. One remote with two connections - a reconnect not yet noticed
        as a close - is listed once, by its first. */
    std::vector<RemoteRow> readRemotes (const std::string& text);

    /*  WHAT KIND OF DEVICE A ROW IS, in words for its Kind cell: the preset's
        vendor and model when it was made from one (its slug when that preset
        is not installed any more), "OSC" for a device made by hand, and
        "described" for one that describes itself. */
    std::string kindWordOf (const DeviceRow& row, const std::vector<PresetRow>& presets);

    /*  The address this cue would have if it were aimed at another device.

        Swaps the matched root for the new device's FIRST one. An address under
        no device gets that root put in front of it, which is what makes a cue
        somebody typed by hand aimable without retyping. An empty `deviceId` is
        the inverse: it strips the root and leaves what is under it - honest
        rather than helpful, because a cue aimed at nothing is a thing the
        operator has to be able to say, and `wfg validate` names it.

        THE FIRST ROOT IS A STARTING POINT AND NOT A TRANSLATION. Moving a cue
        between two devices that share a vocabulary - two identical desks - is
        exact. Moving one between devices that do not is a guess at best: a
        fader on a DiGiCo and a fader on a WFS are not the same address with a
        different beginning, and nothing here pretends otherwise. What the menu
        is really for is saying which device a cue is aimed at, and moving it
        between boxes that speak the same language.

        Returns the address unchanged when the identifier names no device. */
    std::string retarget (const std::string& address, const std::vector<DeviceRow>&,
                          const std::string& deviceId);

    /*  The menu, as the inspector wants it: the whole address each choice would
        produce, paired with what to show for it.

        THE KEY IS AN ADDRESS AND NOT AN IDENTIFIER, which is what lets the
        inspector commit a choice with the `node.set` it already has: picking a
        device writes the rewritten address to the cue's `address` row, and no
        new command, attribute or refusal is needed anywhere. "(none)" comes
        first, as it does for an output, because empty is a choice and not an
        absence. */
    std::vector<std::pair<std::string, std::string>>
        targetChoices (const std::string& address, const std::vector<DeviceRow>&);
}

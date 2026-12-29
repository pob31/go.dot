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
    Somebody else's namespace, mounted into ours.

    Go.dot conducts other programs - WFS-DIY, XOA, S21-HiJack, whatever someone
    points it at - and PRD §3.22 settles how it learns what they can do: THE
    TEMPLATE FORMAT IS AN OSCQuery DESCRIPTION. So a captured `GET /` from a
    running processor and a description somebody wrote by hand in a text editor
    are the same kind of file, and the engine cannot tell which it got. That is
    not a convenience; it is what stops the hand-written case from being a
    second-class citizen with a second-class parser.

    A mount appears at its prefix - `/wfs`, `/xoa`, `/s21`, `/ext/<name>` - and
    not under `/godot/mount`, which holds the DECLARATION rather than the
    namespace. The two are different things: `/godot/mount/<id>/prefix` says
    where a target is mounted; `/wfs/input/1/positionX` is a node on the target.

    THE PREFIX IS WHERE THE DESCRIPTION'S ROOT LANDS, and a description may
    perfectly well be of a SUBTREE. That matters in practice: WFS-DIY publishes
    its whole namespace under a `/wfs` container of its own, so a capture of
    `GET /` mounted at `/wfs` would produce `/wfs/wfs/input/1/positionX`.
    Capturing `GET /wfs` instead gives a description whose root is `/wfs`, and
    mounting that at `/wfs` gives the addresses anybody would expect. The
    reader handles either: the mounted address is always the prefix plus the
    nesting, and the root's own `FULL_PATH` is used only to check that the
    file's paths agree with its shape.

    WHAT A MOUNT DOES: reads a description, publishes it as nodes, accepts
    writes to those nodes, logs them, and - from Phase 2 - sends them to the
    box the description belongs to.

    WHERE IT SENDS THEM is `host` and `port` on the declaration, and `port` is
    required with no default. That is the same shape as `audio/tracks` and it is
    required for a harder reason: UDP never reports that nobody was listening,
    so a mount that guessed a port would send into the dark and report success
    for the whole of a show. A number that cannot be checked at run time has to
    be checked in the document.

      * CAPTURED VALUES ARE IGNORED. A captured description carries whatever
        the target happened to be doing when somebody pointed a browser at it,
        and PRD §4.10 keeps that out of anything Go.dot treats as decided. A
        mounted node therefore starts with NO value at all, and acquires one
        only when something writes it. It is never persisted.

      * KIND IS INFERRED WHEN THE FILE DOES NOT SAY. Write-only access with no
        `VALUE` is an event; anything else is state. A file may carry its own
        `GODOT` key and override that, which is allowed precisely so that a
        hand-written template can declare what a captured one can only imply.

      * THE MOUNT'S DECLARATION SUPPLIES THE REST. Rate cap, anticipatability
        and panic come from `/godot/mount/<id>` unless a node overrides them.
        `anticipatable` is false for a third party by default (PRD §3.3): we do
        not know whether sending early is revocable on somebody else's box, and
        guessing yes is the guess that breaks a show.

      * A NODE'S OWN PANIC MAY BE A VALUE (2026-10-02, H5). The declaration's
        is a policy, `park` or `snap`, and only a policy (show.rng), because a
        device has nodes of many types and no one value could suit them all. A
        node's GODOT.PANIC may be either word or a JSON array holding the
        declared safe VALUE (namespace draft §3): read as the node's own types,
        it becomes the word "value" plus `Node::panicValues`. On a state node,
        one the node could never hold - an unknown word, out of its range, not
        one of its VALS, the wrong type or count - is ignored and SAID: the
        node keeps the mount's policy, the device still loads, and a warning
        names the address (2026-10-02, K1, the author's "stay flexible"; H5
        refused the namespace). On a container or an event anything but a
        policy is ignored in silence: neither has a value, and an event is
        often only inferred. Nothing applies a panic value, nor will
        (namespace draft §73, 2026-10-16): they are published, never sent.

        AND, A TRAP: these are copied onto the nodes
        when the namespace loads, and `updateDeclaration` keeps the nodes - so
        an edit of the device's rate cap, anticipatability or panic while the
        show is open reaches the nodes only once the namespace is read again.

      * A WRITE TO A READ-ONLY NODE IS REFUSED, like anywhere else, and an
        accepted one lands in the tree, in the log, and on the wire. This table
        does the first two and hands the third to a MountSender, which is what
        keeps a socket out of a class that is otherwise pure arithmetic over a
        JSON document.
*/

#include <wfg/engine/tree/Node.h>
#include <wfg/engine/tree/Watch.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace wfg::tree
{
    /*  THE ADDRESSES A DEVICE ANSWERS AT, split from its `prefix` row.

        ONE DEVICE, SEVERAL ROOTS, and the author's own desk is why. A DiGiCo
        S21 reached directly rather than through its sidecar answers at
        `/channel/…` for every strip control, `/console/…` for ping, pong and
        the channel counts, and `/digico/snapshots/fire` for snapshot recall -
        three roots with nothing above them, because the desk's addresses
        simply start at the root of its own world. Declaring it three times
        would be three rows, three names and three `sent` counts for one
        console; giving it one root that is not really its own would mean the
        address in the cue is not the address in the manual somebody is
        copying from.

        SPACE-SEPARATED IN ONE ROW, which is what `audio/inputPatch` already
        does and what an OSC address can never contain. A device with one
        prefix reads exactly as it always did, so every show written before
        this is unchanged and no attribute had to grow a type. */
    std::vector<std::string> prefixesOf (const std::string& prefixRow);

    /*  How much of an address one of these prefixes covers, or 0 for none.

        THE BOUNDARY IS A SEPARATOR: `/desktop/fader` is not under `/desk`.
        THE LONGEST WINS, which is what makes nesting mean something - with
        `/desk` and `/desk/aux` both declared, a cue under the second belongs
        to the second, the way a mount point works everywhere else.

        It answers a LENGTH rather than a bool so a caller comparing two
        devices can tell which matched more of the address, and so a client
        rewriting an address knows how much of it to replace. */
    std::size_t prefixMatchLength (const std::string& address, const std::string& prefixRow);

    /*  A mount as the document declares it, read off `/godot/mount/<id>`. The
        defaults here are the table's. */
    struct MountDeclaration
    {
        std::string id;

        /*  Where it lands: "/wfs", or "/channel /console /digico" for a device
            that answers at several roots. See `prefixesOf`. */
        std::string prefix;
        std::string namespaceFile;    ///< bundle-relative: "namespaces/wfs-diy.json"

        /*  WHAT A PERSON CALLS IT, and it is not the prefix.

            The prefix is an address and is what every cue aimed here carries;
            the name is for a menu and a list, and renaming a device must move
            no cue at all - the reason a MIDI port has both (PRD 4.10). Empty
            reads as the prefix, so a device is never a blank row. */
        std::string name;

        /*  WHETHER IT IS HEARD, AND WHETHER IT IS SPOKEN TO.

            `rx` is read by one thing today: with strict senders on, a datagram
            from a host no declared device holds with this set is dropped
            rather than obeyed. What is DONE with what a device sends is a
            later piece of work, and the flag is stored now because it is a
            decision about the rig rather than something the machine noticed.

            `tx` is the one that acts. Off, a cue aimed here still runs, still
            lands in the tree and still lands in the log - it finishes at once
            carrying `not-sent` - so a rehearsal in a room without the desk
            plays the show instead of printing a column of failures. */
        bool rx = false;
        bool tx = true;

        /*  WHETHER WHAT ONE TICK SENDS IT LEAVES AS ONE BUNDLE (namespace draft
            45, YQ, the author's pick: the device's setting). Off by default:
            a device that cannot read a bundle ignores one in silence. See
            `MountSender::flush`. */
        bool bundles = false;

        /*  HOW MANY DATAGRAMS IT IS GIVEN A TICK (namespace draft §88, AUT, the
            author's pick: the device's setting, `mount/perTick`). A cue holding
            more sends the first in the GO's frame and the rest, in order, in the
            frames after it: WFS-DIY takes what arrives into a queue of 256 and
            drops the rest in silence, and a snapshot of seventy inputs in one
            frame was thousands of datagrams. A bundle is one, a question is one. */
        int perTick = 20;

        /*  NO INTERFACE HERE, AND THAT IS A DECISION (2026-09-22). Which
            network card an outgoing message leaves by is the operating
            system's to answer: it reads the destination address and picks the
            route. WFS-DIY has had an interface menu for years that is stored
            and fed to no socket at all, and the one socket in that program
            which does bind an interface is its PSN receiver - because
            multicast has no routing table answer, which unicast OSC does.

            Where the choice is real is the RECEIVING side: binding to every
            address hears every network, binding to one hears one. That lives
            on the show's own network settings, not on each device. */

        /*  Where the box is, and how to reach it.

            `host` is a literal address rather than a name on purpose: a socket
            re-resolves whenever the destination differs from the last one it
            saw, and a blocking name lookup on the tick thread is a frame
            nobody gets back. `port` has no sensible default and is required in
            the document. */
        std::string host = "127.0.0.1";
        int port = 0;
        std::string transport = "udp";

        /*  THE SERIAL PORT IT IS ON when `transport` is serial (namespace draft
            §51, PC.11): OSC over SLIP, its host and port not read. */
        std::string serial;

        /*  HOW PACKETS ARE CUT FROM THE STREAM when `transport` is tcp
            (namespace draft §57, AFJ; DP.6): `length`, a four-byte size before
            each packet - OSC 1.0 over TCP, an Eos on 3032 - or `slip` - OSC
            1.1, an Eos on 3037. Not read for any other transport. The
            connection itself is serve's links table's to open and keep, keyed
            by this declaration's identifier; what it is doing is on
            `mount/link`, not on `problem`. */
        std::string framing = "length";

        /*  WHAT THE BYTES ARE (namespace draft §57, AFJ): `osc`, the codec of
            §45, and the only wire rendered until `rcp`, `line` and `midi`
            come with DP.7 to DP.9; a declaration naming one of those is
            refused when the show loads, so the word is in the schema before
            the wire is in the sender. */
        std::string wire = "osc";

        /*  THE LINE SENT WHEN A CONNECTION OPENS, and after every reopening,
            for a device on the line wire (namespace draft §57, AFJ; DP.8): a
            grandMA2's `login <user> <password>`. Empty sends nothing. */
        std::string login;

        /*  THE TOPIC FILTERS a device on an MQTT broker subscribes to
            (namespace draft §67, ANA, ANE), space-separated as `prefix` is:
            `#` for everything. Not read for any other transport. The
            broker is `host` and `port`, or Go.dot's own when the host is
            empty (AND); `login` is its user name and password. */
        std::string topics = "#";

        /*  THE MIDI SIDE (namespace draft §57, AFJ; DP.9): the declared
            `<Port>` a `midi` transport sends on, the MIDI channel a node's
            shape counts from (a console's base channel, 1 to 16), and the
            device and format bytes an MSC message carries - 127 is every
            device and every format. */
        std::string midiPort;
        int midiChannel = 1;
        int mscDevice = 127;
        int mscFormat = 127;

        /*  WHETHER THE PREFIX IS GO.DOT'S OWN NAME FOR IT (namespace draft 100,
            AYK, `mount/removePrefix`): taken off every address before it
            leaves, so devices that answer at the same addresses can be told
            apart. */
        bool removePrefix = false;

        /*  WHETHER IT CAN BE ASKED, and where.

            `transport` says how to send and says nothing about the other
            direction, which is the gap that made `wait: verified` a cue that
            could never succeed against most devices with nothing noticing until
            the show. `none` is the honest default: OSCQuery was never
            standardised, most boxes do not run a server, and a mounted
            namespace is usually hand-written for something that will never
            answer.

            `queryPort` is a different number from `port` - WFS-DIY takes
            messages on 8000 and describes itself on 5005 - which is why it is a
            separate attribute and not an assumption. */
        std::string readback = "none";
        int queryPort = 0;

        /*  THE DEVICE'S OTHER HOST, when it is two machines (namespace draft
            §208): a main processor and its backup, both holding the one root.
            Every message for the device goes to both, so the one that follows
            hears what the one that sends does; what is asked, fetched and
            heard is the one that leads. Empty for a device that is one
            machine, which is every device but a processor that said it is one
            of a pair (`mount.pair`).

            `secondPort` and `secondQueryPort` are nought when the second
            machine uses the first's numbers, which two copies of one program
            do unless somebody changed one of them. */
        std::string secondHost;
        int secondPort = 0;
        int secondQueryPort = 0;

        /*  WHICH OF THE TWO THIS DECLARATION IS WRITTEN FOR, and never in the
            show: false as the rows of the show read, true once `asReached`
            has put the second host in `host`, `port` and `queryPort` because
            it is the one that leads - with the first host in the `second`
            members, so the two are still both here, and still the pair. */
        bool secondLeads = false;

        bool hasTwoHosts() const noexcept { return ! secondHost.empty(); }

        /** The port of the host that is in `secondHost`: its own, or the other's. */
        int secondPortOrFirst() const noexcept { return secondPort > 0 ? secondPort : port; }
        int secondQueryPortOrFirst() const noexcept { return secondQueryPort > 0 ? secondQueryPort : queryPort; }

        /*  WHETHER THIS DEVICE DESCRIBES ITSELF, which is the difference
            between the two kinds of target a show can hold.

            A DESCRIBED device has a namespace file: its nodes are known, so a
            cue aimed at one is checked before the show, the value is coerced
            to the type the node declared, and - if it says so - it can be
            asked what it holds afterwards. That is PRD 3.22's first half and
            the only kind Go.dot had until 2026-09-22.

            An OPAQUE device has no file, and is the ordinary case for a desk
            somebody typed an address into. Nothing is published under its
            prefix, nothing is checked, and the value goes out exactly as it
            was written. It is deliberately not a weaker version of the first:
            "I know what is there" and "somebody told me where to send it" are
            different claims, and the second is honest about being the second. */
        bool opaque() const noexcept { return namespaceFile.empty(); }

        /*  Whether a verified cue can be aimed at this target at all. An
            opaque device can never be asked, whatever it declares: there is
            no node to ask about, so a `verified` cue aimed at one would wait
            for an answer that has nowhere to come from. */
        bool canBeAsked() const noexcept
        {
            /*  SINCE NAMESPACE DRAFT §57 (AFL; DP.10) THREE WAYS TO ASK: OSCQuery
                over HTTP at its query port; `get`, a question on the wire the
                device answers at the same address; `notify`, a Yamaha console's
                `get` line answered with OK. `xremote`, `subscribe` and `midi`
                are ways to be TOLD, not to ask: what they bring is heard, and a
                verified cue aimed at such a device is refused as at a none. */
            if (opaque())
                return false;

            if (readback == "oscquery")
                return queryPort > 0;

            return readback == "get" || readback == "notify";
        }

        /*  Whether the device tells Go.dot what it does without being asked
            (AFL): an X32's `/xremote`, an Eos's `/eos/subscribe`, an RCP
            console's NOTIFY, a MIDI console's echoes - all heard. */
        bool isTelling() const noexcept
        {
            return readback == "xremote" || readback == "subscribe" || readback == "notify" || readback == "midi";
        }

        double rateCap = 50.0;
        bool anticipatable = false;

        /** `park` or `snap`: a policy, never a value - see the note at the top. */
        std::string panic = "park";

        /*  Whether two declarations say the same thing, which is how the
            after-tick refresh tells a document edit that touched this device
            from one that touched the cue next to it. Defaulted rather than
            written out, so a field added later cannot be forgotten here. */
       #if defined (__clang__)
        #pragma clang diagnostic push
        #pragma clang diagnostic ignored "-Wfloat-equal"   // rateCap, exactly: what was declared, not arithmetic
       #endif
        bool operator== (const MountDeclaration&) const = default;
       #if defined (__clang__)
        #pragma clang diagnostic pop
       #endif
    };

    struct MountResult
    {
        bool ok = false;

        /** One message per problem, in the order they were found. */
        std::vector<std::string> problems;

        /*  WHAT IS WRONG WITH THE FILE BUT DID NOT STOP IT LOADING, one
            sentence each, naming the address. Today one thing lands here: a
            node's GODOT.PANIC it could never hold (2026-10-02, K1), which is
            ignored rather than refused. A namespace refused for something else
            may carry some too; its problems are what decide. */
        std::vector<std::string> warnings;

        /** The mounted nodes, sorted by address. Empty when it did not load. */
        std::vector<Node> nodes;

        /*  HOW THE DEVICE IS ASKED AND SUBSCRIBED (namespace draft §57, AFL;
            DP.10), from the file's root `GODOT.GET` and `GODOT.SUBSCRIBE`: a
            line each, the address first and the atoms after, `{address}` in
            a GET standing for the node asked about. Empty, a question is the
            bare address with no atoms and there is nothing to subscribe with. */
        std::string getTemplate;
        std::string subscribeTemplate;

        /*  HOW A SHURE RECEIVER'S METERS ARE LAID OUT (namespace draft §124,
            BER), from the file's root `GODOT.SAMPLE`: a list of node names
            under the channel per layout, the one used picked by how many
            fields a SAMPLE line carries. Empty for every other device. */
        std::vector<std::vector<std::string>> sampleLayouts;

        /*  A BASE STATION'S COLLECTIONS (§124, BET), from the root's
            `GODOT.IDS`: a resource path and the field each element of its
            array is known by - `/api/mts/paired/all` by `mtUid`. */
        std::map<std::string, std::string> collectionIds;

        /*  AND WHAT EVERY PUT OF AN ELEMENT CARRIES BESIDE ITS IDENTIFIER, from
            the root's `GODOT.CARRY`: a collection and the fields its schema is
            told apart by - a Spectera pack's `type` - taken from what the
            device last said of that element. */
        std::map<std::string, std::vector<std::string>> carryFields;

        /*  WHERE A RADIO MIC'S BATTERY AND RF ARE HEARD (namespace draft §161,
            BOX), from the root's `GODOT.WATCH`; empty for every other device.
            `watchBase` is what the map's paths are under: the device's prefix,
            as every node's. */
        watch::Map watch;
        std::string watchBase;

        static MountResult failed (std::string problem);
    };

    /*  Reads an OSCQuery description into nodes under the mount's prefix.

        Pure: no filesystem, no engine, no state. Hand it the text and it hands
        back the nodes, which is what makes every rule above testable against a
        string literal rather than against a bundle on disk. */
    MountResult readNamespace (const MountDeclaration& mount, std::string_view json);

    /*  THE ROOTS A DESCRIPTION ANSWERS AT (namespace draft §57, AFK): its
        root's FULL_PATH when that is not "/", else "/" and each name under
        its CONTENTS - what a preset whose root is "/" gives a device as its
        prefix row, and what `readNamespace` requires that row to be. Empty
        when the text is not a description at all. Pure, as `readNamespace`
        is. */
    std::vector<std::string> rootsOfNamespace (std::string_view json);

    //==============================================================================
    /*  WHICH HOST OF A DEVICE WITH TWO LEADS (namespace draft §208).

        Runtime, by mount id, and not a row of the show: the document holds
        what someone decided (PRD §4.10) - that this device is these two
        machines - and which of them is sending tonight is what the machines
        happen to be doing. A takeover is therefore never an edit, has no undo
        step, and passes the show lock.

        Set by the commands a processor sends (`mount.declare` from the host
        that leads, `mount.pair`), which are logged with the host they came
        from as applied, so a replay and a following Go.dot arrive at the same
        answer from the records alone. The first host leads until something
        says otherwise.
    */
    class MountLeaders
    {
    public:
        /** Says which host leads. True when that changed something. */
        bool set (const std::string& mountId, bool secondLeads)
        {
            auto& held = second[mountId];

            if (held == secondLeads)
                return false;

            held = secondLeads;
            ++version;
            return true;
        }

        bool secondLeads (const std::string& mountId) const
        {
            const auto found = second.find (mountId);
            return found != second.end() && found->second;
        }

        /** Moves whenever a leader does: what is built from this is built again. */
        std::uint64_t revision() const noexcept { return version; }

    private:
        std::map<std::string, bool> second;
        std::uint64_t version = 1;
    };

    /*  THE DECLARATION AS THE DEVICE IS REACHED NOW: the one given when the
        first host leads or there is no second, and otherwise the same device
        with the second host's address in `host`, `port` and `queryPort` and
        the first's in the `second` members, ports written out. Everything
        that asks, fetches or listens reads `host` and so follows the leader
        without knowing there are two; the sender reads both.

        Its own inverse: given a declaration already turned, with false, it
        gives the rows' order back. */
    MountDeclaration asReached (MountDeclaration declaration, bool secondLeads);

    //==============================================================================
    /*  Every mount that has been loaded, and the values written to them.

        The values live here rather than in the document because they are
        runtime state: they are what somebody else's box is doing, which PRD
        §4.10 keeps out of the file. A reload forgets them, deliberately - the
        namespace may have changed shape underneath, and carrying a value across
        that would be asserting something nobody checked.
    */
    class MountTable
    {
    public:
        /*  WHERE IT READS WHICH HOST OF A DEVICE LEADS (namespace draft §208).
            Every declaration it is given is kept `asReached`; `leaderMoved`
            turns the one it holds when the leader changes between two loads.
            Never set, every device is reached at its first host. */
        void follow (const MountLeaders* leaders) noexcept { leading = leaders; }
        void leaderMoved (const std::string& mountId);

        /** `mount/leader`: of a device that is two machines, the one reached now as host:port; else empty. */
        std::string leaderOf (const std::string& mountId) const
        {
            const auto* declaration = declarationOf (mountId);

            return declaration != nullptr && declaration->hasTwoHosts()
                     ? declaration->host + ":" + std::to_string (declaration->port)
                     : std::string {};
        }

        /** Loads or reloads one mount. Replaces whatever was there before. */
        MountResult load (const MountDeclaration& mount, std::string_view json);

        /*  DECLARES A DEVICE THAT DESCRIBES NOTHING - an opaque one, which has
            no namespace file to read.

            It is not `load` with an empty string, and the difference is worth
            the second method: `load` fails a namespace that describes no nodes,
            deliberately, because a description file with nothing in it is a
            file somebody got wrong. A device with no file at all has nothing
            to get wrong. The entry holds a declaration and an empty node list,
            which is exactly what `write` reads to decide that an unknown
            address under this prefix is a message rather than a mistake. */
        MountResult declare (const MountDeclaration& mount);

        /*  REPLACES WHAT A DEVICE SAYS ABOUT ITSELF, keeping its nodes.

            Every row but the prefix and the namespace file can be edited while
            the show is open - the host, the port, the ports it answers on, the
            rate cap, rx and tx - and none of them changes what is mounted.
            Re-reading the namespace for a changed host would throw away every
            value the tree holds for that device and every read-back in flight,
            to arrive at the same nodes. False when there is no such mount. */
        bool updateDeclaration (const MountDeclaration& mount);

        /*  WHY THIS DEVICE CANNOT BE USED AS DECLARED, in one sentence, and
            empty when it can.

            These refusals used to be a line on the terminal at startup and
            nothing else, so a device that would never work looked exactly like
            one that works, in every client, until a cue failed during the
            show. Kept here rather than in the document because it is what the
            machine found, not what anybody decided (PRD 4.10). */
        void setProblem (const std::string& mountId, std::string problem);
        std::string problemOf (const std::string& mountId) const;

        /*  WHAT IS WRONG WITH A LOADED DEVICE'S FILE THAT DID NOT STOP IT
            LOADING (2026-10-02, K1): every mount's `MountResult::warnings`, in
            the order of the mount ids, kept for as long as the namespace that
            produced them. NOT a problem: the problem row says why a device
            cannot be used and is painted as a failure, and this device can.
            They are published with the show's own warnings, under
            `/godot/document/warnings`, which is where every client already
            looks for what is wrong but did not stop the show opening. */
        std::vector<std::string> warnings() const;

        /** Forgets a mount and everything under it. */
        bool unload (const std::string& mountId);

        void clear();

        //======================================================================
        /*  A DESCRIPTION HELD FOR A FILE OF THE BUNDLE (audit 2026-12-24, A45;
            namespace draft §190, BWZ): the text of `namespaces/<slug>-v<n>.json`
            as the preset it came from has it, given by the command that made
            a device from that preset while the file itself is written by
            another thread. Whoever loads a device naming that file reads this
            and not the disk - then, and for as long as the show is open: a
            port typed a second later reloads the device, and must not find a
            file still on its way. Kept across `clear`: it is about the bundle,
            not about what is loaded. Tick thread. */
        void holdDescription (const std::string& file, const std::string& text)
        {
            if (heldDescriptions.find (file) == heldDescriptions.end())
                heldDescriptions.emplace (file, text);
        }

        const std::string* heldDescription (const std::string& file) const
        {
            const auto found = heldDescriptions.find (file);
            return found == heldDescriptions.end() ? nullptr : &found->second;
        }

        bool isLoaded (const std::string& mountId) const;

        /** How many nodes that mount contributed, or 0. */
        std::size_t nodeCount (const std::string& mountId) const;

        /** Every mounted node from every mount, in address order. */
        std::vector<Node> allNodes() const;

        std::size_t size() const noexcept { return mounts.size(); }

        /*  WHICH VERSION OF THIS TABLE THIS IS, bumped by every change to any
            mounted node - a load, an unload, a write, a read-back.

            IT EXISTS SO THAT NOBODY HAS TO REMEMBER. M9 measured a mounted
            WFS-DIY capture at 3.1 ms of every applied mutation, twenty-nine
            times the rest of the tree put together, so the mounted half is
            cached separately from the show's - and a cache is only as good as
            its invalidation. A second `markStale` somebody had to call from
            every mount path would have been forgotten the first time a path was
            added; a counter the table bumps itself cannot be.

            A number rather than a flag, because the reader is a cache asking
            "is what I have still current" rather than a consumer clearing a
            signal it has taken.

            THE SHAPE AND THE VALUES COUNTED APART (namespace draft 45, ZC). A
            load, an unload or a declaration changes what is mounted; a write
            changes one node's values and nothing else. An OSC cue's curve
            writes every tick, and the mounted half rebuilt for each - 2487
            nodes of the WFS-DIY capture, 3.13 ms of a tick in Release and 78 ms
            in Debug - would cost a curve a tick in every six. So `revision`
            moves with the shape alone, `valueRevision` with every write, and
            `writtenSinceShape` names the addresses a write has touched since the
            shape last moved: the tree copies those nodes over the cached half
            rather than rebuilding it. */
        std::uint64_t revision() const noexcept { return version; }
        std::uint64_t valueRevision() const noexcept { return valueVersion; }
        const std::set<std::string>& writtenSinceShape() const noexcept { return written; }

        //======================================================================
        /*  A write to a mounted node.

            `unknown-id` when no mount holds that address, `read-only` when it
            does and the node refuses writes, `type-mismatch` when the value is
            not what the node declared. Otherwise the value lands and nothing is
            sent, because there is nothing to send it to yet. */
        struct WriteResult
        {
            bool ok = false;
            std::string reason;

            /*  Which mount took it, and the values AS COERCED - both so the
                caller can put the same thing on the wire that went into the
                tree. A sender that re-read the node would be reading a value
                somebody else might already have overwritten in the same tick. */
            std::string mountId;
            osc::Values values;
        };

        /*  EVERY ARGUMENT OF THE MESSAGE (namespace draft §45): a described
            node takes exactly as many as it has type tags, each coerced to its
            own, and anything else is `type-mismatch` - a message missing its
            third value is a different message, and the device would read it as
            one. An opaque device takes whatever the cue spells, nothing at all
            included. */
        WriteResult write (const std::string& address, const osc::Values& values);

        /** One value: a node of one argument, which is most of them. */
        WriteResult write (const std::string& address, const osc::Value& value)
        {
            return write (address, osc::Values { value });
        }

        /** The current values of a mounted node, if it has been written. */
        const osc::Values* valueOf (const std::string& address) const;

        /*  One mounted node, or nullptr. What a caller wants from it is
            almost always the declared TYPE - a value read back off a
            device has to be coerced to it before it can be compared with
            what was written. */
        const Node* nodeAt (const std::string& address) const;

        /*  WHAT A CONSOLE LAST ANSWERED to a line it was sent (namespace draft
            §57, AFJ; DP.7): the OK, OKm or ERROR line, whole, noted by
            `mount.replied` and read by `mount/lastReply`. One per device, the
            latest; a device that answered nothing yet reads empty. */
        void noteReply (const std::string& mountId, const std::string& word, const std::string& line);
        std::string lastReplyOf (const std::string& mountId) const;

        /*  The file's own templates for asking and subscribing (DP.10), empty
            where it gave none. */
        std::string getTemplateOf (const std::string& mountId) const;
        std::string subscribeTemplateOf (const std::string& mountId) const;

        /*  And a Shure receiver's SAMPLE layouts (§124, BER), empty where the
            file gave none. */
        std::vector<std::vector<std::string>> sampleLayoutsOf (const std::string& mountId) const;

        /*  And a base station's collections (§124, BET), and what a PUT of one
            of their elements carries. */
        std::map<std::string, std::string> collectionIdsOf (const std::string& mountId) const;
        std::map<std::string, std::vector<std::string>> carryFieldsOf (const std::string& mountId) const;

        /*  Every node of one mount, for a reader that indexes them - the MIDI
            echoes' table (DP.10). Empty for a mount not loaded. */
        std::vector<const Node*> nodesOf (const std::string& mountId) const;

        /*  WHAT THE TARGET SAID, which is a different question from what was
            written to it and is kept apart for exactly that reason.

            A verified cue compares the two. Merging them - letting a read-back
            overwrite the written value - would make every verification pass by
            construction, because the thing being compared would be the answer
            against itself. PRD §4.10 is the same rule one level up: what
            somebody decided and what the machine is doing are never one field.

            Cleared when the address is written, so a stale answer from an
            earlier cue cannot satisfy a later one without anybody being asked. */
        void noteReadback (const std::string& address, const osc::Values& values);

        /** One value: a node of one argument. */
        void noteReadback (const std::string& address, const osc::Value& value)
        {
            noteReadback (address, osc::Values { value });
        }

        const osc::Values* readbackOf (const std::string& address) const;
        void forgetReadback (const std::string& address);

        /*  WHAT THE TARGET SAID WHEN NOBODY WAS WAITING FOR IT - the periodic
            observation of §13.10, kept in a third place for the same reason the
            second one exists.

            A verify's read-back is consumed by the cue that asked for it and
            must not be satisfied by an old answer. An observation is not
            waited on by anybody: it is the freshest thing known about the
            target, and what a jump diffs against so that a fader somebody moved
            by hand is corrected rather than assumed.

            FORGOTTEN WHEN GO.DOT WRITES THE ADDRESS, which is what makes the
            question it answers exact: an observation that survives is one taken
            since our last write, so a caller that finds one is holding the
            target's own account of a node nobody here has touched since. Where
            there is none, what Go.dot wrote is the best it knows.

            AND NOT AN ANSWER TO A QUESTION ASKED BEFORE THAT WRITE (2026-10-03,
            namespace draft §24.13, OU). Forgetting at the write is not enough
            on its own: a sweep asked a tick before a write, of a desk slower
            than that to answer, comes back after it saying what the desk held
            before the write reached it - and was kept as the desk's first
            account since. `writesWhenAsked` is `writesOf` read when the
            question was put, carried in the record; an answer whose count
            no longer matches is dropped, the written value standing as the
            best account until the next sweep. -1, a caller that does not say,
            is kept as before. */
        void noteObservation (const std::string& address, const osc::Values& values,
                              std::int64_t tick = 0, std::int64_t writesWhenAsked = -1);

        /** One value: a node of one argument. */
        void noteObservation (const std::string& address, const osc::Value& value,
                              std::int64_t tick = 0, std::int64_t writesWhenAsked = -1)
        {
            noteObservation (address, osc::Values { value }, tick, writesWhenAsked);
        }


        /*  HOW MANY TIMES GO.DOT HAS WRITTEN THE ADDRESS since the table was
            made: what an observation's question carries, so that its answer
            can be told from one that crossed a write. Never reset - a count
            that went back could match a question from before. */
        std::int64_t writesOf (const std::string& address) const;

        /*  HOW MANY REPORTS A DEVICE HAS BEEN HEARD MAKING (namespace draft 45,
            O.8): a readout beside `sent`, the first thing to look at when a
            recording catches nothing - whether the device is talking at all. */
        void noteHeard (const std::string& mountId, const std::string& address, std::int64_t tick)
        {
            ++heardCounts[mountId];
            heardTicks.insert_or_assign (address, tick);

            //  A watching device heard at all is a receiver still there (§161, BOT).
            if (auto& last = lastHeardTicks[mountId]; last != tick)
            {
                last = tick;
                if (const auto found = mounts.find (mountId); found != mounts.end() && ! found->second.watch.empty())
                    ++watchVersion;
            }
        }
        std::uint64_t heardOf (const std::string& mountId) const
        {
            const auto found = heardCounts.find (mountId);
            return found == heardCounts.end() ? 0u : found->second;
        }

        /*  WHEN THE DEVICE LAST REPORTED THE ADDRESS ITSELF, or -1 (O.9): the
            observation a pass records from is one the device volunteered, never
            a read-back sweep's answer, which may be asking after what Go.dot
            sent it. Forgotten with the observation. */
        std::int64_t heardAtTick (const std::string& address) const
        {
            const auto found = heardTicks.find (address);
            return found == heardTicks.end() ? -1 : found->second;
        }

        /*  THE ADDRESSES HEARD AFTER `tick`, in address order (namespace draft
            §51): what a process cue's patch is handed this tick. A walk of
            everything ever heard rather than a queue, so a replay - which
            applies `mount.heard` and runs no patch - keeps nothing growing. */
        std::vector<std::string> heardAfter (std::int64_t tick) const
        {
            std::vector<std::string> out;
            for (const auto& [address, at] : heardTicks)
                if (at > tick)
                    out.push_back (address);
            return out;
        }
        const osc::Values* observedOf (const std::string& address) const;
        void forgetObservation (const std::string& address);

        /*  THE DESK'S FIRST ANSWER AFTER GO.DOT'S LAST WRITE OF THE ADDRESS
            (2026-10-03, Doh! D3, namespace draft §24.13): set by the first
            observation since that write and by no later one, forgotten by the
            next write. What a desk that quantises - a motor fader, a dB-mapped
            float - made of the value it was sent, which is not bit-equal to it:
            Doh! reads a later answer differing from both as a hand on the desk,
            and this one as the desk's own echo. Nothing else reads it. */
        const osc::Values* firstObservedOf (const std::string& address) const;

        /*  WHEN the observation was taken, or -1 when there is none - so that a
            reader waiting for the sweep it just asked for can tell a fresh
            answer from last second's. */
        std::int64_t observedAtTick (const std::string& address) const;

        /** What a mount declared, or nullptr if it is not loaded. */
        const MountDeclaration* declarationOf (const std::string& mountId) const;

        /** The mount whose prefix covers an address, or an empty string. */
        std::string mountOf (const std::string& address) const;

        /*  Every mount the table holds, by identifier, in a stable order.
            What the refresh walks to find the devices the document no longer
            declares. */
        std::vector<std::string> ids() const;

        /*  RADIO MICS, WATCHED (namespace draft §161, BOW): each channel of a
            device whose preset has a watch map, read from what it was last
            heard saying - for every channel, watched or not: which are watched
            is the client's reading of the runs, and none of the engine's
            business. A Spectera's channels are its paired packs, whichever it
            has spoken of. Never saved. */
        struct WatchedChannel
        {
            std::string key;
            watch::Reading reading;
        };

        /** The devices with a watch map, in id order. */
        std::vector<std::string> watchingMounts() const;

        /** A device's watch map, or nullptr. */
        const watch::Map* watchOf (const std::string& mountId) const;

        /** A device's channels as last heard, in the map's order (a collection's by key). */
        std::vector<WatchedChannel> watchReadings (const std::string& mountId) const;

        /** The tick the device last reported anything on, or -1: how a receiver gone quiet is told. */
        std::int64_t lastHeardTickOf (const std::string& mountId) const
        {
            const auto found = lastHeardTicks.find (mountId);
            return found == lastHeardTicks.end() ? -1 : found->second;
        }

        /*  Moves when anything a watch map reads is heard or forgotten, or a
            watching device is loaded or let go: what the tree rebuilds the
            published readings by. */
        std::uint64_t watchRevision() const noexcept { return watchVersion; }

    private:
        struct Entry
        {
            MountDeclaration declaration;
            std::vector<Node> nodes;      // sorted by address
            std::vector<std::string> warnings;
            std::string getTemplate;
            std::string subscribeTemplate;
            std::vector<std::vector<std::string>> sampleLayouts;
            std::map<std::string, std::string> collectionIds;
            std::map<std::string, std::vector<std::string>> carryFields;
            watch::Map watch;
            std::string watchBase;
            std::set<std::string> watchAddresses;   // every address a channel's role reads
        };

        Node* findNode (const std::string& address);

        /** Whether an address heard is one a watch map reads; bumps `watchVersion` when it is. */
        void touchWatch (const std::string& address);

        std::uint64_t watchVersion = 1;

        /** Whether a part above `address` says it takes what it does not list (GODOT.OPEN). */
        bool underOpenPart (const std::string& address);

        /** A change of shape: the version moves and the written set is let go. */
        void bumpShape();

        /** Bumped by every change of shape. See `revision`. */
        std::uint64_t version = 1;

        /** Bumped by every write, and the addresses written since the shape moved. */
        std::uint64_t valueVersion = 1;
        std::set<std::string> written;

        std::map<std::string, Entry> mounts;   // by mount id, so the order is stable

        const MountLeaders* leading = nullptr;

        /** The declaration as it is kept: turned to the host that leads. */
        MountDeclaration kept (const MountDeclaration& mount) const
        {
            return asReached (mount, leading != nullptr && leading->secondLeads (mount.id));
        }

        /*  Read-backs, by address, separate from the nodes because they are a
            different fact about the same thing and because a reload of the
            namespace must not carry one across. */
        std::map<std::string, osc::Values> readbacks;
        std::map<std::string, std::string> replies;

        /** Observations, by address, and the tick each was taken on. See `noteObservation`. */
        std::map<std::string, osc::Values> observations;
        std::map<std::string, std::int64_t> observedTicks;

        /** The first observation since the last write, by address. See `firstObservedOf`. */
        std::map<std::string, osc::Values> firstObservations;

        /** The writes made to each address. See `writesOf`. */
        std::map<std::string, std::int64_t> writeCounts;

        /** The reports heard from each device. See `noteHeard`. */
        std::map<std::string, std::uint64_t> heardCounts;
        std::map<std::string, std::int64_t> heardTicks;
        std::map<std::string, std::int64_t> lastHeardTicks;   // by mount id

        /*  By mount id, and kept for mounts that are not in `mounts` at all -
            a device refused for having no port never became an entry, and the
            sentence saying so is the only thing anybody can act on. */
        std::map<std::string, std::string> problems;
        std::map<std::string, std::string> heldDescriptions;
    };
}

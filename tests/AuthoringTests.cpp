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

/*
    Authoring from a processor (namespace draft §56): a processor declares
    itself and writes cues into the show, and is answered.

    THE PROCESSOR IS A REAL SOCKET. Its declare and its captures are submitted
    under a `udp:` origin naming that socket's port, exactly as serve stamps a
    datagram, and the answers are read off it after the flush - so a case about
    an answer tests the bytes a processor would get, not a queue.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/Engine.h>
#include <wfg/engine/command/Command.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>
#include <wfg/engine/log/Replay.h>
#include <wfg/engine/osc/OscCodec.h>
#include <wfg/engine/osc/UdpEndpoint.h>
#include <wfg/engine/tree/AuthoringCommands.h>
#include <wfg/engine/tree/PresetCommands.h>
#include <wfg/engine/tree/PresetTable.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/MountFetcher.h>
#include <wfg/engine/tree/RawSender.h>
#include <wfg/engine/tree/TreeCommands.h>
#include <wfg/engine/tree/MountSender.h>

#include "TestSupport.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace wfg;

namespace
{
    osc::Value text (const std::string& s) { return osc::Value::string (s); }
    osc::Value number (int n) { return osc::Value::int32 (n); }

    /*  A socket that keeps what it was sent. */
    struct Socket
    {
        Socket()
        {
            const auto started = endpoint.start (0, [this] (osc::Datagram datagram)
                                                    {
                                                        const std::lock_guard<std::mutex> lock { guard };
                                                        received.push_back (std::move (datagram));
                                                    });
            REQUIRE (started);
        }

        ~Socket() { endpoint.stop(); }

        int port() const { return endpoint.boundPort(); }

        std::size_t count() const
        {
            const std::lock_guard<std::mutex> lock { guard };
            return received.size();
        }

        bool waitFor (std::size_t howMany, int millisecondsAtMost = 4000)
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds (millisecondsAtMost);

            while (std::chrono::steady_clock::now() < deadline)
            {
                if (count() >= howMany)
                    return true;

                std::this_thread::sleep_for (std::chrono::milliseconds (2));
            }

            return count() >= howMany;
        }

        /** The address and string arguments of the `at`-th datagram. */
        std::vector<std::string> words (std::size_t at) const
        {
            const std::lock_guard<std::mutex> lock { guard };
            REQUIRE (at < received.size());

            const auto& bytes = received[at].bytes;
            const auto decoded = osc::decode (bytes.data(), bytes.size());
            REQUIRE (decoded.ok);

            std::vector<std::string> out { decoded.packet.address };

            for (const auto& value : decoded.packet.args)
                out.push_back (value.isString() ? value.getString()
                                                : value.isInt32() ? std::to_string (value.getInt32()) : std::string {});
            return out;
        }

        mutable std::mutex guard;
        std::vector<osc::Datagram> received;
        osc::UdpEndpoint endpoint;
    };

    struct AuthoringRig
    {
        AuthoringRig()
            : answers (goDot.endpoint)
        {
            engine.log().openInMemory ({});
            doc::registerDocumentCommands (engine.commands(), document);
            tree::registerAuthoringCommands (engine.commands(), document, answers, {}, [this] { return place; });

            /*  One undo step per applied command, as serve cuts them. */
            engine.setBeforeApply ([this] (const Command& command, const Event& submitted,
                                           const std::vector<osc::Value>& coerced, std::int64_t tickIndex)
                                   {
                                       document.beginTransaction (command.name, tickIndex, submitted.origin, coerced);
                                   });

            listId = document.createList ("Sound").id;
        }

        /** The processor's origin, as serve stamps its datagrams. */
        std::string fromProcessor() const { return "udp:127.0.0.1:" + std::to_string (processor.port()); }

        Engine::TickResult apply (const std::string& origin, const std::string& command, std::vector<osc::Value> args)
        {
            REQUIRE (engine.submit (origin, command, std::move (args)));
            const auto result = engine.processTick (tick++);
            answers.flush();
            return result;
        }

        Engine::TickResult declare (const std::string& prefix = "/proc")
        {
            root = prefix;
            return apply (fromProcessor(), "mount.declare",
                          { text (prefix), number (processor.port()), number (0), text ("Processor") });
        }

        /** A capture from the processor: the root it declared, the seven-string head, then the pairs. */
        Engine::TickResult capture (const std::string& where, const std::string& target, const std::string& id,
                                    const std::vector<std::pair<std::string, std::string>>& pairs,
                                    const std::string& name = "Snap", const std::string& origin = {})
        {
            std::vector<osc::Value> args { text (root), text (where), text (target), text (id), text (name),
                                           text (""), text (""), text ("") };

            for (const auto& [address, value] : pairs)
            {
                args.push_back (text (address));
                args.push_back (text (value));
            }

            return apply (origin.empty() ? fromProcessor() : origin, "cue.capture", std::move (args));
        }

        std::string attribute (const std::string& address) const
        {
            return document.getAttribute (address).value_or (std::string {});
        }

        std::vector<std::string> memberIds (const std::string& parentId) const
        {
            std::vector<std::string> ids;
            for (const auto& child : document.findById (parentId))
                if (child.hasProperty ("id") && ! child.hasType ("Message"))
                    ids.push_back (child.getProperty ("id").toString().toStdString());
            return ids;
        }

        /** The cue's further messages, in order: address and value of each. */
        std::vector<std::pair<std::string, std::string>> messagesOf (const std::string& cueId) const
        {
            std::vector<std::pair<std::string, std::string>> out;
            for (const auto& child : document.findById (cueId))
                if (child.hasType ("Message"))
                    out.emplace_back (child.getProperty ("address").toString().toStdString(),
                                      child.getProperty ("value").toString().toStdString());
            return out;
        }

        LogRecord lastRecord()
        {
            const auto parsed = LogFile::parse (engine.log().contents());
            REQUIRE (! parsed.records.empty());
            return parsed.records.back();
        }

        Socket processor;
        Socket goDot;
        std::string root = "/proc";
        tree::RawSender answers;

        /*  Where the window would put a new cue (§92): its pick and the list it
            shows, as serve's window tells the engine. Empty: no window. */
        tree::HandsPlace place;
        Engine engine;
        doc::ShowDocument document;
        std::string listId;
        std::int64_t tick = 1;
    };

    std::string onlyMount (const doc::ShowDocument& document)
    {
        const auto ids = tree::declaredMountIds (document);
        REQUIRE (ids.size() == 1u);
        return ids.front();
    }
}

//==============================================================================
TEST_CASE ("authoring: a processor declares itself and becomes a device, answered created")
{
    AuthoringRig rig;

    CHECK (rig.declare().applied == 1u);

    const auto deviceId = onlyMount (rig.document);
    const auto declaration = tree::mountDeclarationFor (rig.document, deviceId);
    REQUIRE (declaration);
    CHECK (declaration->prefix == "/proc");
    CHECK (declaration->host == "127.0.0.1");
    CHECK (declaration->port == rig.processor.port());
    CHECK (declaration->name == "Processor");
    CHECK (declaration->rx);
    CHECK (declaration->tx);

    /*  THE HOST RIDES ON THE RECORD, so a replay - which has no datagram to
        read it from - makes the same device. */
    const auto record = rig.lastRecord();
    REQUIRE (record.args.size() == 6u);
    CHECK (record.args[4].getString() == deviceId);
    CHECK (record.args[5].getString() == "127.0.0.1");

    REQUIRE (rig.processor.waitFor (1));
    CHECK (rig.processor.words (0) == std::vector<std::string> { "/godot/declared", deviceId, "created" });
}

TEST_CASE ("authoring: a processor that says it reads bundles has Bundles switched on, and never off (§88, AVE)")
{
    AuthoringRig rig;

    REQUIRE (rig.apply (rig.fromProcessor(), "mount.declare",
                        { text ("/proc"), number (rig.processor.port()), number (0), text ("Processor"),
                          text (""), text (""), number (1) }).applied == 1u);

    const auto deviceId = onlyMount (rig.document);
    REQUIRE (tree::mountDeclarationFor (rig.document, deviceId));
    CHECK (tree::mountDeclarationFor (rig.document, deviceId)->bundles);
    CHECK (tree::mountDeclarationFor (rig.document, deviceId)->perTick == 20);

    //  On the record, so a replay makes the same device.
    const auto record = rig.lastRecord();
    REQUIRE (record.args.size() == 7u);
    CHECK (record.args[6].getInt32() == 1);

    /*  Off - by hand, or a device made by a sender that did not say - and the
        next declare that says so switches it back on (the author, 2026-10-18:
        his WFS-DIY device stayed off through every later declare). */
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deviceId + "/bundles", "false").ok);
    REQUIRE (rig.apply (rig.fromProcessor(), "mount.declare",
                        { text ("/proc"), number (rig.processor.port()), number (0), text ("Processor"),
                          text (""), text (""), number (1) }).applied == 1u);
    CHECK (tree::mountDeclarationFor (rig.document, deviceId)->bundles);

    //  A declare saying it does not read them, or saying nothing, never switches them off.
    REQUIRE (rig.apply (rig.fromProcessor(), "mount.declare",
                        { text ("/proc"), number (rig.processor.port()), number (0), text ("Processor"),
                          text (""), text (""), number (0) }).applied == 1u);
    CHECK (tree::mountDeclarationFor (rig.document, deviceId)->bundles);
    REQUIRE (rig.declare ("/proc").applied == 1u);
    CHECK (tree::mountDeclarationFor (rig.document, deviceId)->bundles);

    //  And one that says nothing is made as it always was.
    REQUIRE (rig.declare ("/other").applied == 1u);
    for (const auto& id : tree::declaredMountIds (rig.document))
        if (id != deviceId)
            CHECK_FALSE (tree::mountDeclarationFor (rig.document, id)->bundles);
}

TEST_CASE ("authoring: declaring again moves where the device is and keeps what the operator decided")
{
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);
    const auto deviceId = onlyMount (rig.document);

    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deviceId + "/name", "Spatial desk").ok);
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deviceId + "/rx", "false").ok);

    Socket moved;
    REQUIRE (rig.apply (rig.fromProcessor(), "mount.declare",
                        { text ("/proc"), number (moved.port()), number (5005), text ("Processor") }).applied == 1u);

    CHECK (tree::declaredMountIds (rig.document).size() == 1u);
    const auto declaration = tree::mountDeclarationFor (rig.document, deviceId);
    REQUIRE (declaration);
    CHECK (declaration->port == moved.port());
    CHECK (declaration->queryPort == 5005);
    CHECK (declaration->name == "Spatial desk");
    CHECK_FALSE (declaration->rx);

    REQUIRE (moved.waitFor (1));
    CHECK (moved.words (0) == std::vector<std::string> { "/godot/declared", deviceId, "updated" });
}

TEST_CASE ("authoring: a declare is refused for a reserved root, a bad port, no host and a locked show")
{
    AuthoringRig rig;

    SUBCASE ("a script with no host is bad-value, and nobody is answered")
    {
        CHECK (rig.apply ("cli", "mount.declare",
                          { text ("/proc"), number (rig.processor.port()), number (0), text ("P") }).rejected == 1u);
        CHECK (tree::declaredMountIds (rig.document).empty());
    }

    SUBCASE ("a root under Go.dot's own is bad-value, answered")
    {
        CHECK (rig.declare ("/godot/proc").rejected == 1u);
        CHECK (rig.declare ("/ui").rejected == 1u);
        CHECK (rig.declare ("/").rejected == 1u);
        CHECK (rig.declare ("/two roots").rejected == 1u);
        CHECK (tree::declaredMountIds (rig.document).empty());

        REQUIRE (rig.processor.waitFor (4));
        CHECK (rig.processor.words (0)[2] == "bad-value");
    }

    SUBCASE ("port nought is bad-value")
    {
        CHECK (rig.apply (rig.fromProcessor(), "mount.declare",
                          { text ("/proc"), number (0), number (0), text ("P") }).rejected == 1u);
    }

    SUBCASE ("a locked show refuses, and says so")
    {
        REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
        CHECK (rig.declare().rejected == 1u);
        REQUIRE (rig.processor.waitFor (1));
        CHECK (rig.processor.words (0)[2] == "locked");
    }
}

//==============================================================================
TEST_CASE ("authoring: a capture lands after the cue picked in the window as one OSC cue, its messages in order, one undo step")
{
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);
    REQUIRE (rig.processor.waitFor (1));

    const auto first = rig.document.createCue (rig.listId, 0, "memo", "First").id;
    const auto second = rig.document.createCue (rig.listId, 1, "memo", "Second").id;

    //  Picked in the window, where a cue made by hand would follow it (§92); the standby elsewhere.
    rig.place = { first, rig.listId };
    REQUIRE (rig.document.setAttribute ("/godot/list/" + rig.listId + "/standby", second).ok);

    const auto outcome = rig.capture ("standby", "", "", { { "/proc/a", "i:3" }, { "/proc/b", "f:0.5" },
                                                         { "/proc/c", "s:\"x y\"" } });
    REQUIRE (outcome.applied == 1u);

    const auto record = rig.lastRecord();
    const auto cueId = record.args[3].getString();
    REQUIRE (cueId.size() == 8u);

    CHECK (rig.memberIds (rig.listId) == std::vector<std::string> { first, cueId, second });
    CHECK (rig.document.findById (cueId).hasType ("Osc"));
    CHECK (rig.attribute ("/godot/cue/" + cueId + "/address") == "/proc/a");
    CHECK (rig.attribute ("/godot/cue/" + cueId + "/value") == "i:3");
    CHECK (rig.attribute ("/godot/cue/" + cueId + "/name") == "Snap");
    CHECK (rig.messagesOf (cueId) == std::vector<std::pair<std::string, std::string>> {
                                         { "/proc/b", "f:0.5" }, { "/proc/c", "s:\"x y\"" } });

    /*  THE MESSAGES' IDENTIFIERS ON THE RECORD, in order, so a replay draws none. */
    CHECK (record.args[7].getString().size() == 17u);

    /*  AND THE PLACE IT CHOSE (§92): after the picked cue - so a replay, which
        has no window, lands it there again. */
    CHECK (record.args[1].getString() == "after");
    CHECK (record.args[2].getString() == first);

    REQUIRE (rig.processor.waitFor (2));
    CHECK (rig.processor.words (1) == std::vector<std::string> { "/godot/captured", cueId, "created", "", "Snap" });

    REQUIRE (rig.apply ("cli", "undo", {}).applied == 1u);
    CHECK_FALSE (rig.document.findById (cueId).isValid());
    CHECK (rig.memberIds (rig.listId) == std::vector<std::string> { first, second });
}

TEST_CASE ("authoring: with nothing picked a capture lands at the end of the list the window shows, never among a sampler's members, and the record names the place (§92)")
{
    /*  The author, 2026-10-19: "Creating a cue from WFS-DIY puts it after the
        playhead cursor and not after the selected item", then, asked: "After
        the pick like creating any other cue manually. And at the end if no
        cue is picked." */
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);

    const auto first = rig.document.createCue (rig.listId, 0, "memo", "First").id;
    const auto second = rig.document.createCue (rig.listId, 1, "memo", "Second").id;
    REQUIRE (rig.document.setAttribute ("/godot/list/" + rig.listId + "/standby", first).ok);

    SUBCASE ("nothing picked: the end of the list shown, not after the standby")
    {
        rig.place = { "", rig.listId };
        REQUIRE (rig.capture ("standby", "", "", { { "/proc/a", "i:1" } }).applied == 1u);

        const auto record = rig.lastRecord();
        const auto cueId = record.args[3].getString();
        CHECK (rig.memberIds (rig.listId) == std::vector<std::string> { first, second, cueId });
        CHECK (record.args[1].getString() == "list");
        CHECK (record.args[2].getString() == rig.listId);
    }

    SUBCASE ("another list shown: the end of that one")
    {
        const auto other = rig.document.createList ("Video").id;
        rig.place = { "", other };
        REQUIRE (rig.capture ("standby", "", "", { { "/proc/a", "i:1" } }).applied == 1u);

        const auto cueId = rig.lastRecord().args[3].getString();
        CHECK (rig.memberIds (other) == std::vector<std::string> { cueId });
    }

    SUBCASE ("a sampler's member picked: just after the sampler, as the window's own buttons put one")
    {
        const auto bank = rig.document.createCue (rig.listId, 1, "group", "Bank").id;
        REQUIRE (! bank.empty());
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + bank + "/mode", "sampler").ok);
        const auto member = rig.document.createCue (bank, 0, "media", "Hit").id;
        REQUIRE (! member.empty());

        rig.place = { member, rig.listId };
        REQUIRE (rig.capture ("standby", "", "", { { "/proc/a", "i:1" } }).applied == 1u);

        const auto record = rig.lastRecord();
        const auto cueId = record.args[3].getString();
        CHECK (rig.memberIds (rig.listId) == std::vector<std::string> { first, bank, cueId, second });
        CHECK (rig.memberIds (bank) == std::vector<std::string> { member });
        CHECK (record.args[1].getString() == "after");
        CHECK (record.args[2].getString() == member);
    }

    SUBCASE ("a pick the show no longer has: the end of the list")
    {
        rig.place = { "GONE2345", rig.listId };
        REQUIRE (rig.capture ("standby", "", "", { { "/proc/a", "i:1" } }).applied == 1u);

        const auto cueId = rig.lastRecord().args[3].getString();
        CHECK (rig.memberIds (rig.listId) == std::vector<std::string> { first, second, cueId });
    }

    SUBCASE ("as the record says it - `after` a cue - with no window, as a replay has none")
    {
        REQUIRE (rig.capture ("after", first, "", { { "/proc/a", "i:1" } }).applied == 1u);

        const auto cueId = rig.lastRecord().args[3].getString();
        CHECK (rig.memberIds (rig.listId) == std::vector<std::string> { first, cueId, second });

        //  After a cue the show does not have: refused, nothing written.
        CHECK (rig.capture ("after", "GONE2345", "", { { "/proc/a", "i:2" } }).rejected == 1u);
        CHECK (rig.memberIds (rig.listId).size() == 3u);
    }
}

TEST_CASE ("authoring: a capture under the processor's root lands on it with a device of several roots declared beside")
{
    /*  Namespace draft §57, AFK: a preset rooted at "/" gives its device the
        file's first-level names as prefixes, never "/" itself, so the longest
        match that finds a capture's device (AES) is undisturbed - said here
        so that it stays so. */
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);
    REQUIRE (rig.processor.waitFor (1));
    REQUIRE (rig.document.createMount ("/ch /bus /dca", {}).ok);

    const auto first = rig.document.createCue (rig.listId, 0, "memo", "First").id;
    REQUIRE (rig.document.setAttribute ("/godot/list/" + rig.listId + "/standby", first).ok);

    const auto outcome = rig.capture ("standby", "", "", { { "/proc/a", "i:3" } });
    REQUIRE (outcome.applied == 1u);
    const auto cueId = rig.lastRecord().args[3].getString();

    REQUIRE (rig.processor.waitFor (2));
    CHECK (rig.processor.words (1) == std::vector<std::string> { "/godot/captured", cueId, "created", "", "Snap" });

    //  And one aimed under the desk's roots is the desk's, answered to the processor that asked.
    CHECK (rig.capture ("standby", "", "", { { "/ch/01/fader", "f:0.5" } }).applied == 1u);
    REQUIRE (rig.processor.waitFor (3));
    CHECK (rig.processor.words (2)[2] == "created");
}

TEST_CASE ("authoring: with nothing standing by a capture lands at the end; with no list it is refused")
{
    SUBCASE ("the end of the focused list")
    {
        AuthoringRig rig;
        REQUIRE (rig.declare().applied == 1u);
        const auto only = rig.document.createCue (rig.listId, 0, "memo", "Only").id;

        REQUIRE (rig.capture ("standby", "", "", { { "/proc/a", "i:1" } }).applied == 1u);
        const auto cueId = rig.lastRecord().args[3].getString();
        CHECK (rig.memberIds (rig.listId) == std::vector<std::string> { only, cueId });
    }

    SUBCASE ("a named list, by name")
    {
        AuthoringRig rig;
        REQUIRE (rig.declare().applied == 1u);
        const auto other = rig.document.createList ("Video").id;

        REQUIRE (rig.capture ("list", "Video", "", { { "/proc/a", "i:1" } }).applied == 1u);
        const auto cueId = rig.lastRecord().args[3].getString();
        CHECK (rig.memberIds (other) == std::vector<std::string> { cueId });
    }

    SUBCASE ("no list at all")
    {
        AuthoringRig rig;
        REQUIRE (rig.declare().applied == 1u);

        /*  The show's last cue list may not be deleted (namespace draft §85); a
            show with none - an old file, say - is made by hand. */
        CHECK (rig.document.remove (rig.listId).reason == std::string ("last-list"));
        auto lists = rig.document.root().getChildWithName ("Lists");
        lists.removeChild (rig.document.findById (rig.listId), nullptr);
        REQUIRE_FALSE (rig.document.findById (rig.listId).isValid());

        CHECK (rig.capture ("standby", "", "", { { "/proc/a", "i:1" } }).rejected == 1u);
    }
}

TEST_CASE ("authoring: the identifier updates the cue where it stands, and a deleted one is made again")
{
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);

    REQUIRE (rig.capture ("standby", "", "KEEP1234", { { "/proc/a", "i:1" }, { "/proc/b", "i:2" } }).applied == 1u);
    const auto end = rig.document.createCue (rig.listId, 5, "memo", "After").id;

    REQUIRE (rig.capture ("standby", "", "KEEP1234", { { "/proc/a", "i:9" }, { "/proc/c", "i:3" }, { "/proc/d", "i:4" } },
                          "Snap again").applied == 1u);

    CHECK (rig.memberIds (rig.listId) == std::vector<std::string> { "KEEP1234", end });
    CHECK (rig.attribute ("/godot/cue/KEEP1234/value") == "i:9");
    CHECK (rig.attribute ("/godot/cue/KEEP1234/name") == "Snap again");
    CHECK (rig.messagesOf ("KEEP1234") == std::vector<std::pair<std::string, std::string>> {
                                              { "/proc/c", "i:3" }, { "/proc/d", "i:4" } });

    REQUIRE (rig.processor.waitFor (3));
    CHECK (rig.processor.words (2)[2] == "updated");

    /*  ONE STEP: an undo puts the first capture back whole. */
    REQUIRE (rig.apply ("cli", "undo", {}).applied == 1u);
    CHECK (rig.attribute ("/godot/cue/KEEP1234/value") == "i:1");
    CHECK (rig.messagesOf ("KEEP1234") == std::vector<std::pair<std::string, std::string>> { { "/proc/b", "i:2" } });

    REQUIRE (rig.document.remove ("KEEP1234").ok);
    REQUIRE (rig.capture ("standby", "", "KEEP1234", { { "/proc/a", "i:5" } }).applied == 1u);
    CHECK (rig.document.findById ("KEEP1234").isValid());
}

TEST_CASE ("authoring: a cue named by number is replaced; a chunk appends; the wrong kind is refused")
{
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);

    REQUIRE (rig.capture ("standby", "", "NVMB0001", { { "/proc/a", "i:1" } }).applied == 1u);
    REQUIRE (rig.document.setAttribute ("/godot/cue/NVMB0001/number", "12.5").ok);

    REQUIRE (rig.capture ("cue", "12.5", "", { { "/proc/z", "i:7" } }).applied == 1u);
    CHECK (rig.attribute ("/godot/cue/NVMB0001/address") == "/proc/z");

    REQUIRE (rig.capture ("more", "NVMB0001", "NVMB0001", { { "/proc/y", "i:8" } }, "").applied == 1u);
    CHECK (rig.messagesOf ("NVMB0001") == std::vector<std::pair<std::string, std::string>> { { "/proc/y", "i:8" } });

    const auto memo = rig.document.createCue (rig.listId, 0, "memo", "Words").id;
    CHECK (rig.capture ("standby", "", memo, { { "/proc/a", "i:1" } }).rejected == 1u);
    CHECK (rig.capture ("cue", "99", "", { { "/proc/a", "i:1" } }).rejected == 1u);
}

TEST_CASE ("authoring: a capture of 7,500 pairs in chunks, all in one tick, lands whole and walks nothing (§88)")
{
    /*  THE AUTHOR'S EXPORT, LARGER (namespace draft §88): WFS-DIY sent 190 chunks
        back to back and they were applied in one tick, which took fourteen
        seconds - every pair read every device's rows by address, each read a
        walk of the show. Now the devices are read once and the show is never
        walked; this counts the walks rather than timing the tick, which a
        runner's speed would decide. */
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);

    static constexpr int pairsInAll = 7500;
    static constexpr int pairsPerChunk = 28;
    const std::string cueId = "BGCQ0001";

    const auto submitAll = [&rig, &cueId] (const std::string& value)
    {
        for (int first = 0; first < pairsInAll; first += pairsPerChunk)
        {
            std::vector<osc::Value> args { text (rig.root), text (first == 0 ? "standby" : "more"),
                                           text (first == 0 ? "" : cueId), text (cueId),
                                           text (first == 0 ? "Seventy inputs" : ""), text (""), text (""),
                                           text ("") };

            for (int n = first; n < std::min (first + pairsPerChunk, pairsInAll); ++n)
            {
                args.push_back (text ("/proc/input/" + std::to_string (n / 100 + 1) + "/p" + std::to_string (n % 100)));
                args.push_back (text (value));
            }

            REQUIRE (rig.engine.submit (rig.fromProcessor(), "cue.capture", std::move (args)));
        }

        const auto result = rig.engine.processTick (rig.tick++);
        rig.answers.flush();
        return result;
    };

    const auto chunks = static_cast<std::size_t> ((pairsInAll + pairsPerChunk - 1) / pairsPerChunk);

    SUBCASE ("made, then made again in place")
    {
        REQUIRE (submitAll ("f:0.5").applied == chunks);

        auto messages = rig.messagesOf (cueId);
        REQUIRE (messages.size() == static_cast<std::size_t> (pairsInAll - 1));
        CHECK (rig.attribute ("/godot/cue/" + cueId + "/address") == "/proc/input/1/p0");
        CHECK (messages.front() == std::pair<std::string, std::string> { "/proc/input/1/p1", "f:0.5" });
        CHECK (messages.back() == std::pair<std::string, std::string> { "/proc/input/75/p99", "f:0.5" });

        REQUIRE (submitAll ("f:0.25").applied == chunks);

        messages = rig.messagesOf (cueId);
        REQUIRE (messages.size() == static_cast<std::size_t> (pairsInAll - 1));
        CHECK (messages[1234].second == "f:0.25");
        CHECK (rig.memberIds (rig.listId) == std::vector<std::string> { cueId });

        CHECK (rig.document.idWalksTaken() == 0);
    }
}

TEST_CASE ("authoring: a capture is checked whole before anything is written")
{
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);
    REQUIRE (rig.document.createMount ("/other", {}).ok);
    const auto before = doc::CanonicalXml::write (rig.document);

    CHECK (rig.capture ("standby", "", "", {}).rejected == 1u);                                        // no pairs
    CHECK (rig.capture ("somewhere", "", "", { { "/proc/a", "i:1" } }).rejected == 1u);                  // where
    CHECK (rig.capture ("standby", "", "", { { "/proc/a", "i:1" }, { "/proc/b", "x:1" } }).rejected == 1u);  // atom
    CHECK (rig.capture ("standby", "", "", { { "/nowhere/a", "i:1" } }).rejected == 1u);                 // no device
    CHECK (rig.capture ("standby", "", "", { { "/proc/a", "i:1" }, { "/other/b", "i:1" } }).rejected == 1u);  // two

    CHECK (doc::CanonicalXml::write (rig.document) == before);

    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
    CHECK (rig.capture ("standby", "", "", { { "/proc/a", "i:1" } }).rejected == 1u);
}

TEST_CASE ("authoring: the answer goes to the device the sender is, else to the device the cue aims at")
{
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);

    Socket desk;
    const auto deskId = rig.document.createMount ("/desk", {}).id;
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deskId + "/host", "127.0.0.1").ok);
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deskId + "/port", std::to_string (desk.port())).ok);

    /*  From the processor, aimed at the desk: the processor hears it. Both
        declared devices hold 127.0.0.1 here, so the first in document order -
        the processor's own - is the sender's. */
    REQUIRE (rig.capture ("standby", "", "", { { "/desk/fader", "f:0.5" } }).applied == 1u);
    REQUIRE (rig.processor.waitFor (2));

    /*  From a script: the device the cue aims at hears it. */
    REQUIRE (rig.engine.submit ("cli", "cue.capture",
                                { text ("standby"), text (""), text (""), text ("S"), text (""), text (""), text (""),
                                  text ("/desk/fader"), text ("f:0.25") }));
    rig.engine.processTick (rig.tick++);
    REQUIRE (rig.answers.waiting().size() == 1u);
    CHECK (rig.answers.waiting().front().port == desk.port());
    rig.answers.flush();
    REQUIRE (desk.waitFor (1));
}

TEST_CASE ("authoring: two processors at one address, naming no sender, each hear their own capture's answer (ARQ)")
{
    /*  WFS-DIY AND S21_HIJACK ON ONE LAPTOP, both sending from sockets other
        than the ones they receive on - a JUCE sender's, a fresh one per export
        - and the desk S21_HiJack captures for somewhere else. Until 2026-10-17
        the first of the two in the document heard every answer. These are
        captures in the form before that day, which name no sender, as the
        builds already released send them. */
    AuthoringRig rig;
    Socket wfs;
    Socket s21;
    Socket sender;
    const auto fromSender = "udp:127.0.0.1:" + std::to_string (sender.port());

    REQUIRE (rig.apply (fromSender, "mount.declare", { text ("/wfs"), number (wfs.port()), number (0), text ("WFS-DIY") }).applied == 1u);
    REQUIRE (rig.apply (fromSender, "mount.declare", { text ("/s21"), number (s21.port()), number (0), text ("S21") }).applied == 1u);

    const auto deskId = rig.document.createMount ("/desk", {}).id;
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deskId + "/host", "10.255.255.1").ok);
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deskId + "/port", "8000").ok);

    /*  The ports a capture from `origin` aimed at `address` is answered at,
        read off the queue before it leaves. */
    const auto answeredAt = [&rig] (const std::string& origin, const std::string& address)
    {
        REQUIRE (rig.engine.submit (origin, "cue.capture",
                                    { text ("standby"), text (""), text (""), text ("S"), text (""), text (""), text (""),
                                      text (address), text ("f:0.5") }));
        CHECK (rig.engine.processTick (rig.tick++).applied == 1u);

        std::vector<int> ports;
        for (const auto& each : rig.answers.waiting())
        {
            CHECK (each.host == "127.0.0.1");
            ports.push_back (each.port);
        }

        rig.answers.flush();
        return ports;
    };

    SUBCASE ("a capture for its own root is answered to that processor alone")
    {
        CHECK (answeredAt (fromSender, "/wfs/input/1/x") == std::vector<int> { wfs.port() });
        CHECK (answeredAt (fromSender, "/s21/snapshot/recall") == std::vector<int> { s21.port() });
    }

    SUBCASE ("a capture for the desk is answered to both, which cannot be told apart")
    {
        CHECK (answeredAt (fromSender, "/desk/fader") == std::vector<int> { wfs.port(), s21.port() });

        //  Each socket heard its declare's answer first, then the same capture's.
        REQUIRE (wfs.waitFor (2));
        REQUIRE (s21.waitFor (2));
        CHECK (wfs.words (1)[0] == "/godot/captured");
        CHECK (wfs.words (1) == s21.words (1));
    }

    SUBCASE ("sent from the socket it receives on, a processor is answered alone, whatever the cue aims at")
    {
        const auto fromS21 = "udp:127.0.0.1:" + std::to_string (s21.port());
        CHECK (answeredAt (fromS21, "/desk/fader") == std::vector<int> { s21.port() });
        CHECK (answeredAt (fromS21, "/wfs/input/1/x") == std::vector<int> { s21.port() });
    }

    SUBCASE ("two rows naming one socket hear it once")
    {
        const auto twinId = rig.document.createMount ("/twin", {}).id;
        REQUIRE (rig.document.setAttribute ("/godot/mount/" + twinId + "/host", "127.0.0.1").ok);
        REQUIRE (rig.document.setAttribute ("/godot/mount/" + twinId + "/port", std::to_string (wfs.port())).ok);

        CHECK (answeredAt (fromSender, "/desk/fader") == std::vector<int> { wfs.port(), s21.port() });
    }
}

TEST_CASE ("authoring: a capture that names its sender is answered to that device alone (ARR)")
{
    /*  THE SAME LAPTOP, the processors naming themselves: nothing about the
        socket a capture leaves from, or the device its cue aims at, decides
        any more. */
    AuthoringRig rig;
    Socket wfs;
    Socket s21;
    Socket sender;
    const auto fromSender = "udp:127.0.0.1:" + std::to_string (sender.port());

    REQUIRE (rig.apply (fromSender, "mount.declare", { text ("/wfs"), number (wfs.port()), number (0), text ("WFS-DIY") }).applied == 1u);
    REQUIRE (rig.apply (fromSender, "mount.declare", { text ("/s21"), number (s21.port()), number (0), text ("S21") }).applied == 1u);

    const auto deskId = rig.document.createMount ("/desk", {}).id;
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deskId + "/host", "10.255.255.1").ok);
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deskId + "/port", "8000").ok);

    const auto answeredAt = [&rig] (const std::string& origin, const std::string& from, const std::string& address,
                                    const std::string& id = {})
    {
        REQUIRE (rig.engine.submit (origin, "cue.capture",
                                    { text (from), text ("standby"), text (""), text (id), text ("S"), text (""),
                                      text (""), text (""), text (address), text ("f:0.5") }));
        CHECK (rig.engine.processTick (rig.tick++).applied == 1u);

        std::vector<int> ports;
        for (const auto& each : rig.answers.waiting())
            ports.push_back (each.port);

        rig.answers.flush();
        return ports;
    };

    SUBCASE ("each is answered alone, whatever its cue aims at")
    {
        CHECK (answeredAt (fromSender, "/s21", "/desk/fader") == std::vector<int> { s21.port() });
        CHECK (answeredAt (fromSender, "/wfs", "/desk/fader") == std::vector<int> { wfs.port() });
        CHECK (answeredAt (fromSender, "/s21", "/wfs/input/1/x") == std::vector<int> { s21.port() });

        //  From anywhere: the root names the device, the device says where it is.
        CHECK (answeredAt ("udp:10.9.9.9:4000", "/s21", "/desk/fader") == std::vector<int> { s21.port() });
    }

    SUBCASE ("a root no device holds, or none, is answered as a capture that names no sender")
    {
        CHECK (answeredAt (fromSender, "/nobody", "/desk/fader") == std::vector<int> { wfs.port(), s21.port() });
        CHECK (answeredAt (fromSender, "", "/wfs/input/1/x") == std::vector<int> { wfs.port() });
    }

    SUBCASE ("the record keeps the form it came in, and both replay")
    {
        CHECK (answeredAt (fromSender, "/s21", "/desk/fader", "9QWJ3T0E") == std::vector<int> { s21.port() });

        auto record = rig.lastRecord();
        REQUIRE (record.args.size() == 10u);
        CHECK (record.args[0].getString() == "/s21");
        CHECK (record.args[3].getString() == "9QWJ3T0E");

        REQUIRE (rig.engine.submit (fromSender, "cue.capture",
                                    { text ("standby"), text (""), text (""), text ("Old"), text (""), text (""),
                                      text (""), text ("/desk/fader"), text ("f:0.25") }));
        CHECK (rig.engine.processTick (rig.tick++).applied == 1u);
        rig.answers.flush();

        //  The older form kept too - its `where` now the place the capture chose (§92), the end of the list.
        record = rig.lastRecord();
        REQUIRE (record.args.size() == 9u);
        CHECK (record.args[0].getString() == "list");
        CHECK (record.args[2].getString().size() == 8u);
        CHECK (rig.attribute ("/godot/cue/" + record.args[2].getString() + "/name") == "Old");
    }
}

TEST_CASE ("authoring: the applied records rebuild the same show with no socket and nothing drawn")
{
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);
    REQUIRE (rig.capture ("standby", "", "", { { "/proc/a", "i:1" }, { "/proc/b", "i:2" }, { "/proc/c", "i:3" } }).applied == 1u);
    REQUIRE (rig.capture ("standby", "", "", { { "/proc/a", "i:4" } }).applied == 1u);

    const auto parsed = LogFile::parse (rig.engine.log().contents());

    /*  A second show, the same list, the records replayed under `cli` - no
        datagram, no socket - and the answers to nobody. */
    Engine engine;
    engine.log().openInMemory ({});
    doc::ShowDocument document;
    tree::RawSender nowhere;
    doc::registerDocumentCommands (engine.commands(), document);
    tree::registerAuthoringCommands (engine.commands(), document, nowhere);
    REQUIRE (document.createList ("Sound", rig.listId).ok);

    std::int64_t tick = 1;
    for (const auto& record : parsed.records)
    {
        if (record.kind != LogRecord::Kind::applied)
            continue;

        REQUIRE (engine.submit ("cli", record.command, record.args));
        CHECK (engine.processTick (tick++).applied == 1u);
    }

    nowhere.flush();
    CHECK (nowhere.sentCount() == 0u);
    CHECK (doc::CanonicalXml::write (document) == doc::CanonicalXml::write (rig.document));
}

TEST_CASE ("authoring: answers leave at the end of the tick, as raw datagrams")
{
    Socket to;
    Socket from;
    tree::RawSender answers { from.endpoint };

    answers.queue ("127.0.0.1", to.port(), osc::Packet::message ("/godot/captured", { text ("ABCDEFGH"), text ("created") }));
    answers.queue ("127.0.0.1", to.port(), osc::Packet::message ("/godot/captured", { text ("ABCDEFGH"), text ("appended") }));
    answers.queue ("127.0.0.1", 0, osc::Packet::message ("/godot/captured", {}));

    CHECK (answers.pending() == 2u);
    CHECK (answers.droppedCount() == 1u);
    CHECK (to.count() == 0u);

    answers.flush();

    REQUIRE (to.waitFor (2));
    CHECK (answers.sentCount() == 2u);
    CHECK (to.words (1)[2] == "appended");
    CHECK (to.received[0].senderPort == from.port());
}

TEST_CASE ("authoring: the origin's host")
{
    CHECK (tree::originHost ("udp:192.168.1.7:9000") == "192.168.1.7");
    CHECK (tree::originHost ("ws:10.0.0.2:51234") == "10.0.0.2");
    CHECK (tree::originHost ("udp:::1:9000") == "::1");
    CHECK (tree::originHost ("cli").empty());
    CHECK (tree::originHost ("mount:K3PV7WRB").empty());

    CHECK (tree::originPort ("udp:192.168.1.7:9000") == 9000);
    CHECK (tree::originPort ("ws:10.0.0.2:51234") == 51234);
    CHECK (tree::originPort ("udp:::1:9000") == 9000);
    CHECK (tree::originPort ("main:udp:10.0.0.7:9000") == 9000);
    CHECK_FALSE (tree::originPort ("cli"));
    CHECK_FALSE (tree::originPort ("udp:10.0.0.7"));
    CHECK_FALSE (tree::originPort ("udp:10.0.0.7:90x"));
    CHECK_FALSE (tree::originPort ("udp:10.0.0.7:0"));
}

//==============================================================================
TEST_CASE ("authoring: a node that takes no argument takes an empty value, and nothing else")
{
    tree::MountTable mounts;
    tree::MountDeclaration declaration;
    declaration.id = "DESK0001";
    declaration.prefix = "/desk";
    declaration.namespaceFile = "namespaces/desk.json";
    declaration.port = 9000;

    REQUIRE (mounts.load (declaration, R"JSON({ "FULL_PATH": "/", "CONTENTS": {
                 "go":    { "FULL_PATH": "/go", "ACCESS": 2 },
                 "stop":  { "FULL_PATH": "/stop", "TYPE": "N", "ACCESS": 2 },
                 "level": { "FULL_PATH": "/level", "TYPE": "f", "ACCESS": 3 } } })JSON").ok);

    CHECK (mounts.write ("/desk/go", osc::Values {}).ok);
    CHECK (mounts.write ("/desk/stop", osc::Values {}).ok);
    CHECK_FALSE (mounts.write ("/desk/go", osc::Value::int32 (1)).ok);
    CHECK_FALSE (mounts.write ("/desk/level", osc::Values {}).ok);
    CHECK (mounts.write ("/desk/level", osc::Value::float32 (0.5f)).ok);
}

TEST_CASE ("authoring: a declare with a query port asks for the description; one that changes nothing passes the lock")
{
    AuthoringRig rig;

    std::vector<std::string> asked;
    tree::registerAuthoringCommands (rig.engine.commands(), rig.document, rig.answers,
                                     [&asked] (const std::string& mountId, const std::string& host, int queryPort,
                                               const std::string& prefix)
                                     { asked.push_back (mountId + " " + host + " " + std::to_string (queryPort) + " " + prefix); });

    REQUIRE (rig.apply (rig.fromProcessor(), "mount.declare",
                        { text ("/proc"), number (rig.processor.port()), number (5005), text ("Processor") }).applied == 1u);
    const auto deviceId = onlyMount (rig.document);
    REQUIRE (asked.size() == 1u);
    CHECK (asked[0] == deviceId + " 127.0.0.1 5005 /proc");

    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);

    //  The same declare again: nothing to edit, so answered and described again.
    CHECK (rig.apply (rig.fromProcessor(), "mount.declare",
                      { text ("/proc"), number (rig.processor.port()), number (5005), text ("Processor") }).applied == 1u);
    CHECK (asked.size() == 2u);

    //  A moved port is an edit: refused under the lock, and nothing asked.
    CHECK (rig.apply (rig.fromProcessor(), "mount.declare",
                      { text ("/proc"), number (rig.processor.port()), number (6006), text ("Processor") }).rejected == 1u);
    CHECK (asked.size() == 2u);

    REQUIRE (rig.processor.waitFor (3));
    CHECK (rig.processor.words (1)[2] == "updated");
    CHECK (rig.processor.words (2)[2] == "locked");
}

TEST_CASE ("authoring: a fetched description is adopted, loaded and answered; a failed one keeps what was there")
{
    AuthoringRig rig;
    REQUIRE (rig.declare().applied == 1u);
    const auto deviceId = onlyMount (rig.document);
    const auto file = tree::MountFetcher::fileFor (deviceId);

    //  The bundle as the fetcher leaves it: the description beside the show.
    //  Its own name in this process: the C and fr_FR shards run this case side by side (2026-10-13).
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("wfg-authoring-" + juce::Uuid().toDashedString());
    REQUIRE (folder.getChildFile ("namespaces").createDirectory());
    REQUIRE (folder.getChildFile (file).replaceWithText (R"JSON({ "FULL_PATH": "/proc", "CONTENTS": {
                 "go": { "FULL_PATH": "/proc/go", "ACCESS": 2 },
                 "x":  { "FULL_PATH": "/proc/x", "TYPE": "i", "ACCESS": 3 } } })JSON"));

    tree::MountTable mounts;
    tree::registerDescriptionCommands (rig.engine.commands(), rig.document, mounts, folder, rig.answers);

    REQUIRE (rig.apply ("mount:" + deviceId, "mount.described",
                        { text (deviceId), text (file), number (2), text ("") }).applied == 1u);

    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/namespace") == file);
    const auto loaded = mounts.nodeCount (deviceId);
    CHECK (loaded >= 2u);
    CHECK (mounts.write ("/proc/go", osc::Values {}).ok);

    REQUIRE (rig.processor.waitFor (2));
    CHECK (rig.processor.words (1) == std::vector<std::string> { "/godot/described", deviceId, std::to_string (loaded), "" });

    //  A fetch that failed: what was loaded stays, and the device says why.
    REQUIRE (rig.apply ("mount:" + deviceId, "mount.described",
                        { text (deviceId), text (file), number (0), text ("could not read http://127.0.0.1:1/proc") }).applied == 1u);
    CHECK (mounts.nodeCount (deviceId) == loaded);
    CHECK (mounts.problemOf (deviceId).find ("could not read") != std::string::npos);

    REQUIRE (rig.processor.waitFor (3));
    CHECK (rig.processor.words (2)[3] == "could not read http://127.0.0.1:1/proc");

    //  And the fetch itself, against nothing listening: a problem, no file.
    const auto outcome = tree::MountFetcher::fetchNow ({ "NWHERE01", "127.0.0.1", 1, "/proc", folder }, 1000);
    CHECK_FALSE (outcome.problem.empty());
    CHECK_FALSE (folder.getChildFile (tree::MountFetcher::fileFor ("NWHERE01")).exists());

    folder.deleteRecursively();
}

//==============================================================================
//  A DEVICE FROM A PRESET (namespace draft §57, AFO).
namespace
{
    /*  The installed presets, read from the source tree as serve reads them
        beside the binary; `adm-osc` is the small one, so these cases load it. */
    const tree::PresetTable& installedPresets()
    {
        static const tree::PresetTable table = []
        {
            tree::PresetTable scanned;
            scanned.scan (std::string (WFG_REPO_ROOT) + "/presets/devices");
            return scanned;
        }();
        return table;
    }

    /*  UNIQUE PER PROCESS, not only per call: the C and fr_FR runs of this
        suite may run at once, and two of them picking the same not-yet-made
        name would delete each other's files at the end. */
    juce::File freshBundleFolder (const char* stem)
    {
        return juce::File::getSpecialLocation (juce::File::tempDirectory)
                 .getNonexistentChildFile (juce::String (stem) + "-" + juce::Uuid().toString().substring (0, 8), {}, false);
    }
}

TEST_CASE ("preset command: a device from a preset copies the file once, writes its rows, loads it, and records what it drew")
{
    AuthoringRig rig;
    tree::MountTable mounts;
    const auto folder = freshBundleFolder ("wfg-presets");
    tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &installedPresets());

    REQUIRE (installedPresets().find ("adm-osc") != nullptr);
    const auto nodes = installedPresets().find ("adm-osc")->nodeCount;

    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("adm-osc") }).applied == 1u);
    const auto record = rig.lastRecord();
    REQUIRE (record.args.size() == 11u);
    const auto deviceId = record.args[1].getString();
    REQUIRE (deviceId.size() == 8u);
    CHECK (record.args[2].getString() == "/adm");
    CHECK (record.args[3].getString() == "namespaces/adm-osc-v1.json");
    CHECK (record.args[4].getInt32() == 0);
    CHECK (record.args[5].getString() == "udp");
    CHECK (record.args[6].getInt32() == 1);
    CHECK (record.args[7].getString() == "length");
    CHECK (record.args[8].getString() == "osc");

    /*  THE FILE IS IN THE BUNDLE, so the show opens on a machine whose
        Go.dot has never seen the preset; the rows say where it came from. */
    CHECK (folder.getChildFile ("namespaces/adm-osc-v1.json").existsAsFile());
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/prefix") == "/adm");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/namespace") == "namespaces/adm-osc-v1.json");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/preset") == "adm-osc@1");

    /*  NO PORT IN THE PRESET - ADM-OSC has none to speak of - so the device is
        not loaded until one is typed, and its problem cell says why; typed,
        it loads whole, as the after-tick refresh does in serve. */
    CHECK_FALSE (mounts.isLoaded (deviceId));
    CHECK_FALSE (mounts.problemOf (deviceId).empty());
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deviceId + "/port", "9000").ok);
    REQUIRE (tree::loadMountFromBundle (rig.document, mounts, folder, deviceId).ok);
    CHECK (mounts.isLoaded (deviceId));
    CHECK (static_cast<int> (mounts.nodeCount (deviceId)) == nodes);

    //  A second device from the same preset shares the file.
    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("adm-osc") }).applied == 1u);
    const auto secondId = rig.lastRecord().args[1].getString();
    CHECK (secondId != deviceId);
    CHECK (rig.attribute ("/godot/mount/" + secondId + "/namespace") == "namespaces/adm-osc-v1.json");
    CHECK (folder.getChildFile ("namespaces").getNumberOfChildFiles (juce::File::findFiles, "*.json") == 1);

    //  Undo takes the device away and leaves the file, which the other device still reads.
    REQUIRE (rig.apply ("cli", "undo", {}).applied == 1u);
    CHECK_FALSE (rig.document.findById (secondId).isValid());
    CHECK (folder.getChildFile ("namespaces/adm-osc-v1.json").existsAsFile());

    folder.deleteRecursively();
}

TEST_CASE ("preset command: an unknown preset, and a locked show, are refused")
{
    AuthoringRig rig;
    tree::MountTable mounts;
    const auto folder = freshBundleFolder ("wfg-presets");
    tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &installedPresets());

    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("no-such-desk") }).rejected == 1u);
    CHECK (rig.lastRecord().reason == reason::unknownPreset);

    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("adm-osc") }).rejected == 1u);
    CHECK (rig.lastRecord().reason == reason::locked);
    CHECK_FALSE (folder.getChildFile ("namespaces/adm-osc-v1.json").existsAsFile());

    folder.deleteRecursively();
}

TEST_CASE ("preset command: the record rebuilds the device with no preset installed, the file already in the bundle")
{
    const auto folder = freshBundleFolder ("wfg-presets");
    std::vector<osc::Value> recorded;

    {
        AuthoringRig rig;
        tree::MountTable mounts;
        tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &installedPresets());
        REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("adm-osc") }).applied == 1u);
        recorded = rig.lastRecord().args;
    }

    /*  A REPLAY: no table, the record's seven arguments, the bundle as it was
        left. The same device comes back, loaded, and nothing is drawn. */
    AuthoringRig again;
    tree::MountTable mounts;
    tree::registerPresetCommands (again.engine.commands(), again.document, mounts, folder, nullptr);
    REQUIRE (again.apply ("window", "mount.createFromPreset", recorded).applied == 1u);

    const auto deviceId = recorded[1].getString();
    CHECK (again.lastRecord().args[1].getString() == deviceId);
    CHECK (again.attribute ("/godot/mount/" + deviceId + "/prefix") == "/adm");
    CHECK (again.attribute ("/godot/mount/" + deviceId + "/preset") == "adm-osc@1");
    REQUIRE (again.document.setAttribute ("/godot/mount/" + deviceId + "/port", "9000").ok);
    REQUIRE (tree::loadMountFromBundle (again.document, mounts, folder, deviceId).ok);
    CHECK (mounts.isLoaded (deviceId));

    /*  A ROW THE SCHEMA REFUSES - a port past 65535, a transport it does not
        know - refuses the make before anything is made (audit 2026-12-02):
        no half-made device holding /adm. */
    for (const auto& [at, wrong] : { std::pair<std::size_t, osc::Value> { 4, osc::Value::int32 (70000) },
                                     std::pair<std::size_t, osc::Value> { 5, osc::Value::string ("foo") } })
    {
        AuthoringRig refused;
        tree::MountTable none;
        tree::registerPresetCommands (refused.engine.commands(), refused.document, none, folder, nullptr);
        auto bad = recorded;
        bad[at] = wrong;
        REQUIRE (refused.apply ("window", "mount.createFromPreset", bad).rejected == 1u);
        CHECK (refused.lastRecord().reason == reason::typeMismatch);
        CHECK_FALSE (refused.document.findById (deviceId).isValid());
    }

    /*  A FILE NAMED OUTSIDE THE BUNDLE'S namespaces/ - up and out of it, or by
        a whole path - is refused, and the preset's text is written nowhere
        (audit 2026-12-24): the record's long form is anybody's to send. */
    const auto outside = folder.getSiblingFile (folder.getFileName() + "-outside.json");

    for (const auto& elsewhere : { std::string ("../") + outside.getFileName().toStdString(),
                                   outside.getFullPathName().toStdString(),
                                   std::string ("stray.json") })
    {
        CAPTURE (elsewhere);
        AuthoringRig refused;
        tree::MountTable none;
        tree::registerPresetCommands (refused.engine.commands(), refused.document, none, folder, &installedPresets());
        auto bad = recorded;
        bad[3] = osc::Value::string (elsewhere);
        REQUIRE (refused.apply ("window", "mount.createFromPreset", bad).rejected == 1u);
        CHECK (refused.lastRecord().reason == reason::badNamespace);
        CHECK_FALSE (outside.existsAsFile());
        CHECK_FALSE (folder.getChildFile ("stray.json").existsAsFile());
    }

    //  With no table and no file, there is nothing to make it from.
    folder.deleteRecursively();
    AuthoringRig bare;
    tree::MountTable none;
    tree::registerPresetCommands (bare.engine.commands(), bare.document, none, folder, nullptr);
    REQUIRE (bare.apply ("window", "mount.createFromPreset", recorded).rejected == 1u);
    CHECK (bare.lastRecord().reason == reason::unknownPreset);
}

TEST_CASE ("preset command: a newer installed version is written beside the old and the rows move to it; nothing newer is refused")
{
    AuthoringRig rig;
    tree::MountTable mounts;
    const auto folder = freshBundleFolder ("wfg-presets");
    tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &installedPresets());
    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("adm-osc") }).applied == 1u);
    const auto deviceId = rig.lastRecord().args[1].getString();
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deviceId + "/port", "9000").ok);

    //  The same version installed: nothing to refresh to.
    REQUIRE (rig.apply ("window", "mount.refreshPreset", { text (deviceId) }).rejected == 1u);
    CHECK (rig.lastRecord().reason == reason::badValue);

    /*  A NEWER VERSION installed: the same file with VERSION 2, in a folder of
        its own, scanned as serve scans the one beside the binary. The
        registration replaces the earlier one, as a later registration of a
        name does. */
    const auto newerFolder = freshBundleFolder ("wfg-presets-newer");
    REQUIRE (newerFolder.createDirectory());
    auto newerText = installedPresets().find ("adm-osc")->text;
    const auto at = newerText.find ("\"VERSION\":1");
    REQUIRE (at != std::string::npos);
    newerText.replace (at, 11, "\"VERSION\":2");
    REQUIRE (newerFolder.getChildFile ("adm-osc.json").replaceWithText (juce::String (newerText)));

    tree::PresetTable newer;
    newer.scan (newerFolder.getFullPathName().toStdString());
    REQUIRE (newer.find ("adm-osc") != nullptr);
    REQUIRE (newer.find ("adm-osc")->version == 2);
    tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &newer);

    REQUIRE (rig.apply ("window", "mount.refreshPreset", { text (deviceId) }).applied == 1u);
    const auto record = rig.lastRecord();
    REQUIRE (record.args.size() == 4u);
    CHECK (record.args[1].getString() == "namespaces/adm-osc-v2.json");
    CHECK (record.args[2].getString() == "/adm");
    CHECK (record.args[3].getInt32() == 2);
    CHECK (folder.getChildFile ("namespaces/adm-osc-v1.json").existsAsFile());
    CHECK (folder.getChildFile ("namespaces/adm-osc-v2.json").existsAsFile());
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/namespace") == "namespaces/adm-osc-v2.json");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/preset") == "adm-osc@2");
    CHECK (mounts.isLoaded (deviceId));

    //  And undo points back at the old file, which is still there.
    REQUIRE (rig.apply ("cli", "undo", {}).applied == 1u);
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/namespace") == "namespaces/adm-osc-v1.json");

    folder.deleteRecursively();
    newerFolder.deleteRecursively();
}

TEST_CASE ("preset command: a device from the Eos preset is reached over a connection, cut by length, at the console's own port, and loads with nothing left to type")
{
    /*  DP.6: the first preset whose transport is tcp. Its device carries the
        transport, the framing and the port the file says and loads at once -
        the host is the default, the port is Eos's - and the connection itself
        is serve's links table's, not the load's (namespace draft §57, AFJ). */
    AuthoringRig rig;
    tree::MountTable mounts;
    const auto folder = freshBundleFolder ("wfg-presets-eos");
    tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &installedPresets());

    const auto* eos = installedPresets().find ("etc-eos-osc");
    REQUIRE (eos != nullptr);
    REQUIRE (eos->usable());
    CHECK (eos->transport == "tcp");
    CHECK (eos->framing == "length");
    CHECK (eos->port == 3032);

    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("etc-eos-osc") }).applied == 1u);
    const auto record = rig.lastRecord();
    REQUIRE (record.args.size() == 11u);
    const auto deviceId = record.args[1].getString();
    CHECK (record.args[2].getString() == "/eos");
    CHECK (record.args[4].getInt32() == 3032);
    CHECK (record.args[5].getString() == "tcp");
    CHECK (record.args[7].getString() == "length");

    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/transport") == "tcp");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/framing") == "length");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/port") == "3032");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/preset") == "etc-eos-osc@4");
    CHECK (mounts.isLoaded (deviceId));
    CHECK (mounts.problemOf (deviceId).empty());
    REQUIRE (mounts.declarationOf (deviceId) != nullptr);
    CHECK (mounts.declarationOf (deviceId)->transport == "tcp");
    CHECK (mounts.declarationOf (deviceId)->framing == "length");
    CHECK (static_cast<int> (mounts.nodeCount (deviceId)) == eos->nodeCount);

    //  The destination such a device is sent to names its link, beside the port.
    const auto to = tree::MountSender::destinationFor (*mounts.declarationOf (deviceId));
    CHECK (to.link == deviceId);
    CHECK (to.port == 3032);

    folder.deleteRecursively();
}

TEST_CASE ("preset command: a device from the Yamaha RCP preset is reached over a connection on the rcp wire, at 49280, and its nodes carry their spelling")
{
    /*  DP.7: the first preset whose wire is not OSC. Its device carries the
        wire the file says, the record carries it too, and each node knows
        how many of its address's segments are the console's X and Y. */
    AuthoringRig rig;
    tree::MountTable mounts;
    const auto folder = freshBundleFolder ("wfg-presets-rcp");
    tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &installedPresets());

    const auto* yamaha = installedPresets().find ("yamaha-rcp");
    REQUIRE (yamaha != nullptr);
    REQUIRE (yamaha->usable());
    CHECK (yamaha->transport == "tcp");
    CHECK (yamaha->wire == "rcp");
    CHECK (yamaha->port == 49280);

    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("yamaha-rcp") }).applied == 1u);
    const auto record = rig.lastRecord();
    REQUIRE (record.args.size() == 11u);
    const auto deviceId = record.args[1].getString();
    CHECK (record.args[5].getString() == "tcp");
    CHECK (record.args[8].getString() == "rcp");

    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/transport") == "tcp");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/wire") == "rcp");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/port") == "49280");
    CHECK (mounts.isLoaded (deviceId));
    CHECK (mounts.problemOf (deviceId).empty());

    //  A parameter with X alone has one index segment; a send, with its mix, two.
    const auto* level = mounts.nodeAt ("/MIXER:Current/InCh/Fader/Level/1");
    REQUIRE (level != nullptr);
    CHECK (level->rcpVerb() == "set");
    CHECK (level->rcpIndexes() == 1);
    CHECK (level->role() == "strip.level");

    const auto* send = mounts.nodeAt ("/MIXER:Current/InCh/ToMix/Level/1/1");
    REQUIRE (send != nullptr);
    CHECK (send->rcpIndexes() == 2);
    CHECK (send->role() == "send.level");

    const auto* scene = mounts.nodeAt ("/MIXER:Lib/Scene");
    REQUIRE (scene != nullptr);
    CHECK (scene->rcpVerb() == "ssrecall_ex");
    CHECK (scene->rcpIndexes() == 0);

    const auto to = tree::MountSender::destinationFor (*mounts.declarationOf (deviceId));
    CHECK (to.link == deviceId);
    CHECK (to.wire == "rcp");

    folder.deleteRecursively();
}

TEST_CASE ("preset command: a device from the grandMA2 preset is on the line wire over a connection at 30000, its nodes carrying their command lines")
{
    //  DP.8: the first preset whose wire is line.
    AuthoringRig rig;
    tree::MountTable mounts;
    const auto folder = freshBundleFolder ("wfg-presets-ma2");
    tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &installedPresets());

    const auto* ma = installedPresets().find ("malighting-grandma2-line");
    REQUIRE (ma != nullptr);
    REQUIRE (ma->usable());
    CHECK (ma->transport == "tcp");
    CHECK (ma->wire == "line");
    CHECK (ma->port == 30000);

    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("malighting-grandma2-line") }).applied == 1u);
    const auto deviceId = rig.lastRecord().args[1].getString();
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/wire") == "line");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/transport") == "tcp");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/login").empty());
    CHECK (mounts.isLoaded (deviceId));
    CHECK (mounts.problemOf (deviceId).empty());

    const auto* go = mounts.nodeAt ("/exec/1/1/go");
    REQUIRE (go != nullptr);
    CHECK (go->lineTemplate() == "Go+ Executor {x}.{y}");
    CHECK (go->role() == "go");

    const auto* fader = mounts.nodeAt ("/exec/2/90/fader");
    REQUIRE (fader != nullptr);
    CHECK (fader->lineTemplate() == "Fader {x}.{y} At {1}");

    const auto* cmd = mounts.nodeAt ("/cmd");
    REQUIRE (cmd != nullptr);
    CHECK (cmd->lineTemplate() == "{1}");

    folder.deleteRecursively();
}

TEST_CASE ("preset command: the MIDI presets - a dLive over a connection loads at once, MSC on a MIDI port waits for the port, and every node carries its shape")
{
    AuthoringRig rig;
    tree::MountTable mounts;
    const auto folder = freshBundleFolder ("wfg-presets-midi");
    tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &installedPresets());

    const auto* dlive = installedPresets().find ("allenheath-dlive-midi");
    REQUIRE (dlive != nullptr);
    REQUIRE (dlive->usable());
    CHECK (dlive->transport == "tcp");
    CHECK (dlive->wire == "midi");
    CHECK (dlive->port == 51325);

    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("allenheath-dlive-midi") }).applied == 1u);
    const auto desk = rig.lastRecord().args[1].getString();
    CHECK (rig.attribute ("/godot/mount/" + desk + "/wire") == "midi");
    CHECK (rig.attribute ("/godot/mount/" + desk + "/transport") == "tcp");
    CHECK (mounts.isLoaded (desk));
    CHECK (mounts.problemOf (desk).empty());

    const auto* mute = mounts.nodeAt ("/input/1/mute");
    REQUIRE (mute != nullptr);
    CHECK (mute->midi().kind == "note");
    CHECK (mute->midi().note == 0);
    CHECK (mute->midi().on == 0x7F);
    CHECK (mute->midi().off == 0x3F);
    CHECK (mute->role() == "strip.mute");
    const auto* aux = mounts.nodeAt ("/aux/3/fader");
    REQUIRE (aux != nullptr);
    CHECK (aux->midi().kind == "nrpn");
    CHECK (aux->midi().offset == 2);
    CHECK (aux->midi().msb == 2);
    CHECK (aux->midi().lsb == 0x17);
    const auto* send = mounts.nodeAt ("/input/1/send/aux/3");
    REQUIRE (send != nullptr);
    CHECK (send->midi().kind == "sysex");
    CHECK (send->midi().bytes.size() == 15u);
    CHECK (send->midi().bytes[8] == "N");
    CHECK (send->midi().bytes[11] == "N+2");
    const auto* scene = mounts.nodeAt ("/scene/recall");
    REQUIRE (scene != nullptr);
    CHECK (scene->midi().kind == "pc");
    CHECK (scene->midi().banked);

    //  MSC is on a MIDI port, which the preset cannot know: refused until one is named, then loaded.
    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("msc") }).applied == 1u);
    const auto msc = rig.lastRecord().args[1].getString();
    CHECK (rig.attribute ("/godot/mount/" + msc + "/transport") == "midi");
    CHECK (rig.attribute ("/godot/mount/" + msc + "/wire") == "midi");
    CHECK_FALSE (mounts.isLoaded (msc));
    CHECK (mounts.problemOf (msc).find ("names none") != std::string::npos);

    const auto port = rig.document.createPort ("Lighting");
    REQUIRE (port.ok);
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + msc + "/midiPort", port.id).ok);
    REQUIRE (tree::loadMountFromBundle (rig.document, mounts, folder, msc).ok);
    CHECK (mounts.isLoaded (msc));
    const auto* go = mounts.nodeAt ("/msc/go");
    REQUIRE (go != nullptr);
    CHECK (go->midi().kind == "msc");
    CHECK (go->midi().command == 1);
    CHECK (go->role() == "go");

    //  The X32's scenes fix their channel; the SQ's levels are 14-bit; the Qu's fader wants its data LSB.
    for (const auto* slug : { "behringer-x32-midi", "allenheath-sq-midi", "allenheath-qu-midi", "allenheath-avantis-midi",
                              "yamaha-midi", "digico-midi", "midas-hd96-midi", "ssl-live-midi" })
    {
        INFO ("preset: " << slug);
        const auto* preset = installedPresets().find (slug);
        REQUIRE (preset != nullptr);
        CHECK (preset->usable());
        CHECK (preset->wire == "midi");
    }

    folder.deleteRecursively();
}

TEST_CASE ("preset command: with a thread to hand the file to, a device from a preset asks the disk nothing on the tick - loaded from the preset's text, its file handed over, and loaded again before the file is there (audit 2026-12-24, A45)")
{
    /*  The audit: "Making or refreshing a device from a preset does file work
        on the tick thread." The hook here takes the file and writes nothing,
        which is a disk that has not been reached yet. */
    AuthoringRig rig;
    tree::MountTable mounts;
    const auto folder = freshBundleFolder ("wfg-presets-kept");
    std::vector<tree::PresetKeep> handed;

    tree::PresetHooks hooks;
    hooks.keep = [&handed] (tree::PresetKeep job) { handed.push_back (std::move (job)); };
    tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &installedPresets(), hooks);

    const auto* x32 = installedPresets().find ("behringer-x32-osc");
    REQUIRE (x32 != nullptr);
    const auto file = tree::presetFileFor ("behringer-x32-osc", x32->version);

    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("behringer-x32-osc") }).applied == 1u);
    const auto deviceId = rig.lastRecord().args[1].getString();
    CHECK (rig.lastRecord().args[3].getString() == file);

    //  Made and loaded, with nothing in the bundle: the folder itself was never made.
    CHECK (mounts.isLoaded (deviceId));
    CHECK (mounts.nodeCount (deviceId) == static_cast<std::size_t> (x32->nodeCount));
    CHECK_FALSE (folder.exists());

    //  The file was handed over once: where it goes, what the show calls it, the preset's own text.
    REQUIRE (handed.size() == 1u);
    CHECK (juce::File (juce::String (handed[0].target)) == folder.getChildFile (juce::String (file)));
    CHECK (handed[0].file == file);
    CHECK (handed[0].text == x32->text);

    /*  LOADED AGAIN BEFORE THE FILE IS THERE - a port typed the tick after
        reloads the device, as serve's refresh does: from what the table
        holds, not from a file still on its way. */
    mounts.unload (deviceId);
    REQUIRE (tree::loadMountFromBundle (rig.document, mounts, folder, deviceId).ok);
    CHECK (mounts.nodeCount (deviceId) == static_cast<std::size_t> (x32->nodeCount));

    //  A second device from the same preset hands the file over again; whoever writes it writes it once.
    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("behringer-x32-osc"), text ("X32B0002"),
                                                              text ("/second"), text (file), osc::Value::int32 (x32->port),
                                                              text (x32->transport), osc::Value::int32 (x32->version) }).applied == 1u);
    CHECK (handed.size() == 2u);

    /*  THE WRITE ITSELF, as the thread makes it: there afterwards, and left
        alone when it is there already. */
    REQUIRE (tree::keepPresetNow (handed[0]).empty());
    const auto kept = folder.getChildFile (juce::String (file));
    REQUIRE (kept.existsAsFile());
    REQUIRE (kept.replaceWithText ("the show's own, left as it is"));
    CHECK (tree::keepPresetNow (handed[1]).empty());
    CHECK (kept.loadFileAsString() == "the show's own, left as it is");

    //  A place it cannot be written to is said in a sentence, and is no exception.
    tree::PresetKeep nowhere { folder.getChildFile (juce::String (file)).getChildFile ("under-a-file.json")
                                   .getFullPathName().toStdString(),
                               "namespaces/under-a-file.json", "{}" };
    CHECK (tree::keepPresetNow (nowhere).find ("could not write namespaces/under-a-file.json") == 0);

    folder.deleteRecursively();
}

TEST_CASE ("preset scanner: a preset's file for a show is written by the thread, at once where there is none, and before the thread leaves (A45)")
{
    const auto folder = freshBundleFolder ("wfg-presets-thread");
    const auto job = [&folder] (const char* name)
    {
        return tree::PresetKeep { folder.getChildFile ("namespaces").getChildFile (name).getFullPathName().toStdString(),
                                  std::string ("namespaces/") + name, "{\"FULL_PATH\":\"/\"}" };
    };
    const auto there = [&folder] (const char* name)
    {
        for (int waited = 0; waited < 2000; ++waited)
        {
            if (folder.getChildFile ("namespaces").getChildFile (name).existsAsFile())
                return true;

            std::this_thread::sleep_for (std::chrono::milliseconds (5));
        }

        return false;
    };

    tree::PresetScanner scanner;
    scanner.setFolder (folder.getChildFile ("yours").getFullPathName().toStdString());

    //  No thread yet: written where it is asked for.
    scanner.keep (job ("before.json"));
    CHECK (folder.getChildFile ("namespaces/before.json").existsAsFile());

    REQUIRE (scanner.start());
    scanner.keep (job ("running.json"));
    CHECK (there ("running.json"));

    //  Asked for and the thread told to leave in the same breath: written all the same.
    scanner.keep (job ("leaving.json"));
    scanner.stop();
    CHECK (folder.getChildFile ("namespaces/leaving.json").existsAsFile());
    CHECK (scanner.status().problem.empty());

    folder.deleteRecursively();
}

TEST_CASE ("preset command: a preset that says how it is heard back gives the device its readback row, and the record keeps it")
{
    //  DP.10: an X32 tells through /xremote; ADM-OSC says nothing and the row stays as it was.
    AuthoringRig rig;
    tree::MountTable mounts;
    const auto folder = freshBundleFolder ("wfg-presets-readback");
    tree::registerPresetCommands (rig.engine.commands(), rig.document, mounts, folder, &installedPresets());

    const auto* x32 = installedPresets().find ("behringer-x32-osc");
    REQUIRE (x32 != nullptr);
    CHECK (x32->readback == "xremote");
    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("behringer-x32-osc") }).applied == 1u);
    const auto record = rig.lastRecord();
    REQUIRE (record.args.size() == 11u);
    const auto deviceId = record.args[1].getString();
    CHECK (record.args[9].getString() == "xremote");
    CHECK (rig.attribute ("/godot/mount/" + deviceId + "/readback") == "xremote");
    CHECK (mounts.isLoaded (deviceId));

    const auto* holo = installedPresets().find ("holophonix-osc");
    REQUIRE (holo != nullptr);
    CHECK (holo->readback == "get");
    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("holophonix-osc") }).applied == 1u);
    const auto holoId = rig.lastRecord().args[1].getString();
    CHECK (rig.attribute ("/godot/mount/" + holoId + "/readback") == "get");
    CHECK (mounts.isLoaded (holoId));
    CHECK (mounts.getTemplateOf (holoId) == "/get {address}");
    REQUIRE (mounts.declarationOf (holoId) != nullptr);
    CHECK (mounts.declarationOf (holoId)->canBeAsked());

    const auto* eos = installedPresets().find ("etc-eos-osc");
    REQUIRE (eos != nullptr);
    CHECK (eos->readback == "subscribe");
    REQUIRE (rig.apply ("window", "mount.createFromPreset", { text ("etc-eos-osc") }).applied == 1u);
    const auto eosId = rig.lastRecord().args[1].getString();
    CHECK (mounts.subscribeTemplateOf (eosId) == "/eos/subscribe 1");

    const auto* adm = installedPresets().find ("adm-osc");
    REQUIRE (adm != nullptr);
    CHECK (adm->readback.empty());

    folder.deleteRecursively();
}

//==============================================================================
/*  RD.1: A HELD MACHINE ANSWERS NO PROCESSOR (namespace draft §58, AGG): the
    answers are queued as ever and let go of at the flush, counted held -
    neither sent nor dropped. */
#include <wfg/engine/pair/Hold.h>

TEST_CASE ("hold: a processor's answers are counted held and never sent")
{
    Socket to;
    Socket from;
    tree::RawSender answers { from.endpoint };

    pair::Hold hold { true };
    answers.setHold (&hold);

    answers.queue ("127.0.0.1", to.port(), osc::Packet::message ("/godot/captured", { text ("ABCDEFGH"), text ("created") }));
    answers.queue ("127.0.0.1", to.port(), osc::Packet::message ("/godot/declared", { text ("ABCDEFGH"), text ("ok") }));
    CHECK (answers.pending() == 2u);

    answers.flush();

    CHECK (answers.pending() == 0u);
    CHECK (answers.heldCount() == 2u);
    CHECK (answers.sentCount() == 0u);
    CHECK (answers.droppedCount() == 0u);
    CHECK_FALSE (to.waitFor (1, 200));

    //  Let go, the next answer leaves.
    hold.set (false);
    answers.queue ("127.0.0.1", to.port(), osc::Packet::message ("/godot/captured", { text ("ABCDEFGH"), text ("appended") }));
    answers.flush();
    REQUIRE (to.waitFor (1));
    CHECK (answers.sentCount() == 1u);
    CHECK (answers.heldCount() == 2u);
}

//==============================================================================
/*  A PROCESSOR THAT IS TWO MACHINES (namespace draft §208): a main and its
    backup, one root, one device with two hosts.

    One of the two is the test's real socket, at 127.0.0.1, so its answers are
    read off the wire; the other is an address of the documentation range,
    given as the command's own `host` argument the way a replay gives it. */

namespace
{
    constexpr const char* elsewhere = "192.0.2.21";
    constexpr const char* elsewhereToo = "192.0.2.22";

    struct PairedRig
    {
        PairedRig()
            : answers (goDot.endpoint)
        {
            engine.log().openInMemory ({});
            doc::registerDocumentCommands (engine.commands(), document);
            tree::registerAuthoringCommands (engine.commands(), document, answers, {}, {},
                                             { &leaders, [this] (const std::string& mountId) { moved.push_back (mountId); } },
                                             [this] (const std::string& address)
                                             { return std::find (thisMachine.begin(), thisMachine.end(), address) != thisMachine.end(); });

            engine.setBeforeApply ([this] (const Command& command, const Event& submitted,
                                           const std::vector<osc::Value>& coerced, std::int64_t tickIndex)
                                   {
                                       document.beginTransaction (command.name, tickIndex, submitted.origin, coerced);
                                   });

            document.createList ("Sound");
        }

        std::string fromHere() const { return "udp:127.0.0.1:" + std::to_string (here.port()); }

        Engine::TickResult apply (const std::string& origin, const std::string& command, std::vector<osc::Value> args)
        {
            REQUIRE (engine.submit (origin, command, std::move (args)));
            const auto result = engine.processTick (tick++);
            answers.flush();
            return result;
        }

        /** The machine at the test's socket declares. */
        Engine::TickResult declareHere()
        {
            return apply (fromHere(), "mount.declare",
                          { text ("/proc"), number (here.port()), number (0), text ("Processor") });
        }

        /** The machine elsewhere declares: its host said, as a record says it. */
        Engine::TickResult declareElsewhere (int port)
        {
            return apply ("cli", "mount.declare",
                          { text ("/proc"), number (port), number (0), text ("Processor"), text (""), text (elsewhere) });
        }

        std::string attribute (const std::string& row) const
        {
            return document.getAttribute ("/godot/mount/" + onlyMount (document) + "/" + row).value_or (std::string {});
        }

        Socket here;
        Socket goDot;
        tree::RawSender answers;
        tree::MountLeaders leaders;
        std::vector<std::string> moved;
        std::vector<std::string> thisMachine;
        Engine engine;
        doc::ShowDocument document;
        std::int64_t tick = 1;
    };
}

TEST_CASE ("authoring: a processor that says it is one of two gives its device a second host, answered updated (§208)")
{
    PairedRig rig;
    REQUIRE (rig.declareHere().applied == 1u);
    const auto deviceId = onlyMount (rig.document);
    const auto revision = rig.document.showRevision();

    CHECK (rig.apply (rig.fromHere(), "mount.pair",
                      { text ("/proc"), text ("main"), text (elsewhere), number (8000), number (5005) }).applied == 1u);

    CHECK (rig.attribute ("host") == "127.0.0.1");
    CHECK (rig.attribute ("secondHost") == elsewhere);
    CHECK (rig.attribute ("secondPort") == "8000");
    CHECK (rig.attribute ("secondQueryPort") == "5005");
    CHECK (rig.document.showRevision() != revision);

    //  The one that said it leads: the first, which is what every device starts as.
    CHECK_FALSE (rig.leaders.secondLeads (deviceId));
    CHECK (rig.moved.empty());

    //  The sender's host rides on the record, as a declare's does.
    const auto parsed = LogFile::parse (rig.engine.log().contents());
    REQUIRE (! parsed.records.empty());
    REQUIRE (parsed.records.back().args.size() == 6u);
    CHECK (parsed.records.back().args[5].getString() == "127.0.0.1");

    REQUIRE (rig.here.waitFor (2));
    CHECK (rig.here.words (1) == std::vector<std::string> { "/godot/paired", deviceId, "updated" });

    SUBCASE ("said again, nothing of the show moves, and the lock has nothing to refuse")
    {
        REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
        const auto locked = rig.document.showRevision();

        CHECK (rig.apply (rig.fromHere(), "mount.pair",
                          { text ("/proc"), text ("main"), text (elsewhere), number (8000), number (5005) }).applied == 1u);
        CHECK (rig.document.showRevision() == locked);

        REQUIRE (rig.here.waitFor (3));
        CHECK (rig.here.words (2)[2] == "updated");
    }

    SUBCASE ("a second machine on the first's ports is written as nought, the first's")
    {
        PairedRig same;
        REQUIRE (same.declareHere().applied == 1u);
        CHECK (same.apply (same.fromHere(), "mount.pair",
                           { text ("/proc"), text ("main"), text (elsewhere), number (same.here.port()), number (0) }).applied == 1u);
        CHECK (same.attribute ("secondHost") == elsewhere);
        CHECK ((same.attribute ("secondPort").empty() || same.attribute ("secondPort") == "0"));
        CHECK ((same.attribute ("secondQueryPort").empty() || same.attribute ("secondQueryPort") == "0"));
    }
}

TEST_CASE ("authoring: the device's other machine declaring leads it, with nothing of the show moved, under the lock too (§208)")
{
    PairedRig rig;

    //  The main is elsewhere and declares first; it names this socket as its backup.
    REQUIRE (rig.declareElsewhere (9000).applied == 1u);
    const auto deviceId = onlyMount (rig.document);
    REQUIRE (rig.apply ("cli", "mount.pair",
                        { text ("/proc"), text ("main"), text ("127.0.0.1"), number (rig.here.port()), number (0),
                          text (elsewhere) }).applied == 1u);
    CHECK (rig.attribute ("host") == elsewhere);
    CHECK (rig.attribute ("secondHost") == "127.0.0.1");
    CHECK_FALSE (rig.leaders.secondLeads (deviceId));

    //  Answered at the main: nobody is listening there, and nothing came here.
    CHECK (tree::answerAddressOf (rig.document, deviceId, &rig.leaders)->host == elsewhere);

    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
    const auto revision = rig.document.showRevision();

    //  The main falls silent; the backup, at this socket, declares.
    CHECK (rig.declareHere().applied == 1u);

    CHECK (rig.document.showRevision() == revision);
    CHECK (rig.attribute ("host") == elsewhere);
    CHECK (rig.attribute ("secondHost") == "127.0.0.1");
    CHECK (rig.leaders.secondLeads (deviceId));
    CHECK (rig.moved == std::vector<std::string> { deviceId });

    REQUIRE (rig.here.waitFor (1));
    CHECK (rig.here.words (0) == std::vector<std::string> { "/godot/declared", deviceId, "updated" });

    //  What is answered from now on goes to the one that leads.
    const auto to = tree::answerAddressOf (rig.document, deviceId, &rig.leaders);
    REQUIRE (to);
    CHECK (to->host == "127.0.0.1");
    CHECK (to->port == rig.here.port());

    //  And its saying it is one of two, from the second host, moves nothing either.
    CHECK (rig.apply (rig.fromHere(), "mount.pair",
                      { text ("/proc"), text ("backup"), text (elsewhere), number (9000), number (0) }).applied == 1u);
    CHECK (rig.document.showRevision() == revision);
    REQUIRE (rig.here.waitFor (2));
    CHECK (rig.here.words (1) == std::vector<std::string> { "/godot/paired", deviceId, "updated" });

    SUBCASE ("the main declaring again leads again")
    {
        CHECK (rig.declareElsewhere (9000).applied == 1u);
        CHECK_FALSE (rig.leaders.secondLeads (deviceId));
        CHECK (rig.document.showRevision() == revision);
        CHECK (rig.moved.size() == 2u);
    }

    SUBCASE ("the applied records make the same leader with no socket")
    {
        PairedRig replayed;
        const auto parsed = LogFile::parse (rig.engine.log().contents());

        for (const auto& record : parsed.records)
            if (record.kind == LogRecord::Kind::applied
                  && (record.command == "mount.declare" || record.command == "mount.pair"))
                replayed.apply ("replay", record.command, record.args);

        const auto sameDevice = onlyMount (replayed.document);
        CHECK (sameDevice == deviceId);
        CHECK (replayed.attribute ("host") == elsewhere);
        CHECK (replayed.attribute ("secondHost") == "127.0.0.1");
        CHECK (replayed.leaders.secondLeads (sameDevice));
    }
}

TEST_CASE ("authoring: a processor beside Go.dot is one machine, called by 127.0.0.1 or by its place on the network (audit 2027-01-02, C77)")
{
    //  The main runs on this computer and declares from 127.0.0.1; its backup knows it by the network's address.
    PairedRig rig;
    rig.thisMachine = { "127.0.0.1", elsewhereToo };
    REQUIRE (rig.declareHere().applied == 1u);
    const auto deviceId = onlyMount (rig.document);
    const auto port = rig.here.port();

    REQUIRE (rig.apply (rig.fromHere(), "mount.pair",
                        { text ("/proc"), text ("main"), text (elsewhere), number (port), number (0) }).applied == 1u);
    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);

    //  The backup has taken over and says so, naming its main as it knows it: nothing of the show moves.
    CHECK (rig.apply ("udp:" + std::string (elsewhere) + ":9000", "mount.pair",
                      { text ("/proc"), text ("backup"), text (elsewhereToo), number (port), number (0) }).applied == 1u);
    CHECK (rig.attribute ("host") == "127.0.0.1");
    CHECK (rig.attribute ("secondHost") == elsewhere);
    CHECK (rig.leaders.secondLeads (deviceId));

    //  Recorded as the show calls it, for a log read on another computer.
    CHECK (rig.engine.log().contents().find (elsewhereToo) == std::string::npos);

    //  It declares too; then the main leads again, heard from either of its addresses.
    CHECK (rig.declareElsewhere (port).applied == 1u);
    CHECK (rig.leaders.secondLeads (deviceId));

    SUBCASE ("from 127.0.0.1")
    {
        CHECK (rig.declareHere().applied == 1u);
    }

    SUBCASE ("from the network's")
    {
        CHECK (rig.apply ("udp:" + std::string (elsewhereToo) + ":9000", "mount.declare",
                          { text ("/proc"), number (port), number (0), text ("Processor") }).applied == 1u);
    }

    CHECK_FALSE (rig.leaders.secondLeads (deviceId));
    CHECK (rig.attribute ("host") == "127.0.0.1");
    CHECK (rig.attribute ("secondHost") == elsewhere);

    //  On the other Go.dot of a pair, or in a replay, which has those addresses itself or has not: the record's word.
    PairedRig replayed;
    replayed.thisMachine = { "127.0.0.1", elsewhere, elsewhereToo };
    const auto parsed = LogFile::parse (rig.engine.log().contents());

    for (const auto& record : parsed.records)
        if (record.kind == LogRecord::Kind::applied
              && (record.command == "mount.declare" || record.command == "mount.pair"))
            CHECK (replayed.apply ("replay", record.command, record.args).applied == 1u);

    CHECK (replayed.attribute ("host") == "127.0.0.1");
    CHECK (replayed.attribute ("secondHost") == elsewhere);
    CHECK_FALSE (replayed.leaders.secondLeads (onlyMount (replayed.document)));
}

TEST_CASE ("authoring: two machines that are neither of them this computer are never taken for one another (audit 2027-01-02, C77)")
{
    PairedRig rig;
    rig.thisMachine = { "127.0.0.1" };
    REQUIRE (rig.declareHere().applied == 1u);

    //  The backup names a main nobody here answers for: that is what it says, and it is written.
    CHECK (rig.apply (rig.fromHere(), "mount.pair",
                      { text ("/proc"), text ("main"), text (elsewhereToo), number (9000), number (0) }).applied == 1u);
    CHECK (rig.attribute ("secondHost") == elsewhereToo);
}

TEST_CASE ("authoring: two processors on this computer, each at its port, are two machines (audit 2027-01-02, C77)")
{
    PairedRig rig;
    rig.thisMachine = { "127.0.0.1", elsewhere };
    REQUIRE (rig.declareHere().applied == 1u);
    const auto deviceId = onlyMount (rig.document);
    const auto port = rig.here.port();

    //  The other one is known by the network's address, at another port.
    REQUIRE (rig.apply (rig.fromHere(), "mount.pair",
                        { text ("/proc"), text ("main"), text (elsewhere), number (port + 1), number (0) }).applied == 1u);
    CHECK (rig.attribute ("host") == "127.0.0.1");
    CHECK (rig.attribute ("secondHost") == elsewhere);
    CHECK (rig.attribute ("secondPort") == std::to_string (port + 1));

    //  And each leads as it says so, from its own address.
    const auto other = "udp:" + std::string (elsewhere) + ":9000";
    REQUIRE (rig.apply (other, "mount.declare", { text ("/proc"), number (port + 1), number (0), text ("Processor") }).applied == 1u);
    CHECK (rig.leaders.secondLeads (deviceId));
    REQUIRE (rig.apply (other, "mount.pair", { text ("/proc"), text ("backup"), text ("127.0.0.1"), number (port), number (0) }).applied == 1u);
    CHECK (rig.attribute ("host") == "127.0.0.1");
    CHECK (rig.attribute ("secondHost") == elsewhere);
    REQUIRE (rig.declareHere().applied == 1u);
    CHECK_FALSE (rig.leaders.secondLeads (deviceId));

    //  Heard from 127.0.0.1 as well, each is the one at its port, in a show that is locked.
    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);

    for (const auto* names : { "127.0.0.1", "the network's" })
    {
        CAPTURE (std::string (names));
        const auto main = std::string (names) == "127.0.0.1" ? std::string (names) : std::string (elsewhere);
        REQUIRE (rig.apply (rig.fromHere(), "mount.declare", { text ("/proc"), number (port + 1), number (0), text ("Processor") }).applied == 1u);
        CHECK (rig.leaders.secondLeads (deviceId));
        REQUIRE (rig.apply (rig.fromHere(), "mount.pair", { text ("/proc"), text ("backup"), text (main), number (port), number (0) }).applied == 1u);
        CHECK (rig.leaders.secondLeads (deviceId));
        CHECK (rig.attribute ("host") == "127.0.0.1");
        CHECK (rig.attribute ("port") == std::to_string (port));
        CHECK (rig.attribute ("secondHost") == elsewhere);
        REQUIRE (rig.declareHere().applied == 1u);
        CHECK_FALSE (rig.leaders.secondLeads (deviceId));
    }
}

TEST_CASE ("mount: an edit of the show leaves the devices' tree alone while a device's second machine leads (audit 2027-01-02, C76)")
{
    PairedRig rig;
    REQUIRE (rig.declareHere().applied == 1u);
    const auto deviceId = onlyMount (rig.document);
    REQUIRE (rig.apply (rig.fromHere(), "mount.pair",
                        { text ("/proc"), text ("main"), text (elsewhere), number (8000), number (0) }).applied == 1u);

    const auto folder = freshBundleFolder ("wfg-second-leads");
    tree::MountTable mounts;
    mounts.follow (&rig.leaders);
    tree::refreshMountDeclarations (rig.document, mounts, folder);
    REQUIRE (mounts.isLoaded (deviceId));

    for (const bool second : { false, true, false })
    {
        CAPTURE (second);
        rig.leaders.set (deviceId, second);
        mounts.leaderMoved (deviceId);
        CHECK (mounts.declarationOf (deviceId)->host == (second ? elsewhere : "127.0.0.1"));

        const auto revision = mounts.revision();

        for (const auto* name : { "One", "Two", "Three" })
        {
            REQUIRE (rig.document.createList (name).ok);
            tree::refreshMountDeclarations (rig.document, mounts, folder);
        }

        CHECK (mounts.revision() == revision);
        CHECK (mounts.declarationOf (deviceId)->secondLeads == second);
    }

    //  A row of it retyped reaches it, still turned.
    rig.leaders.set (deviceId, true);
    mounts.leaderMoved (deviceId);
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + deviceId + "/secondPort", "8001").ok);
    tree::refreshMountDeclarations (rig.document, mounts, folder);
    CHECK (mounts.declarationOf (deviceId)->port == 8001);
    CHECK (mounts.declarationOf (deviceId)->secondLeads);

    folder.deleteRecursively();
}

TEST_CASE ("authoring: saying one is of a pair is refused for what does not read, and under the lock for what would edit (§208)")
{
    PairedRig rig;
    REQUIRE (rig.declareHere().applied == 1u);
    const auto deviceId = onlyMount (rig.document);

    const auto sayPair = [&rig] (const std::string& role, const std::string& peer, int port, int queryPort,
                              const std::string& origin = {})
    {
        return rig.apply (origin.empty() ? rig.fromHere() : origin, "mount.pair",
                          { text ("/proc"), text (role), text (peer), number (port), number (queryPort) });
    };

    CHECK (sayPair ("leader", elsewhere, 8000, 0).rejected == 1u);            // a role nobody has
    CHECK (sayPair ("main", "backup.local", 8000, 0).rejected == 1u);         // a name, not an address
    CHECK (sayPair ("main", "127.0.0.1", 8000, 0).rejected == 1u);            // itself
    CHECK (sayPair ("main", elsewhere, 0, 0).rejected == 1u);                 // no port
    CHECK (sayPair ("main", elsewhere, 8000, 70000).rejected == 1u);
    CHECK (rig.attribute ("secondHost").empty());

    REQUIRE (rig.here.waitFor (6));
    for (std::size_t at = 1; at < 6; ++at)
        CHECK (rig.here.words (at) == std::vector<std::string> { "/godot/paired", deviceId, "bad-value" });

    SUBCASE ("a root no device holds has nobody to answer")
    {
        CHECK (rig.apply (rig.fromHere(), "mount.pair",
                          { text ("/other"), text ("main"), text (elsewhere), number (8000), number (0) }).rejected == 1u);
        CHECK_FALSE (rig.here.waitFor (7, 150));
    }

    SUBCASE ("a sender the device has at neither host is refused")
    {
        CHECK (rig.apply ("cli", "mount.pair",
                          { text ("/proc"), text ("backup"), text (elsewhere), number (8000), number (0),
                            text (elsewhereToo) }).rejected == 1u);
        CHECK (rig.attribute ("secondHost").empty());
    }

    SUBCASE ("a locked show refuses the second host, and says so")
    {
        REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
        CHECK (sayPair ("main", elsewhere, 8000, 0).rejected == 1u);
        CHECK (rig.attribute ("secondHost").empty());
        REQUIRE (rig.here.waitFor (7));
        CHECK (rig.here.words (6)[2] == "locked");
    }
}

TEST_CASE ("mount: a device with two hosts is sent to at both and read at the one that leads (§208)")
{
    Socket first;
    Socket second;
    Socket goDot;

    tree::MountDeclaration device;
    device.id = "PROC0001";
    device.prefix = "/proc";
    device.name = "Processor";
    device.host = "127.0.0.1";
    device.port = first.port();
    device.queryPort = 5005;
    device.secondHost = "127.0.0.1";
    device.secondPort = second.port();

    //  As the rows read: the first is asked, both are sent to.
    auto to = tree::MountSender::destinationFor (device);
    CHECK (to.port == first.port());
    CHECK (to.alsoPort == second.port());
    CHECK (to.alsoHost == "127.0.0.1");

    tree::MountSender sender { goDot.endpoint };
    const auto ticket = sender.queue (device.id, to, "/proc/level", osc::Value::float32 (0.5f));
    sender.flush();
    REQUIRE (first.waitFor (1));
    REQUIRE (second.waitFor (1));
    CHECK (first.words (0)[0] == "/proc/level");
    CHECK (second.words (0)[0] == "/proc/level");
    CHECK (sender.outcomeOf (ticket) == tree::MountSender::Outcome::sent);

    //  The second leads: the same two machines, the other one asked.
    const auto turned = tree::asReached (device, true);
    CHECK (turned.secondLeads);
    CHECK (turned.port == second.port());
    CHECK (turned.queryPort == 5005);                   // nought was "the first's"
    CHECK (turned.secondPort == first.port());
    CHECK (turned.secondQueryPort == 5005);
    to = tree::MountSender::destinationFor (turned);
    CHECK (to.port == second.port());
    CHECK (to.alsoPort == first.port());

    //  And back, to the rows' own order.
    const auto back = tree::asReached (turned, false);
    CHECK_FALSE (back.secondLeads);
    CHECK (back.port == first.port());
    CHECK (back.secondPort == second.port());

    //  A device that is one machine is never turned, whatever is said of it.
    tree::MountDeclaration alone;
    alone.host = "127.0.0.1";
    alone.port = first.port();
    CHECK_FALSE (tree::asReached (alone, true).secondLeads);
    CHECK (tree::MountSender::destinationFor (alone).alsoPort == 0);

    SUBCASE ("the table keeps each device as it is reached, and turns it when its leader moves")
    {
        tree::MountLeaders leaders;
        tree::MountTable mounts;
        mounts.follow (&leaders);
        REQUIRE (mounts.declare (device).ok);
        CHECK (mounts.declarationOf (device.id)->port == first.port());
        CHECK (mounts.leaderOf (device.id) == "127.0.0.1:" + std::to_string (first.port()));

        CHECK (leaders.set (device.id, true));
        CHECK_FALSE (leaders.set (device.id, true));
        mounts.leaderMoved (device.id);
        CHECK (mounts.declarationOf (device.id)->port == second.port());
        CHECK (mounts.leaderOf (device.id) == "127.0.0.1:" + std::to_string (second.port()));

        //  The show read again, in its own order, is kept turned.
        CHECK (mounts.updateDeclaration (device));
        CHECK (mounts.declarationOf (device.id)->port == second.port());

        tree::MountDeclaration single = alone;
        single.id = "ALONE001";
        single.prefix = "/alone";
        REQUIRE (mounts.declare (single).ok);
        CHECK (mounts.leaderOf (single.id).empty());
    }
}

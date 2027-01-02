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
    A BACKUP THAT FOLLOWS ITS MAIN (namespace draft §58, RD.6; AFT, AGD, AGF).

    What is pinned here: the gate's table - a client's command passed on, a
    device's ignored, the engine's, the main's and this machine's own applied,
    and all of it applied when the machine does not follow; the relay reading
    back as the event it was; the fixed delay - every record of one main tick
    on one local tick, the main's gaps kept to the tick, a record that missed
    its slot applied at once and counted, Δ chosen from the beats; a record the
    backup applies otherwise than the main named in a sentence; an engine
    record that writes nothing to the show ending nobody's drag, and one that
    does being a step of its own; and two engines on one show joined by the
    real stream and receiver over a link with jitter, the backup refusing
    exactly what the main refused, its run table the main's on every tick
    after the delay, and its undo history the main's after an `undo`. And
    (namespace draft §60, TG.5) an incoming code's turns - `ltc:`, `mtc:`,
    `clock` - ignored by name while following, and a main's `code.heard`
    applied with its sample moved onto this machine's clock by the offset.

    Every case runs under fr_FR as well as C: a record's numbers are text.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/Engine.h>
#include <wfg/engine/command/Command.h>
#include <wfg/engine/command/Event.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/cue/UndoStep.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>
#include <wfg/engine/log/Replay.h>
#include <wfg/engine/osc/OscCodec.h>
#include <wfg/engine/pair/Follow.h>
#include <wfg/engine/pair/PeerLink.h>
#include <wfg/engine/pair/Position.h>
#include <wfg/engine/pair/Summary.h>
#include <wfg/engine/timecode/CodeMap.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace wfg;

namespace
{
    using Clock = pair::LinkClock;
    using namespace std::chrono_literals;

    osc::Value s (std::string text) { return osc::Value::string (std::move (text)); }

    const Clock::time_point t0 = Clock::time_point {} + std::chrono::hours { 1000 };

    Command plain (std::string name, bool machine = false)
    {
        Command command;
        command.name = std::move (name);
        command.machineLocal = machine;
        command.params = { { "anything", '*', true, true } };
        command.handler = [] (CommandContext&, const std::vector<osc::Value>& args) { return Outcome::ok (args); };
        return command;
    }

    /** Every applied or refused record a log holds, in order, as (origin, command). */
    std::vector<std::pair<std::string, std::string>> written (Engine& engine)
    {
        std::vector<std::pair<std::string, std::string>> out;

        for (const auto& record : LogFile::parse (engine.log().contents()).records)
            if (record.kind != LogRecord::Kind::dropped)
                out.emplace_back (record.origin, record.command);

        return out;
    }

    LogRecord mainRecord (std::int64_t tick, std::string command, std::vector<osc::Value> args = {},
                          std::string from = "cli")
    {
        LogRecord r;
        r.kind = LogRecord::Kind::applied;
        r.tick = tick;
        r.origin = std::move (from);
        r.command = std::move (command);
        r.args = std::move (args);
        return r;
    }
}

//==============================================================================
TEST_CASE ("follow: the gate's table - a client's passed on, a device's ignored, the engine's, the main's and the machine's applied")
{
    const auto go = plain ("go");
    const auto configure = plain ("audio.configure", true);
    const auto nodeSet = plain ("node.set");

    //  This machine's clients: passed on to the main (AFT).
    for (const auto* from : { "window", "cli", "pd", "editor", "ws:10.0.0.5:51000", "surface:K4QW8YSC", "surface:spacemouse" })
    {
        INFO (from);
        CHECK (pair::gateFor (from, &go, {}) == pair::Gate::passOn);
    }

    //  A device's: the main heard it too (AGD), and anything the table does not know.
    for (const auto* from : { "udp:10.0.0.9:9000", "mount:K3PV7WRB", "serial:S0000001", "link:E0HQDX01",
                              "midi:P0000001", "clock", "process:RUN00001", "script:RUN00002", "peer:ws:10.0.0.5:51000", "someone" })
    {
        INFO (from);
        CHECK (pair::gateFor (from, &go, {}) == pair::Gate::ignore);
    }

    /*  AN INCOMING CODE'S TURNS, BY NAME (namespace draft §60, TG.5): LTC on an
        input, MTC on a port and the wall clock are the backup's own hearing of
        a code the main heard too - whatever the command, and a `code.heard`
        above all; the main's own are applied. */
    const auto heard = plain ("code.heard");

    for (const auto* from : { "ltc:IN000001", "mtc:P0000001", "clock" })
    {
        INFO (from);
        CHECK (pair::gateFor (from, &heard, {}) == pair::Gate::ignore);
        CHECK (pair::gateFor (from, &go, {}) == pair::Gate::ignore);
        CHECK (pair::gateFor (from, nullptr, {}) == pair::Gate::ignore);
    }

    /*  A SOUND'S CROSSING, BY NAME (namespace draft §168, BRL): this machine's
        own detector heard it; the press is the main's, applied from its record. */
    const auto soundHeard = plain ("trigger.heard");
    const auto release = plain ("trigger.release");
    CHECK (pair::gateFor ("sound:TR000001", &soundHeard, {}) == pair::Gate::ignore);
    CHECK (pair::gateFor ("sound:TR000001", &release, {}) == pair::Gate::ignore);

    //  The engine's, the main's and a replay's: applied here.
    for (const auto* from : { "engine", "replay", "main:cli", "main:udp:10.0.0.9:9000", "main:peer:ws:10.0.0.5:51000",
                              "main:ltc:IN000001", "main:mtc:P0000001", "main:clock", "main:sound:TR000001" })
    {
        INFO (from);
        CHECK (pair::gateFor (from, &go, {}) == pair::Gate::apply);
    }

    //  This machine's own settings, whoever asked - a client or a device.
    CHECK (pair::gateFor ("ws:10.0.0.5:51000", &configure, {}) == pair::Gate::apply);
    CHECK (pair::gateFor ("udp:10.0.0.9:9000", &configure, {}) == pair::Gate::apply);
    CHECK (pair::gateFor ("window", &nodeSet, { s ("/godot/audio/outputDevice"), s ("Speakers") }) == pair::Gate::apply);
    CHECK (pair::gateFor ("window", &nodeSet, { s ("/godot/cue/B3N8R5TW/name"), s ("Thunder") }) == pair::Gate::passOn);

    //  A command nobody registered: by its origin alone.
    CHECK (pair::gateFor ("ws:10.0.0.5:51000", nullptr, {}) == pair::Gate::passOn);
    CHECK (pair::gateFor ("udp:10.0.0.9:9000", nullptr, {}) == pair::Gate::ignore);
}

TEST_CASE ("follow: the gate in front of the engine - taken while following, and every event applied when not")
{
    Engine engine;
    engine.log().openInMemory ({});
    engine.commands().add (plain ("go"));
    engine.commands().add (plain ("node.set"));
    engine.commands().add (plain ("audio.configure", true));

    std::vector<std::vector<std::uint8_t>> passed;
    auto pathOpen = true;

    pair::FollowGate gate { engine.commands(), [&] (std::vector<std::uint8_t> bytes)
                            {
                                if (! pathOpen)
                                    return false;

                                passed.push_back (std::move (bytes));
                                return true;
                            } };
    engine.setGate ([&gate] (Event& event) { return gate.take (event); });

    const std::vector<std::string> clients { "window", "cli", "pd", "ws:10.0.0.5:51000", "surface:K4QW8YSC" };
    const std::vector<std::string> devices { "udp:10.0.0.9:9000", "midi:P0000001", "mount:K3PV7WRB",
                                             "serial:S0000001", "link:E0HQDX01", "clock",
                                             "ltc:IN000001", "mtc:P0000001" };
    const std::vector<std::string> here { "engine", "main:cli", "replay" };

    const auto submitAll = [&]
    {
        for (const auto& from : clients)
            CHECK (engine.submit (from, "go", { s (from) }));

        for (const auto& from : devices)
            CHECK (engine.submit (from, "go", { s (from) }));

        for (const auto& from : here)
            CHECK (engine.submit (from, "go", { s (from) }));

        CHECK (engine.submit ("ws:10.0.0.5:51000", "audio.configure", { s ("machine's own") }));
    };

    SUBCASE ("not following: everything is applied, nothing passed on or ignored")
    {
        CHECK_FALSE (engine.isGated());
        submitAll();
        engine.processTick (1);

        std::string seen;
        for (const auto& [from, command] : written (engine))
            seen += from + " " + command + "; ";

        INFO (seen);
        CHECK (written (engine).size() == clients.size() + devices.size() + here.size() + 1);
        CHECK (passed.empty());
        CHECK (gate.passedOn() == 0);
        CHECK (gate.ignored() == 0);
    }

    SUBCASE ("following: the clients' passed on, the devices' ignored, the rest applied")
    {
        engine.setGated (true);
        submitAll();
        engine.processTick (1);

        std::vector<std::pair<std::string, std::string>> expected;

        for (const auto& from : here)
            expected.emplace_back (from, "go");

        expected.emplace_back ("ws:10.0.0.5:51000", "audio.configure");
        CHECK (written (engine) == expected);

        CHECK (gate.passedOn() == static_cast<std::int64_t> (clients.size()));
        CHECK (gate.ignored() == static_cast<std::int64_t> (devices.size()));
        CHECK (gate.lost() == 0);

        /*  EACH RELAY READS BACK AS THE EVENT IT WAS: one message to
            /godot/pair/relay carrying the line of an applied record, the
            client's origin and its arguments, as the main's stream reads it -
            and, from RD.7, its ticket, a new one each (AGJ). */
        REQUIRE (passed.size() == clients.size());
        std::set<std::int64_t> tickets;

        for (std::size_t i = 0; i < clients.size(); ++i)
        {
            const auto decoded = osc::decode (passed[i].data(), passed[i].size());
            REQUIRE (decoded.ok);
            REQUIRE (decoded.packet.address == pair::wire::relay);
            REQUIRE (decoded.packet.args.size() == 2u);
            REQUIRE (decoded.packet.args[1].isInt64());
            CHECK (decoded.packet.args[1].getInt64() > 0);
            tickets.insert (decoded.packet.args[1].getInt64());

            const auto line = LogRecord::fromLine (decoded.packet.args[0].getString());
            REQUIRE (line.has_value());
            CHECK (line->kind == LogRecord::Kind::applied);
            CHECK (line->origin == clients[i]);
            CHECK (line->command == "go");
            CHECK (line->args == std::vector<osc::Value> { s (clients[i]) });
        }

        CHECK (tickets.size() == clients.size());
        CHECK (gate.unanswered() == clients.size());

        SUBCASE ("and with no path to the main, a client's command is lost and counted, never applied here")
        {
            pathOpen = false;
            CHECK (engine.submit ("window", "go", { s ("lost") }));
            engine.processTick (2);
            CHECK (gate.lost() == 1);
            CHECK (written (engine).size() == expected.size());
        }

        SUBCASE ("and open again: applied, every one")
        {
            engine.setGated (false);
            CHECK (engine.submit ("udp:10.0.0.9:9000", "go"));
            CHECK (engine.submit ("window", "go"));
            engine.processTick (2);
            CHECK (written (engine).size() == expected.size() + 2);
        }
    }
}

TEST_CASE ("follow: a relay reaches a main as peer:<origin>, and a machine that does not lead ignores it")
{
    pair::Stream stream { "S1" };
    std::vector<LogRecord> relayed;
    stream.setRelayed ([&relayed] (const LogRecord& record) { relayed.push_back (record); });

    Event event { "ws:10.0.0.5:51000", "node.set", { s ("/godot/cue/B3N8R5TW/notes"), s ("a, \"quoted\" note") } };
    const auto bytes = pair::relayOf (event);
    const auto decoded = osc::decode (bytes.data(), bytes.size());
    REQUIRE (decoded.ok);

    stream.received ("ws:10.0.0.2:50001", decoded.packet, t0);
    CHECK (relayed.empty());
    CHECK (stream.ignored() == 1);

    stream.setLeading (true);
    stream.received ("ws:10.0.0.2:50001", decoded.packet, t0);
    REQUIRE (relayed.size() == 1u);
    CHECK (relayed[0].origin == event.origin);
    CHECK (relayed[0].command == event.command);
    CHECK (relayed[0].args == event.args);
    CHECK (stream.relaysTaken() == 1);
}

TEST_CASE ("follow: a relay on a connection running later than the timeout is dropped and counted, and taken again once it is not")
{
    /*  Audit 2026-12-24, AG7 (namespace draft §186, BWO). A GO given on the
        backup as the link dropped waited in its connection's queue and was
        played by the main when the link came back, eight seconds on. The
        backup's pings carry its own clock's time, ten a second down the same
        connection; a relay behind a ping that arrived late is as late. */
    pair::Stream stream { "S1" };
    stream.setLeading (true);
    std::vector<LogRecord> relayed;
    stream.setRelayed ([&relayed] (const LogRecord& record) { relayed.push_back (record); });

    const std::string origin = "ws:10.0.0.2:50001";
    const auto relayBytes = pair::relayOf (Event { "window", "go", {} }, 7);
    const auto relay = osc::decode (relayBytes.data(), relayBytes.size());
    REQUIRE (relay.ok);

    /*  The backup's clock reads 5 s where the main's reads t0 - two machines'
        steady clocks have nothing to do with each other - and a trip takes 2 ms. */
    const auto backupAt = [] (double seconds) { return static_cast<std::int64_t> ((5.0 + seconds) * 1.0e9); };
    const auto ping = [&] (double sentSeconds, double arrivesSeconds)
    {
        stream.received (origin, osc::Packet::message (pair::wire::ping, { osc::Value::int64 (backupAt (sentSeconds)) }),
                         t0 + std::chrono::microseconds (static_cast<std::int64_t> (arrivesSeconds * 1.0e6)));
    };
    const auto relayAt = [&] (double arrivesSeconds)
    {
        stream.received (origin, relay.packet, t0 + std::chrono::microseconds (static_cast<std::int64_t> (arrivesSeconds * 1.0e6)));
    };

    //  Before any ping there is nothing to judge by: taken, as it always was.
    relayAt (0.0);
    CHECK (relayed.size() == 1u);

    //  A second of ordinary pings, and a relay among them.
    for (int n = 0; n < 10; ++n)
        ping (0.1 * n, 0.1 * n + 0.002);

    relayAt (0.95);
    CHECK (relayed.size() == 2u);
    CHECK (stream.relaysLate() == 0);

    /*  THE LINK DROPS at 1 s and comes back at 9 s: the pings of the first
        half second of it, and the GO given at 1.45 s, arrive together then. */
    for (int n = 10; n < 15; ++n)
        ping (0.1 * n, 9.0);

    const auto ignoredBefore = stream.ignored();
    relayAt (9.0);
    CHECK (relayed.size() == 2u);
    CHECK (stream.relaysLate() == 1);
    CHECK (stream.ignored() == ignoredBefore + 1);

    //  Half a second late is inside the timeout of a second: a slow network is not a dropped one.
    ping (9.0, 9.5);
    relayAt (9.5);
    CHECK (relayed.size() == 3u);

    //  And once the pings arrive as they did, a GO is a GO again.
    ping (9.6, 9.602);
    relayAt (9.61);
    CHECK (relayed.size() == 4u);
    CHECK (stream.relaysLate() == 1);

    //  A shorter timeout in force is the patience: 0.3 s refuses what a second let by.
    stream.afterTick (1, 0.3);
    ping (9.7, 10.2);
    relayAt (10.2);
    CHECK (relayed.size() == 4u);
    CHECK (stream.relaysLate() == 2);

    //  Another connection is judged by its own pings.
    stream.received ("ws:10.0.0.3:50002", relay.packet, t0 + std::chrono::seconds (11));
    CHECK (relayed.size() == 5u);
}

//==============================================================================
TEST_CASE ("follow: every record of a main tick on one local tick, the main's gaps kept, a late one at once and counted")
{
    std::vector<std::pair<std::int64_t, Event>> submitted;    // (local tick, event)
    std::int64_t localTick = 0;

    pair::Follower follower { [&] (Event event)
                              {
                                  submitted.emplace_back (localTick, std::move (event));
                                  return true;
                              } };

    /*  THE MAIN'S TICK T BEGINS AT t0 + 20 ms T; ITS BEAT ARRIVES 3 TO 9 MS
        LATER. The backup's tick L is due at t0 + 20 ms (L - 500) + 11 ms: its
        clock started 500 ticks after the main's, and is 11 ms out of phase. */
    const auto mainAt = [] (std::int64_t mainTick) { return t0 + 20ms * mainTick; };
    const auto dueAt = [] (std::int64_t local) { return t0 + 20ms * (local - 500) + 11ms; };

    follower.start();
    CHECK (follower.isFollowing());

    //  The records come before the delay is fixed: they wait for it.
    follower.record (mainRecord (3, "node.set", { s ("/godot/list/standby"), s ("B3N8R5TW") }));

    std::int64_t mainTick = 0;

    for (localTick = 500; localTick < 520; ++localTick)
    {
        while (mainAt (mainTick) + 9ms <= dueAt (localTick))
        {
            follower.beat (mainTick, mainAt (mainTick) + (mainTick % 2 == 0 ? 3ms : 9ms));
            ++mainTick;
        }

        follower.beforeTick (localTick, dueAt (localTick), 0.0004);
    }

    REQUIRE (follower.delayFixed());

    /*  e = arrival - main tick, in local ticks: 500 + (3..9 ms - 11 ms) / 20 ms,
        so 499.6 to 499.9 - the latest seen is 499.9, a slot a tick after it
        is 501, and Δ is 501 less the clocks' 499.6 (less half a 0.4 ms trip),
        to the nearest tick: 1. */
    CHECK (follower.offset() == 501);
    CHECK (follower.delay() == 1);
    CHECK (follower.spread() == doctest::Approx (0.3).epsilon (0.01));

    //  The record of tick 3 had its slot at 504, long gone: it went at once, late.
    REQUIRE (submitted.size() == 1u);
    CHECK (follower.late() == 1);
    CHECK (submitted[0].second.origin == "main:cli");

    submitted.clear();

    //  Three records of tick 30, one of 31, one of 55: slots 531, 532, 556.
    follower.record (mainRecord (30, "node.set", { s ("/godot/cue/B3N8R5TW/notes"), s ("one") }));
    follower.record (mainRecord (30, "go"));
    follower.record (mainRecord (30, "go"));
    follower.record (mainRecord (31, "go.doh"));
    follower.record (mainRecord (55, "go"));

    for (localTick = 520; localTick < 560; ++localTick)
        follower.beforeTick (localTick, dueAt (localTick), 0.0004);

    REQUIRE (submitted.size() == 5u);
    CHECK (submitted[0].first == 531);
    CHECK (submitted[1].first == 531);
    CHECK (submitted[2].first == 531);
    CHECK (submitted[3].first == 532);
    CHECK (submitted[4].first == 556);
    CHECK (submitted[0].second.command == "node.set");
    CHECK (submitted[3].second.command == "go.doh");
    CHECK (follower.late() == 1);

    SUBCASE ("a record that arrives after its slot goes in at once, with the rest of its tick")
    {
        submitted.clear();
        follower.record (mainRecord (40, "go"));    // slot 541, and the backup is at 560
        follower.record (mainRecord (40, "go.doh"));
        follower.record (mainRecord (80, "go"));    // slot 581

        localTick = 560;
        follower.beforeTick (localTick, dueAt (localTick), 0.0004);

        REQUIRE (submitted.size() == 2u);
        CHECK (submitted[0].first == 560);
        CHECK (submitted[1].first == 560);
        CHECK (follower.late() == 3);

        for (localTick = 561; localTick < 590; ++localTick)
            follower.beforeTick (localTick, dueAt (localTick), 0.0004);

        REQUIRE (submitted.size() == 3u);
        CHECK (submitted[2].first == 581);
    }

    SUBCASE ("held (PRD §3.34): a pass at a frozen tick lets every record that has arrived in at once, Play among them, and counts none late")
    {
        /*  The backup held with its main at 560: the main's Play, at its own
            frozen tick 70, has a slot - 571 - the backup's tick will never
            reach while it stands. */
        submitted.clear();
        follower.record (mainRecord (70, "run.playAll"));
        follower.record (mainRecord (90, "go"));

        localTick = 560;
        follower.beforeTick (localTick, dueAt (localTick), 0.0004, true);

        REQUIRE (submitted.size() == 2u);
        CHECK (submitted[0].first == 560);
        CHECK (submitted[0].second.command == "run.playAll");
        CHECK (follower.late() == 1);
        CHECK (follower.waiting() == 0u);
    }

    SUBCASE ("the link lost: what waits goes in at once, and nothing more is held")
    {
        submitted.clear();
        follower.record (mainRecord (70, "go"));
        follower.stop();

        CHECK_FALSE (follower.isFollowing());
        CHECK (submitted.size() == 1u);
        CHECK (follower.waiting() == 0u);
    }
}

TEST_CASE ("follow: a sound clock that stood moves the offset with it, by the map and not by late beats (audit 2026-12-26, B28)")
{
    std::vector<std::pair<std::int64_t, Event>> submitted;
    std::int64_t localTick = 500;

    pair::Follower follower { [&] (Event event) { submitted.emplace_back (localTick, std::move (event)); return true; } };
    const auto dueAt = [] (std::int64_t local) { return t0 + 20ms * local; };

    follower.start();

    for (; localTick < 520; ++localTick)
    {
        follower.beat (localTick - 500, dueAt (localTick));
        follower.beforeTick (localTick, dueAt (localTick), 0.0004);
    }

    REQUIRE (follower.delayFixed());
    const auto offset = follower.offset();
    const auto clocks = follower.clockOffset();

    //  A tick of wobble, and one reading far off: nothing.
    for (int n = 0; n < 200; ++n)
        follower.tickOffsetMapped (clocks + (n % 2 == 0 ? 0.9 : -0.2));

    follower.tickOffsetMapped (clocks + 30.0);
    follower.tickOffsetMapped (clocks);
    CHECK (follower.offset() == offset);
    CHECK (follower.takeMoved() == 0);

    //  This machine's count stood for 47 ticks: the leader's tick is now that much earlier here.
    for (int n = 0; n < 40; ++n)
        follower.tickOffsetMapped (clocks + 0.9 - 47.0);

    CHECK (follower.offset() == offset - 47);
    CHECK (follower.takeMoved() == -47);
    CHECK (follower.takeMoved() == 0);

    //  A record of the leader's goes in where the two are now.
    follower.record (mainRecord (200, "go"));

    for (localTick = 600; localTick < 760; ++localTick)
        follower.beforeTick (localTick, dueAt (localTick), 0.0004);

    REQUIRE (submitted.size() == 1u);
    CHECK (submitted.front().first == 200 + offset - 47);
}

TEST_CASE ("follow: a leader whose tick stands seats its backup all the same, and is measured once it goes on (audit 2026-12-26, B32)")
{
    std::vector<std::pair<std::int64_t, Event>> submitted;
    std::int64_t localTick = 100;

    pair::Follower follower { [&] (Event event) { submitted.emplace_back (localTick, std::move (event)); return true; } };
    const auto dueAt = [] (std::int64_t local) { return t0 + 20ms * local; };

    //  Paused at its tick 5000, which it beat once as the link came up, and never again.
    follower.start();
    follower.beat (5000, dueAt (localTick));

    pair::Position at;
    at.counter = 1;
    at.tick = 5000;
    at.showPaused = true;
    follower.position (5000, pair::toText (at));

    for (; localTick < 200 && submitted.empty(); ++localTick)
        follower.beforeTick (localTick, dueAt (localTick), 0.0004);

    REQUIRE (submitted.size() == 1u);
    CHECK (submitted.front().second.command == "pair.seat");
    CHECK (submitted.front().first < 160);
    CHECK (follower.delayFixed());

    //  Its Play goes in at once, and its ticks are measured as they come.
    const auto held = localTick;

    for (int n = 0; n < 30; ++n, ++localTick)
    {
        follower.beat (5001 + n, dueAt (localTick) + 5ms);
        follower.beforeTick (localTick, dueAt (localTick), 0.0004);
    }

    const auto measured = follower.offset();
    CHECK (measured >= held - 5001 + 1);
    CHECK (measured <= held - 5001 + 3);

    //  A leader that beats is measured, and no position is taken early.
    pair::Follower ordinary { [&] (Event event) { submitted.emplace_back (localTick, std::move (event)); return true; } };
    submitted.clear();
    ordinary.start();
    ordinary.position (5000, pair::toText (at));

    for (int n = 0; n < 5; ++n, ++localTick)
    {
        ordinary.beat (5000 + n, dueAt (localTick));
        ordinary.beforeTick (localTick, dueAt (localTick), 0.0004);
    }

    CHECK (submitted.empty());
}

//==============================================================================
/*  TWO MACHINES ON THEIR OWN CLOCKS (audit 2026-12-27, pair-drift, pair-3,
    pair-6): the follower and its `InStep` run as serve runs them, against a
    leader whose tick T begins at T * (1 + drift) + 1000 of this machine's ticks
    and whose word on it takes `wire` more to arrive. */
namespace
{
    struct Apart
    {
        double drift = 0.0;         // of a tick, a tick
        double wire = 0.0;          // of a tick
        double step = 0.0;          // and moved by this, all at once, at `stepAt`
        std::int64_t stepAt = 0;
    };

    struct ApartSaid
    {
        std::int64_t outTicks = 0;      // ticks not in step once first compared
        std::int64_t moved = 0;         // what the offset moved by, in all
        int seatsAsked = 0;
        bool inStepAtEnd = false;
    };

    ApartSaid runApart (const Apart& apart, std::int64_t ticks)
    {
        pair::Follower follower { [] (Event) { return true; } };
        pair::InStep inStep;
        const pair::Labels labels;
        const auto dueAt = [] (std::int64_t local) { return t0 + 20ms * local; };
        const auto beginsAt = [&apart] (std::int64_t theirs, std::int64_t local)
        {
            return static_cast<double> (theirs) * (1.0 + apart.drift) + 1000.0 + (local >= apart.stepAt ? apart.step : 0.0);
        };

        ApartSaid said;
        std::int64_t theirs = 0, offsetAtFix = 0;
        auto compared = false;
        follower.start();

        for (std::int64_t local = 1000; local < 1000 + ticks; ++local)
        {
            for (; beginsAt (theirs, local) + apart.wire <= static_cast<double> (local); ++theirs)
            {
                const auto into = beginsAt (theirs, local) + apart.wire - static_cast<double> (local);
                follower.beat (theirs, dueAt (local) + std::chrono::nanoseconds (static_cast<std::int64_t> (into * 2.0e7)));

                if (theirs % pair::summaryEveryTicks == 0)
                {
                    pair::Summary summary;
                    summary.tick = theirs;
                    inStep.heard (std::move (summary));
                }
            }

            if (follower.delayFixed())
            {
                const auto at = local - follower.offset();
                follower.tickOffsetMapped (beginsAt (at, local) - static_cast<double> (at));
            }

            follower.beforeTick (local, dueAt (local), 0.0004);

            if (follower.delayFixed() && offsetAtFix == 0)
                offsetAtFix = follower.offset();

            if (follower.wantsSeat (inStep.inStep()))
                ++said.seatsAsked;

            inStep.afterTick (local, follower.offset(), follower.delayFixed(), [] { return pair::Summary {}; }, labels);
            compared = compared || inStep.inStep();

            if (compared && ! inStep.inStep())
                ++said.outTicks;
        }

        said.moved = follower.offset() - offsetAtFix;
        said.inStepAtEnd = inStep.inStep();
        return said;
    }
}

TEST_CASE ("follow: two clocks that drift apart stay in step, however long and whichever way (audit 2026-12-27, pair-drift)")
{
    /*  FOUR PARTS IN TEN THOUSAND, ten times what two interfaces do, so twenty
        minutes here are the three hours a show runs. */
    constexpr std::int64_t ticks = 20 * 60 * 50;

    for (const auto drift : { 4.0e-4, -4.0e-4, 2.0e-4, -2.0e-4 })
        for (const auto wire : { 0.05, 0.4, 0.95 })
        {
            CAPTURE (drift);
            CAPTURE (wire);
            const auto said = runApart ({ drift, wire }, ticks);

            CHECK (said.outTicks == 0);
            CHECK (said.inStepAtEnd);

            //  Followed all the way, and never past it: within a tick of what the clocks did.
            CHECK (std::abs (static_cast<double> (said.moved) - drift * static_cast<double> (ticks)) < 1.0);
        }
}

TEST_CASE ("follow: a clock moved by one tick to one and a half keeps the leader's word ahead of its slot (audit 2026-12-27, pair-3)")
{
    for (const auto step : { 0.8, 1.05, 1.45, 1.6, 3.2, -1.45 })
        for (const auto wire : { 0.05, 0.6, 0.95 })
        {
            CAPTURE (step);
            CAPTURE (wire);
            const auto said = runApart ({ 0.0, wire, step, 1500 }, 10 * 60 * 50);
            CHECK (said.inStepAtEnd);

            //  Half a second to be sure of it, and a summary to say so.
            CHECK (said.outTicks <= 40);
        }
}

TEST_CASE ("follow: moves of the offset are added up until a seat, and the leader asked once they are heard (audit 2026-12-27, pair-6)")
{
    pair::Follower follower { [] (Event) { return true; } };
    const auto dueAt = [] (std::int64_t local) { return t0 + 20ms * local; };
    std::int64_t local = 100;

    const auto run = [&] (double clocks, int ticks)
    {
        for (int n = 0; n < ticks; ++n, ++local)
        {
            follower.tickOffsetMapped (clocks);
            follower.beforeTick (local, dueAt (local), 0.0004);
        }
    };

    follower.start();

    for (; local < 120; ++local)
    {
        follower.beat (local - 100, dueAt (local));
        follower.beforeTick (local, dueAt (local), 0.0004);
    }

    REQUIRE (follower.delayFixed());
    run (100.0, 30);
    CHECK_FALSE (follower.wantsSeat (false));          // out of step, and not by the clocks

    //  A tick, and what plays is still where it is said to be: nothing to put right.
    run (101.0, 30);
    CHECK (follower.takeMoved() == 1);
    CHECK_FALSE (follower.wantsSeat (true));

    //  Two more, one at a time: past the two ticks a playhead may be out by.
    run (102.0, 30);
    CHECK_FALSE (follower.wantsSeat (true));
    run (103.0, 30);
    CHECK (follower.wantsSeat (true));
    CHECK_FALSE (follower.wantsSeat (true));           // asked once

    //  One tick, and said to be out already: asked without waiting for the third.
    run (104.0, 30);
    CHECK (follower.wantsSeat (false));
    CHECK_FALSE (follower.wantsSeat (false));

    //  And a seat that has come settles it.
    run (106.0, 60);
    pair::Position at;
    at.counter = 1;
    at.tick = local - follower.offset() + 5;
    follower.position (at.tick, pair::toText (at));
    run (106.0, 10);
    REQUIRE (follower.seats() == 1);
    CHECK_FALSE (follower.wantsSeat (false));
}

TEST_CASE ("follow: a machine that is itself paused as its follow begins takes the leader's position, and its Play (audit 2026-12-27, pair-4)")
{
    /*  THE INTERVAL: the show paused on both, the operator takes over on the
        backup, and this machine - its own tick standing - begins to follow. */
    std::vector<std::pair<std::int64_t, Event>> submitted;
    std::int64_t local = 900;

    pair::Follower follower { [&] (Event event) { submitted.emplace_back (local, std::move (event)); return true; } };
    const auto dueAt = [] (std::int64_t at) { return t0 + 20ms * at; };

    pair::Position at;
    at.counter = 1;
    at.tick = 5000;
    at.showPaused = true;
    follower.start();
    follower.position (5000, pair::toText (at));

    for (int n = 0; n < 100 && submitted.empty(); ++n)
        follower.beforeTick (local, dueAt (local) + 20ms * n, 0.0004, true);

    REQUIRE (submitted.size() == 1u);
    CHECK (submitted.front().second.command == "pair.seat");
    CHECK (follower.delayFixed());

    //  The leader's Play, given ten minutes on at its own standing tick, goes in at once.
    follower.record (mainRecord (5000, "run.playAll"));
    follower.beforeTick (local, dueAt (local), 0.0004, true);
    REQUIRE (submitted.size() == 2u);
    CHECK (submitted.back().second.command == "run.playAll");

    //  And then its ticks are measured as they come.
    const auto stood = local;

    for (int n = 0; n < 30; ++n)
    {
        ++local;
        follower.beat (5001 + n, dueAt (local) + 5ms);
        follower.beforeTick (local, dueAt (local), 0.0004);
    }

    CHECK (follower.offset() >= stood - 5000 + 1);
    CHECK (follower.offset() <= stood - 5000 + 3);
}

TEST_CASE ("follow: with both machines sending and one of them standing, what the other is told goes in as it comes, Play among it (proofread 2026-12-28, 02-pair F8)")
{
    std::vector<std::pair<std::int64_t, Event>> submitted;
    std::int64_t local = 900;
    const auto dueAt = [] (std::int64_t at) { return t0 + 20ms * at; };
    const auto taking = [&] (Event event) { submitted.emplace_back (local, std::move (event)); return true; };

    SUBCASE ("both paused as the cable comes back")
    {
        pair::Follower follower { taking };
        follower.start();
        follower.setBothSending (true);
        follower.beforeTick (local, dueAt (local), 0.0004, true);
        CHECK (submitted.empty());

        follower.record (mainRecord (5000, "run.playAll"));
        follower.beforeTick (local, dueAt (local), 0.0004, true);
        REQUIRE (submitted.size() == 1u);
        CHECK (submitted.back().second.command == "run.playAll");
        CHECK (submitted.back().second.origin == "main:cli");
        CHECK (follower.late() == 0);

        //  And playing, both of them: measured, and each command at its slot from then on.
        for (int n = 0; n < 30; ++n)
        {
            ++local;
            follower.beat (5001 + n, dueAt (local) + 5ms);
            follower.beforeTick (local, dueAt (local), 0.0004);
        }

        REQUIRE (follower.delayFixed());
        const auto slot = 5031 + follower.offset();
        follower.record (mainRecord (5031, "go"));

        while (submitted.size() < 2u && local < slot + 5)
        {
            ++local;
            follower.beforeTick (local, dueAt (local), 0.0004);
        }

        REQUIRE (submitted.size() == 2u);
        CHECK (submitted.back().first == slot);
    }

    SUBCASE ("the other alone paused: its Esc, and its Play, with no tick of its to measure")
    {
        pair::Follower follower { taking };
        follower.start();
        follower.setBothSending (true);
        follower.beat (5000, dueAt (local));
        follower.record (mainRecord (5000, "run.stopAll"));

        for (int n = 0; n < 75 && submitted.empty(); ++n, ++local)
            follower.beforeTick (local, dueAt (local), 0.0004);

        REQUIRE (submitted.size() == 1u);
        CHECK (submitted.back().second.command == "run.stopAll");
        CHECK (submitted.back().first < 960);

        //  From then on at once, for as long as it stands.
        follower.record (mainRecord (5000, "run.playAll"));
        follower.beforeTick (local, dueAt (local), 0.0004);
        CHECK (submitted.size() == 2u);
        CHECK_FALSE (follower.delayFixed());
    }

    SUBCASE ("this one's interface gone for five seconds: the other's GO and Esc are where they were after it (audit 2027-01-02, C53)")
    {
        pair::Follower follower { taking };
        follower.start();
        follower.setBothSending (true);
        std::int64_t theirs = 5000;
        auto clock = dueAt (local);

        const auto pass = [&] (bool stands)
        {
            clock += 20ms;
            ++theirs;
            local += stands ? 0 : 1;
            follower.beat (theirs, clock + 5ms);
            follower.beforeTick (local, clock, 0.0004, stands);
        };

        const auto ticksFor = [&] (const char* command)
        {
            submitted.clear();
            follower.record (mainRecord (theirs, command));
            auto passes = 0;

            while (submitted.empty() && passes < 400)
            {
                pass (false);
                ++passes;
            }

            return passes;
        };

        for (int n = 0; n < 40; ++n)
            pass (false);

        REQUIRE (follower.delayFixed());
        const auto before = ticksFor ("go");
        CHECK (before <= 3);

        for (int n = 0; n < 250; ++n)
            pass (true);

        //  At once after it, and from then on.
        CHECK (ticksFor ("run.stopAll") <= 40);

        for (int n = 0; n < 40; ++n)
            pass (false);

        CHECK (ticksFor ("go") == before);
        CHECK (ticksFor ("run.stopAll") == before);
        CHECK (follower.takeMoved() == -250);
        CHECK_FALSE (follower.wantsSeat (false));
    }

    SUBCASE ("a machine that follows still waits for where its leader is")
    {
        pair::Follower follower { taking };
        follower.start();
        follower.setBothSending (false);
        follower.record (mainRecord (5000, "go"));

        for (int n = 0; n < 100; ++n)
            follower.beforeTick (local, dueAt (local), 0.0004, n < 50);

        CHECK (submitted.empty());
    }
}

TEST_CASE ("follow: a position asked for that never came is asked for again, and one that waits its slot or cannot be read is not (proofread 2026-12-28, 02-pair F9)")
{
    pair::Follower follower { [] (Event) { return true; } };
    const auto dueAt = [] (std::int64_t at) { return t0 + 20ms * at; };
    const auto now = [] (std::chrono::milliseconds after) { return t0 + after; };

    follower.start();
    CHECK_FALSE (follower.seatOverdue (now (0ms), false));
    CHECK_FALSE (follower.seatOverdue (now (9000ms), false));

    //  Asked for: two seconds, and two more after each time it is asked again.
    CHECK_FALSE (follower.seatOverdue (now (10000ms), true));
    CHECK_FALSE (follower.seatOverdue (now (11980ms), true));
    CHECK (follower.seatOverdue (now (12000ms), true));
    CHECK_FALSE (follower.seatOverdue (now (12020ms), true));
    CHECK_FALSE (follower.seatOverdue (now (13980ms), true));
    CHECK (follower.seatOverdue (now (14000ms), true));

    //  Here, and waiting for the offset: nothing is overdue, however long that takes.
    pair::Position at;
    at.counter = 1;
    at.tick = 5000;
    follower.position (5000, pair::toText (at));
    CHECK_FALSE (follower.seatOverdue (now (17000ms), true));
    CHECK_FALSE (follower.seatOverdue (now (20000ms), true));

    std::int64_t local = 900;

    for (int n = 0; n < 30; ++n, ++local)
    {
        follower.beat (5000 + n, dueAt (local));
        follower.beforeTick (local, dueAt (local), 0.0004);
    }

    REQUIRE (follower.seats() == 1);
    CHECK_FALSE (follower.seatOverdue (now (20020ms), false));

    //  One of a build this one cannot read: said to be on its way for as long as it was, and not asked for for ever.
    CHECK_FALSE (follower.seatOverdue (now (30000ms), true));
    follower.position (5030, "position i:4 h:1 h:5030\nend\n");

    for (int n = 0; n < 10; ++n, ++local)
        follower.beforeTick (local, dueAt (local), 0.0004);

    REQUIRE (follower.seatsDropped() == 1);
    CHECK_FALSE (follower.seatOverdue (now (33000ms), true));
    CHECK_FALSE (follower.seatOverdue (now (60000ms), true));
    CHECK (follower.isPositionUnread());        // said, for it never comes (audit 2027-01-02, C57)

    //  One it can read, and it is known again.
    at.tick = 5045;
    follower.position (5045, pair::toText (at));

    for (int n = 0; n < 30; ++n, ++local)
        follower.beforeTick (local, dueAt (local), 0.0004);

    CHECK_FALSE (follower.isPositionUnread());

    //  Another follow asks afresh.
    follower.stop();
    follower.start();
    CHECK_FALSE (follower.seatOverdue (now (61000ms), true));
    CHECK (follower.seatOverdue (now (63000ms), true));
}

TEST_CASE ("follow: a leader that dials judges a relay by the connection it came down, not by one before it (audit 2026-12-27, pair-1)")
{
    /*  THE MAIN'S COMPUTER REBOOTED and follows the backup that took over. The
        backup dials it at the same address as before, and the main's steady
        clock has started again from nought. */
    pair::Stream stream { "S-backup" };
    stream.setLeading (true);
    std::vector<LogRecord> relayed;
    stream.setRelayed ([&relayed] (const LogRecord& record) { relayed.push_back (record); });

    const std::string path = "10.0.0.1:8010";
    const auto bytes = pair::relayOf (Event { "window", "go", {} }, 7);
    const auto relay = osc::decode (bytes.data(), bytes.size());
    REQUIRE (relay.ok);

    //  Nine days up, a second of pongs.
    for (int n = 0; n < 10; ++n)
        stream.notePong (path, 777'600'000'000'000LL + n * 100'000'000LL, t0 + std::chrono::milliseconds (100 * n + 2));

    stream.received (path, relay.packet, t0 + 950ms);
    REQUIRE (relayed.size() == 1u);

    //  Dialled again two minutes on: the first command comes before any pong of the new connection.
    stream.opened (path);
    stream.received (path, relay.packet, t0 + 120s);
    CHECK (relayed.size() == 2u);

    //  And its clock reads forty seconds now, for the rest of the evening.
    for (int n = 0; n < 50; ++n)
        stream.notePong (path, 40'000'000'000LL + n * 100'000'000LL, t0 + 120s + std::chrono::milliseconds (100 * n + 12));

    stream.received (path, relay.packet, t0 + 125s);
    CHECK (relayed.size() == 3u);
    CHECK (stream.relaysLate() == 0);

    //  A queue on the new connection is still a queue.
    stream.notePong (path, 45'000'000'000LL, t0 + 133s);
    stream.received (path, relay.packet, t0 + 133s);
    CHECK (relayed.size() == 3u);
    CHECK (stream.relaysLate() == 1);

    //  And the server's own, closed: forgotten with it.
    stream.closed (path);
    stream.received (path, relay.packet, t0 + 134s);
    CHECK (relayed.size() == 4u);
}

TEST_CASE ("follow: Δ is the beats' spread and a tick's margin - more on a network that jitters more")
{
    /*  THE BACKUP'S TICK L IS DUE 10 MS AFTER THE MAIN'S TICK L - 100 BEGAN,
        and a beat leaves the main `lag` after its tick began: read as a tick
        of the backup's clock it arrives at 100 + (lag - 10 ms) / 20 ms past
        the main's tick. */
    const auto measure = [] (std::chrono::milliseconds earliest, std::chrono::milliseconds latest, double roundTrip)
    {
        pair::Follower follower { [] (Event) { return true; } };
        follower.start();

        for (std::int64_t local = 100; local < 140; ++local)
        {
            const auto mainTick = local - 101;
            const auto lag = mainTick % 2 == 0 ? earliest : latest;
            follower.beat (mainTick, t0 + 20ms * mainTick + lag);
            follower.beforeTick (local, t0 + 20ms * (local - 100) + 10ms, roundTrip);
        }

        REQUIRE (follower.delayFixed());
        return std::make_pair (follower.offset(), follower.delay());
    };

    /*  A quiet network, 1 to 3 ms: arrivals at 99.55 to 99.65, the slot a tick
        after the latest - 101 - and Δ 101 less 99.55 and a quarter of a
        millisecond's half trip, to the nearest tick: one. */
    CHECK (measure (1ms, 3ms, 0.0005) == std::make_pair (std::int64_t { 101 }, 1));

    //  1 to 15 ms: the latest at 100.25, so the slot is 102, and Δ two.
    CHECK (measure (1ms, 15ms, 0.0005) == std::make_pair (std::int64_t { 102 }, 2));

    //  A network that sometimes takes 32 ms: 99.6 to 101.1, slot 103, Δ three.
    CHECK (measure (2ms, 32ms, 0.002) == std::make_pair (std::int64_t { 103 }, 3));

    //  No round trip yet: the offset waits for three times the beats, then is fixed without one.
    pair::Follower patient { [] (Event) { return true; } };
    patient.start();

    for (std::int64_t local = 100; local < 115; ++local)
    {
        patient.beat (local - 101, t0 + 20ms * (local - 101) + 2ms);
        patient.beforeTick (local, t0 + 20ms * (local - 100) + 10ms, 0.0);
    }

    CHECK_FALSE (patient.delayFixed());

    for (std::int64_t local = 115; local < 140; ++local)
    {
        patient.beat (local - 101, t0 + 20ms * (local - 101) + 2ms);
        patient.beforeTick (local, t0 + 20ms * (local - 100) + 10ms, 0.0);
    }

    CHECK (patient.delayFixed());
    CHECK (patient.offset() == 101);
    CHECK (patient.delay() == 1);
}

TEST_CASE ("follow: a record applied otherwise than on the main is counted and said, the first in a sentence")
{
    pair::Follower follower { [] (Event) { return true; } };
    follower.start();

    for (std::int64_t local = 100; local < 115; ++local)
    {
        follower.beat (local - 101, t0 + 20ms * (local - 101) + 2ms);
        follower.beforeTick (local, t0 + 20ms * (local - 100), 0.001);
    }

    REQUIRE (follower.delayFixed());

    auto taken = mainRecord (20, "go", { s ("RUN00001") });
    auto refused = mainRecord (20, "go");
    refused.kind = LogRecord::Kind::rejected;
    refused.reason = "too-soon";

    follower.record (taken);
    follower.record (refused);
    follower.record (taken);

    const auto slot = 20 + follower.offset();
    follower.beforeTick (slot, t0 + 20ms * (slot - 100), 0.001);
    REQUIRE (follower.waiting() == 0u);

    //  As the backup writes them: the first alike, the second applied, the third with another run.
    auto first = taken;
    first.origin = "main:cli";
    follower.applied (first);
    CHECK (follower.differences() == 0);
    CHECK (follower.differs().empty());

    //  A record that is not the main's is no business of the comparison.
    follower.applied (mainRecord (121, "run.ended", { s ("RUN00001") }, "engine"));
    CHECK (follower.differences() == 0);

    auto second = taken;
    second.origin = "main:cli";
    follower.applied (second);
    CHECK (follower.differences() == 1);
    CHECK (follower.differs() == "1 record applied otherwise than on the main; the first, go at the main's tick 20:"
                                 " refused there (too-soon), applied here");

    auto third = taken;
    third.origin = "main:cli";
    third.args = { s ("RUN00009") };
    follower.applied (third);
    CHECK (follower.differences() == 2);
    CHECK (follower.differs().rfind ("2 records applied otherwise than on the main; the first, go at the main's tick 20", 0) == 0);
}

TEST_CASE ("follow: a record the full queue dropped puts the comparison out of step for one pass, not for the session (audit 2026-12-02)")
{
    //  The queue refuses the second submit: it dropped its oldest, which writes no record.
    auto submits = 0;
    pair::Follower follower { [&submits] (Event) { return ++submits != 2; } };
    follower.start();

    for (std::int64_t local = 100; local < 115; ++local)
    {
        follower.beat (local - 101, t0 + 20ms * (local - 101) + 2ms);
        follower.beforeTick (local, t0 + 20ms * (local - 100), 0.001);
    }

    REQUIRE (follower.delayFixed());

    const auto go = [] (const char* run) { return mainRecord (20, "go", { s (run) }); };
    follower.record (go ("RUN00001"));
    follower.record (go ("RUN00002"));
    follower.record (go ("RUN00003"));

    auto slot = 20 + follower.offset();
    follower.beforeTick (slot, t0 + 20ms * (slot - 100), 0.001);
    REQUIRE (follower.waiting() == 0u);

    /*  THE DROP ITSELF IS SAID, ONCE (proofread 2026-12-02): a record that was
        waiting here was never applied, and that is a difference from the main
        whatever the comparison of the others says. */
    CHECK (follower.differences() == 1);
    CHECK (follower.differs() == "1 record applied otherwise than on the main; the first, at the main's tick 20"
                                 " this machine's queue was full and dropped a record waiting in it, never applied here");

    //  The first and the third come back; the second never does. Neither is counted.
    for (const auto* run : { "RUN00001", "RUN00003" })
    {
        auto written = go (run);
        written.origin = "main:cli";
        follower.applied (written);
    }

    CHECK (follower.differences() == 1);

    //  The next pass is lined up again: each comes back as itself, and agrees.
    auto later = mainRecord (21, "go", { s ("RUN00004") });
    follower.record (later);
    ++slot;
    follower.beforeTick (slot, t0 + 20ms * (slot - 100), 0.001);
    later.origin = "main:cli";
    follower.applied (later);
    CHECK (follower.differences() == 1);

    later.args = { s ("RUN00009") };
    follower.record (mainRecord (22, "go", { s ("RUN00005") }));
    ++slot;
    follower.beforeTick (slot, t0 + 20ms * (slot - 100), 0.001);
    follower.applied (later);
    CHECK (follower.differences() == 2);
}

//==============================================================================
/*  THE UNDO DEBT RD.3 LEFT (§58.7): an engine record that writes nothing to the
    show - `audio.armed`, whose moment is when THIS machine's media was ready -
    ends nobody's drag; one that writes the show is a step of its own. */
TEST_CASE ("follow: an engine record that writes nothing ends no drag; one that writes the show is a step of its own")
{
    Engine engine;
    engine.log().openInMemory ({});
    doc::ShowDocument document;
    doc::registerDocumentCommands (engine.commands(), document);

    engine.commands().add ({ "audio.armed", "The engine's report, writing nothing.", { { "run", 's', false } }, false,
                             [] (CommandContext&, const std::vector<osc::Value>& args) { return Outcome::ok (args); } });

    engine.setBeforeApply ([&document] (const Command& command, const Event& event,
                                        const std::vector<osc::Value>& args, std::int64_t tick)
                           { cue::beginUndoStep (document, nullptr, command, event, args, tick); });

    const auto listId = document.createList ("Sound").id;
    const auto cueId = document.createCue (listId, 0, "memo", "Lights").id;
    const auto preWait = "/godot/cue/" + cueId + "/preWait";

    std::int64_t tick = 10;
    const auto drag = [&] (double seconds)
    {
        REQUIRE (engine.submit ("cli", "node.set", { s (preWait), osc::Value::float64 (seconds) }));
        engine.processTick (tick++);
    };

    const auto history = [&document] { return document.history (doc::UndoDomain::document).getUndoDescriptions(); };
    const auto before = history();

    drag (0.1);
    drag (0.2);

    REQUIRE (engine.submit (origin::engine, "audio.armed", { s ("RUN00001") }));
    engine.processTick (tick++);

    //  Refused, too - a report for a run that is gone - and still nothing.
    REQUIRE (engine.submit (origin::engine, "audio.armed", {}));
    engine.processTick (tick++);

    drag (0.3);
    drag (0.4);

    //  ONE STEP for the whole drag.
    CHECK (history().size() == before.size() + 1);

    SUBCASE ("and one undo takes the whole drag back")
    {
        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        CHECK (document.getAttribute (preWait) == std::optional<std::string> ("0"));
    }

    SUBCASE ("an engine write to the show is a step of its own, after the operator's")
    {
        drag (0.5);
        CHECK (history().size() == before.size() + 1);

        REQUIRE (engine.submit (origin::engine, "node.set", { s ("/godot/cue/" + cueId + "/notes"), s ("by the engine") }));
        engine.processTick (tick++);

        CHECK (history().size() == before.size() + 2);

        //  Taken back alone: the drag stays where the hand left it.
        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        CHECK (document.getAttribute ("/godot/cue/" + cueId + "/notes") == std::optional<std::string> (""));
        CHECK (document.getAttribute (preWait) == std::optional<std::string> ("0.5"));

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        CHECK (document.getAttribute (preWait) == std::optional<std::string> ("0"));
    }
}

//==============================================================================
namespace
{
    /*  The audio side of a machine with nobody listening: arms complete when the
        test says, nothing else happens by itself (GoTests' FakePlayer, cut down
        to what a run table needs). */
    struct QuietPlayer final : cue::Player
    {
        int trackCount() const override                     { return 8; }
        void requestArm (const cue::ArmRequest& request) override { arms.push_back (request); }
        int slotCount() const override                      { return 1; }
        bool launchAtSample (int, int, std::int64_t) override { return true; }
        bool stop (int) override                            { return true; }
        bool stopAtSample (int, int, std::int64_t) override { return true; }
        void setLevelDb (int, double) override              {}
        void setRouting (int, const std::vector<cue::Coefficient>&) override {}
        bool isPlaying (int) const override                 { return false; }
        bool isArmReady (int track) const override          { return ready.count (track) > 0; }
        std::int64_t samplesElapsed() const override        { return samples; }
        int blockSize() const override                      { return 128; }
        int sampleRate() const override                     { return 48000; }
        int channelsPerTrack() const override               { return 2; }

        void completeArms (Engine& engine)
        {
            for (const auto& arm : arms)
            {
                engine.submit (origin::engine, "audio.armed", { s (arm.runId), osc::Value::int32 (arm.track) });
                ready.insert (arm.track);
            }

            arms.clear();
        }

        std::vector<cue::ArmRequest> arms;
        std::set<int> ready;
        std::int64_t samples = 0;
    };

    /*  ONE MACHINE: its own engine, show, run table and sound, the show read
        from one text, the undo rule the serve's (cue::beginUndoStep). */
    struct Machine
    {
        explicit Machine (const std::string& showText)
        {
            engine.log().openInMemory ({});
            REQUIRE (doc::CanonicalXml::read (showText, document).ok);

            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerRunCommands (engine.commands(), runs);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

            runner.setPlayer (&audio);
            runner.setSamplesPerTick (960);

            engine.setBeforeApply ([this] (const Command& command, const Event& event,
                                           const std::vector<osc::Value>& args, std::int64_t tick)
                                   { cue::beginUndoStep (document, nullptr, command, event, args, tick); });
        }

        void tickOnce (std::int64_t tick)
        {
            audio.samples = tick * 960;
            runner.beforeTick (engine, tick);
            engine.processTick (tick);
            audio.completeArms (engine);
        }

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds { doc::IdRegistry::withSeed (11) };
        cue::Runner runner { document, runs, runIds, focus };
        QuietPlayer audio;
    };

    struct RunLine
    {
        std::string id, cue, state, parent;
        bool operator== (const RunLine& other) const
        {
            return id == other.id && cue == other.cue && state == other.state && parent == other.parent;
        }
    };

    std::vector<RunLine> linesOf (const cue::RunTable& runs)
    {
        std::vector<RunLine> out;

        for (const auto& run : runs.all())
            out.push_back ({ run.id, run.cue, run.state, run.parent });

        return out;
    }

    /*  THE WIRE AS A TCP CONNECTION IS: in order, each frame arriving no sooner
        than the one before it, a random 0 to 15 ms after it left. */
    struct JitteryWire
    {
        struct Frame
        {
            Clock::time_point at;
            osc::Packet packet;
        };

        explicit JitteryWire (unsigned seed) : random (seed) {}

        pair::Stream::Send send()
        {
            return [this] (const std::string&, const std::vector<std::uint8_t>& bytes)
            {
                const auto decoded = osc::decode (bytes.data(), bytes.size());

                if (! decoded.ok)
                    return false;

                auto at = sentAt + std::chrono::microseconds (jitter (random));
                at = std::max (at, lastArrival);
                lastArrival = at;
                frames.push_back ({ at, decoded.packet });
                return true;
            };
        }

        void deliverUpTo (Clock::time_point now, pair::Receiver& receiver)
        {
            while (! frames.empty() && frames.front().at <= now)
            {
                receiver.deliver ("127.0.0.1:5010", frames.front().packet, frames.front().at);
                frames.pop_front();
            }
        }

        std::mt19937 random;
        std::uniform_int_distribution<int> jitter { 0, 15000 };
        Clock::time_point sentAt {}, lastArrival {};
        std::deque<Frame> frames;
    };
}

TEST_CASE ("follow: two engines, one show, a link with jitter - the backup refuses what the main refused, its runs are the main's a delay later, its undo the main's")
{
    std::string text, listId, thunder, house, preshow, rain, lights;

    {
        doc::ShowDocument show;
        listId = show.createList ("Sound").id;
        thunder = show.createCue (listId, 0, "media", "Thunder").id;
        REQUIRE (show.setAttribute ("/godot/cue/" + thunder + "/file", "thunder.wav").ok);
        house = show.createCue (listId, 1, "memo", "House to half").id;
        preshow = show.createCue (listId, 2, "group", "Preshow").id;
        REQUIRE (show.setAttribute ("/godot/cue/" + preshow + "/advance", "auto").ok);

        for (int n = 0; n < 3; ++n)
            REQUIRE (show.createCue (preshow, n, "memo", "Pre " + std::to_string (n)).ok);

        rain = show.createCue (listId, 3, "media", "Rain").id;
        REQUIRE (show.setAttribute ("/godot/cue/" + rain + "/file", "rain.wav").ok);
        lights = show.createCue (listId, 4, "memo", "Lights").id;
        REQUIRE (show.createCue (listId, 5, "memo", "After").ok);

        //  Half a second between GOs, a second for Doh!: the windows the delay must keep.
        REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0.5").ok);
        REQUIRE (show.setAttribute ("/godot/list/dohWindow", "1").ok);

        text = doc::CanonicalXml::write (show);
    }

    Machine main { text }, backup { text };

    /*  ONE SALT, as RD.8 will seat it; each machine's own randomness otherwise,
        the backup's a draw ahead. */
    backup.runIds.drawSeed();
    backup.runner.runNames().setSalt (main.runner.runNames().salt());

    pair::Stream stream { "S1" };
    stream.setLeading (true);
    main.engine.setAfterRecord ([&stream] (const LogRecord& record, const Command* command) { stream.keep (record, command); });

    unsigned seed = 7;
    SUBCASE ("one evening's jitter")    { seed = 7; }
    SUBCASE ("another evening's")       { seed = 2026; }

    JitteryWire wire { seed };
    stream.setSend (wire.send());

    pair::Receiver receiver;
    pair::Follower follower { [&backup] (Event event) { return backup.engine.submit (std::move (event)); } };
    receiver.setOnRecord ([&follower] (std::uint64_t, const LogRecord& record) { follower.record (record); });
    receiver.setOnBeat ([&follower] (std::int64_t mainTick, Clock::time_point at) { follower.beat (mainTick, at); });

    std::vector<std::vector<std::uint8_t>> passedOn;
    pair::FollowGate gate { backup.engine.commands(), [&passedOn] (std::vector<std::uint8_t> bytes)
                            {
                                passedOn.push_back (std::move (bytes));
                                return true;
                            } };
    backup.engine.setGate ([&gate] (Event& event) { return gate.take (event); });
    backup.engine.setAfterRecord ([&follower] (const LogRecord& record, const Command*) { follower.applied (record); });

    stream.received ("ws:127.0.0.1:50001", osc::Packet::message (pair::wire::hello,
                                                                 { s ("backup"), s ("backup"), osc::Value::int64 (0), s ("") }),
                     t0);

    //  THE OPERATOR'S EVENING, on the main's ticks; the backup is never told any of it.
    std::map<std::int64_t, std::vector<Event>> evening;
    const auto at = [&evening] (std::int64_t tick, std::string command, std::vector<osc::Value> args = {})
    {
        evening[tick].push_back ({ "cli", std::move (command), std::move (args) });
    };

    const auto standbyRow = cue::standbyAddressOf (listId);
    std::int64_t t = 60;
    at (t, "node.set", { s (standbyRow), s (thunder) });
    at (t += 5, "go");                                         // Thunder
    at (t += 24, "go");                                        // a tick inside the debounce: refused
    at (t += 1, "go");                                         // and at its edge: House
    at (t += 10, "go.doh");                                    // inside Doh's window: House taken back
    at (t += 3, "go.doh");                                     // inside its own debounce: refused
    at (t += 40, "go");                                        // House again
    at (t += 30, "go");                                        // the automatic sequence, its members the engine's
    at (t += 50, "go.doh");                                    // a second after: too late, refused
    at (t += 30, "go");                                        // Rain
    at (t += 1, "go");                                         // too soon
    at (t += 30, "run.stopAll");                               // Esc

    /*  A DRAG ACROSS THIRTY TICKS on a row of the show, with an engine record
        that writes nothing landing mid-drag on each machine at a moment of its
        own - the main's on the drag's eleventh tick, the backup's on its
        eighteenth - and an undo after it. */
    const auto preWait = "/godot/cue/" + lights + "/preWait";
    const auto dragFrom = t + 40;

    for (int n = 0; n < 30; ++n)
        at (dragFrom + n, "node.set", { s (preWait), osc::Value::float64 (0.01 * (n + 1)) });

    const auto mainArmedAt = dragFrom + 10;
    const auto backupArmedAtMainTick = dragFrom + 17;
    at (dragFrom + 35, "undo");
    const auto lastMainTick = dragFrom + 60;

    //  THE TWO CLOCKS: the backup's counter started 300 ticks later, 7 ms out of phase.
    const auto mainDue = [] (std::int64_t tick) { return t0 + 20ms * tick; };
    const auto backupDue = [] (std::int64_t local) { return t0 + 20ms * (local - 300) + 7ms; };

    std::map<std::int64_t, std::vector<RunLine>> mainRuns;
    std::int64_t mainTick = 0, localTick = 300, compared = 0;
    std::string differs;
    bool backupArmed = false;

    while (mainTick <= lastMainTick + 20)
    {
        if (mainDue (mainTick) <= backupDue (localTick))
        {
            if (const auto due = evening.find (mainTick); due != evening.end())
                for (const auto& event : due->second)
                    REQUIRE (main.engine.submit (event));

            if (mainTick == mainArmedAt)
                main.engine.submit (origin::engine, "audio.armed", { s ("RUN00000"), osc::Value::int32 (0) });

            main.tickOnce (mainTick);
            wire.sentAt = mainDue (mainTick) + 2ms;
            stream.afterTick (mainTick, 1.0);
            mainRuns[mainTick] = linesOf (main.runs);
            ++mainTick;
            continue;
        }

        const auto now = backupDue (localTick);
        wire.deliverUpTo (now, receiver);
        receiver.drain (now, 1.0);

        if (receiver.isLinked (now, 1.0) && ! follower.isFollowing())
        {
            follower.start();
            backup.engine.setGated (true);
        }

        follower.beforeTick (localTick, now, 0.0004);

        if (follower.delayFixed() && ! backupArmed && localTick == backupArmedAtMainTick + follower.offset())
        {
            backup.engine.submit (origin::engine, "audio.armed", { s ("RUN00000"), osc::Value::int32 (0) });
            backupArmed = true;
        }

        backup.tickOnce (localTick);

        if (follower.delayFixed() && differs.empty())
            if (const auto mainSide = mainRuns.find (localTick - follower.offset()); mainSide != mainRuns.end())
            {
                ++compared;

                if (! (linesOf (backup.runs) == mainSide->second))
                    differs = "local tick " + std::to_string (localTick) + " against the main's "
                            + std::to_string (mainSide->first) + ": " + std::to_string (backup.runs.all().size())
                            + " runs against " + std::to_string (mainSide->second.size());
            }

        ++localTick;
    }

    INFO ("offset " << follower.offset() << ", delay " << follower.delay() << ", spread " << follower.spread());
    REQUIRE (follower.delayFixed());
    CHECK (follower.delay() >= 1);
    CHECK (follower.delay() <= 2);
    CHECK (follower.late() == 0);
    CHECK (follower.waiting() == 0u);
    CHECK (backupArmed);

    //  The backup was never told anything by a client of its own, and passed nothing on.
    CHECK (passedOn.empty());

    //  ITS RUNS WERE THE MAIN'S, a delay later, on every tick.
    CHECK (differs == "");
    CHECK (compared > 300);
    CHECK (main.runs.all().size() > 5u);

    /*  IT REFUSED EXACTLY WHAT THE MAIN REFUSED: the operator's records, in
        order, with the same outcome, reason and arguments as applied - a GO
        naming the same runs, an undo the same step. */
    CHECK (follower.differences() == 0);
    CHECK (follower.differs() == "");

    const auto mainLog = LogFile::parse (main.engine.log().contents()).records;
    const auto backupLog = LogFile::parse (backup.engine.log().contents()).records;

    std::vector<LogRecord> operatorRecords, followed;

    for (const auto& record : mainLog)
        if (record.origin == "cli")
            operatorRecords.push_back (record);

    for (const auto& record : backupLog)
        if (record.origin == "main:cli")
            followed.push_back (record);

    REQUIRE (followed.size() == operatorRecords.size());

    std::multiset<std::string> refusals;

    for (std::size_t i = 0; i < followed.size(); ++i)
    {
        INFO ("record " << i << ": " << operatorRecords[i].toLine() << " / " << followed[i].toLine());
        CHECK (followed[i].kind == operatorRecords[i].kind);
        CHECK (followed[i].reason == operatorRecords[i].reason);
        CHECK (followed[i].command == operatorRecords[i].command);
        CHECK (followed[i].args == operatorRecords[i].args);
        CHECK (followed[i].tick == operatorRecords[i].tick + follower.offset());

        if (operatorRecords[i].kind == LogRecord::Kind::rejected)
            refusals.insert (operatorRecords[i].command + " " + operatorRecords[i].reason);
    }

    //  And there were refusals to agree on: a GO too soon, twice, and Doh! too soon and too late.
    CHECK (refusals == std::multiset<std::string> { "go too-soon", "go too-soon", "go.doh too-soon", "go.doh too-late" });

    //  ITS UNDO WAS THE MAIN'S: the whole drag one step, taken back on both, the same history left.
    CHECK (main.document.getAttribute (preWait) == std::optional<std::string> ("0"));
    CHECK (backup.document.getAttribute (preWait) == main.document.getAttribute (preWait));
    CHECK (backup.document.history (doc::UndoDomain::document).getUndoDescriptions()
           == main.document.history (doc::UndoDomain::document).getUndoDescriptions());
    CHECK (backup.document.history (doc::UndoDomain::document).getRedoDescriptions()
           == main.document.history (doc::UndoDomain::document).getRedoDescriptions());
}

//==============================================================================
TEST_CASE ("follow: what following costs a backup's tick - sixty-four of the main's records, and an idle tick")
{
    /*  WHAT A FOLLOWING BACKUP'S TICK GAINS: the main's records due this tick
        made into events and submitted through the gate - one acquire load and
        an origin's first letters each - and, as each is written, compared with
        the main's. Sixty-four in one tick, the busy case; and the tick with
        nothing due, every other one. The engine's own work on the records is
        the main's too and is not counted. The check is loose, for a runner
        busy with other suites; the figure is the measurement. */
    Engine engine;
    engine.commands().add (plain ("go"));
    engine.commands().add (plain ("node.set"));

    pair::FollowGate gate { engine.commands(), [] (std::vector<std::uint8_t>) { return true; } };
    engine.setGate ([&gate] (Event& event) { return gate.take (event); });
    engine.setGated (true);

    pair::Follower follower { [&engine] (Event event) { return engine.submit (std::move (event)); } };
    engine.setAfterRecord ([&follower] (const LogRecord& record, const Command*) { follower.applied (record); });

    follower.start();

    for (std::int64_t local = 100; local < 115; ++local)
    {
        follower.beat (local - 101, t0 + 20ms * (local - 101) + 2ms);
        follower.beforeTick (local, t0 + 20ms * (local - 100), 0.001);
    }

    REQUIRE (follower.delayFixed());

    std::vector<double> busy, compare, idle;
    std::int64_t mainTick = 20;

    for (int round = 0; round < 30; ++round, mainTick += 2)
    {
        for (int i = 0; i < 64; ++i)
            follower.record (i % 2 == 0 ? mainRecord (mainTick, "go", { s ("R8M2K4Q1"), s ("R8M2K4Q2") }, "udp:10.0.0.9:9000")
                                        : mainRecord (mainTick, "node.set", { s ("/godot/cue/B3N8R5TW/name"),
                                                                              s ("Walk-in, house to half") },
                                                      "ws:192.168.1.20:53211"));

        const auto slot = mainTick + follower.offset();
        const auto a = std::chrono::steady_clock::now();
        follower.beforeTick (slot, t0 + 20ms * (slot - 100), 0.001);
        const auto b = std::chrono::steady_clock::now();
        engine.processTick (slot);
        const auto c = std::chrono::steady_clock::now();
        follower.beforeTick (slot + 1, t0 + 20ms * (slot + 1 - 100), 0.001);
        const auto d = std::chrono::steady_clock::now();
        engine.processTick (slot + 1);

        busy.push_back (std::chrono::duration<double, std::micro> (b - a).count());
        compare.push_back (std::chrono::duration<double, std::micro> (c - b).count());
        idle.push_back (std::chrono::duration<double, std::micro> (d - c).count());
    }

    std::sort (busy.begin(), busy.end());
    std::sort (compare.begin(), compare.end());
    std::sort (idle.begin(), idle.end());

    MESSAGE ("64 of the main's records submitted: median " << busy[busy.size() / 2] << " us, best " << busy.front()
             << " us; the tick that applies and compares them (the engine's own work included): median "
             << compare[compare.size() / 2] << " us; an idle tick: median " << idle[idle.size() / 2] << " us");

    CHECK (follower.differences() == 0);
    CHECK (follower.late() == 0);
    CHECK (follower.waiting() == 0u);
    CHECK (busy[busy.size() / 2] < 5000.0);
}

//==============================================================================
/*  AN INCOMING CODE ON A BACKUP (namespace draft §60, TG.5; AGD, AIP): its
    own watcher's turn is ignored by the gate, and the main's goes in at its
    slot with the anchor's sample moved onto this machine's clock by the same
    offset as the record's tick - the backup's log holding its own sample, so
    the follower compares it equal to the main's and a replay of it, which has
    no follower, never moves it again. */
TEST_CASE ("follow: a main's code.heard goes in with its sample on this machine's clock - the backup's own ignored, compared equal, a replay never maps")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    std::string text;
    {
        doc::ShowDocument show;
        REQUIRE (! show.createList ("Main").id.empty());
        text = doc::CanonicalXml::write (show);
    }

    Machine backup { text };

    pair::Follower follower { [&backup] (Event event) { return backup.engine.submit (std::move (event)); } };
    backup.engine.setAfterRecord ([&follower] (const LogRecord& record, const Command*) { follower.applied (record); });
    follower.setSampleRate (48000);

    pair::FollowGate gate { backup.engine.commands(), [] (std::vector<std::uint8_t>) { return true; } };
    backup.engine.setGate ([&gate] (Event& event) { return gate.take (event); });
    backup.engine.setGated (true);

    const std::string source = "ltc:IN000001";
    const auto heardArgs = [&source] (std::int64_t frame, std::int64_t sample)
    {
        return std::vector<osc::Value> { s (source), s ("jumped"), s ("25"), osc::Value::int64 (frame),
                                         osc::Value::int64 (sample), osc::Value::float64 (1.0) };
    };

    //  THE OFFSET, fixed as the case above fixes it: 501, the backup's clock 500 ticks after the main's.
    const auto mainAt = [] (std::int64_t mainTick) { return t0 + 20ms * mainTick; };
    const auto dueAt = [] (std::int64_t local) { return t0 + 20ms * (local - 500) + 11ms; };

    follower.start();
    std::int64_t mainTick = 0;
    std::int64_t local = 500;

    const auto step = [&]
    {
        while (mainAt (mainTick) + 9ms <= dueAt (local))
        {
            follower.beat (mainTick, mainAt (mainTick) + (mainTick % 2 == 0 ? 3ms : 9ms));
            ++mainTick;
        }

        follower.beforeTick (local, dueAt (local), 0.0004);
        backup.tickOnce (local);
        ++local;
    };

    while (local < 520)
        step();

    REQUIRE (follower.delayFixed());
    REQUIRE (follower.offset() == 501);

    //  The backup's own watcher heard the code as well: taken by the gate, never applied.
    CHECK (backup.engine.submit (source, "code.heard", heardArgs (90'000, 123'456)));
    step();
    CHECK (gate.ignored() == 1);
    CHECK (backup.runner.codeMapOf (source) == nullptr);

    //  The main's turn of its tick 30, on its sample 28 900: applied at 531, 501 ticks of samples on.
    follower.record (mainRecord (30, "code.heard", heardArgs (90'000, 28'900), source));

    while (local < 540)
        step();

    const auto* map = backup.runner.codeMapOf (source);
    REQUIRE (map != nullptr);
    CHECK (map->state == timecode::CodeState::running);
    CHECK (map->frame == 90'000);
    CHECK (map->sample == 28'900 + 501 * 960);
    CHECK (follower.late() == 0);
    CHECK (follower.differences() == 0);
    CHECK (follower.differs().empty());

    //  In the backup's log: the main's origin behind `main:`, and this machine's sample.
    const auto log = LogFile::parse (backup.engine.log().contents());
    REQUIRE (log.errors.empty());

    const auto found = std::find_if (log.records.begin(), log.records.end(),
                                     [] (const LogRecord& record) { return record.command == "code.heard"; });
    REQUIRE (found != log.records.end());
    CHECK (found->kind == LogRecord::Kind::applied);
    CHECK (found->origin == "main:" + source);
    CHECK (found->tick == 531);
    REQUIRE (found->args.size() == 6u);
    CHECK (found->args[4].getInt64() == 28'900 + 501 * 960);

    //  A replay of the backup's log - no follower, no gate - reaches the same map.
    Machine replayed { text };
    const auto result = replay (replayed.engine, log);

    for (const auto& mismatch : result.mismatches)
        MESSAGE (mismatch);

    CHECK (result.ok);
    REQUIRE (replayed.runner.codeMapOf (source) != nullptr);
    CHECK (*replayed.runner.codeMapOf (source) == *map);
}

TEST_CASE ("follow: a main's trigger.heard goes in with its crossing's sample on this machine's clock, the backup's own ignored (§168, BRL)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    std::string text;
    {
        doc::ShowDocument show;
        REQUIRE (! show.createList ("Main").id.empty());
        text = doc::CanonicalXml::write (show);
    }

    Machine backup { text };

    pair::Follower follower { [&backup] (Event event) { return backup.engine.submit (std::move (event)); } };
    backup.engine.setAfterRecord ([&follower] (const LogRecord& record, const Command*) { follower.applied (record); });
    follower.setSampleRate (48000);

    pair::FollowGate gate { backup.engine.commands(), [] (std::vector<std::uint8_t>) { return true; } };
    backup.engine.setGate ([&gate] (Event& event) { return gate.take (event); });
    backup.engine.setGated (true);

    //  The offset fixed as the code.heard case fixes it: 501.
    const auto mainAt = [] (std::int64_t mainTick) { return t0 + 20ms * mainTick; };
    const auto dueAt = [] (std::int64_t local) { return t0 + 20ms * (local - 500) + 11ms; };

    follower.start();
    std::int64_t mainTick = 0;
    std::int64_t local = 500;

    const auto step = [&]
    {
        while (mainAt (mainTick) + 9ms <= dueAt (local))
        {
            follower.beat (mainTick, mainAt (mainTick) + (mainTick % 2 == 0 ? 3ms : 9ms));
            ++mainTick;
        }

        follower.beforeTick (local, dueAt (local), 0.0004);
        backup.tickOnce (local);
        ++local;
    };

    while (local < 520)
        step();

    REQUIRE (follower.delayFixed());
    REQUIRE (follower.offset() == 501);

    const std::string from = "sound:TR000001";

    //  The backup's own detector heard the clap too: taken by the gate, never applied.
    CHECK (backup.engine.submit (from, "trigger.heard", { s ("TR000001"), osc::Value::int64 (123'456) }));
    step();
    CHECK (gate.ignored() == 1);

    //  The main's press of its tick 30, its crossing on sample 28 900: in at 531, on this clock.
    follower.record (mainRecord (30, "trigger.heard", { s ("TR000001"), osc::Value::int64 (28'900) }, from));

    while (local < 540)
        step();

    const auto log = LogFile::parse (backup.engine.log().contents());
    REQUIRE (log.errors.empty());

    const auto found = std::find_if (log.records.begin(), log.records.end(),
                                     [] (const LogRecord& record) { return record.command == "trigger.heard"; });
    REQUIRE (found != log.records.end());
    CHECK (found->origin == "main:" + from);
    CHECK (found->tick == 531);
    REQUIRE (found->args.size() == 2u);
    CHECK (found->args[1].getInt64() == 28'900 + 501 * 960);
}

//==============================================================================
/*  A TIME GROUP ON A BACKUP (namespace draft §60, TG.7; AGD, AGE, AIP): the
    main fires a member when its code crosses the member's time; the backup,
    applying the main's GO and the main's `code.heard` - its sample moved onto
    the backup's clock - fires the same member, under the same name, from its
    own hook, on its own sample the same distance from the code's; its own
    watcher's turns are the gate's. Nothing the backup fired was streamed: the
    engine's own records are made on each machine. */
TEST_CASE ("follow: a backup applying its main's code.heard fires the same time group member under the same name, its own code's turns ignored")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    std::string text, listId, group, rain, source;

    {
        doc::ShowDocument show;
        listId = show.createList ("Main").id;
        const auto input = show.createInput (1);
        REQUIRE (input.ok);
        REQUIRE (show.setAttribute ("/godot/sync/ltcIn", input.id).ok);
        source = "ltc:" + input.id;

        REQUIRE (show.createCue (listId, 0, "memo", "Before").ok);
        group = show.createCue (listId, 1, "group", "On the code", {}, { { "mode", "time" } }).id;
        REQUIRE (! group.empty());
        rain = show.createCue (group, 0, "media", "Rain", {}, { { "at", "01:00:10:00" } }).id;
        REQUIRE (! rain.empty());
        REQUIRE (show.setAttribute ("/godot/cue/" + rain + "/file", "rain.wav").ok);
        REQUIRE (show.createCue (listId, 2, "memo", "After").ok);
        REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
        text = doc::CanonicalXml::write (show);
    }

    const auto heardArgs = [&source] (std::int64_t frame, std::int64_t sample)
    {
        return std::vector<osc::Value> { s (source), s ("jumped"), s ("25"), osc::Value::int64 (frame),
                                         osc::Value::int64 (sample), osc::Value::float64 (1.0) };
    };

    const auto f0 = 90'000;            // 01:00:00:00 at 25
    const auto start = 150 * 960 + 250 * 1920;

    const auto runOfRain = [&rain] (const cue::RunTable& runs) -> const cue::Run*
    {
        for (const auto& run : runs.all())
            if (run.cue == rain)
                return &run;

        return nullptr;
    };

    //  THE MAIN'S EVENING: a GO on the group at its tick 60, the code from its tick 150, its member fired.
    Machine main { text };

    for (std::int64_t tick = 1; tick < 800; ++tick)
    {
        if (tick == 59)
            REQUIRE (main.engine.submit ("cli", "node.set", { s (cue::standbyAddressOf (listId)), s (group) }));

        if (tick == 60)
            REQUIRE (main.engine.submit ("cli", "go"));

        if (tick == 150)
            REQUIRE (main.engine.submit (source, "code.heard", heardArgs (f0, 150 * 960)));

        main.tickOnce (tick);
    }

    const auto* mainRain = runOfRain (main.runs);
    REQUIRE (mainRain != nullptr);
    CHECK (mainRain->launchedAtSample == start);

    //  THE BACKUP: the same salt (RD.8 seats it), a follower, the gate.
    Machine backup { text };
    backup.runIds.drawSeed();
    backup.runner.runNames().setSalt (main.runner.runNames().salt());

    pair::Follower follower { [&backup] (Event event) { return backup.engine.submit (std::move (event)); } };
    backup.engine.setAfterRecord ([&follower] (const LogRecord& record, const Command*) { follower.applied (record); });
    follower.setSampleRate (48000);

    pair::FollowGate gate { backup.engine.commands(), [] (std::vector<std::uint8_t>) { return true; } };
    backup.engine.setGate ([&gate] (Event& event) { return gate.take (event); });
    backup.engine.setGated (true);

    const auto mainAt = [] (std::int64_t mainTick) { return t0 + 20ms * mainTick; };
    const auto dueAt = [] (std::int64_t local) { return t0 + 20ms * (local - 500) + 11ms; };

    follower.start();
    std::int64_t mainTick = 0;
    std::int64_t local = 500;

    const auto step = [&]
    {
        while (mainAt (mainTick) + 9ms <= dueAt (local))
        {
            follower.beat (mainTick, mainAt (mainTick) + (mainTick % 2 == 0 ? 3ms : 9ms));
            ++mainTick;
        }

        follower.beforeTick (local, dueAt (local), 0.0004);
        backup.tickOnce (local);
        ++local;
    };

    while (local < 520)
        step();

    REQUIRE (follower.delayFixed());
    REQUIRE (follower.offset() == 501);

    //  The main's operator and its code, as the stream brings them: the engine's own records stay home.
    for (const auto& record : LogFile::parse (main.engine.log().contents()).records)
        if (record.kind == LogRecord::Kind::applied && (record.origin == "cli" || record.origin == source))
            follower.record (record);

    /*  AND THE BACKUP'S OWN WATCHER heard the code too, a little differently:
        taken by the gate, never applied. */
    while (local < 501 + 200)
        step();

    CHECK (backup.engine.submit (source, "code.heard", heardArgs (f0 + 7, 200 * 960)));

    while (local < 501 + 800)
        step();

    CHECK (gate.ignored() == 1);
    CHECK (follower.late() == 0);
    CHECK (follower.differences() == 0);

    //  THE SAME MEMBER, UNDER THE SAME NAME, its launch the main's moved by the offset.
    const auto* backupRain = runOfRain (backup.runs);
    REQUIRE (backupRain != nullptr);
    CHECK (backupRain->id == mainRain->id);
    CHECK (backupRain->parent == mainRain->parent);
    CHECK (backupRain->launchedAtSample == start + 501 * 960);

    std::size_t runsOfRain = 0;

    for (const auto& run : backup.runs.all())
        if (run.cue == rain)
            ++runsOfRain;

    CHECK (runsOfRain == 1u);
}

//==============================================================================
/*  A LOCATE ON A BACKUP (namespace draft §60, TG.8; AIH, AIP): the main's code
    jumps into the middle of a member that chases, and the main's `code.heard`
    record seats it there, handing back the run it drew. The backup, applying
    that record - its sample moved onto the backup's clock - seats the same
    member under the same name, at the same second of its file, and nothing it
    applied differs from what the main applied. */
TEST_CASE ("follow: a main's code.heard that locates re-seats the backup's chasers under the main's names, at the main's offsets")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    std::string text, listId, group, rain, wind, source;

    {
        doc::ShowDocument show;
        listId = show.createList ("Main").id;
        const auto input = show.createInput (1);
        REQUIRE (input.ok);
        REQUIRE (show.setAttribute ("/godot/sync/ltcIn", input.id).ok);
        source = "ltc:" + input.id;

        REQUIRE (show.createCue (listId, 0, "memo", "Before").ok);
        group = show.createCue (listId, 1, "group", "On the code", {}, { { "mode", "time" } }).id;
        REQUIRE (! group.empty());
        rain = show.createCue (group, 0, "media", "Rain", {}, { { "at", "01:00:10:00" } }).id;
        wind = show.createCue (group, 1, "media", "Wind", {}, { { "at", "01:00:20:00" } }).id;
        REQUIRE (! rain.empty());
        REQUIRE (! wind.empty());
        REQUIRE (show.setAttribute ("/godot/cue/" + rain + "/file", "rain.wav").ok);
        REQUIRE (show.setAttribute ("/godot/cue/" + wind + "/file", "wind.wav").ok);
        REQUIRE (show.setAttribute ("/godot/cue/" + rain + "/chase", "jump").ok);
        REQUIRE (show.setAttribute ("/godot/cue/" + wind + "/chase", "jump").ok);
        REQUIRE (show.createCue (listId, 2, "memo", "After").ok);
        REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
        text = doc::CanonicalXml::write (show);
    }

    const std::map<std::string, double> lengths { { "rain.wav", 60.0 }, { "wind.wav", 60.0 } };

    const auto heardArgs = [&source] (std::int64_t frame, std::int64_t sample)
    {
        return std::vector<osc::Value> { s (source), s ("jumped"), s ("25"), osc::Value::int64 (frame),
                                         osc::Value::int64 (sample), osc::Value::float64 (1.0) };
    };

    const auto f0 = 90'000;            // 01:00:00:00 at 25

    const auto runOf = [] (const cue::RunTable& runs, const std::string& cueId) -> const cue::Run*
    {
        const cue::Run* found = nullptr;

        for (const auto& run : runs.all())
            if (run.cue == cueId && ! run.isFinished())
                found = &run;

        return found;
    };

    /*  THE MAIN'S EVENING: the group armed at its tick 60, the code from 150;
        at 600, a second before the rain's time, the code locates to
        01:00:30:00 - the middle of both, each seated there. */
    Machine main { text };
    main.runner.setMediaDurations (&lengths);

    for (std::int64_t tick = 1; tick < 800; ++tick)
    {
        if (tick == 59)
            REQUIRE (main.engine.submit ("cli", "node.set", { s (cue::standbyAddressOf (listId)), s (group) }));

        if (tick == 60)
            REQUIRE (main.engine.submit ("cli", "go"));

        if (tick == 150)
            REQUIRE (main.engine.submit (source, "code.heard", heardArgs (f0, 150 * 960)));

        if (tick == 600)
            REQUIRE (main.engine.submit (source, "code.heard", heardArgs (f0 + 750, 600 * 960)));

        main.tickOnce (tick);
    }

    const auto* mainWind = runOf (main.runs, wind);
    REQUIRE (mainWind != nullptr);
    CHECK (mainWind->startOffset == doctest::Approx (10.2));
    CHECK (mainWind->launchedAtSample == 600 * 960 + 10 * 960);

    //  THE BACKUP: the same salt, a follower, the gate.
    Machine backup { text };
    backup.runner.setMediaDurations (&lengths);
    backup.runIds.drawSeed();
    backup.runner.runNames().setSalt (main.runner.runNames().salt());

    pair::Follower follower { [&backup] (Event event) { return backup.engine.submit (std::move (event)); } };
    backup.engine.setAfterRecord ([&follower] (const LogRecord& record, const Command*) { follower.applied (record); });
    follower.setSampleRate (48000);

    pair::FollowGate gate { backup.engine.commands(), [] (std::vector<std::uint8_t>) { return true; } };
    backup.engine.setGate ([&gate] (Event& event) { return gate.take (event); });
    backup.engine.setGated (true);

    const auto mainAt = [] (std::int64_t mainTick) { return t0 + 20ms * mainTick; };
    const auto dueAt = [] (std::int64_t local) { return t0 + 20ms * (local - 500) + 11ms; };

    follower.start();
    std::int64_t mainTick = 0;
    std::int64_t local = 500;

    const auto step = [&]
    {
        while (mainAt (mainTick) + 9ms <= dueAt (local))
        {
            follower.beat (mainTick, mainAt (mainTick) + (mainTick % 2 == 0 ? 3ms : 9ms));
            ++mainTick;
        }

        follower.beforeTick (local, dueAt (local), 0.0004);
        backup.tickOnce (local);
        ++local;
    };

    while (local < 520)
        step();

    REQUIRE (follower.delayFixed());
    REQUIRE (follower.offset() == 501);

    //  The main's operator and its code, as the stream brings them: the engine's own records stay home.
    for (const auto& record : LogFile::parse (main.engine.log().contents()).records)
        if (record.kind == LogRecord::Kind::applied && (record.origin == "cli" || record.origin == source))
            follower.record (record);

    while (local < 501 + 800)
        step();

    CHECK (follower.late() == 0);
    CHECK (follower.differences() == 0);
    CHECK (follower.differs().empty());

    //  THE SAME MEMBER UNDER THE SAME NAME, at the same second of its file, the main's sample moved by the offset.
    const auto* backupWind = runOf (backup.runs, wind);
    REQUIRE (backupWind != nullptr);
    CHECK (backupWind->id == mainWind->id);
    CHECK (backupWind->parent == mainWind->parent);
    CHECK (backupWind->startOffset == doctest::Approx (mainWind->startOffset));
    CHECK (backupWind->launchedAtSample == mainWind->launchedAtSample + 501 * 960);

    //  And the main's locate record names it on both machines.
    const auto lastHeard = [] (Engine& engine)
    {
        LogRecord found;

        for (const auto& record : LogFile::parse (engine.log().contents()).records)
            if (record.command == "code.heard" && record.kind == LogRecord::Kind::applied)
                found = record;

        return found;
    };

    /*  Two runs drawn: the rain, loaded for its time a second away when the
        code jumped past it, let go and seated twenty seconds in; and the wind. */
    const auto* mainRain = runOf (main.runs, rain);
    const auto* backupRain = runOf (backup.runs, rain);
    REQUIRE (mainRain != nullptr);
    REQUIRE (backupRain != nullptr);
    CHECK (backupRain->id == mainRain->id);
    CHECK (mainRain->startOffset == doctest::Approx (20.2));
    CHECK (backupRain->startOffset == doctest::Approx (20.2));

    const auto mainLocate = lastHeard (main.engine);
    const auto backupLocate = lastHeard (backup.engine);
    REQUIRE (mainLocate.args.size() == 8u);
    REQUIRE (backupLocate.args.size() == 8u);
    CHECK (mainLocate.args[6].getString() == mainRain->id);
    CHECK (mainLocate.args[7].getString() == mainWind->id);
    CHECK (backupLocate.args[6].getString() == mainRain->id);
    CHECK (backupLocate.args[7].getString() == mainWind->id);

    std::size_t windRuns = 0;

    for (const auto& run : backup.runs.all())
        if (run.cue == wind)
            ++windRuns;

    CHECK (windRuns == 1u);
}

TEST_CASE ("peer link: a relay that arrives after a silence longer than the timeout is not played, before any late ping (audit 2026-12-26, B118)")
{
    pair::Stream stream { "S1" };
    stream.setLeading (true);
    std::vector<LogRecord> relayed;
    stream.setRelayed ([&relayed] (const LogRecord& record) { relayed.push_back (record); });

    const std::string origin = "ws:10.0.0.2:50001";
    const auto bytes = pair::relayOf (Event { "window", "go", {} }, 7);
    const auto relay = osc::decode (bytes.data(), bytes.size());
    REQUIRE (relay.ok);

    for (int n = 0; n < 10; ++n)
        stream.received (origin, osc::Packet::message (pair::wire::ping, { osc::Value::int64 (n * 100'000'000LL) }),
                         t0 + std::chrono::milliseconds (100 * n + 2));

    //  The GO was first in the queue as the link came back, eight seconds on.
    stream.received (origin, relay.packet, t0 + std::chrono::seconds (9));
    CHECK (relayed.empty());
    CHECK (stream.relaysLate() == 1);
}

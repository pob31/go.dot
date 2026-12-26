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
    What an agent may ask for (namespace draft §159: BNQ, BNT, BNV, BNX, BOC),
    against the commands as the engine registers them. That every registered
    command has a class is `wfg commands`'s own check, which ctest runs.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/Engine.h>
#include <wfg/engine/command/AgentRules.h>
#include <wfg/engine/command/CommandClass.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/SchemaTable.generated.h>
#include <wfg/engine/document/ShowDocument.h>

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace wfg;

namespace
{
    struct Rig
    {
        Rig()
        {
            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);
        }

        std::optional<AgentRefusal> ask (const std::string& name, std::vector<osc::Value> args = {},
                                         bool runOpen = false, bool locked = false)
        {
            /*  A command this rig does not register - Pause's, the audio
                side's - is asked about by its name alone, which is all the
                class table reads. */
            if (const auto* command = engine.commands().find (name))
                return agentRefusal (*command, args, runOpen, locked);

            Command bare;
            bare.name = name;
            return agentRefusal (bare, args, runOpen, locked);
        }

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds { doc::IdRegistry::withSeed (11) };
        cue::Runner runner { document, runs, runIds, focus };
    };

    osc::Value text (const std::string& s) { return osc::Value::string (s); }
}

TEST_CASE ("agent rules: every class has its word, and a name nobody classed has none")
{
    CHECK (commandClassWord (CommandClass::read) == "read");
    CHECK (commandClassWord (CommandClass::edit) == "edit");
    CHECK (commandClassWord (CommandClass::run) == "run");
    CHECK (commandClassWord (CommandClass::operator_) == "operator");
    CHECK (commandClassWord (CommandClass::machine) == "machine");
    CHECK (commandClassWord (CommandClass::engine) == "engine");

    CHECK (commandClassOf ("cue.create") == CommandClass::edit);
    CHECK (commandClassOf ("go") == CommandClass::run);
    CHECK (commandClassOf ("run.stopAll") == CommandClass::run);
    CHECK (commandClassOf ("undo") == CommandClass::operator_);
    CHECK (commandClassOf ("run.started") == CommandClass::engine);
    CHECK_FALSE (commandClassOf ("no.such.command").has_value());
}

TEST_CASE ("agent rules: reads and edits are an agent's, the show's values only")
{
    Rig rig;

    CHECK_FALSE (rig.ask ("noop").has_value());
    CHECK_FALSE (rig.ask ("cue.create", { text ("7K2QM9X4"), osc::Value::int32 (0), text ("memo") }).has_value());
    CHECK_FALSE (rig.ask ("agent.undo", { osc::Value::int32 (1) }).has_value());
    CHECK_FALSE (rig.ask ("node.set", { text ("/godot/cue/B3N8R5TW/name"), text ("x") }).has_value());

    const auto device = rig.ask ("node.set", { text ("/wfs/source/1/x"), osc::Value::float32 (1.0f) });
    REQUIRE (device.has_value());
    CHECK (device->code == "outside-show");

    const auto many = rig.ask ("node.setMany", { text ("/godot/cue/B3N8R5TW/name"), text ("x"),
                                                 text ("/console/fader/1"), osc::Value::float32 (0.5f) });
    REQUIRE (many.has_value());
    CHECK (many->code == "outside-show");

    // Never a sibling root that only starts like the show's.
    CHECK (rig.ask ("node.set", { text ("/godotx/a"), text ("x") }).has_value());
}

TEST_CASE ("agent rules: the show's lock is the operator's")
{
    Rig rig;

    for (const bool open : { false, true })
    {
        const auto refused = rig.ask ("node.set", { text ("/godot/document/locked"), osc::Value::boolean (false) },
                                      open);
        REQUIRE (refused.has_value());
        CHECK (refused->code == "lock");
    }

    const auto inMany = rig.ask ("node.setMany", { text ("/godot/cue/B3N8R5TW/name"), text ("x"),
                                                   text ("/godot/document/locked"), osc::Value::boolean (true) });
    REQUIRE (inMany.has_value());
    CHECK (inMany->code == "lock");
}

TEST_CASE ("agent rules: a locked show takes no change from an agent, not even one that is only heard (BXZ)")
{
    /*  The author, 2026-12-26: in a locked show no changes from an agent, for
        the latency of its answers. A hand still rides these under the lock. */
    Rig rig;

    for (const bool open : { false, true })
    {
        CAPTURE (open);

        for (const auto* address : { "/godot/cue/B3N8R5TW/name", "/godot/cue/B3N8R5TW/eqLowGain", "/godot/send/B3N8R5TW/level",
                                     "/godot/bus/B3N8R5TW/trim", "/godot/fx/B3N8R5TW/p3" })
        {
            CAPTURE (address);
            CHECK_FALSE (rig.ask ("node.set", { text (address), text ("1") }, open, false).has_value());

            const auto refused = rig.ask ("node.set", { text (address), text ("1") }, open, true);
            REQUIRE (refused.has_value());
            CHECK (refused->code == "locked");
        }

        const auto made = rig.ask ("cue.create", { text ("7K2QM9X4"), osc::Value::int32 (0), text ("memo") }, open, true);
        REQUIRE (made.has_value());
        CHECK (made->code == "locked");

        CHECK (rig.ask ("agent.undo", { osc::Value::int32 (1) }, open, true).has_value());
        CHECK_FALSE (rig.ask ("noop", {}, open, true).has_value());
        CHECK_FALSE (rig.ask ("cue.copyPart", {}, open, true).has_value());

        //  The lock itself is still refused as the lock.
        CHECK (rig.ask ("node.set", { text ("/godot/document/locked"), osc::Value::boolean (false) }, open, true)->code == "lock");
    }

    //  What is tonight's and is heard: refused with the switch open too.
    for (const auto* address : { "/godot/dca/B3N8R5TW/trim", "/godot/run/B3N8R5TW/trim", "/godot/text/score" })
    {
        CAPTURE (address);
        CHECK_FALSE (rig.ask ("node.set", { text (address), text ("0") }, true, false).has_value());

        const auto refused = rig.ask ("node.set", { text (address), text ("0") }, true, true);
        REQUIRE (refused.has_value());
        CHECK (refused->code == "locked");
    }

    for (const auto* recording : { "lane.record", "curve.ride", "curve.record" })
    {
        CAPTURE (recording);
        CHECK_FALSE (rig.ask (recording, {}, true, false).has_value());
        CHECK (rig.ask (recording, {}, true, true)->code == "locked");
    }

    //  And running the show stays the switch's: locked is how a show is run.
    for (const auto* running : { "go", "go.doh", "run.stopAll", "run.pauseAll", "standby.next", "cue.fire" })
    {
        CAPTURE (running);
        CHECK_FALSE (rig.ask (running, {}, true, true).has_value());
        CHECK (rig.ask (running, {}, false, true)->code == "run-shut");
    }

    CHECK_FALSE (rig.ask ("node.set", { text ("/godot/list/7K2QM9X4/standby"), text ("B3N8R5TW") }, true, true).has_value());

    //  Beside a change, it is a change.
    CHECK (rig.ask ("node.setMany", { text ("/godot/list/7K2QM9X4/standby"), text ("B3N8R5TW"),
                                      text ("/godot/cue/B3N8R5TW/name"), text ("x") }, true, true)->code == "locked");
}

TEST_CASE ("agent rules: this computer's own rows are never an agent's, alone or beside a show row")
{
    /*  Audit 2026-12-24: a `node.setMany` of one show row and the machine's
        was taken whole, because the question asked of it was the backup
        link's - is EVERY address this machine's - and one show row answers
        that no. */
    Rig rig;

    for (const bool open : { false, true })
    {
        CAPTURE (open);

        const auto alone = rig.ask ("node.set", { text ("/godot/audio/bufferSize"), osc::Value::int32 (256) }, open);
        REQUIRE (alone.has_value());
        CHECK (alone->code == "not-for-agents");

        const auto all = rig.ask ("node.setMany", { text ("/godot/audio/bufferSize"), osc::Value::int32 (256),
                                                    text ("/godot/audio/outputDevice"), text ("x") }, open);
        REQUIRE (all.has_value());
        CHECK (all->code == "not-for-agents");

        for (const bool machineFirst : { false, true })
        {
            CAPTURE (machineFirst);

            const std::vector<osc::Value> showRow { text ("/godot/cue/B3N8R5TW/name"), text ("x") };
            const std::vector<osc::Value> machineRow { text ("/godot/audio/outputDevice"), text ("x") };

            auto mixed = machineFirst ? machineRow : showRow;
            const auto& second = machineFirst ? showRow : machineRow;
            mixed.insert (mixed.end(), second.begin(), second.end());

            const auto refused = rig.ask ("node.setMany", mixed, open);
            REQUIRE (refused.has_value());
            CHECK (refused->code == "not-for-agents");
        }
    }

    //  And a set of show rows alone is still an agent's.
    CHECK_FALSE (rig.ask ("node.setMany", { text ("/godot/cue/B3N8R5TW/name"), text ("x"),
                                            text ("/godot/cue/B3N8R5TW/notes"), text ("y") }).has_value());
}

TEST_CASE ("agent rules: running the show, stops included, waits for the operator's switch")
{
    Rig rig;

    for (const auto* name : { "go", "run.stopAll", "run.killAll", "standby.next", "go.doh", "run.pauseAll" })
    {
        CAPTURE (name);
        const auto shut = rig.ask (name);
        REQUIRE (shut.has_value());
        CHECK (shut->code == "run-shut");
        CHECK (shut->sentence.find ("operator") != std::string::npos);

        CHECK_FALSE (rig.ask (name, {}, true).has_value());
    }
}

TEST_CASE ("agent rules: the operator's own, the machine's and the engine's are never an agent's")
{
    Rig rig;

    for (const auto* name : { "undo", "redo", "run.started", "run.ended", "audio.armed" })
    {
        CAPTURE (name);

        for (const bool open : { false, true })
        {
            const auto refused = rig.ask (name, {}, open);
            REQUIRE (refused.has_value());
            CHECK (refused->code == "not-for-agents");
        }
    }
}

TEST_CASE ("agent rules: a value that runs the show waits for the switch, as its command does")
{
    /*  Audit 2026-12-26: `standby.set`, `list.focus` and a DCA's trim were
        refused as commands and taken as `node.set`s of the same values. */
    Rig rig;

    for (const auto* address : { "/godot/list/7K2QM9X4/standby", "/godot/list/7K2QM9X4/finished",
                                 "/godot/list/7K2QM9X4/aim", "/godot/list/focus",
                                 "/godot/dca/7K2QM9X4/trim", "/godot/run/7K2QM9X4/trim",
                                 "/godot/bus/7K2QM9X4/laneRide", "/godot/surface/laneRide",
                                 "/godot/slot/7K2QM9X4/loopIn", "/godot/text/title" })
    {
        CAPTURE (address);

        const std::vector<osc::Value> one { text (address), text ("0") };
        const std::vector<osc::Value> beside { text ("/godot/cue/B3N8R5TW/name"), text ("x"),
                                               text (address), text ("0") };

        for (const auto& given : { std::pair { "node.set", one }, std::pair { "node.setMany", beside } })
        {
            const auto* name = given.first;
            const auto& args = given.second;
            CAPTURE (name);

            const auto shut = rig.ask (name, args);
            REQUIRE (shut.has_value());
            CHECK (shut->code == "run-shut");
            CHECK (shut->sentence.find (address) != std::string::npos);

            CHECK_FALSE (rig.ask (name, args, true).has_value());
        }
    }

    //  What the show keeps, how it is drawn and a mark on a cue stay an edit.
    for (const auto* address : { "/godot/cue/B3N8R5TW/level", "/godot/bus/7K2QM9X4/trim", "/godot/dca/7K2QM9X4/name",
                                 "/godot/list/7K2QM9X4/name", "/godot/list/goDebounce",
                                 "/godot/cue/B3N8R5TW/folded", "/godot/cue/B3N8R5TW/flagged" })
    {
        CAPTURE (address);
        CHECK_FALSE (rig.ask ("node.set", { text (address), text ("0") }).has_value());
    }
}

TEST_CASE ("agent rules: every writable value the show does not keep is behind the switch, or is named here")
{
    /*  SO THAT A ROW ADDED LATER IS DECIDED and not let through by silence:
        a row nobody named here fails, and the remedy is `runsTheShow` in
        AgentRules, or a line in `drawn` where it runs nothing. */
    Rig rig;

    const std::map<std::string, std::string> prefixOf {
        { "lists", "/godot/list/" }, { "list", "/godot/list/7K2QM9X4/" }, { "run", "/godot/run/7K2QM9X4/" },
        { "bus", "/godot/bus/7K2QM9X4/" }, { "rackChannel", "/godot/slot/7K2QM9X4/" },
        { "surfaces", "/godot/surface/" }, { "dca", "/godot/dca/7K2QM9X4/" } };

    const std::set<std::string> drawn { "list.persistentFolded", "group.folded", "group.headerFolded",
                                        "group.footerFolded", "cue.flagged" };

    int asked = 0;

    for (const auto& row : doc::generated::attributes)
    {
        if (row.access == doc::Access::read || row.persist == doc::Persist::show || row.scope == doc::Scope::machine)
            continue;

        const auto key = std::string (row.owner) + "." + std::string (row.name);
        CAPTURE (key);

        if (key == "document.locked" || drawn.count (key) > 0)
            continue;

        const auto prefix = prefixOf.find (std::string (row.owner));
        REQUIRE (prefix != prefixOf.end());

        const auto refused = rig.ask ("node.set", { text (prefix->second + std::string (row.name)), text ("0") });
        REQUIRE (refused.has_value());
        CHECK (refused->code == "run-shut");
        ++asked;
    }

    CHECK (asked > 30);
}

TEST_CASE ("agent rules: an address with a slash too many is refused, whatever it names")
{
    /*  Audit 2026-12-26: the document's reader passes over an empty part, so
        these name the lock and this computer's rows, and the rules, which
        read the text, knew neither. */
    Rig rig;

    for (const auto* address : { "/godot/document/locked/", "/godot/document//locked", "/godot//document/locked",
                                 "/godot/audio//bufferSize", "/godot/audio/bufferSize/", "/godot/list//focus",
                                 "/godot/list/7K2QM9X4/standby//", "/godot/dca//7K2QM9X4/trim",
                                 "/godot/cue/B3N8R5TW//name" })
        for (const bool open : { false, true })
        {
            CAPTURE (address);
            CAPTURE (open);

            CHECK (rig.ask ("node.set", { text (address), text ("0") }, open).has_value());
            CHECK (rig.ask ("node.setMany", { text ("/godot/cue/B3N8R5TW/name"), text ("x"),
                                              text (address), text ("0") }, open).has_value());
        }

    const auto plain = rig.ask ("node.set", { text ("/godot/cue/B3N8R5TW//name"), text ("x") });
    REQUIRE (plain.has_value());
    CHECK (plain->code == "bad-address");

    //  And before the root: never the show's to an agent.
    CHECK (rig.ask ("node.set", { text ("//godot/document/locked"), text ("false") }, true).has_value());
}

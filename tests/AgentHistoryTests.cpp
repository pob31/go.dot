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
    The agent's own history (namespace draft §159, BNR, BNY): what an agent did
    through the MCP server is kept apart from what people did. The operator's
    undo never takes it back; any one of its steps is taken back on its own,
    and refused `changed-since` when something it did has been changed since.

    Engine, document and the transaction hook wired as `serve` wires them, as
    UndoTests does: where the hook sends a write is the point.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/Engine.h>
#include <wfg/engine/command/Event.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

using namespace wfg;

namespace
{
    const std::string agent = "mcp:127.0.0.1:50123";
    const std::string person = origin::window;
    const std::string mainList = "7K2QM9X4";

    struct Rig
    {
        Rig()
        {
            engine.log().openInMemory ({});

            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);
            runner.setSamplesPerTick (960);

            engine.setBeforeApply ([this] (const Command& appliedCommand, const Event& submitted,
                                           const std::vector<osc::Value>& coerced, std::int64_t tickIndex)
                                   {
                                       document.beginTransaction (appliedCommand.name, tickIndex,
                                                                  submitted.origin, coerced);
                                   });
            engine.setAfterApply ([this] { document.endCommand(); });

            REQUIRE (apply (person, "list.create", { text ("Main"), text (mainList) }).applied == 1);
            document.clearHistory();
        }

        static osc::Value text (const std::string& s) { return osc::Value::string (s); }

        Engine::TickResult apply (const std::string& from, const std::string& command,
                                  std::vector<osc::Value> args = {})
        {
            REQUIRE (engine.submit (from, command, std::move (args)));
            return engine.processTick (++tick);
        }

        std::string makeCue (const std::string& from, int at, const std::string& name)
        {
            REQUIRE (apply (from, "cue.create", { text (mainList), osc::Value::int32 (at),
                                                  text ("memo"), text (name) }).applied == 1);
            return lastArg (4);
        }

        Engine::TickResult rename (const std::string& from, const std::string& id, const std::string& name)
        {
            return apply (from, "node.set", { text ("/godot/cue/" + id + "/name"), text (name) });
        }

        std::string lastArg (std::size_t index)
        {
            const auto parsed = LogFile::parse (engine.log().contents());
            REQUIRE (! parsed.records.empty());
            REQUIRE (parsed.records.back().args.size() > index);
            return parsed.records.back().args[index].getString();
        }

        LogRecord lastRecord()
        {
            const auto parsed = LogFile::parse (engine.log().contents());
            REQUIRE (! parsed.records.empty());
            return parsed.records.back();
        }

        std::string nameOf (const std::string& id)
        {
            return document.getAttribute ("/godot/cue/" + id + "/name").value_or ("");
        }

        std::uint64_t lastAgentStep()
        {
            const auto steps = document.agentSteps();
            REQUIRE (! steps.empty());
            return steps.back().number;
        }

        Engine::TickResult agentUndo (const std::string& from, std::uint64_t step)
        {
            return apply (from, "agent.undo", { osc::Value::int32 (static_cast<std::int32_t> (step)) });
        }

        bool sharedCanUndo() const { return document.history (doc::UndoDomain::document).canUndo(); }

        std::int64_t tick = 0;
        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds { doc::IdRegistry::withSeed (11) };
        cue::Runner runner { document, runs, runIds, focus };
    };
}

TEST_CASE ("agent history: an agent origin is told apart, here and through a main")
{
    CHECK (origin::isAgent ("mcp"));
    CHECK (origin::isAgent ("mcp:127.0.0.1:50123"));
    CHECK (origin::isAgent ("main:mcp:127.0.0.1:50123"));
    CHECK (origin::isAgent ("peer:mcp"));
    CHECK_FALSE (origin::isAgent ("mcpx"));
    CHECK_FALSE (origin::isAgent ("window"));
    CHECK_FALSE (origin::isAgent ("ws:127.0.0.1:5000"));
    CHECK_FALSE (origin::isAgent (""));
}

TEST_CASE ("agent history: an agent's edit goes on its own list and not on the shared history")
{
    Rig rig;

    const auto made = rig.makeCue (agent, 0, "Agent's");

    CHECK_FALSE (rig.sharedCanUndo());

    const auto steps = rig.document.agentSteps();
    REQUIRE (steps.size() == 1);
    CHECK (steps[0].number == 1);
    CHECK (steps[0].command == "cue.create");
    CHECK_FALSE (steps[0].undone);
    CHECK (rig.document.findById (made).isValid());
}

TEST_CASE ("agent history: the operator's undo never takes back the agent's work")
{
    Rig rig;

    const auto mine = rig.makeCue (person, 0, "Mine");
    const auto theirs = rig.makeCue (agent, 0, "Theirs");

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("cue.create"));
    CHECK_FALSE (rig.document.findById (mine).isValid());
    CHECK (rig.document.findById (theirs).isValid());
    CHECK_FALSE (rig.sharedCanUndo());
}

TEST_CASE ("agent history: any step is taken back on its own, by being what it made")
{
    Rig rig;

    const auto first = rig.makeCue (agent, 0, "First");
    const auto firstStep = rig.lastAgentStep();
    const auto second = rig.makeCue (agent, 1, "Second");
    const auto mine = rig.makeCue (person, 0, "Mine");

    // The older step, with a newer one of the agent's and one of mine standing.
    REQUIRE (rig.agentUndo (person, firstStep).applied == 1);
    CHECK_FALSE (rig.document.findById (first).isValid());
    CHECK (rig.document.findById (second).isValid());
    CHECK (rig.document.findById (mine).isValid());

    // Written on the way out: the step and the command it took back.
    CHECK (rig.lastArg (1) == "cue.create");

    const auto steps = rig.document.agentSteps();
    REQUIRE (steps.size() == 2);
    CHECK (steps[0].undone);
    CHECK_FALSE (steps[1].undone);

    // The operator's own history untouched by it: one step, mine.
    CHECK (rig.document.undo (doc::UndoDomain::document) == std::string ("cue.create"));
    CHECK_FALSE (rig.document.findById (mine).isValid());
    CHECK_FALSE (rig.sharedCanUndo());
}

TEST_CASE ("agent history: a value changed since refuses the step, and says what")
{
    Rig rig;

    const auto cue = rig.makeCue (person, 0, "House");
    REQUIRE (rig.rename (agent, cue, "Agent's name").applied == 1);
    const auto step = rig.lastAgentStep();

    REQUIRE (rig.rename (person, cue, "Mine again").applied == 1);

    CHECK (rig.agentUndo (agent, step).rejected == 1);
    const auto refused = rig.lastRecord();
    CHECK (refused.reason == "changed-since");
    CHECK (rig.engine.lastError().find ("name") != std::string::npos);
    CHECK (rig.nameOf (cue) == "Mine again");

    // Put back to what the agent wrote, and the step stands again.
    REQUIRE (rig.rename (person, cue, "Agent's name").applied == 1);
    REQUIRE (rig.agentUndo (agent, step).applied == 1);
    CHECK (rig.nameOf (cue) == "House");
}

TEST_CASE ("agent history: something the agent made and somebody since changed is not taken away")
{
    Rig rig;

    const auto made = rig.makeCue (agent, 0, "Agent's");
    const auto step = rig.lastAgentStep();

    REQUIRE (rig.rename (person, made, "Now mine").applied == 1);
    CHECK (rig.agentUndo (person, step).rejected == 1);
    CHECK (rig.lastRecord().reason == "changed-since");
    CHECK (rig.document.findById (made).isValid());

    // The agent's own later write counts as well: a step stands only while what it did stands.
    const auto other = rig.makeCue (agent, 1, "Other");
    const auto otherStep = rig.lastAgentStep();
    REQUIRE (rig.rename (agent, other, "Renamed by the agent").applied == 1);
    CHECK (rig.agentUndo (agent, otherStep).rejected == 1);

    // The rename itself is the step that can go.
    REQUIRE (rig.agentUndo (agent, rig.lastAgentStep()).applied == 1);
    CHECK (rig.nameOf (other) == "Other");
}

TEST_CASE ("agent history: a cue the agent deleted comes back, with its identifier kept")
{
    Rig rig;

    const auto cue = rig.makeCue (person, 0, "Keep me");
    REQUIRE (rig.apply (agent, "object.delete", { Rig::text (cue) }).applied == 1);
    CHECK_FALSE (rig.document.findById (cue).isValid());

    REQUIRE (rig.agentUndo (person, rig.lastAgentStep()).applied == 1);
    CHECK (rig.document.findById (cue).isValid());
    CHECK (rig.document.ids().isTaken (cue));
    CHECK (rig.nameOf (cue) == "Keep me");
}

TEST_CASE ("agent history: a step taken back, or never there, is nothing to undo")
{
    Rig rig;

    rig.makeCue (agent, 0, "Once");
    const auto step = rig.lastAgentStep();

    REQUIRE (rig.agentUndo (agent, step).applied == 1);
    CHECK (rig.agentUndo (agent, step).rejected == 1);
    CHECK (rig.lastRecord().reason == "nothing-to-undo");

    CHECK (rig.agentUndo (agent, 99).rejected == 1);
    CHECK (rig.lastRecord().reason == "nothing-to-undo");

    CHECK (rig.apply (agent, "agent.undo", { osc::Value::int32 (0) }).rejected == 1);
    CHECK (rig.lastRecord().reason == "bad-value");
}

TEST_CASE ("agent history: a command that wrote nothing is no step, and the numbers have no gaps")
{
    Rig rig;

    rig.makeCue (agent, 0, "One");
    REQUIRE (rig.agentUndo (agent, 1).applied == 1);         // writes on no history: no step
    CHECK (rig.apply (agent, "object.delete", { Rig::text ("ZZZZZZZZ") }).rejected == 1);
    rig.makeCue (agent, 0, "Two");

    const auto steps = rig.document.agentSteps();
    REQUIRE (steps.size() == 2);
    CHECK (steps[0].number == 1);
    CHECK (steps[1].number == 2);
}

TEST_CASE ("agent history: an agent's write between an operator's drag leaves the drag one step")
{
    Rig rig;

    const auto cue = rig.makeCue (person, 0, "Drag");
    const auto other = rig.makeCue (person, 1, "Other");
    rig.document.clearHistory();

    REQUIRE (rig.rename (person, cue, "D1").applied == 1);
    REQUIRE (rig.rename (agent, other, "Agent").applied == 1);
    REQUIRE (rig.rename (person, cue, "D2").applied == 1);

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.nameOf (cue) == "Drag");
    CHECK (rig.nameOf (other) == "Agent");
    CHECK_FALSE (rig.sharedCanUndo());
}

TEST_CASE ("agent history: the list keeps its last hundred, and a locked show refuses")
{
    Rig rig;

    const auto cue = rig.makeCue (person, 0, "Many");

    for (int n = 0; n < static_cast<int> (doc::ShowDocument::agentStepLimit) + 5; ++n)
        REQUIRE (rig.rename (agent, cue, "Name " + std::to_string (n)).applied == 1);

    const auto steps = rig.document.agentSteps();
    CHECK (steps.size() == doc::ShowDocument::agentStepLimit);
    CHECK (steps.front().number == 6);

    REQUIRE (rig.apply (person, "node.set", { Rig::text ("/godot/document/locked"),
                                              osc::Value::boolean (true) }).applied == 1);
    CHECK (rig.agentUndo (person, steps.back().number).rejected == 1);
    CHECK (rig.lastRecord().reason == "locked");
}

TEST_CASE ("agent history: clearing the history forgets the agent's steps too")
{
    Rig rig;

    rig.makeCue (agent, 0, "Gone from the list");
    REQUIRE_FALSE (rig.document.agentSteps().empty());

    rig.document.clearHistory();
    CHECK (rig.document.agentSteps().empty());
}

TEST_CASE ("agent history: a value the agent wrote after the operator stands when the operator undoes theirs (audit 2026-12-26, B109)")
{
    Rig rig;
    const auto cue = rig.makeCue (person, 0, "Mine");
    rig.rename (person, cue, "Mine again");
    rig.rename (agent, cue, "The agent's");

    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.nameOf (cue) == "The agent's");

    //  And the agent's own step is still its to take back.
    const auto steps = rig.document.agentSteps();
    REQUIRE_FALSE (steps.empty());
    CHECK_FALSE (steps.back().undone);

    //  One written over by the operator since is the operator's.
    rig.rename (person, cue, "Mine a third time");
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.nameOf (cue) == "The agent's");
}

TEST_CASE ("agent history: an undo or a redo of what the operator wrote over the agent's value is the operator's (audit 2026-12-27, document-1)")
{
    Rig rig;
    const auto cue = rig.makeCue (person, 0, "First");
    auto& document = rig.document;
    const auto undo = [&] { REQUIRE (document.undo (doc::UndoDomain::document).has_value()); return rig.nameOf (cue); };
    const auto redo = [&] { REQUIRE (document.redo (doc::UndoDomain::document).has_value()); return rig.nameOf (cue); };

    SUBCASE ("a redo gives the operator's value back")
    {
        rig.rename (agent, cue, "Agent's");
        rig.rename (person, cue, "Mine");
        CHECK (undo() == "Agent's");
        CHECK (redo() == "Mine");
        CHECK (undo() == "Agent's");
        CHECK (redo() == "Mine");
    }

    SUBCASE ("a value changed away and back: each step is one step")
    {
        rig.rename (agent, cue, "Off");
        rig.rename (person, cue, "On");
        rig.rename (person, "", "");                // a refusal in between, so the two are two steps
        for (int n = 0; n < 200; ++n)
            rig.engine.processTick (++rig.tick);
        rig.rename (person, cue, "Off");
        CHECK (undo() == "On");
        CHECK (undo() == "Off");
        CHECK (redo() == "On");
        CHECK (redo() == "Off");
    }

    SUBCASE ("and one from before the agent's still never takes it back, whichever way it is moved")
    {
        rig.rename (person, cue, "Mine");
        rig.rename (agent, cue, "Agent's");
        CHECK (undo() == "Agent's");
        CHECK (redo() == "Agent's");

        for (int n = 0; n < 200; ++n)
            rig.engine.processTick (++rig.tick);

        rig.rename (person, cue, "Over it");
        CHECK (undo() == "Agent's");
        CHECK (undo() == "Agent's");
        CHECK (redo() == "Agent's");
        CHECK (redo() == "Over it");
    }

    //  And the agent's own step can be taken back by itself, or says what has changed.
    CHECK_FALSE (document.agentSteps().empty());
}

TEST_CASE ("agent history: the step an undo or a redo moves is known though it moves no value, or began before the agent wrote (proofread 2026-12-28, 07-document 5)")
{
    Rig rig;
    const auto cue = rig.makeCue (person, 0, "First");
    const auto other = rig.makeCue (person, 1, "Other");
    auto& document = rig.document;
    const auto undo = [&] { REQUIRE (document.undo (doc::UndoDomain::document).has_value()); return rig.nameOf (cue); };
    const auto redo = [&] { REQUIRE (document.redo (doc::UndoDomain::document).has_value()); return rig.nameOf (cue); };

    //  Long enough for the next write to be a step of its own.
    const auto later = [&]
    {
        for (int n = 0; n < 200; ++n)
            rig.engine.processTick (++rig.tick);
    };

    SUBCASE ("a gesture that goes away and comes back to the agent's value")
    {
        rig.rename (person, cue, "Mine");
        rig.rename (agent, cue, "Agent's");
        later();
        rig.rename (person, cue, "Away");
        rig.rename (person, cue, "Agent's");

        CHECK (undo() == "Agent's");            // the gesture, which moves nothing
        CHECK (undo() == "Agent's");            // and the one from before the agent's
        CHECK (redo() == "Agent's");
        CHECK (redo() == "Agent's");
    }

    SUBCASE ("an agent's value that is what was there before the operator's")
    {
        rig.rename (person, cue, "Mine");
        rig.rename (agent, cue, "First");
        later();
        rig.rename (person, cue, "Over it");

        CHECK (undo() == "First");
        CHECK (undo() == "First");              // moves nothing: the agent wrote what it finds
        CHECK (redo() == "First");
        CHECK (redo() == "Over it");
    }

    SUBCASE ("two hands in one step, the second landing on what the agent has just written")
    {
        const auto hold = [&] (const std::string& id, const std::string& name)
        {
            const auto address = "/godot/cue/" + id + "/name";
            document.beginTransaction ("node.set", ++rig.tick, person, { Rig::text (address), Rig::text (name) }, true);
            REQUIRE (document.setAttribute (address, name).ok);
            document.endCommand();
        };

        later();
        hold (other, "One hand");
        rig.rename (agent, cue, "Agent's");
        hold (cue, "The other");

        CHECK (undo() == "Agent's");
        CHECK (rig.nameOf (other) == "Other");
        CHECK (redo() == "The other");
        CHECK (rig.nameOf (other) == "One hand");
        CHECK (undo() == "Agent's");
    }

    CHECK_FALSE (document.agentSteps().empty());
}

TEST_CASE ("agent history: an undo leaves a show that opens, whatever the agent wrote against what it unmakes (audit 2026-12-27, document-2)")
{
    Rig rig;
    auto& document = rig.document;
    const auto set = [&] (const std::string& from, const std::string& address, const std::string& value)
    {
        const auto done = rig.apply (from, "node.set", { Rig::text (address), Rig::text (value) });
        INFO (address << " = " << value << ": " << rig.engine.lastError());
        REQUIRE (done.applied == 1);
    };
    const auto opens = [&]
    {
        doc::ShowDocument again;
        const auto read = doc::CanonicalXml::read (doc::CanonicalXml::write (document), again);
        INFO ((read.problems.empty() ? std::string() : read.problems.front()));
        CHECK (read.ok);
    };

    SUBCASE ("an output's width, under the gains of a cue on it")
    {
        const auto bus = document.createBus ("direct", 2);
        REQUIRE (bus.ok);
        const auto sound = document.createCue (mainList, 0, "media", "Rain").id;
        const auto route = document.createRoute (sound, bus.id);
        REQUIRE (route.ok);
        document.clearHistory();
        opens();

        REQUIRE (rig.apply (person, "bus.width", { Rig::text (bus.id), osc::Value::int32 (3) }).applied == 1);
        set (agent, "/godot/route/" + route.id + "/gains", "1 1 1");
        opens();
        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        CHECK (document.getAttribute ("/godot/bus/" + bus.id + "/width") == "2");
        opens();
        REQUIRE (document.redo (doc::UndoDomain::document).has_value());
        CHECK (document.getAttribute ("/godot/bus/" + bus.id + "/width") == "3");
        opens();
    }

    SUBCASE ("an output the agent made wider, under the operator's gains: its step says what needs it, and stands")
    {
        const auto bus = document.createBus ("direct", 2);
        REQUIRE (bus.ok);
        const auto sound = document.createCue (mainList, 0, "media", "Rain").id;
        const auto route = document.createRoute (sound, bus.id);
        REQUIRE (route.ok);
        document.clearHistory();

        REQUIRE (rig.apply (agent, "bus.width", { Rig::text (bus.id), osc::Value::int32 (3) }).applied == 1);
        const auto step = rig.lastAgentStep();
        set (person, "/godot/route/" + route.id + "/gains", "1 1 1");
        const auto taken = document.undoAgentStep (step);
        CHECK_FALSE (taken.ok);
        CHECK (taken.reason == "changed-since");
        CHECK (document.getAttribute ("/godot/bus/" + bus.id + "/width") == "3");
        opens();

        //  With the gains gone, it can be.
        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        CHECK (document.undoAgentStep (step).ok);
        CHECK (document.getAttribute ("/godot/bus/" + bus.id + "/width") == "2");
        opens();
    }

    SUBCASE ("a device's root, over the input the agent has aimed below the new one")
    {
        const auto desk = document.createMount ("/wfs", "");
        REQUIRE (desk.ok);
        const auto slot = document.createSlot (desk.id, "/wfs/input/1");
        REQUIRE (slot.ok);
        document.clearHistory();
        opens();

        set (person, "/godot/mount/" + desk.id + "/prefix", "/wfs2");
        set (agent, "/godot/slot/" + slot.id + "/address", "/wfs2/input/5");
        opens();
        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        CHECK (document.getAttribute ("/godot/mount/" + desk.id + "/prefix") == "/wfs");
        opens();
    }

    SUBCASE ("and what the show opens with is put back as it was")
    {
        const auto cue = rig.makeCue (person, 0, "First");
        rig.rename (person, cue, "Mine");
        rig.rename (agent, cue, "Agent's");
        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        CHECK (rig.nameOf (cue) == "Agent's");
        opens();
    }
}

TEST_CASE ("agent history: what the agent made and then wrote on goes together when an undo leaves it nothing to stand on (proofread 2026-12-28, B9)")
{
    Rig rig;
    auto& document = rig.document;
    const auto set = [&] (const std::string& from, const std::string& address, const std::string& value)
    {
        const auto done = rig.apply (from, "node.set", { Rig::text (address), Rig::text (value) });
        INFO (address << " = " << value << ": " << rig.engine.lastError());
        REQUIRE (done.applied == 1);
    };
    const auto opens = [&]
    {
        doc::ShowDocument again;
        const auto read = doc::CanonicalXml::read (doc::CanonicalXml::write (document), again);
        INFO ((read.problems.empty() ? std::string() : read.problems.front()));
        CHECK (read.ok);
    };
    const auto standing = [&]
    {
        std::vector<bool> out;

        for (const auto& step : document.agentSteps())
            out.push_back (! step.undone);

        return out;
    };

    const auto desk = document.createMount ("/wfs", "");
    REQUIRE (desk.ok);
    const auto cue = document.createCue (mainList, 0, "memo", "Rain").id;
    const auto own = document.createSlot (desk.id, "/wfs/input/1");
    REQUIRE (own.ok);

    const auto makeInput = [&] (const std::string& address)
    {
        document.beginTransaction ("slot.create", rig.tick += 100, agent, {});
        const auto slot = document.createSlot (desk.id, address);
        document.endCommand();
        REQUIRE (slot.ok);
        return slot.id;
    };

    SUBCASE ("an input made, then aimed")
    {
        REQUIRE (document.remove (own.id).ok);
        document.clearHistory();
        set (person, "/godot/mount/" + desk.id + "/prefix", "/wfs2");
        const auto slot = makeInput ("/wfs2/input/5");
        set (agent, "/godot/slot/" + slot + "/address", "/wfs2/input/6");
        opens();

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        CHECK (document.getAttribute ("/godot/mount/" + desk.id + "/prefix") == "/wfs");
        opens();
        CHECK (standing() == std::vector<bool> { false, false });
    }

    SUBCASE ("a value of the operator's the agent wrote twice")
    {
        const auto bus = document.createBus ("direct", 2);
        REQUIRE (bus.ok);
        const auto route = document.createRoute (document.createCue (mainList, 1, "media", "Waves").id, bus.id);
        REQUIRE (route.ok);
        document.clearHistory();

        REQUIRE (rig.apply (person, "bus.width", { Rig::text (bus.id), osc::Value::int32 (3) }).applied == 1);
        set (agent, "/godot/route/" + route.id + "/gains", "1 1 1");
        set (agent, "/godot/route/" + route.id + "/gains", "1 0 1");
        opens();
        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        CHECK (document.getAttribute ("/godot/bus/" + bus.id + "/width") == "2");
        opens();
        CHECK (standing() == std::vector<bool> { false, false });
    }

    SUBCASE ("and the rest of the agent's work stands, before it, between and after, however much there is")
    {
        REQUIRE (document.remove (own.id).ok);
        document.clearHistory();
        set (person, "/godot/mount/" + desk.id + "/prefix", "/wfs2");
        set (agent, "/godot/cue/" + cue + "/name", "Wind");
        const auto slot = makeInput ("/wfs2/input/5");
        const auto made = rig.makeCue (agent, 1, "Thunder");
        set (agent, "/godot/slot/" + slot + "/address", "/wfs2/input/6");

        for (int n = 0; n < 30; ++n)
            set (agent, "/godot/cue/" + made + "/notes", "note " + std::to_string (n));

        opens();
        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        opens();

        auto expected = std::vector<bool> (34, true);
        expected[1] = expected[3] = false;
        CHECK (standing() == expected);
        CHECK (document.getAttribute ("/godot/cue/" + cue + "/name") == "Wind");
        CHECK (document.getAttribute ("/godot/cue/" + made + "/name") == "Thunder");
        CHECK (document.getAttribute ("/godot/cue/" + made + "/notes") == "note 29");

        //  And the last of those given back can still be taken back by hand: nobody has written since.
        CHECK (document.undoAgentStep (rig.lastAgentStep()).ok);
        CHECK (document.getAttribute ("/godot/cue/" + made + "/notes") == "note 28");
    }

    /*  WHAT IS OLDER THAN THE UNDONE STEP IS NOT TOUCHED (second reading,
        2026-12-28): the show opened with it, and what the operator put on it
        since is theirs. */
    const auto wide = [&]
    {
        const auto bus = document.createBus ("direct", 2);
        REQUIRE (bus.ok);
        const auto route = document.createRoute (document.createCue (mainList, 1, "media", "Waves").id, bus.id);
        REQUIRE (route.ok);
        return std::pair { bus.id, route.id };
    };

    SUBCASE ("an older step the operator's own work stands on stays where it is")
    {
        const auto [bus, route] = wide();
        REQUIRE (document.remove (own.id).ok);
        document.clearHistory();

        REQUIRE (rig.apply (agent, "bus.width", { Rig::text (bus), osc::Value::int32 (3) }).applied == 1);
        set (person, "/godot/route/" + route + "/gains", "1 1 1");
        set (person, "/godot/mount/" + desk.id + "/prefix", "/wfs2");
        const auto slot = makeInput ("/wfs2/input/5");
        set (agent, "/godot/cue/" + cue + "/name", "Wind");
        opens();

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        opens();
        CHECK (standing() == std::vector<bool> { true, false, true });
        CHECK (document.getAttribute ("/godot/bus/" + bus + "/width") == "3");
        CHECK_FALSE (document.findById (slot).isValid());
    }

    SUBCASE ("a group the agent made keeps the cue the operator has put in it")
    {
        REQUIRE (document.remove (own.id).ok);
        const auto second = document.createCue (mainList, 1, "memo", "Hail").id;
        document.clearHistory();

        REQUIRE (rig.apply (agent, "group.wrap", { Rig::text (cue + " " + second) }).applied == 1);
        const auto group = document.findById (cue).getParent()[juce::Identifier ("id")].toString().toStdString();
        REQUIRE (rig.apply (person, "cue.create", { Rig::text (group), osc::Value::int32 (0), Rig::text ("memo"), Rig::text ("Mine") }).applied == 1);
        const auto mine = rig.lastArg (4);
        set (person, "/godot/mount/" + desk.id + "/prefix", "/wfs2");
        makeInput ("/wfs2/input/5");
        set (agent, "/godot/cue/" + cue + "/name", "Wind");

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        opens();
        CHECK (standing() == std::vector<bool> { true, false, true });
        CHECK (document.findById (mine).getParent() == document.findById (group));
        CHECK (document.findById (cue).getParent() == document.findById (group));
    }

    SUBCASE ("a cue the agent dragged into a group since is there still")
    {
        REQUIRE (document.remove (own.id).ok);
        const auto group = document.createCue (mainList, 1, "group", "Act").id;
        document.clearHistory();

        set (person, "/godot/mount/" + desk.id + "/prefix", "/wfs2");
        makeInput ("/wfs2/input/5");
        REQUIRE (rig.apply (agent, "object.move", { Rig::text (cue), Rig::text (group), osc::Value::int32 (0) }).applied == 1);
        set (agent, "/godot/cue/" + cue + "/name", "Wind");

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        opens();
        CHECK (standing() == std::vector<bool> { false, true, true });
        CHECK (document.findById (cue).getParent() == document.findById (group));
        CHECK (document.getAttribute ("/godot/cue/" + cue + "/name") == "Wind");
    }

    SUBCASE ("several inputs, and a great deal besides")
    {
        REQUIRE (document.remove (own.id).ok);
        document.clearHistory();
        set (person, "/godot/mount/" + desk.id + "/prefix", "/wfs2");

        for (int n = 0; n < 8; ++n)
            makeInput ("/wfs2/input/" + std::to_string (n + 1));

        for (int n = 0; n < 20; ++n)
            set (agent, "/godot/cue/" + cue + "/notes", "note " + std::to_string (n));

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        opens();

        auto expected = std::vector<bool> (28, true);
        std::fill (expected.begin(), expected.begin() + 8, false);
        CHECK (standing() == expected);
    }

    SUBCASE ("a dozen of them, each made and named, and the rest of its work")
    {
        REQUIRE (document.remove (own.id).ok);
        document.clearHistory();
        set (person, "/godot/mount/" + desk.id + "/prefix", "/wfs2");

        for (int n = 0; n < 12; ++n)
        {
            const auto slot = makeInput ("/wfs2/input/" + std::to_string (n + 1));
            set (agent, "/godot/slot/" + slot + "/address", "/wfs2/other/" + std::to_string (n + 1));
        }

        for (int n = 0; n < 20; ++n)
            set (agent, "/godot/cue/" + cue + "/notes", "note " + std::to_string (n));

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        opens();
        CHECK (document.getAttribute ("/godot/cue/" + cue + "/notes") == "note 19");
    }

    /*  AND WHERE NOTHING OF THE AGENT'S CAN BE TAKEN BACK THAT WOULD MEND IT, the
        key does nothing and says why (second reading): what did it may be off the
        list, which holds a hundred. */
    SUBCASE ("an input whose step is off the list: nothing moves, and nothing of the agent's is lost")
    {
        REQUIRE (document.remove (own.id).ok);
        document.clearHistory();
        set (person, "/godot/mount/" + desk.id + "/prefix", "/wfs2");
        makeInput ("/wfs2/input/5");

        for (int n = 0; n < 101; ++n)
            set (agent, "/godot/cue/" + cue + "/notes", "note " + std::to_string (n));

        const auto before = doc::CanonicalXml::write (document);
        const auto stood = standing();
        const auto refused = rig.apply (person, "undo");
        CHECK (refused.applied == 0);
        CHECK (rig.lastRecord().reason == "changed-since");
        CHECK (doc::CanonicalXml::write (document) == before);
        CHECK (standing() == stood);
        opens();

        //  The show is still there to be worked on, and what is done after is undone as ever.
        set (person, "/godot/cue/" + cue + "/name", "Sleet");
        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        CHECK (document.getAttribute ("/godot/cue/" + cue + "/name") == "Rain");
    }

    SUBCASE ("what the operator built on a step that has been taken back by hand does not come back without it")
    {
        const auto [bus, route] = wide();
        document.clearHistory();
        REQUIRE (rig.apply (agent, "bus.width", { Rig::text (bus), osc::Value::int32 (3) }).applied == 1);
        const auto widened = rig.lastAgentStep();
        set (person, "/godot/route/" + route + "/gains", "1 1 1");
        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        REQUIRE (document.undoAgentStep (widened).ok);

        const auto before = doc::CanonicalXml::write (document);
        CHECK_FALSE (document.redo (doc::UndoDomain::document).has_value());
        CHECK_FALSE (document.historyRefusal().empty());
        CHECK (doc::CanonicalXml::write (document) == before);
        opens();

        //  And comes back once there is what it stands on.
        REQUIRE (document.resizeBus (bus, 3).ok);
    }

    SUBCASE ("an input the operator deleted comes back to a root the agent has moved since: the root goes back")
    {
        document.clearHistory();
        REQUIRE (rig.apply (person, "object.delete", { Rig::text (own.id) }).applied == 1);
        const auto second = document.createSlot (desk.id, "/wfs/input/2");
        REQUIRE (second.ok);
        set (agent, "/godot/mount/" + desk.id + "/prefix", "/wfs2");
        opens();

        while (document.undo (doc::UndoDomain::document).has_value())
            opens();

        CHECK (document.findById (own.id).isValid());
        CHECK (document.getAttribute ("/godot/mount/" + desk.id + "/prefix") == "/wfs");
        CHECK (standing() == std::vector<bool> { false });
    }

    SUBCASE ("a cue dragged out of a group the agent has deleted since goes back into the group, and both are there")
    {
        const auto group = document.createCue (mainList, 1, "group", "Act").id;
        const auto inner = document.createCue (group, 0, "memo", "Inside").id;
        document.clearHistory();
        REQUIRE (rig.apply (person, "object.move", { Rig::text (inner), Rig::text (mainList), osc::Value::int32 (0) }).applied == 1);
        REQUIRE (rig.apply (agent, "object.delete", { Rig::text (group) }).applied == 1);

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        REQUIRE (document.findById (inner).isValid());
        CHECK (document.findById (inner).getParent() == document.findById (group));
        CHECK (standing() == std::vector<bool> { false });
    }

    SUBCASE ("a cue deleted from a group the agent has deleted since comes back in its group")
    {
        const auto group = document.createCue (mainList, 1, "group", "Act").id;
        const auto inner = document.createCue (group, 0, "memo", "Inside").id;
        document.clearHistory();
        REQUIRE (rig.apply (person, "object.delete", { Rig::text (inner) }).applied == 1);
        REQUIRE (rig.apply (agent, "object.delete", { Rig::text (group) }).applied == 1);

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        REQUIRE (document.findById (inner).isValid());
        CHECK (document.findById (inner).getParent() == document.findById (group));
        CHECK (standing() == std::vector<bool> { false });
    }

    SUBCASE ("a group the agent has put into the one that came out of it: neither is lost")
    {
        const auto outer = document.createCue (mainList, 1, "group", "Act").id;
        const auto inner = document.createCue (outer, 0, "group", "Scene").id;
        document.clearHistory();
        REQUIRE (rig.apply (person, "object.move", { Rig::text (inner), Rig::text (mainList), osc::Value::int32 (0) }).applied == 1);
        REQUIRE (rig.apply (agent, "object.move", { Rig::text (outer), Rig::text (inner), osc::Value::int32 (0) }).applied == 1);

        const auto before = doc::CanonicalXml::write (document);
        CHECK_FALSE (document.undo (doc::UndoDomain::document).has_value());
        CHECK_FALSE (document.historyRefusal().empty());
        CHECK (doc::CanonicalXml::write (document) == before);
        CHECK (standing() == std::vector<bool> { true });
    }

    SUBCASE ("what it did later to what one of the steps involved had made is there still")
    {
        const auto [bus, route] = wide();
        document.clearHistory();
        const auto waves = document.findById (route).getParent()[juce::Identifier ("id")].toString().toStdString();

        REQUIRE (rig.apply (person, "bus.width", { Rig::text (bus), osc::Value::int32 (3) }).applied == 1);
        set (agent, "/godot/route/" + route + "/gains", "1 1 1");
        REQUIRE (rig.apply (agent, "group.wrap", { Rig::text (waves) }).applied == 1);
        const auto group = document.findById (waves).getParent()[juce::Identifier ("id")].toString().toStdString();
        set (agent, "/godot/cue/" + group + "/name", "Storm");
        REQUIRE (rig.apply (agent, "cue.create", { Rig::text (group), osc::Value::int32 (0), Rig::text ("memo"), Rig::text ("Thunder") }).applied == 1);
        const auto thunder = rig.lastArg (4);
        opens();

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        opens();
        CHECK (standing() == std::vector<bool> { false, true, true, true });
        CHECK (document.getAttribute ("/godot/cue/" + group + "/name") == "Storm");
        CHECK (document.findById (thunder).getParent() == document.findById (group));
        CHECK (document.findById (waves).getParent() == document.findById (group));
    }

    SUBCASE ("a step refused once keeps what the operator has done since in sight")
    {
        document.clearHistory();
        REQUIRE (rig.apply (agent, "bus.create", { Rig::text ("direct"), osc::Value::int32 (2), osc::Value::int32 (-1) }).applied == 1);
        const auto making = rig.lastAgentStep();
        juce::ValueTree bus;

        for (const auto& child : document.root().getChildWithName ("Audio"))
            if (child.hasType ("Bus"))
                bus = child;

        REQUIRE (bus.isValid());
        const auto id = bus[juce::Identifier ("id")].toString().toStdString();
        REQUIRE (rig.apply (agent, "bus.width", { Rig::text (id), osc::Value::int32 (3) }).applied == 1);
        const auto widening = rig.lastAgentStep();

        set (person, "/godot/bus/" + id + "/name", "Main hall");
        const auto route = document.createRoute (document.createCue (mainList, 1, "media", "Waves").id, id);
        REQUIRE (route.ok);
        REQUIRE (document.setAttribute ("/godot/route/" + route.id + "/gains", "1 1 1").ok);
        CHECK_FALSE (document.undoAgentStep (widening).ok);     // the gains need it
        REQUIRE (document.remove (route.id).ok);
        CHECK (document.undoAgentStep (widening).ok);
        CHECK_FALSE (document.undoAgentStep (making).ok);
        CHECK (document.getAttribute ("/godot/bus/" + id + "/name") == "Main hall");
    }

    SUBCASE ("taken back by hand, newest first: what the step after it wrote is nobody's change")
    {
        document.clearHistory();
        const auto made = rig.makeCue (agent, 1, "Thunder");
        const auto making = rig.lastAgentStep();
        set (agent, "/godot/cue/" + made + "/name", "Lightning");
        CHECK_FALSE (document.undoAgentStep (making).ok);
        CHECK (document.undoAgentStep (rig.lastAgentStep()).ok);
        CHECK (document.undoAgentStep (making).ok);
        CHECK_FALSE (document.findById (made).isValid());

        //  A person's is still a change.
        const auto other = rig.makeCue (agent, 1, "Fog");
        const auto makingIt = rig.lastAgentStep();
        set (agent, "/godot/cue/" + other + "/name", "Mist");
        const auto naming = rig.lastAgentStep();
        set (person, "/godot/cue/" + other + "/notes", "slowly");
        CHECK (document.undoAgentStep (naming).ok);
        CHECK (document.undoAgentStep (makingIt).reason == "changed-since");
    }

    SUBCASE ("a cue taken out of a group that is gone since does not go back into nothing")
    {
        const auto group = document.createCue (mainList, 1, "group", "Act").id;
        const auto inner = document.createCue (group, 0, "memo", "Inside").id;
        document.clearHistory();
        REQUIRE (rig.apply (agent, "object.move", { Rig::text (inner), Rig::text (mainList), osc::Value::int32 (0) }).applied == 1);
        const auto step = rig.lastAgentStep();
        REQUIRE (document.remove (group).ok);

        const auto taken = document.undoAgentStep (step);
        CHECK_FALSE (taken.ok);
        CHECK (taken.reason == "changed-since");
        CHECK (document.findById (inner).isValid());
    }
}

TEST_CASE ("agent history: a slice made again under the name of one waiting in the other history, and brought back beside it, is two slices and a show that opens (audits 2026-12-26, B103, and 2026-12-27, document-7)")
{
    Rig rig;
    auto& document = rig.document;
    const auto opens = [&]
    {
        doc::ShowDocument again;
        const auto read = doc::CanonicalXml::read (doc::CanonicalXml::write (document), again);
        INFO ((read.problems.empty() ? std::string() : read.problems.front()));
        CHECK (read.ok);
    };
    const auto set = [&] (const std::string& from, const std::string& address, const std::string& value)
    {
        REQUIRE (rig.apply (from, "node.set", { Rig::text (address), Rig::text (value) }).applied == 1);
    };
    const auto split = [&] (const std::string& from, const std::string& cue, double at)
    {
        document.beginTransaction ("section.split", rig.tick += 100, from, {});
        REQUIRE (document.splitSection (cue, at, 30.0, {}).ok);
        document.endCommand();
    };

    const auto sound = document.createCue (mainList, 0, "media", "Rain").id;
    REQUIRE (document.setAttribute ("/godot/cue/" + sound + "/file", "rain.wav").ok);

    SUBCASE ("the operator cuts, the agent clears, the operator cuts again, and the agent's step is taken back")
    {
        document.clearHistory();
        split (person, sound, 10.0);
        document.beginTransaction ("section.clear", rig.tick += 100, agent, {});
        REQUIRE (document.clearSections (sound).ok);
        document.endCommand();
        const auto step = rig.lastAgentStep();
        split (person, sound, 12.0);
        const auto before = document.sectionsOf (document.findById (sound)).size();
        rig.agentUndo (person, step);
        CHECK (document.sectionsOf (document.findById (sound)).size() > before);
        opens();
    }

    SUBCASE ("a sound locked to a movie: unlocked, its slice deleted, locked again by the agent, and undone")
    {
        const auto movie = document.createCue (mainList, 1, "video", "Clip").id;
        REQUIRE (document.setAttribute ("/godot/cue/" + movie + "/source", "movie").ok);
        REQUIRE (document.createRange (movie, 1.0, 3.0).ok);
        REQUIRE (document.setAttribute ("/godot/cue/" + sound + "/lockedTo", movie).ok);
        document.clearHistory();

        set (person, "/godot/cue/" + sound + "/lockedTo", "");
        const auto slice = document.findById (sound).getChildWithName ("Range")["id"].toString().toStdString();
        REQUIRE_FALSE (slice.empty());
        REQUIRE (rig.apply (person, "object.delete", { Rig::text (slice) }).applied == 1);
        set (agent, "/godot/cue/" + sound + "/lockedTo", movie);
        opens();

        REQUIRE (document.undo (doc::UndoDomain::document).has_value());
        opens();
        REQUIRE (document.redo (doc::UndoDomain::document).has_value());
        opens();
    }
}

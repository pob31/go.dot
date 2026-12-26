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
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>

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

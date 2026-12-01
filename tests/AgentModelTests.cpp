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
    An agent on the show as the window reads it (namespace draft §159, MCP.6):
    the server's state, the run switch, the agent's steps and the last refusal
    to take one back - and the warning while an agent may run the show.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/client/model/Agent.h>
#include <wfg/client/model/Problems.h>

#include <map>

using namespace wfg;
using namespace wfg::client;

namespace
{
    tree::TreeSnapshot snapshotOf (std::map<std::string, osc::Value> rows)
    {
        std::vector<tree::Node> nodes;

        for (auto& [address, value] : rows)
        {
            tree::Node node;
            node.address = address;
            node.kind = tree::Kind::state;
            node.values = { std::move (value) };
            nodes.push_back (std::move (node));
        }

        return tree::TreeSnapshot (0, nullptr, nullptr, std::move (nodes));
    }
}

TEST_CASE ("agent model: the steps read newest first, the taken back marked")
{
    const auto steps = model::parseAgentSteps ("12:cue.create 11:node.set:undone 3:object.delete junk :x");

    REQUIRE (steps.size() == 3);
    CHECK (steps[0].number == 12);
    CHECK (steps[0].command == "cue.create");
    CHECK_FALSE (steps[0].undone);
    CHECK (steps[1].command == "node.set");
    CHECK (steps[1].undone);
    CHECK (model::describeAgentStep (steps[1]).find ("taken back") != std::string::npos);
    CHECK (model::parseAgentSteps ("").empty());
}

TEST_CASE ("agent model: off, listening with an address to give, or a port taken")
{
    auto reading = model::readAgent (snapshotOf ({}));
    CHECK (reading.server == "off");
    CHECK_FALSE (reading.listening());
    CHECK (reading.address().empty());

    reading = model::readAgent (snapshotOf ({
        { "/godot/engine/agent", osc::Value::string ("listening 127.0.0.1:7410") },
        { "/godot/engine/agentRun", osc::Value::boolean (true) },
        { "/godot/document/agentSteps", osc::Value::string ("2:cue.create 1:list.create") } }));
    CHECK (reading.listening());
    CHECK (reading.address() == "http://127.0.0.1:7410/mcp");
    CHECK (reading.state().find ("http://127.0.0.1:7410/mcp") != std::string::npos);
    CHECK (reading.runAllowed);
    CHECK (reading.steps.size() == 2);

    reading = model::readAgent (snapshotOf ({ { "/godot/engine/agent", osc::Value::string ("port 7410 is taken") } }));
    CHECK_FALSE (reading.listening());
    CHECK (reading.state().find ("taken") != std::string::npos);
}

TEST_CASE ("agent model: a step that could not be taken back says why")
{
    const auto reading = model::readAgent (snapshotOf ({
        { "/godot/engine/lastError",
          osc::Value::string ("120 44 window changed-since agent.undo cue B3N8R5TW name was changed since") } }));
    CHECK (reading.lastRefusal == "changed-since: cue B3N8R5TW name was changed since");

    const auto other = model::readAgent (snapshotOf ({
        { "/godot/engine/lastError", osc::Value::string ("120 44 window unknown-id object.delete") } }));
    CHECK (other.lastRefusal.empty());
}

TEST_CASE ("agent model: the switches and a step taken back are the commands they name")
{
    CHECK (gesture::allowAgent (true).command == "agent.allow");
    CHECK (gesture::allowAgent (true).args[0].getBool());
    CHECK (gesture::allowAgentRun (false).command == "agent.allowRun");
    CHECK (gesture::undoAgentStep (7).command == "agent.undo");
    CHECK (gesture::undoAgentStep (7).args[0].getInt32() == 7);
    CHECK (gesture::undoAgentStep (7).origin == origin::window);
}

TEST_CASE ("agent model: while an agent may run the show, the window warns of it, pointing at its page")
{
    const model::ObjectIndex index;

    const auto none = model::machineProblems (snapshotOf ({}), index);
    CHECK (std::none_of (none.begin(), none.end(), [] (const model::Problem& p) { return p.key == "agentRun"; }));

    const auto open = model::machineProblems (snapshotOf ({ { "/godot/engine/agentRun", osc::Value::boolean (true) } }),
                                              index);
    const auto found = std::find_if (open.begin(), open.end(), [] (const model::Problem& p) { return p.key == "agentRun"; });
    REQUIRE (found != open.end());
    CHECK (found->page == "AI Agent");
    CHECK (found->sentence.find ("run the show") != std::string::npos);
}

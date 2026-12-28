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
#include <wfg/client/model/AgentKnowledge.h>
#include <wfg/client/model/SettingsPages.h>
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

TEST_CASE ("agent model: the window's map names every page of Show settings with what it is for")
{
    const auto map = model::windowMap();

    for (const auto& page : model::settingsPages::pageTable)
    {
        INFO (page.name);
        CHECK (map.find (page.name) != std::string::npos);

        if (page.what != nullptr)
            CHECK (map.find (page.what) != std::string::npos);
    }

    for (const auto* part : { "## The menus", "## The keys", "Show settings...", "Space", "F9" })
        CHECK (map.find (part) != std::string::npos);
}

TEST_CASE ("agent model: the tester's guides are built in, whole, in both languages")
{
    const auto pages = model::agentPages();
    REQUIRE (pages.size() == 3);
    CHECK (pages[0].uri == "godot://guide/window");
    CHECK (pages[1].uri == "godot://guide/try-it-out");
    CHECK (pages[1].body.rfind ("# Go.dot", 0) == 0);
    CHECK (pages[1].body.find ("## Sending feedback") != std::string::npos);
    CHECK (pages[2].uri == "godot://guide/try-it-out-fr");
    CHECK (pages[2].body.find ("## Faire un retour") != std::string::npos);
}

TEST_CASE ("agent model: a missing file and a page's problem, each said with where it is put right")
{
    auto snapshot = snapshotOf ({
        { "/godot/engine/agentRun", osc::Value::boolean (true) },
        { "/godot/cue/B3N8R5TW/missing", osc::Value::boolean (true) },
        { "/godot/cue/B3N8R5TW/file", osc::Value::string ("rain.wav") },
        { "/godot/cue/B3N8R5TW/name", osc::Value::string ("Rain") },
        { "/godot/cue/B3N8R5TW/number", osc::Value::string ("12") } });

    const auto problems = model::agentProblems (snapshot);

    const auto run = std::find_if (problems.begin(), problems.end(),
                                   [] (const ShowProblem& p) { return p.word == "agent may run"; });
    REQUIRE (run != problems.end());
    CHECK (run->where == "Show settings > AI Agent");

    const auto missing = std::find_if (problems.begin(), problems.end(),
                                       [] (const ShowProblem& p) { return p.word == "missing file"; });
    REQUIRE (missing != problems.end());
    CHECK (missing->cues == std::vector<std::string> { "B3N8R5TW" });
    CHECK (missing->sentence.find ("Cue 12 \"Rain\" plays rain.wav") != std::string::npos);
    CHECK (missing->where.find ("Find missing files") != std::string::npos);
}

TEST_CASE ("agent model: what a cue's own row is marked for is a problem godot_check lists, in any list, once (proofread 2026-12-28, 07-document 8)")
{
    const auto s = [] (const char* v) { return osc::Value::string (v); };
    auto snapshot = snapshotOf ({
        { "/godot/document/warnings", s ("/Show/.../Osc[OSC1]: it waits to be verified at /desk/scene, and no device of this show has that address\n"
                                         "/Show/.../Osc[OSC2]: it waits to be verified at /desk/other, and no device of this show has that address") },
        { "/godot/cue/OSC1/kind", s ("osc") }, { "/godot/cue/OSC1/address", s ("/desk/scene") },
        { "/godot/cue/OSC1/number", s ("7") }, { "/godot/cue/OSC1/name", s ("Scene change") },
        { "/godot/cue/OSC2/kind", s ("osc") }, { "/godot/cue/OSC2/address", s ("/desk/other") },
        { "/godot/cue/OSC2/enabled", osc::Value::boolean (false) },
        { "/godot/cue/SND1/kind", s ("media") }, { "/godot/cue/SND1/fx", s ("FX1") },
        { "/godot/fx/FX1/plugin", s ("PL1") }, { "/godot/fx/FX1/name", s ("Ducker") }, { "/godot/fx/FX1/key", s ("GONE0001") },
        { "/godot/cue/SND2/kind", s ("media") }, { "/godot/cue/SND2/file", s ("short.wav") }, { "/godot/cue/SND2/duration", s ("10") },
        { "/godot/range/RNG1/cue", s ("SND2") }, { "/godot/range/RNG1/in", s ("12") }, { "/godot/range/RNG1/out", s ("14") },
        { "/godot/cue/SND3/kind", s ("media") }, { "/godot/cue/SND3/file", s ("rain.wav") },
        { "/godot/cue/SND3/missing", osc::Value::boolean (true) } });

    const auto problems = model::agentProblems (snapshot);
    const auto about = [&problems] (const char* cue)
    {
        std::vector<ShowProblem> out;

        for (const auto& problem : problems)
            if (problem.cues == std::vector<std::string> { cue })
                out.push_back (problem);

        return out;
    };

    const auto waits = about ("OSC1");
    REQUIRE (waits.size() == 1);
    CHECK (waits[0].word == "no answer");
    CHECK (waits[0].where.empty());                 // the cue itself
    CHECK (waits[0].sentence.find ("Cue 7 \"Scene change\" - No answer: it waits to be verified at /desk/scene") == 0);

    const auto listens = about ("SND1");
    REQUIRE (listens.size() == 1);
    CHECK (listens[0].word == "no key");

    const auto outside = about ("SND2");
    REQUIRE (outside.size() == 1);
    CHECK (outside[0].word == "outside the file");

    //  A missing file is said once, in the words it had; a cue switched off is not marked, and not said.
    const auto missing = about ("SND3");
    REQUIRE (missing.size() == 1);
    CHECK (missing[0].word == "missing file");
    CHECK (about ("OSC2").empty());
}

TEST_CASE ("agent model: a watched radio mic that is not well is a problem godot_check lists, with its cue (161)")
{
    const auto s = [] (const char* v) { return osc::Value::string (v); };
    auto snapshot = snapshotOf ({
        { "/godot/run/order", s ("R1 R2") },
        { "/godot/run/R1/kind", s ("radio") }, { "/godot/run/R1/state", s ("playing") }, { "/godot/run/R1/cue", s ("RAD1") },
        { "/godot/run/R2/kind", s ("radio") }, { "/godot/run/R2/state", s ("playing") }, { "/godot/run/R2/cue", s ("RAD2") },
        { "/godot/cue/RAD1/kind", s ("radio") }, { "/godot/cue/RAD1/device", s ("SH1") }, { "/godot/cue/RAD1/channel", s ("1") },
        { "/godot/cue/RAD1/number", s ("3") }, { "/godot/cue/RAD1/name", s ("Lead") },
        { "/godot/cue/RAD2/kind", s ("radio") }, { "/godot/cue/RAD2/device", s ("SH1") }, { "/godot/cue/RAD2/channel", s ("2") },
        { "/godot/watch/SH1/heardTick", osc::Value::int64 (0) },
        { "/godot/watch/SH1/channel/1/heardTick", osc::Value::int64 (0) },
        { "/godot/watch/SH1/channel/1/pack", s ("off") },
        { "/godot/watch/SH1/channel/2/heardTick", osc::Value::int64 (0) },
        { "/godot/watch/SH1/channel/2/pack", s ("on") } });

    const auto problems = model::agentProblems (snapshot);
    const auto radio = std::find_if (problems.begin(), problems.end(),
                                     [] (const ShowProblem& p) { return p.word == "NO PACK"; });
    REQUIRE (radio != problems.end());
    CHECK (radio->cues == std::vector<std::string> { "RAD1" });
    CHECK (radio->sentence.find ("Radio mic 3 \"Lead\" on SH1 1 (watched, running):") == 0);
    CHECK (radio->where.find ("Show > Radio mics") != std::string::npos);

    //  The well one is not a problem.
    CHECK (std::none_of (problems.begin(), problems.end(),
                         [] (const ShowProblem& p) { return p.cues == std::vector<std::string> { "RAD2" }; }));

    //  And the window's map, and the agent's guide to a show, say where the radio mics are.
    CHECK (model::windowMap().find ("Radio mics") != std::string::npos);
}

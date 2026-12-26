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
    The MCP server (namespace draft §159, MCP.5), through its JSON-RPC entry:
    the handshake and its welcome, the four tools, a command applied and
    answered with what it made, the refusals an agent meets, and the guide.
    The transport on a socket is spatcore's, tested there; a live connection
    is the black-box driver's (MCP.8).
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/Engine.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/mcp/AgentHub.h>
#include <wfg/engine/mcp/AgentServer.h>

#include <juce_core/juce_core.h>

#include <atomic>
#include <limits>
#include <chrono>
#include <optional>
#include <thread>

using namespace wfg;

namespace
{
    /*  An engine with the document's commands, ticking on a thread of its own
        as serve's does, so a tool's wait for its record is answered. */
    struct Rig
    {
        Rig()
        {
            engine.log().openInMemory ({});
            doc::registerDocumentCommands (engine.commands(), document);

            engine.setBeforeApply ([this] (const Command& c, const Event& e,
                                           const std::vector<osc::Value>& args, std::int64_t t)
                                   { document.beginTransaction (c.name, t, e.origin, args); });
            engine.setAfterApply ([this] { document.endCommand(); });

            ticker = std::thread ([this]
            {
                std::int64_t tick = 0;

                while (! stopping.load())
                {
                    engine.processTick (++tick);
                    std::this_thread::sleep_for (std::chrono::milliseconds (2));
                }
            });
        }

        ~Rig()
        {
            stopping.store (true);
            ticker.join();
        }

        std::shared_ptr<const tree::TreeSnapshot> snapshot() const
        {
            std::vector<tree::Node> nodes;

            const auto add = [&nodes] (const char* address, tree::Kind kind, osc::Value value,
                                       const char* typeTags)
            {
                tree::Node node;
                node.address = address;
                node.kind = kind;
                node.access = tree::Access::readWrite;
                node.typeTags = typeTags;
                if (kind == tree::Kind::state)
                    node.values = { std::move (value) };
                nodes.push_back (std::move (node));
            };

            add ("/godot", tree::Kind::container, {}, "");
            add ("/godot/cue", tree::Kind::container, {}, "");
            add ("/godot/cue/B3N8R5TW", tree::Kind::container, {}, "");
            add ("/godot/cue/B3N8R5TW/name", tree::Kind::state, osc::Value::string ("House to half"), "s");
            add ("/godot/cue/B3N8R5TW/number", tree::Kind::state, osc::Value::string ("12"), "s");
            add ("/godot/cue/B3N8R5TW/preWait", tree::Kind::state, osc::Value::float64 (0.0), "d");
            add ("/godot/cue/C4M7Q2ZR", tree::Kind::container, {}, "");
            add ("/godot/cue/C4M7Q2ZR/name", tree::Kind::state, osc::Value::string ("Interval"), "s");

            /*  What two of them are for: the name says it twice, for somebody
                running a show and for somebody building Go.dot; the number
                has only the builder's sentence, as a row the plain file has
                not reached yet. */
            static const auto nameShape = []
            {
                auto shape = std::make_shared<tree::NodeShape>();
                shape->description = "A design note: the name is stored, the auto-name derived.";
                shape->plain = "The cue's name, as the operator reads it in the cue list.";
                return std::shared_ptr<const tree::NodeShape> (std::move (shape));
            }();

            static const auto numberShape = []
            {
                auto shape = std::make_shared<tree::NodeShape>();
                shape->description = "The cue's number, kept as text so 12.5 sorts after 12.";
                return std::shared_ptr<const tree::NodeShape> (std::move (shape));
            }();

            /*  And a wait nobody set: still at its row's default, which a read
                leaves out unless asked for `all` (2026-12-01). */
            static const auto waitShape = []
            {
                auto shape = std::make_shared<tree::NodeShape>();
                shape->plain = "How long the cue waits before it starts, in seconds.";
                shape->defaultValues = { osc::Value::float64 (0.0) };
                shape->hasDefault = true;
                return std::shared_ptr<const tree::NodeShape> (std::move (shape));
            }();

            nodes[3].shape = nameShape;
            nodes[4].shape = numberShape;
            nodes[5].shape = waitShape;
            nodes[7].shape = nameShape;
            //  In the tree's own order, which a look-up by address relies on.
            add ("/godot/document", tree::Kind::container, {}, "");
            add ("/godot/document/locked", tree::Kind::state, osc::Value::boolean (showLocked.load()), "T");
            add ("/godot/engine", tree::Kind::container, {}, "");
            add ("/godot/engine/tick", tree::Kind::state, osc::Value::int64 (42), "h");

            //  Published "after" every tick, so no answer waits for it (AgentServer::run).
            return std::make_shared<const tree::TreeSnapshot> (std::numeric_limits<std::int64_t>::max(),
                                                               nullptr, nullptr, std::move (nodes));
        }

        /** A tool call, its result's first text parsed back. */
        juce::var call (const char* tool, const char* arguments)
        {
            const auto reply = server.handle (std::string (R"({"jsonrpc":"2.0","id":7,"method":"tools/call",)")
                                              + R"("params":{"name":")" + tool + R"(","arguments":)"
                                              + arguments + "}}");
            const auto envelope = juce::JSON::parse (juce::String (reply));
            lastWasError = static_cast<bool> (envelope["result"]["isError"]);
            lastText = envelope["result"]["content"][0]["text"].toString();
            return juce::JSON::parse (lastText);
        }

        /*  What a window would lend (§159.6): one page, and a warning for
            every snapshot. */
        static AgentKnowledge knowledge()
        {
            AgentKnowledge k;
            k.pages.push_back ({ "godot://guide/window", "The window", "Where things are", "# The window\nGO is yellow." });
            k.problems = [] (const tree::TreeSnapshot&)
            {
                return std::vector<ShowProblem> { { "Show settings > Audio interface", "no audio",
                                                    "No audio interface is chosen.", {} },
                                                  { "File > Find missing files in a folder...", "missing file",
                                                    "Cue 12 plays rain.wav, which is missing.", { "B3N8R5TW" } } };
            };
            return k;
        }

        Engine engine;
        doc::ShowDocument document;
        mcp::AgentServer server { engine, [this] { return snapshot(); }, "0.0.0-test", knowledge() };
        std::atomic<bool> stopping { false };
        std::atomic<bool> showLocked { false };
        std::thread ticker;

        bool lastWasError = false;
        juce::String lastText;
    };
}

TEST_CASE ("agent server: the handshake names Go.dot and tells the agent what it may do")
{
    Rig rig;

    const auto reply = juce::JSON::parse (juce::String (rig.server.handle (
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18"}})")));

    CHECK (reply["result"]["serverInfo"]["name"].toString() == "Go.dot");
    CHECK (reply["result"]["protocolVersion"].toString() == "2025-06-18");
    const auto welcome = reply["result"]["instructions"].toString();
    CHECK (welcome.contains ("godot_read"));
    CHECK (welcome.contains ("agent.undo"));
    CHECK (welcome.contains ("switch"));
}

TEST_CASE ("agent server: five tools, listed small")
{
    Rig rig;

    const auto reply = rig.server.handle (R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})");
    const auto tools = juce::JSON::parse (juce::String (reply))["result"]["tools"];

    REQUIRE (tools.isArray());
    CHECK (tools.size() == 5);
    CHECK (reply.size() < 8000);

    juce::StringArray names;
    for (const auto& t : *tools.getArray())
        names.add (t["name"].toString());

    CHECK (names.contains ("godot_read"));
    CHECK (names.contains ("godot_find"));
    CHECK (names.contains ("godot_commands"));
    CHECK (names.contains ("godot_run"));
    CHECK (names.contains ("godot_check"));
}

TEST_CASE ("agent server: reading the tree to a depth, and finding a cue by its name")
{
    Rig rig;

    auto result = rig.call ("godot_read", R"({"address":"/godot","depth":1})");
    REQUIRE_FALSE (rig.lastWasError);
    juce::StringArray addresses;
    for (const auto& n : *result["nodes"].getArray())
        addresses.add (n["address"].toString());
    CHECK (addresses.contains ("/godot"));
    CHECK (addresses.contains ("/godot/cue"));
    CHECK_FALSE (addresses.contains ("/godot/cue/B3N8R5TW"));

    result = rig.call ("godot_read", R"({"address":"/godot/cue/B3N8R5TW/"})");
    REQUIRE_FALSE (rig.lastWasError);
    CHECK (result["nodes"].size() == 3);

    rig.call ("godot_read", R"({"address":"/godot/nothing"})");
    CHECK (rig.lastWasError);
    CHECK (rig.lastText.contains ("not_found"));

    result = rig.call ("godot_find", R"({"text":"house"})");
    REQUIRE (result["nodes"].size() == 1);
    CHECK (result["nodes"][0]["address"].toString() == "/godot/cue/B3N8R5TW/name");
    CHECK (result["nodes"][0]["value"][0].toString() == "House to half");
}

TEST_CASE ("agent server: what a value is for is said for somebody running a show")
{
    /*  An agent teaching a beginner was reading the parameter table's design
        notes aloud (2026-12-01). It is told the plain line where there is one,
        the design note where there is not, and both when it asks for detail. */
    Rig rig;

    auto result = rig.call ("godot_read", R"({"address":"/godot/cue/B3N8R5TW","depth":1})");
    REQUIRE_FALSE (rig.lastWasError);

    const auto entry = [&result] (const char* address)
    {
        for (const auto& n : *result["nodes"].getArray())
            if (n["address"].toString() == address)
                return n;
        return juce::var();
    };

    CHECK (entry ("/godot/cue/B3N8R5TW/name")["description"].toString()
           == "The cue's name, as the operator reads it in the cue list.");
    CHECK_FALSE (entry ("/godot/cue/B3N8R5TW/name").hasProperty ("detail"));
    CHECK (entry ("/godot/cue/B3N8R5TW/number")["description"].toString()
           == "The cue's number, kept as text so 12.5 sorts after 12.");

    result = rig.call ("godot_read", R"({"address":"/godot/cue/B3N8R5TW","depth":1,"detail":true})");
    CHECK (entry ("/godot/cue/B3N8R5TW/name")["detail"].toString()
           == "A design note: the name is stored, the auto-name derived.");
    CHECK_FALSE (entry ("/godot/cue/B3N8R5TW/number").hasProperty ("detail"));

    //  Found by a word of either.
    //  Both cues' names say it (the rig has two).
    result = rig.call ("godot_find", R"({"text":"operator reads"})");
    REQUIRE (result["nodes"].size() == 2);
    CHECK (result["nodes"][0]["address"].toString() == "/godot/cue/B3N8R5TW/name");

    result = rig.call ("godot_find", R"({"text":"auto-name"})");
    REQUIRE (result["nodes"].size() == 2);
}

TEST_CASE ("agent server: a command is applied and answered with what it made, on the agent's history")
{
    Rig rig;

    const auto result = rig.call ("godot_run", R"({"command":"list.create","args":["Main"]})");
    REQUIRE_FALSE (rig.lastWasError);
    CHECK (static_cast<bool> (result["applied"]));
    const auto id = result["args"][1].toString();
    CHECK (id.length() == 8);

    // Its step is the agent's, numbered and listed, and not on the operator's history.
    CHECK_FALSE (rig.document.history (doc::UndoDomain::document).canUndo());
    const auto steps = rig.document.agentSteps();
    REQUIRE (steps.size() == 1);
    CHECK (steps[0].command == "list.create");
}

TEST_CASE ("agent server: what an agent may not do is refused before it reaches the engine")
{
    Rig rig;
    const auto before = rig.engine.sequence();

    rig.call ("godot_run", R"({"command":"undo"})");
    CHECK (rig.lastWasError);
    CHECK (rig.lastText.contains ("not-for-agents"));

    rig.call ("godot_run", R"({"command":"node.set","args":["/godot/document/locked",false]})");
    CHECK (rig.lastText.contains ("lock"));

    rig.call ("godot_run", R"({"command":"node.set","args":["/wfs/source/1/x",1.5]})");
    CHECK (rig.lastText.contains ("outside-show"));

    rig.call ("godot_run", R"({"command":"no.such"})");
    CHECK (rig.lastText.contains ("unknown-command"));

    rig.call ("godot_run", R"({"command":"list.create","args":[["nested"]]})");
    CHECK (rig.lastText.contains ("bad_arguments"));

    // Nothing of that was submitted: the log holds no record of it.
    CHECK (rig.engine.sequence() == before);

    // A refusal the engine makes comes back with its reason.
    rig.call ("godot_run", R"({"command":"object.delete","args":["ZZZZZZZZ"]})");
    CHECK (rig.lastWasError);
    CHECK (rig.lastText.contains ("unknown-id"));
}

TEST_CASE ("agent server: a locked show takes no change, and the command list says so (BXZ)")
{
    Rig rig;
    rig.showLocked.store (true);
    const auto before = rig.engine.sequence();

    rig.call ("godot_run", R"({"command":"node.set","args":["/godot/cue/B3N8R5TW/eqLowGain",3.0]})");
    CHECK (rig.lastWasError);
    CHECK (rig.lastText.contains ("The show is locked"));
    CHECK (rig.engine.sequence() == before);

    auto result = rig.call ("godot_commands", R"({"match":"agent.undo"})");
    REQUIRE (result["commands"].size() >= 1);
    CHECK (result["commands"][0]["allowed"].toString() == "when the operator unlocks the show");
    CHECK (static_cast<bool> (rig.call ("godot_commands", R"({})")["showLocked"]));

    rig.showLocked.store (false);
    rig.call ("godot_run", R"({"command":"list.create","args":["Main"]})");
    CHECK_FALSE (rig.lastWasError);
}

TEST_CASE ("agent server: on a backup following its main, nothing is given")
{
    Rig rig;
    rig.server.setRefusal ([] { return std::string ("This machine is a backup following its main."); });

    rig.call ("godot_run", R"({"command":"list.create","args":["Main"]})");
    CHECK (rig.lastWasError);
    CHECK (rig.lastText.contains ("backup"));
    CHECK (rig.document.agentSteps().empty());
}

TEST_CASE ("agent server: the command list says what the agent may give now")
{
    Rig rig;

    auto result = rig.call ("godot_commands", R"({"match":"agent.undo"})");
    REQUIRE (result["commands"].size() >= 1);
    CHECK (result["commands"][0]["class"].toString() == "edit");
    CHECK (result["commands"][0]["allowed"].toString() == "yes");
    CHECK (result["commands"][0]["description"].toString().isNotEmpty());

    result = rig.call ("godot_commands", R"({"class":"operator"})");
    for (const auto& c : *result["commands"].getArray())
        CHECK (c["allowed"].toString() == "never");

    CHECK_FALSE (static_cast<bool> (result["runSwitchOpen"]));
    rig.server.setRunAllowed (true);
    result = rig.call ("godot_commands", R"({})");
    CHECK (static_cast<bool> (result["runSwitchOpen"]));

    /*  UNFILTERED, A SUMMARY (2026-12-01): each class, whether it is the
        agent's, and the names only where it is; the rest counted. */
    CHECK_FALSE (result.hasProperty ("commands"));
    REQUIRE (result["classes"].isArray());

    auto sawEdit = false, sawOperator = false;

    for (const auto& c : *result["classes"].getArray())
    {
        CHECK (static_cast<int> (c["count"]) > 0);

        if (c["class"].toString() == "edit")
        {
            sawEdit = true;
            CHECK (c["allowed"].toString() == "yes");
            REQUIRE (c["commands"].isArray());
            CHECK (c["commands"].getArray()->contains ("agent.undo"));
        }

        if (c["class"].toString() == "operator")
        {
            sawOperator = true;
            CHECK (c["allowed"].toString() == "never");
            CHECK_FALSE (c.hasProperty ("commands"));
        }
    }

    CHECK (sawEdit);
    CHECK (sawOperator);
    CHECK (result["next"].toString().contains ("class"));
}

TEST_CASE ("agent server: a read leaves out what nobody set, and says each description once")
{
    /*  An agent reading one sound cue was handed ninety untouched EQ and lane
        rows, and twelve cues' `kind` with the same paragraph twelve times
        (2026-12-01). */
    Rig rig;

    auto result = rig.call ("godot_read", R"({"address":"/godot/cue/B3N8R5TW","depth":1})");
    REQUIRE_FALSE (rig.lastWasError);

    juce::StringArray addresses;
    for (const auto& n : *result["nodes"].getArray())
        addresses.add (n["address"].toString());

    CHECK_FALSE (addresses.contains ("/godot/cue/B3N8R5TW/preWait"));
    CHECK (addresses.contains ("/godot/cue/B3N8R5TW/name"));
    CHECK (static_cast<int> (result["leftAtDefault"]) == 1);

    //  Asked for everything, or for the value itself, it is there.
    result = rig.call ("godot_read", R"({"address":"/godot/cue/B3N8R5TW","depth":1,"all":true})");
    CHECK_FALSE (result.hasProperty ("leftAtDefault"));
    CHECK (juce::JSON::toString (result).contains ("preWait"));

    result = rig.call ("godot_read", R"({"address":"/godot/cue/B3N8R5TW/preWait","depth":0})");
    REQUIRE (result["nodes"].size() == 1);

    //  Two cues' names: the description on the first only.
    result = rig.call ("godot_find", R"({"text":"/name"})");
    REQUIRE (result["nodes"].size() == 2);
    CHECK (result["nodes"][0].hasProperty ("description"));
    CHECK_FALSE (result["nodes"][1].hasProperty ("description"));
}

TEST_CASE ("agent server: the window's warnings, each with where it is put right")
{
    Rig rig;

    const auto result = rig.call ("godot_check", "{}");
    REQUIRE_FALSE (rig.lastWasError);
    REQUIRE (result["problems"].size() == 2);
    CHECK (result["problems"][0]["where"].toString() == "Show settings > Audio interface");
    CHECK (result["problems"][1]["cues"][0].toString() == "B3N8R5TW");

    //  A console with no window has no warnings to lend, and says so.
    mcp::AgentServer bare { rig.engine, [&rig] { return rig.snapshot(); }, "0" };
    const auto reply = juce::String (bare.handle (
        R"({"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"godot_check","arguments":{}}})"));
    CHECK (reply.contains ("no_window"));
}

TEST_CASE ("agent server: two recipes to offer a beginner, teaching and checking")
{
    Rig rig;

    const auto list = juce::String (rig.server.handle (R"({"jsonrpc":"2.0","id":5,"method":"prompts/list"})"));
    CHECK (list.contains ("teach_me_godot"));
    CHECK (list.contains ("check_my_show"));

    const auto teach = juce::String (rig.server.handle (
        R"({"jsonrpc":"2.0","id":6,"method":"prompts/get","params":{"name":"teach_me_godot"}})"));
    CHECK (teach.contains ("godot://guide/window"));
    CHECK (teach.contains ("one step at a time"));
}

TEST_CASE ("agent server: the guide is a resource the agent can read")
{
    Rig rig;

    const auto list = rig.server.handle (R"({"jsonrpc":"2.0","id":3,"method":"resources/list"})");
    CHECK (juce::String (list).contains ("godot://guide/show"));
    CHECK (juce::String (list).contains ("godot://guide/window"));     // the window's, beside the engine's

    const auto page = rig.server.handle (R"({"jsonrpc":"2.0","id":4,"method":"resources/read","params":{"uri":"godot://guide/show"}})");
    CHECK (juce::String (page).contains ("cue.create"));
    CHECK (juce::String (page).contains ("watch.stop"));          // the radio mics (namespace draft 161)
}

TEST_CASE ("agent server: reached through the hub, over HTTP, as an agent program reaches it")
{
    /*  The whole road the author's agent takes (mcp/AgentHub.h, 2026-12-01):
        a program POSTs to the hub, the hub POSTs to the show's own server on
        its private port, and the answer comes back - through both servers'
        guards, which refuse a request whose Content-Type is not one, plain
        application/json. */
    Rig rig;

    const auto freePort = []
    {
        juce::StreamingSocket probe;
        return probe.createListener (0, "127.0.0.1") ? probe.getBoundPort() : 0;
    };

    const auto showPort = freePort();
    REQUIRE (showPort > 0);
    REQUIRE (rig.server.start (showPort));

    mcp::AgentHub hub ([showPort] { return std::vector<mcp::HubShow> { { "Evening", "D:/Shows/Evening", showPort, 1 } }; },
                       &mcp::AgentHub::post);
    const auto hubPort = freePort();
    REQUIRE (hubPort > 0);
    REQUIRE (hub.start (hubPort));

    /*  LISTENING IS NOT THE SAME MOMENT AS STARTED: a transport's `start`
        answers before its own thread has bound the port (MCPTransport.h, a
        probe and not a confirmation), and on CI's Linux the first request
        reached the hub before it listened - refused (2026-12-01, run
        46752834660). So each server is asked until it answers, the show's
        first, since the hub only passes on what the show says. */
    const auto whenUp = [] (int port, const std::string& body)
    {
        std::optional<std::string> answer;

        for (int attempt = 0; attempt < 100 && ! answer.has_value(); ++attempt)
        {
            answer = mcp::AgentHub::post (port, body, "");

            if (! answer.has_value())
                std::this_thread::sleep_for (std::chrono::milliseconds (20));
        }

        return answer;
    };

    REQUIRE (whenUp (showPort, R"({"jsonrpc":"2.0","id":1,"method":"ping"})").has_value());

    const auto tools = whenUp (hubPort, R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})");
    REQUIRE (tools.has_value());
    CHECK (juce::String (*tools).contains ("godot_shows"));
    CHECK (juce::String (*tools).contains ("godot_read"));

    const auto read = mcp::AgentHub::post (hubPort,
                                           R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"godot_find",)"
                                           R"("arguments":{"text":"house","show":"Evening"}}})",
                                           "2025-06-18");
    REQUIRE (read.has_value());
    CHECK (juce::String (*read).contains ("House to half"));

    hub.stop();
    rig.server.stop();
}

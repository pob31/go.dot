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
    The AI agent's address is Go.dot's, held by the hub for every open show
    (mcp/AgentHub.h, the author, 2026-12-01): which show a request goes to,
    what is changed on its way, and what the hub answers itself. The shows
    and the passing on are handed in, so nothing here opens a socket; the
    whole road, through HTTP to a real agent server, is AgentServerTests'.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/app/OpenShows.h>
#include <wfg/engine/mcp/AgentHub.h>

#include <juce_core/juce_core.h>

#include <optional>
#include <string>
#include <vector>

using wfg::mcp::AgentHub;
using wfg::mcp::HubShow;

namespace
{
    struct Rig
    {
        std::vector<HubShow> shows;

        struct Sent
        {
            int port = 0;
            std::string body;
            std::string version;
        };

        std::vector<Sent> sent;
        std::optional<std::string> reply = std::string (R"({"jsonrpc":"2.0","id":1,"result":{}})");

        AgentHub hub { [this] { return shows; },
                       [this] (int port, const std::string& body, const std::string& version)
                       {
                           sent.push_back ({ port, body, version });
                           return reply;
                       } };

        juce::var ask (const std::string& body, const std::string& version = {})
        {
            return juce::JSON::parse (juce::String (hub.handle (body, version)));
        }
    };

    HubShow show (const char* name, int port, std::int64_t inFrontAt)
    {
        return { name, std::string ("D:/Shows/") + name, port, inFrontAt };
    }

    const char* readCall = R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"godot_read","arguments":{"address":"/godot"}}})";
}

TEST_CASE ("agent hub: with no show open it says so, and a notification gets nothing")
{
    Rig rig;

    const auto answer = rig.ask (R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})");
    CHECK (answer["id"].toString() == "1");
    CHECK (static_cast<int> (answer["error"]["code"]) == -32000);
    CHECK (answer["error"]["message"].toString().contains ("AI Agent switch"));

    CHECK (rig.hub.handle (R"({"jsonrpc":"2.0","method":"notifications/initialized"})").empty());
    CHECK (rig.sent.empty());
}

TEST_CASE ("agent hub: a request goes to the show last in front, as it came")
{
    Rig rig;
    rig.shows = { show ("Matinee", 5001, 100), show ("Evening", 5002, 200), show ("Tech", 5003, 0) };

    rig.ask (readCall, "2025-06-18");

    REQUIRE (rig.sent.size() == 1);
    CHECK (rig.sent[0].port == 5002);
    CHECK (rig.sent[0].body == readCall);
    CHECK (rig.sent[0].version == "2025-06-18");
}

TEST_CASE ("agent hub: a show named is the one asked, and the name is taken off on the way")
{
    Rig rig;
    rig.shows = { show ("Matinee", 5001, 100), show ("Evening", 5002, 200) };

    rig.ask (R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"godot_read","arguments":{"address":"/godot","show":"matinee"}}})");

    REQUIRE (rig.sent.size() == 1);
    CHECK (rig.sent[0].port == 5001);

    const auto forwarded = juce::JSON::parse (juce::String (rig.sent[0].body));
    CHECK_FALSE (forwarded["params"]["arguments"].hasProperty ("show"));
    CHECK (forwarded["params"]["arguments"]["address"].toString() == "/godot");

    //  By its folder too, and by part of its name when only one holds it.
    rig.ask (R"({"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"godot_check","arguments":{"show":"D:/Shows/Evening"}}})");
    rig.ask (R"({"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"godot_check","arguments":{"show":"Mati"}}})");
    REQUIRE (rig.sent.size() == 3);
    CHECK (rig.sent[1].port == 5002);
    CHECK (rig.sent[2].port == 5001);
}

TEST_CASE ("agent hub: a show that is not open is said, with the ones that are, and nothing is sent")
{
    Rig rig;
    rig.shows = { show ("Matinee", 5001, 100), show ("Evening", 5002, 200) };

    const auto answer = rig.ask (R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"godot_read","arguments":{"show":"Gala"}}})");

    CHECK (static_cast<bool> (answer["result"]["isError"]));
    const auto words = answer["result"]["content"][0]["text"].toString();
    CHECK (words.contains ("Gala"));
    CHECK (words.contains ("Matinee, Evening"));
    CHECK (rig.sent.empty());
}

TEST_CASE ("agent hub: godot_shows is answered here, the show in front marked")
{
    Rig rig;
    rig.shows = { show ("Matinee", 5001, 100), show ("Evening", 5002, 200) };

    const auto answer = rig.ask (R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"godot_shows","arguments":{}}})");
    const auto listed = juce::JSON::parse (answer["result"]["content"][0]["text"].toString());

    REQUIRE (listed["shows"].size() == 2);
    CHECK (listed["shows"][0]["name"].toString() == "Matinee");
    CHECK_FALSE (static_cast<bool> (listed["shows"][0]["inFront"]));
    CHECK (static_cast<bool> (listed["shows"][1]["inFront"]));
    CHECK (rig.sent.empty());
}

TEST_CASE ("agent hub: the tool list gains a show to name and godot_shows; initialize says why")
{
    Rig rig;
    rig.shows = { show ("Evening", 5002, 200) };

    rig.reply = R"({"jsonrpc":"2.0","id":2,"result":{"tools":[)"
                R"({"name":"godot_read","inputSchema":{"type":"object","properties":{"address":{"type":"string"}}}},)"
                R"({"name":"godot_check","inputSchema":{"type":"object","properties":{}}}]}})";

    const auto tools = rig.ask (R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})")["result"]["tools"];
    REQUIRE (tools.size() == 3);
    CHECK (tools[0]["inputSchema"]["properties"].hasProperty ("show"));
    CHECK (tools[0]["inputSchema"]["properties"].hasProperty ("address"));
    CHECK (tools[1]["inputSchema"]["properties"].hasProperty ("show"));
    CHECK (tools[2]["name"].toString() == "godot_shows");

    rig.reply = R"({"jsonrpc":"2.0","id":1,"result":{"instructions":"You are connected to Go.dot."}})";
    const auto said = rig.ask (R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})")["result"]["instructions"].toString();
    CHECK (said.startsWith ("You are connected to Go.dot."));
    CHECK (said.contains ("godot_shows"));
}

TEST_CASE ("agent hub: a show that does not answer is said by name")
{
    Rig rig;
    rig.shows = { show ("Evening", 5002, 200) };
    rig.reply = std::nullopt;

    const auto answer = rig.ask (readCall);
    CHECK (static_cast<int> (answer["error"]["code"]) == -32000);
    CHECK (answer["error"]["message"].toString().contains ("Evening"));
}

TEST_CASE ("open shows: a show offers its agent beside its claim, and takes it back")
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("wfg-agent-offer-" + juce::Uuid().toDashedString());
    const auto entries = folder.getChildFile ("open");
    const auto showFolder = folder.getChildFile ("Evening");
    REQUIRE (showFolder.createDirectory());

    const auto offered = wfg::app::OpenShow::entryFor (showFolder, entries).withFileExtension ("agent");

    {
        //  One a crashed holder left is not offered by the next.
        REQUIRE (entries.createDirectory());
        REQUIRE (offered.replaceWithText ("4242\n1"));

        auto holding = wfg::app::OpenShow::claim (showFolder, entries);
        REQUIRE (holding != nullptr);
        CHECK_FALSE (offered.exists());

        holding->offerAgent (5150);
        auto lines = juce::StringArray::fromLines (offered.loadFileAsString());
        CHECK (lines[0] == "5150");
        CHECK (lines[1] == "0");

        holding->agentInFront();
        lines = juce::StringArray::fromLines (offered.loadFileAsString());
        CHECK (lines[0] == "5150");
        CHECK (lines[1].getLargeIntValue() > 0);

        holding->offerAgent (0);
        CHECK_FALSE (offered.exists());

        //  In front with nothing offered writes nothing; offered again, it says when.
        holding->agentInFront();
        CHECK_FALSE (offered.exists());
        holding->offerAgent (5151);
        CHECK (juce::StringArray::fromLines (offered.loadFileAsString())[1].getLargeIntValue() > 0);
    }

    //  Let go of the show, the offer goes with it.
    CHECK_FALSE (offered.exists());
    folder.deleteRecursively();
}

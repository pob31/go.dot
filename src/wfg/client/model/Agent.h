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
    AN AGENT ON THE SHOW, AS THE WINDOW SEES IT (namespace draft §159, MCP.6):
    whether one may connect and where, whether it may run the show, and what it
    has done - read from the snapshot, and the three things the operator can do
    about it, each the named command it is.

    The words are the implementer's and owed to the author (§159.5): they are
    kept here, std only, so the page, the main window's notice and a test all
    read the same ones.
*/

#include <wfg/engine/command/Event.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <cstdint>
#include <string>
#include <vector>

namespace wfg::client::model
{
    namespace agentWords
    {
        inline constexpr const char* tab = "AI Agent";                       // the author's, 2026-12-01
        inline constexpr const char* allow = "Let an agent program on this computer connect";
        inline constexpr const char* allowRun = "Let the agent run the show";
        inline constexpr const char* runNotice = "AN AGENT MAY RUN THE SHOW";
        inline constexpr const char* takeBack = "Take back";
        inline constexpr const char* takenBack = "taken back";
    }

    struct AgentReading
    {
        /*  `off`, `listening 127.0.0.1:<port>` or `port <port> is taken`, as
            the engine says it at /godot/engine/agent. */
        std::string server { "off" };
        bool runAllowed = false;

        struct Step
        {
            std::uint64_t number = 0;
            std::string command;
            bool undone = false;
        };

        /** Newest first, as /godot/document/agentSteps lists them. */
        std::vector<Step> steps;

        /** The last refusal of an `agent.undo`, from /godot/engine/lastError, or empty. */
        std::string lastRefusal;

        bool listening() const { return server.rfind ("listening", 0) == 0; }

        /** The address an agent program is given: http://127.0.0.1:<port>/mcp, or empty. */
        std::string address() const;

        /** What the server is doing, in a sentence. */
        std::string state() const;
    };

    AgentReading readAgent (const tree::TreeSnapshot& snapshot);

    /** `12:cue.create 11:node.set:undone` as steps. */
    std::vector<AgentReading::Step> parseAgentSteps (const std::string& text);

    /*  A step as the list says it: its number and the command that made it,
        and that it was taken back when it was. */
    std::string describeAgentStep (const AgentReading::Step& step);
}

namespace wfg::client::gesture
{
    Event allowAgent (bool on);
    Event allowAgentRun (bool on);
    Event undoAgentStep (std::uint64_t number);
}

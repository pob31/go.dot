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

#include <wfg/engine/mcp/AgentCommands.h>
#include <wfg/engine/command/CommandRegistry.h>

#include <utility>
#include <vector>

namespace wfg::mcp
{
    void registerAgentCommands (CommandRegistry& registry,
                                std::function<void (bool)> allow,
                                std::function<void (bool)> allowRun)
    {
        registry.add (machineLocal ({ "agent.allow",
                        "Lets an agent program on this computer - Claude, ChatGPT, an editor - connect to Go.dot's"
                        " MCP server at 127.0.0.1:7410, or stops it (namespace draft 159). Remembered on this"
                        " machine, never in a show. An agent reads the show and edits it; running it is"
                        " agent.allowRun's.",
                        { { "on", 'T', false } },
                        false,
                        [hook = std::move (allow)] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            if (hook)
                                hook (args[0].getBool());
                            return Outcome::ok (args);
                        } }));

        registry.add (machineLocal ({ "agent.allowRun",
                        "Lets a connected agent run the show - GO, Esc and double Esc, the standby, a fire - or"
                        " not (namespace draft 159). Stays as set until set again, and is off every time Go.dot"
                        " starts.",
                        { { "on", 'T', false } },
                        false,
                        [hook = std::move (allowRun)] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            if (hook)
                                hook (args[0].getBool());
                            return Outcome::ok (args);
                        } }));
    }
}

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
    THE OPERATOR'S TWO SWITCHES FOR AN AGENT (namespace draft §159, BNZ, BNU),
    as named commands, because every gesture is one (PRD §4.11): the window's
    switches send them, and so may anything else the operator drives.

    - `agent.allow <on>`: the MCP server listens, or stops. An agent's address
      is 127.0.0.1:7410 either way: a show in a window listens on a port of
      its own and `wfg agent-hub` holds 7410 and passes requests on
      (mcp/AgentHub.h); the show holds 7410 itself only with `--mcp-port` or
      with no window.
      Remembered on this machine (`agent.txt` beside `pairing.xml`), never in a
      show. Off until somebody turns it on.
    - `agent.allowRun <on>`: an agent may run the show - GO, stops, the
      standby - or not. Never remembered: shut every time Go.dot starts.

    Both are this machine's alone (namespace draft §58, RD.3) and the class
    table makes them `machine`, so no agent can give either. The hooks are
    called on the tick thread and must only post: starting a listener binds a
    socket and stopping one joins a thread, neither of which belongs on the
    show's clock. Taken and ignored where nothing listens - a replay, the
    command list.
*/

#include <functional>

namespace wfg { class CommandRegistry; }

namespace wfg::mcp
{
    void registerAgentCommands (CommandRegistry& registry,
                                std::function<void (bool)> allow,
                                std::function<void (bool)> allowRun);
}

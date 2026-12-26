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
    THE MCP SERVER: AN AGENT ON THE SHOW (namespace draft §159, MCP.5).

    An agent program on this computer - Claude, ChatGPT, an editor - connects
    to http://127.0.0.1:7410/mcp - this server's own port with no window or
    with `--mcp-port`, else the agent hub's, which passes each request on to
    a show's server on a port of its own and adds a sixth tool, `godot_shows`
    (mcp/AgentHub.h) - and is given five tools (BOA, and §159.6's fifth):

      godot_read      the tree under an address, to a depth: values, types,
                      what each node is for
      godot_find      nodes whose address, value or description holds a word
      godot_commands  the named commands, their parameters, their class and
                      whether the agent may give each one now
      godot_run       one command, answered with what happened: applied with
                      its arguments as applied (the identifier of a cue just
                      made), or refused with its reason
      godot_check     what the show lacks, as the window's warnings say it,
                      and where each is put right

    And pages to read (`godot://guide/...`: how a show is made, the window's
    map, the tester's guide) and two recipes an agent program offers its user
    - "Teach me Go.dot" and "Check my show" (§159.6).

    One tool per command would be two hundred and forty tools, which an agent
    pays for in every conversation; these five reach all of them, because
    every action is a named command (PRD §4.11) and the tree describes itself.

    A CLIENT LIKE ANY OTHER (PRD §3.2). A command is submitted to the engine
    under the origin `mcp`, through the same queue as a click or a tablet's,
    and goes on the agent's own history (MCP.1). What an agent may give is
    `agentRefusal`'s (MCP.3): read and edit always, running the show only while
    the operator's switch is open, never the operator's own, the machine's or
    the engine's, never a device's value, never the lock, and no change at all
    while the show is locked (BXZ). And nothing at all on
    a backup following its main (BNV).

    THE ENGINE NEVER WAITS ON IT (PRD §4.1). A tool runs on the HTTP worker that
    received it (spatcore's `callerThread`), never on the message thread, and
    waits there - a tick or two - for the record its command left (`Answer`).
    Reads come from the published snapshot.

    THIS COMPUTER ONLY. spatcore's transport binds 127.0.0.1 and refuses what
    only a web page sends: a foreign Host, a page's Origin, a body that is not
    JSON. No password, as nothing else of Go.dot's has one.

    Vendor types stay in the .cpp, as Engine.h keeps them out of its surface.
*/

#include <wfg/engine/mcp/AgentKnowledge.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace wfg
{
    class Engine;
}

namespace wfg::mcp
{
    /** The port reserved for it (namespace draft §8); WFS-DIY is on 7400. */
    inline constexpr int defaultPort = 7410;

    /** The origin every agent's command is submitted under (`origin::isAgent`). */
    inline constexpr const char* agentOrigin = "mcp";

    class AgentServer
    {
    public:
        using SnapshotSource = std::function<std::shared_ptr<const tree::TreeSnapshot>()>;

        /*  Why nothing may be done now, or empty when the agent may: a backup
            following its main answers here (BNV). Asked on every call. */
        using Refusal = std::function<std::string()>;

        /*  `knowledge` is the window's (AgentKnowledge.h): its pages served
            beside the engine's guide, and the warnings `godot_check` reads.
            Empty for a console with no window. */
        AgentServer (Engine& engine, SnapshotSource snapshots, std::string version,
                     AgentKnowledge knowledge = {});
        ~AgentServer();

        AgentServer (const AgentServer&) = delete;
        AgentServer& operator= (const AgentServer&) = delete;

        /** Listens on 127.0.0.1 at `port`. False when the port is taken. */
        bool start (int port = defaultPort);
        void stop();
        bool isRunning() const;
        int port() const;

        /*  THE OPERATOR'S SWITCH (BNQ, BNT, BNU): while it is shut, nothing
            that runs the show - GO, a stop, the standby - is given. Shut when
            this is made, and never saved: the machine's, opened by hand. */
        void setRunAllowed (bool allowed) noexcept { runAllowed.store (allowed); }
        bool isRunAllowed() const noexcept { return runAllowed.load(); }

        void setRefusal (Refusal why) { refusal = std::move (why); }

        /*  One JSON-RPC request answered, without the transport: what the
            server does with a POST's body. For the tests, and for nothing
            else. */
        std::string handle (const std::string& body);

        /** How long a tool waits for its command's record. */
        static constexpr int answerWaitMs = 3000;

    private:
        struct Parts;
        std::unique_ptr<Parts> parts;
        std::atomic<bool> runAllowed { false };
        Refusal refusal;
    };
}

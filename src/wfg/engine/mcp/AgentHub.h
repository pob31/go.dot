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
    THE AI AGENT'S ADDRESS IS GO.DOT'S, NOT A SHOW'S (the author, 2026-12-01:
    "The app session has the open port, not each show").

    Each show is its own process, and each used to bind 127.0.0.1:7410 itself:
    the first show held it, a second show opened beside it found it taken, and
    an agent program configured once lost its show whenever the person opened
    another. Now one small process, `wfg agent-hub`, holds the address while
    any show offers an agent, and passes each request on.

    EACH SHOW LISTENS PRIVATELY. A show whose AI Agent switch is on runs its
    own server (AgentServer) on a free port of its own and writes that port
    beside its claim (app/OpenShows.h, `<key>.agent`), with the moment its
    window was last in front. The hub reads those files - trusting one only
    while the show's lock is held, so a crash cannot leave a route behind.

    WHICH SHOW (the author's pick, 2026-12-01): the one whose window was last
    in front, unless a request names another. The hub adds `godot_shows`,
    which lists the open shows, and a `show` argument to every tool, which it
    takes off before passing the call on. Everything else - the tools, the
    resources, the recipes, the refusals, the switch that lets an agent run a
    show - is the show's own, unchanged: the run switch stays per show (the
    author's pick), so opening it on a rehearsal file never lets an agent fire
    the performance.

    STARTED BY THE FIRST SHOW THAT NEEDS IT, inheriting nothing (plugin/
    ChildLaunch.h), and gone a few seconds after the last show stopped
    offering. One at a time, by a system lock (`hubLockName`): a second hub
    finds it held and goes. A show tells "the hub has the address" from
    "another program has the port" by that same lock.

    THE PASSING ON IS PLAIN: MCP over HTTP here carries no session, so a
    request's body goes to the show as it came, and the show's answer comes
    back as it went - only `initialize`, `tools/list` and a `show` argument
    are touched.
*/

#include <juce_core/juce_core.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace wfg::mcp
{
    /*  An open show offering an agent, as the hub sees it. */
    struct HubShow
    {
        std::string name;       ///< the show folder's name, as its window's title says it
        std::string folder;     ///< the full path, which names it when two share a name
        int port = 0;           ///< where its own agent server listens, on 127.0.0.1
        std::int64_t inFrontAt = 0;
    };

    /*  The system lock the one hub holds while it runs. */
    inline constexpr const char* hubLockName = "GoDot-agent-hub";

    /*  Whether a hub holds the address now, by its lock. */
    bool hubIsRunning();

    class AgentHub final
    {
    public:
        using Shows = std::function<std::vector<HubShow>()>;

        /*  Sends a JSON-RPC body to the show listening on `port`, with the
            MCP-Protocol-Version the agent program sent (empty when none), and
            answers with what the show said - empty for a notification - or
            nothing when it did not answer. `post` is the real one; a test
            hands its own. */
        using Forward = std::function<std::optional<std::string> (int port, const std::string& body,
                                                                  const std::string& protocolVersion)>;

        AgentHub (Shows shows, Forward forward);
        ~AgentHub();

        AgentHub (const AgentHub&) = delete;
        AgentHub& operator= (const AgentHub&) = delete;

        /*  One request, answered: routed to a show and passed on, or answered
            here (`godot_shows`, no show open, a show named that is not). */
        std::string handle (const std::string& body, const std::string& protocolVersion = {});

        /*  Listening on 127.0.0.1:`port`; false when it is taken. */
        bool start (int port);
        void stop();
        bool isRunning() const;

        static std::optional<std::string> post (int port, const std::string& body,
                                                const std::string& protocolVersion);

    private:
        struct Parts;
        std::unique_ptr<Parts> parts;
    };

    /*  The shows offering an agent now, from the open-shows register
        `entries` (app/OpenShows.h): those whose lock is held and that wrote a
        port. */
    std::vector<HubShow> offeredShows (const juce::File& entries);

    /*  `wfg agent-hub`: holds `port` until no show has offered an agent for
        `idleSeconds`. Nought when it ran, or when another hub already does. */
    int runAgentHub (int port, const juce::File& entries, int idleSeconds = 10);
}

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

#include <wfg/client/model/Agent.h>
#include <wfg/client/model/Text.h>

#include <sstream>

namespace wfg::client::model
{
    std::string AgentReading::address() const
    {
        static const std::string listeningPrefix = "listening ";
        static const std::string startingPrefix = "starting ";

        //  On its way, the address is already the one to give (mcp/AgentHub.h).
        if (server.rfind (startingPrefix, 0) == 0)
            return "http://" + server.substr (startingPrefix.size()) + "/mcp";

        if (! listening())
            return {};

        return "http://" + server.substr (listeningPrefix.size()) + "/mcp";
    }

    std::string AgentReading::state() const
    {
        if (listening())
            return "Listening for an agent at " + address() + ".";

        //  The address belongs to Go.dot, not to a show, and is held for every open show (2026-12-01).
        if (server.rfind ("starting ", 0) == 0)
            return "Opening Go.dot's agent address, " + address() + ", for every open show...";

        if (server.rfind ("port ", 0) == 0)
            return "Not listening: " + server + " by another program.";

        return "Off: no agent can connect.";
    }

    std::vector<AgentReading::Step> parseAgentSteps (const std::string& text)
    {
        std::vector<AgentReading::Step> steps;
        std::istringstream words (text);
        std::string word;

        while (words >> word)
        {
            const auto colon = word.find (':');

            if (colon == std::string::npos || colon == 0)
                continue;

            AgentReading::Step step;

            try
            {
                step.number = std::stoull (word.substr (0, colon));
            }
            catch (...)
            {
                continue;
            }

            auto rest = word.substr (colon + 1);
            static const std::string undoneMark = ":undone";

            if (rest.size() > undoneMark.size()
                  && rest.compare (rest.size() - undoneMark.size(), undoneMark.size(), undoneMark) == 0)
            {
                step.undone = true;
                rest.resize (rest.size() - undoneMark.size());
            }

            step.command = rest;
            steps.push_back (std::move (step));
        }

        return steps;
    }

    std::string describeAgentStep (const AgentReading::Step& step)
    {
        return std::to_string (step.number) + "   " + step.command
             + (step.undone ? std::string ("   (") + agentWords::takenBack + ")" : std::string {});
    }

    AgentReading readAgent (const tree::TreeSnapshot& snapshot)
    {
        AgentReading reading;

        if (auto server = text (snapshot, "/godot/engine/agent"); ! server.empty())
            reading.server = std::move (server);

        reading.runAllowed = text (snapshot, "/godot/engine/agentRun") == "true";
        reading.steps = parseAgentSteps (text (snapshot, "/godot/document/agentSteps"));

        //  `<tick> <seq> <origin> <reason> agent.undo <detail>`: the reason and what differs.
        const auto lastError = text (snapshot, "/godot/engine/lastError");

        if (const auto at = lastError.find (" agent.undo"); at != std::string::npos)
        {
            std::istringstream words (lastError.substr (0, at));
            std::string tick, seq, origin, reason;
            words >> tick >> seq >> origin >> reason;

            auto detail = lastError.substr (at + std::string (" agent.undo").size());

            while (! detail.empty() && detail.front() == ' ')
                detail.erase (detail.begin());

            reading.lastRefusal = reason + (detail.empty() ? std::string {} : ": " + detail);
        }

        return reading;
    }
}

namespace wfg::client::gesture
{
    namespace
    {
        //  Each field named, the answer left null: an operator's command waits for nothing.
        Event fromWindow (const char* command, osc::Value argument)
        {
            Event event;
            event.origin = origin::window;
            event.command = command;
            event.args = { std::move (argument) };
            return event;
        }
    }

    Event allowAgent (bool on)
    {
        return fromWindow ("agent.allow", osc::Value::boolean (on));
    }

    Event allowAgentRun (bool on)
    {
        return fromWindow ("agent.allowRun", osc::Value::boolean (on));
    }

    Event undoAgentStep (std::uint64_t number)
    {
        return fromWindow ("agent.undo", osc::Value::int32 (static_cast<std::int32_t> (number)));
    }
}

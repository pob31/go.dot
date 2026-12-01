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

#include <wfg/engine/mcp/AgentHub.h>

#include <wfg/engine/app/OpenShows.h>

#include <spatcore/control/mcp/MCPTransport.h>

#include <algorithm>
#include <chrono>
#include <thread>

namespace wfg::mcp
{
    namespace sc = spatcore::control::mcp;

    namespace
    {
        juce::String text (const std::string& s)
        {
            return juce::String::fromUTF8 (s.data(), static_cast<int> (s.size()));
        }

        std::string utf8 (const juce::String& s)
        {
            return s.toStdString();
        }

        juce::var object()
        {
            return juce::var (new juce::DynamicObject());
        }

        void put (juce::var& target, const char* name, const juce::var& value)
        {
            if (auto* o = target.getDynamicObject())
                o->setProperty (name, value);
        }

        std::string serialise (const juce::var& v)
        {
            return utf8 (juce::JSON::toString (v, true));
        }

        std::string envelope (const juce::var& id, const char* member, const juce::var& value)
        {
            auto out = object();
            put (out, "jsonrpc", "2.0");
            put (out, "id", id);
            put (out, member, value);
            return serialise (out);
        }

        std::string errorAnswer (const juce::var& id, int code, const std::string& message)
        {
            auto error = object();
            put (error, "code", code);
            put (error, "message", text (message));
            return envelope (id, "error", error);
        }

        //  A tool's answer as the shows' server makes one: its words as one text part.
        std::string toolAnswer (const juce::var& id, const juce::var& payload, bool isError)
        {
            auto part = object();
            put (part, "type", "text");
            put (part, "text", payload.isString() ? payload : juce::var (juce::JSON::toString (payload, true)));

            juce::Array<juce::var> content;
            content.add (part);

            auto result = object();
            put (result, "content", content);

            if (isError)
                put (result, "isError", true);

            return envelope (id, "result", result);
        }

        std::string namesOf (const std::vector<HubShow>& shows)
        {
            std::string out;

            for (const auto& show : shows)
                out += (out.empty() ? "" : ", ") + show.name;

            return out.empty() ? std::string ("none") : out;
        }

        /*  THE SHOW IN FRONT: the one whose window was last brought forward,
            and among shows never brought forward the first offered. */
        const HubShow* inFront (const std::vector<HubShow>& shows)
        {
            const HubShow* best = nullptr;

            for (const auto& show : shows)
                if (best == nullptr || show.inFrontAt > best->inFrontAt)
                    best = &show;

            return best;
        }

        /*  A SHOW NAMED BY AN AGENT: its folder's name, case ignored, or its
            full path when two share a name; failing both, the one show whose
            name holds the words. */
        const HubShow* named (const std::vector<HubShow>& shows, const std::string& wanted)
        {
            const auto w = text (wanted).trim();

            for (const auto& show : shows)
                if (text (show.name).equalsIgnoreCase (w) || text (show.folder).equalsIgnoreCase (w))
                    return &show;

            const HubShow* only = nullptr;

            for (const auto& show : shows)
                if (text (show.name).containsIgnoreCase (w))
                {
                    if (only != nullptr)
                        return nullptr;

                    only = &show;
                }

            return only;
        }

        const char* showArgument = "show";

        juce::var showProperty()
        {
            auto p = object();
            put (p, "type", "string");
            put (p, "description", "Which open show this is for, by its name, when several are open in Go.dot."
                                   " Leave it out for the show whose window was last in front; godot_shows lists them.");
            return p;
        }

        juce::var showsTool()
        {
            auto schema = object();
            put (schema, "type", "object");
            put (schema, "properties", object());

            auto tool = object();
            put (tool, "name", "godot_shows");
            put (tool, "description", "Lists the shows open in Go.dot on this computer with their AI Agent switch on,"
                                      " each by name and folder, and which one is in front - the one every other tool"
                                      " works on unless it is given another show's name as `show`.");
            put (tool, "inputSchema", schema);
            return tool;
        }

        /*  THE TOOL LIST, every tool given `show`, and `godot_shows` added. */
        std::string withShows (const std::string& answer)
        {
            auto parsed = juce::JSON::parse (text (answer));
            auto* tools = parsed["result"]["tools"].getArray();

            if (tools == nullptr)
                return answer;

            for (auto& tool : *tools)
            {
                auto schema = tool["inputSchema"];

                if (! schema.isObject())
                    continue;

                auto properties = schema["properties"];

                if (! properties.isObject())
                {
                    properties = object();
                    put (schema, "properties", properties);
                }

                put (properties, showArgument, showProperty());
            }

            tools->add (showsTool());
            return serialise (parsed);
        }

        /*  WHAT AN AGENT IS TOLD AT ITS START, with a paragraph on shows. */
        std::string withShowsSaid (const std::string& answer)
        {
            auto parsed = juce::JSON::parse (text (answer));
            auto result = parsed["result"];

            if (! result.isObject())
                return answer;

            put (result, "instructions",
                 result["instructions"].toString()
                   + "\n\nSeveral shows can be open in Go.dot at once, each in a window of its own. Every tool works"
                     " on the show whose window was last in front; godot_shows lists the open shows, and any tool"
                     " given a show's name as `show` works on that one instead. Say which show you changed when"
                     " more than one is open.");
            return serialise (parsed);
        }

        struct QuietLog final : sc::MCPLogSink
        {
            void logInfo (const juce::String&) override {}
            void logRequest (const juce::String&, const juce::String&, const juce::String&, int) override {}
            void logResponse (const juce::String&, const juce::String&, const juce::String&, int) override {}
            void logError (const juce::String&) override {}
        };

        //  As long as a show's own answer may take (AgentServer: a command waits for its tick).
        constexpr int answerWaitMs = 30000;
    }

    //==========================================================================
    struct AgentHub::Parts
    {
        Parts (Shows s, Forward f) : shows (std::move (s)), forward (std::move (f)), transport (log) {}

        Shows shows;
        Forward forward;
        QuietLog log;
        sc::MCPTransport transport;
    };

    AgentHub::AgentHub (Shows shows, Forward forward)
        : parts (std::make_unique<Parts> (std::move (shows), std::move (forward)))
    {
        parts->transport.setRequestHandler ([this] (const juce::String& body, const sc::RequestContext& context)
        {
            return text (handle (utf8 (body), utf8 (context.protocolVersionHeader)));
        });
    }

    AgentHub::~AgentHub()
    {
        stop();
    }

    std::string AgentHub::handle (const std::string& body, const std::string& protocolVersion)
    {
        const auto shows = parts->shows();
        auto request = juce::JSON::parse (text (body));

        //  Not a request this hub can read: the show in front says what is wrong with it.
        const auto method = request.isObject() ? request["method"].toString() : juce::String();
        const auto id = request.isObject() ? request["id"] : juce::var();
        const auto expectsAnswer = request.isObject() && request.getDynamicObject()->hasProperty ("id");

        const HubShow* target = nullptr;
        auto forwarded = body;

        if (method == "tools/call")
        {
            const auto params = request["params"];

            if (params["name"].toString() == "godot_shows")
            {
                const auto* front = inFront (shows);
                juce::Array<juce::var> list;

                for (const auto& show : shows)
                {
                    auto entry = object();
                    put (entry, "name", text (show.name));
                    put (entry, "folder", text (show.folder));
                    put (entry, "inFront", &show == front);
                    list.add (entry);
                }

                auto payload = object();
                put (payload, "shows", list);

                if (shows.empty())
                    put (payload, "note", "No show is open in Go.dot with its AI Agent switch on.");

                return toolAnswer (id, payload, false);
            }

            //  A show named: routed there, and the word taken off before the show sees it.
            if (auto arguments = params["arguments"]; arguments.isObject() && arguments.hasProperty (showArgument))
            {
                const auto wanted = utf8 (arguments[showArgument].toString());
                arguments.getDynamicObject()->removeProperty (showArgument);
                forwarded = serialise (request);

                if (! wanted.empty())
                {
                    target = named (shows, wanted);

                    if (target == nullptr)
                        return toolAnswer (id, juce::var (text ("No open show is called \"" + wanted
                                                                 + "\". Open with the AI Agent switch on: "
                                                                 + namesOf (shows) + ".")),
                                           true);
                }
            }
        }

        if (target == nullptr)
            target = inFront (shows);

        if (target == nullptr)
            return expectsAnswer ? errorAnswer (id, -32000, "No show is open in Go.dot with its AI Agent switch on."
                                                            " Open one and turn the switch on in Show settings,"
                                                            " AI Agent.")
                                 : std::string();

        const auto answer = parts->forward (target->port, forwarded, protocolVersion);

        if (! answer.has_value())
            return expectsAnswer ? errorAnswer (id, -32000, "The show " + target->name + " did not answer.")
                                 : std::string();

        if (method == "tools/list")
            return withShows (*answer);

        if (method == "initialize")
            return withShowsSaid (*answer);

        return *answer;
    }

    bool AgentHub::start (int port)
    {
        return parts->transport.isRunning() || parts->transport.start (port, true);
    }

    void AgentHub::stop()
    {
        if (parts->transport.isRunning())
            parts->transport.stop();
    }

    bool AgentHub::isRunning() const
    {
        return parts->transport.isRunning();
    }

    std::optional<std::string> AgentHub::post (int port, const std::string& body, const std::string& protocolVersion)
    {
        juce::String headers = "Content-Type: application/json\r\nAccept: application/json, text/event-stream\r\n";

        if (! protocolVersion.empty())
            headers << "MCP-Protocol-Version: " << text (protocolVersion) << "\r\n";

        int status = 0;
        const auto url = juce::URL ("http://127.0.0.1:" + juce::String (port) + "/mcp").withPOSTData (text (body));
        const auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inPostData)
                               .withExtraHeaders (headers)
                               .withConnectionTimeoutMs (answerWaitMs)
                               .withStatusCode (&status);

        auto stream = url.createInputStream (options);

        if (stream == nullptr || status == 0)
            return std::nullopt;

        return utf8 (stream->readEntireStreamAsString());
    }

    //==========================================================================
    bool hubIsRunning()
    {
        juce::InterProcessLock probe (hubLockName);

        if (probe.enter (0))
        {
            probe.exit();
            return false;
        }

        return true;
    }

    std::vector<HubShow> offeredShows (const juce::File& entries)
    {
        std::vector<HubShow> out;

        for (const auto& other : app::OpenShow::othersOpen (entries))
        {
            if (other.agentPort <= 0)
                continue;

            HubShow show;
            show.name = utf8 (other.show.getFileName());
            show.folder = utf8 (other.show.getFullPathName());
            show.port = other.agentPort;
            show.inFrontAt = other.inFrontAt;
            out.push_back (show);
        }

        return out;
    }

    int runAgentHub (int port, const juce::File& entries, int idleSeconds)
    {
        juce::InterProcessLock lock (hubLockName);

        //  Another hub has the address: nothing for this one to do.
        if (! lock.enter (0))
            return 0;

        AgentHub hub ([entries] { return offeredShows (entries); }, &AgentHub::post);

        if (! hub.start (port))
        {
            lock.exit();
            return 3;
        }

        auto idleSince = std::chrono::steady_clock::now();

        for (;;)
        {
            std::this_thread::sleep_for (std::chrono::seconds (1));

            const auto now = std::chrono::steady_clock::now();

            if (! offeredShows (entries).empty())
                idleSince = now;
            else if (now - idleSince >= std::chrono::seconds (idleSeconds))
                break;
        }

        hub.stop();
        lock.exit();
        return 0;
    }
}

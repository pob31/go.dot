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

#include <wfg/engine/mcp/AgentServer.h>
#include <wfg/engine/mcp/AgentGuide.h>

#include <wfg/engine/Engine.h>
#include <wfg/engine/command/AgentRules.h>
#include <wfg/engine/command/Answer.h>
#include <wfg/engine/command/CommandClass.h>

#include <spatcore/control/mcp/MCPDispatcher.h>
#include <spatcore/control/mcp/MCPTransport.h>

#include <algorithm>
#include <chrono>
#include <limits>
#include <map>
#include <set>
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

        juce::var object()
        {
            return juce::var (new juce::DynamicObject());
        }

        void put (juce::var& target, const char* key, const juce::var& value)
        {
            target.getDynamicObject()->setProperty (key, value);
        }

        juce::var valueToVar (const osc::Value& v)
        {
            if (v.isString())  return text (v.getString());
            if (v.isBool())    return v.getBool();
            if (v.isInt32())   return v.getInt32();
            if (v.isInt64())   return static_cast<juce::int64> (v.getInt64());
            if (v.isNumber())  return v.asDouble();
            return juce::String::charToString (static_cast<juce::juce_wchar> (v.typeTag()));
        }

        juce::var valuesToVar (const std::vector<osc::Value>& values)
        {
            juce::Array<juce::var> out;

            for (const auto& v : values)
                out.add (valueToVar (v));

            return out;
        }

        const char* kindWord (tree::Kind k)
        {
            switch (k)
            {
                case tree::Kind::container: return "container";
                case tree::Kind::state:     return "value";
                case tree::Kind::event:     return "event";
            }
            return "container";
        }

        const char* accessWord (tree::Access a)
        {
            switch (a)
            {
                case tree::Access::none:      return "";
                case tree::Access::read:      return "read";
                case tree::Access::write:     return "write";
                case tree::Access::readWrite: return "read-write";
            }
            return "";
        }

        /*  WHAT A NODE IS FOR, said to an agent (2026-12-01). The parameter
            table's `plain` line where it has one - the value said for somebody
            running a show, which is who an agent is helping - and otherwise
            the table's `description`, which is written for the people who
            build Go.dot and holds the reasons for the design. With `detail`,
            that design note comes as well, beside the plain line. */
        juce::var describeNode (const tree::Node& node, bool withDescription, bool withDetail = false,
                                std::set<std::string>* said = nullptr)
        {
            auto entry = object();
            put (entry, "address", text (node.address));
            put (entry, "kind", kindWord (node.kind));

            if (node.access != tree::Access::none)
                put (entry, "access", accessWord (node.access));

            if (! node.typeTags.empty())
                put (entry, "type", text (node.typeTags));

            if (node.kind == tree::Kind::state)
                put (entry, "value", valuesToVar (node.values));

            if (withDescription)
            {
                const auto& plain = node.plain();
                const auto& designNote = node.description();
                const auto& words = ! plain.empty() ? plain : designNote;

                /*  ONCE PER ANSWER (2026-12-01): twelve cues' `kind` carried the
                    same paragraph twelve times. The first value of its kind
                    says it; the rest are the same value on another cue. */
                const auto firstTime = said == nullptr || said->insert (words).second;

                if (! words.empty() && firstTime)
                {
                    put (entry, "description", text (words));

                    if (withDetail && ! plain.empty() && ! designNote.empty())
                        put (entry, "detail", text (designNote));
                }
            }

            return entry;
        }

        /*  How far below `root` an address is: 0 for the root itself, 1 for
            a child, and -1 for one not under it at all. */
        int depthBelow (const std::string& address, const std::string& root)
        {
            if (address == root)
                return 0;

            const auto prefix = root == "/" ? std::string ("/") : root + "/";

            if (address.compare (0, prefix.size(), prefix) != 0)
                return -1;

            return 1 + static_cast<int> (std::count (address.begin() + static_cast<std::ptrdiff_t> (prefix.size()),
                                                     address.end(), '/'));
        }

        std::string lower (std::string s)
        {
            std::transform (s.begin(), s.end(), s.begin(),
                            [] (unsigned char c) { return static_cast<char> (std::tolower (c)); });
            return s;
        }

        /*  A tool argument, JSON, as the OSC value a command is given. The
            registry coerces within the numbers and refuses the rest, so only
            the JSON kinds need telling apart here. */
        std::optional<osc::Value> toValue (const juce::var& v)
        {
            if (v.isBool())
                return osc::Value::boolean (static_cast<bool> (v));

            if (v.isInt() || v.isInt64())
            {
                const auto n = static_cast<juce::int64> (v);

                if (n >= std::numeric_limits<std::int32_t>::min() && n <= std::numeric_limits<std::int32_t>::max())
                    return osc::Value::int32 (static_cast<std::int32_t> (n));

                return osc::Value::int64 (n);
            }

            if (v.isDouble())
                return osc::Value::float64 (static_cast<double> (v));

            if (v.isString())
                return osc::Value::string (v.toString().toStdString());

            return std::nullopt;
        }

        juce::var schema (const char* json)
        {
            return juce::JSON::parse (json);
        }

        struct QuietLog final : sc::MCPLogSink
        {
            void logInfo (const juce::String&) override {}
            void logRequest (const juce::String&, const juce::String&, const juce::String&, int) override {}
            void logResponse (const juce::String&, const juce::String&, const juce::String&, int) override {}
            void logError (const juce::String&) override {}
        };

        /*  The agent's history is the show document's (MCP.1), not spatcore's
            change records: nothing to hook here. */
        struct NoUndoHooks final : sc::MCPUndoHooks
        {
            void onNewStateModifyingRecord() override {}
            juce::Array<juce::var> drainPendingNotifications() override { return {}; }
        };

        constexpr std::size_t readLimit = 400;
    }

    //==========================================================================
    struct AgentServer::Parts
    {
        Parts (AgentServer& o, Engine& e, SnapshotSource s, std::string version, AgentKnowledge k)
            : owner (o), engine (e), snapshots (std::move (s)), knowledge (std::move (k)),
              resources (guideResources (knowledge.pages)),
              prompts (guidePromptEntries()),
              dispatcher ({ "Go.dot", text (version), text (welcomeText()) },
                          tools, records, undo, resources, prompts, tier, log),
              transport (log)
        {
            dispatcher.setHandlerThread (sc::MCPDispatcher::HandlerThread::callerThread);
            dispatcher.setToolExecutionTimeoutMs (answerWaitMs + 1000);
            tier.setAIEnabled (true);
            registerTools();
            transport.setRequestHandler ([this] (const juce::String& body, const sc::RequestContext& context)
                                         { return dispatcher.handleRequest (body, context); });
        }

        static std::vector<sc::ResourceEntry> guideResources (const std::vector<GuidePage>& windowPages)
        {
            std::vector<sc::ResourceEntry> out;
            auto pages = guidePages();
            pages.insert (pages.end(), windowPages.begin(), windowPages.end());

            for (const auto& page : pages)
            {
                sc::ResourceEntry e;
                e.uri = text (page.uri);
                e.name = text (page.name);
                e.description = text (page.description);
                e.mimeType = "text/markdown";
                e.text = text (page.body);
                out.push_back (std::move (e));
            }

            return out;
        }

        static std::vector<sc::PromptEntry> guidePromptEntries()
        {
            std::vector<sc::PromptEntry> out;

            for (const auto& recipe : guidePrompts())
            {
                sc::PromptEntry e;
                e.name = text (recipe.name);
                e.description = text (recipe.description);
                e.templateBody = text (recipe.body);
                out.push_back (std::move (e));
            }

            return out;
        }

        void registerTools();
        sc::ToolResult read (const juce::var& args);
        sc::ToolResult find (const juce::var& args);
        sc::ToolResult commands (const juce::var& args);
        sc::ToolResult run (const juce::var& args);
        sc::ToolResult check (const juce::var& args);

        /** Whether the show is locked, as last published. */
        bool showLocked() const
        {
            const auto snapshot = snapshots();
            const auto* node = snapshot != nullptr ? snapshot->find ("/godot/document/locked") : nullptr;
            return node != nullptr && ! node->values.empty() && node->values.front().isBool() && node->values.front().getBool();
        }

        std::string notNow() const
        {
            return owner.refusal ? owner.refusal() : std::string {};
        }

        AgentServer& owner;
        Engine& engine;
        SnapshotSource snapshots;
        AgentKnowledge knowledge;

        QuietLog log;
        NoUndoHooks undo;
        sc::MCPToolRegistry tools;
        sc::MCPChangeRecordBuffer records;
        sc::MCPResourceRegistry resources;
        sc::MCPPromptRegistry prompts;
        sc::MCPTierEnforcement tier;
        sc::MCPDispatcher dispatcher;
        sc::MCPTransport transport;
    };

    void AgentServer::Parts::registerTools()
    {
        const auto add = [this] (const char* name, const char* description, const char* inputSchema,
                                 sc::ToolResult (Parts::* handler) (const juce::var&))
        {
            sc::ToolDescriptor d;
            d.name = name;
            d.description = description;
            d.inputSchema = schema (inputSchema);
            d.tier = 1;
            d.handler = [this, handler] (const juce::var& args, sc::ChangeRecord*) { return (this->*handler) (args); };
            tools.registerTool (std::move (d));
        };

        add ("godot_read",
             "Reads Go.dot's parameter tree under an address, to a depth: each node's address, kind (container,"
             " value, event), access, OSC type, value and what it is for. /godot is the show: /godot/list/<id>"
             " the cue lists, /godot/cue/<id> the cues, /godot/bus/<id> the outputs, /godot/document the file and"
             " its undo, /godot/engine the engine. Depth 1 lists the children; ask deeper under one of them. At"
             " most 400 nodes come back; narrow the address when it says truncated. A value somebody can set that is"
             " still at its default is left out and counted (leftAtDefault) - a sound cue's untouched EQ, curves and"
             " waits - unless `all` is given; names, numbers, what a value points at, and everything Go.dot works out"
             " for itself are always there. Each description is given once, on the first value it is about.",
             R"({"type":"object","properties":{
                  "address":{"type":"string","description":"Where to start, e.g. /godot or /godot/cue/B3N8R5TW. Default /godot."},
                  "depth":{"type":"integer","minimum":0,"maximum":8,"description":"Levels below the address. Default 1."},
                  "all":{"type":"boolean","description":"Also the values still at their default. Default false."},
                  "descriptions":{"type":"boolean","description":"Include what each node is for. Default true."},
                  "detail":{"type":"boolean","description":"Also the design note behind each value, written for the people who build Go.dot: why it works the way it does. Default false."}}})",
             &Parts::read);

        add ("godot_find",
             "Finds nodes of Go.dot's tree whose address, value or description holds a word, case ignored - a"
             " cue by its name or number (/godot/cue/<id>/name, /number), an output by its name, the node that"
             " sets something by a word of what it is for. Each description is given once, on the first value it"
             " is about.",
             R"({"type":"object","required":["text"],"properties":{
                  "text":{"type":"string","description":"The word or words to look for."},
                  "under":{"type":"string","description":"Only under this address. Default /godot."},
                  "limit":{"type":"integer","minimum":1,"maximum":200,"description":"At most this many. Default 50."}}})",
             &Parts::find);

        add ("godot_commands",
             "Lists Go.dot's named commands: each one's parameters (name, OSC type, optional, variadic), its"
             " class and whether you may give it now. read and edit are yours; run (GO, stops, the standby, a"
             " fire) only while the operator has opened the switch that lets an agent run the show; operator,"
             " machine and engine never. With no filter, a summary: each class, whether you may use it, and the"
             " names of the commands you may give; give a class or a word for those commands' parameters and what"
             " each does.",
             R"({"type":"object","properties":{
                  "match":{"type":"string","description":"Only commands whose name or description holds this, case ignored."},
                  "class":{"type":"string","enum":["read","edit","run","operator","machine","engine"]},
                  "details":{"type":"boolean","description":"Include descriptions. Default: true when filtered."}}})",
             &Parts::commands);

        add ("godot_run",
             "Gives Go.dot one named command, as a click or a tablet would, and answers with what happened:"
             " applied, with its arguments as applied - the identifier of a cue or list just made is there - or"
             " refused with its reason. Arguments in the order godot_commands lists them; numbers as numbers,"
             " text as text, true/false for T. Your edits go on your own history, apart from the operator's:"
             " /godot/document/agentSteps lists them, and agent.undo with a step's number takes one back.",
             R"({"type":"object","required":["command"],"properties":{
                  "command":{"type":"string","description":"The command's name, e.g. cue.create, node.set, agent.undo."},
                  "args":{"type":"array","items":{"type":["string","number","boolean"]},"description":"Its arguments, in order."}}})",
             &Parts::run);

        add ("godot_check",
             "Says what the show lacks, as Go.dot's own window warns of it: a sound file that is missing, no audio"
             " interface, an output with nowhere to go, a device that does not answer. Each comes with where in the"
             " window it is put right - a page of Show settings, or a menu - and the cues it is about. Call it"
             " before a rehearsal, when something does not play, or when teaching somebody their first show.",
             R"({"type":"object","properties":{}})",
             &Parts::check);
    }

    //==========================================================================
    sc::ToolResult AgentServer::Parts::read (const juce::var& args)
    {
        auto root = args.getProperty ("address", "/godot").toString().toStdString();

        while (root.size() > 1 && root.back() == '/')
            root.pop_back();

        const auto depth = juce::jlimit (0, 8, static_cast<int> (args.getProperty ("depth", 1)));
        const auto withDescriptions = static_cast<bool> (args.getProperty ("descriptions", true));
        const auto withDetail = static_cast<bool> (args.getProperty ("detail", false));
        const auto everything = static_cast<bool> (args.getProperty ("all", false));

        const auto snapshot = snapshots();

        if (snapshot == nullptr)
            return sc::ToolResult::error ("not_ready", "The show is not loaded yet.");

        std::vector<const tree::Node*> found;
        std::size_t more = 0, leftAtDefault = 0;
        auto anything = false;

        for (const auto* node : snapshot->all())
        {
            const auto below = depthBelow (node->address, root);

            if (below < 0 || below > depth)
                continue;

            anything = true;

            /*  LEFT AS IT CAME (2026-12-01): a value somebody can set, still at
                its default, is not what an agent came to read - a sound cue
                has ninety of them - unless it asked for one by its address.
                A name and a number are kept even empty (an unnamed cue is
                what a check is for), and so is what a value points at (a fade
                with no target, a cue with no output). */
            if (! everything && below > 0 && node->atDefault())
            {
                const auto slash = node->address.rfind ('/');
                const auto name = node->address.substr (slash + 1);

                if (name != "name" && name != "number" && node->about().refers.empty())
                {
                    ++leftAtDefault;
                    continue;
                }
            }

            if (found.size() < readLimit)
                found.push_back (node);
            else
                ++more;
        }

        if (! anything)
            return sc::ToolResult::error ("not_found", text ("Nothing in the tree at " + root + "."));

        std::sort (found.begin(), found.end(),
                   [] (const tree::Node* a, const tree::Node* b) { return a->address < b->address; });

        juce::Array<juce::var> nodes;
        std::set<std::string> said;

        for (const auto* node : found)
            nodes.add (describeNode (*node, withDescriptions, withDetail, &said));

        auto result = object();
        put (result, "nodes", nodes);

        if (more > 0)
        {
            put (result, "truncated", true);
            put (result, "notShown", static_cast<int> (more));
        }

        if (leftAtDefault > 0)
            put (result, "leftAtDefault", static_cast<int> (leftAtDefault));

        return sc::ToolResult::ok (result);
    }

    sc::ToolResult AgentServer::Parts::find (const juce::var& args)
    {
        const auto wanted = lower (args.getProperty ("text", "").toString().toStdString());

        if (wanted.empty())
            return sc::ToolResult::error ("bad_arguments", "Give text to look for.");

        auto under = args.getProperty ("under", "/godot").toString().toStdString();

        while (under.size() > 1 && under.back() == '/')
            under.pop_back();

        const auto limit = static_cast<std::size_t> (juce::jlimit (1, 200, static_cast<int> (args.getProperty ("limit", 50))));
        const auto snapshot = snapshots();

        if (snapshot == nullptr)
            return sc::ToolResult::error ("not_ready", "The show is not loaded yet.");

        juce::Array<juce::var> nodes;
        std::size_t more = 0;
        std::set<std::string> said;

        for (const auto* node : snapshot->all())
        {
            if (depthBelow (node->address, under) < 0)
                continue;

            bool hit = lower (node->address).find (wanted) != std::string::npos
                    || lower (node->plain()).find (wanted) != std::string::npos
                    || lower (node->description()).find (wanted) != std::string::npos;

            for (const auto& v : node->values)
                if (! hit && v.isString() && lower (v.getString()).find (wanted) != std::string::npos)
                    hit = true;

            if (! hit)
                continue;

            if (static_cast<std::size_t> (nodes.size()) < limit)
                nodes.add (describeNode (*node, true, false, &said));
            else
                ++more;
        }

        auto result = object();
        put (result, "nodes", nodes);

        if (more > 0)
            put (result, "notShown", static_cast<int> (more));

        return sc::ToolResult::ok (result);
    }

    sc::ToolResult AgentServer::Parts::commands (const juce::var& args)
    {
        const auto match = lower (args.getProperty ("match", "").toString().toStdString());
        const auto onlyClass = args.getProperty ("class", "").toString().toStdString();
        const auto filtered = ! match.empty() || ! onlyClass.empty();
        const auto details = static_cast<bool> (args.getProperty ("details", filtered));
        const auto runOpen = owner.isRunAllowed();
        const auto locked = showLocked();

        const auto allowedWord = [runOpen, locked] (const std::string& word)
        {
            return word == "run" && ! runOpen ? "when the operator opens the run switch"
                 : word == "edit" && locked   ? "when the operator unlocks the show"
                                              : "yes";
        };

        /*  UNFILTERED, A SUMMARY (2026-12-01): every command with its
            parameters came to two hundred and thirty entries, most of them the
            engine's own or the operator's and never an agent's to give. Each
            class says whether it is yours and, when it is, the names in it;
            the rest are counted. `class` or `match` is where the parameters
            are. */
        if (! filtered)
        {
            std::map<std::string, juce::Array<juce::var>> names;
            std::map<std::string, int> counts;

            for (const auto& command : engine.commands().all())
            {
                const auto kind = commandClassOf (command.name);
                const auto word = kind.has_value() ? std::string (commandClassWord (*kind)) : std::string ("none");

                ++counts[word];

                if (kind.has_value() && agentMayEver (*kind))
                    names[word].add (text (command.name));
            }

            juce::Array<juce::var> classes;

            for (const auto* word : { "read", "edit", "run", "operator", "machine", "engine", "none" })
            {
                if (counts.count (word) == 0)
                    continue;

                const auto kind = std::string (word);
                auto entry = object();
                put (entry, "class", word);
                put (entry, "count", counts[kind]);

                if (names.count (kind) > 0)
                {
                    put (entry, "allowed", allowedWord (kind));
                    put (entry, "commands", names[kind]);
                }
                else
                {
                    put (entry, "allowed", "never");
                }

                classes.add (entry);
            }

            auto result = object();
            put (result, "classes", classes);
            put (result, "runSwitchOpen", runOpen);
            put (result, "showLocked", locked);
            put (result, "next", "Give class (read, edit or run) or a word as match for those commands' parameters and"
                                 " what each does.");
            return sc::ToolResult::ok (result);
        }

        juce::Array<juce::var> list;

        for (const auto& command : engine.commands().all())
        {
            const auto kind = commandClassOf (command.name);
            const auto word = kind.has_value() ? std::string (commandClassWord (*kind)) : std::string ("none");

            if (! onlyClass.empty() && word != onlyClass)
                continue;

            if (! match.empty()
                  && lower (command.name).find (match) == std::string::npos
                  && lower (command.description).find (match) == std::string::npos)
                continue;

            juce::Array<juce::var> params;

            for (const auto& p : command.params)
            {
                auto param = object();
                put (param, "name", text (p.name));
                put (param, "type", juce::String::charToString (static_cast<juce::juce_wchar> (p.typeTag)));

                if (p.optional)
                    put (param, "optional", true);

                if (p.variadic)
                    put (param, "variadic", true);

                params.add (param);
            }

            auto entry = object();
            put (entry, "name", text (command.name));
            put (entry, "params", params);
            put (entry, "class", text (word));

            const auto may = kind.has_value() && agentMayEver (*kind);
            put (entry, "allowed", may ? allowedWord (word) : "never");

            if (details)
                put (entry, "description", text (command.description));

            list.add (entry);
        }

        auto result = object();
        put (result, "commands", list);
        put (result, "runSwitchOpen", runOpen);
        put (result, "showLocked", locked);
        return sc::ToolResult::ok (result);
    }

    sc::ToolResult AgentServer::Parts::run (const juce::var& args)
    {
        if (const auto why = notNow(); ! why.empty())
            return sc::ToolResult::error ("not_now", text (why));

        const auto name = args.getProperty ("command", "").toString().toStdString();
        const auto* command = engine.commands().find (name);

        if (command == nullptr)
            return sc::ToolResult::error ("unknown-command",
                                          text ("There is no command " + name + ". godot_commands lists them."));

        std::vector<osc::Value> values;

        if (const auto* given = args.getProperty ("args", juce::var()).getArray())
            for (const auto& v : *given)
            {
                auto value = toValue (v);

                if (! value.has_value())
                    return sc::ToolResult::error ("bad_arguments",
                                                  "Arguments are numbers, text or true/false - no lists or objects.");

                values.push_back (std::move (*value));
            }

        if (const auto refused = agentRefusal (*command, values, owner.isRunAllowed(), showLocked()))
            return sc::ToolResult::error (text (refused->code), text (refused->sentence));

        auto answer = std::make_shared<Answer>();

        Event event;
        event.origin = agentOrigin;
        event.command = name;
        event.args = std::move (values);
        event.answer = answer;
        engine.submit (std::move (event));

        const auto record = answer->waitFor (std::chrono::milliseconds (answerWaitMs));

        if (! record.has_value())
            return sc::ToolResult::error ("no_answer",
                                          "Go.dot did not apply the command in time; it may still apply. Read"
                                          " /godot/engine/lastError and the tree before trying again.");

        /*  AND SEEN: the record is posted on the tick that applied it, and the
            snapshot every read comes from is published after that tick. An
            agent that reads straight after its answer must find what its
            command did, so the answer waits - briefly, on this worker - for a
            snapshot of that tick or later. */
        for (int waited = 0; waited < answerWaitMs; waited += 2)
        {
            if (const auto seen = snapshots(); seen != nullptr && seen->tick() >= record->tick)
                break;

            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        }

        if (record->kind != LogRecord::Kind::applied)
        {
            auto sentence = name + " was refused: " + record->reason;

            if (! record->detail.empty())
                sentence += " - " + record->detail;

            return sc::ToolResult::error (text (record->reason), text (sentence));
        }

        auto result = object();
        put (result, "applied", true);
        put (result, "command", text (name));
        put (result, "args", valuesToVar (record->args));
        return sc::ToolResult::ok (result);
    }

    sc::ToolResult AgentServer::Parts::check (const juce::var&)
    {
        const auto snapshot = snapshots();

        if (snapshot == nullptr)
            return sc::ToolResult::error ("not_ready", "The show is not loaded yet.");

        if (! knowledge.problems)
            return sc::ToolResult::error ("no_window",
                                          "This Go.dot runs without its window, which is what knows its warnings."
                                          " Read /godot/engine and /godot/document instead.");

        juce::Array<juce::var> problems;

        for (const auto& problem : knowledge.problems (*snapshot))
        {
            auto entry = object();
            put (entry, "where", text (problem.where.empty() ? std::string ("the cue itself") : problem.where));
            put (entry, "word", text (problem.word));
            put (entry, "sentence", text (problem.sentence));

            if (! problem.cues.empty())
            {
                juce::Array<juce::var> cues;

                for (const auto& cue : problem.cues)
                    cues.add (text (cue));

                put (entry, "cues", cues);
            }

            problems.add (entry);
        }

        auto result = object();
        put (result, "problems", problems);

        if (problems.isEmpty())
            put (result, "said", "Nothing missing: the window shows no warning.");

        return sc::ToolResult::ok (result);
    }

    //==========================================================================
    AgentServer::AgentServer (Engine& engine, SnapshotSource snapshots, std::string version, AgentKnowledge knowledge)
        : parts (std::make_unique<Parts> (*this, engine, std::move (snapshots), std::move (version),
                                          std::move (knowledge)))
    {
    }

    AgentServer::~AgentServer()
    {
        stop();
    }

    bool AgentServer::start (int port)
    {
        return parts->transport.isRunning() || parts->transport.start (port, true);
    }

    void AgentServer::stop()
    {
        if (parts->transport.isRunning())
            parts->transport.stop();
    }

    bool AgentServer::isRunning() const
    {
        return parts->transport.isRunning();
    }

    int AgentServer::port() const
    {
        return parts->transport.getBoundPort();
    }

    std::string AgentServer::handle (const std::string& body)
    {
        return parts->dispatcher.handleRequest (text (body), sc::RequestContext {}).toStdString();
    }
}

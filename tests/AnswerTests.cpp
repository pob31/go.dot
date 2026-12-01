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
    What became of a command, handed back to the one who asked (namespace draft
    §159, BOB): the record as the log has it - applied with its arguments as
    applied, or refused with its reason and detail - and a waiter that gives up
    rather than holding anything up.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/Engine.h>
#include <wfg/engine/command/Answer.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/ShowDocument.h>

#include <chrono>
#include <memory>
#include <thread>

using namespace wfg;

namespace
{
    Event askedBy (const std::string& command, std::vector<osc::Value> args,
                   std::shared_ptr<Answer> answer)
    {
        Event event;
        event.origin = "mcp:127.0.0.1:50123";
        event.command = command;
        event.args = std::move (args);
        event.answer = std::move (answer);
        return event;
    }
}

TEST_CASE ("answer: an applied command answers with its arguments as applied")
{
    Engine engine;
    doc::ShowDocument document;
    engine.log().openInMemory ({});
    doc::registerDocumentCommands (engine.commands(), document);

    auto answer = std::make_shared<Answer>();
    REQUIRE (engine.submit (askedBy ("list.create", { osc::Value::string ("Main") }, answer)));

    // Nothing yet: the tick has not run.
    CHECK_FALSE (answer->waitFor (std::chrono::milliseconds (1)).has_value());

    engine.processTick (1);

    const auto record = answer->waitFor (std::chrono::milliseconds (1));
    REQUIRE (record.has_value());
    CHECK (record->kind == LogRecord::Kind::applied);
    CHECK (record->command == "list.create");
    REQUIRE (record->args.size() >= 2);
    CHECK (doc::Id::isValid (record->args[1].getString()));   // the identifier the engine drew
}

TEST_CASE ("answer: a refused command answers with its reason, and one nobody knows too")
{
    Engine engine;
    doc::ShowDocument document;
    engine.log().openInMemory ({});
    doc::registerDocumentCommands (engine.commands(), document);

    auto refused = std::make_shared<Answer>();
    auto unknown = std::make_shared<Answer>();
    REQUIRE (engine.submit (askedBy ("object.delete", { osc::Value::string ("ZZZZZZZZ") }, refused)));
    REQUIRE (engine.submit (askedBy ("no.such.command", {}, unknown)));
    engine.processTick (1);

    const auto first = refused->waitFor (std::chrono::milliseconds (1));
    REQUIRE (first.has_value());
    CHECK (first->kind == LogRecord::Kind::rejected);
    CHECK (first->reason == "unknown-id");

    const auto second = unknown->waitFor (std::chrono::milliseconds (1));
    REQUIRE (second.has_value());
    CHECK (second->reason == "unknown-command");
}

TEST_CASE ("answer: a waiter on another thread is woken, and one that gave up costs the engine nothing")
{
    Engine engine;
    doc::ShowDocument document;
    engine.log().openInMemory ({});
    doc::registerDocumentCommands (engine.commands(), document);

    auto answer = std::make_shared<Answer>();
    REQUIRE (engine.submit (askedBy ("list.create", { osc::Value::string ("Main") }, answer)));

    std::optional<LogRecord> seen;
    std::thread waiter ([&] { seen = answer->waitFor (std::chrono::seconds (10)); });
    engine.processTick (1);
    waiter.join();
    REQUIRE (seen.has_value());
    CHECK (seen->kind == LogRecord::Kind::applied);

    // Given up on, and dropped by its asker before the tick: the post lands in the event's share.
    {
        auto abandoned = std::make_shared<Answer>();
        REQUIRE (engine.submit (askedBy ("list.create", { osc::Value::string ("Second") }, abandoned)));
        CHECK_FALSE (abandoned->waitFor (std::chrono::milliseconds (0)).has_value());
    }

    CHECK (engine.processTick (2).applied == 1);
}

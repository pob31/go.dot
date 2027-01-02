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
    Undo: one transaction per applied command, and the three things it does not
    undo (namespace draft §14.9).

    TWO PROPERTIES HERE ARE UNUSUAL AND ARE THE REASON THE FILE EXISTS.

    The first is the identifier registry after a delete is taken back. The
    document is self-consistent on its own — JUCE's remove action holds the
    subtree and its undo puts back the same objects with the identifiers they
    had — but `remove` gave every one of those identifiers back to the registry
    on the way out, so the registry is what has to be told. The failure it
    prevents is not the delete: it is the NEXT create, which can be handed an
    identifier a restored cue is already using, and which then fails at the next
    save or the next GO rather than at the gesture anybody would remember
    making.

    The second is the agreement between `toVar` and the reader's hand-written
    copy of its switch. With an UndoManager attached, `ValueTree::setProperty`
    compares through `var::equals`, where "1" == 1, so the day one row's reader
    type drifts from its writer type is the day the first write to that
    attribute is dropped in silence. Nothing in the code enforces the agreement
    and no reviewer can see it in a diff, so it is pinned here.

    UNDO STEPS ARE COUNTED AND ACTIONS NEVER ARE. JUCE refuses to merge an
    action that ADDS a property, and this document omits defaults — an absent
    attribute is its default — so the first write to an attribute a cue does not
    yet carry produces an adding action that never merges with the next. Ten
    writes to one fresh address are one transaction of two actions. The undo
    STEP is the transaction, so that is what is asserted; a case written to the
    action count would be a case that fails on a fresh show and passes on a
    saved one.

    A serialisation surface, so every case here runs under fr_FR as well as C.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/Engine.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>
#include <wfg/engine/cue/UndoStep.h>
#include <wfg/engine/tree/AuthoringCommands.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/Touches.h>
#include <wfg/engine/tree/TreeCommands.h>
#include <wfg/engine/tree/ParameterTree.h>

#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using namespace wfg;

namespace
{
    /*  Engine, document, cue commands and the transaction hook, wired exactly
        as `serve` and `replay` wire them.

        The hook is the point of assembling an engine at all rather than driving
        the document directly: where it fires and what it is handed is half of
        what this file is about, and a case that called `beginTransaction` by
        hand would be testing a call it had made itself. */
    struct Rig
    {
        Rig()
        {
            engine.log().openInMemory ({});

            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

            /*  NO PLAYER, deliberately. A Runner with no audio side moves the
                standby and writes the same log — only the sound is missing,
                which is the configuration `wfg replay` runs in and is exactly
                enough to ask whether a GO puts anything on the stack. */
            runner.setSamplesPerTick (960);

            engine.setBeforeApply ([this] (const Command& appliedCommand,
                                           const Event& submitted,
                                           const std::vector<osc::Value>& coerced,
                                           std::int64_t tickIndex)
                                   {
                                       document.beginTransaction (appliedCommand.name, tickIndex,
                                                                  submitted.origin, coerced);
                                   });
        }

        /*  One command through the engine, from a named origin. Two functions
            rather than one with a default, because coalescing is keyed on the
            origin and a case about it should have to say which. */
        Engine::TickResult applyFrom (std::int64_t tick, const std::string& from,
                                      const std::string& command,
                                      std::vector<osc::Value> args = {})
        {
            REQUIRE (engine.submit (from, command, std::move (args)));
            return engine.processTick (tick);
        }

        /** The same, from the command line, which is most cases. */
        Engine::TickResult apply (std::int64_t tick, const std::string& command,
                                  std::vector<osc::Value> args = {})
        {
            return applyFrom (tick, std::string (origin::cli), command, std::move (args));
        }

        /*  The transaction Undo would unmake, READ AND NOT POPPED, so that a
            case can ask what the top of the stack is without changing it. It is
            also exactly what `/godot/document/undoName` publishes. */
        std::string undoName() const
        {
            return document.history (doc::UndoDomain::document)
                       .getUndoDescription().toStdString();
        }

        bool canUndo() const
        {
            return document.history (doc::UndoDomain::document).canUndo();
        }

        /*  HOW MANY STEPS THE STACK HOLDS, by taking all of them. Destructive,
            and named so, because there is no non-destructive way to ask JUCE
            and a case that wants the number is finished with the document. */
        int drainUndoSteps()
        {
            int steps = 0;

            while (document.undo (doc::UndoDomain::document).has_value())
                ++steps;

            return steps;
        }

        /** One argument of the most recent record, as it was APPLIED. */
        std::string lastAppliedArg (std::size_t index)
        {
            const auto parsed = LogFile::parse (engine.log().contents());

            REQUIRE (! parsed.records.empty());

            const auto& last = parsed.records.back();

            REQUIRE (last.kind == LogRecord::Kind::applied);
            REQUIRE (last.args.size() > index);

            return last.args[index].getString();
        }

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds { doc::IdRegistry::withSeed (11) };
        cue::Runner runner { document, runs, runIds, focus };
    };

    osc::Value text (const std::string& s) { return osc::Value::string (s); }

    /*  The JUCE type a var is actually holding, as a word, so that a failure
        says "reader int64, writer string" rather than "false". */
    std::string varType (const juce::var& value)
    {
        if (value.isVoid())   return "void";
        if (value.isString()) return "string";
        if (value.isBool())   return "bool";
        if (value.isInt())    return "int";
        if (value.isInt64())  return "int64";
        if (value.isDouble()) return "double";

        return "other";
    }

    const std::string mainList = "7K2QM9X4";
    const std::string firstCue = "B3N8R5TW";
    const std::string theGroup = "D9FH2JKA";
    const std::string inGroupA = "E4GP6QSC";
    const std::string inGroupB = "F7HR8TVD";
}

//==============================================================================
TEST_CASE ("undo: a value written is taken back, and put back again")
{
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half"),
                                           text (firstCue) }).applied == 1);

    const auto name = "/godot/cue/" + firstCue + "/name";

    /*  Far enough apart that the two writes are two gestures: within the window
        they would be one drag and one step, which is the next case. */
    REQUIRE (rig.apply (10, "node.set", { text (name), text ("House to full") }).applied == 1);
    REQUIRE (rig.apply (200, "node.set", { text (name), text ("Houselights out") }).applied == 1);

    CHECK (rig.document.getAttribute (name) == std::string ("Houselights out"));

    /*  The name of the transaction Undo would unmake is the command that made
        it — which is what a client puts after the word "Undo". */
    CHECK (rig.undoName() == "node.set");

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (name) == std::string ("House to full"));

    REQUIRE (rig.document.redo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (name) == std::string ("Houselights out"));

    /*  And back through the create, which is its own step named after itself. */
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.undoName() == "cue.create");
}

TEST_CASE ("undo: a curve redrawn is taken back to the curve it was")
{
    /*  A list goes on the history like any other value (PR 5.16a): the door
        stores it through the same `historyFor` a scalar goes through, so a
        curve editor's commit is one step and Undo puts the old drawing back. */
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("fade"), text ("Dip"),
                                           text (firstCue) }).applied == 1);

    const auto points = "/godot/cue/" + firstCue + "/points";

    REQUIRE (rig.apply (10, "node.set", { text (points), text ("0 0 0.5 -30 1 -10") }).applied == 1);
    REQUIRE (rig.apply (200, "node.set", { text (points), text ("0 0 0.25 -40 1 -10") }).applied == 1);

    /*  A drawing that is not a curve is refused, and leaves nothing to undo. */
    CHECK (rig.apply (300, "node.set", { text (points), text ("0 0 1") }).rejected == 1);

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (points) == std::string ("0 0 0.5 -30 1 -10"));

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (points) == std::string (""));

    REQUIRE (rig.document.redo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (points) == std::string ("0 0 0.5 -30 1 -10"));
}

TEST_CASE ("undo: a level lane redrawn is taken back to the lane it was")
{
    /*  Namespace §20.5: one gesture over the waveform is one `node.set` of
        the whole list, and so one step - the curve editor's rule, for a list
        on a media cue rather than a fade. */
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("media"), text ("Bed"),
                                           text (firstCue) }).applied == 1);

    const auto lane = "/godot/cue/" + firstCue + "/levelLane";

    REQUIRE (rig.apply (10, "node.set", { text (lane), text ("2 0 3 -20") }).applied == 1);
    REQUIRE (rig.apply (200, "node.set", { text (lane), text ("2 0 3 -20 8 -20 9 0") }).applied == 1);

    /*  A drawing that is not a lane is refused, and leaves nothing to undo. */
    CHECK (rig.apply (300, "node.set", { text (lane), text ("2 0 3") }).rejected == 1);

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (lane) == std::string ("2 0 3 -20"));

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (lane) == std::string (""));

    REQUIRE (rig.document.redo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (lane) == std::string ("2 0 3 -20"));
}

TEST_CASE ("undo: a send lane redrawn is taken back to the lane it was")
{
    /*  Namespace §28, PX: the level lane's rule on a send - one gesture, one
        `node.set` of the whole list, one step. */
    Rig rig;

    const std::string mix = "SN0000M1";
    const std::string send = "SN0000S1";

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("media"), text ("Bed"),
                                           text (firstCue) }).applied == 1);
    REQUIRE (rig.apply (2, "bus.create", { text ("mix"), osc::Value::int32 (2),
                                           osc::Value::int32 (-1), text (mix) }).applied == 1);
    REQUIRE (rig.apply (3, "send.create", { text (firstCue), text (mix), text (send) }).applied == 1);

    const auto lane = "/godot/send/" + send + "/levelLane";

    REQUIRE (rig.apply (10, "node.set", { text (lane), text ("2 0 3 -20") }).applied == 1);
    REQUIRE (rig.apply (200, "node.set", { text (lane), text ("2 0 3 -20 8 -20 9 0") }).applied == 1);

    /*  A drawing that is not a lane is refused, and leaves nothing to undo. */
    CHECK (rig.apply (300, "node.set", { text (lane), text ("2 0 3") }).rejected == 1);

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (lane) == std::string ("2 0 3 -20"));

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (lane) == std::string (""));

    REQUIRE (rig.document.redo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (rig.document.getAttribute (lane) == std::string ("2 0 3 -20"));
}

TEST_CASE ("undo: a create taken back and put back keeps the identifier it drew")
{
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);

    /*  DRAWN BY THE ENGINE, not supplied, because the property under test is
        that a redo does not draw a second one. The record carries what was
        applied, so the log is where the identifier is read back from. */
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half") }).applied == 1);

    const auto drawn = rig.lastAppliedArg (4);

    REQUIRE (doc::Id::isValid (drawn));
    REQUIRE (rig.document.findById (drawn).isValid());

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("cue.create"));
    CHECK_FALSE (rig.document.findById (drawn).isValid());

    REQUIRE (rig.document.redo (doc::UndoDomain::document) == std::string ("cue.create"));

    /*  THE SAME IDENTIFIER, ALWAYS. It is a property of the object JUCE put
        back, not something the redo went and asked for. */
    REQUIRE (rig.document.findById (drawn).isValid());
    CHECK (rig.document.ids().isTaken (drawn));
    CHECK (rig.document.getAttribute ("/godot/cue/" + drawn + "/name")
             == std::string ("House to half"));
}

TEST_CASE ("undo: a deleted group comes back whole, and no later create can take its identifiers")
{
    /*  THE CASE THAT MATTERS, and the one the black-box driver repeats against
        a shipped binary. `remove` releases every identifier under the node on
        the way out; undo puts the objects back and touches the registry not at
        all, so without the rebuild `findById` answers and `isTaken` says no —
        and the next create can be handed an identifier a restored cue is
        already using. Two objects with one identity fail at the next save or
        the next GO, which is a long way from the gesture that caused it. */
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("group"), text ("Preshow"),
                                           text (theGroup) }).applied == 1);
    REQUIRE (rig.apply (2, "cue.create", { text (theGroup), osc::Value::int32 (0),
                                           text ("memo"), text ("Walk-in"),
                                           text (inGroupA) }).applied == 1);
    REQUIRE (rig.apply (3, "cue.create", { text (theGroup), osc::Value::int32 (1),
                                           text ("memo"), text ("Announce"),
                                           text (inGroupB) }).applied == 1);

    REQUIRE (rig.apply (4, "object.delete", { text (theGroup) }).applied == 1);

    for (const auto& gone : { theGroup, inGroupA, inGroupB })
    {
        CHECK_FALSE (rig.document.findById (gone).isValid());
        CHECK_FALSE (rig.document.ids().isTaken (gone));
    }

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("object.delete"));

    for (const auto& back : { theGroup, inGroupA, inGroupB })
    {
        INFO ("restored " << back);
        CHECK (rig.document.findById (back).isValid());

        /*  The half nothing else would have noticed. `generate` inserts
            whatever it finds free, so an identifier the registry has forgotten
            is free — and this is the assertion that says it has not. */
        CHECK (rig.document.ids().isTaken (back));
    }

    /*  Said again the way a show would find out: a run of creates, none of
        which may be handed one of the three that came back. */
    std::vector<std::string> madeAfterwards;

    for (int n = 0; n < 20; ++n)
    {
        REQUIRE (rig.apply (5 + n, "cue.create", { text (mainList), osc::Value::int32 (0),
                                                   text ("memo"), text ("Extra") }).applied == 1);
        madeAfterwards.push_back (rig.lastAppliedArg (4));
    }

    for (const auto& fresh : madeAfterwards)
    {
        INFO ("created after the undo: " << fresh);
        CHECK (fresh != theGroup);
        CHECK (fresh != inGroupA);
        CHECK (fresh != inGroupB);
    }

    /*  And the restored group is still where it was, with its members in the
        order it had them. */
    CHECK (rig.document.getAttribute ("/godot/cue/" + theGroup + "/name")
             == std::string ("Preshow"));
    CHECK (rig.document.findById (inGroupA).getParent() == rig.document.findById (theGroup));
    CHECK (rig.document.findById (theGroup).indexOf (rig.document.findById (inGroupB)) == 1);
}

TEST_CASE ("undo: a move inside one parent and a move to another both come back")
{
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("First"),
                                           text (firstCue) }).applied == 1);
    REQUIRE (rig.apply (2, "cue.create", { text (mainList), osc::Value::int32 (1),
                                           text ("group"), text ("Preshow"),
                                           text (theGroup) }).applied == 1);
    REQUIRE (rig.apply (3, "cue.create", { text (theGroup), osc::Value::int32 (0),
                                           text ("memo"), text ("Walk-in"),
                                           text (inGroupA) }).applied == 1);

    const auto list = rig.document.findById (mainList);

    SUBCASE ("within one parent")
    {
        REQUIRE (rig.apply (10, "object.move", { text (firstCue), text (mainList),
                                                 osc::Value::int32 (1) }).applied == 1);

        CHECK (list.indexOf (rig.document.findById (firstCue)) == 1);
        CHECK (rig.undoName() == "object.move");

        REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("object.move"));
        CHECK (list.indexOf (rig.document.findById (firstCue)) == 0);

        REQUIRE (rig.document.redo (doc::UndoDomain::document).has_value());
        CHECK (list.indexOf (rig.document.findById (firstCue)) == 1);
    }

    SUBCASE ("and across two, which is two actions in one step")
    {
        REQUIRE (rig.apply (10, "object.move", { text (firstCue), text (theGroup),
                                                 osc::Value::int32 (0) }).applied == 1);

        CHECK (rig.document.findById (firstCue).getParent()
                 == rig.document.findById (theGroup));

        /*  ONE STEP AND NOT TWO, although the door made a remove and an add:
            the step is the transaction, and the transaction is the command. */
        REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("object.move"));

        CHECK (rig.document.findById (firstCue).getParent() == list);
        CHECK (list.indexOf (rig.document.findById (firstCue)) == 0);
        CHECK (rig.document.findById (theGroup).getNumChildren() == 1);
    }
}

TEST_CASE ("undo: several cues moved at once land together in their order, all or none, and come back in one step")
{
    /*  The author, 2026-10-24: "Moving several items into a group in one go
        doesn't work. I have to move them one by one even if several are
        selected when dragging" (namespace draft §111). A list of A, B, C, a
        group G holding X, and D. */
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);

    const auto make = [&rig] (std::int64_t tick, const std::string& parent, int at, const char* kind, const char* name)
    {
        REQUIRE (rig.apply (tick, "cue.create", { text (parent), osc::Value::int32 (at), text (kind), text (name) }).applied == 1);
        return rig.lastAppliedArg (4);
    };

    const auto a = make (1, mainList, 0, "memo", "A");
    const auto b = make (2, mainList, 1, "memo", "B");
    const auto c = make (3, mainList, 2, "memo", "C");
    const auto g = make (4, mainList, 3, "group", "G");
    const auto x = make (5, g, 0, "memo", "X");
    const auto d = make (6, mainList, 4, "memo", "D");

    const auto childrenOf = [&rig] (const std::string& parent)
    {
        std::vector<std::string> ids;

        for (const auto& child : rig.document.findById (parent))
            if (child.hasProperty ("id"))
                ids.push_back (child["id"].toString().toStdString());

        return ids;
    };

    REQUIRE (childrenOf (mainList) == std::vector<std::string> { a, b, c, g, d });

    SUBCASE ("into a group at its first place: together, in the order given, one step")
    {
        REQUIRE (rig.apply (10, "object.moveMany", { text (a + " " + c), text (g), osc::Value::int32 (0) }).applied == 1);
        CHECK (childrenOf (g) == std::vector<std::string> { a, c, x });
        CHECK (childrenOf (mainList) == std::vector<std::string> { b, g, d });
        CHECK (rig.undoName() == "object.moveMany");

        REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("object.moveMany"));
        CHECK (childrenOf (mainList) == std::vector<std::string> { a, b, c, g, d });
        CHECK (childrenOf (g) == std::vector<std::string> { x });
    }

    SUBCASE ("at a group's end")
    {
        REQUIRE (rig.apply (10, "object.moveMany", { text (b + " " + d), text (g),
                                                     osc::Value::int32 (std::numeric_limits<std::int32_t>::max()) }).applied == 1);
        CHECK (childrenOf (g) == std::vector<std::string> { x, b, d });
    }

    SUBCASE ("within their own list, before the member at the position, from above and below it")
    {
        //  Position 4 is D's: A and C go just before it, and B, G keep their order.
        REQUIRE (rig.apply (10, "object.moveMany", { text (a + " " + c), text (mainList), osc::Value::int32 (4) }).applied == 1);
        CHECK (childrenOf (mainList) == std::vector<std::string> { b, g, a, c, d });

        //  D and G back to the top, in that order.
        REQUIRE (rig.apply (11, "object.moveMany", { text (d + " " + g), text (mainList), osc::Value::int32 (0) }).applied == 1);
        CHECK (childrenOf (mainList) == std::vector<std::string> { d, g, b, a, c });
    }

    SUBCASE ("one the parent cannot take refuses them all, and nothing moves")
    {
        //  The group into itself.
        CHECK (rig.apply (10, "object.moveMany", { text (a + " " + g), text (g), osc::Value::int32 (0) }).applied == 0);
        CHECK (childrenOf (mainList) == std::vector<std::string> { a, b, c, g, d });
        CHECK (childrenOf (g) == std::vector<std::string> { x });

        //  A cue named twice, an unknown one, and none.
        CHECK (rig.apply (11, "object.moveMany", { text (a + " " + a), text (g), osc::Value::int32 (0) }).applied == 0);
        CHECK (rig.apply (12, "object.moveMany", { text (a + " ZZZZZZZZ"), text (g), osc::Value::int32 (0) }).applied == 0);
        CHECK (rig.apply (13, "object.moveMany", { text (""), text (g), osc::Value::int32 (0) }).applied == 0);
        CHECK (childrenOf (g) == std::vector<std::string> { x });
    }
}

//==============================================================================
/*  POOLS FORMED AND DISSOLVED (namespace draft §168, BRB): `cue.pool` and
    `cue.unpool` are a step each, and so is a delete, a move or a set moved that
    leaves a pool with one member, which dissolves it inside that same step.
    A sampler group of four sounds, A, B, C and D, B pinned to a strip and
    carrying a trigger of its own. */
TEST_CASE ("undo: a pool formed, left and dissolved - by name, a delete, a move or several moved - is one step each (§168, BRB)")
{
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);

    const auto make = [&rig] (std::int64_t tick, const std::string& parent, int at, const char* kind, const char* name)
    {
        REQUIRE (rig.apply (tick, "cue.create", { text (parent), osc::Value::int32 (at), text (kind), text (name) }).applied == 1);
        return rig.lastAppliedArg (4);
    };

    //  The cues of a group or list, in order - not the triggers it carries.
    const auto cuesOf = [&rig] (const std::string& parent)
    {
        std::vector<std::string> ids;

        for (const auto& child : rig.document.findById (parent))
            if (child.hasProperty ("id") && ! child.hasType ("Trigger"))
                ids.push_back (child["id"].toString().toStdString());

        return ids;
    };

    const auto triggersOn = [&rig] (const std::string& cue)
    {
        auto count = 0;

        for (const auto& child : rig.document.findById (cue))
            if (child.hasType ("Trigger"))
                ++count;

        return count;
    };

    const auto row = [&rig] (const std::string& cue, const char* name)
    {
        return rig.document.getAttribute ("/godot/cue/" + cue + "/" + name).value_or ("?");
    };

    const auto bank = make (1, mainList, 0, "group", "Bank");
    REQUIRE (rig.apply (2, "node.set", { text ("/godot/cue/" + bank + "/mode"), text ("sampler") }).applied == 1);

    const auto a = make (3, bank, 0, "media", "A");
    const auto b = make (4, bank, 1, "media", "B");
    const auto c = make (5, bank, 2, "media", "C");
    const auto d = make (6, bank, 3, "media", "D");
    REQUIRE (cuesOf (bank) == std::vector<std::string> { a, b, c, d });

    //  No surface in this show: the strip is a row and nothing holds it, so the write is a plain pin.
    const std::string pin = "W5T8R3ZB";
    REQUIRE (rig.apply (7, "node.set", { text ("/godot/cue/" + b + "/strip"), text (pin) }).applied == 1);
    REQUIRE (rig.apply (8, "trigger.create", { text (b), text ("osc") }).applied == 1);
    REQUIRE (cuesOf (bank) == std::vector<std::string> { a, b, c, d });

    //  C dropped onto B: a pool in B's place, called after it, on B's strip; B, then C, on no pin of their own.
    const auto unpooled = doc::CanonicalXml::write (rig.document);
    REQUIRE (rig.apply (10, "cue.pool", { text (c), text (b) }).applied == 1);

    const auto pool = rig.lastAppliedArg (2);
    REQUIRE (rig.document.findById (pool).isValid());
    CHECK (cuesOf (bank) == std::vector<std::string> { a, pool, d });
    CHECK (cuesOf (pool) == std::vector<std::string> { b, c });
    CHECK (row (pool, "mode") == "pool");
    CHECK (row (pool, "name") == "B pool");
    CHECK (row (pool, "strip") == pin);
    CHECK (row (b, "strip").empty());
    CHECK (row (c, "strip").empty());
    CHECK (triggersOn (b) == 1);         // a member's own trigger plays that member (BRA)
    CHECK (rig.undoName() == "cue.pool");

    const auto pooled = doc::CanonicalXml::write (rig.document);
    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("cue.pool"));
    CHECK (doc::CanonicalXml::write (rig.document) == unpooled);
    REQUIRE (rig.document.redo (doc::UndoDomain::document).has_value());
    CHECK (doc::CanonicalXml::write (rig.document) == pooled);

    //  D dropped onto the pool: at its end.
    REQUIRE (rig.apply (20, "cue.pool", { text (d), text (pool) }).applied == 1);
    CHECK (rig.lastAppliedArg (2) == pool);
    CHECK (cuesOf (pool) == std::vector<std::string> { b, c, d });
    CHECK (cuesOf (bank) == std::vector<std::string> { a, pool });

    //  C taken out: straight after the pool, which keeps two.
    const auto ofThree = doc::CanonicalXml::write (rig.document);
    REQUIRE (rig.apply (30, "cue.unpool", { text (c) }).applied == 1);
    CHECK (cuesOf (bank) == std::vector<std::string> { a, pool, c });
    CHECK (cuesOf (pool) == std::vector<std::string> { b, d });
    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("cue.unpool"));
    CHECK (doc::CanonicalXml::write (rig.document) == ofThree);
    REQUIRE (rig.document.redo (doc::UndoDomain::document).has_value());

    /*  D DELETED: the pool left with B alone is dissolved in the same step - B
        in its place, on its strip, with the trigger the pool carried. */
    REQUIRE (rig.apply (40, "trigger.create", { text (pool), text ("osc") }).applied == 1);
    const auto ofTwo = doc::CanonicalXml::write (rig.document);
    REQUIRE (rig.apply (41, "object.delete", { text (d) }).applied == 1);
    CHECK_FALSE (rig.document.findById (pool).isValid());
    CHECK (cuesOf (bank) == std::vector<std::string> { a, b, c });
    CHECK (row (b, "strip") == pin);
    CHECK (triggersOn (b) == 2);
    CHECK (rig.undoName() == "object.delete");
    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("object.delete"));
    CHECK (doc::CanonicalXml::write (rig.document) == ofTwo);
    REQUIRE (rig.document.redo (doc::UndoDomain::document).has_value());
    REQUIRE (cuesOf (bank) == std::vector<std::string> { a, b, c });

    //  A onto C, and A moved out by a drag: the pool of C alone is dissolved, C where it stood.
    REQUIRE (rig.apply (50, "cue.pool", { text (a), text (c) }).applied == 1);
    const auto second = rig.lastAppliedArg (2);
    CHECK (cuesOf (bank) == std::vector<std::string> { b, second });
    CHECK (cuesOf (second) == std::vector<std::string> { c, a });
    CHECK (row (second, "name") == "C pool");

    const auto beforeMove = doc::CanonicalXml::write (rig.document);
    REQUIRE (rig.apply (51, "object.move", { text (a), text (bank), osc::Value::int32 (0) }).applied == 1);
    CHECK_FALSE (rig.document.findById (second).isValid());
    CHECK (cuesOf (bank) == std::vector<std::string> { a, b, c });
    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("object.move"));
    CHECK (doc::CanonicalXml::write (rig.document) == beforeMove);
    REQUIRE (rig.document.redo (doc::UndoDomain::document).has_value());

    /*  B onto A, then both dragged out together in front of their pool: it is
        settled after the last of them, and goes, empty. */
    REQUIRE (rig.apply (60, "cue.pool", { text (b), text (a) }).applied == 1);
    const auto third = rig.lastAppliedArg (2);
    REQUIRE (cuesOf (bank) == std::vector<std::string> { third, c });

    const auto beforeMany = doc::CanonicalXml::write (rig.document);
    REQUIRE (rig.apply (61, "object.moveMany", { text (a + " " + b), text (bank), osc::Value::int32 (0) }).applied == 1);
    CHECK_FALSE (rig.document.findById (third).isValid());
    CHECK (cuesOf (bank) == std::vector<std::string> { a, b, c });
    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("object.moveMany"));
    CHECK (doc::CanonicalXml::write (rig.document) == beforeMany);
    REQUIRE (rig.document.redo (doc::UndoDomain::document).has_value());

    //  A pool dissolved whole by name: its members in its place, in order.
    REQUIRE (rig.apply (70, "cue.pool", { text (c), text (b) }).applied == 1);
    const auto fourth = rig.lastAppliedArg (2);
    REQUIRE (rig.apply (71, "cue.pool", { text (a), text (fourth) }).applied == 1);
    REQUIRE (cuesOf (fourth) == std::vector<std::string> { b, c, a });
    REQUIRE (rig.apply (72, "cue.unpool", { text (fourth) }).applied == 1);
    CHECK_FALSE (rig.document.findById (fourth).isValid());
    CHECK (cuesOf (bank) == std::vector<std::string> { b, c, a });

    //  Refused, nothing changed: itself, a pool into a pool, another bank, out of no pool, a memo, nobody.
    const auto other = make (80, mainList, 1, "group", "Other");
    REQUIRE (rig.apply (81, "node.set", { text ("/godot/cue/" + other + "/mode"), text ("sampler") }).applied == 1);
    const auto x = make (82, other, 0, "media", "X");
    const auto loose = make (83, mainList, 2, "media", "Loose");
    REQUIRE (rig.apply (84, "cue.pool", { text (c), text (b) }).applied == 1);
    const auto fifth = rig.lastAppliedArg (2);

    const auto settled = doc::CanonicalXml::write (rig.document);
    CHECK (rig.apply (90, "cue.pool", { text (a), text (a) }).rejected == 1);
    CHECK (rig.apply (91, "cue.pool", { text (fifth), text (a) }).rejected == 1);
    CHECK (rig.apply (92, "cue.pool", { text (x), text (a) }).rejected == 1);
    CHECK (rig.apply (93, "cue.pool", { text (loose), text (a) }).rejected == 1);
    CHECK (rig.apply (94, "cue.pool", { text (a), text (loose) }).rejected == 1);
    CHECK (rig.apply (95, "cue.unpool", { text (a) }).rejected == 1);
    CHECK (rig.apply (96, "cue.pool", { text ("ZZZZZZZZ"), text (a) }).rejected == 1);
    CHECK (doc::CanonicalXml::write (rig.document) == settled);
}

TEST_CASE ("undo: one drag is one step")
{
    /*  What a client emits when a number field is dragged: one `node.set` per
        change event, from one origin, on one address. An undo that took back
        one of those would be a keystroke that has to be held down, which is how
        an operator overshoots into the edit before the one they meant. */
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half"),
                                           text (firstCue) }).applied == 1);

    const auto preWait = "/godot/cue/" + firstCue + "/preWait";

    for (int frame = 0; frame < 10; ++frame)
        REQUIRE (rig.apply (10 + frame, "node.set",
                            { text (preWait),
                              osc::Value::float64 (0.5 + 0.1 * static_cast<double> (frame)) })
                   .applied == 1);

    CHECK (rig.undoName() == "node.set");

    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());

    /*  Back to what it was before the drag, in one press — and `preWait`
        defaults to 0, so what "before" means is the row's default, written as
        the canonical text rather than compared as a double. */
    CHECK (rig.document.getAttribute (preWait) == std::string ("0"));

    /*  Two steps left: the cue and the list. The drag was one of three and not
        one of twelve. */
    CHECK (rig.drainUndoSteps() == 2);
}

TEST_CASE ("undo: a different address, a different origin and a pause each split the run")
{
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half"),
                                           text (firstCue) }).applied == 1);

    const auto preWait  = "/godot/cue/" + firstCue + "/preWait";
    const auto postWait = "/godot/cue/" + firstCue + "/postWait";

    SUBCASE ("two fields are two edits")
    {
        REQUIRE (rig.apply (10, "node.set", { text (preWait), osc::Value::float64 (1.0) }).applied == 1);
        REQUIRE (rig.apply (11, "node.set", { text (postWait), osc::Value::float64 (2.0) }).applied == 1);
        REQUIRE (rig.apply (12, "node.set", { text (preWait), osc::Value::float64 (3.0) }).applied == 1);

        //  Three writes, three addresses in sequence, three steps — plus two creates.
        CHECK (rig.drainUndoSteps() == 5);
    }

    SUBCASE ("two operators are two decisions, however close together")
    {
        REQUIRE (rig.applyFrom (10, "ws:192.168.1.20:51234", "node.set",
                                { text (preWait), osc::Value::float64 (1.0) }).applied == 1);
        REQUIRE (rig.applyFrom (11, "udp:10.0.0.5:9000", "node.set",
                                { text (preWait), osc::Value::float64 (2.0) }).applied == 1);

        CHECK (rig.drainUndoSteps() == 4);
    }

    SUBCASE ("a pause is where a person stopped and looked")
    {
        REQUIRE (rig.apply (10, "node.set", { text (preWait), osc::Value::float64 (1.0) }).applied == 1);

        //  One tick inside the window, and one tick outside it.
        REQUIRE (rig.apply (10 + doc::ShowDocument::coalescingWindowTicks, "node.set",
                            { text (preWait), osc::Value::float64 (2.0) }).applied == 1);
        REQUIRE (rig.apply (11 + 2 * doc::ShowDocument::coalescingWindowTicks, "node.set",
                            { text (preWait), osc::Value::float64 (3.0) }).applied == 1);

        CHECK (rig.drainUndoSteps() == 4);
    }

    SUBCASE ("and anything that is not node.set")
    {
        REQUIRE (rig.apply (10, "node.set", { text (preWait), osc::Value::float64 (1.0) }).applied == 1);
        REQUIRE (rig.apply (11, "cue.create", { text (mainList), osc::Value::int32 (1),
                                                text ("memo"), text ("Second"),
                                                text (theGroup) }).applied == 1);
        REQUIRE (rig.apply (12, "node.set", { text (preWait), osc::Value::float64 (2.0) }).applied == 1);

        CHECK (rig.undoName() == "node.set");
        CHECK (rig.drainUndoSteps() == 5);
    }
}

//==============================================================================
//  One gesture over several addresses (namespace draft §30.11, RA).

namespace
{
    /*  Two cues, two pre-waits: the smallest show where "several cues at once"
        means anything. */
    void twoCues (Rig& rig)
    {
        REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
        REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                               text ("memo"), text ("Walk-in"),
                                               text (firstCue) }).applied == 1);
        REQUIRE (rig.apply (2, "cue.create", { text (mainList), osc::Value::int32 (1),
                                               text ("memo"), text ("Announce"),
                                               text (inGroupA) }).applied == 1);
    }

    std::string preWaitOf (const std::string& cue) { return "/godot/cue/" + cue + "/preWait"; }

    /*  `node.setMany`'s arguments: an address and a number, and another. */
    std::vector<osc::Value> twoWaits (double first, double second)
    {
        return { text (preWaitOf (firstCue)), osc::Value::float64 (first),
                 text (preWaitOf (inGroupA)), osc::Value::float64 (second) };
    }
}

TEST_CASE ("undo: one gesture over several cues is one command, one record and one step")
{
    Rig rig;
    twoCues (rig);

    REQUIRE (rig.apply (10, "node.setMany", twoWaits (1.5, 2.5)).applied == 1);

    CHECK (rig.document.getAttribute (preWaitOf (firstCue)) == std::string ("1.5"));
    CHECK (rig.document.getAttribute (preWaitOf (inGroupA)) == std::string ("2.5"));

    //  One record, as applied, carrying every pair.
    const auto parsed = LogFile::parse (rig.engine.log().contents());
    REQUIRE (! parsed.records.empty());
    CHECK (parsed.records.back().command == "node.setMany");
    CHECK (parsed.records.back().args.size() == 4u);

    //  One step, named after the command, and one press takes both back.
    CHECK (rig.undoName() == "node.setMany");
    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.setMany"));
    CHECK (rig.document.getAttribute (preWaitOf (firstCue)) == std::string ("0"));
    CHECK (rig.document.getAttribute (preWaitOf (inGroupA)) == std::string ("0"));

    REQUIRE (rig.document.redo (doc::UndoDomain::document) == std::string ("node.setMany"));
    CHECK (rig.document.getAttribute (preWaitOf (firstCue)) == std::string ("1.5"));
    CHECK (rig.document.getAttribute (preWaitOf (inGroupA)) == std::string ("2.5"));

    //  The set and the three creates: four steps, not five.
    CHECK (rig.drainUndoSteps() == 4);
}

TEST_CASE ("undo: a drag over several cues is one step, and joins only the same set from the same hand in time")
{
    Rig rig;
    twoCues (rig);

    SUBCASE ("ten frames of one drag are one step, whatever order each frame lists the cues in")
    {
        for (int frame = 0; frame < 10; ++frame)
        {
            const auto first = 0.5 + 0.1 * static_cast<double> (frame);
            auto args = twoWaits (first, first + 1.0);

            //  Every other frame names the cues the other way round: a set, not a list.
            if (frame % 2 == 1)
                args = { args[2], args[3], args[0], args[1] };

            REQUIRE (rig.apply (10 + frame, "node.setMany", std::move (args)).applied == 1);
        }

        REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.setMany"));
        CHECK (rig.document.getAttribute (preWaitOf (firstCue)) == std::string ("0"));
        CHECK (rig.document.getAttribute (preWaitOf (inGroupA)) == std::string ("0"));
        CHECK (rig.drainUndoSteps() == 3);
    }

    SUBCASE ("another set of addresses is another edit")
    {
        REQUIRE (rig.apply (10, "node.setMany", twoWaits (1.0, 2.0)).applied == 1);
        REQUIRE (rig.apply (11, "node.setMany", { text (preWaitOf (firstCue)), osc::Value::float64 (3.0),
                                                  text ("/godot/cue/" + inGroupA + "/postWait"),
                                                  osc::Value::float64 (4.0) }).applied == 1);
        REQUIRE (rig.apply (12, "node.setMany", twoWaits (5.0, 6.0)).applied == 1);

        CHECK (rig.drainUndoSteps() == 6);
    }

    SUBCASE ("two hands, or a pause, split it as they split one address")
    {
        REQUIRE (rig.applyFrom (10, "ws:192.168.1.20:51234", "node.setMany", twoWaits (1.0, 2.0)).applied == 1);
        REQUIRE (rig.applyFrom (11, "udp:10.0.0.5:9000", "node.setMany", twoWaits (3.0, 4.0)).applied == 1);
        REQUIRE (rig.applyFrom (12 + doc::ShowDocument::coalescingWindowTicks, "udp:10.0.0.5:9000",
                                "node.setMany", twoWaits (5.0, 6.0)).applied == 1);

        CHECK (rig.drainUndoSteps() == 6);
    }

    SUBCASE ("a set of one address is that address, and joins a node.set to it")
    {
        REQUIRE (rig.apply (10, "node.set", { text (preWaitOf (firstCue)), osc::Value::float64 (1.0) }).applied == 1);
        REQUIRE (rig.apply (11, "node.setMany", { text (preWaitOf (firstCue)), osc::Value::float64 (2.0) }).applied == 1);

        CHECK (rig.drainUndoSteps() == 4);
    }
}

TEST_CASE ("undo: a set refused at one address writes none of them, says where, and leaves no step")
{
    Rig rig;
    twoCues (rig);

    const auto steps = [&rig]
    {
        return rig.document.history (doc::UndoDomain::document).getUndoDescriptions().size();
    };

    SUBCASE ("refused before anything is written: odd, twice, not Go.dot's")
    {
        CHECK (rig.apply (10, "node.setMany", { text (preWaitOf (firstCue)), osc::Value::float64 (1.0),
                                                text (preWaitOf (inGroupA)) }).rejected == 1);
        CHECK (rig.engine.lastError().find ("arity node.setMany") != std::string::npos);

        CHECK (rig.apply (11, "node.setMany", { text (preWaitOf (firstCue)), osc::Value::float64 (1.0),
                                                text (preWaitOf (firstCue)), osc::Value::float64 (2.0) }).rejected == 1);
        CHECK (rig.engine.lastError().find ("bad-value node.setMany " + preWaitOf (firstCue)) != std::string::npos);

        CHECK (rig.apply (12, "node.setMany", { text (preWaitOf (firstCue)), osc::Value::float64 (1.0),
                                                text ("/desk/fader/1"), osc::Value::float64 (0.5) }).rejected == 1);
        CHECK (rig.engine.lastError().find ("bad-address node.setMany /desk/fader/1") != std::string::npos);

        CHECK (rig.document.getAttribute (preWaitOf (firstCue)) == std::string ("0"));
        CHECK (steps() == 3);
    }

    SUBCASE ("refused by the door after the first pair was written: put back, and no step")
    {
        const auto gone = "/godot/cue/ZZZZZZZZ/preWait";

        CHECK (rig.apply (10, "node.setMany", { text (preWaitOf (firstCue)), osc::Value::float64 (1.0),
                                                text (preWaitOf (inGroupA)), osc::Value::float64 (2.0),
                                                text (gone), osc::Value::float64 (3.0) }).rejected == 1);

        //  Neither cue moved, the address refused is named, and the record keeps every pair.
        CHECK (rig.document.getAttribute (preWaitOf (firstCue)) == std::string ("0"));
        CHECK (rig.document.getAttribute (preWaitOf (inGroupA)) == std::string ("0"));
        CHECK (rig.engine.lastError().find (std::string ("bad-address node.setMany ") + gone) != std::string::npos);

        const auto parsed = LogFile::parse (rig.engine.log().contents());
        REQUIRE (! parsed.records.empty());
        CHECK (parsed.records.back().kind == LogRecord::Kind::rejected);
        CHECK (parsed.records.back().reason == reason::badAddress);
        CHECK (parsed.records.back().args.size() == 6u);

        //  NO STEP: the one the hook opened for it is gone, so Undo takes back the last create.
        CHECK (steps() == 3);
        CHECK (rig.undoName() == "cue.create");

        /*  And the next set of the same addresses opens a step of its own,
            named - not the unnamed one JUCE leaves open behind its undo. */
        REQUIRE (rig.apply (11, "node.setMany", twoWaits (1.0, 2.0)).applied == 1);
        CHECK (rig.undoName() == "node.setMany");
        CHECK (steps() == 4);
    }

    SUBCASE ("refused in the middle of a drag: the drag keeps what it had, and is still one step")
    {
        REQUIRE (rig.apply (10, "node.setMany", twoWaits (1.0, 2.0)).applied == 1);
        REQUIRE (rig.apply (11, "node.setMany", twoWaits (1.5, 2.5)).applied == 1);

        //  The same set, in the window - and a value the second row cannot take.
        CHECK (rig.apply (12, "node.setMany", { text (preWaitOf (firstCue)), osc::Value::float64 (9.0),
                                                text (preWaitOf (inGroupA)), text ("soon") }).rejected == 1);
        CHECK (rig.engine.lastError().find ("type-mismatch node.setMany " + preWaitOf (inGroupA)) != std::string::npos);

        CHECK (rig.document.getAttribute (preWaitOf (firstCue)) == std::string ("1.5"));
        CHECK (rig.document.getAttribute (preWaitOf (inGroupA)) == std::string ("2.5"));

        //  One step for the drag, and one press takes the whole of it back.
        CHECK (steps() == 4);
        REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.setMany"));
        CHECK (rig.document.getAttribute (preWaitOf (firstCue)) == std::string ("0"));
        CHECK (rig.document.getAttribute (preWaitOf (inGroupA)) == std::string ("0"));
    }

    SUBCASE ("a locked show refuses the set at its first address, and writes none")
    {
        REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);

        CHECK (rig.apply (10, "node.setMany", twoWaits (1.0, 2.0)).rejected == 1);
        CHECK (rig.engine.lastError().find ("locked node.setMany " + preWaitOf (firstCue)) != std::string::npos);
        CHECK (rig.document.getAttribute (preWaitOf (inGroupA)) == std::string ("0"));
    }

    SUBCASE ("a refused set, then a node.set to one of its addresses: that write is a step of its own")
    {
        CHECK (rig.apply (10, "node.setMany", { text (preWaitOf (firstCue)), osc::Value::float64 (1.0),
                                                text ("/godot/cue/ZZZZZZZZ/preWait"), osc::Value::float64 (2.0) })
                   .rejected == 1);
        REQUIRE (rig.apply (11, "node.set", { text (preWaitOf (firstCue)), osc::Value::float64 (9.0) }).applied == 1);

        CHECK (steps() == 4);
        CHECK (rig.undoName() == "node.set");

        REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("node.set"));
        CHECK (rig.document.getAttribute (preWaitOf (firstCue)) == std::string ("0"));
        CHECK (rig.undoName() == "cue.create");
    }
}

TEST_CASE ("undo: a set refused part-way never brings back a step that was undone and replaced")
{
    /*  The review of 72e5723 (namespace draft §30.11): a step undone and then
        replaced by a new edit is gone - JUCE keeps it aside, in a stash only
        `undoCurrentTransactionOnly` ever reads back. The first put-back took a
        refused set's own step off with that call, and so handed the replaced
        step back as Redo: Redo then wrote the old value over the operator's
        new one, and an Undo after it lost the new one for good. A set is now
        tried on no history first, and its writes reach the history only once
        every pair is known good. */
    Rig rig;
    twoCues (rig);

    const auto preWait = preWaitOf (firstCue);

    const auto history = [&rig]
    {
        return rig.document.history (doc::UndoDomain::document).canRedo();
    };

    //  1, then 2; 2 undone; 7 written in its place - the 2 is no step any more.
    REQUIRE (rig.apply (10, "node.set", { text (preWait), osc::Value::float64 (1.0) }).applied == 1);
    REQUIRE (rig.apply (200, "node.set", { text (preWait), osc::Value::float64 (2.0) }).applied == 1);
    REQUIRE (rig.apply (400, "undo").applied == 1);
    REQUIRE (history());
    REQUIRE (rig.apply (600, "node.set", { text (preWait), osc::Value::float64 (7.0) }).applied == 1);
    REQUIRE_FALSE (history());

    const auto refusedPartWay = [&rig, &preWait] (std::int64_t tick)
    {
        CHECK (rig.apply (tick, "node.setMany", { text (preWait), osc::Value::float64 (3.0),
                                                  text ("/godot/cue/ZZZZZZZZ/preWait"), osc::Value::float64 (1.0) })
                   .rejected == 1);
    };

    SUBCASE ("the 7 stands, nothing is offered to redo, and Undo goes back to the 1")
    {
        refusedPartWay (800);

        CHECK_FALSE (history());
        CHECK (rig.document.getAttribute (preWait) == std::string ("7"));
        CHECK (rig.undoName() == "node.set");

        //  Redo has nothing; Undo takes back the 7, to the 1, and Redo puts the 7 back.
        CHECK (rig.apply (801, "redo").rejected == 1);
        CHECK (rig.document.getAttribute (preWait) == std::string ("7"));

        REQUIRE (rig.apply (1000, "undo").applied == 1);
        CHECK (rig.document.getAttribute (preWait) == std::string ("1"));

        REQUIRE (rig.apply (1200, "redo").applied == 1);
        CHECK (rig.document.getAttribute (preWait) == std::string ("7"));
    }

    SUBCASE ("and the same after the show is replaced: a step of the show before is never offered")
    {
        /*  A load clears the history but not JUCE's stash, so the 2 is still
            kept aside there when the same show is read back in. */
        const auto xml = doc::CanonicalXml::write (rig.document);
        const auto result = doc::CanonicalXml::read (xml, rig.document);

        for (const auto& problem : result.problems)
            INFO (problem);

        REQUIRE (result.ok);
        REQUIRE_FALSE (rig.canUndo());

        refusedPartWay (800);

        CHECK_FALSE (history());
        CHECK_FALSE (rig.canUndo());
        CHECK (rig.document.getAttribute (preWait) == std::string ("7"));
    }
}

TEST_CASE ("undo: the step is the transaction and never the action")
{
    /*  JUCE returns no coalesced action at all when one of the two is ADDING a
        property, and this document omits defaults — so the first write to an
        attribute a cue does not yet carry is an adding action that never merges
        with the next. Ten writes to one fresh address are one transaction of
        TWO actions.

        The design is unharmed, because the undo step is the transaction. What
        would be harmed is a case written to the action count, so this one says
        out loud that the number it asserts is steps. */
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half"),
                                           text (firstCue) }).applied == 1);

    const auto notes = "/godot/cue/" + firstCue + "/notes";

    for (int n = 0; n < 10; ++n)
        REQUIRE (rig.apply (10 + n, "node.set",
                            { text (notes), text ("draft " + std::to_string (n)) }).applied == 1);

    REQUIRE (rig.canUndo());
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());

    /*  ONE PRESS TAKES BACK ALL TEN, including the adding action underneath
        them — and `notes` has no declared default, so what it goes back to is
        the empty text an absent attribute reads as. */
    CHECK (rig.document.getAttribute (notes) == std::string (""));
    CHECK (rig.drainUndoSteps() == 2);
}

TEST_CASE ("undo: where the operator is standing is not an edit")
{
    /*  Two state rows and one GO, none of which may reach the stack. The
        operator's position is not something they decided about the show (PRD
        §4.10), and a pointer that jumped backwards on Ctrl-Z would be the
        machine moving standby, which PRD §3.5 forbids for the same reason it
        forbids a trigger doing it. */
    Rig rig;

    /*  The last real edit is a `cue.create`, on purpose: its transaction has a
        name no `node.set` could produce, so a state write that quietly became a
        step would change the top of the stack to "node.set" and be caught by a
        reading rather than by a count. */
    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half"),
                                           text (firstCue) }).applied == 1);
    REQUIRE (rig.apply (2, "cue.create", { text (mainList), osc::Value::int32 (1),
                                           text ("memo"), text ("Houselights out"),
                                           text (theGroup) }).applied == 1);

    REQUIRE (rig.canUndo());
    CHECK (rig.undoName() == "cue.create");

    //  The standby, written the way a client writes any other node.
    REQUIRE (rig.apply (10, "node.set", { text (cue::standbyAddressOf (mainList)),
                                          text (firstCue) }).applied == 1);

    CHECK (rig.document.getAttribute (cue::standbyAddressOf (mainList))
             == std::string (firstCue));
    CHECK (rig.undoName() == "cue.create");

    //  The lock, which is also a state row, and whose release has to get through.
    REQUIRE (rig.apply (11, "node.set", { text ("/godot/document/locked"),
                                          osc::Value::boolean (true) }).applied == 1);
    REQUIRE (rig.document.isLocked());
    REQUIRE (rig.apply (12, "node.set", { text ("/godot/document/locked"),
                                          osc::Value::boolean (false) }).applied == 1);
    REQUIRE_FALSE (rig.document.isLocked());
    CHECK (rig.undoName() == "cue.create");

    //  And a GO, which writes precisely one thing into the document: the pointer.
    REQUIRE (rig.apply (20, "go").applied == 1);

    CHECK (rig.document.getAttribute (cue::standbyAddressOf (mainList))
             == std::string (theGroup));
    CHECK (rig.undoName() == "cue.create");

    /*  Three edits and nothing else: the list and the two cues. The presses are
        not among them. */
    CHECK (rig.drainUndoSteps() == 3);
}

TEST_CASE ("undo: Doh! is not an edit either, and Undo never touches a GO")
{
    /*  PRD §3.32 (the author, 2026-09-30): Doh! has its own key and command
        BECAUSE Undo never touches a GO. It writes the pointer and the list's
        `finished` flag - both state rows - and the history, which is no row at
        all, so the stack is what it was before the GO. Failed before D1, where
        `go.doh` was an unknown command. */
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half"),
                                           text (firstCue) }).applied == 1);
    REQUIRE (rig.apply (2, "cue.create", { text (mainList), osc::Value::int32 (1),
                                           text ("memo"), text ("Houselights out"),
                                           text (theGroup) }).applied == 1);
    REQUIRE (rig.apply (10, "node.set", { text (cue::standbyAddressOf (mainList)),
                                          text (firstCue) }).applied == 1);
    REQUIRE (rig.apply (20, "go").applied == 1);

    CHECK (rig.apply (21, "go.doh").applied == 1);
    CHECK (rig.document.getAttribute (cue::standbyAddressOf (mainList)) == std::string (firstCue));
    CHECK (rig.undoName() == "cue.create");

    /*  Three edits - the list and its two cues - and neither the press nor its
        taking back among them. */
    CHECK (rig.drainUndoSteps() == 3);
}

TEST_CASE ("undo: a locked show refuses undo and redo in their own handlers")
{
    /*  Undo knocks at none of the four doors — it writes through JUCE's own
        actions, underneath every predicate — so the refusal is in the handler
        and namespace draft §14.11 says why. */
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half"),
                                           text (firstCue) }).applied == 1);

    REQUIRE (rig.apply (2, "undo").applied == 1);
    CHECK_FALSE (rig.document.findById (firstCue).isValid());

    REQUIRE (rig.apply (3, "node.set", { text ("/godot/document/locked"),
                                         osc::Value::boolean (true) }).applied == 1);

    const auto lockedUndo = rig.apply (4, "undo");
    CHECK (lockedUndo.applied == 0);
    CHECK (lockedUndo.rejected == 1);
    CHECK (rig.engine.lastError().find (reason::locked) != std::string::npos);

    const auto lockedRedo = rig.apply (5, "redo");
    CHECK (lockedRedo.applied == 0);
    CHECK (lockedRedo.rejected == 1);

    //  And nothing moved while it was refused.
    CHECK_FALSE (rig.document.findById (firstCue).isValid());

    REQUIRE (rig.apply (6, "node.set", { text ("/godot/document/locked"),
                                         osc::Value::boolean (false) }).applied == 1);

    REQUIRE (rig.apply (7, "redo").applied == 1);
    CHECK (rig.document.findById (firstCue).isValid());
}

TEST_CASE ("undo: an empty history and an unknown domain are two different refusals")
{
    Rig rig;

    const auto empty = rig.apply (0, "undo");
    CHECK (empty.rejected == 1);
    CHECK (rig.engine.lastError().find (reason::nothingToUndo) != std::string::npos);

    const auto nothingBack = rig.apply (1, "redo");
    CHECK (nothingBack.rejected == 1);
    CHECK (rig.engine.lastError().find (reason::nothingToRedo) != std::string::npos);

    /*  A word the enum does not carry is a bad value and never a silent fall
        back to `document`: an operator who typed `parameters` a phase early has
        to be told the domain does not exist yet. */
    const auto wrongWord = rig.apply (2, "undo", { text ("parameters") });
    CHECK (wrongWord.rejected == 1);
    CHECK (rig.engine.lastError().find (reason::badValue) != std::string::npos);

    CHECK (doc::undoDomainWord (doc::UndoDomain::document) == "document");
    CHECK (doc::undoDomainForWord ("document").has_value());
    CHECK_FALSE (doc::undoDomainForWord ("Document").has_value());
    CHECK_FALSE (doc::undoDomainForWord ("").has_value());
}

TEST_CASE ("undo: the record carries the domain and the transaction it moved")
{
    /*  Replay compares one line against another and never compares the document
        or the stack, so an undo that popped a differently named transaction
        than the recorded session popped has to write a different line. That is
        what the applied arguments are for — and it is why the transaction name
        is a declared parameter as well as an output: a command whose own record
        fails its own arity check is a session that cannot reproduce itself. */
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half"),
                                           text (firstCue) }).applied == 1);

    REQUIRE (rig.apply (2, "undo").applied == 1);

    CHECK (rig.lastAppliedArg (0) == "document");
    CHECK (rig.lastAppliedArg (1) == "cue.create");

    REQUIRE (rig.apply (3, "redo").applied == 1);

    CHECK (rig.lastAppliedArg (0) == "document");
    CHECK (rig.lastAppliedArg (1) == "cue.create");

    /*  AND THE RECORD PASSES ITS OWN SIGNATURE, which is the half that would
        only be discovered by a replay: the two applied arguments are resubmitted
        as they stand. */
    const auto parsed = LogFile::parse (rig.engine.log().contents());
    REQUIRE (parsed.records.size() >= 4);

    const auto* undoCommand = rig.engine.commands().find ("undo");
    REQUIRE (undoCommand != nullptr);
    CHECK (undoCommand->mutates);

    const auto recheck = CommandRegistry::checkArgs (*undoCommand, parsed.records[2].args);
    CHECK (recheck.ok);
}

TEST_CASE ("undo: toVar's switch and the reader's copy of it agree, type for type")
{
    /*  THE HAZARD NO REVIEWER CAN SEE IN A DIFF. With a manager attached,
        ValueTree::setProperty guards on `var::equals`, which is type-loose, so a
        typed 1 written over a stored "1" is dropped with no refusal and no log
        record. Nothing fires today because every var in the document is built
        from a schema-parsed value — by `toVar` in the writer, and by a
        hand-written copy of the same switch in the reader. Nothing ENFORCES
        that the two agree, and the day one drifts is the day the first write to
        that attribute vanishes. So they are pinned against each other. */
    const std::string xml =
        "<Show>\n"
        "  <Lists>\n"
        "    <List id=\"7K2QM9X4\" name=\"Main\">\n"
        "      <Group id=\"D9FH2JKA\" name=\"Preshow\" loops=\"3\">\n"
        "        <Cue id=\"B3N8R5TW\" enabled=\"false\" name=\"House to half\" preWait=\"1.5\"/>\n"
        "      </Group>\n"
        "      <Fade id=\"E4GP6QSC\" name=\"Dip\" points=\"0 0 0.5 -30 1 -10\"/>\n"
        "    </List>\n"
        "  </Lists>\n"
        "  <Mounts/>\n"
        "  <Audio tracks=\"4\"/>\n"
        "</Show>\n";

    doc::ShowDocument fromReader;
    const auto result = doc::CanonicalXml::read (xml, fromReader);

    for (const auto& problem : result.problems)
        INFO (problem);

    REQUIRE (result.ok);

    doc::ShowDocument fromWriter;
    REQUIRE (fromWriter.createList ("Main", mainList).ok);
    REQUIRE (fromWriter.createCue (mainList, 0, "group", "Preshow", theGroup).ok);
    REQUIRE (fromWriter.createCue (theGroup, 0, "memo", "House to half", firstCue).ok);
    REQUIRE (fromWriter.setAttribute ("/godot/cue/" + theGroup + "/loops", "3").ok);
    REQUIRE (fromWriter.setAttribute ("/godot/cue/" + firstCue + "/enabled", "false").ok);
    REQUIRE (fromWriter.setAttribute ("/godot/cue/" + firstCue + "/preWait", "1.5").ok);
    REQUIRE (fromWriter.createCue (mainList, 1, "fade", "Dip", inGroupA).ok);
    REQUIRE (fromWriter.setAttribute ("/godot/cue/" + inGroupA + "/points", "0 0 0.50 -30 1 -10").ok);

    const auto agree = [&] (const std::string& id, const char* attribute, const char* expected)
    {
        const juce::Identifier property { attribute };
        const auto reader = fromReader.findById (id)[property];
        const auto writer = fromWriter.findById (id)[property];

        INFO (attribute << ": reader " << varType (reader) << ", writer " << varType (writer));

        CHECK (varType (reader) == std::string (expected));
        CHECK (varType (writer) == std::string (expected));
    };

    //  One row of every type the two switches have an arm for.
    agree (firstCue, "name", "string");
    agree (firstCue, "enabled", "bool");
    agree (firstCue, "preWait", "double");
    agree (theGroup, "loops", "int64");

    /*  And the identifier, which neither switch writes: `insertObject` puts it
        in as a raw juce::String, so the reader has to as well or the first
        rewrite of an `id` would be the silent drop. */
    agree (firstCue, "id", "string");

    /*  A LIST, which the write door learned in PR 5.16a and which this case
        was waiting for. Neither side goes through `toVar`: both hold a list as
        its canonical text, so both must hold a STRING - and the same string,
        since the writer was handed `0.50` and has to have canonicalised it
        exactly as the reader does. A list the writer held as anything else
        would compare type-loosely against the reader's, and the drop this case
        exists to prevent would be waiting on the first rewrite of a curve. */
    agree (inGroupA, "points", "string");
    CHECK (fromReader.findById (inGroupA)[juce::Identifier ("points")].toString()
             == fromWriter.findById (inGroupA)[juce::Identifier ("points")].toString());

    /*  ValueType::integer64 has no `persist == show` row to test with — nothing
        a document holds is declared `h` — and the writer's switch answers it in
        the same arm as `integer`, so the pin above covers both. It is here so
        that the row which arrives first is added to this case rather than found
        by a dropped write. */
}

TEST_CASE ("undo: nothing published and nothing logged carries a wall-clock time")
{
    /*  UndoManager stamps each transaction with Time::getCurrentTime(), and that
        read is sanctioned only because the stamp is stored and never observed.
        This is the other end of that bargain: what reaches a client and what
        reaches the log are asserted whole, so a field carrying a time could not
        be added without failing here. */
    Rig rig;

    tree::MountTable mounts;
    tree::ParameterTree parameters { rig.document, rig.engine.commands(), mounts, rig.runs };

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half"),
                                           text (firstCue) }).applied == 1);
    REQUIRE (rig.apply (2, "node.set", { text ("/godot/cue/" + firstCue + "/name"),
                                         text ("House to full") }).applied == 1);
    REQUIRE (rig.apply (3, "undo").applied == 1);

    tree::EngineState state;
    state.version = "test";
    state.tick = 3;

    const auto& undoHistory = rig.document.history (doc::UndoDomain::document);

    state.documentCanUndo = undoHistory.canUndo();
    state.documentCanRedo = undoHistory.canRedo();
    state.documentUndoName = undoHistory.getUndoDescription().toStdString();
    state.documentRedoName = undoHistory.getRedoDescription().toStdString();

    parameters.markStale();

    const auto snapshot = parameters.publish (3, state);
    REQUIRE (snapshot != nullptr);

    const auto valueAt = [&] (const std::string& address)
    {
        const auto* node = snapshot->find (address);
        REQUIRE_MESSAGE (node != nullptr, "missing node: " << address);
        const auto value = node->soleValue();
        REQUIRE_MESSAGE (value.has_value(), "no value at: " << address);
        return *value;
    };

    CHECK (valueAt ("/godot/document/canUndo") == osc::Value::boolean (true));
    CHECK (valueAt ("/godot/document/canRedo") == osc::Value::boolean (true));

    /*  THE COMMAND'S NAME AND NOTHING ELSE — no clock, no tick, no operator. It
        is the word a client puts after "Undo". */
    CHECK (valueAt ("/godot/document/undoName") == osc::Value::string ("cue.create"));
    CHECK (valueAt ("/godot/document/redoName") == osc::Value::string ("node.set"));

    //  And the whole log line, field for field, with nowhere for a stamp to hide.
    const auto parsed = LogFile::parse (rig.engine.log().contents());
    REQUIRE (parsed.records.size() == 4);

    const auto& undone = parsed.records[3];

    CHECK (undone.toLine() == "A " + std::to_string (undone.tick) + " "
                                + std::to_string (undone.seq)
                                + " cli undo s:\"document\" s:\"node.set\"");
}

TEST_CASE ("undo: a hatch is not an edit, and a moved document starts with an empty history")
{
    /*  `adopt` replaces the show rather than editing it, and every action on the
        stack holds a handle into the graph it replaces — so an uncleared stack
        would keep the previous show alive in memory and undo into a tree nobody
        can see. */
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("memo"), text ("House to half"),
                                           text (firstCue) }).applied == 1);
    REQUIRE (rig.canUndo());

    const std::string xml =
        "<Show>\n"
        "  <Lists>\n"
        "    <List id=\"7K2QM9X4\" name=\"Loaded\"/>\n"
        "  </Lists>\n"
        "  <Mounts/>\n"
        "  <Audio tracks=\"0\"/>\n"
        "</Show>\n";

    const auto result = doc::CanonicalXml::read (xml, rig.document);

    for (const auto& problem : result.problems)
        INFO (problem);

    REQUIRE (result.ok);

    CHECK_FALSE (rig.canUndo());
    CHECK (rig.undoName().empty());
    CHECK_FALSE (rig.document.findById (firstCue).isValid());

    /*  A MOVE REBUILDS THE HISTORIES EMPTY rather than carrying them, which is
        the answer to `juce::UndoManager` being neither copyable nor movable and
        to this class hand-writing its move. */
    doc::ShowDocument source;
    REQUIRE (source.createList ("Main", mainList).ok);
    REQUIRE (source.setAttribute ("/godot/list/" + mainList + "/name", "Renamed").ok);

    doc::ShowDocument moved { std::move (source) };

    CHECK_FALSE (moved.history (doc::UndoDomain::document).canUndo());
    CHECK (moved.getAttribute ("/godot/list/" + mainList + "/name")
             == std::string ("Renamed"));
    CHECK (moved.ids().isTaken (mainList));
}

TEST_CASE ("undo: a suppressed scope writes nothing onto the stack")
{
    doc::ShowDocument document;

    {
        const doc::ShowDocument::ScopedUndoSuppression setup { document };
        REQUIRE (document.createList ("Main", mainList).ok);
    }

    CHECK_FALSE (document.history (doc::UndoDomain::document).canUndo());

    /*  Counted, so that scopes may nest — Phase 6's cue-driven recall will open
        one inside another and neither may end the suppression the other is
        relying on. Today it guards `adopt` and nothing else, which is said
        plainly so that a reviewer finding one call site does not go looking for
        the ones that are missing. */
    {
        const doc::ShowDocument::ScopedUndoSuppression outer { document };

        {
            const doc::ShowDocument::ScopedUndoSuppression inner { document };

            document.beginTransaction ("node.set", 0, "cli",
                                       { text ("/godot/list/" + mainList + "/name"),
                                         text ("Inner") });
            REQUIRE (document.setAttribute ("/godot/list/" + mainList + "/name", "Inner").ok);
        }

        document.beginTransaction ("node.set", 100, "cli",
                                   { text ("/godot/list/" + mainList + "/name"),
                                     text ("Outer") });
        REQUIRE (document.setAttribute ("/godot/list/" + mainList + "/name", "Outer").ok);
    }

    CHECK_FALSE (document.history (doc::UndoDomain::document).canUndo());

    //  And the moment the count reaches nought, writes are recorded again.
    document.beginTransaction ("node.set", 200, "cli",
                               { text ("/godot/list/" + mainList + "/name"),
                                 text ("After") });
    REQUIRE (document.setAttribute ("/godot/list/" + mainList + "/name", "After").ok);

    REQUIRE (document.history (doc::UndoDomain::document).canUndo());
    REQUIRE (document.undo (doc::UndoDomain::document) == std::string ("node.set"));
    CHECK (document.getAttribute ("/godot/list/" + mainList + "/name")
             == std::string ("Outer"));
}

//==============================================================================
/*  AN OSC CUE'S FURTHER MESSAGE (namespace draft 45): made by one command,
    made the cue's own by one - and one undo takes the promotion back whole, the
    cue's first message and the further one both as they were. */
TEST_CASE ("undo: a message made the cue's own is taken back in one step")
{
    Rig rig;

    const std::string message = "M3SS4G01";

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("osc"), text ("Move"), text (firstCue) }).applied == 1);

    const auto cue = "/godot/cue/" + firstCue + "/";
    REQUIRE (rig.apply (10, "node.set", { text (cue + "address"), text ("/desk/fader") }).applied == 1);
    REQUIRE (rig.apply (200, "node.set", { text (cue + "value"), text ("f:0.5") }).applied == 1);

    REQUIRE (rig.apply (400, "message.create", { text (firstCue), text ("/desk/xyz"),
                                                 text ("f:1 f:2 f:3"), text (message) }).applied == 1);
    CHECK (rig.document.getAttribute ("/godot/message/" + message + "/value") == std::string ("f:1 f:2 f:3"));

    REQUIRE (rig.apply (600, "message.promote", { text (message) }).applied == 1);
    CHECK (rig.document.getAttribute (cue + "address") == std::string ("/desk/xyz"));
    CHECK (rig.document.getAttribute (cue + "value") == std::string ("f:1 f:2 f:3"));
    CHECK_FALSE (rig.document.findById (message).isValid());

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("message.promote"));
    CHECK (rig.document.getAttribute (cue + "address") == std::string ("/desk/fader"));
    CHECK (rig.document.getAttribute (cue + "value") == std::string ("f:0.5"));
    CHECK (rig.document.findById (message).isValid());
}

TEST_CASE ("undo: a message is refused on a cue that cannot take one")
{
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("osc"), text ("Nowhere yet"), text (firstCue) }).applied == 1);
    REQUIRE (rig.apply (2, "cue.create", { text (mainList), osc::Value::int32 (1),
                                           text ("memo"), text ("A memo"), text (inGroupA) }).applied == 1);

    //  An OSC cue with no address has no first message for another to follow.
    CHECK (rig.apply (10, "message.create", { text (firstCue), text ("/desk/scene") }).rejected == 1);

    //  And a memo sends nothing at all.
    CHECK (rig.apply (20, "message.create", { text (inGroupA), text ("/desk/scene") }).rejected == 1);
}

//==============================================================================
/*  CURVES (namespace draft 45, O.4): one on a value a message has and that is a
    number, one to a value; points judged at the door against the curve's range;
    and a message made the cue's own takes its curves with it, the cue's old
    ones going with its old message - one step of undo. */
TEST_CASE ("undo: curves are refused where they cannot move anything, judged at the door, and promoted with their message")
{
    Rig rig;

    const std::string message = "M3SS4G01";
    const std::string onFader = "C0RVE001";
    const std::string onY = "C0RVE002";

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("osc"), text ("Move"), text (firstCue) }).applied == 1);

    const auto cue = "/godot/cue/" + firstCue + "/";
    REQUIRE (rig.apply (10, "node.set", { text (cue + "address"), text ("/desk/fader") }).applied == 1);
    REQUIRE (rig.apply (200, "node.set", { text (cue + "value"), text ("f:0.5") }).applied == 1);
    REQUIRE (rig.apply (400, "message.create", { text (firstCue), text ("/obj/xyz"),
                                                 text ("f:0 f:0 s:\"left\""), text (message) }).applied == 1);

    //  A value the message has not got, a word, and a second curve on one value.
    CHECK (rig.apply (500, "curve.create", { text (message), osc::Value::int32 (3) }).rejected == 1);
    CHECK (rig.apply (510, "curve.create", { text (message), osc::Value::int32 (2) }).rejected == 1);
    REQUIRE (rig.apply (520, "curve.create", { text (firstCue), osc::Value::int32 (0), text (onFader) }).applied == 1);
    CHECK (rig.apply (530, "curve.create", { text (firstCue), osc::Value::int32 (0) }).rejected == 1);
    REQUIRE (rig.apply (540, "curve.create", { text (message), osc::Value::int32 (1), text (onY) }).applied == 1);

    //  Points that climb, and values inside the range once there is one.
    const auto points = "/godot/curve/" + onY + "/points";
    const auto range = "/godot/curve/" + onY + "/range";
    REQUIRE (rig.apply (600, "node.set", { text (points), text ("0 0 1 5 2 -3") }).applied == 1);
    CHECK (rig.apply (700, "node.set", { text (points), text ("1 0 1 5") }).rejected == 1);
    CHECK (rig.apply (800, "node.set", { text (range), text ("0 10") }).rejected == 1);      // -3 is outside
    REQUIRE (rig.apply (900, "node.set", { text (range), text ("-5 10") }).applied == 1);
    CHECK (rig.apply (1000, "node.set", { text (points), text ("0 0 1 11") }).rejected == 1);

    //  Promoted: the message's curve comes to the cue, the cue's old one goes.
    REQUIRE (rig.apply (1200, "message.promote", { text (message) }).applied == 1);
    CHECK_FALSE (rig.document.findById (onFader).isValid());
    REQUIRE (rig.document.findById (onY).isValid());
    CHECK (rig.document.findById (onY).getParent() == rig.document.findById (firstCue));

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("message.promote"));
    CHECK (rig.document.findById (onFader).isValid());
    CHECK (rig.document.findById (onY).getParent() == rig.document.findById (message));
}

//==============================================================================
//  Two hands, one step (namespace draft §125, BFC, MT.2).

namespace
{
    /*  The serve's own rule, `cue::beginUndoStep`, over a touch table the
        session's `node.touch` commands fill - the hook `serve` and `replay`
        install, rather than the plain `beginTransaction` the rig above calls. */
    struct HoldRig : Rig
    {
        HoldRig()
        {
            tree::registerTreeCommands (engine.commands(), touches);

            engine.setBeforeApply ([this] (const Command& appliedCommand,
                                           const Event& submitted,
                                           const std::vector<osc::Value>& coerced,
                                           std::int64_t tickIndex)
                                   {
                                       cue::beginUndoStep (document, nullptr, appliedCommand, submitted,
                                                           coerced, tickIndex, &touches);
                                   });

            twoCues (*this);
        }

        void from (std::int64_t tick, const std::string& who, const std::string& command,
                   std::vector<osc::Value> args)
        {
            REQUIRE (applyFrom (tick, who, command, std::move (args)).applied == 1);
        }

        void hand (std::int64_t tick, const std::string& command, const std::string& cue)
        {
            from (tick, window, command, { text (preWaitOf (cue)) });
        }

        void set (std::int64_t tick, const std::string& cue, double seconds)
        {
            from (tick, window, "node.set", { text (preWaitOf (cue)), osc::Value::float64 (seconds) });
        }

        std::string waitOf (const std::string& cue) const
        {
            return document.getAttribute (preWaitOf (cue)).value_or ("");
        }

        const std::string window { origin::window };
        tree::TouchTable touches;
    };
}

TEST_CASE ("undo: two hands riding two faders at once are one step, and one undo takes both back")
{
    HoldRig rig;

    //  Both fingers land, and ride in turns: A, B, A, B, one origin.
    rig.hand (10, "node.touch", firstCue);
    rig.set (11, firstCue, 1.0);
    rig.hand (12, "node.touch", inGroupA);
    rig.set (13, inGroupA, 2.0);
    rig.set (14, firstCue, 1.5);
    rig.set (15, inGroupA, 2.5);

    //  One finger lifts mid-gesture: the other rides on, in the same step.
    rig.hand (16, "node.release", firstCue);
    rig.set (17, inGroupA, 3.0);
    rig.hand (18, "node.release", inGroupA);

    CHECK (rig.undoName() == "node.set");
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());

    CHECK (rig.waitOf (firstCue) == "0");
    CHECK (rig.waitOf (inGroupA) == "0");

    //  The two cues and the list are what is left.
    CHECK (rig.drainUndoSteps() == 3);
}

TEST_CASE ("undo: a held run ends at the last let-go, a pause or another hand, and holds open no step")
{
    HoldRig rig;

    SUBCASE ("a hold alone is no step")
    {
        rig.hand (10, "node.touch", firstCue);
        rig.hand (11, "node.release", firstCue);
        CHECK (rig.drainUndoSteps() == 3);
    }

    SUBCASE ("the last let-go ends the gesture: a new grab at once is a new step")
    {
        rig.hand (10, "node.touch", firstCue);
        rig.set (11, firstCue, 1.0);
        rig.hand (12, "node.release", firstCue);
        rig.hand (13, "node.touch", firstCue);
        rig.set (14, firstCue, 2.0);
        rig.hand (15, "node.release", firstCue);

        CHECK (rig.drainUndoSteps() == 5);
    }

    SUBCASE ("let go of everything at once ends it too")
    {
        rig.hand (10, "node.touch", firstCue);
        rig.hand (10, "node.touch", inGroupA);
        rig.set (11, firstCue, 1.0);
        rig.set (12, inGroupA, 2.0);
        rig.from (13, rig.window, "node.releaseAll", {});
        rig.hand (14, "node.touch", firstCue);
        rig.set (15, firstCue, 3.0);

        CHECK (rig.drainUndoSteps() == 5);
    }

    SUBCASE ("a pause is where a person stopped and looked, held or not")
    {
        rig.hand (10, "node.touch", firstCue);
        rig.hand (10, "node.touch", inGroupA);
        rig.set (11, firstCue, 1.0);
        rig.set (12 + doc::ShowDocument::coalescingWindowTicks, inGroupA, 2.0);

        CHECK (rig.drainUndoSteps() == 5);
    }

    SUBCASE ("another origin's write between is another hand")
    {
        rig.hand (10, "node.touch", firstCue);
        rig.hand (10, "node.touch", inGroupA);
        rig.set (11, firstCue, 1.0);
        rig.from (12, "ws:192.168.1.20:51234", "node.set", { text (preWaitOf (firstCue)), osc::Value::float64 (5.0) });
        rig.set (13, inGroupA, 2.0);

        CHECK (rig.drainUndoSteps() == 6);
    }

    SUBCASE ("a write not held never joins a held run, nor a held one a plain run")
    {
        rig.hand (10, "node.touch", firstCue);
        rig.set (11, firstCue, 1.0);
        rig.set (12, inGroupA, 2.0);     // the window, not holding this one
        rig.set (13, firstCue, 1.5);

        CHECK (rig.drainUndoSteps() == 6);
    }
}

TEST_CASE ("undo: a processor saying again that it is one of two ends nobody's drag (audit 2027-01-02, C62)")
{
    //  It says so every ten seconds all evening, and nothing of the show moves.
    HoldRig rig;
    tree::RawSender answers;
    tree::MountLeaders leaders;
    tree::registerAuthoringCommands (rig.engine.commands(), rig.document, answers, {}, {}, { &leaders, {} });

    const std::string processor = "udp:192.0.2.21:9000";
    const auto declare = [&] (std::int64_t tick)
    {
        rig.from (tick, processor, "mount.declare", { text ("/proc"), osc::Value::int32 (9000), osc::Value::int32 (0), text ("Processor") });
    };
    const auto sayPair = [&] (std::int64_t tick)
    {
        rig.from (tick, processor, "mount.pair",
                  { text ("/proc"), text ("main"), text ("192.0.2.22"), osc::Value::int32 (9000), osc::Value::int32 (0) });
    };

    //  Each of the two that did change the show is a step of its own, taken back like any other.
    declare (10);
    sayPair (11);

    SUBCASE ("in a drag")
    {
        rig.set (30, firstCue, 1.0);
        sayPair (31);
        rig.set (32, firstCue, 2.0);
        declare (33);
        rig.set (34, firstCue, 3.0);
    }

    SUBCASE ("while a hand holds the value")
    {
        rig.hand (30, "node.touch", firstCue);
        rig.set (31, firstCue, 1.0);
        sayPair (32);
        rig.set (33, firstCue, 2.0);
        rig.hand (34, "node.release", firstCue);
    }

    SUBCASE ("with no drag at all")
    {
        sayPair (31);
        declare (33);
        rig.set (34, firstCue, 3.0);
    }

    //  The rig's three, the processor's two, and the drag's one.
    CHECK (rig.drainUndoSteps() == 6);
}

TEST_CASE ("undo: a hold breaks an inspector's drag as it always did, and another origin's hold breaks nothing held")
{
    HoldRig rig;

    SUBCASE ("a touch between two plain writes of one drag splits it")
    {
        rig.set (10, firstCue, 1.0);
        rig.from (11, "udp:10.0.0.5:9000", "node.touch", { text (preWaitOf (inGroupA)) });
        rig.set (12, firstCue, 2.0);

        CHECK (rig.drainUndoSteps() == 5);
    }

    SUBCASE ("another origin landing a finger leaves the window's held run whole")
    {
        rig.hand (10, "node.touch", firstCue);
        rig.set (11, firstCue, 1.0);
        rig.from (12, "udp:10.0.0.5:9000", "node.touch", { text (preWaitOf (inGroupA)) });
        rig.set (13, firstCue, 2.0);
        rig.hand (14, "node.release", firstCue);

        CHECK (rig.drainUndoSteps() == 4);
    }

    SUBCASE ("two held cues written as one node.setMany join the held run")
    {
        rig.hand (10, "node.touch", firstCue);
        rig.hand (10, "node.touch", inGroupA);
        rig.from (11, rig.window, "node.setMany", twoWaits (1.0, 2.0));
        rig.set (12, firstCue, 1.5);
        rig.from (13, rig.window, "node.setMany", twoWaits (1.7, 2.7));

        CHECK (rig.drainUndoSteps() == 4);
    }
}

TEST_CASE ("undo: dyn.reset is one step - every row of a cue's own dynamics back at once, its key untouched")
{
    //  Namespace draft 141, SC.7: eq.reset's shape for Go.dot's own dynamics stage.
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);
    REQUIRE (rig.apply (1, "cue.create", { text (mainList), osc::Value::int32 (0),
                                           text ("media"), text ("Bed"), text (firstCue) }).applied == 1);

    const auto row = [&] (const char* name) { return "/godot/cue/" + firstCue + "/" + name; };

    REQUIRE (rig.apply (10, "node.set", { text (row ("dynOn")), text ("true") }).applied == 1);
    REQUIRE (rig.apply (200, "node.set", { text (row ("dynThreshold")), text ("-10") }).applied == 1);
    REQUIRE (rig.apply (400, "node.set", { text (row ("dynKey")), text ("self") }).applied == 1);

    REQUIRE (rig.apply (600, "dyn.reset", { text (firstCue) }).applied == 1);
    CHECK (rig.document.getAttribute (row ("dynOn")) == std::string ("false"));
    CHECK (rig.document.getAttribute (row ("dynThreshold")) == std::string ("-20"));
    CHECK (rig.document.getAttribute (row ("dynKey")) == std::string ("self"));
    CHECK (rig.undoName() == "dyn.reset");

    REQUIRE (rig.apply (800, "undo").applied == 1);
    CHECK (rig.document.getAttribute (row ("dynOn")) == std::string ("true"));
    CHECK (rig.document.getAttribute (row ("dynThreshold")) == std::string ("-10"));
    CHECK (rig.document.getAttribute (row ("dynKey")) == std::string ("self"));
}

//==============================================================================
/*  UNDO KNOWS WHICH CUE IT IS TAKING BACK (namespace draft §159, BNS, BNW): a
    cue made, deleted or moved on the history, and the list changed OFF it
    between - as an agent's history of its own will (BNR). JUCE's actions undid
    by index, and here would have taken back the cue that slid into the place. */
TEST_CASE ("undo: a cue made, deleted or moved is taken back by being that cue, whatever moved around it")
{
    Rig rig;

    REQUIRE (rig.apply (0, "list.create", { text ("Main"), text (mainList) }).applied == 1);

    const auto makeCue = [&rig] (std::int64_t tick, int at, const char* name)
    {
        REQUIRE (rig.apply (tick, "cue.create", { text (mainList), osc::Value::int32 (at),
                                                  text ("memo"), text (name) }).applied == 1);
        return rig.lastAppliedArg (4);
    };

    const auto offTheHistory = [&rig] (auto&& body)
    {
        const doc::ShowDocument::ScopedUndoSuppression aside { rig.document };
        body();
    };

    const auto names = [&rig]
    {
        std::string out;
        const auto list = rig.document.findById (mainList);

        for (const auto& child : list)
            if (child.hasType ("Cue"))
                out += child["name"].toString().toStdString();

        return out;
    };

    const auto a = makeCue (100, 0, "A");
    const auto b = makeCue (200, 1, "B");
    const auto c = makeCue (300, 2, "C");
    REQUIRE (names() == "ABC");

    // Made: X at 2, then Y slips in first off the history. Undo takes back X, not B.
    const auto x = makeCue (400, 2, "X");
    REQUIRE (names() == "ABXC");
    std::string y;
    offTheHistory ([&] { y = makeCue (500, 0, "Y"); });
    REQUIRE (names() == "YABXC");

    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("cue.create"));
    CHECK (names() == "YABC");
    CHECK_FALSE (rig.document.findById (x).isValid());
    CHECK (rig.document.findById (b).isValid());

    // Deleted: B goes, Z slips in first off the history; B comes back after A.
    REQUIRE (rig.apply (600, "object.delete", { text (b) }).applied == 1);
    offTheHistory ([&] { makeCue (700, 0, "Z"); });
    REQUIRE (names() == "ZYAC");
    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("object.delete"));
    CHECK (names() == "ZYABC");

    // Moved: A to the end, Y taken away off the history; A comes back after Z.
    REQUIRE (rig.apply (800, "object.move", { text (a), text (mainList), osc::Value::int32 (99) }).applied == 1);
    REQUIRE (names() == "ZYBCA");
    offTheHistory ([&] { REQUIRE (rig.apply (900, "object.delete", { text (y) }).applied == 1); });
    REQUIRE (names() == "ZBCA");
    REQUIRE (rig.document.undo (doc::UndoDomain::document) == std::string ("object.move"));
    CHECK (names() == "ZABC");
    CHECK (rig.document.findById (c).isValid());
}

TEST_CASE ("a deleted standby goes to a cue it may stand on when the next one is switched off (audit 2026-12-26)")
{
    doc::ShowDocument document;
    const auto list = document.createList ("Main").id;
    const auto one = document.createCue (list, 0, "memo", "One").id;
    const auto two = document.createCue (list, 1, "memo", "Two").id;
    const auto three = document.createCue (list, 2, "memo", "Three").id;
    REQUIRE (document.setAttribute ("/godot/cue/" + two + "/enabled", "false").ok);
    REQUIRE (document.setAttribute ("/godot/list/" + list + "/standby", one).ok);

    REQUIRE (document.remove (one).ok);
    CHECK (document.getAttribute ("/godot/list/" + list + "/standby") == three);
}

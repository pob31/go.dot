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
    A child added, removed or moved, taken back by being that child (namespace
    draft §159, BNS, BNW).

    Two things are pinned. On a list nothing else touched, the actions land
    exactly where JUCE's own would - the one history behaves as it always did.
    And on a list changed OFF the history between a step and its undo - which
    an agent's history of its own will do (BNR) - the undo takes back the child
    it made, and puts back the child it removed beside the sibling it stood by.
    JUCE's actions, which remember an index, fail the second half: one case
    shows it, so the reason for this file stays on record.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/document/ObjectUndo.h>

#include <juce_data_structures/juce_data_structures.h>

#include <string>

namespace
{
    juce::ValueTree item (const char* name)
    {
        juce::ValueTree t { "Cue" };
        t.setProperty ("id", name, nullptr);
        return t;
    }

    /*  A list of named children, a, b, c... */
    juce::ValueTree listOf (const std::string& names)
    {
        juce::ValueTree list { "List" };

        for (const auto c : names)
            list.addChild (item (std::string (1, c).c_str()), -1, nullptr);

        return list;
    }

    std::string namesIn (const juce::ValueTree& list)
    {
        std::string out;

        for (const auto& child : list)
            out += child["id"].toString().toStdString();

        return out;
    }

    juce::ValueTree childNamed (const juce::ValueTree& list, const char* name)
    {
        return list.getChildWithProperty ("id", name);
    }

    /*  A step: one transaction holding whatever `body` does. */
    template <typename Body>
    void step (juce::UndoManager& history, Body&& body)
    {
        history.beginNewTransaction();
        body();
    }
}

TEST_CASE ("object undo: on a list nothing else touched, every action lands where JUCE's would")
{
    for (int index = -1; index <= 5; ++index)
    {
        juce::UndoManager ours, theirs;
        auto a = listOf ("abcd"), b = listOf ("abcd");

        step (ours, [&] { wfg::doc::undoable::addChild (a, item ("x"), index, &ours); });
        step (theirs, [&] { b.addChild (item ("x"), index, &theirs); });
        CHECK (namesIn (a) == namesIn (b));

        ours.undo(); theirs.undo();
        CHECK (namesIn (a) == "abcd");
        CHECK (namesIn (b) == "abcd");

        ours.redo(); theirs.redo();
        CHECK (namesIn (a) == namesIn (b));
    }

    for (const auto* name : { "a", "b", "d" })
    {
        juce::UndoManager ours, theirs;
        auto a = listOf ("abcd"), b = listOf ("abcd");

        step (ours, [&] { wfg::doc::undoable::removeChild (a, childNamed (a, name), &ours); });
        step (theirs, [&] { b.removeChild (childNamed (b, name), &theirs); });
        CHECK (namesIn (a) == namesIn (b));

        ours.undo(); theirs.undo();
        CHECK (namesIn (a) == "abcd");
        CHECK (namesIn (b) == "abcd");

        ours.redo(); theirs.redo();
        CHECK (namesIn (a) == namesIn (b));
    }

    for (int from = 0; from < 4; ++from)
        for (int to = -1; to <= 5; ++to)
        {
            juce::UndoManager ours, theirs;
            auto a = listOf ("abcd"), b = listOf ("abcd");

            step (ours, [&] { wfg::doc::undoable::moveChild (a, from, to, &ours); });
            step (theirs, [&] { b.moveChild (from, to, &theirs); });
            CAPTURE (from);
            CAPTURE (to);
            CHECK (namesIn (a) == namesIn (b));

            ours.undo(); theirs.undo();
            CHECK (namesIn (a) == "abcd");
            CHECK (namesIn (b) == "abcd");

            ours.redo(); theirs.redo();
            CHECK (namesIn (a) == namesIn (b));
        }
}

TEST_CASE ("object undo: with no history the calls are JUCE's own")
{
    auto a = listOf ("abc");
    wfg::doc::undoable::addChild (a, item ("x"), 1, nullptr);
    CHECK (namesIn (a) == "axbc");
    wfg::doc::undoable::moveChild (a, 0, 9, nullptr);
    CHECK (namesIn (a) == "xbca");
    wfg::doc::undoable::removeChild (a, childNamed (a, "b"), nullptr);
    CHECK (namesIn (a) == "xca");

    // Not the parent's: nothing, with or without a history.
    juce::UndoManager history;
    wfg::doc::undoable::removeChild (a, item ("z"), &history);
    CHECK (namesIn (a) == "xca");
    CHECK_FALSE (history.canUndo());
}

TEST_CASE ("object undo: a child made is taken back by being that child, after the list moved under it")
{
    juce::UndoManager history;
    auto list = listOf ("abcd");

    step (history, [&] { wfg::doc::undoable::addChild (list, item ("x"), 3, &history); });
    CHECK (namesIn (list) == "abcxd");

    // Off the history: something slides in ahead of x.
    list.addChild (item ("y"), 0, nullptr);
    CHECK (namesIn (list) == "yabcxd");

    history.undo();
    CHECK (namesIn (list) == "yabcd");      // x gone, and c (now where x was) kept

    // Redo puts x back after the sibling it stood by.
    history.redo();
    CHECK (namesIn (list) == "yabcxd");
}

TEST_CASE ("object undo: JUCE's own index-keyed undo takes back the wrong child in the same case")
{
    juce::UndoManager history;
    auto list = listOf ("abcd");

    step (history, [&] { list.addChild (item ("x"), 3, &history); });
    list.addChild (item ("y"), 0, nullptr);
    history.undo();

    // Index 3 now holds c: JUCE removes c and leaves x. This is why ObjectUndo exists.
    CHECK (namesIn (list) == "yabxd");
}

TEST_CASE ("object undo: a child removed goes back beside the sibling it stood by")
{
    juce::UndoManager history;
    auto list = listOf ("abcd");

    step (history, [&] { wfg::doc::undoable::removeChild (list, childNamed (list, "c"), &history); });
    CHECK (namesIn (list) == "abd");

    list.addChild (item ("y"), 0, nullptr);
    list.addChild (item ("z"), 1, nullptr);
    CHECK (namesIn (list) == "yzabd");

    history.undo();
    CHECK (namesIn (list) == "yzabcd");

    history.redo();
    CHECK (namesIn (list) == "yzabd");
}

TEST_CASE ("object undo: a child whose neighbour before has gone goes back in front of the one after, and at its index when both have")
{
    {
        juce::UndoManager history;
        auto list = listOf ("abc");

        step (history, [&] { wfg::doc::undoable::removeChild (list, childNamed (list, "a"), &history); });
        list.addChild (item ("y"), -1, nullptr);
        history.undo();
        CHECK (namesIn (list) == "abcy");
    }
    {
        juce::UndoManager history;
        auto list = listOf ("abcd");

        step (history, [&] { wfg::doc::undoable::removeChild (list, childNamed (list, "c"), &history); });
        list.removeChild (childNamed (list, "b"), nullptr);    // c's neighbour before, off the history
        list.addChild (item ("y"), 0, nullptr);
        CHECK (namesIn (list) == "yad");

        history.undo();
        CHECK (namesIn (list) == "yacd");                      // in front of d
    }
    {
        juce::UndoManager history;
        auto list = listOf ("abcd");

        step (history, [&] { wfg::doc::undoable::removeChild (list, childNamed (list, "c"), &history); });
        list.removeChild (childNamed (list, "b"), nullptr);    // both neighbours gone
        list.removeChild (childNamed (list, "d"), nullptr);
        list.addChild (item ("y"), -1, nullptr);
        list.addChild (item ("z"), -1, nullptr);
        CHECK (namesIn (list) == "ayz");

        history.undo();
        CHECK (namesIn (list) == "ayc" "z");                   // index 2, held within the list
    }
}

TEST_CASE ("object undo: a child moved goes back beside the sibling it stood by")
{
    juce::UndoManager history;
    auto list = listOf ("abcde");

    // b to the end.
    step (history, [&] { wfg::doc::undoable::moveChild (list, 1, 4, &history); });
    CHECK (namesIn (list) == "acdeb");

    list.addChild (item ("y"), 0, nullptr);
    CHECK (namesIn (list) == "yacdeb");

    history.undo();
    CHECK (namesIn (list) == "yabcde");

    history.redo();
    CHECK (namesIn (list) == "yacdeb");

    // And back towards the front: e to first, a list grown off the history,
    // e goes back after d.
    history.undo();
    step (history, [&] { wfg::doc::undoable::moveChild (list, 5, 0, &history); });
    CHECK (namesIn (list) == "eyabcd");
    list.addChild (item ("z"), -1, nullptr);
    history.undo();
    CHECK (namesIn (list) == "yabcdez");
}

TEST_CASE ("object undo: a child already back somewhere is left where it is, and a gone parent is harmless")
{
    juce::UndoManager history;
    auto list = listOf ("abc");
    const auto b = childNamed (list, "b");

    step (history, [&] { wfg::doc::undoable::removeChild (list, b, &history); });
    list.addChild (b, -1, nullptr);                 // put back off the history, at the end
    history.undo();
    CHECK (namesIn (list) == "acb");                // not added twice

    juce::UndoManager second;
    auto outer = juce::ValueTree { "Show" };
    auto inner = listOf ("ab");
    outer.addChild (inner, -1, nullptr);

    step (second, [&] { wfg::doc::undoable::addChild (inner, item ("x"), -1, &second); });
    outer.removeChild (inner, nullptr);             // the parent leaves the show
    second.undo();
    CHECK (namesIn (inner) == "ab");
    CHECK (outer.getNumChildren() == 0);
}

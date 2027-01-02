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
    A CHILD ADDED, REMOVED OR MOVED, TAKEN BACK BY BEING THAT CHILD (namespace
    draft §159, BNS, BNW).

    JUCE's own actions for these three (`juce_ValueTree.cpp`,
    `AddOrRemoveChildAction`, `MoveChildAction`) remember a NUMBER: "the child
    at index 5". Their undo removes, or puts back, or moves whatever is at that
    number when the undo comes. That is right only while nothing else changed
    the list between the step and its undo - and a show with two histories on
    it (the operator's, and an agent's, BNR) always may. The operator adds a cue
    at 5, the agent inserts one at 2, and the operator's Ctrl+Z removes the cue
    that slid into 5: not theirs, and the one they made stays.

    So the actions here remember the CHILD and its NEIGHBOURS:

      * added: the undo removes that child from wherever it now is;
      * removed: the undo puts it back after the sibling that was before it;
        when that one has gone, in front of the sibling that was after it;
        when both have, first if it was first, else at its old index, held
        within the list;
      * moved: the undo moves it back by the same rule.

    A redo finds its place by the same rule, with the neighbours the undo saw.

    On a list nothing else has touched, the three land exactly where JUCE's
    would (ObjectUndoTests pins that), so the one history behaves as it always
    did. Property writes are JUCE's own and are not here: a value put back is
    the value, whatever moved around it.

    Nothing here refuses. An undo whose parent has gone puts the child back
    into a parent no longer in the show; a child already back somewhere is left
    where it is; and one whose parent has been put inside it since stays out.
    WHOEVER MOVES THE HISTORY IS TOLD (`PutBackWatch`): a cue that went into a
    group the agent had deleted was in no list, and nothing said so (second
    reading, 2026-12-28). The agent's own history refuses before it gets here
    (BNY), with a reason a person can read.

    Each function behaves as the JUCE call of the same name does with a null
    history, and as JUCE's does with one - the same clamps, the same no-ops -
    apart from what the undo remembers.
*/

#include <juce_data_structures/juce_data_structures.h>

#include <vector>

namespace wfg::doc::undoable
{
    /** `parent.addChild (child, index, history)`, its undo keyed on the child. */
    void addChild (juce::ValueTree parent, const juce::ValueTree& child, int index,
                   juce::UndoManager* history);

    /** `parent.removeChild (child, history)`, its undo keyed on the child and
        its neighbours. Nothing when the child is not the parent's. */
    void removeChild (juce::ValueTree parent, const juce::ValueTree& child,
                      juce::UndoManager* history);

    /** `parent.moveChild (from, to, history)`, its undo keyed on the child and
        its neighbours. */
    void moveChild (juce::ValueTree parent, int from, int to, juce::UndoManager* history);

    /*  WHAT IS PUT BACK while one of these stands, on its own thread: each child,
        whether or not its parent is in any show; and whether one could not be.
        One at a time. */
    class PutBackWatch
    {
    public:
        PutBackWatch();
        ~PutBackWatch();

        PutBackWatch (const PutBackWatch&) = delete;
        PutBackWatch& operator= (const PutBackWatch&) = delete;

        std::vector<juce::ValueTree> placed;
        bool leftOut = false;

        /*  What a move of the history came to take out and found in no list:
            deleted since by the other history. The same step's taking it from
            where it was before is then not undone either (audit 2027-01-02, C60).
            And what it did take out, which goes back where the step had it from. */
        std::vector<juce::ValueTree> notThere, taken;
    };
}

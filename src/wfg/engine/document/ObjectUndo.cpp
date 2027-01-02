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

#include <wfg/engine/document/ObjectUndo.h>

#include <algorithm>

namespace wfg::doc::undoable
{
    namespace
    {
        /*  WHERE A CHILD STANDS, SAID BY ITS NEIGHBOURS: the sibling straight
            before it and the one straight after (nothing at either end), and
            its index, for when both have gone by the time the place is wanted. */
        struct Place
        {
            juce::ValueTree before, after;
            int index = 0;
        };

        Place placeOf (const juce::ValueTree& parent, const juce::ValueTree& child)
        {
            const auto at = parent.indexOf (child);
            return { at > 0 ? parent.getChild (at - 1) : juce::ValueTree(),
                     at >= 0 ? parent.getChild (at + 1) : juce::ValueTree(),
                     std::max (at, 0) };
        }

        /*  The raw index a child is INSERTED at to stand at `place`: straight
            after the sibling that was before it, while that one is still the
            parent's; else straight in front of the one that was after it;
            else first, when it was first; else its old index, held within the
            list. */
        int insertionFor (const juce::ValueTree& parent, const Place& place)
        {
            if (const auto at = parent.indexOf (place.before); place.before.isValid() && at >= 0)
                return at + 1;

            if (const auto at = parent.indexOf (place.after); place.after.isValid() && at >= 0)
                return at;

            if (! place.before.isValid())
                return 0;

            return std::clamp (place.index, 0, parent.getNumChildren());
        }

        /*  The raw index a child already in the list is MOVED to, by the same
            rule - JUCE's `moveChild` says where the child ENDS UP, so a
            neighbour on the far side of it is one place nearer once the child
            is out. */
        int destinationFor (const juce::ValueTree& parent, int current, const Place& place)
        {
            if (const auto at = parent.indexOf (place.before); place.before.isValid() && at >= 0)
                return at < current ? at + 1 : at;

            if (const auto at = parent.indexOf (place.after); place.after.isValid() && at >= 0)
                return at > current ? at - 1 : at;

            if (! place.before.isValid())
                return 0;

            return std::clamp (place.index, 0, parent.getNumChildren() - 1);
        }

        thread_local PutBackWatch* watching = nullptr;

        void putBack (juce::ValueTree& parent, const juce::ValueTree& child, const Place& place)
        {
            if (child.getParent().isValid())
                return;

            //  Its parent is inside it now: there is no putting it back.
            if (parent == child || parent.isAChildOf (child))
            {
                if (watching != nullptr)
                    watching->leftOut = true;

                return;
            }

            parent.addChild (child, insertionFor (parent, place), nullptr);

            if (watching != nullptr)
                watching->placed.push_back (child);
        }

        bool isAmong (const std::vector<juce::ValueTree>& list, const juce::ValueTree& child)
        {
            return std::find (list.begin(), list.end(), child) != list.end();
        }

        void takeOut (const juce::ValueTree& child)
        {
            if (auto parent = child.getParent(); parent.isValid())
                parent.removeChild (child, nullptr);
        }

        void moveTo (juce::ValueTree& parent, const juce::ValueTree& child, const Place& place)
        {
            const auto current = parent.indexOf (child);

            if (current < 0)
                return;

            if (const auto to = destinationFor (parent, current, place); to != current)
                parent.moveChild (current, to, nullptr);
        }

        //======================================================================
        class ChildAdded final : public juce::UndoableAction
        {
        public:
            ChildAdded (juce::ValueTree p, juce::ValueTree c, int i)
                : parent (std::move (p)), child (std::move (c)), firstIndex (i) {}

            bool perform() override
            {
                if (! done)
                {
                    done = true;
                    parent.addChild (child, firstIndex, nullptr);
                }
                else
                {
                    /*  Nor one the same step has just looked for where it moves it from,
                        and found nowhere: deleted by the other history while this step
                        was undone (C60, read by others). */
                    leftOut = watching != nullptr && isAmong (watching->notThere, child);

                    if (takenFrom.isValid() && ! leftOut)
                        putBack (takenFrom, child, redoPlace);
                }

                return true;
            }

            /*  FROM WHEREVER IT IS, AND THERE AGAIN (audit 2027-01-02, C24, C60):
                made again in the list it was made in, a cue the other history had
                deleted since came back with the Redo, and a refused Undo, which is
                put right by a Redo, left the show changed. What this took out it
                puts back where it took it, and where it took nothing it does
                nothing. */
            bool undo() override
            {
                const auto isIn = child.getParent();

                //  One it did not put back keeps the place it has for it.
                if (! leftOut || ! takenFrom.isValid())
                {
                    takenFrom = isIn;
                    redoPlace = placeOf (takenFrom, child);
                }

                if (watching != nullptr)
                    (isIn.isValid() ? watching->taken : watching->notThere).push_back (child);

                takeOut (child);
                return true;
            }

            int getSizeInUnits() override { return static_cast<int> (sizeof (*this)); }

        private:
            juce::ValueTree parent, child;
            int firstIndex;
            bool done = false, leftOut = false;
            juce::ValueTree takenFrom;
            Place redoPlace;
        };

        class ChildRemoved final : public juce::UndoableAction
        {
        public:
            ChildRemoved (juce::ValueTree p, juce::ValueTree c)
                : parent (std::move (p)), child (std::move (c)) {}

            bool perform() override
            {
                took = parent.indexOf (child) >= 0;

                if (took)
                {
                    undoPlace = placeOf (parent, child);
                    parent.removeChild (child, nullptr);
                }
                else if (watching != nullptr && gaveBack && ! child.getParent().isValid())
                {
                    watching->notThere.push_back (child);
                }

                return true;
            }

            bool undo() override
            {
                /*  NOT ONE THAT IS NOWHERE ANY MORE, when this is the other half of a
                    move: it was not in the place the step had moved it to. And one this
                    step found gone when it was last made again, only if it has just
                    been taken from there. */
                if (watching != nullptr ? ! isAmong (watching->notThere, child) && (took || isAmong (watching->taken, child)) : took)
                    putBack (parent, child, undoPlace);

                gaveBack = child.getParent().isValid();
                return true;
            }

            int getSizeInUnits() override { return static_cast<int> (sizeof (*this)); }

        private:
            juce::ValueTree parent, child;
            bool took = false, gaveBack = false;
            Place undoPlace;
        };

        class ChildMoved final : public juce::UndoableAction
        {
        public:
            ChildMoved (juce::ValueTree p, juce::ValueTree c, int to)
                : parent (std::move (p)), child (std::move (c)), firstTo (to) {}

            bool perform() override
            {
                undoPlace = placeOf (parent, child);

                if (! done)
                {
                    done = true;

                    if (const auto from = parent.indexOf (child); from >= 0 && from != firstTo)
                        parent.moveChild (from, firstTo, nullptr);
                }
                else
                {
                    moveTo (parent, child, redoPlace);
                }

                return true;
            }

            bool undo() override
            {
                redoPlace = placeOf (parent, child);
                moveTo (parent, child, undoPlace);
                return true;
            }

            int getSizeInUnits() override { return static_cast<int> (sizeof (*this)); }

        private:
            juce::ValueTree parent, child;
            int firstTo;
            bool done = false;
            Place undoPlace, redoPlace;
        };
    }

    //==========================================================================
    void addChild (juce::ValueTree parent, const juce::ValueTree& child, int index,
                   juce::UndoManager* history)
    {
        if (history == nullptr)
        {
            parent.addChild (child, index, nullptr);
            return;
        }

        /*  JUCE appends for an index out of range, with and without a history;
            the action is handed the index and does the same. */
        history->perform (new ChildAdded (parent, child, index));
    }

    void removeChild (juce::ValueTree parent, const juce::ValueTree& child,
                      juce::UndoManager* history)
    {
        if (parent.indexOf (child) < 0)
            return;

        if (history == nullptr)
        {
            parent.removeChild (child, nullptr);
            return;
        }

        history->perform (new ChildRemoved (parent, child));
    }

    void moveChild (juce::ValueTree parent, int from, int to, juce::UndoManager* history)
    {
        const auto count = parent.getNumChildren();

        if (from == to || from < 0 || from >= count)
            return;

        /*  JUCE's clamp, the same with and without a history: a destination
            past the end is the last slot. */
        if (to < 0 || to >= count)
            to = count - 1;

        if (to == from)
            return;

        if (history == nullptr)
        {
            parent.moveChild (from, to, nullptr);
            return;
        }

        history->perform (new ChildMoved (parent, parent.getChild (from), to));
    }

    PutBackWatch::PutBackWatch()  { watching = this; }
    PutBackWatch::~PutBackWatch() { watching = nullptr; }
}

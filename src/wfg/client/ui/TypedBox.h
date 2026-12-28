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
    THE BOX SOMEBODY IS TYPING IN, written before the show is saved (proofread
    2026-12-28, 09-window W1 and W10).

    A box writes what it holds when it is left or on Return, and a save leaves
    none: Ctrl/Cmd+S in the middle of a name or a level saved the show without it.
    Four boxes were written first by hand - notes, a text cue's words, a box of a
    patch, a script - and every other one was not.

    Nearly every other is a JUCE label with its editor open: in the inspector, a
    level of the mixers, a slice's name, an OSC message's address, the text part
    of a slider or of a menu that takes typing. So one rule here writes them all:
    the label takes the words as it does when somebody clicks elsewhere, through
    the same reader, and its editor is opened again with the caret where it was.
    What stands in the box then is what the label took: words its reader refuses
    are gone from it, as they are after Return.

    A SAVE NEVER SHUTS A BOX (second reading 2026-12-28). Somebody who saves in the
    middle of a word goes on typing, and with the box gone the keys are the
    window's: the next Space is GO. So a box that puts itself away with its words
    says how it is put back (`CellLabel`, `StaysOpen`); one that does not say is
    left open and unwritten; and a box whose number comes back from the show a
    moment later is not shut by its own answer (`Answer`).
*/

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>
#include <optional>
#include <utility>

namespace wfg::client::ui::typedBox
{
    /*  A CELL OF A TABLE typed in place: one label laid over whichever cell was
        clicked, put away by its owner as soon as it has its words. */
    class CellLabel final : public juce::Label
    {
    public:
        /*  Asked before a save writes it: what puts its owner back over the same
            cell afterwards, the label shown and opened again by the caller. */
        std::function<std::function<void()>()> stay;

        /*  Whether it still holds what it opened with. Its owner writes nothing
            then: a click that opened a cell and one that shut it decided nothing,
            and neither did leaving one a save has just written. */
        bool untouched() const { return getText() == openedWith; }

    private:
        void editorShown (juce::TextEditor* box) override
        {
            openedWith = getText();
            juce::Label::editorShown (box);
        }

        juce::String openedWith;
    };

    /*  And a box that is no label's and shuts itself as it writes: how it writes and
        stays instead. */
    class StaysOpen
    {
    public:
        virtual ~StaysOpen() = default;
        virtual void writeAndStay() = 0;
    };

    /*  The label being typed in, whichever window it is in, or null. JUCE makes a
        label modal while its editor is open, so there is one at most. */
    inline juce::Label* openLabel()
    {
        auto* label = dynamic_cast<juce::Label*> (juce::Component::getCurrentlyModalComponent());
        return label != nullptr && label->isBeingEdited() ? label : nullptr;
    }

    /*  Whether the box open is one of `owner`'s - a slider's own, say. Not whether
        the keyboard is there: after Return JUCE leaves it on the label. */
    inline bool openIn (const juce::Component& owner)
    {
        const auto* label = openLabel();
        return label != nullptr && owner.isParentOf (label);
    }

    /*  A text box with the keyboard that is no label's, or null. */
    inline juce::TextEditor* openBox()
    {
        auto* box = dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent());
        return box != nullptr && ! box->isReadOnly() && openLabel() == nullptr ? box : nullptr;
    }

    /*  Whether something is being typed at all - a script's editor is a box of its
        own kind. */
    inline bool typing()
    {
        const auto* code = dynamic_cast<const juce::CodeEditorComponent*> (juce::Component::getCurrentlyFocusedComponent());
        return openLabel() != nullptr || openBox() != nullptr || (code != nullptr && ! code->isReadOnly());
    }

    /*  What is typed in a label, written, and the label left open for more. Nothing
        is written where nothing was typed. */
    inline void write (juce::Label& label)
    {
        const auto* editor = label.getCurrentTextEditor();

        if (editor == nullptr || editor->getText() == label.getText())
            return;

        auto* cell = dynamic_cast<CellLabel*> (&label);
        const auto back = cell != nullptr && cell->stay ? cell->stay() : std::function<void()> {};

        //  Put away with its words, and nobody to say how it is put back: open and unwritten.
        if (label.onEditorHide != nullptr && ! back)
            return;

        const auto picked = editor->getHighlightedRegion();
        const juce::Component::SafePointer<juce::Label> kept (&label);

        //  As a click elsewhere does it: the editor goes, and the label's own reader has the words.
        static_cast<juce::Component&> (label).inputAttemptWhenModal();

        if (kept == nullptr || kept->isBeingEdited())
            return;

        if (back)
        {
            back();
            kept->setVisible (true);
        }

        if (! kept->isVisible())
            return;

        kept->showEditor();

        if (auto* again = kept->getCurrentTextEditor())
            again->setHighlightedRegion (picked);
    }

    //==============================================================================
    /*  A BOX WHOSE COMPONENT IS MADE AGAIN UNDER IT - a panel rebuilt because the
        write brought a row - carried over to the one that takes its place: the words
        it last wrote or opened with, what is typed in it now, and the caret. */
    struct Kept
    {
        juce::String held, typed;
        juce::Range<int> picked;
    };

    inline std::optional<Kept> keep (const juce::Label& label)
    {
        if (const auto* editor = label.getCurrentTextEditor())
            return Kept { label.getText(), editor->getText(), editor->getHighlightedRegion() };

        return std::nullopt;
    }

    inline void open (juce::Label& label, const Kept& kept)
    {
        label.setText (kept.held, juce::dontSendNotification);
        label.showEditor();

        if (auto* editor = label.getCurrentTextEditor())
        {
            editor->setText (kept.typed, false);
            editor->setHighlightedRegion (kept.picked);
        }
    }

    //==============================================================================
    /*  WHAT THE SHOW SAYS OF A NUMBER WHOSE BOX IS OPEN: whether it is the answer to
        what was written from that box, or somebody else's doing - the master dial, an
        undo - which the box gives way to.

        THE FIRST CHANGE AFTER A WRITE IS ITS ANSWER, whatever it says: 2.5 kHz comes
        back as 2500, 1:30 as 90, a gain of forty as twenty-four. Set against the
        words typed, each of those was somebody else's, and shut the box. */
    template <typename Value>
    class Answer
    {
    public:
        /** Something was written from the box. */
        void wrote()
        {
            waiting = true;
            before = last;
            its.reset();
        }

        /** What the show says on this pass, the box being open: whether the box may keep it. */
        bool isIts (const Value& now)
        {
            last = now;

            if (waiting && ! same (before, now))
            {
                its = now;
                waiting = false;
            }

            return waiting || same (its, now);
        }

        /** And with the box shut: everything the show says is the number's. */
        void shut (const Value& now)
        {
            last = now;
            waiting = false;
            its.reset();
        }

    private:
        static bool same (const std::optional<Value>& kept, const Value& now)
        {
            return kept.has_value() && juce::exactlyEqual (*kept, now);
        }

        std::optional<Value> last, before, its;
        bool waiting = false;
    };

    /*  A slider given what the show says, but for the answer to its own open box:
        JUCE shuts the box as the number under it moves, by however little. */
    inline void follow (juce::Slider& slider, double now, Answer<double>& answer)
    {
        if (openIn (slider))
        {
            if (answer.isIts (now))
                return;
        }
        else
        {
            answer.shut (now);
        }

        slider.setValue (now, juce::dontSendNotification);
    }
}

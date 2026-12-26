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
    THE SHOW'S BINDINGS, AS THE WINDOW READS THEM (namespace draft §74, BD.11):
    every binding's rows off the tree, in the show's order, and the words a row
    says them in - what moves it, how, what it moves, and when it is live. Std
    only, so a test reads them with no window.
*/

#include <wfg/client/model/MidiPorts.h>

#include <string>
#include <vector>

namespace wfg::tree
{
    class TreeSnapshot;
}

namespace wfg::client::model
{
    struct BindingRow
    {
        std::string id;
        std::string name;
        std::string cue;                    ///< empty: live while the show is open
        bool enabled = true;

        std::string source = "midi";
        std::string port;
        int channel = 0;
        std::string type = "controlChange";
        int number = 0;
        std::string address;
        int argument = 0;

        std::string control = "absolute";
        std::string target;
        bool pickup = true;
        bool feedback = false;

        std::string command = "go";         ///< control command (§162): what a press runs
        std::string fromCue;                ///< command goFrom: the cue the GO is from

        //  The scaling (§162), as the show spells each number, for the row that opens below.
        std::string curve = "own";          ///< own | linear | faderDb
        std::string inLow, inHigh, outLow, outHigh, speed, deadZone;
        bool invert = false;

        bool operator== (const BindingRow&) const = default;
    };

    /*  A COMMAND A BUTTON MAY RUN (namespace draft §162), as the menu offers
        it: the row's word and what the window calls it. The show's transport,
        in the order its buttons stand. */
    struct CommandChoice
    {
        const char* word;
        const char* label;
    };

    const std::vector<CommandChoice>& commandChoices();

    /*  THE CURVES (§162), as the open row's menu offers them: the row's word
        and its words for a person. */
    const std::vector<CommandChoice>& curveChoices();

    /*  WHICH NUMBERS THE OPEN ROW SHOWS for a binding, by how its control moves
        and its curve: the travel's two ends for absolute and rate, the two
        output numbers unless the curve is the number's own, speed and dead zone
        for rate, invert for all three; a button shows none of them. */
    struct ScaleFields
    {
        bool in = false, out = false, curve = false, invert = false, rate = false;
    };

    ScaleFields scaleFieldsFor (const BindingRow& row);

    /*  A CUE A GO MAY BE FROM: every top-level cue of a show list - a cart's
        have no standby - by list, as "12 Door". */
    struct GoFromChoice
    {
        std::string list;           ///< the list's name
        std::string cue;
        std::string words;
    };

    std::vector<GoFromChoice> goFromChoices (const tree::TreeSnapshot& snapshot);

    /** Every binding of the show, in its order. */
    std::vector<BindingRow> readBindings (const tree::TreeSnapshot& snapshot);

    /*  WHAT MOVES IT: "Desk · ch 2 · CC 7", "any port · note 60", "OSC
        /desk/fader/1 · argument 2" - a port by the show's name for it - and
        "nothing yet" when it names no control. */
    std::string movedByWords (const BindingRow& row, const std::vector<PortRow>& ports);

    /** How its control moves, as one word for the row: Absolute, Relative, Rate, Button. */
    std::string howWords (const std::string& control);

    /** The next way round. */
    std::string nextControl (const std::string& control);

    /*  HOW A CONTROL MAY MOVE, as the menu on "How" offers it: the row's word,
        its one word, and what kind of control it suits - so somebody who does
        not know the words sees which is theirs. */
    struct ControlChoice
    {
        const char* word;
        const char* label;
        const char* suits;
    };

    const std::vector<ControlChoice>& controlChoices();

    /*  WHAT IT MOVES: a cue's row as the cue's number and name and the row
        ("12 Door · level"); on a binding of a cue, a row of its own by name
        ("its level"); a device's node as its address; "nothing yet" when it
        names nothing. A button's command: "GO", "GO from 12 Door", "Esc". */
    std::string movesWords (const BindingRow& row, const tree::TreeSnapshot& snapshot);

    /** When it is live: "all show", or "while 12 Door runs". */
    std::string liveWords (const BindingRow& row, const tree::TreeSnapshot& snapshot);

    /*  THE ADDRESS IT WRITES, as the engine composes it: its target when that
        is an address, its own cue's row when it names one. Empty otherwise. */
    std::string targetAddressOf (const BindingRow& row);

    /*  WHY IT MOVES NOTHING, in a sentence, or empty (audit 2026-12-26, B116):
        its target taken out of the show, a device's address the device has not
        got, a plugin that is not there - the engine finds no number to read a
        range from and writes nothing. Nothing said of one switched off, one
        with no target yet, or a plugin still loading. A button's GO from a cue
        that has gone is said too. Words mine, owed the author's. */
    std::string bindingProblem (const BindingRow& row, const tree::TreeSnapshot& snapshot);

    /** The bindings that write this address. */
    std::vector<BindingRow> bindingsOn (const std::vector<BindingRow>& rows, const std::string& address);

    /** The binding listening for Learn (`/godot/engine/bindingLearn`), or empty. */
    std::string bindingLearning (const tree::TreeSnapshot& snapshot);
}

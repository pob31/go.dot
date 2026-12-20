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
    What a right-click on a cue of the list offers, and what each line does.

    The author, 2026-12-20, seven requests for the cue list's right-click:
    a group's type changed; a sound in a group preloaded by its header, "same
    for OSC, MIDI cues and other types that can be added to the header"; fades
    and stop cues made for a cue; a sound's or a movie's file changed; a movie
    not yet converted, converted to Hap; a sound looped and repeated; cut, copy
    and paste on every kind of row (namespace draft §175). And "You can come up
    with other suggestions" - the lines that are mine say so there. Then, the
    same day, after trying it: "We could also have the DCA selection for the
    relevant cues" (BUD).

    THE LINES ARE DECIDED HERE AND DRAWN BY THE LIST, as the new-cue lists are
    (NewCueMenus.h): what is offered depends on the cue under the hand, on what
    else is picked, and on what the engine would refuse - none of which needs a
    window to be asserted. The three pictures for cut, copy and paste, and the
    lines that copy a cue's identifier for a patch or a script, stay the
    list's own: they were there before this, and they are not about the show.

    A LINE ACTS ON EVERY PICKED CUE IT FITS, where it writes a value: a type
    onto three picked groups, a loop onto five picked sounds, a preload mark
    onto the picked members - PRD §4.12's "repetition of an assignment is
    multi-select edit". A right-click on a row that was not picked picks it
    first, so the row under the hand is always among them. A line that MAKES
    something - a fade, a stop, a file chosen, a conversion - is about the cue
    under the hand alone.

    AND NOTHING IS OFFERED THAT COULD HAVE BEEN KNOWN TO BE REFUSED: under the
    lock the lines that edit are not there; a group is offered the types the
    engine would let it become; a sound of several slices is told where its
    slices loop instead of being offered a loop that could not say which.

    std only, like the rest of model/.
*/

#include <wfg/client/model/NewCueMenus.h>
#include <wfg/client/model/ShowModel.h>

#include <string>
#include <utility>
#include <vector>

namespace wfg::tree { class TreeSnapshot; }

namespace wfg::client::model
{
    /** What a line of the right-click does, for the window to send. */
    enum class RowAct
    {
        none,
        groupType,      ///< each of `cues`, a group, becomes line `choice` of groupChoices()
        wrap,           ///< `cues` are put in a new group, line `choice` of groupChoices()
        preload,        ///< `cues` are prepared by the header of group `argument`; empty takes the mark off
        toHeader,       ///< the clicked cue, and the picked cues with it, into the header of group `argument`
        toFooter,       ///< the same into its footer
        aimed,          ///< a new cue, line `choice` of aimedChoices(), aimed at the clicked cue and placed after it
        chooseFile,     ///< the clicked cue's file chosen from the disk
        revealFile,     ///< the clicked cue's file shown in its folder
        convert,        ///< the clicked movie converted: `argument` is "<scope> <format>", as `media.convert` takes them
        stopConversion, ///< the clicked movie's conversion stopped
        loop,           ///< `cues` play `argument` passes: "0" for ever, "1" once through
        repeats,        ///< the same, the count asked for first
        dca,            ///< `cues` assigned to DCA `argument`; empty takes them off any
        enable,         ///< `cues` written `enabled` = `argument`
        flag,           ///< F, on what is picked
        remove          ///< what is picked deleted
    };

    /*  A LINE AS IT IS DRAWN: a heading, a line to click, a greyed sentence or
        a rule. `under` is the title of the submenu it stands in, and empty at
        the top: consecutive lines under one title are one submenu. */
    struct RowMenuLine
    {
        enum class Kind { header, item, note, separator };

        Kind kind = Kind::item;
        std::string text;
        std::string under;
        RowAct act = RowAct::none;
        int choice = -1;
        std::string argument;
        bool ticked = false;
        std::vector<std::string> cues;
    };

    /*  WHAT THE TREE DOES NOT SAY, handed in by the window: whether the show
        may be edited, and of the clicked cue's movie - whether it plays as a
        preview (the renderer decides that by opening the file), whether it is
        being converted, and whether this machine has FFmpeg to convert it
        with. `flagWords` is what F would do now, as the Edit menu says it;
        empty leaves the line out. */
    struct RowMenuFacts
    {
        bool editable = true;
        bool preview = false;
        bool converting = false;
        bool ffmpeg = false;
        std::string flagWords {};
    };

    /*  THE CUES A RIGHT-CLICK CAN MAKE FOR THE ONE UNDER THE HAND: a fade, a
        fade out and stop - a fade to silence that stops what it faded - and
        the transport list's lines that take a target, the take's four left to
        the button's own list. Each is born aimed (`Choice::aimed`). */
    const std::vector<Choice>& aimedChoices();

    /*  The lines for a right-click on `clicked`, `picked` being every cue
        picked once that click has picked its row. Empty when `clicked` is not
        a cue of `rows`. */
    std::vector<RowMenuLine> rowMenu (const tree::TreeSnapshot&, const std::vector<Row>& rows,
                                      const std::string& clicked, const std::vector<std::string>& picked,
                                      const RowMenuFacts&);

    /*  WHICH LINE OF groupChoices() A GROUP IS NOW, by its three words, or -1
        for one that is none of them - a pool. The line that says the most
        about it wins: a shuffle is an automatic sequence too. */
    int groupTypeOf (const std::string& mode, const std::string& advance, const std::string& selection);

    /*  WHAT MAKES `groups` THAT TYPE, as one `node.setMany`: the line's own
        settings on each, `advance` before `mode` - a member of a time group
        must be paced by the machine at every step of the write - and an
        automatic sequence told to play in order, or a group that was a
        shuffle would stay one. */
    std::vector<std::pair<std::string, std::string>> groupTypeWrites (const std::vector<std::string>& groups,
                                                                     const Choice& type);

    /*  WHAT A LOOP FROM THE LIST WRITES (namespace draft §175). A sound or a
        movie with ONE range takes the count on it - those are `writes`, one
        `node.setMany`. One with NO range is given one over the whole of what
        it plays, from its start offset to its end, born with the count
        (`whole`, one `range.create` each) - unless the count is one pass,
        which is what it plays already. One with several is left as it is and
        named in `said`, and so is one whose length is not known yet. */
    struct LoopPlan
    {
        struct Whole
        {
            std::string cue;
            double in = 0.0;
            double out = 0.0;
        };

        std::vector<std::pair<std::string, std::string>> writes;
        std::vector<Whole> whole;
        std::string said;       ///< for the foot: what was done, and what was left
    };

    LoopPlan loopPlan (const tree::TreeSnapshot&, const std::vector<std::string>& cues, int loops);
}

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
    A row dragged inside the cue list: what letting go would do.

    The author (2026-09-18): "Can we have drag and drop reordering? Can we
    also have drag and drop onto a fade to set its target?" The page declined
    dragging - a row that moves under the pointer while the tree is re-fetched
    is a fight nobody wins - and a compiled window has no poll to fight, so
    this is the first place the gesture is offered.

    THREE ANSWERS, TOLD APART BY WHERE ON THE ROW THE HAND IS, and said while
    it is still in the air. The middle band of a fade or a stop cue means
    "aim at this one": the fade's target becomes the dragged cue. The middle
    band of a group means "into this one": the dragged cue goes to the end of
    the group's members. Everywhere else means "after this one", in the row's
    own container - the same reading a dropped file gets (`fileDropAt`), and
    for the same reason: it is the one that needs no second gesture. A file
    differs on one row: the name of an open group, which for a file is the
    group's first place, since no header band is grown under it.

    THE INDEX IS `object.move`'S, which is a MEMBER POSITION in the list as it
    stands with the dragged cue still in it. Dropped after a member that is
    BELOW it in the same container, the cue lands at that member's position
    and ends up directly after it (the document's own arithmetic, in
    ShowDocument::move); dropped after one ABOVE it, or into another
    container, it takes the position after that member. One rule here, so the
    drawing and the dropping cannot disagree.

    AND A CUE MAY BE NAMED BY ITS NUMBER OR ITS NAME, not only its identifier
    (author: "can we also use its user ID"): a fade's target typed as "1.3"
    or "Thunder" is resolved HERE to the identifier the document stores. The
    number is the operator's and "never an identity" (the parameter table's
    own words); what is written is the identity, so renumbering during tech
    breaks nothing. Ambiguity - two cues called Thunder - answers nothing
    rather than guessing, and the window says so.

    std only, like the rest of model/.
*/

#include <wfg/engine/tree/TreeSnapshot.h>
#include <wfg/client/model/ShowModel.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace wfg::client::model
{
    enum class DropKind
    {
        none,       ///< letting go here does nothing: the row itself, or a band
        after,      ///< `object.move` into `container` at `index`
        into,       ///< `object.move` into the group `container`, at its end
        target,     ///< `node.set <cueId>/target <dragged>`
        preset,     ///< `node.set <dragged>/preset <cueId>`: prepared by that group's header
        header,     ///< move into the header of the group `cueId`, made first if it has none
        footer,     ///< move into the footer of the group `cueId`, made first if it has none
        clearPreset,///< `node.set <dragged>/preset ""`: no longer prepared ahead
        persistent, ///< move into the persistent section of the list `container`, made first (§30, S5)
        pool        ///< `cue.pool <dragged> <cueId>`: pooled with that clip, or into that pool (§168)
    };

    struct Drop
    {
        DropKind kind = DropKind::none;
        std::string container;   ///< for after/into: the list or group moved into; for persistent: the list
        int index = -1;          ///< for after: the member position; -1 is the end
        std::string cueId;       ///< for target: the fade or stop being aimed

        /*  WHY LETTING GO HERE DOES NOTHING, when there is a reason worth a
            sentence: the kind is `none` and this says so while the hand is
            still in the air, rather than the drop being sent and refused - or,
            worse, accepted and then ignored. Empty for every other `none`,
            which is the row itself or a heading, and needs no telling. */
        std::string refused;
    };

    /*  WHAT A PERSISTENT SECTION KEEPS RUNNING (PRD §3.29, decision S; mic
        since Phase 9b; video, process, script and time groups since §151):
        media, mic, video, OSC, MIDI, process and script cues and time groups - the kinds the engine's
        `solvePersistent` re-asserts. A fade asserts nothing, a stop is what
        SUSPENDS an assertion and a group is a lifetime rather than a state, so
        the engine takes any of them into the section and then ignores it, with
        a validate warning nobody reads at the moment of the drag. A memo is
        ignored without even the warning. This is that rule asked first, so the
        window can refuse the drop in words instead (namespace draft §30, S5). */
    bool persists (const Row& cue);

    /*  The sentence a refused drop into the persistent section is said with:
        which kinds the section keeps running, and that `cue` stays where it
        is. */
    std::string notPersistent (const Row& cue);

    /*  WHAT A SAMPLER GROUP TAKES AS A MEMBER (namespace draft §39): a sound,
        and not one locked to a movie, since the hand plays a sampler's members
        from strips and only a sound has one. The engine refuses the rest too;
        this is the sentence the hand reads while it still holds the cue. */
    bool samplerTakes (const Row& cue);
    std::string notForASampler (const Row& cue);

    /*  A CLIP DROPPED ON ANOTHER CLIP POOLS THEM (namespace draft §168; the
        author, 2026-12-15: "Pool them"). The middle band of a row - the same
        band that aims a fade and goes into a group - over a clip of the
        dragged clip's own sampler bank, over a pool of that bank, or over a
        clip inside such a pool, is `cue.pool <dragged> <onto>`: onto a clip
        a new pool is made in its place, holding the two; onto a pool, or a
        clip of one, the dragged clip joins that pool - so `cueId` names the
        POOL then, never the clip inside it, which the engine would refuse.
        The bands above and below stay "after", and a move into or out of a
        pool's rows is still an `object.move` (P.5 dissolves a pool it leaves
        with one clip).

        Nothing - and `dropFor`'s answer stands - when the drag is not a
        clip of a bank (a group, a fade, a pool itself, which is never put
        in a pool), when the row is no clip or pool of the same bank, or when
        the dragged clip is already in the pool the drop names: today's
        reorder is what such a hand means. A movie dragged with its locked
        sound, or onto one, is a `none` that says why (BRC). */
    std::optional<Drop> poolDropFor (const std::vector<Row>& rows, std::size_t at, const Row& dragged,
                                     double fraction);

    /*  SEVERAL PICKED, ONE POOLED AT A TIME: the sentence a pool drop is
        refused with while `picked` cues are carried. Said by the list, which
        alone knows what is picked. */
    std::string poolOneAtATime (std::size_t picked);

    /*  WHICH COLOUR SAYS WHAT LETTING GO WOULD DO (author, 2026-09-21: "so the
        drag and drop has a clear colour coding for the user to be sure what
        they're doing").

        Four of these kinds land ON a row rather than between two rows, and
        every one of them used to light it the same green - so the hand had to
        remember which modifier it was holding to know which of four quite
        different things was about to happen. They are told apart by tone now:
        green into a group, blue for a fade being aimed, red for a mark that
        this group's HEADER prepares the cue, purple into a footer - and,
        since §168, teal for two clips made one pool, drawn as a frame within
        a frame rather than one frame, so its shape tells it apart too.

        A THEME TOKEN AND NOT A COLOUR, because this library names no JUCE type
        and because the four are rethemeable like everything else. The kinds
        that draw a LINE between two rows rather than lighting one - `after` -
        and the ones that draw nothing keep the plain tone; `dropTone` answers
        `drop-into` for them, which nothing reads.

        Colour is not the only carrier (§4.8): `describe` below says the same
        thing in a sentence under the list, and always has. */
    std::string dropTone (DropKind kind);

    /*  THE CONTAINER A ROW IS IN, as `object.move` names it: a member's is its
        parent; a row inside a header, a footer or a persistent section is in
        that section, whose own identifier the row carries. */
    std::string containerOf (const Row& row);

    /*  SHIFT+ALT ONTO A GROUP TITLE MOVES THE CUE INTO ITS FOOTER (author,
        2026-09-18: "the footer items are moved to the footer with shift+alt
        drag and drop on the group title, or drag and drop directly in the
        footer if it already exists"). A group's footer takes any cue; the
        window makes the footer first when the group has none. */
    Drop footerDropFor (const Row& over, const Row& dragged);

    /*  A DERIVED HEADER LINE DRAGGED (author, 2026-09-18: "dragging a preset
        line out of the header should remove it from the header; if it falls
        on a different group top line or header, then move this preset").
        The line is the mark, so dragging it moves the mark: onto a group the
        cue is inside, or that group's header band, and the cue is prepared
        there instead; onto the group it already names, nothing; anywhere else
        - another row, or no row at all - and the mark is cleared. `over` is
        null when the hand let go on nothing. */
    Drop presetLineDropFor (const Row* over, const std::string& cueId, const std::string& current,
                            const std::vector<Row>& rows);

    /*  EDITING IN THE LIST (author, 2026-09-18: "edit the userID, name,
        prewait, duration and postwait right in the cue list by double
        clicking"). Which attribute a column writes, or nothing when that
        column is not the cue's to write: a media cue's duration is its
        file's and a memo has none, so only a fade's or a stop's is a box -
        and a timecode cue's, whose time is its `length` (namespace draft §59). */
    enum class EditCell { none, number, name, preWait, duration, postWait };

    std::string editAttributeFor (EditCell cell, const std::string& kind);

    /*  AND FOR A ROW, which knows more than its kind: a time group's member's
        time column is its `at` (namespace draft §60, TG.10), so its cell
        writes that, whatever kind of cue it is. Every other row as its kind. */
    std::string editAttributeFor (EditCell cell, const Row& row);

    /*  What letting go of `dragged` over `over` would do, `fraction` being how
        far down the row the pointer is (0 at the top, 1 at the bottom).

        THE PERSISTENT BAND IS ALWAYS DRAWN since 2026-10-05 (namespace draft
        §30, S5: "Permanent cues have disappeared" - nothing had removed them,
        but a list with no section drew no band and offered nothing to drop
        on). Letting go on it moves the cue into the section, or answers
        `DropKind::persistent` when the list has none yet, for the window to
        make it first. A cue the section would ignore is refused there and
        after any of its rows, with `refused` saying why. */
    Drop dropFor (const Row& over, const Row& dragged, double fraction);

    /*  LEAVING A GROUP BY ITS END (author, 2026-09-25: "It's hard to move a
        cue out of group to place it right below it. It always gets moved back
        into the group at the last position.").

        The line under the last row drawn inside a group is also the line
        above whatever follows the group, and how high the hand is cannot tell
        "after this row" from "after the group this row ends". How far LEFT it
        is can: the rails stand one indent apart, and `depth` is the level the
        pointer is over. The answer is the row the drop lands after - the
        deepest of the rows that end at `rows[at]`, the row itself and each
        group it is the last row of, that is no deeper than `depth`. Never a
        group the next row is still inside, so the choice never reaches
        further out than the line on screen really is. */
    const Row* endingAt (const std::vector<Row>& rows, std::size_t at, int depth);

    /*  `dropFor` with that choice made: over a cue row's AFTER bands, the drop
        lands after `endingAt`'s row; on a group's or a fade's middle band, and
        on anything that is not a cue row, it is `dropFor` over the row itself.
        `landed`, when given, is the depth the cue lands at - where the line
        that shows it starts.

        AND ON A HEADER BAND, `headerMarkFor` first: the one drop whose answer
        depends on where the dragged cue sits, which a lone row cannot say.
        On a clip's or a pool's middle band, `poolDropFor` first, for the
        same reason: which bank and which pool are the rows' to say (§168). */
    Drop dropAtDepth (const std::vector<Row>& rows, std::size_t at, const Row& dragged,
                      double fraction, int depth, int* landed = nullptr);

    /*  A GROUP'S FIRST PLACE (the author, 2026-10-24: "When dragging an item
        to be the first item of a group, the green target line appears briefly
        and then the header opens and the target to place as the first item
        disappears"). The line under an open group's title is "after the
        group", and the hand reaching the title grows the header's empty band
        under it, which is "into the header" all through - so the gap the eye
        reads as the group's first place had nothing behind it. It is the
        lower part of that empty band, and the upper part of the first
        member's row: `object.move` into the group at position nought. Nothing
        when `rows[at]` is neither; a `none` drop, refused or not, where the
        move cannot be. Said "first in" the group (`describe`). */
    std::optional<Drop> firstPlaceFor (const std::vector<Row>& rows, std::size_t at, const Row& dragged, double fraction);

    /*  WHERE A FILE DROPPED FROM OUTSIDE THE WINDOW MAKES ITS CUES (author,
        2026-09-25: "Drag and dropping a media file on a group places the new
        media cue after the group and requires moving it into the group
        afterwards"). The file drop asked only which row was under the hand
        and made the cues after it, in that row's container - so a group's own
        row put them after the group, however open it was.

        Now the row is read as a dragged row's is, in `cue.create`'s terms: a
        parent and a MEMBER position, with nothing of the list taken out.

          - The middle band of a group's row is INTO the group, at the end of
            its members, the row lit - as for a dragged row.
          - The rest of an OPEN group's row is its FIRST place. The line under
            its name is drawn above its first member, so that is where the
            cues go; they used to land after the whole group, out of sight.
          - The rest of any other cue's row is AFTER it; under the last row of
            a group, the hand's x says how far out, as `endingAt` says.
          - A header, footer or persistent row, a band and a header line all
            answer the end of their group's members, with no line drawn: a
            create reaches members only, and a line would promise otherwise.

        One file onto one media cue NAMES its file instead - the caller's to
        tell first, since that needs the count of files. */
    struct FileDrop
    {
        std::string parent;     ///< the list or group the cues are made in; empty makes none here
        int index = -1;         ///< the member position of the first cue; -1 is the end
        bool lit = false;       ///< drawn as the row lit rather than a line under it
        int depth = -1;         ///< the depth the line starts at; -1 draws no line
        std::string words;      ///< said while the file is in the air
    };

    FileDrop fileDropAt (const std::vector<Row>& rows, std::size_t at, double fraction, int depth);

    /*  The identifier of the one cue `text` names: by identifier, else by
        number, else by name. Empty when none does, or more than one. */
    std::string resolveCueRef (const std::string& text, const std::vector<Row>& rows);

    /*  EVERY CUE OF A LIST by its identifier, number and shown name - whatever is
        folded in the window - as rows with nothing else in them (audit
        2026-12-26, B165). */
    std::vector<Row> namesOfList (const tree::TreeSnapshot& snapshot, const std::string& listId);

    /*  THE PRESET GESTURE (author, 2026-09-18: "drag and drop with alt onto
        a group label adds this cue to the header"): with alt held, letting
        go on a group the dragged cue is INSIDE marks the cue as prepared by
        that group's header - one write to the cue's `preset`, which is the
        decision; the header line is a reading of it (§13.7). A group the cue
        is not inside is refused here, because the engine would only warn
        that no header will ever prepare it. */
    Drop presetDropFor (const Row& over, const Row& dragged, const std::vector<Row>& rows);

    /*  A MEMBER DROPPED ON ITS OWN GROUP'S HEADER BAND IS MARKED, NOT MOVED
        (namespace draft §30, decision QZ). The author, 2026-10-05: "The cues
        moved to the preset were not preloaded but started when the group was
        going to be next." A header is a place, and a cue moved into one leaves
        the body and plays before the members at the GO, audibly. What they
        wanted was the mark, which leaves the cue where it is and has the
        group's header get it ready when the pointer parks there - and which
        only alt-drop and the ctrl/⌘-arrows could set.

        So letting go on the header band of a group the dragged cue sits in
        the BODY of, at any depth, is the preset gesture with no modifier: one
        write to the cue's `preset`. Only the body: a cue in that group's own
        header or footer is not one of its members and is moved as before (to
        the end of the header), and so is a cue from outside the group, which
        is what a header is for. Only the band, too: after one of the header's
        own rows is still a place in the header.

        Nothing when the band is not this gesture, and `dropFor` answers.
        Already marked for that group, the answer is a `none` that says so. */
    std::optional<Drop> headerMarkFor (const Row& over, const Row& dragged, const std::vector<Row>& rows);

    /*  The groups `cueId` is inside, innermost first, by the rows' parent
        chain; the list itself is not among them. */
    std::vector<std::string> ancestorsOf (const std::string& cueId, const std::vector<Row>& rows);

    /*  CTRL/⌘-UP AND -DOWN MOVE THE PRESET THROUGH THE ANCESTORS (author:
        "this way we can move the preload/preset up or down nested groups").
        Up is outward, towards the list: from no preset to the innermost
        group, then each group further out, stopping at the outermost. Down
        is inward, ending at no preset. Nothing to move to answers nothing. */
    std::optional<std::string> presetStep (const std::string& cueId, const std::string& current,
                                           int direction, const std::vector<Row>& rows);

    /*  The words a drop is announced with, for the reader; empty for none.

        `intoTimeline` says the container the cue would land in is a TIMELINE
        group, whose members start together at entry, each offset by its own
        pre-wait - so their order on screen is not the order they play in,
        and a reorder there changes the reading and nothing else. The author
        moved cues about in one and found "discrepancies between the displayed
        order and the playing order" (2026-09-18); this is where the window
        says so, before the hand lets go.

        A MARK AND A MOVE INTO A HEADER OR A FOOTER NAME A GROUP, and `over`
        is then best the group's own row (`groupNamedBy`): over a band, the
        row's own name is the word "header", and the words came out as "into
        header's header". */
    std::string describe (const Drop& drop, const Row& over, bool intoTimeline);

    /*  The row whose name `describe` should say for `drop` over `over`: the
        group a mark or a header or footer move names, when it is among
        `rows`, else `over` itself. */
    const Row& groupNamedBy (const Drop& drop, const Row& over, const std::vector<Row>& rows);
}

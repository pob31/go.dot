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
    The show, in memory: what someone decided (PRD §4.10).

    A juce::ValueTree, because PRD §3.20 says so and means it — document, undo
    and diff then share one substrate, and Phase 5's per-domain undo histories
    port from WFS-DIY rather than being invented. What this class adds around it
    is the discipline the raw type does not have:

      * every value is TYPED. juce::var will happily hold the string "1" where
        an integer belongs, and ValueTree's own comparison then says the two are
        equal — so a typed write over a string-typed property is silently
        dropped. That is a live defect in WFS-DIY (its harness lists it), and it
        is why nothing here goes near ValueTree::fromXml and why every write
        lands through one function.
      * every value is CHECKED against the schema before it lands. There is no
        path that writes an unknown attribute or an out-of-range number.
      * every object is IDENTIFIED, and the registry knows which identifiers are
        in use.
      * a child is built completely before it is added, so a listener never sees
        a half-made object with no identifier.

    AN UNDO MANAGER PER DOMAIN since PR 5.4, and the two measured hazards that
    kept one out until then are answered rather than gone.

    With a manager attached, ValueTree::setProperty compares through var::equals,
    where "1" == 1, so a typed write over a string-typed property would be
    dropped with no refusal and no log record - the silent drop above,
    reintroduced by the phase that attaches the manager. What answers it is that
    every var in this document is built by `toVar` from a value the schema has
    already parsed, so the type is the row's and never the text's. That is only
    true while the READER agrees, and CanonicalXml writes properties through a
    hand-written copy of the same switch, so UndoTests pins the two against each
    other: it is the one hazard here that no reviewer can see in a diff.

    And UndoManager stamps each transaction with Time::getCurrentTime(), which
    is a wall-clock read on the apply path. It is the one this engine sanctions,
    and it is named rather than hidden: it happens once per non-empty
    transaction, the stamp is stored and read by nothing here, and the
    alternative is re-implementing JUCE's three actions and their coalescing
    arithmetic in the subsystem PRD §4.3 says trust rests on.

    THE WRITE CHOKE POINT DOES NOT TAKE AN UNDO MANAGER, and never did - the
    sentence that said it did was stale for four phases and is corrected here.
    `setAttribute`, `insertObject`, `remove` and `move` ASK for the history a
    write belongs on, which is what lets a row's `persist` column decide whether
    the write is undoable at all: the show half goes on the stack and the state
    half does not (namespace draft §14.9).

    THREADING: none of its own. The engine's tick thread owns this object and is
    its only writer and only direct reader; server threads read a published
    snapshot instead. See Engine.h.
*/

#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/MediaEdit.h>
#include <wfg/engine/document/OutputLayout.h>
#include <wfg/engine/document/Schema.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/audio/AudioSettings.h>

#include <juce_data_structures/juce_data_structures.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace wfg::doc
{
    /*  WHICH HISTORY A WRITE GOES ON (namespace draft §14.9). One today, and
        the second is reserved so that its arrival is a row rather than a
        redesign.

        `document` holds everything a `persist == show` row or a structural door
        writes: names, kinds, order, routes, ranges, fades, mounts - what
        someone decided (PRD §4.10). A second entry is reserved for parameter
        and binding writes, should they ever be undoable, and the reason they are separate is the reason there
        is an enum at all: a fader ridden through an act emits hundreds of
        writes, and folded into one history they would bury the three edits
        somebody actually made. An operator reaching for Undo after a mistyped
        cue name would get their level back instead - a fader jumping during a
        show, from a keystroke whose whole purpose was to undo a piece of
        typing. */
    enum class UndoDomain
    {
        document
    };

    /** How many histories a document holds. */
    inline constexpr std::size_t undoDomainCount = 1;

    /** The word a client spells a domain with, for `undo` and `redo`. */
    std::string_view undoDomainWord (UndoDomain domain) noexcept;

    /** The domain a word names, or nothing for one the enum does not carry -
        which is a `bad-value` and never a silent fall back to `document`. */
    std::optional<UndoDomain> undoDomainForWord (std::string_view word) noexcept;

    /*  THE ONE JUDGE OF A TIMECODE CUE'S START (namespace draft §59, AHF): the
        label as it is stored - `HH:MM:SS:FF`, with colons whatever it was
        typed with - or nothing for text that is not a label. Asked at the
        three doors a `from` comes through: `setAttribute`, the attributes a
        cue is born with (`insertObject`), and `validate()`, which refuses a
        file carrying one that does not read. One function, so a label the
        write door takes is never one the next load refuses. Whether the
        show's rate HAS that label is a warning (`warnings()`), not this. */
    std::optional<std::string> readTimecodeLabel (std::string_view text);

    /*  THE ONE JUDGE OF A TIME GROUP MEMBER'S START (namespace draft §60,
        AIL), read under the source its group names: `ltc` and `mtc` a
        timecode label, stored with colons as `readTimecodeLabel` stores one;
        `clock` a time of day, `HH:MM:SS`, as a clock trigger's `at` is read;
        an empty source - a cue that is not a time group's member - either of
        the two. Empty text is a member that never fires, and is kept, and
        warned (`warnings()`). Nothing for text that does not read. Asked at
        the write door and at a cue's birth against its group's source, and by
        `validate()` against no source at all - a group whose source changed
        keeps what was written, and `warnings()` names what no longer reads. */
    std::optional<std::string> readMemberTime (std::string_view text, std::string_view source);

    /*  The outcome of anything that changes the document. `reason` is a code
        from wfg::reason when it failed, so a command can return it unchanged
        and the log records the same word every time. */
    struct EditResult
    {
        bool ok = false;
        std::string reason;
        std::string id;          ///< the object created or touched, when there is one
        std::string detail;      ///< with a refusal: what it was about, where the reason alone cannot say

        static EditResult failed (std::string reasonCode, std::string about = {})
        {
            EditResult r;
            r.reason = std::move (reasonCode);
            r.detail = std::move (about);
            return r;
        }

        static EditResult succeeded (std::string objectId = {})
        {
            EditResult r;
            r.ok = true;
            r.id = std::move (objectId);
            return r;
        }
    };

    /*  Where an address points. Produced by resolve(); the writer and the reader
        both go through it so that "/godot/cue/K7Q2M9X4/name" means exactly one
        thing. */
    struct Resolved
    {
        juce::ValueTree node;
        const Attribute* attribute = nullptr;

        /*  The address names a real node that the document does not hold: a
            derived value, computed from the structure and published read-only
            by the parameter tree. Writing to one is refused as read-only,
            because the address is not what is wrong with the request; reading
            one from the document gives nothing, because the document genuinely
            does not have it. */
        bool isDerived = false;

        bool isValid() const noexcept { return node.isValid() && attribute != nullptr; }
    };

    class ShowDocument : private juce::ValueTree::Listener
    {
    public:
        /** An empty show: a root, an empty Lists and an empty Mounts. Every
            attribute at its default, which the canonical writer then omits. */
        ShowDocument();
        EditResult configureAudio (const audio::AudioSettings&);

        //======================================================================
        // Structure
        //======================================================================

        /** Settings a cue is born with: each row's name and its value as text. */
        using Attributes = std::vector<std::pair<std::string, std::string>>;

        /*  `id` may be empty, in which case one is generated and returned in the
            result. That is what makes replay work without randomness: the engine
            logs the identifier it produced, and replaying the log supplies it.

            AND THE SETTINGS IT IS BORN WITH (namespace draft §74), as a cue's
            are: `kind cart` makes a cart. Only a row somebody could write
            afterwards; the name has its own argument. */
        EditResult createList (const std::string& name, const std::string& id = {},
                               const Attributes& attributes = {});

        /** `kind` is "memo" or "group"; a group is a cue that holds cues.

            `index` is a MEMBER position, the same number `move` takes and the
            same one `order` publishes - see `document/Sequence.h`.

            `attributes` are settings the cue is BORN with (2026-09-27): a
            timeline group, a stop aimed at a cue, a program change - what one
            click on the window's new-cue lists chose, made in the same step as
            the cue so one Undo takes back what one click made. Only a row
            somebody could write afterwards is accepted; the name has its own
            argument and is refused here. */
        EditResult createCue (const std::string& parentId, int index,
                              const std::string& kind, const std::string& name,
                              const std::string& id = {},
                              const Attributes& attributes = {});

        /*  Adds a destination to a media cue: which bus it feeds, and nothing
            else. The coefficients are written afterwards through the ordinary
            node path, because that is how every other value is written and a
            second way in would be a second thing to keep correct.

            Fails when the identifier names no cue, or names a cue that plays
            nothing - a memo cue with a destination is a statement about a sound
            that does not exist. */
        EditResult createRoute (const std::string& cueId, const std::string& busId,
                                const std::string& id = {});
        /*  A new group holding the cues named, in show order, where the first
            of them stood - one step. `attributes` are the new group's, as
            `createCue` takes them: its mode is written before any cue moves
            in, so a cue moved into a sampler is treated as a sampler member
            from the start. */
        EditResult groupSelection (const std::vector<std::string>& ids, const std::string& id = {},
                                   const Attributes& attributes = {});

        /*  POOLS FORMED AND DISSOLVED (namespace draft §168, BQQ, BRB), each
            one step to undo, since a command is one transaction.

            `poolCue` puts `cueId` on the strip of `ontoId`, a member of the
            same sampler group: into it, at its end, when `ontoId` is a pool;
            otherwise into a new pool made in `ontoId`'s place, named after
            it, holding `ontoId` and then `cueId`, and taking `ontoId`'s strip
            pin. Inside a pool a member's own `strip` is not read, so both
            members' rows are cleared. Triggers stay on the cue they are on: a
            member's own trigger plays that member (BRA). `cueId` may be a
            member of another pool of the same bank, which it leaves. The new
            pool is `id` when a log hands it back, otherwise a name drawn from
            the two cues' own (`derivedIdFor`), so a replay makes the same one;
            the result's id is the pool's. Refused: `unknown-id`; `bad-address`
            for two banks, a cue that is not a bank's member or a pool put into
            a pool; `type-mismatch` for a cue a pool does not hold - a sound
            locked to a movie, a movie with locked sounds (BRC), a cart's macro.

            `unpoolCue` takes a member out of its pool, into the bank straight
            after it, with no pin; a pool left with one member is dissolved
            (BRB). Given a pool, it dissolves the whole pool. `bad-address` for
            a cue in no pool.

            `stripWrite` is `node.set`'s door for a cue's `strip` row: the
            window's strip menu, a script, the MCP server. A bank member given
            the strip another member or pool of its bank holds is pooled with
            it (BQQ), the pool then pinned on that strip; a pool member given
            another strip, or none, leaves its pool first; a pool given a strip
            another member holds is refused `bad-value` - two pools are not
            merged by a menu. Nothing when the address is no cue's `strip`, and
            the plain write goes on. `setAttribute` itself never pools: a show
            loaded, or a fixture written row by row, keeps first-wins. */
        EditResult poolCue (const std::string& cueId, const std::string& ontoId, const std::string& id = {});
        EditResult unpoolCue (const std::string& cueId);
        std::optional<EditResult> stripWrite (const std::string& address, std::string_view text);

        /** Import convenience: explicitly route an unassigned cue to the first
            output bus. Existing routes and processor feeds are preserved. */
        /*  A MULTICHANNEL CUE'S MIXDOWN, FROM A PRESET (namespace draft 156,
            BMC): the grid filled for what the file's channels are - `layout`,
            one of cue/Mixdown.h's - and for one channel or two, with the
            layout and the width written beside it and the cue set to be
            mixed down, in one step. Refused, with nothing written, for no
            such layout or a file with fewer channels than it has. And a
            field's turned to an aim, in degrees anticlockwise from straight
            ahead: the grid alone, which is where an aim lives (BMN). */
        EditResult presetMixdown (const std::string& cueId, const std::string& layout, int width);
        EditResult aimMixdown (const std::string& cueId, double degrees);

        EditResult defaultMediaRoute (const std::string& cueId, int channels,
                                      const std::string& id = {});

        /*  Gives a group its header or its footer, and answers with the one it
            already had if it has one.

            §3.6 makes these ordinary cue lists: a header runs before the
            group's members and a footer runs at group exit and BLOCKS, so the
            group is not done until the footer's cues are. They hold cues, which
            is why they are containers rather than a word on each cue - and they
            carry an identifier, because `cue.create` and `object.move` address
            a parent by one and without it there would be no way to put a cue in
            a footer.

            `role` is "header" or "footer". At most one of each, which is why
            asking twice answers with the first rather than making a second: two
            headers is not a thing a group can have, and the friendliest moment
            to say so is before it exists. */
        /*  Adds a trigger to a cue - any kind of cue, because §3.7 gives the
            list to "a cue or a group". The kind is fixed at creation for the
            same reason a cue's is: a trigger that could be turned from a note
            into a time of day by writing a word would carry the fields of the
            kind it used to be.

            AND THE SETTINGS IT IS BORN WITH (namespace draft §74), as a cue's
            are: a key trigger made with its key is one step to undo. */
        EditResult createTrigger (const std::string& cueId, const std::string& kind,
                                  const std::string& id = {}, const Attributes& attributes = {});

        /*  A BINDING (namespace draft §74, AQX-AQY): a control in the room wired
            to a number. `cueId` empty for one live while the show is open, a
            cue's for one live for each of its runs. Born with its settings, as
            a cue is; the show's collection of them made by the first. */
        EditResult createBinding (const std::string& cueId, const std::string& id = {},
                                  const Attributes& attributes = {});

        /*  Adds a range to a media cue - a region of the cue's own file, and
            one more clip in a launcher slot when the cue is armed (§3.24).

            `in` and `out` are given at creation rather than defaulted, because
            a range whose bounds are both nought is not a shorter way of saying
            anything: it is a range of no length, and every path that would then
            have to tolerate one is a path that could have refused it here. */
        /*  PHASE 4'S SLOTS (PRD §3.9e). A slot is one position in a pool of
            fixed size declared at load; typed; exclusive; held for a live
            range. These declare the pool.

            `createSlot` adds a processor input to a mount: the show says which
            of a processor's inputs it is using and at what width (decision P).
            `createRackChannel` adds a channel to the rack, making the `Rack`
            container on demand the way `createRole` makes a `Header`.

            `createFeed` and `createInsert` are what a CUE says about them - a
            destination that is a slot rather than a bus, and a channel the cue
            processes through. Destinations are a list and not a choice
            (§3.9b), so both sit beside a cue's routes rather than instead of
            them. */
        EditResult createSlot (const std::string& mountId, const std::string& address,
                               const std::string& id = {});

        /*  `access` empty is the row's default, an exclusive channel; `shared`
            makes an aux (namespace draft §93) in the same step. `name`, when
            given, is written in the same step too (§143: a channel made from
            the mic cue menu is named after its input). */
        EditResult createRackChannel (const std::string& channelClass,
                                      const std::string& id = {},
                                      const std::string& access = {},
                                      const std::string& name = {});

        /*  THE OUTPUT LAYOUT (PRD §3.9b, §6.2). A show's outputs are a list
            somebody wrote - so many mono direct outs, so many stereo mix
            channels, in the order the interface is wired - and
            `Bus/@firstChannel` is the running sum of the widths before each one
            rather than a number anybody types. These four keep it that way, and
            keep `audio/@outputPatch` in step: `document/OutputLayout.h` holds
            the rule and says why a layout written by hand is preserved rather
            than repacked.

            `kind` is "direct" or "mix". `index` is a position in the list of
            buses, counted the way a client counts rows; -1 appends, and
            `moveBus`'s is a position in the list AS IT STANDS, exactly as
            `move`'s is, so one drag rule serves both lists a window draws.

            THE LIST IS `firstChannel` ORDER, and these put the document's own
            children into that order as they go. For a show written by these
            commands the two never differ; for one written by hand they can, and
            the first of these to run settles it - visibly, in one undo step,
            and leaving the invariant true from then on.

            `removeBus` also takes away every route that named the bus and
            clears every processor input that fed from it, in the same
            transaction. A dangling destination is not the tidier answer: it is
            a run that fails `bad-route` on a show night, months after the
            delete that caused it. Undo brings the bus and its routes back
            together. */
        EditResult createBus (const std::string& kind, int width, int index = -1,
                              const std::string& id = {});

        /*  WHAT A NEW SHOW ARRIVES WITH, which has to be enough to play
            something.

            A document built by the constructor is EMPTY - no list, no outputs,
            and `tracks` at nought - and that is right for a scratch document,
            a paste target and every test. It was also what File - New wrote to
            disk, and the result was a show that looked complete and could
            never make a sound: no command set the track count, so a dropped
            file was armed against a polyphony ceiling of nought and every GO
            ended `no-track`. The outputs being plainly listable since
            2026-09-21 made that stranger rather than better.

            So a new show starts with a list, somewhere for sound to go, and
            room for some of it: one stereo mix on the first two interface
            channels (a direct out until 2026-11-20), and THIRTY-TWO cues able to sound at once
            (author, 2026-09-25: "Can we default to 32 voices when starting a
            new project so people don't have a broken app until they figure
            out the polyphony?"). It was eight, and eight runs out sooner than
            it looks: a sampler bank holds a track for every member it arms,
            and the next standby cue holds one ready for GO, so one bank and a
            scene already crowd it - and a member with no track plays nothing.
            Thirty-two is what M11 measured affordable (a third of a 96 kHz,
            64-frame block), and it is still one number in a box on the
            Outputs tab the moment anybody disagrees.

            Both halves or neither: tracks with no output is worse than no
            tracks at all, because the engine refuses to start a show that has
            somewhere to play from and nowhere to play to. */
        EditResult startNewShow (int tracks = 32);

        EditResult removeBus (const std::string& id);

        EditResult moveBus (const std::string& id, int index);

        EditResult resizeBus (const std::string& id, int width);

        /*  THE NAMED INPUTS (Phase 9b, namespace draft §18.2): the buses' four
            for the other side of the interface. A name and a width, packed onto
            the logical inputs the input patch maps to hardware, and kept in the
            `<Audio><Inputs>` container, made on demand at a fixed place after
            the buses. The same arithmetic as the outputs (`OutputLayout.h`),
            the same patch rule with `inputPatch` and `inputPatchSettled`, and
            the same answers: a width outside one to eight is `bad-value`, an
            input the show does not have is `unknown-id`. */
        EditResult createInput (int width, int index = -1, const std::string& id = {});
        EditResult removeInput (const std::string& id);
        EditResult moveInput (const std::string& id, int index);
        EditResult resizeInput (const std::string& id, int width);

        EditResult createFeed (const std::string& cueId, const std::string& slotId,
                               const std::string& id = {});

        EditResult createInsert (const std::string& cueId, const std::string& channelId,
                                 const std::string& id = {});

        /*  Gives a media cue a send into one mix channel, at a level written
            afterwards through the ordinary node path - as a route's gains are,
            and for the same reason: one way in for values.

            A DIRECT OUT IS AN ATTRIBUTE AND A SEND IS A CHILD, which is the
            shape of the thing rather than a preference. A cue lands on one
            direct out or none, so that is a word on the cue; it sends into as
            many mix channels as it likes and each at its own level, so those
            are objects, identified, and deleted by `object.delete` like every
            other.

            Fails `unknownId` when no such cue, `typeMismatch` when the cue
            plays nothing, and `badValue` when this cue already sends into that
            bus. */
        /*  An insert on a media cue: one entry of the show's plugin set
            switched in (Phase 9a, PR 9a.8). Refuses `unknownId` for a cue or
            an entry that is not there, `typeMismatch` for a cue that plays
            nothing, and `badValue` for a second Fx naming an entry this cue
            already has. The values come afterwards, through the p<n> door. */
        EditResult createFx (const std::string& cueId, const std::string& pluginId,
                             const std::string& id);

        /*  AN INSERT TAKEN OFF ONE CUE (namespace draft 133, the author,
            2026-11-18: a cue's chain is its own). The Fx goes, with what was
            set on it; and for a media cue the entry of the set it named goes
            with it once no other Fx names it, in the same step, so one undo
            brings both back and the set keeps nothing nobody plays through. A
            mic cue's or an aux's entry is its channel's chain's and stays.
            Refuses `unknownId` for no such object and `typeMismatch` for one
            that is not an Fx; a locked show refuses first. */
        EditResult removeFx (const std::string& fxId);

        /*  AN INSERT PUT ELSEWHERE IN ITS CUE'S CHAIN (namespace draft 133,
            stage 4): `position` counts the cue's inserts from nought, and the
            others close up round it. A media cue's only - `typeMismatch` for
            a mic cue's or an aux's, whose order is their channel's -
            `badValue` for a place the chain has not got, `unknownId`, and a
            locked show first. */
        EditResult moveFx (const std::string& fxId, int position);

        /*  `level` empty is the row's default; otherwise the send is born at
            it, checked like any written value (2026-09-25). A send between
            auxes that would close a feedback loop is refused, `feedback-loop`
            (namespace draft §176, BUE) - unless `keepLoop`, which only the
            Live importer says: a set whose returns feed each other comes over
            sounding as it did, and is marked (BUG). No command can say it. */
        EditResult createSend (const std::string& cueId, const std::string& busId,
                               const std::string& id = {}, const std::string& level = {},
                               bool keepLoop = false);

        /*  CUTS A RANGE IN TWO where the playhead is (author, 2026-09-21:
            *"even if the ranges amount to the full file, pressing the [+]
            range button will split the range where the cursor is. No split if
            the cursor is already on a cut or either the start or end of the
            file"*).

            ONE COMMAND AND NOT THREE, which is the whole reason it is here
            rather than assembled in the window. A split is one decision - a
            cut, at an instant - and doing it as a create, a shortening and a
            reorder would be three undo steps for one gesture, three records in
            the log, and a document that is briefly wrong between the first and
            the second. Here it is one transaction: the range keeps its place
            in the playlist and its other half is inserted directly after it.

            Refuses `badValue` when the instant is not strictly inside a range
            - which is the same answer for a cut, for the top of the file and
            for its end, because none of those is a place where there is a
            range to divide. */
        EditResult splitRange (const std::string& cueId, double at,
                               const std::string& id = {});

        /*  A RANGE OF A CUE'S FILE, `in` to `out`. `toEnd` says it runs to the
            end of what the cue plays, however long that turns out to be
            (namespace draft §99, AXQ): `out` is then the length as the caller
            knew it, for a reader that does not know the row. `loops`, nought
            or more, is the passes it is born with - nought for ever (namespace
            draft §175); negative leaves the row's own one pass. */
        EditResult createRange (const std::string& cueId, double in, double out,
                                const std::string& id = {}, bool toEnd = false, int loops = -1);

        /*  ON A CUE WITH NO RANGES, `splitRange` cuts the whole of what it plays
            (namespace draft §81, "Add new slice"): a range from its start offset
            to `length` is made first under `wholeId`, the offset folded into it,
            then cut - one step. `length` is the cue's material, which the
            document does not know; nought refuses, as a split with nothing to
            divide does. */
        EditResult splitWhole (const std::string& cueId, double at, double length,
                               std::string& id, std::string& wholeId);

        /*  WHERE A MEDIA CUE STARTS AND ENDS PLAYING, from the waveform's menus
            (namespace draft §81: "Set to start", "Set to end", "Set start and
            end"). Either side may be left as it is. With no ranges the start is
            the start offset, and an end makes the cue's first range, the offset
            folded into it. With ranges it CUTS TO THE POINT (the author's pick,
            ATT): a range wholly before the new start (after the new end) is
            taken out, one across it shortened, and the earliest in point (the
            furthest out point) moved there when it stood short of it - so the
            cue plays from there, to there. Refused when nothing would be left to
            play, a start not before the end, or the cue locked to a movie.
            `id` names the range made when there were none left, and is
            written back. One step. */
        EditResult spanRanges (const std::string& cueId, std::optional<double> start,
                               std::optional<double> end, std::string& id);

        /*  A SELECTION MADE SLICES (namespace draft §81, "Make new slices"): the
            span `from`..`to` becomes `count` equal ranges, in file order, where
            the ranges it overlapped were - those inside it taken out, those
            across an end cut back to it, one holding the whole of it cut in two
            around it. A cue with no ranges first gets one over the whole of
            what it plays (its offset to `length`), so the rest of the file still
            plays around the slices. The slices take the loops of the range
            their first one was cut from, else play once. `ids` - the whole
            range's, the slices', the cut-off tail's, space-separated - are
            drawn when empty and written back. One step. */
        EditResult sliceSpan (const std::string& cueId, double from, double to, int count,
                              double length, std::string& ids);

        /*  A MARKER (namespace draft §81): a named point in a sound's or a
            movie's material, made at `at` seconds of what the cue plays. Moved
            and renamed by `node.set`, taken away by `object.delete`. */
        EditResult createMarker (const std::string& cueId, double at, const std::string& name,
                                 const std::string& id = {});

        //======================================================================
        /*  A SOUND'S EDIT: ITS SECTIONS (namespace draft §55). The pieces of
            a sound cue's file in their order are the edited timeline the cue
            plays, and the cue's file time is always the time of what it
            plays (ADK) - so every change that shifts that timeline carries
            the lane points, the ranges and the start offset through the map
            from the old timeline to the new, in the same step. Every road
            carries (ADO): `node.set` on a section's in or out point, the
            `remove` and `move` doors and these methods are one implementation.
            Each refuses, in this order and before its first write: the lock,
            an identifier that is nothing, a cue that plays no file, a sound
            locked to a movie, a frozen edit, then its own geometry. */
        std::vector<Section> sectionsOf (const juce::ValueTree& cue) const;
        bool hasOpenEdit (const juce::ValueTree& cue) const;
        bool isFrozenEdit (const juce::ValueTree& cue) const;

        /*  A MOVIE CUE (namespace draft §55.5): a Video whose source is a
            movie. Edited as a sound is, in the same row with the same verbs;
            its locked sound's sections are copies of its own. */
        bool isMovieCue (const juce::ValueTree& cue) const;

        /** The media cues locked to a movie cue, in document order: what its edit carries with it (55.5). */
        std::vector<juce::ValueTree> soundsLockedTo (const juce::ValueTree& movie) const;

        /*  A MOVIE'S SECTIONS MOVED BACK BY A CUT (a conversion of its used
            span, 37.5 WI): the file's seconds change under an edit whose
            timeline does not, so the edges are written plainly, nothing
            carried, and the sound's copies follow. */
        EditResult shiftSections (const std::string& cueId, double delta);

        /*  Cuts the edited timeline at `at`; a cue with no sections yet first
            gets one over the whole file, `fileLength` long, under an identifier
            drawn from the cue's so a replay draws the same. The new piece is
            the second half and answers with its identifier. A cut on a cut, at
            the top or at the end divides nothing: `bad-value`. */
        EditResult splitSection (const std::string& cueId, double at, double fileLength,
                                 const std::string& id = {});

        /** A split taken back: the section and the next made one again, when they are still one in the file. */
        EditResult joinSection (const std::string& sectionId);

        /** The section's edges moved; what sat on the timeline carried. */
        EditResult trimSection (const std::string& sectionId, double in, double out);

        /** The section moved to a place among the sections; what sat on the timeline carried. */
        EditResult moveSection (const std::string& sectionId, int index);

        /*  The section taken out; what sat on it goes with it and the rest
            closes up - or, with `leaveGap`, its time stays as silence and
            everything after it stays where it was (55.9, AEE). The silence
            before it stays either way. */
        EditResult removeSection (const std::string& sectionId, bool leaveGap = false);

        /*  THE HANDLES (namespace draft §55.9-55.11).

            `edgeSection`: the section's in or out point to `seconds` of the file
            with its material in place (AEC) - at a join the cut between the two
            moves, the neighbour's edge with it; beside silence the silence gives
            or takes; refused where a neighbour would be pushed or the section
            left nothing. `fadeSection` and `curveSection`: one end's fade
            length or curve, its partner across a join moved by as much unless
            `alone` (AED), held to the material. `setSectionGap`: the silence
            before it, everything after shifting and carried. */
        EditResult edgeSection (const std::string& sectionId, bool inSide, double seconds);
        EditResult fadeSection (const std::string& sectionId, bool inSide, double seconds, bool alone);
        EditResult curveSection (const std::string& sectionId, bool inSide, double curve, bool alone);
        EditResult setSectionGap (const std::string& sectionId, double gap);

        /*  A SECTION SLID ALONG THE TIMELINE (namespace draft §55.13): it begins
            at `seconds` of the edited timeline, its material with it, everything
            else where it was - the silence before it and after it giving and
            taking. It stops at its neighbours: refused where it would cover one. */
        EditResult placeSection (const std::string& sectionId, double seconds);

        /*  A SECTION SLID BY `seconds`, AND EVERYTHING AFTER IT WITH IT (the
            author, 2026-10-18; namespace draft §82, AUD): to the right, silence
            opens before it and the sections after it are pushed on; to the left,
            the silence before it closes and then it goes BENEATH the one before,
            which stays on top - the part covered not heard and kept (`under`), the
            cue that much shorter. Back to the right, the covered part comes out
            first. At least a hundredth of a second of it is heard. */
        EditResult slideSection (const std::string& sectionId, double seconds);

        /*  A SELECTION OF TIME (55.9): the sections cut at both its ends, one
            step - an end on a cut or in silence passed over, none to cut
            refused; `ids` in are the identifiers to make them under (empty to
            draw), out the ones made (empty for an end passed over). And the
            material between the two taken out - as silence, or closed up with
            `ripple` - with what sat on it; refused when nothing would be left,
            and without ripple when there is no material to take. */
        EditResult splitSpan (const std::string& cueId, double from, double to, double fileLength,
                              std::string& firstId, std::string& secondId);
        EditResult deleteSpan (const std::string& cueId, double from, double to, bool ripple, double fileLength,
                               std::string& firstId, std::string& secondId);

        /** The sections gone, everything carried back to the file's own time. */
        EditResult clearSections (const std::string& cueId);

        /*  The edit frozen (ADN): `file` becomes the bounce and `editSource`
            keeps the file it was made from; and unfrozen, the swap back. The
            bounce itself is the renderer's to write; these are the document's
            half, submitted as `media.frozen` and `media.unfreeze`. */
        EditResult freezeEdit (const std::string& cueId, const std::string& source, const std::string& bounce,
                               const std::string& sound = {}, const std::string& soundSource = {},
                               const std::string& soundBounce = {});
        EditResult unfreezeEdit (const std::string& cueId);

        /*  A list's persistent section (§3.29), made once: asking twice answers
            with the one it has, as `createRole` does for a header. */
        EditResult createPersistent (const std::string& listId, const std::string& id = {});

        EditResult createRole (const std::string& groupId, const std::string& role,
                               const std::string& id = {});

        /*  A MIDI port the show declares, by the name a person reads -
            "Lights", "The desk". Which cable that is on this machine is said
            afterwards, with `node.set`, and is a separate fact (PRD 4.10). */
        EditResult createPort (const std::string& name, const std::string& id = {});

        EditResult createMount (const std::string& prefix, const std::string& namespaceFile,
                                const std::string& id = {});

        /*  A CONTROL SURFACE, and the strips its profile implies (PRD §3.16,
            2026-09-23): eight for a virtual panel, and for a Mackie or a D700,
            whose master section is eight and whose extensions are added after
            (`extendSurface`, namespace draft §172); sixteen for a pad
            controller. One command
            makes all of them, so the strips' identifiers are ALSO what a
            replay has to be handed: `stripIds` are used first, in order, and
            the rest are drawn; `madeStrips` answers every strip identifier the
            surface ended up with, which is what the applied record carries.
            An unknown profile is `bad-value`. */
        EditResult createSurface (const std::string& profile, const std::string& name,
                                  const std::string& id,
                                  const std::vector<std::string>& stripIds,
                                  std::vector<std::string>& madeStrips);

        /** One more strip at the end of a surface. Any profile: which of them
            the hardware has faders for is the surface's ports, not a refusal
            here. */
        EditResult createStrip (const std::string& surfaceId, const std::string& id = {});

        /*  AN EXTENSION ADDED TO A MACKIE OR A D700 (namespace draft §172, the
            author 2026-12-19): one more line after its master section, on
            `port` or on none yet - written `-` in `ports`, so the lines keep
            their places before every port is chosen. And the strips topped up,
            in the same step, until there is one under every fader the lines
            make, eight a line (BTA): an extension added to a surface already
            holding enough strips makes none. A surface naming no port at all
            is one line, its master's, so the first extension writes `- -`.

            `stripIds` are used first, in order, for the strips it makes - a
            replay's - and `madeStrips` answers every one it made. Refused for
            any other profile (`type-mismatch`), for a port the surface already
            names or that is not a port of this show, and, as `surface.create`
            is, for more strip identifiers than it would make or any it cannot
            use - checked before anything is written. */
        EditResult extendSurface (const std::string& surfaceId, const std::string& port,
                                  const std::vector<std::string>& stripIds,
                                  std::vector<std::string>& madeStrips);

        /** A DCA (PRD §3.28), at the end of the show's DCAs. */
        EditResult createDca (const std::string& name, const std::string& id = {});

        /** A SERIAL PORT (namespace draft §51, ACR), at the end of the show's
            serial ports, the container made at the end of the show by the
            first. Where it is on this machine is said afterwards, `path` by
            `node.set`, as a MIDI port's device is. */
        EditResult createSerial (const std::string& name, const std::string& id = {});

        /** PHASE 8a: a canvas - the flat picture video cues are laid onto - at
            the end of the show's canvases, 1920 by 1080 until somebody says. */
        EditResult createCanvas (const std::string& name, const std::string& id = {});

        /** And an output showing one, at the end of the show's video outputs.
            `canvasId` may be empty (it shows black); one that is not a canvas
            is refused. Its display is chosen afterwards, by `node.set`. */
        EditResult createVideoOutput (const std::string& name, const std::string& canvasId,
                                      const std::string& id = {});

        /*  AND A ZONE ON AN OUTPUT (namespace draft 40, WY): a further canvas
            laid over the output's own, through a warp of its own, at the end of
            the output's zones - so on top. Its warp starts as the whole output.
            The canvas may be empty; one that is not a canvas is refused, as is
            an output that is not one. */
        EditResult createZone (const std::string& outputId, const std::string& canvasId,
                               const std::string& id = {});

        /*  A FURTHER MESSAGE OF AN OSC CUE (namespace draft 45, YP): one more
            address and value list, sent after the cue's own and the messages
            before it, at the end of them. Only an OSC cue takes one, and only
            one that has an address of its own - its first message - since the
            further ones follow it. Which device the address is under is not
            asked here: retargeting a cue moves its messages in one set of
            writes, and the rule (YV) is the run's and a warning's. */
        EditResult createMessage (const std::string& cueId, const std::string& address,
                                  const std::string& value, const std::string& id = {});

        /*  A MESSAGE MADE THE CUE'S OWN (namespace draft 45): its address and
            value become the cue's, and the message is taken away - one edit,
            one step of undo. What the window does to remove the first message,
            which has no element of its own to delete. */
        EditResult promoteMessage (const std::string& messageId);

        /*  A CURVE ON ONE VALUE OF A MESSAGE (namespace draft 45): `parentId`
            an OSC cue - its own message - or a further Message, `arg` the
            value it moves, from nought. A value the message does not have, or
            one that is not a number, is refused, and so is a second curve on
            one value. Its points start empty: the message's value, until
            somebody draws or records. */
        EditResult createCurve (const std::string& parentId, int arg, const std::string& id = {});

        /*  A VIDEO INPUT (namespace draft 44, YB): a picture another program
            sends under `sender`, over `kind` - ndi, spout or syphon, empty for
            NDI - at the end of the show's video inputs. A kind that is none of
            the three is refused; the sender may be empty, and picked after. */
        EditResult createVideoInput (const std::string& name, const std::string& kind,
                                     const std::string& sender, const std::string& id = {});

        /*  A VIDEO INSERT (namespace draft 44, YE): a cue's picture sent under
            `sendName` to another program over `kind` - spout when empty - and
            taken back from `returnSender`, at the end of the show's inserts. */
        EditResult createVideoInsert (const std::string& name, const std::string& kind, const std::string& sendName,
                                      const std::string& returnSender, const std::string& id = {});

        /*  PHASE 9a: an entry in the show's plugin set - name, the scan's
            identifier, format and path, all four explicit so a replay on a
            machine that has never scanned needs no known list. <Plugins> is
            made on demand under <Audio>, after the last <Bus> and before
            <Rack>, so the canonical bytes do not depend on which of the two
            containers was asked for first. A format other than VST3, AU or
            LV2 (or none) is refused `bad-value`. */
        EditResult createPlugin (const std::string& name, const std::string& identifier,
                                 const std::string& format, const std::string& path,
                                 const std::string& id = {});

        /*  PHASE 9b: a plugin at the end of a rack channel's chain - the same
            four words as an entry of the set, the same `Plugin` element, under
            the channel instead of the set. `unknown-id` for a channel the show
            does not have, `bad-value` for a format it does not know. */
        EditResult createChannelPlugin (const std::string& channelId, const std::string& name,
                                        const std::string& identifier, const std::string& format,
                                        const std::string& path, const std::string& id = {});

        /*  A PLUGIN ADDED FROM A CUE'S CHAIN (namespace draft 105): made where
            that cue's chain lives - the show's set for a media cue, the end of
            its rack channel's chain for a mic cue, an aux's own chain - and
            switched in on the cue, both in the one step. The result's id is
            the cue's new Fx; `madePlugin` is told the entry's. `bad-value` for
            a mic cue through no channel, and the two creates' own refusals. */
        EditResult createCuePlugin (const std::string& cueId, const std::string& name,
                                    const std::string& identifier, const std::string& format,
                                    const std::string& path, std::string& madePlugin,
                                    const std::string& pluginId = {}, const std::string& fxId = {});

        /** How many strips a fresh surface of this profile is made with, or
            -1 for a word that is not a profile. */
        static int stripsForProfile (std::string_view profile);

        /** Removes the object and everything under it, releasing identifiers. */
        EditResult remove (const std::string& id);

        /** Moves an object to a new parent and position. An index past the end
            appends; a negative index is refused rather than clamped, because it
            usually means the caller computed it wrong.

            `newIndex` IS A MEMBER POSITION - a place in the sequence
            `/godot/cue/<id>/order` publishes, counted the way a client counts
            rows - and not a raw child index. A group's <Header>, <Footer> and
            <Persistent> children hold no position and are stepped over;
            `document/Sequence.h` is the one rule that says so, and says what
            reading the two numbers as one cost. */
        EditResult move (const std::string& id, const std::string& newParentId, int newIndex);

        /*  SEVERAL CUES MOVED AS ONE (the author, 2026-10-24: "Moving several
            items into a group in one go doesn't work"): every one asked first,
            then all moved into `newParentId`, together and in the order given,
            before the member that holds position `newIndex` now - or at the
            end. One command, so one step to undo. Cues only; a cue named twice
            is refused. */
        EditResult moveMany (const std::vector<std::string>& ids, const std::string& newParentId, int newIndex);

        /*  COPY AND PASTE (author, 2026-09-18), as two halves that never
            touch: `fragmentOf` is a READ - copies of these cues as canonical
            XML, nothing in the show moved - and `paste` is the write, the
            fragment's cues entering `parentId` at member position `index`
            under new names, in one transaction. The names are drawn here
            unless `ids` hands them back from a log; the result's `id` is
            every name drawn, space-separated, which is what the log records
            so a replay draws none.

            A fragment from ANOTHER show pastes the same way: its cues are
            cues, its file names are names the other bundle may not have, and
            its references to cues it did not bring stay as written and are
            validate()'s to name. The clipboard between two windows is the
            operating system's; what this class holds is the last thing copied
            HERE, for the tree to publish (`document/clipboard`). */
        std::string fragmentOf (const std::vector<std::string>& ids) const;
        EditResult paste (const std::string& parentId, int index, const std::string& fragment,
                          const std::vector<std::string>& ids);

        void copyToClipboard (const std::vector<std::string>& ids);
        const std::string& clipboardText() const noexcept { return clipboard; }

        /*  PART OF A CUE, COPIED AND PASTED (namespace draft §38, WO): its EQ,
            its sends, its effects, its time and loops - `document/CueParts.h`
            says which rows and children each part holds. `partFragmentOf` is
            a read, a stripped copy of one cue as a `<Fragment part="…">`, and
            empty for words that are no parts, a cue that is not there or a
            part it has not got; `copyPartToClipboard` keeps it where the tree
            publishes it (`document/partClipboard`), apart from the clipboard
            of whole cues so that a paste of cues can never be handed a part.

            `pastePart` is the write: the fragment's parts onto every cue
            named, REPLACING each part whole - a row the source left at its
            default goes back to its default, a send the source has not got is
            taken away, the chain is swapped - in one transaction. Every
            refusal is asked before the first write: a cue that is not there
            (`unknown-id`), one of a kind the part does not fit or an effects
            chain between kinds (`type-mismatch`, WU), a mic's chain onto a mic
            of another channel (`bad-value`), and a sound locked to a movie
            that is not pasted onto with it (`locked-to-movie`). A send to a
            mix the show has not got, and an insert of an entry it no longer
            declares, are passed over. The result's `id` is every child made,
            space-separated, and `ids` hands them back on a replay.

            SLICES FITTED TO THE FILE THEY LAND ON (namespace draft §173, BTL):
            `lengths`, one a cue in `cueIds`' order and nought for one not
            known, is how long each target's file is - which the window knows
            and the document does not, so it is said here and kept in the
            record for a replay. A slice that would begin at or past that end
            is left out, and one that crosses it runs to the end; on a longer
            file the slices keep their times. */
        std::string partFragmentOf (const std::string& partWords, const std::string& cueId) const;
        EditResult copyPartToClipboard (const std::string& partWords, const std::string& cueId);
        const std::string& partClipboardText() const noexcept { return partClipboard; }
        EditResult pastePart (const std::string& fragment, const std::vector<std::string>& cueIds,
                              const std::vector<std::string>& ids, const std::vector<double>& lengths = {});

        /*  CUE TEMPLATES (namespace draft §38, WP): a set of a cue's settings
            kept in the show under a name, a new cue born with them. STAMPED,
            never linked (PRD §4.12): what a template holds is copied into a
            cue when it is made or applied, and a template saved again changes
            no cue already made.

            `createCueTemplate` keeps what `parts::templatePartsFor` says of a
            media or video cue, at the end of the show's templates; its kind is
            "media" or the video cue's source. `saveCueTemplate` takes a cue's
            settings into a template already there, a cue of its kind.
            `applyCueTemplate` is `pastePart` of the template onto cues.

            `createCueFrom` makes a cue of the template's kind and stamps it, in
            one transaction: the cue under `id` when one is handed back, its
            children under `childIds`, and `attributes` - the file, its
            channels, a direct out - written last, so a pair given wins over
            the template. The result's `id` is the cue's; `childIds` answers
            what was made under it. */
        EditResult createCueTemplate (const std::string& name, const std::string& cueId,
                                      const std::string& id = {});
        EditResult saveCueTemplate (const std::string& templateId, const std::string& cueId);
        EditResult applyCueTemplate (const std::string& templateId, const std::vector<std::string>& cueIds,
                                     const std::vector<std::string>& ids);
        EditResult createCueFrom (const std::string& parentId, int index, const std::string& templateId,
                                  const std::string& name, const std::string& id,
                                  const std::vector<std::string>& childIds, const Attributes& attributes,
                                  std::string& madeChildren);

        //======================================================================
        // Values
        //======================================================================

        /** Parses `text` against the schema and writes it. The single write
            path: nothing else in the engine touches a property - but for the
            one below, which writes no attribute. */
        EditResult setAttribute (const std::string& address, std::string_view text);

        /*  WHETHER WRITING `canonical` TO `row` OF `node` MAKES OR RAISES A
            FEEDBACK LOOP (namespace draft §176, BUE, BUF): a send between auxes
            that closes one, its level taken above where it stands, its switch
            turned on, or its bus moved onto one; or a fade on an aux taking such
            a send above where the show has it. `setAttribute` refuses it as
            `feedback-loop`, and so does a locked show's live layer, which holds
            the write instead of making it. A send that closes a loop may always
            come down, go off or go away. */
        bool raisesALoop (const juce::ValueTree& node, std::string_view row, const std::string& canonical) const;

        /** Whether a send from `cueId` into `busId` closes a feedback loop - made or not (§176). */
        bool closesALoop (const std::string& cueId, const std::string& busId) const;

        /*  THE OVERRIDE ON A CUE, FOR THIS RUN (namespace draft §27, PK): `on`, `off`,
            or `file` to take it away. Held on the node as `override`, a row that
            persists nowhere, so it is in neither file, lights no unsaved dot,
            is not undone by Undo and is let through a lock: a switch for this run
            is not an edit. A switch to what the file already says takes the mark
            away, so a mark is always a difference. Refuses a word that is none
            of the three and an identifier that names no cue. */
        EditResult setOverride (const std::string& cueId, std::string_view word);

        /** The attribute's value as canonical text, or nullopt if the address
            does not resolve. Returns the default when the attribute is absent,
            because an absent attribute IS its default — that is what lets the
            writer omit it. */
        std::optional<std::string> getAttribute (const std::string& address) const;

        /*  `/godot/<owner>/<id>/<attribute>`, or `/godot/document/<attribute>`
            for the root. Owner words are the parameter table's: document, list,
            cue, mount. `cue` resolves to a Cue or a Group, since a Group is a
            Cue. */
        Resolved resolve (const std::string& address) const;

        //======================================================================
        // The edit lock
        //======================================================================

        /*  WHETHER THE SHOW IS LOCKED (decision W): `/godot/document/locked`,
            an attribute of the root written by an ordinary `node.set` like
            any other writable node.

            A LOCK ON THE SHOW AND NOT A MODE IN A CLIENT. The tablet in the
            house, an MCP client and somebody's renumbering script all reach
            `object.delete` through the same socket, and a client that hides
            its own buttons has locked exactly one of them. So the refusal is
            here, in the document's four doors - `setAttribute`,
            `insertObject`, `remove` and `move` - because every edit in the
            engine goes through one of them, and a predicate at the doors
            cannot be got past by a command that forgot to ask. (`adopt` is
            the one writer that is not a door, because it replaces the show
            rather than editing it; its definition says what that means for
            the lock.)

            WHAT IT LOCKS IS THE SHOW HALF, as a rule rather than as a
            property of this one row: a write to a `persist == show` value is
            refused, and a write to a `persist == state` value is not. The
            state half is where the operator is standing - the standby a GO
            moves, the focus, and this lock, whose own release has to get
            through or nobody could ever lift it. It is also the half a
            bundle's state.xml is restored through, so a lock that refused
            state writes would make a locked bundle refuse to load its own
            `locked="true"`. Namespace draft §14.11 has the whole argument.

            Persisted in state.xml, so a show locked at 20:40 whose engine was
            restarted at 20:44 comes back locked. */
        bool isLocked() const;

        //======================================================================
        // Undo
        //======================================================================

        /*  ONE TRANSACTION PER APPLIED COMMAND, opened here, and the caller is
            `Engine::setBeforeApply` rather than any door - so a command added
            next year is on the stack without knowing the stack exists.

            `commandName` names the transaction, because the name is what the
            operator reads: `undoName` publishes it, and "Undo object.delete" is
            a sentence a client writes without a lookup table (PRD §4.11 makes
            every gesture-reachable action carry a name already).

            THE COALESCING RULE IS SAME ADDRESS, SAME ORIGIN, WITHIN TWENTY-FIVE
            TICKS. Consecutive `node.set` matching all three join the transaction
            that is open; everything else opens a new one. It matters because of
            what a client emits: a number field dragged in the inspector sends
            one `node.set` per change event and a slider under a finger one per
            frame, and an undo that took back one of those is a keystroke that
            has to be held down - which is how an operator overshoots into the
            edit before the one they meant. Keyed on the ORIGIN as well, so two
            people editing one address from two tablets get two steps, which is
            honest when two hands were involved; a replay preserves the origin,
            so coalescing keyed on it reproduces exactly.

            `args` are the arguments AS COERCED, never as submitted, because the
            handler about to run sees the coerced ones and a window keyed on a
            value nobody applied is a window that splits differently on replay.

            Four things do not join, and each is a decision: a different address
            (one drag is one step, two fields are two edits); a different origin
            (two operators are two decisions, however close together); a gap of
            more than twenty-five ticks (a pause is where a person stopped and
            looked); and anything that is not `node.set` (every create, delete
            and move is a structural act somebody meant, and each gets a step
            named after itself). The first write after an `undo` or a `redo`
            does not join either, and nothing here has to arrange that: JUCE's
            `undo()` and `redo()` call `beginNewTransaction()` themselves before
            returning.

            TWO HANDS, ONE STEP (namespace draft §125, BFC, the author's
            2026-10-31). A write is `held` when its origin holds, by
            `node.touch`, every address it writes (`cue::beginUndoStep` asks the
            touch table). Two fingers on two faders write A, B, A, B from one
            origin, and by the address rule every one of those would be a step.
            So a held write joins a run of held writes from the same origin
            within the window WHATEVER ITS ADDRESS - one gesture of two hands is
            one step - and a held write never joins a plain run, nor a plain
            write a held one, so what a hold groups is only what was held. The
            holds themselves go through `noteHold`, not here. */
        void beginTransaction (const std::string& commandName,
                               std::int64_t tick,
                               const std::string& writeOrigin,
                               const std::vector<osc::Value>& args,
                               bool held = false);

        /*  A HOLD TAKEN OR LET GO (`node.touch`, `node.release`,
            `node.releaseAll`; §125, BFC), in place of a transaction: it
            writes no row of the show, so it opens no step. It ends a machine
            edit and an engine step never opened, as every show command does.
            Against a run of plain writes it breaks the run, as it did when it
            was a transaction of its own; inside a run of held writes it leaves
            the run alone - a second hand landing mid-gesture is the gesture -
            unless it is `lastLetGo` from the run's own origin, which ends it. */
        void noteHold (const std::string& holdOrigin, bool lastLetGo) noexcept;

        /** Half a second at 50 Hz. See `beginTransaction`. */
        static constexpr std::int64_t coalescingWindowTicks = 25;

        /*  THE MACHINE'S OWN EDIT (namespace draft §58, RD.3, decision AGC),
            opened by the same hook IN PLACE OF a transaction, for a record
            `pair::isMachineLocal` names: a command that acts on this machine
            alone, or a value set on rows the parameter table marks `machine`
            - the audio interface, a port's device, a serial path, a display.

            It opens NO transaction and leaves the coalescing key exactly as
            it was, and everything written until the next `beginTransaction`
            goes on no history. All three are needed. A backup following its
            main is never sent these records, and a mirrored undo has to take
            back the same step on both machines, so on the main they may leave
            no step, may not end a drag's window that the backup sees continue,
            and may not land on the step that is still open - the edit before,
            which is what a write with no new transaction would join.

            STILL AN EDIT TO THE SHOW FILE: a machine row that persists in
            show.xml (D3) moves `showRevision()` and is saved like any other;
            only the history does not hear of it. And a machine row written by
            a SHOW edit - the patch a settled layout carries along when an
            output moves - is on that edit's step, as it must be, or undoing
            the move would leave the outputs on the wrong channels. */
        void beginMachineEdit() noexcept;

        /*  THE ENGINE'S OWN RECORD (namespace draft §58, RD.6, settling RD.3's
            debt), opened by the same hook in place of a transaction for every
            record whose origin is `engine`: a sound reported ready or ended, a
            member launched, a take kept, a lane written.

            ITS STEP IS OPENED AT ITS FIRST WRITE TO THE SHOW'S HISTORY, AND
            NOT BEFORE. Most of what the engine records changes no row of the
            show at all - `audio.armed` says a voice is ready - and the moment
            it lands is this machine's own: when ITS media was read, when ITS
            interface answered. Opening a transaction for it, as every engine
            record did until RD.6, ended an operator's drag on the machine
            where it landed mid-drag and not on the other, after which a
            mirrored `undo` took back a different step on each. Opened late,
            a record that writes nothing to the show leaves the history, the
            open step and the coalescing key exactly as they were, and the
            drag goes on joining on both machines.

            ONE THAT DOES WRITE THE SHOW - a kept take made a cue, a lane's
            points, a converted sound - is still a step of its own, named after
            itself, with the coalescing it always had (an engine write joins an
            engine write to the same address within the window, never an
            operator's), and it still ends an operator's drag where it lands:
            the alternative, putting the engine's show edits on no history,
            would make a kept take impossible to undo. (It once also put
            structural changes made off the history beside undoable ones that
            undo took back by index; since §159 (BNW, `ObjectUndo.h`) undo
            takes back a child by being that child, so that is no longer the
            hazard it was.) The cost on a pair is
            the one AFX already accepts - each machine makes these at its own
            moment - so where such a step lands among the operator's can differ
            between the two, and a mirrored `undo` near one is the record the
            backup's comparison names (`pair/differs`, RD.6; RD.8 realigns). */
        void beginEngineEdit (const std::string& commandName,
                              std::int64_t tick,
                              const std::vector<osc::Value>& args);

        /*  Two and a half seconds at 50 Hz: how long after a turn of an
            insert's parameters its captured state still joins the turn's
            step - the helper's quiet moment (a second and a half) and the
            round trip, with room. A default the author may overturn. */
        static constexpr std::int64_t captureJoinWindowTicks = 125;

        /*  Takes back, or puts back, one transaction - and answers with its
            NAME, which the command logs as an applied argument so that a replay
            popping a differently named transaction fails on that record with
            both names on screen rather than diverging in silence.

            Nothing when there was nothing to take back, which the caller turns
            into `nothing-to-undo` - or when it would have left a show that does not
            open, `historyRefusal` saying why, and nothing has moved. */
        std::optional<std::string> undo (UndoDomain domain);
        std::optional<std::string> redo (UndoDomain domain);
        const std::string& historyRefusal() const noexcept { return historyRefused; }

        /*  THE HISTORY STARTS AGAIN HERE, AND THE SHOW STAYS (namespace draft
            §58, RD.10, AFY): every domain's steps forgotten, and what the last
            write was with them, without touching a row - `adopt`'s first half,
            for a backup whose follow of its main begins. Steps made before the
            link are this machine's alone, and an `undo` the main mirrors later
            must not take one of them back as though it were the main's: it is
            refused here instead, `nothing-to-undo`, and the two shows are then
            said to differ. Moves no revision: nothing in either file changed. */
        void clearHistory();

        /*  The named history, for reading only: `canUndo`, `canRedo`,
            `undoName` and `redoName` are published in the after-tick like every
            other readout.

            NOTHING MAY ATTACH A ChangeListener TO IT, and that is a rule rather
            than an accident. `UndoManager` is a `ChangeBroadcaster` whose
            `perform`, `undo`, `redo` and `clearUndoHistory` all send a change
            message, inert only while nobody has subscribed. The day a desktop
            client attaches one to grey out an Undo menu item, the tick thread
            posts to the message manager once per applied edit. */
        const juce::UndoManager& history (UndoDomain domain) const noexcept;

        //======================================================================
        // The agent's own history (namespace draft §159, BNR, BNY)
        //======================================================================

        /*  WHAT AN AGENT DID IS KEPT APART FROM WHAT PEOPLE DID. A command whose
            origin is an agent's (`origin::isAgent`) opens no step on the shared
            history: its writes go on a STEP OF ITS OWN, one per command, kept
            in a list of its own - so the operator's Ctrl+Z never takes back the
            agent's work, and any one of the agent's steps can be taken back on
            its own, not only the last.

            That is safe only because undo knows which child it is taking back
            (`ObjectUndo.h`, BNW): two histories on one show, each undoing by
            index, would each take back the other's cues.

            A STEP IS TAKEN BACK ONLY WHILE WHAT IT DID STILL STANDS. Every
            value it wrote must still be what it wrote; every object it made
            must still be where it put it, with nothing in it written since by
            anyone, the agent included; every object it removed must still be
            out, and the place it came from still in the show; every object it
            moved still in the parent it moved it to. Otherwise the step is
            refused, `changed-since`, with the first thing that differs - the
            agent's history never overwrites somebody's later decision.

            No redo (proposed, BNY): an agent can do the thing again, and a
            person who undid it meant it. The list keeps the last
            `agentStepLimit` steps; older ones are let go and can no longer be
            taken back - the edit stays, as any edit does.

            The same on a backup that follows its main: the main's agent records
            arrive as `main:<origin>`, and `origin::isAgent` reads through that,
            so both machines keep the same steps under the same numbers - one
            that began to follow after the agent did, from its main's count
            (`seatAgentSteps`), and only those made since. */
        static constexpr std::size_t agentStepLimit = 100;

        struct AgentStepView
        {
            std::uint64_t number = 0;
            std::string command;
            std::int64_t tick = 0;
            bool undone = false;
        };

        /** The agent's steps, oldest first. Empty steps - a command that wrote
            nothing to the show - are never listed. */
        std::vector<AgentStepView> agentSteps() const;

        /*  HOW MANY STEPS HAVE BEEN NUMBERED, which a follower takes from its
            leader's position (proofread 2026-12-28, 07-document 4). A backup that
            joined late numbered from its own first, and `agent.undo 4`, one step
            on the main, took back another there. What it has already are the
            leader's latest, and are numbered as such. */
        std::uint64_t agentStepsNumbered() const noexcept { return nextAgentStep - 1; }
        void seatAgentSteps (std::uint64_t numbered);

        struct AgentUndo
        {
            bool ok = false;
            std::string reason;     // nothing-to-undo, changed-since
            std::string detail;     // what differs, for a person
            std::string command;    // the step's command, on success
        };

        /*  Takes back agent step `number` alone, or says why not. Its writes go
            on no history: undone is undone, and the operator's own steps are
            left exactly as they were. */
        AgentUndo undoAgentStep (std::uint64_t number);

        /*  A COMMAND IS DONE: an agent's step it opened is closed, settled and
            numbered now (`Engine::setAfterApply`). Nothing for anyone else's. */
        void endCommand() { closeAgentStep(); }

        /*  WRITES INSIDE THIS SCOPE GO ON NO HISTORY, counted so that scopes
            may nest.

            It guards two call sites today - `adopt`, which replaces the show
            wholesale, and `node.setMany`'s try, which writes a set and puts it
            back before anything of it may reach the stack (namespace draft
            §30.11). The counted shape is for a cue-driven recall, should one
            ever write parameter rows in a domain that does have a history: it
            must not bury an operator's edit under a hundred of them. */
        class ScopedUndoSuppression
        {
        public:
            explicit ScopedUndoSuppression (ShowDocument& documentToSuppress) noexcept;
            ~ScopedUndoSuppression();

            ScopedUndoSuppression (const ScopedUndoSuppression&) = delete;
            ScopedUndoSuppression& operator= (const ScopedUndoSuppression&) = delete;

        private:
            ShowDocument& target;
        };

        /*  ALL OR NONE, for `node.setMany` (namespace draft §30.11): while one
            of these is in scope, every value the write door changes is kept as
            it was, and `putBack` puts each one back, the last first, and the
            two revision counters with them.

            THROUGH THE SAME HISTORY THE WRITE WENT ON. A set is tried inside a
            `ScopedUndoSuppression` first, where that history is none, so its
            put-back touches no stack; and the one put-back that could meet a
            history - a door refusing the real pass, which the try makes
            impossible - writes the values back inside the same step, so the
            step still holds exactly what it held. It never takes a step off:
            JUCE's `undoCurrentTransactionOnly` also hands back, as Redo, a step
            the operator undid and then replaced (the review of 72e5723).

            VALUES ARE KEPT BY THE DOOR, `setAttribute`, and by the copies onto a
            movie's sounds. Kept here and not by the command, because every
            door that reaches the document - the EQ and send door unlocked, a
            plugin's values, a fade's moves - writes through it, and the
            keeping has to see them all.

            AND WHAT A VALUE BRINGS WITH IT IS HEARD FROM THE TREE (audit
            2026-12-26, B19): a sound locked to a movie takes the movie's ranges
            and sections and loses its own, a pool is made of a strip. The try
            left those done, so the write that followed found nothing to do and
            the step held nothing to undo. Nested scopes keep into the innermost. */
        class ScopedKeep final : private juce::ValueTree::Listener
        {
        public:
            explicit ScopedKeep (ShowDocument& documentToKeep);
            ~ScopedKeep() override;

            /** Everything changed since this scope opened, as it was. */
            void putBack();

            ScopedKeep (const ScopedKeep&) = delete;
            ScopedKeep& operator= (const ScopedKeep&) = delete;

        private:
            struct Kept
            {
                juce::ValueTree node;
                juce::Identifier property;
                bool had = false;
                juce::var before;
                juce::UndoManager* onto = nullptr;

                //  For a child: `node` is its parent, `child` the one it is about.
                enum class What { value, added, removed, moved } what = What::value;
                juce::ValueTree child;
                int index = -1;
            };

            void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) override;
            void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int index) override;
            void valueTreeChildOrderChanged (juce::ValueTree& parent, int from, int to) override;
            void keepChild (Kept::What what, const juce::ValueTree& parent, const juce::ValueTree& child, int index);

            friend class ShowDocument;

            ShowDocument& target;
            std::vector<Kept> kept;
            ScopedKeep* outer = nullptr;

            /*  The document's two revision counters when the scope opened, put
                back with the values. */
            std::uint64_t changesAt = 0;
            std::uint64_t showChangesAt = 0;
        };

        //======================================================================
        // Lookup
        //======================================================================

        juce::ValueTree findById (std::string_view id) const;
        juce::ValueTree root() const noexcept { return showNode; }

        /*  THE WALK `findById` WAS until 2026-10-18 (namespace draft §88, AVB):
            depth-first from the root, the first node in document order that
            carries the identifier. Kept for the test that holds the index to
            it, and for the two cases the index hands back to it - an
            identifier the show holds twice, and an entry an in-place change of
            `id` has left behind. */
        juce::ValueTree findByIdWalk (std::string_view id) const;

        /*  How many times `findById` has had to walk since the document was
            made: a test's count, nought on every path a show plays through. */
        std::uint64_t idWalksTaken() const noexcept { return idWalks.load (std::memory_order_relaxed); }

        /*  Whether climbing from the DCA `start` through each one's `dca` -
            the DCA it sits inside - reaches `self`. The cycle test, asked by
            the write door before a DCA is put inside another and by
            `validate()` of every DCA in a file. Bounded by how many DCAs the
            show has, so a file that already carries a cycle cannot make it
            loop. */
        bool dcaChainReaches (const std::string& start, const std::string& self) const;

        IdRegistry& ids() noexcept { return registry; }
        const IdRegistry& ids() const noexcept { return registry; }

        /** Replaces the whole document, taking over its identifiers. Used by
            the reader; nothing else should need it.

            NOT A DOOR, and the edit lock does not guard it: it replaces the
            show rather than editing it, and the lock with it. See the
            definition for why the refusal belongs to whoever opens it. */
        void adopt (juce::ValueTree newRoot, IdRegistry newRegistry);

        /*  HOW MANY TIMES THE SHOW HAS CHANGED, so that a derived answer can be
            a cache ASKED rather than a flag somebody has to remember to set.

            The mounted half of the parameter tree was moved onto exactly this
            shape in PR 3.2 and for exactly this reason: a `markStale` call is a
            line every future write path has to remember, and the one that
            forgets produces a stale reading that looks like a correct one. A
            counter on the thing itself cannot be forgotten.

            It counts CHANGES AND NOT EDITS, and the difference matters when
            reading it: one `object.move` is a remove and an add, so it may
            advance by more than one. Nothing should read the DIFFERENCE - only
            whether it differs from the number a cached answer was built at.

            It is bumped by a listener on the tree rather than by the write
            doors, which is the same argument one level down: `setAttribute`,
            `createCue` and `remove` are today's doors, the tests write through
            `ValueTree::setProperty` directly, and a phase that adds a fourth
            door would have to remember this one. The tree cannot forget.

            Never zero: a fresh document is at 1, so `0` is available to a cache
            as "never built". */
        std::uint64_t revision() const noexcept { return changeCount; }

        /*  HOW MANY TIMES THE SHOW HALF HAS CHANGED - what `show.xml` would
            say, and not where the engine had got to. `/godot/document/dirty` is
            this compared with the number the last save stamped
            (DocumentSession.h), so this is the counter that decides whether
            the operator is told there is something to save.

            THE SAME LISTENER AS `revision()`, ASKING ONE MORE QUESTION, and
            for the same reason that one is a listener: a door that forgot to
            bump it would be a dot that stayed out over an unsaved edit. A
            structural change - a child added, removed or moved, a load - bumps
            both counters unconditionally, since every one of them is something
            `show.xml` records. A PROPERTY change looks the attribute's row up in
            the schema and bumps this one only when that row is `persist ==
            show`. An attribute the schema does not know bumps it too: nothing
            but a test can write one, and when this has to guess it guesses
            dirty, because a false "unsaved" costs a save and a false "saved"
            costs a show.

            SO A GO DOES NOT LIGHT THE DOT. It writes `list/@standby` - a
            `persist == state` row - through the same choke point every edit
            uses, which moves `revision()` and not this. That is plan decision
            4, taken early so it can be overruled early, and not a law: it
            follows §3.20's line, which puts the playhead and the focus in
            state.xml precisely because losing them is not losing work, and it
            is the difference between a light that means something and one an
            operator has learned by the second act to ignore. The price is that
            state.xml can be behind with the dot out, and a standby a crash
            loses is a standby, not a show.

            TWO THINGS THAT WOULD OTHERWISE ARRIVE AS BUG REPORTS. An object's
            `id` never reaches the listener at all: `insertObject` writes it on
            a node that has not yet joined the tree, so the only change heard is
            the child being added - which counts, so nothing is lost. And the
            count is MONOTONIC: once undo exists (PR 5.4), undoing an edit will
            be a second change rather than the first one taken back, so the dot
            will not go out by undoing. What it means is "the file on disk is
            not this document's history", not "this document differs from the
            file", and namespace draft §14.15 records the second question as
            deliberately not asked.

            Starts at 1, like `revision()`, so that nought is free to mean
            "never saved". */
        std::uint64_t showRevision() const noexcept { return showChangeCount; }

        //======================================================================
        /*  Checks the whole tree against the schema: unknown elements and
            attributes, values that do not parse, duplicate or malformed
            identifiers, children where they are not allowed. Returns one
            message per problem, in document order, each naming the element it
            is about.

            Used by the reader on load and available on demand; a document that
            fails this is never handed to the engine. */
        std::vector<std::string> validate() const;

        /*  What is WRONG WITH THE SHOW but does not stop it opening.

            TWO LISTS AND NOT ONE, and the difference is the whole rule. What
            `validate` returns is a refusal: a trigger listening inside /godot,
            a start offset beside a range, a MIDI cue asking to be verified -
            things with no reading under which the file does what it says. What
            this returns is a pointer at something that is not there, and PRD
            §3.8 is explicit that such a thing is a silent no-op during tech
            rather than a broken show. `object.delete` repairs nothing
            referential by design, because repairing it would mean deciding
            what somebody meant.

            So yesterday's saved show opens tomorrow, `wfg validate` prints
            these, and a cue that is actually fired fails its run. */
        std::vector<std::string> warnings() const;

        /*  WHETHER THE SHOW HOLDS A TIME GROUP READING `source` - `ltc`, `mtc`
            or `clock` - by its own `timeSource` or the table's default, in any
            list or Persistent section (namespace draft §60, TG.6). Serve asks
            it of the clock once a show revision: the wall clock is watched,
            and its turns written to the log, only while a group exists that
            starts members by it, so a show that never names the clock never
            grows a record about it. */
        bool holdsTimeGroupOn (std::string_view source) const;

        //======================================================================
        /** The element name for a `kind` value, or empty. "memo" is a Cue,
            "group" is a Group. */
        static std::string_view elementForKind (std::string_view kind);

        /** The parameter table's owner word for an element, for addressing:
            Cue and Group are both `cue`. */
        static std::string_view ownerForElement (std::string_view element);

        /*  The container an object is ADDRESSED under, which is usually its
            owner word and is not always.

            A rack `Channel` is addressed at `/godot/slot/<id>` beside a
            processor input, because §1's first rule is that objects are
            identity-addressed and a client holding an identifier should not
            have to know which container it came out of. What it answers to the
            `refers` column is `rackChannel`, because THAT question is about
            kind - a feed naming a rack channel is a mistake the document can
            catch before the show runs. Two questions, two answers. */
        static std::string_view addressOwnerFor (std::string_view element);

        /*  The address segment an element without an identifier is reached by,
            or empty for one that is reached by id. `Show` is `document`,
            `Audio` is `audio`, `Lists` is `list` - three collections, each with
            facts of its own and nothing to look them up by. */
        static std::string_view containerSegmentFor (std::string_view element);

        /** The other direction: the element a container segment names. */
        juce::ValueTree containerElementFor (std::string_view segment) const;

    private:
        /*  The lock's refusal, or nothing when the show is not locked. Asked
            by every door that changes the show half, and at the top of
            `createRackChannel`, which is the one create that changes the
            document before it reaches its door. */
        std::optional<EditResult> refuseIfLocked() const;

        /*  The door every create comes through. `index` is a member position,
            as it is everywhere else in this class; the creates that append
            rather than place pass `doc::endOfSequence` and say so in a word. */
        EditResult insertObject (juce::ValueTree parent, int index,
                                 std::string_view elementName,
                                 const std::string& id,
                                 const std::vector<std::pair<std::string_view, std::string>>& attributes);

        /*  The containers every show has, added to a root that is missing
            any of them. Called by the constructor and by `adopt`, so a show
            that arrived from a file is shaped like one that was just made.
            Silent: no history, no change count. */
        static void ensureContainers (juce::ValueTree& root);

        void collectIds (const juce::ValueTree& node, std::vector<std::string>& out) const;

        /*  THE ONE DOOR THAT MAY WRITE A READ-ONLY ROW, and it is private so
            that it stays one. `setAttribute` refuses `access == read`, which is
            what keeps a client from writing `Bus/@firstChannel` and leaving two
            outputs summing into one interface channel - but the engine itself
            has to write it, because repacking is exactly what the layout
            commands do. The refusal stays at the door a command comes through;
            this is the inside of the house.

            It writes through the schema, so a value that does not parse is
            still refused, and it takes the row's own history, so the write
            joins the transaction its command opened. It asks the lock nothing:
            the command above it already did. */
        EditResult writeOwned (juce::ValueTree node, std::string_view element,
                               std::string_view name, std::string_view text);

        /*  Every bus the show has, in the order the list is read - which is
            `firstChannel` order, ties broken by document order. */
        std::vector<juce::ValueTree> busNodes() const;

        /*  Every named input, read the same way: first logical input, ties
            broken by document order. */
        std::vector<juce::ValueTree> inputNodes() const;

        /*  The `<Inputs>` container, made when `make` asks and there is none:
            at a fixed place, after the last bus, so the canonical bytes do not
            depend on whether the inputs or the plugin set were asked for first
            (`createPlugin` places its own after the last bus and after this). */
        juce::ValueTree inputsContainer (bool make);

        /*  `<Canvases>`, `<VideoOutputs>` or `<VideoInputs>`, made when `make`
            asks and there is none: the canvases after the DCAs, the outputs
            after the canvases, the inputs after the outputs. */
        juce::ValueTree videoContainer (std::string_view element, bool make);

        /*  WHICH LIST A LAYOUT EDIT IS ABOUT. The arithmetic is one; what the
            two sides differ in is the element, where it lives, the patch kept
            in step and the flag that says the patch has settled. */
        enum class LayoutSide { outputs, inputs };

        /*  Applies a layout edit and writes everything that came out of it: the
            structural change, every repacked `firstChannel`, the document order
            and the patch. The eight layout commands are this and a
            `doc::LayoutEdit`. */
        EditResult applyLayout (const LayoutEdit& asked, const std::string& id,
                                const std::string& kind,
                                LayoutSide side = LayoutSide::outputs);

        /*  The hardware channels each output or input has, by name; and the list laid
            out again where a move of one of two histories has left two of them on one
            channel, each keeping what it had before the move, or as the move brought
            it back (audit 2027-01-02, C27). On no history: it is worked out. */
        struct HardwareOf
        {
            std::map<std::string, std::vector<int>> channels;
            bool isPacked = true;       ///< no gap in it: a list the layout commands have kept
        };

        HardwareOf hardwareNow (LayoutSide side) const;
        void settleLayout (LayoutSide side, const HardwareOf& before, const HardwareOf& moved);

        /** The gains of every `element` whose `target` names `id`, whose width goes from `was` to `now`. */
        void reshapeGains (const char* element, const char* target, const std::string& id, int was, int now);

        /*  The histories, built empty. Called by the constructor and by the
            move, which is why it is a function rather than two loops that could
            drift apart. */
        void makeHistories();

        /*  Forgets what the last write was, so that the next one cannot join a
            transaction the document no longer holds. Said in one place because
            everything that discards a history has to say it: the move, `adopt`,
            an undo and a redo. */
        void forgetCoalescing() noexcept;

        /*  `beginTransaction`'s decision, from the key it reads off a record:
            join the step that is open, or begin a new one named after the
            command. Shared with the engine's step opened late
            (`beginEngineEdit`), so the two can never decide differently. */
        void openStep (const std::string& commandName, std::int64_t tick, const std::string& writeOrigin,
                       const std::string& address, const std::string& captured, bool held = false);

        /*  The engine's step waiting for its first write (`beginEngineEdit`):
            opened, and forgotten, by the first call for a history below. */
        void openPendingEngineStep();

        /*  THE HISTORY A STRUCTURAL CHANGE GOES ON, or nullptr while a
            suppression is in scope.

            All three structural doors take it, or none of them do.
            `AddOrRemoveChildAction::undo` for an add removes the child BY INDEX
            with an assertion that the index is still in range, so it is correct
            only while every structural change to that parent is itself
            undoable. One door left on nullptr makes undo remove the wrong cue -
            silently, and only in shows where somebody used both doors, which is
            every show. */
        juce::UndoManager* structuralHistory() noexcept;

        /*  And the history a VALUE write goes on, which the row decides.

            `persist == show` and nothing else. The state half - a list's
            standby, the focus, the lock - is where the operator is standing
            rather than what they decided (PRD §4.10), and a pointer that jumped
            backwards on Ctrl-Z would be the machine moving standby, which PRD
            §3.5 forbids for the same reason it forbids a trigger doing it. So a
            delete's standby repair and a move's standby clearing stay where they
            went: the cue comes back, and the operator decides where to stand.

            AND NONE WHILE A MACHINE EDIT IS OPEN (`beginMachineEdit`), for a
            value only. A structural change keeps its history even then: undo
            takes a child out again BY INDEX, so one change made on no history
            beside undoable ones would have a later undo remove the wrong cue -
            a far worse fault than an edit joined to the step before it. A
            machine-local command makes no structural change, which is part of
            what being one means (Command.h). */
        juce::UndoManager* historyFor (const Attribute& attribute) noexcept;

        /*  A SOUND LOCKED TO ITS MOVIE (namespace draft 37.5, WJ and WL).

            `followsAMovie`: a media cue whose `lockedTo` names a video cue
            that is there. `refusedOnAFollower`: an edit to what such a sound
            shares with its movie - its start offset, its speed, a Range of it -
            which answers `locked-to-movie`. `keepSoundsWith`: after an edit to
            what a movie shares, or to a sound's `lockedTo`, every sound locked
            to that movie is made the movie's again - start offset, speed and
            Ranges - IN THE SAME TRANSACTION, so one undo takes back both and
            an undo of either is never asked to reconcile anything.

            A sound's copy of a movie's Range takes an identifier drawn from
            the two identifiers it joins, never from the random source, so a
            replay of the log that made the edit makes the same one. */
        bool followsAMovie (const juce::ValueTree& node) const;
        bool refusedOnAFollower (const juce::ValueTree& node, std::string_view row) const;
        void keepSoundsWith (const juce::ValueTree& movie);
        void keepSoundsAfter (const juce::ValueTree& node, std::string_view row);
        bool keepingSounds = false;

        /*  A SECTION EDIT'S CARRY (namespace draft §55, ADO): `carryingSections`
            is the `keepingSounds` pattern - set while a section method writes
            through the doors, so the doors do not delegate back to it. */
        std::optional<EditResult> refuseSectionEdit (const juce::ValueTree& cue) const;
        EditResult carrySectionEdit (juce::ValueTree cue, const std::function<EditResult()>& write);
        EditResult holdFades (const juce::ValueTree& cue);
        EditResult carryThrough (juce::ValueTree cue, const std::vector<TimeRun>& runs);
        EditResult carryMarkers (const juce::ValueTree& cue, const std::vector<TimeRun>& runs);
        EditResult carryLanes (juce::ValueTree cue, const std::vector<TimeRun>& runs);
        std::string derivedIdFor (const std::string& joined);
        bool carryingSections = false;

        /*  A POOL LEFT THIN (namespace draft §168, BRB): `remove` and `move`
            note a pool a cue has left, and it is settled - dissolved with one
            member, deleted with none - once the door's edit is done. While
            `poolHold` is above nought the notes wait: `moveMany` moves several
            members out one by one and settles after the last, and a dissolve
            moving members out of its own pool must not settle it twice.
            `stripHolder` is the member or pool of `bank` played from `strip`
            now - the layout's answer, else the first whose own row names it -
            other than `besides`; nothing when none is. */
        void notePoolLeft (const juce::ValueTree& parent, const juce::ValueTree& left);
        void settlePools();
        EditResult dissolvePool (juce::ValueTree pool);
        juce::ValueTree stripHolder (const juce::ValueTree& bank, const std::string& strip,
                                     const juce::ValueTree& besides) const;
        int poolHold = 0;
        std::vector<juce::ValueTree> poolsLeft;

        //  Held for an edit of several moves; the last let go settles.
        struct PoolHold
        {
            explicit PoolHold (ShowDocument& held) : document (held) { ++document.poolHold; }
            ~PoolHold() { if (--document.poolHold == 0) document.settlePools(); }
            PoolHold (const PoolHold&) = delete;
            PoolHold& operator= (const PoolHold&) = delete;

            ShowDocument& document;
        };

        /*  A NAME THAT WAS ONLY EVER THE DEFAULT FOLLOWS ITS CUE (namespace
            draft §53, the author, 2026-10-10: "as long as the name is a default
            name, changing the media or input should update the default name").
            An empty name already follows, being shown as `cue/autoName`; this
            is for the name a drop wrote before the cue had its file, and for
            every sound dropped into a show before §53, whose name is its
            file's. Before an edit of a row the automatic name is read from,
            `defaultNameBefore` takes the cue's automatic name - nothing when
            the row is not one of them or the cue has no name to lose - and
            after it `letNameFollow` empties a name that was the automatic
            name before or is the one after, in the same transaction. A name
            somebody typed that is neither stays. */
        std::optional<std::string> defaultNameBefore (const juce::ValueTree& node, std::string_view row) const;
        void letNameFollow (const juce::ValueTree& node, const std::optional<std::string>& before);

        /*  EVERY IDENTIFIER IN THE TREE, RESERVED AGAIN, after an undo or a
            redo. Undo touches the registry not at all - `removeChild` with a
            manager holds a ref-counted handle on the child and its undo re-adds
            that same object, `id` property and all - but `remove` released every
            identifier under the node on the way out, so `findById` answers and
            `isTaken` says no.

            The failure that makes it necessary is therefore not a redo handing
            out a different identifier (a redo returns the SAME one, always) but
            the NEXT create: `generate` draws from 2^40 and inserts whatever it
            finds free, so an identifier the registry has forgotten is free, and
            a cue created after an undone delete can be handed the one a restored
            cue is already using - two objects with one identity, failing not at
            the gesture but at the next save or the next GO.

            `registry.clear()` AND NOT A FRESH IdRegistry: clear empties the
            taken set and keeps the splitmix64 state, while a new registry would
            re-seed from the system entropy source and make a second entropy
            consumer inside the class whose comment says there is exactly one -
            the property that lets the log carry every drawn identifier and a
            replay re-supply it. */
        void rebuildRegistry();

        /*  The listener half of `revision()` and `showRevision()`. Every
            structural callback bumps both counters and does nothing else;
            `valueTreeRedirected` is included because a redirect replaces the
            content wholesale, which is the biggest change of all. The property
            callback is the one that has to ask which half of the document it
            touched, so it lives in the .cpp beside the schema lookup. */
        void valueTreePropertyChanged (juce::ValueTree& node, const juce::Identifier& property) override;

        /*  AND OF THE IDENTIFIER INDEX (namespace draft §88, AVB): a node
            added is indexed with everything under it, a node taken away is
            forgotten with everything under it, and a redirect - the whole tree
            replaced - is indexed again from the root. An undo, a redo, a paste
            and a revert all arrive here as one of these. */
        void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) override
        {
            indexSubtree (child);
            bumpStructure();
            noteChild (parent, child, ChildChange::added);
        }

        void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int) override
        {
            unindexSubtree (child);
            bumpStructure();
            noteChild (parent, child, ChildChange::removed);
        }

        void valueTreeChildOrderChanged (juce::ValueTree& parent, int, int to) override
        {
            bumpStructure();
            noteChild (parent, parent.getChild (to), ChildChange::moved);
        }

        /*  A child added, removed or moved: the parent stamped as written, and
            the child noted on the agent's step while one is open (§159). */
        enum class ChildChange { added, removed, moved };
        void noteChild (const juce::ValueTree& parent, const juce::ValueTree& child, ChildChange change);
        void valueTreeParentChanged (juce::ValueTree&) override                   { bumpStructure(); }

        void valueTreeRedirected (juce::ValueTree&) override
        {
            rebuildIdIndex();
            bumpStructure();
        }

        void bumpStructure() noexcept
        {
            ++changeCount;
            ++showChangeCount;
        }

        juce::ValueTree showNode;
        IdRegistry registry;

        /*  EVERY IDENTIFIER IN THE SHOW AND THE NODE CARRYING IT (namespace
            draft §88, AVB) - the "cache invalidated in one place" `findById`'s
            comment asked for once the walk showed up in a profile, which it did:
            a GO of a cue of 5,300 messages read each message by its address,
            four walks a message, each past every message before it.

            Kept by the listener above and nowhere else, so no door has a second
            map to keep right. A miss is believed - the index holds every node
            the tree holds - and a hit is checked against the node before it is
            given out: still in this show, still carrying that identifier. An
            identifier two nodes carry (a hand-edited file) is answered by the
            walk, which picks the first in document order as it always did. */
        std::unordered_map<std::string, juce::ValueTree> byId;
        std::unordered_set<std::string> heldTwice;
        mutable std::atomic<std::uint64_t> idWalks { 0 };

        void indexNode (const juce::ValueTree& node);
        void indexSubtree (const juce::ValueTree& node);
        void unindexSubtree (const juce::ValueTree& node);
        void rebuildIdIndex();
        bool isInShow (const juce::ValueTree& node) const;

        /** The last fragment `copyToClipboard` made; engine state, never saved. */
        std::string clipboard;

        /** And the last part `copyPartToClipboard` made, kept apart from it. */
        std::string partClipboard;

        /*  Starts at 1 so that nought means "no cache has ever been built".
            See `revision()`. */
        std::uint64_t changeCount = 1;

        /*  Starts at 1 so that nought means "never saved". See
            `showRevision()`, and the move below, which has to carry it. */
        std::uint64_t showChangeCount = 1;

        /*  ONE PER DOMAIN, HELD BY POINTER, and the indirection is forced
            rather than chosen: `juce::UndoManager` declares its copy members to
            delete them, which suppresses the implicit move members too, so it
            is neither copyable nor movable - and this class has a hand-written
            move. An array of managers is the first line that would fail to
            build. */
        std::array<std::unique_ptr<juce::UndoManager>, undoDomainCount> histories;

        /*  What the last write was, so the next one can be asked whether it
            belongs to the same gesture. Empty for anything that is not a
            `node.set`, which is how every create, delete and move breaks a
            coalescing run without a rule of its own. */
        std::string lastWriteAddress;
        std::string lastWriteOrigin;
        std::int64_t lastWriteTick = 0;

        /*  Whether the last write was held (§125, BFC): a run of held writes
            joins whatever their addresses, and only held writes join it. */
        bool lastWriteHeld = false;

        /** Nought means writes are recorded. See `ScopedUndoSuppression`. */
        int undoSuppressions = 0;

        /*  THE AGENT'S STEPS (§159, BNY): each its own one-transaction history,
            and what it did, for the check before it is taken back. The values
            and the children are read from the listener while the step is open
            and settled when it closes. */
        struct AgentStep
        {
            std::uint64_t number = 0;
            std::string command;
            std::int64_t tick = 0;
            bool undone = false;
            std::unique_ptr<juce::UndoManager> history;

            /*  AND WHICH STEPS OF THE SHARED HISTORY WROTE THE ROW SINCE (audit
                2026-12-27, document-1), by their numbers (`sharedStep`). An undo
                or a redo of one of them is the operator's own word on their own
                value; of a step from before, it is not. A step both sides of the
                agent's write is among them once it has written the row again. */
            struct Value
            {
                juce::ValueTree node;
                juce::Identifier property;
                juce::var after;
                std::vector<std::uint64_t> since {};
                juce::var under {};     ///< what is there once the step is taken back

                /*  What an undo or a redo of the operator's has left under it since
                    (audit 2027-01-02, C59), which is what taking the step back brings:
                    it had found a value they have undone. */
                std::optional<juce::var> beneath {};
            };
            struct Child
            {
                juce::ValueTree parent, child;
                juce::ValueTree from;       ///< of one added: where in the show it came from, if it did
            };
            std::vector<Value> values;
            std::vector<Child> added, removed, moved;

            /*  `showChangeCount` when the step closed: a write to the show
                stamped later than this is a write made since. */
            std::uint64_t closedAt = 0;

            std::uint64_t beside = 0;       ///< `sharedStep` when it was made
            bool untouched = false;         ///< taken back, and nobody had written on what it made

            //  The stamps (`lastShowWrite`) of the objects it wrote on, from before it did.
            std::unordered_map<std::string, std::uint64_t> stampsBefore;
        };

        std::deque<AgentStep> agentHistory;

        /*  The agent's values nobody has written over since, and those an undo or
            a redo of an older step took, put back (B109) - each unless the show
            would then not open (audit 2026-12-27, document-2). */
        std::vector<AgentStep::Value> agentValuesStanding() const;
        void putAgentValuesBack (const std::vector<AgentStep::Value>& standing);

        /*  What the show says against itself while an agent's step stands, and
            those of its steps taken back that an undo or a redo of the operator's
            left without what they stood on: the undone step need not have written
            the row the agent did. */
        std::vector<std::string> problemsBesideAgent() const;
        bool takeBackWhatNoLongerFits (const std::vector<std::string>& problemsBefore, std::uint64_t sharedMoved);
        bool bringBackItsPlace (const std::vector<juce::ValueTree>& gone, const std::vector<juce::ValueTree>& tookOut);
        static constexpr int mostTried = 32;        ///< each a reading of the whole show, on the tick
        bool canComeAgain (const AgentStep& step) const;

        /*  What the move of the shared history now being made has touched, and the
            step an operator's next write is part of: numbered from one, a number
            never given twice. */
        bool historyMoving = false;
        std::vector<std::pair<juce::ValueTree, juce::Identifier>> movedRows;
        std::uint64_t sharedStep = 1;
        void countOperatorsWrite (const juce::ValueTree& node, const juce::Identifier& property);

        /*  THE SHARED HISTORY'S STEPS BY THOSE NUMBERS (proofread 2026-12-28,
            07-document 5), beside JUCE's own stack, which names a transaction
            and cannot say which one it is: done, and taken back, the next to
            move at the end of each. Kept from the agent's first step on; one
            from before it is not there, and reads as nought. A step is noted as
            the next begins or is asked back, when JUCE says whether it holds
            anything. */
        std::vector<std::uint64_t> sharedDone, sharedUndone;
        void noteSharedStep();

        /*  Whether the agent's value stands through the move just made, and the
            step moved from one of those lists to the other. */
        enum class Move { undo, redo };
        std::vector<AgentStep::Value> standingThrough (Move move, const std::vector<AgentStep::Value>& standing);
        bool moveAgentStep (AgentStep& step, Move move);
        std::optional<std::string> moveHistory (UndoDomain domain, Move way);
        std::string historyRefused;

        //  What a move of a history has just taken from its place in the show, whether or not to another.
        std::vector<juce::ValueTree> takenOut;

        //  What an undo or a redo has just put into the show, and one of those renamed that has another's name (B103).
        std::vector<juce::ValueTree> broughtBack;
        void settleTwins();

        std::uint64_t nextAgentStep = 1;
        bool agentStepOpen = false;

        /*  THE LAST SHOW WRITE ON EACH IDENTIFIED OBJECT, as `showChangeCount`
            then: a value written on an object, or on an unidentified part of
            it, stamps the object; a child added, removed or moved stamps the
            parent. What lets a step ask whether anything inside what it made
            was written since. Never saved, never published. */
        std::unordered_map<std::string, std::uint64_t> lastShowWrite;

        void openAgentStep (const std::string& commandName, std::int64_t tick);
        void closeAgentStep();
        bool recordingAgent() const noexcept { return agentStepOpen && undoSuppressions == 0; }
        void stampShowWrite (const juce::ValueTree& node);
        std::uint64_t lastWriteInside (const juce::ValueTree& node) const;
        /*  Whether what was written since on an object the step made is a
            difference: it is what a person has done to it, except where the
            steps after it are taken back with it. */
        enum class Since { counts, ignored };
        std::string whatDiffers (const AgentStep& step, Since writtenSince = Since::counts) const;

        /*  Set by `beginMachineEdit`, cleared by `beginTransaction`: while it
            is, every write goes on no history, as inside a suppression. */
        bool machineEditing = false;

        /*  THE ENGINE'S STEP NOT YET OPENED (`beginEngineEdit`): its command,
            tick and key, held until the record first writes to the show's
            history and dropped by the next record's hook if it never does. */
        bool engineStepPending = false;
        std::string pendingStepName;
        std::int64_t pendingStepTick = 0;
        std::string pendingStepAddress;

        /*  The innermost `ScopedKeep` open, or null: what the write door tells
            about a value before it changes it. */
        ScopedKeep* keeping = nullptr;

        /** Tells the open `ScopedKeep`, if any, what `property` holds before it is written. */
        void keepBefore (const juce::ValueTree& node, const juce::Identifier& property,
                         juce::UndoManager* onto);

    public:
        /*  MOVED WITH CARE AND NEVER COPIED, because the listener behind
            `revision()` is registered with the tree BY ADDRESS.

            A defaulted move would carry the listener registration of the object
            being moved from, and the moved-to document would hear nothing: its
            revision would stand still while its show changed underneath it,
            which is the one failure a revision counter exists to prevent. So
            the move deregisters there and registers here.

            And it moves every member BY NAME, which is the cost of writing it
            by hand: a counter added to the class and not to the move is a
            moved document that silently restarts its count. `showChangeCount`
            is moved there beside `changeCount`, and a moved document that
            restarted it would disagree with every session that had stamped the
            old number: dirty with nothing to save, and then, some edits later,
            clean with everything to save.

            THE HISTORIES ARE THE ONE MEMBER THAT IS REBUILT EMPTY RATHER THAN
            CARRIED, and that is a decision and not an oversight. The only place
            a document is moved is a test helper returning one that has just been
            read, so there is no history worth keeping; and a move that silently
            carried actions holding ref-counted handles into a tree, across the
            one seam this class hand-writes, is the same class of bug as the
            listener registration that seam exists to fix.

            A copy is refused outright. `juce::ValueTree` is a reference type, so
            a copied document would not be a second show but a second handle on
            one - two objects that could be edited through either and would
            disagree about their identifier registries. Nothing wants that;
            saying so at compile time is cheaper than finding out. */
        ShowDocument (const ShowDocument&) = delete;
        ShowDocument& operator= (const ShowDocument&) = delete;

        ShowDocument (ShowDocument&&);
        ShowDocument& operator= (ShowDocument&&);

        ~ShowDocument() override;
    };
}

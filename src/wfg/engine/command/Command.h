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
    A named command (PRD §3.2, §4.11): "every gesture-reachable action exists as
    a named command, so it can be bound to a button, called over OSC, or found
    in a menu". The registry is the complete list; the OSCQuery surface, the
    event log, the CLI and the replay tool are all projections of it.

    A handler runs on the tick thread with the arguments already checked
    against the signature (arity and types, with i<->f coerced). It returns an
    Outcome; the engine writes the log record from that, never from the
    submitted event, so that what the log holds is what was APPLIED — with any
    id the handler generated in place of the argument the caller left out.
*/

#include <wfg/engine/osc/OscValue.h>

#include <functional>
#include <string>
#include <vector>

namespace wfg
{
    struct CommandParam
    {
        std::string name;
        /*  One OSC type tag: i h f d s b T (a bool accepts T or F), or '*'
            for "whatever the target declares" - see the note in
            CommandRegistry.cpp, and node.set, which is the only user. */
        char typeTag = 's';
        bool optional = false;    // optional params come last and may be omitted

        /*  AS MANY AS THERE ARE, of this type, and only on the LAST parameter.

            A few commands answer with a number of identifiers that depends on
            what they found rather than on their signature: one GO on a member
            three manual groups deep creates a run for each group it entered,
            and the record has to carry all of them because a replay never draws
            an identifier of its own. A fixed arity cannot describe that, and a
            command whose own record fails its own arity check is a session that
            cannot reproduce itself - which is exactly what `go` did, silently,
            for anybody whose show nested one manual group inside another.

            `optional` still says whether the tail may be EMPTY. Variadic and
            required together means one or more. */
        bool variadic = false;
    };

    struct Outcome
    {
        bool applied = false;
        std::string reason;                    // a reason code when not applied, e.g. "unknown-id"
        std::vector<osc::Value> appliedArgs;   // the arguments as applied, for the log

        /*  WHERE A REFUSAL HAPPENED, when the reason alone cannot say: the one
            address of several a `node.setMany` was refused at (namespace draft
            §30.11). Read at `/godot/engine/lastError` after the command's name,
            to the end of the line, since an address a client sent may hold a
            space - and never written to the log, whose
            record already carries every argument and whose line is a contract
            this does not change. Empty for every other refusal. */
        std::string detail;

        static Outcome ok (std::vector<osc::Value> args)
        {
            Outcome o;
            o.applied = true;
            o.appliedArgs = std::move (args);
            return o;
        }

        static Outcome rejected (std::string reasonCode)
        {
            Outcome o;
            o.reason = std::move (reasonCode);
            return o;
        }
    };

    /*  What a handler is given. Phase 1 grows this (the document, the tree, the
        lists) one PR at a time; the skeleton only knows the tick. It is a struct
        of references so that a handler can be unit-tested with a hand-built one. */
    struct CommandContext
    {
        std::int64_t tick = 0;
        const std::string* origin = nullptr;
    };

    using CommandHandler = std::function<Outcome (CommandContext&, const std::vector<osc::Value>& args)>;

    struct Command
    {
        std::string name;                  // dotted, lower case: "standby.next"
        std::string description;
        std::vector<CommandParam> params;
        bool mutates = true;               // false for pure queries; the log records both
        CommandHandler handler;

        /*  WHETHER IT ACTS ON THIS MACHINE ALONE (namespace draft §58, RD.3,
            decision AGC): it chooses, tests or reports this computer's own
            equipment - its audio interface, its plugin host - or touches its
            files, its folder or its windows. A backup playing the same show
            beside a main has other hardware and a disk of its own, so such a
            command is never sent down the redundancy link, whoever asked for
            it, and is never a step of undo: the transaction hook opens none
            for it (`pair::isMachineLocal`), so the two machines' histories
            keep the same shape.

            WHAT IT MAY WRITE TO THE SHOW is the machine's rows only (the
            `scope` column), and no object made, deleted or moved: the hook
            puts every value it writes on no history, so a show row written
            here would be an edit no undo could reach and the other machine
            would never see, and a structural change cannot be kept off one
            safely (ShowDocument::historyFor says why).

            Last, with a default, so every registration that does not say is
            the show's; one that does says so with `machineLocal (...)`
            below, beside its name. */
        bool machineLocal = false;
    };

    /*  A command marked as acting on this machine alone, written around the
        braces of a registration:

            registry.add (machineLocal ({ "plugin.scan", "Scans this machine...", ... }));

        so that the mark sits at the top of the registration, where the name
        is, rather than after a handler forty lines long. */
    inline Command machineLocal (Command command)
    {
        command.machineLocal = true;
        return command;
    }

    /*  Reason codes are part of the log format and therefore a contract; keep
        them here, in one place, spelled exactly as the log spells them. */
    namespace reason
    {
        inline constexpr const char* unknownCommand  = "unknown-command";
        inline constexpr const char* arity           = "arity";
        inline constexpr const char* typeMismatch    = "type-mismatch";
        inline constexpr const char* nonFinite       = "non-finite";
        inline constexpr const char* unknownId       = "unknown-id";

        /*  The cue exists and is in this list, and it is not one of that list's
            STOPS - the places the standby pointer is allowed to stand. What is
            left after that is a cue in a group's header, in its footer, or in a
            persistent section: cue lists a group runs for itself (§3.6), never
            a row of the show the operator steps through. The remedy is to park
            on the group that owns it.

            SPELLED `not-manual-path` UNTIL 2026-09-16, and the rename is a
            contract change made deliberately rather than a tidy-up: this code
            reaches `lastError` and the namespace draft's reason table, so
            somebody's client is matching on the string. It had to move because
            the rule underneath it moved. The pointer may now be parked inside a
            timeline or an automatic group, so that one cue of a scene can be
            tried on its own, and "not on the manual path" both refused things
            that are no longer refused and named a rule that is no longer the
            rule - the worst kind of stale word, one a reader would act on.
            `not-a-stop` is said in `stops`, which is the word `cue/CueList.cpp`
            already gives the places the pointer may be, and it stays true
            however much else widens.

            ITS OWN CODE rather than `not-in-list`, because the two send somebody
            somewhere different. `not-in-list` means "you named the wrong list";
            this one means "that cue is part of a group's preparation, not a row
            of the show". */
        inline constexpr const char* notAStop        = "not-a-stop";

        /*  A manual sequence group was asked to run by something that is not
            GO - `cue.fire`, or a trigger.

            §3.6 makes the OPERATOR the parent of a manual group: its members
            start on GO, one press at a time. Fired by name there is nobody to
            press anything, so it would run its header, start its first member
            and then wait for a GO that is never coming - a scene stuck halfway
            with its voices held.

            Refused rather than quietly promoted to automatic, because "run this
            group without me" is a thing somebody may well want and is a
            different group from the one they wrote. */
        inline constexpr const char* needsGo          = "needs-go";

        /*  A CUE THAT IS OFF FOR THIS RUN was fired by name, by a trigger or
            by a start cue (namespace draft §27, PP): its file has it disabled,
            or a disable cue has switched it off. "A disabled cue is skipped,
            not deleted", and until 2026-10-05 only GO honoured the first half
            of that - a trigger still fired a cue its designer had switched off. */
        inline constexpr const char* disabled         = "disabled";

        /*  A SAMPLER MEMBER FIRED BY NAME WITH NO STRIP UNDER IT (Phase 6). A
            member of a sampler group is launched by a hand on a strip; fired
            by name while it holds one, the firing is a press on that strip,
            and with none there is nowhere for it to be played from - the
            group is not armed, or this member is past the last strip. */
        inline constexpr const char* needsStrip       = "needs-strip";

        /*  A GO INSIDE THE SHOW'S LEAST TIME BETWEEN TWO GOs (`list/goDebounce`,
            PRD §3.7, 2026-09-28): the last GO fired something less than that
            long ago, so this one is taken for a bounce and fires nothing. The
            standby has not moved, so the next GO outside the window fires what
            this one would have. */
        inline constexpr const char* tooSoon          = "too-soon";

        /*  THE SHOW HELD (PRD §3.34, the author's 2026-10-25): Pause stands
            everything still until Play, and nothing that starts a cue - a GO,
            a fire by name or number, a trigger, a pad, a load to time, Doh! -
            is let in meanwhile. Nothing is queued: Play starts nothing, and
            the press is to be made again. */
        inline constexpr const char* paused           = "paused";

        /*  DOH! PRESSED AFTER ITS WINDOW (`list/dohWindow`, PRD §3.32,
            2026-10-01): the last GO is older than the show allows a Doh to
            reach back, or the window is nought and Doh! is off. Nothing moves. */
        inline constexpr const char* tooLate          = "too-late";

        /*  DOH! WITH NO GO TO TAKE BACK: none yet, the last one already
            taken back, or forgotten by a jump on its list. */
        inline constexpr const char* nothingToTakeBack = "nothing-to-take-back";

        /*  DOH! AFTER A TRIGGER ON THE GO'S LIST (the author, 2026-09-30):
            a cue fired by name, a trigger, or a hand on a pad of the bank the
            GO armed, since the GO - so the GO is being played on, and taking
            it back could undo a correct one. Taking back a trigger is a later
            version's. */
        inline constexpr const char* triggerAfterGo   = "trigger-after-go";

        /*  SHIFT+F WITH NO GO TO FLAG (namespace draft §63, ALO): no GO has
            fired anything since the show opened, so there is no cue the last
            GO fired. A GO on an empty standby, or one refused too soon, fired
            nothing and is not that GO. */
        inline constexpr const char* nothingToFlag    = "nothing-to-flag";

        /*  A PRESS ON A TAKE WITH NOTHING TO PRESS IT THROUGH (Phase 9c,
            namespace draft §19.6): Rec, Loop or a layer asked of a sampling
            channel no sounding mic cue holds - its cue not fired yet, ended,
            or still ringing out after a stop. What a take records is a cue's
            input, so with no cue there is nothing to record. Undo and Clear
            need none and are never refused it. */
        inline constexpr const char* notRunning       = "not-running";

        /*  EVERY LAYER IN USE (decision CA): the channel keeps as many passes
            on its take as its `layers` row says, and one more is refused until
            one is undone or the take is cleared - folding the oldest into the
            take while the loop plays would be a copy of it on the audio thread. */
        inline constexpr const char* layersFull       = "layers-full";

        /*  KEEP ASKED OF A TAKE THAT IS NOT CLOSED (Phase 9c, §19.8): nothing
            recorded yet, or a take still recording - there is no whole take
            to write until Rec closes it. */
        inline constexpr const char* notClosed        = "not-closed";

        /*  A KEEP IS STILL WRITING THE TAKE (Phase 9c, §19.8): Undo and Clear
            would empty what the writer is reading, and a second Keep would
            write the same take twice. Until `take.kept` says it is done. */
        inline constexpr const char* busy             = "busy";

        /*  A LANE ARMED, OR A PASS ASKED, WITH THE FADERS FLIPPED TO NO CUE
            (namespace draft §34): a lane is a fader's, and until the faders
            show a cue there is no fader to arm or to record. It replaced
            §20.9's `no-fader` and `not-waiting` with the fader taken by touch. */
        inline constexpr const char* notFlipped       = "not-flipped";

        /*  A CURVE ARMED, OR A PASS ASKED, WITH NO OSC CUE ARMED FOR RECORDING
            (namespace draft 45, O.9) - the curves' `not-flipped`. */
        inline constexpr const char* notArmed         = "not-armed";

        /*  The argument's TYPE was right and its VALUE is not one this command
            accepts - a scope that is neither "round" nor "group", a stop verb
            nobody has heard of.

            Its own code rather than `type-mismatch`, which says the wrong KIND
            of thing arrived and sends somebody to look at their encoder. This
            one says the right kind of thing arrived carrying a word that means
            nothing here, and the remedy is to read the list. */
        inline constexpr const char* badValue        = "bad-value";
        inline constexpr const char* badAddress      = "bad-address";
        inline constexpr const char* readOnly        = "read-only";
        inline constexpr const char* notInList       = "not-in-list";
        inline constexpr const char* retiredId       = "retired-id";
        inline constexpr const char* malformedPacket = "malformed-packet";

        /*  The datagram was well formed and came from somebody this show does
            not know: strict senders is on and no declared device holds that
            address with `rx` set.

            Its own code rather than `malformed-packet`, which says the bytes
            were wrong and sends somebody to look at their encoder. This one
            says the bytes were fine and the SENDER was not on the list, and
            the remedy is one row in the show settings - which is a different
            afternoon entirely. It is what a `Drop` record carries, so the log
            of a quiet evening says who was talking and was not heard. */
        inline constexpr const char* unlistedSender  = "unlisted-sender";

        /*  The bytes did not reach the disk: a full volume, a folder that went
            away, a replace the platform refused. The command was well formed
            and everything it named was found; what failed is the writing.

            Its own code rather than `bad-address`, which `document.save` said
            for this until Phase 5 and which is a lie about a full disk - it
            sends somebody to check the path they typed, and the path was fine.
            The distinction a client actually needs is between a refusal it can
            fix by sending something else and one it cannot, and this is the
            second kind: nothing about the request will make it succeed until
            something outside Go.dot changes.

            It does NOT mean the show was left half written and it does not
            promise the opposite either; what survives on disk is the writer's
            business to say, not this word's. */
        inline constexpr const char* writeFailed     = "write-failed";

        /*  WHO SENDS TO THE DEVICES, ASKED OF A MACHINE THAT CANNOT SAY (namespace
            draft §58.5, RD.7): an operator's `pair.takeOver`, `pair.handOver`
            or `pair.keep` on a machine whose seat makes it meaningless.
            `not-paired` - the machine has no role; `not-holding` - take over
            what already sends; `not-sending` - hand over, from a machine that
            holds; `not-linked` - hand over to a machine that is not there;
            `not-both-sending` - keep the show, outside two machines both
            sending (AFQ). Each a fact about the moment, and each says what
            would make the command mean something. */
        inline constexpr const char* notPaired       = "not-paired";
        inline constexpr const char* notHolding      = "not-holding";
        inline constexpr const char* notSending      = "not-sending";
        inline constexpr const char* notLinked       = "not-linked";
        inline constexpr const char* notBothSending  = "not-both-sending";

        /*  `pair.realign` on a machine that does not follow (namespace draft
            §58.5, RD.8): there is no leader whose position to take - it sends,
            or waits for its main, or is not paired. */
        inline constexpr const char* notFollowing    = "not-following";

        /*  `pair.adoptShow` WITH NO SHOW OF THE OTHER MACHINE'S TO TAKE
            (namespace draft §58.5, RD.10): a follower fetches its leader's show
            text as soon as the two shows are found to differ, so this is the
            moment after the link came up, or after the leader's show moved,
            and before it arrived - or two shows that are the same, where
            nothing was fetched because there is nothing to take. The
            implementer's word, the author's to change. */
        inline constexpr const char* notFetched      = "not-fetched";

        /*  Show mode is on, and the command would have changed the show half
            of the document: a create, a delete, a move, or a write to a value
            that persists in show.xml.

            Its own code rather than `read-only`, which says the NODE can never
            be written and sends somebody to read the table. This one says the
            node is writable and the SHOW is fixed, which is a fact about
            tonight rather than about the address - and the remedy is one write
            to /godot/document/locked, which is the operator's to make.

            Said by the document's four doors, so a command added next year is
            refused without having to know the lock exists. The four commands
            that change the show without knocking at a door - `undo` and `redo`,
            which write through JUCE's own actions, and `document.revert` and
            `document.recover`, which write through `adopt` - say it in their own
            handlers instead, and namespace draft §14.11 says why. What it never covers
            is where the operator is standing: GO, the standby, the focus and a
            mounted write reach no door that says it. */
        inline constexpr const char* locked          = "locked";

        /*  A SOUND LOCKED TO ITS MOVIE (namespace draft 37.5, WJ, WL) was asked
            to change what it shares with the movie - its start offset, its
            speed, its Ranges. The movie leads: those are copied from it in the
            same edit as every change to it, so a change made on the sound would
            be undone by the next one made to the movie. The remedy is to edit
            the movie, or to detach the sound (clear its `lockedTo`). */
        inline constexpr const char* lockedToMovie   = "locked-to-movie";

        /*  A SEND BETWEEN AUXES THAT WOULD MAKE AN AUX HEAR ITSELF (namespace
            draft §176, BUE): into the aux itself, or into one that already comes
            back to it through the others. Refused when it would be made, and
            when one a show already has would be raised or switched on - it may
            be lowered, switched off or deleted. The remedy is to send elsewhere,
            or to take away the send that brings the sound back. */
        inline constexpr const char* feedbackLoop    = "feedback-loop";

        /*  A FROZEN EDIT (namespace draft §55, ADN) was asked to change its
            sections, or a section's row: the cue plays the bounce, which the
            change would not reach. The remedy is `media.unfreeze`, after which
            the sections are live again and the render follows them. */
        inline constexpr const char* frozen          = "frozen";

        /*  THE SHOW'S LAST CUE LIST was asked to go (the author, 2026-10-18:
            "There can't be less than one cuelist"; namespace draft §85): GO acts
            on a cue list, and a show with none would have nothing for it. A
            cart may always go. The remedy is to make another list first. */
        inline constexpr const char* lastList        = "last-list";

        /*  A NINTH INSERT ON ONE CUE (namespace draft §133, stage 4): a voice
            carries eight insert places at most, and a cue's inserts fill
            them one each. */
        inline constexpr const char* chainFull       = "chain-full";

        /*  IN SHOW MODE, A CUE WHOSE PLUGINS ARE STILL LOADING (namespace
            draft §133, stage 5, BGI): a GO on a standby, or a fire of a cue,
            that has an insert switched in whose plugin has not come up yet.
            Refused, said, and nothing queued: the next press fires it. */
        inline constexpr const char* pluginsLoading  = "plugins-loading";

        /*  THE STACK IS EMPTY, and that is not the same fact as the show being
            unedited: a `document.revert`, a `document.recover` or a bundle load
            clears the history without clearing the show, and an edit that wrote
            nothing - a value set to what it already was - never reached it.

            Its own code rather than `bad-value`, because nothing about the
            request is wrong: `undo document` is the same words it was a moment
            ago, and what changed is that there is nothing left behind it. A
            client greys its menu item from `/godot/document/canUndo` and never
            has to read this; it exists so that the one which does not is told
            plainly rather than shown a refusal about its arguments. */
        inline constexpr const char* nothingToUndo   = "nothing-to-undo";

        /*  AN AGENT'S STEP THAT NO LONGER STANDS (namespace draft §159, BNY):
            somebody - a person, a device, the agent itself - has since changed
            a value the step wrote, something it made, or the place something it
            removed came from. Taking it back would overwrite that later
            decision, so it is refused, and the detail names the first thing
            that differs. */
        inline constexpr const char* changedSince    = "changed-since";

        /*  Nothing has been undone, or an edit since has cleared the redo half.

            Two causes and one word, because the remedy is the same: there is no
            forward history to walk. The second is the one that surprises people
            - undoing three edits and then typing anything at all discards the
            three, which is how every editor behaves and is worth saying here
            rather than in the client that has to explain it. */
        inline constexpr const char* nothingToRedo   = "nothing-to-redo";

        /*  `document.recover` or `document.discardRecovery` on a bundle with no
            `recovery/` to adopt or to delete.

            Its own code rather than `bad-address`, because the path was right:
            the bundle is the one this session opened, and what is missing is a
            folder inside it that only ever exists when a previous session left
            work behind. A client greys the gesture from
            `/godot/document/recovery` and never has to read this; it exists so
            that the one which does not is told plainly, and so that a client
            asking twice is not told its address is wrong.

            It also covers a `recovery/show.xml` that cannot be read, which is a
            file the atomic write makes very nearly impossible and which is
            nothing anybody can adopt when it happens anyway. Refusing an empty
            gesture is cheaper than pretending it worked. */
        inline constexpr const char* noRecovery      = "no-recovery";

        /*  A mount's namespace file could not be read, or is not a usable
            OSCQuery description. Distinct from bad-address on purpose: the
            mount exists and was named correctly, and what failed is the file it
            points at - which is somebody else's, and is the thing to go and
            look at. */
        inline constexpr const char* badNamespace   = "bad-namespace";

        /*  A PRESET NO INSTALLED FILE CARRIES (namespace draft §57, AFO): the
            slug `mount.createFromPreset` names is not under presets/devices,
            or a replayed record's file is gone from the bundle. */
        inline constexpr const char* unknownPreset   = "unknown-preset";
    }
}

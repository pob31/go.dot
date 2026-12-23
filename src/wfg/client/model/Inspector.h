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
    One cue's parameters, in the order somebody works in.

    BUILT FROM THE TREE AND NEVER FROM A COPY OF THE PARAMETER TABLE. Every
    field here comes from the node itself - its type tags, its access, its
    range, its description - which is what §14.2 means by a generic inspector
    and what makes a row added to the CSV appear in this window with no line
    written anywhere. The page proved the shape; this is the same shape in C++.

    THE ORDER IS THE PAGE'S, TRANSCRIBED AS DATA, because the author settled it
    there with the page open (2026-09-16) and a window that re-argued it would
    be two clients disagreeing about where `preWait` goes. The tree is
    alphabetical inside each owner, which puts `postWait` above `preWait` and
    `duration` under another owner word entirely - the one ordering nobody
    works in. So four blocks:

        what it is      number, name, shortName, colour, notes
        when            preWait, duration, postWait
        what it does    the kind's own rows, in that kind's working order
        in the list     enabled, preset

    A row nobody has named falls to the end of its block, alphabetically, so a
    new row in the parameter table turns up somewhere predictable rather than
    vanishing.

    WHAT IS A DECISION AND WHAT IS THE MACHINE ANSWERING BACK is decided by the
    node and never by a list of names: a WRITABLE row is something somebody
    chose, and a read-only one is the engine reporting - `kind`, `parent`,
    `index`, `prepare`, a hash. The second kind goes behind a fold (author,
    2026-09-16: "we could hide the internal stuff like the various UIDs, hash
    and other things that are not really necessary for the user"). A row that
    becomes writable, or arrives writable, moves by itself.

    std only, like the rest of model/.
*/

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wfg::tree { class TreeSnapshot; }

namespace wfg::client::model
{
    /*  HOW A FIELD IS BEST ASKED FOR, which is not always a box.

        `loops` is the case that earned this. It is one integer carrying three
        different questions - does this repeat at all, for ever or a set number
        of times, and how many - and a box showing `0` answers none of them:
        the author set the field beside it twice, ran the show, and watched an
        ambience bed loop for ever both times (2026-09-18). Nothing was broken;
        the panel simply never said what it was asking.

        So a control may be composed. The VALUE is still one integer and the
        commit is still one `node.set`: what changes is how somebody is asked. */
    /*  WHICH CONTROL ASKS A FIELD BEST. Decided from the node wherever the
        node can say so - a `T` row is a switch, a closed set of values is a
        choice - and NAMED only where no property of the row could have said
        it: `loops`, where one integer carries three questions, and `file`,
        where the value is a name on a disk that a machine can be asked to
        find. Both stay ordinary text underneath and send the same `node.set`,
        so the generic route is never the only casualty of the specific one. */
    /*  `cueRef` is a field that names another cue - a fade's or a stop's
        target - and takes the cue's number or name as well as its identifier
        (author, 2026-09-18); the window resolves what was typed to the
        identifier before it is written (model/Reorder.h). */
    /*  `longText` is a field written at length - a cue's notes, what to look
        out for before GO - and gets a box of several lines rather than one
        (author, 2026-09-18: "the edit field in the Inspector is too limited
        for this"). */
    enum class Control
    {
        text, toggle, choice, loopCount, file, cueRef, longText,

        /*  A FADE'S CUSTOM SHAPE, drawn (namespace draft §158): how far along
            the way at each moment, as (time, how far) pairs - a small graph a
            hand adds points to, drags and takes them off. */
        shape,

        /*  A MENU OF THE SHOW'S OUTPUTS, which is a choice whose options the
            parameter table cannot declare: a bus is an object somebody made,
            so the legal values are a fact about THIS show and change as the
            rig is written. `choices` carries them, id and label apart, because
            the row stores an identifier and a designer reads a name - and a
            menu that wrote the name would break the moment somebody renamed
            an output. */
        busRef,

        /*  A MENU OF THE SHOW'S DEVICES, and the one control here that does
            not write the row it is drawn on.

            A network cue carries the whole address it writes, prefix and all,
            so which box it is aimed at is not a field: it is the front of that
            address. Rather than adding a second place for the answer to live -
            which could then disagree with the address - this line is DERIVED
            from the address and commits back to it. Picking a device rewrites
            the cue's `address`, which is an ordinary `node.set` and needs no
            new command, no new attribute and no new refusal.

            Its `choices` therefore hold whole addresses as keys, not
            identifiers. See `model::targetChoices`. */
        deviceRef,

        /*  ONE PART OF A DESCRIBED DEVICE'S ADDRESS, a menu (namespace draft
            §56, AEP): the target menu's sibling, derived from the same
            `address` row and committing back to it - each choice's key a whole
            address, the child's name its label. One line per level of the
            device's tree. See `model::pathSteps`. */
        pathRef,

        /*  A MENU OF THE SHOW'S MIDI PORTS. The same kind of thing as an
            output's menu and unlike the device one above: it writes an
            IDENTIFIER, because a cue names the port the show declares and a
            port's name is what a person reads and may rename. The row already
            held that identifier; what was missing was anything to pick it
            from, so it was a box you typed eight characters into. */
        portRef,

        /*  A MENU OF THE SHOW'S DCAS (PRD §3.28), and the port menu's twin: it
            writes an IDENTIFIER - the mark a media cue, a group or a fade
            carries - and a person reads the DCA's name, which may change while
            every cue marked with it stays marked. The mark is on the member
            and never a list on the DCA (§4.12), so putting eight cues on one
            DCA is eight writes of the row this menu is drawn on: the `node.set`
            a selection already sends, and nothing new. */
        dcaRef,

        /*  A MENU OF THE SHOW'S SAMPLER STRIPS, faders and pads (author,
            2026-09-25), the DCA menu's twin: it writes a strip's IDENTIFIER
            to a sampler member's `strip` row, and each item says what is on
            that strip - another member of the group, what an earlier group in
            the list put there, or free. "automatic" is the empty id. */
        stripRef,

        /*  A MENU OF THE SHOW'S NAMED INPUTS (Phase 9b), the output menu's
            twin on the other side of the interface: it writes an input's
            IDENTIFIER to a mic cue's `input` row, and a person reads its name,
            how wide it is and which logical inputs it takes. */
        inputRef,

        /*  A MENU OF THE RACK'S CHANNELS (Phase 9b): it writes a channel's
            IDENTIFIER to a mic cue's `channel` row, and each item says what
            the channel takes in and puts out - which the cue's input has to
            fit. */
        channelRef,

        /*  A MENU OF THE SHOW'S CANVASES (Phase 8a): it writes a canvas's
            IDENTIFIER to a video cue's `canvas` row, and each item says the
            canvas's name and its size. */
        canvasRef,

        /*  A MENU OF THE GROUPS AROUND THIS CUE, for its `preset` (namespace
            draft §30, decision QZ): which group's header gets the cue ready
            when the pointer parks there. The author looked for "a header/
            preset toggle in the cues" and found a bare box wanting a group's
            eight-character identifier. The legal answers are a fact about
            where THIS cue sits, not about the parameter table, so they arrive
            with the reading as an output's do: not prepared ahead, then its
            own group, then each group outside it, innermost first, read by
            name and written as the identifier. Over several cues, only the
            groups around every one of them. */
        groupRef,

        /*  A MENU OF THE SHOW'S MOVIES (namespace draft 37.5, WJ): which movie
            a sound is locked to, "not locked" first - picking it detaches the
            sound. Written as the identifier, read by number and name. */
        movieRef,

        /*  A MENU OF THE SHOW'S VIDEO INPUTS, and one of its VIDEO INSERTS
            (namespace draft §44, YC, YE): identifiers written, names read, as
            the canvases' menu. */
        videoInputRef,
        videoInsertRef,

        /*  A BUTTON THAT OPENS THE PANEL AT THE FOOT on this cue (author,
            2026-09-21: "it would be great if the controls to show the
            waveform, the send levels, the EQ, the group timeline were in the
            inspector. No hunting in the menus").

            It is not an attribute and writes nothing: `value` carries the
            SUBJECT the button opens, in the words `model::Subject` uses, and
            the window turns that into a `setFoot`. It sits among the fields
            because that is where somebody is already looking when they want
            one - the inspector is the place a cue is worked on, and a panel
            about this cue is a thing to ask for from there rather than from a
            menu three levels up. */
        opener,

        /*  THE KEY THAT FIRES THIS CUE (namespace draft §74, AQK, AQW): a
            button that takes the next key pressed, and a cross that takes the
            key away. `value` is the key, spelled as KeyChord spells one, and
            `address` the key trigger's own row - empty when the cue has none
            yet, and a key chosen then makes one. */
        keyCapture,

        /*  WHAT A SOUND TRIGGER LISTENS TO (namespace draft §168, BRF): a menu
            of the show's inputs, auxes and outputs, "nothing" first, writing
            an identifier as the other show menus do - and, while the cue has
            no sound trigger yet (`address` empty), the choice makes one, as a
            key chosen on the Key line does. */
        soundSource,

        /*  WHAT A SOUND TRIGGER HEARS NOW (namespace draft §168): a level bar
            with its two levels marked on it - a solid tick where it presses, a
            hollow one where it is ready again - each dragged to set its level.
            `value` is the meter's dB; the marks are the rows `startLevel` and
            `resetLevel` beside it under the same trigger's address. */
        levelMeter
    };

    struct Field
    {
        std::string address;        ///< the full address `node.set` would be given
        std::string name;           ///< the attribute, as the tree spells it

        /*  WHAT ELSE A CHOICE WRITES: an OSC cue's target menu moves every
            further message to the device it moves the cue to (namespace draft
            45, YV - one device per cue), each message's address rewritten as
            the cue's is, in the same `node.setMany`. NAMED HERE, MADE WHEN
            CHOSEN (namespace draft §88): the base address of the cue whose
            messages move, and `alongsideOf` makes the writes for a choice. A
            cue of 5,300 messages had a map of every rewritten address for every
            device made and copied with this line twenty-five times a second.
            Empty for every other line, and for a cue with no further message. */
        std::string alongsideCue;

        /*  What to call it on screen, when its own name is not what somebody
            reading it would call it (author: "Play could read 'Items to play'
            to make it more obvious what it does"). Falls back to `name`, so a
            row nobody has renamed still appears with the name the tree gives
            it rather than vanishing. */
        std::string label;

        Control control = Control::text;
        std::string value;          ///< as text, through the same formatter every cell uses
        std::string description;    ///< one sentence from the parameter table
        std::string unit;           ///< Hz, dB, samples, s - empty when it is not a quantity
        std::string typeTags;

        bool writable = false;
        bool boolean = false;       ///< a `T` row: a switch rather than a box

        /** A closed set of legal values, when the row declares one: a choice, not typing. */
        std::vector<std::string> options;

        /*  The same idea for a set the SHOW declares rather than the table:
            what is stored first, what is read second. Used by `busRef`, and by
            whatever else comes to point at an object by identifier. */
        std::vector<std::pair<std::string, std::string>> choices;

        /*  A PATH MENU THAT ALSO TAKES TYPING (model::PathStep::typable): what
            is typed is written as `typedBefore` + "/" + it + `typedAfter`. */
        bool typable = false;
        std::string typedBefore, typedAfter;

        /*  WHETHER THIS ROW MEANS ANYTHING FOR THIS CUE, as opposed to being
            legal for its kind. A fold is a statement about a two-channel file
            and says nothing about a mono one, so it is drawn greyed rather
            than hidden: hiding it would leave a designer hunting for a control
            they have seen before, and greying says "not this cue" where an
            absence says "not this program". */
        bool applies = true;

        bool hasMinimum = false, hasMaximum = false;
        double minimum = 0.0, maximum = 0.0;

        /*  SEVERAL CUES AT ONCE (author, 2026-09-18: "multiple selection and
            batch editing of parameters"). `addresses` is every picked cue's
            own address for this row, and a commit writes each one - N
            `node.set`s, which is what the page does too and what §4.11 makes
            a batch edit: N decisions, not one command that means "all of
            them". Empty for one cue, whose `address` is the whole story.
            `mixed` says the cues do not agree, and `value` is then empty. */
        std::vector<std::string> addresses;
        bool mixed = false;

        /*  WHAT AN EMPTY BOX STANDS FOR, shown greyed in it: Doh!'s rollback
            (2026-10-03, the author: "the previous message is in the field and
            can be edited too") - its device's general command, else the
            previous command. Only what somebody types is written; leaving it
            as shown writes nothing. Empty for every other row. */
        std::string placeholder;
    };

    struct Block
    {
        std::string heading;
        std::vector<Field> fields;

        /*  A DRAWER THAT STARTS SHUT (namespace draft §136): what only some cues
            are ever asked, one click away rather than in the way. A hand that
            opens it keeps it open, as any drawer. */
        bool shut = false;
    };

    struct Inspection
    {
        std::string cueId;
        std::string cueName;
        std::string kind;

        /** What somebody decided, in the order they would fill it in. */
        std::vector<Block> blocks;

        /** What the engine says back, behind the fold. */
        std::vector<Field> details;

        /*  THE PANELS THIS CUE HAS AT THE FOOT, as `openersFor` offers them -
            drawn as a bar at the head of the inspector rather than as rows
            (author, 2026-09-30). Over several cues, the panels that act on
            all of them at once (`openersForMany`, namespace draft §30.11). */
        std::vector<Field> panels;

        /*  THE CUE A PANEL OPENED FROM HERE OPENS ON: this cue, or over
            several the anchor - the cue clicked last on purpose - whose
            values the panel draws, the others' around them. */
        std::string panelCue;

        /** How many cues this is about: 0, 1, or several. */
        std::size_t count = 0;

        bool empty() const noexcept { return blocks.empty() && details.empty(); }
    };

    /*  WHICH PANELS THIS KIND OF CUE HAS, in the order they are offered.

        ONLY WHAT IS BUILT IS LISTED. The author named four - the waveform, the
        send levels, the EQ and the group timeline - and three of them have no
        editor yet; a button that opened nothing would be worse than the menu
        it replaces, because a dead control teaches somebody the feature is
        broken rather than absent. Each is added here on the day its editor
        lands, and that one line is the whole of the change. */
    /*  A FADE'S follow what it is aimed at (namespace draft §94): `aim` is
        `fadeAimKind`'s word - its target's EQ and chain for a sound or an aux,
        its picture for a video cue. */
    /*  A SOUND has no source of its own: `source` is then `multichannel` for
        one with a Channels panel (namespace draft 156), or `pad` for one that
        plays a live take, which has its Take where the others have their
        Waveform (namespace draft 181). */
    std::vector<Field> openersFor (const std::string& kind, const std::string& cueId,
                                   const std::string& source = {}, const std::string& aim = {});

    /*  AND OVER SEVERAL CUES (namespace draft §30.11): the panels that edit
        every picked cue they serve at once - the EQ and the sends, for media
        and mic cues - opening on `anchor`. `kinds` is each picked cue's kind.
        The rest are one cue's - a waveform, a chain, a take, a timeline - and
        are not offered over several: a button that opened one cue's panel from
        a selection of six would edit one where the hand meant six. Each label
        says how many it acts on: "on all 6 cues at once", or "on 6 of the 8
        cues picked" and which. Empty when none of the picked cues has either
        panel. */
    std::vector<Field> openersForMany (const std::vector<std::string>& kinds, const std::string& anchor);

    /*  A MOVIE AND THE SOUND LOCKED TO IT, as one (namespace draft §47, AAD):
        the author, 2026-10-09, "linked audio tracks should also enable to edit
        the video track so it doesn't require the user to switch back and
        forth". The movie's blocks as `inspect` sorts them, then a drawer "the
        sound" with the sound's name and what it does - less its start offset,
        speed and mode, which follow the movie's (37.5) - and the panels of
        both, each opening on its own cue (`Field::address`). `picked` is the
        line the hand picked, which the inspection is about. */
    Inspection inspectDual (const tree::TreeSnapshot& snapshot, const std::string& movie,
                            const std::string& sound, const std::string& picked);

    /** Everything published under one cue, sorted into blocks. Empty for no cue. */
    Inspection inspect (const tree::TreeSnapshot& snapshot, const std::string& cueId);

    /*  ONE TRIGGER'S ROWS (PRD §3.7), published under `/godot/trigger/<id>/`:
        one block, "trigger", its kind and whether it is on first, then each
        kind's own rows - a sound's (namespace draft §168) before the others -
        every kind's but its own greyed, never hidden. A sound's source is a
        menu of what it can listen to. `cueId` is the trigger's; what the
        engine reports - its cue, its meter - behind the fold. */
    Inspection inspectTrigger (const tree::TreeSnapshot& snapshot, const std::string& triggerId);

    /*  WHAT A SOUND TRIGGER MAY LISTEN TO (namespace draft §168, BRF), as a
        menu's identifiers and words: "nothing" first, then every named input,
        aux and output - an effect's key's sources (§141, `keySources`),
        without the cue itself, which a sound never hears. `current`, when it
        names what the show has not got, is kept as an item saying so. */
    std::vector<std::pair<std::string, std::string>> soundSourceChoices (const tree::TreeSnapshot& snapshot,
                                                                          const std::string& current);

    /*  WHAT A CHOICE ON AN OSC CUE'S TARGET WRITES BESIDE THE CUE'S OWN ADDRESS
        (namespace draft §88): each further message's address, rewritten for the
        device the choice moves the cue to. Nothing for a line that moves no
        message, or a choice no device answers to. */
    std::vector<std::pair<std::string, std::string>> alongsideOf (const tree::TreeSnapshot& snapshot,
                                                                  const Field& target, const std::string& choice);

    /*  DOH!'S PREVIOUS COMMAND, as the engine's `cue::previousCommandOf`
        reads it from the document and from this side of the door: the
        nearest OSC (`kind` "osc") or MIDI cue before `cueId` in its list, in
        play order - a group's header, its members, its footer - routed to
        `deviceId`, spelled as the rollback field is typed; or empty. */
    std::string previousCommand (const tree::TreeSnapshot& snapshot, const std::string& kind,
                                 const std::string& deviceId, const std::string& cueId);

    /*  WHETHER A CLICK ON THIS FIELD PUTS IT ON THE MASTER DIAL (author,
        2026-09-26): a number somebody decides and may write, one value, not a
        switch or a menu - the rows `surface.dial` takes. A field over several
        cues gives the dial its first cue's row. */
    bool mayDial (const Field& field);

    /*  THE WHEEL OVER A NUMBER (namespace draft §74, AQP; the author,
        2026-10-16: "Mouse wheel can also be used for hover-dial
        adjustments"): a number the master dial could take, turned `steps`
        notches by the dial's own law - the row's type, unit and range - from
        `from`, and answered as the text a box would commit. `fine`, Shift
        held, moves a tenth of what a notch moves; a whole number moves by one
        either way. Empty when the field is not one the wheel turns, or when
        the notches move nothing - an end already reached. */
    std::optional<std::string> wheelTurned (const Field& field, double from, int steps, bool fine);

    /*  WHOLE NOTCHES OUT OF A WHEEL'S MOVEMENT. A mouse's notch is about a
        quarter in JUCE's units and a touchpad sends a trickle of small ones,
        so what is left of a notch is carried, in `carried`, to the next. */
    int wheelNotches (float deltaY, float& carried);

    /*  WHAT THE MASTER DIAL IS ON, in words: "Kick: level -6 dB", "Kick to
        Reverb: level -12 dB" for a send. Empty while it is free. The row's
        name is the one the inspector gives it. */
    std::string dialLine (const tree::TreeSnapshot& snapshot);

    /*  WHAT SEVERAL CUES HAVE IN COMMON: the writable rows every one of them
        has, by name, with the value they agree on or `mixed`; the reported
        rows are left out, since a run position is one cue's. One cue is
        `inspect`; none is empty. The blocks are ordered by the first cue's
        kind, and the heading says how many and which kinds. `anchor` is the
        cue the panels open on, the first cue when it is not one of them. */
    Inspection inspectMany (const tree::TreeSnapshot& snapshot, const std::vector<std::string>& cueIds,
                            const std::string& anchor = {});
}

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
    What each gesture of the desktop client sends - the Event, whole.

    PRD §4.11: every gesture-reachable action exists as a named command. The
    page keeps that as gestures/commands.json, a table it reads at start; the
    desktop keeps it here for now, as functions returning the Event a gesture
    submits, so that a test can assert what a click sends with no engine and
    no window (§14.16's "client-side test with no engine"). M5 grows this into
    the one table both clients read - and until then every name here is one
    `wfg commands` lists, which ClientTests pins.

    Every Event carries origin::window, which is what a log reader needs to
    tell a click from a datagram - and what makes §14.16's first rule
    checkable rather than trusted: a change that reached the show any other
    way would write no record, and `wfg replay` of that session would not
    reproduce it.

    THE LOCK IS A NODE, NOT A COMMAND (§14.7), so `lock` is a `node.set` like
    any other write rather than a verb of its own. The page does the same, and
    for the same reason: a `document.lock` would be a second way to say what
    `node.set /godot/document/locked` already says.
*/

#include <wfg/engine/command/Event.h>
#include <wfg/engine/process/PatchText.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::gesture
{
    /** GO: the button, and Space. */
    Event go();

    /*  THE FIRST TWO LEVELS OF STOP (PRD §4.4). Esc, or the PANIC button:
        every run comes down gracefully and the footers run. Esc again within
        the double-press window (model/Panic.h), or PANIC again: everything is
        dropped and no footer runs. The timing is the client's to read - a key
        pressed twice is a fact about a hand - and each press is still one
        named command, so the log says which level was reached and when. */
    Event stopAll();
    Event killAll();

    /*  DOH! (PRD §3.32, 2026-10-01): the third level, recovery - the last
        GO taken back, inside the show's window. Its own button, beside PANIC,
        and its own key; one named command, as §4.11 asks, and never Undo. */
    Event doh();

    /*  PAUSE AND PLAY (PRD §3.34; the author, 2026-10-25): everything Go.dot
        runs held where it stands, and let go. Two commands, not a toggle: the
        button and F8 send what the button's word says, so a press made on a
        reading a pass behind cannot undo itself. */
    Event pause();
    Event play();

    /*  SHIFT+F (namespace draft §63, ALM, ALO): the cue the last GO fired,
        flagged to look at afterwards - one named command, since which cue that
        was is the engine's to know. F on the picked cues is a `setNodes` of
        their `flagged` rows (model/Flags.h). */
    Event flagLastGo();

    /*  THIS MACHINE'S DEVICES LOOKED FOR AGAIN (namespace draft §64), sent
        as a MIDI or serial menu of Show settings opens: the MIDI devices
        listed again and ports with none tried again; the serial ports at once
        rather than at the next five-second look. */
    Event midiRescan();
    Event serialRescan();

    /*  Windows' MIDI service restarted, from the MIDI tab's button, which is
        there only while the service is stuck (engine/midi/MidiService.h). */
    Event midiRestartService();

    /*  Where GO would act next, and where it would act before: the cue
        list's arrows. Not a selection - this list has none yet - but the
        pointer itself, which is what the page's arrows move too. */
    Event standbyNext();
    Event standbyPrevious();

    /*  PARK: put the pointer on this cue. The arrows cannot reach a list whose
        standby is clear - `standby.next` stays put "from nowhere", which is
        the engine's own wording and its own decision - so without this a show
        that opens with no standby has no keyboard route into it at all. The
        page answers that with a click on a row and so does this. */
    Event park (const std::string& cueId);

    /*  THE LIST'S PERSISTENT SECTION PUT BACK NOW, standby where it is
        (`persistent.assert`, namespace draft §143). */
    Event assertPersistent (const std::string& listId);

    /*  A RADIO MIC OFF THE WATCH LIST (namespace draft §161, BOR): `watch.stop`
        on its radio cue - its tile's ×. Nothing is sent to the receiver. */
    Event stopWatching (const std::string& cueId);

    /*  A RECEIVER'S OUTPUT UNMUTED (namespace draft §161; the author, 2026-12-02:
        "The short cut to unmute Rx would be good"): `node.set` on the mute the
        receiver publishes (`/godot/watch/.../rxMuteAddress`), to false as a
        bool - a device's on/off node takes no word for it. */
    Event unmuteReceiver (const std::string& address);

    /** Undo and redo: the buttons, and ctrl/⌘-Z and ctrl/⌘-shift-Z. */
    Event undo();
    Event redo();

    /** Writes the show into its bundle: the menu, and ctrl/⌘-S. */
    Event save();

    /*  Writes a COPY of the show into another folder - manifest, show, state
        and namespaces - and keeps working on this one: the menu's Save as, and
        ctrl/⌘-shift-S. The engine's `document.saveAs`. `withMedia` carries the
        sounds the copy would not find where it lands (namespace draft §32). */
    Event saveAs (const std::string& folder, bool withMedia = false);

    /** Reloads the show from disk, throwing away everything since the last save. Asks first. */
    Event revert();

    /** Answers the recovery offer: adopt that work, or delete it for good. */
    Event recover();
    Event discardRecovery();

    /** Show mode, written as the node it is. */
    Event setLocked (bool locked);

    /*  Makes a cue. The identifier is NOT supplied: `cue.create` takes one as
        an optional last argument and that argument is for replay - the engine
        draws it, the log records the call with it, and a replay supplies it
        rather than drawing again. There is one entropy consumer in this
        project and a window is not going to be the second, so a create is
        followed by finding what it made (model/Media.h). */
    Event createCue (const std::string& parent, int index,
                     const std::string& kind, const std::string& name);

    /*  AND BORN WITH ITS SETTINGS (2026-09-27): what a line of a new-cue
        list chose - a timeline group, a stop aimed at a cue - as `attribute
        value` pairs after an EMPTY identifier, which the engine fills with the
        one it draws. One record, one Undo. With no settings it is the plain
        create above, so a log line is the same as it always was. */
    Event createCue (const std::string& parent, int index,
                     const std::string& kind, const std::string& name,
                     const std::vector<std::pair<std::string, std::string>>& settings);

    /*  A NEW GROUP AROUND THE PICKED CUES, born with its settings: the engine
        puts it where the first of them stood, in their common container, and
        moves them in in show order - one step (ShowDocument::groupSelection). */
    Event wrapGroup (const std::vector<std::string>& cueIds,
                     const std::vector<std::pair<std::string, std::string>>& settings);

    /*  Moves a cue or a group: a row dragged in the cue list (model/Reorder.h).
        `index` is a member position in `parent`, or -1 for the end. */
    Event moveObject (const std::string& id, const std::string& parent, int index);

    /*  SEVERAL CUES DRAGGED TOGETHER (the author, 2026-10-24; namespace draft
        §111): `object.moveMany`, one step to undo, landing together in the
        order given; one cue is `moveObject`. `index` as `moveObject`'s. */
    Event moveObjects (const std::vector<std::string>& ids, const std::string& parent, int index);

    /*  A CLIP DROPPED ON THE MIDDLE OF ANOTHER CLIP OF ITS BANK, or of a pool
        (namespace draft §168; the author, 2026-12-15: "Pool them"):
        `cue.pool <cueId> <onto>`, one step to undo. Onto a clip, a new pool
        in its place; onto a pool, into it. The engine names a new pool. */
    Event poolCue (const std::string& cueId, const std::string& onto);

    /*  FIRES ONE NAMED CUE, without touching standby - which is what a button
        on a surface does, and what the waveform panel's play button does when
        somebody wants to HEAR the region they are placing (author, 2026-09-21:
        *"we need to play/pause the clip for testing"*).

        IT IS THE REAL CUE AND NOT A PREVIEW. It plays through its own routing
        at its own level, its run appears in the running pane like any other,
        and PANIC stops it - which is the honest arrangement: an audition that
        went somewhere the show does not would be teaching somebody the wrong
        thing about what they are about to hear. */
    Event fireCue (const std::string& cueId);

    /*  A KEY TRIGGER'S KEY, DOWN AND UP (namespace draft §74, AQU, AQW): the
        trigger fires its cue, and its let-go stops a hold member it pressed.
        And a key trigger made with its key, in one step - the panel's "Press a
        key" on a cue that has none yet. */
    Event fireTrigger (const std::string& triggerId);
    Event releaseTrigger (const std::string& triggerId);
    Event createKeyTrigger (const std::string& cueId, const std::string& key);

    /*  A SOUND TRIGGER MADE WITH WHAT IT LISTENS TO, in one step (namespace
        draft §168): the inspector's Sound drawer, a source chosen on a cue
        that has none yet. Its two levels are the table's until changed. */
    Event createSoundTrigger (const std::string& cueId, const std::string& source);

    /*  A BINDING (namespace draft §74, BD.11): of the show when `cueId` is
        empty, of that cue otherwise, moving `target` - a number's address, or
        on a binding of a cue one of its rows by name. */
    Event createBinding (const std::string& cueId, const std::string& target);

    /*  LEARN (ARD): the next control that moves becomes this binding's.
        Empty stops listening. */
    Event learnBinding (const std::string& bindingId);

    /*  A NEW LIST, a cue list or a cart (namespace draft §74, AQR): the tabs'
        +, born a cart in the one step when it is one. And GO's focus moved to
        a show list - its tab pressed. */
    Event createList (const std::string& name, bool cart);
    Event focusList (const std::string& listId);

    /*  Makes a range on a media cue: a named region of its file, and one entry
        in the playlist the cue plays instead of the whole thing (§3.24). As
        `createCue`, the identifier is the engine's to draw and the log's to
        record - a window is not the second consumer of entropy in this
        project - so the panel finds what it made on the next pass. */
    /*  `toEnd` says the range runs to the end of what the cue plays (namespace
        draft §99), `out` being that length as the window knows it. */
    Event createRange (const std::string& cueId, double in, double out, bool toEnd = false);

    /*  THE WHOLE OF WHAT A CUE PLAYS, LOOPING (namespace draft §175): a range
        to the end, born with its passes - nought for ever - in one record: the
        cue list's Loop for ever and Repeats on a sound with no range. */
    Event createLoopedRange (const std::string& cueId, double in, double out, int loops);

    /*  A PAD'S SLICE, on a pad that had no range (namespace draft 181): in and
        out in its take, `toEnd` for one that runs to the take's end, and the
        passes it is born with - nought for ever - in one record. */
    Event createSlice (const std::string& cueId, double in, double out, bool toEnd, int loops);

    /*  Gives a media cue a send into one mix channel, born at `level` when one
        is given - the level a hand raising a silent fader asked for, so the
        voice never passes through the row's default of nought on its way
        there (2026-09-25). Later moves are ordinary `node.set`s. */
    Event createSend (const std::string& cueId, const std::string& busId,
                      std::optional<double> level = std::nullopt);

    /*  PHASE 9a, PR 9a.9: an insert on a media cue - one entry of the show's
        set switched in, made by the first switch on the FX panel; an entry
        declared in the set from the machine's known list, with the four words
        a replay needs; and a fresh child for an entry that failed. */
    Event createFx (const std::string& cueId, const std::string& pluginId);

    /*  AN INSERT TAKEN OFF ITS CUE (namespace draft 133): `fx.remove`, from
        the Remove button of a plugin's box in the cue's chain. */
    Event removeFx (const std::string& fxId);

    /*  An insert put earlier or later in its cue's own chain (namespace draft
        133, stage 4): `fx.move`, from the arrows on a plugin's box. */
    Event moveFx (const std::string& fxId, int position);

    /*  A plugin's whole state kept with a cue (author, 2026-09-25): the file
        its editing helper wrote under the bundle's plugins/, and every
        parameter's value, in one step. */
    Event captureFx (const std::string& fxId, const std::string& stateFile, const std::string& values);
    Event createPlugin (const std::string& name, const std::string& identifier,
                        const std::string& format, const std::string& path);
    Event restartPlugin (const std::string& pluginId);

    /*  THE APP'S PLUGIN SCAN (2026-09-26): `plugin.scan` - every format for
        an empty word, or vst3 / au / lv2, and a folder to search too -
        `plugin.scanRetry` for one skipped file, and `plugin.load`, which
        rebuilds the audio graph with the set as it stands (Load now). */
    Event scanPlugins (const std::string& formatWord = {}, const std::string& folder = {});
    Event retryScan (const std::string& file);
    Event loadPlugins();

    /*  THE LIVE RACK (Phase 9b, namespace draft §18.3): `channel.create`, a
        channel of a class - mono, monoToStereo or stereo - and
        `channel.plugin`, a known plugin at the end of a channel's chain with
        the four words a replay needs. A chain is reordered with `object.move`
        into its channel, and emptied with `object.delete`, as anything is. */
    Event createRackChannel (const std::string& channelClass);

    /*  And one named, under an identifier the client drew, so the cue made
        next can name it (§143: the mic cue menu's "a new rack channel"). */
    Event createRackChannel (const std::string& channelClass, const std::string& id, const std::string& name);

    /*  AN IDENTIFIER FOR SOMETHING A WINDOW MAKES AND NAMES IN ONE GO, in the
        engine's form - eight characters of Crockford base32 - from the system's
        randomness, its first a letter other than E so Pure Data never reads it
        as a number. A clash with one the show holds is refused by the engine,
        never written over. */
    std::string drawnIdentifier();

    /*  AN AUX (namespace draft §93): a shared rack channel the cues send into,
        made in one step. */
    Event createAux (const std::string& channelClass);
    Event createChannelPlugin (const std::string& channelId, const std::string& name,
                               const std::string& identifier, const std::string& format,
                               const std::string& path);

    /*  FROM A CUE'S FX PANEL (namespace draft 105): `cue.plugin`, a known
        plugin added where the cue's chain lives and switched in on it. */
    Event createCuePlugin (const std::string& cueId, const std::string& name,
                           const std::string& identifier, const std::string& format,
                           const std::string& path);

    /** `eq.reset`: a media cue's EQ back to flat, one transaction (Phase 9a). */
    Event eqReset (const std::string& cueId);

    /** `dyn.reset`: a sound's own dynamics back to rest, its key kept, one transaction (§141). */
    Event dynReset (const std::string& cueId);

    /*  `take.<verb> <channel>`: a press on a sampling channel's take from the
        take panel (Phase 9c) - record, loop, overdub, undo or clear, the same
        five the D700's Rec and a transport cue press. */
    Event takePress (const std::string& verb, const std::string& channelId);

    /*  `take.keep <channel> <asCue> <after>`: the take made a file in the
        show's media, and with `asCue` a media cue after `afterCue` that loops
        it (Phase 9c, §19.8). */
    Event takeKeep (const std::string& channelId, bool asCue, const std::string& afterCue);

    /*  `take.pad <channel> <after>`: a media cue after `afterCue` that plays the
        live take between the loop's points (namespace draft §105, AZR). */
    Event takePad (const std::string& channelId, const std::string& afterCue);

    /*  RECORDING A CUE'S LANES FROM THE FADERS (namespace draft §34):
        `lane.arm` - the faders flip to the cue, empty flips them back;
        `lane.rec` - a panel strip's REC arms or disarms its lane; `lane.free`;
        `lane.record` from the playhead's second; `lane.stop`, the hand's end
        of a pass. */
    Event laneArm (const std::string& cueId);
    Event laneRec (const std::string& laneKey, bool on);
    Event laneFree();
    Event laneRecord (double fromSeconds);
    Event laneStop();

    /*  `lane.show <lane>`: the lane whose curve the waveform draws, said so a
        flipped surface's SELECT lights follow the window's own picker
        (namespace draft 169, BSS). */
    Event laneShow (const std::string& laneKey);

    /*  `lane.write <cue> <mix> <lane> ""`: the first curve drawn on a mix or
        aux the cue does not send to yet, which makes the send at nought and
        writes its lane in one step of undo (§178). */
    Event laneWrite (const std::string& cueId, const std::string& busId, const std::string& lane);

    /*  `surface.aim`: the cue a surface's rotaries edit on their EQ and Send
        pages (author, 2026-09-25) - a click on a running cue's name. Empty
        lets go. */
    Event aimSurfaces (const std::string& cueId);

    /*  `surface.page`: the page the window's foot panel opened on, put on
        every surface's rotaries (namespace draft 170, BSW). */
    Event surfacePage (const std::string& word);

    /*  `surface.dial`: the number a click or a touch put on the surfaces'
        master dial (author, 2026-09-26), by its address. Empty frees it. */
    Event dial (const std::string& address);

    /*  What a locked show rode live, kept in the show as one undo step, or
        let go of (2026-09-25): the two buttons of the window's bar. */
    Event keepLive();
    Event dropLive();

    /*  Cuts one of a media cue's ranges in two where the playhead is. One
        command rather than a create, a shortening and a reorder, so it is one
        undo step and one record - see `ShowDocument::splitRange`. */
    Event splitRange (const std::string& cueId, double at);

    /*  THE WAVEFORM'S MENUS (namespace draft §81). `range.split` given the
        length of what the cue plays, so a cue with no ranges is cut into two
        slices ("Add new slice"); `range.span` for "Set to start", "Set to end"
        and "Set start and end", a negative second leaving that side;
        `range.slices` for "Make new slices"; `marker.create` for "Add marker". */
    Event splitWhole (const std::string& cueId, double at, double length);
    Event spanRanges (const std::string& cueId, double start, double end);
    Event sliceSpan (const std::string& cueId, double from, double to, int count, double length);
    Event createMarker (const std::string& cueId, double at, const std::string& name);

    /*  A SOUND'S EDIT (namespace draft §55.3, 55.11): the sections cut, joined,
        trimmed, moved, removed and cleared, and the edit frozen and unfrozen;
        the handles' edge, fade and curve; a selection split or deleted. A
        trim is `setNode` on the section's row. */
    Event sectionSplit (const std::string& cueId, double at);
    Event sectionJoin (const std::string& sectionId);
    Event sectionTrim (const std::string& sectionId, double in, double out);
    Event sectionMove (const std::string& sectionId, int index);
    Event sectionRemove (const std::string& sectionId, bool leaveGap = false);
    Event sectionEdge (const std::string& sectionId, bool inSide, double seconds);
    Event sectionPlace (const std::string& sectionId, double seconds);

    /** `section.slide`: a section moved by seconds, everything after it with it, beneath the one before (§82). */
    Event sectionSlide (const std::string& sectionId, double seconds);
    Event sectionFade (const std::string& sectionId, bool inSide, double seconds, bool alone);
    Event sectionCurve (const std::string& sectionId, bool inSide, double curve, bool alone);
    Event sectionSplitSpan (const std::string& cueId, double from, double to);
    Event sectionDeleteSpan (const std::string& cueId, double from, double to, bool ripple);
    Event sectionClear (const std::string& cueId);
    Event freezeEdit (const std::string& cueId);
    Event unfreezeEdit (const std::string& cueId);

    /*  THE SHOW'S FONTS (namespace draft §62, ALA): an installed family carried,
        a file added, a family taken out; `restricted` once the operator has said
        yes to a licence that restricts carrying it (ALB). */
    Event carryFont (const std::string& family, bool restricted, bool replace = false);
    Event addFontFile (const std::string& path, bool restricted, bool replace = false);
    Event removeFont (const std::string& family);

    /** Deletes a cue or a group: ctrl/⌘-Backspace on the picked one. Undo brings it back with its ids. */
    Event deleteObject (const std::string& id);

    /*  Gives a group its header or its footer, so a cue can be moved into it:
        the engine answers with the one that exists, so asking twice is safe. */
    Event groupRole (const std::string& group, const std::string& role);

    /*  Gives a list its persistent section, so a cue can be moved into it
        (namespace draft §30, S5): the same answer-with-the-one-it-has as
        `groupRole`, one level up. */
    Event listPersistent (const std::string& list);

    /*  COPY AND PASTE. Copy asks the engine for a fragment of these cues,
        which the tree then publishes and the window carries to the
        operating system's clipboard; paste hands a fragment back, to land in
        `parent` at member position `index`. The engine draws the new names
        and records them, so a replay draws none (§14.16). */
    Event copyCues (const std::vector<std::string>& ids);
    Event pasteCues (const std::string& parent, int index, const std::string& fragment);

    /*  PART OF A CUE (namespace draft §38): `cue.copyPart` of one cue's EQ,
        sends, effects or time and loops, and `cue.pastePart` of a part
        fragment onto every cue named - one record, one step, the part
        replaced whole on each (WO). */
    Event copyPart (const std::string& part, const std::string& cueId);
    Event pastePart (const std::string& fragment, const std::vector<std::string>& cueIds,
                     const std::vector<double>& lengths = {});

    /*  CUE TEMPLATES (namespace draft §38): a cue's settings kept under a
        name, taken again from a cue into one already there, stamped onto cues,
        and a cue born from one - `cue.createFrom`, with the settings it is
        born with as pairs that win over the template's. */
    Event createCueTemplate (const std::string& name, const std::string& cueId);
    Event saveCueTemplate (const std::string& templateId, const std::string& cueId);
    Event applyCueTemplate (const std::string& templateId, const std::vector<std::string>& cueIds);
    Event createCueFrom (const std::string& parent, int index, const std::string& templateId,
                         const std::string& name,
                         const std::vector<std::pair<std::string, std::string>>& bornWith = {});

    /*  ONE FIELD, COMMITTED. The address is the NODE's own, never one this
        client assembled: a generic inspector writes back to what it read,
        which is the whole reason it needs no table of field names. */
    Event setNode (const std::string& address, const std::string& text);

    /*  SEVERAL FIELDS, ONE GESTURE (namespace draft §30.11, the author's RA:
        "one gesture is one undo"): a fader dragged over six picked cues, a
        field typed over a selection, a strip's Role that also names its DCA.
        `node.setMany` with the pairs in order - one record, one step, all or
        none. One pair is `setNode`'s Event, the same write it always was. */
    Event setNodes (const std::vector<std::pair<std::string, std::string>>& writes);

    /** The same text to every one of `addresses`: a field typed over a selection. */
    Event setAll (const std::vector<std::string>& addresses, const std::string& text);

    /*  Stops one run and everything under it. The running pane's cross, and
        only the cross: a cue stopped by a click that landed anywhere on a row
        is a cue nobody meant to stop. */
    Event kill (const std::string& runId);

    /*  A scrub settling on a second of a run's material: the head dragged
        along a running cue's strip, or along a running scene's row. One per
        position the hand settles on, and one when it lets go. */
    Event seek (const std::string& runId, double seconds);

    /*  Load to time (§3.13): where the operator is pointing - a cue and how
        far into it, -1 for before it fired - and the jump that makes the aim
        true. The aim is asked on every change, since asking is free and the
        answer is what the panel shows; the load is the one button. */
    Event aim (const std::string& listId, const std::string& cueId, double offset);
    Event loadToTime (const std::string& listId);

    /** The live recorder: keep every cue start from now, and write them into a take. */
    Event recordStart();
    Event recordStop();

    /*  THE OUTPUT LAYOUT (PRD §3.9b, §6.2). Four commands rather than writes,
        because `Bus/@firstChannel` is the running sum of the widths before it
        and the engine keeps it so: `document/OutputLayout.h` says why, and
        what each of these does to the interface patch.

        `kind` is "direct" or "mix"; `width` is 1 for mono and 2 for stereo;
        `index` is a position in the output list, -1 for the end, and
        `moveBus`'s is a position in the list AS IT STANDS - the same
        convention `moveObject` uses, so one drag rule serves both lists. */
    /*  `media.mixdown` (namespace draft 156): a multichannel cue's grid filled
        from a layout's preset, to one channel or two, in one step. */
    Event presetMixdown (const std::string& cueId, const std::string& layout, int width);

    Event createBus (const std::string& kind, int width, int index);
    Event deleteBus (const std::string& busId);
    Event moveBus (const std::string& busId, int index);
    Event setBusWidth (const std::string& busId, int width);

    /*  THE NAMED INPUTS (Phase 9b): the buses' gestures for the other side of
        the interface, with the same index convention. */
    Event createInput (int width, int index);
    Event deleteInput (const std::string& inputId);
    Event moveInput (const std::string& inputId, int index);

    /*  The input patch's flag, the output patch's twin: true at the first hand
        edit, false when the 1:1 button hands the inputs back to the list. */
    Event setInputPatchSettled (bool settled);

    /*  A DEVICE THIS SHOW TALKS TO, declared at a prefix.

        WITH NO NAMESPACE FILE, which is what makes it an opaque device: the
        window has no way to write one and a desk almost never has one (PRD
        §3.22). The engine's command still takes the argument, because a
        described device is made by hand in the file and the command has to be
        able to say so - and because a replayed session holds the three-argument
        form. Everything else about the device is written afterwards, with
        `setNode`, like every other row a person edits.

        The identifier comes back on the applied record, which is what the
        window reads to know which row to put a name into. */
    Event createDevice (const std::string& prefix);
    /*  A device from an installed preset (namespace draft §57, AFO), by its
        slug; and a device moved to the newer version of its preset. */
    Event createDeviceFromPreset (const std::string& slug);
    Event refreshPreset (const std::string& deviceId);

    /*  YOUR PRESETS (namespace draft §76): a device's description saved as
        one, under a name; your folder read again. Neither edits the show. */
    Event savePreset (const std::string& deviceId, const std::string& slug);
    Event rescanPresets();

    /*  THE NETWORK (namespace draft §76): asked now, for FOUND; and a device
        made from the OSCQuery description at an address, found or typed. */
    Event browseNetwork();
    Event createDeviceAt (const std::string& host, int queryPort, const std::string& name);

    /*  A MIDI port the show declares, by the name a person reads. Which cable
        it is on this machine is said afterwards with `setNode`, because the
        two are different kinds of fact (PRD 4.10). */
    Event createPort (const std::string& name);

    /*  A SERIAL PORT the show declares (namespace draft §51, PC.10), by the
        name a person reads; its path on this machine is said afterwards. */
    Event createSerial (const std::string& name);

    /*  A CONTROL SURFACE, AND THE STRIPS ITS PROFILE IMPLIES, in one command
        (PRD §3.16): eight for the virtual panel and a Mackie unit, sixteen for
        the D700 and for pads. `profile` is one of the four words
        `profileChoices` offers; with no name only the profile is sent, and
        the surface is called what its profile is until somebody names it.
        Every identifier the engine draws - the surface's and each strip's -
        rides on the applied record, so the window finds what it made on the
        next pass, as it does after `createCue`. */
    Event createSurface (const std::string& profile, const std::string& name = {});

    /*  ONE MORE STRIP at the end of a surface: one more pad, or a strip for a
        Mackie's fader banks. Where it sits is its position and never a number
        somebody types (namespace draft §16.2). */
    Event createStrip (const std::string& surfaceId);

    /*  AN EXTENSION ADDED TO A MACKIE OR A D700 (namespace draft §172): one
        more line after its master section, its port chosen after, as a new
        surface's is, and the strips its faders need with it. */
    Event extendSurface (const std::string& surfaceId);

    /*  A DCA: a named trim the cues and groups marked with it follow (PRD
        §3.28). Which DCA it sits inside, and its short name, are written
        afterwards with `setNode`, like every other row a person edits. */
    Event createDca (const std::string& name);

    /*  PHASE 8a: a canvas, and a video output showing one (the canvas may be
        empty). Their sizes, displays and names are `setNode`s after. */
    Event createCanvas (const std::string& name);
    Event createVideoOutput (const std::string& name, const std::string& canvasId);

    /*  A VIDEO INPUT and a VIDEO INSERT (namespace draft §44, YB, YE): a
        picture another program sends, and a cue's picture to another program
        and back. Their names and senders are `setNode`s after. */
    Event createVideoInput (const std::string& name, const std::string& kind);
    Event createVideoInsert (const std::string& name, const std::string& kind,
                             const std::string& sendName = {}, const std::string& returnSender = {});

    /** A further canvas on an output, through a warp of its own (namespace draft 40, WY). */
    Event createZone (const std::string& outputId, const std::string& canvasId);

    /*  AN OSC CUE'S MESSAGES AND CURVES (namespace draft 45): one more message
        after the last, a further message made the cue's own, and a curve on
        one value of a message - under the cue for its own, under a message
        for that one. */
    Event createMessage (const std::string& cueId, const std::string& address, const std::string& value);
    Event promoteMessage (const std::string& messageId);
    Event createCurve (const std::string& parentId, int arg);

    /*  RECORDING AN OSC CUE'S CURVES (namespace draft 45, O.9): the cue armed
        - or let go of - one curve armed or not, a pass from a second of the
        cue's clock, and the pass ended. */
    Event curveArm (const std::string& cueId);
    Event curveFree();
    Event curveRec (const std::string& curveId, bool on);
    Event curveRecord (double fromSeconds);
    Event curveStop();

    /*  3Dconnexion's driver closed so the engine can read the SpaceMouse - the
        operator's to ask, always (O.11, ZF). */
    Event spaceMouseCloseDriver();

    /*  Elgato's Stream Deck app closed so the engine can drive the decks - the
        operator's to ask, always (namespace draft §95). */
    Event streamDeckCloseApp();

    /*  A hand on a cue that is not a strip (namespace draft §74, AQU): a key of
        a Stream Deck's picture on the Surfaces page, pressed and let go of as
        the deck's own key would be. */
    Event pressCue (const std::string& cueId);

    /*  A cart's pad struck (namespace draft §125, BEZ): `cue.press` at the
        velocity where the hand landed, 1 to 127. */
    Event pressCue (const std::string& cueId, int velocity);

    /*  The next Stream Deck key pressed taken as this cue's key, while the Key
        line listens; empty stops (namespace draft §104). */
    Event learnDeckKey (const std::string& cueId);
    Event releaseCue (const std::string& cueId);

    /** An output's test pattern on or off, to find which projector is which: tonight's. */
    Event identifyVideoOutput (const std::string& outputId, bool on);

    /*  An output's alignment grid on or off (`videoOutput.grid`, namespace
        draft §68, ANX): white lines in its canvas's own space, bent through the
        same mesh as the picture - to set the geometry by. Tonight's; the
        mapping window's Grid and the Video tab's. */
    Event gridVideoOutput (const std::string& outputId, bool on);

    /*  `remote.find <id>` (namespace draft §68, ANT): a tablet connected to
        this machine asked to show itself - its screen flashing, an alarm - the
        Network tab's Find beside each remote. With a password (§126, BFJ) the
        thirty seconds are said, the password coming after them. */
    Event findRemote (const std::string& remoteId, const std::string& password = {});

    /** The projectors' windows put away while the show is unlocked, or brought back: tonight's (§39). */
    Event hideProjectors (bool on);

    /*  A MOVIE CONVERTED TO HAP in the background (namespace draft 37.5,
        WF-WJ): `scope` whole or used, `format` hap, hapq, hapfast (§165) - or
        none, its sound alone - and whether its sound comes in as a cue locked to it. */
    Event convertMovie (const std::string& file, const std::string& scope, const std::string& format, bool sound);
    Event cancelConversion (const std::string& file);

    /** The analysis of files no longer in the media folder taken away, now (namespace draft §52). */
    Event cleanAnalysisCache();

    /** The files that were missing looked for again, once put in the media folder (namespace draft §100). */
    Event lookForMissingAgain();

    /*  FFmpeg downloaded into Go.dot's own folder (namespace draft 37.5, WN). */
    Event installFfmpeg();

    /*  A process cue's patch opened in plugdata or Pd, and Pd downloaded into
        Go.dot's own folder (namespace draft §51, ACN, ACO). */
    Event editPatch (const std::string& cueId);
    Event installPd();

    /*  Go.dot's help patch - how a patch hears and sends - opened in plugdata
        or Pd (the author, 2026-10-15). */
    Event patchHelp();

    /*  A SCRIPT CUE'S SOURCE OPENED IN THIS MACHINE'S EDITOR (namespace draft
        §66, AMU): edited there, never run; each save comes back. */
    Event editScript (const std::string& cueId);

    /*  ATOMS FOR A NAME A RUNNING PATCH HEARS (namespace draft §51, PC.8): a
        toggle, a slider, a bang or a number box played on the canvas. */
    Event processSend (const std::string& runId, const std::string& name, const process::Atoms& atoms);

    /*  A HAND ON A SAMPLER STRIP, AND THE HAND LIFTED (PRD §3.27): a pad of
        the virtual panel clicked, a number key held. `velocity` is 1 to 127,
        from where on the pad the click landed; below 1 the argument is left
        out, as a fader lifted from the bottom leaves it out, and the clip
        starts where its strip puts it. The origin is who owns a held clip,
        which is why a release from this window lets go only of what this
        window pressed. */
    Event pressStrip (const std::string& stripId, int velocity);
    Event releaseStrip (const std::string& stripId);

    /*  A HAND ON A FADER, AND OFF IT: the two halves of a ride, around the
        `setNode`s that move it. The address is the one the strip publishes as
        its `target` - a run's trim, a DCA's - so the touch table gates the
        panel exactly as it gates a motor fader, and a fader-start is the same
        rule from the mouse as from the hardware (§16.4). */
    Event touchNode (const std::string& address);
    Event releaseNode (const std::string& address);

    /*  THAT THE PATCH HAS STOPPED FOLLOWING THE LIST. Sent by the settings
        window before the first hand edit of the output matrix lands, and by
        its "follow the list" button with false to hand the outputs back to
        the order. The other way it becomes true is the engine's own: the
        first media run that launches with audio says so. */
    Event setPatchSettled (bool settled);

    /*  REDUNDANCY (namespace draft §58.4, RD.11): the operator's five, each the
        one command it names and sent with no argument - the engine writes the
        other machine's seat, or the fingerprint and folder, as applied - and
        the three settings of the Redundancy tab, this machine's alone. The
        timeout is a float because the command's signature says `f`; the
        engine reads it through its own shortest text, so 1.5 typed is 1.5. */
    Event takeOver();
    Event handOver();
    Event keepTheShow();
    Event realign();
    Event adoptShow();
    Event setPairRole (const std::string& role);
    Event setPairPeers (const std::string& addresses);
    Event setPairTimeout (double seconds);
}

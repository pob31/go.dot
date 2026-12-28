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

/*  THE TRANSPORT'S BUTTONS: GO, the stops, the lock, revert, what is behind ⋯,
    and every button that names its command in its own `data-cmd`. Wired when
    this module is loaded. */

import { tree } from "../plumbing/tree.js";
import { command, send } from "../plumbing/link.js";
import { gesture } from "../gestures/table.js";
import { onPress, pressedAt } from "../gestures/press.js";
import { wantsTheKeys } from "../gestures/keys.js";
import { readPair, paired, seatWords, seatSentence, buttonWords, offer, banner, peerLines } from "../model/pair.js";
import { Panic } from "../model/touch.js";
import { el } from "./common.js";
import { askSheet } from "./sheet.js";

onPress(el("go"), () => gesture("go", []));

/*  DOH! AND PANIC (namespace draft §75, ARI; the app's ANW). Doh! is `go.doh`;
    a refusal - too late, nothing to take back - comes back as every refusal
    does, in the banner. PANIC is one button and two levels: a press is
    `run.stopAll`, a second within the window `run.killAll`, and the word under
    it says which the next press is - "KILL ALL" in capitals while it would be,
    back to "stop all" when the window has passed. Its own clock, not the
    keyboard's: Esc and Esc Esc keep theirs. */
const panic = new Panic();
let panicBack = null;

function sayPanicNext() {
  const second = panic.nextIsDouble(performance.now());
  el("panic").dataset.second = second ? "yes" : "no";
  el("panic-next").textContent = second ? "KILL ALL" : "stop all";
}

//  As the finger comes down: a stop does not wait for the finger to leave.
onPress(el("panic"), (event) => {
  const which = panic.press(pressedAt(event));

  gesture(which === "run.killAll" ? "panic-kill" : "panic-stop", []);
  sayPanicNext();

  //  For as long as the next press would be that, counted from the hand's own press and not from when it was heard.
  clearTimeout(panicBack);
  panicBack = setTimeout(sayPanicNext, Math.max(0, panic.armedUntil() - performance.now()) + 10);
}, { asItComesDown: true });

onPress(el("doh"), () => gesture("doh", []));

/*  PAUSE / PLAY (PRD §3.34): two commands, not a toggle - the button sends
    what its word says, which is the engine's state as this page last read it,
    so a press made a pass behind cannot undo itself. */
function showPaused() {
  return String(tree.get("/godot/engine/paused", false)) === "true";
}

onPress(el("pause"), () => gesture(showPaused() ? "play" : "pause", []));

function renderPause() {
  const held = showPaused();
  const button = el("pause");

  if (!button) return;

  button.dataset.held = held ? "yes" : "no";
  setText(button, held ? "Play" : "Pause");
  button.title = held ? "Play: everything held goes on from where it stood (F8)"
                      : "Pause: hold everything Go.dot runs where it is, silent, until Play (F8)";
  el("paused-note").hidden = !held;

  /*  GO, DRESSED AS THE DESKTOP DRESSES IT (namespace draft §144, BIU; the
      desktop's `dressGo` and `goLine`): its yellow while the audio runs, grey
      while it does not, and why under the word - "paused", "no clock", "no
      audio" - so the grey is never the only thing saying so (§4.8). Grey is not
      disabled: GO still fires. */
  const status = String(tree.get("/godot/audio/status", ""));
  const running = status === "running";
  const go = el("go");

  go.dataset.idle = running ? "no" : "yes";
  setText(el("go-under"), held ? "paused"
                        : running ? ""
                        : status === "noClock" ? "no clock"
                        : status === "" ? "audio not said" : "no audio");
  go.title = running ? "Space: fires the standby cue"
                     : "Space: fires the standby cue. The audio is not running, so an audio cue "
                       + "will not be heard - Show settings, Audio, on the show's computer.";
}

/*  WHERE THE KEYBOARD IS, IN WORDS.

    A box with the focus keeps the arrows and the accelerators - stepping a
    number is what a number box is for - so while one has them the keys listed
    behind ⋯ would otherwise be telling an operator that ctrl-Z undoes, when
    ctrl-Z is the browser's typing-undo and the arrows are moving a pre-wait
    rather than the standby. So the row says so, and says nothing otherwise. Didi's time columns put three such boxes on every row, so
    this is now one click away at all times.

    SAID, AND NOT COLOURED (§4.8). The focus ring on a box is a pixel of hue on
    a control the pointer is already resting on; the sentence is what an
    operator reads. Space is still GO from a number box (gestures/keys.js), and
    the sentence says that too, because the one thing nobody may be made to
    wonder about is whether GO will fire.

    ON THE DOCUMENT, because focus moves between elements this module does not
    own; `focusout` runs before the next element has it, so the answer is asked
    for after the browser has settled. */
const hint = el("hint");
const HINT_KEYS = "";               // the keys themselves are behind ⋯ (BIV)
const HINT_TYPING = "typing in a box · space still GO · esc gives the keyboard back";

function sayWhereTheKeysAre() {
  if (! hint) return;

  const typing = wantsTheKeys(document.activeElement);

  hint.dataset.typing = typing ? "yes" : "no";

  const said = typing ? HINT_TYPING : HINT_KEYS;

  if (hint.textContent !== said) hint.textContent = said;
}

document.addEventListener("focusin", sayWhereTheKeysAre);
document.addEventListener("focusout", () => setTimeout(sayWhereTheKeysAre, 0));

/*  THE LOCK IS A NODE, NOT A COMMAND (namespace draft §14.7): the toggle is a
    `node.set` on /godot/document/locked like any other write, carrying the
    boolean it wants rather than a word, and the engine's answer comes back the
    way every answer does - as the reading the next poll brings. Which way to
    flip is decided from what the engine last said, not from what this button
    last did, so two pages in two hands cannot argue it into the wrong state. */
el("lock").addEventListener("click", () => {
  const now = tree.get("/godot/document/locked", null);
  const isLocked = now === true || now === "true";

  send("/godot/document/locked", [{ tag: isLocked ? "F" : "T" }]);
});

/*  REVERT ASKS FIRST AND THE DELETE DOES NOT, and that is not an inconsistency.
    PR 5.4 took the confirm off `object.delete` because undo had arrived: a
    gesture ctrl/⌘-Z takes back does not need a dialogue, and a dialogue on a
    gesture that can be taken back teaches an operator to dismiss dialogues.
    Revert is the case that argument does not reach. It reloads the show from
    disk and CLEARS THE UNDO HISTORY as part of the same command (§14.10), so
    afterwards there is nothing on the stack to press ctrl-Z on - and what goes
    is not one edit but everything since the last save, in one press, with
    nowhere left to fetch it from. Undo is the whole of why the delete stopped
    asking, and undo is exactly what revert takes away, so this is where the
    page asks. The question says what will be lost rather than asking whether
    anybody is sure, because "are you sure?" is a question nobody reads.

    Discard, in the recovery banner, is as final and does not ask twice: the
    banner it sits in is already the question, written out in full, and a
    dialogue over a paragraph somebody has just read is that question again. */
el("revert").addEventListener("click", () => {
  const show = tree.get("/godot/document/name", "") || "the show";

  /*  IN THE PAGE'S OWN SHEET (audit 2026-12-26): the browser's box stops the
      page, GO and PANIC with it, and kept a GO tapped meanwhile to fire it
      once the question was answered. */
  askSheet({
    title: "Revert " + show + " to what was last saved?",
    sub: "Everything changed since then is thrown away, and undo cannot "
       + "bring it back: reverting clears the undo history as well.",
    words: "Revert",
    tone: "kill",
    run: () => gesture("revert", []),
  });
});

for (const button of document.querySelectorAll("#transport [data-cmd], #pair [data-cmd], #recovery [data-cmd]")) {
  onPress(button, () => command(button.dataset.cmd));
}

/*  WHAT IS BEHIND ⋯ (namespace draft §144, BIV): opened by its button, shut by
    it again, by a tap anywhere else, or once one of its own buttons has been
    pressed - each of them does its work on that same click, as it would on
    the row. Not by Esc, which is PANIC's everywhere on this page (§4.4). */
const more = el("more");
const morePanel = el("more-panel");

function showMore(open) {
  morePanel.hidden = !open;
  more.setAttribute("aria-expanded", open ? "true" : "false");
}

more.addEventListener("click", () => showMore(morePanel.hidden));

morePanel.addEventListener("click", (event) => {
  if (event.target.closest && event.target.closest("button")) setTimeout(() => showMore(false), 0);
});

document.addEventListener("click", (event) => {
  if (morePanel.hidden) return;
  if (event.target === more || morePanel.contains(event.target)) return;
  showMore(false);
});

/*  THIS COMPUTER IN ITS PAIR (namespace draft §58, RD.11), drawn on every poll
    from the `pair/*` rows by model/pair.js - the desktop's model/Pair.h said
    again for a browser. Nothing on a computer with no role; on one with a role,
    always the line: what it is, and the alarm in its place when there is one.

    THE BUTTONS ARE THE SHELL'S, shown, hidden, greyed and relabelled here and
    never made here (index.html says why). A button is shown where the engine
    would take its command; the one that answers an alarm is shown greyed when
    it would not, its reason in its title - and in the sentence, so the grey is
    never the only thing that says so (§4.8). */
function setText(node, text) {
  if (node && node.textContent !== text) node.textContent = text;
}

function renderPair() {
  const bar = el("pair");

  if (!bar) return;

  const pair = readPair(tree);

  if (!paired(pair)) {
    bar.hidden = true;
    return;
  }

  const said = banner(pair);

  bar.hidden = false;
  bar.dataset.alarm = said ? (said.alarming ? "two" : "yes") : "no";

  setText(el("pair-head"), said ? said.heading : seatWords(pair));
  setText(el("pair-said"), said ? said.sentence : seatSentence(pair));

  /*  ON THE COMPUTER FOLLOWED, WHAT ITS FOLLOWER SAID OF ITSELF (RD.12): the
      alarm above already carries its bad news; the line's title says both
      verdicts, good or not known, for whoever wants to know before a changeover. */
  const told = peerLines(pair).map((line) => line.label + ": " + line.value).join("\n");
  const saidLine = el("pair-said");

  if (saidLine && saidLine.title !== told) saidLine.title = told;

  for (const button of bar.querySelectorAll("[data-cmd]")) {
    const name = button.dataset.cmd;
    const answer = offer(pair, name);
    const answersTheAlarm = !!said && said.command === name;

    button.hidden = !answer.open && !answersTheAlarm;
    button.disabled = !answer.open;
    button.title = answer.words;
    setText(button, buttonWords(pair, name));
  }
}

export { renderPair, renderPause, showPaused };

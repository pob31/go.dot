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

/*  THE INSPECTOR'S FIELDS, and the controls a pointer leaves holding the
    keyboard: what commits, what Escape takes back, and when a menu or the
    slider lets go. Wired when this module is loaded; `pointer` is shared with
    gestures/keys.js, which reads and clears it. */

import { setNode, silence } from "../plumbing/link.js";
import { tree } from "../plumbing/tree.js";
import { dbl, str } from "../plumbing/osc.js";
import { gesture } from "./table.js";
import { typedTime } from "../model/time.js";
import { numberShown, typedNumber } from "../model/number.js";
import { commitText } from "../views/values.js";
import { aimHere, aimIsLoaded } from "../views/aim.js";

document.addEventListener("input", (event) => {
  /*  The slider re-aims as it moves - asking is free and the answer is what it
      is for. */
  /*  Not while the list is loaded there (namespace draft 117): each aim then
      builds the hold again, so the slider aims when it is let go. */
  if (event.target && event.target.id === "aim-offset") { if (!aimIsLoaded()) aimHere(); return; }

  const target = event.target;

  if (target && target.dataset && (target.dataset.set || target.dataset.seek) && target.type !== "checkbox") {
    target.dataset.dirty = "yes";

    //  Typed again, it is a seek again, though to the same second.
    if (target.dataset.seek) delete target.dataset.sought;
  }
});

/*  WHAT A FIELD SAID WHEN IT WAS ENTERED, so that Escape can put it back. Taken
    on the way in rather than when the typing starts, because by the first
    `input` the first keystroke is already in the value. `refreshFields` never
    writes into the field with the focus, so what is recorded here stays what
    the field said until the focus leaves it. */
document.addEventListener("focusin", (event) => {
  const target = event.target;

  if (target && target.dataset && target.dataset.set && target.type !== "checkbox") {
    target.dataset.before = target.value;
  }
});

/*  AND A BOX IS LET GO OF WHEN THE HAND LEAVES IT.

    Typed in and put back by hand, a box fires no `change` as the focus goes:
    the field stayed marked as holding an uncommitted edit for ever, and
    `refreshFields` skips exactly those - so that one box never took another
    value from the engine again, silently, for the rest of the session. The
    mark goes here. */
document.addEventListener("focusout", (event) => {
  const target = event.target;

  if (! target || ! target.dataset || ! target.dataset.set || target.type === "checkbox") return;

  /*  WHAT WAS TYPED IN A BOX THAT A REDRAW HAS TAKEN AND GIVEN BACK IS STILL AN
      EDIT (audit 2027-01-02, C40, read by others): the page put it there, and a
      browser fires no `change` for what it did not see typed. */
  if (target.dataset.givenBack === "yes" && target.dataset.dirty === "yes" && target.dataset.abandoning !== "yes"
        && target.value !== target.dataset.before) commitField(target);

  delete target.dataset.givenBack;
  target.dataset.dirty = "";
});

/*  A MENU PICKED WITH THE MOUSE LETS GO OF THE KEYBOARD once it has been
    picked from, for the slider's reason and the transport's. A select keeps
    the focus after a click, and while it has it the arrows change its option
    - and a closed menu commits every change - so the key an operator meant
    for the standby would quietly rewrite a trigger's type. The press is what
    tells a menu picked with the mouse from one reached with Tab, and the one
    reached with Tab keeps its arrows, because that is how it is worked from
    the keyboard. The mark is dropped on any key and when the menu loses the
    focus, so a menu opened with the mouse and closed without a choice does
    not throw away a later choice made from the keyboard. */

/*  Whether the key being pressed steps the aim slider, whose `change` is
    then no release (the change listener says so). */
const pointer = {
  menu: null,                      // the menu a pointer last pressed, until it is picked from
  aimKeyStep: false,
};
const SLIDER_STEPS = new Set(["ArrowLeft", "ArrowRight", "PageUp", "PageDown", "Home", "End"]);

document.addEventListener("pointerdown", (event) => {
  const target = event.target;

  pointer.menu = target && target.closest ? target.closest("select") : null;
  pointer.aimKeyStep = false;
});

document.addEventListener("focusout", (event) => {
  if (event.target === pointer.menu) pointer.menu = null;
});

/*  A FIELD COMMITS ON `change` - blur or Enter for a box, the moment of
    choosing for a menu - and not on every keystroke. A cue named "Th" on the
    way to "Thunder" would otherwise be a write, a log record and a document
    mutation nobody asked for, five times over. */
document.addEventListener("change", (event) => {
  const target = event.target;

  /*  THE SLIDER LETS GO WHEN A POINTER LETS GO OF IT. Dragged, its `input`
      events are the aim moving under the finger and `change` is the finger
      lifting - and a slider keeps the focus after that unless it is told not
      to. Kept, the focus would go on holding two things the slider has no use
      for once nobody is touching it. The keys, first: the narrowed guard
      below no longer lets a slider take Space or the arrows from GO, and
      letting go here means the transport does not rest on that guard alone.
      And its own readout: `renderAim` never writes the engine's aim into a
      slider that has the focus - that is what stops it fighting a finger - so
      a slider left holding the focus would go on showing the offset it was
      let go at, whatever the aim became afterwards from another page or a
      surface.

      A STEP FROM THE KEYBOARD IS NOT A RELEASE, though it fires `change`
      just the same, once per key and before the next key arrives. Letting go
      there would give a slider reached with Tab one step and hand the next
      key to the page: one step per visit, of six hundred and more. So
      the keydown handler marks a key that steps the slider, and the `change`
      that key makes leaves the focus where it was. Up and Down are not among
      those keys: they stay the standby's, as §14.3 asks. */
  if (target && target.id === "aim-offset") {
    //  A settled move of a loaded list's cursor (namespace draft 117).
    if (aimIsLoaded()) aimHere();

    if (pointer.aimKeyStep) { pointer.aimKeyStep = false; return; }

    target.blur();
    return;
  }

  /*  A SEEK BOX COMMITTED (author, 2026-09-18: scrubbing). The desktop
      drags a head; the page, which has no strip to drag along, types the
      second and commits it - the same `run.seek` record either way, which is
      what keeps the desktop's gesture reachable from here (14.16, rule 3). */
  if (target && target.dataset && target.dataset.seek) {
    /*  ESCAPE NEVER WRITES, HERE EITHER (proofread 2026-12-02). This branch
        answers before the test further down, so a second typed and then
        abandoned with Esc was sent as the blur fired `change`: the cue jumped
        to a place somebody had just decided against. The box is emptied, so
        the next blur has nothing to send either. */
    if (target.dataset.abandoning === "yes") {
      target.value = "";
      return;
    }

    commitSeek(target);
    target.blur();
    return;
  }

  if (!target || !target.dataset || !target.dataset.set) return;

  /*  ESCAPE NEVER WRITES. The Escape branch below marks the field while it
      takes the focus away, and a `change` that leaving fires is not an edit
      anybody made. */
  if (target.dataset.abandoning === "yes") return;

  /*  NOR WHAT IS WRITTEN ALREADY: a box whose value went ahead of a GO on
      Space (gestures/keys.js) is told of it again as the focus leaves. */
  if (target.type !== "checkbox" && target.dataset.dirty !== "yes" && target.value === target.dataset.before) return;

  commitField(target);

  if (target === pointer.menu) {
    pointer.menu = null;
    target.blur();
  }
});

/*  THE SECOND A SEEK BOX SAYS, SENT, and once (audit 2027-01-02, C42): a box whose
    second went ahead of a GO on Space is told of it again as the focus leaves it,
    minutes later as it may be, and the sound jumped then. */
function commitSeek(target) {
  const text = target.value.trim();

  target.dataset.dirty = "";

  if (text === "" || target.dataset.sought === text) return;

  const seconds = typedTime(text);

  if (Number.isFinite(seconds)) {
    target.dataset.sought = text;
    gesture("seek", [str(target.dataset.seek), dbl(seconds)]);
  }
  //  Nothing goes to the engine to be refused, so the page says it (W12); the box keeps what was typed.
  else silence.refuse("seek to \u201c" + text.slice(0, 20) + "\u201d", performance.now());
}

//  What a field says now, written to the node or the nodes it stands for.
function commitField(target) {
  if (target.dataset.seek) {
    commitSeek(target);
    return;
  }

  const sent = commitText(target);

  /*  ONE EDIT OVER SEVERAL CUES IS ONE COMMAND (namespace draft §30.11; audit
      2026-12-02). A control in the inspector that stands for several picked
      cues carries every address in `data-all`, its own first. They go as one
      `node.setMany` - one record, one step of Undo, all or none - as the
      desktop's inspector sends them, and no longer as one `node.set` here and
      one more per cue from views/inspector.js. */
  const all = target.dataset.all ? String(target.dataset.all).split(" ").filter(Boolean) : [];

  if (all.length > 1) gesture("set-all", allWrites(all, sent));
  else setNode(target.dataset.set, sent);

  //  How the number was read, at once and in the reader's own sign: -3,5 typed is -3.5, or -3,5.
  if (target.dataset.number === "yes" && Number.isFinite(typedNumber(sent))) target.value = numberShown(sent);

  /*  WHAT THIS BOX SAYS NOW, until the engine says it too (views/values.js).
      The refresh skips a box whose last commit the tree has not caught up
      with, so a value does not flash back to what it was for the one frame
      between the write and the reply that carries it. */
  target.dataset.sent = target.value;
  target.dataset.sentAt = String(Date.now());
  target.dataset.dirty = "";

  /*  WHAT IT SAYS NOW IS WHAT ESCAPE GOES BACK TO. Enter commits a box and
      leaves the focus in it, so from here on the value the engine holds is
      this one, and not what the box said when it was entered. Escape after
      more typing should bring back this value. Putting back the older one
      would show a value the show no longer has, and leaving the box then
      counts as a change since the Enter: Edge sent that older value as an
      edit, and Escape had written to the show. */
  if (target.type !== "checkbox") target.dataset.before = target.value;
}

/*  A NUMBER STEPPED BY ITS ARROWS (proofread 2026-12-28, W12), as its box did
    while it was the browser's: one up or one down, kept in the row's range and
    written at each step, as long as the key is held. A box over cues that do
    not agree, or one holding what is no number, has nothing to step from and
    keeps what it says: the browser counted from nought there, +1 dB to all. */
function stepNumber(box, way) {
  const value = typedNumber(box.value);

  if (!Number.isFinite(value)) return;

  const node = tree.node(box.dataset.set);
  const range = node && Array.isArray(node.RANGE) && node.RANGE.length ? node.RANGE[0] : {};
  const low = Number.isFinite(range.MIN) ? range.MIN : -Infinity;
  const high = Number.isFinite(range.MAX) ? range.MAX : Infinity;

  //  Twelve figures, so 2.3 less one is 1.3 and not 1.2999999999999998.
  const next = Number(Math.min(Math.max(value + way, low), high).toPrecision(12));

  if (next === value) return;

  box.value = numberShown(next);
  commitField(box);
}

/*  `node.setMany`'s arguments for one value written to every address:
    address, value, address, value. */
function allWrites(addresses, text) {
  const writes = [];

  for (const address of addresses) writes.push(str(address), str(text));

  return writes;
}

export { pointer, SLIDER_STEPS, allWrites, commitField, stepNumber };

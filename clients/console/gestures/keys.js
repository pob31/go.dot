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

/*  THE KEYBOARD: GO, the standby, undo and save, each a key the gesture table
    (commands.json) names a command for. Wired when this module is loaded. */

import { pointer, SLIDER_STEPS, commitField, stepNumber } from "./fields.js";
import { pressedAt } from "./press.js";
import { gesture, press } from "./table.js";
import { chordOf } from "../model/chords.js";
import { shownList } from "../model/lists.js";
import { selection } from "../model/selection.js";
import { tree } from "../plumbing/tree.js";
import { int, str } from "../plumbing/osc.js";

/*  GO ON SPACE (§3.5, which calls it a sacred convention), and the standby on
    the arrows. Refused while the focus is in a control whose keys are what
    somebody is typing or choosing - a text or number box, a menu, a text area
    - because somebody typing a cue name has every right to a space in it, and
    that is exactly the accident this guard is here to stop.

    THOSE CONTROLS, AND NOT EVERY CONTROL. The guard used to refuse for any
    INPUT, SELECT or TEXTAREA, and the aim slider is an INPUT: once somebody
    had touched it, Space no longer fired GO and the arrows moved the slider
    instead of the standby - the transport gone deaf, with nothing on screen
    to say so. A slider, a checkbox or a button has nothing to type, so the
    keys go past it to GO and the standby - all but one, below - and the
    `preventDefault` beside them keeps that same Space from pressing the
    button as well: a button is pressed on the RELEASE of Space, and only
    when its press was not refused, so a Space after clicking undo is GO and
    never a second undo. An input of a type not named in `PASSES_THE_KEYS`
    counts as text, which is the side to be wrong on, because the two ways of
    being wrong are not alike: a GO that did not fire can be pressed again,
    and a GO fired by a space somebody meant to type is a sound in the room -
    revert is honest that the audio has already escaped (§4.5).

    A CHECKBOX KEEPS SPACE, and only Space. It is the one key that ticks a
    box - Enter does nothing to one outside a form - so a box that passed it
    on to GO could not be ticked from the keyboard at all, and every attempt
    would fire a GO. That is the rule above pointing the other way, because
    on a box Space means choosing. So an unmodified Space is left to a box
    that holds the focus, while its arrows and its accelerators still pass.
    That does not bring back the deaf transport, because a box clicked with
    the mouse lets go of the focus at once (the click listener says so): the
    Space after a click is GO, as it is after the slider. The only box that
    keeps Space is one somebody reached with Tab, and its outline says so.
    A radio would want the same, and its arrows too. The page has none, so
    radio is left out of `PASSES_THE_KEYS` and counts as text until one is
    needed.

    A MENU KEEPS ITS KEYS when it was reached with Tab, because there the
    arrows are how it is worked, and it lets go of the focus once it has been
    picked from with the mouse (the change listener says so).

    ESCAPE LETS GO of a field that holds the focus - a box, a menu, a text
    area, whatever `wantsTheKeys` says takes typing or choosing - so the keys
    come back to the transport without a click on something harmless first;
    and it is answered before the guard, because a field is exactly where it
    is wanted. A field with an edit in it is put
    back to the last value it committed before it is left - what it said when
    it was entered, or what an Enter has sent since. A field commits on
    `change`, which leaving it fires, so a blur on its own would commit the
    very half-typed value Escape was pressed to abandon. And the leaving is
    marked, so that no `change` it fires is sent: a browser that measures a
    change against an older value than the page does would otherwise send the
    put-back value as an edit. An Escape that ends a composition belongs to
    the input method and is left to it. WebKit reports that key after the
    composition has ended, so it arrives with `isComposing` false, and only
    its keyCode, 229, says whose it was. Everywhere else - nothing holding
    the focus, or a button, the aim slider or a checkbox holding it - Esc is
    PRD §4.4's stop: one press the graceful abort ("Escape"), a second within
    DOUBLE_ESCAPE_MS the immediate one ("Escape Escape"), as the Escape branch
    below explains.

    AND UNDO ON CTRL/⌘-Z, AND SAVE ON CTRL/⌘-S, which are the two modified keys
    this page claims, and MODIFIED KEYS ARE STILL ANSWERED FIRST - after Escape
    and the guard, before Space and the arrows. The line after the guard used
    to return on ANY modifier, which was right while nothing here wanted one
    and is now the line that would swallow the accelerators, so the modified
    keys are answered first and every other modified key still leaves by the
    same door: that is what keeps ctrl-Space from ever being GO and ctrl-↓
    from ever being a standby step. Two properties survive that unchanged, and
    both were the reason the blanket return was there. An unmodified Space
    still reaches GO, because the branch below is entered only when Ctrl or ⌘
    is down. And a field that takes text has already returned above, so Ctrl-Z
    while somebody is typing a cue name is the browser's own undo of the
    typing - which is what the person pressing it meant, and is not this
    document's history. A menu returns there too for its own keys, but not
    for these: with Ctrl or ⌘ down it is let past the guard. A menu has
    nothing pending, because its choice was committed when it was made. The
    browser has no undo to give it, and its Ctrl-S would offer to save this
    page. So the narrower guard changes only the controls that take no text:
    with the slider, a checkbox or a menu holding the focus - as with a
    button, which the old guard never caught - Ctrl-Z is this document's
    undo, because there is no typing there for the browser to take back.

    SAVE TAKES THE BROWSER'S OWN CTRL-S AWAY, which is what `preventDefault` is
    for there: unanswered, the key offers to save this page as a web page,
    which is the one file on the machine nobody wanted. Shift is left alone,
    because ctrl-shift-S is Save As everywhere else and this page has none to
    give; quietly turning it into a plain save would write to a place the
    person had not meant to name. And in a field that takes text the guard has
    already returned, so ctrl-S there is the browser's too - which is the
    lesser of two surprises. A field commits on `change`, when it loses the
    focus, so a save sent from inside one would write the show WITHOUT the
    value still being typed: the one save that loses exactly what its author
    was looking at. A checkbox or a menu has nothing still being typed - each
    committed when it was chosen - so with one holding the focus the save is
    this page's.

    ON `key` AND NOT `code`, unlike Space and the arrows above. `code` is the
    physical key, which is exactly right for those two and exactly wrong for a
    letter: the key engraved Z on an AZERTY keyboard reports `KeyW`, so an
    operator in Paris pressing the key their hand knows would get nothing at
    all, silently. `key` is the letter that was typed, whatever the layout, and
    Shift makes it upper case - hence the fold, and hence Shift being the
    difference between undo and redo rather than a second key.

    §4.11 is why there are buttons as well: each keystroke is an accelerator
    over the named command its button sends - `undo`, `redo`, `document.save` -
    and neither of them is a second vocabulary for "the UI did it". */
const PASSES_THE_KEYS = new Set(["range", "checkbox", "color", "button", "submit", "reset"]);

/*  How close two Esc presses are one "double Esc" (§4.4): the desktop's
    model/Panic.h uses the same number, so the two clients read a hand alike. */
const DOUBLE_ESCAPE_MS = 750;
let lastEscape = -Infinity;

/*  EACH BOUND KEY HELD DOWN NOW, by where it is, with the triggers its press
    fired (namespace draft §74): released when the key comes up, or when the
    page loses the keys and would never hear it come up. */
const keysHeld = new Map();

function releaseHeld(code) {
  for (const trigger of keysHeld.get(code) || []) gesture("release-trigger", [str(trigger)]);

  keysHeld.delete(code);
  heldWithMeta.delete(code);
}

/*  A CHORD'S KEYS GO UP WITH ITS COMMAND KEY (audit 2026-12-26, B166): a browser
    on macOS does not say that a letter came up while Cmd was down, and the
    chord was then held for ever - its next presses did nothing, and a clip that
    plays while its key is down was never let go. */
const heldWithMeta = new Set();

document.addEventListener("keyup", (event) => {
  if (event.key === "Meta") {
    for (const code of [...heldWithMeta]) releaseHeld(code);
  }

  if (keysHeld.has(event.code)) releaseHeld(event.code);
});

window.addEventListener("blur", () => {
  for (const code of [...keysHeld.keys()]) releaseHeld(code);
});

function wantsTheKeys(element) {
  if (!element) return false;
  if (element.isContentEditable) return true;

  //  A panel whose box went while somebody typed in it (views/inspector.js, C40).
  if (element.dataset && element.dataset.keepsTheKeys) return true;
  if (element.tagName === "TEXTAREA" || element.tagName === "SELECT") return true;
  if (element.tagName !== "INPUT") return false;

  return !PASSES_THE_KEYS.has(String(element.type || "text").toLowerCase());
}

/*  WHETHER SPACE IS GO WHERE THE KEYBOARD IS: over nothing that takes typing, and
    in a number's or a time's box, whose text has no space in it. The panel such a
    box went from takes the rest of its keys, and not the GO (C40, read by others). */
function spaceIsGoIn(element) {
  if (!wantsTheKeys(element)) return true;

  const data = element.dataset || {};

  if (data.keepsTheKeys) return data.keepsTheKeys === "but space";

  return element.tagName === "INPUT" && (data.number === "yes" || data.time === "yes");
}

document.addEventListener("keydown", (event) => {
  const held = document.activeElement;

  pointer.menu = null;
  pointer.aimKeyStep = !!held && held.id === "aim-offset" && SLIDER_STEPS.has(event.key);

  if (event.key === "Escape" && !event.isComposing && event.keyCode !== 229) {
    /*  WITH NOTHING HELD, ESC IS PRD §4.4's STOP (2026-09-18) - the engine
        has the two levels as commands now, so the page no longer has to say
        nothing about them. One press is the graceful abort, footers run; a
        second within the window is the immediate one, no footers. The
        window is counted from the FIRST press, so a hammered key is a stop
        and then kills, harmlessly. With a field held, Esc still only lets
        go of it: abandoning a half-typed value must not also stop the show.

        A FIELD, AND NOT ANYTHING THAT CAN HOLD THE FOCUS (audit 2026-12-02).
        The test here used to be "something holds it", and Chromium and
        Firefox leave the focus on a button after a mouse click: right after
        GO was clicked, the first Esc only took the focus off the GO button
        and the show went on, and the second - the hand reaching for the
        immediate stop - arrived as the graceful one. A button, the slider or
        a checkbox has nothing half-typed to abandon, so Esc over one lets go
        of it AND stops; only what `wantsTheKeys` calls a field is spared. */
    if (!held || held === document.body || typeof held.blur !== "function" || !wantsTheKeys(held)) {
      /*  BY WHEN THE KEY WENT DOWN, as PANIC's is (second reading, 2026-12-28):
          two a second apart, heard together by a page busy drawing, were the
          stop that skips the footers. */
      const now = pressedAt(event);
      const second = now - lastEscape <= DOUBLE_ESCAPE_MS;

      lastEscape = now;
      event.preventDefault();

      //  So the next Space is GO, and not that same button pressed again.
      if (held && held !== document.body && typeof held.blur === "function") held.blur();

      press(second ? "Escape Escape" : "Escape");
      return;
    }

    if (held.dataset && held.dataset.dirty === "yes") {
      if (held.dataset.before !== undefined) held.value = held.dataset.before;
      held.dataset.dirty = "";
    }

    event.preventDefault();

    const mark = held.dataset;

    if (mark) mark.abandoning = "yes";

    try { held.blur(); } finally { if (mark) delete mark.abandoning; }

    return;
  }

  /*  F8 AND F9 ARE PAUSE AND DOH! FROM A BOX TOO (audit 2027-01-02, C43), as in the
      window: no text has a use for either, a GO from a number's box leaves the
      keyboard in it, and Doh! has a time to be pressed in. What is being typed
      stays as it is. Not while a word is being composed. */
  if ((event.key === "F8" || event.key === "F9") && (event.isComposing || event.keyCode === 229)) return;

  /*  F8 IS PAUSE / PLAY (PRD §3.34), once a key-down: a repeat would hold
      the show and let it go and hold it again. What it sends is what the
      button says, read off the same node. */
  if (event.key === "F8") {
    event.preventDefault();

    if (!event.repeat)
      gesture(String(tree.get("/godot/engine/paused", false)) === "true" ? "play" : "pause", []);

    return;
  }

  /*  F9 IS DOH! (PRD §3.32), once a key-down, as in the window (audit
      2026-12-24, A74): the key was kept for it - no cue may be bound to F9 -
      and nothing answered it here, so on the page it did nothing at all. What
      it sends is what the Doh! button sends; the engine says whether there is
      a GO to take back. */
  if (event.key === "F9") {
    event.preventDefault();

    if (!event.repeat) gesture("doh", []);

    return;
  }

  const menuAccelerator = (event.metaKey || event.ctrlKey) && !!held && held.tagName === "SELECT";

  /*  ENTER HELD ON A BUTTON IS ONE PRESS (proofread 2026-12-28, W5), as Space
      is one GO: a mouse leaves the focus on the button it pressed, and a
      browser clicks it again at each repeat of a held Enter - GO after GO, a
      PANIC that became the second level, an Undo of everything. */
  if (event.key === "Enter" && event.repeat && !!held && held.tagName === "BUTTON") {
    event.preventDefault();
    return;
  }

  /*  SPACE IS GO, EVEN FROM A NUMBER BOX, and that is not a compromise: a
      number has no space in it, so the key means nothing there, and a space
      pressed over a cue list means one thing. Didi's time columns put three
      such boxes on every row, so without this a click on a pre-wait left the
      transport deaf with nothing on screen to say so: exactly the failure this
      file records for the aim slider, on the pane where GO lives.

      THE ARROWS STAY WITH THE BOX, because stepping a number is what a number
      box is for and an operator typing one wants them. So do the
      accelerators. What says which is which is the transport, in words, for
      as long as a box holds the keys (views/transport.js).

      BY WHAT THE BOX SAYS IT HOLDS and not by its type: every one of them is a
      text box, a time so it can hold a colon (§151, BKM) and a number so its
      comma is read (proofread 2026-12-28, W12). A name's box says neither, and
      a space typed in it is a space. */
  const box = !!held && held.tagName === "INPUT" && held.dataset ? held.dataset : {};
  const plain = !event.ctrlKey && !event.metaKey && !event.altKey;
  const spaceIsGo = plain && event.code === "Space" && !!held && wantsTheKeys(held) && spaceIsGoIn(held);

  if (box.number === "yes" && plain && !event.shiftKey && (event.key === "ArrowUp" || event.key === "ArrowDown")) {
    event.preventDefault();
    stepNumber(held, event.key === "ArrowUp" ? 1 : -1);
    return;
  }

  /*  ENTER COMMITS A BOX GIVEN BACK AFTER A REDRAW (C40, read by others): what was
      typed in it was put there by the page, which a browser does not count as an
      edit, and it fires no `change`. */
  if (event.key === "Enter" && !event.isComposing && event.keyCode !== 229 && box.givenBack === "yes" && box.dirty === "yes") commitField(held);

  if (wantsTheKeys(held) && !menuAccelerator && !spaceIsGo) return;

  /*  WHAT WAS BEING TYPED GOES FIRST, as it does when GO is pressed with a hand
      (gestures/press.js, A11): -20 typed and Space, and the cue started at the
      level it had. The box keeps the keyboard. */
  if (spaceIsGo && !event.repeat && box.dirty === "yes") commitField(held);

  if (event.code === "Space" && !!held && held.type === "checkbox" &&
      !event.ctrlKey && !event.metaKey && !event.altKey) return;

  /*  A KEY BOUND TO CUES (namespace draft §74, AQW) fires each of their
      triggers, once: a held key's repeats are its own and swallowed, and its
      let-go below releases them, so a hold member plays while it is down.
      HERE, BEFORE THE PAGE'S OWN KEYS, and safely so - a key the show keeps is
      refused at the door, so no bound key is ever one answered below. */
  if (keysHeld.has(event.code)) {
    event.preventDefault();

    //  A fresh press of a key held says its let-go was never heard (B166).
    if (event.repeat || !heldWithMeta.has(event.code)) return;

    releaseHeld(event.code);
  }

  const bound = event.repeat ? undefined : tree.keyTriggers().get(chordOf(event));

  if (bound && bound.length) {
    event.preventDefault();

    for (const trigger of bound) gesture("fire-trigger", [str(trigger)]);

    keysHeld.set(event.code, bound.slice());
    if (event.metaKey) heldWithMeta.add(event.code);
    return;
  }

  if (event.metaKey || event.ctrlKey) {
    if (event.altKey) return;

    const letter = String(event.key || "").toLowerCase();

    if (letter === "z") {
      event.preventDefault();
      press(event.shiftKey ? "Mod+Shift+Z" : "Mod+Z");
    } else if (letter === "c" && !event.shiftKey) {
      /*  COPY AND PASTE (2026-09-18) are the engine's two commands, and this
          page reaches both so the desktop is not their only route (§14.16,
          rule 3). Copy asks for a fragment of what is picked; the engine
          publishes it as /godot/document/clipboard. Paste hands that
          fragment straight back, after the anchor in its own container or
          at the end of the focused list - this page has no way onto the
          operating system's clipboard that does not ask the person first,
          so between two windows the desktop carries it. */
      if (selection.chosen.length) {
        event.preventDefault();
        gesture("copy", [str(selection.chosen.join(" "))]);
      }
    } else if (letter === "v" && !event.shiftKey) {
      const fragment = tree.get("/godot/document/clipboard", "");

      if (fragment) {
        event.preventDefault();

        const anchor = selection.picked;
        const parent = anchor ? tree.cue(anchor, "parent", "") : "";
        //  The list on screen - a cart, when one is shown (namespace draft 74).
        const list = shownList();
        const into = parent || list;

        if (into) {
          const siblings = tree.ids((tree.node("/godot/list/" + into + "/order")
                                       ? "/godot/list/" : "/godot/cue/") + into + "/order");
          const at = anchor && siblings.indexOf(anchor) >= 0 ? siblings.indexOf(anchor) + 1
                                                             : siblings.length;
          gesture("paste", [str(into), int(at), str(fragment)]);
        }
      }
    } else if (letter === "s" && !event.shiftKey) {
      event.preventDefault();

      /*  THE KEY FOLLOWS THE BUTTON. In show mode the Save button is disabled
          (views/strip.js: the engine keeps saving under the lock, it is the
          client that stops offering one - §9, decision W), and the accelerator
          over it goes quiet with it rather than being a second route to a save
          nobody offered. preventDefault regardless, or the browser offers to
          save this page as a web page. */
      const saveButton = document.getElementById("save");

      if (!saveButton || !saveButton.disabled) press("Mod+S");
    }

    return;
  }

  if (event.altKey) return;

  /*  F FLAGS WHAT IS PICKED, SHIFT+F THE CUE THE LAST GO FIRED (namespace
      draft 63; the author, 2026-10-15), as the desktop binds them - a note on
      a cue to look at once the run is over. ON `key`, as the accelerators are,
      so the letter is the one typed whatever the layout; a held key's repeats
      are dropped, since F turns flags one way and back. Shift+F is the
      engine's `go.flag`, which knows which cue the last GO fired. F writes the
      picked cues' `flagged` rows as one `node.setMany`: every picked cue
      already flagged, and they come off; otherwise the rest go on. A state
      row, so a locked show takes either. */
  if (String(event.key || "").toLowerCase() === "f") {
    event.preventDefault();

    if (event.repeat) return;

    if (event.shiftKey) { press("Shift+F"); return; }

    //  Those still in the show (audit 2026-12-26, B168): one deleted elsewhere had the engine refuse them all.
    const picked = selection.chosen.filter((id) => tree.node("/godot/cue/" + id + "/kind"));

    if (!picked.length) return;

    const isFlagged = (id) => tree.cue(id, "flagged", false) === true;
    const flagging = !picked.every(isFlagged);
    const writes = [];

    for (const id of picked) {
      if (isFlagged(id) !== flagging) writes.push(str("/godot/cue/" + id + "/flagged"), str(flagging ? "true" : "false"));
    }

    if (writes.length) gesture("flag", writes);
    return;
  }

  /*  SPACE IS GO ONCE A KEY-DOWN (audit 2026-12-24, A49), as F8 is above: a
      held Space repeated, and each repeat that outlived the engine's
      debounce fired the next cue. The repeat is still kept from the page. */
  if (event.code === "Space") { event.preventDefault(); if (!event.repeat) press("Space"); }
  else if (event.code === "ArrowDown") { event.preventDefault(); press("ArrowDown"); }
  else if (event.code === "ArrowUp") { event.preventDefault(); press("ArrowUp"); }
});

/*  And where the keyboard is, in words, for the line under GO (views/transport.js):
    nothing where the keys are the show's - which they are is behind ⋯ (BIV). */
function hintFor(element) {
  if (!wantsTheKeys(element)) return "";

  const where = element.dataset && element.dataset.keepsTheKeys ? "the box you were in has gone"
                  : element.tagName === "SELECT" ? "choosing from a menu" : "typing in a box";

  return where + (spaceIsGoIn(element) ? " · space still GO" : " · space is not GO") + " · esc gives the keyboard back";
}

export { hintFor, wantsTheKeys };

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

/*  A TRANSPORT BUTTON'S PRESS (audit 2026-12-26, B79). A browser makes a
    `click` only of a one-finger tap: with another finger on a level, or a
    forearm on the glass (PRD §3.17), a tap on GO or PANIC reached the button
    as a press and a release and never as a click, and nothing was sent. So
    these buttons act on the pointer itself: as it lifts, still on the button -
    or as it comes down, for the one that stops the show, which must not
    depend on how a finger leaves the glass.

    THE CLICK THAT FOLLOWS IS THAT SAME PRESS and is passed over; a click from
    the keyboard, which says `detail` 0 and has no pointer behind it, is a
    press of its own whenever it comes. HOWEVER LATE THE PAGE HEARS IT
    (proofread 2026-12-28, W9): a finger's click is a task of its own, and a
    tree read and drawn between the two kept it waiting past any time counted
    by the clock - a second GO, or a stop become the one that skips the
    footers. So the wait is counted by the page (`onceThePageHasHad`).

    A HAND IS ONE PRESS (audit 2026-12-27, window-3). Two fingers landing on
    PANIC are two pointers a few milliseconds apart, and read as two presses
    they were the second level, which skips the footers. Another finger that
    comes down while one that landed just before is still there is the same
    hand. The one that has lifted is over, however quick, and one that has
    rested there longer than a second press may wait keeps nobody out.

    THE RELEASE COMES BACK TO THE BUTTON, wherever it is let go of (window-4):
    a finger's does by itself, a mouse's has to be asked for. Left behind, the
    press was finished by the next release over the button, a right click's or
    a drag's. And a browser gives a greyed button its pointer though not its
    click (window-5).

    WHAT WAS BEING TYPED GOES FIRST (proofread 2026-12-28, A11). A box writes
    its value as it loses the focus, and on a touch screen the focus moves
    after the finger has lifted: GO, Save and Undo went out before the number
    just typed for them. A mouse moves it as it presses. A stop comes first and
    the box after it: nothing waits in front of PANIC. */

import { DOUBLE_PRESS_MS } from "../model/touch.js";

const CLICK_AFTER_MS = 700;

/*  A WHILE THE PAGE HAS HAD, and not only the clock: `then`, once `ms` have gone
    by and whatever was waiting behind the page's work has been heard. A timer
    that fell due during that work runs as soon as it is over, and may run ahead
    of a click that waited as long; going round once more lets the click by. */
function onceThePageHasHad(ms, then, later = (what, wait) => setTimeout(what, wait)) {
  later(() => later(then, 0), ms);
}

/*  WHEN A HAND PRESSED, which on a page busy drawing is not when it hears of it
    (W9): two presses of PANIC a second apart, heard together, are not the
    second level. The event's own time, unless a browser gives one that cannot be. */
function pressedAt(event, now = performance.now()) {
  return event && event.timeStamp > 0 && event.timeStamp < now ? event.timeStamp : now;
}

function insideOf(button, event) {
  const rect = button.getBoundingClientRect();

  return event.clientX >= rect.left && event.clientX <= rect.right
      && event.clientY >= rect.top && event.clientY <= rect.bottom;
}

function letGoOfTheField(button) {
  const field = typeof document === "undefined" ? null : document.activeElement;

  if (field && field !== button && typeof field.matches === "function" && field.matches("input, textarea, select, [contenteditable]"))
    field.blur();
}

function onPress(button, act, { asItComesDown = false, now = () => performance.now(), later } = {}) {
  /*  Every pointer on it: when it landed, and whether its hand's press has been
      made - by the first of its fingers to lift on the button (audit 2027-01-02,
      C72), as in the window (PressButton.h). It was the last finger to land that
      counted, and that one rolled off the edge took the GO with it. */
  const down = new Map();
  let justEnded = 0;               // presses whose click may still be on its way

  function gone(event) {
    down.delete(event.pointerId);
  }

  button.addEventListener("pointerdown", (event) => {
    if (event.button > 0 || button.disabled) return;

    const at = now();
    const beside = [...down].filter(([id, finger]) => id !== event.pointerId && at - finger.landed < DOUBLE_PRESS_MS);
    const sameHand = beside.length > 0;

    down.set(event.pointerId, { landed: at, spent: beside.some(([, finger]) => finger.spent) });

    try { button.setPointerCapture(event.pointerId); }
    catch (problem) { /* already gone: nothing of it will come back */ }

    if (asItComesDown && !sameHand) act(event);
  });

  button.addEventListener("pointerup", (event) => {
    const finger = down.get(event.pointerId);

    gone(event);
    if (!finger) return;

    justEnded += 1;
    onceThePageHasHad(CLICK_AFTER_MS, () => { justEnded -= 1; }, later);

    if (asItComesDown || finger.spent || event.button > 0 || button.disabled || !insideOf(button, event)) return;

    for (const other of down.values()) other.spent = true;

    letGoOfTheField(button);
    if (!button.disabled) act(event);
  });

  button.addEventListener("pointercancel", gone);
  button.addEventListener("lostpointercapture", gone);

  button.addEventListener("click", (event) => {
    if (button.disabled || (event.detail !== 0 && justEnded > 0)) return;
    act(event);
  });
}

export { onPress, onceThePageHasHad, pressedAt, CLICK_AFTER_MS };

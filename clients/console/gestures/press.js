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
    press of its own whenever it comes. */

const CLICK_AFTER_MS = 700;

function insideOf(button, event) {
  const rect = button.getBoundingClientRect();

  return event.clientX >= rect.left && event.clientX <= rect.right
      && event.clientY >= rect.top && event.clientY <= rect.bottom;
}

function onPress(button, act, { asItComesDown = false, now = () => performance.now() } = {}) {
  let pointer = null;
  let ended = -Infinity;

  button.addEventListener("pointerdown", (event) => {
    if (event.button > 0) return;

    pointer = event.pointerId;
    if (asItComesDown) act(event);
  });

  button.addEventListener("pointerup", (event) => {
    if (event.pointerId !== pointer) return;

    pointer = null;
    ended = now();
    if (!asItComesDown && insideOf(button, event)) act(event);
  });

  button.addEventListener("pointercancel", (event) => {
    if (event.pointerId === pointer) pointer = null;
  });

  button.addEventListener("click", (event) => {
    if (event.detail !== 0 && now() - ended < CLICK_AFTER_MS) return;
    act(event);
  });
}

export { onPress, CLICK_AFTER_MS };

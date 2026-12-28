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

/*  A SHEET (namespace draft §75, WT.4): what a tap on a run or a long press on
    a cue offers, as the app's sheets offer it - a heading, then each action a
    button a finger wide, the one that cuts last with air before it, then
    Close. Over the page; a tap outside it is Close. Built as it opens, from
    what the tree said then; an action closes it as it is sent.

    ITS BUTTONS ARE PRESSED AS THE TRANSPORT'S ARE (proofread 2026-12-28, W8),
    on the pointer and not on the click a browser makes only of a lone finger:
    with a forearm on the glass, Stop now, Kill and Close did nothing.

    NOT ESC'S. Esc is PANIC's first level everywhere on this page (§4.4), so a
    sheet is closed by a tap and never by the key that stops the show. */

import { el, esc } from "./common.js";
import { onPress, onceThePageHasHad } from "../gestures/press.js";

let shown = null;

/*  A TAP'S OWN CLICK IS NOT A CHOICE. iOS sends the click a tap makes to what
    is under the finger after the tap's handlers ran - and the sheet that tap
    opened is now there - so whatever comes within this long of the opening is
    the opening tap's, or the second of a quick two, and closes nothing and
    sends nothing. Counted by the page, which may be busy drawing (W9). */
const GHOST_CLICK_MS = 400;

/*  `actions` are { words, tone, air, run }: `tone` is "stop" or "kill" or
    nothing, `air` puts a row's height of space before it, `run` is called as
    the sheet closes. */
function sheetHtml(title, sub, actions) {
  return '<div class="sheet" role="dialog" aria-label="' + esc(title) + '">' +
    '<div class="head"><span class="title">' + esc(title) + "</span>" +
      (sub ? '<span class="sub">' + esc(sub) + "</span>" : "") + "</div>" +
    actions.map((action, n) =>
      '<button data-sheet="' + n + '"' + (action.tone ? ' data-tone="' + esc(action.tone) + '"' : "") +
      (action.air ? ' data-air="yes"' : "") + ">" + esc(action.words) + "</button>").join("") +
    '<button data-sheet="close" data-tone="close">Close</button>' +
  "</div>";
}

function openSheet({ title, sub = "", actions = [] }) {
  closeSheet();

  const back = document.createElement("div");
  back.id = "sheet";
  back.className = "sheet-back";
  back.innerHTML = sheetHtml(title, sub, actions);

  let settled = false;
  onceThePageHasHad(GHOST_CLICK_MS, () => { settled = true; });

  for (const button of back.querySelectorAll("[data-sheet]")) {
    const action = actions[Number(button.dataset.sheet)];    // none for Close

    //  Once: a second finger, on this button or another, finds the sheet gone.
    onPress(button, () => {
      if (!settled || shown !== back) return;

      closeSheet();
      if (action && action.run) action.run();
    });

    /*  AND THE SHEET'S OWN LAST TAP PICKS NOTHING UNDER IT: the sheet is gone as
        the finger lifts, and the click a browser would make of that finger
        would land on the row behind. It is asked not to make one. */
    button.addEventListener("touchend", (event) => {
      if (shown !== back && event.cancelable) event.preventDefault();
    });
  }

  back.addEventListener("click", (event) => { if (settled && event.target === back) closeSheet(); });

  document.body.appendChild(back);
  shown = back;
  belowTheTransport();
}

/*  THE TRANSPORT IS NEVER UNDER A SHEET (audit 2026-12-26, B81): a tap on PANIC
    with a sheet open closed the sheet and stopped nothing. The sheet's ground
    begins where the transport ends, so its buttons are pressed as ever. */
function belowTheTransport() {
  const transport = shown && el("transport");
  if (transport) shown.style.top = Math.max(0, transport.getBoundingClientRect().bottom) + "px";
}

if (typeof window !== "undefined" && window.addEventListener) window.addEventListener("resize", belowTheTransport);

/*  A QUESTION IN THE PAGE'S OWN SHEET, and not the browser's box, which stops
    the page - GO and PANIC with it - until it is answered. With `value`, a box
    to type in, whose text `run` is given; Enter answers it. Closing the sheet
    is the no. */
function askSheet({ title, sub = "", value, words, tone = "", run }) {
  openSheet({ title, sub, actions: [{ words, tone, run: () => run(box ? box.value.trim() : "") }] });

  let box = null;
  if (value === undefined) return;

  box = document.createElement("input");
  box.type = "text";
  box.value = value;
  box.setAttribute("aria-label", title);
  box.addEventListener("keydown", (event) => {
    if (event.key !== "Enter" || event.isComposing || event.keyCode === 229) return;

    event.preventDefault();
    const text = box.value.trim();
    closeSheet();
    run(text);
  });

  const head = shown.querySelector(".head");
  head.after(box);
  box.focus();
  box.select();
}

function closeSheet() {
  if (shown) {
    shown.remove();
    shown = null;
  }
}

function sheetOpen() {
  return shown !== null;
}

export { openSheet, askSheet, closeSheet, sheetOpen, sheetHtml };

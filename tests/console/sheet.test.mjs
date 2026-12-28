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

/*  A SHEET'S BUTTONS, PRESSED (proofread 2026-12-28, W8): Stop now, Kill and
    Fire now act on the pointer as GO does, so a forearm on the glass - which
    makes a browser send no click - does not make them dead. */

import { test, mock, beforeEach } from "node:test";
import assert from "node:assert/strict";

/*  The least of a page a sheet stands on: an element that hears, and the
    buttons its own markup names. */
function element() {
  const heard = {};
  const made = {
    disabled: false,
    dataset: {},
    addEventListener: (name, fn) => { (heard[name] ||= []).push(fn); },
    setPointerCapture() {},
    getBoundingClientRect: () => ({ left: 0, right: 100, top: 0, bottom: 40 }),
    say(name, event = {}) {
      const said = { target: made, pointerId: 7, button: 0, clientX: 50, clientY: 20, detail: 1, cancelable: true, prevented: false,
                     preventDefault() { this.prevented = true; }, ...event };
      for (const fn of heard[name] || []) fn(said);
      if (made.parent && name === "click") made.parent.say(name, { ...said, target: made });
      return said;
    },
    closest: (what) => (what === "[data-sheet]" && made.dataset.sheet !== undefined ? made : null),
    set innerHTML(html) {
      made.buttons = [...html.matchAll(/data-sheet="([^"]+)"/g)].map(([, name]) => {
        const button = element();
        button.dataset.sheet = name;
        button.parent = made;
        return button;
      });
    },
    querySelectorAll: () => made.buttons,
    remove() { onPage = null; },
  };
  return made;
}

let onPage = null;

globalThis.document = { activeElement: null, createElement: element, getElementById: () => null,
                        body: { appendChild(back) { onPage = back; } } };

const { openSheet, sheetOpen } = await import("../../clients/console/views/sheet.js");

let said = [];

/*  Open a while: the tap that opened it is long over. */
function open(settled = 1000) {
  said = [];
  openSheet({ title: "Rain", actions: [{ words: "Stop now", run: () => said.push("stop") }, { words: "Kill", run: () => said.push("kill") }] });
  mock.timers.tick(settled);
  mock.timers.tick(1);
  const [stop, kill, close] = onPage.buttons;
  return { back: onPage, stop, kill, close };
}

beforeEach(() => { mock.timers.reset(); mock.timers.enable({ apis: ["setTimeout"] }); });

test("a button of a sheet acts as the finger lifts, whatever else is on the glass, and once", () => {
  const { stop, kill } = open();

  stop.say("pointerdown", { pointerId: 1 });
  kill.say("pointerdown", { pointerId: 2 });
  assert.deepEqual(said, []);

  stop.say("pointerup", { pointerId: 1 });
  assert.deepEqual(said, ["stop"], "with no click after it");
  assert.equal(sheetOpen(), false);

  kill.say("pointerup", { pointerId: 2 });
  stop.say("click");
  assert.deepEqual(said, ["stop"], "a second finger finds the sheet gone");

  const next = open();
  next.close.say("pointerdown"); next.close.say("pointerup");
  assert.equal(sheetOpen(), false, "Close too");
  assert.deepEqual(said, []);
});

test("the tap that closed the sheet leaves no click for the row behind it, and one that slid off is let be", () => {
  const { kill } = open();

  kill.say("pointerdown"); kill.say("pointerup", { clientY: 300 });
  assert.equal(kill.say("touchend").prevented, false);
  assert.deepEqual(said, []);
  assert.equal(sheetOpen(), true);

  kill.say("pointerdown"); kill.say("pointerup");
  assert.equal(kill.say("touchend").prevented, true);
  assert.deepEqual(said, ["kill"]);
});

test("what is left of the tap that opened a sheet presses nothing in it; the keyboard does, once it is there", () => {
  const { back, stop } = open(100);

  stop.say("click"); back.say("click");
  stop.say("pointerdown"); stop.say("pointerup");
  assert.deepEqual(said, []);
  assert.equal(sheetOpen(), true);

  mock.timers.tick(1000); mock.timers.tick(1);
  stop.say("click", { detail: 0 });
  assert.deepEqual(said, ["stop"]);

  open().back.say("click");
  assert.equal(sheetOpen(), false, "and a tap outside it is Close");
});

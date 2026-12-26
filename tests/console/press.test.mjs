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

/*  The transport's presses, and what may be sent on a link that has gone quiet
    (audit 2026-12-26, B79 and B82). */

import { test } from "node:test";
import assert from "node:assert/strict";
import { onPress } from "../../clients/console/gestures/press.js";
import { Silence } from "../../clients/console/model/silence.js";

function button() {
  const heard = {};
  return {
    addEventListener: (name, fn) => { heard[name] = fn; },
    getBoundingClientRect: () => ({ left: 0, right: 100, top: 0, bottom: 40 }),
    say: (name, event = {}) => heard[name]({ pointerId: 7, button: 0, clientX: 50, clientY: 20, detail: 1, ...event }),
  };
}

function rig(options = {}) {
  const b = button();
  let at = 1000;
  let acted = 0;
  onPress(b, () => { acted += 1; }, { ...options, now: () => at });
  return { b, wait: (ms) => { at += ms; }, acted: () => acted };
}

test("a press with no click after it - another finger is on the glass - is a press", () => {
  const { b, acted } = rig();
  b.say("pointerdown");
  assert.equal(acted(), 0);
  b.say("pointerup");
  assert.equal(acted(), 1);
});

test("the click a press leaves is that press; a second tap and the keyboard's are their own", () => {
  const { b, wait, acted } = rig();
  b.say("pointerdown"); b.say("pointerup"); wait(20); b.say("click");
  assert.equal(acted(), 1);
  b.say("pointerdown"); b.say("pointerup"); b.say("click");
  assert.equal(acted(), 2);
  b.say("click", { detail: 0 });
  assert.equal(acted(), 3, "a click from the keyboard, at once");
  wait(1000);
  b.say("click");
  assert.equal(acted(), 4, "and one with no pointer behind it");
});

test("slid off, taken away or another finger's: nothing", () => {
  const { b, acted } = rig();
  b.say("pointerdown"); b.say("pointerup", { clientX: 300 });
  b.say("pointerdown"); b.say("pointercancel"); b.say("pointerup");
  b.say("pointerdown"); b.say("pointerup", { pointerId: 9 });
  b.say("pointerdown", { button: 2 });
  assert.equal(acted(), 0);
});

test("a stop is sent as the finger comes down, once, however long it is held", () => {
  const { b, wait, acted } = rig({ asItComesDown: true });
  b.say("pointerdown");
  assert.equal(acted(), 1);
  wait(3000);
  b.say("pointerup"); b.say("click");
  assert.equal(acted(), 1);
});

test("on a silent link a GO is refused and said, and a stop is sent all the same", () => {
  const quiet = new Silence();
  quiet.asked(0);
  assert.equal(quiet.takes("go", 1900), true);
  assert.equal(quiet.words(1900), "");
  quiet.asked(1950);                       // the next poll does not start the count again
  assert.equal(quiet.takes("go", 2100), false);
  assert.match(quiet.words(2100), /NOT SENT: GO/);
  assert.equal(quiet.takes("/godot/cue/A/level", 2100), false);

  for (const stop of ["run.stopAll", "run.killAll", "run.kill", "run.pauseAll", "node.release"])
    assert.equal(quiet.takes(stop, 60000), true, stop);

  quiet.answered();
  assert.equal(quiet.takes("go", 60000), true);
  assert.equal(quiet.words(7200), "", "said for five seconds and no longer");
});

test("a page left in the background asks nothing, and nothing is wrong when it comes back", () => {
  const quiet = new Silence();
  quiet.asked(0); quiet.answered();
  assert.equal(quiet.takes("go", 600000), true);
});

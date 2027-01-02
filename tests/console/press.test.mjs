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
import * as press from "../../clients/console/gestures/press.js";
import { Silence } from "../../clients/console/model/silence.js";
import { Panic } from "../../clients/console/model/touch.js";
import { wholeOf } from "../../clients/console/plumbing/arriving.js";

const { onPress } = press;

function button() {
  const heard = {};
  const held = [];
  return {
    held,
    disabled: false,
    setPointerCapture: (id) => { held.push(id); },
    addEventListener: (name, fn) => { heard[name] = fn; },
    getBoundingClientRect: () => ({ left: 0, right: 100, top: 0, bottom: 40 }),
    say: (name, event = {}) => heard[name] && heard[name]({ pointerId: 7, button: 0, clientX: 50, clientY: 20, detail: 1, ...event }),
  };
}

/*  `wait` is time the page had: what it asked to be called for is called. `busy`
    is time it spent drawing: the clock moved and nothing was heard meanwhile;
    `heard` then calls what had fallen due, once, as a page does between two
    things that waited. */
function rig(options = {}, act = () => {}) {
  const b = button();
  let at = 1000;
  let acted = 0;
  let waiting = [];
  const later = (then, ms) => { waiting.push({ then, due: at + ms }); };
  const heard = () => {
    const due = waiting.filter((one) => one.due <= at);
    waiting = waiting.filter((one) => one.due > at);
    for (const one of due) one.then();
    return due.length > 0;
  };

  onPress(b, () => { acted += 1; act(at); }, { ...options, now: () => at, later });
  return { b, wait: (ms) => { at += ms; while (heard()); }, busy: (ms) => { at += ms; }, heard, acted: () => acted };
}

function panicRig() {
  const panic = new Panic();
  const sent = [];
  return { ...rig({ asItComesDown: true }, (at) => sent.push(panic.press(at))), sent };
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

//  Proofread 2026-12-28, W9: a finger's click is a task of its own, and a tree drawn meanwhile keeps it waiting.
test("the click of a press is that press however long the page was busy between the two", () => {
  const { b, wait, busy, heard, acted } = rig();
  b.say("pointerdown"); b.say("pointerup");
  busy(2500); b.say("click");
  assert.equal(acted(), 1, "heard first");

  b.say("pointerdown"); b.say("pointerup");
  busy(2500); heard(); b.say("click");
  assert.equal(acted(), 2, "or after what the page had asked to be called for");

  wait(1000); b.say("click");
  assert.equal(acted(), 3, "and a click with no press behind it is still a press, once the page has been free that long");

  const stop = panicRig();
  stop.b.say("pointerdown"); stop.busy(20); stop.b.say("pointerup");
  stop.busy(720); stop.heard(); stop.b.say("click");
  assert.deepEqual(stop.sent, ["run.stopAll"], "one tap on PANIC never skips the footers");
});

test("a press is timed by the hand, not by when a busy page hears of it", () => {
  const panic = new Panic();
  const heardAt = 5000;

  assert.equal(panic.press(press.pressedAt({ timeStamp: 3900 }, heardAt)), "run.stopAll");
  assert.equal(panic.press(press.pressedAt({ timeStamp: 4900 }, heardAt)), "run.stopAll", "a second apart, heard together");
  assert.equal(panic.press(press.pressedAt({ timeStamp: 5200 }, 5201)), "run.killAll");

  for (const event of [undefined, {}, { timeStamp: 0 }, { timeStamp: 1.7e12 }])
    assert.equal(press.pressedAt(event, heardAt), heardAt, "a time that cannot be the event's is not used");
});

test("slid off, taken away or another finger's: nothing", () => {
  const { b, acted } = rig();
  b.say("pointerdown"); b.say("pointerup", { clientX: 300 });
  b.say("pointerdown"); b.say("pointercancel"); b.say("pointerup");
  b.say("pointerdown"); b.say("pointerup", { pointerId: 9 });
  b.say("pointerdown", { button: 2 });
  assert.equal(acted(), 0);
});

test("two fingers land on GO: the first to lift on it makes the press, whichever rolled off, and once (audit 2027-01-02, C72)", () => {
  for (const [first, second] of [[1, 2], [2, 1]]) {
    const { b, wait, acted } = rig();
    b.say("pointerdown", { pointerId: 1 }); wait(5); b.say("pointerdown", { pointerId: 2 }); wait(60);
    b.say("pointerup", { pointerId: first, clientX: 300 });
    assert.equal(acted(), 0, "rolled off the edge");
    b.say("pointerup", { pointerId: second });
    assert.equal(acted(), 1, "and the other lifts on it");
  }

  const both = rig();
  both.b.say("pointerdown", { pointerId: 1 }); both.wait(5); both.b.say("pointerdown", { pointerId: 2 }); both.wait(60);
  both.b.say("pointerup", { pointerId: 1 }); both.wait(20);
  both.b.say("pointerdown", { pointerId: 3 }); both.b.say("pointerup", { pointerId: 3 });
  both.b.say("pointerup", { pointerId: 2 });
  assert.equal(both.acted(), 1, "one hand, one press");

  //  A hand resting on it keeps nobody out, and its own lift is not another press.
  const resting = rig();
  resting.b.say("pointerdown", { pointerId: 1 }); resting.wait(4000);
  resting.b.say("pointerdown", { pointerId: 2 }); resting.wait(60); resting.b.say("pointerup", { pointerId: 2 });
  resting.wait(40);
  resting.b.say("pointerdown", { pointerId: 2 }); resting.wait(60); resting.b.say("pointerup", { pointerId: 2 });
  resting.b.say("pointerup", { pointerId: 1 });
  assert.equal(resting.acted(), 2);
});

test("a stop is sent as the finger comes down, once, however long it is held", () => {
  const { b, wait, acted } = rig({ asItComesDown: true });
  b.say("pointerdown");
  assert.equal(acted(), 1);
  wait(3000);
  b.say("pointerup"); b.say("click");
  assert.equal(acted(), 1);
});

//  Audit 2026-12-27, window-3: the second level drops the footers (PRD §4.4), so a hand must mean it.
test("two fingers landing together on PANIC are one press; one finger twice is still two", () => {
  const together = panicRig();
  together.b.say("pointerdown", { pointerId: 1 });
  together.wait(5);
  together.b.say("pointerdown", { pointerId: 2 });
  assert.deepEqual(together.sent, ["run.stopAll"]);
  together.b.say("pointerup", { pointerId: 2 });
  together.b.say("pointerup", { pointerId: 1 });
  together.wait(200);
  together.b.say("pointerdown", { pointerId: 3 });
  assert.deepEqual(together.sent, ["run.stopAll", "run.killAll"], "and the hand coming down again is the second");

  const twice = panicRig();
  twice.b.say("pointerdown", { pointerId: 1 }); twice.wait(30); twice.b.say("pointerup", { pointerId: 1 });
  twice.wait(20);
  twice.b.say("pointerdown", { pointerId: 2 });
  assert.deepEqual(twice.sent, ["run.stopAll", "run.killAll"], "however quick");
});

test("something left resting on PANIC does not keep the next finger from stopping the show", () => {
  const { b, wait, sent } = panicRig();
  b.say("pointerdown", { pointerId: 1 });            // and nothing ever says it lifted
  wait(4000);
  b.say("pointerdown", { pointerId: 2 }); wait(60); b.say("pointerup", { pointerId: 2 });
  assert.deepEqual(sent, ["run.stopAll", "run.stopAll"]);
  wait(100);
  b.say("pointerdown", { pointerId: 3 });
  assert.deepEqual(sent, ["run.stopAll", "run.stopAll", "run.killAll"]);
});

//  Audit 2026-12-27, window-4: a mouse is not captured by itself, and always has the same id.
test("a press on GO let go of elsewhere leaves nothing behind for a later release to finish", () => {
  const { b, wait, acted } = rig();
  b.say("pointerdown");
  assert.deepEqual(b.held, [7], "the button asks for the release, wherever it is");
  b.say("lostpointercapture");
  wait(5000);
  b.say("pointerup");
  assert.equal(acted(), 0, "a drag from the background that ends over GO");

  b.say("pointerdown");                              // the release that never comes at all
  wait(5000);
  b.say("pointerdown", { button: 2 });
  b.say("pointerup", { button: 2 });
  assert.equal(acted(), 0, "a right click");
});

//  Audit 2026-12-27, window-5.
test("a greyed button does nothing, whichever half of the press it was greyed in", () => {
  const { b, acted } = rig();
  b.disabled = true;
  b.say("pointerdown"); b.say("pointerup"); b.say("click"); b.say("click", { detail: 0 });
  assert.equal(acted(), 0);

  b.disabled = false; b.say("pointerdown");
  b.disabled = true; b.say("pointerup");
  b.disabled = false; b.say("pointerup");
  assert.equal(acted(), 0);
});

//  Audit 2026-12-27, window-2: the body is most of a poll, and it was most of an outage too.
test("a tree that stops arriving is silence, counted from its last byte", async () => {
  const quiet = new Silence();
  let at = 0;
  let feed;
  const reply = { body: new ReadableStream({ start(c) { feed = c; } }) };
  const bytes = new TextEncoder().encode('{"NAME":"é","VALUE":[1]}');

  quiet.asked(at);
  at = 100; quiet.heard(at);                         // the headers
  const whole = wholeOf(reply, () => quiet.heard(at));

  at = 1900; feed.enqueue(bytes.slice(0, 10)); await new Promise((r) => setTimeout(r, 0));
  at = 3800; assert.equal(quiet.takes("go", at), true, "a slow link that still delivers");
  feed.enqueue(bytes.slice(10, 11)); await new Promise((r) => setTimeout(r, 0));
  at = 5900; assert.equal(quiet.takes("go", at), false, "stalled: the GO would be delivered whenever it came back");
  assert.match(quiet.words(at), /NOT SENT: GO/);
  assert.equal(quiet.takes("run.stopAll", at), true);

  feed.enqueue(bytes.slice(11)); feed.close();
  assert.deepEqual(await whole, { NAME: "é", VALUE: [1] }, "and a letter cut in two between them is whole");
  quiet.answered();
  assert.equal(quiet.takes("go", at), true);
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

//  Proofread 2026-12-28, W7: what a closed socket did not take, and it stays on the line.
test("a stop that did not go is said in words, and nothing lesser takes its place while it is", () => {
  const quiet = new Silence();
  quiet.refuse("run.stopAll", 1000);
  assert.match(quiet.words(1000), /NOT SENT: stop all/);

  quiet.refuse("/godot/cue/A/level", 1010);          // the box, written as the finger leaves PANIC
  quiet.refuse("trigger.release", 1020);
  assert.match(quiet.words(1030), /NOT SENT: stop all/);

  quiet.refuse("go", 2000);
  assert.match(quiet.words(2000), /NOT SENT: GO/);
  assert.equal(quiet.words(7000), "");
  quiet.refuse("undo", 7100);
  assert.match(quiet.words(7100), /NOT SENT: undo/);
});

test("a page left in the background asks nothing, and nothing is wrong when it comes back", () => {
  const quiet = new Silence();
  quiet.asked(0); quiet.answered();
  assert.equal(quiet.takes("go", 600000), true);
});

//  Proofread 2026-12-28, A11: on a touch screen the focus moves once the finger has lifted.
test("what is being typed is written before the button acts, and after a stop", () => {
  const said = [];
  const field = { matches: (what) => what.includes("input"), blur() { said.push("the box"); globalThis.document.activeElement = null; } };
  globalThis.document = { activeElement: field };

  try {
    const go = button();
    onPress(go, () => said.push("GO"));
    go.say("pointerdown");
    assert.deepEqual(said, [], "nothing while the finger is down: it may still slide off");
    go.say("pointerup");
    assert.deepEqual(said, ["the box", "GO"]);

    said.length = 0;
    globalThis.document.activeElement = field;
    go.say("pointerdown"); go.say("pointerup", { clientX: 300 });
    assert.deepEqual(said, [], "slid off: the box is left as it is");

    const panic = button();
    onPress(panic, () => said.push("PANIC"), { asItComesDown: true });
    panic.say("pointerdown");
    assert.deepEqual(said, ["PANIC"], "nothing waits in front of a stop");
  }
  finally { delete globalThis.document; }
});

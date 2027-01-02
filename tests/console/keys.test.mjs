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

/*  THE KEYBOARD, PRESSED, AND WHAT GOES DOWN THE WIRE (audit 2026-12-02).

    gestures/keys.js and gestures/fields.js wire the document as they load, so
    they are loaded here over the least of a page: a document that keeps the
    handlers, a socket that keeps every packet, and the gesture table read from
    its own file. Each case presses a key and reads the packets back as an
    engine would - the command's address and its typed arguments - because the
    three bugs this file was written for were all invisible short of that:

    - Esc with a button holding the focus (GO, just clicked) only took the
      focus off it, so the §4.4 stop arrived one press late and the double Esc
      came out as the graceful one.
    - A key trigger, Ctrl+C, Ctrl+V and F sent their arguments bare, which
      went out as the tag "undefined" and a NaN, and the engine refused them.
    - A field over several picked cues was one `node.set` per cue, so one
      edit took as many presses of undo. */

import { test, beforeEach } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";

/*  SERVED BY AN ENGINE, so plumbing/link.js opens its socket - this one. */
globalThis.location = { protocol: "http:", host: "engine.test" };

const packets = [];

class FakeSocket {
  constructor() { FakeSocket.last = this; }
  send(packet) { packets.push(decode(packet)); }
  close() {}
}

globalThis.WebSocket = FakeSocket;

const wired = {};
const on = (prefix) => (kind, handler) => { (wired[prefix + kind] ||= []).push(handler); };

globalThis.window = { setTimeout: () => 0, addEventListener: on("window:") };

const body = { tagName: "BODY" };

globalThis.document = {
  activeElement: body,
  body,
  addEventListener: on(""),
  getElementById: () => null,
  createElement: () => ({}),
};

/*  The table as the page reads it: its own file, fetched. */
globalThis.fetch = async (url) => {
  const path = new URL(url);
  const text = readFileSync(path, "utf8");

  return { ok: true, status: 200, json: async () => JSON.parse(text) };
};

const { openSocket, silence } = await import("../../clients/console/plumbing/link.js");
const { reader } = await import("../../clients/console/model/number.js");
const { loadTable } = await import("../../clients/console/gestures/table.js");
const { tree } = await import("../../clients/console/plumbing/tree.js");
const { selection } = await import("../../clients/console/model/selection.js");

await import("../../clients/console/model/index.js");
await import("../../clients/console/gestures/keys.js");
await import("../../clients/console/gestures/touch.js");
await loadTable();

openSocket();
FakeSocket.last.onopen();

/*  A packet read back: its address and each argument as [tag, value]. */
function decode(packet) {
  const view = new DataView(packet.buffer, packet.byteOffset, packet.byteLength);
  let at = 0;

  const text = () => {
    let end = at;
    while (packet[end] !== 0) end++;
    const out = new TextDecoder().decode(packet.subarray(at, end));
    at = (end + 4) & ~3;
    return out;
  };

  const address = text();
  const tags = text().slice(1);
  const args = [];

  for (const tag of tags) {
    if (tag === "s") args.push([tag, text()]);
    else if (tag === "i") { args.push([tag, view.getInt32(at)]); at += 4; }
    else if (tag === "d") { args.push([tag, view.getFloat64(at)]); at += 8; }
    else if (tag === "f") { args.push([tag, view.getFloat32(at)]); at += 4; }
    else args.push([tag, tag === "T"]);
  }

  return { address, args };
}

function fire(kind, event) {
  for (const handler of wired[kind] || []) handler(event);
  return event;
}

function key(fields) {
  return fire("keydown", {
    key: "", code: "", keyCode: 0, isComposing: false, repeat: false,
    ctrlKey: false, metaKey: false, shiftKey: false, altKey: false,
    defaultPrevented: false,
    preventDefault() { this.defaultPrevented = true; },
    ...fields,
  });
}

const escape = () => key({ key: "Escape", code: "Escape", keyCode: 27 });

function element(tagName, type, extra = {}) {
  const made = {
    tagName, type, value: "", dataset: {}, blurred: 0,
    blur() { this.blurred++; if (document.activeElement === this) document.activeElement = body; },
    ...extra,
  };

  return made;
}

/*  Each case starts a second after the last Esc, so no press reads as the
    second of a pair it does not belong to. */
let clock = 1_000_000;
const realNow = performance.now.bind(performance);

beforeEach(() => {
  packets.length = 0;
  clock += 10_000;
  performance.now = () => clock;
  document.activeElement = body;
  tree.at = {};
  selection.picked = null;
});

const node = (value) => ({ VALUE: [value] });

test("Esc with the GO button holding the focus stops the show, and a second within 750 ms is the immediate stop", () => {
  const go = element("BUTTON", "submit");
  document.activeElement = go;

  const first = escape();

  assert.equal(first.defaultPrevented, true);
  assert.equal(go.blurred, 1, "the button lets go, so the next Space is GO");
  assert.deepEqual(packets.map((p) => p.address), ["/godot/cmd/run/stopAll"]);

  clock += 300;
  escape();
  assert.deepEqual(packets.map((p) => p.address), ["/godot/cmd/run/stopAll", "/godot/cmd/run/killAll"]);

  //  Two a second apart, heard together by a page that was busy, are two stops (second reading, 2026-12-28).
  packets.length = 0;
  clock += 10_000;
  key({ key: "Escape", code: "Escape", keyCode: 27, timeStamp: clock - 1500 });
  key({ key: "Escape", code: "Escape", keyCode: 27, timeStamp: clock - 500 });
  assert.deepEqual(packets.map((p) => p.address), ["/godot/cmd/run/stopAll", "/godot/cmd/run/stopAll"]);

  performance.now = realNow;
});

test("Esc with the aim slider or a checkbox holding the focus stops the show too", () => {
  for (const held of [element("INPUT", "range", { id: "aim-offset" }), element("INPUT", "checkbox")]) {
    packets.length = 0;
    clock += 10_000;
    document.activeElement = held;

    escape();
    assert.deepEqual(packets.map((p) => p.address), ["/godot/cmd/run/stopAll"], held.type);
  }
});

test("Esc in a text box only lets go of it, putting back what it said: a half-typed name never stops the show", () => {
  const name = element("INPUT", "text");
  name.value = "Thun";
  name.dataset.dirty = "yes";
  name.dataset.before = "Thunder";
  document.activeElement = name;

  escape();

  assert.deepEqual(packets, []);
  assert.equal(name.blurred, 1);
  assert.equal(name.value, "Thunder");

  //  And the next Esc, with nothing held, is the stop.
  clock += 10_000;
  escape();
  assert.deepEqual(packets.map((p) => p.address), ["/godot/cmd/run/stopAll"]);
});

test("a key bound to a cue fires its trigger as text, and lets it go when the key comes up", () => {
  tree.at = {
    "/godot/trigger/7A/kind": node("key"),
    "/godot/trigger/7A/key": node("F2"),
    "/godot/trigger/7A/enabled": node(true),
  };

  key({ key: "F2", code: "F2" });
  fire("keyup", { code: "F2" });

  assert.deepEqual(packets, [
    { address: "/godot/cmd/trigger/fire", args: [["s", "7A"]] },
    { address: "/godot/cmd/trigger/release", args: [["s", "7A"]] },
  ]);
});

test("Ctrl+C copies what is picked, and Ctrl+V pastes it after the anchor, typed as the table says", () => {
  tree.at = {
    "/godot/cue/A/parent": node("L1"),
    "/godot/list/L1/order": node("A B C"),
    "/godot/document/clipboard": node("<Cues/>"),
  };
  selection.picked = "A";
  selection.chosen = ["A", "B"];

  key({ key: "c", code: "KeyC", ctrlKey: true });
  key({ key: "v", code: "KeyV", ctrlKey: true });

  assert.deepEqual(packets, [
    { address: "/godot/cmd/document/copy", args: [["s", "A B"]] },
    { address: "/godot/cmd/document/paste", args: [["s", "L1"], ["i", 1], ["s", "<Cues/>"]] },
  ]);
});

test("F leaves out a picked cue that has gone, and flags the others (audit 2026-12-26, B168)", () => {
  tree.at = { "/godot/cue/A/kind": node("memo"), "/godot/cue/C/kind": node("memo") };
  selection.picked = "A";
  selection.chosen = ["A", "GONE", "C"];

  key({ key: "f", code: "KeyF" });

  assert.deepEqual(packets, [{
    address: "/godot/cmd/node/setMany",
    args: [["s", "/godot/cue/A/flagged"], ["s", "true"], ["s", "/godot/cue/C/flagged"], ["s", "true"]],
  }]);
});

test("F flags every picked cue in one node.setMany, its addresses and words as text", () => {
  tree.at = { "/godot/cue/A/kind": node("memo"), "/godot/cue/B/kind": node("memo"), "/godot/cue/B/flagged": node(true) };
  selection.picked = "A";
  selection.chosen = ["A", "B"];

  key({ key: "f", code: "KeyF" });

  assert.deepEqual(packets, [{
    address: "/godot/cmd/node/setMany",
    args: [["s", "/godot/cue/A/flagged"], ["s", "true"]],
  }]);
});

test("a field over several picked cues is one node.setMany - one step of undo - and a field of one cue a node.set", () => {
  const all = element("INPUT", "text", {
    validity: {},
    dataset: { set: "/godot/cue/A/preWait", all: "/godot/cue/A/preWait /godot/cue/B/preWait", time: "yes" },
  });
  all.value = "2,5";

  fire("change", { target: all });

  assert.deepEqual(packets, [{
    address: "/godot/cmd/node/setMany",
    args: [["s", "/godot/cue/A/preWait"], ["s", "2.5"], ["s", "/godot/cue/B/preWait"], ["s", "2.5"]],
  }]);

  packets.length = 0;

  const one = element("INPUT", "text", { validity: {}, dataset: { set: "/godot/cue/A/name" } });
  one.value = "Thunder";

  fire("change", { target: one });

  assert.deepEqual(packets, [{ address: "/godot/cue/A/name", args: [["s", "Thunder"]] }]);
});

test("Esc in a seek box sends no seek: a second typed and abandoned moves no cue, and Enter still does", () => {
  /*  A browser fires `change` as a box whose text was edited loses the focus,
      which is what Esc makes it do. */
  const seek = element("INPUT", "text", { dataset: { seek: "RUN00001", time: "yes" } });
  seek.blur = function () {
    this.blurred++;
    if (document.activeElement === this) document.activeElement = body;
    if (this.value !== "") fire("change", { target: this });
  };
  seek.value = "30";
  document.activeElement = seek;

  escape();

  assert.deepEqual(packets, [], "nothing is sent");
  assert.equal(seek.value, "", "and the box is emptied, so a later blur sends nothing either");

  //  Typed and committed, it seeks.
  seek.value = "30";
  seek.blur = function () { this.blurred++; };
  fire("change", { target: seek });

  assert.equal(packets.length, 1);
  assert.equal(packets[0].address, "/godot/cmd/run/seek");
  assert.deepEqual(packets[0].args, [["s", "RUN00001"], ["d", 30]]);
});

/*  THE NUMBERS' BOXES (proofread 2026-12-28, W12): text boxes that say what
    they hold, their keys and their comma the page's own to read. */
const level = (value, extra = {}) => element("INPUT", "text",
  { value, dataset: { set: "/godot/cue/A/level", number: "yes", ...extra } });

const LEVEL = { VALUE: [-3.5], TYPE: "d", RANGE: [{ MIN: -120, MAX: 12 }], UNIT: ["dB"] };
const sentTo = () => packets.map((p) => [p.address, ...p.args.map((a) => a[1])]);

test("-3,5 in a level is -3.5 sent and the reader's own sign shown; what is no number is sent and not wiped", () => {
  const atFirst = reader.sign;

  try {
    for (const [sign, shown] of [[".", "-3.5"], [",", "-3,5"]]) {
      packets.length = 0;
      reader.sign = sign;
      const box = level("-3,5", { dirty: "yes", before: "0" });

      fire("change", { target: box });
      assert.deepEqual(sentTo(), [["/godot/cue/A/level", "-3.5"]]);
      assert.equal(box.value, shown, "how it was read, at once");
      assert.equal(box.dataset.sent, shown);

      fire("change", { target: box });
      assert.equal(packets.length, 1, "told of the same value again as the focus leaves, nothing is written twice");
    }
  }
  finally { reader.sign = atFirst; }

  packets.length = 0;
  const box = level("-3,5 or so", { dirty: "yes", before: "0" });
  fire("change", { target: box });
  fire("focusout", { target: box });
  assert.deepEqual(sentTo(), [["/godot/cue/A/level", "-3,5 or so"]], "refused by the engine, whose banner says why");
  assert.equal(box.value, "-3,5 or so");
});

test("a seek is a time as any other: its comma and its clock are read, and what is no time is said and not sent", () => {
  const seek = (value) => fire("change", { target: element("INPUT", "text", { value, dataset: { seek: "RUN00001", time: "yes" } }) });

  seek("12,5"); seek("1:02"); seek("90s"); seek("");
  assert.deepEqual(sentTo(), [12.5, 62, 90].map((s) => ["/godot/cmd/run/seek", "RUN00001", s]));

  packets.length = 0;
  const { target } = seek("-3");
  assert.deepEqual(packets, []);
  assert.equal(target.value, "-3", "the box keeps what was typed");
  assert.match(silence.words(performance.now()), /NOT SENT: seek to “-3”/);
});

test("the arrows step a number in its box, within its range, each step written; a box that says mixed is left alone", () => {
  tree.at = { "/godot/cue/A/level": LEVEL };
  const atFirst = reader.sign;
  reader.sign = ",";

  try {
    const box = level("-3,5");
    document.activeElement = box;

    const up = key({ key: "ArrowUp", code: "ArrowUp" });
    assert.equal(up.defaultPrevented, true);
    assert.equal(box.value, "-2,5");

    key({ key: "ArrowDown", code: "ArrowDown" });
    key({ key: "ArrowDown", code: "ArrowDown", repeat: true });
    assert.deepEqual(sentTo().map((one) => one[1]), ["-2.5", "-3.5", "-4.5"]);

    packets.length = 0;
    box.value = "11,5";
    key({ key: "ArrowUp", code: "ArrowUp" });
    key({ key: "ArrowUp", code: "ArrowUp" });
    assert.deepEqual(sentTo().map((one) => one[1]), ["12"], "up to its most, and nothing sent for a step that is none");

    packets.length = 0;
    for (const text of ["", "1e"]) {
      box.value = text;
      key({ key: "ArrowUp", code: "ArrowUp" });
      assert.equal(box.value, text);
    }
    assert.deepEqual(packets, [], "and never the standby");
  }
  finally { reader.sign = atFirst; }
});

test("Space in a number's or a time's box is GO, after what was typed in it; in a name's it is a space", () => {
  const space = (fields = {}) => key({ key: " ", code: "Space", keyCode: 32, ...fields });

  for (const [box, wrote] of [[level("-20", { dirty: "yes", before: "0" }), ["/godot/cue/A/level", "-20"]],
                              [element("INPUT", "text", { value: "2,5", dataset: { set: "/godot/cue/A/preWait", time: "yes", dirty: "yes" } }),
                               ["/godot/cue/A/preWait", "2.5"]]]) {
    packets.length = 0;
    document.activeElement = box;

    assert.equal(space().defaultPrevented, true, "no space is typed");
    assert.deepEqual(sentTo(), [wrote, ["/godot/cmd/go"]], "the cue starts at the value just typed for it");
    assert.equal(document.activeElement, box);

    space({ repeat: true });
    fire("change", { target: box });
    assert.equal(packets.length, 2, "held, or left afterwards, nothing more");

    space();
    assert.deepEqual(sentTo().slice(2), [["/godot/cmd/go"]], "nothing new typed: the GO alone");
  }

  packets.length = 0;
  const name = element("INPUT", "text", { value: "Big", dataset: { set: "/godot/cue/A/name", dirty: "yes" } });
  document.activeElement = name;
  assert.equal(space().defaultPrevented, false);
  assert.deepEqual(packets, []);
});

test("a digit typed in a number's box is a digit, though a cue is bound to that key", () => {
  tree.at = { "/godot/trigger/7A/kind": node("key"), "/godot/trigger/7A/key": node("5"), "/godot/trigger/7A/enabled": node(true) };

  document.activeElement = level("-3");
  for (const [k, code] of [["5", "Digit5"], [",", "Comma"], ["-", "Minus"], ["f", "KeyF"]])
    assert.equal(key({ key: k, code }).defaultPrevented, false, k);
  assert.deepEqual(packets, []);

  document.activeElement = body;
  key({ key: "5", code: "Digit5" });
  assert.deepEqual(sentTo(), [["/godot/cmd/trigger/fire", "7A"]], "and outside a box it is the cue's");
  fire("keyup", { code: "Digit5" });
});

test("a number dragged starts from what its box says in the reader's sign, and is sent with a point", () => {
  tree.at = { "/godot/cue/A/level": LEVEL };
  const atFirst = reader.sign;
  reader.sign = ",";

  try {
    const box = level("-3,5", {});
    box.closest = (what) => (/^input\[.*\]\[data-set\]$/.test(what) ? box : null);
    box.getBoundingClientRect = () => ({ left: 0, right: 100, top: 0, bottom: 20 });
    box.setPointerCapture = () => {};

    const pointer = (kind, x) => fire(kind, { target: box, pointerId: 3, pointerType: "touch", button: 0, clientX: x, clientY: 10, preventDefault() {} });

    pointer("pointerdown", 50); pointer("pointermove", 70); pointer("pointerup", 70);

    assert.deepEqual(sentTo(), [["/godot/cmd/node/touch", "/godot/cue/A/level"],
                                ["/godot/cue/A/level", "3.6"],
                                ["/godot/cmd/node/release", "/godot/cue/A/level"]], "20 px up the fader's travel from -3.5");
    assert.equal(box.value, "3,6");
    assert.equal(box.dataset.sent, "3,6");
  }
  finally { reader.sign = atFirst; }
});

//  Proofread 2026-12-28, W5: a mouse leaves the focus on the button it pressed.
test("Enter held on a button is one press: its repeats are kept from the browser, which clicks at each", () => {
  const enter = (fields = {}) => key({ key: "Enter", code: "Enter", keyCode: 13, ...fields });

  document.activeElement = element("BUTTON", "submit");
  assert.equal(enter().defaultPrevented, false, "the press itself is the button's");
  assert.equal(enter({ repeat: true }).defaultPrevented, true);
  assert.equal(enter({ code: "NumpadEnter", repeat: true }).defaultPrevented, true);

  document.activeElement = element("INPUT", "text");
  assert.equal(enter({ repeat: true }).defaultPrevented, false);
  assert.deepEqual(packets, []);
});

//  Proofread 2026-12-28, W7: a browser takes nothing on a closed socket, and says nothing.
test("a stop or a GO on a closed socket is said not to have gone", (t) => {
  t.mock.timers.enable({ apis: ["setTimeout"] });

  FakeSocket.last.onclose();
  escape();
  assert.deepEqual(packets, []);
  assert.match(silence.words(performance.now()), /NOT SENT: stop all/);

  key({ key: " ", code: "Space", keyCode: 32 });
  assert.match(silence.words(performance.now()), /NOT SENT: GO/);

  t.mock.timers.tick(700);
  key({ key: " ", code: "Space", keyCode: 32 });
  assert.deepEqual(packets, [], "a new one still being reached");

  FakeSocket.last.onopen();
  FakeSocket.last.readyState = 2;
  key({ key: " ", code: "Space", keyCode: 32 });
  assert.deepEqual(packets, [], "one on its way down");

  FakeSocket.last.readyState = 1;
  key({ key: " ", code: "Space", keyCode: 32 });
  assert.deepEqual(packets.map((p) => p.address), ["/godot/cmd/go"]);
});

test("Space held is one GO: the keyboard's repeats are kept from the page and send nothing (audit 2026-12-24, A49)", () => {
  const space = (fields = {}) => key({ key: " ", code: "Space", keyCode: 32, ...fields });

  const first = space();
  assert.equal(first.defaultPrevented, true);

  const sent = packets.map((p) => p.address);
  assert.deepEqual(sent, ["/godot/cmd/go"], "the press is a GO");

  for (let n = 0; n < 5; n++) {
    const again = space({ repeat: true });
    assert.equal(again.defaultPrevented, true, "a repeat still never scrolls the page");
  }

  assert.deepEqual(packets.map((p) => p.address), ["/godot/cmd/go"], "the repeats send nothing");

  space();
  assert.deepEqual(packets.map((p) => p.address), ["/godot/cmd/go", "/godot/cmd/go"],
                   "let go and pressed again, it is the next GO");
});

test("a second typed in a seek box goes before the GO on Space, and is not sent again when the box is left (audit 2027-01-02, C42)", () => {
  const seek = element("INPUT", "text", { value: "", dataset: { seek: "RUN00001", time: "yes" } });
  document.activeElement = seek;
  seek.value = "1:30";
  fire("input", { target: seek });
  key({ key: " ", code: "Space" });

  assert.equal(packets.length, 2);
  assert.deepEqual([packets[0].address, ...packets[0].args.map((a) => a[1])], ["/godot/cmd/run/seek", "RUN00001", 90]);
  assert.match(packets[1].address, /\/go$/, "and the GO after it");

  packets.length = 0;
  fire("change", { target: seek });
  assert.deepEqual(packets, [], "left later, it sends nothing");

  //  Typed again, though the same, it is asked for again.
  fire("input", { target: seek });
  fire("change", { target: seek });
  assert.equal(packets.length, 1);
});

test("F8 and F9 are Pause and Doh! with a box open, which stays as it is, and not while a word is composed (audit 2027-01-02, C43)", () => {
  for (const code of ["F8", "F9"])
    for (const box of [level("-20", { dirty: "yes", before: "0" }), element("INPUT", "text", { value: "The en", dataset: { set: "/godot/cue/A/name", dirty: "yes" } })]) {
      packets.length = 0;
      document.activeElement = box;
      const typed = box.value;
      const pressed = key({ key: code, code });

      assert.equal(pressed.defaultPrevented, true);
      assert.equal(packets.length, 1, code + " sends its one command");
      assert.match(packets[0].address, code === "F8" ? /pauseAll|playAll/ : /doh/i);
      assert.equal(box.value, typed);
      assert.equal(document.activeElement, box, "the box keeps the keyboard");

      packets.length = 0;
      key({ key: code, code, isComposing: true });
      assert.deepEqual(packets, []);
    }

  document.activeElement = body;
});

test("a panel that kept the keyboard when its box went takes a space and an F for nothing, and Esc lets go of it (audit 2027-01-02, C40)", () => {
  const pane = element("DIV", undefined, { dataset: { keepsTheKeys: "yes" } });
  document.activeElement = pane;
  key({ key: " ", code: "Space" });
  key({ key: "f", code: "KeyF" });
  assert.deepEqual(packets, []);

  escape();
  assert.equal(pane.blurred, 1);
  assert.deepEqual(packets, [], "and stops nothing");
  document.activeElement = body;
});

test("a panel whose number's box went leaves Space the GO it was, and takes the rest (audit 2027-01-02, C40)", () => {
  const pane = element("DIV", undefined, { dataset: { keepsTheKeys: "but space" } });
  document.activeElement = pane;
  key({ key: "f", code: "KeyF" });
  key({ key: "ArrowDown", code: "ArrowDown" });
  assert.deepEqual(packets, []);

  key({ key: " ", code: "Space" });
  assert.equal(packets.length, 1);
  assert.match(packets[0].address, /\/go$/);
  document.activeElement = body;
});

test("a box given back half typed after a redraw is written as it is left, or at Enter, once, and not at Esc (audit 2027-01-02, C40)", () => {
  const givenBack = () => element("INPUT", "text", { value: "The end of", dataset: { set: "/godot/cue/A/name", dirty: "yes", givenBack: "yes", before: "Act" } });

  for (const how of ["left", "Enter", "Esc", "put back by hand"]) {
    packets.length = 0;
    const box = givenBack();
    document.activeElement = box;

    if (how === "Enter") {
      key({ key: "Enter", code: "Enter" });
      fire("change", { target: box });                 // should the browser say it too
    }
    else if (how === "Esc") escape();
    else if (how === "put back by hand") box.value = "Act";

    fire("focusout", { target: box });

    assert.deepEqual(packets.map((one) => [one.address, ...one.args.map((arg) => arg[1])]),
                     how === "left" || how === "Enter" ? [["/godot/cue/A/name", "The end of"]] : [], how);
    assert.notEqual(box.dataset.dirty, "yes");
  }

  document.activeElement = body;
});

test("F9 is Doh!, once a key-down, as it is in the window (audit 2026-12-24, A74)", () => {
  const f9 = (fields = {}) => key({ key: "F9", code: "F9", keyCode: 120, ...fields });

  const first = f9();
  assert.equal(first.defaultPrevented, true);
  assert.equal(packets.length, 1, "the press sends one command");

  const sent = packets[0].address;
  assert.match(sent, /doh/i, "and it is Doh!'s: " + sent);

  f9({ repeat: true });
  f9({ repeat: true });
  assert.equal(packets.length, 1, "a held key's repeats send nothing");

  f9();
  assert.deepEqual(packets.map((p) => p.address), [sent, sent], "pressed again, it is another");
});

test("the line under GO says whether Space is GO where the keyboard is (audit 2027-01-02, C40)", async () => {
  const { hintFor } = await import("../../clients/console/gestures/keys.js");
  const input = (dataset) => ({ tagName: "INPUT", type: "text", dataset });

  assert.equal(hintFor({ tagName: "BODY" }), "");
  assert.match(hintFor(input({ number: "yes" })), /space still GO/);
  assert.match(hintFor(input({ time: "yes" })), /space still GO/);
  assert.match(hintFor(input({ set: "/godot/cue/A/name" })), /space is not GO/);
  assert.match(hintFor({ tagName: "SELECT", dataset: {} }), /menu.*space is not GO/);
  assert.match(hintFor({ tagName: "DIV", dataset: { keepsTheKeys: "yes" } }), /has gone.*space is not GO/);
  assert.match(hintFor({ tagName: "DIV", dataset: { keepsTheKeys: "but space" } }), /has gone.*space still GO/);
});

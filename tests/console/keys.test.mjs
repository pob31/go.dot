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

const { openSocket } = await import("../../clients/console/plumbing/link.js");
const { loadTable } = await import("../../clients/console/gestures/table.js");
const { tree } = await import("../../clients/console/plumbing/tree.js");
const { selection } = await import("../../clients/console/model/selection.js");

await import("../../clients/console/model/index.js");
await import("../../clients/console/gestures/keys.js");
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
const realNow = Date.now;

beforeEach(() => {
  packets.length = 0;
  clock += 10_000;
  Date.now = () => clock;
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

  Date.now = realNow;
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
  const seek = element("INPUT", "number", { dataset: { seek: "RUN00001" } });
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

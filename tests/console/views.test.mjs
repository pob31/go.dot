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

/*  THE MARKUP THAT DECIDES SOMETHING, taken on its own.

    A cue row's time cell asks the tree whether the attribute exists and whether
    anybody may write it, and answers with a box, a reading or nothing. A run
    row's state is a mark for the two words a busy pane is full of and the word
    itself for the six it is not. A list's rows are a flat run of keyed strings
    in which a group's header and footer have to read as frames - a head, the
    rows of the section hanging on one rail, an end - with no wrapper element,
    because the reconciler models one flat list and nothing else. All of those
    are decisions rather than decoration, and all of them are a string this file
    can read. */

import { test } from "node:test";
import assert from "node:assert/strict";

import { installDocument } from "./fake-dom.mjs";

installDocument();

const { tree } = await import("../../clients/console/plumbing/tree.js");
const { timeCell, listRows, cueSheet } = await import("../../clients/console/views/didi.js");
const { runRows, stateMark, offersSeek, sceneClock, pillsOf, runSheet, spanOf, scrubbable, through } = await import("../../clients/console/views/gogo.js");
const { selection } = await import("../../clients/console/model/selection.js");
const { folded } = await import("../../clients/console/model/remember.js");
const { reader } = await import("../../clients/console/model/number.js");

//  A number's box is written in the reader's decimal sign, so it is said here and not asked of this machine.
reader.sign = ".";

/*  The two indexes a cue row asks for are model/index.js's, built once per
    reply out of every trigger and every slot. This file is about what a row
    SAYS, so they are stubbed rather than imported: a fixture that had to
    publish a slot and a trigger before it could draw a header would be a
    fixture about the wrong thing. */
tree.overlaps = () => new Map();
tree.triggersOf = () => [];

function serve(nodes) {
  tree.at = {};
  for (const node of nodes) tree.at[node.FULL_PATH] = node;
}

const node = (path, value, access = 3) =>
  ({ FULL_PATH: path, TYPE: "d", ACCESS: access, VALUE: [value],
     DESCRIPTION: "How long it takes. Zero is a jump." });

test("a time column is a box where the value is a decision", () => {
  serve([node("/godot/cue/A/preWait", 1.5)]);

  const cell = timeCell("A", "preWait");

  assert.match(cell, /<input /);
  assert.match(cell, /data-set="\/godot\/cue\/A\/preWait"/);
  assert.match(cell, /value="1.5"/);
  assert.match(cell, /data-blank-zero="yes"/);

  /*  The box's own sentence is the parameter table's, so the column head's one
      word can be asked. */
  assert.match(cell, /title="preWait — How long it takes"/);
});

test("a nought is an empty box, whether anybody may write it or not", () => {
  /*  One column, one spelling of nothing. A writable nought shows blank
      because a column of noughts is noise; a read-only nought - a media cue
      whose file could not be read, so its length is unknown - would otherwise
      read as "0.0", which is a length rather than an absence. */
  serve([node("/godot/cue/A/preWait", 0), node("/godot/cue/B/duration", 0, 1)]);

  assert.match(timeCell("A", "preWait"), /value=""/);
  assert.equal(timeCell("B", "duration").includes("0.0"), false);
});

test("a duration nobody may write is a reading, and one no cue carries is nothing", () => {
  serve([node("/godot/cue/A/duration", 30.25, 1)]);

  const reading = timeCell("A", "duration");

  assert.equal(reading.includes("<input"), false);
  assert.match(reading, /class="when ro"/);
  assert.match(reading, />30.3</);      // one decimal, as a length is read

  /*  A memo has no duration node at all: an empty cell, and never a box that
      would write to an address the show does not have. */
  assert.equal(timeCell("A", "postWait"), '<div class="when"></div>');
});

test("a media cue's length is read at its own speed, and at nought it is for ever", () => {
  /*  Namespace draft §22.5: `duration` stays the file's, and the column says
      how long the cue sounds. */
  serve([node("/godot/cue/A/duration", 30, 1), node("/godot/cue/A/rate", 2),
         node("/godot/cue/B/duration", 30, 1), node("/godot/cue/B/rate", 0),
         node("/godot/cue/C/duration", 30, 1), node("/godot/cue/C/rate", 1)]);

  assert.match(timeCell("A", "duration"), />15.0</);
  assert.match(timeCell("B", "duration"), />∞</);
  assert.match(timeCell("C", "duration"), />30.0</);

  //  Backwards it lasts as long, as the window's list says (proofread 2026-12-28, W6).
  tree.at["/godot/cue/A/rate"].VALUE = [-2];
  assert.match(timeCell("A", "duration"), />15.0</);
});

test("what is left of a sound is ahead of its playhead, which backwards is what is below it", () => {
  //  Proofread 2026-12-28, W6: a sound at speed -1 said nothing left as it started, and more and more as it went.
  const left = (rate, position) => {
    serve([node("/godot/cue/C1/duration", 45, 1), node("/godot/run/R1/rate", rate, 1), node("/godot/run/R1/position", position, 1),
           { FULL_PATH: "/godot/run/order", TYPE: "s", ACCESS: 1, VALUE: ["R1"] },
           { FULL_PATH: "/godot/run/R1/cue", TYPE: "s", ACCESS: 1, VALUE: ["C1"] },
           { FULL_PATH: "/godot/run/R1/kind", TYPE: "s", ACCESS: 1, VALUE: ["media"] },
           { FULL_PATH: "/godot/run/R1/state", TYPE: "s", ACCESS: 1, VALUE: ["playing"] }]);
    const said = /<span>−([^<]+) left<\/span>/.exec(runRows()[0].html);
    return said && said[1];
  };

  assert.equal(left(1, 5), "40.0s");
  assert.equal(left(2, 5), "20.0s");
  assert.equal(left(-1, 44.9), "44.9s", "at its start");
  assert.equal(left(-1, 5), "5.0s", "near its end");
  assert.equal(left(-0.5, 5), "10.0s");
  assert.equal(left(0, 5), null, "standing still, nothing is ever left");
});

test("a run says playing and armed as marks, and every other state as its word", () => {
  const playing = stateMark("playing");
  const armed = stateMark("armed");

  /*  TWO SHAPES BEFORE TWO COLOURS (§4.8): a filled triangle and a ring, so
      the two are told apart in a photograph of the screen. */
  assert.match(playing, /▶/);
  assert.match(armed, /○/);
  assert.notEqual(playing.replace("playing", ""), armed.replace("armed", ""));

  /*  The word is never lost: it is the mark's title and its label. */
  assert.match(playing, /title="playing"/);
  assert.match(playing, /aria-label="playing"/);
  assert.match(playing, /data-s="playing"/);

  /*  And the six an operator has to read rather than recognise keep theirs. */
  for (const state of ["waiting", "preparing", "postWait", "stopping", "failed", "done"]) {
    const said = stateMark(state);

    assert.match(said, new RegExp(">" + state + "<"));
    assert.equal(said.includes("mark"), false);
  }
});

test("a run offers the seek box where the engine says a seek would move it, and nowhere else", () => {
  /*  K9 (2026-10-02, namespace draft §23.18). The row worked it out from the
      cue: every timeline and every sequence that advances by itself - a
      looping one before its first round, one in its header, a sampler bank -
      where the engine moved nothing. It reads `run/seekable` now. */
  const run = (id, kind, state, seekable) => [
    { FULL_PATH: "/godot/run/" + id + "/kind", TYPE: "s", ACCESS: 1, VALUE: [kind] },
    { FULL_PATH: "/godot/run/" + id + "/state", TYPE: "s", ACCESS: 1, VALUE: [state] },
    { FULL_PATH: "/godot/run/" + id + "/cue", TYPE: "s", ACCESS: 1, VALUE: ["C" + id] },
    { FULL_PATH: "/godot/run/" + id + "/seekable", TYPE: "T", ACCESS: 1, VALUE: [seekable] },
  ];
  const cue = (id, mode, advance) => [
    { FULL_PATH: "/godot/cue/C" + id + "/mode", TYPE: "s", ACCESS: 3, VALUE: [mode] },
    { FULL_PATH: "/godot/cue/C" + id + "/advance", TYPE: "s", ACCESS: 3, VALUE: [advance] },
  ];

  serve([
    ...run("TIMED", "group", "playing", true), ...cue("TIMED", "timeline", "manual"),
    ...run("LOOPS", "group", "playing", false), ...cue("LOOPS", "timeline", "manual"),
    ...run("BANK", "group", "playing", false), ...cue("BANK", "sampler", "auto"),
    ...run("ACT", "group", "playing", false), ...cue("ACT", "sequence", "manual"),
    ...run("FILE", "media", "playing", true),
    ...run("WAIT", "media", "waiting", true),
  ]);

  assert.equal(offersSeek("TIMED"), true);
  assert.equal(offersSeek("LOOPS"), false);     // a timeline the engine cannot place a second in yet
  assert.equal(offersSeek("BANK"), false);      // a sampler bank, which the console used to offer
  assert.equal(offersSeek("ACT"), false);
  assert.equal(offersSeek("FILE"), true);
  assert.equal(offersSeek("WAIT"), false);      // no head to move before it plays
});

test("a running scene's row has a clock, the second its seek box means", () => {
  /*  K9's review (2026-10-03, namespace draft §23.18). The box takes the
      scene's own second - since it started, across its rounds - and the row
      said "round 2 of 3" and no second at all, so the number typed had nothing
      on screen to be read against. The clock is the run's `position`, which is
      what the desktop's head is drawn at. */
  const node = (path, type, value) => ({ FULL_PATH: path, TYPE: type, ACCESS: 1, VALUE: [value] });

  serve([
    node("/godot/run/S/kind", "s", "group"), node("/godot/run/S/state", "s", "playing"),
    node("/godot/run/S/position", "d", 12.34),
    node("/godot/run/W/kind", "s", "group"), node("/godot/run/W/state", "s", "waiting"),
    node("/godot/run/W/position", "d", 0),
    node("/godot/run/F/kind", "s", "media"), node("/godot/run/F/state", "s", "playing"),
    node("/godot/run/F/position", "d", 3),
  ]);

  assert.equal(sceneClock("S"), "at 12.3s");
  assert.equal(sceneClock("W"), "");      // not started: no clock to read
  assert.equal(sceneClock("F"), "");      // a file's row says its own, against its length
});

test("a group's round is its pills, and a run's sheet offers its stops, the kill last (namespace draft 75)", () => {
  const node = (path, type, value) => ({ FULL_PATH: path, TYPE: type, ACCESS: 1, VALUE: [value] });

  serve([
    node("/godot/run/G/kind", "s", "group"), node("/godot/run/G/state", "s", "playing"),
    node("/godot/run/G/cue", "s", "GRP"), node("/godot/run/G/round", "s", "B A"),
    node("/godot/run/G/pruned", "s", "D"), node("/godot/run/G/children", "s", "R1 R2"),
    node("/godot/cue/GRP/order", "s", "A B C D"),
    node("/godot/cue/A/number", "s", "1"), node("/godot/cue/A/name", "s", "Wind"),
    node("/godot/cue/B/name", "s", "Rain"), node("/godot/cue/C/name", "s", "Hail"), node("/godot/cue/D/name", "s", "Snow"),
    node("/godot/run/R1/cue", "s", "B"), node("/godot/run/R1/state", "s", "done"),
    node("/godot/run/R2/cue", "s", "A"), node("/godot/run/R2/state", "s", "playing"),
    node("/godot/run/M/kind", "s", "media"), node("/godot/run/M/state", "s", "playing"),
    node("/godot/run/M/cue", "s", "A"), node("/godot/run/M/range", "i", 0),
    node("/godot/run/M/strip", "s", "STRP0001"), node("/godot/run/M/solo", "T", true),
    node("/godot/run/O/kind", "s", "media"), node("/godot/run/O/state", "s", "done"), node("/godot/run/O/cue", "s", "C"),
  ]);

  //  The round in its order, each by its latest run; then out of this round; then skipped until the group ends.
  assert.deepEqual(pillsOf("G").map((p) => p.cue + ":" + p.state), ["B:played", "A:playing", "C:out", "D:pruned"]);
  assert.equal(pillsOf("G")[1].number, "1");
  assert.deepEqual(pillsOf("M"), []);

  const sent = [];
  const send = (name, args) => sent.push(name + " " + args.join(" "));

  //  A group: its three stops, then the kill of it and the two under it, with air before.
  const group = runSheet("G", send);
  assert.deepEqual(group.actions.map((a) => a.words), [
    "Stop now - its footer runs", "Stop after this member", "Stop after this round",
    "Kill it and everything under it (2) - no footer"]);
  assert.equal(group.actions[3].air, true);
  group.actions.forEach((a) => a.run());
  assert.deepEqual(sent, ["stop-run G hard", "stop-run G afterMember", "stop-run G afterIteration", "kill G"]);

  //  A sampler clip in a slice: advance, and its solo let go.
  const clip = runSheet("M", send);
  assert.deepEqual(clip.actions.map((a) => a.words), [
    "Stop now - its footer runs", "Advance to the next slice", "Release the solo", "Kill now - no footer"]);
  sent.length = 0;
  clip.actions[2].run();
  assert.deepEqual(sent, ["solo M false"]);

  //  A run that is over says so and offers nothing.
  assert.deepEqual(runSheet("O", send).actions, []);
  assert.match(runSheet("O", send).sub, /Over/);
});

test("a run's strip spans its file or its scene's round, and its head is where it plays (namespace draft 75)", () => {
  const node = (path, type, value) => ({ FULL_PATH: path, TYPE: type, ACCESS: 1, VALUE: [value] });

  serve([
    node("/godot/run/F/kind", "s", "media"), node("/godot/run/F/state", "s", "playing"), node("/godot/run/F/seekable", "T", true),
    node("/godot/run/F/cue", "s", "C"), node("/godot/cue/C/duration", "d", 10), node("/godot/run/F/position", "d", 2.5),
    node("/godot/run/S/kind", "s", "group"), node("/godot/run/S/state", "s", "playing"), node("/godot/run/S/seekable", "T", true),
    node("/godot/run/S/roundFrom", "d", 4), node("/godot/run/S/roundLength", "d", 8), node("/godot/run/S/position", "d", 6),
    node("/godot/run/U/kind", "s", "media"), node("/godot/run/U/state", "s", "playing"), node("/godot/run/U/seekable", "T", true),
    node("/godot/run/U/cue", "s", "N"),
  ]);

  assert.deepEqual(spanOf("F"), [0, 10]);
  assert.equal(through("F"), 0.25);
  assert.deepEqual(spanOf("S"), [4, 12]);
  assert.equal(through("S"), 0.25);
  assert.equal(scrubbable("F"), true);
  assert.equal(scrubbable("S"), true);
  assert.equal(spanOf("U"), null);              // a file nobody measured has no strip to drag
  assert.equal(scrubbable("U"), false);
});

test("a cue's sheet fires it, parks the standby on it and flags it, a long press away (namespace draft 75)", () => {
  const node = (path, type, value) => ({ FULL_PATH: path, TYPE: type, ACCESS: 3, VALUE: [value] });

  serve([node("/godot/cue/Q/number", "s", "12"), node("/godot/cue/Q/name", "s", "Door"),
         node("/godot/cue/Q/flagged", "T", true)]);

  const sent = [];
  const sheet = cueSheet("Q", (name, args) => sent.push(name + " " + args.join(" ")));

  assert.equal(sheet.title, "12  Door");
  assert.deepEqual(sheet.actions.map((a) => a.words),
                   ["Fire now - the standby stays where it is", "Park the standby here", "Unflag"]);
  sheet.actions.forEach((a) => a.run());
  assert.deepEqual(sent, ["fire Q", "park Q", "flag /godot/cue/Q/flagged false"]);
});

test("the inspector keeps decisions and folds away what the engine says back", async () => {
  const { decided } = await import("../../clients/console/views/inspector.js");

  /*  §4.10's line, read off the node rather than off a list of names: a value
      anybody may write is a decision, a read-only one is derived. ACCESS 3 is
      read-write, 1 is read-only. */
  assert.equal(decided({ node: { ACCESS: 3 } }), true);
  assert.equal(decided({ node: { ACCESS: 2 } }), true);
  assert.equal(decided({ node: { ACCESS: 1 } }), false);
  assert.equal(decided({ node: { ACCESS: 0 } }), false);

  /*  The rows the author named - a cue's identity and structure, a media
      cue's hash - are all read-only, so all of them fold away by themselves. */
  for (const name of ["index", "kind", "parent", "role", "prepare", "hash", "cue"]) {
    assert.equal(decided({ name, node: { ACCESS: 1 } }), false, name + " is not a decision");
  }
});

test("a box somebody types in is given back after the panel is made again, and one whose row has gone leaves the keyboard with the panel (audit 2027-01-02, C40)", async () => {
  const { boxHeldIn, giveBoxBack } = await import("../../clients/console/views/inspector.js");

  const box = (set, extra = {}) => ({
    tagName: "INPUT", value: "", dataset: { set }, selectionStart: 0, selectionEnd: 0, focused: 0,
    focus() { this.focused += 1; this.dataset.before = this.value; },
    setSelectionRange(from, to) { this.selectionStart = from; this.selectionEnd = to; },
    ...extra,
  });
  const panel = (boxes) => ({
    dataset: {}, focused: 0, heard: {},
    contains: (one) => boxes.includes(one),
    querySelectorAll: () => boxes,
    addEventListener(name, fn) { this.heard[name] = fn; },
    focus() { this.focused += 1; },
  });

  const name = box("/godot/cue/A/name", { value: "The end", dataset: { set: "/godot/cue/A/name", dirty: "yes", before: "Act" }, selectionStart: 3, selectionEnd: 7 });
  const held = boxHeldIn(panel([name]), name);
  assert.equal(held.value, "The end");

  const again = [box("/godot/cue/A/mode", { tagName: "SELECT" }), box("/godot/cue/A/name", { value: "Act" })];
  giveBoxBack(panel(again), held, {});
  assert.equal(again[1].focused, 1);
  assert.equal(again[1].value, "The end");
  assert.equal(again[1].dataset.dirty, "yes");
  assert.equal(again[1].dataset.before, "Act", "and Esc still goes back to what it said");
  assert.deepEqual([again[1].selectionStart, again[1].selectionEnd], [3, 7]);

  //  Nothing typed yet: the keyboard back, and what the engine says now.
  const idle = boxHeldIn(panel([name]), { ...name, dataset: { set: name.dataset.set } });
  assert.equal(idle, null, "not one of this panel's");
  name.dataset.dirty = "";
  const fresh = [box("/godot/cue/A/name", { value: "Act two" })];
  giveBoxBack(panel(fresh), boxHeldIn(panel([name]), name), {});
  assert.equal(fresh[0].value, "Act two");
  assert.equal(fresh[0].focused, 1);

  //  A number's, whose Space was GO.
  const level = box("/godot/cue/A/level", { value: "-6", dataset: { set: "/godot/cue/A/level", number: "yes" } });
  const without = panel([]);
  giveBoxBack(without, boxHeldIn(panel([level]), level), {});
  assert.equal(without.dataset.keepsTheKeys, "but space");

  const emptied = panel([]);
  giveBoxBack(emptied, held, {});
  assert.equal(emptied.focused, 1);
  assert.equal(emptied.dataset.keepsTheKeys, "yes");
  emptied.heard.focusout();
  assert.equal(emptied.dataset.keepsTheKeys, undefined, "until the next click");

  //  Left where it is when the panel was not made again.
  const standing = panel([name]);
  giveBoxBack(standing, held, name);
  assert.equal(standing.focused, 0);
});

test("the inspector puts a cue's fields in the order somebody works through them", async () => {
  const { blockOf, headingOf, inWorkingOrder } =
    await import("../../clients/console/views/inspector.js");

  const field = (name) => ({ owner: "cue", name, node: { ACCESS: 3 } });
  const ordered = (names, kind) => names.map(field).sort(inWorkingOrder(kind)).map((f) => f.name);

  /*  TIME READS AS TIME: what happens before, how long, what happens after -
      which alphabetical order gets exactly backwards. */
  assert.deepEqual(ordered(["postWait", "duration", "preWait"], "fade"),
                   ["preWait", "duration", "postWait"]);

  /*  A GROUP'S THREE WORDS TOGETHER (author, 2026-09-16): what kind of group,
      how it moves, how a round is ordered - and the round's own numbers after
      them, rather than scattered between them by the alphabet. */
  assert.deepEqual(ordered(["seed", "advance", "loops", "mode", "play", "selection"], "group"),
                   ["mode", "advance", "selection", "play", "loops", "seed"]);

  /*  A fade says what it moves, where to, and how. */
  assert.deepEqual(ordered(["points", "curve", "level", "target"], "fade"),
                   ["target", "level", "curve", "points"]);
  // The shape, what a parametric or custom one needs, the falling side, the law (namespace draft 158).
  assert.deepEqual(ordered(["law", "fallShape", "points", "curveShape", "fallCurve", "curve", "curveIntensity",
                            "fallIntensity"], "fade"),
                   ["curve", "curveIntensity", "curveShape", "fallCurve", "fallIntensity", "fallShape", "law", "points"]);

  /*  PHASE 6'S ROWS WHERE THE WINDOW PUTS THEM (model/Inspector.cpp's table,
      the same list): a sampler member's after everything a media cue has, in
      the order a press happens; `takeover` beside the `mode` that makes it a
      question and a group's DCA last; a fade's DCA beside the other thing it
      can move; and the short name under the name it shortens. */
  assert.deepEqual(ordered(["releaseFade", "pressure", "dca", "velocityFloor", "release",
                            "initialLevel", "velocity", "secondPress", "level", "file"], "media"),
                   ["file", "level", "dca", "initialLevel", "release", "secondPress", "velocity",
                    "velocityFloor", "pressure", "releaseFade"]);
  assert.deepEqual(ordered(["dca", "advance", "takeover", "mode"], "group"),
                   ["mode", "takeover", "advance", "dca"]);
  assert.deepEqual(ordered(["level", "dca", "target"], "fade"), ["target", "dca", "level"]);

  /*  A SEQUENCE'S JOIN after how it advances, its length and curve after it
      (namespace draft 69), and the menu in the author's words over the stored ones. */
  assert.deepEqual(ordered(["selection", "joinCurve", "advance", "join", "joinLength"], "group"),
                   ["advance", "join", "joinLength", "joinCurve", "selection"]);
  const { wordFor } = await import("../../clients/console/views/inspector.js");
  assert.equal(wordFor("join", "letPlay"), "Let play");
  assert.equal(wordFor("join", "crossfade"), "Crossfade");
  assert.equal(wordFor("selection", "shuffle"), "shuffle");
  // A cue's delay (namespace draft 70): after its speed, in words.
  assert.deepEqual(ordered(["delayBy", "rateMode", "delay", "rate"], "media"),
                   ["rate", "rateMode", "delay", "delayBy"]);
  assert.deepEqual(ordered(["delayBy", "delay", "rate"], "video"), ["rate", "delay", "delayBy"]);
  assert.equal(wordFor("delay", "picture"), "Picture");
  assert.equal(wordFor("delay", "none"), "None");

  /*  WHAT A DCA MARK CARRIES straight after the DCA (namespace draft §50). */
  assert.deepEqual(ordered(["initialLevel", "dcaOffset", "dcaCurve", "dca"], "media"),
                   ["dca", "dcaCurve", "dcaOffset", "initialLevel"]);
  assert.deepEqual(ordered(["dcaOffset", "videoInsert", "dcaCurve", "dca", "opacity"], "video"),
                   ["opacity", "dca", "dcaCurve", "dcaOffset", "videoInsert"]);
  assert.deepEqual(ordered(["dcaOffset", "dca", "dcaCurve", "mode"], "group"),
                   ["mode", "dca", "dcaCurve", "dcaOffset"]);
  assert.deepEqual(ordered(["colour", "shortName", "number", "name"], "media"),
                   ["number", "name", "shortName", "colour"]);

  /*  And the whole panel, in blocks: what it is, when, what it does, how it
      sits in the list. */
  assert.deepEqual(
    ordered(["preset", "target", "name", "postWait", "enabled", "number", "preWait", "level"], "fade"),
    ["number", "name", "preWait", "postWait", "target", "level", "enabled", "preset"]);

  /*  A row nobody named still appears, at the end of the block it falls in,
      so a new one in the parameter table cannot go missing. */
  assert.deepEqual(ordered(["zebra", "enabled", "aardvark"], "memo"),
                   ["enabled", "aardvark", "zebra"]);

  /*  The headings: none over the cue itself, the kind's own word over its own
      rows, and the two words the page uses for the rest. */
  assert.equal(headingOf(blockOf(field("name"), "fade"), "fade"), null);
  assert.equal(headingOf(blockOf(field("preWait"), "fade"), "fade"), "when");
  assert.equal(headingOf(blockOf(field("curve"), "fade"), "fade"), "fade");
  assert.equal(headingOf(blockOf(field("mode"), "group"), "group"), "group");
  assert.equal(headingOf(blockOf(field("preset"), "fade"), "fade"), "in the list");
});


/*  THE PANEL OVER SEVERAL CUES, from here to the rows.

    THE TWO PURE FUNCTIONS FIRST. Everything the panel does over a selection is
    one of them: which rows it can offer at all is `intersect`, and what each row
    says is `agree`. inspector.js exports them for exactly this, and the edges
    they have are the ones a panel fixture would never think to build - no lists
    at all, a name in every list but the last, two values that are the same text
    and not the same JavaScript. */

const { intersect, agree, renderInspector } =
  await import("../../clients/console/views/inspector.js");

test("what several cues have in common is every name all of them carry, once", () => {
  /*  NOTHING CHOSEN IS NOTHING IN COMMON, which is not the same answer as
      everything: the panel asks this before it knows what it is showing, and a
      walk that answered "every name" to no lists would offer boxes writing to
      addresses no cue has. */
  assert.deepEqual(intersect([]), []);

  /*  One list is that list, unchanged. The ordinary panel - one cue, which is
      what the page spends its life in - must not become a different panel
      because the code that serves four now runs beside it. */
  assert.deepEqual(intersect([["name", "level"]]), ["name", "level"]);

  /*  IN EVERY LIST, AND THE LAST ONE IS A LIST. This is the case a walk that
      compared the first list against the second alone would pass: `level` is in
      two of the three, and offering it would draw one box whose commit writes
      two cues and is refused by the third - part of the show changed, with
      nothing on screen saying which part. */
  assert.deepEqual(intersect([["name", "level"], ["name", "level"], ["name"]]), ["name"]);

  /*  And two cues with nothing in common are a panel with no rows rather than
      an error: choosing a fade and a memo together is an ordinary mistake, and
      §3.5 says the honest answer is sometimes very little. */
  assert.deepEqual(intersect([["level"], ["curve"]]), []);

  /*  A NAME TWICE IS ANSWERED ONCE. Two owner words can publish the same word
      for one cue, and two identical rows under one label would be two boxes
      writing to different addresses, with no way for a reader to tell which of
      them took. */
  assert.deepEqual(intersect([["name", "name", "level"], ["name", "level"]]),
                   ["name", "level"]);

  /*  IN THE FIRST LIST'S ORDER. The sort that follows in `sharedFields` is
      total, so this is not what arranges the panel today; it is what the
      function promises, and the one thing about its answer a caller could not
      otherwise predict. */
  assert.deepEqual(intersect([["level", "name"], ["name", "level"]]), ["level", "name"]);
});

test("values agree when they read the same, and one that differs is one too many", () => {
  /*  Nothing and one thing agree with themselves. The same control asks this
      over one cue as over four, and a panel that said `mixed` about a cue on
      its own would be telling a reader their one cue disagreed with itself. */
  assert.equal(agree([]), true);
  assert.equal(agree(["Wash up"]), true);

  assert.equal(agree(["Wash up", "Wash up"]), true);
  assert.equal(agree(["Wash up", "Wash down"]), false);

  /*  AND THE LAST ONE COUNTS AS WELL. A comparison of the first two would call
      four cues agreed because the two the reader happened to click first were,
      and then show one cue's value as though it were all of theirs. */
  assert.equal(agree([1, 1, 2]), false);
  assert.equal(agree([1, 2, 1]), false);

  /*  THE SAME TEXT IS THE SAME VALUE, though `1` and `"1"` are not the same
      JavaScript. These values come out of JSON: a parameter can answer with a
      number for one cue and with the text a commit put there for the next, and
      a box draws both as `1`. Compared strictly, the panel would blank the box
      and say `mixed` about two cues that hold the same thing - and the next
      keystroke would write over a cue nobody meant to touch. */
  assert.equal(agree([1, "1"]), true);
  assert.equal(agree([true, "true"]), true);

  /*  A NOUGHT IS NOT AN ABSENCE, which is the other way one comparison can go
      wrong: a cue that waits for nothing and a node with nothing to say do not
      agree, and a panel that called them agreed would show a wait of 0 for a
      cue whose answer has not arrived. */
  assert.equal(agree([0, ""]), false);
});

/*  ENOUGH OF A DOCUMENT FOR THE PANEL TO BE ASKED WHAT IT SAYS.

    Most of the panel is markup and can be read as a string. The word `mixed`
    cannot: `sayMixed` puts it on the controls AFTER they are drawn, because
    whether four cues agree is a live question - another client, or this panel's
    own second and third writes, can bring four values together or take them
    apart while it stands open. So the pane the inspector draws into has to hand
    those controls back afterwards.

    This is the least that does that. Every tag becomes an object carrying the
    attributes it was written with, `data-*` under `dataset` as a browser puts
    them, and the three selectors the inspector actually uses. It is not a DOM
    and does not try to be one (tests/console/fake-dom.mjs says the same of
    itself); what it is for is the answers a reader gets that are nowhere in the
    markup - a box whose placeholder became a word, a tick box whose third state
    is a shape with the word written beside it, a menu parked on an option
    nobody is allowed to choose.

    `[^>]*` for the attributes is safe for the reason the row reader below is:
    every title the panel writes goes through `esc`, so no `>` can hide inside
    one. An unknown selector throws rather than answering nothing, because a
    stand-in that quietly returned no elements would make every case here pass
    for no reason whatever. */
const camel = (name) => name.replace(/-([a-z])/g, (_, letter) => letter.toUpperCase());

function readPanel(html) {
  const tags = /<([a-zA-Z]+)([^>]*)>([^<]*)/g;
  const found = [];
  let menu = null;
  let tag;

  while ((tag = tags.exec(html))) {
    const pairs = /([a-zA-Z-]+)="([^"]*)"/g;
    const element = { tagName: tag[1].toUpperCase(), dataset: {}, textContent: tag[3] };
    let pair;

    while ((pair = pairs.exec(tag[2]))) {
      if (pair[1].indexOf("data-") === 0) element.dataset[camel(pair[1].slice(5))] = pair[2];
      else element[pair[1]] = pair[2];
    }

    /*  The attributes written with no value - `checked`, `selected`,
        `disabled`, `hidden` - read as `true`, which is what a browser hands
        back and what `sayMixed` writes over. */
    for (const word of ["checked", "selected", "disabled", "hidden"]) {
      if (new RegExp("(^|\\s)" + word + "(\\s|$)")
            .test(tag[2].replace(/([a-zA-Z-]+)="([^"]*)"/g, " "))) element[word] = true;
    }

    if (element.tagName === "SELECT") {
      element.options = [];
      element.selectedIndex = 0;
      menu = element;
    } else if (element.tagName === "OPTION" && menu) {
      if (element.selected) menu.selectedIndex = menu.options.length;
      menu.options.push(element);
    }

    /*  `nextElementSibling` is the next tag in the markup. Rough, and exact for
        the one place the panel asks for it: the word beside a tick box is
        written immediately after the box. */
    if (found.length) found[found.length - 1].nextElementSibling = element;

    found.push(element);
  }

  return found;
}

function inspectPane() {
  const pane = {
    dataset: {},

    /*  HOW MANY TIMES THE PANEL WAS REBUILT, which is a rule of its own: the
        poll arrives up to ten times a second, and a panel rebuilt on each one
        takes the cursor out of the box somebody is typing in. */
    builds: 0,
    markup: "",
    parsed: null,

    get innerHTML() { return this.markup; },
    set innerHTML(html) { this.markup = html; this.parsed = null; this.builds += 1; },

    querySelectorAll(selector) {
      const asked = /^\[data-([a-z-]+)\]$/.exec(selector);

      if (!asked) throw new Error("this stand-in cannot answer " + selector);

      if (!this.parsed) this.parsed = readPanel(this.markup);

      const key = camel(asked[1]);

      return this.parsed.filter((element) => element.dataset[key] !== undefined);
    },
  };

  document.getElementById = (id) => (id === "inspect" ? pane : null);

  return pane;
}

/*  The panel, drawn over a chosen set and anchored on the first of them, which
    is what a shift-click down a list leaves.

    THE ANCHOR IS WRITTEN FIRST AND THE SET AFTER IT, and that order is not
    arbitrary: `selection.picked` is an accessor that re-derives the set, so
    assigning it takes the selection back to one row (model/selection.js). A
    fixture written the other way round would be a fixture about one cue,
    claiming to be about four. */
function drawPanel(chosen) {
  const pane = inspectPane();

  selection.picked = chosen[0];
  selection.chosen = chosen.slice();

  renderInspector();

  return pane;
}

/*  A field of the panel by the address it stands for, whatever shape its
    control turned out to be - a box, a menu, a tick box or a reading. */
const controlAt = (pane, address) =>
  pane.querySelectorAll("[data-all]")
      .find((one) => one.dataset.set === address || one.dataset.read === address);

/*  A field is offered when its label is on the panel, which is the one thing
    every control shape has in common. */
const offers = (html, name) => new RegExp(">" + name + "</label>").test(html);

/*  A parameter as the engine publishes one for a cue: ACCESS 1 is read-only, 3
    is read-write, and a list of `vals` is what makes a row a menu. */
function attr(id, name, value, type = "s", access = 3, vals) {
  const said = { FULL_PATH: "/godot/cue/" + id + "/" + name, TYPE: type, ACCESS: access,
                 VALUE: [value] };

  if (vals) said.RANGE = [{ VALS: vals }];

  return said;
}

const CURVES = ["linear", "log", "sine"];

/*  A LITTLE SHOW: two fades and a stop. The fades carry `level`, which the stop
    does not; the stop carries `verb`, which the fades do not - so each kind has
    a field the other lacks, in BOTH directions, which is the only way to ask an
    intersection an honest question. What differs between the two fades is said
    by the caller, because that is what each case below is about. */
function serveShow(a = {}, b = {}) {
  const fade = (id, said) => [
    attr(id, "kind", "fade", "s", 1),
    attr(id, "name", said.name || "Wash up", "s", said.access === undefined ? 3 : said.access),
    attr(id, "target", "dim." + id),
    attr(id, "level", 0.5, "d"),
    attr(id, "enabled", said.enabled !== false, said.enabled === false ? "F" : "T"),
    attr(id, "curve", said.curve || "linear", "s", 3, CURVES),
  ];

  serve(fade("A1", a).concat(fade("A2", b), [
    attr("B7", "kind", "stop", "s", 1),
    attr("B7", "name", "Kill it"),
    attr("B7", "target", "dim.9"),
    attr("B7", "verb", "fade"),
    attr("B7", "enabled", true, "T"),
    attr("B7", "curve", "linear", "s", 3, CURVES),
  ]));
}

test("two cues of a kind offer that kind's fields, and each row stands for both", () => {
  serveShow({ name: "Wash up" }, { name: "Wash down" });

  const pane = drawPanel(["A1", "A2"]);

  for (const name of ["name", "target", "level", "curve", "enabled"]) {
    assert.equal(offers(pane.innerHTML, name), true, name + " is offered over two fades");
  }

  /*  ONE ROW, EVERY ADDRESS IT STANDS FOR. `data-set` is the first of them,
      which gestures/fields.js commits under all the rules it already keeps -
      what Escape takes back, what the in-flight mark says - and `data-all` is
      every one of them, which fields.js writes together as one `node.setMany`.
      A row that carried only the first would edit one cue while looking like
      it had edited two. */
  const target = controlAt(pane, "/godot/cue/A1/target");

  assert.equal(target.dataset.set, "/godot/cue/A1/target");
  assert.equal(target.dataset.all, "/godot/cue/A1/target /godot/cue/A2/target");

  /*  AND ONE CUE IS THE PANEL THE PAGE HAS ALWAYS DRAWN, which is the other
      half of the same rule and the half that is easy to lose: `chosen.length >
      1` is one character away from sending every ordinary click down the road
      built for four. The head names the cue rather than counting it, nothing
      stands for anything else, and the delete button is the one that deletes
      the cue in front of you - all three, because the absence of `data-all`
      alone would still be true of a one-cue panel drawn the wrong way. */
  const alone = drawPanel(["A1"]).innerHTML;

  assert.match(alone, /<span class="text">Wash up<\/span>/, "the head names the cue");
  assert.equal(alone.includes("data-all"), false);
  assert.equal(alone.includes("data-delete-all"), false);
});

test("two kinds offer what they share, and a field only one of them has is not drawn", () => {
  serveShow();

  /*  BOTH WAYS ROUND. The names are walked from the FIRST list, so a fade's
      `level` can only be dropped by asking the stop, and a stop's `verb` can
      only be dropped by asking the fade: one order alone would pass with half
      the rule missing. */
  for (const order of [["A1", "B7"], ["B7", "A1"]]) {
    const html = drawPanel(order).innerHTML;
    const said = order[0] === "A1" ? "fade + stop" : "stop + fade";

    assert.equal(offers(html, "target"), true, "what both kinds carry is offered");
    assert.equal(offers(html, "curve"), true);

    assert.equal(offers(html, "level"), false, "a fade's level is not offered beside a stop");
    assert.equal(offers(html, "verb"), false, "nor a stop's verb beside a fade");

    /*  And no control writes to one either, label or no label: a box aimed at
        an address the other cue does not have is a commit that is refused for
        half the selection. */
    assert.equal(html.includes("/level"), false);
    assert.equal(html.includes("/verb"), false);

    /*  THE BLOCK WEARS BOTH WORDS. Naming only the first kind would tell a
        reader they were editing fades while a stop was among them, which is
        exactly the misunderstanding a bulk edit must not leave anybody in. */
    assert.ok(html.includes(">" + said + "<"), "the kinds' block is headed " + said);
  }
});

test("a value they agree on is shown, and one they do not is the word mixed", () => {
  /*  §4.8 IS THE POINT OF THIS ONE. A box blanked and left blank says nothing
      about why; the word in it is what tells a reader that four cues disagree
      rather than that four cues are empty. `level` is the control case: the
      same panel, the same shape of row, values that agree - and it shows them,
      so the word is not simply what this panel says about everything. */
  serveShow({ name: "Wash up" }, { name: "Wash down" });

  const pane = drawPanel(["A1", "A2"]);
  const name = controlAt(pane, "/godot/cue/A1/name");
  const level = controlAt(pane, "/godot/cue/A1/level");

  assert.equal(name.placeholder, "mixed");
  assert.equal(name.value, "");

  assert.equal(level.value, "0.5");
  assert.ok(!level.placeholder, "a field they agree on says its value and nothing else");
});

test("a tick box and a menu say the word too, neither having a shape that could", () => {
  /*  THE TWO CONTROLS §4.8 IS HARDEST ON. A tick box's third state is a dash in
      a box - a shape with no word - so the word goes beside it; a menu showing
      one cue's answer over four cues is a quiet lie, so the word is an option
      of its own, disabled because "mixed" is not a value any parameter takes.
      Both are easy to lose to a tidy-up that trusted `indeterminate` and a
      selected option to speak for themselves. */
  serveShow({ enabled: true, curve: "linear" }, { enabled: false, curve: "sine" });

  const pane = drawPanel(["A1", "A2"]);
  const box = controlAt(pane, "/godot/cue/A1/enabled");
  const word = box.nextElementSibling;

  assert.equal(box.type, "checkbox");
  assert.equal(box.indeterminate, true);
  assert.equal(word.textContent, "mixed");
  assert.equal(word.hidden, false, "the word beside it is shown, the shape not being enough");

  const menu = controlAt(pane, "/godot/cue/A1/curve");

  assert.equal(menu.tagName, "SELECT");
  assert.equal(menu.options[menu.selectedIndex].textContent, "mixed");
  assert.equal(menu.options[menu.selectedIndex].disabled, true, "nobody can ask for mixed");

  /*  AND NEITHER SAYS IT WHEN THEY AGREE, which is what makes the two above
      about the answer rather than about the markup: the word is written into
      every menu and beside every tick box of a panel over many, hidden or
      unselected, and `sayMixed` is the only thing that shows it. */
  serveShow({ enabled: true, curve: "linear" }, { enabled: true, curve: "linear" });

  const same = drawPanel(["A1", "A2"]);
  const agreed = controlAt(same, "/godot/cue/A1/enabled");

  assert.equal(agreed.indeterminate, false);
  assert.equal(agreed.nextElementSibling.hidden, true);

  const settled = controlAt(same, "/godot/cue/A1/curve");

  assert.equal(settled.options[settled.selectedIndex].textContent, "linear");
});

test("read-only for any of them is read-only for all, and says mixed as a reading", () => {
  /*  THE SECOND CUE'S ANSWER IS THE ONE THAT DECIDES IT. A row's shape - its
      type, its range, its sentence - is taken from the FIRST of the chosen, so
      a `decided` that asked only that node would draw a box here and be right
      about the cue it asked. A box that wrote to one cue and was refused for
      the other is the worst of both answers: half the selection changed, with
      nothing on screen saying which half. */
  serveShow({ name: "Wash up", access: 3 }, { name: "Wash down", access: 1 });

  const pane = drawPanel(["A1", "A2"]);
  const html = pane.innerHTML;
  const fold = html.indexOf("<details");

  assert.ok(fold > 0, "the panel has a fold for what nobody decided");
  assert.equal(offers(html.slice(0, fold), "name"), false, "the name is not among the decisions");
  assert.equal(offers(html.slice(fold), "name"), true, "it is a reading behind the fold");
  assert.equal(html.includes('data-set="/godot/cue/A1/name"'), false, "and there is no box");

  const reading = controlAt(pane, "/godot/cue/A1/name");

  assert.equal(reading.tagName, "DIV");
  assert.equal(reading.dataset.all, "/godot/cue/A1/name /godot/cue/A2/name");

  /*  A READING IS KEPT HONEST TOO: showing the first cue's name over two cues
      that hold different ones would be the same lie a box would tell. */
  assert.equal(reading.textContent, "mixed");

  /*  AND WITH BOTH WRITABLE THE SAME FIELD IS A BOX, which is what makes the
      case above about the other cue's access rather than about this field. */
  serveShow({ name: "Wash up" }, { name: "Wash down" });

  assert.equal(controlAt(drawPanel(["A1", "A2"]), "/godot/cue/A1/name").tagName, "INPUT");
});

test("the panel says how many cues it is showing, and of what", () => {
  serveShow();

  /*  HOW MANY ANSWERS THE FIRST QUESTION AND THE TALLY ANSWERS THE SECOND: the
      tally is what tells a reader why they are being offered the rows they are
      rather than a fade's whole list. Both are asked at two sizes, because a
      panel that said "3 cues" from a constant would pass a case asked once. */
  assert.match(drawPanel(["A1", "A2", "B7"]).innerHTML, /<span class="text">3 cues<\/span>/);
  assert.ok(drawPanel(["A1", "A2", "B7"]).innerHTML.includes("2 fade · 1 stop"));

  assert.match(drawPanel(["A1", "B7"]).innerHTML, /<span class="text">2 cues<\/span>/);
  assert.ok(drawPanel(["A1", "B7"]).innerHTML.includes("1 fade · 1 stop"));
});

test("mixed is said into the panel that stands, rather than by rebuilding it", () => {
  /*  WHAT IS MIXED IS NOT PART OF THE PANEL'S SHAPE. Agreement is a live
      question - another client renames one of four cues while the panel is
      open - and the answer arrives on the poll, ten times a second. If saying
      it meant rebuilding the panel, the cursor would leave the box somebody was
      typing in every time a value moved anywhere in the selection; if it were
      written into the markup once, the panel would go on showing one name for
      two cues that no longer share it. */
  serveShow({ name: "Wash up" }, { name: "Wash up" });

  const pane = drawPanel(["A1", "A2"]);
  const name = controlAt(pane, "/godot/cue/A1/name");

  assert.equal(pane.builds, 1);
  assert.equal(name.value, "Wash up");

  tree.at["/godot/cue/A2/name"].VALUE = ["Wash down"];

  renderInspector();

  assert.equal(pane.builds, 1, "the panel that stands is not rebuilt");
  assert.equal(name.value, "", "and the box that stands in it is told");
  assert.equal(name.placeholder, "mixed");
});


/*  THE LIST'S OWN ROWS, from here down.

    `listRows` is the whole of Didi's pane as a keyed list of strings, which is
    what makes the frames testable at all: a header section is a head row, the
    rows it holds, and an end row, all siblings, tied together by a rail drawn
    down the left of each of them. Nothing in that can be seen in a screenshot
    and all of it can be got wrong - an end row emitted before the last row of
    a section (a header cue that is itself an open group puts its children
    after it), a member accidentally inside the frame, a shut section that
    still draws what it is hiding. */

/*  A string leaf as the engine serves one, for the rows rather than for the
    time columns, which want a number and a sentence. */
const leaf = (path, value) => ({ FULL_PATH: path, TYPE: "s", ACCESS: 3, VALUE: [value] });

/*  A LIST AS THE ENGINE PUBLISHES ONE: a group with both sections, a member
    marked `preset` for that group - so one cue is on screen twice, as its own
    row and as the derived line in the header - and a cue after the group, so
    that the frame is seen to close before it. */
function serveList() {
  serve([
    leaf("/godot/list/L/order", "G1 M9"),

    leaf("/godot/cue/G1/kind", "group"),
    leaf("/godot/cue/G1/name", "Act one"),
    leaf("/godot/cue/G1/headerDerived", "D1"),
    leaf("/godot/cue/G1/headerOrder", "H1"),
    leaf("/godot/cue/G1/order", "D1 K1"),
    leaf("/godot/cue/G1/footerOrder", "F1"),

    leaf("/godot/cue/D1/kind", "fade"),
    leaf("/godot/cue/D1/name", "Wash up"),
    leaf("/godot/cue/D1/preset", "G1"),

    leaf("/godot/cue/H1/kind", "fade"),
    leaf("/godot/cue/H1/name", "House to half"),
    leaf("/godot/cue/K1/kind", "memo"),
    leaf("/godot/cue/F1/kind", "stop"),
    leaf("/godot/cue/M9/kind", "memo"),
  ]);
}

const keysOf = (rows) => rows.map((row) => row.key);
const htmlOf = (rows, key) => (rows.find((row) => row.key === key) || {}).html || "";

/*  A row's own element: everything up to the first `>`, which is where its
    attributes are and where the attributes of what it CONTAINS are not. Every
    title in the page goes through `esc`, so no `>` can hide in one. */
const opening = (html) => html.slice(0, html.indexOf(">") + 1);

/*  The rail this row hangs on, as the value of the custom property rather than
    as an exact spelling: the frame is straight when a section's rows and its
    head and its end all name the same one. */
const railOf = (html) => (/--rail:\s*([^;"]+)/.exec(html) || [])[1];

test("a section is a frame: a head that folds it, its rows on a rail, and an end that closes it", () => {
  folded.clear();
  selection.reveal = null;
  serveList();

  const rows = listRows("L", "");

  /*  THE END ROW AFTER THE LAST ROW OF THE SECTION, and the members outside
      both frames. Derived lines come before written header cues because that
      is the order the horizon prepares them in (views/didi.js). */
  assert.deepEqual(keysOf(rows), [
    "cue:G1",
    "band:G1:header", "preset:G1:D1", "cue:H1", "band:G1:header:end",
    "cue:D1", "cue:K1",
    "band:G1:footer", "cue:F1", "band:G1:footer:end",
    "cue:M9",
  ]);

  const head = htmlOf(rows, "band:G1:header");

  assert.match(head, /class="band"/);
  assert.match(head, /data-fold="G1:header"/);
  assert.match(head, /data-shut="no"/);

  /*  A SHAPE AS WELL AS A STATE (§4.8): the twist says open before any colour
      does, and either spelling of the character is the same triangle. */
  assert.match(head, /▼|&#9660;/);

  /*  The word, and how many lines are behind it - the derived line and the
      written cue, which is what the section holds. */
  assert.match(head, /class="word"[^>]*>header</);
  assert.match(head, /class="count"[^>]*>2</);

  /*  And a sentence saying what a header IS, because "header" is a word a
      reader meets before they have been told what it does. */
  assert.match(head, /title="[^"]{12,}"/);

  const rail = railOf(head);

  assert.equal(typeof rail, "string", "the head names the rail its rows hang on");
  assert.match(rail, /16px/, "a group at depth 0 puts its section one indent in");

  for (const key of ["preset:G1:D1", "cue:H1"]) {
    assert.match(opening(htmlOf(rows, key)), /data-in="header"/, key + " is inside the header");
    assert.equal(railOf(htmlOf(rows, key)), rail, key + " hangs on the head's rail");
  }

  const ending = htmlOf(rows, "band:G1:header:end");

  assert.match(ending, /class="band-end"/);
  assert.equal(railOf(ending), rail);

  const footHead = htmlOf(rows, "band:G1:footer");

  assert.match(footHead, /data-fold="G1:footer"/);
  assert.match(footHead, /class="word"[^>]*>footer</);
  assert.match(footHead, /class="count"[^>]*>1</);
  assert.match(opening(htmlOf(rows, "cue:F1")), /data-in="footer"/);
  assert.equal(railOf(htmlOf(rows, "cue:F1")), railOf(footHead));
  assert.equal(railOf(htmlOf(rows, "band:G1:footer:end")), railOf(footHead));

  /*  THE MEMBERS STAY PLAIN, which is the whole point of the frames: what
      delimits a header from what merely follows it is the frame, so a member
      that carried the rail would read as part of the section above it. */
  for (const key of ["cue:D1", "cue:K1", "cue:M9"]) {
    assert.equal(/data-in="/.test(opening(htmlOf(rows, key))), false,
                 key + " is a member and stands outside both frames");
    assert.equal(/--rail:/.test(htmlOf(rows, key)), false, key + " hangs on no rail");
  }
});

test("a shut section says how much it is hiding and draws none of it", () => {
  folded.clear();
  folded.add("G1:header");
  selection.reveal = null;
  serveList();

  const rows = listRows("L", "");

  assert.deepEqual(keysOf(rows), [
    "cue:G1",
    "band:G1:header",
    "cue:D1", "cue:K1",
    "band:G1:footer", "cue:F1", "band:G1:footer:end",
    "cue:M9",
  ]);

  const head = htmlOf(rows, "band:G1:header");

  assert.match(head, /data-shut="yes"/);
  assert.match(head, /▶|&#9654;/);

  /*  THE COUNT IS WHAT A SHUT SECTION SAYS FOR ITSELF. A frame folded to one
      line is a line that has to be worth reading: two, and the reader knows
      whether anything is behind the twist without turning it. */
  assert.match(head, /class="count"[^>]*>2</);
  assert.match(head, /class="word"[^>]*>header</);
});

test("a group's own fold and its sections' folds are different keys", () => {
  /*  Shutting the group takes the whole subtree, sections and all; shutting a
      section leaves the group open. One key each, and a `folded` that could not
      tell them apart would fold a group the moment its header was folded. */
  folded.clear();
  folded.add("G1");
  selection.reveal = null;
  serveList();

  assert.deepEqual(keysOf(listRows("L", "")), ["cue:G1", "cue:M9"]);
});

test("a derived line and the cue it is a view of point at each other", () => {
  folded.clear();
  selection.reveal = null;
  serveList();

  const rows = listRows("L", "");
  const derived = htmlOf(rows, "preset:G1:D1");

  /*  THE LINE GOES TO THE ROW. It still picks the member - there is one object
      and this is a second view of it - and it also says where that object's own
      row is, which is what the author asked for: "I could get the focus of a
      header item with the actual cue". */
  assert.match(opening(derived), /data-pick="D1"/);
  assert.match(opening(derived), /data-reveal="cue:D1"/);

  const member = htmlOf(rows, "cue:D1");

  /*  AND THE ROW GOES TO THE LINE, from the flag and not from the row: picking
      a member is asking about it, and a row that carried the reveal would
      scroll the list away every time anybody clicked one. */
  assert.match(member, /data-reveal="preset:G1:D1"/);
  assert.equal(/data-reveal/.test(opening(member)), false,
               "the reveal is on the flag, not on the row");
  assert.match(member, /class="flag preset/);

  /*  The flag still NAMES the group (§4.8): it is a pointer now, and a pointer
      that had become an icon would say where it goes in shape alone.

      IN ITS OWN TEXT, not merely in its title, which is why this asks for the
      name BETWEEN the flag's tags. `cueName` goes into the title as well, so a
      loose match on the name alone passed with the visible text stripped to a
      bare arrow - which is exactly the failure §4.8 is about. `esc` escapes
      &, <, > and ", so neither character class can run past its own tag. */
  assert.match(member, /class="flag preset[^>]*>[^<]*Act one</,
               "the flag names the group in its own text, not only in its title");
});

/*  AND A MARK THAT GOES NOWHERE IS NOT DRESSED AS A WAY IN.

    `preset` names an ANCESTOR, and a value naming anything else is a `wfg
    validate` warning the engine tolerates rather than refuses - so the group's
    walk never reaches this cue, no derived line is published, and there is no
    row at the far end of the tendril. Clicking it would have unfolded that
    group and its header - throwing away folds the reader had made and now keeps
    across reloads - to show them a section the line is not in.

    The word stays, because somebody decided it (§4.10) and the reader is
    entitled to see what the document says. */
test("a mark naming a header that does not show the cue is a word, not a link", () => {
  folded.clear();
  serveList();

  /*  The same fixture, with the member's mark pointed at a group that does not
      list it: G1's `headerDerived` still says D1 and nothing else. */
  tree.at["/godot/cue/D1/preset"] = leaf("/godot/cue/D1/preset", "G9");
  tree.at["/godot/cue/G9/name"] = leaf("/godot/cue/G9/name", "Somewhere else");

  const member = htmlOf(listRows("L", ""), "cue:D1");

  assert.match(member, /class="flag preset/, "the mark is still drawn");
  assert.match(member, /Somewhere else/, "and still names what the document says");
  assert.equal(/data-reveal/.test(member), false,
               "but it is not a way in, because there is nothing at the far end");
});

test("the reveal is in the markup, and only for as long as it lasts", () => {
  folded.clear();
  serveList();

  /*  IN THE MARKUP AND NOWHERE ELSE. `morph` copies the fresh element's
      attributes onto the live one and removes the ones it lacks, so a class
      put on a row after a render is wiped by the next poll a tenth of a second
      later - the flash has to be drawn, every time, for as long as it lasts. */
  selection.reveal = { key: "cue:D1", until: Date.now() + 1100, scrolled: false };

  const rows = listRows("L", "");

  assert.match(opening(htmlOf(rows, "cue:D1")), /data-flash="yes"/);
  assert.equal(/data-flash="yes"/.test(htmlOf(rows, "cue:K1")), false);

  /*  KEYED BY THE ROW AND NOT BY THE CUE: the same cue is on screen twice, and
      flashing both would tell the reader nothing about where they were sent. */
  assert.equal(/data-flash="yes"/.test(htmlOf(rows, "preset:G1:D1")), false);

  /*  And when it is over it is over: a row left flashing for the rest of the
      show would be a highlight that means nothing. */
  selection.reveal = { key: "cue:D1", until: Date.now() - 1, scrolled: true };

  assert.equal(listRows("L", "").some((row) => /data-flash="yes"/.test(row.html)), false);

  selection.reveal = null;
});

test("the persistent band heads a list, as a frame like the others", () => {
  folded.clear();
  selection.reveal = null;

  serve([
    leaf("/godot/list/L/order", "C1"),
    leaf("/godot/list/L/persistentOrder", "P1 P2"),
    leaf("/godot/cue/C1/kind", "memo"),
    leaf("/godot/cue/P1/kind", "media"),
    leaf("/godot/cue/P2/kind", "media"),
  ]);

  const rows = listRows("L", "");

  /*  FIRST, NOT LAST (author, 2026-09-16: "I would place the persistent
      container towards the top since this is something that runs as soon as the
      show starts"). It sat at the foot because it is not on the path the
      pointer walks; it stands at the head because it is what is already running
      before anybody presses anything. Both remain true, which is why the head's
      own sentence has to carry the second one - asserted below. */
  assert.deepEqual(keysOf(rows),
                   ["band:list:L:persistent", "cue:P1", "cue:P2",
                    "band:list:L:persistent:end", "cue:C1"]);

  const head = htmlOf(rows, "band:list:L:persistent");

  /*  ITS FOLD KEY NAMES THE LIST, not a cue: two lists can both have a
      persistent band, and a key that was only "persistent" would fold both. */
  assert.match(head, /data-fold="list:L:persistent"/);
  assert.match(head, /data-shut="no"/);
  assert.match(head, /class="word"[^>]*>persistent</);
  assert.match(head, /class="count"[^>]*>2</);
  assert.match(head, /title="[^"]{12,}"/);

  const rail = railOf(head);

  /*  AT DEPTH 0: the gutter and the number column, both scaled by the type
      knob, and no indent - these cues sit under the list and not inside
      anything. */
  assert.match(rail, /12px/);
  assert.match(rail, /var\(--type\)/, "the columns it clears are scaled by the type knob");
  assert.equal(/16px/.test(rail), false);

  for (const key of ["cue:P1", "cue:P2"]) {
    assert.match(opening(htmlOf(rows, key)), /data-in="persistent"/);
    assert.equal(railOf(htmlOf(rows, key)), rail);
  }

  folded.add("list:L:persistent");

  const shut = listRows("L", "");

  assert.deepEqual(keysOf(shut), ["band:list:L:persistent", "cue:C1"]);
  assert.match(htmlOf(shut, "band:list:L:persistent"), /data-shut="yes"/);

  folded.clear();
});


/*  AND WHAT THE ROWS SAY ABOUT WHAT IS CHOSEN, which is the last thing in the
    markup that decides something: a set the reader cannot see the edges of is a
    set they are about to delete the wrong end of. */

/*  The selection as a click leaves it: the anchor, then the rest of the set.

    IN THAT ORDER, because `selection.picked` is an accessor that re-derives the
    set - assigning it means that row and no other (model/selection.js). A
    fixture that wrote the set first would have it wiped by the next line and
    would quietly be a fixture about one row. */
function pick(anchor, ...chosen) {
  selection.picked = anchor;

  if (chosen.length) selection.chosen = chosen;
}

test("every chosen row says so, and the anchor alone says where a range measures from", () => {
  folded.clear();
  selection.reveal = null;
  serveList();
  pick("K1", "H1", "K1", "M9");

  const rows = listRows("L", "");

  /*  The attribute's own word, rather than whether it says "yes". A row that
      had stopped drawing the mark at all would look, to a case that only asked
      whether it said "yes", exactly like a row outside the set - so the second
      loop below would pass with the mark gone from every row in the pane. */
  const chosenAt = (key) => (/data-picked="(yes|no)"/.exec(opening(htmlOf(rows, key))) || [])[1];

  /*  EVERY ROW OF THE SET, not only the one clicked last. A range that marked a
      single row would be a selection whose size the reader cannot see, and the
      next things anybody does with a range are drag it and delete it. */
  for (const key of ["cue:H1", "cue:K1", "cue:M9"]) {
    assert.equal(chosenAt(key), "yes", key + " is in the set and says so");
  }

  /*  And the rows outside it say so in the same word, which is what gives the
      stylesheet an ordinary row to write and the reader a row they can tell
      from one the render had not reached. */
  for (const key of ["cue:G1", "cue:D1", "cue:F1", "preset:G1:D1"]) {
    assert.equal(chosenAt(key), "no", key + " is outside the set and says so");
  }

  /*  ONE ANCHOR, on the row the hand is on. It is what tells a reader where the
      next shift-click will measure from - the end that stays put - and what
      every single-cue button on the panel over many is aimed at. It is one line
      of views/didi.js, it changes nothing else on the page if it goes, and the
      selection would go on looking entirely correct without it. */
  assert.deepEqual(rows.filter((row) => /data-anchor="yes"/.test(row.html)).map((row) => row.key),
                   ["cue:K1"]);
});

test("a cue on screen twice is chosen in both of its rows", () => {
  folded.clear();
  selection.reveal = null;
  serveList();
  pick("D1");

  const rows = listRows("L", "");

  /*  ONE OBJECT, TWO VIEWS OF IT: D1's own row among the members, and the
      derived line drawn in the header that gets it ready. A reader who chose
      one and saw the other left plain would be reading the two as different
      cues - which is the misunderstanding the derived line exists to prevent,
      not to cause. The line asks the set by the MEMBER's identifier, so it
      needs no place in the range of its own. */
  for (const key of ["cue:D1", "preset:G1:D1"]) {
    assert.match(opening(htmlOf(rows, key)), /data-picked="yes"/, key + " is chosen");
    assert.match(opening(htmlOf(rows, key)), /data-anchor="yes"/, key + " is drawn as the anchor");
  }

  assert.deepEqual(rows.filter((row) => /data-picked="yes"/.test(row.html)).map((row) => row.key),
                   ["preset:G1:D1", "cue:D1"]);
});

test("a pane beside a model with no set still draws the one row that is picked", () => {
  /*  THE BELT ON THE BRACES, and it is worth a case because losing it fails
      silently: `chosen` is the array this pane turns into a set once per
      render, and a pane that met a model without one would draw a list in which
      nothing is ever marked - no error, no empty pane, just a page that has
      stopped answering the click. */
  folded.clear();
  selection.reveal = null;
  serveList();

  selection.picked = "K1";
  selection.chosen = null;

  const rows = listRows("L", "");

  assert.match(opening(htmlOf(rows, "cue:K1")), /data-picked="yes"/);
  assert.match(opening(htmlOf(rows, "cue:M9")), /data-picked="no"/);

  selection.picked = null;
});

test("a group's row says in a word how it moves, and a sampler group says pads", () => {
  /*  A SAMPLER GROUP IS PLAYED BY HAND (Phase 6), so neither "auto" nor
      "manual" is true of it - and its `advance` is never read, which is why the
      one here says auto and the row still says pads. */
  folded.clear();
  selection.reveal = null;

  serve([
    leaf("/godot/list/L/order", "T1 P1 A1 S1"),
    leaf("/godot/cue/T1/kind", "group"),
    leaf("/godot/cue/T1/mode", "timeline"),
    leaf("/godot/cue/P1/kind", "group"),
    leaf("/godot/cue/P1/mode", "sampler"),
    leaf("/godot/cue/P1/advance", "auto"),
    leaf("/godot/cue/A1/kind", "group"),
    leaf("/godot/cue/A1/advance", "auto"),
    leaf("/godot/cue/S1/kind", "group"),
  ]);

  const rows = listRows("L", "");
  const flagOf = (key) => (/class="flag">([^<]*)</.exec(htmlOf(rows, key)) || [])[1];

  assert.equal(flagOf("cue:T1"), "timeline");
  assert.equal(flagOf("cue:P1"), "pads");
  assert.equal(flagOf("cue:A1"), "auto");
  assert.equal(flagOf("cue:S1"), "manual");
});

/*  HOW READY A CUE IS (namespace draft §48, AAM): a picture read ahead says
    so in its own terms; a file the show does not have is "missing", a sound
    with no voice "no voice" - both warnings, in words, never a colour alone. */
test("a row says how ready its cue is, and what is missing in a word", () => {
  folded.clear();
  selection.reveal = null;
  serve([
    leaf("/godot/list/L/order", "V1 V2 S1 S2"),
    leaf("/godot/cue/V1/kind", "video"),
    leaf("/godot/cue/V1/prepare", "armed"),
    leaf("/godot/cue/V2/kind", "video"),
    leaf("/godot/cue/V2/prepare", "partial"),
    leaf("/godot/cue/V2/prepareError", "media-missing"),
    leaf("/godot/cue/S1/kind", "media"),
    leaf("/godot/cue/S1/prepare", "partial"),
    leaf("/godot/cue/S1/prepareError", "no-track"),
    leaf("/godot/cue/S2/kind", "media"),
    leaf("/godot/cue/S2/prepare", "preparing"),
  ]);

  const rows = listRows("L", "");
  const flag = (key, kind) => (new RegExp('class="flag ' + kind + '" title="([^"]*)">([^<]*)<')
                                 .exec(htmlOf(rows, key)) || []).slice(1);

  assert.deepEqual(flag("cue:V1", "ready"), ["ready: read ahead, GO shows it at once", "armed"]);

  const [missingNote, missingWord] = flag("cue:V2", "warn");
  assert.equal(missingWord, "missing");
  assert.match(missingNote, /show nothing/);

  assert.equal(flag("cue:S1", "warn")[1], "no voice");
  assert.equal(flag("cue:S2", "ready")[1], "preparing");
});

/*  THE RUNNING PANE, TIDIED (namespace draft §144, BIX): a run the tree has
    nothing about is not drawn - it was a ring, a dash and an empty badge - and
    an order list that is only spaces names no run at all. */
test("a run the tree has nothing about draws no row, and a blank order names none", () => {
  serve([
    leaf("/godot/run/order", "R1 R2"),
    leaf("/godot/run/R1/cue", "C1"),
    leaf("/godot/run/R1/state", "playing"),
    leaf("/godot/run/R1/kind", "media"),
    leaf("/godot/cue/C1/name", "The bed"),
  ]);

  const rows = runRows();

  assert.deepEqual(rows.map((row) => row.key), ["run:R1"], "R2 has no rows of its own, so no row");
  assert.match(rows[0].html, /<span class="kind">media<\/span>/);

  serve([leaf("/godot/run/order", "  "), leaf("/godot/run/R3/cue", "")]);
  assert.deepEqual(tree.ids("/godot/run/order"), [], "spaces are not an identifier");
  assert.deepEqual(runRows(), []);

  /*  A run that has a cue node but no kind yet writes no empty badge. */
  serve([leaf("/godot/run/order", "R4"), leaf("/godot/run/R4/cue", "C4")]);
  assert.doesNotMatch(runRows()[0].html, /class="kind"/);
});

test("a seek box says what it is in words", () => {
  serve([
    leaf("/godot/run/order", "R1"),
    leaf("/godot/run/R1/cue", "C1"),
    leaf("/godot/run/R1/state", "playing"),
    leaf("/godot/run/R1/kind", "media"),
    { FULL_PATH: "/godot/run/R1/seekable", TYPE: "T", ACCESS: 1, VALUE: [true] },
  ]);

  assert.match(runRows()[0].html, /<label class="seek-wrap">seek <input [^>]*class="seek"[^>]*> s<\/label>/);

  //  A time as the others are, so its comma is read and Space is still GO in it (proofread 2026-12-28, W12).
  assert.match(runRows()[0].html, /<input type="text" class="seek" data-time="yes" data-seek="R1" inputmode="decimal"/);
});

test("a number in the inspector is a text box that says it is one, in the reader's own sign; a time is a time", () => {
  serve([attr("M1", "kind", "media", "s", 1), attr("M1", "name", "3,5"),
         { ...attr("M1", "level", -3.5, "d"), RANGE: [{ MIN: -120, MAX: 12 }] },
         { ...attr("M1", "channels", 2, "i"), RANGE: [{ MIN: 1 }] },
         { ...attr("M1", "preWait", 2.5, "d"), UNIT: ["s"] }]);
  const drawn = (name) => new RegExp('<input [^>]*data-set="/godot/cue/M1/' + name + '"[^>]*>').exec(drawPanel(["M1"]).innerHTML)[0];

  try {
    for (const [sign, shown] of [[".", "-3.5"], [",", "-3,5"]]) {
      reader.sign = sign;
      assert.match(drawn("level"), /^<input type="text" data-number="yes" inputmode="(decimal|text)"/);
      assert.ok(drawn("level").includes('value="' + shown + '"'), drawn("level"));
    }

    assert.match(drawn("channels"), /data-number="yes" inputmode="decimal".* value="2"/);
    assert.match(drawn("preWait"), /data-time="yes".* value="2.5"/);
    assert.doesNotMatch(drawn("preWait"), /data-number/);
    assert.doesNotMatch(drawn("name"), /data-number|data-time/);
  }
  finally { reader.sign = "."; }
});

/*  WHAT WILL NOT PLAY IS MARKED APART FROM WHAT IS WAITING (BIY): "missing" and
    "no voice" carry `data-problem`, which the stylesheet draws in the failure
    red as the desktop does; "pending" keeps the plain warning. */
test("a problem word is marked as one, and a pending slot is not", () => {
  folded.clear();
  selection.reveal = null;
  serve([
    leaf("/godot/list/L/order", "V2 P1"),
    leaf("/godot/cue/V2/kind", "video"),
    leaf("/godot/cue/V2/prepare", "partial"),
    leaf("/godot/cue/V2/prepareError", "media-missing"),
    leaf("/godot/cue/P1/kind", "media"),
    leaf("/godot/cue/P1/prepare", "pending"),
  ]);

  const rows = listRows("L", "");

  assert.match(htmlOf(rows, "cue:V2"), /<span data-problem="yes" class="flag warn" title="[^"]*">missing</);
  assert.match(htmlOf(rows, "cue:P1"), /<span class="flag warn" title="[^"]*">pending</);
});

/*  A SOUND TRIGGER ON THE PAGE (namespace draft 168, ST.5): its rows after its
    kind, its source a menu of the show's inputs, auxes and outputs, and its
    meter a plain bar with its two levels marked, moved by the poll without
    the panel being rebuilt. "+ sound" is offered where a sound can press. */
const said = (path, value, type = "s", access = 3) => ({ FULL_PATH: path, TYPE: type, ACCESS: access, VALUE: [value] });

function serveSoundTrigger(meter = -18) {
  serve([
    leaf("/godot/list/L/order", "B1 X1"),
    leaf("/godot/cue/B1/kind", "group"),
    leaf("/godot/cue/B1/mode", "sampler"),
    leaf("/godot/cue/B1/parent", "L"),
    leaf("/godot/cue/P1/kind", "group"),
    leaf("/godot/cue/P1/mode", "pool"),
    leaf("/godot/cue/P1/parent", "B1"),
    leaf("/godot/cue/M1/kind", "media"),
    leaf("/godot/cue/M1/parent", "P1"),
    leaf("/godot/cue/X1/kind", "memo"),
    leaf("/godot/cue/X1/parent", "L"),

    leaf("/godot/input/N1/name", "Crowd mic"),
    leaf("/godot/bus/K1/name", "Main"),
    leaf("/godot/slot/order", "A1 R1"),
    leaf("/godot/slot/A1/kind", "rackChannel"),
    leaf("/godot/slot/A1/access", "shared"),
    leaf("/godot/slot/A1/name", "Verb"),
    leaf("/godot/slot/R1/kind", "rackChannel"),
    leaf("/godot/slot/R1/name", "Vocal"),

    said("/godot/trigger/T1/cue", "P1", "s", 1),
    said("/godot/trigger/T1/kind", "sound", "s", 3),
    said("/godot/trigger/T1/enabled", true, "T"),
    said("/godot/trigger/T1/address", ""),
    said("/godot/trigger/T1/source", "N1"),
    said("/godot/trigger/T1/startLevel", -24, "d"),
    said("/godot/trigger/T1/resetLevel", -36, "d"),
    said("/godot/trigger/T1/meter", meter, "d", 1),
  ]);
}

test("a sound trigger's panel: its rows after its kind, its source a menu, its meter a bar with two marks", async () => {
  const { soundSources, onABank } = await import("../../clients/console/views/inspector.js");

  serveSoundTrigger();

  //  Nothing first, then the inputs, the auxes - never a channel that is no aux - and the outputs, by name.
  assert.deepEqual(soundSources("N1"), [
    ["", "nothing"], ["N1", "Crowd mic · input"], ["A1", "Verb · aux"], ["K1", "Main · output"],
  ]);

  //  A source the show has not got is kept, and said to be gone.
  assert.deepEqual(soundSources("ZZ").slice(-1), [["ZZ", "ZZ · not in this show: silent"]]);

  const pane = drawPanel(["T1"]);
  const html = pane.innerHTML;

  //  Its kind and whether it is on, then what it listens to and its two levels.
  const order = ["kind", "enabled", "source", "startLevel", "resetLevel", "address"]
                  .map((name) => html.indexOf(">" + name + "</label>"));
  assert.ok(order.every((at) => at >= 0), "every row is drawn");
  assert.deepEqual(order.slice().sort((a, b) => a - b), order, "in that order");

  //  The source is a menu, the one it listens to chosen.
  assert.match(html, /<select data-set="\/godot\/trigger\/T1\/source"><option value="">nothing<\/option>/);
  assert.match(html, /<option value="N1" selected>Crowd mic · input<\/option>/);

  //  The meter: -18 heard, the start at -24 and the reset at -36, on a scale from -60.
  assert.match(html, /<div class="sound-meter" data-meter="T1">/);
  assert.match(html, /<span class="fill" style="width:60%"><\/span>/);
  assert.match(html, /<span class="over" style="left:60%;width:10\.0%"><\/span>/);
  assert.match(html, /<span class="mark start" style="left:60%" title="presses above -24 dB">/);
  assert.match(html, /<span class="mark reset" style="left:40\.0%" title="ready again below -36 dB">/);

  //  The poll moves the bar, and nothing else: the panel standing is not rebuilt.
  tree.at["/godot/trigger/T1/meter"].VALUE = [-30];
  renderInspector();

  assert.equal(pane.builds, 1);
  const bar = pane.querySelectorAll("[data-meter]")[0];
  assert.match(bar.innerHTML, /<span class="fill" style="width:50%">/);
  assert.equal(/class="over"/.test(bar.innerHTML), false, "under the start, no second shade");

  //  "+ sound" where a sound can press - a pool, a clip of a pool - and not on a cue off any bank.
  assert.equal(onABank("P1"), true);
  assert.equal(onABank("M1"), true);
  assert.equal(onABank("X1"), false);
  assert.equal(onABank("B1"), false);

  assert.match(drawPanel(["P1"]).innerHTML, /data-trigger="sound"/);
  assert.match(drawPanel(["M1"]).innerHTML, /data-trigger="sound"/);
  assert.equal(/data-trigger="sound"/.test(drawPanel(["X1"]).innerHTML), false);
});

/*  A POOL ON THE PAGE (namespace draft 168, P.7): its row says pool, as the
    desktop's list says its mode, with its clips drawn under it as a group's
    members are; its run says how many clips it holds and which plays next,
    and draws no pills; and its inspector greys what a pool is not asked - a
    pool's strip and `earlier` on any other group, a round's rows other than
    its order and seed on a pool - as the desktop's does. */
test("a pool's row says pool with its clips under it, and its run how many and which next (168)", () => {
  folded.clear();
  selection.reveal = null;

  serve([
    leaf("/godot/list/L/order", "B1"),
    leaf("/godot/cue/B1/kind", "group"),
    leaf("/godot/cue/B1/mode", "sampler"),
    leaf("/godot/cue/B1/order", "P1"),
    leaf("/godot/cue/P1/kind", "group"),
    leaf("/godot/cue/P1/mode", "pool"),
    leaf("/godot/cue/P1/name", "Cheers"),
    leaf("/godot/cue/P1/order", "M1 M2 M3"),
    leaf("/godot/cue/M1/kind", "media"),
    leaf("/godot/cue/M1/name", "Cheer one"),
    leaf("/godot/cue/M2/kind", "media"),
    leaf("/godot/cue/M2/name", "Cheer two"),
    leaf("/godot/cue/M3/kind", "media"),
    leaf("/godot/cue/M3/name", "Cheer three"),

    leaf("/godot/run/order", "RB"),
    leaf("/godot/run/RB/cue", "B1"),
    leaf("/godot/run/RB/kind", "group"),
    leaf("/godot/run/RB/state", "playing"),
    leaf("/godot/run/RB/children", "RP"),
    leaf("/godot/run/RP/cue", "P1"),
    leaf("/godot/run/RP/kind", "group"),
    leaf("/godot/run/RP/state", "armed"),
    leaf("/godot/run/RP/parent", "RB"),
    leaf("/godot/run/RP/round", "M2 M3 M1"),
    leaf("/godot/run/RP/children", ""),
  ]);

  const rows = listRows("L", "");
  const flagOf = (key) => (/class="flag">([^<]*)</.exec(htmlOf(rows, key)) || [])[1];

  assert.equal(flagOf("cue:B1"), "pads");
  assert.equal(flagOf("cue:P1"), "pool");
  assert.deepEqual(rows.map((row) => row.key).filter((key) => key.startsWith("cue:")),
                   ["cue:B1", "cue:P1", "cue:M1", "cue:M2", "cue:M3"], "the clips under the pool, in order");
  assert.match(htmlOf(rows, "cue:M1"), /padding-left:32px/, "a level deeper than the pool");

  const runs = runRows();
  const pool = htmlOf(runs, "run:RP");
  assert.match(pool, /<span>3 clips<\/span><span>next: Cheer two<\/span>/);
  assert.doesNotMatch(pool, /class="pills"/, "a pool's round is a readout, not pills to skip");
  assert.deepEqual(pillsOf("RP").map((p) => p.cue), ["M2", "M3", "M1"], "pillsOf itself still reads a round");
});

test("a group's inspector greys what its mode is not asked: a pool's strip elsewhere, a round's rows on a pool (168)",
     async () => {
  const { groupRowApplies } = await import("../../clients/console/views/inspector.js");

  serve([
    said("/godot/cue/P1/kind", "group", "s", 1),
    said("/godot/cue/P1/mode", "pool"),
    said("/godot/cue/P1/name", "Cheers"),
    said("/godot/cue/P1/strip", ""),
    said("/godot/cue/P1/earlier", "playOut"),
    said("/godot/cue/P1/selection", "sequential"),
    said("/godot/cue/P1/seed", 0, "i"),
    said("/godot/cue/P1/loops", 1, "i"),
    said("/godot/cue/P1/takeover", "none"),
    said("/godot/cue/S1/kind", "group", "s", 1),
    said("/godot/cue/S1/mode", "sequence"),
    said("/godot/cue/S1/strip", ""),
    said("/godot/cue/S1/earlier", "playOut"),
    said("/godot/cue/S1/selection", "sequential"),
    said("/godot/cue/S1/loops", 1, "i"),
    said("/godot/cue/B1/kind", "group", "s", 1),
    said("/godot/cue/B1/mode", "sampler"),
    said("/godot/cue/M1/kind", "media", "s", 1),
  ]);

  //  A pool: its strip, earlier, order and seed; not a round's other rows, nor a bank's takeover.
  assert.deepEqual(["strip", "stripNow", "earlier", "selection", "seed", "loops", "advance", "takeover", "name"]
                     .map((name) => groupRowApplies("P1", name)),
                   [true, true, true, true, true, false, false, false, true]);

  //  A sequence: a round's rows, never a pool's strip or earlier.
  assert.deepEqual(["strip", "earlier", "selection", "loops", "takeover"].map((name) => groupRowApplies("S1", name)),
                   [false, false, true, true, false]);

  //  A bank: its takeover, no round, no pool's rows; a cue that is no group, everything.
  assert.deepEqual(["takeover", "selection", "strip"].map((name) => groupRowApplies("B1", name)), [true, false, false]);
  assert.equal(groupRowApplies("M1", "strip"), true);

  //  On the panel: greyed and said so in the title - and on a pool, hidden (the author, 2026-12-15).
  const field = (html, name) =>
    (new RegExp('<div class="field"( data-applies="no")?><label title="([^"]*)">' + name + "</label>").exec(html)
       || []);

  const pool = drawPanel(["P1"]).innerHTML;
  assert.equal(field(pool, "earlier")[1], undefined, "a pool is asked earlier");
  assert.ok(field(pool, "earlier")[0], "and shows it");
  assert.equal(field(pool, "loops")[0], undefined, "its loops are not drawn at all");
  assert.equal(field(pool, "takeover")[0], undefined, "nor a bank's takeover");

  const sequence = drawPanel(["S1"]).innerHTML;
  assert.equal(field(sequence, "earlier")[1], ' data-applies="no"', "a sequence is not asked earlier");
  assert.equal(field(sequence, "strip")[1], ' data-applies="no"');
  assert.equal(field(sequence, "loops")[1], undefined);
});

test("a pool's inspector hides what a pool never uses; every other group keeps it, greyed (168, 2026-12-15)",
     async () => {
  const { groupRowHidden } = await import("../../clients/console/views/inspector.js");

  const rows = ["preWait", "postWait", "quantise", "advance", "join", "joinLength", "joinCurve", "lineUp",
                "play", "loops", "takeover", "timeSource", "at", "chase", "folded", "headerFolded", "footerFolded"];
  const kept = ["name", "notes", "mode", "strip", "earlier", "selection", "seed", "dca", "enabled", "preset"];

  serve([
    said("/godot/cue/P2/kind", "group", "s", 1),
    said("/godot/cue/P2/mode", "pool"),
    said("/godot/cue/P2/name", "Cheers"),
    ...rows.map((name) => said("/godot/cue/P2/" + name, "")),
    ...kept.filter((name) => name !== "name" && name !== "mode").map((name) => said("/godot/cue/P2/" + name, "")),
    said("/godot/cue/S2/kind", "group", "s", 1),
    said("/godot/cue/S2/mode", "sequence"),
    said("/godot/cue/S2/name", "Act"),
    ...rows.map((name) => said("/godot/cue/S2/" + name, "")),
    said("/godot/cue/S2/strip", ""),
    said("/godot/cue/T2/kind", "group", "s", 1),
    said("/godot/cue/T2/mode", "timeline"),
    said("/godot/cue/M2/kind", "media", "s", 1),
  ]);

  //  A pool hides each of them, and none of what it is asked.
  for (const name of rows) assert.equal(groupRowHidden("P2", name), true, "a pool hides " + name);
  for (const name of kept) assert.equal(groupRowHidden("P2", name), false, "a pool keeps " + name);

  //  Every other group, and every other cue, hides nothing.
  for (const name of rows) {
    assert.equal(groupRowHidden("S2", name), false, "a sequence keeps " + name);
    assert.equal(groupRowHidden("T2", name), false, "a timeline keeps " + name);
    assert.equal(groupRowHidden("M2", name), false, "a sound keeps " + name);
  }

  const labelled = (html, name) => new RegExp("<label[^>]*>" + name + "</label>").test(html);

  const pool = drawPanel(["P2"]).innerHTML;
  for (const name of rows) assert.equal(labelled(pool, name), false, "not drawn on a pool: " + name);
  assert.equal(labelled(pool, "earlier"), true);
  assert.equal(labelled(pool, "seed"), true);

  //  A sequence still draws them - the round's live, the pool's strip greyed.
  const sequence = drawPanel(["S2"]).innerHTML;
  for (const name of ["preWait", "loops", "join", "lineUp", "takeover"]) {
    assert.equal(labelled(sequence, name), true, "drawn on a sequence: " + name);
  }
  assert.match(sequence, /<div class="field" data-applies="no"><label[^>]*>strip<\/label>/);
});

/*  WHAT THE PAGE DID NOT SAY OR OFFER (audit 2026-12-24, A76; namespace draft
    §190): a movie's and a timecode cue's time, a timecode cue's seek, and a
    send into an aux. */
test("a movie's row says where its playhead is against its file; a picture, with no length, says nothing", () => {
  serve([
    leaf("/godot/run/order", "R1 R2"),
    leaf("/godot/run/R1/cue", "V1"),
    leaf("/godot/run/R1/state", "playing"),
    leaf("/godot/run/R1/kind", "video"),
    node("/godot/run/R1/position", 12.5, 1),
    node("/godot/cue/V1/duration", 60, 1),
    leaf("/godot/run/R2/cue", "V2"),
    leaf("/godot/run/R2/state", "playing"),
    leaf("/godot/run/R2/kind", "video"),
    node("/godot/run/R2/position", 3, 1),
    node("/godot/cue/V2/duration", 0, 1),
  ]);

  const [movie, picture] = runRows().map((row) => row.html);

  assert.match(movie, /<span>at [^<]+ of [^<]+<\/span>/, "the playhead, against the file's length");
  assert.doesNotMatch(movie, / left<\/span>/, "no time left: whether it plays ranges the tree does not say");
  assert.doesNotMatch(picture, /<span>at /, "a picture has no second to be at");
});

test("a timecode cue's row says its code and what is left of its length, and offers the seek the engine honours", () => {
  const code = (id, cue, length) => [
    leaf("/godot/run/" + id + "/cue", cue),
    leaf("/godot/run/" + id + "/state", "playing"),
    leaf("/godot/run/" + id + "/kind", "timecode"),
    leaf("/godot/run/" + id + "/timecode", "01:00:12:05"),
    node("/godot/run/" + id + "/position", 12.2, 1),
    { FULL_PATH: "/godot/run/" + id + "/seekable", TYPE: "T", ACCESS: 1, VALUE: [true] },
    node("/godot/cue/" + cue + "/length", length, 3),
  ];

  serve([leaf("/godot/run/order", "R1 R2"), ...code("R1", "T1", 30), ...code("R2", "T2", 0)]);

  const [timed, open] = runRows().map((row) => row.html);

  //  The code's own label, in words; and the seconds left of a length that is one.
  assert.match(timed, /<span>code 01:00:12:05<\/span>/);
  assert.match(timed, /<span>−[^<]+ left<\/span>/);
  assert.match(open, /<span>code 01:00:12:05<\/span>/);
  assert.doesNotMatch(open, / left<\/span>/, "a code that runs until it is stopped has nothing left to count");

  //  The seek box, which says what its second is; and a strip only against a length.
  assert.equal(offersSeek("R1"), true);
  assert.match(timed, /title="seek: type a second past this code's start and press Enter"/);
  assert.deepEqual(spanOf("R1"), [0, 30]);
  assert.equal(scrubbable("R1"), true);
  assert.equal(offersSeek("R2"), true);
  assert.equal(spanOf("R2"), null);
  assert.equal(scrubbable("R2"), false);

  //  Not one the engine says no to.
  tree.at["/godot/run/R1/seekable"].VALUE = [false];
  assert.equal(offersSeek("R1"), false);
});

test("a sound's panel offers a send into each aux as into each mix, and names an aux as one", async () => {
  const { auxIds, sendTargetName } = await import("../../clients/console/views/inspector.js");

  serve([
    leaf("/godot/list/L/order", "M1"),
    attr("M1", "kind", "media", "s", 1),
    attr("M1", "name", "Voice"),
    attr("M1", "sends", "S1", "s", 1),
    leaf("/godot/audio/mixes", "B1 B2"),
    leaf("/godot/bus/B1/name", "FOH"),
    leaf("/godot/bus/B2/name", "Monitors"),
    leaf("/godot/slot/order", "A1 R1 A2"),
    leaf("/godot/slot/A1/kind", "rackChannel"),
    leaf("/godot/slot/A1/access", "shared"),
    leaf("/godot/slot/A1/name", "Verb"),
    leaf("/godot/slot/R1/kind", "rackChannel"),
    leaf("/godot/slot/R1/name", "Vocal"),
    leaf("/godot/slot/A2/kind", "rackChannel"),
    leaf("/godot/slot/A2/access", "shared"),
    leaf("/godot/slot/A2/name", "Delay"),
    leaf("/godot/send/S1/bus", "A1"),
    node("/godot/send/S1/level", -6, 3),
  ]);

  //  The rack's shared channels and no other, in its order.
  assert.deepEqual(auxIds(), ["A1", "A2"]);
  assert.equal(sendTargetName("B1"), "FOH");
  assert.equal(sendTargetName("A2"), "Delay · aux");

  const html = drawPanel(["M1"]).innerHTML;

  //  The send it has, into an aux, named as one.
  assert.match(html, /<div class="trigger-row" data-pick="S1"><span class="kind">Verb · aux<\/span>/);

  //  A + for each mix and each aux it does not reach yet: the mixes first, never the aux it sends into.
  const offered = [...html.matchAll(/<button data-send="([^"]+)">\+ ([^<]+)<\/button>/g)].map((m) => [m[1], m[2]]);
  assert.deepEqual(offered, [["B1", "FOH"], ["B2", "Monitors"], ["A2", "Delay · aux"]]);
});

test("a row with a digit in its name is a row, and an insert's parameters are not (audit 2026-12-26, B85)", () => {
  serve([attr("M1", "kind", "midi"), attr("M1", "type", "noteOn"), attr("M1", "data1", 60, "i"),
         attr("M1", "data2", 100, "i"), attr("M1", "eqB1Gain", 0, "d"), attr("M1", "p12", 0.5, "d")]);

  const html = drawPanel(["M1"]).innerHTML;

  for (const name of ["data1", "data2", "eqB1Gain"]) assert.ok(offers(html, name), name);
  assert.ok(!offers(html, "p12"));
});

test("what is under the fields follows the show without the panel being rebuilt (audit 2026-12-26, B84)", () => {
  serveList();
  tree.at["/godot/cue/G1/parent"] = leaf("/godot/cue/G1/parent", "L");
  const pane = drawPanel(["G1"]);
  const asked = [];

  pane.querySelector = (selector) => { asked.push(selector); return null; };
  renderInspector();
  assert.deepEqual(asked, [], "nothing changed, nothing is looked for");

  tree.at["/godot/list/L/order"].VALUE = ["M9 G1"];
  tree.at["/godot/cue/G1/name"].VALUE = ["Act two"];
  renderInspector();
  assert.deepEqual(asked, [".who", ".rest"]);
  assert.equal(pane.builds, 1);
});

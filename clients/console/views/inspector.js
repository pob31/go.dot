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

/*  THE INSPECTOR: every field of the picked cue or trigger, built out of what
    each node says about itself (§14.2), and the gestures that act on it - and,
    when more than one cue is chosen, the fields they have in common, with the
    mixed-value semantics §3.5 asks for. */

import { tree } from "../plumbing/tree.js";
import { morph, rowElement } from "./reconcile.js";
import { clockShown, clockTime } from "../model/time.js";
import { keypadFor, numberShown } from "../model/number.js";
import { str } from "../plumbing/osc.js";
import { panel } from "../model/remember.js";
import { selection } from "../model/selection.js";
import { el, esc, cueName, shownName } from "./common.js";
import { isList, shownValue, refreshFields } from "./values.js";

/*  Every address in the tree that belongs to these objects, whatever owner word
    publishes each one. A media cue carries `/godot/cue/<id>/name` and
    `/godot/media/<id>/file` at once, and the inspector shows both without ever
    being told that media cues have files.

    ONE WALK FOR HOWEVER MANY ARE ASKED FOR, which is why the identifier is read
    out of the address rather than written into the pattern. A panel over
    several cues has to know which fields they have in COMMON before it knows
    what shape it is, so these lists are rebuilt on every poll whether or not
    anything is redrawn - and a walk per cue would be fifty walks of every
    address a five-hundred-cue show publishes, ten times a second. */
function fieldsForAll(ids) {
  const found = new Map();
  const pattern = /^\/godot\/([a-z]+)\/([^/]+)\/([A-Za-z][A-Za-z0-9]*)$/;

  for (const id of ids) found.set(id, []);

  for (const address of Object.keys(tree.at)) {
    const match = pattern.exec(address);
    if (!match) continue;

    const mine = found.get(match[2]);
    if (!mine) continue;

    /*  AN INSERT'S PARAMETERS ARE NOT ITS ROWS: p0, p1 ... are the door a rotary
        takes, hundreds on some plugins, and `values` says them in one. Every
        other name with a digit in it is a row (audit 2026-12-26, B85): a MIDI
        cue's data1 and data2 and the four EQ bands were passed over in silence. */
    if (/^p[0-9]+$/.test(match[3])) continue;

    const node = tree.at[address];
    if (!node || (typeof node.TYPE !== "string" && !isList(node))) continue;   // a container

    mine.push({ address: address, owner: match[1], name: match[3], node: node });
  }

  return ids.map((id) => found.get(id));
}

function fieldsFor(id, kind) {
  return fieldsForAll([id])[0].sort(inWorkingOrder(kind));
}

/*  THE ORDER SOMEBODY WORKS IN, which is not the order the tree is in.

    The tree is alphabetical inside each owner, and the panel used to be as
    well: a fade's `curve` sat five rows above its `points` and a group's
    `advance`, `mode` and `selection` were scattered down the list with `loops`
    and `play` between them, so writing one cue meant hunting for the next
    thing to say (author, 2026-09-16). Time reads worst of all alphabetically -
    `postWait` before `preWait`, and `duration` under another owner word
    entirely - though it is the one order everybody already knows: what happens
    before, how long, what happens after.

    SO THE PANEL IS FOUR BLOCKS, in the order somebody fills them in:

      what it is        number, name, shortName, colour, notes
      when              preWait, duration, postWait
      what it does      the kind's own rows, each kind in its own working order
      in the list       enabled, preset

    `duration` joins the timing block whatever kind publishes it, which is the
    whole reason the blocks are not the owner words they were: a fade's
    duration belongs between its waits and not under a heading of its own.

    KEYED ON THE KIND AND NOT ON THE OWNER WORD, which is a correction to the
    first cut of this: every attribute a cue carries publishes under
    `/godot/cue/<id>/`, whatever owner the parameter table files it under, so
    the owner here is `cue` for all of them and a table keyed on `fade` or
    `group` matched nothing. The kind is what the cue itself says it is.

    WRITTEN DOWN ONCE, HERE, AS DATA. Reordering a kind is a line in a table
    rather than a change to any code, which is what makes this cheap to argue
    about with the page open. And a row NOBODY HAS NAMED still appears: it
    falls to the end of its block, alphabetically, so a new row in the
    parameter table shows up in a predictable place instead of vanishing. */
const WHEN = ["preWait", "duration", "postWait"];

const SAID_FIRST = ["number", "name", "shortName", "colour", "notes", "flagged"];
const SAID_LAST = ["enabled", "preset"];

/*  A SAMPLER MEMBER'S ROWS AFTER EVERYTHING A MEDIA CUE HAS (Phase 6): the DCA
    it answers to, then what a hand on its strip does, in the order a press
    happens. A group's `takeover` sits beside `mode`, the answer that makes it a
    question; a fade's `dca` beside `target`, the other thing it can move. */
const KIND_ORDER = {
  // The speed and its mode after where the file starts (namespace draft §22.7).
  // What its DCA mark carries straight after the DCA (namespace draft §50).
  // Which way a multichannel cue plays, then what each way needs (namespace draft 156):
  // its start on the matrix; or what its channels are, mono or stereo, and its grid.
  media:   ["file", "lockedTo", "multichannel", "matrixStart", "layout", "mixdownWidth", "mixdown", "level", "startOffset", "rate", "rateMode", "delay", "delayBy", "levelLane", "dca", "dcaCurve", "dcaOffset", "initialLevel", "release", "secondPress",
            "velocity", "velocityFloor", "pressure", "releaseFade", "rangeJoin", "rangeJoinLength",
            // The EQ (Phase 9a): the switch, the two filters, then four bands - each its
            // own switch (2026-09-25), then frequency, gain and width, the outer two with a
            // shape. The desktop draws these as a curve at the foot; here they are rows, in
            // the order a hand reads them.
            "eqOn", "eqHpf", "eqHpfFreq", "eqLpf", "eqLpfFreq",
            "eqB1On", "eqB1Shape", "eqB1Freq", "eqB1Gain", "eqB1Q",
            "eqB2On", "eqB2Freq", "eqB2Gain", "eqB2Q",
            "eqB3On", "eqB3Freq", "eqB3Gain", "eqB3Q",
            "eqB4On", "eqB4Shape", "eqB4Freq", "eqB4Gain", "eqB4Q",
            // Its own dynamics after the EQ, as the sound goes (namespace draft 141): the
            // switch and the detector, the compressor, the gate, the key filter, the key.
            "dynOn", "dynDetector", "dynCompOn", "dynThreshold", "dynRatio", "dynAttack", "dynRelease",
            "dynKnee", "dynMakeup", "dynGateOn", "dynGateThreshold", "dynGateRange", "dynGateAttack",
            "dynGateHold", "dynGateRelease", "dynKeyLowCut", "dynKeyHighCut", "dynKey"],
  // A video cue (Phase 8a) in the desktop's order - and last, as a sound's, what a hand on its
  // strip does (namespace draft §49).
  video:   ["source", "canvas", "videoInput", "file",
            // A text cue's words and style (namespace draft 61).
            "words", "font", "fontSize", "bold", "italic", "align", "alignV", "lineSpacing", "wrap",
            "outlineColour", "outline", "outlineBlur",
            "fit", "layer", "blend", "opacity", "dca",
            "dcaCurve", "dcaOffset", "videoInsert", "paint", "fadeIn", "startOffset", "rate", "delay", "delayBy",
            "scale", "offsetX", "offsetY", "rotation", "flipH", "flipV",
            "contrast", "saturation", "gamma", "hue", "curveLuma", "curveRed", "curveGreen", "curveBlue",
            // Its own alpha and its key (namespace draft 61).
            "useAlpha", "key", "keyColour", "keyLevel", "keySoftness", "keyInvert", "keySpill",
            "blur", "shape", "feather", "invert",
            "strip", "initialLevel", "release", "secondPress", "velocity", "velocityFloor", "pressure", "releaseFade"],
  // Each thing a fade moves is a switch, then where it goes: level, then speed (§22.7).
  // Its shape, then what a parametric or custom one needs, the falling side, and the law (namespace draft 158).
  fade:    ["target", "dca", "levelOn", "level", "rateOn", "rate", "sends", "eq", "fx", "curve", "curveIntensity",
            "curveShape", "fallCurve", "fallIntensity", "fallShape", "law", "points", "stopWhenDone"],
  stop:    ["target", "verb", "thenNext", "curve"],
  /*  THE KINDS THE ENGINE HAS MADE SINCE THIS TABLE WAS WRITTEN (audit
      2026-12-24, A73): a transport cue is what a stop cue became, and its
      rows - with a mic cue's, a timecode cue's and a radio cue's - had no
      entry here, so the page showed them swept in among the cue's own with
      no order. The engine's names, in the window's order. */
  transport: ["target", "verb", "andGo", "thenNext", "range", "duration", "curve", "shape", "bpm", "beatsPerBar"],
  mic:     ["input", "channel", "fadeIn", "onGo", "through"],
  timecode: ["format", "from", "length"],
  radio:   ["device", "channel"],
  start:   ["target"],
  // A process cue (namespace draft 51): its patch, then its MIDI.
  process: ["patch", "midiIn", "midiOut"],
  // A script cue (namespace draft 66): its language and MIDI, then its source - which
  // the desktop shows only in its editor at the foot (AMO); the page has no such editor.
  script:  ["language", "midiIn", "midiOut", "source"],
  osc:     ["address", "value", "wait", "timeout"],
  midi:    ["port", "channel", "type", "data1", "data2", "fadeTo", "fadeTime", "fadeCurve", "sysex", "wait"],
  // The join after `advance` (namespace draft 69): what happens between two members follows
  // how the next one is started. The line-up after it: a timeline's question (namespace draft 140).
  group:   ["mode", "takeover", "advance", "join", "joinLength", "joinCurve", "lineUp",
            "selection", "play", "loops", "seed", "dca", "dcaCurve", "dcaOffset"],
  range:   ["name", "in", "out", "loops"],
  // A sound's rows first after its kind (namespace draft 168): what it listens to, then the
  // level that presses and the lower one it must fall back under. A key's and a deck's last.
  trigger: ["kind", "enabled", "source", "startLevel", "resetLevel", "address", "value", "port", "channel",
            "type", "number", "data", "compare", "at", "key", "surface", "button"],
  // A cue's insert and an entry of the show's plugin set (Phase 9a): the row a hand
  // reads first is the one that says which plugin, then the switch, then the values -
  // one sparse row here; the p<n> nodes beneath it are the door a rotary takes.
  fx:      ["plugin", "enabled", "key", "values", "stateFile", "name", "index"],
  plugin:  ["name", "identifier", "format", "path", "preset", "state", "problem",
            "late", "lateBlocks", "latencySamples", "keyInputs", "paramCount", "stateLoadMs", "stateProblem"],
  // A media cue's send into one mix channel: which, how loud, whether it is in (2026-09-25),
  // where it sits - a pan, a width, a balance, a swap, and the shape that says which are heard
  // (namespace draft §113) - and the curve over the file it follows (§28), a plain row as the cue's is.
  send:    ["bus", "level", "on", "pan", "width", "balance", "swap", "placement", "levelLane", "live", "cue"],
};

/*  THE NAMES A KIND CLAIMS - or, when several cues are chosen at once, the
    names any of their kinds claims, in the order the kinds were given. Two
    fades and two stops share `target` and `curve`, and those rows belong in
    the kinds' block, where somebody looks for what a cue DOES, rather than
    swept to the end with `enabled` and `preset` because no single kind's table
    was consulted. One kind is still one kind: `KIND_ORDER[kind] || []`,
    unchanged. */
function claimedBy(kind) {
  if (!Array.isArray(kind)) return KIND_ORDER[kind] || [];

  const names = [];

  for (const one of kind) {
    for (const name of KIND_ORDER[one] || []) if (names.indexOf(name) < 0) names.push(name);
  }

  return names;
}

/*  Which block a field belongs to, for a cue (or a trigger) of this kind. A
    name the kind claims is the kind's; the timing three are always the timing
    three; what is left is the cue itself, before or after. */
function blockOf(field, kind) {
  if (WHEN.indexOf(field.name) >= 0) return 1;
  if (claimedBy(kind).indexOf(field.name) >= 0) return 2;
  if (SAID_FIRST.indexOf(field.name) >= 0) return 0;

  return 3;
}

/*  Where it sits inside that block. A name no table carries answers `-1`,
    which sorts after every name that is carried - and alphabetically among its
    own, by the comparator below. */
function rankOf(field, block, kind) {
  if (block === 0) return SAID_FIRST.indexOf(field.name);
  if (block === 1) return WHEN.indexOf(field.name);
  if (block === 2) return claimedBy(kind).indexOf(field.name);

  return SAID_LAST.indexOf(field.name);
}

function inWorkingOrder(kind) {
  return (a, b) => {
    const blockA = blockOf(a, kind);
    const blockB = blockOf(b, kind);

    if (blockA !== blockB) return blockA - blockB;

    const rankA = rankOf(a, blockA, kind);
    const rankB = rankOf(b, blockB, kind);

    if (rankA !== rankB) return (rankA < 0 ? Infinity : rankA) - (rankB < 0 ? Infinity : rankB);

    return a.name.localeCompare(b.name);
  };
}

/*  The heading over each block. The kind's own block wears the kind's own word
    - `media`, `fade`, `group` - because that is what the namespace calls it
    and §14.2 asks a client to teach the namespace rather than a vocabulary of
    its own. The first block has none: it is the cue itself.

    SEVERAL KINDS WEAR ALL OF THEIR WORDS, joined: "fade + stop" over the rows
    two fades and two stops all carry. Naming only the first would tell a
    reader they were editing fades, which is exactly the misunderstanding a
    bulk edit must not leave anybody in. */
function headingOf(block, kind) {
  if (block === 0) return null;
  if (block === 1) return "when";
  if (block === 2) return Array.isArray(kind) ? kind.join(" + ") : kind;

  return "in the list";
}

/*  WHAT SOMEBODY DECIDED, AND WHAT THE ENGINE SAYS BACK.

    PRD §4.10 draws this line for the document - "the document holds what
    someone decided, never what the machine happened to be doing" - and the
    parameter table already carries the answer per row: a value anybody may
    write is a decision, and a read-only one is derived from the structure or
    observed from a file. A cue's `index`, `parent`, `role` and `kind`, a media
    cue's `duration` and its `hash`: none of those is something an operator
    sets, and all of them were sitting in the same list as the name and the
    level (author, 2026-09-16).

    So the read-only ones go behind a fold. They are not hidden - a pointer at
    the wrong parent is exactly what somebody opens an inspector to find out -
    and they are not editable anywhere else either. They are simply not the
    page an operator is reading when they pick a cue.

    ASKED OF THE NODE AND NEVER OF A LIST OF NAMES HERE. A row that becomes
    writable, or arrives writable, moves by itself.

    AND OF EVERY NODE, WHERE A FIELD STANDS FOR SEVERAL CUES: read-only for any
    of them is read-only for all. A box that wrote to three of four and was
    refused by the fourth would be the worst of both answers - some of the show
    changed, with nothing on screen saying which - so the row is a reading for
    all four and says what it says behind the fold. */
function decided(field) {
  return (field.nodes || [field.node]).every((node) => (Number(node.ACCESS) & 2) !== 0);
}

/*  WHAT A GROUP IS ASKED, BY ITS MODE, as the desktop's inspector greys it
    (`greyWhatOnlyAHandAsks`). Every group publishes every group row, so a
    sequence carries a pool's strip and a pool a sequence's loops: greyed and
    never hidden - the inspector's rule, which a pool alone is excused from
    (`groupRowHidden` below) - so a designer who changes the mode
    finds the rows where they already saw them. A sampler bank alone is asked
    its takeover; a pool (namespace draft 168) alone its strip and what a press
    does to the clip before (`earlier`), and of a round's rows only the order
    its clips play in and the seed; a bank none of a round's rows. */
const POOL_ROWS = ["strip", "stripNow", "stripsBefore", "earlier"];
const ROUND_ROWS = ["advance", "selection", "play", "loops", "seed"];

export function groupRowApplies(cueId, name) {
  if (tree.cue(cueId, "kind", "") !== "group") return true;

  const mode = tree.cue(cueId, "mode", "sequence");
  const sampler = mode === "sampler";
  const pool = mode === "pool";

  if (name === "takeover") return sampler;
  if (POOL_ROWS.indexOf(name) >= 0) return pool;
  if (pool && (name === "selection" || name === "seed")) return true;
  if ((sampler || pool) && ROUND_ROWS.indexOf(name) >= 0) return false;

  return true;
}

/*  AND WHAT A POOL HIDES RATHER THAN GREYS - the author's exception to the rule
    above, for pools alone (namespace draft 168; the author, 2026-12-15: "Hide
    them on a pool"), as the desktop's inspector hides them (`poolNeverAsks`). A
    pool is a bank's one strip holding several clips, pressed by a hand: it is
    never asked when (a hand starts it), a bank's takeover, a time group's clock
    or a member's time on one, how a sequence advances, joins and lines up, how
    many it plays or how many rounds, and the folds are the list's own state.
    Every other group keeps them greyed. */
const POOL_NEVER_ASKS = ["preWait", "quantise", "duration", "postWait", "takeover", "timeSource",
                         "advance", "join", "joinLength", "joinCurve", "lineUp", "play", "loops",
                         "at", "chase", "folded", "headerFolded", "footerFolded"];

export function groupRowHidden(cueId, name) {
  return tree.cue(cueId, "kind", "") === "group" && tree.cue(cueId, "mode", "sequence") === "pool"
         && POOL_NEVER_ASKS.indexOf(name) >= 0;
}

/*  Whether a field is drawn at all: hidden where any cue it stands for is a
    pool that never asks it - a row written to several cues at once that one of
    them hides would write a pool a row its panel never shows. */
function shown(field) {
  return !(field.all || [field.address]).some((address) => {
    const match = /^\/godot\/cue\/([^/]+)\/([A-Za-z][A-Za-z0-9]*)$/.exec(address);
    return match && groupRowHidden(match[1], match[2]);
  });
}

/*  Whether a field asks anything of the cues it stands for: of any one of
    them is enough - a row greyed for three of four chosen would still be the
    fourth's. A row that is not a cue's is always asked. */
function applies(field) {
  return (field.all || [field.address]).some((address) => {
    const match = /^\/godot\/cue\/([^/]+)\/([A-Za-z][A-Za-z0-9]*)$/.exec(address);
    return !match || groupRowApplies(match[1], match[2]);
  });
}

function fieldMarkup(field) {
  /*  GREYED, AND SAID SO IN THE TITLE (§4.8): the shade is not the only
      telling. */
  const asked = applies(field);

  return '<div class="field"' + (asked ? "" : ' data-applies="no"') + '><label title="' +
         esc((field.node.DESCRIPTION || "") + (asked ? "" : " - not asked of this group, by its mode")) + '">' +
         esc(field.name) + "</label>" + controlFor(field) + "</div>";
}

/*  The blocks above, each wrapped with its own heading, in the order they are
    worked through.

    WRAPPED RATHER THAN INTERLEAVED, and that is what lets the stylesheet put a
    heading BESIDE its fields instead of over them when there is width for it
    (author, 2026-09-16: "the labels can go on the same row as the parameters
    in the foot orientation to avoid having to scroll too much"). Four headings
    over four blocks cost four rows of a pane that is a third of the screen
    tall; beside them they cost none. A flat list of headings and fields could
    not do it: a heading has to know which fields it heads to sit next to them.

    `headings` is false inside the details fold, which is a short list of
    readings where a heading per block would be more furniture than rows. */
function fieldsMarkup(all, kind, headings) {
  //  A pool's rows it never asks are not drawn at all (namespace draft 168).
  const fields = all.filter(shown);

  if (headings === false) return fields.map(fieldMarkup).join("");

  let out = "";
  let said;
  let block = "";

  const close = () => (said === undefined ? "" :
    '<div class="block">' +
      '<div class="group-head">' + (said === null ? "" : esc(said)) + "</div>" +
      '<div class="fields">' + block + "</div>" +
    "</div>");

  for (const field of fields) {
    const heading = headingOf(blockOf(field, kind), kind);

    if (heading !== said) {
      out += close();
      said = heading;
      block = "";
    }

    block += fieldMarkup(field);
  }

  return out + close();
}

/*  THE FOLD ITSELF, with the identifier at the top of it. An id is the one
    thing in here nobody decided and everybody needs occasionally - it is what
    a log record, a refusal and a script all name a cue by - so it is the first
    line inside rather than a word beside the title.

    ALL OF THEM WHEN SEVERAL ARE CHOSEN, up to a dozen, because the reason to
    open this fold over a selection is to take the identifiers somewhere else -
    a script, a message, a note about what went wrong. Past a dozen the row
    would be longer than the panel and nobody is copying fifty by eye, so it
    says how many more there are and stops. */
const NAMED_IDS = 12;

function detailsMarkup(ids, fields, kind) {
  const many = ids.length > 1;
  const said = ids.length > NAMED_IDS
    ? ids.slice(0, NAMED_IDS).join(" ") + " … and " + (ids.length - NAMED_IDS) + " more"
    : ids.join(" ");

  return '<details class="derived"' + (panel.details ? " open" : "") + ">" +
           '<summary data-details="yes">details</summary>' +
           '<div class="field"><label title="the identifier' +
           (many ? "s these cues are" : " this cue is") +
           ' known by, in every record and every command">id' + (many ? "s" : "") + "</label>" +
           '<div class="ro num">' + esc(said) + "</div></div>" +
           fieldsMarkup(fields, kind, false) +
         "</details>";
}

/*  A CLOSED SET'S WORDS ON SCREEN where the stored word reads as code: a group's
    join (namespace draft 69, ANY), as the desktop's menu says it. The value
    written is still the stored word; a row not here shows its own words. */
const OPTION_WORDS = {
  join: { letPlay: "Let play", gapless: "Gapless", crossfade: "Crossfade" },
  rangeJoin: { gapless: "Gapless", crossfade: "Crossfade" },
  // Which stream starts later (namespace draft 70, AON).
  delay: { none: "None", sound: "Sound", picture: "Picture" },
};

export function wordFor(name, value) {
  const words = OPTION_WORDS[name];
  return words && Object.prototype.hasOwnProperty.call(words, value) ? words[value] : String(value);
}

/*  THE SHOW'S AUXES, in the rack's order (namespace draft §93): its shared
    channels, which a cue sends into as it sends into a mix. */
export function auxIds() {
  return tree.ids("/godot/slot/order").filter((id) =>
    tree.slot(id, "kind", "") === "rackChannel" && tree.slot(id, "access", "") === "shared");
}

/*  WHAT A SEND GOES INTO, BY NAME: a mix by its bus's name, an aux by its
    channel's and the word - the name alone would not say which it is, and a
    mix and an aux may share one. */
export function sendTargetName(id) {
  const mix = tree.get("/godot/bus/" + id + "/name", "");
  if (mix) return String(mix);

  if (auxIds().includes(id)) return String(tree.slot(id, "name", "") || id) + " · aux";

  return id;
}

/*  WHAT A SOUND TRIGGER MAY LISTEN TO (namespace draft 168, BRF), as the
    desktop's menu offers it: "nothing" first, then every named input, aux and
    output by name - an effect's key's sources (§141), without the cue itself,
    which a sound never hears - and `current`, when it names what the show has
    not got, kept and said to be gone. Identifiers written, names read. */
export function soundSources(current) {
  const out = [["", "nothing"]];
  const inputs = [];
  const outputs = [];

  for (const address of Object.keys(tree.at)) {
    const input = /^\/godot\/input\/([^/]+)\/name$/.exec(address);
    if (input) inputs.push([input[1], String(tree.get(address, "") || input[1]) + " · input"]);

    const output = /^\/godot\/bus\/([^/]+)\/name$/.exec(address);
    if (output) outputs.push([output[1], String(tree.get(address, "") || output[1]) + " · output"]);
  }

  const byId = (a, b) => (a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0);

  out.push(...inputs.sort(byId));

  for (const id of tree.ids("/godot/slot/order")) {
    if (tree.slot(id, "kind", "") !== "rackChannel" || tree.slot(id, "access", "") !== "shared") continue;
    out.push([id, String(tree.slot(id, "name", "") || id) + " · aux"]);
  }

  out.push(...outputs.sort(byId));

  if (current && !out.some((choice) => choice[0] === current)) {
    out.push([current, current + " · not in this show: silent"]);
  }

  return out;
}

/*  A SOUND TRIGGER'S METER (namespace draft 168): a plain bar, -60 to 0 dB,
    the level filled in and the part above the start level in a second shade,
    with its two levels marked - a solid tick where it presses, a hollow one
    where it is ready again. Shapes and places, never a colour alone (§4.8);
    each mark says its number on hover, and the numbers are the rows above. No
    drag here: the levels are typed in their boxes. */
const METER_FLOOR = -60;

function meterPlace(db) {
  const at = (Number(db) - METER_FLOOR) / -METER_FLOOR;
  return (Math.max(0, Math.min(1, Number.isFinite(at) ? at : 0)) * 100).toFixed(1);
}

export function meterInner(triggerId) {
  const level = Number(tree.trigger(triggerId, "meter", -120));
  const start = Number(tree.trigger(triggerId, "startLevel", -20));
  const reset = Number(tree.trigger(triggerId, "resetLevel", -30));

  const levelAt = Number(meterPlace(level));
  const startAt = Number(meterPlace(start));

  return '<span class="fill" style="width:' + Math.min(levelAt, startAt) + '%"></span>' +
         (levelAt > startAt
           ? '<span class="over" style="left:' + startAt + "%;width:" + (levelAt - startAt).toFixed(1) + '%"></span>'
           : "") +
         '<span class="mark reset" style="left:' + meterPlace(reset) + '%" title="ready again below ' +
           esc(String(reset)) + ' dB"></span>' +
         '<span class="mark start" style="left:' + startAt + '%" title="presses above ' +
           esc(String(start)) + ' dB"></span>';
}

function meterMarkup(triggerId) {
  return '<div class="field"><label title="what it hears now, -60 to 0 dB: the solid mark is where it presses,' +
         ' the hollow one where it is ready again">meter</label>' +
         '<div class="sound-meter" data-meter="' + esc(triggerId) + '">' + meterInner(triggerId) + "</div></div>";
}

/*  KEPT MOVING WITH THE POLL, and redrawn only when something it shows moved:
    the bar's own markup, never the panel's, so a box being typed in is left
    alone. */
function refreshMeters(pane) {
  for (const bar of pane.querySelectorAll("[data-meter]")) {
    const inner = meterInner(bar.dataset.meter);

    if (bar.drawnMeter !== inner) {
      bar.innerHTML = inner;
      bar.drawnMeter = inner;
    }
  }
}

/*  WHETHER A SOUND CAN PRESS THIS CUE (namespace draft 168, BRG): a member or a
    pool of a sampler group, or a clip of such a pool - where "+ sound" is
    offered among the triggers. */
export function onABank(cueId) {
  let bank = tree.cue(cueId, "parent", "");

  if (bank && tree.cue(bank, "kind", "") === "group" && tree.cue(bank, "mode", "") === "pool") {
    bank = tree.cue(bank, "parent", "");
  }

  return !!bank && tree.cue(bank, "kind", "") === "group" && tree.cue(bank, "mode", "") === "sampler";
}

function controlFor(field) {
  const node = field.node;
  const writable = decided(field);
  const value = shownValue(node);
  const range = Array.isArray(node.RANGE) && node.RANGE.length ? node.RANGE[0] : null;
  const set = ' data-set="' + esc(field.address) + '"';

  /*  WHAT A SOUND TRIGGER LISTENS TO, A MENU (namespace draft 168): the show's
      inputs, auxes and outputs, written as the identifier the row stores. */
  if (writable && field.owner === "trigger" && field.name === "source") {
    return "<select" + set + ">" +
      soundSources(String(value)).map((choice) =>
        '<option value="' + esc(choice[0]) + '"' + (choice[0] === String(value) ? " selected" : "") +
        ">" + esc(choice[1]) + "</option>").join("") +
      "</select>";
  }

  /*  EVERY CUE THIS ONE CONTROL STANDS FOR, on the control itself: the first
      address is the one `data-set` already names, and with the rest it is
      what `sayMixed` reads to find out whether they agree and what a commit
      writes: gestures/fields.js sends them all as one `node.setMany`. A field
      of one cue carries none of this and is drawn exactly as it always was. */
  const many = Array.isArray(field.all) && field.all.length > 1;
  const all = many ? ' data-all="' + esc(field.all.join(" ")) + '"' : "";

  /*  READ-ONLY IS SHOWN AND NOT HIDDEN. `kind`, `parent`, `index` and `role`
      are derived rather than decided (§4.10), and they are exactly what
      somebody looks at when a cue is not where they thought it was - which is
      why they are behind the fold rather than gone.

      AND IT IS KEPT TRUE. Such a value has no box for `refreshFields` to write
      into, so it used to be drawn once and left: a cue's `prepare` word, a
      media cue's `duration`, would say what they said when the cue was picked
      for as long as it stayed picked. `data-read` is the address it goes on
      saying. */
  if (!writable) {
    return '<div class="ro" data-read="' + esc(field.address) + '"' + all + ">" +
           esc(value === "" ? "—" : value) + "</div>";
  }

  if (range && Array.isArray(range.VALS)) {
    /*  THE WORD ITSELF AS AN OPTION, for a menu over cues that do not agree
        (§4.8: an unchosen menu and a chosen one differ by nothing a
        photograph would show). Disabled, so that nobody can ask for "mixed" -
        it is not a value any parameter takes - and first, so `sayMixed` can
        show it by index. `sayMixed` is also what selects it: a menu drawn
        showing one cue's answer and left there would be a quiet lie about the
        other three. */
    return "<select" + set + all + ">" +
      (many ? '<option value="" disabled data-mixed="yes">' + MIXED + "</option>" : "") +
      range.VALS.map((v) =>
        '<option value="' + esc(v) + '"' + (String(v) === String(value) ? " selected" : "") +
        ">" + esc(wordFor(field.name, v)) + "</option>").join("") +
      "</select>";
  }

  if (node.TYPE === "T" || node.TYPE === "F") {
    /*  A TICK BOX HAS A THIRD STATE AND NO WORD FOR IT. `indeterminate` is a
        dash in a box, which is a shape and not a word, so the word goes
        beside it (§4.8) and is shown or hidden by `sayMixed` as the answer
        changes under the panel. The wrapper keeps the field a two-column
        grid: a label and one thing beside it. */
    if (many) {
      return '<span class="pair"><input type="checkbox"' + set + all +
             (value === true ? " checked" : "") + '>' +
             '<span class="ro mixed" data-word="' + MIXED + '" hidden>' + MIXED + "</span></span>";
    }

    return '<input type="checkbox"' + set + (value === true ? " checked" : "") + ">";
  }

  /*  Before the number test, which an empty list's TYPE would pass: "" is
      found at the start of "ifdh". */
  if (isList(node)) {
    return '<input type="text" class="list"' + set + all + ' value="' + esc(value) + '">';
  }

  if ("ifdh".indexOf(node.TYPE) >= 0) {
    /*  A TIME IN SECONDS, AS A CLOCK when the show says so (§151, BKM): a text
        box, `1:23.5`, read back to seconds when committed (views/values.js). */
    const seconds = Array.isArray(node.UNIT) && node.UNIT[0] === "s";

    /*  A text box in either format, so it takes a colon and the units (BKQ). */
    if (seconds)
      return '<input type="text" data-time="yes" autocomplete="off" spellcheck="false"' + set + all +
             ' value="' + esc(clockShown() && value !== "" && Number.isFinite(Number(value))
                                ? clockTime(Number(value), 3, true) : value) + '">';

    /*  ANY OTHER NUMBER, A TEXT BOX TOO (proofread 2026-12-28, W12): a number
        box goes by the browser's language, and an English one made -3,5 dB
        -35. Read by model/number.js; its arrows step it, within the row's
        range, as a number box's did (gestures/fields.js). */
    return '<input type="text" data-number="yes" inputmode="' + keypadFor(range) + '"' +
           ' autocomplete="off" spellcheck="false"' + set + all +
           ' value="' + esc(numberShown(value)) + '">';
  }

  return '<input type="text"' + set + all + ' value="' + esc(value) + '">';
}

/*  Every word `cue.create` takes. `midi` was missing until the desktop's
    new-cue row was built from the same list (2026-09-18) and the two clients
    were held to one answer: the engine has made MIDI cues since Phase 4. */
const KINDS = ["memo", "media", "mic", "video", "fade", "transport", "osc", "midi", "process", "script", "radio", "timecode", "group", "start"];

/*  ─────────────────────────────────────────────── several cues at once ──

    WHAT N CUES HAVE IN COMMON, AND WHAT EDITING THEM COSTS.

    §3.5 asks for exactly this and words it in one line: "show the value when
    all members agree, show mixed otherwise, and typing sets all". The model is
    model/selection.js's - `picked` is the ANCHOR, one cue or none, and `chosen`
    is every cue chosen in drawn order, the anchor among them. One chosen cue is
    the page's whole life and is drawn by the code below this, unchanged, on
    purpose: a rewrite that made the ordinary case subtly different would be a
    bad trade for a panel somebody opens now and then.

    ONE EDIT, ONE STEP OF UNDO (namespace draft §30.11; audit 2026-12-02). A
    commit here used to be one `node.set` per cue, because the engine had no
    bulk command when this panel was written - so four cues edited were four
    presses of ctrl/⌘-Z. Since 2026-10-05 it has `node.setMany`, one record,
    all or none, and gestures/fields.js sends every cue's row in it, as the
    desktop's inspector does. Delete is still one command per cue, on both
    clients and on purpose: N decisions, N records, and the button says so.

    WHAT IS NOT BUILT, AND WHERE IT WOULD GO. §3.5 also gives the group view a
    filter by contained kind - "all audio, all video, all OSC, all MIDI" - so
    that a mixed group offers one kind's fields rather than the thin
    intersection of everything. That belongs with the group shortcut, which is a
    second route into this same panel and is not this round's; until it exists a
    selection of two kinds shows what the two kinds share, which is honest and
    sometimes very little. */

const MIXED = "mixed";

/*  THE FIELD NAMES EVERY LIST CARRIES, in the order the first list gives them.
    Small and total on purpose: no lists at all is nothing in common, one list
    is that list, and lists with nothing in common are empty rather than an
    error. A name repeated within the first list is answered once - two owners
    can publish the same word for one cue, and two identical rows in a panel
    would be two boxes writing to different addresses under one label. */
function intersect(lists) {
  if (!Array.isArray(lists) || !lists.length) return [];

  const first = lists[0] || [];
  const common = [];

  for (const name of first) {
    if (common.indexOf(name) >= 0) continue;
    if (lists.every((list) => Array.isArray(list) && list.indexOf(name) >= 0)) common.push(name);
  }

  return common;
}

/*  Whether N values are all the same value. Nothing and one thing agree with
    themselves; everything else is compared as text, because that is how a
    control shows it and the question this answers is what a control should
    show. */
function agree(values) {
  if (!Array.isArray(values) || values.length < 2) return true;

  const first = String(values[0]);

  return values.every((value) => String(value) === first);
}

/*  One row per field the chosen cues all carry, each holding every address it
    stands for. The control's shape - its type, its range, its sentence - is
    taken from the first cue: those come from one row of the parameter table,
    so every cue that has the field has the same row. What is NOT taken from
    the first cue is whether anybody may write it (`decided` asks all of them).

    SORTED BY THE KINDS PRESENT rather than by the first cue's kind, so the
    blocks the rows fall into and the headings over them are the same
    arrangement. */
function sharedFields(ids, kinds) {
  const lists = fieldsForAll(ids);
  const names = intersect(lists.map((list) => list.map((field) => field.name)));
  const shared = [];

  for (const name of names) {
    const each = lists.map((list) => list.find((field) => field.name === name));

    shared.push({
      address: each[0].address,
      owner: each[0].owner,
      name: name,
      node: each[0].node,
      nodes: each.map((field) => field.node),
      all: each.map((field) => field.address),
    });
  }

  return shared.sort(inWorkingOrder(kinds));
}

/*  WHERE THE PANEL SAYS "MIXED", and it is said after every refresh rather than
    drawn once into the markup, because agreement is a live question: another
    client - or this panel's own commit, one write over all of them - can
    bring four values together or take them apart while the panel stands
    open.

    NOT UNDER SOMEBODY'S HANDS AND NOT OVER A COMMIT IN FLIGHT. Both rules are
    views/values.js's and gestures/fields.js's, and both are asked here rather
    than copied: the field with the focus is left alone, a field holding an
    uncommitted edit is left alone, and a field whose last commit the tree has
    not caught up with is left alone until `refreshFields` has decided whether
    that commit took. Without the last of those, a value typed into a mixed box
    would be blanked again a tenth of a second later - by this loop, reading
    four cues that have not all answered yet - which reads exactly like an edit
    that did not take. */
function sayMixed(pane) {
  for (const control of pane.querySelectorAll("[data-all]")) {
    const values = [];

    for (const address of String(control.dataset.all).split(" ")) {
      const node = tree.node(address);

      if (node) values.push(shownValue(node, control));
    }

    const mixed = values.length > 1 && !agree(values);

    /*  A READING RATHER THAN A CONTROL, behind the fold. `refreshFields` keeps
        it true whenever the cues agree, and this is the other answer. */
    if (control.dataset.read !== undefined) {
      if (mixed && control.textContent !== MIXED) control.textContent = MIXED;
      continue;
    }

    if (control === document.activeElement || control.dataset.dirty === "yes") continue;
    if (control.dataset.sent !== undefined) continue;

    if (control.type === "checkbox") {
      const word = control.nextElementSibling;

      control.indeterminate = mixed;

      if (word && word.dataset.word === MIXED) word.hidden = !mixed;
      continue;
    }

    if (control.tagName === "SELECT") {
      /*  The disabled option `controlFor` put first. Where they agree the
          refresh has already chosen the option that says so. */
      if (mixed) control.selectedIndex = 0;
      continue;
    }

    /*  AN EMPTY BOX WITH THE WORD IN IT. The placeholder is put on and taken
        off as the answer changes, and never written into the markup, because a
        box whose four cues all hold "" would then claim they disagreed. */
    if (mixed) {
      control.value = "";
      if (control.placeholder !== MIXED) control.placeholder = MIXED;
    } else if (control.placeholder) {
      control.removeAttribute("placeholder");
    }
  }
}

/*  THE WRITE HALF AND THE COMMAND TABLE, ASKED FOR AT THE MOMENT THEY ARE USED
    rather than imported at the top of this file.

    plumbing/link.js reads `location` as it loads - it has to know whether this
    page was served by the engine at all before it opens a socket - and
    gestures/table.js imports it. This module is imported by the console's
    tests, which give it the least DOM the markup needs and no `location`
    whatever, so a static import would make the whole panel untestable and buy
    nothing: nothing here sends anything until somebody commits an edit or
    presses delete, and by then the browser has had the module for minutes.

    THE FIRST OF THE N IS NOT DELETED HERE: the button carries the first
    identifier in `data-delete`, so gestures/clicks.js deletes it as the named
    command it already is (§4.11), and this sends the same to the rest. An
    edit is not sent from here at all: gestures/fields.js sends the whole set
    as one `node.setMany`. */
function deleteRest(ids) {
  if (!ids.length) return;

  import("../gestures/table.js").then((commands) => {
    for (const id of ids) commands.gesture("delete", [str(id)]);
  });
}

/*  Wired to the pane the first time it is drawn, and never again: the element
    itself outlives every render - only its contents are replaced - so one
    wiring holds for the life of the page. On the pane rather than on the
    document because these two gestures exist nowhere else, and at render time
    rather than at import because a module that wires listeners as it loads is a
    module that cannot be read by anything but a browser. */
function wirePane(pane) {
  if (!pane || pane.dataset.wired === "yes" || typeof pane.addEventListener !== "function") return;

  pane.dataset.wired = "yes";

  pane.addEventListener("click", (event) => {
    const button = event.target && event.target.closest
                     ? event.target.closest("[data-delete-all]") : null;

    if (!button) return;

    deleteRest(String(button.dataset.deleteAll).split(" ").slice(1));
  });
}

/*  THE STRUCTURE BUTTONS OVER A SELECTION, and what each of them acts on.

    DELETE IS THE ONLY ONE THAT MEANS ALL OF THEM. The rest are aimed at the
    ANCHOR and say so in their own title, because "move four cues one earlier"
    has no single obvious meaning - four cues in three groups, two of them
    adjacent, moved one place towards a neighbour that is itself moving - and a
    button that did something defensible but unguessable to a show is worse
    than a button that does one thing. The anchor is the cue somebody clicked
    last, which is the one their pointer is already on.

    A GROUP'S OWN BUTTONS ARE NOT OFFERED HERE - `+ media inside`, `+ header`,
    `+ footer`. They are about one group and its sections; a panel whose
    subject is four cues is not where somebody is arranging one of them. Pick
    the group on its own and they are all there.

    AND THE ANCHOR-ONLY ONES ARE DRAWN ONLY WHILE THERE IS AN ANCHOR. Every one
    of them is carried out by gestures/clicks.js against `selection.picked` -
    that is what `data-move` and `data-add` mean - so a panel that drew them
    while what is picked was NOT one of the chosen would aim them at a cue it
    is not showing. The selection model says the anchor is always among the
    chosen; this is what the panel does if that ever stops being true, and it
    is silence rather than a wrong guess. */
function manyStructure(anchor, chosen) {
  let out = '<div class="group-head">structure</div><div class="actions">';

  if (anchor) {
    const parent = tree.cue(anchor, "parent", "");
    const siblings = tree.ids((tree.node("/godot/list/" + parent + "/order")
                                 ? "/godot/list/" : "/godot/cue/") + parent + "/order");
    const at = siblings.indexOf(anchor);
    const said = esc(cueName(anchor));
    const rest = chosen.length - 1;
    const only = " — " + said + " only, not the other " + (rest === 1 ? "one" : rest);

    out += '<button data-park="' + esc(anchor) + '" title="GO will act on ' + said +
           ' — the cue this selection is anchored on">▸ standby here</button>';

    out += '<button data-move="' + (at - 1) + '" data-parent="' + esc(parent) + '"' +
           (at > 0 ? "" : " disabled") + ' title="one earlier' + only + '">▲</button>';
    out += '<button data-move="' + (at + 1) + '" data-parent="' + esc(parent) + '"' +
           (at >= 0 && at < siblings.length - 1 ? "" : " disabled") +
           ' title="one later' + only + '">▼</button>';

    for (const kind of KINDS) {
      out += '<button data-add="' + kind + '" data-into="' + esc(parent) + '"' +
             ' title="after ' + said + only + '">+ ' + kind + "</button>";
    }
  }

  /*  ALL OF THEM, ONE AT A TIME, and the title says what that costs before
      anybody presses it. The first identifier is gestures/clicks.js's, which
      is where the named command and the clearing of what is picked already
      live; the rest are this file's. */
  out += '<button class="danger" data-delete="' + esc(chosen[0]) + '" data-delete-all="' +
         esc(chosen.join(" ")) + '" title="deletes all ' + chosen.length +
         ', one at a time: taking that back is ' + chosen.length +
         ' presses of undo">delete ' + chosen.length + "</button>";

  return out + "</div>";
}

/*  THE PANEL ITSELF. Rebuilt only when its shape changes, for the reason the
    one-cue panel is: the poll arrives up to ten times a second and a panel
    rebuilt on each one would take the cursor out of the box somebody is typing
    in. WHAT IS MIXED IS NOT PART OF THE SHAPE - it is said by `sayMixed` into
    the panel that stands - so four values coming together under a commit
    redraw nothing. */
function renderMany(pane, chosen) {
  const anchor = chosen.indexOf(selection.picked) >= 0 ? selection.picked : "";
  const kinds = chosen.map((id) => tree.cue(id, "kind", "memo"));
  const present = [];

  for (const kind of kinds) if (present.indexOf(kind) < 0) present.push(kind);

  const fields = sharedFields(chosen, present);
  const signature = "many|" + chosen.join(" ") + "|" + anchor + "|" + present.join("+") + "|"
                      + (panel.details ? "open" : "shut") + "|"
                      + fields.map((f) => f.address).join(",");

  if (pane.dataset.showing !== signature) {
    pane.dataset.showing = signature;

    /*  HOW MANY, AND OF WHAT. "4 cues" answers the first question and the
        tally answers the second - two fades and two memos, which is what tells
        a reader why the panel is showing them six rows instead of a fade's
        eleven. */
    const tally = present.map((kind) =>
      kinds.filter((one) => one === kind).length + " " + kind).join(" · ");

    let out =
      '<div class="who" title="every edit here is written to all ' + chosen.length +
      ' cues at once: one press of undo takes it back">' +
      '<span class="text">' + chosen.length + ' cues</span>' +
      '<span class="kind">' + esc(tally) + "</span></div>";

    out += fieldsMarkup(fields.filter(decided), present, true);
    out += detailsMarkup(chosen, fields.filter((field) => !decided(field)), present);

    /*  THE TRIGGERS SECTION IS ABOUT ONE CUE, so over a selection it is a
        heading and nothing else. A trigger is an object with an identifier of
        its own and its own page, four cues' triggers in one list would say
        nothing about which cue each belonged to, and the `+ osc` buttons send
        `add-trigger` at whatever is picked - so a section drawn here would
        quietly aim at the anchor while looking like it meant all four. The
        heading stays because a section that vanished with no word would be a
        small mystery every time somebody chose a second cue. */
    out += '<div class="group-head">triggers — one cue at a time</div>';

    out += manyStructure(anchor, chosen);

    pane.innerHTML = out;
    sayMixed(pane);
    return;
  }

  refreshFields(pane);
  sayMixed(pane);
}

/*  WHICH OF THE CHOSEN ARE STILL THERE, in the order they were chosen and each
    of them once. A selection is the page's own (§14.1) and the document is
    not: cues are deleted from here, from another client and from a script, and
    `chosen` is not told. So the panel asks the tree rather than trusting the
    list, which is also what empties it after a delete of all N - the ids stop
    being cues, nothing is chosen, and the pane says there is nothing to
    declare. */
function chosenCues() {
  const asked = Array.isArray(selection.chosen) ? selection.chosen : [];
  const live = [];

  for (const id of asked) {
    if (live.indexOf(id) < 0 && tree.node("/godot/cue/" + id + "/kind")) live.push(id);
  }

  return live;
}

/*  What a trigger says in one line, which is enough to tell two of them apart
    without opening either. */
function triggerSummary(id) {
  const kind = tree.trigger(id, "kind", "osc");

  if (kind === "osc") return tree.trigger(id, "address", "") || "no address";
  if (kind === "clock") return tree.trigger(id, "at", "") || "no time";
  if (kind === "key") return tree.trigger(id, "key", "") || "no key yet";

  //  A deck's key (namespace draft 95) is a key of a surface, not a MIDI message (A73).
  if (kind === "deck") {
    const surface = String(tree.trigger(id, "surface", ""));

    return surface ? "deck key " + (Number(tree.trigger(id, "button", 0)) + 1) : "no deck yet";
  }

  //  A sound (namespace draft 168): what it listens to, by name, and where it presses.
  if (kind === "sound") {
    const source = String(tree.trigger(id, "source", ""));
    const named = soundSources(source).find((choice) => choice[0] === source);

    return (source ? named[1] : "listens to nothing") +
           " · presses above " + tree.trigger(id, "startLevel", -20) + " dB";
  }

  const channel = Number(tree.trigger(id, "channel", 0));

  return tree.trigger(id, "type", "noteOn") + " " + tree.trigger(id, "number", 0) +
         (channel ? " ch " + channel : " any ch");
}

/*  SOMEBODY TYPING IN A BOX KEEPS IT THROUGH A REDRAW (audit 2027-01-02, C40), as
    they do in the window (InspectorComponent's `openBox`): the panel is made again
    when its shape changes - a group's mode chosen on another machine - and the box
    went with the keyboard in it. The focus fell to the page, where the next space
    of a cue's name is GO and an F flags it.

    WHERE THE ROW IS GONE, its cue deleted, the panel itself keeps the keyboard
    until the next click or an Esc, and does nothing with it - but for the GO that
    Space was in a number's or a time's box, and still is. */
function boxHeldIn(pane, active = document.activeElement) {
  if (!active || active === pane || typeof pane.contains !== "function" || !pane.contains(active)) return null;
  if (!active.dataset || !active.dataset.set || !/^(INPUT|TEXTAREA|SELECT)$/.test(active.tagName)) return null;

  let from = null, to = null;

  //  A number box of the browser's own has no caret to ask for, and throws.
  try { from = active.selectionStart; to = active.selectionEnd; }
  catch (problem) { /* none */ }

  return {
    box: active, set: active.dataset.set, tag: active.tagName, value: active.value,
    dirty: active.dataset.dirty === "yes", before: active.dataset.before, from, to,
    spaceIsGo: active.tagName === "INPUT" && (active.dataset.number === "yes" || active.dataset.time === "yes"),
  };
}

function giveBoxBack(pane, held, active = document.activeElement) {
  if (!held || active === held.box) return;

  const again = [...pane.querySelectorAll("input, textarea, select")]
    .find((box) => box.dataset.set === held.set && box.tagName === held.tag && !box.disabled);

  if (!again) {
    pane.tabIndex = -1;
    pane.dataset.keepsTheKeys = held.spaceIsGo ? "but space" : "yes";
    pane.addEventListener("focusout", () => { delete pane.dataset.keepsTheKeys; }, { once: true });
    pane.focus({ preventScroll: true });
    return;
  }

  again.focus({ preventScroll: true });

  if (held.dirty) {
    again.value = held.value;
    again.dataset.dirty = "yes";
    again.dataset.givenBack = "yes";
    if (held.before !== undefined) again.dataset.before = held.before;
  }

  try { if (held.from !== null) again.setSelectionRange(held.from, held.to); }
  catch (problem) { /* a box with no caret */ }
}

function renderInspector() {
  const pane = el("inspect");
  const held = boxHeldIn(pane);

  //  Taken out of the page half typed, a box may say it has changed: nobody has finished with it.
  if (held) held.box.dataset.abandoning = "yes";

  try { drawInspector(pane); } finally { if (held) delete held.box.dataset.abandoning; }

  giveBoxBack(pane, held);
}

function drawInspector(pane) {
  wirePane(pane);

  /*  A TRIGGER IS INSPECTED LIKE ANYTHING ELSE, because it is addressed like
      anything else: the fields come from `/godot/trigger/<id>/*` through the
      same lookup that reads a cue's. What it needs of its own is a way back to
      the cue it belongs to. */
  /*  A SEND IS INSPECTED THE SAME WAY (2026-09-25): its fields from
      `/godot/send/<id>/*` - level and switch - and a way back to its cue. Under
      the show lock a write to either rides live, as the desk's does. */
  if (selection.picked && tree.node("/godot/send/" + selection.picked + "/bus")) {
    const owner = String(tree.get("/godot/send/" + selection.picked + "/cue", ""));
    const kind = "send";
    const fields = fieldsFor(selection.picked, kind);
    const signature = "send|" + selection.picked + "|" + (panel.details ? "open" : "shut")
                        + "|" + fields.map((f) => f.address).join(",");

    if (pane.dataset.showing !== signature) {
      pane.dataset.showing = signature;

      const bus = String(tree.get("/godot/send/" + selection.picked + "/bus", ""));

      pane.innerHTML =
        '<div class="who"><span class="text">' +
        esc(String(tree.get("/godot/bus/" + bus + "/name", "") || bus)) +
        '</span><span class="kind">send</span></div>' +
        '<div class="back" data-pick="' + esc(owner) + '">\u2190 ' +
        esc(shownName(owner) || owner) + "</div>" +
        fieldsMarkup (fields.filter(decided), kind, true) +
        detailsMarkup ([selection.picked], fields.filter((f) => !decided(f)), kind);
      return;
    }

    refreshFields(pane);
    return;
  }

  if (selection.picked && tree.node("/godot/trigger/" + selection.picked + "/kind")) {
    const owner = tree.trigger(selection.picked, "cue", "");
    const kind = "trigger";
    const fields = fieldsFor(selection.picked, kind);
    /*  ITS KIND IS PART OF THE SHAPE: a trigger made a sound gains its meter
        (namespace draft 168), though every kind's rows are published always. */
    const signature = "trigger|" + selection.picked + "|" + tree.trigger(selection.picked, "kind", "osc") + "|"
                        + (panel.details ? "open" : "shut") + "|" + fields.map((f) => f.address).join(",");

    if (pane.dataset.showing !== signature) {
      pane.dataset.showing = signature;

      let out =
        '<div class="who"><span class="text">' + esc(triggerSummary(selection.picked)) +
        '</span><span class="kind">trigger</span></div>' +
        '<div class="back" data-pick="' + esc(owner) + '">\u2190 ' +
        esc(shownName(owner) || owner) + "</div>";

      out += fieldsMarkup(fields.filter(decided), kind, true);

      //  A sound's meter under its rows (namespace draft 168), kept moving with the poll.
      if (tree.trigger(selection.picked, "kind", "osc") === "sound") out += meterMarkup(selection.picked);

      out += detailsMarkup([selection.picked], fields.filter((f) => !decided(f)), kind);

      out += '<div class="group-head">structure</div><div class="actions">' +
             '<button class="danger" data-delete="' + esc(selection.picked) + '">delete</button></div>';

      pane.innerHTML = out;
      return;
    }

    refreshFields(pane);
    refreshMeters(pane);
    return;
  }

  /*  MORE THAN ONE CUE CHOSEN, and that is the only thing that sends the panel
      down the other road. One chosen cue - which is what an ordinary click
      leaves, and what the page spends its life in - falls straight through to
      the panel below, byte for byte the one it has always drawn. */
  const chosen = chosenCues();

  if (chosen.length > 1) {
    renderMany(pane, chosen);
    return;
  }

  if (!selection.picked || !tree.node("/godot/cue/" + selection.picked + "/kind")) {
    pane.innerHTML = '<div class="empty"><div class="line">Nothing to declare.</div>' +
                     '<div class="under">Click a cue to see what it says.</div></div>';
    pane.dataset.showing = "";
    return;
  }

  const kind = tree.cue(selection.picked, "kind", "memo");
  const fields = fieldsFor(selection.picked, kind);
  /*  THE FOLD IS PART OF THE SHAPE, so opening it redraws the panel rather
      than waiting for the selection to change under it. */
  /*  AND A GROUP'S MODE, which decides which of its rows are greyed
      (`groupRowApplies`): made a pool, its strip comes up at once. */
  const signature = selection.picked + "|" + (panel.details ? "open" : "shut") + "|"
                      + (kind === "group" ? tree.cue(selection.picked, "mode", "sequence") + "|" : "")
                      + fields.map((f) => f.address).join(",");

  const parts = { head: headMarkup(kind), rest: restMarkup(kind) };

  /*  REBUILT ONLY WHEN THE SHAPE CHANGES, and that is not an optimisation. The
      poll arrives up to ten times a second, and rebuilding the panel on each one
      would take the cursor out of the box somebody is typing in - which is the
      ordinary way a live-updating editor becomes unusable. So the markup is
      made once per selection, and the values below are refreshed in place:
      never into a field that has the focus, and never over an edit that has not
      been committed. */
  if (pane.dataset.showing !== signature) {
    pane.dataset.showing = signature;
    drawnParts = parts;

    pane.innerHTML = parts.head
                       + fieldsMarkup(fields.filter(decided), kind, true)
                       + detailsMarkup([selection.picked], fields.filter((f) => !decided(f)), kind)
                       + parts.rest;
    return;
  }

  /*  WHAT IS NOT A FIELD FOLLOWS THE SHOW (audit 2026-12-26, B84): the name at
      the top, the triggers and the sends, the arrows and what may be added.
      Drawn once with the panel they went stale - the arrows moved a cue once
      and then aimed at where it had been. Brought into line in place, so a
      press that straddles a poll keeps its button and no box loses its cursor. */
  for (const [part, selector] of [["head", ".who"], ["rest", ".rest"]]) {
    if (parts[part] === drawnParts[part]) continue;

    const live = pane.querySelector(selector);
    if (live) morph(live, rowElement(parts[part]));
  }

  drawnParts = parts;
  refreshFields(pane);
}

let drawnParts = { head: "", rest: "" };

function headMarkup(kind) {
  return '<div class="who"><span class="text">' + esc(shownName(selection.picked) || "—") +
         '</span><span class="kind">' + esc(kind) + "</span></div>";
}

//  Under the fields: the cue's triggers, its sends, and what may be done to it.
function restMarkup(kind) {
  const parent = tree.cue(selection.picked, "parent", "");
  const isGroup = kind === "group";
  const hasHeader = tree.ids("/godot/cue/" + selection.picked + "/headerOrder").length > 0;
  const hasFooter = tree.ids("/godot/cue/" + selection.picked + "/footerOrder").length > 0;

  let out = '<div class="rest">';

  /*  THE CUE'S TRIGGERS, listed rather than folded into the fields above:
      they are objects with identifiers of their own, a cue may have several,
      and each is edited on its own page. §3.7 gives the list to any cue. */
  out += '<div class="group-head">triggers</div>';

  for (const trigger of tree.triggersOf(selection.picked)) {
    const off = tree.trigger(trigger, "enabled", true) === false;

    out += '<div class="trigger-row" data-pick="' + trigger + '">' +
           '<span class="kind">' + esc(tree.trigger(trigger, "kind", "osc")) + "</span>" +
           '<span class="what' + (off ? " off" : "") + '">' +
           esc(triggerSummary(trigger)) + "</span></div>";
  }

  out += '<div class="actions">';

  //  A key too (namespace draft §74): its key is typed on its own page, spelled as F6 or Mod+K.
  //  And a sound on a bank's member or pool (namespace draft 168, BRG), where one can press:
  //  it is made listening to nothing, and its source is chosen on its own page.
  for (const k of onABank(selection.picked) ? ["osc", "midi", "clock", "key", "sound"]
                                            : ["osc", "midi", "clock", "key"]) {
    out += '<button data-trigger="' + k + '">+ ' + k + "</button>";
  }

  out += "</div>";

  /*  A MEDIA CUE'S SENDS (2026-09-25), listed as its triggers are: each an
      object of its own, picked to be edited, and a `+` for every mix
      channel the cue does not reach yet. What rides live under the lock
      says so. */
  if (kind === "media") {
    out += '<div class="group-head">sends</div>';

    const reached = new Set();

    for (const send of tree.ids("/godot/cue/" + selection.picked + "/sends")) {
      const bus = String(tree.get("/godot/send/" + send + "/bus", ""));
      const on = tree.get("/godot/send/" + send + "/on", true);
      const off = on === false || on === "false";
      const riding = tree.get("/godot/send/" + send + "/live", false);
      const level = Number(tree.get("/godot/send/" + send + "/level", 0));

      reached.add(bus);

      out += '<div class="trigger-row" data-pick="' + esc(send) + '">' +
             '<span class="kind">' + esc(sendTargetName(bus)) + "</span>" +
             '<span class="what' + (off ? " off" : "") + '">' +
             esc((level <= -120 ? "-inf" : level.toFixed(1)) + " dB" + (off ? " · off" : "") +
                 (riding === true || riding === "true" ? " · live" : "")) + "</span></div>";
    }

    out += '<div class="actions">';

    /*  THE MIXES, THEN THE AUXES (audit 2026-12-24, A76; namespace draft
        §93): a send goes into a mix or into an aux - a shared channel of
        the rack, an effect's return - and the page offered the mixes alone,
        so a reverb's send could be made in the window and not here. The
        same `send.create`, the aux's identifier where a mix's goes. */
    for (const bus of [...tree.ids("/godot/audio/mixes"), ...auxIds()]) {
      if (!reached.has(bus)) {
        out += '<button data-send="' + esc(bus) + '">+ ' + esc(sendTargetName(bus)) + "</button>";
      }
    }

    out += "</div>";
  }

  /*  UP AND DOWN, which is `object.move` at one index either way. Dragging
      is what a desktop UI will do and is not what a first pass should try
      over a poll: a row that moves under the pointer while the tree is being
      re-fetched is a fight nobody wins. Two buttons say the same thing and
      cannot half-happen.

      The parent goes with the index because `object.move` takes both, and
      passing the one it already has is what makes this a REORDER rather than
      a reparent - the same command, aimed at the place it is. */
  const siblings = tree.ids((tree.node("/godot/list/" + parent + "/order")
                               ? "/godot/list/" : "/godot/cue/") + parent + "/order");
  const at = siblings.indexOf(selection.picked);

  out += '<div class="group-head">structure</div><div class="actions">';

  /*  PARK, FIRST AND BY ITSELF. The gutter does this too and is quicker once
      somebody knows it is there; this is where they find out. A cue the
      pointer may not stand on - inside an automatic group, in a header - is
      refused by the engine and the refusal says which, which is a better
      answer than a button that is not offered. */
  out += '<button data-park="' + esc(selection.picked) + '" title="GO will act on this cue">' +
         "\u25B8 standby here</button>";

  out += '<button data-move="' + (at - 1) + '" data-parent="' + esc(parent) + '"' +
         (at > 0 ? "" : " disabled") + ' title="one earlier">▲</button>';
  out += '<button data-move="' + (at + 1) + '" data-parent="' + esc(parent) + '"' +
         (at >= 0 && at < siblings.length - 1 ? "" : " disabled") +
         ' title="one later">▼</button>';

  /*  A NEW CUE GOES AFTER THIS ONE, in this one's parent, which is where a
      designer writing a list wants it and is the only guess that needs no
      second click. A group is offered the other reading as well: inside. */
  for (const k of KINDS) {
    out += '<button data-add="' + k + '" data-into="' + esc(parent) + '"' +
           ' title="after this cue">+ ' + k + "</button>";
  }

  if (isGroup) {
    out += '</div><div class="actions">';

    for (const k of KINDS) {
      out += '<button data-add="' + k + '" data-into="' + esc(selection.picked) + '"' +
             ' title="inside this group">+ ' + k + " inside</button>";
    }

    out += '</div><div class="actions">';
    if (!hasHeader) out += '<button data-role="header">+ header</button>';
    if (!hasFooter) out += '<button data-role="footer">+ footer</button>';
  }

  out += '<button class="danger" data-delete="' + esc(selection.picked) + '">delete</button></div></div>';
  return out;
}

export { renderInspector, boxHeldIn, giveBoxBack, decided, blockOf, headingOf, inWorkingOrder, intersect, agree };

#!/usr/bin/env python3
# This file is part of Go.dot — https://github.com/pob31/go.dot
#
# Copyright (C) 2026 Pierre-Olivier Boulant
#
# Go.dot is free software: you can redistribute it and/or modify it under the
# terms of the GNU General Public License as published by the Free Software
# Foundation, either version 3 of the License, or (at your option) any later
# version. Go.dot is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
# or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
# (LICENSE, at the repository root) for more details.
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Turns the parameter table into C++.

Produces: src/wfg/engine/document/SchemaTable.generated.h, from
          docs/parameters/godot-parameters.csv.
Usage:    python3 scripts/generate-schema.py [--check] [--self-test] [--out PATH]
          --check writes nothing and exits 1 if the committed file has drifted,
          or if the literal or scope checker fails its own cases.
          --self-test runs those cases and nothing else.
Build requirements: python3 and its standard library. Nothing else.

WHY GENERATE IT AT ALL

The parameter table is meant to be added to as the engine grows, and a row in it
has to reach four places: the document schema, the parameter tree, the RELAX NG
schema and the OSCQuery reply. WFS-DIY keeps three of those by hand and pays for
it with a runtime auditor whose whole job is to log the drift; the point of
generating is that adding a row is one edit rather than four, and that the four
cannot disagree.

WHY THE OUTPUT IS COMMITTED

So that a clone with no Python builds. The generated header is a normal source
file in git; the generator is how you change it, and `--check` in CI is what
stops the two diverging. Same shape as scripts/check-claude-md.py, and for the
same reason: two things that must agree need something that checks they do.

WHAT THIS FILE DOES NOT DECIDE

Containment - which element may contain which - is not in the CSV, because the
CSV has one row per attribute and containment is a property of elements. It is
seven lines in Schema.cpp, written by hand, next to a comment saying so.
"""

import argparse
import contextlib
import csv
import io
import math
import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
CSV_PATH = REPO_ROOT / "docs" / "parameters" / "godot-parameters.csv"

# THE SAME ROWS SAID FOR SOMEBODY RUNNING A SHOW (2026-12-01): owner, address
# and a sentence or two with none of the design's reasons, which is what an AI
# agent reads. A file of its own so that the table's six hundred lines, and the
# history git keeps of each, stay as they are, and so the words can be read as
# words. A row with no line here is published with an empty `plain`.
PLAIN_PATH = REPO_ROOT / "docs" / "parameters" / "godot-parameters-plain.csv"
OUT_PATH = REPO_ROOT / "src" / "wfg" / "engine" / "document" / "SchemaTable.generated.h"

# The owners a row may name. What each one MEANS - which document element
# carries it, whether a Group inherits a Cue's rows - is Schema.cpp's business,
# not this script's: a generator that decides things is a generator people have
# to read before they can trust its output. This one transcribes.
#   The plural tokens are CONTAINERS rather than objects: `lists` is the
#   collection of cue lists and `runs` is the collection of runs, so their rows
#   are addressed /godot/list/order and /godot/run/order - with no identifier in
#   the middle, because there is only one of each. The address segment stays
#   singular on purpose: /godot/list/<id>/standby and /godot/list/focus are the
#   same container read two ways, and a client walking the tree should not have
#   to know that one of them is spelled differently.
KNOWN_OWNERS = ("engine", "document", "list", "lists", "cue", "group", "mount",
                # The installed device presets (namespace draft §57, AFN):
                # runtime rows under /godot/preset/<slug>, never stored.
                "preset",
                # Redundancy (namespace draft §58): a CONTAINER token like
                # `network`, addressed /godot/pair/sending with no identifier
                # in the middle, since a machine has one of it. The machine's
                # rows, runtime and never stored (AGC).
                "pair",
                "audio", "bus", "media", "route", "range", "section", "run", "runs",
                # A point somebody marked in a sound's or a movie's material
                # (namespace draft §81): /godot/marker/<id>, flat as a range.
                "marker",
                # What a cue that sounds carries whatever its source - level,
                # routing, the DCA, the EQ, the inserts, the sends (Phase 9b,
                # namespace draft 18.2). A media cue and a mic cue both carry
                # it; `media` keeps what is about a file.
                "sound",
                # A live input played as a cue (Phase 9b, decision BW): the
                # named input it takes, the rack channel it plays through and
                # its fade-in. Its sound rows are `sound`'s.
                "mic",
                # What a sampler group's member carries, a sound or a picture
                # (namespace draft §49, ABB): the strip it is played from, how
                # a press and a release play it, and where its fader waits.
                # A media cue and a video cue both carry it.
                "member",
                # The mapping a cue's DCA mark carries (namespace draft §50, ABT):
                # the picture's curve and the sound's offset. A media, a mic, a
                # video cue and a group all carry it.
                "mark",
                # A process cue: its patch, as Pure Data-s text (namespace draft 51).
                "process",
                # A script cue (namespace draft 66, AMM): its language, its source
                # and its MIDI ports.
                "script",
                # A radio cue (namespace draft 161, BOR): the receiver and the
                # channel or pack whose mic it watches.
                "radio",
                # A timecode cue (namespace draft 59, AHD): MTC or LTC, where its
                # code starts and how long it runs.
                "timecode",
                # The show's timecode settings (namespace draft 59, AHE): a
                # CONTAINER token like `network`, addressed /godot/sync/frameRate
                # with no identifier in the middle - the rate, where MTC and LTC
                # leave, how loud LTC is. Named `sync` and not `timecode`, which
                # the cue kind already is.
                "sync",
                # What a time group's member carries (namespace draft 60, AIJ):
                # the time it starts at and how it chases the code. A sound, a
                # picture and a group all carry it, as `member` is carried.
                "timed",
                # A serial port (namespace draft 51, ACR; PC.10): an Arduino on
                # USB, its path on this machine and its speed.
                "serial",
                # `transport` was `stop` until 2026-09-22. A cue that ADVANCES
                # is not a cue that stops, and the verb list had grown past the
                # name: hard, fade, afterMember, afterIteration, advance - the
                # last of which says "do not stop, move on".
                "fade", "transport", "osc", "trigger", "midi", "port", "start", "fx",
                # A binding (namespace draft 74): a control in the room wired to
                # a number, scaled into its range; and the show's collection of
                # them, made with the first, whose `order` lists them.
                "binding", "bindings",
                # An OSC cue's further messages (namespace draft 45): the cue's
                # own address and value are its first, each <Message> one more.
                # And a curve moving one value of the cue's own message or of
                # a further one over the cue's clock.
                "message", "curve",
                # And the OSC cue armed for recording its curves (O.9): which,
                # which curves, whether a pass runs - tonight's, never stored.
                "curves",
                # Phase 4's slots (PRD 3.9e). `slot` is what both declared kinds
                # share and what a Feed refers to; `processorInput` and
                # `rackChannel` are what each kind adds. There is no `rack`:
                # Audio/Rack is a container element like Mounts and carries no
                # rows of its own.
                # `ports` is the MidiPorts container, addressed /godot/port/inputs
                # with no identifier in the middle, as `lists` is.
                "ports",
                # The show's own network side. `network` is a CONTAINER token
                # like `lists`, addressed /godot/network/strictSenders with no
                # identifier in the middle, because a show has one of it.
                "network",
                "slots", "slot", "processorInput", "rackChannel", "feed", "insert",
                # A cue's send into a mix channel, at a level. A sibling of
                # `feed` rather than of `route`: both name a destination the
                # designer chose and carry what reaching it costs, while a
                # route carries a matrix.
                "send",
                # Phase 6 (2026-09-23). A SURFACE is a box of faders and pads
                # the show talks to through declared ports; a STRIP is one
                # position on it and the fourth slot kind, so it is addressed
                # /godot/slot/<id> and carries `slot` rows beside its own; a
                # DCA is a trim cues and groups are marked with (PRD 3.28).
                # `surfaces` and `dcas` are CONTAINER tokens like `lists`.
                "surfaces", "surface", "strip", "dcas", "dca",
                # Phase 9a (2026-09-23, decision AE). The show's PLUGIN SET:
                # the processors every voice carries, declared once as the
                # tracks are. `plugins` is a CONTAINER token like `dcas`,
                # addressed /godot/plugin/order beside /godot/plugin/<id>.
                "plugins", "plugin",
                # Phase 9b (2026-09-26, namespace draft 18.2). The show's NAMED
                # INPUTS, the other side of the interface from the buses:
                # `inputs` is a CONTAINER token like `plugins`, addressed
                # /godot/input/order beside /godot/input/<id>.
                "inputs", "input",
                # Phase 8a (2026-10-06, namespace draft 35). A VIDEO cue, and
                # what it is laid onto and shown through: a CANVAS is the flat
                # picture cues are laid onto, an OUTPUT a display showing one
                # canvas through its mapping (the author's words). `canvases`
                # and `videoOutputs` are CONTAINER tokens like `dcas`,
                # addressed /godot/canvas/order beside /godot/canvas/<id>.
                "video", "canvases", "canvas", "videoOutputs", "videoOutput",
                # Namespace draft 40 (2026-10-07, WY): a ZONE is a further canvas
                # on an output through a warp of its own, a child of the output.
                "zone",
                # Namespace draft 44 (2026-10-08, YB): a VIDEO INPUT, a picture
                # another program sends, which a capture cue shows; and a VIDEO
                # INSERT (YE), a cue's picture to another program and back -
                # `videoInsert`, since `insert` is a sound's plugin's.
                # `videoInputs` and `videoInserts` are CONTAINER tokens.
                "videoInputs", "videoInput", "videoInserts", "videoInsert",
                # Namespace draft 38 (2026-10-07). The show's CUE TEMPLATES: a
                # set of a cue's settings kept under a name, a new cue born with
                # them. `cueTemplates` is a CONTAINER token like `canvases`,
                # addressed /godot/cueTemplate/order beside /godot/cueTemplate/<id>.
                "cueTemplates", "cueTemplate")

VALUE_TYPES = {
    "s": "string",
    "i": "integer",
    "h": "integer64",
    "f": "number",
    "d": "number",
    "T": "boolean",
    "b": "blob",
}

# A trailing `*` on the type tag means "a list of these", not a different type.
# `d*` is a run of doubles: one attribute holding N numbers, space separated in
# the document, N arguments on the wire. It is spelled as a suffix rather than as
# its own tag because everything else about the row - the range, the unit, the
# panic value - applies to each ELEMENT, and a separate type would have made all
# of that ambiguous.
LIST_SUFFIX = "*"

ACCESS = {"r": "read", "w": "write", "rw": "readWrite"}
KINDS = {"state": "state", "event": "event"}
PERSIST = {"none": "none", "show": "show", "state": "state"}

# WHOSE THE VALUE IS (namespace draft §58, RD.3, decision AGC), the `scope`
# column: blank for the show's, which is nearly every row, or `machine` for a
# row that names something on the computer the show runs on - its audio
# interface, a MIDI port's device, a serial path, a display. Two machines
# playing one show have two sets of hardware, so a machine row is never sent
# down the redundancy link, never compared between the two, and never a step of
# undo. ONE SPELLING EACH: `show` written out is refused, so the table cannot
# drift into two ways of saying the same thing.
SCOPES = {"": "show", "machine": "machine"}

# WHAT A PARAMETER RESTS AT (PRD 4.6), the `panic` column: one of these two
# policies, or one literal value of the row's own type. The two words ALWAYS
# mean the policy, so a string row cannot rest at the text "park" or "snap".
PANIC_POLICIES = ("park", "snap")

# A LITERAL IS SPELLED THE WAY THE ENGINE'S OWN READERS TAKE IT, and no looser.
# Schema::parseValue reads a whole number with std::from_chars - an optional
# '-', digits, nothing else - and a number with osc::parseDouble: an optional
# sign, digits with at most one dot, an optional exponent, finite. Python's
# int() and float() also take '1_000', surrounding spaces, 'nan' and 'inf', and
# `\d` takes any script's digits, so the shape is checked first, with [0-9] and
# anchored at \Z, and the conversion only after it.
INTEGER_SHAPE = re.compile(r"-?[0-9]+\Z")
NUMBER_SHAPE = re.compile(r"[+-]?(?:[0-9]+\.?[0-9]*|\.[0-9]+)(?:[eE][+-]?[0-9]+)?\Z")
INTEGER_LIMITS = {"i": (-2**31, 2**31 - 1), "h": (-2**63, 2**63 - 1)}

# The largest finite float32. An `f` row goes on the wire as one, so a literal
# past it would become an infinity the moment it left - finite as text, and
# refused by every receiver as a value.
FLOAT32_MAX = 3.4028234663852886e38

# How a list row's value is split into its elements: the document's own
# separators, which are std::isspace's in the C locale.
LIST_SEPARATORS = re.compile(r"[ \t\n\v\f\r]+")


def fail(message):
    print("generate-schema: " + message, file=sys.stderr)
    raise SystemExit(2)


def check_literal(label, column, text, type_tag, has_min, low, has_max, high, enum_values):
    """Fails unless `text` is ONE value the row's own type reads, inside the
    row's own range or enum - the answer Schema::parseValue would give.

    A value the document reader would refuse must not reach the generated
    table at all: the default because a show would be written with what its
    own schema rejects, the panic value because it is what a parameter is
    promised to rest at."""
    def refuse(why):
        fail("%s: %s %r %s" % (label, column, text, why))

    if type_tag == "b":
        refuse("cannot be written: a blob has no literal")

    if type_tag == "T":
        if text not in ("true", "false"):
            refuse("is not true or false")
        return

    if type_tag == "s":
        if enum_values and text not in enum_values:
            refuse("is not one of %s" % "|".join(enum_values))
        return

    if type_tag in INTEGER_LIMITS:
        if not INTEGER_SHAPE.match(text):
            refuse("is not a whole number (digits and an optional '-', nothing else)")

        value = int(text)
        least, most = INTEGER_LIMITS[type_tag]

        if value < least or value > most:
            refuse("does not fit the %s-bit integer an `%s` row holds"
                   % (32 if type_tag == "i" else 64, type_tag))
    else:
        if not NUMBER_SHAPE.match(text):
            refuse("is not a number (a sign, digits with one dot, an exponent; no nan or inf)")

        value = float(text)

        if not math.isfinite(value):
            refuse("is not a finite number")

        if type_tag == "f" and abs(value) > FLOAT32_MAX:
            refuse("does not fit the 32-bit float an `f` row holds")

    if has_min and value < low:
        refuse("is below the row's minimum, %s" % repr(low))

    if has_max and value > high:
        refuse("is above the row's maximum, %s" % repr(high))


# THE CHECKER'S OWN CASES: (type tag, range, text, accepted). Run by --self-test
# and by every --check, so that the ctest `schema.generated` goes red the day
# the rule loosens - the table's own rows all say `park` today, and a checker
# that only ever meets `park` would never be caught taking a word for a number.
LITERAL_CASES = (
    ("d", "0..60", "10", True),
    ("d", "0..60", "0.5", True),
    ("d", "0..60", "+1", True),
    ("d", "0..60", ".5", True),
    ("d", "0..60", "1.", True),
    ("d", "0..60", "1e1", True),
    ("d", "0..60", "61", False),
    ("d", "0..60", "-1", False),
    ("d", "", "loud", False),
    ("d", "", "nan", False),
    ("d", "", "inf", False),
    ("d", "", "1e999", False),
    ("d", "", "1_0", False),
    ("d", "", " 1", False),
    ("d", "", "1e", False),
    ("d", "", ".", False),
    ("d", "", chr(0x0661), False),        # an Arabic-Indic one, which `\d` would take
    ("d", "", "0,5", False),              # the French decimal comma: no numeric type takes it
    ("d", "", "0x10", False),
    ("d", "", "3.5e38", True),            # a double holds it ...
    ("f", "", "3.5e38", False),           # ... a float does not
    ("f", "", "-3.5e38", False),
    ("f", "", "3.4e38", True),
    ("f", "-60..10", "-60", True),
    ("f", "-60..10", "0.25", True),
    ("f", "-60..10", "11", False),
    ("f", "", "0,5", False),
    ("f", "", "nan", False),
    ("i", "0..", "3", True),
    ("i", "0..", "-1", False),
    ("i", "", "+3", False),
    ("i", "", "2.5", False),
    ("i", "", "1e3", False),              # a whole number, but not spelled as one
    ("i", "", "0x10", False),
    ("i", "", "0,5", False),
    ("i", "", "2147483648", False),
    ("h", "", "2147483648", True),
    ("h", "", "9223372036854775808", False),
    ("h", "", "0,5", False),
    ("T", "", "0,5", False),
    ("s", "", "Silence", True),
    ("s", "timeline|sequence", "sequence", True),
    ("s", "timeline|sequence", "sequnce", False),
    ("T", "", "false", True),
    ("T", "", "0", False),
    ("T", "", "True", False),
    ("b", "", "", False),
)


# AND THE SCOPE'S: (text as the field holds it, what it reads as, or None for a
# refusal). The last is a description with an unquoted comma and nothing after
# it, whose tail lands in `scope` - the one way the optional last column could
# hide the truncation the field count exists to catch, and it does not.
SCOPE_CASES = (
    ("", "show"),
    ("machine", "machine"),
    (" machine", "machine"),
    ("show", None),
    ("Machine", None),
    ("machines", None),
    (" and the rest of the sentence.", None),
)


def parse_scope(text, row_label):
    """The `scope` column: "show" for a blank one, "machine", or a refusal."""
    scope = (text or "").strip()

    if scope not in SCOPES:
        fail("%s: scope %r is neither blank (the show's) nor machine.\n"
             "    If it is the end of a sentence, the description holds a comma and must be\n"
             "    double-quoted (RFC 4180)." % (row_label, text))

    return SCOPES[scope]


def self_test():
    wrong = []

    for text, expected in SCOPE_CASES:
        try:
            with contextlib.redirect_stderr(io.StringIO()):
                found = parse_scope(text, "self-test")
        except SystemExit:
            found = None

        if found != expected:
            wrong.append("scope %r: read as %r, should be %r" % (text, found, expected))

    for type_tag, range_text, text, accepted in LITERAL_CASES:
        has_min, low, has_max, high, enum_values = parse_range(range_text, "self-test")

        try:
            with contextlib.redirect_stderr(io.StringIO()):
                check_literal("self-test", "panic", text, type_tag,
                              has_min, low, has_max, high, enum_values)
            refused = False
        except SystemExit:
            refused = True

        if refused == accepted:
            wrong.append("%s %r in %r: %s" % (type_tag, text, range_text,
                                              "refused, should be taken" if refused
                                              else "taken, should be refused"))

    if wrong:
        print("generate-schema: the literal and scope checkers fail their own cases:\n    "
              + "\n    ".join(wrong), file=sys.stderr)
        return 1

    return 0


def cpp_string(text):
    """A C++ string literal. Escapes only what has to be escaped, so the
    generated file stays readable in a diff."""
    out = []
    for ch in text:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ord(ch) < 0x20:
            out.append("\\x%02x" % ord(ch))
        else:
            out.append(ch)
    return '"' + "".join(out) + '"'


def sv(text):
    """A C++ string_view literal: the string with its length (see render)."""
    return cpp_string(text) + "sv"


def parse_range(text, row_label):
    """`min..max` with either end optional, or an enum as `a|b|c`, or blank.

    Returns (has_min, min, has_max, max, [enum values])."""
    text = (text or "").strip()
    if not text:
        return (False, 0.0, False, 0.0, [])

    if "|" in text:
        values = [v.strip() for v in text.split("|")]
        if any(not v for v in values):
            fail("%s: empty value in enum %r" % (row_label, text))
        return (False, 0.0, False, 0.0, values)

    if ".." not in text:
        fail("%s: range %r is neither `min..max` nor an `a|b|c` enum" % (row_label, text))

    low, _, high = text.partition("..")
    low, high = low.strip(), high.strip()

    def number(part):
        try:
            return float(part)
        except ValueError:
            fail("%s: %r in range %r is not a number" % (row_label, part, text))

    return (bool(low), number(low) if low else 0.0,
            bool(high), number(high) if high else 0.0, [])


# Where csv.DictReader files the fields of a row that has too many of them. It
# has to be given a name, because the default is None and a row with too FEW
# fields uses None as its missing VALUES - so without this the two cases would
# be indistinguishable.
OVERFLOW = "__overflow__"


def read_rows():
    if not CSV_PATH.is_file():
        fail("no parameter table at %s" % CSV_PATH)

    with CSV_PATH.open(newline="", encoding="utf-8") as handle:
        reader = csv.DictReader(handle, restkey=OVERFLOW, restval=None)
        expected = ["owner", "address", "type", "access", "default", "range",
                    "unit", "kind", "rate_cap", "anticipatable", "panic",
                    "persist", "refers", "description", "scope"]
        if reader.fieldnames != expected:
            fail("the table's columns changed.\n    expected: %s\n    found:    %s"
                 % (",".join(expected), ",".join(reader.fieldnames or [])))
        rows = list(reader)

    # THE FIELD COUNT, and this check exists because its absence cost nine
    # truncated descriptions before anyone noticed.
    #
    # `description` is the last column and it is prose, so it is the one that
    # attracts commas. RFC 4180 says a field containing one must be quoted;
    # DictReader does not object when it is not. It files everything past the
    # last column under restkey and hands back a description cut off at the
    # first comma, and the row still looks perfectly well formed.
    #
    # Those descriptions are not decoration. They become the DESCRIPTION an
    # OSCQuery client shows someone at 2 a.m. and the documentation in the
    # published RELAX NG grammar, and a sentence that stops mid-clause is
    # exactly the kind of wrong that reads as deliberate.
    for number, row in enumerate(rows, start=2):     # line 1 is the header
        label = "%s:%d" % (CSV_PATH.name, number)

        if OVERFLOW in row:
            fail("%s: %d fields, expected %d.\n"
                 "    A field containing a comma must be double-quoted (RFC 4180).\n"
                 "    kept: %r\n"
                 "    lost: %r\n"
                 "    fix:  wrap the whole description in double quotes."
                 % (label, len(reader.fieldnames) + len(row[OVERFLOW]),
                    len(reader.fieldnames), row["description"],
                    ",".join(row[OVERFLOW])))

        # THE LAST COLUMN MAY BE LEFT OFF. `scope` was added last (RD.3) and
        # nearly every row is the show's, so a row may stop at its description
        # and reads as blank: six hundred lines of the table, and the history
        # `git blame` keeps of each, stayed as they were. Nothing else may be
        # missing, and a description whose unquoted comma pushes its tail into
        # `scope` is refused there, by parse_scope, so the field count above
        # still catches every truncation it was written for.
        if row.get("scope") is None:
            row["scope"] = ""

        short = [name for name, value in row.items() if value is None]

        if short:
            fail("%s: %d fields, expected %d. Missing: %s"
                 % (label, len(reader.fieldnames) - len(short),
                    len(reader.fieldnames), ", ".join(short)))

    return rows


def read_plain():
    """The plain lines by (owner, address). Every one must name a row of the
    table, once: a line for a row that was renamed or removed would otherwise
    say nothing to anybody, without a word."""
    if not PLAIN_PATH.is_file():
        return {}

    with PLAIN_PATH.open(newline="", encoding="utf-8") as handle:
        reader = csv.DictReader(handle, restkey=OVERFLOW, restval=None)
        expected = ["owner", "address", "plain"]
        if reader.fieldnames != expected:
            fail("%s: the columns changed.\n    expected: %s\n    found:    %s"
                 % (PLAIN_PATH.name, ",".join(expected), ",".join(reader.fieldnames or [])))
        rows = list(reader)

    plain = {}

    for number, row in enumerate(rows, start=2):
        label = "%s:%d" % (PLAIN_PATH.name, number)

        if OVERFLOW in row or any(value is None for value in row.values()):
            fail("%s: expected 3 fields. A field containing a comma must be double-quoted (RFC 4180)."
                 % label)

        key = (row["owner"].strip(), row["address"].strip())
        text = row["plain"].strip()

        if key in plain:
            fail("%s: %s/%s has a plain line twice" % (label, key[0], key[1]))

        if not text:
            fail("%s: %s/%s has an empty plain line; leave the row out instead" % (label, key[0], key[1]))

        plain[key] = text

    return plain


def build(rows):
    """One entry per row, in the table's own order, so the generated array
    reads the way a person grouped it rather than the way a sort would."""
    entries = []
    seen = set()
    plain = read_plain()

    for number, row in enumerate(rows, start=2):     # line 1 is the header
        label = "%s:%d" % (CSV_PATH.name, number)
        owner = row["owner"].strip()

        if owner not in KNOWN_OWNERS:
            fail("%s: unknown owner %r (expected one of %s)"
                 % (label, owner, ", ".join(KNOWN_OWNERS)))

        address = row["address"].strip()
        if not address:
            fail("%s: empty address" % label)

        type_tag = row["type"].strip()
        is_list = type_tag.endswith(LIST_SUFFIX)

        if is_list:
            type_tag = type_tag[:-len(LIST_SUFFIX)]

        if type_tag not in VALUE_TYPES:
            fail("%s: unknown type %r" % (label, type_tag))

        # A list of booleans or blobs has no spelling in the document and no
        # caller; refusing it here is cheaper than discovering it in RelaxNg.
        if is_list and type_tag in ("T", "b"):
            fail("%s: %r cannot be a list" % (label, type_tag + LIST_SUFFIX))

        access = row["access"].strip()
        if access not in ACCESS:
            fail("%s: unknown access %r" % (label, access))

        kind = row["kind"].strip()
        if kind not in KINDS:
            fail("%s: unknown kind %r" % (label, kind))

        persist = row["persist"].strip()
        if persist not in PERSIST:
            fail("%s: unknown persist %r" % (label, persist))

        rate_cap = row["rate_cap"].strip()
        try:
            rate_cap_value = float(rate_cap) if rate_cap else 0.0
        except ValueError:
            fail("%s: rate_cap %r is not a number" % (label, rate_cap))

        anticipatable = row["anticipatable"].strip().lower()
        if anticipatable not in ("yes", "no"):
            fail("%s: anticipatable must be yes or no, found %r" % (label, anticipatable))

        # WHAT AN IDENTIFIER-VALUED ATTRIBUTE POINTS AT, blank when it points at
        # nothing. An owner word, so the same vocabulary the first column uses:
        # a `cue`, a `list`, a `bus`, a `port`.
        #
        # Checked against KNOWN_OWNERS here rather than left as free text,
        # because the whole value of writing it down is that one place decides
        # what a reference is - and a typo that named `cues` would be a check
        # that silently never fired.
        refers = (row["refers"] or "").strip()

        if refers and refers not in KNOWN_OWNERS:
            fail("%s: refers %r is not an owner (expected one of %s)"
                 % (label, refers, ", ".join(KNOWN_OWNERS)))

        has_min, low, has_max, high, enum_values = parse_range(row["range"], label)

        default = (row["default"] or "").strip()

        # An enum's default has to be one of its values, or the document can be
        # written with a value the schema then rejects.
        if enum_values and default and default not in enum_values:
            fail("%s: default %r is not one of %s" % (label, default, "|".join(enum_values)))

        # And any default, by the rule a panic literal meets below: the document
        # reader parses it as the row's type, so a default it would refuse is a
        # show written with a value its own schema rejects. A list's default is
        # checked element by element, as the reader takes it.
        if default:
            for element in ([e for e in LIST_SEPARATORS.split(default) if e] if is_list else [default]):
                check_literal(label, "default", element, type_tag,
                              has_min, low, has_max, high, enum_values)

        # WHAT THE ROW RESTS AT (PRD 4.6): a policy, or one value of its own
        # type. Nothing applies the value yet (devplan Phase 10); what is
        # checked here is that it is one, so the day something applies it there
        # is no row to discover that says `loud` where a number belongs.
        #   An event has no value at any given time, so it has none to rest at.
        # A list rests element by element (SchemaTypes.h), and how one literal
        # would stand for N elements, on the wire and in OSCQuery's PANIC, is
        # not decided - so a list takes a policy only, until it is.
        panic = (row["panic"] or "").strip()

        if not panic:
            fail("%s: panic is empty; say park, snap or the value it rests at" % label)

        if panic not in PANIC_POLICIES:
            if kind == "event":
                fail("%s: an event has no value to rest at; its panic is park or snap" % label)

            if is_list:
                fail("%s: %r rests element by element; its panic is park or snap"
                     % (label, type_tag + LIST_SUFFIX))

            check_literal(label, "panic", panic, type_tag, has_min, low, has_max, high, enum_values)

        scope = parse_scope(row["scope"], label)

        key = (owner, address)
        if key in seen:
            fail("%s: %s/%s is defined twice" % (label, owner, address))
        seen.add(key)

        entries.append({
                "owner": owner,
                "name": address,
                "type": VALUE_TYPES[type_tag],
                "typeTag": type_tag,
                "isList": is_list,
                "access": ACCESS[access],
                "kind": KINDS[kind],
                "default": default,
                "hasDefault": bool(default),
                "hasMin": has_min, "min": low,
                "hasMax": has_max, "max": high,
                "enum": enum_values,
                "unit": (row["unit"] or "").strip(),
                "rateCap": rate_cap_value,
                "anticipatable": anticipatable == "yes",
                "panic": panic,
                "persist": PERSIST[persist],
                "scope": scope,
                "refers": refers,
                "description": (row["description"] or "").strip(),
                "plain": plain.get(key, ""),
        })

    unknown = sorted(set(plain) - seen)

    if unknown:
        fail("%s: plain lines for rows the table does not have: %s"
             % (PLAIN_PATH.name, ", ".join("%s/%s" % k for k in unknown)))

    return entries


def number_literal(value):
    """A C++ double literal that reads back as the same value. Kept short for
    the common cases so the generated table stays legible."""
    if value == int(value) and abs(value) < 1e15:
        return "%d.0" % int(value)
    return repr(value)


def render(entries):
    lines = []
    add = lines.append

    add("/*")
    add("    This file is part of Go.dot — https://github.com/pob31/go.dot")
    add("")
    add("    Copyright (C) 2026 Pierre-Olivier Boulant")
    add("")
    add("    Go.dot is free software: you can redistribute it and/or modify it under the")
    add("    terms of the GNU General Public License as published by the Free Software")
    add("    Foundation, either version 3 of the License, or (at your option) any later")
    add("    version. Go.dot is distributed in the hope that it will be useful, but")
    add("    WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY")
    add("    or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License")
    add("    (LICENSE, at the repository root) for more details.")
    add("")
    add("    SPDX-License-Identifier: GPL-3.0-or-later")
    add("*/")
    add("")
    add("#pragma once")
    add("")
    add("/*")
    add("    GENERATED FILE — do not edit.")
    add("")
    add("    Written by scripts/generate-schema.py from")
    add("    docs/parameters/godot-parameters.csv. To change anything here, change a")
    add("    row in that file and run the generator; the test `schema.generated` fails")
    add("    if the two disagree, so a hand edit here does not survive CI.")
    add("")
    add("    It is committed rather than generated at build time so that a clone with")
    add("    no Python still builds.")
    add("*/")
    add("")
    add("#include <wfg/engine/document/SchemaTypes.h>")
    add("")
    add("namespace wfg::doc::generated")
    add("{")

    # EVERY STRING WITH ITS LENGTH WRITTEN (`sv`), because Clang counts a
    # plain literal's characters one constexpr step at a time to make a
    # string_view of it, and the plain lines (2026-12-01) took the table past
    # its million-step limit: "constexpr evaluation hit maximum step limit" in
    # CI's Clang 21 job, with GCC and MSVC silent. The suffix hands the length
    # over and counts nothing, however long the table grows.
    add("    using namespace std::string_view_literals;")
    add("")

    # Enum values need somewhere to live: AttributeRow holds a pointer and a
    # count, so a braced list inline in the table would have nothing to point
    # at. One named array per row that has an enum, emitted first.
    enum_arrays = {}

    for e in entries:
        if not e["enum"]:
            continue
        symbol = "enum_%s_%s" % (e["owner"], e["name"])
        enum_arrays[(e["owner"], e["name"])] = symbol
        add("    inline constexpr std::string_view %s[] = { %s };"
            % (symbol, ", ".join(sv(v) for v in e["enum"])))

    if enum_arrays:
        add("")

    add("    inline constexpr AttributeRow attributes[] =")
    add("    {")

    for e in entries:
        enum_literal = enum_arrays.get((e["owner"], e["name"]), "nullptr")
        add("        { %s, %s," % (sv(e["owner"]), sv(e["name"])))
        add("          ValueType::%s, '%s', %s, Access::%s, Kind::%s, Persist::%s, Scope::%s,"
            % (e["type"], e["typeTag"], "true" if e["isList"] else "false",
               e["access"], e["kind"], e["persist"], e["scope"]))
        add("          %s, %s," % ("true" if e["hasDefault"] else "false", sv(e["default"])))
        add("          %s, %s, %s, %s," % ("true" if e["hasMin"] else "false", number_literal(e["min"]),
                                           "true" if e["hasMax"] else "false", number_literal(e["max"])))
        add("          %s, %d," % (enum_literal, len(e["enum"])))
        add("          %s, %s, %s, %s," % (sv(e["unit"]), number_literal(e["rateCap"]),
                                           "true" if e["anticipatable"] else "false",
                                           sv(e["panic"])))
        add("          %s," % sv(e["refers"]))
        add("          %s," % sv(e["description"]))
        add("          %s }," % sv(e["plain"]))

    add("    };")
    add("}")
    add("")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true",
                        help="write nothing; exit 1 if the committed file has drifted")
    parser.add_argument("--self-test", action="store_true",
                        help="run the literal checker's own cases and nothing else")
    parser.add_argument("--out", default=None, help="write somewhere else than the default")
    args = parser.parse_args()

    if args.self_test or args.check:
        if self_test() != 0:
            return 1

        if args.self_test:
            print("generate-schema: the literal and scope checkers pass their %d and %d cases"
                  % (len(LITERAL_CASES), len(SCOPE_CASES)))
            return 0

    entries = build(read_rows())
    text = render(entries)
    out = Path(args.out) if args.out else OUT_PATH

    if args.check:
        if not out.is_file():
            print("generate-schema: %s does not exist; run the generator" % out, file=sys.stderr)
            return 1

        current = out.read_text(encoding="utf-8")
        if current == text:
            print("generate-schema: %s is up to date" % out.name)
            return 0

        print("generate-schema: %s has drifted from %s.\n"
              "    Run: python3 scripts/generate-schema.py\n"
              "    The table is the source; the header is its output."
              % (out.name, CSV_PATH.name), file=sys.stderr)

        import difflib
        for line in difflib.unified_diff(current.splitlines(), text.splitlines(),
                                         fromfile="committed", tofile="generated",
                                         lineterm=""):
            print("      " + line, file=sys.stderr)
        return 1

    out.parent.mkdir(parents=True, exist_ok=True)
    # newline="\n" on purpose: this is a source file, and .gitattributes pins
    # *.h to LF. Letting Python translate would make the drift check fail on
    # Windows and pass everywhere else.
    out.write_text(text, encoding="utf-8", newline="\n")
    print("generate-schema: wrote %s (%d rows)" % (out.name, len(entries)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

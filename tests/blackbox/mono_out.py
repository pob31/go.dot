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
"""A stereo sound on a show whose only output is one mono channel (2026-12-02).

The author, with a show of one mono mix and a recording whose sound was on the
right: "No sound out whatever the balance." Two faults, both only where the
show has exactly one output channel:

    - the cue's output stage asked the graph for a buffer as wide as the show's
      outputs, one, so a stereo sound reached it without its right side and the
      fold of two sides onto one summed the left with nothing;
    - Tracktion's mix, two channels wide inside, was folded onto the one-channel
      device at half each, so whatever did arrive left 6 dB low.

Played here through the whole of it, a show with one mono mix and then one with
one mono direct out, a file with a steady level on the RIGHT only:

    - the render is one channel wide, the show's one output;
    - a mix at rest carries half the right (namespace draft 42's half each);
    - leaned fully right it carries the right alone, at its own level;
    - leaned fully left, nothing;
    - a mono sound into the mono mix is at its own level;
    - a direct out is the plain merge: half the right.
"""

import argparse
import socket
import struct
import sys
import tempfile
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import common  # noqa: E402
import first_sound  # noqa: E402
from common import Report, Server  # noqa: E402

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
FIXTURE = REPO_ROOT / "tests" / "fixtures" / "bundles" / "aux-send"

RATE = 48000
BLOCK = 64
RIGHT = 0.25

MIX_SHOW = """<Show>
  <Lists>
    <List id="MN000001" name="Sound">
      <Media id="MN000002" channels="2" file="right.wav" name="Right only" number="1">
        <Send id="MN000004" bus="MN000003"{place}/>
      </Media>
    </List>
  </Lists>
  <Mounts/>
  <Audio tracks="1">
    <Bus id="MN000003" kind="mix" name="Mix 1"/>
  </Audio>
  <MidiPorts/>
  <Network/>
  <Surfaces/>
  <Dcas/>
</Show>
"""

MONO_SOUND_SHOW = """<Show>
  <Lists>
    <List id="MN000001" name="Sound">
      <Media id="MN000002" channels="1" file="mono.wav" name="Mono" number="1">
        <Send id="MN000004" bus="MN000003"/>
      </Media>
    </List>
  </Lists>
  <Mounts/>
  <Audio tracks="1">
    <Bus id="MN000003" kind="mix" name="Mix 1"/>
  </Audio>
  <MidiPorts/>
  <Network/>
  <Surfaces/>
  <Dcas/>
</Show>
"""

DIRECT_SHOW = """<Show>
  <Lists>
    <List id="MN000001" name="Sound">
      <Media id="MN000002" channels="2" directOut="MN000003" file="right.wav" name="Right only" number="1"/>
    </List>
  </Lists>
  <Mounts/>
  <Audio tracks="1">
    <Bus id="MN000003" name="Out 1"/>
  </Audio>
  <MidiPorts/>
  <Network/>
  <Surfaces/>
  <Dcas/>
</Show>
"""


def write_right_only(path: Path, seconds: float = 20.0) -> None:
    """Stereo, silence on the left and a steady level on the right."""
    frames = int(RATE * seconds)
    right = int(RIGHT * 32767)
    with wave.open(str(path), "wb") as out:
        out.setnchannels(2)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(struct.pack("<" + "hh" * frames, *([0, right] * frames)))


def write_mono(path: Path, seconds: float = 20.0) -> None:
    """One channel at the same steady level."""
    frames = int(RATE * seconds)
    with wave.open(str(path), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(struct.pack("<" + "h" * frames, *([int(RIGHT * 32767)] * frames)))


def heard(report: Report, room: Path, name: str, show: str, locale: "str | None") -> "tuple[int, float] | None":
    """Plays the show's one cue and answers (render channels, level on the first), or None."""
    bundle = common.copy_bundle(FIXTURE, room / name)
    (bundle / "show.xml").write_text(show, encoding="utf-8", newline="\n")
    (bundle / "media").mkdir(exist_ok=True)
    write_right_only(bundle / "media" / "right.wav")
    write_mono(bundle / "media" / "mono.wav")
    render = room / f"{name}.wav"

    with Server(bundle, locale=locale, sample_rate=RATE, buffer_size=BLOCK, hosted=True,
                render=render, engine_folder=room / f"{name}-engine") as server:
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            if not common.wait_until(lambda: first_sound.frames_on_disk(render) >= RATE // 2, timeout=30.0):
                report.check(False, f"{name}: the render runs")
                return None

            went_at = first_sound.frames_on_disk(render)
            #  Fired by name: the bundle copied is another show's, and its state names no cue of this one.
            sock.sendto(common.osc_encode("/godot/cmd/cue/fire", ["MN000002"]), (common.HOST, server.osc_port))

            if not common.wait_until(lambda: first_sound.frames_on_disk(render) >= went_at + RATE * 3, timeout=40.0):
                report.check(False, f"{name}: the render runs three seconds past GO")
                return None

            first_sound.wait_for_render_tail(render)
        finally:
            sock.close()

    channels, data = first_sound.read_render(render)

    if channels < 1 or not data or len(data[0]) < RATE:
        report.check(False, f"{name}: the render holds a second of sound", f"{channels} channel(s)")
        return None

    #  The steady level, read off the last second: a constant, so its peak is its level.
    return channels, max(abs(sample) for sample in data[0][-RATE:])


def near(value: float, wanted: float) -> bool:
    return abs(value - wanted) <= 0.02 * max(wanted, 0.05)


def run(locale: "str | None") -> int:
    report = Report(f"a stereo sound on a show's only output, one mono channel ({locale or 'C'})")

    with tempfile.TemporaryDirectory(prefix="wfg-mono-out-") as scratch:
        room = Path(scratch)

        rest = heard(report, room, "mix-rest", MIX_SHOW.format(place=""), locale)
        if rest is not None:
            report.equal(rest[0], 1, "the render is one channel wide, the show's one output")
            report.check(near(rest[1], RIGHT * 0.5), "a mono mix at rest carries half the right side",
                         f"{rest[1]:.4f}, wanted {RIGHT * 0.5:.4f}")

        right = heard(report, room, "mix-right", MIX_SHOW.format(place=' balance="1"'), locale)
        if right is not None:
            report.check(near(right[1], RIGHT), "leaned fully right it carries the right alone, at its own level",
                         f"{right[1]:.4f}, wanted {RIGHT:.4f}")

        left = heard(report, room, "mix-left", MIX_SHOW.format(place=' balance="-1"'), locale)
        if left is not None:
            report.check(left[1] < 0.001, "leaned fully left, nothing: the left side is silence",
                         f"{left[1]:.4f}")

        mono = heard(report, room, "mono-sound", MONO_SOUND_SHOW, locale)
        if mono is not None:
            report.check(near(mono[1], RIGHT), "a mono sound into the mono mix is at its own level, not 6 dB under it",
                         f"{mono[1]:.4f}, wanted {RIGHT:.4f}")

        direct = heard(report, room, "direct", DIRECT_SHOW, locale)
        if direct is not None:
            report.equal(direct[0], 1, "a show of one mono direct out renders one channel too")
            report.check(near(direct[1], RIGHT * 0.5), "and the direct out is the plain merge: half the right side",
                         f"{direct[1]:.4f}, wanted {RIGHT * 0.5:.4f}")

    return report.finish()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--wfg-locale", default=None)
    args = parser.parse_args()
    return run(args.wfg_locale)


if __name__ == "__main__":
    sys.exit(main())

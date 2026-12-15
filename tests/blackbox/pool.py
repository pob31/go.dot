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
"""
A pool on a strip, pressed over the network in a SERVED show and heard in the
render (namespace draft §168, P.7).

WHAT THIS IS FOR. The unit suite proves every decision a pool makes against a
fake player, and pool.wfglog proves they are records that replay. What neither
says is that a press on a pool's strip over the network MAKES THE NEXT CLIP'S
SOUND with a real Tracktion graph under it - a pool wired in the tests and
silent in a served show is the failure auxes had once (§132).

THE SOUND IS ARITHMETIC, as in first_sound.py: every sample of a clip's file is
one constant, and every clip of a pool a different one, so the level the render
sits at says which file sounded. A copy of the `pool` fixture is given its own
show: a sampler bank of two pools, each pinned to a strip of the panel and each
on its own output -

    - "In order", sequential, playing out: three short clips at 0.10, 0.20 and
      0.30, pressed four times a second apart - heard 0.10, 0.20, 0.30, 0.10,
      each alone, with silence between;
    - "Shuffled", seed 3, earlier = release: three long clips at 0.10, 0.20 and
      0.40 - no level of one is a sum of others - pressed four times a second
      apart, each press taking the clip before out over its release fade. Heard
      in the order the log's `run.round` records drew, each at its own level
      alone: a clip played out under the next would read as a sum. The seed is
      one whose first draw is not the order the clips are written in (seed 7's
      is), so the shuffle is told from a sequence by ear.

And the session replays. Through nothing but the product's own doors: `wfg
serve`, OSC, the HTTP tree, the render.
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
FIXTURE = REPO_ROOT / "tests" / "fixtures" / "bundles" / "pool"

RATE = 48000
BLOCK = 128

BANK = "PQ000002"
ORDERED = "PQ000004"
SHUFFLED = "PQ00000A"
ORDERED_STRIP = "PQSTR001"
SHUFFLED_STRIP = "PQSTR002"
SEED = 3
PRESSES = 4

# Each pool's clips, by cue: its file, its constant and how long it lasts.
ORDERED_CLIPS = {
    "PQ000005": ("one.wav", 0.10, 0.4),
    "PQ000006": ("two.wav", 0.20, 0.4),
    "PQ000007": ("three.wav", 0.30, 0.4),
}
SHUFFLED_CLIPS = {
    "PQ00000B": ("low.wav", 0.10, 3.0),
    "PQ00000C": ("mid.wav", 0.20, 3.0),
    "PQ00000D": ("high.wav", 0.40, 3.0),
}

# A plateau is read within this: the files are 16-bit, the render float.
TOLERANCE = 0.002
SILENCE = 1.0e-4

SHOW = """<Show>
  <Lists goDebounce="0">
    <List id="PQ000001" name="Pools">
      <Group id="PQ000002" mode="sampler" name="Hits" number="1">
        <Group id="PQ000004" mode="pool" name="In order" number="1.1" strip="PQSTR001">
          <Media id="PQ000005" channels="1" directOut="PQBX0001" file="one.wav" name="One" number="1.1.1"/>
          <Media id="PQ000006" channels="1" directOut="PQBX0001" file="two.wav" name="Two" number="1.1.2"/>
          <Media id="PQ000007" channels="1" directOut="PQBX0001" file="three.wav" name="Three" number="1.1.3"/>
        </Group>
        <Group earlier="release" id="PQ00000A" mode="pool" name="Shuffled" number="1.2" seed="@SEED@" selection="shuffle" strip="PQSTR002">
          <Media id="PQ00000B" channels="1" directOut="PQBX0002" file="low.wav" name="Low" number="1.2.1"/>
          <Media id="PQ00000C" channels="1" directOut="PQBX0002" file="mid.wav" name="Mid" number="1.2.2"/>
          <Media id="PQ00000D" channels="1" directOut="PQBX0002" file="high.wav" name="High" number="1.2.3"/>
        </Group>
      </Group>
    </List>
  </Lists>
  <Mounts/>
  <Audio tracks="8">
    <Bus id="PQBX0001" name="Ordered"/>
    <Bus id="PQBX0002" firstChannel="1" name="Shuffled"/>
  </Audio>
  <MidiPorts/>
  <Network/>
  <Surfaces>
    <Surface id="PQSRF001" name="Panel">
      <Strip id="PQSTR001"/>
      <Strip id="PQSTR002"/>
    </Surface>
  </Surfaces>
  <Dcas/>
</Show>
"""


# =============================================================================
# The bundle
# =============================================================================

def write_mono_constant(path: Path, value: float, seconds: float) -> None:
    frames = int(RATE * seconds)
    sample = int(round(value * 32767))
    with wave.open(str(path), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(struct.pack("<" + "h" * frames, *([sample] * frames)))


def prepare(bundle: Path) -> None:
    """The fixture's copy given this driver's show - its ids kept, so its
    state.xml still names the list's standby - and a file per clip."""
    (bundle / "show.xml").write_text(SHOW.replace("@SEED@", str(SEED)), encoding="utf-8", newline="\n")
    (bundle / "media").mkdir(exist_ok=True)

    for file, level, seconds in list(ORDERED_CLIPS.values()) + list(SHUFFLED_CLIPS.values()):
        write_mono_constant(bundle / "media" / file, level, seconds)


# =============================================================================
# Driving
# =============================================================================

class Hand:
    """One UDP socket for every message, so a press and its release are one
    origin - which is what a hold clip's ownership is keyed on."""

    def __init__(self, server: Server):
        self.port = server.osc_port
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    def send(self, address: str, args: "list | None" = None) -> None:
        self.sock.sendto(common.osc_encode(address, args), ("127.0.0.1", self.port))

    def close(self) -> None:
        self.sock.close()


def wait_ticks(server: Server, count: int, seconds: float = 60.0) -> bool:
    """The engine's own clock, and not the wall's: phase3_groups.py says why."""
    start = first_sound.value_of(server, "/godot/engine/tick")

    if not isinstance(start, int):
        return False

    return common.wait_until(
        lambda: isinstance(now := first_sound.value_of(server, "/godot/engine/tick"), int) and now - start >= count,
        timeout=seconds)


def press(hand: Hand, server: Server, strip: str) -> None:
    """A press and its release a tick later, as a pad's: a play-out clip plays on."""
    hand.send("/godot/cmd/strip/press", [strip])
    wait_ticks(server, 2)
    hand.send("/godot/cmd/strip/release", [strip])


# =============================================================================
# Reading the render and the log
# =============================================================================

def wait_playing(server: Server, pool_run: str, cue: str, seconds: float = 30.0) -> bool:
    """Until the pool's run holds a run of `cue` that is playing - a clip pressed before its load answered starts
    when it does (namespace draft 168, BQY), so the second a press is held for counts from the sound, not the
    press."""
    def playing() -> bool:
        for child in (first_sound.value_of(server, f"/godot/run/{pool_run}/children") or "").split():
            if (first_sound.value_of(server, f"/godot/run/{child}/cue") == cue
                    and first_sound.value_of(server, f"/godot/run/{child}/state") == "playing"):
                return True
        return False

    return common.wait_until(playing, timeout=seconds)


def plateaus(samples: "list[float]", chunk: int = RATE // 100, least: int = 10) -> "list[tuple[int, float]]":
    """(first frame, level) of every stretch the render holds one level for at
    least `least` chunks of ten milliseconds, silence left out. A fade passes
    through every level on its way, and is never steady for a chunk."""
    out: "list[tuple[int, float]]" = []
    run_start = -1
    run_level = 0.0
    run_length = 0

    def close() -> None:
        if run_length >= least and abs(run_level) > SILENCE:
            out.append((run_start, run_level))

    for at in range(0, len(samples) - chunk, chunk):
        window = samples[at:at + chunk]
        low, high = min(window), max(window)

        if high - low > TOLERANCE:
            close()
            run_start, run_length = -1, 0
            continue

        level = (low + high) / 2.0

        if run_length > 0 and abs(level - run_level) <= TOLERANCE:
            run_length += 1
            continue

        close()
        run_start, run_level, run_length = at, level, 1

    close()
    return out


def which(level: float, clips: "dict[str, tuple[str, float, float]]") -> str:
    """The clip whose constant the level is, or what the level is."""
    for cue, (_, constant, _) in clips.items():
        if abs(abs(level) - constant) <= 4 * TOLERANCE:
            return cue
    return f"{level:.4f}"


def rounds_drawn(log: Path, run: str) -> "list[tuple[int, list[str]]]":
    """(seed, cues) of every applied `run.round` for the run, in log order."""
    out = []

    for line in log.read_text(encoding="utf-8").splitlines():
        parts = line.split()

        if len(parts) >= 7 and parts[0] == "A" and parts[4] == "run.round" and parts[5] == f's:"{run}"':
            seed = int(parts[6][2:]) if parts[6].startswith("i:") else -1
            cues = [word[3:-1] for word in parts[7:] if word.startswith('s:"') and word.endswith('"')]
            out.append((seed, cues))

    return out


# =============================================================================
# The session
# =============================================================================

def run(locale: "str | None") -> int:
    report = Report(f"a pool on a strip, pressed over the network in a served show ({locale or 'C'})")

    with tempfile.TemporaryDirectory(prefix="wfg-pool-") as scratch:
        room = Path(scratch)
        bundle = common.copy_bundle(FIXTURE, room / "pool")
        render = room / "out.wav"
        log = room / "session.wfglog"
        replayed = room / "replayed"
        prepare(bundle)

        ordered_run = shuffled_run = ""
        ordered_members: "list[str]" = []
        shuffled_members: "list[str]" = []

        with Server(bundle, log=log, locale=locale, sample_rate=RATE, buffer_size=BLOCK, hosted=True,
                    render=render, engine_folder=room / "engine") as server:
            hand = Hand(server)

            try:
                report.equal(first_sound.wait_for(server, "/godot/audio/status", "running"), "running",
                             "the audio side comes up")

                # --- GO arms the bank: each pool on its pinned strip --------
                hand.send("/godot/cmd/go")

                armed = common.wait_until(lambda: all(
                    first_sound.value_of(server, f"/godot/slot/{strip}/word") == "armed"
                    for strip in (ORDERED_STRIP, SHUFFLED_STRIP)), timeout=30.0)
                report.check(armed, "GO arms the bank, each pool on the strip it is pinned to",
                             str([first_sound.value_of(server, f"/godot/slot/{s}/word")
                                  for s in (ORDERED_STRIP, SHUFFLED_STRIP)]))
                report.equal(first_sound.value_of(server, f"/godot/slot/{ORDERED_STRIP}/cue"), ORDERED,
                             "the ordered pool's strip names the pool, not a clip")
                report.equal(first_sound.value_of(server, f"/godot/slot/{SHUFFLED_STRIP}/cue"), SHUFFLED,
                             "and the shuffled pool's")

                ordered_run = first_sound.value_of(server, f"/godot/slot/{ORDERED_STRIP}/holder") or ""
                shuffled_run = first_sound.value_of(server, f"/godot/slot/{SHUFFLED_STRIP}/holder") or ""

                if not armed or not ordered_run or not shuffled_run:
                    return report.finish()

                # Every clip armed under its pool, a voice each (BQX), before any press.
                every_clip_armed = common.wait_until(lambda: all(
                    len([child for child in (first_sound.value_of(server, f"/godot/run/{run}/children") or "").split()
                         if first_sound.value_of(server, f"/godot/run/{child}/state") == "armed"]) == 3
                    for run in (ordered_run, shuffled_run)), timeout=30.0)
                report.check(every_clip_armed, "every clip of both pools is armed under its pool")

                wait_ticks(server, 25)

                # --- the ordered pool, pressed four times -------------------
                for at in range(PRESSES):
                    wanted = list(ORDERED_CLIPS)[at % len(ORDERED_CLIPS)]
                    press(hand, server, ORDERED_STRIP)
                    ordered_members.append(
                        first_sound.wait_for(server, f"/godot/run/{ordered_run}/member", wanted, timeout=10.0) or "")
                    wait_playing(server, ordered_run, wanted)
                    wait_ticks(server, 50)

                report.equal(ordered_members, [list(ORDERED_CLIPS)[at % 3] for at in range(PRESSES)],
                             "each press of the ordered pool's strip starts its next clip, in their order")

                # --- the shuffled pool, pressed four times ------------------
                for _ in range(PRESSES):
                    before = first_sound.value_of(server, f"/godot/run/{shuffled_run}/member") or ""
                    press(hand, server, SHUFFLED_STRIP)
                    common.wait_until(
                        lambda: (first_sound.value_of(server, f"/godot/run/{shuffled_run}/member") or "") != before,
                        timeout=10.0)
                    shuffled_members.append(first_sound.value_of(server, f"/godot/run/{shuffled_run}/member") or "")
                    wait_playing(server, shuffled_run, shuffled_members[-1])
                    wait_ticks(server, 50)

                # The last clip plays out; then the render's tail is on disk.
                wait_ticks(server, 200)
                first_sound.wait_for_render_tail(render)

                report.equal(first_sound.value_of(server, "/godot/engine/rtViolations"), 0,
                             "nothing of Go.dot's allocated on the audio thread")
            finally:
                hand.close()

        # --- the order the log drew ---------------------------------------------
        drawn = rounds_drawn(log, shuffled_run)
        queue = [cue for _, cues in drawn for cue in cues]

        report.check(len(drawn) >= 2, "the shuffled pool's rounds are drawn ahead, into the log",
                     f"{len(drawn)} run.round records")
        report.check(all(seed == SEED for seed, _ in drawn), f"from its seed, {SEED}",
                     str([seed for seed, _ in drawn]))
        report.check(all(sorted(cues) == sorted(SHUFFLED_CLIPS) for _, cues in drawn),
                     "each round every clip once", str([cues for _, cues in drawn]))
        report.check(all(a != b for a, b in zip(queue, queue[1:])),
                     "and never the same clip twice running, across a round's end too", str(queue))
        report.check(queue[:PRESSES] != [list(SHUFFLED_CLIPS)[at % 3] for at in range(PRESSES)],
                     "the order drawn is not the order written, so the render tells a shuffle from a sequence",
                     str(queue[:PRESSES]))
        report.equal(shuffled_members, queue[:PRESSES], "each press of the shuffled pool plays the next clip drawn")
        report.equal(rounds_drawn(log, ordered_run), [], "the ordered pool draws nothing")

        # --- what came out -----------------------------------------------------
        channels, data = first_sound.read_render(render)
        report.check(channels >= 2, "the render has both pools' outputs", f"{channels} channels")

        if channels >= 2:
            ordered_heard = [which(level, ORDERED_CLIPS) for _, level in plateaus(data[0])]
            report.equal(ordered_heard, [list(ORDERED_CLIPS)[at % 3] for at in range(PRESSES)],
                         "the ordered pool is heard one clip a press, in their order, each its own file",
                         str([round(level, 4) for _, level in plateaus(data[0])]))

            shuffled_plateaus = plateaus(data[1])
            shuffled_heard = [which(level, SHUFFLED_CLIPS) for _, level in shuffled_plateaus]
            report.equal(shuffled_heard, queue[:PRESSES],
                         "the shuffled pool is heard in the order the log drew, each clip alone - the one "
                         "before taken out as the next starts (earlier = release)",
                         str([round(level, 4) for _, level in shuffled_plateaus]))

            # Each press a second or so apart, counted from the clip sounding (a loaded runner stretches it to
            # nearly a second and a half): the clip before was cut, not let run its three seconds.
            if len(shuffled_plateaus) == PRESSES:
                gaps = [(b[0] - a[0]) / RATE for a, b in zip(shuffled_plateaus, shuffled_plateaus[1:])]
                report.check(all(0.8 <= gap <= 2.5 for gap in gaps),
                             "a clip a press, each the next a second on", str([round(gap, 3) for gap in gaps]))

        code, out, err = common.run_wfg("replay", str(log), f"--bundle={bundle}", f"--out={replayed}")
        report.equal(code, 0, "and `wfg replay` reproduces the session", (out + err).strip()[-400:])

    return report.finish()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--wfg-locale", default=None)
    args = parser.parse_args()
    return run(args.wfg_locale)


if __name__ == "__main__":
    sys.exit(main())

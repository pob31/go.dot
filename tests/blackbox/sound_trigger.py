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
A sound presses a sampler member, in a SERVED show (namespace draft §168, ST.3).

The `sound-trigger` fixture: a sampler bank of two members, each with a sound
trigger on a named input of its own - "Hit", a short play-out clip on the left
output, listening to "Hits"; "Held", a long hold clip on the right, listening
to "Pedal". The hosted interface is fed from a WAV whose first channel clicks
and whose second is held loud for a while, twice. Heard in the render:

    - the clicks before GO arms the bank press nothing;
    - after it, one start per click, and one only for a stretch that stays loud;
    - each start lands a constant lead after its crossing, which the log's
      `trigger.heard` record carries - the latency, a tick and two blocks;
    - the held clip sounds for as long as its source stays loud;
    - and the session replays.

Through nothing but the product's own doors: `wfg serve`, OSC, the render.
"""

import argparse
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
FIXTURE = REPO_ROOT / "tests" / "fixtures" / "bundles" / "sound-trigger"

RATE = 48000
BLOCK = 128
HIT_TRIGGER = "SND00021"
HELD_TRIGGER = "SND00022"
CLIP = 0.25                  # both clips: a constant, so a start is its first sample
LOUD = 0.5                   # a click, and the pedal held: well over -20 dB
CLICK_SAMPLES = 96           # two milliseconds

# Seconds into the interface's input. GO is sent once the render is past
# GO_AFTER, so the clicks before it come before any arm.
EARLY_CLICKS = [1.0, 2.0]
GO_AFTER = 3.0
CLICKS = [7.0, 8.0, 9.0, 10.0, 11.0]
STAY_LOUD = (13.0, 16.0)     # one press, and nothing more while it stays loud
PEDAL = [(18.0, 19.5), (21.0, 21.5)]
UNTIL = 24.0


def write_mono_constant(path: Path, value: float, seconds: float) -> None:
    frames = int(RATE * seconds)
    sample = int(value * 32767)
    with wave.open(str(path), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(struct.pack("<" + "h" * frames, *([sample] * frames)))


def write_inputs(path: Path, clicks: "list[float]", loud: "list[tuple[float, float]]",
                 pedal: "list[tuple[float, float]]", seconds: float) -> None:
    """Two channels: clicks and loud stretches on the first, the pedal on the second."""
    frames = int(RATE * seconds)
    first = [0] * frames
    second = [0] * frames
    level = int(LOUD * 32767)

    for at in clicks:
        start = int(at * RATE)
        for n in range(start, min(frames, start + CLICK_SAMPLES)):
            first[n] = level

    for begin, end in loud:
        for n in range(int(begin * RATE), min(frames, int(end * RATE))):
            first[n] = level

    for begin, end in pedal:
        for n in range(int(begin * RATE), min(frames, int(end * RATE))):
            second[n] = level

    interleaved = [value for pair in zip(first, second) for value in pair]

    with wave.open(str(path), "wb") as out:
        out.setnchannels(2)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(struct.pack("<" + "h" * len(interleaved), *interleaved))


def prepare(bundle: Path, hit_seconds: float = 0.2) -> None:
    (bundle / "media").mkdir(exist_ok=True)
    write_mono_constant(bundle / "media" / "hit.wav", CLIP, hit_seconds)
    write_mono_constant(bundle / "media" / "held.wav", CLIP, 10.0)


def onsets(samples: "list[float]", level: float = CLIP / 2.0, quiet: float = 1.0e-4,
           gap: int = RATE // 20) -> "list[int]":
    """Every frame where the render rises past `level` after `gap` frames of silence."""
    out = []
    silent = gap

    for n, value in enumerate(samples):
        magnitude = abs(value)

        if magnitude < quiet:
            silent += 1
            continue

        if magnitude > level and silent >= gap:
            out.append(n)

        silent = 0

    return out


def last_sounding(samples: "list[float]", start: int, level: float = 0.01) -> int:
    """The last frame at or after `start` above `level` before a tenth of a second of silence."""
    last = start
    for n in range(start, len(samples)):
        if abs(samples[n]) > level:
            last = n
        elif n - last > RATE // 10:
            break
    return last


def heard_records(log: Path, trigger: str) -> "list[tuple[int, int]]":
    """(tick, sample) of every applied `trigger.heard` from the trigger's own origin."""
    out = []

    for line in log.read_text(encoding="utf-8").splitlines():
        parts = line.split()

        if (len(parts) >= 7 and parts[0] == "A" and parts[3] == f"sound:{trigger}"
                and parts[4] == "trigger.heard" and parts[6].startswith("h:")):
            out.append((int(parts[1]), int(parts[6][2:])))

    return out


def records_of(log: Path, command: str, origin: str) -> int:
    count = 0

    for line in log.read_text(encoding="utf-8").splitlines():
        parts = line.split()

        if len(parts) >= 5 and parts[0] == "A" and parts[3] == origin and parts[4] == command:
            count += 1

    return count


def samples_per_tick(log: Path) -> int:
    for line in log.read_text(encoding="utf-8").splitlines():
        if line.startswith("# clock "):
            for word in line.split():
                if word.startswith("samplesPerTick="):
                    return int(word.split("=", 1)[1])
    return RATE // 50


def lead_of(latency_ticks: int, per_tick: int, block: int) -> int:
    """`Runner::soundLeadSamples`: the launch latency, the tick the hook may take to
    find the crossing, and two blocks - the launch is placed by `trigger.heard`'s
    own handler, in that tick (namespace draft §168.3)."""
    return (latency_ticks + 1) * per_tick + 2 * block


def told(log: Path) -> None:
    """WHAT THE SESSION SAID OF ITS PRESSES, printed when a clip did not start the
    lead after its crossing. The render says only how late; the log says which
    step was: the tick each clip ended on (`run.ended`), the member made again
    (`run.spawn`), its voice answering (`audio.armed`), the crossing
    (`trigger.heard`) and the start (`run.started`), with the notes of a tick
    thread behind. Hosted Windows runners, 2026-12-19 and 12-21: starts 144 to
    603 ms after their crossings and growing, each about 0.9 s after the clip
    before it ended, where a machine that keeps up has the member ready in 40 ms
    - and no room kept to say whether the arm or the disk was the slow one."""
    text = log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""
    lines = text.splitlines()
    print(f"         the session's log, {len(lines)} line(s):")

    for line in lines[:200]:
        print(f"           {line[:200]}")


def run(locale: "str | None") -> int:
    report = Report(f"a sound presses a sampler member in a served show ({locale or 'C'})")

    with tempfile.TemporaryDirectory(prefix="wfg-sound-trigger-") as scratch:
        room = Path(scratch)
        bundle = common.copy_bundle(FIXTURE, room / "sound-trigger")
        render = room / "out.wav"
        log = room / "session.wfglog"
        replayed = room / "replayed"
        inputs = room / "inputs.wav"
        prepare(bundle)
        write_inputs(inputs, EARLY_CLICKS + CLICKS, [STAY_LOUD], PEDAL, 40.0)

        with Server(bundle, log=log, locale=locale, sample_rate=RATE, buffer_size=BLOCK, hosted=True,
                    render=render, input_wav=inputs, engine_folder=room / "engine") as server:
            report.check(first_sound.wait_for(server, "/godot/audio/status", "running") == "running",
                         "the audio side comes up")
            latency_ticks = int(first_sound.value_of(server, "/godot/engine/launchLatencyTicks") or 0)

            report.check(common.wait_until(lambda: first_sound.frames_on_disk(render) >= int(RATE * GO_AFTER),
                                           timeout=60.0),
                         "the render runs past the early clicks")
            common.send_udp(server.osc_port, common.osc_encode("/godot/cmd/go", None))

            report.check(common.wait_until(lambda: first_sound.frames_on_disk(render) >= int(RATE * UNTIL),
                                           timeout=90.0),
                         "the render runs past the pedal's last release")
            first_sound.wait_for_render_tail(render)

        per_tick = samples_per_tick(log)
        lead = lead_of(latency_ticks, per_tick, BLOCK)
        hits = heard_records(log, HIT_TRIGGER)
        held = heard_records(log, HELD_TRIGGER)

        channels, data = first_sound.read_render(render)
        report.check(channels >= 2, "the render has both outputs", f"{channels} channels")

        if channels >= 2:
            left = onsets(data[0])
            right = onsets(data[1])
            expected = CLICKS + [STAY_LOUD[0]]

            report.check(all(at > int(RATE * (EARLY_CLICKS[-1] + 0.5)) for at in left),
                         "the clicks before GO armed the bank press nothing",
                         f"starts at {[round(at / RATE, 3) for at in left]} s")
            report.equal(len(left), len(expected), "one start per click, and one for the stretch that stays loud",
                         f"starts at {[round(at / RATE, 3) for at in left]} s")
            report.equal(len(hits), len(expected), "a trigger.heard each, from the trigger's own origin",
                         f"{hits}")

            #  Each start against its own crossing, as the log carries it.
            before = len(report.failures)

            for (tick, heard), at, click in zip(hits, left, expected):
                report.check(abs(heard - int(click * RATE)) <= BLOCK,
                             f"the crossing at {click:.1f} s is heard on its own sample",
                             f"{heard - int(click * RATE):+d} samples from the click")
                report.check(abs(at - (heard + lead)) <= 2,
                             f"its clip starts the lead after it ({lead} samples, {1000.0 * lead / RATE:.1f} ms)",
                             f"{at - heard} samples after the crossing")

            if len(report.failures) > before:
                told(log)

            #  The held clip: as long as the pedal is down, each time.
            report.equal(len(right), len(PEDAL), "the held clip starts once each time the pedal goes down",
                         f"starts at {[round(at / RATE, 3) for at in right]} s")
            report.equal(len(held), len(PEDAL), "a trigger.heard each for the pedal", f"{held}")
            report.equal(records_of(log, "trigger.release", f"sound:{HELD_TRIGGER}"), len(PEDAL),
                         "and a trigger.release each as it comes up")

            for at, (begin, end) in zip(right, PEDAL):
                length = (last_sounding(data[1], at) - at) / RATE
                wanted = end - begin
                report.check(wanted - 0.05 <= length <= wanted + 0.25,
                             f"it sounds while the pedal is down ({wanted:.1f} s)", f"{length:.3f} s")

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

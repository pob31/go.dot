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

"""M92 - a sound to the sound it starts: how long, and how even (namespace draft §168.5).

AN INSTRUMENT, NOT A GATE, in the idiom of M26 and M80: it prints and asserts
nothing, it is not registered as a ctest, and the number that counts is the one
taken on a Release build on a machine nobody else is using.

WHAT IT MEASURES. The `sound-trigger` fixture (sound_trigger.py's), its "Hit"
member pressed by a sound trigger on the input "Hits". The hosted interface is
fed `--clicks` clicks, one every `--every` seconds; the render says where each
start landed, the input where each click was, and the log's `trigger.heard`
record the sample the crossing was heard on. Printed: the median and the spread
of click to start, and of crossing to start; the lead the engine places a start
after its crossing; and how many starts came LATE - later than that lead, which
is a tick thread that fell behind the audio clock or a lead too short for the
path (§168.3: the hook's tick, the drain's tick to the placing, the launch
latency and a block).

    WFG_BINARY=build/vs/src/Release/wfg.exe python tests/blackbox/m92_sound_trigger.py [--clicks 40] [--every 0.4] [--buffer 128]
"""

from __future__ import annotations

import argparse
import statistics
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import common                                    # noqa: E402
import first_sound                               # noqa: E402
import sound_trigger                             # noqa: E402
from common import HarnessError, Server          # noqa: E402

RATE = sound_trigger.RATE
FIRST_CLICK_S = 5.0


def spread(name: str, values: "list[float]") -> None:
    if not values:
        print(f"  {name}: nothing measured")
        return

    ordered = sorted(values)
    p90 = ordered[min(len(ordered) - 1, int(round(0.9 * (len(ordered) - 1))))]
    print(f"  {name}: median {statistics.median(ordered):.2f} ms, 90% {p90:.2f} ms, "
          f"min {ordered[0]:.2f}, max {ordered[-1]:.2f}, spread {ordered[-1] - ordered[0]:.2f} ms  "
          f"({len(ordered)} of them)")


def run(clicks: int, every: float, buffer: int) -> int:
    with tempfile.TemporaryDirectory(prefix="wfg-m92-") as scratch:
        room = Path(scratch)
        bundle = common.copy_bundle(sound_trigger.FIXTURE, room / "sound-trigger")
        render = room / "out.wav"
        log = room / "session.wfglog"
        inputs = room / "inputs.wav"

        #  A clip shorter than the gap between clicks, so every start is from silence.
        sound_trigger.prepare(bundle, hit_seconds=min(0.2, every / 2.0))
        times = [FIRST_CLICK_S + n * every for n in range(clicks)]
        until = times[-1] + 2.0
        sound_trigger.write_inputs(inputs, times, [], [], max(40.0, until + 5.0))

        with Server(bundle, log=log, sample_rate=RATE, buffer_size=buffer, hosted=True, render=render,
                    input_wav=inputs, engine_folder=room / "engine") as server:
            if first_sound.wait_for(server, "/godot/audio/status", "running") != "running":
                raise HarnessError("the audio side did not come up")

            latency_ticks = int(first_sound.value_of(server, "/godot/engine/launchLatencyTicks") or 0)
            lateness = None
            first_sound.go(server)

            if not common.wait_until(lambda: first_sound.frames_on_disk(render) >= int(RATE * until),
                                     timeout=until + 120.0):
                raise HarnessError("the render never reached the last click")

            lateness = first_sound.value_of(server, "/godot/engine/latenessMax")
            first_sound.wait_for_render_tail(render)

        per_tick = sound_trigger.samples_per_tick(log)
        lead = sound_trigger.lead_of(latency_ticks, per_tick, buffer)
        heard = sound_trigger.heard_records(log, sound_trigger.HIT_TRIGGER)
        _, data = first_sound.read_render(render)
        starts = sound_trigger.onsets(data[0], gap=int(RATE * min(0.1, every / 4.0)))

        to_ms = 1000.0 / RATE
        click_to_start = []
        crossing_to_start = []
        late = 0
        missing = 0

        for click in times:
            at = int(click * RATE)
            crossing = next((sample for _, sample in heard if abs(sample - at) <= 2 * buffer), None)
            start = next((frame for frame in starts if at <= frame <= at + RATE // 4), None)

            if crossing is None or start is None:
                missing += 1
                continue

            click_to_start.append((start - at) * to_ms)
            crossing_to_start.append((start - crossing) * to_ms)

            if start - crossing > lead + 2:
                late += 1

        print(f"M92 - a sound to the sound it starts: {clicks} clicks every {every} s, buffer {buffer}, {RATE} Hz")
        print(f"  samplesPerTick {per_tick}, launchLatencyTicks {latency_ticks}, latenessMax {lateness} samples")
        print(f"  the lead a start is placed after its crossing: {lead} samples, {lead * to_ms:.2f} ms")
        spread("a click on the input to its clip's first sample", click_to_start)
        spread("the crossing heard to its clip's first sample", crossing_to_start)
        print(f"  late starts (after the lead): {late} of {len(crossing_to_start)}; "
              f"clicks with no crossing or no start: {missing}")

    return 0


def main(argv: "list[str]") -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--clicks", type=int, default=40)
    parser.add_argument("--every", type=float, default=0.4)
    parser.add_argument("--buffer", type=int, default=128)
    options = parser.parse_args(argv[1:])

    try:
        return run(options.clicks, options.every, options.buffer)
    except HarnessError as error:
        print(f"harness: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))

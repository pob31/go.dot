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

"""A multichannel cue sent to the matrix, heard (namespace draft 156, MC.2).

WHAT THIS PROVES, end to end and through nothing but the product's own doors:
a six-channel file, each channel a different constant, sent to the show's
matrix from its third output, is heard on six consecutive outputs of the
matrix in the file's own order and nowhere else - not on the stereo mix before
the matrix, not on the matrix's first two outputs; the voices were built six
channels wide for it though the show declares two; moved to start at the fifth
output while it sounds, its first four channels are heard on the last four
outputs and its last two not at all, never wrapped round; and the session
replays.

A CONSTANT A CHANNEL, so an output does not merely say that something arrived
but which channel of the file it was.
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
FIXTURE = REPO_ROOT / "tests" / "fixtures" / "bundles" / "multichannel"

RATE = 48000
BLOCK = 64
BED = "MC000002"
FILE_CHANNELS = 6
MIX_WIDTH = 2          # the stereo mix before the matrix: hardware channels 0 and 1
MATRIX_OUTPUTS = 8     # then the matrix: hardware channels 2 to 9
TOLERANCE = 0.01


def amplitude(channel: int) -> float:
    """What the file's channel holds, from nought: 0.1, 0.2 ... 0.6."""
    return 0.1 * (channel + 1)


def write_bed(path: Path, seconds: float = 20.0) -> None:
    frames = int(RATE * seconds)
    frame = struct.pack("<" + "h" * FILE_CHANNELS, *[int(amplitude(c) * 32767) for c in range(FILE_CHANNELS)])
    with wave.open(str(path), "wb") as out:
        out.setnchannels(FILE_CHANNELS)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(frame * frames)


def level(samples: "list[float]", start_frame: int, seconds: float = 1.0) -> float:
    part = samples[start_frame:start_frame + int(RATE * seconds)]
    if len(part) < BLOCK:
        return -1.0
    blocks = sorted(sum(abs(s) for s in part[i:i + BLOCK]) / BLOCK for i in range(0, len(part) - BLOCK + 1, BLOCK))
    return blocks[len(blocks) // 2]


class Hand:
    def __init__(self, server: Server):
        import socket
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.port = server.osc_port

    def send(self, address: str, args: "list | None" = None) -> None:
        self.sock.sendto(common.osc_encode(address, args), (common.HOST, self.port))

    def close(self) -> None:
        self.sock.close()


def value_of(server: Server, address: str):
    status, body = common.http_get(server.http_port, f"{address}?VALUE")
    if status != 200:
        return None
    try:
        return common.json.loads(body)["VALUE"][0]
    except Exception:
        return None


def wait_for(server: Server, address: str, expected, timeout: float = 20.0):
    seen = None

    def ready():
        nonlocal seen
        seen = value_of(server, address)
        return seen == expected

    common.wait_until(ready, timeout=timeout)
    return seen


def wait_for_frames(render: Path, frames: int, timeout: float = 30.0) -> bool:
    return common.wait_until(lambda: first_sound.frames_on_disk(render) >= frames, timeout=timeout)


def run(locale: "str | None") -> int:
    report = Report(f"a multichannel cue sent to the matrix ({locale or 'C'})")

    with tempfile.TemporaryDirectory(prefix="wfg-multichannel-") as scratch:
        room = Path(scratch)
        bundle = common.copy_bundle(FIXTURE, room / "multichannel")
        render = room / "out.wav"
        log = room / "session.wfglog"
        replayed = room / "replayed"
        (bundle / "media").mkdir(exist_ok=True)
        write_bed(bundle / "media" / "bed.wav")

        moved_at = 0

        with Server(bundle, log=log, locale=locale, sample_rate=RATE, buffer_size=BLOCK, hosted=True,
                    render=render, engine_folder=room / "engine") as server:
            hand = Hand(server)
            try:
                report.equal(value_of(server, "/godot/audio/channelsPerTrack"), 2,
                             "the show declares voices two channels wide")
                report.equal(wait_for(server, "/godot/audio/voiceChannels", FILE_CHANNELS), FILE_CHANNELS,
                             "and they were built six wide, for the file sent to the matrix")

                went_at = first_sound.frames_on_disk(render)
                hand.send("/godot/cmd/go")
                report.check(wait_for_frames(render, went_at + int(RATE * 3.0)),
                             "the render runs three seconds past GO")

                moved_at = first_sound.frames_on_disk(render)
                hand.send("/godot/cmd/node/set", [f"/godot/cue/{BED}/matrixStart", 5])
                report.equal(wait_for(server, f"/godot/cue/{BED}/matrixStart", 5), 5,
                             "moved to start at the matrix's fifth output while it sounds")
                report.check(wait_for_frames(render, moved_at + int(RATE * 3.0)),
                             "and the render runs three seconds past the move")
                first_sound.wait_for_render_tail(render)
            finally:
                hand.close()

        channels, data = first_sound.read_render(render)
        report.equal(channels, MIX_WIDTH + MATRIX_OUTPUTS, "the render has the stereo mix and the matrix's eight outputs")

        if channels == MIX_WIDTH + MATRIX_OUTPUTS:
            # From the matrix's third output: hardware channel 2 + 2.
            first = MIX_WIDTH + 2
            start = first_sound.first_above(data[first], 0.01)
            report.check(start >= 0, "the cue was heard at all")

            if start >= 0 and len(data[0]) > moved_at + int(RATE * 2.5):
                # Each window ends before the next write: what was on disk when
                # a write was sent is earlier than where it landed.
                at = start + int(RATE * 0.5)

                if at + RATE > moved_at:
                    report.check(False, "there is a second of the cue to read before the move")

                for c in range(FILE_CHANNELS):
                    heard = level(data[first + c], at)
                    report.check(abs(heard - amplitude(c)) <= TOLERANCE,
                                 f"the file's channel {c + 1} is on matrix output {3 + c}, at unity",
                                 f"{heard:.4f} for {amplitude(c):.4f}")

                for quiet in range(first):
                    heard = level(data[quiet], at)
                    report.check(heard <= 0.001,
                                 f"and nothing of it is on hardware channel {quiet + 1}", f"{heard:.4f}")

                # Moved to the fifth output: four of its channels fit, on the
                # matrix's last four outputs; its last two are not heard.
                then = moved_at + int(RATE * 1.5)
                fifth = MIX_WIDTH + 4

                for c in range(4):
                    heard = level(data[fifth + c], then)
                    report.check(abs(heard - amplitude(c)) <= TOLERANCE,
                                 f"moved, channel {c + 1} is on matrix output {5 + c}",
                                 f"{heard:.4f} for {amplitude(c):.4f}")

                for quiet in range(fifth):
                    heard = level(data[quiet], then)
                    report.check(heard <= 0.001,
                                 f"and hardware channel {quiet + 1} is quiet: nothing wrapped round", f"{heard:.4f}")
            else:
                report.check(False, "the render is long enough to read every window", f"{len(data[0])} frames")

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

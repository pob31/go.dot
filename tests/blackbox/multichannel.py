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

"""A multichannel cue, both ways it plays, heard (namespace draft 156, MC.2 and MC.4).

WHAT THIS PROVES, end to end and through nothing but the product's own doors.

SENT TO THE MATRIX: a six-channel file, each channel a different constant,
from the matrix's third output, is heard on six consecutive outputs of the
matrix in the file's own order and nowhere else - not on the stereo mix before
the matrix, not on the matrix's first two outputs; the voices were built six
channels wide for it though the show declares two; moved to start at the fifth
output while it sounds, its first four channels are heard on the last four
outputs and its last two not at all, never wrapped round.

MIXED DOWN: the same file with a 5.1 grid, sent into the stereo mix, is heard
there at ITU-R BS.775's levels - left and right at unity, the centre and each
surround at 0.7071 onto its side, the LFE not at all - while the first cue
goes on playing to the matrix. And a first-order Ambisonic field holding a
source hard left is heard on the left of the mix and not on the right; its
aim turned to face backwards while it sounds, on the right and not the left.

And the session replays.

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
FIELD = "MC000008"

# The field's four channels in AmbiX's order, W Y Z X: a source hard left,
# which is as much Y as W and nothing ahead or above.
FIELD_FRAME = (0.4, 0.4, 0.0, 0.0)
ROOT_HALF = 0.7071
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


def write_field(path: Path, seconds: float = 20.0) -> None:
    frames = int(RATE * seconds)
    frame = struct.pack("<hhhh", *[int(value * 32767) for value in FIELD_FRAME])
    with wave.open(str(path), "wb") as out:
        out.setnchannels(4)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(frame * frames)


def values_of(server: Server, address: str):
    status, body = common.http_get(server.http_port, f"{address}?VALUE")
    if status != 200:
        return None
    try:
        return common.json.loads(body)["VALUE"]
    except Exception:
        return None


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
        write_field(bundle / "media" / "field.wav")

        moved_at = mixed_at = field_at = turned_at = 0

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

                # The same file mixed down, into the stereo mix, the first cue still on the matrix.
                mixed_at = first_sound.frames_on_disk(render)
                hand.send("/godot/cmd/go")
                report.check(wait_for_frames(render, mixed_at + int(RATE * 3.0)),
                             "the second GO, the file mixed down, and three seconds of it")

                # Everything stopped, and its second of fade played out, before the field.
                hand.send("/godot/cmd/run/stopAll")
                stopped_at = first_sound.frames_on_disk(render)
                report.check(wait_for_frames(render, stopped_at + int(RATE * 2.5)), "both stopped, and faded out")

                field_at = first_sound.frames_on_disk(render)
                hand.send("/godot/cmd/go")
                report.check(wait_for_frames(render, field_at + int(RATE * 3.0)),
                             "the third GO, the Ambisonic field, and three seconds of it")

                turned_at = first_sound.frames_on_disk(render)
                hand.send("/godot/cmd/media/aim", [FIELD, 180.0])
                # W Y Z X by left and right: Y into the left is what a half turn takes from 0.5 to -0.5.
                report.check(common.wait_until(
                                 lambda: (values_of(server, f"/godot/cue/{FIELD}/mixdown") or [0] * 3)[2] == -0.5,
                                 timeout=20.0),
                             "its aim turned to face backwards while it sounds",
                             str(values_of(server, f"/godot/cue/{FIELD}/mixdown")))
                report.check(wait_for_frames(render, turned_at + int(RATE * 3.0)),
                             "and the render runs three seconds past the turn")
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

                # MIXED DOWN, on the stereo mix: BS.775's line for each side.
                left = amplitude(0) + ROOT_HALF * amplitude(2) + ROOT_HALF * amplitude(4)
                right = amplitude(1) + ROOT_HALF * amplitude(2) + ROOT_HALF * amplitude(5)
                mixed = mixed_at + int(RATE * 1.5)

                if len(data[0]) > turned_at + int(RATE * 2.5):
                    heard_left, heard_right = level(data[0], mixed), level(data[1], mixed)
                    report.check(abs(heard_left - left) <= TOLERANCE,
                                 "mixed down, the left of the mix is L + 0.7071 C + 0.7071 Ls, and no LFE",
                                 f"{heard_left:.4f} for {left:.4f}")
                    report.check(abs(heard_right - right) <= TOLERANCE,
                                 "and the right R + 0.7071 C + 0.7071 Rs",
                                 f"{heard_right:.4f} for {right:.4f}")
                    heard = level(data[fifth], mixed)
                    report.check(abs(heard - amplitude(0)) <= TOLERANCE,
                                 "while the first cue goes on playing to the matrix", f"{heard:.4f}")

                    # THE FIELD: a source hard left, on the left of the pair and not the right...
                    ahead = field_at + int(RATE * 1.5)
                    heard_left, heard_right = level(data[0], ahead), level(data[1], ahead)
                    report.check(abs(heard_left - FIELD_FRAME[0]) <= TOLERANCE,
                                 "the field's source, hard left, is full on the left of the mix",
                                 f"{heard_left:.4f} for {FIELD_FRAME[0]:.4f}")
                    report.check(heard_right <= 0.001, "and not on the right at all", f"{heard_right:.4f}")
                    report.check(level(data[fifth], ahead) <= 0.001,
                                 "and the matrix is quiet: the first cue was stopped",
                                 f"{level(data[fifth], ahead):.4f}")

                    # ...and with the pair faced backwards, the other way round.
                    behind = turned_at + int(RATE * 1.5)
                    heard_left, heard_right = level(data[0], behind), level(data[1], behind)
                    report.check(heard_left <= 0.001, "turned to face backwards, it is off the left",
                                 f"{heard_left:.4f}")
                    report.check(abs(heard_right - FIELD_FRAME[0]) <= TOLERANCE,
                                 "and full on the right", f"{heard_right:.4f} for {FIELD_FRAME[0]:.4f}")
                else:
                    report.check(False, "the render reaches the end of the last cue", f"{len(data[0])} frames")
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

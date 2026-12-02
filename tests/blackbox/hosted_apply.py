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
Apply on a `--hosted` serve keeps its hosted graph (audit 2026-12-02).

The settings pump stopped every block source, then started the hosted driver
again only after an error - and stopping it took its engine down, so even that
start failed. Apply with the show's interface off (a hosted serve's usual
state) left a silent dummy clock with no player: the render stopped growing and
a GO after it was never heard. The hosted graph is now opened again, as the
rebuild opens it. The render starts again with it, so what is heard is read
from the file written after the Apply.

    - the render runs again after the Apply;
    - and a GO after it is heard on the main pair.
"""

import argparse
import socket
import struct
import sys
import tempfile
import time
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
SOURCE = 0.25


def write_mono_constant(path: Path, seconds: float = 20.0) -> None:
    frames = int(RATE * seconds)
    sample = int(SOURCE * 32767)
    with wave.open(str(path), "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(struct.pack("<" + "h" * frames, *([sample] * frames)))


def run(locale: "str | None") -> int:
    report = Report(f"Apply on a hosted serve keeps its graph ({locale or 'C'})")

    with tempfile.TemporaryDirectory(prefix="wfg-hosted-apply-") as scratch:
        room = Path(scratch)
        bundle = common.copy_bundle(FIXTURE, room / "aux-send")
        render = room / "out.wav"
        log = room / "session.log"
        (bundle / "media").mkdir(exist_ok=True)
        write_mono_constant(bundle / "media" / "tone.wav")

        with Server(bundle, locale=locale, sample_rate=RATE, buffer_size=BLOCK, hosted=True,
                    render=render, engine_folder=room / "engine", log=log) as server:
            sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            try:
                report.check(common.wait_until(lambda: first_sound.frames_on_disk(render) >= RATE, timeout=30.0),
                             "the render runs before the Apply")

                sock.sendto(common.osc_encode("/godot/cmd/audio/apply", None), (common.HOST, server.osc_port))
                time.sleep(2.0)

                before = first_sound.frames_on_disk(render)
                grew = common.wait_until(lambda: first_sound.frames_on_disk(render) >= before + RATE, timeout=15.0)
                report.check(grew, "the render runs again after the Apply",
                             f"{before} frames, then {first_sound.frames_on_disk(render)}")

                # THE APPLY ITSELF ARRIVED AND SAID NO ERROR (proofread 2026-12-02):
                # a render that goes on is also what an Apply never taken looks
                # like, so its own record is read - made once, its error empty.
                server.wait_for_log()
                ready = [line for line in log.read_text(encoding="utf-8", errors="replace").splitlines()
                         if " audio.settingsReady " in line]
                report.check(len(ready) == 1 and ' audio.settingsReady s:"" ' in ready[0],
                             "the Apply was taken and says no error", "; ".join(ready) or "no record")

                if grew:
                    went_at = first_sound.frames_on_disk(render)
                    sock.sendto(common.osc_encode("/godot/cmd/go", None), (common.HOST, server.osc_port))
                    report.check(common.wait_until(
                        lambda: first_sound.frames_on_disk(render) >= went_at + int(RATE * 2.0), timeout=30.0),
                        "the render runs two seconds past GO")
                    first_sound.wait_for_render_tail(render)
            finally:
                sock.close()

        if not report.failures:
            channels, data = first_sound.read_render(render)
            report.check(channels >= 2 and first_sound.first_above(data[0], 0.01) >= 0,
                         "and the GO after the Apply is heard on the main pair")

    return report.finish()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--wfg-locale", default=None)
    args = parser.parse_args()
    return run(args.wfg_locale)


if __name__ == "__main__":
    sys.exit(main())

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

"""What `wfg tree` prints has every command a serve publishes (audit 2026-12-24, A77).

WHAT THIS FILE IS FOR. `serve`, `tree`, `replay` and the commands listing each
write out, line by line, which commands they register, and a command added to
serve is a line somebody has to remember in the three others. `wfg tree` is the
one a person reads to learn what a show answers to, and on 2026-12-24 it was
six behind: `document.save`, `saveAs`, `autosave`, `recover`, `revert` and
`discardRecovery` were nowhere in it.

So: one print of a bundle's tree, one serve of the same bundle, and every
command the serve publishes under /godot/cmd must be in the print. The other
way round is not held: the print lists the commands a serve leaves out when
the thing they act on is not there.
"""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

import common
from common import HarnessError, Report, Server

FIXTURE = Path(__file__).resolve().parent.parent / "fixtures" / "bundles" / "minimal"

locale = next((arg.split("=", 1)[1] for arg in sys.argv if arg.startswith("--wfg-locale=")), "C")


def commands_under(node: dict, prefix: str = "") -> "set[str]":
    """Every leaf under a /godot/cmd node, as the dotted name of its command."""
    contents = node.get("CONTENTS")

    if not contents:
        return {prefix} if prefix else set()

    found = set()

    for name, child in contents.items():
        found |= commands_under(child, f"{prefix}.{name}" if prefix else name)

    return found


def run() -> int:
    report = Report(f"wfg tree prints every command a serve publishes ({locale})")

    with tempfile.TemporaryDirectory(prefix="wfg-tree-commands-") as scratch:
        scratch = Path(scratch)
        bundle = common.copy_bundle(FIXTURE, scratch / "show")

        printed = subprocess.run([str(common.find_binary()), "tree", str(bundle), f"--wfg-locale={locale}"],
                                 capture_output=True, timeout=120)
        report.equal(printed.returncode, 0, "wfg tree prints the bundle's tree",
                     printed.stderr.decode("utf-8", "replace")[-400:])

        try:
            tree = json.loads(printed.stdout.decode("utf-8"))
            in_print = commands_under(tree["CONTENTS"]["godot"]["CONTENTS"]["cmd"])
        except (ValueError, KeyError) as error:
            report.check(False, "what it prints is a tree with /godot/cmd in it", str(error))
            return report.finish()

        with Server(bundle, locale=locale, engine_folder=scratch / "engine") as server:
            in_serve = commands_under(common.http_json(server.http_port, "/godot/cmd"))

        report.check(len(in_serve) > 100 and len(in_print) > 100, "both list their commands",
                     f"{len(in_serve)} from the serve, {len(in_print)} in the print")
        missing = sorted(in_serve - in_print)
        report.check(not missing, "every command the serve publishes is in the print",
                     f"{len(missing)} not printed: {', '.join(missing[:20])}")

    return report.finish()


if __name__ == "__main__":
    try:
        sys.exit(run())
    except HarnessError as error:
        print(f"harness: {error}", file=sys.stderr)
        sys.exit(2)

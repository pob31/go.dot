#!/bin/sh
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
#
# What Go.dot.app does when it is opened: the macOS twin of go.dot.sh, run by
# the bundle's small launcher (launcher.c). POSIX sh, because that is what the
# launcher execs.
#
# THE LOG IS A FILE, because Finder gives an app no terminal: one per launch in
# ~/Library/Logs/Go.dot, where Console.app shows it and a tester can attach it.
#
# NO --device, for the reason go.dot.sh gives: the show names its interface.

set -eu

resources="$(cd "$(dirname "$0")" && pwd)"
contents="$(dirname "$resources")"
logs="${HOME:-/tmp}/Library/Logs/Go.dot"
log="$logs/go.dot-$(date +%Y%m%d-%H%M%S).log"

# NO LOG IS NO REASON NOT TO START (audit 2026-12-26, B173): a folder that
# cannot be made, or one left by a run with sudo, stopped the app here and
# nothing said so. By touch, and not by `: >>"$log"`: a redirection that fails on
# a builtin of that kind may end a sh script there and then, `if` or no `if` (audit
# 2026-12-27, process-4). macOS 15's sh goes on; the standard lets another not.
if ! { mkdir -p "$logs" 2>/dev/null && touch "$log" 2>/dev/null; }; then
    log=/dev/null
fi

# NO SHOW NAMED (--start, namespace draft §167). Finder does not hand a
# double-clicked show over on the command line: it starts the app and then
# says which file, so this script cannot know. wfg finishes the launch before
# choosing: a show handed over opens; failing that, the show this Mac last
# opened, when it still loads (--remember, which also remembers each show a
# window opens); failing both, the start window - New show..., Open show...,
# the recent shows. Until §167 an empty show copied to
# ~/Library/Application Support/Go.dot/Untitled opened instead, and work done
# in it stayed in that hidden folder; nothing is copied there now.
#
# --ui is resolved against the working directory, so run from Resources.
cd "$resources"
exec "$contents/MacOS/wfg" serve --start --window --ui=console --remember >"$log" 2>&1

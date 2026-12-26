#!/usr/bin/env bash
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
# Opens a show in the window, on the audio interface the show names, and serves
# the web client beside it. With no argument it opens the last show, or the
# start window (namespace draft §167). Any
# further arguments go to `wfg serve` as they are.
#
#     ./go.dot.sh                         the last show, or the start window
#     ./go.dot.sh ~/shows/Tuesday         a show of your own
#     ./go.dot.sh ~/shows/Tuesday/Tuesday.wfg   the same, by its .wfg
#     ./go.dot.sh ~/shows/Tuesday --recover
#
# The same script whether it sits in an unpacked tarball or was installed by
# the .deb (as /opt/go.dot/go.dot.sh, with /usr/bin/go.dot a link to it, and
# the desktop entry and the .wfg file type beside it). From a tarball, `wfg
# associate` makes a double-clicked .wfg run it (README.txt, and
# src/wfg/engine/app/Associate.h).

set -euo pipefail

# Through the link: /usr/bin/go.dot is this file under another name, and what
# is wanted is the folder the file is really in, where wfg and console/ are.
here="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)"

# Go.dot's own folder, in the user's data (XDG), as the Mac's Application
# Support and Windows' %APPDATA% are.
# With no HOME - a service, a broken session - the program still starts (audit
# 2026-12-26, B173).
HOME="${HOME:-/tmp}"
data="${XDG_DATA_HOME:-$HOME/.local/share}/Go.dot"

# A SHOW OF YOUR OWN opens as it was saved. WITH NONE NAMED (--start,
# namespace draft §167), wfg opens the show this machine last opened, when it
# still loads (--remember, given to every launch below), or else the start
# window - New show..., Open show..., the recent shows. Until §167 an empty
# show copied to $data/Untitled opened instead, and work done in it stayed in
# that hidden folder; nothing is copied there now.
show=()
first=(--start)
if [ $# -gt 0 ] && [ "${1#-}" = "$1" ]; then
    # A folder, or a file in one - the .wfg - which wfg takes for its folder.
    if [ -d "$1" ]; then
        show=("$(cd "$1" && pwd)")
    else
        show=("$(cd "$(dirname "$1")" && pwd)/$(basename "$1")")
    fi
    shift
    first=()
fi

# THE LOG IS A FILE WHEN NOBODY IS AT A TERMINAL - a double-click, the
# application menu - one per start, in $XDG_STATE_HOME/Go.dot/logs
# (~/.local/state), where a tester can find it and attach the newest. From a
# terminal it stays on the terminal, as it always has.
if [ ! -t 2 ]; then
    logs="${XDG_STATE_HOME:-$HOME/.local/state}/Go.dot/logs"
    log="$logs/go.dot-$(date +%Y%m%d-%H%M%S).log"

    # NO LOG IS NO REASON NOT TO START (audit 2026-12-26, B173): a home that
    # cannot be written to, or a folder left by a run with sudo, stopped the
    # script here and nothing said so.
    if mkdir -p "$logs" 2>/dev/null && : >>"$log" 2>/dev/null; then
        exec >>"$log" 2>&1
    fi
fi

# GNOME'S TOUCHSCREEN GESTURES HELD WHILE GO.DOT IS OPEN. GNOME Shell takes a
# three-finger swipe or an edge drag away from the window, fingers and all, and
# no application can say no. spatcore's extension, shared with WFS-DIY, holds
# those gestures while a registered application has a window open and gives
# them back after (gnome-shell/gesture-hold.sh). Go.dot registers itself ONCE,
# on a machine with GNOME Shell and a touchscreen - a desk without one is left
# as it is - and GNOME loads the extension at the next login, which the
# notification says. Never a reason not to start: any failure here is ignored.
# A user who would rather keep the gestures: `gesture-hold.sh unregister Go.dot`
# and a file named gesture-hold-off in $data, which stops this asking again.
has_touchscreen() {
    command -v udevadm >/dev/null 2>&1 || return 1
    local dev props
    for dev in /dev/input/event*; do
        [ -e "$dev" ] || continue
        # Read whole, then searched: through a pipe, grep -q leaving early would
        # be udevadm's SIGPIPE, which pipefail reports as a failure.
        props="$(udevadm info --query=property --name="$dev" 2>/dev/null)" || continue
        grep -qx 'ID_INPUT_TOUCHSCREEN=1' <<<"$props" && return 0
    done
    return 1
}
hold="$here/gnome-shell/gesture-hold.sh"
held="${XDG_CONFIG_HOME:-$HOME/.config}/spatcore/touch/gnome-gesture-hold/Go.dot"
if [ -x "$hold" ] && [ ! -e "$held" ] && [ ! -e "$data/gesture-hold-off" ] \
   && command -v gnome-shell >/dev/null 2>&1 && has_touchscreen; then
    said="$("$hold" register Go.dot 2>&1)" || said=""
    if [ -n "$said" ]; then
        echo "go.dot: $said" >&2
        if command -v notify-send >/dev/null 2>&1; then
            notify-send --app-name=Go.dot "Go.dot and your touchscreen" "$said" >/dev/null 2>&1 || true
        fi
    fi
fi

# NO --device, deliberately. A bare --device means "the system default" and
# overrides the interface a show has saved for itself, and the window's New and
# Open pass every flag on to the show they start - so it would pin every show to
# the default. Each show says whether to open an interface and which one; the
# empty one says "the system default".
#
# THROUGH PIPEWIRE'S JACK WHEN IT IS INSTALLED (pw-jack, from pipewire-jack).
# A desktop running PipeWire holds the audio interface, and plain ALSA then
# offers only its stereo pair; as a JACK client Go.dot sees every channel, and
# the desktop keeps its sound. pw-jack points wfg at PipeWire's libjack, which
# is what makes "JACK" appear in Show settings - from a double-click too, since
# the desktop entry runs this script. Without pw-jack, plain wfg.
#
# --ui is resolved against the working directory, so run from beside the binary.
cd "$here"
if command -v pw-jack >/dev/null 2>&1; then
    exec pw-jack ./wfg serve ${show[@]+"${show[@]}"} --window --ui=console --remember ${first[@]+"${first[@]}"} "$@"
fi
exec ./wfg serve ${show[@]+"${show[@]}"} --window --ui=console --remember ${first[@]+"${first[@]}"} "$@"

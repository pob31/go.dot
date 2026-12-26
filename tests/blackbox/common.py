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

"""What a black-box driver needs, and nothing that knows how Go.dot works.

STDLIB ONLY. No requests, no websockets, no pytest. This runs on three CI
runners and on a contributor's machine, and every dependency is one more thing
that can be missing on one of them at the moment somebody needs the test most.
The RFC 6455 client below is ~80 lines and has no other cost.

BLACK BOX MEANS BLACK BOX. Nothing here imports the engine, links the library or
reads a header. It launches the shipped binary, speaks the protocols a real
client speaks, and reads what comes back. That is the point: the unit suite
already checks that the engine agrees with itself, and what it cannot check is
whether the thing we ship answers a socket.

A SEPARATE OSC CODEC, deliberately. It is small, it is written from the
specification, and it shares no code with the C++ one under test. A driver that
encoded through the implementation it is checking would agree with it about any
mistake they both made — which is the same reason the byte fixtures in
OscCodecTests.cpp are hand-written.
"""

from __future__ import annotations

import atexit
import base64
import json
import os
import secrets
import shutil
import socket
import struct
import signal
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HOST = "127.0.0.1"

# Generous, because these are CI runners under load rather than a workstation.
# A timeout that fires spuriously teaches people to re-run rather than to read.
STARTUP_TIMEOUT = 30.0
REPLY_TIMEOUT = 15.0


class HarnessError(RuntimeError):
    """Something the driver could not do. Distinct from a test FAILING."""


# =============================================================================
# OSC, from the specification
# =============================================================================

def _pad(n: int) -> int:
    return (n + 3) & ~3


def osc_string(text: str) -> bytes:
    raw = text.encode("ascii") + b"\0"
    return raw + b"\0" * (_pad(len(raw)) - len(raw))


def osc_encode(address: str, args: "list | None" = None) -> bytes:
    """One OSC message. Supports the types this harness actually sends."""
    args = args or []
    tags = ","
    payload = b""

    for value in args:
        if isinstance(value, bool):
            tags += "T" if value else "F"
        elif isinstance(value, int):
            tags += "i"
            payload += struct.pack(">i", value)
        elif isinstance(value, float):
            tags += "f"
            payload += struct.pack(">f", value)
        elif isinstance(value, str):
            tags += "s"
            payload += osc_string(value)
        else:
            raise HarnessError(f"cannot encode {type(value).__name__} as OSC")

    return osc_string(address) + osc_string(tags) + payload


def osc_decode(data: bytes):
    """(address, [values]) or None. Refuses rather than guesses, like the codec
    it is checking: a decoder that fabricates a zero for a truncated float is
    how three parameter changes nobody made reach a fader."""
    def read_string(pos: int):
        end = data.find(b"\0", pos)
        if end < 0:
            return None, pos
        return data[pos:end].decode("ascii", "replace"), _pad(end + 1 - pos) + pos

    address, pos = read_string(0)
    if address is None:
        return None

    tags, pos = read_string(pos)
    if tags is None or not tags.startswith(","):
        return None

    values = []
    for tag in tags[1:]:
        if tag == "i":
            if pos + 4 > len(data):
                return None
            values.append(struct.unpack_from(">i", data, pos)[0])
            pos += 4
        elif tag == "h":
            if pos + 8 > len(data):
                return None
            values.append(struct.unpack_from(">q", data, pos)[0])
            pos += 8
        elif tag == "f":
            if pos + 4 > len(data):
                return None
            values.append(struct.unpack_from(">f", data, pos)[0])
            pos += 4
        elif tag == "d":
            if pos + 8 > len(data):
                return None
            values.append(struct.unpack_from(">d", data, pos)[0])
            pos += 8
        elif tag == "s":
            text, pos = read_string(pos)
            if text is None:
                return None
            values.append(text)
        elif tag == "T":
            values.append(True)
        elif tag == "F":
            values.append(False)
        else:
            return None                 # an unknown tag takes the message with it

    return address, values


def send_udp(port: int, packet: bytes) -> None:
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.sendto(packet, (HOST, port))


# =============================================================================
# HTTP, over a raw socket
# =============================================================================

def http_get_bytes(port: int, target: str) -> "tuple[int, dict, bytes]":
    """(status, headers, body), with the body exactly as it came off the wire.

    A raw socket rather than urllib, for the reason the C++ tests use one:
    OSCQuery's attribute queries are BARE keys — `?VALUE`, not `?VALUE=` — and a
    client library that normalises the query string asks a different question
    from the one intended. urllib also hides a 204's status behind an exception
    path, and 204 is a status this suite asserts.

    BYTES, BECAUSE `/ui` SERVES FILES. `http_get` below decodes to `str` with
    "replace", which is right for JSON and for a page, and is exactly wrong for
    a PNG or a font: every byte the decoder cannot place becomes U+FFFD, so a
    driver comparing what came back with what is on disk would be comparing two
    mangled copies and finding them equal. Anything asserting that a file was
    served unchanged has to start here.

    The headers come back with lower-cased names, since RFC 9110 §5.1 makes
    them case-insensitive and a driver should not have to guess the server's
    capitalisation. `Content-Type` is the header a MIME table is judged on.
    """
    request = (f"GET {target} HTTP/1.1\r\n"
               f"Host: {HOST}:{port}\r\n"
               f"Connection: close\r\n\r\n").encode("ascii")

    # A CONNECTION THE SERVER DROPPED UNREAD IS ASKED AGAIN, twice at most
    # (2026-10-13). The server gives a connection one second to deliver its
    # request (juce_simpleweb's `timeout_request`) and closes it unread past
    # that; on a starved machine the second can pass between its accept and its
    # read, and the request sent at once is answered by a reset - Windows'
    # 10053 in the middle of phase9b-mic.C on CI (run 38350416745), and here
    # with a dozen media-edit drivers on two processors. A GET asks for nothing
    # to change, so asking it again is what any client of the tree does; a
    # server that is gone refuses the connection, which is never retried.
    for attempt in range(3):
        try:
            with socket.create_connection((HOST, port), timeout=REPLY_TIMEOUT) as sock:
                sock.sendall(request)
                chunks = []
                while True:
                    block = sock.recv(65536)
                    if not block:
                        break
                    chunks.append(block)
            break
        except (ConnectionAbortedError, ConnectionResetError):
            if attempt == 2:
                raise
            time.sleep(0.1)

    response = b"".join(chunks)
    head, _, body = response.partition(b"\r\n\r\n")
    lines = head.split(b"\r\n")
    first = lines[0].decode("ascii", "replace")

    try:
        status = int(first.split(" ")[1])
    except (IndexError, ValueError):
        raise HarnessError(f"unparseable status line: {first!r}")

    headers = {}

    for line in lines[1:]:
        name, colon, value = line.decode("latin-1").partition(":")

        if colon:                       # a line without one is not a field
            headers[name.strip().lower()] = value.strip()

    return status, headers, body


def http_get(port: int, target: str) -> "tuple[int, str]":
    """(status, body), the body decoded as UTF-8 — text, JSON and pages.

    The same request as `http_get_bytes`, which does the work; this is the form
    every existing driver reads, and it stays the obvious one to reach for as
    long as what is being read is text.
    """
    status, _headers, body = http_get_bytes(port, target)

    return status, body.decode("utf-8", "replace")


def wait_until(predicate, timeout: float = REPLY_TIMEOUT, interval: float = 0.02):
    """Polls `predicate` until it returns something truthy, or the deadline.

    Returns the truthy value, or None.

    THE ONE WAY TO WAIT. A datagram crosses a socket, joins a queue, is applied
    by the tick thread and published in the next snapshot; on a workstation that
    is a few milliseconds and on a loaded CI runner it is however long the
    runner takes. A fixed sleep followed by one read is therefore a guess about
    a machine nobody has measured, and every guess is right until the day it is
    not - which is what "flaky" means. Polling with a deadline asks for the
    thing rather than for the time, and only a genuine fault runs the deadline
    out.
    """
    deadline = time.monotonic() + timeout

    while True:
        try:
            value = predicate()
        except (HarnessError, OSError, ValueError, KeyError, IndexError, TypeError):
            value = None

        if value:
            return value

        if time.monotonic() >= deadline:
            return None

        time.sleep(interval)


def http_json(port: int, target: str):
    status, body = http_get(port, target)

    if status != 200:
        raise HarnessError(f"GET {target} returned {status}, expected 200")

    try:
        return json.loads(body)
    except json.JSONDecodeError as exc:
        raise HarnessError(f"GET {target} returned unparseable JSON: {exc}")


# =============================================================================
# WebSocket, RFC 6455, client side only
# =============================================================================

class WSClient:
    """Text frames in and out, binary frames decoded as OSC.

    Started from WFS-DIY's oscquery_echo_check.py, which is the author's own
    RFC 6455 client and already proven against this same server module.
    """

    def __init__(self, port: int, name: str = "ws"):
        self.name = name
        self.pushes: "list[tuple[str, list]]" = []
        self.texts: "list[str]" = []
        self._lock = threading.Lock()
        self._closing = False

        self._sock = socket.create_connection((HOST, port), timeout=REPLY_TIMEOUT)

        key = base64.b64encode(secrets.token_bytes(16)).decode("ascii")
        self._sock.sendall(
            (f"GET / HTTP/1.1\r\n"
             f"Host: {HOST}:{port}\r\n"
             f"Upgrade: websocket\r\n"
             f"Connection: Upgrade\r\n"
             f"Sec-WebSocket-Key: {key}\r\n"
             f"Sec-WebSocket-Version: 13\r\n\r\n").encode("ascii"))

        response = b""
        while b"\r\n\r\n" not in response:
            chunk = self._sock.recv(4096)
            if not chunk:
                raise HarnessError(f"[{name}] the server closed during the handshake")
            response += chunk

        status = response.split(b"\r\n", 1)[0].decode("ascii", "replace")

        if " 101 " not in status + " ":
            raise HarnessError(f"[{name}] handshake refused: {status}")

        self._buf = response.split(b"\r\n\r\n", 1)[1]
        self._reader = threading.Thread(target=self._read_loop, daemon=True)
        self._reader.start()

    # -- sending ------------------------------------------------------------

    def _frame(self, opcode: int, payload: bytes) -> None:
        mask = secrets.token_bytes(4)
        header = bytes([0x80 | opcode])
        n = len(payload)

        if n < 126:
            header += bytes([0x80 | n])
        elif n < 65536:
            header += bytes([0x80 | 126]) + struct.pack(">H", n)
        else:
            header += bytes([0x80 | 127]) + struct.pack(">Q", n)

        masked = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
        self._sock.sendall(header + mask + masked)

    def send_text(self, text: str) -> None:
        self._frame(0x1, text.encode("utf-8"))

    def send_osc(self, address: str, args: "list | None" = None) -> None:
        self._frame(0x2, osc_encode(address, args))

    def listen(self, address: str) -> None:
        self.send_text(json.dumps({"COMMAND": "LISTEN", "DATA": address}))

    def ignore(self, address: str) -> None:
        self.send_text(json.dumps({"COMMAND": "IGNORE", "DATA": address}))

    # -- receiving ----------------------------------------------------------

    def _recv_exact(self, n: int) -> bytes:
        while len(self._buf) < n:
            chunk = self._sock.recv(65536)
            if not chunk:
                raise ConnectionError("closed")
            self._buf += chunk

        out, self._buf = self._buf[:n], self._buf[n:]
        return out

    def _read_loop(self) -> None:
        try:
            while not self._closing:
                first = self._recv_exact(2)
                opcode = first[0] & 0x0F
                length = first[1] & 0x7F

                if length == 126:
                    length = struct.unpack(">H", self._recv_exact(2))[0]
                elif length == 127:
                    length = struct.unpack(">Q", self._recv_exact(8))[0]

                payload = self._recv_exact(length) if length else b""

                if opcode == 0x8:                       # close
                    return
                if opcode == 0x1:
                    with self._lock:
                        self.texts.append(payload.decode("utf-8", "replace"))
                elif opcode == 0x2:
                    decoded = osc_decode(payload)
                    if decoded is not None:
                        with self._lock:
                            self.pushes.append(decoded)
        except (OSError, ConnectionError):
            return

    def pushes_for(self, address: str) -> list:
        with self._lock:
            return [values for addr, values in self.pushes if addr == address]

    def drain(self) -> None:
        """Forgets every push received so far.

        A subscription joins a LIVE STREAM. The engine publishes a snapshot -
        which is the moment an HTTP read can see the new value - and pushes the
        diff for it a moment later, so a client that subscribes between those
        two points legitimately receives a change that was published just before
        it landed. That is not a bug in the engine and there is no OSCQuery
        semantics for "subscribe as of a snapshot".

        So a test that means "my own write was not echoed to me" has to say
        exactly that: subscribe, let anything already in flight arrive, forget
        it, and only then write.
        """
        with self._lock:
            self.pushes.clear()

    def wait_for_push(self, address: str, timeout: float = REPLY_TIMEOUT, value=None):
        """The latest push for an address - or, given `value`, that push.

        WITH A VALUE IT WAITS FOR THAT VALUE. A subscription joins a live
        stream, and a diff published just before the LISTEN landed can arrive
        after it, so "the next push on this address" and "the push for the
        change somebody just made" are different questions. A test that means
        the second has to ask it. None when the deadline passes.
        """
        deadline = time.monotonic() + timeout

        while time.monotonic() < deadline:
            found = self.pushes_for(address)

            if value is None and found:
                return found[-1]

            if value is not None and value in found:
                return value

            time.sleep(0.02)

        return None

    def close(self) -> None:
        self._closing = True
        try:
            self._frame(0x8, b"")
        except OSError:
            pass
        try:
            self._sock.close()
        except OSError:
            pass


# =============================================================================
# The binary under test
# =============================================================================

def find_binary() -> Path:
    """The `wfg` this run should exercise.

    WFG_BINARY first, because ctest passes $<TARGET_FILE:wfg> and that is the
    only spelling that works on both the single-config Ninja jobs and the
    multi-config Windows one. The search below is for a person running this by
    hand.
    """
    override = os.environ.get("WFG_BINARY")

    if override:
        path = Path(override)
        if not path.is_file():
            raise HarnessError(f"WFG_BINARY is set to {path}, which is not a file")
        return path

    root = Path(__file__).resolve().parent.parent.parent
    name = "wfg.exe" if sys.platform == "win32" else "wfg"

    for candidate in sorted(root.glob(f"build/*/src/**/{name}")):
        if candidate.is_file():
            return candidate

    raise HarnessError(
        "cannot find a wfg binary. Build one, or set WFG_BINARY to its path.")


_driver_engine_folder: "Path | None" = None


def driver_engine_folder() -> Path:
    """This driver's own engine folder, made the first time a serve asks.

    THE MACHINE'S FOLDER IS NOT A TEST'S TO SHARE (2026-10-13, when ctest began
    running the suite in parallel). A serve given no --engine-folder works in
    the user's own - %APPDATA%\\Go.dot\\engine, ~/.config/Go.dot/engine - and
    writes there: Tracktion's settings, the second of silence every resident
    clip sits on (written once, by whichever serve gets there first, and read
    by the others while it may still be half written), a process cue's patch as
    <cue>.pd - the same name in both locales' runs of one driver, since they
    play the same fixture - and the audio defaults beside it. One driver at a
    time, that was only untidy; two at once, it is two processes writing one
    file. So every serve a driver starts without naming a folder gets this one:
    in a temporary folder of its own, with the folder's siblings (the pairing,
    the audio defaults, the show to reopen) inside it too, gone when the driver
    exits.

    ONE PER DRIVER, NOT ONE PER SERVE: a driver that starts a second serve, as
    several do to read back what the first one kept, finds what the first wrote
    - as it did in the shared folder. A driver that wants a folder of its own
    making (pairing.py, the plugin scans, a main and its backup) still passes
    one, and that one stands.
    """
    global _driver_engine_folder

    if _driver_engine_folder is None:
        machine = Path(tempfile.mkdtemp(prefix="wfg-machine-"))
        atexit.register(shutil.rmtree, machine, True)
        _driver_engine_folder = machine / "engine"
        _driver_engine_folder.mkdir()

    return _driver_engine_folder


class Server:
    """A running `wfg serve`, on ports the OS chose.

    PORT 0 FOR BOTH, always. ctest runs in parallel and a fixed port makes a
    suite that cannot run twice at once; it also makes two developers on one
    build machine collide. The bound numbers are read back off stdout, which is
    why `serve` prints them in a fixed shape.
    """

    def __init__(self, bundle: Path, log: "Path | None" = None,
                 locale: "str | None" = None,
                 sample_rate: "int | None" = 48000, buffer_size: "int | None" = 128,
                 hosted: bool = False, render: "Path | None" = None,
                 ui: "Path | None" = None, device: "str | None" = None,
                 window: bool = False, theme: "Path | None" = None,
                 device_type: "str | None" = None,
                 proxy_deadline_us: "int | None" = None,
                 engine_folder: "Path | None" = None,
                 input_wav: "Path | None" = None,
                 env: "dict | None" = None,
                 recover: bool = False,
                 hold: bool = False,
                 midi_render: "dict | None" = None,
                 midi_play: "dict | None" = None,
                 midi_play_loop: "dict | None" = None,
                 extra_args: "list[str] | None" = None,
                 role: "str | None" = "none",
                 http_port: int = 0):
        # PORT 0 unless a driver names one: a new main started on the port its
        # backup is dialling (pair_link.py) is the one that does.
        argv = [str(find_binary()), "serve", str(bundle), f"--http-port={http_port}", "--osc-port=0"]
        if sample_rate is not None:
            argv.append(f"--sample-rate={sample_rate}")
        if buffer_size is not None:
            argv.append(f"--buffer={buffer_size}")

        # --hosted puts a real Tracktion graph under the clock instead of a
        # dummy one, and --render writes what comes out of it to a WAV. That
        # pair is how "GO makes a sound" is asserted on a runner with no audio
        # interface: the same code path a device would drive, minus the device,
        # with the samples on disk afterwards for anybody to look at.
        if hosted:
            argv.append("--hosted")
        if render is not None:
            argv.append(f"--render={render}")

        # --input-wav feeds the hosted interface's logical inputs from a file,
        # looped (Phase 9b): how a runner with no interface hears a live one.
        if input_wav is not None:
            argv.append(f"--input-wav={input_wav}")

        # --ui serves a client from /ui on this same HTTP port. Same origin as
        # the tree it reads, so there is no CORS anywhere and a tablet reaches
        # it by the address it already needs to know.
        if ui is not None:
            argv.append(f"--ui={ui}")

        # --device names a real interface, which is a fact about the machine
        # rather than about the show. A driver that wants one asks `wfg devices`
        # for the name first: the two verbs have to agree on the spelling or
        # neither is any use.
        if device is not None:
            argv.append(f"--device={device}")
        if device_type is not None:
            argv.append(f"--device-type={device_type}")
        if proxy_deadline_us is not None:
            argv.append(f"--proxy-deadline-us={proxy_deadline_us}")

        # --engine-folder keeps the machine's own folder - the known plugin
        # list above all - out of the developer's real one (2026-09-26). A
        # driver that scans must pass one: a scan WRITES the list. One that
        # passes none gets the driver's own (driver_engine_folder says why),
        # never the user's: ctest runs drivers side by side.
        machine_folder = engine_folder if engine_folder is not None else driver_engine_folder()
        argv.append(f"--engine-folder={machine_folder}")

        # And YOUR PRESETS somewhere of the driver's own (namespace draft 76,
        # ASB): serve reads Documents/Go.dot/Device presets otherwise, and the
        # developer's own presets are no driver's business. Beside the engine
        # folder, so it goes where that goes; a driver that names its own wins.
        if not any(arg.startswith("--user-presets=") for arg in (extra_args or [])):
            argv.append(f"--user-presets={Path(machine_folder) / 'presets'}")

        # AND NO MULTICAST DNS unless the driver is about it (namespace draft
        # 76): a serve that announced itself would put every driver's Go.dot
        # on the developer's network, coming and going for an hour.
        if not any(arg.startswith("--mdns-") or arg == "--no-mdns" for arg in (extra_args or [])):
            argv.append("--no-mdns")

        # --window opens the compiled client over this same engine, in this
        # same process (namespace draft section 14.16). Off by default here as
        # it is in the verb, and for the same reason: every driver in this
        # folder runs headless, and a window one of them opened by accident
        # would be a test that needs a display. What wants it is M25, which
        # measures what the window costs the tick thread.
        if window:
            argv.append("--window")
        if theme is not None:
            argv.append(f"--theme={theme}")

        # --recover adopts what an earlier session left behind - recovery/, or
        # the newest recovery.previous.N/ when there is none - before the first
        # publish: the answer to the offer for a script with nobody to click
        # (namespace draft section 14.10). A recovery that cannot be read stops
        # the start with exit 2, and that surfaces below as the HarnessError
        # every early exit raises: "serve exited 2 before it was ready", with
        # serve's own sentence from stderr after it.
        if recover:
            argv.append("--recover")

        # --hold starts the machine holding (namespace draft section 58, RD.1):
        # nothing leaves for a device, and every held send counts as sent - the
        # backup's half of redundancy, and a muted spare for a rehearsal.
        if hold:
            argv.append("--hold")

        # --midi-render=<port>=<file> puts a file behind a port the show
        # declares, by the show's name for it (namespace draft section 59, TC.5,
        # AHV): one line a message, `sent_ns due_ns` and the bytes in hex, so a
        # runner with no MIDI port sees what MTC did and when. Repeatable, one
        # entry here a port; the path is given whole, since serve resolves a
        # relative one against where it was started.
        for port, path in (midi_render or {}).items():
            argv.append(f"--midi-render={port}={path}")

        # --midi-play=<port>=<file> is the other way round (namespace draft
        # section 60, TG.4, AIZ): a file in --midi-render's own format played
        # INTO a port's input at its lines' moments, as if a cable had brought
        # it - MTC to the reader, anything else to the triggers and surfaces.
        # --midi-play-loop plays it again and again, each pass after the last
        # step between two of its lines. The port by the show's name again,
        # one entry here a port, the path given whole.
        for port, path in (midi_play or {}).items():
            argv.append(f"--midi-play={port}={path}")
        for port, path in (midi_play_loop or {}).items():
            argv.append(f"--midi-play-loop={port}={path}")

        # EVERY DRIVER RUNS UNPAIRED UNLESS IT ASKS (namespace draft section 58,
        # RD.5). A serve not given --engine-folder reads the developer's own
        # pairing.xml, and from RD.5 a machine whose file says `backup` dials
        # the peers in it - so a driver run on the author's paired machine
        # would ring his other computer from a test. Every serve here is given
        # a folder of the tests' own now (above), so that file is never read;
        # the role is still said, because a folder a driver passes may hold a
        # pairing a serve before it wrote there. --role=none for this run,
        # never written; `role="main"` or `role="backup"` for a driver that
        # pairs, and `role=None` for one that wants the file read (pairing.py).
        # A --role a driver puts in extra_args is its own word, and stands.
        if role is not None and not any(arg.startswith("--role=") for arg in (extra_args or [])):
            argv.append(f"--role={role}")

        # Anything else a driver wants on the line, as given: the pairing's
        # --role, --peer and --link-timeout (RD.4) are the first users.
        if extra_args:
            argv.extend(extra_args)

        if log is not None:
            argv.append(f"--log={log}")
        if locale is not None:
            argv.append(f"--wfg-locale={locale}")

        self.argv = argv

        # Extra environment for the engine and every child it launches - the
        # plugin scan reads LV2_PATH, for one.
        environment = None
        if env:
            environment = dict(os.environ)
            environment.update(env)

        self.process = subprocess.Popen(
            argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=environment)

        self.http_port = 0
        self.osc_port = 0

        # Every `wfg: ...` line the engine printed while starting, in order.
        # The ports are read out of two of them; the rest are things it wants
        # somebody to know, and a driver may want to assert one.
        self.notices: "list[str]" = []
        self._stderr: "list[str]" = []

        deadline = time.monotonic() + STARTUP_TIMEOUT

        while (self.http_port == 0 or self.osc_port == 0) \
                and time.monotonic() < deadline:
            line = self.process.stdout.readline()

            if not line:
                if self.process.poll() is not None:
                    raise HarnessError(
                        f"serve exited {self.process.returncode} before it was ready:\n"
                        + self.process.stderr.read())
                continue

            parts = line.split()

            if parts and parts[0] == "wfg:":
                self.notices.append(line.strip())

            if len(parts) == 3 and parts[0] == "wfg:":
                if parts[1] == "http":
                    self.http_port = int(parts[2])
                elif parts[1] == "osc":
                    self.osc_port = int(parts[2])

        if self.http_port == 0 or self.osc_port == 0:
            self.stop()
            raise HarnessError(
                f"serve did not report both ports within {STARTUP_TIMEOUT}s")

    def __enter__(self) -> "Server":
        return self

    def __exit__(self, *exc) -> None:
        self.stop()

    def ends_here(self) -> None:
        """The driver's word that it has ended this engine itself, or waits for
        its end: `stop` then has no fault to find in how it went (B178)."""
        self.end_is_meant = True

    def stop(self) -> None:
        asked_to_leave = False

        # GONE BEFORE IT WAS ASKED (audit 2026-12-26, B178): an engine that died
        # after a driver's last question - in a fade's tail, an Esc's teardown,
        # a last autosave - left a code nobody looked at, and the driver was
        # green. Nought is an engine told to quit by the driver's own command.
        died = self.process.poll()

        if died not in (None, 0) and not getattr(self, "end_is_meant", False) and not getattr(self, "end_told", False):
            self.end_told = True
            raise HarnessError(f"serve had already ended, with code {died}, before the driver was done with it:\n"
                               + (_rest_of(self.process.stderr) or "")[-2000:])

        if self.process.poll() is None:
            self._let_the_log_catch_up()
            self.process.terminate()
            asked_to_leave = True
            try:
                self.process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait(timeout=10)

        # WHAT THE ENGINE SAID ON ITS WAY OUT, read for one thing only: a
        # report from the real-time sanitizer. The rtsan CI job builds with it
        # and runs with halt_on_error=0, so a `wfg` that walks into a lock on
        # the audio thread carries on and says so on stderr - a pipe nobody
        # reads after the ports, which is where the report used to vanish. It
        # is printed here, into the test's output, where the job's gate reads
        # it (.github/workflows/ci.yml), and the driver fails. Read on a thread
        # with a deadline: a helper the engine started can outlive it holding
        # the pipe's write end, and a plain read would then wait for that
        # helper instead of returning. A driver that already read stderr
        # itself (device_serve, crash_during_write) leaves nothing to find.
        report = sanitizer_report(_rest_of(self.process.stderr))

        if report:
            print(report, flush=True)
            raise HarnessError("serve printed a real-time sanitizer report (above)")

        # HOW IT LEFT, read for one thing only: a signal that was not ours.
        # Asked to leave, the engine stops everything it started and returns;
        # on macOS and Linux one that died on the way is a negative code, the
        # signal's number. Nobody read it, and since the Stream Decks' reader
        # came beside the SpaceMouse's a serve on the Mac mini died in its last
        # moment, taking hidapi down, with every driver green (found
        # 2026-12-25; namespace draft §192). Our own two signals
        # are not a fault: the one that asks, where the engine was still too
        # early to have a handler for it, and the kill after ten seconds. On
        # Windows the asking is the ending, and the code says nothing.
        code = self.process.returncode

        if asked_to_leave and code is not None and code < 0 \
                and code not in (-signal.SIGTERM, -getattr(signal, "SIGKILL", 9)):
            raise HarnessError(f"serve died of signal {-code} as it quit")


    def wait_for_log(self, timeout: float = REPLY_TIMEOUT) -> bool:
        """Waits until what the engine has applied is on disk in its log, for
        a driver that reads the log while the server is still running.

        A record the engine applied is not yet a line in the file: the log is
        written by a thread of low priority (2026-10-06), and on a machine that
        is busy with other work - a runner, or ctest running the suite side by
        side - that thread can be seconds behind the published tree. A driver
        that saw a value change and then read the file found the record "none
        logged" (phase9c_take.py under sixteen parallel entries, 2026-10-13),
        though the line arrived a moment later. True once two ticks have passed
        and `/godot/engine/logPending` reads nought; False at the deadline.
        """
        def value(address):
            reply = http_json(self.http_port, address + "?VALUE")
            return int(reply["VALUE"][0])

        # In a list, so that a tick of nought is an answer too.
        answered = wait_until(lambda: [value("/godot/engine/tick")], timeout=timeout)

        if not answered:
            return False

        first = answered[0]

        return bool(wait_until(lambda: value("/godot/engine/tick") >= first + 2
                                       and value("/godot/engine/logPending") == 0,
                               timeout=timeout))

    def _let_the_log_catch_up(self, timeout: float = 3.0) -> None:
        """Waits until the engine log's lines are on disk, before a stop.

        THE LOG IS WRITTEN BY A LOW-PRIORITY THREAD (2026-10-06), and on
        Windows terminate() is TerminateProcess: no destructor runs and what
        was still queued is lost. A driver that reads the log after the server
        has gone would then find the last records missing. So: two ticks, for
        whatever the driver sent just before stopping to be applied, then
        `/godot/engine/logPending` at nought. Best effort and bounded - a server
        that cannot answer, or an engine older than the node, is stopped as
        before.
        """
        if self.http_port == 0 or not any(a.startswith("--log=") for a in self.argv):
            return

        def value(address):
            reply = http_json(self.http_port, address + "?VALUE")
            return int(reply["VALUE"][0])

        try:
            first = value("/godot/engine/tick")
            deadline = time.monotonic() + timeout

            while time.monotonic() < deadline:
                if value("/godot/engine/tick") >= first + 2 and value("/godot/engine/logPending") == 0:
                    return
                time.sleep(0.02)
        except Exception:
            return


def _rest_of(stream, timeout: float = 5.0) -> str:
    """What is left in a child's pipe, or "" if it cannot be read in time."""
    if stream is None:
        return ""

    got: "list[str]" = []

    def read() -> None:
        try:
            got.append(stream.read() or "")
        except (OSError, ValueError):
            pass

    reader = threading.Thread(target=read, daemon=True)
    reader.start()
    reader.join(timeout)
    return got[0] if got else ""


def sanitizer_report(text: str) -> str:
    """The real-time sanitizer's report lines in `text`, or "".

    The name is assembled rather than written out, so that nothing but a
    real report can put it into a test's output: the CI gate fails the job on
    it, wherever it appears.
    """
    tell = "Realtime" + "Sanitizer"

    if tell not in text:
        return ""

    return "\n".join(line for line in text.splitlines()
                     if tell in line or line.startswith("    #"))


def run_wfg(*args: str) -> "tuple[int, str, str]":
    """One shot of the binary. (exit code, stdout, stderr).

    A sanitizer report in what it printed is echoed into this test's output,
    where the rtsan job's gate reads it (see Server.stop).
    """
    done = subprocess.run([str(find_binary()), *args],
                          capture_output=True, text=True, timeout=120)
    report = sanitizer_report(done.stdout + done.stderr)

    if report:
        print(report, flush=True)

    return done.returncode, done.stdout, done.stderr


# =============================================================================
# Reporting
# =============================================================================

class Report:
    """Checks, counted, with every failure printed rather than the first.

    A driver that stops at the first failure makes each CI round trip worth one
    fact. This one runs everything it can and prints all of it.
    """

    def __init__(self, title: str):
        self.title = title
        self.failures: "list[str]" = []
        self.voided: "list[str]" = []
        self.checks = 0
        print(f"=== {title} ===")

    def check(self, condition: bool, description: str, detail: str = "") -> bool:
        self.checks += 1

        if condition:
            #  The farm's Release timing lane sets WFG_REPORT_DETAIL: a pass's reading is what the bounds are set from.
            shown = f"\n         {detail}" if detail and os.environ.get("WFG_REPORT_DETAIL") == "1" else ""
            print(f"  ok   {description}{shown}")
            return True

        line = f"{description}" + (f"\n         {detail}" if detail else "")
        print(f"  FAIL {line}")
        self.failures.append(line)
        return False

    def void(self, description: str, reason: str) -> None:
        """A CHECK THIS RUN COULD NOT MAKE, and why - never a pass, never a
        failure. For a level the runner's own starvation took away while the
        engine did what it promises then (a plugin that cannot keep up is
        silent, and says so): the proof is left to a run on a machine that
        keeps up, and every other platform's job makes it."""
        self.voided.append(description)
        print(f"  void {description}\n         {reason}")

    def equal(self, actual, expected, description: str, detail: str = "") -> bool:
        note = f"expected {expected!r}, got {actual!r}"

        if detail:
            note += "\n         " + detail

        return self.check(actual == expected, description, note)

    def finish(self) -> int:
        print()

        if self.failures:
            print(f"{self.title}: FAILED — "
                  f"{len(self.failures)} of {self.checks} checks")
            return 1

        voided = f", {len(self.voided)} void" if self.voided else ""
        print(f"{self.title}: ok — {self.checks} checks{voided}")
        return 0


def logged_before(log: Path, verb: str, until: "str | None" = None, containing: "str | None" = None) -> int:
    """How many `verb` records a session's log holds before the first line with
    `until` in it - every one, with no `until` - and, with `containing`, only
    those that say it. How a driver tells the engine failing a plugin on its
    own for lateness (a starved runner: "stopped answering") from the kill it
    asked for, or from a child that died, which is never the runner's doing."""
    try:
        lines = log.read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError:
        return 0
    count = 0
    for line in lines:
        if until is not None and until in line:
            break
        if f" {verb} " in line and (containing is None or containing in line):
            count += 1
    return count


# A window read from fewer answered blocks than this reads nothing.
ANSWERED_ENOUGH = 5


def answered_level(samples: "list[float]", start_frame: int, end_frame: int,
                   block: int) -> "tuple[float | None, int, int]":
    """WHAT THE BLOCKS A PLUGIN ANSWERED IN TIME ARE AT, between two frames.

    A constant source through a plugin that answers in time is level, block
    after block. A block it is late for is silent, and the blocks either side
    of the silence fade (decision CV, 2026-09-26), so neither says anything
    about what the plugin does to the sound - and a starved CI runner makes a
    great many of them (a quarter of a window on Windows at e20beff, which slid
    a plain median off the level into the fades). The level is the median of
    the blocks that are flat and not silent; with it, how many there were and
    how many blocks the window held. The window starts on a block boundary, so
    each block read is one the engine rendered - a render drops whole blocks,
    if any, and a block read across two holds whatever changed between them."""
    first = -(-max(0, start_frame) // block) * block
    part = samples[first:max(0, end_frame)]
    means = []
    seen = 0
    for i in range(0, len(part) - block + 1, block):
        piece = [abs(s) for s in part[i:i + block]]
        seen += 1
        mean = sum(piece) / block
        if max(piece) - min(piece) <= 0.002 and mean > 0.002:
            means.append(mean)
    if not means:
        return None, 0, seen
    means.sort()
    return means[len(means) // 2], len(means), seen


def check_level(report: Report, reading: "tuple[float | None, int, int]", expected: float,
                tolerance: float, starved: int, description: str, detail: str = "") -> None:
    """A level read from the answered blocks - or VOID when the runner took the
    whole window away: fewer than a handful answered in time while the engine
    failed the plugin on its own for lateness, which is what it owes then (the
    silence and the words are proved elsewhere). With no such failure said, a
    window with nothing answered in it is a failure: a path that never answers."""
    value, counted, seen = reading
    note = f"{counted} of {seen} blocks answered in time" + (f"; {detail}" if detail else "")
    if counted < ANSWERED_ENOUGH or value is None:
        if starved:
            report.void(description, f"the runner starved the child: {note}; the engine failed it for"
                                     f" lateness {starved} time(s) on its own")
        else:
            report.check(False, description, note)
        return
    report.check(abs(value - expected) <= tolerance, description, f"{value:.4f} against {expected:.4f}; {note}")


def copy_bundle(source: Path, destination: Path) -> Path:
    """A writable copy, because a session that saves must not edit the fixture."""
    if destination.exists():
        shutil.rmtree(destination)

    shutil.copytree(source, destination)
    return destination

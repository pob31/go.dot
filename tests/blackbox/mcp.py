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

"""An agent on the show, end to end (namespace draft 159, MCP.8).

WHAT THIS IS FOR. The unit suite drives the MCP server through its JSON-RPC
entry in the same process. This drives the shipped `wfg serve` the way an agent
program does - HTTP POSTs of JSON-RPC to 127.0.0.1:<port>/mcp, written here
from the protocol, in another language - and the operator's side the way the
window does, with named commands over OSC.

THE SESSION, on tests/fixtures/bundles/minimal:

 1. The handshake names Go.dot; five tools are listed; the window's map, the
    tester's guides and two recipes are offered, and its warnings read.
 2. The agent makes a list and a cue in it; each answer carries the identifier
    the engine drew, and the cue reads back with its name.
 3. Both are the agent's steps, listed at /godot/document/agentSteps; the
    operator's undo history is untouched.
 4. agent.undo takes back the cue alone, the older step standing.
 5. GO and Esc from the agent are refused while the run switch is shut; the
    operator opens it (agent.allowRun) and Esc is applied; shut again, refused.
 6. The operator's own (undo), a device's value and the lock are refused.
 7. A request a web page would send - an Origin that is not this machine's -
    is refused before it is read.
"""

from __future__ import annotations

import json
import shutil
import socket
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import common
import first_sound
from common import HarnessError, Report, Server


REPO_ROOT = Path(__file__).resolve().parent.parent.parent
FIXTURE = REPO_ROOT / "tests" / "fixtures" / "bundles" / "minimal"


def free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


class Agent:
    """An MCP client: JSON-RPC over POST, nothing else."""

    def __init__(self, port: int):
        self.port = port
        self.next_id = 0

    def post(self, body: dict, headers: "dict | None" = None) -> "tuple[int, dict | None]":
        data = json.dumps(body).encode("utf-8")
        request = urllib.request.Request(f"http://127.0.0.1:{self.port}/mcp", data=data, method="POST")
        request.add_header("Content-Type", "application/json")
        request.add_header("Accept", "application/json, text/event-stream")
        for key, value in (headers or {}).items():
            request.add_header(key, value)
        try:
            with urllib.request.urlopen(request, timeout=10) as answer:
                text = answer.read().decode("utf-8")
                return answer.status, (json.loads(text) if text else None)
        except urllib.error.HTTPError as refused:
            return refused.code, None

    def call(self, method: str, params: "dict | None" = None) -> dict:
        self.next_id += 1
        body = {"jsonrpc": "2.0", "id": self.next_id, "method": method}
        if params is not None:
            body["params"] = params
        status, reply = self.post(body)
        if status != 200 or reply is None:
            raise HarnessError(f"{method} answered HTTP {status}")
        return reply

    def tool(self, name: str, arguments: dict) -> "tuple[bool, object]":
        """(isError, the result's text parsed as JSON when it is JSON)."""
        result = self.call("tools/call", {"name": name, "arguments": arguments})["result"]
        text = result["content"][0]["text"]
        try:
            parsed = json.loads(text)
        except ValueError:
            parsed = text
        return bool(result.get("isError")), parsed


def reached(server: Server, address: str, expected) -> bool:
    """Whether a node comes to a value within the wait."""
    return first_sound.wait_for(server, address, expected) == expected


def operator(server: Server, name: str, args: "list | None" = None) -> None:
    """The window's side: a named command over OSC."""
    common.send_udp(server.osc_port, common.osc_encode("/godot/cmd/" + name.replace(".", "/"), args or []))


def run(locale: "str | None") -> int:
    report = Report("An agent on the show (MCP)")
    work = Path(tempfile.mkdtemp(prefix="wfg-mcp-"))

    try:
        bundle = common.copy_bundle(FIXTURE, work / "minimal")
        port = free_port()

        with Server(bundle, locale=locale, extra_args=["--mcp", f"--mcp-port={port}"]) as server:
            agent = Agent(port)

            listening = reached(server, "/godot/engine/agent", f"listening 127.0.0.1:{port}")
            report.check(listening, "the server says it is listening, and where")

            # 1. Handshake and tools.
            hello = agent.call("initialize", {"protocolVersion": "2025-06-18",
                                              "clientInfo": {"name": "blackbox", "version": "0"}})["result"]
            report.equal(hello["serverInfo"]["name"], "Go.dot", "the handshake names Go.dot")
            report.check("agent.undo" in hello.get("instructions", ""), "and tells the agent about its own undo")
            tools = [t["name"] for t in agent.call("tools/list")["result"]["tools"]]
            report.equal(sorted(tools), ["godot_check", "godot_commands", "godot_find", "godot_read", "godot_run"],
                         "five tools")

            # 1b. What the window lends a teacher (159.6): its map, the tester's guides, two recipes,
            #     and its warnings.
            pages = [r["uri"] for r in agent.call("resources/list")["result"]["resources"]]
            for uri in ("godot://guide/show", "godot://guide/window", "godot://guide/try-it-out",
                        "godot://guide/try-it-out-fr"):
                report.check(uri in pages, f"{uri} is offered")
            window = agent.call("resources/read", {"uri": "godot://guide/window"})["result"]["contents"][0]["text"]
            report.check("Audio interface" in window and "Show settings" in window,
                         "the window's map names its settings pages")
            guide = agent.call("resources/read", {"uri": "godot://guide/try-it-out"})["result"]["contents"][0]["text"]
            report.check(guide.startswith("# Go.dot") and "Sending feedback" in guide,
                         "the tester's guide is there, whole")
            recipes = [p["name"] for p in agent.call("prompts/list")["result"]["prompts"]]
            report.equal(sorted(recipes), ["check_my_show", "teach_me_godot"], "two recipes for a beginner")
            failed, checked = agent.tool("godot_check", {})
            report.check(not failed and isinstance(checked, dict) and "problems" in checked,
                         "godot_check answers with the window's warnings", str(checked)[:200])

            # 2. A list and a cue, answered with what they made.
            failed, made = agent.tool("godot_run", {"command": "list.create", "args": ["Agent's list"]})
            report.check(not failed and made.get("applied"), "list.create is applied", str(made))
            list_id = made["args"][1] if not failed else ""

            failed, made = agent.tool("godot_run", {"command": "cue.create",
                                                    "args": [list_id, 0, "memo", "Made by an agent"]})
            report.check(not failed and made.get("applied"), "cue.create is applied", str(made))
            cue_id = made["args"][4] if not failed else ""
            report.check(len(cue_id) == 8, "and answers with the cue's identifier", cue_id)

            named = reached(server, f"/godot/cue/{cue_id}/name", "Made by an agent")
            report.check(named, "the cue reads back with its name")

            failed, read = agent.tool("godot_read", {"address": f"/godot/cue/{cue_id}"})
            names = [n for n in (read.get("nodes", []) if isinstance(read, dict) else [])
                     if n["address"].endswith("/name")]
            report.check(not failed and names and names[0]["value"] == ["Made by an agent"],
                         "godot_read finds it too")

            # 3. The agent's steps, and the operator's history untouched.
            steps = reached(server, "/godot/document/agentSteps", "2:cue.create 1:list.create")
            report.check(steps, "both are the agent's steps, newest first")
            report.equal(first_sound.value_of(server, "/godot/document/canUndo"), False,
                         "the operator's undo history has nothing of them")

            # 4. The newer step taken back alone.
            failed, undone = agent.tool("godot_run", {"command": "agent.undo", "args": [2]})
            report.check(not failed and undone.get("applied"), "agent.undo 2 is applied", str(undone))
            failed, gone = agent.tool("godot_read", {"address": f"/godot/cue/{cue_id}"})
            report.check(failed, "the cue is gone")
            failed, still = agent.tool("godot_read", {"address": f"/godot/list/{list_id}", "depth": 0})
            report.check(not failed, "the list, the older step, stands")

            # 5. Running the show waits for the operator's switch.
            failed, refused = agent.tool("godot_run", {"command": "go"})
            report.check(failed and "run-shut" in str(refused), "GO is refused while the switch is shut",
                         str(refused))
            failed, refused = agent.tool("godot_run", {"command": "run.stopAll"})
            report.check(failed and "run-shut" in str(refused), "and so is Esc")

            # Nor by writing the value the refused command writes, nor by an
            # address spelled past the rules (audit 2026-12-26, namespace draft 198.1).
            failed, refused = agent.tool("godot_run", {"command": "node.set", "args": [f"/godot/list/{list_id}/standby", ""]})
            report.check(failed and "run-shut" in str(refused), "the standby is not moved by writing it", str(refused))
            failed, refused = agent.tool("godot_run", {"command": "node.set", "args": ["/godot/document/locked/", True]})
            report.check(failed and "bad-address" in str(refused), "the lock is not reached by a slash more", str(refused))
            failed, refused = agent.tool("godot_run", {"command": "node.set", "args": ["/godot/audio//bufferSize", 64]})
            report.check(failed and ("bad-address" in str(refused) or "not-for-agents" in str(refused)),
                         "nor this computer's audio", str(refused))

            operator(server, "agent.allowRun", [True])
            opened = reached(server, "/godot/engine/agentRun", True)
            report.check(opened, "the operator opens the switch")
            failed, stopped = agent.tool("godot_run", {"command": "run.stopAll"})
            report.check(not failed and stopped.get("applied"), "Esc from the agent is applied", str(stopped))

            # Locked, no change is an agent's, a value heard and not kept
            # among them, with the run switch open too (BXZ); running still is.
            operator(server, "node.set", ["/godot/document/locked", "true"])
            report.check(reached(server, "/godot/document/locked", True), "the operator locks the show")
            failed, refused = agent.tool("godot_run", {"command": "node.set", "args": [f"/godot/list/{list_id}/name", "x"]})
            report.check(failed and "The show is locked" in str(refused), "locked, an edit is refused before it is sent", str(refused))
            failed, stopped = agent.tool("godot_run", {"command": "run.stopAll"})
            report.check(not failed and stopped.get("applied"), "and Esc still goes", str(stopped))
            operator(server, "node.set", ["/godot/document/locked", "false"])
            report.check(reached(server, "/godot/document/locked", False), "the operator unlocks it")

            operator(server, "agent.allowRun", [False])
            reached(server, "/godot/engine/agentRun", False)
            failed, refused = agent.tool("godot_run", {"command": "run.stopAll"})
            report.check(failed and "run-shut" in str(refused), "shut again, Esc is refused again")

            # 6. Never the agent's.
            failed, refused = agent.tool("godot_run", {"command": "undo"})
            report.check(failed and "not-for-agents" in str(refused), "the operator's undo is refused")
            failed, refused = agent.tool("godot_run", {"command": "node.set", "args": ["/wfs/x", 1.0]})
            report.check(failed and "outside-show" in str(refused), "a device's value is refused")
            failed, refused = agent.tool("godot_run", {"command": "node.set",
                                                       "args": ["/godot/document/locked", True]})
            report.check(failed and "lock" in str(refused), "the lock is refused")
            failed, refused = agent.tool("godot_run", {"command": "agent.allowRun", "args": [True]})
            report.check(failed and "not-for-agents" in str(refused), "the run switch is not the agent's to open")

            # 7. A web page is not an agent.
            status, _ = agent.post({"jsonrpc": "2.0", "id": 99, "method": "tools/list"},
                                   {"Origin": "http://example.com"})
            report.check(status == 403, "a page's request is refused before it is read", f"HTTP {status}")

            # The switch to stop listening, from the operator.
            operator(server, "agent.allow", [False])
            report.check(reached(server, "/godot/engine/agent", "off"), "agent.allow false stops it")
    finally:
        shutil.rmtree(work, ignore_errors=True)

    return report.finish()


def main(argv: "list[str]") -> int:
    locale = None

    for argument in argv[1:]:
        if argument.startswith("--wfg-locale="):
            locale = argument.split("=", 1)[1]

    try:
        common.find_binary()
        return run(locale)
    except HarnessError as error:
        print(f"mcp: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))

/*
    This file is part of Go.dot — https://github.com/pob31/go.dot

    Copyright (C) 2026 Pierre-Olivier Boulant

    Go.dot is free software: you can redistribute it and/or modify it under the
    terms of the GNU General Public License as published by the Free Software
    Foundation, either version 3 of the License, or (at your option) any later
    version. Go.dot is distributed in the hope that it will be useful, but
    WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
    or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
    (LICENSE, at the repository root) for more details.

    SPDX-License-Identifier: GPL-3.0-or-later
*/

#pragma once

/*
    WHAT AN AGENT MAY ASK FOR (namespace draft §159: BNQ, BNT, BNV, BNX, BOC).

    Asked by the MCP server before it submits anything, so a command an agent
    may not give never reaches the queue, the log or a backup. One function,
    so the server, its tests and the tool list that says what each command is
    all read the same rules:

      * read and edit: yes;
      * run: only while the operator's switch is open - stops too (BNT);
      * operator, machine, engine, and a command no class names: never;
      * a command that acts on this machine alone (`pair::isMachineLocal`),
        whatever its class: never - a value set on the audio interface's row
        is the machine's (BNV);
      * a value written outside `/godot` - a mounted device's - never (BNV);
      * a value that runs the show - the standby, the list GO acts on, a DCA's
        or a run's trim, what is tonight's and not the show's - as a run
        command: only while the switch is open (BXP);
      * an address with a slash too many, never: the document reads through it,
        and these rules read the text;
      * `/godot/document/locked`, never (BOC): the lock is the operator's, and
        a show locked against edits must stay locked against an agent;
      * with the show locked, any change at all (BXZ) - what a hand may ride
        under the lock, an agent may not. Running the show is the switch's
        still.

    The refusal says why in a sentence a person can read when an agent repeats
    it, and carries a short code a program can match.
*/

#include <wfg/engine/command/Command.h>

#include <optional>
#include <string>
#include <vector>

namespace wfg
{
    struct AgentRefusal
    {
        std::string code;       // not-for-agents, run-shut, outside-show, bad-address, lock, locked
        std::string sentence;
    };

    /** Nothing when an agent may give `command` with `args` now, the show locked or not. */
    std::optional<AgentRefusal> agentRefusal (const Command& command,
                                              const std::vector<osc::Value>& args,
                                              bool runSwitchOpen, bool showLocked);
}

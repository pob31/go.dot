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
    WHAT KIND OF ACT A COMMAND IS, for an agent (namespace draft §159, BNX).

    Every named command is one of these, and the table in the .cpp names every
    one: `wfg commands` refuses to finish while a registered command has none,
    so a command added next year is given a class by whoever adds it, not by
    a default nobody chose.

      read      changes nothing in the show: what a copy keeps, a no-op.
      edit      changes the show - what someone decided (PRD §4.10). An agent
                may.
      run       starts, stops, holds or moves what is running, the standby
                included: GO, Esc, double Esc, Pause, a fire, a press, a seek, a
                recording pass. An agent may only while the operator's switch
                is open (BNQ, BNT, BNU) - stops too.
      operator  a person's own hand on their session: their undo and redo, a
                save, a revert, a live change kept or dropped, a key or a
                control learnt, a surface aimed. Never an agent's.
      machine   this computer: its audio interface, its plugin host, its
                files, programs and windows, its screens, the network, the
                pairing with a backup. Never an agent's (BNV: this show only).
      engine    what the engine, a device or a client's connection sends
                itself - a sound started, a reply heard, a run's wait over.
                Never anybody's.

    The words are the published ones (`describe commands` lists them), so
    they are spelled once, here.
*/

#include <optional>
#include <string_view>

namespace wfg
{
    enum class CommandClass
    {
        read,
        edit,
        run,
        operator_,
        machine,
        engine
    };

    /** The class the table gives a command, or nothing for one it does not name. */
    std::optional<CommandClass> commandClassOf (std::string_view command) noexcept;

    /** The word a class is published as: read, edit, run, operator, machine, engine. */
    std::string_view commandClassWord (CommandClass c) noexcept;

    /** Whether an agent may give a command of this class at all - read and
        edit always, run only with the operator's switch open. */
    inline bool agentMayEver (CommandClass c) noexcept
    {
        return c == CommandClass::read || c == CommandClass::edit || c == CommandClass::run;
    }
}

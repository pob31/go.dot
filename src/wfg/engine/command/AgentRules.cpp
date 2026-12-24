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

#include <wfg/engine/command/AgentRules.h>
#include <wfg/engine/command/CommandClass.h>
#include <wfg/engine/document/Schema.h>
#include <wfg/engine/pair/MachineLocal.h>

namespace wfg
{
    namespace
    {
        /*  The addresses a value-writing command writes: the first argument
            of `node.set`, every other one of `node.setMany`. */
        std::vector<std::string> addressesWritten (const std::string& name,
                                                   const std::vector<osc::Value>& args)
        {
            std::vector<std::string> out;

            if (name == "node.set" && ! args.empty() && args[0].isString())
                out.push_back (args[0].getString());

            if (name == "node.setMany")
                for (std::size_t at = 0; at < args.size(); at += 2)
                    out.push_back (args[at].isString() ? args[at].getString() : std::string {});

            return out;
        }

        bool underShow (const std::string& address)
        {
            static constexpr std::string_view root = "/godot/";
            return address.compare (0, root.size(), root) == 0;
        }
    }

    std::optional<AgentRefusal> agentRefusal (const Command& command,
                                              const std::vector<osc::Value>& args,
                                              bool runSwitchOpen)
    {
        const auto kind = commandClassOf (command.name);

        if (! kind.has_value())
            return AgentRefusal { "not-for-agents",
                                  command.name + " has no class for agents, so an agent may not give it." };

        switch (*kind)
        {
            case CommandClass::read:
            case CommandClass::edit:
                break;

            case CommandClass::run:
                if (! runSwitchOpen)
                    return AgentRefusal { "run-shut",
                                          command.name + " runs the show - it starts, stops or moves what is"
                                          " running, or the standby - and the operator has not allowed an agent"
                                          " to run the show. Ask them to open the switch in Go.dot's settings." };
                break;

            case CommandClass::operator_:
                return AgentRefusal { "not-for-agents",
                                      command.name + " is the operator's own - their undo, a save, a revert, a"
                                      " control learnt - and never an agent's. For your own changes use"
                                      " agent.undo." };

            case CommandClass::machine:
                return AgentRefusal { "not-for-agents",
                                      command.name + " acts on this computer - its audio interface, plugins,"
                                      " files, programs, screens, network or pairing - and an agent may only"
                                      " act on the show." };

            case CommandClass::engine:
                return AgentRefusal { "not-for-agents",
                                      command.name + " is sent by Go.dot itself or by a device, never by anyone"
                                      " else." };
        }

        const std::string machinesRow = "That value belongs to this computer, not to the show, and an agent may only"
                                        " change the show.";

        if (pair::isMachineLocal (command, args))
            return AgentRefusal { "not-for-agents", machinesRow };

        for (const auto& address : addressesWritten (command.name, args))
        {
            /*  ANY ONE OF THEM (audit 2026-12-24). `isMachineLocal` above is
                the backup link's question - is this whole record this
                machine's, and so not the other's to follow - and a
                `node.setMany` that names one show row beside the machine's
                answers it no: asked alone, it let an agent choose the audio
                interface by putting a cue's name in front of it. */
            if (doc::Schema::isMachineAddress (address))
                return AgentRefusal { "not-for-agents", machinesRow };

            if (! underShow (address))
                return AgentRefusal { "outside-show",
                                      address + " is not the show's: an agent may read a device's values but"
                                      " never write them." };

            if (address == "/godot/document/locked")
                return AgentRefusal { "lock",
                                      "The show's lock is the operator's: an agent may not lock or unlock it." };
        }

        return std::nullopt;
    }
}

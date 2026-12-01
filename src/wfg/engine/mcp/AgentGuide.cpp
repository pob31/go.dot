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

#include <wfg/engine/mcp/AgentGuide.h>

namespace wfg::mcp
{
    std::string welcomeText()
    {
        return
            "You are connected to Go.dot, show-control software for theatre and live events: it plays cues"
            " - sounds, video, OSC and MIDI messages, groups of them - one GO at a time, in front of an"
            " audience.\n\n"
            "Four tools. godot_read reads the parameter tree (start at /godot, depth 1). godot_find finds a"
            " cue or a node by a word. godot_commands lists what you can do and whether you may now."
            " godot_run gives one command and tells you what happened.\n\n"
            "You may read everything and edit the show: make, name, move and delete cues, set their values."
            " You may run the show - GO, stops, the standby - only while the operator has opened the switch"
            " for it in Go.dot; otherwise those commands are refused, stops included. Your edits are kept on a"
            " history of your own: /godot/document/agentSteps lists them, and agent.undo with a step's number"
            " takes one back unless somebody has changed the same thing since. You never save, revert or undo"
            " the operator's work, never touch this computer's settings, and never write to a device.\n\n"
            "A person may be running a performance while you work. Change only what you were asked to, say"
            " what you changed, and when a command is refused, read the reason before trying anything else."
            " godot://guide/show explains how a show is put together.";
    }

    const std::vector<GuidePage>& guidePages()
    {
        static const std::vector<GuidePage> pages {
            {
                "godot://guide/show",
                "How a Go.dot show is put together",
                "Cue lists, cues and groups, the standby and GO, outputs, routes and sends, fades, and the"
                " rules Go.dot keeps. Read before making or changing cues.",

                "# How a Go.dot show is put together\n\n"
                "## Objects and addresses\n\n"
                "Everything in the show has an identifier of eight letters and digits, drawn by Go.dot when it"
                " is made (`cue.create` answers with it). Its settings are values in the tree under its kind:"
                " `/godot/list/<id>/...`, `/godot/cue/<id>/...`, `/godot/bus/<id>/...`. Read a cue with"
                " `godot_read` at its address to see every value it has and what each is for; change one with"
                " `node.set <address> <value>`, or several at once - all or none, one step - with"
                " `node.setMany <address> <value> <address> <value> ...`.\n\n"
                "## Cue lists and cues\n\n"
                "A show has one or more cue lists (`list.create <name>`). A list holds cues in order. Each cue"
                " has a kind - `media` (a sound), `video` (a movie), `mic` (a live input), `memo`, `osc`, `midi`,"
                " `fade` (moves values of other cues), `start` (fires another cue), `transport`, `timecode`,"
                " `process` (a Pure Data patch), `script`, or `group` - a number people call it by, and a name."
                " `cue.create <parent> <position> <kind> <name>` makes one inside a list or a group at a member"
                " position (0 is first) and answers with its identifier. `object.move` and `object.delete` move"
                " and delete; `document.copy` and `document.paste` copy.\n\n"
                "A group holds cues of its own and decides how they run - one after another, all at once, a"
                " timeline. It may also have a header and a footer (cues run before its members and when it"
                " ends) and a list may have a persistent section (cues that should always be running). Groups"
                " organise time, order and lifetime; the cues inside own their outputs and levels. Nothing is"
                " inherited downwards: to give ten cues the same setting, set it on each.\n\n"
                "## The standby and GO\n\n"
                "Each list has a standby: the cue the next GO fires. GO fires it and moves the standby on."
                " Running the show - GO, stops, moving the standby, firing a cue - is only yours while the"
                " operator's switch is open. Esc (`run.stopAll`) stops everything gracefully: what sounds fades to"
                " silence over a moment and every group's footer runs. Double Esc (`run.killAll`) drops"
                " everything at once and runs no footer.\n\n"
                "## Outputs, routes and sends\n\n"
                "The show's outputs are buses: direct outs, where one cue's channels land, and mix channels many"
                " cues send into, then a raw set of outputs reached through a matrix. A sound cue reaches a"
                " direct out by a route (`route.create`) and a mix channel by a send (`send.create`), each with"
                " its own level.\n\n"
                "## Fades\n\n"
                "A fade cue moves values of other cues over a time - a level, a send, an EQ number - along a"
                " shape. Its targets and their destination values are values of the fade cue.\n\n"
                "## Rules Go.dot keeps\n\n"
                "- GO never waits. Nothing you do may hold up a show that is running.\n"
                "- The show holds what someone decided, never what the machine happened to be doing.\n"
                "- Every action is a named command; `godot_commands` lists them.\n"
                "- Colour never carries meaning alone; a name or a word always does.\n"
                "- When the show is locked (`/godot/document/locked`), edits are refused. The lock is the"
                " operator's; never ask to lift it, tell them.\n"
            },
        };

        return pages;
    }
}

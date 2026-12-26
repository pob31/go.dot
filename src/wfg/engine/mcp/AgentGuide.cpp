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
            "Five tools. godot_read reads the parameter tree (start at /godot, depth 1). godot_find finds a"
            " cue or a node by a word. godot_commands lists what you can do and whether you may now."
            " godot_run gives one command and tells you what happened. godot_check says what the show lacks"
            " - a missing file, no audio interface - and where in the window it is put right.\n\n"
            "You may read everything and edit the show: make, name, move and delete cues, set their values."
            " You may run the show - GO, stops, the standby - only while the operator has opened the switch"
            " for it in Go.dot; otherwise those commands are refused, stops included. Your edits are kept on a"
            " history of your own: /godot/document/agentSteps lists them, and agent.undo with a step's number"
            " takes one back unless somebody has changed the same thing since. You never save, revert or undo"
            " the operator's work, never touch this computer's settings, and never write to a device.\n\n"
            "A person may be running a performance while you work. Change only what you were asked to, say"
            " what you changed, and when a command is refused, read the reason before trying anything else.\n\n"
            "The person you are helping may be new to Go.dot. When they ask how to do something, tell them"
            " where it is on their screen - a menu and its item, a page of Show settings, a panel of the"
            " inspector, a key - not only the command: godot://guide/window maps the window, and"
            " godot://guide/try-it-out is the guide written for people trying Go.dot (a French one beside"
            " it). godot://guide/show explains how a show is put together.";
    }

    const std::vector<GuidePrompt>& guidePrompts()
    {
        static const std::vector<GuidePrompt> prompts {
            {
                "teach_me_godot",
                "Teach me Go.dot: a guided first show, one step at a time, showing where everything is on screen.",

                "Teach the person you are talking to how to use Go.dot, as a patient teacher would for somebody"
                " who has never used show-control software.\n\n"
                "First read godot://guide/window and godot://guide/show, and godot://guide/try-it-out for the"
                " order a first show is made in. Call godot_check, and read /godot at depth 1 to see what this"
                " show already has.\n\n"
                "Then ask them what they want to make - a play with a few sound cues, a concert, an"
                " installation - and walk them through it one step at a time: the audio interface, the outputs,"
                " the first sounds, naming and shaping a cue, the standby and GO, saving. For each step say"
                " where it is on their screen in the window's own words - the menu and its item, the page of"
                " Show settings, the panel of the inspector, the key - and what they will see when it has"
                " worked. Explain a word the first time you use it (cue, standby, output, send, fade). Wait for"
                " them to say they have done a step before the next.\n\n"
                "Let them do it with their own hands unless they ask you to do it. When you do change the show"
                " for them, say exactly what you changed, and that they can take it back in Show settings, AI"
                " Agent. Never run the show (GO, Esc) unless they ask and have opened that switch. Use"
                " godot_check along the way, and when something is missing explain it plainly and where it is"
                " put right."
            },
            {
                "check_my_show",
                "Check my show: what is missing or likely to go wrong, in plain words, and where each is put right.",

                "Check the show for the person you are talking to, before a rehearsal or a performance.\n\n"
                "Call godot_check first: each thing it lists is something the show lacks, with where in the"
                " window it is put right. Then read the show - its lists and cues (/godot/list, /godot/cue), its"
                " outputs (/godot/bus), whether it is locked (/godot/document/locked) and saved"
                " (/godot/document/dirty) - and look for what a stage manager would want to know: a sound cue"
                " that reaches no output, a cue with no name or number, a list with no standby, the show not"
                " saved.\n\n"
                "Report in plain words, the most serious first, each with the cue's number and name and where"
                " on screen to put it right (godot://guide/window says where things are). Do not change"
                " anything unless they ask you to; if they do, say what you changed and that it can be taken"
                " back in Show settings, AI Agent."
            },
        };

        return prompts;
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
                " `process` (a Pure Data patch), `script`, `radio` (watches a wireless mic), or `group` - a"
                " number people call it by, and a name."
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
                " its own level. `bus.delete <bus>` takes an output away with every route and send that named"
                " it, and `input.delete <input>` a named input; both repack the ones after.\n\n"
                "## Radio mics\n\n"
                "A wireless mic's receiver - Shure, Sennheiser - is a device made from its preset, with Rx on. A"
                " `radio` cue names one of its mics (`device`, the device's identifier, and `channel`: the channel"
                " from 1, or a Spectera pack's id); its GO watches that mic until it is stopped, and writes nothing"
                " to the receiver. In the persistent section it is watched all show and Esc leaves it watching;"
                " `watch.stop <cue>` stops watching a mic. What each receiver says is at"
                " `/godot/watch/<device>/channel/<channel>/` - `batteryPercent`, `batteryMinutes`, `batteryBars`,"
                " `pack` (on or off), `rf` (dBm per antenna), `audio`, `packMute` (the performer's switch), `rxMute`"
                " (the receiver's output) and `rxMuteAddress`, where that mute lives on the device - yours to read, never to"
                " write: ask the operator to press UNMUTE Rx in the Radio mics panel - `interference`; a value never said"
                " is absent, never 0; the device's `heardTick` and its thresholds beside them. A watched mic is OK,"
                " LOW (battery under 50 % and under two hours, the best antenna under -75 dBm, interference, or muted)"
                " or gone: NO PACK, or NO RX when the receiver is out of reach or quiet for five seconds."
                " `godot_check` lists every watched mic that is not OK.\n\n"
                "## Fades\n\n"
                "A fade cue moves values of other cues over a time - a level, a send, an EQ number - along a"
                " shape. Its targets and their destination values are values of the fade cue.\n\n"
                "## Rules Go.dot keeps\n\n"
                "- GO never waits. Nothing you do may hold up a show that is running.\n"
                "- The show holds what someone decided, never what the machine happened to be doing.\n"
                "- Every action is a named command; `godot_commands` lists them.\n"
                "- Colour never carries meaning alone; a name or a word always does.\n"
                "- When the show is locked (`/godot/document/locked`), you may change nothing: not what is"
                " saved, nor a level, an EQ, a send or a plugin's value for tonight. The lock is the"
                " operator's; never ask to lift it, tell them what you would change.\n"
            },
        };

        return pages;
    }
}

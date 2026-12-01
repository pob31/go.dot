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
    THE PAGES OF SHOW SETTINGS, BY NAME (namespace draft §39.14, §64): what a
    problem names when it says where it is put right, and what the window shows
    when it is asked for one. The window's own table (`pageWords`, in
    ShowSettingsWindow.cpp) puts them in sections and in order; the names live
    here so that the model - std only - can say which page fixes what, and a
    page renamed in one place is renamed in both.
*/

#include <wfg/client/model/Agent.h>
#include <wfg/client/model/Pair.h>
#include <wfg/client/model/Timecode.h>

namespace wfg::client::model::settingsPages
{
    /*  NOT A PAGE: where a problem of the computer itself is said to belong
        (namespace draft §108) - Low Power Mode, a Mac slowed for heat - which
        no page of Show settings puts right. The main window's warning opens
        the system's own settings instead. */
    inline constexpr const char* thisComputer = "This computer";

    //  Show.
    inline constexpr const char* playback = "Playback";
    inline constexpr const char* templates = "Templates";
    inline constexpr const char* redundancy = pairWords::tab;               // AGP

    //  Audio. "Audio interface" is the author's (2026-10-15).
    inline constexpr const char* audioInterface = "Audio interface";
    inline constexpr const char* outputs = "Outputs";
    inline constexpr const char* outputPatch = "Output patch";
    inline constexpr const char* inputs = "Inputs";
    inline constexpr const char* inputPatch = "Input patch";
    inline constexpr const char* rack = "Rack";
    inline constexpr const char* plugins = "Plugins";

    //  Video: one page.
    inline constexpr const char* video = "Video";

    //  Controllers.
    inline constexpr const char* network = "Network";
    inline constexpr const char* midi = "MIDI";
    inline constexpr const char* surfaces = "Surfaces";
    inline constexpr const char* bindings = "Bindings";                     // §74
    inline constexpr const char* timecode = timecodeWords::tab;
    inline constexpr const char* serial = "Serial";
    inline constexpr const char* agent = agentWords::tab;                   // §159

    inline constexpr const char* gettingStarted = "Getting started";

    /*  THE WINDOW'S PAGES, IN SECTIONS AND IN ORDER (author, 2026-10-15:
        "It's a bit crowded in the tabs ... we should have a few sections
        Show, Audio, Video, Network, Controllers, Getting started" - Network
        then put among the controllers - and the sections in a list down
        the left rather than as a second strip of tabs).

        The one place the order lives: the pages are added from it, the
        list down the left draws it, and Getting started walks it, so the
        three cannot come apart when a page moves. A section of one page -
        Video, Getting started - is that page, under the section's name.
        `what` is the page's sentence on Getting started (author,
        2026-09-30: "And what each tab is for").

        AND AN AGENT READS THEM TOO (namespace draft §159.6): the window's map
        an agent teaches from is made from this table, so the two cannot say
        different things about where a setting is. */
    struct PageWords
    {
        const char* section;
        const char* name;
        const char* what;
    };

    inline constexpr PageWords pageTable[] {
        /*  THE SHOW ITSELF: how GO and Esc behave, what a new cue can be
            born with, and the other computer playing it - which is this
            computer's setting rather than the show's, and says so (AGP). */
        { "Show",        playback,    "How GO, Doh! and Esc behave: the least time between two GOs, how"
                                            " long after a GO it can be taken back, and how long the panic fade"
                                            " takes." },
        { "Show",        templates,   "Cue templates: a cue's settings kept under a name, for new cues to be"
                                            " born with from the Add lists." },
        { "Show",        redundancy,
                                            "Two computers playing one show, a main and a backup that takes over if the"
                                            " main stops: which one this is, where the other is, and how the two are"
                                            " doing. This computer's, not the show's. Nothing to do for one computer." },

        /*  THE SOUND. Each side of the interface whole, the outputs first:
            what the show's outputs are and then where they land on the
            hardware, then the same two for the inputs (author, 2026-09-30:
            "keep the output and output patch first and the input and input
            patch second, but in a similar order"); then the rack's channels
            and the plugins they and a cue's FX are made of. */
        { "Audio",       audioInterface,    "The interface the show plays through, its sample rate and buffer size."
                                            " Choose it first: GO turns yellow once the audio is running." },
        { "Audio",       outputs,     "The show's own outputs - mono or stereo, direct or mixes - which cues"
                                            " are routed to by name, never by hardware channel." },
        { "Audio",       outputPatch, "Where each output lands on the interface's physical outputs: a new venue"
                                            " is a new patch, and no cue changes." },
        { "Audio",       inputs,      "Named inputs for mic cues and live sampling - Voix solo, Keys - mono or"
                                            " stereo. Nothing to do for a show that only plays files." },
        { "Audio",       inputPatch,  "Which physical inputs feed each named input." },
        { "Audio",       rack,        "Rack channels: chains of plugins that mic cues play through, and the"
                                            " ones that sample." },
        { "Audio",       plugins,     "Scanning this machine for plugins, and the set a cue's FX can switch in." },

        //  THE PICTURES (Phase 8a, decision VB): one page for the canvases and the outputs.
        { "Video",       video,       "Canvases - the pictures video cues are laid onto - and the outputs that"
                                            " show them on this machine's displays. Nothing to do for a show with"
                                            " no picture." },

        /*  WHAT THE SHOW TALKS TO AND HEARS FROM: devices over the network,
            MIDI ports, the surfaces reached through those ports, timecode
            going out and coming in, and serial ports. */
        { "Controllers", network,     "The devices the show talks to over OSC - a desk, a processor, a video"
                                            " server - and where their addresses begin." },
        { "Controllers", midi,        "The MIDI ports cues send to and triggers listen on." },
        { "Controllers", surfaces,    "Control surfaces and what their faders, pads and dials do, and the DCAs"
                                            " that trim groups of cues." },
        { "Controllers", timecode,
                                            "The timecode the show sends a desk or a server: its frame rate, the MIDI"
                                            " port MTC leaves on and the output LTC plays on - and the timecode its"
                                            " time groups follow: where LTC and MTC come in and how their members"
                                            " keep up. Nothing to do for a show that sends and follows none." },
        { "Controllers", serial,      "Serial ports - an Arduino on USB - whose lines a process cue's patch hears"
                                            " and sends." },
        { "Controllers", bindings,    "A MIDI control or an OSC address wired to a number in the show - a cue's"
                                            " level, a send, a device's parameter - for the whole show or while a cue"
                                            " runs, learned by moving it." },
        { "Controllers", agent,       "An agent program on this computer - Claude, ChatGPT, an editor's"
                                            " assistant - reading and editing the show, and running it only when you"
                                            " let it. What it did, each step taken back on its own." },

        /*  AND LAST, what to do first (author, 2026-09-30): where somebody
            looks who does not know which page they want. */
        { gettingStarted, gettingStarted, nullptr },
    };
}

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
    AN ABLETON LIVE IMPORT, AS THE WINDOW ASKS FOR ONE, in plain values
    (namespace draft §29).

    The window's File > Import Ableton Live set... reads a set's scenes to
    offer them as a list with a tick box each (QS), then hands back the sets,
    the scenes ticked and where the show goes, and is told what was written.
    STD ONLY, as Console.h is, so the client holds these without naming the
    importer's types (scripts/check-client-boundary.py). The work is
    import/AlsImport.h's.
*/

#include <functional>
#include <string>
#include <vector>

namespace wfg
{
    /*  ONE SCENE AS THE LIST OFFERS IT: its number as Live shows it, its name,
        the first line of its annotation, and whether it is ticked to start -
        named and doing something. */
    struct ImportScene
    {
        int index = 0;
        std::string name;
        std::string firstLine;
        bool doesSomething = false;
        bool ticked = false;
    };

    struct ImportScenes
    {
        std::string error;                  ///< why the set could not be read; empty when it was
        std::string creator;                ///< "Ableton Live 11.2.6"
        std::vector<ImportScene> scenes;

        /*  THE WINDOW'S WORDS for an import that is not a Live set's - a QLab
            workspace's cue lists (namespace draft §46.3) - its title and the
            sentence at its top; empty, the Live set's. */
        std::string title;
        std::string intro;
    };

    /*  ONE OUTPUT OR PAIR A QLAB IMPORT WOULD MAKE (namespace draft §157): QLab's
        outputs it takes, what it is made as, as it will be named, and why -
        what its name said, or its place - offered to be confirmed, or changed,
        before the import. */
    struct ImportOutput
    {
        std::string patch;                  ///< QLab's audio patch
        std::vector<int> outputs;           ///< from one: one, or a pair left then right
        bool mix = true;                    ///< a mix; false a direct out
        std::string name;
        std::string why;
        bool doubt = false;                 ///< a guess its name leaves open
    };

    struct ImportRequest
    {
        std::vector<std::string> sets;      ///< one set is a show; several are a tour (QF)
        std::string templateSet;            ///< with several: the template, empty for the newest
        std::vector<int> scenes;            ///< ticked, by index in the template's set
        std::string into;                   ///< the show folder to make

        /*  FOLDERS TO LOOK IN for a file not where the workspace says (namespace
            draft §100, AXX), in the order somebody picked them. */
        std::vector<std::string> searchFolders;

        /*  QLAB: ITS OUTPUTS AS STEREO PAIRS (namespace draft §113, BCF) - on
            unless the rig's outputs are single speakers (`--no-pairs`). */
        bool pairOutputs = true;

        /*  QLAB: WHAT THE OUTPUTS ARE, as somebody confirmed them in the
            window (namespace draft §157); empty, the names and places decide. */
        std::vector<ImportOutput> outputs;
    };

    struct ImportOutputs
    {
        std::vector<ImportOutput> outputs;
        std::string error;                  ///< why the workspace could not be read
    };

    /*  THE FILES A WORKSPACE PLAYS, LOOKED FOR (namespace draft §100, AXX): how
        many it names, and those not found - where it says, or in any folder
        given - each as the report would name it. */
    struct ImportFiles
    {
        int total = 0;
        std::vector<std::string> missing;
        std::string error;                  ///< why the workspace could not be read
    };

    struct ImportResult
    {
        bool ok = false;
        std::string said;                   ///< a sentence for the foot
        std::string show;                   ///< the folder written, to open
        std::string report;                 ///< the report beside it, to open
        int performances = 0;
    };
}

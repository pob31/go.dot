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
    WHAT THE WINDOW LENDS AN AGENT, MADE (namespace draft §159.6, A and B):

      * godot://guide/window - the window's map: its parts, the menus, the
        keys, and every page of Show settings with the sentence Getting started
        gives it, read from the same table the window draws (SettingsPages.h);
      * godot://guide/try-it-out and godot://guide/try-it-out-fr - the
        tester's guides, built into the program (cmake/WfgEmbedText.cmake);
      * the warnings: what the show lacks tonight, as the main window's
        warnings line says it, each with where it is put right.

    std only, as everything in model/ is; handed to the console by
    `client::agentKnowledge()`.
*/

#include <wfg/engine/mcp/AgentKnowledge.h>

#include <string>
#include <vector>

namespace wfg::client::model
{
    /** The window's map, as an agent reads it. */
    std::string windowMap();

    /** The map, the tester's guides, as pages. */
    std::vector<GuidePage> agentPages();

    /** What the show lacks tonight, as the window warns of it. */
    std::vector<ShowProblem> agentProblems (const tree::TreeSnapshot& snapshot);
}

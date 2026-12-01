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
    WHAT AN AGENT IS TOLD (namespace draft §159, MCP.7): the welcome text an
    MCP client hands its model on connecting, and the pages under `godot://`
    it can read when that is not enough. The tree and the commands already say
    WHAT everything is, row by row; these say how a show is made of them, and
    what the agent must not do. One source, so a skill written for an agent
    can quote the same words.
*/

#include <wfg/engine/mcp/AgentKnowledge.h>

#include <string>
#include <vector>

namespace wfg::mcp
{
    std::string welcomeText();

    /** The engine's own pages; the window's are added beside them (AgentKnowledge). */
    const std::vector<GuidePage>& guidePages();

    /*  RECIPES AN AGENT PROGRAM OFFERS ITS USER (namespace draft §159.6, C):
        "Teach me Go.dot", "Check my show". Each a name, a line saying what it
        is, and the instructions the agent is given when the user picks it. */
    struct GuidePrompt
    {
        std::string name;
        std::string description;
        std::string body;
    };

    const std::vector<GuidePrompt>& guidePrompts();
}

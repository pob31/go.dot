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
    WHAT THE WINDOW KNOWS, LENT TO AN AGENT (namespace draft §159.6, the
    author's "You can add A to C", 2026-12-01): so an agent can teach somebody
    new to Go.dot where things are, and say what the show lacks and where it is
    put right.

    The engine knows the show; only the window knows its own menus, pages and
    keys, and which warnings it would show. The engine cannot link the window
    (the arrow points the other way), so - as the window itself is handed over
    by main() as a factory - this is handed over beside it: pages of text, and
    a function that reads the warnings off a snapshot. A console with no
    window passes nothing, and its agent has the engine's own guide alone.

    Vendor-free, as Console.h is: main() includes the header that names it.
*/

#include <wfg/engine/tree/TreeSnapshot.h>

#include <functional>
#include <string>
#include <vector>

namespace wfg
{
    /** A page an agent can read, at `godot://...`. */
    struct GuidePage
    {
        std::string uri;
        std::string name;
        std::string description;
        std::string body;
    };

    /*  ONE THING THE SHOW LACKS, as the window's warnings say it: where it is
        put right (a page of Show settings, or a menu), a word, the sentence,
        and the cues it is about, by identifier. */
    struct ShowProblem
    {
        std::string where;
        std::string word;
        std::string sentence;
        std::vector<std::string> cues;
    };

    struct AgentKnowledge
    {
        std::vector<GuidePage> pages;
        std::function<std::vector<ShowProblem> (const tree::TreeSnapshot&)> problems;
    };
}

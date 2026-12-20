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
    AN AUX THAT WOULD HEAR ITSELF (namespace draft §176; the author,
    2026-12-20: "When on a aux channel's send levels we should make itself a
    little more obvious. Maybe grey out the fader or eventually prevent the
    user from creating a feedback loop. I might have said otherwise before,
    relying on the user, but from a user's face they were a bit bothered by the
    idea." - AVW reversed: a send that closes a loop is refused, greyed and
    said in words; one a show already has keeps sounding, marked, and may be
    lowered, switched off or deleted but never raised).

    A LOOP IS A PATH BACK. A send from aux `from` into aux `to` closes one
    when `to` is `from`, or when `to` already reaches `from` by the sends
    between auxes - directly, or through any number of others. A send from a
    cue is never in one: a cue is a source, nothing sends into it.

    One judge for the document, which refuses, and for the window, which
    greys - so the strip that is greyed is exactly the send that is refused.
    No JUCE: identifiers in, an answer out.
*/

#include <string>
#include <string_view>
#include <vector>

namespace wfg::cue
{
    /** One send between auxes: aux `from` feeds aux `to`. */
    struct AuxEdge
    {
        std::string from;
        std::string to;
    };

    /*  WHETHER `from` SENDING INTO `to` CLOSES A LOOP, by `edges`. Asked of a
        send that exists as much as of one that would be made: the walk from
        `to` stops the moment it reaches `from`, so the send's own edge is never
        the reason. */
    inline bool closesAuxLoop (const std::vector<AuxEdge>& edges, std::string_view from, std::string_view to)
    {
        if (from.empty() || to.empty())
            return false;

        if (from == to)
            return true;

        std::vector<std::string_view> seen { to };
        std::vector<std::string_view> next { to };

        while (! next.empty())
        {
            const auto here = next.back();
            next.pop_back();

            for (const auto& edge : edges)
            {
                if (edge.from != here)
                    continue;

                if (edge.to == from)
                    return true;

                auto known = false;

                for (const auto& already : seen)
                    known = known || already == edge.to;

                if (! known)
                {
                    seen.push_back (edge.to);
                    next.push_back (edge.to);
                }
            }
        }

        return false;
    }
}

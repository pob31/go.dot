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

#include <wfg/engine/surface/DeckLayout.h>

#include <algorithm>

namespace wfg::surface
{
    bool hasDials (const DeckSpec& spec) noexcept
    {
        return spec.dials > 0;
    }

    std::vector<DeckRole> deckShowKeys (const DeckSpec& spec)
    {
        if (hasDials (spec))
            return {};

        if (spec.model == DeckModel::pedal)
            return { DeckRole::esc, DeckRole::go, DeckRole::doh };      // GO under the middle foot

        /*  PAUSE / PLAY ON THE DECKS WITH ROOM FOR IT (PRD §3.34; the
            author's pick, 2026-10-25: fifteen keys and more), before Doh!: the
            eight-key deck, the pedal and the Stream Deck+ keep their keys. */
        if (spec.keys >= 15)
            return { DeckRole::standbyUp, DeckRole::standbyDown, DeckRole::pause, DeckRole::doh, DeckRole::esc,
                     DeckRole::go };

        if (spec.keys >= 8)
            return { DeckRole::doh, DeckRole::esc, DeckRole::go };

        return { DeckRole::esc, DeckRole::go };
    }

    DeckLayout deckLayoutFor (const DeckSpec& spec, bool showKeys, int pads, int page,
                              const std::vector<int>& learntKeys)
    {
        DeckLayout out;
        out.keys.assign (static_cast<std::size_t> (std::max (0, spec.keys)), DeckKey {});

        const auto shown = showKeys ? deckShowKeys (spec) : std::vector<DeckRole> {};
        const auto showCount = static_cast<int> (shown.size());
        const auto freeKeys = std::max (0, spec.keys - showCount);

        //  The Pedal's keys are the show's alone when they are on.
        for (int at = 0; at < showCount; ++at)
            out.keys[static_cast<std::size_t> (freeKeys + at)].role = shown[static_cast<std::size_t> (at)];

        /*  A LEARNT KEY KEEPS ITS CUE ON EVERY PAGE (namespace draft §104,
            AZC), and the cart flows around it: what is left of the free keys,
            in order, is the cart's. One under a show key is the show key's. */
        std::vector<int> openKeys;

        for (int at = 0; at < freeKeys; ++at)
        {
            if (std::find (learntKeys.begin(), learntKeys.end(), at) != learntKeys.end())
            {
                out.keys[static_cast<std::size_t> (at)].role = DeckRole::learnt;
                out.keys[static_cast<std::size_t> (at)].pad = at;
            }
            else
                openKeys.push_back (at);
        }

        pads = std::max (0, pads);
        const auto room = static_cast<int> (openKeys.size());

        /*  ONE PAGE when the cart fits; otherwise every page gives its last
            open key to turning it - but the Neo, whose touch keys turn it. */
        const auto turnsByTouch = spec.touchKeys >= 2;
        const auto fits = pads <= room;

        /*  ONE OPEN KEY IS A PAD, never the page key (audit 2026-12-02): it
            was given pad 0 and then taken for turning the page, so no cue of
            the cart could be pressed. The first pad, on a page of its own. */
        const auto pageKey = ! fits && ! turnsByTouch && room > 1;
        const auto perPage = room == 0 ? 0 : pageKey ? room - 1 : room;

        out.pages = perPage > 0 && (fits || turnsByTouch || pageKey) ? std::max (1, (pads + perPage - 1) / perPage) : 1;
        out.page = ((page % out.pages) + out.pages) % out.pages;

        const auto first = out.page * perPage;

        for (int at = 0; at < perPage && first + at < pads; ++at)
        {
            auto& key = out.keys[static_cast<std::size_t> (openKeys[static_cast<std::size_t> (at)])];
            key.role = DeckRole::pad;
            key.pad = first + at;
        }

        if (pageKey)
            out.keys[static_cast<std::size_t> (openKeys.back())].role = DeckRole::cartPage;

        return out;
    }

    DeckLayout plusLayout (bool showKeys)
    {
        DeckLayout out;
        out.keys = { { DeckRole::pageSend }, { DeckRole::pageEq }, { DeckRole::pageFx }, { DeckRole::pageLoop },
                     { DeckRole::aimPrevious }, { DeckRole::aimNext },
                     { showKeys ? DeckRole::esc : DeckRole::controlsPrevious },
                     { showKeys ? DeckRole::go : DeckRole::controlsNext } };
        return out;
    }
}

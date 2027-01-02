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

#include <wfg/engine/command/EventQueue.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace wfg
{
    namespace
    {
        /*  Drops the oldest entry when the queue is at capacity. Oldest rather
            than newest: in a control stream the newest value is the one that
            matters, and an operator whose GO is the newest thing in a flooded
            queue must not be the one who loses it. */
        /*  WHAT A FLOOD NEVER PUSHES OUT (audit 2026-12-24, A5; namespace draft
            §184). "Oldest first" was reasoned for a GO pressed AFTER the
            flood, which it keeps. A GO, an Esc or a Doh! already waiting when
            the flood arrived was the oldest thing in the queue, and went
            first: with one sender flooding, three or four of sixty fired cues
            never arrived, and nothing said so. So the stops, GO and Doh! are
            never the entry let go of, and neither is anything the engine told
            itself - a run that ended, a sound that armed - which no sender
            will say again. Everything else is a value, and the newest value
            is the one that matters. */
        bool isKept (const Entry& entry)
        {
            const auto* event = std::get_if<Event> (&entry);

            if (event == nullptr)
                return false;

            /*  AND A CUE'S OWN KEY, which is a GO from that cue (proofread 2026-12-28,
                01-cues 15): `trigger.fire` from the window and a deck, `go.from` from
                a binding - only that one was kept (audit 2027-01-02, C45). Its being
                let go, which stops a clip held by it; a cue fired by name; and the
                running pane's own stops. */
            constexpr std::array<std::string_view, 13> presses {
                "go", "go.from", "go.doh", "trigger.fire", "trigger.release", "cue.fire", "cue.press",
                "run.stopAll", "run.killAll", "run.stop", "run.kill", "run.pauseAll", "run.playAll" };

            return event->origin == origin::engine
                     || std::find (presses.begin(), presses.end(), event->command) != presses.end();
        }

        template <typename T>
        bool pushBounded (std::vector<Entry>& pending, std::size_t capacity,
                          std::uint64_t& dropped, T&& item)
        {
            bool madeRoom = false;

            if (pending.size() >= capacity)
            {
                /*  The oldest that may go. With none - a queue of nothing but
                    presses and the engine's own facts - it grows by this one:
                    people and the engine fill a queue at the pace of people
                    and of ticks, and twice the cap of those is still let go
                    of from the front, so a sender flooding GO itself cannot
                    grow it without end. */
                auto oldest = std::find_if (pending.begin(), pending.end(),
                                            [] (const Entry& entry) { return ! isKept (entry); });

                if (oldest == pending.end() && pending.size() >= 2 * capacity)
                    oldest = pending.begin();

                if (oldest != pending.end())
                {
                    pending.erase (oldest);
                    ++dropped;
                    madeRoom = true;
                }
            }

            pending.emplace_back (std::forward<T> (item));
            return ! madeRoom;
        }
    }

    bool EventQueue::submit (Event event)
    {
        const std::lock_guard<std::mutex> lock (mutex);
        return pushBounded (pending, capacity, dropped, std::move (event));
    }

    bool EventQueue::submit (Drop drop)
    {
        const std::lock_guard<std::mutex> lock (mutex);
        return pushBounded (pending, capacity, dropped, std::move (drop));
    }

    void EventQueue::drainInto (std::vector<Entry>& out)
    {
        out.clear();

        const std::lock_guard<std::mutex> lock (mutex);
        out.swap (pending);
    }

    std::uint64_t EventQueue::droppedCount() const
    {
        const std::lock_guard<std::mutex> lock (mutex);
        return dropped;
    }

    std::size_t EventQueue::size() const
    {
        const std::lock_guard<std::mutex> lock (mutex);
        return pending.size();
    }
}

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

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace wfg::audio
{
    /*  WHERE A SHOW'S FILE IS, ASKED ON THE TICK THREAD AND LOOKED FOR OFF IT
        (audit 2026-12-24, A7; namespace draft §188, BWW).

        `resolveMediaPath` asks the disk - is the name in the show's own
        `media/`, is it in the one around it - and the callers that fail a cue
        whose file is not there ask it once more. On a healthy disk that is
        tens of microseconds. On a network share that has stopped answering,
        or a disk woken from sleep, each question is a second or more, and
        they were asked on the tick thread: at the arm of a sound, three; at
        the GO of a picture, two; for each picture read ahead of the standby,
        three. The tick stood for as long, and GO and both stops with it.

        HERE the disk is asked by a thread of this object's own, and the tick
        thread reads what that thread found:

          - A name looked for in the last second is answered from what was
            found. One found there longer ago is answered the same and looked
            for again behind the answer - the audio and the video side open the
            file themselves and have the last word on whether it is there.
          - A name never looked for, or one not there a second or more ago, is
            looked for now, and the tick thread WAITS for the answer - but no
            longer than `patience`, and not at all while the disk has already
            kept this object's thread longer than that. So a disk that answers
            gives every caller what `resolveMediaPath` would have, in the same
            tick; one that does not costs the tick `patience` once, each time
            it stops answering. AND ONE THAT ANSWERS SLOWLY costs it no more
            than that a second (audit 2026-12-27, audio-3), however many names
            are asked for: a scene of twenty-four sounds, each waiting its own
            twenty milliseconds, held GO and Esc for half a second.
          - A name still not known when the wait is over is answered with its
            place in the show's own `media/` and `known` false. The caller
            goes on with that: it is where most files are, and whoever opens
            it says if it is not. A sound's arm takes the name along as well
            (`cue::ArmRequest::lookFor`), and is looked for where it is opened:
            a performance's sounds are in the `media/` around its own.

        THE LOCK is held for a look-up in a map, never across a question to
        the disk; the tick thread may take it as it takes the arm queue's
        (PRD §4.2 is the audio thread's).

        NO LOCATOR IS A COMPLETE CONFIGURATION: a replay, a unit rig and the
        command-line verbs ask `resolveMediaPath` as before. */
    class MediaLocator
    {
    public:
        struct Located
        {
            std::string path;       ///< where it is; its place in the show's own media/ when not known
            bool known = false;     ///< the disk has answered for this name
            bool there = false;     ///< and the file was there (meaningful when known)
        };

        /*  What one look is: the path `resolveMediaPath` gives and whether a
            file is there. Replaced in tests by one that is slow. */
        using Look = std::function<std::pair<std::string, bool> (const std::string& folder, const std::string& named)>;

        struct Settings
        {
            std::chrono::milliseconds patience { 40 };      ///< the most a tick waits for a look, two ticks
            std::chrono::milliseconds staleAfter { 1000 };  ///< how old an answer may be before it is looked for again
            Look look;                                      ///< empty: the disk
        };

        MediaLocator();
        explicit MediaLocator (Settings settings);
        ~MediaLocator();

        MediaLocator (const MediaLocator&) = delete;
        MediaLocator& operator= (const MediaLocator&) = delete;

        /*  The show's own `media/`, as `Runner::setMediaFolder` is given it.
            Everything found for the folder before is forgotten. */
        void setFolder (const std::string& mediaFolder);

        /*  The tick thread's question. Never the disk; see above for how long
            it may wait. An empty folder or an empty name is answered as
            `resolveMediaPath` answers it, not known. */
        Located locate (const std::string& named);

        /*  Names to look for behind the caller's back, so the first question
            about each finds an answer: a show's files as it opens. */
        void warm (const std::vector<std::string>& names);

        /** Whether the last answer about it was that it is there; asks nothing and waits for nothing. */
        bool isThere (const std::string& named);

        /*  Moves when a name is answered for the first time or its answer
            changes: what was read ahead on an answer not yet known is made
            again when this has moved. */
        std::uint64_t revision() const noexcept { return changes.load (std::memory_order_acquire); }

    private:
        using Clock = std::chrono::steady_clock;

        struct Entry
        {
            std::string path;
            bool known = false;
            bool there = false;
            bool queued = false;
            std::uint64_t serial = 0;       ///< answers so far, so a waiter knows a new one from the old
            Clock::time_point looked {};
            Clock::time_point queuedAt {};
        };

        void run();
        void queue (const std::string& named, Entry& entry, Clock::time_point now);

        const Settings settings;

        mutable std::mutex lock;
        std::condition_variable work;
        std::condition_variable answered;
        std::string folder;
        std::uint64_t generation = 0;
        std::map<std::string, Entry> entries;
        std::deque<std::string> waiting;
        bool looking = false;
        Clock::time_point lookingSince {};

        //  What the callers have waited, of the patience one second has (audit 2026-12-27, audio-3).
        Clock::time_point budgetFrom {};
        Clock::duration waitedFor {};
        bool stopping = false;
        std::atomic<std::uint64_t> changes { 0 };
        std::thread worker;
    };
}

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

#include <wfg/engine/audio/MediaLocator.h>

#include <wfg/engine/audio/MediaInfo.h>

#include <algorithm>
#include <utility>

#include <juce_core/juce_core.h>

namespace wfg::audio
{
    namespace
    {
        //  THE DISK'S OWN ANSWER: the one resolver's path, and whether a file is at it.
        std::pair<std::string, bool> lookOnDisk (const std::string& folder, const std::string& named)
        {
            auto path = resolveMediaPath (folder, named);
            const auto there = juce::File (juce::String (path)).existsAsFile();
            return { std::move (path), there };
        }
    }

    MediaLocator::MediaLocator() : MediaLocator (Settings {}) {}

    MediaLocator::MediaLocator (Settings settingsToUse)
        : settings (std::move (settingsToUse)),
          worker ([this] { run(); })
    {
    }

    MediaLocator::~MediaLocator()
    {
        {
            const std::lock_guard<std::mutex> l (lock);
            stopping = true;
        }

        work.notify_all();
        answered.notify_all();

        //  A look the disk is still holding is waited for: the thread reads this object.
        if (worker.joinable())
            worker.join();
    }

    void MediaLocator::setFolder (const std::string& mediaFolder)
    {
        {
            const std::lock_guard<std::mutex> l (lock);

            if (mediaFolder == folder)
                return;

            folder = mediaFolder;
            ++generation;
            entries.clear();
            waiting.clear();
        }

        //  Whoever waits on a name of the folder before is let go.
        answered.notify_all();
    }

    void MediaLocator::queue (const std::string& named, Entry& entry, Clock::time_point now)
    {
        if (entry.queued)
            return;

        entry.queued = true;
        entry.queuedAt = now;
        waiting.push_back (named);
        work.notify_one();
    }

    MediaLocator::Located MediaLocator::locate (const std::string& named)
    {
        std::unique_lock<std::mutex> l (lock);

        if (folder.empty() || named.empty())
            return { ownMediaPath (folder, named), false, false };

        const auto now = Clock::now();
        std::uint64_t serialBefore = 0;
        auto wait = false;
        Clock::time_point deadline {};

        {
            auto& entry = entries[named];
            const auto fresh = entry.known && now - entry.looked < settings.staleAfter;

            if (! fresh)
            {
                queue (named, entry, now);

                /*  ASKED FOR NOW, so looked for next (audit 2026-12-26, B115):
                    behind the three hundred names of an open, on a share that
                    takes two milliseconds each, the standby's own file was not
                    reached in the time it waits, and read as missing. */
                if (const auto at = std::find (waiting.begin(), waiting.end(), named); at != waiting.end() && at != waiting.begin())
                {
                    waiting.erase (at);
                    waiting.push_front (named);
                }
            }

            /*  WAITED FOR only where what is known cannot be gone on with: no
                answer yet, or "not there" from a second or more ago - a file
                copied in since is a cue that plays. One found there is gone on
                with, however old. And not while the disk has kept the thread
                past the patience already: the tick paid for that once. */
            const auto wanted = ! entry.known || (! entry.there && ! fresh);
            const auto held = looking && now - lookingSince >= settings.patience;

            //  What is left of the patience this second has.
            if (now - budgetFrom >= std::chrono::seconds (1))
            {
                budgetFrom = now;
                waitedFor = {};
            }

            serialBefore = entry.serial;
            deadline = now + (settings.patience - waitedFor);
            wait = wanted && ! held && now < deadline;
        }

        if (wait)
        {
            const auto asked = generation;
            const auto began = now;

            answered.wait_until (l, deadline, [&]
            {
                if (stopping || generation != asked)
                    return true;

                const auto found = entries.find (named);
                return found != entries.end() && found->second.serial != serialBefore;
            });

            waitedFor += Clock::now() - began;
        }

        //  Found again: the folder may have changed while this waited.
        if (const auto found = entries.find (named); found != entries.end() && found->second.known)
            return { found->second.path, true, found->second.there };

        return { ownMediaPath (folder, named), false, false };
    }

    bool MediaLocator::isThere (const std::string& named)
    {
        const std::lock_guard<std::mutex> l (lock);
        const auto found = entries.find (named);
        return found != entries.end() && found->second.known && found->second.there;
    }

    void MediaLocator::warm (const std::vector<std::string>& names)
    {
        const std::lock_guard<std::mutex> l (lock);

        if (folder.empty())
            return;

        const auto now = Clock::now();

        for (const auto& named : names)
            if (! named.empty())
                if (auto& entry = entries[named]; ! entry.known)
                    queue (named, entry, now);
    }

    void MediaLocator::run()
    {
        std::unique_lock<std::mutex> l (lock);

        for (;;)
        {
            work.wait (l, [this] { return stopping || ! waiting.empty(); });

            if (stopping)
                return;

            const auto named = std::move (waiting.front());
            waiting.pop_front();

            const auto in = folder;
            const auto asked = generation;
            looking = true;
            lookingSince = Clock::now();

            //  THE DISK, with the lock let go: the tick thread never waits behind it for the map.
            l.unlock();
            const auto found = settings.look ? settings.look (in, named) : lookOnDisk (in, named);
            l.lock();

            looking = false;

            //  The folder changed under the look: its answer is nobody's.
            if (asked != generation)
                continue;

            auto& entry = entries[named];
            const auto changed = ! entry.known || entry.path != found.first || entry.there != found.second;

            entry.path = found.first;
            entry.known = true;
            entry.there = found.second;
            entry.queued = false;
            entry.looked = Clock::now();
            ++entry.serial;

            if (changed)
                changes.fetch_add (1, std::memory_order_release);

            answered.notify_all();
        }
    }
}

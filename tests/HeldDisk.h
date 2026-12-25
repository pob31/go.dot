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
    A DISK THAT STOPS ANSWERING, for the cases about `audio::MediaLocator`
    (audit 2026-12-24, A7; namespace draft §188): the look a locator is given
    in place of the disk's, which does not come back until it is let, and then
    answers as the disk does.

    LET GO OF BEFORE ITS LOCATOR IS: a locator waits for the look it is in when
    it is destroyed, so a case declares `HeldDisk::Release` after its locator,
    and a REQUIRE that fails in between ends the case instead of holding it.
*/

#include <wfg/engine/audio/MediaInfo.h>
#include <wfg/engine/audio/MediaLocator.h>

#include <juce_core/juce_core.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace wfgtest
{
    struct HeldDisk
    {
        wfg::audio::MediaLocator::Look look()
        {
            return [this] (const std::string& folder, const std::string& named)
            {
                {
                    std::unique_lock<std::mutex> l (lock);
                    moved.wait (l, [this] { return ! held; });
                }

                auto path = wfg::audio::resolveMediaPath (folder, named);
                const auto there = juce::File (juce::String (path)).existsAsFile();
                return std::pair<std::string, bool> { std::move (path), there };
            };
        }

        void letGo()
        {
            {
                const std::lock_guard<std::mutex> l (lock);
                held = false;
            }

            moved.notify_all();
        }

        //  A locator that asks this disk, with the patience a tick has.
        wfg::audio::MediaLocator::Settings settings()
        {
            wfg::audio::MediaLocator::Settings made;
            made.patience = std::chrono::milliseconds (40);
            made.look = look();
            return made;
        }

        struct Release
        {
            explicit Release (HeldDisk& diskToLetGo) : disk (diskToLetGo) {}
            ~Release() { disk.letGo(); }

            Release (const Release&) = delete;
            Release& operator= (const Release&) = delete;

            HeldDisk& disk;
        };

        std::mutex lock;
        std::condition_variable moved;
        bool held = true;
    };

    //  Waits, bounded, for a locator to have learnt something it did not know.
    inline bool movedPast (const wfg::audio::MediaLocator& locator, std::uint64_t before)
    {
        for (int n = 0; n < 2000 && locator.revision() == before; ++n)
            std::this_thread::sleep_for (std::chrono::milliseconds (5));

        return locator.revision() != before;
    }
}

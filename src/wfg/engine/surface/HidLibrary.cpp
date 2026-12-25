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

#include <wfg/engine/surface/HidLibrary.h>

#include <hidapi/hidapi/hidapi.h>

#include <condition_variable>
#include <mutex>
#include <thread>

namespace wfg::surface
{
    namespace
    {
        /*  A THREAD OF THE LIBRARY'S OWN BRINGS IT UP AND TAKES IT DOWN
            (namespace draft §192, BXF). On macOS hidapi ties its one device
            manager to the run loop of the thread that calls `hid_init`, and
            `hid_exit` takes the manager off that run loop again. Brought up
            by whichever reader started first - the SpaceMouse's, as Go.dot
            starts them - the manager was tied to a thread that Go.dot stops
            first: the Stream Decks' thread, letting go last, then took it off
            a run loop that had gone with its thread, and the process died as
            it quit (seen on the Mac mini, 2026-12-25, three times of three).
            This thread does both and nothing between, and lives from the
            first hold to the last let-go, so the run loop is there when the
            manager is taken off it. Never destroyed: a holder that outlived
            `main` would otherwise find it gone. */
        struct Keeper
        {
            std::mutex guard;               // the count, and the thread's coming and going
            int holders = 0;
            std::thread thread;

            std::mutex talk;
            std::condition_variable said;
            bool up = false;
            bool leave = false;
        };

        Keeper& keeper()
        {
            static auto* const kept = new Keeper;
            return *kept;
        }
    }

    HidLibrary::HidLibrary()
    {
        auto& kept = keeper();
        const std::lock_guard<std::mutex> held { kept.guard };

        if (kept.holders++ != 0)
            return;

        kept.up = false;
        kept.leave = false;

        kept.thread = std::thread ([&kept]
        {
            hid_init();

            {
                std::unique_lock<std::mutex> talking { kept.talk };
                kept.up = true;
                kept.said.notify_all();
                kept.said.wait (talking, [&kept] { return kept.leave; });
            }

            hid_exit();
        });

        std::unique_lock<std::mutex> talking { kept.talk };
        kept.said.wait (talking, [&kept] { return kept.up; });
    }

    std::mutex& HidLibrary::listing()
    {
        static std::mutex held;
        return held;
    }

    HidLibrary::~HidLibrary()
    {
        auto& kept = keeper();
        const std::lock_guard<std::mutex> held { kept.guard };

        if (--kept.holders != 0)
            return;

        {
            const std::lock_guard<std::mutex> talking { kept.talk };
            kept.leave = true;
        }

        kept.said.notify_all();
        kept.thread.join();
    }
}

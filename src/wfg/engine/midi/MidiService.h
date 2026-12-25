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
    WINDOWS' MIDI SERVICE, STUCK (the author, 2026-12-01).

    On Windows 11 with Windows MIDI Services, every program's MIDI - the old
    kind Go.dot uses included - goes through one service, `midisrv`. When it
    misses a device arriving (a race Microsoft confirmed and is fixing, often
    after the computer wakes), it stops giving devices their ports until it is
    restarted. The device itself is fine: Windows lists it, plugged in and
    working, and no program can reach it. Three times in a month on the
    author's machine (the D700, an X-Touch), each looking like Go.dot's fault.

    NOTICED FROM THE SHOW'S OWN WORDS. A port the show declares has no device,
    and a device whose name is part of the one the port wants is plugged in and
    working: that is the service, not the cable. Asked only of the USB devices
    of the sound class, and only where the service is installed, so an
    interface with no MIDI, or a Windows without the service, never says so.

    PUT RIGHT ONLY WHEN SOMEBODY ASKS (the author's pick: "This way the user can
    chose when to do it"): a restart cuts every MIDI device on the computer for
    a moment, which in a performance is a surface or a timecode gone mid-cue.
    `midi.restartService`, the button on Show settings > MIDI, asks Windows for
    the right to (its own prompt) and looks for the devices again after.
*/

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wfg::midi
{
    /*  The USB devices of the sound class that Windows says are plugged in
        and working, by the name it gives them - where Windows MIDI Services
        is installed. Empty elsewhere, and on every other system. Milliseconds:
        asked on the message thread, beside the MIDI device lists. */
    std::vector<std::string> pluggedSoundDevices();

    /*  Of `plugged`, those whose name is part of a name in `wanted` - the
        devices some port wants and cannot have - case ignored, each once.
        A name shorter than two characters matches nothing. */
    std::vector<std::string> stuckAmong (const std::vector<std::string>& wanted,
                                         const std::vector<std::string>& plugged);

    /*  What a port with no device says when its device is plugged in. */
    std::string stuckSentence (const std::string& device);

    /*  Restarts the service with the administrator's right, which Windows
        asks the person for. Blocks until it is done or refused: never on the
        message thread or the tick thread. False when it was not done -
        refused, failed, or not Windows. */
    bool restartMidiService();

    /*  THE RESTART, ASKED FOR AND NEVER WAITED FOR - not by the message
        thread, not by the tick, and NOT BY THE QUIT (audit 2026-12-24, A46;
        namespace draft §191, BXD).

        Windows' prompt waits for the person as long as they take, so the
        restart has a thread of its own. That thread was a future its holder
        waited on as it went: Go.dot quit with the prompt on the screen stood
        there until somebody answered it, or a minute, with the service being
        restarted. Here the thread is let go of. What it writes it holds as
        well as this object does - the state, and whether this object is
        still there - so a show that has closed is touched by nothing of it.
        The prompt stays Windows': answered after the quit, the service is
        restarted or is not, and nobody is left to look for the devices.

        `work` is the restart itself, `restartMidiService` unless a test
        gives another. */
    class ServiceRestart
    {
    public:
        using Work = std::function<bool()>;

        explicit ServiceRestart (Work workToDo = {});
        ~ServiceRestart();

        ServiceRestart (const ServiceRestart&) = delete;
        ServiceRestart& operator= (const ServiceRestart&) = delete;

        /*  Starts one, unless one is running: a second press while Windows
            asks is the same ask, and answers false. `then` is called on the
            restart's own thread, once it has worked and while this object is
            still there; what it does on another thread it guards with
            `alive()`, read on that thread. */
        bool ask (std::function<void()> then);

        /** Empty until one is asked for, then restarting, done or refused. */
        std::string word() const;

        /** True until this object is gone: held by whoever must not outlive it unknowing. */
        std::shared_ptr<std::atomic<bool>> alive() const noexcept { return here; }

    private:
        Work work;
        std::shared_ptr<std::atomic<int>> state;      // 0 never asked, 1 restarting, 2 done, 3 refused
        std::shared_ptr<std::atomic<bool>> here;
    };
}

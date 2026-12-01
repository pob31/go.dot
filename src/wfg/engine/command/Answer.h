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
    WHAT BECAME OF A COMMAND, HANDED BACK TO THE ONE WHO ASKED (namespace draft
    §159, BOB).

    Outside clients have had no answer to a command: OSC has no reply channel,
    so a refusal shows only as `/godot/engine/lastError`. An agent's tool call
    has to return what happened - the identifier of the cue it just made, or
    the reason its command was refused - so an event may carry one of these,
    and the engine fills it with the record the log has.

    THE ENGINE NEVER WAITS ON IT (PRD §4.1). `post` is called on the tick
    thread once the record is written: it takes a lock that only a waiter ever
    holds, and only for the moment of reading two fields, then signals. The
    waiter waits with a limit and gives up past it; the event keeps its share
    of the answer, so a late post lands in memory nobody reads and is freed
    with the last share. Nothing here touches the audio thread.

    One answer per event. An event with none - every event but an agent's -
    pays one null test.
*/

#include <wfg/engine/log/EventLog.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>

namespace wfg
{
    class Answer
    {
    public:
        /** Tick thread: the record as the log has it. Never blocks for longer
            than a waiter takes to read it. */
        void post (const LogRecord& written)
        {
            {
                const std::lock_guard<std::mutex> lock (mutex);
                record = written;
                done = true;
            }

            ready.notify_all();
        }

        /** Any other thread: the record, or nothing when `limit` passed first. */
        std::optional<LogRecord> waitFor (std::chrono::milliseconds limit)
        {
            std::unique_lock<std::mutex> lock (mutex);

            if (! ready.wait_for (lock, limit, [this] { return done; }))
                return std::nullopt;

            return record;
        }

    private:
        std::mutex mutex;
        std::condition_variable ready;
        bool done = false;
        LogRecord record;
    };
}

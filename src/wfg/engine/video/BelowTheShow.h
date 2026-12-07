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
    WORK THAT GIVES WAY TO THE SHOW (namespace draft §165, BQC): a movie's
    conversion to HAP takes every core it is given, and the cue list, the
    window and the preview of the very movie being converted were left to
    take turns with it. Its threads, and the FFmpeg that feeds it, now run
    only where nothing else Go.dot runs wants the core - so they have the
    machine when it is free, and wait when anything else asks.

    - Windows: THREAD_PRIORITY_IDLE; FFmpeg in IDLE_PRIORITY_CLASS. Below
      normal was measured and was not enough: a thread of the window, woken
      every 16 ms beside a 4K conversion, still ran up to 20 ms late; at
      idle, 2 ms, as alone - and the conversion was no slower.
    - macOS: the utility quality of service, threads and FFmpeg alike.
    - Linux: SCHED_IDLE, threads and FFmpeg alike.

    ONLY FOR THREADS THAT HOLD NOTHING THE SHOW WAITS FOR: a thread this low
    can sit unscheduled for seconds while the machine is busy, and anything
    waiting on a lock it holds waits with it. The converter's own thread,
    whose lock the engine's tick takes to read the conversions, is never
    lowered; it hands the work to threads that are, and waits.

    Never raised again: a thread lowered here stays lowered, so only threads
    made for such work call it.
*/

namespace wfg::video
{
    /*  The calling thread, below the show. Quietly does nothing where the
        system refuses. */
    void runBelowTheShow() noexcept;
}

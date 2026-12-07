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

#include <wfg/engine/video/BelowTheShow.h>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif defined (__APPLE__)
 #include <pthread.h>
 #include <sys/qos.h>
#else
 #include <pthread.h>
 #include <sched.h>
#endif

namespace wfg::video
{
    void runBelowTheShow() noexcept
    {
       #if defined (_WIN32)
        ::SetThreadPriority (::GetCurrentThread(), THREAD_PRIORITY_IDLE);
       #elif defined (__APPLE__)
        ::pthread_set_qos_class_self_np (QOS_CLASS_UTILITY, 0);
       #else
        sched_param none {};
        none.sched_priority = 0;
        ::pthread_setschedparam (::pthread_self(), SCHED_IDLE, &none);
       #endif
    }
}

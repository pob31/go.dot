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

//  Windows and Linux. The Mac's is PressTime_mac.mm, which needs AppKit.

#include <wfg/engine/app/PressTime.h>

#if defined (_WIN32)

 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>

namespace wfg::app
{
    double pressAgeMs() noexcept
    {
        //  Both count the milliseconds since Windows started, and come round together every forty-nine days.
        const auto age = static_cast<DWORD> (GetTickCount() - static_cast<DWORD> (GetMessageTime()));
        return age < 60000 ? static_cast<double> (age) : 0.0;
    }
}

#elif ! defined (__APPLE__)

namespace wfg::app
{
    double pressAgeMs() noexcept  { return 0.0; }
}

#endif

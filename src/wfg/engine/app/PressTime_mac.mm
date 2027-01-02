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

#include <wfg/engine/app/PressTime.h>

#import <AppKit/AppKit.h>

namespace wfg::app
{
    double pressAgeMs() noexcept
    {
        @autoreleasepool
        {
            NSEvent* event = [NSApp currentEvent];

            if (event == nil || (event.type != NSEventTypeKeyDown && event.type != NSEventTypeLeftMouseDown && event.type != NSEventTypeLeftMouseUp))
                return 0.0;

            //  Both are seconds since the machine started.
            const auto age = ([[NSProcessInfo processInfo] systemUptime] - event.timestamp) * 1000.0;
            return age > 0.0 && age < 60000.0 ? age : 0.0;
        }
    }
}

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
    WHEN A FILE WAS LAST SAVED, as finely as the disk keeps it (audit
    2026-12-26, B140). A patch or a script open in an editor is looked at twice
    a second, and its save known by its time. JUCE gives that time in whole
    seconds on Linux, so a second save inside the second of the first had the
    time already taken, and the cue kept the earlier text.

    A NUMBER TO COMPARE AND NOTHING MORE: each system counts from a year of its
    own, and some of them backwards. Nought for a file that is not there.
*/

#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>

namespace wfg::process
{
    inline std::int64_t savedAt (const std::string& utf8Path)
    {
        const std::filesystem::path file (std::u8string (utf8Path.begin(), utf8Path.end()));
        std::error_code failed;

        if (! std::filesystem::is_regular_file (file, failed) || failed)
            return 0;

        const auto at = std::filesystem::last_write_time (file, failed);
        return failed ? 0 : static_cast<std::int64_t> (at.time_since_epoch().count());
    }
}

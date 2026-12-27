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

#include <juce_core/juce_core.h>

#include <cstdint>

namespace wfg::audio
{
    /*  WHETHER A SOUND FILE HOLDS WHAT WAS WRITTEN INTO IT, by its size on the
        disk (audit 2026-12-27, audio-6). A disk that fills takes PART of the
        write it fills on and says it went well: macOS and Linux answer with how
        many bytes were taken, JUCE's stream keeps no failure of it, and its
        writer refuses everything after without asking the disk again. Asked once
        the file has been flushed; the header comes on top, so it is never the
        exact size. */
    inline bool holdsFrames (const juce::File& file, std::int64_t frames, int channels, int bitsPerSample)
    {
        return file.getSize() >= frames * channels * (bitsPerSample / 8);
    }
}

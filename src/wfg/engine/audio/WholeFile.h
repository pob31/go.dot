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

#include <cstddef>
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

    /*  THE SAME OF A FILE WRITTEN OR COPIED WHOLE (audit 2027-01-02, C37, C38). JUCE's
        `replaceWithData` and `replaceWithText` throw away the result of their own
        write and answer whether the temporary could be moved, so on a full disk the
        file was replaced by one cut short, or of nought bytes, and said to be kept.
        Its `copyFileTo` on Linux compares what it READ with the size of the source.
        Both asked of the disk here, beside the target, and what was there before
        stays when it did not go.

        Called after the target, but where its name or its path is near the longest a
        system takes: a copy of that very name had gone through before. */
    inline juce::File besideFor (const juce::File& target)
    {
        constexpr std::size_t longestName = 255;
        constexpr int longestPath = 259;
        const auto part = ".tmp-" + juce::Uuid().toString().substring (0, 8);
        const auto named = target.getSiblingFile (target.getFileName() + part);

        return named.getFileName().getNumBytesAsUTF8() > longestName || named.getFullPathName().length() > longestPath
                 ? target.getSiblingFile (part) : named;
    }

    /*  Put in the target's place, tried a few times as JUCE's temporary files are:
        a virus scanner may hold either of them for a moment. */
    inline bool putInPlace (const juce::File& part, const juce::File& target)
    {
        for (int tries = 5; --tries >= 0;)
        {
            if (part.replaceFileIn (target))
                return true;

            if (tries > 0)
                juce::Thread::sleep (100);
        }

        part.deleteFile();
        return false;
    }

    inline bool writeWhole (const juce::File& target, const void* data, std::size_t bytes)
    {
        const auto part = besideFor (target);
        auto whole = false;

        {
            juce::FileOutputStream out (part);
            whole = ! out.failedToOpen() && (bytes == 0 || out.write (data, bytes));
            out.flush();
            whole = whole && ! out.getStatus().failed();
        }

        if (whole && part.getSize() == static_cast<std::int64_t> (bytes))
            return putInPlace (part, target);

        part.deleteFile();
        return false;
    }

    inline bool copyWhole (const juce::File& source, const juce::File& target)
    {
        if (source == target)
            return source.existsAsFile();

        const auto part = besideFor (target);

        if (source.copyFileTo (part) && part.getSize() == source.getSize())
            return putInPlace (part, target);

        part.deleteFile();
        return false;
    }
}

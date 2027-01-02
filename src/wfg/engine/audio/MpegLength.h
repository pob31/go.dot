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
    HOW LONG AN MP3 IS, by its own frames (proofread 2026-12-28, B8).

    An MP3 is a row of frames, each saying how many bytes it takes, and nothing
    has to say how many there are. Encoders write a table that does (Xing, or
    Info) in front, and most files have one; a file cut out of a stream or a
    recorder often has none. JUCE's reader then divides the size of the file by
    the first frame's, which is right where every frame is the same size and
    wrong where they are not: a minute that opens loud was a quarter of a
    minute. And it takes a frame for 1152 samples whatever the file, where at
    24 kHz and under it is 576: twice too long, always.

    Core Audio on the Mac gets both right, and is not asked about.
*/

#include <juce_core/juce_core.h>

#include <cstdint>

namespace wfg::audio
{
    struct MpegLength
    {
        std::int64_t samples = 0;   ///< per channel; nought is not known
        int sampleRate = 0;
        int channels = 0;

        /*  WHERE THE FIRST FRAME IS, past what comes before it (audit 2027-01-02, C69):
            a file cut out of a stream begins in the middle of one, and the decoder took
            its rate and its channels from four bytes of that which look like a header. */
        std::int64_t firstFrameAt = 0;
        bool isLookedFor = false;       ///< after anything but one tag, which the decoder passes over by itself

        /*  AND WHAT LIES BETWEEN TWO FRAMES AND IS NONE (C71), a hole the decoder jumps:
            the sound that would have been there, as large as its frames are, and how far in
            the first such hole is. A tag of its own is no hole. In samples. */
        std::int64_t missing = 0;
        std::int64_t holeAt = 0;
    };

    /*  From the start of the file. The frames are counted as JUCE's decoder
        goes through them, past a tag in front and past bytes that are no sound.
        WHERE A TABLE PROMISES MORE, THE TABLE IS TAKEN: that is a file with its
        end missing, and the conversion says so. Any thread. */
    MpegLength mpegLengthOf (juce::InputStream& file);
}

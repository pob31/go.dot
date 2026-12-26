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
    A SOUND ONLY FFMPEG READS, BROUGHT IN AS A WAV (namespace draft 156, MC.6;
    the author, 2026-11-29: "If possible make ATMOS decoding available to the
    mono/stereo mix down").

    A show holds what plays, and what plays is a WAV (audio/CompressedSound.h).
    JUCE's readers turn an MP3 or a FLAC into one; a Dolby Digital Plus or a
    TrueHD stream, an AC-3, a Matroska sound - those FFmpeg reads and nothing
    else here does. So where JUCE cannot, FFmpeg decodes the file's first
    sound stream into the WAV, at its own rate and every channel it gives.

    WHAT AN ATMOS FILE GIVES. A delivery stream - Dolby Digital Plus with
    Joint Object Coding, TrueHD - carries a 5.1 or a 7.1 presentation that is
    the WHOLE mix, the bed and every object folded into it by Dolby's own
    encoder, and beside it what a licensed decoder needs to pull the objects
    apart again. FFmpeg decodes the presentation and passes the rest over.
    Nothing of the sound is lost to a mixdown, which is what the author asked
    for; what is left behind is where each object was, which only a renderer
    for loudspeakers could use (PRD 1: not Go.dot). `SoundTaken::atmos` says
    it was such a file, so the window can say so in as many words.

    FFmpeg is found as a movie's is (Ffmpeg.h) and run as a child, reading
    only: it writes the WAV beside the target and Go.dot moves it into place.
*/

#include <wfg/engine/video/Ffmpeg.h>

#include <functional>
#include <string>

namespace wfg::video::ffmpeg
{
    struct SoundTaken
    {
        bool ok = false;
        std::string why;            ///< what went wrong, when not ok
        std::string codec;          ///< FFmpeg's name for what it was: eac3, truehd, ac3...
        std::string profile;        ///< and its profile, where it says one
        int channels = 0;           ///< how many the WAV has
        bool atmos = false;         ///< a Dolby Atmos stream: its channel presentation was taken
        double seconds = 0.0;       ///< how long the stream says it is; nought where it does not say
    };

    /*  WHETHER A SOUND CAME OUT WHOLE (audit 2026-12-26, B37): empty, or how
        much of it there is, in words. FFmpeg says it succeeded when it did not
        write all of it - past four gigabytes it warned and went on - so the
        file made is opened as the show will open it, and its length held to
        what the source says. Two seconds or two hundredths short is a
        source's rounding, as `writeAsWav` allows. Nought expected asks nothing. */
    std::string soundShortBy (const std::string& wav, double expectedSeconds);

    /*  `ffprobe -show_entries stream=codec_name,profile,channels,duration` of a file's
        first sound stream, as `key=value` lines, read. Pure. Not ok when the
        text names no codec: the file has no sound FFmpeg knows. */
    SoundTaken parseSoundProbe (const std::string& text);

    /*  The file's first sound stream written to `target` as a WAV, 32-bit
        float, replacing what was there. `stopping`, asked a few times a
        second, ends it early. */
    SoundTaken takeSound (const Tools& tools, const std::string& source, const std::string& target,
                          const std::function<bool()>& stopping = {});

    /*  A COMPRESSED SOUND INTO THE SHOW AS A WAV, BY WHICHEVER READS IT:
        JUCE's readers first (audio/CompressedSound.h's writeAsWav), FFmpeg
        where they cannot - a name only FFmpeg reads, or a file JUCE's
        readers would not open on this machine. The one call the window's
        copier and the importers make. */
    struct WavBrought
    {
        bool ok = false;
        bool unreadable = false;    ///< nothing here opens it, FFmpeg included
        bool needsFfmpeg = false;   ///< only FFmpeg reads it, and FFmpeg is not on this machine
        bool atmos = false;         ///< a Dolby Atmos stream: its 5.1 or 7.1 presentation was brought in
        int channels = 0;           ///< how many FFmpeg gave, when it was FFmpeg
        std::string why;
    };

    WavBrought bringInAsWav (const std::string& source, const std::string& target,
                             const std::function<bool()>& stopping = {});
}

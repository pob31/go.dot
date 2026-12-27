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

#include <wfg/engine/video/FfmpegSound.h>

#include <wfg/engine/audio/CompressedSound.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/video/Ffmpeg.h>
#include <wfg/engine/video/PipedChild.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace wfg::video::ffmpeg
{
    namespace
    {
        SoundTaken failed (std::string why)
        {
            SoundTaken out;
            out.why = std::move (why);
            return out;
        }

        std::string lastLineOf (const juce::File& file)
        {
            auto lines = juce::StringArray::fromLines (file.loadFileAsString().trim());
            lines.removeEmptyStrings();
            return lines.isEmpty() ? std::string {} : lines[lines.size() - 1].toStdString();
        }
    }

    SoundTaken parseSoundProbe (const std::string& text)
    {
        SoundTaken out;
        auto bare = false;

        for (const auto& line : juce::StringArray::fromLines (juce::String::fromUTF8 (text.c_str())))
        {
            const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
            const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();

            if (key == "codec_name")      out.codec = value.toStdString();
            else if (key == "profile")    out.profile = value.toStdString();
            else if (key == "channels")   out.channels = value.getIntValue();
            else if (key == "duration")   out.seconds = osc::parseDouble (value.toStdString()).value_or (0.0);
            else if (key == "TAG:DURATION" && ! (out.seconds > 0.0))
                out.seconds = secondsOfClock (value.toStdString());

            /*  A BARE STREAM HAS NO LENGTH TO GIVE (audit 2026-12-27, audio-2).
                With no container around it ffprobe divides the file's size by the
                rate of its first moments, and a sound that opens in silence was
                said to be ten times as long as it is - and refused, whole, for
                coming out short. */
            else if (key == "format_name")
                bare = juce::StringArray { "aac", "ac3", "eac3", "dts", "dtshd", "truehd", "mlp", "mp3", "loas", "latm" }
                         .contains (value);
        }

        if (bare)
            out.seconds = 0.0;

        /*  FFmpeg names the profile "Dolby Digital Plus + Dolby Atmos" and
            "Dolby TrueHD + Dolby Atmos": the word is asked for, not the
            sentence, which is its to reword. */
        out.atmos = juce::String (out.profile).containsIgnoreCase ("atmos");
        out.ok = ! out.codec.empty() && out.channels > 0;

        if (! out.ok)
            out.why = "it has no sound FFmpeg can read";

        return out;
    }

    std::string soundShortBy (const std::string& wav, double expectedSeconds)
    {
        if (! (expectedSeconds > 0.0))
            return {};

        juce::WavAudioFormat format;
        double made = 0.0;

        if (auto input = juce::File (juce::String::fromUTF8 (wav.c_str())).createInputStream())
            if (const std::unique_ptr<juce::AudioFormatReader> reader { format.createReaderFor (input.release(), true) };
                reader != nullptr && reader->sampleRate > 0.0)
                made = static_cast<double> (reader->lengthInSamples) / reader->sampleRate;

        if (expectedSeconds - made <= std::max (2.0, expectedSeconds / 50.0))
            return {};

        const auto minutes = [] (double seconds)
        {
            const auto whole = static_cast<int> (seconds + 0.5);
            return std::to_string (whole / 60) + " min " + std::to_string (whole % 60) + " s";
        };

        return "only " + minutes (made) + " of its sound's " + minutes (expectedSeconds) + " came out";
    }

    SoundTaken takeSound (const Tools& tools, const std::string& source, const std::string& target,
                          const std::function<bool()>& stopping)
    {
        if (! tools.found())
            return failed ("FFmpeg was not found");

        SoundTaken taken;

        {
            PipedChild asker;

            if (! asker.start ({ tools.ffprobe, "-v", "error", "-select_streams", "a:0",
                                 "-show_entries",
                                 "stream=codec_name,profile,channels,duration:stream_tags=DURATION:format=format_name",
                                 "-of", "default=noprint_wrappers=1", source }))
                return failed ("FFmpeg's ffprobe would not start");

            /*  READ ON A THREAD OF ITS OWN, as ffmpeg::probe reads (audit
                2026-12-02): a file ffprobe hangs on - a stalled network share -
                held the import for good, and a closed window could not end it.
                Fifteen seconds at most, asked five times a second whether to
                go on. */
            std::string answer;
            juce::WaitableEvent done;
            std::thread reader ([&asker, &answer, &done]
                                {
                                    answer = asker.readAll (1u << 16);
                                    done.signal();
                                });

            auto stopped = false;
            auto answered = false;

            for (int waited = 0; waited < 75 && ! answered && ! stopped; ++waited)
            {
                answered = done.wait (200);
                stopped = ! answered && stopping && stopping();
            }

            if (! answered)
                asker.kill();

            reader.join();
            asker.wait (2000);

            if (stopped)
                return failed ("the window was closed before it finished");

            if (! answered)
                return failed ("ffprobe did not answer within 15 seconds");

            taken = parseSoundProbe (answer);
        }

        if (! taken.ok)
            return taken;

        const juce::File wanted (juce::String::fromUTF8 (target.c_str()));
        const auto part = wanted.getSiblingFile (wanted.getFileName() + ".part");
        const auto errors = wanted.getSiblingFile (wanted.getFileName() + ".err");

        const auto giveUp = [&part, &errors, &taken] (std::string why)
        {
            part.deleteFile();
            errors.deleteFile();

            //  A sound FFmpeg reads, and why it is not here: without its name the window says only that nothing reads it.
            auto out = failed (std::move (why));
            out.codec = taken.codec;
            return out;
        };

        PipedChild taker;

        /*  The first sound stream alone, every channel FFmpeg gives of it, as
            32-bit float: a decoder's output can pass full scale between
            samples, and 24 bits would clip what the stream held
            (CompressedSound.h says the same of JUCE's). */
        if (! taker.start ({ tools.ffmpeg, "-nostdin", "-v", "error", "-y", "-i", source,
                             "-map", "0:a:0", "-vn", "-c:a", "pcm_f32le", "-rf64", "auto", "-f", "wav",
                             part.getFullPathName().toStdString() },
                           errors.getFullPathName().toStdString()))
            return giveUp ("FFmpeg would not start");

        //  Twenty minutes at most, asked five times a second whether to go on.
        auto exit = -1;

        for (int waited = 0; waited < 6000 && exit == -1; ++waited)
        {
            if (stopping && stopping())
            {
                taker.kill();
                taker.wait (5000);
                return giveUp ("the window was closed before it finished");
            }

            exit = taker.wait (200);
        }

        if (exit != 0)
        {
            if (exit == -1)
            {
                taker.kill();
                taker.wait (5000);
            }

            const auto said = lastLineOf (errors);
            return giveUp (said.empty() ? std::string ("FFmpeg could not decode its sound") : said);
        }

        if (const auto shortBy = soundShortBy (part.getFullPathName().toStdString(), taken.seconds); ! shortBy.empty())
            return giveUp (shortBy);

        errors.deleteFile();
        wanted.deleteFile();

        if (! part.moveFileTo (wanted))
            return giveUp ("it could not be put in place - the one in the show may be in use");

        taken.ok = true;
        return taken;
    }

    WavBrought bringInAsWav (const std::string& source, const std::string& target,
                             const std::function<bool()>& stopping)
    {
        WavBrought out;

        const juce::File from (juce::String::fromUTF8 (source.c_str()));
        const juce::File into (juce::String::fromUTF8 (target.c_str()));

        if (! audio::isFfmpegSound (from.getFileName().toStdString()))
        {
            const auto written = audio::writeAsWav (from, into, stopping);

            if (written.ok || ! written.unreadable)
            {
                out.ok = written.ok;
                out.why = written.why;
                return out;
            }
        }

        const auto tools = find();

        if (! tools.found())
        {
            /*  A name only FFmpeg reads is one FFmpeg is worth fetching for;
                any other is a file nothing here opens, as it always was. */
            out.needsFfmpeg = audio::isFfmpegSound (from.getFileName().toStdString());
            out.unreadable = true;
            out.why = out.needsFfmpeg ? "only FFmpeg reads it, and FFmpeg is not on this machine yet"
                                      : "nothing on this machine reads it as sound";
            return out;
        }

        const auto taken = takeSound (tools, source, target, stopping);

        out.ok = taken.ok;
        out.unreadable = ! taken.ok && taken.codec.empty();
        out.atmos = taken.ok && taken.atmos;
        out.channels = taken.channels;
        out.why = taken.why;
        return out;
    }
}

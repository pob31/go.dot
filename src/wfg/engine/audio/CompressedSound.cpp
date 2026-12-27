/* This file is part of Go.dot — https://github.com/pob31/go.dot
 *
 * Copyright (C) 2026 Pierre-Olivier Boulant
 *
 * Go.dot is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. Go.dot is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
 * (LICENSE, at the repository root) for more details.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <wfg/engine/audio/CompressedSound.h>

#include <wfg/engine/audio/WholeFile.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <memory>

namespace wfg::audio
{
    namespace
    {
        /*  Every compressed sound one of JUCE's basic formats reads on some
            machine. A movie is not here - its sound is FFmpeg's to take out
            (video/Conversion.cpp) - and neither is anything a cue plays as it
            is: WAV, BWF, AIFF. */
        constexpr const char* compressed[] = { ".mp3", ".mp2", ".m4a", ".aac", ".flac",
                                               ".ogg", ".oga", ".wma", ".caf" };

        /*  And those nothing of JUCE's reads on any machine, which FFmpeg
            does (namespace draft 156, MC.6). */
        constexpr const char* ffmpegOnly[] = { ".ec3", ".eac3", ".ac3", ".mlp", ".thd", ".truehd",
                                               ".dts", ".mka" };

        juce::String extensionOf (const std::string& fileName)
        {
            return juce::File::createFileWithoutCheckingPath (juce::String::fromUTF8 (fileName.c_str()))
                     .getFileExtension().toLowerCase();
        }

        /*  A step between two looks at `stopping`, and no longer than the
            writer's own buffer, so a step that fails has written nothing of
            itself: a third of a second at 44.1 kHz. */
        constexpr int step = 1 << 14;

        std::string tail (const juce::String& said)
        {
            return said.trim().trimCharactersAtEnd (".").trim().toStdString();
        }

        WavWritten failed (std::string why, bool unreadable = false)
        {
            WavWritten written;
            written.unreadable = unreadable;
            written.why = std::move (why);
            return written;
        }
    }

    std::string ffmpegSoundWildcard()
    {
        std::string out;

        for (const auto* one : ffmpegOnly)
            out += std::string (";*") + one;

        return out;
    }

    bool isFfmpegSound (const std::string& fileName)
    {
        const auto extension = extensionOf (fileName);

        return std::any_of (std::begin (ffmpegOnly), std::end (ffmpegOnly),
                            [&extension] (const char* one) { return extension == one; });
    }

    bool isCompressedSound (const std::string& fileName)
    {
        const auto extension = extensionOf (fileName);

        return isFfmpegSound (fileName)
            || std::any_of (std::begin (compressed), std::end (compressed),
                            [&extension] (const char* one) { return extension == one; });
    }

    std::string playableNameFor (const std::string& fileName)
    {
        const auto slash = fileName.find_last_of ("/\\");
        const auto name = slash == std::string::npos ? fileName : fileName.substr (slash + 1);

        if (! isCompressedSound (name))
            return name;

        return name.substr (0, name.find_last_of ('.')) + ".wav";
    }

    WavWritten writeAsWav (const juce::File& source, const juce::File& target,
                           const std::function<bool()>& stopping)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        const std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (source) };

        if (reader == nullptr || reader->numChannels == 0 || reader->sampleRate <= 0.0)
            return failed ("nothing on this machine reads it as sound", true);

        const juce::TemporaryFile part (target, juce::TemporaryFile::useHiddenFile);

        {
            auto out = std::make_unique<juce::FileOutputStream> (part.getFile());

            if (out->failedToOpen())
                return failed (tail (out->getStatus().getErrorMessage()));

            /*  WHETHER THE DISK TOOK IT, asked of the file itself: a write it
                refuses looks to the writer as a source that ended does (audit
                2026-12-26, B113). */
            const auto* const onDisk = out.get();
            std::unique_ptr<juce::OutputStream> stream { std::move (out) };
            juce::WavAudioFormat wav;
            auto writer = wav.createWriterFor (stream,
                                               juce::AudioFormatWriterOptions {}
                                                 .withSampleRate (reader->sampleRate)
                                                 .withNumChannels (static_cast<int> (reader->numChannels))
                                                 .withBitsPerSample (32)
                                                 .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));

            if (writer == nullptr)
                return failed ("a WAV of it could not be started");

            juce::int64 framesOut = 0;
            const auto bits = writer->getBitsPerSample();
            const auto channels = static_cast<int> (reader->numChannels);

            for (juce::int64 at = 0; at < reader->lengthInSamples; at += step)
            {
                if (stopping && stopping())
                    return failed ("the window was closed before it finished");

                const auto count = static_cast<int> (std::min<juce::int64> (step, reader->lengthInSamples - at));

                if (writer->writeFromAudioReader (*reader, at, count))
                {
                    framesOut = at + count;
                    continue;
                }

                /*  A COMPRESSED FILE'S LENGTH IS A GUESS UNTIL IT IS READ
                    (2026-12-04): an MP3 with no table of its frames is given
                    one from its bit rate, and the reader then refuses the last
                    of what it promised. One such MP3 of a set lent to the author was
                    refused whole for it, and its cue played nothing. The step
                    is read again in small pieces up to the one refused; ending
                    within two seconds, or a fiftieth, of the length promised is
                    the file's end, and anything earlier is still a failure,
                    said with where it stopped. */
                constexpr int piece = 1024;
                auto reached = at;

                while (reached < at + count
                         && writer->writeFromAudioReader (*reader, reached,
                                                          static_cast<int> (std::min<juce::int64> (piece, at + count - reached))))
                    reached += piece;

                reached = std::min (reached, at + count);
                framesOut = reached;

                /*  WHICH OF THE TWO REFUSED (audit 2026-12-27, audio-6): a source
                    that still reads there has more to give, and it was the disk. */
                const auto left = static_cast<int> (std::min<juce::int64> (piece, at + count - reached));
                juce::AudioBuffer<float> more (channels, std::max (1, left));

                if (onDisk->getStatus().failed() || (left > 0 && reader->read (&more, 0, left, reached, true, true)))
                    return failed ("the disk would not take the whole of it - it may be full");

                const auto short_ = reader->lengthInSamples - reached;
                const auto allowed = std::max (static_cast<juce::int64> (reader->sampleRate * 2.0), reader->lengthInSamples / 50);

                if (reached > 0 && short_ <= allowed)
                    break;

                return failed ("reading it stopped at "
                               + juce::String (static_cast<double> (reached) / reader->sampleRate, 1).toStdString() + " s of "
                               + juce::String (static_cast<double> (reader->lengthInSamples) / reader->sampleRate, 1).toStdString()
                               + " s");
            }

            if (! writer->flush() || onDisk->getStatus().failed() || ! holdsFrames (part.getFile(), framesOut, channels, bits))
                return failed ("writing it stopped part of the way - the disk may be full");
        }

        /*  ON WINDOWS A FILE A CUE HAS OPEN CANNOT BE WRITTEN OVER, which is
            the likeliest reason a replace does not land. */
        const auto replacing = target.existsAsFile();

        if (! part.overwriteTargetFileWithTemporary())
            return failed (replacing ? "the one in the show could not be replaced - it may be in use"
                                     : "it could not be put in place");

        WavWritten written;
        written.ok = true;
        return written;
    }
}

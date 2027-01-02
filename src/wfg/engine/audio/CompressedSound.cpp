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

#include <wfg/engine/audio/MpegLength.h>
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

        /*  What is read at a time: a whole frame of an MP3 or half of one,
            whichever its frames are, so a refusal comes between two pieces and
            never inside one. And a step between two looks at `stopping`: a
            third of a second at 44.1 kHz. */
        constexpr int piece = 576;
        constexpr int step = 28 * piece;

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

        std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (source) };

        /*  THE DECODER FROM THE FIRST TRUE FRAME (audit 2027-01-02, C69), for a file that
            begins with something else: it looks no further than 32 KB for one. */
        const auto fromItsFirstFrame = [&source] (const MpegLength& length) -> std::unique_ptr<juce::AudioFormatReader>
        {
            auto from = std::make_unique<juce::FileInputStream> (source);

            if (length.samples == 0 || ! from->openedOk())
                return nullptr;

            return std::unique_ptr<juce::AudioFormatReader> { juce::MP3AudioFormat().createReaderFor (
                       new juce::SubregionStream (from.release(), length.firstFrameAt, -1, true), true) };
        };

        const auto countedIn = [&source]
        {
            juce::FileInputStream bytes (source);
            return bytes.openedOk() ? mpegLengthOf (bytes) : MpegLength {};
        };

        if (reader == nullptr && extensionOf (source.getFileName().toStdString()) == ".mp3")
            reader = fromItsFirstFrame (countedIn());

        if (reader == nullptr || reader->numChannels == 0 || reader->sampleRate <= 0.0)
            return failed ("nothing on this machine reads it as sound", true);

        /*  JUCE'S OWN MP3 READER GUESSES A LENGTH and the frames say one: cut
            short, or refused, where the guess was out (proofread 2026-12-28,
            B8). Core Audio's reader has another name and needs no help. */
        auto counted = false;
        MpegLength length;

        if (reader->getFormatName() == juce::MP3AudioFormat().getFormatName())
        {
            length = countedIn();

            const auto agrees = [&length] (const juce::AudioFormatReader& one)
            {
                return juce::approximatelyEqual (one.sampleRate, static_cast<double> (length.sampleRate))
                         && static_cast<int> (one.numChannels) == length.channels;
            };

            /*  ITS RATE AND ITS CHANNELS are the first frame's, and the decoder takes them
                from the first four bytes that look like one's (audit 2027-01-02, C69): in a
                file cut out of a stream, a piece of a frame. Seven seconds and a half of
                sound came in as five. Read again from the first frame that is one - and where
                that says otherwise still, or there is none, it is not read here: a guess of
                either is a file at the wrong speed that is said to be right. */
            if (length.samples > 0 && (! agrees (*reader) || length.isLookedFor))
                if (auto again = fromItsFirstFrame (length))
                    reader = std::move (again);

            if (length.samples == 0 || ! agrees (*reader))
                return failed ("its frames cannot be read as sound", true);

            reader->lengthInSamples = length.samples;
            counted = true;
        }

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
            juce::AudioBuffer<float> held (channels, step);
            auto ended = false;

            while (! ended && framesOut < reader->lengthInSamples)
            {
                if (stopping && stopping())
                    return failed ("the window was closed before it finished");

                /*  READ IN PIECES, ONE AFTER THE OTHER, so that what comes
                    before a refusal is kept, to the frame of the file it stopped
                    at, and nothing is read twice: JUCE's MP3 reader finds its
                    way back by a frame of 1152 samples, which is not the size of
                    every file's (proofread 2026-12-28, B8). */
                const auto wanted = static_cast<int> (std::min<juce::int64> (step, reader->lengthInSamples - framesOut));
                auto got = 0;

                //  A reader that has nothing more and says all is well leaves what it was given: not the step before's sound.
                held.clear();

                while (got < wanted)
                {
                    const auto count = std::min (piece, wanted - got);

                    if (! reader->read (&held, got, count, framesOut + got, true, true))
                    {
                        ended = true;
                        break;
                    }

                    got += count;
                }

                if (got > 0 && ! writer->writeFromAudioSampleBuffer (held, 0, got))
                    return failed ("the disk would not take the whole of it - it may be full");

                framesOut += got;
            }

            /*  A COMPRESSED FILE'S LENGTH IS A PROMISE UNTIL IT IS READ
                (2026-12-04). One MP3 of a set lent to the author was refused
                whole for the last of what its reader promised, and its cue
                played nothing. Ending within two seconds, or a fiftieth, of the
                length promised is the file's end, and anything earlier is a
                failure, said with where it stopped. Of a length that was counted,
                or that the file's own table gives, the smaller of the two and never
                less than ten frames: a minute of an hour's sound is not its end,
                nor a second of a short effect's. */
            if (ended)
            {
                const auto missing = reader->lengthInSamples - framesOut;
                const auto twoSeconds = static_cast<juce::int64> (reader->sampleRate * 2.0);
                const auto fiftieth = reader->lengthInSamples / 50;
                const auto allowed = counted ? std::max (std::min (twoSeconds, fiftieth), juce::int64 { 10 * 1152 })
                                             : std::max (twoSeconds, fiftieth);

                if (framesOut == 0 || missing > allowed)
                    return failed ("reading it stopped at "
                                   + juce::String (static_cast<double> (framesOut) / reader->sampleRate, 1).toStdString() + " s of "
                                   + juce::String (static_cast<double> (reader->lengthInSamples) / reader->sampleRate, 1).toStdString()
                                   + " s");
            }

            /*  A HOLE THE DECODER JUMPED (audit 2027-01-02, C71) is closed up, and all that
                comes after it early: said as a file that ends too soon is, by the same rule.
                Two minutes of speech came in eight seconds short, and was called done. */
            if (counted && length.missing > std::max (std::min (static_cast<juce::int64> (reader->sampleRate * 2.0), reader->lengthInSamples / 50),
                                                      juce::int64 { 10 * 1152 }))
                return failed ("it has a hole of " + juce::String (static_cast<double> (length.missing) / reader->sampleRate, 1).toStdString()
                               + " s in it, " + juce::String (static_cast<double> (length.holeAt) / reader->sampleRate, 1).toStdString() + " s in");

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

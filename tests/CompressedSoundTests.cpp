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

/*
    How long an MP3 is, and that the whole of it becomes the WAV (proofread
    2026-12-28, B8).

    The files are made here, of frames that hold silence: a header, side
    information of noughts, and noughts up to the size the header says. Every
    decoder reads one, so what is asked is asked of this system's own reader -
    Core Audio on the Mac, JUCE's elsewhere.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/audio/CompressedSound.h>
#include <wfg/engine/audio/MpegLength.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using namespace wfg;

namespace
{
    enum class Version { one, two, twoAndAHalf };

    constexpr int highRates[] = { 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };
    constexpr int lowRates[] = { 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 };

    //  A stereo Layer III frame of silence. `rate` is the header's index: 0 is 44.1 kHz or its half or its quarter.
    std::vector<char> frame (Version version, int kbps, int rate = 0)
    {
        const auto low = version != Version::one;
        const auto& table = low ? lowRates : highRates;
        const auto* const at = std::find (std::begin (table), std::end (table), kbps);
        REQUIRE (at != std::end (table));

        const auto index = static_cast<int> (at - std::begin (table)) + 1;
        constexpr int rates[] = { 44100, 48000, 32000 };
        const auto hertz = rates[rate] / (version == Version::one ? 1 : version == Version::two ? 2 : 4);
        const auto bytes = (low ? 72 : 144) * kbps * 1000 / hertz;

        std::vector<char> out (static_cast<std::size_t> (bytes), 0);
        out[0] = static_cast<char> (0xff);
        out[1] = static_cast<char> (version == Version::one ? 0xfb : version == Version::two ? 0xf3 : 0xe3);
        out[2] = static_cast<char> ((index << 4) | (rate << 2));
        return out;
    }

    void add (std::vector<char>& file, const std::vector<char>& more, int times = 1)
    {
        for (int i = 0; i < times; ++i)
            file.insert (file.end(), more.begin(), more.end());
    }

    //  The frame an encoder writes in front, which says how many come after it.
    std::vector<char> table (Version version, int kbps, std::uint32_t frames)
    {
        auto out = frame (version, kbps);
        const auto at = static_cast<std::size_t> (4 + (version == Version::one ? 32 : 17));
        const std::string name = "Xing";
        std::copy (name.begin(), name.end(), out.begin() + static_cast<std::ptrdiff_t> (at));
        out[at + 7] = 1;

        for (int i = 0; i < 4; ++i)
            out[at + 8 + static_cast<std::size_t> (i)] = static_cast<char> ((frames >> (8 * (3 - i))) & 0xff);

        return out;
    }

    audio::MpegLength lengthOf (const std::vector<char>& file)
    {
        juce::MemoryInputStream bytes (file.data(), file.size(), false);
        return audio::mpegLengthOf (bytes);
    }

    struct Converted
    {
        bool ok = false;
        std::string why;
        double seconds = 0.0;
        double rate = 0.0;
    };

    Converted convert (const std::vector<char>& file)
    {
        const auto folder = juce::File::createTempFile ("mp3-to-wav");
        REQUIRE (folder.createDirectory().wasOk());
        const auto source = folder.getChildFile ("song.mp3");
        const auto target = folder.getChildFile ("song.wav");
        REQUIRE (source.replaceWithData (file.data(), file.size()));

        const auto written = audio::writeAsWav (source, target);
        Converted out { written.ok, written.why, 0.0, 0.0 };

        if (written.ok)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            const std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (target) };
            REQUIRE (reader != nullptr);
            out.rate = reader->sampleRate;
            out.seconds = static_cast<double> (reader->lengthInSamples) / reader->sampleRate;
        }

        folder.deleteRecursively();
        return out;
    }
}

TEST_CASE ("mp3 length: the frames are counted, each of its own size")
{
    std::vector<char> file;
    add (file, frame (Version::one, 320), 100);
    add (file, frame (Version::one, 32), 900);

    CHECK (lengthOf (file).samples == 1000 * 1152);
    CHECK (lengthOf (file).sampleRate == 44100);

    SUBCASE ("past a tag in front that holds what looks like sound")
    {
        std::vector<char> tagged { 'I', 'D', '3', 4, 0, 0, 0, 0, 0x7d, 0 };     // 0x7d * 128 = 16000 bytes
        auto inside = frame (Version::two, 160);
        std::vector<char> filler;

        while (filler.size() < 16000)
            add (filler, inside);

        filler.resize (16000);
        add (tagged, filler);
        add (tagged, file);

        CHECK (lengthOf (tagged).samples == 1000 * 1152);
        CHECK (lengthOf (tagged).sampleRate == 44100);
    }

    SUBCASE ("past bytes in the middle that are no sound, and not past the end")
    {
        auto spoiled = file;
        spoiled.insert (spoiled.begin() + static_cast<std::ptrdiff_t> (frame (Version::one, 320).size() * 50), 700, 0x55);
        CHECK (lengthOf (spoiled).samples == 1000 * 1152);

        add (file, std::vector<char> (60000, 0x55));
        CHECK (lengthOf (file).samples == 1000 * 1152);
    }

    SUBCASE ("and across a hole wider than the decoder looks over, so that it is not taken for the end (second reading, 2026-12-28)")
    {
        add (file, std::vector<char> (40000, 0));
        add (file, frame (Version::one, 128), 500);
        CHECK (lengthOf (file).samples == 1500 * 1152);
    }

    SUBCASE ("a last frame that is not all there is no frame")
    {
        file.resize (file.size() - 10);
        CHECK (lengthOf (file).samples == 999 * 1152);
    }
}

TEST_CASE ("mp3 length: at 24 kHz and under a frame is half as long, whatever the table counts")
{
    for (const auto version : { Version::two, Version::twoAndAHalf })
    {
        std::vector<char> file;
        add (file, frame (version, 64), 500);

        CHECK (lengthOf (file).samples == 500 * 576);
        CHECK (lengthOf (file).sampleRate == (version == Version::two ? 22050 : 11025));

        std::vector<char> tabled = table (version, 64, 500);
        add (tabled, file);

        CHECK (lengthOf (tabled).samples == 500 * 576);
    }
}

TEST_CASE ("mp3 length: a table that promises more than is there is believed, and one that promises less is not")
{
    std::vector<char> frames;
    add (frames, frame (Version::one, 128), 400);

    auto file = table (Version::one, 128, 1000);
    add (file, frames);
    CHECK (lengthOf (file).samples == 1000 * 1152);     // the end of it is missing

    file = table (Version::one, 128, 100);
    add (file, frames);
    CHECK (lengthOf (file).samples == 400 * 1152);      // another was put after it

    file = table (Version::one, 128, 0xfffffff0);
    add (file, frames);
    CHECK (lengthOf (file).samples == 400 * 1152);      // no count of anything
}

TEST_CASE ("mp3 length: what is no MP3 has none, and any bytes at all come to an end")
{
    CHECK (lengthOf ({}).samples == 0);
    CHECK (lengthOf (std::vector<char> (3, static_cast<char> (0xff))).samples == 0);
    CHECK (lengthOf (std::vector<char> (100000, 0)).samples == 0);
    CHECK (lengthOf (std::vector<char> (100000, static_cast<char> (0xff))).samples == 0);

    juce::Random random (20261228);

    for (int round = 0; round < 200; ++round)
    {
        std::vector<char> file;
        add (file, table (Version::one, 128, 50));
        add (file, frame (Version::one, 128), 50);
        add (file, frame (Version::one, 32), 50);

        for (int n = 0; n < 40; ++n)
            file[static_cast<std::size_t> (random.nextInt (static_cast<int> (file.size())))] = static_cast<char> (random.nextInt (256));

        file.resize (static_cast<std::size_t> (random.nextInt (static_cast<int> (file.size()))));

        const auto samples = lengthOf (file).samples;
        CHECK (samples >= 0);
        CHECK (samples <= static_cast<std::int64_t> (file.size()) / 24 * 1152);
    }
}

TEST_CASE ("mp3 to WAV: a file with no table of its frames is brought in whole, loud at the start or quiet")
{
    constexpr auto second = 44100.0 / 1152.0;
    const auto loud = frame (Version::one, 320), quiet = frame (Version::one, 32);

    for (const auto loudFirst : { true, false })
    {
        INFO (loudFirst);
        std::vector<char> file;
        add (file, loudFirst ? loud : quiet, 200);
        add (file, loudFirst ? quiet : loud, 800);

        const auto wav = convert (file);
        INFO (wav.why);
        REQUIRE (wav.ok);
        CHECK (wav.rate == doctest::Approx (44100.0));
        CHECK (wav.seconds == doctest::Approx (1000.0 / second).epsilon (0.01));
    }
}

TEST_CASE ("mp3 to WAV: a file at 24 kHz or under is brought in, and is as long as it is")
{
    std::vector<char> file;
    add (file, frame (Version::two, 64), 800);

    auto tabled = table (Version::two, 64, 800);
    add (tabled, file);

    for (const auto& one : { file, tabled })
    {
        const auto wav = convert (one);
        INFO (wav.why);
        REQUIRE (wav.ok);
        CHECK (wav.rate == doctest::Approx (22050.0));
        CHECK (wav.seconds == doctest::Approx (800.0 * 576.0 / 22050.0).epsilon (0.01));
    }
}

TEST_CASE ("mp3 to WAV: bytes after the last frame are no part of it")
{
    std::vector<char> file;
    add (file, frame (Version::one, 128), 1000);
    add (file, std::vector<char> (60000, 0x55));

    const auto wav = convert (file);
    INFO (wav.why);
    REQUIRE (wav.ok);
    CHECK (wav.seconds == doctest::Approx (1000.0 * 1152.0 / 44100.0).epsilon (0.01));
}

TEST_CASE ("mp3 to WAV: a short effect with its end missing is not brought in as what is left of it (second reading, 2026-12-28)")
{
    //  A second and a half by its table, and three tenths of it there. Core Audio may have its own idea of a table.
    std::vector<char> file = table (Version::one, 128, 57);
    add (file, frame (Version::one, 128), 12);

    const auto wav = convert (file);

    if (wav.ok)
        CHECK (wav.seconds == doctest::Approx (57.0 * 1152.0 / 44100.0).epsilon (0.05));
    else
        CHECK (wav.why.find ("reading it stopped at") != std::string::npos);
}

TEST_CASE ("mp3 to WAV: a file with a hole in it is never half of itself without a word (second reading, 2026-12-28)")
{
    /*  Core Audio may look further than JUCE's decoder does, and have the whole:
        one or the other, and never the first half called good. */
    std::vector<char> file;
    add (file, frame (Version::one, 128), 1000);
    add (file, std::vector<char> (40000, 0));
    add (file, frame (Version::one, 128), 1000);

    const auto wav = convert (file);

    if (wav.ok)
        CHECK (wav.seconds == doctest::Approx (2000.0 * 1152.0 / 44100.0).epsilon (0.03));
    else
        CHECK (wav.why.find ("reading it stopped at") != std::string::npos);
}

TEST_CASE ("mp3 to WAV: a file that begins in the middle of a frame is at its own speed, whatever that piece of one looks like (audit 2027-01-02, C69)")
{
    const auto sound = [] { std::vector<char> out; add (out, frame (Version::one, 128), 800); return out; }();
    const auto seconds = 800.0 * 1152.0 / 44100.0;

    //  A piece of a frame that holds four bytes like a header: of another rate, or of one channel.
    std::vector<char> otherRate (300, 0x11), oneChannel (300, 0x11);
    const unsigned char at32[4] { 0xff, 0xfb, 0x98, 0x00 }, mono[4] { 0xff, 0xfb, 0x90, 0xc0 };
    std::copy (at32, at32 + 4, reinterpret_cast<unsigned char*> (otherRate.data()) + 40);
    std::copy (mono, mono + 4, reinterpret_cast<unsigned char*> (oneChannel.data()) + 40);

    //  Two tags, the second with a cover larger than the decoder looks over; and as much of nothing.
    const auto tag = [] (int size)
    {
        std::vector<char> out (static_cast<std::size_t> (size + 10), 0x22);
        const char head[10] { 'I', 'D', '3', 3, 0, 0, static_cast<char> ((size >> 21) & 0x7f), static_cast<char> ((size >> 14) & 0x7f),
                              static_cast<char> ((size >> 7) & 0x7f), static_cast<char> (size & 0x7f) };
        std::copy (head, head + 10, out.begin());
        return out;
    };
    auto covered = tag (200);
    add (covered, tag (90000));

    for (const auto& front : { otherRate, oneChannel, covered, std::vector<char> (50000, 0x33), tag (90000), std::vector<char> {} })
    {
        CAPTURE (front.size());
        auto file = front;
        add (file, sound);
        CHECK (lengthOf (file).samples == 800 * 1152);
        CHECK (lengthOf (file).sampleRate == 44100);
        CHECK (lengthOf (file).channels == 2);
        CHECK (lengthOf (file).firstFrameAt == static_cast<std::int64_t> (front.size()));
        CHECK (lengthOf (file).missing == 0);

        const auto wav = convert (file);
        INFO (wav.why);

        //  Core Audio has its own idea of what comes in front, and may refuse it.
        if (wav.ok)
        {
            CHECK (wav.rate == doctest::Approx (44100.0));
            CHECK (wav.seconds == doctest::Approx (seconds).epsilon (0.01));
        }
#if ! JUCE_MAC
        CHECK (wav.ok);
#endif
    }
}

TEST_CASE ("mp3 to WAV: a hole the decoder jumps is said, and a tag between two files is none (audit 2027-01-02, C71)")
{
    std::vector<char> half;
    add (half, frame (Version::one, 32), 1000);         // twenty-six seconds
    auto file = half;
    add (file, std::vector<char> (30000, 0));           // and seven and a half of nothing
    add (file, half);

    const auto length = lengthOf (file);
    CHECK (length.samples == 2000 * 1152);
    CHECK (static_cast<double> (length.missing) / 44100.0 == doctest::Approx (30000.0 * 8.0 / 32000.0).epsilon (0.02));
    CHECK (static_cast<double> (length.holeAt) / 44100.0 == doctest::Approx (1000.0 * 1152.0 / 44100.0).epsilon (0.01));

    const auto wav = convert (file);

    if (! wav.ok)
        CHECK (wav.why.find ("hole of 7.5 s in it, 26.1 s in") != std::string::npos);
#if ! JUCE_MAC
    CHECK_FALSE (wav.ok);
#endif

    //  Two songs put one after the other, the second with a cover of its own.
    auto two = half;
    std::vector<char> cover (20010, 0x22);
    const char head[10] { 'I', 'D', '3', 3, 0, 0, 0, 1, 28, 32 };      // 20000 in four times seven bits
    std::copy (head, head + 10, cover.begin());
    add (two, cover);
    add (two, half);
    CHECK (lengthOf (two).missing == 0);
    CHECK (lengthOf (two).samples == 2000 * 1152);

    //  And a file of sound with nothing missing, a few bytes short of a frame here and there aside.
    CHECK (lengthOf (half).missing == 0);
}

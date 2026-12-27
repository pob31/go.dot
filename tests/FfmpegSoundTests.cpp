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
    A sound only FFmpeg reads, brought into the show as a WAV - namespace
    draft 156, MC.6.

    What is pure is tested as arithmetic: which names are FFmpeg's, the name
    one lands under, what ffprobe's answer says. What needs FFmpeg runs where
    FFmpeg is found - this machine's own, or the one Go.dot fetched - and is
    passed over where it is not, which is CI until a package ships it: a
    six-channel Dolby Digital Plus stream FFmpeg itself made comes in as a
    WAV of six channels, a second long.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/audio/CompressedSound.h>
#include <wfg/engine/video/Ffmpeg.h>
#include <wfg/engine/video/FfmpegSound.h>
#include <wfg/engine/video/PipedChild.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include "TestSupport.h"

#include <memory>
#include <string>

using namespace wfg;

TEST_CASE ("ffmpeg sound: a Dolby stream's name is a compressed sound FFmpeg reads, and lands under its WAV's name")
{
    for (const auto* name : { "bed.ec3", "BED.EAC3", "film.ac3", "master.thd", "master.mlp", "master.truehd",
                              "stem.dts", "mix.mka" })
    {
        INFO (name);
        CHECK (audio::isFfmpegSound (name));
        CHECK (audio::isCompressedSound (name));
    }

    //  What JUCE's readers take is compressed, and not FFmpeg's alone; a WAV is neither.
    CHECK (audio::isCompressedSound ("song.mp3"));
    CHECK_FALSE (audio::isFfmpegSound ("song.mp3"));
    CHECK_FALSE (audio::isCompressedSound ("bed.wav"));
    CHECK_FALSE (audio::isFfmpegSound ("bed.wav"));

    CHECK (audio::playableNameFor ("C:/shows/in/bed.ec3") == "bed.wav");
    CHECK (audio::playableNameFor ("master.thd") == "master.wav");

    const auto wildcard = audio::ffmpegSoundWildcard();
    CHECK (wildcard.find (";*.ec3") != std::string::npos);
    CHECK (wildcard.find (";*.thd") != std::string::npos);
}

TEST_CASE ("ffmpeg sound: what ffprobe says of a stream is read, an Atmos one among them")
{
    /*  FFmpeg names the profile; the word Atmos in it is what is asked for.
        Such a stream's 5.1 or 7.1 presentation is the whole mix, and is what
        FFmpeg decodes (video/FfmpegSound.h). */
    const auto plus = video::ffmpeg::parseSoundProbe ("codec_name=eac3\nprofile=Dolby Digital Plus + Dolby Atmos\nchannels=6\n");
    CHECK (plus.ok);
    CHECK (plus.codec == "eac3");
    CHECK (plus.channels == 6);
    CHECK (plus.atmos);

    const auto lossless = video::ffmpeg::parseSoundProbe ("codec_name=truehd\r\nprofile=Dolby TrueHD + Dolby Atmos\r\nchannels=8\r\n");
    CHECK (lossless.ok);
    CHECK (lossless.channels == 8);
    CHECK (lossless.atmos);

    const auto plain = video::ffmpeg::parseSoundProbe ("codec_name=ac3\nprofile=unknown\nchannels=6\n");
    CHECK (plain.ok);
    CHECK_FALSE (plain.atmos);

    //  No sound stream at all: nothing is named, and it says so.
    const auto none = video::ffmpeg::parseSoundProbe ("");
    CHECK_FALSE (none.ok);
    CHECK_FALSE (none.why.empty());
}

TEST_CASE ("ffmpeg sound: a sound that did not come out whole is said, by the length the source gives (audit 2026-12-26, B37)")
{
    using namespace video::ffmpeg;

    CHECK (secondsOfClock ("01:23:45.500000000") == doctest::Approx (5025.5));
    CHECK (secondsOfClock ("N/A") == doctest::Approx (0.0));
    CHECK (secondsOfClock ("-1:00:00") == doctest::Approx (0.0));

    CHECK (parseSoundProbe ("codec_name=ac3\nchannels=6\nduration=5400.032000\n").seconds == doctest::Approx (5400.032));
    CHECK (parseSoundProbe ("codec_name=ac3\nchannels=6\nduration=N/A\nTAG:DURATION=01:30:00.032000000\n").seconds
             == doctest::Approx (5400.032));

    //  A stream with no container says no length: what ffprobe gives is a guess (audit 2026-12-27, audio-2).
    CHECK (parseSoundProbe ("codec_name=aac\nchannels=2\nduration=9131.9\nformat_name=aac\n").seconds == doctest::Approx (0.0));
    CHECK (parseSoundProbe ("codec_name=aac\nchannels=2\nduration=64.0\nformat_name=mov,mp4,m4a,3gp,3g2,mj2\n").seconds
             == doctest::Approx (64.0));

    //  A file of three seconds, opened as the show opens it.
    const auto file = juce::File::createTempFile (".wav");

    {
        std::unique_ptr<juce::OutputStream> stream { file.createOutputStream() };
        juce::WavAudioFormat format;
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (8000.0)
                                                          .withNumChannels (1).withBitsPerSample (16));
        REQUIRE (writer != nullptr);
        juce::AudioBuffer<float> quiet { 1, 24000 };
        quiet.clear();
        REQUIRE (writer->writeFromAudioSampleBuffer (quiet, 0, 24000));
    }

    const auto path = file.getFullPathName().toStdString();
    CHECK (soundShortBy (path, 3.0).empty());
    CHECK (soundShortBy (path, 4.9).empty());           // a source's rounding
    CHECK (soundShortBy (path, 0.0).empty());           // it does not say
    CHECK (soundShortBy (path, 95.0) == "only 0 min 3 s of its sound's 1 min 35 s came out");
    file.deleteFile();
    CHECK (soundShortBy (path, 95.0) == "only 0 min 0 s of its sound's 1 min 35 s came out");
}

TEST_CASE ("ffmpeg sound: where FFmpeg is found, a bare .aac that opens in silence comes in whole (audit 2026-12-27, audio-2)")
{
    const auto tools = video::ffmpeg::find();

    if (! tools.found())
        return;

    const auto folder = juce::File::createTempFile ("ffmpeg-aac");
    REQUIRE (folder.createDirectory());

    struct Tidy
    {
        juce::File folder;
        ~Tidy() { folder.deleteRecursively(); }
    } tidy { folder };

    //  Four seconds of nothing, then twenty of a sound.
    const auto stream = folder.getChildFile ("scene.aac");
    video::PipedChild maker;
    REQUIRE (maker.start ({ tools.ffmpeg, "-nostdin", "-v", "error", "-y",
                            "-f", "lavfi", "-i", "aevalsrc=if(lt(t\\,4)\\,0\\,0.5*random(0)):s=48000:d=24",
                            "-c:a", "aac", "-b:a", "192k", stream.getFullPathName().toStdString() }));
    maker.readAll();
    REQUIRE (maker.wait (60000) == 0);

    const auto target = folder.getChildFile ("scene.wav");
    const auto taken = video::ffmpeg::takeSound (tools, stream.getFullPathName().toStdString(), target.getFullPathName().toStdString());
    INFO (taken.why);
    REQUIRE (taken.ok);
    CHECK (video::ffmpeg::soundShortBy (target.getFullPathName().toStdString(), 24.0).empty());
}

TEST_CASE ("ffmpeg sound: where FFmpeg is found, a six-channel Dolby Digital Plus stream comes in as a WAV of six")
{
    const auto tools = video::ffmpeg::find();

    if (! tools.found())
        return;

    const auto folder = juce::File::createTempFile ("ffmpeg-sound");
    REQUIRE (folder.createDirectory());

    struct Tidy
    {
        juce::File folder;
        ~Tidy() { folder.deleteRecursively(); }
    } tidy { folder };

    const auto stream = folder.getChildFile ("bed.ec3");

    video::PipedChild maker;
    REQUIRE (maker.start ({ tools.ffmpeg, "-nostdin", "-v", "error", "-y",
                            "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=1",
                            "-ac", "6", "-c:a", "eac3", stream.getFullPathName().toStdString() }));
    maker.readAll();
    REQUIRE (maker.wait (60000) == 0);
    REQUIRE (stream.existsAsFile());

    const auto target = folder.getChildFile (juce::String (audio::playableNameFor (stream.getFileName().toStdString())));
    const auto brought = video::ffmpeg::bringInAsWav (stream.getFullPathName().toStdString(),
                                                      target.getFullPathName().toStdString());

    INFO (brought.why);
    REQUIRE (brought.ok);
    CHECK (brought.channels == 6);
    CHECK_FALSE (brought.atmos);
    CHECK_FALSE (brought.needsFfmpeg);

    //  A WAV the show's own readers open: six channels, about a second, nothing left beside it.
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (target) };

    REQUIRE (reader != nullptr);
    CHECK (reader->numChannels == 6u);
    CHECK (static_cast<int> (reader->sampleRate) == 48000);
    CHECK (reader->lengthInSamples > 40000);
    CHECK (reader->lengthInSamples < 60000);
    CHECK_FALSE (folder.getChildFile ("bed.wav.part").existsAsFile());
    CHECK_FALSE (folder.getChildFile ("bed.wav.err").existsAsFile());

    //  And a file that is no sound at all is refused in FFmpeg's or our own words, with nothing written.
    const auto junk = folder.getChildFile ("junk.thd");
    REQUIRE (junk.replaceWithText ("this is not a TrueHD stream"));

    const auto refused = video::ffmpeg::bringInAsWav (junk.getFullPathName().toStdString(),
                                                      folder.getChildFile ("junk.wav").getFullPathName().toStdString());
    CHECK_FALSE (refused.ok);
    CHECK_FALSE (refused.why.empty());
    CHECK_FALSE (folder.getChildFile ("junk.wav").existsAsFile());
}

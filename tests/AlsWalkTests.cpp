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

/*
    The walk (namespace draft §29.2, QH-QJ): a Live set replayed scene by
    scene and each sound flattened onto one cue.

    THE SETS HERE ARE BUILT IN CODE, one rule each, so a case reads as the
    rule it pins: a scene is a GO, a new clip stops the old one, a start before
    the file is a pre-wait, a fader's envelope is a level lane, a carrier with
    its sound folds into it and one without is a fade, a fader a hand rode is
    a DCA. The laws are the defaults (QU) - straight in decibels with Live's
    -70 floor - which is what the numbers below are worked out with.

    One case reads the hand-written session fixture end to end, and one walks
    the author's real sets when WFG_ALS_CORPUS names them, printing every GO.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/import/AlsReader.h>
#include <wfg/engine/import/AlsWalk.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace wfg;
using namespace wfg::import::als;

namespace
{
    constexpr double floorGain = 0.0003162277571;   // Live's bottom of the fader, -70 dB

    /*  A clip of a ten-second file at its own rate, at 120 BPM: two beats a
        second, beat nought the file's start. */
    Clip clipOf (const std::string& name, double fromBeat, double toBeat)
    {
        Clip clip;
        clip.name = name;
        clip.file.relativePath = "Samples/Imported/" + name + ".wav";
        clip.file.name = name + ".wav";
        clip.file.sampleRate = 48000.0;
        clip.file.frames = 480000;
        clip.loopStart = fromBeat;
        clip.loopEnd = toBeat;
        clip.warp = { { 0.0, 0.0 }, { 0.015625, 0.03125 } };
        return clip;
    }

    Envelope envelope (const std::string& trackId, Parameter what, std::vector<EnvelopePoint> points,
                       int send = -1)
    {
        Envelope out;
        out.target.trackId = trackId;
        out.target.what = what;
        out.target.sendIndex = send;
        out.points.push_back ({ -63072000.0, points.front().value });
        out.points.insert (out.points.end(), points.begin(), points.end());
        return out;
    }

    Track trackOf (const std::string& id, const std::string& name, std::size_t scenes, std::size_t returns)
    {
        Track track;
        track.id = id;
        track.name = name;
        track.monitoring = Track::Monitoring::off;
        track.output.kind = Routing::Kind::none;
        track.sends.assign (returns, floorGain);
        track.slots.resize (scenes);

        for (auto& slot : track.slots)
            slot.hasStop = false;

        return track;
    }

    /*  A set with two returns on the first two pairs - "Face" and "Loin" - and
        `scenes` scenes, all named. */
    LiveSet setOf (std::size_t scenes)
    {
        LiveSet set;
        set.tempo = 120.0;

        for (std::size_t at = 0; at < scenes; ++at)
            set.scenes.push_back ({ std::to_string (100 + at), "Q" + std::to_string (at + 1), {}, -1, false, 0.0, false, {}, false, {} });

        for (const auto& [id, name, pair] : { std::tuple<const char*, const char*, int> { "90", "A-Face", 0 },
                                              std::tuple<const char*, const char*, int> { "91", "B-Loin", 1 } })
        {
            Track ret;
            ret.id = id;
            ret.name = name;
            ret.kind = Track::Kind::returnTrack;
            ret.output.kind = Routing::Kind::external;
            ret.output.stereo = true;
            ret.output.channel = pair;
            set.returns.push_back (ret);
        }

        set.sendsPre = { false, false };
        return set;
    }

    const SendOut* sendTo (const Sound& sound, const std::string& mix)
    {
        for (const auto& send : sound.sends)
            if (send.mix == mix)
                return &send;

        return nullptr;
    }
}

TEST_CASE ("walk: the laws - Live's linear gain in decibels, its floor, and a curve thinned to its corners")
{
    Laws laws;
    CHECK (decibels (1.0, laws) == doctest::Approx (0.0));
    CHECK (decibels (0.5011872336, laws) == doctest::Approx (-6.0).epsilon (0.001));
    CHECK (decibels (floorGain, laws) == doctest::Approx (-70.0));
    CHECK (decibels (0.0, laws) == doctest::Approx (-70.0));

    /*  A ramp sampled every tenth of a second is two points; a corner stays. */
    std::vector<CurvePoint> ramp;

    for (int at = 0; at <= 40; ++at)
        ramp.push_back ({ at * 0.1, at <= 20 ? -at * 1.0 : -20.0 });

    const auto thinned = thin (ramp, 0.1);
    REQUIRE (thinned.size() == 3u);
    CHECK (thinned[1].seconds == doctest::Approx (2.0));
    CHECK (thinned[1].db == doctest::Approx (-20.0));
}

TEST_CASE ("walk: a scene that launches a clip is a GO, an empty one is not, and a stop button stops it")
{
    auto set = setOf (3);
    auto source = trackOf ("1", "1", 3, 2);
    source.sends[0] = 0.5011872336;                   // -6 dB to the face
    source.slots[0].clip = clipOf ("rain", 0.0, 16.0);
    source.slots[2].hasStop = true;
    set.tracks.push_back (source);

    const auto walked = walk (set);

    /*  The middle scene does nothing: no GO, and the numbers run on. */
    REQUIRE (walked.steps.size() == 2u);
    CHECK (walked.steps[0].number == 1);
    CHECK (walked.steps[0].name == "Q1");
    CHECK (walked.steps[1].number == 2);
    CHECK (walked.steps[1].scene == 2);

    REQUIRE (walked.steps[0].sounds.size() == 1u);
    const auto& sound = walked.steps[0].sounds[0];
    CHECK (sound.key == "sound:100:1");
    CHECK (sound.name == "rain");
    CHECK (sound.in == doctest::Approx (0.0));
    CHECK (sound.out == doctest::Approx (8.0));
    CHECK (sound.preWait == doctest::Approx (0.0));
    CHECK (sound.rate == doctest::Approx (1.0));
    CHECK (sound.levelDb == doctest::Approx (0.0));
    CHECK (sound.levelLane.empty());

    /*  ONE SEND, the face's; the distant speakers' sits at the bottom of its
        fader and carries nothing. */
    REQUIRE (sound.sends.size() == 1u);
    CHECK (sound.sends[0].mix == "return:0");
    CHECK (sound.sends[0].levelDb == doctest::Approx (-6.0).epsilon (0.001));
    CHECK (sound.sends[0].on);
    CHECK (sound.sends[0].lane.empty());

    REQUIRE (walked.steps[1].stops.size() == 1u);
    CHECK (walked.steps[1].stops[0].target == sound.key);

    /*  The mixes, named without Live's letters, on the pairs they were patched to. */
    REQUIRE (walked.mixes.size() >= 2u);
    CHECK (walked.mixes[0].name == "Face");
    CHECK (walked.mixes[0].pair == 0);
    CHECK (walked.mixes[1].name == "Loin");
    CHECK_FALSE (walked.mixes[1].aux);
}

TEST_CASE ("walk: a new clip on a track stops the one it replaces, in the same GO")
{
    auto set = setOf (2);
    auto source = trackOf ("1", "1", 2, 2);
    source.sends[0] = 1.0;
    source.slots[0].clip = clipOf ("first", 0.0, 8.0);
    source.slots[1].clip = clipOf ("second", 0.0, 8.0);
    set.tracks.push_back (source);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    REQUIRE (walked.steps[1].stops.size() == 1u);
    CHECK (walked.steps[1].stops[0].target == walked.steps[0].sounds[0].key);
    REQUIRE (walked.steps[1].sounds.size() == 1u);
    CHECK (walked.steps[1].sounds[0].name == "second");
}

TEST_CASE ("walk: a start before the file is a pre-wait, a loop a second range, a stretch a speed")
{
    auto set = setOf (3);
    auto source = trackOf ("1", "1", 3, 2);
    source.sends[0] = 1.0;

    /*  THE FILE'S BEAT NOUGHT A QUARTER OF A SECOND IN, the clip starting two
        beats - a second - before it: three quarters of a second of silence. */
    auto early = clipOf ("early", -2.0, 16.0);
    early.warp = { { 0.25, 0.0 }, { 0.265625, 0.03125 } };
    source.slots[0].clip = early;

    /*  PLAYED FROM THE TOP, THEN ROUND BEATS 8 TO 24 FOR EVER. */
    auto looped = clipOf ("looped", 8.0, 24.0);
    looped.loopOn = true;
    looped.startRelative = -8.0;
    source.slots[1].clip = looped;

    /*  ONE BEAT A SECOND OF THE FILE, played at two beats a second: twice its
        speed, its pitch held. */
    auto stretched = clipOf ("stretched", 0.0, 16.0);
    stretched.warp = { { 0.0, 0.0 }, { 10.0, 10.0 } };
    source.slots[2].clip = stretched;
    set.tracks.push_back (source);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);

    const auto& first = walked.steps[0].sounds.at (0);
    CHECK (first.preWait == doctest::Approx (0.75));
    CHECK (first.in == doctest::Approx (0.0));
    CHECK (first.out == doctest::Approx (8.25));

    const auto& second = walked.steps[1].sounds.at (0);
    CHECK (second.loops);
    CHECK (second.in == doctest::Approx (0.0));
    CHECK (second.loopIn == doctest::Approx (4.0));
    CHECK (second.loopOut == doctest::Approx (10.0));   // beat 24 is past the file's ten seconds

    const auto& third = walked.steps[2].sounds.at (0);
    CHECK (third.rate == doctest::Approx (2.0));
    CHECK (third.timestretch);
}

TEST_CASE ("walk: an unwarped clip's loop points are seconds of the file, and it plays at its own speed (namespace draft §121, BDQ)")
{
    auto set = setOf (2);
    auto source = trackOf ("1", "1", 2, 2);
    source.sends[0] = 1.0;

    /*  SIX SECONDS OF THE FILE, Live spelling an unwarped clip's loop points as
        seconds; the markers' slope - the clip's own 120 BPM - makes them the
        twelve beats its envelopes would be drawn in. Read as beats they were
        three seconds, which is how the Sturbzep organ was cut at 2:57 of 6:42. */
    auto plain = clipOf ("plain", 0.0, 6.0);
    plain.warped = false;
    source.slots[0].clip = plain;

    /*  LOOPED, THE SAME: from the top, then round seconds two to six. */
    auto looped = clipOf ("looped", 2.0, 6.0);
    looped.warped = false;
    looped.loopOn = true;
    looped.startRelative = -2.0;
    source.slots[1].clip = looped;
    set.tracks.push_back (source);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);

    const auto& first = walked.steps[0].sounds.at (0);
    CHECK (first.in == doctest::Approx (0.0));
    CHECK (first.out == doctest::Approx (6.0));
    CHECK (first.rate == doctest::Approx (1.0));
    CHECK (first.beatsPerFileSecond == doctest::Approx (0.0));

    const auto& second = walked.steps[1].sounds.at (0);
    CHECK (second.loops);
    CHECK (second.in == doctest::Approx (0.0));
    CHECK (second.loopIn == doctest::Approx (2.0));
    CHECK (second.loopOut == doctest::Approx (6.0));
}

TEST_CASE ("walk: a scene's tempo holds from there on, and re-stretches a warped sound still playing (namespace draft §121, BDR)")
{
    auto set = setOf (3);
    set.scenes[1].tempoEnabled = true;
    set.scenes[1].tempo = 60.0;

    auto one = trackOf ("1", "1", 3, 2);
    one.sends[0] = 1.0;
    one.slots[0].clip = clipOf ("held", 0.0, 16.0);      // launched at the set's 120: its own speed

    auto two = trackOf ("2", "2", 3, 2);
    two.sends[0] = 1.0;
    two.slots[1].clip = clipOf ("later", 0.0, 16.0);     // launched at 60: half its speed
    two.slots[2].clip = clipOf ("third", 0.0, 16.0);     // the third scene sets no tempo: still 60
    set.tracks.push_back (one);
    set.tracks.push_back (two);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);
    CHECK (walked.steps[0].sounds.at (0).rate == doctest::Approx (1.0));

    /*  THE SECOND GO: its own sound at half speed, and "held", still playing,
        re-stretched to half by a speed fade (BDR). */
    const auto& second = walked.steps[1];
    CHECK (second.sounds.at (0).rate == doctest::Approx (0.5));
    REQUIRE (second.fades.size() == 1u);
    CHECK (second.fades[0].target == walked.steps[0].sounds[0].key);
    REQUIRE (second.fades[0].rate.has_value());
    CHECK (*second.fades[0].rate == doctest::Approx (0.5));
    CHECK (second.fades[0].duration > 0.0);

    CHECK (walked.steps[2].sounds.at (0).rate == doctest::Approx (0.5));
    CHECK (walked.steps[2].fades.empty());

    CHECK (std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.text.find ("re-stretches it") != std::string::npos;
    }));
}

TEST_CASE ("walk: a live input is a mic cue fired in the first GO, and a clip launched on it later is a fade on it (namespace draft §121, BDU)")
{
    auto set = setOf (3);

    /*  "VOIX": monitoring In on the interface's fourth input, -6 dB, sent to
        Face at 0 dB; no clip in the first scene, a carrier clip in the second
        that brings its fader to the bottom over ten beats. */
    auto voice = trackOf ("7", "Voix", 3, 2);
    voice.monitoring = Track::Monitoring::in;
    voice.input.kind = Routing::Kind::external;
    voice.input.stereo = false;
    voice.input.channel = 3;
    voice.volume = 0.5011872336;
    voice.sends[0] = 1.0;

    auto down = clipOf ("down", 0.0, 10.0);
    down.envelopes.push_back (envelope ("7", Parameter::volume, { { 0.0, 0.5011872336 }, { 10.0, floorGain } }));
    voice.slots[1].clip = down;

    auto source = trackOf ("1", "1", 3, 2);
    source.sends[0] = 1.0;
    source.slots[0].clip = clipOf ("rain", 0.0, 16.0);
    source.slots[2].clip = clipOf ("wind", 0.0, 16.0);
    set.tracks = { voice, source };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);

    /*  THE FIRST GO: the rain, and the voice fired beside it. */
    const auto& first = walked.steps[0];
    REQUIRE (first.sounds.size() == 2u);
    const auto live = std::find_if (first.sounds.begin(), first.sounds.end(), [] (const Sound& one) { return one.live; });
    REQUIRE (live != first.sounds.end());
    CHECK (live->key == "live:7");
    CHECK (live->name == "Voix");
    CHECK (live->inputChannel == 3);
    CHECK_FALSE (live->inputStereo);
    CHECK (live->levelDb == doctest::Approx (-6.0).epsilon (0.001));
    REQUIRE (sendTo (*live, "return:0") != nullptr);
    CHECK (sendTo (*live, "return:0")->levelDb == doctest::Approx (0.0));
    CHECK (live->file.name.empty());

    /*  THE SECOND: its carrier clip a fade on the mic cue, to silence. */
    const auto& second = walked.steps[1];
    CHECK (second.sounds.empty());
    REQUIRE (second.fades.size() == 1u);
    CHECK (second.fades[0].target == "live:7");
    CHECK (second.fades[0].stopWhenDone);
    CHECK (second.fades[0].duration == doctest::Approx (5.0));

    /*  THE THIRD: the wind alone - the voice is running already. */
    const auto& third = walked.steps[2];
    REQUIRE (third.sounds.size() == 1u);
    CHECK_FALSE (third.sounds[0].live);

    CHECK (std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.text.find ("a mic cue, fired here") != std::string::npos;
    }));
}

namespace
{
    /*  A MIDI TRACK on the IAC bus, channel 7, `scenes` empty slots. */
    Track midiTrackOf (const std::string& id, std::size_t scenes)
    {
        Track track;
        track.id = id;
        track.name = "IAC";
        track.kind = Track::Kind::midi;
        track.midiOut = { "IAC MIDI (Bus 1)", 7 };
        track.slots.resize (scenes);

        for (auto& slot : track.slots)
            slot.hasStop = false;

        return track;
    }

    /*  A MIDI CLIP of `beats`, one controller curve on it. */
    Clip midiClipOf (const std::string& name, const std::string& trackId, int controller, std::vector<EnvelopePoint> points,
                     double beats = 8.0)
    {
        Clip clip;
        clip.name = name;
        clip.midi = true;
        clip.loopStart = 0.0;
        clip.loopEnd = beats;

        Envelope curve;
        curve.target.trackId = trackId;
        curve.target.what = Parameter::controller;
        curve.target.path = std::to_string (controller);
        curve.points.push_back ({ -63072000.0, points.front().value });
        curve.points.insert (curve.points.end(), points.begin(), points.end());
        clip.envelopes.push_back (curve);
        return clip;
    }

    Mapping mappingOf (int controller, const std::string& trackId, Parameter what)
    {
        Mapping mapping;
        mapping.channel = 7;
        mapping.number = controller;
        mapping.target.trackId = trackId;
        mapping.target.what = what;
        mapping.rangeMin = what == Parameter::active ? 0.0 : floorGain;
        mapping.rangeMax = what == Parameter::volume ? 1.99526238 : 1.0;
        return mapping;
    }
}

TEST_CASE ("walk: a MIDI clip's controller curve on a mapped fader is a fade on the sound, its value held, and the mapping no hand (namespace draft §121, BDV, BDW, BDY)")
{
    auto set = setOf (3);
    auto source = trackOf ("1", "1", 3, 2);
    source.sends[0] = 1.0;
    source.volume = 0.5011872336;       // saved at -6 dB
    source.slots[0].clip = clipOf ("rain", 0.0, 16.0);
    source.slots[2].clip = clipOf ("wind", 0.0, 16.0);

    /*  THE SECOND SCENE: controller 11 from nought to 109 over eight beats -
        the fader of track 1 from the bottom to 0 dB along the provisional law. */
    auto iac = midiTrackOf ("50", 3);
    iac.slots[1].clip = midiClipOf ("Fade", "50", 11, { { 0.0, 0.0 }, { 8.0, 109.0 } });

    set.tracks = { source, iac };
    set.mappings = { mappingOf (11, "1", Parameter::volume) };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);

    const auto& rain = walked.steps[0].sounds.at (0);
    CHECK (rain.levelDb == doctest::Approx (-6.0).epsilon (0.001));

    REQUIRE (walked.steps[1].fades.size() == 1u);
    const auto& fade = walked.steps[1].fades[0];
    CHECK (fade.target == rain.key);
    CHECK (fade.duration == doctest::Approx (4.0));
    REQUIRE (fade.points.size() >= 2u);
    CHECK (fade.points.front().db <= -70.0);
    CHECK (fade.points.back().db == doctest::Approx (0.0).epsilon (0.01));
    CHECK (fade.levelDb == doctest::Approx (0.0).epsilon (0.01));
    CHECK_FALSE (fade.stopWhenDone);

    /*  HELD: the wind, launched in the third scene, plays at where the clip
        left the fader - 0 dB - and not at the set's saved value. */
    CHECK (walked.steps[2].sounds.at (0).levelDb == doctest::Approx (0.0).epsilon (0.01));

    /*  NO HAND, NO DCA: a row of its own instead. */
    CHECK (walked.dcas.empty());
    CHECK (walked.hands.empty());
    REQUIRE (walked.clipFed.size() == 1u);
    CHECK (walked.clipFed[0].control == "CC 11, channel 7");
    CHECK (walked.clipFed[0].goDot.find ("fade") != std::string::npos);

    CHECK (std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.kind == Note::Kind::approximated && note.text.find ("controller law") != std::string::npos;
    }));
    CHECK (std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.text.find ("loopback") != std::string::npos;
    }));
}

TEST_CASE ("walk: a MIDI clip on a group's fader reaches every sound under it, a switch mutes and unmutes, and a controller mapped nowhere is a MIDI cue (namespace draft §121, BDV)")
{
    auto set = setOf (4);

    Track master;
    master.id = "99";
    master.name = "Master";
    master.kind = Track::Kind::master;
    master.output.kind = Routing::Kind::external;
    master.output.stereo = true;
    master.output.channel = 2;
    set.master = master;

    /*  TWO TRACKS IN A GROUP that goes to the master. */
    auto band = trackOf ("G", "Band", 4, 2);
    band.kind = Track::Kind::group;
    band.output.kind = Routing::Kind::master;

    auto brass = trackOf ("1", "Brass", 4, 2);
    brass.groupId = "G";
    brass.output.kind = Routing::Kind::group;
    brass.slots[0].clip = clipOf ("brass", 0.0, 32.0);

    auto drums = trackOf ("2", "Drums", 4, 2);
    drums.groupId = "G";
    drums.output.kind = Routing::Kind::group;
    drums.slots[0].clip = clipOf ("drums", 0.0, 32.0);

    auto iac = midiTrackOf ("50", 4);
    iac.slots[1].clip = midiClipOf ("Band down", "50", 2, { { 0.0, 109.0 }, { 4.0, 0.0 } }, 4.0);
    iac.slots[2].clip = midiClipOf ("Brass off", "50", 16, { { 0.0, 0.0 } }, 1.0);
    auto last = midiClipOf ("Brass on", "50", 16, { { 0.0, 127.0 } }, 1.0);
    last.envelopes.push_back (midiClipOf ("x", "50", 99, { { 0.0, 64.0 } }, 1.0).envelopes.front());
    iac.slots[3].clip = last;

    set.tracks = { band, brass, drums, iac };
    set.mappings = { mappingOf (2, "G", Parameter::volume), mappingOf (16, "1", Parameter::active) };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 4u);
    REQUIRE (walked.steps[0].sounds.size() == 2u);
    const auto brassKey = walked.steps[0].sounds[0].key;
    const auto brassLevel = walked.steps[0].sounds[0].levelDb;

    /*  THE GROUP'S FADER TO THE BOTTOM: a fade on each, to silence and stopped. */
    const auto& down = walked.steps[1].fades;
    REQUIRE (down.size() == 2u);
    CHECK (down[0].key != down[1].key);
    CHECK (down[0].stopWhenDone);
    CHECK (down[1].stopWhenDone);
    CHECK (down[0].duration == doctest::Approx (2.0));

    /*  THE BRASS SWITCHED OFF: faded to silence and kept running; on again:
        faded back to where it was - which, the group's fader left at the bottom
        by the scene before, is silence, as it is in Live (2026-12-04: it went
        back to the cue's first level, whatever had moved it since). */
    REQUIRE (walked.steps[2].fades.size() == 1u);
    const auto& mute = walked.steps[2].fades[0];
    CHECK (mute.target == brassKey);
    CHECK (mute.levelDb == doctest::Approx (-120.0));
    CHECK (mute.points.empty());
    CHECK_FALSE (mute.stopWhenDone);
    CHECK (mute.name.rfind ("Mute", 0) == 0u);

    REQUIRE (walked.steps[3].fades.size() == 1u);
    const auto& unmute = walked.steps[3].fades[0];
    CHECK (unmute.target == brassKey);
    CHECK (brassLevel > -60.0);
    CHECK (unmute.levelDb == doctest::Approx (-120.0));
    CHECK (unmute.name.rfind ("Unmute", 0) == 0u);

    /*  CONTROLLER 99 LANDS ON NOTHING: sent out as a MIDI cue, once, at 64. */
    REQUIRE (walked.steps[3].midi.size() == 1u);
    const auto& sent = walked.steps[3].midi[0];
    CHECK (sent.port == "IAC MIDI (Bus 1)");
    CHECK (sent.channel == 7);
    CHECK (sent.controller == 99);
    CHECK (sent.from == 64);
    CHECK (sent.to == 64);
    CHECK (sent.seconds == doctest::Approx (0.0));

    CHECK (walked.dcas.empty());
    CHECK (walked.clipFed.size() == 2u);
}

TEST_CASE ("walk: a live input saved switched off is fired by the MIDI clip that switches it on, and muted by the one that switches it off (namespace draft §121, BDU, BDV)")
{
    auto set = setOf (3);

    auto voice = trackOf ("7", "Voix", 3, 2);
    voice.monitoring = Track::Monitoring::in;
    voice.input.kind = Routing::Kind::external;
    voice.input.channel = 3;
    voice.sends[0] = 1.0;
    voice.active = false;

    auto source = trackOf ("1", "1", 3, 2);
    source.sends[0] = 1.0;
    source.slots[0].clip = clipOf ("rain", 0.0, 16.0);

    auto iac = midiTrackOf ("50", 3);
    iac.slots[1].clip = midiClipOf ("Voice on", "50", 16, { { 0.0, 127.0 } }, 1.0);
    iac.slots[2].clip = midiClipOf ("Voice off", "50", 16, { { 0.0, 0.0 } }, 1.0);

    set.tracks = { voice, source, iac };
    set.mappings = { mappingOf (16, "7", Parameter::active) };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);

    //  Off at the first GO: not fired.
    CHECK (walked.steps[0].sounds.size() == 1u);
    CHECK_FALSE (walked.steps[0].sounds[0].live);

    //  Switched on: fired here, nothing to fade yet.
    REQUIRE (walked.steps[1].sounds.size() == 1u);
    CHECK (walked.steps[1].sounds[0].live);
    CHECK (walked.steps[1].sounds[0].key == "live:7");
    CHECK (walked.steps[1].fades.empty());

    //  Switched off: muted, kept running.
    REQUIRE (walked.steps[2].fades.size() == 1u);
    CHECK (walked.steps[2].fades[0].target == "live:7");
    CHECK (walked.steps[2].fades[0].levelDb == doctest::Approx (-120.0));
    CHECK_FALSE (walked.steps[2].fades[0].stopWhenDone);

    CHECK (std::none_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.text.find ("no mic cue is made") != std::string::npos;
    }));
}

TEST_CASE ("walk: the hands table says what fires a scene and what switches a track, and a Max for Live device is said by name (namespace draft §121, BEA)")
{
    auto xml = juce::File { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) }
                   .getChildFile ("als").getChildFile ("session.als.xml").loadFileAsString().toStdString();

    const auto insert = [&xml] (const std::string& before, const std::string& text)
    {
        const auto at = xml.find (before);
        REQUIRE (at != std::string::npos);
        xml.insert (at + before.size(), text);
    };

    insert ("<Speaker>", R"(<KeyMidi><IsNote Value="false" /><Channel Value="6" /><NoteOrController Value="20" /></KeyMidi>)");
    insert ("<Scene Id=\"37\">", R"(<KeyMidi><IsNote Value="true" /><Channel Value="8" /><NoteOrController Value="4" /></KeyMidi>)");
    insert ("<Scene Id=\"44\">", R"(<KeyMidi><IsNote Value="true" /><Channel Value="8" /><NoteOrController Value="5" /></KeyMidi>)");

    const auto reverb = xml.find ("<Reverb Id=\"1\">");
    REQUIRE (reverb != std::string::npos);
    xml.insert (reverb, R"(<MxDeviceAudioEffect Id="5"><On><Manual Value="true" /></On><PatchSlot><Value><MxDPatchRef><FileRef>
        <RelativePath Value="Presets/Audio Effects/Max Audio Effect/Pause.amxd" /></FileRef></MxDPatchRef></Value></PatchSlot></MxDeviceAudioEffect>)");

    const auto read = readSetXml (xml);
    REQUIRE (read.set.has_value());

    WalkOptions options;
    options.scenes = { 0, 1 };      // the third scene left out
    const auto walked = walk (*read.set, options);

    const auto row = [&walked] (const std::string& moved) -> const Hand*
    {
        for (const auto& hand : walked.hands)
            if (hand.moved.find (moved) != std::string::npos)
                return &hand;

        return nullptr;
    };

    const auto* activator = row ("track activator of \"1\"");
    REQUIRE (activator != nullptr);
    CHECK (activator->control == "CC 20, channel 7");

    const auto* first = row ("launches scene 1 \"top start\"");
    REQUIRE (first != nullptr);
    CHECK (first->control == "note 4, channel 9");
    CHECK (first->goDot.find ("a GO from cue 1") != std::string::npos);

    const auto* third = row ("launches scene 3");
    REQUIRE (third != nullptr);
    CHECK (third->goDot.find ("not imported") != std::string::npos);

    CHECK (std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.kind == Note::Kind::dropped && note.text.find ("Pause.amxd") != std::string::npos;
    }));
}

TEST_CASE ("walk: Live's launch quantisation is the cue's quantise - the set's for a clip at Global - and a scene's tempo its GO's tempo cue (namespace draft §121, BDZ)")
{
    auto set = setOf (3);
    set.globalQuantisation = 4;          // one bar
    set.scenes[1].tempoEnabled = true;
    set.scenes[1].tempo = 90.0;

    auto source = trackOf ("1", "1", 3, 2);
    source.sends[0] = 1.0;

    auto global = clipOf ("global", 0.0, 8.0);
    global.quantisation = 0;             // Global: the set's bar
    source.slots[0].clip = global;

    auto quarter = clipOf ("quarter", 0.0, 8.0);
    quarter.quantisation = 8;            // a quarter note: a beat
    source.slots[1].clip = quarter;

    auto half = clipOf ("half", 0.0, 8.0);
    half.quantisation = 6;               // a half: a beat, said
    source.slots[2].clip = half;
    set.tracks.push_back (source);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);
    CHECK (walked.steps[0].sounds.at (0).quantise == "bar");
    CHECK (walked.steps[0].tempo == doctest::Approx (0.0));
    CHECK (walked.steps[1].sounds.at (0).quantise == "beat");
    CHECK (walked.steps[1].tempo == doctest::Approx (90.0));
    CHECK (walked.steps[2].sounds.at (0).quantise == "beat");

    CHECK (std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.kind == Note::Kind::approximated && note.text.find ("finer than a beat") != std::string::npos;
    }));

    //  A set at None, a clip at None: no grid.
    set.globalQuantisation = 0;
    set.tracks[0].slots[1].clip->quantisation = 1;
    const auto plain = walk (set);
    CHECK (plain.steps[0].sounds.at (0).quantise.empty());
    CHECK (plain.steps[1].sounds.at (0).quantise.empty());
}

TEST_CASE ("walk: Live's time signature is a bar of whole beats - the set's for the show, a scene's on its GO's tempo cue (namespace draft §121, BEG)")
{
    //  Live's number: the numerator less one, plus 99 a power of two in the denominator.
    CHECK (timeSignatureOf (201) == TimeSignature { 4, 4 });
    CHECK (timeSignatureOf (200) == TimeSignature { 3, 4 });
    CHECK (timeSignatureOf (302) == TimeSignature { 6, 8 });
    CHECK (timeSignatureOf (-1) == TimeSignature { 4, 4 });
    CHECK (wholeBeatsPerBar ({ 6, 8 }) == 3);
    CHECK (wholeBeatsPerBar ({ 7, 8 }) == 4);

    auto set = setOf (3);
    set.timeSignature = { 3, 4 };
    set.scenes[1].timeSignatureEnabled = true;
    set.scenes[1].timeSignature = { 7, 8 };          // three and a half beats: four, said
    set.scenes[2].timeSignatureEnabled = true;
    set.scenes[2].timeSignature = { 7, 8 };          // the same again: nothing new

    auto source = trackOf ("1", "1", 3, 2);
    source.sends[0] = 1.0;
    source.slots[0].clip = clipOf ("one", 0.0, 8.0);
    source.slots[1].clip = clipOf ("two", 0.0, 8.0);
    source.slots[2].clip = clipOf ("three", 0.0, 8.0);
    set.tracks.push_back (source);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);
    CHECK (walked.steps[0].beatsPerBar == 0);
    CHECK (walked.steps[1].beatsPerBar == 4);
    CHECK (walked.steps[2].beatsPerBar == 0);

    CHECK (std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.kind == Note::Kind::approximated && note.text.find ("7/8") != std::string::npos;
    }));

    /*  A SCENE THAT ONLY CHANGES THE BAR is a GO of its tempo cue. */
    auto barOnly = setOf (2);
    barOnly.scenes[1].timeSignatureEnabled = true;
    barOnly.scenes[1].timeSignature = { 3, 4 };
    auto lone = trackOf ("1", "1", 2, 2);
    lone.sends[0] = 1.0;
    lone.slots[0].clip = clipOf ("one", 0.0, 8.0);
    barOnly.tracks.push_back (lone);

    const auto twice = walk (barOnly);
    REQUIRE (twice.steps.size() == 2u);
    CHECK (twice.steps[1].empty());
    CHECK (twice.steps[1].beatsPerBar == 3);
}

TEST_CASE ("walk: a track wired straight to the interface is a direct out, and a return on channels another holds is an aux into it (namespace draft §121, BDS, BDT)")
{
    auto set = setOf (1);   // Face on pair 0 (channels 0/1), Loin on pair 1 (2/3)

    /*  TWO MORE RETURNS ON CHANNELS FACE HOLDS: "Side", mono on channel 1 - the
        right of Face's pair - and "Twin", a second stereo on pair 0. The owner
        is the widest, then the first in Live's order: Face. */
    Track side;
    side.id = "92";
    side.name = "C-Side";
    side.kind = Track::Kind::returnTrack;
    side.output.kind = Routing::Kind::external;
    side.output.stereo = false;
    side.output.channel = 1;
    set.returns.push_back (side);

    Track twin;
    twin.id = "93";
    twin.name = "D-Twin";
    twin.kind = Track::Kind::returnTrack;
    twin.output.kind = Routing::Kind::external;
    twin.output.stereo = true;
    twin.output.channel = 0;
    set.returns.push_back (twin);
    set.sendsPre = { false, false, false, false };

    for (auto& ret : set.returns)
        ret.sends.assign (4, floorGain);

    /*  THE SOURCE: sent to Face, and wired straight to the interface's sixth
        channel as well. */
    auto source = trackOf ("1", "1", 1, 4);
    source.sends[0] = 1.0;
    source.output.kind = Routing::Kind::external;
    source.output.stereo = false;
    source.output.channel = 5;
    source.slots[0].clip = clipOf ("one", 0.0, 16.0);
    set.tracks.push_back (source);

    const auto walked = walk (set);

    const auto mixNamed = [&walked] (const std::string& key) -> const Mix*
    {
        for (const auto& mix : walked.mixes)
            if (mix.key == key)
                return &mix;

        return nullptr;
    };

    const auto* direct = mixNamed ("direct:1");
    REQUIRE (direct != nullptr);
    CHECK (direct->direct);
    CHECK (direct->pair == 5);
    CHECK (direct->mono);
    CHECK (direct->name == "1");

    const auto* face = mixNamed ("return:0");
    REQUIRE (face != nullptr);
    CHECK_FALSE (face->aux);
    CHECK (face->pair == 0);

    const auto* sideMix = mixNamed ("return:2");
    REQUIRE (sideMix != nullptr);
    CHECK (sideMix->aux);
    CHECK (sideMix->pair < 0);
    CHECK (sideMix->mono);
    REQUIRE (sideMix->sends.size() == 1u);
    CHECK (sideMix->sends[0].mix == "return:0");
    CHECK (sideMix->sends[0].levelDb == doctest::Approx (0.0));
    REQUIRE (sideMix->sends[0].pan.has_value());
    CHECK (*sideMix->sends[0].pan == doctest::Approx (1.0));

    const auto* twinMix = mixNamed ("return:3");
    REQUIRE (twinMix != nullptr);
    CHECK (twinMix->aux);
    CHECK (twinMix->pair < 0);
    REQUIRE (twinMix->sends.size() == 1u);
    CHECK (twinMix->sends[0].mix == "return:0");
    CHECK_FALSE (twinMix->sends[0].pan.has_value());

    /*  THE SOUND: its send to Face, and its direct out - not a send. */
    REQUIRE (walked.steps.size() == 1u);
    const auto& sound = walked.steps[0].sounds.at (0);
    CHECK (sound.directOut == "direct:1");
    CHECK (sendTo (sound, "return:0") != nullptr);
    CHECK (sendTo (sound, "direct:1") == nullptr);

    CHECK (std::none_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.text.find ("straight to the interface") != std::string::npos;
    }));
}

TEST_CASE ("walk: a fader's envelope is the level lane over the file, and a send's a send lane")
{
    auto set = setOf (1);
    auto source = trackOf ("1", "1", 1, 2);
    source.sends[0] = 1.0;
    source.sends[1] = 1.0;

    auto clip = clipOf ("rain", 0.0, 16.0);
    clip.gain = 0.5011872336;                                       // -6 dB on the clip itself

    /*  The fader up from -20 to unity over the first four seconds. */
    clip.envelopes.push_back (envelope ("1", Parameter::volume, { { 0.0, 0.1 }, { 8.0, 1.0 } }));

    /*  The distant speakers taken out over the first two. */
    clip.envelopes.push_back (envelope ("1", Parameter::send, { { 0.0, 1.0 }, { 4.0, floorGain } }, 1));
    source.slots[0].clip = clip;
    set.tracks.push_back (source);

    const auto walked = walk (set);
    const auto& sound = walked.steps.at (0).sounds.at (0);

    /*  THE CLIP'S GAIN IS THE CUE'S LEVEL, the fader the lane over it. */
    CHECK (sound.levelDb == doctest::Approx (-6.0).epsilon (0.001));
    REQUIRE (sound.levelLane.size() >= 2u);
    CHECK (sound.levelLane.front().seconds == doctest::Approx (0.0));
    CHECK (sound.levelLane.front().db == doctest::Approx (-20.0));

    const auto unity = std::find_if (sound.levelLane.begin(), sound.levelLane.end(),
                                     [] (const CurvePoint& point) { return point.db > -0.05; });
    REQUIRE (unity != sound.levelLane.end());
    CHECK (unity->seconds == doctest::Approx (4.0).epsilon (0.01));

    /*  The face's send untouched; the distant speakers' a lane down to the
        bottom of the fader in two seconds, and silence after. */
    const auto* face = sendTo (sound, "return:0");
    REQUIRE (face != nullptr);
    CHECK (face->lane.empty());
    CHECK (face->levelDb == doctest::Approx (0.0));

    const auto* far = sendTo (sound, "return:1");
    REQUIRE (far != nullptr);
    REQUIRE (far->lane.size() >= 2u);
    CHECK (far->lane.front().db == doctest::Approx (0.0));
    CHECK (far->lane.back().db == doctest::Approx (-120.0));

    const auto bottom = std::find_if (far->lane.begin(), far->lane.end(),
                                      [] (const CurvePoint& point) { return point.db <= -69.9; });
    REQUIRE (bottom != far->lane.end());
    CHECK (bottom->seconds == doctest::Approx (2.0).epsilon (0.01));
}

TEST_CASE ("walk: a carrier launched with its sound folds into it, and one launched alone is a fade")
{
    /*  LAZZI'S PATTERN: "5" plays the sound and sends nowhere itself; it goes
        into "5 track in", which listens with its monitoring In and sends to the
        face. The carrier's clip is silent; its envelope moves "5 track in". */
    auto set = setOf (2);

    auto source = trackOf ("5", "5", 2, 2);
    source.output.kind = Routing::Kind::track;
    source.output.trackId = "6";
    source.slots[0].clip = clipOf ("song", 0.0, 16.0);

    auto carrier = trackOf ("6", "5 track in", 2, 2);
    carrier.monitoring = Track::Monitoring::in;
    carrier.input.kind = Routing::Kind::track;
    carrier.input.trackId = "5";
    carrier.sends[0] = 1.0;

    auto with = clipOf ("song", 0.0, 16.0);
    with.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 0.8912509 } }));   // -1 dB
    carrier.slots[0].clip = with;

    auto alone = clipOf ("song", 0.0, 20.0);
    alone.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 0.8912509 }, { 10.0, floorGain } }));
    carrier.slots[1].clip = alone;

    set.tracks.push_back (source);
    set.tracks.push_back (carrier);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);

    /*  FOLDED: one cue, the carrier's -1 dB on its level - every path that is
        heard crosses "5 track in"'s fader - and a send to the face. */
    REQUIRE (walked.steps[0].sounds.size() == 1u);
    CHECK (walked.steps[0].fades.empty());
    const auto& sound = walked.steps[0].sounds[0];
    CHECK (sound.levelDb == doctest::Approx (-1.0).epsilon (0.01));
    REQUIRE (sound.sends.size() == 1u);
    CHECK (sound.sends[0].mix == "return:0");
    CHECK (sound.sends[0].levelDb == doctest::Approx (0.0));

    /*  ALONE: a fade on that cue, five seconds down to silence, stopping it. */
    CHECK (walked.steps[1].sounds.empty());
    REQUIRE (walked.steps[1].fades.size() == 1u);
    const auto& fade = walked.steps[1].fades[0];
    CHECK (fade.target == sound.key);
    CHECK (fade.duration == doctest::Approx (5.0));
    CHECK (fade.stopWhenDone);
    CHECK (fade.levelDb == doctest::Approx (-120.0));
    REQUIRE (fade.points.size() >= 2u);
    CHECK (fade.points.front().seconds == doctest::Approx (0.0));
    CHECK (fade.points.front().db == doctest::Approx (-1.0).epsilon (0.01));
    CHECK (fade.points.back().seconds == doctest::Approx (1.0));
}

namespace
{
    constexpr double minus6 = 0.5011872336;
    constexpr double minus12 = 0.2511886432;

    /*  LAZZI'S PAIR over `scenes` scenes: "5" plays and goes into "5 track in",
        which listens with its monitoring In and sends to the face. */
    std::pair<Track, Track> pairOf (std::size_t scenes)
    {
        auto source = trackOf ("5", "5", scenes, 2);
        source.output.kind = Routing::Kind::track;
        source.output.trackId = "6";

        auto carrier = trackOf ("6", "5 track in", scenes, 2);
        carrier.monitoring = Track::Monitoring::in;
        carrier.input.kind = Routing::Kind::track;
        carrier.input.trackId = "5";
        carrier.sends[0] = 1.0;
        return { source, carrier };
    }
}

TEST_CASE ("walk: a step at a clip's first beat is the value after it, and a second fade starts where the first left the sound (2PF, 2026-12-04)")
{
    /*  A set lent to the author (2PF), scene 5: a carrier drawn "+6 dB, then straight down
        to the floor" at its first beat, silent for a while, then up. Live plays
        the floor from that beat on; the lane opened at +6 dB and sloped down to
        it. And scenes 5 and 6 on the drone of scene 4: one carrier takes it 6 dB
        down, the next 6 more - the second fade began back at the cue's level. */
    auto set = setOf (4);
    auto [source, carrier] = pairOf (4);

    source.slots[0].clip = clipOf ("song", 0.0, 16.0);

    auto with = clipOf ("IN", 0.0, 16.0);
    with.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 1.99526238 }, { 0.0, floorGain },
                                                                    { 4.0, floorGain }, { 8.0, 1.0 } }));
    carrier.slots[0].clip = with;

    auto down = clipOf ("-6", 0.0, 20.0);
    down.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 1.0 }, { 10.0, minus6 } }));
    carrier.slots[1].clip = down;

    auto further = clipOf ("-12", 0.0, 20.0);
    further.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, minus6 }, { 10.0, minus12 } }));
    carrier.slots[2].clip = further;

    auto out = clipOf ("OUT", 0.0, 20.0);
    out.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, minus12 }, { 10.0, floorGain } }));
    carrier.slots[3].clip = out;

    set.tracks.push_back (source);
    set.tracks.push_back (carrier);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 4u);
    REQUIRE (walked.steps[0].sounds.size() == 1u);

    /*  THE STEP: silence from the first beat, never the +6 dB before it. */
    const auto& sound = walked.steps[0].sounds[0];
    REQUIRE (sound.levelLane.size() >= 3u);
    CHECK (sound.levelLane.front().seconds == doctest::Approx (0.0));
    CHECK (sound.levelLane.front().db < -60.0);
    CHECK (std::all_of (sound.levelLane.begin(), sound.levelLane.end(),
                        [] (const CurvePoint& point) { return point.db < 0.5; }));
    CHECK (sound.levelLane.back().db == doctest::Approx (0.0).epsilon (0.01));

    /*  THE FADES: each from where the one before left it. */
    REQUIRE (walked.steps[1].fades.size() == 1u);
    REQUIRE (walked.steps[2].fades.size() == 1u);
    REQUIRE (walked.steps[3].fades.size() == 1u);

    const auto& first = walked.steps[1].fades[0];
    REQUIRE (first.points.size() >= 2u);
    CHECK (first.points.front().db == doctest::Approx (0.0).epsilon (0.01));
    CHECK (first.levelDb == doctest::Approx (-6.0).epsilon (0.01));

    const auto& second = walked.steps[2].fades[0];
    REQUIRE (second.points.size() >= 2u);
    CHECK (second.points.front().db == doctest::Approx (-6.0).epsilon (0.01));
    CHECK (second.levelDb == doctest::Approx (-12.0).epsilon (0.01));

    const auto& last = walked.steps[3].fades[0];
    REQUIRE (last.points.size() >= 2u);
    CHECK (last.points.front().db == doctest::Approx (-12.0).epsilon (0.01));
    CHECK (last.stopWhenDone);
    CHECK (last.levelDb == doctest::Approx (-120.0));
}

TEST_CASE ("walk: a carrier over a sound that loops is a fade fired with it, not a lane the loop plays again (2PF, 2026-12-04)")
{
    /*  A drone that loops, faded in over four seconds by its carrier. A lane is
        on the file's seconds and plays again at every pass; the carrier in Live
        runs on and never comes back. So the curve is a fade in the same GO, and
        the fade of the next scene starts from where it ends. The same clip with
        its loop off keeps the lane it always had. */
    for (const auto loops : { true, false })
    {
        CAPTURE (loops);
        auto set = setOf (2);
        auto [source, carrier] = pairOf (2);

        auto drone = clipOf ("drone", 0.0, 16.0);
        drone.loopOn = loops;
        source.slots[0].clip = drone;

        auto with = clipOf ("IN", 0.0, 40.0);
        with.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, floorGain }, { 8.0, 1.0 }, { 40.0, 1.0 } }));
        carrier.slots[0].clip = with;

        auto down = clipOf ("-6", 0.0, 20.0);
        down.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 1.0 }, { 10.0, minus6 } }));
        carrier.slots[1].clip = down;

        set.tracks.push_back (source);
        set.tracks.push_back (carrier);

        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 2u);
        REQUIRE (walked.steps[0].sounds.size() == 1u);
        const auto& sound = walked.steps[0].sounds[0];
        CHECK (sound.loops == loops);

        if (! loops)
        {
            CHECK (walked.steps[0].fades.empty());
            CHECK (sound.levelLane.size() >= 2u);
        }
        else
        {
            //  From the bottom of the fader, on a slope: the -70 it is joined at, as a lane's is.
            CHECK (sound.levelLane.empty());
            CHECK (sound.levelDb == doctest::Approx (-70.0));
            REQUIRE (walked.steps[0].fades.size() == 1u);

            const auto& in = walked.steps[0].fades[0];
            CHECK (in.target == sound.key);
            CHECK (in.name == "IN - 5 track in");
            CHECK (in.duration == doctest::Approx (4.0));
            CHECK_FALSE (in.stopWhenDone);
            REQUIRE (in.points.size() >= 2u);
            CHECK (in.points.front().db == doctest::Approx (-70.0));
            CHECK (in.points.back().seconds == doctest::Approx (1.0));
            CHECK (in.levelDb == doctest::Approx (0.0).epsilon (0.01));

            CHECK (std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
                                { return note.text.find ("a fade fired with it") != std::string::npos; }));
        }

        REQUIRE (walked.steps[1].fades.size() == 1u);
        const auto& next = walked.steps[1].fades[0];
        REQUIRE (next.points.size() >= 2u);
        CHECK (next.points.front().db == doctest::Approx (0.0).epsilon (0.01));
        CHECK (next.levelDb == doctest::Approx (-6.0).epsilon (0.01));
    }
}

TEST_CASE ("walk: a clip that is nothing but its name is a line of its GO's notes, and of the report where its scene makes no GO (namespace draft 163, BPX)")
{
    /*  The author, 2026-12-04, of a track of 224 MIDI clips with no notes, each
        named with the line the GO waits for: "They could become notes at best
        so this information doesn't disappear." Under the scene's own
        annotation, its track named; alone in a scene it makes no GO. */
    auto set = setOf (3);
    set.scenes[0].annotation = "MISE";

    auto source = trackOf ("1", "1", 3, 2);
    source.sends[0] = 1.0;
    source.slots[0].clip = clipOf ("one", 0.0, 16.0);
    source.slots[2].clip = clipOf ("three", 0.0, 16.0);

    auto tops = midiTrackOf ("50", 3);
    tops.name = "Tops / Actions";
    tops.midiOut = {};

    const auto named = [] (const std::string& name)
    {
        Clip clip;
        clip.name = name;
        clip.midi = true;
        clip.loopEnd = 4.0;
        return clip;
    };

    tops.slots[0].clip = named ("7 sec avant noir");
    tops.slots[1].clip = named ("LUM");
    tops.slots[2].clip = named ("fin NAR");

    set.tracks.push_back (source);
    set.tracks.push_back (tops);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);

    CHECK (walked.steps[0].notes == "MISE\nTops / Actions: 7 sec avant noir");
    CHECK (walked.steps[0].labels == std::vector<std::string> { "Tops / Actions: 7 sec avant noir" });
    CHECK (walked.steps[1].scene == 2);
    CHECK (walked.steps[1].notes == "Tops / Actions: fin NAR");
    CHECK (walked.steps[0].midi.empty());

    CHECK (std::count_if (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
                          {
                              return note.scene == 1 && note.kind == Note::Kind::info
                                       && note.text.find ("Tops / Actions: LUM") != std::string::npos
                                       && note.text.find ("makes no GO") != std::string::npos;
                          }) == 1);
}

TEST_CASE ("walk: a Max for Live device on a sound's way is said on its cue, which is flagged, and once for the set with how many cues (namespace draft 163)")
{
    /*  The author, 2026-12-04: "we can't copy all the Max4Live devices there
        exists one by one. In the case there are some M4L devices we would let
        the user know it wasn't imported and they should check out the cues."
        The cue's own notes name the device; a note flags the cue without a
        line of its own in the report; the set's one line counts the cues. A
        device switched off is on no cue. */
    auto set = setOf (2);
    auto [source, carrier] = pairOf (2);

    Device distance;
    distance.kind = "MxDeviceAudioEffect";
    distance.name = "ml.distance.amxd";
    distance.on = true;

    Device off = distance;
    off.name = "unused.amxd";
    off.on = false;
    carrier.devices = { distance, off };

    source.slots[0].clip = clipOf ("one", 0.0, 16.0);
    source.slots[1].clip = clipOf ("two", 0.0, 16.0);
    set.tracks.push_back (source);
    set.tracks.push_back (carrier);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);

    for (const auto& step : walked.steps)
    {
        REQUIRE (step.sounds.size() == 1u);
        REQUIRE (step.sounds[0].effects.size() == 1u);
        CHECK (step.sounds[0].effects[0].find ("ml.distance.amxd, a Max for Live device, on \"5 track in\"") == 0u);
        CHECK (step.sounds[0].effects[0].find ("check this cue") != std::string::npos);
    }

    const auto flags = std::count_if (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.kind == Note::Kind::dropped && note.quiet && note.told && note.scene >= 0 && note.track == "5";
    });
    CHECK (flags == 2);

    CHECK (std::count_if (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
                          {
                              return note.scene < 0 && ! note.quiet && note.text.find ("ml.distance.amxd") != std::string::npos
                                       && note.text.find ("2 cue(s) played through it") != std::string::npos;
                          }) == 1);
    CHECK (std::count_if (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
                          {
                              return note.text.find ("unused.amxd") != std::string::npos
                                       && note.text.find ("played through it") == std::string::npos;
                          }) == 1);
}

TEST_CASE ("walk: a track wired straight to outputs a return holds is sent into that mix at its own level, not under the return's fader (2PF, 2026-12-04)")
{
    /*  2PF's "MASTER 58 COUR": a track on interface output 33, where the return
        "Boite -9" also is, its fader 9 dB down. The track never crosses that
        fader. A second track that does send to the return keeps the -9. */
    auto set = setOf (1);
    set.returns[0].volume = 0.3548133892;   // -9 dB

    auto straight = trackOf ("1", "straight", 1, 2);
    straight.output.kind = Routing::Kind::external;
    straight.output.stereo = true;
    straight.output.channel = 0;            // Face's pair
    straight.slots[0].clip = clipOf ("one", 0.0, 16.0);

    auto sent = trackOf ("2", "sent", 1, 2);
    sent.sends[0] = 1.0;
    sent.slots[0].clip = clipOf ("two", 0.0, 16.0);

    set.tracks.push_back (straight);
    set.tracks.push_back (sent);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 1u);
    REQUIRE (walked.steps[0].sounds.size() == 2u);

    const auto* direct = sendTo (walked.steps[0].sounds[0], "return:0");
    REQUIRE (direct != nullptr);
    CHECK (direct->levelDb == doctest::Approx (0.0).epsilon (0.01));

    const auto* through = sendTo (walked.steps[0].sounds[1], "return:0");
    REQUIRE (through != nullptr);
    CHECK (through->levelDb == doctest::Approx (-9.0).epsilon (0.01));
}

TEST_CASE ("walk: a MIDI clip's notes are note-on and note-off cues at their seconds, and a controller's step a value sent where it is drawn (2PF, 2026-12-04)")
{
    /*  2PF's "20-MIDI", to a desk: a note at the GO, another later, and a mute
        drawn "nought, then 127 at 27.75 beats". The notes were left out as "a
        later thing"; the switch was one fade from nought to 127 over the clip. */
    auto set = setOf (1);
    auto source = trackOf ("1", "1", 1, 2);
    source.sends[0] = 1.0;
    source.slots[0].clip = clipOf ("one", 0.0, 16.0);

    auto desk = midiTrackOf ("50", 1);
    auto clip = midiClipOf ("ON", "50", 64, { { 0.0, 0.0 }, { 27.75, 0.0 }, { 27.75, 127.0 } }, 32.0);

    Envelope slope;
    slope.target.trackId = "50";
    slope.target.what = Parameter::controller;
    slope.target.path = "66";
    slope.points = { { -63072000.0, 0.0 }, { 11.0, 0.0 }, { 12.0, 127.0 } };
    clip.envelopes.push_back (slope);

    clip.notes = 3;
    clip.noteEvents = { { 69, 0.0, 0.25, 100 }, { 70, 28.0, 0.5, 90 }, { 60, 40.0, 1.0, 100 } };   // the last past the clip's end
    desk.slots[0].clip = clip;

    set.tracks.push_back (source);
    set.tracks.push_back (desk);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 1u);
    const auto& midi = walked.steps[0].midi;

    const auto find = [&midi] (const std::string& type, int number, double wait) -> const MidiOut*
    {
        for (const auto& one : midi)
            if (one.type == type && one.controller == number && std::abs (one.wait - wait) < 1.0e-6)
                return &one;

        return nullptr;
    };

    /*  THE NOTES: two that sound, each with its off; the one past the end not sent. */
    const auto* on = find ("noteOn", 69, 0.0);
    REQUIRE (on != nullptr);
    CHECK (on->from == 100);
    CHECK (on->channel == 7);
    CHECK (find ("noteOff", 69, 0.125) != nullptr);

    const auto* later = find ("noteOn", 70, 14.0);
    REQUIRE (later != nullptr);
    CHECK (later->from == 90);
    CHECK (find ("noteOff", 70, 14.25) != nullptr);
    CHECK (std::none_of (midi.begin(), midi.end(), [] (const MidiOut& one) { return one.controller == 60; }));

    /*  THE SWITCH: nought at the GO, 127 at 13.875 s, neither a fade. */
    const auto* off = find ("controlChange", 64, 0.0);
    REQUIRE (off != nullptr);
    CHECK (off->from == 0);
    CHECK (off->to == 0);

    const auto* opened = find ("controlChange", 64, 13.875);
    REQUIRE (opened != nullptr);
    CHECK (opened->from == 127);
    CHECK (opened->to == 127);
    CHECK (opened->seconds == doctest::Approx (0.0));

    /*  THE SLOPE: a fade from where it starts, half a second long. */
    const auto* glide = find ("controlChange", 66, 5.5);
    REQUIRE (glide != nullptr);
    CHECK (glide->from == 0);
    CHECK (glide->to == 127);
    CHECK (glide->seconds == doctest::Approx (0.5));

    //  Every key its own: the cues' ids come from them.
    std::set<std::string> keys;

    for (const auto& one : midi)
        keys.insert (one.key);

    CHECK (keys.size() == midi.size());
}

TEST_CASE ("walk: a track listening with its monitoring In is a carrier whatever its input says, fed by an output")
{
    /*  LAZZI'S "6 TRACK IN": its input chooser says None, and track 6's output
        is it. Live keeps a monitor-In track's clips silent, so its clip is a
        carrier - and a monitor-In track nothing feeds shapes nothing. */
    auto set = setOf (1);

    auto source = trackOf ("33", "6", 1, 2);
    source.output.kind = Routing::Kind::track;
    source.output.trackId = "34";
    source.slots[0].clip = clipOf ("meteor", 0.0, 16.0);

    auto carrier = trackOf ("34", "6 track in", 1, 2);
    carrier.monitoring = Track::Monitoring::in;
    carrier.input.kind = Routing::Kind::none;
    carrier.sends[0] = 1.0;

    auto with = clipOf ("voice", 0.0, 16.0);
    with.envelopes.push_back (envelope ("34", Parameter::volume, { { 0.0, 0.5011872336 } }));   // -6 dB
    carrier.slots[0].clip = with;

    auto lonely = trackOf ("40", "nobody's", 1, 2);
    lonely.monitoring = Track::Monitoring::in;
    lonely.slots[0].clip = clipOf ("ghost", 0.0, 8.0);

    set.tracks = { source, carrier, lonely };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 1u);
    REQUIRE (walked.steps[0].sounds.size() == 1u);
    CHECK (walked.steps[0].sounds[0].name == "meteor");
    CHECK (walked.steps[0].sounds[0].levelDb == doctest::Approx (-6.0).epsilon (0.001));
    CHECK (walked.steps[0].fades.empty());
}

TEST_CASE ("walk: a fader a hand rode is a DCA, a send it rode is the Send page, an effects return is an aux")
{
    auto set = setOf (1);

    /*  The second return carries a reverb: an aux (namespace draft §93, answering QE). */
    Device reverb;
    reverb.kind = "Reverb";
    set.returns[1].devices.push_back (reverb);

    auto source = trackOf ("1", "1", 1, 2);
    source.sends[0] = 1.0;
    source.sends[1] = 0.5011872336;
    source.slots[0].clip = clipOf ("rain", 0.0, 8.0);
    set.tracks.push_back (source);

    Mapping fader;
    fader.channel = 7;
    fader.number = 120;
    fader.target.trackId = "1";
    fader.target.what = Parameter::volume;

    Mapping rotary;
    rotary.channel = 7;
    rotary.number = 111;
    rotary.target.trackId = "1";
    rotary.target.what = Parameter::send;
    rotary.target.sendIndex = 0;

    set.mappings = { fader, rotary };

    const auto walked = walk (set);

    REQUIRE (walked.dcas.count ("1") == 1u);
    CHECK (walked.steps.at (0).sounds.at (0).dcaTrack == "1");

    REQUIRE (walked.hands.size() == 2u);
    CHECK (walked.hands[0].control == "CC 120, channel 7");
    CHECK (walked.hands[0].goDot.find ("DCA") != std::string::npos);
    CHECK (walked.hands[1].goDot.find ("Send page") != std::string::npos);
    CHECK (walked.hands[1].goDot.find ("Face") != std::string::npos);

    /*  THE EFFECTS RETURN IS AN AUX: its send heard, at its level, and Live's
        reverb said - the aux's chain is left for a plugin of the author's. */
    CHECK (walked.mixes[1].aux);
    REQUIRE (walked.mixes[1].liveDevices.size() == 1u);
    const auto* intoAux = sendTo (walked.steps[0].sounds[0], "return:1");
    REQUIRE (intoAux != nullptr);
    CHECK (intoAux->on);
    CHECK (intoAux->levelDb == doctest::Approx (-6.0).epsilon (0.001));

    const auto said = std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.kind == Note::Kind::approximated && note.text.find ("Live's own") != std::string::npos;
    });
    CHECK (said);
}

TEST_CASE ("walk: a track's pan rides into its sound, said as approximated, and a hand on it is the Pan page (§113)")
{
    auto set = setOf (1);
    auto source = trackOf ("1", "1", 1, 2);
    source.sends[0] = 1.0;
    source.pan = -0.25;
    source.slots[0].clip = clipOf ("rain", 0.0, 8.0);
    set.tracks.push_back (source);

    Mapping rotary;
    rotary.channel = 7;
    rotary.number = 111;
    rotary.target.trackId = "1";
    rotary.target.what = Parameter::pan;
    set.mappings = { rotary };

    const auto walked = walk (set);

    REQUIRE (walked.steps.size() == 1u);
    REQUIRE (walked.steps[0].sounds.size() == 1u);
    CHECK (walked.steps[0].sounds[0].pan == doctest::Approx (-0.25));

    //  Said, and as an approximation now - Live's centre is 3 dB down, Go.dot's is full.
    const auto said = std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.kind == Note::Kind::approximated && note.text.find ("panned") != std::string::npos;
    });
    CHECK (said);

    const auto dropped = std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.kind == Note::Kind::dropped && note.text.find ("panned") != std::string::npos;
    });
    CHECK_FALSE (dropped);

    REQUIRE (walked.hands.size() == 1u);
    CHECK (walked.hands[0].goDot.find ("Pan page") != std::string::npos);

    //  A track at the centre carries nothing.
    set.tracks[0].pan = 0.0;
    CHECK (walk (set).steps[0].sounds[0].pan == doctest::Approx (0.0));
}

TEST_CASE ("walk: a clip's envelope on its track's pan is the sound's pan lane, the curve whole; one that holds still is the pan (152)")
{
    auto set = setOf (1);
    auto source = trackOf ("1", "1", 1, 2);
    source.sends[0] = 1.0;
    source.pan = -0.25;
    source.slots[0].clip = clipOf ("rain", 0.0, 8.0);

    //  Hard left to hard right over the clip's eight beats.
    source.slots[0].clip->envelopes.push_back (envelope ("1", Parameter::pan, { { 0.0, -1.0 }, { 8.0, 1.0 } }));
    set.tracks.push_back (source);

    auto walked = walk (set);
    REQUIRE (walked.steps.at (0).sounds.size() == 1u);
    const auto& sound = walked.steps[0].sounds[0];

    REQUIRE (sound.panLane.size() >= 2u);
    CHECK (sound.pan == doctest::Approx (0.0));                     // the send at the centre, the curve whole
    CHECK (sound.panLane.front().db == doctest::Approx (-1.0));
    CHECK (sound.panLane.back().db == doctest::Approx (1.0));
    CHECK (sound.panLane.back().seconds > sound.panLane.front().seconds);

    //  Not said as dropped any more.
    const auto dropped = std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.kind == Note::Kind::dropped && note.text.find ("pan") != std::string::npos;
    });
    CHECK_FALSE (dropped);

    //  A pan envelope that holds still is the pan, and no lane.
    set.tracks[0].slots[0].clip->envelopes.back() = envelope ("1", Parameter::pan, { { 0.0, 0.5 }, { 8.0, 0.5 } });
    walked = walk (set);
    CHECK (walked.steps[0].sounds[0].panLane.empty());
}

TEST_CASE ("walk: a return sending into another is an aux, its send its own, a mix's fader folded into it")
{
    auto set = setOf (1);

    /*  The first return sends half into the second, a plain mix whose fader is
        at -3 dB; nothing on either. */
    set.returns[0].sends.assign (set.returns.size(), 0.0);
    set.returns[0].sends[1] = 0.5011872336;
    set.returns[1].volume = 0.7079457844;

    auto source = trackOf ("1", "1", 1, 2);
    source.sends[0] = 1.0;
    source.slots[0].clip = clipOf ("rain", 0.0, 8.0);
    set.tracks.push_back (source);

    const auto walked = walk (set);

    REQUIRE (walked.mixes.size() >= 2u);
    CHECK (walked.mixes[0].aux);
    CHECK_FALSE (walked.mixes[1].aux);

    REQUIRE (walked.mixes[0].sends.size() == 1u);
    CHECK (walked.mixes[0].sends[0].mix == "return:1");
    CHECK (walked.mixes[0].sends[0].levelDb == doctest::Approx (-9.0).epsilon (0.01));

    /*  And the sound's send into the aux carries no fader of the aux's: the
        aux's own level does (it is nought here). */
    const auto* intoAux = sendTo (walked.steps.at (0).sounds.at (0), "return:0");
    REQUIRE (intoAux != nullptr);
    CHECK (intoAux->on);
}

TEST_CASE ("walk: the session fixture, end to end")
{
    const auto read = readSet (juce::File { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) }
                                   .getChildFile ("als").getChildFile ("session.als.xml"));
    REQUIRE (read.set.has_value());

    const auto walked = walk (*read.set);

    /*  Three GOs: the rain and the wind; the carrier's fade on the wind with the
        rain stopped; the wind stopped. */
    REQUIRE (walked.steps.size() == 3u);
    CHECK (walked.steps[0].sounds.size() == 2u);
    REQUIRE (walked.steps[1].fades.size() == 1u);
    CHECK (walked.steps[1].fades[0].target == "sound:37:27");

    /*  ITS SEND TO FACE GOES DOWN AND IT PLAYS ON: the carrier's other send is
        before its fader in this set, and Live goes on sending the wind to
        Loin (audit 2026-12-26, B61). */
    CHECK_FALSE (walked.steps[1].fades[0].stopWhenDone);
    REQUIRE (walked.steps[1].fades[0].sends.count ("return:0") == 1u);
    CHECK (walked.steps[1].fades[0].sends.at ("return:0") < -69.0);
    CHECK (walked.steps[1].fades[0].sends.count ("return:1") == 0u);
    REQUIRE (walked.steps[1].stops.size() == 1u);
    CHECK (walked.steps[1].stops[0].target == "sound:37:14");
    REQUIRE (walked.steps[2].stops.size() == 1u);
    CHECK (walked.steps[2].stops[0].target == "sound:37:27");

    /*  The annotation is the GO's notes, as written. */
    CHECK (walked.steps[0].notes.find ("MISE") == 0u);

    /*  The rain's Reverb is off and never switched on: it is not one of its
        effects; the arrangement clip and the stray envelope are said. */
    CHECK (walked.steps[0].sounds[0].effects.empty());
    CHECK (walked.dcas.count ("14") == 1u);
}

TEST_CASE ("walk: the author's own sets, GO by GO, when WFG_ALS_CORPUS names a set")
{
    /*  AT THE DESK ONLY: WFG_ALS_CORPUS naming one `.als` prints its walk, for a
        person to read against the conduite. Nothing is judged but that it walks. */
    const auto named = juce::SystemStats::getEnvironmentVariable ("WFG_ALS_CORPUS", {});
    const juce::File file { named };

    if (named.isEmpty() || ! file.existsAsFile())
        return;

    const auto read = readSet (file);
    REQUIRE (read.set.has_value());

    const auto walked = walk (*read.set);
    CHECK_FALSE (walked.steps.empty());

    for (const auto& mix : walked.mixes)
        MESSAGE ("mix " << mix.key << " \"" << mix.name << "\" pair " << mix.pair << std::string (mix.aux ? " AUX" : ""));

    for (const auto& step : walked.steps)
    {
        MESSAGE ("GO " << step.number << " \"" << step.name << "\": " << step.sounds.size() << " sound(s), "
                 << step.fades.size() << " fade(s), " << step.stops.size() << " stop(s)");

        for (const auto& sound : step.sounds)
        {
            std::string sends;

            for (const auto& send : sound.sends)
                sends += " " + send.mix + (send.lane.empty() ? "@" + std::to_string (send.levelDb)
                                                             : "~" + std::to_string (send.lane.size()) + "pts")
                         + std::string (send.on ? "" : "(off)");

            MESSAGE ("   sound \"" << sound.name << "\" on " << sound.trackName << " in " << sound.in << " out "
                     << sound.out << std::string (sound.loops ? " loops" : "") << " pre " << sound.preWait << " level "
                     << sound.levelDb << " lane " << sound.levelLane.size() << "pts sends" << sends
                     << " eqs " << sound.eqs.size() << " dca " << sound.dcaTrack);
        }

        for (const auto& fade : step.fades)
            MESSAGE ("   fade on " << fade.target << " " << fade.duration << " s to " << fade.levelDb << " dB, "
                     << fade.points.size() << " pts, " << fade.sends.size() << " send(s), " << fade.eq.size()
                     << " eq, stop " << fade.stopWhenDone);

        for (const auto& stop : step.stops)
            MESSAGE ("   stop " << stop.target);
    }

    for (const auto& note : walked.notes)
        MESSAGE (std::string (note.kind == Note::Kind::info ? "info " : note.kind == Note::Kind::approximated ? "approx " : "dropped ")
                 << note.scene << " " << note.track << ": " << note.text);
}

TEST_CASE ("walk: a warp marker at the end of time is no marker, and every lane is at a second and a level that are numbers (found by tests/fuzz)")
{
    /*  One marker's seconds at 1e308 made the warp's slope an infinity, and a
        send's lane came out through a level that was not a number. The session
        fixture with that one number changed is the input the fuzzer found. */
    auto text = juce::File { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) }
                    .getChildFile ("als").getChildFile ("session.als.xml").loadFileAsString().toStdString();
    const std::string marker = "SecTime=\"0.265625\"";
    const auto at = text.find (marker);
    REQUIRE (at != std::string::npos);
    text.replace (at, marker.size(), "SecTime=\"1e308\"");

    const auto read = readSetXml (text);
    REQUIRE (read.set.has_value());

    for (const auto& track : read.set->tracks)
        for (const auto& slot : track.slots)
            if (slot.clip)
            {
                for (const auto& point : slot.clip->warp)
                    CHECK (std::abs (point.seconds) < 1.0e9);

                for (const double beats : { -1.0e9, 0.0, 1.0e9 })
                    CHECK (std::isfinite (sampleSecondsAt (*slot.clip, beats, read.set->tempo)));
            }

    const auto walked = walk (*read.set);

    for (const auto& step : walked.steps)
        for (const auto& sound : step.sounds)
        {
            for (const auto& point : sound.levelLane)
                CHECK ((std::isfinite (point.seconds) && std::isfinite (point.db)));

            for (const auto& send : sound.sends)
                for (const auto& point : send.lane)
                    CHECK ((std::isfinite (point.seconds) && std::isfinite (point.db)));
        }
}

TEST_CASE ("walk: a loop that ends at the end of time still returns, and a return with a track's Id is walked (found by tests/fuzz)")
{
    //  A loop end of 1e308 beats made the curve's sample grid run until memory
    //  did; the grid is bounded now. The session fixture with that one number
    //  changed is the input the fuzzer found.
    auto text = juce::File { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) }
                    .getChildFile ("als").getChildFile ("session.als.xml").loadFileAsString().toStdString();
    const std::string loopEnd = "<LoopEnd Value=\"16\" />";
    const auto at = text.find (loopEnd);
    REQUIRE (at != std::string::npos);
    text.replace (at, loopEnd.size(), "<LoopEnd Value=\"1e308\" />");

    const auto read = readSetXml (text);
    REQUIRE (read.set.has_value());
    (void) walk (*read.set);

    //  A return that carries a track's Id, as a set damaged or edited by hand
    //  can: the hand's fader finds the return, which has no slot for the
    //  scene. That is no envelope, said in a note, not a read past its slots.
    auto set = setOf (1);
    auto played = trackOf ("1", "played", 1, 2);
    played.slots[0].clip = clipOf ("rain", 0.0, 8.0);
    set.tracks = { played };
    set.returns[0].id = "1";

    Mapping fader;
    fader.channel = 7;
    fader.number = 120;
    fader.target.trackId = "1";
    fader.target.what = Parameter::volume;
    set.mappings = { fader };

    const auto walked = walk (set);

    const auto said = std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
    {
        return note.kind == Note::Kind::approximated && note.text.find ("no envelope on it") != std::string::npos;
    });
    CHECK (said);
}

TEST_CASE ("walk: a sidechain is keyed by what Go.dot has - an input, a return's aux, a track's key aux at Post Mixer - and a group's is said and left (namespace draft §141, BIC)")
{
    auto set = setOf (1);

    //  The second return carries a reverb: an aux, a key a sidechain may name.
    Device reverb;
    reverb.kind = "Reverb";
    set.returns[1].devices.push_back (reverb);

    const auto compressorKeyedBy = [] (Routing::Kind kind, const std::string& trackId, const std::string& tap)
    {
        Device comp;
        comp.kind = "Compressor2";
        comp.values["SideChain/OnOff"] = 1.0;
        comp.values["SideChain/RoutedInput/Volume"] = 0.5011872336;     // -6 dB
        comp.sideChain.kind = kind;
        comp.sideChain.trackId = trackId;
        comp.sideChain.tap = tap;
        return comp;
    };

    //  Track 1, keyed by track 2 after its mixer; a second compressor besides.
    auto bed = trackOf ("1", "bed", 1, 2);
    bed.sends[0] = 1.0;
    bed.slots[0].clip = clipOf ("bed", 0.0, 8.0);
    bed.devices.push_back (compressorKeyedBy (Routing::Kind::track, "2", "PostMixerOut"));
    Device another;
    another.kind = "GlueCompressor";
    bed.devices.push_back (another);

    //  Track 2, the voice: a fader at -6 dB, so a key after its mixer follows it.
    auto voice = trackOf ("2", "voice", 1, 2);
    voice.sends[0] = 1.0;
    voice.volume = 0.5011872336;
    voice.slots[0].clip = clipOf ("voice", 0.0, 8.0);

    //  Track 3, keyed by the interface's input 3; track 4 by the reverb's return; track 5 by a group.
    auto third = trackOf ("3", "third", 1, 2);
    third.sends[0] = 1.0;
    third.slots[0].clip = clipOf ("third", 0.0, 8.0);
    Device gate;
    gate.kind = "Gate";
    gate.values["SideChain/OnOff"] = 1.0;
    gate.sideChain.kind = Routing::Kind::external;
    gate.sideChain.channel = 2;
    third.devices.push_back (gate);

    auto fourth = trackOf ("4", "fourth", 1, 2);
    fourth.sends[0] = 1.0;
    fourth.slots[0].clip = clipOf ("fourth", 0.0, 8.0);
    fourth.devices.push_back (compressorKeyedBy (Routing::Kind::track, "91", "PostFxOut"));

    Track group = trackOf ("9", "drums", 1, 2);
    group.kind = Track::Kind::group;

    auto fifth = trackOf ("5", "fifth", 1, 2);
    fifth.sends[0] = 1.0;
    fifth.slots[0].clip = clipOf ("fifth", 0.0, 8.0);
    fifth.devices.push_back (compressorKeyedBy (Routing::Kind::track, "9", "PostFxOut"));

    set.tracks = { bed, voice, third, fourth, group, fifth };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 1u);

    const auto soundOf = [&walked] (const std::string& trackId) -> const Sound*
    {
        for (const auto& sound : walked.steps[0].sounds)
            if (sound.trackId == trackId)
                return &sound;

        return nullptr;
    };

    const auto says = [&walked] (const std::string& part)
    {
        return std::any_of (walked.notes.begin(), walked.notes.end(),
                            [&part] (const Note& note) { return note.text.find (part) != std::string::npos; });
    };

    //  A key aux for track 2, with no output; none for the others.
    const auto keyAux = std::find_if (walked.mixes.begin(), walked.mixes.end(),
                                      [] (const Mix& mix) { return mix.key == "key:2"; });
    REQUIRE (keyAux != walked.mixes.end());
    CHECK (keyAux->aux);
    CHECK (keyAux->keyAux);
    CHECK (keyAux->pair < 0);
    CHECK (keyAux->name == "voice key");

    //  The bed: its first compressor the stage, keyed by that aux; the second said.
    const auto* bedSound = soundOf ("1");
    REQUIRE (bedSound != nullptr);
    REQUIRE (bedSound->dyn.compressor != nullptr);
    CHECK (bedSound->dyn.compressor->kind == "Compressor2");
    CHECK (bedSound->dyn.key.mix == "key:2");
    CHECK (says ("is a second compressor"));

    //  The voice feeds it at the sidechain's -6 dB: after its mixer, so following the cue's level.
    const auto* voiceSound = soundOf ("2");
    REQUIRE (voiceSound != nullptr);
    const auto* keySend = sendTo (*voiceSound, "key:2");
    REQUIRE (keySend != nullptr);
    CHECK (keySend->levelDb == doctest::Approx (-6.0).epsilon (0.01));
    CHECK_FALSE (voiceSound->dyn.present());

    //  An input of the interface, as itself.
    const auto* thirdSound = soundOf ("3");
    REQUIRE (thirdSound != nullptr);
    CHECK (thirdSound->dyn.gate != nullptr);
    CHECK (thirdSound->dyn.key.input == 2);
    CHECK_FALSE (thirdSound->dyn.key.inputStereo);

    //  A return that is an aux, by its aux.
    const auto* fourthSound = soundOf ("4");
    REQUIRE (fourthSound != nullptr);
    CHECK (fourthSound->dyn.key.mix == "return:1");

    //  A group: said, and the stage hears its own cue.
    const auto* fifthSound = soundOf ("5");
    REQUIRE (fifthSound != nullptr);
    CHECK (fifthSound->dyn.compressor != nullptr);
    CHECK (fifthSound->dyn.key.isNone());
    CHECK (says ("the group \"drums\""));
}

TEST_CASE ("walk: a key taken before the fader comes off the cue's level, so it is the sidechain's gain whatever the fader says (§141, BIC)")
{
    auto set = setOf (1);

    Device comp;
    comp.kind = "Compressor2";
    comp.values["SideChain/OnOff"] = 1.0;
    comp.sideChain.kind = Routing::Kind::track;
    comp.sideChain.trackId = "2";
    comp.sideChain.tap = "PostFxOut";

    auto bed = trackOf ("1", "bed", 1, 2);
    bed.sends[0] = 1.0;
    bed.slots[0].clip = clipOf ("bed", 0.0, 8.0);
    bed.devices.push_back (comp);

    auto voice = trackOf ("2", "voice", 1, 2);
    voice.sends[0] = 1.0;
    voice.volume = 0.5011872336;                                 // -6 dB on the fader
    voice.slots[0].clip = clipOf ("voice", 0.0, 8.0);

    set.tracks = { bed, voice };
    const auto walked = walk (set);

    const auto& sounds = walked.steps.at (0).sounds;
    const auto voiceSound = std::find_if (sounds.begin(), sounds.end(), [] (const Sound& sound) { return sound.trackId == "2"; });
    REQUIRE (voiceSound != sounds.end());
    CHECK (voiceSound->levelDb == doctest::Approx (-6.0).epsilon (0.01));

    //  Post FX, before the fader: the send takes the cue's -6 back off - nought at the key.
    const auto* keySend = sendTo (*voiceSound, "key:2");
    REQUIRE (keySend != nullptr);
    CHECK (keySend->levelDb == doctest::Approx (6.0).epsilon (0.01));
}

namespace
{
    Track masterOn (int pair, double volume)
    {
        Track master;
        master.id = "99";
        master.name = "Master";
        master.kind = Track::Kind::master;
        master.output.kind = Routing::Kind::external;
        master.output.stereo = true;
        master.output.channel = pair;
        master.volume = volume;
        return master;
    }

    const Mix* mixOf (const Walk& walked, const std::string& key)
    {
        for (const auto& mix : walked.mixes)
            if (mix.key == key)
                return &mix;

        return nullptr;
    }

    bool saidOf (const Walk& walked, const std::string& words)
    {
        return std::any_of (walked.notes.begin(), walked.notes.end(),
                            [&words] (const Note& note) { return note.text.find (words) != std::string::npos; });
    }
}

TEST_CASE ("walk: what shares outputs with a return that has devices does not cross that return (audit 2026-12-26, B60)")
{
    /*  LIVE'S OWN DEFAULT: the returns and the master all on 1/2, a reverb on
        the first, its fader at -12 and the master's at -6. */
    auto set = setOf (1);
    Device reverb;
    reverb.kind = "Reverb";
    set.returns[0].devices.push_back (reverb);
    set.returns[0].volume = minus12;

    auto source = trackOf ("1", "1", 1, 2);
    source.output.kind = Routing::Kind::master;
    source.slots[0].clip = clipOf ("rain", 0.0, 8.0);
    set.tracks.push_back (source);

    SUBCASE ("a master there owns them, and its fader is counted once")
    {
        set.master = masterOn (0, minus6);
        const auto walked = walk (set);

        const auto* master = mixOf (walked, "master");
        REQUIRE (master != nullptr);
        CHECK (master->pair == 0);
        CHECK_FALSE (master->aux);

        const auto* face = mixOf (walked, "return:0");
        REQUIRE (face != nullptr);
        CHECK (face->aux);
        CHECK (face->pair < 0);
        REQUIRE (face->sends.size() == 1u);
        CHECK (face->sends[0].mix == "master");
        CHECK (face->sends[0].levelDb == doctest::Approx (0.0));

        const auto& sound = walked.steps.at (0).sounds.at (0);
        const auto* dry = sendTo (sound, "master");
        REQUIRE (dry != nullptr);
        CHECK (sound.levelDb + dry->levelDb == doctest::Approx (-6.0).epsilon (0.01));
    }

    SUBCASE ("with nothing but returns that have devices there, a mix is made for the outputs")
    {
        set.master = masterOn (2, 1.0);
        set.returns[1].devices.push_back (reverb);
        set.returns[1].output.channel = 0;
        const auto walked = walk (set);

        const auto* made = mixOf (walked, "out:S0");
        REQUIRE (made != nullptr);
        CHECK (made->pair == 0);
        CHECK_FALSE (made->aux);
        CHECK (made->name == "Outputs 1/2");

        for (const auto* key : { "return:0", "return:1" })
        {
            const auto* mix = mixOf (walked, key);
            REQUIRE (mix != nullptr);
            CHECK (mix->pair < 0);
            REQUIRE (mix->sends.size() == 1u);
            CHECK (mix->sends[0].mix == "out:S0");
            CHECK (mix->sends[0].levelDb == doctest::Approx (0.0));
        }
    }
}

TEST_CASE ("walk: a bus raised by a clip moves the sends that cross it, not a sound already heard another way (audit 2026-12-26, B61)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.sends[0] = 1.0;                  // heard on Face by itself
    source.slots[0].clip = clipOf ("bed", 0.0, 20.0);
    bus.sends = { floorGain, 1.0 };         // and into Loin through the bus
    bus.volume = floorGain;

    auto up = clipOf ("up", 0.0, 20.0);
    up.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, floorGain }, { 10.0, minus6 } }));
    bus.slots[1].clip = up;
    set.tracks = { source, bus };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    const auto& sound = walked.steps[0].sounds.at (0);
    CHECK (sound.levelDb == doctest::Approx (0.0));

    const auto* shut = sendTo (sound, "return:1");
    REQUIRE (shut != nullptr);
    CHECK (shut->levelDb < -69.0);

    REQUIRE (walked.steps[1].fades.size() == 1u);
    const auto& fade = walked.steps[1].fades[0];
    CHECK (fade.levelDb == doctest::Approx (0.0));
    REQUIRE (fade.sends.count ("return:1") == 1u);
    CHECK (fade.sends.at ("return:1") == doctest::Approx (-6.0).epsilon (0.01));
    CHECK (fade.sends.count ("return:0") == 0u);
}

TEST_CASE ("walk: a sound launched under a closed bus keeps the way a later scene opens, and starts silent (audit 2026-12-26, B62)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = clipOf ("bed", 0.0, 20.0);

    auto held = clipOf ("held", 0.0, 20.0);
    held.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, floorGain } }));
    bus.slots[0].clip = held;

    auto up = clipOf ("up", 0.0, 20.0);
    up.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, floorGain }, { 10.0, 1.0 } }));
    bus.slots[1].clip = up;
    set.tracks = { source, bus };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    const auto& sound = walked.steps[0].sounds.at (0);
    const auto* way = sendTo (sound, "return:0");
    REQUIRE (way != nullptr);
    CHECK (way->levelDb == doctest::Approx (0.0));
    CHECK (sound.levelDb < -69.0);

    REQUIRE (walked.steps[1].fades.size() == 1u);
    CHECK (walked.steps[1].fades[0].levelDb == doctest::Approx (0.0));
    CHECK_FALSE (walked.steps[1].fades[0].stopWhenDone);
}

TEST_CASE ("walk: a bus several tracks go into fades and stops every sound in it (audit 2026-12-26, B63)")
{
    auto set = setOf (2);
    auto [rain, bus] = pairOf (2);
    auto wind = rain;
    wind.id = "7";
    wind.name = "7";
    rain.slots[0].clip = clipOf ("rain", 0.0, 20.0);
    wind.slots[0].clip = clipOf ("wind", 0.0, 20.0);

    auto down = clipOf ("down", 0.0, 20.0);
    down.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 1.0 }, { 10.0, floorGain } }));
    bus.slots[1].clip = down;
    set.tracks = { rain, wind, bus };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    REQUIRE (walked.steps[0].sounds.size() == 2u);
    REQUIRE (walked.steps[1].fades.size() == 2u);

    std::set<std::string> aimed, keys;

    for (const auto& fade : walked.steps[1].fades)
    {
        CHECK (fade.stopWhenDone);
        aimed.insert (fade.target);
        keys.insert (fade.key);
    }

    CHECK (aimed.size() == 2u);
    CHECK (keys.size() == 2u);
}

TEST_CASE ("walk: a bus or a return switched off silences what goes through it, and it is said (audit 2026-12-26, B65)")
{
    auto set = setOf (1);
    auto [source, bus] = pairOf (1);
    source.slots[0].clip = clipOf ("bed", 0.0, 16.0);

    SUBCASE ("the bus")    { bus.active = false; }
    SUBCASE ("the return") { set.returns[0].active = false; }

    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 1u);
    const auto& sound = walked.steps[0].sounds.at (0);
    const auto* send = sendTo (sound, "return:0");
    CHECK ((send == nullptr || sound.levelDb + send->levelDb < -69.0));
    CHECK (saidOf (walked, "switched off in Live"));
}

//==============================================================================
/*  THE AUDIT OF 2026-12-27, the importer's nine (import-1 to import-9): each a
    bus, a mute or a curve met beside another way out. */
TEST_CASE ("walk: a bus on outputs of its own, moved by a clip, is a mix the cue sends to, not a direct out beside a send that adds to it (audit 2026-12-27, import-1)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.sends[0] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 20.0);
    bus.sends[0] = floorGain;
    bus.output.kind = Routing::Kind::external;
    bus.output.stereo = true;
    bus.output.channel = 2;                 // Ext. Out 5/6

    auto down = clipOf ("down", 0.0, 20.0);
    down.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 1.0 }, { 10.0, minus6 } }));

    SUBCASE ("moved")
    {
        bus.slots[1].clip = down;
        set.tracks = { source, bus };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 2u);
        const auto& sound = walked.steps[0].sounds.at (0);
        CHECK (sound.directOut.empty());
        REQUIRE (sendTo (sound, "direct:6") != nullptr);
        CHECK (sendTo (sound, "direct:6")->levelDb == doctest::Approx (0.0));

        REQUIRE (walked.steps[1].fades.size() == 1u);
        CHECK (walked.steps[1].fades[0].levelDb == doctest::Approx (0.0));
        CHECK (walked.steps[1].fades[0].sends.at ("direct:6") == doctest::Approx (-6.0).epsilon (0.01));

        for (const auto& mix : walked.mixes)
            if (mix.key == "direct:6")
                CHECK_FALSE (mix.direct);
    }

    SUBCASE ("never moved: the direct out it was")
    {
        set.tracks = { source, bus };
        const auto walked = walk (set);
        CHECK (walked.steps.at (0).sounds.at (0).directOut == "direct:6");
    }

    SUBCASE ("moved, and the only way: a direct out, its fader the cue's level")
    {
        source.sends[0] = floorGain;
        bus.slots[1].clip = down;
        set.tracks = { source, bus };
        const auto walked = walk (set);
        CHECK (walked.steps.at (0).sounds.at (0).directOut == "direct:6");
        REQUIRE (walked.steps.at (1).fades.size() == 1u);
        CHECK (walked.steps[1].fades[0].levelDb == doctest::Approx (-6.0).epsilon (0.01));
    }
}

TEST_CASE ("walk: a mic's own fader is counted once when a bus on one of its ways is moved (audit 2026-12-27, import-3)")
{
    auto set = setOf (2);
    auto [mic, bus] = pairOf (2);
    mic.input.kind = Routing::Kind::external;
    mic.input.channel = 0;
    mic.monitoring = Track::Monitoring::in;
    mic.volume = 0.31622776601683794;       // -10 dB
    mic.sends = { floorGain, 1.0 };         // to Loin by itself, and to Face through the bus

    auto down = clipOf ("down", 0.0, 20.0);
    down.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 1.0 }, { 10.0, minus6 } }));
    bus.slots[1].clip = down;
    auto wind = trackOf ("9", "wind", 2, 2);
    wind.sends[1] = 1.0;
    wind.slots[0].clip = clipOf ("wind", 0.0, 20.0);
    set.tracks = { mic, bus, wind };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    REQUIRE (walked.steps[1].fades.size() == 1u);
    const auto& fade = walked.steps[1].fades[0];
    CHECK (fade.target == "live:5");
    REQUIRE (fade.sends.count ("return:0") == 1u);
    CHECK (fade.sends.at ("return:0") == doctest::Approx (-6.0).epsilon (0.01));
}

TEST_CASE ("walk: a sound heard dry has nothing of the EQ and the compressor of a bus still shut, and it is said (audit 2026-12-27, import-4)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = clipOf ("bed", 0.0, 20.0);
    bus.sends = { floorGain, 1.0 };
    bus.volume = floorGain;

    Device eq;
    eq.kind = "Eq8";
    eq.on = true;
    Device squash;
    squash.kind = "Compressor2";
    squash.on = true;
    bus.devices = { eq, squash };

    auto up = clipOf ("up", 0.0, 20.0);
    up.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, floorGain }, { 10.0, 1.0 } }));
    bus.slots[1].clip = up;

    SUBCASE ("dry first")
    {
        source.sends[0] = 1.0;
        set.tracks = { source, bus };
        const auto walked = walk (set);
        const auto& sound = walked.steps.at (0).sounds.at (0);
        CHECK (sound.eqs.empty());
        CHECK (sound.dyn.compressor == nullptr);
        CHECK (saidOf (walked, "is shut as this starts"));
    }

    SUBCASE ("no other way: they are its own, as it starts silent")
    {
        set.tracks = { source, bus };
        const auto walked = walk (set);
        const auto& sound = walked.steps.at (0).sounds.at (0);
        CHECK (sound.eqs.size() == 1u);
        CHECK (sound.dyn.compressor != nullptr);
        CHECK_FALSE (saidOf (walked, "is shut as this starts"));
    }
}

TEST_CASE ("walk: a curve on a bus of a sound heard another way too is a fade for each way it goes, each at its second (audit 2026-12-27, import-5)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.sends[1] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 60.0);

    //  Two beats a second. Down in 2 s, still for 8, back in 2.
    auto dip = clipOf ("dip", 0.0, 60.0);
    auto expected = 0;

    SUBCASE ("a dip")
    {
        expected = 2;
        dip.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 1.0 }, { 4.0, floorGain }, { 20.0, floorGain }, { 24.0, 1.0 } }));
    }

    SUBCASE ("still for ten seconds, then down in two")
    {
        expected = 1;
        dip.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 1.0 }, { 20.0, 1.0 }, { 24.0, floorGain } }));
    }

    bus.slots[1].clip = dip;
    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    const auto& fades = walked.steps[1].fades;
    REQUIRE (fades.size() == static_cast<std::size_t> (expected));
    std::set<std::string> keys;

    for (const auto& fade : fades)
    {
        CHECK (fade.levelDb == doctest::Approx (0.0));
        CHECK (fade.duration == doctest::Approx (2.0));
        CHECK_FALSE (fade.stopWhenDone);
        keys.insert (fade.key);
    }

    CHECK (keys.size() == fades.size());

    if (expected == 2)
    {
        CHECK (fades[0].wait == doctest::Approx (0.0));
        CHECK (fades[0].sends.at ("return:0") < -69.0);
        CHECK (fades[1].wait == doctest::Approx (10.0));
        CHECK (fades[1].sends.at ("return:0") == doctest::Approx (0.0));
    }
    else
    {
        CHECK (fades[0].wait == doctest::Approx (10.0));
        CHECK (fades[0].sends.at ("return:0") < -69.0);
    }
}

TEST_CASE ("walk: a bus moved in the scene that launches one of its tracks takes the others with it (audit 2026-12-27, import-6)")
{
    auto set = setOf (2);
    auto [rain, bus] = pairOf (2);
    auto wind = rain;
    wind.id = "7";
    wind.name = "7";
    rain.slots[0].clip = clipOf ("rain", 0.0, 20.0);
    rain.slots[1].clip = clipOf ("storm", 0.0, 20.0);
    wind.slots[0].clip = clipOf ("wind", 0.0, 20.0);

    auto down = clipOf ("down", 0.0, 20.0);
    down.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, 1.0 }, { 10.0, floorGain } }));
    bus.slots[1].clip = down;
    set.tracks = { rain, wind, bus };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    REQUIRE (walked.steps[1].sounds.size() == 1u);
    CHECK_FALSE (walked.steps[1].sounds[0].levelLane.empty());      // the new sound has the curve
    REQUIRE (walked.steps[1].fades.size() == 1u);                   // and the wind the fade and the stop
    CHECK (walked.steps[1].fades[0].target == walked.steps[0].sounds[1].key);
    CHECK (walked.steps[1].fades[0].stopWhenDone);
    CHECK (walked.steps[1].stops.size() == 1u);
}

TEST_CASE ("walk: a way shut by a switch or a group's fader that a later clip opens is kept, silent, and opened (audit 2026-12-27, import-7)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = clipOf ("bed", 0.0, 20.0);

    auto on = clipOf ("on", 0.0, 20.0);
    on.envelopes.push_back (envelope ("6", Parameter::active, { { 0.0, 1.0 } }));

    SUBCASE ("a bus switched on by its own clip")
    {
        bus.active = false;
        bus.slots[1].clip = on;
        set.tracks = { source, bus };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 2u);
        const auto& sound = walked.steps[0].sounds.at (0);
        REQUIRE (sendTo (sound, "return:0") != nullptr);
        CHECK (sound.levelDb < -69.0);
        REQUIRE (walked.steps[1].fades.size() == 1u);
        CHECK (walked.steps[1].fades[0].levelDb == doctest::Approx (0.0));
        CHECK_FALSE (walked.steps[1].fades[0].stopWhenDone);
    }

    SUBCASE ("and where the sound is heard another way, its send is what comes up")
    {
        bus.active = false;
        bus.slots[1].clip = on;
        source.sends[1] = 1.0;
        set.tracks = { source, bus };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 2u);
        const auto& sound = walked.steps[0].sounds.at (0);
        CHECK (sound.levelDb == doctest::Approx (0.0));
        REQUIRE (sendTo (sound, "return:0") != nullptr);
        CHECK (sendTo (sound, "return:0")->levelDb < -69.0);
        REQUIRE (walked.steps[1].fades.size() == 1u);
        CHECK (walked.steps[1].fades[0].levelDb == doctest::Approx (0.0));
        CHECK (walked.steps[1].fades[0].sends.at ("return:0") == doctest::Approx (0.0));
    }

    for (const auto byFader : { true, false })
    {
        const auto called = byFader ? "a group's fader, by a MIDI clip on a controller mapped to it" : "and its switch, the same way";

        SUBCASE (called)
        {
            auto whole = setOf (2);
            Track master;
            master.id = "99";
            master.name = "Master";
            master.kind = Track::Kind::master;
            master.output.kind = Routing::Kind::external;
            master.output.stereo = true;
            master.output.channel = 2;
            whole.master = master;

            auto band = trackOf ("G", "Band", 2, 2);
            band.kind = Track::Kind::group;
            band.output.kind = Routing::Kind::master;
            band.active = byFader;
            band.volume = byFader ? floorGain : 1.0;

            auto brass = trackOf ("1", "Brass", 2, 2);
            brass.groupId = "G";
            brass.output.kind = Routing::Kind::group;
            brass.slots[0].clip = clipOf ("brass", 0.0, 32.0);

            auto iac = midiTrackOf ("50", 2);
            iac.slots[1].clip = byFader ? midiClipOf ("Band up", "50", 2, { { 0.0, 0.0 }, { 4.0, 109.0 } }, 4.0)
                                        : midiClipOf ("Band on", "50", 2, { { 0.0, 127.0 } }, 1.0);
            whole.tracks = { band, brass, iac };
            whole.mappings = { mappingOf (2, "G", byFader ? Parameter::volume : Parameter::active) };

            const auto walked = walk (whole);
            REQUIRE (walked.steps.size() == 2u);
            const auto& sound = walked.steps[0].sounds.at (0);
            REQUIRE (sendTo (sound, "master") != nullptr);
            CHECK (sound.levelDb < -69.0);
            REQUIRE (walked.steps[1].fades.size() == 1u);
            CHECK (walked.steps[1].fades[0].levelDb == doctest::Approx (0.0).epsilon (0.05));
        }
    }
}

TEST_CASE ("walk: a bus's fade under an unwarped clip played an octave down lasts what it lasts in Live (audit 2026-12-27, import-8)")
{
    auto set = setOf (1);
    auto [source, bus] = pairOf (1);
    auto drone = clipOf ("drone", 0.0, 8.0);        // unwarped: seconds of the file
    drone.warped = false;
    drone.pitchCoarse = -12;
    source.slots[0].clip = drone;

    auto up = clipOf ("up", 0.0, 60.0);             // five seconds up, at two beats a second
    up.envelopes.push_back (envelope ("6", Parameter::volume, { { 0.0, floorGain }, { 10.0, 1.0 } }));
    bus.slots[0].clip = up;
    set.tracks = { source, bus };

    const auto walked = walk (set);
    const auto& sound = walked.steps.at (0).sounds.at (0);
    CHECK (sound.rate == doctest::Approx (0.5));
    REQUIRE_FALSE (sound.levelLane.empty());

    //  Nought decibels at the file's 2.5 s, which is five seconds of the room.
    const auto arrives = std::find_if (sound.levelLane.begin(), sound.levelLane.end(), [] (const CurvePoint& point) { return point.db > -0.1; });
    REQUIRE (arrives != sound.levelLane.end());
    CHECK (arrives->seconds == doctest::Approx (2.5).epsilon (0.02));
}

TEST_CASE ("walk: a return switched off is said though the sounds go elsewhere too, once for the set (audit 2026-12-27, import-9)")
{
    auto set = setOf (2);
    auto source = trackOf ("1", "1", 2, 2);
    source.sends = { 1.0, 1.0 };
    source.slots[0].clip = clipOf ("first", 0.0, 8.0);
    source.slots[1].clip = clipOf ("second", 0.0, 8.0);
    set.tracks = { source };
    const auto notesOf = [] (const Walk& walked)
    {
        return std::count_if (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
                              { return note.text.find ("switched off in Live") != std::string::npos; });
    };

    CHECK (notesOf (walk (set)) == 0);
    set.returns[1].active = false;
    const auto walked = walk (set);
    CHECK (notesOf (walked) == 1);
    CHECK (sendTo (walked.steps.at (0).sounds.at (0), "return:1") == nullptr);
    CHECK (sendTo (walked.steps.at (0).sounds.at (0), "return:0") != nullptr);

    //  And nothing of one no sound is sent to.
    set.tracks[0].sends[1] = floorGain;
    CHECK (notesOf (walk (set)) == 0);
}

TEST_CASE ("walk: a loop drawn past the end of its file is said to come round sooner (audit 2026-12-26, B66)")
{
    auto set = setOf (1);
    auto source = trackOf ("1", "1", 1, 2);
    source.sends[0] = 1.0;
    auto drip = clipOf ("drip", 0.0, 4.0);      // two seconds
    drip.file.frames = 48000;                   // of a file of one
    drip.loopOn = true;
    source.slots[0].clip = drip;
    set.tracks.push_back (source);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 1u);
    CHECK (walked.steps[0].sounds.at (0).loopOut == doctest::Approx (1.0));
    CHECK (saidOf (walked, "past the end of its file"));
}

TEST_CASE ("walk: an unwarped clip transposed is played at that speed, and what is left out is said (audit 2026-12-26, B144, B145, B146)")
{
    auto set = setOf (1);
    auto source = trackOf ("1", "1", 1, 2);
    source.sends[0] = 1.0;
    auto drone = clipOf ("drone", 0.0, 8.0);
    drone.warped = false;
    drone.pitchCoarse = -12;
    drone.followAction = true;
    drone.groove = true;
    source.slots[0].clip = drone;

    Device off, on;
    off.kind = on.kind = "Eq8";
    off.on = false;
    on.on = true;
    source.devices = { off, on };
    set.returns[0].pan = -1.0;
    set.tracks.push_back (source);

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 1u);
    const auto& sound = walked.steps[0].sounds.at (0);
    CHECK (sound.rate == doctest::Approx (0.5));
    CHECK_FALSE (sound.timestretch);
    REQUIRE (sound.eqs.size() == 1u);
    CHECK (sound.eqs.front()->on);
    CHECK (saidOf (walked, "follow action"));
    CHECK (saidOf (walked, "groove"));
    CHECK (saidOf (walked, "panned in Live: that pan is not imported"));
}

//==============================================================================
/*  THE WAYS OUT OF A SOUND, RECKONED (proofread 2026-12-28, B1 to B7): what a
    send should be is what the mixer makes it, whatever moved - a fader, a send,
    a switch, two of them at once. */
namespace
{
    /*  Where a fade leaves a sound's send to a mix: the last of the scene's to
        land there, or `otherwise`. */
    double lastOn (const Walk& walked, std::size_t step, const std::string& mix, double otherwise)
    {
        auto at = -1.0;
        auto value = otherwise;

        for (const auto& fade : walked.steps.at (step).fades)
            if (const auto found = fade.sends.find (mix); found != fade.sends.end() && fade.wait + fade.duration >= at)
            {
                at = fade.wait + fade.duration;
                value = found->second;
            }

        return value;
    }

    constexpr double minus10 = 0.31622776601683794;
    constexpr double unmoved = 999.0;

    //  A clip with one curve on a track's mixer.
    Clip moverOf (const std::string& trackId, Parameter what, std::vector<EnvelopePoint> points, int send = -1, double beats = 20.0)
    {
        auto clip = clipOf ("move", 0.0, beats);
        clip.envelopes.push_back (envelope (trackId, what, std::move (points), send));
        return clip;
    }
}

TEST_CASE ("walk: a bus clip that sets a level, or starts at another than the bus is at, moves a sound heard another way too (proofread 2026-12-28, B1)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.sends[1] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 20.0);
    auto ends = -12.0;

    SUBCASE ("one level all along")       { bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, minus12 } }); }
    SUBCASE ("a shut bus opened by one")  { bus.volume = floorGain; bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, minus12 } }); }
    SUBCASE ("cut by the clip's end")
    {
        //  Nought to -20 over ten beats, and the clip is five long.
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 10.0, 0.1 } }, -1, 5.0);
        ends = -10.0;
    }

    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    REQUIRE (walked.steps[1].fades.size() == 1u);
    CHECK (walked.steps[1].fades[0].wait == doctest::Approx (0.0));
    CHECK_FALSE (walked.steps[1].fades[0].levelMoves);
    CHECK (lastOn (walked, 1, "return:0", unmoved) == doctest::Approx (ends).epsilon (0.01));
}

TEST_CASE ("walk: a bus's curve that starts elsewhere jumps there and goes on from there (proofread 2026-12-28, B1)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.sends[1] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 20.0);
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, minus12 }, { 10.0, 1.0 } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.at (1).fades.size() == 2u);
    const auto& jump = walked.steps[1].fades[0];
    const auto& rise = walked.steps[1].fades[1];
    CHECK (jump.sends.at ("return:0") == doctest::Approx (-12.0).epsilon (0.01));
    CHECK (jump.duration < 0.1);
    CHECK (rise.sends.at ("return:0") == doctest::Approx (0.0));
    CHECK (rise.wait == doctest::Approx (jump.duration));           // not two fades of one send at once
    CHECK (rise.wait + rise.duration == doctest::Approx (5.0));
}

TEST_CASE ("walk: a clip that moves a bus's fader and its send to one return ends where Live does (proofread 2026-12-28, B2)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.sends[1] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 20.0);
    auto both = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 10.0, minus6 } });
    both.envelopes.push_back (envelope ("6", Parameter::send, { { 0.0, 1.0 }, { 10.0, minus10 } }, 0));
    bus.slots[1].clip = both;

    SUBCASE ("the bus alone")
    {
        set.tracks = { source, bus };
        const auto walked = walk (set);
        REQUIRE (walked.steps.at (1).fades.size() == 1u);
        CHECK (lastOn (walked, 1, "return:0", unmoved) == doctest::Approx (-16.0).epsilon (0.01));
        CHECK (walked.steps[1].fades[0].duration == doctest::Approx (5.0));
    }

    SUBCASE ("and another it goes on into, moved by a clip of the same scene")
    {
        //  5 into 6 into 7, and 7 is what sends: both down by six.
        auto last = bus;
        last.id = "7";
        last.name = "7 track in";
        last.input.trackId = "6";
        last.slots[1].clip = moverOf ("7", Parameter::volume, { { 0.0, 1.0 }, { 10.0, minus6 } });
        bus.sends[0] = floorGain;
        bus.output.kind = Routing::Kind::track;
        bus.output.trackId = "7";
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 4.0, minus6 } });
        set.tracks = { source, bus, last };
        const auto walked = walk (set);
        CHECK (lastOn (walked, 1, "return:0", unmoved) == doctest::Approx (-12.0).epsilon (0.01));
    }
}

TEST_CASE ("walk: a switch silences what goes out before the fader too, and brings back all of a sound launched while it was off (proofread 2026-12-28, B3)")
{
    auto set = setOf (3);
    set.sendsPre = { true, false };
    set.master = masterOn (2, 1.0);
    auto band = trackOf ("G", "Band", 3, 2);
    band.kind = Track::Kind::group;
    band.output.kind = Routing::Kind::master;
    band.sends[0] = 1.0;
    auto brass = trackOf ("1", "Brass", 3, 2);
    brass.groupId = "G";
    brass.output.kind = Routing::Kind::group;
    brass.slots[0].clip = clipOf ("brass", 0.0, 32.0);
    auto iac = midiTrackOf ("50", 3);
    set.mappings = { mappingOf (2, "G", Parameter::active) };

    SUBCASE ("off, and on again")
    {
        iac.slots[1].clip = midiClipOf ("off", "50", 2, { { 0.0, 0.0 } }, 1.0);
        iac.slots[2].clip = midiClipOf ("on", "50", 2, { { 0.0, 127.0 } }, 1.0);
        set.tracks = { band, brass, iac };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 3u);
        REQUIRE (walked.steps[1].fades.size() == 1u);
        CHECK (walked.steps[1].fades[0].levelDb < -69.0);
        CHECK (walked.steps[1].fades[0].levelMoves);
        CHECK (walked.steps[1].fades[0].name.rfind ("Mute", 0) == 0u);
        CHECK_FALSE (walked.steps[1].fades[0].stopWhenDone);
        REQUIRE (walked.steps[2].fades.size() == 1u);
        CHECK (walked.steps[2].fades[0].levelDb == doctest::Approx (0.0));
        CHECK (walked.steps[2].fades[0].sends.empty());
    }

    SUBCASE ("launched while it is off, at the level its fader is moved to meanwhile")
    {
        band.active = false;
        iac.slots[1].clip = midiClipOf ("up", "50", 3, { { 0.0, 109.0 } }, 1.0);
        iac.slots[2].clip = midiClipOf ("on", "50", 2, { { 0.0, 127.0 } }, 1.0);
        brass.volume = minus12;
        set.mappings.push_back (mappingOf (3, "1", Parameter::volume));
        set.tracks = { band, brass, iac };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 3u);
        CHECK (walked.steps[0].sounds.at (0).levelDb < -69.0);
        CHECK (walked.steps[1].fades.empty());                      // off still, whatever its fader does,
        CHECK (walked.steps[1].still);                              // and a GO of the night all the same
        REQUIRE (walked.steps[2].fades.size() == 1u);
        CHECK (walked.steps[2].fades[0].levelDb == doctest::Approx (0.0).epsilon (0.05));
        CHECK (walked.steps[2].fades[0].levelMoves);
    }
}

TEST_CASE ("walk: a bus on outputs of its own switched off by a clip is silent there, and back as it was (proofread 2026-12-28, B4)")
{
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    source.sends[0] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 20.0);
    bus.sends[0] = floorGain;
    bus.output.kind = Routing::Kind::external;
    bus.output.stereo = true;
    bus.output.channel = 2;
    bus.volume = minus6;
    bus.slots[1].clip = moverOf ("6", Parameter::active, { { 0.0, 0.0 } });
    bus.slots[2].clip = moverOf ("6", Parameter::active, { { 0.0, 1.0 } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);
    const auto& sound = walked.steps[0].sounds.at (0);
    CHECK (sound.directOut.empty());
    REQUIRE (sendTo (sound, "direct:6") != nullptr);
    CHECK (sendTo (sound, "direct:6")->levelDb == doctest::Approx (-6.0).epsilon (0.01));
    CHECK (lastOn (walked, 1, "direct:6", unmoved) < -69.0);
    CHECK (lastOn (walked, 1, "return:0", unmoved) == unmoved);
    CHECK (walked.steps[1].fades.at (0).name.rfind ("Mute", 0) == 0u);
    CHECK (lastOn (walked, 2, "direct:6", unmoved) == doctest::Approx (-6.0).epsilon (0.01));
}

TEST_CASE ("walk: the rest of a bus's curve is called off when its track launches another clip or is stopped (proofread 2026-12-28, B5)")
{
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    source.sends[1] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 60.0);
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 4.0, floorGain }, { 20.0, floorGain }, { 24.0, 1.0 } }, -1, 60.0);
    auto expected = 1u;

    SUBCASE ("another clip, that keeps it down")  { bus.slots[2].clip = moverOf ("6", Parameter::volume, { { 0.0, floorGain } }); }
    SUBCASE ("a stop button")                     { bus.slots[2].hasStop = true; }
    SUBCASE ("another track's clip")              { expected = 0u; auto wind = trackOf ("9", "wind", 3, 2); wind.sends[1] = 1.0;
                                                    wind.slots[2].clip = clipOf ("wind", 0.0, 20.0); set.tracks.push_back (wind); }
    SUBCASE ("the sound stopped too")             { expected = 0u; bus.slots[2].hasStop = source.slots[2].hasStop = true; }

    set.tracks.push_back (source);
    set.tracks.push_back (bus);
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);
    REQUIRE (walked.steps[1].fades.size() == 2u);
    const auto& rise = walked.steps[1].fades[1];
    REQUIRE (rise.wait == doctest::Approx (10.0));

    const auto calledOff = std::count_if (walked.steps[2].stops.begin(), walked.steps[2].stops.end(),
                                          [&rise] (const StopOut& stop) { return stop.target == rise.key; });
    CHECK (calledOff == static_cast<std::ptrdiff_t> (expected));

    //  And only what had yet to begin.
    CHECK (std::none_of (walked.steps[2].stops.begin(), walked.steps[2].stops.end(),
                         [&walked] (const StopOut& stop) { return stop.target == walked.steps[1].fades[0].key; }));
}

TEST_CASE ("walk: a microphone whose fader, or whose bus, is down at first and brought up by a later clip is heard then (proofread 2026-12-28, B6)")
{
    auto set = setOf (3);
    auto mic = trackOf ("5", "mic", 3, 2);
    mic.input.kind = Routing::Kind::external;
    mic.input.channel = 0;
    mic.monitoring = Track::Monitoring::in;
    auto wind = trackOf ("9", "wind", 3, 2);
    wind.sends[1] = 1.0;
    wind.slots[0].clip = clipOf ("wind", 0.0, 20.0);
    auto ends = 0.0;

    SUBCASE ("its own")
    {
        mic.sends[0] = 1.0;
        mic.volume = floorGain;
        mic.slots[2].clip = moverOf ("5", Parameter::volume, { { 0.0, floorGain }, { 4.0, 1.0 } });
        set.tracks = { mic, wind };
    }

    SUBCASE ("its only bus, its own at -10")
    {
        mic.volume = minus10;
        mic.output.kind = Routing::Kind::track;
        mic.output.trackId = "6";
        auto bus = trackOf ("6", "6 track in", 3, 2);
        bus.monitoring = Track::Monitoring::in;
        bus.input.kind = Routing::Kind::track;
        bus.input.trackId = "5";
        bus.sends[0] = 1.0;
        bus.volume = floorGain;
        bus.slots[2].clip = moverOf ("6", Parameter::volume, { { 0.0, floorGain }, { 4.0, 1.0 } });
        set.tracks = { mic, bus, wind };
        ends = -10.0;
    }

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    const auto live = std::find_if (walked.steps[0].sounds.begin(), walked.steps[0].sounds.end(), [] (const Sound& one) { return one.live; });
    REQUIRE (live != walked.steps[0].sounds.end());
    CHECK (live->levelDb < -69.0);
    REQUIRE (sendTo (*live, "return:0") != nullptr);
    CHECK (sendTo (*live, "return:0")->levelDb == doctest::Approx (0.0));
    REQUIRE (walked.steps[1].fades.size() == 1u);
    CHECK (walked.steps[1].fades[0].target == "live:5");
    CHECK (walked.steps[1].fades[0].levelDb == doctest::Approx (ends).epsilon (0.01));
    CHECK_FALSE (saidOf (walked, "reaches no output of the interface: imported with no send"));
}

TEST_CASE ("walk: a file whose own fader is down at first and raised by a MIDI clip is heard then (proofread 2026-12-28, B6)")
{
    auto set = setOf (2);
    auto rain = trackOf ("1", "rain", 2, 2);
    rain.sends[0] = 1.0;
    rain.volume = floorGain;
    rain.slots[0].clip = clipOf ("rain", 0.0, 32.0);
    auto iac = midiTrackOf ("50", 2);
    iac.slots[1].clip = midiClipOf ("up", "50", 11, { { 0.0, 0.0 }, { 8.0, 109.0 } });
    set.tracks = { rain, iac };
    set.mappings = { mappingOf (11, "1", Parameter::volume) };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    const auto& sound = walked.steps[0].sounds.at (0);
    CHECK (sound.levelDb < -69.0);
    REQUIRE (sendTo (sound, "return:0") != nullptr);
    REQUIRE (walked.steps[1].fades.size() == 1u);
    CHECK (walked.steps[1].fades[0].levelDb == doctest::Approx (0.0).epsilon (0.05));
}

TEST_CASE ("walk: a send taken to the bottom and brought back is where it was, and one raised from there goes under its return's fader (proofread 2026-12-28, B7)")
{
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    source.slots[0].clip = clipOf ("bed", 0.0, 20.0);

    SUBCASE ("down and back")
    {
        bus.slots[1].clip = moverOf ("6", Parameter::send, { { 0.0, 1.0 }, { 4.0, floorGain } }, 0);
        bus.slots[2].clip = moverOf ("6", Parameter::send, { { 0.0, floorGain }, { 4.0, 1.0 } }, 0);
        set.tracks = { source, bus };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 3u);
        CHECK (lastOn (walked, 1, "return:0", unmoved) < -69.0);
        CHECK (std::none_of (walked.steps[1].fades.begin(), walked.steps[1].fades.end(), [] (const FadeOut& fade) { return fade.stopWhenDone; }));
        CHECK (lastOn (walked, 2, "return:0", unmoved) == doctest::Approx (0.0));
    }

    SUBCASE ("raised, its return at -10 and nothing sent there before")
    {
        set.returns[1].volume = minus10;
        bus.slots[1].clip = moverOf ("6", Parameter::send, { { 0.0, floorGain }, { 4.0, 1.0 } }, 1);
        set.tracks = { source, bus };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 2u);
        CHECK (lastOn (walked, 1, "return:1", unmoved) == doctest::Approx (-10.0).epsilon (0.01));
    }
}

TEST_CASE ("walk: a curve that wavers is one move to where it ends, and said (proofread 2026-12-28)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.sends[1] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 400.0);
    std::vector<EnvelopePoint> tremolo;

    for (int turn = 0; turn < 200; ++turn)
        tremolo.push_back ({ static_cast<double> (turn), turn % 2 == 0 ? 1.0 : minus6 });

    tremolo.push_back ({ 200.0, minus12 });
    bus.slots[1].clip = moverOf ("6", Parameter::volume, tremolo, -1, 400.0);
    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.at (1).fades.size() == 1u);
    CHECK (walked.steps[1].fades[0].sends.at ("return:0") == doctest::Approx (-12.0).epsilon (0.01));
    CHECK (walked.steps[1].fades[0].duration == doctest::Approx (100.0).epsilon (0.02));
    CHECK (saidOf (walked, "more often than there are cues"));
}

TEST_CASE ("walk: a bus another bus feeds is fed (proofread 2026-12-28)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    auto last = bus;
    last.id = "7";
    last.name = "7 track in";
    last.input.trackId = "6";
    bus.output.kind = Routing::Kind::track;
    bus.output.trackId = "7";
    source.slots[1].clip = clipOf ("bed", 0.0, 20.0);
    last.slots[0].clip = moverOf ("7", Parameter::volume, { { 0.0, minus6 } });
    set.tracks = { source, bus, last };
    const auto walked = walk (set);
    CHECK_FALSE (saidOf (walked, "nothing feeds it"));
    CHECK (saidOf (walked, "nothing is playing on"));
}

TEST_CASE ("walk: a bus's curve under an unwarped clip is on the room's beats, whatever tempo its markers have (proofread 2026-12-28)")
{
    //  A set at 90, a drone whose markers say 120, and a bus down over eight beats: 5.33 s of the file.
    auto set = setOf (1);
    set.tempo = 90.0;
    auto [source, bus] = pairOf (1);
    auto drone = clipOf ("drone", 0.0, 10.0);
    drone.warped = false;
    source.slots[0].clip = drone;
    bus.slots[0].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, floorGain } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    const auto& lane = walked.steps.at (0).sounds.at (0).levelLane;
    REQUIRE (lane.size() >= 2u);
    const auto silent = std::find_if (lane.begin(), lane.end(), [] (const CurvePoint& point) { return point.db < -69.0; });
    REQUIRE (silent != lane.end());
    CHECK (silent->seconds == doctest::Approx (16.0 / 3.0).epsilon (0.02));
}

//==============================================================================
/*  THE SAME, READ AGAIN (206 read again, 2026-12-28): thirteen sets the one rule
    did not hold for, and then the rule itself, asked of three hundred small sets
    beside a mixer written out here. */
namespace
{
    /*  WHERE THE SHOW HAS A SOUND ON A MIX once a scene is over, in dB, silence as
        -120: the cue's rows and the ends of its lanes, and what each fade leaves,
        in the order they begin. Or at a second of the file while it still plays, where
        its clip draws something at its end (audit 2027-01-02, C28) - with the fades as
        far as they have got by then, or all of them over (`isOver`), as a loop has them. */
    double heardOn (const Walk& walked, const std::string& key, const std::string& mix, std::size_t afterStep, double second = -1.0, bool isOver = false)
    {
        const auto laneAt = [second] (const std::vector<CurvePoint>& lane)
        {
            if (lane.empty())
                return 0.0;

            if (second < 0.0)
                return lane.back().db;

            for (std::size_t n = 1; n < lane.size(); ++n)
                if (const auto& a = lane[n - 1], &b = lane[n]; second <= b.seconds)
                    return second <= a.seconds ? a.db : a.db + (b.db - a.db) * (second - a.seconds) / (b.seconds - a.seconds);

            return lane.back().db;
        };

        const Sound* sound = nullptr;
        auto level = 0.0, laned = 0.0;
        std::map<std::string, double> sends, sendLanes;

        for (std::size_t at = 0; at <= afterStep && at < walked.steps.size(); ++at)
        {
            for (const auto& one : walked.steps[at].sounds)
                if (one.key == key)
                {
                    sound = &one;
                    level = one.levelDb;
                    laned = laneAt (one.levelLane);

                    for (const auto& send : one.sends)
                    {
                        sends[send.mix] = send.levelDb;
                        sendLanes[send.mix] = laneAt (send.lane);
                    }
                }

            std::vector<const FadeOut*> fades;

            for (const auto& fade : walked.steps[at].fades)
                if (fade.target == key && ! fade.rate.has_value())
                    fades.push_back (&fade);

            std::stable_sort (fades.begin(), fades.end(), [] (const FadeOut* a, const FadeOut* b) { return a->wait < b->wait; });

            for (const auto* fade : fades)
            {
                if (fade->stopWhenDone && (second < 0.0 || isOver || fade->wait + fade->duration <= second))
                    return -120.0;

                const auto part = second < 0.0 || isOver ? 1.0 : std::clamp ((second - fade->wait) / fade->duration, 0.0, 1.0);

                if (part <= 0.0)
                    continue;

                const auto far = [&] (const std::vector<std::pair<double, double>>& shape)
                {
                    std::pair<double, double> before { 0.0, 0.0 };

                    for (const auto& point : shape)
                    {
                        if (part <= point.first)
                            return before.second + (point.second - before.second) * (part - before.first) / std::max (1.0e-9, point.first - before.first);

                        before = point;
                    }

                    return before.second + (1.0 - before.second) * (part - before.first) / std::max (1.0e-9, 1.0 - before.first);
                };

                if (fade->levelMoves)
                {
                    auto to = level + (fade->levelDb - level) * part;

                    for (std::size_t n = 1; part < 1.0 && n < fade->points.size(); ++n)
                        if (const auto& a = fade->points[n - 1], &b = fade->points[n]; part >= a.seconds && part <= b.seconds)
                            to = a.db + (b.db - a.db) * (part - a.seconds) / std::max (1.0e-9, b.seconds - a.seconds);

                    level = to;
                }

                for (const auto& [into, db] : fade->sends)
                    sends[into] = part >= 1.0 ? db : sends[into] + (db - sends[into]) * far (fade->along);
            }

            for (const auto& stop : walked.steps[at].stops)
                if (stop.target == key)
                    return -120.0;
        }

        if (sound != nullptr && sound->directOut == mix && sends.count (mix) == 0)
            return level < -119.0 || laned < -119.0 ? -120.0 : std::max (-120.0, level + laned);

        if (sound == nullptr || sends.count (mix) == 0 || level < -119.0 || laned < -119.0 || sends[mix] < -119.0 || sendLanes[mix] < -119.0)
            return -120.0;

        return std::max (-120.0, level + laned + sends[mix] + sendLanes[mix]);
    }

    //  Where a level's drawing is at a part of its fade.
    double drawnAt (const FadeOut& fade, double part)
    {
        REQUIRE (fade.points.size() >= 2u);

        for (std::size_t at = 1; at < fade.points.size(); ++at)
            if (const auto& a = fade.points[at - 1], &b = fade.points[at]; part <= b.seconds)
                return a.db + (b.db - a.db) * (part - a.seconds) / std::max (1.0e-9, b.seconds - a.seconds);

        return fade.points.back().db;
    }

    /*  AND WHERE IT IS SO MANY SECONDS AFTER THE FIRST GO: the rows as the fades fired
        with it have them, and the lanes, which a loop plays again at every pass. */
    double heardAt (const Walk& walked, const Sound& sound, const std::string& mix, double seconds)
    {
        const auto on = [] (const std::vector<CurvePoint>& lane, double at)
        {
            if (lane.empty())
                return 0.0;

            for (std::size_t n = 1; n < lane.size(); ++n)
                if (const auto& a = lane[n - 1], &b = lane[n]; at <= b.seconds)
                    return at <= a.seconds ? a.db : a.db + (b.db - a.db) * (at - a.seconds) / (b.seconds - a.seconds);

            return lane.back().db;
        };

        const auto* send = sendTo (sound, mix);

        if (send == nullptr)
            return -120.0;

        auto level = sound.levelDb, row = send->levelDb;

        for (const auto& fade : walked.steps.at (0).fades)
        {
            if (fade.target != sound.key || fade.wait > seconds)
                continue;

            const auto part = std::min (1.0, (seconds - fade.wait) / fade.duration);

            if (fade.levelMoves)
                level = part < 1.0 && fade.points.size() >= 2u ? drawnAt (fade, part) : level + (fade.levelDb - level) * part;

            if (const auto to = fade.sends.find (mix); to != fade.sends.end())
            {
                std::vector<CurvePoint> shape { { 0.0, 0.0 } };

                for (const auto& [time, far] : fade.along)
                    shape.push_back ({ time, far });

                shape.push_back ({ 1.0, 1.0 });
                row += (to->second - row) * on (shape, part);
            }
        }

        const auto at = sound.loops && seconds > sound.loopOut
                          ? sound.loopIn + std::fmod (seconds - sound.loopIn, sound.loopOut - sound.loopIn) : seconds;
        const auto levelLane = on (sound.levelLane, at), sendLane = on (send->lane, at);
        return std::min ({ level, row, levelLane, sendLane }) < -119.0 ? -120.0 : std::max (-120.0, level + row + levelLane + sendLane);
    }

    bool noTwoAlike (const Walk& walked)
    {
        std::set<std::string> keys;

        for (const auto& step : walked.steps)
            for (const auto& fade : step.fades)
                if (! keys.insert (fade.key).second)
                    return false;

        return true;
    }

    Clip with (Clip clip, const std::string& trackId, Parameter what, std::vector<EnvelopePoint> points, int send = -1)
    {
        clip.envelopes.push_back (envelope (trackId, what, std::move (points), send));
        return clip;
    }
}

TEST_CASE ("walk: a sound Live keeps silent stays silent, whatever a clip does to the bus it goes through (206 read again, 1)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = clipOf ("bed", 0.0, 60.0);
    bus.active = false;
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 10.0, minus6 } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    CHECK (heardOn (walked, walked.steps[0].sounds.at (0).key, "return:0", 1) < -119.0);
    CHECK (saidOf (walked, "switched off in Live"));
}

TEST_CASE ("walk: a fade that ends in a switch is a fade, and a switch that comes on under a rise begins it from the bottom (206 read again, 2)")
{
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    source.slots[0].clip = clipOf ("bed", 0.0, 120.0);
    bus.slots[1].clip = with (moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 20.0, floorGain } }, -1, 40.0),
                              "6", Parameter::active, { { 0.0, 1.0 }, { 20.0, 0.0 } });
    bus.slots[2].clip = with (moverOf ("6", Parameter::volume, { { 0.0, floorGain }, { 10.0, floorGain }, { 30.0, 1.0 } }, -1, 40.0),
                              "6", Parameter::active, { { 0.0, 0.0 }, { 10.0, 1.0 } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);

    REQUIRE (walked.steps[1].fades.size() == 1u);
    const auto& out = walked.steps[1].fades[0];
    CHECK (out.wait == doctest::Approx (0.0));
    CHECK (out.duration == doctest::Approx (10.0));
    CHECK (drawnAt (out, 0.5) == doctest::Approx (-35.0).epsilon (0.02));
    CHECK (out.levelDb < -119.0);
    CHECK_FALSE (out.stopWhenDone);

    //  Ten beats are five seconds, and the rise the ten after them.
    REQUIRE (walked.steps[2].fades.size() == 1u);
    const auto& in = walked.steps[2].fades[0];
    CHECK (in.wait + in.duration == doctest::Approx (15.0));
    CHECK (drawnAt (in, (10.0 - in.wait) / in.duration) == doctest::Approx (-35.0).epsilon (0.02));
    CHECK (drawnAt (in, (4.0 - in.wait) / in.duration) < -119.0);
    CHECK (in.levelDb == doctest::Approx (0.0));
}

TEST_CASE ("walk: two clips with a hand on one track make no two fades of one key (206 read again, 3)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = clipOf ("bed", 0.0, 120.0);
    source.sends[1] = 1.0;
    auto iac = midiTrackOf ("50", 2);
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 20.0, minus6 } }, -1, 40.0);

    SUBCASE ("a fader and a send")
    {
        iac.slots[1].clip = midiClipOf ("send", "50", 12, { { 0.0, 127.0 }, { 8.0, 0.0 } }, 40.0);
        set.mappings = { mappingOf (12, "6", Parameter::send) };
        set.mappings[0].target.sendIndex = 0;
        set.tracks = { source, bus, iac };
        const auto walked = walk (set);
        CHECK (noTwoAlike (walked));
        CHECK (heardOn (walked, walked.steps.at (0).sounds.at (0).key, "return:0", 1) < -69.0);
        CHECK (heardOn (walked, walked.steps[0].sounds[0].key, "return:1", 1) == doctest::Approx (0.0));
    }

    SUBCASE ("a fader, and a switch off for ten seconds")
    {
        source.sends[1] = floorGain;
        iac.slots[1].clip = midiClipOf ("gap", "50", 16, { { 0.0, 0.0 }, { 20.0, 0.0 }, { 20.0, 127.0 } }, 40.0);
        set.mappings = { mappingOf (16, "6", Parameter::active) };
        set.tracks = { source, bus, iac };
        const auto walked = walk (set);
        CHECK (noTwoAlike (walked));
        CHECK (heardOn (walked, walked.steps.at (0).sounds.at (0).key, "return:0", 1) == doctest::Approx (-6.0).epsilon (0.01));
    }
}

TEST_CASE ("walk: a clip that holds a bus where the last one was to leave it puts it there, for that one may be caught half way (206 read again, 4)")
{
    auto set = setOf (4);
    auto [source, bus] = pairOf (4);
    source.sends[1] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 120.0);
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 10.0, 0.1 }, { 50.0, 0.1 }, { 60.0, 1.0 } }, -1, 80.0);
    auto then = std::size_t { 2 };

    SUBCASE ("at once")                 { }
    SUBCASE ("after a stop button")     { bus.slots[2].hasStop = true; then = 3; }

    bus.slots[then].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == then + 1u);
    REQUIRE (walked.steps[1].fades.size() == 2u);
    REQUIRE (walked.steps[then].fades.size() == 1u);
    const auto& put = walked.steps[then].fades[0];
    CHECK (put.wait == doctest::Approx (0.0));
    CHECK (put.duration < 0.1);
    CHECK (put.sends.at ("return:0") == doctest::Approx (0.0));
    CHECK_FALSE (put.levelMoves);

    //  And its rise, wherever the stop is, comes no more.
    auto stopped = 0;

    for (const auto& step : walked.steps)
        for (const auto& stop : step.stops)
            stopped += stop.target == walked.steps[1].fades[1].key ? 1 : 0;

    CHECK (stopped == 1);
}

TEST_CASE ("walk: what is called off is the curve of the clip that is replaced, and not another clip's (206 read again, 5)")
{
    //  5 into 6 into 7: 6 dips its own send until 20 s, 7 its fader until 50.
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    auto last = bus;
    last.id = "7";
    last.name = "7 track in";
    last.input.trackId = "6";
    last.sends = { floorGain, 1.0 };
    bus.output.kind = Routing::Kind::track;
    bus.output.trackId = "7";
    source.output.trackId = "6";
    source.slots[0].clip = clipOf ("bed", 0.0, 200.0);
    bus.slots[1].clip = moverOf ("6", Parameter::send, { { 0.0, 1.0 }, { 4.0, 0.1 }, { 40.0, 0.1 }, { 44.0, 1.0 } }, 0, 200.0);
    last.slots[1].clip = moverOf ("7", Parameter::volume, { { 0.0, 1.0 }, { 4.0, 0.1 }, { 100.0, 0.1 }, { 104.0, 1.0 } }, -1, 200.0);
    std::string itsOwn, others;

    SUBCASE ("the longer replaced")   { last.slots[2].clip = moverOf ("7", Parameter::volume, { { 0.0, 0.1 } }); itsOwn = "return:1"; others = "return:0"; }
    SUBCASE ("the shorter replaced")  { bus.slots[2].clip = moverOf ("6", Parameter::send, { { 0.0, 0.1 } }, 0); itsOwn = "return:0"; others = "return:1"; }

    set.tracks = { source, bus, last };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);
    auto rises = 0;

    for (const auto& fade : walked.steps[1].fades)
        if (fade.wait > 1.0)
        {
            const auto stopped = std::any_of (walked.steps[2].stops.begin(), walked.steps[2].stops.end(),
                                              [&fade] (const StopOut& stop) { return stop.target == fade.key; });
            CHECK (stopped == (fade.sends.count (itsOwn) != 0));
            CHECK (fade.sends.count (itsOwn) + fade.sends.count (others) == 1u);
            ++rises;
        }

    CHECK (rises == 2);
}

TEST_CASE ("walk: what a way does not cross is not on the cue's level, where a clip opens that way while it plays (206 read again, 6)")
{
    auto set = setOf (2);
    set.master = masterOn (2, 1.0);

    SUBCASE ("a microphone in a group at -12, its own send opened by its clip")
    {
        auto band = trackOf ("G", "Band", 2, 2);
        band.kind = Track::Kind::group;
        band.output.kind = Routing::Kind::master;
        band.volume = minus12;
        auto mic = trackOf ("5", "mic", 2, 2);
        mic.monitoring = Track::Monitoring::in;
        mic.input.kind = Routing::Kind::external;
        mic.input.channel = 0;
        mic.groupId = "G";
        mic.output.kind = Routing::Kind::group;
        mic.slots[1].clip = moverOf ("5", Parameter::send, { { 0.0, floorGain }, { 4.0, 1.0 } }, 0);
        auto wind = trackOf ("9", "wind", 2, 2);
        wind.sends[1] = 1.0;
        wind.slots[0].clip = clipOf ("wind", 0.0, 60.0);
        set.tracks = { band, mic, wind };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 2u);
        CHECK (heardOn (walked, "live:5", "return:0", 1) == doctest::Approx (0.0));
        CHECK (heardOn (walked, "live:5", "master", 1) == doctest::Approx (-12.0).epsilon (0.01));
    }

    SUBCASE ("a send before the fader, raised as the fader goes to the bottom: heard there, and not stopped")
    {
        set.sendsPre = { true, false };
        auto [source, bus] = pairOf (2);
        source.slots[0].clip = clipOf ("bed", 0.0, 60.0);
        bus.sends = { floorGain, 1.0 };
        bus.slots[1].clip = with (moverOf ("6", Parameter::send, { { 0.0, floorGain }, { 8.0, 1.0 } }, 0),
                                  "6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, floorGain } });
        set.tracks = { source, bus };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 2u);
        const auto& key = walked.steps[0].sounds.at (0).key;
        CHECK (heardOn (walked, key, "return:0", 1) == doctest::Approx (0.0));
        CHECK (heardOn (walked, key, "return:1", 1) < -69.0);
    }
}

TEST_CASE ("walk: a fader the level contains goes as far as the clip's end lets it, as a send does (206 read again, 7)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = clipOf ("bed", 0.0, 60.0);
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 20.0, floorGain } }, -1, 16.0);
    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.at (1).fades.size() == 1u);
    const auto& fade = walked.steps[1].fades[0];
    CHECK (fade.duration == doctest::Approx (8.0));
    CHECK (fade.levelDb == doctest::Approx (-56.0).epsilon (0.01));
    CHECK_FALSE (fade.stopWhenDone);
}

TEST_CASE ("walk: a sound launched with a clip that switches its bus off two seconds later is silent from then (206 read again, 8)")
{
    auto set = setOf (1);
    auto [source, bus] = pairOf (1);
    source.slots[0].clip = clipOf ("bed", 0.0, 60.0);
    bus.slots[0].clip = moverOf ("6", Parameter::active, { { 0.0, 1.0 }, { 4.0, 0.0 } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    const auto& sound = walked.steps.at (0).sounds.at (0);
    CHECK (sound.levelDb == doctest::Approx (0.0));
    REQUIRE (walked.steps[0].fades.size() == 1u);
    CHECK (walked.steps[0].fades[0].target == sound.key);
    CHECK (walked.steps[0].fades[0].wait == doctest::Approx (2.0));
    CHECK (walked.steps[0].fades[0].levelDb < -119.0);
}

TEST_CASE ("walk: a clip that leaves everything where it is leaves a fade under way alone, and is a GO of the night all the same (206 read again, 9)")
{
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    source.sends[1] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 120.0);
    auto iac = midiTrackOf ("50", 3);
    iac.slots[1].clip = midiClipOf ("out", "50", 11, { { 0.0, 109.0 }, { 60.0, 0.0 } }, 60.0);
    set.mappings = { mappingOf (11, "5", Parameter::volume) };
    bus.slots[2].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 } });
    set.tracks = { source, bus, iac };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);
    REQUIRE (walked.steps[1].fades.size() == 1u);
    CHECK (walked.steps[1].fades[0].duration == doctest::Approx (30.0));
    CHECK (walked.steps[2].fades.empty());
    CHECK (walked.steps[2].number == 3);
}

TEST_CASE ("walk: a sound shut by one clip and opened by a later one while it plays is not stopped between them (206 read again, 10)")
{
    auto set = setOf (4);
    auto mic = trackOf ("5", "mic", 4, 2);
    mic.input.kind = Routing::Kind::external;
    mic.input.channel = 0;
    mic.monitoring = Track::Monitoring::in;
    mic.sends[0] = 1.0;
    mic.slots[1].clip = moverOf ("5", Parameter::volume, { { 0.0, 1.0 }, { 4.0, floorGain } });
    mic.slots[2].clip = moverOf ("5", Parameter::volume, { { 0.0, floorGain }, { 4.0, 1.0 } });
    mic.slots[3].clip = moverOf ("5", Parameter::volume, { { 0.0, 1.0 }, { 4.0, floorGain } });
    auto wind = trackOf ("9", "wind", 4, 2);
    wind.sends[1] = 1.0;
    wind.slots[0].clip = clipOf ("wind", 0.0, 60.0);
    set.tracks = { mic, wind };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 4u);
    CHECK (heardOn (walked, "live:5", "return:0", 1) < -119.0);
    CHECK_FALSE (walked.steps[1].fades.at (0).stopWhenDone);
    CHECK (heardOn (walked, "live:5", "return:0", 2) == doctest::Approx (0.0));

    //  The last of them ends it, as it always did: nothing opens it again.
    CHECK (walked.steps[3].fades.at (0).stopWhenDone);
}

TEST_CASE ("walk: a clip that moves nothing the import carries makes no fade (206 read again, 11)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = clipOf ("bed", 0.0, 60.0);
    source.devices.push_back ({});
    source.devices[0].kind = "Eq8";
    source.devices[0].on = true;
    bus.devices = source.devices;
    bus.slots[1].clip = clipOf ("nothing", 0.0, 20.0);

    SUBCASE ("nothing at all")          { }
    SUBCASE ("a pan")                   { bus.slots[1].clip = moverOf ("6", Parameter::pan, { { 0.0, 0.0 }, { 4.0, 0.5 } }); }
    SUBCASE ("an EQ that is not the cue's")
    {
        bus.slots[1].clip = moverOf ("6", Parameter::device, { { 0.0, 0.0 }, { 4.0, -6.0 } });
        bus.slots[1].clip->envelopes[0].target.deviceIndex = 0;
        bus.slots[1].clip->envelopes[0].target.path = "Bands.1/ParameterA/Gain";
    }

    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    CHECK (walked.steps[1].fades.empty());
}

TEST_CASE ("walk: a send's slope ends at the bottom of Live's fader and begins there, whatever silence it is written as (206 read again, 12)")
{
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    source.sends[1] = 1.0;
    source.slots[0].clip = clipOf ("bed", 0.0, 60.0);
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 20.0, floorGain } }, -1, 30.0);
    bus.slots[2].clip = moverOf ("6", Parameter::volume, { { 0.0, floorGain }, { 20.0, 1.0 } }, -1, 30.0);

    //  Straight in decibels, a fade is half way at half its time: -35 of -70.
    SUBCASE ("down, and up again")
    {
        set.tracks = { source, bus };
        const auto walked = walk (set);
        const auto& down = walked.steps.at (1).fades.at (0);
        CHECK (down.along.empty());
        CHECK (down.sends.at ("return:0") == doctest::Approx (-70.0).epsilon (0.01));
        const auto& up = walked.steps.at (2).fades.back();
        CHECK (up.along.empty());
        CHECK (up.duration == doctest::Approx (10.0).epsilon (0.02));
        CHECK (up.sends.at ("return:0") == doctest::Approx (0.0));
    }

    SUBCASE ("up from a way that was never open")
    {
        bus.volume = floorGain;
        bus.slots[1].clip.reset();
        set.tracks = { source, bus };
        const auto walked = walk (set);
        CHECK (sendTo (walked.steps.at (0).sounds.at (0), "return:0")->levelDb < -119.0);
        REQUIRE (walked.steps.at (1).fades.size() == 1u);
        const auto& up = walked.steps[1].fades[0];
        REQUIRE_FALSE (up.along.empty());

        //  From -120: fifty of the hundred and twenty at once.
        CHECK (up.along.front().first < 0.01);
        CHECK (up.along.front().second == doctest::Approx (50.0 / 120.0).epsilon (0.01));
    }
}

TEST_CASE ("walk: every fader the level contains is one fade, each on its own time (206 read again, 13)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = clipOf ("bed", 0.0, 120.0);

    SUBCASE ("two buses in a chain")
    {
        auto last = bus;
        last.id = "7";
        last.name = "7 track in";
        last.input.trackId = "6";
        bus.sends[0] = floorGain;
        bus.output.kind = Routing::Kind::track;
        bus.output.trackId = "7";
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 20.0, 0.1 } });
        last.slots[1].clip = moverOf ("7", Parameter::volume, { { 0.0, 1.0 }, { 10.0, minus6 } });
        set.tracks = { source, bus, last };
        const auto walked = walk (set);
        REQUIRE (walked.steps.at (1).fades.size() == 1u);
        const auto& fade = walked.steps[1].fades[0];
        CHECK (fade.duration == doctest::Approx (10.0));
        CHECK (drawnAt (fade, 0.25) == doctest::Approx (-8.0).epsilon (0.02));
        CHECK (drawnAt (fade, 0.5) == doctest::Approx (-16.0).epsilon (0.02));
        CHECK (fade.levelDb == doctest::Approx (-26.0).epsilon (0.01));
    }

    SUBCASE ("a fader set at the GO, and a send that takes twenty seconds")
    {
        bus.volume = 0.1;
        bus.slots[1].clip = with (moverOf ("6", Parameter::volume, { { 0.0, 1.0 } }, -1, 60.0), "6", Parameter::send, { { 0.0, 1.0 }, { 40.0, minus6 } }, 0);
        set.tracks = { source, bus };
        const auto walked = walk (set);
        const auto& fades = walked.steps.at (1).fades;
        const auto level = std::find_if (fades.begin(), fades.end(), [] (const FadeOut& fade) { return fade.levelMoves; });
        REQUIRE (level != fades.end());
        CHECK (level->duration < 0.1);
        CHECK (level->levelDb == doctest::Approx (0.0));
        CHECK (heardOn (walked, walked.steps[0].sounds.at (0).key, "return:0", 1) == doctest::Approx (-6.0).epsilon (0.01));
    }

    SUBCASE ("switched twenty times: every one of them is in it")
    {
        std::vector<EnvelopePoint> turns;

        for (int n = 0; n < 40; ++n)
            turns.push_back ({ static_cast<double> (n), n % 2 == 0 ? 0.0 : 1.0 });

        bus.slots[1].clip = moverOf ("6", Parameter::active, turns, -1, 60.0);
        set.tracks = { source, bus };
        const auto walked = walk (set);
        REQUIRE (walked.steps.at (1).fades.size() == 1u);
        const auto& fade = walked.steps[1].fades[0];
        CHECK (drawnAt (fade, (5.25 - fade.wait) / fade.duration) < -119.0);                       // half way from beat 10 to 11,
        CHECK (drawnAt (fade, (5.75 - fade.wait) / fade.duration) == doctest::Approx (0.0));        // and from 11 to 12
        CHECK (heardOn (walked, walked.steps[0].sounds.at (0).key, "return:0", 1) == doctest::Approx (0.0));
    }
}

TEST_CASE ("walk: what a lane cannot carry is a fade fired with the sound: a microphone's own clip, a send under a loop, a MIDI clip's fader (206 read again)")
{
    auto set = setOf (1);
    auto [source, bus] = pairOf (1);

    SUBCASE ("a microphone opened by the clip it is fired with")
    {
        auto mic = trackOf ("5", "mic", 1, 2);
        mic.input.kind = Routing::Kind::external;
        mic.input.channel = 0;
        mic.monitoring = Track::Monitoring::in;
        mic.sends[0] = 1.0;
        mic.volume = floorGain;
        mic.slots[0].clip = moverOf ("5", Parameter::volume, { { 0.0, floorGain }, { 4.0, 1.0 } });
        mic.slots[0].clip->gain = 0.1;              // of a clip nobody hears
        set.tracks = { mic };
        const auto walked = walk (set);
        CHECK (walked.steps.at (0).sounds.at (0).levelDb < -69.0);
        CHECK (heardOn (walked, "live:5", "return:0", 0) == doctest::Approx (0.0));
    }

    SUBCASE ("a send a bus moves under a loop")
    {
        auto drone = clipOf ("drone", 0.0, 16.0);
        drone.loopOn = true;
        source.slots[0].clip = drone;
        source.sends[1] = 1.0;
        bus.slots[0].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus6 } });
        set.tracks = { source, bus };
        const auto walked = walk (set);
        const auto& sound = walked.steps.at (0).sounds.at (0);
        REQUIRE (sendTo (sound, "return:0") != nullptr);
        CHECK (sendTo (sound, "return:0")->lane.empty());
        CHECK (sendTo (sound, "return:0")->levelDb == doctest::Approx (0.0));
        CHECK (heardOn (walked, sound.key, "return:0", 0) == doctest::Approx (-6.0).epsilon (0.01));
    }

    SUBCASE ("a fader a MIDI clip brings up from the bottom")
    {
        source.slots[0].clip = clipOf ("rain", 0.0, 32.0);
        auto iac = midiTrackOf ("50", 1);
        iac.slots[0].clip = midiClipOf ("up", "50", 11, { { 0.0, 0.0 }, { 8.0, 109.0 } });
        set.mappings = { mappingOf (11, "5", Parameter::volume) };
        set.tracks = { source, bus, iac };
        const auto walked = walk (set);
        CHECK (walked.steps.at (0).sounds.at (0).levelDb < -69.0);
        REQUIRE (walked.steps[0].fades.size() == 1u);
        CHECK (walked.steps[0].fades[0].duration == doctest::Approx (4.0));
        CHECK (heardOn (walked, walked.steps[0].sounds[0].key, "return:0", 0) == doctest::Approx (0.0).epsilon (0.01));
    }
}

//==============================================================================
//  The second reading of the same (2026-12-28): what two ways into one mix make of a send.
TEST_CASE ("walk: every way that is shut as a sound starts is in its send, not the first of them alone (second reading 2026-12-28, 1)")
{
    auto set = setOf (2);
    set.master = masterOn (2, 1.0);
    auto band = trackOf ("G", "Band", 2, 2);
    band.kind = Track::Kind::group;
    band.output.kind = Routing::Kind::master;
    band.sends[0] = 1.0;
    auto wind = trackOf ("9", "wind", 2, 2);
    wind.sends[1] = 1.0;
    wind.slots[0].clip = clipOf ("wind", 0.0, 60.0);
    auto mic = trackOf ("5", "mic", 2, 2);
    mic.monitoring = Track::Monitoring::in;
    mic.input.kind = Routing::Kind::external;
    mic.input.channel = 0;
    mic.groupId = "G";
    mic.output.kind = Routing::Kind::group;
    mic.slots[1].clip = moverOf ("5", Parameter::volume, { { 0.0, floorGain }, { 8.0, 1.0 } });
    auto ends = 0.0;

    SUBCASE ("a microphone saved shut, sent to the reverb at -40 and through its group at 0")
    {
        mic.volume = floorGain;
        mic.sends[0] = 0.01;
        ends = 20.0 * std::log10 (1.01);
    }

    SUBCASE ("and saved so low that one of the two is below the bottom of a fader")
    {
        mic.volume = 5.6234132519e-4;       // -65 dB, and sends of -4 and -6
        mic.sends[0] = 0.6309573445;
        band.sends[0] = minus6;
        ends = 20.0 * std::log10 (0.6309573445 + minus6);
    }

    set.tracks = { band, mic, wind };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    CHECK (heardOn (walked, "live:5", "return:0", 0) < -60.0);
    CHECK (std::abs (heardOn (walked, "live:5", "return:0", 1) - ends) < 0.1);
    CHECK (std::abs (heardOn (walked, "live:5", "master", 1)) < 0.1);
}

TEST_CASE ("walk: a file under a bus saved shut is opened by both the ways through it (second reading 2026-12-28, 1)")
{
    auto set = setOf (2);
    set.master = masterOn (2, 1.0);
    auto band = trackOf ("G", "Band", 2, 2);
    band.kind = Track::Kind::group;
    band.output.kind = Routing::Kind::master;
    band.sends[0] = 1.0;
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = clipOf ("bed", 0.0, 60.0);
    bus.volume = floorGain;
    bus.groupId = "G";
    bus.output.kind = Routing::Kind::group;
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, floorGain }, { 8.0, 1.0 } });
    set.tracks = { band, source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    CHECK (heardOn (walked, walked.steps[0].sounds.at (0).key, "return:0", 1) == doctest::Approx (6.02).epsilon (0.01));
}

TEST_CASE ("walk: a way a switch holds off is in no lane, beside another that is shut as the sound starts and has a curve (second reading 2026-12-28, 1)")
{
    /*  5 into 6 into 7, both sent to Face. 7 is muted by the first scene and stays so; under
        that the second launches 5, shut, and the third opens it. */
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    auto last = bus;
    last.id = "7";
    last.name = "7 track in";
    last.input.trackId = "6";
    last.slots[0].clip = moverOf ("7", Parameter::active, { { 0.0, 1.0 }, { 2.0, 0.0 } });
    bus.output.kind = Routing::Kind::track;
    bus.output.trackId = "7";
    auto wind = trackOf ("9", "wind", 3, 2);
    wind.sends[1] = 1.0;
    wind.slots[0].clip = clipOf ("wind", 0.0, 60.0);
    auto iac = midiTrackOf ("50", 3);

    SUBCASE ("a file under 6, its fader shut and its send falling to -40")
    {
        source.slots[1].clip = clipOf ("bed", 0.0, 400.0);
        bus.volume = floorGain;
        bus.slots[1].clip = moverOf ("6", Parameter::send, { { 0.0, 1.0 }, { 8.0, 0.01 } }, 0);
        bus.slots[2].clip = moverOf ("6", Parameter::volume, { { 0.0, floorGain }, { 8.0, 1.0 } });
        set.tracks = { source, bus, last, wind };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 3u);
        const auto& sound = walked.steps[1].sounds.at (0);
        CHECK (heardOn (walked, sound.key, "return:0", 1) < -60.0);
        CHECK (heardOn (walked, sound.key, "return:0", 2) == doctest::Approx (-40.0).epsilon (0.01));
        CHECK_FALSE (saidOf (walked, "paths at once"));
    }

    SUBCASE ("a loop whose own send pulses, its track shut until a MIDI clip opens it")
    {
        auto loop = with (clipOf ("loop", 0.0, 16.0), "5", Parameter::send, { { 0.0, 1.0 }, { 4.0, 1.0 }, { 8.0, 0.01 }, { 12.0, 0.01 }, { 16.0, 1.0 } }, 0);
        loop.loopOn = true;
        source.slots[1].clip = loop;
        source.volume = floorGain;
        bus.sends[0] = floorGain;
        iac.slots[2].clip = midiClipOf ("up", "50", 11, { { 0.0, 0.0 }, { 8.0, 109.0 } });
        set.mappings = { mappingOf (11, "5", Parameter::volume) };
        set.tracks = { source, bus, last, wind, iac };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 3u);
        const auto& sound = walked.steps[1].sounds.at (0);
        CHECK (heardOn (walked, sound.key, "return:0", 2) == doctest::Approx (0.0).epsilon (0.01));
        const auto* send = sendTo (sound, "return:0");
        REQUIRE (send != nullptr);
        REQUIRE_FALSE (send->lane.empty());
        const auto lowest = std::min_element (send->lane.begin(), send->lane.end(), [] (const CurvePoint& a, const CurvePoint& b) { return a.db < b.db; });
        CHECK (send->levelDb + lowest->db == doctest::Approx (-40.0).epsilon (0.01));
        CHECK_FALSE (saidOf (walked, "paths at once"));
        CHECK_FALSE (saidOf (walked, "near it elsewhere"));
    }
}

TEST_CASE ("walk: two ways into one mix, a curve on each, are one sum: all of it on the lane or none (second reading 2026-12-28, 2)")
{
    //  5 is sent to Face by itself, and through 6: 5's own curve on one, 6's clip on the other. Two beats a second.
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.sends[0] = 1.0;
    auto bed = clipOf ("bed", 0.0, 400.0);
    std::vector<std::pair<double, double>> live;        // a second, and what Live has there
    auto after = 0.0;                                   // and once the second scene is over
    auto later = false;

    const auto sum = [] (double a, double b) { return 20.0 * std::log10 (std::pow (10.0, a / 20.0) + std::pow (10.0, b / 20.0)); };

    SUBCASE ("a loop that pulses, under a bus its clip holds at -40")
    {
        bed = with (clipOf ("loop", 0.0, 16.0), "5", Parameter::send, { { 0.0, 1.0 }, { 4.0, 1.0 }, { 4.0, floorGain }, { 12.0, floorGain }, { 12.0, 1.0 }, { 16.0, 1.0 } }, 0);
        bed.loopOn = true;
        bus.slots[0].clip = moverOf ("6", Parameter::volume, { { 0.0, 0.01 } });
        live = { { 1.0, sum (0.0, -40.0) }, { 4.0, -40.0 }, { 7.0, sum (0.0, -40.0) }, { 12.0, -40.0 } };
    }

    SUBCASE ("and under one that takes four seconds to get there")
    {
        bed = with (clipOf ("loop", 0.0, 16.0), "5", Parameter::send, { { 0.0, 1.0 }, { 4.0, 1.0 }, { 4.0, floorGain }, { 12.0, floorGain }, { 12.0, 1.0 }, { 16.0, 1.0 } }, 0);
        bed.loopOn = true;
        bus.slots[0].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, 0.01 } });
        live = { { 5.0, -40.0 }, { 7.0, sum (0.0, -40.0) }, { 12.0, -40.0 } };
    }

    SUBCASE ("a loop that swells, under a bus its clip holds at -12")
    {
        bed = with (clipOf ("loop", 0.0, 16.0), "5", Parameter::send, { { 0.0, minus6 }, { 8.0, 1.0 }, { 16.0, minus6 } }, 0);
        bed.loopOn = true;
        bus.slots[0].clip = moverOf ("6", Parameter::volume, { { 0.0, minus12 } });
        live = { { 0.0, sum (-6.0, -12.0) }, { 4.0, sum (0.0, -12.0) }, { 12.0, sum (0.0, -12.0) } };
    }

    SUBCASE ("a bus that falls to the bottom, its fader brought back and its send not")
    {
        bus.slots[0].clip = with (moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 16.0, floorGain } }), "6", Parameter::send, { { 0.0, 1.0 }, { 16.0, floorGain } }, 0);
        live = { { 0.0, sum (0.0, 0.0) }, { 1.0, sum (0.0, -17.5) }, { 4.0, 0.0 }, { 30.0, 0.0 } };
        later = true;
    }

    SUBCASE ("a bus that falls and is brought back, beside a curve of the sound's own that ends at -12")
    {
        bed = with (bed, "5", Parameter::send, { { 0.0, 1.0 }, { 8.0, minus12 } }, 0);
        bus.slots[0].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 16.0, floorGain } });
        live = { { 0.0, sum (0.0, 0.0) }, { 2.0, sum (-6.0, -17.5) }, { 30.0, -12.0 } };
        later = true;
        after = sum (-12.0, 0.0);
    }

    if (later)
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, floorGain }, { 16.0, 1.0 } });

    source.slots[0].clip = bed;
    set.tracks = { source, bus };
    const auto walked = walk (set);
    const auto& sound = walked.steps.at (0).sounds.at (0);

    for (const auto& moment : live)
    {
        const auto show = heardAt (walked, sound, "return:0", moment.first);
        INFO ("at " << moment.first << " s: Live " << moment.second << " dB, the show " << show);
        CHECK (std::abs (show - moment.second) < 0.4);
    }

    if (later)
        CHECK (std::abs (heardOn (walked, sound.key, "return:0", walked.steps.size() - 1u) - after) < 0.1);
}

TEST_CASE ("walk: a loop launched under a bus clip that holds a level has no fade, and none is said (second reading 2026-12-28, 3)")
{
    auto set = setOf (1);
    auto [source, bus] = pairOf (1);
    auto loop = clipOf ("loop", 0.0, 16.0);
    loop.loopOn = true;
    source.slots[0].clip = loop;
    bus.slots[0].clip = moverOf ("6", Parameter::volume, { { 0.0, minus12 } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    CHECK (walked.steps.at (0).sounds.at (0).levelDb == doctest::Approx (-12.0).epsilon (0.01));
    CHECK (walked.steps[0].fades.empty());
    CHECK_FALSE (saidOf (walked, "a fade fired with it"));
}

TEST_CASE ("walk: a recorded zigzag of any length is thinned without running out of stack, and in a time that ends (second reading 2026-12-28, 4)")
{
    constexpr int many = 12000;
    std::vector<CurvePoint> points;

    //  Dying away: the furthest point is always the next one, as deep as there are points.
    for (int n = 0; n < many; ++n)
        points.push_back ({ 0.5 * n, -30.0 + 25.0 * (many - n) / many * (n % 2 == 0 ? -1.0 : 1.0) });

    const auto thinned = thin (points, 0.1);
    CHECK (thinned.size() > 1000u);
    CHECK (thinned.size() <= points.size());
    CHECK (thinned.front().db == doctest::Approx (points.front().db));
    CHECK (thinned.back().db == doctest::Approx (points.back().db));
}

TEST_CASE ("walk: a curve at a beat past reckoning, of a clip slowed past reckoning, leaves every level a number (second reading 2026-12-28, 5)")
{
    auto set = setOf (1);
    auto [source, bus] = pairOf (1);
    source.sends[0] = 1.0;
    auto bed = clipOf ("bed", 0.0, 1.0e250);
    bed.warped = false;
    bed.pitchCoarse = -3600;
    bed = with (bed, "5", Parameter::volume, { { 0.0, 1.0 }, { 1.0e250, 0.01 } });
    source.slots[0].clip = with (bed, "5", Parameter::send, { { 0.0, 1.0 }, { 1.0e250, 0.01 } }, 0);
    bus.slots[0].clip = moverOf ("6", Parameter::active, { { 0.0, 1.0 }, { 4.0, 0.0 } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    const auto& sound = walked.steps.at (0).sounds.at (0);
    CHECK (std::isfinite (sound.levelDb));

    for (const auto& send : sound.sends)
        CHECK (std::isfinite (send.levelDb));

    for (const auto& fade : walked.steps[0].fades)
    {
        CHECK (std::isfinite (fade.levelDb));
        CHECK (std::isfinite (fade.wait));
        CHECK (std::isfinite (fade.duration));

        for (const auto& send : fade.sends)
            CHECK (std::isfinite (send.second));

        for (const auto& point : fade.along)
            CHECK (std::isfinite (point.first + point.second));

        for (const auto& point : fade.points)
            CHECK (std::isfinite (point.seconds + point.db));
    }
}

//==============================================================================
/*  THE AUDIT OF 2027-01-02, the importer's: a clip's own curve at the end of it, a
    switch caught before its second, a direct out beside another way, a gain past
    +12 dB, and what a clip's end cuts. */
namespace
{
    constexpr double songBeats = 400.0;     // two a second

    //  A fade-in and a fade-out, the commonest drawing there is.
    std::vector<EnvelopePoint> inAndOut (double beats = songBeats)
    {
        return { { 0.0, floorGain }, { 8.0, 1.0 }, { beats - 16.0, 1.0 }, { beats, floorGain } };
    }

    int stopsOf (const Walk& walked)
    {
        auto stops = 0;

        for (const auto& step : walked.steps)
        {
            stops += static_cast<int> (step.stops.size());

            for (const auto& fade : step.fades)
                stops += fade.stopWhenDone ? 1 : 0;
        }

        return stops;
    }
}

TEST_CASE ("walk: a song that fades out at the end of its own clip is where Live has it when a scene moves its bus a minute in (audit 2027-01-02, C28)")
{
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    auto song = clipOf ("song", 0.0, songBeats);

    SUBCASE ("drawn on its own fader, the bus 6 dB down")
    {
        source.slots[0].clip = with (song, "5", Parameter::volume, inAndOut());
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus6 } });
        set.tracks = { source, bus };
        const auto walked = walk (set);
        const auto& key = walked.steps.at (0).sounds.at (0).key;
        CHECK (heardOn (walked, key, "return:0", 0, 60.0) == doctest::Approx (0.0));
        CHECK (heardOn (walked, key, "return:0", 1, 60.0) == doctest::Approx (-6.0).epsilon (0.01));
        CHECK (heardOn (walked, key, "return:0", 1) < -69.0);       // and its own end is there still
        CHECK (stopsOf (walked) == 0);
    }

    SUBCASE ("and drawn to end a bar before the clip does")
    {
        source.slots[0].clip = with (song, "5", Parameter::volume, { { 0.0, floorGain }, { 8.0, 1.0 }, { 380.0, 1.0 }, { 396.0, floorGain } });
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus6 } });
        set.tracks = { source, bus };
        const auto walked = walk (set);
        CHECK (heardOn (walked, walked.steps.at (0).sounds.at (0).key, "return:0", 1, 60.0) == doctest::Approx (-6.0).epsilon (0.01));
    }

    SUBCASE ("its bus, or its own track, switched off for four seconds")
    {
        source.slots[0].clip = with (song, "5", Parameter::volume, inAndOut());
        auto iac = midiTrackOf ("50", 3);

        SUBCASE ("the bus")   { bus.slots[1].clip = moverOf ("6", Parameter::active, { { 0.0, 0.0 }, { 8.0, 1.0 } }); }
        SUBCASE ("the track")
        {
            iac.slots[1].clip = midiClipOf ("mute", "50", 11, { { 0.0, 0.0 }, { 8.0, 127.0 }, { 9.0, 127.0 } }, 12.0);
            set.mappings = { mappingOf (11, "5", Parameter::active) };
        }

        set.tracks = { source, bus, iac };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 2u);
        REQUIRE_FALSE (walked.steps[1].fades.empty());
        CHECK (heardOn (walked, walked.steps[0].sounds.at (0).key, "return:0", 1, 60.0) == doctest::Approx (0.0));
    }

    SUBCASE ("its own send the one that fades, and the bus beside it taken to the bottom")
    {
        source.sends[1] = 1.0;
        source.slots[0].clip = with (song, "5", Parameter::send, { { 0.0, 1.0 }, { 384.0, 1.0 }, { 400.0, floorGain } }, 1);
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, floorGain } });
        set.tracks = { source, bus };
        const auto walked = walk (set);
        const auto& key = walked.steps.at (0).sounds.at (0).key;
        CHECK (stopsOf (walked) == 0);
        CHECK (heardOn (walked, key, "return:1", 1, 60.0) == doctest::Approx (0.0));
        CHECK (heardOn (walked, key, "return:0", 1, 60.0) < -69.0);
    }

    SUBCASE ("the fade-out on the fader, a send before the fader, and a reverb opened on its bus")
    {
        set.sendsPre = { true, false };
        source.sends[0] = 1.0;
        bus.sends[0] = floorGain;
        source.slots[0].clip = with (song, "5", Parameter::volume, { { 0.0, 1.0 }, { 384.0, 1.0 }, { 400.0, floorGain } });
        bus.slots[1].clip = moverOf ("6", Parameter::send, { { 0.0, floorGain }, { 8.0, minus6 } }, 1);
        set.tracks = { source, bus };
        const auto walked = walk (set);
        const auto& key = walked.steps.at (0).sounds.at (0).key;
        CHECK (heardOn (walked, key, "return:1", 1, 60.0) == doctest::Approx (-6.0).epsilon (0.01));
        CHECK (heardOn (walked, key, "return:0", 1, 60.0) == doctest::Approx (0.0));
    }

    SUBCASE ("the curve on the bus that is launched with it, as long as the song, and the group over them moved")
    {
        auto band = trackOf ("G", "Band", 3, 2);
        band.kind = Track::Kind::group;
        band.sends[0] = 1.0;
        bus.sends[0] = floorGain;
        bus.groupId = "G";
        bus.output.kind = Routing::Kind::group;
        source.slots[0].clip = song;
        bus.slots[0].clip = moverOf ("6", Parameter::volume, inAndOut(), -1, songBeats);
        auto iac = midiTrackOf ("50", 3);
        iac.slots[1].clip = midiClipOf ("down", "50", 11, { { 0.0, 109.0 }, { 8.0, 54.5 } });
        set.mappings = { mappingOf (11, "G", Parameter::volume) };
        set.tracks = { band, source, bus, iac };
        const auto walked = walk (set);
        const auto& key = walked.steps.at (0).sounds.at (0).key;
        CHECK (heardOn (walked, key, "return:0", 1, 60.0) == doctest::Approx (-35.0).epsilon (0.02));
        CHECK (stopsOf (walked) == 0);
    }
}

TEST_CASE ("walk: a loop whose own clip swells and dies at every pass is neither silenced nor stopped as its bus is moved (audit 2027-01-02, C28)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    auto loop = clipOf ("loop", 0.0, 16.0);
    loop.loopOn = true;

    SUBCASE ("its fader, the bus 6 dB down")
    {
        source.slots[0].clip = with (loop, "5", Parameter::volume, { { 0.0, floorGain }, { 8.0, 1.0 }, { 16.0, floorGain } });
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus6 } });
        set.tracks = { source, bus };
        const auto walked = walk (set);
        CHECK (heardOn (walked, walked.steps.at (0).sounds.at (0).key, "return:0", 1, 4.0) == doctest::Approx (-6.0).epsilon (0.01));
    }

    SUBCASE ("its send into the reverb, the bus gone")
    {
        source.slots[0].clip = with (loop, "5", Parameter::send, { { 0.0, 1.0 }, { 4.0, 1.0 }, { 4.0, floorGain }, { 16.0, floorGain } }, 1);
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, floorGain } });
        set.tracks = { source, bus };
        const auto walked = walk (set);
        CHECK (stopsOf (walked) == 0);
        CHECK (heardOn (walked, walked.steps.at (0).sounds.at (0).key, "return:1", 1, 1.0) == doctest::Approx (0.0));
    }
}

TEST_CASE ("walk: a sound its own clip has taken to silence long before its end is left as it is by what moves its bus (audit 2027-01-02, C28)")
{
    //  Silent from the fourth second of two hundred: its level's row is not touched, nor is it stopped.
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = with (clipOf ("song", 0.0, songBeats), "5", Parameter::volume, { { 0.0, 1.0 }, { 8.0, floorGain } });
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus6 } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    CHECK (stopsOf (walked) == 0);

    for (const auto& fade : walked.steps[1].fades)
        CHECK (fade.levelDb > -119.0);
}

TEST_CASE ("walk: the end of a song is the song's, and no other sound's, nor one's launched later (audit 2027-01-02, C28 read by others)")
{
    //  5 into 6 into 7, which goes to Face; 8 beside 5. A bus closes the music with the song.
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    auto last = bus;
    last.id = "7";
    last.name = "7 track in";
    last.input.trackId = "6";
    bus.sends[0] = floorGain;
    bus.output.kind = Routing::Kind::track;
    bus.output.trackId = "7";
    auto beside = trackOf ("8", "8", 3, 2);
    beside.output.kind = Routing::Kind::track;
    beside.output.trackId = "6";
    const std::vector<EnvelopePoint> closes { { 0.0, 1.0 }, { 384.0, 1.0 }, { 400.0, floorGain } };
    const auto duck = [] { return moverOf ("7", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus12 } }); };
    auto loop = clipOf ("bed", 0.0, 16.0);
    loop.loopOn = true;

    SUBCASE ("a bed that loops under the same bus closes with it, whatever is moved meanwhile")
    {
        beside.slots[0].clip = loop;
        source.slots[1].clip = clipOf ("song", 0.0, songBeats);
        bus.slots[1].clip = moverOf ("6", Parameter::volume, closes, -1, songBeats);
        last.slots[2].clip = duck();
        set.tracks = { source, bus, last, beside };
        const auto walked = walk (set);
        const auto bed = walked.steps.at (0).sounds.at (0).key, song = walked.steps.at (1).sounds.at (0).key;
        CHECK (heardOn (walked, bed, "return:0", 2, 10.0, true) < -119.0);
        CHECK (heardOn (walked, song, "return:0", 2, 60.0) == doctest::Approx (-12.0).epsilon (0.01));
        CHECK (heardOn (walked, song, "return:0", 2) < -69.0);
    }

    SUBCASE ("launched with the song, the same")
    {
        beside.slots[0].clip = loop;
        source.slots[0].clip = clipOf ("song", 0.0, songBeats);
        bus.slots[0].clip = moverOf ("6", Parameter::volume, closes, -1, songBeats);
        last.slots[1].clip = duck();
        set.tracks = { source, bus, last, beside };
        const auto walked = walk (set);
        CHECK (heardOn (walked, "sound:" + set.scenes[0].id + ":8", "return:0", 1, 10.0, true) < -119.0);
        CHECK (heardOn (walked, "sound:" + set.scenes[0].id + ":5", "return:0", 1, 60.0) == doctest::Approx (-12.0).epsilon (0.01));
    }

    SUBCASE ("a song that closes its own switch three quarters in is silent from there, whatever its bus does")
    {
        source.slots[0].clip = with (clipOf ("song", 0.0, songBeats), "5", Parameter::active, { { 0.0, 1.0 }, { 300.0, 0.0 } });
        last.slots[1].clip = duck();
        set.tracks = { source, bus, last };
        const auto walked = walk (set);
        CHECK (heardOn (walked, walked.steps.at (0).sounds.at (0).key, "return:0", 1, 180.0) < -119.0);
    }

    SUBCASE ("what is launched after a song finds its fader, its send and its bus where they ended")
    {
        source.sends[0] = 1.0;
        source.slots[0].clip = with (clipOf ("thunder", 0.0, 40.0), "5", Parameter::send, { { 0.0, 1.0 }, { 32.0, 1.0 }, { 40.0, floorGain } }, 1);
        bus.slots[0].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 30.0, 1.0 }, { 40.0, minus12 } }, -1, 40.0);
        source.slots[1].clip = clipOf ("rain", 0.0, songBeats);
        beside.slots[1].clip = loop;
        last.slots[2].clip = moverOf ("7", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus6 } });
        source.sends[0] = floorGain;
        set.tracks = { source, bus, last, beside };
        const auto walked = walk (set);
        const auto rain = "sound:" + set.scenes[1].id + ":5", bed = "sound:" + set.scenes[1].id + ":8";
        CHECK (heardOn (walked, rain, "return:1", 1) < -69.0);
        CHECK (heardOn (walked, rain, "return:0", 1) == doctest::Approx (-12.0).epsilon (0.01));
        CHECK (heardOn (walked, bed, "return:0", 1) == doctest::Approx (-12.0).epsilon (0.01));
        CHECK (heardOn (walked, bed, "return:0", 2) == doctest::Approx (-18.0).epsilon (0.01));
    }
}

TEST_CASE ("walk: a song its own clip takes down before its half is muted, closed and ducked with its bus till then (audit 2027-01-02, C28 read by others)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.slots[0].clip = with (clipOf ("song", 0.0, songBeats), "5", Parameter::volume, { { 0.0, 1.0 }, { 180.0, 1.0 }, { 190.0, floorGain } });
    auto wanted = -120.0;

    SUBCASE ("muted")       { bus.slots[1].clip = moverOf ("6", Parameter::active, { { 0.0, 0.0 } }); }
    SUBCASE ("closed")      { bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, floorGain } }); }
    SUBCASE ("ducked")      { bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus12 } }); wanted = -12.0; }

    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    const auto& key = walked.steps[0].sounds.at (0).key;
    CHECK (heardOn (walked, key, "return:0", 1, 40.0) == doctest::Approx (wanted).epsilon (0.01));
    CHECK (heardOn (walked, key, "return:0", 1) < -69.0);
    CHECK_FALSE (saidOf (walked, "silent by then"));
}

TEST_CASE ("walk: a song whose own send has closed early on is stopped as its bus closes, and it is said (audit 2027-01-02, C28 read by others)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    source.sends[1] = 1.0;
    source.slots[0].clip = with (clipOf ("song", 0.0, songBeats), "5", Parameter::send, { { 0.0, 1.0 }, { 20.0, floorGain } }, 1);
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, floorGain } });
    set.tracks = { source, bus };
    const auto walked = walk (set);
    CHECK (stopsOf (walked) == 1);
    CHECK (saidOf (walked, "its own clip has closed another by then"));
}

TEST_CASE ("walk: a curve that outlasts its song, or steps away on the song's last beat, is not the song's end (audit 2027-01-02, C28 read by others)")
{
    //  5 into 6 into 7. What 6 does is over two hundred beats after the song is; then 7 is moved.
    for (const auto* how : { "a clip on the bus", "its switch", "a MIDI clip's", "the song's own fader, a step", "the song's own send, a step" })
        for (const bool closes : { false, true })
        {
            const auto word = std::string (how);
            CAPTURE (word);
            CAPTURE (closes);
            auto set = setOf (2);
            auto [source, bus] = pairOf (2);
            auto last = bus;
            last.id = "7";
            last.name = "7 track in";
            last.input.trackId = "6";
            bus.sends[0] = floorGain;
            bus.output.kind = Routing::Kind::track;
            bus.output.trackId = "7";
            auto iac = midiTrackOf ("50", 2);
            set.mappings.push_back (mappingOf (20, "6", Parameter::volume));
            auto song = clipOf ("song", 0.0, songBeats);

            if (word == "a clip on the bus")
                bus.slots[0].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 584.0, 1.0 }, { 600.0, floorGain } }, -1, 600.0);
            else if (word == "its switch")
                bus.slots[0].clip = moverOf ("6", Parameter::active, { { 0.0, 1.0 }, { 590.0, 0.0 } }, -1, 600.0);
            else if (word == "a MIDI clip's")
                iac.slots[0].clip = midiClipOf ("closing", "50", 20, { { 0.0, 109.0 }, { 584.0, 109.0 }, { 600.0, 0.0 } }, 600.0);
            else if (word == "the song's own fader, a step")
                song = with (std::move (song), "5", Parameter::volume, { { 0.0, 1.0 }, { 400.0, 1.0 }, { 400.0, floorGain } });
            else
            {
                source.sends[1] = 1.0;
                song = with (std::move (song), "5", Parameter::send, { { 0.0, 1.0 }, { 400.0, 1.0 }, { 400.0, floorGain } }, 1);
            }

            source.slots[0].clip = song;
            last.slots[1].clip = moverOf ("7", Parameter::volume, { { 0.0, 1.0 }, { 8.0, closes ? floorGain : minus6 } });
            set.tracks = { source, bus, last, iac };
            const auto walked = walk (set);
            REQUIRE (walked.steps.size() == 2u);
            const auto key = walked.steps[0].sounds.at (0).key;
            CHECK (heardOn (walked, key, "return:0", 0, 60.0) == doctest::Approx (0.0).epsilon (0.01));

            if (closes)
                CHECK (heardOn (walked, key, "return:0", 1, 60.0) < -69.0);
            else
                CHECK (heardOn (walked, key, "return:0", 1, 60.0) == doctest::Approx (-6.0).epsilon (0.01));

            CHECK_FALSE (saidOf (walked, "fades out at its very end"));
            CHECK_FALSE (saidOf (walked, "has closed another by then"));

            //  One that is heard on a send of its own still is not stopped.
            if (word == "the song's own send, a step")
            {
                CHECK (stopsOf (walked) == 0);
                CHECK (heardOn (walked, key, "return:1", 1, 60.0) == doctest::Approx (0.0).epsilon (0.01));
            }
        }
}

TEST_CASE ("walk: a curve still on its way that a later scene's move takes the place of is said (audit 2027-01-02, C28 read by others)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    auto last = bus;
    last.id = "7";
    last.name = "7 track in";
    last.input.trackId = "6";
    bus.sends[0] = floorGain;
    bus.output.kind = Routing::Kind::track;
    bus.output.trackId = "7";
    auto iac = midiTrackOf ("50", 2);
    set.mappings.push_back (mappingOf (20, "6", Parameter::volume));
    source.slots[0].clip = clipOf ("song", 0.0, songBeats);
    last.slots[1].clip = moverOf ("7", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus6 } });
    auto isSaid = true;

    SUBCASE ("down to -20 over its second half")
    { iac.slots[0].clip = midiClipOf ("sinking", "50", 20, { { 0.0, 109.0 }, { 230.0, 109.0 }, { 400.0, 78.0 } }, songBeats); }

    SUBCASE ("and not one that is over by then")
    {
        iac.slots[0].clip = midiClipOf ("sinking", "50", 20, { { 0.0, 109.0 }, { 10.0, 109.0 }, { 20.0, 78.0 } }, songBeats);
        isSaid = false;
    }

    SUBCASE ("nor one both of whose ends the next scene has")
    {
        iac.slots[0].clip = midiClipOf ("sinking", "50", 20, { { 0.0, 109.0 }, { 230.0, 109.0 }, { 400.0, 78.0 } }, songBeats);
        iac.slots[1].clip = midiClipOf ("held", "50", 20, { { 0.0, 109.0 } }, songBeats);
        isSaid = false;
    }

    set.tracks = { source, bus, last, iac };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);
    CHECK (saidOf (walked, "is still on its way along a curve of an earlier scene") == isSaid);
}

TEST_CASE ("walk: a song's own end is called off where another clip has its fader by then (audit 2027-01-02, C28 read by others)")
{
    //  Its fade-out is on no lane, a later MIDI clip having the fader; the scene between moves its bus.
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    auto iac = midiTrackOf ("50", 3);
    set.mappings.push_back (mappingOf (20, "5", Parameter::volume));
    source.slots[0].clip = with (clipOf ("song", 0.0, songBeats), "5", Parameter::volume, { { 0.0, 1.0 }, { 384.0, 1.0 }, { 400.0, floorGain } });
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus6 } });
    iac.slots[2].clip = midiClipOf ("held", "50", 20, { { 0.0, 109.0 } }, 600.0);
    set.tracks = { source, bus, iac };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);
    const auto key = walked.steps[0].sounds.at (0).key;
    CHECK (heardOn (walked, key, "return:0", 1, 60.0) == doctest::Approx (-6.0).epsilon (0.01));

    const auto isOnALane = ! walked.steps[0].sounds.at (0).levelLane.empty();

    if (! isOnALane)
        CHECK (stopsOf (walked) >= 1);
}

TEST_CASE ("walk: a switch a clip was to turn some seconds on is turned by the clip that replaces it before then (audit 2027-01-02, C29)")
{
    auto set = setOf (3);
    auto mic = trackOf ("5", "mic", 3, 2);
    mic.input.kind = Routing::Kind::external;
    mic.input.channel = 0;
    mic.monitoring = Track::Monitoring::in;
    mic.sends[0] = 1.0;
    auto wind = trackOf ("9", "wind", 3, 2);
    wind.sends[1] = 1.0;
    wind.slots[0].clip = clipOf ("wind", 0.0, 60.0);

    auto off = true, isMic = true;

    SUBCASE ("a microphone, off")       { }
    SUBCASE ("a microphone, on")        { off = false; }
    SUBCASE ("a file's bus, off")       { isMic = false; }
    SUBCASE ("a file's bus, on")        { isMic = off = false; }

    const auto first = off ? 1.0 : 0.0, then = off ? 0.0 : 1.0;
    auto [source, bus] = pairOf (3);
    source.slots[0].clip = clipOf ("bed", 0.0, songBeats);
    auto& moved = isMic ? mic : bus;
    moved.slots[0].clip = moverOf (moved.id, Parameter::active, { { 0.0, first }, { 16.0, then } });
    moved.slots[1].clip = moverOf (moved.id, Parameter::active, { { 0.0, then } });

    if (isMic)
        set.tracks = { mic, wind };
    else
        set.tracks = { source, bus, wind };

    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 2u);

    //  The first one's turn is called off, as Live's is, and the second has one of its own, at once.
    CHECK (walked.steps[1].stops.size() == 1u);
    REQUIRE (walked.steps[1].fades.size() == 1u);
    CHECK (walked.steps[1].fades[0].wait == doctest::Approx (0.0));
    CHECK (walked.steps[1].fades[0].duration < 0.1);
    CHECK (walked.steps[1].fades[0].levelDb == doctest::Approx (off ? -120.0 : 0.0));
}

TEST_CASE ("walk: an output of its own goes down with its fader wherever the other way out leaves the chain (audit 2027-01-02, C30)")
{
    auto set = setOf (2);
    set.sendsPre = { true, false };

    SUBCASE ("a microphone, its reverb send before the fader, closed by the clip it is fired with")
    {
        auto mic = trackOf ("5", "mic", 2, 2);
        mic.input.kind = Routing::Kind::external;
        mic.input.channel = 0;
        mic.monitoring = Track::Monitoring::in;
        mic.sends[0] = 1.0;
        mic.output.kind = Routing::Kind::external;
        mic.output.stereo = true;
        mic.output.channel = 5;
        mic.slots[0].clip = moverOf ("5", Parameter::volume, { { 0.0, 1.0 }, { 8.0, floorGain } });
        set.tracks = { mic };
        const auto walked = walk (set);
        CHECK (walked.steps.at (0).sounds.at (0).directOut.empty());
        CHECK (heardOn (walked, "live:5", "direct:5", 0) < -69.0);
        CHECK (heardOn (walked, "live:5", "return:0", 0) == doctest::Approx (0.0));
    }

    SUBCASE ("a track with a reverb send, in a group, in a group wired to the speakers and faded out")
    {
        auto band = trackOf ("G", "Band", 2, 2), all = trackOf ("H", "All", 2, 2);
        band.kind = all.kind = Track::Kind::group;
        band.groupId = "H";
        band.output.kind = Routing::Kind::group;
        all.output.kind = Routing::Kind::external;
        all.output.stereo = true;
        all.output.channel = 5;
        auto source = trackOf ("5", "5", 2, 2);
        source.groupId = "G";
        source.output.kind = Routing::Kind::group;
        source.slots[0].clip = clipOf ("bed", 0.0, songBeats);
        auto moved = std::string ("H");

        SUBCASE ("its own send")                                { source.sends[1] = 1.0; }
        SUBCASE ("and the send of the group itself, before its fader")     { all.sends[0] = 1.0; }
        SUBCASE ("and the group between them the one that is faded")       { source.sends[1] = 1.0; moved = "G"; }

        auto iac = midiTrackOf ("50", 2);
        iac.slots[1].clip = midiClipOf ("down", "50", 11, { { 0.0, 109.0 }, { 8.0, 0.0 } });
        set.mappings = { mappingOf (11, moved, Parameter::volume) };
        set.tracks = { band, all, source, iac };
        const auto walked = walk (set);
        const auto& sound = walked.steps.at (0).sounds.at (0);
        CHECK (heardOn (walked, sound.key, "direct:H", 0) == doctest::Approx (0.0));
        CHECK (heardOn (walked, sound.key, "direct:H", 1) < -60.0);
        CHECK (heardOn (walked, sound.key, source.sends[1] > 0.5 ? "return:1" : "return:0", 1) == doctest::Approx (0.0));
        CHECK_FALSE (saidOf (walked, "is not there"));
    }

    SUBCASE ("and where every way crosses the fader that moves, a direct out as it was")
    {
        set.sendsPre = { false, false };
        auto source = trackOf ("5", "5", 2, 2);
        source.sends[0] = 1.0;
        source.output.kind = Routing::Kind::external;
        source.output.stereo = true;
        source.output.channel = 5;
        source.slots[0].clip = clipOf ("bed", 0.0, songBeats);
        auto iac = midiTrackOf ("50", 2);
        iac.slots[1].clip = midiClipOf ("down", "50", 11, { { 0.0, 109.0 }, { 8.0, 54.5 } });
        set.mappings = { mappingOf (11, "5", Parameter::volume) };
        set.tracks = { source, iac };
        const auto walked = walk (set);
        CHECK (walked.steps.at (0).sounds.at (0).directOut == "direct:5");
        REQUIRE (walked.steps.at (1).fades.size() == 1u);
        CHECK (walked.steps[1].fades[0].levelDb == doctest::Approx (-35.0).epsilon (0.02));
    }
}

TEST_CASE ("walk: a clip's gain past +12 dB is on the cue's lane where there is room, reckoned with by every later move, and said where there is none (audit 2027-01-02, C31)")
{
    auto set = setOf (2);
    auto [source, bus] = pairOf (2);
    auto quiet = clipOf ("quiet", 0.0, songBeats);
    quiet.gain = std::pow (10.0, 18.0 / 20.0);
    const auto gainOf = [] (double db) { return std::pow (10.0, db / 20.0); };

    SUBCASE ("its own fader drawn from -18 to -12: +6, as in Live")
    {
        source.slots[0].clip = with (quiet, "5", Parameter::volume, { { 0.0, gainOf (-18.0) }, { 8.0, gainOf (-12.0) } });
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus6 } });
        set.tracks = { source, bus };
        const auto walked = walk (set);
        const auto& sound = walked.steps.at (0).sounds.at (0);
        CHECK (sound.levelDb <= 12.0);
        CHECK (heardOn (walked, sound.key, "return:0", 0) == doctest::Approx (6.0).epsilon (0.01));
        CHECK (heardOn (walked, sound.key, "return:0", 0, 0.0) == doctest::Approx (0.0).epsilon (0.01));
        CHECK (heardOn (walked, sound.key, "return:0", 1) == doctest::Approx (0.0).epsilon (0.01));
        CHECK_FALSE (saidOf (walked, "stops at +12"));
    }

    SUBCASE ("nothing drawn, and the bus at -12 later: said as it starts, and right from then on")
    {
        source.slots[0].clip = quiet;
        bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, minus12 } });
        set.tracks = { source, bus };
        const auto walked = walk (set);
        const auto& key = walked.steps.at (0).sounds.at (0).key;
        CHECK (heardOn (walked, key, "return:0", 0) == doctest::Approx (12.0));
        CHECK (heardOn (walked, key, "return:0", 1) == doctest::Approx (6.0).epsilon (0.01));
        CHECK (saidOf (walked, "stops at +12"));
    }

    SUBCASE ("two ways summed into one send past +12")
    {
        source.sends[0] = bus.sends[0] = 1.99526231;       // +6 each, the top of Live's faders
        bus.volume = 1.99526231;
        source.volume = 1.0;
        source.slots[0].clip = clipOf ("loud", 0.0, songBeats);
        set.tracks = { source, bus };
        const auto walked = walk (set);
        CHECK (saidOf (walked, "stops at +12"));
    }
}

TEST_CASE ("walk: a bus is brought back by a clip whose curve is cut off by its end before it arrives anywhere (audit 2027-01-02, C32)")
{
    auto set = setOf (3);
    auto [source, bus] = pairOf (3);
    source.slots[0].clip = clipOf ("bed", 0.0, songBeats);
    bus.slots[1].clip = moverOf ("6", Parameter::volume, { { 0.0, 1.0 }, { 8.0, floorGain } });
    bus.slots[2].clip = moverOf ("6", Parameter::volume, { { 0.0, floorGain }, { 20.0, 1.0 } }, -1, 16.0);
    set.tracks = { source, bus };
    const auto walked = walk (set);
    REQUIRE (walked.steps.size() == 3u);
    CHECK (stopsOf (walked) == 0);
    CHECK (heardOn (walked, walked.steps[0].sounds.at (0).key, "return:0", 2) == doctest::Approx (-14.0).epsilon (0.01));
}

TEST_CASE ("walk: an EQ's slope and a controller's, cut by the clip's end, take as long as Live plays of them (audit 2027-01-02, C64)")
{
    SUBCASE ("an EQ's gain, from 0 to -12 dB over 36 beats, in a clip of 18")
    {
        auto set = setOf (2);
        auto [source, bus] = pairOf (2);
        Device eq;
        eq.kind = "Eq8";
        eq.on = true;
        bus.devices = { eq };
        source.slots[0].clip = clipOf ("bed", 0.0, songBeats);
        auto down = clipOf ("down", 0.0, 18.0);
        auto curve = envelope ("6", Parameter::device, { { 0.0, 0.0 }, { 36.0, -12.0 } });
        curve.target.deviceIndex = 0;
        curve.target.path = "Bands.3/ParameterA/Gain";
        down.envelopes = { curve };
        bus.slots[1].clip = down;
        set.tracks = { source, bus };
        const auto walked = walk (set);
        REQUIRE (walked.steps.size() == 2u);
        REQUIRE (walked.steps[1].fades.size() == 1u);
        REQUIRE (walked.steps[1].fades[0].eq.size() == 1u);
        CHECK (walked.steps[1].fades[0].eq[0].value == doctest::Approx (-6.0));
        CHECK (walked.steps[1].fades[0].duration == doctest::Approx (9.0));
    }

    SUBCASE ("controller 30, from 0 to 127 over 36 beats, mapped nowhere")
    {
        auto set = setOf (1);
        auto iac = midiTrackOf ("50", 1);
        iac.slots[0].clip = midiClipOf ("desk", "50", 30, { { 0.0, 0.0 }, { 36.0, 127.0 } }, 18.0);
        set.tracks = { iac };
        const auto walked = walk (set);
        const auto& midi = walked.steps.at (0).midi;
        REQUIRE (midi.size() == 2u);
        CHECK (midi[1].from == 0);
        CHECK (midi[1].to == 64);
        CHECK (midi[1].seconds == doctest::Approx (9.0));
        CHECK (midi[1].wait == doctest::Approx (0.0));
    }
}

TEST_CASE ("walk: a microphone whose send a later clip raises is said to wait for it, and not to be lost (audit 2027-01-02, C66)")
{
    auto set = setOf (2);
    auto mic = trackOf ("5", "Mic", 2, 2);
    mic.input.kind = Routing::Kind::external;
    mic.input.channel = 0;
    mic.monitoring = Track::Monitoring::in;
    auto wind = trackOf ("9", "wind", 2, 2);
    wind.sends[1] = 1.0;
    wind.slots[0].clip = clipOf ("wind", 0.0, 60.0);

    SUBCASE ("raised")
    {
        mic.slots[1].clip = moverOf ("5", Parameter::send, { { 0.0, floorGain }, { 8.0, 1.0 } }, 0);
        set.tracks = { mic, wind };
        const auto walked = walk (set);
        CHECK (heardOn (walked, "live:5", "return:0", 1) == doctest::Approx (0.0));
        CHECK_FALSE (saidOf (walked, "reaches no output"));
        CHECK (saidOf (walked, "until a later scene"));
    }

    SUBCASE ("and never raised, as it was")
    {
        set.tracks = { mic, wind };
        CHECK (saidOf (walk (set), "reaches no output"));
    }
}

TEST_CASE ("walk: once every curve is over the show has each sound where Live's mixer has it, on six hundred small sets (206 read again, BZA; second reading 2026-12-28)")
{
    //  Numbers of its own, the same on every machine.
    std::uint32_t seed = 206;
    const auto roll = [&seed] (int sides)
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<int> ((seed >> 16) % static_cast<std::uint32_t> (sides));
    };

    const std::vector<double> gains { 1.0, minus6, minus12, floorGain, 1.0 };
    const auto dbOf = [] (double gain) { return gain <= floorGain * 1.001 ? -1.0e6 : 20.0 * std::log10 (gain); };
    constexpr int many = 600;
    auto notExact = 0;

    for (int n = 0; n < many; ++n)
    {
        CAPTURE (n);
        constexpr std::size_t scenes = 4;
        const auto isMic = n % 3 == 1, isLoop = n % 3 == 2;
        auto set = setOf (scenes);
        set.sendsPre = { roll (4) == 0, roll (4) == 0 };
        set.returns[0].volume = gains[static_cast<std::size_t> (roll (3))];

        /*  5 into 6 into 7, each with its sends: 5 plays, a file, a microphone or a loop,
            and the clips of 6 and 7 - and a microphone's own - move what it goes through. */
        auto [source, bus] = pairOf (scenes);
        auto last = bus;
        last.id = "7";
        last.name = "7 track in";
        last.input.trackId = "6";
        bus.output.kind = Routing::Kind::track;
        bus.output.trackId = "7";
        std::vector<Track*> tracks { &source, &bus, &last };

        if (isMic)
        {
            source.monitoring = Track::Monitoring::in;
            source.input.kind = Routing::Kind::external;
            source.input.channel = 0;
        }

        for (auto* track : tracks)
        {
            track->volume = gains[static_cast<std::size_t> (roll (4))];
            track->sends = { gains[static_cast<std::size_t> (roll (5))], gains[static_cast<std::size_t> (roll (5))] };
            track->active = track == &source || roll (6) != 0;
        }

        //  And the mixer, as the scenes leave it.
        struct Strip { double volume, sends[2]; bool on; };
        std::vector<Strip> mixer;

        for (const auto* track : tracks)
            mixer.push_back ({ track->volume, { track->sends[0], track->sends[1] }, track->active });

        std::vector<std::vector<Strip>> after;

        for (std::size_t scene = 0; scene < scenes; ++scene)
        {
            for (std::size_t at = 0; at < tracks.size(); ++at)
            {
                const auto isSound = at == 0 && ! isMic;

                if (isSound ? scene > 0 : roll (3) == 0)
                    continue;

                auto clip = isSound ? clipOf ("bed", 0.0, isLoop ? 24.0 : 400.0) : clipOf ("move", 0.0, 24.0);
                clip.loopOn = isSound && isLoop;

                for (int what = 0; what < (isSound ? 3 : 4); ++what)
                {
                    if (roll (3) != 0)
                        continue;

                    std::vector<EnvelopePoint> points;

                    for (auto beat = roll (4); beat < 20; beat += 1 + roll (12))
                        points.push_back ({ static_cast<double> (beat), what == 3 ? static_cast<double> (roll (3) != 0)
                                                                                  : gains[static_cast<std::size_t> (roll (5))] });

                    clip.envelopes.push_back (envelope (tracks[at]->id, what == 0 ? Parameter::volume : what == 3 ? Parameter::active : Parameter::send,
                                                        points, what == 1 || what == 2 ? what - 1 : -1));
                    const auto left = points.back().value;

                    if (what == 0)       mixer[at].volume = left;
                    else if (what == 3)  mixer[at].on = left >= 0.5;
                    else                 mixer[at].sends[what - 1] = left;
                }

                tracks[at]->slots[scene].clip = clip;
            }

            after.push_back (mixer);
        }

        //  Beside it, something for the first scene to be a GO of.
        auto wind = trackOf ("9", "wind", scenes, 2);
        wind.sends[1] = 1.0;
        wind.slots[0].clip = clipOf ("wind", 0.0, 60.0);
        set.tracks = { source, bus, last, wind };
        const auto walked = walk (set);
        const auto key = isMic ? std::string ("live:5") : "sound:" + set.scenes[0].id + ":5";
        CHECK (noTwoAlike (walked));

        //  What it cannot do it says: a loop's own curve in a sum another clip moves, a row past +12, a lane that ends in silence.
        if (saidOf (walked, "near it elsewhere") || saidOf (walked, "stops at +12") || saidOf (walked, "ends in silence"))
        {
            ++notExact;
            continue;
        }

        for (std::size_t scene = 0; scene < scenes; ++scene)
        {
            //  The last GO at or before this scene: one that does nothing makes none.
            std::size_t step = 0;

            for (std::size_t at = 0; at < walked.steps.size(); ++at)
                if (walked.steps[at].scene <= static_cast<int> (scene))
                    step = at;

            for (std::size_t into = 0; into < 2; ++into)
            {
                auto gain = 0.0, through = 0.0;
                auto on = true;

                for (const auto& strip : after[scene])
                {
                    on = on && strip.on;
                    const auto db = through + dbOf (strip.sends[into]) + (set.sendsPre[into] ? 0.0 : dbOf (strip.volume));
                    gain += on ? std::pow (10.0, db / 20.0) : 0.0;
                    through += dbOf (strip.volume);
                }

                gain *= set.returns[into].volume;
                const auto live = gain > 0.0 ? 20.0 * std::log10 (gain) : -120.0;
                const auto show = heardOn (walked, key, "return:" + std::to_string (into), step);
                INFO ("scene " << scene << ", return " << into << ": Live " << live << " dB, the show " << show);

                //  A move of a twentieth of a decibel is none, of its level or of its send, and below -55 nobody hears which it is.
                if (std::max (live, show) > -55.0)
                    CHECK (std::abs (live - show) < 0.15);
            }
        }
    }

    CHECK (notExact < many / 6);
}

TEST_CASE ("walk: and while it still plays, its own clip's curve drawn to its end or round a loop, with MIDI clips, gains and an output of its own (audit 2027-01-02, C28 to C32)")
{
    //  Numbers of its own, the same on every machine.
    std::uint32_t seed = 2027;
    const auto roll = [&seed] (int sides)
    {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<int> ((seed >> 16) % static_cast<std::uint32_t> (sides));
    };

    constexpr double floorDb = -70.0, nothing = -1.0e6;
    const std::vector<double> levels { 0.0, -6.0, -12.0, floorDb, 0.0 };
    const auto gainOf = [] (double db) { return db <= floorDb ? floorGain : std::pow (10.0, db / 20.0); };
    constexpr int many = 1500;
    auto notExact = 0;

    struct Curve
    {
        std::vector<std::pair<double, double>> points;      // a beat, and decibels - or nought and one
        bool isSwitch = false;

        //  As Live joins them: straight in decibels, the bottom minus infinity where it rests there.
        double at (double beat) const
        {
            if (beat <= points.front().first)
                return rests (points.front().second);

            for (std::size_t n = 1; n < points.size(); ++n)
                if (const auto& a = points[n - 1], &b = points[n]; beat < b.first)
                    return isSwitch ? a.second : a.second <= -70.0 && b.second <= -70.0 ? -1.0e6
                                                   : a.second + (b.second - a.second) * (beat - a.first) / (b.first - a.first);

            return rests (points.back().second);
        }

        double rests (double db) const { return ! isSwitch && db <= -70.0 ? -1.0e6 : db; }
    };

    for (int n = 0; n < many; ++n)
    {
        CAPTURE (n);
        constexpr std::size_t scenes = 4;
        const auto isMic = n % 4 == 1, isLoop = n % 4 == 2;
        const auto bedBeats = isLoop ? 24.0 : 400.0;
        auto set = setOf (scenes);
        set.sendsPre = { roll (4) == 0, roll (4) == 0 };

        //  5 into 6 into 7, which has outputs of its own one time in three.
        auto [source, bus] = pairOf (scenes);
        auto last = bus;
        last.id = "7";
        last.name = "7 track in";
        last.input.trackId = "6";
        bus.output.kind = Routing::Kind::track;
        bus.output.trackId = "7";
        const auto hasOwn = roll (3) == 0;

        if (hasOwn)
        {
            last.output.kind = Routing::Kind::external;
            last.output.stereo = true;
            last.output.channel = 5;
        }

        std::vector<Track*> tracks { &source, &bus, &last };

        if (isMic)
        {
            source.monitoring = Track::Monitoring::in;
            source.input.kind = Routing::Kind::external;
            source.input.channel = 0;
        }

        //  A strip: its fader, its two sends, and its switch last. And the sound's own curve on each, where it has one.
        using Strip = std::vector<double>;
        std::vector<Strip> mixer;
        std::vector<Curve> itsOwn (4);

        /*  AND WHERE EVERY CURVE ENDS, for what plays on past this sound or is launched
            after it: a bed that loops on 8 beside it, and another song on its own track. */
        std::vector<Strip> ends;
        const auto hasBed = ! isMic && roll (3) == 0, hasNext = ! isMic && ! isLoop && roll (3) == 0;
        constexpr std::size_t nextScene = 2;

        for (auto* track : tracks)
        {
            Strip strip { levels[static_cast<std::size_t> (roll (4))], levels[static_cast<std::size_t> (roll (5))], levels[static_cast<std::size_t> (roll (5))],
                          track == &source || roll (6) != 0 ? 1.0 : 0.0 };
            track->volume = gainOf (strip[0]);
            track->sends = { gainOf (strip[1]), gainOf (strip[2]) };
            track->active = strip[3] > 0.5;
            mixer.push_back (std::move (strip));
        }

        ends = mixer;

        const auto parameterOf = [] (int what) { return what == 0 ? Parameter::volume : what == 3 ? Parameter::active : Parameter::send; };
        const auto curveOf = [&] (bool isSwitch)
        {
            Curve curve;
            curve.isSwitch = isSwitch;

            for (auto beat = roll (4); beat < 20; beat += 1 + roll (12))
                curve.points.push_back ({ static_cast<double> (beat), isSwitch ? static_cast<double> (roll (3) != 0) : levels[static_cast<std::size_t> (roll (5))] });

            return curve;
        };

        auto iac = midiTrackOf ("50", scenes);

        for (int track = 0; track < 3; ++track)
            for (int what = 0; what < 4; ++what)
            {
                auto mapping = mappingOf (10 + 4 * track + what, tracks[static_cast<std::size_t> (track)]->id, parameterOf (what));
                mapping.target.sendIndex = what == 1 || what == 2 ? what - 1 : -1;
                set.mappings.push_back (mapping);
            }

        auto gainDb = 0.0;
        auto usesMidi = false, isLong = false;
        std::vector<std::vector<Strip>> after, afterEnds;
        std::vector<std::vector<Curve>> itsOwnThen;
        std::vector<double> gains;

        for (std::size_t scene = 0; scene < scenes; ++scene)
        {
            //  A MIDI clip first, as a clip of the track's own is the one heard over it.
            if (roll (4) == 0)
            {
                const auto isSongLong = ! isMic && ! isLoop && scene == 0 && roll (2) == 0;
                const auto isLonger = isSongLong && roll (3) == 0;
                Clip clip = midiClipOf ("sent", "50", 0, { { 0.0, 0.0 } }, isLonger ? 600.0 : isSongLong ? 400.0 : 24.0);
                clip.envelopes.clear();

                for (int one = 0; one < 2; ++one)
                {
                    const auto track = static_cast<std::size_t> (roll (3));
                    const auto what = roll (4);
                    const auto controller = 10 + 4 * static_cast<int> (track) + what;
                    auto curve = curveOf (what == 3);
                    const auto before = curve.points.back().second;

                    //  And its end with the song's, or after it.
                    if (isSongLong && roll (2) == 0)
                    {
                        const auto past = isLonger ? 200.0 : 0.0;
                        curve.points.push_back ({ past + 376.0, before });
                        curve.points.push_back ({ past + 400.0, what == 3 ? 0.0 : levels[static_cast<std::size_t> (roll (3) == 0 ? roll (3) : 3)] });
                    }

                    std::vector<EnvelopePoint> points;

                    for (const auto& [beat, db] : curve.points)
                        points.push_back ({ beat, what == 3 ? 127.0 * db : (db + 70.0) / 70.0 * (what == 0 ? 109.0 : 127.0) });

                    if (std::none_of (clip.envelopes.begin(), clip.envelopes.end(), [&] (const Envelope& other)
                                      { return other.target.path == std::to_string (controller); }))
                    {
                        clip.envelopes.push_back (midiClipOf ("sent", "50", controller, points).envelopes.front());
                        mixer[track][static_cast<std::size_t> (what)] = before;
                        ends[track][static_cast<std::size_t> (what)] = curve.points.back().second;
                        usesMidi = true;

                        if (track == 0)
                            itsOwn[static_cast<std::size_t> (what)].points.clear();
                    }
                }

                iac.slots[scene].clip = clip;
            }

            for (std::size_t at = 0; at < tracks.size(); ++at)
            {
                const auto isSound = at == 0 && ! isMic;

                if (isSound ? scene > 0 && ! (hasNext && scene == nextScene) : roll (3) == 0)
                    continue;

                //  A bus's clip is as long as the sound one time in four, and may fade out with it.
                const auto asLong = ! isSound && ! isMic && ! isLoop && scene == 0 && roll (4) == 0;
                const auto isLonger = asLong && roll (3) == 0;
                auto clip = isSound ? clipOf ("bed", 0.0, bedBeats) : clipOf ("move", 0.0, isLonger ? 600.0 : asLong ? 400.0 : 24.0);
                clip.loopOn = isSound && isLoop;
                clip.file.frames = static_cast<std::int64_t> (48000.0 * 0.5 * clip.loopEnd);

                if (isSound)
                    gainDb = 0.0;

                if (isSound && roll (4) == 0)
                {
                    gainDb = roll (2) == 0 ? 6.0 : 18.0;
                    clip.gain = std::pow (10.0, gainDb / 20.0);
                }

                if (isSound)
                    for (auto& curve : itsOwn)
                        curve.points.clear();

                for (int what = 0; what < (isSound && isLoop ? 3 : 4); ++what)
                {
                    if (roll (3) != 0)
                        continue;

                    auto curve = curveOf (what == 3);

                    //  A song's one time in three over the whole of it, and heard at its middle.
                    if (isSound && ! isLoop && what != 3 && roll (3) == 0)
                    {
                        curve.points.clear();

                        for (auto beat = roll (40); beat < 390; beat += 20 + roll (170))
                            curve.points.push_back ({ static_cast<double> (beat), levels[static_cast<std::size_t> (roll (5))] });

                        itsOwn[static_cast<std::size_t> (what)] = curve;
                        isLong = true;
                    }

                    mixer[at][static_cast<std::size_t> (what)] = ends[at][static_cast<std::size_t> (what)] = curve.points.back().second;

                    if (isSound && isLoop)
                        itsOwn[static_cast<std::size_t> (what)] = curve;

                    //  And its end, as a hand draws it: what the next scenes find is where it was before that.
                    if (((isSound && ! isLoop && itsOwn[static_cast<std::size_t> (what)].points.empty()) || asLong) && roll (2) == 0)
                    {
                        //  A slope, over at the end or a little before it, or a step on the last beat; or after the song is over.
                        const auto shape = roll (4);
                        const auto past = isLonger ? 200.0 : 0.0;
                        curve.points.push_back ({ past + (shape == 3 ? 400.0 : 376.0), curve.points.back().second });
                        curve.points.push_back ({ past + (shape == 2 ? 392.0 : 400.0), what == 3 ? 0.0 : levels[static_cast<std::size_t> (roll (3) == 0 ? roll (3) : 3)] });
                        ends[at][static_cast<std::size_t> (what)] = curve.points.back().second;
                    }

                    std::vector<EnvelopePoint> points;

                    for (const auto& [beat, db] : curve.points)
                        points.push_back ({ beat, what == 3 ? db : gainOf (db) });

                    clip.envelopes.push_back (envelope (tracks[at]->id, parameterOf (what), points, what == 1 || what == 2 ? what - 1 : -1));
                }

                tracks[at]->slots[scene].clip = clip;
            }

            after.push_back (mixer);
            afterEnds.push_back (ends);
            itsOwnThen.push_back (itsOwn);
            gains.push_back (gainDb);

            //  The next song finds what the first one's curves came to.
            if (hasNext && scene + 1 == nextScene)
                mixer = ends;
        }

        auto wind = trackOf ("9", "wind", scenes, 2);
        wind.sends[1] = 1.0;
        wind.slots[0].clip = clipOf ("wind", 0.0, 60.0);
        auto bed = trackOf ("8", "8", scenes, 2);
        bed.output.kind = Routing::Kind::track;
        bed.output.trackId = "6";

        if (hasBed)
        {
            auto clip = clipOf ("under", 0.0, 24.0);
            clip.loopOn = true;
            clip.file.frames = 48000 * 12;
            bed.slots[0].clip = clip;
        }

        set.tracks = { source, bus, last, wind, iac, bed };
        const auto walked = walk (set);
        const auto keyAt = [&] (std::size_t scene)
        { return isMic ? std::string ("live:5") : "sound:" + set.scenes[hasNext && scene >= nextScene ? nextScene : 0].id + ":5"; };
        CHECK (noTwoAlike (walked));

        //  What it cannot do it says.
        if (std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
                         {
                             for (const auto* words : { "near it elsewhere", "stops at +12", "ends in silence", "is not there", "a direct out cannot", "Live lets go of",
                                                     "is still on its way along", "before Live's is there" })
                                 if (note.text.find (words) != std::string::npos)
                                     return true;

                             return false;
                         }))
        {
            ++notExact;
            continue;
        }

        /*  A curve no lane carries, over well before the song is, is over by the next scene:
            the walk's own rule, and the song's middle is no place to ask after that. */
        const auto isReadAfter = isLong && std::any_of (walked.steps.begin(), walked.steps.end(), [] (const Step& one)
        {
            return std::any_of (one.fades.begin(), one.fades.end(), [] (const FadeOut& fade)
                                { return fade.target.find (":5") != std::string::npos && fade.wait + fade.duration > 15.0; });
        });

        for (std::size_t scene = 0; scene < scenes; ++scene)
        {
            std::size_t step = 0;

            for (std::size_t at = 0; at < walked.steps.size(); ++at)
                if (walked.steps[at].scene <= static_cast<int> (scene))
                    step = at;

            const auto isFresh = scene == 0 || (hasNext && scene == nextScene);
            const auto& drawn = itsOwnThen[scene];
            const auto isDrawn = std::any_of (drawn.begin(), drawn.end(), [] (const Curve& curve) { return ! curve.points.empty(); });

            //  A song a hundred seconds in; a loop all through its pass.
            for (const auto beat : isLoop && isDrawn ? std::vector<double> { 2.3, 6.3, 10.3, 14.3, 18.3, 22.3 } : std::vector<double> { isLoop ? 23.0 : 200.0 })
                for (std::size_t into = 0; into < (hasOwn ? 3u : 2u); ++into)
                {
                    auto gain = 0.0, through = gains[scene];
                    auto on = true;
                    const auto valueAt = [&] (std::size_t strip, std::size_t what)
                    {
                        if (strip == 0 && ! drawn[what].points.empty())
                            return drawn[what].at (beat);

                        const auto db = after[scene][strip][what];
                        return db <= floorDb ? nothing : db;
                    };

                    const auto key = keyAt (scene);

                    for (std::size_t strip = 0; strip < 3; ++strip)
                    {
                        on = on && after[scene][strip][3] > 0.5;

                        if (into < 2)
                        {
                            const auto db = through + valueAt (strip, into + 1) + (set.sendsPre[into] ? 0.0 : valueAt (strip, 0));
                            gain += on ? std::pow (10.0, db / 20.0) : 0.0;
                        }

                        through += valueAt (strip, 0);
                    }

                    if (into == 2)
                        gain = on ? std::pow (10.0, through / 20.0) : 0.0;

                    const auto live = gain > 0.0 ? std::max (-120.0, 20.0 * std::log10 (gain)) : -120.0;
                    const auto mix = into == 2 ? std::string ("direct:7") : "return:" + std::to_string (into);
                    const auto show = heardOn (walked, key, mix, step, beat / 2.0, isLoop);
                    INFO ("scene " << scene << ", beat " << beat << ", " << mix << ": Live " << live << " dB, the show " << show << (usesMidi ? ", MIDI" : ""));

                    //  Nor of a way that was shut as the song started, whose curve is on no lane.
                    const auto isOnLane = [&]
                    {
                        for (const auto& one : walked.steps)
                            for (const auto& sound : one.sounds)
                                if (sound.key == key)
                                    return ! sound.levelLane.empty() || (sendTo (sound, mix) != nullptr && ! sendTo (sound, mix)->lane.empty());

                        return false;
                    };

                    if (std::max (live, show) > -50.0 && (isFresh || ! isLong || (! isReadAfter && isOnLane())))
                        CHECK (std::abs (live - show) < 0.3);
                }

            //  And the bed, once every curve is over.
            if (hasBed)
                for (std::size_t into = 0; into < 2; ++into)
                {
                    auto gain = 0.0, through = 0.0;
                    auto on = true;

                    for (std::size_t strip = 1; strip < 3; ++strip)
                    {
                        const auto& there = afterEnds[scene][strip];
                        const auto dbOf = [] (double db) { return db <= floorDb ? nothing : db; };
                        on = on && there[3] > 0.5;
                        gain += on ? std::pow (10.0, (through + dbOf (there[into + 1]) + (set.sendsPre[into] ? 0.0 : dbOf (there[0]))) / 20.0) : 0.0;
                        through += dbOf (there[0]);
                    }

                    const auto live = gain > 0.0 ? std::max (-120.0, 20.0 * std::log10 (gain)) : -120.0;
                    const auto show = heardOn (walked, "sound:" + set.scenes[0].id + ":8", "return:" + std::to_string (into), step, 11.9, true);
                    INFO ("the bed, scene " << scene << ", return " << into << ": Live " << live << " dB, the show " << show);

                    if (std::max (live, show) > -50.0)
                        CHECK (std::abs (live - show) < 0.3);
                }
        }
    }

    CAPTURE (notExact);
    CHECK (notExact < many / 3);
}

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
    An Ableton Live set, read into facts (namespace draft §29.1): the first of
    the importer's stages, and the one that knows Live's spelling.

    THE FIXTURES ARE HAND-WRITTEN, in the shape of the author's real sets -
    `session.als.xml` a Live 11 session with a source track feeding a
    monitor-In "track in" track, `live10.als.xml` a Live 10 one with a group -
    the element names copied from the real files and the names in them made
    up (`tests/fixtures/README.md`). Plain XML, so a diff reads; one case
    gzips one to prove the reader takes the file as Live writes it. Numbers are
    read through the engine's own parser, so every case runs under fr_FR too.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/import/AlsReader.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <string>

using namespace wfg;
using namespace wfg::import::als;

namespace
{
    juce::File fixture (const char* name)
    {
        return juce::File { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) }
                   .getChildFile ("als").getChildFile (name);
    }

    LiveSet readFixture (const char* name)
    {
        const auto result = readSet (fixture (name));
        INFO ("error: " << result.error);
        REQUIRE (result.set.has_value());
        return *result.set;
    }

    /*  The name as a pointer, not a std::string: GCC 13 takes a reference
        returned beside a temporary string argument for one that may dangle
        (-Wdangling-reference), and the strict build makes that an error. */
    const Track& trackNamed (const LiveSet& set, const char* name)
    {
        const auto found = std::find_if (set.tracks.begin(), set.tracks.end(),
                                         [name] (const Track& track) { return track.name == name; });
        REQUIRE (found != set.tracks.end());
        return *found;
    }

    double db (double gain)
    {
        return 20.0 * std::log10 (gain);
    }
}

TEST_CASE ("als: a Live 11 set is read scene by scene, in Live's own words")
{
    const auto set = readFixture ("session.als.xml");

    CHECK (set.creator == "Ableton Live 11.2.6");
    CHECK (set.tempo == doctest::Approx (120.0));
    CHECK (set.problems.empty());

    /*  THE SCENES, in order, with the annotation word for word - the
        operator's text, accents, quotes and line breaks as Live kept them. */
    REQUIRE (set.scenes.size() == 3u);
    CHECK (set.scenes[0].id == "37");
    CHECK (set.scenes[0].name == "top start");
    CHECK (set.scenes[0].annotation == "MISE : Fader 1 \xc3\xa0 -INF\n\n\"Il \xc3\xa9tait une fois\" > Top");
    CHECK (set.scenes[0].colour == 13);
    CHECK (set.scenes[1].name == "fo");
    CHECK (set.scenes[2].name.empty());
    CHECK (set.scenes[2].tempoEnabled);
    CHECK (set.scenes[2].tempo == doctest::Approx (96.0));

    /*  THE TRACKS AND THE RETURNS apart, each in Live's order - the returns'
        order being every track's sends' order. */
    REQUIRE (set.tracks.size() == 3u);
    REQUIRE (set.returns.size() == 2u);
    CHECK (set.returns[0].name == "A-Face");
    CHECK (set.returns[1].name == "B-Loin");
    CHECK (set.returns[1].output.kind == Routing::Kind::external);
    CHECK (set.returns[1].output.stereo);
    CHECK (set.returns[1].output.channel == 1);
    CHECK (set.returns[1].volume == doctest::Approx (0.945881784));

    REQUIRE (set.master.has_value());
    CHECK (set.master->output.kind == Routing::Kind::external);
    CHECK_FALSE (set.master->output.stereo);
    CHECK (set.master->output.channel == 17);

    REQUIRE (set.sendsPre.size() == 2u);
    CHECK_FALSE (set.sendsPre[0]);
    CHECK (set.sendsPre[1]);

    CHECK (set.arrangementClips == 1);
}

TEST_CASE ("als: a track's routing, monitoring, mixer and devices")
{
    const auto set = readFixture ("session.als.xml");

    const auto& one = trackNamed (set, "1");
    CHECK (one.id == "14");
    CHECK (one.kind == Track::Kind::audio);
    CHECK (one.monitoring == Track::Monitoring::off);
    CHECK (one.output.kind == Routing::Kind::none);
    CHECK (db (one.volume) == doctest::Approx (-70.0).epsilon (0.001));
    CHECK (one.pan == doctest::Approx (-0.25));
    REQUIRE (one.sends.size() == 2u);
    CHECK (one.sends[0] == doctest::Approx (0.5));

    /*  A SOURCE FEEDING A "TRACK IN", and the "track in" listening to it with
        its monitoring In - the pattern whose clips are silent carriers. */
    const auto& four = trackNamed (set, "4");
    CHECK (four.output.kind == Routing::Kind::track);
    CHECK (four.output.trackId == "28");

    const auto& carrier = trackNamed (set, "4 track in");
    CHECK (carrier.monitoring == Track::Monitoring::in);
    CHECK (carrier.input.kind == Routing::Kind::track);
    CHECK (carrier.input.trackId == "27");

    /*  THE DEVICES, in chain order, every automatable number by its path. */
    REQUIRE (one.devices.size() == 2u);

    const auto& eq = one.devices[0];
    CHECK (eq.kind == "Eq8");
    CHECK (eq.on);
    REQUIRE (eq.bands.size() == 8u);
    CHECK (eq.bands[0].on);
    CHECK (eq.bands[0].mode == 2);
    CHECK (eq.bands[0].frequency == doctest::Approx (120.0));
    CHECK (eq.bands[0].gain == doctest::Approx (-3.5));
    CHECK_FALSE (eq.bands[3].on);
    CHECK (eq.bands[3].mode == 5);
    CHECK (eq.bands[3].frequency == doctest::Approx (6388.70752));
    CHECK_FALSE (eq.bands[5].on);   // a band the file does not mention is off

    const auto& reverb = one.devices[1];
    CHECK (reverb.kind == "Reverb");
    CHECK_FALSE (reverb.on);
    CHECK (reverb.values.at ("MixDirect") == doctest::Approx (0.75));
    CHECK (reverb.values.at ("On") == doctest::Approx (0.0));
}

TEST_CASE ("als: a clip's file, markers, warp and slot")
{
    const auto set = readFixture ("session.als.xml");
    const auto& one = trackNamed (set, "1");

    REQUIRE (one.slots.size() == 3u);
    REQUIRE (one.slots[0].clip.has_value());
    CHECK_FALSE (one.slots[1].clip.has_value());
    CHECK (one.slots[1].hasStop);
    CHECK_FALSE (one.slots[2].hasStop);

    const auto& clip = *one.slots[0].clip;
    CHECK (clip.name == "Rain \xc3\xa9t\xc3\xa9");
    CHECK (clip.colour == 13);
    CHECK (clip.file.relativePath == "Samples/Imported/rain \xc3\xa9t\xc3\xa9.wav");
    CHECK (clip.file.absolutePath == "/Users/someone/Show Project/Samples/Imported/rain \xc3\xa9t\xc3\xa9.wav");
    CHECK (clip.file.name == "rain \xc3\xa9t\xc3\xa9.wav");
    CHECK (clip.file.size == 2880044);
    CHECK (clip.file.crc == 54990);
    CHECK (clip.file.sampleRate == doctest::Approx (48000.0));
    CHECK (clip.file.frames == 480000);

    CHECK (clip.loopStart == doctest::Approx (-2.0));
    CHECK (clip.loopEnd == doctest::Approx (16.0));
    CHECK_FALSE (clip.loopOn);
    CHECK (db (clip.gain) == doctest::Approx (-6.0).epsilon (0.001));
    CHECK_FALSE (clip.followAction);

    /*  THE WARP MAP: two markers a thirty-second of a beat apart at 120 BPM is
        a sample at its own rate, offset by a quarter of a second - so a beat
        before beat nought is half a second before that quarter. */
    REQUIRE (clip.warp.size() == 2u);
    CHECK (beatsPerSecond (clip) == doctest::Approx (2.0));
    CHECK (warpIsStraight (clip));
    CHECK (sampleSecondsAt (clip, 0.0, set.tempo) == doctest::Approx (0.25));
    CHECK (sampleSecondsAt (clip, -2.0, set.tempo) == doctest::Approx (-0.75));
    CHECK (sampleSecondsAt (clip, 16.0, set.tempo) == doctest::Approx (8.25));

    /*  A STRETCHED, LOOPING CLIP: a map that bends - two beats a second for
        ten seconds, then one - read straight between its markers and carried
        on past them by the nearest segment. */
    const auto& wind = *trackNamed (set, "4").slots[0].clip;
    CHECK (wind.loopOn);
    CHECK (wind.startRelative == doctest::Approx (-8.0));
    CHECK (wind.warpMode == 4);
    CHECK_FALSE (warpIsStraight (wind));
    CHECK (sampleSecondsAt (wind, 10.0, set.tempo) == doctest::Approx (5.0));
    CHECK (sampleSecondsAt (wind, 25.0, set.tempo) == doctest::Approx (15.0));
    CHECK (sampleSecondsAt (wind, 40.0, set.tempo) == doctest::Approx (30.0));
}

TEST_CASE ("als: an envelope names the parameter it moves, and one that names nothing is kept as such")
{
    const auto set = readFixture ("session.als.xml");
    const auto& clip = *trackNamed (set, "1").slots[0].clip;

    REQUIRE (clip.envelopes.size() == 4u);

    /*  THE TRACK'S VOLUME, in the clip's beats and Live's linear gain - the
        first point the one Live writes long before the clip. */
    const auto& volume = clip.envelopes[0];
    CHECK (volume.target.what == Parameter::volume);
    CHECK (volume.target.trackId == "14");
    CHECK_FALSE (volume.target.relative);
    CHECK_FALSE (volume.switches);
    REQUIRE (volume.points.size() == 3u);
    CHECK (volume.points[0].beats < -1.0e6);
    CHECK (volume.points[2].beats == doctest::Approx (8.5));
    CHECK (volume.points[2].value == doctest::Approx (1.0));

    /*  THE CLIP'S VOLUME MODULATION, relative, from -1 to 1. */
    const auto& modulation = clip.envelopes[1];
    CHECK (modulation.target.what == Parameter::modulation);
    CHECK (modulation.target.relative);
    CHECK (modulation.points.back().value == doctest::Approx (-1.0));

    /*  A DEVICE SWITCH: the EQ's On, as ones and noughts. */
    const auto& on = clip.envelopes[2];
    CHECK (on.target.what == Parameter::device);
    CHECK (on.target.deviceIndex == 0);
    CHECK (on.target.deviceKind == "Eq8");
    CHECK (on.target.path == "On");
    CHECK (on.switches);
    CHECK (on.points.back().value == doctest::Approx (1.0));

    /*  AND ONE THAT POINTS AT NOTHING THE SET HAS: kept, unknown, with the
        identifier it named, for the report to say. */
    const auto& stray = clip.envelopes[3];
    CHECK (stray.target.what == Parameter::unknown);
    CHECK (stray.pointeeId == "999");

    /*  A CARRIER'S ENVELOPE moves its OWN track's volume: the "track in". */
    const auto& carried = *trackNamed (set, "4 track in").slots[1].clip;
    REQUIRE (carried.envelopes.size() == 1u);
    CHECK (carried.envelopes[0].target.what == Parameter::volume);
    CHECK (carried.envelopes[0].target.trackId == "28");
}

TEST_CASE ("als: the hands - which control moved what, on which channel")
{
    const auto set = readFixture ("session.als.xml");

    const auto mapped = [&set] (int number) -> const Mapping*
    {
        for (const auto& mapping : set.mappings)
            if (mapping.number == number)
                return &mapping;

        return nullptr;
    };

    /*  Live counts channels from nought; a desk, and the report, from one. */
    const auto* fader = mapped (120);
    REQUIRE (fader != nullptr);
    CHECK (fader->channel == 7);
    CHECK_FALSE (fader->note);
    CHECK (fader->target.what == Parameter::volume);
    CHECK (fader->target.trackId == "14");

    const auto* rotary = mapped (111);
    REQUIRE (rotary != nullptr);
    CHECK (rotary->target.what == Parameter::send);
    CHECK (rotary->target.sendIndex == 1);

    const auto* wet = mapped (117);
    REQUIRE (wet != nullptr);
    CHECK (wet->target.what == Parameter::device);
    CHECK (wet->target.deviceKind == "Reverb");
    CHECK (wet->target.path == "MixDirect");

    REQUIRE (set.fireScene.has_value());
    CHECK (set.fireScene->channel == 7);
    CHECK (set.fireScene->number == 126);
    REQUIRE (set.sceneUp.has_value());
    CHECK (set.sceneUp->number == 124);
    CHECK_FALSE (set.sceneDown.has_value());   // a key mapped to nothing is no mapping
}

TEST_CASE ("als: a track activator's hand, a scene's own key, and a Max for Live device by its patch (namespace draft §121, BEA)")
{
    /*  The fixture with a controller on track 1's activator, a note on the
        first scene, and a Max for Live device before its Reverb - each in the
        shape Live writes it. */
    auto xml = fixture ("session.als.xml").loadFileAsString().toStdString();

    const auto insert = [&xml] (const std::string& before, const std::string& text)
    {
        const auto at = xml.find (before);
        REQUIRE (at != std::string::npos);
        xml.insert (at + before.size(), text);
    };

    insert ("<Speaker>", R"(<KeyMidi><IsNote Value="false" /><Channel Value="6" /><NoteOrController Value="20" /></KeyMidi>)");
    insert ("<Scene Id=\"37\">", R"(<KeyMidi><IsNote Value="true" /><Channel Value="8" /><NoteOrController Value="4" /></KeyMidi>)");

    const auto reverb = xml.find ("<Reverb Id=\"1\">");
    REQUIRE (reverb != std::string::npos);
    xml.insert (reverb, R"(<MxDeviceAudioEffect Id="5">
        <On><Manual Value="true" /></On>
        <UserName Value="" />
        <PatchSlot><Value><MxDPatchRef><FileRef>
            <RelativePath Value="Presets/Audio Effects/Max Audio Effect/Pause.amxd" />
        </FileRef></MxDPatchRef></Value></PatchSlot>
    </MxDeviceAudioEffect>
    )");

    const auto read = readSetXml (xml);
    REQUIRE (read.set.has_value());
    const auto& set = *read.set;

    const auto activator = std::find_if (set.mappings.begin(), set.mappings.end(),
                                         [] (const Mapping& one) { return one.target.what == Parameter::active; });
    REQUIRE (activator != set.mappings.end());
    CHECK (activator->channel == 7);
    CHECK (activator->number == 20);
    CHECK (activator->target.trackId == "14");

    REQUIRE (set.scenes.size() == 3u);
    REQUIRE (set.scenes[0].key.has_value());
    CHECK (set.scenes[0].key->note);
    CHECK (set.scenes[0].key->channel == 9);
    CHECK (set.scenes[0].key->number == 4);
    CHECK_FALSE (set.scenes[1].key.has_value());

    const auto& one = trackNamed (set, "1");
    REQUIRE (one.devices.size() == 3u);
    CHECK (one.devices[1].kind == "MxDeviceAudioEffect");
    CHECK (one.devices[1].name == "Pause.amxd");
}

TEST_CASE ("als: a MIDI track's clip is read - its controllers by the track's table, its port and channel, its notes counted (namespace draft §121, BDV)")
{
    /*  A MIDI track before the fixture's returns, in the shape Live writes it:
        out to the IAC bus on channel 7 (Live's 6), a clip ramping controller
        120 - the fader of track 1 - with one note in it, and the controller
        table a clip's envelope names. */
    auto xml = fixture ("session.als.xml").loadFileAsString().toStdString();
    const auto at = xml.find ("<ReturnTrack Id=\"15\">");
    REQUIRE (at != std::string::npos);

    xml.insert (at, R"(<MidiTrack Id="50">
        <Name><EffectiveName Value="IAC" /></Name>
        <TrackGroupId Value="-1" />
        <DeviceChain>
            <AudioInputRouting><Target Value="AudioIn/External/S0" /></AudioInputRouting>
            <AudioOutputRouting><Target Value="AudioOut/Master" /></AudioOutputRouting>
            <MidiInputRouting><Target Value="MidiIn/None" /></MidiInputRouting>
            <MidiOutputRouting><Target Value="MidiOut/External.Dev:IAC MIDI (Bus 1)/6" /></MidiOutputRouting>
            <Mixer>
                <Volume><Manual Value="1" /></Volume>
                <Pan><Manual Value="0" /></Pan>
                <Speaker><Manual Value="true" /></Speaker>
            </Mixer>
            <MainSequencer>
                <ClipSlotList>
                    <ClipSlot Id="0"><ClipSlot><Value /></ClipSlot><HasStop Value="true" /></ClipSlot>
                    <ClipSlot Id="1">
                        <ClipSlot><Value>
                            <MidiClip Id="0" Time="0">
                                <CurrentStart Value="0" /><CurrentEnd Value="8" />
                                <Loop><LoopStart Value="0" /><LoopEnd Value="8" /><StartRelative Value="0" /><LoopOn Value="false" /></Loop>
                                <Name Value="Fade voice" />
                                <LaunchMode Value="0" /><LaunchQuantisation Value="1" />
                                <Envelopes><Envelopes>
                                    <ClipEnvelope Id="0">
                                        <EnvelopeTarget><PointeeId Value="80173" /></EnvelopeTarget>
                                        <Automation><Events>
                                            <FloatEvent Id="1" Time="-63072000" Value="0" />
                                            <FloatEvent Id="2" Time="0" Value="0" />
                                            <FloatEvent Id="3" Time="8" Value="109" />
                                        </Events></Automation>
                                    </ClipEnvelope>
                                    <ClipEnvelope Id="1">
                                        <EnvelopeTarget><PointeeId Value="80170" /></EnvelopeTarget>
                                        <Automation><Events>
                                            <FloatEvent Id="4" Time="-63072000" Value="20" />
                                            <FloatEvent Id="5" Time="0" Value="20" />
                                        </Events></Automation>
                                    </ClipEnvelope>
                                </Envelopes></Envelopes>
                                <Notes><KeyTracks><KeyTrack Id="0">
                                    <Notes><MidiNoteEvent Time="0" Duration="1" Velocity="100" IsEnabled="true" /></Notes>
                                    <MidiKey Value="60" />
                                </KeyTrack></KeyTracks></Notes>
                                <Disabled Value="false" />
                            </MidiClip>
                        </Value></ClipSlot>
                        <HasStop Value="true" />
                    </ClipSlot>
                    <ClipSlot Id="2"><ClipSlot><Value /></ClipSlot><HasStop Value="false" /></ClipSlot>
                </ClipSlotList>
                <MonitoringEnum Value="1" />
                <MidiControllers>
                    <ControllerTargets.0 Id="80051"><LockEnvelope Value="0" /></ControllerTargets.0>
                    <ControllerTargets.1 Id="80052"><LockEnvelope Value="0" /></ControllerTargets.1>
                    <ControllerTargets.119 Id="80170"><LockEnvelope Value="0" /></ControllerTargets.119>
                    <ControllerTargets.122 Id="80173"><LockEnvelope Value="0" /></ControllerTargets.122>
                </MidiControllers>
            </MainSequencer>
            <DeviceChain><Devices /></DeviceChain>
        </DeviceChain>
    </MidiTrack>
    )");

    const auto read = readSetXml (xml);
    REQUIRE (read.set.has_value());
    const auto& set = *read.set;
    CHECK (set.problems.empty());

    const auto& iac = trackNamed (set, "IAC");
    CHECK (iac.kind == Track::Kind::midi);
    CHECK (iac.midiOut.port == "IAC MIDI (Bus 1)");
    CHECK (iac.midiOut.channel == 7);

    REQUIRE (iac.slots.size() == 3u);
    REQUIRE (iac.slots[1].clip.has_value());
    const auto& clip = *iac.slots[1].clip;
    CHECK (clip.midi);
    CHECK (clip.notes == 1);
    CHECK (clip.name == "Fade voice");
    CHECK (clip.loopEnd == doctest::Approx (8.0));
    REQUIRE (clip.envelopes.size() == 2u);
    CHECK (clip.envelopes[0].target.what == Parameter::controller);
    CHECK (clip.envelopes[0].target.trackId == "50");
    CHECK (clip.envelopes[0].target.path == "120");
    CHECK (clip.envelopes[0].points.back().value == doctest::Approx (109.0));
    CHECK (clip.envelopes[1].target.path == "117");

    /*  THE ENDS OF A CONTROL: track 1's fader runs from -70 dB to +6. */
    const auto fader = std::find_if (set.mappings.begin(), set.mappings.end(),
                                     [] (const Mapping& one) { return one.number == 120; });
    REQUIRE (fader != set.mappings.end());
    CHECK (fader->rangeMin == doctest::Approx (0.0003162277571));
    CHECK (fader->rangeMax == doctest::Approx (1.99526238));
}

TEST_CASE ("als: a Live 10 set - its scene names, its folder list and its group")
{
    const auto set = readFixture ("live10.als.xml");

    CHECK (set.creator == "Ableton Live 10.0.5");
    CHECK (set.tempo == doctest::Approx (100.0));

    REQUIRE (set.scenes.size() == 1u);
    CHECK (set.scenes[0].name == "Beginning");
    CHECK (set.scenes[0].colour == 3);

    const auto& group = trackNamed (set, "Voices");
    CHECK (group.kind == Track::Kind::group);
    CHECK (group.output.kind == Routing::Kind::master);

    const auto& voice = trackNamed (set, "Voice");
    CHECK (voice.groupId == "65");
    CHECK (voice.output.kind == Routing::Kind::group);

    const auto& clip = *voice.slots[0].clip;
    CHECK (clip.file.relativePath == "Samples/Imported/voice papa.wav");
    CHECK (clip.file.name == "voice papa.wav");
    CHECK (clip.file.absolutePath.empty());
    CHECK (clip.colour == 5);
    CHECK_FALSE (clip.warped);

    /*  A FOLLOW ACTION in Live 10 is an action other than none. */
    CHECK (clip.followAction);

    /*  Unwarped, two beats a second at 120 - but this set runs at 100, and
        the map is still the markers', which say two. */
    CHECK (beatsPerSecond (clip) == doctest::Approx (2.0));
}

TEST_CASE ("als: the file as Live writes it, gzipped, reads the same as the XML")
{
    juce::TemporaryFile temporary (".als");

    {
        juce::MemoryBlock xml;
        REQUIRE (fixture ("session.als.xml").loadFileAsData (xml));

        juce::FileOutputStream out (temporary.getFile());
        REQUIRE (out.openedOk());

        juce::GZIPCompressorOutputStream gzip (out, 9, juce::GZIPCompressorOutputStream::windowBitsGZIP);
        gzip.write (xml.getData(), xml.getSize());
        gzip.flush();
    }

    const auto gzipped = readSet (temporary.getFile());
    REQUIRE (gzipped.set.has_value());

    const auto plain = readFixture ("session.als.xml");
    CHECK (gzipped.set->scenes.size() == plain.scenes.size());
    CHECK (gzipped.set->tracks.size() == plain.tracks.size());
    CHECK (gzipped.set->scenes[0].annotation == plain.scenes[0].annotation);

    /*  AND NO LARGER THAN A SET IS (audit 2026-12-24): unpacked a piece at a
        time and given up once past the bound, gzipped or plain - here a bound
        a test can reach, under the fixture's own size. */
    const auto tooLarge = readSet (temporary.getFile(), 4096);
    CHECK_FALSE (tooLarge.set.has_value());
    CHECK (tooLarge.error == "the set is larger than Go.dot reads");

    const auto plainTooLarge = readSet (fixture ("session.als.xml"), 4096);
    CHECK_FALSE (plainTooLarge.set.has_value());
    CHECK (plainTooLarge.error == "the set is larger than Go.dot reads");
}

TEST_CASE ("als: Live's Compressor, Glue Compressor and Gate read with their sidechains - the author's set (namespace draft §141, BIC)")
{
    /*  The author's own set, made for this (Live 12.4.16, 2026-11-22): "1-808
        Huge G" with a Compressor keyed by "2-808 Oracle 1" Post FX, that track
        with a Glue Compressor keyed back by the first, and "3-Audio" with a Gate
        whose sidechain is off. */
    const auto read = readSet (fixture ("sidechain.als"));
    REQUIRE (read.set.has_value());

    const auto deviceOf = [&read] (const std::string& trackId, const std::string& kind) -> const Device*
    {
        for (const auto& track : read.set->tracks)
            if (track.id == trackId)
                for (const auto& device : track.devices)
                    if (device.kind == kind)
                        return &device;

        return nullptr;
    };

    const auto value = [] (const Device& device, const char* path)
    {
        const auto found = device.values.find (path);
        REQUIRE (found != device.values.end());
        return found->second;
    };

    const auto* comp = deviceOf ("8", "Compressor2");
    REQUIRE (comp != nullptr);
    CHECK (comp->sideChain.kind == Routing::Kind::track);
    CHECK (comp->sideChain.trackId == "14");
    CHECK (comp->sideChain.tap == "PostFxOut");
    CHECK (value (*comp, "SideChain/OnOff") == doctest::Approx (1.0));
    CHECK (value (*comp, "Threshold") == doctest::Approx (1.0));           // linear: 0 dB
    CHECK (value (*comp, "Ratio") == doctest::Approx (4.0));
    CHECK (value (*comp, "Attack") == doctest::Approx (1.0));
    CHECK (value (*comp, "Release") == doctest::Approx (30.0));
    CHECK (value (*comp, "Model") == doctest::Approx (1.0));               // RMS, lit on Live's screen
    CHECK (value (*comp, "SideChainEq_Freq") == doctest::Approx (80.0));

    const auto* glue = deviceOf ("14", "GlueCompressor");
    REQUIRE (glue != nullptr);
    CHECK (glue->sideChain.trackId == "8");
    CHECK (value (*glue, "Ratio") == doctest::Approx (1.0));                // the second step: 4:1
    CHECK (value (*glue, "Attack") == doctest::Approx (3.0));               // the fourth: 1 ms
    CHECK (value (*glue, "Range") == doctest::Approx (70.0));

    const auto* gate = deviceOf ("15", "Gate");
    REQUIRE (gate != nullptr);
    CHECK (gate->sideChain.kind == Routing::Kind::none);
    CHECK (value (*gate, "SideChain/OnOff") == doctest::Approx (0.0));
    CHECK (value (*gate, "Threshold") == doctest::Approx (0.2511886358));   // -12 dB
    CHECK (value (*gate, "Gain") == doctest::Approx (-40.0));               // its floor
    CHECK (value (*gate, "Return") == doctest::Approx (3.0));
}

TEST_CASE ("als: the author's own sets read whole, when WFG_ALS_CORPUS names a folder of them")
{
    /*  REAL SHOWS, NOT COMMITTED: their media is gigabytes and their notes are
        a production's. Where the variable names a folder, every `.als` under
        it - backups aside - must read with every scene, every slot on every
        track, and every envelope's target known; anything less is printed,
        set by set. Off CI, a run at the desk says the reader meets the files
        it was written for. */
    const auto folder = juce::SystemStats::getEnvironmentVariable ("WFG_ALS_CORPUS", {});

    if (folder.isEmpty())
        return;

    int sets = 0;

    for (const auto& entry : juce::RangedDirectoryIterator (juce::File (folder), true, "*.als"))
    {
        const auto file = entry.getFile();

        if (file.getFullPathName().contains ("Backup") || file.getFileName().startsWith ("._"))
            continue;

        ++sets;
        INFO (file.getFullPathName().toStdString());

        const auto result = readSet (file);
        REQUIRE (result.set.has_value());

        const auto& set = *result.set;
        CHECK_FALSE (set.scenes.empty());

        int envelopes = 0, unknown = 0;

        for (const auto& track : set.tracks)
        {
            if (track.kind == Track::Kind::group)
                continue;

            CHECK (track.slots.size() == set.scenes.size());

            for (const auto& slot : track.slots)
                if (slot.clip.has_value())
                    for (const auto& envelope : slot.clip->envelopes)
                    {
                        ++envelopes;
                        unknown += envelope.target.what == Parameter::unknown ? 1 : 0;
                    }
        }

        for (const auto& mapping : set.mappings)
            CHECK (mapping.target.what != Parameter::unknown);

        MESSAGE (file.getFileName().toStdString() << ": " << set.creator << ", " << set.scenes.size()
                 << " scenes, " << set.tracks.size() << " tracks, " << set.returns.size() << " returns, "
                 << envelopes << " envelopes (" << unknown << " unknown), " << set.mappings.size()
                 << " mappings, " << set.problems.size() << " problems");

        CHECK (unknown == 0);

        for (const auto& problem : set.problems)
            MESSAGE ("  " << problem);
    }

    CHECK (sets > 0);
}

TEST_CASE ("als: what is not a Live set says so")
{
    CHECK (readSetXml ("this is not xml").error.find ("not XML") != std::string::npos);
    CHECK (readSetXml ("<Show/>").error.find ("not an Ableton Live set") != std::string::npos);

    const auto none = readSet (fixture ("absent.als"));
    CHECK_FALSE (none.set.has_value());
    CHECK (none.error.find ("could not be read") != std::string::npos);

    /*  A Live root with no set in it is a set with a problem, not a crash. */
    const auto empty = readSetXml ("<Ableton Creator=\"Ableton Live 12.0\"/>");
    REQUIRE (empty.set.has_value());
    CHECK_FALSE (empty.set->problems.empty());
}

TEST_CASE ("als: a third-party plugin is read with what names it and the state Live saved (namespace draft §93)")
{
    /*  Three devices put before the fixture's Reverb, in the shape Live writes
        them: a VST3, a VST2 and an AU, each with its state as hex broken over
        lines. Live's own field names; the values made up. */
    auto xml = fixture ("session.als.xml").loadFileAsString().toStdString();

    const std::string plugins = R"(<PluginDevice Id="7">
        <On><Manual Value="true" /></On>
        <PluginDesc>
            <Vst3PluginInfo Id="0">
                <Preset>
                    <Vst3Preset Id="1">
                        <ProcessorState>
                            0A0B0C
                            0D
                        </ProcessorState>
                        <ControllerState>FF01</ControllerState>
                    </Vst3Preset>
                </Preset>
                <Name Value="Pro-R" />
                <Uid>
                    <Fields.0 Value="1447773007" />
                    <Fields.1 Value="-1" />
                    <Fields.2 Value="0" />
                    <Fields.3 Value="16" />
                </Uid>
            </Vst3PluginInfo>
        </PluginDesc>
    </PluginDevice>
    <PluginDevice Id="8">
        <PluginDesc>
            <VstPluginInfo Id="0">
                <Path Value="C:/VST/ValhallaRoom_x64.dll" />
                <PlugName Value="ValhallaRoom_x64" />
                <UniqueId Value="1919251788" />
                <Preset><VstPreset Id="1"><Buffer>CAFE</Buffer></VstPreset></Preset>
            </VstPluginInfo>
        </PluginDesc>
    </PluginDevice>
    <AuPluginDevice Id="9">
        <PluginDesc>
            <AuPluginInfo Id="0">
                <ComponentType Value="1635083896" />
                <ComponentSubType Value="1953653099" />
                <ComponentManufacturer Value="1634758764" />
                <Name Value="AUMatrixReverb" />
                <Preset><AuPreset Id="1"><Buffer>3C3F</Buffer></AuPreset></Preset>
            </AuPluginInfo>
        </PluginDesc>
    </AuPluginDevice>
    )";

    const auto at = xml.find ("<Reverb Id=\"1\">");
    REQUIRE (at != std::string::npos);
    xml.insert (at, plugins);

    const auto read = readSetXml (xml);
    INFO ("error: " << read.error);
    REQUIRE (read.set.has_value());

    const auto& one = trackNamed (*read.set, "1");
    REQUIRE (one.devices.size() == 5u);

    const auto& vst3 = one.devices[1];
    CHECK (vst3.kind == "PluginDevice");
    CHECK (vst3.name == "Pro-R");
    REQUIRE (vst3.plugin.has_value());
    CHECK (vst3.plugin->format == "VST3");
    CHECK (vst3.plugin->uid == "564B434FFFFFFFFF0000000000000010");
    CHECK (vst3.plugin->state == std::vector<std::uint8_t> { 0x0a, 0x0b, 0x0c, 0x0d });
    CHECK (vst3.plugin->controllerState == std::vector<std::uint8_t> { 0xff, 0x01 });

    const auto& vst2 = one.devices[2];
    REQUIRE (vst2.plugin.has_value());
    CHECK (vst2.plugin->format == "VST");
    CHECK (vst2.plugin->name == "ValhallaRoom_x64");
    CHECK (vst2.plugin->path == "C:/VST/ValhallaRoom_x64.dll");
    CHECK (vst2.plugin->uid == "1919251788");
    CHECK (vst2.plugin->state == std::vector<std::uint8_t> { 0xca, 0xfe });

    const auto& au = one.devices[3];
    CHECK (au.kind == "AuPluginDevice");
    REQUIRE (au.plugin.has_value());
    CHECK (au.plugin->format == "AudioUnit");
    CHECK (au.plugin->uid == "aufx/trak/appl");
    CHECK (au.plugin->state == std::vector<std::uint8_t> { 0x3c, 0x3f });

    //  Live's own Reverb has none.
    CHECK_FALSE (one.devices[4].plugin.has_value());
}

TEST_CASE ("als: an output on a channel no interface has is no channel, never a number past an int (found by tests/fuzz)")
{
    auto xml = fixture ("session.als.xml").loadFileAsString().toStdString();
    const std::string was = "<AudioOutputRouting><Target Value=\"AudioOut/External/S0\" /></AudioOutputRouting>";
    const auto at = xml.find (was);
    REQUIRE (at != std::string::npos);

    for (const char* channel : { "S1e20", "M-3", "Snan", "S65536" })
    {
        auto changed = xml;
        changed.replace (at, was.size(), std::string ("<AudioOutputRouting><Target Value=\"AudioOut/External/") + channel
                                             + "\" /></AudioOutputRouting>");
        const auto read = readSetXml (changed);
        INFO (channel);
        REQUIRE (read.set.has_value());
        REQUIRE_FALSE (read.set->returns.empty());
        CHECK (read.set->returns[0].output.channel == -1);
    }
}

TEST_CASE ("als: a set cut short, or a control with a channel no desk has, is refused or left out (found by tests/fuzz)")
{
    //  JUCE's parser reads past the end of a text that stops inside an `&#x`
    //  entity; the reader does not hand it one.
    for (const char* cut : { "<Ableton Creator=\"x\"><LiveSet><Annotation Value=\"a&#xA", "<Ableton Creator=\"x\"><LiveSet>", "" })
    {
        const auto result = readSetXml (cut);
        INFO (cut);
        CHECK_FALSE (result.set.has_value());
        CHECK_FALSE (result.error.empty());
    }

    //  Trailing white space after the last tag is not a cut.
    CHECK (readSetXml ("<Ableton Creator=\"Ableton Live 12.0\"/>\n\n").set.has_value());

    //  A channel past an int's range was added to, and wrapped.
    for (const char* channel : { "2147483647", "1e308", "16", "-1" })
    {
        const auto result = readSetXml (std::string ("<Ableton Creator=\"x\"><LiveSet><KeyMidiSceneUp>"
                                                     "<IsNote Value=\"false\"/><Channel Value=\"") + channel
                                        + "\"/><NoteOrController Value=\"1\"/></KeyMidiSceneUp></LiveSet></Ableton>");
        INFO (channel);
        REQUIRE (result.set.has_value());
        CHECK_FALSE (result.set->sceneUp.has_value());
    }

    const auto last = readSetXml ("<Ableton Creator=\"x\"><LiveSet><KeyMidiSceneUp><IsNote Value=\"false\"/>"
                                  "<Channel Value=\"15\"/><NoteOrController Value=\"1\"/></KeyMidiSceneUp></LiveSet></Ableton>");
    REQUIRE (last.set.has_value());
    REQUIRE (last.set->sceneUp.has_value());
    CHECK (last.set->sceneUp->channel == 16);
}

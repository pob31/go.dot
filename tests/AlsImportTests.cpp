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
    The import's last stage (namespace draft §29): the walk written into a show
    through the document's checked writes, its media found, its identifiers
    drawn from the set.

    THE SESSION FIXTURE, BUILT: what a reader of the show would check - a GO
    per scene, the sounds, the fade and the stop, the mixes on Live's pairs,
    the DCA, the EQ Eight on the cue's EQ - and that the same set builds the
    same show twice, identifier for identifier (QQ). A serialisation surface,
    so every case runs under fr_FR too.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/document/Bundle.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/LevelLane.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/import/AlsImport.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace wfg;
using namespace wfg::import::als;

namespace
{
    LiveSet sessionFixture()
    {
        const auto read = readSet (juce::File { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) }
                                       .getChildFile ("als").getChildFile ("session.als.xml"));
        REQUIRE (read.set.has_value());
        return *read.set;
    }

    struct Built
    {
        doc::ShowDocument document;
        BuiltShow show;
        Walk walked;
    };

    /*  The whole fixture, every scene, with each sound named in media/ as the
        importer would and given two channels. */
    std::unique_ptr<Built> buildFixture()
    {
        auto built = std::make_unique<Built>();
        const auto set = sessionFixture();

        WalkOptions options;
        options.scenes = { 0, 1, 2 };
        built->walked = walk (set, options);

        std::map<std::string, std::pair<std::string, int>> media;

        for (const auto& step : built->walked.steps)
            for (const auto& sound : step.sounds)
                media[sound.key] = { sound.file.name, 2 };

        built->show = build (set, built->walked, "Session", media, built->document);
        return built;
    }

    std::string at (const doc::ShowDocument& document, const std::string& address)
    {
        return document.getAttribute (address).value_or ("?");
    }

    std::string elementOf (const doc::ShowDocument& document, const std::string& id)
    {
        return document.findById (id).getType().toString().toStdString();
    }

    std::string parentOf (const doc::ShowDocument& document, const std::string& id)
    {
        return document.findById (id).getParent().getProperty ("id").toString().toStdString();
    }
}

TEST_CASE ("als import: identifiers are drawn from the set, the same every time, and well formed")
{
    CHECK (doc::Id::isValid (idFor ("sound:37:14")));
    CHECK (idFor ("sound:37:14") == idFor ("sound:37:14"));
    CHECK (idFor ("sound:37:14") != idFor ("sound:37:27"));

    /*  Two builds of one set are one show, byte for byte. */
    const auto first = buildFixture();
    const auto second = buildFixture();
    CHECK (doc::CanonicalXml::write (first->document) == doc::CanonicalXml::write (second->document));
}

TEST_CASE ("als import: scene numbers as Live shows them, and the scenes imported unless somebody says")
{
    const auto parsed = parseScenes ("1-3, 5,16");
    REQUIRE (parsed.has_value());
    CHECK (*parsed == std::set<int> { 0, 1, 2, 4, 15 });

    CHECK_FALSE (parseScenes ("").has_value());
    CHECK_FALSE (parseScenes ("0").has_value());
    CHECK_FALSE (parseScenes ("3-1").has_value());
    CHECK_FALSE (parseScenes ("one").has_value());
    CHECK_FALSE (parseScenes ("1-2000000000").has_value());     // refused, not built (audit 2026-12-02)

    /*  QS: the named scenes that do something - the fixture's third scene has
        no name, and stays out. */
    CHECK (defaultScenes (sessionFixture()) == std::set<int> { 0, 1 });
}

TEST_CASE ("als import: the session fixture becomes a show - GOs, sounds, the fade, the stop, the mixes")
{
    const auto built = buildFixture();
    const auto& document = built->document;

    CHECK (document.validate().empty());
    CHECK (built->show.gos == 3);
    CHECK (built->show.sounds == 2);

    const auto rain = idFor ("sound:37:14");
    const auto wind = idFor ("sound:37:27");
    const auto first = idFor ("go:37");

    /*  THE FIRST GO: a timeline group numbered 1, the scene's name and its
        annotation, holding both sounds. */
    CHECK (elementOf (document, first) == "Group");
    CHECK (at (document, "/godot/cue/" + first + "/mode") == "timeline");
    CHECK (at (document, "/godot/cue/" + first + "/number") == "1");
    CHECK (at (document, "/godot/cue/" + first + "/name") == "top start");
    CHECK (at (document, "/godot/cue/" + first + "/notes").rfind ("MISE", 0) == 0u);
    CHECK (parentOf (document, rain) == first);

    /*  STANDBY ON IT, so the first GO fires it - as a show made by hand has. */
    CHECK (at (document, "/godot/list/" + idFor ("list") + "/standby") == first);

    /*  THE RAIN: its file, its gain, its pre-wait, its range, its lane, its DCA,
        and its EQ Eight's low shelf on band 1. */
    CHECK (at (document, "/godot/cue/" + rain + "/file") == "rain \xc3\xa9t\xc3\xa9.wav");
    CHECK (at (document, "/godot/cue/" + rain + "/channels") == "2");
    CHECK (at (document, "/godot/cue/" + rain + "/level") == "-6");
    CHECK (at (document, "/godot/cue/" + rain + "/preWait") == "0.75");
    CHECK (at (document, "/godot/cue/" + rain + "/levelLane") != "");
    CHECK (at (document, "/godot/cue/" + rain + "/dca") == idFor ("dca:14"));
    CHECK (at (document, "/godot/cue/" + rain + "/eqB1Shape") == "lowShelf");
    CHECK (at (document, "/godot/cue/" + rain + "/eqB1Freq") == "120");
    CHECK (at (document, "/godot/cue/" + rain + "/eqB1Gain") == "-3.5");

    /*  THE WIND: a speed, and a playlist of two ranges - from the top, then
        round the loop for ever. */
    CHECK (at (document, "/godot/cue/" + wind + "/rateMode") == "timestretch");
    const auto loop = idFor ("sound:37:27:loop");
    CHECK (at (document, "/godot/range/" + loop + "/loops") == "0");
    CHECK (at (document, "/godot/range/" + loop + "/in") == "4");

    /*  THE MIXES on Live's pairs, the DCA named after the track. */
    const auto face = idFor ("mix:return:0");
    const auto far = idFor ("mix:return:1");
    CHECK (at (document, "/godot/bus/" + face + "/name") == "Face");
    CHECK (at (document, "/godot/bus/" + face + "/kind") == "mix");
    CHECK (at (document, "/godot/bus/" + far + "/name") == "Loin");
    CHECK (at (document, "/godot/audio/outputPatch") == "0 1 2 3");
    CHECK (at (document, "/godot/dca/" + idFor ("dca:14") + "/name") == "1");

    /*  ITS PLACE (namespace draft §113): track 14 is panned -0.25 in Live and
        the rain is a stereo file, so every send of it leans by that balance;
        its pan row stays at rest. */
    auto rainSends = 0;

    for (const auto* mix : { "return:0", "return:1", "master" })
    {
        const auto sendId = idFor (std::string ("sound:37:14:send:") + mix);

        if (! document.findById (sendId).isValid())
            continue;

        ++rainSends;
        CHECK (at (document, "/godot/send/" + sendId + "/balance") == "-0.25");
        CHECK (at (document, "/godot/send/" + sendId + "/pan") == "0");
    }

    CHECK (rainSends > 0);

    /*  THE SECOND GO: the carrier's fade on the wind, and the rain stopped. */
    const auto fade = idFor ("fade:39:28");
    CHECK (elementOf (document, fade) == "Fade");
    CHECK (at (document, "/godot/cue/" + fade + "/target") == wind);
    CHECK (at (document, "/godot/cue/" + fade + "/stopWhenDone") == "false");    // Loin is sent to before the fader (B61)
    CHECK (at (document, "/godot/cue/" + fade + "/duration") == "5");

    const auto stop = idFor ("stop:39:14");
    CHECK (elementOf (document, stop) == "Transport");
    CHECK (at (document, "/godot/cue/" + stop + "/target") == rain);
    CHECK (at (document, "/godot/cue/" + stop + "/verb") == "hard");

    /*  THE THIRD: a stop alone is still a group, since a lone cue that is not a
        sound would be a stop numbered as a GO - which it is - and named after
        the scene, which here has none. */
    const auto third = idFor ("go:44");
    CHECK (at (document, "/godot/cue/" + third + "/number") == "3");
    CHECK (at (document, "/godot/cue/" + third + "/name") == "Scene 3");
}

TEST_CASE ("als import: a file wider than two is a multichannel cue mixed down, with no layout said, and the voices stay two wide (namespace draft 156)")
{
    /*  Live plays mono and stereo files only: a wider one here is a file
        changed on disk since the set was saved. It keeps the track's outputs,
        is mixed down first, and what its channels are is not guessed. */
    auto built = std::make_unique<Built>();
    const auto set = sessionFixture();

    WalkOptions options;
    options.scenes = { 0, 1, 2 };
    built->walked = walk (set, options);

    std::map<std::string, std::pair<std::string, int>> media;

    for (const auto& step : built->walked.steps)
        for (const auto& sound : step.sounds)
            media[sound.key] = { sound.file.name, 2 };

    const auto rain = idFor ("sound:37:14");
    media["sound:37:14"].second = 6;

    built->show = build (set, built->walked, "Session", media, built->document);
    const auto& document = built->document;

    CHECK (document.validate().empty());
    CHECK (at (document, "/godot/cue/" + rain + "/channels") == "6");
    CHECK (at (document, "/godot/cue/" + rain + "/multichannel") == "mixdown");
    CHECK (at (document, "/godot/cue/" + rain + "/layout") == "none");
    CHECK (at (document, "/godot/cue/" + rain + "/mixdown") == "");
    CHECK (at (document, "/godot/audio/channelsPerTrack") == "2");

    //  Its sends are the track's, as before.
    auto sends = 0;

    for (const auto* mix : { "return:0", "return:1", "master" })
        if (document.findById (idFor (std::string ("sound:37:14:send:") + mix)).isValid())
            ++sends;

    CHECK (sends > 0);

    //  And the report says why it plays nothing yet.
    CHECK (std::any_of (built->show.notes.begin(), built->show.notes.end(), [] (const Note& note)
                        { return note.text.find ("which Live does not play") != std::string::npos; }));

    //  The other sound is an ordinary audio cue.
    CHECK (at (document, "/godot/cue/" + idFor ("sound:37:27") + "/multichannel") == "off");
}

TEST_CASE ("als import: a sound is found on the disk by its path, or by its name and size with its accents folded")
{
    juce::TemporaryFile folder;
    const auto root = folder.getFile();
    REQUIRE (root.createDirectory());

    const auto samples = root.getChildFile ("Samples").getChildFile ("Imported");
    REQUIRE (samples.createDirectory());

    /*  ON THE DISK COMPOSED - one "é" - as a copy off the Mac leaves it. */
    const auto composed = samples.getChildFile (juce::String::fromUTF8 ("sifflements cal\xc3\xa9s.wav"));
    REQUIRE (composed.replaceWithText ("twelve bytes"));

    /*  IN THE SET DECOMPOSED - an "e" and a combining acute - as Live on macOS
        writes it. */
    FileReference decomposed;
    decomposed.relativePath = "Samples/Imported/sifflements cale\xcc\x81s.wav";
    decomposed.name = "sifflements cale\xcc\x81s.wav";
    decomposed.size = composed.getSize();

    /*  Found - by its path where the file system folds the two spellings
        itself, by its folded name where it does not - and it is that file. */
    const auto found = findMedia (decomposed, root);
    CHECK (found.existsAsFile());
    CHECK (found.getSize() == composed.getSize());

    /*  A take of the same name and another size is not it. */
    auto other = decomposed;
    other.size = 999;
    other.relativePath.clear();
    CHECK (findMedia (other, root) == juce::File());

    /*  A ':' the Mac allowed and the copy dropped. */
    const auto cargo = samples.getChildFile ("19_CARGO S.Berger.wav");
    REQUIRE (cargo.replaceWithText ("x"));

    FileReference colon;
    colon.relativePath = "Samples/Imported/19_CARGO: S.Berger.wav";
    colon.name = "19_CARGO: S.Berger.wav";
    CHECK (findMedia (colon, root) == cargo);

    root.deleteRecursively();
}

TEST_CASE ("als import: a performance is named after its date and what its set's name does not share")
{
    CHECK (sharedPrefix ({ "Lazzi r\xc3\xa9gie Pau", "Lazzi r\xc3\xa9gie Agen", "Lazzi r\xc3\xa9gie sophie antibes" })
             == "Lazzi r\xc3\xa9gie ");

    /*  Back to a whole word, so two venues sharing a first letter keep it. */
    CHECK (sharedPrefix ({ "Show Paris", "Show Pau" }) == "Show ");
    CHECK (sharedPrefix ({ "Alone" }).empty());

    //  In a folder of its own: the same file beside another run of these tests was either's.
    juce::TemporaryFile temporary;
    const auto folder = temporary.getFile();
    REQUIRE (folder.createDirectory().wasOk());
    const auto file = folder.getChildFile ("Lazzi r\xc3\xa9gie Pau.als");
    REQUIRE (file.replaceWithText ("x"));
    REQUIRE (file.setLastModificationTime (juce::Time (2022, 11, 13, 21, 57)));   // months count from nought

    CHECK (performanceName (file, "Lazzi r\xc3\xa9gie ") == "2022-12-13 Pau");
    folder.deleteRecursively();
}

TEST_CASE ("als import: a tour is one show - a template, a performance per set, the media once, the notes borrowed")
{
    juce::TemporaryFile folder;
    const auto root = folder.getFile();
    REQUIRE (root.createDirectory());

    /*  TWO VENUES OF ONE SHOW: the fixture as it is, the newer; and a copy of it
        with its annotation taken off, the older - a set from before Live kept
        annotations. */
    const auto fixture = juce::File { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) }
                             .getChildFile ("als").getChildFile ("session.als.xml");

    const auto newer = root.getChildFile ("Tour Pau.als");
    const auto older = root.getChildFile ("Tour Agen.als");
    REQUIRE (fixture.copyFileTo (newer));

    auto text = fixture.loadFileAsString();
    text = text.replace ("<Annotation Value=\"MISE : Fader 1 \xc3\xa0 -INF&#xA;&#xA;&quot;Il \xc3\xa9tait une fois&quot; &gt; Top\" />",
                         "<Annotation Value=\"\" />");
    REQUIRE (older.replaceWithText (text));
    REQUIRE (older.setLastModificationTime (juce::Time (2022, 9, 10, 20, 0)));
    REQUIRE (newer.setLastModificationTime (juce::Time (2022, 11, 13, 20, 0)));

    ImportOptions options;
    options.into = root.getChildFile ("Tour");
    options.copyMedia = false;

    const auto tour = importTour ({ older, newer }, {}, options);
    REQUIRE (tour.show.ok);
    REQUIRE (tour.performances.size() == 2u);
    CHECK (tour.performances[0].ok);
    CHECK (tour.performances[1].ok);

    /*  THE TEMPLATE IS THE NEWER SET, in the show folder; each performance a
        folder of its own beside the media they share. */
    CHECK (options.into.getChildFile ("Tour.wfg").existsAsFile());
    const auto agen = options.into.getChildFile ("2022-10-10 Agen");
    const auto pau = options.into.getChildFile ("2022-12-13 Pau");
    CHECK (agen.getChildFile ("2022-10-10 Agen.wfg").existsAsFile());
    CHECK (pau.getChildFile ("show.xml").existsAsFile());

    /*  ONE CUE, ONE IDENTIFIER, WHEREVER IT IS - the template's rain is the
        older venue's rain - and the older venue's notes are the template's. */
    doc::ShowDocument template_, performance;
    REQUIRE (doc::Bundle::open (options.into, template_).ok);
    REQUIRE (doc::Bundle::open (agen, performance).ok);

    const auto rain = idFor ("sound:37:14");
    CHECK (template_.findById (rain).isValid());
    CHECK (performance.findById (rain).isValid());

    const auto notes = performance.getAttribute ("/godot/cue/" + idFor ("go:37") + "/notes").value_or ("");
    CHECK (notes.rfind ("MISE", 0) == 0u);

    root.deleteRecursively();
}

TEST_CASE ("als import: into a folder that already holds a show, nothing is written")
{
    juce::TemporaryFile folder;
    const auto root = folder.getFile();
    REQUIRE (root.createDirectory());
    REQUIRE (root.getChildFile ("show.xml").replaceWithText ("<Show/>"));

    ImportOptions options;
    options.into = root;
    options.copyMedia = false;

    const auto outcome = importSet (juce::File { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) }
                                        .getChildFile ("als").getChildFile ("session.als.xml"),
                                    options);
    CHECK_FALSE (outcome.ok);
    CHECK (outcome.error.find ("already holds a show") != std::string::npos);
    CHECK (root.getChildFile ("show.xml").loadFileAsString() == "<Show/>");

    root.deleteRecursively();
}

TEST_CASE ("als import: a clip's envelopes on its own EQ Eight and Compressor are the lanes of the rows they became (154)")
{
    /*  Namespace draft 154, the author's "add the import script for the Live
        EQ and compressor automations": the rain (track 14) has an EQ Eight
        whose low shelf becomes band 1 (QL); its clip now moves that shelf's
        gain, and a Compressor's threshold - an amplitude, made decibels - and
        a parameter the stage has no row for, which is said and left. */
    auto set = sessionFixture();
    auto track = std::find_if (set.tracks.begin(), set.tracks.end(), [] (const Track& one) { return one.id == "14"; });
    REQUIRE (track != set.tracks.end());

    int eqIndex = -1, shelf = -1;

    for (std::size_t at = 0; at < track->devices.size(); ++at)
        if (track->devices[at].kind == "Eq8")
        {
            eqIndex = static_cast<int> (at);

            for (std::size_t band = 0; band < track->devices[at].bands.size(); ++band)
                if (track->devices[at].bands[band].on && track->devices[at].bands[band].mode == 2)
                    shelf = static_cast<int> (band);
        }

    REQUIRE (eqIndex >= 0);
    REQUIRE (shelf >= 0);

    Device comp;
    comp.kind = "Compressor2";
    comp.values["Threshold"] = 0.5;
    track->devices.push_back (comp);
    const auto compIndex = static_cast<int> (track->devices.size()) - 1;

    Clip* clip = nullptr;

    for (auto& slot : track->slots)
        if (slot.clip.has_value() && clip == nullptr)
            clip = &*slot.clip;

    REQUIRE (clip != nullptr);

    const auto deviceEnvelope = [] (int device, const std::string& path, std::vector<EnvelopePoint> points)
    {
        Envelope out;
        out.target.trackId = "14";
        out.target.what = Parameter::device;
        out.target.deviceIndex = device;
        out.target.path = path;
        out.points.push_back ({ -63072000.0, points.front().value });
        out.points.insert (out.points.end(), points.begin(), points.end());
        return out;
    };

    clip->envelopes.push_back (deviceEnvelope (eqIndex, "Bands." + std::to_string (shelf) + "/ParameterA/Gain",
                                               { { 0.0, -6.0 }, { 4.0, 6.0 } }));
    clip->envelopes.push_back (deviceEnvelope (compIndex, "Threshold", { { 0.0, 1.0 }, { 4.0, 0.1 } }));
    clip->envelopes.push_back (deviceEnvelope (compIndex, "DryWet", { { 0.0, 1.0 }, { 4.0, 0.5 } }));

    WalkOptions options;
    options.scenes = { 0, 1, 2 };
    const auto walked = walk (set, options);

    std::map<std::string, std::pair<std::string, int>> media;

    for (const auto& step : walked.steps)
        for (const auto& sound : step.sounds)
            media[sound.key] = { sound.file.name, 2 };

    doc::ShowDocument document;
    const auto shown = build (set, walked, "Session", media, document);
    CHECK (document.validate().empty());

    const auto rain = idFor ("sound:37:14");

    const auto gain = doc::readParamLane ("eqB1Gain", at (document, "/godot/cue/" + rain + "/eqB1GainLane"));
    REQUIRE (gain.problem.empty());
    REQUIRE (gain.points.size() >= 2u);
    CHECK (gain.points.front().levelDb == doctest::Approx (-6.0));
    CHECK (gain.points.back().levelDb == doctest::Approx (6.0));

    const auto threshold = doc::readParamLane ("dynThreshold", at (document, "/godot/cue/" + rain + "/dynThresholdLane"));
    REQUIRE (threshold.problem.empty());
    REQUIRE (threshold.points.size() >= 2u);
    CHECK (threshold.points.front().levelDb == doctest::Approx (0.0));
    CHECK (threshold.points.back().levelDb == doctest::Approx (-20.0));

    //  The one with no row: said as dropped, by its name.
    CHECK (std::any_of (shown.notes.begin(), shown.notes.end(), [] (const Note& note)
                        { return note.kind == Note::Kind::dropped && note.text.find ("DryWet") != std::string::npos; }));
}

TEST_CASE ("als import: a return carrying devices is an aux - its own output, level, EQ and plugin, its sends heard")
{
    /*  Namespace draft §93 (answering QE): the fixture's second return, "Loin",
        given Live's Reverb, an EQ Eight with one bell, and a VST3 this machine's
        scan knows. */
    auto set = sessionFixture();
    REQUIRE (set.returns.size() >= 2u);

    Device reverb;
    reverb.kind = "Reverb";
    reverb.name = "Reverb";

    Device eq;
    eq.kind = "Eq8";
    eq.bands.resize (8);
    eq.bands[1].on = true;
    eq.bands[1].mode = 3;
    eq.bands[1].frequency = 2000.0;
    eq.bands[1].gain = 3.0;
    eq.bands[1].q = 1.0;

    Device verb;
    verb.kind = "PluginDevice";
    verb.name = "Verb";
    verb.plugin = PluginInfo { "VST3", "Verb", {}, "0123456789ABCDEF0123456789ABCDEF", { 1, 2, 3 }, { 4, 5 } };

    set.returns[1].devices = { reverb, eq, verb };

    WalkOptions options;
    options.scenes = { 0, 1, 2 };
    const auto walked = walk (set, options);

    std::map<std::string, std::pair<std::string, int>> media;

    for (const auto& step : walked.steps)
        for (const auto& sound : step.sounds)
            media[sound.key] = { sound.file.name, 2 };

    plugin::KnownPlugin known;
    known.name = "Verb";
    known.identifier = "VST3-Verb-1a2b3c4d-5e6f7a8b";
    known.format = "VST3";
    known.path = "C:/plugins/Verb.vst3";

    doc::ShowDocument document;
    const auto shown = build (set, walked, "Session", media, document, { known });

    INFO ("problems: " << (document.validate().empty() ? std::string ("none") : document.validate().front()));
    CHECK (document.validate().empty());

    const auto aux = idFor ("aux:return:1");
    const auto out = idFor ("out:return:1");

    REQUIRE (elementOf (document, aux) == "Channel");
    CHECK (at (document, "/godot/slot/" + aux + "/access") == "shared");
    CHECK (at (document, "/godot/slot/" + aux + "/name") == "Loin");
    CHECK (at (document, "/godot/slot/" + aux + "/directOut") == out);
    CHECK (at (document, "/godot/bus/" + out + "/kind") == "direct");

    //  Its EQ Eight's bell on band 2.
    CHECK (at (document, "/godot/slot/" + aux + "/eqB2Freq") == "2000");
    CHECK (at (document, "/godot/slot/" + aux + "/eqB2Gain") == "3");

    //  Its plugin, found in the scan, its state a file beside the show.
    const auto plugin = idFor ("plugin:return:1:0");
    REQUIRE (elementOf (document, plugin) == "Plugin");
    CHECK (parentOf (document, plugin) == aux);
    CHECK (at (document, "/godot/plugin/" + plugin + "/identifier") == known.identifier);
    CHECK (at (document, "/godot/plugin/" + plugin + "/preset") == "aux-" + plugin + ".state");
    REQUIRE (shown.files.size() == 1u);
    CHECK (shown.files[0].first == "plugins/aux-" + plugin + ".state");

    //  Every send into it is heard.
    auto sendsIntoAux = 0;

    for (const auto& step : walked.steps)
        for (const auto& sound : step.sounds)
        {
            const auto sendId = idFor (sound.key + ":send:return:1");

            if (! document.findById (sendId).isValid())
                continue;

            ++sendsIntoAux;
            CHECK (at (document, "/godot/send/" + sendId + "/bus") == aux);
            CHECK (at (document, "/godot/send/" + sendId + "/on") != "false");
        }

    CHECK (sendsIntoAux > 0);

    //  And Live's reverb said, for the author to replace.
    CHECK (std::any_of (walked.notes.begin(), walked.notes.end(), [] (const Note& note)
                        { return note.text.find ("Live's own") != std::string::npos; }));
}

TEST_CASE ("als import: a direct out is a direct bus on the cue, and a return on a held pair an aux panned into the mix (namespace draft §121, BDS, BDT)")
{
    /*  The fixture, its track 14 wired straight to the interface's sixth
        channel, and a mono return "C-Side" on channel 1 - the right of Face's
        pair - beside the two it has. */
    auto set = sessionFixture();
    REQUIRE (set.returns.size() == 2u);
    REQUIRE (! set.tracks.empty());

    Track side;
    side.id = "92";
    side.name = "C-Side";
    side.kind = Track::Kind::returnTrack;
    side.output.kind = Routing::Kind::external;
    side.output.stereo = false;
    side.output.channel = 1;
    side.sends.assign (3, 0.0003162277571);
    set.returns.push_back (side);
    set.sendsPre.push_back (false);

    for (auto& ret : set.returns)
        ret.sends.resize (3, 0.0003162277571);

    for (auto& track : set.tracks)
    {
        track.sends.resize (3, 0.0003162277571);

        if (track.id == "14")
        {
            track.output.kind = Routing::Kind::external;
            track.output.stereo = false;
            track.output.channel = 5;
            track.sends[2] = 1.0;
        }
    }

    WalkOptions options;
    options.scenes = { 0, 1, 2 };
    const auto walked = walk (set, options);

    std::map<std::string, std::pair<std::string, int>> media;

    for (const auto& step : walked.steps)
        for (const auto& sound : step.sounds)
            media[sound.key] = { sound.file.name, 2 };

    doc::ShowDocument document;
    build (set, walked, "Session", media, document);

    INFO ("problems: " << (document.validate().empty() ? std::string ("none") : document.validate().front()));
    CHECK (document.validate().empty());

    /*  THE DIRECT OUT: a bus of that kind, one channel wide, on channel 5 of the
        patch, named on the rain's directOut. */
    const auto direct = idFor ("direct:direct:14");
    const auto rain = idFor ("sound:37:14");
    CHECK (at (document, "/godot/bus/" + direct + "/kind") == "direct");
    CHECK (at (document, "/godot/bus/" + direct + "/width") == "1");
    CHECK (at (document, "/godot/bus/" + direct + "/name") == "1");
    CHECK (at (document, "/godot/cue/" + rain + "/directOut") == direct);
    CHECK (at (document, "/godot/audio/outputPatch") == "0 1 2 3 5");

    /*  THE SIDE: a mono aux with no output of its own, its one send into Face
        panned hard right; the rain's send to it heard. */
    const auto aux = idFor ("aux:return:2");
    const auto face = idFor ("mix:return:0");
    REQUIRE (elementOf (document, aux) == "Channel");
    CHECK (at (document, "/godot/slot/" + aux + "/class") == "mono");
    CHECK_FALSE (document.findById (idFor ("out:return:2")).isValid());

    const auto intoFace = idFor ("auxsend:return:2:return:0");
    CHECK (at (document, "/godot/send/" + intoFace + "/bus") == face);
    CHECK (at (document, "/godot/send/" + intoFace + "/level") == "0");
    CHECK (at (document, "/godot/send/" + intoFace + "/pan") == "1");
    CHECK (at (document, "/godot/send/" + idFor ("sound:37:14:send:return:2") + "/bus") == aux);
}

TEST_CASE ("als import: a live input is a mic cue on a named input and a rack channel of its own, patched where Live listened (namespace draft §121, BDU)")
{
    /*  The fixture's "4 track in" made a live input: its input the
        interface's fourth channel rather than track 4, which then feeds
        nothing. Its carrier clip in the second scene is a fade on the mic cue. */
    auto set = sessionFixture();

    for (auto& track : set.tracks)
    {
        if (track.id == "28")
        {
            track.input.kind = Routing::Kind::external;
            track.input.stereo = false;
            track.input.channel = 3;
        }

        if (track.id == "27")
            track.output.kind = Routing::Kind::none;
    }

    WalkOptions options;
    options.scenes = { 0, 1, 2 };
    const auto walked = walk (set, options);

    std::map<std::string, std::pair<std::string, int>> media;

    for (const auto& step : walked.steps)
        for (const auto& sound : step.sounds)
            if (! sound.live)
                media[sound.key] = { sound.file.name, 2 };

    doc::ShowDocument document;
    const auto shown = build (set, walked, "Session", media, document);

    INFO ("problems: " << (document.validate().empty() ? std::string ("none") : document.validate().front()));
    CHECK (document.validate().empty());
    CHECK (shown.lives == 1);

    const auto mic = idFor ("live:28");
    const auto input = idFor ("livein:M3");
    const auto channel = idFor ("chan:live:28");
    REQUIRE (elementOf (document, mic) == "Mic");
    CHECK (parentOf (document, mic) == idFor ("go:37"));
    CHECK (at (document, "/godot/cue/" + mic + "/name") == "4 track in");
    CHECK (at (document, "/godot/cue/" + mic + "/input") == input);
    CHECK (at (document, "/godot/cue/" + mic + "/channel") == channel);
    CHECK (at (document, "/godot/input/" + input + "/name") == "4 track in");
    CHECK (at (document, "/godot/input/" + input + "/width") == "1");
    CHECK (at (document, "/godot/slot/" + channel + "/class") == "mono");
    CHECK (at (document, "/godot/slot/" + channel + "/access") != "shared");
    CHECK (at (document, "/godot/audio/inputPatch") == "3");

    //  Its sends, as the track's stand: Face at 0 dB, Loin at -12.
    CHECK (at (document, "/godot/send/" + idFor ("live:28:send:return:0") + "/level") == "0");

    //  The fade in the second GO aims at it.
    const auto fade = idFor ("fade:39:28");
    REQUIRE (elementOf (document, fade) == "Fade");
    CHECK (at (document, "/godot/cue/" + fade + "/target") == mic);
}

TEST_CASE ("als import: a controller the set maps nowhere is a MIDI cue on a Port named after Live's, a ramp its fade (namespace draft §121, BDV)")
{
    Walk walked;
    Step step;
    step.scene = 0;
    step.number = 1;
    step.sceneId = "37";
    step.name = "top start";

    MidiOut sent;
    sent.key = "midi:37:50:99";
    sent.scene = 0;
    sent.name = "Fade CC 99";
    sent.port = "IAC MIDI (Bus 1)";
    sent.channel = 7;
    sent.controller = 99;
    sent.from = 10;
    sent.to = 100;
    sent.seconds = 2.0;
    step.midi.push_back (sent);
    walked.steps.push_back (step);

    doc::ShowDocument document;
    const auto shown = build (sessionFixture(), walked, "Session", {}, document);

    INFO ("problems: " << (document.validate().empty() ? std::string ("none") : document.validate().front()));
    CHECK (document.validate().empty());
    CHECK (shown.gos == 1);

    const auto cue = idFor ("midi:37:50:99");
    const auto port = idFor ("port:IAC MIDI (Bus 1)");
    REQUIRE (elementOf (document, cue) == "Midi");
    CHECK (parentOf (document, cue) == idFor ("go:37"));
    CHECK (at (document, "/godot/cue/" + cue + "/port") == port);
    CHECK (at (document, "/godot/port/" + port + "/name") == "IAC MIDI (Bus 1)");
    CHECK (at (document, "/godot/cue/" + cue + "/type") == "controlChange");
    CHECK (at (document, "/godot/cue/" + cue + "/channel") == "7");
    CHECK (at (document, "/godot/cue/" + cue + "/data1") == "99");
    CHECK (at (document, "/godot/cue/" + cue + "/data2") == "10");
    CHECK (at (document, "/godot/cue/" + cue + "/fadeTo") == "100");
    CHECK (at (document, "/godot/cue/" + cue + "/fadeTime") == "2");
}

TEST_CASE ("als import: a GO on the grid carries its sounds' quantise, a scene's tempo leads it as a tempo cue, and the show's tempo is the set's (namespace draft §121, BDZ; §122)")
{
    Walk walked;
    Step step;
    step.scene = 0;
    step.number = 1;
    step.sceneId = "37";
    step.name = "top start";
    step.tempo = 100.0;

    Sound sound;
    sound.key = "sound:37:14";
    sound.scene = 0;
    sound.trackId = "14";
    sound.trackName = "1";
    sound.name = "rain";
    sound.file.name = "rain.wav";
    sound.quantise = "bar";
    step.sounds.push_back (sound);
    walked.steps.push_back (step);

    doc::ShowDocument document;
    build (sessionFixture(), walked, "Session", { { "sound:37:14", { "rain.wav", 2 } } }, document);

    INFO ("problems: " << (document.validate().empty() ? std::string ("none") : document.validate().front()));
    CHECK (document.validate().empty());

    const auto group = idFor ("go:37");
    const auto tempo = idFor ("tempo:37");
    const auto rain = idFor ("sound:37:14");
    REQUIRE (elementOf (document, group) == "Group");
    CHECK (at (document, "/godot/cue/" + group + "/quantise") == "bar");
    CHECK (at (document, "/godot/cue/" + rain + "/quantise") != "bar");

    REQUIRE (elementOf (document, tempo) == "Transport");
    CHECK (at (document, "/godot/cue/" + tempo + "/verb") == "tempo");
    CHECK (at (document, "/godot/cue/" + tempo + "/bpm") == "100");
    CHECK (document.findById (group).getChild (0).getProperty ("id").toString().toStdString() == tempo);

    //  The show's tempo is the set's 120, in its 4/4.
    CHECK (at (document, "/godot/sync/bpm") == "120");
    CHECK (at (document, "/godot/sync/beatsPerBar") == "4");
}

TEST_CASE ("als import: a scene's bar rides its GO's tempo cue, alone or beside a tempo, and the set's bar is the show's (namespace draft §121, BEG)")
{
    auto set = sessionFixture();
    set.timeSignature = { 6, 8 };

    Walk walked;

    for (const auto& [sceneId, tempo, bar] : { std::tuple<const char*, double, int> { "37", 100.0, 3 },
                                               std::tuple<const char*, double, int> { "39", 0.0, 5 } })
    {
        Step step;
        step.scene = static_cast<int> (walked.steps.size());
        step.number = step.scene + 1;
        step.sceneId = sceneId;
        step.name = std::string ("Scene ") + sceneId;
        step.tempo = tempo;
        step.beatsPerBar = bar;
        walked.steps.push_back (step);
    }

    doc::ShowDocument document;
    build (set, walked, "Session", {}, document);

    INFO ("problems: " << (document.validate().empty() ? std::string ("none") : document.validate().front()));
    CHECK (document.validate().empty());
    CHECK (at (document, "/godot/sync/beatsPerBar") == "3");

    const auto both = idFor ("tempo:37");
    CHECK (at (document, "/godot/cue/" + both + "/bpm") == "100");
    CHECK (at (document, "/godot/cue/" + both + "/beatsPerBar") == "3");
    CHECK (at (document, "/godot/cue/" + both + "/name") == "Tempo 100, bar of 3");

    const auto barAlone = idFor ("tempo:39");
    CHECK (at (document, "/godot/cue/" + barAlone + "/bpm") == "0");
    CHECK (at (document, "/godot/cue/" + barAlone + "/beatsPerBar") == "5");
    CHECK (at (document, "/godot/cue/" + barAlone + "/name") == "Bar of 5");
}

TEST_CASE ("als import: a VST3's state is written as JUCE keeps one, an AU's as it is, a VST2's not at all")
{
    PluginInfo vst3 { "VST3", "Verb", {}, "0123456789ABCDEF0123456789ABCDEF", { 1, 2, 3 }, { 4, 5 } };
    const auto bytes = presetBytesOf (vst3);

    REQUIRE (bytes.size() > 8u);
    CHECK (bytes[0] == 0x56);
    CHECK (bytes[1] == 0x43);
    CHECK (bytes[2] == 0x32);
    CHECK (bytes[3] == 0x21);

    const std::string text (reinterpret_cast<const char*> (bytes.data() + 8), bytes.size() - 9);
    const auto xml = juce::parseXML (juce::String::fromUTF8 (text.c_str()));
    REQUIRE (xml != nullptr);
    CHECK (xml->hasTagName ("VST3PluginState"));

    juce::MemoryBlock component;
    REQUIRE (component.fromBase64Encoding (xml->getChildByName ("IComponent")->getAllSubText()));
    CHECK (component.getSize() == 3u);
    CHECK (static_cast<const std::uint8_t*> (component.getData())[2] == 3);

    PluginInfo au { "AudioUnit", "Verb", {}, "aufx/verb/Acme", { 9, 8, 7 }, {} };
    CHECK (presetBytesOf (au) == std::vector<std::uint8_t> { 9, 8, 7 });

    PluginInfo vst2 { "VST", "Verb", "C:/Verb.dll", "1234", { 1 }, {} };
    CHECK (presetBytesOf (vst2).empty());
}

TEST_CASE ("als import: Live's Compressor and Glue Compressor are the cues' Dynamics, each keyed by an aux fed by the other track - the author's set (namespace draft §141, BIC)")
{
    /*  The author's set (2026-11-22): two tracks ducking each other, a
        Compressor on the first keyed by the second, Post FX, a Glue Compressor
        on the second keyed by the first. Each sidechain becomes an aux with no
        output, fed by its track's cue, keying the other cue. */
    const auto read = readSet (juce::File { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) }
                                   .getChildFile ("als").getChildFile ("sidechain.als"));
    REQUIRE (read.set.has_value());

    const auto walked = walk (*read.set, {});
    std::map<std::string, std::pair<std::string, int>> media;
    std::map<std::string, std::string> soundOfTrack;

    for (const auto& step : walked.steps)
        for (const auto& sound : step.sounds)
        {
            media[sound.key] = { sound.file.name, 1 };
            soundOfTrack[sound.trackId] = sound.key;
        }

    REQUIRE (soundOfTrack.count ("8") == 1u);
    REQUIRE (soundOfTrack.count ("14") == 1u);

    doc::ShowDocument document;
    const auto shown = build (*read.set, walked, "Sidechain", media, document);

    INFO ("problems: " << (document.validate().empty() ? std::string ("none") : document.validate().front()));
    CHECK (document.validate().empty());
    CHECK (document.warnings().empty());

    //  The two key auxes: shared rack channels with no output, a key nobody hears.
    const auto keyOf8 = idFor ("aux:key:8");
    const auto keyOf14 = idFor ("aux:key:14");

    for (const auto& aux : { keyOf8, keyOf14 })
    {
        REQUIRE (elementOf (document, aux) == "Channel");
        CHECK (at (document, "/godot/slot/" + aux + "/access") == "shared");
        CHECK (at (document, "/godot/slot/" + aux + "/directOut") == "");
    }

    CHECK (at (document, "/godot/slot/" + keyOf14 + "/name") == "2-808 Oracle 1 key");

    //  The first cue: Live's Compressor as its stage, RMS, keyed by the second track's aux.
    const auto first = idFor (soundOfTrack["8"]);
    CHECK (at (document, "/godot/cue/" + first + "/dynOn") == "true");
    CHECK (at (document, "/godot/cue/" + first + "/dynCompOn") == "true");
    CHECK (at (document, "/godot/cue/" + first + "/dynGateOn") == "false");
    CHECK (at (document, "/godot/cue/" + first + "/dynDetector") == "rms");
    CHECK (at (document, "/godot/cue/" + first + "/dynThreshold") == "0");
    CHECK (at (document, "/godot/cue/" + first + "/dynRatio") == "4");
    CHECK (at (document, "/godot/cue/" + first + "/dynAttack") == "1");
    CHECK (at (document, "/godot/cue/" + first + "/dynRelease") == "30");
    CHECK (at (document, "/godot/cue/" + first + "/dynKnee") == "6");
    CHECK (at (document, "/godot/cue/" + first + "/dynKeyLowCut") == "80");
    CHECK (at (document, "/godot/cue/" + first + "/dynKey") == keyOf14);

    //  The second: the Glue's steps read - 4:1, 1 ms, 0.6 s - peak, keyed by the first's aux.
    const auto second = idFor (soundOfTrack["14"]);
    CHECK (at (document, "/godot/cue/" + second + "/dynDetector") == "peak");
    CHECK (at (document, "/godot/cue/" + second + "/dynRatio") == "4");
    CHECK (at (document, "/godot/cue/" + second + "/dynAttack") == "1");
    CHECK (at (document, "/godot/cue/" + second + "/dynRelease") == "600");
    CHECK (at (document, "/godot/cue/" + second + "/dynKey") == keyOf8);

    //  Each cue feeds the aux made for its track.
    const auto sendOf = [&] (const std::string& cueId, const std::string& busId)
    {
        for (const auto& child : document.findById (cueId))
            if (child.hasType ("Send") && child.getProperty ("bus").toString().toStdString() == busId)
                return true;

        return false;
    };

    CHECK (sendOf (first, keyOf8));
    CHECK (sendOf (second, keyOf14));
    CHECK_FALSE (sendOf (first, keyOf14));

    //  And the report says it, and says the Glue's range that has no place.
    const auto says = [&] (const std::string& part)
    {
        const auto in = [&part] (const Note& note) { return note.text.find (part) != std::string::npos; };
        return std::any_of (walked.notes.begin(), walked.notes.end(), in)
            || std::any_of (shown.notes.begin(), shown.notes.end(), in);
    };

    CHECK (says ("listens to \"2-808 Oracle 1\" (Post FX)"));
    CHECK (says ("the cue's own Dynamics"));
}

TEST_CASE ("als import: a report line about a track in a scene goes into that track's cue, one about the scene into its GO, and what was not imported flags it (namespace draft 157)")
{
    auto built = buildFixture();
    auto& document = built->document;

    //  A sound in a GO of several, and the GO it is in.
    const Sound* sound = nullptr;
    int scene = -1;

    for (const auto& step : built->walked.steps)
        if (step.sounds.size() > 1 && sound == nullptr)
        {
            sound = &step.sounds.front();
            scene = step.scene;
        }

    REQUIRE (sound != nullptr);

    const auto cueId = idFor (sound->key);
    REQUIRE (built->show.cueOfScene.count (scene) == 1);
    const auto goId = built->show.cueOfScene.at (scene);
    CHECK (goId != cueId);

    const auto before = document.getAttribute ("/godot/cue/" + cueId + "/notes").value_or (std::string {});

    const std::vector<Note> notes {
        { Note::Kind::dropped, scene, sound->trackName, "a device Go.dot has not got" },
        { Note::Kind::approximated, scene, {}, "the scene's follow action" },
        { Note::Kind::info, -1, "Return A", "about the set as a whole" },
    };

    markNotedCues (document, built->show, notes);

    const auto after = at (document, "/godot/cue/" + cueId + "/notes");
    CHECK (after.rfind (before, 0) == 0);
    CHECK (after.find ("Import:\n- Not imported: a device Go.dot has not got") != std::string::npos);
    CHECK (at (document, "/godot/cue/" + cueId + "/flagged") == "true");

    CHECK (at (document, "/godot/cue/" + goId + "/notes").find ("Import:\n- Approximated: the scene's follow action")
           != std::string::npos);
    CHECK (at (document, "/godot/cue/" + goId + "/flagged") == "false");

    //  The line about the set is the report's alone.
    for (const auto* id : { &cueId, &goId })
        CHECK (at (document, "/godot/cue/" + *id + "/notes").find ("about the set") == std::string::npos);

    CHECK (document.validate().empty());
}

TEST_CASE ("als import: a set's files are counted once each, and one not where the set says is found in a folder pointed at (namespace draft 163)")
{
    /*  The author's Sturbzep set plays files of two other projects, by paths
        of the machine it was made on. Looked for where the set says, they are
        missing - each once, however many clips play it; a folder pointed at,
        walked once, finds them by name. */
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                        .getChildFile ("wfg-als-scan-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    const auto project = root.getChildFile ("Project");
    const auto elsewhere = root.getChildFile ("Disk").getChildFile ("Old show").getChildFile ("Samples");
    REQUIRE (project.getChildFile ("Samples").createDirectory());
    REQUIRE (elsewhere.createDirectory());
    REQUIRE (project.getChildFile ("Samples").getChildFile ("here.wav").replaceWithText ("here"));
    REQUIRE (elsewhere.getChildFile ("Court Circuit.wav").replaceWithText ("elsewhere"));

    const auto clip = [] (const std::string& name, const std::string& relative)
    {
        Clip one;
        one.name = name;
        one.file.name = name + ".wav";
        one.file.relativePath = relative;
        return one;
    };

    Track track;
    track.id = "1";
    track.slots.resize (4);
    track.slots[0].clip = clip ("here", "Samples/here.wav");
    track.slots[1].clip = clip ("Court Circuit", "../../Pjpp/Derniere/Court Circuit.wav");
    track.slots[2].clip = clip ("Court Circuit", "../../Pjpp/Derniere/Court Circuit.wav");
    track.slots[3].clip = clip ("gone", "../../Pjpp/Derniere/gone.wav");

    LiveSet set;
    set.tracks.push_back (track);

    const auto alone = scanMedia (set, project);
    CHECK (alone.total == 3);
    CHECK (alone.missing == std::vector<std::string> { "Court Circuit.wav", "gone.wav" });

    std::vector<wfg::import::FolderIndex> also;
    also.emplace_back (root.getChildFile ("Disk"));

    const auto pointed = scanMedia (set, project, also);
    CHECK (pointed.total == 3);
    CHECK (pointed.missing == std::vector<std::string> { "gone.wav" });
    CHECK (findMedia (track.slots[1].clip->file, project, also) == elsewhere.getChildFile ("Court Circuit.wav"));

    root.deleteRecursively();
}

TEST_CASE ("als import: two tracks on one input of the interface share one input, and the others keep their channels (audit 2026-12-26, B64)")
{
    auto set = sessionFixture();
    auto seen = 0;

    //  Tracks 28 and 14 both live on input 51, and 27 on 52.
    for (auto& track : set.tracks)
        if (track.id == "28" || track.id == "14" || track.id == "27")
        {
            track.input.kind = Routing::Kind::external;
            track.input.stereo = false;
            track.input.channel = track.id == "27" ? 51 : 50;
            track.monitoring = Track::Monitoring::in;
            track.sends[0] = 1.0;
            ++seen;
        }

    REQUIRE (seen == 3);
    WalkOptions options;
    options.scenes = { 0, 1, 2 };
    const auto walked = walk (set, options);
    auto lives = 0;

    for (const auto& step : walked.steps)
        for (const auto& sound : step.sounds)
            lives += sound.live ? 1 : 0;

    REQUIRE (lives == 3);
    doc::ShowDocument document;
    const auto shown = build (set, walked, "Session", {}, document);
    CHECK (document.validate().empty());
    CHECK (at (document, "/godot/cue/" + idFor ("live:28") + "/input") == idFor ("livein:M50"));
    CHECK (at (document, "/godot/cue/" + idFor ("live:14") + "/input") == idFor ("livein:M50"));
    CHECK (at (document, "/godot/cue/" + idFor ("live:27") + "/input") == idFor ("livein:M51"));

    const auto patch = at (document, "/godot/audio/inputPatch");
    CHECK ((patch == "50 51" || patch == "51 50"));

    for (const auto& note : shown.notes)
        CHECK (note.text.find ("could not be patched") == std::string::npos);
}

TEST_CASE ("als import: a mono microphone on half of a pair another track listens to is a cue as wide as the pair, and opens (audit 2026-12-27, import-2)")
{
    auto set = sessionFixture();
    auto seen = 0;

    //  Keys on inputs 1/2, a voice on input 2 alone.
    for (auto& track : set.tracks)
        if (track.id == "28" || track.id == "27")
        {
            track.input.kind = Routing::Kind::external;
            track.input.stereo = track.id == "28";
            track.input.channel = track.id == "28" ? 0 : 1;
            track.monitoring = Track::Monitoring::in;
            track.sends[0] = 1.0;
            ++seen;
        }

    REQUIRE (seen == 2);
    WalkOptions options;
    options.scenes = { 0, 1, 2 };
    const auto walked = walk (set, options);
    doc::ShowDocument document;
    const auto shown = build (set, walked, "Session", {}, document);
    CHECK (document.validate().empty());
    CHECK (at (document, "/godot/cue/" + idFor ("live:28") + "/input") == at (document, "/godot/cue/" + idFor ("live:27") + "/input"));

    for (const auto& warning : document.warnings())
        CHECK_MESSAGE (warning.find ("bad-width") == std::string::npos, warning);

    CHECK (std::any_of (shown.notes.begin(), shown.notes.end(), [] (const Note& note)
                        { return note.text.find ("listens to the pair") != std::string::npos; }));
}

/*  WHAT THE BUILDER MAKES OF A MOVE OF SENDS ALONE, and of one of an EQ that is not
    the cue's (proofread 2026-12-28, B1, B5 and beside them): on the fixture's own
    sound, whose fade is given what the walk would. */
TEST_CASE ("als import: a fade of a send leaves the level alone, makes the return only it reaches, and is called off by a stop (proofread 2026-12-28)")
{
    const auto set = sessionFixture();
    WalkOptions options;
    options.scenes = { 0, 1, 2 };
    auto walked = walk (set, options);
    REQUIRE (walked.steps.size() >= 2u);
    REQUIRE_FALSE (walked.steps[0].sounds.empty());
    auto& sound = walked.steps[0].sounds[0];
    std::map<std::string, std::pair<std::string, int>> media;

    //  Nothing is sent to the second return but by the fade.
    for (auto& step : walked.steps)
        for (auto& one : step.sounds)
        {
            media[one.key] = { one.file.name, 2 };
            std::erase_if (one.sends, [] (const SendOut& send) { return send.mix == "return:1"; });
        }

    const auto fadeOf = [&sound, &walked] (const char* key)
    {
        FadeOut fade;
        fade.key = key;
        fade.scene = walked.steps[1].scene;
        fade.name = key;
        fade.target = sound.key;
        fade.duration = 2.0;
        fade.levelDb = 0.0;
        fade.levelMoves = false;
        return fade;
    };

    auto raised = fadeOf ("raised");
    raised.sends["return:1"] = -6.0;
    raised.wait = 3.0;

    auto nowhere = fadeOf ("nowhere");
    nowhere.sends["return:7"] = -6.0;

    Device another;
    another.kind = "Eq8";
    auto bend = fadeOf ("bend");
    bend.eq.push_back ({ &another, 1, "Gain", -3.0 });
    bend.sends["return:0"] = -3.0;

    StopOut off;
    off.key = "off";
    off.scene = walked.steps[1].scene;
    off.name = "Stop raised";
    off.target = "raised";

    walked.steps[1].fades = { raised, nowhere, bend };
    walked.steps[1].stops.push_back (off);

    Device its;
    its.kind = "Eq8";
    its.on = true;
    its.bands.resize (8);
    its.bands[1].on = true;
    its.bands[1].mode = 3;
    its.bands[1].frequency = 1000.0;
    its.bands[1].q = 1.0;
    sound.eqs = { &its };

    doc::ShowDocument document;
    const auto shown = build (set, walked, "Session", media, document);
    INFO ("problems: " << (document.validate().empty() ? std::string ("none") : document.validate().front()));
    CHECK (document.validate().empty());

    const auto fade = "/godot/cue/" + idFor ("raised") + "/";
    CHECK (at (document, fade + "levelOn") == "false");
    CHECK (at (document, fade + "preWait") == "3");
    const auto sends = at (document, fade + "sends");
    const auto bus = sends.substr (0, sends.find (':'));
    CHECK (sends == bus + ":-6");
    CHECK (document.findById (bus).isValid());

    //  Into nothing the show has: no cue.
    CHECK_FALSE (document.findById (idFor ("nowhere")).isValid());

    //  The cue's own EQ is not the one that moved.
    CHECK (at (document, "/godot/cue/" + idFor ("bend") + "/eq").empty());
    CHECK (std::any_of (shown.notes.begin(), shown.notes.end(), [] (const Note& note)
                        { return note.text.find ("moves an EQ Eight that is not the one the cue has") != std::string::npos; }));

    //  And the stop is of the fade.
    CHECK (at (document, "/godot/cue/" + idFor ("off") + "/target") == idFor ("raised"));
}

TEST_CASE ("als import: a fade with nothing left to move is no cue, a GO with nothing else is a memo, and a send's shape is its cue's (206 read again, 2026-12-28, 11, 12)")
{
    const auto set = sessionFixture();
    WalkOptions options;
    options.scenes = { 0, 1, 2 };
    auto walked = walk (set, options);
    REQUIRE (walked.steps.size() >= 2u);
    REQUIRE_FALSE (walked.steps[0].sounds.empty());
    auto& sound = walked.steps[0].sounds[0];
    std::map<std::string, std::pair<std::string, int>> media;

    for (const auto& step : walked.steps)
        for (const auto& one : step.sounds)
            media[one.key] = { one.file.name, 2 };

    Device its, another;
    its.kind = another.kind = "Eq8";
    its.on = true;
    its.bands.resize (8);
    sound.eqs = { &its };

    //  Of an EQ the cue has not got, and nothing else.
    FadeOut bend;
    bend.key = "bend";
    bend.name = "bend";
    bend.target = sound.key;
    bend.duration = 2.0;
    bend.levelMoves = false;
    bend.eq.push_back ({ &another, 1, "Gain", -3.0 });
    auto& step = walked.steps[1];
    step.sounds.clear();
    step.stops.clear();
    step.midi.clear();
    step.fades = { bend };

    SUBCASE ("alone in its GO")
    {
        doc::ShowDocument document;
        const auto shown = build (set, walked, "Session", media, document);
        CHECK (document.validate().empty());
        CHECK_FALSE (document.findById (idFor ("bend")).isValid());
        REQUIRE (shown.cueOfScene.count (step.scene) == 1u);
        const auto go = shown.cueOfScene.at (step.scene);
        CHECK (elementOf (document, go) == "Cue");
        CHECK (at (document, "/godot/cue/" + go + "/number") == std::to_string (step.number));
        CHECK (at (document, "/godot/cue/" + go + "/notes").find ("its clips leave what plays as it is") != std::string::npos);
        const auto warned = document.warnings();
        CHECK (std::none_of (warned.begin(), warned.end(), [] (const std::string& one) { return one.find ("moves neither") != std::string::npos; }));
    }

    SUBCASE ("beside one that goes up along a curve")
    {
        FadeOut up;
        up.key = "up";
        up.name = "up";
        up.target = sound.key;
        up.duration = 4.0;
        up.levelMoves = false;
        up.sends["return:0"] = 0.0;
        up.along = { { 0.001, 0.4167 }, { 0.5, 0.8 } };
        step.fades.push_back (up);

        doc::ShowDocument document;
        build (set, walked, "Session", media, document);
        CHECK (document.validate().empty());
        const auto fade = "/godot/cue/" + idFor ("up") + "/";
        CHECK (at (document, fade + "levelOn") == "false");
        CHECK (at (document, fade + "curve") == "custom");
        CHECK (at (document, fade + "curveShape") == "0.001 0.4167 0.5 0.8");
    }
}

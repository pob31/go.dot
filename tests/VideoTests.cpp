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

/*  PHASE 8a'S VIDEO CUE, CANVASES AND OUTPUTS IN THE DOCUMENT (namespace draft
    35): what the show says about a picture before anything draws it. That a
    video cue is a cue first and a picture second - its source, canvas, layer,
    opacity, colour and fade-in, and nothing of a sound; that a canvas and an
    output are made by their own commands, in containers that appear at a fixed
    place when first wanted, so a show with no picture gains no line; that an
    output names a canvas and nothing else; and that `wfg validate` says, before
    the show, that a video cue on no canvas shows nothing.

    Driven through the engine, because what a replay reproduces is the applied
    record.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"
#include "HeldDisk.h"
#include "FakeVideoSink.h"
#include "FontFixture.h"

#include <wfg/client/model/Inspector.h>
#include <wfg/client/model/Readiness.h>
#include <wfg/client/model/Video.h>
#include <wfg/client/model/ShowModel.h>
#include <wfg/client/model/Text.h>
#include <wfg/engine/Engine.h>
#include <wfg/engine/audio/EditRenderTable.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/PlayedMedia.h>
#include <wfg/engine/cue/DcaTable.h>
#include <wfg/engine/cue/Preparedness.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/document/Bundle.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/cue/TextFields.h>
#include <wfg/engine/log/EventLog.h>
#include <wfg/engine/log/Replay.h>
#include <wfg/engine/plugin/PluginTable.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/ParameterTree.h>
#include <wfg/engine/video/Compositor.h>
#include <wfg/engine/video/Conversion.h>
#include <wfg/engine/video/ShowFonts.h>
#include <wfg/engine/video/DcaOpacity.h>
#include <wfg/engine/video/Ffmpeg.h>
#include <wfg/engine/video/Key.h>
#include <wfg/engine/video/Movie.h>
#include <wfg/engine/video/PipedChild.h>
#include <wfg/engine/video/TextLook.h>
#include <wfg/engine/video/VideoRamp.h>
#include <wfg/engine/video/VideoSink.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <mutex>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace wfg;

namespace
{
    juce::File videoBundle()
    {
        const juce::File folder { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) + "/bundles/video" };

        REQUIRE_MESSAGE (folder.isDirectory(), "missing fixture bundle: " << folder.getFullPathName());
        return folder;
    }

    juce::File noPictureBundle()
    {
        const juce::File folder { juce::String (std::string (WFG_TEST_FIXTURES_DIR)) + "/bundles/mic" };

        REQUIRE_MESSAGE (folder.isDirectory(), "missing fixture bundle: " << folder.getFullPathName());
        return folder;
    }

    /*  The fixture: list VD000001 holding video cue VD000002 ("Blue wash", a
        fill of #2040A0 over a second, on canvas VD000011 "Stage") and memo
        VD000003; output VD000021 "Face" showing that canvas. */
    struct Rig
    {
        explicit Rig (const juce::File& bundle = videoBundle())
        {
            engine.log().openInMemory ({});
            REQUIRE (doc::Bundle::open (bundle, document).ok);
            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);

            engine.setBeforeApply ([this] (const Command& appliedCommand, const Event& submitted,
                                           const std::vector<osc::Value>& coerced,
                                           std::int64_t tickIndex)
                                   {
                                       document.beginTransaction (appliedCommand.name, tickIndex,
                                                                  submitted.origin, coerced);
                                   });
        }

        Engine::TickResult apply (const std::string& command, std::vector<osc::Value> args = {})
        {
            REQUIRE (engine.submit (std::string (origin::cli), command, std::move (args)));
            return engine.processTick (tick++);
        }

        bool applied (const std::string& command, std::vector<osc::Value> args = {})
        {
            return apply (command, std::move (args)).applied == 1;
        }

        std::string at (const std::string& address)
        {
            parameters.markStale();
            snapshot = parameters.publish (tick, state);
            return client::model::text (*snapshot, address);
        }

        bool exists (const std::string& address)
        {
            parameters.markStale();
            snapshot = parameters.publish (tick, state);
            return snapshot->find (address) != nullptr;
        }

        std::vector<std::string> problemsAbout (const std::string& text) const
        {
            std::vector<std::string> out;

            for (const auto& said : { document.validate(), document.warnings() })
                for (const auto& problem : said)
                    if (problem.find (text) != std::string::npos)
                        out.push_back (problem);

            return out;
        }

        std::vector<std::string> showChildren() const
        {
            std::vector<std::string> out;

            for (const auto& child : document.root())
                out.push_back (child.getType().toString().toStdString());

            return out;
        }

        Engine engine;
        doc::ShowDocument document;
        cue::Focus focus;
        tree::MountTable mounts;
        cue::RunTable runs;
        tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
        tree::EngineState state;
        std::shared_ptr<const tree::TreeSnapshot> snapshot;
        std::int64_t tick = 1;
    };

    osc::Value text (const char* value) { return osc::Value::string (value); }
    osc::Value text (const std::string& value) { return osc::Value::string (value); }
}

//==============================================================================
TEST_CASE ("video: a video cue is a cue, then a picture - and nothing of a sound")
{
    Rig rig;

    const std::string cue = "/godot/cue/VD000002/";
    CHECK (rig.at (cue + "kind") == "video");
    CHECK (rig.at (cue + "name") == "Blue wash");
    CHECK (rig.at (cue + "source") == "fill");
    CHECK (rig.at (cue + "canvas") == "VD000011");
    CHECK (rig.at (cue + "layer") == "0");
    CHECK (rig.at (cue + "opacity") == "100");
    CHECK (rig.at (cue + "paint") == "#2040A0");
    CHECK (rig.at (cue + "fadeIn") == "1");

    for (const auto* soundRow : { "level", "directOut", "sends", "eqB1Freq", "input" })
    {
        INFO (soundRow);
        CHECK_FALSE (rig.exists (cue + soundRow));
    }

    /*  BUT A SAMPLER MEMBER'S ROWS, as a sound's (namespace draft §49, ABB):
        where its fader waits, what letting go and a second press do - their
        defaults a sound's. */
    CHECK (rig.at (cue + "strip").empty());
    CHECK (rig.at (cue + "initialLevel") == "0");
    CHECK (rig.at (cue + "release") == "playOut");
    CHECK (rig.at (cue + "secondPress") == "restart");
    CHECK (rig.exists (cue + "stripNow"));

    /*  MADE AS ANY CUE IS, born with its source and its canvas - what a line
        of the new-cue list sends - and a fill of black at full opacity on
        layer nought until somebody says otherwise. */
    REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (2), text ("video"),
                                          text ("Black plate"), text ("VD000030"),
                                          text ("source"), text ("fill"), text ("canvas"), text ("VD000011") }));

    const std::string made = "/godot/cue/VD000030/";
    CHECK (rig.at (made + "kind") == "video");
    CHECK (rig.at (made + "canvas") == "VD000011");
    CHECK (rig.at (made + "paint") == "#000000");
    CHECK (rig.at (made + "opacity") == "100");
    CHECK (rig.at (made + "fadeIn") == "0");

    REQUIRE (rig.applied ("node.set", { text (made + "layer"), osc::Value::int32 (3) }));
    REQUIRE (rig.applied ("node.set", { text (made + "opacity"), osc::Value::float64 (50.0) }));
    REQUIRE (rig.applied ("node.set", { text (made + "paint"), text ("#FFFFFF") }));
    CHECK (rig.at (made + "layer") == "3");
    CHECK (rig.at (made + "opacity") == "50");
    CHECK (rig.at (made + "paint") == "#FFFFFF");

    /*  NOT A SOUND: no destination, no send. A trigger, as every cue has;
        and a Range, as a movie plays one (namespace draft 37.5, WL). */
    CHECK_FALSE (rig.applied ("route.create", { text ("VD000030"), text ("VD000004") }));
    CHECK_FALSE (rig.applied ("send.create", { text ("VD000030"), text ("VD000004") }));
    CHECK (rig.applied ("range.create", { text ("VD000030"), osc::Value::float64 (0.0),
                                          osc::Value::float64 (1.0) }));
}

TEST_CASE ("video: the canvas and the output of the fixture, as the show says them")
{
    Rig rig;

    CHECK (rig.at ("/godot/canvas/order") == "VD000011");
    CHECK (rig.at ("/godot/canvas/VD000011/name") == "Stage");
    CHECK (rig.at ("/godot/canvas/VD000011/width") == "1920");
    CHECK (rig.at ("/godot/canvas/VD000011/height") == "1080");

    CHECK (rig.at ("/godot/videoOutput/order") == "VD000021");
    CHECK (rig.at ("/godot/videoOutput/VD000021/name") == "Face");
    CHECK (rig.at ("/godot/videoOutput/VD000021/canvas") == "VD000011");
    CHECK (rig.at ("/godot/videoOutput/VD000021/enabled") == "true");
    CHECK (rig.at ("/godot/videoOutput/VD000021/display").empty());

    /*  A canvas's size is written like any row, and stays within its range. */
    REQUIRE (rig.applied ("node.set", { text ("/godot/canvas/VD000011/width"), osc::Value::int32 (3840) }));
    CHECK (rig.at ("/godot/canvas/VD000011/width") == "3840");
    CHECK_FALSE (rig.applied ("node.set", { text ("/godot/canvas/VD000011/width"), osc::Value::int32 (4) }));

    /*  AN OUTPUT'S DISPLAY is the show's, by name, and its identifier beside
        it is state - the MIDI port's twin rows. */
    REQUIRE (rig.applied ("node.set", { text ("/godot/videoOutput/VD000021/display"), text ("EPSON PJ") }));
    CHECK (rig.at ("/godot/videoOutput/VD000021/display") == "EPSON PJ");
}

TEST_CASE ("video: a canvas and an output are made by their commands, at a fixed place, and a show with no picture gains no line")
{
    Rig rig { noPictureBundle() };

    const auto before = rig.showChildren();
    CHECK (std::find (before.begin(), before.end(), "Canvases") == before.end());
    CHECK (std::find (before.begin(), before.end(), "VideoOutputs") == before.end());
    CHECK_FALSE (rig.exists ("/godot/canvas/order"));

    /*  THE OUTPUT FIRST, on no canvas - and its container still lands where
        the canvases' would be followed by it, after the DCAs. */
    REQUIRE (rig.applied ("videoOutput.create", { text ("Wings monitor"), text (""), text ("MC000040") }));
    REQUIRE (rig.applied ("canvas.create", { text ("Cyclo"), text ("MC000041") }));

    const auto after = rig.showChildren();
    REQUIRE (after.size() == before.size() + 2);
    CHECK (after[after.size() - 4] == "Dcas");
    CHECK (after[after.size() - 3] == "Canvases");
    CHECK (after[after.size() - 2] == "VideoOutputs");

    //  And the timecode settings still last (namespace draft §59, AHE).
    CHECK (after[after.size() - 1] == "Sync");

    CHECK (rig.at ("/godot/canvas/MC000041/name") == "Cyclo");
    CHECK (rig.at ("/godot/canvas/MC000041/width") == "1920");
    CHECK (rig.at ("/godot/videoOutput/MC000040/name") == "Wings monitor");
    CHECK (rig.at ("/godot/videoOutput/MC000040/canvas").empty());

    /*  AN OUTPUT MADE ON A CANVAS names it; one made on anything else - a cue,
        an identifier nobody has - is refused at the door. */
    REQUIRE (rig.applied ("videoOutput.create", { text ("Face"), text ("MC000041"), text ("MC000042") }));
    CHECK (rig.at ("/godot/videoOutput/MC000042/canvas") == "MC000041");
    CHECK (rig.at ("/godot/videoOutput/order") == "MC000040 MC000042");
    CHECK_FALSE (rig.applied ("videoOutput.create", { text ("Wrong"), text ("MC000002"), text ("MC000043") }));
    CHECK_FALSE (rig.applied ("videoOutput.create", { text ("Wrong"), text ("ZZZZZZZZ"), text ("MC000044") }));

    /*  AND UNDO TAKES THE OBJECT BACK, one step each. */
    REQUIRE (rig.applied ("undo"));
    CHECK_FALSE (rig.exists ("/godot/videoOutput/MC000042/name"));
    CHECK (rig.exists ("/godot/videoOutput/MC000040/name"));
}

TEST_CASE ("video: a video input is declared by its command after the outputs, and a capture cue names it (namespace draft §44, N.3)")
{
    Rig rig { noPictureBundle() };

    /*  THE INPUT, then an output: the inputs' container lands after the
        outputs' whichever came first, so the bytes do not depend on order. */
    REQUIRE (rig.applied ("videoInput.create", { text ("TouchDesigner"), text ("spout"), text ("TDSyphonSpoutOut"), text ("MC000050") }));
    REQUIRE (rig.applied ("videoOutput.create", { text ("Face"), text (""), text ("MC000051") }));

    const auto children = rig.showChildren();
    const auto outputs = std::find (children.begin(), children.end(), "VideoOutputs");
    const auto inputs = std::find (children.begin(), children.end(), "VideoInputs");
    REQUIRE (outputs != children.end());
    REQUIRE (inputs != children.end());
    CHECK (inputs == outputs + 1);

    CHECK (rig.at ("/godot/videoInput/MC000050/name") == "TouchDesigner");
    CHECK (rig.at ("/godot/videoInput/MC000050/kind") == "spout");
    CHECK (rig.at ("/godot/videoInput/MC000050/sender") == "TDSyphonSpoutOut");
    CHECK (rig.at ("/godot/videoInput/MC000050/enabled") == "true");
    CHECK (rig.at ("/godot/videoInput/order") == "MC000050");

    //  NDI when the kind is not said; a word that is no kind is refused at the door.
    REQUIRE (rig.applied ("videoInput.create", { text ("Camera"), text (""), text (""), text ("MC000052") }));
    CHECK (rig.at ("/godot/videoInput/MC000052/kind") == "ndi");
    CHECK_FALSE (rig.applied ("videoInput.create", { text ("Wrong"), text ("hdmi"), text (""), text ("MC000053") }));

    /*  WHAT THE MACHINE FOUND is published and never stored: nothing arriving,
        with no renderer to say otherwise. */
    CHECK (rig.at ("/godot/videoInput/MC000050/connected") == "false");

    /*  AND UNDO TAKES IT BACK, one step each. */
    REQUIRE (rig.applied ("undo"));
    CHECK_FALSE (rig.exists ("/godot/videoInput/MC000052/name"));
    CHECK (rig.exists ("/godot/videoInput/MC000050/name"));
}

TEST_CASE ("video: a video insert is declared by its command after the inputs, its send name made when none is said (namespace draft §44, N.4)")
{
    Rig rig { noPictureBundle() };

    REQUIRE (rig.applied ("videoInsert.create", { text ("Kaleidoscope"), text ("spout"), text (""), text ("TD out"), text ("MC000060") }));
    REQUIRE (rig.applied ("videoInput.create", { text ("Camera"), text ("ndi"), text (""), text ("MC000061") }));

    const auto children = rig.showChildren();
    const auto inputs = std::find (children.begin(), children.end(), "VideoInputs");
    const auto inserts = std::find (children.begin(), children.end(), "VideoInserts");
    REQUIRE (inputs != children.end());
    REQUIRE (inserts != children.end());
    CHECK (inserts == inputs + 1);

    CHECK (rig.at ("/godot/videoInsert/MC000060/name") == "Kaleidoscope");
    CHECK (rig.at ("/godot/videoInsert/MC000060/kind") == "spout");
    CHECK (rig.at ("/godot/videoInsert/MC000060/returnSender") == "TD out");
    CHECK (rig.at ("/godot/videoInsert/MC000060/connected") == "false");
    CHECK_FALSE (rig.applied ("videoInsert.create", { text ("Wrong"), text ("hdmi"), text (""), text (""), text ("MC000062") }));
}

TEST_CASE ("video: a card output's rows and a card input's, a format judged as a word made from it (namespace draft §71, DL.2)")
{
    Rig rig { noPictureBundle() };

    REQUIRE (rig.applied ("videoOutput.create", { text ("Mixer"), text (""), text ("MC000070") }));
    const std::string out = "/godot/videoOutput/MC000070/";

    //  A new card output starts at 1080p50 (AOY), keying nothing, sending no sound.
    REQUIRE (rig.applied ("node.set", { text (out + "kind"), text ("card") }));
    CHECK (rig.at (out + "kind") == "card");
    CHECK (rig.at (out + "videoMode") == "1080p50");
    CHECK (rig.at (out + "key") == "off");
    CHECK (rig.at (out + "sound").empty());

    //  A format's own word, and nothing else: no input's `auto` on an output.
    REQUIRE (rig.applied ("node.set", { text (out + "videoMode"), text ("1080p59.94") }));
    CHECK (rig.at (out + "videoMode") == "1080p59.94");
    CHECK_FALSE (rig.applied ("node.set", { text (out + "videoMode"), text ("1080p59.9") }));
    CHECK_FALSE (rig.applied ("node.set", { text (out + "videoMode"), text ("auto") }));
    CHECK_FALSE (rig.applied ("node.set", { text (out + "videoMode"), text ("1080p050") }));
    CHECK (rig.at (out + "videoMode") == "1080p59.94");

    REQUIRE (rig.applied ("node.set", { text (out + "key"), text ("external") }));
    CHECK_FALSE (rig.applied ("node.set", { text (out + "key"), text ("both") }));
    REQUIRE (rig.applied ("node.set", { text (out + "card"), text ("dl-1a2b3c4d") }));
    REQUIRE (rig.applied ("node.set", { text (out + "cardName"), text ("DeckLink Duo 2 (1)") }));
    REQUIRE (rig.applied ("node.set", { text (out + "sound"), text ("BS000001 BS000002") }));
    CHECK (rig.at (out + "sound") == "BS000001 BS000002");

    /*  WHAT THE CARD SAYS TONIGHT is published and never stored: nothing,
        with no renderer to say otherwise. */
    CHECK (rig.at (out + "latency") == "0");
    CHECK (rig.at (out + "skew") == "0");
    CHECK (rig.at (out + "reference") == "none");
    CHECK (rig.at (out + "soundLate") == "0");
    CHECK (rig.exists ("/godot/videoOutput/cards"));

    //  A card's input: found by the card unless a format is said.
    REQUIRE (rig.applied ("videoInput.create", { text ("Camera 1"), text ("device"), text ("dl-1a2b3c4d"), text ("MC000071") }));
    const std::string in = "/godot/videoInput/MC000071/";
    CHECK (rig.at (in + "kind") == "device");
    CHECK (rig.at (in + "videoMode") == "auto");
    REQUIRE (rig.applied ("node.set", { text (in + "videoMode"), text ("1080i50") }));
    REQUIRE (rig.applied ("node.set", { text (in + "videoMode"), text ("auto") }));
    CHECK_FALSE (rig.applied ("node.set", { text (in + "videoMode"), text ("1080x") }));
    CHECK (rig.at (in + "format").empty());

    //  An insert is never a card's: its round trip is another program's.
    CHECK_FALSE (rig.applied ("videoInsert.create", { text ("Wrong"), text ("device"), text (""), text (""), text ("MC000072") }));
    CHECK_FALSE (rig.applied ("videoInput.create", { text ("Wrong"), text ("decklink"), text (""), text ("MC000073") }));
}

TEST_CASE ("video: wfg validate says a video cue on no canvas shows nothing, and a canvas row naming a cue")
{
    Rig rig;

    CHECK (rig.problemsAbout ("Video[VD000002]").empty());

    REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (2), text ("video"),
                                          text ("Nowhere"), text ("VD000031") }));

    const auto nowhere = rig.problemsAbout ("Video[VD000031]");
    REQUIRE (nowhere.size() == 1);
    CHECK (nowhere.front().find ("no canvas") != std::string::npos);

    /*  A CANVAS ROW NAMING A CUE is the refers check's: the table says the row
        points at a canvas, and a memo is not one. */
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000031/canvas"), text ("VD000003") }));
    CHECK_FALSE (rig.problemsAbout ("VD000003").empty());
}

TEST_CASE ("video: a fixture with a picture reads and writes back to the same bytes")
{
    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (videoBundle(), document).ok);

    juce::MemoryBlock block;
    REQUIRE (videoBundle().getChildFile ("show.xml").loadFileAsData (block));

    const auto written = doc::CanonicalXml::write (document);
    const std::string onDisk (static_cast<const char*> (block.getData()), block.getSize());

    CHECK (written == onDisk);
}

//==============================================================================
/*  AND HOW ONE RUNS (Phase 8a, namespace draft 35.4 and 35.5), against a
    picture side of the test's own that writes down what it is told: GO brings
    the layer up a horizon ahead, over the cue's fade-in, and it holds; Esc
    takes it down to black over the panic fade and the run ends when it gets
    there; a double Esc clears every canvas at once; a stop takes the layer
    off now. With no player, so the points are on the tick's own clock - the
    configuration `wfg serve` without a sound card is in.
*/
namespace
{
    using FakeSink = wfg::testing::FakeVideoSink;

    struct VideoRig
    {
        VideoRig()
        {
            engine.log().openInMemory ({});
            REQUIRE (doc::Bundle::open (videoBundle(), document).ok);
            REQUIRE (document.setAttribute ("/godot/list/goDebounce", "0").ok);

            /*  WITH A TEXT CUE'S FIELDS (namespace draft 61): their door in
                front of the document, as serve and a replay have it. */
            doc::registerDocumentCommands (engine.commands(), document, {}, cue::textFieldWriteFor (fields));
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerRunCommands (engine.commands(), runs);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

            runner.setVideo (&sink);
            runner.setSamplesPerTick (960);
            runner.setTextFields (&fields);
        }

        Engine::TickResult tickOnce()
        {
            runner.beforeTick (engine, tick);
            return engine.processTick (tick++);
        }

        Engine::TickResult submitAndTick (const std::string& name, std::vector<osc::Value> args = {})
        {
            REQUIRE (engine.submit ("cli", name, std::move (args)));
            return tickOnce();
        }

        void ticks (int count)
        {
            for (int n = 0; n < count; ++n)
                tickOnce();
        }

        const cue::Run* runOf (const std::string& cueId) const
        {
            const cue::Run* found = nullptr;

            for (const auto& run : runs.all())
                if (run.cue == cueId)
                    found = runs.find (run.id);

            return found;
        }

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds { doc::IdRegistry::withSeed (23) };
        cue::Runner runner { document, runs, runIds, focus };
        FakeSink sink;
        cue::TextFields fields;
        std::int64_t tick = 0;
    };
}

TEST_CASE ("video: the opacity between the points - straight, held after the last, nothing before the first")
{
    const std::vector<video::Point> rise { { 1000, 0.0 }, { 2000, 1.0 } };

    CHECK (video::opacityAt (rise, 0) == doctest::Approx (0.0));
    CHECK (video::opacityAt (rise, 1000) == doctest::Approx (0.0));
    CHECK (video::opacityAt (rise, 1500) == doctest::Approx (0.5));
    CHECK (video::opacityAt (rise, 2000) == doctest::Approx (1.0));
    CHECK (video::opacityAt (rise, 9000) == doctest::Approx (1.0));

    /*  TWO AT ONE SAMPLE ARE A STEP, the later winning - a layer put up at
        once, and one taken down where a fade-out begins. */
    const std::vector<video::Point> step { { 100, 0.25 }, { 100, 0.75 }, { 300, 0.0 } };

    CHECK (video::opacityAt (step, 99) == doctest::Approx (0.0));
    CHECK (video::opacityAt (step, 100) == doctest::Approx (0.75));
    CHECK (video::opacityAt (step, 200) == doctest::Approx (0.375));
    CHECK (video::opacityAt (step, 400) == doctest::Approx (0.0));

    /*  A point with no clock is now. */
    const std::vector<video::Point> now { { -1, 0.6 } };
    CHECK (video::opacityAt (now, 0) == doctest::Approx (0.6));
    CHECK (video::lastSampleOf (rise) == 2000);

    CHECK (video::paintFromText ("#2040A0", 7) == 0x2040A0u);
    CHECK (video::paintFromText ("#ffffff", 7) == 0xFFFFFFu);
    CHECK (video::paintFromText ("2040A0", 6) == 0u);
    CHECK (video::paintFromText ("#20G0A0", 7) == 0u);
}

TEST_CASE ("video: a DCA's trim is how solid a picture is, along the fader's travel and never past its own")
{
    /*  THE AUTHOR'S ENDS (namespace draft 37.5, WE): nothing at the bottom,
        all of it at nought dB, and no more above; between, the show's fader
        travel over where nought dB sits on it - 0.85 of the way up. */
    CHECK (video::opacityForTrim (0.0) == doctest::Approx (1.0));
    CHECK (video::opacityForTrim (6.0) == doctest::Approx (1.0));
    CHECK (video::opacityForTrim (12.0) == doctest::Approx (1.0));
    CHECK (video::opacityForTrim (-6.0) == doctest::Approx (0.785 / 0.85));
    CHECK (video::opacityForTrim (-20.0) == doctest::Approx ((0.2 + 0.65 * 40.0 / 60.0) / 0.85));
    CHECK (video::opacityForTrim (-60.0) == doctest::Approx (0.2 / 0.85));
    CHECK (video::opacityForTrim (-120.0) == doctest::Approx (0.0));
    CHECK (video::opacityForTrim (-std::numeric_limits<double>::infinity()) == doctest::Approx (0.0));

    /*  ON THE PICTURE SIDE, a factor of the opacity's points: all of it
        before the DCA says anything, and what it says after. */
    video::region::LayerReading layer;
    layer.rings[static_cast<int> (video::Property::opacity)].count = 1;
    layer.rings[static_cast<int> (video::Property::opacity)].points[0] = { 0, 0.8 };
    CHECK (video::opacityOf (layer, 100) == doctest::Approx (0.8));

    layer.rings[static_cast<int> (video::Property::dca)].count = 1;
    layer.rings[static_cast<int> (video::Property::dca)].points[0] = { 50, 0.5 };
    CHECK (video::opacityOf (layer, 40) == doctest::Approx (0.8));
    CHECK (video::opacityOf (layer, 100) == doctest::Approx (0.4));
}

TEST_CASE ("video: a DCA marked on a video cue, or on its group, is followed while the picture is up")
{
    cue::DcaTable trims;
    VideoRig rig;
    rig.runner.setDcas (&trims);

    const auto pictures = rig.document.createDca ("Pictures").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000002/dca", pictures).ok);
    trims.set (pictures, -20.0);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (3);

    const auto* run = rig.runOf ("VD000002");
    REQUIRE (run != nullptr);

    /*  FROM THE SAMPLE IT COMES UP ON, the opacity's own first point. */
    const auto& dca = rig.sink.geometry[run->id][video::Property::dca];
    REQUIRE (dca.size() == 1);
    CHECK (dca[0].value == doctest::Approx (video::opacityForTrim (-20.0)));
    CHECK (dca[0].sample == rig.sink.points[run->id].front().sample);

    /*  RIDDEN UP PAST NOUGHT: where it stood held to a tick before, then all
        of it - and no more - a horizon ahead. */
    trims.set (pictures, 6.0);
    rig.ticks (1);

    REQUIRE (dca.size() == 3);
    CHECK (dca[1].value == doctest::Approx (video::opacityForTrim (-20.0)));
    CHECK (dca[2].value == doctest::Approx (1.0));
    CHECK (dca[2].sample - dca[1].sample == 960);

    /*  AT REST, nothing more is placed. */
    trims.set (pictures, 3.0);
    rig.ticks (5);
    CHECK (dca.size() == 3);

    /*  A GROUP'S MARK reaches the picture under it - a factor of its own,
        multiplied with the cue's (namespace draft §50, ABO; ABW): -10 dB and
        -10 dB is the factor of -10 twice, where it was once the factor of -20. */
    const auto scene = rig.document.createCue ("VD000001", 0, "group", "Scene").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + scene + "/mode", "timeline").ok);
    const auto wash = rig.document.createCue (scene, 0, "video", "Wash").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + wash + "/canvas", "VD000011").ok);

    const auto everything = rig.document.createDca ("Everything").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + scene + "/dca", everything).ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + wash + "/dca", pictures).ok);
    trims.set (pictures, -10.0);
    trims.set (everything, -10.0);

    rig.submitAndTick ("cue.fire", { osc::Value::string (scene) });
    rig.ticks (4);

    const auto* washRun = rig.runOf (wash);
    REQUIRE (washRun != nullptr);

    const auto& washDca = rig.sink.geometry[washRun->id][video::Property::dca];
    REQUIRE_FALSE (washDca.empty());
    const auto tenDown = video::opacityForTrim (-10.0);
    CHECK (washDca.back().value == doctest::Approx (tenDown * tenDown));

    /*  AND EACH MARK BENDS ITS OWN (ABU): the cue's fast at first, the group's
        slow at first, edited while the picture is up and followed a horizon
        ahead, as a DCA ridden is. */
    const auto placedBefore = washDca.size();
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + wash + "/dcaCurve", "50").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + scene + "/dcaCurve", "-50").ok);
    rig.ticks (1);

    REQUIRE (washDca.size() > placedBefore);
    CHECK (washDca.back().value == doctest::Approx (video::shapedOpacity (tenDown, 50.0)
                                                      * video::shapedOpacity (tenDown, -50.0)));
    CHECK (washDca.back().sample - washDca[washDca.size() - 2].sample == 960);
}

TEST_CASE ("video: a DCA mark's curve bends the fader's travel - fast at first above nought, slow below, the ends left where they are (§50, ABU)")
{
    //  Straight at nought: the travel as it was.
    for (const auto factor : { 0.0, 0.25, 0.5, 0.75, 1.0 })
        CHECK (video::shapedOpacity (factor, 0.0) == doctest::Approx (factor));

    //  At 100 the fourth root, fast at first; at -100 the fourth power, slow at first.
    CHECK (video::shapedOpacity (0.5, 100.0) == doctest::Approx (std::pow (0.5, 0.25)));
    CHECK (video::shapedOpacity (0.5, -100.0) == doctest::Approx (std::pow (0.5, 4.0)));
    CHECK (video::shapedOpacity (0.5, 50.0) == doctest::Approx (std::pow (0.5, 0.5)));
    CHECK (video::shapedOpacity (0.5, -50.0) == doctest::Approx (std::pow (0.5, 2.0)));
    CHECK (video::shapedOpacity (0.5, 50.0) > 0.5);
    CHECK (video::shapedOpacity (0.5, -50.0) < 0.5);

    //  The ends stay: the bottom hides, the top shows all of it.
    for (const auto curve : { -100.0, -50.0, 50.0, 100.0 })
    {
        CHECK (video::shapedOpacity (0.0, curve) == doctest::Approx (0.0));
        CHECK (video::shapedOpacity (1.0, curve) == doctest::Approx (1.0));
    }

    //  Past the range is the range; a factor past its ends is held to them.
    CHECK (video::shapedOpacity (0.5, 400.0) == doctest::Approx (video::shapedOpacity (0.5, 100.0)));
    CHECK (video::shapedOpacity (1.5, 50.0) == doctest::Approx (1.0));

    //  On a DCA at -20 dB, the shape a fader's travel takes.
    const auto twentyDown = video::opacityForTrim (-20.0);
    CHECK (video::shapedOpacity (twentyDown, 60.0) > twentyDown);
    CHECK (video::shapedOpacity (twentyDown, -60.0) < twentyDown);
}

TEST_CASE ("video: GO brings the layer up a horizon ahead over its fade-in, and it holds")
{
    VideoRig rig;

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (3);

    REQUIRE (rig.sink.shown.size() == 1);
    const auto& spec = rig.sink.shown.front();
    const auto* run = rig.runOf ("VD000002");
    REQUIRE (run != nullptr);

    CHECK (spec.id == run->id);
    CHECK (spec.canvas == "VD000011");
    CHECK (spec.layer == 0);
    CHECK (spec.source == "fill");
    CHECK (spec.paint == 0x2040A0u);

    /*  FROM NOTHING TO FULL OVER THE CUE'S SECOND, on Go.dot's samples: the
        fade-in is 48 000 of them at 960 a tick, and it starts two ticks ahead
        of the tick that placed it - the horizon with no player. */
    const auto& points = rig.sink.points[run->id];
    REQUIRE (points.size() == 2);
    CHECK (points[0].value == doctest::Approx (0.0));
    CHECK (points[1].value == doctest::Approx (1.0));
    CHECK (points[1].sample - points[0].sample == 48000);
    CHECK (points[0].sample % 960 == 0);

    /*  STARTED, and still up a long while after: a still holds until
        something stops it (VJ). */
    CHECK (run->state == cue::runState::playing);
    rig.ticks (200);
    CHECK_FALSE (rig.runOf ("VD000002")->isFinished());
    CHECK (rig.sink.removed.empty());
}

TEST_CASE ("video: Esc takes the picture down to black over the panic fade, and the run ends when it is black")
{
    VideoRig rig;

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (100);

    const auto runId = rig.runOf ("VD000002")->id;
    REQUIRE (rig.sink.points[runId].size() == 2);

    rig.submitAndTick ("run.stopAll");
    rig.ticks (1);

    /*  FROM WHERE IT IS - full, a second and more after its fade-in began -
        to nought over the show's panic fade, a second, and gone on the frame
        it gets there. */
    const auto& points = rig.sink.points[runId];
    REQUIRE (points.size() == 4);
    CHECK (points[2].value == doctest::Approx (1.0));
    CHECK (points[3].value == doctest::Approx (0.0));
    CHECK (points[3].sample - points[2].sample == 48000);

    REQUIRE (rig.sink.removed.size() == 1);
    CHECK (rig.sink.removed.front().first == runId);
    CHECK (rig.sink.removed.front().second == points[3].sample);

    /*  NOT ENDED ON THE PRESS: the run is stopping until the picture is
        black, then ended - its footers would run then, as a sound's do. */
    CHECK_FALSE (rig.runs.find (runId)->isFinished());
    rig.ticks (60);
    CHECK (rig.runs.find (runId)->isFinished());
    CHECK (rig.sink.clears == 0);
}

TEST_CASE ("video: a double Esc clears every canvas at once, and a stop takes the layer off now")
{
    {
        VideoRig rig;

        rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
        rig.ticks (10);

        const auto runId = rig.runOf ("VD000002")->id;

        rig.submitAndTick ("run.killAll");
        rig.ticks (2);

        CHECK (rig.sink.clears == 1);
        CHECK (rig.runs.find (runId)->isFinished());

        /*  Cleared, and not taken off a second time when the run ends. */
        CHECK (rig.sink.removed.empty());
    }

    {
        VideoRig rig;

        rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
        rig.ticks (10);

        const auto runId = rig.runOf ("VD000002")->id;

        rig.submitAndTick ("run.stop", { osc::Value::string (runId) });
        rig.ticks (2);

        CHECK (rig.runs.find (runId)->isFinished());
        REQUIRE (rig.sink.removed.size() == 1);
        CHECK (rig.sink.removed.front().first == runId);
        CHECK (rig.sink.removed.front().second == -1);
        CHECK (rig.sink.clears == 0);
    }
}

//==============================================================================
/*  A PICTURE IN THE PERSISTENT SECTION (namespace draft §151, BKK; the author,
    2026-11-28: "a logo overlay (still or animated), some masking, a video
    background (still or animated)"). Put up at the first step, left up while it
    is, brought down by Esc with everything else and put up again by the next
    step from its fade-in - a still has nothing to remember (§35.5) - and by a
    double Esc the same, at once (PRD §3.29). */
namespace
{
    struct PersistentVideoRig : VideoRig
    {
        PersistentVideoRig()
        {
            const auto made = document.createPersistent ("VD000001");
            REQUIRE (made.ok);
            section = made.id;
        }

        //  A step: the pointer on the memo and a GO, which is what makes the section check.
        void step()
        {
            REQUIRE (submitAndTick ("standby.set", { osc::Value::string ("VD000003") }).applied == 1);
            REQUIRE (submitAndTick ("go").applied >= 1);
            ticks (30);
        }

        std::string section;
    };
}

TEST_CASE ("video: a still in the persistent section is up from the first step, and back at the next after Esc or a double Esc")
{
    PersistentVideoRig rig;

    const auto logo = rig.document.createCue (rig.section, 0, "video", "Logo").id;
    REQUIRE_FALSE (logo.empty());
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + logo + "/canvas", "VD000011").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + logo + "/layer", "10").ok);

    //  Not a warning any more: the section puts it up.
    for (const auto& problem : rig.document.validate())
        CHECK (problem.find ("does not put up a video cue") == std::string::npos);

    rig.step();

    const auto* first = rig.runOf (logo);
    REQUIRE (first != nullptr);
    CHECK (first->asserted);
    CHECK_FALSE (first->isFinished());
    const auto firstId = first->id;

    //  Left up at the next step: one run, the same one.
    rig.step();
    CHECK (rig.runOf (logo)->id == firstId);

    //  Esc takes it down over the panic fade, and the next step puts it up again.
    rig.submitAndTick ("run.stopAll");
    rig.ticks (80);
    CHECK (rig.runs.find (firstId)->isFinished());

    rig.step();
    const auto* again = rig.runOf (logo);
    REQUIRE (again != nullptr);
    CHECK (again->id != firstId);
    CHECK (again->asserted);
    CHECK_FALSE (again->resumed);          // a still is put up, not carried on
    CHECK_FALSE (again->isFinished());
    const auto againId = again->id;

    //  A double Esc: off at once, and back at the next step.
    rig.submitAndTick ("run.killAll");
    rig.ticks (2);
    CHECK (rig.runs.find (againId)->isFinished());

    rig.step();
    const auto* third = rig.runOf (logo);
    REQUIRE (third != nullptr);
    CHECK (third->id != againId);
    CHECK_FALSE (third->isFinished());
}

TEST_CASE ("video: a movie in the persistent section paused by Esc carries on from where it was at the next step, its locked sound with it")
{
    PersistentVideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 20.0 }, { "clip (sound).wav", 20.0 } };
    rig.runner.setMediaDurations (&lengths);

    const auto movie = rig.document.createCue (rig.section, 0, "video", "Background").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie + "/source", "movie").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie + "/canvas", "VD000011").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie + "/file", "clip.mov").ok);

    const auto sound = rig.document.createCue (rig.section, 1, "media", "Background sound").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + sound + "/file", "clip (sound).wav").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + sound + "/lockedTo", movie).ok);

    rig.step();

    const auto* first = rig.runOf (movie);
    REQUIRE (first != nullptr);
    CHECK (first->asserted);
    const auto firstId = first->id;

    //  The sound is the movie's: under it, and never asserted on its own.
    const auto* firstSound = rig.runOf (sound);
    REQUIRE (firstSound != nullptr);
    CHECK (firstSound->parent == firstId);

    const auto started = rig.runs.find (firstId)->startedAtTick;
    REQUIRE (started >= 0);

    rig.ticks (100);

    const auto pressedAt = rig.tick;
    rig.submitAndTick ("run.stopAll");
    rig.ticks (80);
    REQUIRE (rig.runs.find (firstId)->isFinished());

    rig.step();

    const auto* again = rig.runOf (movie);
    REQUIRE (again != nullptr);
    CHECK (again->id != firstId);
    CHECK (again->asserted);
    CHECK (again->resumed);

    /*  WITH NO AUDIO SIDE the second is counted from the run's start at its
        speed, as a bed's is (K8's fallback). */
    const auto expected = static_cast<double> (pressedAt - started) / 50.0;
    CHECK (again->startOffset == doctest::Approx (expected));

    //  The picture comes up there.
    const auto& times = rig.sink.geometry[again->id][video::Property::time];
    REQUIRE_FALSE (times.empty());
    CHECK (times.front().value == doctest::Approx (expected).epsilon (0.02));

    //  And its sound with it, at the same second, under the new run.
    const auto* againSound = rig.runOf (sound);
    REQUIRE (againSound != nullptr);
    CHECK (againSound->parent == again->id);
    CHECK (againSound->startOffset == doctest::Approx (expected));
    CHECK (againSound->resumed);
}

TEST_CASE ("video: with no picture side a video cue still runs, holds and stops - a replay's configuration")
{
    VideoRig rig;
    rig.runner.setVideo (nullptr);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (5);

    const auto* run = rig.runOf ("VD000002");
    REQUIRE (run != nullptr);
    CHECK (run->state == cue::runState::playing);

    rig.submitAndTick ("run.stopAll");
    rig.ticks (60);
    CHECK (rig.runOf ("VD000002")->isFinished());
}

TEST_CASE ("video: Doh! takes a picture seen down as Esc does, and the corrected GO puts it up again")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("list.focus", { osc::Value::string ("VD000001") }).applied >= 1);
    rig.submitAndTick ("go");
    rig.ticks (10);

    const auto* first = rig.runOf ("VD000002");
    REQUIRE (first != nullptr);
    const auto firstId = first->id;
    REQUIRE (rig.sink.shown.size() == 1);
    REQUIRE (first->startedAtTick >= 0);

    /*  SEEN COUNTS AS HEARD (VK): brought down to black over the panic fade,
        and gone when it gets there - not left up, not cut. */
    rig.submitAndTick ("go.doh");
    rig.ticks (1);

    const auto& points = rig.sink.points[firstId];
    REQUIRE (points.size() == 4);
    CHECK (points[3].value == doctest::Approx (0.0));
    REQUIRE (rig.sink.removed.size() == 1);
    CHECK (rig.sink.removed.front().first == firstId);

    rig.ticks (60);
    CHECK (rig.runs.find (firstId)->isFinished());

    /*  THE CORRECTED GO puts the same cue up again, as a new layer. */
    rig.submitAndTick ("go");
    rig.ticks (5);

    CHECK (rig.sink.shown.size() == 2);
    const auto* again = rig.runOf ("VD000002");
    REQUIRE (again != nullptr);
    CHECK (again->id != firstId);
    CHECK_FALSE (again->isFinished());
}

TEST_CASE ("video: a picture cue at standby is named to the renderer to read, and GO shows it with its geometry")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Portrait"),
                                                osc::Value::string ("VD000040"),
                                                osc::Value::string ("source"), osc::Value::string ("picture"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("portrait.png"),
                                                osc::Value::string ("fit"), osc::Value::string ("fill"),
                                                osc::Value::string ("scale"), osc::Value::string ("80"),
                                                osc::Value::string ("rotation"), osc::Value::string ("15"),
                                                osc::Value::string ("flipH"), osc::Value::string ("true"),
                                                osc::Value::string ("opacity"), osc::Value::string ("50") }).applied >= 1);

    /*  AT STANDBY, READ AHEAD (VX): its whole path handed to the picture side
        before anybody presses GO. */
    REQUIRE (rig.submitAndTick ("standby.set", { osc::Value::string ("VD000040") }).applied >= 1);
    rig.ticks (2);

    REQUIRE (rig.sink.prepared.size() == 1);
    CHECK (juce::String (rig.sink.prepared.front()).endsWith ("portrait.png"));

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000040") });
    rig.ticks (3);

    REQUIRE (rig.sink.shown.size() == 1);
    const auto& spec = rig.sink.shown.front();
    CHECK (spec.source == "picture");
    CHECK (juce::String (spec.file).endsWith ("portrait.png"));
    CHECK (spec.fit == "fill");
    CHECK (spec.scale == doctest::Approx (80.0));
    CHECK (spec.rotation == doctest::Approx (15.0));
    CHECK (spec.flipH);
    CHECK_FALSE (spec.flipV);

    /*  OPACITY IN % (VR): fifty of them is half. */
    const auto& points = rig.sink.points[spec.id];
    REQUIRE_FALSE (points.empty());
    CHECK (points.back().value == doctest::Approx (0.5));
}

//==============================================================================
/*  READ AHEAD WHERE SOUNDS ARE ARMED (namespace draft §48, AAL): what the next
    GO starts, walked as `armablesFor` walks it - the cue, a sequence's first
    member, a timeline's members with no pre-wait - its stills and movies handed
    to the picture side before GO, a movie with the second GO will start it at.
*/
namespace
{
    std::string videoCueIn (VideoRig& rig, const std::string& parent, int index, const std::string& source,
                            const std::string& file, const std::string& name = "Picture")
    {
        const auto made = rig.document.createCue (parent, index, "video", name);
        INFO (made.reason, " making ", file, " at ", index);
        REQUIRE (made.ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + made.id + "/canvas", "VD000011").ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + made.id + "/source", source).ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + made.id + "/file", file).ok);
        return made.id;
    }

    std::string groupIn (VideoRig& rig, int index, const std::string& mode)
    {
        const auto made = rig.document.createCue ("VD000001", index, "group", "Scene");
        INFO (made.reason);
        REQUIRE (made.ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + made.id + "/mode", mode).ok);
        return made.id;
    }

    void standbyOn (VideoRig& rig, const std::string& cueId, const std::string& listId = "VD000001")
    {
        REQUIRE (rig.document.setAttribute ("/godot/list/" + listId + "/standby", cueId).ok);
        rig.ticks (2);
    }

    std::vector<std::string> namesOf (const std::vector<video::Preload>& items)
    {
        std::vector<std::string> out;

        for (const auto& item : items)
            out.push_back (juce::File (juce::String (item.path)).getFileName().toStdString());

        return out;
    }
}

TEST_CASE ("video read-ahead: a scene's first pictures and movies are read before GO, as its first sounds are armed")
{
    VideoRig rig;

    /*  A SEQUENCE: its first member, and only it. */
    const auto sequence = groupIn (rig, 0, "sequence");
    videoCueIn (rig, sequence, 0, "picture", "first.png");
    videoCueIn (rig, sequence, 1, "picture", "second.png");

    standbyOn (rig, sequence);
    CHECK (namesOf (rig.sink.preloads) == std::vector<std::string> { "first.png" });

    /*  A TIMELINE: every member with no pre-wait - a still and a movie - and
        neither the one two seconds in nor a disabled one. */
    const auto timeline = groupIn (rig, 1, "timeline");
    videoCueIn (rig, timeline, 0, "picture", "wash.png");
    const auto later = videoCueIn (rig, timeline, 1, "picture", "later.png");
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + later + "/preWait", "2").ok);
    const auto off = videoCueIn (rig, timeline, 2, "picture", "off.png");
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + off + "/enabled", "false").ok);
    videoCueIn (rig, timeline, 3, "movie", "clip.mov");
    videoCueIn (rig, timeline, 4, "fill", {});

    standbyOn (rig, timeline);
    REQUIRE (namesOf (rig.sink.preloads) == std::vector<std::string> { "wash.png", "clip.mov" });
    CHECK_FALSE (rig.sink.preloads[0].movie);
    CHECK (rig.sink.preloads[1].movie);
    CHECK (rig.sink.preloads[1].seconds == doctest::Approx (0.0));
    CHECK (rig.sink.preloads[1].direction == 1);

    /*  A SAMPLER GROUP AT STANDBY: nothing - a hand starts its members, not a
        GO; the GO that arms the bank is what reads its pictures ahead (§49,
        ABF). */
    const auto sampler = groupIn (rig, 2, "sampler");
    videoCueIn (rig, sampler, 0, "picture", "pad.png");

    standbyOn (rig, sampler);
    CHECK (rig.sink.preloads.empty());

    /*  AND THE READOUT says what is got ready, cue by cue. */
    standbyOn (rig, timeline);
    const auto& ahead = rig.runner.listState().ahead();
    REQUIRE (ahead.size() == 2);
    CHECK (ahead[0].kind == "picture");
    CHECK (ahead[1].kind == "movie");
    CHECK_FALSE (ahead[0].missing);
}

TEST_CASE ("video read-ahead: a movie is read from the second GO starts it at, and which way it plays")
{
    VideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 6.0 } };
    rig.runner.setMediaDurations (&lengths);

    const auto movie = videoCueIn (rig, "VD000001", 0, "movie", "clip.mov", "Clip");

    //  Its start offset.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie + "/startOffset", "3").ok);
    standbyOn (rig, movie);
    REQUIRE (rig.sink.preloads.size() == 1);
    CHECK (rig.sink.preloads[0].seconds == doctest::Approx (3.0));
    CHECK (rig.sink.preloads[0].direction == 1);

    //  Backwards with no range: from the file's end (§41).
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie + "/rate", "-1").ok);
    rig.ticks (2);
    REQUIRE (rig.sink.preloads.size() == 1);
    CHECK (rig.sink.preloads[0].seconds == doctest::Approx (6.0));
    CHECK (rig.sink.preloads[0].direction == -1);

    //  With ranges: the first range's in point, or its out point backwards.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie + "/startOffset", "0").ok);
    REQUIRE (rig.document.createRange (movie, 1.5, 4.0).ok);
    REQUIRE (rig.document.createRange (movie, 5.0, 5.5).ok);
    rig.ticks (2);
    CHECK (rig.sink.preloads[0].seconds == doctest::Approx (4.0));
    CHECK (rig.sink.preloads[0].direction == -1);

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie + "/rate", "1").ok);
    rig.ticks (2);
    CHECK (rig.sink.preloads[0].seconds == doctest::Approx (1.5));
    CHECK (rig.sink.preloads[0].direction == 1);

    /*  AND GO PUTS THE PLAYHEAD WHERE IT WAS READ: one answer, `movieStartOf`. */
    rig.submitAndTick ("go");
    rig.ticks (3);

    const auto* run = rig.runOf (movie);
    REQUIRE (run != nullptr);
    const auto& times = rig.sink.geometry[run->id][video::Property::time];
    REQUIRE_FALSE (times.empty());
    CHECK (times.front().value == doctest::Approx (1.5));
}

TEST_CASE ("video read-ahead: the focused list's come first, another list's after, and no more than the region holds")
{
    VideoRig rig;

    /*  ANOTHER LIST'S STANDBY PICTURE is still read (AAP), after the focused
        list's. */
    const auto other = rig.document.createList ("Second");
    REQUIRE (other.ok);
    const auto elsewhere = videoCueIn (rig, other.id, 0, "picture", "elsewhere.png");
    const auto here = videoCueIn (rig, "VD000001", 0, "picture", "here.png");

    REQUIRE (rig.document.setAttribute ("/godot/list/" + other.id + "/standby", elsewhere).ok);
    standbyOn (rig, here);
    CHECK (namesOf (rig.sink.preloads) == std::vector<std::string> { "here.png", "elsewhere.png" });

    /*  FORTY STILLS STARTING AT ONCE: the first thirty-two, in their order. */
    const auto timeline = groupIn (rig, 1, "timeline");

    for (int n = 0; n < 40; ++n)
        videoCueIn (rig, timeline, n, "picture", "still" + std::to_string (n) + ".png");

    standbyOn (rig, timeline);
    const auto names = namesOf (rig.sink.preloads);
    REQUIRE (names.size() == video::preloadsAtMost);
    CHECK (names.front() == "still0.png");
    CHECK (names.back() == "still31.png");
}

TEST_CASE ("video read-ahead: a file the show does not have is not sent and is said missing, and found when it comes back")
{
    VideoRig rig;

    //  Its own name in this process: the C and fr_FR shards run this case side by side (2026-10-13).
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("wfg-read-ahead-" + juce::Uuid().toDashedString());
    REQUIRE (folder.createDirectory());
    REQUIRE (folder.getChildFile ("there.png").replaceWithText ("not really a picture"));
    rig.runner.setMediaFolder (folder.getFullPathName().toStdString());

    const auto timeline = groupIn (rig, 0, "timeline");
    videoCueIn (rig, timeline, 0, "picture", "there.png");
    const auto gone = videoCueIn (rig, timeline, 1, "picture", "gone.png");

    standbyOn (rig, timeline);
    CHECK (namesOf (rig.sink.preloads) == std::vector<std::string> { "there.png" });

    const auto& ahead = rig.runner.listState().ahead();
    REQUIRE (ahead.size() == 2);
    CHECK_FALSE (ahead[0].missing);
    CHECK (ahead[1].cue == gone);
    CHECK (ahead[1].missing);

    /*  PUT BACK, it is found within a second, with no edit to the show. */
    REQUIRE (folder.getChildFile ("gone.png").replaceWithText ("back again"));
    rig.ticks (60);
    CHECK (namesOf (rig.sink.preloads) == std::vector<std::string> { "there.png", "gone.png" });
    CHECK_FALSE (rig.runner.listState().ahead()[1].missing);

    folder.deleteRecursively();
}

TEST_CASE ("video read-ahead: a picture the disk has not answered for holds no tick, is neither sent nor said missing, and is sent once the disk answers (audit 2026-12-24, A7)")
{
    /*  Reading ahead asked the disk three things for each picture, on the tick
        thread. Here the disk answers nothing until it is let. */
    VideoRig rig;

    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("wfg-read-ahead-held-" + juce::Uuid().toDashedString());
    REQUIRE (folder.createDirectory());
    REQUIRE (folder.getChildFile ("there.png").replaceWithText ("not really a picture"));
    const auto own = folder.getFullPathName().toStdString();
    rig.runner.setMediaFolder (own);

    wfgtest::HeldDisk disk;
    audio::MediaLocator locator { disk.settings() };
    const wfgtest::HeldDisk::Release release { disk };
    locator.setFolder (own);
    rig.runner.setMediaLocator (&locator);

    const auto still = videoCueIn (rig, "VD000001", 0, "picture", "there.png");
    const auto began = std::chrono::steady_clock::now();

    standbyOn (rig, still);
    rig.ticks (10);

    //  Twelve ticks beside a disk that never answered: a patience, not a wait without end.
    CHECK (std::chrono::steady_clock::now() - began < std::chrono::seconds (5));
    CHECK (rig.sink.preloads.empty());
    REQUIRE (rig.runner.listState().ahead().size() == 1);
    CHECK_FALSE (rig.runner.listState().ahead()[0].missing);

    //  It answers, and the list is made again on the tick after - no edit, and well inside the second.
    const auto before = locator.revision();
    disk.letGo();
    REQUIRE (wfgtest::movedPast (locator, before));
    rig.ticks (2);
    CHECK (namesOf (rig.sink.preloads) == std::vector<std::string> { "there.png" });
    CHECK_FALSE (rig.runner.listState().ahead()[0].missing);

    rig.runner.setMediaLocator (nullptr);
    folder.deleteRecursively();
}

TEST_CASE ("video read-ahead: in the tick after GO, the layer is shown before the list that no longer names it")
{
    VideoRig rig;

    const auto first = videoCueIn (rig, "VD000001", 0, "picture", "first.png");
    videoCueIn (rig, "VD000001", 1, "picture", "second.png");

    standbyOn (rig, first);
    REQUIRE (namesOf (rig.sink.preloads) == std::vector<std::string> { "first.png" });

    rig.sink.events.clear();
    rig.submitAndTick ("go");
    rig.ticks (2);

    /*  THE PICTURE GO SHOWS IS ON A LAYER BEFORE THE LIST DROPS IT: written
        the other way round, the renderer could read the list in between, hold
        the file nowhere, and let go of what it read ahead for this frame. */
    const auto shown = std::find_if (rig.sink.events.begin(), rig.sink.events.end(),
                                     [] (const std::string& event) { return juce::String (event).endsWith ("first.png"); });
    const auto dropped = std::find (rig.sink.events.begin(), rig.sink.events.end(), std::string ("prepare"));

    REQUIRE (shown != rig.sink.events.end());
    REQUIRE (dropped != rig.sink.events.end());
    CHECK (shown < dropped);
    CHECK (namesOf (rig.sink.preloads) == std::vector<std::string> { "second.png" });
}

//==============================================================================
/*  WHAT THE ROW SAYS (namespace draft §48, AAR): the word published as a cue's
    `prepare`, and why as its `prepareError`.
*/
TEST_CASE ("prepare words: a sound's from its run, armed once its voice is confirmed; a picture's from what the renderer holds")
{
    using video::region::HeldReading;
    using video::region::HeldState;

    cue::Run run;
    run.kind = "media";
    run.state = cue::runState::armed;
    run.prepare = cue::preparedness::armed;

    //  No player: no track, never confirmed - armed, as it always read.
    CHECK (cue::runWordOf (run).word == "armed");

    //  A voice asked of the audio side and not yet confirmed: getting ready.
    run.track = 0;
    CHECK (cue::runWordOf (run).word == "preparing");

    run.armConfirmed = true;
    CHECK (cue::runWordOf (run).word == "armed");

    //  An arm that failed: partial, and why.
    run.state = cue::runState::failed;
    run.error = cue::runError::mediaMissing;
    CHECK (cue::runWordOf (run).word == "partial");
    CHECK (cue::runWordOf (run).error == "media-missing");

    //  A picture or a movie, which has no run.
    const HeldReading ready { "/m/a.png", HeldState::ready };
    const HeldReading reading { "/m/a.png", HeldState::reading };
    const HeldReading failed { "/m/a.png", HeldState::failed, "not found" };

    CHECK (cue::videoWordOf (true, false, "running", true, &ready).word == "partial");
    CHECK (cue::videoWordOf (true, false, "stopped", false, nullptr).error == "media-missing");
    CHECK (cue::videoWordOf (false, false, "stopped", false, nullptr).word.empty());
    CHECK (cue::videoWordOf (false, false, "starting", false, nullptr).word == "preparing");
    CHECK (cue::videoWordOf (false, false, "running", false, &ready).word == "preparing");
    CHECK (cue::videoWordOf (false, false, "running", true, nullptr).word.empty());
    CHECK (cue::videoWordOf (false, false, "running", true, &reading).word == "preparing");
    CHECK (cue::videoWordOf (false, false, "running", true, &ready).word == "armed");
    CHECK (cue::videoWordOf (false, false, "running", true, &failed).word == "partial");
    CHECK (cue::videoWordOf (false, false, "running", true, &failed).error == "media-missing");

    /*  A movie being edited, its render not there yet (§55.5): partial and
        rendering, before anything else is asked. */
    CHECK (cue::videoWordOf (false, true, "running", true, &ready).word == "partial");
    CHECK (cue::videoWordOf (true, true, "stopped", false, nullptr).error == "rendering");
}

namespace
{
    std::shared_ptr<const tree::TreeSnapshot> treeOf (VideoRig& rig)
    {
        tree::MountTable mounts;
        tree::ParameterTree parameters { rig.document, rig.engine.commands(), mounts, rig.runs };
        parameters.setListState (&rig.runner.listState());
        parameters.markStale();

        tree::EngineState state;
        auto snapshot = parameters.publish (rig.tick, state);
        REQUIRE (snapshot != nullptr);
        return snapshot;
    }

    /*  A cue's row as the tree publishes it: (prepare, prepareError). */
    std::pair<std::string, std::string> rowOf (VideoRig& rig, const std::string& cueId)
    {
        const auto snapshot = treeOf (rig);

        return { client::model::text (*snapshot, "/godot/cue/" + cueId + "/prepare"),
                 client::model::text (*snapshot, "/godot/cue/" + cueId + "/prepareError") };
    }
}

TEST_CASE ("video read-ahead: the rows say what is got ready - a missing picture, a sound's failed arm while it is ahead, and nothing once it is not")
{
    VideoRig rig;

    //  Its own name in this process: the C and fr_FR shards run this case side by side (2026-10-13).
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("wfg-read-ahead-rows-" + juce::Uuid().toDashedString());
    REQUIRE (folder.createDirectory());
    REQUIRE (folder.getChildFile ("there.png").replaceWithText ("not really a picture"));
    rig.runner.setMediaFolder (folder.getFullPathName().toStdString());

    /*  A SCENE ON STANDBY: a still there, a still gone - and with no renderer,
        the one there is not being read at all. */
    const auto timeline = groupIn (rig, 0, "timeline");
    const auto there = videoCueIn (rig, timeline, 0, "picture", "there.png");
    const auto gone = videoCueIn (rig, timeline, 1, "picture", "gone.png");

    standbyOn (rig, timeline);
    CHECK (rowOf (rig, gone) == std::pair<std::string, std::string> { "partial", "media-missing" });
    CHECK (rowOf (rig, there) == std::pair<std::string, std::string> { "idle", "" });

    /*  AND THE WINDOW'S MARKS, made from those words: the missing still's,
        and nothing for the one nobody is reading. */
    {
        const auto snapshot = treeOf (rig);
        client::model::ShowModel show;
        REQUIRE (show.refresh (*snapshot, "VD000001"));

        const auto marks = client::model::readinessOf (*snapshot, show.rows());
        REQUIRE (marks.count (gone) == 1);
        CHECK (marks.at (gone).icon == client::model::Icon::missing);
        CHECK (marks.at (gone).text == "missing");
        CHECK (marks.count (there) == 0);
    }

    /*  A SOUND ON STANDBY whose arm failed: partial and why, while it is the
        newest run of its cue and still ahead. */
    const auto thunder = rig.document.createCue ("VD000001", 1, "media", "Thunder").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + thunder + "/file", "thunder.wav").ok);
    standbyOn (rig, thunder);

    rig.runs.create ("RUNFAIL1", thunder, "media");
    auto* failedArm = rig.runs.find ("RUNFAIL1");
    REQUIRE (failedArm != nullptr);
    failedArm->prepare = cue::preparedness::armed;
    failedArm->state = cue::runState::failed;
    failedArm->error = cue::runError::mediaMissing;

    CHECK (rowOf (rig, thunder) == std::pair<std::string, std::string> { "partial", "media-missing" });

    /*  AND STILL, ENDED LONGER AGO THAN THE TICK LOOKS (2026-10-13, namespace
        draft §31.5, M68): settled out of what the tick's passes read, it is
        still the newest run of its cue, and speaks from where the table
        keeps it. */
    failedArm->endedAtTick = 0;
    rig.runs.settle (cue::retentionTicks + 1);

    for (const auto& read : rig.runs.current())
        REQUIRE (read.id != "RUNFAIL1");

    CHECK (rowOf (rig, thunder) == std::pair<std::string, std::string> { "partial", "media-missing" });

    /*  ARMED AGAIN, newer: getting ready until the audio side confirms the
        voice, then armed - the failed one no longer speaks for it. */
    rig.runs.create ("RUNARM01", thunder, "media");
    auto* armed = rig.runs.find ("RUNARM01");
    REQUIRE (armed != nullptr);
    armed->prepare = cue::preparedness::armed;
    armed->state = cue::runState::armed;
    armed->track = 1;

    CHECK (rowOf (rig, thunder).first == "preparing");
    armed->armConfirmed = true;
    CHECK (rowOf (rig, thunder) == std::pair<std::string, std::string> { "armed", "" });

    /*  ENDED, AND THE STANDBY GONE ON: a finished run says nothing - where
        before its word stayed on the row until another run of its cue came. */
    armed->state = cue::runState::done;
    standbyOn (rig, timeline);
    CHECK (rowOf (rig, thunder) == std::pair<std::string, std::string> { "idle", "" });

    folder.deleteRecursively();
}

TEST_CASE ("video: a picture Esc'd in the tick it was fired comes up, goes down, and its run ends (§49)")
{
    VideoRig rig;

    /*  FIRED AND ESC'D BEFORE IT CAME UP: the report that it came up reaches
        the run after the stop, and must not hand it back to playing - it did,
        and the run never ended. */
    REQUIRE (rig.engine.submit ("cli", "cue.fire", { osc::Value::string ("VD000002") }));
    rig.submitAndTick ("run.stopAll");

    const auto* run = rig.runOf ("VD000002");
    REQUIRE (run != nullptr);
    const auto id = run->id;

    for (int n = 0; n < 300 && ! rig.runs.find (id)->isFinished(); ++n)
        rig.tickOnce();

    CHECK (rig.runs.find (id)->isFinished());
    REQUIRE_FALSE (rig.sink.removed.empty());
    CHECK (rig.sink.removed.back().first == id);
}

TEST_CASE ("video: a fade cue moves a picture's opacity, scale, offset and turn, and stops it when told")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (2),
                                                osc::Value::string ("fade"), osc::Value::string ("Drift"),
                                                osc::Value::string ("VD000050"),
                                                osc::Value::string ("target"), osc::Value::string ("VD000002"),
                                                osc::Value::string ("duration"), osc::Value::string ("1"),
                                                osc::Value::string ("video"),
                                                osc::Value::string ("offsetX:10 opacity:50 rotation:90 scale:150") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (80);

    const auto picture = rig.runOf ("VD000002")->id;

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000050") });
    rig.ticks (70);

    /*  EACH VALUE FROM WHERE IT WAS TO WHERE THE FADE SAYS, a point a tick:
        the scale from the cue's 100 % to 150, the opacity from full to half,
        and the fade's own run ended when it arrived. */
    const auto& scales = rig.sink.geometry[picture][video::Property::scale];
    REQUIRE (scales.size() > 40);
    CHECK (scales.front().value == doctest::Approx (100.0).epsilon (0.03));
    CHECK (scales.back().value == doctest::Approx (150.0));
    CHECK (rig.sink.geometry[picture][video::Property::offsetX].back().value == doctest::Approx (10.0));
    CHECK (rig.sink.geometry[picture][video::Property::rotation].back().value == doctest::Approx (90.0));
    CHECK (rig.sink.points[picture].back().value == doctest::Approx (0.5));

    for (std::size_t n = 1; n < scales.size(); ++n)
        CHECK (scales[n].sample >= scales[n - 1].sample);

    CHECK (rig.runOf ("VD000050")->isFinished());
    CHECK_FALSE (rig.runs.find (picture)->isFinished());
    CHECK (rig.sink.removed.empty());

    /*  AND A FADE THAT STOPS WHEN DONE takes the picture away where it
        arrives, and its run ends. */
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000050/stopWhenDone"),
                                              osc::Value::string ("true") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000050/video"),
                                              osc::Value::string ("opacity:0") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000050") });
    rig.ticks (70);

    REQUIRE (rig.sink.removed.size() == 1);
    CHECK (rig.sink.removed.front().first == picture);
    CHECK (rig.runs.find (picture)->isFinished());
}

/*  TWO FADES ON ONE PICTURE (audit 2026-12-24, AG1; namespace draft §183, BVG).
    Both went on placing points, so when the newer one arrived the older had
    the picture again: up to 100 %, and straight back down. */
TEST_CASE ("video: a fade takes a picture's opacity from the fade before it, which still brings the stop it was bringing")
{
    VideoRig rig;

    const auto fade = [&rig] (int index, const char* id, const char* name, const char* seconds, const char* moves)
    {
        REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (index),
                                                    osc::Value::string ("fade"), osc::Value::string (name),
                                                    osc::Value::string (id),
                                                    osc::Value::string ("target"), osc::Value::string ("VD000002"),
                                                    osc::Value::string ("duration"), osc::Value::string (seconds),
                                                    osc::Value::string ("video"), osc::Value::string (moves) }).applied >= 1);
    };

    fade (2, "VD000050", "Out", "4", "opacity:0");
    fade (3, "VD000051", "Back up", "0.5", "opacity:100");
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000050/stopWhenDone"),
                                              osc::Value::string ("true") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (80);
    const auto picture = rig.runOf ("VD000002")->id;

    //  Four seconds down to nothing, and a second into it...
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000050") });
    rig.ticks (50);
    REQUIRE_FALSE (rig.sink.points[picture].empty());
    CHECK (rig.sink.points[picture].back().value < 0.9);
    CHECK (rig.sink.points[picture].back().value > 0.5);

    //  ...half a second back up to full.
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000051") });
    rig.ticks (40);

    CHECK (rig.runOf ("VD000051")->isFinished());
    CHECK (rig.sink.points[picture].back().value == doctest::Approx (1.0));

    //  And it stays there: nothing places the older fade's value after it.
    const auto arrived = rig.sink.points[picture].size();
    rig.ticks (60);

    for (auto n = arrived; n < rig.sink.points[picture].size(); ++n)
        CHECK (rig.sink.points[picture][n].value == doctest::Approx (1.0));

    /*  THE STOP THAT WAS COMING STILL COMES, on the tick it was always going
        to (the sound's rule, the author's of 2026-09-06): the older fade is
        still running, and at its four seconds the picture goes. */
    CHECK_FALSE (rig.runOf ("VD000050")->isFinished());
    CHECK (rig.sink.removed.empty());
    CHECK_FALSE (rig.runs.find (picture)->isFinished());

    rig.ticks (70);

    REQUIRE (rig.sink.removed.size() == 1);
    CHECK (rig.sink.removed.front().first == picture);
    CHECK (rig.runOf ("VD000050")->isFinished());
}

TEST_CASE ("video: a fade keeps what a later one does not name, and ends when the last of it is taken")
{
    VideoRig rig;

    const auto fade = [&rig] (int index, const char* id, const char* name, const char* seconds, const char* moves)
    {
        REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (index),
                                                    osc::Value::string ("fade"), osc::Value::string (name),
                                                    osc::Value::string (id),
                                                    osc::Value::string ("target"), osc::Value::string ("VD000002"),
                                                    osc::Value::string ("duration"), osc::Value::string (seconds),
                                                    osc::Value::string ("video"), osc::Value::string (moves) }).applied >= 1);
    };

    fade (2, "VD000050", "Drift", "4", "opacity:50 scale:150");
    fade (3, "VD000051", "Back up", "0.5", "opacity:100");
    fade (4, "VD000052", "Back in", "0.5", "scale:100");

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (80);
    const auto picture = rig.runOf ("VD000002")->id;

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000050") });
    rig.ticks (30);

    //  The opacity is taken; the scale is still the first fade's, and it runs on.
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000051") });
    rig.ticks (40);

    CHECK (rig.runOf ("VD000051")->isFinished());
    CHECK_FALSE (rig.runOf ("VD000050")->isFinished());
    CHECK (rig.sink.points[picture].back().value == doctest::Approx (1.0));

    const auto& scales = rig.sink.geometry[picture][video::Property::scale];
    REQUIRE_FALSE (scales.empty());
    const auto partWay = scales.back().value;
    CHECK (partWay > 100.0);
    CHECK (partWay < 150.0);

    rig.ticks (10);
    CHECK (rig.sink.geometry[picture][video::Property::scale].back().value > partWay);
    CHECK (rig.sink.points[picture].back().value == doctest::Approx (1.0));

    //  The scale taken too: the first fade has nothing left, and its run ends well before its four seconds.
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000052") });
    rig.ticks (5);
    CHECK (rig.runOf ("VD000050")->isFinished());

    rig.ticks (40);
    CHECK (rig.runOf ("VD000052")->isFinished());
    CHECK (rig.sink.geometry[picture][video::Property::scale].back().value == doctest::Approx (100.0));
    CHECK (rig.sink.removed.empty());
    CHECK_FALSE (rig.runs.find (picture)->isFinished());
}

TEST_CASE ("video: a fade that stops when done and names nothing takes the picture out, and so does a stop's fade, alone and in a scene (audit 2026-12-26, B7, B8)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto* how : { "fade", "stop", "scene" })
    {
        CAPTURE (std::string (how));
        VideoRig rig;
        const auto inScene = std::string (how) == "scene";
        std::string shownCue = "VD000002";
        std::string aimedAt = shownCue;

        if (inScene)
        {
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                        str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
            REQUIRE (rig.submitAndTick ("object.move", { str ("VD000002"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);
            aimedAt = "VD000070";
        }

        if (std::string (how) == "fade")
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("fade"), str (""), str ("VD000050"),
                                                        str ("stopWhenDone"), str ("true"), str ("duration"), str ("2"),
                                                        str ("target"), str (aimedAt) }).applied >= 1);
        else
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("transport"), str (""), str ("VD000050"),
                                                        str ("verb"), str ("fade"), str ("duration"), str ("2"),
                                                        str ("target"), str (aimedAt) }).applied >= 1);

        rig.submitAndTick ("cue.fire", { str (aimedAt) });
        rig.ticks (80);
        REQUIRE (rig.runOf (shownCue) != nullptr);
        const auto picture = rig.runOf (shownCue)->id;

        //  Half-way it is half lit, still up, and the cue doing it is running.
        rig.submitAndTick ("cue.fire", { str ("VD000050") });
        rig.ticks (50);
        REQUIRE_FALSE (rig.sink.points[picture].empty());
        CHECK (rig.sink.points[picture].back().value > 0.3);
        CHECK (rig.sink.points[picture].back().value < 0.7);
        CHECK (rig.sink.removed.empty());
        CHECK_FALSE (rig.runOf ("VD000050")->isFinished());

        //  And at the end black, gone, and every run over.
        rig.ticks (90);
        CHECK (rig.sink.points[picture].back().value == doctest::Approx (0.0));
        CHECK (rig.sink.removed.size() == 1);
        CHECK (rig.runs.find (picture)->isFinished());
        CHECK (rig.runOf ("VD000050")->isFinished());
        CHECK ((! inScene || rig.runOf ("VD000070")->isFinished()));

        //  The cue's one report, however many things it faded.
        const auto records = LogFile::parse (rig.engine.log().contents()).records;
        CHECK (std::count_if (records.begin(), records.end(), [&rig] (const LogRecord& record)
                              { return record.command == "run.ended" && ! record.args.empty() && record.args[0].isString()
                                         && record.args[0].getString() == rig.runOf ("VD000050")->id; }) == 1);
    }
}

TEST_CASE ("video: a fade cue that stops a scene takes its pictures down with it, as a stop cue's fade does (audit 2026-12-27, cue-3)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };
    VideoRig rig;
    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("object.move", { str ("VD000002"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);
    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("fade"), str (""), str ("VD000050"),
                                                str ("stopWhenDone"), str ("true"), str ("duration"), str ("2"),
                                                str ("target"), str ("VD000070") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { str ("VD000070") });
    rig.ticks (80);
    REQUIRE (rig.runOf ("VD000002") != nullptr);
    const auto picture = rig.runOf ("VD000002")->id;

    rig.submitAndTick ("cue.fire", { str ("VD000050") });
    rig.ticks (50);
    CHECK (rig.sink.points[picture].back().value > 0.3);
    CHECK (rig.sink.points[picture].back().value < 0.7);
    CHECK (rig.sink.removed.empty());

    rig.ticks (90);
    CHECK (rig.sink.points[picture].back().value == doctest::Approx (0.0));
    CHECK (rig.sink.removed.size() == 1);
    CHECK (rig.runOf ("VD000070")->isFinished());
    CHECK (rig.runOf ("VD000050")->isFinished());

    const auto records = LogFile::parse (rig.engine.log().contents()).records;
    CHECK (std::count_if (records.begin(), records.end(), [&rig] (const LogRecord& record)
                          { return record.command == "run.ended" && ! record.args.empty() && record.args[0].isString()
                                     && record.args[0].getString() == rig.runOf ("VD000050")->id; }) == 1);
}

TEST_CASE ("video: a picture due while its scene is fading out comes up as far down as the scene is, and goes to black with it (audit 2026-12-27, cue-7)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto* how : { "a stop cue", "a fade cue", "with a fade-in", "taken back" })
    {
        const auto word = std::string (how);
        CAPTURE (word);
        VideoRig rig;
        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                    str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("object.move", { str ("VD000002"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);
        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000070"), osc::Value::int32 (1), str ("video"), str ("Later"), str ("VD000071"),
                                                    str ("source"), str ("fill"), str ("canvas"), str ("VD000011"),
                                                    str ("preWait"), str ("2"),
                                                    str ("fadeIn"), str (word == "with a fade-in" ? "0.4" : "0") }).applied >= 1);

        if (word == "a fade cue")
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("fade"), str (""), str ("VD000050"),
                                                        str ("stopWhenDone"), str ("true"), str ("duration"), str ("2"),
                                                        str ("target"), str ("VD000070") }).applied >= 1);
        else
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("transport"), str (""), str ("VD000050"),
                                                        str ("verb"), str ("fade"), str ("duration"), str ("2"),
                                                        str ("target"), str ("VD000070") }).applied >= 1);

        REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
        rig.submitAndTick ("cue.fire", { str ("VD000070") });
        rig.ticks (60);                                     // the first is up, its own fade-in done; the second is due in 0.8 s
        REQUIRE (rig.runOf ("VD000002") != nullptr);
        const auto first = rig.runOf ("VD000002")->id;
        REQUIRE (rig.submitAndTick ("standby.set", { str ("VD000050") }).applied >= 1);
        rig.submitAndTick ("go");

        for (int n = 0; n < 80 && (rig.runOf ("VD000071") == nullptr || rig.sink.points[rig.runOf ("VD000071")->id].empty()); ++n)
            rig.ticks (1);

        REQUIRE (rig.runOf ("VD000071") != nullptr);
        const auto second = rig.runOf ("VD000071")->id;
        REQUIRE_FALSE (rig.sink.points[second].empty());

        if (word == "with a fade-in")
        {
            CHECK (rig.sink.points[second].front().value == doctest::Approx (0.0));
            rig.ticks (10);
            CHECK (rig.sink.points[second].back().value == doctest::Approx (rig.sink.points[first].back().value / 2.0).epsilon (0.15));
            rig.ticks (15);
        }

        //  Beside the one that was up already, whose fade is the scene's.
        CHECK (rig.sink.points[second].back().value == doctest::Approx (rig.sink.points[first].back().value).epsilon (0.02));
        CHECK (rig.sink.points[second].back().value < 0.7);

        for (const auto& point : rig.sink.points[second])
            CHECK (point.value < 0.7);

        if (word == "taken back")
        {
            //  Doh! brings both back to where the scene has them, which for the second is full.
            rig.submitAndTick ("go.doh");
            rig.ticks (100);
            CHECK (rig.sink.points[first].back().value == doctest::Approx (1.0));
            CHECK (rig.sink.points[second].back().value == doctest::Approx (1.0));
            CHECK (rig.sink.removed.empty());
            continue;
        }

        rig.ticks (100);
        CHECK (rig.sink.points[second].back().value == doctest::Approx (0.0));
        CHECK (rig.sink.removed.size() == 2);
        CHECK (rig.runOf ("VD000070")->isFinished());
        CHECK (rig.runOf ("VD000050")->isFinished());
    }
}

TEST_CASE ("video: a fade-out fired while the picture waits its pre-wait takes it out all the same (audit 2026-12-26, B92)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };
    VideoRig rig;
    REQUIRE (rig.submitAndTick ("node.set", { str ("/godot/cue/VD000002/preWait"), str ("2") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("fade"), str (""), str ("VD000050"),
                                                str ("stopWhenDone"), str ("true"), str ("duration"), str ("0.5"),
                                                str ("target"), str ("VD000002"), str ("video"), str ("opacity:0") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { str ("VD000002") });
    rig.ticks (10);
    rig.submitAndTick ("cue.fire", { str ("VD000050") });
    rig.ticks (40);
    CHECK (rig.runOf ("VD000002")->isFinished());
    CHECK (rig.runOf ("VD000050")->isFinished());
    rig.ticks (120);
    CHECK (rig.runOf ("VD000002")->isFinished());
    CHECK (rig.sink.shown.empty());
}

TEST_CASE ("video: Doh! on a GO that caught a picture fading out lets it go on to black (audit 2026-12-26, B11)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const bool stops : { false, true })
    {
        CAPTURE (stops);
        VideoRig rig;

        const auto fade = [&] (int index, const char* id, const char* seconds, const char* moves, const char* stop)
        {
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (index), str ("fade"), str (id), str (id),
                                                        str ("target"), str ("VD000002"), str ("duration"), str (seconds),
                                                        str ("video"), str (moves), str ("stopWhenDone"), str (stop) }).applied >= 1);
        };

        fade (1, "VD000050", "6", "opacity:0", stops ? "true" : "false");
        fade (2, "VD000051", "0.5", "opacity:100", "false");
        REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);

        rig.submitAndTick ("go");
        rig.ticks (80);
        const auto picture = rig.runOf ("VD000002")->id;

        rig.submitAndTick ("go");
        rig.ticks (100);
        const auto caught = rig.sink.points[picture].back().value;
        CHECK (caught < 0.75);
        CHECK (caught > 0.55);

        rig.submitAndTick ("go");
        rig.ticks (15);
        rig.submitAndTick ("go.doh");

        //  Two seconds on, it is well under where the GO caught it, and going down.
        rig.ticks (100);
        CHECK (rig.sink.points[picture].back().value < 0.5);
        CHECK (rig.sink.points[picture].back().value > 0.1);

        rig.ticks (110);
        CHECK (rig.sink.points[picture].back().value < 0.01);
        CHECK (rig.sink.removed.size() == (stops ? 1u : 0u));
    }
}

TEST_CASE ("video: Doh! says a picture its GO stopped was not put back")
{
    /*  AG2 (audit 2026-12-24; namespace draft §184). The picture stayed down
        and the report was empty: a Doh! that put nothing back read as one that
        had put everything back. Seating the picture again is not built; the
        report now says what it did not do, as PRD §3.32 asks. */
    VideoRig rig;

    //  After the wash in the list: the GO after the wash's stops it.
    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (1),
                                                osc::Value::string ("transport"), osc::Value::string ("Out"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("target"), osc::Value::string ("VD000002") }).applied >= 1);

    REQUIRE (rig.submitAndTick ("list.focus", { osc::Value::string ("VD000001") }).applied >= 1);
    rig.submitAndTick ("go");
    rig.ticks (80);

    const auto picture = rig.runOf ("VD000002")->id;
    REQUIRE_FALSE (rig.runs.find (picture)->isFinished());

    rig.submitAndTick ("go");

    for (int n = 0; n < 100 && ! rig.runs.find (picture)->isFinished(); ++n)
        rig.tickOnce();

    REQUIRE (rig.runs.find (picture)->isFinished());

    rig.submitAndTick ("go.doh");
    rig.ticks (5);

    const auto said = rig.runner.listState().dohReport().text;
    INFO ("the Doh! said: " << said);
    CHECK (said.find ("a picture the GO stopped - not put back") != std::string::npos);
}

TEST_CASE ("video: Doh! puts back what a GO's fade moved on a picture, and leaves what a hand moved since (namespace draft §94)")
{
    VideoRig rig;

    //  After the wash in the list: the GO after the wash's moves it.
    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (1),
                                                osc::Value::string ("fade"), osc::Value::string ("Drift"),
                                                osc::Value::string ("VD000050"),
                                                osc::Value::string ("target"), osc::Value::string ("VD000002"),
                                                osc::Value::string ("duration"), osc::Value::string ("1"),
                                                osc::Value::string ("video"),
                                                osc::Value::string ("offsetX:10 opacity:50 scale:150") }).applied >= 1);

    REQUIRE (rig.submitAndTick ("list.focus", { osc::Value::string ("VD000001") }).applied >= 1);
    rig.submitAndTick ("go");
    rig.ticks (80);

    const auto picture = rig.runOf ("VD000002")->id;

    rig.submitAndTick ("go");
    REQUIRE (rig.runOf ("VD000050") != nullptr);
    rig.ticks (70);

    const auto& scales = rig.sink.geometry[picture][video::Property::scale];
    const auto& offsets = rig.sink.geometry[picture][video::Property::offsetX];
    const auto& opacity = rig.sink.points[picture];
    REQUIRE_FALSE (scales.empty());
    REQUIRE (scales.back().value == doctest::Approx (150.0));
    REQUIRE (opacity.back().value == doctest::Approx (0.5));

    //  A hand on the offset since the GO: a step to 25.
    rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/offsetX"), osc::Value::float64 (25.0) });
    rig.ticks (2);
    REQUIRE (offsets.back().value == doctest::Approx (25.0));

    /*  DOH! brings the scale and the opacity back over the panic fade, from
        where they are, and leaves the offset where the hand put it. The
        picture stays up: the GO did not start it. */
    const auto before = scales.size();
    rig.submitAndTick ("go.doh");
    rig.ticks (70);

    CHECK (scales.back().value == doctest::Approx (100.0));
    CHECK (opacity.back().value == doctest::Approx (1.0));
    CHECK (offsets.back().value == doctest::Approx (25.0));
    CHECK_FALSE (rig.runs.find (picture)->isFinished());
    CHECK (rig.sink.removed.empty());

    //  Along the way, not in one step: Doh!'s points.
    auto between = 0;

    for (auto n = before; n < scales.size(); ++n)
        if (scales[n].value > 100.5 && scales[n].value < 149.5)
            ++between;

    CHECK (between > 40);
}

TEST_CASE ("video: a movie with no Range plays once from its start offset at its speed, and its run ends there")
{
    VideoRig rig;

    /*  A MOVIE OF TWO SECONDS, as the show knows its length, played at double
        speed from half a second in (namespace draft 37.5, WL: no Range, the
        file once). */
    const std::map<std::string, double> lengths { { "clip.mov", 2.0 } };
    rig.runner.setMediaDurations (&lengths);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov"),
                                                osc::Value::string ("rate"), osc::Value::string ("2"),
                                                osc::Value::string ("startOffset"), osc::Value::string ("0.5") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
    rig.ticks (3);

    const auto* run = rig.runOf ("VD000060");
    REQUIRE (run != nullptr);
    const auto id = run->id;

    REQUIRE (rig.sink.shown.size() == 1);
    CHECK (rig.sink.shown.front().source == "movie");

    const auto& times = rig.sink.geometry[id][video::Property::time];
    REQUIRE_FALSE (times.empty());
    CHECK (times.front().value == doctest::Approx (0.5));

    rig.ticks (20);
    CHECK_FALSE (rig.runs.find (id)->isFinished());
    CHECK (times.back().value > 0.5);

    rig.ticks (40);
    CHECK (rig.runs.find (id)->isFinished());
    CHECK (times.back().value == doctest::Approx (2.0));
    REQUIRE (rig.sink.removed.size() == 1);
    CHECK (rig.sink.removed.front().first == id);

    for (std::size_t n = 1; n < times.size(); ++n)
        CHECK (times[n].value >= times[n - 1].value);

    /*  1.5 SECONDS OF THE FILE AT DOUBLE SPEED: ended near 0.75 s after it
        came up, not before and not long after. */
    const auto playedFor = static_cast<double> (rig.sink.removed.front().second - times.front().sample) / 48000.0;
    CHECK (playedFor == doctest::Approx (0.75).epsilon (0.05));
}

TEST_CASE ("video: a movie that holds its last frame stays up and keeps running at its end, until it is stopped (§151.7)")
{
    /*  The author, 2026-11-28: "Can we add a toggle for video cues to hold the
        last frame when getting to the end of the cue?" - and the cue keeps
        running, holding as a still does (his pick, BKR). */
    VideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 1.0 } };
    rig.runner.setMediaDurations (&lengths);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Logo"),
                                                osc::Value::string ("VD000070"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov"),
                                                osc::Value::string ("holdLast"), osc::Value::string ("true") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000070") });
    rig.ticks (3);

    const auto* run = rig.runOf ("VD000070");
    REQUIRE (run != nullptr);
    const auto id = run->id;

    //  Two seconds on, well past its one: still up, still running, on its last frame.
    rig.ticks (100);
    CHECK_FALSE (rig.runs.find (id)->isFinished());
    CHECK (rig.sink.removed.empty());

    const auto& times = rig.sink.geometry[id][video::Property::time];
    REQUIRE_FALSE (times.empty());
    CHECK (times.back().value == doctest::Approx (1.0));

    //  Nothing more is placed while it holds.
    const auto placed = times.size();
    rig.ticks (20);
    CHECK (rig.sink.geometry[id][video::Property::time].size() == placed);

    //  A stop takes it down, as it takes a still.
    rig.submitAndTick ("run.stop", { osc::Value::string (id) });
    rig.ticks (4);
    CHECK (rig.runs.find (id)->isFinished());
    REQUIRE (rig.sink.removed.size() == 1);

    //  And with the switch off, the picture goes with the last pass, as it always did.
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000070/holdLast", "false").ok);
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000070") });
    rig.ticks (100);
    CHECK (rig.runOf ("VD000070")->isFinished());
}

TEST_CASE ("video: a movie's Ranges play as a sound's - each for its passes, then the next, and the run ends after the last")
{
    VideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 2.0 } };
    rig.runner.setMediaDurations (&lengths);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov"),
                                                osc::Value::string ("rate"), osc::Value::string ("2") }).applied >= 1);

    /*  TWO RANGES: 0.2 to 1.2 twice, then 1.5 to 1.9 once - a playlist over
        the file, as a media cue's (WL). */
    const auto first = rig.document.createRange ("VD000060", 0.2, 1.2);
    REQUIRE (first.ok);
    REQUIRE (rig.document.setAttribute ("/godot/range/" + first.id + "/loops", "2").ok);
    REQUIRE (rig.document.createRange ("VD000060", 1.5, 1.9).ok);

    /*  A START OFFSET BESIDE THEM is refused, as a sound's is - at the door
        since namespace draft §81 (ATZ), so the show never holds one. */
    CHECK_FALSE (rig.document.setAttribute ("/godot/cue/VD000060/startOffset", "0.3").ok);
    CHECK (rig.document.validate().empty());
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/startOffset", "0").ok);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
    rig.ticks (3);

    const auto* run = rig.runOf ("VD000060");
    REQUIRE (run != nullptr);
    const auto id = run->id;
    const auto& times = rig.sink.geometry[id][video::Property::time];
    REQUIRE_FALSE (times.empty());
    CHECK (times.front().value == doctest::Approx (0.2));

    rig.ticks (100);
    CHECK (rig.runs.find (id)->isFinished());
    CHECK (times.back().value == doctest::Approx (1.9));

    /*  THE STEPS, each two points on one sample: back to the first range's in
        point once, then on to the second's. */
    std::vector<std::pair<double, double>> steps;

    for (std::size_t n = 1; n < times.size(); ++n)
    {
        CHECK (times[n].sample >= times[n - 1].sample);

        if (times[n].sample == times[n - 1].sample && times[n].value != doctest::Approx (times[n - 1].value))
            steps.push_back ({ times[n - 1].value, times[n].value });
    }

    REQUIRE (steps.size() == 2);
    CHECK (steps[0].first == doctest::Approx (1.2));
    CHECK (steps[0].second == doctest::Approx (0.2));
    CHECK (steps[1].first == doctest::Approx (1.2));
    CHECK (steps[1].second == doctest::Approx (1.5));

    /*  TWO SECONDS OF THE FILE PLAYED (1 + 1 + 0.4) AT DOUBLE SPEED: 1.2 s. */
    REQUIRE (rig.sink.removed.size() == 1);
    const auto playedFor = static_cast<double> (rig.sink.removed.front().second - times.front().sample) / 48000.0;
    CHECK (playedFor == doctest::Approx (1.2).epsilon (0.05));
}

TEST_CASE ("video: a cue's grade reaches the picture side, its curves baked")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/saturation"),
                                              osc::Value::float64 (50.0) }).applied >= 1);
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/hue"),
                                              osc::Value::float64 (30.0) }).applied >= 1);
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000002/curveRed", "0 0 1 0.5").ok);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (3);

    REQUIRE (rig.sink.shown.size() == 1);
    const auto& grade = rig.sink.shown.front().grade;
    CHECK (grade.saturation == doctest::Approx (50.0));
    CHECK (grade.hue == doctest::Approx (30.0));
    CHECK (grade.contrast == doctest::Approx (100.0));
    CHECK (grade.gamma == doctest::Approx (1.0));
    CHECK (grade.hasCurves);
    CHECK (grade.tables[0][255] == 128);
    CHECK (grade.tables[1][255] == 255);
}

TEST_CASE ("video: a fade moves a picture's grade - its contrast, saturation, gamma and hue - from where it is, the gamma in its logarithm (§155)")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/saturation"),
                                              osc::Value::float64 (50.0) }).applied >= 1);
    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (2),
                                                osc::Value::string ("fade"), osc::Value::string ("Warm"),
                                                osc::Value::string ("VD000050"),
                                                osc::Value::string ("target"), osc::Value::string ("VD000002"),
                                                osc::Value::string ("duration"), osc::Value::string ("1"),
                                                osc::Value::string ("video"),
                                                osc::Value::string ("contrast:150 gamma:4 hue:-30 saturation:0") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (60);

    const auto id = rig.runOf ("VD000002")->id;
    CHECK (rig.sink.geometry[id][video::Property::saturation].empty());

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000050") });
    rig.ticks (70);

    /*  EACH FROM THE CUE'S OWN NUMBER TO THE FADE'S, on its own points, and
        the fade's run ended where it arrived. */
    const auto& saturation = rig.sink.geometry[id][video::Property::saturation];
    REQUIRE (saturation.size() > 40);
    CHECK (saturation.front().value == doctest::Approx (50.0).epsilon (0.05));
    CHECK (saturation.back().value == doctest::Approx (0.0));
    CHECK (rig.sink.geometry[id][video::Property::contrast].back().value == doctest::Approx (150.0));
    CHECK (rig.sink.geometry[id][video::Property::hue].back().value == doctest::Approx (-30.0));

    /*  THE GAMMA IN ITS LOGARITHM: from one to four, half way is two - not
        the two and a half a straight line would give. */
    const auto& gamma = rig.sink.geometry[id][video::Property::gamma];
    REQUIRE (gamma.size() > 40);
    CHECK (gamma.back().value == doctest::Approx (4.0));
    const auto middle = std::find_if (gamma.begin(), gamma.end(), [] (const video::Point& p) { return p.value >= 2.0; });
    REQUIRE (middle != gamma.end());
    CHECK (std::distance (gamma.begin(), middle) == doctest::Approx (static_cast<double> (gamma.size()) / 2.0).epsilon (0.1));

    CHECK (rig.runOf ("VD000050")->isFinished());
    CHECK_FALSE (rig.runs.find (id)->isFinished());

    /*  AN EDIT AFTER THE FADE steps from where the fade left it, a horizon
        ahead, rather than restating the layer underneath it. */
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/contrast"),
                                              osc::Value::float64 (80.0) }).applied >= 1);
    rig.ticks (2);
    CHECK (rig.sink.geometry[id][video::Property::contrast].back().value == doctest::Approx (80.0));
}

TEST_CASE ("video: a fade moves a fill's colour, each channel from where it stands, and Doh! puts it back (§155)")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/source"),
                                              osc::Value::string ("fill") }).applied == 1);
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/paint"),
                                              osc::Value::string ("#FF0000") }).applied == 1);
    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (1),
                                                osc::Value::string ("fade"), osc::Value::string ("To blue"),
                                                osc::Value::string ("VD000050"),
                                                osc::Value::string ("target"), osc::Value::string ("VD000002"),
                                                osc::Value::string ("duration"), osc::Value::string ("1"),
                                                osc::Value::string ("video"),
                                                osc::Value::string ("paintBlue:255 paintGreen:0 paintRed:0") }).applied >= 1);

    REQUIRE (rig.submitAndTick ("list.focus", { osc::Value::string ("VD000001") }).applied >= 1);
    rig.submitAndTick ("go");
    rig.ticks (60);

    const auto id = rig.runOf ("VD000002")->id;
    REQUIRE (rig.sink.shown.size() == 1);
    CHECK (rig.sink.shown.front().paint == 0xFF0000u);
    CHECK (rig.sink.geometry[id][video::Property::paintRed].empty());

    rig.submitAndTick ("go");
    REQUIRE (rig.runOf ("VD000050") != nullptr);
    rig.ticks (70);

    //  Red down from 255, blue up from nought, green left at nought; the fade's run ended where it arrived.
    const auto& red = rig.sink.geometry[id][video::Property::paintRed];
    const auto& blue = rig.sink.geometry[id][video::Property::paintBlue];
    REQUIRE (red.size() > 40);
    CHECK (red.front().value == doctest::Approx (255.0).epsilon (0.05));
    CHECK (red.back().value == doctest::Approx (0.0));
    CHECK (blue.front().value < 15.0);
    CHECK (blue.back().value == doctest::Approx (255.0));
    CHECK (rig.runOf ("VD000050")->isFinished());

    //  Doh! takes it back to red over the panic fade; the fill stays up.
    rig.submitAndTick ("go.doh");
    rig.ticks (70);

    CHECK (red.back().value == doctest::Approx (255.0));
    CHECK (blue.back().value == doctest::Approx (0.0));
    CHECK_FALSE (rig.runs.find (id)->isFinished());

    //  An edit of the paint after the fade steps every channel from where it is.
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/paint"),
                                              osc::Value::string ("#00FF00") }).applied == 1);
    rig.ticks (2);
    CHECK (red.back().value == doctest::Approx (0.0));
    CHECK (rig.sink.geometry[id][video::Property::paintGreen].back().value == doctest::Approx (255.0));
}

TEST_CASE ("video: Doh! puts back a grade a GO's fade moved (§155, AWL)")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (1),
                                                osc::Value::string ("fade"), osc::Value::string ("Grey"),
                                                osc::Value::string ("VD000050"),
                                                osc::Value::string ("target"), osc::Value::string ("VD000002"),
                                                osc::Value::string ("duration"), osc::Value::string ("1"),
                                                osc::Value::string ("video"),
                                                osc::Value::string ("hue:90 saturation:0") }).applied >= 1);

    REQUIRE (rig.submitAndTick ("list.focus", { osc::Value::string ("VD000001") }).applied >= 1);
    rig.submitAndTick ("go");
    rig.ticks (80);

    const auto picture = rig.runOf ("VD000002")->id;

    rig.submitAndTick ("go");
    REQUIRE (rig.runOf ("VD000050") != nullptr);
    rig.ticks (70);

    const auto& saturation = rig.sink.geometry[picture][video::Property::saturation];
    const auto& hue = rig.sink.geometry[picture][video::Property::hue];
    REQUIRE (saturation.back().value == doctest::Approx (0.0));
    REQUIRE (hue.back().value == doctest::Approx (90.0));

    rig.submitAndTick ("go.doh");
    rig.ticks (70);

    CHECK (saturation.back().value == doctest::Approx (100.0));
    CHECK (hue.back().value == doctest::Approx (0.0));
    CHECK_FALSE (rig.runs.find (picture)->isFinished());
}

TEST_CASE ("video: a mask cue's outline, feather and inversion reach the picture side")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/source"),
                                              osc::Value::string ("mask") }).applied >= 1);
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000002/shape", "0.1 0.2 0.9 0.2 0.5 0.8").ok);
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/feather"),
                                              osc::Value::float64 (12.0) }).applied >= 1);
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/invert"),
                                              osc::Value::string ("true") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (3);

    REQUIRE (rig.sink.shown.size() == 1);
    const auto& spec = rig.sink.shown.front();
    CHECK (spec.source == "mask");
    REQUIRE (spec.shape.count == 3);
    CHECK (spec.shape.x[1] == doctest::Approx (0.9f));
    CHECK (spec.shape.y[2] == doctest::Approx (0.8f));
    CHECK (spec.shape.feather == doctest::Approx (12.0f));
    CHECK (spec.shape.invert);
}

TEST_CASE ("video: a cue's alpha switch and key reach the picture side, and a playing cue's key edited is restated at once (§61)")
{
    VideoRig rig;
    const auto set = [&rig] (const char* row, osc::Value value)
    {
        return rig.submitAndTick ("node.set", { osc::Value::string (std::string ("/godot/cue/VD000002/") + row),
                                                std::move (value) }).applied;
    };

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (3);

    //  At rest: its alpha read, no key, the key's own defaults.
    REQUIRE (rig.sink.shown.size() == 1);
    const auto shown = rig.sink.shown.front();
    CHECK (shown.useAlpha);
    CHECK (shown.key.mode == video::KeyMode::none);
    CHECK (shown.key.colour == 0x00FF00u);
    CHECK (shown.key.level == doctest::Approx (50.0));
    CHECK (shown.key.softness == doctest::Approx (100.0));
    CHECK (shown.key.spill == doctest::Approx (50.0));
    CHECK_FALSE (shown.key.invert);

    //  Keyed by a blue screen while it plays: restated, never shown again.
    REQUIRE (set ("key", osc::Value::string ("colour")) == 1);
    REQUIRE (set ("keyColour", osc::Value::string ("#0000FF")) == 1);
    REQUIRE (set ("keyLevel", osc::Value::float64 (40.0)) == 1);
    REQUIRE (set ("keySoftness", osc::Value::float64 (10.0)) == 1);
    REQUIRE (set ("keySpill", osc::Value::float64 (80.0)) == 1);
    REQUIRE (set ("keyInvert", osc::Value::string ("true")) == 1);
    REQUIRE (set ("useAlpha", osc::Value::string ("false")) == 1);
    rig.ticks (2);

    REQUIRE_FALSE (rig.sink.restated.empty());
    const auto last = rig.sink.restated.back();
    CHECK (last.key.mode == video::KeyMode::colour);
    CHECK (last.key.colour == 0x0000FFu);
    CHECK (last.key.level == doctest::Approx (40.0));
    CHECK (last.key.softness == doctest::Approx (10.0));
    CHECK (last.key.spill == doctest::Approx (80.0));
    CHECK (last.key.invert);
    CHECK_FALSE (last.useAlpha);
    CHECK (rig.sink.shown.size() == 1);

    //  A key that is no key is refused at the door.
    CHECK (set ("key", osc::Value::string ("chroma")) == 0);
}

TEST_CASE ("video: a capture reads its alpha only when its input says it sends one, and its own switch has the last word (§61, AKF)")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("videoInput.create", { osc::Value::string ("Camera"), osc::Value::string ("ndi"),
                                                       osc::Value::string (""), osc::Value::string ("MC000050") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/source"),
                                              osc::Value::string ("capture") }).applied == 1);
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/videoInput"),
                                              osc::Value::string ("MC000050") }).applied == 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (3);

    //  Its own switch on, its input saying nothing: drawn solid, as captures always were.
    REQUIRE (rig.sink.shown.size() == 1);
    CHECK (rig.sink.shown.front().source == "capture");
    CHECK_FALSE (rig.sink.shown.front().useAlpha);

    //  The input says it sends alpha: read, at once.
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/videoInput/MC000050/alpha"),
                                              osc::Value::string ("true") }).applied == 1);
    rig.ticks (2);
    REQUIRE_FALSE (rig.sink.restated.empty());
    CHECK (rig.sink.restated.back().useAlpha);

    //  And the cue's own switch off wins.
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/useAlpha"),
                                              osc::Value::string ("false") }).applied == 1);
    rig.ticks (2);
    CHECK_FALSE (rig.sink.restated.back().useAlpha);
}

TEST_CASE ("video: a text cue's words and style reach the picture side, and words edited while it plays are restated (§61)")
{
    VideoRig rig;
    const auto set = [&rig] (const char* row, osc::Value value)
    {
        return rig.submitAndTick ("node.set", { osc::Value::string (std::string ("/godot/cue/VD000002/") + row),
                                                std::move (value) }).applied;
    };

    REQUIRE (set ("source", osc::Value::string ("text")) == 1);
    REQUIRE (set ("words", osc::Value::string ("Act One\nThe forest")) == 1);
    REQUIRE (set ("font", osc::Value::string ("Georgia")) == 1);
    REQUIRE (set ("fontSize", osc::Value::float64 (12.0)) == 1);
    REQUIRE (set ("bold", osc::Value::string ("true")) == 1);
    REQUIRE (set ("align", osc::Value::string ("left")) == 1);
    REQUIRE (set ("alignV", osc::Value::string ("bottom")) == 1);
    REQUIRE (set ("lineSpacing", osc::Value::float64 (120.0)) == 1);
    REQUIRE (set ("wrap", osc::Value::float64 (60.0)) == 1);
    REQUIRE (set ("outlineColour", osc::Value::string ("#102030")) == 1);
    REQUIRE (set ("outline", osc::Value::float64 (4.0)) == 1);
    REQUIRE (set ("outlineBlur", osc::Value::float64 (10.0)) == 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (3);

    REQUIRE (rig.sink.shown.size() == 1);
    const auto shown = rig.sink.shown.front();
    CHECK (shown.source == "text");
    CHECK (shown.text.words == "Act One\nThe forest");
    CHECK (shown.text.font == "Georgia");
    CHECK (shown.text.fontSize == doctest::Approx (12.0));
    CHECK (shown.text.bold);
    CHECK_FALSE (shown.text.italic);
    CHECK (shown.text.align == video::TextAlign::left);
    CHECK (shown.text.alignV == video::TextAlignV::bottom);
    CHECK (shown.text.lineSpacing == doctest::Approx (120.0));
    CHECK (shown.text.wrap == doctest::Approx (60.0));
    CHECK (shown.text.outlineColour == 0x102030u);
    CHECK (shown.text.outline == doctest::Approx (4.0));
    CHECK (shown.text.outlineBlur == doctest::Approx (10.0));
    CHECK (shown.paint == 0x2040A0u);         // the fixture's paint: the letters' colour

    //  The words changed while it plays: restated, never shown again.
    REQUIRE (set ("words", osc::Value::string ("Act Two")) == 1);
    rig.ticks (2);
    REQUIRE_FALSE (rig.sink.restated.empty());
    CHECK (rig.sink.restated.back().text.words == "Act Two");
    CHECK (rig.sink.shown.size() == 1);

    //  An alignment that is none is refused at the door.
    CHECK (set ("align", osc::Value::string ("justified")) == 0);
}

TEST_CASE ("video: a text cue's blanks filled from the fields - at GO, while it plays, from a number, under the lock - never the show's, and a replay fills the same (§61, AKM)")
{
    VideoRig rig;

    const auto field = [&rig] (const char* name, osc::Value value)
    {
        return rig.submitAndTick ("node.set", { osc::Value::string (std::string ("/godot/text/") + name), std::move (value) });
    };

    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/source"),
                                              osc::Value::string ("text") }).applied == 1);
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/words"),
                                              osc::Value::string ("Score: {home} - {away}") }).applied == 1);

    //  A value set before GO is there when it comes up; a blank nobody filled shows nothing.
    REQUIRE (field ("home", osc::Value::int32 (3)).applied == 1);
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (3);

    REQUIRE (rig.sink.shown.size() == 1);
    CHECK (rig.sink.shown.front().text.words == "Score: 3 - ");

    //  While it plays: drawn again at once, a number written without the locale; never the show's.
    const auto revision = rig.document.showRevision();
    REQUIRE (field ("away", osc::Value::float64 (2.5)).applied == 1);
    rig.ticks (2);

    REQUIRE_FALSE (rig.sink.restated.empty());
    CHECK (rig.sink.restated.back().text.words == "Score: 3 - 2.5");
    CHECK (rig.document.showRevision() == revision);
    CHECK (rig.sink.shown.size() == 1);

    //  Under the lock: the words refused, a field taken and shown.
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/document/locked"),
                                              osc::Value::string ("true") }).applied == 1);
    CHECK (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/words"),
                                            osc::Value::string ("Other") }).applied == 0);
    REQUIRE (field ("home", osc::Value::string ("4")).applied == 1);
    rig.ticks (2);
    CHECK (rig.sink.restated.back().text.words == "Score: 4 - 2.5");

    //  A name that does not read is refused, and said.
    CHECK (field ("two words", osc::Value::string ("x")).applied == 0);
    CHECK (rig.engine.lastError().find ("bad-address") != std::string::npos);

    //  Esc takes the cue down and leaves the fields.
    rig.submitAndTick ("run.stopAll");
    rig.ticks (80);
    CHECK (rig.fields.valueOf ("home") == "4");
    CHECK (rig.fields.valueOf ("away") == "2.5");

    //  A REPLAY OF THE LOG fills the same blanks, through the same door.
    const auto original = LogFile::parse (rig.engine.log().contents());
    REQUIRE (original.errors.empty());

    VideoRig fresh;
    const auto result = replay (fresh.engine, original);

    for (const auto& mismatch : result.mismatches)
        MESSAGE (mismatch);

    CHECK (result.ok);
    CHECK (fresh.fields.all() == rig.fields.all());
}

TEST_CASE ("video: a blur cue's radius reaches the picture side, an edit restates it, and a fade moves it (§61, AKN)")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/source"),
                                              osc::Value::string ("blur") }).applied == 1);
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/blur"),
                                              osc::Value::float64 (35.0) }).applied == 1);
    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (2),
                                                osc::Value::string ("fade"), osc::Value::string ("Sharpen"),
                                                osc::Value::string ("VD000050"),
                                                osc::Value::string ("target"), osc::Value::string ("VD000002"),
                                                osc::Value::string ("duration"), osc::Value::string ("1"),
                                                osc::Value::string ("video"),
                                                osc::Value::string ("blur:5") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (60);

    REQUIRE (rig.sink.shown.size() == 1);
    CHECK (rig.sink.shown.front().source == "blur");
    CHECK (rig.sink.shown.front().blur == doctest::Approx (35.0));
    const auto id = rig.runOf ("VD000002")->id;

    //  Never moved: an edit is the layer's own number, restated.
    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/blur"),
                                              osc::Value::float64 (50.0) }).applied == 1);
    rig.ticks (2);
    REQUIRE_FALSE (rig.sink.restated.empty());
    CHECK (rig.sink.restated.back().blur == doctest::Approx (50.0));
    CHECK (rig.sink.geometry[id][video::Property::blur].empty());

    //  A fade: from fifty to five, on the blur's own points.
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000050") });
    rig.ticks (70);

    const auto& points = rig.sink.geometry[id][video::Property::blur];
    REQUIRE (points.size() >= 2);
    CHECK (points.front().value <= 50.0 + 1.0e-9);      // from where it was, a tick in
    CHECK (points.front().value > 45.0);
    CHECK (points.back().value == doctest::Approx (5.0));

    //  A radius past its range is refused at the door.
    CHECK (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/blur"),
                                            osc::Value::float64 (900.0) }).applied == 0);
}

TEST_CASE ("video: wfg validate says a text cue with no words shows nothing, and words past a slide's worth are cut (§61)")
{
    Rig rig;

    REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (2), text ("video"),
                                          text ("Title"), text ("VD000031"), text ("canvas"), text ("VD000011"),
                                          text ("source"), text ("text") }));

    auto problems = rig.problemsAbout ("Video[VD000031]");
    REQUIRE (problems.size() == 1);
    CHECK (problems.front().find ("no words") != std::string::npos);

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000031/words"), text ("Hello") }));
    CHECK (rig.problemsAbout ("Video[VD000031]").empty());

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000031/words"), text (std::string (5000, 'w')) }));
    problems = rig.problemsAbout ("Video[VD000031]");
    REQUIRE (problems.size() == 1);
    CHECK (problems.front().find ("4096") != std::string::npos);

    //  A blur cue through an insert: nothing of its own to send, and said (61, AKN).
    REQUIRE (rig.applied ("videoInsert.create", { text ("Look"), text ("spout"), text (""), text ("TD out"), text ("MC000060") }));
    REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (3), text ("video"),
                                          text ("Soft"), text ("VD000032"), text ("canvas"), text ("VD000011"),
                                          text ("source"), text ("blur"), text ("videoInsert"), text ("MC000060") }));
    const auto softened = rig.problemsAbout ("Video[VD000032]");
    REQUIRE (softened.size() == 1);
    CHECK (softened.front().find ("no picture of its own") != std::string::npos);

    //  A { that begins no field: shown as written, and said (61, AKM).
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000031/words"), text ("Hello {not a name}") }));
    problems = rig.problemsAbout ("Video[VD000031]");
    REQUIRE (problems.size() == 1);
    CHECK (problems.front().find ("begins no field") != std::string::npos);
}

//==============================================================================
/*  A MOVIE CONVERTED TO HAP (namespace draft 37.5 WF-WJ, 37.6 F.3). */
TEST_CASE ("video: the part of a movie the cues use, and the edit a finished conversion makes")
{
    Rig rig;
    video::registerConversionCommands (rig.engine.commands(), rig.document, nullptr);

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/source"), text ("movie") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/file"), text ("show/clip.mp4") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/startOffset"), text ("40") }));

    REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (1), text ("video"),
                                          text ("Later"), text ("VD000032") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000032/source"), text ("movie") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000032/file"), text ("show/clip.mp4") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000032/startOffset"), text ("25.5") }));

    /*  FROM THE EARLIEST START, TEN SECONDS EARLIER (WI). */
    CHECK (video::usedSpanOf (rig.document, "show/clip.mp4").start == doctest::Approx (15.5));
    CHECK (video::usedSpanOf (rig.document, "show/clip.mp4").end < 0.0);
    CHECK (video::usedSpanOf (rig.document, "elsewhere.mp4").start == doctest::Approx (0.0));

    /*  WITH RANGES (WL), from the earliest in point to the furthest out
        point, ten seconds either side - and to the file's end while any cue
        naming it has none. */
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/startOffset"), text ("0") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000032/startOffset"), text ("0") }));
    REQUIRE (rig.document.createRange ("VD000002", 30.0, 45.0, "VD000071").ok);
    REQUIRE (rig.document.createRange ("VD000002", 70.0, 80.0, "VD000072").ok);
    CHECK (video::usedSpanOf (rig.document, "show/clip.mp4").end < 0.0);

    REQUIRE (rig.document.createRange ("VD000032", 22.0, 50.0, "VD000073").ok);
    CHECK (video::usedSpanOf (rig.document, "show/clip.mp4").start == doctest::Approx (12.0));
    CHECK (video::usedSpanOf (rig.document, "show/clip.mp4").end == doctest::Approx (90.0));

    /*  A FINISHED CONVERSION MOVES THEM BACK BY THE CUT, in and out. */
    REQUIRE (rig.applied ("media.converted", { text ("show/clip.mp4"), text ("show/clip (Hap).mov"),
                                               osc::Value::float64 (12.0), text ("") }));
    CHECK (rig.at ("/godot/range/VD000071/in") == "18");
    CHECK (rig.at ("/godot/range/VD000071/out") == "33");
    CHECK (rig.at ("/godot/range/VD000073/in") == "10");
    CHECK (rig.at ("/godot/range/VD000073/out") == "38");
    REQUIRE (rig.applied ("undo"));
    CHECK (rig.at ("/godot/range/VD000073/in") == "22");

    for (const auto* range : { "VD000071", "VD000072", "VD000073" })
        REQUIRE (rig.document.remove (range).ok);

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/startOffset"), text ("40") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000032/startOffset"), text ("25.5") }));

    /*  NOTHING CONVERTS HERE: asked, it is taken and does nothing. A scope
        or a format it does not know is refused. */
    CHECK (rig.applied ("media.convert", { text ("show/clip.mp4"), text ("used"), text ("hap"), osc::Value::boolean (true) }));
    CHECK (rig.applied ("media.convert", { text ("show/clip.mp4"), text ("whole"), text ("hapfast") }));
    CHECK_FALSE (rig.applied ("media.convert", { text ("show/clip.mp4"), text ("some"), text ("hap") }));
    CHECK_FALSE (rig.applied ("media.convert", { text ("show/clip.mp4"), text ("whole"), text ("h264") }));

    /*  DONE: every cue naming the movie names the HAP file, its start moved
        back by what was cut - one edit, which one undo takes back (WH). */
    REQUIRE (rig.applied ("media.converted", { text ("show/clip.mp4"), text ("show/clip (Hap).mov"),
                                               osc::Value::float64 (15.5), text ("") }));

    CHECK (rig.at ("/godot/cue/VD000002/file") == "show/clip (Hap).mov");
    CHECK (rig.at ("/godot/cue/VD000002/startOffset") == "24.5");
    CHECK (rig.at ("/godot/cue/VD000032/file") == "show/clip (Hap).mov");
    CHECK (rig.at ("/godot/cue/VD000032/startOffset") == "10");

    REQUIRE (rig.applied ("undo"));
    CHECK (rig.at ("/godot/cue/VD000002/file") == "show/clip.mp4");
    CHECK (rig.at ("/godot/cue/VD000002/startOffset") == "40");
    CHECK (rig.at ("/godot/cue/VD000032/file") == "show/clip.mp4");
    CHECK (rig.at ("/godot/cue/VD000032/startOffset") == "25.5");

    /*  AND ONE THAT BY THEN PLAYS PAST WHAT WAS KEPT STAYS ON THE ORIGINAL (audit
        2026-12-27, gpu-8): fifty seconds kept from 20. The first plays 30 to 60 and
        moves; the second, once 60 to 65, has been moved to end at 300. */
    REQUIRE (rig.document.createRange ("VD000002", 30.0, 60.0, "VD000074").ok);
    REQUIRE (rig.document.createRange ("VD000032", 60.0, 300.0, "VD000075").ok);
    REQUIRE (rig.applied ("media.converted", { text ("show/clip.mp4"), text ("show/clip (Hap).mov"), osc::Value::float64 (20.0),
                                               text (""), osc::Value::int32 (1), text (""), osc::Value::float64 (50.0) }));
    CHECK (rig.at ("/godot/cue/VD000002/file") == "show/clip (Hap).mov");
    CHECK (rig.at ("/godot/range/VD000074/out") == "40");
    CHECK (rig.at ("/godot/cue/VD000032/file") == "show/clip.mp4");
    CHECK (rig.at ("/godot/range/VD000075/out") == "300");
    REQUIRE (rig.applied ("undo"));

    //  With no range it plays to the end of the file, and nothing cut from its front saves it.
    REQUIRE (rig.document.remove ("VD000075").ok);
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000032/startOffset"), text ("25.5") }));
    REQUIRE (rig.applied ("media.converted", { text ("show/clip.mp4"), text ("show/clip (Hap).mov"), osc::Value::float64 (20.0),
                                               text (""), osc::Value::int32 (1), text (""), osc::Value::float64 (50.0) }));
    CHECK (rig.at ("/godot/cue/VD000032/file") == "show/clip.mp4");
    REQUIRE (rig.applied ("undo"));
    REQUIRE (rig.applied ("media.converted", { text ("show/clip.mp4"), text ("show/clip (Hap).mov"), osc::Value::float64 (20.0),
                                               text (""), osc::Value::int32 (1), text (""), osc::Value::float64 (-1.0) }));
    CHECK (rig.at ("/godot/cue/VD000032/file") == "show/clip (Hap).mov");
    REQUIRE (rig.applied ("undo"));

    CHECK_FALSE (rig.applied ("media.converted", { text ("show/clip.mp4"), text (""), osc::Value::float64 (0.0) }));
    CHECK_FALSE (rig.applied ("media.converted", { text ("show/clip.mp4"), text ("x.mov"), osc::Value::float64 (-1.0) }));
}

/*  AND FOR REAL, where FFmpeg is found: a movie with sound made by FFmpeg,
    converted from a second in with its sound - a HAP movie Go.dot reads,
    as many frames as the span holds, and a WAV as long - then the same
    through the converter's thread, and once cancelled. */
TEST_CASE ("video: a movie turned a quarter by its display matrix is converted to HAP the shape it is shown (audit 2026-12-02, A11)")
{
    /*  FFmpeg turns the frames it decodes, so a converter that opened its HAP
        writer at the stored 320 x 180 packed 180-wide frames as 320-wide ones:
        diagonal garbage. Made here as a plain clip, then copied with a display
        matrix of a quarter turn. */
    const auto tools = video::ffmpeg::find();

    if (! tools.found())
        return;

    const auto folder = juce::File::createTempFile ("convert-turned");
    REQUIRE (folder.createDirectory());
    const auto plain = folder.getChildFile ("plain.mp4");
    const auto turned = folder.getChildFile ("turned.mp4");

    video::PipedChild maker;
    REQUIRE (maker.start ({ tools.ffmpeg, "-nostdin", "-v", "error", "-y",
                            "-f", "lavfi", "-i", "testsrc2=size=320x180:rate=25:duration=1",
                            "-c:v", "mpeg4", "-q:v", "3", plain.getFullPathName().toStdString() }));
    maker.readAll();
    REQUIRE (maker.wait (60000) == 0);

    video::PipedChild turner;
    REQUIRE (turner.start ({ tools.ffmpeg, "-nostdin", "-v", "error", "-y",
                             "-display_rotation", "90", "-i", plain.getFullPathName().toStdString(),
                             "-c", "copy", turned.getFullPathName().toStdString() }));
    turner.readAll();

    const auto probed = turner.wait (60000) == 0 ? video::ffmpeg::probe (tools, turned.getFullPathName().toStdString())
                                                 : video::ffmpeg::Probe {};

    if (! probed.ok || probed.width != 180)
    {
        MESSAGE ("this FFmpeg wrote no display matrix; nothing to convert turned");
        folder.deleteRecursively();
        return;
    }

    CHECK (probed.height == 320);

    video::ConversionRequest request;
    request.id = "turned";
    request.sourceName = "turned.mp4";
    request.source = turned.getFullPathName().toStdString();
    request.targetName = "turned (Hap).mov";
    request.target = folder.getChildFile ("turned (Hap).mov").getFullPathName().toStdString();

    std::string why;
    REQUIRE_MESSAGE (video::convertMovie (request, why, [] (double) {}), why);

    video::movie::MovieFile movie;
    REQUIRE (movie.open (request.target, why));
    CHECK (movie.info().width == 180);
    CHECK (movie.info().height == 320);
    CHECK (std::abs (static_cast<int> (movie.info().frames.size()) - 25) <= 1);

    folder.deleteRecursively();
}

TEST_CASE ("video: a movie of pixels that are not square is converted to HAP as wide as it is shown, every frame of it (proofread 2026-12-02)")
{
    /*  THE CASE THE SCALE IS FOR. A turned movie comes down the pipe already
        the shape the probe says, so the case above passes with no scale at
        all. An anamorphic one does not: FFmpeg hands over the stored 320 x
        180, and only the converter's scale makes each frame the 456 x 180
        the HAP writer was opened at. Without it the bytes of twenty-five
        frames fill seventeen and a half, and none is a picture. */
    const auto tools = video::ffmpeg::find();

    if (! tools.found())
        return;

    const auto folder = juce::File::createTempFile ("convert-anamorphic");
    REQUIRE (folder.createDirectory());
    const auto squeezed = folder.getChildFile ("squeezed.mp4");

    video::PipedChild maker;
    REQUIRE (maker.start ({ tools.ffmpeg, "-nostdin", "-v", "error", "-y",
                            "-f", "lavfi", "-i", "testsrc2=size=320x180:rate=25:duration=1",
                            "-vf", "setsar=64/45", "-c:v", "mpeg4", "-q:v", "3", squeezed.getFullPathName().toStdString() }));
    maker.readAll();
    REQUIRE (maker.wait (60000) == 0);

    const auto probed = video::ffmpeg::probe (tools, squeezed.getFullPathName().toStdString());
    REQUIRE (probed.ok);

    if (probed.width != 456)
    {
        MESSAGE ("this FFmpeg wrote no sample aspect ratio (" << probed.width << " wide); nothing to convert stretched");
        folder.deleteRecursively();
        return;
    }

    CHECK (probed.height == 180);

    video::ConversionRequest request;
    request.id = "squeezed";
    request.sourceName = "squeezed.mp4";
    request.source = squeezed.getFullPathName().toStdString();
    request.targetName = "squeezed (Hap).mov";
    request.target = folder.getChildFile ("squeezed (Hap).mov").getFullPathName().toStdString();

    std::string why;
    REQUIRE_MESSAGE (video::convertMovie (request, why, [] (double) {}), why);

    video::movie::MovieFile movie;
    REQUIRE (movie.open (request.target, why));
    CHECK (movie.info().width == 456);
    CHECK (movie.info().height == 180);
    CHECK (std::abs (static_cast<int> (movie.info().frames.size()) - 25) <= 1);

    folder.deleteRecursively();
}

TEST_CASE ("video: a movie converted to HAP by FFmpeg and Go.dot, with its sound")
{
    const auto tools = video::ffmpeg::find();

    if (! tools.found())
        return;

    const auto folder = juce::File::createTempFile ("convert");
    REQUIRE (folder.createDirectory());
    const auto source = folder.getChildFile ("source.mp4");

    video::PipedChild maker;
    REQUIRE (maker.start ({ tools.ffmpeg, "-nostdin", "-v", "error", "-y",
                            "-f", "lavfi", "-i", "testsrc2=size=320x180:rate=25:duration=3",
                            "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=3",
                            "-c:v", "mpeg4", "-q:v", "3", "-c:a", "aac", "-shortest",
                            source.getFullPathName().toStdString() }));
    maker.readAll();
    REQUIRE (maker.wait (60000) == 0);

    video::ConversionRequest request;
    request.id = "one";
    request.sourceName = "source.mp4";
    request.source = source.getFullPathName().toStdString();
    request.targetName = "source (Hap).mov";
    request.target = folder.getChildFile ("source (Hap).mov").getFullPathName().toStdString();
    request.start = 1.0;
    request.soundName = "source (sound).wav";
    request.sound = folder.getChildFile ("source (sound).wav").getFullPathName().toStdString();

    std::string why;
    auto last = 0.0;
    REQUIRE_MESSAGE (video::convertMovie (request, why, [&last] (double done) { last = done; }), why);
    CHECK (last == doctest::Approx (1.0));
    CHECK_FALSE (folder.getChildFile ("source (Hap).mov.part").exists());

    video::movie::MovieFile movie;
    REQUIRE (movie.open (request.target, why));
    CHECK (movie.info().codec == "Hap1");
    CHECK (movie.info().width == 320);
    CHECK (movie.info().height == 180);
    CHECK (std::abs (static_cast<int> (movie.info().frames.size()) - 50) <= 1);
    CHECK (movie.info().frameRate() == doctest::Approx (25.0));

    std::vector<std::uint8_t> bytes, blocks;
    REQUIRE (movie.readFrame (10, bytes));
    auto format = video::hap::Texture::none;
    CHECK (video::hap::unpack (bytes.data(), bytes.size(), format, blocks));

    const auto sound = video::ffmpeg::probe (tools, request.sound);
    CHECK_FALSE (sound.ok);     // no picture in it: a sound alone
    //  Two seconds - from one to three - of one channel of 24-bit at 48 kHz, and a header.
    const auto soundBytes = juce::File (request.sound).getSize();
    CHECK (soundBytes > 48000 * 3 * 19 / 10);
    CHECK (soundBytes < 48000 * 3 * 21 / 10 + 1024);

    /*  THROUGH THE CONVERTER'S THREAD: told when it is done, its status kept. */
    std::mutex held;
    std::condition_variable told;
    std::vector<video::ConversionStatus> finished;

    {
        video::Converter converter ([&] (const video::ConversionRequest&, const video::ConversionStatus& status)
                                    {
                                        const std::lock_guard<std::mutex> guard (held);
                                        finished.push_back (status);
                                        told.notify_all();
                                    });

        CHECK (converter.ffmpegPath() == tools.ffmpeg);

        auto again = request;
        again.id = "two";
        again.start = 0.0;
        again.quality = true;
        again.soundName.clear();
        again.sound.clear();
        again.target = folder.getChildFile ("source (Hap Q).mov").getFullPathName().toStdString();
        converter.enqueue (again);

        std::unique_lock<std::mutex> guard (held);
        REQUIRE (told.wait_for (guard, std::chrono::seconds (120), [&finished] { return ! finished.empty(); }));
        CHECK (finished.front().state == "done");

        const auto statuses = converter.statuses();
        REQUIRE (statuses.size() == 1);
        CHECK (statuses.front().progress == doctest::Approx (1.0));
    }

    video::movie::MovieFile quality;
    REQUIRE (quality.open (folder.getChildFile ("source (Hap Q).mov").getFullPathName().toStdString(), why));
    CHECK (quality.info().codec == "HapY");
    CHECK (std::abs (static_cast<int> (quality.info().frames.size()) - 75) <= 1);

    /*  FAST (namespace draft §165): Hap all the same, every frame of it,
        close to the careful one's - the same picture, found more quickly. */
    {
        auto fast = request;
        fast.id = "fast";
        fast.fast = true;
        fast.soundName.clear();
        fast.sound.clear();
        fast.targetName = "source (Hap) 2.mov";
        fast.target = folder.getChildFile ("source (Hap) 2.mov").getFullPathName().toStdString();
        REQUIRE_MESSAGE (video::convertMovie (fast, why), why);

        video::movie::MovieFile quick;
        REQUIRE (quick.open (fast.target, why));
        CHECK (quick.info().codec == "Hap1");
        CHECK (quick.info().frames.size() == movie.info().frames.size());

        std::vector<std::uint8_t> carefulBytes, fastBytes, carefulBlocks, fastBlocks;
        REQUIRE (movie.readFrame (10, carefulBytes));
        REQUIRE (quick.readFrame (10, fastBytes));
        auto carefulFormat = video::hap::Texture::none, fastFormat = video::hap::Texture::none;
        REQUIRE (video::hap::unpack (carefulBytes.data(), carefulBytes.size(), carefulFormat, carefulBlocks));
        REQUIRE (video::hap::unpack (fastBytes.data(), fastBytes.size(), fastFormat, fastBlocks));
        REQUIRE (carefulBlocks.size() == fastBlocks.size());
        CHECK (fastBlocks != carefulBlocks);

        //  Each texel of the two within a few steps of each other, on the mean.
        double apart = 0.0;
        const auto blockCount = carefulBlocks.size() / 8;

        for (std::size_t b = 0; b < blockCount; ++b)
        {
            double one[16][4], other[16][4];
            video::hap::detail::decodeBlock (video::hap::Texture::dxt1, carefulBlocks.data() + b * 8, one);
            video::hap::detail::decodeBlock (video::hap::Texture::dxt1, fastBlocks.data() + b * 8, other);

            for (int p = 0; p < 16; ++p)
                for (int c = 0; c < 3; ++c)
                    apart += std::abs (one[p][c] - other[p][c]);
        }

        const auto meanApart = apart / static_cast<double> (blockCount * 48);
        MESSAGE ("fast against careful, frame 10: " << meanApart << " of 255 apart on the mean");
        CHECK (meanApart < 4.0);
    }

    /*  STOPPED PART WAY, with frames still being read and one still being
        written: it says so, ends, and leaves nothing under either name. */
    {
        auto stopping = request;
        stopping.id = "stopped";
        stopping.start = 0.0;
        stopping.soundName.clear();
        stopping.sound.clear();
        stopping.target = folder.getChildFile ("stopped.mov").getFullPathName().toStdString();

        std::atomic<bool> stop { false };
        REQUIRE_FALSE (video::convertMovie (stopping, why, [&stop] (double done) { if (done > 0.2) stop = true; }, &stop));
        CHECK (why == "cancelled");
        CHECK_FALSE (folder.getChildFile ("stopped.mov").exists());
        CHECK_FALSE (folder.getChildFile ("stopped.mov.part").exists());
    }

    /*  THE SOUND ALONE, of a movie left as it is: a WAV of the whole file, its
        channels told. */
    video::ConversionRequest soundOnly;
    soundOnly.id = "three";
    soundOnly.sourceName = "source.mp4";
    soundOnly.source = request.source;
    soundOnly.soundName = "alone.wav";
    soundOnly.sound = folder.getChildFile ("alone.wav").getFullPathName().toStdString();
    REQUIRE_MESSAGE (video::convertMovie (soundOnly, why), why);
    CHECK (soundOnly.soundChannels == 1);
    CHECK (juce::File (soundOnly.sound).getSize() > 48000 * 3 * 29 / 10);
    CHECK_FALSE (folder.getChildFile ("alone.wav.part").exists());

    /*  A SOURCE THAT IS NOT A MOVIE fails, said, and leaves nothing behind. */
    auto broken = request;
    broken.source = folder.getChildFile ("source (sound).wav").getFullPathName().toStdString();
    broken.target = folder.getChildFile ("broken.mov").getFullPathName().toStdString();
    broken.sound.clear();
    CHECK_FALSE (video::convertMovie (broken, why));
    CHECK_FALSE (why.empty());
    CHECK_FALSE (folder.getChildFile ("broken.mov").exists());
    CHECK_FALSE (folder.getChildFile ("broken.mov.part").exists());

    folder.deleteRecursively();
}

//==============================================================================
/*  A SOUND LOCKED TO ITS MOVIE (namespace draft 37.5, WJ and WL): the movie
    leads - its start offset, speed and Ranges are copied onto the sound in
    the same edit, refused on the sound, undone together; detached, the sound
    is its own again; the movie deleted, the sound stays. */
TEST_CASE ("video: several sounds locked to a movie at once are one step, and Undo gives each its own slices back (audit 2026-12-26, B19)")
{
    Rig rig;

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/source"), text ("movie") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/file"), text ("clip.mov") }));
    REQUIRE (rig.applied ("range.create", { text ("VD000002"), osc::Value::float64 (5.0), osc::Value::float64 (9.0), text ("VD000081") }));

    for (const auto* id : { "VD000040", "VD000041" })
        REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (1), text ("media"), text ("Sound"), text (id) }));

    REQUIRE (rig.applied ("range.create", { text ("VD000041"), osc::Value::float64 (1.0), osc::Value::float64 (2.0), text ("VD000091") }));
    REQUIRE (rig.applied ("range.create", { text ("VD000041"), osc::Value::float64 (3.0), osc::Value::float64 (4.0), text ("VD000092") }));

    const auto slices = [&rig] (const std::string& cue)
    {
        std::string out;

        for (const auto& child : rig.document.findById (cue))
            if (child.hasType ("Range"))
                out += child["id"].toString().toStdString() + ":" + osc::formatDouble (static_cast<double> (child["in"])) + "-"
                     + osc::formatDouble (static_cast<double> (child["out"])) + " ";

        return out;
    };

    const auto had = slices ("VD000041");
    REQUIRE (slices ("VD000040").empty());

    REQUIRE (rig.applied ("node.setMany", { text ("/godot/cue/VD000040/lockedTo"), text ("VD000002"),
                                            text ("/godot/cue/VD000041/lockedTo"), text ("VD000002") }));
    CHECK (slices ("VD000040").find (":5-9") != std::string::npos);
    CHECK (slices ("VD000041").find (":5-9") != std::string::npos);
    CHECK (rig.document.validate().empty());

    REQUIRE (rig.applied ("undo", { text ("document") }));
    CHECK (rig.at ("/godot/cue/VD000040/lockedTo") == "");
    CHECK (slices ("VD000040") == "");
    CHECK (slices ("VD000041") == had);

    REQUIRE (rig.applied ("redo", { text ("document") }));
    CHECK (slices ("VD000041").find (":5-9") != std::string::npos);
    CHECK (rig.document.validate().empty());

    /*  A set refused half-way leaves the slices as they were too. */
    REQUIRE (rig.applied ("undo", { text ("document") }));
    CHECK (rig.apply ("node.setMany", { text ("/godot/cue/VD000041/lockedTo"), text ("VD000002"),
                                        text ("/godot/cue/VD000040/rate"), text ("nonsense") }).applied == 0);
    CHECK (slices ("VD000041") == had);
    CHECK (rig.at ("/godot/cue/VD000041/lockedTo") == "");
}

TEST_CASE ("video: a sound locked to its movie takes its start, speed and Ranges, in the same edit")
{
    Rig rig;

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/source"), text ("movie") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/file"), text ("clip.mov") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/startOffset"), text ("2.5") }));

    REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (1), text ("media"),
                                          text ("Clip sound"), text ("VD000040") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/file"), text ("clip (sound).wav") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/rate"), text ("0.5") }));

    /*  LOCKED: the movie's start offset and speed at once. */
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/lockedTo"), text ("VD000002") }));
    CHECK (rig.at ("/godot/cue/VD000040/startOffset") == "2.5");
    CHECK (rig.at ("/godot/cue/VD000040/rate") == "1");

    /*  THE MOVIE MOVED, the sound with it; the sound's own refused. */
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/rate"), text ("1.25") }));
    CHECK (rig.at ("/godot/cue/VD000040/rate") == "1.25");

    const auto refused = rig.apply ("node.set", { text ("/godot/cue/VD000040/startOffset"), text ("9") });
    CHECK (refused.applied == 0);
    CHECK (rig.at ("/godot/cue/VD000040/startOffset") == "2.5");

    /*  ITS LEVEL AND EVERYTHING ELSE ARE ITS OWN. */
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/level"), text ("-6") }));
    CHECK (rig.at ("/godot/cue/VD000040/level") == "-6");

    /*  RANGES: made, cut, moved and removed on the movie, and the sound's
        follow - under identifiers of their own. */
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/startOffset"), text ("0") }));
    REQUIRE (rig.applied ("range.create", { text ("VD000002"), osc::Value::float64 (1.0), osc::Value::float64 (5.0),
                                            text ("VD000081") }));
    REQUIRE (rig.applied ("range.create", { text ("VD000002"), osc::Value::float64 (8.0), osc::Value::float64 (9.0),
                                            text ("VD000082") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/range/VD000082/loops"), text ("3") }));

    const auto soundRanges = [&rig]
    {
        std::vector<std::string> out;

        for (const auto& child : rig.document.findById ("VD000040"))
            if (child.hasType ("Range"))
                out.push_back (child["id"].toString().toStdString());

        return out;
    };

    auto ranges = soundRanges();
    REQUIRE (ranges.size() == 2);
    CHECK (ranges[0] != "VD000081");
    CHECK (rig.at ("/godot/range/" + ranges[0] + "/in") == "1");
    CHECK (rig.at ("/godot/range/" + ranges[0] + "/out") == "5");
    CHECK (rig.at ("/godot/range/" + ranges[1] + "/in") == "8");
    CHECK (rig.at ("/godot/range/" + ranges[1] + "/loops") == "3");

    REQUIRE (rig.applied ("range.split", { text ("VD000002"), osc::Value::float64 (3.0), text ("VD000083") }));
    ranges = soundRanges();
    REQUIRE (ranges.size() == 3);
    CHECK (rig.at ("/godot/range/" + ranges[0] + "/out") == "3");
    CHECK (rig.at ("/godot/range/" + ranges[1] + "/in") == "3");
    CHECK (rig.at ("/godot/range/" + ranges[1] + "/out") == "5");

    /*  A RANGE OF THE SOUND is the movie's to change. */
    CHECK (rig.apply ("node.set", { text ("/godot/range/" + ranges[0] + "/in"), text ("0.5") }).applied == 0);
    CHECK (rig.apply ("object.delete", { text (ranges[0]) }).applied == 0);
    CHECK_FALSE (rig.applied ("range.create", { text ("VD000040"), osc::Value::float64 (10.0), osc::Value::float64 (11.0) }));

    REQUIRE (rig.applied ("object.delete", { text ("VD000081") }));
    ranges = soundRanges();
    REQUIRE (ranges.size() == 2);
    CHECK (rig.at ("/godot/range/" + ranges[0] + "/in") == "3");

    /*  ONE UNDO TAKES BACK BOTH. */
    REQUIRE (rig.applied ("undo"));
    CHECK (soundRanges().size() == 3);
    CHECK (rig.at ("/godot/range/" + soundRanges()[0] + "/in") == "1");

    /*  DETACHED, the sound is its own: its rows take an edit, and the movie's
        no longer reach it. */
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/lockedTo"), text ("") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/range/" + soundRanges()[0] + "/in"), text ("0.5") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/rate"), text ("2") }));
    CHECK (rig.at ("/godot/cue/VD000040/rate") == "1.25");

    /*  LOCKED AGAIN, then the movie deleted: the sound stays, as a sound of
        its own, and its rows take edits again. */
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/lockedTo"), text ("VD000002") }));
    CHECK (rig.at ("/godot/cue/VD000040/rate") == "2");
    REQUIRE (rig.applied ("object.delete", { text ("VD000002") }));
    CHECK (rig.exists ("/godot/cue/VD000040/name"));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/rate"), text ("1") }));
}

TEST_CASE ("video: a locked sound's copies of the movie's Ranges take the same identifiers on every machine")
{
    /*  TWO DOCUMENTS, the same edits: the sound's Ranges come out under the
        same identifiers, which is what lets a replay of the log reach them. */
    std::vector<std::string> made[2];

    for (auto& out : made)
    {
        Rig rig;
        REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/source"), text ("movie") }));
        REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (1), text ("media"),
                                              text ("Sound"), text ("VD000040") }));
        REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/lockedTo"), text ("VD000002") }));
        REQUIRE (rig.applied ("range.create", { text ("VD000002"), osc::Value::float64 (1.0), osc::Value::float64 (2.0),
                                                text ("VD000081") }));
        REQUIRE (rig.applied ("range.create", { text ("VD000002"), osc::Value::float64 (3.0), osc::Value::float64 (4.0),
                                                text ("VD000082") }));

        for (const auto& child : rig.document.findById ("VD000040"))
            if (child.hasType ("Range"))
                out.push_back (child["id"].toString().toStdString());
    }

    REQUIRE (made[0].size() == 2);
    CHECK (made[0] == made[1]);
}

/*  AND AS IT RUNS: the movie's GO fires its sound with it, as its child, in
    the same tick; a stop on the movie stops the sound; the standby walks past
    the sound, and a group does not fire it on its own (37.5, WJ). */
TEST_CASE ("video: a movie fires its locked sound with it, and stops it with it")
{
    VideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 20.0 }, { "clip (sound).wav", 20.0 } };
    rig.runner.setMediaDurations (&lengths);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (1),
                                                osc::Value::string ("media"), osc::Value::string ("Clip sound"),
                                                osc::Value::string ("VD000061"),
                                                osc::Value::string ("file"), osc::Value::string ("clip (sound).wav") }).applied >= 1);
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000061/lockedTo", "VD000060").ok);

    /*  THE STANDBY WALKS PAST IT: from the movie, the next stop is the cue
        after the sound. */
    const auto list = rig.document.findById ("VD000001");
    CHECK_FALSE (cue::mayStandOn (list, "VD000061"));
    CHECK (cue::mayStandOn (list, "VD000060"));

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
    rig.ticks (2);

    const auto* movie = rig.runOf ("VD000060");
    const auto* sound = rig.runOf ("VD000061");
    REQUIRE (movie != nullptr);
    REQUIRE (sound != nullptr);
    CHECK (sound->parent == movie->id);
    CHECK (rig.runner.goOfRun (sound->id) == rig.runner.goOfRun (movie->id));

    const auto movieId = movie->id;
    const auto soundId = sound->id;
    CHECK_FALSE (rig.runs.find (soundId)->isFinished());

    /*  STOPPED WITH IT. */
    rig.submitAndTick ("run.stop", { osc::Value::string (movieId) });
    rig.ticks (4);
    CHECK (rig.runs.find (movieId)->isFinished());
    CHECK (rig.runs.find (soundId)->isFinished());

    /*  FIRED BY NAME, the sound plays alone, as any cue may be fired. */
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000061") });
    rig.ticks (1);
    const auto* alone = rig.runOf ("VD000061");
    REQUIRE (alone != nullptr);
    CHECK (alone->id != soundId);
    CHECK (alone->parent.empty());
}

TEST_CASE ("video: a movie's DCA mark carries its sound offset to the sound locked to it, and not to that sound fired alone (§50, ABV)")
{
    VideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 20.0 }, { "clip (sound).wav", 20.0 } };
    rig.runner.setMediaDurations (&lengths);

    const auto screens = rig.document.createDca ("Screens").id;

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (1),
                                                osc::Value::string ("media"), osc::Value::string ("Clip sound"),
                                                osc::Value::string ("VD000061"),
                                                osc::Value::string ("file"), osc::Value::string ("clip (sound).wav") }).applied >= 1);
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000061/lockedTo", "VD000060").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/dca", screens).ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/dcaOffset", "-5").ok);

    //  UNDER ITS MOVIE: the movie's mark reaches it, offset and all - the sound under its picture.
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
    rig.ticks (2);

    const auto* sound = rig.runOf ("VD000061");
    REQUIRE (sound != nullptr);
    CHECK (std::abs (sound->level - -5.0) < 1.0e-9);

    rig.submitAndTick ("run.stop", { osc::Value::string (rig.runOf ("VD000060")->id) });
    rig.ticks (4);

    //  FIRED ALONE it has no movie above it, and plays at its own level.
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000061") });
    rig.ticks (1);
    const auto* alone = rig.runOf ("VD000061");
    REQUIRE (alone != nullptr);
    CHECK (alone->parent.empty());
    CHECK (std::abs (alone->level) < 1.0e-9);
}

/*  ARMED WITH ITS MOVIE: the standby on the movie makes its sound ready, as
    it would a sound of its own, and the GO takes that run - the one the arm
    made - as the movie's child, so it launches where the picture comes up. */
namespace
{
    struct ArmingPlayer final : cue::Player
    {
        int trackCount() const override                                  { return 8; }
        void requestArm (const cue::ArmRequest&) override                {}
        int slotCount() const override                                   { return 1; }
        bool launchAtSample (int, int, std::int64_t) override            { return true; }
        bool stop (int) override                                         { return true; }
        bool stopAtSample (int, int, std::int64_t) override              { return true; }
        void setLevelDb (int, double) override                           {}
        void setRouting (int, const std::vector<cue::Coefficient>&) override {}
        bool isPlaying (int) const override                              { return false; }
        bool isArmReady (int) const override                             { return false; }
        std::int64_t samplesElapsed() const override                     { return 0; }
        int blockSize() const override                                   { return 128; }
        int sampleRate() const override                                  { return 48000; }
        int channelsPerTrack() const override                            { return 2; }
    };
}

TEST_CASE ("video: a movie on standby arms its locked sound, and its GO takes that run")
{
    ArmingPlayer audio;
    VideoRig rig;
    rig.runner.setPlayer (&audio);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (1),
                                                osc::Value::string ("media"), osc::Value::string ("Clip sound"),
                                                osc::Value::string ("VD000061"),
                                                osc::Value::string ("file"), osc::Value::string ("clip (sound).wav") }).applied >= 1);
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000061/lockedTo", "VD000060").ok);

    rig.submitAndTick ("list.focus", { osc::Value::string ("VD000001") });
    rig.submitAndTick ("standby.set", { osc::Value::string ("VD000060") });
    rig.ticks (3);

    const auto* armed = rig.runOf ("VD000061");
    REQUIRE (armed != nullptr);
    CHECK (armed->parent.empty());
    CHECK_FALSE (armed->isFinished());
    const auto armedId = armed->id;

    /*  LEFT IN PLACE while the pointer stays on the movie. */
    rig.ticks (3);
    CHECK_FALSE (rig.runs.find (armedId)->isFinished());

    rig.submitAndTick ("go");
    rig.ticks (1);

    const auto* movie = rig.runOf ("VD000060");
    REQUIRE (movie != nullptr);
    const auto* sound = rig.runs.find (armedId);
    REQUIRE (sound != nullptr);
    CHECK (sound->parent == movie->id);
    CHECK (rig.runOf ("VD000061")->id == armedId);
}

/*  A SOUND OR A PICTURE HELD BACK (namespace draft 70): the movie says which
    of its streams starts later, and that one is placed its delay after the
    other, on the sample - the movie's picture, or every sound locked to it. */
namespace
{
    struct LaunchingPlayer final : cue::Player
    {
        int trackCount() const override                                  { return 8; }
        void requestArm (const cue::ArmRequest& request) override         { arms.push_back (request); }
        int slotCount() const override                                   { return 1; }
        bool launchAtSample (int track, int, std::int64_t sample) override
        {
            launches.push_back ({ track, sample });
            endsAt[track] = sample + soundLength;
            return true;
        }
        bool stop (int track) override                                    { stops.push_back (track); endsAt.erase (track); return true; }
        bool stopAtSample (int track, int, std::int64_t) override        { stops.push_back (track); endsAt.erase (track); return true; }
        void setLevelDb (int, double) override                           {}
        void setRouting (int, const std::vector<cue::Coefficient>&) override {}
        bool isPlaying (int track) const override
        {
            const auto end = endsAt.find (track);
            return end != endsAt.end() && now < end->second;
        }
        bool isArmReady (int track) const override                       { return ready.count (track) > 0; }
        std::int64_t samplesElapsed() const override                     { return now; }
        int blockSize() const override                                   { return 128; }
        int sampleRate() const override                                  { return 48000; }
        int channelsPerTrack() const override                            { return 2; }

        void completeArms (Engine& engine)
        {
            for (const auto& arm : arms)
            {
                engine.submit (origin::engine, "audio.armed",
                               { osc::Value::string (arm.runId), osc::Value::int32 (arm.track) });
                ready.insert (arm.track);
            }

            arms.clear();
        }

        std::vector<cue::ArmRequest> arms;
        std::set<int> ready;
        std::vector<std::pair<int, std::int64_t>> launches;
        std::vector<int> stops;
        std::int64_t now = 0;

        //  How long every sound plays from its launch: for ever unless a case says.
        std::int64_t soundLength = std::numeric_limits<std::int64_t>::max() / 2;
        std::map<int, std::int64_t> endsAt;
    };

    void makeLockedMovie (VideoRig& rig, const char* delay, const char* delayBy)
    {
        REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                    osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                    osc::Value::string ("VD000060"),
                                                    osc::Value::string ("source"), osc::Value::string ("movie"),
                                                    osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                    osc::Value::string ("file"), osc::Value::string ("clip.mov") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (1),
                                                    osc::Value::string ("media"), osc::Value::string ("Clip sound"),
                                                    osc::Value::string ("VD000061"),
                                                    osc::Value::string ("file"), osc::Value::string ("clip (sound).wav") }).applied >= 1);
        REQUIRE (rig.document.setAttribute ("/godot/cue/VD000061/lockedTo", "VD000060").ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/delay", delay).ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/delayBy", delayBy).ok);
    }
}

/*  A FADE THAT STOPS A MOVIE TAKES ITS SOUND DOWN, whatever it moves of the
    picture (the author, 2026-12-27, on audit cue-2: "stop should act on the
    audio at least"). `opacity:0` is what the row menu's "Fade out and stop"
    writes. One that stops nothing leaves the sound where it is. */
TEST_CASE ("video: a fade that stops a movie takes the movie's own sound down over its length, whatever it moves of the picture (audit 2026-12-27, cue-2)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto& [moves, stops] : { std::pair<const char*, bool> { "opacity:0", true }, { "scale:50", true }, { "rate:0.5", true },
                                        { "", true }, { "opacity:0", false } })
    {
        CAPTURE (std::string (moves));
        CAPTURE (stops);
        const std::map<std::string, double> lengths { { "clip.mov", 60.0 }, { "clip (sound).wav", 60.0 } };
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);
        makeLockedMovie (rig, "none", "100");

        const auto run = [&] (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
            {
                audio.completeArms (rig.engine);
                audio.now = rig.tick * 960;
                rig.tickOnce();
            }
        };

        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (2), str ("fade"), str (""), str ("VD000050"),
                                                    str ("stopWhenDone"), str (stops ? "true" : "false"), str ("duration"), str ("3"),
                                                    str ("target"), str ("VD000060"), str ("video"), str (moves) }).applied >= 1);

        rig.submitAndTick ("cue.fire", { str ("VD000060") });
        run (80);
        REQUIRE (rig.runOf ("VD000061") != nullptr);
        REQUIRE (rig.runOf ("VD000061")->ownLevel == doctest::Approx (0.0));

        rig.submitAndTick ("cue.fire", { str ("VD000050") });
        run (75);
        REQUIRE_FALSE (rig.runOf ("VD000061")->isFinished());

        if (! stops)
        {
            CHECK (rig.runOf ("VD000061")->ownLevel == doctest::Approx (0.0));
            continue;
        }

        CHECK (rig.runOf ("VD000061")->ownLevel < -5.0);
        CHECK_FALSE (rig.runOf ("VD000050")->isFinished());

        run (110);
        CHECK (rig.runOf ("VD000060")->isFinished());
        CHECK (rig.runOf ("VD000061")->isFinished());
        CHECK (rig.runOf ("VD000050")->isFinished());

        const auto records = LogFile::parse (rig.engine.log().contents()).records;
        CHECK (std::count_if (records.begin(), records.end(), [&rig] (const LogRecord& record)
                              { return record.command == "run.ended" && ! record.args.empty() && record.args[0].isString()
                                         && record.args[0].getString() == rig.runOf ("VD000050")->id; }) == 1);
    }
}

/*  A FADE-OUT FIRED WHILE THE MOVIE WAITS ITS PRE-WAIT (proofread 2026-12-28,
    01-cues 10; B92 for the picture alone): the sounds are made as the movie comes
    up, after the fade has looked for them, and stood at full until the cut. */
TEST_CASE ("video: a movie that comes up under a fade-out fired in its pre-wait has its own sound as far down as the fade is (proofread 2026-12-28, 01-cues 10)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto* kind : { "a fade cue that stops", "a stop cue" })
    {
        CAPTURE (std::string (kind));
        const auto byFade = std::string (kind) == "a fade cue that stops";
        const std::map<std::string, double> lengths { { "clip.mov", 60.0 }, { "clip (sound).wav", 60.0 } };
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);
        makeLockedMovie (rig, "none", "100");
        REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/preWait", "1").ok);

        const auto run = [&] (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
            {
                audio.completeArms (rig.engine);
                audio.now = rig.tick * 960;
                rig.tickOnce();
            }
        };

        auto wanted = std::vector<osc::Value> { str ("VD000001"), osc::Value::int32 (2), str (byFade ? "fade" : "transport"), str (""),
                                                str ("VD000050"), str ("duration"), str ("3"), str ("target"), str ("VD000060") };

        for (const auto* said : { byFade ? "stopWhenDone" : "verb", byFade ? "true" : "fade" })
            wanted.push_back (str (said));

        REQUIRE (rig.submitAndTick ("cue.create", wanted).applied >= 1);

        rig.submitAndTick ("cue.fire", { str ("VD000060") });
        run (10);
        rig.submitAndTick ("cue.fire", { str ("VD000050") });
        const auto began = rig.tick;

        //  The movie comes up, with its sound, four fifths of a second into the fade.
        while (rig.runOf ("VD000061") == nullptr && rig.tick - began < 100)
            run (1);

        REQUIRE (rig.runOf ("VD000061") != nullptr);
        REQUIRE (rig.tick - began > 20);
        run (5);
        CHECK (rig.runOf ("VD000061")->ownLevel < -5.0);
        CHECK_FALSE (rig.runOf ("VD000061")->isFinished());
        CHECK (audio.launches.size() == 1u);

        //  And they end together, when the fade was always going to.
        while (rig.tick - began < 185)
            run (1);

        CHECK (rig.runOf ("VD000060")->isFinished());
        CHECK (rig.runOf ("VD000061")->isFinished());
        CHECK (rig.runOf ("VD000050")->isFinished());
    }
}

/*  A MOVIE WITH ITS OWN SOUND, FADED OUT TWICE (audit 2026-12-27, cue-1): the
    sound's older fade is taken over inside the newer one, and neither may end
    the cue whose picture is still going down. */
TEST_CASE ("video: a movie with its own sound, faded out twice or its sound faded first, is taken down and the cue's run lasts until it is (audit 2026-12-27, cue-1)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto* how : { "the same cue twice", "another stop", "its sound first", "its sound taken from it" })
    {
        CAPTURE (std::string (how));
        const auto word = std::string (how);
        const std::map<std::string, double> lengths { { "clip.mov", 60.0 }, { "clip (sound).wav", 60.0 } };
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);
        makeLockedMovie (rig, "none", "100");

        const auto run = [&] (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
            {
                audio.completeArms (rig.engine);
                audio.now = rig.tick * 960;
                rig.tickOnce();
            }
        };

        const auto fadeOut = [&] (const char* id, const char* target, const char* seconds, const char* stops)
        {
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (2), str ("fade"), str (""), str (id),
                                                        str ("stopWhenDone"), str (stops), str ("duration"), str (seconds),
                                                        str ("target"), str (target) }).applied >= 1);
        };

        fadeOut ("VD000050", "VD000060", "4", "true");          // the movie's, four seconds
        fadeOut ("VD000051", "VD000060", "5", "true");          // another of its
        fadeOut ("VD000052", "VD000061", "2", "true");          // its sound's alone
        fadeOut ("VD000053", "VD000061", "0.5", "false");       // its sound's, that stops nothing

        rig.submitAndTick ("cue.fire", { str ("VD000060") });
        run (80);
        REQUIRE (rig.runOf ("VD000060") != nullptr);
        const auto movie = rig.runOf ("VD000060")->id;

        const auto* first = word == "its sound first" ? "VD000052" : "VD000050";
        const auto* second = word == "another stop" ? "VD000051" : word == "its sound taken from it" ? "VD000053" : "VD000050";

        rig.submitAndTick ("cue.fire", { str (first) });
        const auto firstRun = rig.runOf (first)->id;
        run (50);
        rig.submitAndTick ("cue.fire", { str (second) });
        const auto secondRun = rig.runOf (second)->id;
        REQUIRE (firstRun != secondRun);

        //  A second and a half on, the picture is still going down, and the cue doing it says so.
        run (75);
        REQUIRE_FALSE (rig.sink.points[movie].empty());
        CHECK (rig.sink.points[movie].back().value > 0.02);
        CHECK (rig.sink.removed.empty());
        const auto& bringing = word == "its sound taken from it" ? firstRun : secondRun;
        CHECK_FALSE (rig.runs.find (bringing)->isFinished());

        //  And at the end it is black, taken away, and nothing is left running.
        run (240);
        CHECK (rig.sink.points[movie].back().value < 0.4);
        CHECK (rig.sink.removed.size() == 1);
        CHECK (rig.runs.find (movie)->isFinished());
        CHECK (rig.runs.find (firstRun)->isFinished());
        CHECK (rig.runs.find (secondRun)->isFinished());
    }
}

/*  THE AUDIT OF 2027-01-02, on a movie with its own sound: one place for the rig
    they share, a player whose disk answers when told. */
namespace
{
    struct MovieNight
    {
        MovieNight (const char* delay = "none")
        {
            rig.runner.setPlayer (&audio);
            rig.runner.setMediaDurations (&lengths);
            makeLockedMovie (rig, delay, "100");
            REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
        }

        static osc::Value str (const std::string& s) { return osc::Value::string (s); }

        void run (int ticks, bool diskAnswers = true)
        {
            for (int n = 0; n < ticks; ++n)
            {
                if (diskAnswers)
                    audio.completeArms (rig.engine);

                audio.now = rig.tick * 960;
                rig.tickOnce();
            }
        }

        void send (const std::string& name, std::vector<osc::Value> args = {})
        {
            REQUIRE (rig.engine.submit ("cli", name, std::move (args)));
        }

        //  How many of the sound's runs play on under the newest run of the movie.
        int soundsUnderTheMovie() const
        {
            const auto* movie = rig.runOf ("VD000060");
            auto count = 0;

            for (const auto& run : rig.runs.all())
                if (run.cue == "VD000061" && movie != nullptr && run.parent == movie->id && ! run.isFinished()
                      && run.state == cue::runState::playing && ! run.takenBack && ! run.stopAsked)
                    ++count;

            return count;
        }

        std::map<std::string, double> lengths { { "clip.mov", 60.0 }, { "clip (sound).wav", 60.0 } };
        LaunchingPlayer audio;
        VideoRig rig;
    };
}

TEST_CASE ("video: a movie given its GO again while its last run goes out has its own sound, by itself and in a scene (audit 2027-01-02, C1)")
{
    const auto str = MovieNight::str;

    for (const auto* where : { "by itself", "in a scene" })
        for (const auto* how : { "Doh!", "Esc", "Esc Esc", "its fade-out", "all in one tick" })
            for (const auto later : { 1, 5, 20, 45, 80 })
            {
                const auto word = std::string (how);
                const auto inAScene = std::string (where) == "in a scene";
                CAPTURE (std::string (where));
                CAPTURE (word);
                CAPTURE (later);

                MovieNight night;
                auto& rig = night.rig;

                if (inAScene)
                {
                    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                                str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
                    REQUIRE (rig.submitAndTick ("object.move", { str ("VD000060"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);
                }

                const auto* fired = inAScene ? "VD000070" : "VD000060";
                REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (3), str ("fade"), str (""), str ("VD000050"),
                                                            str ("stopWhenDone"), str ("true"), str ("duration"), str ("3"),
                                                            str ("target"), str (fired) }).applied >= 1);

                REQUIRE (rig.submitAndTick ("standby.set", { str (fired) }).applied >= 1);
                night.run (5);
                night.send ("go");
                night.run (50);
                REQUIRE (night.soundsUnderTheMovie() == 1);
                const auto first = rig.runOf ("VD000060")->id;

                if (word == "Doh!")
                    night.send ("go.doh");
                else if (word == "Esc")
                    night.send ("run.stopAll");
                else if (word == "its fade-out")
                    night.send ("cue.fire", { str ("VD000050") });
                else
                    night.send ("run.killAll");

                if (word != "all in one tick")
                    night.run (later);

                if (word == "Doh!")
                    night.send ("go");
                else
                    night.send ("cue.fire", { str (fired) });

                night.run (60);
                REQUIRE (rig.runOf ("VD000060")->id != first);
                CHECK_FALSE (rig.runOf ("VD000060")->isFinished());
                CHECK (night.soundsUnderTheMovie() == 1);
            }
}

TEST_CASE ("video: a movie fired while its sound plays by itself leaves that sound as it is (namespace draft 37.5)")
{
    const auto str = MovieNight::str;
    MovieNight night;
    night.send ("cue.fire", { str ("VD000061") });
    night.run (20);
    night.send ("cue.fire", { str ("VD000060") });
    night.run (20);
    CHECK (night.soundsUnderTheMovie() == 0);
    CHECK (night.audio.launches.size() == 1u);
}

TEST_CASE ("video: a movie fired by name while the standby holds its sound for a scene has a sound of its own, and so has the scene (audit 2027-01-02, beside C1)")
{
    const auto str = MovieNight::str;
    MovieNight night;
    auto& rig = night.rig;
    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("object.move", { str ("VD000060"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);
    REQUIRE (rig.submitAndTick ("standby.set", { str ("VD000070") }).applied >= 1);
    night.run (10);
    REQUIRE (rig.runOf ("VD000061") != nullptr);            // made ready under the scene

    night.send ("cue.fire", { str ("VD000060") });
    night.run (20);
    CHECK (night.soundsUnderTheMovie() == 1);
}

TEST_CASE ("video: Doh! on a fade-out fired while the movie waited its pre-wait puts back the picture with the sound, and says one it could not (audit 2027-01-02, C2)")
{
    const auto str = MovieNight::str;

    for (const auto* kind : { "opacity:0", "names nothing", "a stop cue" })
        for (const auto* fadeIn : { "0", "0.5" })
            for (const auto* when : { "under way", "over", "over before it came up" })
            {
                const auto word = std::string (kind);
                const auto moment = std::string (when);
                CAPTURE (word);
                CAPTURE (std::string (fadeIn));
                CAPTURE (moment);

                MovieNight night;
                auto& rig = night.rig;
                REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/preWait", "1").ok);
                REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/fadeIn", fadeIn).ok);
                const auto* seconds = moment == "over before it came up" ? "0.3" : "2";

                if (word == "a stop cue")
                    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (2), str ("transport"), str (""), str ("VD000050"),
                                                                str ("verb"), str ("fade"), str ("duration"), str (seconds),
                                                                str ("target"), str ("VD000060") }).applied >= 1);
                else
                    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (2), str ("fade"), str (""), str ("VD000050"),
                                                                str ("stopWhenDone"), str ("true"), str ("duration"), str (seconds),
                                                                str ("target"), str ("VD000060"),
                                                                str ("video"), str (word == "opacity:0" ? "opacity:0" : "") }).applied >= 1);

                REQUIRE (rig.submitAndTick ("standby.set", { str ("VD000060") }).applied >= 1);
                night.run (5);
                night.send ("go");
                night.run (25);
                REQUIRE (rig.submitAndTick ("standby.set", { str ("VD000050") }).applied >= 1);
                night.send ("go");
                night.run (moment == "under way" ? 50 : 130);
                REQUIRE (rig.runOf ("VD000060") != nullptr);
                const auto movie = rig.runOf ("VD000060")->id;

                if (moment == "under way")
                {
                    REQUIRE_FALSE (rig.sink.points[movie].empty());
                    REQUIRE (rig.sink.points[movie].back().value < 0.95);
                }

                night.send ("go.doh");
                night.run (150);
                const auto report = rig.runner.listState().dohReport().text;
                CAPTURE (report);

                if (moment == "under way")
                {
                    CHECK (rig.sink.points[movie].back().value == doctest::Approx (1.0));
                    CHECK_FALSE (rig.runs.find (movie)->isFinished());
                    CHECK (rig.runOf ("VD000061")->ownLevel == doctest::Approx (0.0));
                    CHECK_FALSE (rig.runOf ("VD000061")->isFinished());
                    CHECK (report.empty());
                    continue;
                }

                CHECK (rig.runs.find (movie)->isFinished());
                CHECK (report.find ("a picture the GO stopped - not put back") != std::string::npos);
                CHECK (report.find ("inside a scene") == std::string::npos);
            }
}

TEST_CASE ("video: a movie's fade-out takes it down though its sound's cue was deleted since, and never another run of that sound (audit 2027-01-02, C3)")
{
    const auto str = MovieNight::str;

    for (const auto* kind : { "a fade cue", "a stop cue" })
        for (const auto* how : { "deleted", "fired by name too" })
        {
            const auto word = std::string (how);
            CAPTURE (std::string (kind));
            CAPTURE (word);
            MovieNight night;
            auto& rig = night.rig;

            if (std::string (kind) == "a fade cue")
                REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (2), str ("fade"), str (""), str ("VD000050"),
                                                            str ("stopWhenDone"), str ("true"), str ("duration"), str ("2"),
                                                            str ("target"), str ("VD000060"), str ("video"), str ("opacity:0") }).applied >= 1);
            else
                REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (2), str ("transport"), str (""), str ("VD000050"),
                                                            str ("verb"), str ("fade"), str ("duration"), str ("2"),
                                                            str ("target"), str ("VD000060") }).applied >= 1);

            night.send ("cue.fire", { str ("VD000060") });
            night.run (50);
            REQUIRE (night.soundsUnderTheMovie() == 1);
            const auto movie = rig.runOf ("VD000060")->id;
            const auto sound = rig.runOf ("VD000061")->id;

            if (word == "deleted")
                REQUIRE (rig.submitAndTick ("object.delete", { str ("VD000061") }).applied >= 1);

            night.send ("cue.fire", { str ("VD000050") });
            night.run (50);
            CHECK (rig.sink.points[movie].back().value < 0.7);
            CHECK (rig.runs.find (sound)->ownLevel < -3.0);

            night.run (100);
            CHECK (rig.runs.find (movie)->isFinished());
            CHECK (rig.runs.find (sound)->isFinished());
            CHECK (rig.runOf ("VD000050")->state == cue::runState::done);
            CHECK (rig.sink.removed.size() == 1);
        }
}

TEST_CASE ("video: a picture on its way to black keeps its own pace under a slower fade-out of its scene (audit 2027-01-02, C5)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto* scene : { "a stop cue", "a fade cue" })
        for (const auto* inner : { "the picture's own", "the scene inside" })
        {
            CAPTURE (std::string (scene));
            CAPTURE (std::string (inner));
            const auto inside = std::string (inner) == "the scene inside";
            VideoRig rig;
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                        str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000070"), osc::Value::int32 (0), str ("group"), str ("Inside"),
                                                        str ("VD000072"), str ("mode"), str ("timeline") }).applied >= 1);
            REQUIRE (rig.submitAndTick ("object.move", { str ("VD000002"), str ("VD000072"), osc::Value::int32 (0) }).applied >= 1);

            const auto fadeOut = [&] (const char* id, const char* target, const char* seconds, bool byFade)
            {
                if (byFade)
                    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("fade"), str (""), str (id),
                                                                str ("stopWhenDone"), str ("true"), str ("duration"), str (seconds),
                                                                str ("target"), str (target) }).applied >= 1);
                else
                    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("transport"), str (""), str (id),
                                                                str ("verb"), str ("fade"), str ("duration"), str (seconds),
                                                                str ("target"), str (target) }).applied >= 1);
            };

            fadeOut ("VD000050", inside ? "VD000072" : "VD000002", "4", true);
            fadeOut ("VD000051", "VD000070", "10", std::string (scene) == "a fade cue");

            rig.submitAndTick ("cue.fire", { str ("VD000070") });
            rig.ticks (80);
            REQUIRE (rig.runOf ("VD000002") != nullptr);
            const auto picture = rig.runOf ("VD000002")->id;

            rig.submitAndTick ("cue.fire", { str ("VD000050") });
            rig.ticks (50);
            rig.submitAndTick ("cue.fire", { str ("VD000051") });
            rig.ticks (100);
            CHECK (rig.sink.points[picture].back().value == doctest::Approx (0.25).epsilon (0.1));
            CHECK (rig.sink.removed.empty());
            rig.ticks (60);
            CHECK (rig.sink.points[picture].back().value < 0.02);
            CHECK (rig.sink.removed.size() == 1);
        }
}

TEST_CASE ("video: a movie's pre-wait keeps the sound the standby made ready, and lets it go with the movie (audit 2027-01-02, C7)")
{
    const auto str = MovieNight::str;
    MovieNight night;
    auto& rig = night.rig;
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/preWait", "1").ok);
    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (2), str ("media"), str ("Next"), str ("VD000062"),
                                                str ("file"), str ("clip (sound).wav") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("standby.set", { str ("VD000060") }).applied >= 1);
    night.run (10);
    REQUIRE (rig.runOf ("VD000061") != nullptr);
    const auto armed = rig.runOf ("VD000061")->id;

    night.send ("go");
    night.run (20);
    CHECK_FALSE (rig.runs.find (armed)->isFinished());

    SUBCASE ("the movie comes up, and takes it")
    {
        night.run (50, false);                              // whatever were asked of the disk now would not be answered
        REQUIRE (rig.runOf ("VD000060") != nullptr);
        CHECK (rig.runOf ("VD000061")->id == armed);
        CHECK (night.soundsUnderTheMovie() == 1);
        REQUIRE (night.audio.launches.size() == 1u);
        CHECK (night.audio.launches.front().second == rig.sink.points[rig.runOf ("VD000060")->id].front().sample);
    }

    SUBCASE ("the movie is stopped in its wait, and the sound is given back")
    {
        night.send ("run.stop", { str (rig.runOf ("VD000060")->id) });
        night.run (10);
        CHECK (rig.runs.find (armed)->isFinished());
        CHECK (night.audio.launches.empty());
    }
}

TEST_CASE ("video: a movie holds back its sound or its picture by its delay, on the sample (namespace draft 70)")
{
    struct Placed { std::int64_t picture = -1; std::int64_t sound = -1; };

    const auto fire = [] (const char* delay, const char* delayBy)
    {
        const std::map<std::string, double> lengths { { "clip.mov", 20.0 }, { "clip (sound).wav", 20.0 } };
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);
        makeLockedMovie (rig, delay, delayBy);

        rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
        audio.completeArms (rig.engine);
        rig.ticks (6);

        Placed placed;
        const auto* movie = rig.runOf ("VD000060");
        REQUIRE (movie != nullptr);
        REQUIRE_FALSE (rig.sink.points[movie->id].empty());
        placed.picture = rig.sink.points[movie->id].front().sample;
        REQUIRE (audio.launches.size() == 1);
        placed.sound = audio.launches.front().second;
        return placed;
    };

    const auto plain = fire ("none", "100");

    //  100 ms at 48 kHz: 4800 samples, on the one stream named.
    const auto heldSound = fire ("sound", "100");
    CHECK (heldSound.picture == plain.picture);
    CHECK (heldSound.sound == plain.sound + 4800);

    const auto heldPicture = fire ("picture", "100");
    CHECK (heldPicture.picture == plain.picture + 4800);
    CHECK (heldPicture.sound == plain.sound);

    //  Not a tick's worth: 12.5 ms is 600 samples.
    CHECK (fire ("picture", "12.5").picture == plain.picture + 600);
}

/*  A LINED-UP TIMELINE'S PICTURE WAITS FOR ITS SLOWEST SOUND (namespace draft
    140): a picture has no plugin delay of its own, so it is held by the longest
    among the group's sounds - a movie's locked sound counted with them - and
    the sound by what it lacks of it. */
TEST_CASE ("video: a lined-up timeline holds its picture by the longest plugin delay, and the sound that has it not at all (namespace draft 140)")
{
    struct Placed { std::int64_t picture = -1; std::int64_t sound = -1; };

    const auto fire = [] (const char* lineUp)
    {
        const std::map<std::string, double> lengths { { "clip.mov", 20.0 }, { "clip (sound).wav", 20.0 } };
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);

        REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                    osc::Value::string ("group"), osc::Value::string ("Scene"),
                                                    osc::Value::string ("VD000090"),
                                                    osc::Value::string ("mode"), osc::Value::string ("timeline"),
                                                    osc::Value::string ("lineUp"), osc::Value::string (lineUp) }).applied >= 1);
        REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000090"), osc::Value::int32 (0),
                                                    osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                    osc::Value::string ("VD000091"),
                                                    osc::Value::string ("source"), osc::Value::string ("movie"),
                                                    osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                    osc::Value::string ("file"), osc::Value::string ("clip.mov") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000090"), osc::Value::int32 (1),
                                                    osc::Value::string ("media"), osc::Value::string ("Clip sound"),
                                                    osc::Value::string ("VD000092"),
                                                    osc::Value::string ("file"), osc::Value::string ("clip (sound).wav") }).applied >= 1);
        REQUIRE (rig.document.setAttribute ("/godot/cue/VD000092/lockedTo", "VD000091").ok);

        //  The movie's sound goes through a limiter that looks 480 samples ahead.
        const auto limiter = rig.document.createPlugin ("Limiter", "VST3-0badf00d-limiter", "VST3", "", "");
        REQUIRE (limiter.ok);
        REQUIRE (rig.document.createFx ("VD000092", limiter.id, "").ok);

        plugin::PluginTable table;
        table.setBuilt ({ limiter.id });

        plugin::PluginTable::Status up;
        up.state = "loaded";
        up.inputs = 2;
        up.outputs = 2;
        up.latencySamples = 480;
        table.set (limiter.id, up);
        rig.runner.setPlugins (&table);

        rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000090") });

        for (int n = 0; n < 40 && audio.launches.empty(); ++n)
        {
            audio.completeArms (rig.engine);
            rig.ticks (1);
        }

        rig.ticks (6);

        Placed placed;
        const auto* movie = rig.runOf ("VD000091");
        REQUIRE (movie != nullptr);
        REQUIRE_FALSE (rig.sink.points[movie->id].empty());
        placed.picture = rig.sink.points[movie->id].front().sample;
        REQUIRE (audio.launches.size() == 1);
        placed.sound = audio.launches.front().second;
        rig.runner.setPlugins (nullptr);
        return placed;
    };

    const auto plain = fire ("false");
    const auto lined = fire ("true");

    //  The sound's plugins are the slowest there are: it is where it was, and the picture waits for it.
    CHECK (lined.sound == plain.sound);
    CHECK (lined.picture == plain.picture + 480);
}

TEST_CASE ("video: Esc inside a delay - the stream held back never starts (namespace draft 70, AOU)")
{
    const std::map<std::string, double> lengths { { "clip.mov", 20.0 }, { "clip (sound).wav", 20.0 } };

    SUBCASE ("the picture held back is taken away before it was seen")
    {
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);
        makeLockedMovie (rig, "picture", "1000");

        rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
        audio.completeArms (rig.engine);
        rig.ticks (4);

        const auto runId = rig.runOf ("VD000060")->id;
        const auto upAt = rig.sink.points[runId].front().sample;
        const auto before = rig.sink.points[runId].size();

        rig.submitAndTick ("run.stopAll");
        rig.ticks (2);

        //  Gone now, and no fade laid behind the point it was to come up on.
        REQUIRE (rig.sink.removed.size() == 1);
        CHECK (rig.sink.removed.front().first == runId);
        CHECK (rig.sink.removed.front().second == -1);
        CHECK (rig.sink.points[runId].size() == before);

        for (const auto& point : rig.sink.points[runId])
            CHECK (point.sample >= upAt);

        rig.ticks (60);
        CHECK (rig.runs.find (runId)->isFinished());
    }

    SUBCASE ("the sound held back is stopped, not faded in part way down")
    {
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);
        makeLockedMovie (rig, "sound", "1000");

        rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
        audio.completeArms (rig.engine);
        rig.ticks (4);

        const auto* sound = rig.runOf ("VD000061");
        REQUIRE (sound != nullptr);
        REQUIRE (sound->launchedAtSample > audio.now);
        const auto soundId = sound->id;
        const auto track = sound->track;

        rig.submitAndTick ("run.stopAll");
        rig.ticks (3);

        CHECK (std::find (audio.stops.begin(), audio.stops.end(), track) != audio.stops.end());
        CHECK (rig.runs.find (soundId)->isFinished());
    }
}

TEST_CASE ("video: a movie whose sound is held back ends with its sound, the tail not cut (namespace draft 70, AOP)")
{
    //  The tick each run ended on, and whether the Runner stopped the sound itself.
    struct Ends { std::int64_t movie = -1; std::int64_t sound = -1; bool soundStopped = false; };

    const auto play = [] (const char* delay)
    {
        const std::map<std::string, double> lengths { { "clip.mov", 1.0 }, { "clip (sound).wav", 1.0 } };
        LaunchingPlayer audio;
        audio.soundLength = 48000;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);
        makeLockedMovie (rig, delay, "500");

        rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
        audio.completeArms (rig.engine);

        const auto movieId = rig.runOf ("VD000060")->id;
        const auto soundId = rig.runOf ("VD000061")->id;
        Ends ends;
        int track = -1;

        for (int n = 0; n < 300 && (ends.movie < 0 || ends.sound < 0); ++n)
        {
            audio.now = rig.tick * 960;
            rig.tickOnce();

            if (const auto* sound = rig.runs.find (soundId); sound != nullptr && track < 0)
                track = sound->track;

            if (ends.movie < 0 && rig.runs.find (movieId)->isFinished())
                ends.movie = rig.tick;

            if (ends.sound < 0 && rig.runs.find (soundId)->isFinished())
                ends.sound = rig.tick;
        }

        REQUIRE (ends.movie >= 0);
        REQUIRE (ends.sound >= 0);
        ends.soundStopped = std::find (audio.stops.begin(), audio.stops.end(), track) != audio.stops.end();
        return ends;
    };

    const auto plain = play ("none");
    const auto held = play ("sound");

    //  Its sound plays out its own second, half a second after the picture's.
    CHECK_FALSE (held.soundStopped);
    CHECK (held.sound >= plain.sound + 24);
    CHECK (held.sound <= plain.sound + 26);

    //  And the movie's run ends with it, not on its last frame.
    CHECK (held.movie >= held.sound);
    CHECK (held.movie >= plain.movie + 24);
}

TEST_CASE ("video: a picture held back takes a speed fade a delay later (namespace draft 70, AOT)")
{
    //  Where the movie holds once a fade has stood it still: the file's second.
    const auto heldAt = [] (const char* delay)
    {
        const std::map<std::string, double> lengths { { "clip.mov", 20.0 } };
        VideoRig rig;
        rig.runner.setMediaDurations (&lengths);

        REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                    osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                    osc::Value::string ("VD000060"),
                                                    osc::Value::string ("source"), osc::Value::string ("movie"),
                                                    osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                    osc::Value::string ("file"), osc::Value::string ("clip.mov") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (1),
                                                    osc::Value::string ("fade"), osc::Value::string ("Hold"),
                                                    osc::Value::string ("VD000050"),
                                                    osc::Value::string ("target"), osc::Value::string ("VD000060"),
                                                    osc::Value::string ("duration"), osc::Value::string ("0"),
                                                    osc::Value::string ("video"), osc::Value::string ("rate:0") }).applied >= 1);
        REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/delay", delay).ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/VD000060/delayBy", "200").ok);

        rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
        rig.ticks (50);
        rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000050") });
        rig.ticks (40);

        const auto movie = rig.runOf ("VD000060")->id;
        const auto& times = rig.sink.geometry[movie][video::Property::time];
        REQUIRE_FALSE (times.empty());
        return times.back().value;
    };

    /*  ON THE SAME FRAME: it came up two tenths of a second late and stands
        still two tenths late, so it holds where the film would have - where a
        change placed when asked would hold it two tenths short. */
    const auto plain = heldAt ("none");
    REQUIRE (plain > 0.5);
    CHECK (heldAt ("picture") == doctest::Approx (plain));
}

TEST_CASE ("video: a movie sought keeps its sound or its picture held back by the same delay (namespace draft 70, AOT)")
{
    //  How far the sound's relaunch lands after the picture's step to the sought second.
    const auto lagAfterSeek = [] (const char* delay)
    {
        const std::map<std::string, double> lengths { { "clip.mov", 20.0 }, { "clip (sound).wav", 20.0 } };
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);
        makeLockedMovie (rig, delay, "100");

        rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
        audio.completeArms (rig.engine);
        rig.ticks (6);
        REQUIRE (audio.launches.size() == 1);

        const auto movieId = rig.runOf ("VD000060")->id;
        REQUIRE (rig.submitAndTick ("run.seek", { osc::Value::string (movieId), osc::Value::float64 (7.0) }).applied == 1);
        audio.completeArms (rig.engine);
        rig.ticks (6);
        REQUIRE (audio.launches.size() == 2);

        //  The picture's step onto seven seconds: the last time point there.
        std::int64_t step = -1;

        for (const auto& point : rig.sink.geometry[movieId][video::Property::time])
            if (std::abs (point.value - 7.0) < 1.0e-9)
                step = point.sample;

        REQUIRE (step >= 0);
        return audio.launches.back().second - step;
    };

    CHECK (lagAfterSeek ("none") == 0);
    CHECK (lagAfterSeek ("sound") == 4800);
    CHECK (lagAfterSeek ("picture") == -4800);
}

/*  A FINISHED CONVERSION WITH ITS SOUND (namespace draft 37.5, WJ): a media
    cue after each movie on the sound's file, locked to it, routed - one edit
    with the movie's, its identifiers on the record; and done again, the same
    cue pointed at the new file rather than a second one made. */
/*  A MEASUREMENT, NOT A CHECK (namespace draft §165): a movie converted
    careful and fast, while a thread standing in for the window - woken every
    16 ms, 3 ms of work, at the priority the window has - says how late it
    ran. Only with WFG_CONVERT_BENCH naming a movie. */
TEST_CASE ("video: bench - a conversion beside a window that must stay quick (WFG_CONVERT_BENCH)")
{
    const auto movie = juce::SystemStats::getEnvironmentVariable ("WFG_CONVERT_BENCH", {});

    if (movie.isEmpty() || ! video::ffmpeg::find().found())
        return;

    const auto folder = juce::File::createTempFile ("convert-bench");
    REQUIRE (folder.createDirectory());

    for (const auto fast : { false, true })
    {
        std::atomic<bool> done { false };
        std::vector<double> late;

        std::thread window ([&done, &late]
        {
            using clock = std::chrono::steady_clock;
            auto next = clock::now();
            volatile double sink = 0.0;

            while (! done.load())
            {
                next += std::chrono::milliseconds (16);
                std::this_thread::sleep_until (next);
                const auto workEnd = clock::now() + std::chrono::milliseconds (3);

                while (clock::now() < workEnd)
                    sink = sink + 1.0;

                late.push_back (std::chrono::duration<double, std::milli> (clock::now() - next).count() - 3.0);
            }
        });

        video::ConversionRequest request;
        request.id = fast ? "fast" : "careful";
        request.source = movie.toStdString();
        request.target = folder.getChildFile (request.id + ".mov").getFullPathName().toStdString();
        request.fast = fast;

        std::string why;
        const auto begun = std::chrono::steady_clock::now();
        const auto converted = video::convertMovie (request, why);
        const auto seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - begun).count();
        done = true;
        window.join();
        REQUIRE_MESSAGE (converted, why);

        video::movie::MovieFile made;
        REQUIRE (made.open (request.target, why));
        std::sort (late.begin(), late.end());
        const auto at = [&late] (double share) { return late[static_cast<std::size_t> (share * static_cast<double> (late.size() - 1))]; };

        MESSAGE ((fast ? "fast:    " : "careful: ") << made.info().frames.size() << " frames in " << seconds << " s = "
                 << static_cast<double> (made.info().frames.size()) / seconds << " fps; the window late by median "
                 << at (0.5) << " ms, 95% " << at (0.95) << " ms, 99% " << at (0.99) << " ms, worst " << late.back() << " ms");
    }

    folder.deleteRecursively();
}

TEST_CASE ("video: a conversion with its sound makes the movie's sound a locked cue after it")
{
    Rig rig;
    video::registerConversionCommands (rig.engine.commands(), rig.document, nullptr);

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/source"), text ("movie") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/file"), text ("clip.mp4") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/startOffset"), text ("12") }));

    const auto outcome = rig.apply ("media.converted", { text ("clip.mp4"), text ("clip (Hap).mov"),
                                                         osc::Value::float64 (2.0), text ("clip (sound).wav"),
                                                         osc::Value::int32 (2) });
    REQUIRE (outcome.applied == 1);

    const auto members = [&rig]
    {
        std::vector<std::string> out;

        for (const auto& child : rig.document.findById ("VD000001"))
            out.push_back (child["id"].toString().toStdString());

        return out;
    };

    auto list = members();
    REQUIRE (list.size() == 3);
    CHECK (list[0] == "VD000002");
    const auto sound = list[1];
    CHECK (list[2] == "VD000003");

    CHECK (rig.at ("/godot/cue/" + sound + "/kind") == "media");
    CHECK (rig.at ("/godot/cue/" + sound + "/file") == "clip (sound).wav");
    CHECK (rig.at ("/godot/cue/" + sound + "/lockedTo") == "VD000002");
    CHECK (rig.at ("/godot/cue/" + sound + "/name") == "Blue wash (sound)");
    CHECK (rig.at ("/godot/cue/" + sound + "/startOffset") == "10");
    CHECK (rig.at ("/godot/cue/VD000002/file") == "clip (Hap).mov");

    bool routed = false;

    for (const auto& child : rig.document.findById (sound))
        routed = routed || child.hasType ("Route");

    CHECK (routed);

    /*  THE RECORD CARRIES WHAT IT MADE, which a replay re-supplies. */
    const auto logged = LogFile::parse (rig.engine.log().contents());
    REQUIRE_FALSE (logged.records.empty());
    const auto& last = logged.records.back();
    REQUIRE (last.args.size() == 6);
    CHECK (last.args[5].getString() == sound);

    /*  ONE UNDO: the movie as it was, and no sound cue. */
    REQUIRE (rig.applied ("undo"));
    CHECK (members().size() == 2);
    CHECK (rig.at ("/godot/cue/VD000002/file") == "clip.mp4");

    /*  THE SOUND ALONE, of a movie that stays as it is, made under the
        identifier a replay supplies. */
    REQUIRE (rig.applied ("media.converted", { text ("clip.mp4"), text (""), osc::Value::float64 (0.0),
                                               text ("clip (sound).wav"), osc::Value::int32 (1), text ("VD000099") }));
    CHECK (rig.at ("/godot/cue/VD000002/file") == "clip.mp4");
    CHECK (rig.at ("/godot/cue/VD000099/lockedTo") == "VD000002");
    CHECK (rig.at ("/godot/cue/VD000099/startOffset") == "12");

    /*  AGAIN: the sound it has is pointed at the new file. */
    REQUIRE (rig.applied ("media.converted", { text ("clip.mp4"), text (""), osc::Value::float64 (0.0),
                                               text ("clip (sound) 2.wav"), osc::Value::int32 (1) }));
    CHECK (members().size() == 3);
    CHECK (rig.at ("/godot/cue/VD000099/file") == "clip (sound) 2.wav");

    /*  ASKED FOR THE SOUND ALONE, nothing is converted - and with no sound
        asked, "none" means nothing and is refused. */
    CHECK (rig.applied ("media.convert", { text ("clip.mp4"), text ("whole"), text ("none"), osc::Value::boolean (true) }));
    CHECK_FALSE (rig.applied ("media.convert", { text ("clip.mp4"), text ("whole"), text ("none"), osc::Value::boolean (false) }));
}

/*  WHAT A CONVERSION MAKES, NAMED FROM ITS CAUSE (namespace draft §58, AFX,
    RD.2): each machine of a pair converts its own copy, so the sound's cue is
    named from the movie under the session's salt, and its route - which no
    record names - from the cue without the salt, so a replay handed the cue
    makes the same route. */
TEST_CASE ("video: a conversion's sound cue and route are named from the movie and the cue")
{
    /*  Names of their own, as serve's Runner has: they must outlive the
        registry that holds the handler. */
    auto ids = doc::IdRegistry::withSeed (7);
    cue::RunTable noRuns;
    std::vector<std::unique_ptr<cue::RunNames>> kept;

    const auto convert = [&] (Rig& rig, std::uint64_t salt, std::vector<osc::Value> made)
    {
        kept.push_back (std::make_unique<cue::RunNames> (noRuns, ids));
        kept.back()->setSalt (salt);
        video::registerConversionCommands (rig.engine.commands(), rig.document, nullptr, kept.back().get());

        REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/source"), text ("movie") }));
        REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/file"), text ("clip.mp4") }));

        std::vector<osc::Value> args { text ("clip.mp4"), text (""), osc::Value::float64 (0.0),
                                       text ("clip (sound).wav"), osc::Value::int32 (2) };
        args.insert (args.end(), made.begin(), made.end());
        REQUIRE (rig.applied ("media.converted", args));

        std::string sound, route;

        for (const auto& child : rig.document.findById ("VD000001"))
            if (child.hasType ("Media"))
                sound = child["id"].toString().toStdString();

        for (const auto& child : rig.document.findById (sound))
            if (child.hasType ("Route"))
                route = child["id"].toString().toStdString();

        return std::pair<std::string, std::string> { sound, route };
    };

    Rig one, two, three;
    const auto first = convert (one, 1234, {});
    const auto second = convert (two, 1234, {});
    const auto other = convert (three, 4321, {});

    CHECK (first.first == cue::RunNames::candidate (1234, "sound:VD000002", "cue", 0, 0));
    CHECK (first.second == cue::RunNames::candidate (0, first.first, "route", 0, 0));
    CHECK (first == second);
    CHECK (other.first != first.first);

    //  A replay hands the cue in, under whatever salt: the same route.
    Rig replayed;
    const auto again = convert (replayed, 999, { text (first.first) });
    CHECK (again == first);
}

/*  THE WINDOW'S SIDE (namespace draft 37.6, F.4): the conversions as the
    readout says them and the sentence each change is worth; a sound's lock as
    a menu of the show's movies, and the rows the movie leads drawn, not typed. */
TEST_CASE ("video: + media's chooser offers pictures and movies beside the sounds (§137)")
{
    /*  A friend of the author's, 2026-11-20: a PNG could not be picked - the
        chooser offered the sounds alone, though the import makes a video cue of
        a picture as a drop does. Every picture and movie the cue reads is offered. */
    const std::string audio = "*.wav;*.aiff";
    const auto offered = client::model::newCueWildcard (audio);

    CHECK (offered.rfind (audio + ";", 0) == 0);

    for (const auto* wanted : { "*.png", "*.jpg", "*.jpeg", "*.gif", "*.mov", "*.mp4" })
    {
        INFO (wanted);
        CHECK (offered.find (wanted) != std::string::npos);
    }

    //  With no sound readers at all, the pictures still, and no stray separator.
    CHECK (client::model::newCueWildcard ({}) == client::model::pictureWildcard());
}

TEST_CASE ("video: a first launch offers FFmpeg once, a first install only, and not before the engine has looked (§166)")
{
    namespace model = client::model;
    using model::LaunchOffer;

    model::LaunchState first;
    first.remembers = true;
    first.canDownload = true;

    /*  A FIRST INSTALL WITH NO FFMPEG: not on the first pass - an empty answer
        there is no answer - and then asked. */
    CHECK (model::ffmpegOfferAtLaunch (first) == LaunchOffer::wait);
    first.secondsUp = 1.9;
    CHECK (model::ffmpegOfferAtLaunch (first) == LaunchOffer::wait);
    first.secondsUp = 2.0;
    CHECK (model::ffmpegOfferAtLaunch (first) == LaunchOffer::ask);

    /*  AND NEVER: a launch with nowhere to remember that it asked - a test's,
        a driver's - one that asked here before, somebody already at work,
        a machine with no build to download, FFmpeg here or on its way. */
    const auto never = [&first] (void (*change) (model::LaunchState&))
    {
        auto launch = first;
        change (launch);
        return model::ffmpegOfferAtLaunch (launch) == LaunchOffer::never;
    };

    CHECK (never ([] (model::LaunchState& launch) { launch.remembers = false; }));
    CHECK (never ([] (model::LaunchState& launch) { launch.askedBefore = true; }));
    CHECK (never ([] (model::LaunchState& launch) { launch.showRemembered = true; }));
    CHECK (never ([] (model::LaunchState& launch) { launch.canDownload = false; }));
    CHECK (never ([] (model::LaunchState& launch) { launch.ffmpegHere = true; }));
    CHECK (never ([] (model::LaunchState& launch) { launch.installing = true; }));

    //  Found while it waited: nothing to ask.
    auto found = first;
    found.secondsUp = 0.5;
    found.ffmpegHere = true;
    CHECK (model::ffmpegOfferAtLaunch (found) == LaunchOffer::never);
}

TEST_CASE ("video: the window reads the conversions, and a sound's lock as a menu of movies")
{
    CHECK (client::model::isMovieFile ("clip.MP4"));
    CHECK (client::model::isMovieFile ("show/clip.mov"));
    CHECK_FALSE (client::model::isMovieFile ("clip.wav"));

    client::model::ConversionRow running { "clip.mp4", "converting", 42, {} };
    CHECK (client::model::conversionNews (nullptr, running) == "Converting clip.mp4 to HAP: 42 %.");

    auto later = running;
    later.percent = 47;
    CHECK (client::model::conversionNews (&running, later).empty());
    later.percent = 51;
    CHECK_FALSE (client::model::conversionNews (&running, later).empty());

    client::model::FfmpegInstallRow idle, fetching { "downloading", 34, {}, "github.com" };
    CHECK (client::model::installNews (idle, fetching) == "Downloading FFmpeg from github.com: 34 %.");
    CHECK (client::model::installNews (fetching, fetching).empty());
    CHECK (fetching.running());
    client::model::FfmpegInstallRow ready { "done", 100, {}, "github.com" };
    CHECK (client::model::installNews (fetching, ready) == "FFmpeg is ready: movies can be converted to HAP and previewed.");

    client::model::ConversionRow failed { "clip.mp4", "failed", 0, "Invalid data found" };
    CHECK (client::model::conversionNews (&running, failed) == "clip.mp4 could not be converted to HAP: Invalid data found.");
    CHECK (client::model::conversionNews (&failed, failed).empty());

    Rig rig;

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/source"), text ("movie") }));
    REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (1), text ("media"),
                                          text ("Clip sound"), text ("VD000040") }));

    const auto lockOf = [&rig]
    {
        rig.parameters.markStale();
        rig.snapshot = rig.parameters.publish (rig.tick, rig.state);
        const auto panel = client::model::inspect (*rig.snapshot, "VD000040");
        std::vector<client::model::Field> fields;

        for (const auto& block : panel.blocks)
            for (const auto& field : block.fields)
                fields.push_back (field);

        return fields;
    };

    const auto find = [] (const std::vector<client::model::Field>& fields, const std::string& name)
    {
        for (const auto& field : fields)
            if (field.name == name)
                return field;

        return client::model::Field {};
    };

    auto fields = lockOf();
    auto lock = find (fields, "lockedTo");
    CHECK (lock.label == "locked to movie");
    CHECK (lock.control == client::model::Control::movieRef);
    REQUIRE (lock.choices.size() == 2);
    CHECK (lock.choices[0].first.empty());
    CHECK (lock.choices[1].first == "VD000002");
    CHECK (find (fields, "startOffset").writable);

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/lockedTo"), text ("VD000002") }));
    fields = lockOf();
    CHECK_FALSE (find (fields, "startOffset").writable);
    CHECK_FALSE (find (fields, "rate").writable);
    CHECK (find (fields, "level").writable);
}

/*  THE DUAL CUE (namespace draft 37.5, WM): the cue list draws a movie and the
    sound locked to it as one cue of two lines - the sound's row marked as the
    movie's second line, the movie's as having one, and the sound no place to
    park. Moved away from its movie, it is a locked sound on a line of its own. */
TEST_CASE ("video: the cue list draws a movie and its locked sound as one cue of two lines")
{
    Rig rig;

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/source"), text ("movie") }));
    REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (1), text ("media"),
                                          text ("Clip sound"), text ("VD000040") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/lockedTo"), text ("VD000002") }));

    rig.parameters.markStale();
    rig.snapshot = rig.parameters.publish (rig.tick, rig.state);

    client::model::ShowModel show;
    show.refresh (*rig.snapshot, "VD000001");

    const auto cueRows = [&show]
    {
        std::vector<client::model::Row> out;

        for (const auto& row : show.rows())
            if (row.rowKind == client::model::RowKind::cue)
                out.push_back (row);

        return out;
    };

    const auto rows = cueRows();
    REQUIRE (rows.size() == 3);
    CHECK (rows[0].soundBelow);
    CHECK (rows[1].soundOfAbove);
    CHECK (rows[1].followsMovie);
    CHECK_FALSE (rows[1].mayPark());
    CHECK (rows[0].mayPark());

    REQUIRE (rig.applied ("object.move", { text ("VD000040"), text ("VD000001"), osc::Value::int32 (3) }));
    rig.parameters.markStale();
    rig.snapshot = rig.parameters.publish (rig.tick, rig.state);
    show = client::model::ShowModel {};
    show.refresh (*rig.snapshot, "VD000001");

    const auto moved = cueRows();
    REQUIRE (moved.size() == 3);
    CHECK_FALSE (moved[0].soundBelow);
    CHECK (moved[2].followsMovie);
    CHECK_FALSE (moved[2].soundOfAbove);
}

TEST_CASE ("video: a movie moved takes the sound locked to it along, in one edit")
{
    Rig rig;

    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000002/source"), text ("movie") }));
    REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (1), text ("media"),
                                          text ("Clip sound"), text ("VD000040") }));
    REQUIRE (rig.applied ("node.set", { text ("/godot/cue/VD000040/lockedTo"), text ("VD000002") }));

    const auto order = [&rig]
    {
        std::vector<std::string> out;

        for (const auto& child : rig.document.findById ("VD000001"))
            out.push_back (child["id"].toString().toStdString());

        return out;
    };

    REQUIRE (order() == std::vector<std::string> { "VD000002", "VD000040", "VD000003" });

    //  Later in the list: the sound comes too, straight after it.
    REQUIRE (rig.applied ("object.move", { text ("VD000002"), text ("VD000001"), osc::Value::int32 (3) }));
    CHECK (order() == std::vector<std::string> { "VD000003", "VD000002", "VD000040" });

    //  And back to the top, the same.
    REQUIRE (rig.applied ("object.move", { text ("VD000002"), text ("VD000001"), osc::Value::int32 (0) }));
    CHECK (order() == std::vector<std::string> { "VD000002", "VD000040", "VD000003" });

    //  One undo, one move undone - both rows.
    REQUIRE (rig.applied ("undo"));
    CHECK (order() == std::vector<std::string> { "VD000003", "VD000002", "VD000040" });

    //  Into a group: both go in.
    REQUIRE (rig.applied ("cue.create", { text ("VD000001"), osc::Value::int32 (0), text ("group"),
                                          text ("Scene"), text ("VD000050") }));
    REQUIRE (rig.applied ("object.move", { text ("VD000002"), text ("VD000050"), osc::Value::int32 (0) }));

    std::vector<std::string> inside;

    for (const auto& child : rig.document.findById ("VD000050"))
        inside.push_back (child["id"].toString().toStdString());

    CHECK (inside == std::vector<std::string> { "VD000002", "VD000040" });
}

//==============================================================================
TEST_CASE ("video: a canvas's level and its DCA take the whole picture towards black")
{
    /*  Namespace draft §38, WT: a canvas's level, times what its DCA leaves
        along the fader's travel (the picture's law, 37.5 WE), handed to the
        video side on the tick one moves; the region carries it to the
        renderer by the canvas's name; and the composite is taken down once,
        towards black, never layer by layer. */
    VideoRig rig;
    cue::DcaTable dcas;
    rig.runner.setDcas (&dcas);

    rig.tickOnce();
    REQUIRE (! rig.sink.canvasLevelsSent.empty());
    CHECK (rig.sink.canvasLevelsSent.back() == std::vector<std::pair<std::string, double>> { { "VD000011", 1.0 } });

    const auto sentBefore = rig.sink.canvasLevelsSent.size();
    rig.tickOnce();
    CHECK (rig.sink.canvasLevelsSent.size() == sentBefore);      // nothing moved, nothing sent

    REQUIRE (rig.document.setAttribute ("/godot/canvas/VD000011/level", "50").ok);
    rig.tickOnce();
    REQUIRE (rig.sink.canvasLevelsSent.size() == sentBefore + 1);
    CHECK (rig.sink.canvasLevelsSent.back()[0].second == doctest::Approx (0.5));

    const auto dca = rig.document.createDca ("Pictures").id;
    REQUIRE (rig.document.setAttribute ("/godot/canvas/VD000011/dca", dca).ok);
    dcas.set (dca, -6.0);
    rig.tickOnce();
    CHECK (rig.sink.canvasLevelsSent.back()[0].second == doctest::Approx (0.5 * video::opacityForTrim (-6.0)));

    /*  ITS CURVE (§109, BBK) bends the DCA's factor as a mark's does: fast at
        first above nought, slowly below; the level still multiplies it. */
    REQUIRE (rig.document.setAttribute ("/godot/canvas/VD000011/dcaCurve", "100").ok);
    rig.tickOnce();
    CHECK (rig.sink.canvasLevelsSent.back()[0].second
           == doctest::Approx (0.5 * video::shapedOpacity (video::opacityForTrim (-6.0), 100.0)));
    CHECK (rig.sink.canvasLevelsSent.back()[0].second > 0.5 * video::opacityForTrim (-6.0));

    REQUIRE (rig.document.setAttribute ("/godot/canvas/VD000011/dcaCurve", "-100").ok);
    rig.tickOnce();
    CHECK (rig.sink.canvasLevelsSent.back()[0].second
           == doctest::Approx (0.5 * video::shapedOpacity (video::opacityForTrim (-6.0), -100.0)));
    CHECK (rig.sink.canvasLevelsSent.back()[0].second < 0.5 * video::opacityForTrim (-6.0));

    dcas.set (dca, -120.0);
    rig.tickOnce();
    CHECK (rig.sink.canvasLevelsSent.back()[0].second == doctest::Approx (0.0));

    //  With no DCA the curve shapes nothing.
    REQUIRE (rig.document.setAttribute ("/godot/canvas/VD000011/dca", "").ok);
    rig.tickOnce();
    CHECK (rig.sink.canvasLevelsSent.back()[0].second == doctest::Approx (0.5));

    /*  THE COMPOSITE, each channel towards black. */
    CHECK (video::scaledColour (0xFF8040u, 1.0) == 0xFF8040u);
    CHECK (video::scaledColour (0xFF8040u, 0.5) == 0x804020u);
    CHECK (video::scaledColour (0xFF8040u, 0.0) == 0u);
}

//==============================================================================
TEST_CASE ("video: what a picture shows, as one colour - its average, its opacity in it")
{
    /*  Namespace draft §38, WR: a DCA strip's ring shows its pictures by
        their average tint, the opacity already in it, read through the
        compositor from the pictures the renderer holds. */
    video::region::LayerReading fill;
    fill.source = video::region::Source::fill;
    fill.paint = 0x2040A0u;
    fill.rings[static_cast<int> (video::Property::opacity)].count = 1;
    fill.rings[static_cast<int> (video::Property::opacity)].points[0] = { 0, 1.0 };

    const std::vector<const video::region::LayerReading*> alone { &fill };
    CHECK (video::tintOf (alone, 100, 1920.0, 1080.0, nullptr) == 0x2040A0u);

    //  Half see-through over black: half as bright.
    fill.rings[static_cast<int> (video::Property::opacity)].points[0] = { 0, 0.5 };
    CHECK (video::tintOf (alone, 100, 1920.0, 1080.0, nullptr) == 0x102050u);

    //  Gone: black.
    fill.removeAt = 50;
    CHECK (video::tintOf (alone, 100, 1920.0, 1080.0, nullptr) == 0u);

    CHECK (video::tintText (0x2040A0u) == "#2040A0");
    CHECK (video::tintText (0u) == "#000000");
}

//==============================================================================
/*  NAMESPACE DRAFT §41 (WX): a movie below nought plays backwards, and a Range
    can bounce, as a sound's can. */
TEST_CASE ("video: a movie at a negative speed plays its piece from the file's end back to its start offset, and ends there (§41)")
{
    VideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 2.0 } };
    rig.runner.setMediaDurations (&lengths);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov"),
                                                osc::Value::string ("rate"), osc::Value::string ("-2"),
                                                osc::Value::string ("startOffset"), osc::Value::string ("0.5") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
    rig.ticks (3);

    const auto* run = rig.runOf ("VD000060");
    REQUIRE (run != nullptr);
    const auto id = run->id;
    const auto& times = rig.sink.geometry[id][video::Property::time];
    REQUIRE_FALSE (times.empty());
    CHECK (times.front().value == doctest::Approx (2.0));

    rig.ticks (60);
    CHECK (rig.runs.find (id)->isFinished());
    CHECK (times.back().value == doctest::Approx (0.5));

    for (std::size_t n = 1; n < times.size(); ++n)
        CHECK (times[n].value <= times[n - 1].value);

    //  1.5 seconds of the file at twice the speed, backwards: 0.75 s.
    REQUIRE (rig.sink.removed.size() == 1);
    const auto playedFor = static_cast<double> (rig.sink.removed.front().second - times.front().sample) / 48000.0;
    CHECK (playedFor == doctest::Approx (0.75).epsilon (0.05));
}

TEST_CASE ("video: a movie's Range that bounces goes out and back, a pass each way, with no step (§41)")
{
    VideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 2.0 } };
    rig.runner.setMediaDurations (&lengths);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov"),
                                                osc::Value::string ("rate"), osc::Value::string ("2") }).applied >= 1);

    //  0.5 to 1.5, four passes: out, back, out, back - and it ends at 0.5.
    const auto range = rig.document.createRange ("VD000060", 0.5, 1.5);
    REQUIRE (range.ok);
    REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/loops", "4").ok);
    REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/pingPong", "true").ok);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
    rig.ticks (3);

    const auto* run = rig.runOf ("VD000060");
    REQUIRE (run != nullptr);
    const auto id = run->id;
    const auto& times = rig.sink.geometry[id][video::Property::time];

    rig.ticks (150);
    CHECK (rig.runs.find (id)->isFinished());
    REQUIRE (times.size() > 4);
    CHECK (times.back().value == doctest::Approx (0.5));

    int turns = 0;
    int heading = 0;

    for (std::size_t n = 1; n < times.size(); ++n)
    {
        //  Never a step: no two points on one sample at different places.
        if (times[n].sample == times[n - 1].sample)
            CHECK (times[n].value == doctest::Approx (times[n - 1].value));

        CHECK (times[n].value >= 0.5 - 1.0e-9);
        CHECK (times[n].value <= 1.5 + 1.0e-9);

        const auto way = times[n].value > times[n - 1].value + 1.0e-9 ? 1 : times[n].value < times[n - 1].value - 1.0e-9 ? -1 : 0;

        if (way != 0 && heading != 0 && way != heading)
            ++turns;

        if (way != 0)
            heading = way;
    }

    CHECK (turns == 3);

    //  Four seconds of the file at twice the speed: two.
    REQUIRE (rig.sink.removed.size() == 1);
    const auto playedFor = static_cast<double> (rig.sink.removed.front().second - times.front().sample) / 48000.0;
    CHECK (playedFor == doctest::Approx (2.0).epsilon (0.05));
}

//==============================================================================
/*  A MOVIE'S STRIP (namespace draft §47, AAC): sought as a sound is, and its
    run reading where it is in the file. */
TEST_CASE ("video: a movie sought lands where its Ranges say, and steps its playhead there (§47)")
{
    VideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 2.0 } };
    rig.runner.setMediaDurations (&lengths);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov") }).applied >= 1);

    const auto first = rig.document.createRange ("VD000060", 0.2, 1.2);
    REQUIRE (first.ok);
    REQUIRE (rig.document.setAttribute ("/godot/range/" + first.id + "/loops", "0").ok);    // for ever
    REQUIRE (rig.document.createRange ("VD000060", 1.5, 1.9).ok);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
    rig.ticks (3);

    const auto* run = rig.runOf ("VD000060");
    REQUIRE (run != nullptr);
    const auto id = run->id;
    const auto& times = rig.sink.geometry[id][video::Property::time];
    REQUIRE_FALSE (times.empty());

    const auto lastStepTo = [&times]
    {
        for (auto n = times.size(); n-- > 1;)
            if (times[n].sample == times[n - 1].sample)
                return times[n].value;

        return -1.0;
    };

    //  Inside a range: there.
    CHECK (rig.submitAndTick ("run.seek", { osc::Value::string (id), osc::Value::float64 (0.9) }).applied == 1);
    CHECK (lastStepTo() == doctest::Approx (0.9));

    //  In the gap between them: the next range's in point.
    rig.submitAndTick ("run.seek", { osc::Value::string (id), osc::Value::float64 (1.3) });
    CHECK (lastStepTo() == doctest::Approx (1.5));

    //  Past the last out point: a hair inside it, never the top of the file.
    rig.submitAndTick ("run.seek", { osc::Value::string (id), osc::Value::float64 (5.0) });
    CHECK (lastStepTo() == doctest::Approx (1.899));
    CHECK_FALSE (rig.runs.find (id)->isFinished());

    //  And it plays on from there to the last range's end, and ends.
    rig.ticks (20);
    CHECK (rig.runs.find (id)->isFinished());
    CHECK (times.back().value == doctest::Approx (1.9));
}

TEST_CASE ("video: a movie's run reads the file's second, at its speed from its offset, not the seconds since its GO (§47)")
{
    VideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 20.0 } };
    rig.runner.setMediaDurations (&lengths);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov"),
                                                osc::Value::string ("rate"), osc::Value::string ("2"),
                                                osc::Value::string ("startOffset"), osc::Value::string ("5") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
    rig.ticks (25);

    const auto* run = rig.runOf ("VD000060");
    REQUIRE (run != nullptr);

    /*  HALF A SECOND SINCE ITS GO, less the horizon it came up on, at double
        speed from five seconds: a little under six - where seconds since the
        GO would read half a second. */
    CHECK (run->position > 5.6);
    CHECK (run->position < 6.0);
    CHECK (run->rateNow == doctest::Approx (2.0));

    //  Sought, it reads from there.
    const auto id = run->id;
    rig.submitAndTick ("run.seek", { osc::Value::string (id), osc::Value::float64 (12.0) });
    rig.ticks (10);
    CHECK (rig.runs.find (id)->position >= 12.0);
    CHECK (rig.runs.find (id)->position < 12.4);
}

TEST_CASE ("video: a movie sought takes its locked sound to the same second, and a fill has no second to go to (§47)")
{
    VideoRig rig;

    const std::map<std::string, double> lengths { { "clip.mov", 20.0 }, { "clip (sound).wav", 20.0 } };
    rig.runner.setMediaDurations (&lengths);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("video"), osc::Value::string ("Clip"),
                                                osc::Value::string ("VD000060"),
                                                osc::Value::string ("source"), osc::Value::string ("movie"),
                                                osc::Value::string ("canvas"), osc::Value::string ("VD000011"),
                                                osc::Value::string ("file"), osc::Value::string ("clip.mov") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (1),
                                                osc::Value::string ("media"), osc::Value::string ("Clip sound"),
                                                osc::Value::string ("VD000061"),
                                                osc::Value::string ("file"), osc::Value::string ("clip (sound).wav") }).applied >= 1);
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000061/lockedTo", "VD000060").ok);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000060") });
    rig.ticks (3);

    const auto* movie = rig.runOf ("VD000060");
    const auto* sound = rig.runOf ("VD000061");
    REQUIRE (movie != nullptr);
    REQUIRE (sound != nullptr);
    const auto movieId = movie->id;
    const auto soundId = sound->id;

    CHECK (rig.submitAndTick ("run.seek", { osc::Value::string (movieId), osc::Value::float64 (7.0) }).applied == 1);

    const auto* sought = rig.runs.find (soundId);
    REQUIRE (sought != nullptr);
    CHECK (sought->startOffset == doctest::Approx (7.0));
    CHECK (sought->position == doctest::Approx (7.0));
    CHECK (rig.sink.geometry[movieId][video::Property::time].back().value == doctest::Approx (7.0));

    //  A fill, up and running, is refused: there is no second of it to go to.
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (2);
    const auto* fill = rig.runOf ("VD000002");
    REQUIRE (fill != nullptr);
    const auto refused = rig.submitAndTick ("run.seek", { osc::Value::string (fill->id), osc::Value::float64 (1.0) });
    CHECK (refused.applied == 0);
    CHECK (refused.rejected == 1);
}

//==============================================================================
/*  A PLAYING PICTURE FOLLOWS ITS EDITS (namespace draft §47, AAE). */
TEST_CASE ("video: a playing picture's colour and curves edited are restated on its layer, which does not come up again (§47)")
{
    VideoRig rig;

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (60);

    const auto id = rig.runOf ("VD000002")->id;
    REQUIRE (rig.sink.shown.size() == 1);
    const auto pointsBefore = rig.sink.points[id].size();

    REQUIRE (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/paint"),
                                              osc::Value::string ("#FF0000") }).applied == 1);
    rig.ticks (2);

    REQUIRE (rig.sink.restated.size() == 1);
    CHECK (rig.sink.restated.back().id == id);
    CHECK (rig.sink.restated.back().paint == 0xFF0000u);
    CHECK (rig.sink.shown.size() == 1);
    CHECK (rig.sink.points[id].size() == pointsBefore);      // its fade-in left as it was

    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000002/curveRed", "0 0 1 0.5").ok);
    rig.ticks (2);

    REQUIRE (rig.sink.restated.size() == 2);
    CHECK (rig.sink.restated.back().grade.hasCurves);
    CHECK (rig.sink.restated.back().grade.tables[0][255] == 128);

    //  A tick with nothing edited restates nothing.
    rig.ticks (5);
    CHECK (rig.sink.restated.size() == 2);
}

TEST_CASE ("video: a playing picture moved by hand steps there, waits for a fade moving it, and steps from where the fade left it (§47)")
{
    VideoRig rig;

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (2),
                                                osc::Value::string ("fade"), osc::Value::string ("Drift"),
                                                osc::Value::string ("VD000050"),
                                                osc::Value::string ("target"), osc::Value::string ("VD000002"),
                                                osc::Value::string ("duration"), osc::Value::string ("1"),
                                                osc::Value::string ("video"),
                                                osc::Value::string ("offsetX:10") }).applied >= 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (60);
    const auto id = rig.runOf ("VD000002")->id;

    //  Never moved: the layer's own number.
    rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/offsetX"), osc::Value::float64 (25.0) });
    rig.ticks (2);
    REQUIRE_FALSE (rig.sink.restated.empty());
    CHECK (rig.sink.restated.back().offsetX == doctest::Approx (25.0));
    CHECK (rig.sink.geometry[id][video::Property::offsetX].empty());

    //  A fade on it: an edit meanwhile waits.
    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000050") });
    rig.ticks (10);
    rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/offsetX"), osc::Value::float64 (40.0) });
    rig.ticks (5);

    const auto& offsets = rig.sink.geometry[id][video::Property::offsetX];
    REQUIRE_FALSE (offsets.empty());

    for (const auto& point : offsets)
        CHECK (point.value <= 25.0 + 1.0e-9);       // from 25 toward 10, never 40

    //  The fade lets go at ten, and the edit lands: a step from there.
    rig.ticks (70);
    REQUIRE (offsets.size() >= 2);
    CHECK (offsets.back().value == doctest::Approx (40.0));
    CHECK (offsets[offsets.size() - 2].value == doctest::Approx (10.0));
    CHECK (offsets.back().sample == offsets[offsets.size() - 2].sample);

    //  And the opacity, which always has points: a step a horizon ahead.
    rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/opacity"), osc::Value::float64 (50.0) });
    rig.ticks (2);
    const auto& opacity = rig.sink.points[id];
    REQUIRE (opacity.size() >= 2);
    CHECK (opacity.back().value == doctest::Approx (0.5));
    CHECK (opacity[opacity.size() - 2].value == doctest::Approx (1.0));
    CHECK (opacity.back().sample == opacity[opacity.size() - 2].sample);
}

TEST_CASE ("video: under the lock a playing picture is not edited, so nothing moves (§47)")
{
    VideoRig rig;

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (60);

    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
    rig.ticks (2);

    const auto refused = rig.submitAndTick ("node.set", { osc::Value::string ("/godot/cue/VD000002/paint"),
                                                          osc::Value::string ("#00FF00") });
    CHECK (refused.applied == 0);
    rig.ticks (3);
    CHECK (rig.sink.restated.empty());
}

//==============================================================================
/*  A MOVIE BEING EDITED (namespace draft §55.5, ADV): what GO brings up is the
    render of its sections, as a sound's arm plays its render; none yet and the
    run fails as `rendering`, the read-ahead naming the render once it lands;
    frozen, the bounce. */

TEST_CASE ("video: a movie being edited is read ahead and shown from its render, fails as rendering without one, and plays its bounce frozen (§55.5)")
{
    VideoRig rig;

    std::map<std::string, double> lengths { { "clip.mov", 30.0 } };
    std::shared_ptr<const audio::EditRenders> renders;
    rig.runner.setMediaDurations (&lengths);
    rig.runner.setEditRenders ([&renders] { return renders; });

    const auto timeline = groupIn (rig, 0, "timeline");
    const auto movie = videoCueIn (rig, timeline, 0, "movie", "clip.mov");
    REQUIRE (rig.document.splitSection (movie, 10.0, 30.0, {}).ok);
    const auto sections = cue::sectionsIn (rig.document.findById (movie));
    REQUIRE (sections.size() == 2u);
    REQUIRE (rig.document.moveSection (sections[1].id, 0).ok);

    /*  NO RENDER YET: nothing is read ahead, and the entry says so. */
    standbyOn (rig, timeline);
    CHECK (rig.sink.preloads.empty());
    {
        const auto& ahead = rig.runner.listState().ahead();
        REQUIRE (ahead.size() == 1u);
        CHECK (ahead[0].cue == movie);
        CHECK (ahead[0].kind == "movie");
        CHECK (ahead[0].rendering);
        CHECK (ahead[0].path.empty());
        CHECK_FALSE (ahead[0].missing);
    }

    /*  GO: no layer, and the run fails as rendering. */
    rig.submitAndTick ("cue.fire", { osc::Value::string (movie) });
    rig.ticks (3);
    CHECK (rig.sink.shown.empty());
    REQUIRE (rig.runOf (movie) != nullptr);
    CHECK (rig.runOf (movie)->error == "rendering");

    /*  THE RENDER LANDS: read ahead under its own name, as long as the edit. */
    const auto landed = [&] (const std::string& file)
    {
        auto table = std::make_shared<audio::EditRenders>();
        audio::EditRender render;
        render.cue = movie;
        render.editText = cue::editTextOf (rig.document.findById (movie));
        render.file = file;
        render.state = audio::renderState::done;
        render.seconds = cue::editedLengthOf (rig.document.findById (movie)).value_or (0.0);
        (*table)[movie] = render;
        renders = table;
    };

    landed (".edits/clip-first.mov");
    rig.ticks (2);
    REQUIRE (namesOf (rig.sink.preloads) == std::vector<std::string> { "clip-first.mov" });
    CHECK (rig.sink.preloads[0].movie);
    CHECK_FALSE (rig.runner.listState().ahead()[0].rendering);

    /*  GO: the layer's file is the render's, and the job knows the edit's length. */
    rig.submitAndTick ("cue.fire", { osc::Value::string (movie) });
    rig.ticks (3);
    REQUIRE (rig.sink.shown.size() == 1u);
    CHECK (rig.sink.shown.front().file.find (".edits") != std::string::npos);
    CHECK (rig.sink.shown.front().file.find ("clip-first.mov") != std::string::npos);
    CHECK (rig.runOf (movie)->error.empty());

    /*  EDITED AGAIN: the old render is not the edit's any more, and the
        read-ahead waits for the new one. */
    REQUIRE (rig.document.splitSection (movie, 5.0, 30.0, {}).ok);
    rig.ticks (2);
    CHECK (rig.sink.preloads.empty());
    CHECK (rig.runner.listState().ahead()[0].rendering);

    landed (".edits/clip-second.mov");
    rig.ticks (2);
    REQUIRE (namesOf (rig.sink.preloads) == std::vector<std::string> { "clip-second.mov" });

    /*  FROZEN: the bounce, named as the file is. */
    REQUIRE (rig.document.freezeEdit (movie, "clip.mov", "clip (edit).mov").ok);
    rig.ticks (2);
    REQUIRE (namesOf (rig.sink.preloads) == std::vector<std::string> { "clip (edit).mov" });
    CHECK_FALSE (rig.runner.listState().ahead()[0].rendering);

    /*  UNFROZEN: the render it had, found again. */
    REQUIRE (rig.document.unfreezeEdit (movie).ok);
    rig.ticks (2);
    REQUIRE (namesOf (rig.sink.preloads) == std::vector<std::string> { "clip-second.mov" });
}

//==============================================================================
/*  A SEQUENCE'S JOIN ON PICTURES (namespace draft §69, AOA, GJ.6): the next
    picture dissolves in over the one before, held whole under it until it goes;
    an automatic sequence of movies placed on each one's end. */
namespace
{
    //  The DCA factor's points a picture was given, the dissolve's.
    std::vector<video::Point> dissolveOf (VideoRig& rig, const std::string& runId)
    {
        return rig.sink.geometry[runId][video::Property::dca];
    }
}

TEST_CASE ("video: a manual act's Crossfade dissolves the next picture in over the one before, which goes once it is covered")
{
    VideoRig rig;
    const auto act = groupIn (rig, 0, "sequence");
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + act + "/join", "crossfade").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + act + "/joinLength", "1").ok);

    const auto first = videoCueIn (rig, act, 0, "picture", "wash.png", "Wash");
    const auto second = videoCueIn (rig, act, 1, "picture", "wash.png", "Moon");

    standbyOn (rig, first);
    REQUIRE (rig.submitAndTick ("go").rejected == 0);
    rig.ticks (5);
    const auto firstRun = rig.runOf (first)->id;

    REQUIRE (rig.submitAndTick ("go").rejected == 0);
    rig.ticks (5);
    const auto* incoming = rig.runOf (second);
    REQUIRE (incoming != nullptr);
    const auto shown = incoming->shownAtSample;
    REQUIRE (shown > 0);

    //  From nothing where it came up, whole a second later.
    rig.ticks (60);
    const auto rise = dissolveOf (rig, incoming->id);
    REQUIRE (rise.size() >= 2u);
    CHECK (rise.front().sample == shown);
    CHECK (rise.front().value == doctest::Approx (0.0));
    CHECK (rise.back().value == doctest::Approx (1.0));
    CHECK (rise.back().sample >= shown + 48000);

    //  The one before held whole under it - no dissolve of its own - and gone once covered.
    for (const auto& point : dissolveOf (rig, firstRun))
        CHECK (point.value == doctest::Approx (1.0));

    CHECK (rig.runs.find (firstRun)->isFinished());
    CHECK_FALSE (rig.runs.find (incoming->id)->isFinished());
}

TEST_CASE ("video: an automatic Gapless sequence of movies places each on the end of the one before")
{
    VideoRig rig;
    const std::map<std::string, double> lengths { { "clip.mov", 2.0 } };
    rig.runner.setMediaDurations (&lengths);

    const auto chain = groupIn (rig, 0, "sequence");
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain + "/advance", "auto").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain + "/join", "gapless").ok);

    const auto first = videoCueIn (rig, chain, 0, "movie", "clip.mov", "Clip");
    const auto second = videoCueIn (rig, chain, 1, "movie", "clip.mov", "Next");

    REQUIRE (rig.submitAndTick ("cue.fire", { osc::Value::string (chain) }).rejected == 0);

    for (int n = 0; n < 400 && (rig.runOf (second) == nullptr || rig.runOf (second)->shownAtSample == 0); ++n)
        rig.tickOnce();

    REQUIRE (rig.runOf (second) != nullptr);
    CHECK (rig.runOf (second)->shownAtSample == rig.runOf (first)->shownAtSample + 2 * 48000);
}

TEST_CASE ("video: in an automatic Crossfade a movie that holds its last frame stays whole while the next comes up, where one that does not is faded (audit 2026-12-24, AG5)")
{
    /*  The author, 2026-12-24: "I would run both in on top of each other.
        Maybe in this case the litteral hold the last frame and trigger at the
        same time is correct. This could be a overleay with an animation beofre
        it or an underlaying image with B keyed". The first is put ABOVE the
        second, where nothing comes up on top of it and the join fades it. */
    for (const auto holds : { false, true })
    {
        CAPTURE (holds);
        VideoRig rig;
        const std::map<std::string, double> lengths { { "clip.mov", 2.0 } };
        rig.runner.setMediaDurations (&lengths);

        const auto chain = groupIn (rig, 0, "sequence");
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain + "/advance", "auto").ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain + "/join", "crossfade").ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain + "/joinLength", "1").ok);

        const auto first = videoCueIn (rig, chain, 0, "movie", "clip.mov", "Overlay");
        const auto second = videoCueIn (rig, chain, 1, "movie", "clip.mov", "Under");
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + first + "/layer", "2").ok);

        if (holds)
            REQUIRE (rig.document.setAttribute ("/godot/cue/" + first + "/holdLast", "true").ok);

        REQUIRE (rig.submitAndTick ("cue.fire", { osc::Value::string (chain) }).rejected == 0);

        for (int n = 0; n < 400 && (rig.runOf (second) == nullptr || rig.runOf (second)->shownAtSample == 0); ++n)
            rig.tickOnce();

        REQUIRE (rig.runOf (first) != nullptr);
        REQUIRE (rig.runOf (second) != nullptr);
        const auto firstRun = rig.runOf (first)->id;
        const auto secondRun = rig.runOf (second)->id;

        //  The next one a second before the first one's end, in both.
        CHECK (rig.runOf (second)->shownAtSample == rig.runOf (first)->shownAtSample + 48000);

        //  Past the crossfade and the first one's end, the second still playing.
        rig.ticks (75);

        auto lowest = 1.0;

        for (const auto& point : dissolveOf (rig, firstRun))
            lowest = std::min (lowest, point.value);

        if (holds)
        {
            CHECK (lowest == doctest::Approx (1.0));
            CHECK_FALSE (rig.runs.find (firstRun)->isFinished());
            CHECK (rig.sink.removed.empty());
        }
        else
        {
            CHECK (lowest < 0.1);
        }

        //  And the one coming in rises from nothing either way.
        const auto rise = dissolveOf (rig, secondRun);
        REQUIRE (rise.size() >= 2u);
        CHECK (rise.front().value == doctest::Approx (0.0));
        CHECK (rise.back().value == doctest::Approx (1.0));
    }
}

TEST_CASE ("video: a text cue of a family the show carries is drawn from its file, the face chosen by bold and italic, and drawn again when the fonts change (§62, AKZ)")
{
    VideoRig rig;
    const auto set = [&rig] (const char* row, osc::Value value)
    {
        return rig.submitAndTick ("node.set", { osc::Value::string (std::string ("/godot/cue/VD000002/") + row),
                                                std::move (value) }).applied;
    };

    REQUIRE (set ("source", osc::Value::string ("text")) == 1);
    REQUIRE (set ("words", osc::Value::string ("Act One")) == 1);
    REQUIRE (set ("font", osc::Value::string ("DejaVu Sans Mono")) == 1);
    REQUIRE (set ("bold", osc::Value::string ("true")) == 1);

    rig.submitAndTick ("cue.fire", { osc::Value::string ("VD000002") });
    rig.ticks (3);

    //  Nothing carried: the family by name, as before §62.
    REQUIRE (rig.sink.shown.size() == 1);
    CHECK (rig.sink.shown.front().text.fontFile.empty());

    test::fonts::Folder place;
    const auto show = place.file.getChildFile ("Show");
    const auto fonts = show.getChildFile ("fonts");
    fonts.createDirectory();
    REQUIRE (test::fonts::dejaVu ("DejaVuSansMono.ttf").copyFileTo (fonts.getChildFile ("DejaVuSansMono.ttf")));
    REQUIRE (test::fonts::dejaVu ("DejaVuSansMono-Bold.ttf").copyFileTo (fonts.getChildFile ("DejaVuSansMono-Bold.ttf")));

    //  Carried now: the bold face's own file, restated while it plays.
    rig.runner.setFonts (std::make_shared<const video::ShowFonts> (video::ShowFonts::scan (show)));
    rig.ticks (2);
    REQUIRE_FALSE (rig.sink.restated.empty());
    CHECK (juce::File (rig.sink.restated.back().text.fontFile) == fonts.getChildFile ("DejaVuSansMono-Bold.ttf"));
    CHECK_FALSE (rig.sink.restated.back().text.embolden);
    CHECK_FALSE (rig.sink.restated.back().text.slant);
    CHECK (rig.sink.shown.size() == 1);

    //  Italic asked of a family carried with none: the bold face, leaned by Go.dot.
    REQUIRE (set ("italic", osc::Value::string ("true")) == 1);
    rig.ticks (2);
    CHECK (juce::File (rig.sink.restated.back().text.fontFile) == fonts.getChildFile ("DejaVuSansMono-Bold.ttf"));
    CHECK (rig.sink.restated.back().text.slant);

    //  The fonts gone: by name again.
    rig.runner.setFonts (std::make_shared<const video::ShowFonts>());
    rig.ticks (2);
    CHECK (rig.sink.restated.back().text.fontFile.empty());
    CHECK_FALSE (rig.sink.restated.back().text.slant);
}

TEST_CASE ("video: the standby put back on a movie that plays arms its sound once that run ends, by Esc or its own end (namespace draft §89)")
{
    /*  The author, 2026-10-18: a movie "in the cuelist will read the first
        time around, but moving the pointer back on it will not get it to read
        reliably on cue". His log: the standby set on the movie while it
        played, Esc, GO - and the locked sound armed only at that GO, late. */
    const std::map<std::string, double> lengths { { "clip.mov", 600.0 }, { "clip (sound).wav", 600.0 } };
    LaunchingPlayer audio;
    VideoRig rig;
    rig.runner.setPlayer (&audio);
    rig.runner.setMediaDurations (&lengths);
    makeLockedMovie (rig, "none", "0");

    rig.submitAndTick ("list.focus", { osc::Value::string ("VD000001") });
    rig.submitAndTick ("standby.set", { osc::Value::string ("VD000060") });
    rig.ticks (2);
    REQUIRE (audio.arms.size() == 1);
    audio.completeArms (rig.engine);

    rig.submitAndTick ("go");
    rig.ticks (50);
    audio.now += 48000;

    //  Back on it while it plays: nothing armed yet - a second voice for a sound that sounds.
    rig.submitAndTick ("standby.set", { osc::Value::string ("VD000060") });
    rig.ticks (3);
    CHECK (audio.arms.empty());

    //  Esc: once the run has gone, its sound is armed again, ahead of the GO.
    rig.submitAndTick ("run.stopAll");
    rig.ticks (120);
    REQUIRE (audio.arms.size() == 1);
    const auto armedRun = audio.arms.front().runId;
    audio.completeArms (rig.engine);
    rig.ticks (2);

    //  And the GO takes that arm, as a first GO does.
    rig.submitAndTick ("go");
    rig.ticks (2);
    const auto* sound = rig.runOf ("VD000061");
    REQUIRE (sound != nullptr);
    CHECK (sound->id == armedRun);
    CHECK (audio.arms.empty());
}

TEST_CASE ("video: a sound at the standby while it plays is armed again when it ends by itself (namespace draft §89)")
{
    const std::map<std::string, double> lengths { { "tone.wav", 2.0 } };
    LaunchingPlayer audio;
    audio.soundLength = 48000;
    VideoRig rig;
    rig.runner.setPlayer (&audio);
    rig.runner.setMediaDurations (&lengths);

    REQUIRE (rig.submitAndTick ("cue.create", { osc::Value::string ("VD000001"), osc::Value::int32 (0),
                                                osc::Value::string ("media"), osc::Value::string ("Tone"),
                                                osc::Value::string ("VD000062"),
                                                osc::Value::string ("file"), osc::Value::string ("tone.wav") }).applied >= 1);

    rig.submitAndTick ("list.focus", { osc::Value::string ("VD000001") });
    rig.submitAndTick ("standby.set", { osc::Value::string ("VD000062") });
    rig.ticks (2);
    audio.completeArms (rig.engine);
    rig.submitAndTick ("go");
    rig.ticks (5);

    rig.submitAndTick ("standby.set", { osc::Value::string ("VD000062") });
    rig.ticks (3);
    CHECK (audio.arms.empty());

    //  Past its end: armed again, once.
    audio.now += 2 * 48000;
    rig.ticks (10);
    CHECK (audio.arms.size() == 1);
}

/*  A SCENE WITH A PICTURE, BEING FADED OUT, TAKEN BY SOMETHING ELSE (proofread
    2026-12-28, A4): the scene's own fade reported for the cue, and was the one
    taken; its pictures' fades end no cue. It ran until Esc. */
TEST_CASE ("video: a cue fading a scene out ends when the scene is taken from it, once its pictures are down (proofread 2026-12-28, A4)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto* how : { "the same cue again", "another fade", "a hard stop", "its level brought up" })
    {
        const auto word = std::string (how);
        CAPTURE (word);
        VideoRig rig;
        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                    str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("object.move", { str ("VD000002"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);
        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000070"), osc::Value::int32 (1), str ("video"), str ("Beside"), str ("VD000071"),
                                                    str ("source"), str ("fill"), str ("canvas"), str ("VD000011") }).applied >= 1);

        const auto fade = [&] (const char* id, const char* stops)
        {
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("fade"), str (""), str (id),
                                                        str ("stopWhenDone"), str (stops), str ("duration"), str ("4"),
                                                        str ("target"), str ("VD000070") }).applied >= 1);
        };

        fade ("VD000050", "true");
        fade ("VD000051", "true");
        fade ("VD000052", "false");

        rig.submitAndTick ("cue.fire", { str ("VD000070") });
        rig.ticks (80);
        REQUIRE (rig.runOf ("VD000002") != nullptr);
        rig.submitAndTick ("cue.fire", { str ("VD000050") });
        const auto first = rig.runOf ("VD000050")->id;
        rig.ticks (50);

        if (word == "a hard stop")
            rig.submitAndTick ("run.stop", { str (rig.runOf ("VD000070")->id) });
        else
            rig.submitAndTick ("cue.fire", { str (word == "another fade" ? "VD000051" : word == "its level brought up" ? "VD000052" : "VD000050") });

        //  Its pictures are still its to take down, where nothing else does.
        rig.ticks (20);

        if (word == "its level brought up")
        {
            REQUIRE (rig.runs.find (first) != nullptr);
            CHECK_FALSE (rig.runs.find (first)->isFinished());
        }

        rig.ticks (400);
        CHECK (rig.runOf ("VD000070")->isFinished());

        const auto records = LogFile::parse (rig.engine.log().contents()).records;

        for (const auto& run : rig.runs.all())
            if (run.cue == "VD000050" || run.cue == "VD000051" || run.cue == "VD000052")
            {
                CAPTURE (run.cue);
                CHECK (run.isFinished());
                CHECK (std::count_if (records.begin(), records.end(), [&run] (const LogRecord& record)
                                      { return record.command == "run.ended" && ! record.args.empty() && record.args[0].isString()
                                                 && record.args[0].getString() == run.id; }) == 1);
            }
    }
}

/*  A PICTURE HAD NO WAY TO BE SEATED (proofread 2026-12-28, A5): a scrub of its
    scene placed it as over, and a load on it. It has one since the second reading
    of that day, below. */
TEST_CASE ("video: a scene of pictures sought stays as it is, and one loaded part way comes up (proofread 2026-12-28, A5)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto* what : { "pictures", "pictures and an endless sound" })
        for (const auto loaded : { false, true })
        {
            CAPTURE (std::string (what));
            CAPTURE (loaded);
            const std::map<std::string, double> lengths { { "sea.wav", 30.0 } };
            LaunchingPlayer audio;
            VideoRig rig;
            rig.runner.setPlayer (&audio);
            rig.runner.setMediaDurations (&lengths);

            const auto run = [&] (int ticks)
            {
                for (int n = 0; n < ticks; ++n)
                {
                    audio.completeArms (rig.engine);
                    audio.now = rig.tick * 960;
                    rig.tickOnce();
                }
            };

            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                        str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
            REQUIRE (rig.submitAndTick ("object.move", { str ("VD000002"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);

            const auto withSound = std::string (what) != "pictures";

            if (withSound)
            {
                REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000070"), osc::Value::int32 (1), str ("media"), str ("Sea"), str ("VD000072"),
                                                            str ("file"), str ("sea.wav") }).applied >= 1);
                const auto range = rig.document.createRange ("VD000072", 0.0, 4.0);
                REQUIRE (range.ok);
                REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/loops", "0").ok);
            }

            if (loaded)
            {
                REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
                REQUIRE (rig.submitAndTick ("list.aim", { str ("VD000001"), str ("VD000070"), osc::Value::float64 (3.0) }).applied >= 1);
                REQUIRE (rig.submitAndTick ("list.loadToTime", { str ("VD000001") }).rejected == 0);
                run (5);
                rig.submitAndTick ("go");
            }
            else
            {
                rig.submitAndTick ("cue.fire", { str ("VD000070") });
                run (80);
                REQUIRE (rig.runOf ("VD000070") != nullptr);
                REQUIRE (rig.submitAndTick ("run.seek", { str (rig.runOf ("VD000070")->id), osc::Value::float64 (3.0) }).applied >= 1);
            }

            run (100);
            REQUIRE (rig.runOf ("VD000070") != nullptr);
            CHECK_FALSE (rig.runOf ("VD000070")->isFinished());
            REQUIRE (rig.runOf ("VD000002") != nullptr);
            CHECK_FALSE (rig.runOf ("VD000002")->isFinished());
            CHECK (rig.sink.removed.empty());

            if (withSound)
            {
                REQUIRE (rig.runOf ("VD000072") != nullptr);
                CHECK_FALSE (rig.runOf ("VD000072")->isFinished());
            }
        }
}

/*  A STOP OVER A STOP LANDS AT THE SOONER, FOR THE SOUND TOO (proofread
    2026-12-28, A6). */
TEST_CASE ("video: a hard stop of a movie already fading out takes its own sound at once, and a sound fading by itself is left to it (proofread 2026-12-28, A6)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto* how : { "the movie", "its scene", "comes to its end" })
    {
        const auto word = std::string (how);
        CAPTURE (word);
        const std::map<std::string, double> lengths { { "clip.mov", 60.0 }, { "clip (sound).wav", 60.0 } };
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);
        makeLockedMovie (rig, "none", "100");

        const auto run = [&] (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
            {
                audio.completeArms (rig.engine);
                audio.now = rig.tick * 960;
                rig.tickOnce();
            }
        };

        const auto atItsEnd = word == "comes to its end";
        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                    str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);

        if (word == "its scene")
            REQUIRE (rig.submitAndTick ("object.move", { str ("VD000060"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);

        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (2), str ("fade"), str (""), str ("VD000050"),
                                                    str ("stopWhenDone"), str ("true"), str ("duration"), str ("10"),
                                                    str ("target"), str (atItsEnd ? "VD000061" : "VD000060") }).applied >= 1);

        rig.submitAndTick ("cue.fire", { str (word == "its scene" ? "VD000070" : "VD000060") });
        run (80);
        REQUIRE (rig.runOf ("VD000061") != nullptr);
        const auto movie = rig.runOf ("VD000060")->id, sound = rig.runOf ("VD000061")->id;
        rig.submitAndTick ("cue.fire", { str ("VD000050") });
        run (100);

        const auto over = [&rig] (const std::string& id) { const auto* found = rig.runs.find (id); return found == nullptr || found->isFinished(); };
        REQUIRE_FALSE (over (sound));

        if (atItsEnd)
            REQUIRE (rig.engine.submit (std::string (origin::engine), "run.ended", { str (movie) }));
        else
            rig.submitAndTick ("run.stop", { str (word == "its scene" ? rig.runOf ("VD000070")->id : movie) });

        run (50);
        CHECK (over (movie));
        CHECK (over (sound) == ! atItsEnd);
        CHECK (over (rig.runOf ("VD000050")->id) == ! atItsEnd);

        if (word == "its scene")
            CHECK (rig.runOf ("VD000070")->isFinished());
    }
}

/*  A PICTURE IS UP AT EVERY SECOND ITS SCENE HAS IT UP (second reading
    2026-12-28): beside a sound that ends, by a scrub, by a load, and one scene
    further in. A scrub cut it to black, a load never showed it, the scene then
    never ended, and a scene inside began again from its top at every move. */
TEST_CASE ("video: a scene with a still and a song has both at the second it is sought to or loaded at, one scene further in too, and ends (second reading 2026-12-28)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto inside : { false, true })
        for (const auto loaded : { false, true })
        {
            CAPTURE (inside);
            CAPTURE (loaded);
            const std::map<std::string, double> lengths { { "song.wav", 120.0 }, { "rain.wav", 120.0 } };
            LaunchingPlayer audio;
            VideoRig rig;
            rig.runner.setPlayer (&audio);
            rig.runner.setMediaDurations (&lengths);

            const auto run = [&] (int ticks)
            {
                for (int n = 0; n < ticks; ++n)
                {
                    audio.completeArms (rig.engine);
                    audio.now = rig.tick * 960;
                    rig.tickOnce();
                }
            };

            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                        str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000070"), osc::Value::int32 (0), str ("media"), str ("Rain"), str ("VD000071"),
                                                        str ("file"), str ("rain.wav") }).applied >= 1);
            const auto holder = std::string (inside ? "VD000080" : "VD000070");

            if (inside)
                REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000070"), osc::Value::int32 (1), str ("group"), str ("Inner"),
                                                            str ("VD000080"), str ("mode"), str ("timeline") }).applied >= 1);

            REQUIRE (rig.submitAndTick ("object.move", { str ("VD000002"), str (holder), osc::Value::int32 (0) }).applied >= 1);
            REQUIRE (rig.submitAndTick ("cue.create", { str (holder), osc::Value::int32 (1), str ("media"), str ("Song"), str ("VD000072"),
                                                        str ("file"), str ("song.wav") }).applied >= 1);

            std::string still;

            if (loaded)
            {
                REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
                REQUIRE (rig.submitAndTick ("list.aim", { str ("VD000001"), str ("VD000070"), osc::Value::float64 (10.0) }).applied >= 1);
                REQUIRE (rig.submitAndTick ("list.loadToTime", { str ("VD000001") }).rejected == 0);
                run (5);
                CHECK (rig.sink.shown.empty());        // held, and dark until the GO
                rig.submitAndTick ("go");
                run (10);
                REQUIRE (rig.runOf ("VD000002") != nullptr);
                still = rig.runOf ("VD000002")->id;

                //  Its fade-in of a second is behind it.
                REQUIRE_FALSE (rig.sink.points[still].empty());
                CHECK (rig.sink.points[still].front().value > 0.0);
            }
            else
            {
                rig.submitAndTick ("cue.fire", { str ("VD000070") });
                run (80);
                REQUIRE (rig.runOf ("VD000002") != nullptr);
                still = rig.runOf ("VD000002")->id;

                //  Two moves of one drag.
                for (const auto second : { 9.0, 10.0 })
                {
                    REQUIRE (rig.submitAndTick ("run.seek", { str (rig.runOf ("VD000070")->id), osc::Value::float64 (second) }).applied >= 1);
                    CHECK (rig.runOf ("VD000072")->startOffset == doctest::Approx (second));
                    run (3);
                }
            }

            const auto scene = rig.runOf ("VD000070")->id;
            CHECK (rig.runOf ("VD000072")->startOffset == doctest::Approx (10.0));
            CHECK (rig.runOf ("VD000071")->startOffset == doctest::Approx (10.0));
            CHECK (rig.runOf ("VD000002")->id == still);
            CHECK_FALSE (rig.runOf ("VD000002")->isFinished());
            CHECK (rig.runOf ("VD000002")->parent == rig.runOf (holder)->id);
            CHECK (rig.sink.removed.empty());
            CHECK (rig.sink.shown.size() == 1u);

            //  And nothing in it is missing to its scene: each stopped, it is over.
            for (const auto* member : { "VD000002", "VD000071", "VD000072" })
                rig.submitAndTick ("run.stop", { str (rig.runOf (member)->id) });

            run (60);
            CHECK (rig.runs.find (scene)->isFinished());
        }
}

TEST_CASE ("video: a scene with a movie has the movie and its own sound at the second it is sought to or loaded at (second reading 2026-12-28)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    for (const auto loaded : { false, true })
    {
        CAPTURE (loaded);
        const std::map<std::string, double> lengths { { "clip.mov", 60.0 }, { "clip (sound).wav", 60.0 } };
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);
        makeLockedMovie (rig, "none", "100");

        const auto run = [&] (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
            {
                audio.completeArms (rig.engine);
                audio.now = rig.tick * 960;
                rig.tickOnce();
            }
        };

        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                    str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("object.move", { str ("VD000060"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);

        std::string before;

        if (loaded)
        {
            REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
            REQUIRE (rig.submitAndTick ("list.aim", { str ("VD000001"), str ("VD000070"), osc::Value::float64 (20.0) }).applied >= 1);
            REQUIRE (rig.submitAndTick ("list.loadToTime", { str ("VD000001") }).rejected == 0);
            run (5);
            rig.submitAndTick ("go");
        }
        else
        {
            rig.submitAndTick ("cue.fire", { str ("VD000070") });
            run (80);
            REQUIRE (rig.runOf ("VD000060") != nullptr);
            before = rig.runOf ("VD000060")->id;
            REQUIRE (rig.submitAndTick ("run.seek", { str (rig.runOf ("VD000070")->id), osc::Value::float64 (20.0) }).applied >= 1);
        }

        REQUIRE (rig.runOf ("VD000060") != nullptr);
        REQUIRE (rig.runOf ("VD000061") != nullptr);
        const auto film = rig.runOf ("VD000060")->id;

        if (! loaded)
            CHECK (film == before);

        CHECK (rig.runOf ("VD000061")->parent == film);
        CHECK (rig.runOf ("VD000061")->startOffset == doctest::Approx (20.0));

        run (50);
        CHECK_FALSE (rig.runs.find (film)->isFinished());
        CHECK (rig.runs.find (film)->position >= 20.0);
        CHECK (rig.runs.find (film)->position < 22.0);
        CHECK (rig.sink.removed.empty());

        auto sounding = 0;

        for (const auto& one : rig.runs.all())
            if (one.cue == "VD000061" && ! one.isFinished())
                ++sounding;

        CHECK (sounding == 1);
    }
}

/*  A BACKDROP AN EARLIER GO PUT UP STAYS UP THROUGH A LOAD (second reading
    2026-12-28), and is not put up again beside itself by the GO. */
TEST_CASE ("video: a load leaves a picture from an earlier step up, and the GO does not put it up twice (second reading 2026-12-28)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };
    const std::map<std::string, double> lengths { { "song.wav", 120.0 } };
    LaunchingPlayer audio;
    VideoRig rig;
    rig.runner.setPlayer (&audio);
    rig.runner.setMediaDurations (&lengths);

    const auto run = [&] (int ticks)
    {
        for (int n = 0; n < ticks; ++n)
        {
            audio.completeArms (rig.engine);
            audio.now = rig.tick * 960;
            rig.tickOnce();
        }
    };

    REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("media"), str ("Song"), str ("VD000072"),
                                                str ("file"), str ("song.wav") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("standby.set", { str ("VD000002") }).applied >= 1);
    rig.submitAndTick ("go");
    run (80);
    REQUIRE (rig.runOf ("VD000002") != nullptr);
    const auto still = rig.runOf ("VD000002")->id;

    REQUIRE (rig.submitAndTick ("list.aim", { str ("VD000001"), str ("VD000072"), osc::Value::float64 (30.0) }).applied >= 1);
    REQUIRE (rig.submitAndTick ("list.loadToTime", { str ("VD000001") }).rejected == 0);
    run (10);
    CHECK_FALSE (rig.runs.find (still)->isFinished());
    CHECK (rig.sink.removed.empty());

    rig.submitAndTick ("go");
    run (20);
    CHECK (rig.runOf ("VD000002")->id == still);
    CHECK_FALSE (rig.runs.find (still)->isFinished());
    CHECK (rig.sink.shown.size() == 1u);
    REQUIRE (rig.runOf ("VD000072") != nullptr);
    CHECK (rig.runOf ("VD000072")->startOffset == doctest::Approx (30.0));
}

TEST_CASE ("video: a movie an earlier GO left up - at its last frame, or going round for ever - stays up through a load (audit 2027-01-02, C49)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };
    const std::map<std::string, double> lengths { { "song.wav", 120.0 }, { "storm.mov", 4.0 } };
    auto goesOn = true;

    for (const auto* how : { "holding", "for ever", "for ever, with a sound", "playing" })
    {
        const std::string word { how };
        CAPTURE (word);
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);

        const auto run = [&] (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
            {
                audio.completeArms (rig.engine);
                audio.now = rig.tick * 960;
                rig.tickOnce();
            }
        };

        const auto set = [&rig] (const std::string& address, const std::string& value)
        {
            INFO (address);
            REQUIRE (rig.document.setAttribute (address, value).ok);
        };

        set ("/godot/cue/VD000002/source", "movie");
        set ("/godot/cue/VD000002/file", "storm.mov");

        if (word == "holding")
        {
            set ("/godot/cue/VD000002/holdLast", "true");
        }
        else if (word != "playing")
        {
            const auto range = rig.document.createRange ("VD000002", 1.0, 3.0);
            REQUIRE (range.ok);
            set ("/godot/range/" + range.id + "/loops", "0");
        }

        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (1), str ("media"), str ("Song"), str ("VD000072"),
                                                    str ("file"), str ("song.wav") }).applied >= 1);

        if (word == "for ever, with a sound")
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (2), str ("media"), str ("Its sound"), str ("VD000073"),
                                                        str ("file"), str ("song.wav"), str ("lockedTo"), str ("VD000002") }).applied >= 1);

        REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("standby.set", { str ("VD000002") }).applied >= 1);
        rig.submitAndTick ("go");
        run (word == "playing" ? 50 : 300);
        REQUIRE (rig.runOf ("VD000002") != nullptr);
        REQUIRE_FALSE (rig.runOf ("VD000002")->isFinished());
        const auto film = rig.runOf ("VD000002")->id;
        goesOn = word == "holding" || word == "for ever";

        REQUIRE (rig.submitAndTick ("list.aim", { str ("VD000001"), str ("VD000072"), osc::Value::float64 (30.0) }).applied >= 1);
        REQUIRE (rig.submitAndTick ("list.loadToTime", { str ("VD000001") }).rejected == 0);
        run (10);
        CHECK (rig.sink.removed.empty() == goesOn);
        CHECK (rig.runs.find (film)->isFinished() == ! goesOn);

        rig.submitAndTick ("go");
        run (20);
        REQUIRE (rig.runOf ("VD000072") != nullptr);
        CHECK (rig.runOf ("VD000072")->startOffset == doctest::Approx (30.0));

        if (goesOn)
        {
            CHECK (rig.sink.shown.size() == 1u);
            CHECK_FALSE (rig.runs.find (film)->isFinished());
        }
    }
}

TEST_CASE ("video: a movie whose ranges come back to one piece of it, loaded in the last of them, plays that one (audit 2027-01-02, C48)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };
    const std::map<std::string, double> lengths { { "storm.mov", 60.0 } };
    VideoRig rig;
    rig.runner.setMediaDurations (&lengths);
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000002/source", "movie").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/VD000002/file", "storm.mov").ok);
    REQUIRE (rig.document.createRange ("VD000002", 0.0, 10.0).ok);
    REQUIRE (rig.document.createRange ("VD000002", 20.0, 30.0).ok);
    REQUIRE (rig.document.createRange ("VD000002", 0.0, 10.0).ok);

    REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
    REQUIRE (rig.submitAndTick ("list.aim", { str ("VD000001"), str ("VD000002"), osc::Value::float64 (25.0) }).applied >= 1);
    REQUIRE (rig.submitAndTick ("list.loadToTime", { str ("VD000001") }).rejected == 0);
    rig.submitAndTick ("go");
    rig.ticks (10);
    REQUIRE (rig.runOf ("VD000002") != nullptr);
    CHECK (rig.runOf ("VD000002")->range == 2);
    CHECK (rig.runOf ("VD000002")->position == doctest::Approx (5.2).epsilon (0.05));

    //  Five seconds of it left, and it is over.
    rig.ticks (260);
    CHECK ((rig.runOf ("VD000002") == nullptr || rig.runOf ("VD000002")->isFinished()));
}

TEST_CASE ("video: a still a fade brings up in its scene is as bright as the fade had it at the second sought or loaded (second reading 2026-12-28)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };

    //  Written at nothing; from its first second to its third a fade takes it to 80 %.
    const auto scene = [&str] (VideoRig& rig)
    {
        REQUIRE (rig.document.setAttribute ("/godot/cue/VD000002/opacity", "0").ok);
        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                    str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("object.move", { str ("VD000002"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);
        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000070"), osc::Value::int32 (1), str ("fade"), str ("Up"), str ("VD000050"),
                                                    str ("target"), str ("VD000002"), str ("video"), str ("opacity:80"),
                                                    str ("duration"), str ("2"), str ("preWait"), str ("1") }).applied >= 1);
    };

    for (const auto& [second, bright] : { std::pair { 0.5, 0.0 }, { 2.0, 0.4 }, { 10.0, 0.8 } })
    {
        CAPTURE (second);
        VideoRig rig;
        scene (rig);
        REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("list.aim", { str ("VD000001"), str ("VD000070"), osc::Value::float64 (second) }).applied >= 1);
        REQUIRE (rig.submitAndTick ("list.loadToTime", { str ("VD000001") }).rejected == 0);
        rig.submitAndTick ("go");
        rig.ticks (3);
        REQUIRE (rig.runOf ("VD000002") != nullptr);
        const auto& points = rig.sink.points[rig.runOf ("VD000002")->id];
        REQUIRE_FALSE (points.empty());
        CHECK (points.front().value == doctest::Approx (bright));
    }

    VideoRig rig;
    scene (rig);
    rig.submitAndTick ("cue.fire", { str ("VD000070") });
    rig.ticks (250);
    REQUIRE (rig.runOf ("VD000002") != nullptr);
    const auto still = rig.runOf ("VD000002")->id;
    const auto& points = rig.sink.points[still];
    REQUIRE_FALSE (points.empty());
    REQUIRE (points.back().value == doctest::Approx (0.8));

    for (const auto& [second, bright] : { std::pair { 2.0, 0.4 }, { 0.5, 0.0 }, { 10.0, 0.8 } })
    {
        CAPTURE (second);
        REQUIRE (rig.submitAndTick ("run.seek", { str (rig.runOf ("VD000070")->id), osc::Value::float64 (second) }).applied >= 1);
        CHECK (rig.runOf ("VD000002")->id == still);
        CHECK (points.back().value == doctest::Approx (bright));

        //  And three ticks on, a fade part way has gone on by three of its hundred.
        rig.ticks (3);
        const auto partWay = second > 1.0 && second < 3.0;
        CHECK (points.back().value == doctest::Approx (partWay ? bright + 0.8 * 3.0 / 100.0 : bright));
    }

    CHECK (rig.sink.removed.empty());
}

/*  OF TWO PICTURES ON ONE LAYER THE ONE THAT CAME UP LATER IS ON TOP (second reading
    2026-12-28), whichever road put them up: a load read them in the order of the
    rows, and a movie a scrub made again came up over the still that had covered it. */
TEST_CASE ("video: pictures a load or a scrub puts up lie over one another as they came up (second reading 2026-12-28)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };
    const std::map<std::string, double> lengths { { "clip.mov", 60.0 }, { "clip (sound).wav", 60.0 } };

    for (const auto loaded : { true, false })
    {
        CAPTURE (loaded);
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);

        const auto run = [&] (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
            {
                audio.completeArms (rig.engine);
                audio.now = rig.tick * 960;
                rig.tickOnce();
            }
        };

        const auto orderOf = [&rig] (const std::string& cueId)
        {
            std::uint64_t order = 0;

            if (const auto* up = rig.runOf (cueId))
                for (const auto& spec : rig.sink.shown)
                    if (spec.id == up->id)
                        order = spec.order;

            return order;
        };

        if (! loaded)
            makeLockedMovie (rig, "none", "100");

        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                    str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("object.move", { str ("VD000002"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);
        REQUIRE (rig.document.setAttribute ("/godot/cue/VD000002/preWait", "5").ok);

        if (loaded)
        {
            //  The last to come up is the first row, and the first is in a scene of its own.
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000070"), osc::Value::int32 (1), str ("group"), str ("Inner"),
                                                        str ("VD000080"), str ("mode"), str ("timeline") }).applied >= 1);
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000080"), osc::Value::int32 (0), str ("video"), str ("Red"),
                                                        str ("VD000090"), str ("canvas"), str ("VD000011") }).applied >= 1);
            REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000070"), osc::Value::int32 (2), str ("video"), str ("Green"),
                                                        str ("VD000091"), str ("canvas"), str ("VD000011"),
                                                        str ("preWait"), str ("2") }).applied >= 1);

            REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
            REQUIRE (rig.submitAndTick ("list.aim", { str ("VD000001"), str ("VD000070"), osc::Value::float64 (10.0) }).applied >= 1);
            REQUIRE (rig.submitAndTick ("list.loadToTime", { str ("VD000001") }).rejected == 0);
            run (5);
            rig.submitAndTick ("go");
            run (5);

            REQUIRE (rig.sink.shown.size() == 3u);
            CHECK (orderOf ("VD000090") < orderOf ("VD000091"));
            CHECK (orderOf ("VD000091") < orderOf ("VD000002"));
            continue;
        }

        REQUIRE (rig.submitAndTick ("object.move", { str ("VD000060"), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);
        rig.submitAndTick ("cue.fire", { str ("VD000070") });
        run (300);
        REQUIRE (rig.runOf ("VD000060") != nullptr);
        REQUIRE (rig.runOf ("VD000002") != nullptr);
        const auto film = rig.runOf ("VD000060")->id, still = rig.runOf ("VD000002")->id;
        REQUIRE (orderOf ("VD000060") < orderOf ("VD000002"));

        //  Over, and a hand goes back into it: the still stays up, over it.
        REQUIRE (rig.engine.submit (std::string (origin::engine), "run.ended", { str (film) }));
        run (10);
        REQUIRE (rig.runs.find (film)->isFinished());

        for (const auto second : { 8.0, 9.0 })
        {
            CAPTURE (second);
            REQUIRE (rig.submitAndTick ("run.seek", { str (rig.runOf ("VD000070")->id), osc::Value::float64 (second) }).applied >= 1);
            run (5);
            CHECK (rig.runOf ("VD000002")->id == still);
            CHECK (rig.runOf ("VD000060")->id != film);
            CHECK (orderOf ("VD000060") > 0u);
            CHECK (orderOf ("VD000060") < orderOf ("VD000002"));
        }
    }
}

TEST_CASE ("video: the GO after a Doh! carries a scene on with its picture, and its movie with its one sound (second reading 2026-12-28)")
{
    const auto str = [] (const std::string& s) { return osc::Value::string (s); };
    const std::map<std::string, double> lengths { { "clip.mov", 60.0 }, { "clip (sound).wav", 60.0 }, { "song.wav", 120.0 } };

    for (const auto movie : { false, true })
    {
        CAPTURE (movie);
        LaunchingPlayer audio;
        VideoRig rig;
        rig.runner.setPlayer (&audio);
        rig.runner.setMediaDurations (&lengths);

        const auto run = [&] (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
            {
                audio.completeArms (rig.engine);
                audio.now = rig.tick * 960;
                rig.tickOnce();
            }
        };

        const auto picture = std::string (movie ? "VD000060" : "VD000002");

        if (movie)
            makeLockedMovie (rig, "none", "100");

        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000001"), osc::Value::int32 (0), str ("group"), str ("Scene"),
                                                    str ("VD000070"), str ("mode"), str ("timeline") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("object.move", { str (picture), str ("VD000070"), osc::Value::int32 (0) }).applied >= 1);
        REQUIRE (rig.submitAndTick ("cue.create", { str ("VD000070"), osc::Value::int32 (1), str ("media"), str ("Song"), str ("VD000072"),
                                                    str ("file"), str ("song.wav") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("list.focus", { str ("VD000001") }).applied >= 1);
        REQUIRE (rig.submitAndTick ("standby.set", { str ("VD000070") }).applied >= 1);
        run (5);
        rig.submitAndTick ("go");
        run (100);
        REQUIRE (rig.runOf (picture) != nullptr);
        const auto first = rig.runOf (picture)->id;
        REQUIRE_FALSE (rig.runs.find (first)->isFinished());

        rig.submitAndTick ("go.doh");
        run (80);
        REQUIRE (rig.runs.find (first)->isFinished());

        rig.submitAndTick ("go");
        run (30);
        const auto* again = rig.runOf (picture);
        CHECK (again->id != first);
        CHECK_FALSE (again->isFinished());
        CHECK (again->parent == rig.runOf ("VD000070")->id);
        CHECK (rig.sink.shown.size() == 2u);
        CHECK (rig.runOf ("VD000072")->startOffset > 1.0);

        if (! movie)
            continue;

        auto sounding = 0;

        for (const auto& one : rig.runs.all())
            if (one.cue == "VD000061" && ! one.isFinished())
            {
                ++sounding;
                CHECK (one.parent == again->id);

                //  Where the film was, beside the song of its scene.
                CHECK (std::abs (one.startOffset - rig.runOf ("VD000072")->startOffset) < 0.1);
            }

        CHECK (sounding == 1);
        CHECK (again->position > rig.runOf ("VD000072")->startOffset);
    }
}

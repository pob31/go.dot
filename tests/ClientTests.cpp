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
    The compiled client's model half: what a window would show, with no window.

    wfg_client_model names no JUCE type, so everything a label reads, every
    theme token and every gesture's Event can be asserted here with the same
    rig TreeTests.cpp uses - an engine, the minimal bundle and a ParameterTree
    - and under both locales, because the strings a cell shows are a
    serialisation surface like any other (a tick that read "1 234 567" under
    fr_FR would be the page and the window disagreeing about one number).

    AND EVERY GESTURE IS CHECKED AGAINST THE REAL REGISTRY, which is this
    file's version of what `tests/blackbox/client_page.py` does for the page's
    `gestures/commands.json`: every command a gesture names must exist and must
    accept the arguments the gesture sends. That is the check that catches a
    renamed command or a signature that grew an argument, and it is worth more
    than all the string assertions here put together - the strings only go
    wrong for the reader, a wrong command name goes wrong for the show.

    What is NOT here, and is written down as untestable in ui/Client.cpp: that
    the window opens, layout, colour on screen, hit-testing, focus, the
    dialogues, timing, the shutdown order. The first person to find a broken
    window is the author, on a build.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <initializer_list>
#include <cmath>
#include <limits>
#include <optional>

#include <wfg/client/model/Curve.h>
#include <wfg/client/model/DirectOuts.h>
#include <wfg/client/model/Dual.h>
#include <wfg/client/model/Channels.h>
#include <wfg/client/model/Picture.h>
#include <wfg/engine/command/RescanCommands.h>
#include <wfg/engine/cue/TextFields.h>
#include <wfg/client/model/Fader.h>
#include <wfg/client/model/Gestures.h>
#include <wfg/client/model/Devices.h>
#include <wfg/client/model/Updates.h>
#include <wfg/client/model/DeviceTree.h>
#include <wfg/client/model/MidiPorts.h>
#include <wfg/client/model/Icons.h>
#include <wfg/client/model/Video.h>
#include <wfg/client/model/Traffic.h>
#include <wfg/engine/osc/OscCodec.h>
#include <wfg/client/model/Inspector.h>
#include <wfg/client/model/KeyTriggers.h>
#include <wfg/client/model/Cart.h>
#include <wfg/client/model/ListTabs.h>
#include <wfg/client/model/LoadToTime.h>
#include <wfg/client/model/Media.h>
#include <wfg/client/model/NewCue.h>
#include <wfg/client/model/NewCueMenus.h>
#include <wfg/client/model/OutputList.h>
#include <wfg/client/model/Pair.h>
#include <wfg/client/model/InputList.h>
#include <wfg/client/model/Foot.h>
#include <wfg/client/model/Panic.h>
#include <wfg/client/model/Markers.h>
#include <wfg/client/model/Ranges.h>
#include <wfg/client/model/Readiness.h>
#include <wfg/client/model/Flags.h>
#include <wfg/client/model/Sections.h>
#include <wfg/client/model/View.h>
#include <wfg/client/model/Reorder.h>
#include <wfg/client/model/RowMenu.h>
#include <wfg/client/model/RunModel.h>
#include <wfg/client/model/Patch.h>
#include <wfg/client/model/Problems.h>
#include <wfg/engine/process/PatchEditor.h>
#include <wfg/engine/serial/SerialTable.h>
#include <wfg/client/model/SerialPorts.h>
#include <wfg/engine/process/PatchText.h>
#include <wfg/client/model/Eq.h>
#include <wfg/client/model/FadeMix.h>
#include <wfg/client/model/Fx.h>
#include <wfg/client/model/FxEditor.h>
#include <wfg/client/model/Rack.h>
#include <wfg/engine/plugin/PluginCommands.h>
#include <wfg/client/model/Sends.h>
#include <wfg/client/model/SettingsPages.h>
#include <wfg/client/model/Timeline.h>
#include <wfg/client/model/Scrub.h>
#include <wfg/client/model/Selection.h>
#include <wfg/client/model/ColumnWidths.h>
#include <wfg/client/model/Shows.h>
#include <wfg/client/model/OscCurves.h>
#include <wfg/client/model/OscGrid.h>
#include <wfg/client/model/OscMessages.h>
#include <wfg/client/model/ShowModel.h>
#include <wfg/client/model/Surfaces.h>
#include <wfg/client/model/Take.h>
#include <wfg/client/model/Text.h>
#include <wfg/client/model/Theme.h>
#include <wfg/client/model/Timecode.h>
#include <wfg/client/model/TimeText.h>
#include <wfg/client/model/Transport.h>
#include <wfg/client/model/UndoHistory.h>
#include <wfg/client/model/Waveform.h>
#include <wfg/engine/audio/AudioCommands.h>
#include <wfg/engine/audio/MediaInfo.h>
#include <wfg/engine/audio/AudioSettings.h>
#include <wfg/engine/audio/Peaks.h>
#include <wfg/engine/audio/Timbre.h>
#include <wfg/engine/Engine.h>
#include <wfg/engine/command/CommandRegistry.h>
#include <wfg/engine/command/Event.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/CurveTable.h>
#include <wfg/engine/cue/DcaTable.h>
#include <wfg/engine/cue/DohSetting.h>
#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/cue/LiveEdits.h>
#include <wfg/engine/cue/LaneCommands.h>
#include <wfg/engine/cue/LaneTable.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/TakeTable.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/document/Bundle.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/MediaEdit.h>
#include <wfg/engine/document/SectionCommands.h>
#include <wfg/engine/document/DocumentSession.h>
#include <wfg/engine/document/FadePoints.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/LevelLane.h>
#include <wfg/engine/document/DocumentWriter.h>
#include <wfg/engine/oscquery/RemoteCommands.h>
#include <wfg/engine/surface/DcaColour.h>
#include <wfg/engine/surface/SurfaceCommands.h>
#include <wfg/engine/surface/SurfaceTable.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/video/Displays.h>
#include <wfg/engine/video/VideoCommands.h>
#include <wfg/engine/tree/ParameterTree.h>
#include <wfg/engine/tree/TreeCommands.h>
#include <wfg/engine/tree/DiscoveryCommands.h>
#include <wfg/engine/tree/PresetCommands.h>
#include <wfg/engine/tree/PresetTable.h>
#include <wfg/engine/json/JsonValue.h>
#include <wfg/engine/tree/OscQueryJson.h>
#include <wfg/engine/pair/Leadership.h>
#include <wfg/engine/pair/PairSettings.h>
#include <wfg/engine/pair/PeerLink.h>

#include <juce_core/juce_core.h>

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <chrono>
#include <thread>

using namespace wfg;
using namespace wfg::client;
using namespace wfg::tree;

namespace
{
    juce::File fixtureBundle (const char* name = "minimal")
    {
        const juce::File folder { juce::String (std::string (WFG_TEST_FIXTURES_DIR))
                                    + "/bundles/" + name };

        REQUIRE_MESSAGE (folder.isDirectory(), "missing fixture bundle: "
                                                 << folder.getFullPathName());
        return folder;
    }

    /*  TreeTests.cpp's rig, with the readings serve fills in before the loop
        (Console.cpp:2102-2113, :2139-2141, :2699) so that the transport has a
        show name, a clock and a rate to read. */
    struct Rig
    {
        explicit Rig (const char* bundle = "minimal")
        {
            REQUIRE (doc::Bundle::open (fixtureBundle (bundle), document).ok);
            doc::registerDocumentCommands (engine.commands(), document);
            registerTreeCommands (engine.commands(), touches);
        }

        Engine::TickResult apply (std::int64_t tick, const std::string& origin,
                                  const std::string& command, std::vector<osc::Value> args = {})
        {
            REQUIRE (engine.submit (origin, command, std::move (args)));
            const auto result = engine.processTick (tick);
            parameters.markStale();
            return result;
        }

        std::shared_ptr<const TreeSnapshot> publish (std::int64_t tick)
        {
            EngineState state;
            state.version = "test";
            state.tick = tick;
            state.sampleRate = 48000;
            state.blockSize = 256;
            state.clock = "dummy";      // serve publishes this under --hosted too (Console.cpp:2699)
            state.audioStatus = "running";
            state.documentName = "minimal";
            state.documentRevision = document.showRevision();
            state.errorCount = engine.errorCount();
            state.lastError = engine.lastError();
            return parameters.publish (tick, state);
        }

        Engine engine;
        doc::ShowDocument document;
        TouchTable touches;
        MountTable mounts;
        cue::RunTable runs;
        ParameterTree parameters { document, engine.commands(), mounts, runs };
    };
}

//==============================================================================
TEST_CASE ("client: a value's text is the log's and the page's, under either locale")
{
    CHECK (model::text (osc::Value::float64 (0.5)) == "0.5");
    CHECK (model::text (osc::Value::float64 (1234567.25)) == "1234567.25");
    CHECK (model::text (osc::Value::float32 (0.1f)) == "0.1");
    CHECK (model::text (osc::Value::int64 (-12)) == "-12");
    CHECK (model::text (osc::Value::int32 (1234567)) == "1234567");     // no grouping, fr_FR included
    CHECK (model::text (osc::Value::boolean (true)) == "true");
    CHECK (model::text (osc::Value::boolean (false)) == "false");
    CHECK (model::text (osc::Value::string ("Announce")) == "Announce");
    CHECK (model::text (osc::Value::nil()).empty());
    CHECK (model::text (osc::Value::impulse()).empty());
    CHECK (model::text (static_cast<const Node*> (nullptr)).empty());

    CHECK (model::words ("A B  C") == std::vector<std::string> { "A", "B", "C" });
    CHECK (model::words (" A ") == std::vector<std::string> { "A" });
    CHECK (model::words ("").empty());
}

TEST_CASE ("client: a flag has three answers, and the third is not false")
{
    /*  A node the engine has not published is not a node reading false: a show
        with no answer yet about its lock is not an unlocked show. Every
        gesture this client offers reads `isYes`, so "unsaid" offers less
        rather than more. */
    Rig rig;
    const auto snapshot = rig.publish (0);

    CHECK (model::flag (*snapshot, "/godot/document/dirty") == model::Flag::no);
    CHECK (model::flag (*snapshot, "/godot/document/nothing-here") == model::Flag::unsaid);
    CHECK (model::flag (*snapshot, "/godot/document/name") == model::Flag::unsaid);   // a string, not a T

    CHECK_FALSE (model::isYes (model::Flag::unsaid));
    CHECK_FALSE (model::isYes (model::Flag::no));
    CHECK (model::isYes (model::Flag::yes));
}

TEST_CASE ("client: the transport is read out of one snapshot, at the addresses the page reads")
{
    Rig rig;

    auto reading = model::readTransport (*rig.publish (0));

    CHECK (reading.show == "minimal");
    CHECK (reading.tick == "0");
    CHECK (reading.clock == "dummy");
    CHECK (reading.rate == "48000 / 256");
    CHECK (reading.status == "running");
    CHECK (reading.listId == "7K2QM9X4");             // state.xml names no focus: the first list
    CHECK (reading.listName == "Main");
    CHECK (reading.standbyId == "B3N8R5TW");          // state.xml's standby
    CHECK (reading.standbyName == "House to half");
    CHECK (reading.lastError.empty());
    CHECK (reading.writeError.empty());
    CHECK (reading.revision >= 1);
    CHECK (reading.dirty == model::Flag::no);
    CHECK (reading.locked == model::Flag::no);
    CHECK (reading.recovery == model::Flag::no);
    CHECK (reading.canUndo == model::Flag::no);       // a freshly opened show has nothing to take back

    /*  THE TICK IS DIGITS, under fr_FR too: a number that went through a
        locale would read "1 234 567" here and disagree with the page. */
    reading = model::readTransport (*rig.publish (1234567));
    CHECK (reading.tick == "1234567");

    /*  A standby move, applied - a refused write would leave the old name in
        place and let the case pass for the wrong reason. */
    REQUIRE (rig.apply (2, "cli", "node.set",
                        { osc::Value::string ("/godot/list/7K2QM9X4/standby"),
                          osc::Value::string ("F7HR8TVD") }).applied == 1);

    reading = model::readTransport (*rig.publish (2));
    CHECK (reading.standbyId == "F7HR8TVD");
    CHECK (reading.standbyName == "Announce");

    // And a refusal reaches the strip as the engine's own sentence.
    CHECK (rig.apply (3, "cli", "node.set",
                      { osc::Value::string ("/godot/cue/ZZZZZZZZ/name"),
                        osc::Value::string ("x") }).applied == 0);

    reading = model::readTransport (*rig.publish (3));
    CHECK_FALSE (reading.lastError.empty());

    // Two readings of the same state are equal, which is what the window's redraw test relies on.
    CHECK (model::readTransport (*rig.publish (3)) == model::readTransport (*rig.publish (3)));
}

TEST_CASE ("client: an edit is a name to take back, and the window is told in the engine's words")
{
    Rig rig;

    REQUIRE (rig.apply (1, "cli", "node.set",
                        { osc::Value::string ("/godot/cue/B3N8R5TW/name"),
                          osc::Value::string ("Renamed") }).applied == 1);

    /*  The undo readouts are EngineState's, assigned in serve's after-tick from
        the history; this rig has no history, so what is pinned here is that the
        window reads whatever the engine published rather than deciding for
        itself - and the sentence it makes of it. */
    const auto reading = model::readTransport (*rig.publish (1));

    CHECK (reading.revision > 1);                     // an edit moved the show

    model::TransportReading made;
    made.canUndo = model::Flag::yes;
    made.undoName = "node.set";
    made.canRedo = model::Flag::no;

    /*  A TOOLTIP APIECE RATHER THAN A LINE, since the author asked for the
        headroom back (2026-09-18) - but still the engine's own name for what
        would be taken back, and still three answers to a flag. */
    CHECK (made.undoTip() == "undo node.set");
    CHECK (made.redoTip() == "nothing to redo");

    made.undoName.clear();
    CHECK (made.undoTip() == "undo the last edit");

    made.canRedo = model::Flag::yes;
    made.redoName = "object.delete";
    CHECK (made.redoTip() == "redo object.delete");

    made.canUndo = model::Flag::unsaid;
    made.canRedo = model::Flag::unsaid;
    CHECK (made.undoTip() == "undo: —");
    CHECK (made.redoTip() == "redo: —");
}

TEST_CASE ("client: the strip says in words what it also says in colour")
{
    model::TransportReading reading;

    // Nothing published yet.
    CHECK (reading.standbyLine() == "no standby");
    CHECK (reading.lockLine().empty());

    /*  AND A SAVE IS STILL OFFERED, because a dot the engine has not published
        is not a show with nothing in it: withholding the save is the expensive
        way to be wrong. */
    CHECK (reading.hasSomethingToSave());

    reading.standbyId = "X";
    reading.standbyName = "Thunder";
    reading.standbyKind = "media";
    CHECK (reading.standbyLine() == "Thunder  media");

    reading.standbyKind.clear();
    CHECK (reading.standbyLine() == "Thunder");

    /*  WHETHER THERE IS ANYTHING TO SAVE IS THE SAVE BUTTON'S OWN STATE
        now, and no longer a word on a line (author, 2026-09-18). */
    reading.dirty = model::Flag::no;
    CHECK_FALSE (reading.hasSomethingToSave());

    reading.dirty = model::Flag::yes;
    CHECK (reading.hasSomethingToSave());

    /*  AND THE LOCK IS STILL SAID IN A WORD and not only in a colour (§4.8),
        while the audio's own word has gone to a configuration panel nobody has
        built yet. */
    reading.status = "running";
    CHECK (reading.lockLine().empty());

    reading.locked = model::Flag::yes;
    CHECK (reading.lockLine() == "locked");

    // An unpublished lock says nothing here rather than saying "open".
    reading.locked = model::Flag::unsaid;
    CHECK (reading.lockLine().empty());

    /*  GO IS GREY WITHOUT AUDIO AND SAYS SO UNDER ITS WORD (author,
        2026-09-25; §4.8), and says nothing while the audio runs. */
    CHECK (reading.audioRunning());
    CHECK (reading.goLine().empty());

    reading.status = "stopped";
    CHECK_FALSE (reading.audioRunning());
    CHECK (reading.goLine() == "no audio");

    reading.status = "noClock";
    CHECK (reading.goLine() == "no clock");

    reading.status.clear();
    CHECK_FALSE (reading.audioRunning());
    CHECK (reading.goLine() == "audio —");
}

TEST_CASE ("client: a show with everything wrong with it is summarised, never carried whole")
{
    /*  THE CASE A HUNG WINDOW BOUGHT. `/godot/document/warnings` is one line
        per thing wrong with the show that did not stop it opening, and on a
        generated three-hundred-cue show it measured 233,471 characters over
        1,824 lines. The transport carried it whole and handed it to a label
        one row high; laying that much text into that little space is work
        without end, and the window spun - at a hundred percent of a core,
        before it was ever visible, with the tick stuck at zero because the
        clock starts after the client is built.

        So the reading carries a count and a first line, both bounded, and
        these two functions are where that happens. The numbers below are the
        real ones from that show. */
    std::string many;

    for (int i = 0; i < 1824; ++i)
        many += "/Show/.../Slot[SA00000" + std::to_string (i) + "]: cues MA1 and MA2 can both be "
                "holding it; mark either Feed or Insert shared if that is meant\n";

    /*  160 CHARACTERS AND AN ELLIPSIS, which is three bytes in UTF-8 - so the
        bound is 163, and it is written out rather than rounded up because a
        bound nobody can derive is a bound nobody will notice moving. */
    constexpr std::size_t clipped = 160 + 3;

    CHECK (many.size() > 200000);
    CHECK (model::countWarnings (many) == 1824);          // a trailing newline invents no last one

    /*  BOUNDED IS THE INVARIANT, and these warnings are the real shape: each
        line is about 120 characters, so the first comes back WHOLE and it is
        the count that does the work of not carrying 233 kB into a label. The
        per-line clip below is for the other shape - one enormous warning -
        which hangs a text layout just as well. */
    CHECK (model::firstWarning (many).size() <= clipped);
    CHECK (model::firstWarning (many).size() > 100);

    CHECK (model::countWarnings ("") == 0);
    CHECK (model::firstWarning ("").empty());
    CHECK (model::countWarnings ("one") == 1);
    CHECK (model::countWarnings ("one\ntwo") == 2);
    CHECK (model::countWarnings ("one\ntwo\n") == 2);
    CHECK (model::firstWarning ("one\ntwo") == "one");

    /*  ONE WARNING A QUARTER OF A MEGABYTE LONG is as able to hang a text
        layout as eighteen hundred short ones, so the clip is on length and not
        only on the line count. */
    CHECK (model::firstWarning (std::string (250000, 'x')).size() == clipped);

    model::TransportReading reading;
    CHECK (reading.warningLine().empty());

    reading.warningCount = 1;
    reading.warningFirst = "a slot is held twice";
    CHECK (reading.warningLine() == "1 warning · a slot is held twice");

    reading.warningCount = 1824;
    CHECK (reading.warningLine().rfind ("1824 warnings", 0) == 0);
    CHECK (reading.warningLine().size() < 250);
}

TEST_CASE ("client: a row the pointer cannot stand on is not offered, and a refusal is a sentence")
{
    /*  WHAT THE AUTHOR'S FIRST SESSION WITH THE CUE LIST FOUND. They clicked
        two rows and got `error: 5411 26 window not-a-stop standby.set` where
        an answer should have been. The engine was right - P4MSG002 is inside
        a Footer and P4MSG003 inside a Persistent section, and decision X lets
        the pointer stand on any cue of its list EXCEPT those and a header.
        What was wrong was the window offering a gesture it could have known
        would be refused. */
    model::Row row;

    row.section = model::Section::member;
    CHECK (row.mayPark());

    row.id = "CUE";
    row.parent = "GROUP";
    CHECK (row.parksOn() == "CUE");

    for (const auto section : { model::Section::header, model::Section::footer,
                                model::Section::persistent })
    {
        row.section = section;
        CHECK_FALSE (row.mayPark());
    }

    /*  BUT A HEADER'S OR A FOOTER'S LINE SENDS ITS GROUP (author, 2026-09-26:
        "move the pointer to the group instead of showing an error"), and only
        a persistent bed, which has no group, is still told why not. */
    row.section = model::Section::header;
    CHECK (row.parksOn() == "GROUP");
    row.section = model::Section::footer;
    CHECK (row.parksOn() == "GROUP");
    row.section = model::Section::persistent;
    CHECK (row.parksOn().empty());

    /*  AND THE REFUSAL READS AS A SENTENCE. The node is five fields written
        for grep at four in the morning; an operator who just pressed
        something needs what and why, and the tick is noise - they were
        there. The reason word stays the engine's own. */
    model::TransportReading reading;
    CHECK (reading.errorLine().empty());

    reading.lastError = "5411 26 window not-a-stop standby.set";
    CHECK (reading.errorLine() == "standby.set refused: not-a-stop");

    /*  Anything that is not five fields is shown whole, so a format change is
        visible rather than swallowed into a wrong-looking sentence. */
    reading.lastError = "something else entirely";
    CHECK (reading.errorLine() == "something else entirely");

    /*  A BOUNCED GO IS SAID IN WORDS, and where to change it (2026-09-28). */
    reading.lastError = "5500 27 window too-soon go";
    CHECK (reading.errorLine() == "GO ignored: too soon after the last one (Show settings > Playback)");

    /*  SEVERAL VALUES REFUSED AT ONE (namespace draft §30.11): the sixth field
        is the address, and the sentence says none was written. */
    reading.lastError = "5501 28 window locked node.setMany /godot/cue/B3N8R5TW/level";
    CHECK (reading.errorLine() == "node.setMany refused: locked at /godot/cue/B3N8R5TW/level"
                                  " - none of its values was written");

    //  An Undo that would leave a show that does not open (namespace draft §207, BZS): what, and why.
    reading.lastError = "5600 31 window changed-since undo the show would not open again - /Show/Mount[A]/Slot[B]: not under /wfs";
    CHECK (reading.errorLine() == "Undo did nothing: the show would not open again - /Show/Mount[A]/Slot[B]: not under /wfs");

    //  An address a client sent may hold a space: the rest of the line is the address, whole.
    reading.lastError = "5502 29 udp:10.0.0.5:9000 bad-address node.setMany /godot/cue/B3N8R5TW/my level";
    CHECK (reading.errorLine() == "node.setMany refused: bad-address at /godot/cue/B3N8R5TW/my level"
                                  " - none of its values was written");
    reading.lastError = "something else entirely";

    /*  THE CLOCK MOVED AND THE SHOW FOLLOWED IT (PRD §6.2, 2026-09-28): said
        until something is refused after it - the cues it stopped are what
        anybody at the desk asks about first - and a refusal from before it is
        older news. The outage itself outranks both. */
    reading.rateMoved = "The interface's clock moved from 48000 Hz to 96000 Hz; the show runs at 96000 Hz, "
                        "and the cues that were playing were stopped.";
    reading.rateMovedTick = "6000";
    CHECK (reading.errorLine() == "something else entirely");     // a record the model cannot date stays visible

    reading.lastError = "5411 26 window not-a-stop standby.set";
    CHECK (reading.errorLine() == reading.rateMoved);

    reading.lastError.clear();
    CHECK (reading.errorLine() == reading.rateMoved);

    reading.lastError = "6021 30 window not-a-stop standby.set";
    CHECK (reading.errorLine() == "standby.set refused: not-a-stop");

    reading.status = "noClock";
    CHECK (reading.errorLine() == "Audio disconnected - cues paused; waiting for the interface and clock.");
}

TEST_CASE ("client: show mode does not offer a save, and nothing else is withdrawn")
{
    /*  §9, decision W, as the author reaffirmed it on 2026-09-17: the ENGINE
        keeps saving under the lock - lock first so nothing moves, then save,
        so the file on disk is the final show - and it is the CLIENT that stops
        asking, because usually nobody saves a show mid-performance. A script
        still can, which is why the rule lives in the client and not the door. */
    model::TransportReading reading;

    CHECK (reading.mayOfferSave());                   // unsaid is not locked
    reading.locked = model::Flag::no;
    CHECK (reading.mayOfferSave());
    reading.locked = model::Flag::yes;
    CHECK_FALSE (reading.mayOfferSave());
}

//==============================================================================
TEST_CASE ("client: a theme is complete from construction, and a file changes only what it names")
{
    model::Theme theme;

    for (const auto& name : model::Theme::colourNames())
    {
        CHECK_MESSAGE (theme.colour (name) != 0xFFFF00FFu, name << " is undeclared");

        /*  OPAQUE, not "not black": black is a colour somebody chose - the
            sections and the running pane are black since 2026-09-18, at the
            author's word - while a token nobody set would be nought, which has
            no alpha at all. That is the forgotten default this check exists to
            catch, and it catches it still. */
        CHECK_MESSAGE ((theme.colour (name) & 0xFF000000u) == 0xFF000000u, name << " is transparent");
    }

    CHECK (theme.colour ("nobody-declared-this") == 0xFFFF00FFu);
    CHECK (theme.colour ("standby") == 0xFFE8B04Bu);

    CHECK (theme.apply (R"({ "standby": "#ff0000", "type": 1.5, "about": "a note" })").empty());
    CHECK (theme.colour ("standby") == 0xFFFF0000u);
    CHECK (theme.colour ("ink") == 0xFFE8E6E1u);                 // untouched
    CHECK (theme.type == doctest::Approx (1.5));

    const auto before = theme;

    const auto broken = theme.apply ("{ \"ink\": \"#ffffff\", ");
    CHECK_FALSE (broken.empty());
    CHECK (theme == before);

    /*  REFUSED WHOLE: the ink that came first did not land either, because a
        half-applied look hides the sentence about the half that failed. */
    const auto misnamed = theme.apply (R"({ "ink": "#ffffff", "inc": "#000000" })");
    CHECK (misnamed.find ("inc") != std::string::npos);
    CHECK (theme == before);

    const auto notAColour = theme.apply (R"({ "standby": "red" })");
    CHECK (notAColour.find ("standby") != std::string::npos);
    CHECK (theme == before);

    CHECK_FALSE (theme.apply (R"({ "type": -1 })").empty());
    CHECK_FALSE (theme.apply (R"({ "refreshHz": "fast" })").empty());
    CHECK_FALSE (theme.apply ("[1, 2, 3]").empty());
    CHECK (theme == before);

    CHECK (theme.apply (R"({ "picked": "#9a95e480" })").empty());   // rrggbbaa
    CHECK (theme.colour ("picked") == 0x809A95E4u);
}

TEST_CASE ("client: the committed theme file is the defaults, transcribed")
{
    /*  clients/desktop/theme.json exists so the author can change it; until
        they do, it must say exactly what the defaults say, or the window
        opens looking different from the page for no reason anybody chose. */
    const juce::File file { juce::File (juce::String (std::string (WFG_REPO_ROOT)))
                              .getChildFile ("clients/desktop/theme.json") };

    REQUIRE_MESSAGE (file.existsAsFile(), "missing " << file.getFullPathName());

    model::Theme theme;
    CHECK (theme.apply (file.loadFileAsString().toStdString()).empty());
    CHECK (theme == model::Theme {});
}

//==============================================================================
TEST_CASE ("client: every gesture is a real command, with arguments it will accept")
{
    /*  THE DESKTOP'S VERSION OF `client_page.py`'s commands.json CHECK. Every
        gesture names a command `wfg commands` lists, and sends arguments that
        command's signature accepts - asserted against the registry the serve
        verb builds, not against a copy of it. A renamed command or a signature
        that grew an argument fails here rather than at 04:12.

        Registered the way serve registers them, so the names are the real
        ones: the document's, the cue list's, the bundle's (`document.save` and
        the rest) and the Runner's, which is where `go` itself lives. */
    Rig rig;

    cue::Focus focus;
    doc::DocumentSession session;
    doc::DocumentWriter writer;
    doc::IdRegistry runIds { doc::IdRegistry::withSeed (11) };
    cue::Runner runner { rig.document, rig.runs, runIds, focus };

    cue::registerCueCommands (rig.engine.commands(), rig.document, focus);
    cue::registerRunCommands (rig.engine.commands(), rig.runs);
    doc::registerBundleCommands (rig.engine.commands(), rig.document, session, writer);
    cue::registerGoCommands (rig.engine.commands(), rig.engine, runner, rig.document, focus);

    /*  And the sandbox's two, so the Plugins tab's restart is a pin like the rest (Phase 9a). */
    plugin::PluginTable pluginTable;
    plugin::registerPluginCommands (rig.engine.commands(), pluginTable, {});

    /*  And the audio settings' commands, where Load now's plugin.load lives
        beside audio.apply (2026-09-26). */
    audio::AudioState audioState;
    audio::registerAudioSettingsCommands (rig.engine, rig.document, runner, rig.runs, audioState);

    /*  And the surfaces' aim and the live layer's two (2026-09-25): the running
        pane's name and the bar's buttons. */
    surface::SurfaceTable surfaces;
    surface::registerSurfaceCommands (rig.engine.commands(), rig.document, surfaces);
    cue::LiveEdits live;
    cue::registerLiveCommands (rig.engine.commands(), rig.document, live);

    /*  And the lanes recorded from the flipped faders (namespace draft §34):
        the waveform's Rec and ✕, and the virtual panel's REC on a lane. */
    cue::LaneTable lanes;
    cue::registerLaneCommands (rig.engine.commands(), rig.engine, runner, rig.document, lanes);

    /*  And the device presets' two (namespace draft §57, AFO), with no table: the names are what is checked. */
    tree::registerPresetCommands (rig.engine.commands(), rig.document, rig.mounts, juce::File {}, nullptr);

    //  And the network's: FOUND and a device from an address (§76).
    tree::registerDiscoveryCommands (rig.engine.commands(), rig.document, rig.mounts, juce::File {});

    //  And the two looks for this machine's devices (§64).
    registerRescanCommands (rig.engine.commands(), {}, {});

    //  And the Network tab's Find for a remote (§68, ANT), with no server.
    oscquery::registerRemoteCommands (rig.engine.commands(), nullptr);

    //  And the pictures' own, with no host: Identify, and the mapping window's Grid (§68, ANX).
    video::registerVideoCommands (rig.engine.commands(), nullptr);

    const std::vector<Event> gestures
    {
        gesture::identifyVideoOutput ("VD000021", true), gesture::gridVideoOutput ("VD000021", true),
        gesture::gridVideoOutput ("VD000021", false), gesture::hideProjectors (true),
        gesture::laneArm ("B3N8R5TW"), gesture::laneArm (""), gesture::laneRec ("level", true),
        gesture::laneFree(), gesture::laneRecord (0.0), gesture::laneRecord (12.5), gesture::laneStop(),
        gesture::laneShow ("level"), gesture::surfacePage ("eq"),

        gesture::go(), gesture::doh(), gesture::flagLastGo(), gesture::standbyNext(), gesture::standbyPrevious(),
        gesture::midiRescan(), gesture::serialRescan(), gesture::findRemote ("T4BLET01"),
        gesture::stopAll(), gesture::killAll(),
        gesture::park ("B3N8R5TW"), gesture::kill ("R4NID001"),
        gesture::seek ("R4NID001", 12.5),
        gesture::aim ("7K2QM9X4", "B3N8R5TW", 12.5), gesture::loadToTime ("7K2QM9X4"),
        gesture::recordStart(), gesture::recordStop(),
        gesture::setNode ("/godot/cue/B3N8R5TW/name", "Renamed"),
        gesture::setNodes ({ { "/godot/cue/B3N8R5TW/name", "Renamed" }, { "/godot/cue/F7HR8TVD/name", "Too" } }),
        gesture::setAll ({ "/godot/cue/B3N8R5TW/preWait", "/godot/cue/F7HR8TVD/preWait" }, "2"),
        gesture::createCue ("7K2QM9X4", 0, "media", "Thunder"),
        gesture::moveObject ("B3N8R5TW", "7K2QM9X4", 0),
        gesture::poolCue ("B3N8R5TW", "F7HR8TVD"),
        gesture::deleteObject ("B3N8R5TW"),
        gesture::groupRole ("B3N8R5TW", "footer"),
        gesture::listPersistent ("7K2QM9X4"),
        gesture::undo(), gesture::redo(), gesture::save(), gesture::revert(),
        gesture::saveAs ("C:/shows/copy"), gesture::saveAs ("C:/shows/copy", true),
        gesture::copyCues ({ "B3N8R5TW", "F7HR8TVD" }),
        gesture::pasteCues ("7K2QM9X4", 0, "<Fragment/>"),
        gesture::recover(), gesture::discardRecovery(),
        gesture::setLocked (true), gesture::setLocked (false),
        gesture::createBus ("direct", 1, -1), gesture::createBus ("mix", 2, 0),
        gesture::createDevice ("/desk"), gesture::createDeviceFromPreset ("adm-osc"), gesture::refreshPreset ("K3PV7WRB"),
        gesture::savePreset ("K3PV7WRB", "wfs-diy"), gesture::rescanPresets(),
        gesture::browseNetwork(), gesture::createDeviceAt ("10.0.0.7", 5005, "WFS-DIY"),
        gesture::deleteBus ("J3MT5XYA"), gesture::moveBus ("J3MT5XYA", 2),
        gesture::setBusWidth ("J3MT5XYA", 2),
        gesture::setPatchSettled (true), gesture::setPatchSettled (false),
        gesture::createRange ("B3N8R5TW", 1.0, 4.0),
        gesture::fireCue ("B3N8R5TW"),
        gesture::createSerial ("Arduino"),
        gesture::processSend ("R4NID001", "/light", { process::Atom::of (1.0) }),
        gesture::processSend ("R4NID001", "/hit", {}),
        gesture::processSend ("R4NID001", "/say", { process::Atom::of (std::string ("on")), process::Atom::of (0.5) }),
        gesture::splitRange ("B3N8R5TW", 6.0),

        /*  THE WAVEFORM'S MENUS (namespace draft §81). */
        gesture::splitWhole ("B3N8R5TW", 6.0, 30.0),
        gesture::spanRanges ("B3N8R5TW", 2.0, -1.0),
        gesture::spanRanges ("B3N8R5TW", 2.0, 20.0),
        gesture::sliceSpan ("B3N8R5TW", 4.0, 12.0, 4, 30.0),
        gesture::createMarker ("B3N8R5TW", 4.25, "Marker 1"),

        gesture::createSend ("B3N8R5TW", "J3MT5XYA"),
        gesture::createSend ("B3N8R5TW", "J3MT5XYA", -18.5),
        gesture::eqReset ("B3N8R5TW"),
        gesture::createFx ("B3N8R5TW", "PG7N0001"),
        gesture::removeFx ("FX7N0001"),
        gesture::moveFx ("FX7N0001", 1),
        gesture::captureFx ("FX7N0001", "state/PG7N0001-0123456789abcdef.state", "0:0.5 1:0"),
        gesture::createPlugin ("Verb", "VST3-0badf00d-verb", "VST3", "C:/plugins/verb.vst3"),
        gesture::restartPlugin ("PG7N0001"),

        /*  THE APP'S SCAN AND LOAD NOW (2026-09-26): the Plugins tab's Scan,
            its folder, a skipped file's Retry, and Load now. */
        gesture::scanPlugins(), gesture::scanPlugins ("lv2"), gesture::scanPlugins ("", "D:/lv2"),
        gesture::retryScan ("C:/plugins/hangs.vst3"), gesture::loadPlugins(),
        gesture::createPort ("Lights"),

        /*  PHASE 6: the Surfaces tab's three ADD buttons, and the virtual
            panel's pad and fader - the document's creates, the Runner's two
            hand gestures, and the touch table's two. */
        gesture::createSurface ("d700"), gesture::createSurface ("mcu", "The desk"),
        gesture::extendSurface ("SVRF0001"),
        gesture::createStrip ("SVRF0001"),
        gesture::createDca ("Band"),
        gesture::pressStrip ("STRP0001", 100), gesture::pressStrip ("STRP0001", 0),
        gesture::releaseStrip ("STRP0001"),
        gesture::touchNode ("/godot/dca/DCA00001/trim"),
        gesture::releaseNode ("/godot/dca/DCA00001/trim"),

        /*  A CART'S PAD STRUCK (namespace draft §125, BEZ): cue.press at the
            velocity where the hand landed, and let go. */
        gesture::pressCue ("B3N8R5TW", 127), gesture::pressCue ("B3N8R5TW", 1), gesture::releaseCue ("B3N8R5TW"),

        /*  THE ROTARIES' AIM AND THE LIVE BAR (2026-09-25). */
        gesture::aimSurfaces ("B3N8R5TW"), gesture::aimSurfaces (""),
        gesture::keepLive(), gesture::dropLive(),

        /*  THE MASTER DIAL (2026-09-26): a number clicked, and letting go. */
        gesture::dial ("/godot/cue/B3N8R5TW/level"), gesture::dial (""),
        gesture::setNode ("/godot/cue/B3N8R5TW/eqB2On", "false"),

        /*  PHASE 9b: the Inputs tab's list and its patch rule, and the Rack
            tab's two creates. */
        gesture::createInput (1, -1), gesture::createInput (2, 0),
        gesture::deleteInput ("N1000001"), gesture::moveInput ("N1000001", 1),
        gesture::setInputPatchSettled (true), gesture::setInputPatchSettled (false),
        gesture::createRackChannel ("mono"), gesture::createAux ("stereo"),
        gesture::createChannelPlugin ("K1000001", "Verb", "VST3-0badf00d-verb", "VST3", "C:/plugins/verb.vst3"),

        /*  THE NEW-CUE LISTS (2026-09-27): a group made around the picked cues,
            and a mic cue born with its input and channel. Every line of the
            fixed lists joins below. */
        gesture::wrapGroup ({ "B3N8R5TW", "P9XKC2WR" }, { { "mode", "timeline" } }),
        gesture::wrapGroup ({ "B3N8R5TW" }, {}),
        gesture::createCue ("7K2QM9X4", 0, "mic", "", { { "input", "N1000001" }, { "channel", "K1000001" } }),

        /*  AN OSC CUE'S MESSAGES AND CURVES (namespace draft 45). */
        gesture::createMessage ("B3N8R5TW", "/desk/scene", "i:3"), gesture::promoteMessage ("M3SS4G01"),
        gesture::createCurve ("B3N8R5TW", 0),
    };

    std::vector<Event> listed = gestures;

    for (const auto* choices : { &model::groupChoices(), &model::transportChoices(), &model::midiChoices() })
        for (const auto& choice : *choices)
        {
            auto settings = choice.settings;

            if (choice.aimed)
                settings.emplace_back ("target", "B3N8R5TW");

            listed.push_back (gesture::createCue ("7K2QM9X4", 0, choice.kind, "", settings));

            if (choice.kind == "group")
                listed.push_back (gesture::wrapGroup ({ "B3N8R5TW" }, settings));
        }

    for (const auto& event : listed)
    {
        INFO ("gesture sends " << event.command);

        /*  EVERY ONE CARRIES THE WINDOW'S ORIGIN, which is what makes §14.16's
            first rule checkable: a change that reached the show any other way
            would write no record, and a replay would not reproduce it. */
        CHECK (event.origin == std::string (origin::window));

        const auto* command = rig.engine.commands().find (event.command);
        REQUIRE_MESSAGE (command != nullptr, "no such command: " << event.command);

        const auto check = CommandRegistry::checkArgs (*command, event.args);
        CHECK_MESSAGE (check.ok, event.command << " refused the gesture's arguments: "
                                               << check.reason);
    }

    // And the one that carries arguments says what it means by them.
    const auto lock = gesture::setLocked (true);
    REQUIRE (lock.args.size() == 2);
    CHECK (lock.args[0] == osc::Value::string ("/godot/document/locked"));
    CHECK (lock.args[1] == osc::Value::boolean (true));
    CHECK (gesture::setLocked (false).args[1] == osc::Value::boolean (false));

    /*  A HAND WITH NO VELOCITY SENDS NONE, rather than a number nobody struck,
        and a surface nobody named sends no name: in both the engine decides
        what the absence means, and the record says it was absent. */
    const auto struck = gesture::pressStrip ("STRP0001", 100);
    REQUIRE (struck.args.size() == 2);
    CHECK (struck.args[1] == osc::Value::int32 (100));
    CHECK (gesture::pressStrip ("STRP0001", 0).args.size() == 1);
    CHECK (gesture::createSurface ("virtual").args.size() == 1);
    CHECK (gesture::createSurface ("mcu", "The desk").args[1] == osc::Value::string ("The desk"));
}

TEST_CASE ("client: a gesture that reaches the engine is applied, and says the window sent it")
{
    /*  The registry check above proves the names; this proves the round trip -
        the same door OSC arrives through, the origin on the record, and the
        show actually moving. `wfg.replay.window` does the rest with a real
        session's log. */
    Rig rig;

    const auto lock = gesture::setLocked (true);

    REQUIRE (rig.engine.submit (lock));
    const auto outcome = rig.engine.processTick (1);

    CHECK (outcome.applied == 1);
    CHECK (outcome.soleOrigin == std::string (origin::window));

    rig.parameters.markStale();
    CHECK (model::readTransport (*rig.publish (1)).locked == model::Flag::yes);

    // And the window would stop offering a save from that reading alone.
    CHECK_FALSE (model::readTransport (*rig.publish (1)).mayOfferSave());
}

//==============================================================================
TEST_CASE ("client: the cue list is the show's own order, with groups nested inside it")
{
    /*  The rows a window draws, from a bundle that has nesting in it. What is
        asserted is the WALK - order, depth, which rows hold others - rather
        than any one cue's name, because the walk is what a view cannot fix. */
    Rig rig { "groups" };
    const auto snapshot = rig.publish (0);

    const auto listId = model::readTransport (*snapshot).listId;
    REQUIRE_FALSE (listId.empty());

    model::ShowModel show;
    CHECK (show.refresh (*snapshot, listId));
    CHECK (show.rebuilds() == 1);

    const auto& rows = show.rows();
    REQUIRE_FALSE (rows.empty());

    /*  Every CUE row is findable by id, and the index agrees with its
        position. A band is not a cue and is in no index: it names a section,
        not a thing the show can act on. */
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i].rowKind == model::RowKind::cue)
            CHECK (show.indexOf (rows[i].id) == static_cast<int> (i));

    CHECK (show.indexOf ("ZZZZZZZZ") == -1);

    //  A group's members follow it immediately and are one deeper: that is the
    //  whole of what "nested" means to a list drawn as rows.
    bool sawGroup = false;

    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        if (! rows[i].isGroup)
            continue;

        sawGroup = true;
        CHECK_FALSE (rows[i].mode.empty());           // a group says how it runs

        if (i + 1 < rows.size() && rows[i + 1].depth > rows[i].depth)
        {
            CHECK (rows[i + 1].depth == rows[i].depth + 1);
            CHECK (rows[i + 1].parent == rows[i].id);
        }
    }

    CHECK_MESSAGE (sawGroup, "the groups fixture should have a group in it");

    //  Nothing is drawn twice, and no row claims a depth the cap forbids.
    std::set<std::string> seen;

    for (const auto& row : rows)
    {
        CHECK (row.depth >= 0);
        CHECK (row.depth <= 64);

        if (row.rowKind != model::RowKind::cue)
            continue;

        CHECK (seen.insert (row.id).second);
        CHECK_FALSE (row.kind.empty());
    }
}

TEST_CASE ("client: the cue list is rebuilt when the show moves, and not when the operator does")
{
    /*  THE CASE M0 EXISTS FOR, in the shape M18 uses: count the work rather
        than time it. The document half of a snapshot is rebuilt whenever ANY
        command applies - `markStale` fires on `outcome.applied > 0`, GO
        included - so a model keyed on it would rebuild every row several times
        a second during a chain of runs, for a show nobody edited.
        `/godot/document/revision` counts what `show.xml` would record and
        nothing else, which is what makes the two halves of this case differ. */
    Rig rig;

    const auto listId = model::readTransport (*rig.publish (0)).listId;
    REQUIRE_FALSE (listId.empty());

    model::ShowModel show;

    REQUIRE (show.refresh (*rig.publish (0), listId));
    CHECK (show.rebuilds() == 1);

    //  A hundred publishes with nothing applied: one walk, still.
    for (std::int64_t tick = 1; tick <= 100; ++tick)
        CHECK_FALSE (show.refresh (*rig.publish (tick), listId));

    CHECK (show.rebuilds() == 1);

    /*  A STANDBY MOVE IS NOT AN EDIT. It is the write a GO makes, it applies,
        and `markStale` mints a fresh document half for it - so a model keyed
        on the snapshot would rebuild here and this is the assertion that says
        it does not. */
    REQUIRE (rig.apply (101, "cli", "node.set",
                        { osc::Value::string ("/godot/list/" + listId + "/standby"),
                          osc::Value::string ("F7HR8TVD") }).applied == 1);

    CHECK_FALSE (show.refresh (*rig.publish (101), listId));
    CHECK (show.rebuilds() == 1);

    //  An edit is.
    REQUIRE (rig.apply (102, "cli", "node.set",
                        { osc::Value::string ("/godot/cue/B3N8R5TW/name"),
                          osc::Value::string ("Renamed") }).applied == 1);

    CHECK (show.refresh (*rig.publish (102), listId));
    CHECK (show.rebuilds() == 2);
    const auto renamedAt = show.indexOf ("B3N8R5TW");
    REQUIRE (renamedAt >= 0);
    CHECK (show.rows()[static_cast<std::size_t> (renamedAt)].name == "Renamed");

    //  And so is looking at another list, which the revision cannot say.
    CHECK (show.refresh (*rig.publish (103), "SOMEOTHERLIST"));
    CHECK (show.rebuilds() == 3);
    CHECK (show.rows().empty());                      // a list that is not there draws nothing
    CHECK (show.list() == "SOMEOTHERLIST");
}

//==============================================================================
TEST_CASE ("client: an unnamed cue is shown by what it does, and its name box starts empty (namespace draft 53)")
{
    Rig rig;
    const auto listId = model::readTransport (*rig.publish (0)).listId;
    REQUIRE_FALSE (listId.empty());

    const auto sound = rig.document.createCue (listId, 0, "media", "").id;
    const auto fade = rig.document.createCue (listId, 1, "fade", "").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + sound + "/file", "Thunder.wav").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade + "/target", sound).ok);
    rig.parameters.markStale();

    auto snapshot = rig.publish (1);
    model::ShowModel show;
    REQUIRE (show.refresh (*snapshot, listId));

    const auto rowOf = [&show] (const std::string& id) -> const model::Row&
    {
        const auto at = show.indexOf (id);
        REQUIRE (at >= 0);
        return show.rows()[static_cast<std::size_t> (at)];
    };

    //  The row reads as it is called; an edit starts from what was typed, which is nothing.
    CHECK (rowOf (fade).name == "Fade out Thunder");
    CHECK (rowOf (fade).ownName.empty());
    CHECK (rowOf (sound).name == "Thunder");
    CHECK (model::shownCueName (*snapshot, fade) == "Fade out Thunder");

    //  The inspector's name box: empty, with the automatic name greyed in it.
    const auto nameField = [&rig] (std::int64_t tick, const std::string& id)
    {
        rig.parameters.markStale();
        const auto inspection = model::inspect (*rig.publish (tick), id);
        model::Field found;

        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
                if (field.name == "name")
                    found = field;

        return found;
    };

    auto field = nameField (2, fade);
    CHECK (field.value.empty());
    CHECK (field.placeholder == "Fade out Thunder");

    //  Named, the name is the row's and the box's, and nothing stands in.
    REQUIRE (rig.apply (3, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + fade + "/name"),
                          osc::Value::string ("Storm out") }).applied == 1);
    snapshot = rig.publish (3);
    REQUIRE (show.refresh (*snapshot, listId));
    CHECK (rowOf (fade).name == "Storm out");
    CHECK (rowOf (fade).ownName == "Storm out");

    field = nameField (4, fade);
    CHECK (field.value == "Storm out");
    CHECK (field.placeholder.empty());
}

TEST_CASE ("client: a band with no section behind it makes one rather than taking nothing")
{
    /*  The author, 2026-09-22: "drag and drop to an empty group header or
        footer is not working". An empty section draws no band, so the list
        grows the two bands of whichever group is being dragged over - and
        letting go on one of them has to MAKE the section, because there is
        nothing to move into yet.

        The footer already had that path from a group's title row; the header
        had none at all, which is the half that was missing. */
    model::Row dragged;
    dragged.rowKind = model::RowKind::cue;
    dragged.id = "M3D7ACQE";

    model::Row band;
    band.rowKind = model::RowKind::band;
    band.parent = "GRP00001";
    band.name = "Header";

    SUBCASE ("a header band with no section names the group and the role")
    {
        band.section = model::Section::header;

        const auto drop = model::dropFor (band, dragged, 0.5);

        CHECK (drop.kind == model::DropKind::header);
        CHECK (drop.cueId == "GRP00001");

        //  And it is the same colour the preset mark uses, which is the header's.
        CHECK (model::dropTone (drop.kind) == "drop-header");
    }

    SUBCASE ("and a footer band the same, in the footer's own colour")
    {
        band.section = model::Section::footer;
        band.name = "Footer";

        const auto drop = model::dropFor (band, dragged, 0.5);

        CHECK (drop.kind == model::DropKind::footer);
        CHECK (drop.cueId == "GRP00001");
        CHECK (model::dropTone (drop.kind) == "drop-footer");
    }

    SUBCASE ("a band whose section exists still moves into it, as it always did")
    {
        band.section = model::Section::header;
        band.sectionId = "HDR00001";

        const auto drop = model::dropFor (band, dragged, 0.5);

        CHECK (drop.kind == model::DropKind::into);
        CHECK (drop.container == "HDR00001");
        CHECK (drop.index == -1);
    }

    SUBCASE ("and a group cannot be dropped into its own empty section")
    {
        band.section = model::Section::footer;
        dragged.id = "GRP00001";

        CHECK (model::dropFor (band, dragged, 0.5).kind == model::DropKind::none);
    }

    SUBCASE ("the sentence says which section it would make")
    {
        band.section = model::Section::header;

        model::Row group;
        group.name = "Preshow";

        const auto said = model::describe (model::dropFor (band, dragged, 0.5), group, false);
        CHECK (said == "into Preshow's header");
    }
}

TEST_CASE ("client: a section is a band that folds, and the fold is the client's alone")
{
    /*  The author, 2026-09-18, having asked whether the header and footer
        sections were present at all: "I think we need a special container for
        the persistent cues that can be folded or expanded". They were present
        as rows and not as frames, which is why they did not read as sections.

        A BAND IS A ROW, in the same flat list as the cues - the page's answer,
        and for the page's reason: there is nothing around a section to put a
        border on, so the frame is drawn by the rows themselves. */
    Rig rig { "phase4" };
    const auto snapshot = rig.publish (0);

    const auto listId = model::readTransport (*snapshot).listId;
    REQUIRE_FALSE (listId.empty());

    model::ShowModel show;
    REQUIRE (show.refresh (*snapshot, listId));

    const auto bandsIn = [] (const model::ShowModel& model)
    {
        std::vector<model::Row> found;

        for (const auto& row : model.rows())
            if (row.rowKind == model::RowKind::band)
                found.push_back (row);

        return found;
    };

    const auto bands = bandsIn (show);
    REQUIRE_FALSE (bands.empty());

    //  phase4 has a footer inside its group and a persistent section on the list.
    bool sawPersistent = false, sawFooter = false;

    for (const auto& band : bands)
    {
        CHECK (band.count > 0);                       // an empty section is not framed at all
        CHECK_FALSE (band.bandKey.empty());
        CHECK_FALSE (band.mayPark());                 // a band is not a cue and takes no pointer

        if (band.section == model::Section::persistent) sawPersistent = true;
        if (band.section == model::Section::footer)     sawFooter = true;
    }

    CHECK (sawPersistent);
    CHECK (sawFooter);

    /*  SHUTTING ONE HIDES ITS ROWS AND KEEPS ITS HEAD, so the count is still
        there to say how much is hidden. */
    const auto persistent = std::find_if (bands.begin(), bands.end(),
                                          [] (const model::Row& b)
                                          { return b.section == model::Section::persistent; });
    REQUIRE (persistent != bands.end());

    const auto before = show.rows().size();

    show.toggle (persistent->bandKey);
    CHECK (show.isShut (persistent->bandKey));

    //  A fold is a reason to rebuild that the revision cannot express.
    CHECK (show.refresh (*snapshot, listId));
    CHECK (show.rows().size() == before - persistent->count);

    const auto shutBands = bandsIn (show);
    const auto stillThere = std::find_if (shutBands.begin(), shutBands.end(),
                                          [&] (const model::Row& b)
                                          { return b.bandKey == persistent->bandKey; });

    REQUIRE (stillThere != shutBands.end());
    CHECK (stillThere->shut);
    CHECK (stillThere->count == persistent->count);   // it still says how much is hidden

    //  And opening it again puts them back.
    show.toggle (persistent->bandKey);
    CHECK_FALSE (show.isShut (persistent->bandKey));
    CHECK (show.refresh (*snapshot, listId));
    CHECK (show.rows().size() == before);
}

//==============================================================================
TEST_CASE ("client: a list with no persistent section still draws its band, empty, and the band makes the section")
{
    /*  The author, 2026-10-05: "Permanent cues have disappeared." Nothing had
        removed them: a show made in the window has no `<Persistent>` element
        until somebody asks for one, the band was drawn only for a section with
        cues in it, and nothing the window offered ever asked (namespace draft
        §30, S5). `minimal` is such a show. */
    Rig rig;
    auto tick = std::int64_t { 1 };

    const auto listId = model::readTransport (*rig.publish (0)).listId;
    REQUIRE_FALSE (listId.empty());
    REQUIRE (model::text (*rig.publish (0), "/godot/list/" + listId + "/persistent").empty());

    const auto persistentBands = [] (const model::ShowModel& model)
    {
        std::vector<model::Row> found;

        for (const auto& row : model.rows())
            if (row.rowKind == model::RowKind::band && row.section == model::Section::persistent)
                found.push_back (row);

        return found;
    };

    model::ShowModel show;
    REQUIRE (show.refresh (*rig.publish (0), listId));

    //  ONE BAND, AT THE TOP, WHERE IT STANDS WHEN IT HAS CUES - and nothing under it.
    auto bands = persistentBands (show);
    REQUIRE (bands.size() == 1u);
    REQUIRE_FALSE (show.rows().empty());

    const auto& top = show.rows().front();
    CHECK (top.rowKind == model::RowKind::band);
    CHECK (top.section == model::Section::persistent);
    CHECK (top.depth == 0);
    CHECK (top.count == 0u);
    CHECK (top.parent == listId);
    CHECK (top.sectionId.empty());                       // no section yet, so nothing to name
    CHECK (top.bandKey == listId + "/persistent");
    CHECK_FALSE (top.mayPark());
    CHECK (top.parksOn().empty());

    //  It says what it is for, in place of a count of nothing.
    CHECK (model::emptyBandWords (top) == "drop media, mic, OSC or MIDI cues here to keep them running all show");

    //  The always-drawn band is the persistent one alone: the group's empty header and footer stay unframed.
    for (const auto& row : show.rows())
        if (row.rowKind == model::RowKind::band)
            CHECK (row.section == model::Section::persistent);

    //  Every cue row is still where the index says, under the band.
    for (std::size_t at = 0; at < show.rows().size(); ++at)
        if (show.rows()[at].rowKind == model::RowKind::cue)
            CHECK (show.indexOf (show.rows()[at].id) == static_cast<int> (at));

    /*  ITS FOLD WORKS AS ANY BAND'S, with nothing to hide: shut, it is still
        drawn and still the only extra row. */
    const auto drawn = show.rows().size();

    show.toggle (top.bandKey);
    REQUIRE (show.refresh (*rig.publish (0), listId));
    bands = persistentBands (show);
    REQUIRE (bands.size() == 1u);
    CHECK (bands.front().shut);
    CHECK (show.rows().size() == drawn);
    CHECK (show.foldAddress (bands.front().bandKey) == "/godot/list/" + listId + "/persistentFolded");

    show.toggle (bands.front().bandKey);
    REQUIRE (show.refresh (*rig.publish (0), listId));
    CHECK_FALSE (persistentBands (show).front().shut);

    //  And the flag a fold writes is taken with no section behind it, and seeds a fresh model shut.
    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/list/" + listId + "/persistentFolded"),
                          osc::Value::boolean (true) }).applied == 1);

    {
        model::ShowModel reopened;
        REQUIRE (reopened.refresh (*rig.publish (tick), listId));
        CHECK (reopened.isShut (listId + "/persistent"));
        REQUIRE (persistentBands (reopened).size() == 1u);
    }

    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/list/" + listId + "/persistentFolded"),
                          osc::Value::boolean (false) }).applied == 1);

    /*  A DROP ON IT ASKS FOR THE SECTION, and the engine makes it. An OSC cue,
        which the section keeps running; the memo beside it is refused. */
    REQUIRE (rig.apply (tick++, "window", "cue.create",
                        { osc::Value::string (listId), osc::Value::int32 (0),
                          osc::Value::string ("osc"), osc::Value::string ("Desk scene") }).applied == 1);
    const auto oscCue = model::createdAt (model::text (*rig.publish (tick), "/godot/list/" + listId + "/order"), 0);
    REQUIRE_FALSE (oscCue.empty());

    REQUIRE (show.refresh (*rig.publish (tick), listId));
    const auto oscAt = show.indexOf (oscCue);
    REQUIRE (oscAt >= 0);
    const auto oscRow = show.rows()[static_cast<std::size_t> (oscAt)];
    const auto memoAt = show.indexOf ("B3N8R5TW");
    REQUIRE (memoAt >= 0);
    const auto memoRow = show.rows()[static_cast<std::size_t> (memoAt)];

    CHECK (model::dropFor (show.rows().front(), memoRow, 0.5).kind == model::DropKind::none);

    const auto make = model::dropFor (show.rows().front(), oscRow, 0.5);
    REQUIRE (make.kind == model::DropKind::persistent);
    CHECK (make.container == listId);

    const auto ask = gesture::listPersistent (make.container);
    REQUIRE (rig.apply (tick++, ask.origin, ask.command, ask.args).applied == 1);

    const auto section = model::text (*rig.publish (tick), "/godot/list/" + listId + "/persistent");
    REQUIRE_FALSE (section.empty());

    //  The pass that sees the section: the band names it, still empty, and a drop is now a plain move into it.
    REQUIRE (show.refresh (*rig.publish (tick), listId));
    REQUIRE (persistentBands (show).size() == 1u);
    CHECK (show.rows().front().sectionId == section);
    CHECK (show.rows().front().count == 0u);
    CHECK_FALSE (model::emptyBandWords (show.rows().front()).empty());

    const auto into = model::dropFor (show.rows().front(), oscRow, 0.5);
    REQUIRE (into.kind == model::DropKind::into);
    CHECK (into.container == section);

    const auto move = gesture::moveObject (oscCue, into.container, 0);
    REQUIRE (rig.apply (tick++, move.origin, move.command, move.args).applied == 1);
    CHECK (model::text (*rig.publish (tick), "/godot/list/" + listId + "/persistentOrder") == oscCue);

    //  And the band is an ordinary one again: a count, no words, the cue one level in under it.
    REQUIRE (show.refresh (*rig.publish (tick), listId));
    CHECK (show.rows().front().count == 1u);
    CHECK (model::emptyBandWords (show.rows().front()).empty());
    REQUIRE (show.indexOf (oscCue) == 1);
    CHECK (show.rows()[1].section == model::Section::persistent);
    CHECK (show.rows()[1].depth == 1);

    //  Asking twice answers with the one it has, so a stale second drop makes nothing new.
    REQUIRE (rig.apply (tick++, ask.origin, ask.command, ask.args).applied == 1);
    CHECK (model::text (*rig.publish (tick), "/godot/list/" + listId + "/persistent") == section);
}

TEST_CASE ("client: the persistent band takes what the section keeps running, and refuses the rest in words")
{
    /*  Decision S (§3.29), and the engine's own rule since Phase 9b: media,
        mic, OSC and MIDI are what a persistent section re-asserts. The engine
        TAKES the others - a fade, a stop, a group - and ignores them with a
        validate warning; this is where the window says so before anybody
        lets go (namespace draft §30, S5). */
    const auto cueOf = [] (const char* id, const char* kind, const char* name)
    {
        model::Row row;
        row.rowKind = model::RowKind::cue;
        row.id = id;
        row.kind = kind;
        row.name = name;
        row.parent = "7K2QM9X4";
        row.isGroup = std::string (kind) == "group";
        return row;
    };

    model::Row band;
    band.rowKind = model::RowKind::band;
    band.section = model::Section::persistent;
    band.parent = "7K2QM9X4";
    band.name = "persistent";
    band.bandKey = "7K2QM9X4/persistent";

    SUBCASE ("with no section yet, a kept kind asks for one, named for the list")
    {
        for (const auto* kind : { "media", "mic", "osc", "midi", "video", "process", "script" })
        {
            CAPTURE (kind);
            const auto drop = model::dropFor (band, cueOf ("MED1A001", kind, "Bed"), 0.5);

            CHECK (drop.kind == model::DropKind::persistent);
            CHECK (drop.container == "7K2QM9X4");
            CHECK (drop.refused.empty());
        }

        const auto drop = model::dropFor (band, cueOf ("MED1A001", "media", "Bed"), 0.5);

        //  It lights the band as a move into a section does, and says so.
        CHECK (model::dropTone (drop.kind) == "drop-into");
        CHECK (model::describe (drop, band, false) == "into the persistent section");

        //  Anywhere on the band: its top and its bottom are the band too.
        CHECK (model::dropFor (band, cueOf ("MED1A001", "media", "Bed"), 0.05).kind == model::DropKind::persistent);
        CHECK (model::dropFor (band, cueOf ("MED1A001", "media", "Bed"), 0.95).kind == model::DropKind::persistent);
    }

    SUBCASE ("anything else is refused, and the sentence says why and names the cue")
    {
        for (const auto* kind : { "memo", "fade", "transport", "group", "start" })
        {
            CAPTURE (kind);
            const auto drop = model::dropFor (band, cueOf ("F4DE0001", kind, "Lights down"), 0.5);

            CHECK (drop.kind == model::DropKind::none);
            CHECK (drop.refused == "only media, mic, video, OSC, MIDI, process and script cues and time groups"
                                   " can be persistent, so Lights down stays where it is");

            //  The sentence is what `describe` says for it, so the list has one place to ask.
            CHECK (model::describe (drop, band, false) == drop.refused);
        }

        //  A time group is kept (§60), as the engine keeps it; a group of any other mode is not.
        {
            auto timeGroup = cueOf ("F4DE0002", "group", "Clock");
            timeGroup.mode = "time";
            CHECK (model::dropFor (band, timeGroup, 0.5).kind == model::DropKind::persistent);
        }

        //  A cue with no name is named by its identifier.
        CHECK (model::dropFor (band, cueOf ("F4DE0001", "fade", ""), 0.5).refused.find ("so F4DE0001 stays")
                 != std::string::npos);
    }

    SUBCASE ("with the section made, a kept kind moves into it and anything else is still refused")
    {
        band.sectionId = "PRS00001";

        const auto drop = model::dropFor (band, cueOf ("MED1A001", "media", "Bed"), 0.5);
        CHECK (drop.kind == model::DropKind::into);
        CHECK (drop.container == "PRS00001");
        CHECK (drop.index == -1);
        CHECK (model::describe (drop, band, false) == "into the persistent section");

        CHECK (model::dropFor (band, cueOf ("F4DE0001", "fade", "Lights down"), 0.5).kind
                 == model::DropKind::none);
    }

    SUBCASE ("after one of the section's rows, the same rule")
    {
        auto bed = cueOf ("MED1A002", "media", "Rain");
        bed.section = model::Section::persistent;
        bed.sectionId = "PRS00001";
        bed.depth = 1;
        bed.indexInParent = 0;

        const auto kept = model::dropFor (bed, cueOf ("MED1A001", "osc", "Desk"), 0.9);
        CHECK (kept.kind == model::DropKind::after);
        CHECK (kept.container == "PRS00001");
        CHECK (kept.index == 1);

        const auto refused = model::dropFor (bed, cueOf ("F4DE0001", "fade", "Lights down"), 0.9);
        CHECK (refused.kind == model::DropKind::none);
        CHECK_FALSE (refused.refused.empty());
    }

    SUBCASE ("what is already in the section can be reordered there, whatever it is")
    {
        band.sectionId = "PRS00001";

        auto stray = cueOf ("F4DE0001", "fade", "Lights down");
        stray.section = model::Section::persistent;
        stray.sectionId = "PRS00001";

        CHECK (model::dropFor (band, stray, 0.5).kind == model::DropKind::into);
    }

    SUBCASE ("a group's empty header and footer are untouched by the rule")
    {
        model::Row header;
        header.rowKind = model::RowKind::band;
        header.section = model::Section::header;
        header.parent = "GRP00001";

        const auto drop = model::dropFor (header, cueOf ("F4DE0001", "fade", "Lights down"), 0.5);
        CHECK (drop.kind == model::DropKind::header);
        CHECK (drop.refused.empty());
    }
}

//==============================================================================
TEST_CASE ("client: the inspector is built from the tree, in the order somebody works in")
{
    /*  §14.2's generic inspector, which is what lets a row added to the
        parameter table appear in this window with no line written here. The
        order is the page's, settled by the author with the page open
        (2026-09-16), because a window that re-argued where `preWait` goes
        would be two clients disagreeing about one panel. */
    Rig rig { "groups" };
    const auto snapshot = rig.publish (0);

    const auto panel = model::inspect (*snapshot, "B3N8R5TW");   // "House to half"

    REQUIRE_FALSE (panel.empty());
    CHECK (panel.cueId == "B3N8R5TW");
    CHECK (panel.cueName == "House to half");
    CHECK_FALSE (panel.kind.empty());

    /*  THE BLOCKS, in the order somebody fills them in - and never the tree's
        alphabet, which puts `postWait` above `preWait` and `duration` under
        another owner word entirely. */
    std::vector<std::string> headings;

    for (const auto& block : panel.blocks)
        headings.push_back (block.heading);

    const auto placeOf = [&headings] (const std::string& heading)
    {
        const auto found = std::find (headings.begin(), headings.end(), heading);
        return found == headings.end() ? headings.size()
                                       : static_cast<std::size_t> (found - headings.begin());
    };

    CHECK (placeOf ("what it is") < placeOf ("when"));
    CHECK (placeOf ("when") < placeOf ("in the list"));

    //  And within the timing block: before, how long, after.
    for (const auto& block : panel.blocks)
    {
        if (block.heading != "when")
            continue;

        std::vector<std::string> names;

        for (const auto& field : block.fields)
            names.push_back (field.name);

        const auto at = [&names] (const std::string& name)
        {
            const auto found = std::find (names.begin(), names.end(), name);
            return found == names.end() ? names.size()
                                        : static_cast<std::size_t> (found - names.begin());
        };

        CHECK (at ("preWait") < at ("postWait"));
    }

    /*  WHAT IS A DECISION AND WHAT IS THE ENGINE ANSWERING BACK is decided by
        the node's own ACCESS and never by a list of names here, so a row that
        becomes writable leaves the fold by itself. */
    for (const auto& block : panel.blocks)
        for (const auto& field : block.fields)
        {
            CHECK (field.writable);
            CHECK (field.address.rfind ("/godot/cue/B3N8R5TW/", 0) == 0);
            CHECK (field.address == "/godot/cue/B3N8R5TW/" + field.name);
        }

    CHECK_FALSE (panel.details.empty());          // kind, parent, index, role, prepare…

    for (const auto& field : panel.details)
        CHECK_FALSE (field.writable);

    //  Only this cue's own rows: nothing from a cue that merely shares a prefix.
    for (const auto& field : panel.details)
        CHECK (field.name.find ('/') == std::string::npos);

    //  A cue nobody named inspects to nothing rather than to a panel of blanks.
    CHECK (model::inspect (*snapshot, "").empty());
    CHECK (model::inspect (*snapshot, "ZZZZZZZZ").empty());
}

//==============================================================================
TEST_CASE ("client: which control asks a field is the node's answer, twice by name")
{
    /*  The two exceptions are the whole of the special-casing in this panel,
        and both are here so that adding a third has to be argued for. */
    Rig rig { "phase4" };
    const auto snapshot = rig.publish (0);

    const auto panel = model::inspect (*snapshot, "P4MED001");   // "The bed", a media cue

    REQUIRE_FALSE (panel.empty());
    CHECK (panel.kind == "media");

    const auto controlOf = [&panel] (const std::string& name)
    {
        for (const auto& block : panel.blocks)
            for (const auto& field : block.fields)
                if (field.name == name)
                    return field.control;

        for (const auto& field : panel.details)
            if (field.name == name)
                return field.control;

        return model::Control::text;
    };

    /*  A NAME ON A DISK IS SOMETHING A MACHINE CAN BE ASKED TO FIND, which is
        decision Y's control and the one thing the page cannot offer. It stays
        a text field underneath and sends the same `node.set`. */
    CHECK (controlOf ("file") == model::Control::file);

    //  And everything else is still decided by the node itself.
    CHECK (controlOf ("level") == model::Control::text);       // a number, with a range
    CHECK (controlOf ("enabled") == model::Control::toggle);   // a `T` row is a switch
    CHECK (controlOf ("kind") == model::Control::text);        // read-only: nothing to ask

    for (const auto& field : panel.blocks.front().fields)
        if (field.name == "file")
            CHECK (field.writable);
}

//==============================================================================
TEST_CASE ("client: a group folds like a section does, and a fold is a reason to rebuild")
{
    /*  THE CASE THE AUTHOR'S SESSION BOUGHT (2026-09-18: "the containers for
        the groups, headers and footers don't collapse. They're always
        expanded"). The model was folding correctly and the VIEW never noticed,
        because it keyed its rows on the show's revision - and a fold does not
        move that, nor should it: collapsing a section is not a change to the
        show. `rebuilds()` is what moves for every reason the rows can change,
        which is why the view keys on it now and why this case counts walks. */
    Rig rig { "groups" };
    const auto snapshot = rig.publish (0);

    const auto listId = model::readTransport (*snapshot).listId;
    model::ShowModel show;

    REQUIRE (show.refresh (*snapshot, listId));

    const auto groupOf = [] (const model::ShowModel& model) -> model::Row
    {
        for (const auto& row : model.rows())
            if (row.isGroup)
                return row;

        return {};
    };

    const auto group = groupOf (show);
    REQUIRE (group.isGroup);
    CHECK (group.bandKey == group.id);          // a group folds by its own identifier
    CHECK_FALSE (group.shut);

    const auto openRows = show.rows().size();
    const auto walksBefore = show.rebuilds();

    show.toggle (group.id);
    CHECK (show.isShut (group.id));

    //  The fold is a reason to rebuild that the revision cannot express.
    CHECK (show.refresh (*snapshot, listId));
    CHECK (show.rebuilds() == walksBefore + 1);
    CHECK (show.rows().size() < openRows);      // its members and their sections are gone

    //  The group itself stays, and says it is shut.
    const auto stillThere = groupOf (show);
    CHECK (stillThere.id == group.id);
    CHECK (stillThere.shut);

    //  Nothing inside it is drawn while it is shut.
    for (const auto& row : show.rows())
        CHECK (row.parent != group.id);

    //  And opening it puts them all back.
    show.toggle (group.id);
    CHECK (show.refresh (*snapshot, listId));
    CHECK (show.rows().size() == openRows);
}

//==============================================================================
TEST_CASE ("client: every kind wears an icon and an accent the theme declares")
{
    /*  The author, 2026-09-30: "Could we add some glyphs/icons (not the
        standard emoticons please) ... cue list (type of cue or group and their
        important settings) ... We can also use small colour accents." */
    const model::Theme theme;
    const auto& names = model::Theme::colourNames();

    for (const auto& kind : model::cueKinds())
    {
        INFO ("kind " << kind);
        CHECK (model::iconFor (kind) != model::Icon::none);

        const auto accent = model::accentFor (kind);
        CHECK (accent == "kind-" + kind);
        CHECK (std::find (names.begin(), names.end(), accent) != names.end());
    }

    //  A start cue acts on a cue, and wears the transport's accent; a kind nobody knows, the ink's.
    CHECK (model::iconFor ("start") == model::Icon::start);
    CHECK (model::accentFor ("start") == "kind-transport");
    CHECK (model::iconFor ("somethingNew") == model::Icon::none);
    CHECK (model::accentFor ("somethingNew") == "ink-faint");

    /*  A TIMECODE CUE (namespace draft §59, AHW) has no button of its own - it
        is made from the + midi and + audio lists, as a start cue is from
        + transport - so `cueKinds()` does not carry it; it wears a drawn icon
        and an accent of its own all the same, a hue no other kind wears. */
    CHECK (model::iconFor ("timecode") == model::Icon::timecode);
    CHECK (model::accentFor ("timecode") == "kind-timecode");
    CHECK (std::find (names.begin(), names.end(), "kind-timecode") != names.end());

    for (const auto& name : names)
        if (name.rfind ("kind-", 0) == 0 && name != "kind-timecode")
        {
            INFO ("accent " << name);
            CHECK (theme.colour (name) != theme.colour ("kind-timecode"));
        }

    //  And never the failure's red.
    CHECK (theme.colour ("failed") != theme.colour ("kind-timecode"));

    //  A group is known by its mode, a transport cue by its verb.
    CHECK (model::iconFor ("group", "timeline") == model::Icon::timeline);
    CHECK (model::iconFor ("group", "sampler") == model::Icon::sampler);
    CHECK (model::iconFor ("group", "sequence") == model::Icon::sequence);
    CHECK (model::iconFor ("transport", {}, "hard") == model::Icon::stop);
    CHECK (model::iconFor ("transport", {}, "fade") == model::Icon::stopFade);
    CHECK (model::iconFor ("transport", {}, "record") == model::Icon::record);
    CHECK (model::iconFor ("transport", {}, "advance") == model::Icon::advance);
    CHECK (model::iconFor ("transport", {}, "afterIteration") == model::Icon::stopAfter);

    //  Every panel at the foot, both ways between a subject and its word.
    for (const auto kind : { model::Subject::Kind::waveform, model::Subject::Kind::sends,
                             model::Subject::Kind::timeline, model::Subject::Kind::curve,
                             model::Subject::Kind::eq, model::Subject::Kind::fx, model::Subject::Kind::take,
                             model::Subject::Kind::fade, model::Subject::Kind::messages,
                             model::Subject::Kind::picture })
    {
        const auto word = model::wordFor (kind);
        INFO ("panel " << word);
        CHECK (model::subjectKindFor (word) == kind);

        /*  A picture for each - but the EQ and the FX, which are their own
            letters (author, 2026-09-30: "EQ toggle can show EQ rather than
            the Gaussian bump. Same for FX"). */
        const auto lettered = kind == model::Subject::Kind::eq || kind == model::Subject::Kind::fx;
        CHECK ((model::iconForPanel (word) == model::Icon::none) == lettered);
    }

    CHECK (model::wordFor (model::Subject::Kind::none).empty());
    CHECK (model::subjectKindFor ("nonsense") == model::Subject::Kind::none);

    //  "What it does" wears the cue's own picture: what a cue does is what kind it is.
    CHECK (model::iconForDrawer ("what it does", "media") == model::Icon::media);
    CHECK (model::iconForDrawer ("what it does", "group", "sampler") == model::Icon::sampler);
    CHECK (model::iconForDrawer ("sampler", "media") == model::Icon::sampler);

    //  A cue's own colour is the theme's spelling, and nothing else.
    CHECK (model::colourFromHex ("#ff8800") == std::optional<std::uint32_t> (0xFFFF8800u));
    CHECK_FALSE (model::colourFromHex ("orange").has_value());
    CHECK_FALSE (model::colourFromHex ("").has_value());
}

TEST_CASE ("client: the network monitor reads OSC and MIDI as lines a person can follow")
{
    /*  The author, 2026-09-30: a network monitor "similar to the one in
        WFS-DIY", OSC and MIDI, in and out. The window decodes what the engine
        kept, with the engine's own codec. */
    const auto captured = [] (monitor::Direction direction, monitor::Medium medium, monitor::Road road,
                              std::string_view peer, const std::vector<std::uint8_t>& bytes,
                              std::size_t fullSize = 0)
    {
        monitor::Capture capture;
        capture.wallMicros = 1'000'000;
        capture.direction = direction;
        capture.medium = medium;
        capture.road = road;
        capture.size = static_cast<std::uint16_t> (std::min (bytes.size(), monitor::maxBytes));
        capture.fullSize = static_cast<std::uint32_t> (fullSize > 0 ? fullSize : bytes.size());
        capture.peerLength = static_cast<std::uint8_t> (peer.size());
        std::copy (peer.begin(), peer.end(), capture.peer);
        std::copy (bytes.begin(), bytes.begin() + capture.size, capture.bytes);
        return capture;
    };

    std::string error;
    const auto message = osc::encode (osc::Packet::message ("/desk/fader/1",
                                                            { osc::Value::float32 (0.75f),
                                                              osc::Value::string ("Voix"),
                                                              osc::Value::int32 (3) }), error);
    REQUIRE (message.has_value());

    auto rows = model::describe (captured (monitor::Direction::out, monitor::Medium::osc, monitor::Road::udp,
                                           "192.168.1.20:9000", *message));
    REQUIRE (rows.size() == 1u);
    CHECK_FALSE (rows[0].incoming);
    CHECK_FALSE (rows[0].midi);
    CHECK (rows[0].road == "udp");
    CHECK (rows[0].peer == "192.168.1.20:9000");
    CHECK (rows[0].address == "/desk/fader/1");
    CHECK (rows[0].types == "fsi");
    CHECK (rows[0].arguments == "0.75  \"Voix\"  3");
    CHECK (rows[0].problem.empty());

    //  A bundle is a line per message in it.
    const auto bundle = osc::encode (osc::Packet::bundle ({}, { osc::Packet::message ("/a", { osc::Value::int32 (1) }),
                                                                osc::Packet::message ("/b") }), error);
    REQUIRE (bundle.has_value());
    rows = model::describe (captured (monitor::Direction::in, monitor::Medium::osc, monitor::Road::page,
                                      "127.0.0.1:51000", *bundle));
    REQUIRE (rows.size() == 2u);
    CHECK (rows[0].address == "/a");
    CHECK (rows[1].address == "/b");
    CHECK (rows[1].road == "page");

    //  What the engine would refuse is a line saying why, with its address when it can be read.
    std::vector<std::uint8_t> broken { '/', 'x', 0, 0, ',', 'f', 0, 0 };    // promises a float, carries none
    rows = model::describe (captured (monitor::Direction::in, monitor::Medium::osc, monitor::Road::udp,
                                      "10.0.0.5:8000", broken));
    REQUIRE (rows.size() == 1u);
    CHECK (rows[0].address == "/x");
    CHECK_FALSE (rows[0].problem.empty());

    //  Cut by the monitor, not by the sender: said so, and not called the sender's fault.
    rows = model::describe (captured (monitor::Direction::out, monitor::Medium::osc, monitor::Road::udp,
                                      "10.0.0.5:8000", *message, 2000));
    REQUIRE (rows.size() == 1u);
    CHECK (rows[0].address == "/desk/fader/1");
    CHECK (rows[0].problem.find ("only the first") != std::string::npos);

    //  MIDI: the message's name, then its channel from one and its numbers.
    rows = model::describe (captured (monitor::Direction::in, monitor::Medium::midi, monitor::Road::midi,
                                      "D700", { 0x91, 60, 100 }));
    REQUIRE (rows.size() == 1u);
    CHECK (rows[0].midi);
    CHECK (rows[0].address == "note on");
    CHECK (rows[0].arguments == "ch 2  60  100");

    model::TrafficRow midiRow;
    model::describeMidi (std::vector<std::uint8_t> { 0x90, 60, 0 }.data(), 3, midiRow);
    CHECK (midiRow.address == "note off");      // a note on at nought velocity is a note off
    model::describeMidi (std::vector<std::uint8_t> { 0xB0, 7, 127 }.data(), 3, midiRow);
    CHECK (midiRow.address == "control change");
    CHECK (midiRow.arguments == "ch 1  7  127");
    model::describeMidi (std::vector<std::uint8_t> { 0xC5, 12 }.data(), 2, midiRow);
    CHECK (midiRow.address == "program change");
    CHECK (midiRow.arguments == "ch 6  12");
    model::describeMidi (std::vector<std::uint8_t> { 0xE0, 0, 64 }.data(), 3, midiRow);
    CHECK (midiRow.arguments == "ch 1  0");     // the middle of the wheel
    model::describeMidi (std::vector<std::uint8_t> { 0xF0, 0x00, 0x20, 0x32, 0xF7 }.data(), 5, midiRow);
    CHECK (midiRow.address == "sysex");
    CHECK (midiRow.arguments == "5 bytes  F0 00 20 32 F7");

    //  The filters: each switch, and a text found in the address, the values or the peer.
    model::TrafficRow in;
    in.incoming = true; in.road = "udp"; in.address = "/desk/fader"; in.peer = "10.0.0.5:8000";
    model::TrafficRow page = in;
    page.road = "page";
    model::TrafficRow note;
    note.incoming = false; note.midi = true; note.road = "midi"; note.address = "note on"; note.peer = "Pads";

    model::TrafficFilter all;
    CHECK (all.matches (in));
    CHECK (all.matches (page));
    CHECK (all.matches (note));

    auto onlyOut = all;
    onlyOut.in = false;
    CHECK_FALSE (onlyOut.matches (in));
    CHECK (onlyOut.matches (note));

    auto noPage = all;
    noPage.page = false;
    CHECK (noPage.matches (in));
    CHECK_FALSE (noPage.matches (page));

    auto noMidi = all;
    noMidi.midi = false;
    CHECK_FALSE (noMidi.matches (note));

    auto text = all;
    text.text = "FADER";
    CHECK (text.matches (in));
    CHECK_FALSE (text.matches (note));
    text.text = "pads";
    CHECK (text.matches (note));

    //  CSV: a header, and a field with a comma or a quote quoted.
    model::TrafficRow tricky = in;
    tricky.arguments = "\"a, b\"";
    const auto csv = model::csvOf ({ tricky }, [] (std::int64_t) { return std::string ("12:00:00.000"); });
    CHECK (csv.rfind ("time,direction,medium,road,peer,address,types,arguments,problem\n", 0) == 0);
    CHECK (csv.find ("12:00:00.000,in,osc,udp,10.0.0.5:8000,/desk/fader,,\"\"\"a, b\"\"\",\n") != std::string::npos);
}

TEST_CASE ("client: a switch for this run is a mark in words, dims the row, and a jump with and Go says so")
{
    /*  Namespace draft §27 (PW): words beside the shape, not colour alone. */
    model::Row row;
    row.kind = "memo";
    CHECK (model::marksFor (row).empty());
    CHECK (row.runsNow());

    row.overridden = "off";
    CHECK_FALSE (row.runsNow());
    REQUIRE (! model::marksFor (row).empty());
    CHECK (model::marksFor (row).front().icon == model::Icon::disabled);
    CHECK (model::marksFor (row).front().text == "off for this run");

    //  Off in the file, on for this run: runs, and says why.
    row.enabled = false;
    row.overridden = "on";
    CHECK (row.runsNow());
    CHECK (model::marksFor (row).front().text == "on for this run");

    row.overridden = "file";
    CHECK_FALSE (row.runsNow());
    CHECK (model::marksFor (row).front().text.empty());

    CHECK (model::verbWord ("jump") == "jump");
    CHECK (model::verbWord ("jump", true) == "jump+go");
    CHECK (model::iconFor ("transport", {}, "enable") == model::Icon::enable);
    CHECK (model::iconFor ("transport", {}, "disable") == model::Icon::disabled);
    CHECK (model::iconFor ("transport", {}, "jump") == model::Icon::jump);
}

TEST_CASE ("client: a row's important settings are marks, and the ordinary case says nothing")
{
    const auto iconsOf = [] (const model::Row& row)
    {
        std::vector<model::Icon> out;

        for (const auto& mark : model::marksFor (row))
            out.push_back (mark.icon);

        return out;
    };

    model::Row plain;
    plain.kind = "media";
    plain.rate = "1";
    CHECK (model::marksFor (plain).empty());

    model::Row group;
    group.kind = "group";
    group.isGroup = true;
    group.mode = "sequence";
    group.loops = "1";
    group.selection = "sequential";
    group.advance = "manual";
    group.play = "0";
    group.members = 5;
    CHECK (model::marksFor (group).empty());

    //  For ever, then shuffled, then two of five, then one after another with no GO.
    group.loops = "0";
    group.selection = "shuffle";
    group.play = "2";
    group.advance = "auto";
    CHECK (iconsOf (group) == std::vector<model::Icon> { model::Icon::forever, model::Icon::shuffle,
                                                         model::Icon::subset, model::Icon::follow });
    CHECK (model::marksFor (group)[2].text == "2 of 5");

    //  A count beside the loop; all five a round is the ordinary case.
    group.loops = "3";
    group.play = "5";
    CHECK (model::marksFor (group).front() == model::Mark { model::Icon::loop, "3", "plays 3 rounds" });

    const auto allFive = iconsOf (group);
    CHECK (std::find (allFive.begin(), allFive.end(), model::Icon::subset) == allFive.end());

    //  A timeline's members start together: `advance` is a sequence's question.
    group.mode = "timeline";
    CHECK (iconsOf (group).back() != model::Icon::follow);

    //  A speed, as the window writes one - and its mode says which picture.
    model::Row media;
    media.kind = "media";
    media.rate = "0.5";
    media.rateMode = "varispeed";
    REQUIRE (model::marksFor (media).size() == 1u);
    CHECK (model::marksFor (media)[0].icon == model::Icon::speed);
    CHECK (model::marksFor (media)[0].text == "\xc3\x97" "0.5");

    media.rateMode = "timestretch";
    CHECK (model::marksFor (media)[0].icon == model::Icon::stretch);

    media.rate = "0";
    CHECK (model::marksFor (media)[0].text == "\xc3\x97" "0");

    //  Disabled first, then how it plays, then what it answers to, then the preset's pin.
    media.enabled = false;
    media.lane = true;
    media.dca = "Band";
    media.preset = "GRP00001";
    CHECK (iconsOf (media) == std::vector<model::Icon> { model::Icon::disabled, model::Icon::stretch,
                                                         model::Icon::lane, model::Icon::dca,
                                                         model::Icon::preset });
    CHECK (model::marksFor (media)[3].text == "Band");

    //  The header's reading of a preset says "preset" in words already, and wears no pin.
    media.derived = true;
    CHECK (iconsOf (media).back() != model::Icon::preset);

    //  A fade: the speed it takes its target to, and that it stops what it faded.
    model::Row fade;
    fade.kind = "fade";
    fade.rateOn = true;
    fade.rate = "1";
    fade.stopWhenDone = true;
    CHECK (iconsOf (fade) == std::vector<model::Icon> { model::Icon::speed, model::Icon::stop });
    CHECK (model::marksFor (fade)[0].text == "\xc3\x97" "1");

    //  Every mark carries the words it stands for (§4.8).
    for (const auto& row : { group, media, fade })
        for (const auto& mark : model::marksFor (row))
            CHECK_FALSE (mark.meaning.empty());
}

TEST_CASE ("client: a row reads what its marks are drawn from")
{
    Rig rig;

    const auto media = rig.document.createCue ("7K2QM9X4", 0, "media", "Slow bed");
    const auto fade = rig.document.createCue ("7K2QM9X4", 1, "fade", "Speed up");
    REQUIRE (media.ok);
    REQUIRE (fade.ok);

    const auto set = [&rig] (const std::string& cueId, const char* row, const char* value)
    {
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + cueId + "/" + row, value).ok);
    };

    set (media.id, "rate", "0.5");
    set (media.id, "rateMode", "timestretch");
    set (media.id, "colour", "#ff8800");
    set (fade.id, "rateOn", "true");
    set (fade.id, "rate", "2");
    set (fade.id, "stopWhenDone", "true");

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);

    model::ShowModel show;
    REQUIRE (show.refresh (*snapshot, "7K2QM9X4"));

    const auto rowOf = [&show] (const std::string& id)
    {
        const auto at = show.indexOf (id);
        REQUIRE (at >= 0);
        return show.rows()[static_cast<std::size_t> (at)];
    };

    const auto bed = rowOf (media.id);
    CHECK (bed.colour == "#ff8800");
    CHECK (bed.rateMode == "timestretch");
    CHECK_FALSE (bed.lane);
    REQUIRE_FALSE (model::marksFor (bed).empty());
    CHECK (model::marksFor (bed)[0].icon == model::Icon::stretch);
    CHECK (model::marksFor (bed)[0].text == "\xc3\x97" "0.5");

    const auto faster = rowOf (fade.id);
    CHECK (faster.rateOn);
    CHECK (faster.stopWhenDone);
    REQUIRE (model::marksFor (faster).size() == 2u);
    CHECK (model::marksFor (faster)[0].text == "\xc3\x97" "2");
}

//==============================================================================
TEST_CASE ("client: an import names its cue after the file, and finds what the create made")
{
    /*  DECISION Y's OWN CASE (§14.16): a browser is never told a dropped
        file's path, so importing media is the one thing the page cannot be
        given later - and the reason this client is compiled rather than
        served. What is testable without a window is the naming and the
        finding; the copying is the window's and is written down as untestable. */
    CHECK (model::cueNameFor ("Thunder.wav") == "Thunder");
    CHECK (model::cueNameFor ("03 Distant road.aiff") == "03 Distant road");
    CHECK (model::cueNameFor ("no-extension") == "no-extension");
    CHECK (model::cueNameFor (".hidden") == ".hidden");        // nothing before the dot
    CHECK (model::cueNameFor ("trailing.") == "trailing.");    // nothing after it
    CHECK (model::cueNameFor ("two.dots.wav") == "two.dots");  // the LAST dot

    /*  THE NAME, NEVER THE PATH: `media/@file` is relative to the bundle's
        media folder, because a show travels and an absolute path is a fact
        about the machine it was authored on. */
    CHECK (model::mediaNameFor ("C:/sounds/Thunder.wav") == "Thunder.wav");
    CHECK (model::mediaNameFor ("/home/po/sounds/Thunder.wav") == "Thunder.wav");
    CHECK (model::mediaNameFor ("Thunder.wav") == "Thunder.wav");

    /*  AND WHICH CUE A CREATE MADE, found by the member position it was asked
        for rather than by diffing before against after. */
    CHECK (model::createdAt ("A B C", 0) == "A");
    CHECK (model::createdAt ("A B C", 2) == "C");
    CHECK (model::createdAt ("A B C", 9) == "C");      // past the end means the end
    CHECK (model::createdAt ("A B C", -1).empty());
    CHECK (model::createdAt ("", 0).empty());          // nothing to answer with

    /*  AND THE GUARD THAT STOPS A FILE LANDING ON A STRANGER. A member
        position alone does not say the cue standing there is the one this
        import made: the show has other clients, and somebody inserting from
        the page in the same two hundred milliseconds would put a stranger
        exactly where the import is looking. Three things must agree. */
    const model::Import job { "L1", 3, "Thunder", "Thunder.wav", 7, 0, {} };

    CHECK (model::madeByImport (job, "media", "Thunder", ""));
    CHECK_FALSE (model::madeByImport (job, "group", "Thunder", ""));     // not a media cue
    CHECK_FALSE (model::madeByImport (job, "media", "Rain", ""));        // somebody else's
    CHECK_FALSE (model::madeByImport (job, "media", "Thunder", "Rain.wav"));  // already named
}

//==============================================================================
/*  THE BUG ROUND OF 2026-10-05, item 6 (namespace draft §30, S7): "I had issues
    importing some media files (wav) at first." A file whose name a session that
    was never saved had left in `media/` was refused as "could not copy", the
    copy ran on the window's thread, and a lagging engine ran an import's
    patience down without having looked at its create. These are the decisions;
    the reading and copying is ui/MediaCopier's, and wfg_audio_ui_tests holds it. */
namespace
{
    model::MediaWork workOf (model::Found found, const std::string& name = {}, const std::string& why = {})
    {
        model::MediaWork work;
        work.found = found;
        work.name = name;
        work.why = why;
        return work;
    }

    /*  The window's half of `follow`, for a test: the create it hands back is
        sent as the window sends it, through the real gesture. */
    struct ImportRig
    {
        Rig rig;
        std::int64_t tick = 1;
        std::shared_ptr<const TreeSnapshot> snapshot = rig.publish (tick);
        model::MediaImports imports;

        static constexpr const char* listId = "7K2QM9X4";

        std::string order() { return model::text (*snapshot, std::string ("/godot/list/") + listId + "/order"); }

        Engine::TickResult send (const Event& event)
        {
            return rig.apply (tick++, event.origin, event.command, event.args);
        }

        model::MediaImports::Steps pass()
        {
            snapshot = rig.publish (tick);
            return imports.follow (*snapshot, model::readTransport (*snapshot).revision);
        }
    };
}

TEST_CASE ("client: a name already in media/ is compared as a case-blind disk compares it, and the free one is the first number")
{
    //  The brief's ladder: "X.wav" -> "X 2.wav" -> "X 3.wav".
    CHECK (model::freeName ("X.wav", std::vector<std::string> {}) == "X.wav");
    CHECK (model::freeName ("X.wav", std::vector<std::string> { "X.wav" }) == "X 2.wav");
    CHECK (model::freeName ("X.wav", std::vector<std::string> { "X.wav", "X 2.wav" }) == "X 3.wav");
    CHECK (model::freeName ("X.wav", std::vector<std::string> { "X.wav", "X 3.wav" }) == "X 2.wav");   // the FIRST free

    //  The last dot is the extension's, as cueNameFor reads one; no dot, no extension.
    CHECK (model::freeName ("Take.01.wav", std::vector<std::string> { "Take.01.wav" }) == "Take.01 2.wav");
    CHECK (model::freeName ("Thunder", std::vector<std::string> { "Thunder" }) == "Thunder 2");
    CHECK (model::freeName (".hidden", std::vector<std::string> { ".hidden" }) == ".hidden 2");

    /*  CASE-BLIND, because Windows and macOS keep "x.WAV" and "X.wav" as one
        file and a show travels: a name free on Linux would not be on the Mac. */
    CHECK (model::sameFileName ("Thunder.WAV", "thunder.wav"));
    CHECK_FALSE (model::sameFileName ("Thunder.wav", "Thunder2.wav"));
    CHECK (model::freeName ("X.wav", std::vector<std::string> { "x.WAV" }) == "X 2.wav");
    CHECK (model::freeName ("X.wav", std::vector<std::string> { "x.wav", "X 2.WAV" }) == "X 3.wav");

    /*  AND PAST ASCII: the author's own "Danse en Chœur" is one file with its
        capitals, as are É and é, Ÿ and ÿ - and two different letters are not. */
    CHECK (model::sameFileName ("Danse en Ch\xc5\x93ur + C10.wav", "DANSE EN CH\xc5\x92UR + C10.WAV"));
    CHECK (model::sameFileName ("\xc3\x89t\xc3\xa9.wav", "\xc3\xa9T\xc3\x89.wav"));
    CHECK (model::sameFileName ("\xc5\xb8.wav", "\xc3\xbf.wav"));
    CHECK (model::sameFileName ("\xc5\xbd.wav", "\xc5\xbe.wav"));                     // Ž ž, a capital on an odd point
    CHECK_FALSE (model::sameFileName ("\xc3\xa9.wav", "e.wav"));
    CHECK_FALSE (model::sameFileName ("\xc5\x93.wav", "\xc5\x91.wav"));               // œ and ő

    //  The name met is the one the disk has, which is what a cue that uses it names.
    const std::vector<std::string> present { "Rain.wav", "THUNDER.wav" };
    CHECK (model::nameAmong (present, "Thunder.wav") == "THUNDER.wav");
    CHECK (model::nameAmong (present, "Wind.wav").empty());

    //  A taken test can be anything - the window adds what its own disk says.
    CHECK (model::freeName ("A.wav", [] (const std::string& name) { return name != "A 4.wav"; }) == "A 4.wav");
    CHECK (model::freeName ("A.wav", [] (const std::string&) { return true; }).empty());
}

TEST_CASE ("client: the same file is used silently, and its bytes are read only when its size agrees")
{
    auto reads = 0;
    const auto same = [&reads] { ++reads; return true; };
    const auto other = [&reads] { ++reads; return false; };

    model::Arrival arrival;
    arrival.exists = true;
    arrival.readable = true;
    arrival.size = 1000;

    CHECK (model::verdictFor (arrival, same) == model::Found::free);

    arrival.meets = "Thunder.wav";
    arrival.meetsSize = 999;
    CHECK (model::verdictFor (arrival, same) == model::Found::other);
    CHECK (reads == 0);                                // a size apart is another file, unread

    arrival.meetsSize = 1000;
    CHECK (model::verdictFor (arrival, same) == model::Found::same);
    CHECK (model::verdictFor (arrival, other) == model::Found::other);
    CHECK (reads == 2);

    //  A file picked out of the show's own folder meets itself and is that file.
    arrival.inShow = true;
    CHECK (model::verdictFor (arrival, other) == model::Found::inShow);

    arrival.readable = false;
    CHECK (model::verdictFor (arrival, same) == model::Found::unreadable);

    arrival.exists = false;
    CHECK (model::verdictFor (arrival, same) == model::Found::missing);
    CHECK (reads == 2);
}

TEST_CASE ("client: an import looks at every file before copying any, and makes its cues in the order picked, each after the one before")
{
    ImportRig rig;

    /*  Three files let go after House to half, the list's first member. One
        is already in the show byte for byte, which is the author's case: a
        session that was never saved left it there. */
    rig.imports.add (ImportRig::listId, 1, rig.order(),
                     { "C:/sounds/Rain.wav", "D:/elsewhere/Thunder.wav", "C:/sounds/Wind.wav" });
    CHECK_FALSE (rig.imports.idle());

    //  EVERY LOOK BEFORE ANY COPY, one file at a time (SI).
    auto job = rig.imports.nextJob();
    REQUIRE (job.has_value());
    CHECK_FALSE (job->copy);
    CHECK (job->source == "C:/sounds/Rain.wav");
    CHECK_FALSE (rig.imports.nextJob().has_value());   // the worker has one
    CHECK (rig.imports.progress().empty());            // a look is not a copy
    rig.imports.worked (workOf (model::Found::free, "Rain.wav"));

    job = rig.imports.nextJob();
    REQUIRE (job.has_value());
    CHECK_FALSE (job->copy);
    CHECK (job->source == "D:/elsewhere/Thunder.wav");
    rig.imports.worked (workOf (model::Found::same, "Thunder.wav"));

    job = rig.imports.nextJob();
    REQUIRE (job.has_value());
    CHECK_FALSE (job->copy);
    rig.imports.worked (workOf (model::Found::free, "Wind.wav"));

    job = rig.imports.nextJob();
    REQUIRE (job.has_value());
    CHECK (job->copy);
    CHECK (job->source == "C:/sounds/Rain.wav");
    CHECK (job->answer == model::Clash::ask);
    CHECK (rig.imports.progress() == "Copying 1 of 3: Rain.wav");

    //  Nothing is asked of the show until a file has landed.
    auto steps = rig.pass();
    CHECK_FALSE (steps.create.has_value());
    CHECK (steps.namings.empty());

    /*  A STRANGER ARRIVES WHILE THE BYTES COPY: a cue at the top of the list,
        from the page. A position fixed at the drop would now name the wrong
        place; the member the hand let go after has not moved. */
    REQUIRE (rig.send ({ "page", "cue.create", { osc::Value::string (ImportRig::listId), osc::Value::int32 (0),
                                                 osc::Value::string ("osc"), osc::Value::string ("Stranger") } })
                 .applied == 1);

    rig.imports.worked (workOf (model::Found::copied, "Rain.wav"));
    job = rig.imports.nextJob();
    REQUIRE (job.has_value());
    CHECK (job->source == "C:/sounds/Wind.wav");
    CHECK (rig.imports.progress() == "Copying 3 of 3: Wind.wav");

    steps = rig.pass();
    REQUIRE (steps.create.has_value());
    CHECK (steps.create->parent == ImportRig::listId);
    CHECK (steps.create->index == 2);                  // after House to half, now second
    CHECK (steps.create->cueName == "Rain");
    CHECK (steps.create->mediaName == "Rain.wav");
    REQUIRE (rig.send (gesture::createCue (steps.create->parent, steps.create->index, "media",
                                           steps.create->cueName)).applied == 1);

    /*  FOUND AND NAMED, and the next cue asked for from the same tree, after
        it - the one already in the show, which needed no copy. */
    steps = rig.pass();
    REQUIRE (steps.namings.size() == 1u);
    const auto rain = steps.namings[0].cueId;
    CHECK (steps.namings[0].mediaName == "Rain.wav");
    CHECK (model::text (*rig.snapshot, "/godot/cue/" + rain + "/name") == "Rain");
    REQUIRE (steps.create.has_value());
    CHECK (steps.create->index == 3);
    CHECK (steps.create->cueName == "Thunder");
    REQUIRE (rig.send (gesture::createCue (steps.create->parent, steps.create->index, "media",
                                           steps.create->cueName)).applied == 1);

    //  Wind is still copying, so nothing more is asked for.
    steps = rig.pass();
    REQUIRE (steps.namings.size() == 1u);
    const auto thunder = steps.namings[0].cueId;
    CHECK_FALSE (steps.create.has_value());
    CHECK (steps.ended.empty());

    rig.imports.worked (workOf (model::Found::copied, "Wind.wav"));
    CHECK (rig.imports.progress().empty());

    steps = rig.pass();
    REQUIRE (steps.create.has_value());
    CHECK (steps.create->index == 4);
    REQUIRE (rig.send (gesture::createCue (steps.create->parent, steps.create->index, "media",
                                           steps.create->cueName)).applied == 1);

    steps = rig.pass();
    REQUIRE (steps.namings.size() == 1u);
    const auto wind = steps.namings[0].cueId;

    //  THE LAST WORD: what it did, which stays on the foot.
    REQUIRE (steps.ended.size() == 1u);
    CHECK (steps.ended[0].sentence == "imported 3 files (1 already in the show)");
    CHECK (steps.ended[0].made == 3);
    CHECK (rig.imports.idle());

    //  The order the files were picked, after the member they were dropped after.
    const auto members = model::words (rig.order());
    REQUIRE (members.size() == 6u);
    CHECK (model::text (*rig.snapshot, "/godot/cue/" + members[0] + "/name") == "Stranger");
    CHECK (members[1] == "B3N8R5TW");
    CHECK (members[2] == rain);
    CHECK (members[3] == thunder);
    CHECK (members[4] == wind);
    CHECK (members[5] == "D9FH2JKA");
}

TEST_CASE ("client: an import waits for its cue in the engine's ticks, not the window's passes, and a second waits behind it")
{
    //  The rule itself: the engine's clock, and a clock gone backwards is no clock to wait for.
    model::Import asked;
    asked.askedTick = 100;
    CHECK_FALSE (model::outOfPatience (asked, 100));
    CHECK_FALSE (model::outOfPatience (asked, 100 + model::importPatienceTicks - 1));
    CHECK (model::outOfPatience (asked, 100 + model::importPatienceTicks));
    CHECK (model::outOfPatience (asked, 99));

    ImportRig rig;

    //  One file at the end, then a second import dropped at the top while it runs.
    rig.imports.add (ImportRig::listId, -1, rig.order(), { "a/One.wav" });
    rig.imports.add (ImportRig::listId, 0, rig.order(), { "b/Two.wav" });

    for (const auto* name : { "One.wav", "Two.wav" })
    {
        const auto look = rig.imports.nextJob();
        REQUIRE (look.has_value());
        CHECK_FALSE (look->copy);
        rig.imports.worked (workOf (model::Found::free, name));
    }

    for (const auto* name : { "One.wav", "Two.wav" })
    {
        const auto copy = rig.imports.nextJob();
        REQUIRE (copy.has_value());
        CHECK (copy->copy);
        rig.imports.worked (workOf (model::Found::copied, name));
    }

    auto steps = rig.pass();
    REQUIRE (steps.create.has_value());
    CHECK (steps.create->cueName == "One");
    CHECK (steps.create->index == 2);                  // the end: two members

    /*  THE CREATE NEVER ARRIVES - refused, or not yet looked at - and the
        window runs a thousand passes on a tree the engine has not moved past.
        Counted in passes, that was the end of the file; counted in the
        engine's ticks, nothing has happened yet. And Two, which landed too,
        is not asked for ahead of it. */
    const auto revision = model::readTransport (*rig.snapshot).revision;

    for (auto i = 0; i < 1000; ++i)
    {
        steps = rig.imports.follow (*rig.snapshot, revision);
        REQUIRE (steps.said.empty());
        REQUIRE (steps.ended.empty());
        REQUIRE_FALSE (steps.create.has_value());
    }

    //  The engine's clock runs on without the cue: given up, in words, and Two asked for.
    rig.snapshot = rig.rig.publish (rig.tick + model::importPatienceTicks);
    steps = rig.imports.follow (*rig.snapshot, revision);

    REQUIRE (steps.said.size() == 1u);
    CHECK (steps.said[0] == "One.wav is in the show, but the cue for it was refused");
    REQUIRE (steps.ended.size() == 1u);
    CHECK (steps.ended[0].sentence == "One.wav is in the show, but the cue for it was refused");
    CHECK (steps.ended[0].made == 0);
    REQUIRE (steps.create.has_value());
    CHECK (steps.create->cueName == "Two");
    CHECK (steps.create->index == 0);                  // the top, where it was dropped
}

TEST_CASE ("client: another file of the same name is asked about, one at a time, and an answer can stand for the rest")
{
    model::MediaImports imports;
    imports.add ("L1", -1, "", { "a/P.wav", "a/Q.wav", "a/R.wav" });

    imports.nextJob();
    imports.worked (workOf (model::Found::other, "P.wav"));
    imports.nextJob();
    imports.worked (workOf (model::Found::other, "q.WAV"));    // met under the disk's own spelling

    //  The first in the order picked, and the others may meet one too.
    auto asked = imports.asking();
    REQUIRE (asked.has_value());
    CHECK (asked->picked == "P.wav");
    CHECK (asked->met == "P.wav");
    CHECK (asked->more);

    //  The copies of what met nothing go on while the question is up.
    imports.nextJob();
    imports.worked (workOf (model::Found::free, "R.wav"));
    auto job = imports.nextJob();
    REQUIRE (job.has_value());
    CHECK (job->copy);
    CHECK (job->source == "a/R.wav");
    imports.worked (workOf (model::Found::copied, "R.wav"));

    //  Replace, for this one only: Q is asked in turn, and nothing else may meet one.
    imports.answer (model::Clash::replace, false);
    asked = imports.asking();
    REQUIRE (asked.has_value());
    CHECK (asked->picked == "Q.wav");
    CHECK (asked->met == "q.WAV");
    CHECK_FALSE (asked->more);

    job = imports.nextJob();
    REQUIRE (job.has_value());
    CHECK (job->copy);
    CHECK (job->source == "a/P.wav");
    CHECK (job->answer == model::Clash::replace);
    CHECK (job->met == "P.wav");
    imports.worked (workOf (model::Found::copied, "P.wav"));

    //  Use the one in the show: no copy, and the cue will play the show's own spelling.
    imports.answer (model::Clash::useTheShows, false);
    CHECK_FALSE (imports.asking().has_value());
    CHECK_FALSE (imports.nextJob().has_value());

    //  An answer for the rest stands for every file of that import still to meet a name.
    model::MediaImports several;
    several.add ("L1", -1, "", { "a/X.wav", "a/Y.wav", "a/Z.wav" });
    several.nextJob();
    several.worked (workOf (model::Found::other, "X.wav"));
    several.nextJob();
    several.worked (workOf (model::Found::other, "Y.wav"));

    REQUIRE (several.asking().has_value());
    several.answer (model::Clash::keepBoth, true);
    CHECK_FALSE (several.asking().has_value());       // Y answered too

    several.nextJob();
    several.worked (workOf (model::Found::other, "Z.wav"));   // and Z, met after the answer
    CHECK_FALSE (several.asking().has_value());

    for (const auto* source : { "a/X.wav", "a/Y.wav", "a/Z.wav" })
    {
        job = several.nextJob();
        REQUIRE (job.has_value());
        CHECK (job->source == source);
        CHECK (job->answer == model::Clash::keepBoth);
        several.worked (workOf (model::Found::copied, "copied"));
    }

    //  And the question, in words: who else plays the file, and what Keep both would call this one.
    auto words = model::clashWords ("X.wav", "X.wav", {}, "X 2.wav");
    CHECK (words.title == "Another X.wav is in the show");
    CHECK (words.message == "The show already has a file called X.wav, and it is not this one.\n\n"
                            "Keep both puts this one beside it as X 2.wav.");

    words = model::clashWords ("X.wav", "X.wav", { "Rain" }, "X 2.wav");
    CHECK (words.message.find ("\"Rain\" plays it, so replacing it changes that cue too.") != std::string::npos);

    words = model::clashWords ("X.wav", "X.wav", { "A", "B" }, "");
    CHECK (words.message == "The show already has a file called X.wav, and it is not this one.\n\n"
                            "\"A\" and \"B\" play it, so replacing it changes those cues too.");

    words = model::clashWords ("X.wav", "X.wav", { "A", "B", "C" }, "");
    CHECK (words.message.find ("\"A\", \"B\" and \"C\" play it") != std::string::npos);

    words = model::clashWords ("X.wav", "X.wav", { "A", "B", "C", "D", "E" }, "");
    CHECK (words.message.find ("\"A\", \"B\", \"C\" and 2 more play it") != std::string::npos);
}

TEST_CASE ("client: each way a file is not imported says its own cause, and the last word says them again")
{
    //  The four causes the one sentence "could not copy X into the show" used to cover.
    CHECK (model::notFoundWords ("A.wav") == "A.wav could not be found");
    CHECK (model::unreadableWords ("A.wav") == "A.wav could not be read");
    CHECK (model::copyFailedWords ("A.wav", "There is not enough space on the disk")
           == "A.wav could not be copied into the show: There is not enough space on the disk");
    CHECK (model::copyFailedWords ("A.wav", "") == "A.wav could not be copied into the show");
    CHECK (model::noFolderWords ("A.wav") == "A.wav has nowhere to go: the show has no folder yet");
    CHECK (model::refusedWords ("A.wav") == "A.wav is in the show, but the cue for it was refused");

    ImportRig rig;
    rig.imports.add (ImportRig::listId, -1, rig.order(), { "s/A.wav", "s/B.wav", "s/C.wav", "s/D.wav" });

    rig.imports.nextJob();
    rig.imports.worked (workOf (model::Found::free, "A.wav"));
    rig.imports.nextJob();
    rig.imports.worked (workOf (model::Found::missing));
    rig.imports.nextJob();
    rig.imports.worked (workOf (model::Found::free, "C.wav"));
    rig.imports.nextJob();
    rig.imports.worked (workOf (model::Found::unreadable));

    rig.imports.nextJob();
    rig.imports.worked (workOf (model::Found::copied, "A.wav"));
    rig.imports.nextJob();
    rig.imports.worked (workOf (model::Found::failed, {}, "There is not enough space on the disk"));

    //  Said as they happened, in order.
    auto steps = rig.pass();
    REQUIRE (steps.said.size() == 3u);
    CHECK (steps.said[0] == "B.wav could not be found");
    CHECK (steps.said[1] == "D.wav could not be read");
    CHECK (steps.said[2] == "C.wav could not be copied into the show: There is not enough space on the disk");

    REQUIRE (steps.create.has_value());
    REQUIRE (rig.send (gesture::createCue (steps.create->parent, steps.create->index, "media",
                                           steps.create->cueName)).applied == 1);

    //  And again at the end, where it stays: the first, and how many more.
    steps = rig.pass();
    REQUIRE (steps.namings.size() == 1u);
    REQUIRE (steps.ended.size() == 1u);
    CHECK (steps.ended[0].sentence == "imported 1 of 4 files - B.wav could not be found (and 2 more)");
    CHECK (steps.ended[0].made == 1);

    //  One file: what it was called, and what it is called now.
    rig.imports.add (ImportRig::listId, -1, rig.order(), { "s/X.wav" });
    rig.imports.nextJob();
    rig.imports.worked (workOf (model::Found::other, "X.wav"));
    rig.imports.answer (model::Clash::keepBoth, false);
    rig.imports.nextJob();
    rig.imports.worked (workOf (model::Found::copied, "X 2.wav"));

    steps = rig.pass();
    REQUIRE (steps.create.has_value());
    CHECK (steps.create->cueName == "X 2");            // named after the file it plays
    REQUIRE (rig.send (gesture::createCue (steps.create->parent, steps.create->index, "media",
                                           steps.create->cueName)).applied == 1);
    steps = rig.pass();
    REQUIRE (steps.ended.size() == 1u);
    CHECK (steps.ended[0].sentence == "imported X.wav as X 2.wav");

    //  A file dropped on a media cue names it, with no create, and says so.
    rig.imports.link ("M3D7ACQE", "s/Thunder.wav");
    rig.imports.nextJob();
    rig.imports.worked (workOf (model::Found::same, "Thunder.wav"));

    steps = rig.pass();
    CHECK_FALSE (steps.create.has_value());
    REQUIRE (steps.namings.size() == 1u);
    CHECK (steps.namings[0].cueId == "M3D7ACQE");
    CHECK (steps.namings[0].mediaName == "Thunder.wav");
    REQUIRE (steps.ended.size() == 1u);
    CHECK (steps.ended[0].sentence == "Thunder.wav is on the cue");
    CHECK (rig.imports.idle());
}

TEST_CASE ("client: the question names the cues that play the file a replace would change")
{
    Rig rig;
    std::int64_t tick = 1;

    REQUIRE (rig.apply (tick++, "window", "cue.create",
                        { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                          osc::Value::string ("media"), osc::Value::string ("Rain bed") }).applied == 1);
    const auto made = model::createdAt (model::text (*rig.publish (tick), "/godot/list/7K2QM9X4/order"), 0);
    REQUIRE_FALSE (made.empty());
    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + made + "/file"),
                          osc::Value::string ("Rain.wav") }).applied == 1);

    const auto snapshot = rig.publish (tick);
    CHECK (model::cuesPlaying (*snapshot, "Rain.wav") == std::vector<std::string> { "Rain bed" });
    CHECK (model::cuesPlaying (*snapshot, "RAIN.WAV") == std::vector<std::string> { "Rain bed" });
    CHECK (model::cuesPlaying (*snapshot, "Thunder.wav").empty());
}

//==============================================================================
TEST_CASE ("client: a file dropped on a group's row goes into the group")
{
    /*  The author, 2026-09-25: "Drag and dropping a media file on a group
        places the new media cue after the group and requires moving it into
        the group afterwards." Rows built by hand, as the row drag's are. */
    const auto cue = [] (const char* id, const char* kind, const char* parent, int index, int depth)
    {
        model::Row row;
        row.rowKind = model::RowKind::cue;
        row.id = id;
        row.name = id;
        row.kind = kind;
        row.parent = parent;
        row.indexInParent = index;
        row.depth = depth;
        row.isGroup = std::string (kind) == "group";
        return row;
    };

    //  A, then G open holding M1 and M2, then S, then F folded - all in the list L.
    auto folded = cue ("F", "group", "L", 3, 0);
    folded.shut = true;

    const std::vector<model::Row> rows {
        cue ("A", "memo", "L", 0, 0),
        cue ("G", "group", "L", 1, 0),
        cue ("M1", "media", "G", 0, 1),
        cue ("M2", "memo", "G", 1, 1),
        cue ("S", "memo", "L", 2, 0),
        folded,
    };

    //  The middle of a group's row: into it, at the end, the row lit - open or folded.
    for (const std::size_t group : { std::size_t { 1 }, std::size_t { 5 } })
    {
        const auto into = model::fileDropAt (rows, group, 0.5, 0);
        CHECK (into.parent == rows[group].id);
        CHECK (into.index == -1);
        CHECK (into.lit);
        CHECK (into.words == "into " + rows[group].id + ", at the end");
    }

    /*  THE REST OF AN OPEN GROUP'S ROW IS ITS FIRST PLACE, where the line
        under its name is drawn - the author's case: it was after the group. */
    for (const auto fraction : { 0.1, 0.9 })
    {
        const auto first = model::fileDropAt (rows, 1, fraction, 0);
        CHECK (first.parent == "G");
        CHECK (first.index == 0);
        CHECK_FALSE (first.lit);
        CHECK (first.depth == 1);
        CHECK (first.words == "first in G");
    }

    //  A folded group's row is still after it: its members are not on screen to go among.
    {
        const auto after = model::fileDropAt (rows, 5, 0.9, 0);
        CHECK (after.parent == "L");
        CHECK (after.index == 4);
        CHECK (after.depth == 0);
        CHECK (after.words == "after F");
    }

    //  After a member, in its group; and, with the hand left of it, after the group it ends.
    {
        const auto inG = model::fileDropAt (rows, 3, 0.9, 1);
        CHECK (inG.parent == "G");
        CHECK (inG.index == 2);
        CHECK (inG.depth == 1);

        const auto outOfG = model::fileDropAt (rows, 3, 0.9, 0);
        CHECK (outOfG.parent == "L");
        CHECK (outOfG.index == 2);
        CHECK (outOfG.depth == 0);
        CHECK (outOfG.words == "after G");

        //  A plain cue at the top of the list: after it.
        CHECK (model::fileDropAt (rows, 0, 0.5, 0).index == 1);
    }

    /*  A HEADER ROW AND A BAND: the end of their group's members, with no
        line, since a create cannot reach the section the line would be in. */
    {
        auto inHeader = cue ("H1", "memo", "G", 0, 1);
        inHeader.section = model::Section::header;
        inHeader.sectionId = "G/header";

        model::Row band;
        band.rowKind = model::RowKind::band;
        band.section = model::Section::header;
        band.parent = "G";
        band.sectionId = "G/header";
        band.depth = 1;

        const std::vector<model::Row> headed { cue ("G", "group", "L", 0, 0), band, inHeader,
                                               cue ("M1", "memo", "G", 0, 1) };

        for (const std::size_t at : { std::size_t { 1 }, std::size_t { 2 } })
        {
            const auto end = model::fileDropAt (headed, at, 0.9, 1);
            CHECK (end.parent == "G");
            CHECK (end.index == -1);
            CHECK_FALSE (end.lit);
            CHECK (end.depth == -1);
            CHECK (end.words == "at the end of G");
        }
    }

    //  Past the rows there is nothing to read.
    CHECK (model::fileDropAt (rows, rows.size(), 0.5, 0).parent.empty());
}

//==============================================================================
TEST_CASE ("client: a cue dragged to the end of a group leaves it when the hand moves left")
{
    /*  The author, 2026-09-25: "It's hard to move a cue out of group to place
        it right below it. It always gets moved back into the group at the last
        position." Under the last row of a group the pointer's height cannot
        tell "after this row" from "after the group"; its x can - `depth` is
        the level the hand is over. Rows built by hand, with their depths. */
    const auto cue = [] (const char* id, const char* kind, const char* parent, int index, int depth)
    {
        model::Row row;
        row.rowKind = model::RowKind::cue;
        row.id = id;
        row.name = id;
        row.kind = kind;
        row.parent = parent;
        row.indexInParent = index;
        row.depth = depth;
        row.isGroup = std::string (kind) == "group";
        return row;
    };

    //  A, then G holding M1 and M2, then S - all in the list L.
    const std::vector<model::Row> rows {
        cue ("A", "memo", "L", 0, 0),
        cue ("G", "group", "L", 1, 0),
        cue ("M1", "memo", "G", 0, 1),
        cue ("M2", "memo", "G", 1, 1),
        cue ("S", "memo", "L", 2, 0),
    };

    //  The last member ends the group; the first does not.
    CHECK (model::endingAt (rows, 3, 1)->id == "M2");
    CHECK (model::endingAt (rows, 3, 0)->id == "G");
    CHECK (model::endingAt (rows, 2, 0)->id == "M1");

    //  M1 dropped under M2 with the hand over the group's rail: after G, in the list.
    {
        int landed = -1;
        const auto out = model::dropAtDepth (rows, 3, rows[2], 0.9, 0, &landed);
        CHECK (out.kind == model::DropKind::after);
        CHECK (out.container == "L");
        CHECK (out.index == 2);
        CHECK (landed == 0);

        //  And over the row's own text: after M2, in the group, as before.
        const auto in = model::dropAtDepth (rows, 3, rows[2], 0.9, 1, &landed);
        CHECK (in.kind == model::DropKind::after);
        CHECK (in.container == "G");
        CHECK (landed == 1);
    }

    /*  THE LAST MEMBER TAKES ITSELF OUT: dragged over its own row, left, it
        lands directly below the group - the author's case exactly. Over its
        own text it is still nothing, as a row onto itself always was. */
    {
        const auto out = model::dropAtDepth (rows, 3, rows[3], 0.9, 0);
        CHECK (out.kind == model::DropKind::after);
        CHECK (out.container == "L");
        CHECK (out.index == 2);

        CHECK (model::dropAtDepth (rows, 3, rows[3], 0.9, 1).kind == model::DropKind::none);
    }

    //  The middle of a group's own row still means into it, wherever the hand is.
    CHECK (model::dropAtDepth (rows, 1, rows[0], 0.5, 0).kind == model::DropKind::into);

    //  Nested: G holding H holding N, then S. Each level left is one group further out.
    {
        const std::vector<model::Row> nested {
            cue ("G", "group", "L", 0, 0),
            cue ("H", "group", "G", 0, 1),
            cue ("N", "memo", "H", 0, 2),
            cue ("S", "memo", "L", 1, 0),
        };

        CHECK (model::endingAt (nested, 2, 2)->id == "N");
        CHECK (model::endingAt (nested, 2, 1)->id == "H");
        CHECK (model::endingAt (nested, 2, 0)->id == "G");

        const auto outOfH = model::dropAtDepth (nested, 2, nested[3], 0.9, 1);
        CHECK (outOfH.kind == model::DropKind::after);
        CHECK (outOfH.container == "G");
        CHECK (outOfH.index == 1);
    }

    //  A group at the very end of the list: the next row is nothing, so both levels are open.
    {
        const std::vector<model::Row> last {
            cue ("A", "memo", "L", 0, 0),
            cue ("G", "group", "L", 1, 0),
            cue ("M1", "memo", "G", 0, 1),
        };

        CHECK (model::endingAt (last, 2, 0)->id == "G");

        const auto out = model::dropAtDepth (last, 2, last[0], 0.9, 0);
        CHECK (out.kind == model::DropKind::after);
        CHECK (out.container == "L");
    }

    //  A group the next row is still inside is not left: the line is only as far out as it is.
    {
        const std::vector<model::Row> inside {
            cue ("G", "group", "L", 0, 0),
            cue ("M1", "memo", "G", 0, 1),
            cue ("M2", "memo", "G", 1, 1),
        };

        CHECK (model::endingAt (inside, 1, 0)->id == "M1");
    }
}

TEST_CASE ("client: a dragged row lands after, into or on, and a cue can be named by number or name")
{
    /*  model/Reorder.h: the one rule the drawing and the dropping share.
        Rows are built by hand, because what is under test is the arithmetic
        and not the walk. */
    const auto cue = [] (const char* id, const char* kind, const char* parent, int index,
                         const char* number = "", const char* name = "")
    {
        model::Row row;
        row.rowKind = model::RowKind::cue;
        row.id = id;
        row.kind = kind;
        row.parent = parent;
        row.indexInParent = index;
        row.number = number;
        row.name = name;
        row.isGroup = std::string (kind) == "group";
        return row;
    };

    const auto a = cue ("A", "memo", "L", 0, "1", "Thunder");
    const auto b = cue ("B", "fade", "L", 1, "2", "Fade it");
    const auto c = cue ("C", "memo", "L", 2, "3", "Thunder");     // a second Thunder
    const auto g = cue ("G", "group", "L", 3, "4", "Scene");
    const auto inner = cue ("I", "memo", "G", 0, "4.1", "Inside");

    //  AFTER, within one container: the position object.move wants.
    {
        const auto later = model::dropFor (c, a, 0.9);       // A dropped after C: moving later
        CHECK (later.kind == model::DropKind::after);
        CHECK (later.container == "L");
        CHECK (later.index == 2);                             // C's own position: A ends up after C

        const auto earlier = model::dropFor (a, c, 0.9);     // C dropped after A: moving earlier
        CHECK (earlier.kind == model::DropKind::after);
        CHECK (earlier.index == 1);                           // the position after A

        CHECK (model::dropFor (a, b, 0.9).kind == model::DropKind::none);   // B is already after A
        CHECK (model::dropFor (a, a, 0.5).kind == model::DropKind::none);   // onto itself
    }

    //  AFTER, from another container: the position after the row.
    {
        const auto out = model::dropFor (a, inner, 0.9);
        CHECK (out.kind == model::DropKind::after);
        CHECK (out.container == "L");
        CHECK (out.index == 1);
    }

    //  ON a fade aims it; on a group goes inside; the edges of both mean after.
    {
        const auto aim = model::dropFor (b, a, 0.5);
        CHECK (aim.kind == model::DropKind::target);
        CHECK (aim.cueId == "B");

        const auto into = model::dropFor (g, a, 0.5);
        CHECK (into.kind == model::DropKind::into);
        CHECK (into.container == "G");
        CHECK (into.index == -1);

        CHECK (model::dropFor (b, a, 0.1).kind == model::DropKind::after);
        CHECK (model::dropFor (g, a, 0.95).kind == model::DropKind::after);
        CHECK (model::dropFor (a, c, 0.5).kind == model::DropKind::after);   // a memo has no "on"
    }

    /*  A band takes the cue INTO its section when the tree names one, and
        MAKES the section when it does not (2026-09-22). It used to take
        nothing there, which was right while such a band was drawn only for a
        section that had been emptied - there was nothing on screen to aim at
        either way. Now the list grows the missing bands of whichever group is
        being dragged over, so the band is the target and letting go has to
        make the thing being dropped into. */
    {
        model::Row band;
        band.rowKind = model::RowKind::band;
        band.section = model::Section::footer;
        band.parent = "G";

        const auto made = model::dropFor (band, a, 0.5);
        CHECK (made.kind == model::DropKind::footer);
        CHECK (made.cueId == "G");

        band.sectionId = "FOOT";
        const auto into = model::dropFor (band, a, 0.5);
        CHECK (into.kind == model::DropKind::into);
        CHECK (into.container == "FOOT");
        CHECK (into.index == -1);
    }

    //  A row inside a footer is after-able within the footer, and a derived line is not a place.
    {
        auto inFooter = cue ("F1", "memo", "G", 0);
        inFooter.section = model::Section::footer;
        inFooter.sectionId = "FOOT";

        const auto after = model::dropFor (inFooter, a, 0.9);
        CHECK (after.kind == model::DropKind::after);
        CHECK (after.container == "FOOT");
        CHECK (after.index == 1);
        CHECK (model::containerOf (inFooter) == "FOOT");
        CHECK (model::containerOf (a) == "L");

        auto reading = cue ("A", "memo", "G", 0);
        reading.derived = true;
        CHECK (model::dropFor (reading, c, 0.9).kind == model::DropKind::none);

        //  Shift+alt on a group title: into its footer; on a memo: nothing.
        CHECK (model::footerDropFor (g, a).kind == model::DropKind::footer);
        CHECK (model::footerDropFor (g, a).cueId == "G");
        CHECK (model::footerDropFor (a, c).kind == model::DropKind::none);
    }

    //  Said while the hand is in the air, and a timeline group is named as one.
    CHECK (model::describe (model::dropFor (c, a, 0.9), c, false) == "after Thunder");
    CHECK (model::describe (model::dropFor (g, a, 0.5), g, true).rfind ("into Scene - a timeline", 0) == 0);
    CHECK (model::describe (model::dropFor (b, a, 0.5), b, true) == "aim Fade it at it");
    CHECK (model::describe (model::dropFor (a, a, 0.5), a, false).empty());

    /*  AND THE ENGINE LANDS THE CUE WHERE THE LINE WAS DRAWN. The index the
        model computes is handed to the real `object.move`, in a group with a
        header so that raw child indices and member positions differ, and the
        published order is read back: this is the contract between the
        arithmetic above and ShowDocument::move, pinned from the client's side. */
    {
        Rig rig;

        const auto listId = model::readTransport (*rig.publish (0)).listId;
        auto tick = std::int64_t { 1 };

        const auto create = [&] (const std::string& parent, int index, const char* kind, const char* name)
        {
            REQUIRE (rig.apply (tick++, "window", "cue.create",
                                { osc::Value::string (parent), osc::Value::int32 (index),
                                  osc::Value::string (kind), osc::Value::string (name) }).applied == 1);
            return model::createdAt (model::text (*rig.publish (tick),
                                                  (parent == listId ? "/godot/list/" : "/godot/cue/")
                                                    + parent + "/order"), index);
        };

        const auto group = create (listId, 0, "group", "Scene");
        REQUIRE_FALSE (group.empty());
        REQUIRE (rig.apply (tick++, "window", "group.role",
                            { osc::Value::string (group), osc::Value::string ("header") }).applied == 1);

        const auto one = create (group, 0, "memo", "One");
        const auto two = create (group, 1, "memo", "Two");
        const auto three = create (group, 2, "memo", "Three");
        const auto four = create (group, 3, "memo", "Four");
        REQUIRE (model::text (*rig.publish (tick), "/godot/cue/" + group + "/order")
                   == one + " " + two + " " + three + " " + four);

        // Dropping on the group title appends through the actual UI gesture.
        const auto outside = create (listId, 1, "memo", "Outside");
        const auto into = model::dropFor (cue (group.c_str(), "group", listId.c_str(), 0),
                                         cue (outside.c_str(), "memo", listId.c_str(), 1), 0.5);
        REQUIRE (into.kind == model::DropKind::into);
        const auto event = gesture::moveObject (outside, into.container, into.index);
        REQUIRE (rig.apply (tick++, "window", event.command, event.args).applied == 1);
        CHECK (model::text (*rig.publish (tick), "/godot/cue/" + group + "/order")
               == one + " " + two + " " + three + " " + four + " " + outside);
        const auto back = gesture::moveObject (outside, listId, -1);
        REQUIRE (rig.apply (tick++, "window", back.command, back.args).applied == 1);
        rig.document.beginTransaction ("group.wrap", tick, "window", {});
        REQUIRE (rig.apply (tick++, "window", "group.wrap",
                            { osc::Value::string (outside + " " + group),
                              osc::Value::string ("WRAP0001") }).applied == 1);
        CHECK (model::text (*rig.publish (tick), "/godot/cue/WRAP0001/order") == group + " " + outside);
        REQUIRE (rig.apply (tick++, "window", "undo", {}).applied == 1);
        CHECK (model::text (*rig.publish (tick), "/godot/cue/" + group + "/order")
               == one + " " + two + " " + three + " " + four);

        //  Rows as the list would hold them, from the published order.
        const auto rowsOf = [&]
        {
            std::vector<model::Row> built;
            const auto members = model::words (model::text (*rig.publish (tick), "/godot/cue/" + group + "/order"));

            for (std::size_t at = 0; at < members.size(); ++at)
                built.push_back (cue (members[at].c_str(), "memo", group.c_str(), static_cast<int> (at)));

            return built;
        };

        const auto moveBy = [&] (const model::Drop& drop, const std::string& id)
        {
            REQUIRE (drop.kind == model::DropKind::after);
            REQUIRE (rig.apply (tick++, "window", "object.move",
                                { osc::Value::string (id), osc::Value::string (drop.container),
                                  osc::Value::int32 (drop.index) }).applied == 1);
            return model::text (*rig.publish (tick), "/godot/cue/" + group + "/order");
        };

        //  One dropped after Three: moving later lands directly after Three.
        {
            const auto built = rowsOf();
            CHECK (moveBy (model::dropFor (built[2], built[0], 0.9), one) == two + " " + three + " " + one + " " + four);
        }

        //  Four dropped after Two: moving earlier lands directly after Two.
        {
            const auto built = rowsOf();     // two three one four
            CHECK (moveBy (model::dropFor (built[0], built[3], 0.9), four) == two + " " + four + " " + three + " " + one);
        }

        //  One dropped after the last: the end.
        {
            const auto built = rowsOf();     // two four three one -> one is already last: after three is none
            CHECK (model::dropFor (built[2], built[3], 0.9).kind == model::DropKind::none);
            CHECK (moveBy (model::dropFor (built[3], built[0], 0.9), two) == four + " " + three + " " + one + " " + two);
        }
    }

    /*  THE PRESET: alt-drop on a group the cue is inside marks it; a group it
        is not inside is refused here; and the arrows step the mark outward
        and inward through the ancestors, innermost first. */
    {
        const auto outer = cue ("O", "group", "L", 0);
        const auto innerGroup = cue ("I", "group", "O", 0);
        const auto leaf = cue ("X", "memo", "I", 0);
        const auto other = cue ("P", "group", "L", 1);
        const std::vector<model::Row> nested { outer, innerGroup, leaf, other };

        CHECK (model::ancestorsOf ("X", nested) == std::vector<std::string> { "I", "O" });
        CHECK (model::ancestorsOf ("O", nested).empty());

        CHECK (model::presetDropFor (innerGroup, leaf, nested).kind == model::DropKind::preset);
        CHECK (model::presetDropFor (outer, leaf, nested).cueId == "O");
        CHECK (model::presetDropFor (other, leaf, nested).kind == model::DropKind::none);   // not inside it
        CHECK (model::presetDropFor (leaf, leaf, nested).kind == model::DropKind::none);

        //  Up is outward: none -> I -> O -> stays. Down is inward: O -> I -> none -> stays.
        CHECK (model::presetStep ("X", "", +1, nested) == std::optional<std::string> { "I" });
        CHECK (model::presetStep ("X", "I", +1, nested) == std::optional<std::string> { "O" });
        CHECK_FALSE (model::presetStep ("X", "O", +1, nested).has_value());
        CHECK (model::presetStep ("X", "O", -1, nested) == std::optional<std::string> { "I" });
        CHECK (model::presetStep ("X", "I", -1, nested) == std::optional<std::string> { "" });
        CHECK_FALSE (model::presetStep ("X", "", -1, nested).has_value());
        CHECK_FALSE (model::presetStep ("O", "", +1, nested).has_value());    // nothing above it

        /*  A DERIVED LINE DRAGGED: onto another group the cue is inside, or
            its header band, moves the mark; onto the group it names, nothing;
            anywhere else - a member, a stranger group, no row - clears it. */
        model::Row outerHeader;
        outerHeader.rowKind = model::RowKind::band;
        outerHeader.section = model::Section::header;
        outerHeader.parent = "O";

        CHECK (model::presetLineDropFor (&outer, "X", "I", nested).kind == model::DropKind::preset);
        CHECK (model::presetLineDropFor (&outer, "X", "I", nested).cueId == "O");
        CHECK (model::presetLineDropFor (&outerHeader, "X", "I", nested).cueId == "O");
        CHECK (model::presetLineDropFor (&innerGroup, "X", "I", nested).kind == model::DropKind::none);
        CHECK (model::presetLineDropFor (&other, "X", "I", nested).kind == model::DropKind::clearPreset);
        CHECK (model::presetLineDropFor (&leaf, "X", "I", nested).kind == model::DropKind::clearPreset);
        CHECK (model::presetLineDropFor (nullptr, "X", "I", nested).kind == model::DropKind::clearPreset);
        CHECK (model::presetLineDropFor (nullptr, "X", "I", nested).cueId == "X");
    }

    /*  EDITING IN THE LIST: which attribute a column writes, and which column
        is not this cue's to write - a media cue's duration is its file's. */
    CHECK (model::editAttributeFor (model::EditCell::number, "memo") == "number");
    CHECK (model::editAttributeFor (model::EditCell::name, "media") == "name");
    CHECK (model::editAttributeFor (model::EditCell::preWait, "osc") == "preWait");
    CHECK (model::editAttributeFor (model::EditCell::postWait, "group") == "postWait");
    CHECK (model::editAttributeFor (model::EditCell::duration, "fade") == "duration");
    CHECK (model::editAttributeFor (model::EditCell::duration, "transport") == "duration");
    CHECK (model::editAttributeFor (model::EditCell::duration, "media").empty());
    CHECK (model::editAttributeFor (model::EditCell::duration, "memo").empty());
    CHECK (model::editAttributeFor (model::EditCell::none, "memo").empty());

    /*  NAMING A CUE: identifier first, then number, then name - and two cues
        with one name answer nothing rather than one of them. */
    const std::vector<model::Row> rows { a, b, c, g, inner };

    CHECK (model::resolveCueRef ("B", rows) == "B");
    CHECK (model::resolveCueRef ("2", rows) == "B");
    CHECK (model::resolveCueRef ("4.1", rows) == "I");
    CHECK (model::resolveCueRef ("Fade it", rows) == "B");
    CHECK (model::resolveCueRef ("Thunder", rows).empty());    // two of them
    CHECK (model::resolveCueRef ("Nobody", rows).empty());
    CHECK (model::resolveCueRef ("", rows).empty());
}

TEST_CASE ("client: the arrows step the pick through the cues as drawn, past bands and a cue drawn twice, and stop at the ends")
{
    /*  The author, 2026-10-24: with a cue picked for editing, up and down
        change which cue is picked. Rows as the list draws them: a band, and a
        derived line of D under it - D's own row comes later. */
    const auto cue = [] (const char* id, bool derived = false)
    {
        model::Row row;
        row.rowKind = model::RowKind::cue;
        row.id = id;
        row.derived = derived;
        return row;
    };

    model::Row band;
    band.rowKind = model::RowKind::band;
    band.bandKey = "G:header";

    const std::vector<model::Row> rows { cue ("A"), band, cue ("D", true), cue ("B"), cue ("C"), cue ("D") };

    model::Selection picked;

    //  Nothing picked: down takes the first cue, up the last.
    CHECK (picked.step (+1, rows) == "A");
    picked.clear();
    CHECK (picked.step (-1, rows) == "D");

    //  Down from A: past the band and D's derived line, to B; then C, then D's own row.
    picked.set ("A");
    CHECK (picked.step (+1, rows) == "B");
    CHECK (picked.step (+1, rows) == "C");
    CHECK (picked.step (+1, rows) == "D");
    CHECK (picked.ids() == std::vector<std::string> { "D" });

    //  At the end it stays; up from D's own row is C, not the derived line above B.
    CHECK (picked.step (+1, rows) == "D");
    CHECK (picked.step (-1, rows) == "C");
    CHECK (picked.step (-1, rows) == "B");
    CHECK (picked.step (-1, rows) == "A");
    CHECK (picked.step (-1, rows) == "A");

    //  Several picked: the step goes from the anchor and leaves one picked.
    picked.set ("B");
    picked.click ("C", false, true, rows);
    REQUIRE (picked.anchor() == "C");
    CHECK (picked.step (+1, rows) == "D");
    CHECK (picked.ids() == std::vector<std::string> { "D" });
}

//==============================================================================
TEST_CASE ("client: a click picks one, shift extends from the anchor, ctrl toggles, and a band is skipped")
{
    /*  model/Selection.h: the client's own state, so every rule of it can be
        pinned with no engine. Rows as the list draws them: four cues with a
        band between the second and third. */
    const auto cue = [] (const char* id)
    {
        model::Row row;
        row.rowKind = model::RowKind::cue;
        row.id = id;
        return row;
    };

    model::Row band;
    band.rowKind = model::RowKind::band;
    band.bandKey = "G:header";

    const std::vector<model::Row> rows { cue ("A"), cue ("B"), band, cue ("C"), cue ("D") };

    model::Selection picked;
    CHECK (picked.empty());

    picked.click ("B", false, false, rows);
    CHECK (picked.ids() == std::vector<std::string> { "B" });
    CHECK (picked.anchor() == "B");

    //  Shift: everything from the anchor to here, the band not among them.
    picked.click ("D", true, false, rows);
    CHECK (picked.ids() == std::vector<std::string> { "B", "C", "D" });
    CHECK (picked.anchor() == "B");                       // the anchor stays

    //  Ctrl on a picked cue takes it out; the anchor follows what is left.
    picked.click ("B", false, true, rows);
    CHECK (picked.ids() == std::vector<std::string> { "C", "D" });
    CHECK (picked.anchor() == "D");

    //  Ctrl on an unpicked cue adds it and makes it the anchor.
    picked.click ("A", false, true, rows);
    CHECK (picked.ids() == std::vector<std::string> { "C", "D", "A" });
    CHECK (picked.anchor() == "A");
    CHECK (picked.contains ("C"));
    CHECK_FALSE (picked.contains ("B"));

    //  A plain click picks that one alone.
    picked.click ("C", false, false, rows);
    CHECK (picked.ids() == std::vector<std::string> { "C" });

    //  All, then the show loses one: it is not picked any more.
    picked.all (rows);
    CHECK (picked.size() == 4u);
    picked.retain ({ cue ("A"), cue ("B"), cue ("D") });
    CHECK (picked.ids() == std::vector<std::string> { "A", "B", "D" });

    picked.set ({});
    CHECK (picked.empty());
    CHECK (picked.anchor().empty());
}

//==============================================================================
TEST_CASE ("client: several cues inspected together show what they share, and say where they differ")
{
    /*  The page's batch-edit rule (§14.3, 5.12), transcribed: the rows every
        picked cue has and may write, the value they agree on or `mixed`, and
        an address per cue so a commit is N writes. */
    Rig rig;

    const auto listId = model::readTransport (*rig.publish (0)).listId;
    auto tick = std::int64_t { 1 };

    const auto create = [&] (const char* kind, const char* name)
    {
        REQUIRE (rig.apply (tick++, "window", "cue.create",
                            { osc::Value::string (listId), osc::Value::int32 (0),
                              osc::Value::string (kind), osc::Value::string (name) }).applied == 1);
        return model::createdAt (model::text (*rig.publish (tick), "/godot/list/" + listId + "/order"), 0);
    };

    const auto one = create ("memo", "One");
    const auto two = create ("memo", "Two");
    const auto group = create ("group", "Scene");
    const auto snapshot = rig.publish (tick);

    const auto fieldNamed = [] (const model::Inspection& in, const std::string& name) -> const model::Field*
    {
        for (const auto& block : in.blocks)
            for (const auto& field : block.fields)
                if (field.name == name)
                    return &field;

        return nullptr;
    };

    //  One cue is the ordinary inspection.
    CHECK (model::inspectMany (*snapshot, { one }).count == 1);
    CHECK (model::inspectMany (*snapshot, {}).empty());

    //  Two memos: names differ, enabled agrees, and every field writes to both.
    const auto twoMemos = model::inspectMany (*snapshot, { one, two });
    CHECK (twoMemos.count == 2);
    CHECK (twoMemos.cueName == "2 cues");
    CHECK (twoMemos.kind == "memo");
    CHECK (twoMemos.details.empty());                     // a report is one cue's

    const auto* name = fieldNamed (twoMemos, "name");
    REQUIRE (name != nullptr);
    CHECK (name->mixed);
    CHECK (name->value.empty());
    REQUIRE (name->addresses.size() == 2u);
    CHECK (name->addresses[0] == "/godot/cue/" + one + "/name");
    CHECK (name->addresses[1] == "/godot/cue/" + two + "/name");

    const auto* enabled = fieldNamed (twoMemos, "enabled");
    REQUIRE (enabled != nullptr);
    CHECK_FALSE (enabled->mixed);
    CHECK (enabled->value == "true");

    //  And notes are the one field written at length, so they get the tall box.
    const auto* notes = fieldNamed (twoMemos, "notes");
    REQUIRE (notes != nullptr);
    CHECK (notes->control == model::Control::longText);

    //  A memo and a group share the cue rows and not the group's own.
    const auto mixedKinds = model::inspectMany (*snapshot, { one, group });
    CHECK (mixedKinds.kind == "memo + group");
    CHECK (fieldNamed (mixedKinds, "name") != nullptr);
    CHECK (fieldNamed (mixedKinds, "mode") == nullptr);
}

//==============================================================================
TEST_CASE ("client: copied cues come back as a fragment, and paste under new names with their references re-pointed")
{
    /*  Copy and paste, end to end through the two commands (author,
        2026-09-18). A memo and a fade aimed at it are copied; the fragment is
        canonical XML; pasting it makes two NEW cues, the fade aimed at the new
        memo and not the old, and the record carries the names drawn. */
    Rig rig;

    const auto listId = model::readTransport (*rig.publish (0)).listId;
    auto tick = std::int64_t { 1 };

    const auto create = [&] (const char* kind, const char* name)
    {
        REQUIRE (rig.apply (tick++, "window", "cue.create",
                            { osc::Value::string (listId), osc::Value::int32 (0),
                              osc::Value::string (kind), osc::Value::string (name) }).applied == 1);
        return model::createdAt (model::text (*rig.publish (tick), "/godot/list/" + listId + "/order"), 0);
    };

    const auto memo = create ("memo", "Thunder");
    const auto fade = create ("fade", "Fade it");
    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + fade + "/target"),
                          osc::Value::string (memo) }).applied == 1);

    //  Copy: the fragment is where the tree would publish it.
    REQUIRE (rig.apply (tick++, "window", "document.copy",
                        { osc::Value::string (memo + " " + fade) }).applied == 1);

    const auto fragment = rig.document.clipboardText();
    CHECK (fragment.rfind ("<Fragment>", 0) == 0);
    CHECK (fragment.find ("name=\"Thunder\"") != std::string::npos);
    CHECK (fragment.find ("target=\"" + memo + "\"") != std::string::npos);

    const auto before = model::words (model::text (*rig.publish (tick), "/godot/list/" + listId + "/order"));

    //  Paste at the end: two new cues, new names, the fade aimed at the new memo.
    const auto outcome = rig.apply (tick++, "window", "document.paste",
                                    { osc::Value::string (listId),
                                      osc::Value::int32 (static_cast<int> (before.size())),
                                      osc::Value::string (fragment) });
    REQUIRE (outcome.applied == 1);

    const auto snapshot = rig.publish (tick);
    const auto after = model::words (model::text (*snapshot, "/godot/list/" + listId + "/order"));
    REQUIRE (after.size() == before.size() + 2);

    const auto newMemo = after[before.size()];
    const auto newFade = after[before.size() + 1];
    CHECK (newMemo != memo);
    CHECK (newFade != fade);
    CHECK (model::text (*snapshot, "/godot/cue/" + newMemo + "/name") == "Thunder");
    CHECK (model::text (*snapshot, "/godot/cue/" + newFade + "/kind") == "fade");
    CHECK (model::text (*snapshot, "/godot/cue/" + newFade + "/target") == newMemo);

    //  The originals are untouched.
    CHECK (model::text (*snapshot, "/godot/cue/" + fade + "/target") == memo);

    //  Text that is not a fragment is refused, and the show does not move.
    CHECK (rig.apply (tick++, "window", "document.paste",
                      { osc::Value::string (listId), osc::Value::int32 (0),
                        osc::Value::string ("hello") }).applied == 0);
    CHECK (model::words (model::text (*rig.publish (tick), "/godot/list/" + listId + "/order")).size()
             == after.size());
}

//==============================================================================
TEST_CASE ("client: a group copied with the cues in it carries each once, and is the one thing a cut or a delete sends")
{
    /*  The author, 2026-10-17: "Copying items in groups duplicates them after
        the group". Ctrl/⌘-A picks the group and each cue in it; the copy held
        the members twice - inside the group and again after it - and a paste
        made them twice. The engine now copies a cue inside a copied group
        once, inside it; the window's delete sends only the group. */
    Rig rig;

    const auto listId = model::readTransport (*rig.publish (0)).listId;
    auto tick = std::int64_t { 1 };

    const auto create = [&] (const std::string& parent, int index, const char* kind, const char* name)
    {
        REQUIRE (rig.apply (tick++, "window", "cue.create",
                            { osc::Value::string (parent), osc::Value::int32 (index),
                              osc::Value::string (kind), osc::Value::string (name) }).applied == 1);
        const auto order = model::text (*rig.publish (tick), parent == listId ? "/godot/list/" + listId + "/order"
                                                                                : "/godot/cue/" + parent + "/order");
        return model::createdAt (order, index);
    };

    const auto group = create (listId, 0, "group", "Scene");
    const auto first = create (group, 0, "memo", "Rain");
    const auto second = create (group, 1, "memo", "Wind");
    const auto after = create (listId, 1, "memo", "After");
    REQUIRE (model::text (*rig.publish (tick), "/godot/cue/" + first + "/parent") == group);

    //  Copied as ctrl/⌘-A picks them: the group, the cues in it, the cue after it.
    REQUIRE (rig.apply (tick++, "window", "document.copy",
                        { osc::Value::string (group + " " + first + " " + second + " " + after) }).applied == 1);

    const auto fragment = rig.document.clipboardText();
    const auto count = [&fragment] (const std::string& what)
    {
        std::size_t found = 0;

        for (auto at = fragment.find (what); at != std::string::npos; at = fragment.find (what, at + 1))
            ++found;

        return found;
    };

    CHECK (count ("name=\"Rain\"") == 1u);
    CHECK (count ("name=\"Wind\"") == 1u);
    CHECK (count ("name=\"After\"") == 1u);

    //  Pasted at the end: one new group holding two cues, and one memo after it - nothing loose between.
    const auto before = model::words (model::text (*rig.publish (tick), "/godot/list/" + listId + "/order"));
    REQUIRE (rig.apply (tick++, "window", "document.paste",
                        { osc::Value::string (listId), osc::Value::int32 (static_cast<int> (before.size())),
                          osc::Value::string (fragment) }).applied == 1);

    const auto snapshot = rig.publish (tick);
    const auto now = model::words (model::text (*snapshot, "/godot/list/" + listId + "/order"));
    REQUIRE (now.size() == before.size() + 2);

    const auto newGroup = now[before.size()];
    CHECK (model::text (*snapshot, "/godot/cue/" + newGroup + "/kind") == "group");
    CHECK (model::words (model::text (*snapshot, "/godot/cue/" + newGroup + "/order")).size() == 2u);
    CHECK (model::text (*snapshot, "/godot/cue/" + now[before.size() + 1] + "/name") == "After");

    //  The window's side: of the group, its cues and the one after, the group and the one after are sent.
    model::ShowModel show;
    show.refresh (*snapshot, listId);

    model::Selection picked;
    picked.all (show.rows());
    REQUIRE (picked.contains (first));

    const auto outermost = picked.outermost (show.rows());
    CHECK (std::find (outermost.begin(), outermost.end(), group) != outermost.end());
    CHECK (std::find (outermost.begin(), outermost.end(), first) == outermost.end());
    CHECK (std::find (outermost.begin(), outermost.end(), second) == outermost.end());
    CHECK (std::find (outermost.begin(), outermost.end(), after) != outermost.end());

    //  A cue picked without its group is sent as itself.
    picked.set (first);
    CHECK (picked.outermost (show.rows()) == std::vector<std::string> { first });
}

//==============================================================================
TEST_CASE ("client: a list is removed by its id - never the show's last cue list, a cart always, GO falling to the list left (§85)")
{
    /*  The author, 2026-10-18: "There should be a menu item in edit to remove
        a cuelist. There can't be less than one cuelist." */
    std::vector<model::ListTab> tabs { { "L1", "Main", false }, { "C1", "Pads", true } };
    CHECK_FALSE (model::mayRemoveList (tabs, "L1"));
    CHECK (model::mayRemoveList (tabs, "C1"));
    CHECK_FALSE (model::mayRemoveList (tabs, "NOWHERE1"));
    tabs.push_back ({ "L2", "Act 2", false });
    CHECK (model::mayRemoveList (tabs, "L1"));

    Rig rig;
    const auto first = model::readTransport (*rig.publish (0)).listId;
    REQUIRE (! first.empty());
    auto tick = std::int64_t { 1 };

    const auto idNamed = [&] (const std::string& name)
    {
        for (const auto& tab : model::readListTabs (*rig.publish (tick)))
            if (tab.name == name)
                return tab.id;

        return std::string {};
    };

    //  The show's last cue list: refused, and still there.
    CHECK (rig.apply (tick++, "window", "object.delete", { osc::Value::string (first) }).applied == 0);
    CHECK (rig.document.findById (first).isValid());
    CHECK (rig.document.remove (first).reason == std::string ("last-list"));

    //  A cart beside it goes.
    REQUIRE (rig.apply (tick++, "window", "list.create", { osc::Value::string ("Pads"), osc::Value::string (""),
                                                          osc::Value::string ("kind"), osc::Value::string ("cart") }).applied == 1);
    const auto cart = idNamed ("Pads");
    REQUIRE (! cart.empty());
    CHECK (rig.apply (tick++, "window", "object.delete", { osc::Value::string (cart) }).applied == 1);
    CHECK_FALSE (rig.document.findById (cart).isValid());

    //  Beside a second cue list either may go - GO's own too, and GO falls to the one left.
    REQUIRE (rig.apply (tick++, "window", "list.create", { osc::Value::string ("Act 2") }).applied == 1);
    const auto second = idNamed ("Act 2");
    REQUIRE (! second.empty());
    CHECK (model::readTransport (*rig.publish (tick)).listId == first);

    CHECK (rig.apply (tick++, "window", "object.delete", { osc::Value::string (first) }).applied == 1);
    CHECK (model::readTransport (*rig.publish (tick)).listId == second);

    //  And then the one left is the last: refused.
    CHECK (rig.apply (tick++, "window", "object.delete", { osc::Value::string (second) }).applied == 0);

    //  One undo brings the first back.
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.document.findById (first).isValid());
}

//==============================================================================
TEST_CASE ("client: an OSC cue's messages read as a grid - a family a table, a channel a column, a parameter a row")
{
    /*  The author, 2026-10-17: "the same grid as the scope of WFS-DIY with the
        columns relevant to the cue and the values in the cells where
        something was recorded ... Don't add columns." (namespace draft §80) */
    const auto row = [] (const std::string& address, const std::string& value,
                         std::vector<std::pair<char, std::string>> values)
    {
        model::OscMessageRow made;
        made.base = "/godot/message/" + address + "/";
        made.address = address;
        made.value = value;

        for (const auto& [tag, payload] : values)
        {
            model::OscArgument arg;
            arg.tag = tag;
            arg.payload = payload;
            made.args.push_back (arg);
        }

        return made;
    };

    model::OscMessagesReading reading;
    reading.cueId = "OSC00001";
    reading.rows = { row ("/wfs/input/3/positionX", "f:0.5", { { 'f', "0.5" } }),
                     row ("/wfs/input/10/positionX", "f:1", { { 'f', "1" } }),
                     row ("/wfs/input/3/positionY", "f:-2", { { 'f', "-2" } }),
                     row ("/wfs/input/1/eq/2/gain", "f:3", { { 'f', "3" } }),
                     row ("/wfs/input/snapshot/load", "s:\"Act 1\"", { { 's', "Act 1" } }),
                     row ("/wfs/effect/2/mix", "i:4 i:5", { { 'i', "4" }, { 'i', "5" } }) };

    //  Where an address sits: the first number is the channel, never the first or last segment.
    const auto place = model::gridPlaceOf ("/wfs/input/1/eq/2/gain");
    REQUIRE (place.has_value());
    CHECK (place->family == "/wfs/input");
    CHECK (place->column == "1");
    CHECK (place->parameter == "eq/2/gain");
    CHECK_FALSE (model::gridPlaceOf ("/wfs/input/snapshot/load").has_value());
    CHECK_FALSE (model::gridPlaceOf ("/3/x").has_value());
    CHECK_FALSE (model::gridPlaceOf ("/wfs/input/3").has_value());

    const auto grid = model::gridOf (reading);
    REQUIRE (grid.tables.size() == 2u);
    CHECK (grid.outside == 1u);

    //  The channels the cue holds and no others, in their order as numbers; the parameters as they came.
    const auto& inputs = grid.tables[0];
    CHECK (inputs.family == "/wfs/input");
    CHECK (inputs.columns == std::vector<std::string> { "1", "3", "10" });
    CHECK (inputs.parameters == std::vector<std::string> { "positionX", "positionY", "eq/2/gain" });

    CHECK (inputs.cells[0][1] == 0);      // positionX of 3
    CHECK (inputs.cells[0][2] == 1);      // positionX of 10
    CHECK (inputs.cells[1][1] == 2);      // positionY of 3
    CHECK (inputs.cells[2][0] == 3);      // eq/2/gain of 1
    CHECK (inputs.cells[0][0] == -1);     // nothing recorded: an empty cell
    CHECK (inputs.cells[1][2] == -1);

    CHECK (grid.tables[1].family == "/wfs/effect");
    CHECK (grid.tables[1].columns == std::vector<std::string> { "2" });

    //  A cell's words, and what typing in it writes - at the values' own types.
    CHECK (model::cellText (reading.rows[0]) == "0.5");
    CHECK (model::cellText (reading.rows[5]) == "4 5");
    CHECK (model::cellEdit (reading.rows[0], "0.25") == std::optional<std::string> ("f:0.25"));
    CHECK_FALSE (model::cellEdit (reading.rows[0], "loud").has_value());
    CHECK (model::cellEdit (reading.rows[5], "6 7") == std::optional<std::string> ("i:6 i:7"));
    CHECK_FALSE (model::cellEdit (reading.rows[5], "6").has_value());
    CHECK (model::cellEdit (reading.rows[4], "Act 2 bis") == std::optional<std::string> ("s:\"Act 2 bis\""));
}

//==============================================================================
TEST_CASE ("client: every curve of a sound pastes onto a sound only, and one curve onto a curve of its own kind (namespace draft 174)")
{
    model::PartClip curves;
    curves.parts = "curves";
    curves.element = "Media";
    curves.sourceId = "CUE00001";

    CHECK (model::takesPart (curves, "media"));
    CHECK_FALSE (model::takesPart (curves, "mic"));
    CHECK_FALSE (model::takesPart (curves, "video"));

    //  BTQ, his pick: a level onto a level, a pan onto a pan, a number onto the same number.
    const model::CurveClip level { "level", "Send to Reverb", "Rain", { { 0.0, -6.0 } } };
    CHECK (model::curveFits (level, "level"));
    CHECK_FALSE (model::curveFits (level, "pan"));
    CHECK_FALSE (model::curveFits (level, "eqB1Gain"));
    CHECK_FALSE (model::curveFits ({}, ""));
}

TEST_CASE ("client: the foot copies the part it shows, and pastes it onto the picked cues that take it")
{
    /*  Copy and Paste on the foot (namespace draft §38): each panel's part,
        a copied part read back off the clipboard by its two landmarks, the
        picked cues of a kind that takes it - never the cue it came from - and
        the paste as the window sends it. */
    CHECK (model::partForPanel (model::Subject::Kind::waveform) == "time");
    CHECK (model::partForPanel (model::Subject::Kind::eq) == "eq");
    CHECK (model::partForPanel (model::Subject::Kind::sends) == "sends");
    CHECK (model::partForPanel (model::Subject::Kind::fx) == "fx");
    CHECK (model::partForPanel (model::Subject::Kind::timeline).empty());
    CHECK (model::partForPanel (model::Subject::Kind::fade).empty());

    Rig rig;

    const auto listId = model::readTransport (*rig.publish (0)).listId;
    auto tick = std::int64_t { 1 };

    const auto create = [&] (const char* kind, const char* name)
    {
        REQUIRE (rig.apply (tick++, "window", "cue.create",
                            { osc::Value::string (listId), osc::Value::int32 (0),
                              osc::Value::string (kind), osc::Value::string (name) }).applied == 1);
        return model::createdAt (model::text (*rig.publish (tick), "/godot/list/" + listId + "/order"), 0);
    };

    const auto rain = create ("media", "Rain");
    const auto wind = create ("media", "Wind");
    const auto memo = create ("memo", "Note");
    const auto movie = create ("video", "Clip");

    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + rain + "/eqB1Gain"),
                          osc::Value::string ("4.5") }).applied == 1);

    const auto copy = gesture::copyPart ("eq", rain);
    REQUIRE (rig.apply (tick++, copy.origin, copy.command, copy.args).applied == 1);

    const auto fragment = rig.document.partClipboardText();
    const auto clip = model::readPartClip (fragment);
    REQUIRE (clip.isPart());
    CHECK (clip.parts == "eq");
    CHECK (clip.element == "Media");
    CHECK (clip.sourceId == rain);

    CHECK (model::takesPart (clip, "media"));
    CHECK (model::takesPart (clip, "mic"));
    CHECK_FALSE (model::takesPart (clip, "video"));
    CHECK_FALSE (model::takesPart (clip, "memo"));

    /*  Cues are not part of one, and words are not either. */
    CHECK_FALSE (model::readPartClip ("<Fragment>\n  <Media id=\"X\"/>\n</Fragment>\n").isPart());
    CHECK_FALSE (model::readPartClip ("hello").isPart());

    const auto snapshot = rig.publish (tick);

    /*  The panel's cue among several picked: every one that takes it, the
        source passed over. Not among them: the panel's cue alone. */
    CHECK (model::pasteTargets (*snapshot, clip, wind, { rain, wind, memo, movie })
             == std::vector<std::string> { wind });
    CHECK (model::pasteTargets (*snapshot, clip, wind, { memo, movie })
             == std::vector<std::string> { wind });
    CHECK (model::pasteTargets (*snapshot, clip, rain, {}).empty());

    const auto paste = gesture::pastePart (fragment, { wind });
    REQUIRE (rig.apply (tick++, paste.origin, paste.command, paste.args).applied == 1);
    CHECK (model::text (*rig.publish (tick), "/godot/cue/" + wind + "/eqB1Gain") == "4.5");

    /*  A chain only between cues of one kind (WU). */
    model::PartClip chain;
    chain.parts = "fx";
    chain.element = "Media";
    CHECK (model::takesPart (chain, "media"));
    CHECK_FALSE (model::takesPart (chain, "mic"));
}

//==============================================================================
TEST_CASE ("client: an output's trim and DCA are read, and a DCA that counts twice is said in words")
{
    /*  Namespace draft §38: each output's trim and DCA on its row, the trim
        in no locale's spelling, and WQ's sentence when an output's DCA also
        marks a cue routed to it - by a direct out or by a send. */
    model::OutputRow row;
    row.trimDb = 0.0;
    CHECK (row.trimWord() == "0 dB");
    row.trimDb = -3.0;
    CHECK (row.trimWord() == "-3 dB");
    row.trimDb = 1.5;
    CHECK (row.trimWord() == "+1.5 dB");
    row.trimDb = -0.04;
    CHECK (row.trimWord() == "0 dB");

    Rig rig;
    auto tick = std::int64_t { 1 };

    const auto applied = [&] (const auto& event)
    {
        REQUIRE (rig.apply (tick++, event.origin, event.command, event.args).applied == 1);
    };

    const auto before = model::readOutputs (*rig.publish (tick));
    applied (gesture::createBus ("direct", 2, -1));
    applied (gesture::createBus ("mix", 2, -1));
    applied (gesture::createDca ("Music"));

    auto snapshot = rig.publish (tick);
    const auto outputs = model::readOutputs (*snapshot);
    REQUIRE (outputs.size() == before.size() + 2);

    const auto front = outputs[before.size()].id;
    const auto reverb = outputs[before.size() + 1].id;
    const auto dcas = model::readDcas (*snapshot);
    REQUIRE (! dcas.empty());
    const auto music = dcas.back().id;

    applied (gesture::setNode ("/godot/bus/" + front + "/trim", "-4.5"));
    applied (gesture::setNode ("/godot/bus/" + front + "/dca", music));

    snapshot = rig.publish (tick);
    const auto read = model::readOutputs (*snapshot);
    CHECK (read[before.size()].trimWord() == "-4.5 dB");
    CHECK (read[before.size()].dca == music);

    //  A trim the tree writes with an exponent ("1e-04") is read as itself, not as 1 dB (audit 2026-12-02).
    applied (gesture::setNode ("/godot/bus/" + reverb + "/trim", "0.0001"));
    CHECK (model::readOutputs (*rig.publish (tick))[before.size() + 1].trimDb == doctest::Approx (0.0001));

    //  Nothing routed there is marked yet: nothing to say.
    CHECK (model::dcaTwiceSentences (*snapshot, read, model::readDcas (*snapshot)).empty());

    const auto listId = model::readTransport (*snapshot).listId;
    REQUIRE (rig.apply (tick++, "window", "cue.create",
                        { osc::Value::string (listId), osc::Value::int32 (0),
                          osc::Value::string ("media"), osc::Value::string ("Song") }).applied == 1);
    const auto song = model::createdAt (model::text (*rig.publish (tick), "/godot/list/" + listId + "/order"), 0);

    applied (gesture::setNode ("/godot/cue/" + song + "/dca", music));
    applied (gesture::setNode ("/godot/cue/" + song + "/directOut", front));

    snapshot = rig.publish (tick);
    const auto twice = model::dcaTwiceSentences (*snapshot, model::readOutputs (*snapshot), model::readDcas (*snapshot));
    REQUIRE (twice.size() == 1);
    CHECK (twice[0].find ("Music also trims 1 cue played through") == 0);
    CHECK (twice[0].find ("counts twice") != std::string::npos);

    /*  A send into a mix marked with the same DCA is the same story. */
    applied (gesture::setNode ("/godot/bus/" + reverb + "/dca", music));
    REQUIRE (rig.apply (tick++, "window", "send.create",
                        { osc::Value::string (song), osc::Value::string (reverb) }).applied == 1);

    snapshot = rig.publish (tick);
    CHECK (model::dcaTwiceSentences (*snapshot, model::readOutputs (*snapshot), model::readDcas (*snapshot)).size() == 2);
}

//==============================================================================
TEST_CASE ("client: cue templates are offered in the Add lists, and a cue is born from one")
{
    /*  Namespace draft §38: a template saved from a cue, read off the tree
        with what it carries in words; "+ media" opens a list of files or
        templates; a picture's templates join "+ video"; a picked cue is
        offered the templates of its own kind; and a cue born from one, its
        file given, plays it with the template's settings. */
    CHECK (model::opensList ("media"));

    Rig rig;
    const auto listId = model::readTransport (*rig.publish (0)).listId;
    auto tick = std::int64_t { 1 };

    REQUIRE (rig.apply (tick++, "window", "cue.create",
                        { osc::Value::string (listId), osc::Value::int32 (0),
                          osc::Value::string ("media"), osc::Value::string ("Voice") }).applied == 1);
    const auto voice = model::createdAt (model::text (*rig.publish (tick), "/godot/list/" + listId + "/order"), 0);

    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + voice + "/level"), osc::Value::string ("-6") }).applied == 1);

    /*  No template yet: the files, the LTC line after them (namespace draft
        §59, TC.8), and a word on how a template is made - kept, though the
        list has two lines now, and placed before the timecode part rather
        than under it, where it would read as being about the code. */
    auto choices = model::mediaChoices (*rig.publish (tick));
    REQUIRE (choices.size() == 3);
    CHECK (choices[0].cueTemplate.empty());

    /*  AND THE MULTICHANNEL LINE (namespace draft 156, BMG, BMI): a sound
        cue's own, under the files - the same chooser, what is chosen born
        sent to the matrix. */
    CHECK (choices[1].label == "Multichannel files...");
    CHECK (choices[1].kind == "media");
    CHECK (choices[1].settings == model::Settings { { "multichannel", "matrix" } });
    CHECK (choices[1].cueTemplate.empty());

    CHECK (choices[2].kind == "timecode");
    CHECK (choices[2].cueTemplate.empty());

    {
        const auto lines = model::mediaMenu (choices, "at the end");
        const auto note = std::find_if (lines.begin(), lines.end(), [] (const model::MenuLine& line)
                                        { return line.text.find ("Save as template") != std::string::npos; });
        const auto code = std::find_if (lines.begin(), lines.end(), [] (const model::MenuLine& line)
                                        { return line.kind == model::MenuLine::Kind::header && line.text == "Timecode"; });

        REQUIRE (note != lines.end());
        CHECK (note->kind == model::MenuLine::Kind::note);
        REQUIRE (code != lines.end());
        CHECK (note < code);
    }

    const auto save = gesture::createCueTemplate ("Voice", voice);
    REQUIRE (rig.apply (tick++, save.origin, save.command, save.args).applied == 1);

    auto snapshot = rig.publish (tick);
    const auto templates = model::readCueTemplates (*snapshot);
    REQUIRE (templates.size() == 1);
    CHECK (templates[0].name == "Voice");
    CHECK (templates[0].kind == "media");
    CHECK (templates[0].kindWord() == "audio cue");
    CHECK (templates[0].carriesWords().find ("level") != std::string::npos);

    choices = model::mediaChoices (*snapshot);
    REQUIRE (choices.size() == 4);
    CHECK (choices[2].cueTemplate == templates[0].id);
    CHECK (choices[2].section == "From a template");
    CHECK (choices[3].kind == "timecode");

    //  A template now, so no word on how one is made.
    for (const auto& line : model::mediaMenu (choices, "at the end"))
        CHECK (line.text.find ("Save as template") == std::string::npos);

    //  A picked media cue may take it; a picture may not.
    CHECK (model::templatesFor (templates, "media", "").size() == 1);
    CHECK (model::templatesFor (templates, "video", "movie").empty());

    //  Born from it, its file given, in one step.
    const auto make = gesture::createCueFrom (listId, 1, templates[0].id, "Second voice", { { "file", "two.wav" } });
    REQUIRE (rig.apply (tick++, make.origin, make.command, make.args).applied == 1);

    snapshot = rig.publish (tick);
    const auto second = model::createdAt (model::text (*snapshot, "/godot/list/" + listId + "/order"), 1);
    CHECK (model::text (*snapshot, "/godot/cue/" + second + "/name") == "Second voice");
    CHECK (model::text (*snapshot, "/godot/cue/" + second + "/file") == "two.wav");
    CHECK (model::text (*snapshot, "/godot/cue/" + second + "/level") == "-6");

    /*  AN IMPORT CARRIES IT: the cue it asks for is to be born from it. */
    model::MediaImports imports;
    imports.add (listId, -1, model::text (*snapshot, "/godot/list/" + listId + "/order"), { "C:/a.wav" },
                 templates[0].id);
    CHECK_FALSE (imports.idle());
}

//==============================================================================
TEST_CASE ("client: a fold is recorded with the show, and a rebuilt list opens folded the way it was left")
{
    /*  The author (2026-09-18): "fold state should be recorded in project
        file." The flag is a state row on the group; the model seeds its fold
        set from it when it rebuilds, so a show opens as it was left. */
    Rig rig { "groups" };

    auto tick = std::int64_t { 1 };
    const auto listId = model::readTransport (*rig.publish (0)).listId;

    model::ShowModel show;
    REQUIRE (show.refresh (*rig.publish (0), listId));

    std::string group;

    for (const auto& row : show.rows())
        if (row.rowKind == model::RowKind::cue && row.isGroup)
        {
            group = row.id;
            break;
        }

    REQUIRE_FALSE (group.empty());
    CHECK (show.foldAddress (group) == "/godot/cue/" + group + "/folded");
    CHECK (show.foldAddress (listId + "/persistent") == "/godot/list/" + listId + "/persistentFolded");
    CHECK (show.foldAddress (group + "/header") == "/godot/cue/" + group + "/headerFolded");

    const auto drawnOpen = show.rows().size();

    //  The flag is a state row, so it is written like the standby is.
    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + group + "/folded"),
                          osc::Value::boolean (true) }).applied == 1);

    //  A state write moves no revision; an edit does, and the rebuild reads the flag.
    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + group + "/name"),
                          osc::Value::string ("Folded away") }).applied == 1);

    model::ShowModel reopened;
    REQUIRE (reopened.refresh (*rig.publish (tick), listId));
    CHECK (reopened.isShut (group));
    CHECK (reopened.rows().size() < drawnOpen);           // its members are not drawn
}

//==============================================================================
TEST_CASE ("client: a cue marked as a group's preset appears in that group's header band, as a reading")
{
    /*  The author (2026-09-18): "the headers are not updated when adding an
        element to them for preloading." The engine publishes the cues whose
        `preset` names a group as `headerDerived`; the model draws them after
        the header's own lines, marked derived, while the cue's own row keeps
        its place and the index. */
    Rig rig { "groups" };

    auto tick = std::int64_t { 1 };
    const auto listId = model::readTransport (*rig.publish (0)).listId;

    model::ShowModel show;
    REQUIRE (show.refresh (*rig.publish (0), listId));

    //  A group, and a member inside it.
    std::string group, member;

    for (const auto& row : show.rows())
    {
        if (row.rowKind != model::RowKind::cue)
            continue;

        if (group.empty() && row.isGroup)
            group = row.id;
        else if (! group.empty() && row.parent == group && row.section == model::Section::member)
        {
            member = row.id;
            break;
        }
    }

    REQUIRE_FALSE (group.empty());
    REQUIRE_FALSE (member.empty());

    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + member + "/preset"),
                          osc::Value::string (group) }).applied == 1);

    REQUIRE (show.refresh (*rig.publish (tick), listId));

    auto derivedRows = 0, ownRows = 0;
    auto bandSeen = false;

    for (const auto& row : show.rows())
    {
        if (row.rowKind == model::RowKind::band && row.parent == group && row.section == model::Section::header)
            bandSeen = true;

        if (row.rowKind == model::RowKind::cue && row.id == member)
        {
            if (row.derived) ++derivedRows;
            else             ++ownRows;
        }
    }

    CHECK (bandSeen);
    CHECK (derivedRows == 1);
    CHECK (ownRows == 1);

    //  The index points at the cue's own row, not the reading of it.
    const auto at = show.indexOf (member);
    REQUIRE (at >= 0);
    CHECK_FALSE (show.rows()[static_cast<std::size_t> (at)].derived);
}

//==============================================================================
TEST_CASE ("client: a member dropped on its own group's header band is marked and stays, and a cue from outside is moved in")
{
    /*  Namespace draft §30, decision QZ. The author dragged cues into a header
        expecting them to be got ready there, and they were MOVED: out of the
        body, and played audibly before the members at the GO. A member let go
        on its own group's header band, at any depth, is now marked instead -
        one write to its `preset` - and stays where it was; anything else on
        that band is moved into the header as before. Read on `descent`: Scene
        holds a header, a nested Inner, a member after it, and a footer. */
    Rig rig { "descent" };

    auto tick = std::int64_t { 1 };
    const auto listId = model::readTransport (*rig.publish (0)).listId;

    model::ShowModel show;
    REQUIRE (show.refresh (*rig.publish (0), listId));

    const auto rowAt = [&show] (const std::string& id) -> const model::Row&
    {
        const auto found = show.indexOf (id);
        REQUIRE (found >= 0);
        return show.rows()[static_cast<std::size_t> (found)];
    };

    const auto bandOf = [&show] (const std::string& group, model::Section which)
    {
        for (std::size_t row = 0; row < show.rows().size(); ++row)
            if (show.rows()[row].rowKind == model::RowKind::band && show.rows()[row].parent == group
                  && show.rows()[row].section == which)
                return row;

        return show.rows().size();
    };

    auto sceneBand = bandOf ("BBBB2222", model::Section::header);
    REQUIRE (sceneBand < show.rows().size());
    REQUIRE (show.rows()[sceneBand].sectionId == "HDR30000");

    //  A member two groups down is marked for Scene, wherever across the band the hand is.
    for (const auto x : { 0, 1, 2, 3 })
    {
        CAPTURE (x);
        const auto drop = model::dropAtDepth (show.rows(), sceneBand, rowAt ("DDDD6666"), 0.5, x);
        CHECK (drop.kind == model::DropKind::preset);
        CHECK (drop.cueId == "BBBB2222");
        CHECK (model::dropTone (drop.kind) == "drop-header");
    }

    //  And a member directly in Scene.
    CHECK (model::dropAtDepth (show.rows(), sceneBand, rowAt ("FFFF8888"), 0.5, 1).kind
             == model::DropKind::preset);

    //  From outside the group, and from its own footer, it is still a move into the header.
    for (const auto* id : { "AAAA1111", "FTR91000", "GGGG9999" })
    {
        CAPTURE (id);
        const auto drop = model::dropAtDepth (show.rows(), sceneBand, rowAt (id), 0.5, 1);
        CHECK (drop.kind == model::DropKind::into);
        CHECK (drop.container == "HDR30000");
        CHECK_FALSE (model::headerMarkFor (show.rows()[sceneBand], rowAt (id), show.rows()).has_value());
    }

    //  A cue of the header itself is moved within it, and after a header row is still a place in it.
    CHECK (model::dropAtDepth (show.rows(), sceneBand, rowAt ("HDR40000"), 0.5, 2).kind
             == model::DropKind::into);
    {
        const auto afterRow = model::dropAtDepth (show.rows(), static_cast<std::size_t> (show.indexOf ("HDR40000")),
                                                  rowAt ("DDDD6666"), 0.9, 2);
        CHECK (afterRow.kind == model::DropKind::after);
        CHECK (afterRow.container == "HDR30000");
    }

    //  The footer's band is not a mark, whoever is dropped on it.
    {
        const auto footer = bandOf ("BBBB2222", model::Section::footer);
        REQUIRE (footer < show.rows().size());
        CHECK_FALSE (model::headerMarkFor (show.rows()[footer], rowAt ("DDDD6666"), show.rows()).has_value());
    }

    //  Said in the air with the group's name, and that the cue stays where it is.
    const auto mark = model::dropAtDepth (show.rows(), sceneBand, rowAt ("DDDD6666"), 0.5, 2);
    REQUIRE (mark.kind == model::DropKind::preset);
    CHECK (model::describe (mark, model::groupNamedBy (mark, show.rows()[sceneBand], show.rows()), false)
             == "prepare it in Scene's header, keeping it in its place");

    /*  LETTING GO IS ONE `node.set` OF THE CUE'S `preset`, through the real
        command: the cue stays in Inner, nothing moves into the header, and
        the engine publishes the reading of the mark at once. */
    const auto write = gesture::setNode ("/godot/cue/DDDD6666/preset", mark.cueId);
    REQUIRE (rig.apply (tick++, write.origin, write.command, write.args).applied == 1);

    const auto marked = rig.publish (tick);
    CHECK (model::text (*marked, "/godot/cue/DDDD6666/preset") == "BBBB2222");
    CHECK (model::text (*marked, "/godot/cue/BBBB2222/headerDerived") == "DDDD6666");
    CHECK (model::text (*marked, "/godot/cue/CCCC5555/order") == "DDDD6666 EEEE7777");
    CHECK (model::text (*marked, "/godot/cue/BBBB2222/headerOrder") == "HDR40000");

    //  And the list draws it on the next pass: the reading under Scene's header, the cue in Inner.
    REQUIRE (show.refresh (*marked, listId));
    sceneBand = bandOf ("BBBB2222", model::Section::header);
    REQUIRE (sceneBand < show.rows().size());
    CHECK (show.rows()[sceneBand].count == 2u);

    auto readings = 0;

    for (const auto& row : show.rows())
        if (row.rowKind == model::RowKind::cue && row.id == "DDDD6666" && row.derived)
        {
            ++readings;
            CHECK (row.section == model::Section::header);
            CHECK (row.parent == "BBBB2222");
        }

    CHECK (readings == 1);
    CHECK_FALSE (rowAt ("DDDD6666").derived);
    CHECK (rowAt ("DDDD6666").parent == "CCCC5555");
    CHECK (rowAt ("DDDD6666").section == model::Section::member);
    CHECK (rowAt ("DDDD6666").preset == "BBBB2222");

    //  Dropped there again: nothing to write, and said.
    {
        const auto again = model::dropAtDepth (show.rows(), sceneBand, rowAt ("DDDD6666"), 0.5, 2);
        CHECK (again.kind == model::DropKind::none);
        CHECK (again.refused == "already prepared in Scene's header");
        CHECK (model::describe (again, show.rows()[sceneBand], false) == "already prepared in Scene's header");
    }

    /*  INNER HAS NO HEADER, so its band is the one a drag grows over its
        title, built here by hand: the mark moves inward onto it, while
        Scene's other member - not inside Inner - makes Inner's header and is
        moved into it, said with Inner's name and not the band's word. */
    model::Row innerBand;
    innerBand.rowKind = model::RowKind::band;
    innerBand.section = model::Section::header;
    innerBand.parent = "CCCC5555";
    innerBand.name = "header";
    innerBand.depth = 2;

    const auto inward = model::headerMarkFor (innerBand, rowAt ("DDDD6666"), show.rows());
    REQUIRE (inward.has_value());
    CHECK (inward->kind == model::DropKind::preset);
    CHECK (inward->cueId == "CCCC5555");

    CHECK_FALSE (model::headerMarkFor (innerBand, rowAt ("FFFF8888"), show.rows()).has_value());
    const auto made = model::dropFor (innerBand, rowAt ("FFFF8888"), 0.5);
    CHECK (made.kind == model::DropKind::header);
    CHECK (made.cueId == "CCCC5555");
    CHECK (model::describe (made, model::groupNamedBy (made, innerBand, show.rows()), false)
             == "into Inner's header");

    //  And the menu's first item takes the mark off: the reading goes, the cue never moved.
    const auto clear = gesture::setNode ("/godot/cue/DDDD6666/preset", "");
    REQUIRE (rig.apply (tick++, clear.origin, clear.command, clear.args).applied == 1);
    CHECK (model::text (*rig.publish (tick), "/godot/cue/BBBB2222/headerDerived").empty());
    CHECK (model::text (*rig.publish (tick), "/godot/cue/CCCC5555/order") == "DDDD6666 EEEE7777");
}

//==============================================================================
TEST_CASE ("client: a cue's preset is a menu of the groups around it, innermost first, and over several only theirs in common")
{
    /*  Namespace draft §30, decision QZ - the author: "I could not see a
        header/preset toggle in the cues." The row was a bare box wanting a
        group's identifier. It is a menu now: not prepared ahead, then the
        cue's own group, then each group outside it, read by number and name
        and written as the identifier. */
    Rig rig { "descent" };

    auto tick = std::int64_t { 1 };
    const auto snapshot = rig.publish (0);

    using Choices = std::vector<std::pair<std::string, std::string>>;

    const auto presetIn = [] (const model::Inspection& in) -> model::Field
    {
        for (const auto& block : in.blocks)
            for (const auto& field : block.fields)
                if (field.name == "preset")
                {
                    CHECK (block.heading == "in the list");
                    return field;
                }

        FAIL_CHECK ("no preset row");
        return model::Field {};
    };

    const auto none = std::pair<std::string, std::string> { "", "not prepared ahead" };
    const auto scene = std::pair<std::string, std::string> { "BBBB2222", "2 Scene" };
    const auto inner = std::pair<std::string, std::string> { "CCCC5555", "2.1 Inner" };

    //  Two groups down: its own group first, then the one outside it.
    {
        const auto field = presetIn (model::inspect (*snapshot, "DDDD6666"));
        CHECK (field.control == model::Control::groupRef);
        CHECK (field.writable);
        CHECK (field.address == "/godot/cue/DDDD6666/preset");
        CHECK (field.value.empty());
        CHECK (field.choices == Choices { none, inner, scene });
    }

    //  At the top of the list there is nothing around it but the list.
    CHECK (presetIn (model::inspect (*snapshot, "AAAA1111")).choices == Choices { none });

    //  A header's cue and a footer's are under their group as a member is; a group is offered the ones outside it.
    CHECK (presetIn (model::inspect (*snapshot, "HDR40000")).choices == Choices { none, scene });
    CHECK (presetIn (model::inspect (*snapshot, "FTR91000")).choices == Choices { none, scene });
    CHECK (presetIn (model::inspect (*snapshot, "CCCC5555")).choices == Choices { none, scene });

    //  Several: the groups around every one of them, each written to all.
    {
        const auto siblings = presetIn (model::inspectMany (*snapshot, { "DDDD6666", "EEEE7777" }));
        CHECK (siblings.control == model::Control::groupRef);
        CHECK (siblings.choices == Choices { none, inner, scene });
        CHECK (siblings.addresses == std::vector<std::string> { "/godot/cue/DDDD6666/preset",
                                                                "/godot/cue/EEEE7777/preset" });

        CHECK (presetIn (model::inspectMany (*snapshot, { "DDDD6666", "FFFF8888" })).choices
                 == Choices { none, scene });
        CHECK (presetIn (model::inspectMany (*snapshot, { "FFFF8888", "DDDD6666" })).choices
                 == Choices { none, scene });
        CHECK (presetIn (model::inspectMany (*snapshot, { "DDDD6666", "AAAA1111" })).choices
                 == Choices { none });
    }

    //  A pick is the cue's mark: the menu shows it picked.
    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/cue/DDDD6666/preset"),
                          osc::Value::string ("BBBB2222") }).applied == 1);
    CHECK (presetIn (model::inspect (*rig.publish (tick), "DDDD6666")).value == "BBBB2222");

    //  A mark naming no group around the cue is shown, and said to be one.
    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/cue/AAAA1111/preset"),
                          osc::Value::string ("BBBB2222") }).applied == 1);
    {
        const auto stale = presetIn (model::inspect (*rig.publish (tick), "AAAA1111"));
        CHECK (stale.value == "BBBB2222");
        CHECK (stale.choices == Choices { none, { "BBBB2222", "2 Scene (not a group it is in)" } });
    }
}

//==============================================================================
TEST_CASE ("client: a group names its header and footer in the tree, and a cue moved into the footer says so")
{
    /*  The footer as a PLACE (author, 2026-09-18): the tree now publishes a
        group's `header` and `footer` identities, so a window can hand
        `object.move` a container it can see. Made with group.role, filled with
        a move, read back through the model as a footer row with its section's
        own identifier. */
    Rig rig;

    const auto listId = model::readTransport (*rig.publish (0)).listId;
    auto tick = std::int64_t { 1 };

    const auto create = [&] (const std::string& parent, int index, const char* kind, const char* name)
    {
        REQUIRE (rig.apply (tick++, "window", "cue.create",
                            { osc::Value::string (parent), osc::Value::int32 (index),
                              osc::Value::string (kind), osc::Value::string (name) }).applied == 1);
        return model::createdAt (model::text (*rig.publish (tick),
                                              (parent == listId ? "/godot/list/" : "/godot/cue/")
                                                + parent + "/order"), index);
    };

    const auto group = create (listId, 0, "group", "Scene");
    const auto cue = create (group, 0, "memo", "Release");

    CHECK (model::text (*rig.publish (tick), "/godot/cue/" + group + "/footer").empty());

    REQUIRE (rig.apply (tick++, "window", "group.role",
                        { osc::Value::string (group), osc::Value::string ("footer") }).applied == 1);

    const auto footer = model::text (*rig.publish (tick), "/godot/cue/" + group + "/footer");
    REQUIRE_FALSE (footer.empty());

    REQUIRE (rig.apply (tick++, "window", "object.move",
                        { osc::Value::string (cue), osc::Value::string (footer), osc::Value::int32 (0) }).applied == 1);

    const auto snapshot = rig.publish (tick);
    CHECK (model::text (*snapshot, "/godot/cue/" + group + "/footerOrder") == cue);

    //  `parent` names the GROUP that holds the footer, as the table says; the section is `footer`'s.
    CHECK (model::text (*snapshot, "/godot/cue/" + cue + "/parent") == group);

    model::ShowModel show;
    REQUIRE (show.refresh (*snapshot, listId));

    const auto at = show.indexOf (cue);
    REQUIRE (at >= 0);
    const auto& row = show.rows()[static_cast<std::size_t> (at)];
    CHECK (row.section == model::Section::footer);
    CHECK (row.sectionId == footer);
    CHECK (row.parent == group);
    CHECK (model::containerOf (row) == footer);
}

//==============================================================================
TEST_CASE ("client: Esc is a stop, Esc again within the window is a kill, counted from the first")
{
    /*  §4.4 gives Esc two readings and only a hand can be read for which one
        was meant, so the reading is made here and each reading is one named
        command. Counted from the FIRST press: three presses inside the window
        are a stop and two kills, which is what a hammered key means. */
    model::Panic panic;

    CHECK_FALSE (panic.press (1000));                                   // the first: stop
    CHECK (panic.press (1000 + model::Panic::doublePressMs));           // just inside: kill
    CHECK (panic.press (1000 + model::Panic::doublePressMs + 100));     // hammered: kill again

    CHECK_FALSE (panic.press (10000));                                  // long after: a stop again
    CHECK_FALSE (panic.press (10000 + model::Panic::doublePressMs + 1)); // just outside: a stop
    CHECK (panic.press (10000 + model::Panic::doublePressMs + 2));       // and now inside the last
}

//==============================================================================
TEST_CASE ("client: the new-cue row offers every kind the engine makes, and lands after the pick")
{
    /*  The author's row of buttons (2026-09-18): "a stable UI for this. Lock
        makes them disappear. It also helps getting started." What can be
        asserted without a window is that every button is a word `cue.create`
        accepts - the list and the engine held together here, so a kind the
        engine grows or drops shows up as a failing case and not as a button
        that is always refused - and where the cue goes. */
    Rig rig;

    const auto listId = model::readTransport (*rig.publish (0)).listId;
    REQUIRE_FALSE (listId.empty());

    auto tick = std::int64_t { 1 };

    for (const auto& kind : model::cueKinds())
    {
        const auto outcome = rig.apply (tick++, "window", "cue.create",
                                        { osc::Value::string (listId), osc::Value::int32 (0),
                                          osc::Value::string (kind), osc::Value::string ("") });
        CHECK_MESSAGE (outcome.applied == 1, kind);
        CHECK_MESSAGE (rig.engine.lastError().empty(), kind << ": " << rig.engine.lastError());
    }

    /*  AFTER THE PICKED CUE, in member positions - which is index + 1, and
        the end when the pick is not among those members: a cue deleted from
        the page a moment ago, or a picture a pass behind. */
    CHECK (model::positionAfter ("A B C", "A") == 1);
    CHECK (model::positionAfter ("A B C", "C") == 3);
    CHECK (model::positionAfter ("A B C", "Z") == -1);
    CHECK (model::positionAfter ("", "A") == -1);
    CHECK (model::positionAfter ("A B C", "") == -1);

    /*  And the guard on finding what the create made: the kind and no name
        yet, because a new cue is made unnamed so that naming it is the next
        thing typed. */
    const model::Creation job { "L1", 2, "fade", 7, 0 };

    CHECK (model::madeByCreate (job, "fade", ""));
    CHECK_FALSE (model::madeByCreate (job, "transport", ""));       // another kind
    CHECK_FALSE (model::madeByCreate (job, "fade", "Lights"));  // somebody else's, named already
}

TEST_CASE ("client: a cue born with its settings is one record, carrying the id it drew")
{
    /*  The new-cue lists (2026-09-27) send `cue.create` and `group.wrap` with
        an EMPTY identifier and the settings after it, as `attribute value`
        pairs. What a replay needs is the record: the drawn identifier in the
        empty one's place and the pairs after it, so the second run makes the
        same cue with the same settings and draws nothing. */
    Rig rig;
    rig.engine.log().openInMemory ({});

    const auto listId = model::readTransport (*rig.publish (0)).listId;
    REQUIRE_FALSE (listId.empty());
    const auto membersBefore = model::words (model::text (*rig.publish (0), "/godot/list/" + listId + "/order")).size();
    auto tick = std::int64_t { 1 };

    const auto args = [] (std::initializer_list<const char*> texts)
    {
        std::vector<osc::Value> made;
        for (const auto* text : texts)
            made.push_back (osc::Value::string (text));
        return made;
    };

    auto create = args ({ "", "", "group", "", "", "mode", "timeline" });
    create[0] = osc::Value::string (listId);
    create[1] = osc::Value::int32 (0);
    rig.document.beginTransaction ("cue.create", tick, "window", {});
    REQUIRE (rig.apply (tick++, "window", "cue.create", create).applied == 1);

    auto snapshot = rig.publish (tick);
    const auto group = model::createdAt (model::text (*snapshot, "/godot/list/" + listId + "/order"), 0);
    REQUIRE (model::text (*snapshot, "/godot/cue/" + group + "/kind") == "group");
    CHECK (model::text (*snapshot, "/godot/cue/" + group + "/mode") == "timeline");

    auto aimed = args ({ "", "", "transport", "", "", "verb", "afterIteration", "target", "" });
    aimed[0] = osc::Value::string (listId);
    aimed[1] = osc::Value::int32 (1);
    aimed[8] = osc::Value::string (group);
    rig.document.beginTransaction ("cue.create", tick, "window", {});
    REQUIRE (rig.apply (tick++, "window", "cue.create", aimed).applied == 1);

    snapshot = rig.publish (tick);
    const auto stop = model::createdAt (model::text (*snapshot, "/godot/list/" + listId + "/order"), 1);
    REQUIRE (model::text (*snapshot, "/godot/cue/" + stop + "/kind") == "transport");
    CHECK (model::text (*snapshot, "/godot/cue/" + stop + "/verb") == "afterIteration");
    CHECK (model::text (*snapshot, "/godot/cue/" + stop + "/target") == group);

    // One Undo takes the cue and its settings together.
    REQUIRE (rig.apply (tick++, "window", "undo", {}).applied == 1);
    CHECK (model::words (model::text (*rig.publish (tick), "/godot/list/" + listId + "/order")).size()
             == membersBefore + 1);

    // A value missing its name is a message cut short, refused whole.
    auto cut = args ({ "", "", "memo", "", "", "notes" });
    cut[0] = osc::Value::string (listId);
    cut[1] = osc::Value::int32 (0);
    CHECK (rig.apply (tick++, "window", "cue.create", cut).rejected == 1);

    const auto parsed = LogFile::parse (rig.engine.log().contents());
    std::vector<LogRecord> creates;

    for (const auto& record : parsed.records)
        if (record.command == "cue.create" && record.kind == LogRecord::Kind::applied)
            creates.push_back (record);

    REQUIRE (creates.size() == 2);
    REQUIRE (creates[0].args.size() == 7);
    CHECK (creates[0].args[4].getString() == group);
    CHECK (creates[0].args[6].getString() == "timeline");
    REQUIRE (creates[1].args.size() == 9);
    CHECK (creates[1].args[4].getString() == stop);
    CHECK (creates[1].args[8].getString() == group);
}

TEST_CASE ("client: the mic list offers a new rack channel for each input, and its two commands make the channel and the cue on it")
{
    /*  The author, 2026-11-23: inputs and no rack offered nothing but "No input
        yet", which read as no inputs at all. Each input now has a line through
        a new channel of each class it fits, named after it. */
    Rig rig ("mic");
    const std::string listId = "MC000001";
    auto tick = std::int64_t { 1 };

    auto snapshot = rig.publish (tick);
    const auto mics = model::micChoices (*snapshot);

    std::vector<std::string> made;

    for (const auto& choice : mics)
        if (! choice.newRackChannel.empty())
            made.push_back (choice.settings.at (0).second + " " + choice.newRackChannel);

    //  The mono input: mono and mono-to-stereo; the stereo one: stereo.
    CHECK (made == std::vector<std::string> { "MC000021 mono", "MC000021 monoToStereo", "MC000022 stereo" });

    //  After the channels there are, under the input's heading; and the last line chooses later.
    CHECK (mics.back().label == "Choose the input later");

    const auto line = std::find_if (mics.begin(), mics.end(), [] (const model::Choice& choice)
                                    { return choice.newRackChannel == "stereo"; });
    REQUIRE (line != mics.end());
    CHECK (line->label == "through a new stereo rack channel");

    /*  The identifier the window draws for it: the engine's form, and never one
        Pure Data reads as a number. */
    for (auto draw = 0; draw < 200; ++draw)
    {
        const auto drawn = gesture::drawnIdentifier();
        CHECK (doc::Id::isValid (drawn));
        CHECK_FALSE (doc::IdRegistry::readAsNumberByPd (drawn));
    }

    //  What the client sends for it: the channel, named, then the cue on it.
    const auto channel = gesture::drawnIdentifier();
    const auto inputName = model::text (*snapshot, "/godot/input/MC000022/name");
    REQUIRE_FALSE (inputName.empty());

    const auto create = gesture::createRackChannel ("stereo", channel, inputName);
    REQUIRE (rig.apply (tick++, create.origin, create.command, create.args).applied == 1);

    auto settings = line->settings;
    settings.emplace_back ("channel", channel);
    const auto cue = gesture::createCue (listId, 0, "mic", "", settings);
    rig.document.beginTransaction (cue.command, tick, cue.origin, {});
    REQUIRE (rig.apply (tick++, cue.origin, cue.command, cue.args).applied == 1);

    snapshot = rig.publish (tick);
    CHECK (model::text (*snapshot, "/godot/slot/" + channel + "/name") == inputName);
    CHECK (model::text (*snapshot, "/godot/slot/" + channel + "/class") == "stereo");

    const auto mic = model::createdAt (model::text (*snapshot, "/godot/list/" + listId + "/order"), 0);
    CHECK (model::text (*snapshot, "/godot/cue/" + mic + "/kind") == "mic");
    CHECK (model::text (*snapshot, "/godot/cue/" + mic + "/input") == "MC000022");
    CHECK (model::text (*snapshot, "/godot/cue/" + mic + "/channel") == channel);
}

TEST_CASE ("client: every line of the new-cue lists makes its cue, born with what the line says")
{
    /*  The four lists (the author, 2026-09-27) held against the engine, the
        way the row of buttons is above: each line is a `cue.create` with
        pairs the engine accepts, and the cue it makes reads back what the line
        promised. The mic fixture has named inputs and a rack, so the mic list
        is a real one. */
    Rig rig ("mic");
    const std::string listId = "MC000001";
    auto tick = std::int64_t { 1 };

    // A stereo channel, and a mono one made shared - a bus with a chain, never claimed.
    REQUIRE (rig.apply (tick++, "window", "channel.create",
                        { osc::Value::string ("stereo"), osc::Value::string ("CH000031") }).applied == 1);
    REQUIRE (rig.apply (tick++, "window", "channel.create",
                        { osc::Value::string ("mono"), osc::Value::string ("CH000032") }).applied == 1);
    REQUIRE (rig.apply (tick++, "window", "node.set",
                        { osc::Value::string ("/godot/slot/CH000032/access"),
                          osc::Value::string ("shared") }).applied == 1);

    auto snapshot = rig.publish (tick);
    const auto mics = model::micChoices (*snapshot);

    const auto through = [&mics] (const std::string& input)
    {
        std::vector<std::string> channels;
        for (const auto& choice : mics)
            for (const auto& [attribute, value] : choice.settings)
                if (attribute == "input" && value == input)
                    for (const auto& [other, channel] : choice.settings)
                        if (other == "channel")
                            channels.push_back (channel);
        return channels;
    };

    CHECK (through ("MC000021") == std::vector<std::string> { "MC000011" });   // mono into mono-to-stereo
    CHECK (through ("MC000022") == std::vector<std::string> { "CH000031" });   // stereo into stereo
    REQUIRE_FALSE (mics.empty());
    CHECK (mics.back().settings.empty());                                       // "Choose the input later"
    CHECK (mics.back().section.empty());

    const auto micLines = model::micMenu (*snapshot, mics, "at the end of the list");
    CHECK (std::count_if (micLines.begin(), micLines.end(), [] (const model::MenuLine& line)
                          { return line.kind == model::MenuLine::Kind::item; })
             == static_cast<std::ptrdiff_t> (mics.size()));
    CHECK (std::count_if (micLines.begin(), micLines.end(), [] (const model::MenuLine& line)
                          { return line.kind == model::MenuLine::Kind::header; }) == 2);

    //  --- every line, made -----------------------------------------------------
    std::vector<model::Choice> every;
    for (const auto* choices : { &model::groupChoices(), &model::transportChoices(), &model::midiChoices() })
        every.insert (every.end(), choices->begin(), choices->end());
    every.insert (every.end(), mics.begin(), mics.end());

    for (const auto& choice : every)
    {
        CAPTURE (choice.label);

        auto settings = choice.settings;
        if (choice.aimed)
            settings.emplace_back ("target", "MC000006");

        const auto event = gesture::createCue (listId, 0, choice.kind, "", settings);
        rig.document.beginTransaction (event.command, tick, event.origin, {});
        const auto outcome = rig.apply (tick++, event.origin, event.command, event.args);
        CHECK_MESSAGE (outcome.applied == 1, rig.engine.lastError());

        snapshot = rig.publish (tick);
        const auto made = model::createdAt (model::text (*snapshot, "/godot/list/" + listId + "/order"), 0);
        REQUIRE (model::text (*snapshot, "/godot/cue/" + made + "/kind") == choice.kind);

        for (const auto& [attribute, value] : settings)
            CHECK (model::text (*snapshot, "/godot/cue/" + made + "/" + attribute) == value);

        REQUIRE (rig.apply (tick++, "window", "undo", {}).applied == 1);
    }

    //  --- the buttons that open them ------------------------------------------
    const auto& kinds = model::cueKinds();
    CHECK (std::find (kinds.begin(), kinds.end(), "start") == kinds.end());
    CHECK (std::any_of (model::transportChoices().begin(), model::transportChoices().end(),
                        [] (const model::Choice& choice) { return choice.kind == "start"; }));
    CHECK_FALSE (std::any_of (model::transportChoices().begin(), model::transportChoices().end(),
                              [] (const model::Choice& choice)
                              { return choice.settings == model::Settings { { "verb", "fade" } }; }));

    for (const char* kind : { "group", "transport", "midi", "mic", "media" })
        CHECK (model::opensList (kind));
    for (const char* kind : { "memo", "fade", "osc" })
        CHECK_FALSE (model::opensList (kind));

    /*  A WORD FOR EVERY VERB THE ENGINE HAS, short enough for the kind
        column - read off the row's own range, so a verb the engine grows is a
        failing case here and not a row that shows its raw name. */
    const auto stop = gesture::createCue (listId, 0, "transport", "");
    REQUIRE (rig.apply (tick++, stop.origin, stop.command, stop.args).applied == 1);
    snapshot = rig.publish (tick);
    const auto stopId = model::createdAt (model::text (*snapshot, "/godot/list/" + listId + "/order"), 0);
    const auto* verbs = snapshot->find ("/godot/cue/" + stopId + "/verb");
    REQUIRE (verbs != nullptr);
    REQUIRE_FALSE (verbs->enumValues().empty());

    std::vector<std::string> shown;
    for (const auto& verb : verbs->enumValues())
    {
        CAPTURE (verb);
        const auto word = model::verbWord (verb);
        CHECK_FALSE (word.empty());
        CHECK (word.size() <= 8);
        CHECK (std::find (shown.begin(), shown.end(), word) == shown.end());
        shown.push_back (word);
    }

    CHECK (model::verbWord ("hard") == "stop");
    CHECK (model::verbWord ("afterIteration") == "round");
}

TEST_CASE ("client: the group list offers the picked cues when the engine would take them")
{
    Rig rig;
    const auto listId = model::readTransport (*rig.publish (0)).listId;
    REQUIRE_FALSE (listId.empty());
    auto tick = std::int64_t { 1 };

    const auto create = [&] (const std::string& parent, const char* kind, const char* id)
    {
        REQUIRE (rig.apply (tick++, "window", "cue.create",
                            { osc::Value::string (parent), osc::Value::int32 (0), osc::Value::string (kind),
                              osc::Value::string (""), osc::Value::string (id) }).applied == 1);
    };

    create (listId, "memo", "A0000001");
    create (listId, "media", "B0000001");
    create (listId, "media", "C0000001");
    create (listId, "group", "G0000001");
    create ("G0000001", "memo", "D0000001");

    //  A movie and its sound, locked to it (namespace draft §49).
    create (listId, "video", "V0000001");
    REQUIRE (rig.apply (tick++, "window", "cue.create",
                        { osc::Value::string (listId), osc::Value::int32 (1), osc::Value::string ("media"),
                          osc::Value::string (""), osc::Value::string ("S0000001"),
                          osc::Value::string ("lockedTo"), osc::Value::string ("V0000001") }).applied == 1);
    REQUIRE (rig.apply (tick++, "window", "list.create",
                        { osc::Value::string ("Other"), osc::Value::string ("E0000002") }).applied == 1);
    create ("E0000002", "memo", "E0000001");

    const auto snapshot = rig.publish (tick);

    const auto nothing = model::wrapOf (*snapshot, {});
    CHECK_FALSE (nothing.possible());
    CHECK (nothing.why.empty());

    const auto media = model::wrapOf (*snapshot, { "C0000001", "B0000001" });
    CHECK (media.possible());
    CHECK (media.count == 2);
    CHECK (media.allPlayable);

    const auto mixed = model::wrapOf (*snapshot, { "A0000001", "B0000001" });
    CHECK (mixed.count == 2);
    CHECK_FALSE (mixed.allPlayable);

    /*  A SAMPLER HOLDS PICTURES TOO (§49): a sound and a movie may be wrapped
        in one; a sound locked to a movie only with its movie. */
    CHECK (model::wrapOf (*snapshot, { "B0000001", "V0000001" }).allPlayable);
    CHECK_FALSE (model::wrapOf (*snapshot, { "S0000001" }).allPlayable);
    CHECK (model::wrapOf (*snapshot, { "V0000001", "S0000001" }).allPlayable);

    // A group and its own member: the member rides in with the group.
    CHECK (model::wrapOf (*snapshot, { "G0000001", "D0000001" }).count == 1);

    const auto apart = model::wrapOf (*snapshot, { "A0000001", "E0000001" });
    CHECK_FALSE (apart.possible());
    CHECK_FALSE (apart.why.empty());

    const auto items = [] (const std::vector<model::MenuLine>& lines, bool wrapped)
    {
        return std::count_if (lines.begin(), lines.end(), [wrapped] (const model::MenuLine& line)
                              { return line.kind == model::MenuLine::Kind::item && line.wrap == wrapped; });
    };

    const auto groups = static_cast<std::ptrdiff_t> (model::groupChoices().size());

    // Nothing picked: the empty part only, and it says where the group lands.
    const auto plain = model::groupMenu (nothing, "at the end of the list");
    REQUIRE_FALSE (plain.empty());
    CHECK (plain.front().kind == model::MenuLine::Kind::header);
    CHECK (plain.front().text == "An empty new group, at the end of the list");
    CHECK (items (plain, true) == 0);
    CHECK (items (plain, false) == groups);

    // All media: every type around them, the sampler included.
    const auto around = model::groupMenu (media, "after Rain");
    CHECK (around.front().text == "Put the 2 picked cues in a new…");
    CHECK (items (around, true) == groups);
    CHECK (items (around, false) == groups);

    /*  A memo among them: no sampler and no time group around them (§49,
        §60), still one of each in the empty part. */
    CHECK (items (model::groupMenu (mixed, "after Rain"), true) == groups - 2);

    CHECK (model::groupMenu (model::wrapOf (*snapshot, { "A0000001" }), "after Rain").front().text
             == "Put the picked cue in a new…");

    // Two lists: the sentence why, in place of the offer.
    const auto refused = model::groupMenu (apart, "after Rain");
    CHECK (refused.front().kind == model::MenuLine::Kind::note);
    CHECK (refused.front().text == apart.why);
    CHECK (items (refused, true) == 0);

    // And the engine takes what the list offered.
    const auto samplerLine = std::find_if (model::groupChoices().begin(), model::groupChoices().end(),
                                           [] (const model::Choice& choice) { return choice.label == "Sampler group"; });
    REQUIRE (samplerLine != model::groupChoices().end());
    const auto sampler = gesture::wrapGroup (media.cues, samplerLine->settings);
    rig.document.beginTransaction (sampler.command, tick, sampler.origin, {});
    REQUIRE (rig.apply (tick++, sampler.origin, sampler.command, sampler.args).applied == 1);
    const auto after = rig.publish (tick);
    const auto group = model::text (*after, "/godot/cue/B0000001/parent");
    CHECK (model::text (*after, "/godot/cue/" + group + "/mode") == "sampler");
    CHECK (model::text (*after, "/godot/cue/C0000001/parent") == group);

    // The transport list says where its cue lands, and aims it.
    const auto aimed = model::transportMenu ("Rain", "after Rain");
    CHECK (aimed.front().text.find ("Aimed at Rain") == 0);
    CHECK (items (aimed, false) == static_cast<std::ptrdiff_t> (model::transportChoices().size()));
    CHECK (model::transportMenu ("", "at the end of the list").front().text.find ("No target yet") == 0);
}

//==============================================================================
TEST_CASE ("client: a view zooms about the pointer and never leaves the file")
{
    /*  THE ONE PROPERTY WORTH ASSERTING about the foot panel's arithmetic: the
        second under the pointer stays under the pointer. That is what makes a
        wheel feel like magnifying the picture rather than scrolling it, and
        anchoring to an edge instead would send whatever somebody was looking
        at off the side every time they leaned on it. */
    model::View view;
    view.reset (30.0);

    CHECK (view.span() == doctest::Approx (30.0));
    CHECK (view.isWholeThing());

    const auto width = 600;
    const auto x = 450.0;                       // three quarters across
    const auto before = view.secondsForX (x, width);

    for (auto turn = 0; turn < 6; ++turn)
        view.zoomAbout (x, width, 0.85);

    CHECK (view.secondsForX (x, width) == doctest::Approx (before).epsilon (0.001));
    CHECK (view.span() < 30.0);

    /*  AND IT NEVER WANDERS OFF THE FILE: panned hard either way, the window
        comes back inside rather than showing empty time - there is no state in
        which the bar is blank because the view left. */
    view.panBy (-100000.0, width);
    CHECK (view.from >= 0.0);

    view.panBy (100000.0, width);
    CHECK (view.to <= 30.0 + 1.0e-9);

    //  Zoomed out past the file, it IS the file rather than something wider.
    for (auto turn = 0; turn < 40; ++turn)
        view.zoomAbout (x, width, 1.4);

    CHECK (view.isWholeThing());
    CHECK (view.span() == doctest::Approx (30.0));

    //  And it has a floor, because the pyramid has one.
    for (auto turn = 0; turn < 200; ++turn)
        view.zoomAbout (x, width, 0.7);

    CHECK (view.span() >= model::View::floorSeconds - 1.0e-9);
}

TEST_CASE ("client: a loop join is one handle and two writes")
{
    /*  Where one range ends and the next begins at the same instant, the two
        edges sit on the same pixel. Dragging either of them ALONE would part
        them and leave a silent gap nobody asked for, so the pair is found and
        moved together - which is the whole reason `Handle::slice` exists. */
    std::vector<model::RangeRow> ranges
    {
        { "R1", "verse",  1.0, 4.0, 2, false, 0 },
        { "R2", "chorus", 4.0, 8.0, 1, false, 1 },
        { "R3", "outro", 12.0, 16.0, 1, false, 2 },
    };

    const auto join = model::hitTest (ranges, 4.02, 0.1);
    CHECK (join.handle == model::Handle::slice);
    CHECK (join.rangeId == "R1");
    CHECK (join.nextId == "R2");

    const auto writes = model::dragTo (join, 5.5, ranges, 20.0);
    REQUIRE (writes.size() == 2u);
    CHECK (writes[0].rangeId == "R1");
    CHECK (std::string (writes[0].attribute) == "out");
    CHECK (writes[1].rangeId == "R2");
    CHECK (std::string (writes[1].attribute) == "in");
    CHECK (writes[0].seconds == doctest::Approx (5.5));
    CHECK (writes[1].seconds == doctest::Approx (5.5));

    /*  An edge that stands alone is one write, and a range is never dragged
        through its own far edge: a range of no length is not a shorter range,
        it is a mistake with no handle left to undo it by. */
    const auto out = model::hitTest (ranges, 16.0, 0.1);
    CHECK (out.handle == model::Handle::out);
    CHECK (out.rangeId == "R3");

    const auto collapsed = model::dragTo (out, 0.0, ranges, 20.0);
    REQUIRE (collapsed.size() == 1u);
    CHECK (collapsed[0].seconds > 12.0);

    /*  A DRAG PAST A LIMIT STOPS AT IT rather than being refused, and that is
        a deliberate difference from a drag that is impossible. A hand that
        overshoots wants the edge to wait at the end for it to come back; a
        gesture that answered nothing would feel like the handle had been
        dropped, and the operator would let go somewhere they did not mean. */
    const auto overshot = model::dragTo (out, 99.0, ranges, 20.0);
    REQUIRE (overshot.size() == 1u);
    CHECK (overshot[0].seconds == doctest::Approx (20.0));   // the end of the file

    /*  AND THE JOIN STOPS INSIDE BOTH NEIGHBOURS, so a gesture aimed at one of
        them can never turn the other inside out. */
    const auto tooEarly = model::dragTo (join, 0.0, ranges, 20.0);
    REQUIRE (tooEarly.size() == 2u);
    CHECK (tooEarly[0].seconds > 1.0);        // not through R1's in-point
    CHECK (tooEarly[0].seconds < 1.2);

    const auto tooLate = model::dragTo (join, 50.0, ranges, 20.0);
    REQUIRE (tooLate.size() == 2u);
    CHECK (tooLate[0].seconds < 8.0);         // not through R2's out-point
    CHECK (tooLate[0].seconds > 7.8);
}

TEST_CASE ("client: an edge snaps to what is already there, and never to itself")
{
    std::vector<model::RangeRow> ranges
    {
        { "R1", "", 1.0, 4.0, 1, 0 },
        { "R2", "", 9.0, 12.0, 1, 1 },
    };

    const auto targets = model::snapTargets (ranges, "R1", 30.0);

    //  Its own edges are not targets; everything else is, plus both ends.
    CHECK (std::find (targets.begin(), targets.end(), 9.0) != targets.end());
    CHECK (std::find (targets.begin(), targets.end(), 0.0) != targets.end());
    CHECK (std::find (targets.begin(), targets.end(), 30.0) != targets.end());
    CHECK (std::find (targets.begin(), targets.end(), 4.0) == targets.end());

    CHECK (model::snapTo (8.97, targets, 0.1) == doctest::Approx (9.0));
    CHECK (model::snapTo (8.5, targets, 0.1) == doctest::Approx (8.5));
}

TEST_CASE ("client: the foot panel says which subject it is on, and follows a pick")
{
    /*  The author's shape for it (2026-09-21): it opens on ONE thing, named by
        whatever opened it, rather than on a tab bar. A waveform follows the
        pick, because "show me that cue's file" is the same question asked of a
        different cue; subjects that are not about the picked cue will not. */
    CHECK (model::followsPick (model::Subject::Kind::waveform));

    model::Subject shut;
    CHECK_FALSE (shut.isOpen());
    CHECK_FALSE (model::followsPick (shut.kind));

    Rig rig ("phase4");
    const auto snapshot = rig.publish (0);

    const model::Subject onMedia { model::Subject::Kind::waveform, "P4MED001" };
    const auto reading = model::readFoot (*snapshot, onMedia);

    CHECK (reading.cueKind == "media");
    CHECK (reading.cueName == "The bed");
    CHECK (reading.file == "segments.wav");

    /*  AND IT SAYS WHY THERE IS NOTHING TO DRAW when there is nothing, rather
        than sitting blank: a silent file, a missing one and one still being
        analysed are three situations with three different answers. */
    const auto onGroup = model::readFoot (*snapshot,
                                          { model::Subject::Kind::waveform, "P4GRP001" });
    CHECK (onGroup.notice.find ("audio cue") != std::string::npos);

    //  A shut panel reads nothing at all.
    CHECK (model::readFoot (*snapshot, shut).cueName.empty());
}


TEST_CASE ("client: a speed is said where it is not one - beside a run, and in the waveform's head row")
{
    /*  Namespace draft §22.7. To the thousandth, in no locale's spelling, and
        nothing at all at one. */
    CHECK (model::speedText (1.0).empty());
    CHECK (model::speedText (0.9996).empty());
    CHECK (model::speedText (0.5) == "×0.5");
    CHECK (model::speedText (2.0) == "×2");
    CHECK (model::speedText (0.0) == "×0");
    CHECK (model::speedText (1.0594630943592953) == "×1.059");

    Rig rig ("phase4");
    REQUIRE (rig.document.setAttribute ("/godot/cue/P4MED001/rate", "0.5").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/P4MED001/rateMode", "timestretch").ok);

    //  The run's readout is what a fade is moving, so the row reads the run.
    rig.runs.create ("SPEEDRUN", "P4MED001", "media");
    auto* run = rig.runs.find ("SPEEDRUN");
    REQUIRE (run != nullptr);
    run->state = cue::runState::playing;
    run->rateNow = 0.75;

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);

    auto found = false;

    for (const auto& row : model::readRuns (*snapshot))
        if (row.id == "SPEEDRUN")
        {
            found = true;
            CHECK (row.rate == doctest::Approx (0.75));
            CHECK (model::speedText (row.rate) == "×0.75");
        }

    CHECK (found);

    //  The head row reads the cue: what the document decided, speed and mode.
    const auto reading = model::readFoot (*snapshot, { model::Subject::Kind::waveform, "P4MED001" });
    CHECK (reading.rate == doctest::Approx (0.5));
    CHECK (reading.rateMode == "timestretch");
}

TEST_CASE ("client: a time reads and writes back as the same instant, in either locale")
{
    /*  The table types where the bar drags: a loop point is FOUND with a hand
        and FIXED with a number, and the two have to agree to the millisecond
        or the next range will not start where this one ends.

        BOTH LOCALES, which is why this is worth a case at all: the suite runs
        every serialisation test under fr-FR as well as C, where a hand types
        "4,25" and the document holds "4.25". `osc::formatDouble` and
        `osc::parseDouble` are the one pair in this project that knows the
        difference. */
    CHECK (model::timeText (0.0) == "0");
    CHECK (model::timeText (4.25) == "4.25");
    CHECK (model::timeText (59.999) == "59.999");

    //  Minutes once there are any, and the seconds padded so a column lines up.
    CHECK (model::timeText (60.0) == "1:00");
    CHECK (model::timeText (187.4) == "3:07.4");
    CHECK (model::timeText (612.25) == "10:12.25");

    //  And back again, from either form.
    CHECK (model::timeFrom ("4.25").value() == doctest::Approx (4.25));
    CHECK (model::timeFrom ("  4.25 ").value() == doctest::Approx (4.25));
    CHECK (model::timeFrom ("3:07.4").value() == doctest::Approx (187.4));
    CHECK (model::timeFrom (model::timeText (612.25)).value() == doctest::Approx (612.25));

    /*  WHAT IS NOT A TIME IS NOT NOUGHT. A cell that took "4.2z" as 4.2, or
        an empty one as the top of the file, would move a cue point on a slip
        of the keyboard - so these answer nothing at all and the table puts
        the old number back. */
    CHECK_FALSE (model::timeFrom ("").has_value());
    CHECK_FALSE (model::timeFrom ("  ").has_value());
    CHECK_FALSE (model::timeFrom ("4.2z").has_value());
    CHECK_FALSE (model::timeFrom ("-1").has_value());

    //  Sixty-one seconds into a minute is a typing slip, not a minute and a quarter.
    CHECK_FALSE (model::timeFrom ("1:75").has_value());
}

TEST_CASE ("client: a length copied to the next slice moves its out-point and leaves the join alone")
{
    /*  The author, 2026-09-21: "it would be great to be able copy a duration
        from one slice to the next so the next out point is at the same time
        from the previous". */
    std::vector<model::RangeRow> ranges
    {
        { "R1", "verse", 1.0, 4.0, 1, false, 0 },      // three seconds long
        { "R2", "chorus", 4.0, 12.0, 2, false, 1 },    // eight, and joined to R1
        { "R3", "tail", 12.0, 20.0, 1, false, 2 },
    };

    const auto copy = model::copyLength (ranges, 0, 30.0);

    /*  ONE WRITE, and it is the NEXT range's out-point: its in-point stays
        where it is, so the join with R1 survives the gesture. */
    REQUIRE (copy.kind == model::LengthCopy::Kind::setNext);
    CHECK (copy.rangeId == "R2");
    CHECK (copy.in == doctest::Approx (4.0));
    CHECK (copy.out == doctest::Approx (7.0));   // 4.0 + 3.0
    CHECK_FALSE (copy.shorter);

    //  Measured both, for the picture: the slice it came from and the one it went to.
    REQUIRE (copy.measures.size() == 2);
    CHECK (copy.measures[0].in == doctest::Approx (1.0));
    CHECK (copy.measures[0].out == doctest::Approx (4.0));
    CHECK (copy.measures[1].out == doctest::Approx (7.0));
    CHECK (model::lengthCopyWords (copy) == "the next slice is now 3");

    //  Pressed down the table, it builds a run of equal slices.
    ranges[1].out = 7.0;
    const auto next = model::copyLength (ranges, 1, 30.0);
    REQUIRE (next.kind == model::LengthCopy::Kind::setNext);
    CHECK (next.rangeId == "R3");
    CHECK (next.out == doctest::Approx (15.0));    // 12.0 + 3.0

    /*  PAST THE END OF THE FILE IT IS CUT SHORT THERE (namespace draft §173,
        BTH) - and the second arrow says so, and by how much. */
    const auto shortened = model::copyLength (ranges, 1, 14.0);
    REQUIRE (shortened.kind == model::LengthCopy::Kind::setNext);
    CHECK (shortened.out == doctest::Approx (14.0));
    CHECK (shortened.shorter);
    REQUIRE (shortened.measures.size() == 2);
    CHECK (shortened.measures[1].shorter);
    CHECK (shortened.measures[1].shortBy == doctest::Approx (1.0));
    CHECK (model::lengthCopyWords (shortened).find ("short of the length") != std::string::npos);

    //  A range with no length has none to give.
    const std::vector<model::RangeRow> flat { { "F1", "", 2.0, 2.0, 1, 0 },
                                              { "F2", "", 3.0, 5.0, 1, 1 } };
    CHECK (model::copyLength (flat, 0, 30.0).kind == model::LengthCopy::Kind::nothing);
}

TEST_CASE ("client: a length copied to the next slice takes the slice joined after it along, and the last one is cut short at the end (namespace draft 173, BTN)")
{
    /*  The author, 2026-12-19, after his try: "When making the final slice
        same lenght but there is not enough material make it shorter. Leave
        the out point of the previous and in point of the next slice share the
        same time" - "I saw the in and out points stray". His session's three
        slices of a 239.014-second file, the first join dragged to 164.31: the
        arrow on the first moved the second's out to 209.11 and left the third
        starting at 199.18, the two lying over each other. */
    std::vector<model::RangeRow> ranges { { "A", "", 119.507, 164.31, 1, false, 0 },
                                          { "B", "", 164.31, 199.18, 1, false, 1 },
                                          { "C", "", 199.18, 239.014, 1, false, 2 } };

    const auto first = model::copyLength (ranges, 0, 239.014);
    REQUIRE (first.kind == model::LengthCopy::Kind::setNext);
    CHECK (first.rangeId == "B");
    CHECK (first.out == doctest::Approx (209.113));
    CHECK (first.followingId == "C");          // its in-point goes to 209.113 with it
    CHECK_FALSE (first.shorter);

    //  As the tree has it after: then the arrow on the second cuts the last short at the end.
    ranges[1].out = first.out;
    ranges[2].in = first.out;

    const auto second = model::copyLength (ranges, 1, 239.014);
    REQUIRE (second.kind == model::LengthCopy::Kind::setNext);
    CHECK (second.rangeId == "C");
    CHECK (second.in == doctest::Approx (209.113));
    CHECK (second.out == doctest::Approx (239.014));
    CHECK (second.shorter);
    CHECK (second.followingId.empty());
    CHECK (model::lengthCopyWords (second).find ("the file ends first") != std::string::npos);

    /*  A SHORT SLICE AFTER IT stops the join short of its own end: the next
        one is cut there, and the words say it was that slice. */
    const std::vector<model::RangeRow> tight { { "P", "", 0.0, 10.0, 1, false, 0 },
                                               { "Q", "", 10.0, 12.0, 1, false, 1 },
                                               { "R", "", 12.0, 15.0, 1, false, 2 } };
    const auto stopped = model::copyLength (tight, 0, 60.0);
    REQUIRE (stopped.kind == model::LengthCopy::Kind::setNext);
    CHECK (stopped.followingId == "R");
    CHECK (stopped.out == doctest::Approx (14.99));
    CHECK (stopped.shorter);
    CHECK (stopped.stoppedBySlice);
    CHECK (model::lengthCopyWords (stopped).find ("the slice after it ends first") != std::string::npos);

    //  A slice after a gap is not joined, and stays where it is.
    const std::vector<model::RangeRow> apart { { "X", "", 0.0, 3.0, 1, false, 0 },
                                               { "Y", "", 3.0, 5.0, 1, false, 1 },
                                               { "Z", "", 8.0, 9.0, 1, false, 2 } };
    CHECK (model::copyLength (apart, 0, 60.0).followingId.empty());
}

TEST_CASE ("client: a length copied from the last slice makes the next one, cut short where the file ends (namespace draft 173)")
{
    /*  The author, 2026-12-19: "Can the copy length to next slice create
        automatically the next slice if there's room for a new slice", and his
        pick: "Make a shorter slice that runs to the end of the file". */
    const std::vector<model::RangeRow> ranges { { "R1", "", 0.0, 4.0, 1, false, 0 },
                                                { "R2", "", 4.0, 8.0, 1, false, 1 } };

    const auto made = model::copyLength (ranges, 1, 30.0);
    REQUIRE (made.kind == model::LengthCopy::Kind::create);
    CHECK (made.in == doctest::Approx (8.0));       // joined to the last
    CHECK (made.out == doctest::Approx (12.0));
    CHECK_FALSE (made.shorter);
    CHECK (model::lengthCopyWords (made) == "a new slice from 8 to 12, the same length");

    //  Less than a whole length left: to the end, measured short.
    const auto rest = model::copyLength (ranges, 1, 10.5);
    REQUIRE (rest.kind == model::LengthCopy::Kind::create);
    CHECK (rest.out == doctest::Approx (10.5));
    CHECK (rest.shorter);
    REQUIRE (rest.measures.size() == 2);
    CHECK (rest.measures[1].shortBy == doctest::Approx (1.5));

    //  Nothing left at all, or no length known: nothing made, and said why.
    const auto none = model::copyLength (ranges, 1, 8.0);
    CHECK (none.kind == model::LengthCopy::Kind::nothing);
    CHECK (none.why.find ("the file ends there") != std::string::npos);
    CHECK (model::copyLength (ranges, 1, 0.0).kind == model::LengthCopy::Kind::nothing);

    /*  A SLICE LATER IN THE FILE, earlier in the list (§3.24): the new one
        stops where it begins, so it never lies over another. */
    const std::vector<model::RangeRow> playlist { { "P1", "", 10.0, 12.0, 1, false, 0 },
                                                  { "P2", "", 0.0, 4.0, 1, false, 1 } };
    const auto between = model::copyLength (playlist, 1, 30.0);
    REQUIRE (between.kind == model::LengthCopy::Kind::create);
    CHECK (between.in == doctest::Approx (4.0));
    CHECK (between.out == doctest::Approx (8.0));

    const std::vector<model::RangeRow> butted { { "B1", "", 4.0, 12.0, 1, false, 0 },
                                                { "B2", "", 0.0, 4.0, 1, false, 1 } };
    CHECK (model::copyLength (butted, 1, 30.0).why.find ("next one in the file") != std::string::npos);

    /*  FROM THE EMPTY PART AFTER THE LAST SLICE: the one whose out-point is
        furthest into the file is the previous one, wherever it is listed. */
    const auto after = model::lengthAfterLast (playlist, 30.0);
    REQUIRE (after.kind == model::LengthCopy::Kind::create);
    CHECK (after.in == doctest::Approx (12.0));
    CHECK (after.out == doctest::Approx (14.0));
    CHECK (model::lengthAfterLast ({}, 30.0).kind == model::LengthCopy::Kind::nothing);

    //  Equal slices, measured: the last ends exactly where it was asked to.
    const auto equal = model::equalMeasures (12.0, 30.0, 3);
    REQUIRE (equal.size() == 3);
    CHECK (equal[1].in == doctest::Approx (18.0));
    CHECK (equal[2].out == doctest::Approx (30.0));
    CHECK (model::equalMeasures (12.0, 30.0, 0).empty());
}

TEST_CASE ("client: slices pasted onto another file are measured as they land - left out, cut short, or with file left over (namespace draft 173)")
{
    //  The author: "The destination may be too small or longer than the original one".
    const std::vector<model::RangeRow> source { { "S1", "", 0.0, 4.0, 1, false, 0 },
                                                { "S2", "", 4.0, 8.0, 0, true, 1 },
                                                { "S3", "", 8.0, 12.0, 1, false, 2 } };

    //  The same length: every slice as it was, nothing left over.
    const auto same = model::pasteFit (source, 12.0);
    CHECK (same.measures.size() == 3);
    CHECK (model::pasteFitWords (same).empty());

    //  Shorter: S3 left out, S2 cut at seven, by one.
    const auto shorter = model::pasteFit (source, 7.0);
    REQUIRE (shorter.measures.size() == 2);
    CHECK (shorter.leftOut == 1);
    CHECK (shorter.cutShort == 1);
    CHECK (shorter.measures[1].out == doctest::Approx (7.0));
    CHECK (shorter.measures[1].shorter);
    CHECK (shorter.measures[1].shortBy == doctest::Approx (1.0));
    CHECK (model::pasteFitWords (shorter) == "1 slice past the end of the file left out, 1 slice cut short at the end of the file");

    //  Longer: the slices as they were, and the rest measured as left over.
    const auto longer = model::pasteFit (source, 20.0);
    REQUIRE (longer.measures.size() == 4);
    CHECK (longer.measures[3].rest);
    CHECK (longer.measures[3].in == doctest::Approx (12.0));
    CHECK (longer.rest == doctest::Approx (8.0));
    CHECK (model::pasteFitWords (longer) == "8 of the file after the last slice");

    //  A slice that runs to the end runs to this one's end: nothing left over, nothing short.
    auto toEnd = source;
    toEnd.back().toEnd = true;
    const auto stretched = model::pasteFit (toEnd, 20.0);
    REQUIRE (stretched.measures.size() == 3);
    CHECK (stretched.measures[2].out == doctest::Approx (20.0));
    CHECK_FALSE (stretched.measures[2].shorter);

    //  A length not known: every slice as it was.
    CHECK (model::pasteFit (source, 0.0).measures.size() == 3);
}

TEST_CASE ("client: the beat grid counts from where the cue starts, at its speed, bars numbered from one (namespace draft 173)")
{
    //  120 BPM: a beat every half second; four to a bar; counted from 1.0.
    const auto lines = model::beatGrid (1.0, 120.0, 1.0, 4, 0.0, 5.0);
    REQUIRE (lines.size() == 11);                   // 0.0, 0.5 ... 5.0
    CHECK (lines[0].seconds == doctest::Approx (0.0));
    CHECK_FALSE (lines[0].bar);
    CHECK (lines[2].seconds == doctest::Approx (1.0));
    CHECK (lines[2].bar);
    CHECK (lines[2].barNumber == 1);
    CHECK (lines[6].bar);                           // 3.0, two seconds on
    CHECK (lines[6].barNumber == 2);
    CHECK (lines[10].barNumber == 3);

    //  Played at twice the speed, a beat is a second of the file.
    const auto fast = model::beatGrid (0.0, 120.0, 2.0, 4, 0.0, 4.0);
    REQUIRE (fast.size() == 5);
    CHECK (fast[1].seconds == doctest::Approx (1.0));

    //  The bar before the origin is a bar too, numbered nought.
    const auto before = model::beatGrid (4.0, 60.0, 1.0, 4, 0.0, 4.0);
    REQUIRE (! before.empty());
    CHECK (before.front().bar);
    CHECK (before.front().barNumber == 0);

    //  No tempo, or more lines than anyone could see: none.
    CHECK (model::beatGrid (0.0, 0.0, 1.0, 4, 0.0, 10.0).empty());
    CHECK (model::beatGrid (0.0, 120.0, 1.0, 4, 0.0, 100000.0, 100).empty());
}

TEST_CASE ("client: the plus cuts where the playhead stands, and declines where there is nothing to cut")
{
    /*  The author, 2026-09-21: *"even if the ranges amount to the full file,
        pressing the [+] range button will split the range where the cursor is.
        No split if the cursor is already on a cut or either the start or end
        of the file."*

        So one button has three answers and the head decides which. */
    const std::vector<model::RangeRow> whole { { "R1", "all", 0.0, 30.0, 1, 0 } };

    //  Inside: a cut, which is how a bed covering the file becomes slices.
    const auto cut = model::addAt (whole, 12.0, 30.0);
    CHECK (cut.kind == model::RangeAdd::Kind::split);
    CHECK (cut.at == doctest::Approx (12.0));

    //  Either end of the file: nothing, and a sentence saying why.
    for (const auto seconds : { 0.0, 30.0 })
    {
        const auto edge = model::addAt (whole, seconds, 30.0);
        CHECK (edge.kind == model::RangeAdd::Kind::nothing);
        CHECK_FALSE (edge.why.empty());
    }

    //  On a cut already: nothing. Two ranges meeting at 12 leave nothing to divide there.
    const std::vector<model::RangeRow> sliced { { "R1", "", 0.0, 12.0, 1, 0 },
                                                { "R2", "", 12.0, 30.0, 1, 1 } };

    const auto onCut = model::addAt (sliced, 12.0, 30.0);
    CHECK (onCut.kind == model::RangeAdd::Kind::nothing);
    CHECK (onCut.why.find ("already") != std::string::npos);

    //  Within a millisecond of one is on it: a hand on a bar does not land on the sample.
    CHECK (model::addAt (sliced, 12.0004, 30.0).kind == model::RangeAdd::Kind::nothing);

    //  And a hair further off is an ordinary cut of the second slice.
    CHECK (model::addAt (sliced, 12.5, 30.0).kind == model::RangeAdd::Kind::split);

    /*  A CUE THAT HAS SAID NOTHING YET gets its one range over the whole file,
        which is the only way to make the FIRST one and is not a split. */
    const auto first = model::addAt ({}, 5.0, 30.0);
    CHECK (first.kind == model::RangeAdd::Kind::create);
    CHECK (first.in == doctest::Approx (0.0));
    CHECK (first.out == doctest::Approx (30.0));

    /*  WHEREVER THE HEAD IS, the edges included (2026-09-30): the head starts
        at nought, and the first range is not a cut. */
    for (const auto seconds : { 0.0, 30.0 })
    {
        const auto atEdge = model::addAt ({}, seconds, 30.0);
        CHECK (atEdge.kind == model::RangeAdd::Kind::create);
        CHECK (atEdge.out == doctest::Approx (30.0));
    }

    /*  IN A GAP, a range from the head to whatever comes next - §3.24 lets a
        cue's regions be neither contiguous nor in file order, so a gap is an
        ordinary place to be and not a fault. */
    const std::vector<model::RangeRow> gapped { { "R1", "", 0.0, 5.0, 1, 0 },
                                                { "R2", "", 20.0, 24.0, 1, 1 } };

    const auto inGap = model::addAt (gapped, 8.0, 30.0);
    CHECK (inGap.kind == model::RangeAdd::Kind::create);
    CHECK (inGap.in == doctest::Approx (8.0));
    CHECK (inGap.out == doctest::Approx (20.0));     // up to the next in-point, not the end

    //  Past the last range, up to the end of the file.
    const auto after = model::addAt (gapped, 26.0, 30.0);
    CHECK (after.kind == model::RangeAdd::Kind::create);
    CHECK (after.out == doctest::Approx (30.0));

    //  And a length nobody knows yet is a reason, not a guess.
    CHECK (model::addAt (whole, 12.0, 0.0).kind == model::RangeAdd::Kind::nothing);
}

TEST_CASE ("client: a new range lands after the material already spoken for")
{
    //  Nothing yet: the whole file.
    const auto empty = model::nextRange ({}, 30.0);
    REQUIRE (empty.has_value());
    CHECK (empty->first == doctest::Approx (0.0));
    CHECK (empty->second == doctest::Approx (30.0));

    /*  AFTER THE LAST ONE IN FILE ORDER and not the last in the list: §3.24
        lets a cue walk its file out of order, so "the end of the playlist" and
        "the end of what is used" are two different instants. */
    const std::vector<model::RangeRow> outOfOrder { { "R1", "", 10.0, 20.0, 1, 0 },
                                                    { "R2", "", 2.0, 5.0, 1, 1 } };

    const auto after = model::nextRange (outOfOrder, 30.0);
    REQUIRE (after.has_value());
    CHECK (after->first == doctest::Approx (20.0));
    CHECK (after->second == doctest::Approx (30.0));

    //  No room, and no length known: two reasons to decline rather than make a nothing.
    CHECK_FALSE (model::nextRange (outOfOrder, 20.0).has_value());
    CHECK_FALSE (model::nextRange ({}, 0.0).has_value());
}

TEST_CASE ("client: the inspector offers the panels a kind actually has, and no others")
{
    /*  The author, 2026-09-21: "the controls to show the waveform, the send
        levels, the EQ, the group timeline were in the inspector. No hunting in
        the menus." Four were asked for and one is built, and this case is what
        keeps the offer honest as the other three land: a button that opened
        nothing would teach somebody the feature is broken rather than absent. */
    const auto onMedia = model::openersFor ("media", "B3N8R5TW");

    /*  THREE SINCE PHASE 9a: the waveform, the EQ - the second of the four
        the author named, drawn at the foot as a response a hand can shape -
        and the signal chain, whose boxes open each plugin's own window. */
    REQUIRE (onMedia.size() >= 3);
    CHECK (onMedia[0].control == model::Control::opener);
    CHECK (onMedia[0].value == "waveform");
    CHECK (onMedia[0].address == "B3N8R5TW");
    CHECK_FALSE (onMedia[0].label.empty());
    CHECK (onMedia[1].control == model::Control::opener);
    CHECK (onMedia[1].value == "eq");
    CHECK (onMedia[1].address == "B3N8R5TW");
    CHECK (onMedia[1].label.find ("EQ") != std::string::npos);
    //  Its own dynamics after the EQ, as the sound goes through them (namespace draft §141).
    CHECK (onMedia[2].control == model::Control::opener);
    CHECK (onMedia[2].value == "dyn");
    CHECK (onMedia[2].label.rfind ("Dyn,", 0) == 0);
    CHECK_FALSE (onMedia[2].writable);
    REQUIRE (onMedia.size() >= 4);
    CHECK (onMedia[3].control == model::Control::opener);
    CHECK (onMedia[3].value == "fx");
    CHECK (onMedia[3].address == "B3N8R5TW");
    CHECK (onMedia[3].label.find ("FX") != std::string::npos);
    CHECK_FALSE (onMedia[3].writable);

    /*  AND THE SEND LEVELS, since the panels became a bar at the head of the
        inspector (2026-09-30): every panel a cue has, in the order its sound
        goes - where it is sent last. */
    REQUIRE (onMedia.size() == 5);
    CHECK (onMedia[4].control == model::Control::opener);
    CHECK (onMedia[4].value == "sends");
    CHECK (onMedia[4].label.find ("Sends") != std::string::npos);

    //  An opener is a door and not a decision: it writes nothing.
    CHECK_FALSE (onMedia[0].writable);
    CHECK_FALSE (onMedia[1].writable);

    /*  A GROUP HAS ONE TOO, since 2026-09-22: its members laid out in time,
        which is a thing only a container has. Offered for a sequence as well
        as a timeline - seeing the shape is worth the look even where nothing
        can be dragged - and the panel says which it is. */
    const auto onGroup = model::openersFor ("group", "B3N8R5TW");

    REQUIRE (onGroup.size() == 1);
    CHECK (onGroup[0].value == "timeline");
    CHECK_FALSE (onGroup[0].writable);

    /*  AND A FADE HAS ONE, since 2026-09-22: the shape it takes, which is the
        one thing about a fade that is not a row. Offered even though picking a
        fade opens it by itself, because the row is also how it is SHUT - a
        panel that opened on its own and could only be closed from somewhere
        else would be a trap. */
    const auto onFade = model::openersFor ("fade", "B3N8R5TW", {}, "media");

    /*  AND SINCE 2026-10-03 ITS MIXER FIRST (namespace draft §26, PG): what
        the fade moves, then the target's EQ, dynamics (§141, BIF) and chain on
        the fade (§94), then the curve. */
    REQUIRE (onFade.size() == 5);
    CHECK (onFade[0].value == "fade");
    CHECK (onFade[1].value == "eq");
    CHECK (onFade[2].value == "dyn");
    CHECK (onFade[3].value == "fx");
    CHECK (onFade[4].value == "curve");
    CHECK_FALSE (onFade[4].writable);

    //  And the kinds with nothing longer to look at still offer nothing.
    for (const auto* kind : { "wait", "message" })
        CHECK (model::openersFor (kind, "B3N8R5TW").empty());

    /*  AN OSC CUE OFFERS ITS MESSAGES (namespace draft 45): every message it
        sends, every value of each, and the curves on them. */
    const auto onOsc = model::openersFor ("osc", "B3N8R5TW");
    REQUIRE (onOsc.size() == 1);
    CHECK (onOsc[0].value == "messages");

    /*  AND THEY ARRIVE AS THE PANEL BAR, not among the rows (author,
        2026-09-30: "the toggles for the foot panels in the inspector should be
        at the top to make opening the panel really quick"): the inspection
        carries them apart, in the order `openersFor` gives, and no block holds
        a door. */
    Rig rig ("phase4");
    const auto snapshot = rig.publish (0);
    const auto inspection = model::inspect (*snapshot, "P4MED001");

    REQUIRE (inspection.panels.size() == onMedia.size());

    for (std::size_t at = 0; at < onMedia.size(); ++at)
        CHECK (inspection.panels[at].value == onMedia[at].value);

    for (const auto& block : inspection.blocks)
        for (const auto& field : block.fields)
            CHECK (field.control != model::Control::opener);

    /*  SEVERAL CUES AT ONCE HAVE THE PANELS THAT ACT ON ALL OF THEM (namespace
        draft §30.11) - the EQ and the sends - and no others: the case below
        has the rest. */
    const auto several = model::inspectMany (*snapshot, { "P4MED001", "P4MED002" });

    REQUIRE (several.panels.size() == 2u);
    CHECK (several.panels[0].value == "eq");
    CHECK (several.panels[1].value == "sends");
}

TEST_CASE ("client: a zoomed bar reads finer frames of a shorter span, not the same ones wider")
{
    /*  The pyramid exists so a bar of any width reads one level and stops
        (PRD 3.30). Zooming has to walk DOWN it - finer frames over a shorter
        window - or a zoomed-in bar would be the same handful of columns drawn
        fatter, which looks like a fault and is one. */
    audio::TimbrePyramid pyramid;
    pyramid.sampleRate = 48000;
    pyramid.samples = 48000ull * 60ull;   // a minute

    for (const auto count : { 2048, 1024, 512, 256, 128, 64 })
    {
        std::vector<audio::timbre::Frame> level;

        for (auto at = 0; at < count; ++at)
        {
            audio::timbre::Frame frame;
            //  One loud frame a tenth of the way in, and silence elsewhere.
            frame.peak = static_cast<std::uint8_t> (at == count / 10 ? 255 : 0);
            frame.saturation = 200;
            frame.lightness = 128;
            level.push_back (frame);
        }

        pyramid.levels.push_back (std::move (level));
    }

    CHECK (model::lengthOf (pyramid) == doctest::Approx (60.0));

    const auto whole = model::waveform (pyramid, 200, 0.0, 60.0);
    const auto window = model::waveform (pyramid, 200, 20.0, 24.0);

    REQUIRE (whole.size() == 200u);
    REQUIRE (window.size() == 200u);

    const auto loudest = [] (const std::vector<model::Column>& columns)
    {
        auto best = std::size_t { 0 };

        for (std::size_t at = 1; at < columns.size(); ++at)
            if (columns[at].peak > columns[best].peak)
                best = at;

        return best;
    };

    //  The loud frame is a tenth in, so the whole-file bar shows it near 20 of 200.
    CHECK (whole[loudest (whole)].peak > 0.9);
    CHECK (loudest (whole) > 10u);
    CHECK (loudest (whole) < 32u);

    //  Twenty seconds in is past it, so that window is quiet throughout.
    CHECK (window[loudest (window)].peak < 0.5);

    //  A window backwards, or no width at all, draws nothing rather than guessing.
    CHECK (model::waveform (pyramid, 200, 40.0, 30.0).empty());
    CHECK (model::waveform (pyramid, 0, 0.0, 60.0).empty());
}

TEST_CASE ("client: each thing a drop would do wears its own colour")
{
    /*  Four gestures land ON a row rather than between two, and every one of
        them lit it the same green - so the hand had to remember which modifier
        it was holding to know which of four quite different things was about
        to happen (author, 2026-09-21: "so the drag and drop has a clear colour
        coding for the user to be sure what they're doing"). */
    CHECK (model::dropTone (model::DropKind::into) == "drop-into");
    CHECK (model::dropTone (model::DropKind::target) == "drop-aim");
    CHECK (model::dropTone (model::DropKind::preset) == "drop-header");
    CHECK (model::dropTone (model::DropKind::footer) == "drop-footer");

    //  And two clips made one pool (namespace draft §168).
    CHECK (model::dropTone (model::DropKind::pool) == "drop-pool");

    //  All five are told apart, which is the whole point of having them.
    const std::set<std::string> tones
    {
        model::dropTone (model::DropKind::into), model::dropTone (model::DropKind::target),
        model::dropTone (model::DropKind::preset), model::dropTone (model::DropKind::footer),
        model::dropTone (model::DropKind::pool)
    };

    CHECK (tones.size() == 5u);

    /*  AND EVERY ONE IS A COLOUR THE THEME REALLY DECLARES: a token nobody
        declared draws magenta, which is the theme's way of shouting, and a
        drop target is not where anybody wants to meet it. */
    model::Theme theme;

    for (const auto& tone : tones)
    {
        INFO (tone);
        CHECK (std::find (model::Theme::colourNames().begin(),
                          model::Theme::colourNames().end(), tone)
                 != model::Theme::colourNames().end());
    }
}

TEST_CASE ("client: a drawn fade, and every string it writes is one the engine accepts")
{
    /*  THE ANTI-DRIFT CHECK, and the reason `model/Curve` may exist at all.
        `doc::readFadePoints` is the ONE judge of what a curve is - the write
        door, `validate` and the Runner all ask it - and the client boundary
        forbids naming `doc::`, so the rules are stated a second time in the
        client. A copy nobody compares is a copy that drifts; this is the
        comparison. */
    const auto accepted = [] (const std::vector<model::CurvePoint>& points)
    {
        const auto text = model::writePoints (points);
        const auto judged = doc::readFadePoints (text);

        INFO ("wrote: " << text);
        INFO ("engine said: " << judged.problem);

        return judged.problem.empty() && judged.points.size() == points.size();
    };

    SUBCASE ("a straight line, and a drawn shape, both round-trip")
    {
        CHECK (accepted ({ { 0.0, 0.0 }, { 1.0, -120.0 } }));
        CHECK (accepted ({ { 0.0, 0.0 }, { 0.5, -30.0 }, { 1.0, -10.0 } }));
        CHECK (accepted ({ { 0.0, -6.5 }, { 0.25, 3.25 }, { 0.75, -12.75 }, { 1.0, -120.0 } }));
    }

    SUBCASE ("and the numbers survive a French locale, which is where a comma would get in")
    {
        const auto text = model::writePoints ({ { 0.0, 0.0 }, { 0.5, -6.5 }, { 1.0, -120.0 } });

        CHECK (text.find (',') == std::string::npos);
        CHECK (doc::readFadePoints (text).problem.empty());
    }

    SUBCASE ("the window refuses what the door would refuse, rather than finding out after")
    {
        //  Each of these is a shape `readFadePoints` turns down, named here first.
        CHECK_FALSE (model::whyNotACurve ({ { 0.2, 0.0 }, { 1.0, -10.0 } }).empty());
        CHECK_FALSE (model::whyNotACurve ({ { 0.0, 0.0 }, { 0.8, -10.0 } }).empty());
        CHECK_FALSE (model::whyNotACurve ({ { 0.0, 0.0 }, { 0.5, -3.0 }, { 0.5, -9.0 },
                                            { 1.0, -10.0 } }).empty());
        CHECK_FALSE (model::whyNotACurve ({ { 0.0, 0.0 }, { 1.0, -400.0 } }).empty());

        //  An EMPTY list is not a bad curve, it is the absence of one.
        CHECK (model::whyNotACurve ({}).empty());
        CHECK (model::writePoints ({}).empty());
        CHECK (doc::readFadePoints ("").problem.empty());
    }
}

TEST_CASE ("client: a level lane the window writes is one the engine's judge accepts")
{
    /*  `doc::readLevelLane` is the ONE judge of what a lane is (namespace
        draft §20.3) - the door, `validate` and the Runner - and `model/Lane`
        restates its rules because the boundary forbids reaching for them. So
        every string the window can write is put to the real judge here. */
    const auto accepted = [] (const std::vector<model::LanePoint>& points)
    {
        const auto text = model::writeLane (points);
        const auto judged = doc::readLevelLane (text);

        INFO ("wrote: " << text);
        INFO ("engine said: " << judged.problem);

        return judged.problem.empty() && judged.points.size() == points.size();
    };

    SUBCASE ("one point, a dip, and a lane over the middle of a file all round-trip")
    {
        CHECK (accepted ({ { 12.5, -6.0 } }));
        CHECK (accepted ({ { 4.0, 0.0 }, { 5.0, -20.0 }, { 8.0, -20.0 }, { 9.0, 0.0 } }));
        CHECK (accepted ({ { 0.0, -120.0 }, { 0.25, 12.0 }, { 187.4, -3.25 } }));
    }

    SUBCASE ("and the numbers survive a French locale, which is where a comma would get in")
    {
        const auto text = model::writeLane ({ { 4.5, -6.5 }, { 10.25, -120.0 } });

        CHECK (text.find (',') == std::string::npos);
        CHECK (doc::readLevelLane (text).problem.empty());
    }

    SUBCASE ("the window refuses what the door would refuse, rather than finding out after")
    {
        CHECK_FALSE (model::whyNotALane ({ { -0.5, 0.0 } }).empty());
        CHECK_FALSE (model::whyNotALane ({ { 4.0, 0.0 }, { 4.0, -6.0 } }).empty());
        CHECK_FALSE (model::whyNotALane ({ { 5.0, 0.0 }, { 4.0, -6.0 } }).empty());
        CHECK_FALSE (model::whyNotALane ({ { 4.0, -400.0 } }).empty());

        //  An EMPTY list is not a bad lane, it is the absence of one.
        CHECK (model::whyNotALane ({}).empty());
        CHECK (model::writeLane ({}).empty());
    }

    SUBCASE ("and what the window draws is what the engine plays")
    {
        const std::vector<model::LanePoint> points { { 4.0, 0.0 }, { 5.0, -20.0 }, { 9.0, 0.0 } };
        const auto engine = doc::readLevelLane (model::writeLane (points));
        REQUIRE (engine.problem.empty());

        for (const auto seconds : { 0.0, 4.0, 4.3, 5.0, 6.75, 9.0, 12.0 })
        {
            INFO ("at " << seconds << " s");
            CHECK (model::laneLevelAt (points, seconds)
                     == doctest::Approx (doc::laneLevelDb (engine.points, seconds)));
        }
    }
}

TEST_CASE ("client: drawing a level lane over a waveform, point by point")
{
    const std::vector<model::LanePoint> dip { { 4.0, 0.0 }, { 5.0, -20.0 }, { 9.0, 0.0 } };

    SUBCASE ("the first point on a lane is a constant offset of nothing, so nothing moves")
    {
        const auto made = model::insertLanePoint ({}, 3.0, 30.0);

        REQUIRE (made.has_value());
        REQUIRE (made->size() == 1u);
        CHECK (made->front().seconds == doctest::Approx (3.0));
        CHECK (made->front().levelDb == doctest::Approx (0.0));
    }

    SUBCASE ("a point added lands on the line, in order, and changes nothing until it moves")
    {
        const auto added = model::insertLanePoint (dip, 7.0, 30.0);

        REQUIRE (added.has_value());
        REQUIRE (added->size() == 4u);
        CHECK ((*added)[2].seconds == doctest::Approx (7.0));
        CHECK ((*added)[2].levelDb == doctest::Approx (-10.0));

        for (const auto seconds : { 3.0, 4.5, 7.0, 8.5, 11.0 })
            CHECK (model::laneLevelAt (*added, seconds) == doctest::Approx (model::laneLevelAt (dip, seconds)));

        //  Beyond both ends it holds, so a point added out there is on the held line.
        const auto early = model::insertLanePoint (dip, 1.0, 30.0);
        REQUIRE (early.has_value());
        CHECK (early->front().levelDb == doctest::Approx (0.0));

        //  Not on top of another, and not outside the file.
        CHECK_FALSE (model::insertLanePoint (dip, 5.0, 30.0).has_value());
        CHECK_FALSE (model::insertLanePoint (dip, 31.0, 30.0).has_value());
        CHECK_FALSE (model::insertLanePoint (dip, -1.0, 30.0).has_value());
    }

    SUBCASE ("a dragged point stays between its neighbours, in the file, at a level a cue may take")
    {
        auto moved = model::dragLanePoint (dip, 1, 11.0, -200.0, 30.0);
        CHECK (moved.seconds < 9.0);
        CHECK (moved.seconds > 8.99);
        CHECK (moved.levelDb == doctest::Approx (-120.0));

        moved = model::dragLanePoint (dip, 1, 2.0, 40.0, 30.0);
        CHECK (moved.seconds > 4.0);
        CHECK (moved.seconds < 4.01);
        CHECK (moved.levelDb == doctest::Approx (12.0));

        //  THE ENDS MOVE IN TIME TOO - a lane has no ends it must keep - but
        //  not before the file starts, nor past its end.
        CHECK (model::dragLanePoint (dip, 0, -3.0, 0.0, 30.0).seconds == doctest::Approx (0.0));
        CHECK (model::dragLanePoint (dip, 2, 45.0, 0.0, 30.0).seconds == doctest::Approx (30.0));

        //  And the lane with it moved is still a lane.
        const auto lane = model::withLanePoint (dip, 1, 6.5, -9.0, 30.0);
        CHECK (model::whyNotALane (lane).empty());
        CHECK (lane[1].seconds == doctest::Approx (6.5));
    }

    SUBCASE ("any point may go, and the last one gone is no lane")
    {
        CHECK (model::removeLanePoint (dip, 0).size() == 2u);
        CHECK (model::removeLanePoint (dip, 2).size() == 2u);
        CHECK (model::removeLanePoint ({ { 3.0, -6.0 } }, 0).empty());
        CHECK (model::removeLanePoint (dip, 7).size() == 3u);
    }

    SUBCASE ("drawn on a fader's throw, and found by how close it looks")
    {
        //  The strips' own law: unity high up, silence at the bottom (DD).
        CHECK (model::laneHeightFor (0.0) == doctest::Approx (model::fractionForDb (0.0)));
        CHECK (model::laneHeightFor (-120.0) == doctest::Approx (0.0));
        CHECK (model::laneLevelForHeight (model::laneHeightFor (-9.5)) == doctest::Approx (-9.5));

        const auto atFive = model::laneHeightFor (-20.0);

        CHECK (model::nearestLanePoint (dip, 5.02, atFive + 0.01, 0.1, 0.05) == 1u);
        CHECK (model::nearestLanePoint (dip, 6.0, atFive, 0.1, 0.05) == static_cast<std::size_t> (-1));
        CHECK (model::onLaneLine (dip, 7.0, model::laneHeightFor (-10.0), 0.02));
        CHECK_FALSE (model::onLaneLine (dip, 7.0, model::laneHeightFor (0.0), 0.02));

        //  An empty lane's line is unity, where the cue is as written.
        CHECK (model::onLaneLine ({}, 12.0, model::laneHeightFor (0.0), 0.02));
    }

    SUBCASE ("the throw smoothed: the fader's points, no corner between them, rising all the way, its own inverse")
    {
        /*  The author, 2026-10-25, of a ramp from about -89 to -20 dB bent where
            it crossed -60: "Can't the scale be more progressive than with a
            sharp change like this." The fader's own law turns a corner there. */
        CHECK (model::laneHeightFor (-60.0) == doctest::Approx (model::fractionForDb (-60.0)));
        CHECK (model::laneHeightFor (12.0) == doctest::Approx (1.0));

        const auto slope = [] (double db, double by)
        {
            return (model::laneHeightFor (db + by) - model::laneHeightFor (db)) / by;
        };

        //  The same slope arriving at -60 and at unity as leaving them: no corner.
        for (const auto knee : { -60.0, 0.0 })
        {
            INFO ("at " << knee << " dB");
            CHECK (slope (knee - 0.01, 0.01) == doctest::Approx (slope (knee, 0.01)).epsilon (0.01));
        }

        //  The fader's own throw does turn one there, which is what was drawn before.
        CHECK (std::abs ((model::fractionForDb (-60.0) - model::fractionForDb (-60.01)) / 0.01
                         - (model::fractionForDb (-59.99) - model::fractionForDb (-60.0)) / 0.01) > 0.005);

        auto previous = -1.0;

        for (auto db = -120.0; db <= 12.0; db += 0.25)
        {
            INFO (db << " dB");
            const auto height = model::laneHeightFor (db);
            CHECK (height > previous);
            CHECK (model::laneLevelForHeight (height) == doctest::Approx (db).epsilon (0.0001));
            previous = height;
        }
    }

    SUBCASE ("a typed level reads the way the window writes one")
    {
        CHECK (model::levelFrom ("-6").value() == doctest::Approx (-6.0));
        CHECK (model::levelFrom (" -6.5 dB").value() == doctest::Approx (-6.5));
        CHECK (model::levelFrom ("+3").value() == doctest::Approx (3.0));
        CHECK (model::levelFrom ("silence").value() == doctest::Approx (-120.0));

        //  And whatever the box itself shows reads back as the same level.
        for (const auto level : { -120.0, -18.0, -6.5, 0.0, 3.0 })
            CHECK (model::levelFrom (model::faderText (level) + " dB").value() == doctest::Approx (level));
        CHECK_FALSE (model::levelFrom ("loud").has_value());
        CHECK_FALSE (model::levelFrom ("40").has_value());
        CHECK_FALSE (model::levelFrom ("").has_value());
    }
}

TEST_CASE ("client: the waveform's reading carries the cue's level lane, and the lock")
{
    Rig rig ("phase4");

    const auto lane = model::laneAddress ("P4MED001");

    REQUIRE (rig.apply (1, "cli", "node.set", { osc::Value::string (lane),
                                                osc::Value::string ("4 0 5 -20 9 0") }).applied == 1);

    const auto reading = model::readFoot (*rig.publish (1),
                                          { model::Subject::Kind::waveform, "P4MED001" });

    REQUIRE (reading.lane.size() == 3u);
    CHECK (reading.lane[1].seconds == doctest::Approx (5.0));
    CHECK (reading.lane[1].levelDb == doctest::Approx (-20.0));
    CHECK_FALSE (reading.locked);

    //  A cue that is not media has no lane to read, whatever its rows say.
    CHECK (model::readLane (*rig.publish (1), "P4GRP001").empty());
}

TEST_CASE ("client: the waveform's reading carries a lane for each mix and aux, a send's with its points")
{
    /*  Namespace draft §28, QB: the picker's entries after Level are the
        show's mixes and auxes by name, each with its own lane - and since
        §178 one the cue does not send into yet is there too, with no send and
        nothing drawn. The fixture's cue sends into the foldback and not into
        the reverb. */
    Rig rig ("live");

    CHECK (model::sendLaneAddress ("RV000006") == "/godot/send/RV000006/levelLane");

    REQUIRE (rig.apply (1, "cli", "node.set", { osc::Value::string (model::sendLaneAddress ("RV000006")),
                                                osc::Value::string ("1 -30 3 0") }).applied == 1);

    const auto snapshot = rig.publish (1);
    const auto reading = model::readFoot (*snapshot, { model::Subject::Kind::waveform, "RV000002" });

    REQUIRE (reading.sendLanes.size() == 2u);

    const auto foldback = std::find_if (reading.sendLanes.begin(), reading.sendLanes.end(),
                                        [] (const model::SendLaneReading& send) { return send.sendId == "RV000006"; });
    REQUIRE (foldback != reading.sendLanes.end());
    CHECK (foldback->busName == "Foldback");
    REQUIRE (foldback->points.size() == 2u);
    CHECK (foldback->points[0].levelDb == doctest::Approx (-30.0));
    CHECK (foldback->points[1].seconds == doctest::Approx (3.0));

    //  The reverb: a lane with no send yet, nothing drawn, its mix named.
    const auto& other = reading.sendLanes[foldback == reading.sendLanes.begin() ? 1u : 0u];
    CHECK (other.sendId.empty());
    CHECK_FALSE (other.busId.empty());
    CHECK (other.points.empty());

    //  The level's own lane is the cue's, and none is drawn on it.
    CHECK (reading.lane.empty());

    //  Read by its address, the same points.
    CHECK (model::readLaneAt (*snapshot, model::sendLaneAddress ("RV000006")).size() == 2u);
}

TEST_CASE ("client: the faders flipped to a cue read as the tree says, a lane to each fader by the name a person reads")
{
    /*  Namespace draft §34: the cue the faders show, whether a pass runs, and
        a fader for each lane in strip order - the level, then the show's mixes
        by name - armed or not, riding the number as heard. The waveform's
        reading carries it, whichever cue it is for, so the panel can say when
        it is another's. */
    Rig rig ("surfaces");
    cue::LaneTable lanes;
    rig.parameters.setLanes (&lanes);

    auto reading = model::readLaneRecord (*rig.publish (0));
    CHECK (reading.cue.empty());
    CHECK_FALSE (reading.flipped);
    CHECK (reading.shown.empty());
    REQUIRE_FALSE (reading.faders.empty());
    CHECK (reading.faders[0].key == "level");
    CHECK_FALSE (reading.faders[0].hasRide);

    lanes.flip ("SRF00005");
    lanes.rideOf ("level").rideDb = -12.0;
    lanes.setArmed ("level", true);
    rig.parameters.markStale();
    reading = model::readLaneRecord (*rig.publish (1));

    CHECK (reading.cue == "SRF00005");
    CHECK (reading.flipped);
    CHECK_FALSE (reading.recording);
    CHECK (reading.shown == "level");       // a flip begins on the level (169, BSS)

    const auto* level = reading.faderOf ("level");
    REQUIRE (level != nullptr);
    CHECK (level->name == "Level");
    CHECK (level->armed);
    REQUIRE (level->hasRide);
    CHECK (level->rideDb == doctest::Approx (-12.0));
    CHECK (reading.armedNames() == std::vector<std::string> { "Level" });

    //  Every mix of the show is a fader after it, by its name.
    for (std::size_t k = 1; k < reading.faders.size(); ++k)
    {
        CHECK_FALSE (reading.faders[k].name.empty());
        CHECK_FALSE (reading.faders[k].armed);
    }

    //  The lane a SELECT or the picker chose is the lane looked at.
    lanes.shown = "level/none";
    rig.parameters.markStale();
    CHECK (model::readLaneRecord (*rig.publish (2)).shown == "level/none");
    lanes.shown = "level";

    lanes.startPass ("RN000001");
    rig.parameters.markStale();
    CHECK (model::readLaneRecord (*rig.publish (3)).recording);

    const auto foot = model::readFoot (*rig.publish (3), { model::Subject::Kind::waveform, "SRF00005" });
    CHECK (foot.laneRecord.recording);
    CHECK (foot.laneRecord.cue == "SRF00005");

    //  A ride's address says its lane; any other says none.
    CHECK (model::laneKeyOfRide ("/godot/surface/laneRide") == std::optional<std::string> ("level"));
    CHECK (model::laneKeyOfRide ("/godot/bus/SN000010/laneRide") == std::optional<std::string> ("SN000010"));
    CHECK_FALSE (model::laneKeyOfRide ("/godot/dca/D1/trim").has_value());
}

TEST_CASE ("client: a pan lane's axis is a lean - drawn straight, said and typed as the pan pages say it (152)")
{
    using model::LaneAxis;

    //  The right at the top, the centre half way, straight between (BKZ).
    CHECK (model::laneHeightOn (LaneAxis::lean, -1.0) == doctest::Approx (0.0));
    CHECK (model::laneHeightOn (LaneAxis::lean, 0.0) == doctest::Approx (0.5));
    CHECK (model::laneHeightOn (LaneAxis::lean, 0.5) == doctest::Approx (0.75));
    CHECK (model::laneValueOn (LaneAxis::lean, 0.75) == doctest::Approx (0.5));
    CHECK (model::laneRestHeight (LaneAxis::lean) == doctest::Approx (0.5));

    //  A level's axis is the fader's, as it always was.
    CHECK (model::laneHeightOn (LaneAxis::level, -6.0) == doctest::Approx (model::laneHeightFor (-6.0)));
    CHECK (model::laneRestHeight (LaneAxis::level) == doctest::Approx (model::laneHeightFor (0.0)));

    //  The pan pages' words (BCI), and what a hand may type.
    CHECK (model::leanText (0.0) == "C");
    CHECK (model::leanText (-0.3) == "L 30");
    CHECK (model::leanText (1.0) == "R 100");
    CHECK (model::leanFrom ("L 30") == std::optional<double> (-0.3));
    CHECK (model::leanFrom ("r100") == std::optional<double> (1.0));
    CHECK (model::leanFrom ("C") == std::optional<double> (0.0));
    CHECK (model::leanFrom ("-0.25") == std::optional<double> (-0.25));
    CHECK_FALSE (model::leanFrom ("1.5").has_value());
    CHECK_FALSE (model::leanFrom ("L 130").has_value());
    CHECK_FALSE (model::leanFrom ("-6 dB").has_value());

    //  A dragged lean is held to a side; a lean past one is no lane; a level is judged as a level.
    const std::vector<model::LanePoint> points { { 1.0, 0.0 }, { 3.0, 0.5 } };
    CHECK (model::withLanePoint (points, 1, 3.0, 4.0, 10.0, LaneAxis::lean)[1].levelDb == doctest::Approx (1.0));
    CHECK (model::whyNotALane ({ { 1.0, 1.5 } }, LaneAxis::lean) == "a lean past a side");
    CHECK (model::whyNotALane ({ { 1.0, -6.0 } }).empty());
    CHECK (model::panLaneAddress ("SND00001") == "/godot/send/SND00001/panLane");

    //  Picked by its height on its own axis.
    CHECK (model::nearestLanePoint (points, 3.0, 0.75, 0.1, 0.05, LaneAxis::lean) == 1u);
    CHECK (model::nearestLanePoint (points, 3.0, 0.75, 0.1, 0.05) == static_cast<std::size_t> (-1));
}

TEST_CASE ("client: an EQ or dynamics lane's axis is its row's range, a frequency on an octave's scale; said and typed with its unit (153)")
{
    using model::LaneAxis;
    const auto freq = LaneAxis::param (20.0, 20000.0, true, 1000.0);
    const auto gain = LaneAxis::param (-24.0, 24.0, false, -3.0);

    //  A frequency's octaves are equal heights: 20 Hz, 632 Hz and 20 kHz at the bottom, the middle, the top.
    CHECK (model::laneHeightOn (freq, 20.0) == doctest::Approx (0.0));
    CHECK (model::laneHeightOn (freq, 632.455532) == doctest::Approx (0.5));
    CHECK (model::laneValueOn (freq, 1.0) == doctest::Approx (20000.0));
    CHECK (model::laneHeightOn (gain, 0.0) == doctest::Approx (0.5));

    //  A lane with no points is the row as written, and that is where a point is added and a drag snaps.
    CHECK (model::laneValueAt ({}, 2.0, gain) == doctest::Approx (-3.0));
    CHECK (model::laneRestHeight (gain) == doctest::Approx (model::laneHeightOn (gain, -3.0)));
    const auto added = model::insertLanePoint ({}, 2.0, 10.0, gain);
    REQUIRE (added.has_value());
    CHECK ((*added)[0].levelDb == doctest::Approx (-3.0));

    //  Held to the range, and judged by it.
    CHECK (model::withLanePoint ({ { 1.0, 0.0 } }, 0, 1.0, 40.0, 10.0, gain)[0].levelDb == doctest::Approx (24.0));
    CHECK (model::whyNotALane ({ { 1.0, 5.0 } }, freq) == "a value outside its range");

    CHECK (model::paramText (2000.0, "Hz") == "2 kHz");
    CHECK (model::paramText (120.0, "Hz") == "120 Hz");
    CHECK (model::paramText (-6.0, "dB") == "-6 dB");
    CHECK (model::paramFrom ("2.5 kHz", "Hz") == std::optional<double> (2500.0));
    CHECK (model::paramFrom ("2k", "Hz") == std::optional<double> (2000.0));
    CHECK (model::paramFrom ("-6 dB", "dB") == std::optional<double> (-6.0));
    CHECK_FALSE (model::paramFrom ("loud", "dB").has_value());
}

TEST_CASE ("client: a pass that wrote a send's pan names it by its mix (152)")
{
    Rig rig ("surfaces");
    cue::LaneTable lanes;
    rig.parameters.setLanes (&lanes);

    lanes.flip ("SRF00005");
    lanes.startPass ("RN000001");

    //  A mix the tree has no name for is said by its identifier, as a level lane's mix is.
    lanes.endPass ("4242 SRF00005 kept 7 12 41.5 level MIX00009/pan");
    rig.parameters.markStale();
    const auto reading = model::readLaneRecord (*rig.publish (1));

    CHECK (reading.pass.lanes == std::vector<std::string> { "Level", "MIX00009 pan" });
}

TEST_CASE ("client: what a lane's last pass ended in is read from the tree and said in words, a full stop in every locale")
{
    /*  Namespace draft §30.4, §34: `lanePass` says what the pass did - the
        points it wrote, the seconds they span and the lanes, or that nothing
        was written and why - under the recorder's own name, the button's. */
    Rig rig ("surfaces");
    cue::LaneTable lanes;
    rig.parameters.setLanes (&lanes);

    auto reading = model::readLaneRecord (*rig.publish (0));
    CHECK (reading.pass.tick < 0);
    CHECK (model::lanePassWords (reading.pass).empty());

    lanes.flip ("SRF00005");
    lanes.startPass ("RN000001");
    lanes.endPass ("4242 SRF00005 kept 7 12 41.5 level");
    rig.parameters.markStale();
    reading = model::readLaneRecord (*rig.publish (1));

    CHECK (reading.flipped);                    // UM: the faders stay on the cue
    CHECK (reading.pass.tick == 4242);
    CHECK (reading.pass.cue == "SRF00005");
    CHECK (reading.pass.how == "kept");
    REQUIRE (reading.pass.spans);
    CHECK (reading.pass.points == 7);
    CHECK (reading.pass.from == doctest::Approx (12.0));
    CHECK (reading.pass.to == doctest::Approx (41.5));
    CHECK (reading.pass.lanes == std::vector<std::string> { "Level" });
    CHECK (model::lanePassWords (reading.pass) == "Autom.: Level - 7 points, 12.0\xe2\x80\x93" "41.5 s");

    model::LanePass pass;
    pass.tick = 10;
    pass.cue = "SRF00005";

    //  Past a minute, as the ruler writes it; one point is a point; two lanes by name.
    pass.how = "kept";
    pass.spans = true;
    pass.points = 1;
    pass.from = 150.25;
    pass.to = 224.3;
    pass.lanes = { "Level", "Face" };
    CHECK (model::lanePassWords (pass) == "Autom.: Level, Face - 1 point, 2:30.3\xe2\x80\x93" "3:44.3");

    //  A record from before the numbers were carried.
    pass.spans = false;
    CHECK (model::lanePassWords (pass) == "Autom.: written");

    //  And every end that wrote nothing, saying why.
    pass.how = "untouched";
    CHECK (model::lanePassWords (pass) == "Autom.: nothing written - no armed fader was touched while the cue played");
    pass.how = "locked";
    CHECK (model::lanePassWords (pass) == "Autom.: nothing written - the show is locked");
    pass.how = "dropped";
    CHECK (model::lanePassWords (pass) == "Autom.: nothing written - the pass was dropped");
}

TEST_CASE ("client: the lanes' refusals read as sentences under the recorder's name")
{
    /*  Namespace draft §30.4, §34: a pass that does not start writes nothing,
        and that is said in words rather than left to a code. */
    model::TransportReading reading;

    reading.lastError = "5411 26 window not-flipped lane.record";
    CHECK (reading.errorLine() == "Autom. not recorded: the faders show no cue - press Autom. first");

    reading.lastError = "5411 26 window busy lane.record";
    CHECK (reading.errorLine() == "Autom.: a pass is running - stop it first");

    reading.lastError = "5411 26 window locked lane.record";
    CHECK (reading.errorLine() == "Autom. not recorded: the show is locked");

    reading.lastError = "5411 26 window locked lane.arm";
    CHECK (reading.errorLine() == "Autom. not armed: the show is locked");

    reading.lastError = "5411 26 window locked lane.rec";
    CHECK (reading.errorLine() == "Autom. not armed: the show is locked");

    reading.lastError = "5411 26 window bad-value lane.arm";
    CHECK (reading.errorLine() == "Autom. records an audio cue's level and sends only");

    reading.lastError = "5411 26 window busy lane.free";
    CHECK (reading.errorLine() == "Autom.: a pass is running - stop it first");

    /*  The engine's own join, refused - its run gone, or a hand's pass begun
        first - is nothing anybody asked for, and nothing is said (169). */
    reading.lastError = "5411 26 engine bad-value lane.join";
    CHECK (reading.errorLine().empty());

    reading.lastError = "5411 26 engine busy lane.join";
    CHECK (reading.errorLine().empty());

    //  Anything else on the lanes is the engine's words, as before.
    reading.lastError = "5411 26 window bad-value lane.rec";
    CHECK (reading.errorLine() == "lane.rec refused: bad-value");
}

TEST_CASE ("client: a view follows a playhead at a readable scale, paging rather than scrolling, and frames a stretch")
{
    /*  Namespace draft §30.4: a 647-second file drawn whole is a pixel and a
        half a second, and a ride drawn at that scale is a smudge. While a pass
        records the window follows no wider than a minute (or as close as the
        hand had zoomed), and when it ends what was written is framed. */
    model::View view;
    view.reset (647.0);

    //  Whole, it narrows to a minute, the playhead in it.
    view.follow (10.0, 60.0);
    CHECK (view.span() == doctest::Approx (60.0));
    CHECK (view.from == doctest::Approx (0.0));
    CHECK (view.to == doctest::Approx (60.0));

    //  Inside the window it stays still - the picture does not move under the eye.
    view.follow (40.0, 60.0);
    CHECK (view.from == doctest::Approx (0.0));

    //  Into its last tenth it pages, the playhead a quarter of the way in.
    view.follow (55.0, 60.0);
    CHECK (view.from == doctest::Approx (40.0));
    CHECK (view.span() == doctest::Approx (60.0));

    //  A playhead outside the window - a seek - pages to it.
    view.follow (300.0, 60.0);
    CHECK (view.from == doctest::Approx (285.0));

    //  Near the end it stays inside the file.
    view.follow (640.0, 60.0);
    CHECK (view.to == doctest::Approx (647.0));
    CHECK (view.span() == doctest::Approx (60.0));

    //  Zoomed closer by hand, the hand's zoom is kept.
    view.from = 100.0;
    view.to = 110.0;
    view.follow (105.0, 60.0);
    CHECK (view.from == doctest::Approx (100.0));
    view.follow (120.0, 60.0);
    CHECK (view.span() == doctest::Approx (10.0));
    CHECK (view.from == doctest::Approx (117.5));

    //  Framing what a pass wrote: a tenth of its length either side, a second at the least.
    view.frame (12.0, 41.5);
    CHECK (view.from == doctest::Approx (9.05));
    CHECK (view.to == doctest::Approx (44.45));

    view.frame (0.0, 0.5);
    CHECK (view.from == doctest::Approx (0.0));
    CHECK (view.span() == doctest::Approx (2.5));

    //  Wider than the file, the file.
    view.frame (0.0, 640.0);
    CHECK (view.isWholeThing());
}

TEST_CASE ("client: drawing on a fade, point by point")
{
    const std::vector<model::CurvePoint> line { { 0.0, 0.0 }, { 1.0, -20.0 } };

    SUBCASE ("a worded fade becomes a drawn one shaped like the word, so nothing jumps")
    {
        /*  A fade with no points plays its `curve`. The first thing drawn has
            to make a curve the rules accept - two ends and the point asked
            for - and the ends take the levels the fade already has. */
        const auto made = model::insertAt ({}, 0.5, 0.0, -20.0);

        REQUIRE (made.has_value());
        REQUIRE (made->size() == 3);
        CHECK ((*made)[0].t == doctest::Approx (0.0));
        CHECK ((*made)[2].t == doctest::Approx (1.0));
        CHECK ((*made)[2].levelDb == doctest::Approx (-20.0));

        //  And the new one sits on the line the word already drew.
        CHECK ((*made)[1].levelDb == doctest::Approx (-10.0));
        CHECK (model::whyNotACurve (*made).empty());
    }

    SUBCASE ("a point added to a drawn curve changes the shape not at all")
    {
        /*  Which is what makes adding one safe to do while listening: it lands
            on the line that is already there, and only moving it does anything. */
        const auto more = model::insertAt (line, 0.25, 0.0, -20.0);

        REQUIRE (more.has_value());
        REQUIRE (more->size() == 3);
        CHECK ((*more)[1].t == doctest::Approx (0.25));
        CHECK ((*more)[1].levelDb == doctest::Approx (-5.0));
    }

    SUBCASE ("and one at a moment already taken is refused rather than doubled")
    {
        CHECK_FALSE (model::insertAt (line, 0.0, 0.0, -20.0).has_value());
        CHECK_FALSE (model::insertAt (line, 1.0, 0.0, -20.0).has_value());
    }

    SUBCASE ("the ends move in level and never in time")
    {
        /*  A curve that began after nought would leave a stretch of the fade
            it says nothing about, which the engine's door refuses. */
        const auto first = model::dragTo (line, 0, 0.4, -6.0);
        CHECK (first.t == doctest::Approx (0.0));
        CHECK (first.levelDb == doctest::Approx (-6.0));

        const auto last = model::dragTo (line, 1, 0.6, -3.0);
        CHECK (last.t == doctest::Approx (1.0));
        CHECK (last.levelDb == doctest::Approx (-3.0));
    }

    SUBCASE ("and a middle one stays strictly inside its neighbours")
    {
        const std::vector<model::CurvePoint> three { { 0.0, 0.0 }, { 0.5, -10.0 },
                                                     { 1.0, -20.0 } };

        CHECK (model::dragTo (three, 1, -1.0, 0.0).t > 0.0);
        CHECK (model::dragTo (three, 1, 2.0, 0.0).t < 1.0);

        //  A level outside what a fade may reach is clamped, not written.
        CHECK (model::dragTo (three, 1, 0.5, -400.0).levelDb
                 == doctest::Approx (model::quietestDb));
        CHECK (model::dragTo (three, 1, 0.5, 400.0).levelDb
                 == doctest::Approx (model::loudestFadeDb));
    }

    SUBCASE ("neither end can be taken away, and a middle one can")
    {
        const std::vector<model::CurvePoint> three { { 0.0, 0.0 }, { 0.5, -10.0 },
                                                     { 1.0, -20.0 } };

        CHECK_FALSE (model::removeAt (three, 0).has_value());
        CHECK_FALSE (model::removeAt (three, 2).has_value());

        const auto fewer = model::removeAt (three, 1);
        REQUIRE (fewer.has_value());
        CHECK (fewer->size() == 2);
        CHECK (model::whyNotACurve (*fewer).empty());
    }
}

TEST_CASE ("client: a timeline group's members are bars, and a sequence's are a consequence")
{
    /*  PRD 3.6: a timeline schedules every member at the group's entry and
        each one's pre-wait is its OFFSET from that moment - so a bar's left
        edge IS its pre-wait, and moving it writes one number. A sequence runs
        them one after another, where a member's position is arithmetic over
        everything above it. */
    Rig rig;

    const auto list = "7K2QM9X4";

    rig.apply (1, "window", "cue.create",
               { osc::Value::string (list), osc::Value::int32 (0),
                 osc::Value::string ("group"), osc::Value::string ("Scene"),
                 osc::Value::string ("GRPXXXX1") });

    const auto member = [&rig] (std::int64_t tick, const char* id, const char* name,
                                int at, const char* preWait)
    {
        rig.apply (tick, "window", "cue.create",
                   { osc::Value::string ("GRPXXXX1"), osc::Value::int32 (at),
                     osc::Value::string ("memo"), osc::Value::string (name),
                     osc::Value::string (id) });

        rig.apply (tick + 1, "window", "node.set",
                   { osc::Value::string (std::string ("/godot/cue/") + id + "/preWait"),
                     osc::Value::string (preWait) });
    };

    member (2, "MEMXXXX1", "First",  0, "1");
    member (4, "MEMXXXX2", "Second", 1, "4");

    SUBCASE ("a sequence says so and is not arranged by dragging")
    {
        const auto reading = model::readTimeline (*rig.publish (6), "GRPXXXX1");

        CHECK (reading.mode == "sequence");
        CHECK_FALSE (reading.draggable);
        REQUIRE (reading.bars.size() == 2);

        /*  A memo takes no time, so the second starts at its own pre-wait
            after the first - which is a sum and not a decision. */
        CHECK (reading.bars[0].at == doctest::Approx (1.0));
        CHECK (reading.bars[1].at == doctest::Approx (5.0));
    }

    SUBCASE ("a timeline puts every member at its own pre-wait, and can be dragged")
    {
        rig.apply (6, "window", "node.set",
                   { osc::Value::string ("/godot/cue/GRPXXXX1/mode"),
                     osc::Value::string ("timeline") });

        const auto reading = model::readTimeline (*rig.publish (7), "GRPXXXX1");

        CHECK (reading.mode == "timeline");
        CHECK (reading.draggable);
        REQUIRE (reading.bars.size() == 2);

        //  Both measured from the group's entry, not from each other.
        CHECK (reading.bars[0].at == doctest::Approx (1.0));
        CHECK (reading.bars[1].at == doctest::Approx (4.0));
        CHECK (reading.bars[0].name == "First");
    }

    SUBCASE ("a cue that is not a group has no members to arrange")
    {
        const auto reading = model::readTimeline (*rig.publish (6), "B3N8R5TW");

        CHECK (reading.bars.empty());
        CHECK_FALSE (reading.notice.empty());
    }
}

TEST_CASE ("client: an automatic Crossfade's members overlap on the timeline as the engine places them (§69)")
{
    Rig rig;
    const std::map<std::string, double> lengths { { "tone.wav", 4.0 } };
    rig.parameters.setMediaDurations (&lengths);

    const std::string list = "7K2QM9X4";
    const auto chain = rig.document.createCue (list, 0, "group", "Chain", {}, { { "advance", "auto" } });
    REQUIRE (chain.ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain.id + "/join", "crossfade").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain.id + "/joinLength", "1").ok);

    for (int index = 0; index < 3; ++index)
    {
        const auto member = rig.document.createCue (chain.id, index, "media", "Tone");
        REQUIRE (member.ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + member.id + "/file", "tone.wav").ok);
    }

    rig.parameters.markStale();
    auto reading = model::readTimeline (*rig.publish (1), chain.id);
    REQUIRE (reading.bars.size() == 3u);

    //  Four seconds each, the next a second before the end of the one before.
    CHECK (reading.bars[0].at == doctest::Approx (0.0));
    CHECK (reading.bars[1].at == doctest::Approx (3.0));
    CHECK (reading.bars[2].at == doctest::Approx (6.0));
    CHECK (reading.span == doctest::Approx (10.0));

    //  Gapless and Let play overlap nothing.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain.id + "/join", "gapless").ok);
    rig.parameters.markStale();
    reading = model::readTimeline (*rig.publish (2), chain.id);
    REQUIRE (reading.bars.size() == 3u);
    CHECK (reading.bars[2].at == doctest::Approx (8.0));
}
TEST_CASE ("client: a sequence's join is a mark on its row, and a member it cannot place says why (§69)")
{
    Rig rig;

    const std::string list = "7K2QM9X4";
    const auto chain = rig.document.createCue (list, 0, "group", "Chain", {}, { { "advance", "auto" } });
    REQUIRE (chain.ok);

    const auto sound = rig.document.createCue (chain.id, 0, "media", "Sound");
    const auto scene = rig.document.createCue (chain.id, 1, "group", "Scene");
    const auto after = rig.document.createCue (chain.id, 2, "media", "After");
    REQUIRE (sound.ok);
    REQUIRE (scene.ok);
    REQUIRE (after.ok);

    const auto rowOf = [&rig] (std::int64_t tick, const std::string& cueId)
    {
        rig.parameters.markStale();
        model::ShowModel show;
        REQUIRE (show.refresh (*rig.publish (tick), "7K2QM9X4"));
        const auto at = show.indexOf (cueId);
        REQUIRE (at >= 0);
        return show.rows()[static_cast<std::size_t> (at)];
    };

    const auto said = [] (const model::Row& row, const std::string& text)
    {
        const auto marks = model::marksFor (row);
        return std::any_of (marks.begin(), marks.end(), [&text] (const model::Mark& mark) { return mark.text == text; });
    };

    //  Let play says nothing, as the ordinary case does - nor do its members.
    CHECK_FALSE (said (rowOf (1, chain.id), "gapless"));
    CHECK (rowOf (1, sound.id).joinNote.empty());

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain.id + "/join", "crossfade").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain.id + "/joinLength", "1.5").ok);
    CHECK (said (rowOf (2, chain.id), "crossfade 1.5 s"));

    //  The sound crosses into the scene? No: a scene is never placed. The scene into the sound? Its end is not known.
    const auto into = rowOf (3, sound.id);
    CHECK (into.joinNote.find ("scene is never placed") != std::string::npos);
    CHECK (said (into, "let play"));
    CHECK (rowOf (3, scene.id).joinNote.find ("not known ahead") != std::string::npos);

    //  The last member has no boundary after it, and a manual act none to read ahead.
    CHECK (rowOf (3, after.id).joinNote.empty());
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + chain.id + "/advance", "manual").ok);
    CHECK (rowOf (4, sound.id).joinNote.empty());
    CHECK (said (rowOf (4, chain.id), "crossfade 1.5 s"));
}
TEST_CASE ("client: a nested group's bar is as long as what is inside it")
{
    /*  The author, 2026-09-22: "can you resolve nested groups?" No group's
        length is published - the engine keeps it inside its own static walk -
        but everything the sum is MADE of is published a level at a time, so
        the client walks down and does the same arithmetic.

        Under the same guards, and each one is a reason the answer cannot be
        known rather than a formality. */
    Rig rig ("phase4");

    const auto reading = [&rig] (std::int64_t tick, const char* group)
    {
        return model::readTimeline (*rig.publish (tick), group);
    };

    /*  `phase4` has a scene group with a ramp and two beds in it. Made a
        timeline so its own members are placed by their pre-waits, and wrapped
        so there is a nested one to resolve. */
    rig.apply (1, "window", "cue.create",
               { osc::Value::string ("P4ACT001"), osc::Value::int32 (0),
                 osc::Value::string ("group"), osc::Value::string ("Outer"),
                 osc::Value::string ("GRPAXXX1") });

    rig.apply (2, "window", "node.set",
               { osc::Value::string ("/godot/cue/GRPAXXX1/mode"),
                 osc::Value::string ("timeline") });

    rig.apply (3, "window", "cue.create",
               { osc::Value::string ("GRPAXXX1"), osc::Value::int32 (0),
                 osc::Value::string ("group"), osc::Value::string ("Inner"),
                 osc::Value::string ("GRPBXXX1") });

    rig.apply (4, "window", "node.set",
               { osc::Value::string ("/godot/cue/GRPBXXX1/mode"),
                 osc::Value::string ("timeline") });

    /*  Asserted rather than assumed. Identifiers are Crockford base32 and the
        alphabet skips I, L, O and U, so a test id with one of those in it
        creates nothing at all and every check below fails somewhere else
        entirely. */
    REQUIRE (model::text (*rig.publish (4), "/godot/cue/GRPBXXX1/kind") == "group");

    SUBCASE ("an empty nested group reaches nowhere, which is a length and not an unknown")
    {
        const auto outer = reading (5, "GRPAXXX1");

        REQUIRE (outer.bars.size() == 1);
        CHECK (outer.bars[0].isGroup);
        CHECK (outer.bars[0].lengthKnown);
        CHECK (outer.bars[0].length == doctest::Approx (0.0));
    }

    SUBCASE ("and it is as long as the furthest thing inside it reaches")
    {
        /*  A memo takes no time, so the inner group's extent is its member's
            pre-wait: place one at four seconds and the inner group is four
            seconds long, measured from its OWN entry. */
        rig.apply (5, "window", "cue.create",
                   { osc::Value::string ("GRPBXXX1"), osc::Value::int32 (0),
                     osc::Value::string ("memo"), osc::Value::string ("Mark"),
                     osc::Value::string ("MRKXXXX1") });

        rig.apply (6, "window", "node.set",
                   { osc::Value::string ("/godot/cue/MRKXXXX1/preWait"),
                     osc::Value::string ("4") });

        const auto outer = reading (7, "GRPAXXX1");

        REQUIRE (outer.bars.size() == 1);
        CHECK (outer.bars[0].lengthKnown);
        CHECK (outer.bars[0].length == doctest::Approx (4.0));

        SUBCASE ("and the inner group's OWN pre-wait is not counted into its length")
        {
            /*  A bar's left edge is already its pre-wait; a length that
                contained it too would draw the group that much too long, and
                every bar after it in a sequence that much too late. */
            rig.apply (8, "window", "node.set",
                       { osc::Value::string ("/godot/cue/GRPBXXX1/preWait"),
                         osc::Value::string ("3") });

            const auto moved = reading (9, "GRPAXXX1");

            REQUIRE (moved.bars.size() == 1);
            CHECK (moved.bars[0].at == doctest::Approx (3.0));
            CHECK (moved.bars[0].length == doctest::Approx (4.0));
        }

        SUBCASE ("a manual sequence inside cannot be resolved, because a person is in it")
        {
            rig.apply (8, "window", "node.set",
                       { osc::Value::string ("/godot/cue/GRPBXXX1/mode"),
                         osc::Value::string ("sequence") });

            const auto manual = reading (9, "GRPAXXX1");

            REQUIRE (manual.bars.size() == 1);
            CHECK_FALSE (manual.bars[0].lengthKnown);
        }

        SUBCASE ("nor one that loops for ever, or plays some of its members")
        {
            rig.apply (8, "window", "node.set",
                       { osc::Value::string ("/godot/cue/GRPBXXX1/loops"),
                         osc::Value::string ("0") });

            CHECK_FALSE (reading (9, "GRPAXXX1").bars[0].lengthKnown);
        }

        SUBCASE ("and a round count multiplies it")
        {
            rig.apply (8, "window", "node.set",
                       { osc::Value::string ("/godot/cue/GRPBXXX1/loops"),
                         osc::Value::string ("3") });

            CHECK (reading (9, "GRPAXXX1").bars[0].length == doctest::Approx (12.0));
        }
    }

    //  And the reading says what it is inside of, so the panel can climb back up.
    CHECK (reading (5, "GRPBXXX1").parent == "GRPAXXX1");
}

TEST_CASE ("client: shift lines a bar up with another, by any of its edges")
{
    /*  The author, 2026-09-22: "you can snap starts together, start and end,
        end and end with drag+shift modifier". All three fall out of offering
        BOTH edges of the dragged bar to every target - which is why there is
        one comparison here and not three. */
    std::vector<model::Bar> bars;

    model::Bar bed;
    bed.id = "BED";
    bed.name = "The bed";
    bed.at = 4.0;
    bed.length = 6.0;
    bed.lengthKnown = true;
    bars.push_back (bed);

    model::Bar voice;
    voice.id = "VOICE";
    voice.name = "Voice";
    voice.at = 20.0;
    voice.length = 3.0;
    voice.lengthKnown = true;
    bars.push_back (voice);

    const auto targets = model::snapTargets (bars, "VOICE");

    /*  THE GROUP'S ENTRY AND BOTH EDGES OF THE OTHER BAR, and nothing of the
        dragged one: a bar cannot line up with itself. */
    REQUIRE (targets.size() == 3);
    CHECK (targets[0].seconds == doctest::Approx (0.0));
    CHECK (targets[1].seconds == doctest::Approx (4.0));
    CHECK (targets[2].seconds == doctest::Approx (10.0));

    SUBCASE ("start to start")
    {
        const auto found = model::snapTo (4.4, 3.0, true, targets, 1.0);

        REQUIRE (found.has_value());
        CHECK (found->at == doctest::Approx (4.0));
        CHECK (found->said.find ("start") != std::string::npos);
        CHECK (found->said.find ("The bed") != std::string::npos);
    }

    SUBCASE ("start to end")
    {
        const auto found = model::snapTo (9.7, 3.0, true, targets, 1.0);

        REQUIRE (found.has_value());
        CHECK (found->at == doctest::Approx (10.0));
    }

    SUBCASE ("end to end: the START is what gets written, however the match was made")
    {
        /*  The dragged bar is three seconds long, so lining its END up with
            the bed's end at ten puts its start at seven. */
        const auto found = model::snapTo (7.2, 3.0, true, targets, 1.0);

        REQUIRE (found.has_value());
        CHECK (found->at == doctest::Approx (7.0));
        CHECK (found->said.find ("its end") != std::string::npos);
    }

    SUBCASE ("and back to the group's entry, which is always there to line up with")
    {
        const auto found = model::snapTo (0.3, 3.0, true, targets, 1.0);

        REQUIRE (found.has_value());
        CHECK (found->at == doctest::Approx (0.0));
        CHECK (found->said.find ("group") != std::string::npos);
    }

    SUBCASE ("nothing near is no answer rather than a wrong one")
    {
        CHECK_FALSE (model::snapTo (14.0, 3.0, true, targets, 1.0).has_value());
    }

    SUBCASE ("a bar whose length nobody knows offers no end to line up with")
    {
        /*  A group's length never reaches a client at all, and a media file
            this build could not read has none either. Offering their "end"
            would be offering their start wearing a different word. */
        bars[0].lengthKnown = false;

        const auto fewer = model::snapTargets (bars, "VOICE");
        REQUIRE (fewer.size() == 2);

        //  And the dragged bar's own end is not offered either.
        CHECK_FALSE (model::snapTo (7.2, 3.0, false, fewer, 1.0).has_value());
    }

    //  A member cannot begin before the group it is inside of.
    CHECK (model::preWaitFor (-3.0) == doctest::Approx (0.0));
    CHECK (model::preWaitFor (2.5) == doctest::Approx (2.5));
}

TEST_CASE ("client: a fader's throw bends where a hand expects it to")
{
    /*  A straight -120..+12 scale puts unity nine tenths of the way up and
        spends its bottom half below audibility. The taper is four points and
        straight between them, and what has to be true of it is that it goes
        both ways exactly: a hand drags to a place, reads a number, types the
        number back, and lands on the same place. */
    CHECK (model::fractionForDb (model::silenceDb) == doctest::Approx (0.0));
    CHECK (model::fractionForDb (0.0) == doctest::Approx (0.85));
    CHECK (model::fractionForDb (model::loudestDb) == doctest::Approx (1.0));

    //  Unity sits high, which is the whole reason for the bend.
    CHECK (model::fractionForDb (0.0) > 0.8);

    for (const auto decibels : { -120.0, -90.0, -60.0, -24.0, -6.0, 0.0, 6.0, 12.0 })
    {
        INFO (decibels << " dB");
        CHECK (model::dbForFraction (model::fractionForDb (decibels))
                 == doctest::Approx (decibels));
    }

    //  And nothing outside the range can be asked for, from either end.
    CHECK (model::dbForFraction (-1.0) == doctest::Approx (model::silenceDb));
    CHECK (model::dbForFraction (2.0) == doctest::Approx (model::loudestDb));
    CHECK (model::stepDb (model::loudestDb, 5, false) == doctest::Approx (model::loudestDb));
    CHECK (model::stepDb (model::silenceDb, -5, false) == doctest::Approx (model::silenceDb));

    //  A click is a decibel, a shift-click a tenth.
    CHECK (model::stepDb (-6.0, 1, false) == doctest::Approx (-5.0));
    CHECK (model::stepDb (-6.0, 1, true) == doctest::Approx (-5.9));

    /*  THE WORD AND NOT THE NUMBER AT THE BOTTOM: "-120.0" reads as very quiet
        where what it means is nothing at all. */
    CHECK (model::faderText (model::silenceDb) == "-inf");
    CHECK (model::faderText (-125.0) == "-inf");
    CHECK (model::faderText (0.0) == "0");
    CHECK (model::faderText (-6.25) == "-6.3");
}

TEST_CASE ("client: the mixer draws a strip per mix channel, not per send")
{
    /*  The document holds a `Send` only where somebody set one, so a mixer
        built from the sends would be one you cannot raise a new send on. The
        strips come from the RIG; what is up is what somebody pushed. */
    Rig rig;

    //  `minimal` has two direct outs; make one of them a mix to send into.
    const auto rows = model::readOutputs (*rig.publish (0));
    REQUIRE (rows.size() == 2);

    rig.apply (1, "window", "node.set",
               { osc::Value::string ("/godot/bus/" + rows[1].id + "/kind"),
                 osc::Value::string ("mix") });

    /*  AND A CUE THAT PLAYS SOMETHING. `minimal`'s own cues are memos, which
        have no sends and no direct out - only a media cue has anywhere for a
        sound to go. */
    const std::string cue = "M3D7A5XZ";

    rig.apply (2, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                 osc::Value::string ("media"), osc::Value::string ("Thunder"),
                 osc::Value::string (cue) });

    const auto snapshot = rig.publish (3);

    /*  Asserted rather than assumed: an identifier outside the alphabet, or a
        parent that is not a container, would leave every check below failing
        for a reason that has nothing to do with sends. */
    REQUIRE (model::text (*snapshot, "/godot/cue/" + cue + "/kind") == "media");

    auto strips = model::readSends (*snapshot, cue);
    REQUIRE (strips.size() == 1);
    CHECK (strips[0].busId == rows[1].id);
    CHECK (strips[0].name == "Foldback");

    /*  NO SEND IS DRAWN AT SILENCE, which is what it sounds like - and what
        marks it out is that there is no object behind it to delete. */
    CHECK (strips[0].present() == false);
    CHECK (strips[0].levelDb == doctest::Approx (model::silenceDb));

    SUBCASE ("and one the cue actually sends into carries its level")
    {
        rig.apply (4, "window", "send.create",
                   { osc::Value::string (cue), osc::Value::string (rows[1].id) });

        const auto after = rig.publish (5);
        auto raised = model::readSends (*after, cue);

        REQUIRE (raised.size() == 1);
        CHECK (raised[0].present());
        CHECK (raised[0].levelDb == doctest::Approx (0.0));

        //  And another cue's sends are not this one's.
        CHECK (model::readSends (*after, "F7HR8TVD").front().present() == false);

        /*  ITS PLACE (namespace draft §113): with no channel count the shape
            is none; a mono file into the stereo Foldback is a pan, and the
            pan row is the lean the strip shows. */
        CHECK (raised[0].placement == "none");
        CHECK (raised[0].leanRow().empty());

        rig.apply (6, "window", "node.set",
                   { osc::Value::string ("/godot/cue/" + cue + "/channels"), osc::Value::string ("1") });
        const auto mono = model::readSends (*rig.publish (7), cue);
        REQUIRE (mono.size() == 1);
        CHECK (mono[0].placement == "pan");
        CHECK (mono[0].leanRow() == "pan");
        CHECK (mono[0].width == doctest::Approx (1.0));

        rig.apply (8, "window", "node.set",
                   { osc::Value::string ("/godot/send/" + raised[0].sendId + "/pan"), osc::Value::string ("-0.5") });
        CHECK (model::readSends (*rig.publish (9), cue)[0].lean() == doctest::Approx (-0.5));

        rig.apply (10, "window", "node.set",
                   { osc::Value::string ("/godot/cue/" + cue + "/channels"), osc::Value::string ("2") });
        const auto stereo = model::readSends (*rig.publish (11), cue);
        CHECK (stereo[0].placement == "stereo");
        CHECK (stereo[0].leanRow() == "balance");
        CHECK (stereo[0].lean() == doctest::Approx (0.0));
    }

    SUBCASE ("and one made at a level is born at it, in the same edit (2026-09-25)")
    {
        const auto made = gesture::createSend (cue, rows[1].id, -18.5);
        rig.apply (4, made.origin, made.command, made.args);

        const auto after = rig.publish (5);
        auto raised = model::readSends (*after, cue);

        REQUIRE (raised.size() == 1);
        CHECK (raised[0].present());
        CHECK (raised[0].levelDb == doctest::Approx (-18.5));
    }

    SUBCASE ("and a level the row would refuse makes nothing")
    {
        rig.apply (4, "window", "send.create",
                   { osc::Value::string (cue), osc::Value::string (rows[1].id),
                     osc::Value::string ({}), osc::Value::string ("loud") });

        CHECK (model::readSends (*rig.publish (5), cue).front().present() == false);
    }
}

//==============================================================================
/*  SEVERAL CUES AT ONCE (namespace draft §30.11): the author's report - "I
    managed to open the panel, select multiple media cues and see the send
    levels then, but it didn't spread to the complete selection" - and their
    rule for it, RA: a fader over several picked cues moves every one by the
    same number of decibels, a typed number sets them all, one gesture is one
    undo.
*/
namespace
{
    /*  `minimal` with both its outputs made mixes and three media cues: the
        first two send into the foldback at different levels, the third into
        nothing; the first two into the main at one level. */
    struct ManyRig : Rig
    {
        ManyRig()
        {
            const auto rows = model::readOutputs (*publish (0));
            REQUIRE (rows.size() == 2);
            mainBus = rows[0].id;
            foldback = rows[1].id;

            for (const auto& bus : { mainBus, foldback })
                REQUIRE (apply (1, "window", "node.set", { osc::Value::string ("/godot/bus/" + bus + "/kind"),
                                                           osc::Value::string ("mix") }).applied == 1);

            int index = 0;

            for (const auto& id : { first, second, third })
                REQUIRE (apply (2, "window", "cue.create",
                                { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (index++),
                                  osc::Value::string ("media"), osc::Value::string ("Rain " + id),
                                  osc::Value::string (id) }).applied == 1);

            const auto send = [this] (const std::string& cue, const std::string& bus, const char* level, const char* id)
            {
                REQUIRE (apply (3, "window", "send.create", { osc::Value::string (cue), osc::Value::string (bus),
                                                              osc::Value::string (id), osc::Value::string (level) })
                             .applied == 1);
            };

            send (first, foldback, "-6", "SND0000A");
            send (second, foldback, "-12", "SND0000B");
            send (first, mainBus, "-3", "SND0000C");
            send (second, mainBus, "-3", "SND0000D");

            REQUIRE (apply (4, "window", "node.set", { osc::Value::string ("/godot/cue/" + first + "/level"),
                                                       osc::Value::string ("-4") }).applied == 1);
        }

        const std::string first = "M3D7A5XZ";
        const std::string second = "N4E8B6YZ";
        const std::string third = "P5F9C7ZZ";
        const std::string memo = "B3N8R5TW";
        std::string mainBus, foldback;
    };

    const model::SendStrip& stripInto (const std::vector<model::SendStrip>& strips, const std::string& bus)
    {
        const auto found = std::find_if (strips.begin(), strips.end(),
                                         [&bus] (const model::SendStrip& strip) { return strip.busId == bus; });
        REQUIRE (found != strips.end());
        return *found;
    }
}

TEST_CASE ("client: over several picked cues the send mixer reads every cue's send, draws the anchor's, and says how many")
{
    ManyRig rig;
    const auto snapshot = rig.publish (5);

    REQUIRE (model::text (*snapshot, "/godot/cue/" + rig.memo + "/kind") == "memo");

    /*  THE CUES A PANEL ACTS ON: the anchor first, then the rest in the order
        picked, the memo passed over - and nothing for a panel that is one
        cue's, or for one cue picked. */
    const std::vector<std::string> picked { rig.first, rig.memo, rig.second, rig.third };

    CHECK (model::footCues (*snapshot, model::Subject::Kind::sends, rig.second, picked)
             == std::vector<std::string> { rig.second, rig.first, rig.third });
    CHECK (model::footCues (*snapshot, model::Subject::Kind::eq, rig.second, picked).size() == 3u);
    CHECK (model::footCues (*snapshot, model::Subject::Kind::waveform, rig.second, picked).empty());
    CHECK (model::footCues (*snapshot, model::Subject::Kind::fx, rig.second, picked).empty());
    CHECK (model::footCues (*snapshot, model::Subject::Kind::sends, rig.second, { rig.second }).empty());

    //  An anchor the panel does not serve leads with the first that it does.
    CHECK (model::footCues (*snapshot, model::Subject::Kind::sends, rig.memo, picked).front() == rig.first);

    const auto reading = model::readFoot (*snapshot, { model::Subject::Kind::sends, rig.second }, picked);

    REQUIRE (reading.many());
    CHECK (reading.cues == std::vector<std::string> { rig.second, rig.first, rig.third });
    CHECK (reading.picked == 4u);
    CHECK (reading.subject.objectId == rig.second);
    CHECK (reading.cueName == "3 of 4 cues");
    CHECK (reading.notice.empty());

    //  Every cue's own level, in the reading's order: the master's band.
    REQUIRE (reading.cueLevels.size() == 3u);
    CHECK (reading.cueLevels[0] == doctest::Approx (0.0));
    CHECK (reading.cueLevels[1] == doctest::Approx (-4.0));

    /*  THE FOLDBACK: the anchor's send drawn, every cue's part of it, the
        spread, and one of three with none. */
    const auto& foldback = stripInto (reading.sends, rig.foldback);

    CHECK (foldback.sendId == "SND0000B");
    CHECK (foldback.levelDb == doctest::Approx (-12.0));
    REQUIRE (foldback.each.size() == 3u);
    CHECK (foldback.each[0].cueId == rig.second);
    CHECK (foldback.each[1].sendId == "SND0000A");
    CHECK_FALSE (foldback.each[2].present());
    CHECK (foldback.having() == 2u);
    CHECK (foldback.onCount() == 2u);
    CHECK (foldback.lowestDb == doctest::Approx (-12.0));
    CHECK (foldback.loudestDb == doctest::Approx (-6.0));
    CHECK (foldback.mixed());

    //  The main: two at one level is not mixed.
    const auto& toMain = stripInto (reading.sends, rig.mainBus);
    CHECK (toMain.having() == 2u);
    CHECK_FALSE (toMain.mixed());

    //  Picked whole, the head says how many and no more.
    CHECK (model::readFoot (*snapshot, { model::Subject::Kind::sends, rig.second },
                            { rig.first, rig.second, rig.third }).cueName == "3 cues");

    //  The EQ over the same: every cue's, the lead's drawn.
    const auto eq = model::readFoot (*snapshot, { model::Subject::Kind::eq, rig.second }, picked);
    CHECK (eq.eqs.size() == 3u);
    CHECK (eq.eq.present);

    //  A waveform stays one cue's, the selection notwithstanding.
    const auto wave = model::readFoot (*snapshot, { model::Subject::Kind::waveform, rig.second }, picked);
    CHECK_FALSE (wave.many());
    CHECK (wave.cueName == "Rain " + rig.second);

    //  And over one cue nothing about several is filled.
    const auto one = model::readFoot (*snapshot, { model::Subject::Kind::sends, rig.second });
    CHECK_FALSE (one.many());
    CHECK (stripInto (one.sends, rig.foldback).each.empty());

    SUBCASE ("a drag over the three is one write that the engine takes whole, each send moved by the same")
    {
        //  The foldback's two sends, held where they stood, moved up three decibels.
        std::vector<std::pair<std::string, double>> held;

        for (const auto& share : foldback.each)
            if (share.present())
                held.emplace_back ("/godot/send/" + share.sendId + "/level", share.levelDb);

        const auto event = gesture::setNodes (model::levelsMovedBy (held, 3.0));
        CHECK (event.command == "node.setMany");
        REQUIRE (rig.apply (6, event.origin, event.command, event.args).applied == 1);

        const auto after = model::readFoot (*rig.publish (7), { model::Subject::Kind::sends, rig.second }, picked);
        const auto& moved = stripInto (after.sends, rig.foldback);

        CHECK (moved.levelDb == doctest::Approx (-9.0));
        CHECK (moved.each[1].levelDb == doctest::Approx (-3.0));
        CHECK (moved.loudestDb - moved.lowestDb == doctest::Approx (6.0));
    }

    SUBCASE ("a field typed over the three is one write too")
    {
        const auto event = gesture::setAll ({ "/godot/cue/" + rig.first + "/level", "/godot/cue/" + rig.second + "/level",
                                              "/godot/cue/" + rig.third + "/level" }, "-6");
        CHECK (event.command == "node.setMany");
        REQUIRE (rig.apply (6, event.origin, event.command, event.args).applied == 1);

        const auto after = model::readFoot (*rig.publish (7), { model::Subject::Kind::sends, rig.second }, picked);

        for (const auto level : after.cueLevels)
            CHECK (level == doctest::Approx (-6.0));
    }
}

TEST_CASE ("client: a fader over several cues moves each by the same decibels, held in its own range, and a typed number sets them all")
{
    /*  RA's arithmetic, apart from any window: measured from the grab, so a
        level the bottom held comes back to its place when the hand does. */
    const std::vector<std::pair<std::string, double>> grabbed { { "a", -6.0 }, { "b", -12.0 }, { "c", -118.0 } };

    const auto texts = [] (const std::vector<std::pair<std::string, std::string>>& writes)
    {
        std::vector<std::string> out;

        for (const auto& write : writes)
            out.push_back (write.second);

        return out;
    };

    CHECK (texts (model::levelsMovedBy (grabbed, -5.0)) == std::vector<std::string> { "-11", "-17", "-120" });
    CHECK (texts (model::levelsMovedBy (grabbed, 20.0)) == std::vector<std::string> { "12", "8", "-98" });
    CHECK (texts (model::levelsMovedBy (grabbed, 0.0)) == std::vector<std::string> { "-6", "-12", "-118" });
    CHECK (texts (model::levelsMovedBy (grabbed, 1.5)) == std::vector<std::string> { "-4.5", "-10.5", "-116.5" });
    CHECK (model::levelsMovedBy (grabbed, 0.0).front().first == "a");

    //  Typed, or reset: every one to the one number, clamped and rounded alike.
    CHECK (texts (model::levelsSetTo ({ "a", "b" }, -3.04)) == std::vector<std::string> { "-3", "-3" });
    CHECK (texts (model::levelsSetTo ({ "a" }, 40.0)) == std::vector<std::string> { "12" });
    CHECK (texts (model::levelsSetTo ({ "a" }, -400.0)) == std::vector<std::string> { "-120" });

    //  In the locale-free spelling, French included.
    CHECK (model::levelText (-6.25) == "-6.3");

    /*  AN EQ BAND'S GAIN DRAGGED OVER SEVERAL (TL): the lead's move added to
        each one's own, within the field's range; its frequency and width the
        same for all, as any row typed. */
    CHECK (model::eqGainMoved (3.0, 0.0, 6.0, 24.0) == doctest::Approx (9.0));
    CHECK (model::eqGainMoved (20.0, 0.0, 10.0, 24.0) == doctest::Approx (24.0));
    CHECK (model::eqGainMoved (-20.0, 2.0, -8.0, 24.0) == doctest::Approx (-24.0));

    const auto rows = model::eqRowForAll ({ "M3D7A5XZ", "N4E8B6YZ" }, "eqB2Freq", "800");
    REQUIRE (rows.size() == 2u);
    CHECK (rows[1].first == "/godot/cue/N4E8B6YZ/eqB2Freq");
    CHECK (rows[1].second == "800");
}

TEST_CASE ("client: the panel bar over several cues is the EQ and the sends, opening on the anchor, and says how many")
{
    const auto all = model::openersForMany ({ "media", "mic", "media" }, "N4E8B6YZ");

    REQUIRE (all.size() == 2u);
    CHECK (all[0].value == "eq");
    CHECK (all[1].value == "sends");
    CHECK (all[0].control == model::Control::opener);
    CHECK (all[0].address == "N4E8B6YZ");
    CHECK (all[0].label == "EQ, four bands and two filters, on all 3 cues at once");
    CHECK (all[1].label == "Sends, levels into the show's mix channels, on all 3 cues at once");

    const auto some = model::openersForMany ({ "media", "memo", "fade", "media" }, "N4E8B6YZ");
    REQUIRE (some.size() == 2u);
    CHECK (some[1].label == "Sends, levels into the show's mix channels, on 2 of the 4 cues picked - the media and mic cues");

    const auto alone = model::openersForMany ({ "memo", "media" }, "N4E8B6YZ");
    REQUIRE (alone.size() == 2u);
    CHECK (alone[0].label == "EQ, four bands and two filters, on 1 of the 2 cues picked - the media or mic cue");

    //  Nothing to act on, nothing offered: no waveform, chain or take over several.
    CHECK (model::openersForMany ({ "memo", "fade", "group" }, "N4E8B6YZ").empty());

    //  On a real selection the bar opens on the anchor, or the first cue when the anchor is not picked.
    ManyRig rig;
    const auto snapshot = rig.publish (5);

    const auto anchored = model::inspectMany (*snapshot, { rig.first, rig.second, rig.memo }, rig.second);
    CHECK (anchored.panelCue == rig.second);
    REQUIRE (anchored.panels.size() == 2u);
    CHECK (anchored.panels[0].address == rig.second);
    CHECK (anchored.panels[1].label.find ("2 of the 3 cues picked") != std::string::npos);

    CHECK (model::inspectMany (*snapshot, { rig.first, rig.second }, "ZZZZZZZZ").panelCue == rig.first);
    CHECK (model::inspect (*snapshot, rig.third).panelCue == rig.third);

    //  And the words the head says in place of a name.
    CHECK (model::manyCuesWords (6, 6) == "6 cues");
    CHECK (model::manyCuesWords (6, 8) == "6 of 8 cues");
}

//==============================================================================
/*  THE SHOW'S DEVICES, AND AIMING A CUE AT ONE (2026-09-22).

    A network cue carries the whole address it writes, so which box it is aimed
    at is the front of that address rather than a field. These cases pin the
    two halves of that: reading the devices out of the tree, and the rewrite the
    inspector's target menu commits. The rewrite is pure and is tested as such -
    the menu is the only place in the window where picking an item writes a
    value the window computed rather than one the engine offered, and the thing
    that would make it dangerous is getting the arithmetic wrong.
*/
TEST_CASE ("client: the show's devices are read out of the tree")
{
    Rig rig;

    const auto devices = model::readDevices (*rig.publish (0));

    //  The fixture declares two, both described.
    REQUIRE (devices.size() == 2);

    const auto* wfs = &devices[0];

    for (const auto& row : devices)
        if (row.prefix == "/wfs")
            wfs = &row;

    CHECK (wfs->prefix == "/wfs");
    CHECK (wfs->port == 8000);
    CHECK_FALSE (wfs->opaque());

    /*  A device with no name reads as its prefix, so a list never has a blank
        row in it and a menu always has something to point at. */
    CHECK (wfs->name.empty());
    CHECK (wfs->label() == "/wfs");

    //  Nothing heard yet, and no LISTEN with nothing armed (O.8, O.10).
    CHECK (wfs->heard == 0);
    CHECK (wfs->listen == "off");

    /*  The listener's word, published on the runtime half every publish -
        moved with no command. */
    const auto wfsId = wfs->id;
    rig.parameters.setListenStatus ([wfsId] (const std::string& id)
                                    { return id == wfsId ? std::string ("listening") : std::string ("off"); });

    for (const auto& row : model::readDevices (*rig.publish (1)))
        CHECK (row.listen == (row.id == wfsId ? "listening" : "off"));

    rig.parameters.setListenStatus (nullptr);

    rig.apply (1, "window", "node.set",
               { osc::Value::string ("/godot/mount/" + wfs->id + "/name"),
                 osc::Value::string ("The WFS") });

    CHECK (model::readDevices (*rig.publish (2)).front().label() != "/wfs");
}

TEST_CASE ("client: a base station over HTTPS waits to be trusted until its pin is the certificate it presented")
{
    //  Namespace draft §124, BET: the Network tab's trust entry reads this.
    model::DeviceRow row;
    row.transport = "https";
    CHECK_FALSE (model::waitsForTrust (row));            // nothing presented yet

    row.certificate = "DE:9B:8D:71";
    CHECK (model::waitsForTrust (row));                  // presented, not trusted

    row.pin = "de9b8d71";
    CHECK_FALSE (model::waitsForTrust (row));            // the same, whatever the case and the colons

    row.pin = "00:11:22:33";
    CHECK (model::waitsForTrust (row));                  // another box, or this one reset

    row.transport = "tcp";
    CHECK_FALSE (model::waitsForTrust (row));            // never for a device not over HTTPS
}

TEST_CASE ("client: a device that is two machines says which one leads and which is the other")
{
    //  Namespace draft §208: the Network tab's address cell reads these.
    model::DeviceRow row;
    row.host = "192.168.1.10";
    CHECK (row.leadingHost() == "192.168.1.10");         // one machine: itself
    CHECK (row.followingHost().empty());

    row.secondHost = "192.168.1.11";
    CHECK (row.leadingHost() == "192.168.1.10");         // nothing said yet: the first
    CHECK (row.followingHost() == "192.168.1.11");

    row.leader = "192.168.1.11:8000";                    // the engine's word, host:port
    CHECK (row.leadingHost() == "192.168.1.11");
    CHECK (row.followingHost() == "192.168.1.10");

    row.leader = "192.168.1.10:8000";
    CHECK (row.leadingHost() == "192.168.1.10");
    CHECK (row.followingHost() == "192.168.1.11");
}

TEST_CASE ("client: which device an address is aimed at, and the rewrite that moves it")
{
    std::vector<model::DeviceRow> devices;

    model::DeviceRow desk;
    desk.id = "DESK0001";
    desk.prefix = "/desk";
    desk.name = "Lighting desk";
    devices.push_back (desk);

    model::DeviceRow wfs;
    wfs.id = "WFS00001";
    wfs.prefix = "/wfs";
    devices.push_back (wfs);

    /*  A NESTED PREFIX, because this is what makes "the longest wins" a rule
        rather than a detail: both cover the address and the cue belongs to the
        more specific one. */
    model::DeviceRow aux;
    aux.id = "AUX00001";
    aux.prefix = "/desk/aux";
    devices.push_back (aux);

    SUBCASE ("the longest prefix wins, and the boundary is a separator")
    {
        CHECK (model::deviceOf ("/desk/fader", devices) == "DESK0001");
        CHECK (model::deviceOf ("/desk/aux/1/level", devices) == "AUX00001");

        /*  "/desktop" is not under "/desk". The whole reason this is written
            out rather than a string-start test. */
        CHECK (model::deviceOf ("/desktop/fader", devices).empty());

        //  The prefix itself is not under itself: there is no node there.
        CHECK (model::deviceOf ("/desk", devices).empty());
        CHECK (model::deviceOf ("/nowhere", devices).empty());
    }

    SUBCASE ("aiming a cue at another device swaps the front of its address")
    {
        CHECK (model::retarget ("/desk/fader", devices, "WFS00001") == "/wfs/fader");
        CHECK (model::retarget ("/desk/aux/1/level", devices, "WFS00001") == "/wfs/1/level");

        //  Aiming it where it already points changes nothing, which is what
        //  lets the menu find the current device by matching on the address.
        CHECK (model::retarget ("/desk/fader", devices, "DESK0001") == "/desk/fader");
    }

    SUBCASE ("an address under no device gets the prefix put in front of it")
    {
        /*  So a cue somebody typed by hand is aimable without retyping, which
            is the case that makes the menu worth having at all. */
        CHECK (model::retarget ("/go", devices, "DESK0001") == "/desk/go");
    }

    SUBCASE ("and aiming it at nothing strips the prefix rather than keeping it")
    {
        /*  HONEST RATHER THAN HELPFUL. It leaves an address the engine refuses
            when the cue fires - which is exactly what "this cue is aimed at no
            device" means, and what validate says out loud afterwards. Silently
            keeping the old prefix would be a menu that lies about what it did. */
        CHECK (model::retarget ("/desk/fader", devices, {}) == "/fader");
        CHECK (model::retarget ("/fader", devices, {}) == "/fader");
    }

    SUBCASE ("a device that is not there changes nothing")
    {
        CHECK (model::retarget ("/desk/fader", devices, "GONE0001") == "/desk/fader");
    }

    SUBCASE ("the menu offers whole addresses, with none first")
    {
        const auto choices = model::targetChoices ("/desk/fader", devices);

        REQUIRE (choices.size() == 4);
        CHECK (choices[0].second == "(none)");
        CHECK (choices[0].first == "/fader");

        /*  THE KEY IS AN ADDRESS. That is what lets the inspector commit a
            choice with the `node.set` it already has, and what lets the menu
            find its own current value without a second field to compare. */
        CHECK (choices[1].first == "/desk/fader");
        CHECK (choices[1].second == "Lighting desk");

        auto found = false;

        for (const auto& choice : choices)
            if (choice.first == "/desk/fader" && choice.second == "Lighting desk")
                found = true;

        CHECK (found);
    }
}

TEST_CASE ("client: a MIDI cue's two numbers are named for the message they carry")
{
    /*  The author, looking at the panel: "There are two number fields in the
        MIDI cue." They are `number` and `data`, and what each one means
        depends entirely on the type above them. The row names stay - one row
        carries the payload whatever it is - and the PANEL says which is which.

        The table is `midi::build`'s own, which is what makes this test worth
        having: if the builder learns a type, this goes stale loudly. */
    Rig rig;

    const std::string cue = "M1D2N3P4";

    rig.apply (1, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                 osc::Value::string ("midi"), osc::Value::string ("Stinger"),
                 osc::Value::string (cue) });

    struct Wanted
    {
        const char* type;
        const char* number;     ///< what the panel calls it
        bool numberApplies;
        const char* data;
        bool dataApplies;
    };

    const Wanted table[] {
        { "noteOn",          "note",       true,  "velocity", true  },
        { "noteOff",         "note",       true,  "velocity", true  },
        { "aftertouch",      "note",       true,  "pressure", true  },
        { "controlChange",   "controller", true,  "value",    true  },
        { "programChange",   "program",    true,  "data2",    false },
        { "channelPressure", "data1",      false, "pressure", true  },
        { "pitchBend",       "data1",      false, "bend",     true  },
        { "sysex",           "data1",      false, "data2",    false },
    };

    auto tick = 2;

    for (const auto& wanted : table)
    {
        INFO ("type: " << wanted.type);

        rig.apply (tick++, "window", "node.set",
                   { osc::Value::string ("/godot/cue/" + cue + "/type"),
                     osc::Value::string (wanted.type) });

        const auto inspection = model::inspect (*rig.publish (tick++), cue);

        const model::Field* number = nullptr;
        const model::Field* data = nullptr;
        const model::Field* sysex = nullptr;
        const model::Field* channel = nullptr;

        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
            {
                if (field.name == "data1")   number = &field;
                if (field.name == "data2")   data = &field;
                if (field.name == "sysex")   sysex = &field;
                if (field.name == "channel") channel = &field;
            }

        REQUIRE (number != nullptr);
        REQUIRE (data != nullptr);
        REQUIRE (sysex != nullptr);
        REQUIRE (channel != nullptr);

        CHECK (number->label == std::string (wanted.number));
        CHECK (data->label == std::string (wanted.data));

        /*  GREYED AND NOT HIDDEN: an absence reads as "this program cannot do
            that", which is the wrong thing to say about a field that would
            work if the type above it were different. */
        CHECK (number->applies == wanted.numberApplies);
        CHECK (data->applies == wanted.dataApplies);

        //  And the two that only one type uses at all.
        CHECK (sysex->applies == (std::string (wanted.type) == "sysex"));
        CHECK (channel->applies == (std::string (wanted.type) != "sysex"));
    }
}

TEST_CASE ("client: a device with several roots is one entry in the target menu")
{
    /*  The author's own desk. A DiGiCo S21 reached directly speaks three
        vocabularies with nothing above them, so the panel has to treat all
        three as one box - one menu entry, one name - and has to agree with the
        engine about which box an address belongs to. It agrees by calling the
        engine's own function rather than by restating it. */
    std::vector<model::DeviceRow> devices;

    model::DeviceRow s21;
    s21.id = "S2100001";
    s21.name = "S21";
    s21.prefix = "/channel /console /digico";
    devices.push_back (s21);

    model::DeviceRow wfs;
    wfs.id = "WFS00001";
    wfs.name = "The WFS";
    wfs.prefix = "/wfs";
    devices.push_back (wfs);

    CHECK (devices.front().prefixes().size() == 3u);
    CHECK (devices.front().firstPrefix() == "/channel");

    SUBCASE ("every one of its vocabularies names the same device")
    {
        for (const auto* address : { "/channel/1/fader", "/console/ping",
                                     "/digico/snapshots/fire" })
        {
            INFO ("address: " << address);
            CHECK (model::deviceOf (address, devices) == "S2100001");
        }

        CHECK (model::deviceOf ("/wfs/source/1/gain", devices) == "WFS00001");
        CHECK (model::deviceOf ("/channels/1/fader", devices).empty());
    }

    SUBCASE ("and the menu offers it once, whichever root the cue is on")
    {
        for (const auto* address : { "/channel/1/fader", "/digico/snapshots/fire" })
        {
            INFO ("address: " << address);

            const auto choices = model::targetChoices (address, devices);

            //  "(none)" plus one per device, not one per root.
            REQUIRE (choices.size() == 3u);

            auto named = 0;

            for (const auto& choice : choices)
                if (choice.second == "S21")
                    ++named;

            CHECK (named == 1);

            /*  And the entry for the device the cue is already on carries the
                address unchanged, so the menu selects it. */
            const auto here = model::retarget (address, devices, "S2100001");
            CHECK (here == std::string (address));
        }
    }

    SUBCASE ("aiming it elsewhere strips whichever root it matched")
    {
        CHECK (model::retarget ("/digico/snapshots/fire", devices, "WFS00001")
                 == "/wfs/snapshots/fire");
        CHECK (model::retarget ("/console/ping", devices, "WFS00001") == "/wfs/ping");

        /*  AND BACK THE OTHER WAY IT LANDS ON THE FIRST ROOT, which is a
            starting point rather than a translation: a fader on a WFS and a
            fader on a DiGiCo are not one address with a different beginning,
            and the panel does not pretend they are. */
        CHECK (model::retarget ("/wfs/source/1/gain", devices, "S2100001")
                 == "/channel/source/1/gain");
    }

    SUBCASE ("and taking it off the device strips the root it was on")
    {
        CHECK (model::retarget ("/console/ping", devices, {}) == "/ping");
    }
}

TEST_CASE ("client: a network cue's target is a menu, and picking one rewrites its address")
{
    Rig rig;

    const auto devices = model::readDevices (*rig.publish (0));
    REQUIRE (devices.size() == 2);

    const std::string cue = "N4T9B2QE";

    rig.apply (1, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                 osc::Value::string ("osc"), osc::Value::string ("Desk go"),
                 osc::Value::string (cue) });

    rig.apply (2, "window", "node.set",
               { osc::Value::string ("/godot/cue/" + cue + "/address"),
                 osc::Value::string ("/wfs/source/1/gain") });

    const auto inspection = model::inspect (*rig.publish (3), cue);

    const model::Field* target = nullptr;
    const model::Field* address = nullptr;

    for (const auto& block : inspection.blocks)
        for (const auto& field : block.fields)
        {
            if (field.name == "device")  target = &field;
            if (field.name == "address") address = &field;
        }

    REQUIRE (target != nullptr);
    REQUIRE (address != nullptr);

    CHECK (target->control == model::Control::deviceRef);
    CHECK (target->label == "target");
    CHECK (target->writable);

    /*  IT WRITES THE ADDRESS ROW. There is no target attribute in the document
        and there must not be one: the address already says where the cue is
        going, and a second field naming the device would be a second truth to
        keep in step with the first. */
    CHECK (target->address == address->address);
    CHECK (target->address == "/godot/cue/" + cue + "/address");

    /*  And its current value is the address, so the menu selects the device
        the cue is already aimed at without anything else being consulted. */
    CHECK (target->value == "/wfs/source/1/gain");

    auto aimedHere = false;

    for (const auto& choice : target->choices)
        if (choice.first == target->value)
            aimedHere = true;

    CHECK (aimedHere);

    //  It is read before the address it is derived from, which is the order
    //  somebody fills a network cue in.
    for (const auto& block : inspection.blocks)
    {
        auto seenTarget = false;

        for (const auto& field : block.fields)
        {
            if (field.name == "device")  seenTarget = true;
            if (field.name == "address") CHECK (seenTarget);
        }
    }
}

TEST_CASE ("client: the target menu is not offered over a selection of cues")
{
    Rig rig;

    const std::string first = "N4T9B2QE", second = "N5T8B3QF";

    for (const auto& id : { first, second })
        rig.apply (1, "window", "cue.create",
                   { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                     osc::Value::string ("osc"), osc::Value::string ("Desk go"),
                     osc::Value::string (id) });

    const auto inspection = model::inspectMany (*rig.publish (2), { first, second });

    /*  EVERY OTHER ROW WRITES ONE VALUE TO N ADDRESSES. This one would write a
        rewrite of each cue's own address, and every cue has a different one -
        so a menu that quietly aimed six cues at one address would be the worst
        kind of helpful. Aiming several cues at a device is worth having and is
        a command that does not exist yet. */
    for (const auto& block : inspection.blocks)
        for (const auto& field : block.fields)
            CHECK (field.name != "device");

    //  The ordinary rows still are, so this is a rule about one line.
    auto sawAddress = false;

    for (const auto& block : inspection.blocks)
        for (const auto& field : block.fields)
            if (field.name == "address")
                sawAddress = true;

    CHECK (sawAddress);
}

TEST_CASE ("client: the direct-out row is a menu of the show's own outputs")
{
    Rig rig;

    const auto rows = model::readOutputs (*rig.publish (0));
    REQUIRE (rows.size() == 2);

    //  One direct out and one mix, so the menu has something to leave out.
    rig.apply (1, "window", "node.set",
               { osc::Value::string ("/godot/bus/" + rows[1].id + "/kind"),
                 osc::Value::string ("mix") });

    const std::string cue = "M3D7A5XZ";

    rig.apply (2, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                 osc::Value::string ("media"), osc::Value::string ("Thunder"),
                 osc::Value::string (cue) });

    const auto snapshot = rig.publish (3);
    const auto inspection = model::inspect (*snapshot, cue);

    const model::Field* directOut = nullptr;
    const model::Field* fold = nullptr;

    for (const auto& block : inspection.blocks)
        for (const auto& field : block.fields)
        {
            if (field.name == "directOut")    directOut = &field;
            if (field.name == "stereoToMono") fold = &field;
        }

    REQUIRE (directOut != nullptr);
    CHECK (directOut->control == model::Control::busRef);

    /*  "(none)" AND THE DIRECT OUTS, and the mix channel left out: a mix is
        reached through a send, at a level, which is the whole difference. */
    REQUIRE (directOut->choices.size() == 2);
    CHECK (directOut->choices[0].first.empty());
    CHECK (directOut->choices[0].second == "(none)");
    CHECK (directOut->choices[1].first == rows[0].id);

    /*  AND IT CARRIES THE MARK, in words rather than by colour (4.8). Nothing
        else in this show lands anywhere, so the one direct out is free. */
    CHECK (directOut->choices[1].second == "Main L/R · Stereo — free");

    /*  AND NO FOLD TO ASK FOR (2026-10-08): a stereo cue onto a mono output
        is folded by the routing itself, so the switch is not offered. */
    CHECK (fold == nullptr);
}

TEST_CASE ("client: the menu marks an output taken, undecided, or free - and never hides one")
{
    /*  The author, 2026-09-22: *"mark clearly the available direct outs and
        the ones taken... when uncertain, cue playing out until its end, then
        just don't mark it, the user will decide"* - and *"don't block
        assignation. In any case sum if there is an overlap."* So three states,
        and every output offered whatever its state. */
    Rig rig;

    const auto rows = model::readOutputs (*rig.publish (0));
    REQUIRE (rows.size() == 2);

    const auto out = rows[0].id;

    const auto make = [&rig, &out] (std::int64_t tick, int at, const char* id, const char* name)
    {
        rig.apply (tick, "window", "cue.create",
                   { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (at),
                     osc::Value::string ("media"), osc::Value::string (name),
                     osc::Value::string (id) });

        rig.apply (tick + 1, "window", "node.set",
                   { osc::Value::string (std::string ("/godot/cue/") + id + "/directOut"),
                     osc::Value::string (out) });
    };

    /*  THE BED FIRST AND THE VOICE AFTER IT, which is the order the question
        is about: a cue that has not been fired yet is on no output, however
        long it would go on for once it had. */
    make (1, 0, "BEDXXXX1", "The bed");
    make (3, 1, "VCEXXXX1", "Voice");

    const auto marked = [] (const tree::TreeSnapshot& snapshot, const std::string& cue,
                            const std::string& bus)
    {
        for (const auto& mark : model::readOutMarks (snapshot, cue))
            if (mark.busId == bus)
                return mark;

        return model::OutMark {};
    };

    SUBCASE ("a finite cue in a manual list decides nothing, because a person is in between")
    {
        /*  Both cues sit at the top of a manual list with nothing saying when
            either ends. The first may well have finished long before the
            second's GO, and it may equally still be sounding - so the honest
            answer is neither taken nor free. */
        const auto snapshot = rig.publish (5);
        const auto mark = marked (*snapshot, "VCEXXXX1", out);

        CHECK (mark.state == model::OutMark::State::undecided);
        CHECK (mark.byCue == "The bed");

        //  And the menu shows the output all the same, with no word after it.
        CHECK (model::markedLabel ("Main L/R", "Stereo", mark) == "Main L/R · Stereo");
    }

    SUBCASE ("a bed that loops for ever is provably still on it")
    {
        /*  `Walk::unbounded`: a cue that ends on its own is over by the time a
            later manual step is reached, and one that does not is still going.
            A range looping for ever is the second. */
        rig.apply (5, "window", "range.create",
                   { osc::Value::string ("BEDXXXX1"), osc::Value::float64 (0.0),
                     osc::Value::float64 (4.0), osc::Value::string ("RNGXXXX1") });

        rig.apply (6, "window", "node.set",
                   { osc::Value::string ("/godot/range/RNGXXXX1/loops"),
                     osc::Value::string ("0") });

        const auto snapshot = rig.publish (7);
        const auto mark = marked (*snapshot, "VCEXXXX1", out);

        INFO ("busy: " << model::text (*snapshot, "/godot/cue/VCEXXXX1/outsBusy")
                << " / maybe: " << model::text (*snapshot, "/godot/cue/VCEXXXX1/outsMaybe"));

        CHECK (mark.state == model::OutMark::State::taken);
        CHECK (mark.byCue == "The bed");

        CHECK (model::markedLabel ("Main L/R", "Stereo", mark)
                 == "Main L/R · Stereo — taken by \"The bed\"");

        SUBCASE ("and a cue landing nowhere is in nobody's way")
        {
            rig.apply (8, "window", "node.set",
                       { osc::Value::string ("/godot/cue/BEDXXXX1/directOut"),
                         osc::Value::string ("") });

            const auto after = rig.publish (9);

            CHECK (marked (*after, "VCEXXXX1", out).state == model::OutMark::State::free);
        }
    }

    SUBCASE ("a move that creates the overlap says so, and one that changes nothing stays quiet")
    {
        rig.apply (5, "window", "range.create",
                   { osc::Value::string ("BEDXXXX1"), osc::Value::float64 (0.0),
                     osc::Value::float64 (4.0), osc::Value::string ("RNGXXXX1") });

        rig.apply (6, "window", "node.set",
                   { osc::Value::string ("/godot/range/RNGXXXX1/loops"),
                     osc::Value::string ("0") });

        const auto snapshot = rig.publish (7);

        const auto free = std::vector<model::OutMark> { { out, {}, model::OutMark::State::free } };
        const auto now = model::readOutMarks (*snapshot, "VCEXXXX1");

        const auto said = model::newClash (free, now, out, "Main L/R", "Voice");

        REQUIRE (said.has_value());
        CHECK (said->find ("Voice") != std::string::npos);
        CHECK (said->find ("The bed") != std::string::npos);
        CHECK (said->find ("Main L/R") != std::string::npos);

        /*  AND IT NEVER SAYS THE SAME THING TWICE. An overlap that was already
            there before the move is not news, and a notice that fires for a
            state somebody has already looked at is one they learn to ignore. */
        CHECK_FALSE (model::newClash (now, now, out, "Main L/R", "Voice").has_value());
    }
}

TEST_CASE ("client: the output list reads up the interface, and says which regime the patch is in")
{
    /*  `minimal` declares Main L/R at 0 and Foldback at 2, both stereo and
        both written by hand - so it is packed, and a fresh show following its
        list. */
    Rig rig;
    const auto snapshot = rig.publish (0);

    auto rows = model::readOutputs (*snapshot);
    REQUIRE (rows.size() == 2);
    CHECK (rows[0].name == "Main L/R");
    CHECK (rows[1].name == "Foldback");
    CHECK (rows[0].firstChannel == 0);
    CHECK (rows[1].firstChannel == 2);

    /*  A bus whose `kind` nobody has written is a direct out, which is that
        row's own default and what every show written before the word existed
        means. */
    CHECK (rows[0].kind == "direct");
    CHECK (rows[0].kindWord() == "Direct out");
    CHECK (rows[0].widthWord() == "Stereo");

    //  Counted from one, because an interface and a patch panel are.
    CHECK (rows[0].channelWord() == "1-2");
    CHECK (rows[1].channelWord() == "3-4");
    CHECK (model::outputChannelCount (rows) == 4);

    /*  AND THE ROWS OF THE PATCH MATRIX ARE NAMED AFTER THEM. A matrix whose
        rows read "Output 3" cannot be patched without counting. */
    const auto labels = model::channelLabels (rows, 0);
    REQUIRE (labels.size() == 4);
    CHECK (labels[0] == "Main L/R \xc2\xb7 L");
    CHECK (labels[1] == "Main L/R \xc2\xb7 R");
    CHECK (labels[2] == "Foldback \xc2\xb7 L");

    //  A channel no output claims still says what it is.
    CHECK (model::channelLabels (rows, 6).back() == "Output 6");

    /*  NOTHING HAS PLAYED AND NOBODY HAS PATCHED, so the interface follows the
        list - and the sentence says so, because the two regimes look identical
        and behave completely differently. */
    CHECK_FALSE (model::patchHasSettled (*snapshot));
    CHECK (model::outputRegime (false).find ("follows this list") != std::string::npos);
    CHECK (model::outputRegime (true).find ("keeps the channels") != std::string::npos);
}

TEST_CASE ("client: the matrix reads as a line for each of its outputs, each with its own trim")
{
    /*  NAMESPACE DRAFT 156: the matrix is one output in the show and so many
        lines in the list - "Matrix 1", "Matrix 2" - after every other output,
        a trim each and no DCA; the patch names its rows the same way. */
    Rig rig;

    rig.apply (0, "test", "bus.create",
               { osc::Value::string ("matrix"), osc::Value::int32 (3), osc::Value::int32 (-1) });

    auto rows = model::readOutputs (*rig.publish (1));
    REQUIRE (rows.size() == 3);
    CHECK (rows[2].kind == "matrix");
    CHECK (rows[2].kindWord() == "Matrix");
    CHECK (rows[2].widthWord() == "3 outputs");
    CHECK (rows[2].channelWord() == "5-7");
    CHECK (model::matrixOutputCount (rows) == 3);

    const auto matrix = model::matrixIdOf (rows);
    REQUIRE (! matrix.empty());

    rig.apply (1, "test", "node.set",
               { osc::Value::string ("/godot/bus/" + matrix + "/trims"), osc::Value::string ("-3 0 1.5") });

    rows = model::readOutputs (*rig.publish (2));
    REQUIRE (rows.size() == 3);
    REQUIRE (rows[2].trims.size() == 3);

    const auto lines = model::withMatrixOutputs (rows);
    REQUIRE (lines.size() == 5);
    CHECK (lines[1].matrixOutput == -1);
    CHECK (lines[2].name == "Matrix 1");
    CHECK (lines[2].matrixOutput == 0);
    CHECK (lines[2].id == matrix);
    CHECK (lines[2].channelWord() == "5");
    CHECK (lines[2].widthWord().empty());
    CHECK (lines[2].trimWord() == "-3 dB");
    CHECK (lines[4].name == "Matrix 3");
    CHECK (lines[4].trimWord() == "+1.5 dB");
    CHECK (model::matrixOutputCount (lines) == 3);
    CHECK (model::outputChannelCount (lines) == 7);

    //  One output's trim typed: its place in the list, the others as they read.
    CHECK (model::trimsWith (rows[2].trims, 1, "-6") == "-3 -6 1.5");
    CHECK (model::trimsWith (rows[2].trims, 2, "0") == "-3");
    CHECK (model::trimsWith ({}, 2, "-1.5") == "0 0 -1.5");
    CHECK (model::trimsWith ({}, 0, "0").empty());

    /*  A word that is no number stays for the engine to refuse (proofread
        2026-12-02): it was read as nought and dropped, with the noughts before
        it, so a slip on the last output cleared its trim. */
    CHECK (model::trimsWith ({ -3.0, 0.0, -6.0 }, 2, "-") == "-3 0 -");
    CHECK (model::trimsWith ({ 0.0, -6.0 }, 1, "3-5") == "0 3-5");
    CHECK (model::trimsWith ({ 0.0, -6.0 }, 1, "1.000.5") == "0 1.000.5");

    //  A small trim typed is a trim, and one nobody touched keeps its hundredths.
    CHECK (model::trimsWith ({}, 0, "0.04") == "0.04");
    CHECK (model::trimsWith ({ -3.25 }, 1, "-6") == "-3.25 -6");
    CHECK (model::trimsWith ({ -3.25, 0.0, 0.0 }, 2, "0.0") == "-3.25");

    //  And the patch's rows are its numbers.
    const auto labels = model::channelLabels (rows, 0);
    REQUIRE (labels.size() == 7);
    CHECK (labels[4] == "Matrix 1");
    CHECK (labels[6] == "Matrix 3");
}

TEST_CASE ("client: a patch that is written, or a layout with a hole, has already settled")
{
    Rig rig;

    /*  A written patch is the same fact as the flag, arrived at without it -
        which matters for a show saved before the flag existed. */
    rig.apply (0, "test", "node.set",
               { osc::Value::string ("/godot/audio/outputPatch"), osc::Value::string ("0 1 2 3") });
    CHECK (model::patchHasSettled (*rig.publish (1)));

    /*  And a layout written by hand with a hole in it is a rig: the channels
        are wired, not derived, so telling the designer the patch will follow
        their edits would be a promise the engine does not keep. */
    Rig unpacked ("slots");
    CHECK (model::patchHasSettled (*unpacked.publish (0)));
}

TEST_CASE ("client: a waveform's height is the finer level's, where the analysis has one")
{
    /*  The author, 2026-09-25: "Can the waveform be more precise in level,
        not colour when zooming in." The colour stays the frame's; the height
        is the peak track's - 64 samples a pair and sixteen bits. */
    audio::TimbrePyramid pyramid;
    pyramid.sampleRate = 48000;
    pyramid.samples = 1024 * 4;

    //  Four frames, each loud by its byte: 0.5 all the way.
    std::vector<audio::timbre::Frame> frames (4);

    for (auto& frame : frames)
    {
        frame.peak = 128;
        frame.hue = 40;
        frame.saturation = 200;
        frame.lightness = 128;
    }

    pyramid.levels.push_back (frames);

    //  And the level under them: sixty-four pairs, each its own height, never 0.5.
    std::vector<audio::PeakPair> pairs (64);

    for (std::size_t at = 0; at < pairs.size(); ++at)
    {
        const auto height = static_cast<std::int16_t> (1000 + 100 * static_cast<int> (at));
        pairs[at] = { static_cast<std::int16_t> (-height / 2), height };
    }

    const auto track = audio::peaks::trackOf (pairs, 48000u, 1024u * 4u);

    //  ZOOMED INTO ONE FRAME: sixteen columns over its sixteen pairs, sixteen heights.
    const auto seconds = 1024.0 / 48000.0;
    const auto close = model::waveform (pyramid, &track, 16, seconds, 2.0 * seconds);
    REQUIRE (close.size() == 16u);

    for (std::size_t at = 0; at < close.size(); ++at)
    {
        const auto& pair = pairs[16 + at];
        CHECK (close[at].high == doctest::Approx (audio::peaks::toUnit (pair.high)));
        CHECK (close[at].low == doctest::Approx (audio::peaks::toUnit (pair.low)));
        CHECK (close[at].peak == doctest::Approx (audio::peaks::toUnit (pair.high)));
        CHECK (close[at].hue == doctest::Approx (audio::timbre::hueOf (frames[1])));   // the frame's colour
    }

    CHECK (close[0].high < close[15].high);

    //  Without the level, the frame's byte, mirrored: the old picture, unchanged.
    const auto coarse = model::waveform (pyramid, nullptr, 16, seconds, 2.0 * seconds);
    REQUIRE (coarse.size() == 16u);
    CHECK (coarse[0].peak == doctest::Approx (audio::timbre::peakOf (frames[1])));
    CHECK (coarse[0].low == doctest::Approx (-coarse[0].peak));

    //  The whole file with its level: one column per pixel, each the loudest pair of its span.
    const auto whole = model::waveform (pyramid, &track, 4);
    REQUIRE (whole.size() == 4u);
    CHECK (whole[3].high == doctest::Approx (audio::peaks::toUnit (pairs[63].high)));
}

TEST_CASE ("client: a waveform is the engine's analysis bucketed, and never a second analysis")
{
    /*  §3.30's pyramid is what a file SOUNDS like, computed once on the
        analyser thread and halved level by level so a bar of any width can
        read one of them and stop. This file's whole job is picking that level
        and bucketing it; a window that decided for itself what a file looks
        like would be a second answer to a question already answered, and the
        two would drift the first time the ramp moved. */
    audio::TimbrePyramid pyramid;
    pyramid.sampleRate = 48000;
    pyramid.samples = 48000 * 4;

    //  Four levels: 512, 256, 128, 64 frames, as `pyramidOf` builds them.
    for (const auto count : { 512, 256, 128, 64 })
    {
        std::vector<audio::timbre::Frame> level;

        for (auto at = 0; at < count; ++at)
        {
            audio::timbre::Frame frame;
            frame.peak = static_cast<std::uint8_t> (at % 256);
            frame.hue = static_cast<std::uint8_t> ((at * 7) % 256);
            frame.saturation = 200;
            frame.lightness = 128;
            level.push_back (frame);
        }

        pyramid.levels.push_back (std::move (level));
    }

    /*  THE COARSEST LEVEL THAT STILL HAS A FRAME PER COLUMN. A bar that
        silently read level 0 of a three-hour show would still LOOK right and
        would walk a million frames per repaint, which is why this is asserted
        rather than left to the bucketing. */
    CHECK (model::levelFor (pyramid, 64) == 3u);     // exactly the coarsest
    CHECK (model::levelFor (pyramid, 100) == 2u);    // 128 frames is the first that fits
    CHECK (model::levelFor (pyramid, 256) == 1u);   // exactly a frame per column
    CHECK (model::levelFor (pyramid, 512) == 0u);
    CHECK (model::levelFor (pyramid, 5000) == 0u);   // wider than the file: the finest there is

    //  One column per pixel, whatever the level underneath it turns out to be.
    CHECK (model::waveform (pyramid, 200).size() == 200u);
    CHECK (model::waveform (pyramid, 1).size() == 1u);

    /*  NOTHING TO DRAW IS AN EMPTY BAR AND NEVER A FLAT ONE: a file being
        analysed is not a file with no sound in it, and a window that invented
        a line for one would be saying something false about a cue somebody is
        about to fire. */
    CHECK (model::waveform (pyramid, 0).empty());
    CHECK (model::waveform (audio::TimbrePyramid {}, 200).empty());

    //  The loudest frame of a span wins, so a transient survives to the screen.
    const auto wide = model::waveform (pyramid, 2);
    REQUIRE (wide.size() == 2u);
    CHECK (wide[0].peak > 0.0);

    for (const auto& column : model::waveform (pyramid, 128))
    {
        CHECK (column.hue >= 0.0);
        CHECK (column.hue < 360.0);
        CHECK (column.saturation >= 0.0);
        CHECK (column.saturation <= 1.0);
        CHECK (column.peak >= 0.0);
        CHECK (column.peak <= 1.0);
    }
}


TEST_CASE ("client: a running strip shows the stretch the cue plays, and a loop sends the head back")
{
    /*  The author, 2026-09-21: *"in the running cues, the part of the waveform
        between the first in point and last out point should be displayed. And
        for slices looping have cursor go back to the beginning of each slice
        as they play loops."*

        THE SECOND HALF IS THE ENGINE'S ALREADY. `run/@position` is a FILE
        position with the range wrap in it (`Runner::updatePositions`: the
        elapsed count is taken modulo the pass and added to the range's
        in-point), so a looping slice IS back at its in-point on every pass.
        What was missing was the picture: measured against the whole file the
        jump is a twitch, and measured against the stretch that plays it is the
        head returning to the start of the slice. */
    CHECK (model::playhead (0.0, 4.0, 12.0) == doctest::Approx (0.0));
    CHECK (model::playhead (8.0, 4.0, 12.0) == doctest::Approx (0.5));
    CHECK (model::playhead (12.0, 4.0, 12.0) == doctest::Approx (1.0));

    //  Outside the window is the nearest end, never a bar off the edge of the world.
    CHECK (model::playhead (1.0, 4.0, 12.0) == doctest::Approx (0.0));
    CHECK (model::playhead (99.0, 4.0, 12.0) == doctest::Approx (1.0));

    //  An empty or backwards window is nought, as an unknown length is.
    CHECK (model::playhead (5.0, 4.0, 4.0) == doctest::Approx (0.0));
    CHECK (model::playhead (5.0, 12.0, 4.0) == doctest::Approx (0.0));

    /*  AND WHAT A LOOP LOOKS LIKE ON IT. Three slices over a thirty-second
        file, the second of them repeating: the head walks 12 to 18 and is back
        at 12 on the next pass, which over the played stretch is a jump from
        three quarters of the way along back to half way - a movement somebody
        can see, and the reason the slice boundaries are drawn. */
    const auto from = 0.0, to = 24.0;

    CHECK (model::playhead (17.9, from, to) > model::playhead (12.0, from, to));
    CHECK (model::playhead (12.0, from, to) == doctest::Approx (0.5));
}

TEST_CASE ("client: every range in the show is gathered in one pass, owned by its cue")
{
    /*  ONE WALK FOR ALL OF THEM. The running pane wants the ranges of every
        row it is drawing, twenty-five times a second; asking per row would be
        the per-row habit the boundary check exists to stop. */
    Rig rig ("ambience");
    const auto snapshot = rig.publish (0);

    const auto all = model::rangesByCue (*snapshot);

    REQUIRE_FALSE (all.empty());

    //  The fixture's bed: three regions, the first of them looping for ever.
    const auto found = std::find_if (all.begin(), all.end(),
                                     [] (const auto& pair) { return pair.second.size() == 3; });

    REQUIRE (found != all.end());

    const auto& rows = found->second;

    CHECK (rows[0].name == "The bed");
    CHECK (rows[0].loops == 0);                       // nought is for ever
    CHECK (rows[0].in == doctest::Approx (0.0));
    CHECK (rows[1].in == doctest::Approx (12.0));
    CHECK (rows[2].out == doctest::Approx (24.0));

    //  And it is in playlist order, which `index` is what says.
    CHECK (rows[0].index <= rows[1].index);
    CHECK (rows[1].index <= rows[2].index);

    //  One cue picked out of it is what `readRanges` answers.
    const auto one = model::readRanges (*snapshot, found->first);
    REQUIRE (one.size() == 3);
    CHECK (one[0].id == rows[0].id);

    //  A cue with no ranges has none, rather than somebody else's.
    CHECK (model::readRanges (*snapshot, "NOSUCHID").empty());
}

TEST_CASE ("client: a cue's markers are read in time order, owned by their cue, and a new one is numbered past the highest")
{
    /*  Namespace draft §81 (AUA): a marker is the show's, published flat at
        /godot/marker/<id> as a range is; the waveform draws them by time. */
    Rig rig ("ambience");
    const auto ranged = model::rangesByCue (*rig.publish (0));
    const auto bed = std::find_if (ranged.begin(), ranged.end(), [] (const auto& pair) { return pair.second.size() == 3; });
    REQUIRE (bed != ranged.end());
    const auto cueId = bed->first;

    REQUIRE (rig.document.createMarker (cueId, 9.5, "Marker 4", {}).ok);
    REQUIRE (rig.document.createMarker (cueId, 2.25, "The slam", {}).ok);
    rig.parameters.markStale();

    const auto markers = model::readMarkers (*rig.publish (1), cueId);
    REQUIRE (markers.size() == 2u);
    CHECK (markers[0].name == "The slam");
    CHECK (markers[0].at == doctest::Approx (2.25));
    CHECK (markers[1].at == doctest::Approx (9.5));
    CHECK (model::readMarkers (*rig.publish (2), "NOSUCHID").empty());

    //  Past the highest "Marker N", whatever else is called what.
    CHECK (model::nextMarkerName (markers) == "Marker 5");
    CHECK (model::nextMarkerName ({}) == "Marker 1");
    CHECK (model::nextMarkerName ({ { "M1", "Marker", 1.0 }, { "M2", "Marker x2", 2.0 } }) == "Marker 1");
}

TEST_CASE ("client: a double click selects between two marks, and Shift takes in the next interval")
{
    /*  The author, 2026-10-18 (namespace draft §81, AUB): "Double clicking
        between markers (scene or additional manual markers, start, end, slice)
        then select the range. Once a range is selected, shift clicking on
        intervals adds to the selection in a continuous range". */
    const std::vector<model::MarkerRow> markers { { "M1", "Marker 1", 7.0 } };
    const std::vector<model::RangeRow> ranges { { "R1", "", 2.0, 10.0, 1, false, 0 }, { "R2", "", 10.0, 20.0, 1, false, 1 } };
    const std::vector<double> cuts { 15.0 };

    const auto marks = model::marksOf (markers, ranges, {}, cuts, 0.0, 30.0);
    CHECK (marks == std::vector<double> { 0.0, 2.0, 7.0, 10.0, 15.0, 20.0, 30.0 });

    const auto first = model::intervalAround (marks, 8.0);
    REQUIRE (first.has_value());
    CHECK (first->first == doctest::Approx (7.0));
    CHECK (first->second == doctest::Approx (10.0));

    //  On a mark is the interval that begins there; outside the marks, nothing.
    CHECK (model::intervalAround (marks, 10.0)->first == doctest::Approx (10.0));
    CHECK_FALSE (model::intervalAround (marks, 31.0).has_value());
    CHECK_FALSE (model::intervalAround ({ 3.0 }, 4.0).has_value());

    //  Shift on an interval two further on: everything between taken in.
    const auto later = model::intervalAround (marks, 17.0);
    REQUIRE (later.has_value());
    const auto grown = model::spanOver (*first, *later);
    CHECK (grown.first == doctest::Approx (7.0));
    CHECK (grown.second == doctest::Approx (20.0));

    //  A cue with no ranges starts at its offset, a mark; an edit's cuts are marks; one instant is one mark.
    std::vector<model::SectionRow> sections (2);
    sections[0].in = 0.0;
    sections[0].out = 4.0;
    sections[1].in = 10.0;
    sections[1].out = 16.0;
    sections[1].gap = 1.0;
    CHECK (model::marksOf ({}, {}, sections, {}, 3.0, 11.0) == std::vector<double> { 0.0, 3.0, 4.0, 5.0, 11.0 });
    CHECK (model::marksOf ({ { "M", "", 5.0004 } }, {}, {}, {}, 0.0, 10.0) == std::vector<double> { 0.0, 5.0004, 10.0 });
}

TEST_CASE ("client: Set to start and Set to end say why before the engine would refuse")
{
    //  No ranges: a start anywhere; an end after where the cue starts.
    CHECK (model::spanRefusal ({}, 4.0, 6.0, std::nullopt).empty());
    CHECK (model::spanRefusal ({}, 4.0, std::nullopt, 9.0).empty());
    CHECK_FALSE (model::spanRefusal ({}, 4.0, std::nullopt, 3.0).empty());

    //  Ranges: something must be left; both ends between them make the one range.
    const std::vector<model::RangeRow> ranges { { "R1", "", 0.0, 10.0, 1, false, 0 }, { "R2", "", 20.0, 30.0, 1, false, 1 } };
    CHECK (model::spanRefusal (ranges, 0.0, 25.0, std::nullopt).empty());
    CHECK_FALSE (model::spanRefusal (ranges, 0.0, 31.0, std::nullopt).empty());
    CHECK_FALSE (model::spanRefusal (ranges, 0.0, std::nullopt, 0.0).empty());
    CHECK (model::spanRefusal (ranges, 0.0, 12.0, 18.0).empty());
    CHECK_FALSE (model::spanRefusal (ranges, 0.0, 12.0, 12.0).empty());

    //  How many ranges a cue would hold after Make new slices, as the engine makes them.
    CHECK (model::rangesAfterSlicing ({}, 10.0, 18.0, 4) == 6);
    CHECK (model::rangesAfterSlicing ({ { "R1", "", 0.0, 10.0, 1, false, 0 }, { "R2", "", 10.0, 20.0, 1, false, 1 },
                                        { "R3", "", 20.0, 30.0, 1, false, 2 } }, 5.0, 25.0, 2) == 4);

    //  The table's + on a cue with no ranges begins at its offset (ATZ).
    const auto first = model::addAt ({}, 12.0, 30.0, 0.05, 4.5);
    CHECK (first.kind == model::RangeAdd::Kind::create);
    CHECK (first.in == doctest::Approx (4.5));
}

TEST_CASE ("client: a media cue's time is its file's at its own speed - in the list's column and on a timeline")
{
    /*  Namespace draft §22.5, decision EE: `duration` stays the file's own
        length, and what counts time as heard divides it by the cue's speed -
        for ever at nought, which no bar can end. */
    Rig rig ("phase4");
    const std::map<std::string, double> lengths { { "segments.wav", 30.0 }, { "ramp.wav", 4.0 } };
    rig.parameters.setMediaDurations (&lengths);

    const auto columnAt = [&rig] (std::int64_t tick)
    {
        rig.parameters.markStale();
        model::ShowModel show;
        REQUIRE (show.refresh (*rig.publish (tick), "P4ACT001"));

        const auto at = show.indexOf ("P4MED003");
        REQUIRE (at >= 0);
        return show.rows()[static_cast<std::size_t> (at)].duration;
    };

    const auto besideAt = [&rig] (std::int64_t tick)
    {
        rig.parameters.markStale();
        const auto reading = model::readTimeline (*rig.publish (tick), "P4GRP002");
        REQUIRE (reading.bars.size() == 2u);
        return reading.bars[1];
    };

    CHECK (columnAt (1) == "30.0");
    CHECK (besideAt (1).lengthKnown);
    CHECK (besideAt (1).length == doctest::Approx (30.0));

    REQUIRE (rig.document.setAttribute ("/godot/cue/P4MED003/rate", "2").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/P4MED002/rate", "2").ok);
    CHECK (columnAt (2) == "15.0");
    CHECK (besideAt (2).length == doctest::Approx (15.0));

    //  The file's own length is the file's, whatever the speed.
    CHECK (model::text (*rig.publish (2), "/godot/cue/P4MED003/duration") == "30");

    REQUIRE (rig.document.setAttribute ("/godot/cue/P4MED003/rate", "0").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/P4MED002/rate", "0").ok);
    CHECK (columnAt (3) == "\xe2\x88\x9e");
    CHECK_FALSE (besideAt (3).lengthKnown);
}

TEST_CASE ("client: a playhead needs a length, and a countdown empties")
{
    CHECK (model::playhead (0.0, 10.0) == 0.0);
    CHECK (model::playhead (5.0, 10.0) == 0.5);
    CHECK (model::playhead (20.0, 10.0) == 1.0);     // never past the end
    CHECK (model::playhead (-1.0, 10.0) == 0.0);

    /*  A LENGTH OF NOUGHT IS A CUE IMPORTED IN THIS SESSION - the duration map
        is frozen at load - so the head stays at the left rather than sliding
        across a bar nobody has measured. */
    CHECK (model::playhead (5.0, 0.0) == 0.0);

    /*  AND A COUNTDOWN IS WHAT IS LEFT, not what is done: full is a wait that
        has not started, empty is a cue about to go (author, 2026-09-18). */
    CHECK (model::countdown (2.0, 2.0) == 1.0);
    CHECK (model::countdown (1.0, 2.0) == 0.5);
    CHECK (model::countdown (0.0, 2.0) == 0.0);

    //  An unmeasurable wait reads as waiting rather than as finished.
    CHECK (model::countdown (0.0, 0.0) == 1.0);
}

//==============================================================================
//==============================================================================
TEST_CASE ("client: a scrub is 1:1 in the strip, finer above it, and keeps going at an edge")
{
    /*  The author's design (2026-09-18): 1:1 inside the strip, finer the
        further the pointer goes above or below it, and a pointer pushed
        against the window edge keeps the head sliding. A ninety-minute track
        four hundred pixels wide: 13.5 seconds a pixel. */
    model::Scrub scrub;
    scrub.begin ({ 600.0, 5400.0, 13.5, 40.0, 100.0 });
    REQUIRE (scrub.active());

    //  Ten pixels right inside the strip is ten pixels of the bar.
    CHECK (scrub.moveTo (110.0, 0.0) == doctest::Approx (735.0));
    CHECK (scrub.rate() == doctest::Approx (1.0));

    //  Forty pixels above the strip halves the gearing; eighty quarters it.
    CHECK (scrub.moveTo (120.0, 40.0) == doctest::Approx (735.0 + 67.5));
    CHECK (scrub.rate() == doctest::Approx (0.5));
    CHECK (scrub.moveTo (130.0, 80.0) == doctest::Approx (735.0 + 67.5 + 33.75));
    CHECK (model::rateText (scrub.rate()) == "1/4");

    //  Coming back down is coarse again, and nothing jumped on the way.
    CHECK (scrub.moveTo (120.0, 0.0) == doctest::Approx (735.0 + 67.5 + 33.75 - 135.0));

    //  The floor: a hand at the top of a tall window still moves the head.
    CHECK (model::Scrub::rateFor (10000.0, 40.0) == doctest::Approx (1.0 / 256.0));
    CHECK (model::rateText (1.0 / 256.0) == "1/256");
    CHECK (model::rateText (1.0).empty());

    //  Pushed against the right edge for a second at 1/4: ninety pixels' worth.
    const auto before = scrub.target();
    CHECK (scrub.push (1, 1.0, 80.0) == doctest::Approx (before + 90.0 * 13.5 * 0.25));

    //  Never past the end, never before the start.
    scrub.moveTo (100000.0, 0.0);
    CHECK (scrub.target() == doctest::Approx (5400.0));
    scrub.moveTo (-100000.0, 0.0);
    CHECK (scrub.target() == doctest::Approx (0.0));

    //  A group has no file to run out of.
    model::Scrub open;
    open.begin ({ 10.0, 0.0, 0.1, 26.0, 0.0 });
    CHECK (open.moveTo (100000.0, 0.0) > 5400.0);
}

TEST_CASE ("client: a scrub sends one record per position it settles on, and one on release")
{
    model::Scrub scrub;
    scrub.begin ({ 0.0, 100.0, 1.0, 40.0, 0.0 });

    //  Nothing moved: nothing to send.
    CHECK_FALSE (scrub.due (0.0));

    scrub.moveTo (10.0, 0.0);
    CHECK (scrub.due (0.0));                 // the first move sends at once
    CHECK_FALSE (scrub.due (50.0));          // the same position is not sent twice

    scrub.moveTo (20.0, 0.0);
    CHECK_FALSE (scrub.due (100.0));         // moved, but the interval has not passed
    CHECK (scrub.due (250.0));

    //  Letting go sends what is unsent, and only that.
    CHECK_FALSE (scrub.settle());
    scrub.moveTo (30.0, 0.0);
    CHECK (scrub.settle());

    scrub.end();
    CHECK_FALSE (scrub.active());
    CHECK_FALSE (scrub.due (10000.0));

    //  The clock beside the head.
    CHECK (model::clockText (0.0) == "0:00.0");
    CHECK (model::clockText (75.25) == "1:15.2");
    CHECK (model::clockText (3725.0) == "1:02:05.0");
}

//==============================================================================
TEST_CASE ("client: a run says whether it can be scrubbed as the engine says, never from its cue's mode")
{
    Rig rig;

    /*  K9 (2026-10-02, namespace draft §23.18). The row worked it out from the
        cue's mode and offered a scrub on every timeline - one that loops, before
        its first round, or in its header, where the engine moves nothing - so
        the head the hand dragged went back. It reads the engine's own
        `run/seekable` now: a timeline the engine says yes to, a timeline in its
        header it says no to, and a manual sequence, which it never says yes to. */
    const auto listId = rig.document.createList ("Sound").id;
    const auto timeline = rig.document.createCue (listId, 0, "group", "Scene").id;
    const auto looping = rig.document.createCue (listId, 1, "group", "Rain").id;
    const auto manual = rig.document.createCue (listId, 2, "group", "Act").id;

    for (const auto& id : { timeline, looping })
        rig.document.setAttribute ("/godot/cue/" + id + "/mode", "timeline");

    rig.document.setAttribute ("/godot/cue/" + looping + "/loops", "0");

    rig.runs.create ("RUNTIME1", timeline, "group");
    rig.runs.create ("RUNL00P1", looping, "group");
    rig.runs.create ("RUNMANU1", manual, "group");

    //  What the Runner's hook mirrors every tick; here, the engine's answer set by hand.
    rig.runs.find ("RUNTIME1")->seekable = true;

    const auto rows = model::readRuns (*rig.publish (1));

    auto seen = 0;

    for (const auto& row : rows)
    {
        if (row.id == "RUNTIME1") { ++seen; CHECK (row.seekable); }
        if (row.id == "RUNL00P1") { ++seen; CHECK_FALSE (row.seekable); }
        if (row.id == "RUNMANU1") { ++seen; CHECK_FALSE (row.seekable); }
    }

    CHECK (seen == 3);
}

//==============================================================================
/*  SCRUBBING A SCENE WITH LOOPS (2026-10-05, namespace draft §30.6, S8; item 10
    of the bug round). The model's half: a scene's scrub held to its round and
    sent once on release (the author's RB), a sound's held to the stretch its
    ranges play, the strip's span and its counts, and why a scene will not
    scrub - read off the tree. */
TEST_CASE ("client: a scene's scrub is held to its round and sent once, when the hand lets go")
{
    /*  A scene in a round from 20 s to 30 s of its own clock, taken at 23 s,
        a tenth of a second a pixel. Before S8 it had no floor, no end - a
        scene "has no file to run out of" - and sent a seek every fifth of a
        second the hand moved. */
    model::Scrub::Setup setup;
    setup.position = 23.0;
    setup.from = 20.0;
    setup.to = 30.0;
    setup.secondsPerPixel = 0.1;
    setup.unit = 20.0;
    setup.x = 100.0;
    setup.onRelease = true;

    model::Scrub scene;
    scene.begin (setup);
    REQUIRE (scene.sendsOnRelease());

    //  The ghost follows the hand, and nothing is due however long it moves.
    CHECK (scene.moveTo (130.0, 0.0) == doctest::Approx (26.0));
    CHECK_FALSE (scene.due (0.0));
    CHECK_FALSE (scene.due (100000.0));

    //  Held to the round at both ends.
    CHECK (scene.moveTo (1000.0, 0.0) == doctest::Approx (30.0));
    CHECK (scene.push (1, 1.0, 0.0) == doctest::Approx (30.0));
    CHECK (scene.moveTo (-1000.0, 0.0) == doctest::Approx (20.0));
    CHECK_FALSE (scene.due (200000.0));

    //  Let go: sent once.
    CHECK (scene.moveTo (-950.0, 0.0) == doctest::Approx (25.0));
    CHECK (scene.settle());
    CHECK_FALSE (scene.settle());

    //  A head a tick past the round's end, as the round turns, is taken at its end - and a grab is not a seek.
    setup.position = 30.04;
    model::Scrub turning;
    turning.begin (setup);
    CHECK (turning.target() == doctest::Approx (30.0));
    CHECK_FALSE (turning.settle());

    //  A sound keeps scrubbing live, held to the stretch its ranges play: 10 s to 20 s of a 95 s file.
    model::Scrub sound;
    sound.begin ({ 15.0, 20.0, 0.05, 40.0, 0.0, 10.0, false });
    CHECK_FALSE (sound.sendsOnRelease());
    CHECK (sound.moveTo (-1000.0, 0.0) == doctest::Approx (10.0));
    CHECK (sound.due (0.0));
    CHECK (sound.moveTo (100000.0, 0.0) == doctest::Approx (20.0));
}

TEST_CASE ("client: a strip spans what the engine honours, and says its range's pass and its scene's round")
{
    //  A sound: the stretch its ranges play, else the whole file the pane measured.
    model::RunRow sound;
    sound.kind = "media";
    sound.playFrom = 10.0;
    sound.playTo = 20.0;

    auto span = model::stripSpan (sound, 95.0);
    CHECK (span.known());
    CHECK (span.from == doctest::Approx (10.0));
    CHECK (span.to == doctest::Approx (20.0));

    sound.playFrom = 0.0;
    sound.playTo = 0.0;
    span = model::stripSpan (sound, 95.0);
    CHECK (span.from == doctest::Approx (0.0));
    CHECK (span.to == doctest::Approx (95.0));
    CHECK_FALSE (model::stripSpan (sound, 0.0).known());

    //  A scene: the round the engine solved, or nothing.
    model::RunRow scene;
    scene.kind = "group";
    scene.roundFrom = 20.0;
    scene.roundLength = 10.0;

    span = model::stripSpan (scene, 0.0);
    CHECK (span.from == doctest::Approx (20.0));
    CHECK (span.to == doctest::Approx (30.0));
    CHECK (span.length() == doctest::Approx (10.0));

    scene.roundLength = 0.0;
    CHECK_FALSE (model::stripSpan (scene, 0.0).known());

    /*  The counts (PRD §3.6, §3.24: "3/8"): range two, its second pass of two;
        a range that plays for ever; one range played once says nothing. */
    model::RangeRow first;
    first.in = 0.0;
    first.out = 10.0;

    model::RangeRow second = first;
    second.in = 10.0;
    second.out = 20.0;
    second.loops = 2;

    sound.ranges = { first, second };
    sound.rangeIndex = 1;
    sound.rangeIteration = 2;
    CHECK (model::countWords (sound) == "R2 2/2");

    sound.ranges[1].loops = 0;
    sound.rangeIteration = 3;
    CHECK (model::countWords (sound) == "R2 3/\xe2\x88\x9e");

    sound.ranges = { first };
    sound.rangeIndex = 0;
    sound.rangeIteration = 1;
    CHECK (model::countWords (sound).empty());

    sound.ranges[0].loops = 4;
    CHECK (model::countWords (sound) == "R1 1/4");

    sound.rangeIndex = -1;
    CHECK (model::countWords (sound).empty());

    scene.iteration = 2;
    scene.iterations = 3;
    CHECK (model::countWords (scene) == "round 2/3");

    scene.iterations = 0;
    CHECK (model::countWords (scene) == "round 2/\xe2\x88\x9e");

    scene.iteration = 1;
    scene.iterations = 1;
    CHECK (model::countWords (scene).empty());
}

TEST_CASE ("client: a scene that will not scrub says why, and the round it is held to is read")
{
    /*  Item 10: neither of the author's groups could be scrubbed - a manual
        sequence and a sampler bank - and a drag on either did nothing and said
        nothing. The row says why now, from the cue and the run's phase, while
        the offer stays the engine's (`seekable`). And the round the engine
        solved, and which of how many, are read beside it. */
    Rig rig;

    const auto listId = rig.document.createList ("Sound").id;
    const auto manual = rig.document.createCue (listId, 0, "group", "Act").id;
    const auto bank = rig.document.createCue (listId, 1, "group", "Pads").id;
    const auto opening = rig.document.createCue (listId, 2, "group", "Opening").id;
    const auto closing = rig.document.createCue (listId, 3, "group", "Closing").id;
    const auto rain = rig.document.createCue (listId, 4, "group", "Rain").id;

    rig.document.setAttribute ("/godot/cue/" + bank + "/mode", "sampler");

    for (const auto& id : { opening, closing, rain })
        rig.document.setAttribute ("/godot/cue/" + id + "/mode", "timeline");

    const auto play = [&rig] (const char* runId, const std::string& cueId, const char* phase)
    {
        rig.runs.create (runId, cueId, "group");
        auto* run = rig.runs.find (runId);
        REQUIRE (run != nullptr);
        run->state = cue::runState::playing;
        run->phase = phase;
        return run;
    };

    play ("RVNMANV1", manual, "members");
    play ("RVNBANK1", bank, "members");
    play ("RVNHEAD1", opening, "header");
    play ("RVNF00T1", closing, "footer");

    //  The engine's answer for the looping scene, as its hooks would mirror it.
    auto* looping = play ("RVNRA1N1", rain, "members");
    looping->seekable = true;
    looping->roundFrom = 20.0;
    looping->roundLength = 10.0;
    looping->iteration = 2;
    looping->iterations = 3;

    std::map<std::string, model::RunRow> read;

    for (const auto& row : model::readRuns (*rig.publish (1)))
        read[row.id] = row;

    REQUIRE (read.size() == 5u);

    CHECK (read["RVNMANV1"].scrubRefusal == "A manual sequence is played by GO \xe2\x80\x94 it cannot be scrubbed");
    CHECK (read["RVNBANK1"].scrubRefusal == "A sampler group is played by hand \xe2\x80\x94 it cannot be scrubbed");
    CHECK (read["RVNHEAD1"].scrubRefusal
             == "Its header is playing \xe2\x80\x94 it can be scrubbed once the header is over");
    CHECK (read["RVNF00T1"].scrubRefusal == "Its footer is playing \xe2\x80\x94 it can no longer be scrubbed");

    const auto& scene = read["RVNRA1N1"];
    CHECK (scene.scrubRefusal.empty());
    CHECK (scene.roundFrom == doctest::Approx (20.0));
    CHECK (scene.roundLength == doctest::Approx (10.0));
    CHECK (scene.iteration == 2);
    CHECK (scene.iterations == 3);
    CHECK (model::countWords (scene) == "round 2/3");

    //  A manual sequence that is not playing is not a strip anybody would drag: nothing said.
    rig.runs.find ("RVNMANV1")->state = cue::runState::armed;

    for (const auto& row : model::readRuns (*rig.publish (2)))
        if (row.id == "RVNMANV1")
            CHECK (row.scrubRefusal.empty());
}

//==============================================================================
TEST_CASE ("client: the list's history is read newest first, and the steps after the aimed cue sit under it")
{
    /*  As `list/history` spells it: newest first, tick:cue:origin. */
    const auto steps = model::readHistory ("900:C3:t 600:B2:g 100:A1:g junk 50:A1");
    REQUIRE (steps.size() == 3u);
    CHECK (steps[0].cue == "C3");
    CHECK (steps[0].tick == 900);
    CHECK (steps[0].origin == 't');
    CHECK (steps[2].cue == "A1");
    CHECK (model::originWord ('g') == "GO");
    CHECK (model::originWord ('f') == "by name");

    /*  Aimed at A1, ten seconds in: the instant is tick 600, so B2 (at +10 s)
        is in force and C3 (at +16 s) is one a load would undo. */
    const auto lines = model::stepsUnder (steps, "A1", 600);
    REQUIRE (lines.size() == 2u);
    CHECK (lines[0].cue == "B2");
    CHECK (lines[0].offset == doctest::Approx (10.0));
    CHECK_FALSE (lines[0].undone);
    CHECK (lines[1].cue == "C3");
    CHECK (lines[1].offset == doctest::Approx (16.0));
    CHECK (lines[1].undone);

    //  A cue never fired has no clock to place the others on.
    CHECK (model::stepsUnder (steps, "Z9", 600).empty());

    /*  The rows under the cue: the pointer among the steps where its offset
        falls, first when the aim is "before". */
    const std::map<std::string, std::string> names { { "B2", "Rain" }, { "C3", "Thunder" } };
    const auto rows = model::stepRows (lines, 12.0, names, 1);
    REQUIRE (rows.size() == 3u);
    CHECK (rows[0].rowKind == model::RowKind::step);
    CHECK (rows[0].id == "B2");
    CHECK (rows[0].name == "Rain");
    CHECK (rows[0].number == "GO");
    CHECK (rows[1].pointer);
    CHECK (rows[1].name == "+0:12.0");
    CHECK (rows[2].id == "C3");
    CHECK (rows[2].undone);
    CHECK_FALSE (rows[2].enabled);

    const auto before = model::stepRows (lines, -1.0, names, 0);
    REQUIRE (before.size() == 3u);
    CHECK (before[0].pointer);
    CHECK (before[0].name == "before");

    CHECK (model::agoText (100, 600) == "10 s ago");
    CHECK (model::agoText (0, 50 * 130) == "2 min ago");
}

TEST_CASE ("client: the load-to-time reading is the engine's answer, names and all")
{
    Rig rig;
    cue::Focus focus;
    doc::IdRegistry runIds { doc::IdRegistry::withSeed (5) };
    cue::Runner runner { rig.document, rig.runs, runIds, focus };
    cue::registerCueCommands (rig.engine.commands(), rig.document, focus);
    cue::registerRunCommands (rig.engine.commands(), rig.runs);
    cue::registerGoCommands (rig.engine.commands(), rig.engine, runner, rig.document, focus);
    rig.parameters.setListState (&runner.listState());

    const auto listId = rig.document.createList ("Sound").id;
    const auto thunder = rig.document.createCue (listId, 0, "media", "Thunder").id;
    const auto rain = rig.document.createCue (listId, 1, "media", "Rain").id;
    rig.document.setAttribute (cue::standbyAddressOf (listId), thunder);

    //  Two GOs two seconds apart, then an aim one second into the rain. The
    //  bundle has a list of its own, so the new one is focused first.
    rig.apply (5, "window", "list.focus", { osc::Value::string (listId) });
    rig.apply (10, "window", "go");
    rig.apply (110, "window", "go");
    rig.apply (120, "window", "list.aim",
               { osc::Value::string (listId), osc::Value::string (rain), osc::Value::float64 (1.0) });

    const auto reading = model::readLoadToTime (*rig.publish (130), listId);
    CHECK (reading.listName == "Sound");
    CHECK (reading.tick == 130);
    REQUIRE (reading.steps.size() == 2u);
    CHECK (reading.steps[0].cue == rain);
    CHECK (reading.steps[0].tick == 110);
    CHECK (reading.aimed);
    CHECK (reading.aimCue == rain);
    CHECK (reading.aimOffset == doctest::Approx (1.0));
    CHECK (reading.ok);
    CHECK (reading.how == "history");
    CHECK (reading.instant == 160);
    CHECK (reading.nameOf (thunder) == "Thunder");
    CHECK (reading.nameOf (rain) == "Rain");

    //  The thunder is three seconds in, by the clock the steps kept.
    auto sawThunder = false;

    for (const auto& line : reading.runs)
        if (line.cue == thunder)
        {
            sawThunder = true;
            CHECK (line.when == "sounding");
            CHECK (line.offset == doctest::Approx (3.0));
        }

    CHECK (sawThunder);
    CHECK_FALSE (reading.loaded);

    //  Loaded there (namespace draft §117): the rain made ready a second in, said by `list/loaded`.
    rig.apply (132, "window", "list.loadToTime", { osc::Value::string (listId) });
    const auto held = model::readLoadToTime (*rig.publish (134), listId);
    CHECK (held.loaded);
    CHECK (held.loadedCue == rain);
    CHECK (held.loadedOffset == doctest::Approx (1.0));

    //  Nothing aimed: nothing answered, and the steps still read.
    rig.apply (140, "window", "list.aim", { osc::Value::string (listId), osc::Value::string (""),
                                            osc::Value::float64 (-1.0) });
    const auto cleared = model::readLoadToTime (*rig.publish (150), listId);
    CHECK_FALSE (cleared.aimed);
    CHECK_FALSE (cleared.ok);
    CHECK (cleared.steps.size() == 2u);
}

TEST_CASE ("client: what is typed in Load to time is seconds in, before the cue, or nothing that reads (audits 2026-12-26, B71, and 2026-12-27, window-6)")
{
    for (const auto* before : { "", "  ", "before", " Before ", "-1", "-0.5", "-0,5" })
    {
        INFO (before);
        CHECK (model::typedAim (before) == -1.0);
    }

    CHECK (model::typedAim ("90") == 90.0);
    CHECK (model::typedAim ("12,5") == 12.5);
    CHECK (model::typedAim (" 1:30 ") == 90.0);
    CHECK (model::typedAim ("0") == 0.0);
    CHECK_FALSE (model::typedAim ("soon").has_value());
    CHECK_FALSE (model::typedAim ("1:75").has_value());
    CHECK_FALSE (model::typedAim ("-").has_value());
}

TEST_CASE ("client: in Load to time a minus before any time that reads is before the cue, as a clock and with its units (proofread 2026-12-28, 09-window W13)")
{
    for (const auto* before : { "-1:30", " - 1:30", "-90 s", "-90s", "-1m30", "-1:02:03.5", "-2,5 s" })
    {
        INFO (before);
        CHECK (model::typedAim (before) == -1.0);
    }

    //  Its first place is nought, and its minus counts all the same: it read as five seconds in.
    CHECK (model::typedAim ("-0:05") == -1.0);
    CHECK_FALSE (model::typedTime ("-0:05").has_value());

    //  A minus makes nothing read that does not without it, and nought is the cue's top.
    CHECK_FALSE (model::typedAim ("-1:75").has_value());
    CHECK_FALSE (model::typedAim ("--5").has_value());
    CHECK_FALSE (model::typedAim ("-soon").has_value());
    CHECK (model::typedAim ("-0") == 0.0);
}

//==============================================================================
TEST_CASE ("client: the undo history is a place to stand in, and the diff is what standing elsewhere changed")
{
    /*  As the engine publishes it: Undo's list newest first, Redo's nearest
        first. Three applied, two undone. */
    model::UndoReading reading;
    reading.undo = { "object.move", "cue.create", "node.set" };
    reading.redo = { "object.delete", "node.set" };
    CHECK (reading.position() == 3);

    /*  Newest at the top: the two Redo would put back, furthest first, then
        the three Undo would unmake, then the show as opened. Each says where
        standing after it is. */
    const auto stack = model::standings (reading);
    REQUIRE (stack.size() == 6u);
    CHECK (stack[0].name == "node.set");      CHECK (stack[0].index == 5); CHECK_FALSE (stack[0].applied);
    CHECK (stack[1].name == "object.delete"); CHECK (stack[1].index == 4); CHECK_FALSE (stack[1].applied);
    CHECK (stack[2].name == "object.move");   CHECK (stack[2].index == 3); CHECK (stack[2].applied);
    CHECK (stack[3].name == "cue.create");    CHECK (stack[3].index == 2);
    CHECK (stack[4].name == "node.set");      CHECK (stack[4].index == 1);
    CHECK (stack[5].opening);                 CHECK (stack[5].index == 0);

    /*  The picture and the diff: a rename is a change, a cue that is not in
        the picture is new, one that is gone is named. Bands and step rows
        are not cues and are not in it. */
    model::Row a; a.id = "A1"; a.name = "Thunder"; a.kind = "media"; a.number = "1";
    model::Row b; b.id = "B2"; b.name = "Rain"; b.kind = "media"; b.number = "2";
    model::Row band; band.rowKind = model::RowKind::band; band.bandKey = "x";
    model::Row step; step.rowKind = model::RowKind::step; step.id = "A1";

    const auto before = model::pictureOf ({ band, a, b, step });
    CHECK (before.saying.size() == 2u);

    auto a2 = a; a2.name = "Thunder, louder";
    model::Row c; c.id = "C3"; c.name = "Wind"; c.kind = "media";

    const auto now = model::pictureOf ({ a2, c });
    const auto changes = model::diff (before, now);
    CHECK (changes.changed == std::vector<std::string> { "A1" });
    CHECK (changes.added == std::vector<std::string> { "C3" });
    CHECK (changes.removed == std::vector<std::string> { "Rain" });
    CHECK_FALSE (changes.empty());
    CHECK (model::diff (before, before).empty());

    //  A move is a change too: the picture holds where a cue stands.
    auto moved = b; moved.indexInParent = 4;
    CHECK (model::diff (before, model::pictureOf ({ a, moved })).changed
             == std::vector<std::string> { "B2" });
}

TEST_CASE ("client: the undo history is read from the two nodes the engine publishes")
{
    Rig rig;

    EngineState state;
    state.version = "test";
    state.tick = 7;
    state.sampleRate = 48000;
    state.blockSize = 256;
    state.clock = "dummy";
    state.audioStatus = "running";
    state.documentName = "minimal";
    state.documentRevision = rig.document.showRevision();
    state.documentUndoHistory = "object.move cue.create";
    state.documentRedoHistory = "node.set";

    const auto reading = model::readUndoHistory (*rig.parameters.publish (7, state));
    CHECK (reading.undo == std::vector<std::string> { "object.move", "cue.create" });
    CHECK (reading.redo == std::vector<std::string> { "node.set" });
    CHECK (reading.position() == 2);

    //  Nothing published reads as nothing applied.
    const auto none = model::readUndoHistory (*rig.publish (8));
    CHECK (none.undo.empty());
    CHECK (none.redo.empty());
}

TEST_CASE ("client: the running pane reads the way the show happened, not the way runs were made")
{
    /*  THE ENGINE'S ORDER IS THE ORDER RUNS WERE CREATED, and the two differ
        exactly where it matters: a cue the anticipation window prepared is
        created BEFORE the things already sounding, so the run table puts the
        next cue above them - upside down from where an operator looks for it
        (author, 2026-09-18: "the yellow ring marked next cue should always sit
        at the bottom to reflect the structure of the cuelist... order items in
        the active cues by start time"). */
    const auto row = [] (const char* id, const char* parent, std::int64_t started)
    {
        model::RunRow made;
        made.id = id;
        made.parentRun = parent;
        made.started = started;
        return made;
    };

    /*  As the engine holds them: the armed group first, because preparing it
        is what created it, and the thing that is actually sounding after. */
    const std::vector<model::RunRow> asMade
    {
        row ("ARMED", "", 0),          // prepared, not let go: the next cue
        row ("GROUP", "", 10),
        row ("LATE",  "GROUP", 30),
        row ("EARLY", "GROUP", 12),
        row ("FIRST", "", 5),
    };

    std::vector<std::string> order;

    for (const auto& one : model::inShowOrder (asMade))
        order.push_back (one.id);

    /*  What started first is at the top, each parent keeps its children
        directly under it, and the one nobody has let go yet is last. */
    CHECK (order == std::vector<std::string> { "FIRST", "GROUP", "EARLY", "LATE", "ARMED" });

    //  A tie keeps the order the engine made them in, which is document order.
    const std::vector<model::RunRow> together { row ("A", "", 7), row ("B", "", 7) };
    const auto tied = model::inShowOrder (together);

    REQUIRE (tied.size() == 2u);
    CHECK (tied[0].id == "A");

    /*  AND A CHAIN THAT DOES NOT ADD UP IS DRAWN ANYWAY. A client reading a
        tree it did not build does not get to assume the parents resolve; a row
        dropped from this pane is a run somebody cannot kill. */
    const std::vector<model::RunRow> orphaned { row ("X", "NOBODY", 1) };
    CHECK (model::inShowOrder (orphaned).size() == 1u);

    CHECK (model::inShowOrder ({}).empty());
}

//==============================================================================
TEST_CASE ("client: a section is a band and its rows sit one level inside it")
{
    /*  The rule the bracket is drawn from (author, 2026-09-18: "I think the
        header and footer need to have more definition visually"). A section's
        rows used to share their band's depth, so nothing drew them as
        contained and the band had no level to open a rail on. */
    Rig rig { "phase4" };
    const auto snapshot = rig.publish (0);

    model::ShowModel show;
    REQUIRE (show.refresh (*snapshot, "P4ACT001"));

    const model::Row* footerBand = nullptr;
    const model::Row* persistentBand = nullptr;

    for (const auto& row : show.rows())
        if (row.rowKind == model::RowKind::band)
        {
            if (row.section == model::Section::footer)     footerBand = &row;
            if (row.section == model::Section::persistent) persistentBand = &row;
        }

    //  Both sections of this show are drawn, and drawn as bands.
    REQUIRE_MESSAGE (persistentBand != nullptr, "no persistent band in " << show.rows().size()
                                                  << " rows");
    REQUIRE_MESSAGE (footerBand != nullptr, "no footer band in " << show.rows().size() << " rows");

    CHECK (persistentBand->count == 1u);
    CHECK (footerBand->count == 1u);

    //  The persistent section heads the list itself, so its band is outermost.
    CHECK (persistentBand->depth == 0);

    //  The footer belongs to a group one level in, so its band is there too.
    CHECK (footerBand->depth == 1);

    /*  AND EVERY ROW OF A SECTION IS ONE DEEPER THAN ITS BAND, which is what
        gives the band a rail to open and the rows a bracket to hang from. */
    const auto rowsOf = [&show] (model::Section which)
    {
        std::vector<const model::Row*> found;

        for (const auto& row : show.rows())
            if (row.section == which && row.rowKind == model::RowKind::cue)
                found.push_back (&row);

        return found;
    };

    for (const auto* row : rowsOf (model::Section::persistent))
        CHECK (row->depth == persistentBand->depth + 1);

    for (const auto* row : rowsOf (model::Section::footer))
        CHECK (row->depth == footerBand->depth + 1);

    CHECK_FALSE (rowsOf (model::Section::persistent).empty());
    CHECK_FALSE (rowsOf (model::Section::footer).empty());
}

TEST_CASE ("client: cue error history survives retirement and Clear dismisses observed failures")
{
    model::CueErrorLog history;
    model::RunRow failed;
    failed.id = "run-1"; failed.cueId = "cue-1"; failed.cueName = "Thunder";
    failed.state = "failed"; failed.error = "missing-media";
    CHECK (history.observe ({ failed }));
    CHECK_FALSE (history.observe ({ failed }));
    REQUIRE (history.errors().size() == 1);
    CHECK (history.errors()[0].cueName == "Thunder");
    history.clear();
    CHECK_FALSE (history.observe ({ failed }));
    CHECK (history.errors().empty());
    failed.id = "run-2";
    CHECK (history.observe ({ failed }));
    REQUIRE (history.errors().size() == 1);
    CHECK_FALSE (history.observe ({}));
    CHECK (history.errors().size() == 1);
    failed.id = "run-3"; failed.error = "no-track";
    CHECK (history.observe ({ failed }));
    CHECK (history.errors().size() == 2);
    failed.error = "bad-route";
    CHECK (history.observe ({ failed }));
    CHECK (history.errors().size() == 3);
    CHECK (history.errors().back().error == "bad-route");
}

//==============================================================================
namespace
{
    /*  A SHOW WITH A DESK IN IT, on the minimal bundle: two ports, a Mackie
        unit on both of them and the virtual panel, two DCAs one inside the
        other, and two of the panel's strips made dca strips - one riding
        "Band", one riding nothing yet. Written through the document and not
        the engine, because what is under test here is the READING: the
        commands have SurfaceTests.cpp.

        THE IDENTIFIERS ARE GIVEN, AND BACKWARDS ON PURPOSE. The Mackie unit is
        declared first and its identifier sorts after the panel's, and the same
        for the two DCAs, so a reader that answered in identifier order rather
        than in the show's would put them the wrong way round and fail. */
    struct Desk
    {
        std::string lights, bank2;
        std::string mcu = "SZZZ0001", panel = "SAAA0001";
        std::vector<std::string> mcuStrips, panelStrips;
        std::string everything = "DZZZ0001", band = "DAAA0001";
    };

    Desk declareADesk (Rig& rig)
    {
        Desk desk;

        const auto lights = rig.document.createPort ("Lights");
        const auto bank2 = rig.document.createPort ("Bank 2");
        REQUIRE (lights.ok);
        REQUIRE (bank2.ok);
        desk.lights = lights.id;
        desk.bank2 = bank2.id;

        REQUIRE (rig.document.createSurface ("mcu", "Desk", desk.mcu, {}, desk.mcuStrips).ok);
        REQUIRE (rig.document.createSurface ("virtual", "", desk.panel, {}, desk.panelStrips).ok);
        REQUIRE (desk.mcuStrips.size() == 8u);
        REQUIRE (desk.panelStrips.size() == 8u);

        REQUIRE (rig.document.setAttribute ("/godot/surface/" + desk.mcu + "/ports",
                                            desk.lights + " " + desk.bank2).ok);

        REQUIRE (rig.document.createDca ("Everything", desk.everything).ok);
        REQUIRE (rig.document.createDca ("Band", desk.band).ok);
        REQUIRE (rig.document.setAttribute ("/godot/dca/" + desk.band + "/dca", desk.everything).ok);
        REQUIRE (rig.document.setAttribute ("/godot/dca/" + desk.band + "/shortName", "BND").ok);

        const auto slot = [] (const std::string& strip) { return "/godot/slot/" + strip + "/"; };

        REQUIRE (rig.document.setAttribute (slot (desk.panelStrips[1]) + "role", "dca").ok);
        REQUIRE (rig.document.setAttribute (slot (desk.panelStrips[1]) + "dca", desk.band).ok);
        REQUIRE (rig.document.setAttribute (slot (desk.panelStrips[2]) + "role", "dca").ok);

        rig.parameters.markStale();
        return desk;
    }

    /*  Whether a row of the panel means anything for the cue it is about, and
        a failure rather than a crash when the row is not there at all. */
    bool appliesIn (const model::Inspection& inspection, const std::string& name)
    {
        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
                if (field.name == name)
                    return field.applies;

        FAIL ("no row named " << name);
        return false;
    }

    const model::Field* rowIn (const model::Inspection& inspection, const std::string& name)
    {
        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
                if (field.name == name)
                    return &field;

        return nullptr;
    }

    std::vector<std::string> namesUnder (const model::Inspection& inspection, const std::string& heading)
    {
        std::vector<std::string> names;

        for (const auto& block : inspection.blocks)
            if (block.heading == heading)
                for (const auto& field : block.fields)
                    names.push_back (field.name);

        return names;
    }

    /** Where a name sits in a list of them, or the list's length when it is not there. */
    std::size_t positionOf (const std::vector<std::string>& names, const std::string& name)
    {
        const auto found = std::find (names.begin(), names.end(), name);
        return static_cast<std::size_t> (found - names.begin());
    }
}

TEST_CASE ("client: the surfaces are read in the show's order, with their ports and their state in words")
{
    Rig rig;
    const auto desk = declareADesk (rig);

    auto surfaces = model::readSurfaces (*rig.publish (1));
    REQUIRE (surfaces.size() == 2u);

    //  The show's order, which is not the identifiers'.
    CHECK (surfaces[0].id == desk.mcu);
    CHECK (surfaces[1].id == desk.panel);

    /*  THE PORTS ARE A LIST, one per bank and in bank order: the first carries
        strips one to eight, the second nine to sixteen. */
    CHECK (surfaces[0].name == "Desk");
    CHECK (surfaces[0].label() == "Desk");
    CHECK (surfaces[0].profile == "mcu");
    CHECK (surfaces[0].ports == std::vector<std::string> { desk.lights, desk.bank2 });
    CHECK (surfaces[0].strips == 8);
    CHECK (surfaces[0].enabled);
    CHECK_FALSE (surfaces[0].connected);

    /*  A HARDWARE SURFACE NOBODY HAS TALKED TO IS NOT CONNECTED, in those
        words; the virtual panel is, being this client's own. And a surface
        nobody named is called what its profile is. */
    CHECK (surfaces[0].stateWord() == "not connected");
    CHECK (surfaces[1].name.empty());
    CHECK (surfaces[1].label() == "Virtual panel");
    CHECK (surfaces[1].ports.empty());
    CHECK (surfaces[1].stateWord() == "connected");

    //  The engine's own sentence when it has one, never rewritten here.
    surface::SurfaceTable table;
    rig.parameters.setSurfaces (&table);

    table.set (desk.mcu, { false, "the port \"Lights\" has no device behind it", {} });
    rig.parameters.markStale();
    surfaces = model::readSurfaces (*rig.publish (2));
    CHECK (surfaces[0].stateWord() == "the port \"Lights\" has no device behind it");

    table.set (desk.mcu, { true, {}, "D700RTB" });
    rig.parameters.markStale();
    surfaces = model::readSurfaces (*rig.publish (3));
    CHECK (surfaces[0].connected);
    CHECK (surfaces[0].serial == "D700RTB");
    CHECK (surfaces[0].stateWord() == "connected");

    /*  OFF IS SOMEBODY'S DECISION, and says so over whatever the cables are
        doing: a row reading "connected" over a surface the operator switched
        off would be the window hiding the switch. */
    REQUIRE (rig.document.setAttribute ("/godot/surface/" + desk.mcu + "/enabled", "false").ok);
    rig.parameters.markStale();
    surfaces = model::readSurfaces (*rig.publish (4));
    CHECK_FALSE (surfaces[0].enabled);
    CHECK (surfaces[0].stateWord() == "off");

    rig.parameters.setSurfaces (nullptr);

    //  The five profiles, the panel first: the one that works with nothing plugged in.
    const auto profiles = model::profileChoices();
    REQUIRE (profiles.size() == 5u);
    CHECK (profiles[0] == std::pair<std::string, std::string> { "virtual", "Virtual panel" });
    CHECK (profiles[1] == std::pair<std::string, std::string> { "mcu", "Mackie Control" });
    CHECK (profiles[2] == std::pair<std::string, std::string> { "d700", "Asparion D700" });
    CHECK (profiles[3] == std::pair<std::string, std::string> { "midiPads", "Pads" });
    CHECK (profiles[4] == std::pair<std::string, std::string> { "streamDeck", "Stream Deck" });
}

//==============================================================================
/*  A MASTER SECTION AND ITS EXTENSIONS (namespace draft §172): the Surfaces
    list's lines, what ADD SURFACE offers, and what a line's port writes. */
namespace
{
    model::SurfaceRow surfaceRow (const std::string& id, const std::string& profile,
                                  std::vector<std::string> ports = {})
    {
        model::SurfaceRow row;
        row.id = id;
        row.profile = profile;
        row.ports = std::move (ports);
        return row;
    }
}

TEST_CASE ("client: a Mackie or a D700 is listed as its master's line, then a line for each extension")
{
    const std::vector<model::SurfaceRow> surfaces {
        surfaceRow ("SVRF0001", "virtual"),
        surfaceRow ("SVRF0002", "mcu", { "PRTMCU01", "PRTXT001", "-" }),
        surfaceRow ("SVRF0003", "midiPads", { "PRTPAD01" }),
        surfaceRow ("SVRF0004", "d700"),
    };

    const std::vector<model::SurfaceLine> expected {
        { 0, 0 }, { 1, 0 }, { 1, 1 }, { 1, 2 }, { 2, 0 }, { 3, 0 },
    };

    CHECK (model::surfaceLines (surfaces) == expected);

    CHECK (model::extensionWords (0).empty());
    CHECK (model::extensionWords (1) == "Extension 1 \xc2\xb7 faders 9\xe2\x80\x93" "16");
    CHECK (model::extensionWords (2) == "Extension 2 \xc2\xb7 faders 17\xe2\x80\x93" "24");

    //  A line waiting for its port has none; one past the list has none either.
    CHECK (model::portOf (surfaces[1], 1) == "PRTXT001");
    CHECK (model::portOf (surfaces[1], 2).empty());
    CHECK (model::portOf (surfaces[3], 0).empty());

    CHECK (model::takesPorts ("mcu"));
    CHECK (model::takesPorts ("midiPads"));
    CHECK_FALSE (model::takesPorts ("virtual"));
    CHECK_FALSE (model::takesPorts ("streamDeck"));
    CHECK_FALSE (model::hasExtensions ("midiPads"));
}

TEST_CASE ("client: a line's port is written in its place, and an extension taken away moves the rest up")
{
    const auto mcu = surfaceRow ("SVRF0002", "mcu", { "PRTMCU01", "-", "PRTXT002" });

    //  The waiting line given its port; the others as they were.
    CHECK (model::portsWithLine (mcu, 1, "PRTXT001") == "PRTMCU01 PRTXT001 PRTXT002");

    //  "(none)" on a line puts it back to waiting, holding its place.
    CHECK (model::portsWithLine (mcu, 2, "") == "PRTMCU01 - -");
    CHECK (model::portsWithLine (mcu, 0, "") == "- - PRTXT002");

    //  A master alone with no port is no ports at all, and a first port is just that.
    const auto alone = surfaceRow ("SVRF0003", "d700", { "PRTBNK01" });
    CHECK (model::portsWithLine (alone, 0, "").empty());
    CHECK (model::portsWithLine (surfaceRow ("SVRF0004", "d700"), 0, "PRTBNK01") == "PRTBNK01");

    //  The first extension taken away: the second becomes the first, on the same cable.
    CHECK (model::portsWithoutLine (mcu, 1) == "PRTMCU01 PRTXT002");
    CHECK (model::portsWithoutLine (mcu, 2) == "PRTMCU01 -");
    CHECK (model::portsWithoutLine (surfaceRow ("SVRF0005", "mcu", { "-", "PRTXT001" }), 1).empty());
}

TEST_CASE ("client: ADD SURFACE offers a master section until there is one, then its extension (BTB)")
{
    const auto labels = [] (const std::vector<model::AddChoice>& choices)
    {
        std::vector<std::string> out;

        for (const auto& choice : choices)
            out.push_back (choice.label);

        return out;
    };

    //  An empty show: every profile, masters and all.
    const auto empty = model::addChoices ({});
    CHECK (labels (empty) == std::vector<std::string> { "Virtual panel", "Mackie Control", "Asparion D700",
                                                        "Pads", "Stream Deck" });

    for (const auto& choice : empty)
        CHECK (choice.extends.empty());

    //  A show with a D700: the D700's extension in its master's place, the Mackie's master still offered.
    std::vector<model::SurfaceRow> surfaces { surfaceRow ("SVRF0001", "virtual"),
                                              surfaceRow ("SVRF0002", "d700", { "PRTBNK01" }) };

    auto offered = model::addChoices (surfaces);
    REQUIRE (offered.size() == 5u);
    CHECK (offered[2] == model::AddChoice { "d700", "SVRF0002", "Asparion D700 extension" });
    CHECK (offered[1] == model::AddChoice { "mcu", {}, "Mackie Control" });

    //  A virtual panel or a pad controller is never an extension: another is another.
    CHECK (offered[0] == model::AddChoice { "virtual", {}, "Virtual panel" });

    //  An older show with two Mackies: the extension goes to the first in the show's order.
    surfaces.push_back (surfaceRow ("SVRF0003", "mcu"));
    surfaces.push_back (surfaceRow ("SVRF0004", "mcu"));
    offered = model::addChoices (surfaces);
    CHECK (offered[1] == model::AddChoice { "mcu", "SVRF0003", "Mackie Control extension" });

    //  The master deleted, the master offered again: nothing is stored, the menu is read from the show.
    surfaces.erase (surfaces.begin() + 1);
    offered = model::addChoices (surfaces);
    CHECK (offered[2] == model::AddChoice { "d700", {}, "Asparion D700" });
}

TEST_CASE ("client: a D700's strip past its lines' faders is on none, a Mackie's goes to its banks (BTF)")
{
    const auto d700 = surfaceRow ("SVRF0001", "d700", { "PRTBNK01" });

    CHECK (model::stripOnAFader (d700, 0));
    CHECK (model::stripOnAFader (d700, 7));
    CHECK_FALSE (model::stripOnAFader (d700, 8));

    //  An extension waiting for its port still has its faders.
    CHECK (model::stripOnAFader (surfaceRow ("SVRF0001", "d700", { "PRTBNK01", "-" }), 15));

    //  No port yet at all is its master's line, eight faders.
    CHECK (model::stripOnAFader (surfaceRow ("SVRF0001", "d700"), 7));
    CHECK_FALSE (model::stripOnAFader (surfaceRow ("SVRF0001", "d700"), 8));

    CHECK (model::stripOnAFader (surfaceRow ("SVRF0002", "mcu", { "PRTMCU01" }), 20));
}

TEST_CASE ("client: every strip is read in the order a sampler group fills them, with what it rides")
{
    Rig rig;
    const auto desk = declareADesk (rig);

    cue::DcaTable trims;
    rig.parameters.setDcas (&trims);

    auto strips = model::readStrips (*rig.publish (1));
    REQUIRE (strips.size() == 16u);

    /*  SURFACE ORDER, THEN INDEX: the Mackie unit's eight, then the panel's -
        the order a sampler group fills them in, left to right. */
    for (std::size_t at = 0; at < 8; ++at)
    {
        INFO ("strip " << at);

        CHECK (strips[at].id == desk.mcuStrips[at]);
        CHECK (strips[at].surface == desk.mcu);
        CHECK (strips[at].index == static_cast<int> (at));

        CHECK (strips[8 + at].id == desk.panelStrips[at]);
        CHECK (strips[8 + at].surface == desk.panel);
        CHECK (strips[8 + at].index == static_cast<int> (at));
    }

    //  A strip with nothing on it: a fader riding nothing, and the dash.
    const auto idle = strips[0];
    CHECK (idle.role == "sampler");
    CHECK (idle.endpoint == "absolute");
    CHECK (idle.word == "free");
    CHECK (idle.target.empty());
    CHECK (idle.cue.empty());
    CHECK (idle.holder.empty());
    CHECK_FALSE (idle.hasLevel);
    CHECK (idle.label() == "—");

    /*  A DCA STRIP RIDES ITS DCA'S TRIM - the one node its fader writes - and
        is called by the DCA's short name, which is what a scribble strip is
        written for. */
    const auto riding = strips[9];
    CHECK (riding.role == "dca");
    CHECK (riding.dca == desk.band);
    CHECK (riding.word == "dca");
    CHECK (riding.target == "/godot/dca/" + desk.band + "/trim");
    CHECK (riding.dcaName == "BND");
    CHECK (riding.label() == "BND");
    CHECK (riding.hasLevel);
    CHECK (riding.levelDb == doctest::Approx (0.0));

    //  One naming no DCA says so in its word, and rides nothing.
    const auto unassigned = strips[10];
    CHECK (unassigned.role == "dca");
    CHECK (unassigned.word == "unassigned");
    CHECK (unassigned.target.empty());
    CHECK_FALSE (unassigned.hasLevel);
    CHECK (unassigned.label() == "—");

    //  The value under the fader is the engine's, not the last one a hand sent.
    trims.set (desk.band, -6.0);
    strips = model::readStrips (*rig.publish (2));
    CHECK (strips[9].levelDb == doctest::Approx (-6.0));

    /*  AND WHAT THE KNOB ABOVE IT REACHES (namespace draft §50): a picture
        marked with the DCA and playing - the bridge's own rule - and that
        pictures are assigned to it, where its knob starts. */
    CHECK (strips[9].dcaMarks.empty());

    const auto wash = rig.document.createCue ("7K2QM9X4", 0, "video", "Wash");
    REQUIRE (wash.ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + wash.id + "/dca", desk.band).ok);
    rig.runs.create ("RUNWASH1", wash.id, "video");
    rig.runs.find ("RUNWASH1")->state = cue::runState::playing;

    rig.parameters.markStale();
    strips = model::readStrips (*rig.publish (3));
    REQUIRE (strips[9].dcaMarks.size() == 1u);
    CHECK (strips[9].dcaMarks[0].id == wash.id);
    CHECK (strips[9].dcaMarks[0].picture);
    CHECK (strips[9].dcaPictures);

    rig.parameters.setDcas (nullptr);

    //  One surface's strips, in index order; a surface that is not there has none.
    const auto panel = model::stripsOf (strips, desk.panel);
    REQUIRE (panel.size() == 8u);
    CHECK (panel.front().id == desk.panelStrips.front());
    CHECK (panel.back().index == 7);
    CHECK (model::stripsOf (strips, "ZZZZZZZZ").empty());

    /*  WHAT A STRIP WITH A CUE ON IT SAYS, which needs a sampler group armed to
        happen in a show and nothing but the row to decide: the short name the
        cue's author wrote, then its name, never cut here. */
    model::StripRow holding;
    holding.cue = "C1C1C1C1";
    CHECK (holding.label() == "C1C1C1C1");
    holding.cueNumber = "4.1";
    CHECK (holding.label() == "4.1");
    holding.cueName = "Thunder and lightning";
    CHECK (holding.label() == "Thunder and lightning");
    holding.cueShortName = "THNDR";
    CHECK (holding.label() == "THNDR");
}

TEST_CASE ("client: the DCAs are read in the show's order, and a menu of them starts with none")
{
    Rig rig;
    const auto desk = declareADesk (rig);

    cue::DcaTable trims;
    rig.parameters.setDcas (&trims);
    trims.set (desk.band, -3.5);

    const auto dcas = model::readDcas (*rig.publish (1));
    REQUIRE (dcas.size() == 2u);

    //  Declared first, read first - although its identifier sorts last.
    CHECK (dcas[0].id == desk.everything);
    CHECK (dcas[0].name == "Everything");
    CHECK (dcas[0].parent.empty());
    CHECK (dcas[0].label() == "Everything");
    CHECK (dcas[0].trimDb == doctest::Approx (0.0));

    CHECK (dcas[1].id == desk.band);
    CHECK (dcas[1].name == "Band");
    CHECK (dcas[1].parent == desk.everything);
    CHECK (dcas[1].shortName == "BND");
    CHECK (dcas[1].label() == "BND");
    CHECK (dcas[1].trimDb == doctest::Approx (-3.5));

    rig.parameters.setDcas (nullptr);

    /*  "(NONE)" FIRST, with an empty key: no DCA is what every cue is until
        somebody assigns one. And the WHOLE name in a menu, which has the room
        a scribble strip does not; the key is the identifier either way. */
    const auto choices = model::dcaChoices (dcas);
    REQUIRE (choices.size() == 3u);
    CHECK (choices[0].first.empty());
    CHECK (choices[0].second == "(none)");
    CHECK (choices[1] == std::pair<std::string, std::string> { desk.everything, "Everything" });
    CHECK (choices[2] == std::pair<std::string, std::string> { desk.band, "Band" });

    //  A show with no DCA still has the one entry that says so.
    CHECK (model::dcaChoices ({}).size() == 1u);
}

namespace
{
    using Writes = std::vector<std::pair<std::string, std::string>>;

    /*  THE WRITES A CHOICE MAKES, SENT AS THE WINDOW SENDS THEM: one
        `node.set` each, in order, through the registry and the engine's own
        door, applied in one tick. */
    void sendWrites (Rig& rig, const Writes& writes, std::int64_t tick)
    {
        for (const auto& write : writes)
        {
            const auto event = gesture::setNode (write.first, write.second);
            const auto* command = rig.engine.commands().find (event.command);

            REQUIRE (command != nullptr);
            CHECK (CommandRegistry::checkArgs (*command, event.args).ok);
            REQUIRE (rig.engine.submit (event));
        }

        const auto outcome = rig.engine.processTick (tick);
        CHECK (outcome.applied == writes.size());
        CHECK (outcome.rejected == 0u);
        rig.parameters.markStale();
    }

    const model::StripRow* stripIn (const std::vector<model::StripRow>& strips, const std::string& id)
    {
        for (const auto& strip : strips)
            if (strip.id == id)
                return &strip;

        return nullptr;
    }
}

TEST_CASE ("client: a strip's Role is one menu, Sampler then each DCA, and a choice sends the role before the DCA")
{
    /*  Namespace draft §30, S4. The author, 2026-10-05: "adding some DCA in
        the surface parameters did not show the DCA anywhere". A DCA reached a
        fader only through a second cell that took no click until the first
        said DCA; now one menu says both. */
    Rig rig;
    const auto desk = declareADesk (rig);

    const auto strips = model::readStrips (*rig.publish (1));
    const auto dcas = model::readDcas (*rig.publish (1));
    REQUIRE (strips.size() == 16u);
    REQUIRE (dcas.size() == 2u);

    const auto slot = [] (const std::string& strip) { return "/godot/slot/" + strip + "/"; };

    /*  A SAMPLER STRIP: Sampler, and it is what the strip is now; then each
        DCA in the show's order, by its WHOLE name - "Band", not the "BND" a
        scribble strip shows. */
    const auto sampler = *stripIn (strips, desk.mcuStrips[0]);
    auto choices = model::roleChoices (sampler, dcas);

    //  And last on a fader, "Binding: a new one" (§162).
    REQUIRE (choices.size() == 4u);
    CHECK (choices[3].makes);
    CHECK (choices[3].label == "Binding: a new one");
    CHECK (choices[0].role == "sampler");
    CHECK (choices[0].dca.empty());
    CHECK (choices[0].label == "Sampler");
    CHECK (choices[0].now);
    CHECK (choices[1].role == "dca");
    CHECK (choices[1].dca == desk.everything);
    CHECK (choices[1].label == "DCA: Everything");
    CHECK_FALSE (choices[1].now);
    CHECK (choices[2].dca == desk.band);
    CHECK (choices[2].label == "DCA: Band");

    for (const auto& choice : choices)
        CHECK (choice.enabled);

    CHECK (model::roleWords (sampler, dcas) == "Sampler");

    //  A DCA strip riding Band: that item is now, and the cell says it.
    const auto riding = *stripIn (strips, desk.panelStrips[1]);
    choices = model::roleChoices (riding, dcas);

    REQUIRE (choices.size() == 4u);
    CHECK_FALSE (choices[0].now);
    CHECK (choices[2].now);
    CHECK (model::roleWords (riding, dcas) == "DCA: Band");

    /*  WHAT IT IS NOW, WHEN NO ITEM IS: a DCA strip riding none, and one
        naming a DCA the show no longer declares - at the end, so the menu
        never opens on nothing picked. */
    const auto unassigned = *stripIn (strips, desk.panelStrips[2]);
    choices = model::roleChoices (unassigned, dcas);

    REQUIRE (choices.size() == 5u);
    CHECK (choices[3].now);
    CHECK (choices[3].role == "dca");
    CHECK (choices[3].dca.empty());
    CHECK (choices[3].label == "DCA: none chosen");
    CHECK (model::roleWords (unassigned, dcas) == "DCA: none chosen");

    auto stale = riding;
    stale.dca = "DQQQ0001";
    choices = model::roleChoices (stale, dcas);

    REQUIRE (choices.size() == 5u);
    CHECK (choices[3].now);
    CHECK (choices[3].dca == "DQQQ0001");
    CHECK (choices[3].label == "DCA: DQQQ0001  (not declared)");

    /*  A SHOW WITH NO DCA: one greyed item, which says where a DCA comes from
        and writes nothing. */
    choices = model::roleChoices (sampler, {});

    REQUIRE (choices.size() == 3u);
    CHECK (choices[0].now);
    CHECK_FALSE (choices[1].enabled);
    CHECK (choices[1].role.empty());
    CHECK (choices[1].label == "No DCA yet: ADD DCA below makes one");
    CHECK (model::roleWrites (sampler, choices[1]).empty());

    /*  THE WRITES: the role first, then the DCA; Sampler clears the DCA; and
        what is already so is not written. */
    choices = model::roleChoices (sampler, dcas);
    CHECK (model::roleWrites (sampler, choices[2])
           == Writes { { slot (sampler.id) + "role", "dca" }, { slot (sampler.id) + "dca", desk.band } });
    CHECK (model::roleWrites (sampler, choices[0]).empty());

    choices = model::roleChoices (riding, dcas);
    CHECK (model::roleWrites (riding, choices[1]) == Writes { { slot (riding.id) + "dca", desk.everything } });
    CHECK (model::roleWrites (riding, choices[2]).empty());
    CHECK (model::roleWrites (riding, choices[0])
           == Writes { { slot (riding.id) + "role", "sampler" }, { slot (riding.id) + "dca", "" } });

    //  A sampler strip still carrying a DCA from before: Sampler takes it off.
    auto carrying = sampler;
    carrying.dca = desk.band;
    CHECK (model::roleWrites (carrying, model::roleChoices (carrying, dcas)[0])
           == Writes { { slot (sampler.id) + "dca", "" } });

    /*  AGAINST THE REAL REGISTRY AND THE REAL DOCUMENT: a sampler strip made
        to ride Band rides its trim, in the engine's word, from that tick. */
    sendWrites (rig, model::roleWrites (sampler, model::roleChoices (sampler, dcas)[2]), 2);

    auto now = model::readStrips (*rig.publish (2));
    REQUIRE (stripIn (now, sampler.id) != nullptr);
    CHECK (stripIn (now, sampler.id)->role == "dca");
    CHECK (stripIn (now, sampler.id)->dca == desk.band);
    CHECK (stripIn (now, sampler.id)->word == "dca");
    CHECK (stripIn (now, sampler.id)->target == "/godot/dca/" + desk.band + "/trim");
    CHECK (model::roleWords (*stripIn (now, sampler.id), dcas) == "DCA: Band");

    //  And the one that rode Band, made a sampler strip again, carries no DCA.
    sendWrites (rig, model::roleWrites (riding, model::roleChoices (riding, dcas)[0]), 3);

    now = model::readStrips (*rig.publish (3));
    REQUIRE (stripIn (now, riding.id) != nullptr);
    CHECK (stripIn (now, riding.id)->role == "sampler");
    CHECK (stripIn (now, riding.id)->dca.empty());
    CHECK (stripIn (now, riding.id)->target.empty());
    CHECK (model::roleWords (*stripIn (now, riding.id), dcas) == "Sampler");
}

TEST_CASE ("client: each DCA says which faders ride it, in words, and no fader when none does")
{
    /*  Namespace draft §30, S4: a DCA made with ADD DCA and never put on a
        strip was invisible, so the DCA list says it. Two surfaces here - the
        desk and the virtual panel - so each fader is named with its own. */
    Rig rig;
    const auto desk = declareADesk (rig);

    auto snapshot = rig.publish (1);
    auto surfaces = model::readSurfaces (*snapshot);
    REQUIRE (surfaces.size() == 2u);

    CHECK (model::fadersRiding (desk.band, model::readStrips (*snapshot), surfaces) == "Virtual panel · fader 2");
    CHECK (model::fadersRiding (desk.everything, model::readStrips (*snapshot), surfaces) == "no fader");

    //  A DCA strip riding none is not riding "nothing called nothing".
    CHECK (model::fadersRiding ("", model::readStrips (*snapshot), surfaces) == "no fader");

    /*  TWO MORE ON THE DESK, made in the wrong order: surface order, then
        index, and one surface after another. A sampler strip still carrying
        Band from before rides nothing, and is not counted. */
    const auto slot = [] (const std::string& strip) { return "/godot/slot/" + strip + "/"; };

    for (const auto& strip : { desk.mcuStrips[4], desk.mcuStrips[2] })
    {
        REQUIRE (rig.document.setAttribute (slot (strip) + "role", "dca").ok);
        REQUIRE (rig.document.setAttribute (slot (strip) + "dca", desk.band).ok);
    }

    REQUIRE (rig.document.setAttribute (slot (desk.mcuStrips[6]) + "dca", desk.band).ok);

    rig.parameters.markStale();
    snapshot = rig.publish (2);
    CHECK (model::fadersRiding (desk.band, model::readStrips (*snapshot), model::readSurfaces (*snapshot))
           == "Desk · faders 3 and 5; Virtual panel · fader 2");

    /*  ONE SURFACE: nothing to tell it from, so no name in front - and three
        or more are a list with "and" before the last. */
    REQUIRE (rig.document.remove (desk.mcu).ok);
    REQUIRE (rig.document.setAttribute (slot (desk.panelStrips[3]) + "role", "dca").ok);
    REQUIRE (rig.document.setAttribute (slot (desk.panelStrips[3]) + "dca", desk.band).ok);

    rig.parameters.markStale();
    snapshot = rig.publish (3);
    surfaces = model::readSurfaces (*snapshot);
    REQUIRE (surfaces.size() == 1u);
    CHECK (model::fadersRiding (desk.band, model::readStrips (*snapshot), surfaces) == "Faders 2 and 4");

    REQUIRE (rig.document.setAttribute (slot (desk.panelStrips[5]) + "role", "dca").ok);
    REQUIRE (rig.document.setAttribute (slot (desk.panelStrips[5]) + "dca", desk.band).ok);

    rig.parameters.markStale();
    snapshot = rig.publish (4);
    CHECK (model::fadersRiding (desk.band, model::readStrips (*snapshot), surfaces) == "Faders 2, 4 and 6");

    //  A pad is a pad, with one surface and with two.
    model::StripRow pad;
    pad.id = "PADS0001";
    pad.surface = "SPAD0001";
    pad.index = 2;
    pad.role = "dca";
    pad.dca = desk.band;
    pad.endpoint = "gate";

    CHECK (model::fadersRiding (desk.band, { pad }, {}) == "Pad 3");

    model::SurfaceRow pads;
    pads.id = "SPAD0001";
    pads.profile = "midiPads";

    CHECK (model::fadersRiding (desk.band, { pad }, { surfaces[0], pads }) == "Pads · pad 3");
}

TEST_CASE ("client: a strip dragged in the Surfaces tab lands where its line was, and the engine renumbers the surface")
{
    /*  Namespace draft §30, S4: "there is no way to rearrange the order". The
        position is `object.move`'s, in the list as it stands with the dragged
        strip still counted (model/Reorder.h's rule): four strips A B C D, the
        gaps 0 to 4 between them. */
    CHECK_FALSE (model::stripMovePosition (0, 0, 4).has_value());   // A above itself
    CHECK_FALSE (model::stripMovePosition (0, 1, 4).has_value());   // A below itself
    CHECK (model::stripMovePosition (0, 2, 4) == 1);                // A after B: B's place
    CHECK (model::stripMovePosition (0, 3, 4) == 2);                // A after C
    CHECK (model::stripMovePosition (0, 4, 4) == 3);                // A to the end
    CHECK (model::stripMovePosition (3, 0, 4) == 0);                // D to the top
    CHECK (model::stripMovePosition (3, 1, 4) == 1);                // D after A
    CHECK_FALSE (model::stripMovePosition (3, 3, 4).has_value());
    CHECK_FALSE (model::stripMovePosition (3, 4, 4).has_value());
    CHECK (model::stripMovePosition (1, 3, 4) == 2);                // B after C

    //  Off the list either way: nothing.
    CHECK_FALSE (model::stripMovePosition (-1, 2, 4).has_value());
    CHECK_FALSE (model::stripMovePosition (4, 2, 4).has_value());
    CHECK_FALSE (model::stripMovePosition (2, -1, 4).has_value());
    CHECK_FALSE (model::stripMovePosition (2, 5, 4).has_value());

    /*  AGAINST THE REAL ENGINE: the panel's first strip let go under its
        fourth is the fourth fader, and the DCA strip that was fader 2 is
        fader 1 - which the DCA list says. */
    Rig rig;
    const auto desk = declareADesk (rig);

    const auto to = model::stripMovePosition (0, 4, 8);
    REQUIRE (to.has_value());
    CHECK (*to == 3);

    const auto move = gesture::moveObject (desk.panelStrips[0], desk.panel, *to);
    const auto* command = rig.engine.commands().find (move.command);
    REQUIRE (command != nullptr);
    CHECK (CommandRegistry::checkArgs (*command, move.args).ok);

    REQUIRE (rig.engine.submit (move));
    CHECK (rig.engine.processTick (2).applied == 1u);
    rig.parameters.markStale();

    auto snapshot = rig.publish (2);
    auto panel = model::stripsOf (model::readStrips (*snapshot), desk.panel);
    REQUIRE (panel.size() == 8u);

    const std::vector<std::string> moved { desk.panelStrips[1], desk.panelStrips[2], desk.panelStrips[3],
                                           desk.panelStrips[0], desk.panelStrips[4], desk.panelStrips[5],
                                           desk.panelStrips[6], desk.panelStrips[7] };

    for (std::size_t at = 0; at < panel.size(); ++at)
    {
        INFO ("fader " << at + 1);
        CHECK (panel[at].id == moved[at]);
        CHECK (panel[at].index == static_cast<int> (at));
    }

    CHECK (model::fadersRiding (desk.band, model::readStrips (*snapshot), model::readSurfaces (*snapshot))
           == "Virtual panel · fader 1");

    //  And back to the top: the gap above the first.
    const auto back = model::stripMovePosition (3, 0, 8);
    REQUIRE (back.has_value());

    REQUIRE (rig.engine.submit (gesture::moveObject (desk.panelStrips[0], desk.panel, *back)));
    CHECK (rig.engine.processTick (3).applied == 1u);
    rig.parameters.markStale();

    panel = model::stripsOf (model::readStrips (*rig.publish (3)), desk.panel);
    REQUIRE (panel.size() == 8u);

    for (std::size_t at = 0; at < panel.size(); ++at)
        CHECK (panel[at].id == desk.panelStrips[at]);
}

TEST_CASE ("client: a fade's two switches, each before what it moves, and what a switch leaves alone is greyed")
{
    /*  Namespace draft §22.7: the Level switch before the level, the Speed
        switch before the speed, and the curve - the shape of both - after
        both. Greyed while its switch is off and never hidden, so turning one
        on finds the row where it already was; and a greyed number is not one
        the dial turns. */
    Rig rig;

    const auto fade = rig.document.createCue ("7K2QM9X4", 0, "fade", "Slower");
    REQUIRE (fade.ok);

    const auto panelNow = [&rig, &fade]
    {
        rig.parameters.markStale();
        return model::inspect (*rig.publish (1), fade.id);
    };

    auto panel = panelNow();
    const auto does = namesUnder (panel, "what it does");
    const auto levelOnAt = positionOf (does, "levelOn");
    REQUIRE (levelOnAt + 4 < does.size());
    CHECK (does[levelOnAt + 1] == "level");
    CHECK (does[levelOnAt + 2] == "rateOn");
    CHECK (does[levelOnAt + 3] == "rate");
    CHECK (does[levelOnAt + 4] == "curve");

    for (const auto& said : std::vector<std::pair<std::string, std::string>> {
             { "levelOn", "moves level" }, { "rateOn", "moves speed" }, { "rate", "speed" } })
    {
        INFO ("row " << said.first);
        REQUIRE (rowIn (panel, said.first) != nullptr);
        CHECK (rowIn (panel, said.first)->label == said.second);
    }

    //  As every fade was: the level moves, the speed does not.
    CHECK (rowIn (panel, "level")->applies);
    CHECK_FALSE (rowIn (panel, "rate")->applies);
    CHECK (rowIn (panel, "curve")->applies);
    CHECK_FALSE (model::mayDial (*rowIn (panel, "rate")));

    //  The speed switched on: its row lights, and the dial may turn it.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade.id + "/rateOn", "true").ok);
    panel = panelNow();
    CHECK (rowIn (panel, "rate")->applies);
    CHECK (model::mayDial (*rowIn (panel, "rate")));

    //  The level switched off: the level greys, the curve still shapes the speed.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade.id + "/levelOn", "false").ok);
    panel = panelNow();
    CHECK_FALSE (rowIn (panel, "level")->applies);
    CHECK (rowIn (panel, "curve")->applies);

    //  Neither: nothing to shape.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade.id + "/rateOn", "false").ok);
    panel = panelNow();
    CHECK_FALSE (rowIn (panel, "curve")->applies);
}

TEST_CASE ("client: a fade's shape rows - the shape in words, its intensity or drawing only where they mean something, the falling side its own once said, and the law for a level (namespace draft 158)")
{
    Rig rig;

    const auto fade = rig.document.createCue ("7K2QM9X4", 0, "fade", "Under");
    REQUIRE (fade.ok);

    const auto panelNow = [&rig, &fade]
    {
        rig.parameters.markStale();
        return model::inspect (*rig.publish (1), fade.id);
    };

    const auto set = [&rig, &fade] (const char* row, const char* value)
    {
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade.id + "/" + row, value).ok);
    };

    auto panel = panelNow();
    const auto does = namesUnder (panel, "what it does");
    const auto curveAt = positionOf (does, "curve");
    REQUIRE (curveAt + 6 < does.size());
    CHECK (does[curveAt + 1] == "curveIntensity");
    CHECK (does[curveAt + 2] == "curveShape");
    CHECK (does[curveAt + 3] == "fallCurve");
    CHECK (does[curveAt + 6] == "law");

    //  The shape in words, its keys underneath.
    const auto* curve = rowIn (panel, "curve");
    REQUIRE (curve != nullptr);
    CHECK (curve->label == "shape");
    REQUIRE (curve->choices.size() == 4u);
    CHECK (curve->choices[1] == std::pair<std::string, std::string> { "sCurve", "S-curve" });
    CHECK (rowIn (panel, "law")->choices.front() == std::pair<std::string, std::string> { "dB", "Decibels" });
    CHECK (rowIn (panel, "fallCurve")->choices.front() == std::pair<std::string, std::string> { "same", "as it rises" });

    //  Linear, and the same both ways: no intensity, no drawing, nothing of the falling side.
    for (const auto* row : { "curveIntensity", "curveShape", "fallIntensity", "fallShape" })
    {
        INFO ("row " << row);
        CHECK_FALSE (rowIn (panel, row)->applies);
    }

    CHECK (rowIn (panel, "fallCurve")->applies);
    CHECK (rowIn (panel, "law")->applies);
    CHECK (rowIn (panel, "curveShape")->control == model::Control::shape);

    //  Parametric lights its intensity; custom its drawing; a falling custom shape its own.
    set ("curve", "parametric");
    panel = panelNow();
    CHECK (rowIn (panel, "curveIntensity")->applies);
    CHECK_FALSE (rowIn (panel, "curveShape")->applies);

    set ("curve", "custom");
    set ("fallCurve", "custom");
    panel = panelNow();
    CHECK (rowIn (panel, "curveShape")->applies);
    CHECK (rowIn (panel, "fallShape")->applies);
    CHECK_FALSE (rowIn (panel, "curveIntensity")->applies);

    //  The level switched off, the speed on: the shape still applies, the law - a level's - does not.
    set ("levelOn", "false");
    set ("rateOn", "true");
    panel = panelNow();
    CHECK (rowIn (panel, "curve")->applies);
    CHECK_FALSE (rowIn (panel, "law")->applies);
}

TEST_CASE ("client: a transport cue's verb is a worded menu, and what the verb leaves alone is greyed")
{
    /*  Namespace draft §27: "and Go" after the verb, live for a jump only; the
        slice for advance; the curve for a fade. Greyed, never hidden. */
    Rig rig;

    const auto jump = rig.document.createCue ("7K2QM9X4", 0, "transport", "Back");
    REQUIRE (jump.ok);

    const auto panelNow = [&rig, &jump]
    {
        rig.parameters.markStale();
        return model::inspect (*rig.publish (1), jump.id);
    };

    auto panel = panelNow();
    const auto does = namesUnder (panel, "what it does");
    const auto verbAt = positionOf (does, "verb");
    REQUIRE (verbAt + 1 < does.size());
    CHECK (does[verbAt + 1] == "andGo");
    REQUIRE (rowIn (panel, "andGo") != nullptr);
    CHECK (rowIn (panel, "andGo")->label == "and Go");

    //  A stop: and Go and the slice greyed.
    CHECK_FALSE (rowIn (panel, "andGo")->applies);
    CHECK_FALSE (rowIn (panel, "range")->applies);

    const auto& verb = *rowIn (panel, "verb");
    const auto worded = std::find_if (verb.choices.begin(), verb.choices.end(),
                                      [] (const auto& choice) { return choice.first == "jump"; });
    REQUIRE (worded != verb.choices.end());
    CHECK (worded->second == "jump standby to the target");

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + jump.id + "/verb", "jump").ok);
    panel = panelNow();
    CHECK (rowIn (panel, "andGo")->applies);
    CHECK_FALSE (rowIn (panel, "curve")->applies);
}

TEST_CASE ("client: a multichannel cue says which way it plays above its direct out, and an audio cue keeps that in a shut drawer")
{
    /*  NAMESPACE DRAFT 156 (BMA, BMB, BMI). Which way a cue plays and the
        matrix output it starts at are where it plays, on a cue mixed down or
        sent to the matrix; on an ordinary audio cue they are a shut drawer at
        the foot - how a mono or a stereo file is sent to the matrix, and
        nothing most cues are asked. Each row greyed where it is the other
        way's. */
    Rig rig;

    const auto media = rig.document.createCue ("7K2QM9X4", 0, "media", "Bed");
    REQUIRE (media.ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + media.id + "/channels", "6").ok);

    rig.parameters.markStale();
    auto snapshot = rig.publish (1);
    auto panel = model::inspect (*snapshot, media.id);

    CHECK (namesUnder (panel, "output") == std::vector<std::string> { "directOut", "level" });
    CHECK (namesUnder (panel, "multichannel") == std::vector<std::string> { "multichannel", "matrixStart" });

    for (const auto& block : panel.blocks)
        if (block.heading == "multichannel")
            CHECK (block.shut);

    const auto* way = rowIn (panel, "multichannel");
    REQUIRE (way != nullptr);
    CHECK (way->label == "plays");
    REQUIRE (way->choices.size() == 3u);
    CHECK (way->choices[0].first == "off");
    CHECK (way->choices[2].first == "matrix");

    const auto* start = rowIn (panel, "matrixStart");
    REQUIRE (start != nullptr);
    CHECK (start->label == "from matrix output");
    CHECK (start->value == "1");
    CHECK_FALSE (start->applies);

    //  Sent to the matrix: the pair is where it plays, and a direct out says nothing.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + media.id + "/multichannel", "matrix").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + media.id + "/matrixStart", "3").ok);

    rig.parameters.markStale();
    snapshot = rig.publish (2);
    panel = model::inspect (*snapshot, media.id);

    CHECK (namesUnder (panel, "output")
             == std::vector<std::string> { "multichannel", "matrixStart", "directOut", "level" });
    CHECK (namesUnder (panel, "multichannel").empty());
    REQUIRE (rowIn (panel, "matrixStart") != nullptr);
    CHECK (rowIn (panel, "matrixStart")->applies);
    CHECK (rowIn (panel, "matrixStart")->value == "3");
    REQUIRE (rowIn (panel, "directOut") != nullptr);
    CHECK_FALSE (rowIn (panel, "directOut")->applies);

    //  Mixed down: onto its direct out again, and no start channel.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + media.id + "/multichannel", "mixdown").ok);

    rig.parameters.markStale();
    snapshot = rig.publish (3);
    panel = model::inspect (*snapshot, media.id);

    CHECK (rowIn (panel, "directOut")->applies);
    CHECK_FALSE (rowIn (panel, "matrixStart")->applies);

    //  And its row in the list knows which way it plays, for its word and its mark there.
    {
        model::ShowModel show;
        REQUIRE (show.refresh (*snapshot, "7K2QM9X4"));

        const auto& rows = show.rows();
        const auto found = std::find_if (rows.begin(), rows.end(), [&media] (const model::Row& row) { return row.id == media.id; });
        REQUIRE (found != rows.end());
        CHECK (found->multichannel == "mixdown");
    }

    //  And the start channel is one of the matrix's outputs, counted from one.
    CHECK_FALSE (rig.document.setAttribute ("/godot/cue/" + media.id + "/matrixStart", "0").ok);

    /*  ITS PANEL (namespace draft 156, MC.5): a door of its own in the
        inspector's bar, after the file and before what shapes it; the foot
        takes it for a sound cue, and keeps it as the last panel of a type of
        its own - a multichannel cue's, apart from an audio cue's. */
    {
        std::vector<std::string> doors;

        for (const auto& door : panel.panels)
            doors.push_back (door.value);

        REQUIRE (doors.size() >= 3u);
        CHECK (doors[0] == "waveform");
        CHECK (doors[1] == "channels");
        CHECK (doors[2] == "eq");

        //  An audio cue of two channels has no such door: its shut drawer is the way in.
        for (const auto& door : model::openersFor ("media", media.id))
            CHECK (door.value != "channels");

        CHECK (model::subjectKindFor ("channels") == model::Subject::Kind::channels);
        CHECK (model::wordFor (model::Subject::Kind::channels) == "channels");
        CHECK (model::followsPick (model::Subject::Kind::channels));
        CHECK (model::panelFits (*snapshot, model::Subject::Kind::channels, media.id));
        CHECK (model::footTypeOf (*snapshot, media.id) == "media:multichannel");
        CHECK (model::iconForPanel ("channels") == model::Icon::multichannel);
    }
}

TEST_CASE ("client: a multichannel cue's panel reads its grid by the file's channels, and says what is heard")
{
    /*  NAMESPACE DRAFT 156, MC.5: the reading behind the panel - a row a
        channel of the file with what the layout calls it, where each sits on
        the graph, an Ambisonic field's aim read back from its grid, and for
        the matrix where the file lands. */
    Rig rig;
    auto tick = std::int64_t { 1 };

    const auto media = rig.document.createCue ("7K2QM9X4", 0, "media", "Bed");
    REQUIRE (media.ok);
    const auto base = "/godot/cue/" + media.id + "/";
    REQUIRE (rig.document.setAttribute (base + "channels", "6").ok);

    const auto read = [&rig, &media, &tick]
    {
        rig.parameters.markStale();
        return model::readChannels (*rig.publish (tick++), media.id);
    };

    //  An audio cue like any other until somebody says otherwise.
    auto reading = read();
    REQUIRE (reading.valid);
    CHECK (reading.way == "off");
    CHECK (reading.fileChannels == 6);
    CHECK (reading.layout == "none");
    CHECK_FALSE (reading.laidOut);
    REQUIRE (reading.rows.size() == 6u);
    CHECK (reading.rows[3].label == "4");

    //  Every layout offered, each saying whether the file has the channels for it.
    REQUIRE_FALSE (reading.layouts.empty());
    const auto offered = [&reading] (const char* word)
    {
        const auto found = std::find_if (reading.layouts.begin(), reading.layouts.end(),
                                         [word] (const model::LayoutChoice& one) { return one.word == word; });
        REQUIRE (found != reading.layouts.end());
        return *found;
    };
    CHECK (offered ("5.1").fits);
    CHECK (offered ("5.1").label == "5.1 - L R C LFE Ls Rs");
    CHECK (offered ("ambix").fits);
    CHECK_FALSE (offered ("7.1").fits);

    //  Mixed down with no layout: it says what is missing.
    REQUIRE (rig.document.setAttribute (base + "multichannel", "mixdown").ok);
    reading = read();
    CHECK (reading.says.find ("pick what they are") != std::string::npos);

    //  A 5.1 preset: its rows named, its channels placed, its levels as a desk says them.
    REQUIRE (rig.document.presetMixdown (media.id, "5.1", 2).ok);
    reading = read();
    CHECK (reading.laidOut);
    CHECK_FALSE (reading.field);
    REQUIRE (reading.rows.size() == 6u);
    CHECK (reading.rows[2].label == "C");
    CHECK (model::gainWord (reading.rows[0].left) == "0 dB");
    CHECK (model::gainWord (reading.rows[0].right) == "off");
    CHECK (model::gainWord (reading.rows[2].left) == "-3 dB");
    CHECK (model::gainWord (reading.rows[3].left) == "off");            // the LFE
    CHECK (reading.says == "6 channels mixed down to two.");

    REQUIRE (reading.places.size() == 6u);
    CHECK (reading.places[0].label == "L");
    CHECK (reading.places[0].x < 0.0);                                    // to the left of the page
    CHECK (reading.places[0].y > 0.0);                                    // and ahead
    CHECK (reading.places[1].x > 0.0);
    CHECK (reading.places[2].x == doctest::Approx (0.0));
    CHECK (reading.places[2].y == doctest::Approx (1.0));
    CHECK (reading.places[3].lfe);
    CHECK (reading.places[4].y < 0.0);                                    // a surround, behind

    //  One level typed: the grid's whole text with that one changed, and nothing else.
    CHECK (model::gridWith (reading, 3, 0, 0.5) == "1 0 0 1 0.7071 0.7071 0.5 0 0.7071 0 0 0.7071");
    CHECK (model::gridWith (reading, 6, 0, 0.5).empty());
    CHECK (model::gridWith (reading, 0, 2, 0.5).empty());

    //  A level is typed in decibels, keeps its sign, and nothing is nought.
    CHECK (*model::gainTyped ("-6", 1.0) == doctest::Approx (0.5012).epsilon (0.001));
    CHECK (*model::gainTyped ("-6 dB", -0.5) == doctest::Approx (-0.5012).epsilon (0.001));
    CHECK (*model::gainTyped ("-3,5", 1.0) == doctest::Approx (0.6683).epsilon (0.001));
    CHECK (*model::gainTyped ("0", 0.0) == doctest::Approx (1.0));
    CHECK (*model::gainTyped ("off", 1.0) == doctest::Approx (0.0));
    CHECK (*model::gainTyped ("", 1.0) == doctest::Approx (0.0));
    CHECK (*model::gainTyped ("-140", 1.0) == doctest::Approx (0.0));
    CHECK_FALSE (model::gainTyped ("loud", 1.0).has_value());
    CHECK_FALSE (model::gainTyped ("+30", 1.0).has_value());
    CHECK (model::gainWord (0.5) == "-6 dB");
    CHECK (model::gainWord (-0.5) == "-6 dB");
    CHECK (model::isInverted (-0.5));
    CHECK_FALSE (model::isInverted (0.5));
    CHECK (model::gainWord (1.4142) == "+3 dB");
    CHECK (model::gainWord (0.6683) == "-3.5 dB");

    //  An Ambisonic field: no place a channel, and an aim read back from the grid.
    REQUIRE (rig.document.setAttribute (base + "channels", "4").ok);
    REQUIRE (rig.document.presetMixdown (media.id, "ambix", 2).ok);
    reading = read();
    CHECK (reading.field);
    CHECK (reading.places.empty());
    CHECK (reading.rows[1].label == "Y");
    CHECK (model::isInverted (reading.rows[1].right));
    CHECK (reading.aim.kind == cue::mixdown::Aim::Kind::aimed);
    CHECK (reading.aim.degrees == doctest::Approx (0.0));
    CHECK (reading.says == "The pair faces straight ahead.");

    //  Turned by a hand on the graph: the pointer's direction, and the grid it writes.
    CHECK (model::aimToward (0.0, 1.0) == doctest::Approx (0.0));
    CHECK (model::aimToward (-1.0, 0.0) == doctest::Approx (90.0));
    CHECK (model::aimToward (1.0, 0.0) == doctest::Approx (-90.0));
    CHECK (model::aimToward (0.0, -1.0) == doctest::Approx (180.0));
    CHECK (model::aimToward (-0.4, 1.0, 15.0) == doctest::Approx (15.0));
    CHECK (model::placeAt (90.0).x == doctest::Approx (-1.0));

    const auto turned = model::gridAimed (reading, 90.0);
    CHECK (turned == "0.5 0.5 0 0 0 0 -0.5 0.5");
    REQUIRE (rig.document.setAttribute (base + "mixdown", turned).ok);
    reading = read();
    CHECK (reading.aim.degrees == doctest::Approx (90.0));
    CHECK (reading.says == "The pair faces 90\xc2\xb0 to the left.");

    //  A level changed by hand out of that shape: no aim, and it says so.
    REQUIRE (rig.document.setAttribute (base + "mixdown", model::gridWith (reading, 2, 0, 0.3)).ok);
    reading = read();
    CHECK (reading.aim.kind == cue::mixdown::Aim::Kind::none);
    CHECK (reading.says.find ("set by hand") != std::string::npos);

    //  To mono, W alone has no direction until it is pointed.
    REQUIRE (rig.document.presetMixdown (media.id, "ambix", 1).ok);
    reading = read();
    CHECK (reading.width == 1);
    CHECK (reading.aim.kind == cue::mixdown::Aim::Kind::allRound);
    CHECK (model::gridAimed (reading, 0.0) == "0.5 0 0 0.5");

    //  SENT TO THE MATRIX: where it lands, and what does not.
    REQUIRE (rig.document.setAttribute (base + "multichannel", "matrix").ok);
    reading = read();
    CHECK (reading.says == "This show has no matrix: Show settings, Outputs.");

    REQUIRE (rig.document.createBus ("matrix", 4).ok);
    reading = read();
    CHECK (reading.matrixOutputs == 4);
    CHECK (reading.landing == 4);
    CHECK (reading.says == "Channels 1-4 land on Matrix 1-4.");

    REQUIRE (rig.document.setAttribute (base + "matrixStart", "3").ok);
    reading = read();
    CHECK (reading.landing == 2);
    CHECK (reading.says == "Channels 1-2 land on Matrix 3-4. The last 2 are past its last output: not heard.");

    //  A cue that is no sound has no such panel.
    CHECK_FALSE (model::readChannels (*rig.publish (tick), "NOSUCHID").valid);
}

TEST_CASE ("client: a cue's DCA is a menu of the show's DCAs, and the sampler rows follow what a media cue has")
{
    Rig rig;
    const auto desk = declareADesk (rig);

    const auto media = rig.document.createCue ("7K2QM9X4", 0, "media", "Thunder");
    const auto fade = rig.document.createCue ("7K2QM9X4", 1, "fade", "Band down");
    REQUIRE (media.ok);
    REQUIRE (fade.ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + media.id + "/dca", desk.band).ok);

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);
    const auto panel = model::inspect (*snapshot, media.id);

    /*  A MEDIA CUE, STREAMLINED (the author, 2026-11-20, namespace draft §136):
        what it is, where it plays, when - then drawers that start shut. The
        short name went to the list's rows; the sends are the Sends door. */
    std::vector<std::string> headings;
    std::vector<bool> shut;

    for (const auto& block : panel.blocks)
    {
        headings.push_back (block.heading);
        shut.push_back (block.shut);
    }

    REQUIRE (headings.size() >= 7u);
    CHECK (headings[0] == "what it is");
    CHECK (headings[1] == "output");
    CHECK (headings[2] == "when");
    CHECK (headings[3] == "file");
    CHECK (headings[4] == "timeline");
    CHECK (headings[5] == "speed");
    CHECK (headings[6] == "DCA");
    CHECK_FALSE (shut[0]);
    CHECK_FALSE (shut[1]);
    CHECK_FALSE (shut[2]);

    for (std::size_t at = 3; at < shut.size(); ++at)
    {
        INFO ("drawer " << headings[at]);
        CHECK (shut[at]);
    }

    const auto first = namesUnder (panel, "what it is");
    REQUIRE (first.size() >= 2u);
    CHECK (first[0] == "number");
    CHECK (first[1] == "name");
    CHECK (positionOf (first, "shortName") == first.size());
    const auto listed = namesUnder (panel, "in the list");
    REQUIRE_FALSE (listed.empty());
    CHECK (listed.front() == "shortName");

    CHECK (namesUnder (panel, "output") == std::vector<std::string> { "directOut", "level" });
    CHECK (namesUnder (panel, "file") == std::vector<std::string> { "file", "take", "lockedTo", "channels" });
    CHECK (namesUnder (panel, "timeline") == std::vector<std::string> { "startOffset", "rangeJoin", "rangeJoinLength" });

    /*  The speed and its mode, whether it follows the tempo (namespace draft
        §123), then its delay (§70); the DCA, which trims any cue, its own. */
    CHECK (namesUnder (panel, "speed")
             == std::vector<std::string> { "rate", "rateMode", "followTempo", "delay", "delayBy" });
    CHECK (namesUnder (panel, "DCA") == std::vector<std::string> { "dca", "dcaCurve", "dcaOffset" });

    //  A sampler member's rows in their drawer, in the order a press happens (2026-09-30).
    const std::vector<std::string> pressed { "strip", "initialLevel", "release", "secondPress", "velocity",
                                             "velocityFloor", "pressure", "releaseFade" };
    CHECK (namesUnder (panel, "sampler") == pressed);
    CHECK (positionOf (headings, "sampler") > positionOf (headings, "DCA"));

    //  Two words the tree runs together, said as two words.
    const std::vector<std::pair<std::string, std::string>> spoken {
        { "secondPress", "second press" }, { "velocityFloor", "velocity floor" },
        { "releaseFade", "release fade" }, { "shortName", "short name" },
        { "initialLevel", "initial level" }, { "rate", "speed" },
        { "rateMode", "speed mode" } };

    for (const auto& said : spoken)
    {
        INFO ("row " << said.first);

        const auto* row = rowIn (panel, said.first);
        REQUIRE (row != nullptr);
        CHECK (row->label == said.second);
    }

    /*  And the strip said as what it is, apart from a movie's strip of
        pictures at the foot (namespace draft §49, ABI). */
    const auto* strip = rowIn (panel, "strip");
    REQUIRE (strip != nullptr);
    CHECK (strip->label == "fader or pad");

    /*  THE DCA IS A MENU: the identifier it writes, the name a person reads,
        and "(none)" first. What the cue is marked with is its value. */
    const auto* dca = rowIn (panel, "dca");
    REQUIRE (dca != nullptr);
    CHECK (dca->control == model::Control::dcaRef);
    CHECK (dca->writable);
    CHECK (dca->applies);          // any media cue can be trimmed, pressed or fired
    CHECK (dca->value == desk.band);
    CHECK (dca->address == "/godot/cue/" + media.id + "/dca");
    REQUIRE (dca->choices.size() == 3u);
    CHECK (dca->choices[0] == std::pair<std::string, std::string> { "", "(none)" });
    CHECK (dca->choices[1].first == desk.everything);
    CHECK (dca->choices[2] == std::pair<std::string, std::string> { desk.band, "Band" });

    //  A fade's DCA beside its target - the other thing it can move - and a menu too.
    const auto fading = model::inspect (*snapshot, fade.id);
    const auto fadeRows = namesUnder (fading, "what it does");
    /*  And its aux after them (namespace draft §93): the third thing it can move. */
    REQUIRE (fadeRows.size() >= 5u);
    CHECK (fadeRows[0] == "target");
    CHECK (fadeRows[1] == "dca");
    CHECK (fadeRows[2] == "aux");
    CHECK (fadeRows[3] == "levelOn");
    CHECK (fadeRows[4] == "level");
    REQUIRE (rowIn (fading, "dca") != nullptr);
    CHECK (rowIn (fading, "dca")->control == model::Control::dcaRef);

    //  A group's: `takeover` beside `mode`, and the DCA it answers to after its round.
    const auto group = model::inspect (*snapshot, "D9FH2JKA");
    const auto groupRows = namesUnder (group, "what it does");
    REQUIRE (groupRows.size() >= 2u);
    CHECK (groupRows[0] == "mode");
    CHECK (groupRows[1] == "takeover");

    const auto seedAt = positionOf (groupRows, "seed");
    REQUIRE (seedAt + 1 < groupRows.size());
    CHECK (groupRows[seedAt + 1] == "dca");
    REQUIRE (rowIn (group, "dca") != nullptr);
    CHECK (rowIn (group, "dca")->control == model::Control::dcaRef);

    /*  EIGHT CUES ON ONE DCA IS ONE MENU WRITING EIGHT ROWS - §3.28's
        multi-select assignment, with nothing new. Cues on different DCAs
        disagree, and say so rather than showing one of them. */
    const auto both = model::inspectMany (*snapshot, { media.id, fade.id });
    const auto* shared = rowIn (both, "dca");
    REQUIRE (shared != nullptr);
    CHECK (shared->control == model::Control::dcaRef);
    CHECK (shared->mixed);
    CHECK (shared->addresses == std::vector<std::string> { "/godot/cue/" + media.id + "/dca",
                                                           "/godot/cue/" + fade.id + "/dca" });
}

TEST_CASE ("client: a DCA mark's picture curve and sound offset follow the DCA, greyed until one is set and where they move nothing (§50)")
{
    Rig rig;
    const auto desk = declareADesk (rig);
    const std::string list = "7K2QM9X4";

    const auto sound = rig.document.createCue (list, 0, "media", "Thunder");
    const auto mic = rig.document.createCue (list, 1, "mic", "Voice");
    const auto still = rig.document.createCue (list, 2, "video", "Logo");
    const auto movie = rig.document.createCue (list, 3, "video", "Clip", {}, { { "source", "movie" } });
    const auto band = rig.document.createCue (list, 4, "group", "Band");
    REQUIRE (sound.ok);
    REQUIRE (mic.ok);
    REQUIRE (still.ok);
    REQUIRE (movie.ok);
    REQUIRE (band.ok);

    const std::vector<std::string> cues { sound.id, mic.id, still.id, movie.id, band.id };

    rig.parameters.markStale();
    auto snapshot = rig.publish (1);

    //  ON THE FOUR KINDS THAT CARRY A MARK, at nought: a new cue starts straight (ABR).
    for (const auto& id : cues)
    {
        INFO ("cue " << id);
        CHECK (model::text (*snapshot, "/godot/cue/" + id + "/dcaCurve") == "0");
        CHECK (model::text (*snapshot, "/godot/cue/" + id + "/dcaOffset") == "0");
    }

    //  STRAIGHT AFTER THE DCA, said as what they are (ABT).
    const auto panel = model::inspect (*snapshot, movie.id);
    const auto does = namesUnder (panel, "what it does");
    const auto dcaAt = positionOf (does, "dca");
    REQUIRE (dcaAt + 2 < does.size());
    CHECK (does[dcaAt + 1] == "dcaCurve");
    CHECK (does[dcaAt + 2] == "dcaOffset");

    const auto* curve = rowIn (panel, "dcaCurve");
    const auto* offset = rowIn (panel, "dcaOffset");
    REQUIRE (curve != nullptr);
    REQUIRE (offset != nullptr);
    CHECK (curve->label == "picture curve");
    CHECK (offset->label == "sound offset");
    CHECK (curve->writable);

    //  WITH NO DCA, neither means anything.
    for (const auto& id : cues)
    {
        INFO ("unmarked " << id);
        const auto inspected = model::inspect (*snapshot, id);
        CHECK_FALSE (appliesIn (inspected, "dcaCurve"));
        CHECK_FALSE (appliesIn (inspected, "dcaOffset"));
    }

    /*  MARKED: the curve where a picture can be under the mark, the offset where
        a sound can - a movie's plays under its run, a group holds either. */
    for (const auto& id : cues)
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + id + "/dca", desk.band).ok);

    rig.parameters.markStale();
    snapshot = rig.publish (2);

    const auto applies = [&snapshot] (const std::string& id, const char* row)
    {
        return appliesIn (model::inspect (*snapshot, id), row);
    };

    CHECK_FALSE (applies (sound.id, "dcaCurve"));
    CHECK (applies (sound.id, "dcaOffset"));
    CHECK_FALSE (applies (mic.id, "dcaCurve"));
    CHECK (applies (mic.id, "dcaOffset"));
    CHECK (applies (still.id, "dcaCurve"));
    CHECK_FALSE (applies (still.id, "dcaOffset"));
    CHECK (applies (movie.id, "dcaCurve"));
    CHECK (applies (movie.id, "dcaOffset"));
    CHECK (applies (band.id, "dcaCurve"));
    CHECK (applies (band.id, "dcaOffset"));
}

TEST_CASE ("client: a sampler row is greyed on a cue no hand can press, and drawn on one a hand can")
{
    Rig rig;

    const std::string list = "7K2QM9X4";

    const auto loose = rig.document.createCue (list, 0, "media", "Loose");
    const auto another = rig.document.createCue (list, 1, "media", "Another");
    const auto pads = rig.document.createCue (list, 2, "group", "Pads");
    REQUIRE (loose.ok);
    REQUIRE (another.ok);
    REQUIRE (pads.ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + pads.id + "/mode", "sampler").ok);

    const auto member = rig.document.createCue (pads.id, 0, "media", "Thunder");
    REQUIRE (member.ok);

    const auto still = rig.document.createCue (list, 3, "video", "Logo");
    REQUIRE (still.ok);

    /*  A HEADER'S CUE HAS THE GROUP FOR ITS PARENT in the tree, and is still no
        member: a header is the group's preparation, and no strip holds one. */
    const auto header = rig.document.createRole (pads.id, "header");
    REQUIRE (header.ok);
    const auto preload = rig.document.createCue (header.id, 0, "media", "Preload");
    REQUIRE (preload.ok);

    rig.parameters.markStale();
    auto snapshot = rig.publish (1);

    const std::vector<std::string> samplerRows { "initialLevel", "release", "secondPress", "velocity",
                                                 "velocityFloor", "pressure", "releaseFade" };

    //  Outside a sampler group nothing presses a cue, so none of them means anything.
    const auto outside = model::inspect (*snapshot, loose.id);

    for (const auto& name : samplerRows)
    {
        INFO ("row " << name);
        CHECK_FALSE (appliesIn (outside, name));
    }

    //  The DCA is not one of them: a DCA trims any media cue.
    CHECK (appliesIn (outside, "dca"));

    /*  A PICTURE HAS THEM TOO (namespace draft §49): in the drawer a sound's
        are in, and greyed outside a sampler group as a sound's are. */
    const auto picture = model::inspect (*snapshot, still.id);
    CHECK (namesUnder (picture, "sampler") == std::vector<std::string> { "strip", "initialLevel", "release",
                                                                         "secondPress", "velocity", "velocityFloor",
                                                                         "pressure", "releaseFade" });

    for (const auto& name : samplerRows)
    {
        INFO ("a picture's row " << name);
        CHECK_FALSE (appliesIn (picture, name));
    }

    const auto prepared = model::inspect (*snapshot, preload.id);
    CHECK_FALSE (appliesIn (prepared, "release"));

    /*  A MEMBER OF A SAMPLER GROUP: they apply - all but the floor, which is the
        bottom of a velocity or pressure scale neither of which is on. */
    auto inside = model::inspect (*snapshot, member.id);

    CHECK (appliesIn (inside, "release"));
    CHECK (appliesIn (inside, "secondPress"));
    CHECK (appliesIn (inside, "velocity"));
    CHECK (appliesIn (inside, "pressure"));
    CHECK (appliesIn (inside, "releaseFade"));
    CHECK_FALSE (appliesIn (inside, "velocityFloor"));

    /*  A HOLD CLIP CANNOT BE PRESSED AGAIN by the hand still holding it, so its
        second press means nothing; and velocity on gives the floor a scale. */
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + member.id + "/release", "hold").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + member.id + "/velocity", "true").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (2);
    inside = model::inspect (*snapshot, member.id);

    CHECK (appliesIn (inside, "release"));
    CHECK_FALSE (appliesIn (inside, "secondPress"));
    CHECK (appliesIn (inside, "velocityFloor"));

    //  Pressure alone gives it one too.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + member.id + "/velocity", "false").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + member.id + "/pressure", "true").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (3);
    CHECK (appliesIn (model::inspect (*snapshot, member.id), "velocityFloor"));

    //  A group's takeover is a question only a sampler group is asked.
    CHECK (appliesIn (model::inspect (*snapshot, pads.id), "takeover"));
    CHECK_FALSE (appliesIn (model::inspect (*snapshot, "D9FH2JKA"), "takeover"));

    /*  AND A SEQUENCE'S QUESTIONS ARE NEVER ASKED OF ONE: the hand launches a
        sampler group's members, so how it advances and how its rounds are
        drawn mean nothing there - and still everything to any other group. */
    for (const auto* name : { "advance", "selection", "play", "loops", "seed" })
    {
        INFO ("row " << name);
        CHECK_FALSE (appliesIn (model::inspect (*snapshot, pads.id), name));
        CHECK (appliesIn (model::inspect (*snapshot, "D9FH2JKA"), name));
    }

    /*  SEVERAL CUES: greyed only where it is greyed for every one of them, and
        whichever of them happens to be first. */
    CHECK (appliesIn (model::inspectMany (*snapshot, { loose.id, member.id }), "release"));
    CHECK (appliesIn (model::inspectMany (*snapshot, { member.id, loose.id }), "release"));
    CHECK_FALSE (appliesIn (model::inspectMany (*snapshot, { loose.id, another.id }), "release"));
}

TEST_CASE ("client: what only a code asks is greyed where no code reaches, and a time group is asked no round (§60)")
{
    /*  TG.2, the twin of the sampler's rows: a sound, a picture and a group
        carry `at` and `chase` wherever they are, and they mean something only
        on a member of a time group - not on its header's cues, not on a cue in
        any other group; `timeSource` only on a time group. The rows' words
        and their place are TG.10's: only the greying here. */
    Rig rig;

    const std::string list = "7K2QM9X4";

    const auto loose = rig.document.createCue (list, 0, "media", "Loose");
    const auto clock = rig.document.createCue (list, 1, "group", "Clock", {},
                                               { { "mode", "time" }, { "timeSource", "clock" } });
    REQUIRE (loose.ok);
    REQUIRE (clock.ok);

    const auto sound = rig.document.createCue (clock.id, 0, "media", "Rain");
    const auto picture = rig.document.createCue (clock.id, 1, "video", "Moon");
    const auto scene = rig.document.createCue (clock.id, 2, "group", "Storm", {}, { { "mode", "timeline" } });
    REQUIRE (sound.ok);
    REQUIRE (picture.ok);
    REQUIRE (scene.ok);

    const auto inScene = rig.document.createCue (scene.id, 0, "media", "Thunder");
    REQUIRE (inScene.ok);

    const auto header = rig.document.createRole (clock.id, "header");
    REQUIRE (header.ok);
    const auto preload = rig.document.createCue (header.id, 0, "media", "Preload");
    REQUIRE (preload.ok);

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);

    //  A member's time and its chase: drawn on a time group's members, a sound, a picture and a scene alike.
    for (const auto& id : { sound.id, picture.id, scene.id })
    {
        INFO ("member " << id);
        const auto inside = model::inspect (*snapshot, id);
        CHECK (appliesIn (inside, "at"));
        CHECK (appliesIn (inside, "chase"));
    }

    /*  Greyed everywhere else: a cue in no group, a header's cue, a cue inside
        a member scene, a group of another kind - and the time group itself,
        which is a member of nothing. */
    for (const auto& id : { loose.id, preload.id, inScene.id, std::string ("D9FH2JKA"), clock.id })
    {
        INFO ("not a member " << id);
        const auto outside = model::inspect (*snapshot, id);
        CHECK_FALSE (appliesIn (outside, "at"));
        CHECK_FALSE (appliesIn (outside, "chase"));
    }

    //  Its source: a question only a time group is asked.
    CHECK (appliesIn (model::inspect (*snapshot, clock.id), "timeSource"));
    CHECK_FALSE (appliesIn (model::inspect (*snapshot, "D9FH2JKA"), "timeSource"));
    CHECK_FALSE (appliesIn (model::inspect (*snapshot, scene.id), "timeSource"));

    /*  AND NO ROUND: its code starts each member at its own time, so how it
        advances and how its rounds are drawn mean nothing to it - and still
        everything to any other group. Nor a sampler's takeover. */
    for (const auto* name : { "advance", "selection", "play", "loops", "seed" })
    {
        INFO ("row " << name);
        CHECK_FALSE (appliesIn (model::inspect (*snapshot, clock.id), name));
        CHECK (appliesIn (model::inspect (*snapshot, "D9FH2JKA"), name));
    }

    CHECK_FALSE (appliesIn (model::inspect (*snapshot, clock.id), "takeover"));
}

TEST_CASE ("client: a sequence's join - after how it advances, in the author's words, its length and curve a crossfade's (§69)")
{
    Rig rig;

    const std::string list = "7K2QM9X4";

    const auto manual = rig.document.createCue (list, 0, "group", "Act");
    const auto automatic = rig.document.createCue (list, 1, "group", "Bed", {}, { { "advance", "auto" } });
    const auto timeline = rig.document.createCue (list, 2, "group", "Storm", {}, { { "mode", "timeline" } });
    const auto pads = rig.document.createCue (list, 3, "group", "Pads", {}, { { "mode", "sampler" } });
    const auto clock = rig.document.createCue (list, 4, "group", "Clock", {}, { { "mode", "time" } });

    for (const auto* made : { &manual, &automatic, &timeline, &pads, &clock })
        REQUIRE (made->ok);

    rig.parameters.markStale();
    auto snapshot = rig.publish (1);

    //  After `advance`, the length and the curve after the join.
    const auto rows = namesUnder (model::inspect (*snapshot, manual.id), "what it does");
    const auto advanceAt = positionOf (rows, "advance");
    REQUIRE (advanceAt + 3 < rows.size());
    CHECK (rows[advanceAt + 1] == "join");
    CHECK (rows[advanceAt + 2] == "joinLength");
    CHECK (rows[advanceAt + 3] == "joinCurve");

    //  The menu says the author's words and writes the stored ones.
    const auto inspected = model::inspect (*snapshot, manual.id);
    const auto* join = rowIn (inspected, "join");
    REQUIRE (join != nullptr);
    CHECK (join->value == "letPlay");
    REQUIRE (join->choices.size() == 3u);
    CHECK (join->choices[0] == std::pair<std::string, std::string> { "letPlay", "Let play" });
    CHECK (join->choices[1] == std::pair<std::string, std::string> { "gapless", "Gapless" });
    CHECK (join->choices[2] == std::pair<std::string, std::string> { "crossfade", "Crossfade" });
    REQUIRE (rowIn (inspected, "joinLength") != nullptr);
    CHECK (rowIn (inspected, "joinLength")->label == "crossfade length");

    //  A sequence is asked, manual and automatic; a timeline, a sampler and a time group are not.
    CHECK (appliesIn (model::inspect (*snapshot, manual.id), "join"));
    CHECK (appliesIn (model::inspect (*snapshot, automatic.id), "join"));

    for (const auto& id : { timeline.id, pads.id, clock.id })
    {
        INFO ("group " << id);
        const auto other = model::inspect (*snapshot, id);
        CHECK_FALSE (appliesIn (other, "join"));
        CHECK_FALSE (appliesIn (other, "joinLength"));
        CHECK_FALSE (appliesIn (other, "joinCurve"));
    }

    //  The length and the curve are a crossfade's: greyed under the other two.
    CHECK_FALSE (appliesIn (model::inspect (*snapshot, manual.id), "joinLength"));
    CHECK_FALSE (appliesIn (model::inspect (*snapshot, manual.id), "joinCurve"));

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + manual.id + "/join", "crossfade").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (2);

    CHECK (appliesIn (model::inspect (*snapshot, manual.id), "joinLength"));
    CHECK (appliesIn (model::inspect (*snapshot, manual.id), "joinCurve"));

    //  Two groups whose joins differ: one of them may be a crossfade, so both rows stay live.
    const auto both = model::inspectMany (*snapshot, { automatic.id, manual.id });
    CHECK (appliesIn (both, "joinLength"));
}

TEST_CASE ("client: a pool - its icon, its strip menu and what a press does to the clip before, asked of a pool alone (§168)")
{
    Rig rig;

    const std::string list = "7K2QM9X4";

    const auto pads = rig.document.createCue (list, 0, "group", "Pads", {}, { { "mode", "sampler" } });
    REQUIRE (pads.ok);
    const auto crowd = rig.document.createCue (pads.id, 0, "group", "Crowd", {}, { { "mode", "pool" } });
    REQUIRE (crowd.ok);
    REQUIRE (rig.document.createCue (crowd.id, 0, "media", "Cheer 1").ok);
    REQUIRE (rig.document.createCue (crowd.id, 1, "media", "Cheer 2").ok);
    const auto sequence = rig.document.createCue (list, 1, "group", "Act");
    REQUIRE (sequence.ok);

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);

    CHECK (model::iconFor ("group", "pool") == model::Icon::pool);
    CHECK (model::groupModeWord ("pool") == "pool");

    const auto pool = model::inspect (*snapshot, crowd.id);

    //  Its strip, a menu as a member's is, and what a press does to the clip before.
    REQUIRE (rowIn (pool, "strip") != nullptr);
    CHECK (rowIn (pool, "strip")->control == model::Control::stripRef);
    CHECK (appliesIn (pool, "strip"));
    CHECK (appliesIn (pool, "earlier"));

    /*  The order its clips play in and its seed; never a round's other
        questions, nor a bank's takeover - hidden on a pool, not greyed (the
        author, 2026-12-15). */
    CHECK (appliesIn (pool, "selection"));
    CHECK (appliesIn (pool, "seed"));

    for (const auto* name : { "advance", "play", "loops", "takeover" })
    {
        INFO ("row " << name);
        CHECK (rowIn (pool, name) == nullptr);
    }

    //  Before the order.
    const auto rows = namesUnder (pool, "what it does");
    const auto stripAt = positionOf (rows, "strip");
    REQUIRE (stripAt + 2 < rows.size());
    CHECK (rows[stripAt + 1] == "earlier");
    CHECK (rows[stripAt + 2] == "selection");

    //  Any other group: both greyed.
    for (const auto& other : { sequence.id, pads.id })
    {
        const auto inspected = model::inspect (*snapshot, other);
        INFO ("group " << other);
        CHECK_FALSE (appliesIn (inspected, "strip"));
        CHECK_FALSE (appliesIn (inspected, "earlier"));
    }
}

TEST_CASE ("client: a pool's inspector hides what a pool never uses, and every other group still greys it (§168)")
{
    /*  The author, 2026-12-15: "Hide them on a pool" - his exception to
        "greyed, never hidden", for pools alone. A pool shows what it is, its
        strip, what a press does to the clip before, its order and seed, its
        DCA, its rows in the list and its details; no "when", no round, no
        join, no time, no folds, and no Timeline door at its head. A sequence,
        a timeline and a bank keep every row, greyed where their mode does not
        ask it. */
    Rig rig;

    const std::string list = "7K2QM9X4";

    const auto pads = rig.document.createCue (list, 0, "group", "Pads", "PH000001", { { "mode", "sampler" } });
    REQUIRE (pads.ok);
    const auto crowd = rig.document.createCue (pads.id, 0, "group", "Crowd", "PH000002", { { "mode", "pool" } });
    REQUIRE (crowd.ok);
    REQUIRE (rig.document.createCue (crowd.id, 0, "media", "Cheer 1", "PH000003").ok);
    REQUIRE (rig.document.createCue (crowd.id, 1, "media", "Cheer 2", "PH000004").ok);
    const auto act = rig.document.createCue (list, 1, "group", "Act", "PH000005");
    REQUIRE (act.ok);
    const auto storm = rig.document.createCue (list, 2, "group", "Storm", "PH000006", { { "mode", "timeline" } });
    REQUIRE (storm.ok);

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);

    const auto pool = model::inspect (*snapshot, crowd.id);

    const std::vector<std::string> hidden { "preWait", "quantise", "postWait", "takeover", "timeSource", "advance",
                                            "join", "joinLength", "joinCurve", "lineUp", "play", "loops", "at",
                                            "chase", "folded", "headerFolded", "footerFolded" };

    for (const auto& name : hidden)
    {
        INFO ("hidden on a pool: " << name);
        CHECK (rowIn (pool, name) == nullptr);
    }

    //  No "when" block at all.
    CHECK (namesUnder (pool, "when").empty());

    //  What it is, its mode, its strip, earlier, order and seed, its DCA, its rows in the list.
    for (const auto* name : { "number", "name", "shortName", "colour", "notes", "flagged", "mode", "strip",
                              "earlier", "selection", "seed", "dca", "enabled", "preset" })
    {
        INFO ("shown on a pool: " << name);
        CHECK (rowIn (pool, name) != nullptr);
    }

    //  And its details, kept.
    CHECK_FALSE (pool.details.empty());

    //  No Timeline door at its head.
    CHECK (std::none_of (pool.panels.begin(), pool.panels.end(),
                         [] (const model::Field& door) { return door.name == "timeline"; }));

    /*  Every other group: the same rows there, greyed where the mode does not
        ask them, and its Timeline door. */
    for (const auto& other : { act.id, storm.id, pads.id })
    {
        const auto inspected = model::inspect (*snapshot, other);
        INFO ("group " << other);

        for (const auto* name : { "preWait", "postWait", "advance", "join", "lineUp", "play", "loops", "takeover",
                                  "timeSource", "strip", "earlier" })
        {
            INFO ("row " << name);
            CHECK (rowIn (inspected, name) != nullptr);
        }

        CHECK (std::any_of (inspected.panels.begin(), inspected.panels.end(),
                            [] (const model::Field& door) { return door.name == "timeline"; }));
    }

    CHECK_FALSE (appliesIn (model::inspect (*snapshot, act.id), "strip"));
    CHECK_FALSE (appliesIn (model::inspect (*snapshot, act.id), "lineUp"));
    CHECK_FALSE (appliesIn (model::inspect (*snapshot, storm.id), "join"));

    //  An open timeline does not follow a pick onto a pool, and still fits any other group.
    CHECK_FALSE (model::panelFits (*snapshot, model::Subject::Kind::timeline, crowd.id));
    CHECK (model::panelFits (*snapshot, model::Subject::Kind::timeline, act.id));
    CHECK (model::panelFits (*snapshot, model::Subject::Kind::timeline, pads.id));
}

TEST_CASE ("client: a clip dropped on the middle of another clip of its bank, or of a pool, pools them; the bands round it still reorder (§168)")
{
    /*  The author, 2026-12-15: "Pool them". A bank holding Door, Gun and a
        pool of two cheers; a second bank with Rain; a sequence with Memo. The
        middle band of a row is the pool drop, the bands above and below are
        "after" as they always were. */
    Rig rig;

    const std::string list = "7K2QM9X4";

    const auto pads = rig.document.createCue (list, 0, "group", "Pads", "PD000001", { { "mode", "sampler" } });
    REQUIRE (pads.ok);
    const auto door = rig.document.createCue (pads.id, 0, "media", "Door", "PD000002");
    REQUIRE (door.ok);
    const auto gun = rig.document.createCue (pads.id, 1, "media", "Gun", "PD000003");
    REQUIRE (gun.ok);
    const auto cheers = rig.document.createCue (pads.id, 2, "group", "Cheers", "PD000004", { { "mode", "pool" } });
    REQUIRE (cheers.ok);
    const auto one = rig.document.createCue (cheers.id, 0, "media", "Cheer 1", "PD000005");
    REQUIRE (one.ok);
    const auto two = rig.document.createCue (cheers.id, 1, "media", "Cheer 2", "PD000006");
    REQUIRE (two.ok);
    const auto other = rig.document.createCue (list, 1, "group", "More pads", "PD000007", { { "mode", "sampler" } });
    REQUIRE (other.ok);
    const auto rain = rig.document.createCue (other.id, 0, "media", "Rain", "PD000008");
    REQUIRE (rain.ok);
    const auto act = rig.document.createCue (list, 2, "group", "Act", "PD000009");
    REQUIRE (act.ok);
    const auto memo = rig.document.createCue (act.id, 0, "memo", "Memo", "PD00000A");
    REQUIRE (memo.ok);

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);

    model::ShowModel show;
    REQUIRE (show.refresh (*snapshot, list));

    const auto& rows = show.rows();

    const auto at = [&show] (const std::string& id)
    {
        const auto found = show.indexOf (id);
        REQUIRE (found >= 0);
        return static_cast<std::size_t> (found);
    };

    const auto drop = [&] (const std::string& dragged, const std::string& over, double fraction)
    {
        return model::dropAtDepth (rows, at (over), rows[at (dragged)], fraction, rows[at (over)].depth);
    };

    //  Door on the middle of Gun: a new pool in Gun's place, said and toned as one.
    const auto onGun = drop (door.id, gun.id, 0.5);
    CHECK (onGun.kind == model::DropKind::pool);
    CHECK (onGun.cueId == gun.id);
    CHECK (model::dropTone (onGun.kind) == "drop-pool");
    CHECK (model::describe (onGun, model::groupNamedBy (onGun, rows[at (gun.id)], rows), false)
             == "pool it with Gun: a new pool in its place, on its strip");

    //  Above and below the middle: after, as before.
    CHECK (drop (door.id, gun.id, 0.1).kind == model::DropKind::after);
    CHECK (drop (door.id, gun.id, 0.9).kind == model::DropKind::after);

    //  On a pool's middle: into it by `cue.pool`, not an `object.move` into a group.
    const auto onPool = drop (door.id, cheers.id, 0.5);
    CHECK (onPool.kind == model::DropKind::pool);
    CHECK (onPool.cueId == cheers.id);
    CHECK (model::describe (onPool, model::groupNamedBy (onPool, rows[at (cheers.id)], rows), false)
             == "into the pool Cheers");

    //  On a clip inside a pool: the pool is what the drop names, and what is said.
    const auto onCheer = drop (gun.id, two.id, 0.5);
    CHECK (onCheer.kind == model::DropKind::pool);
    CHECK (onCheer.cueId == cheers.id);
    CHECK (model::describe (onCheer, model::groupNamedBy (onCheer, rows[at (two.id)], rows), false)
             == "into the pool Cheers");

    //  A pool's clip onto a clip of the bank: it leaves its pool for a new one.
    const auto outAndIn = drop (one.id, door.id, 0.5);
    CHECK (outAndIn.kind == model::DropKind::pool);
    CHECK (outAndIn.cueId == door.id);

    //  A clip onto a clip of its own pool: reordered there, as before.
    CHECK (drop (one.id, two.id, 0.5).kind == model::DropKind::after);

    //  Another bank's clip: no pool - moved after, as a drop between rows of that bank always was.
    CHECK (drop (rain.id, gun.id, 0.5).kind != model::DropKind::pool);

    //  A pool dragged onto a clip is never put in a pool (BQS): its middle answers as before.
    CHECK (drop (cheers.id, gun.id, 0.5).kind != model::DropKind::pool);

    //  A memo onto a clip, and a clip onto a memo: nothing of a pool.
    CHECK (drop (memo.id, gun.id, 0.5).kind != model::DropKind::pool);
    CHECK (drop (gun.id, memo.id, 0.5).kind != model::DropKind::pool);

    //  The words a pool drop is refused with while several are picked.
    CHECK (model::poolOneAtATime (3) == "one clip is pooled at a time, and 3 are picked: pick the one to pool");
}

TEST_CASE ("client: a timeline's line-up - a switch after the join, asked of a timeline and greyed on every other group (§140)")
{
    Rig rig;

    const std::string list = "7K2QM9X4";

    const auto sequence = rig.document.createCue (list, 0, "group", "Act");
    const auto timeline = rig.document.createCue (list, 1, "group", "Storm", {}, { { "mode", "timeline" } });
    const auto pads = rig.document.createCue (list, 2, "group", "Pads", {}, { { "mode", "sampler" } });
    const auto clock = rig.document.createCue (list, 3, "group", "Clock", {}, { { "mode", "time" } });

    for (const auto* made : { &sequence, &timeline, &pads, &clock })
        REQUIRE (made->ok);

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);

    //  After the join's three rows, before how a round is drawn.
    const auto rows = namesUnder (model::inspect (*snapshot, timeline.id), "what it does");
    const auto curveAt = positionOf (rows, "joinCurve");
    REQUIRE (curveAt + 1 < rows.size());
    CHECK (rows[curveAt + 1] == "lineUp");

    //  A switch, off, that writes the group's own row.
    const auto inspected = model::inspect (*snapshot, timeline.id);
    const auto* lineUp = rowIn (inspected, "lineUp");
    REQUIRE (lineUp != nullptr);
    CHECK (lineUp->boolean);
    CHECK (lineUp->writable);
    CHECK (lineUp->value == "false");
    CHECK (lineUp->label == "line up plugin delays");
    CHECK (lineUp->address == "/godot/cue/" + timeline.id + "/lineUp");

    //  A timeline is asked; a sequence, a sampler and a time group are not.
    CHECK (appliesIn (inspected, "lineUp"));

    for (const auto& id : { sequence.id, pads.id, clock.id })
    {
        INFO ("group " << id);
        CHECK_FALSE (appliesIn (model::inspect (*snapshot, id), "lineUp"));
    }

    //  Two groups, one of them a timeline: the row stays live.
    CHECK (appliesIn (model::inspectMany (*snapshot, { sequence.id, timeline.id }), "lineUp"));
}

TEST_CASE ("client: a sound's range wraps - asked of a sound with ranges, its length a crossfade's (§69, AOJ)")
{
    Rig rig;

    const std::string list = "7K2QM9X4";
    const auto plain = rig.document.createCue (list, 0, "media", "Plain");
    const auto looped = rig.document.createCue (list, 1, "media", "Looped");
    REQUIRE (plain.ok);
    REQUIRE (looped.ok);
    REQUIRE (rig.document.createRange (looped.id, 0.0, 2.0).ok);

    rig.parameters.markStale();
    auto snapshot = rig.publish (1);

    const auto inspected = model::inspect (*snapshot, looped.id);
    const auto* wraps = rowIn (inspected, "rangeJoin");
    REQUIRE (wraps != nullptr);
    CHECK (wraps->label == "range wraps");
    CHECK (wraps->value == "gapless");
    REQUIRE (wraps->choices.size() == 2u);
    CHECK (wraps->choices[1] == std::pair<std::string, std::string> { "crossfade", "Crossfade" });

    CHECK (appliesIn (model::inspect (*snapshot, looped.id), "rangeJoin"));
    CHECK_FALSE (appliesIn (model::inspect (*snapshot, looped.id), "rangeJoinLength"));
    CHECK_FALSE (appliesIn (model::inspect (*snapshot, plain.id), "rangeJoin"));

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + looped.id + "/rangeJoin", "crossfade").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (2);
    CHECK (appliesIn (model::inspect (*snapshot, looped.id), "rangeJoinLength"));
}
TEST_CASE ("client: a cue's delay - after its speed, None, Sound or Picture, the amount greyed while nothing is held back, a locked sound's its movie's (§70)")
{
    Rig rig;

    const std::string list = "7K2QM9X4";

    const auto sound = rig.document.createCue (list, 0, "media", "Rain");
    const auto movie = rig.document.createCue (list, 1, "video", "Film", {}, { { "source", "movie" } });
    const auto locked = rig.document.createCue (list, 2, "media", "Film sound");

    for (const auto* made : { &sound, &movie, &locked })
        REQUIRE (made->ok);

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + locked.id + "/lockedTo", movie.id).ok);

    rig.parameters.markStale();
    auto snapshot = rig.publish (1);

    const auto allNames = [] (const model::Inspection& inspection)
    {
        std::vector<std::string> names;

        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
                names.push_back (field.name);

        return names;
    };

    //  After its speed: a sound's after its speed mode and its tempo switch (§123), a movie's after its speed.
    const auto soundRows = allNames (model::inspect (*snapshot, sound.id));
    REQUIRE (positionOf (soundRows, "followTempo") + 2 < soundRows.size());
    CHECK (soundRows[positionOf (soundRows, "rateMode") + 1] == "followTempo");
    CHECK (soundRows[positionOf (soundRows, "followTempo") + 1] == "delay");
    CHECK (soundRows[positionOf (soundRows, "followTempo") + 2] == "delayBy");

    const auto movieRows = allNames (model::inspect (*snapshot, movie.id));
    REQUIRE (positionOf (movieRows, "rate") + 2 < movieRows.size());
    CHECK (movieRows[positionOf (movieRows, "rate") + 1] == "delay");
    CHECK (movieRows[positionOf (movieRows, "rate") + 2] == "delayBy");

    //  The menu's words over the stored ones; a sound has no picture to hold back.
    const auto inspectedSound = model::inspect (*snapshot, sound.id);
    const auto* soundDelay = rowIn (inspectedSound, "delay");
    REQUIRE (soundDelay != nullptr);
    CHECK (soundDelay->value == "none");
    REQUIRE (soundDelay->choices.size() == 2u);
    CHECK (soundDelay->choices[0] == std::pair<std::string, std::string> { "none", "None" });
    CHECK (soundDelay->choices[1] == std::pair<std::string, std::string> { "sound", "Sound" });
    REQUIRE (rowIn (inspectedSound, "delayBy") != nullptr);
    CHECK (rowIn (inspectedSound, "delayBy")->label == "delay by");

    const auto inspectedMovie = model::inspect (*snapshot, movie.id);
    const auto* movieDelay = rowIn (inspectedMovie, "delay");
    REQUIRE (movieDelay != nullptr);
    REQUIRE (movieDelay->choices.size() == 3u);
    CHECK (movieDelay->choices[2] == std::pair<std::string, std::string> { "picture", "Picture" });

    //  The amount greyed while nothing is held back, live once something is.
    CHECK_FALSE (appliesIn (inspectedSound, "delayBy"));
    CHECK_FALSE (appliesIn (inspectedMovie, "delayBy"));

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie.id + "/delay", "picture").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (2);

    CHECK (appliesIn (model::inspect (*snapshot, movie.id), "delayBy"));

    //  Two cues whose choices differ: one of them holds something back, so the amount stays live.
    CHECK (appliesIn (model::inspectMany (*snapshot, { sound.id, movie.id }), "delayBy"));

    //  A locked sound's are its movie's: drawn, never typed into.
    const auto inspectedLocked = model::inspect (*snapshot, locked.id);
    REQUIRE (rowIn (inspectedLocked, "delay") != nullptr);
    CHECK_FALSE (rowIn (inspectedLocked, "delay")->writable);
    CHECK_FALSE (rowIn (inspectedLocked, "delayBy")->writable);
}

TEST_CASE ("client: a pool answers no to every question a group is asked, so GO, the walk and the horizon pass it by (§168, BQS)")
{
    /*  A pool lives inside a sampler group and is played by a hand on its
        strip. Whatever its `advance` reads - `manual` by default - it is not a
        sequence the pointer could walk into, not a scene a seek could move,
        and not a bank GO arms by itself. */
    for (const auto* advance : { "", "manual", "auto" })
    {
        const cue::GroupMode pool { "pool", advance };

        CHECK (cue::isPool (pool));
        CHECK_FALSE (cue::isSampler (pool));
        CHECK_FALSE (cue::isTimeGroup (pool));
        CHECK_FALSE (cue::armedUntilStopped (pool));
        CHECK_FALSE (cue::isTimeline (pool));
        CHECK_FALSE (cue::isSequence (pool));
        CHECK_FALSE (cue::isAutoSequence (pool));
        CHECK_FALSE (cue::pacedByMachine (pool));
        CHECK_FALSE (cue::isManual (pool));
    }

    CHECK_FALSE (cue::isPool ({ "sampler", "" }));
    CHECK_FALSE (cue::isPool ({ "", "" }));
}

TEST_CASE ("client: a time group asks the engine's questions - no icon of a sequence, no follow mark, no length, no words at a scrub (§60)")
{
    /*  The predicates the engine asks (cue/GroupMode.h) are the client's too.
        A time group whose `advance` reads `manual` - its default - or `auto`
        is neither a sequence nor a chain: its row draws its own icon (TG.10),
        no "each member follows" mark, the timeline panel cannot know its
        length, and a drag on its run is not said to be a manual sequence's. */
    CHECK (model::iconFor ("group", "time") == model::Icon::timeGroup);
    CHECK (model::iconFor ("group", "sequence") == model::Icon::sequence);
    CHECK (model::iconFor ("group") == model::Icon::group);

    CHECK (cue::armedUntilStopped ({ "time", "manual" }));
    CHECK (cue::armedUntilStopped ({ "sampler", "auto" }));
    CHECK_FALSE (cue::isManual ({ "time", "manual" }));
    CHECK_FALSE (cue::pacedByMachine ({ "time", "auto" }));
    CHECK (cue::isManual ({ "", "" }));                         // the table's defaults, read raw
    CHECK (cue::pacedByMachine ({ "sequence", "auto" }));
    CHECK (cue::isAutoSequence ({ "", "auto" }));
    CHECK_FALSE (cue::isAutoSequence ({ "timeline", "auto" }));

    Rig rig;

    const auto listId = rig.document.createList ("Sound").id;
    const auto clock = rig.document.createCue (listId, 0, "group", "Clock", {}, { { "mode", "time" } }).id;
    REQUIRE (! clock.empty());
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + clock + "/advance", "auto").ok);
    REQUIRE (rig.document.createCue (clock, 0, "media", "Rain").ok);

    rig.runs.create ("RVNC10C1", clock, "group");
    auto* run = rig.runs.find ("RVNC10C1");
    REQUIRE (run != nullptr);
    run->state = cue::runState::playing;
    run->phase = "members";

    const auto snapshot = rig.publish (1);

    for (const auto& row : model::readRuns (*snapshot))
        if (row.id == "RVNC10C1")
            CHECK (row.scrubRefusal.empty());

    CHECK_FALSE (model::readTimeline (*snapshot, clock).draggable);

    const auto follows = [] (const std::string& mode)
    {
        model::Row row;
        row.kind = "group";
        row.isGroup = true;
        row.mode = mode;
        row.advance = "auto";

        const auto marks = model::marksFor (row);
        return std::any_of (marks.begin(), marks.end(),
                            [] (const model::Mark& mark) { return mark.icon == model::Icon::follow; });
    };

    CHECK (follows ("sequence"));
    CHECK_FALSE (follows ("time"));
    CHECK_FALSE (follows ("sampler"));
    CHECK_FALSE (follows ("timeline"));
}

//==============================================================================
/*  PHASE 9a: A MEDIA CUE'S EQ, read back as the one value the voice is given,
    and drawn from the maths the voice plays. The rows are the document's; the
    reader turns nineteen of them into `audio::EqSettings`; the curve asks
    `audio/EqMath.h`, which CueEqTests pins to the sound. */
TEST_CASE ("client: a media cue's inserts are its own, a strip per insert it has, read and never worked out")
{
    /*  A CUE'S CHAIN IS ITS OWN (namespace draft 133, the author, 2026-11-18;
        it was decision AE's one strip per entry of the set, PR 9a.9): the
        strips are the inserts the cue has, in the set's order and numbered
        as the cue's own; an entry it has no insert for is another cue's and
        is not read. The value and the plugin's own text are the cue's nodes.
        The Plugins tab's two lists read beside it. */
    Rig rig ("first-sound");
    const std::string cue = "B3N8R5TW";

    rig.apply (1, "window", "plugin.create", { osc::Value::string ("Test gain"),
                                               osc::Value::string ("godot:test-gain"),
                                               osc::Value::string ("VST3"), osc::Value::string ("") });
    rig.apply (2, "window", "plugin.create", { osc::Value::string ("Verb"),
                                               osc::Value::string ("VST3-0badf00d-verb"),
                                               osc::Value::string ("VST3"), osc::Value::string ("C:/plugins/verb.vst3") });

    auto snapshot = rig.publish (3);
    const auto set = model::readPluginSet (*snapshot);
    REQUIRE (set.size() == 2u);
    CHECK (set[0].name == "Test gain");
    CHECK (set[0].identifier == "godot:test-gain");
    CHECK (set[0].state == "unloaded");
    CHECK (set[1].name == "Verb");
    CHECK (set[1].path == "C:/plugins/verb.vst3");
    const auto gainId = set[0].id;
    const auto verbId = set[1].id;

    //  Nothing of its own yet: a chain, and no strip - the set's two are not this cue's.
    auto reading = model::readFx (*snapshot, cue);
    REQUIRE (reading.present);
    CHECK (reading.ownChain);
    CHECK_FALSE (reading.canHide);
    CHECK (reading.notice.empty());
    CHECK (reading.strips.empty());

    //  The second of the set, on this cue: its first, and numbered so.
    rig.apply (4, "window", "fx.create", { osc::Value::string (cue), osc::Value::string (verbId) });
    snapshot = rig.publish (5);
    reading = model::readFx (*snapshot, cue);
    REQUIRE (reading.strips.size() == 1u);
    CHECK (reading.strips[0].pluginId == verbId);
    CHECK (reading.strips[0].index == 0);

    //  The catalogue is the tree's business; a rig with no store sees no parameters, honestly.
    CHECK (reading.strips[0].params.empty());

    /*  And the first of the set after it: drawn AFTER, in the cue's own
        order - the order its inserts were put on it - and never the set's
        (namespace draft 133, stage 4). */
    rig.apply (40, "window", "fx.create", { osc::Value::string (cue), osc::Value::string (gainId) });
    snapshot = rig.publish (41);
    reading = model::readFx (*snapshot, cue);
    REQUIRE (reading.strips.size() == 2u);
    CHECK (reading.strips[0].pluginId == verbId);
    CHECK (reading.strips[0].index == 0);
    CHECK (reading.strips[0].present());
    CHECK (reading.strips[0].enabled);
    CHECK_FALSE (reading.strips[0].fxId.empty());
    CHECK (reading.strips[1].pluginId == gainId);
    CHECK (reading.strips[1].index == 1);

    const auto fxId = reading.strips[0].fxId;
    CHECK (model::fxAddress (fxId, "enabled") == "/godot/fx/" + fxId + "/enabled");
    CHECK (model::fxParameterAddress (fxId, 3) == "/godot/fx/" + fxId + "/p3");

    //  Switched out, it stays the cue's and stays drawn.
    rig.apply (42, "window", "node.set", { osc::Value::string ("/godot/fx/" + fxId + "/enabled"),
                                           osc::Value::boolean (false) });
    snapshot = rig.publish (43);
    reading = model::readFx (*snapshot, cue);
    REQUIRE (reading.strips.size() == 2u);
    CHECK (reading.strips[0].present());
    CHECK_FALSE (reading.strips[0].enabled);

    SUBCASE ("and Remove takes one off this cue: the other moves up, and its entry leaves the set")
    {
        const auto removal = gesture::removeFx (fxId);
        CHECK (removal.command == "fx.remove");
        rig.apply (44, "window", removal.command, removal.args);
        snapshot = rig.publish (45);
        reading = model::readFx (*snapshot, cue);
        REQUIRE (reading.strips.size() == 1u);
        CHECK (reading.strips[0].pluginId == gainId);
        CHECK (reading.strips[0].index == 0);
        CHECK (model::readPluginSet (*snapshot).size() == 1u);
    }

    SUBCASE ("and the arrows put one later in this cue's chain: the order it sounds in, and is drawn in")
    {
        const auto move = gesture::moveFx (fxId, 1);
        CHECK (move.command == "fx.move");
        rig.apply (44, "window", move.command, move.args);
        snapshot = rig.publish (45);
        reading = model::readFx (*snapshot, cue);
        REQUIRE (reading.strips.size() == 2u);
        CHECK (reading.strips[0].pluginId == gainId);
        CHECK (reading.strips[0].index == 0);
        CHECK (reading.strips[1].pluginId == verbId);
        CHECK (reading.strips[1].index == 1);
        CHECK (reading.strips[1].fxId == fxId);

        //  The set is as it was: the order is the cue's, not the show's.
        CHECK (model::readPluginSet (*snapshot)[0].id == gainId);
    }

    SUBCASE ("and the machine's known list reads beside the set, empty when no scan was run")
    {
        CHECK (model::readKnownPlugins (*snapshot).empty());
    }

    SUBCASE ("and the foot reads the chain, with the cue's own EQ as its first box")
    {
        /*  The author's chain (2026-09-25): file, EQ, the set, out. The FX
            subject fills the EQ's reading too, because the first box is the
            EQ's and its switch is `eqOn`; and it follows the pick, as the EQ
            does. An unloaded entry adds no latency - nothing is known yet. */
        const auto foot = model::readFoot (*snapshot, { model::Subject::Kind::fx, cue });
        CHECK (foot.fx.present);
        CHECK (foot.fx.ownChain);
        CHECK (foot.fx.strips.size() == 2u);
        CHECK (foot.eq.present);
        CHECK (foot.eq.settings.on);
        CHECK (foot.notice.empty());
        CHECK (foot.fx.strips[0].latencySamples == 0);
        CHECK (model::followsPick (model::Subject::Kind::fx));
    }

    SUBCASE ("and a cue that is not media has none, and says so")
    {
        Rig memo;
        const auto plain = memo.publish (1);
        const auto none = model::readFx (*plain, "B3N8R5TW");
        CHECK_FALSE (none.present);
        CHECK (none.notice.find ("audio") != std::string::npos);
    }

    SUBCASE ("and a cue with no plugin has a chain all the same: its EQ, and where the first one goes")
    {
        /*  It said "the show declares no plugins yet: Show settings, Plugins"
            while the set was the show's; a plugin is added at the chain's end
            now, and an empty chain needs no sentence to send anyone away. */
        Rig bare ("first-sound");
        const auto plain = bare.publish (1);
        const auto none = model::readFx (*plain, cue);
        CHECK (none.present);
        CHECK (none.canAdd);
        CHECK (none.strips.empty());
        CHECK (none.notice.empty());
    }
}

TEST_CASE ("client: a box in the chain says what became of its plugin, and what that does to this cue")
{
    /*  §4.8 in words: the state word the engine publishes, its sentence, and
        "this cue is silent" only where this cue has the insert in - a plugin
        that is not there is not a problem for a cue that does not use it
        (and it is silence, never dry: the author's decision of 2026-09-26,
        CU). And a latency is said in samples, or not at all. */
    model::FxStrip strip;
    strip.state = "loaded";
    CHECK (model::stateSentence (strip) == "loaded");
    CHECK (model::latencyWords (strip).empty());

    strip.state = "loading";
    CHECK (model::stateSentence (strip) == "loading...");

    strip.state = "unloaded";
    strip.problem = "added since the show opened; reload to load it";
    CHECK (model::stateSentence (strip) == "not loaded: added since the show opened; reload to load it");

    strip.state = "missing";
    strip.problem = "not on this machine";
    CHECK (model::stateSentence (strip) == "missing: not on this machine");

    strip.fxId = "FX7N0001";
    strip.enabled = true;
    CHECK (model::stateSentence (strip) == "missing: not on this machine - this cue is silent while it has it switched in");

    /*  NOT KEEPING UP (namespace draft 139, BHE): the engine's words while it
        lasts, and the count that is left once it is over. */
    {
        model::FxStrip slow;
        slow.state = "loaded";
        slow.late = "not keeping up: a buffer it answers late is silent";
        slow.lateBlocks = 12;
        CHECK (model::stateSentence (slow) == "loaded - not keeping up: a buffer it answers late is silent");

        slow.late.clear();
        CHECK (model::stateSentence (slow) == "loaded - 12 buffers late so far");

        slow.lateBlocks = 1;
        CHECK (model::stateSentence (slow) == "loaded - 1 buffer late so far");
    }

    strip.enabled = false;
    CHECK (model::stateSentence (strip) == "missing: not on this machine");

    strip.enabled = true;
    strip.state = "failed";
    strip.problem = "the plugin host process died; every voice using it is silent until it is back";
    CHECK (model::stateSentence (strip) == "failed: the plugin host process died; every voice using it is silent"
                                           " until it is back - this cue is silent until it is back");
    strip.enabled = false;

    strip.state.clear();
    strip.problem.clear();
    CHECK (model::stateSentence (strip) == "-");

    strip.latencySamples = 1;
    CHECK (model::latencyWords (strip) == "1 sample late while it is in");
    strip.latencySamples = 64;
    CHECK (model::latencyWords (strip) == "64 samples late while it is in");

    /*  AND WHY IT PLAYS THIS CUE DRY (2026-09-26), switched in and loaded. */
    strip.state = "loaded";
    strip.enabled = true;
    strip.dryWhy = "this cue is 2 channels wide here and the plugin takes 1: it plays dry";
    CHECK (model::stateSentence (strip) == "loaded - this cue is 2 channels wide here and the plugin takes 1: it plays dry");
}

TEST_CASE ("client: the chain says how wide the cue comes out through its inserts, and how late")
{
    model::FxReading reading;
    reading.fileChannels = 1;
    reading.chainChannels = 1;
    CHECK (model::chainWords (reading).empty());

    reading.chainChannels = 2;
    CHECK (model::chainWords (reading) == "Plays as stereo through its inserts.");

    reading.insertLatency = 1024;
    reading.sampleRate = 48000;
    CHECK (model::chainWords (reading) == "Plays as stereo through its inserts, 21 ms late through its inserts.");

    reading.chainChannels = 1;
    CHECK (model::chainWords (reading) == "Sounds 21 ms late through its inserts.");
}

TEST_CASE ("client: a media cue's EQ is read back as the value the voice gets, and drawn from the same maths")
{
    Rig rig ("first-sound");
    const std::string cue = "B3N8R5TW";

    rig.apply (1, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/eqB2Gain"),
                                          osc::Value::float64 (6.0) });
    rig.apply (2, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/eqHpf"),
                                          osc::Value::boolean (true) });
    rig.apply (3, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/eqB1Shape"),
                                          osc::Value::string ("lowShelf") });

    const auto snapshot = rig.publish (4);
    const auto eq = model::readEq (*snapshot, cue);

    REQUIRE (eq.present);
    CHECK (eq.notice.empty());
    CHECK (eq.settings.on);
    CHECK (eq.settings.hpf);
    CHECK_FALSE (eq.settings.lpf);
    CHECK (eq.settings.hpfFreq == doctest::Approx (80.0f));               // the table's default
    CHECK (eq.settings.band[1].gain == doctest::Approx (6.0f));
    CHECK (eq.settings.band[1].freq == doctest::Approx (500.0f));         // untouched, the default
    CHECK (eq.settings.band[0].shape == audio::EqSettings::Shape::lowShelf);
    CHECK (eq.settings.band[3].shape == audio::EqSettings::Shape::peak);
    CHECK_FALSE (eq.settings.isIdentity());

    /*  THE PICTURE IS THE MATHS: the drawn point nearest the band's centre
        reads the band's gain, the axis runs twenty to twenty thousand, and a
        flat EQ draws nought everywhere. */
    const auto curve = model::eqCurve (eq.settings, 48000.0, 241);
    REQUIRE (curve.size() == 241u);
    CHECK (curve.front().frequency == doctest::Approx (20.0));
    CHECK (curve.back().frequency == doctest::Approx (20000.0));

    auto nearest = curve.front();

    for (const auto& point : curve)
        if (std::abs (point.frequency - 500.0) < std::abs (nearest.frequency - 500.0))
            nearest = point;

    CHECK (nearest.db == doctest::Approx (6.0).epsilon (0.05));

    for (const auto& point : model::eqCurve (audio::EqSettings::flat(), 48000.0, 50))
        CHECK (point.db == doctest::Approx (0.0));

    //  The spellings the panel writes are the table's.
    CHECK (model::eqBandRow (1, "Gain") == "eqB2Gain");
    CHECK (model::eqAddress (cue, "eqHpf") == "/godot/cue/" + cue + "/eqHpf");
    CHECK (model::eqShapeFor ("highShelf") == audio::EqSettings::Shape::highShelf);
    CHECK (std::string (model::eqShapeWord (audio::EqSettings::Shape::lowShelf)) == "lowShelf");

    SUBCASE ("and a band switched off reads off, its gain kept, and draws flat")
    {
        /*  eqB<n>On (author, 2026-09-25): the press of a gain rotary. */
        CHECK (eq.settings.band[1].on);

        rig.apply (5, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/eqB2On"),
                                              osc::Value::boolean (false) });
        const auto off = model::readEq (*rig.publish (6), cue);

        CHECK_FALSE (off.settings.band[1].on);
        CHECK (off.settings.band[1].gain == doctest::Approx (6.0f));
        CHECK (off.settings.band[0].on);

        auto middle = model::eqCurve (off.settings, 48000.0, 241).front();

        for (const auto& point : model::eqCurve (off.settings, 48000.0, 241))
            if (std::abs (point.frequency - 500.0) < std::abs (middle.frequency - 500.0))
                middle = point;

        CHECK (middle.db == doctest::Approx (0.0).epsilon (0.05));
    }

    SUBCASE ("and a cue that is not media has none, and says so")
    {
        Rig memo;
        const auto plain = memo.publish (1);
        const auto none = model::readEq (*plain, "B3N8R5TW");

        CHECK_FALSE (none.present);
        CHECK (none.notice.find ("audio") != std::string::npos);
    }
}

//==============================================================================
TEST_CASE ("client: closing two fingers narrows a band, on every road a pinch takes")
{
    /*  The author, 2026-09-25: "EQ peak gesture to narrow the band (higher
        Q) is inverted. Pinch widens and this feels reversed." A higher Q is
        a narrower band, as the row itself says. */

    //  Two fingers: half the distance, twice the Q; twice the distance, half.
    CHECK (model::pinchedQ (1.0, 60.0, 30.0) == doctest::Approx (2.0));
    CHECK (model::pinchedQ (1.0, 60.0, 120.0) == doctest::Approx (0.5));

    //  Within the rows' range, and a distance of nothing changes nothing.
    CHECK (model::pinchedQ (4.0, 100.0, 1.0) == doctest::Approx (model::eqQHighest));
    CHECK (model::pinchedQ (0.2, 1.0, 100.0) == doctest::Approx (model::eqQLowest));
    CHECK (model::pinchedQ (0.7, 0.0, 30.0) == doctest::Approx (0.7));

    //  A trackpad's magnify: fingers closing are a scale under one, and narrow it.
    CHECK (model::magnifiedQ (1.0, 0.5) == doctest::Approx (2.0));
    CHECK (model::magnifiedQ (1.0, 2.0) == doctest::Approx (0.5));

    /*  THE WHEEL: up narrows, as a knob turned up. A Windows touchpad's pinch
        comes as the wheel with ctrl, spreading as up - and so widens. */
    const auto click = 0.25;
    CHECK (model::turnedQ (1.0, click, false, false) > 1.2);
    CHECK (model::turnedQ (1.0, -click, false, false) < 1.0 / 1.2);
    CHECK (model::turnedQ (1.0, click, true, false) < 1.0);
    CHECK (model::turnedQ (1.0, -click, true, false) > 1.0);

    //  Shift is the fine step - 1.01 a tenth of a unit, not 1.1 - and a long turn stops at the top.
    CHECK (model::turnedQ (1.0, click, false, true) == doctest::Approx (1.025188).epsilon (1e-5));
    CHECK (model::turnedQ (9.9, 10.0, false, false) == doctest::Approx (model::eqQHighest));
}

TEST_CASE ("client: a panel the window opens asks the surfaces for its page, and surface.page says which (170)")
{
    /*  The author, 2026-12-19: "selecting the EQ panel for instance would
        immediately show the rotaries in this mode with the corresponding LED
        lit. Pressing the * button reverts the rotaries and displays to their
        basic mode" (BSW). Until then it went one way only, the surface's page
        opening the window's panel. */
    using Kind = model::Subject::Kind;
    const std::string cue = "B3N8R5TW";

    CHECK (model::pageForFoot ({ Kind::eq, cue }) == "eq");
    CHECK (model::pageForFoot ({ Kind::dyn, cue }) == "dyn");
    CHECK (model::pageForFoot ({ Kind::sends, cue }) == "send");
    CHECK (model::pageForFoot ({ Kind::fx, cue }) == "fx");
    CHECK (model::pageForFoot ({ Kind::take, cue }) == "loop");

    //  A panel no page turns, a panel shut, a panel on nothing: no page asked.
    CHECK (model::pageForFoot ({ Kind::waveform, cue }).empty());
    CHECK (model::pageForFoot ({ Kind::fade, cue }).empty());
    CHECK (model::pageForFoot ({}).empty());
    CHECK (model::pageForFoot ({ Kind::eq, "" }).empty());

    //  Each word the panels give round-trips: the surfaces' page for it opens that panel again.
    for (const auto kind : { Kind::eq, Kind::dyn, Kind::sends, Kind::fx, Kind::take })
        CHECK (model::footForSurface (true, model::pageForFoot ({ kind, cue }), cue) == model::Subject { kind, cue });

    /*  FROM ONE PANEL TO ANOTHER (namespace draft 193, BXH; the author,
        2026-12-25: "on exit or if going to the waveform without automation
        engaged it doesn't switch back to the sampler+dca+binding mode"): the
        new panel's page; the surface's own when the new one has none and
        the one left had; nothing between two panels no page turns. */
    const auto wordOf = [&cue] (Kind kind) { return model::pageForFoot ({ kind, kind == Kind::none ? std::string {} : cue }); };

    CHECK (model::pageAskForFoot (wordOf (Kind::waveform), wordOf (Kind::eq)) == "eq");
    CHECK (model::pageAskForFoot (wordOf (Kind::eq), wordOf (Kind::dyn)) == "dyn");
    CHECK (model::pageAskForFoot (wordOf (Kind::eq), wordOf (Kind::none)) == "show");
    CHECK (model::pageAskForFoot (wordOf (Kind::sends), wordOf (Kind::waveform)) == "show");
    CHECK (model::pageAskForFoot (wordOf (Kind::fx), wordOf (Kind::fade)) == "show");
    CHECK (model::pageAskForFoot (wordOf (Kind::waveform), wordOf (Kind::fade)).empty());
    CHECK (model::pageAskForFoot (wordOf (Kind::waveform), wordOf (Kind::none)).empty());
    CHECK (model::pageAskForFoot (wordOf (Kind::none), wordOf (Kind::waveform)).empty());

    //  THE COMMAND: a page by its word, kept as an ask; pan and width, and words that are no page, refused.
    Rig rig ("first-sound");
    surface::SurfaceTable surfaces;
    rig.parameters.setSurfaces (&surfaces);
    surface::registerSurfaceCommands (rig.engine.commands(), rig.document, surfaces);

    CHECK (rig.apply (1, "window", "surface.page", { osc::Value::string ("eq") }).applied == 1);
    CHECK (surfaces.pageAsked().word == "eq");
    CHECK (surfaces.pageAsked().serial == 1);

    //  The same page asked again is a second ask.
    CHECK (rig.apply (2, "window", "surface.page", { osc::Value::string ("eq") }).applied == 1);
    CHECK (surfaces.pageAsked().serial == 2);

    for (const auto* word : { "pan", "width", "mixer", "" })
    {
        CAPTURE (word);
        CHECK (rig.apply (3, "window", "surface.page", { osc::Value::string (word) }).rejected == 1);
    }

    CHECK (surfaces.pageAsked().serial == 2);
    CHECK (rig.apply (4, "window", "surface.page", { osc::Value::string ("show") }).applied == 1);
    CHECK (surfaces.pageAsked().word == "show");
}

TEST_CASE ("client: a surface's page holds the foot on the aimed cue from the press that puts it up")
{
    /*  The author, 2026-09-25: "When adjusting either EQ or send levels
        display the footer on screen." And 2026-10-05: "Pressing the Eq toggle
        on the controller does switch the rotaries to EQ, but it should open
        also the EQ footer for the selected channel for visualisation" - the
        page up is enough, before any turn (namespace draft §30.5). */
    Rig rig ("first-sound");
    surface::SurfaceTable surfaces;
    rig.parameters.setSurfaces (&surfaces);
    surface::registerSurfaceCommands (rig.engine.commands(), rig.document, surfaces);

    REQUIRE (rig.apply (1, "cli", "surface.create", { osc::Value::string ("d700") }).applied == 1);
    const auto surfaceId = model::text (*rig.publish (2), "/godot/surface/order");
    REQUIRE_FALSE (surfaceId.empty());

    const std::string cue = "B3N8R5TW";
    REQUIRE (rig.apply (3, "cli", "surface.aim", { osc::Value::string (cue) }).applied == 1);

    //  Nothing up: no page, and the foot is the window's own.
    auto page = model::readSurfacePage (*rig.publish (4));
    CHECK_FALSE (page.up);
    CHECK (page.aim == cue);
    CHECK_FALSE (model::footForSurface (page.up, page.word, page.aim).isOpen());

    //  An EQ page up, not yet turned: the aimed cue's EQ panel already.
    surfaces.setPage (surfaceId, { "eq", 0, 2, "", 0 });
    page = model::readSurfacePage (*rig.publish (5));
    CHECK (page.up);
    CHECK (page.word == "eq");
    CHECK (page.count == 2);
    CHECK (page.edited.empty());
    CHECK (model::footForSurface (page.up, page.word, page.aim)
             == model::Subject { model::Subject::Kind::eq, cue });

    //  Turned: still the EQ panel, and the band the rotary is on.
    surfaces.setPage (surfaceId, { "eq", 0, 2, "/godot/cue/" + cue + "/eqB3Gain", 0 });
    page = model::readSurfacePage (*rig.publish (6));
    CHECK (model::footForSurface (page.up, page.word, page.aim)
             == model::Subject { model::Subject::Kind::eq, cue });
    CHECK (model::eqHandleForAddress (cue, page.edited) == 2);
    CHECK (model::eqHandleForAddress (cue, "/godot/cue/" + cue + "/eqHpfFreq") == 4);
    CHECK (model::eqHandleForAddress (cue, "/godot/cue/" + cue + "/eqLpf") == 5);
    CHECK (model::eqHandleForAddress (cue, "/godot/cue/" + cue + "/eqOn") == -1);
    CHECK (model::eqHandleForAddress (cue, "/godot/cue/OTHERCUE/eqB1Gain") == -1);

    //  A Send page, the moment it is up: the send mixer.
    surfaces.setPage (surfaceId, { "send", 0, 1, "", 0 });
    page = model::readSurfacePage (*rig.publish (7));
    CHECK (model::footForSurface (page.up, page.word, page.aim)
             == model::Subject { model::Subject::Kind::sends, cue });

    //  An FX page (2026-09-26), the moment it is up: the cue's chain.
    surfaces.setPage (surfaceId, { "fx", 1, 3, "", 0 });
    page = model::readSurfacePage (*rig.publish (8));
    CHECK (page.word == "fx");
    CHECK (model::footForSurface (page.up, page.word, page.aim)
             == model::Subject { model::Subject::Kind::fx, cue });

    //  A Loop page (Phase 9c), the moment it is up: the take it rides.
    surfaces.setPage (surfaceId, { "loop", 0, 1, "", 0 });
    page = model::readSurfacePage (*rig.publish (9));
    CHECK (page.word == "loop");
    CHECK (model::footForSurface (page.up, page.word, page.aim)
             == model::Subject { model::Subject::Kind::take, cue });

    //  The Dynamics page (namespace draft §141, BIA), the moment it is up: the stage at the foot.
    surfaces.setPage (surfaceId, { "dyn", 0, 1, "", 0 });
    page = model::readSurfacePage (*rig.publish (10));
    CHECK (page.up);
    CHECK (model::footForSurface (page.up, page.word, page.aim)
             == model::Subject { model::Subject::Kind::dyn, cue });

    /*  THE PAGE DOWN, the foot the window's own again (the window puts back
        what it showed, Client.cpp); and with the aim let go there is no cue
        for a page to be of. */
    surfaces.setPage (surfaceId, { "show", 0, 1, "", 0 });
    page = model::readSurfacePage (*rig.publish (11));
    CHECK_FALSE (page.up);
    CHECK_FALSE (model::footForSurface (page.up, page.word, page.aim).isOpen());
    CHECK_FALSE (model::footForSurface (true, "eq", "").isOpen());

    /*  WHILE THE FADERS ARE FLIPPED the EQ's and the dynamics' pages are the
        automation's and leave the foot where it is - on the waveform, where
        the RECs are (namespace draft 169); a Send page still holds it, and
        flipped back the EQ page holds it again. */
    CHECK_FALSE (model::footForSurface (true, "eq", "CUE00001", "CUE00001").isOpen());
    CHECK_FALSE (model::footForSurface (true, "dyn", "CUE00001", "CUE00001").isOpen());
    CHECK (model::footForSurface (true, "send", "CUE00001", "CUE00001").isOpen());
    CHECK (model::footForSurface (true, "eq", "CUE00001", "").isOpen());
}

TEST_CASE ("client: the foot follows the surface a hand moved last, and the window's hand lets it go (§101)")
{
    /*  The author, 2026-10-22: "Pressing the toggles on the Streamdeck or the
        Surface to assign EQ, Sends and so on should release when another
        device or the main UI. If the device would get disconnected when the
        Eq panel is selected then we wouldn't be able to exit the foot panel
        selected on the device." */
    Rig rig ("first-sound");
    surface::SurfaceTable surfaces;
    rig.parameters.setSurfaces (&surfaces);
    surface::registerSurfaceCommands (rig.engine.commands(), rig.document, surfaces);

    REQUIRE (rig.apply (1, "cli", "surface.create", { osc::Value::string ("d700") }).applied == 1);
    REQUIRE (rig.apply (2, "cli", "surface.create", { osc::Value::string ("streamDeck") }).applied == 1);
    const auto order = model::text (*rig.publish (3), "/godot/surface/order");
    const auto d700 = order.substr (0, order.find (' '));
    const auto deck = order.substr (order.find (' ') + 1);
    REQUIRE_FALSE (d700.empty());
    REQUIRE (deck != d700);

    const std::string cue = "B3N8R5TW";
    REQUIRE (rig.apply (4, "cli", "surface.aim", { osc::Value::string (cue) }).applied == 1);

    model::SurfaceHold hold;
    std::int64_t tick = 5;
    const auto look = [&] (bool windowMoved)
    {
        return model::followSurfaces (hold, model::readSurfacePages (*rig.publish (tick++)), windowMoved);
    };

    const auto pages = model::readSurfacePages (*rig.publish (tick++));
    REQUIRE (pages.size() == 2);
    CHECK (pages[0].surface == d700);
    CHECK (pages[1].surface == deck);

    //  A Stream Deck+ plugged in with its dials on the Send page: no hand, no hold.
    CHECK_FALSE (look (false).up);
    surfaces.setPage (deck, { "send", 0, 1, "", 0 });
    CHECK_FALSE (look (false).up);
    CHECK (hold.surface.empty());

    //  The D700's EQ key: its page holds the foot.
    surfaces.setPage (d700, { "eq", 0, 2, "", 1 });
    auto page = look (false);
    CHECK (page.up);
    CHECK (page.surface == d700);
    CHECK (model::footForSurface (page.up, page.word, page.aim) == model::Subject { model::Subject::Kind::eq, cue });

    //  A dial on the deck: the deck's Send page now - the last hand wins.
    surfaces.setPage (deck, { "send", 0, 1, "/godot/cue/" + cue + "/sends", 1 });
    page = look (false);
    CHECK (page.surface == deck);
    CHECK (model::footForSurface (page.up, page.word, page.aim) == model::Subject { model::Subject::Kind::sends, cue });

    //  The window's hand on the foot: nobody holds it, though both pages are up.
    page = look (true);
    CHECK_FALSE (page.up);
    CHECK (hold.surface.empty());
    CHECK_FALSE (look (false).up);

    //  Until a surface moves again - the same rotary turned again will do.
    surfaces.setPage (d700, { "eq", 0, 2, "/godot/cue/" + cue + "/eqB1Gain", 2 });
    CHECK (look (false).surface == d700);
    surfaces.setPage (d700, { "eq", 0, 2, "/godot/cue/" + cue + "/eqB1Gain", 3 });
    CHECK (look (false).surface == d700);

    /*  THE HOLDER'S PAGE DOWN lets go, and the deck still up does not take
        the foot for having moved nothing since. */
    surfaces.setPage (d700, { "show", 0, 1, "", 4 });
    CHECK_FALSE (look (false).up);

    /*  A DECK UNPLUGGED shows no page, so there is nothing left to hold; one
        plugged in again starts its count from nought, which is no hand. */
    surfaces.setPage (deck, { "eq", 0, 4, "", 2 });
    CHECK (look (false).surface == deck);
    surfaces.setPage (deck, { "show", 0, 1, "", 0 });
    CHECK_FALSE (look (false).up);
    surfaces.setPage (deck, { "eq", 0, 4, "", 0 });
    CHECK_FALSE (look (false).up);
    CHECK (hold.surface.empty());
}

TEST_CASE ("client: the wheel over a number turns it by the master dial's law")
{
    /*  Namespace draft §74, AQP: the dial's own law, read off the field the
        way `surface.dial` reads it off the row. */
    const auto field = [] (std::string tags, std::string unit, double low, double high)
    {
        model::Field made;
        made.address = "/godot/cue/CUE00001/x";
        made.name = "x";
        made.typeTags = std::move (tags);
        made.unit = std::move (unit);
        made.writable = true;
        made.hasMinimum = made.hasMaximum = true;
        made.minimum = low;
        made.maximum = high;
        return made;
    };

    const auto turned = [] (const model::Field& f, double from, int steps, bool fine = false)
    {
        return model::wheelTurned (f, from, steps, fine).value_or ("nothing");
    };

    //  A time: a tenth of a second a notch under ten seconds, a second past it.
    const auto wait = field ("d", "s", 0.0, 3600.0);
    CHECK (turned (wait, 0.5, 1) == "0.6");
    CHECK (turned (wait, 12.0, 1) == "13");
    CHECK (turned (wait, 0.5, 1, true) == "0.51");

    //  A gain in half decibels; a level along the fader.
    const auto gain = field ("d", "dB", -24.0, 24.0);
    CHECK (turned (gain, 0.0, 1) == "0.5");
    const auto level = field ("d", "dB", -120.0, 12.0);
    CHECK (model::wheelTurned (level, -6.0, 1, false).has_value());
    CHECK (osc::parseDouble (turned (level, -6.0, 1)).value_or (-99.0) > -6.0);

    //  A whole number by one, Shift or not.
    const auto count = field ("i", "", 0.0, 10.0);
    CHECK (turned (count, 3.0, 2) == "5");
    CHECK (turned (count, 3.0, 1, true) == "4");

    //  At an end, nothing to send.
    CHECK_FALSE (model::wheelTurned (count, 10.0, 1, false).has_value());

    //  Not a number the dial takes: a word, a switch, a reading, the loop control.
    auto word = field ("s", "", 0.0, 0.0);
    CHECK_FALSE (model::wheelTurned (word, 1.0, 1, false).has_value());
    auto reading = wait;
    reading.writable = false;
    CHECK_FALSE (model::wheelTurned (reading, 1.0, 1, false).has_value());
    auto loops = count;
    loops.control = model::Control::loopCount;
    CHECK_FALSE (model::wheelTurned (loops, 1.0, 1, false).has_value());

    //  Notches: a quarter each, a touchpad's trickle carried, either way.
    float carried = 0.0f;
    CHECK (model::wheelNotches (0.25f, carried) == 1);
    CHECK (model::wheelNotches (0.1f, carried) == 0);
    CHECK (model::wheelNotches (0.15f, carried) == 1);
    CHECK (model::wheelNotches (-0.5f, carried) == -2);
    CHECK (model::wheelNotches (0.2499f, carried) == 1);
}

TEST_CASE ("client: a click on a number puts it on the master dial, and the window says what the dial turns")
{
    /*  The author, 2026-09-26: "Can selecting a parameter in the inspector or
        foot panel on-screen via mouse or touch assign it to the master rotary
        encoder on the D700?" - any click or touch, and it stays on that cue. */
    Rig rig ("first-sound");
    surface::SurfaceTable surfaces;
    rig.parameters.setSurfaces (&surfaces);
    surface::registerSurfaceCommands (rig.engine.commands(), rig.document, surfaces);

    const std::string cue = "B3N8R5TW";

    //  A show with no Mackie and no D700 has no dial, so a click sends nothing.
    CHECK_FALSE (model::hasMasterDial (*rig.publish (1)));

    REQUIRE (rig.apply (2, "cli", "surface.create", { osc::Value::string ("virtual") }).applied == 1);
    CHECK_FALSE (model::hasMasterDial (*rig.publish (3)));

    REQUIRE (rig.apply (4, "cli", "surface.create", { osc::Value::string ("d700") }).applied == 1);
    CHECK (model::hasMasterDial (*rig.publish (5)));

    /*  WHICH FIELDS A CLICK PUTS ON IT: a number a hand decides - not a name,
        a switch, a menu, or a reading. */
    const auto inspection = model::inspect (*rig.publish (6), cue);

    const auto fieldNamed = [&inspection] (const std::string& name) -> const model::Field*
    {
        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
                if (field.name == name)
                    return &field;

        for (const auto& field : inspection.details)
            if (field.name == name)
                return &field;

        return nullptr;
    };

    for (const auto* name : { "level", "preWait", "startOffset" })
    {
        INFO (std::string (name));
        const auto* field = fieldNamed (name);
        REQUIRE (field != nullptr);
        CHECK (model::mayDial (*field));
    }

    for (const auto* name : { "name", "enabled", "kind" })
    {
        INFO (std::string (name));
        const auto* field = fieldNamed (name);
        REQUIRE (field != nullptr);
        CHECK_FALSE (model::mayDial (*field));
    }

    //  Free, the window says nothing.
    CHECK (model::dialLine (*rig.publish (7)).empty());
    CHECK (model::readTransport (*rig.publish (7)).dial.empty());

    //  On the cue's level: its name, the row, the value and the unit.
    const auto level = fieldNamed ("level")->address;
    REQUIRE (rig.apply (8, "window", "surface.dial", { osc::Value::string (level) }).applied == 1);

    const auto snapshot = rig.publish (9);
    const auto name = model::text (*snapshot, "/godot/cue/" + cue + "/name");
    const auto line = model::dialLine (*snapshot);

    CHECK (line.rfind (name + ": level ", 0) == 0);
    CHECK (line.size() > 3);
    CHECK (line.substr (line.size() - 3) == " dB");
    CHECK (model::readTransport (*snapshot).dial == line);

    //  A row the inspector renames keeps the inspector's words.
    REQUIRE (rig.apply (10, "window", "surface.dial",
                        { osc::Value::string ("/godot/cue/" + cue + "/initialLevel") }).applied == 1);
    CHECK (model::dialLine (*rig.publish (11)).rfind (name + ": initial level ", 0) == 0);
}

TEST_CASE ("client: an insert's key is picked from what the show has, by name, and one naming what it has not got stays said (namespace draft 141)")
{
    /*  BHL: no key, this cue after its level, every named input, every aux -
        nothing made for a key. BHV: a key left naming what was deleted stays
        on the menu, said, so it never opens on nothing. */
    Rig rig ("first-sound");
    const std::string cue = "B3N8R5TW";

    REQUIRE (rig.apply (1, "window", "plugin.create", { osc::Value::string ("Test duck"),
                                                        osc::Value::string ("godot:test-duck"),
                                                        osc::Value::string ("VST3"), osc::Value::string ("") }).applied == 1);
    REQUIRE (rig.apply (2, "window", "input.create",
                        { osc::Value::int32 (1), osc::Value::int32 (-1), osc::Value::string ("KN000001") }).applied == 1);
    REQUIRE (rig.apply (3, "window", "node.set",
                        { osc::Value::string ("/godot/input/KN000001/name"), osc::Value::string ("Talkback") }).applied == 1);
    REQUIRE (rig.apply (4, "window", "aux.create",
                        { osc::Value::string ("stereo"), osc::Value::string ("KA000001") }).applied == 1);
    REQUIRE (rig.apply (5, "window", "node.set",
                        { osc::Value::string ("/godot/slot/KA000001/name"), osc::Value::string ("Duck bus") }).applied == 1);

    auto snapshot = rig.publish (5);
    const auto set = model::readPluginSet (*snapshot);
    REQUIRE (set.size() == 1u);

    REQUIRE (rig.apply (6, "window", "fx.create", { osc::Value::string (cue), osc::Value::string (set[0].id) }).applied == 1);
    snapshot = rig.publish (6);

    auto reading = model::readFx (*snapshot, cue);
    REQUIRE (reading.strips.size() == 1u);
    CHECK (reading.strips[0].key.empty());

    std::vector<std::string> values, labels;

    for (const auto& choice : reading.keyChoices)
    {
        values.push_back (choice.value);
        labels.push_back (choice.label);
    }

    //  And the show's outputs after the auxes (§141, BIB): what each sent the device, a block late.
    CHECK (values == std::vector<std::string> { "", "self", "KN000001", "KA000001", "J3MT5XYA", "K4NV6ZB1" });
    CHECK (labels[0] == "no key");
    CHECK (labels[1] == "this cue, after its level");
    CHECK (labels[2] == "Talkback · input");
    CHECK (labels[3] == "Duck bus · aux");
    CHECK (labels[4] == "Main L/R · output");
    CHECK (labels[5] == "Foldback · output");

    //  Picked: the insert's row, by node.set, as every value.
    const auto fxId = reading.strips[0].fxId;
    REQUIRE (rig.apply (7, "window", "node.set",
                        { osc::Value::string (model::fxAddress (fxId, "key")), osc::Value::string ("KN000001") }).applied == 1);
    snapshot = rig.publish (7);
    reading = model::readFx (*snapshot, cue);
    CHECK (reading.strips[0].key == "KN000001");
    CHECK (model::keyWords (reading, reading.strips[0].key) == "Talkback · input");

    //  An aux is not on its own menu.
    const auto auxReading = model::readFx (*snapshot, "KA000001");
    CHECK (std::none_of (auxReading.keyChoices.begin(), auxReading.keyChoices.end(),
                         [] (const model::KeyChoice& choice) { return choice.value == "KA000001"; }));

    //  The input deleted: the key is left as written, and said.
    REQUIRE (rig.apply (8, "window", "object.delete", { osc::Value::string ("KN000001") }).applied == 1);
    snapshot = rig.publish (8);
    reading = model::readFx (*snapshot, cue);
    CHECK (reading.strips[0].key == "KN000001");
    CHECK_FALSE (model::keyIsThere (reading, "KN000001"));
    CHECK (model::keyWords (reading, "KN000001").find ("not in this show") != std::string::npos);
}

TEST_CASE ("client: a send that would make an aux hear itself is refused, greyed and said, and one a show has may only come down (namespace draft 176)")
{
    /*  BUE: into itself, or into an aux that comes back to it, refused at the
        door and marked on the aux's mixer. BUF: one already there may be
        lowered, switched off or deleted, never raised - nor taken higher by a
        fade on the aux. BUG: kept, as the Live importer keeps one, and said. */
    Rig rig ("first-sound");
    const std::string cue = "B3N8R5TW", a = "KA000001", b = "KA000002", c = "KA000003";
    std::int64_t tick = 0;

    for (const auto& id : { a, b, c })
        REQUIRE (rig.apply (++tick, "window", "aux.create",
                            { osc::Value::string ("stereo"), osc::Value::string (id) }).applied == 1);

    const auto send = [&rig, &tick] (const std::string& from, const std::string& to, const std::string& id)
    {
        return rig.apply (++tick, "window", "send.create", { osc::Value::string (from), osc::Value::string (to),
                                                             osc::Value::string (id), osc::Value::string ("-6") });
    };

    const auto set = [&rig, &tick] (const std::string& address, const std::string& value)
    {
        return rig.apply (++tick, "window", "node.set", { osc::Value::string (address), osc::Value::string (value) });
    };

    const auto loopOf = [] (const std::vector<model::SendStrip>& strips, const std::string& bus)
    {
        for (const auto& strip : strips)
            if (strip.busId == bus)
                return strip.loop;

        return std::string ("not there");
    };

    //  Into itself: refused, and the log says why.
    CHECK (send (a, a, "KS000001").rejected == 1);
    CHECK (rig.engine.lastError().find ("feedback-loop") != std::string::npos);

    model::TransportReading refused;
    refused.lastError = rig.engine.lastError();
    CHECK (refused.errorLine().find ("a feedback loop") != std::string::npos);

    //  Down a chain, A into B into C; C back into A, or into B, would come back.
    CHECK (send (a, b, "KS000002").applied == 1);
    CHECK (send (b, c, "KS000003").applied == 1);
    CHECK (send (c, a, "KS000004").rejected == 1);
    CHECK (send (c, b, "KS000005").rejected == 1);

    //  A cue is never in one: nothing sends into a cue.
    CHECK (send (cue, a, "KS000007").applied == 1);

    auto snapshot = rig.publish (tick);

    const auto ofA = model::readSends (*snapshot, a);
    CHECK (loopOf (ofA, a) == "self");
    CHECK (loopOf (ofA, b).empty());
    CHECK (loopOf (ofA, c).empty());

    const auto ofC = model::readSends (*snapshot, c);
    CHECK (loopOf (ofC, c) == "self");
    CHECK (loopOf (ofC, a) == "back");
    CHECK (loopOf (ofC, b) == "back");

    for (const auto& strip : model::readSends (*snapshot, cue))
        CHECK_FALSE (strip.loops());

    CHECK (model::indexObjects (*snapshot).loops.empty());

    //  An A-into-B moved onto A itself is a loop made: refused.
    CHECK (set ("/godot/send/KS000002/bus", a).rejected == 1);

    //  ONE THE SHOW ALREADY HAS, as the importer keeps it: every send round the loop is one.
    rig.document.beginTransaction ("send.create", tick, "test", {});
    REQUIRE (rig.document.closesALoop (c, a));
    REQUIRE (rig.document.createSend (c, a, "KS000006", "-6", true).ok);

    snapshot = rig.publish (++tick);
    CHECK (loopOf (model::readSends (*snapshot, c), a) == "back");

    const auto loops = model::indexObjects (*snapshot).loops;
    CHECK (loops.size() == 3u);
    CHECK (std::any_of (loops.begin(), loops.end(), [] (const model::Problem& problem)
                        { return problem.key == "loop:KS000006" && problem.page == model::settingsPages::rack
                                   && problem.sentence.find ("Feedback loop") == 0; }));

    //  Down, off, never up, never on again.
    CHECK (set ("/godot/send/KS000006/level", "-3").rejected == 1);
    CHECK (set ("/godot/send/KS000006/level", "-10").applied == 1);
    CHECK (set ("/godot/send/KS000006/on", "false").applied == 1);
    CHECK (set ("/godot/send/KS000006/on", "true").rejected == 1);

    //  A fade on C takes its send into A no higher than the show has it.
    REQUIRE (rig.apply (++tick, "window", "cue.create",
                        { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0), osc::Value::string ("fade"),
                          osc::Value::string ("Aux fade"), osc::Value::string ("KF000001") }).applied == 1);
    REQUIRE (set ("/godot/cue/KF000001/aux", c).applied == 1);
    CHECK (set ("/godot/cue/KF000001/sends", a + ":-3").rejected == 1);
    CHECK (set ("/godot/cue/KF000001/sends", a + ":-20").applied == 1);

    //  Taken away, the loop is gone, and so are its marks.
    CHECK (rig.apply (++tick, "window", "object.delete", { osc::Value::string ("KS000006") }).applied == 1);
    snapshot = rig.publish (tick);
    CHECK (model::indexObjects (*snapshot).loops.empty());
    CHECK (loopOf (model::readSends (*snapshot, c), a) == "back");     // still one, were it made again
}

TEST_CASE ("client: a sound's own dynamics are read as the voice is given them, keyed from what the show has, and opened at the foot (namespace draft 141)")
{
    Rig rig ("first-sound");
    const std::string cue = "B3N8R5TW";

    REQUIRE (rig.apply (1, "window", "input.create",
                        { osc::Value::int32 (1), osc::Value::int32 (-1), osc::Value::string ("KN000001") }).applied == 1);
    REQUIRE (rig.apply (2, "window", "node.set",
                        { osc::Value::string ("/godot/input/KN000001/name"), osc::Value::string ("Talkback") }).applied == 1);
    REQUIRE (rig.apply (3, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + cue + "/dynOn"), osc::Value::string ("true") }).applied == 1);
    REQUIRE (rig.apply (4, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + cue + "/dynDetector"), osc::Value::string ("rms") }).applied == 1);
    REQUIRE (rig.apply (5, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + cue + "/dynThreshold"), osc::Value::string ("-30") }).applied == 1);

    auto snapshot = rig.publish (5);
    auto reading = model::readDyn (*snapshot, cue);

    REQUIRE (reading.present);
    CHECK (reading.settings.on);
    CHECK (reading.settings.rms);
    CHECK (reading.settings.thresholdDb == doctest::Approx (-30.0f));
    CHECK (reading.settings.ratio == doctest::Approx (4.0f));                // the table's
    CHECK (model::dynRowAt (reading, "dynRatio") == "/godot/cue/" + cue + "/dynRatio");

    //  No key is the cue itself before its level (BHU); then the cue after it, then what the show has.
    REQUIRE (reading.keyChoices.size() == 5u);
    CHECK (reading.keyChoices[0].value.empty());
    CHECK (reading.keyChoices[0].label == "this cue, before its level");
    CHECK (reading.keyChoices[1].label == "this cue, after its level");
    CHECK (reading.keyChoices[2].value == "KN000001");
    CHECK (reading.keyChoices[3].value == "J3MT5XYA");      // the outputs (§141, BIB)

    CHECK (model::dynKeyWords (reading, "K4NV6ZB1") == "Foldback · output");

    //  A key naming what was deleted stays said.
    REQUIRE (rig.apply (6, "window", "node.set",
                        { osc::Value::string ("/godot/cue/" + cue + "/dynKey"), osc::Value::string ("GONE0001") }).applied == 1);
    snapshot = rig.publish (6);
    reading = model::readDyn (*snapshot, cue);
    CHECK (model::dynKeyWords (reading, "GONE0001").find ("not in this show") != std::string::npos);

    //  At the foot, by its word; and nothing that is not a sound has it.
    CHECK (model::subjectKindFor ("dyn") == model::Subject::Kind::dyn);
    CHECK (model::wordFor (model::Subject::Kind::dyn) == "dyn");
    CHECK (model::partForPanel (model::Subject::Kind::dyn) == "dyn");
    CHECK (model::panelFits (*snapshot, model::Subject::Kind::dyn, cue));

    const auto foot = model::readFoot (*snapshot, { model::Subject::Kind::dyn, cue });
    CHECK (foot.dyn.present);
    CHECK (foot.notice.empty());
    CHECK_FALSE (foot.dyn.running);

    //  The inspector opens it, and lists none of its rows: its panel is their editor.
    const auto inspection = model::inspect (*snapshot, cue);
    CHECK (std::any_of (inspection.panels.begin(), inspection.panels.end(),
                        [] (const model::Field& field) { return field.value == "dyn"; }));

    for (const auto& block : inspection.blocks)
        CHECK (std::none_of (block.fields.begin(), block.fields.end(),
                             [] (const model::Field& field) { return field.name.rfind ("dyn", 0) == 0; }));
}

TEST_CASE ("client: a cue's riding rows are said by the panel they belong to, the EQ's by the EQ and the dynamics' by the Dynamics (§141, BIE)")
{
    const std::string live = "eqB2Gain dynThreshold dcaOffset dynOn eqB2On";

    CHECK (model::wordsStartingWith (live, "eq") == "eqB2Gain eqB2On");
    CHECK (model::wordsStartingWith (live, "dyn") == "dynThreshold dynOn");
    CHECK (model::wordsStartingWith ("dcaOffset", "dyn").empty());
    CHECK (model::wordsStartingWith ("", "eq").empty());
}

TEST_CASE ("client: the input list reads the named inputs, names the patch rows, and says which regime it is in")
{
    /*  Phase 9b (namespace draft §18.2): the output list's twin, made through
        the same commands a window sends, so the rows are what a client would
        read off a real engine. */
    Rig rig;

    REQUIRE (rig.apply (1, "window", "input.create",
                        { osc::Value::int32 (1), osc::Value::int32 (-1), osc::Value::string ("N1000001") }).applied == 1);
    REQUIRE (rig.apply (2, "window", "input.create",
                        { osc::Value::int32 (2), osc::Value::int32 (-1), osc::Value::string ("N1000002") }).applied == 1);
    REQUIRE (rig.apply (3, "window", "node.set",
                        { osc::Value::string ("/godot/input/N1000001/name"), osc::Value::string ("Voix solo") }).applied == 1);

    const auto snapshot = rig.publish (3);
    const auto rows = model::readInputs (*snapshot);

    REQUIRE (rows.size() == 2);
    CHECK (rows[0].name == "Voix solo");
    CHECK (rows[0].widthWord() == "Mono");
    CHECK (rows[1].widthWord() == "Stereo");
    CHECK (rows[0].channelWord() == "1");
    CHECK (rows[1].channelWord() == "2-3");
    CHECK (model::inputChannelCount (rows) == 3);

    /*  No interface in this rig: every input says so in words, where the
        window would draw its meter. */
    CHECK (rows[0].problem == "no input interface is open");
    CHECK (rows[0].meterFill() == doctest::Approx (0.0));

    const auto labels = model::inputChannelLabels (rows, 0);
    REQUIRE (labels.size() == 3);
    CHECK (labels[0] == "Voix solo");
    CHECK (labels[1] == "Input 2 \xc2\xb7 L");
    CHECK (labels[2] == "Input 2 \xc2\xb7 R");
    CHECK (model::inputChannelLabels (rows, 5).back() == "Input 5");

    CHECK_FALSE (model::inputPatchHasSettled (*snapshot));
    CHECK (model::inputRegime (false).find ("follows this list") != std::string::npos);

    /*  A meter reads in fills from nought to one: -60 dB and below is dark. */
    model::InputRow loud;
    loud.meterDb = -6.0;
    CHECK (loud.meterFill() == doctest::Approx (0.9));
}

TEST_CASE ("client: a mic cue is inspected by its input and its channel, and its FX are its channel's")
{
    /*  Phase 9b (namespace draft 18.9): the `mic` fixture's cue MC000002,
        "Voix solo" through Vox 1 with the channel's test gain switched in.
        What the window reads of one before it makes a sound: two menus of
        what the show declares where a media cue has its file, a media cue's
        outputs, EQ and FX openers and no waveform, the FX panel's strips
        from the channel's chain, and an EQ like a media cue's. */
    Rig rig ("mic");
    const auto snapshot = rig.publish (1);

    const auto panel = model::inspect (*snapshot, "MC000002");
    REQUIRE_FALSE (panel.empty());
    CHECK (panel.kind == "mic");

    const auto fieldNamed = [&panel] (const std::string& name) -> const model::Field*
    {
        for (const auto& block : panel.blocks)
            for (const auto& field : block.fields)
                if (field.name == name)
                    return &field;

        return nullptr;
    };

    const auto* input = fieldNamed ("input");
    REQUIRE (input != nullptr);
    CHECK (input->control == model::Control::inputRef);
    CHECK (input->value == "MC000021");
    REQUIRE (input->choices.size() == 3u);
    CHECK (input->choices[0] == std::pair<std::string, std::string> { "", "(none)" });
    CHECK (input->choices[1].first == "MC000021");
    CHECK (input->choices[1].second == "Voix solo \xc2\xb7 Mono, input 1");
    CHECK (input->choices[2].second == "Keys \xc2\xb7 Stereo, inputs 2-3");

    const auto* channel = fieldNamed ("channel");
    REQUIRE (channel != nullptr);
    CHECK (channel->control == model::Control::channelRef);
    REQUIRE (channel->choices.size() == 2u);
    CHECK (channel->choices[1] == std::pair<std::string, std::string> { "MC000011", "Vox 1 \xc2\xb7 Mono to stereo" });

    //  A media cue's outputs, and its fade-in.
    REQUIRE (fieldNamed ("directOut") != nullptr);
    CHECK (fieldNamed ("directOut")->control == model::Control::busRef);
    CHECK (fieldNamed ("fadeIn") != nullptr);
    CHECK (fieldNamed ("level") != nullptr);

    /*  No file, and the EQ's rows are the panel's, behind its opener - which
        is in the panel bar since 2026-09-30, beside the FX, the sends and the
        take, and no waveform: a live input has nothing recorded to draw. */
    CHECK (fieldNamed ("file") == nullptr);
    CHECK (fieldNamed ("eqB1Freq") == nullptr);

    const auto panelNamed = [&panel] (const std::string& subject)
    {
        return std::any_of (panel.panels.begin(), panel.panels.end(),
                            [&subject] (const model::Field& field) { return field.value == subject; });
    };

    CHECK (panelNamed ("eq"));
    CHECK (panelNamed ("fx"));
    CHECK (panelNamed ("sends"));
    CHECK (panelNamed ("take"));
    CHECK_FALSE (panelNamed ("waveform"));

    /*  ITS FX ARE ITS CHANNEL'S: one strip, the channel's test gain, the
        fixture's Fx switched in - and the set, which is empty, is not asked. */
    const auto fx = model::readFx (*snapshot, "MC000002");
    REQUIRE (fx.present);
    CHECK (fx.notice.empty());
    REQUIRE (fx.strips.size() == 1u);
    CHECK (fx.strips[0].pluginId == "MC000012");
    CHECK (fx.strips[0].name == "Test gain");
    CHECK (fx.strips[0].fxId == "MC000005");
    CHECK (fx.strips[0].enabled);

    //  An EQ like a media cue's.
    CHECK (model::readEq (*snapshot, "MC000002").present);

    //  Its sends are a sound's too: the foot does not turn a mic cue away.
    model::Subject sends;
    sends.kind = model::Subject::Kind::sends;
    sends.objectId = "MC000002";
    CHECK (model::readFoot (*snapshot, sends).notice.find ("Only a media") == std::string::npos);

    /*  A MIC CUE THROUGH NO CHANNEL says so where its strips would be. */
    REQUIRE (rig.apply (2, "window", "node.set", { osc::Value::string ("/godot/cue/MC000002/channel"),
                                                  osc::Value::string ("") }).applied == 1);
    const auto none = model::readFx (*rig.publish (3), "MC000002");
    CHECK (none.present);
    CHECK (none.strips.empty());
    CHECK (none.notice == "This mic cue plays through no FX rack yet: pick one in the inspector.");

    //  Hide unused plugins is the cue's own row, a sound's (namespace draft §105).
    CHECK (fx.canHide);
    CHECK_FALSE (fx.hideUnused);
    REQUIRE (rig.apply (3, "window", "node.set", { osc::Value::string ("/godot/cue/MC000002/fxHideUnused"),
                                                  osc::Value::boolean (true) }).applied == 1);
    CHECK (model::readFx (*rig.publish (4), "MC000002").hideUnused);
}

TEST_CASE ("client: a mic cue's chain starts at its input, its path is said against the budget, and its run by its channel")
{
    /*  Phase 9b, stage 9b.7 (namespace draft 18.7 and 18.9): what the window
        says of a mic cue that a media cue's words do not cover. */
    Rig rig ("mic");
    auto snapshot = rig.publish (1);

    /*  THE CHAIN BEGINS AT THE INPUT, by its name, as wide as it is; and the
        path is always said - here with no plugin loaded and an interface
        with no delay of its own. */
    const auto fx = model::readFx (*snapshot, "MC000002");
    REQUIRE (fx.present);
    CHECK (fx.live);
    CHECK (fx.source == "in \xc2\xb7 Voix solo");
    CHECK (fx.fileChannels == 1);
    CHECK (fx.budgetMs == doctest::Approx (5.0));
    CHECK (model::chainWords (fx) == "0 ms from the microphone to the output: 0 ms the interface's, 0 ms its"
                                     " plugins' - within the 5 ms budget.");

    /*  And as the words read with real delays: 120 samples of interface and
        230 of plugins at 48 kHz, then the plugins over the budget. */
    auto path = fx;
    path.sampleRate = 48000;
    path.inputLatency = 64;
    path.outputLatency = 56;
    path.insertLatency = 230;
    CHECK (model::chainWords (path) == "7.3 ms from the microphone to the output: 2.5 ms the interface's,"
                                       " 4.8 ms its plugins' - within the 5 ms budget.");

    path.insertLatency = 300;
    CHECK (model::chainWords (path).ends_with ("6.3 ms its plugins' - over the 5 ms budget."));

    //  A media cue's source is its file, as it always was.
    CHECK (model::FxReading {}.source == "file");

    /*  THE PLUGIN'S OWN WINDOW FOLLOWS THE PICK onto a mic cue whose channel
        carries the plugin. */
    const auto editor = model::readEditorSubject (*snapshot, "MC000002", "MC000012");
    CHECK_FALSE (editor.greyed);
    CHECK (editor.fxId == "MC000005");

    /*  A MIC RUN SAYS WHICH CHANNEL IT IS ON, OR WHY NOT: on it while it
        plays, waiting for it while another cue holds it, ringing out after its
        stop. */
    rig.runs.create ("MICRUN01", "MC000002", "mic");
    auto* run = rig.runs.find ("MICRUN01");
    REQUIRE (run != nullptr);

    const auto wordsOf = [&rig] (std::int64_t tick)
    {
        for (const auto& row : model::readRuns (*rig.publish (tick)))
            if (row.id == "MICRUN01")
                return row.liveWords;

        return std::string ("(no row)");
    };

    run->state = cue::runState::playing;
    CHECK (wordsOf (2) == "on Vox 1");

    run->pending = { "MC000011" };
    CHECK (wordsOf (3) == "waiting for Vox 1");

    run->pending.clear();
    run->state = cue::runState::stopping;
    CHECK (wordsOf (4) == "ringing out");

    /*  LOAD NOW SAYS WHAT KEEPS IT WAITING, by name - and a cue only got ready
        ahead is not a sound. */
    run->state = cue::runState::playing;
    CHECK (model::busyWords (*rig.publish (5)) == "Voix solo is sounding");

    run->state = cue::runState::armed;
    run->prepare = "armed";
    CHECK (model::busyWords (*rig.publish (6)).empty());
}

TEST_CASE ("client: a longest take is typed in minutes, with a unit, or as a clock, up to a day (§105)")
{
    const auto read = [] (const char* typed) { return model::parseTakeLength (typed).value_or (-1.0); };

    //  Minutes when it has no unit, a comma as good as a point (a French booth types 2,5).
    CHECK (read ("25") == doctest::Approx (1500.0));
    CHECK (read ("2,5") == doctest::Approx (150.0));
    CHECK (read (" 2.5 min ") == doctest::Approx (150.0));
    CHECK (read ("90 s") == doctest::Approx (90.0));
    CHECK (read ("2 h") == doctest::Approx (7200.0));
    CHECK (read ("1:30:00") == doctest::Approx (5400.0));
    CHECK (read ("12:30") == doctest::Approx (750.0));
    CHECK (read ("24h") == doctest::Approx (86400.0));

    //  Nothing for what is no length, none at all, or more than a day.
    for (const auto* typed : { "", "abc", "0", "-5", "25 days", "1:75", "1:2:3:4", "24:00:01", "1441" })
        CHECK_FALSE (model::parseTakeLength (typed).has_value());

    //  And hours are said as hours.
    CHECK (model::secondsWords (5400.0) == "1 h 30 min");
    CHECK (model::secondsWords (7200.0) == "2 h");
    CHECK (model::secondsWords (600.0) == "10 min");
}

TEST_CASE ("client: the rack reads each channel with its own chain, and says the worst case against the budget")
{
    /*  Phase 9b (namespace draft §18.3): the Rack tab's reading, made through
        the commands the tab sends - the tab's own gestures for the creates, a
        rename, a class and a budget by `node.set`, a reorder by `object.move`
        within the channel, a preset named as the Plugins tab names one - so
        the rows are what a client would read off a real engine. */
    using V = osc::Value;
    Rig rig;

    const auto send = [&rig] (std::int64_t tick, const Event& event)
    {
        INFO (event.command);
        REQUIRE (rig.apply (tick, event.origin, event.command, event.args).applied == 1);
    };

    REQUIRE (rig.apply (1, "window", "channel.create", { V::string ("mono"), V::string ("K1000001") }).applied == 1);
    send (2, gesture::createRackChannel ("stereo"));
    send (3, gesture::setNode ("/godot/slot/K1000001/name", "Vox 1"));

    for (const auto* name : { "Gain A", "Gain B" })
        send (4, gesture::createChannelPlugin ("K1000001", name, "godot:test-gain", "VST3", ""));

    auto snapshot = rig.publish (5);
    auto rack = model::readRack (*snapshot);

    REQUIRE (rack.channels.size() == 2u);
    CHECK (rack.channels[0].id == "K1000001");
    CHECK (rack.channels[0].name == "Vox 1");
    CHECK (rack.channels[0].classWord() == "Mono");
    CHECK (rack.channels[0].chainWord() == "2 plugins");
    REQUIRE (rack.channels[0].chain.size() == 2u);
    CHECK (rack.channels[0].chain[0].name == "Gain A");
    CHECK (rack.channels[0].chain[1].name == "Gain B");
    CHECK (rack.channels[0].chain[0].identifier == "godot:test-gain");
    CHECK (rack.channels[0].chain[0].state == "unloaded");
    CHECK (rack.channels[0].latencySamples == 0);

    /*  A channel nobody named reads by its place among the rack's. */
    CHECK (rack.channels[1].name == "Channel 2");
    CHECK (rack.channels[1].classWord() == "Stereo");
    CHECK (rack.channels[1].chainWord() == "No plugins");

    CHECK (rack.budgetMs == doctest::Approx (5.0));
    CHECK (rack.sampleRate == 48000);

    /*  A RACK'S PLUGINS ARE NEVER THE SET'S: the set's order is the chain on
        every voice, and a channel's plugins are on its track alone. */
    CHECK (model::readPluginSet (*snapshot).empty());

    const auto gainA = rack.channels[0].chain[0].id;
    const auto gainB = rack.channels[0].chain[1].id;

    send (6, gesture::moveObject (gainB, "K1000001", 0));
    send (7, gesture::setNode ("/godot/plugin/" + gainA + "/preset", "room.vstpreset"));
    send (8, gesture::setNode ("/godot/slot/K1000001/class", "monoToStereo"));
    send (9, gesture::setNode ("/godot/audio/rackBudget", "2.5"));

    snapshot = rig.publish (10);
    rack = model::readRack (*snapshot);

    REQUIRE (rack.channels.size() == 2u);
    REQUIRE (rack.channels[0].chain.size() == 2u);
    CHECK (rack.channels[0].chain[0].id == gainB);
    CHECK (rack.channels[0].chain[1].id == gainA);
    CHECK (rack.channels[0].chain[1].preset == "room.vstpreset");
    CHECK (rack.channels[0].classWord() == "Mono to stereo");
    CHECK (rack.budgetMs == doctest::Approx (2.5));

    /*  THE WORDS. Nothing loads in a rig with no audio graph, and nothing
        loaded is nothing known - which is said, and not read as no delay. */
    CHECK (model::budgetWords (rack.channels[0], rack)
             == "No plugin has loaded yet, so none has said how late it makes the channel.");
    CHECK (model::budgetWords (rack.channels[1], rack) == "No plugins: the channel adds no delay.");

    auto closed = rack;
    closed.sampleRate = 0;
    CHECK (model::budgetWords (closed.channels[0], closed)
             == "The plugins load when the audio opens, and say then how late they make the channel.");

    /*  And as the engine gives them once the plugins have loaded: the sum it
        publishes, in milliseconds at the rate, against the budget. */
    auto vox = rack.channels[0];

    for (auto& entry : vox.chain)
        entry.state = "loaded";

    vox.latencySamples = 0;
    CHECK (model::budgetWords (vox, rack) == "Adds no delay, with every plugin in.");

    vox.latencySamples = 96;
    CHECK_FALSE (model::overBudget (vox, rack));
    CHECK (model::budgetWords (vox, rack) == "2 ms at worst, with every plugin in - within the 2.5 ms budget.");

    vox.latencySamples = 350;
    CHECK (model::overBudget (vox, rack));
    CHECK (model::budgetWords (vox, rack)
             == "7.3 ms at worst, with every plugin in - over the 2.5 ms budget. A mic cue that switches"
                " them all in says so, and plays.");

    /*  A plugin that failed has declared nothing, and the sentence names it. */
    vox.chain[1].state = "failed";
    CHECK (model::budgetWords (vox, rack).ends_with (" Not counted, not loaded: Gain A."));

    /*  With no audio open, samples - and nothing is over a budget in ms. */
    auto silent = rack;
    silent.sampleRate = 0;
    vox.chain[1].state = "loaded";
    CHECK_FALSE (model::overBudget (vox, silent));
    CHECK (model::budgetWords (vox, silent) == "350 samples at worst, with every plugin in.");

    CHECK (model::millisecondWords (5.0) == "5 ms");
    CHECK (model::millisecondWords (7.2916) == "7.3 ms");
    CHECK (model::millisecondWords (0.04) == "0 ms");

    /*  A CHANNEL TAKES ITS CHAIN WITH IT when it goes, and an undo brings both
        back. The rig cuts no transactions - serve's hook does - so the delete
        is given its own, as a window's command would be. */
    rig.document.beginTransaction ("object.delete", 11, "window", {});
    send (11, gesture::deleteObject ("K1000001"));
    snapshot = rig.publish (12);
    CHECK (model::readRack (*snapshot).channels.size() == 1u);
    CHECK (snapshot->find ("/godot/plugin/" + gainA + "/name") == nullptr);

    send (13, gesture::undo());
    snapshot = rig.publish (14);
    rack = model::readRack (*snapshot);
    REQUIRE (rack.channels.size() == 2u);
    CHECK (rack.channels[0].chain.size() == 2u);
}

TEST_CASE ("client: a sampling channel says its recorder, what it sets aside, and which side of it each plugin is on")
{
    /*  Phase 9c, stage 9c.2 (namespace draft §19.2): the recorder's rows
        written as the Rack tab writes them - the take's length and its layers
        on the channel, a plugin's side - and read back into the tab's words. */
    using V = osc::Value;
    Rig rig;

    const auto send = [&rig] (std::int64_t tick, const Event& event)
    {
        INFO (event.command);
        REQUIRE (rig.apply (tick, event.origin, event.command, event.args).applied == 1);
    };

    REQUIRE (rig.apply (1, "window", "channel.create", { V::string ("mono"), V::string ("K1000001") }).applied == 1);
    send (2, gesture::setNode ("/godot/slot/K1000001/name", "Loops"));
    send (3, gesture::createChannelPlugin ("K1000001", "Gain A", "godot:test-gain", "VST3", ""));

    auto rack = model::readRack (*rig.publish (4));
    REQUIRE (rack.channels.size() == 1u);
    CHECK_FALSE (rack.channels[0].samples());
    CHECK (rack.channels[0].takeWord() == "No recorder");
    CHECK (model::takeWords (rack.channels[0], rack).empty());
    REQUIRE (rack.channels[0].chain.size() == 1u);
    CHECK (rack.channels[0].chain[0].side == "after");

    const auto gain = rack.channels[0].chain[0].id;
    send (5, gesture::setNode ("/godot/slot/K1000001/takeSeconds", "60"));
    send (6, gesture::setNode ("/godot/slot/K1000001/layers", "4"));
    send (7, gesture::setNode ("/godot/plugin/" + gain + "/side", "before"));

    rack = model::readRack (*rig.publish (8));
    auto loops = rack.channels[0];
    CHECK (loops.samples());
    CHECK (loops.takeSeconds == doctest::Approx (60.0));
    CHECK (loops.layers == 4);
    CHECK (loops.takeWord() == "Take 1 min, 4 layers");
    CHECK (loops.chain[0].side == "before");

    /*  NOTHING SET ASIDE YET - a rig has no graph - so what Load now will set
        aside, at the engine's rate: five passes of a minute and a crossfade,
        two channels, four bytes a sample. */
    CHECK (model::takeWords (loops, rack)
             == "It records up to 1 min with 4 layers on top: 115.2 MB to set aside at Load now.");

    loops.takeMemoryMb = 115.2;
    CHECK (model::takeWords (loops, rack) == "It records up to 1 min with 4 layers on top: 115.2 MB set aside.");

    loops.takeProblem = "the take was cleared: the interface's rate changed";
    CHECK (model::takeWords (loops, rack).ends_with (" set aside. The take was cleared: the interface's rate changed."));

    auto closed = rack;
    closed.sampleRate = 0;
    CHECK (model::takeWords (closed.channels[0], closed)
             == "It records up to 1 min with 4 layers on top: about 115.2 MB at 48 kHz, set aside when the audio opens.");

    //  The schema's own words for what a row may hold: a day at the most, typed (§105, AZP).
    CHECK (rig.apply (9, "window", "node.set", { V::string ("/godot/slot/K1000001/takeSeconds"), V::string ("86401") }).applied == 0);
    CHECK (rig.apply (10, "window", "node.set", { V::string ("/godot/plugin/" + gain + "/side"), V::string ("sideways") }).applied == 0);

    CHECK (model::secondsWords (10) == "10 s");
    CHECK (model::secondsWords (90) == "1 min 30 s");
    CHECK (model::secondsWords (600) == "10 min");

    /*  A PAD ON THE LIVE TAKE (namespace draft §105, AZR): a media cue's
        "live take" is a menu of the channels that record, and a mic cue's
        channel reads "FX rack" (AZK). */
    const auto listId = model::readTransport (*rig.publish (11)).listId;
    REQUIRE_FALSE (listId.empty());
    REQUIRE (rig.apply (11, "window", "cue.create", { V::string (listId), V::int32 (0), V::string ("media"),
                                                     V::string ("Pad") }).applied == 1);
    REQUIRE (rig.apply (12, "window", "cue.create", { V::string (listId), V::int32 (1), V::string ("mic"),
                                                     V::string ("Voice") }).applied == 1);
    const auto order = model::text (*rig.publish (13), "/godot/list/" + listId + "/order");
    const auto media = model::createdAt (order, 0);
    const auto mic = model::createdAt (order, 1);

    const auto fieldOf = [&rig] (std::int64_t tick, const std::string& cueId, const std::string& name)
    {
        model::Field found;

        for (const auto& block : model::inspect (*rig.publish (tick), cueId).blocks)
            for (const auto& field : block.fields)
                if (field.name == name)
                    found = field;

        return found;
    };

    const auto take = fieldOf (14, media, "take");
    CHECK (take.label == "live take");
    CHECK (take.control == model::Control::channelRef);
    REQUIRE (take.choices.size() == 2u);
    CHECK (take.choices[1].first == "K1000001");
    CHECK (take.choices[1].second == "Loops \xc2\xb7 take");

    CHECK (fieldOf (15, mic, "channel").label == "FX rack");
}

//==============================================================================
TEST_CASE ("client: a mic cue's take is read off its channel's rows, said in words, with why Rec is not offered")
{
    /*  Phase 9c, stage 9c.4 (namespace draft 19.7): the take panel's reading,
        from the `take` fixture with the engine's account of the take behind
        the tree - the same table the take verbs move. */
    Rig rig ("take");
    cue::TakeTable takes;
    rig.parameters.setTakes (&takes);

    /*  PRESSED HERE BY HAND, so the tree is told to look again as every
        applied command tells it in serve: the account only moves inside a
        take verb, `take.closed` or a release, and each of those applies. */
    const auto readNow = [&rig] (std::int64_t tick, const std::string& cueId)
    {
        rig.parameters.markStale();
        return model::readTake (*rig.publish (tick), cueId);
    };

    //  Only a mic cue has one: a transport cue says so.
    const auto transport = readNow (1, "TK000006");
    CHECK_FALSE (transport.present);
    CHECK (transport.notice == "Only a mic cue on a sampling channel has a take.");

    auto reading = readNow (2, "TK000002");
    REQUIRE (reading.present);
    CHECK (reading.channelId == "TK000011");
    CHECK (reading.channelName == "Looper");
    CHECK (reading.state == "empty");
    CHECK (reading.capacity == doctest::Approx (10.0));
    CHECK (reading.maxLayers == 2);
    CHECK (reading.onGo == "wait");
    CHECK_FALSE (reading.through);
    CHECK (reading.span() == doctest::Approx (10.0));
    CHECK (model::takePanelWords (reading) == "Empty: Rec records up to 10 s.");
    CHECK (model::takePressWhy (reading) == "Nothing sounds on Looper: GO a mic cue on it to record.");
    CHECK (model::takeNextStep (reading) == "Step 1: GO a mic cue on Looper. Then Rec starts a take.");   // 181

    //  Scene 5's own rows: its GO loops what it finds, and it hears its input through.
    const auto scene = readNow (3, "TK000008");
    CHECK (scene.onGo == "loop");
    CHECK (scene.through);
    CHECK (scene.channelId == "TK000011");

    //  A mic cue sounding on the channel: Rec is offered, and the take records.
    rig.runs.create ("MICRUN01", "TK000002", "mic");
    auto* run = rig.runs.find ("MICRUN01");
    REQUIRE (run != nullptr);
    run->claims = { "TK000011" };
    run->state = cue::runState::playing;

    takes.press ("TK000011", cue::TakeVerb::record, 2);
    reading = readNow (4, "TK000002");
    CHECK (reading.state == "recording");
    CHECK (reading.channelSounds);
    CHECK (reading.holderName == "Loop voice");
    CHECK (model::takePressWhy (reading).empty());
    CHECK (model::takePanelWords (reading) == "Recording, up to 10 s: Rec again loops it.");
    CHECK (model::takeNextStep (reading) == "Step 2: Rec again closes the take and loops it. Undo abandons it.");

    //  Closed by the recorder at 4.25 s: looping between the take's two ends, the playhead going round.
    takes.press ("TK000011", cue::TakeVerb::record, 2);
    takes.closed ("TK000011", 4.25, "pressed", 10.0);
    takes.setPlayhead ("TK000011", 1.5);
    reading = readNow (5, "TK000002");
    CHECK (reading.state == "looping");
    CHECK (reading.length == doctest::Approx (4.25));
    CHECK (reading.loopIn == doctest::Approx (0.0));
    CHECK (reading.loopOut == doctest::Approx (4.25));
    CHECK (reading.playhead == doctest::Approx (1.5));
    CHECK (reading.span() == doctest::Approx (4.25));
    CHECK (model::takePanelWords (reading) == "Looping 4.3 s, 0 of 2 layers on it.");
    CHECK (model::takeNextStep (reading).starts_with ("Step 3: Rec lays a layer on top. Step 4: drag the in and out edges"));

    //  Both layers in use: section 19.3's sentence, which no refusal says where a hand would see it.
    for (int layer = 0; layer < 2; ++layer)
    {
        takes.press ("TK000011", cue::TakeVerb::overdub, 2);
        takes.press ("TK000011", cue::TakeVerb::loop, 2);
    }

    reading = readNow (6, "TK000002");
    CHECK (reading.layers == 2);
    CHECK (reading.layersFull());
    CHECK (model::takePanelWords (reading)
             == "Looping 4.3 s, 2 of 2 layers on it. Looper holds its 2 layers: Undo one or Clear.");
    CHECK (model::takeNextStep (reading).starts_with ("Undo takes the last layer off."));

    //  The cue let go: held, and nothing sounding to press it through.
    takes.release ("TK000011");
    run->claims.clear();
    run->state = cue::runState::done;
    reading = readNow (7, "TK000002");
    CHECK (reading.state == "held");
    CHECK_FALSE (reading.channelSounds);
    CHECK (model::takePanelWords (reading).starts_with ("Held: 4.3 s, silent until Rec or Loop."));

    //  The door's address, and a tenth of a second spelled the same in either locale.
    CHECK (model::loopPointAddress ("TK000011", true) == "/godot/slot/TK000011/loopIn");
    CHECK (model::loopPointAddress ("TK000011", false) == "/godot/slot/TK000011/loopOut");
    CHECK (model::tenthsOfSeconds (4.25) == "4.3 s");
    CHECK (model::tenthsOfSeconds (0.04) == "0.0 s");

    //  The foot opens on it by its own word, and it follows the pick.
    const auto foot = model::readFoot (*rig.publish (8), { model::Subject::Kind::take, "TK000002" });
    CHECK (foot.take.present);
    CHECK (foot.notice.empty());
    CHECK (model::followsPick (model::Subject::Kind::take));

    //  And the gesture is the take verb of its name, from the window.
    const auto press = gesture::takePress ("record", "TK000011");
    CHECK (press.command == "take.record");
    CHECK (press.origin == "window");
    REQUIRE (press.args.size() == 1u);
    CHECK (press.args[0].getString() == "TK000011");

    /*  KEEP (9c.6): writing, then written, said in the sentence - and while
        it writes, another Keep is not offered. */
    takes.keep ({ "TK000011", "Looper", false, {}, 0.0, 4.25 });
    reading = readNow (30, "TK000002");
    CHECK (reading.keeping);
    CHECK_FALSE (reading.mayKeep());
    CHECK (model::takePanelWords (reading).ends_with ("Keeping it as a file..."));

    takes.kept ("TK000011", "takes/Looper take 1.wav", "");
    reading = readNow (31, "TK000002");
    CHECK_FALSE (reading.keeping);
    CHECK (reading.kept == "takes/Looper take 1.wav");
    CHECK (reading.mayKeep());
    CHECK (model::takePanelWords (reading).ends_with ("Kept as takes/Looper take 1.wav."));
    CHECK_FALSE (reading.locked);

    const auto keep = gesture::takeKeep ("TK000011", true, "TK000002");
    CHECK (keep.command == "take.keep");
    REQUIRE (keep.args.size() == 3u);
    CHECK (keep.args[0].getString() == "TK000011");
    CHECK (keep.args[1].getBool());
    CHECK (keep.args[2].getString() == "TK000002");
}

//==============================================================================
TEST_CASE ("client: a pad's Take panel reads its slice and how many times it plays, and says the next step (181)")
{
    /*  Namespace draft 181: a pad is a sound whose `take` names a sampling
        channel. Its Take panel reads the channel's take and, beside it, the
        pad's own - its first range, which is its slice, and that range's
        passes: once, a count, for ever. Said in words, with what to do next;
        and the loop from the list writes the same row. */
    Rig rig ("take");
    cue::TakeTable takes;
    rig.parameters.setTakes (&takes);

    const auto made = rig.document.createCue ("TK000001", 1, "media", "Looper pad");
    REQUIRE (made.ok);
    const auto pad = made.id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + pad + "/take", "TK000011").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + pad + "/channels", "2").ok);

    const auto readNow = [&rig] (std::int64_t tick, const std::string& cueId)
    {
        rig.parameters.markStale();
        return model::readTake (*rig.publish (tick), cueId);
    };

    //  NO TAKE YET: the whole of it, once, and what to do about the silence.
    auto reading = readNow (1, pad);
    REQUIRE (reading.present);
    CHECK (reading.pad);
    CHECK (reading.channelId == "TK000011");
    CHECK (reading.channelName == "Looper");
    CHECK (reading.rangeId.empty());
    CHECK (reading.wholeTake());
    CHECK (reading.passes == 1);
    CHECK (reading.mayEditPad());
    CHECK_FALSE (reading.mayDragSlice());
    CHECK_FALSE (reading.mayPad());            // a pad makes no pads
    CHECK (model::takePanelWords (reading)
             == "Plays the whole of Looper's take, once. No take yet: it plays silence until Looper has recorded one.");
    CHECK (model::takeNextStep (reading)
             == "Nothing to play yet: GO a mic cue on Looper and press Rec in its Take panel.");

    //  For ever, with no range to write it on: one over the whole take, to its end, as long as the take may get.
    auto plan = model::loopPlan (*rig.publish (2), { pad }, 0);
    CHECK (plan.writes.empty());
    REQUIRE (plan.whole.size() == 1u);
    CHECK (plan.whole.front().cue == pad);
    CHECK (plan.whole.front().in == doctest::Approx (0.0));
    CHECK (plan.whole.front().out == doctest::Approx (10.0));
    CHECK (plan.said == "Looper pad loops for ever");

    //  A TAKE, CLOSED AT 4.25 s: still the whole of it, and its edges may be dragged.
    takes.press ("TK000011", cue::TakeVerb::record, 2);
    takes.press ("TK000011", cue::TakeVerb::record, 2);
    takes.closed ("TK000011", 4.25, "pressed", 10.0);
    reading = readNow (3, pad);
    CHECK (reading.state == "looping");
    CHECK (reading.mayDragSlice());
    CHECK (reading.sliceEnd() == doctest::Approx (4.25));
    CHECK (model::takePanelWords (reading) == "Plays the whole of Looper's take, once.");
    CHECK (model::takePressWhy (reading).empty());          // a pad records nothing: no Rec to explain
    CHECK (model::takeNextStep (reading).starts_with ("Drag the in and out edges to choose the slice."));
    CHECK (model::loopPlan (*rig.publish (3), { pad }, 0).whole.front().out == doctest::Approx (4.25));

    //  ITS SLICE: its first range, as `take.pad` makes it at the loop's points.
    const auto range = rig.document.createRange (pad, 0.5, 2.0);
    REQUIRE (range.ok);
    reading = readNow (4, pad);
    CHECK (reading.rangeId == range.id);
    CHECK_FALSE (reading.wholeTake());
    CHECK (reading.sliceIn == doctest::Approx (0.5));
    CHECK (reading.sliceEnd() == doctest::Approx (2.0));
    CHECK (model::takePanelWords (reading) == "Plays 0.5 s to 2.0 s of Looper's take, once.");

    //  The loop's points are another slice, there to be taken; not once the slice is the loop.
    CHECK (reading.mayTakeLoop());
    REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/in", "0").ok);
    REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/out", "4.25").ok);
    CHECK_FALSE (readNow (5, pad).mayTakeLoop());
    REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/in", "0.5").ok);
    REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/out", "2").ok);

    //  HOW MANY TIMES: the range's passes, in words - and the list's loop writes that row.
    plan = model::loopPlan (*rig.publish (6), { pad }, 0);
    REQUIRE (plan.writes.size() == 1u);
    CHECK (plan.writes.front().first == "/godot/range/" + range.id + "/loops");
    CHECK (plan.writes.front().second == "0");
    CHECK (plan.whole.empty());

    REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/loops", "0").ok);
    reading = readNow (7, pad);
    CHECK (reading.passes == 0);
    CHECK (model::takePanelWords (reading) == "Plays 0.5 s to 2.0 s of Looper's take, for ever, until it is stopped.");

    REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/loops", "3").ok);
    reading = readNow (8, pad);
    CHECK (reading.passes == 3);
    CHECK (model::takePanelWords (reading) == "Plays 0.5 s to 2.0 s of Looper's take, 3 times.");
    CHECK (model::passesWords (1) == "once");

    //  A DRAGGED EDGE stays in the take and a hundredth of a second off the other.
    CHECK (model::padEdgeSeconds (reading, true, 3.0) == doctest::Approx (1.99));
    CHECK (model::padEdgeSeconds (reading, true, -1.0) == doctest::Approx (0.0));
    CHECK (model::padEdgeSeconds (reading, false, 9.0) == doctest::Approx (4.25));
    CHECK (model::padEdgeSeconds (reading, false, 0.1) == doctest::Approx (0.51));

    //  A slice to the end is drawn to the take's end, and said by its seconds once the take is closed.
    REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/toEnd", "true").ok);
    reading = readNow (9, pad);
    CHECK (reading.sliceToEnd);
    CHECK (reading.sliceEnd() == doctest::Approx (4.25));
    CHECK (model::takePanelWords (reading) == "Plays 0.5 s to 4.3 s of Looper's take, 3 times.");

    //  THE GESTURES are the ordinary doors: a range made with its passes, checked against the registry.
    for (const auto& event : { gesture::createSlice (pad, 0.5, 2.0, false, 0),
                               gesture::setNode ("/godot/range/" + range.id + "/loops", "0") })
    {
        const auto* command = rig.engine.commands().find (event.command);
        REQUIRE (command != nullptr);
        CHECK (CommandRegistry::checkArgs (*command, event.args).ok);
        CHECK (event.origin == "window");
    }

    CHECK (gesture::createSlice (pad, 0.5, 2.0, false, 0).command == "range.create");

    //  ITS DOOR IN THE INSPECTOR is its Take, where a sound's is its Waveform; and the foot opens on it.
    const auto doors = model::openersFor ("media", pad, "pad");
    REQUIRE_FALSE (doors.empty());
    CHECK (doors.front().name == "take");
    CHECK (model::openersFor ("media", pad).front().name == "waveform");
    CHECK (model::inspect (*rig.publish (10), pad).panels.front().name == "take");

    const auto foot = model::readFoot (*rig.publish (10), { model::Subject::Kind::take, pad });
    CHECK (foot.take.present);
    CHECK (foot.take.pad);
    CHECK (foot.notice.empty());

    //  UNDER THE LOCK it is read and said, and not changed.
    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
    reading = readNow (11, pad);
    CHECK_FALSE (reading.mayEditPad());
    CHECK_FALSE (reading.mayDragSlice());
    CHECK (model::takePanelWords (reading).ends_with ("The show is locked: unlock it to change the slice or the repeats."));

    //  A MIC CUE'S PANEL SAYS ITS STEP TOO, and the card holds them all.
    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "false").ok);
    const auto mic = readNow (12, "TK000002");
    CHECK_FALSE (mic.pad);
    CHECK (model::takeNextStep (mic).starts_with ("GO a mic cue on Looper to loop this take or add to it."));

    const auto card = model::takeHelpWords();
    for (const auto* word : { "SAMPLING LIVE", "Pad from loop", "Once, Repeat or For ever", "Keep as cue", "sampler group" })
        CHECK (card.find (word) != std::string::npos);
}

//==============================================================================
/*  DOH! IN THE DESKTOP CLIENT (PRD §3.32, D1, 2026-10-01): its refusals are
    sentences on the transport's line, its button names the GO it would take
    back while the window is open, its step reads as a word in the history, and
    its setting is read off the rows of the devices and the cues. Each failed
    before D1: no such words, no gesture, no rows. */
TEST_CASE ("client: Doh!'s refusals are sentences, its step is a word, and its button names the GO it would take back")
{
    model::TransportReading reading;
    reading.dohWindow = "10";

    reading.lastError = "5500 27 window too-late go.doh";
    CHECK (reading.errorLine() == "Doh! ignored: the last GO is too long ago to take back (Show settings > Playback)");

    reading.dohWindow = "0";
    CHECK (reading.errorLine() == "Doh! is off (Show settings > Playback)");
    reading.dohWindow = "10";

    reading.lastError = "5500 27 window nothing-to-take-back go.doh";
    CHECK (reading.errorLine() == "Doh! ignored: there is no GO it can take back");

    //  The author's own sentence.
    reading.lastError = "5500 27 window trigger-after-go go.doh";
    CHECK (reading.errorLine() == "Doh! ignored: a trigger fired after the last GO");

    reading.lastError = "5500 27 window too-soon go.doh";
    CHECK (reading.errorLine() == "Doh! ignored: pressed again too soon (Show settings > Playback)");

    //  The GO's own bounce keeps its words.
    reading.lastError = "5500 27 window too-soon go";
    CHECK (reading.errorLine() == "GO ignored: too soon after the last one (Show settings > Playback)");

    //  One named command, nothing else (§4.11).
    const auto doh = gesture::doh();
    CHECK (doh.command == "go.doh");
    CHECK (doh.args.empty());

    /*  THE BUTTON NAMES THE CUE while the GO is still inside the window, and is
        plain "Doh!" otherwise - read off the engine's tick, never a clock of
        this window's own. */
    reading.tick = "1100";
    reading.doh = "7K2QM9X4 B3N8R5TW 1000";
    reading.dohCue = "12";
    CHECK (reading.dohCaption() == "Doh! 12");

    reading.tick = "1500";
    CHECK (reading.dohCaption() == "Doh!");

    reading.tick = "1100";
    reading.doh.clear();
    CHECK (reading.dohCaption() == "Doh!");

    //  Its step in the history, and a press's.
    CHECK (model::originWord ('d') == "Doh!");
    CHECK (model::originWord ('p') == "press");

    /*  AND A DOH! IS NOT A FIRING: the aimed cue's clock is its latest GO, not
        the step that took a GO back. */
    const auto steps = model::readHistory ("900:A1:d 600:B2:g 100:A1:g");
    const auto lines = model::stepsUnder (steps, "A1", 600);
    REQUIRE (lines.size() == 1u);
    CHECK (lines[0].cue == "B2");
    CHECK (lines[0].offset == doctest::Approx (10.0));
}

/*  THE DOH! BUTTON'S OWN COLOUR, FADING AS ITS WINDOW RUNS OUT (the author,
    2026-10-02: "I would display the button in a distinctive colour and fade
    out when the Doh! timer is over"; K7). Open, in its colour, while the last
    GO can still be taken back; fading over the window's last two seconds - half
    the window when it is shorter than four - and over, the idle look and no
    click, from the tick a press would start being refused. All of it read off
    the engine's tick, the GO's tick and the show's window: never a clock of
    this window's own. Failed before K7: the reading had no such answer. */
TEST_CASE ("client: the Doh! button is open, fades as its window runs out, and is over on the engine's tick")
{
    model::TransportReading reading;
    reading.dohWindow = "10";
    reading.doh = "7K2QM9X4 B3N8R5TW 1000";
    reading.dohCue = "12";

    const auto at = [&reading] (const char* tick)
    {
        reading.tick = tick;
        return reading.dohLook();
    };

    //  Nothing to take back: over, and the button plain.
    {
        model::TransportReading none;
        none.tick = "1100";
        CHECK (none.dohLook().phase == model::DohPhase::over);
        CHECK (none.dohLook().strength == doctest::Approx (0.0));
        CHECK (none.dohTip().find ("left") == std::string::npos);
    }

    //  The GO's own tick: open, the colour whole, ten seconds left.
    auto look = at ("1000");
    CHECK (look.phase == model::DohPhase::open);
    CHECK (look.strength == doctest::Approx (1.0));
    CHECK (look.secondsLeft == 10);
    CHECK (reading.dohTip().find ("10 s left") != std::string::npos);

    //  Two seconds before the end, still whole; one tick later, fading.
    look = at ("1400");
    CHECK (look.phase == model::DohPhase::open);
    CHECK (look.strength == doctest::Approx (1.0));
    CHECK (look.secondsLeft == 2);

    look = at ("1401");
    CHECK (look.phase == model::DohPhase::fading);
    CHECK (look.strength == doctest::Approx (0.99));

    look = at ("1450");
    CHECK (look.phase == model::DohPhase::fading);
    CHECK (look.strength == doctest::Approx (0.5));
    CHECK (look.secondsLeft == 1);
    CHECK (reading.dohCaption() == "Doh! 12");

    //  The last tick inside the window: almost idle, still a Doh!.
    look = at ("1499");
    CHECK (look.phase == model::DohPhase::fading);
    CHECK (look.strength == doctest::Approx (0.01));
    CHECK (reading.dohCaption() == "Doh! 12");

    //  The tick a press is refused: over, the idle look, no seconds.
    look = at ("1500");
    CHECK (look.phase == model::DohPhase::over);
    CHECK (look.strength == doctest::Approx (0.0));
    CHECK (look.secondsLeft == 0);
    CHECK (reading.dohCaption() == "Doh!");
    CHECK (reading.dohTip().find ("left") == std::string::npos);

    //  A one-second window fades over its second half.
    reading.dohWindow = "1";
    CHECK (at ("1024").phase == model::DohPhase::open);
    CHECK (at ("1025").phase == model::DohPhase::open);
    CHECK (at ("1026").phase == model::DohPhase::fading);
    CHECK (at ("1026").strength == doctest::Approx (24.0 / 25.0));
    CHECK (at ("1049").phase == model::DohPhase::fading);
    CHECK (at ("1050").phase == model::DohPhase::over);

    //  Doh! switched off: always over.
    reading.dohWindow = "0";
    CHECK (at ("1000").phase == model::DohPhase::over);

    //  A tick older than the GO's - a reading behind the record - is not open.
    reading.dohWindow = "10";
    CHECK (at ("999").phase == model::DohPhase::over);

    /*  AND ITS COLOUR IS ITS OWN: a token of the theme, neither GO's yellow,
        PANIC's red, the standby's amber nor the grey of a GO with no audio. */
    const model::Theme theme;
    const auto& names = model::Theme::colourNames();
    CHECK (std::find (names.begin(), names.end(), "doh") != names.end());

    for (const auto* other : { "go", "go-idle", "failed", "standby" })
        CHECK_MESSAGE (theme.colour ("doh") != theme.colour (other), other);
}

TEST_CASE ("client: Doh!'s choice on an OSC or a MIDI cue says what its device says, and writes the cue's own row")
{
    Rig rig;

    const auto dohField = [&rig] (std::int64_t tick, const std::string& cue, const char* last)
    {
        const auto inspection = model::inspect (*rig.publish (tick), cue);
        model::Field found;
        auto seenLast = false;
        auto afterLast = false;

        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
            {
                if (field.name == last)
                    seenLast = true;

                if (field.name == "doh")
                {
                    found = field;
                    afterLast = seenLast;
                }
            }

        CHECK (afterLast);
        return found;
    };

    const std::string light = "N4T9B2QF";
    rig.apply (1, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                 osc::Value::string ("osc"), osc::Value::string ("Desk go"),
                 osc::Value::string (light) });
    rig.apply (2, "window", "node.set",
               { osc::Value::string ("/godot/cue/" + light + "/address"),
                 osc::Value::string ("/wfs/source/1/gain") });

    auto field = dohField (3, light, "timeout");
    CHECK (field.label == "on Doh!");
    CHECK (field.address == "/godot/cue/" + light + "/doh");
    CHECK (field.writable);
    REQUIRE (field.choices.size() == 3u);
    CHECK (field.choices[0].first == "device");
    CHECK (field.choices[0].second == "as the device (Meh)");
    CHECK (field.choices[1].first == "takeBack");
    CHECK (field.choices[1].second == "Undo(h)");
    CHECK (field.choices[2].first == "leave");
    CHECK (field.choices[2].second == "Meh");

    rig.apply (4, "window", "node.set",
               { osc::Value::string ("/godot/mount/G1JS4VWE/doh"), osc::Value::string ("takeBack") });
    CHECK (dohField (5, light, "timeout").choices[0].second == "as the device (Undo(h))");

    //  A MIDI cue the same, through its port.
    rig.apply (6, "window", "port.create", { osc::Value::string ("Keys") });
    const auto ports = model::readPorts (*rig.publish (7));
    REQUIRE (ports.size() == 1u);
    CHECK (ports[0].audible == false);
    CHECK (ports[0].doh == "leave");

    const std::string note = "M1D1C0EE";
    rig.apply (8, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                 osc::Value::string ("midi"), osc::Value::string ("Note"),
                 osc::Value::string (note) });
    rig.apply (9, "window", "node.set",
               { osc::Value::string ("/godot/cue/" + note + "/port"), osc::Value::string (ports[0].id) });

    CHECK (dohField (10, note, "wait").choices[0].second == "as the device (Meh)");

    rig.apply (11, "window", "node.set",
               { osc::Value::string ("/godot/port/" + ports[0].id + "/doh"), osc::Value::string ("takeBack") });
    rig.apply (12, "window", "node.set",
               { osc::Value::string ("/godot/port/" + ports[0].id + "/audible"), osc::Value::string ("true") });
    CHECK (dohField (13, note, "wait").choices[0].second == "as the device (Undo(h))");

    const auto after = model::readPorts (*rig.publish (14));
    REQUIRE (after.size() == 1u);
    CHECK (after[0].audible);
    CHECK (after[0].doh == "takeBack");
    CHECK (after[0].dohWord() == "Undo(h)");

    //  And a device's row reads its setting in words.
    const auto devices = model::readDevices (*rig.publish (15));
    REQUIRE (devices.size() == 2u);
    CHECK (devices[0].id == "G1JS4VWE");
    CHECK (devices[0].dohWord() == "Undo(h)");
    CHECK (devices[1].dohWord() == "Meh");
}

TEST_CASE ("client: MIDI ports read in the order the show declares them, a new one last")
{
    /*  The author's round of 2026-11-23: an added port landed at the top of the
        MIDI tab. The rows were read in identifier order, and an identifier is
        random; they are read in `/godot/port/order` now, as the video lists
        read theirs. */
    Rig rig;
    std::int64_t tick = 1;
    std::vector<std::string> made;

    for (const auto* name : { "Lights", "The desk", "Keys", "Synth", "Foldback desk", "Clock" })
    {
        rig.apply (tick++, "window", "port.create", { osc::Value::string (name) });
        const auto ports = model::readPorts (*rig.publish (tick++));
        REQUIRE (ports.size() == made.size() + 1);
        CHECK (ports.back().name == name);
        made.push_back (ports.back().id);
    }

    const auto snapshot = rig.publish (tick++);
    std::string order;

    for (const auto& id : made)
        order += (order.empty() ? "" : " ") + id;

    CHECK (model::text (*snapshot, "/godot/port/order") == order);

    //  And a port taken out leaves the others where they were.
    rig.apply (tick++, "window", "object.delete", { osc::Value::string (made[2]) });
    const auto after = model::readPorts (*rig.publish (tick++));
    REQUIRE (after.size() == 5u);
    CHECK (after[0].name == "Lights");
    CHECK (after[1].name == "The desk");
    CHECK (after[2].name == "Synth");
    CHECK (after[4].name == "Clock");
}

TEST_CASE ("client: Doh!'s rollback row shows what the Doh would send - the device's command, else the previous command - and the engine agrees")
{
    /*  The author, 2026-10-03 (OV-OX): "We could have a default for the device
        that is in the editable Doh rollback field. If the device default is
        left blank then the previous message is in the field and can be edited
        too." The previous command in PLAY order - a group's header, its
        members, its footer - whichever order the file keeps the sections in:
        the footer is made first here, so a walk in file order would differ. */
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto oscCue = [&rig] (const std::string& parent, int at, const char* atom)
    {
        const auto made = rig.document.createCue (parent, at, "osc", "Desk");
        REQUIRE (made.ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + made.id + "/address", "/wfs/x").ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + made.id + "/value", atom).ok);
        return made.id;
    };

    const auto scene = rig.document.createCue (list, 0, "group", "Scene");
    REQUIRE (scene.ok);
    const auto footer = rig.document.createRole (scene.id, "footer");
    REQUIRE (footer.ok);
    oscCue (footer.id, 0, "i:3");
    const auto member = oscCue (scene.id, 0, "i:2");
    const auto header = rig.document.createRole (scene.id, "header");
    REQUIRE (header.ok);
    oscCue (header.id, 0, "i:1");
    const auto target = oscCue (list, 1, "i:9");

    const auto rollbackRow = [&rig, &target] (std::int64_t tick)
    {
        rig.parameters.markStale();
        const auto inspection = model::inspect (*rig.publish (tick), target);
        model::Field found;
        auto afterDoh = false, seenDoh = false;

        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
            {
                if (field.name == "dohRollback")
                {
                    found = field;
                    afterDoh = seenDoh;
                }

                seenDoh = field.name == "doh";
            }

        CHECK (afterDoh);
        return found;
    };

    //  The client's walk is the engine's.
    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);
    CHECK (model::previousCommand (*snapshot, "osc", "G1JS4VWE", member) == "/wfs/x i:1");
    CHECK (cue::rollbackOf (rig.document, member) == "/wfs/x i:1");
    CHECK (model::previousCommand (*snapshot, "osc", "G1JS4VWE", target) == "/wfs/x i:3");
    CHECK (cue::rollbackOf (rig.document, target) == "/wfs/x i:3");

    //  Under Meh, greyed - never read - and still saying what it would be.
    auto row = rollbackRow (2);
    CHECK (row.label == "rollback");
    CHECK (row.writable);
    CHECK_FALSE (row.applies);
    CHECK (row.value.empty());
    CHECK (row.placeholder == "/wfs/x i:3");

    //  Under Undo(h), live.
    REQUIRE (rig.document.setAttribute ("/godot/mount/G1JS4VWE/doh", "takeBack").ok);
    CHECK (rollbackRow (3).applies);

    //  The device's general command stands in for the previous command.
    REQUIRE (rig.document.setAttribute ("/godot/mount/G1JS4VWE/dohRollback", "/wfs/back I").ok);
    CHECK (rollbackRow (4).placeholder == "/wfs/back I");
    CHECK (model::readDevices (*rig.publish (5))[0].dohRollback == "/wfs/back I");

    //  And the cue's own, typed, is its value: nothing stands in for it.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + target + "/dohRollback", "/wfs/x i:8").ok);
    row = rollbackRow (6);
    CHECK (row.value == "/wfs/x i:8");
    CHECK (row.placeholder.empty());

    //  A cue that overrides to Meh greys it again, whatever its device says.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + target + "/doh", "leave").ok);
    CHECK_FALSE (rollbackRow (7).applies);
}

TEST_CASE ("client: the Doh! button names the GO the engine would take back, and stops naming it once a Doh, a fire by name or a jump has spent it")
{
    /*  END TO END (namespace draft §24.4): the engine publishes what Doh!
        would take back at `/godot/list/doh`, and the transport reads the cue's
        number off the same snapshot - "Doh! 1" after a GO on cue 1. Every road
        that spends that GO clears it, so the button never names a GO a press
        would be refused for. A net for the path the case above feeds by hand. */
    Engine engine;
    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (fixtureBundle(), document).ok);
    REQUIRE (document.setAttribute ("/godot/list/goDebounce", "0").ok);

    cue::RunTable runs;
    cue::Focus focus;
    auto runIds = doc::IdRegistry::withSeed (7);
    cue::Runner runner { document, runs, runIds, focus };

    doc::registerDocumentCommands (engine.commands(), document);
    cue::registerCueCommands (engine.commands(), document, focus);
    cue::registerRunCommands (engine.commands(), runs);
    cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

    MountTable mounts;
    ParameterTree parameters { document, engine.commands(), mounts, runs };
    parameters.setListState (&runner.listState());

    std::int64_t tick = 0;

    const auto press = [&] (const std::string& command, std::vector<osc::Value> args)
    {
        REQUIRE (engine.submit ("cli", command, std::move (args)));
        runner.beforeTick (engine, tick);
        engine.processTick (tick++);
    };

    const auto caption = [&]
    {
        parameters.markStale();
        EngineState state;
        state.tick = tick;
        return model::readTransport (*parameters.publish (tick, state)).dohCaption();
    };

    CHECK (caption() == "Doh!");                             // no GO yet

    press ("go", {});
    CHECK (caption() == "Doh! 1");                           // "House to half", cue 1

    SUBCASE ("a Doh spends it")
    {
        press ("go.doh", {});
    }

    SUBCASE ("a fire by name on its list makes a press refused, so it is spent")
    {
        press ("cue.fire", { osc::Value::string ("E4GP6QSC") });
    }

    SUBCASE ("a jump on its list forgets it")
    {
        press ("list.aim", { osc::Value::string ("7K2QM9X4"), osc::Value::string ("B3N8R5TW"),
                             osc::Value::float64 (0.0) });
        press ("list.loadToTime", { osc::Value::string ("7K2QM9X4") });
    }

    CHECK (caption() == "Doh!");
}

/*  WHAT THE NEXT GO CARRIES ON (2026-10-02, Doh! D2, namespace draft §24.12):
    a cue Doh! paused is carried on by the next GO from where it was, and the
    standby says so beside its name - in words, at the second it carries on
    from, or plainly for a mic, which has no position - and the Doh! button's
    tooltip says that a second press starts it from the top instead. It could
    not be built before D2: the reading had no `resume`. */
TEST_CASE ("client: the standby says where the next GO carries a paused cue on, and Doh! says a second press forgets it")
{
    model::TransportReading reading;
    reading.standbyId = "B3N8R5TW";
    reading.standbyName = "Thunder";
    reading.standbyKind = "media";
    reading.tick = "2000";

    CHECK (reading.standbyLine() == "Thunder  media");

    reading.resume = "B3N8R5TW 8.42";
    CHECK (reading.standbyLine() == "Thunder  media  resumes at 0:08");

    reading.resume = "B3N8R5TW 125";
    CHECK (reading.standbyLine() == "Thunder  media  resumes at 2:05");

    reading.resume = "B3N8R5TW";
    CHECK (reading.standbyLine() == "Thunder  media  resumes");

    //  Another cue paused on the list is not this standby's.
    reading.resume = "Q7WD2M4K 3";
    CHECK (reading.standbyLine() == "Thunder  media");

    /*  The button, over - nothing to take back. A paused cue standing on the
        focused list is not enough (D2's review, MY): the press acts on the
        resume the engine names, on the list of the last Doh, whichever list
        has the focus. */
    reading.resume = "B3N8R5TW 8.42";
    CHECK (reading.dohLook().phase == model::DohPhase::over);
    CHECK_FALSE (reading.dohClickable());
    CHECK (reading.dohTip().find ("Nothing to take back") != std::string::npos);

    //  The engine names another list's cue: that is the one the tooltip names.
    reading.dohForget = "LQ4X8MZT Q7WD2M4K";
    reading.dohForgetCue = "7";
    CHECK (reading.dohClickable());
    CHECK (reading.dohTip().find ("carries 7 on") != std::string::npos);
    CHECK (reading.dohTip().find ("start it from the top") != std::string::npos);

    reading.dohForget.clear();
    reading.dohForgetCue.clear();
    CHECK_FALSE (reading.dohClickable());
}

/*  THE DOH NOTICE (2026-10-03, Doh! D4, namespace draft §24.14): what the last
    Doh put back and what it left, in front of the operator on the transport's
    line - the engine's one sentence, `/godot/list/dohReport`, opening with
    "Doh!". A refusal newer than the report takes the line back. Each failed
    before D4: the reading had no notice. (2026-10-03, D4's review, OJ: what an
    outage makes wait is the ENGINE's to say now, on the same readout, and only
    for a press it accepted - the client's own sentence, shown for refused
    presses too, is gone; the case keeps the sentence as the engine spells it.) */
TEST_CASE ("client: the Doh notice says the last Doh's report, a newer refusal takes the line, and an outage says what waits")
{
    model::TransportReading reading;
    reading.listId = "7K2QM9X4";
    reading.listName = "Show";
    reading.status = "running";

    CHECK (reading.dohNotice().empty());                     // no Doh yet

    reading.dohReport = "7K2QM9X4 1200 Note: MIDI to Keys could not be taken back - the next GO sends it again";
    reading.dohReportList = "Show";
    CHECK (reading.dohNotice() == "Doh!: Note: MIDI to Keys could not be taken back - the next GO sends it again");

    //  A refusal from before the report is older news; one after it takes the line.
    reading.lastError = "1150 27 window too-soon go";
    CHECK (reading.dohNotice() == "Doh!: Note: MIDI to Keys could not be taken back - the next GO sends it again");

    reading.lastError = "1300 31 window not-a-stop standby.set";
    CHECK (reading.dohNotice().empty());
    CHECK (reading.errorLine() == "standby.set refused: not-a-stop");

    //  A report after that refusal - a relaunch's, later - is the news again.
    reading.dohReport = "7K2QM9X4 1400 Scene: comes back once it has ended, unless a GO comes first";
    CHECK (reading.dohNotice() == "Doh!: Scene: comes back once it has ended, unless a GO comes first");

    //  An outage: the engine's pending sentence, read as any report.
    reading.status = "noClock";
    reading.dohReport = "7K2QM9X4 1500 the pointer is back; what it puts back comes when the audio returns";
    CHECK (reading.dohNotice() == "Doh!: the pointer is back; what it puts back comes when the audio returns");
}

TEST_CASE ("client: the Doh notice names the devices left to their operators, whole, in the engine's order")
{
    /*  The author, 2026-10-01: what reached the light board is the light
        operator's - so the notice says it whole, in words, the device and its
        cues. (2026-10-03, D4's review, OL: the left items FIRST is the engine's
        order now, composed so - the client's split on "; " cut a cue name that
        holds one, and is gone. The notice shows the sentence as it came.) */
    model::TransportReading reading;
    reading.listId = "7K2QM9X4";
    reading.listName = "Show";

    reading.dohReport = "7K2QM9X4 1200 Lighting desk: Q12, Q13 - left to its operator, not sent again";
    reading.dohReportList = "Show";
    CHECK (reading.dohNotice() == "Doh!: Lighting desk: Q12, Q13 - left to its operator, not sent again");

    //  A cue whose name holds "; " - and a "left to its operator" in another's.
    reading.dohReport = "7K2QM9X4 1200 Lighting desk: Q12; the flash, Q13 - left to its operator, not sent again; "
                        "Note: MIDI to Keys could not be taken back - the next GO sends it again";
    CHECK (reading.dohNotice() == "Doh!: Lighting desk: Q12; the flash, Q13 - left to its operator, not sent again; "
                                  "Note: MIDI to Keys could not be taken back - the next GO sends it again");
}

TEST_CASE ("client: the Doh notice is shown whatever list has the focus, opening with the list's name when it is another")
{
    /*  Red team C, minor 4: the Doh acts on the list of the last GO, not on the
        focused one, and a report shown only for the focused list told the light
        department nothing when the focus sat elsewhere. End to end: the engine's
        readout, read off a published tree, with the focus moved between the
        two lists. */
    Engine engine;
    doc::ShowDocument document;
    REQUIRE (doc::Bundle::open (fixtureBundle(), document).ok);

    cue::RunTable runs;
    cue::Focus focus;
    auto runIds = doc::IdRegistry::withSeed (7);
    cue::Runner runner { document, runs, runIds, focus };

    doc::registerDocumentCommands (engine.commands(), document);
    cue::registerCueCommands (engine.commands(), document, focus);
    cue::registerRunCommands (engine.commands(), runs);
    cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

    MountTable mounts;
    ParameterTree parameters { document, engine.commands(), mounts, runs };
    parameters.setListState (&runner.listState());

    const auto other = document.createList ("Act 2").id;
    std::int64_t tick = 0;

    const auto press = [&] (const std::string& command, std::vector<osc::Value> args)
    {
        REQUIRE (engine.submit ("cli", command, std::move (args)));
        runner.beforeTick (engine, tick);
        REQUIRE (engine.processTick (tick++).rejected == 0);
    };

    const auto reading = [&]
    {
        parameters.markStale();
        EngineState state;
        state.tick = tick;
        return model::readTransport (*parameters.publish (tick, state));
    };

    const auto fixtureList = model::text (*parameters.publish (tick, EngineState {}), "/godot/list/7K2QM9X4/name");
    REQUIRE_FALSE (fixtureList.empty());

    press ("list.focus", { osc::Value::string (other) });
    REQUIRE (reading().listId == other);
    CHECK (reading().dohNotice().empty());

    //  The report is on the fixture's list; the focus on Act 2.
    press ("list.dohReport", { osc::Value::string ("7K2QM9X4"),
                               osc::Value::string ("Lighting desk: Q12 - left to its operator, not sent again") });
    const auto first = reading();
    CHECK (first.dohNotice() == "Doh! on " + fixtureList + ": Lighting desk: Q12 - left to its operator, not sent again");

    //  The focus on the report's own list: no list's name.
    press ("list.focus", { osc::Value::string ("7K2QM9X4") });
    CHECK (reading().dohNotice() == "Doh!: Lighting desk: Q12 - left to its operator, not sent again");

    /*  A later report - a relaunch's - is another reading. (2026-10-03, D4's
        review, OK: APPENDED to the Doh's, which it replaced until then - the
        light department's news must not vanish before anybody read it.) */
    press ("list.dohReport", { osc::Value::string ("7K2QM9X4"),
                               osc::Value::string ("Scene: put back at 0:12"), osc::Value::boolean (true) });
    const auto later = reading();
    CHECK (later.dohReport != first.dohReport);
    CHECK (later.dohNotice() == "Doh!: Lighting desk: Q12 - left to its operator, not sent again; then: Scene: put back at 0:12");

    //  A report that is not a relaunch's replaces; an empty one clears (OJ).
    press ("list.dohReport", { osc::Value::string ("7K2QM9X4"), osc::Value::string ("Sub: put back") });
    CHECK (reading().dohNotice() == "Doh!: Sub: put back");

    press ("list.dohReport", { osc::Value::string ("7K2QM9X4"), osc::Value::string ("") });
    CHECK (reading().dohNotice().empty());
    CHECK (reading().dohReport.empty());
}

TEST_CASE ("client: a fade's mixer has a strip per slider, lit where the fade moves it, and its EQ is the target's with the fade's rows over it")
{
    /*  Namespace draft §26, PG and PH: the level, the speed of a file, and a
        send into every mix; a strip the fade moves carries where it goes, one
        it leaves alone what the target holds now. */
    Rig rig;

    const auto media = rig.document.createCue ("7K2QM9X4", 0, "media", "Rain");
    REQUIRE (media.ok);
    const auto bus = rig.document.createBus ("mix", 2);
    REQUIRE (bus.ok);
    REQUIRE (rig.document.createSend (media.id, bus.id, {}, "-10").ok);

    const auto fade = rig.document.createCue ("7K2QM9X4", 1, "fade", "Rain away");
    REQUIRE (fade.ok);

    const auto set = [&rig, &fade] (const char* row, const std::string& value)
    {
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade.id + "/" + row, value).ok);
    };

    set ("target", media.id);
    set ("sends", bus.id + ":-30");
    set ("eq", "eqB2Gain:-6");
    set ("dyn", "dynThreshold:-35 dynRatio:8");

    auto mix = model::readFadeMix (*rig.publish (1), fade.id);
    REQUIRE (mix.present);
    REQUIRE (mix.strips.size() >= 3u);

    CHECK (mix.strips[0].kind == "level");
    CHECK (mix.strips[0].moved);
    CHECK (mix.strips[0].switchAddress == "/godot/cue/" + fade.id + "/levelOn");

    CHECK (mix.strips[1].kind == "speed");
    CHECK_FALSE (mix.strips[1].moved);
    CHECK (mix.strips[1].value == doctest::Approx (1.0));

    const auto& send = mix.strips.back();
    CHECK (send.kind == "send");
    CHECK (send.busId == bus.id);
    CHECK (send.moved);
    CHECK (send.value == doctest::Approx (-30.0));
    CHECK (send.address == "/godot/cue/" + fade.id + "/moves/send/" + bus.id);

    //  Its place (§113, BCK): a door where the shape has a lean, none where it has none.
    CHECK (send.leanAddress.empty() == (send.placement == "none"));
    CHECK_FALSE (send.leanMoved);

    REQUIRE (mix.moves.size() == 3u);
    CHECK (mix.moves[0].entry == "eq/eqB2Gain");
    CHECK (mix.moves[0].label == "EQ Band 2 gain");
    CHECK (mix.moves[0].valueText == "-6.0 dB");

    //  The dynamics numbers it moves, after the EQ's, in the panel's order and its words (§141, BIF).
    CHECK (mix.moves[1].entry == "dyn/dynThreshold");
    CHECK (mix.moves[1].label == "Dynamics threshold");
    CHECK (mix.moves[1].valueText == "-35.0 dB");
    CHECK (mix.moves[1].address == "/godot/cue/" + fade.id + "/moves/dyn/dynThreshold");
    CHECK (mix.moves[2].entry == "dyn/dynRatio");
    CHECK (mix.moves[2].valueText == "8.0:1");

    //  The send cleared from the list: the strip stays, unlit, at the cue's own -10.
    set ("sends", "");
    rig.parameters.markStale();
    mix = model::readFadeMix (*rig.publish (2), fade.id);
    CHECK_FALSE (mix.strips.back().moved);
    CHECK (mix.strips.back().value == doctest::Approx (-10.0));

    //  The EQ the panel draws on the fade: the target's, with band two at the fade's -6.
    const auto eq = model::readFadeEq (*rig.publish (3), fade.id);
    REQUIRE (eq.present);
    CHECK (eq.fadeId == fade.id);
    CHECK (eq.fadeMoves.count ("eqB2Gain") == 1u);
    CHECK (eq.settings.band[1].gain == doctest::Approx (-6.0f));

    //  The stage the Dynamics panel draws on the fade: the target's, with the fade's numbers over it.
    const auto dyn = model::readFadeDyn (*rig.publish (3), fade.id);
    REQUIRE (dyn.present);
    CHECK (dyn.fadeId == fade.id);
    CHECK (dyn.fadeMoves.size() == 2u);
    CHECK (dyn.settings.thresholdDb == doctest::Approx (-35.0f));
    CHECK (dyn.settings.ratio == doctest::Approx (8.0f));
    CHECK (dyn.settings.attackMs == doctest::Approx (10.0f));          // the target's own
    CHECK (model::dynRowAt (dyn, "dynThreshold") == "/godot/cue/" + media.id + "/dynThreshold");

    //  And the lists are the mixer's, not the inspector's.
    const auto panel = model::inspect (*rig.publish (4), fade.id);
    CHECK (rowIn (panel, "sends") == nullptr);
    CHECK (rowIn (panel, "eq") == nullptr);
    CHECK (rowIn (panel, "dyn") == nullptr);
    CHECK (rowIn (panel, "fx") == nullptr);

    //  A plugin window on a fade is routed by an identifier no Fx can have.
    CHECK (model::fadeOfEditorId (model::fadeEditorId (fade.id)) == fade.id);
    CHECK (model::fadeOfEditorId ("FX000001").empty());

    //  The speed's throw: nought at the bottom, one in the middle, twenty at the top.
    CHECK (model::fractionForSpeed (0.0) <= 0.0);
    CHECK (model::fractionForSpeed (1.0) == doctest::Approx (0.5).epsilon (0.01));
    CHECK (model::speedForFraction (1.0) == doctest::Approx (20.0));
    CHECK (model::speedForFraction (model::fractionForSpeed (0.5)) == doctest::Approx (0.5));
}

//==============================================================================
/*  THE NIGGLES OF 2026-10-07 (namespace draft §39). */
TEST_CASE ("client: a sampler group takes sounds and pictures as members, a sound locked to a movie only beside it, and its header stays free (§39, §49)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto pads = rig.document.createCue (list, 0, "group", "Pads");
    REQUIRE (pads.ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + pads.id + "/mode", "sampler").ok);

    const auto parentOf = [&rig] (const std::string& id)
    {
        return rig.document.findById (id).getParent()[juce::Identifier ("id")].toString().toStdString();
    };

    const auto indexOf = [&rig] (const std::string& id)
    {
        const auto node = rig.document.findById (id);
        return node.getParent().indexOf (node);
    };

    /*  A SOUND IS A MEMBER, AND SINCE §49 A PICTURE OF EVERY KIND (AAZ); a memo,
        a group and a mic are not. */
    CHECK (rig.document.createCue (pads.id, 0, "media", "Thunder").ok);

    for (const auto* source : { "fill", "mask", "picture", "movie", "capture" })
    {
        INFO ("a " << source);
        CHECK (rig.document.createCue (pads.id, 0, "video", source, {}, { { "source", source } }).ok);
    }

    CHECK_FALSE (rig.document.createCue (pads.id, 0, "memo", "Note").ok);
    CHECK_FALSE (rig.document.createCue (pads.id, 0, "group", "Inner").ok);
    CHECK_FALSE (rig.document.createCue (pads.id, 0, "mic", "Voice").ok);

    //  Moved in: the same answer.
    const auto picture = rig.document.createCue (list, 1, "video", "Sun");
    const auto sound = rig.document.createCue (list, 2, "media", "Rain");
    REQUIRE (picture.ok);
    REQUIRE (sound.ok);
    CHECK (rig.document.move (picture.id, pads.id, 0).ok);
    CHECK (rig.document.move (sound.id, pads.id, 0).ok);

    /*  A MOVIE MOVED IN TAKES ITS SOUND WITH IT, straight after it - a dual cue
        moves as one (37.5, WM). */
    const auto movie = rig.document.createCue (list, 1, "video", "Clip", {}, { { "source", "movie" } });
    REQUIRE (movie.ok);
    const auto itsSound = rig.document.createCue (list, 2, "media", "Clip sound", {}, { { "lockedTo", movie.id } });
    REQUIRE (itsSound.ok);

    CHECK (rig.document.move (movie.id, pads.id, 0).ok);
    CHECK (parentOf (itsSound.id) == pads.id);
    CHECK (indexOf (itsSound.id) == indexOf (movie.id) + 1);

    /*  A SOUND LOCKED TO A MOVIE ALONE IS ITS MOVIE'S, never a strip's (ABE):
        refused while its movie is elsewhere, let in once its movie is a member. */
    const auto other = rig.document.createCue (list, 1, "video", "Other", {}, { { "source", "movie" } });
    REQUIRE (other.ok);
    const auto apart = rig.document.createCue (list, 3, "media", "Other sound", {}, { { "lockedTo", other.id } });
    REQUIRE (apart.ok);

    CHECK_FALSE (rig.document.move (apart.id, pads.id, 0).ok);
    CHECK_FALSE (rig.document.createCue (pads.id, 0, "media", "Stray", {}, { { "lockedTo", other.id } }).ok);

    CHECK (rig.document.move (other.id, pads.id, 0).ok);
    CHECK (rig.document.move (apart.id, pads.id, 1).ok);
    CHECK (rig.document.createCue (pads.id, 2, "media", "Second sound", {}, { { "lockedTo", other.id } }).ok);

    /*  PASTED: a movie and its sound copied together come in together - the
        sound locked to the copy, under its new name. */
    const auto copied = rig.document.fragmentOf ({ movie.id, itsSound.id });
    REQUIRE_FALSE (copied.empty());
    CHECK (rig.document.paste (pads.id, 0, copied, {}).ok);

    //  A sound alone comes in where its movie is a member, and not where it is not.
    const auto loneCopy = rig.document.fragmentOf ({ apart.id });
    REQUIRE_FALSE (loneCopy.empty());
    CHECK (rig.document.paste (pads.id, 0, loneCopy, {}).ok);

    const auto outside = rig.document.createCue (list, 1, "video", "Outside", {}, { { "source", "movie" } });
    REQUIRE (outside.ok);
    const auto outsideSound = rig.document.createCue (list, 2, "media", "Outside sound", {},
                                                      { { "lockedTo", outside.id } });
    REQUIRE (outsideSound.ok);
    const auto strayCopy = rig.document.fragmentOf ({ outsideSound.id });
    REQUIRE_FALSE (strayCopy.empty());
    CHECK_FALSE (rig.document.paste (pads.id, 0, strayCopy, {}).ok);

    //  The header is the group's preparation, and takes anything.
    const auto header = rig.document.createRole (pads.id, "header");
    REQUIRE (header.ok);
    CHECK (rig.document.createCue (header.id, 0, "video", "Blackout").ok);
    CHECK (rig.document.createCue (header.id, 0, "memo", "Load").ok);

    /*  A NEW SAMPLER MADE FROM PICKED CUES: pictures are welcome; a sound locked
        to a movie only with its movie picked too, and then it stays straight
        after its movie rather than being moved again to the end. */
    const auto stars = rig.document.createCue (list, 1, "video", "Stars");
    REQUIRE (stars.ok);
    CHECK (rig.document.groupSelection ({ stars.id }, {}, { { "mode", "sampler" } }).ok);

    const auto third = rig.document.createCue (list, 1, "video", "Third", {}, { { "source", "movie" } });
    REQUIRE (third.ok);
    const auto thirdSound = rig.document.createCue (list, 2, "media", "Third sound", {}, { { "lockedTo", third.id } });
    REQUIRE (thirdSound.ok);
    const auto after = rig.document.createCue (list, 3, "media", "After");
    REQUIRE (after.ok);

    CHECK_FALSE (rig.document.groupSelection ({ thirdSound.id }, {}, { { "mode", "sampler" } }).ok);

    const auto bank = rig.document.groupSelection ({ third.id, thirdSound.id, after.id }, {}, { { "mode", "sampler" } });
    REQUIRE (bank.ok);
    CHECK (parentOf (thirdSound.id) == bank.id);
    CHECK (indexOf (thirdSound.id) == indexOf (third.id) + 1);
    CHECK (indexOf (after.id) == indexOf (thirdSound.id) + 1);
}

TEST_CASE ("client: a drag of anything but a sound or a picture into or among a sampler's members is refused in words (§39, §49)")
{
    model::Row dragged;
    dragged.rowKind = model::RowKind::cue;
    dragged.id = "MEM00001";
    dragged.kind = "memo";
    dragged.name = "Moon";
    dragged.parent = "7K2QM9X4";

    model::Row sampler;
    sampler.rowKind = model::RowKind::cue;
    sampler.id = "SMP00001";
    sampler.kind = "group";
    sampler.isGroup = true;
    sampler.mode = "sampler";
    sampler.parent = "7K2QM9X4";

    //  A memo, into the sampler on its row: refused, in words.
    const auto into = model::dropFor (sampler, dragged, 0.5);
    CHECK (into.kind == model::DropKind::none);
    CHECK (into.refused.find ("a sampler plays sounds and pictures") != std::string::npos);
    CHECK (into.refused.find ("Moon") != std::string::npos);

    //  After one of its members.
    model::Row member;
    member.rowKind = model::RowKind::cue;
    member.id = "MED00001";
    member.kind = "media";
    member.parent = sampler.id;
    member.memberOfSampler = true;
    member.indexInParent = 0;

    CHECK_FALSE (model::dropFor (member, dragged, 0.9).refused.empty());

    //  A sound goes in, and since §49 a picture.
    for (const auto* kind : { "media", "video" })
    {
        INFO (kind);
        dragged.kind = kind;
        CHECK (model::dropFor (member, dragged, 0.9).refused.empty());
        CHECK (model::dropFor (sampler, dragged, 0.5).kind == model::DropKind::into);
    }

    //  But not a sound locked to a movie, alone: it goes where its movie goes.
    dragged.kind = "media";
    dragged.lockedTo = "VID00002";
    const auto locked = model::dropFor (sampler, dragged, 0.5);
    CHECK (locked.refused.find ("goes where its movie goes") != std::string::npos);
}

TEST_CASE ("client: a movie's row shows its speed as a sound's does, and its time at that speed (§39)")
{
    model::Row movie;
    movie.kind = "video";
    movie.rate = "0.5";

    const auto marks = model::marksFor (movie);
    REQUIRE_FALSE (marks.empty());
    CHECK (marks[0].icon == model::Icon::speed);
    CHECK (marks[0].meaning == "plays at " + marks[0].text);

    //  At one, nothing to say.
    movie.rate = "1";
    CHECK (model::marksFor (movie).empty());
}

TEST_CASE ("client: the window says audio for a media cue, and every other kind is its own word (§39, WZ)")
{
    CHECK (model::kindWord ("media") == "audio");
    CHECK (model::kindWord ("video") == "video");
    CHECK (model::kindWord ("mic") == "mic");

    //  The kind the engine is asked for is unchanged.
    const auto& kinds = model::cueKinds();
    CHECK (std::find (kinds.begin(), kinds.end(), "media") != kinds.end());
}

TEST_CASE ("client: a DCA's strip says A, V or AV for what is assigned to it, and nothing for nothing (§39)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto sounds = rig.document.createDca ("Sounds");
    const auto pictures = rig.document.createDca ("Pictures");
    const auto both = rig.document.createDca ("Both");
    const auto empty = rig.document.createDca ("Empty");
    const auto outer = rig.document.createDca ("Outer");
    REQUIRE (sounds.ok);
    REQUIRE (pictures.ok);
    REQUIRE (both.ok);
    REQUIRE (empty.ok);
    REQUIRE (outer.ok);

    const auto rain = rig.document.createCue (list, 0, "media", "Rain");
    const auto moon = rig.document.createCue (list, 1, "video", "Moon");
    const auto group = rig.document.createCue (list, 2, "group", "Scene");
    REQUIRE (rain.ok);
    REQUIRE (moon.ok);
    REQUIRE (group.ok);

    const auto inside = rig.document.createCue (group.id, 0, "video", "Stars");
    const auto alsoInside = rig.document.createCue (group.id, 1, "media", "Wind");
    REQUIRE (inside.ok);
    REQUIRE (alsoInside.ok);

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rain.id + "/dca", sounds.id).ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + moon.id + "/dca", pictures.id).ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + group.id + "/dca", both.id).ok);

    //  A DCA inside another hands its contents up.
    REQUIRE (rig.document.setAttribute ("/godot/dca/" + pictures.id + "/dca", outer.id).ok);

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);
    const auto contents = surface::dcaContents (*snapshot);

    const auto lettersOf = [&contents] (const std::string& dca)
    {
        const auto found = contents.find (dca);
        return std::string (found != contents.end() ? surface::contentLetters (found->second) : std::string_view {});
    };

    CHECK (lettersOf (sounds.id) == "A");
    CHECK (lettersOf (pictures.id) == "V");
    CHECK (lettersOf (both.id) == "AV");
    CHECK (lettersOf (empty.id).empty());
    CHECK (lettersOf (outer.id) == "V");
}

TEST_CASE ("client: a canvas's DCA curve is read and said signed, to the tenth, under either locale (§109, BBP)")
{
    Rig rig;

    const auto canvas = rig.document.createCanvas ("Stage");
    REQUIRE (canvas.ok);

    rig.parameters.markStale();
    auto rows = model::readCanvases (*rig.publish (1));
    REQUIRE (rows.size() == 1);
    CHECK (rows[0].curve == doctest::Approx (0.0));
    CHECK (rows[0].curveWord() == "0 %");

    REQUIRE (rig.document.setAttribute ("/godot/canvas/" + canvas.id + "/dcaCurve", "-7.5").ok);
    rig.parameters.markStale();
    rows = model::readCanvases (*rig.publish (2));
    REQUIRE (rows.size() == 1);
    CHECK (rows[0].curve == doctest::Approx (-7.5));
    CHECK (rows[0].curveWord() == "-7.5 %");

    rows[0].curve = 20.0;
    CHECK (rows[0].curveWord() == "+20 %");
}

TEST_CASE ("client: an output's zones are read bottom first, a warp the wrong size is the whole output, and a split keeps the shape (§40)")
{
    Rig rig;

    const auto canvas = rig.document.createCanvas ("Stage");
    REQUIRE (canvas.ok);
    const auto output = rig.document.createVideoOutput ("Face", canvas.id);
    REQUIRE (output.ok);
    const auto first = rig.document.createZone (output.id, canvas.id);
    const auto second = rig.document.createZone (output.id, {});
    REQUIRE (first.ok);
    REQUIRE (second.ok);

    REQUIRE (rig.document.setAttribute ("/godot/zone/" + first.id + "/blend", "screen").ok);
    REQUIRE (rig.document.setAttribute ("/godot/zone/" + first.id + "/opacity", "40").ok);
    REQUIRE (rig.document.setAttribute ("/godot/zone/" + first.id + "/mesh", "0.1 0.1 0.5 0 0 1 0.5 0.9").ok);
    REQUIRE (rig.document.setAttribute ("/godot/zone/" + second.id + "/mesh", "0 0 1").ok);

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);

    CHECK (model::text (*snapshot, "/godot/zone/" + first.id + "/output") == output.id);

    const auto zones = model::readZones (*snapshot, output.id);
    REQUIRE (zones.size() == 2);
    CHECK (zones[0].id == first.id);
    CHECK (zones[0].canvas == canvas.id);
    CHECK (zones[0].blend == "screen");
    CHECK (zones[0].opacity == doctest::Approx (40.0));
    CHECK (zones[0].warp.x[0] == doctest::Approx (0.1));
    CHECK_FALSE (zones[0].warp.isWhole());

    //  Three numbers for a two by two grid: the whole output, as the renderer reads it.
    CHECK (zones[1].warp.isWhole());
    CHECK (zones[1].blend == "normal");

    const auto outputs = model::readVideoOutputs (*snapshot);
    REQUIRE (outputs.size() == 1);
    CHECK (outputs[0].zones == 2);

    //  The mesh row's text round-trips.
    CHECK (model::warpText (zones[0].warp) == "0.1 0.1 0.5 0 0 1 0.5 0.9");

    //  A split added keeps the corners where they were and puts the new points on the warp.
    const auto finer = model::regridded (zones[0].warp, 3, 2);
    REQUIRE (finer.x.size() == 6);
    CHECK (finer.x[finer.index (0, 0)] == doctest::Approx (0.1));
    CHECK (finer.x[finer.index (2, 0)] == doctest::Approx (0.5));
    CHECK (finer.y[finer.index (2, 1)] == doctest::Approx (0.9));
    CHECK (finer.x[finer.index (1, 0)] > 0.1);
    CHECK (finer.x[finer.index (1, 0)] < 0.5);

    //  The whole output regridded is still the whole output.
    CHECK (model::regridded (model::WarpPoints::whole(), 4, 3).isWhole());
}

TEST_CASE ("client: the DeckLink cards read as the renderer says them (§71, DL.9)")
{
    const auto found = model::cardsFrom ("fake-1\tGo.dot test card\toutput input internal external 10bit sound16\t1080p50 1080p59.94\t1080p50\n"
                                         "dl-2\tDeckLink Mini Monitor\toutput sound2\t1080i50\t");
    REQUIRE (found.cards.size() == 2);
    CHECK (found.problem.empty());

    const auto& test = found.cards[0];
    CHECK (test.id == "fake-1");
    CHECK (test.name == "Go.dot test card");
    CHECK (test.output);
    CHECK (test.input);
    CHECK (test.internalKey);
    CHECK (test.externalKey);
    CHECK (test.tenBit);
    CHECK (test.soundChannels == 16);
    CHECK (test.sends == std::vector<std::string> { "1080p50", "1080p59.94" });
    CHECK (test.takes == std::vector<std::string> { "1080p50" });

    const auto& monitor = found.cards[1];
    CHECK (monitor.output);
    CHECK_FALSE (monitor.input);
    CHECK_FALSE (monitor.externalKey);
    CHECK (monitor.soundChannels == 2);
    CHECK (monitor.takes.empty());
    CHECK (found.card ("dl-2") == &monitor);
    CHECK (found.card ("dl-9") == nullptr);

    //  Desktop Video missing: no card, and why.
    const auto none = model::cardsFrom ("problem\tDesktop Video is not installed: Blackmagic's drivers, from www.blackmagicdesign.com/support");
    CHECK (none.cards.empty());
    CHECK (none.problem.rfind ("Desktop Video is not installed", 0) == 0);

    CHECK (model::pictureKindWord ("device") == "Video capture");
    CHECK (model::pictureKindWord ("card") == "Video card");
}

TEST_CASE ("client: what brings a picture in read as the renderer says it, offered as Video capture only where something does, said in a row's words (§72, VC.5)")
{
    const auto found = model::capturesFrom ("fake-1\tGo.dot test card\t\t1080p50\n"
                                            "dl-2\tDuo 2 (1)\tDeckLink\t1080p50 1080i50\n"
                                            "cam:fake-1\tGo.dot test camera\tcamera\t720p30 1080p30 640x480p30\n"
                                            "cam:usb-9\tLogitech C920\tcamera\t");
    REQUIRE (found.devices.size() == 4);

    CHECK (found.devices[0].shown() == "Go.dot test card");
    CHECK (found.devices[1].shown() == "DeckLink Duo 2 (1)");
    CHECK (found.devices[1].formats == std::vector<std::string> { "1080p50", "1080i50" });
    CHECK (found.devices[2].maker == "camera");
    CHECK (found.devices[2].formats.size() == 3);
    CHECK (found.devices[3].shown() == "Logitech C920 - camera");
    CHECK (found.devices[3].formats.empty());
    CHECK (found.device ("cam:usb-9") == &found.devices[3]);
    CHECK (found.device ("cam:usb-8") == nullptr);

    //  Video capture is an input's kind only where something brings a picture in.
    const auto here = model::pictureKindsHere();
    CHECK (model::inputKindsHere (model::capturesFrom ({})) == here);

    auto withDevices = model::inputKindsHere (found);
    REQUIRE (withDevices.size() == here.size() + 1);
    CHECK (withDevices.back() == "device");

    //  A row's words: the device with its maker, its format unless Automatic,
    //  or that it is not here.
    const std::string dot = "  \xc2\xb7  ";
    model::VideoInputRow input;
    input.kind = "device";
    input.sender = "cam:usb-9";
    input.videoMode = "auto";
    CHECK (model::captureSummary (input, found) == "Logitech C920 - camera");
    input.sender = "dl-2";
    input.videoMode = "1080i50";
    CHECK (model::captureSummary (input, found) == "DeckLink Duo 2 (1)" + dot + "1080i50");
    input.sender = "cam:usb-7";
    input.videoMode = "auto";
    CHECK (model::captureSummary (input, found) == "a camera not on this machine");
    input.sender = "dl-7";
    CHECK (model::captureSummary (input, found) == "dl-7 (not on this machine)");
}

TEST_CASE ("client: a card output's rows read, neither a display nor a sender, said in a row's words (§71, DL.9)")
{
    Rig rig;

    const auto canvas = rig.document.createCanvas ("Stage");
    REQUIRE (canvas.ok);
    const auto output = rig.document.createVideoOutput ("Mixer", canvas.id);
    REQUIRE (output.ok);

    const auto base = "/godot/videoOutput/" + output.id + "/";
    REQUIRE (rig.document.setAttribute (base + "kind", "card").ok);
    REQUIRE (rig.document.setAttribute (base + "card", "fake-1").ok);
    REQUIRE (rig.document.setAttribute (base + "cardName", "Go.dot test card").ok);
    REQUIRE (rig.document.setAttribute (base + "key", "external").ok);
    REQUIRE (rig.document.setAttribute (base + "sound", "BS000001 BS000002").ok);

    rig.parameters.markStale();
    const auto snapshot = rig.publish (1);
    const auto outputs = model::readVideoOutputs (*snapshot);
    REQUIRE (outputs.size() == 1);

    const auto& row = outputs.front();
    CHECK (row.toCard());
    CHECK_FALSE (row.sends());
    CHECK (row.card == "fake-1");
    CHECK (row.videoMode == "1080p50");
    CHECK (row.key == "external");
    CHECK (row.sound == std::vector<std::string> { "BS000001", "BS000002" });
    CHECK (row.reference == "none");

    //  Never one of Go.dot's own send names (§47, AAK): a card is no sender.
    CHECK (model::ownSendNames (outputs, {}).empty());

    model::OutputRow main;
    main.id = "BS000001";
    main.name = "Main L/R";

    const auto found = model::cardsFrom ("fake-1\tGo.dot test card\toutput\t1080p50\t");
    const auto dot = std::string ("  \xc2\xb7  ");
    CHECK (model::cardSummary (row, found, { main })
           == "Go.dot test card" + dot + "1080p50" + dot + "key external" + dot + "sound Main L/R, BS000002");

    //  A maker the card's name does not say is put in front of it (APR).
    auto aja = row;
    aja.card = "aja-1Z00001";
    CHECK (model::cardSummary (aja, model::cardsFrom ("aja-1Z00001\tKona 5\toutput\t1080p50\t"), {}).rfind ("AJA Kona 5" + dot, 0) == 0);

    //  The card gone from this machine: its name as picked, said so.
    CHECK (model::cardSummary (row, {}, { main }).find ("Go.dot test card (not on this machine)") != std::string::npos);
}

//==============================================================================
/*  AN OSC CUE'S MESSAGES, AS THE FOOT'S TABLE READS THEM (namespace draft 45,
    O.5): its own first, then each further one in order, every value with its
    type and what it says, and the curve moving it. */
TEST_CASE ("client: an OSC cue's messages read as a table, each value with its type and its curve")
{
    Rig rig;

    const std::string cue = "N4T9B2QE";
    const std::string message = "M3SS4G01";
    const std::string curve = "C0RVE001";

    rig.apply (1, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0), osc::Value::string ("osc"),
                 osc::Value::string ("Move"), osc::Value::string (cue) });
    rig.apply (2, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/address"),
                                          osc::Value::string ("/wfs/source/1/gain") });
    rig.apply (3, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/value"),
                                          osc::Value::string ("f:0.5 i:2") });
    rig.apply (4, "window", "message.create", { osc::Value::string (cue), osc::Value::string ("/wfs/source/2/xyz"),
                                                osc::Value::string ("f:1 f:2 s:\"left wing\""),
                                                osc::Value::string (message) });
    rig.apply (5, "window", "curve.create", { osc::Value::string (message), osc::Value::int32 (1),
                                              osc::Value::string (curve) });

    const auto reading = model::readOscMessages (*rig.publish (6), cue);
    REQUIRE (reading.rows.size() == 2u);

    const auto& own = reading.rows[0];
    CHECK (own.id.empty());
    CHECK (own.address == "/wfs/source/1/gain");
    CHECK (own.valueRow() == "/godot/cue/" + cue + "/value");
    REQUIRE (own.args.size() == 2u);
    CHECK (own.args[0].tag == 'f');
    CHECK (own.args[0].payload == "0.5");
    CHECK (own.args[1].tag == 'i');
    CHECK (own.args[1].payload == "2");
    CHECK (own.parentId (cue) == cue);

    const auto& further = reading.rows[1];
    CHECK (further.id == message);
    CHECK (further.addressRow() == "/godot/message/" + message + "/address");
    REQUIRE (further.args.size() == 3u);
    CHECK (further.args[1].curveId == curve);
    CHECK (further.args[0].curveId.empty());
    CHECK (further.args[2].tag == 's');
    CHECK (further.args[2].payload == "left wing");
    CHECK_FALSE (further.args[2].number);

    //  Not an OSC cue: no rows.
    CHECK (model::readOscMessages (*rig.publish (7), "7K2QM9X4").rows.empty());
}

TEST_CASE ("client: a value list is rewritten one value at a time, and refused where it cannot be")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    CHECK (model::atomFor ('f', "0.5") == std::optional<std::string> ("f:0.5"));
    CHECK (model::atomFor ('i', "12") == std::optional<std::string> ("i:12"));
    CHECK_FALSE (model::atomFor ('i', "2.5").has_value());
    CHECK_FALSE (model::atomFor ('f', "loud").has_value());
    CHECK (model::atomFor ('s', "left wing") == std::optional<std::string> ("s:\"left wing\""));
    CHECK (model::atomFor ('T', "anything") == std::optional<std::string> ("T"));

    const std::string list = "f:0.5 i:2 s:\"x\"";
    CHECK (model::withArgument (list, 1, "i:7") == std::optional<std::string> ("f:0.5 i:7 s:\"x\""));
    CHECK (model::withArgumentAppended (list, "f:0") == std::optional<std::string> ("f:0.5 i:2 s:\"x\" f:0"));
    CHECK (model::withoutArgument (list, 0) == std::optional<std::string> ("i:2 s:\"x\""));
    CHECK_FALSE (model::withoutArgument (list, 3).has_value());

    //  A type changed keeps what the value said where it can, and rests where not.
    CHECK (model::retyped (list, 0, 'd') == std::optional<std::string> ("d:0.5 i:2 s:\"x\""));
    CHECK (model::retyped (list, 0, 's') == std::optional<std::string> ("s:\"0.5\" i:2 s:\"x\""));
    CHECK (model::retyped (list, 2, 'f') == std::optional<std::string> ("f:0.5 i:2 f:0"));
    CHECK (model::retyped (list, 1, 'T') == std::optional<std::string> ("f:0.5 T s:\"x\""));
}

TEST_CASE ("client: an OSC cue's target moves every further message to the device it moves the cue to")
{
    Rig rig;

    const std::string cue = "N4T9B2QE";
    const std::string message = "M3SS4G01";

    rig.apply (1, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0), osc::Value::string ("osc"),
                 osc::Value::string ("Move"), osc::Value::string (cue) });
    rig.apply (2, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/address"),
                                          osc::Value::string ("/wfs/source/1/gain") });
    rig.apply (3, "window", "message.create", { osc::Value::string (cue), osc::Value::string ("/wfs/source/2/gain"),
                                                osc::Value::string ("f:0"), osc::Value::string (message) });

    const auto inspection = model::inspect (*rig.publish (4), cue);
    const model::Field* target = nullptr;

    for (const auto& block : inspection.blocks)
        for (const auto& field : block.fields)
            if (field.name == "device")
                target = &field;

    REQUIRE (target != nullptr);

    //  The other device: the cue's address rewritten, and the message's with it.
    const auto devices = model::readDevices (*rig.publish (5));
    REQUIRE (devices.size() == 2u);
    const auto& other = model::deviceOf ("/wfs/source/1/gain", devices) == devices[0].id ? devices[1] : devices[0];

    //  Made when the choice is made (§88), of the tree as it is then.
    const auto now = rig.publish (6);
    const auto toDesk = model::alongsideOf (*now, *target, model::retarget ("/wfs/source/1/gain", devices, other.id));
    REQUIRE (toDesk.size() == 1u);
    CHECK (toDesk.front().first == "/godot/message/" + message + "/address");
    CHECK (toDesk.front().second == model::retarget ("/wfs/source/2/gain", devices, other.id));
    CHECK (toDesk.front().second != "/wfs/source/2/gain");

    //  Every choice carries the messages, none included.
    for (const auto& [key, label] : target->choices)
        CHECK_FALSE (model::alongsideOf (*now, *target, key).empty());
}

//==============================================================================
/*  AN OSC CUE'S CURVES, AS THE EDITOR DRAWS THEM (namespace draft 45, O.7):
    each with its points and an axis of its own - its range, else the device's
    for that value, else what it covers - and the level lane's edits on a
    straight axis. */
TEST_CASE ("client: an OSC cue's curves read with an axis each, and edited on it")
{
    Rig rig;

    const std::string cue = "N4T9B2QE";
    const std::string ranged = "C0RVE001";
    const std::string free = "C0RVE002";

    rig.apply (1, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0), osc::Value::string ("osc"),
                 osc::Value::string ("Move"), osc::Value::string (cue) });
    rig.apply (2, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/address"),
                                          osc::Value::string ("/wfs/source/1/xyz") });
    rig.apply (3, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/value"),
                                          osc::Value::string ("f:0 f:0") });
    rig.apply (4, "window", "curve.create", { osc::Value::string (cue), osc::Value::int32 (0), osc::Value::string (ranged) });
    rig.apply (5, "window", "curve.create", { osc::Value::string (cue), osc::Value::int32 (1), osc::Value::string (free) });
    rig.apply (6, "window", "node.set", { osc::Value::string ("/godot/curve/" + ranged + "/range"), osc::Value::string ("-10 10") });
    rig.apply (7, "window", "node.set", { osc::Value::string ("/godot/curve/" + ranged + "/points"), osc::Value::string ("0 0 2 5") });
    rig.apply (8, "window", "node.set", { osc::Value::string ("/godot/curve/" + free + "/points"), osc::Value::string ("0 1 1 3") });

    const auto reading = model::readOscCurves (*rig.publish (9), cue);
    REQUIRE (reading.curves.size() == 2u);

    const auto& first = reading.curves[0];
    CHECK (first.id == ranged);
    CHECK (first.label == "xyz 1");
    CHECK (first.parentId == cue);
    CHECK (first.axis.bounded);
    CHECK (first.axis.low == doctest::Approx (-10.0));
    CHECK (first.axis.high == doctest::Approx (10.0));
    REQUIRE (first.points.size() == 2u);

    //  No range of its own and none from the device: a frame around what it covers.
    const auto& second = reading.curves[1];
    CHECK_FALSE (second.axis.bounded);
    CHECK (second.axis.low < 0.0);      // the written nought is inside it
    CHECK (second.axis.high > 3.0);

    //  The longest curve's last point is how long they play; a second at least is drawn.
    CHECK (reading.duration == doctest::Approx (2.0));
    CHECK (reading.drawn == doctest::Approx (2.0));

    //  A drag held between its neighbours, and inside a ranged axis.
    const auto moved = model::withCurvePoint (first.points, 0, 3.0, 20.0, first.axis);
    CHECK (moved[0].seconds == doctest::Approx (1.999));
    CHECK (moved[0].levelDb == doctest::Approx (10.0));

    //  One more point on the line, nothing changed until it moves; none twice at an instant.
    const auto added = model::insertCurvePoint (first.points, 1.0, first.written);
    REQUIRE (added.has_value());
    REQUIRE (added->size() == 3u);
    CHECK ((*added)[1].levelDb == doctest::Approx (2.5));
    CHECK_FALSE (model::insertCurvePoint (first.points, 2.0, 0.0).has_value());

    //  Written at a ten-thousandth of the axis, in the locale-free spelling.
    CHECK (model::stepFor (first.axis) == doctest::Approx (0.001));
    CHECK (model::writeCurve ({ { 0.5, 1.23456 } }, 0.001) == "0.5 1.235");

    /*  RECORDING (O.9), as the tree publishes the curve table: which cue is
        armed, which curves, whether a pass runs, and what an armed curve
        rides - nothing for a curve nobody armed. */
    CHECK_FALSE (reading.armedHere);
    CHECK_FALSE (first.armed);

    cue::CurveTable curves;
    rig.parameters.setCurves (&curves);
    curves.arm (cue);
    curves.setArmed (ranged, true);
    curves.rideOf (ranged).value = 1.5;
    curves.startPass ("RUN00001");
    curves.lastPass = "40 " + cue + " untouched";

    const auto armedTree = rig.publish (10);
    const auto armed = model::readOscCurves (*armedTree, cue);
    REQUIRE (armed.curves.size() == 2u);

    //  The ride's node joins its curve's container, and no address is published twice.
    {
        std::set<std::string> seen;

        for (const auto* node : armedTree->all())
            CHECK (seen.insert (node->address).second);
    }
    CHECK (armed.armedHere);
    CHECK_FALSE (armed.armedElsewhere);
    CHECK (armed.recording);
    CHECK (armed.lastPass == "40 " + cue + " untouched");
    CHECK (armed.curves[0].armed);
    REQUIRE (armed.curves[0].ride.has_value());
    CHECK (*armed.curves[0].ride == doctest::Approx (1.5));
    CHECK_FALSE (armed.curves[1].armed);
    CHECK_FALSE (armed.curves[1].ride.has_value());

    //  Another cue's arming is no arming here.
    rig.apply (11, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (1), osc::Value::string ("osc"),
                 osc::Value::string ("Other"), osc::Value::string ("W7THERC9") });
    curves.endPass ({});
    curves.arm ("W7THERC9");
    const auto elsewhere = model::readOscCurves (*rig.publish (12), cue);
    CHECK_FALSE (elsewhere.armedHere);
    CHECK (elsewhere.armedElsewhere);
    CHECK_FALSE (elsewhere.curves[0].armed);
    rig.parameters.setCurves (nullptr);
}

//==============================================================================
/*  THE VIDEO FIXES OF 2026-10-09 (namespace draft §47). */
TEST_CASE ("client: a movie and the sound straight after it, locked to it, are one pair from either line (§47, AAD)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto movie = rig.document.createCue (list, 0, "video", "Sunrise", {}, { { "source", "movie" } });
    REQUIRE (movie.ok);
    const auto sound = rig.document.createCue (list, 1, "media", "Sunrise sound", {}, { { "lockedTo", movie.id } });
    REQUIRE (sound.ok);
    const auto memo = rig.document.createCue (list, 2, "memo", "Note");
    REQUIRE (memo.ok);
    const auto apart = rig.document.createCue (list, 3, "video", "Moon", {}, { { "source", "movie" } });
    REQUIRE (apart.ok);
    const auto between = rig.document.createCue (list, 4, "memo", "Between");
    REQUIRE (between.ok);
    const auto later = rig.document.createCue (list, 5, "media", "Moon sound", {}, { { "lockedTo", apart.id } });
    REQUIRE (later.ok);

    const auto snapshot = rig.publish (1);

    const auto fromMovie = model::dualOf (*snapshot, movie.id);
    CHECK (fromMovie.isPair());
    CHECK (fromMovie.movie == movie.id);
    CHECK (fromMovie.sound == sound.id);

    const auto fromSound = model::dualOf (*snapshot, sound.id);
    CHECK (fromSound.movie == movie.id);
    CHECK (fromSound.sound == sound.id);

    //  Locked, but not on the line below its movie: two cues, as the list draws them.
    CHECK_FALSE (model::dualOf (*snapshot, apart.id).isPair());
    CHECK_FALSE (model::dualOf (*snapshot, later.id).isPair());
    CHECK_FALSE (model::dualOf (*snapshot, memo.id).isPair());
    CHECK_FALSE (model::dualOf (*snapshot, "").isPair());
}

TEST_CASE ("client: a pick in the window aims the surfaces at a sound, a mic, or a movie's sound, and leaves the aim alone otherwise (§47, AAA)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto movie = rig.document.createCue (list, 0, "video", "Sunrise", {}, { { "source", "movie" } });
    REQUIRE (movie.ok);
    const auto sound = rig.document.createCue (list, 1, "media", "Sunrise sound", {}, { { "lockedTo", movie.id } });
    REQUIRE (sound.ok);
    const auto rain = rig.document.createCue (list, 2, "media", "Rain");
    REQUIRE (rain.ok);
    const auto still = rig.document.createCue (list, 3, "video", "Logo");
    REQUIRE (still.ok);
    const auto memo = rig.document.createCue (list, 4, "memo", "Note");
    REQUIRE (memo.ok);

    const auto snapshot = rig.publish (1);

    CHECK (model::aimForPick (*snapshot, rain.id) == rain.id);
    CHECK (model::aimForPick (*snapshot, sound.id) == sound.id);
    CHECK (model::aimForPick (*snapshot, movie.id) == sound.id);     // the half with an EQ
    CHECK (model::aimForPick (*snapshot, still.id).empty());          // a picture has none
    CHECK (model::aimForPick (*snapshot, memo.id).empty());
    CHECK (model::aimForPick (*snapshot, "").empty());
}

TEST_CASE ("client: a decided number is shown without a long tail, a time to the millisecond, a small one to four figures (§47, AAB)")
{
    CHECK (model::shownNumber (0.30000000000000004, "") == "0.3");
    CHECK (model::shownNumber (-7.234567891, "dB") == "-7.23");
    CHECK (model::shownNumber (-6.0, "dB") == "-6");
    CHECK (model::shownNumber (12.3456, "s") == "12.346");
    CHECK (model::shownNumber (100.0, "%") == "100");
    CHECK (model::shownNumber (50.78125, "%") == "50.78");
    CHECK (model::shownNumber (0.04961, "x") == "0.04961");
    CHECK (model::shownNumber (1.0594630943592953, "x") == "1.059");
    CHECK (model::shownNumber (-0.001, "dB") == "-0.001");
    CHECK (model::shownNumber (-0.0000001, "") == "-0.0000001");
    CHECK (model::shownNumber (0.0, "") == "0");
    CHECK (model::shownNumber (1234567.25, "Hz") == "1234567.25");
}

TEST_CASE ("client: a movie offers its strip at the top of the inspector, and the strip draws the sound locked to it (§47, AAC)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto movie = rig.document.createCue (list, 0, "video", "Sunrise", {},
                                               { { "source", "movie" }, { "file", "sunrise.mov" } });
    REQUIRE (movie.ok);
    const auto sound = rig.document.createCue (list, 1, "media", "Sunrise sound", {},
                                               { { "lockedTo", movie.id }, { "file", "sunrise (sound).wav" } });
    REQUIRE (sound.ok);
    const auto still = rig.document.createCue (list, 2, "video", "Logo", {}, { { "source", "picture" } });
    REQUIRE (still.ok);

    const auto snapshot = rig.publish (1);

    const auto subjectsOf = [] (const model::Inspection& inspection)
    {
        std::vector<std::string> out;

        for (const auto& panel : inspection.panels)
            out.push_back (panel.value);

        return out;
    };

    CHECK (subjectsOf (model::inspect (*snapshot, movie.id)) == std::vector<std::string> { "waveform", "picture" });
    CHECK (subjectsOf (model::inspect (*snapshot, still.id)) == std::vector<std::string> { "picture" });     // no strip

    const auto reading = model::readFoot (*snapshot, { model::Subject::Kind::waveform, movie.id });
    CHECK (reading.movie);
    CHECK (reading.soundFile == "sunrise (sound).wav");
    CHECK (reading.notice.find ("Nothing to show") == std::string::npos);

    const auto onStill = model::readFoot (*snapshot, { model::Subject::Kind::waveform, still.id });
    CHECK_FALSE (onStill.movie);
    CHECK (onStill.soundFile.empty());
}

TEST_CASE ("client: either line of a movie and its sound shows both halves, each panel opening on its own cue (§47, AAD)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto movie = rig.document.createCue (list, 0, "video", "Sunrise", {},
                                               { { "source", "movie" }, { "file", "sunrise.mov" } });
    REQUIRE (movie.ok);
    const auto sound = rig.document.createCue (list, 1, "media", "Sunrise sound", {},
                                               { { "lockedTo", movie.id }, { "file", "sunrise (sound).wav" } });
    REQUIRE (sound.ok);
    const auto rain = rig.document.createCue (list, 2, "media", "Rain");
    REQUIRE (rain.ok);

    const auto snapshot = rig.publish (1);

    for (const auto& picked : { movie.id, sound.id })
    {
        CAPTURE (picked);
        const auto both = model::inspectMany (*snapshot, { picked }, picked);

        CHECK (both.cueId == picked);
        CHECK (both.kind == "video");

        //  The picture's rows, then a drawer of the sound's.
        const model::Block* drawer = nullptr;

        for (const auto& block : both.blocks)
            if (block.heading == "the sound")
                drawer = &block;

        REQUIRE (drawer != nullptr);
        CHECK (&both.blocks.back() == drawer);

        std::vector<std::string> names;

        for (const auto& field : drawer->fields)
        {
            names.push_back (field.name);
            CHECK (field.address.rfind ("/godot/cue/" + sound.id + "/", 0) == 0);
        }

        CHECK (names.front() == "name");
        CHECK (std::find (names.begin(), names.end(), "level") != names.end());
        CHECK (std::find (names.begin(), names.end(), "lockedTo") != names.end());
        CHECK (std::find (names.begin(), names.end(), "startOffset") == names.end());     // the movie's
        CHECK (std::find (names.begin(), names.end(), "rate") == names.end());

        //  The strip and the picture on the movie, the EQ, FX and sends on the sound.
        std::vector<std::pair<std::string, std::string>> panels;

        for (const auto& panel : both.panels)
            panels.emplace_back (panel.value, panel.address);

        CHECK (panels == std::vector<std::pair<std::string, std::string>> {
                             { "waveform", movie.id }, { "picture", movie.id },
                             { "eq", sound.id }, { "dyn", sound.id }, { "fx", sound.id }, { "sends", sound.id } });
    }

    //  A cue that is not half of a pair is inspected as it always was.
    CHECK (model::inspectMany (*snapshot, { rain.id }, rain.id).kind == "media");

    //  And the foot follows a pick to the half that has its panel.
    CHECK (model::footCueForPick (*snapshot, model::Subject::Kind::eq, movie.id) == sound.id);
    CHECK (model::footCueForPick (*snapshot, model::Subject::Kind::sends, sound.id) == sound.id);
    CHECK (model::footCueForPick (*snapshot, model::Subject::Kind::waveform, sound.id) == movie.id);
    CHECK (model::footCueForPick (*snapshot, model::Subject::Kind::waveform, rain.id) == rain.id);
    CHECK (model::footCueForPick (*snapshot, model::Subject::Kind::eq, rain.id) == rain.id);
}

//==============================================================================
/*  THE PICTURE PANEL (namespace draft §47, AAG). */
TEST_CASE ("client: a picture's frame is where the projector draws it, and a drag moves, scales and turns it (§47, AAG)")
{
    model::PictureReading reading;
    reading.cueId = "VD000002";
    reading.source = "picture";
    reading.canvasWidth = 1920.0;
    reading.canvasHeight = 1080.0;

    //  A square picture fitted to a wide canvas: as tall as it, centred.
    reading.pictureWidth = 1000.0;
    reading.pictureHeight = 1000.0;
    auto corners = model::frameCorners (reading);
    CHECK (corners[0].x == doctest::Approx (-540.0));
    CHECK (corners[0].y == doctest::Approx (-540.0));
    CHECK (corners[2].x == doctest::Approx (540.0));
    CHECK (corners[2].y == doctest::Approx (540.0));

    //  Filled, it covers the width; stretched, the canvas.
    reading.fit = "fill";
    CHECK (model::frameCorners (reading)[2].x == doctest::Approx (960.0));
    CHECK (model::frameCorners (reading)[2].y == doctest::Approx (960.0));
    reading.fit = "stretch";
    CHECK (model::frameCorners (reading)[2].y == doctest::Approx (540.0));

    //  The same corners `Placement` gives the projector, turned and moved.
    reading.fit = "fit";
    reading.rotation = 30.0;
    reading.offsetX = 10.0;
    reading.scale = 50.0;
    double x = 0.0, y = 0.0;
    model::placementOf (reading).toCanvas (1.0, 1.0, x, y);
    CHECK (model::frameCorners (reading)[2].x == doctest::Approx (x));
    CHECK (model::frameCorners (reading)[2].y == doctest::Approx (y));

    //  A fill is the canvas's shape whatever size is known.
    reading.source = "fill";
    reading.rotation = 0.0;
    reading.offsetX = 0.0;
    reading.scale = 100.0;
    CHECK (model::frameCorners (reading)[2].x == doctest::Approx (960.0));
    reading.source = "picture";

    //  A move of a tenth of the canvas across and up: ten percent each way.
    const auto [movedX, movedY] = model::offsetsMoved (reading, 0.0, 0.0, { 0.0, 0.0 }, { 192.0, 108.0 });
    CHECK (movedX == doctest::Approx (10.0));
    CHECK (movedY == doctest::Approx (10.0));

    //  A corner taken twice as far from the middle: twice the size.
    CHECK (model::scaleDragged (reading, 100.0, { 100.0, 0.0 }, { 200.0, 0.0 }) == doctest::Approx (200.0));

    //  A quarter turn of the pointer from the right to straight down is ninety degrees clockwise.
    CHECK (model::rotationDragged (reading, 0.0, { 100.0, 0.0 }, { 0.0, -100.0 }, false) == doctest::Approx (90.0));
    CHECK (model::rotationDragged (reading, 0.0, { 100.0, 0.0 }, { 100.0, -20.0 }, true) == doctest::Approx (15.0));

    //  The arrows: a tenth, or one.
    CHECK (model::nudged (1.0, 1, false) == doctest::Approx (1.1));
    CHECK (model::nudged (1.0, -1, true) == doctest::Approx (0.0));
}

TEST_CASE ("client: an arrow on a number steps on its grid, and what a hand sent is held until the document has it (2026-10-20)")
{
    //  A step, ten with Shift, on the step's grid: tenths do not drift.
    CHECK (model::stepped (100.0, 0.1, 1, false, 0.0, 1000.0) == doctest::Approx (100.1));
    CHECK (model::stepped (100.0, 1.0, 1, true, 0.0, 400.0) == doctest::Approx (110.0));
    CHECK (model::stepped (1.0, 0.01, -1, false, 0.1, 10.0) == doctest::Approx (0.99));
    CHECK (model::stepped (0.04, 0.1, 1, false, -10.0, 10.0) == doctest::Approx (0.1));

    auto value = 0.0;
    for (int press = 0; press < 30; ++press)
        value = model::stepped (value, 0.1, 1, false, -1000.0, 1000.0);
    CHECK (value == doctest::Approx (3.0).epsilon (1.0e-12));

    //  Held to its range at both ends.
    CHECK (model::stepped (999.95, 0.1, 1, true, 0.0, 1000.0) == doctest::Approx (1000.0));
    CHECK (model::stepped (0.0, 1.0, -1, false, 0.0, 400.0) == doctest::Approx (0.0));

    //  Held until the document has it; then the document's again.
    model::HeldNumbers held;
    CHECK (held.valueOf ("scale", 100.0, 0.0) == doctest::Approx (100.0));
    held.send ("scale", 100.3, 0.0);
    CHECK (held.valueOf ("scale", 100.1, 50.0) == doctest::Approx (100.3));
    CHECK (held.valueOf ("offsetX", 2.0, 50.0) == doctest::Approx (2.0));
    CHECK (held.valueOf ("scale", 100.3, 60.0) == doctest::Approx (100.3));
    CHECK (held.valueOf ("scale", 120.0, 70.0) == doctest::Approx (120.0));

    //  Given up after a while: an edit from elsewhere wins.
    held.send ("scale", 100.3, 0.0);
    CHECK (held.valueOf ("scale", 90.0, model::HeldNumbers::patienceMs + 1.0) == doctest::Approx (90.0));
    CHECK (held.valueOf ("scale", 95.0, model::HeldNumbers::patienceMs + 2.0) == doctest::Approx (95.0));

    //  Cleared, for another cue.
    held.send ("scale", 100.3, 0.0);
    held.clear();
    CHECK (held.valueOf ("scale", 90.0, 1.0) == doctest::Approx (90.0));
}

TEST_CASE ("client: a mask's outline and a picture's curves are edited as points, written as their rows are (§47, AAG)")
{
    //  A triangle; a corner added on the edge nearest the press, moved, taken away.
    const std::vector<model::MaskPoint> triangle { { 0.1, 0.1 }, { 0.9, 0.1 }, { 0.5, 0.9 } };
    CHECK (model::maskPointNear (triangle, 0.11, 0.1, 0.02) == 0);
    CHECK (model::maskPointNear (triangle, 0.5, 0.5, 0.02) == -1);

    const auto square = model::maskWithPointAdded (triangle, 0.5, 0.05);
    REQUIRE (square.size() == 4);
    CHECK (square[1].x == doctest::Approx (0.5));          // between the first two
    CHECK (square[1].y == doctest::Approx (0.05));

    const auto moved = model::maskWithPointMoved (square, 1, 5.0, -3.0);
    CHECK (moved[1].x == doctest::Approx (2.0));
    CHECK (moved[1].y == doctest::Approx (-1.0));
    CHECK (model::maskWithPointRemoved (square, 1).size() == 3);
    CHECK (model::maskWithPointRemoved (triangle, 0).size() == 3);      // never fewer than three
    CHECK (model::maskText (triangle) == "0.1 0.1 0.9 0.1 0.5 0.9");

    //  A curve starts as the straight line; its ends move only up and down.
    const auto line = model::curveOrLine ({});
    REQUIRE (line.size() == 2);
    auto curve = model::curveWithPointAdded ({}, 0.5, 0.7);
    REQUIRE (curve.size() == 3);
    CHECK (curve[1].first == doctest::Approx (0.5));

    curve = model::curveWithPointMoved (curve, 0, 0.4, 0.2);
    CHECK (curve[0].first == doctest::Approx (0.0));
    CHECK (curve[0].second == doctest::Approx (0.2));

    curve = model::curveWithPointMoved (curve, 1, 2.0, 0.7);
    CHECK (curve[1].first == doctest::Approx (1.0));          // held by its neighbour

    CHECK (model::curveWithPointRemoved (curve, 0).size() == 3);       // an end stays
    CHECK (model::curveWithPointRemoved (curve, 1).size() == 2);
    CHECK (model::curveText ({ { 0.0, 0.0 }, { 1.0, 0.5 } }) == "0 0 1 0.5");
}

TEST_CASE ("client: the displays offered are the renderer's and this machine's, each once (§64)")
{
    /*  The author, 2026-10-15: "Can the screen detection ... happen in the
        Show Settings panel when clicking on the drop down menu again". The
        renderer names displays only while it runs; what this machine has is
        asked of the same lister when a menu opens. The renderer's first, in
        its order; none twice; an empty name never. */
    using client::model::mergedDisplays;
    using Names = std::vector<std::string>;

    CHECK (mergedDisplays ({}, {}).empty());
    CHECK (mergedDisplays ({ "DELL U2720Q", "Projector" }, {}) == Names { "DELL U2720Q", "Projector" });
    CHECK (mergedDisplays ({}, { "DELL U2720Q", "Epson" }) == Names { "DELL U2720Q", "Epson" });
    CHECK (mergedDisplays ({ "Projector", "DELL U2720Q" }, { "DELL U2720Q", "Epson", "" })
             == Names { "Projector", "DELL U2720Q", "Epson" });
    CHECK (mergedDisplays ({ "Display 2", "Display 2" }, { "Display 2" }) == Names { "Display 2" });
}

TEST_CASE ("client: a video cue's place, colour and mask are its picture panel's, and leave the inspector (§47, AAG)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto picture = rig.document.createCue (list, 0, "video", "Logo", {}, { { "source", "picture" } });
    REQUIRE (picture.ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + picture.id + "/curveRed", "0 0 1 0.5").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + picture.id + "/scale", "50").ok);
    const auto fade = rig.document.createCue (list, 1, "fade", "Down");
    REQUIRE (fade.ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade.id + "/points", "0 0 1 -120").ok);

    const auto snapshot = rig.publish (1);

    //  The inspector keeps what it is, where and how it comes in.
    const auto inspection = model::inspect (*snapshot, picture.id);
    std::vector<std::string> names;

    for (const auto& block : inspection.blocks)
        for (const auto& field : block.fields)
            names.push_back (field.name);

    for (const auto* gone : { "scale", "offsetX", "rotation", "contrast", "curveRed", "shape", "paint", "fit" })
        CHECK (std::find (names.begin(), names.end(), gone) == names.end());

    for (const auto* kept : { "source", "canvas", "opacity", "blend", "layer" })
        CHECK (std::find (names.begin(), names.end(), kept) != names.end());

    std::vector<std::string> panels;

    for (const auto& panel : inspection.panels)
        panels.push_back (panel.value);

    CHECK (panels == std::vector<std::string> { "picture" });

    //  The panel reads them, curves whole.
    const auto reading = model::readFoot (*snapshot, { model::Subject::Kind::picture, picture.id });
    CHECK (reading.notice.empty());
    CHECK (reading.picture.cueId == picture.id);
    CHECK (reading.picture.scale == doctest::Approx (50.0));
    REQUIRE (reading.picture.curves[1].size() == 2);
    CHECK (reading.picture.curves[1][1].second == doctest::Approx (0.5));
    CHECK (reading.picture.graded());
    CHECK_FALSE (reading.picture.painted());
    CHECK (model::partForPanel (model::Subject::Kind::picture) == "picture");

    //  Not a video cue: said, not drawn.
    CHECK_FALSE (model::readFoot (*snapshot, { model::Subject::Kind::picture, fade.id }).notice.empty());

    //  And a list row the inspector still shows is read whole, where it read blank.
    const auto fading = model::inspect (*snapshot, fade.id);
    std::string points;

    for (const auto& block : fading.blocks)
        for (const auto& field : block.fields)
            if (field.name == "points")
                points = field.value;

    CHECK (points == "0 0 1 -120");
}

TEST_CASE ("client: a picture's alpha switch and key are its picture panel's; a green screen chosen first takes tighter numbers in one step (§61)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto picture = rig.document.createCue (list, 0, "video", "Logo", {}, { { "source", "picture" } });
    REQUIRE (picture.ok);
    const auto fill = rig.document.createCue (list, 1, "video", "Wash", {}, { { "source", "fill" } });
    REQUIRE (fill.ok);
    const auto input = rig.document.createVideoInput ("Camera", "ndi", "");
    REQUIRE (input.ok);
    const auto camera = rig.document.createCue (list, 2, "video", "Camera", {},
                                                { { "source", "capture" }, { "videoInput", input.id } });
    REQUIRE (camera.ok);

    auto snapshot = rig.publish (1);

    //  At rest: its alpha read, no key - not keyed - and a fill has no key to give.
    auto reading = model::readFoot (*snapshot, { model::Subject::Kind::picture, picture.id }).picture;
    CHECK (reading.useAlpha);
    CHECK (reading.key == "none");
    CHECK (reading.keyColour == "#00FF00");
    CHECK (reading.keyLevel == doctest::Approx (50.0));
    CHECK (reading.keySoftness == doctest::Approx (100.0));
    CHECK (reading.keySpill == doctest::Approx (50.0));
    CHECK (reading.keyable());
    CHECK_FALSE (reading.keyed());
    CHECK_FALSE (model::readFoot (*snapshot, { model::Subject::Kind::picture, fill.id }).picture.keyable());

    //  The key's rows leave the inspector for the panel.
    std::vector<std::string> names;

    for (const auto& block : model::inspect (*snapshot, picture.id).blocks)
        for (const auto& field : block.fields)
            names.push_back (field.name);

    for (const auto* gone : { "useAlpha", "key", "keyColour", "keyLevel", "keySoftness", "keyInvert", "keySpill" })
        CHECK (std::find (names.begin(), names.end(), gone) == names.end());

    /*  A GREEN SCREEN CHOSEN FIRST: the key, and the tighter cut beside it, one
        step. Chosen again after the cut was moved, or for brightness: the key alone. */
    const auto base = "/godot/cue/" + picture.id + "/";
    auto rows = model::keyChoice (reading, "colour");
    REQUIRE (rows.size() == 3);
    CHECK (rows[0] == std::pair<std::string, std::string> { base + "key", "colour" });
    CHECK (rows[1] == std::pair<std::string, std::string> { base + "keyLevel", "40" });
    CHECK (rows[2] == std::pair<std::string, std::string> { base + "keySoftness", "10" });
    CHECK (model::keyChoice (reading, "luma").size() == 1);

    REQUIRE (rig.document.setAttribute (base + "key", "colour").ok);
    REQUIRE (rig.document.setAttribute (base + "keyLevel", "35").ok);
    REQUIRE (rig.document.setAttribute (base + "useAlpha", "false").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (2);
    reading = model::readFoot (*snapshot, { model::Subject::Kind::picture, picture.id }).picture;
    CHECK (reading.key == "colour");
    CHECK (reading.keyLevel == doctest::Approx (35.0));
    CHECK_FALSE (reading.useAlpha);
    CHECK (reading.keyed());

    REQUIRE (rig.document.setAttribute (base + "key", "luma").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (3);
    reading = model::readFoot (*snapshot, { model::Subject::Kind::picture, picture.id }).picture;
    CHECK (model::keyChoice (reading, "colour").size() == 1);

    /*  A CAPTURE: its input's alpha read beside its own switch (AKF), and the
        Video tab's row says whether the input sends one. */
    auto captured = model::readFoot (*snapshot, { model::Subject::Kind::picture, camera.id }).picture;
    CHECK (captured.keyable());
    CHECK_FALSE (captured.inputAlpha);
    CHECK_FALSE (model::readVideoInputs (*snapshot).front().alpha);

    REQUIRE (rig.document.setAttribute ("/godot/videoInput/" + input.id + "/alpha", "true").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (4);
    captured = model::readFoot (*snapshot, { model::Subject::Kind::picture, camera.id }).picture;
    CHECK (captured.inputAlpha);
    CHECK (model::readVideoInputs (*snapshot).front().alpha);

    //  AND WHAT AN NDI INPUT DOES WHEN IT IS LOST (§198, BYA): keeps its picture unless told not to.
    CHECK (model::readVideoInputs (*snapshot).front().holdLast);
    REQUIRE (rig.document.setAttribute ("/godot/videoInput/" + input.id + "/holdLast", "false").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (5);
    CHECK_FALSE (model::readVideoInputs (*snapshot).front().holdLast);
}

TEST_CASE ("client: a text cue is offered on each canvas, born white and saying Title, and its words and style are its picture panel's (§61)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto canvas = rig.document.createCanvas ("Stage");
    REQUIRE (canvas.ok);

    auto snapshot = rig.publish (1);

    //  "+ video" offers Text on the canvas, born to be seen at once.
    const auto choices = model::videoChoices (*snapshot);
    const auto text = std::find_if (choices.begin(), choices.end(),
                                    [] (const model::Choice& c) { return c.label == "Text"; });
    REQUIRE (text != choices.end());
    CHECK (text->kind == "video");
    CHECK (text->section == "On Stage");

    const auto said = [&text] (const char* row)
    {
        for (const auto& [name, value] : text->settings)
            if (name == row)
                return value;

        return std::string {};
    };

    CHECK (said ("source") == "text");
    CHECK (said ("canvas") == canvas.id);
    CHECK (said ("paint") == "#FFFFFF");
    CHECK (said ("words") == "Title");
    CHECK (said ("layer") == "200");

    //  Born so, its panel reads its words and style; the rows leave the inspector.
    const auto cue = rig.document.createCue (list, 0, "video", "", {},
                                             { { "source", "text" }, { "canvas", canvas.id }, { "words", "Act One\nThe forest" },
                                               { "font", "Georgia" }, { "fontSize", "12" }, { "bold", "true" },
                                               { "align", "left" }, { "alignV", "bottom" }, { "wrap", "60" },
                                               { "outlineColour", "#102030" }, { "outline", "4" }, { "outlineBlur", "10" } });
    REQUIRE (cue.ok);
    rig.parameters.markStale();
    snapshot = rig.publish (2);

    const auto reading = model::readFoot (*snapshot, { model::Subject::Kind::picture, cue.id }).picture;
    CHECK (reading.texted());
    CHECK_FALSE (reading.keyable());
    CHECK (reading.words == "Act One\nThe forest");
    CHECK (reading.font == "Georgia");
    CHECK (reading.fontSize == doctest::Approx (12.0));
    CHECK (reading.bold);
    CHECK_FALSE (reading.italic);
    CHECK (reading.align == "left");
    CHECK (reading.alignV == "bottom");
    CHECK (reading.lineSpacing == doctest::Approx (100.0));
    CHECK (reading.wrap == doctest::Approx (60.0));
    CHECK (reading.outlineColour == "#102030");
    CHECK (reading.outline == doctest::Approx (4.0));
    CHECK (reading.outlineBlur == doctest::Approx (10.0));

    std::vector<std::string> names;

    for (const auto& block : model::inspect (*snapshot, cue.id).blocks)
        for (const auto& field : block.fields)
            names.push_back (field.name);

    for (const auto* gone : { "words", "font", "fontSize", "bold", "align", "wrap", "outline", "outlineBlur" })
        CHECK (std::find (names.begin(), names.end(), gone) == names.end());
}

TEST_CASE ("tree: a text cue's blanks are published at /godot/text/<name> with tonight's values, and every name written beside them (§61, AKM)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    cue::TextFields fields;
    rig.parameters.setTextFields (&fields);

    const auto cue = rig.document.createCue (list, 0, "video", "", {},
                                             { { "source", "text" }, { "words", "{home} - {away}, {{literal}}" } });
    REQUIRE (cue.ok);

    auto snapshot = rig.publish (1);

    //  Every blank the words hold, empty until a value reaches it; a brace written out is none.
    REQUIRE (snapshot->find ("/godot/text/home") != nullptr);
    REQUIRE (snapshot->find ("/godot/text/away") != nullptr);
    CHECK (snapshot->find ("/godot/text/literal") == nullptr);
    CHECK (model::text (*snapshot, "/godot/text/home").empty());

    //  A value, and a name no words hold yet: both published, written by anybody.
    REQUIRE (fields.set ("home", "3") == cue::TextFields::Set::written);
    REQUIRE (fields.set ("clock", "21:30") == cue::TextFields::Set::written);
    rig.parameters.markStale();
    snapshot = rig.publish (2);

    CHECK (model::text (*snapshot, "/godot/text/home") == "3");
    CHECK (model::text (*snapshot, "/godot/text/clock") == "21:30");
    REQUIRE (snapshot->find ("/godot/text/home") != nullptr);
    CHECK (snapshot->find ("/godot/text/home")->typeTags == "s");
}

TEST_CASE ("client: a text cue's panel reads its fields - each blank once, in order, its value tonight and its address (§61, AKM)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    cue::TextFields fields;
    rig.parameters.setTextFields (&fields);
    REQUIRE (fields.set ("home", "3") == cue::TextFields::Set::written);

    const auto cue = rig.document.createCue (list, 0, "video", "", {},
                                             { { "source", "text" }, { "words", "{home} - {away} ({home}), {{not}}" } });
    REQUIRE (cue.ok);

    const auto reading = model::readFoot (*rig.publish (1), { model::Subject::Kind::picture, cue.id }).picture;
    REQUIRE (reading.fields.size() == 2u);
    CHECK (reading.fields[0].name == "home");
    CHECK (reading.fields[0].value == "3");
    CHECK (reading.fields[0].address == "/godot/text/home");
    CHECK (reading.fields[1].name == "away");
    CHECK (reading.fields[1].value.empty());

    //  A cue that is not text has none.
    const auto still = rig.document.createCue (list, 1, "video", "", {}, { { "source", "picture" }, { "words", "{home}" } });
    REQUIRE (still.ok);
    rig.parameters.markStale();
    CHECK (model::readFoot (*rig.publish (2), { model::Subject::Kind::picture, still.id }).picture.fields.empty());
}

TEST_CASE ("client: a text cue's panel reads the fonts the show carries and what the last fonts command did; each outcome said in words (§62, ALA)")
{
    Rig rig;
    const auto cue = rig.document.createCue ("7K2QM9X4", 0, "video", "", {}, { { "source", "text" }, { "words", "Act One" } });
    REQUIRE (cue.ok);

    EngineState state;
    state.fonts = "DejaVu Sans Mono\tBold, Book\t\t\nStage Sans\tRegular\taround\trestricted\n";
    state.fontsJob = "3\tdone\tcarry\tDejaVu Sans Mono\tcarried\tDejaVuSansMono.ttf, DejaVuSansMono-Bold.ttf";
    rig.parameters.markStale();
    const auto reading = model::readFoot (*rig.parameters.publish (1, state), { model::Subject::Kind::picture, cue.id }).picture;

    REQUIRE (reading.carried.size() == 2u);
    CHECK (reading.carried[0].family == "DejaVu Sans Mono");
    CHECK (reading.carried[0].styles == "Bold, Book");
    CHECK_FALSE (reading.carried[0].around);
    CHECK_FALSE (reading.carried[0].restricted);
    CHECK (reading.carried[1].family == "Stage Sans");
    CHECK (reading.carried[1].around);
    CHECK (reading.carried[1].restricted);

    const auto job = model::fontsJobOf (reading.fontsJob);
    CHECK (job.number == 3u);
    CHECK (job.state == "done");
    CHECK (job.verb == "carry");
    CHECK (job.subject == "DejaVu Sans Mono");
    CHECK (job.result == "carried");
    CHECK (job.detail == "DejaVuSansMono.ttf, DejaVuSansMono-Bold.ttf");

    CHECK (model::carriedFamilies ("").empty());
    CHECK (model::carriedFamilies ("\n\n").empty());
    CHECK (model::carriedFamilies ("Lone").at (0).family == "Lone");
    CHECK (model::fontsJobOf ("").number == 0u);

    const auto words = [] (const char* text) { return model::fontsJobWords (model::fontsJobOf (text)); };
    CHECK (words ("1\tworking\tcarry\tArial\t\t") == "Carrying Arial in the show...");
    CHECK (words ("1\tworking\tremove\tArial\t\t") == "Taking Arial out of the show...");
    CHECK (words ("1\tdone\tcarry\tArial\tcarried\tarial.ttf, arialbd.ttf") == "Arial carried in the show");
    CHECK (words ("2\tdone\tadd\tC:/fonts/Title.otf\tcarried\tTitle.otf") == "Title.otf carried in the show");
    CHECK (words ("3\tdone\tremove\tArial\tremoved\tarial.ttf") == "Arial taken out of the show");
    CHECK (words ("4\tdone\tadd\t/home/me/Licensed.ttf\trestricted\tLicensed Regular")
             == "Licensed.ttf: its licence restricts carrying it");
    CHECK (words ("5\tdone\tadd\t/x/notes.ttf\tnot-a-font\tnotes.ttf: too short to be a font file")
             == "Not carried: notes.ttf: too short to be a font file is not a font Go.dot reads");
    CHECK (words ("6\tdone\tcarry\tNowhere\tnot-installed\t") == "Not carried: Nowhere is not installed on the engine's machine");
    CHECK (words ("7\tdone\tremove\tNowhere\tnot-carried\t") == "Nowhere is not in the show's fonts");
    CHECK (words ("8\tdone\tcarry\tArial\tno-folder\t") == "The show has no folder yet: save it, then carry the font");
    CHECK (words ("9\tdone\tadd\tx.ttf\tfailed\tx.ttf could not be copied into the show") == "Not done: x.ttf could not be copied into the show");
}

TEST_CASE ("client: the show's fonts are carried, added and taken out by a command each, the licence's yes said (§62, ALA, ALB)")
{
    const auto carry = gesture::carryFont ("DejaVu Sans Mono", false);
    CHECK (carry.command == "fonts.carry");
    REQUIRE (carry.args.size() == 3u);
    CHECK (carry.args[0].getString() == "DejaVu Sans Mono");
    CHECK_FALSE (carry.args[1].getBool());
    CHECK_FALSE (carry.args[2].getBool());

    //  And the yes to replacing another file of the same font (audit 2026-12-26, B127).
    CHECK (gesture::carryFont ("DejaVu Sans Mono", false, true).args[2].getBool());

    const auto add = gesture::addFontFile ("C:/fonts/Title.otf", true);
    CHECK (add.command == "fonts.add");
    CHECK (add.args[0].getString() == "C:/fonts/Title.otf");
    CHECK (add.args[1].getBool());

    const auto remove = gesture::removeFont ("DejaVu Sans Mono");
    CHECK (remove.command == "fonts.remove");
    REQUIRE (remove.args.size() == 1u);
}

TEST_CASE ("client: a blur cue is offered on each canvas, and its panel reads its radius and outline as a mask's (§61, AKN)")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto canvas = rig.document.createCanvas ("Stage");
    REQUIRE (canvas.ok);

    const auto choices = model::videoChoices (*rig.publish (1));
    const auto blur = std::find_if (choices.begin(), choices.end(), [] (const model::Choice& c) { return c.label == "Blur"; });
    REQUIRE (blur != choices.end());
    CHECK (blur->section == "On Stage");
    CHECK (std::find (blur->settings.begin(), blur->settings.end(),
                      std::pair<std::string, std::string> { "source", "blur" }) != blur->settings.end());
    CHECK (std::find (blur->settings.begin(), blur->settings.end(),
                      std::pair<std::string, std::string> { "layer", "150" }) != blur->settings.end());

    const auto cue = rig.document.createCue (list, 0, "video", "", {},
                                             { { "source", "blur" }, { "canvas", canvas.id }, { "blur", "45" },
                                               { "shape", "0.1 0.1 0.9 0.1 0.5 0.9" }, { "invert", "true" } });
    REQUIRE (cue.ok);
    rig.parameters.markStale();

    const auto reading = model::readFoot (*rig.publish (2), { model::Subject::Kind::picture, cue.id }).picture;
    CHECK (reading.blurred());
    CHECK (reading.masked());               // its outline drawn and dragged as a mask's
    CHECK_FALSE (reading.painted());
    CHECK_FALSE (reading.graded());
    CHECK (reading.blur == doctest::Approx (45.0));
    CHECK (reading.shape.size() == 3u);
    CHECK (reading.invert);

    std::vector<std::string> names;

    for (const auto& block : model::inspect (*rig.publish (2), cue.id).blocks)
        for (const auto& field : block.fields)
            names.push_back (field.name);

    CHECK (std::find (names.begin(), names.end(), "blur") == names.end());
}

TEST_CASE ("client: a new insert is numbered by kind and given both its names once; what Go.dot sends is never offered back (§47, AAK)")
{
    std::vector<model::VideoInsertRow> inserts;

    auto made = model::newInsertOf (inserts, "spout");
    CHECK (made.name == "Spout insert 1");
    CHECK (made.kind == "spout");
    CHECK (made.sendName == "Go.dot - Spout insert 1 (send)");
    CHECK (made.returnSender == "Go.dot - Spout insert 1 (return)");

    //  Numbered by kind, the first number free.
    model::VideoInsertRow first;
    first.id = "INS00001";
    first.name = "Spout insert 1";
    first.kind = "spout";
    first.sendName = made.sendName;
    inserts.push_back (first);

    CHECK (model::newInsertOf (inserts, "spout").name == "Spout insert 2");
    CHECK (model::newInsertOf (inserts, "ndi").name == "NDI insert 1");

    //  The gesture carries the two names to `videoInsert.create`.
    const auto event = gesture::createVideoInsert (made.name, made.kind, made.sendName, made.returnSender);
    CHECK (event.command == "videoInsert.create");
    REQUIRE (event.args.size() == 4);
    CHECK (event.args[2].getString() == made.sendName);
    CHECK (event.args[3].getString() == made.returnSender);

    //  An older insert, named nothing to send as, sends as the default - which follows its name.
    model::VideoInsertRow older;
    older.id = "INS00002";
    older.name = "Blur";
    inserts.push_back (older);
    CHECK (model::sentAs (older) == "Go.dot - insert Blur");

    //  What Go.dot sends: each sending output's name and each insert's.
    model::VideoOutputRow sending;
    sending.id = "OUT00001";
    sending.name = "Face";
    sending.kind = "spout";
    model::VideoOutputRow display;
    display.id = "OUT00002";
    display.name = "Wall";

    const auto own = model::ownSendNames ({ sending, display }, inserts);
    CHECK (own == std::vector<std::string> { "Go.dot - Face", "Go.dot - Spout insert 1 (send)", "Go.dot - insert Blur" });
}

TEST_CASE ("client: the outputs on the main display are found as the renderer finds them, and one key switches them all (2026-12-17)")
{
    //  A laptop's panel (main), and two monitors of one make beside it.
    std::vector<video::DisplayInfo> displays (3);
    displays[0].name = "Main display 1"; displays[0].id = "panel";  displays[0].isMain = true;
    displays[1].name = "VG27A";          displays[1].id = "left";
    displays[2].name = "VG27A";          displays[2].id = "right";

    model::VideoOutputRow onPanel;
    onPanel.id = "OUT00001"; onPanel.name = "Front"; onPanel.display = "Main display 1";

    model::VideoOutputRow onLeft;
    onLeft.id = "OUT00002"; onLeft.name = "Left"; onLeft.display = "VG27A"; onLeft.displayId = "left";

    //  Bound to the panel last time though named for a monitor: the renderer goes by the identifier.
    model::VideoOutputRow movedHere;
    movedHere.id = "OUT00003"; movedHere.name = "Wall"; movedHere.display = "VG27A"; movedHere.displayId = "panel";

    //  A name two displays share, and no identifier: the renderer opens it nowhere.
    model::VideoOutputRow ambiguous;
    ambiguous.id = "OUT00004"; ambiguous.display = "VG27A";

    //  Sent to another program, though its display row still names the panel.
    model::VideoOutputRow sending;
    sending.id = "OUT00005"; sending.kind = "spout"; sending.display = "Main display 1";

    CHECK (model::landsOnMainDisplay (onPanel, displays));
    CHECK_FALSE (model::landsOnMainDisplay (onLeft, displays));
    CHECK (model::landsOnMainDisplay (movedHere, displays));
    CHECK_FALSE (model::landsOnMainDisplay (ambiguous, displays));
    CHECK_FALSE (model::landsOnMainDisplay (sending, displays));

    const std::vector<model::VideoOutputRow> outputs { onPanel, onLeft, movedHere, ambiguous, sending };
    const auto onMain = model::outputsOnMainDisplay (outputs, displays);
    REQUIRE (onMain.size() == 2);
    CHECK (onMain[0].id == "OUT00001");
    CHECK (onMain[1].id == "OUT00003");

    //  Either on: every one off, the others left alone.
    auto mixed = outputs;
    mixed[2].enabled = false;
    CHECK (model::mainDisplaySwitch (mixed, displays) == Writes { { "/godot/videoOutput/OUT00001/enabled", "false" } });

    //  All off: every one on.
    mixed[0].enabled = false;
    CHECK (model::mainDisplaySwitch (mixed, displays)
             == Writes { { "/godot/videoOutput/OUT00001/enabled", "true" }, { "/godot/videoOutput/OUT00003/enabled", "true" } });

    //  None on the main display: nothing to switch.
    CHECK (model::mainDisplaySwitch ({ onLeft, sending }, displays).empty());
}

TEST_CASE ("client: an output the renderer keeps dark is not on the main display, though its name points there (proofread 2026-12-28, 03-pictures 4)")
{
    /*  Two monitors of one model, the desktop on the second, and the output's own
        switched off: the one left takes the plain name, which is the output's. */
    std::vector<video::DisplayInfo> displays (1);
    displays[0].name = "DELL U2720Q"; displays[0].id = "right"; displays[0].isMain = true;

    model::VideoOutputRow output;
    output.id = "OUT00001"; output.name = "Front"; output.display = "DELL U2720Q";

    //  The renderer's own words for it, from its own rule.
    std::vector<video::DisplayInfo> both (2);
    both[0].name = "DELL U2720Q";    both[0].id = "left";
    both[1].name = "DELL U2720Q #2"; both[1].id = "right"; both[1].isMain = true;

    video::DisplaySeats seats;
    const std::vector<video::DisplaySeats::Wish> wishes { { "OUT00001", "DELL U2720Q", "" } };
    REQUIRE (seats.seat (wishes, both)[0].display == 0);

    const auto seat = seats.seat (wishes, displays)[0];
    REQUIRE (seat.display == -1);

    output.bound = false;
    output.problem = seat.why;
    CHECK_FALSE (model::landsOnMainDisplay (output, displays));
    CHECK (model::outputsOnMainDisplay ({ output }, displays).empty());
    CHECK (model::mainDisplaySwitch ({ output }, displays).empty());

    //  Switched off, the renderer says nothing of where it would go: its name does, and the note with it.
    output.enabled = false;
    CHECK (model::landsOnMainDisplay (output, displays));

    //  And dark for another reason - the renderer not up yet - it is where its name says.
    output.enabled = true;
    output.problem = "the renderer is not running";
    CHECK (model::landsOnMainDisplay (output, displays));
}

TEST_CASE ("client: every warp of the show is offered to copy onto, and a copy writes the shape alone in one step (§47.12)")
{
    Rig rig { "video" };

    //  The fixture's output on its canvas, and a second output with a zone on another canvas.
    const auto other = rig.document.createCanvas ("Cyclo");
    REQUIRE (other.ok);
    const auto back = rig.document.createVideoOutput ("Back", "VD000011");
    REQUIRE (back.ok);
    const auto zone = rig.document.createZone (back.id, other.id);
    REQUIRE (zone.ok);

    const auto snapshot = rig.publish (1);
    const auto targets = model::warpTargets (*snapshot);

    REQUIRE (targets.size() == 3);
    CHECK (targets[0].base == "/godot/videoOutput/VD000021/");
    CHECK (targets[0].outputLabel == "Face");
    CHECK (targets[0].label == "Stage - the output's own");
    CHECK (targets[1].base == "/godot/videoOutput/" + back.id + "/");
    CHECK (targets[1].outputLabel == "Back");
    CHECK (targets[2].base == "/godot/zone/" + zone.id + "/");
    CHECK (targets[2].outputId == back.id);
    CHECK (targets[2].label == "Zone 1: Cyclo");

    //  A shape of three by two, onto the zone: its grid and its points, nothing else.
    auto shape = model::WarpPoints::whole (3, 2);
    shape.x[0] = 0.1;
    const auto writes = model::warpCopyWrites (shape, targets[2].base);

    REQUIRE (writes.size() == 3);
    CHECK (writes[0] == std::pair<std::string, std::string> { targets[2].base + "meshColumns", "3" });
    CHECK (writes[1] == std::pair<std::string, std::string> { targets[2].base + "meshRows", "2" });
    CHECK (writes[2].first == targets[2].base + "mesh");
    CHECK (writes[2].second == model::warpText (shape));

    //  And the engine takes it as one edit, the zone's canvas left as it was.
    const auto event = gesture::setNodes (writes);
    CHECK (event.command == "node.setMany");
    rig.apply (2, "window", event.command, event.args);
    const auto after = rig.publish (3);
    CHECK (model::text (*after, targets[2].base + "meshColumns") == "3");
    CHECK (model::text (*after, targets[2].base + "canvas") == other.id);
}

//==============================================================================
/*  PROCESS CUES IN THE WINDOW (namespace draft §51, PC.4). */
TEST_CASE ("client: a process cue has its own icon and accent, and its button makes one with the starter patch")
{
    CHECK (model::iconFor ("process") == model::Icon::process);
    CHECK (model::accentFor ("process") == "kind-process");

    const auto& kinds = model::cueKinds();
    CHECK (std::find (kinds.begin(), kinds.end(), "process") != kinds.end());

    const auto born = model::bornWith ("process");
    REQUIRE (born.size() == 1u);
    CHECK (born[0].first == "patch");
    CHECK (born[0].second == wfg::process::starterPatch());
    CHECK (model::bornWith ("memo").empty());
}

TEST_CASE ("client: a process cue is inspected by its two MIDI ports, its patch left to the canvas (§65)")
{
    Rig rig;
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("process"), osc::Value::string ("Mapper"),
                                            osc::Value::string ("PRCS0001"),
                                            osc::Value::string ("patch"),
                                            osc::Value::string (wfg::process::starterPatch()) });
    const auto snapshot = rig.publish (2);

    const auto panel = model::inspect (*snapshot, "PRCS0001");
    REQUIRE_FALSE (panel.empty());
    CHECK (panel.kind == "process");

    //  The patch's text is not shown: the canvas at the foot is where it is read and edited.
    std::vector<std::string> order;
    for (const auto& block : panel.blocks)
        for (const auto& field : block.fields)
            if (field.name == "patch" || field.name == "midiIn" || field.name == "midiOut")
                order.push_back (field.name);

    CHECK (order == std::vector<std::string> { "midiIn", "midiOut" });
}

TEST_CASE ("client: a process or script cue's MIDI in and out are menus of the show's ports, by name")
{
    /*  2026-12-03: only a MIDI cue was given the menu, so on a process cue the
        row was a text box, and "port 3" typed in it was a word no port answers
        to. Nobody can guess a port's identifier. */
    Rig rig;
    const auto port = rig.document.createPort ("Lightpad").id;
    REQUIRE_FALSE (port.empty());

    for (const auto* kind : { "process", "script" })
    {
        INFO (kind);
        const auto cue = rig.document.createCue ("7K2QM9X4", 0, kind, "Listens");
        REQUIRE (cue.ok);

        rig.parameters.markStale();
        const auto panel = model::inspect (*rig.publish (2), cue.id);

        for (const auto* name : { "midiIn", "midiOut" })
        {
            INFO (name);
            const auto* row = rowIn (panel, name);
            REQUIRE (row != nullptr);
            CHECK (row->control == model::Control::portRef);

            const auto byName = std::find_if (row->choices.begin(), row->choices.end(),
                                              [&port] (const auto& choice) { return choice.first == port; });
            REQUIRE (byName != row->choices.end());
            CHECK (byName->second.find ("Lightpad") != std::string::npos);
        }
    }
}

TEST_CASE ("client: a process run says what its patch is doing, beside its name")
{
    Rig rig;
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("process"), osc::Value::string ("Mapper"),
                                            osc::Value::string ("PRCS0001") });
    rig.runs.create ("PRCRUN01", "PRCS0001", "process");
    auto* run = rig.runs.find ("PRCRUN01");
    REQUIRE (run != nullptr);
    run->state = cue::runState::playing;

    std::int64_t tick = 2;
    const auto words = [&]
    {
        rig.parameters.markStale();
        for (const auto& row : model::readRuns (*rig.publish (tick++)))
            if (row.id == "PRCRUN01")
                return row.liveWords;
        return std::string ("(no row)");
    };

    run->processState = "starting";
    CHECK (words() == "opening its patch");
    run->processState = "late";
    CHECK (words() == "late - its last tick ran past the budget");
    run->processState = "running";
    CHECK (words().empty());
    run->processSaid = "level: 0.25";
    CHECK (words() == "level: 0.25");

    run->state = cue::runState::failed;
    run->error = "process-stuck";
    CHECK (words() == "stuck - Pure Data is held until Go.dot starts again");
    run->error = "pd-held";
    CHECK (words() == "not opened - another patch is stuck");
}

//==============================================================================
/*  THE PATCH CANVAS'S MODEL (namespace draft §51, PC.5): Pd's sizes, ports,
    hits, and the edits as texts. */
namespace
{
    const char* const canvasPatch =
        "#N canvas 0 50 450 300 12;\n"
        "#X obj 10 20 metro 100;\n"
        "#X msg 10 60 bang;\n"
        "#X floatatom 100 20 5 0 0 0 - - - 0;\n"
        "#X obj 100 60 route a b c;\n"
        "#N canvas 0 0 200 200 inner 0;\n"
        "#X obj 10 10 inlet;\n"
        "#X obj 60 10 inlet;\n"
        "#X obj 10 60 outlet;\n"
        "#X restore 200 20 pd inner;\n"
        "#X obj 200 100 tgl 15 0 /out empty empty 17 7 0 10 #fcfcfc #000000 #000000 0 1;\n"
        "#X connect 0 0 1 0;\n"
        "#X connect 1 0 3 0;\n"
        "#X connect 0 0 3 0;\n";
}

TEST_CASE ("client: a patch is drawn where Pd draws it, each box Pd's size, with Pd's inlets and outlets")
{
    const auto patch = process::parsePatch (canvasPatch);
    const auto view = model::viewPatch (patch);

    CHECK (view.font.charWidth == doctest::Approx (7.0));
    CHECK (view.font.lineHeight == doctest::Approx (16.0));
    CHECK (model::pdFontFor (10).charWidth == doctest::Approx (6.0));
    CHECK (model::pdFontFor (14).size == 12);

    REQUIRE (view.boxes.size() == 6u);

    //  [metro 100]: nine characters at seven pixels, four of margin; a line and five.
    const auto& metro = view.boxes[0];
    CHECK (metro.x == doctest::Approx (10.0));
    CHECK (metro.w == doctest::Approx (67.0));
    CHECK (metro.h == doctest::Approx (21.0));
    CHECK (metro.inlets == 2);
    CHECK (metro.outlets == 1);
    CHECK (metro.lines == std::vector<std::string> { "metro 100" });

    //  A message is at least three characters wide; an atom box its width's.
    CHECK (view.boxes[1].kind == process::BoxKind::message);
    CHECK (view.boxes[1].w == doctest::Approx (4.0 * 7.0 + 4.0));
    CHECK (view.boxes[2].kind == process::BoxKind::number);
    CHECK (view.boxes[2].w == doctest::Approx (5.0 * 7.0 + 2.0));
    CHECK (view.boxes[2].h == doctest::Approx (20.0));

    //  [route a b c]: an outlet each and one for the rest.
    CHECK (view.boxes[3].inlets == 1);
    CHECK (view.boxes[3].outlets == 4);

    //  A subpatch has its [inlet]s and [outlet]s.
    CHECK (view.boxes[4].kind == process::BoxKind::subpatch);
    CHECK (view.boxes[4].inlets == 2);
    CHECK (view.boxes[4].outlets == 1);

    //  A toggle is its size square, and with a send name it has no outlet.
    CHECK (view.boxes[5].w == doctest::Approx (15.0));
    CHECK (view.boxes[5].inlets == 1);
    CHECK (view.boxes[5].outlets == 0);

    //  The lines, from an outlet's foot to an inlet's head.
    REQUIRE (view.lines.size() == 3u);
    CHECK (view.lines[0].x1 == doctest::Approx (10.0 + 3.0));
    CHECK (view.lines[0].y1 == doctest::Approx (20.0 + 21.0));
    CHECK (view.lines[0].y2 == doctest::Approx (60.0));
}

TEST_CASE ("client: what is under a point - an outlet before its box, a box, a line, nothing")
{
    const auto view = model::viewPatch (process::parsePatch (canvasPatch));

    const auto outlet = model::hitPatch (view, 12.0, 40.0);
    CHECK (outlet.what == model::PatchHit::What::outlet);
    CHECK (outlet.item == 0u);

    const auto inlet = model::hitPatch (view, 12.0 + 60.0, 21.0);
    CHECK (inlet.what == model::PatchHit::What::inlet);
    CHECK (inlet.port == 1);

    CHECK (model::hitPatch (view, 40.0, 30.0).what == model::PatchHit::What::box);

    //  Half way down the line from [metro] to [route].
    const auto& line = view.lines[2];
    const auto onLine = model::hitPatch (view, (line.x1 + line.x2) / 2.0, (line.y1 + line.y2) / 2.0);
    CHECK (onLine.what == model::PatchHit::What::line);
    CHECK (onLine.item == 2u);

    CHECK (model::hitPatch (view, 400.0, 250.0).what == model::PatchHit::What::nothing);

    CHECK (model::boxesTouched (view, 0.0, 0.0, 90.0, 50.0) == std::vector<std::size_t> { 0u });
}

TEST_CASE ("client: boxes moved and deleted are texts, Pd's lines renumbered and the rest untouched")
{
    const std::string text = canvasPatch;

    //  Moved: only the moved box's record changes.
    const auto moved = model::patchMoved (text, { 1 }, 5, -100);
    CHECK (moved.find ("#X msg 15 0 bang;\n") != std::string::npos);
    CHECK (moved.find ("#X obj 10 20 metro 100;\n") != std::string::npos);
    CHECK (model::patchMoved (text, { 1 }, 0, 0) == text);

    //  Deleted: [bang( goes with its two lines, and [metro] -> [route] becomes 0 -> 2.
    const auto deleted = process::parsePatch (model::patchDeleted (text, { 1 }, {}));
    REQUIRE (deleted.problem.empty());
    CHECK (deleted.boxesOn (0).size() == 5u);
    REQUIRE (deleted.lines.size() == 1u);
    CHECK (deleted.lines[0].fromBox == 0);
    CHECK (deleted.lines[0].toBox == 2);

    //  A line alone.
    const auto oneLess = process::parsePatch (model::patchDeleted (text, {}, { 0 }));
    CHECK (oneLess.lines.size() == 2u);
    CHECK (oneLess.boxesOn (0).size() == 6u);

    //  A subpatch goes whole, its canvas with it; the box after it moves up.
    const auto noInner = process::parsePatch (model::patchDeleted (text, { 7 }, {}));
    REQUIRE (noInner.problem.empty());
    CHECK (noInner.canvases.size() == 1u);
    CHECK (noInner.boxesOn (0).size() == 5u);
    CHECK (noInner.lines.size() == 3u);
}

TEST_CASE ("client: the canvas at the foot reads a process cue's patch, and its lock")
{
    Rig rig;
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("process"), osc::Value::string ("Mapper"),
                                            osc::Value::string ("PRCS0001"),
                                            osc::Value::string ("patch"), osc::Value::string (canvasPatch) });
    auto reading = model::readPatchFoot (*rig.publish (2), "PRCS0001");
    CHECK (reading.cueId == "PRCS0001");
    CHECK (reading.text == canvasPatch);
    CHECK_FALSE (reading.locked);
    CHECK (reading.runId.empty());

    CHECK (model::readPatchFoot (*rig.publish (3), "B3N8R5TW").cueId.empty());   // not a process cue

    const auto foot = model::readFoot (*rig.publish (4), { model::Subject::Kind::patch, "PRCS0001" }, {});
    CHECK (foot.patch.cueId == "PRCS0001");
    CHECK (foot.notice.empty());
    CHECK (model::followsPick (model::Subject::Kind::patch));
    CHECK (model::wordFor (model::Subject::Kind::patch) == "patch");
    CHECK (model::iconForPanel ("patch") == model::Icon::process);
}

//==============================================================================
/*  SCRIPT CUES IN THE WINDOW (namespace draft §66, SC.5). */
#include <wfg/engine/process/ScriptText.h>

TEST_CASE ("client: a script cue has its own icon and accent, and its button makes one in JavaScript with the starter")
{
    CHECK (model::iconFor ("script") == model::Icon::script);
    CHECK (model::accentFor ("script") == "kind-script");
    CHECK (model::iconForPanel ("code") == model::Icon::script);

    const auto& kinds = model::cueKinds();
    const auto process = std::find (kinds.begin(), kinds.end(), "process");
    const auto script = std::find (kinds.begin(), kinds.end(), "script");
    REQUIRE (script != kinds.end());
    CHECK (script == process + 1);

    const auto born = model::bornWith ("script");
    REQUIRE (born.size() == 2u);
    CHECK (born[0] == std::pair<std::string, std::string> { "language", "javascript" });
    CHECK (born[1].first == "source");
    CHECK (born[1].second == wfg::process::starterScript ("javascript"));
    CHECK (born[1].second.find ("godot.hear(") != std::string::npos);
}

TEST_CASE ("client: a script cue is inspected by its language and two MIDI ports, never its source, and offers its code")
{
    Rig rig;
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("script"), osc::Value::string ("Mapper"),
                                            osc::Value::string ("SCRP0001"),
                                            osc::Value::string ("source"), osc::Value::string ("print(1);") });
    const auto snapshot = rig.publish (2);

    const auto panel = model::inspect (*snapshot, "SCRP0001");
    REQUIRE_FALSE (panel.empty());
    CHECK (panel.kind == "script");

    std::vector<std::string> order;
    const model::Field* language = nullptr;
    for (const auto& block : panel.blocks)
        for (const auto& field : block.fields)
        {
            CHECK (field.name != "source");
            if (field.name == "language" || field.name == "midiIn" || field.name == "midiOut")
                order.push_back (field.name);
            if (field.name == "language")
                language = &field;
        }

    CHECK (order == std::vector<std::string> { "language", "midiIn", "midiOut" });
    REQUIRE (language != nullptr);
    CHECK (language->control == model::Control::choice);
    CHECK (language->value == "javascript");

    const auto openers = model::openersFor ("script", "SCRP0001");
    REQUIRE (openers.size() == 1u);
    CHECK (openers[0].value == "code");
    CHECK (openers[0].control == model::Control::opener);
}

TEST_CASE ("client: a script run says what its script is doing, beside its name")
{
    Rig rig;
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("script"), osc::Value::string ("Mapper"),
                                            osc::Value::string ("SCRP0001") });
    rig.runs.create ("SCRRUN01", "SCRP0001", "script");
    auto* run = rig.runs.find ("SCRRUN01");
    REQUIRE (run != nullptr);
    run->state = cue::runState::playing;

    std::int64_t tick = 2;
    const auto words = [&]
    {
        rig.parameters.markStale();
        for (const auto& row : model::readRuns (*rig.publish (tick++)))
            if (row.id == "SCRRUN01")
                return row.liveWords;
        return std::string ("(no row)");
    };

    run->processState = "starting";
    CHECK (words() == "starting its script");
    run->processState = "running";
    run->processSaid = "level: 0.25";
    CHECK (words() == "level: 0.25");

    run->state = cue::runState::failed;
    run->error = "process-stuck";
    CHECK (words() == "stuck - ended, and the rest run on");
}

TEST_CASE ("client: the editor at the foot reads a script cue's code, its language, its lock and its run")
{
    Rig rig;
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("script"), osc::Value::string ("Mapper"),
                                            osc::Value::string ("SCRP0001"),
                                            osc::Value::string ("language"), osc::Value::string ("lua"),
                                            osc::Value::string ("source"), osc::Value::string ("print(1)") });
    //  A run made ahead and over, so the tree has it from the first publish.
    rig.runs.create ("SCRRUN01", "SCRP0001", "script");
    auto* run = rig.runs.find ("SCRRUN01");
    REQUIRE (run != nullptr);
    run->state = cue::runState::done;

    auto reading = model::readCodeFoot (*rig.publish (2), "SCRP0001");
    CHECK (reading.cueId == "SCRP0001");
    CHECK (reading.language == "lua");
    CHECK (reading.text == "print(1)");
    CHECK_FALSE (reading.locked);
    CHECK (reading.runId.empty());
    CHECK (model::codeStatusWords (reading) == "Lua - runs when its cue runs");

    CHECK (model::readCodeFoot (*rig.publish (3), "B3N8R5TW").cueId.empty());   // not a script cue

    run->state = cue::runState::playing;
    run->processState = "running";
    run->processSaid = "'x' is not defined (line 7)";
    rig.parameters.markStale();
    reading = model::readCodeFoot (*rig.publish (4), "SCRP0001");
    CHECK (reading.runId == "SCRRUN01");
    CHECK (reading.state == "running");
    CHECK (model::lineOfProblem (reading.said) == 7);
    CHECK (model::lineOfProblem ("level: 0.25") == 0);
    CHECK (model::codeStatusWords (reading) == "Lua - running");

    const auto foot = model::readFoot (*rig.publish (5), { model::Subject::Kind::code, "SCRP0001" }, {});
    CHECK (foot.code.cueId == "SCRP0001");
    CHECK (foot.notice.empty());
    CHECK (model::followsPick (model::Subject::Kind::code));
    CHECK (model::wordFor (model::Subject::Kind::code) == "code");
    CHECK (model::subjectKindFor ("code") == model::Subject::Kind::code);

    const auto onMemo = model::readFoot (*rig.publish (6), { model::Subject::Kind::code, "B3N8R5TW" }, {});
    CHECK (onMemo.notice == "Only a script cue has code");
}

TEST_CASE ("client: the lines a script copies fire a cue and hear and send a serial port, in its language")
{
    CHECK (wfg::process::scriptLineToFireCue ("javascript", "B3NK0001") == "godot.fire('B3NK0001');");
    CHECK (wfg::process::scriptLineToFireCue ("lua", "B3NK0001") == "godot.fire('B3NK0001')");
    CHECK (wfg::process::scriptLineToSendSerial ("javascript", "SRL00001") == "godot.send('/godot/serial/SRL00001/out', 'led', 1);");
    CHECK (wfg::process::scriptLinesToHearSerial ("lua", "SRL00001").find ("godot.hear('/godot/serial/SRL00001/in', function (...)")
           == 0u);
    CHECK (wfg::process::starterScript ("lua").rfind ("--", 0) == 0u);
}

TEST_CASE ("client: the canvas at the foot finds its process cue's running patch, its state, said line and ports")
{
    Rig rig;
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("process"), osc::Value::string ("Mapper"),
                                            osc::Value::string ("PRCS0001"),
                                            osc::Value::string ("patch"), osc::Value::string (canvasPatch) });
    rig.runs.create ("PRCRUN01", "PRCS0001", "process");
    auto* run = rig.runs.find ("PRCRUN01");
    REQUIRE (run != nullptr);
    run->state = cue::runState::playing;
    run->processState = "running";
    run->processSaid = "level: 0.25";
    run->processPorts = "/dev/out 0.5\n";

    const auto reading = model::readPatchFoot (*rig.publish (2), "PRCS0001");
    CHECK (reading.runId == "PRCRUN01");
    CHECK (reading.state == "running");
    CHECK (reading.said == "level: 0.25");
    CHECK (reading.ports == "/dev/out 0.5\n");
}

TEST_CASE ("client: a box typed is written as Pd writes it, and an object typed empty goes")
{
    const std::string text = canvasPatch;

    CHECK (model::patchTyped (text, 0, "metro 250").find ("#X obj 10 20 metro 250;\n") != std::string::npos);
    CHECK (model::patchTyped (text, 1, "; /x 1, 2 $1").find ("#X msg 10 60 \\; /x 1 \\, 2 \\$1;\n") != std::string::npos);
    CHECK (model::patchTyped (text, 0, "metro 100") == text);

    //  Typed empty, [metro] goes, and its lines with it.
    const auto gone = process::parsePatch (model::patchTyped (text, 0, "  "));
    CHECK (gone.boxesOn (0).size() == 5u);
    CHECK (gone.lines.size() == 1u);
}

TEST_CASE ("client: a box placed by Pd's Ctrl+1 to Ctrl+5, a line drawn, a piece copied and pasted")
{
    const std::string text = canvasPatch;

    const auto withObject = model::patchPlaced (text, model::Placed::object, 300, 40, "+ 1");
    CHECK (withObject.substr (text.size()) == "#X obj 300 40 + 1;\n");
    CHECK (model::patchPlaced (text, model::Placed::number, 5, 6).substr (text.size())
           == "#X floatatom 5 6 5 0 0 0 - - - 0;\n");
    CHECK (model::patchPlaced (text, model::Placed::comment, 5, 6).substr (text.size()) == "#X text 5 6 comment;\n");

    //  An empty patch is given its canvas first.
    const auto fresh = process::parsePatch (model::patchPlaced ("", model::Placed::message, 1, 2, "bang"));
    CHECK (fresh.problem.empty());
    REQUIRE (fresh.boxes.size() == 1u);
    CHECK (fresh.boxes[0].kind == process::BoxKind::message);

    //  A line from [metro]'s outlet to the number box's inlet; and the ones refused.
    const auto view = model::viewPatch (process::parsePatch (text));
    CHECK (model::patchConnected (view, text, 0, 0, 2, 0).substr (text.size()) == "#X connect 0 0 2 0;\n");
    CHECK (model::patchConnected (view, text, 0, 0, 1, 0) == text);   // already there
    CHECK (model::patchConnected (view, text, 0, 0, 0, 0) == text);   // to itself
    CHECK (model::patchConnected (view, text, 0, 0, 2, 3) == text);   // no such inlet
    CHECK (model::patchConnected (view, text, 0, 1, 2, 0) == text);   // no such outlet

    //  [metro] and [bang( copied: their records, and the line between them from nought.
    const auto piece = model::patchCopied (text, { 0, 1 });
    CHECK (piece == "#X obj 10 20 metro 100;\n#X msg 10 60 bang;\n#X connect 0 0 1 0;\n");

    //  Pasted beside, numbered after the six boxes there.
    const auto pasted = model::patchPasted (text, piece, 10, 10);
    const auto after = process::parsePatch (pasted.text);
    REQUIRE (after.problem.empty());
    CHECK (after.boxesOn (0).size() == 8u);
    CHECK (pasted.boxes.size() == 2u);
    CHECK (after.boxes[pasted.boxes[0]].x == 20);
    CHECK (after.lines.back().fromBox == 6);
    CHECK (after.lines.back().toBox == 7);

    //  A subpatch copied goes whole, and pastes whole.
    const auto inner = model::patchCopied (text, { 7 });
    CHECK (inner.find ("#N canvas 0 0 200 200 inner 0;\n") == 0u);
    const auto twice = process::parsePatch (model::patchPasted (text, inner, 0, 100).text);
    CHECK (twice.canvases.size() == 3u);
    CHECK (twice.problem.empty());
}

TEST_CASE ("client: Copy for a patch gives a box's words, and words paste as boxes, a message after a semicolon (§65, AMJ)")
{
    CHECK (model::wordsToFireCue ("B3NK0001") == "; /godot/cmd/cue/fire B3NK0001");
    CHECK (model::wordsToHearSerial ("K7Q2M9X4") == "r /godot/serial/K7Q2M9X4/in");
    CHECK (model::wordsToSendSerial ("K7Q2M9X4") == "s /godot/serial/K7Q2M9X4/out");

    const std::string text = canvasPatch;
    const auto before = process::parsePatch (text).boxes.size();

    //  The cue's words: one message box where the pointer is, its semicolon as Pd writes it.
    const auto fire = model::patchWordsPasted (text, model::wordsToFireCue ("B3NK0001"), 300, 40);
    CHECK (fire.text.substr (text.size()) == "#X msg 300 40 \\; /godot/cmd/cue/fire B3NK0001;\n");
    CHECK (fire.boxes == std::vector<std::size_t> { before });

    //  Two lines, two objects, a box apart; blank lines and stray spaces taken out.
    const auto both = model::patchWordsPasted (text, "  r /godot/serial/K7Q2M9X4/in\r\n\n s /godot/serial/K7Q2M9X4/out \n", 10, 10);
    const auto parsed = process::parsePatch (both.text);
    REQUIRE (parsed.problem.empty());
    REQUIRE (both.boxes.size() == 2u);
    CHECK (parsed.boxes[both.boxes[0]].kind == process::BoxKind::object);
    CHECK (parsed.boxes[both.boxes[1]].y == parsed.boxes[both.boxes[0]].y + 40);

    //  No words, nothing placed.
    const auto none = model::patchWordsPasted (text, " \n ", 0, 0);
    CHECK (none.boxes.empty());
    CHECK (none.text == text);
}

TEST_CASE ("client: a patch opened in plugdata or Pd, and Pd downloaded - two gestures the engine takes")
{
    Rig rig;
    wfg::process::editor::registerCommands (rig.engine.commands(), rig.document, nullptr, nullptr);

    for (const auto& event : { gesture::editPatch ("PRCS0001"), gesture::installPd(), gesture::patchHelp() })
    {
        INFO ("gesture sends " << event.command);
        CHECK (event.origin == std::string (origin::window));
        const auto* command = rig.engine.commands().find (event.command);
        REQUIRE (command != nullptr);
        CHECK (CommandRegistry::checkArgs (*command, event.args).ok);
    }

    //  The canvas reads what this machine opens a patch in.
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("process"), osc::Value::string ("Mapper"),
                                            osc::Value::string ("PRCS0001") });
    EngineState state;
    state.patchEditor = "plugdata";
    state.patchEditorInstall = "downloading\t40\t\tmsp.ucsd.edu";
    rig.parameters.markStale();
    const auto snapshot = rig.parameters.publish (2, state);
    const auto reading = model::readPatchFoot (*snapshot, "PRCS0001");
    CHECK (reading.editor == "plugdata");
    CHECK (reading.editorInstall == "downloading\t40\t\tmsp.ucsd.edu");
}

//==============================================================================
/*  PC.8: THE PATCH LIVE - the ports readout as values, what a GUI box is, and
    what a hand on one sends to its receive name. */

TEST_CASE ("client: a running patch's ports read as values, its GUI boxes known, and a hand on one says what it sends")
{
    const auto values = model::portValues ("/a 1 2\n/b on\n/c\n");
    CHECK (values.size() == 3u);
    CHECK (values.at ("/a") == "1 2");
    CHECK (values.at ("/b") == "on");
    CHECK (values.at ("/c").empty());
    CHECK (model::portValues ("").empty());

    const auto patch = process::parsePatch (
        "#N canvas 0 50 450 300 12;\n"
        "#X obj 10 10 tgl 15 0 /lit /light empty 17 7 0 10 #fcfcfc #000000 #000000 0 5;\n"
        "#X obj 10 40 bng 15 250 50 0 empty /hit empty 17 7 0 10 #fcfcfc #000000 #000000;\n"
        "#X obj 10 70 hsl 128 15 0 10 0 0 empty /level empty -2 -8 0 10 #fcfcfc #000000 #000000 0 1;\n"
        "#X obj 10 100 vsl 15 128 -1 1 0 0 empty /pan empty 0 -9 0 10 #fcfcfc #000000 #000000 0 1;\n"
        "#X obj 10 240 nbx 5 14 0 100 0 0 empty /n empty 0 -8 0 10 #fcfcfc #000000 #000000 0 256;\n"
        "#X obj 10 270 hradio 15 1 0 4 empty /pick empty 0 -8 0 10 #fcfcfc #000000 #000000 0;\n"
        "#X obj 100 10 metro 100;\n"
        "#X obj 100 40 toggle;\n");
    REQUIRE (patch.problem.empty());

    const auto toggle = model::guiOf (patch, 0);
    REQUIRE (toggle.has_value());
    CHECK (toggle->kind == "tgl");
    CHECK (toggle->send == "/lit");
    CHECK (toggle->receive == "/light");
    CHECK (toggle->nonzero == doctest::Approx (5.0));

    const auto bang = model::guiOf (patch, 1);
    REQUIRE (bang.has_value());
    CHECK (bang->send.empty());           // "empty" is Pd's word for none
    CHECK (bang->receive == "/hit");

    const auto radio = model::guiOf (patch, 5);
    REQUIRE (radio.has_value());
    CHECK (radio->cells == 4);

    CHECK_FALSE (model::guiOf (patch, 6).has_value());     // [metro] is no GUI box
    CHECK_FALSE (model::guiOf (patch, 99).has_value());

    //  [toggle] with no arguments: Pd's defaults, no names.
    const auto bare = model::guiOf (patch, 7);
    REQUIRE (bare.has_value());
    CHECK (bare->kind == "tgl");
    CHECK (bare->receive.empty());

    //  What a hand sends, written as words to compare.
    const auto press = [&patch] (std::size_t box, double fx, double fy, std::optional<double> shown = std::nullopt,
                                 std::optional<double> dragged = std::nullopt) -> std::string
    {
        const auto gui = model::guiOf (patch, box);
        if (! gui.has_value())
            return "no box";
        const auto atoms = model::guiPress (*gui, fx, fy, shown, dragged);
        if (! atoms.has_value())
            return "nothing";
        std::string out;
        for (const auto& atom : *atoms)
            out += (out.empty() ? "" : " ") + (atom.isNumber ? osc::formatDouble (atom.number) : atom.word);
        return out.empty() ? "bang" : out;
    };

    CHECK (press (0, 0.5, 0.5) == "5");                 // off: on, at its nonzero
    CHECK (press (0, 0.5, 0.5, 5.0) == "0");            // on: off
    CHECK (press (1, 0.5, 0.5) == "bang");
    CHECK (press (2, 0.25, 0.5) == "2.5");              // a slider: where the hand is
    CHECK (press (2, 1.5, 0.5) == "10");                // kept inside the box
    CHECK (press (3, 0.5, 0.0) == "1");                 // a vertical one: its top is its high
    CHECK (press (3, 0.5, 1.0) == "-1");
    CHECK (press (4, 0.5, 0.5, 7.0) == "7");            // a number box: what it shows...
    CHECK (press (4, 0.5, 0.5, 7.0, 42.0) == "42");     // ...or what it was dragged to
    CHECK (press (4, 0.5, 0.5, 7.0, 150.0) == "100");   // inside its range
    CHECK (press (5, 0.6, 0.5) == "2");                 // a radio: the cell under the hand
    CHECK (press (5, 1.0, 0.5) == "3");
}

//==============================================================================
/*  PC.10: THE SERIAL TAB'S READING - a port declared through the command,
    where it is and its speed said with node.set, how it is tonight and the
    last line it said, and the ports this machine has. */

TEST_CASE ("client: a serial port declared, said where it is, and read with its state and last line")
{
    Rig rig;
    rig.apply (6, "window", "serial.create", { osc::Value::string ("Arduino") });

    auto ports = model::readSerialPorts (*rig.publish (7));
    REQUIRE (ports.size() == 1u);
    const auto id = ports[0].id;
    CHECK (ports[0].name == "Arduino");
    CHECK (ports[0].path.empty());
    CHECK (ports[0].baud == 115200);
    CHECK (ports[0].framing == "lines");
    CHECK (ports[0].rx);
    CHECK (ports[0].tx);
    CHECK (ports[0].state == "closed");
    CHECK (ports[0].stateWords() == "no port chosen");

    /*  THE SHOW'S LAST CONTAINER BUT ONE, made by the first port: before the
        timecode settings, which are always last (namespace draft §59, AHE). */
    const auto root = rig.document.root();
    CHECK (root.getChild (root.getNumChildren() - 2).getType().toString() == "SerialPorts");
    CHECK (root.getChild (root.getNumChildren() - 1).getType().toString() == "Sync");

    rig.apply (8, "window", "node.set", { osc::Value::string ("/godot/serial/" + id + "/path"), osc::Value::string ("COM3") });
    rig.apply (9, "window", "node.set", { osc::Value::string ("/godot/serial/" + id + "/baud"), osc::Value::string ("9600") });

    wfg::serial::HeardLines heard;
    heard.note (id, "512 13", 9);
    rig.parameters.setSerial (nullptr, &heard);

    ports = model::readSerialPorts (*rig.publish (10));
    REQUIRE (ports.size() == 1u);
    CHECK (ports[0].path == "COM3");
    CHECK (ports[0].baud == 9600);
    CHECK (ports[0].lastLine == "512 13");
    CHECK (ports[0].stateWords() == "closed");

    //  WHAT THIS MACHINE HAS, a path and a few words a line.
    EngineState state;
    state.serialPorts = "COM3\tUSBSER000\nCOM4\t";
    rig.parameters.markStale();
    const auto machine = model::readSystemSerialPorts (*rig.parameters.publish (11, state));
    REQUIRE (machine.size() == 2u);
    CHECK (machine[0].path == "COM3");
    CHECK (machine[0].about == "USBSER000");
    CHECK (machine[1].path == "COM4");
    CHECK (machine[1].about.empty());

    //  UNDER THE LOCK, refused - and no second container.
    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
    rig.apply (12, "window", "serial.create", { osc::Value::string ("Another") });
    CHECK (model::readSerialPorts (*rig.publish (13)).size() == 1u);
    int containers = 0;
    for (const auto& child : rig.document.root())
        if (child.getType().toString() == "SerialPorts")
            ++containers;
    CHECK (containers == 1);
}

TEST_CASE ("client: a device put on a serial port, and back on the network, as the writes of one step")
{
    //  PC.11: the port made to read OSC, the device's port and its transport.
    const auto onSerial = model::deviceOnSerial ("ARDU0001", "SR000001");
    REQUIRE (onSerial.size() == 3u);
    CHECK (onSerial[0] == std::pair<std::string, std::string> { "/godot/serial/SR000001/framing", "slip" });
    CHECK (onSerial[1] == std::pair<std::string, std::string> { "/godot/mount/ARDU0001/serial", "SR000001" });
    CHECK (onSerial[2] == std::pair<std::string, std::string> { "/godot/mount/ARDU0001/transport", "serial" });
    CHECK (model::deviceOnNetwork ("ARDU0001")
             == std::vector<std::pair<std::string, std::string>> { { "/godot/mount/ARDU0001/transport", "udp" } });

    //  Applied through the commands, the device reads as on the port.
    Rig rig;
    rig.apply (5, "window", "serial.create", { osc::Value::string ("Arduino"), osc::Value::string ("SR000001") });
    rig.apply (6, "window", "mount.create", { osc::Value::string ("/sensor"), osc::Value::string ("") });
    auto devices = model::readDevices (*rig.publish (7));
    std::string deviceId;
    for (const auto& device : devices)
        if (device.prefix == "/sensor")
            deviceId = device.id;
    REQUIRE (! deviceId.empty());

    rig.apply (8, "window", "node.setMany", [&]
    {
        std::vector<osc::Value> args;
        for (const auto& [address, value] : model::deviceOnSerial (deviceId, "SR000001"))
        {
            args.push_back (osc::Value::string (address));
            args.push_back (osc::Value::string (value));
        }
        return args;
    }());

    devices = model::readDevices (*rig.publish (9));
    for (const auto& device : devices)
        if (device.id == deviceId)
        {
            CHECK (device.transport == "serial");
            CHECK (device.serial == "SR000001");
        }
    const auto ports = model::readSerialPorts (*rig.publish (10));
    REQUIRE (ports.size() == 1u);
    CHECK (ports[0].framing == "slip");
}

TEST_CASE ("client: a sweep of the analysis cache somebody asked for is said as it starts and ends, the one at launch never (§52)")
{
    using client::model::CacheSweepRow;
    using client::model::cacheSweepNews;

    const CacheSweepRow none;

    CacheSweepRow launch;
    launch.number = 1;
    launch.state = "done";
    launch.removed = 7;
    launch.bytes = 3 * 1024 * 1024;

    CHECK (cacheSweepNews (none, launch).empty());

    CacheSweepRow asked;
    asked.number = 2;
    asked.state = "sweeping";
    asked.asked = true;

    CHECK (cacheSweepNews (launch, asked) == "Cleaning up the analysis cache...");
    CHECK (cacheSweepNews (asked, asked).empty());

    auto ended = asked;
    ended.state = "done";
    ended.removed = 12;
    ended.bytes = 356515840;   // 340 MB to a tenth, in integers whatever the locale

    CHECK (cacheSweepNews (asked, ended) == "Analysis cache cleaned up: 12 files removed, 340.0 MB freed.");

    ended.removed = 1;
    ended.bytes = 1500;
    CHECK (cacheSweepNews (asked, ended) == "Analysis cache cleaned up: 1 file removed, 2 kB freed.");

    ended.removed = 0;
    ended.bytes = 0;
    CHECK (cacheSweepNews (asked, ended) == "Analysis cache cleaned up: nothing to remove.");

    auto skipped = asked;
    skipped.state = "skipped";
    skipped.problem = "could not read empty.mov";
    CHECK (cacheSweepNews (asked, skipped) == "The analysis cache was not cleaned up: could not read empty.mov.");
}

//==============================================================================
/*  A SOUND'S EDIT IN THE WINDOW'S MODEL (namespace draft §55). */

TEST_CASE ("client: the waveform's reading carries the sound's sections, the edit's state, and whether it may be edited")
{
    Rig rig ("phase4");
    doc::registerSectionCommands (rig.engine.commands(), rig.document,
                                  doc::MediaFacts { [] (const std::string&) { return 30.0; }, {}, {} });

    const model::Subject waveform { model::Subject::Kind::waveform, "P4MED001" };

    auto reading = model::readFoot (*rig.publish (1), waveform);
    CHECK (reading.sections.empty());
    CHECK_FALSE (reading.frozen);
    CHECK (reading.editable);
    CHECK (reading.render.state.empty());

    REQUIRE (rig.apply (2, "cli", "section.split", { osc::Value::string ("P4MED001"), osc::Value::float64 (10.0) }).applied == 1);
    reading = model::readFoot (*rig.publish (2), waveform);

    REQUIRE (reading.sections.size() == 2u);
    CHECK (reading.sections[0].index == 0);
    CHECK (reading.sections[0].in == doctest::Approx (0.0));
    CHECK (reading.sections[0].out == doctest::Approx (10.0));
    CHECK (reading.sections[1].index == 1);
    CHECK (reading.sections[1].in == doctest::Approx (10.0));
    CHECK (reading.sections[1].out == doctest::Approx (30.0));
    CHECK (reading.sections[1].fadeIn == doctest::Approx (0.01));
    CHECK (reading.sections[1].fadeOut == doctest::Approx (0.0));   // the whole file's end, as recorded
    CHECK (reading.sections[0].fadeOut == doctest::Approx (0.01));
    CHECK (reading.sections[1].trimDb == doctest::Approx (0.0));
    CHECK (reading.fileLength == doctest::Approx (30.0));   // the tree's duration: the sections put together
    CHECK (reading.editable);

    /*  Frozen: the sections wait, nothing may be edited, the file is the bounce. */
    const auto file = reading.file;
    REQUIRE (rig.apply (3, "cli", "media.frozen", { osc::Value::string ("P4MED001"), osc::Value::string (file),
                                                    osc::Value::string ("bounce (edit).wav") }).applied == 1);
    reading = model::readFoot (*rig.publish (3), waveform);
    CHECK (reading.frozen);
    CHECK (reading.editSource == file);
    CHECK (reading.file == "bounce (edit).wav");
    CHECK (reading.sections.size() == 2u);
    CHECK_FALSE (reading.editable);

    REQUIRE (rig.apply (4, "cli", "media.unfreeze", { osc::Value::string ("P4MED001") }).applied == 1);
    reading = model::readFoot (*rig.publish (4), waveform);
    CHECK_FALSE (reading.frozen);
    CHECK (reading.editable);

    /*  And not under the lock. */
    REQUIRE (rig.apply (5, "cli", "node.set", { osc::Value::string ("/godot/document/locked"), osc::Value::string ("true") }).applied == 1);
    reading = model::readFoot (*rig.publish (5), waveform);
    CHECK (reading.locked);
    CHECK_FALSE (reading.editable);

    //  A cue that is not a sound has no sections to read, whatever is published.
    CHECK (model::readSections (*rig.publish (5), "P4GRP001").empty());
}

TEST_CASE ("client: the waveform's reading of a movie says whether its edit may be made here, and why not (§55.5)")
{
    Rig rig ("phase4");

    /*  A MOVIE CUE beside the sound, and a media table for the analyser's
        facts about its file - the folder nowhere, since nothing is read. */
    const auto parent = rig.document.findById ("P4MED001").getParent()[juce::Identifier ("id")].toString().toStdString();
    const auto movieId = rig.document.createCue (parent, 0, "video", "Clip").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movieId + "/source", "movie").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movieId + "/file", "clip.mov").ok);
    rig.parameters.markStale();

    audio::MediaInfo media { rig.document, juce::File::getSpecialLocation (juce::File::tempDirectory)
                                              .getChildFile ("godot-nowhere-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)))
                                              .getFullPathName().toStdString() };
    rig.parameters.setMediaInfo (&media);

    const model::Subject waveform { model::Subject::Kind::waveform, movieId };

    /*  NOT READ YET: the row waits, in words. */
    auto reading = model::readFoot (*rig.publish (1), waveform);
    CHECK (reading.movie);
    CHECK (reading.codec.empty());
    CHECK (reading.frameRate == doctest::Approx (0.0));
    CHECK_FALSE (reading.hapMovie);
    CHECK_FALSE (reading.editable);
    CHECK (reading.editWords == "Reading the movie - the row wakes once Go.dot has read its frames");

    /*  A PREVIEW: convert it first. */
    audio::MediaRecord record;
    record.codec = "avc1";
    record.frameRate = 25.0;
    media.publish ("clip.mov", record);
    reading = model::readFoot (*rig.publish (2), waveform);
    CHECK (reading.codec == "avc1");
    CHECK (reading.frameRate == doctest::Approx (25.0));
    CHECK_FALSE (reading.hapMovie);
    CHECK_FALSE (reading.editable);
    CHECK (reading.editWords == "Convert the movie to HAP to edit it (Show > Convert the movie to HAP)");

    /*  HAP: the row is live. */
    record.codec = "Hap5";
    media.publish ("clip.mov", record);
    reading = model::readFoot (*rig.publish (3), waveform);
    CHECK (reading.hapMovie);
    CHECK (reading.editable);
    CHECK (reading.editWords.empty());
    CHECK (reading.sections.empty());

    /*  Its sections read as a sound's; frozen, nothing may be edited. */
    REQUIRE (rig.document.splitSection (movieId, 1.0, 30.0, {}).ok);
    rig.parameters.markStale();
    reading = model::readFoot (*rig.publish (4), waveform);
    REQUIRE (reading.sections.size() == 2u);
    CHECK (reading.sections[1].in == doctest::Approx (1.0));
    CHECK (reading.editable);

    REQUIRE (rig.document.freezeEdit (movieId, "clip.mov", "clip (edit).mov").ok);
    rig.parameters.markStale();
    reading = model::readFoot (*rig.publish (5), waveform);
    CHECK (reading.frozen);
    CHECK (reading.editSource == "clip.mov");
    CHECK (reading.file == "clip (edit).mov");
    CHECK_FALSE (reading.editable);

    REQUIRE (rig.document.unfreezeEdit (movieId).ok);
    rig.parameters.markStale();
    CHECK (model::readFoot (*rig.publish (6), waveform).editable);

    /*  And not under the lock; and a sound is never asked about a codec. */
    REQUIRE (rig.apply (7, "cli", "node.set", { osc::Value::string ("/godot/document/locked"), osc::Value::string ("true") }).applied == 1);
    reading = model::readFoot (*rig.publish (7), waveform);
    CHECK (reading.locked);
    CHECK_FALSE (reading.editable);

    const auto sound = model::readFoot (*rig.publish (7), { model::Subject::Kind::waveform, "P4MED001" });
    CHECK (sound.codec.empty());
    CHECK_FALSE (sound.hapMovie);
    CHECK (sound.editWords.empty());

    rig.parameters.setMediaInfo (nullptr);
}

namespace
{
    /*  The engine's sections for the window's rows, field for field. */
    std::vector<doc::Section> engineSections (const std::vector<model::SectionRow>& rows)
    {
        std::vector<doc::Section> out;

        for (const auto& row : rows)
        {
            doc::Section section;
            section.id = row.id;
            section.in = row.in;
            section.out = row.out;
            section.trimDb = row.trimDb;
            section.fadeIn = row.fadeIn;
            section.fadeOut = row.fadeOut;
            section.fadeInCurve = row.fadeInCurve;
            section.fadeOutCurve = row.fadeOutCurve;
            section.gap = row.gap;
            out.push_back (section);
        }

        return out;
    }

    model::SectionRow sectionRow (const char* id, double in, double out, double fadeIn = 0.01, double fadeOut = 0.01, double gap = 0.0)
    {
        model::SectionRow r;
        r.id = id;
        r.in = in;
        r.out = out;
        r.fadeIn = fadeIn;
        r.fadeOut = fadeOut;
        r.gap = gap;
        return r;
    }
}

TEST_CASE ("client: an edited second placed in the file, and the file's cuts on the edited timeline, as the engine places them (§55.5)")
{
    const std::vector<model::SectionRow> rows { { "C", 0, 20.0, 30.0 }, { "A", 1, 0.0, 10.0 }, { "B", 2, 10.0, 20.0 } };
    const auto same = engineSections (rows);

    for (const double second : { -1.0, 0.0, 2.5, 9.999, 10.0, 12.5, 29.0, 30.0, 31.0 })
    {
        const auto ours = model::placeOf (rows, second);
        const auto theirs = doc::placeOf (same, second);
        INFO ("at " << second);
        REQUIRE (ours.has_value() == theirs.has_value());

        if (ours.has_value())
        {
            CHECK (ours->index == theirs->index);
            CHECK (ours->fileSecond == doctest::Approx (theirs->fileSecond));
        }
    }

    CHECK (model::placeOf (rows, 2.5)->fileSecond == doctest::Approx (22.5));
    CHECK (model::placeOf (rows, 12.5)->fileSecond == doctest::Approx (2.5));
    CHECK (model::placeOf (rows, 30.0)->index == 2);
    CHECK_FALSE (model::placeOf (rows, 31.0).has_value());
    CHECK_FALSE (model::placeOf ({}, 1.0).has_value());

    /*  THE FILE'S CUTS, laid where their sections now are: 24 s is 4 s into
        the first block, 5 s is 15 s in; 20 s is an edge and not inside
        anything; and with no sections the cuts are the file's own. */
    const std::vector<double> cuts { 5.0, 20.0, 24.0 };
    CHECK (model::cutsOnTimeline (rows, cuts) == std::vector<double> { 4.0, 15.0 });
    CHECK (model::cutsOnTimeline ({}, cuts) == cuts);
}

TEST_CASE ("client: the sections' arithmetic is the engine's")
{
    auto bent = sectionRow ("C", 20.0, 30.0, 0.6, 0.3, 1.5);
    bent.fadeInCurve = 0.4;
    const std::vector<model::SectionRow> rows { sectionRow ("A", 0.0, 10.0, 0.0, 0.5), sectionRow ("B", 2.0, 3.0, 1.6, 0.6),
                                                bent, sectionRow ("D", 30.0, 30.5, 0.2, 0.9) };
    const auto same = engineSections (rows);

    const auto ours = model::sectionStarts (rows);
    const auto theirs = doc::sectionStarts (same);
    REQUIRE (ours.size() == theirs.size());

    for (std::size_t i = 0; i < ours.size(); ++i)
        CHECK (ours[i] == doctest::Approx (theirs[i]));

    CHECK (model::editedLength (rows) == doctest::Approx (doc::editedLength (same)));
    CHECK (model::continuousJoin (rows[0], rows[1]) == doc::isContinuousJoin (same[0], same[1]));

    for (std::size_t k = 0; k <= rows.size(); ++k)
        CHECK (model::isJoin (rows, k) == doc::isJoin (same, k));

    /*  THE FADES, held and heard, against the engine's - with a gap, a
        join, a join still one in the file and a short section. */
    const auto check = [] (const std::vector<model::SectionRow>& mine, const std::vector<doc::Section>& engines)
    {
        const auto heldOurs = model::clampFades (mine);
        const auto heldTheirs = doc::clampFades (engines);
        const auto heardOurs = model::heardFades (mine);
        const auto heardTheirs = doc::heardFades (engines);

        for (std::size_t k = 0; k < mine.size(); ++k)
        {
            INFO ("section " << k);
            CHECK (heldOurs[k].fadeIn == doctest::Approx (heldTheirs[k].fadeIn));
            CHECK (heldOurs[k].fadeOut == doctest::Approx (heldTheirs[k].fadeOut));
            CHECK (heardOurs[k].in == doctest::Approx (heardTheirs[k].in));
            CHECK (heardOurs[k].out == doctest::Approx (heardTheirs[k].out));
            CHECK (heardOurs[k].inCentred == heardTheirs[k].inCentred);
            CHECK (heardOurs[k].outCentred == heardTheirs[k].outCentred);
            CHECK (heardOurs[k].plainIn == heardTheirs[k].plainIn);
            CHECK (heardOurs[k].inCurve == doctest::Approx (heardTheirs[k].inCurve));
        }
    };

    check (rows, same);

    for (const double asked : { 0.0, 0.2, 1.6, 4.0, 25.0 })
        for (std::size_t k = 0; k < rows.size(); ++k)
        {
            auto trial = rows;
            trial[k].fadeIn = asked;
            trial[k].fadeOut = asked / 2.0;
            check (trial, engineSections (trial));
        }

    const std::vector<model::SectionRow> split { sectionRow ("A", 0.0, 10.0), sectionRow ("B", 10.0, 20.0, 0.5) };
    check (split, engineSections (split));
    CHECK (model::heardFades (split)[1].in == doctest::Approx (0.0));

    for (const auto p : { 0.0, 0.3, 0.5, 1.0 })
        for (const auto c : { -1.0, -0.4, 0.0, 0.7, 1.0 })
            for (const auto picture : { false, true })
                CHECK (model::fadeGain (p, c, picture) == doctest::Approx (doc::fadeGain (p, c, picture)));
}

TEST_CASE ("client: what a handle's drag would do is what the engine does - an edge, a fade, a curve, alone or together (55.9)")
{
    /*  A show with the engine's doors, and the window's restatement of each
        handle beside them: the edit the drag draws is the edit that lands. */
    Rig rig ("phase4");
    doc::registerSectionCommands (rig.engine.commands(), rig.document,
                                  doc::MediaFacts { [] (const std::string&) { return 30.0; }, {}, {} });

    const auto cue = rig.document.findById ("P4MED001");
    REQUIRE (rig.document.splitSection ("P4MED001", 10.0, 30.0, {}).ok);
    REQUIRE (rig.document.splitSection ("P4MED001", 20.0, 30.0, {}).ok);
    auto cut = rig.document.sectionsOf (cue);
    REQUIRE (rig.document.moveSection (cut[2].id, 1).ok);   // two real joins
    REQUIRE (rig.document.setSectionGap (rig.document.sectionsOf (cue)[2].id, 2.0).ok);   // and a gap before the last

    const auto rowsOf = [&rig, &cue]
    {
        std::vector<model::SectionRow> rows;

        for (const auto& s : rig.document.sectionsOf (cue))
        {
            model::SectionRow r;
            r.id = s.id;
            r.in = s.in;
            r.out = s.out;
            r.trimDb = s.trimDb;
            r.fadeIn = s.fadeIn;
            r.fadeOut = s.fadeOut;
            r.fadeInCurve = s.fadeInCurve;
            r.fadeOutCurve = s.fadeOutCurve;
            r.gap = s.gap;
            rows.push_back (r);
        }

        return rows;
    };

    const auto same = [] (const std::vector<model::SectionRow>& ours, const std::vector<model::SectionRow>& theirs)
    {
        REQUIRE (ours.size() == theirs.size());

        for (std::size_t k = 0; k < ours.size(); ++k)
        {
            INFO ("section " << k);
            CHECK (ours[k].in == doctest::Approx (theirs[k].in));
            CHECK (ours[k].out == doctest::Approx (theirs[k].out));
            CHECK (ours[k].gap == doctest::Approx (theirs[k].gap));
            CHECK (ours[k].fadeIn == doctest::Approx (theirs[k].fadeIn));
            CHECK (ours[k].fadeOut == doctest::Approx (theirs[k].fadeOut));
            CHECK (ours[k].fadeInCurve == doctest::Approx (theirs[k].fadeInCurve));
            CHECK (ours[k].fadeOutCurve == doctest::Approx (theirs[k].fadeOutCurve));
        }
    };

    struct Fade { std::size_t index; bool inSide; double seconds; bool alone; };

    for (const auto& fade : { Fade { 1, true, 0.4, false }, Fade { 1, true, 0.9, true }, Fade { 0, false, 0.3, false },
                              Fade { 2, true, 5.0, false }, Fade { 1, false, 30.0, false } })
    {
        INFO ("fade " << fade.index << (fade.inSide ? " in " : " out ") << fade.seconds << (fade.alone ? " alone" : ""));
        const auto drawn = model::withFade (rowsOf(), fade.index, fade.inSide, fade.seconds, fade.alone);
        REQUIRE (rig.document.fadeSection (rowsOf()[fade.index].id, fade.inSide, fade.seconds, fade.alone).ok);
        same (drawn, rowsOf());
    }

    struct Curve { std::size_t index; bool inSide; double curve; bool alone; };

    for (const auto& curve : { Curve { 1, true, 0.5, false }, Curve { 1, true, -0.2, true }, Curve { 0, false, 1.0, false } })
    {
        const auto drawn = model::withCurve (rowsOf(), curve.index, curve.inSide, curve.curve, curve.alone);
        REQUIRE (rig.document.curveSection (rowsOf()[curve.index].id, curve.inSide, curve.curve, curve.alone).ok);
        same (drawn, rowsOf());
    }

    /*  EDGES, through the handle's clamp: a roll at a join, a trim beside the
        gap, the first section's start into the silence it makes. */
    struct Edge { std::size_t index; bool inSide; double timelineSeconds; };

    for (const auto& edge : { Edge { 1, true, 11.0 }, Edge { 1, false, 19.5 }, Edge { 2, true, 24.0 }, Edge { 0, true, 3.0 },
                              Edge { 2, true, 0.0 } })
    {
        INFO ("edge " << edge.index << (edge.inSide ? " in at " : " out at ") << edge.timelineSeconds);
        const auto rows = rowsOf();
        const auto fileSeconds = model::edgeFromHandle (rows, edge.index, edge.inSide, edge.timelineSeconds, 30.0);
        const auto drawn = model::withEdge (rows, edge.index, edge.inSide, fileSeconds);
        REQUIRE (rig.document.edgeSection (rows[edge.index].id, edge.inSide, fileSeconds).ok);
        same (drawn, rowsOf());
    }

    /*  A SLIDE (55.13), held between its neighbours: the last into the open,
        the middle and the first as far as their silence lets them. */
    for (const auto pick : { std::size_t { 2 }, std::size_t { 1 }, std::size_t { 0 } })
    {
        INFO ("slide " << pick);
        const auto rows = rowsOf();
        const auto limits = model::placeLimits (rows, pick);
        CHECK (limits.first <= limits.second);
        const auto seconds = std::min (limits.second, limits.first + 0.75);
        const auto drawn = model::withPlace (rows, pick, seconds);
        REQUIRE (rig.document.placeSection (rows[pick].id, seconds).ok);
        same (drawn, rowsOf());
    }
}

TEST_CASE ("client: the handles on the bar - where each is, which one the pointer is on, and the fade under the wheel (55.9)")
{
    //  Three sections over a 40 s view on 400 px: the second after a gap of 2 s, the third touching it.
    const std::vector<model::SectionRow> rows { sectionRow ("A", 0.0, 10.0, 0.0, 1.0), sectionRow ("B", 20.0, 28.0, 1.0, 2.0, 2.0),
                                                sectionRow ("C", 2.0, 12.0, 2.0, 0.0) };
    model::View view;
    view.reset (40.0);
    const auto x = [&view] (double seconds) { return view.xForSeconds (seconds, 400); };
    constexpr int height = 100;

    //  The fade handles: A's out inside (9 s), B's in inside (13 s), B's out and C's in centred on the join at 20 s.
    CHECK (model::fadeHandleSeconds (rows, 0, false) == doctest::Approx (9.0));
    CHECK (model::fadeHandleSeconds (rows, 1, true) == doctest::Approx (13.0));
    CHECK (model::fadeHandleSeconds (rows, 1, false) == doctest::Approx (19.0));
    CHECK (model::fadeHandleSeconds (rows, 2, true) == doctest::Approx (21.0));

    const auto top = 2.0, foot = static_cast<double> (height) - 2.0;
    CHECK (model::hitGrip (rows, view, 400, height, x (9.0), top, 7.0, true) == model::GripHit { model::Grip::fadeOut, 0 });
    CHECK (model::hitGrip (rows, view, 400, height, x (21.0), top, 7.0, true) == model::GripHit { model::Grip::fadeIn, 2 });
    CHECK (model::hitGrip (rows, view, 400, height, x (12.0), foot, 7.0, true) == model::GripHit { model::Grip::edgeIn, 1 });
    CHECK (model::hitGrip (rows, view, 400, height, x (10.0), foot, 7.0, true) == model::GripHit { model::Grip::edgeOut, 0 });
    CHECK (model::hitGrip (rows, view, 400, height, x (20.0), foot, 7.0, true) == model::GripHit { model::Grip::edgeIn, 2 });   // the join's one edge

    //  The volume in the middle at its trim's height; nothing in the middle of nowhere, nothing without the volume shown.
    const auto unity = static_cast<double> (height) * (1.0 - model::laneHeightFor (0.0));
    CHECK (model::hitGrip (rows, view, 400, height, x (5.0), unity, 7.0, true) == model::GripHit { model::Grip::volume, 0 });
    CHECK (model::hitGrip (rows, view, 400, height, x (5.0), unity, 7.0, false).grip == model::Grip::none);
    CHECK (model::hitGrip (rows, view, 400, height, x (5.0), 60.0, 7.0, true).grip == model::Grip::none);

    //  A fade handle dragged: centred on a join twice the distance, inside the distance itself.
    CHECK (model::fadeFromHandle (rows, 2, true, 22.0) == doctest::Approx (4.0));
    CHECK (model::fadeFromHandle (rows, 1, true, 14.5) == doctest::Approx (2.5));
    CHECK (model::fadeFromHandle (rows, 0, false, 7.0) == doctest::Approx (3.0));

    //  An edge dragged: held inside the silence, and a roll held to what leaves both sections something.
    CHECK (model::edgeFromHandle (rows, 1, true, 9.0, 40.0) == doctest::Approx (18.0));   // B's in no further back than its gap
    CHECK (model::edgeFromHandle (rows, 2, true, 40.0, 40.0) == doctest::Approx (12.0 - 0.001));

    //  The wheel's fade: the side of the join the pointer is on, and a short fade's grace.
    CHECK (model::fadeAt (rows, 19.5, 0.1) == std::make_optional (std::make_pair (std::size_t { 1 }, false)));
    CHECK (model::fadeAt (rows, 20.5, 0.1) == std::make_optional (std::make_pair (std::size_t { 2 }, true)));
    CHECK (model::fadeAt (rows, 12.5, 0.1) == std::make_optional (std::make_pair (std::size_t { 1 }, true)));
    CHECK_FALSE (model::fadeAt (rows, 5.0, 0.1).has_value());
    CHECK (model::fadeAt (rows, 0.05, 0.1) == std::make_optional (std::make_pair (std::size_t { 0 }, true)));

    CHECK (model::sectionAt (rows, 11.0) == std::nullopt);
    CHECK (model::sectionAt (rows, 15.0) == std::make_optional (std::size_t { 1 }));
}

TEST_CASE ("client: the sections laid on the bar, hit, and dropped")
{
    const std::vector<model::SectionRow> rows { { "A", 0, 0.0, 10.0 }, { "B", 1, 10.0, 20.0 }, { "C", 2, 20.0, 30.0 } };
    model::View view;
    view.reset (30.0);

    const auto layout = model::layoutSections (rows, view, 300);
    REQUIRE (layout.size() == 3u);
    CHECK (layout[1].index == 1);
    CHECK (layout[1].x0 == doctest::Approx (100.0));
    CHECK (layout[1].x1 == doctest::Approx (200.0));

    CHECK (model::hitSection (layout, 150.0, 7.0).hit == model::SectionHit::block);
    CHECK (model::hitSection (layout, 150.0, 7.0).index == 1);
    CHECK (model::hitSection (layout, 102.0, 7.0).hit == model::SectionHit::join);
    CHECK (model::hitSection (layout, 102.0, 7.0).index == 1);
    CHECK (model::hitSection (layout, 3.0, 7.0).hit == model::SectionHit::block);   // no join on the first
    CHECK (model::hitSection (layout, 3.0, 7.0).index == 0);
    CHECK (model::hitSection (layout, 400.0, 7.0).hit == model::SectionHit::none);

    CHECK (model::dropSlotFor (rows, view, 300, 2, 20.0) == 0);     // the chorus before the intro
    CHECK (model::dropSlotFor (rows, view, 300, 0, 160.0) == 1);    // the intro after the verse
    CHECK (model::dropSlotFor (rows, view, 300, 0, 30.0) == -1);    // where it is
    CHECK (model::dropSlotFor (rows, view, 300, 2, 290.0) == -1);
    CHECK (model::dropSlotFor (rows, view, 300, 5, 10.0) == -1);

    /*  Zoomed onto the verse, the intro is off the bar and left out. */
    view.frame (12.0, 18.0);
    const auto zoomed = model::layoutSections (rows, view, 300);
    REQUIRE (zoomed.size() == 1u);
    CHECK (zoomed[0].index == 1);

    CHECK (model::crossfadeFromDrag (10.0, 10.25) == doctest::Approx (0.5));
    CHECK (model::crossfadeFromDrag (10.0, 9.9) == doctest::Approx (0.2));
}

TEST_CASE ("client: a trim's words, the render's words, and every section gesture's command")
{
    CHECK (model::trimText (-6.0) == "-6 dB");
    CHECK (model::trimText (0.0) == "0 dB");
    CHECK (model::trimText (3.25) == "+3.3 dB");
    CHECK (model::trimFrom ("-6").value() == doctest::Approx (-6.0));
    CHECK (model::trimFrom (" -6.5 dB").value() == doctest::Approx (-6.5));
    CHECK (model::trimFrom ("silence").value() == doctest::Approx (-120.0));
    CHECK_FALSE (model::trimFrom ("loud").has_value());
    CHECK (model::sectionLabel ({ "B", 1, 10.0, 20.0 }, 1).rfind ("2  ", 0) == 0);

    model::EditRenderRow row;
    CHECK (model::renderWords (row).empty());
    row.state = "rendering";
    row.percent = 42;
    CHECK (model::renderWords (row) == "rendering the edit, 42 %");
    row.state = "done";
    CHECK (model::renderWords (row) == "the edit is rendered");
    row.state = "failed";
    row.problem = "stopped";
    CHECK (model::renderWords (row) == "the edit could not be rendered: stopped");

    const auto split = gesture::sectionSplit ("C1", 7.5);
    CHECK (split.command == "section.split");
    REQUIRE (split.args.size() == 2u);
    CHECK (split.args[0].getString() == "C1");
    CHECK (split.args[1].asDouble() == doctest::Approx (7.5));
    CHECK (gesture::sectionJoin ("S1").command == "section.join");
    CHECK (gesture::sectionTrim ("S1", 1.0, 2.0).command == "section.trim");
    CHECK (gesture::sectionTrim ("S1", 1.0, 2.0).args[2].asDouble() == doctest::Approx (2.0));
    CHECK (gesture::sectionMove ("S1", 2).command == "section.move");
    CHECK (gesture::sectionMove ("S1", 2).args[1].getInt32() == 2);
    CHECK (gesture::sectionRemove ("S1").command == "section.remove");
    CHECK (gesture::sectionClear ("C1").command == "section.clear");

    //  A slide by seconds, what follows with it (§82); and its preview, the engine's own arithmetic.
    CHECK (gesture::sectionSlide ("S1", -2.5).command == "section.slide");
    CHECK (gesture::sectionSlide ("S1", -2.5).args[1].asDouble() == doctest::Approx (-2.5));
    {
        std::vector<model::SectionRow> sections (2);
        sections[0].id = "A";
        sections[0].in = 0.0;
        sections[0].out = 10.0;
        sections[1].id = "B";
        sections[1].index = 1;
        sections[1].in = 10.0;
        sections[1].out = 20.0;

        const auto pushed = model::withSlide (sections, 1, 2.0);
        CHECK (pushed[1].gap == doctest::Approx (2.0));
        CHECK (pushed[1].under == doctest::Approx (0.0));

        const auto beneath = model::withSlide (sections, 1, -3.0);
        CHECK (beneath[1].gap == doctest::Approx (0.0));
        CHECK (beneath[1].under == doctest::Approx (3.0));
        CHECK (beneath[1].in == doctest::Approx (13.0));
        CHECK (model::editedLength (beneath) == doctest::Approx (17.0));

        const auto back = model::withSlide (beneath, 1, 5.0);
        CHECK (back[1].under == doctest::Approx (0.0));
        CHECK (back[1].in == doctest::Approx (10.0));
        CHECK (back[1].gap == doctest::Approx (2.0));
    }

    CHECK (gesture::freezeEdit ("C1").command == "media.freeze");

    //  Several cues dragged together are one `object.moveMany` (§111); one is still `object.move`.
    CHECK (gesture::moveObjects ({ "C1" }, "L1", 0).command == "object.move");
    CHECK (gesture::moveObjects ({ "C1", "C2" }, "G1", 2).command == "object.moveMany");
    CHECK (gesture::moveObjects ({ "C1", "C2" }, "G1", 2).args[0].getString() == "C1 C2");
    CHECK (gesture::moveObjects ({ "C1", "C2" }, "G1", -1).args[2].getInt32() == std::numeric_limits<std::int32_t>::max());
    CHECK (gesture::unfreezeEdit ("C1").command == "media.unfreeze");
}

TEST_CASE ("client: the render's readout is read for the cue, and a sound waiting for its render is marked so")
{
    Rig rig ("phase4");

    EngineState state;
    state.version = "test";
    state.editRender = "OTHER001\tdone\t100\t\nP4MED001\trendering\t42\t";
    const auto snapshot = rig.parameters.publish (1, state);

    const auto row = model::readEditRender (*snapshot, "P4MED001");
    CHECK (row.state == "rendering");
    CHECK (row.percent == 42);
    CHECK (model::readEditRender (*snapshot, "OTHER001").state == "done");
    CHECK (model::readEditRender (*snapshot, "NOBODY00").state.empty());

    const auto mark = model::readinessMark ("partial", "rendering", "media");
    CHECK (mark.icon == model::Icon::loading);
    CHECK (mark.text == "rendering");
}


//==============================================================================
//  A DESCRIBED DEVICE'S TREE AS MENUS (namespace draft §56, AEP).
TEST_CASE ("client: a described device's tree is one menu per part of the address")
{
    Rig rig;
    tree::loadAllMountsFromBundle (rig.document, rig.mounts, fixtureBundle());
    const auto snapshot = rig.publish (1);
    const auto devices = model::readDevices (*snapshot);

    SUBCASE ("a leaf one level down: one menu, the leaf picked")
    {
        const auto steps = model::pathSteps (*snapshot, devices, "/ext/console/mode");
        REQUIRE (steps.size() == 1u);
        CHECK (steps[0].picked == "/ext/console/mode");

        std::vector<std::string> keys;
        for (const auto& [key, label] : steps[0].choices)
            keys.push_back (key);

        CHECK (keys == std::vector<std::string> { "/ext/console/blackout", "/ext/console/cueNumber",
                                                  "/ext/console/go", "/ext/console/masterLevel", "/ext/console/mode" });
    }

    SUBCASE ("the device just picked: the first menu, nothing picked yet")
    {
        const auto steps = model::pathSteps (*snapshot, devices, "/ext/console");
        REQUIRE (steps.size() == 1u);
        CHECK (steps[0].picked.empty());
        CHECK (steps[0].choices.size() == 5u);
    }

    SUBCASE ("three levels of WFS-DIY's tree, containers marked, numbers counted as numbers")
    {
        const auto steps = model::pathSteps (*snapshot, devices, "/wfs/input/2/positionX");
        REQUIRE (steps.size() == 3u);
        CHECK (steps[0].picked == "/wfs/input");
        CHECK (steps[1].picked == "/wfs/input/2");
        CHECK (steps[2].picked == "/wfs/input/2/positionX");

        CHECK (steps[0].choices.front().second == "config \xe2\x80\xba");
        CHECK (steps[1].choices[0].first == "/wfs/input/1");
        CHECK (steps[1].choices[1].first == "/wfs/input/2");
        CHECK (steps[1].choices[9].first == "/wfs/input/10");
    }

    SUBCASE ("a container picked: the menu after it opens, nothing picked")
    {
        const auto steps = model::pathSteps (*snapshot, devices, "/wfs/input/3");
        REQUIRE (steps.size() == 3u);
        CHECK (steps[2].picked.empty());
        CHECK_FALSE (steps[2].choices.empty());
    }

    SUBCASE ("a device with no description, and an address under none, have no menus")
    {
        rig.apply (2, "window", "mount.create", { osc::Value::string ("/sensor"), osc::Value::string ("") });
        const auto later = rig.publish (3);
        CHECK (model::pathSteps (*later, model::readDevices (*later), "/sensor/x").empty());
        CHECK (model::pathSteps (*later, model::readDevices (*later), "/nowhere/x").empty());
    }
}

TEST_CASE ("client: the Eos preset's cue menus offer [current] for the current list, show a decimal cue typed in the address, and take a cue number typed")
{
    /*  The author, 2026-10-24: "/eos/cue/98.1/fire" - a decimal cue, fired in
        the console's current list. The preset's /eos/cue is OPEN and SKIPs
        (scripts/presets/etc_eos.py): its lists may be left out, which the
        menus offer as [skip], and a cue it does not list is shown as typed. */
    Rig rig;
    const auto file = juce::File (juce::String (WFG_REPO_ROOT) + "/presets/devices/etc-eos-osc.json");
    REQUIRE (file.existsAsFile());

    const auto created = rig.document.createMount ("/eos", "namespaces/etc-eos-osc-v3.json");
    REQUIRE (created.ok);

    tree::MountDeclaration eos;
    eos.id = created.id;
    eos.prefix = "/eos";
    eos.namespaceFile = "namespaces/etc-eos-osc-v3.json";
    eos.port = 3032;
    REQUIRE (rig.mounts.load (eos, file.loadFileAsString().toStdString()).ok);

    const auto snapshot = rig.publish (1);
    const auto devices = model::readDevices (*snapshot);

    const auto labels = [] (const model::PathStep& step)
    {
        std::vector<std::string> out;
        for (const auto& [key, label] : step.choices)
            out.push_back (label);
        return out;
    };

    const auto keyFor = [] (const model::PathStep& step, const std::string& label)
    {
        for (const auto& [key, shown] : step.choices)
            if (shown == label)
                return key;
        return std::string {};
    };

    const std::string opens = " \xe2\x80\xba";

    REQUIRE (snapshot->find ("/eos/cue") != nullptr);
    CHECK (snapshot->find ("/eos/cue")->skipWord() == "current");     // the author's word, 2026-10-25

    SUBCASE ("the lists' menu: the four lists, the fire by number, and [current] last, writing cue 1 of the current list")
    {
        const auto steps = model::pathSteps (*snapshot, devices, "/eos/cue");
        REQUIRE (steps.size() == 2u);
        CHECK (steps[0].picked == "/eos/cue");
        CHECK (steps[1].picked.empty());
        CHECK (labels (steps[1]) == std::vector<std::string> { "1" + opens, "2" + opens, "3" + opens, "4" + opens,
                                                               "fire", "[current]" + opens });
        CHECK (keyFor (steps[1], "[current]" + opens) == "/eos/cue/1/fire");

        //  The lists are picked, not typed: they are not all numbers.
        CHECK_FALSE (steps[1].typable);
    }

    SUBCASE ("a cue's number is typed: what is typed goes after the list, and the rest of the address stays")
    {
        const auto current = model::pathSteps (*snapshot, devices, "/eos/cue/3/fire");
        REQUIRE (current.size() == 4u);
        CHECK (current[2].typable);
        CHECK (current[2].typedBefore == "/eos/cue");
        CHECK (current[2].typedAfter == "/fire");
        CHECK_FALSE (current[3].typable);                       // fire is a word, picked

        const auto named = model::pathSteps (*snapshot, devices, "/eos/cue/2/98.1/fire");
        REQUIRE (named.size() == 4u);
        CHECK (named[2].typable);
        CHECK (named[2].typedBefore == "/eos/cue/2");
        CHECK (named[2].typedAfter == "/fire");

        //  A list picked and no cue yet: a number typed lands down to the fire.
        const auto listOnly = model::pathSteps (*snapshot, devices, "/eos/cue/2");
        REQUIRE (listOnly.size() == 3u);
        CHECK (listOnly[2].typable);
        CHECK (listOnly[2].typedBefore == "/eos/cue/2");
        CHECK (listOnly[2].typedAfter == "/fire");

        //  Submasters are not open: their menu stays a menu.
        const auto sub = model::pathSteps (*snapshot, devices, "/eos/sub/3");
        REQUIRE (sub.size() == 3u);                             // a submaster holds its fire
        CHECK (sub[1].picked == "/eos/sub/3");
        CHECK_FALSE (sub[1].typable);
    }

    SUBCASE ("a cue of the current list: [skip] picked, then the cue, then fire; each cue's key whole")
    {
        const auto steps = model::pathSteps (*snapshot, devices, "/eos/cue/3/fire");
        REQUIRE (steps.size() == 4u);
        CHECK (steps[1].picked == "/eos/cue/1/fire");          // [skip]'s own key
        CHECK (steps[2].picked == "/eos/cue/3/fire");
        CHECK (steps[3].picked == "/eos/cue/3/fire");
        CHECK (keyFor (steps[2], "98" + opens) == "/eos/cue/98/fire");
        CHECK (keyFor (steps[2], "3" + opens) == "/eos/cue/3/fire");
    }

    SUBCASE ("a decimal cue of the current list: [skip], the cue as typed among the rest, fire")
    {
        const auto steps = model::pathSteps (*snapshot, devices, "/eos/cue/98.1/fire");
        REQUIRE (steps.size() == 4u);
        CHECK (steps[1].picked == "/eos/cue/1/fire");
        CHECK (steps[2].picked == "/eos/cue/98.1/fire");
        CHECK (keyFor (steps[2], "98.1" + opens) == "/eos/cue/98.1/fire");
        CHECK (steps[3].picked == "/eos/cue/98.1/fire");
    }

    SUBCASE ("a list named: the list, the cue - a decimal as typed - and fire, no [skip] picked")
    {
        const auto whole = model::pathSteps (*snapshot, devices, "/eos/cue/2/5/fire");
        REQUIRE (whole.size() == 4u);
        CHECK (whole[1].picked == "/eos/cue/2");
        CHECK (whole[2].picked == "/eos/cue/2/5");
        CHECK (whole[3].picked == "/eos/cue/2/5/fire");

        const auto decimal = model::pathSteps (*snapshot, devices, "/eos/cue/2/98.1/fire");
        REQUIRE (decimal.size() == 4u);
        CHECK (decimal[1].picked == "/eos/cue/2");
        CHECK (decimal[2].picked == "/eos/cue/2/98.1");
        CHECK (decimal[3].picked == "/eos/cue/2/98.1/fire");
    }

    SUBCASE ("the fire by number is the lists' own, not a skipped cue")
    {
        const auto steps = model::pathSteps (*snapshot, devices, "/eos/cue/fire");
        REQUIRE (steps.size() == 2u);
        CHECK (steps[1].picked == "/eos/cue/fire");
    }

    SUBCASE ("a part not open is not taken as typed: the menus stop at it, as before")
    {
        const auto steps = model::pathSteps (*snapshot, devices, "/eos/sub/98.1");
        REQUIRE (steps.size() == 2u);
        CHECK (steps[1].picked.empty());
    }

    SUBCASE ("the nested menu of a further message has [current] too, its cues fired in the current list")
    {
        const auto items = model::treeMenu (*snapshot, devices, "/eos/cue/1/1/fire");
        const auto cue = std::find_if (items.begin(), items.end(), [] (const model::TreeMenuItem& item) { return item.label == "cue"; });
        REQUIRE (cue != items.end());
        REQUIRE_FALSE (cue->children.empty());
        CHECK (cue->children.back().label == "[current]");

        const auto& skipped = cue->children.back().children;
        REQUIRE (skipped.size() >= 3u);
        CHECK (skipped[2].label == "3");
        REQUIRE (skipped[2].children.size() == 1u);
        CHECK (skipped[2].children[0].address == "/eos/cue/3/fire");
    }

    //  And what the menus show is what the engine sends.
    CHECK (rig.mounts.write ("/eos/cue/98.1/fire", osc::Value::float32 (1.0f)).ok);
}

TEST_CASE ("client: a described device with several roots walks from the root the address is under")
{
    /*  Namespace draft §57, AFK: the devices bundle's S21 is described by a
        file rooted at "/" whose entries are its three roots. The menus walk
        from whichever root the address is under, and the device just picked
        by one of its roots opens that root's first menu. */
    Rig rig ("devices");
    tree::loadAllMountsFromBundle (rig.document, rig.mounts, fixtureBundle ("devices"));
    const auto snapshot = rig.publish (1);
    const auto devices = model::readDevices (*snapshot);

    const auto strip = model::pathSteps (*snapshot, devices, "/channel/12/mute");
    REQUIRE (strip.size() == 2u);
    CHECK (strip[0].picked == "/channel/12");
    CHECK (strip[1].picked == "/channel/12/mute");
    CHECK (strip[0].choices.front().first == "/channel/1");

    //  A node that is both a value and a container (fire, with next and previous under it)
    //  opens the menu after it, nothing picked - as any container does.
    const auto snapshotFire = model::pathSteps (*snapshot, devices, "/digico/snapshots/fire");
    REQUIRE (snapshotFire.size() == 3u);
    CHECK (snapshotFire[0].picked == "/digico/snapshots");
    CHECK (snapshotFire[1].picked == "/digico/snapshots/fire");
    CHECK (snapshotFire[2].picked.empty());
    CHECK (snapshotFire[2].choices.size() == 2u);

    const auto top = model::pathSteps (*snapshot, devices, "/console");
    REQUIRE (top.size() == 1u);
    CHECK (top[0].picked.empty());
    CHECK_FALSE (top[0].choices.empty());

    CHECK (model::deviceOf ("/console/ping", devices) == model::deviceOf ("/channel/1/fader", devices));
}

TEST_CASE ("client: the installed presets are read from the tree, and a device says its kind and a newer preset")
{
    /*  Namespace draft §57, AFN, AFO: serve publishes the presets beside the
        binary under /godot/preset/<slug>; the Network tab's chooser reads them
        from the snapshot, and a device made from one says so in its Kind cell,
        with the newer version when one is installed. */
    Rig rig;
    tree::PresetTable table;
    table.scan (std::string (WFG_REPO_ROOT) + "/presets/devices");
    REQUIRE (table.find ("adm-osc") != nullptr);
    rig.parameters.setPresets (&table);

    const auto fromPreset = rig.document.createMount ("/adm", "namespaces/adm-osc-v0.json").id;
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + fromPreset + "/preset", "adm-osc@0").ok);
    const auto byHand = rig.document.createMount ("/desk", {}).id;
    const auto described = rig.document.createMount ("/proc", "namespaces/proc.json").id;

    const auto snapshot = rig.publish (1);
    const auto presets = model::readPresets (*snapshot);
    REQUIRE (presets.size() == table.all().size());

    const auto adm = std::find_if (presets.begin(), presets.end(),
                                   [] (const model::PresetRow& row) { return row.slug == "adm-osc"; });
    REQUIRE (adm != presets.end());
    CHECK (adm->vendor == "ADM-OSC");
    CHECK (adm->version == 1);
    CHECK (adm->transport == "udp");
    CHECK (adm->wire == "osc");
    CHECK (adm->roots == "/adm");
    CHECK (adm->nodeCount == table.find ("adm-osc")->nodeCount);
    CHECK (adm->usable());
    CHECK (adm->label() == "ADM-OSC " + adm->model);

    //  Sorted by vendor, then model, for the chooser's headings.
    for (std::size_t at = 1; at < presets.size(); ++at)
        CHECK (std::make_pair (presets[at - 1].vendor, presets[at - 1].model)
                 <= std::make_pair (presets[at].vendor, presets[at].model));

    const auto devices = model::readDevices (*snapshot);
    const auto rowOf = [&devices] (const std::string& id)
    {
        return *std::find_if (devices.begin(), devices.end(), [&id] (const model::DeviceRow& row) { return row.id == id; });
    };

    CHECK (rowOf (fromPreset).preset == "adm-osc@0");
    CHECK (rowOf (fromPreset).presetUpdate == "adm-osc@1");
    CHECK (model::kindWordOf (rowOf (fromPreset), presets) == adm->label());
    CHECK (rowOf (byHand).preset.empty());
    CHECK (rowOf (byHand).presetUpdate.empty());
    CHECK (model::kindWordOf (rowOf (byHand), presets) == "OSC");
    CHECK (model::kindWordOf (rowOf (described), presets) == "described");

    //  A preset not installed any more is said by its slug.
    auto orphan = rowOf (fromPreset);
    orphan.preset = "gone-osc@3";
    CHECK (model::kindWordOf (orphan, presets) == "gone-osc");

    CHECK (gesture::createDeviceFromPreset ("adm-osc").command == "mount.createFromPreset");
    CHECK (gesture::createDeviceFromPreset ("adm-osc").args[0].getString() == "adm-osc");
    CHECK (gesture::refreshPreset (fromPreset).command == "mount.refreshPreset");

    //  Every shipped preset says so (namespace draft §76, ART).
    for (const auto& row : presets)
        CHECK (row.origin == "shipped");
}

TEST_CASE ("client: the servers found on the network are read a line each, and one already a device is known by its address")
{
    /*  Namespace draft §76, ARW: `network/found` is a sentence a line; FOUND
        lists it, and marks a server a device was already made from. */
    const auto rows = model::readFound ("WFS-DIY\t10.0.0.7\t5005\nChataigne\t10.0.0.9\t42000\nbroken line\nno port\t10.0.0.1\t0\n");
    REQUIRE (rows.size() == 2u);
    CHECK (rows[0].name == "WFS-DIY");
    CHECK (rows[0].host == "10.0.0.7");
    CHECK (rows[0].queryPort == 5005);
    CHECK (rows[1].name == "Chataigne");
    CHECK (model::readFound ("").empty());

    Rig rig;
    const auto made = rig.document.createMount ("/wfs", "namespaces/wfs.json").id;
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + made + "/host", "10.0.0.7").ok);
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + made + "/queryPort", "5005").ok);

    EngineState state;
    state.version = "test";
    state.tick = 1;
    state.sampleRate = 48000;
    state.blockSize = 256;
    state.clock = "dummy";
    state.audioStatus = "running";
    state.documentRevision = rig.document.showRevision();
    state.found = "WFS-DIY\t10.0.0.7\t5005\nChataigne\t10.0.0.9\t42000";
    state.discovery = "browsing";
    const auto snapshot = rig.parameters.publish (1, state);

    const auto discovery = model::readDiscovery (*snapshot);
    CHECK (discovery.mode == "browsing");
    CHECK (discovery.problem.empty());
    REQUIRE (discovery.found.size() == 2u);

    const auto devices = model::readDevices (*snapshot);
    const auto mine = std::find_if (devices.begin(), devices.end(), [&made] (const model::DeviceRow& row) { return row.id == made; });
    REQUIRE (mine != devices.end());
    CHECK (mine->queryPort == 5005);
    CHECK (model::deviceAt (discovery.found[0], devices) == made);
    CHECK (model::deviceAt (discovery.found[1], devices).empty());

    const auto event = gesture::createDeviceAt ("10.0.0.7", 5005, "WFS-DIY");
    CHECK (event.command == "mount.describeAt");
    REQUIRE (event.args.size() == 3u);
    CHECK (event.args[1].getInt32() == 5005);
    CHECK (gesture::browseNetwork().command == "network.browse");
}

TEST_CASE ("client: a device with a description can be saved as a preset, under the name of the preset it came from or its own")
{
    /*  Namespace draft §76, ARY, ASC: the Kind cell's menu offers saving to a
        device with a description, reached in a way a preset names; the name
        it offers is the engine's rule; a device from a preset of yours says
        so; and the folder's rows are read. */
    Rig rig;
    tree::PresetTable table;
    table.scan (std::string (WFG_REPO_ROOT) + "/presets/devices");

    auto mine = *table.find ("adm-osc");
    mine.origin = "yours";
    std::vector<tree::Preset> yours;
    yours.push_back (std::move (mine));
    table.adoptYours (std::move (yours), "/somewhere/yours");
    rig.parameters.setPresets (&table);

    const auto described = rig.document.createMount ("/wfs", "namespaces/wfs.json").id;
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + described + "/name", "WFS-DIY").ok);
    const auto opaque = rig.document.createMount ("/desk", {}).id;
    const auto fromPreset = rig.document.createMount ("/adm", "namespaces/adm-osc-v1.json").id;
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + fromPreset + "/preset", "adm-osc@1").ok);
    const auto onSerial = rig.document.createMount ("/lamp", "namespaces/lamp.json").id;
    REQUIRE (rig.document.setAttribute ("/godot/mount/" + onSerial + "/transport", "serial").ok);

    const auto snapshot = rig.publish (1);
    const auto devices = model::readDevices (*snapshot);
    const auto presets = model::readPresets (*snapshot);
    const auto rowOf = [&devices] (const std::string& id)
    {
        return *std::find_if (devices.begin(), devices.end(), [&id] (const model::DeviceRow& row) { return row.id == id; });
    };

    CHECK (model::canBeSavedAsPreset (rowOf (described)));
    CHECK (model::presetNameFor (rowOf (described)) == "wfs-diy");
    CHECK_FALSE (model::canBeSavedAsPreset (rowOf (opaque)));
    CHECK (model::presetNameFor (rowOf (opaque)) == "desk");
    CHECK (model::canBeSavedAsPreset (rowOf (fromPreset)));
    CHECK (model::presetNameFor (rowOf (fromPreset)) == "adm-osc");
    CHECK_FALSE (model::canBeSavedAsPreset (rowOf (onSerial)));

    //  A device from a preset of yours says so, in the word.
    const auto adm = std::find_if (presets.begin(), presets.end(), [] (const model::PresetRow& row) { return row.slug == "adm-osc"; });
    REQUIRE (adm != presets.end());
    CHECK (model::kindWordOf (rowOf (fromPreset), presets) == "Yours: " + adm->label());

    //  The folder's rows, as serve publishes them.
    EngineState state;
    state.version = "test";
    state.tick = 2;
    state.sampleRate = 48000;
    state.blockSize = 256;
    state.clock = "dummy";
    state.audioStatus = "running";
    state.documentRevision = rig.document.showRevision();
    state.presetsFolder = "/somewhere/yours";
    state.presetsSaved = "wfs-diy@1";
    const auto later = rig.parameters.publish (2, state);
    const auto bank = model::readPresetBank (*later);
    CHECK (bank.folder == "/somewhere/yours");
    CHECK (bank.saved == "wfs-diy@1");
    CHECK (bank.problem.empty());

    CHECK (gesture::savePreset (described, "wfs-diy").command == "preset.save");
    CHECK (gesture::savePreset (described, "wfs-diy").args.size() == 2u);
    CHECK (gesture::rescanPresets().command == "preset.rescan");
}

TEST_CASE ("client: your presets are read with their origin, come first, and a model that begins with its vendor is said once")
{
    /*  Namespace draft §76, ART: a preset of yours is published with
        origin `yours`, and the chooser lists yours before the shipped ones. */
    Rig rig;
    tree::PresetTable table;
    table.scan (std::string (WFG_REPO_ROOT) + "/presets/devices");
    REQUIRE (table.find ("adm-osc") != nullptr);

    auto mine = *table.find ("adm-osc");
    mine.origin = "yours";
    mine.vendor = "WFS-DIY";
    mine.model = "WFS-DIY (OSCQuery)";
    std::vector<tree::Preset> yours;
    yours.push_back (std::move (mine));
    table.adoptYours (std::move (yours), "/somewhere/yours");
    rig.parameters.setPresets (&table);

    const auto snapshot = rig.publish (1);
    const auto presets = model::readPresets (*snapshot);
    REQUIRE (presets.size() == table.all().size());
    REQUIRE_FALSE (presets.empty());

    CHECK (presets.front().slug == "adm-osc");
    CHECK (presets.front().yours());
    CHECK (presets.front().label() == "WFS-DIY (OSCQuery)");

    for (std::size_t at = 1; at < presets.size(); ++at)
        CHECK_FALSE (presets[at].yours());

    const auto holophonix = std::find_if (presets.begin(), presets.end(),
                                          [] (const model::PresetRow& row) { return row.slug == "holophonix-osc"; });
    REQUIRE (holophonix != presets.end());
    CHECK (holophonix->label() == holophonix->model);
}

TEST_CASE ("client: a node's role is published and named under the path, and a node without one says nothing")
{
    /*  Namespace draft §57, AFM: the minimal fixture's console claims the
        role `go` on its GO. The OSCQuery reply carries it, and the inspector
        of a cue aimed there names it under the path lines, read only. */
    Rig rig;
    tree::loadAllMountsFromBundle (rig.document, rig.mounts, fixtureBundle());
    const auto snapshot = rig.publish (1);

    const auto described = json::parse (tree::OscQueryJson::describe (*snapshot, "/ext/console/go"));
    REQUIRE (described.ok());
    const auto* godot = described.value->find ("GODOT");
    REQUIRE (godot != nullptr);
    REQUIRE (godot->find ("ROLE") != nullptr);
    CHECK (godot->find ("ROLE")->asString() == "go");
    CHECK (snapshot->find ("/ext/console/go")->role() == "go");
    CHECK (snapshot->find ("/ext/console/mode")->role().empty());

    const std::string cue = "R7T3G2QN";
    rig.apply (2, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0), osc::Value::string ("osc"),
                 osc::Value::string ("Go"), osc::Value::string (cue) });
    rig.apply (3, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/address"),
                                          osc::Value::string ("/ext/console/go") });

    const auto inspection = model::inspect (*rig.publish (4), cue);
    std::vector<std::string> names;
    const model::Field* role = nullptr;

    for (const auto& block : inspection.blocks)
        for (const auto& field : block.fields)
        {
            names.push_back (field.name);
            if (field.name == "role") role = &field;
        }

    REQUIRE (role != nullptr);
    CHECK (role->value == "go");
    CHECK_FALSE (role->writable);
    const auto at = [&names] (const std::string& name) { return std::find (names.begin(), names.end(), name) - names.begin(); };
    CHECK (at ("path1") < at ("role"));
    CHECK (at ("role") < at ("address"));

    //  Aimed at a node that claims none, there is no such line.
    rig.apply (5, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/address"),
                                          osc::Value::string ("/ext/console/mode") });
    const auto again = model::inspect (*rig.publish (6), cue);
    for (const auto& block : again.blocks)
        for (const auto& field : block.fields)
            CHECK (field.name != "role");
}

TEST_CASE ("client: a value the node enumerates is offered as atoms")
{
    Rig rig;
    tree::loadAllMountsFromBundle (rig.document, rig.mounts, fixtureBundle());
    const auto snapshot = rig.publish (1);

    CHECK (model::valueOptions (*snapshot, "/ext/console/mode")
             == std::vector<std::string> { "s:\"blind\"", "s:\"run\"", "s:\"program\"" });
    CHECK (model::valueOptions (*snapshot, "/ext/console/masterLevel").empty());
    CHECK (model::valueOptions (*snapshot, "/ext/console/nothing").empty());

    CHECK (model::naturalLess ("2", "10"));
    CHECK_FALSE (model::naturalLess ("10", "2"));
    CHECK (model::naturalLess ("9", "snapshot"));
    CHECK (model::naturalLess ("input2", "input10"));
}

TEST_CASE ("client: a network cue on a described device shows its path, and its value as a menu")
{
    Rig rig;
    tree::loadAllMountsFromBundle (rig.document, rig.mounts, fixtureBundle());

    const std::string cue = "N4T9B2QF";
    rig.apply (1, "window", "cue.create",
               { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0), osc::Value::string ("osc"),
                 osc::Value::string ("Mode"), osc::Value::string (cue) });
    rig.apply (2, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/address"),
                                          osc::Value::string ("/ext/console/mode") });
    rig.apply (3, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/value"),
                                          osc::Value::string ("s:\"run\"") });

    const auto inspection = model::inspect (*rig.publish (4), cue);

    std::vector<std::string> names;
    const model::Field* path = nullptr;
    const model::Field* value = nullptr;

    for (const auto& block : inspection.blocks)
        for (const auto& field : block.fields)
        {
            names.push_back (field.name);
            if (field.name == "path1") path = &field;
            if (field.name == "value") value = &field;
        }

    REQUIRE (path != nullptr);
    REQUIRE (value != nullptr);

    //  It writes the address row, as the target does; its value is the part picked.
    CHECK (path->control == model::Control::pathRef);
    CHECK (path->label == "path 1");
    CHECK (path->address == "/godot/cue/" + cue + "/address");
    CHECK (path->value == "/ext/console/mode");

    //  The node enumerates, and the value is one of them: a menu.
    CHECK (value->control == model::Control::choice);
    CHECK (value->options == std::vector<std::string> { "s:\"blind\"", "s:\"run\"", "s:\"program\"" });

    //  Under the target, above the address.
    const auto at = [&names] (const std::string& name)
    { return std::find (names.begin(), names.end(), name) - names.begin(); };
    CHECK (at ("device") < at ("path1"));
    CHECK (at ("path1") < at ("address"));

    //  A value the device does not list is left as typed.
    rig.apply (5, "window", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/value"),
                                          osc::Value::string ("s:\"rehearsal\"") });

    for (const auto& block : model::inspect (*rig.publish (6), cue).blocks)
        for (const auto& field : block.fields)
            if (field.name == "value")
                CHECK (field.control != model::Control::choice);
}

TEST_CASE ("client: a described device's tree as one nested menu, for a further message's address")
{
    Rig rig;
    tree::loadAllMountsFromBundle (rig.document, rig.mounts, fixtureBundle());
    const auto snapshot = rig.publish (1);
    const auto devices = model::readDevices (*snapshot);

    const auto items = model::treeMenu (*snapshot, devices, "/ext/console/mode");
    REQUIRE (items.size() == 5u);
    CHECK (items.back().label == "mode");
    CHECK (items.back().address == "/ext/console/mode");
    CHECK (items.back().children.empty());

    const auto wfs = model::treeMenu (*snapshot, devices, "/wfs/input/2/positionX");
    REQUIRE_FALSE (wfs.empty());
    CHECK (wfs.front().label == "config");
    CHECK (wfs.front().address.empty());
    CHECK_FALSE (wfs.front().children.empty());

    CHECK (model::treeMenu (*snapshot, devices, "/nowhere/x").empty());
}

//==============================================================================
/*  DP.6: A DEVICE OVER A CONNECTION, as a client reads it (namespace draft
    §57, AFJ): the one gesture that puts it there, its framing, and what its
    link is doing - the runtime half's, as LISTEN is, since the link moves on
    its own thread with no command. */
TEST_CASE ("client: a device over a connection reads its link's word from the table, off for any other way, and the one gesture puts it there")
{
    CHECK (model::deviceOnTcp ("EOS00001")
             == std::vector<std::pair<std::string, std::string>> { { "/godot/mount/EOS00001/transport", "tcp" } });

    Rig rig;
    rig.apply (5, "window", "mount.create", { osc::Value::string ("/eos"), osc::Value::string ("") });
    std::string deviceId;
    for (const auto& device : model::readDevices (*rig.publish (6)))
        if (device.prefix == "/eos")
            deviceId = device.id;
    REQUIRE (! deviceId.empty());
    const auto base = "/godot/mount/" + deviceId + "/";

    for (const auto& [address, value] : model::deviceOnTcp (deviceId))
        rig.apply (7, "window", "node.set", { osc::Value::string (address), osc::Value::string (value) });
    rig.apply (8, "window", "node.set", { osc::Value::string (base + "port"), osc::Value::string ("3032") });

    const auto rowOf = [&rig, &deviceId] (std::int64_t tick)
    {
        for (const auto& device : model::readDevices (*rig.publish (tick)))
            if (device.id == deviceId)
                return device;
        return model::DeviceRow {};
    };

    //  No table - a replay, a tree dump - and the link is off.
    auto row = rowOf (9);
    CHECK (row.transport == "tcp");
    CHECK (row.framing == "length");
    CHECK (row.link == "off");
    CHECK (row.linkProblem.empty());

    //  A table whose opener finds nobody: retrying, and the sentence why.
    wfg::serial::SerialTable links ([] (const std::string& path, int, std::string& problem) -> std::unique_ptr<wfg::serial::Link>
    {
        problem = path + ": nothing answered";
        return nullptr;
    });
    wfg::serial::Wanted wish;
    wish.id = deviceId;
    wish.path = "127.0.0.1:3032";
    wish.framing = "length";
    links.reconcile ({ wish });
    rig.parameters.setLinks (&links);

    std::int64_t tick = 10;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (3);
    while (rowOf (tick).link != "retrying" && std::chrono::steady_clock::now() < until)
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
        ++tick;
    }
    row = rowOf (++tick);
    CHECK (row.link == "retrying");
    CHECK (row.linkProblem == "127.0.0.1:3032: nothing answered");

    //  Back on datagrams: off, whatever the table holds.
    for (const auto& [address, value] : model::deviceOnNetwork (deviceId))
        rig.apply (++tick, "window", "node.set", { osc::Value::string (address), osc::Value::string (value) });
    row = rowOf (++tick);
    CHECK (row.transport == "udp");
    CHECK (row.link == "off");
    CHECK (row.linkProblem.empty());
    rig.parameters.setLinks (nullptr);
}

TEST_CASE ("client: a device put on a MIDI port, as the writes of one step, and read back with its port and channel")
{
    //  DP.9: the port, the midi wire - the only one a port carries - and the transport.
    CHECK (model::deviceOnMidiPort ("DESK0001", "P0RT0001")
             == std::vector<std::pair<std::string, std::string>> { { "/godot/mount/DESK0001/midiPort", "P0RT0001" },
                                                                   { "/godot/mount/DESK0001/wire", "midi" },
                                                                   { "/godot/mount/DESK0001/transport", "midi" } });

    Rig rig;
    rig.apply (5, "window", "port.create", { osc::Value::string ("Desk") });
    const auto ports = model::readPorts (*rig.publish (6));
    REQUIRE (ports.size() == 1u);
    rig.apply (7, "window", "mount.create", { osc::Value::string ("/scene"), osc::Value::string ("") });
    std::string deviceId;
    for (const auto& device : model::readDevices (*rig.publish (8)))
        if (device.prefix == "/scene")
            deviceId = device.id;
    REQUIRE (! deviceId.empty());

    for (const auto& [address, value] : model::deviceOnMidiPort (deviceId, ports[0].id))
        rig.apply (9, "window", "node.set", { osc::Value::string (address), osc::Value::string (value) });
    rig.apply (10, "window", "node.set", { osc::Value::string ("/godot/mount/" + deviceId + "/midiChannel"), osc::Value::string ("12") });

    for (const auto& device : model::readDevices (*rig.publish (11)))
        if (device.id == deviceId)
        {
            CHECK (device.transport == "midi");
            CHECK (device.midiPort == ports[0].id);
            CHECK (device.midiChannel == 12);
            CHECK (device.link == "off");
        }
}

//==============================================================================
/*  TC.8 (namespace draft §59): THE WINDOW'S TIMECODE. The words were the
    implementer's and the author accepted them as offered (2026-10-12); they
    are asserted here as they read, so a later change to one is a failing case
    that says which. */
TEST_CASE ("client: + midi offers an MTC line and + audio an LTC line, each made and read back with its format")
{
    //  + midi: a part of its own, Timecode, its one line MTC, born mtc.
    const auto& midi = model::midiChoices();
    const auto mtc = std::find_if (midi.begin(), midi.end(),
                                   [] (const model::Choice& choice) { return choice.kind == "timecode"; });
    REQUIRE (mtc != midi.end());
    CHECK (mtc->label == "MTC");
    CHECK (mtc->explanation == "MIDI Time Code, on the port Show settings > Timecode names");
    CHECK (mtc->section == "Timecode");
    CHECK (mtc->settings == model::Settings { { "format", "mtc" } });
    CHECK_FALSE (mtc->aimed);
    CHECK (mtc->cueTemplate.empty());

    const auto midiLines = model::midiMenu ("at the end of the list");
    CHECK (std::any_of (midiLines.begin(), midiLines.end(), [] (const model::MenuLine& line)
                        { return line.kind == model::MenuLine::Kind::header && line.text == "Timecode"; }));

    Rig rig;
    const auto listId = model::readTransport (*rig.publish (0)).listId;
    REQUIRE_FALSE (listId.empty());
    auto tick = std::int64_t { 1 };

    //  + audio: after the files and the templates, LTC timecode, born ltc - and no file chosen for it.
    const auto audio = model::mediaChoices (*rig.publish (tick));
    REQUIRE_FALSE (audio.empty());
    const auto ltc = audio.back();
    CHECK (ltc.label == "LTC timecode");
    CHECK (ltc.explanation == "SMPTE linear timecode, on the output Show settings > Timecode names");
    CHECK (ltc.kind == "timecode");
    CHECK (ltc.section == "Timecode");
    CHECK (ltc.settings == model::Settings { { "format", "ltc" } });
    CHECK (ltc.cueTemplate.empty());

    //  Each made as its list makes it, and read back: the kind, the format, the kind column's word.
    for (const auto& line : { *mtc, ltc })
    {
        CAPTURE (line.label);
        const auto event = gesture::createCue (listId, 0, line.kind, "", line.settings);
        REQUIRE (rig.apply (tick++, event.origin, event.command, event.args).applied == 1);

        const auto snapshot = rig.publish (tick);
        const auto made = model::createdAt (model::text (*snapshot, "/godot/list/" + listId + "/order"), 0);
        REQUIRE (model::text (*snapshot, "/godot/cue/" + made + "/kind") == "timecode");

        const auto format = line.settings.front().second;
        CHECK (model::text (*snapshot, "/godot/cue/" + made + "/format") == format);

        //  What the window looks for after its create: the kind, and no name of its own yet.
        CHECK (model::madeByCreate ({ listId, 0, "timecode", 0, 0 }, "timecode",
                                    model::text (*snapshot, "/godot/cue/" + made + "/name")));

        model::ShowModel show;
        show.refresh (*snapshot, listId);
        const auto at = show.indexOf (made);
        REQUIRE (at >= 0);
        const auto& row = show.rows()[static_cast<std::size_t> (at)];
        CHECK (row.kind == "timecode");
        CHECK (row.format == format);
        CHECK (model::formatWord (row.format) == (format == "mtc" ? "MTC" : "LTC"));
        CHECK (model::formatWord (row.format).size() <= 8);
    }

    //  A format nobody has read yet keeps the kind's own word rather than a blank cell.
    CHECK (model::formatWord ("") == "timecode");
}

TEST_CASE ("client: the show's timecode is read off <Sync>, its rates and menus worded, its counts in a quiet line")
{
    Rig rig;
    auto tick = std::int64_t { 1 };

    //  A show nobody has set: 25, no port, no output, -18 dBFS, nothing late.
    auto sync = model::readSync (*rig.publish (tick));
    CHECK (sync.frameRate == "25");
    CHECK (sync.mtcOut.empty());
    CHECK (sync.ltcOut.empty());
    CHECK (osc::parseDouble (sync.ltcLevel).value_or (0.0) == doctest::Approx (-18.0));
    CHECK (sync.mtcLate == 0);
    CHECK (sync.ltcLate == 0);
    CHECK (model::lateLine (sync) == "MTC late: 0 (worst 0 ms) \xc2\xb7 LTC late: 0");

    /*  THE RATES, WORDED, in the row's own order - checked against the row's
        own range, so a rate the engine grows is a failing case here and not a
        menu that cannot reach it. */
    const auto rates = rig.publish (tick);
    const auto* rateNode = rates->find ("/godot/sync/frameRate");
    REQUIRE (rateNode != nullptr);

    std::vector<std::string> stored, said;

    for (const auto& [value, word] : model::rateChoices())
    {
        stored.push_back (value);
        said.push_back (word);
        CHECK (model::rateStored (model::rateWord (value)) == value);
    }

    CHECK (stored == rateNode->enumValues());
    CHECK (said == std::vector<std::string> { "23.976", "24", "25", "29.97 drop-frame", "29.97", "30" });
    CHECK (model::rateStored ("nonsense").empty());

    //  A port, and an output of one channel beside the fixture's two stereo ones.
    const auto port = rig.document.createPort ("Desk");
    REQUIRE (port.ok);
    const auto mono = rig.document.createBus ("direct", 1);
    REQUIRE (mono.ok);
    REQUIRE (rig.document.setAttribute ("/godot/bus/" + mono.id + "/name", "Code").ok);
    rig.parameters.markStale();

    const auto snapshot = rig.publish (++tick);

    //  MTC: None, then every port by its name.
    const auto ports = model::mtcPortChoices (model::readPorts (*snapshot));
    REQUIRE (ports.size() == 2u);
    CHECK (ports[0] == model::SyncChoice { "", "None", true });
    CHECK (ports[1] == model::SyncChoice { port.id, "Desk", true });

    //  LTC: None, then every output - the stereo ones there, disabled, saying why.
    const auto outputs = model::ltcOutputChoices (model::readOutputs (*snapshot));
    REQUIRE (outputs.size() == 4u);
    CHECK (outputs[0] == model::SyncChoice { "", "None", true });
    CHECK (outputs[1] == model::SyncChoice { "J3MT5XYA", "Main L/R (2 channels: LTC needs one)", false });
    CHECK (outputs[2] == model::SyncChoice { "K4NV6ZB1", "Foldback (2 channels: LTC needs one)", false });
    CHECK (outputs[3] == model::SyncChoice { mono.id, "Code", true });

    //  What the tab sends, read back.
    for (const auto& [row, value] : { std::pair<std::string, std::string> { "frameRate", "29.97df" },
                                      std::pair<std::string, std::string> { "mtcOut", port.id },
                                      std::pair<std::string, std::string> { "ltcOut", mono.id },
                                      std::pair<std::string, std::string> { "ltcLevel", "-20.5" } })
    {
        const auto event = gesture::setNode ("/godot/sync/" + row, value);
        CHECK_MESSAGE (rig.apply (++tick, event.origin, event.command, event.args).applied == 1, row);
    }

    sync = model::readSync (*rig.publish (++tick));
    CHECK (sync.frameRate == "29.97df");
    CHECK (model::rateWord (sync.frameRate) == "29.97 drop-frame");
    CHECK (sync.mtcOut == port.id);
    CHECK (sync.ltcOut == mono.id);
    CHECK (osc::parseDouble (sync.ltcLevel).value_or (0.0) == doctest::Approx (-20.5));

    //  The machine's counts, as serve copies them in each tick, in no locale's spelling.
    EngineState state;
    state.tick = ++tick;
    state.mtcLate = 3;
    state.mtcWorstMs = 4.256;
    state.ltcLate = 1;
    rig.parameters.markStale();

    sync = model::readSync (*rig.parameters.publish (tick, state));
    CHECK (sync.mtcLate == 3);
    CHECK (sync.mtcWorstMs == doctest::Approx (4.26));
    CHECK (sync.ltcLate == 1);
    CHECK (model::lateLine (sync) == "MTC late: 3 (worst 4.26 ms) \xc2\xb7 LTC late: 1");

    //  A start as a reader shows it: a semicolon before the frames at 29.97 drop-frame only.
    CHECK (model::shownLabel ("01:00:00:00", "29.97df") == "01:00:00;00");
    CHECK (model::shownLabel ("01:00:00:00", "25") == "01:00:00:00");
    CHECK (model::shownLabel ("01:00", "29.97df") == "01:00");
}

TEST_CASE ("client: a timecode cue is inspected as format, starts at and runs for, a length of nought until stopped")
{
    Rig rig;
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("timecode"), osc::Value::string ("Song code"),
                                            osc::Value::string ("TCDE0001"),
                                            osc::Value::string ("format"), osc::Value::string ("ltc") });

    const auto panel = model::inspect (*rig.publish (2), "TCDE0001");
    REQUIRE_FALSE (panel.empty());
    CHECK (panel.kind == "timecode");

    const auto fieldsOf = [] (const model::Inspection& inspection)
    {
        std::vector<model::Field> fields;

        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
                if (field.name == "format" || field.name == "from" || field.name == "length")
                    fields.push_back (field);

        return fields;
    };

    //  In the order somebody asks, first in what it does: which code, where it starts, how long it runs.
    const auto does = std::find_if (panel.blocks.begin(), panel.blocks.end(),
                                    [] (const model::Block& block) { return block.heading == "what it does"; });
    REQUIRE (does != panel.blocks.end());
    REQUIRE (does->fields.size() >= 3u);
    CHECK (does->fields[0].name == "format");
    CHECK (does->fields[1].name == "from");
    CHECK (does->fields[2].name == "length");

    auto fields = fieldsOf (panel);
    REQUIRE (fields.size() == 3u);
    CHECK (fields[0].name == "format");
    CHECK (fields[1].name == "from");
    CHECK (fields[2].name == "length");

    CHECK (fields[0].label == "format");
    CHECK (fields[1].label == "starts at");
    CHECK (fields[2].label == "runs for");

    //  The format a menu of the two codes, each saying what carries it.
    CHECK (fields[0].control == model::Control::choice);
    CHECK (fields[0].value == "ltc");
    CHECK (fields[0].choices == std::vector<std::pair<std::string, std::string>> { { "mtc", "MTC (MIDI)" },
                                                                                   { "ltc", "LTC (audio)" } });

    //  The start as stored, at the show's 25.
    CHECK (fields[1].value == "01:00:00:00");

    //  Nought runs until stopped, and says so in the box rather than as a nought.
    CHECK (fields[2].value.empty());
    CHECK (fields[2].placeholder == "until stopped");

    //  A length is a number; at 29.97 drop-frame the start shows its semicolon, as a reader does.
    rig.apply (3, "window", "node.set", { osc::Value::string ("/godot/cue/TCDE0001/length"), osc::Value::string ("90") });
    rig.apply (4, "window", "node.set", { osc::Value::string ("/godot/sync/frameRate"), osc::Value::string ("29.97df") });

    fields = fieldsOf (model::inspect (*rig.publish (5), "TCDE0001"));
    REQUIRE (fields.size() == 3u);
    CHECK (fields[2].value == "90");
    CHECK (fields[2].placeholder.empty());
    CHECK (fields[1].value == "01:00:00;00");

    //  Over two cues the rows are shared, and a length they disagree on is mixed rather than "until stopped".
    rig.apply (6, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (1),
                                            osc::Value::string ("timecode"), osc::Value::string ("Other code"),
                                            osc::Value::string ("TCDE0002") });
    fields = fieldsOf (model::inspectMany (*rig.publish (7), { "TCDE0001", "TCDE0002" }, "TCDE0001"));
    REQUIRE (fields.size() == 3u);
    CHECK (fields[0].mixed);
    CHECK (fields[2].mixed);
    CHECK (fields[2].value.empty());
}

TEST_CASE ("client: a timecode run reads its code's label, and its cue's length as the bar's")
{
    Rig rig;
    const auto listId = rig.document.createList ("Codes").id;
    const auto code = rig.document.createCue (listId, 0, "timecode", "Show code").id;
    REQUIRE_FALSE (code.empty());

    rig.runs.create ("RUNTC001", code, "timecode");
    auto* run = rig.runs.find ("RUNTC001");
    REQUIRE (run != nullptr);
    run->state = cue::runState::playing;
    run->position = 12.16;
    run->timecode = "01:00:12:04";

    const auto rowOf = [&rig] (std::int64_t tick)
    {
        model::RunRow found;

        for (const auto& row : model::readRuns (*rig.publish (tick)))
            if (row.id == "RUNTC001")
                found = row;

        return found;
    };

    //  Until stopped: the label where a sound's seconds would be, and no stretch to draw a bar over.
    auto row = rowOf (1);
    REQUIRE (row.id == "RUNTC001");
    CHECK (row.kind == "timecode");
    CHECK (row.timecode == "01:00:12:04");
    CHECK (row.clockWords() == "01:00:12:04");
    CHECK (row.seconds == doctest::Approx (12.16));
    CHECK (row.length == doctest::Approx (0.0));
    CHECK_FALSE (model::stripSpan (row, row.length).known());

    //  Where its code starts and at what rate, for the label a scrub would land on.
    CHECK (row.codeFrom == "01:00:00:00");
    CHECK (row.codeRate == "25");
    CHECK (model::labelAt (row.codeFrom, row.codeRate, row.seconds) == "01:00:12:04");

    //  With a length: the bar is the code's own seconds, from its start to its end.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + code + "/length", "30").ok);
    rig.parameters.markStale();

    row = rowOf (2);
    CHECK (row.length == doctest::Approx (30.0));
    const auto span = model::stripSpan (row, row.length);
    REQUIRE (span.known());
    CHECK (span.from == doctest::Approx (0.0));
    CHECK (span.to == doctest::Approx (30.0));

    //  Before it is let go there is no clock, as for a sound; a sound's clock is its seconds.
    run->state = cue::runState::waiting;
    CHECK (rowOf (3).clockWords().empty());

    model::RunRow sound;
    sound.kind = "media";
    sound.state = "playing";
    sound.position = "12.2";
    sound.timecode = "01:00:00:00";
    CHECK (sound.clockWords() == "12.2");
}

TEST_CASE ("client: a timecode cue's time in the list is its length, blank until stopped, and the cell writes length")
{
    Rig rig;
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("timecode"), osc::Value::string ("Song code"),
                                            osc::Value::string ("TCDE0003") });

    const auto timeOf = [&rig] (std::int64_t tick)
    {
        model::ShowModel show;
        show.refresh (*rig.publish (tick), "7K2QM9X4");
        const auto at = show.indexOf ("TCDE0003");
        REQUIRE (at >= 0);
        return show.rows()[static_cast<std::size_t> (at)].duration;
    };

    //  Until stopped: nothing in the column, as a cue with no time has nothing.
    CHECK (timeOf (2).empty());

    //  With a length, written as a fade's duration is.
    rig.apply (3, "window", "node.set", { osc::Value::string ("/godot/cue/TCDE0003/length"), osc::Value::string ("90") });
    CHECK (timeOf (4) == "90.0");

    rig.apply (5, "window", "node.set", { osc::Value::string ("/godot/cue/TCDE0003/length"), osc::Value::string ("2.48") });
    CHECK (timeOf (6) == "2.5");

    //  And the cell is the length's to write, as a fade's is its duration's.
    CHECK (model::editAttributeFor (model::EditCell::duration, "timecode") == "length");
}

TEST_CASE ("client: the label a timecode run reads a second past its start, as a jump counts it")
{
    //  Whole frames: 12.16 s at 25 is frame 304, twelve seconds and four frames.
    CHECK (model::labelAt ("01:00:00:00", "25", 12.16) == "01:00:12:04");
    CHECK (model::labelAt ("01:00:00:00", "25", 1.16) == "01:00:01:04");      // 29 frames, not a hair below
    CHECK (model::labelAt ("01:00:00:00", "25", -3.0) == "01:00:00:00");      // nothing before the start

    //  Drop-frame: two frames past 00:00:59;28 is 00:01:00;02, the minute's first two names left out.
    CHECK (model::labelAt ("00:00:59:28", "29.97df", 2.0 * 1001.0 / 30000.0) == "00:01:00;02");

    //  Midnight wraps; a start or a rate that does not read says nothing.
    CHECK (model::labelAt ("23:59:59:24", "25", 0.04) == "00:00:00:00");
    CHECK (model::labelAt ("nonsense", "25", 1.0).empty());
    CHECK (model::labelAt ("01:00:00:00", "nope", 1.0).empty());
}

//==============================================================================
/*  TG.10 (namespace draft §60): THE WINDOW'S TIME GROUPS. The words were the
    implementer's and the author accepted them as offered (2026-10-12/13);
    they are asserted here as they read, so a later change to one is a
    failing case that says which. */
TEST_CASE ("client: + group offers a Time group, made and read back as time, around picked cues only when it may hold them")
{
    //  The line: last, after the sampler, born with mode time and nothing else.
    const auto& groups = model::groupChoices();
    REQUIRE_FALSE (groups.empty());
    const auto& line = groups.back();
    CHECK (line.label == "Time group");
    CHECK (line.explanation == "its members start when LTC, MTC or the clock reaches their time");
    CHECK (line.kind == "group");
    CHECK (line.settings == model::Settings { { "mode", "time" } });
    CHECK (line.section.empty());
    CHECK_FALSE (line.playableOnly);
    CHECK_FALSE (line.aimed);

    Rig rig;
    const auto listId = model::readTransport (*rig.publish (0)).listId;
    REQUIRE_FALSE (listId.empty());
    auto tick = std::int64_t { 1 };

    //  Made as the list makes it, and read back: the mode, and the kind column's word.
    {
        const auto event = gesture::createCue (listId, 0, line.kind, "", line.settings);
        REQUIRE (rig.apply (tick++, event.origin, event.command, event.args).applied == 1);

        const auto snapshot = rig.publish (tick);
        const auto made = model::createdAt (model::text (*snapshot, "/godot/list/" + listId + "/order"), 0);
        REQUIRE (model::text (*snapshot, "/godot/cue/" + made + "/kind") == "group");
        CHECK (model::text (*snapshot, "/godot/cue/" + made + "/mode") == "time");
        CHECK (model::text (*snapshot, "/godot/cue/" + made + "/timeSource") == "ltc");

        model::ShowModel show;
        show.refresh (*snapshot, listId);
        const auto at = show.indexOf (made);
        REQUIRE (at >= 0);
        const auto& row = show.rows()[static_cast<std::size_t> (at)];
        CHECK (row.isGroup);
        CHECK (model::groupModeWord (row.mode) == "time");
        CHECK (model::groupModeWord (row.mode).size() <= 8);

        REQUIRE (rig.apply (tick++, "window", "undo", {}).applied == 1);
    }

    //  Every other group keeps its mode as its word.
    CHECK (model::groupModeWord ("sampler") == "sampler");
    CHECK (model::groupModeWord ("timeline") == "timeline");
    CHECK (model::groupModeWord ("sequence") == "sequence");

    /*  WHAT A TIME GROUP MAY HOLD (AIK), asked of the picked cues as the
        engine asks it: a sound, a picture, a timeline, an automatic sequence -
        not a memo, a manual sequence, a sampler or a timecode cue. */
    const auto create = [&] (const char* kind, const char* id, std::vector<osc::Value> bornWith = {})
    {
        std::vector<osc::Value> args { osc::Value::string (listId), osc::Value::int32 (0), osc::Value::string (kind),
                                       osc::Value::string (""), osc::Value::string (id) };
        args.insert (args.end(), bornWith.begin(), bornWith.end());
        REQUIRE (rig.apply (tick++, "window", "cue.create", std::move (args)).applied == 1);
    };

    create ("media", "TGSD0001");
    create ("video", "TGPC0001");
    create ("memo", "TGMM0001");
    create ("timecode", "TGTC0001");
    create ("group", "TGTM0001", { osc::Value::string ("mode"), osc::Value::string ("timeline") });
    create ("group", "TGAS0001", { osc::Value::string ("mode"), osc::Value::string ("sequence"),
                                   osc::Value::string ("advance"), osc::Value::string ("auto") });
    create ("group", "TGMS0001", { osc::Value::string ("mode"), osc::Value::string ("sequence"),
                                   osc::Value::string ("advance"), osc::Value::string ("manual") });
    create ("group", "TGSM0001", { osc::Value::string ("mode"), osc::Value::string ("sampler") });

    const auto snapshot = rig.publish (tick);

    CHECK (model::wrapOf (*snapshot, { "TGSD0001", "TGPC0001", "TGTM0001", "TGAS0001" }).allTimeable);

    for (const char* refused : { "TGMM0001", "TGTC0001", "TGMS0001", "TGSM0001" })
    {
        INFO ("picked with " << refused);
        const auto wrap = model::wrapOf (*snapshot, { "TGSD0001", refused });
        CHECK (wrap.possible());
        CHECK_FALSE (wrap.allTimeable);
    }

    const auto offersTime = [] (const std::vector<model::MenuLine>& lines, bool wrapped)
    {
        return std::any_of (lines.begin(), lines.end(), [wrapped] (const model::MenuLine& menuLine)
                            {
                                return menuLine.kind == model::MenuLine::Kind::item && menuLine.wrap == wrapped
                                         && menuLine.text.rfind ("Time group", 0) == 0;
                            });
    };

    //  Around sounds and scenes, offered; with a memo among them, not - but always in the empty part.
    const auto timeable = model::wrapOf (*snapshot, { "TGSD0001", "TGTM0001" });
    CHECK (offersTime (model::groupMenu (timeable, "after Rain"), true));
    CHECK (offersTime (model::groupMenu (timeable, "after Rain"), false));
    CHECK_FALSE (offersTime (model::groupMenu (model::wrapOf (*snapshot, { "TGSD0001", "TGMM0001" }), "after Rain"), true));
    CHECK (offersTime (model::groupMenu (model::wrapOf (*snapshot, { "TGSD0001", "TGMM0001" }), "after Rain"), false));

    //  A sampler does not take a scene, a time group does: the two lines are asked apart.
    const auto aroundScene = model::groupMenu (model::wrapOf (*snapshot, { "TGTM0001" }), "after Rain");
    CHECK (offersTime (aroundScene, true));
    CHECK_FALSE (std::any_of (aroundScene.begin(), aroundScene.end(), [] (const model::MenuLine& menuLine)
                              { return menuLine.wrap && menuLine.text.rfind ("Sampler group", 0) == 0; }));

    //  And the engine takes what the list offered, and refuses what it did not.
    const auto refused = gesture::wrapGroup ({ "TGSD0001", "TGMS0001" }, line.settings);
    rig.document.beginTransaction (refused.command, tick, refused.origin, {});
    CHECK (rig.apply (tick++, refused.origin, refused.command, refused.args).applied == 0);

    const auto wrapped = gesture::wrapGroup (timeable.cues, line.settings);
    rig.document.beginTransaction (wrapped.command, tick, wrapped.origin, {});
    REQUIRE (rig.apply (tick++, wrapped.origin, wrapped.command, wrapped.args).applied == 1);

    const auto after = rig.publish (tick);
    const auto group = model::text (*after, "/godot/cue/TGSD0001/parent");
    CHECK (model::text (*after, "/godot/cue/" + group + "/mode") == "time");
    CHECK (model::text (*after, "/godot/cue/TGTM0001/parent") == group);
}

TEST_CASE ("client: a time group is inspected as follows, its members as starts at and chase, first where a code asks them")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto loose = rig.document.createCue (list, 0, "media", "Loose");
    const auto code = rig.document.createCue (list, 1, "group", "Show code", {}, { { "mode", "time" } });
    REQUIRE (loose.ok);
    REQUIRE (code.ok);

    const auto sound = rig.document.createCue (code.id, 0, "media", "Rain", {}, { { "at", "01:00:00:00" } });
    const auto scene = rig.document.createCue (code.id, 1, "group", "Storm", {}, { { "mode", "timeline" },
                                                                                   { "chase", "varispeed" } });
    REQUIRE (sound.ok);
    REQUIRE (scene.ok);

    rig.parameters.markStale();
    auto snapshot = rig.publish (1);

    const auto does = [] (const model::Inspection& inspection) -> std::vector<model::Field>
    {
        for (const auto& block : inspection.blocks)
            if (block.heading == "what it does")
                return block.fields;

        return {};
    };

    //  THE GROUP: what it follows first, worded, a menu of the three sources.
    {
        const auto fields = does (model::inspect (*snapshot, code.id));
        REQUIRE_FALSE (fields.empty());
        CHECK (fields[0].name == "timeSource");
        CHECK (fields[0].label == "follows");
        CHECK (fields[0].applies);
        CHECK (fields[0].control == model::Control::choice);
        CHECK (fields[0].value == "ltc");
        CHECK (fields[0].choices == std::vector<std::pair<std::string, std::string>> { { "ltc", "LTC in" },
                                                                                       { "mtc", "MTC in" },
                                                                                       { "clock", "the clock" } });
    }

    //  Any other group asks it after its mode and a sampler's takeover, greyed - and calls it the same.
    {
        const auto fields = does (model::inspect (*snapshot, "D9FH2JKA"));
        REQUIRE (fields.size() >= 3u);
        CHECK (fields[0].name == "mode");
        CHECK (fields[1].name == "takeover");
        CHECK (fields[2].name == "timeSource");
        CHECK (fields[2].label == "follows");
        CHECK_FALSE (fields[2].applies);
    }

    /*  A MEMBER: when it starts and how it keeps up, before what it plays -
        a media cue's at the head of when, its drawers below (§136). */
    for (const auto& id : { sound.id, scene.id })
    {
        INFO ("member " << id);
        const auto inspection = model::inspect (*snapshot, id);
        auto fields = does (inspection);

        if (inspection.kind == "media")
            for (const auto& block : inspection.blocks)
                if (block.heading == "when")
                    fields = block.fields;

        REQUIRE (fields.size() >= 2u);
        CHECK (fields[0].name == "at");
        CHECK (fields[0].label == "starts at");
        CHECK (fields[0].applies);
        CHECK (fields[1].name == "chase");
        CHECK (fields[1].label == "chase");
        CHECK (fields[1].applies);
        CHECK (fields[1].control == model::Control::choice);
        CHECK (fields[1].choices == std::vector<std::pair<std::string, std::string>> {
                                        { "free", "free run" }, { "jump", "jump" },
                                        { "varispeed", "catch up, varispeed" },
                                        { "timestretch", "catch up, timestretch" } });
    }

    //  A row's value as the panel shows it, and a failure rather than a crash when the row is not there.
    const auto shown = [&snapshot] (const std::string& id, const std::string& name)
    {
        const auto inspection = model::inspect (*snapshot, id);
        const auto* field = rowIn (inspection, name);
        REQUIRE (field != nullptr);
        return field->value;
    };

    CHECK (shown (sound.id, "at") == "01:00:00:00");
    CHECK (shown (sound.id, "chase") == "free");
    CHECK (shown (scene.id, "chase") == "varispeed");

    /*  A cue in no time group keeps its rows, greyed - named all the same, so
        moved into one it finds them: a media cue's in its shut drawer of what
        else it does (§136), not at the head of when. */
    {
        const auto inspection = model::inspect (*snapshot, loose.id);
        std::vector<std::string> more;

        for (const auto& block : inspection.blocks)
            if (block.heading == "more")
                for (const auto& field : block.fields)
                    more.push_back (field.name);

        CHECK (positionOf (more, "at") < more.size());
        CHECK (positionOf (more, "chase") < more.size());

        const auto* at = rowIn (inspection, "at");
        REQUIRE (at != nullptr);
        CHECK (at->label == "starts at");
        CHECK_FALSE (at->applies);
    }

    //  At 29.97 drop-frame the time shows its semicolon, as a reader shows it; the stored text keeps its colons.
    REQUIRE (rig.document.setAttribute ("/godot/sync/frameRate", "29.97df").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (2);
    CHECK (shown (sound.id, "at") == "01:00:00;00");
    CHECK (model::text (*snapshot, "/godot/cue/" + sound.id + "/at") == "01:00:00:00");

    //  On the clock, a member's time is the clock's HH:MM:SS, as stored.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + code.id + "/timeSource", "clock").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + sound.id + "/at", "20:15:03").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (3);
    CHECK (shown (sound.id, "at") == "20:15:03");
    CHECK (shown (code.id, "timeSource") == "clock");
}

TEST_CASE ("client: the codes coming in are read off <Sync>, LTC's inputs one channel wide, a line for each named source")
{
    Rig rig;
    auto tick = std::int64_t { 1 };

    //  A show nobody has set: no input, no port, the four chase settings at the engine's defaults, nothing heard.
    auto sync = model::readSync (*rig.publish (tick));
    CHECK (sync.ltcIn.empty());
    CHECK (sync.mtcIn.empty());
    CHECK (sync.chaseTolerance == "10");
    CHECK (sync.chaseJump == "0.25");
    CHECK (sync.chaseRate == "1");
    CHECK (sync.chaseCrossfade == "10");
    CHECK (sync.ltcHeard.state == "none");
    CHECK (sync.mtcHeard.state == "none");
    CHECK (model::comingInLines (sync).empty());

    //  Inputs: one channel offered, two listed and disabled, saying why, as the LTC output menu does.
    const auto voice = rig.document.createInput (1);
    const auto keys = rig.document.createInput (2);
    REQUIRE (voice.ok);
    REQUIRE (keys.ok);
    REQUIRE (rig.document.setAttribute ("/godot/input/" + voice.id + "/name", "Code in").ok);
    REQUIRE (rig.document.setAttribute ("/godot/input/" + keys.id + "/name", "Keys").ok);
    const auto port = rig.document.createPort ("Desk");
    REQUIRE (port.ok);
    rig.parameters.markStale();

    auto snapshot = rig.publish (++tick);
    const auto inputs = model::ltcInputChoices (model::readInputs (*snapshot));
    REQUIRE (inputs.size() == 3u);
    CHECK (inputs[0] == model::SyncChoice { "", "None", true });
    CHECK (inputs[1] == model::SyncChoice { voice.id, "Code in", true });
    CHECK (inputs[2] == model::SyncChoice { keys.id, "Keys (2 channels: LTC needs one)", false });

    //  What the Coming in part sends, read back.
    for (const auto& [row, value] : { std::pair<std::string, std::string> { "ltcIn", voice.id },
                                      std::pair<std::string, std::string> { "mtcIn", port.id },
                                      std::pair<std::string, std::string> { "chaseTolerance", "12.5" },
                                      std::pair<std::string, std::string> { "chaseJump", "0.5" },
                                      std::pair<std::string, std::string> { "chaseRate", "2" },
                                      std::pair<std::string, std::string> { "chaseCrossfade", "20" } })
    {
        const auto event = gesture::setNode ("/godot/sync/" + row, value);
        CHECK_MESSAGE (rig.apply (++tick, event.origin, event.command, event.args).applied == 1, row);
    }

    sync = model::readSync (*rig.publish (++tick));
    CHECK (sync.ltcIn == voice.id);
    CHECK (sync.mtcIn == port.id);
    CHECK (osc::parseDouble (sync.chaseTolerance).value_or (0.0) == doctest::Approx (12.5));
    CHECK (osc::parseDouble (sync.chaseJump).value_or (0.0) == doctest::Approx (0.5));
    CHECK (osc::parseDouble (sync.chaseRate).value_or (0.0) == doctest::Approx (2.0));
    CHECK (osc::parseDouble (sync.chaseCrossfade).value_or (0.0) == doctest::Approx (20.0));

    //  What the machine hears, as serve copies it each tick: a line per named source.
    EngineState state;
    state.tick = ++tick;
    state.ltcIn = timecode::CodeReadout { "running", "01:02:03:04", "25", 1.000012 };
    state.mtcIn = timecode::CodeReadout { "stopped", "10:00:00:12", "29.97df", 0.0 };
    rig.parameters.markStale();

    sync = model::readSync (*rig.parameters.publish (tick, state));
    CHECK (sync.ltcHeard.state == "running");
    CHECK (sync.ltcHeard.code == "01:02:03:04");
    CHECK (sync.ltcHeard.rate == "25");
    CHECK (sync.ltcHeard.speed == doctest::Approx (1.000012));
    CHECK (model::comingInLines (sync) == std::vector<std::string> {
                                             "LTC in: running, 01:02:03:04 at 25, +12 ppm",
                                             "MTC in: stopped, 10:00:00;12 at 29.97 drop-frame" });

    //  Each state says only what it has: absent no more; slow and in step in ppm; another speed as a speed.
    CHECK (model::codeInLine ("ltc", { "absent", {}, {}, 0.0 }) == "LTC in: absent");
    CHECK (model::codeInLine ("mtc", { "running", "00:00:10:00", "30", 0.999997 }) == "MTC in: running, 00:00:10:00 at 30, -3 ppm");
    CHECK (model::codeInLine ("ltc", { "running", "00:00:10:00", "24", 1.0 }) == "LTC in: running, 00:00:10:00 at 24, 0 ppm");
    CHECK (model::codeInLine ("ltc", { "running", "00:00:10:00", "25", 0.5 }) == "LTC in: running, 00:00:10:00 at 25, \xc3\x97" "0.5");
    CHECK (model::codeInLine ("ltc", { "none", {}, {}, 0.0 }).empty());
}

TEST_CASE ("client: a time group's run says the code it follows, and a chasing member how far out of step it is")
{
    Rig rig;
    const auto listId = rig.document.createList ("Codes").id;
    const auto group = rig.document.createCue (listId, 0, "group", "Show code", {}, { { "mode", "time" } }).id;
    REQUIRE_FALSE (group.empty());
    const auto rain = rig.document.createCue (group, 0, "media", "Rain").id;
    const auto wind = rig.document.createCue (group, 1, "media", "Wind").id;
    REQUIRE_FALSE (rain.empty());
    REQUIRE_FALSE (wind.empty());

    //  Every run made before any is held: a create may move the table under a pointer.
    rig.runs.create ("RTGRP001", group, "group");
    rig.runs.create ("RTRAN001", rain, "media", "RTGRP001");
    rig.runs.create ("RTWND001", wind, "media", "RTGRP001");

    for (const auto* id : { "RTGRP001", "RTRAN001", "RTWND001" })
    {
        auto* run = rig.runs.find (id);
        REQUIRE (run != nullptr);
        run->state = cue::runState::playing;
    }

    auto* rainRun = rig.runs.find ("RTRAN001");
    rainRun->chaseState = "inStep";
    rainRun->chaseError = 3.2;
    rig.runs.find ("RTWND001")->chaseState = "free";

    const auto rowsAt = [&rig] (std::int64_t tick, const EngineState& state, long long clock)
    {
        rig.parameters.markStale();
        std::map<std::string, model::RunRow> found;

        for (const auto& row : model::readRuns (*rig.parameters.publish (tick, state), clock))
            found[row.id] = row;

        return found;
    };

    EngineState state;
    state.tick = 1;
    state.ltcIn = timecode::CodeReadout { "running", "01:02:03:04", "25", 1.0 };

    //  LTC, running: its label. A chaser in step: how far out. A free runner: nothing.
    auto rows = rowsAt (1, state, -1);
    CHECK (rows["RTGRP001"].liveWords == "LTC 01:02:03:04");
    CHECK (rows["RTRAN001"].liveWords == "3 ms out");
    CHECK (rows["RTWND001"].liveWords.empty());

    //  Catching up, the engine's word after it; a millisecond rounds, whichever side.
    rainRun->chaseState = "catching";
    rainRun->chaseError = -12.6;
    state.ltcIn = timecode::CodeReadout { "stopped", "01:02:03:04", "25", 0.0 };
    rows = rowsAt (2, state, -1);
    CHECK (rows["RTGRP001"].liveWords == "LTC stopped 01:02:03:04");
    CHECK (rows["RTRAN001"].liveWords == "13 ms out \xc2\xb7 catching");

    //  MTC at drop-frame, its semicolon; and absent, its state alone.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + group + "/timeSource", "mtc").ok);
    state.mtcIn = timecode::CodeReadout { "running", "10:00:00:12", "29.97df", 1.0 };
    CHECK (rowsAt (3, state, -1)["RTGRP001"].liveWords == "MTC 10:00:00;12");

    state.mtcIn = timecode::CodeReadout { "absent", {}, {}, 0.0 };
    CHECK (rowsAt (4, state, -1)["RTGRP001"].liveWords == "MTC absent");

    //  The wall clock: the window's own, handed in - and "clock" alone when it is not known.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + group + "/timeSource", "clock").ok);
    CHECK (rowsAt (5, state, ((20LL * 60 + 15) * 60 + 3) * 1000 + 250)["RTGRP001"].liveWords == "clock 20:15:03");
    CHECK (rowsAt (6, state, -1)["RTGRP001"].liveWords == "clock");

    //  The words alone, as the pane says them.
    CHECK (model::clockLabel (0) == "00:00:00");
    CHECK (model::clockLabel (86399999) == "23:59:59");
    CHECK (model::clockLabel (-1).empty());
    CHECK (model::chaseWords ("inStep", 0.4) == "0 ms out");
    CHECK (model::chaseWords ("jumped", 30.0) == "30 ms out \xc2\xb7 jumped");
    CHECK (model::chaseWords ("free", 30.0).empty());
    CHECK (model::chaseWords ("", 30.0).empty());
    CHECK (model::followsWords ("", { "running", "00:00:01:00", "25", 1.0 }, -1) == "LTC 00:00:01:00");
}

TEST_CASE ("client: a time group's member's time in the list is its at, and the cell writes at")
{
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto code = rig.document.createCue (list, 0, "group", "Show code", {}, { { "mode", "time" } });
    REQUIRE (code.ok);
    const auto sound = rig.document.createCue (code.id, 0, "media", "Rain", {}, { { "at", "01:00:00:00" } });
    const auto quiet = rig.document.createCue (code.id, 1, "video", "Moon");
    const auto loose = rig.document.createCue (list, 1, "media", "Loose");
    REQUIRE (sound.ok);
    REQUIRE (quiet.ok);
    REQUIRE (loose.ok);

    const auto rowOf = [&rig, &list] (std::int64_t tick, const std::string& id)
    {
        rig.parameters.markStale();
        model::ShowModel show;
        show.refresh (*rig.publish (tick), list);
        const auto at = show.indexOf (id);
        REQUIRE (at >= 0);
        return show.rows()[static_cast<std::size_t> (at)];
    };

    //  A member's time is when its code starts it; one with none says nothing; a cue in no time group is as it was.
    auto row = rowOf (1, sound.id);
    CHECK (row.memberOfTimeGroup);
    CHECK (row.duration == "01:00:00:00");
    CHECK (rowOf (1, quiet.id).duration.empty());
    CHECK_FALSE (rowOf (1, loose.id).memberOfTimeGroup);
    CHECK_FALSE (rowOf (1, code.id).memberOfTimeGroup);

    //  The cell writes `at`, whatever kind the member is; a cue outside writes what its kind writes.
    CHECK (model::editAttributeFor (model::EditCell::duration, row) == "at");
    CHECK (model::editAttributeFor (model::EditCell::preWait, row) == "preWait");
    CHECK (model::editAttributeFor (model::EditCell::duration, rowOf (1, quiet.id)) == "at");
    CHECK (model::editAttributeFor (model::EditCell::duration, rowOf (1, loose.id)).empty());

    //  At 29.97 drop-frame, the semicolon; on the clock, the clock's HH:MM:SS.
    REQUIRE (rig.document.setAttribute ("/godot/sync/frameRate", "29.97df").ok);
    CHECK (rowOf (2, sound.id).duration == "01:00:00;00");

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + code.id + "/timeSource", "clock").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + sound.id + "/at", "20:15:03").ok);
    CHECK (rowOf (3, sound.id).duration == "20:15:03");

    CHECK (model::memberTime ("01:00:00:00", "mtc", "29.97df") == "01:00:00;00");
    CHECK (model::memberTime ("01:00:00:00", "ltc", "25") == "01:00:00:00");
    CHECK (model::memberTime ("20:15:03", "clock", "29.97df") == "20:15:03");
}

TEST_CASE ("client: a time group wears a drawn icon and an accent of its own, never red")
{
    const model::Theme theme;
    const auto& names = model::Theme::colourNames();

    CHECK (model::iconFor ("group", "time") == model::Icon::timeGroup);
    CHECK (model::iconForDrawer ("what it does", "group", "time") == model::Icon::timeGroup);
    CHECK (model::accentFor ("group", "time") == "kind-timegroup");
    CHECK (std::find (names.begin(), names.end(), "kind-timegroup") != names.end());

    //  Every other group keeps the group's accent; a kind asked without a mode, its own.
    CHECK (model::accentFor ("group", "sampler") == "kind-group");
    CHECK (model::accentFor ("group") == "kind-group");
    CHECK (model::accentFor ("media", "time") == "kind-media");

    for (const auto& name : names)
        if (name.rfind ("kind-", 0) == 0 && name != "kind-timegroup")
        {
            INFO ("accent " << name);
            CHECK (theme.colour (name) != theme.colour ("kind-timegroup"));
        }

    CHECK (theme.colour ("failed") != theme.colour ("kind-timegroup"));
}

//==============================================================================
/*  REDUNDANCY ON SCREEN (namespace draft §58, RD.11): what a main and a backup
    say about themselves, the banner for each case that needs a hand, and the
    operator's five and the three settings as the commands they are - with the
    window greying a button exactly where the engine would refuse it. */
namespace
{
    /*  THE RIG, WITH THE PAIR'S ROWS as serve publishes them: `pairState`'s
        pair fields, laid over the readings `Rig::publish` gives every test. */
    struct PairRig : Rig
    {
        EngineState pairState;

        std::shared_ptr<const TreeSnapshot> publishPair (std::int64_t tick)
        {
            auto state = pairState;
            state.version = "test";
            state.tick = tick;
            state.sampleRate = 48000;
            state.blockSize = 256;
            state.clock = "dummy";
            state.audioStatus = "running";
            state.documentName = "minimal";
            state.documentRevision = document.showRevision();
            state.errorCount = engine.errorCount();
            state.lastError = engine.lastError();
            return parameters.publish (tick, state);
        }

        model::PairReading seat (const char* role, const char* state)
        {
            pairState.pairSettings.role = role;
            pairState.pairFollow.state = state;
            return model::readTransport (*publishPair (1)).pair;
        }
    };
}

TEST_CASE ("client: what a computer says it is in its pair - the author's words where he chose them, nothing unpaired")
{
    PairRig rig;

    //  Not paired: no words, no banner, nothing offered.
    const auto alone = rig.seat ("none", "alone");
    CHECK_FALSE (alone.paired());
    CHECK (alone.seatWords().empty());
    CHECK_FALSE (alone.bannerShowing());

    //  THE AUTHOR'S THREE (AGM), exactly as he chose them.
    CHECK (rig.seat ("main", "leading").seatWords() == "Main - sending");
    CHECK (rig.seat ("main", "alone").seatWords() == "Main - alone");
    CHECK (rig.seat ("backup", "following").seatWords() == "Backup - following");
    CHECK (std::string (model::pairWords::mainSending) == "Main - sending");
    CHECK (std::string (model::pairWords::takeOver) == "Take over");
    CHECK (std::string (model::pairWords::handOver) == "Hand over");
    CHECK (std::string (model::pairWords::twoMains) == "Two mains!");
    CHECK (std::string (model::pairWords::makeThisTheMain) == "Make this the main");
    CHECK (std::string (model::pairWords::tab) == "Redundancy");

    //  The implementer's, in the same shape, for the seats the author was not asked about.
    CHECK (rig.seat ("backup", "waiting").seatWords() == "Backup - waiting");
    CHECK (rig.seat ("backup", "leading").seatWords() == "Backup - sending");
    CHECK (rig.seat ("main", "following").seatWords() == "Main - following");

    //  Two machines both sending each say they send; the banner says there are two.
    CHECK (rig.seat ("main", "bothSending").seatWords() == "Main - sending");
    CHECK (rig.seat ("backup", "bothSending").seatWords() == "Backup - sending");

    //  And what each means, in a sentence: who follows whom.
    CHECK (rig.seat ("backup", "following").seatSentence().find ("follows the main") != std::string::npos);
    CHECK (rig.seat ("main", "following").seatSentence().rfind ("The backup took over", 0) == 0);
    CHECK (rig.seat ("main", "alone").seatSentence().find ("no backup follows it") != std::string::npos);

    //  The same reading twice is equal - the window's redraw test - and a seat moved is not.
    CHECK (model::readTransport (*rig.publishPair (2)) == model::readTransport (*rig.publishPair (2)));
    const auto before = model::readTransport (*rig.publishPair (2));
    rig.pairState.pairFollow.state = "leading";
    CHECK (model::readTransport (*rig.publishPair (2)) != before);
}

TEST_CASE ("client: the pair's banner says the engine's alarm, with the one button that answers it")
{
    PairRig rig;
    using pair::Role;
    using pair::Seat;

    const pair::Situation nobody;
    const pair::NotInStep inStep;

    /*  THE ENGINE'S OWN SENTENCES (pair/Leadership.h `alarm`), as serve
        publishes them at `pair/alarm`. */
    const auto banner = [&rig] (const char* role, const char* state, const std::string& alarm)
    {
        rig.pairState.pairFollow.alarm = alarm;
        return rig.seat (role, state);
    };

    SUBCASE ("two mains: \"Two mains!\", and \"Make this the main\"")
    {
        rig.pairState.pairLink.linked = true;
        const auto seen = banner ("backup", "bothSending",
                                  pair::alarm ({ Role::backup, Seat::bothSending, "both-sending" }, nobody, inStep));

        REQUIRE (seen.bannerShowing());
        CHECK (seen.bannerHeading() == "Two mains!");
        CHECK (seen.bannerAlarming());
        REQUIRE (seen.bannerAct() == model::PairAct::keep);
        CHECK (seen.buttonWords (model::PairAct::keep) == "Make this the main");
        CHECK (seen.offer (model::PairAct::keep).open);

        //  The engine's sentence answers the button in the author's word (AGO).
        CHECK (seen.bannerSentence().find ("Make one of them the main") != std::string::npos);
    }

    SUBCASE ("a backup waiting for its main: \"Take over\"")
    {
        const auto seen = banner ("backup", "waiting",
                                  pair::alarm ({ Role::backup, Seat::waiting, "started" }, nobody, inStep));

        REQUIRE (seen.bannerShowing());
        CHECK (seen.bannerHeading() == "Backup - waiting");
        CHECK_FALSE (seen.bannerAlarming());
        REQUIRE (seen.bannerAct() == model::PairAct::takeOver);
        CHECK (seen.buttonWords (model::PairAct::takeOver) == "Take over");
        CHECK (seen.offer (model::PairAct::takeOver).open);
        CHECK (seen.bannerSentence().rfind ("Waiting for the main", 0) == 0);
    }

    SUBCASE ("a follower not in step: what differs, and \"Realign\"")
    {
        pair::NotInStep apart;
        apart.differs = "cue Bed is running on the main, not here";
        rig.pairState.pairFollow.differs = apart.differs;
        rig.pairState.pairFollow.inStep = false;

        const auto seen = banner ("backup", "following",
                                  pair::alarm ({ Role::backup, Seat::following, "main-found" }, nobody, apart));

        REQUIRE (seen.bannerShowing());
        CHECK (seen.bannerHeading() == "Backup - following");
        REQUIRE (seen.bannerAct() == model::PairAct::realign);
        CHECK (seen.buttonWords (model::PairAct::realign) == "Realign");
        CHECK (seen.bannerSentence().find ("cue Bed is running on the main, not here") != std::string::npos);
    }

    SUBCASE ("a show that differs: \"Take the main's show\", greyed with why while a cue runs")
    {
        pair::NotInStep differs;
        differs.showDiffers = "the show differs: cue 4 Rain changed";
        differs.showTextDiffers = true;
        rig.pairState.pairFollow.showDiffers = differs.showDiffers;

        const auto alarm = pair::alarm ({ Role::backup, Seat::following, "main-found" }, nobody, differs);
        auto seen = banner ("backup", "following", alarm);

        REQUIRE (seen.bannerAct() == model::PairAct::adoptShow);
        CHECK (seen.buttonWords (model::PairAct::adoptShow) == "Take the main's show");
        CHECK (seen.offer (model::PairAct::adoptShow).open);
        CHECK (seen.bannerSentence() == alarm);

        //  A cue running here, as `busyNow` counts it: started and not ended.
        rig.runs.create ("RUNLIVE1", "B3N8R5TW", "media");
        auto* run = rig.runs.find ("RUNLIVE1");
        REQUIRE (run != nullptr);
        run->state = cue::runState::playing;
        run->launchRequestedAtTick = 120;
        rig.parameters.markStale();

        seen = rig.seat ("backup", "following");
        CHECK (seen.busy);

        const auto offered = seen.offer (model::PairAct::adoptShow);
        CHECK_FALSE (offered.open);
        CHECK (offered.reason == "busy");
        CHECK (seen.bannerSentence() == alarm + " " + offered.words);
        CHECK (offered.words.find ("Not while a cue runs here") != std::string::npos);

        //  What the horizon only made ready does not count.
        run->state = cue::runState::preparing;
        run->launchRequestedAtTick = 0;
        rig.parameters.markStale();
        CHECK_FALSE (rig.seat ("backup", "following").busy);

        //  A main following the backup that took over takes the backup's show.
        CHECK (rig.seat ("main", "following").buttonWords (model::PairAct::adoptShow) == "Take the backup's show");
    }

    SUBCASE ("files alone: the alarm, and no button - files never travel")
    {
        pair::NotInStep files;
        files.showDiffers = "1 sound missing here: tone.wav";
        rig.pairState.pairFollow.showDiffers = files.showDiffers;

        const auto seen = banner ("backup", "following",
                                  pair::alarm ({ Role::backup, Seat::following, "main-found" }, nobody, files));

        REQUIRE (seen.bannerShowing());
        CHECK_FALSE (seen.bannerAct().has_value());
        CHECK (seen.offer (model::PairAct::adoptShow).reason == "files-only");
    }

    SUBCASE ("the main lost and this backup took over: said, nothing to press")
    {
        const auto seen = banner ("backup", "leading",
                                  pair::alarm ({ Role::backup, Seat::leading, "link-lost" }, nobody, inStep));

        REQUIRE (seen.bannerShowing());
        CHECK (seen.bannerHeading() == "Backup - sending");
        CHECK_FALSE (seen.bannerAct().has_value());
        CHECK (seen.bannerSentence() == "The main was lost and this machine took over: it sends now.");
    }

    SUBCASE ("in step and the same show: no banner")
    {
        rig.pairState.pairFollow.inStep = true;
        rig.pairState.pairFollow.showMatch = true;
        const auto seen = banner ("backup", "following", {});

        CHECK_FALSE (seen.bannerShowing());
        CHECK (seen.offer (model::PairAct::adoptShow).reason == "same-show");
    }

    /*  RD.12: THE MAIN TOLD BY ITS BACKUP. The engine's own sentence, with the
        backup's words reported and what mends it - on the backup, whose
        buttons they are: nothing to press here. */
    SUBCASE ("the main, its backup not in step: the backup's words, and Realign on the backup - no button here")
    {
        rig.pairState.pairLink.linked = true;
        pair::Situation linked;
        linked.role = Role::main;
        linked.linked = true;
        linked.peerSeat = Seat::following;

        pair::FollowerVerdict told;
        told.inStep = false;
        told.differs = "cue Bed is running on the main, not here";
        told.showMatch = true;
        told.seat = "following";
        pair::verdictRowsInto (rig.pairState.pairFollow, &told);

        const auto alarm = pair::alarm ({ Role::main, Seat::leading, "follower-linked" }, linked, inStep, told);
        const auto seen = banner ("main", "leading", alarm);

        REQUIRE (seen.bannerShowing());
        CHECK (seen.bannerHeading() == "Main - sending");
        CHECK_FALSE (seen.bannerAlarming());
        CHECK_FALSE (seen.bannerAct().has_value());
        CHECK (seen.bannerSentence() == "The backup is not in step: it says cue Bed is running on the main, not here."
                                        " Realign on the backup to take this machine's position again.");
    }

    SUBCASE ("the main, its backup's show not this one: the cue named, and the main's show taken on the backup")
    {
        rig.pairState.pairLink.linked = true;
        pair::Situation linked;
        linked.role = Role::main;
        linked.linked = true;
        linked.peerSeat = Seat::following;

        pair::FollowerVerdict told;
        told.inStep = false;
        told.differs = "cue 4 Rain is running on the main, not here";
        told.showMatch = false;
        told.showDiffers = "the show differs: cue 4 Rain changed";
        told.seat = "following";
        pair::verdictRowsInto (rig.pairState.pairFollow, &told);

        //  The show first, alone, as the backup's own alarm has it: taking the show seats it again.
        const auto alarm = pair::alarm ({ Role::main, Seat::leading, "follower-linked" }, linked, inStep, told);
        CHECK (alarm == "The backup says the show differs: cue 4 Rain changed. Take the main's show on the backup to make"
                        " the two the same.");

        const auto seen = banner ("main", "leading", alarm);
        REQUIRE (seen.bannerShowing());
        CHECK_FALSE (seen.bannerAct().has_value());
        CHECK (seen.bannerSentence() == alarm);

        //  Files alone: copied, never sent.
        told.showDiffers = "1 sound missing here: tone.wav";
        CHECK (pair::alarm ({ Role::main, Seat::leading, "follower-linked" }, linked, inStep, told)
               == "The backup says 1 sound missing here: tone.wav. Copy the files so both machines have the same.");

        //  A backup that took over, its main following: the backup's show taken on the main.
        told.showDiffers = "the show differs: cue 4 Rain changed";
        linked.role = Role::backup;
        CHECK (pair::alarm ({ Role::backup, Seat::leading, "take-over" }, linked, inStep, told)
               == "The main says the show differs: cue 4 Rain changed. Take the backup's show on the main to make the two"
                  " the same.");

        //  In step and the same show, or nothing known: nothing said.
        CHECK (pair::alarm ({ Role::main, Seat::leading, "follower-linked" }, linked, inStep, {}).empty());
        pair::FollowerVerdict well;
        well.inStep = true;
        well.showMatch = true;
        well.seat = "following";
        linked.role = Role::main;
        CHECK (pair::alarm ({ Role::main, Seat::leading, "follower-linked" }, linked, inStep, well).empty());
    }
}

TEST_CASE ("client: the pair's readout says the delay, the clocks and the jump a changeover makes")
{
    PairRig rig;
    rig.pairState.pairLink.linked = true;
    rig.pairState.pairLink.peer = "10.0.0.1:5010";
    rig.pairState.pairLink.roundTrip = 0.0011;
    rig.pairState.pairFollow.delay = 2;
    rig.pairState.pairFollow.mapped = true;
    rig.pairState.pairFollow.drift = -14.5;
    rig.pairState.pairFollow.clockResidual = 341.0;
    rig.pairState.pairFollow.outputLatency = 0.003771;
    rig.pairState.pairFollow.peerOutputLatency = 0.01;
    rig.pairState.pairSending = false;

    const auto lines = rig.seat ("backup", "following").lines();

    const auto value = [&lines] (const std::string& label)
    {
        for (const auto& line : lines)
            if (line.label == label)
                return line.value;

        FAIL ("no line " << label);
        return std::string();
    };

    CHECK (value ("This computer").rfind ("Backup - following. ", 0) == 0);
    CHECK (value ("Sends to the devices").rfind ("No - everything meant for a device", 0) == 0);
    CHECK (value ("The main") == "There, heard at 10.0.0.1:5010");
    CHECK (value ("Round trip") == "1.1 ms there and back over the network");
    CHECK (value ("Delay") == "Applies the main's commands 2 ticks (40 ms) after it");
    CHECK (value ("Same sample").rfind ("Yes", 0) == 0);
    CHECK (value ("Clock drift").rfind ("This computer's sound clock runs 14.5 parts per million slower", 0) == 0);
    CHECK (value ("Clock drift").find ("52.2 ms an hour") != std::string::npos);
    CHECK (value ("Clock match") == "Known to within 341 µs");
    CHECK (value ("Output delay") == "This computer 3.8 ms · the main 10 ms");

    /*  AGQ, THE AUTHOR'S: the jump said, and that nothing makes up for it. */
    CHECK (value ("Changeover jump").rfind ("6.2 ms - the main's sound comes out 6.2 ms later than this computer's", 0) == 0);
    CHECK (value ("Changeover jump").find ("Nothing makes up for it") != std::string::npos);

    /*  A MAIN IS TOLD (RD.12) what its backup judged, in the backup's words;
        where to look only while nothing is known - before the backup has said,
        or once it has not said for the link's timeout. */
    rig.pairState.pairFollow.delay = 2;

    const auto mainLine = [&rig] (const std::string& label)
    {
        for (const auto& line : rig.seat ("main", "leading").lines())
            if (line.label == label)
                return line.value;

        FAIL ("no line " << label);
        return std::string();
    };

    CHECK (mainLine ("In step") == "Checked on the backup - look at its screen");
    CHECK (mainLine ("Same show") == "Checked on the backup - look at its screen");

    pair::FollowerVerdict told;
    told.inStep = true;
    told.showMatch = false;
    told.showDiffers = "the show differs: cue 4 Rain changed";
    told.seat = "following";
    pair::verdictRowsInto (rig.pairState.pairFollow, &told);

    CHECK (mainLine ("In step") == "Yes - the backup has the same standby and the same cues, at the same place");
    CHECK (mainLine ("Same show") == "No - the backup says the show differs: cue 4 Rain changed");

    told.inStep = false;
    told.differs = "cue Bed is running on the main, not here";
    told.showMatch = true;
    told.showDiffers.clear();
    pair::verdictRowsInto (rig.pairState.pairFollow, &told);

    CHECK (mainLine ("In step") == "No - the backup says cue Bed is running on the main, not here");
    CHECK (mainLine ("Same show") == "Yes - the backup has the same cues, settings and files");

    //  The same reading twice is equal, and a verdict moved is not - the window redraws on it.
    const auto before = model::readTransport (*rig.publishPair (3));
    CHECK (model::readTransport (*rig.publishPair (3)) == before);
    pair::verdictRowsInto (rig.pairState.pairFollow, nullptr);
    CHECK (model::readTransport (*rig.publishPair (3)) != before);
    CHECK (mainLine ("In step") == "Checked on the backup - look at its screen");
}

TEST_CASE ("client: the pair's five and three settings are real commands, greyed exactly where the engine refuses")
{
    Rig rig;
    pair::Pairing pairing;
    pair::registerPairCommands (rig.engine.commands(), pairing);

    const std::vector<Event> gestures
    {
        gesture::takeOver(), gesture::handOver(), gesture::keepTheShow(), gesture::realign(), gesture::adoptShow(),
        gesture::setPairRole ("backup"), gesture::setPairPeers ("10.0.0.2 10.0.1.2:5011"), gesture::setPairTimeout (1.5)
    };

    for (const auto& event : gestures)
    {
        INFO (event.command);
        CHECK (event.origin == origin::window);

        const auto* command = rig.engine.commands().find (event.command);
        REQUIRE (command != nullptr);
        CHECK (CommandRegistry::checkArgs (*command, event.args).ok);
    }

    //  Each act is the command it names.
    CHECK (model::eventFor (model::PairAct::takeOver).command == "pair.takeOver");
    CHECK (model::eventFor (model::PairAct::handOver).command == "pair.handOver");
    CHECK (model::eventFor (model::PairAct::keep).command == "pair.keep");
    CHECK (model::eventFor (model::PairAct::realign).command == "pair.realign");
    CHECK (model::eventFor (model::PairAct::adoptShow).command == "pair.adoptShow");

    /*  THE THREE SETTINGS, APPLIED: the role, the peers made host:port, and a
        float of 1.5 read as the 1.5 typed - in either locale. */
    std::int64_t tick = 1;

    for (const auto& event : { gesture::setPairRole ("backup"), gesture::setPairPeers ("10.0.0.2 10.0.1.2:5011"),
                                gesture::setPairTimeout (1.5) })
        CHECK (rig.apply (tick++, event.origin, event.command, event.args).applied == 1);

    CHECK (pairing.inForce.role == "backup");
    CHECK (pairing.inForce.peers == std::vector<std::string> { "10.0.0.2:5010", "10.0.1.2:5011" });
    CHECK (pairing.inForce.timeout == doctest::Approx (1.5));

    /*  THE WINDOW'S GREY IS THE ENGINE'S REFUSAL: every role against every seat,
        the other machine there and not, each of the four the seat decides -
        pressed through the real handlers - refused exactly where the window
        greys it, and for the reason the window names. */
    for (const auto* role : { "none", "main", "backup" })
        for (const auto seat : { pair::Seat::alone, pair::Seat::leading, pair::Seat::following,
                                 pair::Seat::waiting, pair::Seat::bothSending })
            for (const auto there : { false, true })
            {
                pairing.seated = { pair::roleNamed (role), seat, "test" };
                pairing.peerNow = [there] { return there ? std::string ("following") : std::string(); };

                model::PairReading reading;
                reading.role = role;
                reading.state = pair::wordOf (seat);
                reading.linked = there ? model::Flag::yes : model::Flag::no;

                for (const auto act : { model::PairAct::takeOver, model::PairAct::handOver,
                                        model::PairAct::keep, model::PairAct::realign })
                {
                    const auto event = model::eventFor (act);
                    INFO (role << " " << pair::wordOf (seat) << (there ? " linked " : " alone ") << event.command);

                    const auto offered = reading.offer (act);
                    const auto refused = rig.apply (tick++, event.origin, event.command, event.args).applied == 0;

                    CHECK (refused == ! offered.open);

                    if (refused)
                    {
                        const auto fields = model::words (rig.engine.lastError());
                        REQUIRE (fields.size() >= 5);
                        CHECK (fields[3] == offered.reason);
                        CHECK_FALSE (offered.words.empty());
                    }

                    pairing.asked.reset();
                    pairing.realignAsked = false;
                }
            }

    //  Taking the leader's show: refused where the window greys it for the seat, and for a cue running.
    auto busy = false;
    pairing.busyNow = [&busy] { return busy; };

    for (const auto seat : { pair::Seat::alone, pair::Seat::leading, pair::Seat::following })
        for (const auto running : { false, true })
        {
            pairing.seated = { pair::Role::backup, seat, "test" };
            busy = running;

            model::PairReading reading;
            reading.role = "backup";
            reading.state = pair::wordOf (seat);
            reading.busy = running;
            reading.showDiffers = "the show differs: cue 4 Rain changed";

            const auto offered = reading.offer (model::PairAct::adoptShow);

            if (offered.open)
                continue;       // the rig holds no show of a leader's: the engine would say not-fetched

            REQUIRE (rig.apply (tick++, origin::window, "pair.adoptShow").applied == 0);
            CHECK (model::words (rig.engine.lastError())[3] == offered.reason);
        }
}

//==============================================================================
/*  A CUE FLAGGED TO LOOK AT AFTERWARDS (namespace draft §63; the author,
    2026-10-15: "Use 'f' on the keyboard to mark the cue and [shift]+F to mark
    the last cue that was triggers"). F is the window's own `node.setMany` over
    the picked cues' `flagged` rows; the flags are read every pass, since a
    state row moves no revision. */
TEST_CASE ("client: F flags the picked cues one way for all, and the list reads the flags every pass")
{
    Rig rig;
    const std::string listId = "7K2QM9X4";
    const std::string house = "B3N8R5TW", walkIn = "E4GP6QSC", announce = "F7HR8TVD";

    model::ShowModel show;
    REQUIRE (show.refresh (*rig.publish (1), listId));
    const auto& rows = show.rows();

    CHECK (model::flaggedOf (*rig.publish (2), rows).empty());

    //  A state row: written, published, read - and the show's revision has not moved.
    const auto revision = rig.document.showRevision();
    REQUIRE (rig.apply (3, "window", "node.set", { osc::Value::string ("/godot/cue/" + walkIn + "/flagged"),
                                                   osc::Value::string ("true") }).rejected == 0);
    CHECK (rig.document.showRevision() == revision);
    CHECK_FALSE (show.refresh (*rig.publish (4), listId));          // no rebuild for a flag
    CHECK (model::flaggedOf (*rig.publish (4), rows) == std::set<std::string> { walkIn });

    //  One picked and flagged: F takes it off, and the foot names it as the list does.
    {
        const auto toggle = model::flagToggle ({ walkIn }, { walkIn }, rows);
        CHECK_FALSE (toggle.flagging);
        CHECK (toggle.writes == std::vector<std::pair<std::string, std::string>>
                                  { { "/godot/cue/" + walkIn + "/flagged", "false" } });
        CHECK (toggle.said == "Flag taken off 2.1 Walk-in");
    }

    //  Some flagged and some not: all of them end flagged, and only the others are written.
    {
        const auto toggle = model::flagToggle ({ walkIn }, { house, walkIn, announce }, rows);
        CHECK (toggle.flagging);
        CHECK (toggle.writes == std::vector<std::pair<std::string, std::string>>
                                  { { "/godot/cue/" + house + "/flagged", "true" },
                                    { "/godot/cue/" + announce + "/flagged", "true" } });
        CHECK (toggle.said == "Flagged 3 cues to look at afterwards");

        //  As the window sends it: one gesture, and the engine takes it.
        REQUIRE (rig.apply (5, "window", "node.setMany",
                            { osc::Value::string (toggle.writes[0].first), osc::Value::string (toggle.writes[0].second),
                              osc::Value::string (toggle.writes[1].first), osc::Value::string (toggle.writes[1].second) })
                   .rejected == 0);
        CHECK (model::flaggedOf (*rig.publish (6), rows) == std::set<std::string> { house, walkIn, announce });
    }

    //  Nothing picked writes nothing, and the foot says what F wants.
    CHECK (model::flagToggle ({ walkIn }, {}, rows).writes.empty());
    CHECK (model::nothingPickedToFlag().find ("Shift+F") != std::string::npos);

    //  The mark: a drawn flag, and in words how it comes off (§4.8).
    CHECK (model::flagMark().icon == model::Icon::flag);
    CHECK (model::flagMark().meaning.find ("F on it takes the flag off") != std::string::npos);
}

TEST_CASE ("client: Shift+F's refusals are said in words")
{
    model::TransportReading reading;

    reading.lastError = "5600 30 window nothing-to-flag go.flag";
    CHECK (reading.errorLine() == "Nothing flagged: no GO has fired a cue yet");

    reading.lastError = "5601 31 window unknown-id go.flag";
    CHECK (reading.errorLine() == "Nothing flagged: the cue the last GO fired has been deleted");
}

//==============================================================================
TEST_CASE ("client: the remotes connected are read one a line, each once, and Find names its identifier")
{
    /*  Namespace draft §68, ANT: `/godot/network/remotes` is one line a
        connection that said HELLO, `<origin>\t<id>\t<name>`. A line short of
        a field is not a remote; a remote with two connections - a reconnect
        whose close is not yet noticed - is listed once. */
    const auto rows = model::readRemotes ("ws:192.168.1.20:53211\tT4BLET01\tHouse left\n"
                                          "ws:192.168.1.31:40100\tPH0NE002\t\n"
                                          "broken line\n"
                                          "ws:192.168.1.20:53999\tT4BLET01\tHouse left");

    REQUIRE (rows.size() == 2);
    CHECK (rows[0].id == "T4BLET01");
    CHECK (rows[0].name == "House left");
    CHECK (rows[0].address() == "192.168.1.20");
    CHECK (rows[1].id == "PH0NE002");
    CHECK (rows[1].name.empty());
    CHECK (rows[1].address() == "192.168.1.31");

    CHECK (model::readRemotes ("").empty());

    //  The server listens on both families: an IPv4 tablet arrives IPv6-mapped.
    const auto mapped = model::readRemotes ("ws:::ffff:192.168.1.20:57069\tT4BLET01\tHouse left");
    REQUIRE (mapped.size() == 1);
    CHECK (mapped[0].address() == "192.168.1.20");

    const auto find = gesture::findRemote ("T4BLET01");
    CHECK (find.command == "remote.find");
    REQUIRE (find.args.size() == 1);
    CHECK (find.args[0].getString() == "T4BLET01");

    //  A find password (§126, BFJ) comes after the thirty seconds it needs said.
    const auto guarded = gesture::findRemote ("T4BLET01", "secret");
    REQUIRE (guarded.args.size() == 3);
    CHECK (guarded.args[1] == osc::Value::int32 (30));
    CHECK (guarded.args[2].getString() == "secret");
}

//==============================================================================
/*  MQ.6: A DEVICE ON AN MQTT BROKER, as a client reads it (namespace draft
    §67, ANA, ANJ): the gesture that puts it on a broker at an address or on
    Go.dot's own, its kind word, and its topics read off the row. */
TEST_CASE ("client: a device on an MQTT broker is put there by one gesture, is its own kind, and reads its topics")
{
    CHECK (model::deviceOnMqtt ("MQ000001", false)
             == std::vector<std::pair<std::string, std::string>> { { "/godot/mount/MQ000001/wire", "mqtt" },
                                                                   { "/godot/mount/MQ000001/transport", "mqtt" } });
    CHECK (model::deviceOnMqtt ("MQ000001", true)
             == std::vector<std::pair<std::string, std::string>> { { "/godot/mount/MQ000001/wire", "mqtt" },
                                                                   { "/godot/mount/MQ000001/transport", "mqtt" },
                                                                   { "/godot/mount/MQ000001/host", "" } });

    Rig rig;
    rig.apply (5, "window", "mount.create", { osc::Value::string ("/house"), osc::Value::string ("") });
    std::string deviceId;
    for (const auto& device : model::readDevices (*rig.publish (6)))
        if (device.prefix == "/house")
            deviceId = device.id;
    REQUIRE (! deviceId.empty());
    const auto base = "/godot/mount/" + deviceId + "/";

    for (const auto& [address, value] : model::deviceOnMqtt (deviceId, false))
        rig.apply (7, "window", "node.set", { osc::Value::string (address), osc::Value::string (value) });
    rig.apply (8, "window", "node.set", { osc::Value::string (base + "topics"), osc::Value::string ("house/# +/temp") });

    const auto rowOf = [&rig, &deviceId] (std::int64_t tick)
    {
        for (const auto& device : model::readDevices (*rig.publish (tick)))
            if (device.id == deviceId)
                return device;
        return model::DeviceRow {};
    };

    const auto row = rowOf (9);
    CHECK (row.transport == "mqtt");
    CHECK (row.wire == "mqtt");
    CHECK (row.topics == "house/# +/temp");
    CHECK (model::kindWordOf (row, {}) == "MQTT");
    CHECK (row.link == "off");     // a rig with no table: every link reads off

    //  A plain device's topics read `#`, the default, and its kind is not this one.
    model::DeviceRow plain;
    CHECK (plain.topics == "#");
    CHECK (model::kindWordOf (plain, {}) == "OSC");
}

TEST_CASE ("client: the show's key triggers, read once, the key that fires them, and the inspector's Key line")
{
    /*  Namespace draft §74, AQK, AQW: a key fires its cue where it arrives, so
        the window holds the show's key triggers and answers a key from them. */
    Rig rig;

    const std::string cue = "B3N8R5TW";
    const std::string group = "D9FH2JKA";
    const auto s = [] (const char* text) { return osc::Value::string (text); };

    REQUIRE (rig.apply (1, "cli", "trigger.create", { s (cue.c_str()), s ("key"), s ("KEYTRG01"),
                                                      s ("key"), s ("F6") }).rejected == 0);
    REQUIRE (rig.apply (2, "cli", "trigger.create", { s (group.c_str()), s ("key"), s ("KEYTRG02"),
                                                      s ("key"), s ("F6") }).rejected == 0);
    REQUIRE (rig.apply (3, "cli", "trigger.create", { s (group.c_str()), s ("osc"), s ("SCTRG003") }).rejected == 0);
    REQUIRE (rig.apply (4, "cli", "node.set", { s ("/godot/trigger/KEYTRG02/enabled"), s ("false") }).rejected == 0);

    const auto snapshot = rig.publish (5);
    const auto keys = model::readKeyTriggers (*snapshot);

    //  The two key triggers and not the OSC one; the one switched off fires nothing.
    REQUIRE (keys.size() == 2u);
    CHECK (model::triggersForKey (keys, "F6") == std::vector<std::string> { "KEYTRG01" });
    CHECK (model::triggersForKey (keys, "F7").empty());
    CHECK (model::triggersForKey (keys, "Space").empty());

    REQUIRE (model::keyTriggerOf (keys, cue) != nullptr);
    CHECK (model::keyTriggerOf (keys, cue)->key == "F6");
    CHECK (model::keyTriggerOf (keys, "E4GP6QSC") == nullptr);

    const auto keyLine = [] (const model::Inspection& inspection) -> const model::Field*
    {
        for (const auto& block : inspection.blocks)
            for (const auto& field : block.fields)
                if (field.control == model::Control::keyCapture)
                    return &field;

        return nullptr;
    };

    //  One cue with a key: the line says it, and writes its trigger's row.
    auto one = model::inspect (*snapshot, cue);
    model::addKeyLine (one, keys);
    REQUIRE (keyLine (one) != nullptr);
    CHECK (keyLine (one)->value == "F6");
    CHECK (keyLine (one)->address == "/godot/trigger/KEYTRG01/key");

    //  One with none: no key yet, and a key chosen makes the trigger.
    auto none = model::inspect (*snapshot, "E4GP6QSC");
    model::addKeyLine (none, keys);
    REQUIRE (keyLine (none) != nullptr);
    CHECK (keyLine (none)->value.empty());
    CHECK (keyLine (none)->address.empty());

    //  Several cues: no Key line.
    auto several = model::inspectMany (*snapshot, { cue, "E4GP6QSC" }, cue);
    model::addKeyLine (several, keys);
    CHECK (keyLine (several) == nullptr);

    //  What the window sends are commands the engine has, with the arguments it takes.
    CHECK (gesture::createKeyTrigger (cue, "F6").command == "trigger.create");
    CHECK (gesture::fireTrigger ("KEYTRG01").command == "trigger.fire");
    CHECK (gesture::releaseTrigger ("KEYTRG01").command == "trigger.release");
    CHECK (gesture::learnDeckKey (cue).command == "surface.learnKey");
}

TEST_CASE ("client: a Stream Deck key learnt for a cue is its Key line's, in words, and no computer key fires it (§104)")
{
    Rig rig;

    const std::string cue = "B3N8R5TW";
    const auto s = [] (const char* text) { return osc::Value::string (text); };

    REQUIRE (rig.apply (1, "cli", "surface.create", { s ("streamDeck"), s ("Desk deck"), s ("SDK00001") }).rejected == 0);
    REQUIRE (rig.apply (2, "cli", "trigger.create", { s (cue.c_str()), s ("deck"), s ("DKTRG001"),
                                                      s ("surface"), s ("SDK00001"), s ("button"), s ("6") }).rejected == 0);

    const auto snapshot = rig.publish (3);
    const auto keys = model::readKeyTriggers (*snapshot);

    REQUIRE (keys.size() == 1u);
    CHECK (keys[0].kind == "deck");
    CHECK (keys[0].surface == "SDK00001");
    CHECK (keys[0].button == 6);
    CHECK (model::triggersForKey (keys, "F6").empty());
    CHECK (model::triggersForKey (keys, "").empty());

    auto one = model::inspect (*snapshot, cue);
    model::addKeyLine (one, keys);

    const model::Field* line = nullptr;

    for (const auto& block : one.blocks)
        for (const auto& field : block.fields)
            if (field.control == model::Control::keyCapture)
                line = &field;

    REQUIRE (line != nullptr);
    CHECK (line->value == "Desk deck key 7");
    CHECK (line->address == "/godot/trigger/DKTRG001/key");
}

TEST_CASE ("client: a cart as pads - a cue a pad, a sampler group its members under its name, as the tablet and the deck walk it (§125)")
{
    /*  Namespace draft §125, BEZ (the tablet's Cart tab, §74 AQQ; DeckBridge's
        padsOf): the window's pads are the same cues in the same order. */
    Rig rig;

    REQUIRE (rig.document.createList ("Pads", "CRT00001", { { "kind", "cart" } }).ok);
    REQUIRE (rig.document.createCue ("CRT00001", 0, "memo", "Door slam", "PAD00001").ok);
    REQUIRE (rig.document.createCue ("CRT00001", 1, "group", "Thunder", "GRP00001").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/GRP00001/mode", "sampler").ok);
    REQUIRE (rig.document.createCue ("GRP00001", 0, "media", "Near", "MBR00001").ok);
    REQUIRE (rig.document.createCue ("GRP00001", 1, "media", "Far", "MBR00002").ok);
    REQUIRE (rig.document.createCue ("CRT00001", 2, "memo", "Backup tracker", "PAD00003").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/PAD00003/colour", "#a03030").ok);
    rig.parameters.markStale();

    const auto snapshot = rig.publish (1);
    const auto pads = model::readCartPads (*snapshot, "CRT00001");

    REQUIRE (pads.size() == 4u);
    CHECK (pads[0].cue == "PAD00001");
    CHECK (pads[0].name == "Door slam");
    CHECK (pads[0].bank.empty());
    CHECK (pads[1].cue == "MBR00001");
    CHECK (pads[1].bank == "Thunder");
    CHECK (pads[2].cue == "MBR00002");
    CHECK (pads[2].bank == "Thunder");
    CHECK (pads[3].cue == "PAD00003");
    CHECK (pads[3].colour == "#a03030");

    for (const auto& pad : pads)
        CHECK_FALSE (pad.going);

    //  A show list is not a cart, and has no pads; nor has nothing.
    CHECK (model::readCartPads (*snapshot, model::goListOf (*snapshot)).empty());
    CHECK (model::readCartPads (*snapshot, "").empty());

    //  The velocity of where a pad is struck: the desk's pads' rule.
    CHECK (model::padVelocity (0.0) == 1);
    CHECK (model::padVelocity (1.0) == 127);
    CHECK (model::padVelocity (0.5) == 64);
    CHECK (model::padVelocity (-3.0) == 1);
    CHECK (model::padVelocity (9.0) == 127);

    //  The switch's words say where it goes.
    CHECK (model::cartViewWords (false) == "Show as pads");
    CHECK (model::cartViewWords (true) == "Show as a list");
}

TEST_CASE ("client: a pool is one pad and one strip, going while any of its clips sounds, the clip it last started named (§168, P.7)")
{
    /*  Namespace draft §168, BQT: the pool's run holds the strip and is never
        launched, its clips armed under it. The cart's pads and the panel's
        strip read the pool as the Stream Deck's key and the Mackie scribble
        do: one place for the pool, its clips none, lit while any of them goes
        and naming the one its last press started while it plays. The runs are
        written by hand, as the Runner would leave them. */
    Rig rig;
    const auto desk = declareADesk (rig);

    REQUIRE (rig.document.createList ("Pads", "CRT0000P", { { "kind", "cart" } }).ok);
    const auto bank = rig.document.createCue ("CRT0000P", 0, "group", "Hits", "BNK0000P", { { "mode", "sampler" } });
    REQUIRE (bank.ok);
    REQUIRE (rig.document.createCue (bank.id, 0, "media", "Bell", "PQ000003").ok);
    const auto pool = rig.document.createCue (bank.id, 1, "group", "Cheers", "PQ000004", { { "mode", "pool" } });
    REQUIRE (pool.ok);
    REQUIRE (rig.document.createCue (pool.id, 0, "media", "Cheer one", "PQ000005").ok);
    REQUIRE (rig.document.createCue (pool.id, 1, "media", "Cheer two", "PQ000006").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/PQ000006/shortName", "Two").ok);
    rig.parameters.markStale();

    const auto strip = desk.panelStrips[0];

    rig.runs.create ("RQBANK01", bank.id, "group");
    rig.runs.find ("RQBANK01")->state = cue::runState::playing;
    rig.runs.create ("RQP00001", pool.id, "group", "RQBANK01");
    {
        auto* run = rig.runs.find ("RQP00001");
        REQUIRE (run != nullptr);
        run->sampler = true;
        run->strip = strip;
        run->claims = { strip };
        run->pool.on = true;
    }
    rig.runs.create ("RQM00001", "PQ000005", "media", "RQP00001");
    rig.runs.create ("RQM00002", "PQ000006", "media", "RQP00001");

    const auto stripOf = [&strip] (const std::vector<model::StripRow>& rows)
    {
        const auto found = std::find_if (rows.begin(), rows.end(),
                                         [&strip] (const model::StripRow& row) { return row.id == strip; });
        REQUIRE (found != rows.end());
        return *found;
    };

    //  Armed: the bank's clip and the pool, one pad each; the pool's clips none.
    auto snapshot = rig.publish (1);
    auto pads = model::readCartPads (*snapshot, "CRT0000P");
    REQUIRE (pads.size() == 2u);
    CHECK (pads[0].cue == "PQ000003");
    CHECK (pads[1].cue == "PQ000004");
    CHECK (pads[1].name == "Cheers");
    CHECK (pads[1].mode == "pool");
    CHECK (pads[1].bank == "Hits");
    CHECK_FALSE (pads[1].going);
    CHECK (pads[1].clip.empty());

    auto row = stripOf (model::readStrips (*snapshot));
    CHECK (row.cue == "PQ000004");
    CHECK (row.pool);
    CHECK (row.word == "armed");
    CHECK (row.clip.empty());
    CHECK (row.label() == "Cheers");
    CHECK (row.wordShown() == "armed");

    //  The first press: its clip playing, named on the pad and the strip.
    {
        auto* run = rig.runs.find ("RQP00001");
        run->pool.lastStarted = "RQM00001";
        run->pool.lastStartedCue = "PQ000005";
        rig.runs.find ("RQM00001")->state = cue::runState::playing;
    }

    snapshot = rig.publish (2);
    pads = model::readCartPads (*snapshot, "CRT0000P");
    CHECK (pads[1].going);
    CHECK (pads[1].clip == "Cheer one");
    CHECK_FALSE (pads[0].going);

    row = stripOf (model::readStrips (*snapshot));
    CHECK (row.word == "playing");
    CHECK (row.clip == "Cheer one");
    CHECK (row.label() == "Cheers");
    CHECK (row.wordShown() == "playing \xc2\xb7 Cheer one");

    //  The next: the first going out under it, the second named - its short name on the strip.
    {
        auto* run = rig.runs.find ("RQP00001");
        run->pool.lastStarted = "RQM00002";
        run->pool.lastStartedCue = "PQ000006";
        rig.runs.find ("RQM00001")->state = cue::runState::stopping;
        rig.runs.find ("RQM00002")->state = cue::runState::playing;
    }

    snapshot = rig.publish (3);
    pads = model::readCartPads (*snapshot, "CRT0000P");
    CHECK (pads[1].going);
    CHECK (pads[1].clip == "Cheer two");
    CHECK (stripOf (model::readStrips (*snapshot)).wordShown() == "playing \xc2\xb7 Two");

    //  Only the one going out: still going, and no clip named; the strip says stopping alone.
    rig.runs.find ("RQM00002")->state = cue::runState::done;
    snapshot = rig.publish (4);
    pads = model::readCartPads (*snapshot, "CRT0000P");
    CHECK (pads[1].going);
    CHECK (pads[1].clip.empty());
    CHECK (stripOf (model::readStrips (*snapshot)).wordShown() == "stopping");

    //  Not a pool: the word alone, whatever it holds; nothing at all, free.
    model::StripRow single;
    single.word = "playing";
    single.clip = "never said";
    CHECK (single.wordShown() == "playing");
    CHECK (model::StripRow {}.wordShown() == "free");
}

TEST_CASE ("client: the lists as tabs - a cart says so, GO's list is never one, and new names are free")
{
    /*  Namespace draft §74, AQM, AQS: the window shows a list apart from the
        one GO acts on, and GO never acts on a cart. */
    Rig rig;
    const auto s = [] (const char* text) { return osc::Value::string (text); };

    REQUIRE (rig.apply (1, "cli", "list.create", { s ("Pads"), s ("CART0001"), s ("kind"), s ("cart") }).rejected == 0);
    REQUIRE (rig.apply (2, "cli", "list.create", { s ("Second"), s ("SECND001") }).rejected == 0);

    auto snapshot = rig.publish (3);
    const auto tabs = model::readListTabs (*snapshot);

    REQUIRE (tabs.size() == 3u);
    CHECK_FALSE (tabs[0].cart);
    CHECK (tabs[1].id == "CART0001");
    CHECK (tabs[1].cart);
    CHECK (tabs[1].name == "Pads");

    //  GO's list, and its mark; a cart in words.
    const auto go = model::goListOf (*snapshot);
    CHECK (go == tabs[0].id);
    CHECK (model::readTransport (*snapshot).listId == go);
    CHECK (model::tabWords (tabs[0], true) == "\xe2\x96\xb8 " + tabs[0].name);
    CHECK (model::tabWords (tabs[1], false) == "Pads \xc2\xb7 cart");

    //  Names nobody has used.
    CHECK (model::newListName (tabs, true) == "Cart");
    CHECK (model::newListName (tabs, false) == "List 2");
    CHECK (model::newListName ({ { "A", "Cart", true } }, true) == "Cart 2");

    //  The first list made a cart: GO's list is the next show list, and the reading says so.
    REQUIRE (rig.apply (4, "cli", "node.set", { s (("/godot/list/" + tabs[0].id + "/kind").c_str()), s ("cart") }).rejected == 0);
    snapshot = rig.publish (5);
    CHECK (model::goListOf (*snapshot) == "SECND001");
    CHECK (model::readTransport (*snapshot).listId == "SECND001");

    //  What the window sends.
    CHECK (gesture::createList ("Pads", true).args.size() == 4u);
    CHECK (gesture::createList ("Next", false).args.size() == 1u);
    CHECK (gesture::focusList ("SECND001").command == "list.focus");
}


//==============================================================================
/*  A NEWER GO.DOT (namespace draft §78): what a version is, which is newer,
    what of GitHub's answer is believed, what the machine remembers, and the
    ask itself, read from a file a test wrote. */
namespace
{
    std::string releaseReply (const std::string& tag, const std::string& page, const std::string& more = {})
    {
        return "{\"tag_name\": \"" + tag + "\", \"html_url\": \"" + page + "\", \"name\": \"Go.dot\"" + more + "}";
    }
}

TEST_CASE ("updates: a version is three numbers, and newer is the three of them in order")
{
    namespace up = wfg::client::model::updates;

    const auto plain = up::readVersion ("v0.1.10");
    REQUIRE (plain.has_value());
    CHECK (plain->major == 0);
    CHECK (plain->minor == 1);
    CHECK (plain->patch == 10);
    CHECK (up::readVersion ("1.2.3").has_value());
    CHECK (up::versionText (*plain) == "0.1.10");

    //  No beta in a version number (the author, 2026-10-17): anything else is no version.
    for (const auto* refused : { "", "v", "1.2", "1.2.3.4", "v1.2.3-rc.1", "1.0.0beta55", "V1.2.3",
                                 " 1.2.3", "1.2.x", "-1.2.3", "1..3", "1234567.0.0" })
        CHECK_MESSAGE (! up::readVersion (refused).has_value(), refused);

    const auto at = [] (const char* text) { return *up::readVersion (text); };
    CHECK (up::isNewer (at ("0.1.1"), at ("0.1.0")));
    CHECK (up::isNewer (at ("0.1.10"), at ("0.1.9")));      // numbers, not letters
    CHECK (up::isNewer (at ("0.2.0"), at ("0.1.99")));
    CHECK (up::isNewer (at ("1.0.0"), at ("0.99.99")));
    CHECK (! up::isNewer (at ("0.1.0"), at ("0.1.0")));
    CHECK (! up::isNewer (at ("0.1.0"), at ("0.1.1")));
}

TEST_CASE ("updates: GitHub's answer is believed only where it is safe to")
{
    namespace up = wfg::client::model::updates;
    const std::string page = "https://github.com/pob31/go.dot/releases/tag/v0.1.2";

    const auto release = up::readRelease (releaseReply ("v0.1.2", page, ", \"draft\": false, \"prerelease\": false"));
    REQUIRE (release.has_value());
    CHECK (up::versionText (release->version) == "0.1.2");
    CHECK (release->page == page);

    //  A page that is not this project's releases is never offered as a link.
    CHECK (! up::readRelease (releaseReply ("v0.1.2", "https://example.com/pob31/go.dot/releases/tag/v0.1.2")));
    CHECK (! up::readRelease (releaseReply ("v0.1.2", "https://github.com/pob31/go.dot.evil/releases/x")));
    CHECK (! up::readRelease (releaseReply ("v0.1.2", "https://github.com/pob31/WFS-DIY/releases/tag/v0.1.2")));

    //  A tag that is not v and three numbers; a draft; a pre-release.
    CHECK (! up::readRelease (releaseReply ("0.1.2", page)));
    CHECK (! up::readRelease (releaseReply ("v0.1.2-rc.1", page)));
    CHECK (! up::readRelease (releaseReply ("v0.1.2", page, ", \"draft\": true")));
    CHECK (! up::readRelease (releaseReply ("v0.1.2", page, ", \"prerelease\": true")));

    //  Not JSON, not an object, a field missing or of the wrong kind, too large.
    CHECK (! up::readRelease ("Not Found"));
    CHECK (! up::readRelease ("[]"));
    CHECK (! up::readRelease ("{\"html_url\": \"" + page + "\"}"));
    CHECK (! up::readRelease ("{\"tag_name\": 12, \"html_url\": \"" + page + "\"}"));
    CHECK (! up::readRelease (releaseReply ("v0.1.2", page, ", \"body\": \"" + std::string (up::largestReply, 'x') + "\"")));
}

TEST_CASE ("updates: the machine remembers, asks once a day, and a not-now holds until a newer one")
{
    namespace up = wfg::client::model::updates;
    const auto running = *up::readVersion ("0.1.1");
    const std::string page = "https://github.com/pob31/go.dot/releases/tag/v0.1.2";
    const std::int64_t day = up::secondsBetweenAsks;

    //  A machine that has never asked asks; a day later it asks again; the switch off never does.
    up::Memory memory;
    CHECK (memory.askAtLaunch);
    CHECK (up::dueToAsk (memory, 1'000'000));

    up::remember (memory, 1'000'000, up::Release { *up::readVersion ("0.1.2"), page });
    CHECK (! up::dueToAsk (memory, 1'000'000 + day - 1));
    CHECK (up::dueToAsk (memory, 1'000'000 + day));
    CHECK (up::dueToAsk (memory, 999'000));                 // a clock gone back past the last ask

    //  Newer and not said not now to: the mark names it, in words.
    const auto mark = up::markFor (memory, running);
    REQUIRE (mark.has_value());
    CHECK (up::markWords (*mark) == "Go.dot 0.1.2 is out");
    CHECK (! up::markFor (memory, *up::readVersion ("0.1.2")).has_value());     // this is it
    CHECK (! up::markFor (memory, *up::readVersion ("0.2.0")).has_value());     // this is newer still

    //  Not now: gone until a newer one than that is out.
    memory.dismissed = "0.1.2";
    CHECK (! up::markFor (memory, running).has_value());
    up::remember (memory, 1'000'000 + day, up::Release { *up::readVersion ("0.1.3"), page });
    CHECK (up::markFor (memory, running).has_value());

    //  An answer with no release forgets what was found: a release taken down is offered no more.
    up::remember (memory, 1'000'000 + 2 * day, std::nullopt);
    CHECK (memory.found.empty());
    CHECK (! up::markFor (memory, running).has_value());

    //  Written and read back, and the file a newer Go.dot might write still read.
    memory.askAtLaunch = false;
    memory.found = "0.1.4";
    memory.foundPage = page;
    const auto back = up::readMemory (up::writeMemory (memory) + "colour blue\r\nshiny\n");
    CHECK (! back.askAtLaunch);
    CHECK (back.lastAsked == memory.lastAsked);
    CHECK (back.found == "0.1.4");
    CHECK (back.foundPage == page);
    CHECK (back.dismissed == "0.1.2");
    CHECK (! up::dueToAsk (back, back.lastAsked + 10 * day));

    //  A page that is not this project's, read from the file, is not believed, nor its version.
    const auto tampered = up::readMemory ("found 9.9.9\npage https://example.com/x\n");
    CHECK (tampered.found.empty());
    CHECK (tampered.foundPage.empty());

    //  What a check asked from the menu says, whatever it found (ASW).
    CHECK (up::checkedWords (false, std::nullopt, running) == "Could not reach GitHub to look for a newer Go.dot.");
    CHECK (up::checkedWords (true, std::nullopt, running) == "No newer Go.dot than this one, 0.1.1.");
    CHECK (up::checkedWords (true, up::Release { *up::readVersion ("0.1.2"), page }, running)
             == "Go.dot 0.1.2 is out - the Help menu opens its page.");
}

TEST_CASE ("updates: what an ask came back with - a release, none yet, or no answer at all")
{
    namespace up = wfg::client::model::updates;
    const auto reply = releaseReply ("v0.1.2", "https://github.com/pob31/go.dot/releases/tag/v0.1.2");

    const auto found = up::answerFor (200, reply);
    CHECK (found.reached);
    REQUIRE (found.release.has_value());
    CHECK (up::versionText (found.release->version) == "0.1.2");

    //  None published yet: GitHub answered, with nothing in it.
    const auto none = up::answerFor (404, "{\"message\": \"Not Found\"}");
    CHECK (none.reached);
    CHECK (! none.release.has_value());

    //  A reply that is not a release is an answer with no release in it.
    const auto odd = up::answerFor (200, "{\"message\": \"Moved\"}");
    CHECK (odd.reached);
    CHECK (! odd.release.has_value());

    //  No connection, the allowance spent, a server's error, a reply past the cap: no answer at all.
    for (const auto status : { -1, 0, 301, 403, 429, 500, 503 })
        CHECK_MESSAGE (! up::answerFor (status, reply).reached, status);

    CHECK (! up::answerFor (200, reply + std::string (up::largestReply, ' ')).reached);
}

TEST_CASE ("updates: on Linux the answer is a program's - curl's status on its last line, wget's by its exit")
{
    namespace up = wfg::client::model::updates;
    const auto reply = releaseReply ("v0.1.2", "https://github.com/pob31/go.dot/releases/tag/v0.1.2");

    //  curl, `--write-out "\n%{http_code}"`: the body, then the status alone on the last line.
    const auto found = up::answerFromCurl (reply + "\n200");
    CHECK (found.reached);
    REQUIRE (found.release.has_value());
    CHECK (up::versionText (found.release->version) == "0.1.2");

    const auto none = up::answerFromCurl ("{\"message\": \"Not Found\"}\n404");
    CHECK (none.reached);
    CHECK (! none.release.has_value());

    //  A body with lines of its own: only the last is the status.
    CHECK (up::answerFromCurl ("{\n  \"tag_name\": \"v0.1.2\",\n  \"html_url\": "
                               "\"https://github.com/pob31/go.dot/releases/tag/v0.1.2\"\n}\n200").release.has_value());

    //  Never connected (000), the allowance spent, nothing at all, no status line.
    CHECK (! up::answerFromCurl ("\n000").reached);
    CHECK (! up::answerFromCurl (reply + "\n403").reached);
    CHECK (! up::answerFromCurl ("").reached);
    CHECK (! up::answerFromCurl (reply).reached);
    CHECK (! up::answerFromCurl (reply + "\n20").reached);

    //  wget: the body alone, and its exit code says only whether it was a 200.
    CHECK (up::answerFromWget (0, reply).release.has_value());
    CHECK (! up::answerFromWget (8, "{\"message\": \"Not Found\"}").reached);
    CHECK (! up::answerFromWget (4, "").reached);
    CHECK (! up::answerFromWget (255, "").reached);         // not installed: started, said nothing
}

//==============================================================================
//  A CUE REFUSED BY WHAT THE AUDIO WAS BUILT WITH (PRD §3.25) says so, not "missing".
TEST_CASE ("client: a refusal that is not a missing file is said in its own words, with where it is put right")
{
    const auto slot = model::readinessMark ("partial", "no-slot", "media");
    CHECK (slot.icon == model::Icon::missing);
    CHECK (slot.text == "too many slices");
    CHECK (slot.meaning.find ("Apply while stopped") != std::string::npos);

    CHECK (model::readinessMark ("partial", "bad-route", "media").text == "no route");

    const auto built = model::readinessMark ("partial", "not-built", "mic");
    CHECK (built.text == "not loaded");
    CHECK (built.meaning.find ("Load now") != std::string::npos);

    CHECK (model::readinessMark ("partial", "no-input", "mic").text == "no input");
    CHECK (model::readinessMark ("partial", "bad-channel", "mic").text == "no FX rack");
    CHECK (model::readinessMark ("partial", "bad-width", "mic").text == "wrong width");

    //  A missing file is still missing; anything else unknown is not ready, never "missing".
    CHECK (model::readinessMark ("partial", "media-missing", "media").text == "missing");
    const auto other = model::readinessMark ("partial", "no-port", "media");
    CHECK (other.text == "not ready");
    CHECK (other.meaning.find ("Missing") == std::string::npos);
}

//==============================================================================
//  THE FOOT ON A NEW PICK (namespace draft §90, AVH; the author, 2026-10-18).
TEST_CASE ("client: a foot panel the new cue has nothing for falls back to the panel that type was last left on, or shuts")
{
    const auto snapshotOf = [] (std::map<std::string, std::string> rows)
    {
        std::vector<tree::Node> nodes;

        for (auto& [address, value] : rows)
        {
            tree::Node node;
            node.address = address;
            node.values = { osc::Value::string (value) };
            nodes.push_back (std::move (node));
        }

        return tree::TreeSnapshot (0, nullptr, nullptr, std::move (nodes));
    };

    const auto snapshot = snapshotOf ({
        { "/godot/cue/OSC1/kind", "osc" },     { "/godot/cue/OSC1/parent", "LIST" },
        { "/godot/cue/OSC2/kind", "osc" },     { "/godot/cue/OSC2/parent", "LIST" },
        { "/godot/cue/MED1/kind", "media" },   { "/godot/cue/MED1/parent", "LIST" },
        { "/godot/cue/MED2/kind", "media" },   { "/godot/cue/MED2/parent", "LIST" },
        { "/godot/cue/FAD1/kind", "fade" },    { "/godot/cue/FAD1/parent", "LIST" },
        { "/godot/cue/FAD1/target", "MED1" },
        { "/godot/cue/MIC1/kind", "mic" },     { "/godot/cue/MIC1/parent", "LIST" },
        { "/godot/cue/GRP1/kind", "group" },   { "/godot/cue/GRP1/parent", "LIST" },
        { "/godot/cue/MEDG/kind", "media" },   { "/godot/cue/MEDG/parent", "GRP1" },
        { "/godot/cue/MOV1/kind", "video" },   { "/godot/cue/MOV1/source", "movie" },
        { "/godot/cue/PIC1/kind", "video" },   { "/godot/cue/PIC1/source", "picture" },
        { "/godot/cue/PAD1/kind", "media" },   { "/godot/cue/PAD1/parent", "LIST" },
        { "/godot/cue/PAD1/take", "RACK1" },
    });

    using Kind = model::Subject::Kind;

    /*  A PAD ON A LIVE TAKE (namespace draft 181, BUU): its Take panel is
        where a sound's waveform is, so the two follow a pick into each other;
        a mic cue's Take panel does not turn into a waveform. */
    CHECK (model::panelFits (snapshot, Kind::take, "PAD1"));
    CHECK (model::panelFits (snapshot, Kind::take, "MIC1"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::take, "MED1"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::waveform, "PAD1"));
    CHECK (model::panelFits (snapshot, Kind::eq, "PAD1"));
    CHECK (model::footTypeOf (snapshot, "PAD1") == "media:pad");
    CHECK (model::footTypeOf (snapshot, "MED1") == "media");
    CHECK (model::footAfterPick (snapshot, { Kind::waveform, "MED1" }, "PAD1", {}, false)
             == model::Subject { Kind::take, "PAD1" });
    CHECK (model::footAfterPick (snapshot, { Kind::take, "PAD1" }, "MED1", {}, false)
             == model::Subject { Kind::waveform, "MED1" });
    CHECK (model::footAfterPick (snapshot, { Kind::take, "PAD1" }, "MOV1", {}, false)
             == model::Subject { Kind::waveform, "MOV1" });
    CHECK (model::footAfterPick (snapshot, { Kind::take, "PAD1" }, "MIC1", {}, false)
             == model::Subject { Kind::take, "MIC1" });
    CHECK_FALSE (model::footAfterPick (snapshot, { Kind::take, "MIC1" }, "MED1", {}, false).isOpen());
    CHECK (model::footAfterPick (snapshot, { Kind::eq, "MED1" }, "PAD1", {}, false)
             == model::Subject { Kind::eq, "PAD1" });

    //  What fits what.
    CHECK (model::panelFits (snapshot, Kind::waveform, "MED1"));
    CHECK (model::panelFits (snapshot, Kind::waveform, "MOV1"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::waveform, "PIC1"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::messages, "MED1"));
    CHECK (model::panelFits (snapshot, Kind::eq, "FAD1"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::sends, "FAD1"));
    CHECK (model::panelFits (snapshot, Kind::timeline, "GRP1"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::timeline, "MEDG"));     // a group's only (2026-12-01)
    CHECK_FALSE (model::panelFits (snapshot, Kind::timeline, "MED1"));
    CHECK (model::footTypeOf (snapshot, "MOV1") == "video:movie");
    CHECK (model::footTypeOf (snapshot, "PIC1") == "video:picture");

    std::map<std::string, Kind> last;

    //  A panel that fits follows; a timeline does not follow a cue into its group (the author, 2026-12-01).
    CHECK (model::footAfterPick (snapshot, { Kind::waveform, "MED1" }, "MED2", last, false)
             == model::Subject { Kind::waveform, "MED2" });
    CHECK_FALSE (model::footAfterPick (snapshot, { Kind::timeline, "GRP1" }, "MEDG", last, false).isOpen());
    last["media"] = Kind::waveform;
    CHECK (model::footAfterPick (snapshot, { Kind::timeline, "GRP1" }, "MEDG", last, false)
             == model::Subject { Kind::waveform, "MEDG" });
    last["group"] = Kind::timeline;
    CHECK (model::footAfterPick (snapshot, {}, "GRP1", last, true) == model::Subject { Kind::timeline, "GRP1" });
    last.clear();

    //  The author's case: an OSC cue's messages, then a sound - its waveform, the panel sounds were last left on.
    last["media"] = Kind::waveform;
    CHECK (model::footAfterPick (snapshot, { Kind::messages, "OSC1" }, "MED1", last, false)
             == model::Subject { Kind::waveform, "MED1" });

    //  A type never seen, or last shut: shut, for now.
    CHECK_FALSE (model::footAfterPick (snapshot, { Kind::messages, "OSC1" }, "MIC1", last, false).isOpen());
    last["fade:media"] = Kind::none;
    CHECK_FALSE (model::footAfterPick (snapshot, { Kind::messages, "OSC1" }, "FAD1", last, false).isOpen());

    //  Shut for want of a fit, it comes back on the next cue whose type has a panel; shut by a hand, it does not.
    last["osc"] = Kind::messages;
    CHECK (model::footAfterPick (snapshot, {}, "OSC2", last, true) == model::Subject { Kind::messages, "OSC2" });
    CHECK_FALSE (model::footAfterPick (snapshot, {}, "OSC2", last, false).isOpen());

    //  A remembered panel that does not fit this cue - a still's type left on a waveform - is not opened.
    last["video:picture"] = Kind::waveform;
    CHECK_FALSE (model::footAfterPick (snapshot, { Kind::messages, "OSC1" }, "PIC1", last, false).isOpen());
}

//==============================================================================
//  A FADE'S PANELS SHOW WHAT IT CHANGES ON ITS TARGET (namespace draft §94).
TEST_CASE ("client: a fade has its target's panels - a sound's EQ and chain, a picture's place - each with the fade's changes over it (§94)")
{
    const auto snapshotOf = [] (std::map<std::string, std::string> rows)
    {
        std::vector<tree::Node> nodes;

        for (auto& [address, value] : rows)
        {
            tree::Node node;
            node.address = address;
            //  A switch as a switch, so it has answered.
            node.values = { value == "true" || value == "false" ? osc::Value::boolean (value == "true")
                                                                : osc::Value::string (value) };
            nodes.push_back (std::move (node));
        }

        return tree::TreeSnapshot (0, nullptr, nullptr, std::move (nodes));
    };

    const auto snapshot = snapshotOf ({
        { "/godot/plugin/order", "PLG1 PLG2" },
        { "/godot/plugin/PLG1/name", "Reverb" },   { "/godot/plugin/PLG2/name", "Delay" },
        { "/godot/cue/MED1/kind", "media" },       { "/godot/cue/MED1/parent", "LIST" },
        { "/godot/cue/MED1/eqOn", "true" },
        { "/godot/fx/FXD1/cue", "MED1" },          { "/godot/fx/FXD1/plugin", "PLG2" },
        { "/godot/fx/FXD1/enabled", "true" },
        { "/godot/cue/MOV1/kind", "video" },       { "/godot/cue/MOV1/source", "movie" },
        { "/godot/cue/MOV1/opacity", "80" },       { "/godot/cue/MOV1/parent", "LIST" },
        { "/godot/cue/BLR1/kind", "video" },       { "/godot/cue/BLR1/source", "blur" },
        { "/godot/cue/BLR1/blur", "30" },          { "/godot/cue/BLR1/parent", "LIST" },
        { "/godot/cue/FAD1/kind", "fade" },        { "/godot/cue/FAD1/target", "MED1" },
        { "/godot/cue/FAD1/fx", "PLG1/3:0.5 PLG1/0:0.2" },
        { "/godot/cue/FAD1/eq", "eqB1Gain:-3" },   { "/godot/cue/FAD1/parent", "LIST" },
        { "/godot/cue/FAD2/kind", "fade" },        { "/godot/cue/FAD2/target", "MOV1" },
        { "/godot/cue/FAD2/video", "contrast:50 opacity:0 scale:150" },
        { "/godot/cue/FAD2/parent", "LIST" },
        { "/godot/cue/FAD3/kind", "fade" },        { "/godot/cue/FAD3/target", "BLR1" },
        { "/godot/cue/FAD3/video", "blur:100 scale:200" },
        { "/godot/cue/FAD4/kind", "fade" },        { "/godot/cue/FAD4/parent", "LIST" },
        { "/godot/cue/FAD5/kind", "fade" },        { "/godot/cue/FAD5/dca", "DCA1" },
        { "/godot/cue/FIL1/kind", "video" },       { "/godot/cue/FIL1/source", "fill" },
        { "/godot/cue/FIL1/paint", "#FF0000" },    { "/godot/cue/FIL1/parent", "LIST" },
        { "/godot/cue/FAD6/kind", "fade" },        { "/godot/cue/FAD6/target", "FIL1" },
        { "/godot/cue/FAD6/video", "paintBlue:255 paintRed:0 opacity:50" },
    });

    using Kind = model::Subject::Kind;

    //  What each is aimed at, and the panels that follows.
    CHECK (model::fadeAimKind (snapshot, "FAD1") == "media");
    CHECK (model::fadeAimKind (snapshot, "FAD2") == "video");
    CHECK (model::fadeAimKind (snapshot, "FAD4").empty());
    CHECK (model::fadeAimKind (snapshot, "FAD5") == "dca");
    CHECK (model::fadeAimKind (snapshot, "MED1").empty());

    CHECK (model::panelFits (snapshot, Kind::eq, "FAD1"));
    CHECK (model::panelFits (snapshot, Kind::dyn, "FAD1"));
    CHECK (model::panelFits (snapshot, Kind::fx, "FAD1"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::dyn, "FAD2"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::dyn, "FAD5"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::picture, "FAD1"));
    CHECK (model::panelFits (snapshot, Kind::picture, "FAD2"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::eq, "FAD2"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::fx, "FAD2"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::fx, "FAD4"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::eq, "FAD5"));
    CHECK (model::panelFits (snapshot, Kind::fade, "FAD5"));

    /*  ITS SECTIONS (namespace draft §155): a fade on a picture has Geometry
        and, on what is graded, Grading - and no mixer, Geometry holding how
        solid it is; a blur cue has no grade. */
    CHECK (model::panelFits (snapshot, Kind::grade, "FAD2"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::grade, "FAD3"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::grade, "FAD1"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::grade, "MOV1"));
    CHECK_FALSE (model::panelFits (snapshot, Kind::fade, "FAD2"));
    CHECK (model::panelFits (snapshot, Kind::fade, "FAD1"));
    CHECK (model::wordFor (Kind::grade) == "grade");
    CHECK (model::subjectKindFor ("grade") == Kind::grade);

    //  A fade on a picture and a fade on a sound each remember their own last panel (§90).
    CHECK (model::footTypeOf (snapshot, "FAD1") == "fade:media");
    CHECK (model::footTypeOf (snapshot, "FAD2") == "fade:video");

    std::map<std::string, Kind> last { { "fade:video", Kind::picture }, { "fade:media", Kind::fx } };
    CHECK (model::footAfterPick (snapshot, { Kind::fx, "FAD1" }, "FAD2", last, false)
             == model::Subject { Kind::picture, "FAD2" });
    CHECK (model::footAfterPick (snapshot, { Kind::picture, "FAD2" }, "FAD1", last, false)
             == model::Subject { Kind::fx, "FAD1" });

    //  The inspector's buttons, and so the foot's head's, by what the fade is aimed at.
    const auto words = [] (const std::vector<model::Field>& fields)
    {
        std::vector<std::string> out;

        for (const auto& field : fields)
            out.push_back (field.value);

        return out;
    };

    CHECK (words (model::openersFor ("fade", "FAD2", "movie", "video")) == std::vector<std::string> { "picture", "grade", "curve" });
    CHECK (words (model::openersFor ("fade", "FAD3", "blur", "video")) == std::vector<std::string> { "picture", "curve" });
    CHECK (words (model::openersFor ("fade", "FAD1", {}, "aux")) == std::vector<std::string> { "fade", "eq", "dyn", "fx", "curve" });
    CHECK (words (model::openersFor ("fade", "FAD4")) == std::vector<std::string> { "fade", "curve" });

    //  Named as the author named them (§155), the button's word before the comma.
    const auto sound = model::openersFor ("fade", "FAD1", {}, "media");
    CHECK (sound[0].label.rfind ("Sends,", 0) == 0);
    CHECK (sound[3].label.rfind ("FX,", 0) == 0);       // as an audio cue's (2026-12-01)
    const auto still = model::openersFor ("fade", "FAD2", "picture", "video");
    CHECK (still[0].label.rfind ("Geometry,", 0) == 0);
    CHECK (still[1].label.rfind ("Grading,", 0) == 0);

    /*  AND HOW MANY THINGS EACH MOVES: the level by its switch, the EQ's
        band, the two plugin values; the picture's place and how solid apart
        from its grade. */
    CHECK (model::fadeSectionCounts (snapshot, "FAD1") == std::map<std::string, int> { { "eq", 1 }, { "fade", 1 }, { "fx", 2 } });
    CHECK (model::fadeSectionCounts (snapshot, "FAD2") == std::map<std::string, int> { { "grade", 1 }, { "picture", 2 } });
    CHECK (model::fadeSectionCounts (snapshot, "MED1").empty());

    /*  A FILL'S COLOUR IS ITS GRADING (§155): one thing, however many of its
        channels the fade names, drawn where the fade takes it. */
    CHECK (model::panelFits (snapshot, Kind::grade, "FAD6"));
    CHECK (words (model::openersFor ("fade", "FAD6", "fill", "video")) == std::vector<std::string> { "picture", "grade", "curve" });
    CHECK (model::fadeSectionCounts (snapshot, "FAD6") == std::map<std::string, int> { { "grade", 1 }, { "picture", 1 } });

    std::string fillNotice;
    auto fill = model::readFadePicture (snapshot, "FAD6", fillNotice);
    CHECK (fill.paint == "#0000FF");
    fill.fadeSection = "grading";
    CHECK (fill.fadeSectionRows() == std::vector<std::string> { "paintRed", "paintGreen", "paintBlue" });

    /*  THE MIXER ON A PICTURE: no level, which a picture does not read - how
        solid it is and a movie's speed, through the door; a blur cue's blur. */
    const auto movie = model::readFadeMix (snapshot, "FAD2");
    REQUIRE (movie.present);
    CHECK (movie.hasPicture);
    CHECK_FALSE (movie.hasEq);
    REQUIRE (movie.strips.size() == 2u);
    CHECK (movie.strips[0].kind == "picture");
    CHECK (movie.strips[0].door);
    CHECK (movie.strips[0].moved);
    CHECK (movie.strips[0].value == doctest::Approx (0.0));
    CHECK (movie.strips[0].address == "/godot/cue/FAD2/moves/video/opacity");
    CHECK (movie.strips[1].kind == "speed");
    CHECK (movie.strips[1].door);
    CHECK_FALSE (movie.strips[1].moved);
    CHECK (movie.strips[1].value == doctest::Approx (1.0));
    CHECK (movie.strips[1].address == "/godot/cue/FAD2/moves/video/rate");

    const auto blur = model::readFadeMix (snapshot, "FAD3");
    REQUIRE (blur.strips.size() == 2u);
    CHECK_FALSE (blur.strips[0].moved);
    CHECK (blur.strips[0].value == doctest::Approx (100.0));
    CHECK (blur.strips[1].name == "Blur");
    CHECK (blur.strips[1].moved);
    CHECK (blur.strips[1].value == doctest::Approx (100.0));

    /*  THE PICTURE ON A FADE: the target's, the fade's pairs over it - and
        only those its source can be moved by (a blur cue's frame is the
        canvas, and it has no grade); its grade's four numbers since §155. */
    std::string notice;
    const auto picture = model::readFadePicture (snapshot, "FAD2", notice);
    CHECK (picture.cueId == "MOV1");
    CHECK (picture.onFade());
    CHECK (picture.scale == doctest::Approx (150.0));
    CHECK (picture.opacity == doctest::Approx (0.0));
    CHECK (picture.fadeMoves.count ("scale") == 1u);
    CHECK (picture.fadeMoves.count ("contrast") == 1u);
    CHECK (picture.contrast == doctest::Approx (50.0));
    CHECK (picture.fadeRows() == std::vector<std::string> { "opacity", "scale", "offsetX", "offsetY", "rotation", "rate",
                                                            "contrast", "saturation", "gamma", "hue" });
    CHECK (picture.fadeSectionRows() == std::vector<std::string> { "opacity", "scale", "offsetX", "offsetY", "rotation", "rate" });

    const auto blurred = model::readFadePicture (snapshot, "FAD3", notice);
    CHECK (blurred.fadeRows() == std::vector<std::string> { "opacity", "blur" });
    CHECK (blurred.blur == doctest::Approx (100.0));
    CHECK (blurred.scale == doctest::Approx (100.0));
    CHECK (blurred.fadeMoves.count ("scale") == 0u);

    notice.clear();
    CHECK (model::readFadePicture (snapshot, "FAD1", notice).cueId.empty());
    CHECK_FALSE (notice.empty());

    /*  THE CHAIN ON A FADE: its target's own (namespace draft 133) - the
        Delay the target has an insert for - and with it what the fade moves
        on an entry the target has none for, the Reverb, so the move can be
        seen. Each plugin says what the fade moves on it. */
    const auto chain = model::readFadeFx (snapshot, "FAD1");
    REQUIRE (chain.present);
    CHECK (chain.fadeId == "FAD1");
    REQUIRE (chain.strips.size() == 2u);
    CHECK (chain.strips[0].name == "Delay");
    CHECK (model::fadeMoveWords (chain.strips[0]) == "moves nothing");
    CHECK (chain.strips[1].name == "Reverb");
    CHECK (chain.strips[1].fadeMoves == std::vector<std::string> { "parameter 1", "parameter 4" });
    CHECK (model::fadeMoveWords (chain.strips[1]) == "moves 2 values: parameter 1, parameter 4");
    CHECK_FALSE (model::readFadeFx (snapshot, "FAD2").present);
    CHECK_FALSE (model::readFadeFx (snapshot, "FAD5").present);

    //  And the foot reads each on the fade: its Geometry, and its Grading.
    const auto footPicture = model::readFoot (snapshot, { Kind::picture, "FAD2" }, {});
    CHECK (footPicture.picture.onFade());
    CHECK (footPicture.picture.fadeSection == "geometry");
    CHECK (footPicture.notice.empty());

    const auto footGrade = model::readFoot (snapshot, { Kind::grade, "FAD2" }, {});
    CHECK (footGrade.picture.onFade());
    CHECK (footGrade.picture.fadeSection == "grading");
    CHECK (footGrade.picture.fadeSectionRows() == std::vector<std::string> { "contrast", "saturation", "gamma", "hue" });
    CHECK (footGrade.notice.empty());

    const auto footChain = model::readFoot (snapshot, { Kind::fx, "FAD1" }, {});
    CHECK (footChain.fx.fadeId == "FAD1");
    CHECK (footChain.eq.fadeId == "FAD1");
    CHECK (footChain.eq.fadeMoves.count ("eqB1Gain") == 1u);
}

TEST_CASE ("client: a fade on a picture greys the level it does not read, and one on a sound the pairs it does not (§94)")
{
    Rig rig;

    const auto media = rig.document.createCue ("7K2QM9X4", 0, "media", "Rain");
    REQUIRE (media.ok);
    const auto movie = rig.document.createCue ("7K2QM9X4", 1, "video", "Clip");
    REQUIRE (movie.ok);
    const auto fade = rig.document.createCue ("7K2QM9X4", 2, "fade", "Away");
    REQUIRE (fade.ok);

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade.id + "/target", movie.id).ok);

    const auto onPicture = model::inspect (*rig.publish (1), fade.id);
    REQUIRE (rowIn (onPicture, "level") != nullptr);
    CHECK_FALSE (rowIn (onPicture, "level")->applies);
    CHECK_FALSE (rowIn (onPicture, "levelOn")->applies);
    REQUIRE (rowIn (onPicture, "video") != nullptr);
    CHECK (rowIn (onPicture, "video")->applies);
    CHECK (rowIn (onPicture, "curve")->applies);

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade.id + "/target", media.id).ok);
    rig.parameters.markStale();

    const auto onSound = model::inspect (*rig.publish (2), fade.id);
    CHECK (rowIn (onSound, "level")->applies);
    CHECK_FALSE (rowIn (onSound, "video")->applies);
}

TEST_CASE ("client: cues copied name their show on the clipboard, and a paste reads it back with the files they play (§92)")
{
    /*  The author, 2026-10-19, chose that cues pasted from another show bring
        the files this show would not find. The window copying names its show
        on the fragment; the window pasting reads the show and the names. */
    const std::string fragment = "<Fragment>\n"
                                 "  <Media id=\"AAAAAAA1\" file=\"Danse en Ch\xC5\x93ur + C10.wav\" name=\"One\">\n"
                                 "    <Send id=\"AAAAAAA2\" bus=\"BBBBBBB1\" level=\"-2\"/>\n"
                                 "  </Media>\n"
                                 "  <Group id=\"AAAAAAA3\" name=\"Scene\">\n"
                                 "    <Video id=\"AAAAAAA4\" file=\"sub/Movie &amp; more.mov\" source=\"movie\"/>\n"
                                 "    <Media id=\"AAAAAAA5\" file=\"Danse en Ch\xC5\x93ur + C10.wav\"/>\n"
                                 "    <Memo id=\"AAAAAAA6\" notes=\"profile=&quot;x&quot;\"/>\n"
                                 "  </Group>\n"
                                 "</Fragment>\n";

    //  No show named yet: none read back.
    CHECK (model::fragmentSource (fragment).empty());

    const std::string folder = "D:\\Shows\\Tour \"2026\" & co";
    const auto named = model::fragmentFrom (fragment, folder);

    CHECK (named.rfind ("<Fragment from=\"", 0) == 0);
    CHECK (model::fragmentSource (named) == folder);

    //  Named once: a second naming leaves it as it was.
    CHECK (model::fragmentFrom (named, "E:\\Other") == named);

    //  The files, once each, in order, unescaped - a `file` and nothing else.
    CHECK (model::mediaNamesIn (named) == std::vector<std::string> { "Danse en Ch\xC5\x93ur + C10.wav", "sub/Movie & more.mov" });

    //  Not a fragment: left alone, and nothing read from it.
    CHECK (model::fragmentFrom ("hello", folder) == "hello");
    CHECK (model::fragmentSource ("<FragmentX from=\"x\">").empty());
    CHECK (model::mediaNamesIn ("<Fragmentary file=\"x.wav\"/>").empty());

    //  A numeric entity in a name reads as the character it stands for.
    CHECK (model::mediaNamesIn ("<Fragment><Media id=\"A\" file=\"caf&#233;.wav\"/></Fragment>")
           == std::vector<std::string> { "caf\xC3\xA9.wav" });
}

TEST_CASE ("file menu shows: Open recent names a show by its folder, and Close other shows names them (§106)")
{
    //  A show by its folder, a .wfg as its folder, either separator, a trailing one too.
    CHECK (model::showName ("D:\\Shows\\Tuesday") == "Tuesday");
    CHECK (model::showName ("/Users/po/Shows/Tuesday/") == "Tuesday");
    CHECK (model::showName ("/Users/po/Shows/Tuesday/Tuesday.WFG") == "Tuesday");

    //  Two of one name each say the folder they are in; the others say only their name.
    CHECK (model::recentShowLines ({ "D:\\Avignon\\Hamlet", "D:\\Shows\\Tuesday", "/Volumes/Lyon/Hamlet" })
           == std::vector<std::string> { "Hamlet - Avignon", "Tuesday", "Hamlet - Lyon" });
    CHECK (model::recentShowLines ({}).empty());

    //  "and" before the last; a Go.dot that does not say which show is counted.
    CHECK (model::otherShowsNamed ({ "D:\\Shows\\Tuesday" }) == "Tuesday");
    CHECK (model::otherShowsNamed ({ "D:\\A", "D:\\B", "D:\\C" }) == "A, B and C");
    CHECK (model::otherShowsNamed ({ "D:\\A", "" }) == "A and another show");
    CHECK (model::otherShowsNamed ({ "", "" }) == "2 shows");
    CHECK (model::otherShowsNamed ({ "" }) == "a show");
}

TEST_CASE ("column widths: kept on this computer, one line a column, a line that does not read passed over (§98)")
{
    /*  The author, 2026-10-20: the OSC tables' columns dragged, "local and not
        saved with the show" - a file in Go.dot's own folder, never the document. */
    model::ColumnWidths widths;
    CHECK_FALSE (widths.of ("osc.address").has_value());

    widths.keep ("osc.address", 260);
    widths.keep ("osc.value", 90);
    CHECK (widths.of ("osc.address") == 260);
    CHECK (widths.written() == "osc.address 260\nosc.value 90\n");

    //  Read back as written.
    const auto again = model::ColumnWidths::read (widths.written());
    CHECK (again.of ("osc.address") == 260);
    CHECK (again.of ("osc.value") == 90);

    //  Nought forgets: the column is its own again.
    widths.keep ("osc.value", 0);
    CHECK_FALSE (widths.of ("osc.value").has_value());
    CHECK (widths.written() == "osc.address 260\n");

    //  Kept within bounds, whatever is asked or read.
    widths.keep ("osc.address", 1);
    CHECK (widths.of ("osc.address") == model::ColumnWidths::least);
    widths.keep ("osc.address", 99999);
    CHECK (widths.of ("osc.address") == model::ColumnWidths::most);

    //  Lines that do not read: a missing width, words after it, a sign, a fraction, a huge number, CRLF.
    const auto read = model::ColumnWidths::read ("osc.address\nosc.value 80 wide\na -5\nb 1.5\nc 99999999\n"
                                                 "osc-grid.channel 120\r\n\n  osc-grid.parameter   200  \n");
    CHECK_FALSE (read.of ("osc.address").has_value());
    CHECK_FALSE (read.of ("osc.value").has_value());
    CHECK_FALSE (read.of ("a").has_value());
    CHECK_FALSE (read.of ("b").has_value());
    CHECK_FALSE (read.of ("c").has_value());
    CHECK (read.of ("osc-grid.channel") == 120);
    CHECK (read.of ("osc-grid.parameter") == 200);
}

//==============================================================================
/*  WHERE A RANGE ENDS, IN THE WINDOW (namespace draft §99, AXQ-AXU): the bar and
    the table draw each end as it plays; a number that reaches the end of what
    the cue plays is sent as the end, with the number, as one record; and the
    refusals that are not a missing file say their own cause. */
TEST_CASE ("client: a range's end is drawn as it plays, sent as the end when it reaches it, and its refusals said apart (§99)")
{
    //  Drawn as it plays.
    std::vector<model::RangeRow> rows { { "A", "", 0.0, 5.0 }, { "B", "", 6.0, 12.0 }, { "C", "", 13.0, 14.0 },
                                        { "D", "", 21.0, 22.0 } };
    rows[2].toEnd = true;
    model::endsAsPlayed (rows, 20.0);
    CHECK (rows[0].out == doctest::Approx (5.0));
    CHECK (rows[1].out == doctest::Approx (12.0));
    CHECK (rows[2].out == doctest::Approx (20.0));
    CHECK (rows[3].out == doctest::Approx (22.0));     // begins past the end: left, and marked

    auto unknown = rows;
    model::endsAsPlayed (unknown, 0.0);
    CHECK (unknown == rows);

    //  Sent as the end.
    std::vector<tree::Node> nodes;
    const auto put = [&nodes] (const char* address, osc::Value value)
    {
        tree::Node node;
        node.address = address;
        node.values = { std::move (value) };
        nodes.push_back (std::move (node));
    };

    put ("/godot/cue/CUE1/duration", osc::Value::float64 (162.2465));
    put ("/godot/range/RNG1/cue", osc::Value::string ("CUE1"));
    std::sort (nodes.begin(), nodes.end(), [] (const tree::Node& a, const tree::Node& b) { return a.address < b.address; });
    const tree::TreeSnapshot snapshot (0, nullptr, nullptr, std::move (nodes));

    const auto atEnd = model::rangeEndWrites (snapshot, "/godot/range/RNG1/out", "162.2465");
    REQUIRE (atEnd.size() == 2u);
    CHECK (atEnd[0] == std::pair<std::string, std::string> { "/godot/range/RNG1/out", "162.2465" });
    CHECK (atEnd[1] == std::pair<std::string, std::string> { "/godot/range/RNG1/toEnd", "true" });

    CHECK (model::rangeEndWrites (snapshot, "/godot/range/RNG1/out", "162.2460").size() == 2u);   // within a millisecond
    CHECK (model::rangeEndWrites (snapshot, "/godot/range/RNG1/out", "170").size() == 2u);        // past it
    CHECK (model::rangeEndWrites (snapshot, "/godot/range/RNG1/out", "100").empty());             // a number
    CHECK (model::rangeEndWrites (snapshot, "/godot/range/RNG1/in", "162.2465").empty());         // not an end
    CHECK (model::rangeEndWrites (snapshot, "/godot/cue/CUE1/level", "0").empty());

    CHECK (model::reachesItsEnd (snapshot, "CUE1", 162.2465));
    CHECK_FALSE (model::reachesItsEnd (snapshot, "CUE1", 160.0));
    CHECK_FALSE (model::reachesItsEnd (snapshot, "NOCUE001", 10.0));     // a length not known is never the end

    //  The gesture says so, the identifier left for the engine to draw.
    const auto made = gesture::createRange ("CUE1", 0.0, 162.2465, true);
    REQUIRE (made.args.size() == 5u);
    CHECK (made.args[3].getString().empty());
    CHECK (made.args[4].getBool());
    CHECK (gesture::createRange ("CUE1", 0.0, 10.0).args.size() == 3u);

    //  Refusals said apart from a missing file.
    const auto notAudio = model::readinessMark ("partial", "not-audio", "media");
    CHECK (notAudio.text == "not audio");
    CHECK (notAudio.meaning.find ("Missing") == std::string::npos);

    const auto outside = model::readinessMark ("partial", "range-outside", "media");
    CHECK (outside.text == "outside the file");
    CHECK (outside.meaning.find ("begins at or past the end") != std::string::npos);
}

//==============================================================================
/*  TIMES IN SECONDS OR AS A CLOCK (namespace draft §151, BKM; the author,
    2026-11-28: "Could times be either in seconds or in hours, minutes and
    seconds (toggle in the show parameters)", his picks: the hours only past an
    hour, tenths kept). */
namespace
{
    //  The format is the process's: put back as every other case expects it.
    struct SecondsAfter
    {
        ~SecondsAfter() { model::setShownTimeFormat (model::TimeFormat::seconds); }
    };
}

TEST_CASE ("client: a time is written in seconds or as a clock, the hours only past an hour, and typed either way")
{
    SecondsAfter after;

    CHECK (model::tenthsReading (83.46) == "83.5");
    CHECK (model::tenthsReading (-0.4) == "-0.4");
    CHECK (model::clockTime (83.46) == "1:23.5");
    CHECK (model::clockTime (5.0) == "0:05.0");
    CHECK (model::clockTime (59.96) == "1:00.0");          // rounded once: never 0:60.0
    CHECK (model::clockTime (3599.96) == "1:00:00.0");
    CHECK (model::clockTime (3723.5) == "1:02:03.5");
    CHECK (model::clockTime (-4.0) == "-0:04.0");
    CHECK (model::clockTime (64.25, 3, true) == "1:04.25");
    CHECK (model::clockTime (7.0, 3, true) == "0:07");

    model::setShownTimeFormat (model::TimeFormat::seconds);
    CHECK (model::readingTime (83.5) == "83.5");
    CHECK (model::shownNumber (83.5, "s") == "83.5");
    CHECK (model::timeText (187.4) == "3:07.4");           // the range table's own look, as it was

    model::setShownTimeFormat (model::TimeFormat::clock);
    CHECK (model::readingTime (83.5) == "1:23.5");
    CHECK (model::shownNumber (83.5, "s") == "1:23.5");
    CHECK (model::shownNumber (83.5, "dB") == "83.5");     // a level is no time
    CHECK (model::writtenNumber (83.5, "s") == "83.5");    // and what is written is the seconds
    CHECK (model::timeText (7.4) == "0:07.4");
    CHECK (model::tenthsOfSeconds (12.34) == "0:12.3");

    //  Typed either way, whatever is shown.
    CHECK (model::typedTime ("83.5") == doctest::Approx (83.5));
    CHECK (model::typedTime ("83,5") == doctest::Approx (83.5));
    CHECK (model::typedTime (" 1:23.5 ") == doctest::Approx (83.5));
    CHECK (model::typedTime ("1:02:03.5") == doctest::Approx (3723.5));
    CHECK (model::typedTime ("90:00") == doctest::Approx (5400.0));
    CHECK_FALSE (model::typedTime ("1:75").has_value());
    CHECK_FALSE (model::typedTime ("1.5:20").has_value());
    CHECK_FALSE (model::typedTime ("1:2:3:4").has_value());
    CHECK_FALSE (model::typedTime ("-3").has_value());
    CHECK_FALSE (model::typedTime ("soon").has_value());
    CHECK_FALSE (model::typedTime ("").has_value());
    CHECK (model::timeFrom ("1:02:03") == doctest::Approx (3723.0));

    //  With its units (§151, BKQ; the author's own example).
    CHECK (model::typedTime ("1h34m3s1") == doctest::Approx (5643.1));
    CHECK (model::clockTime (*model::typedTime ("1h34m3s1")) == "1:34:03.1");
    CHECK (model::typedTime ("2m30") == doctest::Approx (150.0));
    CHECK (model::typedTime ("1h30") == doctest::Approx (5400.0));
    CHECK (model::typedTime ("90s") == doctest::Approx (90.0));
    CHECK (model::typedTime ("3.1s") == doctest::Approx (3.1));
    CHECK (model::typedTime ("1H 5M 2,5S") == doctest::Approx (3902.5));
    CHECK (model::typedTime ("4m") == doctest::Approx (240.0));
    CHECK (model::typedAsClock ("2m30"));
    CHECK_FALSE (model::typedAsClock ("83.5"));
    CHECK (model::typedAsClock ("2,5"));                   // a decimal comma, written as 2.5
    CHECK (*model::typedTime ("2,5") == doctest::Approx (2.5));
    CHECK_FALSE (model::typedTime ("3s1m").has_value());   // out of order
    CHECK_FALSE (model::typedTime ("1m75s").has_value());  // a slip
    CHECK_FALSE (model::typedTime ("1h2h").has_value());
    CHECK_FALSE (model::typedTime ("3.5s1").has_value());  // two fractions
    CHECK_FALSE (model::typedTime ("1x").has_value());
    CHECK_FALSE (model::typedTime ("m").has_value());
}

TEST_CASE ("client: the cue list's times follow the show's format, and nought stays blank where it was")
{
    SecondsAfter after;
    Rig rig;
    const std::string list = "7K2QM9X4";

    const auto memo = rig.document.createCue (list, 0, "memo", "Note", {}, { { "preWait", "83.5" }, { "postWait", "3725.25" } });
    REQUIRE (memo.ok);

    const auto rowOf = [&rig, &list] (std::int64_t tick, const std::string& id)
    {
        rig.parameters.markStale();
        model::ShowModel show;
        show.refresh (*rig.publish (tick), list);
        const auto at = show.indexOf (id);
        REQUIRE (at >= 0);
        return show.rows()[static_cast<std::size_t> (at)];
    };

    auto row = rowOf (1, memo.id);
    CHECK_FALSE (model::clockShown());
    CHECK (row.preWait == "83.5");
    CHECK (row.postWait == "3725.3");

    REQUIRE (rig.document.setAttribute ("/godot/list/timeFormat", "clock").ok);
    row = rowOf (2, memo.id);
    CHECK (model::clockShown());
    CHECK (row.preWait == "1:23.5");
    CHECK (row.postWait == "1:02:05.3");

    REQUIRE (rig.document.setAttribute ("/godot/list/timeFormat", "seconds").ok);
    row = rowOf (3, memo.id);
    CHECK_FALSE (model::clockShown());
    CHECK (row.preWait == "83.5");

    //  Saved with the show: a word the row does not take is refused.
    CHECK_FALSE (rig.document.setAttribute ("/godot/list/timeFormat", "minutes").ok);
}

TEST_CASE ("client: a fader's role menu offers the show's bindings and a new one, and the writes tell the binding (§162)")
{
    Rig rig;
    const auto desk = declareADesk (rig);
    const auto strips = model::readStrips (*rig.publish (1));
    const auto dcas = model::readDcas (*rig.publish (1));
    const auto sampler = *stripIn (strips, desk.mcuStrips[0]);
    const std::vector<model::BindingChoice> bindings { { "BNDSTR01", "Binding: Console master" } };

    auto choices = model::roleChoices (sampler, dcas, bindings);
    REQUIRE (choices.size() == 5u);
    CHECK (choices[3].role == "binding");
    CHECK (choices[3].binding == "BNDSTR01");
    CHECK (choices[3].label == "Binding: Console master");
    CHECK (choices[4].makes);

    //  Chosen: the role, the binding, and the binding told its control is a fader - one step.
    const auto slot = "/godot/slot/" + sampler.id + "/";
    CHECK (model::roleWrites (sampler, choices[3])
           == Writes { { slot + "role", "binding" }, { slot + "binding", "BNDSTR01" },
                       { "/godot/binding/BNDSTR01/source", "strip" } });
    CHECK (model::roleWrites (sampler, choices[4]).empty());

    //  Bound: that item is now, and the cell says it; a pad is offered no binding.
    auto bound = sampler;
    bound.role = "binding";
    bound.binding = "BNDSTR01";
    CHECK (model::roleWords (bound, dcas, bindings) == "Binding: Console master");
    CHECK (model::roleWrites (bound, model::roleChoices (bound, dcas, bindings)[0])
           == Writes { { slot + "role", "sampler" }, { slot + "binding", "" } });

    auto pad = sampler;
    pad.endpoint = "gate";
    for (const auto& choice : model::roleChoices (pad, dcas, bindings))
        CHECK (choice.role != "binding");
}

//==============================================================================
//  A sound trigger in the window (namespace draft §168, ST.5)
namespace
{
    const model::Field* soundRow (const model::Inspection& inspection, const std::string& heading,
                                  const std::string& name)
    {
        for (const auto& block : inspection.blocks)
            if (block.heading == heading)
                for (const auto& field : block.fields)
                    if (field.name == name)
                        return &field;

        return nullptr;
    }

    const model::Block* blockNamed (const model::Inspection& inspection, const std::string& heading)
    {
        for (const auto& block : inspection.blocks)
            if (block.heading == heading)
                return &block;

        return nullptr;
    }
}

TEST_CASE ("client: a trigger's rows - a sound's source, start and reset after its kind, every other kind's greyed (§168)")
{
    Rig rig { "sound-trigger" };

    //  A MIDI trigger beside the bundle's sound ones, for the other way round.
    const auto s = [] (const char* text) { return osc::Value::string (text); };
    REQUIRE (rig.apply (1, "cli", "trigger.create", { s ("SND00003"), s ("midi"), s ("MDTRG001") }).rejected == 0);

    const auto snapshot = rig.publish (2);
    REQUIRE (snapshot->find ("/godot/trigger/MDTRG001/kind") != nullptr);

    const auto sound = model::inspectTrigger (*snapshot, "SND00021");
    REQUIRE (sound.blocks.size() == 1u);
    CHECK (sound.kind == "trigger");
    CHECK (sound.cueName == "SND00003");

    //  Its kind and whether it is on, then what it listens to and its two levels, in that order.
    const auto rows = namesUnder (sound, "trigger");
    REQUIRE (rows.size() >= 5u);
    CHECK (std::vector<std::string> (rows.begin(), rows.begin() + 5)
             == std::vector<std::string> { "kind", "enabled", "source", "startLevel", "resetLevel" });

    //  In words: mine, owed the author's.
    CHECK (rowIn (sound, "source")->label == "listens to");
    CHECK (rowIn (sound, "startLevel")->label == "presses above");
    CHECK (rowIn (sound, "resetLevel")->label == "ready again below");

    //  What it listens to is a menu: nothing first, then the inputs, auxes and outputs by name.
    const auto* source = rowIn (sound, "source");
    CHECK (source->control == model::Control::soundSource);
    CHECK (source->value == "SND00031");
    REQUIRE_FALSE (source->choices.empty());
    CHECK (source->choices.front() == std::pair<std::string, std::string> { "", "nothing" });

    const auto offers = [source] (const std::string& id, const std::string& words)
    {
        return std::find (source->choices.begin(), source->choices.end(),
                          std::pair<std::string, std::string> { id, words }) != source->choices.end();
    };

    CHECK (offers ("SND00031", "Hits \xc2\xb7 input"));
    CHECK (offers ("SND00032", "Pedal \xc2\xb7 input"));
    CHECK (offers ("SND00011", "Left \xc2\xb7 output"));
    CHECK (offers ("SND00012", "Right \xc2\xb7 output"));

    //  A sound's rows mean something; every other kind's are greyed, never hidden.
    for (const auto* name : { "kind", "enabled", "source", "startLevel", "resetLevel" })
    {
        INFO ("row " << name);
        CHECK (appliesIn (sound, name));
    }

    for (const auto* name : { "address", "value", "port", "channel", "type", "number", "data", "compare", "at",
                              "key", "surface", "button" })
    {
        INFO ("row " << name);
        CHECK_FALSE (appliesIn (sound, name));
    }

    //  The meter is the engine's reading, behind the fold.
    CHECK (std::any_of (sound.details.begin(), sound.details.end(),
                        [] (const model::Field& field) { return field.name == "meter"; }));

    //  And the other way round: a note's rows apply, a sound's are greyed.
    const auto midi = model::inspectTrigger (*snapshot, "MDTRG001");

    for (const auto* name : { "port", "channel", "type", "number", "data", "compare" })
    {
        INFO ("row " << name);
        CHECK (appliesIn (midi, name));
    }

    for (const auto* name : { "source", "startLevel", "resetLevel", "address", "at", "key" })
    {
        INFO ("row " << name);
        CHECK_FALSE (appliesIn (midi, name));
    }

    //  A source the show has not got is kept in the menu, and said to be gone.
    REQUIRE (rig.apply (3, "cli", "node.set", { s ("/godot/trigger/SND00021/source"), s ("ZZZZZZZZ") }).rejected == 0);
    const auto gone = model::inspectTrigger (*rig.publish (4), "SND00021");
    REQUIRE (rowIn (gone, "source") != nullptr);
    CHECK (std::find (rowIn (gone, "source")->choices.begin(), rowIn (gone, "source")->choices.end(),
                      std::pair<std::string, std::string> { "ZZZZZZZZ", "ZZZZZZZZ \xc2\xb7 not in this show: silent" })
             != rowIn (gone, "source")->choices.end());

    //  Nothing for a trigger that is not there.
    CHECK (model::inspectTrigger (*snapshot, "NNNNNNNN").empty());
}

TEST_CASE ("client: a cue's sound drawer - its trigger's rows and its meter on a member, the menu alone on one with none (§168)")
{
    Rig rig { "sound-trigger" };

    const auto s = [] (const char* text) { return osc::Value::string (text); };

    //  A third member with no sound trigger, and a memo off any bank.
    REQUIRE (rig.apply (1, "cli", "cue.create", { s ("SND00002"), osc::Value::int32 (2), s ("media"), s ("Clap"),
                                                  s ("SND00005") }).rejected == 0);
    REQUIRE (rig.apply (2, "cli", "cue.create", { s ("SND00001"), osc::Value::int32 (1), s ("memo"), s ("Note"),
                                                  s ("SND00006") }).rejected == 0);

    const auto snapshot = rig.publish (3);
    REQUIRE (snapshot->find ("/godot/cue/SND00005/kind") != nullptr);
    REQUIRE (snapshot->find ("/godot/cue/SND00006/kind") != nullptr);

    const auto index = model::indexObjects (*snapshot);
    REQUIRE (index.soundTriggers.size() == 2u);

    CHECK (model::onABank (*snapshot, "SND00003"));
    CHECK (model::onABank (*snapshot, "SND00005"));
    CHECK_FALSE (model::onABank (*snapshot, "SND00006"));
    CHECK_FALSE (model::onABank (*snapshot, "SND00002"));

    //  A member with a sound trigger: whether it listens, to what, its two levels, then the meter.
    auto hit = model::inspect (*snapshot, "SND00003");
    model::addSoundLines (hit, *snapshot, index);

    const auto* drawer = blockNamed (hit, "sound trigger");
    REQUIRE (drawer != nullptr);
    CHECK_FALSE (drawer->shut);
    CHECK (namesUnder (hit, "sound trigger")
             == std::vector<std::string> { "enabled", "source", "startLevel", "resetLevel", "meter" });
    CHECK (soundRow (hit, "sound trigger", "enabled")->label == "listening");
    CHECK (soundRow (hit, "sound trigger", "source")->address == "/godot/trigger/SND00021/source");
    CHECK (soundRow (hit, "sound trigger", "startLevel")->value == "-20");
    CHECK (soundRow (hit, "sound trigger", "resetLevel")->value == "-30");

    const auto* meter = soundRow (hit, "sound trigger", "meter");
    REQUIRE (meter != nullptr);
    CHECK (meter->control == model::Control::levelMeter);
    CHECK (meter->address == "/godot/trigger/SND00021/meter");
    CHECK (meter->value == "-120");
    CHECK_FALSE (meter->writable);

    //  The member with none: the menu alone, shut, and a choice there makes the trigger.
    auto clap = model::inspect (*snapshot, "SND00005");
    model::addSoundLines (clap, *snapshot, index);

    const auto* door = blockNamed (clap, "sound trigger");
    REQUIRE (door != nullptr);
    CHECK (door->shut);
    REQUIRE (door->fields.size() == 1u);
    CHECK (door->fields[0].control == model::Control::soundSource);
    CHECK (door->fields[0].address.empty());
    CHECK (door->fields[0].choices.front().second == "nothing");

    //  A cue off any bank with none gets nothing; several cues picked get nothing.
    auto note = model::inspect (*snapshot, "SND00006");
    model::addSoundLines (note, *snapshot, index);
    CHECK (blockNamed (note, "sound trigger") == nullptr);

    auto several = model::inspectMany (*snapshot, { "SND00003", "SND00004" }, "SND00003");
    model::addSoundLines (several, *snapshot, index);
    CHECK (blockNamed (several, "sound trigger") == nullptr);

    //  Its drawer's icon is a trigger's.
    CHECK (model::iconForDrawer ("sound trigger", "media", {}) == model::Icon::trigger);
    CHECK (model::iconForDrawer ("sound trigger 2", "media", {}) == model::Icon::trigger);

    //  What the window sends is the engine's command, and the trigger arrives listening to the source.
    const auto made = gesture::createSoundTrigger ("SND00005", "SND00032");
    CHECK (made.command == "trigger.create");
    REQUIRE (rig.engine.submit (made.origin, made.command, made.args));
    rig.engine.processTick (4);
    rig.parameters.markStale();

    const auto after = rig.publish (5);
    const auto again = model::indexObjects (*after);
    const auto found = std::find_if (again.soundTriggers.begin(), again.soundTriggers.end(),
                                     [] (const model::ObjectIndex::Heard& heard) { return heard.cue == "SND00005"; });
    REQUIRE (found != again.soundTriggers.end());
    CHECK (found->source == "SND00032");
}

TEST_CASE ("client: what is wrong with a sound trigger is said in words on its drawer and on its cue's row (§168)")
{
    Rig rig { "sound-trigger" };

    const auto s = [] (const char* text) { return osc::Value::string (text); };

    //  The hit's trigger listens to nothing, the held one's reset is above its start, and a memo off any bank has one.
    REQUIRE (rig.apply (1, "cli", "node.set", { s ("/godot/trigger/SND00021/source"), s ("") }).rejected == 0);
    REQUIRE (rig.apply (2, "cli", "node.set", { s ("/godot/trigger/SND00022/resetLevel"), s ("-10") }).rejected == 0);
    REQUIRE (rig.apply (3, "cli", "cue.create", { s ("SND00001"), osc::Value::int32 (1), s ("memo"), s ("Note"),
                                                  s ("SND00006") }).rejected == 0);
    REQUIRE (rig.apply (4, "cli", "trigger.create", { s ("SND00006"), s ("sound"), s ("SNDTRG09"),
                                                      s ("source"), s ("SND00031") }).rejected == 0);

    const auto snapshot = rig.publish (5);
    REQUIRE (snapshot->find ("/godot/trigger/SNDTRG09/kind") != nullptr);

    const auto index = model::indexObjects (*snapshot);

    const auto problemsOf = [&index] (const std::string& trigger)
    {
        std::vector<std::string> words;

        for (const auto& heard : index.soundTriggers)
            if (heard.id == trigger)
                for (const auto& problem : heard.problems)
                    words.push_back (problem.word);

        return words;
    };

    CHECK (problemsOf ("SND00021") == std::vector<std::string> { "hears nothing" });
    CHECK (problemsOf ("SND00022") == std::vector<std::string> { "reset above start" });
    CHECK (problemsOf ("SNDTRG09") == std::vector<std::string> { "no bank" });

    //  On its drawer: the words, each sentence in the tooltip.
    auto hit = model::inspect (*snapshot, "SND00003");
    model::addSoundLines (hit, *snapshot, index);

    const auto* said = soundRow (hit, "sound trigger", "problem");
    REQUIRE (said != nullptr);
    CHECK (said->value == "hears nothing");
    CHECK (said->description.rfind ("Hears nothing: its sound trigger listens to nothing", 0) == 0);
    CHECK_FALSE (said->writable);

    //  The memo is off any bank and has one: its drawer is drawn, so the trigger can be seen and taken away.
    auto note = model::inspect (*snapshot, "SND00006");
    model::addSoundLines (note, *snapshot, index);
    REQUIRE (soundRow (note, "sound trigger", "problem") != nullptr);
    CHECK (soundRow (note, "sound trigger", "problem")->value == "no bank");

    //  On the cue's row: the word, and the engine's sentence.
    model::ShowModel show;
    REQUIRE (show.refresh (*snapshot, "SND00001"));

    const auto needs = model::needsOf (*snapshot, show.rows(), index);
    const auto problems = model::fileProblems (*snapshot, needs);
    const auto marks = model::cueProblems (needs, problems);

    const auto markOf = [&marks] (const std::string& cue)
    {
        const auto found = marks.find (cue);
        return found == marks.end() ? model::Mark {} : found->second;
    };

    CHECK (markOf ("SND00003").text == "hears nothing");
    CHECK (markOf ("SND00004").text == "reset above start");
    CHECK (markOf ("SND00004").meaning.find ("reset level of -10 dB is above the start level") != std::string::npos);
    CHECK (markOf ("SND00006").text == "no bank");
    CHECK (markOf ("SND00006").meaning.rfind ("No bank: its cue is no member or pool of a sampler group", 0) == 0);

    //  Each said once in the warnings by page, as the files' are.
    CHECK (std::count_if (problems.begin(), problems.end(),
                          [] (const model::Problem& problem) { return problem.key == "sound:SND00021:source"; }) == 1);
}

//==============================================================================
TEST_CASE ("client: the cue list's right-click offers what the cue under the hand can be made to do (§175)")
{
    /*  The author, 2026-12-20: a group's type, a preload, fades and stops, the
        file, Hap, loop and repeat, on the list's right-click. What is offered
        is decided with no window (model/RowMenu.h), so it is asserted here:
        each line where it fits, none where the engine would refuse it, and
        only what is not an edit under the lock. */
    Rig rig;
    const std::map<std::string, double> lengths { { "rain.wav", 8.0 } };
    rig.parameters.setMediaDurations (&lengths);

    const std::string list = "7K2QM9X4";

    const auto make = [&rig] (const std::string& parent, int index, const char* kind, const char* name,
                              const char* id, const doc::ShowDocument::Attributes& born = {})
    {
        REQUIRE (rig.document.createCue (parent, index, kind, name, id, born).ok);
    };

    //  A scene: a sound, an OSC cue, a MIDI cue, and a group of one sound inside it.
    make (list, 0, "group", "Scene", "SCENE001");
    make ("SCENE001", 0, "media", "Rain", "RAAN0001", { { "file", "rain.wav" } });
    make ("SCENE001", 1, "osc", "Desk", "DESK0001");
    make ("SCENE001", 2, "midi", "Scene 4", "MDDD0001");
    make ("SCENE001", 3, "group", "Bed", "BEDD0001");
    make ("BEDD0001", 0, "media", "Wind", "WAND0001");

    //  And at the top of the list, a memo and a movie.
    make (list, 1, "memo", "Note", "NTTE0001");
    make (list, 2, "video", "Clip", "CCCP0001", { { "source", "movie" }, { "file", "clip.mp4" } });

    auto snapshot = rig.publish (1);
    model::ShowModel show;
    REQUIRE (show.refresh (*snapshot, list));

    using Line = model::RowMenuLine;

    const auto menu = [&] (const std::string& clicked, std::vector<std::string> picked = {},
                           model::RowMenuFacts facts = {})
    {
        return model::rowMenu (*snapshot, show.rows(), clicked, picked, facts);
    };

    const auto find = [] (const std::vector<Line>& lines, const std::string& starts) -> const Line*
    {
        for (const auto& line : lines)
            if (line.kind == Line::Kind::item && line.text.rfind (starts, 0) == 0)
                return &line;

        return nullptr;
    };

    const auto under = [] (const std::vector<Line>& lines, const std::string& title)
    {
        std::vector<std::string> labels;

        for (const auto& line : lines)
            if (line.kind == Line::Kind::item && line.under == title)
                labels.push_back (line.text.substr (0, line.text.find (" \xe2\x80\x94")));

        return labels;
    };

    const auto send = [&rig] (std::int64_t tick, const Event& event)
    {
        rig.document.beginTransaction (event.command, tick, event.origin, event.args);
        return rig.apply (tick, event.origin, event.command, event.args).applied == 1;
    };

    using Labels = std::vector<std::string>;

    //----------------------------------------------------------------------
    //  A GROUP'S TYPE: what it holds decides what it may become.
    {
        //  A scene with an OSC cue in it is no bank and no time group.
        const auto lines = menu ("SCENE001");
        CHECK (under (lines, "Group type") == Labels { "Timeline group", "Sequential group, on GO",
                                                       "Sequential group, automatic", "Shuffle group" });

        const auto* now = find (lines, "Sequential group, on GO");
        REQUIRE (now != nullptr);
        CHECK (now->ticked);
        CHECK (now->act == model::RowAct::groupType);
        CHECK_FALSE (find (lines, "Timeline group")->ticked);

        //  One that holds a sound and nothing else may be either.
        CHECK (under (menu ("BEDD0001"), "Group type").size() == model::groupChoices().size());

        //  A sound is offered no type.
        CHECK (under (menu ("RAAN0001"), "Group type").empty());
    }

    //  The line clicked is one write, and the engine takes it; the tick follows.
    {
        const auto& types = model::groupChoices();
        const auto shuffle = std::find_if (types.begin(), types.end(),
                                           [] (const model::Choice& c) { return c.label == "Shuffle group"; });
        const auto automatic = std::find_if (types.begin(), types.end(),
                                             [] (const model::Choice& c) { return c.label == "Sequential group, automatic"; });
        REQUIRE (shuffle != types.end());
        REQUIRE (automatic != types.end());

        REQUIRE (send (2, gesture::setNodes (model::groupTypeWrites ({ "SCENE001", "BEDD0001" }, *shuffle))));
        snapshot = rig.publish (3);
        CHECK (model::text (*snapshot, "/godot/cue/SCENE001/selection") == "shuffle");
        CHECK (model::text (*snapshot, "/godot/cue/BEDD0001/advance") == "auto");
        CHECK (find (menu ("SCENE001", { "SCENE001", "BEDD0001" }), "Shuffle group")->ticked);
        CHECK (find (menu ("SCENE001", { "SCENE001", "BEDD0001" }), "Shuffle group")->cues
                 == std::vector<std::string> { "SCENE001", "BEDD0001" });

        //  A shuffle made an automatic sequence plays in order again.
        REQUIRE (send (4, gesture::setNodes (model::groupTypeWrites ({ "SCENE001" }, *automatic))));
        snapshot = rig.publish (5);
        CHECK (model::text (*snapshot, "/godot/cue/SCENE001/selection") == "sequential");
        CHECK (find (menu ("SCENE001"), "Sequential group, automatic")->ticked);
        CHECK_FALSE (find (menu ("SCENE001"), "Shuffle group")->ticked);

        //  One Undo takes the type back whole.
        REQUIRE (rig.apply (6, "window", "undo", {}).applied == 1);
        snapshot = rig.publish (7);
        CHECK (model::text (*snapshot, "/godot/cue/SCENE001/selection") == "shuffle");
        CHECK (model::groupTypeOf ("sequence", "auto", "shuffle")
                 == static_cast<int> (std::distance (types.begin(), shuffle)));
        CHECK (model::groupTypeOf ("pool", "", "") == -1);
    }

    //----------------------------------------------------------------------
    //  A SOUND IN A GROUP: its file, its loop, its preload, a fade and a stop.
    {
        const auto lines = menu ("RAAN0001");

        CHECK (find (lines, "Change its sound file") != nullptr);
        CHECK (find (lines, "Show its file in its folder") != nullptr);
        CHECK (find (menu ("WAND0001"), "Choose its sound file") != nullptr);
        CHECK (find (menu ("WAND0001"), "Show its file") == nullptr);

        const auto* loop = find (lines, "Loop for ever");
        REQUIRE (loop != nullptr);
        CHECK_FALSE (loop->ticked);
        CHECK (loop->argument == "0");
        CHECK (find (lines, "Repeats") != nullptr);

        const auto* preload = find (lines, "Preload in the header of Scene");
        REQUIRE (preload != nullptr);
        CHECK (preload->argument == "SCENE001");
        CHECK_FALSE (preload->ticked);
        CHECK (find (lines, "Move into the header of Scene") != nullptr);
        CHECK (find (lines, "Move into the footer of Scene") != nullptr);

        //  Aimed at it: the two fades, the stop, and no line that is a group's.
        const auto aimed = under (lines, "New cue aimed at it");
        REQUIRE (aimed.size() >= 3);
        CHECK (aimed[0] == "Fade");
        CHECK (aimed[1] == "Fade out and stop");
        CHECK (aimed[2] == "Stop");
        CHECK (std::find (aimed.begin(), aimed.end(), "Advance") != aimed.end());
        CHECK (std::find (aimed.begin(), aimed.end(), "Stop after this round") == aimed.end());
        CHECK (std::find (aimed.begin(), aimed.end(), "Rec") == aimed.end());

        //  A group is offered its own two stops, and no advance.
        const auto ofGroup = under (menu ("SCENE001"), "New cue aimed at it");
        CHECK (std::find (ofGroup.begin(), ofGroup.end(), "Stop after this round") != ofGroup.end());
        CHECK (std::find (ofGroup.begin(), ofGroup.end(), "Advance") == ofGroup.end());

        CHECK (find (lines, "Disable") != nullptr);
        CHECK (find (lines, "Delete") != nullptr);
        CHECK (find (lines, "Flag") == nullptr);        // the window's words, when it gives them
    }

    //  Two groups deep, the nearer header first; the mark set is the line ticked, and clicked again it goes.
    {
        const auto lines = menu ("WAND0001");
        std::vector<std::string> headers;

        for (const auto& line : lines)
            if (line.act == model::RowAct::preload)
                headers.push_back (line.argument);

        CHECK (headers == std::vector<std::string> { "BEDD0001", "SCENE001" });

        REQUIRE (send (8, gesture::setNode ("/godot/cue/WAND0001/preset", "SCENE001")));
        snapshot = rig.publish (9);
        REQUIRE (show.refresh (*snapshot, list));

        const auto again = menu ("WAND0001");
        const auto* marked = find (again, "Preload in the header of Scene");
        REQUIRE (marked != nullptr);
        CHECK (marked->ticked);
        CHECK (marked->argument.empty());
        CHECK_FALSE (find (menu ("WAND0001"), "Preload in the header of Bed")->ticked);

        //  Picked with a sound one group up, only the group round both is offered, for both.
        const auto both = menu ("WAND0001", { "WAND0001", "RAAN0001" });
        CHECK (find (both, "Preload in the header of Bed") == nullptr);
        REQUIRE (find (both, "Preload in the header of Scene") != nullptr);
        CHECK (find (both, "Preload in the header of Scene")->cues == std::vector<std::string> { "WAND0001", "RAAN0001" });
        CHECK_FALSE (find (both, "Preload in the header of Scene")->ticked);
    }

    //----------------------------------------------------------------------
    //  WHAT A HEADER CAN GET READY: an OSC cue is marked, a MIDI cue can only be moved there.
    {
        CHECK (find (menu ("DESK0001"), "Preload in the header of Scene") != nullptr);

        const auto midi = menu ("MDDD0001");
        CHECK (find (midi, "Preload") == nullptr);
        CHECK (find (midi, "Move into the header of Scene") != nullptr);
        CHECK (find (midi, "Loop for ever") == nullptr);
        CHECK (find (midi, "Change its") == nullptr);

        //  No fade for a cue with no level; a stop all the same.
        const auto aimed = under (midi, "New cue aimed at it");
        CHECK (std::find (aimed.begin(), aimed.end(), "Fade") == aimed.end());
        CHECK (std::find (aimed.begin(), aimed.end(), "Stop") != aimed.end());

        //  A memo at the top of the list: nothing to preload, nothing to aim at.
        const auto memo = menu ("NTTE0001");
        CHECK (find (memo, "Preload") == nullptr);
        CHECK (find (memo, "Move into the header") == nullptr);
        CHECK (under (memo, "New cue aimed at it").empty());
        CHECK (find (memo, "Disable") != nullptr);
    }

    //----------------------------------------------------------------------
    //  SEVERAL PICKED: the verbs count them, and the picked cues go in a new group.
    {
        const auto lines = menu ("RAAN0001", { "RAAN0001", "DESK0001", "MDDD0001" });

        CHECK (find (lines, "Disable the 3 picked cues") != nullptr);
        CHECK (find (lines, "Delete the 3 picked cues") != nullptr);
        CHECK (find (lines, "Disable the 3 picked cues")->cues.size() == 3);

        //  Not every one a sound: no bank and no time group round them.
        CHECK (under (lines, "Put in a new group") == Labels { "Timeline group", "Sequential group, on GO",
                                                               "Sequential group, automatic", "Shuffle group" });
        CHECK (find (lines, "Timeline group")->act == model::RowAct::wrap);

        //  The loop is the sounds' alone.
        CHECK (find (lines, "Loop for ever")->cues == std::vector<std::string> { "RAAN0001" });

        //  The row under the hand is among them, whatever the caller said.
        CHECK (find (menu ("RAAN0001", {}), "Disable")->cues == std::vector<std::string> { "RAAN0001" });
    }

    //----------------------------------------------------------------------
    //  A MOVIE: converted where it plays as a preview and FFmpeg is there.
    {
        CHECK (under (menu ("CCCP0001"), "Convert to Hap").empty());
        CHECK (find (menu ("CCCP0001"), "Change its movie") != nullptr);

        model::RowMenuFacts preview;
        preview.preview = true;
        preview.ffmpeg = true;

        const auto offered = menu ("CCCP0001", {}, preview);
        CHECK (under (offered, "Convert to Hap").size() == 6);
        CHECK (find (offered, "The whole file, as Hap Q")->argument == "whole hapq");
        CHECK (find (offered, "The part the cues use, as Hap, fast")->argument == "used hapfast");

        //  No FFmpeg: a sentence, and nothing to click.
        preview.ffmpeg = false;
        const auto without = menu ("CCCP0001", {}, preview);
        CHECK (under (without, "Convert to Hap").empty());
        CHECK (std::any_of (without.begin(), without.end(), [] (const Line& line)
                            { return line.kind == Line::Kind::note && line.text.find ("FFmpeg") != std::string::npos; }));

        //  Being converted: the one line that stops it.
        preview.converting = true;
        const auto running = menu ("CCCP0001", {}, preview);
        CHECK (find (running, "Stop its conversion to Hap") != nullptr);
        CHECK (under (running, "Convert to Hap").empty());
    }

    //----------------------------------------------------------------------
    //  UNDER THE LOCK: nothing that edits. The file's folder, and the flag.
    {
        model::RowMenuFacts locked;
        locked.editable = false;
        locked.flagWords = "Flag the picked cue";

        const auto lines = menu ("RAAN0001", {}, locked);
        std::vector<model::RowAct> acts;

        for (const auto& line : lines)
            if (line.kind == Line::Kind::item)
                acts.push_back (line.act);

        CHECK (acts == std::vector<model::RowAct> { model::RowAct::revealFile, model::RowAct::flag });
        CHECK (menu ("SCENE001", {}, locked).size() == 1);
    }

    //  Not a cue of the list: nothing.
    CHECK (menu ("NOSUCH00").empty());

    //----------------------------------------------------------------------
    //  THE LOOP: the whole of a sound with no slice, the one slice of a sound that has one.
    {
        //  No slice: one over the whole of it, to its length; nothing written beside.
        const auto whole = model::loopPlan (*snapshot, { "RAAN0001" }, 0);
        CHECK (whole.writes.empty());
        REQUIRE (whole.whole.size() == 1);
        CHECK (whole.whole.front().cue == "RAAN0001");
        CHECK (whole.whole.front().in == doctest::Approx (0.0));
        CHECK (whole.whole.front().out == doctest::Approx (8.0));
        CHECK (whole.said == "Rain loops for ever");

        //  Once through is what it plays already.
        const auto once = model::loopPlan (*snapshot, { "RAAN0001" }, 1);
        CHECK (once.writes.empty());
        CHECK (once.whole.empty());

        //  A length not known is said, and nothing is made.
        const auto unknown = model::loopPlan (*snapshot, { "WAND0001" }, 0);
        CHECK (unknown.whole.empty());
        CHECK (unknown.said == "Wind: its length is not known yet");

        //  The engine takes it as one step: the slice, to the end, for ever.
        const auto made = gesture::createLoopedRange ("RAAN0001", whole.whole.front().in, whole.whole.front().out, 0);
        REQUIRE (send (10, made));
        snapshot = rig.publish (11);

        auto ranges = model::readRanges (*snapshot, "RAAN0001");
        REQUIRE (ranges.size() == 1);
        CHECK (ranges.front().loops == 0);
        CHECK (ranges.front().toEnd);

        //  Now the line is ticked, and clicked it is once through - a write to that slice.
        const auto looping = menu ("RAAN0001");
        const auto* loop = find (looping, "Loop for ever");
        REQUIRE (loop != nullptr);
        CHECK (loop->ticked);
        CHECK (loop->argument == "1");

        const auto back = model::loopPlan (*snapshot, { "RAAN0001" }, 1);
        CHECK (back.whole.empty());
        CHECK (back.writes == std::vector<std::pair<std::string, std::string>> {
                   { "/godot/range/" + ranges.front().id + "/loops", "1" } });
        CHECK (back.said == "Rain plays once through");

        const auto thrice = model::loopPlan (*snapshot, { "RAAN0001" }, 3);
        CHECK (thrice.said == "Rain plays 3 times");
        REQUIRE (send (12, gesture::setNodes (thrice.writes)));
        snapshot = rig.publish (13);
        CHECK (find (menu ("RAAN0001"), "Repeats")->ticked);
        CHECK (find (menu ("RAAN0001"), "Repeats")->text.find ("3 now") != std::string::npos);

        //  Several slices: a sentence in place of the lines, and the plan leaves it alone.
        REQUIRE (rig.document.createRange ("RAAN0001", 1.0, 2.0).ok);
        rig.parameters.markStale();
        snapshot = rig.publish (14);

        const auto sliced = menu ("RAAN0001");
        CHECK (find (sliced, "Loop for ever") == nullptr);
        CHECK (std::any_of (sliced.begin(), sliced.end(), [] (const Line& line)
                            { return line.kind == Line::Kind::note && line.text.find ("2 slices") != std::string::npos; }));

        const auto left = model::loopPlan (*snapshot, { "RAAN0001" }, 0);
        CHECK (left.writes.empty());
        CHECK (left.whole.empty());
        CHECK (left.said.find ("Rain has several slices and is left as it is") == 0);
    }

    //  Every aimed line is one the engine makes, born with what the line says and its target.
    auto tick = std::int64_t { 20 };

    for (const auto& line : model::aimedChoices())
    {
        CHECK (line.aimed);

        auto born = line.settings;
        born.emplace_back ("target", "RAAN0001");

        const auto event = gesture::createCue (list, 0, line.kind, "", born);
        CAPTURE (line.label);
        REQUIRE (send (tick++, event));

        const auto after = rig.publish (tick++);
        CHECK (model::text (*after, "/godot/cue/"
                              + model::createdAt (model::text (*after, "/godot/list/" + list + "/order"), 0)
                              + "/target") == "RAAN0001");
    }
}

TEST_CASE ("client: the right-click's DCA submenu - (none) then each DCA, ticked where every picked cue answers to it (§175, BUD)")
{
    /*  The author, 2026-12-20, after trying the right-click: "We could also
        have the DCA selection for the relevant cues." A sound, a mic, a
        picture and a group answer to a DCA; a fade's `dca` is what it moves,
        and a memo has none. */
    Rig rig;
    const std::string list = "7K2QM9X4";

    REQUIRE (rig.document.createCue (list, 0, "media", "Rain", "RAAN0001").ok);
    REQUIRE (rig.document.createCue (list, 1, "media", "Wind", "WAND0001").ok);
    REQUIRE (rig.document.createCue (list, 2, "fade", "Out", "FADE0001").ok);
    REQUIRE (rig.document.createCue (list, 3, "memo", "Note", "NTTE0001").ok);
    REQUIRE (rig.document.createCue (list, 4, "group", "Scene", "SCENE001").ok);

    using Line = model::RowMenuLine;

    const auto dcaLines = [] (const std::vector<Line>& lines)
    {
        std::vector<Line> out;

        for (const auto& line : lines)
            if (line.under == "DCA")
                out.push_back (line);

        return out;
    };

    model::ShowModel show;
    auto snapshot = rig.publish (1);
    REQUIRE (show.refresh (*snapshot, list));

    //  No DCA declared: (none), ticked, and the sentence saying where one is made.
    {
        const auto lines = dcaLines (model::rowMenu (*snapshot, show.rows(), "RAAN0001", {}, {}));
        REQUIRE (lines.size() == 2u);
        CHECK (lines[0].text == "(none)");
        CHECK (lines[0].ticked);
        CHECK (lines[1].kind == Line::Kind::note);
        CHECK (lines[1].text.find ("ADD DCA") != std::string::npos);
    }

    REQUIRE (rig.document.createDca ("Ambiences", "DZZZ0001").ok);
    REQUIRE (rig.document.createDca ("Band", "DAAA0001").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (2);

    //  Declared: (none) and each by its whole name, in the show's order, keyed by identifier.
    {
        const auto lines = dcaLines (model::rowMenu (*snapshot, show.rows(), "RAAN0001", {}, {}));
        REQUIRE (lines.size() == 3u);
        CHECK (lines[0].text == "(none)");
        CHECK (lines[1].text == "Ambiences");
        CHECK (lines[1].argument == "DZZZ0001");
        CHECK (lines[1].act == model::RowAct::dca);
        CHECK (lines[2].text == "Band");
    }

    //  Offered for a group too; not for a fade nor a memo, nor under the lock.
    CHECK (dcaLines (model::rowMenu (*snapshot, show.rows(), "SCENE001", {}, {})).size() == 3u);
    CHECK (dcaLines (model::rowMenu (*snapshot, show.rows(), "FADE0001", {}, {})).empty());
    CHECK (dcaLines (model::rowMenu (*snapshot, show.rows(), "NTTE0001", {}, {})).empty());

    model::RowMenuFacts locked;
    locked.editable = false;
    CHECK (dcaLines (model::rowMenu (*snapshot, show.rows(), "RAAN0001", {}, locked)).empty());

    //  Several picked: the line is for the ones a DCA trims, and the engine takes it as one write.
    const auto picked = std::vector<std::string> { "RAAN0001", "WAND0001", "FADE0001" };
    const auto band = dcaLines (model::rowMenu (*snapshot, show.rows(), "RAAN0001", picked, {}))[2];
    CHECK (band.cues == std::vector<std::string> { "RAAN0001", "WAND0001" });

    std::vector<std::pair<std::string, std::string>> writes;

    for (const auto& cue : band.cues)
        writes.emplace_back ("/godot/cue/" + cue + "/dca", band.argument);

    const auto event = gesture::setNodes (writes);
    REQUIRE (rig.apply (3, event.origin, event.command, event.args).applied == 1);
    snapshot = rig.publish (4);

    CHECK (model::text (*snapshot, "/godot/cue/WAND0001/dca") == "DAAA0001");

    //  Both on Band: its line ticked, (none) not. One of them alone off: neither ticked.
    {
        const auto lines = dcaLines (model::rowMenu (*snapshot, show.rows(), "RAAN0001", picked, {}));
        CHECK_FALSE (lines[0].ticked);
        CHECK (lines[2].ticked);
    }

    REQUIRE (rig.document.setAttribute ("/godot/cue/WAND0001/dca", "").ok);
    rig.parameters.markStale();
    snapshot = rig.publish (5);

    {
        const auto lines = dcaLines (model::rowMenu (*snapshot, show.rows(), "RAAN0001", picked, {}));
        CHECK_FALSE (lines[0].ticked);
        CHECK_FALSE (lines[2].ticked);
    }
}

//==============================================================================
/*  WHAT THE AUDIT OF 2026-12-26 FOUND IN THE WINDOW'S MODELS (namespace draft §198). */
TEST_CASE ("client: a sound played backwards counts from its end, elapsed up and remaining down (audit 2026-12-26, B160)")
{
    model::RunRow row;
    row.kind = "media";
    row.state = "playing";
    row.file = "bed.wav";
    row.position = "40.0";
    row.seconds = 40.0;
    row.playFrom = 0.0;
    row.playTo = 45.0;
    row.rate = -1.0;

    REQUIRE (row.elapsedSeconds().has_value());
    REQUIRE (row.remainingSeconds().has_value());
    CHECK (*row.elapsedSeconds() == doctest::Approx (5.0));
    CHECK (*row.remainingSeconds() == doctest::Approx (40.0));
}

TEST_CASE ("client: a run says what it did without, and a cue that worked says nothing (audit 2026-12-26, B170)")
{
    CHECK (model::runWarningWords ("not-sent") == "not sent: sending is off");
    CHECK (model::runWarningWords ("no-channel") == "without its rack channel");
    CHECK (model::runWarningWords ({}).empty());
    CHECK (model::runWarningWords ("revoked").empty());
}

TEST_CASE ("client: a number typed with a comma is the number (audit 2026-12-26, B154, B163)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));
    REQUIRE (model::typedNumber ("-3,5").has_value());
    CHECK (*model::typedNumber ("-3,5") == doctest::Approx (-3.5));
    CHECK (*model::typedNumber (" 0.25 ") == doctest::Approx (0.25));
    CHECK_FALSE (model::typedNumber ("1,2,3").has_value());
    CHECK_FALSE (model::typedNumber ("three").has_value());
    CHECK (model::withPoint ("Rain, then wind") == "Rain, then wind");
}

TEST_CASE ("client: a cue inside a folded group is found by its number (audit 2026-12-26, B165)")
{
    Rig rig;
    rig.apply (1, "window", "cue.create", { osc::Value::string ("7K2QM9X4"), osc::Value::int32 (0),
                                            osc::Value::string ("group"), osc::Value::string ("Scene"),
                                            osc::Value::string ("GRPF0001") });
    rig.apply (2, "window", "cue.create", { osc::Value::string ("GRPF0001"), osc::Value::int32 (0),
                                            osc::Value::string ("memo"), osc::Value::string ("Inside"),
                                            osc::Value::string ("MEMF0001") });
    REQUIRE (rig.document.setAttribute ("/godot/cue/MEMF0001/number", "12").ok);
    rig.parameters.markStale();

    const auto names = model::namesOfList (*rig.publish (3), "7K2QM9X4");
    CHECK (model::resolveCueRef ("12", names) == "MEMF0001");
    CHECK (model::resolveCueRef ("Inside", names) == "MEMF0001");
}

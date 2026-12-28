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

/*  THE SURFACE BRIDGE, BYTES IN AND BYTES OUT, WITH NO HARDWARE (namespace
    draft §16.6).

    What a Mackie surface's hands send becomes commands - coalesced, touched
    before written, from the origin `surface:<id>` - and what the tree says
    becomes motor moves, scribble strips, LEDs, rings and colour, stepped,
    diffed and rate-limited. A recording sink stands where the MIDI sender
    would, so every case runs on a machine with no MIDI interface, which every
    CI runner is.

    THE TREE IS THE REAL ONE wherever it can be: a show document, the
    parameter tree and the live door a trim is written through, so the
    addresses the bridge reads are the ones the engine publishes. Two rigs go
    further - a sampler bank armed on a fake audio side, for the cases that
    need a cue on a strip - and one case writes its snapshot by hand, because
    a run's timbre needs an analysed file the unit suite does not have.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/client/model/Fader.h>
#include <wfg/client/model/Text.h>
#include <wfg/engine/Engine.h>
#include <wfg/engine/command/Event.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/DcaTable.h>
#include <wfg/engine/cue/LiveRows.h>
#include <wfg/engine/cue/LaneCommands.h>
#include <wfg/engine/cue/LaneTable.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/Schema.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/midi/MidiSink.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/surface/FaderCurve.h>
#include <wfg/engine/surface/McuCodec.h>
#include <wfg/engine/audio/EqColours.h>
#include <wfg/engine/surface/SurfaceBridge.h>
#include <wfg/engine/surface/DcaColour.h>
#include <wfg/engine/surface/DcaKnob.h>
#include <wfg/engine/video/DcaOpacity.h>
#include <wfg/engine/surface/SurfaceCommands.h>
#include <wfg/engine/surface/SurfacePages.h>
#include <wfg/engine/surface/SurfaceProfile.h>
#include <wfg/engine/surface/SurfaceTable.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/Node.h>
#include <wfg/engine/tree/ParameterTree.h>
#include <wfg/engine/tree/Touches.h>
#include <wfg/engine/tree/TreeCommands.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace wfg;

namespace
{
    /** The sink as a notebook: what was sent, to which port, in order. */
    struct RecordingSink final : midi::MidiSink
    {
        struct Message
        {
            std::string port;
            midi::Bytes bytes;
        };

        std::string send (const std::string& port, const midi::Bytes& bytes) override
        {
            sent.push_back ({ port, bytes });
            return {};
        }

        std::vector<Message> sent;
    };

    bool near (double a, double b) { return std::abs (a - b) < 1.0e-9; }

    /** A port with a device behind it, rx and tx on. */
    surface::PortState plugged (const std::string& name)
    {
        surface::PortState port;
        port.bound = true;
        port.rx = true;
        port.tx = true;
        port.name = name;
        return port;
    }

    std::vector<midi::Bytes> sentOn (const RecordingSink& sink, const std::string& port)
    {
        std::vector<midi::Bytes> out;

        for (const auto& message : sink.sent)
            if (message.port == port)
                out.push_back (message.bytes);

        return out;
    }

    std::vector<midi::Bytes> sysexOf (const RecordingSink& sink)
    {
        std::vector<midi::Bytes> out;

        for (const auto& message : sink.sent)
            if (! message.bytes.empty() && message.bytes.front() == 0xf0)
                out.push_back (message.bytes);

        return out;
    }

    bool contains (const std::vector<midi::Bytes>& messages, const midi::Bytes& wanted)
    {
        return std::find (messages.begin(), messages.end(), wanted) != messages.end();
    }

    /** The positions one motor fader was sent, in order. */
    std::vector<int> motorMoves (const RecordingSink& sink, const std::string& port, int element)
    {
        std::vector<int> out;

        for (const auto& message : sink.sent)
            if (message.port == port && message.bytes.size() == 3 && message.bytes[0] == 0xe0 + element)
                out.push_back (message.bytes[1] | (message.bytes[2] << 7));

        return out;
    }

    /** The D700 colour messages one RGB element was sent: channels 2, 3 and 4 at its note. */
    std::vector<midi::Bytes> colourOf (const RecordingSink& sink, const std::string& port, int note)
    {
        std::vector<midi::Bytes> out;

        for (const auto& message : sink.sent)
            if (message.port == port && message.bytes.size() == 3 && message.bytes[1] == note
                && (message.bytes[0] == 0x91 || message.bytes[0] == 0x92 || message.bytes[0] == 0x93))
                out.push_back (message.bytes);

        return out;
    }

    std::vector<Event> named (const std::vector<Event>& events, const std::string& command)
    {
        std::vector<Event> out;

        for (const auto& event : events)
            if (event.command == command)
                out.push_back (event);

        return out;
    }

    bool is (const std::optional<surface::Rgb>& colour, int red, int green, int blue)
    {
        return colour.has_value() && colour->red == red && colour->green == green && colour->blue == blue;
    }

    //==========================================================================
    /*  A SHOW WITH SURFACES AND DCAS, AND NO RUNNER: the real document, the
        real tree, the live door a trim goes through and the touch table. A
        dca strip's target is its DCA's trim, which needs nothing playing. */
    struct Desk
    {
        Desk()
        {
            engine.log().openInMemory ({});
            doc::registerDocumentCommands (engine.commands(), document, {},
                                           cue::liveWriteFor (runs, dcas, document));
            tree::registerTreeCommands (engine.commands(), touches);

            parameters.setDcas (&dcas);
            parameters.setSurfaces (&table);
        }

        /** A surface in the show, its strips kept in `strips` by its identifier. */
        std::string makeSurface (const std::string& profile, const std::string& name)
        {
            std::vector<std::string> made;
            const auto result = document.createSurface (profile, name, {}, {}, made);
            REQUIRE (result.ok);

            //  A D700 here is the desk: its master section and the extension of its second bank (§172).
            if (profile == "d700")
            {
                std::vector<std::string> more;
                REQUIRE (document.extendSurface (result.id, {}, {}, more).ok);
                made.insert (made.end(), more.begin(), more.end());
            }

            strips[result.id] = made;
            return result.id;
        }

        std::string makeDca (const std::string& name)
        {
            const auto result = document.createDca (name);
            REQUIRE (result.ok);
            return result.id;
        }

        void set (const std::string& address, const std::string& text)
        {
            REQUIRE_MESSAGE (document.setAttribute (address, text).ok, address << " = " << text);
        }

        /** A strip pinned to a DCA: the fader rides the DCA's trim. */
        void pin (const std::string& stripId, const std::string& dcaId)
        {
            set ("/godot/slot/" + stripId + "/role", "dca");
            set ("/godot/slot/" + stripId + "/dca", dcaId);
        }

        /** A write from somebody other than the surface, applied on the next tick. */
        void write (const std::string& address, double value, const std::string& from = "window")
        {
            REQUIRE (engine.submit (from, "node.set", { osc::Value::string (address),
                                                        osc::Value::float64 (value) }));
        }

        surface::SurfaceSpec spec (const std::string& surfaceId, const std::string& profile,
                                   std::vector<std::string> ports)
        {
            surface::SurfaceSpec made;
            made.id = surfaceId;
            made.profile = profile;
            made.ports = std::move (ports);
            made.strips = strips[surfaceId];
            return made;
        }

        bool declare (std::vector<surface::SurfaceSpec> specs,
                      std::map<std::string, surface::PortState> ports)
        {
            return bridge.declare (std::move (specs),
                                   [ports] (const std::string& portId)
                                   {
                                       const auto found = ports.find (portId);
                                       return found != ports.end() ? found->second : surface::PortState {};
                                   });
        }

        /*  One tick as serve runs it: the bridge's hook, the drain, the
            publish, and the bridge's after-tick. */
        void tickOnce()
        {
            tableMoved = bridge.beforeTick (submit, tick);
            engine.processTick (tick);
            parameters.markStale();
            snapshot = parameters.publish (tick, state);
            bridge.afterTick (snapshot, touches, tick);
            ++tick;
        }

        void ticks (int count)
        {
            for (int n = 0; n < count; ++n)
                tickOnce();
        }

        /** Bytes from a surface's port, which the bridge must own. */
        void arrive (const std::string& port, midi::Bytes bytes)
        {
            REQUIRE (bridge.arrived (port, bytes));
        }

        std::string published (const std::string& address)
        {
            REQUIRE (snapshot != nullptr);
            return client::model::text (*snapshot, address);
        }

        void clear()
        {
            sink.sent.clear();
            submitted.clear();
        }

        RecordingSink sink;
        surface::SurfaceTable table;
        surface::SurfaceBridge bridge { sink, table };

        /*  What the bridge submitted, and whether it reaches the engine: off,
            a case sees what was asked without an engine that has no Runner
            refusing a `strip.press` it has never heard of. */
        std::vector<Event> submitted;
        bool forward = true;

        surface::SurfaceBridge::Submit submit = [this] (Event event)
        {
            submitted.push_back (event);
            return forward ? engine.submit (std::move (event)) : true;
        };

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::DcaTable dcas;
        tree::TouchTable touches;
        tree::MountTable mounts;
        tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
        tree::EngineState state;
        std::shared_ptr<const tree::TreeSnapshot> snapshot;
        std::map<std::string, std::vector<std::string>> strips;
        std::int64_t tick = 1;
        bool tableMoved = false;
    };

    //==========================================================================
    /*  An audio side whose arms land when the test says - SamplerTests' fake,
        which is all a strip needs to hold a run. */
    struct FakePlayer final : cue::Player
    {
        int trackCount() const override                      { return tracks; }
        std::int64_t samplesElapsed() const override         { return 0; }
        int blockSize() const override                       { return 128; }
        int channelsPerTrack() const override                { return 2; }
        int slotCount() const override                       { return 1; }
        int sampleRate() const override                      { return 48000; }

        void requestArm (const cue::ArmRequest& request) override { arms.push_back (request); }

        bool launchAtSample (int, int, std::int64_t) override    { return true; }
        bool stop (int) override                                { return true; }
        bool stopAtSample (int, int, std::int64_t) override    { return true; }
        void setLevelDb (int, double) override                  {}
        void setRouting (int, const std::vector<cue::Coefficient>&) override {}
        bool isPlaying (int) const override                     { return false; }
        bool isArmReady (int track) const override              { return ready.count (track) > 0; }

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

        int tracks = 8;
        std::vector<cue::ArmRequest> arms;
        std::set<int> ready;
    };

    /*  A SAMPLER BANK OF TWO ON ONE SURFACE, armed by GO: each member on a
        strip, holding a run, so a strip has a cue - its name, its colour, its
        `pressure` - and a target, `/godot/run/<id>/trim`. */
    struct Stage
    {
        explicit Stage (const std::string& profile, int memberCount = 2)
        {
            engine.log().openInMemory ({});

            doc::registerDocumentCommands (engine.commands(), document, {},
                                           cue::liveWriteFor (runs, dcas, document));
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerRunCommands (engine.commands(), runs);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);
            tree::registerTreeCommands (engine.commands(), touches);

            runner.setPlayer (&audio);
            runner.setSamplesPerTick (960);
            runner.setDcas (&dcas);
            runner.setTouches (&touches);
            parameters.setListState (&runner.listState());
            parameters.setDcas (&dcas);
            parameters.setSurfaces (&table);

            listId = document.createList ("Sound").id;

            std::vector<std::string> made;
            const auto created = document.createSurface (profile, "Desk", {}, {}, made);
            REQUIRE (created.ok);
            surfaceId = created.id;

            //  A D700 here is the desk: its master section and the extension of its second bank (§172).
            if (profile == "d700")
            {
                std::vector<std::string> more;
                REQUIRE (document.extendSurface (created.id, {}, {}, more).ok);
                made.insert (made.end(), more.begin(), more.end());
            }

            strips = made;

            groupId = document.createCue (listId, 0, "group", "Bank").id;
            set ("/godot/cue/" + groupId + "/mode", "sampler");

            for (int i = 0; i < memberCount; ++i)
            {
                const auto member = document.createCue (groupId, i, "media", "Clip " + std::to_string (i)).id;
                set ("/godot/cue/" + member + "/file", "clip" + std::to_string (i) + ".wav");
                members.push_back (member);
            }

            document.createCue (listId, 1, "memo", "After");
        }

        void set (const std::string& address, const std::string& text)
        {
            REQUIRE_MESSAGE (document.setAttribute (address, text).ok, address << " = " << text);
        }

        void tickOnce()
        {
            bridge.beforeTick (submit, tick);
            runner.beforeTick (engine, tick);
            engine.processTick (tick);
            parameters.markStale();
            snapshot = parameters.publish (tick, state);
            bridge.afterTick (snapshot, touches, tick);
            ++tick;
        }

        void ticks (int count)
        {
            for (int n = 0; n < count; ++n)
                tickOnce();
        }

        template <typename Predicate>
        bool tickUntil (Predicate ready, int bound = 400)
        {
            for (int n = 0; n < bound; ++n)
            {
                if (ready())
                    return true;

                tickOnce();
            }

            return ready();
        }

        const cue::Run* liveRunOf (const std::string& cueId) const
        {
            const cue::Run* newest = nullptr;

            for (const auto& run : runs.all())
                if (run.cue == cueId && ! run.isFinished())
                    newest = runs.find (run.id);

            return newest;
        }

        /*  GO on the bank from standby, and let its arms land: both members
            armed, each on its strip. */
        void arm()
        {
            REQUIRE (document.setAttribute (cue::standbyAddressOf (listId), groupId).ok);
            tickOnce();
            REQUIRE (engine.submit ("cli", "go"));
            tickOnce();

            REQUIRE (tickUntil ([this]
                                {
                                    return std::all_of (members.begin(), members.end(),
                                                        [this] (const std::string& member)
                                                        { return liveRunOf (member) != nullptr; });
                                }));

            audio.completeArms (engine);
            tickOnce();
            tickOnce();
        }

        void arrive (const std::string& port, midi::Bytes bytes)
        {
            REQUIRE (bridge.arrived (port, bytes));
        }

        std::string published (const std::string& address)
        {
            REQUIRE (snapshot != nullptr);
            return client::model::text (*snapshot, address);
        }

        RecordingSink sink;
        surface::SurfaceTable table;
        surface::SurfaceBridge bridge { sink, table };

        std::vector<Event> submitted;
        bool forward = true;

        surface::SurfaceBridge::Submit submit = [this] (Event event)
        {
            submitted.push_back (event);
            return forward ? engine.submit (std::move (event)) : true;
        };

        FakePlayer audio;
        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::DcaTable dcas;
        tree::TouchTable touches;
        doc::IdRegistry runIds { doc::IdRegistry::withSeed (29) };
        cue::Focus focus;
        cue::Runner runner { document, runs, runIds, focus };
        tree::MountTable mounts;
        tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
        tree::EngineState state;
        std::shared_ptr<const tree::TreeSnapshot> snapshot;

        std::string listId;
        std::string surfaceId;
        std::string groupId;
        std::vector<std::string> strips;
        std::vector<std::string> members;
        std::int64_t tick = 1;
    };

    //==========================================================================
    /*  A SNAPSHOT WRITTEN BY HAND, for what the unit suite's tree cannot
        publish - a run's timbre wants an analysed file - and for driving the
        bridge's hooks one at a time. Sorted on the way out, because `find` is
        a binary search and says so (TreeSnapshot.cpp). */
    struct FakeTree
    {
        void text (const std::string& address, const std::string& value)
        {
            put (address, osc::Value::string (value), 's');
        }

        void number (const std::string& address, double value)
        {
            put (address, osc::Value::float64 (value), 'd');
        }

        void flag (const std::string& address, bool value)
        {
            put (address, osc::Value::boolean (value), value ? 'T' : 'F');
        }

        /*  A MEDIA CUE'S EQ as the tree publishes it, every row at the
            table's default - what a cue nobody has shaped reads. */
        void eqOf (const std::string& cue)
        {
            const auto base = "/godot/cue/" + cue + "/";

            for (const auto* row : doc::Schema::rowsForOwner ("sound"))
            {
                const std::string name { row->name };

                //  The EQ's rows and the dynamics stage's (§141), each at the table's default.
                if (name.rfind ("eq", 0) != 0 && name.rfind ("dyn", 0) != 0)
                    continue;

                if (row->type == doc::ValueType::boolean)
                    flag (base + name, row->defaultText == "true");
                else if (row->type == doc::ValueType::string)
                    text (base + name, std::string (row->defaultText));
                else
                    number (base + name, osc::parseDouble (row->defaultText).value_or (0.0));
            }
        }

        std::shared_ptr<const tree::TreeSnapshot> publish (std::int64_t at) const
        {
            auto nodes = std::make_shared<std::vector<tree::Node>> (leaves);

            std::sort (nodes->begin(), nodes->end(),
                       [] (const tree::Node& a, const tree::Node& b) { return a.address < b.address; });

            return std::make_shared<const tree::TreeSnapshot> (
                at, nodes, std::make_shared<const std::vector<tree::Node>>(), std::vector<tree::Node> {});
        }

        void put (const std::string& address, const osc::Value& value, char tag)
        {
            for (auto& existing : leaves)
                if (existing.address == address)
                {
                    existing.values = { value };
                    return;
                }

            tree::Node leaf;
            leaf.address = address;
            leaf.kind = tree::Kind::state;
            leaf.access = tree::Access::read;
            leaf.typeTags = std::string (1, tag);
            leaf.values = { value };
            leaves.push_back (std::move (leaf));
        }

        std::vector<tree::Node> leaves;
    };
}

//==============================================================================
TEST_CASE ("surface bridge: the engine's fader curve is the client's, point for point")
{
    /*  TWO COPIES OF FOUR POINTS, because the engine links no client: this is
        what makes moving one without the other fail a build. */
    for (auto tenth = -1300; tenth <= 200; tenth += 5)
    {
        const auto decibels = static_cast<double> (tenth) / 10.0;
        INFO ("at " << decibels << " dB");
        CHECK (near (surface::fractionForDb (decibels), client::model::fractionForDb (decibels)));
    }

    for (auto step = 0; step <= 1000; ++step)
    {
        const auto fraction = static_cast<double> (step) / 1000.0;
        INFO ("at " << fraction);
        CHECK (near (surface::dbForFraction (fraction), client::model::dbForFraction (fraction)));
    }

    /*  THE ENDS ARE EXACT: the bottom of the travel is silence, which is where
        a parked fader lives, and the top is the row's +12. */
    CHECK (surface::fourteenBitForDb (-120.0) == 0);
    CHECK (surface::fourteenBitForDb (-500.0) == 0);
    CHECK (surface::fourteenBitForDb (12.0) == 16383);
    CHECK (surface::fourteenBitForDb (0.0) == 13926);
    CHECK (near (surface::dbForFourteenBit (0), -120.0));
    CHECK (near (surface::dbForFourteenBit (16383), 12.0));

    /*  AND A POSITION TAKEN TO DECIBELS AND BACK IS THE SAME POSITION, at
        every one of the sixteen thousand: that is what lets the bridge know
        its own fader's echo when the engine answers with it. */
    auto strays = 0;

    for (auto position = 0; position <= surface::faderTop; ++position)
        if (surface::fourteenBitForDb (surface::dbForFourteenBit (position)) != position)
            ++strays;

    CHECK (strays == 0);
}

TEST_CASE ("surface bridge: a D700 fader lands on its engraving - +7 at the top, and 0, -24 and -48 where they are engraved")
{
    /*  Measured on the author's unit, 2026-09-25 ("The maximum I see engraved
        is +7dB. When set at 0dB (engraved) it reads -6dB on the screen"): the
        positions the fader sent while it was stopped on each engraved mark.
        Each one reads what is engraved beside it. */
    const auto law = surface::FaderLaw::d700;

    CHECK (near (surface::dbForFourteenBit (16383, law), 7.0));
    CHECK (std::abs (surface::dbForFourteenBit (13040, law) - 0.0) < 0.05);
    CHECK (std::abs (surface::dbForFourteenBit (5600, law) + 24.0) < 0.05);
    CHECK (std::abs (surface::dbForFourteenBit (2095, law) + 48.0) < 0.05);
    CHECK (near (surface::dbForFourteenBit (0, law), -120.0));

    //  Above the engraving's top is the top: a trim at +12 puts a D700 fader as high as it goes.
    CHECK (surface::fourteenBitForDb (12.0, law) == 16383);
    CHECK (surface::fourteenBitForDb (7.0, law) == 16383);
    CHECK (surface::fourteenBitForDb (-120.0, law) == 0);

    //  The generic curve is untouched: unity where the virtual panel draws it.
    CHECK (surface::fourteenBitForDb (0.0) == 13926);
    CHECK (surface::topologyOf (surface::Profile::d700).faderLaw == law);
    CHECK (surface::topologyOf (surface::Profile::mcu).faderLaw == surface::FaderLaw::generic);

    //  A position to decibels and back is the same position under this law too: the echo rule.
    auto strays = 0;

    for (auto position = 0; position <= surface::faderTop; ++position)
        if (surface::fourteenBitForDb (surface::dbForFourteenBit (position, law), law) != position)
            ++strays;

    CHECK (strays == 0);

    //  AND THE BRIDGE USES IT: a D700 fader on its engraved 0 writes nought.
    Desk desk;
    const auto d700 = desk.makeSurface ("d700", "The D700");
    const auto band = desk.makeDca ("Band");
    desk.pin (desk.strips[d700][0], band);

    desk.declare ({ desk.spec (d700, "d700", { "PORTBNK1", "PORTBNK2" }) },
                  { { "PORTBNK1", plugged ("D700 bank 1") }, { "PORTBNK2", plugged ("D700 bank 2") } });
    desk.ticks (3);
    desk.clear();

    desk.arrive ("PORTBNK1", { 0x90, 0x68, 0x7f });     // a finger on fader one
    desk.arrive ("PORTBNK1", { 0xe0, 0x70, 0x65 });     // 13040: (0x65 << 7) | 0x70
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 2u);              // the touch, then the write
    CHECK (desk.submitted[1].args[0].getString() == "/godot/dca/" + band + "/trim");
    CHECK (std::abs (desk.submitted[1].args[1].getFloat64()) < 0.05);

    //  And the motor goes where the engraving says: a DCA written to -24 flies to its mark.
    desk.arrive ("PORTBNK1", { 0x90, 0x68, 0x00 });     // the finger lifted
    desk.tickOnce();
    desk.clear();
    desk.write ("/godot/dca/" + band + "/trim", -24.0);
    desk.ticks (30);

    const auto moves = motorMoves (desk.sink, "PORTBNK1", 0);
    REQUIRE_FALSE (moves.empty());
    CHECK (std::abs (moves.back() - 5600) <= 4);
}

TEST_CASE ("surface bridge: the profiles say what each surface has and what its buttons mean")
{
    CHECK (surface::profileFor ("mcu") == surface::Profile::mcu);
    CHECK (surface::profileFor ("d700") == surface::Profile::d700);
    CHECK (surface::profileFor ("midiPads") == surface::Profile::midiPads);
    CHECK (surface::profileFor ("virtual") == surface::Profile::virtualPanel);
    CHECK_FALSE (surface::profileFor ("hui").has_value());

    CHECK (surface::topologyOf (surface::Profile::d700).hasRgb);
    CHECK (surface::topologyOf (surface::Profile::d700).nativeDisplay);
    CHECK_FALSE (surface::topologyOf (surface::Profile::mcu).hasRgb);
    CHECK_FALSE (surface::topologyOf (surface::Profile::midiPads).hasFaders);
    CHECK (surface::topologyOf (surface::Profile::midiPads).hasPads);
    CHECK_FALSE (surface::topologyOf (surface::Profile::virtualPanel).drivenOverMidi);

    const auto mcu = surface::Profile::mcu;
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x23)) == surface::Action::gate);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x5e)) == surface::Action::go);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x5d)) == surface::Action::stop);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x5b)) == surface::Action::rewind);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x5c)) == surface::Action::forward);

    /*  SELECT aims the rotaries, EQ and Send are pages and `*` leaves them
        (author, 2026-09-25) - both of `*`'s notes, the second being its double
        press when the D700's Configurator asks for one. Banking is decided in
        hand (§3.9d). */
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x18)) == surface::Action::aim);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x2c)) == surface::Action::eqPage);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x29)) == surface::Action::sendPage);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x36)) == surface::Action::leavePage);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x37)) == surface::Action::leavePage);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x38)) == surface::Action::none);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x2e)) == surface::Action::bankDown);    // §127
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x2f)) == surface::Action::bankUp);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x30)) == surface::Action::none);       // the channel arrows
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x31)) == surface::Action::none);

    /*  THE D700'S TWO ARROWS ARE THE BANK NOTES, and it has no rewind or
        forward: on it they move the standby (author, 2026-09-26). */
    const auto d700 = surface::Profile::d700;
    CHECK (surface::actionFor (d700, surface::buttonForNote (0x2e)) == surface::Action::rewind);
    CHECK (surface::actionFor (d700, surface::buttonForNote (0x2f)) == surface::Action::forward);
    CHECK (surface::actionFor (d700, surface::buttonForNote (0x30)) == surface::Action::none);

    /*  THE MASTER DIAL'S CLICK LETS GO AND ITS DOUBLE CLICK RESTS (author,
        2026-09-26): F3 and F4 on a D700, and a Mackie's own function keys
        elsewhere. */
    CHECK (surface::actionFor (d700, surface::buttonForNote (0x38)) == surface::Action::dialLetGo);
    CHECK (surface::actionFor (d700, surface::buttonForNote (0x39)) == surface::Action::dialRest);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x38)) == surface::Action::none);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x39)) == surface::Action::none);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x5f)) == surface::Action::record);
    CHECK (surface::actionFor (d700, surface::buttonForNote (0x5f)) == surface::Action::record);

    //  Pan is the pan pages (§113); Loop - Mackie's Cycle - is the Loop page, and Metronome - Click - is take.loop.
    CHECK (surface::actionFor (d700, surface::buttonForNote (0x2a)) == surface::Action::panPage);
    CHECK (surface::actionFor (mcu, surface::buttonForNote (0x2a)) == surface::Action::panPage);
    CHECK (surface::actionFor (d700, surface::buttonForNote (0x56)) == surface::Action::loopPage);
    CHECK (surface::actionFor (d700, surface::buttonForNote (0x59)) == surface::Action::loop);
    CHECK (surface::actionFor (surface::Profile::midiPads, surface::buttonForNote (0x5e))
             == surface::Action::none);

    //  The numbers the bench revises, pinned where they are today.
    CHECK (surface::motorStepPerTick == 819);
    CHECK (surface::colourIntervalTicks == 5);
    CHECK (surface::idleColourReassertTicks == 100);
    CHECK (surface::doubleStopTicks == 38);
}

TEST_CASE ("surface bridge: colours are read from what the show writes, and compared in eight levels")
{
    CHECK (is (surface::colourFromHex ("#FF8000"), 127, 64, 0));
    CHECK (is (surface::colourFromHex ("#ff8000"), 127, 64, 0));
    CHECK_FALSE (surface::colourFromHex ("FF8000").has_value());
    CHECK_FALSE (surface::colourFromHex ("#FF80").has_value());
    CHECK_FALSE (surface::colourFromHex ("#GG8000").has_value());
    CHECK_FALSE (surface::colourFromHex ("").has_value());

    //  A timbre is "h s l": the hue in degrees, then saturation and lightness.
    CHECK (is (surface::colourFromTimbre ("0 1 0.5"), 127, 0, 0));
    CHECK (is (surface::colourFromTimbre ("120 1 0.5"), 0, 127, 0));
    CHECK (is (surface::colourFromTimbre ("240 1 0.5"), 0, 0, 127));
    CHECK (is (surface::colourFromTimbre ("200 0 1"), 127, 127, 127));

    /*  THE SATURATION IS KEPT, whatever the lightness (author, 2026-09-23): a
        pure tone is the same vivid red high or low - read as HSL it would have
        been a dark red low and a pink high - and a broad spectrum is paler. */
    CHECK (is (surface::colourFromTimbre ("0 1 0.15"), 127, 0, 0));
    CHECK (is (surface::colourFromTimbre ("0 1 0.85"), 127, 0, 0));
    CHECK (is (surface::colourFromTimbre ("0 0.5 0.85"), 127, 64, 64));

    //  SILENCE HAS NO COLOUR, and on an LED that is dark.
    CHECK (is (surface::colourFromTimbre ("0 0 0"), 0, 0, 0));

    //  Not analysed yet, or not a timbre: nothing, and the strip falls back.
    CHECK_FALSE (surface::colourFromTimbre ("").has_value());
    CHECK_FALSE (surface::colourFromTimbre ("0 1").has_value());
    CHECK_FALSE (surface::colourFromTimbre ("0 1 0.5 7").has_value());

    const auto levels = surface::colourLevels ({ 127, 64, 15 });
    CHECK (levels.red == 7);
    CHECK (levels.green == 4);
    CHECK (levels.blue == 0);
}

//==============================================================================
TEST_CASE ("surface bridge: a fader's positions in one tick are one write, the last, from the surface")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto band = desk.makeDca ("Band");
    desk.pin (desk.strips[mcu][0], band);

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (3);
    desk.clear();

    /*  THREE POSITIONS IN ONE TICK - a hand moving - and one write: the tree
        shows one value a tick, and the log would otherwise fill with positions
        nobody could have seen. */
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });     // a finger on fader one
    desk.arrive ("PORTMCU1", { 0xe0, 0x00, 0x20 });
    desk.arrive ("PORTMCU1", { 0xe0, 0x00, 0x40 });
    desk.arrive ("PORTMCU1", { 0xe0, 0x7f, 0x5f });
    desk.tickOnce();

    const auto last = surface::dbForFourteenBit ((0x5f << 7) | 0x7f);

    REQUIRE (desk.submitted.size() == 2u);              // the touch, and one write
    const auto& write = desk.submitted.back();
    CHECK (write.origin == "surface:" + mcu);
    CHECK (write.command == "node.set");
    REQUIRE (write.args.size() == 2u);
    CHECK (write.args[0].getString() == "/godot/dca/" + band + "/trim");
    CHECK (write.args[1].isFloat64());
    CHECK (near (write.args[1].getFloat64(), last));

    //  Applied through the live door: the DCA is where the hand left the fader.
    CHECK (near (desk.dcas.trimOf (band), last));

    /*  AND THE MOTOR IS NOT SENT BACK TO WHERE THE HAND ALREADY PUT IT: the
        engine's answer is the fader's own position, which is an echo. */
    CHECK (motorMoves (desk.sink, "PORTMCU1", 0).empty());
}

TEST_CASE ("surface bridge: a binding's fader hands its place to the binding, follows its value, and Learn takes a fader (§162)")
{
    /*  The author, 2026-12-03: "how can I use one fader out of a whole DAW
        controler to send the Master level of a sound or light console without
        sacrificing the whole surface?" */
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto& strips = desk.strips[mcu];
    REQUIRE (desk.document.createBinding ("", "BNDSTR01", { { "source", "strip" } }).ok);
    REQUIRE (desk.document.createBinding ("", "BNDSTR02", {}).ok);
    desk.set ("/godot/slot/" + strips[0] + "/role", "binding");
    desk.set ("/godot/slot/" + strips[0] + "/binding", "BNDSTR01");

    std::vector<std::pair<std::string, double>> moved;
    std::string learning;
    desk.bridge.bindTo ({ [&moved] (const std::string& binding, double travel) { moved.push_back ({ binding, travel }); },
                          [] (const std::string& binding) -> std::optional<double>
                          { return binding == "BNDSTR01" ? std::optional<double> (0.25) : std::nullopt; },
                          [&learning] { return learning; } });

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (3);
    CHECK (desk.published ("/godot/slot/" + strips[0] + "/word") == "binding");
    CHECK (desk.published ("/godot/slot/" + strips[0] + "/target").empty());

    //  The motor stands where the binding's value puts it: a quarter of the travel.
    desk.ticks (30);
    const auto moves = motorMoves (desk.sink, "PORTMCU1", 0);
    REQUIRE_FALSE (moves.empty());
    CHECK (moves.back() == static_cast<int> (std::lround (0.25 * surface::faderTop)));

    //  A hand on it: the place is the binding's, and nothing is written here.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });
    desk.arrive ("PORTMCU1", { 0xe0, 0x7f, 0x5f });
    desk.tickOnce();
    REQUIRE (moved.size() == 1u);
    CHECK (moved.front().first == "BNDSTR01");
    CHECK (std::abs (moved.front().second - static_cast<double> ((0x5f << 7) | 0x7f) / surface::faderTop) < 1.0e-9);
    CHECK (named (desk.submitted, "node.set").empty());
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x00 });
    desk.tickOnce();

    //  Learn: while a binding listens, the next fader a hand moves becomes its, in one step.
    learning = "BNDSTR02";
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x69, 0x7f });     // a finger on fader two
    desk.arrive ("PORTMCU1", { 0xe1, 0x00, 0x40 });
    desk.tickOnce();

    const auto setMany = named (desk.submitted, "node.setMany");
    REQUIRE (setMany.size() == 1u);
    REQUIRE (setMany.front().args.size() == 6u);
    CHECK (setMany.front().args[0].getString() == "/godot/slot/" + strips[1] + "/role");
    CHECK (setMany.front().args[1].getString() == "binding");
    CHECK (setMany.front().args[3].getString() == "BNDSTR02");
    CHECK (setMany.front().args[4].getString() == "/godot/binding/BNDSTR02/source");
    CHECK (named (desk.submitted, "binding.learn").size() == 1u);
    CHECK (desk.published ("/godot/slot/" + strips[1] + "/role") == "binding");
}

TEST_CASE ("surface bridge: a touch holds the strip's target, and reaches the queue before that tick's write")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto band = desk.makeDca ("Band");
    const auto& strips = desk.strips[mcu];
    desk.pin (strips[0], band);

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (3);
    desk.clear();

    const auto trim = "/godot/dca/" + band + "/trim";
    const auto origin = "surface:" + mcu;

    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });     // a finger on fader one
    desk.arrive ("PORTMCU1", { 0xe0, 0x00, 0x40 });     // and it moves
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 2u);
    CHECK (desk.submitted[0].command == "node.touch");
    CHECK (desk.submitted[0].args[0].getString() == trim);
    CHECK (desk.submitted[1].command == "node.set");
    CHECK (desk.touches.isHeld (origin, trim));

    /*  THE TOUCH TABLE HOLDS IT FOR THIS SURFACE, and for nobody else: the
        window still hears the trim move. */
    CHECK (desk.touches.holdersOf (trim) == std::vector<std::string> { origin });

    /*  A POSITION THAT ARRIVED BEFORE THE RELEASE is still written after it:
        the write is the tick's, and the tick's touches go first. */
    desk.clear();
    desk.arrive ("PORTMCU1", { 0xe0, 0x00, 0x30 });
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x00 });
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 2u);
    CHECK (desk.submitted[0].command == "node.release");
    CHECK (desk.submitted[0].args[0].getString() == trim);
    CHECK (desk.submitted[1].command == "node.set");
    CHECK_FALSE (desk.touches.isHeld (origin, trim));

    for (const auto& event : desk.submitted)
        CHECK (event.origin == origin);

    //  A STRIP RIDING NOTHING writes nothing, touched or moved.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x69, 0x7f });
    desk.arrive ("PORTMCU1", { 0xe1, 0x00, 0x40 });
    desk.tickOnce();
    CHECK (desk.submitted.empty());
}

TEST_CASE ("surface bridge: with the faders flipped a send's knob touches and turns its lean, a press centres it, and quiet lets go (152)")
{
    /*  Namespace draft 152, BKV-BKY: the V-pot above a flipped SEND fader
        rides that send's lean at /godot/bus/<mix>/panRide, two hundredths a
        detent; its first turn touches the ride, half a second without one
        lets go; a press asks for the centre and never fires the strip. The
        level's strip has no lean: its knob turns nothing. A Mackie here; the
        D700 is decoded by the same hands. */
    Desk desk;
    desk.forward = false;

    cue::LaneTable lanes;
    desk.parameters.setLanes (&lanes);

    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto& strips = desk.strips[mcu];
    const auto list = desk.document.createList ("Sound").id;
    const auto bed = desk.document.createCue (list, 0, "media", "Bed").id;
    desk.document.findById (bed).setProperty (juce::Identifier ("channels"), 1, nullptr);

    const auto face = desk.document.createBus ("mix", 2);
    REQUIRE (face.ok);
    REQUIRE (desk.document.createSend (bed, face.id, {}, "0").ok);

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (3);

    lanes.flip (bed);
    desk.ticks (2);

    const auto ride = "/godot/bus/" + face.id + "/panRide";
    REQUIRE (desk.published ("/godot/slot/" + strips[1] + "/target") == "/godot/bus/" + face.id + "/laneRide");
    REQUIRE (desk.published (ride) == "0");

    //  TWO DETENTS CLOCKWISE on the second strip's V-pot: touched, then set.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0xb0, 0x11, 0x02 });
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 2u);
    CHECK (desk.submitted[0].command == "node.touch");
    CHECK (desk.submitted[0].args[0].getString() == ride);
    CHECK (desk.submitted[1].command == "node.set");
    CHECK (desk.submitted[1].args[0].getString() == ride);
    CHECK (desk.submitted[1].args[1].getFloat64() == doctest::Approx (0.04));

    //  Turned again soon after, no second touch.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0xb0, 0x11, 0x01 });
    desk.tickOnce();
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "node.set");

    //  QUIET FOR HALF A SECOND: let go.
    desk.clear();
    desk.ticks (40);
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "node.release");
    CHECK (desk.submitted[0].args[0].getString() == ride);

    //  ITS RING SHOWS THE LEAN from the centre, as the Pan page's does.
    lanes.rideOf (cue::panLaneKeyOf (face.id)).rideDb = 0.3;
    desk.clear();
    desk.ticks (2);
    const auto ring = surface::mcuRingFor (surface::Law::pan, 0.3, -1.0, 1.0, surface::FaderLaw::generic);
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::ringMcu (1, ring.value, ring.mode, false)));

    //  PRESSED: the centre asked for, and the strip never fired.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x21, 0x7f });
    desk.arrive ("PORTMCU1", { 0x90, 0x21, 0x00 });
    desk.tickOnce();

    for (const auto& event : desk.submitted)
    {
        CHECK (event.command != "strip.press");
        CHECK (event.command != "strip.release");
    }

    REQUIRE (desk.submitted.size() == 2u);
    CHECK (desk.submitted[1].command == "node.set");
    CHECK (desk.submitted[1].args[1].getFloat64() == doctest::Approx (0.0));

    //  THE LEVEL'S STRIP HAS NO LEAN: its knob turns nothing.
    desk.ticks (40);
    desk.clear();
    desk.arrive ("PORTMCU1", { 0xb0, 0x10, 0x02 });
    desk.tickOnce();
    CHECK (desk.submitted.empty());
}

TEST_CASE ("surface bridge: with the faders flipped a strip's REC arms its lane, a touch holds its ride, and Rec runs the pass")
{
    /*  Namespace draft §34. UI: the faders flip to a cue, strip k riding lane
        k, and a strip's own REC arms its lane - the author's "enable for each
        level/send independently by pressing the fader's Rec button". UR: its
        light is steady while armed and blinks while a pass writes it. DI: the
        transport Rec starts and stops the pass while the faders are flipped,
        its light shows it. What the bridge ASKS is asserted - the lanes'
        commands are the engine's. */
    Desk desk;
    desk.forward = false;

    cue::LaneTable lanes;
    desk.parameters.setLanes (&lanes);

    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto& strips = desk.strips[mcu];
    const auto list = desk.document.createList ("Sound").id;
    const auto bed = desk.document.createCue (list, 0, "media", "Bed").id;

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (3);

    //  FLIPPED: strip one rides the level's lane.
    lanes.flip (bed);
    desk.ticks (2);
    REQUIRE (desk.published ("/godot/slot/" + strips[0] + "/target") == "/godot/surface/laneRide");

    const auto lit = [&desk] (int note)
    {
        for (const auto& message : desk.sink.sent)
            if (message.bytes.size() == 3 && message.bytes[0] == 0x90 && message.bytes[1] == note
                  && message.bytes[2] == 0x7f)
                return true;

        return false;
    };

    const auto dark = [&desk] (int note)
    {
        for (const auto& message : desk.sink.sent)
            if (message.bytes.size() == 3 && message.bytes[0] == 0x90 && message.bytes[1] == note
                  && message.bytes[2] == 0x00)
                return true;

        return false;
    };

    /*  WHAT A LIGHT WAS LAST SENT, followed across the clears: a steady light
        is sent once and then left alone. */
    auto recLight = -1;

    const auto followRec = [&desk, &recLight]
    {
        for (const auto& message : desk.sink.sent)
            if (message.bytes.size() == 3 && message.bytes[0] == 0x90 && message.bytes[1] == 0x00)
                recLight = message.bytes[2];
    };

    //  ITS SCREEN SAYS IT IS NOT ARMED, in the words the author asked for (169).
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::lcdCell (0x14, 1, 0, "unarmed")));

    /*  FLIPPED AND NOTHING ARMED, ITS REC BLINKS for a hand to press it (the
        author, 2026-10-18, namespace draft §87). */
    desk.clear();
    desk.ticks (60);
    CHECK (lit (0x00));
    CHECK (dark (0x00));
    followRec();

    /*  AND MOSTLY DARK (namespace draft 169; the author, 2026-12-18: "slightly
        slower (longer off gaps) so it's unmistakenably not armed"): a quarter
        of a second lit in every second, counted over two whole seconds so
        where the count begins does not matter. The even quarter-second flash
        every other light keeps would be lit half of them. */
    {
        int litTicks = 0, darkTicks = 0;

        for (std::int64_t n = 0; n < 2 * surface::unarmedPeriodTicks; ++n)
        {
            desk.clear();
            desk.tickOnce();
            followRec();
            ++(recLight == 0x7f ? litTicks : darkTicks);
        }

        CHECK (litTicks == 2 * surface::unarmedLitTicks);
        CHECK (darkTicks == 2 * (surface::unarmedPeriodTicks - surface::unarmedLitTicks));
        CHECK (darkTicks >= 3 * litTicks);
    }

    //  ITS REC ARMS THE LANE - and no starting level is set.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x00, 0x7f });
    desk.arrive ("PORTMCU1", { 0x90, 0x00, 0x00 });
    desk.tickOnce();

    REQUIRE_FALSE (desk.submitted.empty());
    CHECK (desk.submitted[0].command == "lane.rec");
    REQUIRE (desk.submitted[0].args.size() == 2u);
    CHECK (desk.submitted[0].args[0].getString() == "level");
    CHECK (desk.submitted[0].args[1].getBool());

    for (const auto& event : desk.submitted)
        CHECK (event.command != "node.set");

    //  ARMED: its REC light is steady, its screen says so, and pressed again it asks to disarm.
    lanes.setArmed ("level", true);
    desk.clear();
    desk.ticks (60);
    followRec();
    CHECK (recLight == 0x7f);
    CHECK_FALSE (dark (0x00));
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::lcdCell (0x14, 1, 0, "ARMED")));

    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x00, 0x7f });
    desk.tickOnce();
    REQUIRE_FALSE (desk.submitted.empty());
    CHECK (desk.submitted[0].command == "lane.rec");
    CHECK_FALSE (desk.submitted[0].args[1].getBool());
    desk.arrive ("PORTMCU1", { 0x90, 0x00, 0x00 });
    desk.tickOnce();

    //  A TOUCH HOLDS THE RIDE, as any fader holds what it rides.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });
    desk.tickOnce();

    REQUIRE_FALSE (desk.submitted.empty());
    CHECK (desk.submitted[0].command == "node.touch");
    CHECK (desk.submitted[0].args[0].getString() == "/godot/surface/laneRide");

    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x00 });
    desk.ticks (2);

    //  REC STARTS THE PASS.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x5f, 0x7f });
    desk.arrive ("PORTMCU1", { 0x90, 0x5f, 0x00 });
    desk.tickOnce();

    REQUIRE_FALSE (desk.submitted.empty());
    CHECK (desk.submitted[0].command == "lane.record");

    /*  THE PASS RUNNING: Rec's light is lit; the strip writing, its REC stays
        steady - a blink is for a lane still to be armed (§87). */
    lanes.startPass ("RN000001");
    lanes.rideOf ("level").touched = true;
    desk.clear();
    desk.ticks (40);

    CHECK (lit (0x5f));
    CHECK (desk.published ("/godot/slot/" + strips[0] + "/word") == "recording");
    followRec();
    CHECK (recLight == 0x7f);
    CHECK_FALSE (dark (0x00));

    //  And the screen says it is being written, whole - the tree's word cut to seven was "recordi".
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::lcdCell (0x14, 1, 0, "WRITING")));

    //  AND REC AGAIN STOPS IT.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x5f, 0x7f });
    desk.arrive ("PORTMCU1", { 0x90, 0x5f, 0x00 });
    desk.tickOnce();

    REQUIRE_FALSE (desk.submitted.empty());
    CHECK (desk.submitted[0].command == "lane.stop");
}

TEST_CASE ("surface bridge: a hand on a flipped fader when a double Esc flips the faders back writes nothing to what the strip rides next, until it lifts")
{
    /*  THE HAND OUTLIVES THE ASSOCIATION (2026-10-02, the review of K4,
        namespace draft §23.15, §34). A double Esc flips the faders back in its
        own drain (KO), and the strip's target goes back to its DCA's trim
        from the next snapshot. A hand still on the fader then was a hand
        moving the DCA: its next position became a `node.set` on the trim, at
        the level it had been riding the lane at - a DCA silently down for the
        next GO. So a strip whose hand was on a lane's ride when the ride went
        is DEAF until the hand lifts; touched again, it rides what it rides
        now. */
    Desk desk;

    cue::LaneTable lanes;
    desk.parameters.setLanes (&lanes);

    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto band = desk.makeDca ("Band");
    const auto& strips = desk.strips[mcu];
    desk.pin (strips[0], band);

    const auto list = desk.document.createList ("Sound").id;
    const auto bed = desk.document.createCue (list, 0, "media", "Bed").id;
    const auto trim = "/godot/dca/" + band + "/trim";
    const auto target = "/godot/slot/" + strips[0] + "/target";

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (3);
    REQUIRE (desk.published (target) == trim);

    //  Flipped: strip one rides the level's lane, and a hand rides it.
    lanes.flip (bed);
    desk.ticks (2);
    REQUIRE (desk.published (target) == "/godot/surface/laneRide");

    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });
    desk.arrive ("PORTMCU1", { 0xe0, 0x00, 0x30 });
    desk.tickOnce();

    //  The double Esc's `freeLane`: the strip rides the trim again from the next snapshot.
    lanes.free();
    desk.tickOnce();
    REQUIRE (desk.published (target) == trim);
    desk.clear();

    const auto wroteTheTrim = [&desk, &trim]
    {
        for (const auto& event : desk.submitted)
            if (event.command == "node.set" && ! event.args.empty() && event.args[0].getString() == trim)
                return true;

        return false;
    };

    //  The hand still down, moving: deaf.
    desk.arrive ("PORTMCU1", { 0xe0, 0x00, 0x50 });
    desk.tickOnce();
    desk.arrive ("PORTMCU1", { 0xe0, 0x00, 0x20 });
    desk.ticks (2);

    CHECK_FALSE (wroteTheTrim());
    CHECK (desk.dcas.trimOf (band) == doctest::Approx (0.0));

    //  Lifted, then touched and moved again: the trim follows the hand.
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x00 });
    desk.ticks (2);
    CHECK_FALSE (wroteTheTrim());

    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });
    desk.arrive ("PORTMCU1", { 0xe0, 0x00, 0x48 });
    desk.ticks (2);

    CHECK (wroteTheTrim());
    CHECK (desk.dcas.trimOf (band) < 0.0);
}

TEST_CASE ("surface bridge: the V-Pot press is a sampler strip's gate, and on a DCA strip switches its knob")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto band = desk.makeDca ("Band");
    const auto& strips = desk.strips[mcu];
    desk.pin (strips[1], band);
    desk.write ("/godot/dca/" + band + "/trim", -6.0, "cli");

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (3);
    desk.forward = false;
    desk.clear();

    //  Strip one is a sampler strip, the default: its V-Pot, down and up.
    desk.arrive ("PORTMCU1", { 0x90, 0x20, 0x7f });
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "strip.press");
    REQUIRE (desk.submitted[0].args.size() == 1u);          // a button carries no velocity
    CHECK (desk.submitted[0].args[0].getString() == strips[0]);
    CHECK (desk.submitted[0].origin == "surface:" + mcu);

    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x20, 0x00 });
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "strip.release");
    CHECK (desk.submitted[0].args[0].getString() == strips[0]);

    /*  ON A DCA STRIP the gate switches what the knob above it turns, and
        writes nothing (namespace draft §50, ABK; ACA - it put the DCA back to
        nought until 2026-10-09). The DCA keeps its trim. */
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x21, 0x7f });
    desk.arrive ("PORTMCU1", { 0x90, 0x21, 0x00 });
    desk.tickOnce();

    CHECK (desk.submitted.empty());
    CHECK (desk.published ("/godot/dca/" + band + "/trim") == "-6");

    //  SELECT on a dca strip aims at nothing: there is no cue on it.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x18, 0x7f });
    desk.arrive ("PORTMCU1", { 0x90, 0x18, 0x00 });
    desk.tickOnce();
    CHECK (desk.submitted.empty());
}

TEST_CASE ("surface bridge: STOP is Esc, STOP again inside the window is double Esc, and PLAY is GO")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (2);
    desk.forward = false;

    /*  A button pressed and let go in one tick, and what the bridge made of
        it: every command it submitted, by name. */
    const auto pressing = [&desk, &mcu] (std::uint8_t note)
    {
        desk.clear();
        desk.arrive ("PORTMCU1", { 0x90, note, 0x7f });
        desk.arrive ("PORTMCU1", { 0x90, note, 0x00 });
        desk.tickOnce();

        std::string said;

        for (const auto& event : desk.submitted)
        {
            CHECK (event.origin == "surface:" + mcu);
            said += (said.empty() ? "" : " ") + event.command;
        }

        return said;
    };

    CHECK (pressing (0x5d) == "run.stopAll");

    /*  THIRTY-EIGHT TICKS LATER, counted inclusively, is still the second
        press; thirty-nine after the one before is a first press again. */
    desk.ticks (37);
    CHECK (pressing (0x5d) == "run.killAll");
    desk.ticks (38);
    CHECK (pressing (0x5d) == "run.stopAll");

    CHECK (pressing (0x5e) == "go");
    CHECK (pressing (0x5b) == "standby.previous");
    CHECK (pressing (0x5c) == "standby.next");

    //  The bank and channel arrows: nothing (§3.9d; §16.6). REC with no mic cue aimed: nothing.
    CHECK (pressing (0x2e).empty());
    CHECK (pressing (0x2f).empty());
    CHECK (pressing (0x30).empty());
    CHECK (pressing (0x31).empty());
    CHECK (pressing (0x5f).empty());
}

TEST_CASE ("surface bridge: a turn of a rotary moves no level - the level is the fader's")
{
    /*  The author, 2026-09-25: "The rotaries don't have to move with the
        faders. It's either or. We'll find other uses for the rotaries." Until
        this date a detent was half a decibel on the strip's target; now a
        turn moves no level: on a sampler strip it writes nothing, and above a
        DCA strip with nothing playing under it - the use found 2026-10-09,
        namespace draft §50 - nothing either. */
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto band = desk.makeDca ("Band");
    desk.pin (desk.strips[mcu][1], band);

    const auto trim = "/godot/dca/" + band + "/trim";
    desk.write (trim, -6.0, "cli");

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (3);
    desk.forward = false;
    desk.clear();

    desk.arrive ("PORTMCU1", { 0xb0, 0x11, 0x02 });     // strip two, two detents clockwise
    desk.arrive ("PORTMCU1", { 0xb0, 0x11, 0x41 });     // and one back
    desk.arrive ("PORTMCU1", { 0xb0, 0x10, 0x03 });     // strip one, a sampler strip
    desk.tickOnce();

    CHECK (desk.submitted.empty());
}

TEST_CASE ("surface bridge: a pad is a press with its velocity and a release, on its note and its channel")
{
    Desk desk;
    const auto pads = desk.makeSurface ("midiPads", "Pads");
    const auto& strips = desk.strips[pads];
    REQUIRE (strips.size() == 16u);

    auto spec = desk.spec (pads, "midiPads", { "PORTPADS" });
    spec.channel = 10;
    spec.firstNote = 36;

    desk.declare ({ spec }, { { "PORTPADS", plugged ("Pads") } });
    desk.ticks (2);
    desk.forward = false;
    desk.clear();

    desk.arrive ("PORTPADS", { 0x99, 37, 90 });         // channel 10, note 37: pad two
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "strip.press");
    CHECK (desk.submitted[0].origin == "surface:" + pads);
    REQUIRE (desk.submitted[0].args.size() == 2u);
    CHECK (desk.submitted[0].args[0].getString() == strips[1]);
    CHECK (desk.submitted[0].args[1] == osc::Value::int32 (90));

    desk.clear();
    desk.arrive ("PORTPADS", { 0x89, 37, 64 });         // note-off, whatever its velocity
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "strip.release");
    CHECK (desk.submitted[0].args[0].getString() == strips[1]);

    //  A NOTE-ON OF VELOCITY NOUGHT IS A RELEASE TOO.
    desk.clear();
    desk.arrive ("PORTPADS", { 0x99, 36, 100 });
    desk.arrive ("PORTPADS", { 0x99, 36, 0 });
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 2u);
    CHECK (desk.submitted[0].command == "strip.press");
    CHECK (desk.submitted[1].command == "strip.release");
    CHECK (desk.submitted[1].args[0].getString() == strips[0]);

    //  Another channel, and a note below the first pad: owned, and nothing.
    desk.clear();
    desk.arrive ("PORTPADS", { 0x90, 37, 90 });
    desk.arrive ("PORTPADS", { 0x99, 35, 90 });
    desk.tickOnce();
    CHECK (desk.submitted.empty());

    //  Pressure on a pad with nothing on it rides nothing.
    desk.arrive ("PORTPADS", { 0x99, 38, 90 });
    desk.arrive ("PORTPADS", { 0xa9, 38, 70 });
    desk.arrive ("PORTPADS", { 0xd9, 80 });
    desk.tickOnce();
    CHECK (named (desk.submitted, "node.set").empty());

    //  And a pad controller is shown nothing.
    CHECK (desk.sink.sent.empty());
}

TEST_CASE ("surface bridge: a pad a binding or a trigger takes is not the surface's, and the strips fill the pads left (§162)")
{
    /*  The author, 2026-12-03: "Could we do the same as on StreamDeck and remove
        the pads that can't drive a sample because they are already assigned to
        something?" Two pads taken: notes 37 (any channel) and 40 (channel 10). */
    Desk desk;
    const auto pads = desk.makeSurface ("midiPads", "Pads");
    const auto& strips = desk.strips[pads];
    REQUIRE (strips.size() == 16u);

    auto spec = desk.spec (pads, "midiPads", { "PORTPADS" });
    spec.channel = 10;
    spec.firstNote = 36;
    spec.claims = { { "PORTPADS", 0, 37 }, { "", 10, 40 }, { "PORTXXXX", 0, 38 } };

    desk.declare ({ spec }, { { "PORTPADS", plugged ("Pads") } });
    desk.ticks (2);
    desk.forward = false;
    desk.clear();

    //  The taken pads reach the binding: the surface does not own them, on or off, nor their pressure.
    CHECK_FALSE (desk.bridge.arrived ("PORTPADS", { 0x99, 37, 90 }));
    CHECK_FALSE (desk.bridge.arrived ("PORTPADS", { 0x89, 37, 0 }));
    CHECK_FALSE (desk.bridge.arrived ("PORTPADS", { 0xa9, 40, 50 }));
    desk.tickOnce();
    CHECK (desk.submitted.empty());

    //  A claim on another port takes nothing here: note 38 is the surface's second pad.
    desk.arrive ("PORTPADS", { 0x99, 38, 90 });
    desk.tickOnce();
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].args[0].getString() == strips[1]);

    //  The strips fill the pads left: 36, 38, 39, 41 ... - note 41 is the fourth strip.
    desk.clear();
    desk.arrive ("PORTPADS", { 0x99, 41, 90 });
    desk.tickOnce();
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].args[0].getString() == strips[3]);

    //  And the layout itself, pure.
    CHECK (surface::padNotes (36, 10, { "PORTPADS" }, spec.claims, 4u) == std::vector<int> { 36, 38, 39, 41 });
    CHECK (surface::padNotes (36, 0, { "PORTPADS" }, {}, 3u) == std::vector<int> { 36, 37, 38 });

    //  A claim on another channel than the message's takes nothing.
    CHECK_FALSE (surface::claimTakes (spec.claims, "PORTPADS", { 0x93, 40, 90 }));
    CHECK (surface::claimTakes (spec.claims, "PORTPADS", { 0x99, 40, 90 }));
    CHECK_FALSE (surface::claimTakes (spec.claims, "PORTPADS", { 0xB9, 37, 90 }));
}

TEST_CASE ("surface bridge: pressure rides the trim of a pad that is down, when its clip asks for it")
{
    Stage stage { "midiPads" };
    stage.set ("/godot/cue/" + stage.members[0] + "/pressure", "true");
    stage.set ("/godot/cue/" + stage.members[0] + "/velocityFloor", "-40");
    stage.arm();

    const auto* first = stage.liveRunOf (stage.members[0]);
    REQUIRE (first != nullptr);
    const auto trim = "/godot/run/" + first->id + "/trim";
    REQUIRE (stage.published ("/godot/slot/" + stage.strips[0] + "/target") == trim);

    surface::SurfaceSpec spec;
    spec.id = stage.surfaceId;
    spec.profile = "midiPads";
    spec.ports = { "PORTPADS" };
    spec.strips = stage.strips;
    stage.bridge.declare ({ spec }, [] (const std::string&) { return plugged ("Pads"); });
    stage.tickOnce();
    stage.forward = false;
    stage.submitted.clear();

    //  Pressure on a pad that is not down: nothing.
    stage.arrive ("PORTPADS", { 0xa0, 36, 100 });
    stage.tickOnce();
    CHECK (stage.submitted.empty());

    //  DOWN, THEN PRESSED HARDER: one write, on velocity's line.
    stage.arrive ("PORTPADS", { 0x90, 36, 100 });
    stage.arrive ("PORTPADS", { 0xa0, 36, 64 });
    stage.tickOnce();

    REQUIRE (stage.submitted.size() == 2u);
    CHECK (stage.submitted[0].command == "strip.press");
    CHECK (stage.submitted[1].command == "node.set");
    CHECK (stage.submitted[1].args[0].getString() == trim);
    CHECK (near (stage.submitted[1].args[1].getFloat64(), cue::Runner::levelForByte (64, -40.0)));

    //  Channel pressure goes to the pad pressed last and still down.
    stage.submitted.clear();
    stage.arrive ("PORTPADS", { 0xd0, 127 });
    stage.tickOnce();

    REQUIRE (stage.submitted.size() == 1u);
    CHECK (stage.submitted[0].args[0].getString() == trim);
    CHECK (near (stage.submitted[0].args[1].getFloat64(), 0.0));

    //  A PRESSURE OF NOUGHT IS IGNORED (plan decision 15).
    stage.submitted.clear();
    stage.arrive ("PORTPADS", { 0xd0, 0 });
    stage.arrive ("PORTPADS", { 0xa0, 36, 0 });
    stage.tickOnce();
    CHECK (stage.submitted.empty());

    //  A clip that does not ask for pressure is not ridden by it...
    stage.arrive ("PORTPADS", { 0x90, 37, 100 });
    stage.arrive ("PORTPADS", { 0xa0, 37, 64 });
    stage.tickOnce();

    REQUIRE (stage.submitted.size() == 1u);
    CHECK (stage.submitted[0].command == "strip.press");

    //  ...and channel pressure now goes to it, the pad pressed last: nothing.
    stage.submitted.clear();
    stage.arrive ("PORTPADS", { 0xd0, 90 });
    stage.tickOnce();
    CHECK (stage.submitted.empty());

    //  Let go, a pad's pressure is nothing.
    stage.arrive ("PORTPADS", { 0x80, 36, 0 });
    stage.arrive ("PORTPADS", { 0xa0, 36, 90 });
    stage.tickOnce();

    REQUIRE (stage.submitted.size() == 1u);
    CHECK (stage.submitted[0].command == "strip.release");
    CHECK (stage.submitted[0].args[0].getString() == stage.strips[0]);
}

//==============================================================================
TEST_CASE ("surface bridge: a motor follows its target a twentieth at a time, and never against the hand")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto band = desk.makeDca ("Band");
    desk.pin (desk.strips[mcu][0], band);

    const auto trim = "/godot/dca/" + band + "/trim";
    const auto unity = surface::fourteenBitForDb (0.0);

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.tickOnce();

    /*  THE FIRST PAINT, with nobody knowing where any fader is: the strip at
        unity goes there, and a strip riding nothing stops a step short of the
        bottom before it lands - never the whole travel into the stop. */
    CHECK (motorMoves (desk.sink, "PORTMCU1", 0) == std::vector<int> { unity });
    CHECK (motorMoves (desk.sink, "PORTMCU1", 1) == std::vector<int> { surface::motorStepPerTick });

    desk.clear();
    desk.tickOnce();
    CHECK (motorMoves (desk.sink, "PORTMCU1", 1) == std::vector<int> { 0 });
    CHECK (motorMoves (desk.sink, "PORTMCU1", 0).empty());

    //  THE TRIM MOVED FROM THE WINDOW, and the motor follows, a step a tick.
    desk.clear();
    desk.write (trim, -20.0);
    desk.ticks (10);

    const auto moves = motorMoves (desk.sink, "PORTMCU1", 0);
    REQUIRE_FALSE (moves.empty());
    CHECK (moves.back() == surface::fourteenBitForDb (-20.0));
    CHECK (moves.size() == 5u);

    auto from = unity;

    for (const auto position : moves)
    {
        CHECK (std::abs (position - from) <= surface::motorStepPerTick);
        CHECK (position < from);
        from = position;
    }

    /*  NOT WHILE THIS SURFACE HOLDS IT: the finger on the fader is the one
        setting it, and a write from elsewhere moves no motor under it. */
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });
    desk.tickOnce();
    desk.write (trim, -40.0);
    desk.ticks (5);
    CHECK (motorMoves (desk.sink, "PORTMCU1", 0).empty());

    //  NOR TO WHERE THE HAND PUT IT: written and read back, that is an echo.
    desk.arrive ("PORTMCU1", surface::faderPosition (0, 12000));
    desk.ticks (3);
    CHECK (motorMoves (desk.sink, "PORTMCU1", 0).empty());
    CHECK (near (desk.dcas.trimOf (band), surface::dbForFourteenBit (12000)));

    //  LET GO: the value is sent once, where the hand left it, and nothing after.
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x00 });
    desk.tickOnce();
    CHECK (motorMoves (desk.sink, "PORTMCU1", 0) == std::vector<int> { 12000 });

    desk.ticks (5);
    CHECK (motorMoves (desk.sink, "PORTMCU1", 0) == std::vector<int> { 12000 });
}

TEST_CASE ("surface bridge: an MCU strip shows its name and its word in seven characters, once")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto ambiences = desk.makeDca ("Ambiences");
    desk.pin (desk.strips[mcu][0], ambiences);

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.tickOnce();

    const auto sent = sentOn (desk.sink, "PORTMCU1");

    /*  ROW ONE: the DCA's name, cut to the field - its short name, when
        somebody writes one. Written out by hand as the guide prints it. */
    CHECK (contains (sent, midi::Bytes { 0xf0, 0x00, 0x00, 0x66, 0x14, 0x12, 0x00,
                                         'A', 'm', 'b', 'i', 'e', 'n', 'c', 0xf7 }));

    //  ROW TWO: the strip's word, padded to seven - the buffer is flat.
    CHECK (contains (sent, midi::Bytes { 0xf0, 0x00, 0x00, 0x66, 0x14, 0x12, 0x38,
                                         'd', 'c', 'a', ' ', ' ', ' ', ' ', 0xf7 }));

    //  A free strip says so, on both rows, in its own cell.
    CHECK (contains (sent, surface::lcdCell (0x14, 0, 1, "free")));
    CHECK (contains (sent, surface::lcdCell (0x14, 1, 1, "free")));

    /*  Its ring is dark - it does not repeat the fader (author, 2026-09-25) -
        and SELECT is dark. */
    CHECK (contains (sent, surface::ringMcu (0, 0, 2, false)));
    CHECK (contains (sent, surface::led (0x18, surface::Led::off)));

    //  MCU's display only: no native D700 row reaches a generic surface.
    for (const auto& message : sysexOf (desk.sink))
    {
        CHECK (message[5] != 0x1a);
        CHECK (message[5] != 0x19);
    }

    //  NOTHING CHANGED, NOTHING SENT.
    desk.ticks (3);
    desk.clear();
    desk.ticks (3);
    CHECK (sysexOf (desk.sink).empty());

    //  An authored short name replaces the cut: row one again, and only it.
    desk.set ("/godot/dca/" + ambiences + "/shortName", "Amb");
    desk.clear();
    desk.tickOnce();

    const auto again = sysexOf (desk.sink);
    REQUIRE (again.size() == 1u);
    CHECK (again[0] == surface::lcdCell (0x14, 0, 0, "Amb"));
}

TEST_CASE ("surface bridge: a D700 DCA strip's letters follow a cue marked with its DCA after the desk first drew it (§39)")
{
    /*  THE LETTERS WERE WORKED OUT ONCE AND NEVER AGAIN until 2026-10-09: the
        document's revision, which says when to look again, is a number, and
        was read as text. Found by the knob above a DCA strip (namespace draft
        §50), whose starting mode is read off the same letters. */
    Desk desk;
    const auto d700 = desk.makeSurface ("d700", "The D700");
    const auto band = desk.makeDca ("Band");
    desk.pin (desk.strips[d700][0], band);

    desk.declare ({ desk.spec (d700, "d700", { "PORTBNK1", "PORTBNK2" }) },
                  { { "PORTBNK1", plugged ("D700 bank 1") }, { "PORTBNK2", plugged ("D700 bank 2") } });
    desk.state.documentRevision = desk.document.showRevision();
    desk.ticks (2);
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "dca")));

    const auto list = desk.document.createList ("Main").id;
    const auto rain = desk.document.createCue (list, 0, "media", "Rain").id;
    desk.set ("/godot/cue/" + rain + "/dca", band);

    //  What serve publishes every tick: the show's revision, which the mark moved.
    desk.state.documentRevision = desk.document.showRevision();

    desk.clear();
    desk.ticks (2);
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "dca A")));
}

TEST_CASE ("surface bridge: a D700 strip shows three native rows and a number, and never MCU's display")
{
    Desk desk;
    const auto d700 = desk.makeSurface ("d700", "The D700");
    const auto band = desk.makeDca ("Band");
    const auto& strips = desk.strips[d700];
    REQUIRE (strips.size() == 16u);
    desk.pin (strips[0], band);
    desk.pin (strips[9], band);

    const auto trim = "/godot/dca/" + band + "/trim";
    desk.write (trim, -6.2, "cli");

    desk.declare ({ desk.spec (d700, "d700", { "PORTBNK1", "PORTBNK2" }) },
                  { { "PORTBNK1", plugged ("D700 bank 1") }, { "PORTBNK2", plugged ("D700 bank 2") } });
    desk.tickOnce();

    const auto first = sentOn (desk.sink, "PORTBNK1");
    const auto second = sentOn (desk.sink, "PORTBNK2");

    //  The name in twelve; the level while it rides one; what it is for, in eight.
    CHECK (contains (first, surface::d700DisplayRow (0, 0, "Band")));
    CHECK (contains (first, midi::Bytes { 0xf0, 0x00, 0x00, 0x66, 0x14, 0x1a, 0x00, 0x02,
                                          '-', '6', '.', '2', ' ', 'd', 'B', ' ', ' ', ' ', ' ', ' ',
                                          0xf7 }));
    CHECK (contains (first, surface::d700DisplayRow3 (0, "dca")));

    CHECK (contains (first, surface::d700DisplayRow (1, 0, "free")));
    CHECK (contains (first, surface::d700DisplayRow (1, 1, "free")));
    CHECK (contains (first, surface::d700DisplayRow3 (1, "free")));

    //  THE SECOND BANK IS THE SECOND PORT: strip ten is element two there.
    CHECK (contains (second, surface::d700DisplayRow (1, 0, "Band")));
    CHECK (contains (second, surface::d700DisplayRow3 (1, "dca")));
    CHECK_FALSE (contains (first, surface::d700DisplayRow3 (1, "dca")));

    //  The numbers: no cue on any strip, so each strip's own.
    CHECK (contains (first, surface::d700TrackNumbers ({ 1, 2, 3, 4, 5, 6, 7, 8 })));
    CHECK (contains (second, surface::d700TrackNumbers ({ 9, 10, 11, 12, 13, 14, 15, 16 })));

    //  The ring dark: it does not repeat the fader (author, 2026-09-25).
    CHECK (contains (first, surface::d700Ring (0, 0, 2)));
    CHECK (contains (second, surface::d700Ring (1, 0, 2)));

    //  NEVER 0x12 ON A D700, and every SysEx one it survives.
    for (const auto& message : sysexOf (desk.sink))
    {
        CHECK (message[5] != 0x12);
        CHECK (surface::isSafeSysEx (message));
    }

    //  Nothing again while nothing changes; the level again when it does.
    desk.ticks (3);
    desk.clear();
    desk.ticks (2);
    CHECK (sysexOf (desk.sink).empty());

    desk.write (trim, -12.0);
    desk.clear();
    desk.tickOnce();

    const auto rows = sysexOf (desk.sink);
    CHECK (rows.size() == 2u);
    CHECK (contains (rows, surface::d700DisplayRow (0, 1, "-12.0 dB")));
    CHECK (contains (sentOn (desk.sink, "PORTBNK2"), surface::d700DisplayRow (1, 1, "-12.0 dB")));
}

TEST_CASE ("surface bridge: a D700 strip wears its cue's colour, blue last, re-asserted, never more than ten a second")
{
    Stage stage { "d700" };
    stage.set ("/godot/cue/" + stage.members[0] + "/colour", "#FF8000");
    stage.arm();

    /*  A CUE AIMED, so the colours are at full: with nothing aimed a rotary
        at rest is dimmed (namespace draft §30.5), which a case of its own
        pins. */
    surface::registerSurfaceCommands (stage.engine.commands(), stage.document, stage.table);
    REQUIRE (stage.engine.submit ("cli", "surface.aim", { osc::Value::string (stage.members[1]) }));
    stage.tickOnce();
    REQUIRE (stage.published ("/godot/surface/aim") == stage.members[1]);

    surface::SurfaceSpec spec;
    spec.id = stage.surfaceId;
    spec.profile = "d700";
    spec.ports = { "PORTBNK1", "PORTBNK2" };
    spec.strips = stage.strips;
    stage.bridge.declare ({ spec }, [] (const std::string& port) { return plugged (port); });
    stage.tickOnce();

    /*  THREE MESSAGES, red, green, then blue - the one that refreshes the
        ring - carrying #FF8000 as the LEDs are sent it: the 127, 64, 0 it is,
        shaped for their light (2026-09-25, `forTheLeds`). */
    const auto orange = surface::forTheLeds (surface::Rgb { 127, 64, 0 });
    CHECK (orange.green < 64);
    CHECK (colourOf (stage.sink, "PORTBNK1", 0x20)
             == std::vector<midi::Bytes> { { 0x91, 0x20, static_cast<std::uint8_t> (orange.red) },
                                           { 0x92, 0x20, static_cast<std::uint8_t> (orange.green) },
                                           { 0x93, 0x20, static_cast<std::uint8_t> (orange.blue) } });

    //  A clip with no colour authored is dark, and so is a free strip.
    CHECK (colourOf (stage.sink, "PORTBNK1", 0x21)
             == std::vector<midi::Bytes> { { 0x91, 0x21, 0 }, { 0x92, 0x21, 0 }, { 0x93, 0x21, 0 } });
    CHECK (colourOf (stage.sink, "PORTBNK2", 0x27).size() == 3u);

    //  And the display says what is on the strip.
    CHECK (contains (sentOn (stage.sink, "PORTBNK1"), surface::d700DisplayRow (0, 0, "Clip 0")));
    CHECK (contains (sentOn (stage.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "sampler")));

    /*  RE-ASSERTED EVERY TWO SECONDS, unchanged, because the firmware's idle
        animation takes an undriven LED back. */
    stage.sink.sent.clear();
    stage.ticks (static_cast<int> (surface::idleColourReassertTicks) - 1);
    CHECK (colourOf (stage.sink, "PORTBNK1", 0x20).empty());

    stage.tickOnce();
    CHECK (colourOf (stage.sink, "PORTBNK1", 0x20).size() == 3u);

    //  NEVER MORE THAN TEN A SECOND, however often the colour changes.
    stage.sink.sent.clear();

    for (int n = 0; n < 50; ++n)
    {
        stage.set ("/godot/cue/" + stage.members[0] + "/colour", n % 2 == 0 ? "#0000FF" : "#FF0000");
        stage.tickOnce();
    }

    const auto blues = std::count_if (stage.sink.sent.begin(), stage.sink.sent.end(),
                                      [] (const RecordingSink::Message& message)
                                      {
                                          return message.port == "PORTBNK1" && message.bytes.size() == 3
                                                   && message.bytes[0] == 0x93 && message.bytes[1] == 0x20;
                                      });

    CHECK (blues <= 10);
    CHECK (blues >= 5);
    CHECK (stage.bridge.refusedSysEx() == 0u);
}

TEST_CASE ("surface bridge: a sounding strip wears what it sounds like, and its authored colour when it stops")
{
    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;

    FakeTree fake;
    fake.text ("/godot/slot/STRIP001/role", "sampler");
    fake.text ("/godot/slot/STRIP001/word", "playing");
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00001/trim");
    fake.text ("/godot/slot/STRIP001/cue", "CUE00001");
    fake.text ("/godot/slot/STRIP001/holder", "RUN00001");
    fake.number ("/godot/run/RUN00001/trim", 0.0);
    fake.text ("/godot/run/RUN00001/timbre", "0 1 0.5");           // pure red
    fake.text ("/godot/cue/CUE00001/colour", "#0000FF");
    fake.text ("/godot/cue/CUE00001/name", "Rain");

    //  Aimed, so its colour at rest is at full (namespace draft §30.5).
    fake.text ("/godot/surface/aim", "CUE00001");

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "d700";
    spec.ports = { "PORTBNK1" };
    spec.strips = { "STRIP001" };
    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("D700"); });

    std::int64_t tick = 1;
    bridge.afterTick (fake.publish (tick), touches, tick);

    CHECK (colourOf (sink, "PORTBNK1", 0x20)
             == std::vector<midi::Bytes> { { 0x91, 0x20, 127 }, { 0x92, 0x20, 0 }, { 0x93, 0x20, 0 } });

    //  IT STOPS: the authored colour, as soon as the rate allows.
    fake.text ("/godot/slot/STRIP001/word", "armed");
    sink.sent.clear();

    for (tick = 2; tick <= 10; ++tick)
        bridge.afterTick (fake.publish (tick), touches, tick);

    CHECK (colourOf (sink, "PORTBNK1", 0x20)
             == std::vector<midi::Bytes> { { 0x91, 0x20, 0 }, { 0x92, 0x20, 0 }, { 0x93, 0x20, 127 } });

    /*  SOUNDING, WITH NO ANALYSIS YET: the authored colour stays - which is
        what is on the ring already, so nothing is sent. */
    fake.text ("/godot/slot/STRIP001/word", "playing");
    fake.text ("/godot/run/RUN00001/timbre", "");
    sink.sent.clear();

    for (tick = 11; tick <= 30; ++tick)
        bridge.afterTick (fake.publish (tick), touches, tick);

    CHECK (colourOf (sink, "PORTBNK1", 0x20).empty());
}

TEST_CASE ("surface bridge: a sounding strip's light is half its level and half how it moves, shaped for the LEDs")
{
    /*  The author, 2026-09-25, in three steps: the brightness modulated by
        the sound's variation; then more adaptive; then "The low level sounds
        with a little variation come out with as much variation in the lights
        as a more dynamic sound. Maybe make part of the LED level match the
        long term level of the music and the other 'half' the shorter term
        variations" - and "The white 'looks' louder". */
    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;

    FakeTree fake;
    fake.text ("/godot/slot/STRIP001/role", "sampler");
    fake.text ("/godot/slot/STRIP001/word", "playing");
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00001/trim");
    fake.text ("/godot/slot/STRIP001/cue", "CUE00001");
    fake.text ("/godot/slot/STRIP001/holder", "RUN00001");
    fake.number ("/godot/run/RUN00001/trim", 0.0);
    fake.text ("/godot/run/RUN00001/timbre", "0 1 0.5");           // pure red
    fake.text ("/godot/cue/CUE00001/name", "Rain");

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "d700";
    spec.ports = { "PORTBNK1" };
    spec.strips = { "STRIP001" };
    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("D700"); });

    //  The red of the LAST colour written since the sink was cleared: three notes a write.
    const auto redNow = [&sink]
    {
        const auto colour = colourOf (sink, "PORTBNK1", 0x20);
        return colour.size() >= 3u ? static_cast<int> (colour[colour.size() - 3][2]) : -1;
    };

    std::int64_t tick = 0;
    std::string run = "RUN00001";

    //  Some seconds of an envelope given tick by tick, to the run on the strip; the reds sent while it ran.
    const auto play = [&] (int ticks, const std::function<double (int)>& envelopeAt)
    {
        std::vector<int> reds;

        for (int n = 0; n < ticks; ++n)
        {
            ++tick;
            fake.text ("/godot/run/" + run + "/envelope", osc::formatDouble (envelopeAt (n)));
            sink.sent.clear();
            bridge.afterTick (fake.publish (tick), touches, tick);

            if (const auto red = redNow(); red >= 0)
                reds.push_back (red);
        }

        return reds;
    };

    const auto swing = [] (const std::vector<int>& reds)
    {
        return reds.empty() ? 0 : *std::max_element (reds.begin(), reds.end())
                                    - *std::min_element (reds.begin(), reds.end());
    };

    //  STEADY, THE LEVEL DECIDES: a loud bed glows well above a quiet one.
    auto loud = play (400, [] (int) { return -8.0; });
    REQUIRE_FALSE (loud.empty());
    const auto loudRest = loud.back();

    const auto onStrip = [&] (const std::string& id, const std::string& timbre)
    {
        run = id;
        fake.text ("/godot/slot/STRIP001/holder", id);                 // a new run starts afresh
        fake.text ("/godot/run/" + id + "/timbre", timbre);
    };

    onStrip ("RUN00002", "0 1 0.5");
    auto quiet = play (400, [] (int) { return -40.0; });
    onStrip ("RUN00001", "0 1 0.5");
    REQUIRE_FALSE (quiet.empty());
    const auto quietRest = quiet.back();

    CHECK (quietRest > 0);                                          // a glow, never dark
    CHECK (loudRest > quietRest + 30);

    //  A HIT on the loud bed flashes towards full.
    play (300, [] (int) { return -8.0; });
    const auto hit = play (6, [] (int) { return -2.0; });
    REQUIRE_FALSE (hit.empty());
    CHECK (hit.back() > loudRest + 20);

    /*  A QUIET SOUND THAT BARELY MOVES BARELY CHANGES, and a dynamic one
        swings: half a decibel of wobble is under the least that counts as a
        flash, six decibels is well over it. */
    onStrip ("RUN00003", "0 1 0.5");
    const auto still = play (600, [] (int n) { return -36.0 + ((n / 5) % 2 == 0 ? 0.5 : -0.5); });

    onStrip ("RUN00004", "0 1 0.5");
    const auto lively = play (600, [] (int n) { return -12.0 + ((n / 5) % 2 == 0 ? 6.0 : -6.0); });

    const auto late = [] (const std::vector<int>& reds)
    {
        return std::vector<int> (reds.begin() + static_cast<std::ptrdiff_t> (reds.size() / 2), reds.end());
    };

    CHECK (swing (late (still)) <= 8);
    CHECK (swing (late (lively)) >= 20);
    CHECK (swing (late (lively)) >= 3 * swing (late (still)));

    /*  WHITE IS HELD TO THE LIGHT BUDGET: a grey timbre lights all three
        channels, and each is sent far below what a pure colour of the same
        brightness gets - "the white looks louder". */
    onStrip ("RUN00005", "0 0 0.5");                                // no saturation: white
    play (400, [] (int) { return -8.0; });
    sink.sent.clear();
    play (6, [] (int) { return -8.0; });
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);

    const auto white = colourOf (sink, "PORTBNK1", 0x20);

    if (white.size() >= 3u)
    {
        const auto whiteRed = static_cast<int> (white[white.size() - 3][2]);
        CHECK (whiteRed < loudRest);
    }

    //  With no envelope yet, the colour is the timbre's, at full: a pure red is a full red.
    onStrip ("RUN00006", "0 1 0.5");
    fake.text ("/godot/run/RUN00006/envelope", "");
    sink.sent.clear();

    for (const auto end = tick + 18; tick <= end; ++tick)
        bridge.afterTick (fake.publish (tick), touches, tick);

    CHECK (redNow() == 127);
}

TEST_CASE ("surface bridge: MUTE on a sampler strip kills what it plays, like the running pane's cross")
{
    /*  The author, 2026-09-25: "Can the mute switch of a sampler fader be a
        kill switch for it? Not temporary muting, kill as the X in the active
        cue list panel." */
    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;

    FakeTree fake;
    fake.text ("/godot/slot/STRIP001/role", "sampler");
    fake.text ("/godot/slot/STRIP001/word", "playing");
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00001/trim");
    fake.text ("/godot/slot/STRIP001/cue", "CUE00001");
    fake.text ("/godot/slot/STRIP001/holder", "RUN00001");
    fake.number ("/godot/run/RUN00001/trim", 0.0);
    fake.text ("/godot/cue/CUE00001/name", "Rain");

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "d700";
    spec.ports = { "PORTBNK1" };
    spec.strips = { "STRIP001" };
    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("D700"); });

    std::vector<Event> submitted;
    const auto collect = [&submitted] (Event event)
    {
        submitted.push_back (std::move (event));
        return true;
    };

    std::int64_t tick = 1;
    bridge.afterTick (fake.publish (tick), touches, tick);

    //  MUTE on strip one, pressed and let go: one kill, of the run on it.
    bridge.arrived ("PORTBNK1", { 0x90, 0x10, 0x7f });
    bridge.arrived ("PORTBNK1", { 0x90, 0x10, 0x00 });
    bridge.beforeTick (collect, ++tick);

    REQUIRE (submitted.size() == 1u);
    CHECK (submitted[0].command == "run.kill");
    REQUIRE (submitted[0].args.size() == 1u);
    CHECK (submitted[0].args[0].getString() == "RUN00001");
    CHECK (submitted[0].origin == "surface:SURF0001");

    /*  AND THE RED LIGHT SAYS SO for half a second (author, 2026-09-25:
        "Can you flash for 0.5s the red mute switch to have feedback on the
        killed sample?"), then goes out. */
    const auto muteOn = midi::Bytes { 0x90, 0x10, 0x7f };
    const auto muteOff = midi::Bytes { 0x90, 0x10, 0x00 };

    sink.sent.clear();
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (contains (sentOn (sink, "PORTBNK1"), muteOn));

    const auto killedAt = tick;
    sink.sent.clear();

    while (tick < killedAt + surface::killFlashTicks - 1)
    {
        ++tick;
        bridge.afterTick (fake.publish (tick), touches, tick);
    }

    CHECK_FALSE (contains (sentOn (sink, "PORTBNK1"), muteOff));

    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (contains (sentOn (sink, "PORTBNK1"), muteOff));

    //  A member armed and waiting has nothing to kill: its fader is ready for the next touch.
    fake.text ("/godot/slot/STRIP001/word", "armed");
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    submitted.clear();

    bridge.arrived ("PORTBNK1", { 0x90, 0x10, 0x7f });
    bridge.beforeTick (collect, ++tick);
    CHECK (submitted.empty());

    //  And nothing killed lights nothing.
    sink.sent.clear();
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK_FALSE (contains (sentOn (sink, "PORTBNK1"), muteOn));

    //  Nor has a DCA strip: MUTE there is no temporary mute either, it is nothing.
    fake.text ("/godot/slot/STRIP001/word", "dca");
    fake.text ("/godot/slot/STRIP001/role", "dca");
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    submitted.clear();

    bridge.arrived ("PORTBNK1", { 0x90, 0x10, 0x7f });
    bridge.beforeTick (collect, ++tick);
    CHECK (submitted.empty());
}

TEST_CASE ("surface bridge: a sampler strip's meter is what left its run after the fader, the loudest since the last message")
{
    /*  The author, 2026-09-25: "On the sampler fader displays of the D700 can
        we have a post fader level meter too?" MCU's channel pressure, D0 and
        (strip << 4) | step, the step from `meterStepsDb`. */
    CHECK (surface::meterStepFor (-65.0) == 0);
    CHECK (surface::meterStepFor (-60.0) == 1);
    CHECK (surface::meterStepFor (-8.0) == 8);
    CHECK (surface::meterStepFor (-2.5) == 10);
    CHECK (surface::meterStepFor (0.0) == 11);
    CHECK (surface::meterStepFor (6.0) == 11);

    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;

    FakeTree fake;
    fake.text ("/godot/slot/STRIP001/role", "sampler");
    fake.text ("/godot/slot/STRIP001/word", "playing");
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00001/trim");
    fake.text ("/godot/slot/STRIP001/cue", "CUE00001");
    fake.text ("/godot/slot/STRIP001/holder", "RUN00001");
    fake.number ("/godot/run/RUN00001/trim", 0.0);
    fake.number ("/godot/run/RUN00001/meter", -8.0);

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "d700";
    spec.ports = { "PORTBNK1" };
    spec.strips = { "STRIP001" };
    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("D700"); });

    //  The steps strip one was sent, in order; 15 is the peak hold cleared.
    const auto stepsSent = [&sink]
    {
        std::vector<int> steps;

        for (const auto& message : sentOn (sink, "PORTBNK1"))
            if (message.size() == 2u && message[0] == 0xd0 && (message[1] >> 4) == 0)
                steps.push_back (message[1] & 0x0f);

        return steps;
    };

    //  A NEW RUN: its peak hold cleared, then its level - -8 dB lights eight steps of eleven.
    std::int64_t tick = 1;
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (stepsSent() == std::vector<int> { 15, 8 });

    /*  THE LOUDEST OF THE TICKS BETWEEN TWO MESSAGES, not the last: a
        transient between two sends still reaches the display. */
    sink.sent.clear();
    fake.number ("/godot/run/RUN00001/meter", -2.5);
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    fake.number ("/godot/run/RUN00001/meter", -20.0);
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (stepsSent().empty());

    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (stepsSent() == std::vector<int> { 10 });

    //  Sent again at the rate while it sounds, even unchanged: a Mackie meter falls by itself.
    sink.sent.clear();

    for (int i = 0; i < surface::meterEveryTicks; ++i)
    {
        ++tick;
        bridge.afterTick (fake.publish (tick), touches, tick);
    }

    CHECK (stepsSent() == std::vector<int> { 5 });     // -20 dB: past -24, short of -18

    //  STOPPED: dark once, the hold cleared, and then nothing more.
    sink.sent.clear();
    fake.text ("/godot/slot/STRIP001/word", "armed");
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (stepsSent() == std::vector<int> { 0, 15 });

    sink.sent.clear();

    for (int i = 0; i < 2 * surface::meterEveryTicks; ++i)
    {
        ++tick;
        bridge.afterTick (fake.publish (tick), touches, tick);
    }

    CHECK (stepsSent().empty());

    //  A DCA strip has no meter: it holds no run.
    fake.text ("/godot/slot/STRIP001/role", "dca");
    fake.text ("/godot/slot/STRIP001/word", "playing");
    sink.sent.clear();
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (stepsSent().empty());
}

TEST_CASE ("surface bridge: a pool's strip names the pool and the clip its last press started, and meters what sounds under it (§168)")
{
    /*  A POOL ON A STRIP (namespace draft §168): the strip holds the pool's
        run, whose meter the engine makes the loudest of its clips, and whose
        `member` row is the clip its last press started. */
    for (const auto* profile : { "d700", "mcu" })
    {
        INFO (profile);
        const auto d700 = std::string (profile) == "d700";

        RecordingSink sink;
        surface::SurfaceTable table;
        surface::SurfaceBridge bridge { sink, table };
        tree::TouchTable touches;

        FakeTree fake;
        fake.text ("/godot/slot/STRIP001/role", "sampler");
        fake.text ("/godot/slot/STRIP001/word", "armed");
        fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00001/trim");
        fake.text ("/godot/slot/STRIP001/cue", "POOL0001");
        fake.text ("/godot/slot/STRIP001/holder", "RUN00001");
        fake.text ("/godot/cue/POOL0001/name", "Cheers");
        fake.text ("/godot/cue/POOL0001/mode", "pool");
        fake.text ("/godot/cue/HIT00001/name", "Big one");
        fake.number ("/godot/run/RUN00001/trim", 0.0);
        fake.number ("/godot/run/RUN00001/meter", -120.0);

        surface::SurfaceSpec spec;
        spec.id = "SURF0001";
        spec.profile = profile;
        spec.ports = { "PORTBNK1" };
        spec.strips = { "STRIP001" };
        bridge.declare ({ spec }, [] (const std::string&) { return plugged ("Desk"); });

        std::int64_t tick = 1;
        bridge.afterTick (fake.publish (tick), touches, tick);

        auto sent = sentOn (sink, "PORTBNK1");

        //  ARMED, NOT PRESSED: the pool's name, and "pool" where a D700 says what the strip is for.
        if (d700)
        {
            CHECK (contains (sent, surface::d700DisplayRow (0, 0, "Cheers")));
            CHECK (contains (sent, surface::d700DisplayRow3 (0, "pool")));
        }
        else
        {
            CHECK (contains (sent, surface::lcdCell (0x14, 0, 0, "Cheers")));
            CHECK (contains (sent, surface::lcdCell (0x14, 1, 0, "armed")));
        }

        //  PRESSED: the clip it started is named beside the pool, and its meter lights.
        sink.sent.clear();
        fake.text ("/godot/slot/STRIP001/word", "playing");
        fake.text ("/godot/run/RUN00001/member", "HIT00001");
        fake.number ("/godot/run/RUN00001/meter", -8.0);
        ++tick;
        bridge.afterTick (fake.publish (tick), touches, tick);
        sent = sentOn (sink, "PORTBNK1");

        if (d700)
            CHECK (contains (sent, surface::d700DisplayRow3 (0, "Big one")));
        else
            CHECK (contains (sent, surface::lcdCell (0x14, 1, 0, "Big one")));

        const auto metered = std::any_of (sent.begin(), sent.end(), [] (const midi::Bytes& message)
                                          {
                                              return message.size() == 2u && message[0] == 0xd0 && message[1] == 8;
                                          });
        CHECK (metered);

        //  The pool's own name stays on the first row: nothing sent there again.
        if (d700)
            CHECK_FALSE (contains (sent, surface::d700DisplayRow (0, 0, "Big one")));
        else
            CHECK_FALSE (contains (sent, surface::lcdCell (0x14, 0, 0, "Big one")));

        //  A cue on the strip that is no pool is named as ever, whatever a `member` row says.
        sink.sent.clear();
        fake.text ("/godot/cue/POOL0001/mode", "sampler");
        ++tick;
        bridge.afterTick (fake.publish (tick), touches, tick);
        sent = sentOn (sink, "PORTBNK1");

        if (d700)
            CHECK (contains (sent, surface::d700DisplayRow3 (0, "sampler")));
        else
            CHECK (contains (sent, surface::lcdCell (0x14, 1, 0, "playing")));
    }
}

TEST_CASE ("surface bridge: SOLO solos the strip's clip and says where the solo is; REC sets where its fader starts")
{
    /*  The author, 2026-09-25: "The solo switch blink before the sample is
        triggered. Stays on while it plays and is turned off once the sample
        has finished playing or is stopped." And: "Pressing Rec on a sampler
        fader sets the starting level. Confirm with a LED pulse." */
    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;

    FakeTree fake;
    fake.text ("/godot/slot/STRIP001/role", "sampler");
    fake.text ("/godot/slot/STRIP001/word", "armed");
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00001/trim");
    fake.text ("/godot/slot/STRIP001/cue", "CUE00001");
    fake.text ("/godot/slot/STRIP001/holder", "RUN00001");
    fake.number ("/godot/run/RUN00001/trim", -6.5);
    fake.put ("/godot/run/RUN00001/solo", osc::Value::boolean (false), 'T');

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "d700";
    spec.ports = { "PORTBNK1" };
    spec.strips = { "STRIP001" };
    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("D700"); });

    std::vector<Event> submitted;
    const auto collect = [&submitted] (Event event)
    {
        submitted.push_back (std::move (event));
        return true;
    };

    std::int64_t tick = 1;
    bridge.afterTick (fake.publish (tick), touches, tick);

    //  SOLO on strip one: `run.solo` on the run it holds, as a toggle.
    bridge.arrived ("PORTBNK1", { 0x90, 0x08, 0x7f });
    bridge.arrived ("PORTBNK1", { 0x90, 0x08, 0x00 });
    bridge.beforeTick (collect, ++tick);

    REQUIRE (submitted.size() == 1u);
    CHECK (submitted[0].command == "run.solo");
    REQUIRE (submitted[0].args.size() == 1u);
    CHECK (submitted[0].args[0].getString() == "RUN00001");

    /*  ITS LIGHT: blinking while the soloed clip waits for its start - on
        and off by the bridge, never MCU's own flash, which a D700 shows lit
        ("Solo could be blinking before the sample is started") ... */
    const auto soloOn = midi::Bytes { 0x90, 0x08, 0x7f };
    const auto soloOff = midi::Bytes { 0x90, 0x08, 0x00 };

    const auto soloSent = [&sink]
    {
        std::vector<midi::Bytes> messages;

        for (const auto& message : sentOn (sink, "PORTBNK1"))
            if (message.size() == 3u && message[0] == 0x90 && message[1] == 0x08)
                messages.push_back (message);

        return messages;
    };

    fake.put ("/godot/run/RUN00001/solo", osc::Value::boolean (true), 'T');
    sink.sent.clear();

    for (std::int64_t i = 0; i < 2 * surface::blinkHalfTicks; ++i)
    {
        ++tick;
        bridge.afterTick (fake.publish (tick), touches, tick);
    }

    CHECK (contains (soloSent(), soloOn));
    CHECK (contains (soloSent(), soloOff));
    CHECK_FALSE (contains (soloSent(), midi::Bytes { 0x90, 0x08, 0x01 }));

    //  ... lit, steadily, while it sounds ...
    fake.text ("/godot/slot/STRIP001/word", "playing");
    sink.sent.clear();

    for (std::int64_t i = 0; i < 2 * surface::blinkHalfTicks; ++i)
    {
        ++tick;
        bridge.afterTick (fake.publish (tick), touches, tick);
    }

    CHECK_FALSE (contains (soloSent(), soloOff));
    CHECK ((soloSent().empty() || soloSent().back() == soloOn));

    //  ... and dark once the engine has let the solo go with the clip.
    fake.put ("/godot/run/RUN00001/solo", osc::Value::boolean (false), 'T');
    fake.text ("/godot/slot/STRIP001/word", "stopping");
    sink.sent.clear();
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (contains (sentOn (sink, "PORTBNK1"), soloOff));

    /*  REC: the fader's level becomes the member's starting level - one
        write to the show - and its light is on for a moment. */
    submitted.clear();
    bridge.arrived ("PORTBNK1", { 0x90, 0x00, 0x7f });
    bridge.arrived ("PORTBNK1", { 0x90, 0x00, 0x00 });
    bridge.beforeTick (collect, ++tick);

    REQUIRE (submitted.size() == 1u);
    CHECK (submitted[0].command == "node.set");
    REQUIRE (submitted[0].args.size() == 2u);
    CHECK (submitted[0].args[0].getString() == "/godot/cue/CUE00001/initialLevel");
    CHECK (submitted[0].args[1].asDouble() == doctest::Approx (-6.5));

    const auto recOn = midi::Bytes { 0x90, 0x00, 0x7f };
    const auto recOff = midi::Bytes { 0x90, 0x00, 0x00 };

    sink.sent.clear();
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (contains (sentOn (sink, "PORTBNK1"), recOn));

    const auto setAt = tick;
    sink.sent.clear();

    while (tick < setAt + surface::startLevelFlashTicks)
    {
        ++tick;
        bridge.afterTick (fake.publish (tick), touches, tick);
    }

    CHECK (contains (sentOn (sink, "PORTBNK1"), recOff));

    //  A LOCKED SHOW takes no edit, so REC writes nothing and lights nothing.
    fake.put ("/godot/document/locked", osc::Value::boolean (true), 'T');
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);

    submitted.clear();
    bridge.arrived ("PORTBNK1", { 0x90, 0x00, 0x7f });
    bridge.beforeTick (collect, ++tick);
    CHECK (submitted.empty());

    sink.sent.clear();
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK_FALSE (contains (sentOn (sink, "PORTBNK1"), recOn));

    //  And a DCA strip has no clip to solo and no start to set.
    fake.put ("/godot/document/locked", osc::Value::boolean (false), 'T');
    fake.text ("/godot/slot/STRIP001/role", "dca");
    fake.text ("/godot/slot/STRIP001/word", "dca");
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);

    submitted.clear();
    bridge.arrived ("PORTBNK1", { 0x90, 0x08, 0x7f });
    bridge.arrived ("PORTBNK1", { 0x90, 0x00, 0x7f });
    bridge.beforeTick (collect, ++tick);
    CHECK (submitted.empty());
}

TEST_CASE ("surface bridge: a sampler strip's ring is its clip's progress, and empty when nothing sounds")
{
    /*  The author, 2026-09-25, of a progress bar for a playing clip: "So use
        the rotary LED ring then" - the white bar at the top of the D700's
        screen being its SELECT mark, which is on or off and nothing between. */
    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;

    FakeTree fake;
    fake.text ("/godot/slot/STRIP001/role", "sampler");
    fake.text ("/godot/slot/STRIP001/word", "playing");
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00001/trim");
    fake.text ("/godot/slot/STRIP001/cue", "CUE00001");
    fake.text ("/godot/slot/STRIP001/holder", "RUN00001");
    fake.number ("/godot/run/RUN00001/trim", 0.0);
    fake.number ("/godot/cue/CUE00001/duration", 70.0);
    fake.number ("/godot/cue/CUE00001/startOffset", 10.0);
    fake.number ("/godot/run/RUN00001/position", 40.0);

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "d700";
    spec.ports = { "PORTBNK1" };
    spec.strips = { "STRIP001" };
    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("D700"); });

    //  HALF WAY through what it plays - ten seconds in to seventy - is half the ring.
    std::int64_t tick = 1;
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (contains (sentOn (sink, "PORTBNK1"), surface::d700Ring (0, 64, 2)));

    //  At its end, the whole ring.
    sink.sent.clear();
    fake.number ("/godot/run/RUN00001/position", 70.0);
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (contains (sentOn (sink, "PORTBNK1"), surface::d700Ring (0, 127, 2)));

    //  NOTHING SOUNDING, nothing drawn: armed and waiting for its touch, the ring is empty.
    sink.sent.clear();
    fake.text ("/godot/slot/STRIP001/word", "armed");
    ++tick;
    bridge.afterTick (fake.publish (tick), touches, tick);
    CHECK (contains (sentOn (sink, "PORTBNK1"), surface::d700Ring (0, 0, 2)));
}

TEST_CASE ("surface bridge: a clip re-armed after REC flies its fader to the new start, and stays there")
{
    /*  The author, 2026-09-25: "After using the Rec track button, the fader
        reverts to the old initial level and jumps to the new one when
        triggered." The session log's sequence: a clip playing at 0 dB, the
        fader ridden down to -10.7 and let go, REC, MUTE, the member armed
        again at -10.7. */
    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;

    FakeTree fake;
    fake.text ("/godot/slot/STRIP001/role", "sampler");
    fake.text ("/godot/slot/STRIP001/word", "armed");
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00001/trim");
    fake.text ("/godot/slot/STRIP001/cue", "CUE00001");
    fake.text ("/godot/slot/STRIP001/holder", "RUN00001");
    fake.number ("/godot/run/RUN00001/trim", 0.0);

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "d700";
    spec.ports = { "PORTBNK1" };
    spec.strips = { "STRIP001" };
    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("D700"); });

    std::vector<Event> submitted;
    const auto collect = [&submitted] (Event event)
    {
        submitted.push_back (std::move (event));
        return true;
    };

    std::int64_t tick = 1;
    const auto settle = [&] (int ticks)
    {
        for (int i = 0; i < ticks; ++i)
        {
            ++tick;
            bridge.beforeTick (collect, tick);

            for (const auto& event : submitted)
                if (event.command == "node.touch")
                    touches.touch (event.origin, event.args[0].getString());
                else if (event.command == "node.release")
                    touches.release (event.origin, event.args[0].getString());
                else if (event.command == "node.set")
                    if (event.args[0].getString().find ("/trim") != std::string::npos)
                        fake.number (event.args[0].getString(), event.args[1].asDouble());

            submitted.clear();
            bridge.afterTick (fake.publish (tick), touches, tick);
        }
    };

    settle (30);                                                //  the fader at 0 dB, armed
    const auto zeroAt = surface::fourteenBitForDb (0.0, surface::FaderLaw::d700);
    const auto newAt = surface::fourteenBitForDb (-10.7, surface::FaderLaw::d700);

    fake.text ("/godot/slot/STRIP001/word", "playing");
    settle (2);

    //  THE RIDE: a finger on it, down to -10.7, let go.
    bridge.arrived ("PORTBNK1", { 0x90, 0x68, 0x7f });
    bridge.arrived ("PORTBNK1", { 0xe0, static_cast<std::uint8_t> (newAt & 0x7f),
                                  static_cast<std::uint8_t> (newAt >> 7) });
    settle (2);
    bridge.arrived ("PORTBNK1", { 0x90, 0x68, 0x00 });
    sink.sent.clear();
    settle (40);

    /*  LET GO, THE LEVEL GOES AT ONCE AND THREE TIMES MORE, a fifth of a
        second apart: the first can reach a D700 too soon to count. */
    {
        const auto sent = motorMoves (sink, "PORTBNK1", 0);
        CHECK (sent.size() == 1u + static_cast<std::size_t> (surface::motorReasserts));

        for (const auto position : sent)
            CHECK (std::abs (position - newAt) <= 2);
    }

    /*  AND THE D700 PUTS THE FADER BACK where the host last put it before -
        the old start - and says so, untouched. Believed, and the fader is
        flown back to the level the engine has. */
    sink.sent.clear();
    bridge.arrived ("PORTBNK1", { 0xe0, static_cast<std::uint8_t> (zeroAt & 0x7f),
                                  static_cast<std::uint8_t> (zeroAt >> 7) });
    settle (10);
    {
        const auto back = motorMoves (sink, "PORTBNK1", 0);
        REQUIRE_FALSE (back.empty());
        CHECK (std::abs (back.back() - newAt) <= 2);
    }

    //  A report close to where it was sent is the motor settling: nothing chases it.
    sink.sent.clear();
    bridge.arrived ("PORTBNK1", { 0xe0, static_cast<std::uint8_t> ((newAt - 20) & 0x7f),
                                  static_cast<std::uint8_t> ((newAt - 20) >> 7) });
    settle (5);
    CHECK (motorMoves (sink, "PORTBNK1", 0).empty());

    //  REC, then MUTE: the run ends, the strip is free a tick, and the member comes back at -10.7.
    bridge.arrived ("PORTBNK1", { 0x90, 0x00, 0x7f });
    settle (2);
    fake.text ("/godot/slot/STRIP001/word", "stopping");
    settle (2);
    fake.text ("/godot/slot/STRIP001/word", "free");
    fake.text ("/godot/slot/STRIP001/target", "");
    fake.text ("/godot/slot/STRIP001/holder", "");
    settle (1);
    fake.text ("/godot/slot/STRIP001/word", "armed");
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00002/trim");
    fake.text ("/godot/slot/STRIP001/holder", "RUN00002");
    fake.number ("/godot/run/RUN00002/trim", surface::dbForFourteenBit (newAt, surface::FaderLaw::d700));

    sink.sent.clear();
    settle (40);

    const auto moves = motorMoves (sink, "PORTBNK1", 0);
    MESSAGE ("zero " << zeroAt << " new " << newAt << " moves " << moves.size()
                     << " last " << (moves.empty() ? -1 : moves.back()));

    //  THE FADER ENDS WHERE THE ENGINE SAYS: the new start, not the old one.
    REQUIRE_FALSE (moves.empty());
    CHECK (std::abs (moves.back() - newAt) <= 2);
}

TEST_CASE ("surface bridge: only a touched fader writes a level - the motor's own report is no hand")
{
    /*  The author, 2026-09-25: "The rec is using the wrong fader curve. Each
        press lowers the level from where it was recorded." The session log
        said why: a clip re-armed at -8.75 dB was written -11.08 by the D700
        reporting its motor on the way up, with no touch, and REC kept that. */
    Desk desk;
    const auto d700 = desk.makeSurface ("d700", "The D700");
    const auto band = desk.makeDca ("Band");
    desk.pin (desk.strips[d700][0], band);

    desk.declare ({ desk.spec (d700, "d700", { "PORTBNK1", "PORTBNK2" }) },
                  { { "PORTBNK1", plugged ("D700 bank 1") }, { "PORTBNK2", plugged ("D700 bank 2") } });
    desk.ticks (3);
    desk.clear();

    //  THE MOTOR'S REPORT: a position and no touch - nothing written.
    desk.arrive ("PORTBNK1", { 0xe0, 0x70, 0x45 });
    desk.tickOnce();
    CHECK (desk.submitted.empty());

    //  THE HAND'S: touched, then moved - written.
    desk.arrive ("PORTBNK1", { 0x90, 0x68, 0x7f });
    desk.arrive ("PORTBNK1", { 0xe0, 0x70, 0x45 });
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 2u);
    CHECK (desk.submitted[0].command == "node.touch");
    CHECK (desk.submitted[1].command == "node.set");

    //  Lifted, the fader's reports are the motor's again.
    desk.arrive ("PORTBNK1", { 0x90, 0x68, 0x00 });
    desk.tickOnce();
    desk.clear();

    desk.arrive ("PORTBNK1", { 0xe0, 0x00, 0x30 });
    desk.tickOnce();
    CHECK (desk.submitted.empty());
}

TEST_CASE ("surface bridge: a hand resting through a handover lets go of the old node, and touches the new one only by landing again")
{
    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;

    FakeTree fake;
    fake.text ("/godot/slot/STRIP001/role", "sampler");
    fake.text ("/godot/slot/STRIP001/word", "armed");
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00001/trim");
    fake.number ("/godot/run/RUN00001/trim", -120.0);

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "mcu";
    spec.ports = { "PORTMCU1" };
    spec.strips = { "STRIP001" };
    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("Desk"); });
    bridge.afterTick (fake.publish (1), touches, 1);

    std::vector<Event> events;
    const surface::SurfaceBridge::Submit recording = [&events] (Event event)
    {
        events.push_back (std::move (event));
        return true;
    };

    REQUIRE (bridge.arrived ("PORTMCU1", { 0x90, 0x68, 0x7f }));
    bridge.beforeTick (recording, 2);

    REQUIRE (events.size() == 1u);
    CHECK (events[0].command == "node.touch");
    CHECK (events[0].args[0].getString() == "/godot/run/RUN00001/trim");

    /*  THE CLIP ENDS AND THE MEMBER IS ARMED AGAIN: a new run under the same
        finger. A touch starts a sampler clip (author, 2026-09-23), so the
        finger that did not move must not touch the new run - it lets go of the
        old one and holds nothing. */
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00002/trim");
    fake.number ("/godot/run/RUN00002/trim", -120.0);
    bridge.afterTick (fake.publish (2), touches, 2);

    events.clear();
    bridge.beforeTick (recording, 3);

    REQUIRE (events.size() == 1u);
    CHECK (events[0].command == "node.release");
    CHECK (events[0].args[0].getString() == "/godot/run/RUN00001/trim");

    //  Nor on any tick after, while the hand stays where it is.
    events.clear();
    bridge.beforeTick (recording, 4);
    CHECK (events.empty());

    //  WHAT IT MOVES GOES TO THE NEW RUN, a ride with no touch, which starts nothing.
    REQUIRE (bridge.arrived ("PORTMCU1", surface::faderPosition (0, 9000)));
    bridge.beforeTick (recording, 5);

    REQUIRE (events.size() == 1u);
    CHECK (events[0].command == "node.set");
    CHECK (events[0].args[0].getString() == "/godot/run/RUN00002/trim");

    //  Lifted, nothing is held to give back; landing again touches the new run.
    events.clear();
    REQUIRE (bridge.arrived ("PORTMCU1", { 0x90, 0x68, 0x00 }));
    bridge.beforeTick (recording, 6);
    CHECK (events.empty());

    REQUIRE (bridge.arrived ("PORTMCU1", { 0x90, 0x68, 0x7f }));
    bridge.beforeTick (recording, 7);

    REQUIRE (events.size() == 1u);
    CHECK (events[0].command == "node.touch");
    CHECK (events[0].args[0].getString() == "/godot/run/RUN00002/trim");

    for (const auto& event : events)
        CHECK (event.origin == "surface:SURF0001");
}

//==============================================================================
TEST_CASE ("surface bridge: a surface nobody can reach is neither driven nor heard, and says why")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto band = desk.makeDca ("Band");
    desk.pin (desk.strips[mcu][0], band);

    const auto spec = desk.spec (mcu, "mcu", { "PORTMCU1" });
    const auto base = "/godot/surface/" + mcu + "/";

    //  NO DEVICE BEHIND THE PORT.
    surface::PortState unplugged;
    unplugged.name = "Desk port";

    CHECK (desk.declare ({ spec }, { { "PORTMCU1", unplugged } }));
    desk.ticks (3);

    CHECK (desk.sink.sent.empty());
    CHECK (desk.published (base + "connected") == "false");
    CHECK (desk.published (base + "problem") == "the port \"Desk port\" has no device behind it");

    //  Owned all the same - no trigger fires on a surface's traffic - and dropped.
    CHECK (desk.bridge.arrived ("PORTMCU1", { 0xe0, 0x00, 0x40 }));
    desk.tickOnce();
    CHECK (desk.submitted.empty());

    //  RX OFF: nothing it sends is heard.
    auto deaf = plugged ("Desk port");
    deaf.rx = false;

    CHECK (desk.declare ({ spec }, { { "PORTMCU1", deaf } }));
    desk.tickOnce();
    CHECK (desk.published (base + "problem") == "the port \"Desk port\" has rx turned off");
    CHECK (desk.bridge.arrived ("PORTMCU1", { 0xe0, 0x00, 0x40 }));
    desk.tickOnce();
    CHECK (desk.submitted.empty());
    CHECK (desk.sink.sent.empty());

    //  TX OFF: nothing is sent to it.
    auto mute = plugged ("Desk port");
    mute.tx = false;

    CHECK (desk.declare ({ spec }, { { "PORTMCU1", mute } }));
    desk.ticks (3);
    CHECK (desk.published (base + "problem") == "the port \"Desk port\" has tx turned off");
    CHECK (desk.sink.sent.empty());

    //  NO PORT AT ALL.
    CHECK (desk.declare ({ desk.spec (mcu, "mcu", {}) }, {}));
    desk.tickOnce();
    CHECK (desk.published (base + "problem") == "an mcu surface needs its ports: none is declared");
    CHECK (desk.published (base + "connected") == "false");

    //  PLUGGED IN: connected, asked who it is, and painted whole.
    CHECK (desk.declare ({ spec }, { { "PORTMCU1", plugged ("Desk port") } }));
    desk.tickOnce();

    CHECK (desk.published (base + "connected") == "true");
    CHECK (desk.published (base + "problem").empty());

    const auto sent = sentOn (desk.sink, "PORTMCU1");
    REQUIRE_FALSE (sent.empty());
    CHECK (sent.front() == surface::deviceQuery (0x14));
    CHECK_FALSE (motorMoves (desk.sink, "PORTMCU1", 0).empty());
    CHECK (contains (sent, surface::lcdCell (0x14, 0, 0, "Band")));

    //  A declaration that changes nothing changes nothing, and repaints nothing.
    desk.ticks (3);
    CHECK_FALSE (desk.declare ({ spec }, { { "PORTMCU1", plugged ("Desk port") } }));
    desk.clear();
    desk.ticks (3);
    CHECK (desk.sink.sent.empty());
}

TEST_CASE ("surface bridge: a surface that goes lets go of what its hands held")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto band = desk.makeDca ("Band");
    desk.pin (desk.strips[mcu][0], band);

    const auto spec = desk.spec (mcu, "mcu", { "PORTMCU1" });
    const auto trim = "/godot/dca/" + band + "/trim";
    const auto origin = "surface:" + mcu;

    desk.declare ({ spec }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (2);

    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });
    desk.tickOnce();
    REQUIRE (desk.touches.isHeld (origin, trim));

    /*  UNPLUGGED MID-GESTURE. A surface that vanished cannot let go, and a
        touch left behind would keep the trim gated for the rest of the show
        (PRD §3.16) - so the bridge gives it back for it. */
    surface::PortState gone;
    gone.name = "Desk port";
    desk.declare ({ spec }, { { "PORTMCU1", gone } });

    desk.clear();
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "node.releaseAll");
    CHECK (desk.submitted[0].origin == origin);
    CHECK_FALSE (desk.touches.isHeld (origin, trim));
}

TEST_CASE ("surface bridge: a port put on another device starts its surface again")
{
    /*  The author, 2026-11-03, putting a Mackie where the D700 had been: the
        port is the same, connected before and after, and the surface the same
        shape - so the bridge kept what it had sent the unit that left, and the
        one that came was sent nothing until a value moved. A port bound again
        is a unit that knows nothing (§4.9): let go of its hands, asked who it
        is, and painted whole. */
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto band = desk.makeDca ("Band");
    desk.pin (desk.strips[mcu][0], band);

    const auto spec = desk.spec (mcu, "mcu", { "PORTMCU1" });
    const auto trim = "/godot/dca/" + band + "/trim";
    const auto origin = "surface:" + mcu;

    desk.declare ({ spec }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (3);

    //  A hand on the first fader, on the unit about to leave.
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });
    desk.tickOnce();
    REQUIRE (desk.touches.isHeld (origin, trim));

    //  The same declaration again repaints nothing (the rule a rotary's edit needs).
    CHECK_FALSE (desk.declare ({ spec }, { { "PORTMCU1", plugged ("Desk port") } }));
    desk.clear();
    desk.ticks (2);
    CHECK (desk.sink.sent.empty());

    //  BOUND AGAIN, to whatever is behind it now - and only then declared.
    desk.bridge.portsRebound ({ "PORTMCU1" });
    desk.declare ({ spec }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.clear();
    desk.tickOnce();

    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "node.releaseAll");
    CHECK_FALSE (desk.touches.isHeld (origin, trim));

    const auto sent = sentOn (desk.sink, "PORTMCU1");
    REQUIRE_FALSE (sent.empty());
    CHECK (sent.front() == surface::deviceQuery (0x14));
    CHECK_FALSE (motorMoves (desk.sink, "PORTMCU1", 0).empty());
    CHECK (contains (sent, surface::lcdCell (0x14, 0, 0, "Band")));

    //  A port no surface is on starts nothing - once the motors have got where they were going.
    desk.ticks (20);
    desk.clear();
    desk.bridge.portsRebound ({ "PORTOTHER" });
    desk.declare ({ spec }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (2);
    CHECK (desk.submitted.empty());
    CHECK (desk.sink.sent.empty());
}

namespace
{
    /*  A MACKIE OF EIGHT FADERS WITH TWENTY STRIPS (namespace draft §127): strip
        k on cue "Clip k", sounding, its fader riding its run's trim. */
    struct BankedDesk
    {
        BankedDesk()
        {
            spec.id = "SURF0001";
            spec.profile = "mcu";
            spec.ports = { "PORTMCU1" };

            for (int k = 1; k <= 20; ++k)
            {
                const auto two = (k < 10 ? "0" : "") + std::to_string (k);
                const auto strip = "STRIP0" + two;
                const auto slot = "/godot/slot/" + strip + "/";
                const auto run = "RUN000" + two;

                spec.strips.push_back (strip);
                fake.text (slot + "role", "sampler");
                fake.text (slot + "word", "playing");
                fake.text (slot + "target", "/godot/run/" + run + "/trim");
                fake.text (slot + "cue", "CUE000" + two);
                fake.text (slot + "holder", run);
                fake.number ("/godot/run/" + run + "/trim", -6.0);
                fake.text ("/godot/cue/CUE000" + two + "/name", "Clip " + two);
            }

            bridge.declare ({ spec }, [] (const std::string&) { return plugged ("X-Touch"); });
            after();
        }

        void after()
        {
            bridge.afterTick (fake.publish (tick), touches, tick);
            ++tick;
        }

        void press (int note)
        {
            REQUIRE (bridge.arrived ("PORTMCU1", { 0x90, static_cast<std::uint8_t> (note), 0x7f }));
            REQUIRE (bridge.arrived ("PORTMCU1", { 0x90, static_cast<std::uint8_t> (note), 0x00 }));
            bridge.beforeTick (collect, tick);
        }

        bool shows (int element, const std::string& name) const
        {
            return contains (sentOn (sink, "PORTMCU1"), surface::lcdCell (0x14, 0, element, name));
        }

        //  Nothing sent but the meters, which a Mackie is sent again and again as they fall.
        bool quiet() const
        {
            return std::all_of (sink.sent.begin(), sink.sent.end(), [] (const RecordingSink::Message& message)
                                { return ! message.bytes.empty() && (message.bytes[0] & 0xf0) == 0xd0; });
        }

        bool says (char left, char right) const
        {
            const auto sent = sentOn (sink, "PORTMCU1");
            return contains (sent, *surface::assignmentDigit (0, left))
                && contains (sent, *surface::assignmentDigit (1, right));
        }

        RecordingSink sink;
        surface::SurfaceTable table;
        surface::SurfaceBridge bridge { sink, table };
        tree::TouchTable touches;
        FakeTree fake;
        surface::SurfaceSpec spec;
        std::vector<Event> submitted;
        std::int64_t tick = 1;

        surface::SurfaceBridge::Submit collect = [this] (Event event)
        {
            submitted.push_back (std::move (event));
            return true;
        };
    };
}

TEST_CASE ("surface bridge: a Mackie with more strips than faders shows them a bank at a time")
{
    /*  The author, 2026-11-03, with an X-Touch in hand: "having a bunch of
        faders for the sampler, some for cue DCA and some for the output DCA
        won't fit on 8 faders" - PRD §3.9d decided. The strips in their order,
        eight at a time; BANK left and right move between them. */
    BankedDesk desk;

    //  BANK ONE: the first eight, "b1" on the display, only the right arrow lit.
    CHECK (desk.shows (0, "Clip 01"));
    CHECK (desk.shows (7, "Clip 08"));
    CHECK_FALSE (desk.shows (0, "Clip 09"));
    CHECK (desk.says ('b', '1'));
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::led (0x2e, surface::Led::off)));
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::led (0x2f, surface::Led::on)));

    //  LEFT AT THE FIRST does nothing - once the motors have got where they were going.
    for (int n = 0; n < 20; ++n)
        desk.after();

    desk.sink.sent.clear();
    desk.press (0x2e);
    desk.after();
    CHECK (desk.quiet());

    //  BANK RIGHT: strips nine to sixteen, sent whole - the names and the motors.
    desk.press (0x2f);
    desk.after();

    CHECK (desk.shows (0, "Clip 09"));
    CHECK (desk.shows (7, "Clip 16"));
    CHECK_FALSE (motorMoves (desk.sink, "PORTMCU1", 0).empty());
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), *surface::assignmentDigit (1, '2')));
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::led (0x2e, surface::Led::on)));

    //  A FADER IS THE STRIP IT SHOWS: the first one's touch takes strip nine's trim.
    REQUIRE (desk.bridge.arrived ("PORTMCU1", { 0x90, 0x68, 0x7f }));
    REQUIRE (desk.bridge.arrived ("PORTMCU1", { 0xe0, 0x00, 0x40 }));
    desk.bridge.beforeTick (desk.collect, desk.tick);

    const auto touches = named (desk.submitted, "node.touch");
    REQUIRE (touches.size() == 1u);
    CHECK (touches[0].args[0].getString() == "/godot/run/RUN00009/trim");

    //  NEVER UNDER A HAND (BFN): the bank stays while the fader is held.
    desk.after();
    desk.sink.sent.clear();
    desk.press (0x2f);
    desk.after();
    CHECK_FALSE (desk.shows (0, "Clip 17"));

    //  Let go, and it moves: the short last bank, four strips and four dark, the right arrow out.
    REQUIRE (desk.bridge.arrived ("PORTMCU1", { 0x90, 0x68, 0x00 }));
    desk.bridge.beforeTick (desk.collect, desk.tick);
    desk.after();
    desk.press (0x2f);
    desk.after();

    CHECK (desk.shows (0, "Clip 17"));
    CHECK (desk.shows (3, "Clip 20"));
    CHECK (desk.shows (4, ""));
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), *surface::assignmentDigit (1, '3')));
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::led (0x2f, surface::Led::off)));

    //  Right at the last does nothing.
    for (int n = 0; n < 20; ++n)
        desk.after();

    desk.sink.sent.clear();
    desk.press (0x2f);
    desk.after();
    CHECK (desk.quiet());
}

TEST_CASE ("surface bridge: a clip waiting on a bank nobody is looking at is pointed at, and the faders stay")
{
    /*  BFL, the author's: the surface stays where it is; the arrow towards the
        bank holding a clip armed for its fader blinks, and the display blinks
        that bank's number, until the faders go there. */
    BankedDesk desk;

    desk.press (0x2f);
    desk.after();
    desk.press (0x2f);
    desk.after();
    REQUIRE (desk.shows (0, "Clip 17"));

    //  A clip armed on strip two, on bank one.
    desk.fake.text ("/godot/slot/STRIP002/word", "armed");
    desk.sink.sent.clear();

    for (int n = 0; n < 40; ++n)
        desk.after();

    const auto sent = sentOn (desk.sink, "PORTMCU1");
    CHECK (contains (sent, surface::led (0x2e, surface::Led::on)));
    CHECK (contains (sent, surface::led (0x2e, surface::Led::off)));     // blinking
    CHECK (contains (sent, *surface::assignmentDigit (1, '1')));        // its number ...
    CHECK (contains (sent, *surface::assignmentDigit (1, ' ')));        // ... blinking
    CHECK_FALSE (desk.shows (0, "Clip 01"));                            // and the faders stayed

    //  Gone there, the pointing stops: "b1" steady, the left arrow dark.
    desk.press (0x2e);
    desk.after();
    desk.press (0x2e);
    desk.after();
    desk.sink.sent.clear();

    for (int n = 0; n < 40; ++n)
        desk.after();

    CHECK_FALSE (contains (sentOn (desk.sink, "PORTMCU1"), *surface::assignmentDigit (1, ' ')));
    CHECK_FALSE (contains (sentOn (desk.sink, "PORTMCU1"), surface::led (0x2e, surface::Led::on)));
}

TEST_CASE ("surface bridge: a Mackie whose strips fit its faders has no banks and is sent nothing of them")
{
    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;
    FakeTree fake;

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "mcu";
    spec.ports = { "PORTMCU1" };
    spec.strips = { "STRIP001", "STRIP002" };
    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("X-Touch"); });

    std::int64_t tick = 1;
    bridge.afterTick (fake.publish (tick), touches, tick);

    const auto noBanks = [&sink]
    {
        for (const auto& message : sentOn (sink, "PORTMCU1"))
            if (message.size() == 3 && ((message[0] == 0xb0 && (message[1] == 0x4a || message[1] == 0x4b))
                                        || (message[0] == 0x90 && (message[1] == 0x2e || message[1] == 0x2f))))
                return false;

        return true;
    };

    CHECK (noBanks());

    std::vector<Event> submitted;
    bridge.arrived ("PORTMCU1", { 0x90, 0x2f, 0x7f });
    bridge.beforeTick ([&submitted] (Event event) { submitted.push_back (std::move (event)); return true; }, ++tick);
    bridge.afterTick (fake.publish (tick), touches, tick);

    CHECK (submitted.empty());
    CHECK (noBanks());
}

TEST_CASE ("surface bridge: the handshake's serial is recorded, and never answered")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.tickOnce();
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::deviceQuery (0x14)));

    //  F0 00 00 66 14 01 <serial> <challenge> F7: who it is, and a challenge nobody answers.
    desk.arrive ("PORTMCU1", { 0xf0, 0x00, 0x00, 0x66, 0x14, 0x01,
                               'D', '7', '0', '0', 'R', 'T', 'B',
                               0x01, 0x02, 0x03, 0x04, 0xf7 });
    desk.tickOnce();

    CHECK (desk.tableMoved);
    CHECK (desk.table.statusOf (mcu).serial == "D700RTB");
    CHECK (desk.published ("/godot/surface/" + mcu + "/serial") == "D700RTB");

    //  No reply: command 02 never leaves (plan decision 6).
    for (const auto& message : sysexOf (desk.sink))
        CHECK (message[5] != 0x02);
}

//==============================================================================
/*  A MASTER SECTION AND ITS EXTENSIONS (namespace draft §172). */
namespace
{
    //  Every SysEx sent on one port carries this device id.
    bool everySysExIs (const std::vector<midi::Bytes>& sent, std::uint8_t id)
    {
        auto any = false;

        for (const auto& message : sent)
            if (message.size() > 5 && message[0] == 0xf0)
            {
                any = true;

                if (message[4] != id)
                    return false;
            }

        return any;
    }
}

TEST_CASE ("surface bridge: a Mackie's extensions are written to 0x15, a D700's banks to 0x14 (BTD)")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");

    std::vector<std::string> more;

    for (int line = 0; line < 2; ++line)
    {
        REQUIRE (desk.document.extendSurface (mcu, {}, {}, more).ok);
        desk.strips[mcu].insert (desk.strips[mcu].end(), more.begin(), more.end());
    }

    REQUIRE (desk.strips[mcu].size() == 24u);

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1", "PORTXT01", "PORTXT02" }) },
                  { { "PORTMCU1", plugged ("Desk") }, { "PORTXT01", plugged ("XT one") },
                    { "PORTXT02", plugged ("XT two") } });
    desk.tickOnce();

    //  The master is a Mackie Control; each extension is asked who it is, and written to, as one.
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::deviceQuery (0x14)));
    CHECK (contains (sentOn (desk.sink, "PORTXT01"), surface::deviceQuery (0x15)));
    CHECK (contains (sentOn (desk.sink, "PORTXT02"), surface::deviceQuery (0x15)));

    CHECK (everySysExIs (sentOn (desk.sink, "PORTMCU1"), 0x14));
    CHECK (everySysExIs (sentOn (desk.sink, "PORTXT01"), 0x15));
    CHECK (everySysExIs (sentOn (desk.sink, "PORTXT02"), 0x15));

    //  Its strips are the extension's: the ninth strip's cell is the first on the second port.
    CHECK (contains (sentOn (desk.sink, "PORTXT01"), surface::lcdCell (0x15, 0, 0, "free")));

    SUBCASE ("the id a unit says it is wins, and its screens are written to it again")
    {
        desk.clear();

        //  An X-Touch set to answer as a Mackie Control on the second port.
        desk.arrive ("PORTXT01", { 0xf0, 0x00, 0x00, 0x66, 0x14, 0x01,
                                   'X', 'T', 'O', 'U', 'C', 'H', '2',
                                   0x01, 0x02, 0x03, 0x04, 0xf7 });
        desk.tickOnce();

        CHECK (contains (sentOn (desk.sink, "PORTXT01"), surface::lcdCell (0x14, 0, 0, "free")));
        CHECK (everySysExIs (sentOn (desk.sink, "PORTXT01"), 0x14));

        //  The others keep theirs.
        CHECK (everySysExIs (sentOn (desk.sink, "PORTXT02"), 0x15));
    }

    SUBCASE ("a D700 keeps 0x14 on both its banks, whatever they say")
    {
        Desk room;
        const auto d700 = room.makeSurface ("d700", "The D700");
        room.declare ({ room.spec (d700, "d700", { "PORTBNK1", "PORTBNK2" }) },
                      { { "PORTBNK1", plugged ("Bank one") }, { "PORTBNK2", plugged ("Bank two") } });
        room.tickOnce();

        room.arrive ("PORTBNK2", { 0xf0, 0x00, 0x00, 0x66, 0x15, 0x01,
                                   'D', '7', '0', '0', 'R', 'T', 'B',
                                   0x01, 0x02, 0x03, 0x04, 0xf7 });
        room.ticks (2);

        CHECK (everySysExIs (sentOn (room.sink, "PORTBNK1"), 0x14));
        CHECK (everySysExIs (sentOn (room.sink, "PORTBNK2"), 0x14));
    }
}

TEST_CASE ("surface bridge: a line with no port yet keeps its faders' places and is sent nothing (BTC)")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");

    std::vector<std::string> more;

    for (int line = 0; line < 2; ++line)
    {
        REQUIRE (desk.document.extendSurface (mcu, {}, {}, more).ok);
        desk.strips[mcu].insert (desk.strips[mcu].end(), more.begin(), more.end());
    }

    const auto ambiences = desk.makeDca ("Ambiences");
    desk.pin (desk.strips[mcu][16], ambiences);     // the first strip of the third line

    //  The master and the second extension plugged in; the first extension waits for its port.
    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1", "-", "PORTXT02" }) },
                  { { "PORTMCU1", plugged ("Desk") }, { "PORTXT02", plugged ("XT two") } });
    desk.tickOnce();

    //  It is no fault of the others: the surface works, and says nothing is wrong with it.
    CHECK (desk.table.statusOf (mcu).connected);
    CHECK (desk.table.statusOf (mcu).problem.empty());

    //  Nothing is sent to a port nobody named.
    for (const auto& message : desk.sink.sent)
        CHECK_FALSE (message.port.empty());

    //  The third line's first strip is still the seventeenth: the DCA's name on the third port's first cell.
    CHECK (contains (sentOn (desk.sink, "PORTXT02"), surface::lcdCell (0x15, 0, 0, "Ambienc")));

    SUBCASE ("every line waiting is a surface with no port")
    {
        Desk room;
        const auto waiting = room.makeSurface ("mcu", "Desk");
        room.declare ({ room.spec (waiting, "mcu", { "-", "-" }) }, {});

        CHECK_FALSE (room.table.statusOf (waiting).connected);
        CHECK (room.table.statusOf (waiting).problem == "an mcu surface needs its ports: none is declared");
    }
}

TEST_CASE ("surface bridge: an extension that goes leaves the master working (audit 2026-12-26, B44)")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");

    std::vector<std::string> more;
    REQUIRE (desk.document.extendSurface (mcu, {}, {}, more).ok);
    desk.strips[mcu].insert (desk.strips[mcu].end(), more.begin(), more.end());

    const auto spec = desk.spec (mcu, "mcu", { "PORTMCU1", "PORTXT01" });
    const std::map<std::string, surface::PortState> both { { "PORTMCU1", plugged ("Desk") }, { "PORTXT01", plugged ("XT") } };

    desk.declare ({ spec }, both);
    desk.ticks (3);
    REQUIRE (desk.table.statusOf (mcu).connected);

    const auto presses = [&desk] (const std::string& port, int note)
    {
        desk.submitted.clear();
        desk.bridge.arrived (port, { 0x90, static_cast<std::uint8_t> (note), 0x7f });
        desk.tickOnce();
        return desk.submitted.empty() ? std::string {} : desk.submitted.front().command;
    };

    for (const auto& missing : { std::string ("no device"), std::string ("rx off"), std::string ("tx off") })
    {
        CAPTURE (missing);

        auto away = plugged ("XT");
        if (missing == "no device") away.bound = false;
        if (missing == "rx off")    away.rx = false;
        if (missing == "tx off")    away.tx = false;

        desk.declare ({ spec }, { { "PORTMCU1", plugged ("Desk") }, { "PORTXT01", away } });
        desk.sink.sent.clear();
        desk.ticks (3);

        CHECK (desk.table.statusOf (mcu).connected);
        CHECK (desk.table.statusOf (mcu).problem.find ("\"XT\"") != std::string::npos);
        CHECK (sentOn (desk.sink, "PORTXT01").empty());

        for (const auto& message : desk.sink.sent)
            CHECK_FALSE (message.port.empty());

        CHECK (presses ("PORTMCU1", 0x5e) == "go");
        CHECK (presses ("PORTMCU1", 0x5d) == "run.stopAll");

        //  The line that is away is owned, and not heard.
        CHECK (desk.bridge.arrived ("PORTXT01", { 0x90, 0x68, 0x7f }));

        //  Back, it is painted again and nothing is left to say.
        desk.declare ({ spec }, both);
        desk.sink.sent.clear();
        desk.ticks (3);
        CHECK (desk.table.statusOf (mcu).problem.empty());
        CHECK_FALSE (sentOn (desk.sink, "PORTXT01").empty());
        desk.ticks (60);
    }

    //  And the master away is a surface with a fault said, its extension still driven.
    auto gone = plugged ("Desk");
    gone.bound = false;
    desk.declare ({ spec }, { { "PORTMCU1", gone }, { "PORTXT01", plugged ("XT") } });
    CHECK (desk.table.statusOf (mcu).connected);

    const std::map<std::string, surface::PortState> none { { "PORTMCU1", gone }, { "PORTXT01", gone } };
    desk.declare ({ spec }, none);
    CHECK_FALSE (desk.table.statusOf (mcu).connected);
}

TEST_CASE ("surface bridge: a port carries one surface, the first that names it")
{
    Desk desk;
    const auto one = desk.makeSurface ("mcu", "One");
    const auto two = desk.makeSurface ("mcu", "Two");

    desk.declare ({ desk.spec (one, "mcu", { "PORTSHAR" }), desk.spec (two, "mcu", { "PORTSHAR" }) },
                  { { "PORTSHAR", plugged ("Shared") } });

    CHECK (desk.table.statusOf (one).connected);
    CHECK_FALSE (desk.table.statusOf (two).connected);
    CHECK (desk.table.statusOf (two).problem == "the port \"Shared\" already carries another surface");
}

TEST_CASE ("surface bridge: a surface switched off in the show owns no port, and neither does one nobody knows")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");

    auto off = desk.spec (mcu, "mcu", { "PORTMCU1" });
    off.enabled = false;

    auto odd = desk.spec (mcu, "hui", { "PORTHUI1" });
    odd.id = "SURFHUI1";

    desk.declare ({ off, odd }, { { "PORTMCU1", plugged ("Desk port") }, { "PORTHUI1", plugged ("Other") } });
    desk.ticks (2);

    CHECK_FALSE (desk.table.statusOf (mcu).connected);
    CHECK (desk.table.statusOf (mcu).problem == "it is switched off in the show");
    CHECK (desk.table.statusOf ("SURFHUI1").problem == "the profile \"hui\" is not one Go.dot can drive");

    //  Neither port is a surface's: what arrives on them is the triggers' to hear.
    CHECK_FALSE (desk.bridge.arrived ("PORTMCU1", { 0xe0, 0x00, 0x40 }));
    CHECK_FALSE (desk.bridge.arrived ("PORTHUI1", { 0xe0, 0x00, 0x40 }));

    desk.tickOnce();
    CHECK (desk.sink.sent.empty());
    CHECK (desk.submitted.empty());
}

TEST_CASE ("surface bridge: every SysEx that leaves is one the D700 is known to survive")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto d700 = desk.makeSurface ("d700", "The D700");
    const auto accents = desk.makeDca ("Entrée à jardin");
    desk.pin (desk.strips[mcu][0], accents);
    desk.pin (desk.strips[d700][3], accents);
    desk.pin (desk.strips[d700][12], accents);

    const auto trim = "/godot/dca/" + accents + "/trim";

    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }),
                    desk.spec (d700, "d700", { "PORTBNK1", "PORTBNK2" }) },
                  { { "PORTMCU1", plugged ("Desk") },
                    { "PORTBNK1", plugged ("D700 bank 1") },
                    { "PORTBNK2", plugged ("D700 bank 2") } });

    desk.ticks (3);
    desk.write (trim, -30.0);
    desk.ticks (25);
    desk.write (trim, 6.5);
    desk.ticks (25);

    std::size_t sysex = 0;

    for (const auto& message : sysexOf (desk.sink))
    {
        ++sysex;
        CHECK (surface::isSafeSysEx (message));
    }

    CHECK (sysex > 0u);
    CHECK (desk.bridge.refusedSysEx() == 0u);

    //  The name folded to what a display can show.
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::lcdCell (0x14, 0, 0, "Entree ")));
}

TEST_CASE ("surface bridge: the virtual panel is always connected, and the bridge neither drives nor hears it")
{
    Desk desk;
    const auto panel = desk.makeSurface ("virtual", "Panel");

    //  Even a port written on it by mistake is nothing to the bridge.
    desk.declare ({ desk.spec (panel, "virtual", { "PORTVIRT" }) }, { { "PORTVIRT", plugged ("Virtual") } });
    desk.ticks (3);

    CHECK (desk.table.statusOf (panel).connected);
    CHECK (desk.published ("/godot/surface/" + panel + "/connected") == "true");
    CHECK_FALSE (desk.bridge.arrived ("PORTVIRT", { 0xe0, 0x00, 0x40 }));
    CHECK_FALSE (desk.bridge.arrived ("ANYTHING", { 0x90, 0x5e, 0x7f }));

    desk.tickOnce();
    CHECK (desk.sink.sent.empty());
    CHECK (desk.submitted.empty());
}

//==============================================================================
TEST_CASE ("surface bridge: the standing test - two surfaces on different protocols bound to one node")
{
    /*  PRD §3.16's STANDING TEST, which the devplan has carried since it was
        written and namespace draft §16.8 draws: the virtual panel and a Mackie
        surface, each with a strip pinned to one DCA. The two protocols are the
        client's commands and Mackie's bytes, and both end as `node.set` on one
        address - which is the whole of the claim. What must hold is that each
        hears the other, that neither is fought by the other's echo, and that
        the touch table knows whose hand is on the node. */
    Desk desk;
    const auto panel = desk.makeSurface ("virtual", "Panel");
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    const auto band = desk.makeDca ("Band");

    desk.pin (desk.strips[panel][0], band);
    desk.pin (desk.strips[mcu][0], band);

    desk.declare ({ desk.spec (panel, "virtual", {}), desk.spec (mcu, "mcu", { "PORTMCU1" }) },
                  { { "PORTMCU1", plugged ("Desk port") } });
    desk.ticks (3);

    const auto trim = "/godot/dca/" + band + "/trim";
    const auto surfaceOrigin = "surface:" + mcu;

    //  ONE NODE: both strips ride the same address, and both surfaces are up.
    CHECK (desk.published ("/godot/slot/" + desk.strips[panel][0] + "/target") == trim);
    CHECK (desk.published ("/godot/slot/" + desk.strips[mcu][0] + "/target") == trim);
    CHECK (desk.table.statusOf (panel).connected);
    CHECK (desk.table.statusOf (mcu).connected);

    const auto touch = [&desk] (const char* command, const std::string& address)
    {
        REQUIRE (desk.engine.submit ("window", command, { osc::Value::string (address) }));
    };

    /*  THE PANEL'S HAND: a touch, a drag to -20 dB, a release - what
        SurfacePanelComponent sends from the mouse. The Mackie's motor follows
        it, because the hand on the node is not this surface's. */
    desk.clear();
    touch ("node.touch", trim);
    desk.write (trim, -20.0);
    desk.tickOnce();

    CHECK (desk.touches.holdersOf (trim) == std::vector<std::string> { "window" });

    desk.ticks (10);

    auto moves = motorMoves (desk.sink, "PORTMCU1", 0);
    REQUIRE_FALSE (moves.empty());
    CHECK (moves.back() == surface::fourteenBitForDb (-20.0));

    touch ("node.release", trim);
    desk.tickOnce();
    CHECK (desk.touches.holdersOf (trim).empty());

    /*  THE MACKIE'S HAND: a finger on fader one, a move. The DCA follows the
        bytes, the panel reads the new value where it reads everything - the
        published node - and the motor under the finger is left alone. */
    desk.clear();
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });
    desk.arrive ("PORTMCU1", surface::faderPosition (0, 12000));
    desk.tickOnce();

    const auto handDb = surface::dbForFourteenBit (12000);

    CHECK (near (desk.dcas.trimOf (band), handDb));
    CHECK (desk.touches.holdersOf (trim) == std::vector<std::string> { surfaceOrigin });
    CHECK_FALSE (desk.touches.isHeld ("window", trim));

    desk.tickOnce();

    const auto* seen = desk.snapshot->find (trim);
    REQUIRE (seen != nullptr);
    REQUIRE_FALSE (seen->values.empty());
    CHECK (near (seen->values.front().asDouble(), handDb));

    desk.ticks (5);
    CHECK (motorMoves (desk.sink, "PORTMCU1", 0).empty());

    /*  LET GO: exactly one resend, where the hand left it - the surface
        amended in §3.16 re-asserts the node's value on release - and nothing
        after it. */
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x00 });
    desk.tickOnce();
    CHECK (motorMoves (desk.sink, "PORTMCU1", 0) == std::vector<int> { 12000 });

    desk.ticks (5);
    CHECK (motorMoves (desk.sink, "PORTMCU1", 0) == std::vector<int> { 12000 });
    CHECK (desk.touches.holdersOf (trim).empty());

    //  AND THE PANEL IS NEVER SENT A BYTE: it has no port, and needs none.
    for (const auto& message : desk.sink.sent)
        CHECK (message.port == "PORTMCU1");
}

//==============================================================================
TEST_CASE ("m29: what a full refresh of a sixteen-strip D700 costs the tick thread" * doctest::skip())
{
    /*  M29 - AN INSTRUMENT, NOT A GATE (namespace draft §16.9). Skipped in
        every ordinary run, and taken with

            wfg_tests --test-case="m29*" --no-skip

        on a Release build of a machine nobody else is using: a Debug figure is
        a figure about the Debug build. It prints what the bridge's after-tick
        costs the tick thread for a D700 with all sixteen strips filled, in the
        three shapes a tick comes in - nothing changed, every fader riding, every
        strip's name changing - against the twenty milliseconds a tick has.
        What it cannot see is the sending: the bytes are queued for the MIDI
        sender's worker, and what that thread spends is not the tick's. */
    Stage stage { "d700", 16 };
    stage.audio.tracks = 16;

    for (std::size_t n = 0; n < stage.members.size(); ++n)
        stage.set ("/godot/cue/" + stage.members[n] + "/colour", n % 2 == 0 ? "#FF8000" : "#2080FF");

    stage.arm();

    surface::SurfaceSpec spec;
    spec.id = stage.surfaceId;
    spec.profile = "d700";
    spec.ports = { "PORTBNK1", "PORTBNK2" };
    spec.strips = stage.strips;
    stage.bridge.declare ({ spec }, [] (const std::string& port) { return plugged (port); });

    /*  A WARM-UP THE FIGURES LEAVE OUT: the first ticks after a declaration
        paint everything and fill every cache, which is not what a show pays
        on every tick after it. */
    stage.ticks (200);

    const auto measure = [&stage] (const char* label, int count, const std::function<void (int)>& change)
    {
        std::vector<double> micros;
        std::vector<double> publishing;
        micros.reserve (static_cast<std::size_t> (count));
        publishing.reserve (static_cast<std::size_t> (count));
        std::size_t bytes = 0;

        for (int n = 0; n < count; ++n)
        {
            change (n);

            //  A tick as serve runs it, with the bridge's after-tick timed alone.
            stage.bridge.beforeTick (stage.submit, stage.tick);
            stage.runner.beforeTick (stage.engine, stage.tick);
            stage.engine.processTick (stage.tick);
            stage.parameters.markStale();

            /*  THE PUBLISH IT SITS BESIDE, timed the same way: the question is
                whether the bridge fits next to it, so the answer is a ratio. */
            const auto publishStarted = std::chrono::steady_clock::now();
            stage.snapshot = stage.parameters.publish (stage.tick, stage.state);
            publishing.push_back (std::chrono::duration<double, std::micro> (
                                      std::chrono::steady_clock::now() - publishStarted).count());

            stage.sink.sent.clear();

            const auto started = std::chrono::steady_clock::now();
            stage.bridge.afterTick (stage.snapshot, stage.touches, stage.tick);
            const auto took = std::chrono::steady_clock::now() - started;

            micros.push_back (std::chrono::duration<double, std::micro> (took).count());

            for (const auto& message : stage.sink.sent)
                bytes += message.bytes.size();

            ++stage.tick;
        }

        std::sort (micros.begin(), micros.end());
        std::sort (publishing.begin(), publishing.end());

        MESSAGE (std::string (label) << ": median " << micros[micros.size() / 2] << " us, p99 "
                       << micros[micros.size() * 99 / 100] << " us, worst " << micros.back()
                       << " us; " << bytes / static_cast<std::size_t> (count) << " bytes a tick"
                       << " - beside a publish of " << publishing[publishing.size() / 2] << " us");
    };

    measure ("idle, nothing changed", 500, [] (int) {});

    /*  EVERY FADER RIDING, below the start threshold so no clip launches and
        every tick has sixteen motors, sixteen level rows and sixteen rings to
        move. */
    measure ("every fader riding", 500, [&stage] (int n)
    {
        for (const auto& member : stage.members)
            if (const auto* run = stage.liveRunOf (member))
                REQUIRE (stage.engine.submit ("window", "node.set",
                                              { osc::Value::string ("/godot/run/" + run->id + "/trim"),
                                                osc::Value::float64 (-120.0 + static_cast<double> (n % 9)) }));
    });

    //  EVERY NAME CHANGING, which is every display row written again.
    measure ("every name changing", 200, [&stage] (int n)
    {
        for (std::size_t m = 0; m < stage.members.size(); ++m)
            stage.set ("/godot/cue/" + stage.members[m] + "/name",
                       "Clip " + std::to_string (m) + "." + std::to_string (n));
    });

    CHECK (stage.bridge.refusedSysEx() == 0u);
}

namespace
{
    /*  WHAT A MESSAGE TO A MACKIE SURFACE IS, in a word: a page key's light,
        another light, a colour, a ring, a motor, a meter, or one of the
        SysEx kinds - a top row, a third row, the track numbers, the query. */
    std::string kindOf (const midi::Bytes& bytes)
    {
        if (bytes.empty())
            return "empty";

        const auto status = bytes.front();

        if (status == 0xf0)
        {
            const auto command = bytes.size() > 5 ? bytes[5] : 0xff;
            return command == 0x1a ? "row" : command == 0x19 ? "row3" : command == 0x17 ? "numbers"
                 : command == 0x12 ? "lcd" : command == 0x00 ? "query" : "sysex";
        }

        if (status == 0x90 && bytes.size() > 1)
            return bytes[1] >= 0x29 && bytes[1] <= 0x2c ? "key" : "led";

        if (status >= 0x91 && status <= 0x93)
            return "colour";

        if (status >= 0xb0 && status <= 0xb2)
            return "ring";

        if ((status & 0xf0) == 0xe0)
            return "motor";

        if (status == 0xd0)
            return "meter";

        return "other";
    }

    /*  The kinds in the order they were sent, run-length: "key 1, colour 48,
        ring 16, row 32". */
    std::string orderOf (const std::vector<RecordingSink::Message>& sent)
    {
        std::string out;
        std::string last;
        auto run = 0;

        const auto closeRun = [&out, &last, &run]
        {
            if (run > 0)
                out += (out.empty() ? "" : ", ") + last + " " + std::to_string (run);
        };

        for (const auto& message : sent)
        {
            const auto kind = kindOf (message.bytes);

            if (kind != last)
            {
                closeRun();
                last = kind;
                run = 0;
            }

            ++run;
        }

        closeRun();
        return out;
    }
}

TEST_CASE ("m50: what a page change sends, in what order, and how soon its key says so" * doctest::skip())
{
    /*  M50 - AN INSTRUMENT, NOT A GATE (namespace draft §30.5). Skipped in
        every ordinary run, and taken with

            wfg_tests --test-case="m50*" --no-skip

        The author, 2026-10-05: "I'm not sure it was very responsive." What a
        D700 of sixteen strips, every one holding an armed clip, is sent when
        EQ is pressed with a cue aimed, and when it is pressed again to leave:
        the kinds in the order they leave the bridge, how many, how many SysEx
        bytes stand in the one sending thread's queue ahead of the EQ key's
        own light, and the colours the rate limit holds back to later ticks.

        THE TIME is a model, said as one: the press waits for the next tick's
        drain (up to a tick, 20 ms), the tick runs (timed here, in whatever
        build this is), and then the queue is sent in order by one thread, a
        SysEx holding it about 32 ms a hundred bytes on Windows (§12.11) - so
        what stands ahead of the key's light is that many milliseconds. A
        short message is not counted: over USB it costs next to nothing, and
        nobody has measured it on this unit. */
    Stage stage { "d700", 16 };
    stage.audio.tracks = 16;
    surface::registerSurfaceCommands (stage.engine.commands(), stage.document, stage.table);

    for (std::size_t n = 0; n < stage.members.size(); ++n)
        stage.set ("/godot/cue/" + stage.members[n] + "/colour", n % 2 == 0 ? "#FF8000" : "#2080FF");

    stage.arm();

    surface::SurfaceSpec spec;
    spec.id = stage.surfaceId;
    spec.profile = "d700";
    spec.ports = { "PORTBNK1", "PORTBNK2" };
    spec.strips = stage.strips;
    stage.bridge.declare ({ spec }, [] (const std::string& port) { return plugged (port); });
    stage.ticks (200);

    //  SELECT on the first strip: the rotaries aimed at its clip.
    stage.arrive ("PORTBNK1", { 0x90, 0x18, 0x7f });
    stage.arrive ("PORTBNK1", { 0x90, 0x18, 0x00 });
    stage.ticks (10);
    REQUIRE_FALSE (stage.published ("/godot/surface/aim").empty());

    const auto change = [&stage] (const char* label, bool afterColours)
    {
        /*  THE WORST CASE FOR THE RATE LIMIT: the press lands the tick after
            the strips' colours were written - the idle re-assert, here; a
            sounding strip's pulse writes every fifth tick. */
        if (afterColours)
            for (int n = 0; n < 2 * static_cast<int> (surface::idleColourReassertTicks); ++n)
            {
                stage.sink.sent.clear();
                stage.tickOnce();

                //  A rotary's colour, not the master dial's (0x38), which keeps its own time.
                if (std::any_of (stage.sink.sent.begin(), stage.sink.sent.end(),
                                 [] (const RecordingSink::Message& message)
                                 { return kindOf (message.bytes) == "colour" && message.bytes[1] < 0x28; }))
                    break;
            }

        stage.sink.sent.clear();
        stage.arrive ("PORTBNK1", { 0x90, 0x2c, 0x7f });
        stage.arrive ("PORTBNK1", { 0x90, 0x2c, 0x00 });

        const auto started = std::chrono::steady_clock::now();
        stage.tickOnce();
        const auto took = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - started).count();

        const auto inTheTick = stage.sink.sent;

        //  And what the rate limit held back, over the next half second.
        stage.sink.sent.clear();
        auto lateColours = 0;
        auto lastLate = 0;

        for (int n = 1; n <= 25; ++n)
        {
            const auto before = stage.sink.sent.size();
            stage.tickOnce();

            for (auto i = before; i < stage.sink.sent.size(); ++i)
                if (kindOf (stage.sink.sent[i].bytes) == "colour")
                {
                    ++lateColours;
                    lastLate = n;
                }
        }

        std::size_t key = inTheTick.size();
        std::size_t sysexAhead = 0;
        std::size_t sysexAll = 0;
        std::size_t bytesAll = 0;

        for (std::size_t i = 0; i < inTheTick.size(); ++i)
        {
            const auto& bytes = inTheTick[i].bytes;

            if (key == inTheTick.size() && kindOf (bytes) == "key" && bytes[1] == 0x2c)
                key = i;

            bytesAll += bytes.size();

            if (bytes.front() == 0xf0)
            {
                sysexAll += bytes.size();

                if (key == inTheTick.size())
                    sysexAhead += bytes.size();
            }
        }

        MESSAGE (std::string (label) << ": " << inTheTick.size() << " messages, " << bytesAll << " bytes ("
                 << sysexAll << " SysEx) in the press's tick, which took " << took << " ms here.\n"
                 << "  order: " << orderOf (inTheTick) << "\n"
                 << "  the EQ key's light is message " << (key + 1) << ", behind " << sysexAhead
                 << " SysEx bytes - about " << static_cast<double> (sysexAhead) * 0.32
                 << " ms on the wire; the last screen goes about " << static_cast<double> (sysexAll) * 0.32
                 << " ms after the first message\n"
                 << "  colour messages held back to later ticks: " << lateColours
                 << (lateColours > 0 ? ", the last " + std::to_string (lastLate) + " ticks later" : std::string {}));
    };

    change ("EQ pressed, the page comes up", false);
    change ("EQ pressed again, the surface's own page", false);
    change ("EQ pressed the tick after the colours were written", true);
    change ("and again", true);

    CHECK (stage.bridge.refusedSysEx() == 0u);
}

//==============================================================================
//  The EQ and Send pages (author, 2026-09-25).

namespace
{
    /*  A number to a tenth, as a case reads it - digit by digit, so the
        fr_FR run reads the same. */
    std::string tenths (double value)
    {
        const auto scaled = std::llround (value * 10.0);
        const auto magnitude = scaled < 0 ? -scaled : scaled;
        return (scaled < 0 ? "-" : "") + std::to_string (magnitude / 10) + "."
             + std::to_string (magnitude % 10);
    }

    /*  A D700 OF SIXTEEN STRIPS ON TWO PORTS, a snapshot written by hand: strip
        n holds cue CUE0000n, armed, and the tree says which cue the rotaries
        are aimed at. Presses go in as bytes, and what the bridge asked for
        comes out in `submitted`. */
    struct PageDesk
    {
        explicit PageDesk (const std::string& profile = "d700", int stripCount = 16)
        {
            surface::SurfaceSpec spec;
            spec.id = "SURF0001";
            spec.profile = profile;
            spec.ports = stripCount > 8 ? std::vector<std::string> { "PORTBNK1", "PORTBNK2" }
                                        : std::vector<std::string> { "PORTBNK1" };

            for (int n = 1; n <= stripCount; ++n)
            {
                const auto strip = "STRIP" + std::string (n < 10 ? "00" : "0") + std::to_string (n);
                const auto cue = "CUE000" + std::string (n < 10 ? "0" : "") + std::to_string (n);
                spec.strips.push_back (strip);

                fake.text ("/godot/slot/" + strip + "/role", "sampler");
                fake.text ("/godot/slot/" + strip + "/word", "armed");
                fake.text ("/godot/slot/" + strip + "/cue", cue);
                fake.text ("/godot/cue/" + cue + "/name", "Clip " + std::to_string (n));
                fake.eqOf (cue);
            }

            fake.text ("/godot/cue/CUE00001/shortName", "Kick");
            fake.text ("/godot/surface/aim", "");

            specs = { spec };
            declare();
            publish();
        }

        void declare()
        {
            bridge.declare (specs, [] (const std::string&) { return plugged ("D700"); });
        }

        void publish()
        {
            bridge.afterTick (fake.publish (tick), touches, tick);
        }

        /*  Ticks with nothing in the hands: long enough for a colour, which
            is written at most every `colourIntervalTicks`. */
        void settle (int count = 6)
        {
            for (int n = 0; n < count; ++n)
            {
                ++tick;
                publish();
            }
        }

        /*  A tick's worth of hands: the bytes, the bridge's hook, then what the
            tree says after it - which a case has set on the fake. */
        void hands (std::vector<std::pair<std::string, midi::Bytes>> bytes)
        {
            for (auto& [port, message] : bytes)
                REQUIRE (bridge.arrived (port, message));

            ++tick;
            bridge.beforeTick (collect, tick);
        }

        void press (const std::string& port, int note)
        {
            hands ({ { port, { 0x90, static_cast<std::uint8_t> (note), 0x7f } },
                     { port, { 0x90, static_cast<std::uint8_t> (note), 0x00 } } });
        }

        void aimAt (const std::string& cue)
        {
            fake.text ("/godot/surface/aim", cue);
            publish();
        }

        surface::SurfaceTable::Page page() const { return table.pageOf ("SURF0001"); }

        std::vector<std::string> writes() const
        {
            std::vector<std::string> out;

            for (const auto& event : submitted)
            {
                std::string one = event.command;

                for (const auto& arg : event.args)
                {
                    one += " ";

                    if (arg.isString())
                        one += arg.getString();
                    else if (arg.isBool())
                        one += arg.getBool() ? "true" : "false";
                    else if (arg.isNumber())
                        one += tenths (arg.asDouble());
                }

                out.push_back (one);
            }

            return out;
        }

        RecordingSink sink;
        surface::SurfaceTable table;
        surface::SurfaceBridge bridge { sink, table };
        tree::TouchTable touches;
        FakeTree fake;
        std::vector<surface::SurfaceSpec> specs;
        std::vector<Event> submitted;
        std::int64_t tick = 1;

        surface::SurfaceBridge::Submit collect = [this] (Event event)
        {
            submitted.push_back (std::move (event));
            return true;
        };
    };

    /*  THE BAND'S COLOUR AS THE LEDS ARE SENT IT, at a share of its light:
        whether all three of its messages went out. */
    bool hasBandColour (const std::vector<midi::Bytes>& sent, int note, std::uint32_t argb, double share)
    {
        const auto half = [share] (std::uint32_t eight)
        {
            return static_cast<int> (std::lround (static_cast<double> (eight >> 1) * share));
        };

        const auto shaped = surface::forTheLeds ({ half ((argb >> 16) & 0xffu), half ((argb >> 8) & 0xffu),
                                                   half (argb & 0xffu) });
        const auto three = surface::d700Colour (note, shaped.red, shaped.green, shaped.blue);

        for (std::size_t start = 0; start + 3 <= three.size(); start += 3)
            if (! contains (sent, midi::Bytes (three.begin() + static_cast<std::ptrdiff_t> (start),
                                               three.begin() + static_cast<std::ptrdiff_t> (start + 3))))
                return false;

        return ! three.empty();
    }
}

TEST_CASE ("surface bridge: SELECT aims the rotaries at its strip's cue, lights for it, and lets go again")
{
    /*  The author, 2026-09-25: "while a sample is selected (select button)".
        SELECT's light is the pick now - on a D700 the thin white bar at the
        top of the screen - and the screen says "picked" too. */
    PageDesk desk;

    desk.press ("PORTBNK1", 0x18 + 2);
    REQUIRE (desk.writes() == std::vector<std::string> { "surface.aim CUE00003" });
    CHECK (desk.submitted[0].origin == "surface:SURF0001");

    desk.sink.sent.clear();
    desk.aimAt ("CUE00003");

    const auto sent = sentOn (desk.sink, "PORTBNK1");
    CHECK (contains (sent, surface::led (0x18 + 2, surface::Led::on)));
    CHECK (contains (sent, surface::d700DisplayRow3 (2, "picked")));

    //  Only the picked strip: the others stay dark and say "sampler".
    CHECK_FALSE (contains (sent, surface::led (0x18, surface::Led::on)));

    //  A lit SELECT lets go.
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x18 + 2);
    CHECK (desk.writes() == std::vector<std::string> { "surface.aim " });

    //  Another strip's SELECT aims there instead.
    desk.submitted.clear();
    desk.press ("PORTBNK2", 0x18 + 0);
    CHECK (desk.writes() == std::vector<std::string> { "surface.aim CUE00009" });
}

TEST_CASE ("surface bridge: SELECT on a movie's strip aims its locked sound, and on another picture aims nothing (§49, ABG)")
{
    PageDesk desk;

    /*  A BANK OF PICTURES: a movie on the third strip with its sound straight
        after it, a still on the fourth. */
    desk.fake.text ("/godot/slot/STRIP003/cue", "MOV00001");
    desk.fake.text ("/godot/slot/STRIP004/cue", "PIC00001");
    desk.fake.text ("/godot/cue/BANK0001/order", "MOV00001 SND00001 PIC00001");

    for (const auto* cue : { "MOV00001", "SND00001", "PIC00001" })
        desk.fake.text ("/godot/cue/" + std::string (cue) + "/parent", "BANK0001");

    desk.fake.text ("/godot/cue/MOV00001/kind", "video");
    desk.fake.text ("/godot/cue/PIC00001/kind", "video");
    desk.fake.text ("/godot/cue/SND00001/kind", "media");
    desk.fake.text ("/godot/cue/SND00001/lockedTo", "MOV00001");
    desk.publish();

    //  THE MOVIE'S SELECT aims its sound - the half with an EQ, sends and inserts.
    desk.press ("PORTBNK1", 0x18 + 2);
    REQUIRE (desk.writes() == std::vector<std::string> { "surface.aim SND00001" });

    //  And lights for it: the strip whose sound is aimed is the picked one.
    desk.sink.sent.clear();
    desk.aimAt ("SND00001");
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::led (0x18 + 2, surface::Led::on)));

    //  A STILL has nothing a page could turn: its SELECT sends nothing.
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x18 + 3);
    CHECK (desk.writes().empty());
}

TEST_CASE ("surface bridge: a picture's strip wears its picture's tint while it is up (§49, ABG)")
{
    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;

    FakeTree fake;
    fake.text ("/godot/slot/STRIP001/role", "sampler");
    fake.text ("/godot/slot/STRIP001/word", "playing");
    fake.text ("/godot/slot/STRIP001/target", "/godot/run/RUN00001/trim");
    fake.text ("/godot/slot/STRIP001/cue", "PIC00001");
    fake.text ("/godot/slot/STRIP001/holder", "RUN00001");
    fake.number ("/godot/run/RUN00001/trim", 0.0);
    fake.text ("/godot/run/RUN00001/tint", "#00FF00");             // what the renderer reads off it
    fake.text ("/godot/cue/PIC00001/kind", "video");
    fake.text ("/godot/cue/PIC00001/colour", "#0000FF");
    fake.text ("/godot/cue/PIC00001/name", "Logo");
    fake.text ("/godot/surface/aim", "PIC00001");

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "d700";
    spec.ports = { "PORTBNK1" };
    spec.strips = { "STRIP001" };
    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("D700"); });

    std::int64_t tick = 1;
    bridge.afterTick (fake.publish (tick), touches, tick);

    //  Up, it is its tint - green - and not the colour its cue was given.
    CHECK (colourOf (sink, "PORTBNK1", 0x20)
             == std::vector<midi::Bytes> { { 0x91, 0x20, 0 }, { 0x92, 0x20, 127 }, { 0x93, 0x20, 0 } });

    //  Down, its cue's own colour again.
    fake.text ("/godot/slot/STRIP001/word", "armed");
    sink.sent.clear();

    for (tick = 2; tick <= 10; ++tick)
        bridge.afterTick (fake.publish (tick), touches, tick);

    CHECK (colourOf (sink, "PORTBNK1", 0x20)
             == std::vector<midi::Bytes> { { 0x91, 0x20, 0 }, { 0x92, 0x20, 0 }, { 0x93, 0x20, 127 } });
}

TEST_CASE ("surface bridge: the transport's REC presses the take on the aimed mic cue's channel, and nothing else")
{
    /*  Phase 9c, decision CS: REC is `take.record` on the rack channel the
        aimed mic cue plays through, each press the next of record, loop, a
        layer and loop - which the engine's account decides, so the bridge
        sends the same command every time. A media cue aimed, or none, has no
        take to press. */
    PageDesk desk;

    //  Nothing aimed: nothing.
    desk.press ("PORTBNK1", 0x5f);
    CHECK (desk.submitted.empty());

    //  A media cue aimed, which has no channel: nothing.
    desk.aimAt ("CUE00001");
    desk.press ("PORTBNK1", 0x5f);
    CHECK (desk.submitted.empty());

    //  A mic cue aimed, on its channel: its take pressed, once a press, and only on the way down.
    desk.fake.text ("/godot/cue/MIC00001/channel", "CHAN0001");
    desk.aimAt ("MIC00001");
    desk.press ("PORTBNK1", 0x5f);
    desk.press ("PORTBNK1", 0x5f);
    CHECK (desk.writes() == std::vector<std::string> { "take.record CHAN0001", "take.record CHAN0001" });
    REQUIRE_FALSE (desk.submitted.empty());
    CHECK (desk.submitted[0].origin == "surface:SURF0001");

    //  A mic cue that plays through no channel: nothing.
    desk.submitted.clear();
    desk.fake.text ("/godot/cue/MIC00002/channel", "");
    desk.aimAt ("MIC00002");
    desk.press ("PORTBNK1", 0x5f);
    CHECK (desk.submitted.empty());
}

TEST_CASE ("surface bridge: EQ puts the aimed cue's EQ on sixteen rotaries at once, and EQ again leaves")
{
    PageDesk desk;

    //  Nothing aimed at, nothing to show: EQ does nothing.
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "show");

    desk.aimAt ("CUE00001");
    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2c);

    CHECK (desk.page().word == "eq");
    CHECK (desk.page().index == 0);
    CHECK (desk.page().count == 1);

    desk.settle();

    const auto first = sentOn (desk.sink, "PORTBNK1");
    const auto second = sentOn (desk.sink, "PORTBNK2");

    /*  THE AUTHOR'S MAP across both banks: the high-pass first - out, as a
        cue's high-pass rests - and band one's shape, frequency, gain, width;
        the low-pass last, on the second bank's eighth rotary. */
    CHECK (contains (first, surface::d700DisplayRow (0, 0, "HP freq off")));
    CHECK (contains (first, surface::d700DisplayRow (0, 1, "80 Hz")));
    CHECK (contains (first, surface::d700DisplayRow3 (0, "EQ")));
    CHECK (contains (first, surface::d700DisplayRow (1, 0, "B1 shape")));
    CHECK (contains (first, surface::d700DisplayRow (1, 1, "Peak")));
    CHECK (contains (first, surface::d700DisplayRow (3, 0, "B1 gain")));
    CHECK (contains (first, surface::d700DisplayRow (3, 1, "0.0 dB")));
    CHECK (contains (first, surface::d700DisplayRow3 (3, "Kick")));
    CHECK (contains (second, surface::d700DisplayRow (0, 0, "B3 freq")));
    CHECK (contains (second, surface::d700DisplayRow (0, 1, "2.00 kHz")));
    CHECK (contains (second, surface::d700DisplayRow (7, 0, "LP freq off")));
    CHECK (contains (second, surface::d700DisplayRow (7, 1, "12.0 kHz")));

    //  THE RINGS: a gain from the centre, at nought; a frequency from the left.
    CHECK (contains (first, surface::d700Ring (3, 64, 1)));
    CHECK (contains (first, surface::d700Ring (0, surface::d700RingFor (surface::Law::frequency, 80.0, 20.0,
                                                                         2000.0, surface::FaderLaw::d700).value, 2)));

    /*  THE BANDS' COLOURS on the surrounds: band one's orange at full, the
        high-pass's red dimmed - it is out - and the low-pass's purple too. */
    CHECK (hasBandColour (first, 0x23, audio::eqBand1Colour, 1.0));
    CHECK (hasBandColour (first, 0x20, audio::eqHighPassColour, surface::pageOffLight));
    CHECK (hasBandColour (second, 0x27, audio::eqLowPassColour, surface::pageOffLight));

    //  EQ SAYS SO: lit steadily, one page of it, on the bank that asked.
    CHECK (contains (first, surface::led (0x2c, surface::Led::on)));
    CHECK_FALSE (contains (second, surface::led (0x2c, surface::Led::on)));

    //  EQ AGAIN walks on to the cue's dynamics (§141, BIA), EQ still lit; a third time, its own page, EQ dark.
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "dyn");
    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "show");
    desk.publish();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::led (0x2c, surface::Led::off)));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow (0, 0, "Kick")));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "picked")));
}

TEST_CASE ("surface bridge: on eight rotaries the EQ is two pages, then the surface's own; * leaves at once")
{
    PageDesk desk ("mcu", 8);
    desk.aimAt ("CUE00001");

    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "eq");
    CHECK (desk.page().index == 0);
    CHECK (desk.page().count == 2);

    //  "the second press open the higher bands": band three's frequency first.
    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().index == 1);
    desk.publish();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::lcdCell (0x14, 0, 0, "B3 Frq")));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::lcdCell (0x14, 0, 7, "LP Frq")));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::lcdCell (0x14, 1, 7, "off")));

    //  And a third walks on to the dynamics, two pages of them (§141, BIA), then the surface's own page.
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "dyn");
    CHECK (desk.page().index == 0);
    CHECK (desk.page().count == 2);
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().index == 1);
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "show");

    //  `*` leaves from any page.
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "eq");
    desk.press ("PORTBNK1", 0x36);
    CHECK (desk.page().word == "show");

    /*  PAGE TWO OF TWO BLINKS TWICE every second and a half: the EQ light
        goes on twice in one cycle. */
    desk.press ("PORTBNK1", 0x2c);
    desk.press ("PORTBNK1", 0x2c);
    REQUIRE (desk.page().index == 1);

    //  From a dark moment of the cycle, one whole cycle.
    const auto start = desk.tick - desk.tick % surface::pageBlinkCycleTicks + surface::pageBlinkCycleTicks;
    desk.tick = start - 1;
    desk.publish();
    desk.sink.sent.clear();

    for (desk.tick = start; desk.tick < start + surface::pageBlinkCycleTicks; ++desk.tick)
        desk.publish();

    auto lit = 0;

    for (const auto& message : sentOn (desk.sink, "PORTBNK1"))
        if (message == surface::led (0x2c, surface::Led::on))
            ++lit;

    CHECK (lit == 2);
}

TEST_CASE ("surface bridge: a turn on the EQ page writes the aimed cue's row by its law, a tick's detents folded")
{
    PageDesk desk;
    desk.aimAt ("CUE00001");
    desk.press ("PORTBNK1", 0x2c);
    desk.submitted.clear();

    /*  TWO DETENTS ON BAND ONE'S FREQUENCY in one tick are one write, two
        sixteenths of an octave up from 100 Hz; one back on its gain is half a
        decibel down. */
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x01 } },
                  { "PORTBNK1", { 0xb0, 0x12, 0x01 } },
                  { "PORTBNK1", { 0xb0, 0x13, 0x41 } } });

    CHECK (desk.writes() == std::vector<std::string> { "node.set /godot/cue/CUE00001/eqB1Freq 109.1",
                                                       "node.set /godot/cue/CUE00001/eqB1Gain -0.5" });
    CHECK (desk.submitted[0].origin == "surface:SURF0001");
    CHECK (desk.page().edited == "/godot/cue/CUE00001/eqB1Gain");

    /*  A PRESS SWITCHES, and never fires the pad: band one out on its gain's
        rotary, the high-pass in on its frequency's, band one's shape to its
        shelf, and a press on a width does nothing. */
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x23);
    desk.press ("PORTBNK1", 0x20);
    desk.press ("PORTBNK1", 0x21);
    desk.press ("PORTBNK1", 0x24);

    CHECK (desk.writes() == std::vector<std::string> { "node.set /godot/cue/CUE00001/eqB1On false",
                                                       "node.set /godot/cue/CUE00001/eqHpf true",
                                                       "node.set /godot/cue/CUE00001/eqB1Shape lowShelf" });

    //  Turned against an end, nothing is written.
    desk.submitted.clear();
    desk.fake.number ("/godot/cue/CUE00001/eqB2Gain", 24.0);
    desk.publish();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x16, 0x01 } } });
    CHECK (desk.submitted.empty());

    //  On the surface's own page, a turn moves nothing and a press is the pad.
    desk.press ("PORTBNK1", 0x36);
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x01 } } });
    CHECK (desk.submitted.empty());
    desk.press ("PORTBNK1", 0x23);
    CHECK (desk.writes() == std::vector<std::string> { "strip.press STRIP004", "strip.release STRIP004" });
}

TEST_CASE ("surface bridge: with the faders flipped, the EQ page turns the flipped cue's rides, touched first and let go when quiet (153)")
{
    /*  Namespace draft 153, the author's: while the faders are flipped, EQ
        puts the FLIPPED cue's EQ on the rotaries, whatever is aimed - each
        number its ride at /godot/surface/<row>Ride, touched before its first
        write so a pass records it, let go half a second after the last turn;
        a switch is the cue's own, as written. */
    PageDesk desk;
    desk.aimAt ("CUE00001");
    desk.fake.text ("/godot/surface/lane", "CUE00002");
    desk.fake.number ("/godot/surface/eqB1GainRide", -3.0);
    desk.publish();

    desk.press ("PORTBNK1", 0x2c);
    desk.submitted.clear();

    desk.hands ({ { "PORTBNK1", { 0xb0, 0x13, 0x01 } } });
    CHECK (desk.writes() == std::vector<std::string> { "node.touch /godot/surface/eqB1GainRide",
                                                       "node.set /godot/surface/eqB1GainRide -2.5" });

    //  A press on the same rotary is band one's switch, on the flipped cue.
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x23);
    CHECK (desk.writes() == std::vector<std::string> { "node.set /godot/cue/CUE00002/eqB1On false" });

    //  Quiet for half a second: let go.
    desk.submitted.clear();

    for (int n = 0; n < 30; ++n)
        desk.hands ({});

    CHECK (desk.writes() == std::vector<std::string> { "node.release /godot/surface/eqB1GainRide" });

    //  Flipped back: the aimed cue's rows again.
    desk.fake.text ("/godot/surface/lane", "");
    desk.fake.number ("/godot/cue/CUE00001/eqB1Gain", 0.0);
    desk.publish();
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x13, 0x01 } } });
    CHECK (desk.writes() == std::vector<std::string> { "node.set /godot/cue/CUE00001/eqB1Gain 0.5" });
}

TEST_CASE ("surface bridge: a surface that goes while it holds a flipped EQ ride lets go of it (audit 2026-12-02)")
{
    /*  owe() let go of a fader's touch and a send's lean, but not the ride the
        EQ page touches while the faders are flipped (153): a D700 unplugged
        within half a second of a turn left the ride touched for the rest of
        the session, gated against every other client (PRD 3.16). */
    PageDesk desk;
    desk.aimAt ("CUE00001");
    desk.fake.text ("/godot/surface/lane", "CUE00002");
    desk.fake.number ("/godot/surface/eqB1GainRide", -3.0);
    desk.publish();

    desk.press ("PORTBNK1", 0x2c);
    desk.submitted.clear();

    desk.hands ({ { "PORTBNK1", { 0xb0, 0x13, 0x01 } } });
    REQUIRE_FALSE (desk.writes().empty());
    REQUIRE (desk.writes().front() == "node.touch /godot/surface/eqB1GainRide");

    desk.bridge.declare (desk.specs, [] (const std::string&)
                         {
                             surface::PortState gone;
                             gone.name = "D700";
                             return gone;
                         });
    desk.submitted.clear();
    desk.hands ({});
    CHECK (desk.writes() == std::vector<std::string> { "node.releaseAll" });
}

TEST_CASE ("surface bridge: EQ walks on to the aimed cue's dynamics - the whole stage on sixteen rotaries, a turn by its law, a press its switch (§141, BIA)")
{
    PageDesk desk;
    desk.aimAt ("CUE00001");
    desk.press ("PORTBNK1", 0x2c);
    REQUIRE (desk.page().word == "eq");

    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "dyn");
    CHECK (desk.page().index == 0);
    CHECK (desk.page().count == 1);

    desk.settle();

    const auto first = sentOn (desk.sink, "PORTBNK1");
    const auto second = sentOn (desk.sink, "PORTBNK2");

    /*  THE STAGE ACROSS BOTH BANKS, out as a cue's stage rests: the
        compressor on the first, its six and the detector on the eighth; the
        gate on the second, its five and the key filter on the seventh and
        eighth (BSV; the author, 2026-12-19: "compressor on one and gate on the
        other. Right now gate is spanning both."). The seventh knob of the first
        and the sixth of the second are empty. */
    CHECK (contains (first, surface::d700DisplayRow (0, 0, "Threshold off")));
    CHECK (contains (first, surface::d700DisplayRow (0, 1, "-20.0 dB")));
    CHECK (contains (first, surface::d700DisplayRow3 (0, "Dyn out")));
    CHECK (contains (first, surface::d700DisplayRow (1, 1, "4.0:1")));
    CHECK (contains (first, surface::d700DisplayRow (2, 1, "10.0 ms")));
    CHECK (contains (first, surface::d700DisplayRow (5, 1, "0.0 dB")));
    CHECK_FALSE (contains (first, surface::d700DisplayRow (6, 0, "Gate thresh off")));
    CHECK (contains (first, surface::d700DisplayRow (7, 0, "Detector off")));
    CHECK (contains (first, surface::d700DisplayRow (7, 1, "Peak")));
    CHECK (contains (second, surface::d700DisplayRow (0, 0, "Gate thresh off")));
    CHECK (contains (second, surface::d700DisplayRow (4, 0, "Gate release off")));
    CHECK (contains (second, surface::d700DisplayRow (6, 0, "Key HP off")));
    CHECK (contains (second, surface::d700DisplayRow (7, 0, "Key LP off")));

    //  The EQ button stays lit: its press walked here.
    CHECK (contains (first, surface::led (0x2c, surface::Led::on)));

    /*  A TURN by its law: two detents on the threshold, a decibel up; eight on
        the ratio, twice as hard; eight on the release, half as long. */
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x10, 0x01 } },
                  { "PORTBNK1", { 0xb0, 0x10, 0x01 } },
                  { "PORTBNK1", { 0xb0, 0x11, 0x08 } },
                  { "PORTBNK1", { 0xb0, 0x13, 0x48 } } });

    CHECK (desk.writes() == std::vector<std::string> { "node.set /godot/cue/CUE00001/dynThreshold -19.0",
                                                       "node.set /godot/cue/CUE00001/dynRatio 8.0",
                                                       "node.set /godot/cue/CUE00001/dynRelease 75.0" });
    CHECK (desk.submitted[0].origin == "surface:SURF0001");

    /*  A PRESS: on the threshold the compressor out, on the gate's the gate in,
        on the key filter the whole stage in, on the detector RMS; and a press
        on a time does nothing. */
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x20);
    desk.press ("PORTBNK2", 0x20);
    desk.press ("PORTBNK2", 0x26);
    desk.press ("PORTBNK1", 0x27);
    desk.press ("PORTBNK1", 0x22);
    desk.press ("PORTBNK1", 0x26);                  // the empty knob: nothing

    CHECK (desk.writes() == std::vector<std::string> { "node.set /godot/cue/CUE00001/dynCompOn false",
                                                       "node.set /godot/cue/CUE00001/dynGateOn true",
                                                       "node.set /godot/cue/CUE00001/dynOn true",
                                                       "node.set /godot/cue/CUE00001/dynDetector rms" });

    //  Switched in, the stage says so.
    desk.fake.flag ("/godot/cue/CUE00001/dynOn", true);
    desk.sink.sent.clear();
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "Dyn")));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow (0, 0, "Threshold")));
}

TEST_CASE ("surface bridge: a page the window asks for is put up on every surface with rotaries, its key lit, and counts no hand (170)")
{
    /*  The author, 2026-12-19: "Before when opening in the UI the Eq, Dyn or
        FX foot panels, the attached contorler would show the rotaries in this
        mode immediately. Or was it only one way, controler to UI? I think it
        could work both ways. For instance selecting the EQ panel for instance
        would immediately show the rotaries in this mode with the
        corresponding LED lit. Pressing the * button reverts the rotaries and
        displays to their basic mode showing the sampler, DCAs or bindings."
        It was one way only (§101, AYR). BSW: `surface.page` keeps an ask in
        the table; the bridge puts the page up once, as the page key would,
        but not as a hand - the window's panel is the foot already. */
    for (const std::string profile : { "d700", "mcu" })
    {
        CAPTURE (profile);
        PageDesk desk { profile, profile == "d700" ? 16 : 8 };
        desk.aimAt ("CUE00001");
        desk.settle (2);
        REQUIRE (desk.page().word == "show");

        const auto lit = [&desk] (int note)
        {
            auto on = false;

            for (const auto& message : sentOn (desk.sink, "PORTBNK1"))
                if (message.size() == 3u && message[0] == 0x90 && message[1] == note)
                    on = message[2] == 0x7f;

            return on;
        };

        //  THE EQ PANEL OPENED: the EQ page, its key lit, and no hand counted.
        desk.table.askPage ("eq");
        desk.settle (2);
        CHECK (desk.page().word == "eq");
        CHECK (desk.page().index == 0);
        CHECK (desk.page().moves == 0);

        //  Lit - steadily on sixteen knobs, blinking the page's number on eight: seen over three seconds.
        {
            const auto before = sentOn (desk.sink, "PORTBNK1").size();
            desk.settle (150);
            const auto sent = sentOn (desk.sink, "PORTBNK1");
            auto on = false;

            for (auto at = before; at < sent.size(); ++at)
                on = on || (sent[at].size() == 3u && sent[at][0] == 0x90 && sent[at][1] == 0x2c && sent[at][2] == 0x7f);

            CHECK ((on || lit (0x2c)));
        }

        //  The dynamics', the sends', the chain's.
        desk.table.askPage ("dyn");
        desk.settle (2);
        CHECK (desk.page().word == "dyn");

        desk.table.askPage ("send");
        desk.settle (2);
        CHECK (desk.page().word == "send");
        CHECK (lit (0x29));
        CHECK_FALSE (lit (0x2c));

        desk.table.askPage ("fx");
        desk.settle (2);
        CHECK (desk.page().word == "fx");
        CHECK (desk.page().moves == 0);

        //  `*`: the surface's own page, by a hand.
        desk.press ("PORTBNK1", 0x36);
        desk.settle (2);
        CHECK (desk.page().word == "show");
        CHECK (desk.page().moves == 1);

        //  ONE ASK IS ONE PAGE PUT UP: the next ticks do not put it back after `*`.
        desk.table.askPage ("eq");
        desk.settle (2);
        REQUIRE (desk.page().word == "eq");
        desk.press ("PORTBNK1", 0x36);
        desk.settle (10);
        CHECK (desk.page().word == "show");

        //  A page already up is left where the hand walked it.
        if (profile == "mcu")
        {
            desk.press ("PORTBNK1", 0x2c);
            desk.press ("PORTBNK1", 0x2c);
            desk.settle (2);
            REQUIRE (desk.page().word == "eq");
            REQUIRE (desk.page().index == 1);
            desk.table.askPage ("eq");
            desk.settle (2);
            CHECK (desk.page().index == 1);
            desk.press ("PORTBNK1", 0x36);
            desk.settle (2);
        }

        /*  THE PANEL SHUT, OR LEFT FOR ONE NO PAGE TURNS (namespace draft 193,
            BXH; the author, 2026-12-25: "on exit or if going to the waveform
            without automation engaged it doesn't switch back to the
            sampler+dca+binding mode"): the window asks for `show`, and the
            page comes down as `*` would bring it, its key dark - but not as
            a hand, whichever put the page up. */
        desk.table.askPage ("send");
        desk.settle (2);
        REQUIRE (desk.page().word == "send");
        REQUIRE (lit (0x29));
        const auto movesBefore = desk.page().moves;
        desk.table.askPage ("show");
        desk.settle (2);
        CHECK (desk.page().word == "show");
        CHECK (desk.page().moves == movesBefore);
        CHECK_FALSE (lit (0x29));

        desk.press ("PORTBNK1", 0x2c);
        desk.settle (2);
        REQUIRE (desk.page().word == "eq");
        const auto movesByHand = desk.page().moves;
        desk.table.askPage ("show");
        desk.settle (2);
        CHECK (desk.page().word == "show");
        CHECK (desk.page().moves == movesByHand);

        //  WHILE THE FADERS ARE FLIPPED the knobs are the automation's: an ask is let go.
        desk.fake.text ("/godot/surface/lane", "CUE00001");
        desk.settle (2);
        desk.table.askPage ("eq");
        desk.settle (2);
        CHECK (desk.page().word == "show");

        //  And not kept for later: flipped back, still the surface's own page.
        desk.fake.text ("/godot/surface/lane", "");
        desk.settle (4);
        CHECK (desk.page().word == "show");
    }
}

TEST_CASE ("surface bridge: every page key and every hand on a page is counted, the same rotary again included (§101)")
{
    /*  What tells the window which surface's hand moved last, so its foot
        follows that one (the author, 2026-10-22: "should release when another
        device or the main UI"). A turn of the rotary turned last writes the
        address already written: the count still rises. */
    PageDesk desk;
    desk.aimAt ("CUE00001");
    CHECK (desk.page().moves == 0);

    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "eq");
    CHECK (desk.page().moves == 1);

    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x01 } } });
    CHECK (desk.page().moves == 2);
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x01 } } });
    CHECK (desk.page().moves == 3);
    CHECK (desk.page().edited == "/godot/cue/CUE00001/eqB1Freq");

    //  A press on a rotary switches its band: a hand too, once for down and up.
    desk.press ("PORTBNK1", 0x23);
    CHECK (desk.page().moves == 4);

    //  `*` puts the page down - counted - and the surface's own page counts no turn.
    desk.press ("PORTBNK1", 0x36);
    CHECK (desk.page().word == "show");
    CHECK (desk.page().moves == 5);
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x01 } } });
    CHECK (desk.page().moves == 5);
}

namespace
{
    /*  TWO INSERTS ON CUE00001, as the tree publishes them (2026-09-26): a
        reverb of twenty parameters - the second a bipolar one - and a delay
        of two, the first stepped in three. */
    void insertsOn (PageDesk& desk)
    {
        auto& fake = desk.fake;
        fake.text ("/godot/cue/CUE00001/fx", "FXAA0001 FXAA0002");

        const auto plugin = [&fake] (const std::string& fx, const std::string& id, const std::string& name, int params)
        {
            fake.text ("/godot/fx/" + fx + "/plugin", id);
            fake.text ("/godot/fx/" + fx + "/name", name);
            fake.number ("/godot/plugin/" + id + "/paramCount", params);

            for (int n = 0; n < params; ++n)
            {
                const auto param = "/godot/plugin/" + id + "/param/" + std::to_string (n) + "/";
                fake.text (param + "name", name + " knob " + std::to_string (n));
                fake.text (param + "shortName", "K" + std::to_string (n));
                fake.number (param + "default", 0.5);
                fake.number (param + "steps", 0.0);
                fake.flag (param + "bipolar", n == 1);
                fake.number ("/godot/fx/" + fx + "/p" + std::to_string (n), 0.5);
                fake.text ("/godot/fx/" + fx + "/t" + std::to_string (n), std::to_string (n) + " units");
            }
        };

        plugin ("FXAA0001", "PG7N0001", "Verb", 20);
        plugin ("FXAA0002", "PG7N0002", "Delay", 2);
        fake.number ("/godot/plugin/PG7N0002/param/0/steps", 3.0);
        desk.publish();
    }

    double lastValue (const PageDesk& desk)
    {
        REQUIRE_FALSE (desk.submitted.empty());
        return desk.submitted.back().args.at (1).asDouble();
    }

    /*  A MIC CUE ON A SAMPLING CHANNEL (Phase 9c): MIC00001 on CHAN0001, whose
        take of four seconds loops between one and three, at -6 dB. */
    void takeOn (PageDesk& desk)
    {
        auto& fake = desk.fake;
        fake.text ("/godot/cue/MIC00001/name", "Loop voice");
        fake.text ("/godot/cue/MIC00001/channel", "CHAN0001");
        fake.number ("/godot/cue/MIC00001/level", -6.0);
        fake.number ("/godot/slot/CHAN0001/takeSeconds", 10.0);
        fake.number ("/godot/slot/CHAN0001/takeLength", 4.0);
        fake.number ("/godot/slot/CHAN0001/loopIn", 1.0);
        fake.number ("/godot/slot/CHAN0001/loopOut", 3.0);
        fake.text ("/godot/slot/CHAN0001/take", "looping");
        desk.publish();
    }
}

TEST_CASE ("surface bridge: Loop puts the aimed mic cue's take on the rotaries - in, out, a slide of both, and its level")
{
    /*  Phase 9c, stage 9c.5 (namespace draft 19.7, decision CD): the Loop
        page, whose points are written through the take's door. */
    PageDesk desk;
    takeOn (desk);
    desk.aimAt ("MIC00001");
    desk.sink.sent.clear();

    desk.press ("PORTBNK1", 0x56);
    CHECK (desk.page().word == "loop");
    CHECK (desk.page().count == 1);
    desk.settle();

    const auto sent = sentOn (desk.sink, "PORTBNK1");
    CHECK (contains (sent, surface::d700DisplayRow (0, 0, "Loop in")));
    CHECK (contains (sent, surface::d700DisplayRow (0, 1, "1.000 s")));
    CHECK (contains (sent, surface::d700DisplayRow (1, 1, "3.000 s")));
    CHECK (contains (sent, surface::d700DisplayRow (2, 1, "2.000 s")));       // the slide says the loop's length
    CHECK (contains (sent, surface::d700DisplayRow (3, 1, "-6.0 dB")));
    CHECK (contains (sent, surface::d700DisplayRow3 (0, "Loop")));
    CHECK (contains (sent, surface::d700Ring (0, 32, 2)));                    // in, a quarter into the take
    CHECK (contains (sent, surface::led (0x56, surface::Led::on)));

    //  IN, three detents on: thirty milliseconds, through the take's door.
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x10, 0x03 } } });
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "node.set");
    CHECK (desk.submitted[0].args[0].getString() == "/godot/slot/CHAN0001/loopIn");
    CHECK (lastValue (desk) == doctest::Approx (1.03));
    CHECK (desk.page().edited == "/godot/slot/CHAN0001/loopIn");

    //  OUT, spun back five: fifty milliseconds a detent.
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x11, 0x45 } } });
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].args[0].getString() == "/godot/slot/CHAN0001/loopOut");
    CHECK (lastValue (desk) == doctest::Approx (2.75));

    //  THE SLIDE: both by the same amount, the point moving away from the other first.
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x02 } } });
    REQUIRE (desk.submitted.size() == 2u);
    CHECK (desk.submitted[0].args[0].getString() == "/godot/slot/CHAN0001/loopOut");
    CHECK (desk.submitted[0].args[1].asDouble() == doctest::Approx (3.02));
    CHECK (desk.submitted[1].args[0].getString() == "/godot/slot/CHAN0001/loopIn");
    CHECK (desk.submitted[1].args[1].asDouble() == doctest::Approx (1.02));

    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x41 } } });
    REQUIRE (desk.submitted.size() == 2u);
    CHECK (desk.submitted[0].args[0].getString() == "/godot/slot/CHAN0001/loopIn");
    CHECK (desk.submitted[0].args[1].asDouble() == doctest::Approx (0.99));
    CHECK (desk.submitted[1].args[0].getString() == "/godot/slot/CHAN0001/loopOut");
    CHECK (desk.submitted[1].args[1].asDouble() == doctest::Approx (2.99));

    //  Held within the take: a loop whose out is the take's end slides no further on.
    desk.fake.number ("/godot/slot/CHAN0001/loopOut", 4.0);
    desk.publish();
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x01 } } });
    CHECK (desk.submitted.empty());

    //  A PRESS puts a point at its end of the take, and the level at nought.
    desk.press ("PORTBNK1", 0x20);
    REQUIRE_FALSE (desk.submitted.empty());
    CHECK (desk.submitted.back().args[0].getString() == "/godot/slot/CHAN0001/loopIn");
    CHECK (lastValue (desk) == doctest::Approx (0.0));

    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x23);
    REQUIRE_FALSE (desk.submitted.empty());
    CHECK (desk.submitted.back().args[0].getString() == "/godot/cue/MIC00001/level");
    CHECK (lastValue (desk) == doctest::Approx (0.0));

    //  Loop again leaves.
    desk.press ("PORTBNK1", 0x56);
    CHECK (desk.page().word == "show");
}

TEST_CASE ("surface bridge: the Loop page on a cue with no take says so, and turns nothing")
{
    PageDesk desk;
    desk.aimAt ("CUE00001");
    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x56);
    CHECK (desk.page().word == "loop");
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow (0, 0, "no take")));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "Loop")));

    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x10, 0x01 } } });
    CHECK (desk.submitted.empty());

    //  A take still recording has no loop to move yet, and its points say so.
    takeOn (desk);
    desk.fake.number ("/godot/slot/CHAN0001/takeLength", 0.0);
    desk.fake.text ("/godot/slot/CHAN0001/take", "recording");
    desk.sink.sent.clear();
    desk.aimAt ("MIC00001");
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow (0, 1, "no loop yet")));
}

TEST_CASE ("surface bridge: Rec is lit while the aimed take records, blinks while a layer is laid, and Metronome presses take.loop")
{
    /*  Phase 9c, stage 9c.5: the transport's Rec says what the aimed mic
        cue's take is doing, on the first port, where the transport is. */
    PageDesk desk;
    takeOn (desk);
    desk.fake.text ("/godot/slot/CHAN0001/take", "recording");
    desk.aimAt ("MIC00001");
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::led (0x5f, surface::Led::on)));
    CHECK_FALSE (contains (sentOn (desk.sink, "PORTBNK2"), surface::led (0x5f, surface::Led::on)));

    desk.sink.sent.clear();
    desk.fake.text ("/godot/slot/CHAN0001/take", "looping");
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::led (0x5f, surface::Led::off)));

    //  A layer being laid: blinking, lit and dark in turn.
    desk.sink.sent.clear();
    desk.fake.text ("/godot/slot/CHAN0001/take", "overdubbing");
    desk.settle (40);
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::led (0x5f, surface::Led::on)));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::led (0x5f, surface::Led::off)));

    //  METRONOME - Mackie's Click - is take.loop on the aimed cue's channel (§113; it was Cycle's until the Loop page took it).
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x59);
    CHECK (desk.writes() == std::vector<std::string> { "take.loop CHAN0001" });

    //  Nothing aimed: nothing pressed.
    desk.aimAt ("");
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x59);
    CHECK (desk.submitted.empty());
}

TEST_CASE ("surface bridge: FX puts the aimed cue's inserts on the rotaries, a plugin's own order, walked in chain order")
{
    /*  The author's decisions of 2026-09-26: the first sixteen parameters of
        the first insert in the plugin's own order; further presses page
        through the rest, then the next insert's; after the last, the
        surface's own page. The first rotary's third row says which. */
    PageDesk desk;
    insertsOn (desk);
    desk.aimAt ("CUE00001");
    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2b);

    CHECK (desk.page().word == "fx");
    CHECK (desk.page().index == 0);
    CHECK (desk.page().count == 3);     // Verb 1/2, Verb 2/2, Delay

    desk.settle();
    const auto first = sentOn (desk.sink, "PORTBNK1");
    const auto second = sentOn (desk.sink, "PORTBNK2");

    CHECK (contains (first, surface::d700DisplayRow (0, 0, "Verb knob 0")));
    CHECK (contains (first, surface::d700DisplayRow (0, 1, "0 units")));
    CHECK (contains (first, surface::d700DisplayRow3 (0, "Verb 1/2")));
    CHECK (contains (first, surface::d700DisplayRow3 (1, "Kick")));
    CHECK (contains (second, surface::d700DisplayRow (7, 0, "Verb knob 15")));

    //  A bipolar parameter's ring fills from the centre, the others from the left.
    CHECK (contains (first, surface::d700Ring (1, 64, 1)));
    CHECK (contains (first, surface::d700Ring (0, 64, 2)));

    //  THE SECOND PAGE: the reverb's last four, the other rotaries dark.
    desk.press ("PORTBNK1", 0x2b);
    CHECK (desk.page().index == 1);
    desk.sink.sent.clear();
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow (0, 0, "Verb knob 16")));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "Verb 2/2")));

    //  THE NEXT INSERT, and then the surface's own page.
    desk.press ("PORTBNK1", 0x2b);
    CHECK (desk.page().index == 2);
    desk.sink.sent.clear();
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow (0, 0, "Delay knob 0")));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "Delay")));

    desk.press ("PORTBNK1", 0x2b);
    CHECK (desk.page().word == "show");
}

TEST_CASE ("surface bridge: on the FX page a turn moves a parameter along its travel, a step at a time when it has steps, and a press puts it back")
{
    PageDesk desk;
    insertsOn (desk);
    desk.aimAt ("CUE00001");
    desk.press ("PORTBNK1", 0x2b);
    desk.submitted.clear();

    //  Two detents up on the reverb's first parameter: two hundred-and-twenty-eighths.
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x10, 0x02 } } });
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "node.set");
    CHECK (desk.submitted[0].args[0].getString() == "/godot/fx/FXAA0001/p0");
    CHECK (lastValue (desk) == doctest::Approx (0.5 + 2.0 / 128.0));
    CHECK (desk.page().edited == "/godot/fx/FXAA0001/p0");

    //  A press puts it back where the preset leaves it.
    desk.fake.number ("/godot/fx/FXAA0001/p0", 0.8);
    desk.publish();
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x20);
    CHECK (lastValue (desk) == doctest::Approx (0.5));

    //  At its rest, a press writes nothing; against an end, a turn neither.
    desk.fake.number ("/godot/fx/FXAA0001/p0", 0.5);
    desk.fake.number ("/godot/fx/FXAA0001/p2", 1.0);
    desk.publish();
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x20);
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x01 } } });
    CHECK (desk.submitted.empty());

    //  THE DELAY'S STEPPED PARAMETER: one step a detent, of three - from the middle to the top.
    desk.press ("PORTBNK1", 0x2b);
    desk.press ("PORTBNK1", 0x2b);
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x10, 0x01 } } });
    CHECK (desk.submitted[0].args[0].getString() == "/godot/fx/FXAA0002/p0");
    CHECK (lastValue (desk) == doctest::Approx (1.0));
}

TEST_CASE ("surface bridge: a cue with no insert in shows the FX page saying so, and an MCU names its knobs in seven")
{
    PageDesk desk;
    desk.aimAt ("CUE00002");
    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2b);
    CHECK (desk.page().word == "fx");
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow (0, 0, "no FX in")));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "FX")));

    //  A turn on nothing writes nothing; FX again leaves.
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x10, 0x01 } } });
    CHECK (desk.submitted.empty());
    desk.press ("PORTBNK1", 0x2b);
    CHECK (desk.page().word == "show");

    PageDesk mcu ("mcu", 8);
    insertsOn (mcu);
    mcu.aimAt ("CUE00001");
    mcu.press ("PORTBNK1", 0x2b);
    CHECK (mcu.page().count == 4);      // Verb in three pages of eight, and the delay
}

TEST_CASE ("surface bridge: a page moves no fader, outlives a show edit, and closes when its cue is let go")
{
    PageDesk desk;
    desk.aimAt ("CUE00001");

    //  The faders have landed where the tree says.
    for (int n = 0; n < 30; ++n)
    {
        ++desk.tick;
        desk.publish();
    }

    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2c);
    desk.publish();

    //  No fader message (0xE0 + strip) on either bank: the faders stay put.
    for (const auto& message : desk.sink.sent)
        CHECK ((message.bytes.front() & 0xf0) != 0xe0);

    //  A SHOW EDIT DECLARES AGAIN - every unlocked turn is one - and the page stays.
    desk.declare();
    CHECK (desk.page().word == "eq");
    desk.publish();
    CHECK (desk.page().word == "eq");

    //  Its cue let go of: the surface's own page again.
    desk.aimAt ("");
    CHECK (desk.page().word == "show");
}

namespace
{
    /*  THE SHOW'S MIX CHANNELS AND THE AIMED CUE'S SENDS, as the tree
        publishes them: channels in output order, each named, and the cue
        sending to the first only, at -6 dB. */
    void fakeSends (FakeTree& fake, int channels)
    {
        std::string mixes;

        for (int n = 1; n <= channels; ++n)
        {
            const auto bus = "BUS000" + std::string (n < 10 ? "0" : "") + std::to_string (n);
            mixes += (mixes.empty() ? "" : " ") + bus;
            fake.text ("/godot/bus/" + bus + "/name", n == 1 ? "Foldback" : "Mix " + std::to_string (n));
        }

        fake.text ("/godot/audio/mixes", mixes);
        fake.text ("/godot/cue/CUE00001/sends", "SND00001");
        fake.text ("/godot/send/SND00001/bus", "BUS00001");
        fake.number ("/godot/send/SND00001/level", -6.0);
        fake.flag ("/godot/send/SND00001/on", true);
        fake.text ("/godot/send/SND00001/placement", "stereo");
        fake.number ("/godot/send/SND00001/pan", 0.0);
        fake.number ("/godot/send/SND00001/balance", 0.0);
        fake.number ("/godot/send/SND00001/width", 1.0);
        fake.flag ("/godot/send/SND00001/swap", false);
        fake.text ("/godot/cue/CUE00001/colour", "#C04040");
    }
}

TEST_CASE ("surface bridge: Send puts the aimed cue's sends on the rotaries, one a mix channel, and makes a missing one")
{
    /*  The author, 2026-09-25: "Can the selected sample or media cue have its
        send levels displayed on the rotaries? ... Click the rotaries to toggle
        on and off." */
    PageDesk desk;
    fakeSends (desk.fake, 3);
    desk.aimAt ("CUE00001");

    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x29);
    CHECK (desk.page().word == "send");
    CHECK (desk.page().count == 1);
    desk.settle();

    const auto first = sentOn (desk.sink, "PORTBNK1");

    //  ONE ROTARY A MIX CHANNEL, in output order: the send's level, or "no send".
    CHECK (contains (first, surface::d700DisplayRow (0, 0, "Foldback")));
    CHECK (contains (first, surface::d700DisplayRow (0, 1, "-6.0 dB")));
    CHECK (contains (first, surface::d700DisplayRow3 (0, "Send")));
    CHECK (contains (first, surface::d700DisplayRow (1, 0, "Mix 2")));
    CHECK (contains (first, surface::d700DisplayRow (1, 1, "no send")));

    //  Past the last channel, dark and blank.
    CHECK (contains (first, surface::d700DisplayRow (3, 0, "")));

    //  The ring where a fader would stand; Send lit.
    CHECK (contains (first, surface::d700Ring (0, surface::d700RingFor (surface::Law::level, -6.0, -120.0, 12.0,
                                                                         surface::FaderLaw::d700).value, 2)));
    CHECK (contains (first, surface::led (0x29, surface::Led::on)));

    //  A TURN rides the level along the fader's law; a PRESS switches the send.
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x10, 0x01 } } });
    desk.press ("PORTBNK1", 0x20);

    const auto up = surface::turned (surface::Law::level, -6.0, 1, -120.0, 12.0, surface::FaderLaw::d700);
    CHECK (desk.writes() == std::vector<std::string> { "node.set /godot/send/SND00001/level " + tenths (up),
                                                       "node.set /godot/send/SND00001/on false" });

    /*  A CHANNEL THE CUE DOES NOT REACH is made one by the hand: turned up
        from silence, or pressed - at nought. Turned down, nothing. */
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x11, 0x02 } } });
    desk.press ("PORTBNK1", 0x22);
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x41 } } });

    const auto fromSilence = surface::turned (surface::Law::level, -120.0, 2, -120.0, 12.0, surface::FaderLaw::d700);
    CHECK (desk.writes() == std::vector<std::string> {
                                "send.create CUE00001 BUS00002  " + tenths (fromSilence),
                                "send.create CUE00001 BUS00003  0.0" });

    //  Send again: one page, so the surface's own page.
    desk.press ("PORTBNK1", 0x29);
    CHECK (desk.page().word == "show");
}

TEST_CASE ("surface bridge: Pan puts the sends' place on the rotaries, a press centres, and the pages walk pan then width then back")
{
    /*  Namespace draft §113 (the author, 2026-10-25): a pan or a balance a
        mix channel on the Pan button, the widths after, "no send" where the
        cue does not reach and "mono" where the shape has no such row. */
    PageDesk desk;
    fakeSends (desk.fake, 3);
    desk.fake.text ("/godot/cue/CUE00001/sends", "SND00001 SND00002");
    desk.fake.text ("/godot/send/SND00002/bus", "BUS00002");
    desk.fake.number ("/godot/send/SND00002/level", 0.0);
    desk.fake.flag ("/godot/send/SND00002/on", true);
    desk.fake.text ("/godot/send/SND00002/placement", "pan");
    desk.fake.number ("/godot/send/SND00002/pan", -0.3);
    desk.fake.number ("/godot/send/SND00001/balance", 0.5);
    desk.aimAt ("CUE00001");

    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2a);
    CHECK (desk.page().word == "pan");
    CHECK (desk.page().count == 1);
    desk.settle();

    const auto first = sentOn (desk.sink, "PORTBNK1");

    //  ONE ROTARY A MIX CHANNEL: a balance for the stereo send, a pan for the mono one, "no send" past them.
    CHECK (contains (first, surface::d700DisplayRow (0, 0, "Foldback")));
    CHECK (contains (first, surface::d700DisplayRow (0, 1, "R 50")));
    CHECK (contains (first, surface::d700DisplayRow (1, 0, "Mix 2")));
    CHECK (contains (first, surface::d700DisplayRow (1, 1, "L 30")));
    CHECK (contains (first, surface::d700DisplayRow (2, 1, "no send")));
    CHECK (contains (first, surface::d700DisplayRow3 (0, "Pan")));

    //  The ring from the centre: a balance of a half is three quarters along; Pan lit, Loop dark.
    CHECK (contains (first, surface::d700Ring (0, 95, 1)));
    CHECK (contains (first, surface::led (0x2a, surface::Led::on)));
    CHECK_FALSE (contains (first, surface::led (0x56, surface::Led::on)));

    //  A TURN moves two hundredths a detent; a PRESS puts the lean back to the centre.
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x11, 0x05 } } });
    desk.press ("PORTBNK1", 0x20);
    CHECK (desk.writes() == std::vector<std::string> { "node.set /godot/send/SND00002/pan -0.2",
                                                       "node.set /godot/send/SND00001/balance 0.0" });

    //  A channel the cue does not reach turns nothing here: the Send page makes sends.
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x02 } } });
    desk.press ("PORTBNK1", 0x22);
    CHECK (desk.writes().empty());

    //  Pan again: one page of pans, and Foldback is two channels into two, so the widths.
    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2a);
    CHECK (desk.page().word == "width");
    desk.settle();

    const auto second = sentOn (desk.sink, "PORTBNK1");
    //  Said as a width on the knob itself (169): its ring full from the left read as a pan thrown right.
    CHECK (contains (second, surface::d700DisplayRow (0, 1, "width 100 %")));
    CHECK (contains (second, surface::d700DisplayRow (1, 1, "mono")));     // "no send" past them stays, unchanged, so unsent
    CHECK (contains (second, surface::d700DisplayRow3 (0, "Width")));
    CHECK (contains (second, surface::d700Ring (0, 127, 2)));

    //  A PRESS on a width swaps the sides; a turn narrows it.
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x20);
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x10, 0x45 } } });
    CHECK (desk.writes() == std::vector<std::string> { "node.set /godot/send/SND00001/swap true",
                                                       "node.set /godot/send/SND00001/width 0.9" });

    //  And the screen says so while the sides are exchanged.
    desk.fake.flag ("/godot/send/SND00001/swap", true);
    desk.sink.sent.clear();
    desk.publish();
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow (0, 0, "Foldback swap")));

    //  Pan once more: the surface's own page.
    desk.press ("PORTBNK1", 0x2a);
    CHECK (desk.page().word == "show");

    //  With no send two channels wide into two, the pans go straight back to the surface's own page.
    desk.fake.text ("/godot/send/SND00001/placement", "fold");
    desk.publish();
    desk.press ("PORTBNK1", 0x2a);
    CHECK (desk.page().word == "pan");
    desk.press ("PORTBNK1", 0x2a);
    CHECK (desk.page().word == "show");

    //  `*` leaves a pan page as it leaves any.
    desk.press ("PORTBNK1", 0x2a);
    desk.press ("PORTBNK1", 0x36);
    CHECK (desk.page().word == "show");
}

TEST_CASE ("surface bridge: seventeen mix channels on sixteen rotaries are two Send pages; none is no page")
{
    PageDesk desk;
    fakeSends (desk.fake, 17);
    desk.aimAt ("CUE00001");

    desk.press ("PORTBNK1", 0x29);
    CHECK (desk.page().count == 2);
    CHECK (desk.page().index == 0);

    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x29);
    CHECK (desk.page().index == 1);
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow (0, 0, "Mix 17")));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "Send 2/2")));

    desk.press ("PORTBNK1", 0x29);
    CHECK (desk.page().word == "show");

    //  A show with no mix channel has no Send page.
    desk.fake.text ("/godot/audio/mixes", "");
    desk.publish();
    desk.press ("PORTBNK1", 0x29);
    CHECK (desk.page().word == "show");

    //  And EQ goes straight from a Send page to its own.
    desk.fake.text ("/godot/audio/mixes", "BUS00001");
    desk.publish();
    desk.press ("PORTBNK1", 0x29);
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "eq");
}

TEST_CASE ("surface bridge: Send walks the auxes after the mix channels, in the rack's order, and makes a send into one (§145)")
{
    /*  The author, 2026-11-23: "Send on the MIDI controller, here a D700,
        should also show the auxes." The desktop's Sends mixer's order: the
        mixes, then every aux; a rack channel a mic cue holds is no aux, and an
        aux nobody named is "Aux n" by its place among the rack's channels. */
    PageDesk desk;
    fakeSends (desk.fake, 2);
    desk.fake.text ("/godot/slot/order", "INP00001 RCH00001 RCH00002 RCH00003");
    desk.fake.text ("/godot/slot/INP00001/kind", "input");
    desk.fake.text ("/godot/slot/RCH00001/kind", "rackChannel");
    desk.fake.text ("/godot/slot/RCH00001/access", "shared");
    desk.fake.text ("/godot/slot/RCH00001/name", "Verb");
    desk.fake.text ("/godot/slot/RCH00002/kind", "rackChannel");
    desk.fake.text ("/godot/slot/RCH00002/access", "exclusive");
    desk.fake.text ("/godot/slot/RCH00003/kind", "rackChannel");
    desk.fake.text ("/godot/slot/RCH00003/access", "shared");
    desk.fake.text ("/godot/cue/CUE00001/sends", "SND00001 SND00002");
    desk.fake.text ("/godot/send/SND00002/bus", "RCH00001");
    desk.fake.number ("/godot/send/SND00002/level", -12.0);
    desk.fake.flag ("/godot/send/SND00002/on", true);
    desk.aimAt ("CUE00001");

    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x29);
    CHECK (desk.page().word == "send");
    CHECK (desk.page().count == 1);
    desk.settle();

    const auto first = sentOn (desk.sink, "PORTBNK1");
    CHECK (contains (first, surface::d700DisplayRow (0, 0, "Foldback")));
    CHECK (contains (first, surface::d700DisplayRow (1, 0, "Mix 2")));
    CHECK (contains (first, surface::d700DisplayRow (2, 0, "Verb")));
    CHECK (contains (first, surface::d700DisplayRow (2, 1, "-12.0 dB")));
    CHECK (contains (first, surface::d700DisplayRow (3, 0, "Aux 3")));
    CHECK (contains (first, surface::d700DisplayRow (3, 1, "no send")));
    CHECK (contains (first, surface::d700DisplayRow (4, 0, "")));

    //  A turn on the aux's rotary rides its send; on the other, makes one.
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xb0, 0x12, 0x01 } } });
    desk.press ("PORTBNK1", 0x23);

    const auto up = surface::turned (surface::Law::level, -12.0, 1, -120.0, 12.0, surface::FaderLaw::d700);
    CHECK (desk.writes() == std::vector<std::string> { "node.set /godot/send/SND00002/level " + tenths (up),
                                                       "send.create CUE00001 RCH00003  0.0" });

    //  The Pan page walks the same channels.
    desk.press ("PORTBNK1", 0x29);
    desk.press ("PORTBNK1", 0x2a);
    CHECK (desk.page().word == "pan");
    CHECK (desk.page().count == 1);
}

TEST_CASE ("surface bridge: the master dial turns the number last clicked, its click lets go and its double click rests")
{
    /*  The author, 2026-09-26: "Can selecting a parameter in the inspector or
        foot panel on-screen via mouse or touch assign it to the master rotary
        encoder on the D700?" - and "click could be deselect and double click
        back to default". The window's click is `surface.dial`; here the table
        holds what it chose and the tree says it, as the engine would. */
    PageDesk desk;

    const std::string level = "/godot/cue/CUE00001/level";

    const auto dialOn = [&desk, &level]
    {
        surface::SurfaceTable::Dial dial;
        dial.address = level;
        dial.hasMinimum = true;
        dial.minimum = -120.0;
        dial.hasMaximum = true;
        dial.maximum = 12.0;
        dial.unit = "dB";
        dial.hasRest = true;
        dial.rest = 0.0;
        desk.table.setDial (dial);
        desk.fake.text ("/godot/surface/dial", level);
    };

    const auto jog = [] (int value) -> midi::Bytes
    {
        return { 0xb0, 0x3c, static_cast<std::uint8_t> (value) };
    };

    desk.fake.number (level, -6.0);
    desk.fake.text ("/godot/surface/dial", "");
    desk.publish();

    SUBCASE ("a free dial turns nothing, and its click sends nothing")
    {
        desk.hands ({ { "PORTBNK1", jog (1) } });
        desk.press ("PORTBNK1", 0x38);
        CHECK (desk.submitted.empty());
    }

    SUBCASE ("a turn is one write a tick, the detents folded, by the row's law")
    {
        dialOn();
        desk.publish();

        desk.hands ({ { "PORTBNK1", jog (1) }, { "PORTBNK1", jog (2) } });
        REQUIRE (desk.submitted.size() == 1u);
        CHECK (desk.submitted[0].command == "node.set");
        CHECK (desk.submitted[0].origin == "surface:SURF0001");
        CHECK (desk.submitted[0].args[0].getString() == level);
        CHECK (desk.submitted[0].args[1].asDouble()
                 == doctest::Approx (surface::turned (surface::Law::level, -6.0, 3, -120.0, 12.0,
                                                      surface::FaderLaw::d700)));

        //  Sign and magnitude: 0x41 is one detent down.
        desk.submitted.clear();
        desk.hands ({ { "PORTBNK2", jog (0x41) } });
        REQUIRE (desk.submitted.size() == 1u);
        CHECK (desk.submitted[0].args[1].asDouble() < -6.0);
    }

    SUBCASE ("the D700's dial says where it is, as the master fader: its moves are the steps, and it is kept off its ends")
    {
        /*  The bench, 2026-10-08: with the Configurator's "volume encoders act
            as fader/Pitchbend" ticked (Asparion, 2026-10-09) - "E8 00 0B",
            "E8 00 09", "E8 00 07", never CC 0x3C. */
        const auto at = [] (int position) -> midi::Bytes
        {
            return { 0xe8, static_cast<std::uint8_t> (position & 0x7f), static_cast<std::uint8_t> (position >> 7) };
        };

        const auto middle = surface::d700DialMiddle;
        const auto pitchBends = [&desk]
        {
            std::size_t count = 0;

            for (const auto& message : sentOn (desk.sink, "PORTBNK1"))
                if (message.size() == 3u && message[0] == 0xe8)
                    ++count;

            return count;
        };

        //  A dial that has not spoken as a fader is sent nothing - unticked, it never does.
        CHECK (pitchBends() == 0u);

        dialOn();
        desk.publish();

        //  Its first word is only where it is.
        desk.hands ({ { "PORTBNK1", at (middle) } });
        CHECK (desk.submitted.empty());
        desk.publish();
        CHECK (pitchBends() == 0u);

        //  Two detents up, then one down, a write a tick.
        desk.hands ({ { "PORTBNK1", at (middle + 2 * surface::d700DialPerDetent) } });
        REQUIRE (desk.submitted.size() == 1u);
        CHECK (desk.submitted[0].command == "node.set");
        CHECK (desk.submitted[0].args[0].getString() == level);
        CHECK (desk.submitted[0].args[1].asDouble()
                 == doctest::Approx (surface::turned (surface::Law::level, -6.0, 2, -120.0, 12.0,
                                                      surface::FaderLaw::d700)));

        desk.submitted.clear();
        desk.hands ({ { "PORTBNK1", at (middle + surface::d700DialPerDetent) } });
        REQUIRE (desk.submitted.size() == 1u);
        CHECK (desk.submitted[0].args[1].asDouble() < -6.0);

        //  Less than a detent is kept for the next move.
        desk.submitted.clear();
        desk.hands ({ { "PORTBNK1", at (middle + surface::d700DialPerDetent + 64) } });
        CHECK (desk.submitted.empty());
        desk.hands ({ { "PORTBNK1", at (middle + 2 * surface::d700DialPerDetent) } });
        CHECK (desk.submitted.size() == 1u);

        //  A jump is not a hand.
        desk.submitted.clear();
        desk.hands ({ { "PORTBNK1", at (1000) } });
        CHECK (desk.submitted.empty());

        //  And outside the middle half the dial is sent back to the middle.
        desk.sink.sent.clear();
        desk.publish();
        CHECK (contains (sentOn (desk.sink, "PORTBNK1"), at (middle)));

        desk.hands ({ { "PORTBNK1", at (middle - surface::d700DialPerDetent) } });
        CHECK (desk.submitted.size() == 1u);
    }

    SUBCASE ("the double click puts it back to its rest, and at its rest writes nothing")
    {
        dialOn();
        desk.publish();

        desk.press ("PORTBNK1", 0x39);
        REQUIRE (desk.submitted.size() == 1u);
        CHECK (desk.submitted[0].args[0].getString() == level);
        CHECK (desk.submitted[0].args[1].asDouble() == doctest::Approx (0.0));

        desk.submitted.clear();
        desk.fake.number (level, 0.0);
        desk.publish();
        desk.press ("PORTBNK1", 0x39);
        CHECK (desk.submitted.empty());
    }

    SUBCASE ("the click lets go")
    {
        dialOn();
        desk.publish();

        desk.press ("PORTBNK1", 0x38);
        CHECK (desk.writes() == std::vector<std::string> { "surface.dial " });
    }

    SUBCASE ("a number the tree no longer has - its cue gone - is not turned")
    {
        dialOn();
        desk.fake.text ("/godot/surface/dial", "");
        desk.publish();

        desk.hands ({ { "PORTBNK1", jog (1) } });
        CHECK (desk.submitted.empty());
    }

    SUBCASE ("the dial is dark while free and wears its cue's colour while it turns something")
    {
        //  Painted dark from the first paint on.
        const auto dark = surface::d700Colour (0x38, 0, 0, 0);
        const auto sentDark = colourOf (desk.sink, "PORTBNK1", 0x38);
        REQUIRE (sentDark.size() == 3u);
        CHECK (sentDark[0] == midi::Bytes (dark.begin(), dark.begin() + 3));

        dialOn();
        desk.fake.text ("/godot/cue/CUE00001/colour", "#FF0000");
        desk.sink.sent.clear();
        desk.settle();

        const auto red = surface::forTheLeds (*surface::colourFromHex ("#FF0000"));
        const auto three = surface::d700Colour (0x38, red.red, red.green, red.blue);
        const auto sentRed = colourOf (desk.sink, "PORTBNK1", 0x38);
        REQUIRE (sentRed.size() == 3u);
        CHECK (sentRed[0] == midi::Bytes (three.begin(), three.begin() + 3));
    }
}

TEST_CASE ("surface bridge: a Mackie's jog wheel turns the dial's number, and its F3 is its own")
{
    PageDesk desk { "mcu", 8 };

    const std::string wait = "/godot/cue/CUE00001/preWait";
    surface::SurfaceTable::Dial dial;
    dial.address = wait;
    dial.hasMinimum = true;
    dial.unit = "s";
    dial.hasRest = true;
    desk.table.setDial (dial);
    desk.fake.text ("/godot/surface/dial", wait);
    desk.fake.number (wait, 1.0);
    desk.publish();

    desk.hands ({ { "PORTBNK1", { 0xb0, 0x3c, 0x02 } } });
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].args[1].asDouble() == doctest::Approx (1.2));

    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x38);
    desk.press ("PORTBNK1", 0x39);
    CHECK (desk.submitted.empty());
}

TEST_CASE ("surface bridge: a D700 strip flipped to a lane says unarmed, ARMED or WRITING on its third row, and its role again once the faders flip back")
{
    /*  §20.9 drew it - "the strip's screen reads `lane`" - and §30.4 built it;
        since §34 every fader flips. Strip one rides the level's lane: "lane",
        "rec" while armed, "REC" while a pass writes it, until 2026-12-18 -
        and since, in the author's words (namespace draft 169: "can the
        displays of the controler show ARMED/unarmed?"), "unarmed", "ARMED"
        and "WRITING". Past the last lane a strip is dark - "free". The pass
        over, the faders stay flipped (UM), and once flipped back the strip
        says its role again. */
    Stage stage { "d700" };
    cue::LaneTable lanes;
    stage.parameters.setLanes (&lanes);
    stage.arm();

    surface::SurfaceSpec spec;
    spec.id = stage.surfaceId;
    spec.profile = "d700";
    spec.ports = { "PORTBNK1", "PORTBNK2" };
    spec.strips = stage.strips;
    stage.bridge.declare ({ spec }, [] (const std::string& port) { return plugged (port); });
    stage.tickOnce();

    REQUIRE (contains (sentOn (stage.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "sampler")));

    const auto lanesShown = cue::flippedLanes (stage.document).size();
    REQUIRE (lanesShown < 8u);

    //  Flipped: "unarmed" on the level's strip, and the name row says "Level".
    lanes.flip (stage.members[0]);
    stage.sink.sent.clear();
    stage.ticks (2);
    CHECK (contains (sentOn (stage.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "unarmed")));
    CHECK (contains (sentOn (stage.sink, "PORTBNK1"), surface::d700DisplayRow (0, 0, "Level")));
    CHECK (contains (sentOn (stage.sink, "PORTBNK1"),
                     surface::d700DisplayRow3 (static_cast<int> (lanesShown), "free")));

    //  Armed: "ARMED".
    lanes.setArmed ("level", true);
    stage.sink.sent.clear();
    stage.ticks (2);
    CHECK (contains (sentOn (stage.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "ARMED")));

    //  Written in a pass: "WRITING".
    lanes.startPass ("RN000001");
    lanes.rideOf ("level").touched = true;
    stage.sink.sent.clear();
    stage.ticks (2);
    CHECK (contains (sentOn (stage.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "WRITING")));

    //  The pass over: still flipped, still armed.
    lanes.endPass ("12 " + stage.members[0] + " untouched");
    stage.sink.sent.clear();
    stage.ticks (2);
    CHECK (contains (sentOn (stage.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "ARMED")));

    //  Flipped back: its role again.
    lanes.free();
    stage.sink.sent.clear();
    stage.ticks (2);
    CHECK (contains (sentOn (stage.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "sampler")));
}

//==============================================================================
//  The surface pages, answered sooner, and the desk dimmed where nothing is in
//  play (the bug round of 2026-10-05, namespace draft §30.5).

namespace
{
    bool isSysEx (const RecordingSink::Message& message)
    {
        return ! message.bytes.empty() && message.bytes.front() == 0xf0;
    }

    /*  The colour last sent to one RGB element, as its three components; -1s
        when none was. */
    surface::Rgb lastColourOf (const RecordingSink& sink, const std::string& port, int note)
    {
        const auto three = colourOf (sink, port, note);

        if (three.size() < 3u)
            return { -1, -1, -1 };

        const auto at = three.size() - 3;
        return { three[at][2], three[at + 1][2], three[at + 2][2] };
    }

    std::string cueNumbered (int n)
    {
        return "CUE000" + std::string (n < 10 ? "0" : "") + std::to_string (n);
    }
}

TEST_CASE ("surface bridge: an EQ's or a dynamics' REC armed puts its page on the knobs, and switched off takes it away (169)")
{
    /*  The author, 2026-12-19: "when arming the Eq can the rotaries show the
        Eqs ready for recording the automation? Same if Dyn is selected. This
        means the user should be able to toggle the rotaries between Eq and Dyn
        in automation mode." Until then the knobs stayed on the pans until a
        hand pressed the surface's EQ button. What the tree says is set on the
        fake here: the faders flipped to a cue, and which RECs are lit. */
    PageDesk desk;
    desk.aimAt ("CUE00001");
    desk.settle (2);
    REQUIRE (desk.page().word == "show");

    //  The faders flipped, the level armed: the knobs are still the surface's own.
    desk.fake.text ("/godot/surface/lane", "CUE00001");
    desk.fake.text ("/godot/surface/laneRec", "level");
    desk.settle (2);
    CHECK (desk.page().word == "show");

    const auto moves = desk.page().moves;

    //  THE EQ'S REC: its page, the first of it - and no hand moved, so the window's foot is left alone (§101).
    desk.fake.text ("/godot/surface/laneRec", "level eq");
    desk.settle (1);
    CHECK (desk.page().word == "eq");
    CHECK (desk.page().index == 0);
    CHECK (desk.page().moves == moves);

    //  The dynamics' after it: the last one armed is the one shown.
    desk.fake.text ("/godot/surface/laneRec", "level eq dyn");
    desk.settle (1);
    CHECK (desk.page().word == "dyn");

    //  BY HAND, BETWEEN THE TWO: with the faders flipped the EQ button goes from the dynamics to the EQ and back.
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "eq");
    CHECK (desk.page().moves > moves);
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "dyn");
    desk.press ("PORTBNK1", 0x2c);
    CHECK (desk.page().word == "eq");
    desk.publish();

    //  The EQ's REC off while its page is up: the dynamics', still armed.
    desk.fake.text ("/godot/surface/laneRec", "level dyn");
    desk.settle (1);
    CHECK (desk.page().word == "dyn");

    //  And that one off: the surface's own page - the pans.
    desk.fake.text ("/godot/surface/laneRec", "level");
    desk.settle (1);
    CHECK (desk.page().word == "show");

    //  A REC switched off while another page is up moves nothing.
    desk.fake.text ("/godot/surface/laneRec", "level eq");
    desk.settle (1);
    REQUIRE (desk.page().word == "eq");
    desk.press ("PORTBNK1", 0x2c);
    desk.publish();

    const auto walked = desk.page().word;
    REQUIRE (walked != "eq");
    desk.fake.text ("/godot/surface/laneRec", "level");
    desk.settle (1);
    CHECK (desk.page().word == walked);

    //  THE FADERS FLIPPED BACK with a family's page up: the surface's own again.
    desk.fake.text ("/godot/surface/laneRec", "level dyn");
    desk.settle (1);
    REQUIRE (desk.page().word == "dyn");
    desk.fake.text ("/godot/surface/lane", "");
    desk.fake.text ("/godot/surface/laneRec", "");
    desk.settle (1);
    CHECK (desk.page().word == "show");
}

TEST_CASE ("surface bridge: with the faders flipped Pan is lit while the knobs are the pans, and its press leaves an EQ or dynamics page for them (169)")
{
    /*  The author, 2026-12-19: "light the pan button on the controler when
        the rotaries are assigned to the pans. Make the Pan button on the
        surface also exit the Eq or Dyn assignment." The surface's own page is
        where the knob above a send's fader rides its pan (152). */
    PageDesk desk;
    desk.aimAt ("CUE00001");
    desk.settle (2);

    /*  What the Pan light was last sent on a port: nothing sent is dark, as a
        surface comes up. */
    const auto panLit = [&desk] (const std::string& port)
    {
        auto lit = false;

        for (const auto& message : sentOn (desk.sink, port))
            if (message.size() == 3u && message[0] == 0x90 && message[1] == 0x2a)
                lit = message[2] == 0x7f;

        return lit;
    };

    //  Not flipped, the surface's own page: the knobs are nobody's pans, and Pan is dark.
    CHECK_FALSE (panLit ("PORTBNK1"));

    //  FLIPPED, on its own page: the knobs are the pans, said on both halves of the surface.
    desk.fake.text ("/godot/surface/lane", "CUE00001");
    desk.fake.text ("/godot/surface/laneRec", "level");
    desk.settle (2);
    REQUIRE (desk.page().word == "show");
    CHECK (panLit ("PORTBNK1"));
    CHECK (panLit ("PORTBNK2"));

    /*  AND SEND WITH IT (BSR; the author, 2026-12-19: "Aren't pan and sends
        doing the same now in the automation recording mode? Should we light
        both up and have similar behaviour when pressing either?"): the
        flipped cue's mixer is its sends on the faders and their pans on the
        knobs, one page. */
    const auto sendLit = [&desk] (const std::string& port)
    {
        auto lit = false;

        for (const auto& message : sentOn (desk.sink, port))
            if (message.size() == 3u && message[0] == 0x90 && message[1] == 0x29)
                lit = message[2] == 0x7f;

        return lit;
    };

    CHECK (sendLit ("PORTBNK1"));
    CHECK (sendLit ("PORTBNK2"));

    //  The EQ's REC takes the knobs: Pan goes dark.
    desk.fake.text ("/godot/surface/laneRec", "level eq");
    desk.settle (2);
    REQUIRE (desk.page().word == "eq");
    CHECK_FALSE (panLit ("PORTBNK1"));
    CHECK_FALSE (panLit ("PORTBNK2"));

    //  PAN PRESSED: out of the EQ's page, back to the pans - and not the aimed cue's Pan pages.
    desk.press ("PORTBNK1", 0x2a);
    desk.settle (2);
    CHECK (desk.page().word == "show");
    CHECK (panLit ("PORTBNK1"));

    //  Pressed again it stays there: with the faders flipped the knobs' pans are these.
    desk.press ("PORTBNK1", 0x2a);
    desk.settle (2);
    CHECK (desk.page().word == "show");

    //  The EQ button still takes the knobs back, by hand.
    desk.press ("PORTBNK1", 0x2c);
    desk.settle (2);
    CHECK (desk.page().word == "eq");
    CHECK_FALSE (panLit ("PORTBNK1"));

    //  From the dynamics too - by Send this time, which goes where Pan goes and opens no Send page.
    desk.fake.text ("/godot/surface/laneRec", "level eq dyn");
    desk.settle (2);
    REQUIRE (desk.page().word == "dyn");
    CHECK (sendLit ("PORTBNK1"));                   // the faders are still the sends (BSU)
    desk.press ("PORTBNK2", 0x28);                  // lit, a D700's Send says Track's note
    desk.settle (2);
    CHECK (desk.page().word == "show");
    CHECK (sendLit ("PORTBNK1"));
    CHECK (panLit ("PORTBNK1"));

    //  Both lit, a D700 says `0x28` for a press of either: already there, nothing moves.
    desk.press ("PORTBNK1", 0x28);
    desk.settle (2);
    CHECK (desk.page().word == "show");

    //  FLIPPED BACK: Pan dark again, and its press is the aimed cue's Pan pages as before.
    desk.fake.text ("/godot/surface/lane", "");
    desk.fake.text ("/godot/surface/laneRec", "");
    desk.settle (2);
    CHECK_FALSE (panLit ("PORTBNK1"));
    CHECK_FALSE (panLit ("PORTBNK2"));
    CHECK_FALSE (sendLit ("PORTBNK1"));
}

TEST_CASE ("surface bridge: on a flipped strip SELECT picks the lane the waveform draws, only its light is on, and pressed again it goes to the send's pan and back (169)")
{
    /*  The author, 2026-12-19: "What do all the select buttons do in the
        automation recording mode? I see the red Rec buttons flash or steady
        for unarmed and armed tracks, but toggling the select buttons affects
        all the channels. Could they be used to switch the display of the
        automation curve in the foot panel?" Every flipped strip holds the one
        cue, so SELECT aimed it from each of them and their lights moved
        together (BSS). What the bridge ASKS is asserted: `lane.show` is the
        engine's. */
    PageDesk desk;
    desk.aimAt ("CUE00001");

    //  Flipped: strip one the level, two and three a mix each, the rest past the last lane.
    desk.fake.text ("/godot/surface/lane", "CUE00001");
    desk.fake.text ("/godot/surface/laneShown", "level");
    desk.fake.text ("/godot/slot/STRIP001/target", "/godot/surface/laneRide");
    desk.fake.text ("/godot/slot/STRIP002/target", "/godot/bus/MIX00001/laneRide");
    desk.fake.text ("/godot/slot/STRIP003/target", "/godot/bus/MIX00002/laneRide");

    for (int n = 1; n <= 3; ++n)
    {
        desk.fake.text ("/godot/slot/STRIP00" + std::to_string (n) + "/cue", "CUE00001");
        desk.fake.text ("/godot/slot/STRIP00" + std::to_string (n) + "/word", "lane");
    }

    desk.settle (2);

    /*  What a SELECT light was last sent: nothing sent is dark. */
    const auto selectLit = [&desk] (int element)
    {
        auto lit = false;

        for (const auto& message : sentOn (desk.sink, "PORTBNK1"))
            if (message.size() == 3u && message[0] == 0x90 && message[1] == 0x18 + element)
                lit = message[2] == 0x7f;

        return lit;
    };

    //  THE LEVEL IS LOOKED AT: its strip's light, and not the three of them for the cue they share.
    CHECK (selectLit (0));
    CHECK_FALSE (selectLit (1));
    CHECK_FALSE (selectLit (2));

    //  SELECT ON A SEND'S STRIP asks for its curve, and aims nothing.
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x18 + 1);
    REQUIRE (desk.writes() == std::vector<std::string> { "lane.show MIX00001" });
    CHECK (desk.submitted[0].origin == "surface:SURF0001");

    desk.fake.text ("/godot/surface/laneShown", "MIX00001");
    desk.settle (2);
    CHECK_FALSE (selectLit (0));
    CHECK (selectLit (1));
    CHECK_FALSE (selectLit (2));

    //  PRESSED AGAIN: the send's pan, the knob's curve above that fader - the same strip's light.
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x18 + 1);
    REQUIRE (desk.writes() == std::vector<std::string> { "lane.show MIX00001/pan" });

    desk.fake.text ("/godot/surface/laneShown", "MIX00001/pan");
    desk.settle (2);
    CHECK (selectLit (1));
    CHECK_FALSE (selectLit (0));

    //  And again: back to its level.
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x18 + 1);
    CHECK (desk.writes() == std::vector<std::string> { "lane.show MIX00001" });

    //  Another send's strip from the pan: that send's level.
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x18 + 2);
    CHECK (desk.writes() == std::vector<std::string> { "lane.show MIX00002" });

    //  The level has no pan: pressed again it is asked for again, and stays.
    desk.fake.text ("/godot/surface/laneShown", "level");
    desk.settle (2);
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x18 + 0);
    CHECK (desk.writes() == std::vector<std::string> { "lane.show level" });

    //  AN EQ'S ROW LOOKED AT, from the window's picker, is no strip's: every SELECT dark.
    desk.fake.text ("/godot/surface/laneShown", "eqB1Gain");
    desk.settle (2);
    CHECK_FALSE (selectLit (0));
    CHECK_FALSE (selectLit (1));
    CHECK_FALSE (selectLit (2));

    //  FLIPPED BACK: SELECT aims its strip's cue as it always did.
    desk.fake.text ("/godot/surface/lane", "");
    desk.fake.text ("/godot/surface/laneShown", "");
    desk.fake.text ("/godot/slot/STRIP001/target", "");
    desk.fake.text ("/godot/slot/STRIP002/target", "");
    desk.fake.text ("/godot/slot/STRIP003/target", "");
    desk.fake.text ("/godot/slot/STRIP002/cue", "CUE00002");
    desk.fake.text ("/godot/slot/STRIP002/word", "armed");
    desk.settle (2);
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x18 + 1);
    CHECK (desk.writes() == std::vector<std::string> { "surface.aim CUE00002" });
}

TEST_CASE ("surface bridge: with the faders flipped the arrows move the sends along by the faders on view less the level's, and the standby otherwise (179)")
{
    /*  The author, 2026-12-21: "For the large shows with too many Mix and Aux
        channels use the arrow keys on the controller to move the displayed
        channels." The D700's arrows move the standby (§17.17) until the
        faders flip; flipped, they ask `lane.page` - sixteen faders on view,
        the level keeping its own, fifteen at a time. A Mackie's bank arrows
        the same, by its eight less one. */
    {
        PageDesk desk;

        desk.submitted.clear();
        desk.press ("PORTBNK1", 0x2f);
        CHECK (desk.writes() == std::vector<std::string> { "standby.next" });

        desk.fake.text ("/godot/surface/lane", "CUE00001");
        desk.settle (2);

        desk.submitted.clear();
        desk.press ("PORTBNK1", 0x2f);
        CHECK (desk.writes() == std::vector<std::string> { "lane.page 15.0" });

        desk.submitted.clear();
        desk.press ("PORTBNK1", 0x2e);
        CHECK (desk.writes() == std::vector<std::string> { "lane.page -15.0" });
    }

    /*  AND THE ARROWS ARE LIT WHERE THERE ARE MORE SENDS (the author: "light
        the D700 arrows when there's more to page"): read off what the strips
        hold against the show's mixes, in their order. */
    {
        PageDesk desk;

        const auto lights = [&desk] (int note)
        {
            auto lit = false;

            for (const auto& message : sentOn (desk.sink, "PORTBNK1"))
                if (message.size() == 3u && message[0] == 0x90 && message[1] == note)
                    lit = message[2] == 0x7f;

            return lit;
        };

        desk.fake.text ("/godot/audio/mixes", "MIX00001 MIX00002 MIX00003");
        desk.fake.text ("/godot/surface/lane", "CUE00001");
        desk.fake.text ("/godot/slot/STRIP001/target", "/godot/surface/laneRide");
        desk.fake.text ("/godot/slot/STRIP002/target", "/godot/bus/MIX00001/laneRide");
        desk.settle (2);

        CHECK_FALSE (lights (0x2e));                        // the first send is on view
        CHECK (lights (0x2f));                              // the third is not

        desk.fake.text ("/godot/slot/STRIP002/target", "/godot/bus/MIX00003/laneRide");
        desk.settle (2);

        CHECK (lights (0x2e));
        CHECK_FALSE (lights (0x2f));

        //  Flipped back: dark, as the D700's arrows are for the standby.
        desk.fake.text ("/godot/surface/lane", "");
        desk.settle (2);

        CHECK_FALSE (lights (0x2e));
        CHECK_FALSE (lights (0x2f));
    }

    {
        PageDesk desk ("mcu", 8);
        desk.fake.text ("/godot/surface/lane", "CUE00001");
        desk.settle (2);

        desk.submitted.clear();
        desk.press ("PORTBNK1", 0x2f);
        CHECK (desk.writes() == std::vector<std::string> { "lane.page 7.0" });

        //  The transport's forward still moves the standby.
        desk.submitted.clear();
        desk.press ("PORTBNK1", 0x5c);
        CHECK (desk.writes() == std::vector<std::string> { "standby.next" });
    }
}

TEST_CASE ("surface law: a level above a D700's engraving goes on from where it is, and never against the hand (audit 2026-12-26, B46)")
{
    const auto turn = [] (double from, int detents)
    { return surface::turned (surface::Law::level, from, detents, -120.0, 12.0, surface::FaderLaw::d700); };

    CHECK (turn (10.0, 1) > 10.0);
    CHECK (turn (10.0, 1) < 11.0);
    CHECK (turn (10.0, -1) < 10.0);
    CHECK (turn (10.0, -1) > 9.0);
    CHECK (turn (12.0, 1) == doctest::Approx (12.0));
    CHECK (turn (7.2, -3) < 7.0);

    //  From below it stops where the scale does.
    CHECK (turn (6.9, 5) == doctest::Approx (7.0));
    CHECK (turn (7.0, 1) == doctest::Approx (7.0));
}

TEST_CASE ("surface bridge: with the faders flipped the arrows wait for the hand on a fader (audit 2026-12-26, B45)")
{
    PageDesk desk ("mcu", 8);
    desk.fake.text ("/godot/surface/lane", "CUE00001");
    desk.fake.text ("/godot/slot/STRIP002/target", "/godot/bus/MIX00001/laneRide");
    desk.settle (2);

    //  A finger resting on the second fader: the arrow does nothing; lifted, it moves the sends.
    desk.hands ({ { "PORTBNK1", { 0x90, 0x69, 0x7f } } });
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x2f);
    CHECK (desk.writes().empty());

    desk.hands ({ { "PORTBNK1", { 0x90, 0x69, 0x00 } } });
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x2f);
    CHECK (desk.writes() == std::vector<std::string> { "lane.page 7.0" });
}

TEST_CASE ("surface bridge: a hand on a flipped fader writes nothing to the send that comes under it when another surface's arrow moves them, until it lifts (proofread 2026-12-28, 06-surfaces 2)")
{
    PageDesk desk ("mcu", 8);
    desk.fake.text ("/godot/surface/lane", "CUE00001");
    desk.fake.text ("/godot/slot/STRIP001/target", "/godot/surface/laneRide");
    desk.fake.text ("/godot/slot/STRIP002/target", "/godot/bus/MIX00001/laneRide");
    desk.settle (2);

    const auto wrote = [&desk] (const std::string& address)
    {
        return std::any_of (desk.submitted.begin(), desk.submitted.end(), [&address] (const Event& event)
                            { return event.command == "node.set" && ! event.args.empty() && event.args[0].getString() == address; });
    };

    //  A finger on the level's fader and one on the first send's, each riding its own.
    desk.hands ({ { "PORTBNK1", { 0x90, 0x68, 0x7f } }, { "PORTBNK1", { 0x90, 0x69, 0x7f } },
                  { "PORTBNK1", { 0xe0, 0x00, 0x30 } }, { "PORTBNK1", { 0xe1, 0x00, 0x30 } } });
    CHECK (wrote ("/godot/surface/laneRide"));
    CHECK (wrote ("/godot/bus/MIX00001/laneRide"));

    //  `lane.page` from another surface: the seventh send is under the second finger.
    desk.fake.text ("/godot/slot/STRIP002/target", "/godot/bus/MIX00007/laneRide");
    desk.settle();
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0xe0, 0x00, 0x31 } }, { "PORTBNK1", { 0xe1, 0x00, 0x31 } } });
    CHECK_FALSE (wrote ("/godot/bus/MIX00007/laneRide"));
    CHECK (wrote ("/godot/surface/laneRide"));          // the level kept its fader

    //  Lifted and touched again, it rides the one it is on.
    desk.hands ({ { "PORTBNK1", { 0x90, 0x69, 0x00 } } });
    desk.settle();
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK1", { 0x90, 0x69, 0x7f } }, { "PORTBNK1", { 0xe1, 0x00, 0x32 } } });
    CHECK (wrote ("/godot/bus/MIX00007/laneRide"));
}

TEST_CASE ("surface bridge: with the faders flipped Send stays lit on an EQ's or dynamics' page and its press goes back to the pans - on a D700 with the EQ key dark, so each key is read (169)")
{
    /*  The author, 2026-12-19: "Maybe the Send toggle can stay lit when there
        are active send level automations being recorded even if the rotaries
        show Eq or Dyn. Pressing Send goes to the default Sends+Pan." (BST),
        and of a D700 where it went dark there: "the Send button would not
        light eventhough the faders are still showing sends" (BSU). An EQ's
        page takes the knobs and leaves the faders on the sends. A D700's lit
        key sends Mackie's Track and not its own note (BSQ), so only one may be
        lit: Send, and the EQ key is dark, its press its own note. */
    const auto lightOf = [] (PageDesk& desk, int note)
    {
        auto lit = false;

        for (const auto& message : sentOn (desk.sink, "PORTBNK1"))
            if (message.size() == 3u && message[0] == 0x90 && message[1] == note)
                lit = message[2] == 0x7f;

        return lit;
    };

    /*  Whether the EQ key was lit at any moment of three seconds: on eight
        knobs its light blinks the page's number. */
    const auto eqEverLit = [] (PageDesk& desk)
    {
        const auto before = sentOn (desk.sink, "PORTBNK1").size();
        desk.settle (150);
        const auto sent = sentOn (desk.sink, "PORTBNK1");

        for (auto at = before; at < sent.size(); ++at)
            if (sent[at].size() == 3u && sent[at][0] == 0x90 && sent[at][1] == 0x2c && sent[at][2] == 0x7f)
                return true;

        return false;
    };

    for (const std::string profile : { "mcu", "d700" })
    {
        CAPTURE (profile);
        PageDesk desk { profile, 8 };
        desk.aimAt ("CUE00001");
        desk.settle (2);
        CHECK_FALSE (lightOf (desk, 0x29));

        //  Flipped, the surface's own page: Send and Pan, on both.
        desk.fake.text ("/godot/surface/lane", "CUE00001");
        desk.fake.text ("/godot/surface/laneRec", "level");
        desk.settle (2);
        REQUIRE (desk.page().word == "show");
        CHECK (lightOf (desk, 0x29));
        CHECK (lightOf (desk, 0x2a));

        //  THE EQ'S REC TAKES THE KNOBS: Pan dark, Send still lit; the EQ key lit on a Mackie, dark on a D700.
        desk.fake.text ("/godot/surface/laneRec", "level eq");
        desk.settle (2);
        REQUIRE (desk.page().word == "eq");
        CHECK_FALSE (lightOf (desk, 0x2a));
        CHECK (lightOf (desk, 0x29));
        CHECK (eqEverLit (desk) == (profile == "mcu"));

        //  The EQ key pressed, as each surface sends it then: its next page on eight knobs, Send still lit.
        desk.press ("PORTBNK1", 0x2c);
        desk.settle (2);
        REQUIRE (desk.page().word == "eq");
        CHECK (desk.page().index == 1);
        CHECK (lightOf (desk, 0x29));
        CHECK (eqEverLit (desk) == (profile == "mcu"));

        //  SEND PRESSED - a Mackie's own note; a D700's Track, its key being the one lit: back to the sends' pans.
        desk.press ("PORTBNK1", profile == "mcu" ? 0x29 : 0x28);
        desk.settle (2);
        CHECK (desk.page().word == "show");
        CHECK (lightOf (desk, 0x29));
        CHECK (lightOf (desk, 0x2a));

        //  Flipped back: dark.
        desk.fake.text ("/godot/surface/lane", "");
        desk.fake.text ("/godot/surface/laneRec", "");
        desk.settle (2);
        CHECK_FALSE (lightOf (desk, 0x29));
    }
}

TEST_CASE ("surface bridge: on a real tree, with the EQ and the dynamics armed, the D700's EQ button walks between them (169)")
{
    /*  The author's sequence of 2026-12-19, 18:18, on his D700: Autom. on, the
        EQ's REC, then the dynamics' - "Pressing Eq on the D700 has no effect.
        It doesn't switch from the Eq to Dyn rotary display". On the show's own
        tree and lane table here, not a fake's. */
    Stage stage { "d700" };
    cue::LaneTable lanes;
    stage.parameters.setLanes (&lanes);
    stage.arm();

    surface::SurfaceSpec spec;
    spec.id = stage.surfaceId;
    spec.profile = "d700";
    spec.ports = { "PORTBNK1", "PORTBNK2" };
    spec.strips = stage.strips;
    stage.bridge.declare ({ spec }, [] (const std::string& port) { return plugged (port); });
    stage.tickOnce();

    const auto page = [&stage] { return stage.table.pageOf (stage.surfaceId).word; };

    /*  AS HIS D700 SENDS IT (heard 2026-12-19, a listener on its ports): a
        key with its light on says Mackie's Track, `0x28`, and never its own
        note. With the faders flipped the EQ key is left dark on these pages
        (BSU) - Send is the one lit - so its press is its own `0x2c`. */
    const auto pressEq = [&stage]
    {
        REQUIRE (stage.bridge.arrived ("PORTBNK1", { 0x90, 0x2c, 0x7f }));
        REQUIRE (stage.bridge.arrived ("PORTBNK1", { 0x90, 0x2c, 0x00 }));
        stage.ticks (3);
    };

    lanes.flip (stage.members[0]);
    stage.ticks (2);
    REQUIRE (page() == "show");

    lanes.setArmed ("eq", true);
    stage.ticks (2);
    REQUIRE (page() == "eq");

    lanes.setArmed ("dyn", true);
    stage.ticks (2);
    REQUIRE (page() == "dyn");

    std::string walked;
    std::vector<std::size_t> screens;

    for (int press = 0; press < 6; ++press)
    {
        stage.sink.sent.clear();
        pressEq();
        stage.ticks (10);
        walked += page() + " ";

        //  What the knobs' screens were sent for this page: SysEx, on either half.
        std::size_t rows = 0;

        for (const auto& message : stage.sink.sent)
            if (! message.bytes.empty() && message.bytes.front() == 0xf0)
                ++rows;

        screens.push_back (rows);
    }

    std::string sent;

    for (const auto rows : screens)
        sent += std::to_string (rows) + " ";

    MESSAGE ("screens sent after each press: " << sent);

    //  A page turned by hand is painted: its screens are sent, every time.
    for (const auto rows : screens)
        CHECK (rows > 0u);

    /*  FOUND, WATCHING HIS D700 (2026-12-19, 18:28): every press did move the
        page - but from the dynamics it went to the surface's own page, the
        pans, and only then to the EQ, as §141's walk does. With the faders
        flipped the pans have their own button (BSN), so the EQ button goes
        between the two families and nowhere else (BSO). */
    CHECK (walked == "eq dyn eq dyn eq dyn ");
}

TEST_CASE ("surface bridge: with a family armed the EQ button walks its pages by hand, on sixteen knobs and on eight, aimed or not (169)")
{
    /*  The author, 2026-12-19, after trying BSL: "When the Eq or Dyn are
        engaged pressing on the D700 could cycle through the pages (over flow
        and Eq<>Dyn) like on the regular panels." His session had let the aim
        go (`surface.aim ""`) with the faders flipped. */
    for (const auto strips : { 16, 8 })
    {
        CAPTURE (strips);
        PageDesk desk { "d700", strips };

        //  Flipped to a cue, nothing aimed, the dynamics' REC armed: their page.
        desk.fake.text ("/godot/surface/lane", "CUE00001");
        desk.fake.text ("/godot/surface/laneRec", "level dyn");
        desk.settle (2);
        REQUIRE (desk.page().word == "dyn");

        std::vector<std::string> walked;

        //  Flipped, the EQ key is dark on these pages (BSU): its own note, each press.
        for (int press = 0; press < 8; ++press)
        {
            desk.press ("PORTBNK1", 0x2c);
            desk.settle (2);
            walked.push_back (desk.page().word + std::to_string (desk.page().index));
        }

        std::string said;

        for (const auto& step : walked)
            said += step + " ";

        //  Between the two families, their overflow pages on eight knobs, and never the surface's own page.
        if (strips == 16)
            CHECK (said == "eq0 dyn0 eq0 dyn0 eq0 dyn0 eq0 dyn0 ");
        else
            CHECK (said == "dyn1 eq0 eq1 dyn0 dyn1 eq0 eq1 dyn0 ");

        //  NOT FLIPPED, the walk is §141's as before: EQ, dynamics, then the surface's own page.
        desk.fake.text ("/godot/surface/lane", "");
        desk.fake.text ("/godot/surface/laneRec", "");
        desk.aimAt ("CUE00001");
        desk.settle (2);
        REQUIRE (desk.page().word == "show");

        std::string plain;

        //  The first from the surface's own page, its light off: the EQ's own note. Then the lit key's.
        for (int press = 0; press < (strips == 16 ? 3 : 5); ++press)
        {
            desk.press ("PORTBNK1", press == 0 ? 0x2c : 0x28);
            desk.settle (2);
            plain += desk.page().word + std::to_string (desk.page().index) + " ";
        }

        CHECK (plain == (strips == 16 ? "eq0 dyn0 show0 " : "eq0 eq1 dyn0 dyn1 show0 "));

        //  And the EQ's own note walks as it always did, for a key whose light was dark when pressed.
        std::string own;

        for (int press = 0; press < 3; ++press)
        {
            desk.press ("PORTBNK1", 0x2c);
            desk.settle (2);
            own += desk.page().word + std::to_string (desk.page().index) + " ";
        }

        CHECK (own == (strips == 16 ? "eq0 dyn0 show0 " : "eq0 eq1 dyn0 "));

        //  With the surface on its own page no page key is lit: `0x28` there does nothing.
        if (strips == 16)
        {
            desk.press ("PORTBNK1", 0x28);
            desk.settle (2);
            CHECK (desk.page().word == "show");
        }
    }

    /*  A MACKIE'S TRACK IS A BUTTON OF ITS OWN, and is still nobody's: only a
        D700 says it for a lit key. */
    {
        PageDesk desk { "mcu", 8 };
        desk.aimAt ("CUE00001");
        desk.settle (2);
        desk.press ("PORTBNK1", 0x2c);
        desk.settle (2);
        REQUIRE (desk.page().word == "eq");
        REQUIRE (desk.page().index == 0);
        desk.press ("PORTBNK1", 0x28);
        desk.settle (2);
        CHECK (desk.page().word == "eq");
        CHECK (desk.page().index == 0);
    }
}

TEST_CASE ("surface bridge: a page change answers the hand first - its key's light, then rings and colours, the screens last")
{
    /*  The author, 2026-10-05: "I'm not sure it was very responsive." One
        thread sends to both ports, and on Windows a SysEx holds it about a
        third of a millisecond a byte: the EQ key's light went out behind its
        bank's eight strips' rows, the last screen some three hundred
        milliseconds after the first message, and a colour written a moment
        before the press waited for the rate limit (M50). */
    PageDesk desk;

    for (int n = 1; n <= 16; ++n)
        desk.fake.text ("/godot/cue/" + cueNumbered (n) + "/colour", "#FF8000");

    desk.aimAt ("CUE00001");
    desk.settle (10);

    /*  EVERY ROTARY'S COLOUR MOVES, and is written on this tick - so EQ,
        pressed on the very next, meets the rate limit on every one. */
    for (int n = 1; n <= 16; ++n)
        desk.fake.text ("/godot/cue/" + cueNumbered (n) + "/colour", "#2080FF");

    desk.sink.sent.clear();
    desk.settle (1);
    REQUIRE (colourOf (desk.sink, "PORTBNK1", 0x20).size() == 3u);
    REQUIRE (colourOf (desk.sink, "PORTBNK2", 0x27).size() == 3u);

    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2c);
    REQUIRE (desk.page().word == "eq");
    desk.publish();

    const auto& sent = desk.sink.sent;
    REQUIRE_FALSE (sent.empty());

    //  THE KEY'S OWN LIGHT, FIRST.
    CHECK (sent.front().port == "PORTBNK1");
    CHECK (sent.front().bytes == surface::led (0x2c, surface::Led::on));

    //  THE SCREENS LAST: after the first SysEx, nothing but SysEx.
    const auto firstScreen = std::find_if (sent.begin(), sent.end(), isSysEx);
    REQUIRE (firstScreen != sent.end());
    CHECK (std::all_of (firstScreen, sent.end(), isSysEx));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow (3, 0, "B1 gain")));

    //  AND EVERY ROTARY'S BAND COLOUR IN THIS TICK, though each was written the tick before.
    auto colours = 0;

    for (auto at = sent.begin(); at != firstScreen; ++at)
        if (at->bytes.size() == 3 && at->bytes[0] >= 0x91 && at->bytes[0] <= 0x93
              && at->bytes[1] >= 0x20 && at->bytes[1] <= 0x27)
            ++colours;

    CHECK (colours == 16 * 3);
    CHECK (hasBandColour (sentOn (desk.sink, "PORTBNK1"), 0x23, audio::eqBand1Colour, 1.0));

    //  ONCE: a colour that moves on the next tick waits for the rate again.
    desk.sink.sent.clear();
    desk.fake.flag ("/godot/cue/CUE00001/eqB1On", false);
    ++desk.tick;
    desk.publish();
    CHECK (colourOf (desk.sink, "PORTBNK1", 0x23).empty());
    desk.settle();
    CHECK (hasBandColour (sentOn (desk.sink, "PORTBNK1"), 0x23, audio::eqBand1Colour, surface::pageOffLight));

    //  LEAVING, the same (by `*`: EQ again walks on to the dynamics, §141): the key dark before anything else.
    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x36);
    REQUIRE (desk.page().word == "show");
    desk.publish();
    REQUIRE_FALSE (desk.sink.sent.empty());
    CHECK (desk.sink.sent.front().bytes == surface::led (0x2c, surface::Led::off));
    CHECK (std::all_of (std::find_if (desk.sink.sent.begin(), desk.sink.sent.end(), isSysEx),
                        desk.sink.sent.end(), isSysEx));
}

TEST_CASE ("surface bridge: from one page to the next, what the rotaries already show is not sent again")
{
    /*  Each cache says what the surface shows whatever page drew it, so a
        page change sends what differs (namespace draft §30.5): on eight
        rotaries the EQ is two pages, and the aimed cue's name on the third
        row of every rotary but the first is the same on both. */
    PageDesk desk ("d700", 8);
    desk.aimAt ("CUE00001");
    desk.press ("PORTBNK1", 0x2c);
    desk.settle();
    REQUIRE (desk.page().index == 0);
    REQUIRE (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (1, "Kick")));

    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2c);
    REQUIRE (desk.page().index == 1);
    desk.publish();

    const auto sent = sentOn (desk.sink, "PORTBNK1");

    //  What moved is sent: the page's word on the first rotary, the controls under each.
    CHECK (contains (sent, surface::d700DisplayRow3 (0, "EQ 2/2")));
    CHECK (contains (sent, surface::d700DisplayRow (0, 0, "B3 freq")));
    CHECK (contains (sent, surface::d700DisplayRow (7, 0, "LP freq off")));

    //  What did not is not.
    for (int element = 1; element < 8; ++element)
    {
        INFO (element);
        CHECK_FALSE (contains (sent, surface::d700DisplayRow3 (element, "Kick")));
    }
}

TEST_CASE ("surface bridge: with nothing aimed a rotary at rest is dimmed, SELECT brings every one back, and a sounding one is not dimmed")
{
    /*  The author, 2026-10-05: "Dim the RGB LEDs in the rotaries when no
        media file is selected." Selected is SELECT's aim (AJ), not the cue
        list's pick. */
    PageDesk desk;
    desk.fake.text ("/godot/cue/CUE00002/colour", "#FF8000");

    //  Strip three sounds a pure red, and its run has no envelope yet: its light is the timbre's, whole.
    desk.fake.text ("/godot/slot/STRIP003/word", "playing");
    desk.fake.text ("/godot/slot/STRIP003/holder", "RUN00003");
    desk.fake.text ("/godot/run/RUN00003/timbre", "0 1 0.5");
    desk.settle();

    const auto orange = surface::Rgb { 127, 64, 0 };
    const auto dim = surface::Rgb { static_cast<int> (std::lround (127 * surface::noAimLight)),
                                    static_cast<int> (std::lround (64 * surface::noAimLight)), 0 };

    CHECK (surface::noAimLight > 0.0);
    CHECK (surface::noAimLight < 1.0);
    CHECK (lastColourOf (desk.sink, "PORTBNK1", 0x21) == surface::forTheLeds (dim));
    CHECK (lastColourOf (desk.sink, "PORTBNK1", 0x22) == surface::Rgb { 127, 0, 0 });

    //  STILL A COLOUR, dimmed: the D700's steps carry it well clear of dark.
    CHECK (surface::forTheLeds (dim).red >= 8);

    //  A strip with no colour is dark, aimed or not.
    CHECK (lastColourOf (desk.sink, "PORTBNK1", 0x23) == surface::Rgb { 0, 0, 0 });

    //  AIMED - at another strip's cue - and every rotary at rest is at full again.
    desk.sink.sent.clear();
    desk.aimAt ("CUE00001");
    desk.settle();
    CHECK (lastColourOf (desk.sink, "PORTBNK1", 0x21) == surface::forTheLeds (orange));

    //  Let go, dimmed again.
    desk.sink.sent.clear();
    desk.aimAt ("");
    desk.settle();
    CHECK (lastColourOf (desk.sink, "PORTBNK1", 0x21) == surface::forTheLeds (dim));
}

TEST_CASE ("surface bridge: a position with no strip is dark, says so, and does nothing")
{
    /*  The author's D700 has sixteen faders and their show twelve strips; the
        four past the last were never painted, and the firmware's idle
        animation ran under them (namespace draft §30.5). */
    PageDesk desk ("d700", 12);
    desk.settle (4);

    const auto second = sentOn (desk.sink, "PORTBNK2");

    for (int element = 4; element < 8; ++element)
    {
        INFO (element);
        CHECK (contains (second, surface::d700DisplayRow (element, 0, "")));
        CHECK (contains (second, surface::d700DisplayRow (element, 1, "")));
        CHECK (contains (second, surface::d700DisplayRow3 (element, "no strip")));
        CHECK (contains (second, surface::d700Ring (element, 0, 2)));
        CHECK (lastColourOf (desk.sink, "PORTBNK2", 0x20 + element) == surface::Rgb { 0, 0, 0 });
        CHECK (contains (second, surface::led (0x18 + element, surface::Led::off)));     // SELECT
        CHECK (contains (second, surface::led (0x10 + element, surface::Led::off)));     // MUTE
        CHECK (contains (second, surface::led (0x08 + element, surface::Led::off)));     // SOLO
        CHECK (contains (second, surface::led (0x00 + element, surface::Led::off)));     // REC
        CHECK (contains (second, surface::meter (element, 0)));

        //  The fader to the bottom, a step short of it first, as any fader nobody has placed.
        const auto moves = motorMoves (desk.sink, "PORTBNK2", element);
        REQUIRE (moves.size() == 2u);
        CHECK (moves.front() == surface::motorStepPerTick);
        CHECK (moves.back() == 0);
    }

    //  The twelfth strip is still its own.
    CHECK (contains (second, surface::d700DisplayRow (3, 0, "Clip 12")));
    CHECK_FALSE (contains (second, surface::d700DisplayRow3 (3, "no strip")));

    //  PAINTED ONCE, and only its surround re-asserted, which the idle animation takes back.
    desk.sink.sent.clear();
    desk.settle (static_cast<int> (surface::idleColourReassertTicks) + 1);
    CHECK (colourOf (desk.sink, "PORTBNK2", 0x24).size() == 3u);
    CHECK_FALSE (contains (sentOn (desk.sink, "PORTBNK2"), surface::d700DisplayRow3 (4, "no strip")));
    CHECK (motorMoves (desk.sink, "PORTBNK2", 4).empty());

    //  On a page too: an EQ page has twelve rotaries, and the thirteenth is still nobody's.
    desk.aimAt ("CUE00001");
    desk.sink.sent.clear();
    desk.press ("PORTBNK1", 0x2c);
    REQUIRE (desk.page().word == "eq");
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK2"), surface::d700DisplayRow (3, 0, "B4 shape")));
    CHECK_FALSE (contains (sentOn (desk.sink, "PORTBNK2"), surface::d700DisplayRow (4, 0, "B4 freq")));
    CHECK (lastColourOf (desk.sink, "PORTBNK2", 0x24).red == -1);              // dark already, and not resent

    //  TOUCHED, MOVED, PRESSED, TURNED: nothing. The same SELECT on the twelfth strip aims.
    desk.press ("PORTBNK1", 0x2c);
    desk.submitted.clear();
    desk.hands ({ { "PORTBNK2", { 0x90, 0x68 + 4, 0x7f } },
                  { "PORTBNK2", { 0xe4, 0x00, 0x40 } },
                  { "PORTBNK2", { 0x90, 0x68 + 4, 0x00 } },
                  { "PORTBNK2", { 0xb0, 0x14, 0x01 } } });
    desk.press ("PORTBNK2", 0x20 + 4);
    desk.press ("PORTBNK2", 0x18 + 4);
    desk.press ("PORTBNK2", 0x10 + 4);
    desk.press ("PORTBNK2", 0x08 + 4);
    desk.press ("PORTBNK2", 0x00 + 4);
    CHECK (desk.submitted.empty());

    desk.press ("PORTBNK2", 0x18 + 3);
    CHECK (desk.writes() == std::vector<std::string> { "surface.aim CUE00012" });
}

//==============================================================================
TEST_CASE ("surface bridge: a DCA's ring shows what it rides - its sounds by timbre and loudness, its pictures by their tint")
{
    /*  Namespace draft §38, WR: the members a DCA's trim reaches - its own
        marks, a DCA inside it, an output it rides - blended as one colour,
        a sound by its timbre weighted by its loudness, a picture by its tint
        weighted by how bright it is; the light moves with the loudest
        sounding member; a picture up but see-through is a tenth of white; a
        DCA with nothing up has no light. */
    FakeTree fake;
    fake.text ("/godot/dca/order", "DCA00001 DCA00002 DCA00003 DCA00004");
    fake.text ("/godot/dca/DCA00002/dca", "DCA00001");               // 2 sits inside 1

    fake.text ("/godot/run/order", "RUN00001 RUN00002 RUN00003 RUN00004 RUN00005");

    //  A red sound at -6 dB, marked with 2.
    fake.text ("/godot/run/RUN00001/state", "playing");
    fake.text ("/godot/run/RUN00001/cue", "CUE00001");
    fake.text ("/godot/run/RUN00001/timbre", "0 1 0.5");
    fake.number ("/godot/run/RUN00001/meter", -6.0);
    fake.text ("/godot/cue/CUE00001/kind", "media");
    fake.text ("/godot/cue/CUE00001/dca", "DCA00002");

    //  A blue picture, fully up, marked with 2.
    fake.text ("/godot/run/RUN00002/state", "playing");
    fake.text ("/godot/run/RUN00002/cue", "CUE00002");
    fake.text ("/godot/run/RUN00002/tint", "#0000FF");
    fake.text ("/godot/cue/CUE00002/kind", "video");
    fake.text ("/godot/cue/CUE00002/dca", "DCA00002");

    //  A green sound at 0 dB, unmarked, through an output 1 rides.
    fake.text ("/godot/run/RUN00003/state", "playing");
    fake.text ("/godot/run/RUN00003/cue", "CUE00003");
    fake.text ("/godot/run/RUN00003/timbre", "120 1 0.5");
    fake.number ("/godot/run/RUN00003/meter", 0.0);
    fake.text ("/godot/cue/CUE00003/kind", "media");
    fake.text ("/godot/cue/CUE00003/directOut", "BUS00001");
    fake.text ("/godot/bus/BUS00001/dca", "DCA00001");

    //  A picture up but see-through, marked with 3.
    fake.text ("/godot/run/RUN00004/state", "playing");
    fake.text ("/godot/run/RUN00004/cue", "CUE00004");
    fake.text ("/godot/run/RUN00004/tint", "#000000");
    fake.text ("/godot/cue/CUE00004/kind", "video");
    fake.text ("/godot/cue/CUE00004/dca", "DCA00003");

    //  A sound marked with 4 that has ended: nothing.
    fake.text ("/godot/run/RUN00005/state", "done");
    fake.text ("/godot/run/RUN00005/cue", "CUE00005");
    fake.text ("/godot/cue/CUE00005/kind", "media");
    fake.text ("/godot/cue/CUE00005/dca", "DCA00004");

    const auto snapshot = fake.publish (1);
    const auto lights = surface::dcaLights (*snapshot);

    const auto red = surface::colourFromTimbre ("0 1 0.5").value();
    const auto green = surface::colourFromTimbre ("120 1 0.5").value();
    const auto half = std::pow (10.0, -6.0 / 20.0);

    //  2: the red sound by its loudness, the blue picture by its brightness.
    REQUIRE (lights.count ("DCA00002") == 1);
    const auto two = lights.at ("DCA00002");
    REQUIRE (two.colour.has_value());
    CHECK (two.colour->red == static_cast<int> (std::lround (red.red * half / (half + 1.0))));
    CHECK (two.colour->blue == static_cast<int> (std::lround (127.0 / (half + 1.0))));
    CHECK (two.loudestRun == "RUN00001");

    //  1: everything 2 has, and the green sound through its output - the loudest.
    REQUIRE (lights.count ("DCA00001") == 1);
    const auto one = lights.at ("DCA00001");
    CHECK (one.loudestRun == "RUN00003");
    CHECK (one.colour->green == static_cast<int> (std::lround (green.green * 1.0 / (half + 1.0 + 1.0))));

    //  3: a tenth of white, so the rotary stays visible.
    REQUIRE (lights.count ("DCA00003") == 1);
    const auto three = surface::restingLight (lights.at ("DCA00003"));
    CHECK (three == surface::Rgb { 13, 13, 13 });
    CHECK (lights.at ("DCA00003").loudestRun.empty());

    //  4: its only member has ended.
    CHECK (lights.count ("DCA00004") == 0);
}

TEST_CASE ("surface bridge: a DCA strip's meter shows what it rides - its loudest sound, else its pictures' brightness, never under one step")
{
    /*  Namespace draft §128, the author 2026-11-03, reading an X-Touch's
        meters: "could the DCA also show signal (audio)?" - and with pictures
        only, "the plain brightness with a minimum of 1 lit segment". */
    RecordingSink sink;
    surface::SurfaceTable table;
    surface::SurfaceBridge bridge { sink, table };
    tree::TouchTable touches;
    FakeTree fake;

    surface::SurfaceSpec spec;
    spec.id = "SURF0001";
    spec.profile = "mcu";
    spec.ports = { "PORTMCU1" };

    fake.text ("/godot/dca/order", "DCA00001 DCA00002 DCA00003 DCA00004");
    fake.text ("/godot/run/order", "RUN00001 RUN00002 RUN00003 RUN00004");

    for (int k = 1; k <= 4; ++k)
    {
        const auto strip = "STRIP00" + std::to_string (k);
        const auto dca = "DCA0000" + std::to_string (k);
        spec.strips.push_back (strip);
        fake.text ("/godot/slot/" + strip + "/role", "dca");
        fake.text ("/godot/slot/" + strip + "/dca", dca);
        fake.text ("/godot/slot/" + strip + "/word", "dca");
        fake.text ("/godot/slot/" + strip + "/target", "/godot/dca/" + dca + "/trim");
        fake.number ("/godot/dca/" + dca + "/trim", 0.0);
    }

    //  1: a sound at -6 dB and a quieter one; 2: a white picture fully up; 3: a picture up but see-through; 4: nothing.
    const auto run = [&fake] (const std::string& id, const std::string& cue, const std::string& kind,
                              const std::string& dca)
    {
        fake.text ("/godot/run/" + id + "/state", "playing");
        fake.text ("/godot/run/" + id + "/cue", cue);
        fake.text ("/godot/cue/" + cue + "/kind", kind);
        fake.text ("/godot/cue/" + cue + "/dca", dca);
    };

    run ("RUN00001", "CUE00001", "media", "DCA00001");
    fake.text ("/godot/run/RUN00001/timbre", "0 1 0.5");
    fake.number ("/godot/run/RUN00001/meter", -6.0);
    run ("RUN00002", "CUE00002", "media", "DCA00001");
    fake.text ("/godot/run/RUN00002/timbre", "120 1 0.5");
    fake.number ("/godot/run/RUN00002/meter", -30.0);
    run ("RUN00003", "CUE00003", "video", "DCA00002");
    fake.text ("/godot/run/RUN00003/tint", "#FFFFFF");
    run ("RUN00004", "CUE00004", "video", "DCA00003");
    fake.text ("/godot/run/RUN00004/tint", "#000000");

    bridge.declare ({ spec }, [] (const std::string&) { return plugged ("X-Touch"); });

    for (std::int64_t tick = 1; tick <= 6; ++tick)
        bridge.afterTick (fake.publish (tick), touches, tick);

    const auto sent = sentOn (sink, "PORTMCU1");
    CHECK (contains (sent, surface::meter (0, surface::meterStepFor (-6.0))));       // the loudest sound
    CHECK_FALSE (contains (sent, surface::meter (0, surface::meterStepFor (-30.0))));
    CHECK (contains (sent, surface::meter (1, static_cast<int> (surface::meterStepsDb.size()))));   // white, full
    CHECK (contains (sent, surface::meter (2, 1)));                                   // see-through: one step
    CHECK_FALSE (contains (sent, surface::meter (3, 1)));                             // nothing up: dark

    //  ITS SOUND ENDS: dark once, the peak hold cleared.
    fake.text ("/godot/run/RUN00001/state", "done");
    fake.text ("/godot/run/RUN00002/state", "done");
    sink.sent.clear();

    for (std::int64_t tick = 7; tick <= 12; ++tick)
        bridge.afterTick (fake.publish (tick), touches, tick);

    CHECK (contains (sentOn (sink, "PORTMCU1"), surface::meter (0, 0)));
    CHECK (contains (sentOn (sink, "PORTMCU1"), surface::meterClearPeak (0)));

    /*  "When nothing is assigned or when all is quiet, then no minimal LED"
        (the author): a sound under the DCA that is silent, beside a picture
        that is up, reads nought - the step a picture keeps lit is for
        pictures alone. */
    fake.text ("/godot/run/RUN00001/state", "playing");
    fake.number ("/godot/run/RUN00001/meter", -120.0);
    run ("RUN00005", "CUE00005", "video", "DCA00001");
    fake.text ("/godot/run/order", "RUN00001 RUN00002 RUN00003 RUN00004 RUN00005");
    fake.text ("/godot/run/RUN00005/tint", "#FFFFFF");
    sink.sent.clear();

    for (std::int64_t tick = 13; tick <= 18; ++tick)
        bridge.afterTick (fake.publish (tick), touches, tick);

    CHECK (contains (sentOn (sink, "PORTMCU1"), surface::meter (0, 0)));
    CHECK_FALSE (contains (sentOn (sink, "PORTMCU1"), surface::meter (0, 1)));
}

//==============================================================================
/*  THE KNOB ABOVE A DCA STRIP (namespace draft §50): what it reaches, the value
    it shows, what a turn writes, and what its screen and ring say. */
TEST_CASE ("dca knob: the marks a knob reaches are found through the runs' parents, each once, the newest run's nearest shown first (§50, ABY)")
{
    FakeTree fake;
    fake.text ("/godot/dca/order", "DCA00001 DCA00002");
    fake.text ("/godot/dca/DCA00002/dca", "DCA00001");     // 2 inside 1
    fake.text ("/godot/run/order", "RUN00001 RUN00002 RUN00003 RUN00004 RUN00005 RUN00006 RUN00007 RUN00008");

    const auto run = [&fake] (const char* id, const char* kind, const char* cue, const char* state,
                              double started, const char* parent)
    {
        const auto base = std::string ("/godot/run/") + id + "/";
        fake.text (base + "kind", kind);
        fake.text (base + "cue", cue);
        fake.text (base + "state", state);
        fake.number (base + "started", started);
        fake.text (base + "parent", parent);
    };

    //  A movie marked with 2, its locked sound playing under its run; the sound's own cue unmarked.
    run ("RUN00001", "video", "MOV00001", "playing", 10.0, "");
    run ("RUN00002", "media", "SND00001", "playing", 10.0, "RUN00001");
    fake.text ("/godot/cue/MOV00001/dca", "DCA00002");
    fake.number ("/godot/cue/MOV00001/dcaCurve", 20.0);
    fake.number ("/godot/cue/MOV00001/dcaOffset", -3.0);
    fake.text ("/godot/cue/SND00001/dca", "");

    //  A group marked with 1, two of its sounds playing under its run: its mark once.
    run ("RUN00003", "group", "GRP00001", "playing", 20.0, "");
    run ("RUN00004", "media", "SND00002", "playing", 30.0, "RUN00003");
    run ("RUN00005", "media", "SND00003", "playing", 20.0, "RUN00003");
    fake.text ("/godot/cue/GRP00001/dca", "DCA00001");
    fake.number ("/godot/cue/GRP00001/dcaOffset", -6.0);

    /*  A member fired by name while its group is not running: the cue's parent
        is a marked group, the run has none - nothing that group's mark says
        reaches it, so the knob does not write it. */
    run ("RUN00006", "media", "SND00004", "playing", 40.0, "");
    fake.text ("/godot/cue/SND00004/parent", "GRP00002");
    fake.text ("/godot/cue/GRP00002/dca", "DCA00001");

    //  Ended and armed, though marked: nothing playing.
    run ("RUN00007", "media", "SND00005", "done", 50.0, "");
    run ("RUN00008", "media", "SND00006", "armed", 60.0, "");
    fake.text ("/godot/cue/SND00005/dca", "DCA00001");
    fake.text ("/godot/cue/SND00006/dca", "DCA00001");

    const auto snapshot = fake.publish (1);
    const auto marks = surface::dcaMarksUnder (*snapshot);

    //  2: the movie's mark, with a picture and a sound under it.
    REQUIRE (marks.count ("DCA00002") == 1);
    const auto& two = marks.at ("DCA00002");
    REQUIRE (two.size() == 1u);
    CHECK (two[0].id == "MOV00001");
    CHECK (two[0].picture);
    CHECK (two[0].sound);
    CHECK (two[0].curve == doctest::Approx (20.0));
    CHECK (two[0].offsetDb == doctest::Approx (-3.0));

    //  1: through 2 the movie's, and the group's once - the group's first, its newest run started last.
    REQUIRE (marks.count ("DCA00001") == 1);
    const auto& one = marks.at ("DCA00001");
    std::vector<std::string> cues;

    for (const auto& mark : one)
        cues.push_back (mark.id);

    CHECK (cues == std::vector<std::string> { "GRP00001", "MOV00001" });
    CHECK (one[0].sound);
    CHECK_FALSE (one[0].picture);
}

TEST_CASE ("dca knob: the value shown, a turn's writes, its words and its ring (§50, ABX, ABY, ABZ)")
{
    using surface::KnobMode;

    //  Shown first to last: a movie with its sound, a group of pictures, a sound alone.
    std::vector<surface::DcaMark> marks (3);
    marks[0].id = "MOV00001";
    marks[0].curve = 20.0;
    marks[0].offsetDb = -3.0;
    marks[0].picture = true;
    marks[0].sound = true;
    marks[1].id = "GRP00001";
    marks[1].curve = 40.0;
    marks[1].offsetDb = -3.0;
    marks[1].picture = true;
    marks[2].id = "SND00001";
    marks[2].offsetDb = -6.0;
    marks[2].sound = true;

    //  THE VALUE SHOWN is the first mark the mode moves; another saying otherwise is a disagreement.
    const auto curve = surface::knobReading (marks, KnobMode::curve);
    CHECK (curve.any);
    CHECK (curve.value == doctest::Approx (20.0));
    CHECK (curve.disagree);

    const auto offset = surface::knobReading (marks, KnobMode::offset);
    CHECK (offset.value == doctest::Approx (-3.0));
    CHECK (offset.disagree);

    CHECK_FALSE (surface::knobReading ({ marks[2] }, KnobMode::curve).any);

    using Writes = std::vector<std::pair<std::string, std::string>>;

    //  A TURN: three detents up the curve on the marks with a picture, two down the offset on those with a sound.
    CHECK (surface::knobTurned (KnobMode::curve, 20.0, 3) == doctest::Approx (26.0));
    CHECK (surface::knobWrites (marks, KnobMode::curve, 3)
             == Writes { { "/godot/cue/MOV00001/dcaCurve", "26" }, { "/godot/cue/GRP00001/dcaCurve", "26" } });

    CHECK (surface::knobTurned (KnobMode::offset, -3.0, -2) == doctest::Approx (-4.0));
    CHECK (surface::knobWrites (marks, KnobMode::offset, -2)
             == Writes { { "/godot/cue/MOV00001/dcaOffset", "-4" }, { "/godot/cue/SND00001/dcaOffset", "-4" } });

    //  A mark already there is not written, a mark reached twice once, and the ends hold.
    CHECK (surface::knobWrites (marks, KnobMode::offset, 0) == Writes { { "/godot/cue/SND00001/dcaOffset", "-3" } });
    CHECK (surface::knobWrites ({ marks[2], marks[2] }, KnobMode::offset, 10).size() == 1u);
    CHECK (surface::knobTurned (KnobMode::curve, 98.0, 5) == doctest::Approx (100.0));
    CHECK (surface::knobTurned (KnobMode::offset, 11.0, 10) == doctest::Approx (12.0));
    CHECK (surface::knobTurned (KnobMode::offset, -23.5, -5) == doctest::Approx (-24.0));

    //  THE WORDS, in eight characters and in seven, never longer.
    const auto said = [] (KnobMode mode, bool any, double value, bool disagree, int width)
    {
        surface::KnobReading reading;
        reading.any = any;
        reading.value = value;
        reading.disagree = disagree;
        const auto words = surface::knobWords (mode, reading, width);
        CHECK (static_cast<int> (words.size()) <= width);
        return words;
    };

    CHECK (said (KnobMode::curve, true, 20.0, false, 8) == "pic +20");
    CHECK (said (KnobMode::curve, true, -100.0, true, 8) == "pic*-100");
    CHECK (said (KnobMode::offset, true, -3.5, false, 8) == "snd -3.5");
    CHECK (said (KnobMode::offset, true, -24.0, true, 8) == "snd*-24");
    CHECK (said (KnobMode::offset, true, 0.0, false, 8) == "snd 0");
    CHECK (said (KnobMode::curve, false, 0.0, false, 8) == "pic --");
    CHECK (said (KnobMode::curve, true, 20.0, false, 7) == "p +20");
    CHECK (said (KnobMode::offset, true, -3.5, true, 7) == "s*-3.5");

    //  THE RING: the middle at straight and at nought dB, the offset's halves unequal.
    CHECK (surface::knobRingFraction (KnobMode::curve, 0.0) == doctest::Approx (0.5));
    CHECK (surface::knobRingFraction (KnobMode::curve, -100.0) == doctest::Approx (0.0));
    CHECK (surface::knobRingFraction (KnobMode::curve, 100.0) == doctest::Approx (1.0));
    CHECK (surface::knobRingFraction (KnobMode::offset, 0.0) == doctest::Approx (0.5));
    CHECK (surface::knobRingFraction (KnobMode::offset, -24.0) == doctest::Approx (0.0));
    CHECK (surface::knobRingFraction (KnobMode::offset, -12.0) == doctest::Approx (0.25));
    CHECK (surface::knobRingFraction (KnobMode::offset, 6.0) == doctest::Approx (0.75));
    CHECK (surface::knobRingFraction (KnobMode::offset, 12.0) == doctest::Approx (1.0));

    //  WHERE A STRIP STARTS: on the curve with pictures assigned, on the offset otherwise.
    surface::DcaContents sounds;
    sounds.sound = true;
    auto both = sounds;
    both.picture = true;
    CHECK (surface::knobStartMode (sounds) == KnobMode::offset);
    CHECK (surface::knobStartMode (both) == KnobMode::curve);

    //  AND THE RANGES ARE THE ROWS': one table, said twice.
    for (const auto* row : doc::Schema::rowsForOwner ("mark"))
    {
        INFO ("row " << row->name);
        const auto curveRow = row->name == "dcaCurve";
        CHECK (row->minimum == doctest::Approx (curveRow ? surface::knobCurveMin : surface::knobOffsetMinDb));
        CHECK (row->maximum == doctest::Approx (curveRow ? surface::knobCurveMax : surface::knobOffsetMaxDb));
    }
}

TEST_CASE ("dca knob: the outputs and canvases a DCA rides come after the cues' marks, playing or not, outputs in channel order (§109, BBI, BBL)")
{
    FakeTree fake;
    fake.text ("/godot/dca/order", "DCA00001 DCA00002");
    fake.text ("/godot/dca/DCA00002/dca", "DCA00001");     // 2 inside 1

    //  Two outputs on 2, listed out of channel order; one on no DCA.
    fake.number ("/godot/bus/BUS00002/firstChannel", 4.0);
    fake.number ("/godot/bus/BUS00002/trim", -6.0);
    fake.text ("/godot/bus/BUS00002/dca", "DCA00002");
    fake.number ("/godot/bus/BUS00001/firstChannel", 0.0);
    fake.number ("/godot/bus/BUS00001/trim", -3.0);
    fake.text ("/godot/bus/BUS00001/dca", "DCA00002");
    fake.number ("/godot/bus/BUS00003/firstChannel", 2.0);
    fake.text ("/godot/bus/BUS00003/dca", "");

    //  A canvas on 1, with its curve.
    fake.text ("/godot/canvas/order", "VD000011");
    fake.text ("/godot/canvas/VD000011/dca", "DCA00001");
    fake.number ("/godot/canvas/VD000011/dcaCurve", 30.0);

    //  A movie marked with 1, playing.
    fake.text ("/godot/run/order", "RUN00001");
    fake.text ("/godot/run/RUN00001/kind", "video");
    fake.text ("/godot/run/RUN00001/cue", "MOV00001");
    fake.text ("/godot/run/RUN00001/state", "playing");
    fake.number ("/godot/run/RUN00001/started", 10.0);
    fake.text ("/godot/cue/MOV00001/dca", "DCA00001");

    const auto marks = surface::dcaMarksUnder (*fake.publish (1));

    const auto placesOf = [] (const std::vector<surface::DcaMark>& under)
    {
        std::vector<std::string> out;

        for (const auto& mark : under)
            out.push_back ((mark.place == surface::MarkPlace::cue      ? "cue "
                            : mark.place == surface::MarkPlace::output ? "output "
                                                                       : "canvas ")
                           + mark.id);

        return out;
    };

    //  2: its two outputs, by channel; nothing plays under it.
    REQUIRE (marks.count ("DCA00002") == 1);
    CHECK (placesOf (marks.at ("DCA00002")) == std::vector<std::string> { "output BUS00001", "output BUS00002" });
    CHECK (marks.at ("DCA00002")[0].sound);
    CHECK_FALSE (marks.at ("DCA00002")[0].picture);
    CHECK (marks.at ("DCA00002")[0].offsetDb == doctest::Approx (-3.0));

    //  1: the movie first, then 2's outputs handed up, then its canvas.
    REQUIRE (marks.count ("DCA00001") == 1);
    CHECK (placesOf (marks.at ("DCA00001"))
           == std::vector<std::string> { "cue MOV00001", "output BUS00001", "output BUS00002", "canvas VD000011" });
    CHECK (marks.at ("DCA00001")[3].picture);
    CHECK_FALSE (marks.at ("DCA00001")[3].sound);
    CHECK (marks.at ("DCA00001")[3].curve == doctest::Approx (30.0));
}

TEST_CASE ("dca knob: a turn sets the cues' marks and moves each output and canvas by the same detents from its own, each held to its row (§109, BBM)")
{
    using surface::KnobMode;
    using surface::MarkPlace;
    using Writes = std::vector<std::pair<std::string, std::string>>;

    const auto place = [] (MarkPlace where, const char* id, double value)
    {
        surface::DcaMark mark;
        mark.id = id;
        mark.place = where;
        mark.offsetDb = where == MarkPlace::output ? value : 0.0;
        mark.curve = where == MarkPlace::canvas ? value : 0.0;
        mark.sound = where == MarkPlace::output;
        mark.picture = where == MarkPlace::canvas;
        return mark;
    };

    //  TWO OUTPUTS keep their gap: -3 and -6, one detent up.
    const std::vector<surface::DcaMark> outputs { place (MarkPlace::output, "BUS00001", -3.0),
                                                  place (MarkPlace::output, "BUS00002", -6.0) };

    const auto reading = surface::knobReading (outputs, KnobMode::offset);
    CHECK (reading.any);
    CHECK (reading.place == MarkPlace::output);
    CHECK (reading.value == doctest::Approx (-3.0));
    CHECK (reading.disagree);

    CHECK (surface::knobWrites (outputs, KnobMode::offset, 1)
           == Writes { { "/godot/bus/BUS00001/trim", "-2.5" }, { "/godot/bus/BUS00002/trim", "-5.5" } });
    CHECK_FALSE (surface::knobReading (outputs, KnobMode::curve).any);

    //  A TRIM reaches lower than a mark's offset, and the top holds each on its own.
    CHECK (surface::knobTurned (KnobMode::offset, -30.0, -4, MarkPlace::output) == doctest::Approx (-32.0));
    CHECK (surface::knobTurned (KnobMode::offset, -30.0, -4) == doctest::Approx (-24.0));
    CHECK (surface::knobWrites ({ place (MarkPlace::output, "BUS00001", 11.0), place (MarkPlace::output, "BUS00002", 9.0) },
                                KnobMode::offset, 4)
           == Writes { { "/godot/bus/BUS00001/trim", "12" }, { "/godot/bus/BUS00002/trim", "11" } });
    CHECK (surface::knobTurned (KnobMode::offset, -119.0, -4, MarkPlace::output) == doctest::Approx (-120.0));

    //  A CANVAS by its curve, by 2 % a detent.
    CHECK (surface::knobWrites ({ place (MarkPlace::canvas, "VD000011", 30.0) }, KnobMode::curve, -3)
           == Writes { { "/godot/canvas/VD000011/dcaCurve", "24" } });

    //  BOTH AT ONCE (BBJ): the playing cue's mark set to the shown value turned, the outputs moved, in one write.
    surface::DcaMark movie;
    movie.id = "MOV00001";
    movie.offsetDb = 12.0;
    movie.picture = true;
    movie.sound = true;

    std::vector<surface::DcaMark> all { movie };
    all.insert (all.end(), outputs.begin(), outputs.end());

    CHECK (surface::knobReading (all, KnobMode::offset).place == MarkPlace::cue);

    //  The mark at its top stays; the outputs still move.
    CHECK (surface::knobWrites (all, KnobMode::offset, 2)
           == Writes { { "/godot/bus/BUS00001/trim", "-2" }, { "/godot/bus/BUS00002/trim", "-5" } });
    CHECK (surface::knobWrites (all, KnobMode::offset, -2)
           == Writes { { "/godot/cue/MOV00001/dcaOffset", "11" },
                       { "/godot/bus/BUS00001/trim", "-4" },
                       { "/godot/bus/BUS00002/trim", "-7" } });

    //  AND THE TRIM'S RANGE IS THE ROW'S: one table, said twice.
    for (const auto* row : doc::Schema::rowsForOwner ("bus"))
        if (std::string_view (row->name) == "trim")
        {
            CHECK (row->minimum == doctest::Approx (surface::knobTrimMinDb));
            CHECK (row->maximum == doctest::Approx (surface::knobTrimMaxDb));
        }

    for (const auto* row : doc::Schema::rowsForOwner ("canvas"))
        if (std::string_view (row->name) == "dcaCurve")
        {
            CHECK (row->minimum == doctest::Approx (surface::knobCurveMin));
            CHECK (row->maximum == doctest::Approx (surface::knobCurveMax));
        }
}

namespace
{
    /*  A D700 WHOSE FIRST STRIP RIDES A DCA, and a movie playing under it with
        its locked sound (namespace draft §50): the movie's mark carries a
        curve of 20 and an offset of -3. */
    struct KnobDesk : PageDesk
    {
        explicit KnobDesk (const std::string& profile = "d700", int stripCount = 16)
            : PageDesk (profile, stripCount)
        {
            fake.text ("/godot/dca/order", "DCA00001");
            fake.text ("/godot/dca/DCA00001/name", "Screens");
            fake.text ("/godot/slot/STRIP001/role", "dca");
            fake.text ("/godot/slot/STRIP001/dca", "DCA00001");
            fake.text ("/godot/slot/STRIP001/word", "dca");
            fake.text ("/godot/slot/STRIP001/cue", "");
            fake.text ("/godot/run/order", "");
            publish();
        }

        void playMovie (double curve = 20.0, double offset = -3.0)
        {
            fake.text ("/godot/cue/MOV00001/kind", "video");
            fake.text ("/godot/cue/MOV00001/dca", "DCA00001");
            fake.number ("/godot/cue/MOV00001/dcaCurve", curve);
            fake.number ("/godot/cue/MOV00001/dcaOffset", offset);
            fake.text ("/godot/cue/SND00001/kind", "media");

            fake.text ("/godot/run/order", "RUN00001 RUN00002");
            fake.text ("/godot/run/RUN00001/kind", "video");
            fake.text ("/godot/run/RUN00001/cue", "MOV00001");
            fake.text ("/godot/run/RUN00001/state", "playing");
            fake.number ("/godot/run/RUN00001/started", 10.0);
            fake.text ("/godot/run/RUN00002/kind", "media");
            fake.text ("/godot/run/RUN00002/cue", "SND00001");
            fake.text ("/godot/run/RUN00002/state", "playing");
            fake.number ("/godot/run/RUN00002/started", 10.0);
            fake.text ("/godot/run/RUN00002/parent", "RUN00001");

            //  A mark is an edit to the show: the revision the bridge reads its letters by moves.
            fake.number ("/godot/document/revision", 2.0);
            publish();
        }

        void turn (std::vector<std::uint8_t> detents, int element = 0)
        {
            std::vector<std::pair<std::string, midi::Bytes>> bytes;

            for (const auto value : detents)
                bytes.push_back ({ "PORTBNK1", { 0xb0, static_cast<std::uint8_t> (0x10 + element), value } });

            hands (bytes);
        }
    };
}

TEST_CASE ("dca level words: decibels for sound, the opacity for a picture through its curve, both for both (§80)")
{
    /*  The author, 2026-10-17: "When a DCA has only video can the opacity % be
        shown instead of the dB? When a DCA has both then show both. The
        percentage should take into account the curve if possible. This may
        change depending on the running cues assigned to the DCA." */
    const surface::DcaContents nothing {};
    const surface::DcaContents pictures { false, true };
    const surface::DcaContents both { true, true };

    const auto percentAt = [] (double decibels, double curve)
    {
        return std::to_string (std::llround (wfg::video::shapedOpacity (wfg::video::opacityForTrim (decibels), curve) * 100.0));
    };

    //  Sound, or nothing at all: the level as ever.
    CHECK (surface::dcaLevelWords (-6.2, {}, nothing, 12) == "-6.2 dB");
    CHECK (surface::dcaLevelWords (-120.0, {}, nothing, 12) == "-inf dB");

    //  Pictures assigned and nothing playing: the opacity, straight.
    CHECK (surface::dcaLevelWords (-20.0, {}, pictures, 12) == percentAt (-20.0, 0.0) + " %");
    CHECK (surface::dcaLevelWords (0.0, {}, pictures, 12) == "100 %");
    CHECK (surface::dcaLevelWords (-120.0, {}, pictures, 12) == "0 %");

    //  Both assigned: both, compact in fewer than eleven characters.
    CHECK (surface::dcaLevelWords (-20.0, {}, both, 12) == "-20.0 dB " + percentAt (-20.0, 0.0) + "%");
    CHECK (surface::dcaLevelWords (-20.0, {}, both, 7) == "-20 " + percentAt (-20.0, 0.0) + "%");

    //  WHAT PLAYS DECIDES: a picture with its curve - the first shown - though sound is assigned too.
    std::vector<surface::DcaMark> playing (2);
    playing[0].id = "MOV00001";
    playing[0].picture = true;
    playing[0].curve = 100.0;
    playing[1].id = "MOV00002";
    playing[1].picture = true;
    playing[1].curve = -100.0;

    CHECK (surface::dcaLevelWords (-20.0, playing, both, 12) == percentAt (-20.0, 100.0) + " %");
    CHECK (percentAt (-20.0, 100.0) != percentAt (-20.0, 0.0));

    //  And a sound alone playing under a DCA with pictures assigned: decibels.
    std::vector<surface::DcaMark> sound (1);
    sound[0].id = "SND00001";
    sound[0].sound = true;
    CHECK (surface::dcaLevelWords (-20.0, sound, both, 12) == "-20.0 dB");

    /*  A CANVAS THE DCA RIDES (§109, BBO): nothing playing, so what is assigned
        decides - and the opacity is through the canvas's curve. An output
        beside it is not something playing either. */
    std::vector<surface::DcaMark> places (2);
    places[0].id = "BUS00001";
    places[0].place = surface::MarkPlace::output;
    places[0].sound = true;
    places[1].id = "VD000011";
    places[1].place = surface::MarkPlace::canvas;
    places[1].picture = true;
    places[1].curve = 100.0;
    CHECK (surface::dcaLevelWords (-20.0, places, pictures, 12) == percentAt (-20.0, 100.0) + " %");
    CHECK (surface::dcaLevelWords (-20.0, places, both, 12) == "-20.0 dB " + percentAt (-20.0, 100.0) + "%");

    //  A movie playing comes first: its curve, not the canvas's.
    auto withMovie = places;
    withMovie.insert (withMovie.begin(), playing[1]);
    CHECK (surface::dcaLevelWords (-20.0, withMovie, both, 12) == percentAt (-20.0, -100.0) + " %");
}

TEST_CASE ("surface bridge: the knob above a DCA strip turns the curve of the pictures playing under it, a press switches it to their sound's offset (§50)")
{
    KnobDesk desk;
    desk.playMovie();
    desk.settle();

    //  WHAT IT SAYS: the curve, since pictures are assigned to the DCA - in its third row, its ring from the centre.
    const auto shown = sentOn (desk.sink, "PORTBNK1");
    CHECK (contains (shown, surface::d700DisplayRow3 (0, "pic +20")));
    CHECK (contains (shown, surface::d700Ring (0, static_cast<int> (std::lround (0.6 * 127.0)), 1)));

    //  TWO DETENTS: one write over every mark the curve moves, from the surface, as one set.
    desk.submitted.clear();
    desk.turn ({ 0x02 });
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].origin == "surface:SURF0001");
    CHECK (desk.writes() == std::vector<std::string> { "node.setMany /godot/cue/MOV00001/dcaCurve 24" });

    //  Detents inside one tick are folded: two on, one back.
    desk.submitted.clear();
    desk.turn ({ 0x02, 0x41 });
    CHECK (desk.writes() == std::vector<std::string> { "node.setMany /godot/cue/MOV00001/dcaCurve 22" });

    //  A PRESS SWITCHES, and writes nothing; the screen says the offset now.
    desk.submitted.clear();
    desk.press ("PORTBNK1", 0x20);
    CHECK (desk.submitted.empty());

    desk.sink.sent.clear();
    desk.settle();
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "snd -3.0")));

    //  And a turn moves the offset of the movie's mark - a sound plays under it.
    desk.turn ({ 0x02 });
    CHECK (desk.writes() == std::vector<std::string> { "node.setMany /godot/cue/MOV00001/dcaOffset -2" });
}

TEST_CASE ("surface bridge: the knob above a DCA strip with nothing playing under it writes nothing, and says so for a second (§50, ABZ)")
{
    KnobDesk desk;
    desk.settle();

    //  As it was: the strip says it is a DCA's.
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "dca")));

    desk.sink.sent.clear();
    desk.turn ({ 0x02 });
    CHECK (desk.submitted.empty());

    //  It found nothing to turn: "snd --" - nothing is assigned, so it starts on the offset.
    desk.settle (2);
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "snd --")));

    //  And a second later the strip is as it was.
    desk.sink.sent.clear();
    desk.settle (60);
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "dca")));
}

TEST_CASE ("surface bridge: the knob above a DCA strip does nothing while the faders are flipped to lanes or a page owns the rotaries (§50, ABX)")
{
    KnobDesk desk;
    desk.playMovie();

    //  FLIPPED TO A CUE'S LANES (§34): the knob is not the DCA's.
    desk.fake.text ("/godot/surface/lane", "CUE00002");
    desk.publish();
    desk.turn ({ 0x02 });
    CHECK (desk.submitted.empty());

    desk.fake.text ("/godot/surface/lane", "");
    desk.publish();

    //  ON THE EQ PAGE every rotary is the page's: none of them writes a DCA mark.
    desk.aimAt ("CUE00002");
    desk.press ("PORTBNK1", 0x2c);
    desk.submitted.clear();
    desk.turn ({ 0x02 });

    for (const auto& event : desk.submitted)
        CHECK (event.command != "node.setMany");
}

TEST_CASE ("surface bridge: a Mackie desk's knob above a DCA strip says what it turns in its second row, in seven (§50, ABZ)")
{
    KnobDesk desk { "mcu", 8 };
    desk.playMovie();
    desk.settle();

    const auto shown = sentOn (desk.sink, "PORTBNK1");
    CHECK (contains (shown, surface::lcdCell (0x14, 1, 0, "p +20")));

    desk.turn ({ 0x41 });
    CHECK (desk.writes() == std::vector<std::string> { "node.setMany /godot/cue/MOV00001/dcaCurve 18" });
}

TEST_CASE ("surface bridge: the knob above a DCA strip riding two outputs moves both trims with nothing playing, keeping their gap (§109, BBI, BBL)")
{
    KnobDesk desk;
    desk.fake.number ("/godot/bus/BUS00001/firstChannel", 0.0);
    desk.fake.number ("/godot/bus/BUS00001/trim", -3.0);
    desk.fake.text ("/godot/bus/BUS00001/dca", "DCA00001");
    desk.fake.number ("/godot/bus/BUS00002/firstChannel", 2.0);
    desk.fake.number ("/godot/bus/BUS00002/trim", -6.0);
    desk.fake.text ("/godot/bus/BUS00002/dca", "DCA00001");
    desk.fake.number ("/godot/document/revision", 2.0);
    desk.publish();
    desk.settle();

    //  Sound assigned: on the offset, the first output's trim shown, the second disagreeing.
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "snd*-3.0")));

    desk.submitted.clear();
    desk.turn ({ 0x41 });
    CHECK (desk.writes()
           == std::vector<std::string> { "node.setMany /godot/bus/BUS00001/trim -3.5 /godot/bus/BUS00002/trim -6.5" });
}

TEST_CASE ("surface bridge: the knob above a DCA strip moves the playing movie's mark and the canvas the DCA rides in one write (§109, BBJ)")
{
    KnobDesk desk;
    desk.fake.text ("/godot/canvas/order", "VD000011");
    desk.fake.text ("/godot/canvas/VD000011/dca", "DCA00001");
    desk.fake.number ("/godot/canvas/VD000011/dcaCurve", -10.0);
    desk.playMovie();
    desk.settle();

    //  The movie's curve shown first.
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::d700DisplayRow3 (0, "pic*+20")));

    desk.submitted.clear();
    desk.turn ({ 0x02 });
    CHECK (desk.writes()
           == std::vector<std::string> { "node.setMany /godot/cue/MOV00001/dcaCurve 24 /godot/canvas/VD000011/dcaCurve -6" });
}

TEST_CASE ("surface bridge: a pad held while a trigger takes a lower note is let go of (audit 2026-12-26, B132)")
{
    Desk desk;
    const auto pads = desk.makeSurface ("midiPads", "Pads");
    const auto strips = desk.strips[pads];
    auto spec = desk.spec (pads, "midiPads", { "PORTPADS" });
    spec.channel = 10;
    spec.firstNote = 36;
    desk.declare ({ spec }, { { "PORTPADS", plugged ("Pads") } });
    desk.ticks (2);
    desk.forward = false;
    desk.clear();

    desk.arrive ("PORTPADS", { 0x99, 40, 90 });
    desk.tickOnce();
    REQUIRE (desk.submitted.size() == 1u);
    REQUIRE (desk.submitted[0].args[0].getString() == strips[4]);
    desk.clear();

    spec.claims = { { "PORTPADS", 0, 37 } };
    desk.declare ({ spec }, { { "PORTPADS", plugged ("Pads") } });
    desk.ticks (2);

    CHECK (std::any_of (desk.submitted.begin(), desk.submitted.end(), [&strips] (const Event& event)
                        { return event.command == "strip.release" && event.args[0].getString() == strips[4]; }));
}

TEST_CASE ("surface bridge: a pad whose own note stays plays on when a trigger takes another's (audit 2026-12-27, process-7)")
{
    Desk desk;
    const auto pads = desk.makeSurface ("midiPads", "Pads");
    auto spec = desk.spec (pads, "midiPads", { "PORTPADS" });
    spec.channel = 10;
    spec.firstNote = 36;
    desk.declare ({ spec }, { { "PORTPADS", plugged ("Pads") } });
    desk.ticks (2);
    desk.forward = false;
    desk.clear();

    desk.arrive ("PORTPADS", { 0x99, 36, 90 });
    desk.tickOnce();
    REQUIRE (desk.submitted.size() == 1u);
    desk.clear();

    spec.claims = { { "PORTPADS", 0, 42 } };
    desk.declare ({ spec }, { { "PORTPADS", plugged ("Pads") } });
    desk.ticks (2);
    CHECK (desk.submitted.empty());

    //  And its release is heard.
    desk.arrive ("PORTPADS", { 0x89, 36, 0 });
    desk.tickOnce();
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "strip.release");
}

TEST_CASE ("surface bridge: a pad held on a surface of two ports is let go of when either goes (audit 2026-12-27, beside process-5)")
{
    Desk desk;
    const auto pads = desk.makeSurface ("midiPads", "Pads");
    auto spec = desk.spec (pads, "midiPads", { "PORTPAD1", "PORTPAD2" });
    spec.channel = 10;
    spec.firstNote = 36;
    const std::map<std::string, surface::PortState> both { { "PORTPAD1", plugged ("One") }, { "PORTPAD2", plugged ("Two") } };
    desk.declare ({ spec }, both);
    desk.ticks (2);
    desk.forward = false;
    desk.arrive ("PORTPAD1", { 0x99, 41, 90 });
    desk.tickOnce();
    desk.clear();

    auto away = both;
    away["PORTPAD1"].bound = false;
    desk.bridge.portsRebound ({ "PORTPAD1" });
    desk.declare ({ spec }, away);
    desk.ticks (2);
    REQUIRE (desk.submitted.size() == 1u);
    CHECK (desk.submitted[0].command == "strip.release");
    CHECK (desk.submitted[0].args[0].getString() == desk.strips[pads][5]);
}

TEST_CASE ("surface bridge: an extension with a serial of its own that has just started is painted, and the master is left alone (audit 2026-12-27, process-6)")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    std::vector<std::string> more;
    REQUIRE (desk.document.extendSurface (mcu, {}, {}, more).ok);
    desk.strips[mcu].insert (desk.strips[mcu].end(), more.begin(), more.end());
    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1", "PORTXT01" }) },
                  { { "PORTMCU1", plugged ("Desk") }, { "PORTXT01", plugged ("XT") } });
    desk.tickOnce();

    const midi::Bytes master { 0xf0, 0x00, 0x00, 0x66, 0x14, 0x01, 'M', 'A', 'S', 'T', 'E', 'R', '1', 0x01, 0x02, 0x03, 0x04, 0xf7 };
    const midi::Bytes extension { 0xf0, 0x00, 0x00, 0x66, 0x15, 0x01, 'X', 'T', '0', '0', '0', '0', '1', 0x01, 0x02, 0x03, 0x04, 0xf7 };
    desk.arrive ("PORTMCU1", master);
    desk.arrive ("PORTXT01", extension);
    desk.ticks (600);
    desk.clear();

    desk.arrive ("PORTXT01", extension);
    desk.ticks (2);
    CHECK (contains (sentOn (desk.sink, "PORTXT01"), surface::deviceQuery (0x15)));
    CHECK (sentOn (desk.sink, "PORTXT01").size() > 8u);
    CHECK (sentOn (desk.sink, "PORTMCU1").empty());

    //  Its answer to that is not another start.
    desk.clear();
    desk.arrive ("PORTXT01", extension);
    desk.ticks (2);
    CHECK (sentOn (desk.sink, "PORTXT01").empty());
    CHECK (desk.table.statusOf (mcu).serial.find ("MASTER1") != std::string::npos);
}

TEST_CASE ("surface bridge: an extension's cable leaves the master on its bank, with what its hand holds (audit 2026-12-27, process-5)")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    std::vector<std::string> more;

    //  Two lines, sixteen faders, and strips for two banks of them.
    for (int line = 0; line < 3; ++line)
    {
        REQUIRE (desk.document.extendSurface (mcu, {}, {}, more).ok);
        desk.strips[mcu].insert (desk.strips[mcu].end(), more.begin(), more.end());
    }

    const auto& strips = desk.strips[mcu];
    REQUIRE (strips.size() >= 32u);
    const auto music = desk.makeDca ("Music"), effects = desk.makeDca ("Effects");
    desk.pin (strips[16], music);
    desk.pin (strips[24], effects);

    const auto spec = desk.spec (mcu, "mcu", { "PORTMCU1", "PORTXT01" });
    const std::map<std::string, surface::PortState> both { { "PORTMCU1", plugged ("Desk") }, { "PORTXT01", plugged ("XT") } };
    auto away = both;
    away["PORTXT01"].bound = false;

    desk.declare ({ spec }, both);
    desk.ticks (3);

    //  The second bank, by BANK right, and a hand on each line's first fader.
    desk.arrive ("PORTMCU1", { 0x90, 0x2f, 0x7f });
    desk.arrive ("PORTMCU1", { 0x90, 0x2f, 0x00 });
    desk.ticks (3);
    desk.arrive ("PORTMCU1", { 0x90, 0x68, 0x7f });
    desk.arrive ("PORTXT01", { 0x90, 0x68, 0x7f });
    desk.ticks (3);
    desk.clear();

    //  As serve says it: the port first, then what the surfaces are on.
    desk.bridge.portsRebound ({ "PORTXT01" });
    desk.declare ({ spec }, away);
    desk.ticks (3);

    const auto released = [&desk] (const std::string& address)
    {
        return std::any_of (desk.submitted.begin(), desk.submitted.end(), [&address] (const Event& event)
                            { return event.command == "node.release" && event.args[0].getString() == address; });
    };
    const auto all = [&desk]
    {
        return std::any_of (desk.submitted.begin(), desk.submitted.end(),
                            [] (const Event& event) { return event.command == "node.releaseAll"; });
    };

    CHECK (released ("/godot/dca/" + effects + "/trim"));
    CHECK_FALSE (released ("/godot/dca/" + music + "/trim"));
    CHECK_FALSE (all());
    CHECK_FALSE (contains (sentOn (desk.sink, "PORTMCU1"), surface::deviceQuery (0x14)));

    //  The finger still on the master's fader moves the DCA it was on.
    desk.clear();
    desk.arrive ("PORTMCU1", { 0xe0, 0x00, 0x30 });
    desk.ticks (2);
    REQUIRE_FALSE (desk.submitted.empty());
    CHECK (desk.submitted.front().command == "node.set");
    CHECK (desk.submitted.front().args[0].getString() == "/godot/dca/" + music + "/trim");

    //  Back: painted, on the second bank, and the master not painted again.
    desk.clear();
    desk.bridge.portsRebound ({ "PORTXT01" });
    desk.declare ({ spec }, both);
    desk.ticks (3);
    CHECK (contains (sentOn (desk.sink, "PORTXT01"), surface::deviceQuery (0x15)));
    CHECK (contains (sentOn (desk.sink, "PORTXT01"), surface::lcdCell (0x15, 0, 0, "Effects")));
    CHECK_FALSE (contains (sentOn (desk.sink, "PORTMCU1"), surface::deviceQuery (0x14)));
    CHECK_FALSE (all());

    //  Put on another device in the settings, with both there: that line anew, and the hand still the master's.
    desk.arrive ("PORTXT01", { 0x90, 0x68, 0x7f });
    desk.ticks (3);
    desk.clear();
    desk.bridge.portsRebound ({ "PORTXT01" });
    desk.declare ({ spec }, both);
    desk.ticks (3);
    CHECK (released ("/godot/dca/" + effects + "/trim"));
    CHECK_FALSE (released ("/godot/dca/" + music + "/trim"));
    CHECK_FALSE (all());
    CHECK (contains (sentOn (desk.sink, "PORTXT01"), surface::deviceQuery (0x15)));
    CHECK_FALSE (contains (sentOn (desk.sink, "PORTMCU1"), surface::deviceQuery (0x14)));

    //  The master's own, the other way round: it is let go of and asked who it is, and the extension is not.
    desk.arrive ("PORTXT01", { 0x90, 0x68, 0x7f });
    desk.ticks (3);
    desk.clear();
    desk.bridge.portsRebound ({ "PORTMCU1" });
    desk.declare ({ spec }, both);
    desk.ticks (3);
    CHECK (released ("/godot/dca/" + music + "/trim"));
    CHECK_FALSE (released ("/godot/dca/" + effects + "/trim"));
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::deviceQuery (0x14)));
    CHECK_FALSE (contains (sentOn (desk.sink, "PORTXT01"), surface::deviceQuery (0x15)));

    //  And both at once, as one: everything.
    desk.clear();
    desk.bridge.portsRebound ({ "PORTMCU1", "PORTXT01" });
    desk.declare ({ spec }, both);
    desk.ticks (3);
    CHECK (all());
}

TEST_CASE ("surface bridge: a D700's two ports are one unit, whichever is said anew (proofread 2026-12-28, C3)")
{
    Desk desk;
    const auto d700 = desk.makeSurface ("d700", "D700");
    const auto band = desk.makeDca ("Band");
    desk.pin (desk.strips[d700][0], band);
    const auto spec = desk.spec (d700, "d700", { "PORTBNK1", "PORTBNK2" });
    const std::map<std::string, surface::PortState> both { { "PORTBNK1", plugged ("One") }, { "PORTBNK2", plugged ("Two") } };
    desk.declare ({ spec }, both);
    desk.ticks (3);
    desk.arrive ("PORTBNK1", { 0x90, 0x68, 0x7f });
    desk.ticks (2);
    desk.clear();

    desk.bridge.portsRebound ({ "PORTBNK2" });
    desk.declare ({ spec }, both);
    desk.ticks (2);
    CHECK (std::any_of (desk.submitted.begin(), desk.submitted.end(), [] (const Event& event) { return event.command == "node.releaseAll"; }));
    CHECK (contains (sentOn (desk.sink, "PORTBNK1"), surface::deviceQuery (0x14)));
}

TEST_CASE ("surface bridge: a unit that introduces itself unasked has just started, and is painted whole (audit 2026-12-26, B134)")
{
    Desk desk;
    const auto mcu = desk.makeSurface ("mcu", "Desk");
    desk.declare ({ desk.spec (mcu, "mcu", { "PORTMCU1" }) }, { { "PORTMCU1", plugged ("Desk port") } });
    desk.tickOnce();

    const midi::Bytes hello { 0xf0, 0x00, 0x00, 0x66, 0x14, 0x01, 'D', '7', '0', '0', 'R', 'T', 'B', 0x01, 0x02, 0x03, 0x04, 0xf7 };
    desk.arrive ("PORTMCU1", hello);
    desk.ticks (600);
    desk.clear();

    desk.arrive ("PORTMCU1", hello);
    desk.ticks (2);
    CHECK (contains (sentOn (desk.sink, "PORTMCU1"), surface::deviceQuery (0x14)));

    //  Its answer to that question is not another start.
    desk.clear();
    desk.arrive ("PORTMCU1", hello);
    desk.ticks (2);
    CHECK_FALSE (contains (sentOn (desk.sink, "PORTMCU1"), surface::deviceQuery (0x14)));
}

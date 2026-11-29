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

/*  DCAS AND THE ROWS A HAND RIDES (PRD §3.28, Phase 6).

    A run's level is one sum: its own, what a hand on its strip adds, every DCA
    marked on its cue and on the DCAs those sit inside, and the same terms for
    every group above it. These cases take the sum apart term by term, then ask
    the two things that make riding a fader different from editing a show: the
    write goes through `node.set` in front of a document that cannot hold it,
    and it leaves nothing on the undo stack.

    NO PLAYER, deliberately. A media run with no audio side is created, stays
    armed and is never ended by a sound - so its level is computed every tick
    and nothing else moves it, which is exactly what a case about arithmetic
    wants to hold still.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/client/model/Text.h>
#include <wfg/engine/Engine.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/DcaTable.h>
#include <wfg/engine/cue/LiveRows.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/ParameterTree.h>
#include <wfg/engine/tree/Touches.h>

#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace wfg;

namespace
{
    /*  AN AUDIO SIDE THAT ARMS AND NEVER GETS READY. The arm is what gives a
        media run the cue's level as its own, so it has to happen; the launch
        is not, so nothing is ever ready and every run stays armed - held still
        for the arithmetic, which is all these cases ask of it. */
    struct HeldPlayer final : cue::Player
    {
        int trackCount() const override                                  { return 8; }
        void requestArm (const cue::ArmRequest&) override                {}
        int slotCount() const override                                   { return 1; }
        bool launchAtSample (int, int, std::int64_t) override            { return true; }
        bool stop (int) override                                         { return true; }
        bool stopAtSample (int, int, std::int64_t) override              { return true; }
        void setLevelDb (int track, double levelDb) override             { levels[track] = levelDb; }
        void setOutputGainDb (int first, int width, double gainDb) override
        {
            for (int channel = first; channel < first + width; ++channel)
                outputs[channel] = gainDb;
        }
        void setRouting (int, const std::vector<cue::Coefficient>&) override {}
        bool isPlaying (int) const override                              { return false; }
        bool isArmReady (int) const override                             { return false; }
        std::int64_t samplesElapsed() const override                     { return 0; }
        int blockSize() const override                                   { return 128; }
        int sampleRate() const override                                  { return 48000; }
        int channelsPerTrack() const override                            { return 2; }

        /** What reached each voice last, which is the sum as the audio hears it. */
        std::map<int, double> levels;

        /** And each logical output channel's gain, as the tick last handed it over. */
        std::map<int, double> outputs;
    };

    struct Rig
    {
        Rig()
        {
            engine.log().openInMemory ({});

            doc::registerDocumentCommands (engine.commands(), document, {},
                                           cue::liveWriteFor (runs, dcas, document));
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerRunCommands (engine.commands(), runs);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus, runIds);

            /*  serve's transaction hook, rides skipped, so a case can ask what
                a ride leaves on the stack. */
            engine.setBeforeApply ([this] (const Command& appliedCommand, const Event& submitted,
                                           const std::vector<osc::Value>& coerced,
                                           std::int64_t tickIndex)
                                   {
                                       if (cue::isLiveWrite (appliedCommand.name, coerced))
                                           return;

                                       document.beginTransaction (appliedCommand.name, tickIndex,
                                                                  submitted.origin, coerced);
                                   });

            runner.setDcas (&dcas);
            runner.setPlayer (&audio);
            runner.setSamplesPerTick (960);
            parameters.setDcas (&dcas);

            listId = document.createList ("Sound").id;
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

        /** A command whose applied record must be accepted, checked. */
        void apply (const std::string& name, std::vector<osc::Value> args)
        {
            const auto result = submitAndTick (name, std::move (args));
            REQUIRE_MESSAGE (result.applied >= 1, name << " was refused: " << engine.lastError());
        }

        void set (const std::string& address, const std::string& text)
        {
            REQUIRE (document.setAttribute (address, text).ok);
        }

        std::string media (const std::string& parent, int index, const std::string& name, double level)
        {
            const auto id = document.createCue (parent, index, "media", name).id;
            set ("/godot/cue/" + id + "/file", name + ".wav");
            set ("/godot/cue/" + id + "/level", std::to_string (static_cast<int> (level)));
            return id;
        }

        std::string dca (const std::string& name)
        {
            return document.createDca (name).id;
        }

        const cue::Run* runOf (const std::string& cueId) const
        {
            const cue::Run* newest = nullptr;

            for (const auto& run : runs.all())
                if (run.cue == cueId)
                    newest = runs.find (run.id);

            return newest;
        }

        double levelOf (const std::string& cueId) const
        {
            const auto* run = runOf (cueId);
            REQUIRE_MESSAGE (run != nullptr, "no run of " << cueId);
            return run->level;
        }

        std::string published (const std::string& address)
        {
            parameters.markStale();
            snapshot = parameters.publish (tick, state);
            return client::model::text (*snapshot, address);
        }

        HeldPlayer audio;
        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::DcaTable dcas;
        doc::IdRegistry runIds { doc::IdRegistry::withSeed (11) };
        cue::Focus focus;
        cue::Runner runner { document, runs, runIds, focus };
        tree::MountTable mounts;
        tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
        tree::EngineState state;
        std::shared_ptr<const tree::TreeSnapshot> snapshot;
        std::string listId;
        std::int64_t tick = 1;
    };

    bool near (double a, double b) { return std::abs (a - b) < 1.0e-9; }
}

//==============================================================================
TEST_CASE ("dca: a run plays at its own level plus every DCA above its cue")
{
    Rig rig;

    const auto everything = rig.dca ("Everything");
    const auto band = rig.dca ("Band");
    rig.set ("/godot/dca/" + band + "/dca", everything);           // Band inside Everything

    const auto guitar = rig.media (rig.listId, 0, "guitar", -3);
    rig.set ("/godot/cue/" + guitar + "/dca", band);

    rig.apply ("cue.fire", { osc::Value::string (guitar) });
    REQUIRE (rig.runOf (guitar) != nullptr);
    REQUIRE_FALSE (rig.runOf (guitar)->isFinished());

    rig.tickOnce();
    CHECK (near (rig.levelOf (guitar), -3.0));        // nothing trimming yet

    /*  THREE TERMS IN ONE SUM: the cue's -3, Band's -6, Everything's -2. The
        order they were set in is irrelevant, which is the property that
        matters - cues arrive in whatever order the operator pressed GO. */
    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + band + "/trim"),
                             osc::Value::float64 (-6.0) });
    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + everything + "/trim"),
                             osc::Value::float64 (-2.0) });
    rig.tickOnce();

    CHECK (near (rig.levelOf (guitar), -11.0));

    /*  And the DCA back to nought takes its term away, with nothing in the
        run having remembered it: a trim, not a write. */
    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + band + "/trim"),
                             osc::Value::string ("0") });
    rig.tickOnce();
    CHECK (near (rig.levelOf (guitar), -5.0));
}

TEST_CASE ("dca: a group marked with a DCA trims every member through the group")
{
    Rig rig;

    const auto ambiences = rig.dca ("Ambiences");
    const auto scene = rig.document.createCue (rig.listId, 0, "group", "The scene").id;
    rig.set ("/godot/cue/" + scene + "/mode", "timeline");
    rig.set ("/godot/cue/" + scene + "/dca", ambiences);

    const auto rain = rig.media (scene, 0, "rain", 0);
    const auto wind = rig.media (scene, 1, "wind", -4);

    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + ambiences + "/trim"),
                             osc::Value::float64 (-10.0) });
    rig.apply ("cue.fire", { osc::Value::string (scene) });

    REQUIRE (rig.tickUntil ([&rig, &rain, &wind]
                            {
                                return rig.runOf (rain) != nullptr && rig.runOf (wind) != nullptr;
                            }));
    rig.tickOnce();

    CHECK (near (rig.levelOf (rain), -10.0));
    CHECK (near (rig.levelOf (wind), -14.0));
}

TEST_CASE ("dca: a mark's sound offset adds beside its trims, once for the mark, and never lifts a DCA at the bottom (§50, ABV)")
{
    Rig rig;

    const auto everything = rig.dca ("Everything");
    const auto band = rig.dca ("Band");
    rig.set ("/godot/dca/" + band + "/dca", everything);

    const auto guitar = rig.media (rig.listId, 0, "guitar", -3);
    rig.set ("/godot/cue/" + guitar + "/dca", band);
    rig.set ("/godot/cue/" + guitar + "/dcaOffset", "-4");

    //  An offset on a cue with no DCA is nothing: it is the mark's.
    const auto loose = rig.media (rig.listId, 1, "loose", -3);
    rig.set ("/godot/cue/" + loose + "/dcaOffset", "-4");

    rig.apply ("cue.fire", { osc::Value::string (guitar) });
    rig.apply ("cue.fire", { osc::Value::string (loose) });
    rig.tickOnce();

    CHECK (near (rig.levelOf (guitar), -7.0));
    CHECK (near (rig.levelOf (loose), -3.0));

    //  ONCE FOR THE MARK, not once for each DCA it reaches: -3, -6, -2 and -4.
    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + band + "/trim"), osc::Value::float64 (-6.0) });
    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + everything + "/trim"), osc::Value::float64 (-2.0) });
    rig.tickOnce();
    CHECK (near (rig.levelOf (guitar), -15.0));

    //  A DCA AT THE BOTTOM IS OFF, whatever the mark says: a raised offset does not lift it.
    rig.set ("/godot/cue/" + guitar + "/dcaOffset", "12");
    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + band + "/trim"), osc::Value::float64 (-120.0) });
    rig.tickOnce();
    CHECK (near (rig.levelOf (guitar), -125.0));

    //  AN EDIT WHILE IT PLAYS is heard the next tick: Band at nought, Everything at -2, +12.
    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + band + "/trim"), osc::Value::string ("0") });
    rig.tickOnce();
    CHECK (near (rig.levelOf (guitar), 7.0));
}

TEST_CASE ("dca: a group's sound offset reaches its members through the group, and a member's own adds (§50, ABV)")
{
    Rig rig;

    const auto ambiences = rig.dca ("Ambiences");
    const auto scene = rig.document.createCue (rig.listId, 0, "group", "The scene").id;
    rig.set ("/godot/cue/" + scene + "/mode", "timeline");
    rig.set ("/godot/cue/" + scene + "/dca", ambiences);
    rig.set ("/godot/cue/" + scene + "/dcaOffset", "-6");

    const auto rain = rig.media (scene, 0, "rain", 0);
    const auto wind = rig.media (scene, 1, "wind", -4);
    rig.set ("/godot/cue/" + wind + "/dca", ambiences);
    rig.set ("/godot/cue/" + wind + "/dcaOffset", "3");

    rig.apply ("cue.fire", { osc::Value::string (scene) });

    REQUIRE (rig.tickUntil ([&rig, &rain, &wind]
                            {
                                return rig.runOf (rain) != nullptr && rig.runOf (wind) != nullptr;
                            }));
    rig.tickOnce();

    //  Rain: the group's -6. Wind: its -4, its own mark's +3, the group's -6.
    CHECK (near (rig.levelOf (rain), -6.0));
    CHECK (near (rig.levelOf (wind), -7.0));
}

TEST_CASE ("dca: one DCA trims two cues in two different groups")
{
    /*  The devplan's own clause for Phase 6: a DCA assigned to two cues in
        different groups trims both. */
    Rig rig;

    const auto band = rig.dca ("Band");

    const auto first = rig.document.createCue (rig.listId, 0, "group", "Act one").id;
    const auto second = rig.document.createCue (rig.listId, 1, "group", "Act two").id;
    rig.set ("/godot/cue/" + first + "/mode", "timeline");
    rig.set ("/godot/cue/" + second + "/mode", "timeline");

    const auto one = rig.media (first, 0, "one", -1);
    const auto two = rig.media (second, 0, "two", -2);
    rig.set ("/godot/cue/" + one + "/dca", band);
    rig.set ("/godot/cue/" + two + "/dca", band);

    rig.apply ("cue.fire", { osc::Value::string (first) });
    rig.apply ("cue.fire", { osc::Value::string (second) });
    REQUIRE (rig.tickUntil ([&rig, &one, &two]
                            {
                                return rig.runOf (one) != nullptr && rig.runOf (two) != nullptr;
                            }));

    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + band + "/trim"),
                             osc::Value::float64 (-20.0) });
    rig.tickOnce();

    CHECK (near (rig.levelOf (one), -21.0));
    CHECK (near (rig.levelOf (two), -22.0));
}

TEST_CASE ("dca: a hand's trim on a run is its own term, and a fade leaves it alone")
{
    Rig rig;

    const auto bed = rig.media (rig.listId, 0, "bed", -6);
    rig.apply ("cue.fire", { osc::Value::string (bed) });
    const auto runId = rig.runOf (bed)->id;

    rig.apply ("node.set", { osc::Value::string ("/godot/run/" + runId + "/trim"),
                             osc::Value::float64 (-12.0) });
    rig.tickOnce();

    CHECK (near (rig.runOf (bed)->trim, -12.0));
    CHECK (near (rig.levelOf (bed), -18.0));

    /*  A FADE MOVES `ownLevel` AND THE HAND MOVES `trim`: a fade to -20 over
        nothing lands the cue at -20 plus the hand's -12, and the hand's term is
        exactly what the hand left. */
    const auto fade = rig.document.createCue (rig.listId, 1, "fade", "Down").id;
    rig.set ("/godot/cue/" + fade + "/target", bed);
    rig.set ("/godot/cue/" + fade + "/level", "-20");

    rig.apply ("cue.fire", { osc::Value::string (fade) });
    rig.tickOnce();
    rig.tickOnce();

    CHECK (near (rig.runOf (bed)->trim, -12.0));
    CHECK (near (rig.levelOf (bed), -32.0));
}

TEST_CASE ("dca: the live door refuses what it cannot take, and ignores what has gone")
{
    Rig rig;

    const auto band = rig.dca ("Band");
    const auto address = "/godot/dca/" + band + "/trim";

    /*  OUT OF THE ROW'S RANGE: the answer the document gives for the same
        mistake on a level. */
    CHECK (rig.submitAndTick ("node.set", { osc::Value::string (address),
                                            osc::Value::float64 (50.0) }).rejected == 1);
    CHECK (rig.engine.lastError().find ("type-mismatch") != std::string::npos);
    CHECK (rig.submitAndTick ("node.set", { osc::Value::string (address),
                                            osc::Value::string ("loud") }).rejected == 1);

    /*  A DCA THE SHOW DOES NOT DECLARE: aimed at nothing on every write. */
    CHECK (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/dca/ZZZZZZZ9/trim"),
                                            osc::Value::float64 (-1.0) }).rejected == 1);
    CHECK (rig.engine.lastError().find ("unknown-id") != std::string::npos);

    /*  A RUN THAT HAS GONE IS APPLIED AND IGNORED: a hand a tick behind a clip
        that just ended is not making a mistake. */
    CHECK (rig.submitAndTick ("node.set", { osc::Value::string ("/godot/run/ZZZZZZZ9/trim"),
                                            osc::Value::float64 (-1.0) }).applied == 1);

    /*  AND THE DOOR IS NO WIDER THAN ITS TWO ROWS: another runtime row of a
        list is still the document's to refuse. */
    CHECK (rig.submitAndTick ("node.set",
                              { osc::Value::string ("/godot/list/" + rig.listId + "/aim"),
                                osc::Value::string ("x") }).rejected == 1);
}

TEST_CASE ("dca: a ride leaves nothing on the undo stack")
{
    Rig rig;

    const auto band = rig.dca ("Band");
    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + band + "/name"),
                             osc::Value::string ("The band") });

    const auto& history = rig.document.history (doc::UndoDomain::document);
    const auto before = history.getUndoDescription();
    REQUIRE (history.canUndo());

    /*  A HUNDRED WRITES OF A FADER, from one origin inside the coalescing
        window: none of them is a decision about the show. */
    for (int i = 0; i < 100; ++i)
        rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + band + "/trim"),
                                 osc::Value::float64 (-static_cast<double> (i) / 10.0) });

    CHECK (history.getUndoDescription() == before);

    /*  Undo takes back the RENAME - the last thing anybody decided - and moves
        no fader. */
    const auto trimBefore = rig.dcas.trimOf (band);
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.published ("/godot/dca/" + band + "/name") == "Band");
    CHECK (near (rig.dcas.trimOf (band), trimBefore));
}

TEST_CASE ("dca: a fade that names a DCA moves its trim, and a second takes over from the first")
{
    Rig rig;

    const auto band = rig.dca ("Band");

    const auto down = rig.document.createCue (rig.listId, 0, "fade", "Band down").id;
    rig.set ("/godot/cue/" + down + "/dca", band);
    rig.set ("/godot/cue/" + down + "/level", "-20");
    rig.set ("/godot/cue/" + down + "/duration", "1");

    rig.apply ("cue.fire", { osc::Value::string (down) });

    for (int i = 0; i < 25; ++i)
        rig.tickOnce();

    const auto halfway = rig.dcas.trimOf (band);
    CHECK (halfway < -5.0);
    CHECK (halfway > -15.0);

    /*  A SECOND FADE ON THE SAME DCA begins where the first had got to, and
        ends the first's run - the takeover a cue fade already does. */
    const auto up = rig.document.createCue (rig.listId, 1, "fade", "Band up").id;
    rig.set ("/godot/cue/" + up + "/dca", band);
    rig.set ("/godot/cue/" + up + "/level", "0");
    rig.set ("/godot/cue/" + up + "/duration", "0.5");

    rig.apply ("cue.fire", { osc::Value::string (up) });
    rig.tickOnce();

    /*  NO JUMP: one tick into the second fade the trim is within a step of
        where the first had taken it, and moving up. */
    const auto afterTakeover = rig.dcas.trimOf (band);
    CHECK (std::abs (afterTakeover - halfway) < 1.0);
    CHECK (afterTakeover < -2.0);

    REQUIRE (rig.tickUntil ([&rig, &down] { return rig.runOf (down)->isFinished(); }));
    REQUIRE (rig.tickUntil ([&rig, &up] { return rig.runOf (up)->isFinished(); }));

    CHECK (near (rig.dcas.trimOf (band), 0.0));
    CHECK (rig.runOf (up)->state == cue::runState::done);
}

TEST_CASE ("dca: a fade that names a DCA the show does not declare fails, and says so")
{
    Rig rig;

    const auto fade = rig.document.createCue (rig.listId, 0, "fade", "Nobody").id;

    // Written around the door: a dangling mark is a load warning, not a refusal.
    auto node = rig.document.findById (fade);
    node.setProperty ("dca", "ZZZZZZZ9", nullptr);

    rig.apply ("cue.fire", { osc::Value::string (fade) });
    REQUIRE (rig.tickUntil ([&rig, &fade] { return rig.runOf (fade)->isFinished(); }));

    CHECK (rig.runOf (fade)->state == cue::runState::failed);
    CHECK (rig.runOf (fade)->error == cue::runError::badTarget);
}

TEST_CASE ("dca: the trims are published beside what the show declares")
{
    Rig rig;

    const auto band = rig.dca ("Band");
    const auto bed = rig.media (rig.listId, 0, "bed", 0);

    CHECK (rig.published ("/godot/dca/" + band + "/trim") == "0");
    CHECK (rig.published ("/godot/dca/" + band + "/name") == "Band");

    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + band + "/trim"),
                             osc::Value::float64 (-4.5) });
    CHECK (rig.published ("/godot/dca/" + band + "/trim") == "-4.5");

    rig.apply ("cue.fire", { osc::Value::string (bed) });
    const auto runId = rig.runOf (bed)->id;
    rig.apply ("node.set", { osc::Value::string ("/godot/run/" + runId + "/trim"),
                             osc::Value::float64 (-7.0) });

    CHECK (rig.published ("/godot/run/" + runId + "/trim") == "-7");
}

//==============================================================================
TEST_CASE ("go.doh: a DCA the GO faded is trimmed back, and nothing logs a rejected run.ended")
{
    /*  Doh! D3 (2026-10-03, PRD §3.32, namespace draft §24.13; the design's test
        16): the trim comes back over the panic fade on a job that is nobody's
        run - and a DCA job reports its run's end only when it has one, so no
        `run.ended` of nobody is refused into the log. Run on the engine
        sources of 5fd0e76 with this case, it failed: the trim stayed at -20. */
    Rig rig;
    rig.set ("/godot/list/goDebounce", "0");

    const auto band = rig.dca ("Band");
    const auto down = rig.document.createCue (rig.listId, 0, "fade", "Band down").id;
    rig.set ("/godot/cue/" + down + "/dca", band);
    rig.set ("/godot/cue/" + down + "/level", "-20");
    rig.set ("/godot/cue/" + down + "/duration", "1");
    rig.document.createCue (rig.listId, 1, "memo", "After");

    rig.set (cue::standbyAddressOf (rig.listId), down);
    rig.tickOnce();
    rig.apply ("go", {});

    for (int n = 0; n < 25; ++n)
        rig.tickOnce();

    REQUIRE (rig.dcas.trimOf (band) < -5.0);
    const auto errors = rig.engine.errorCount();

    rig.apply ("go.doh", {});

    for (int n = 0; n < 60; ++n)
        rig.tickOnce();

    CHECK (near (rig.dcas.trimOf (band), 0.0));
    CHECK (rig.engine.errorCount() == errors);
    CHECK (rig.runOf (down)->takenBack);
}

//==============================================================================
TEST_CASE ("matrix: each of its outputs plays at its own trim, and the outputs before it at theirs")
{
    /*  NAMESPACE DRAFT 156, BMH: the matrix is so many separate lines, each
        set against what it feeds - a gain an output from `bus/trims`, nought
        where the list is short, beside the one trim of a direct out. */
    Rig rig;

    const auto front = rig.document.createBus ("direct", 2).id;
    const auto matrix = rig.document.createBus ("matrix", 4).id;
    REQUIRE (! front.empty());
    REQUIRE (! matrix.empty());

    rig.set ("/godot/bus/" + front + "/trim", "-3");
    rig.set ("/godot/bus/" + matrix + "/trims", "-6 0 2.5");
    rig.tickOnce();

    CHECK (near (rig.audio.outputs.at (0), -3.0));
    CHECK (near (rig.audio.outputs.at (1), -3.0));
    CHECK (near (rig.audio.outputs.at (2), -6.0));
    CHECK (near (rig.audio.outputs.at (3), 0.0));
    CHECK (near (rig.audio.outputs.at (4), 2.5));
    CHECK (near (rig.audio.outputs.at (5), 0.0));

    //  One of them moved: that one alone.
    rig.set ("/godot/bus/" + matrix + "/trims", "-6 -1 2.5");
    rig.tickOnce();

    CHECK (near (rig.audio.outputs.at (2), -6.0));
    CHECK (near (rig.audio.outputs.at (3), -1.0));
    CHECK (near (rig.audio.outputs.at (1), -3.0));
}

TEST_CASE ("dca: an output plays at its own trim plus every DCA above it, and a DCA on a cue and its output counts twice")
{
    /*  Namespace draft §38: a trim and a DCA on an output. The output's gain
        is its trim plus its DCA's and every DCA that one sits inside; a cue
        marked with the same DCA is trimmed by it as well, at its own level
        (WQ, the author's pick: it counts at each place); a double Esc leaves
        both where they are, the trim being a decision and the DCA a fader. */
    Rig rig;

    const auto front = rig.document.createBus ("direct", 2).id;
    const auto side = rig.document.createBus ("direct", 2).id;
    REQUIRE (! front.empty());
    REQUIRE (! side.empty());

    const auto everything = rig.dca ("Everything");
    const auto music = rig.dca ("Music");
    rig.set ("/godot/dca/" + music + "/dca", everything);

    rig.set ("/godot/bus/" + front + "/trim", "-3");
    rig.set ("/godot/bus/" + front + "/dca", music);

    const auto song = rig.media (rig.listId, 0, "song", 0);
    rig.set ("/godot/cue/" + song + "/dca", music);

    rig.apply ("cue.fire", { osc::Value::string (song) });
    rig.tickOnce();

    CHECK (near (rig.audio.outputs.at (0), -3.0));
    CHECK (near (rig.audio.outputs.at (1), -3.0));
    CHECK (near (rig.audio.outputs.at (2), 0.0));     // the side pair trims nothing
    CHECK (near (rig.levelOf (song), 0.0));

    /*  MUSIC DOWN SIX: the cue by six, and the output by six more on top of
        its own three - twelve at the speaker for the cue, were it routed
        there. (This rig's player routes nothing; the two sums are what the
        audio side is handed, and that is what is asked.) */
    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + music + "/trim"), osc::Value::float64 (-6.0) });
    rig.tickOnce();

    CHECK (near (rig.levelOf (song), -6.0));
    CHECK (near (rig.audio.outputs.at (0), -9.0));
    CHECK (near (rig.audio.outputs.at (2), 0.0));

    /*  AND THE DCA IT SITS INSIDE, on both. */
    rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + everything + "/trim"), osc::Value::float64 (-1.0) });
    rig.tickOnce();

    CHECK (near (rig.levelOf (song), -7.0));
    CHECK (near (rig.audio.outputs.at (1), -10.0));

    /*  THE TRIM IS A DECISION and is saved; the DCA's is where a hand left it
        and is not. */
    CHECK (rig.document.getAttribute ("/godot/bus/" + front + "/trim") == std::string ("-3"));

    /*  A DOUBLE ESC kills what plays and leaves the output as it was. */
    rig.apply ("run.killAll", {});
    rig.tickOnce();
    CHECK (near (rig.audio.outputs.at (0), -10.0));

    /*  The mark taken off: the trim alone. */
    rig.set ("/godot/bus/" + front + "/dca", "");
    rig.tickOnce();
    CHECK (near (rig.audio.outputs.at (0), -3.0));
}

//==============================================================================
/*  A DCA BACK TO NOUGHT WHEN ITS CUES ARE DONE (the author, 2026-10-25;
    namespace draft §116): "once they have all completed, the DCA should return
    to 0dB so it's reset for the next use. The DCA reset should not happen if
    there's a finger on the fader (touch) or at the time of the next Go." */
namespace
{
    void killRunOf (Rig& rig, const std::string& cueId)
    {
        const auto* run = rig.runOf (cueId);
        REQUIRE (run != nullptr);
        const auto runId = run->id;
        rig.apply ("run.kill", { osc::Value::string (runId) });
        REQUIRE (rig.tickUntil ([&rig, &cueId] { return rig.runOf (cueId)->isFinished(); }));
    }

    void ride (Rig& rig, const std::string& dcaId, double decibels)
    {
        rig.apply ("node.set", { osc::Value::string ("/godot/dca/" + dcaId + "/trim"), osc::Value::float64 (decibels) });
    }
}

TEST_CASE ("dca: when the last cue under a DCA is done it goes back to nought, not before, and not at the next GO")
{
    Rig rig;
    const auto band = rig.dca ("Band");
    const auto guitar = rig.media (rig.listId, 0, "guitar", 0);
    const auto bass = rig.media (rig.listId, 1, "bass", 0);
    rig.set ("/godot/cue/" + guitar + "/dca", band);
    rig.set ("/godot/cue/" + bass + "/dca", band);

    rig.apply ("cue.fire", { osc::Value::string (guitar) });
    rig.apply ("cue.fire", { osc::Value::string (bass) });
    ride (rig, band, -6.0);
    rig.tickOnce();
    REQUIRE (near (rig.dcas.trimOf (band), -6.0));

    //  One of the two done: the other still under it, the trim stays.
    killRunOf (rig, guitar);
    rig.tickOnce();
    CHECK (near (rig.dcas.trimOf (band), -6.0));

    //  The last one done: nought.
    killRunOf (rig, bass);
    rig.tickOnce();
    CHECK (near (rig.dcas.trimOf (band), 0.0));
    CHECK (rig.published ("/godot/dca/" + band + "/trim") == "0");

    //  Set again by hand before the next GO: the GO keeps it.
    ride (rig, band, -4.0);
    rig.apply ("cue.fire", { osc::Value::string (guitar) });
    rig.tickOnce();
    CHECK (near (rig.dcas.trimOf (band), -4.0));
    CHECK (near (rig.levelOf (guitar), -4.0));
}

TEST_CASE ("dca: a finger on the DCA's fader as its cues end keeps the trim, after the release too")
{
    Rig rig;
    tree::TouchTable touches;
    rig.runner.setTouches (&touches);

    const auto band = rig.dca ("Band");
    const auto guitar = rig.media (rig.listId, 0, "guitar", 0);
    rig.set ("/godot/cue/" + guitar + "/dca", band);

    rig.apply ("cue.fire", { osc::Value::string (guitar) });
    ride (rig, band, -6.0);

    const auto address = "/godot/dca/" + band + "/trim";
    REQUIRE (touches.touch ("udp:10.0.0.9:9000", address));

    killRunOf (rig, guitar);
    rig.tickOnce();
    CHECK (near (rig.dcas.trimOf (band), -6.0));

    REQUIRE (touches.release ("udp:10.0.0.9:9000", address));
    rig.tickOnce();
    CHECK (near (rig.dcas.trimOf (band), -6.0));
}

TEST_CASE ("dca: a nested DCA and the one it sits in both go back once nothing under either plays; one an output rides stays")
{
    Rig rig;
    const auto everything = rig.dca ("Everything");
    const auto band = rig.dca ("Band");
    const auto room = rig.dca ("Room");
    rig.set ("/godot/dca/" + band + "/dca", everything);

    const auto front = rig.document.createBus ("direct", 2).id;
    REQUIRE (! front.empty());
    rig.set ("/godot/bus/" + front + "/dca", room);

    const auto guitar = rig.media (rig.listId, 0, "guitar", 0);
    rig.set ("/godot/cue/" + guitar + "/dca", band);
    const auto bed = rig.media (rig.listId, 1, "bed", 0);
    rig.set ("/godot/cue/" + bed + "/dca", room);

    rig.apply ("cue.fire", { osc::Value::string (guitar) });
    rig.apply ("cue.fire", { osc::Value::string (bed) });
    ride (rig, band, -6.0);
    ride (rig, everything, -2.0);
    ride (rig, room, -3.0);
    rig.tickOnce();

    killRunOf (rig, guitar);
    killRunOf (rig, bed);
    rig.tickOnce();

    CHECK (near (rig.dcas.trimOf (band), 0.0));
    CHECK (near (rig.dcas.trimOf (everything), 0.0));

    //  An output rides Room: there it is the room's level, and it stays.
    CHECK (near (rig.dcas.trimOf (room), -3.0));
}

TEST_CASE ("dca: a fade moving the DCA as its cues end finishes first, then the DCA goes back to nought")
{
    Rig rig;
    const auto band = rig.dca ("Band");
    const auto guitar = rig.media (rig.listId, 0, "guitar", 0);
    rig.set ("/godot/cue/" + guitar + "/dca", band);

    const auto down = rig.document.createCue (rig.listId, 1, "fade", "Band down").id;
    rig.set ("/godot/cue/" + down + "/dca", band);
    rig.set ("/godot/cue/" + down + "/level", "-20");
    rig.set ("/godot/cue/" + down + "/duration", "1");

    rig.apply ("cue.fire", { osc::Value::string (guitar) });
    rig.apply ("cue.fire", { osc::Value::string (down) });

    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    killRunOf (rig, guitar);
    rig.tickOnce();

    //  The fade still moving it: left to the fade.
    CHECK (rig.dcas.trimOf (band) < -1.0);
    CHECK (rig.dcas.trimOf (band) > -20.0);

    REQUIRE (rig.tickUntil ([&rig, &down] { return rig.runOf (down)->isFinished(); }));
    rig.tickOnce();
    rig.tickOnce();
    CHECK (near (rig.dcas.trimOf (band), 0.0));
}

TEST_CASE ("dca: a GO taken back by Doh! leaves the DCA where the hand had set it before that GO")
{
    Rig rig;
    rig.set ("/godot/list/goDebounce", "0");

    const auto band = rig.dca ("Band");
    const auto guitar = rig.media (rig.listId, 0, "guitar", 0);
    rig.set ("/godot/cue/" + guitar + "/dca", band);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    //  Set for tonight before the GO, then the GO pressed early and taken back.
    ride (rig, band, -5.0);
    rig.set (cue::standbyAddressOf (rig.listId), guitar);
    rig.tickOnce();
    rig.apply ("go", {});
    rig.tickOnce();
    REQUIRE (rig.runOf (guitar) != nullptr);

    rig.apply ("go.doh", {});

    /*  This rig's sound never starts, so Doh!'s stop has nothing to fade out:
        the run is ended here, as the stop would have ended it. */
    for (int n = 0; n < 60 && ! rig.runOf (guitar)->isFinished(); ++n)
        rig.tickOnce();

    if (! rig.runOf (guitar)->isFinished())
        killRunOf (rig, guitar);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    CHECK (near (rig.dcas.trimOf (band), -5.0));
}

TEST_CASE ("dca: a double Esc leaves the DCA where the hand left it; a plain Esc frees it as an ending does")
{
    /*  PRD §4.4: after a double Esc nothing Go.dot started writes anything -
        GoTests' "nothing Go.dot started keeps writing" and the surfaces
        blackbox's "Esc is not a fader" - while Esc is the path of an ending,
        entered early. */
    SUBCASE ("double Esc")
    {
        Rig rig;
        const auto band = rig.dca ("Band");
        const auto guitar = rig.media (rig.listId, 0, "guitar", 0);
        rig.set ("/godot/cue/" + guitar + "/dca", band);

        rig.apply ("cue.fire", { osc::Value::string (guitar) });
        ride (rig, band, -6.0);
        rig.apply ("run.killAll", {});
        REQUIRE (rig.tickUntil ([&rig, &guitar] { return rig.runOf (guitar)->isFinished(); }));

        for (int n = 0; n < 5; ++n)
            rig.tickOnce();

        CHECK (near (rig.dcas.trimOf (band), -6.0));
    }

    SUBCASE ("Esc")
    {
        Rig rig;
        const auto band = rig.dca ("Band");
        const auto guitar = rig.media (rig.listId, 0, "guitar", 0);
        rig.set ("/godot/cue/" + guitar + "/dca", band);

        rig.apply ("cue.fire", { osc::Value::string (guitar) });
        ride (rig, band, -6.0);
        rig.apply ("run.stopAll", {});
        REQUIRE (rig.tickUntil ([&rig, &guitar] { return rig.runOf (guitar)->isFinished(); }));
        rig.tickOnce();

        CHECK (near (rig.dcas.trimOf (band), 0.0));
    }
}

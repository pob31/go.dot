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

/*  WHAT A SOUND WITH AN EDIT PLAYS (namespace draft §55, ADM, ADP).

    While its edit is open a sound cue plays the render of its sections, and
    is as long as they are put together; frozen, it plays its bounce as any
    sound plays its file. The one resolver of that is asked here directly,
    then through a Runner driven by hand with a player that is a notebook -
    the RangeTests' rig - so the arms it asks for, and when, are the facts:
    an edit with no render fails as `rendering` and is asked again once the
    render lands; a cue on standby follows a new render, a freeze and an
    unfreeze; a launched one keeps its file.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/Engine.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/PlayedMedia.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/SectionCommands.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/ParameterTree.h>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

using namespace wfg;

namespace
{
    /*  The audio side as a notebook, as RangeTests has it. */
    struct NotePlayer final : cue::Player
    {
        int trackCount() const override              { return 2; }
        int slotCount() const override               { return 8; }
        int blockSize() const override               { return 128; }
        int channelsPerTrack() const override        { return 1; }
        int sampleRate() const override              { return 48000; }
        std::int64_t samplesElapsed() const override { return samples; }

        void requestArm (const cue::ArmRequest& request) override { arms.push_back (request); }

        bool launchAtSample (int track, int, std::int64_t) override
        {
            playing.insert (track);
            return true;
        }

        bool stop (int track) override
        {
            playing.erase (track);
            return true;
        }

        bool stopAtSample (int, int, std::int64_t) override { return true; }
        void setLevelDb (int, double) override {}
        void setRouting (int, const std::vector<cue::Coefficient>&) override {}
        bool isPlaying (int track) const override  { return playing.count (track) > 0; }
        bool isArmReady (int) const override       { return armsReady; }
        std::uint64_t placeLoop (int, int, const LoopMove&) override { return 1; }
        std::optional<LoopTaken> loopTaken (int, int) override { return std::nullopt; }

        /** The disk answers: every outstanding arm is reported as ready. */
        void completeArms (Engine& engine)
        {
            for (const auto& arm : arms)
                engine.submit (origin::engine, "audio.armed",
                               { osc::Value::string (arm.runId), osc::Value::int32 (arm.track) });

            arms.clear();
            armsReady = true;
        }

        std::int64_t samples = 0;
        bool armsReady = false;
        std::vector<cue::ArmRequest> arms;
        std::set<int> playing;
    };

    struct EditShow
    {
        EditShow()
        {
            engine.log().openInMemory ({});

            doc::registerDocumentCommands (engine.commands(), document);
            doc::registerSectionCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerRunCommands (engine.commands(), runs);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

            runner.setPlayer (&audio);
            runner.setSamplesPerTick (960);
            runner.setMediaDurations (&lengths);
            runner.setEditRenders ([this] { return renders; });

            listId = document.createList ("Sound").id;
            cueId = document.createCue (listId, 0, "media", "Bed").id;

            document.setAttribute ("/godot/cue/" + cueId + "/file", "night.wav");
            document.setAttribute (cue::standbyAddressOf (listId), cueId);
        }

        juce::ValueTree cue() const { return document.findById (cueId); }

        /** The renderer has made the edit as it now is. */
        void renderLands (const std::string& file)
        {
            auto table = std::make_shared<audio::EditRenders>();
            audio::EditRender render;
            render.cue = cueId;
            render.editText = cue::editTextOf (cue());
            render.file = file;
            render.state = audio::renderState::done;
            render.seconds = cue::editedLengthOf (cue()).value_or (0.0);
            (*table)[cueId] = render;
            renders = table;
        }

        Engine::TickResult tickOnce()
        {
            runner.beforeTick (engine, tick);
            const auto result = engine.processTick (tick++);
            audio.samples += 960;
            return result;
        }

        void ticks (int howMany)
        {
            for (int i = 0; i < howMany; ++i)
                tickOnce();
        }

        Engine::TickResult submitAndTick (const std::string& name, std::vector<osc::Value> args = {})
        {
            REQUIRE (engine.submit (origin::cli, name, std::move (args)));
            return tickOnce();
        }

        /** The cue's latest run, finished or not; nothing before any. */
        const cue::Run* lastRun() const
        {
            const cue::Run* last = nullptr;

            for (const auto& run : runs.all())
                if (run.cue == cueId)
                    last = &run;

            return last;
        }

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds = doc::IdRegistry::withSeed (23);
        cue::Runner runner { document, runs, runIds, focus };
        NotePlayer audio;

        std::map<std::string, double> lengths { { "night.wav", 30.0 } };
        std::shared_ptr<const audio::EditRenders> renders;

        std::string listId, cueId;
        std::int64_t tick = 0;
    };
}

//==============================================================================
TEST_CASE ("played media: a plain sound plays its file; an open edit plays its render and is as long as its sections")
{
    doc::ShowDocument document;
    const auto listId = document.createList ("Main").id;
    const auto cueId = document.createCue (listId, 0, "media", "Rain").id;
    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/file", "rain.wav").ok);

    const std::map<std::string, double> lengths { { "rain.wav", 30.0 } };
    const auto cue = document.findById (cueId);

    auto played = cue::playedMediaOf (cue, &lengths, nullptr);
    CHECK (played.name == "rain.wav");
    CHECK (played.lengthKnown);
    CHECK (played.lengthSeconds == doctest::Approx (30.0));
    CHECK_FALSE (played.openEdit);
    CHECK_FALSE (played.frozen);
    CHECK_FALSE (cue::editedLengthOf (cue).has_value());

    /*  A length the show does not know is not known here either. */
    played = cue::playedMediaOf (cue, nullptr, nullptr);
    CHECK (played.name == "rain.wav");
    CHECK_FALSE (played.lengthKnown);

    /*  Cut in two and the second piece gone: an open edit, twenty seconds
        long whatever any file says, playing nothing until rendered. */
    REQUIRE (document.splitSection (cueId, 20.0, 30.0, {}).ok);
    const auto second = document.sectionsOf (cue)[1].id;
    REQUIRE (document.removeSection (second).ok);

    played = cue::playedMediaOf (cue, &lengths, nullptr);
    CHECK (played.openEdit);
    CHECK (played.name.empty());
    CHECK (played.lengthKnown);
    CHECK (played.lengthSeconds == doctest::Approx (20.0));
    CHECK (cue::editedLengthOf (cue) == std::optional<double> (20.0));
    CHECK (cue::playedLengthOf (cue, nullptr) == std::optional<double> (20.0));

    /*  A render of another edit is not this one's; one of this edit is. */
    audio::EditRenders renders;
    audio::EditRender render;
    render.cue = cueId;
    render.editText = "0 20 0 0;0 1 0 0;";
    render.file = ".edits/stale.wav";
    render.state = audio::renderState::done;
    renders[cueId] = render;
    CHECK (cue::playedMediaOf (cue, &lengths, &renders).name.empty());

    renders[cueId].editText = cue::editTextOf (cue);
    renders[cueId].state = audio::renderState::rendering;
    CHECK (cue::playedMediaOf (cue, &lengths, &renders).name.empty());

    renders[cueId].state = audio::renderState::done;
    renders[cueId].file = ".edits/fresh.wav";
    played = cue::playedMediaOf (cue, &lengths, &renders);
    CHECK (played.name == ".edits/fresh.wav");
    CHECK (played.lengthSeconds == doctest::Approx (20.0));

    /*  Frozen, the bounce is the file and nothing here knows an edit from a
        plain sound; the render is not asked for. */
    REQUIRE (document.freezeEdit (cueId, "rain.wav", "rain (edit).wav").ok);
    played = cue::playedMediaOf (cue, &lengths, &renders);
    CHECK (played.name == "rain (edit).wav");
    CHECK (played.frozen);
    CHECK_FALSE (played.openEdit);
    CHECK_FALSE (played.lengthKnown);   // no length in the table for the bounce yet
    CHECK_FALSE (cue::editedLengthOf (cue).has_value());
}

TEST_CASE ("played media: an edit that is the whole file as recorded plays the file, once the file's length is known")
{
    doc::ShowDocument document;
    const auto listId = document.createList ("Main").id;
    const auto cueId = document.createCue (listId, 0, "media", "Rain").id;
    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/file", "rain.wav").ok);
    REQUIRE (document.splitSection (cueId, 20.0, 30.0, {}).ok);
    const auto cue = document.findById (cueId);
    REQUIRE (document.joinSection (document.sectionsOf (cue)[0].id).ok);

    const std::map<std::string, double> lengths { { "rain.wav", 30.0 } };
    auto played = cue::playedMediaOf (cue, &lengths, nullptr);
    CHECK (played.name == "rain.wav");
    CHECK_FALSE (played.openEdit);

    /*  Not known to be the whole file, it waits for a render like any edit. */
    played = cue::playedMediaOf (cue, nullptr, nullptr);
    CHECK (played.openEdit);
    CHECK (played.name.empty());
    CHECK (played.lengthSeconds == doctest::Approx (30.0));
}

//==============================================================================
TEST_CASE ("edit playback: an edit with no render fails its arm as rendering, and is armed once the render lands")
{
    EditShow show;

    REQUIRE (show.document.splitSection (show.cueId, 10.0, 30.0, {}).ok);
    show.ticks (5);

    CHECK (show.audio.arms.empty());
    REQUIRE (show.lastRun() != nullptr);
    CHECK (show.lastRun()->error == "rendering");

    /*  Nothing is asked again while nothing changes. */
    show.ticks (20);
    CHECK (show.audio.arms.empty());

    /*  The render lands: the standby is made ready again, on the render. */
    show.renderLands (".edits/first.wav");
    show.ticks (5);

    REQUIRE (show.audio.arms.size() == 1u);
    CHECK (show.audio.arms.front().mediaFile.find (".edits") != std::string::npos);
    CHECK (show.audio.arms.front().mediaFile.find ("first.wav") != std::string::npos);
    CHECK (show.lastRun()->error.empty());
}

TEST_CASE ("edit playback: a scene on standby whose first sound was still being rendered is made ready again when the render lands, and GO plays it (proofread 2026-12-28, 01-cues 9)")
{
    /*  The scene has no edit of its own, and nothing asked for its sound again:
        its GO took the failed one for the member played, and was silent. */
    for (const bool timeline : { true, false })
    {
        CAPTURE (timeline);
        EditShow show;

        const auto scene = show.document.createCue (show.listId, 1, "group", "Storm").id;
        REQUIRE (show.document.setAttribute ("/godot/cue/" + scene + (timeline ? "/mode" : "/advance"),
                                             timeline ? "timeline" : "auto").ok);
        show.cueId = show.document.createCue (scene, 0, "media", "Thunder").id;
        REQUIRE (show.document.setAttribute ("/godot/cue/" + show.cueId + "/file", "night.wav").ok);
        REQUIRE (show.document.splitSection (show.cueId, 10.0, 30.0, {}).ok);
        REQUIRE (show.document.setAttribute (cue::standbyAddressOf (show.listId), scene).ok);
        show.ticks (5);

        CHECK (show.audio.arms.empty());
        REQUIRE (show.lastRun() != nullptr);
        CHECK (show.lastRun()->error == "rendering");

        show.renderLands (".edits/first.wav");
        show.ticks (5);

        REQUIRE (show.audio.arms.size() == 1u);
        CHECK (show.audio.arms.front().mediaFile.find ("first.wav") != std::string::npos);
        CHECK (show.lastRun()->error.empty());
        show.audio.completeArms (show.engine);
        show.ticks (2);

        show.submitAndTick ("go");
        show.ticks (20);
        CHECK (show.lastRun()->state == cue::runState::playing);
        CHECK (show.audio.playing.size() == 1u);
    }
}

/*  THE SAME, OF THE BED IN ITS HEADER (audit 2027-01-02, C4): a block that stands
    was asked again for its members alone. */
TEST_CASE ("edit playback: a scene on standby whose header's bed was still being rendered has it made ready again when the render lands, and GO plays it (audit 2027-01-02, C4)")
{
    for (const bool lands : { true, false })
    {
        CAPTURE (lands);
        EditShow show;

        const auto scene = show.document.createCue (show.listId, 1, "group", "Storm").id;
        REQUIRE (show.document.setAttribute ("/godot/cue/" + scene + "/mode", "timeline").ok);
        REQUIRE (show.document.createCue (scene, 0, "memo", "Lights").ok);
        show.cueId = show.document.createCue (show.document.createRole (scene, "header").id, 0, "media", "Bed").id;
        REQUIRE (show.document.setAttribute ("/godot/cue/" + show.cueId + "/file", "night.wav").ok);
        REQUIRE (show.document.splitSection (show.cueId, 10.0, 30.0, {}).ok);
        REQUIRE (show.document.setAttribute (cue::standbyAddressOf (show.listId), scene).ok);
        show.ticks (5);

        REQUIRE (show.lastRun() != nullptr);
        CHECK (show.lastRun()->error == "rendering");

        if (lands)
        {
            show.renderLands (".edits/first.wav");
            show.ticks (5);

            REQUIRE (show.audio.arms.size() == 1u);
            CHECK (show.lastRun()->error.empty());

            const auto* block = show.runs.preparedRunOf (scene);
            REQUIRE (block != nullptr);
            show.audio.completeArms (show.engine);
            show.ticks (2);
            CHECK (show.runs.preparedRunOf (scene)->prepare == cue::preparedness::armed);

            show.submitAndTick ("go");
            show.ticks (20);
            CHECK (show.lastRun()->state == cue::runState::playing);
            CHECK (show.audio.playing.size() == 1u);
            continue;
        }

        //  GO before it has: said once more, and the scene goes on without it.
        show.submitAndTick ("go");
        show.ticks (20);
        CHECK (show.lastRun() != nullptr);
        CHECK (show.audio.playing.empty());
    }
}

TEST_CASE ("edit playback: a cue on standby follows a new render once the edits stop, and a launched one follows it at once")
{
    EditShow show;

    REQUIRE (show.document.splitSection (show.cueId, 10.0, 30.0, {}).ok);
    show.renderLands (".edits/first.wav");
    show.ticks (5);
    REQUIRE (show.audio.arms.size() == 1u);
    show.audio.completeArms (show.engine);
    show.ticks (2);

    /*  An edge moved: the render is of the old edit, so the cue plays
        nothing new yet and is not armed again. */
    const auto second = show.document.sectionsOf (show.cue())[1].id;
    REQUIRE (show.document.trimSection (second, 12.0, 30.0).ok);
    show.ticks (15);
    CHECK (show.audio.arms.empty());

    /*  The new render: one arm, with it, a fifth of a second on. */
    show.renderLands (".edits/second.wav");
    show.ticks (3);
    CHECK (show.audio.arms.empty());
    show.ticks (12);
    REQUIRE (show.audio.arms.size() == 1u);
    CHECK (show.audio.arms.front().mediaFile.find ("second.wav") != std::string::npos);
    show.audio.completeArms (show.engine);
    show.ticks (2);

    /*  LAUNCHED, THE RUN FOLLOWS WHAT LANDS AT ONCE (the author, 2026-10-17:
        an edit made while the cue plays is heard at once, as a loop point is):
        a seek to where it is, armed on the new render. Nothing while the
        render is being made. */
    show.submitAndTick ("go");
    show.ticks (20);
    REQUIRE (show.lastRun() != nullptr);
    CHECK (show.lastRun()->state == cue::runState::playing);
    const auto runId = show.lastRun()->id;

    REQUIRE (show.document.trimSection (second, 14.0, 30.0).ok);
    show.ticks (20);
    CHECK (show.audio.arms.empty());

    show.renderLands (".edits/third.wav");
    show.ticks (20);
    REQUIRE (show.audio.arms.size() == 1u);
    CHECK (show.audio.arms.front().mediaFile.find ("third.wav") != std::string::npos);
    REQUIRE (show.lastRun() != nullptr);
    CHECK (show.lastRun()->id == runId);
}

TEST_CASE ("edit playback: a freeze arms the standby on the bounce, and an unfreeze on the render again")
{
    EditShow show;

    REQUIRE (show.document.splitSection (show.cueId, 10.0, 30.0, {}).ok);
    show.renderLands (".edits/first.wav");
    show.ticks (5);
    REQUIRE (show.audio.arms.size() == 1u);
    show.audio.completeArms (show.engine);
    show.ticks (2);

    REQUIRE (show.document.freezeEdit (show.cueId, "night.wav", "night (edit).wav").ok);
    show.ticks (15);
    REQUIRE (show.audio.arms.size() == 1u);
    CHECK (show.audio.arms.front().mediaFile.find ("night (edit).wav") != std::string::npos);
    show.audio.completeArms (show.engine);
    show.ticks (2);

    REQUIRE (show.document.unfreezeEdit (show.cueId).ok);
    show.ticks (15);
    REQUIRE (show.audio.arms.size() == 1u);
    CHECK (show.audio.arms.front().mediaFile.find ("first.wav") != std::string::npos);
}

TEST_CASE ("edit playback: the tree's duration is the edit's while it is open, the file's otherwise")
{
    EditShow show;

    tree::MountTable mounts;
    tree::ParameterTree parameters { show.document, show.engine.commands(), mounts, show.runs };
    parameters.setMediaDurations (&show.lengths);

    const auto duration = [&]
    {
        parameters.markStale();
        tree::EngineState state;
        state.version = "test";
        const auto snapshot = parameters.publish (0, state);
        const auto* node = snapshot->find ("/godot/cue/" + show.cueId + "/duration");
        REQUIRE (node != nullptr);
        REQUIRE (node->soleValue().has_value());
        return node->soleValue()->asDouble();
    };

    CHECK (duration() == doctest::Approx (30.0));

    REQUIRE (show.document.splitSection (show.cueId, 10.0, 30.0, {}).ok);
    CHECK (duration() == doctest::Approx (30.0));

    const auto second = show.document.sectionsOf (show.cue())[1].id;
    REQUIRE (show.document.removeSection (second).ok);
    CHECK (duration() == doctest::Approx (10.0));

    REQUIRE (show.document.freezeEdit (show.cueId, "night.wav", "night (edit).wav").ok);
    CHECK (duration() == doctest::Approx (0.0));   // the bounce's length is not in the table yet

    show.lengths["night (edit).wav"] = 10.0;
    parameters.setMediaDurations (&show.lengths);
    CHECK (duration() == doctest::Approx (10.0));
}

//==============================================================================
/*  A MOVIE'S (namespace draft §55.5, ADV): the one resolver answers for a HAP
    movie as for a sound, and maps an edited second back into the file for the
    monitor's tile. */

TEST_CASE ("played media: a movie being edited plays its render as a sound does, and its seconds map through the sections")
{
    doc::ShowDocument document;
    const auto listId = document.createList ("Main").id;
    const auto movieId = document.createCue (listId, 0, "video", "Clip").id;
    REQUIRE (document.setAttribute ("/godot/cue/" + movieId + "/source", "movie").ok);
    REQUIRE (document.setAttribute ("/godot/cue/" + movieId + "/file", "clip.mov").ok);
    const std::map<std::string, double> lengths { { "clip.mov", 30.0 } };

    auto movie = document.findById (movieId);
    auto played = cue::playedMediaOf (movie, &lengths, nullptr);
    CHECK (played.name == "clip.mov");
    CHECK (played.lengthKnown);
    CHECK (played.lengthSeconds == doctest::Approx (30.0));
    CHECK_FALSE (played.openEdit);
    CHECK (cue::fileSecondOf (movie, 7.5) == doctest::Approx (7.5));

    /*  CUT IN THREE AND THE LAST PUT FIRST: [20,30] [0,10] [10,20]. */
    REQUIRE (document.splitSection (movieId, 10.0, 30.0, {}).ok);
    REQUIRE (document.splitSection (movieId, 20.0, 30.0, {}).ok);
    const auto sections = cue::sectionsIn (movie);
    REQUIRE (sections.size() == 3u);
    REQUIRE (document.moveSection (sections[2].id, 0).ok);
    movie = document.findById (movieId);

    played = cue::playedMediaOf (movie, &lengths, nullptr);
    CHECK (played.openEdit);
    CHECK (played.name.empty());
    CHECK (played.lengthKnown);
    CHECK (played.lengthSeconds == doctest::Approx (30.0));

    audio::EditRenders renders;
    audio::EditRender render;
    render.cue = movieId;
    render.editText = cue::editTextOf (movie);
    render.file = ".edits/clip-abc.mov";
    render.state = audio::renderState::done;
    render.seconds = 30.0;
    renders[movieId] = render;

    played = cue::playedMediaOf (movie, &lengths, &renders);
    CHECK (played.openEdit);
    CHECK (played.name == ".edits/clip-abc.mov");

    /*  THE FILE'S SECOND: inside each section a shift; past the end the last
        out, before the top the first in. */
    CHECK (cue::fileSecondOf (movie, 2.5) == doctest::Approx (22.5));
    CHECK (cue::fileSecondOf (movie, 12.5) == doctest::Approx (2.5));
    CHECK (cue::fileSecondOf (movie, 29.0) == doctest::Approx (19.0));
    CHECK (cue::fileSecondOf (movie, 30.0) == doctest::Approx (20.0));
    CHECK (cue::fileSecondOf (movie, 31.0) == doctest::Approx (20.0));
    CHECK (cue::fileSecondOf (movie, -1.0) == doctest::Approx (20.0));

    /*  FROZEN: the bounce, on its own time. */
    REQUIRE (document.freezeEdit (movieId, "clip.mov", "clip (edit).mov").ok);
    movie = document.findById (movieId);
    played = cue::playedMediaOf (movie, &lengths, &renders);
    CHECK (played.frozen);
    CHECK_FALSE (played.openEdit);
    CHECK (played.name == "clip (edit).mov");
    CHECK (cue::fileSecondOf (movie, 2.5) == doctest::Approx (2.5));

    /*  A STILL has no edit, whatever it holds. */
    const auto still = document.createCue (listId, 1, "video", "Title").id;
    CHECK_FALSE (cue::playedMediaOf (document.findById (still), &lengths, nullptr).openEdit);
    CHECK (cue::sectionsIn (document.findById (still)).empty());
}

//==============================================================================
/*  WHAT THE MONITOR SHOWS OF A MOVIE BEING EDITED (namespace draft §55.13, ADV
    amended): its render at the edited second, dissolves and black as they
    play; the source mapped while there is none; nothing in its silence. */

TEST_CASE ("played media: the monitor shows a movie's render at the edited second, the source mapped while there is none, and nothing in its silence")
{
    doc::ShowDocument document;
    const auto listId = document.createList ("Main").id;
    const auto movieId = document.createCue (listId, 0, "video", "Clip").id;
    REQUIRE (document.setAttribute ("/godot/cue/" + movieId + "/source", "movie").ok);
    REQUIRE (document.setAttribute ("/godot/cue/" + movieId + "/file", "clip.mov").ok);
    const std::map<std::string, double> lengths { { "clip.mov", 30.0 } };

    //  No edit: the file itself, at the second asked.
    auto frame = cue::tileFrameOf (document.findById (movieId), 7.5, &lengths, nullptr);
    CHECK (frame.file.empty());
    CHECK (frame.seconds == doctest::Approx (7.5));
    CHECK (frame.shown);

    /*  The last shot first, then the first, two seconds of silence, then the
        second: [20,30] 0..10, [0,10] 10..20, silence, [10,20] 22..32. */
    REQUIRE (document.splitSection (movieId, 10.0, 30.0, {}).ok);
    REQUIRE (document.splitSection (movieId, 20.0, 30.0, {}).ok);
    auto sections = cue::sectionsIn (document.findById (movieId));
    REQUIRE (document.moveSection (sections[2].id, 0).ok);
    sections = cue::sectionsIn (document.findById (movieId));
    REQUIRE (document.setSectionGap (sections[2].id, 2.0).ok);
    const auto movie = document.findById (movieId);

    //  No render yet: the source where the edit maps the second; nothing in the silence; the last out past the end.
    frame = cue::tileFrameOf (movie, 2.5, &lengths, nullptr);
    CHECK (frame.file.empty());
    CHECK (frame.seconds == doctest::Approx (22.5));
    CHECK (frame.shown);
    CHECK_FALSE (cue::tileFrameOf (movie, 21.0, &lengths, nullptr).shown);
    CHECK (cue::tileFrameOf (movie, 40.0, &lengths, nullptr).seconds == doctest::Approx (20.0));

    //  The render there: it, at the edited second itself - the silence black in it, a dissolve as it plays.
    audio::EditRenders renders;
    audio::EditRender render;
    render.cue = movieId;
    render.editText = cue::editTextOf (movie);
    render.file = ".edits/clip-abc.mov";
    render.state = audio::renderState::done;
    renders[movieId] = render;

    frame = cue::tileFrameOf (movie, 21.0, &lengths, &renders);
    CHECK (frame.file == ".edits/clip-abc.mov");
    CHECK (frame.seconds == doctest::Approx (21.0));
    CHECK (frame.shown);

    //  Frozen: the bounce, which the cue names, at the second asked.
    REQUIRE (document.freezeEdit (movieId, "clip.mov", "clip (edit).mov").ok);
    frame = cue::tileFrameOf (document.findById (movieId), 21.0, &lengths, &renders);
    CHECK (frame.file.empty());
    CHECK (frame.seconds == doctest::Approx (21.0));
    CHECK (frame.shown);
}

//==============================================================================
/*  WHERE A RANGE ENDS, AS THE ENGINE TIMES IT (namespace draft §99, AXQ-AXR):
    the out points the Runner hands the arm, and stops at, are the ones that
    play - the end of what the cue plays for a range that runs to it, and no
    further than that for any other. The stop placed at a range's end is then
    never after the end of the loop the arm made. */
TEST_CASE ("range end: the arm is handed each out point as it plays, to the end and no further (§99)")
{
    const auto armedOuts = [] (EditShow& show)
    {
        show.ticks (5);
        REQUIRE (show.audio.arms.size() == 1u);

        std::vector<double> outs;

        for (const auto& range : show.audio.arms.front().ranges)
            outs.push_back (range.out);

        return outs;
    };

    SUBCASE ("a bounce a hair shorter than its range - the author's NADIA, 1.2 microseconds")
    {
        EditShow show;
        show.lengths["night.wav"] = 338.8245;
        REQUIRE (show.document.createRange (show.cueId, 0.0, 338.82450124688285).ok);

        const auto outs = armedOuts (show);
        REQUIRE (outs.size() == 1u);
        CHECK (outs[0] <= 338.8245);
        CHECK (outs[0] == doctest::Approx (338.8245).epsilon (1.0e-12));
    }

    SUBCASE ("a range 0.42 s past its sound - the author's Limp Bizkit")
    {
        EditShow show;
        show.lengths["night.wav"] = 162.2465;
        REQUIRE (show.document.createRange (show.cueId, 0.0, 162.6625).ok);

        const auto outs = armedOuts (show);
        REQUIRE (outs.size() == 1u);
        CHECK (outs[0] == doctest::Approx (162.2465));
    }

    SUBCASE ("a range to the end is as long as the file, whatever its number says, and says so to the arm")
    {
        EditShow show;
        REQUIRE (show.document.createRange (show.cueId, 0.0, 10.0).ok);
        REQUIRE (show.document.createRange (show.cueId, 12.0, 20.0, {}, true).ok);

        const auto outs = armedOuts (show);
        REQUIRE (outs.size() == 2u);
        CHECK (outs[0] == doctest::Approx (10.0));
        CHECK (outs[1] == doctest::Approx (30.0));
        CHECK_FALSE (show.audio.arms.front().ranges[0].toEnd);
        CHECK (show.audio.arms.front().ranges[1].toEnd);
    }

    SUBCASE ("a range inside the file is its number, and one beginning past the end is left for the arm to refuse")
    {
        EditShow show;
        REQUIRE (show.document.createRange (show.cueId, 2.0, 8.0).ok);
        REQUIRE (show.document.createRange (show.cueId, 31.0, 33.0).ok);

        const auto outs = armedOuts (show);
        REQUIRE (outs.size() == 2u);
        CHECK (outs[0] == doctest::Approx (8.0));
        CHECK (outs[1] == doctest::Approx (33.0));
    }

    SUBCASE ("a length nobody knows leaves the numbers as they are")
    {
        EditShow show;
        show.lengths.clear();
        REQUIRE (show.document.createRange (show.cueId, 0.0, 40.0, {}, true).ok);

        const auto outs = armedOuts (show);
        REQUIRE (outs.size() == 1u);
        CHECK (outs[0] == doctest::Approx (40.0));
    }
}

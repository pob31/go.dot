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

/*  SAMPLER GROUPS (PRD §3.27, Phase 6).

    GO arms the group: every media member goes onto a sampler strip, armed on a
    voice of its own, and waits for a hand. A press launches the clip on a
    strip; a release stops a hold clip after a short fade; a clip can be played
    any number of times, because its run ending frees the strip and the member
    takes it back armed. Another group arming takes over - the whole bank, or
    only the strips it needs - and eviction is a close, not a kill: a sounding
    clip finishes before its strip changes hands.

    A fake audio side whose arms complete when the test says and whose clips
    sound and stop when the test says, so every case can put the scheduler in
    the state it is about and hold it there.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"
#include "FakeVideoSink.h"

#include <wfg/client/model/Text.h>
#include <wfg/client/model/RunModel.h>
#include <wfg/engine/video/DcaOpacity.h>
#include <wfg/engine/Engine.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/DcaTable.h>
#include <wfg/engine/cue/LiveRows.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/cue/SamplerLayout.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>
#include <wfg/engine/log/Replay.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/ParameterTree.h>
#include <wfg/engine/tree/TreeCommands.h>
#include <wfg/engine/tree/Touches.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace wfg;

namespace
{
    /*  Arms complete when `completeArms` says the disk answered; a launch is a
        track that plays until the test takes it away. */
    struct FakePlayer final : cue::Player
    {
        int trackCount() const override                      { return tracks; }
        std::int64_t samplesElapsed() const override         { return elapsed; }
        int blockSize() const override                       { return 128; }
        int channelsPerTrack() const override                { return 2; }
        int slotCount() const override                       { return 1; }
        int sampleRate() const override                      { return 48000; }

        void requestArm (const cue::ArmRequest& request) override
        {
            arms.push_back (request);
            everyArm.push_back (request);
        }

        bool launchAtSample (int track, int, std::int64_t sample) override
        {
            launched.push_back (track);
            launchedAt.push_back (sample);
            return true;
        }

        bool stop (int track) override
        {
            playing.erase (track);
            stopped.push_back (track);
            return true;
        }

        bool stopAtSample (int, int, std::int64_t) override    { return true; }
        void setLevelDb (int track, double db) override         { levels[track] = db; }
        void setRouting (int, const std::vector<cue::Coefficient>&) override {}
        bool isPlaying (int track) const override               { return playing.count (track) > 0; }
        bool isArmReady (int track) const override              { return ready.count (track) > 0; }

        //  Go.dot's own dynamics stage (namespace draft §141): what each track was told, and what it took off.
        void setDyn (int track, const audio::DynSettings& settings) override { dynSet[track] = settings; }
        void setDynKey (int track, const audio::KeySource& key) override    { dynKeys[track] = key; }
        float dynReductionDb (int track) override
        {
            const auto found = reductions.find (track);
            return found != reductions.end() ? found->second : 0.0f;
        }

        //  What left each track since the last take, as the output stage's peak: taken, so nought after.
        float takeOutputPeak (int track) override
        {
            const auto found = peaks.find (track);
            return found != peaks.end() ? std::exchange (found->second, 0.0f) : 0.0f;
        }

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

        //  The audio's clock: still unless a case moves it, as a movie's playhead needs (§49).
        std::int64_t elapsed = 0;

        std::vector<cue::ArmRequest> arms;
        std::vector<int> launched;
        std::vector<int> stopped;
        std::set<int> playing;
        std::set<int> ready;
        std::map<int, float> peaks;

        //  The level each track was last given, in dB (namespace draft §168, BQZ).
        std::map<int, double> levels;

        std::vector<cue::ArmRequest> everyArm;
        std::map<int, audio::DynSettings> dynSet;
        std::map<int, audio::KeySource> dynKeys;
        std::map<int, float> reductions;

        //  The sample each launch was placed on, beside `launched` (namespace draft §168, BQO).
        std::vector<std::int64_t> launchedAt;

        /*  SOUND TRIGGERS (namespace draft §168, ST.2): what each slot was last
            told, the crossings a case queues for the next take, each slot's
            peak, and how many times Play held them high. */
        struct SoundSet
        {
            audio::KeySource source;
            float start = 0.0f;
            float reset = 0.0f;
            std::uint32_t serial = 0;
        };

        void setSoundTrigger (int slot, const audio::KeySource& source, float start, float reset,
                              std::uint32_t serial) override
        {
            soundSets[slot] = { source, start, reset, serial };
        }

        void holdSoundTriggersHigh() override { ++soundHolds; }

        float takeSoundTriggerPeak (int slot) override
        {
            const auto found = soundPeaks.find (slot);
            return found != soundPeaks.end() ? std::exchange (found->second, 0.0f) : 0.0f;
        }

        std::size_t takeSoundsHeard (std::vector<audio::SoundHeard>& out) override
        {
            out = std::exchange (soundsQueued, {});
            return out.size();
        }

        std::map<int, SoundSet> soundSets;
        std::vector<audio::SoundHeard> soundsQueued;
        std::map<int, float> soundPeaks;
        int soundHolds = 0;
    };

    struct Rig
    {
        explicit Rig (int trackCount = 8)
        {
            audio.tracks = trackCount;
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

            listId = document.createList ("Sound").id;

            /*  A virtual panel of eight fader strips: the redundancy path, and a
                surface that needs no port. */
            std::vector<std::string> made;
            REQUIRE (document.createSurface ("virtual", "Panel", {}, {}, made).ok);
            strips = made;
            REQUIRE (strips.size() == 8u);

            bankA = group ("Bank A", 0, 4);
            bankB = group ("Bank B", 1, 2);
            after = document.createCue (listId, 2, "memo", "After").id;

            /*  A script presses GO here, as fast as the ticks come; a show that
                says nothing refuses a GO inside half a second (2026-09-28). */
            set ("/godot/list/goDebounce", "0");
        }

        std::string group (const std::string& name, int index, int members)
        {
            const auto id = document.createCue (listId, index, "group", name).id;
            set ("/godot/cue/" + id + "/mode", "sampler");

            for (int i = 0; i < members; ++i)
            {
                const auto member = document.createCue (id, i, "media", name + " " + std::to_string (i)).id;
                set ("/godot/cue/" + member + "/file", "clip" + std::to_string (i) + ".wav");
                membersOf[id].push_back (member);
            }

            return id;
        }

        void set (const std::string& address, const std::string& text)
        {
            REQUIRE_MESSAGE (document.setAttribute (address, text).ok, address << " = " << text);
        }

        Engine::TickResult tickOnce()
        {
            runner.beforeTick (engine, tick);
            return engine.processTick (tick++);
        }

        Engine::TickResult send (const std::string& name, std::vector<osc::Value> args = {},
                                 const std::string& from = "cli")
        {
            REQUIRE (engine.submit (from, name, std::move (args)));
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

        /** The newest unfinished run of a cue, or null. */
        const cue::Run* liveRunOf (const std::string& cueId) const
        {
            const cue::Run* newest = nullptr;

            for (const auto& run : runs.all())
                if (run.cue == cueId && ! run.isFinished())
                    newest = runs.find (run.id);

            return newest;
        }

        std::size_t runsOf (const std::string& cueId) const
        {
            return static_cast<std::size_t> (std::count_if (runs.all().begin(), runs.all().end(),
                                                            [&cueId] (const cue::Run& run)
                                                            { return run.cue == cueId; }));
        }

        /*  GO on a bank, from standby, and let its arms land: the state every
            case below starts from. */
        void arm (const std::string& groupId)
        {
            REQUIRE (document.setAttribute (cue::standbyAddressOf (listId), groupId).ok);
            tickOnce();
            send ("go");

            const auto& members = membersOf[groupId];
            REQUIRE (tickUntil ([this, &members]
                                {
                                    return std::all_of (members.begin(), members.end(),
                                                        [this] (const std::string& m)
                                                        { return liveRunOf (m) != nullptr; });
                                }));

            audio.completeArms (engine);
            tickOnce();
            tickOnce();
        }

        /*  A pressed clip starts sounding: its arm has landed, its launch was
            placed, and the audio side says it is playing. */
        void sound (const std::string& cueId)
        {
            audio.completeArms (engine);
            REQUIRE (tickUntil ([this, &cueId]
                                {
                                    const auto* run = liveRunOf (cueId);
                                    return run != nullptr && run->state == cue::runState::playing;
                                }));
            audio.playing.insert (liveRunOf (cueId)->track);
            tickOnce();
        }

        /** And stops, on its own - the clip reached its end. */
        void silence (const std::string& cueId)
        {
            const auto* run = liveRunOf (cueId);
            REQUIRE (run != nullptr);
            audio.playing.erase (run->track);
            tickOnce();
        }

        bool holds (const cue::Run* run, const std::string& stripId) const
        {
            return run != nullptr
                     && std::find (run->claims.begin(), run->claims.end(), stripId) != run->claims.end();
        }

        std::string published (const std::string& address)
        {
            parameters.markStale();
            snapshot = parameters.publish (tick, state);
            return client::model::text (*snapshot, address);
        }

        FakePlayer audio;
        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::DcaTable dcas;
        tree::TouchTable touches;
        doc::IdRegistry runIds { doc::IdRegistry::withSeed (23) };
        cue::Focus focus;
        cue::Runner runner { document, runs, runIds, focus };
        tree::MountTable mounts;
        tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
        tree::EngineState state;
        std::shared_ptr<const tree::TreeSnapshot> snapshot;

        std::string listId;
        std::string bankA;
        std::string bankB;
        std::string after;
        std::vector<std::string> strips;
        std::map<std::string, std::vector<std::string>> membersOf;
        std::int64_t tick = 1;
    };
}

//==============================================================================
TEST_CASE ("sampler: GO arms every member onto a strip, and the pointer moves on")
{
    Rig rig;
    rig.arm (rig.bankA);

    const auto& members = rig.membersOf[rig.bankA];

    for (std::size_t i = 0; i < members.size(); ++i)
    {
        INFO ("member " << i);
        const auto* run = rig.liveRunOf (members[i]);

        REQUIRE (run != nullptr);
        CHECK (run->sampler);
        CHECK (run->strip == rig.strips[i]);
        CHECK (rig.holds (run, rig.strips[i]));
        CHECK (run->state == cue::runState::armed);
        CHECK_FALSE (run->launchRequested);
        CHECK (run->track >= 0);

        /*  THE FADER FLIES TO THE MEMBER'S INITIAL LEVEL and waits there for
            a touch (author, 2026-09-23): nought by default, the level the clip
            was written at. */
        CHECK (std::abs (run->trim) < 1.0e-9);
    }

    /*  The group runs; standby went to the next sibling and never inside. */
    REQUIRE (rig.liveRunOf (rig.bankA) != nullptr);
    CHECK (rig.liveRunOf (rig.bankA)->state == cue::runState::playing);
    CHECK (rig.document.getAttribute (cue::standbyAddressOf (rig.listId)).value_or ("") == rig.bankB);

    /*  NOTHING LAUNCHED ITSELF: a sampler's members wait for a hand. */
    for (int n = 0; n < 20; ++n)
        rig.tickOnce();

    CHECK (rig.audio.launched.empty());
}

TEST_CASE ("sampler: a member that finds no voice waits for one, and takes the next that frees")
{
    Rig rig { 2 };
    rig.arm (rig.bankA);

    const auto& members = rig.membersOf[rig.bankA];

    /*  TWO TRACKS, FOUR MEMBERS: the first two hold voices, the last two wait -
        pending, in words, and not failed. */
    const auto* third = rig.liveRunOf (members[2]);
    REQUIRE (third != nullptr);
    CHECK (third->track < 0);
    CHECK (third->state == cue::runState::armed);
    CHECK (std::find (third->pending.begin(), third->pending.end(), "voice") != third->pending.end());
    CHECK (rig.published ("/godot/slot/" + rig.strips[2] + "/word") == "pending");

    /*  AND THE RUNNING PANE SAYS WHY NOTHING WILL SOUND, and what number to
        raise (author, 2026-09-25: "Sampler show 'on 2 - pending voice' No
        sound" - on a show of one track). */
    rig.set ("/godot/audio/tracks", "2");
    rig.published ("/godot/audio/tracks");

    std::string said;

    for (const auto& row : client::model::readRuns (*rig.snapshot))
        if (row.id == third->id)
            said = row.samplerWords;

    CHECK (said == "on 3 \xc2\xb7 no free track \xc2\xb7 the show has 2");

    /*  A clip plays and ends; its track frees, and the member that was waiting
        takes it before the finished member is armed again. */
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    rig.sound (members[0]);
    rig.silence (members[0]);

    REQUIRE (rig.tickUntil ([&rig, &members]
                            {
                                const auto* waiting = rig.liveRunOf (members[2]);
                                return waiting != nullptr && waiting->track >= 0;
                            }));

    CHECK (rig.liveRunOf (members[2])->pending.empty());
}

TEST_CASE ("sampler: a press launches the clip on its strip, at the level its velocity asks for")
{
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    rig.set ("/godot/cue/" + members[1] + "/velocity", "true");
    rig.set ("/godot/cue/" + members[1] + "/velocityFloor", "-40");
    rig.arm (rig.bankA);

    /*  NO VELOCITY MAPPING: a press on a parked fader strip comes up to unity. */
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]), osc::Value::int32 (100) });
    const auto* first = rig.liveRunOf (members[0]);
    CHECK (first->launchRequested);
    CHECK (std::abs (first->trim) < 1.0e-9);

    /*  VELOCITY ON: 64 is half way from the floor to unity, in dB. */
    rig.send ("strip.press", { osc::Value::string (rig.strips[1]), osc::Value::int32 (64) });
    const auto* second = rig.liveRunOf (members[1]);
    CHECK (second->launchRequested);
    CHECK (std::abs (second->trim - (-40.0 + 40.0 * 63.0 / 126.0)) < 1.0e-9);

    /*  A velocity out of range is refused; a strip with nothing on it is not a
        mistake. */
    CHECK (rig.send ("strip.press", { osc::Value::string (rig.strips[2]), osc::Value::int32 (200) })
             .rejected == 1);
    CHECK (rig.send ("strip.press", { osc::Value::string (rig.strips[7]) }).applied == 1);

    /*  And the press is a step, letter p, which the live recorder keeps. */
    CHECK (rig.published ("/godot/list/" + rig.listId + "/history").find (":p") != std::string::npos);
}

TEST_CASE ("sampler: a strip's run says how loud it left its track, after the fader, and nothing once it ends")
{
    /*  The author, 2026-09-25: "On the sampler fader displays of the D700 can
        we have a post fader level meter too?" The output stage's peak is
        taken once a tick, so each tick reads its own. */
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    rig.arm (rig.bankA);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]), osc::Value::int32 (100) });
    rig.sound (members[0]);

    const auto* run = rig.liveRunOf (members[0]);
    REQUIRE (run != nullptr);
    const auto runId = run->id;
    const auto track = run->track;

    //  Half of full scale left the track in a tick: -6 dB, published to a tenth.
    rig.audio.peaks[track] = 0.5f;
    rig.tickOnce();
    CHECK (rig.runs.find (runId)->meter == doctest::Approx (-6.0206).epsilon (1e-3));
    CHECK (std::stod (rig.published ("/godot/run/" + runId + "/meter")) == doctest::Approx (-6.0));

    //  Taken and not kept: a tick with nothing out of it is silence again.
    rig.tickOnce();
    CHECK (rig.runs.find (runId)->meter == doctest::Approx (cue::Run::silentDb));

    //  And a run that has ended is silent, whatever was taken last.
    rig.audio.peaks[track] = 0.9f;
    rig.silence (members[0]);

    REQUIRE (rig.tickUntil ([&rig, &runId]
                            {
                                const auto* ended = rig.runs.find (runId);
                                return ended != nullptr && ended->isFinished();
                            }));

    rig.tickOnce();
    CHECK (rig.runs.find (runId)->meter == doctest::Approx (cue::Run::silentDb));
}

TEST_CASE ("sampler: a soloed clip holds its bank - the other strips start nothing until it stops")
{
    /*  The author, 2026-09-25: "The solo switch could be engaged on a track
        to prevent other faders in the bank to trigger ... turned off once the
        sample has finished playing or is stopped." */
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    rig.arm (rig.bankA);

    const auto* first = rig.liveRunOf (members[0]);
    REQUIRE (first != nullptr);
    const auto soloed = first->id;

    //  A TOGGLE, and the value it came to is what is applied: on, off, on again.
    CHECK (rig.send ("run.solo", { osc::Value::string (soloed) }).applied == 1);
    CHECK (rig.runs.find (soloed)->solo);
    CHECK (rig.send ("run.solo", { osc::Value::string (soloed) }).applied == 1);
    CHECK_FALSE (rig.runs.find (soloed)->solo);
    rig.send ("run.solo", { osc::Value::string (soloed), osc::Value::boolean (true) });
    CHECK (rig.runs.find (soloed)->solo);
    CHECK (rig.published ("/godot/run/" + soloed + "/solo") == "true");

    //  ANOTHER STRIP OF THE BANK starts nothing: the press is applied and launches nothing.
    CHECK (rig.send ("strip.press", { osc::Value::string (rig.strips[1]), osc::Value::int32 (100) })
             .applied == 1);
    CHECK_FALSE (rig.liveRunOf (members[1])->launchRequested);

    //  Nor a member fired by name, which is a press on its strip.
    rig.send ("cue.fire", { osc::Value::string (members[2]) });
    CHECK_FALSE (rig.liveRunOf (members[2])->launchRequested);

    //  THE SOLOED STRIP ITSELF starts, and keeps its solo while it sounds.
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]), osc::Value::int32 (100) });
    rig.sound (members[0]);
    CHECK (rig.runs.find (soloed)->solo);

    //  IT LETS GO WHEN THE CLIP STOPS, and the bank is free again.
    rig.silence (members[0]);
    REQUIRE (rig.tickUntil ([&rig, &soloed] { return ! rig.runs.find (soloed)->solo; }));

    rig.send ("strip.press", { osc::Value::string (rig.strips[1]), osc::Value::int32 (100) });
    CHECK (rig.liveRunOf (members[1])->launchRequested);

    //  A clip that has stopped takes no solo, and a run that is no sampler clip is refused one.
    CHECK (rig.send ("run.solo", { osc::Value::string (soloed), osc::Value::boolean (true) }).rejected == 0);
    CHECK_FALSE (rig.runs.find (soloed)->solo);

    const auto* bank = rig.runs.find (rig.liveRunOf (members[1])->parent);
    REQUIRE (bank != nullptr);
    CHECK (rig.send ("run.solo", { osc::Value::string (bank->id) }).rejected == 1);
}

TEST_CASE ("sampler: a second press does what the clip says it does")
{
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    rig.set ("/godot/cue/" + members[1] + "/secondPress", "noop");
    rig.set ("/godot/cue/" + members[2] + "/secondPress", "stop");
    rig.arm (rig.bankA);

    for (int i = 0; i < 3; ++i)
    {
        rig.send ("strip.press", { osc::Value::string (rig.strips[static_cast<std::size_t> (i)]) });
        rig.sound (members[static_cast<std::size_t> (i)]);
    }

    const auto restartRun = rig.liveRunOf (members[0])->id;
    const auto stopsBefore = rig.audio.stopped.size();

    /*  restart, the default: the same run, taken from the top. */
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    CHECK (rig.liveRunOf (members[0])->id == restartRun);
    CHECK (rig.audio.stopped.size() == stopsBefore + 1);

    /*  noop: nothing. */
    rig.send ("strip.press", { osc::Value::string (rig.strips[1]) });
    CHECK (rig.liveRunOf (members[1])->state == cue::runState::playing);

    /*  stop: the release fade, and the clip goes. */
    rig.send ("strip.press", { osc::Value::string (rig.strips[2]) });
    CHECK (rig.liveRunOf (members[2])->state == cue::runState::stopping);
}

TEST_CASE ("sampler: a hold clip stops when it is let go, and is armed again for the next press")
{
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    rig.set ("/godot/cue/" + members[0] + "/release", "hold");
    rig.arm (rig.bankA);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "window");
    rig.sound (members[0]);

    const auto* held = rig.liveRunOf (members[0]);
    const auto heldId = held->id;
    CHECK (held->held);
    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/word") == "held");

    /*  ANOTHER HAND CANNOT PRESS IT OR LET IT GO while it is held (PRD §3.27). */
    rig.send ("strip.release", { osc::Value::string (rig.strips[0]) }, "surface:OTHER");
    CHECK (rig.liveRunOf (members[0])->held);

    /*  The hand that pressed it lets go: a short fade, then the stop. */
    rig.send ("strip.release", { osc::Value::string (rig.strips[0]) }, "window");
    CHECK (rig.runs.find (heldId)->state == cue::runState::stopping);

    REQUIRE (rig.tickUntil ([&rig, &heldId] { return rig.runs.find (heldId)->isFinished(); }));

    /*  AND THE MEMBER IS BACK ON ITS STRIP, a fresh run at its initial level:
        a clip plays any number of times. */
    REQUIRE (rig.tickUntil ([&rig, &members, &heldId]
                            {
                                const auto* again = rig.liveRunOf (members[0]);
                                return again != nullptr && again->id != heldId;
                            }));

    const auto* again = rig.liveRunOf (members[0]);
    CHECK (rig.holds (again, rig.strips[0]));
    CHECK (std::abs (again->trim) < 1.0e-9);
    CHECK_FALSE (again->held);
}

TEST_CASE ("sampler: a pad let go before its clip sounded leaves the fader up, and starts nothing")
{
    /*  FOUND RECORDING THE FIXTURE, under the lift-start rule since replaced:
        a pad let go before the launch was placed left the member armed with
        its trim up, and the next tick read that as a fader lifted from the
        bottom and started the clip nobody was pressing. A touch starts a clip
        now, and the case stays: nothing but a hand landing on the fader starts
        a member that a released press left armed. */
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    rig.set ("/godot/cue/" + members[0] + "/release", "hold");
    rig.arm (rig.bankA);

    REQUIRE (rig.engine.submit ("window", "strip.press", { osc::Value::string (rig.strips[0]) }));
    REQUIRE (rig.engine.submit ("window", "strip.release", { osc::Value::string (rig.strips[0]) }));
    rig.tickOnce();

    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    const auto* run = rig.liveRunOf (members[0]);
    REQUIRE (run != nullptr);
    CHECK (run->state == cue::runState::armed);
    CHECK_FALSE (run->launchRequested);
    CHECK (std::abs (run->trim) < 1.0e-9);
    CHECK (rig.audio.launched.empty());
}

TEST_CASE ("sampler: a bank that takes over the whole desk closes the other, and a sounding clip finishes first")
{
    Rig rig;
    const auto& a = rig.membersOf[rig.bankA];
    const auto& b = rig.membersOf[rig.bankB];
    rig.set ("/godot/cue/" + rig.bankB + "/takeover", "group");

    rig.arm (rig.bankA);
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    rig.sound (a[0]);

    const auto playingId = rig.liveRunOf (a[0])->id;
    const auto idleId = rig.liveRunOf (a[1])->id;

    rig.arm (rig.bankB);

    /*  CLOSED, NOT KILLED: the idle member is ended and its strip goes to the
        new bank at once; the sounding clip plays on, and the new member on its
        strip waits for it - pending, in words. */
    REQUIRE (rig.tickUntil ([&rig, &idleId] { return rig.runs.find (idleId)->isFinished(); }));
    CHECK (rig.runs.find (playingId)->state == cue::runState::playing);
    CHECK (rig.liveRunOf (rig.bankA)->closing);
    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/word") == "closing");

    REQUIRE (rig.tickUntil ([&rig, &b] { return rig.holds (rig.liveRunOf (b[1]), rig.strips[1]); }));

    const auto* waiting = rig.liveRunOf (b[0]);
    REQUIRE (waiting != nullptr);
    CHECK_FALSE (rig.holds (waiting, rig.strips[0]));

    /*  The clip ends on its own; the strip hands over; Bank A, with nothing left
        sounding, completes. */
    rig.silence (a[0]);
    REQUIRE (rig.tickUntil ([&rig, &b] { return rig.holds (rig.liveRunOf (b[0]), rig.strips[0]); }));
    REQUIRE (rig.tickUntil ([&rig] { return rig.liveRunOf (rig.bankA) == nullptr; }));
}

TEST_CASE ("sampler: a bank on a running act's row is the bank made ready there, and takes over as it arms")
{
    /*  A BANK ON AN ACT'S ROW (2026-10-01, namespace draft §23.9, J2). The
        horizon makes it ready under the running act, and the GO on its row now
        adopts that block, which the act launches as it launches every member -
        through the door a prepared group nested in another comes in by. That
        door let the group out of its hold and did nothing more, so a bank that
        takes over the whole desk armed beside the bank it should have closed:
        its takeover must not depend on the road the GO took. */
    Rig rig;
    rig.arm (rig.bankA);
    const auto bankARun = rig.liveRunOf (rig.bankA)->id;
    const auto idlePad = rig.liveRunOf (rig.membersOf[rig.bankA][1])->id;

    const auto act = rig.document.createCue (rig.listId, 3, "group", "Act").id;
    const auto opening = rig.document.createCue (act, 0, "memo", "Opening").id;
    const auto bank = rig.document.createCue (act, 1, "group", "Bank C").id;
    rig.set ("/godot/cue/" + bank + "/mode", "sampler");
    rig.set ("/godot/cue/" + bank + "/takeover", "group");
    const auto pad = rig.document.createCue (bank, 0, "media", "Bank C 0").id;
    rig.set ("/godot/cue/" + pad + "/file", "clip0.wav");

    //  Into the act on its opening line; the walk stands on the bank's row, made ready under the act.
    REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), opening).ok);
    rig.tickOnce();
    rig.send ("go");
    REQUIRE (rig.document.getAttribute (cue::standbyAddressOf (rig.listId)).value_or ("") == bank);
    REQUIRE (rig.tickUntil ([&rig, &bank] { return rig.runs.preparedRunOf (bank) != nullptr; }));

    const auto block = rig.runs.preparedRunOf (bank)->id;
    REQUIRE (rig.liveRunOf (act) != nullptr);
    REQUIRE (rig.runs.find (block)->parent == rig.liveRunOf (act)->id);

    rig.send ("go");                                            // the bank's row
    REQUIRE (rig.tickUntil ([&rig, &pad] { return rig.liveRunOf (pad) != nullptr; }));

    //  The bank the horizon made ready, and it closed the other as it armed.
    REQUIRE (rig.liveRunOf (bank) != nullptr);
    CHECK (rig.liveRunOf (bank)->id == block);
    CHECK (rig.runsOf (bank) == 1u);
    CHECK (rig.runs.find (bankARun)->closing);

    //  So Bank A, closing, ends a pad nobody is playing - a close, not a kill of what sounds.
    CHECK (rig.tickUntil ([&rig, &idlePad] { return rig.runs.find (idlePad)->isFinished(); }));
}

TEST_CASE ("sampler: a bank that is the first row of an act nobody has entered takes over when the GO on its row enters the act")
{
    /*  THE OTHER ROAD INTO THE THIRD DOOR (2026-10-01, namespace draft §23.9,
        IB and IC): the GO on the bank's row enters the act, adopting the act's
        block, and the bank's block - adopted by the same GO - is launched by the
        act when its members begin. With a line in the act's header those begin
        a few ticks later, and the bank's block, left marked for them, was given
        back by the pointer the GO had moved on: the act then launched a revoked
        run, and the bank never armed. */
    for (const auto withHeader : { false, true })
    {
        INFO (std::string (withHeader ? "a line in the act's header" : "nothing in the act's header"));
        Rig rig;
        rig.arm (rig.bankA);
        const auto bankARun = rig.liveRunOf (rig.bankA)->id;
        const auto idlePad = rig.liveRunOf (rig.membersOf[rig.bankA][1])->id;

        const auto act = rig.document.createCue (rig.listId, 3, "group", "Act").id;

        if (withHeader)
        {
            const auto header = rig.document.createRole (act, "header");
            REQUIRE (header.ok);
            rig.document.createCue (header.id, 0, "memo", "House to half");
        }

        const auto bank = rig.document.createCue (act, 0, "group", "Bank C").id;
        rig.set ("/godot/cue/" + bank + "/mode", "sampler");
        rig.set ("/godot/cue/" + bank + "/takeover", "group");
        const auto pad = rig.document.createCue (bank, 0, "media", "Bank C 0").id;
        rig.set ("/godot/cue/" + pad + "/file", "clip0.wav");
        const auto later = rig.document.createCue (act, 1, "memo", "Later").id;

        REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), bank).ok);
        rig.tickOnce();
        REQUIRE (rig.tickUntil ([&rig, &bank] { return rig.runs.preparedRunOf (bank) != nullptr; }));

        const auto block = rig.runs.preparedRunOf (bank)->id;
        REQUIRE (rig.runs.preparedRunOf (act) != nullptr);
        REQUIRE (rig.runs.find (block)->parent == rig.runs.preparedRunOf (act)->id);

        rig.send ("go");                                        // the bank's row, entering the act
        REQUIRE (rig.document.getAttribute (cue::standbyAddressOf (rig.listId)).value_or ("") == later);

        CHECK (rig.tickUntil ([&rig, &pad] { return rig.liveRunOf (pad) != nullptr; }));

        REQUIRE (rig.liveRunOf (bank) != nullptr);
        CHECK (rig.liveRunOf (bank)->id == block);
        CHECK (rig.runs.find (block)->warning != cue::runWarning::revoked);
        CHECK (rig.runsOf (bank) == 1u);
        CHECK (rig.runs.find (bankARun)->closing);
        CHECK (rig.tickUntil ([&rig, &idlePad] { return rig.runs.find (idlePad)->isFinished(); }));
    }
}

TEST_CASE ("sampler: a bank made ready inside an act nobody has entered closes nothing before a GO")
{
    /*  A HEADER THE HORIZON TAKES AHEAD (2026-10-01, namespace draft §23.9,
        IE): a bed in the act's header puts the act's block in its preparing
        phase, which launched every child of the block that was not a sound -
        the bank's own block among them, let out of its hold with no GO pressed,
        and since IB taking over as it was: the other bank closed, its idle pad
        ended, by a pointer resting on a row. */
    Rig rig;
    rig.arm (rig.bankA);
    const auto bankARun = rig.liveRunOf (rig.bankA)->id;
    const auto idlePad = rig.liveRunOf (rig.membersOf[rig.bankA][1])->id;

    const auto act = rig.document.createCue (rig.listId, 3, "group", "Act").id;
    const auto header = rig.document.createRole (act, "header");
    REQUIRE (header.ok);
    const auto bed = rig.document.createCue (header.id, 0, "media", "Bed").id;
    rig.set ("/godot/cue/" + bed + "/file", "clip3.wav");

    const auto bank = rig.document.createCue (act, 0, "group", "Bank C").id;
    rig.set ("/godot/cue/" + bank + "/mode", "sampler");
    rig.set ("/godot/cue/" + bank + "/takeover", "group");
    const auto pad = rig.document.createCue (bank, 0, "media", "Bank C 0").id;
    rig.set ("/godot/cue/" + pad + "/file", "clip0.wav");

    REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), bank).ok);
    rig.tickOnce();
    REQUIRE (rig.tickUntil ([&rig, &bank, &bed] { return rig.runs.preparedRunOf (bank) != nullptr
                                                          && rig.liveRunOf (bed) != nullptr; }));

    const auto block = rig.runs.preparedRunOf (bank)->id;

    for (int n = 0; n < 20; ++n)
        rig.tickOnce();

    CHECK (rig.runs.find (block)->state == cue::runState::preparing);
    CHECK (rig.runs.liveRunOf (bank) == nullptr);
    CHECK (rig.liveRunOf (pad) == nullptr);
    CHECK_FALSE (rig.runs.find (bankARun)->closing);
    CHECK_FALSE (rig.runs.find (idlePad)->isFinished());
}

TEST_CASE ("sampler: strip takeover takes the strips it lands on and nothing else")
{
    Rig rig;
    const auto& a = rig.membersOf[rig.bankA];
    const auto& b = rig.membersOf[rig.bankB];
    rig.set ("/godot/cue/" + rig.bankB + "/takeover", "strip");

    rig.arm (rig.bankA);
    rig.arm (rig.bankB);

    /*  Bank B's two members land on strips one and two; Bank A keeps three and
        four, and re-arms nothing on the two it lost. */
    REQUIRE (rig.tickUntil ([&rig, &b]
                            {
                                return rig.holds (rig.liveRunOf (b[0]), rig.strips[0])
                                         && rig.holds (rig.liveRunOf (b[1]), rig.strips[1]);
                            }));

    CHECK (rig.holds (rig.liveRunOf (a[2]), rig.strips[2]));
    CHECK (rig.holds (rig.liveRunOf (a[3]), rig.strips[3]));
    CHECK (rig.liveRunOf (a[0]) == nullptr);
    CHECK (rig.liveRunOf (a[1]) == nullptr);
    CHECK_FALSE (rig.liveRunOf (rig.bankA)->closing);

    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    CHECK (rig.liveRunOf (a[0]) == nullptr);

    /*  REFRESH: GO on Bank A again claims its lost strips back, in its own
        mode (group, the default) - which closes Bank B. */
    REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), rig.bankA).ok);
    rig.tickOnce();
    rig.send ("go");

    REQUIRE (rig.tickUntil ([&rig, &a]
                            {
                                return rig.holds (rig.liveRunOf (a[0]), rig.strips[0])
                                         && rig.holds (rig.liveRunOf (a[1]), rig.strips[1]);
                            }));

    REQUIRE (rig.tickUntil ([&rig] { return rig.liveRunOf (rig.bankB) == nullptr; }));
}

TEST_CASE ("sampler: a touch starts the clip where its fader waits, and let go at the bottom stops a hold clip")
{
    /*  THE AUTHOR'S RULE OF 2026-09-23: a sample has an initial level, its
        fader flies there when it is armed and waits, and a hand landing on the
        fader starts it - at wherever the fader is by then. */
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    rig.set ("/godot/cue/" + members[0] + "/release", "hold");
    rig.set ("/godot/cue/" + members[0] + "/initialLevel", "-12");
    rig.set ("/godot/cue/" + members[1] + "/release", "playOut");
    rig.arm (rig.bankA);

    const auto trimOf = [&rig, &members] (std::size_t i)
    {
        return "/godot/run/" + rig.liveRunOf (members[i])->id + "/trim";
    };

    const auto at = [&rig, &members] (std::size_t i, double decibels)
    {
        return std::abs (rig.liveRunOf (members[i])->trim - decibels) < 1.0e-9;
    };

    //  IT WAITS AT ITS INITIAL LEVEL, and nothing sounds.
    CHECK (at (0, -12.0));
    CHECK_FALSE (rig.liveRunOf (members[0])->launchRequested);

    /*  A MOVE WITH NO HAND ON IT is a level set in advance - the page, or a
        script - and starts nothing. */
    const auto hold = trimOf (0);
    rig.send ("node.set", { osc::Value::string (hold), osc::Value::float64 (-9.0) }, "window");
    rig.tickOnce();
    rig.tickOnce();
    CHECK_FALSE (rig.liveRunOf (members[0])->launchRequested);
    CHECK (at (0, -9.0));

    /*  A HAND LANDS: touch-start, at the level the fader is at - not lifted,
        not moved, because the motor cannot move under the hand. */
    rig.send ("node.touch", { osc::Value::string (hold) }, "surface:DESK");
    rig.tickOnce();

    CHECK (rig.liveRunOf (members[0])->launchRequested);
    CHECK (at (0, -9.0));

    rig.sound (members[0]);

    /*  A DIP TO THE BOTTOM WHILE TOUCHED IS A RIDE, not a release. */
    rig.send ("node.set", { osc::Value::string (hold), osc::Value::float64 (-120.0) }, "surface:DESK");
    rig.tickOnce();
    CHECK (rig.liveRunOf (members[0])->state == cue::runState::playing);

    /*  LET GO AT THE BOTTOM: fader-stop. */
    const auto stoppingId = rig.liveRunOf (members[0])->id;
    rig.send ("node.release", { osc::Value::string (hold) }, "surface:DESK");
    rig.tickOnce();
    CHECK (rig.runs.find (stoppingId)->state == cue::runState::stopping);

    /*  A PLAY-OUT CLIP, touched, starts at its initial level - nought here -
        and taken to the bottom and let go it is muted, not stopped. */
    const auto playOut = trimOf (1);
    rig.send ("node.touch", { osc::Value::string (playOut) }, "surface:DESK");
    rig.tickOnce();
    CHECK (rig.liveRunOf (members[1])->launchRequested);
    CHECK (at (1, 0.0));

    rig.sound (members[1]);
    const auto playingId = rig.liveRunOf (members[1])->id;

    rig.send ("node.set", { osc::Value::string (playOut), osc::Value::float64 (-120.0) }, "surface:DESK");
    rig.send ("node.release", { osc::Value::string (playOut) }, "surface:DESK");
    rig.tickOnce();
    rig.tickOnce();
    CHECK (rig.liveRunOf (members[1])->state == cue::runState::playing);

    /*  AND A HAND ON A CLIP ALREADY PLAYING IS A RIDE: touching the fader to
        bring the level back up restarts nothing, whatever its second press
        would do. */
    const auto launchesBefore = rig.audio.launched.size();
    rig.send ("node.touch", { osc::Value::string (playOut) }, "surface:DESK");
    rig.send ("node.set", { osc::Value::string (playOut), osc::Value::float64 (-6.0) }, "surface:DESK");
    rig.tickOnce();
    rig.tickOnce();

    CHECK (rig.liveRunOf (members[1])->id == playingId);
    CHECK (rig.liveRunOf (members[1])->state == cue::runState::playing);
    CHECK (rig.audio.launched.size() == launchesBefore);
    CHECK (at (1, -6.0));
}

TEST_CASE ("sampler: one touch starts one clip, and a hand resting through a re-arm starts nothing")
{
    /*  THE CLIP ENDS UNDER A HAND THAT STAYS DOWN, and the member is armed
        again as a new run. The hand holds the old run's node - the panel keeps
        its grab for the whole ride, and a surface lets go at the handover
        rather than touching the new one - so nothing starts the new run until
        the hand leaves and lands again. */
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    rig.arm (rig.bankA);

    const auto first = "/godot/run/" + rig.liveRunOf (members[0])->id + "/trim";
    const auto firstId = rig.liveRunOf (members[0])->id;

    rig.send ("node.touch", { osc::Value::string (first) }, "window");
    rig.tickOnce();
    REQUIRE (rig.liveRunOf (members[0])->launchRequested);

    rig.sound (members[0]);
    rig.silence (members[0]);

    REQUIRE (rig.tickUntil ([&rig, &members, &firstId]
                            {
                                const auto* again = rig.liveRunOf (members[0]);
                                return again != nullptr && again->id != firstId;
                            }));

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    CHECK_FALSE (rig.liveRunOf (members[0])->launchRequested);
    CHECK (rig.liveRunOf (members[0])->state == cue::runState::armed);

    //  The hand leaves, and lands on the new run's fader: that is a start.
    rig.send ("node.release", { osc::Value::string (first) }, "window");

    const auto second = "/godot/run/" + rig.liveRunOf (members[0])->id + "/trim";
    rig.send ("node.touch", { osc::Value::string (second) }, "window");
    rig.tickOnce();
    CHECK (rig.liveRunOf (members[0])->launchRequested);

    /*  THE DWELL IS NOUGHT (author, 2026-09-23: a touch starts the clip), so a
        touch counts on the tick it is seen. The number is there for the bench
        - the D700's stray touches - and this pins what it is today. */
    CHECK (cue::Runner::FaderEdge::touchDwellTicks == 0);
}

TEST_CASE ("sampler: a press on a fader somebody pulled down plays at the initial level, and a pad starts there")
{
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    rig.set ("/godot/cue/" + members[0] + "/initialLevel", "-6");
    rig.set ("/godot/cue/" + members[1] + "/initialLevel", "-120");
    rig.arm (rig.bankA);

    const auto trimOf = [&rig, &members] (std::size_t i)
    {
        return "/godot/run/" + rig.liveRunOf (members[i])->id + "/trim";
    };

    /*  PULLED TO THE BOTTOM WITH NO HAND ON IT, then pressed from a pad or an
        encoder: a press is a request to hear it, so it plays at the member's
        initial level... */
    rig.send ("node.set", { osc::Value::string (trimOf (0)), osc::Value::float64 (-120.0) }, "window");
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "window");
    CHECK (rig.liveRunOf (members[0])->launchRequested);
    CHECK (std::abs (rig.liveRunOf (members[0])->trim - (-6.0)) < 1.0e-9);

    //  ...or at unity, when the initial level is the bottom too.
    CHECK (rig.liveRunOf (members[1])->trim <= -119.0);
    rig.send ("strip.press", { osc::Value::string (rig.strips[1]) }, "window");
    CHECK (std::abs (rig.liveRunOf (members[1])->trim) < 1.0e-9);
}

TEST_CASE ("sampler: a pad's clip starts at its initial level too")
{
    /*  THE SAME PANEL MADE A PAD CONTROLLER: its strips become gates, and a
        member armed on a pad starts at its initial level as one on a fader
        does - a press without velocity plays it there. */
    Rig rig;
    const auto panel = rig.document.findById (rig.strips[0]).getParent()[juce::Identifier ("id")]
                          .toString().toStdString();
    rig.set ("/godot/surface/" + panel + "/profile", "midiPads");

    const auto& members = rig.membersOf[rig.bankA];
    rig.set ("/godot/cue/" + members[0] + "/initialLevel", "-3");
    rig.arm (rig.bankA);

    CHECK (std::abs (rig.liveRunOf (members[0])->trim - (-3.0)) < 1.0e-9);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "surface:PADS");
    CHECK (rig.liveRunOf (members[0])->launchRequested);
    CHECK (std::abs (rig.liveRunOf (members[0])->trim - (-3.0)) < 1.0e-9);

    //  And a pad is never touch-started: a touch on its node is only a ride.
    const auto trim = "/godot/run/" + rig.liveRunOf (members[1])->id + "/trim";
    rig.send ("node.touch", { osc::Value::string (trim) }, "surface:PADS");
    rig.tickOnce();
    CHECK_FALSE (rig.liveRunOf (members[1])->launchRequested);
}

TEST_CASE ("sampler: a clip's level lane rides under its strip's fader, each its own term")
{
    /*  THE AUTHOR'S "SAMPLES" (namespace draft §20.1, decision CX): a sampler
        member is a media cue, so it has a lane like any other, and the lane is
        a term of its level beside the hand's trim - the fader moves the trim
        and not the lane, the lane moves neither. This rig's clock stands at
        nought, so the lane is read where the clip starts. */
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    rig.set ("/godot/cue/" + members[0] + "/initialLevel", "-6");
    rig.set ("/godot/cue/" + members[0] + "/levelLane", "0 -10 4 -30");
    rig.arm (rig.bankA);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "window");
    rig.sound (members[0]);

    const auto* run = rig.liveRunOf (members[0]);
    REQUIRE (run != nullptr);

    CHECK (std::abs (run->trim - (-6.0)) < 1.0e-9);
    CHECK (std::abs (run->laneDb - (-10.0)) < 1.0e-9);
    CHECK (std::abs (run->level - (-16.0)) < 1.0e-9);

    //  The hand on the fader moves its own term, and the lane stays where it was drawn.
    const auto trim = "/godot/run/" + run->id + "/trim";
    rig.send ("node.set", { osc::Value::string (trim), osc::Value::float64 (-3.0) }, "window");
    rig.tickOnce();

    run = rig.liveRunOf (members[0]);
    REQUIRE (run != nullptr);
    CHECK (std::abs (run->laneDb - (-10.0)) < 1.0e-9);
    CHECK (std::abs (run->level - (-13.0)) < 1.0e-9);
}

TEST_CASE ("sampler: a sequence that plays itself arms a bank and goes on, and lasts until the bank is stopped")
{
    /*  A SAMPLER GROUP IS A WINDOW ON THE SIDE OF THE CUES (author,
        2026-09-23): its clips can be played at any moment, and the cue list
        goes on until the bank is stopped. At the top of a list that was always
        so - GO arms it and the pointer moves past. Inside an automatic
        sequence it was not: the sequence waited for its member to finish, and
        a bank only finishes when somebody stops it. */
    Rig rig;

    const auto scene = rig.document.createCue (rig.listId, 3, "group", "Scene").id;
    rig.set ("/godot/cue/" + scene + "/mode", "sequence");
    rig.set ("/godot/cue/" + scene + "/advance", "auto");

    const auto before = rig.document.createCue (scene, 0, "memo", "Before").id;
    const auto pads = rig.document.createCue (scene, 1, "group", "Pads").id;
    rig.set ("/godot/cue/" + pads + "/mode", "sampler");
    const auto clip = rig.document.createCue (pads, 0, "media", "Clip").id;
    rig.set ("/godot/cue/" + clip + "/file", "clip.wav");
    const auto later = rig.document.createCue (scene, 2, "memo", "Later").id;

    REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), scene).ok);
    rig.tickOnce();
    rig.send ("go");

    //  THE BANK IS ARMED, AND THE SEQUENCE WENT ON PAST IT.
    REQUIRE (rig.tickUntil ([&rig, &later] { return rig.runsOf (later) > 0; }));
    REQUIRE (rig.tickUntil ([&rig, &later]
                            {
                                for (const auto& run : rig.runs.all())
                                    if (run.cue == later && run.isFinished())
                                        return true;

                                return false;
                            }));

    CHECK (rig.runsOf (before) == 1u);
    REQUIRE (rig.liveRunOf (pads) != nullptr);
    CHECK (rig.liveRunOf (pads)->state == cue::runState::playing);
    REQUIRE (rig.liveRunOf (clip) != nullptr);
    CHECK (rig.holds (rig.liveRunOf (clip), rig.strips[0]));

    //  AND THE SCENE LASTS AS LONG AS ITS PADS: nothing left to play, and not over.
    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    REQUIRE (rig.liveRunOf (scene) != nullptr);
    CHECK_FALSE (rig.liveRunOf (scene)->isFinished());

    //  STOPPED, THE BANK ENDS - and with it the scene.
    const auto sceneId = rig.liveRunOf (scene)->id;
    rig.send ("run.stop", { osc::Value::string (rig.liveRunOf (pads)->id) });

    REQUIRE (rig.tickUntil ([&rig, &sceneId] { return rig.runs.find (sceneId)->isFinished(); }));
    CHECK (rig.liveRunOf (pads) == nullptr);
}

TEST_CASE ("sampler: a member fired by name is a press on its strip, and without one it is refused")
{
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];

    /*  NOT ARMED: no strip under it, nowhere to play it from. */
    CHECK (rig.send ("cue.fire", { osc::Value::string (members[0]) }).rejected == 1);
    CHECK (rig.engine.lastError().find ("needs-strip") != std::string::npos);

    rig.arm (rig.bankA);

    CHECK (rig.send ("cue.fire", { osc::Value::string (members[0]) }).applied >= 1);
    CHECK (rig.liveRunOf (members[0])->launchRequested);
    CHECK (rig.runsOf (members[0]) == 1u);
}

TEST_CASE ("sampler: a member is not a place for the pointer, and parking on one lands on the group")
{
    /*  Refused `not-a-stop` until 2026-09-26, when the author asked for a cue
        the pointer cannot stand on to "move the pointer to the group instead
        of showing an error". The member is still not a stop - the walk never
        enters a bank - but the gesture lands on the bank that holds it. */
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    const auto standby = [&rig]
    {
        return rig.document.findById (rig.listId)["standby"].toString().toStdString();
    };

    CHECK (rig.send ("standby.set", { osc::Value::string (members[0]) }).applied >= 1);
    CHECK (standby() == rig.bankA);

    CHECK (rig.send ("standby.set", { osc::Value::string (rig.bankA) }).applied >= 1);
    CHECK (standby() == rig.bankA);

    /*  THE DOCUMENT'S OWN DOOR stays strict: a value written to the node is a
        value, and a door that stored a different one would be a lie. */
    CHECK (rig.send ("node.set", { osc::Value::string ("/godot/list/" + rig.listId + "/standby"),
                                   osc::Value::string (members[0]) }).rejected == 1);
    CHECK (rig.engine.lastError().find ("not-a-stop") != std::string::npos);
    CHECK (standby() == rig.bankA);
}

TEST_CASE ("sampler: a stop cue aimed at the bank disarms it, footer and all")
{
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];

    const auto stop = rig.document.createCue (rig.listId, 3, "transport", "Disarm").id;
    rig.set ("/godot/cue/" + stop + "/target", rig.bankA);

    rig.arm (rig.bankA);
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    rig.sound (members[0]);

    rig.send ("cue.fire", { osc::Value::string (stop) });

    REQUIRE (rig.tickUntil ([&rig] { return rig.liveRunOf (rig.bankA) == nullptr; }));

    for (const auto& member : members)
        CHECK (rig.liveRunOf (member) == nullptr);

    /*  AND NOTHING IS ARMED AGAIN: the strips are free. */
    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/word") == "free");
}

TEST_CASE ("sampler: each strip says what it rides, what it is doing and whose it is")
{
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];

    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/word") == "free");
    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/target").empty());

    rig.arm (rig.bankA);

    const auto* run = rig.liveRunOf (members[0]);
    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/word") == "armed");
    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/target")
             == "/godot/run/" + run->id + "/trim");
    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/cue") == members[0]);
    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/holder") == run->id);
    CHECK (rig.published ("/godot/run/" + run->id + "/strip") == rig.strips[0]);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/word") == "playing");

    /*  A DCA STRIP rides its DCA, and says so. */
    const auto band = rig.document.createDca ("Band").id;
    rig.set ("/godot/slot/" + rig.strips[7] + "/role", "dca");
    CHECK (rig.published ("/godot/slot/" + rig.strips[7] + "/word") == "unassigned");
    rig.set ("/godot/slot/" + rig.strips[7] + "/dca", band);
    CHECK (rig.published ("/godot/slot/" + rig.strips[7] + "/word") == "dca");
    CHECK (rig.published ("/godot/slot/" + rig.strips[7] + "/target") == "/godot/dca/" + band + "/trim");
}

//==============================================================================
/*  A MEMBER NAMES ITS STRIP (author, 2026-09-25: "I need to specify which
    track goes where"). The pin first; everybody else on what is left, in
    member order - the placement that was the whole rule until today. */
#include <wfg/client/model/Surfaces.h>

TEST_CASE ("sampler: a member names its strip, and the others fill what is left in order")
{
    Rig rig;
    const auto& a = rig.membersOf[rig.bankA];

    rig.set ("/godot/cue/" + a[2] + "/strip", rig.strips[0]);
    rig.arm (rig.bankA);

    CHECK (rig.holds (rig.liveRunOf (a[2]), rig.strips[0]));
    CHECK (rig.holds (rig.liveRunOf (a[0]), rig.strips[1]));
    CHECK (rig.holds (rig.liveRunOf (a[1]), rig.strips[2]));
    CHECK (rig.holds (rig.liveRunOf (a[3]), rig.strips[3]));

    //  And the tree says the same strips, so the menu cannot disagree with the arm.
    CHECK (rig.published ("/godot/cue/" + a[2] + "/stripNow") == rig.strips[0]);
    CHECK (rig.published ("/godot/cue/" + a[0] + "/stripNow") == rig.strips[1]);
    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/cue") == a[2]);

    /*  A PRESS ON THE PINNED STRIP PLAYS THE PINNED CLIP, which is the point
        of the pin: the hand goes to the fader somebody wrote down. */
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    CHECK (rig.liveRunOf (a[2])->launchRequested);
    CHECK_FALSE (rig.liveRunOf (a[0])->launchRequested);
}

TEST_CASE ("sampler: two members naming one strip - the first has it, the other is placed as if it named none")
{
    Rig rig;
    const auto& a = rig.membersOf[rig.bankA];

    rig.set ("/godot/cue/" + a[1] + "/strip", rig.strips[5]);
    rig.set ("/godot/cue/" + a[3] + "/strip", rig.strips[5]);
    rig.arm (rig.bankA);

    CHECK (rig.holds (rig.liveRunOf (a[1]), rig.strips[5]));
    CHECK (rig.holds (rig.liveRunOf (a[0]), rig.strips[0]));
    CHECK (rig.holds (rig.liveRunOf (a[2]), rig.strips[1]));
    CHECK (rig.holds (rig.liveRunOf (a[3]), rig.strips[2]));
}

TEST_CASE ("sampler: a strip that is not a sampler strip is no pin, and the member still plays")
{
    Rig rig;
    const auto& a = rig.membersOf[rig.bankA];

    /*  A DCA STRIP rides its DCA and never a clip: a member naming one is
        placed automatically rather than left silent, and the strip goes on
        riding the DCA. */
    rig.set ("/godot/slot/" + rig.strips[6] + "/role", "dca");
    rig.set ("/godot/cue/" + a[0] + "/strip", rig.strips[6]);
    rig.arm (rig.bankA);

    CHECK (rig.holds (rig.liveRunOf (a[0]), rig.strips[0]));
    CHECK (rig.published ("/godot/cue/" + a[0] + "/stripNow") == rig.strips[0]);
    CHECK (rig.published ("/godot/slot/" + rig.strips[6] + "/cue").empty());
}

TEST_CASE ("sampler: the strip menu says what each strip carries - this group, the list before it, or free")
{
    /*  Bank A, first in the list, takes strips one to four in order. Bank B
        pins its first member to strip three and lets the second fall where
        automatic puts it - strip one. The menu of Bank B's second member must
        say so strip by strip, in words (author, 2026-09-25: "it should state
        what is the previous assignment in chronological order of the cuelist
        unless it's free"). */
    Rig rig;
    const auto& a = rig.membersOf[rig.bankA];
    const auto& b = rig.membersOf[rig.bankB];

    rig.set ("/godot/cue/" + b[0] + "/strip", rig.strips[2]);

    const auto before = rig.published ("/godot/cue/" + b[1] + "/stripsBefore");
    CHECK (before == rig.strips[0] + " " + a[0] + " " + rig.strips[1] + " " + a[1] + " "
                       + rig.strips[2] + " " + a[2] + " " + rig.strips[3] + " " + a[3]);
    CHECK (rig.published ("/godot/cue/" + a[0] + "/stripsBefore").empty());
    CHECK (rig.published ("/godot/cue/" + b[0] + "/stripNow") == rig.strips[2]);
    CHECK (rig.published ("/godot/cue/" + b[1] + "/stripNow") == rig.strips[0]);

    const auto choices = client::model::stripChoices (*rig.snapshot, b[1]);
    REQUIRE (choices.size() == 9u);             // automatic, and the eight faders

    const std::string dash = "\xe2\x80\x94";

    CHECK (choices[0].first.empty());
    CHECK (choices[0].second == "automatic " + dash + " Panel · fader 1");

    CHECK (choices[1].first == rig.strips[0]);
    CHECK (choices[1].second == "Panel · fader 1 " + dash + " previously \"Bank A 0\"");
    CHECK (choices[3].first == rig.strips[2]);
    //  Another sound of this group is on it: choosing it makes a pool with it (namespace draft §168, BQQ).
    CHECK (choices[3].second == "Panel · fader 3 " + dash + " pools with \"Bank B 0\"");
    CHECK (choices[5].second == "Panel · fader 5 " + dash + " free");

    /*  PINNED, "automatic" says what choosing it would do rather than where it
        would land: that depends on the other members, and the menu does not
        guess. */
    const auto pinned = client::model::stripChoices (*rig.snapshot, b[0]);
    CHECK (pinned[0].second == "automatic, on the next strip free");

    /*  A DCA STRIP IS NOT OFFERED: it rides its DCA. */
    rig.set ("/godot/slot/" + rig.strips[7] + "/role", "dca");
    rig.published ("/godot/cue/" + b[1] + "/stripNow");
    CHECK (client::model::stripChoices (*rig.snapshot, b[1]).size() == 8u);
}

//==============================================================================
/*  DOH! AND THE PADS (PRD §3.32; the author, 2026-09-30, with the red team's
    reading of his words, D1): a pad fired by name or by a trigger is a trigger
    on the GO's list, and a hand on a pad of the bank the GO armed is that GO
    being played - either way Doh! is refused with its sentence, and the clip
    plays on. A pad on a bank the GO did not arm is not counted. Failed before
    D1: `go.doh` was an unknown command. */
TEST_CASE ("go.doh: a pad of the bank the GO armed is that GO being played, and a pad fired by name is a trigger")
{
    Rig rig;

    SUBCASE ("a pad of a bank armed before the GO: not counted")
    {
        rig.arm (rig.bankA);

        REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), rig.after).ok);
        rig.tickOnce();
        REQUIRE (rig.send ("go").rejected == 0);

        REQUIRE (rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }).rejected == 0);
        CHECK (rig.send ("go.doh").rejected == 0);
    }

    SUBCASE ("the GO armed the bank: a hand on its pad, a fader's touch, or a fire by name refuse the Doh")
    {
        rig.arm (rig.bankA);
        const auto& member = rig.membersOf[rig.bankA][0];

        SUBCASE ("a hand on the pad")
        {
            REQUIRE (rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }).rejected == 0);
        }

        SUBCASE ("the fader's touch, which the engine presses")
        {
            REQUIRE (rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "engine").rejected == 0);
        }

        SUBCASE ("the member fired by name")
        {
            REQUIRE (rig.send ("cue.fire", { osc::Value::string (member) }).rejected == 0);
        }

        /*  AND BY A TRIGGER (§24, GI): `trigger.fire`'s own sampler branch notes
            the press only when it was applied - a net for a road no case
            reached. */
        SUBCASE ("a trigger on the member")
        {
            const auto trigger = rig.document.createTrigger (member, "osc");
            REQUIRE (trigger.ok);
            rig.set ("/godot/trigger/" + trigger.id + "/address", "/pads/one");
            REQUIRE (rig.send ("trigger.fire", { osc::Value::string (trigger.id) }).rejected == 0);
        }

        rig.sound (member);

        CHECK (rig.send ("go.doh").rejected == 1);
        CHECK (rig.engine.lastError().find ("trigger-after-go") != std::string::npos);

        const auto* clip = rig.liveRunOf (member);
        REQUIRE (clip != nullptr);
        CHECK_FALSE (clip->takenBack);
        CHECK (clip->state == cue::runState::playing);
    }

    SUBCASE ("a pad of another bank fired by name is a trigger on the list too")
    {
        rig.arm (rig.bankA);

        REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), rig.after).ok);
        rig.tickOnce();
        REQUIRE (rig.send ("go").rejected == 0);

        REQUIRE (rig.send ("cue.fire", { osc::Value::string (rig.membersOf[rig.bankA][1]) }).rejected == 0);
        CHECK (rig.send ("go.doh").rejected == 1);
        CHECK (rig.engine.lastError().find ("trigger-after-go") != std::string::npos);
    }
}

//==============================================================================
TEST_CASE ("go.doh: a bank the GO closed opens again; one already finished is armed again")
{
    /*  Doh! D3 (2026-10-03, PRD §3.32, namespace draft §24.13; the design's test
        17). The GO armed a bank that takes over the whole desk and closed the
        one before it: a Doh opens that one again while it still plays a clip,
        and fires it again - nobody's GO, its identifier on the Doh's record -
        once it has finished. Run on the engine sources of 5fd0e76 with this
        case, it failed: the closed bank stayed closed, or gone. */
    Rig rig;
    rig.set ("/godot/cue/" + rig.bankB + "/takeover", "group");
    rig.arm (rig.bankA);

    const auto old = rig.liveRunOf (rig.bankA)->id;

    SUBCASE ("a clip still sounding: the bank opens again")
    {
        rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
        rig.sound (rig.membersOf[rig.bankA][0]);

        rig.arm (rig.bankB);
        REQUIRE (rig.runs.find (old)->closing);

        REQUIRE (rig.send ("go.doh").rejected == 0);
        CHECK_FALSE (rig.runs.find (old)->closing);
        CHECK_FALSE (rig.runs.find (old)->isFinished());
    }

    SUBCASE ("nothing sounding: the bank had finished, and is armed again")
    {
        rig.arm (rig.bankB);
        REQUIRE (rig.tickUntil ([&rig, &old] { return rig.runs.find (old)->isFinished(); }));

        REQUIRE (rig.send ("go.doh").rejected == 0);

        const auto* again = rig.liveRunOf (rig.bankA);
        REQUIRE (again != nullptr);
        CHECK (again->id != old);
        CHECK (again->goSerial == 0u);

        std::vector<std::string> made;

        for (const auto& record : LogFile::parse (rig.engine.log().contents()).records)
            if (record.kind == LogRecord::Kind::applied && record.command == "go.doh")
                for (const auto& arg : record.args)
                    made.push_back (arg.getString());

        CHECK (std::find (made.begin(), made.end(), again->id) != made.end());
    }
}

TEST_CASE ("go.doh: a bank the GO closed, fired again, does not run its header again - nothing sent again to a device left to its operator")
{
    /*  D3's review, sixth finding (2026-10-03, namespace draft §24.13). A bank
        Doh! fires again had already run its header before the GO; run again,
        its header's network cue went out a second time to a lighting desk left
        to its operator. The bank is armed again with its header passed over.
        Written first and run on bd25dd5 with D4 on top: the header ran twice. */
    Rig rig;
    rig.set ("/godot/cue/" + rig.bankB + "/takeover", "group");

    tree::MountDeclaration desk;
    desk.id = "QX7DESK0";
    desk.prefix = "/lx";
    desk.host = "127.0.0.1";
    desk.port = 9;
    REQUIRE (rig.mounts.declare (desk).ok);
    rig.runner.setMounts (&rig.mounts, nullptr);
    REQUIRE (rig.document.createMount ("/lx", "", "QX7DESK0").ok);
    rig.set ("/godot/mount/QX7DESK0/port", "9");

    const auto header = rig.document.createRole (rig.bankA, "header");
    REQUIRE (header.ok);
    const auto lights = rig.document.createCue (header.id, 0, "osc", "Bank lights").id;
    rig.set ("/godot/cue/" + lights + "/address", "/lx/bank");
    rig.set ("/godot/cue/" + lights + "/value", "i:1");

    rig.arm (rig.bankA);
    REQUIRE (rig.runsOf (lights) == 1u);
    const auto old = rig.liveRunOf (rig.bankA)->id;

    rig.arm (rig.bankB);
    REQUIRE (rig.tickUntil ([&rig, &old] { return rig.runs.find (old)->isFinished(); }));

    REQUIRE (rig.send ("go.doh").rejected == 0);

    const auto* again = rig.liveRunOf (rig.bankA);
    REQUIRE (again != nullptr);
    CHECK (again->id != old);

    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    CHECK (rig.runsOf (lights) == 1u);
    CHECK (rig.liveRunOf (rig.bankA) != nullptr);
}

//==============================================================================
/*  A BANK THE GO'S STOP CUE DISARMED, AND ITS CLIPS (the author, 2026-10-17,
    namespace draft §77). A GO on a stop cue aimed at a bank cut every clip it
    was playing, and Doh! brought back neither: the scene put-back refused any
    group armed until stopped (L14), and the clips the bank's own job ended
    were recorded nowhere. The author's answers: the bank is armed again, its
    header passed over, and each clip that was playing comes back on its strip
    where it would be now, fading in over the panic fade at its fader's level;
    a hold clip only while the hand that held it has not let go; and a stop cue
    aimed at one clip of a bank brings that clip back the same way. Written
    first and run on d69188f9: each case below failed. */
namespace
{
    /*  Parked through the COMMAND, so a replay is given the pointer too. */
    void parkOn (Rig& rig, const std::string& cueId)
    {
        REQUIRE (rig.send ("standby.set", { osc::Value::string (cueId) }).rejected == 0);
        rig.tickOnce();
    }

    void goOn (Rig& rig, const std::string& cueId)
    {
        parkOn (rig, cueId);
        REQUIRE (rig.send ("go").rejected == 0);
    }

    /*  `Rig::arm`, by GO from a pointer parked through the command. */
    void armByGo (Rig& rig, const std::string& bank)
    {
        goOn (rig, bank);

        const auto& members = rig.membersOf[bank];
        REQUIRE (rig.tickUntil ([&rig, &members]
                                {
                                    return std::all_of (members.begin(), members.end(),
                                                        [&rig] (const std::string& m)
                                                        { return rig.liveRunOf (m) != nullptr; });
                                }));

        rig.audio.completeArms (rig.engine);
        rig.tickOnce();
        rig.tickOnce();
    }

    /*  A transport cue at the foot of the list, aimed at `target`. */
    std::string stopCueFor (Rig& rig, const std::string& target)
    {
        const auto stop = rig.document.createCue (rig.listId, 3, "transport", "Disarm").id;
        rig.set ("/godot/cue/" + stop + "/target", target);
        return stop;
    }

    std::string liveIdOf (const Rig& rig, const std::string& cueId)
    {
        const auto* run = rig.liveRunOf (cueId);
        return run != nullptr ? run->id : std::string {};
    }

    std::size_t liveRunsOf (const Rig& rig, const std::string& cueId)
    {
        return static_cast<std::size_t> (std::count_if (rig.runs.all().begin(), rig.runs.all().end(),
                                                        [&cueId] (const cue::Run& run)
                                                        { return run.cue == cueId && ! run.isFinished(); }));
    }

    /*  The arguments of the last applied record of a command, as strings. */
    std::vector<std::string> lastApplied (Rig& rig, const char* command)
    {
        std::vector<std::string> out;

        for (const auto& record : LogFile::parse (rig.engine.log().contents()).records)
            if (record.kind == LogRecord::Kind::applied && record.command == command)
            {
                out.clear();

                for (const auto& arg : record.args)
                    out.push_back (arg.isString() ? arg.getString() : std::string ("?"));
            }

        return out;
    }

    std::string reportOf (const Rig& rig)
    {
        return rig.runner.listState().dohReport().text;
    }

    bool says (const std::string& text, const std::string& part)
    {
        return text.find (part) != std::string::npos;
    }

    /*  `wfg replay`: the show as it ended and the session's records, no audio
        side and no hooks, must reach the same runs - on the same strips, held
        by the same hands, at the same trims. */
    void replaysTheSame (Rig& session, const std::map<std::string, double>& lengths)
    {
        const auto show = doc::CanonicalXml::write (session.document);
        const auto original = LogFile::parse (session.engine.log().contents());
        REQUIRE (original.errors.empty());

        Rig fresh;
        fresh.runner.setPlayer (nullptr);
        REQUIRE (doc::CanonicalXml::read (show, fresh.document).ok);
        fresh.runner.setMediaDurations (&lengths);

        const auto result = replay (fresh.engine, original);

        for (const auto& mismatch : result.mismatches)
            MESSAGE (mismatch);

        CHECK (result.ok);

        for (const auto& run : session.runs.all())
        {
            INFO ("run " << run.id << " of " << run.cue);
            const auto* again = fresh.runs.find (run.id);
            REQUIRE (again != nullptr);
            CHECK (again->state == run.state);
            CHECK (again->goSerial == run.goSerial);
            CHECK (again->parent == run.parent);
            CHECK (again->strip == run.strip);
            CHECK (again->held == run.held);
            CHECK (again->heldBy == run.heldBy);
            CHECK (again->trim == doctest::Approx (run.trim));
            CHECK (again->startOffset == doctest::Approx (run.startOffset));
        }

        CHECK (fresh.runner.listState().dohReport().text == session.runner.listState().dohReport().text);
    }

    /*  Every member but the first armed again on its own strip, waiting. */
    void restArmedOnTheirStrips (Rig& rig, const std::string& bank)
    {
        const auto& members = rig.membersOf[bank];

        REQUIRE (rig.tickUntil ([&rig, &members]
                                {
                                    return std::all_of (members.begin() + 1, members.end(),
                                                        [&rig] (const std::string& m)
                                                        { return rig.liveRunOf (m) != nullptr; });
                                }));

        for (std::size_t i = 1; i < members.size(); ++i)
        {
            const auto* member = rig.liveRunOf (members[i]);
            REQUIRE (member != nullptr);
            CHECK (member->state == cue::runState::armed);
            CHECK_FALSE (member->launchRequested);
            CHECK (rig.holds (member, rig.strips[i]));
        }
    }

    const std::map<std::string, double> thirtySeconds { { "clip0.wav", 30.0 }, { "clip1.wav", 30.0 },
                                                         { "clip2.wav", 30.0 }, { "clip3.wav", 30.0 } };
}

TEST_CASE ("go.doh: a bank the GO's stop cue disarmed is armed again, and its clip comes back where it would be now, fading in")
{
    Rig rig;
    rig.runner.setMediaDurations (&thirtySeconds);
    const auto& members = rig.membersOf[rig.bankA];
    const auto stop = stopCueFor (rig, rig.bankA);

    armByGo (rig, rig.bankA);
    const auto oldBank = liveIdOf (rig, rig.bankA);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    rig.sound (members[0]);

    const auto clip = liveIdOf (rig, members[0]);
    const auto started = rig.runs.find (clip)->startedAtTick;
    const auto trim = rig.runs.find (clip)->trim;
    REQUIRE (started >= 0);

    for (int n = 0; n < 50; ++n)
        rig.tickOnce();

    goOn (rig, stop);
    REQUIRE (rig.tickUntil ([&rig, &oldBank] { return rig.runs.find (oldBank)->isFinished(); }));
    REQUIRE (rig.runs.find (clip)->isFinished());

    for (int n = 0; n < 20; ++n)
        rig.tickOnce();

    const auto dohTick = rig.tick;
    REQUIRE (rig.send ("go.doh").rejected == 0);

    /*  THE BANK, ARMED AGAIN: a run of nobody's GO, its identifier on the
        Doh's record before its clip's. */
    const auto bank = liveIdOf (rig, rig.bankA);
    REQUIRE_FALSE (bank.empty());
    CHECK (bank != oldBank);
    CHECK (rig.runs.find (bank)->goSerial == 0u);

    /*  ITS CLIP, under it on its strip, at the second it would have reached,
        asked to launch, arriving over the panic fade at its fader's level. */
    const auto again = liveIdOf (rig, members[0]);
    REQUIRE_FALSE (again.empty());
    CHECK (again != clip);

    {
        const auto* run = rig.runs.find (again);
        CHECK (run->parent == bank);
        CHECK (run->sampler);
        CHECK (rig.holds (run, rig.strips[0]));
        CHECK (run->trim == doctest::Approx (trim));
        CHECK (run->resumes);
        CHECK (run->arrivalTicks == 50);
        CHECK (run->launchRequested);
        CHECK (run->goSerial == 0u);
        CHECK (run->startOffset == doctest::Approx (static_cast<double> (dohTick - started) / 50.0).epsilon (0.02));
    }

    CHECK (lastApplied (rig, "go.doh") == std::vector<std::string> { bank, again });

    /*  THE OTHERS, ARMED AGAIN WHERE THEY WERE, and nothing of them launched. */
    restArmedOnTheirStrips (rig, rig.bankA);

    /*  AND IT FADES IN: once its arm lands and its launch is placed, one job
        from silence to its level, over the panic fade. */
    rig.audio.completeArms (rig.engine);
    REQUIRE (rig.tickUntil ([&rig, &again] { return ! rig.runs.find (again)->launchRequested; }));
    rig.tickOnce();

    const auto fading = std::any_of (rig.runner.fades().begin(), rig.runner.fades().end(),
                                     [&again] (const cue::FadeJob& job)
                                     { return job.target == again && ! job.retired && job.ticksTotal == 50; });
    CHECK (fading);

    CHECK (says (reportOf (rig), "armed again"));
    CHECK (says (reportOf (rig), "put back where it would be now"));
    CHECK_FALSE (says (reportOf (rig), "not started again"));

    replaysTheSame (rig, thirtySeconds);
}

TEST_CASE ("go.doh: a bank a stop cue faded out comes back at the level it had")
{
    Rig rig;
    rig.runner.setMediaDurations (&thirtySeconds);
    const auto& members = rig.membersOf[rig.bankA];
    const auto stop = stopCueFor (rig, rig.bankA);
    rig.set ("/godot/cue/" + stop + "/verb", "fade");
    rig.set ("/godot/cue/" + stop + "/duration", "1");

    armByGo (rig, rig.bankA);
    const auto oldBank = liveIdOf (rig, rig.bankA);
    const auto levelBefore = rig.runs.find (oldBank)->ownLevel;

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    rig.sound (members[0]);
    const auto clip = liveIdOf (rig, members[0]);

    goOn (rig, stop);
    REQUIRE (rig.tickUntil ([&rig, &oldBank] { return rig.runs.find (oldBank)->isFinished(); }));
    REQUIRE (rig.runs.find (clip)->isFinished());

    REQUIRE (rig.send ("go.doh").rejected == 0);

    const auto bank = liveIdOf (rig, rig.bankA);
    REQUIRE_FALSE (bank.empty());
    CHECK (bank != oldBank);
    CHECK (rig.runs.find (bank)->ownLevel == doctest::Approx (levelBefore));

    const auto again = liveIdOf (rig, members[0]);
    REQUIRE_FALSE (again.empty());
    CHECK (again != clip);
    CHECK (rig.runs.find (again)->launchRequested);
}

TEST_CASE ("go.doh: a bank still running its footer comes back, with its clip, once it has ended")
{
    Rig rig;
    rig.runner.setMediaDurations (&thirtySeconds);
    const auto& members = rig.membersOf[rig.bankA];
    const auto stop = stopCueFor (rig, rig.bankA);

    const auto footer = rig.document.createRole (rig.bankA, "footer");
    REQUIRE (footer.ok);
    const auto note = rig.document.createCue (footer.id, 0, "memo", "Lights down").id;
    rig.set ("/godot/cue/" + note + "/preWait", "1");

    armByGo (rig, rig.bankA);
    const auto oldBank = liveIdOf (rig, rig.bankA);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    rig.sound (members[0]);
    const auto clip = liveIdOf (rig, members[0]);
    const auto started = rig.runs.find (clip)->startedAtTick;

    goOn (rig, stop);
    REQUIRE (rig.tickUntil ([&rig, &clip] { return rig.runs.find (clip)->isFinished(); }));

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    /*  STILL IN ITS FOOTER AT THE DOH: nothing is made yet. */
    REQUIRE_FALSE (rig.runs.find (oldBank)->isFinished());
    const auto dohTick = rig.tick;
    REQUIRE (rig.send ("go.doh").rejected == 0);

    CHECK (liveIdOf (rig, rig.bankA) == oldBank);
    CHECK (liveIdOf (rig, members[0]).empty());

    /*  ONCE IT HAS ENDED, `go.dohRelaunch` arms it again and its clip with it. */
    REQUIRE (rig.tickUntil ([&rig, &oldBank]
                            {
                                const auto now = liveIdOf (rig, rig.bankA);
                                return ! now.empty() && now != oldBank;
                            }));

    const auto relaunchTick = rig.tick - 1;
    const auto bank = liveIdOf (rig, rig.bankA);
    const auto again = liveIdOf (rig, members[0]);
    REQUIRE_FALSE (again.empty());
    CHECK (again != clip);
    CHECK (rig.runs.find (again)->parent == bank);
    CHECK (rig.runs.find (again)->launchRequested);

    /*  Counted to the relaunch, not to the press. */
    const auto offset = rig.runs.find (again)->startOffset;
    CHECK (offset > static_cast<double> (dohTick - started) / 50.0 + 0.5);
    CHECK (offset == doctest::Approx (static_cast<double> (relaunchTick - started) / 50.0).epsilon (0.05));

    CHECK (lastApplied (rig, "go.dohRelaunch") == std::vector<std::string> { oldBank, bank, again });

    restArmedOnTheirStrips (rig, rig.bankA);
    replaysTheSame (rig, thirtySeconds);
}

TEST_CASE ("go.doh: a clip that would have ended by now, or that had ended before the GO, is not put back")
{
    std::map<std::string, double> lengths { { "clip0.wav", 2.0 }, { "clip1.wav", 30.0 },
                                            { "clip2.wav", 30.0 }, { "clip3.wav", 30.0 } };
    Rig rig;
    rig.runner.setMediaDurations (&lengths);
    const auto& members = rig.membersOf[rig.bankA];
    const auto stop = stopCueFor (rig, rig.bankA);

    armByGo (rig, rig.bankA);
    const auto oldBank = liveIdOf (rig, rig.bankA);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    rig.sound (members[0]);

    SUBCASE ("would have ended by now: two seconds of file, the Doh past them")
    {
        for (int n = 0; n < 60; ++n)
            rig.tickOnce();

        goOn (rig, stop);
        REQUIRE (rig.tickUntil ([&rig, &oldBank] { return rig.runs.find (oldBank)->isFinished(); }));

        for (int n = 0; n < 40; ++n)
            rig.tickOnce();

        REQUIRE (rig.send ("go.doh").rejected == 0);
        rig.tickOnce();

        CHECK (says (reportOf (rig), "would have ended by now"));
    }

    SUBCASE ("ended on its own before the GO")
    {
        rig.silence (members[0]);
        REQUIRE (rig.tickUntil ([&rig, &members]
                                {
                                    const auto* run = rig.liveRunOf (members[0]);
                                    return run != nullptr && run->state == cue::runState::armed;
                                }));

        goOn (rig, stop);
        REQUIRE (rig.tickUntil ([&rig, &oldBank] { return rig.runs.find (oldBank)->isFinished(); }));

        REQUIRE (rig.send ("go.doh").rejected == 0);
        rig.tickOnce();
    }

    /*  THE BANK COMES BACK EITHER WAY, every member armed and waiting. */
    const auto bank = liveIdOf (rig, rig.bankA);
    REQUIRE_FALSE (bank.empty());
    CHECK (bank != oldBank);

    REQUIRE (rig.tickUntil ([&rig, &members] { return rig.liveRunOf (members[0]) != nullptr; }));
    CHECK_FALSE (rig.liveRunOf (members[0])->launchRequested);
    CHECK_FALSE (rig.liveRunOf (members[0])->resumes);
    restArmedOnTheirStrips (rig, rig.bankA);
}

TEST_CASE ("go.doh: strips a bank had lost before the GO stay lost, and the bank that took them keeps them")
{
    Rig rig;
    rig.runner.setMediaDurations (&thirtySeconds);
    const auto& a = rig.membersOf[rig.bankA];
    const auto& b = rig.membersOf[rig.bankB];
    const auto stop = stopCueFor (rig, rig.bankA);
    rig.set ("/godot/cue/" + rig.bankB + "/takeover", "strip");

    armByGo (rig, rig.bankA);
    const auto oldBank = liveIdOf (rig, rig.bankA);

    /*  Bank B takes the first two strips, and A keeps the other two. */
    armByGo (rig, rig.bankB);
    REQUIRE (rig.tickUntil ([&rig, &b]
                            {
                                return rig.holds (rig.liveRunOf (b[0]), rig.strips[0])
                                         && rig.holds (rig.liveRunOf (b[1]), rig.strips[1]);
                            }));
    const auto lostBefore = rig.runs.find (oldBank)->lostStrips;
    REQUIRE (lostBefore.size() == 2u);

    rig.send ("strip.press", { osc::Value::string (rig.strips[2]) });
    rig.sound (a[2]);

    goOn (rig, stop);
    REQUIRE (rig.tickUntil ([&rig, &oldBank] { return rig.runs.find (oldBank)->isFinished(); }));
    REQUIRE (rig.send ("go.doh").rejected == 0);

    const auto bank = liveIdOf (rig, rig.bankA);
    REQUIRE_FALSE (bank.empty());
    CHECK (rig.runs.find (bank)->lostStrips == lostBefore);

    const auto bankB = rig.liveRunOf (rig.bankB);
    REQUIRE (bankB != nullptr);
    CHECK_FALSE (bankB->closing);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    CHECK (rig.holds (rig.liveRunOf (b[0]), rig.strips[0]));
    CHECK (rig.holds (rig.liveRunOf (b[1]), rig.strips[1]));

    const auto* clip = rig.liveRunOf (a[2]);
    REQUIRE (clip != nullptr);
    CHECK (clip->launchRequested);
    CHECK (rig.holds (clip, rig.strips[2]));
}

TEST_CASE ("go.doh: a bank one GO both closed and stopped is armed again once")
{
    Rig rig;
    rig.runner.setMediaDurations (&thirtySeconds);
    const auto& a = rig.membersOf[rig.bankA];

    /*  Bank B takes over the whole desk, and its header stops bank A. */
    const auto header = rig.document.createRole (rig.bankB, "header");
    REQUIRE (header.ok);
    const auto out = rig.document.createCue (header.id, 0, "transport", "A out").id;
    rig.set ("/godot/cue/" + out + "/target", rig.bankA);

    armByGo (rig, rig.bankA);
    const auto oldBank = liveIdOf (rig, rig.bankA);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    rig.sound (a[0]);

    armByGo (rig, rig.bankB);
    REQUIRE (rig.tickUntil ([&rig, &oldBank] { return rig.runs.find (oldBank)->isFinished(); }));

    REQUIRE (rig.send ("go.doh").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    CHECK (liveRunsOf (rig, rig.bankA) == 1u);
    CHECK (liveRunsOf (rig, a[0]) == 1u);

    /*  And the clip the stop ended, playing out under the close, is back. */
    REQUIRE (rig.liveRunOf (a[0]) != nullptr);
    CHECK (rig.liveRunOf (a[0])->resumes);
}

TEST_CASE ("go.doh: a hold clip comes back held by the same hand, unless that hand let go")
{
    Rig rig;
    rig.runner.setMediaDurations (&thirtySeconds);
    const auto& members = rig.membersOf[rig.bankA];
    const auto stop = stopCueFor (rig, rig.bankA);
    rig.set ("/godot/cue/" + members[0] + "/release", "hold");

    armByGo (rig, rig.bankA);
    const auto oldBank = liveIdOf (rig, rig.bankA);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "surfX");
    rig.sound (members[0]);
    REQUIRE (rig.liveRunOf (members[0])->held);

    SUBCASE ("held all along: back, held by the hand, and its release lets it go")
    {
        goOn (rig, stop);
        REQUIRE (rig.tickUntil ([&rig, &oldBank] { return rig.runs.find (oldBank)->isFinished(); }));
        REQUIRE (rig.send ("go.doh").rejected == 0);

        const auto again = liveIdOf (rig, members[0]);
        REQUIRE_FALSE (again.empty());
        CHECK (rig.runs.find (again)->held);
        CHECK (rig.runs.find (again)->heldBy == "surfX");
        CHECK (rig.runs.find (again)->launchRequested);

        rig.sound (members[0]);
        REQUIRE (rig.send ("strip.release", { osc::Value::string (rig.strips[0]) }, "surfX").rejected == 0);
        CHECK (rig.runs.find (again)->stopAsked);

        replaysTheSame (rig, thirtySeconds);
    }

    SUBCASE ("let go while the bank was stopped: not put back")
    {
        goOn (rig, stop);
        REQUIRE (rig.tickUntil ([&rig, &oldBank] { return rig.runs.find (oldBank)->isFinished(); }));

        REQUIRE (rig.send ("strip.release", { osc::Value::string (rig.strips[0]) }, "surfX").rejected == 0);
        REQUIRE (rig.send ("go.doh").rejected == 0);
        rig.tickOnce();

        CHECK_FALSE (liveIdOf (rig, rig.bankA).empty());
        REQUIRE (rig.tickUntil ([&rig, &members] { return rig.liveRunOf (members[0]) != nullptr; }));
        CHECK_FALSE (rig.liveRunOf (members[0])->launchRequested);
        CHECK (says (reportOf (rig), "let go"));
    }

    SUBCASE ("let go between the Doh and the end of the bank's footer: not put back")
    {
        const auto footer = rig.document.createRole (rig.bankA, "footer");
        REQUIRE (footer.ok);
        const auto note = rig.document.createCue (footer.id, 0, "memo", "Lights down").id;
        rig.set ("/godot/cue/" + note + "/preWait", "1");

        goOn (rig, stop);
        REQUIRE (rig.tickUntil ([&rig, &members] { return rig.liveRunOf (members[0]) == nullptr; }));
        REQUIRE_FALSE (rig.runs.find (oldBank)->isFinished());

        REQUIRE (rig.send ("go.doh").rejected == 0);
        REQUIRE (rig.send ("strip.release", { osc::Value::string (rig.strips[0]) }, "surfX").rejected == 0);

        REQUIRE (rig.tickUntil ([&rig, &oldBank]
                                {
                                    const auto now = liveIdOf (rig, rig.bankA);
                                    return ! now.empty() && now != oldBank;
                                }));

        REQUIRE (rig.tickUntil ([&rig, &members] { return rig.liveRunOf (members[0]) != nullptr; }));
        CHECK_FALSE (rig.liveRunOf (members[0])->launchRequested);
    }
}

TEST_CASE ("go.doh: a clip the GO's stop cue stopped alone comes back on its strip, in the bank still armed")
{
    Rig rig;
    rig.runner.setMediaDurations (&thirtySeconds);
    const auto& members = rig.membersOf[rig.bankA];
    const auto stop = stopCueFor (rig, members[0]);

    armByGo (rig, rig.bankA);
    const auto bank = liveIdOf (rig, rig.bankA);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    rig.sound (members[0]);

    const auto clip = liveIdOf (rig, members[0]);
    const auto started = rig.runs.find (clip)->startedAtTick;

    for (int n = 0; n < 25; ++n)
        rig.tickOnce();

    goOn (rig, stop);
    REQUIRE (rig.tickUntil ([&rig, &clip] { return rig.runs.find (clip)->isFinished(); }));

    /*  THE BANK HAS ARMED THE MEMBER AGAIN ON ITS STRIP, idle. */
    REQUIRE (rig.tickUntil ([&rig, &members, &clip]
                            {
                                const auto* run = rig.liveRunOf (members[0]);
                                return run != nullptr && run->id != clip && run->state == cue::runState::armed;
                            }));
    const auto idle = liveIdOf (rig, members[0]);

    SUBCASE ("nobody touched it since: it comes back where it would be now")
    {
        const auto dohTick = rig.tick;
        REQUIRE (rig.send ("go.doh").rejected == 0);

        CHECK (liveIdOf (rig, rig.bankA) == bank);
        CHECK (rig.runs.find (idle)->isFinished());

        const auto again = liveIdOf (rig, members[0]);
        REQUIRE_FALSE (again.empty());
        CHECK (again != clip);
        CHECK (again != idle);
        CHECK (liveRunsOf (rig, members[0]) == 1u);

        const auto* run = rig.runs.find (again);
        CHECK (run->parent == bank);
        CHECK (rig.holds (run, rig.strips[0]));
        CHECK (run->launchRequested);
        CHECK (run->resumes);
        CHECK (run->arrivalTicks == 50);
        CHECK (run->startOffset == doctest::Approx (static_cast<double> (dohTick - started) / 50.0).epsilon (0.02));

        replaysTheSame (rig, thirtySeconds);
    }

    SUBCASE ("pressed again since the GO: running again already, and left")
    {
        rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
        REQUIRE (rig.runs.find (idle)->launchRequested);

        REQUIRE (rig.send ("go.doh").rejected == 0);
        rig.tickOnce();

        CHECK (liveIdOf (rig, members[0]) == idle);
        CHECK (liveRunsOf (rig, members[0]) == 1u);
        CHECK (says (reportOf (rig), "running again already"));
    }
}

//==============================================================================
/*  PICTURES IN A SAMPLER GROUP (namespace draft §49). */
TEST_CASE ("sampler: a sound locked to a movie stands in a bank beside its movie and takes no strip (§49, ABE)")
{
    Rig rig;
    const auto clips = rig.group ("Clips", 3, 0);

    const auto movie = rig.document.createCue (clips, 0, "video", "Clip", {},
                                               { { "source", "movie" }, { "file", "clip.mov" } });
    REQUIRE (movie.ok);

    /*  AS A CONVERSION MAKES IT (Conversion.cpp): a sound made straight after
        the movie, then locked to it. */
    const auto sound = rig.document.createCue (clips, 1, "media", "Clip sound");
    REQUIRE (sound.ok);
    rig.set ("/godot/cue/" + sound.id + "/lockedTo", movie.id);

    const auto plain = rig.document.createCue (clips, 2, "media", "Plain");
    REQUIRE (plain.ok);
    rig.set ("/godot/cue/" + plain.id + "/file", "plain.wav");

    //  Its movie plays it, never a strip: no strip, where a sound beside it has one.
    CHECK (rig.published ("/godot/cue/" + sound.id + "/stripNow").empty());
    CHECK_FALSE (rig.published ("/godot/cue/" + plain.id + "/stripNow").empty());
}

namespace
{
    /*  PICTURES ON THE RIG'S STRIPS (namespace draft §49): a canvas, a picture
        side of the test's own, and video members made into a bank. */
    struct Pictures
    {
        explicit Pictures (Rig& rigToUse) : rig (rigToUse)
        {
            rig.runner.setVideo (&sink);
            canvas = rig.document.createCanvas ("Stage").id;
            REQUIRE_FALSE (canvas.empty());
        }

        std::string member (const std::string& bank, const std::string& source, const std::string& file = {})
        {
            std::vector<std::pair<std::string, std::string>> attributes { { "source", source }, { "canvas", canvas } };

            if (! file.empty())
                attributes.emplace_back ("file", file);

            auto& members = rig.membersOf[bank];
            const auto made = rig.document.createCue (bank, static_cast<int> (members.size()), "video",
                                                      "A " + source, {}, attributes);
            REQUIRE (made.ok);
            members.push_back (made.id);
            return made.id;
        }

        //  The DCA factor last placed on a picture's layer: how solid its fader leaves it.
        double factorOf (const std::string& runId)
        {
            const auto& placed = sink.geometry[runId][video::Property::dca];
            return placed.empty() ? 1.0 : placed.back().value;
        }

        /*  A MOVIE'S SOUND, as a conversion makes it (Conversion.cpp): straight
            after the movie, then locked to it. Made after every member, so the
            movie is the last of them. */
        std::string soundOf (const std::string& bank, const std::string& movie, const std::string& file)
        {
            const auto made = rig.document.createCue (bank, static_cast<int> (rig.membersOf[bank].size()), "media",
                                                      "Its sound");
            REQUIRE (made.ok);
            rig.set ("/godot/cue/" + made.id + "/file", file);
            rig.set ("/godot/cue/" + made.id + "/lockedTo", movie);
            return made.id;
        }

        Rig& rig;
        testing::FakeVideoSink sink;
        std::string canvas;
    };
}

TEST_CASE ("sampler: a picture member is armed onto its strip with no voice, and a sound beside it takes the track (§49)")
{
    Rig rig { 1 };
    Pictures pictures { rig };

    const auto bank = rig.group ("Mixed", 3, 0);
    const auto still = pictures.member (bank, "picture", "still.png");
    const auto sound = rig.document.createCue (bank, 1, "media", "Thunder").id;
    rig.set ("/godot/cue/" + sound + "/file", "thunder.wav");
    rig.membersOf[bank].push_back (sound);

    rig.arm (bank);

    /*  ON ITS STRIP, ARMED, WITH NO TRACK: a picture has no voice to hold, and
        the one track the show has is the sound's. */
    const auto* picture = rig.liveRunOf (still);
    REQUIRE (picture != nullptr);
    CHECK (picture->sampler);
    CHECK (picture->track < 0);
    CHECK (picture->state == cue::runState::armed);
    CHECK (rig.holds (picture, rig.strips[0]));

    const auto* voice = rig.liveRunOf (sound);
    REQUIRE (voice != nullptr);
    CHECK (rig.holds (voice, rig.strips[1]));
    CHECK (voice->track == 0);

    CHECK (rig.published ("/godot/cue/" + still + "/stripNow") == rig.strips[0]);

    /*  AND IT STAYS THE ONE RUN: armed once, not spawned again every tick. */
    for (int n = 0; n < 100; ++n)
        rig.tickOnce();

    CHECK (rig.runsOf (still) == 1u);
    CHECK (rig.runsOf (sound) == 1u);
    CHECK (rig.liveRunOf (still)->track < 0);
}

TEST_CASE ("sampler: a press brings a picture of any kind up, and its fader is how solid it is (§49, AAV, AAW)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Pictures", 3, 0);
    const std::vector<std::pair<std::string, std::string>> kinds {
        { "fill", "" }, { "mask", "" }, { "picture", "still.png" }, { "movie", "clip.mov" }, { "capture", "" } };

    std::vector<std::string> members;

    for (const auto& [source, file] : kinds)
        members.push_back (pictures.member (bank, source, file));

    //  The second waits six dB down its fader.
    rig.set ("/godot/cue/" + members[1] + "/initialLevel", "-6");

    rig.arm (bank);

    for (std::size_t n = 0; n < members.size(); ++n)
        rig.send ("strip.press", { osc::Value::string (rig.strips[n]) }, "window");

    rig.tickOnce();
    rig.tickOnce();

    for (std::size_t n = 0; n < members.size(); ++n)
    {
        INFO ("a " << kinds[n].first);
        const auto* run = rig.liveRunOf (members[n]);
        REQUIRE (run != nullptr);
        CHECK (run->state == cue::runState::playing);

        const auto* shown = pictures.sink.shownFor (run->id);
        REQUIRE (shown != nullptr);
        CHECK (shown->source == kinds[n].first);
    }

    /*  WHERE ITS FADER WAITS IS HOW SOLID IT COMES UP: along the fader's travel,
        as a DCA's trim is (WE) - and all of it at nought. */
    const auto& first = rig.liveRunOf (members[0])->id;
    const auto& second = rig.liveRunOf (members[1])->id;
    CHECK (pictures.factorOf (first) == doctest::Approx (1.0));
    CHECK (pictures.factorOf (second) == doctest::Approx (video::opacityForTrim (-6.0)));

    /*  AND A HAND ON THE FADER RIDES IT. */
    rig.send ("node.set", { osc::Value::string ("/godot/run/" + first + "/trim"), osc::Value::float64 (-20.0) },
              "window");
    rig.tickOnce();
    CHECK (pictures.factorOf (first) == doctest::Approx (video::opacityForTrim (-20.0)));

    rig.send ("node.set", { osc::Value::string ("/godot/run/" + first + "/trim"), osc::Value::float64 (-120.0) },
              "window");
    rig.tickOnce();
    CHECK (pictures.factorOf (first) == doctest::Approx (0.0));
}

TEST_CASE ("sampler: a picture's hand and its DCA are two factors, multiplied (§50, ABW)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Pictures", 3, 0);
    const auto wash = pictures.member (bank, "fill");
    rig.set ("/godot/cue/" + wash + "/initialLevel", "-6");

    const auto screens = rig.document.createDca ("Screens").id;
    rig.set ("/godot/cue/" + wash + "/dca", screens);
    rig.dcas.set (screens, -6.0);

    rig.arm (bank);
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "window");
    rig.tickOnce();
    rig.tickOnce();

    //  Six down on the fader and six on the DCA: the factor of -6 twice, not the factor of -12.
    const auto sixDown = video::opacityForTrim (-6.0);
    CHECK (pictures.factorOf (rig.liveRunOf (wash)->id) == doctest::Approx (sixDown * sixDown));
}

TEST_CASE ("sampler: a hand landing on a picture's fader brings it up where the fader is, and velocity sets it (§49)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Pictures", 3, 0);
    const auto touched = pictures.member (bank, "fill");
    const auto struck = pictures.member (bank, "fill");
    rig.set ("/godot/cue/" + touched + "/initialLevel", "-12");
    rig.set ("/godot/cue/" + struck + "/velocity", "true");

    rig.arm (bank);

    //  TOUCH-START, at the level the fader waits at.
    const auto trim = "/godot/run/" + rig.liveRunOf (touched)->id + "/trim";
    rig.send ("node.touch", { osc::Value::string (trim) }, "surface:DESK");

    REQUIRE (rig.tickUntil ([&rig, &touched]
                            {
                                const auto* run = rig.liveRunOf (touched);
                                return run != nullptr && run->state == cue::runState::playing;
                            }));
    rig.tickOnce();

    const auto touchedRun = rig.liveRunOf (touched)->id;
    REQUIRE (pictures.sink.shownFor (touchedRun) != nullptr);
    CHECK (pictures.factorOf (touchedRun) == doctest::Approx (video::opacityForTrim (-12.0)));

    //  A PAD STRUCK SOFTLY, its velocity the picture's level.
    rig.send ("strip.press", { osc::Value::string (rig.strips[1]), osc::Value::int32 (40) }, "window");
    rig.tickOnce();

    const auto* run = rig.liveRunOf (struck);
    REQUIRE (run != nullptr);
    CHECK (run->trim < 0.0);
    CHECK (pictures.factorOf (run->id) == doctest::Approx (video::opacityForTrim (run->trim)));
}

TEST_CASE ("sampler: two pictures on one layer lie the later pressed on top, and a member fired by name is pressed (§49, AAY)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Pictures", 3, 0);
    const auto a = pictures.member (bank, "fill");
    const auto b = pictures.member (bank, "fill");

    rig.arm (bank);

    //  B first, then A: A comes up later, so it lies on top of B on their one layer.
    rig.send ("strip.press", { osc::Value::string (rig.strips[1]) }, "window");
    rig.send ("cue.fire", { osc::Value::string (a) }, "window");
    rig.tickOnce();
    rig.tickOnce();

    const auto* shownA = pictures.sink.shownFor (rig.liveRunOf (a)->id);
    const auto* shownB = pictures.sink.shownFor (rig.liveRunOf (b)->id);
    REQUIRE (shownA != nullptr);
    REQUIRE (shownB != nullptr);
    CHECK (shownA->layer == shownB->layer);
    CHECK (shownA->order > shownB->order);

    //  Fired by name, it was a press of its strip: the same run, armed on it.
    CHECK (rig.runsOf (a) == 1u);
    CHECK (rig.holds (rig.liveRunOf (a), rig.strips[0]));
}

TEST_CASE ("sampler: a held picture let go goes down to black over its release fade, and is armed again (§49)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Pictures", 3, 0);
    const auto still = pictures.member (bank, "picture", "still.png");
    rig.set ("/godot/cue/" + still + "/release", "hold");
    rig.set ("/godot/cue/" + still + "/releaseFade", "0.5");

    rig.arm (bank);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "window");
    rig.tickOnce();
    rig.tickOnce();

    const auto runId = rig.liveRunOf (still)->id;
    REQUIRE (pictures.sink.shownFor (runId) != nullptr);

    rig.send ("strip.release", { osc::Value::string (rig.strips[0]) }, "window");
    rig.tickOnce();

    /*  NOT CUT: the next tick it is still going down, from where it was to
        black over half a second - 25 ticks of 960 samples - and taken off on
        the sample it gets there. */
    CHECK_FALSE (rig.runs.find (runId)->isFinished());

    const auto& points = pictures.sink.points[runId];
    REQUIRE (points.size() >= 2u);
    CHECK (points.back().value == doctest::Approx (0.0));
    CHECK (points.back().sample - points[points.size() - 2].sample == 25 * 960);

    REQUIRE_FALSE (pictures.sink.removed.empty());
    CHECK (pictures.sink.removed.back().first == runId);
    CHECK (pictures.sink.removed.back().second == points.back().sample);

    //  It ends when it is black, and the member is armed on its strip again.
    REQUIRE (rig.tickUntil ([&rig, &runId] { return rig.runs.find (runId)->isFinished(); }));
    REQUIRE (rig.tickUntil ([&rig, &still, &runId]
                            {
                                const auto* again = rig.liveRunOf (still);
                                return again != nullptr && again->id != runId;
                            }));
    CHECK (rig.holds (rig.liveRunOf (still), rig.strips[0]));
}

TEST_CASE ("sampler: a held picture's fader let go at the bottom takes it down; one playing out stays until MUTE (§49, AAX)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Pictures", 3, 0);
    const auto held = pictures.member (bank, "fill");
    const auto still = pictures.member (bank, "picture", "still.png");
    rig.set ("/godot/cue/" + held + "/release", "hold");

    rig.arm (bank);

    //  FADER-STOP: touched, ridden to the bottom, let go there.
    const auto heldId = rig.liveRunOf (held)->id;
    const auto heldTrim = "/godot/run/" + heldId + "/trim";
    rig.send ("node.touch", { osc::Value::string (heldTrim) }, "surface:DESK");
    REQUIRE (rig.tickUntil ([&rig, &heldId] { return rig.runs.find (heldId)->state == cue::runState::playing; }));

    rig.send ("node.set", { osc::Value::string (heldTrim), osc::Value::float64 (-120.0) }, "surface:DESK");
    rig.tickOnce();
    CHECK (rig.runs.find (heldId)->state == cue::runState::playing);

    rig.send ("node.release", { osc::Value::string (heldTrim) }, "surface:DESK");
    REQUIRE (rig.tickUntil ([&rig, &heldId] { return rig.runs.find (heldId)->isFinished(); }));

    /*  A STILL PLAYING OUT never ends by itself: at the bottom of its fader it
        is unseen and still up, holding its strip, until its strip's MUTE - a
        kill - takes it away at once. */
    rig.send ("strip.press", { osc::Value::string (rig.strips[1]) }, "window");
    rig.tickOnce();
    rig.tickOnce();

    const auto stillId = rig.liveRunOf (still)->id;
    rig.send ("node.set", { osc::Value::string ("/godot/run/" + stillId + "/trim"), osc::Value::float64 (-120.0) },
              "window");

    for (int n = 0; n < 50; ++n)
        rig.tickOnce();

    CHECK (rig.runs.find (stillId)->state == cue::runState::playing);
    CHECK (pictures.factorOf (stillId) == doctest::Approx (0.0));
    CHECK (rig.holds (rig.runs.find (stillId), rig.strips[1]));

    rig.send ("run.kill", { osc::Value::string (stillId) }, "surface:DESK");
    REQUIRE (rig.tickUntil ([&rig, &stillId] { return rig.runs.find (stillId)->isFinished(); }));
    rig.tickOnce();

    const auto taken = std::find_if (pictures.sink.removed.begin(), pictures.sink.removed.end(),
                                     [&stillId] (const auto& removal) { return removal.first == stillId; });
    CHECK (taken != pictures.sink.removed.end());
}

TEST_CASE ("sampler: a second press restarts a movie and not a still, and stops a picture over its release fade (§49, ABD)")
{
    Rig rig;
    Pictures pictures { rig };

    const std::map<std::string, double> lengths { { "clip.mov", 10.0 } };
    rig.runner.setMediaDurations (&lengths);

    const auto bank = rig.group ("Pictures", 3, 0);
    const auto movie = pictures.member (bank, "movie", "clip.mov");
    const auto still = pictures.member (bank, "picture", "still.png");
    const auto stopper = pictures.member (bank, "fill");
    rig.set ("/godot/cue/" + movie + "/startOffset", "2");
    rig.set ("/godot/cue/" + stopper + "/secondPress", "stop");

    rig.arm (bank);

    for (std::size_t n = 0; n < 3; ++n)
        rig.send ("strip.press", { osc::Value::string (rig.strips[n]) }, "window");

    //  The audio's clock moving, a tick a tick, so the movie's playhead does.
    for (int n = 0; n < 30; ++n)
    {
        rig.audio.elapsed += 960;
        rig.tickOnce();
    }

    //  THE MOVIE, from where GO starts it: its playhead put back to two seconds.
    const auto movieId = rig.liveRunOf (movie)->id;
    const auto& times = pictures.sink.geometry[movieId][video::Property::time];
    REQUIRE_FALSE (times.empty());
    CHECK (times.back().value > 2.0);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "window");
    rig.tickOnce();
    rig.tickOnce();

    CHECK (rig.liveRunOf (movie)->id == movieId);
    CHECK (std::any_of (times.end() - 3, times.end(), [] (const video::Point& point)
                        { return std::abs (point.value - 2.0) < 0.05; }));

    //  THE STILL has no top to go back to: nothing happens.
    const auto stillId = rig.liveRunOf (still)->id;
    const auto shownBefore = pictures.sink.shown.size();
    rig.send ("strip.press", { osc::Value::string (rig.strips[1]) }, "window");
    rig.tickOnce();
    CHECK (rig.liveRunOf (still)->id == stillId);
    CHECK (pictures.sink.shown.size() == shownBefore);

    //  A SECOND PRESS THAT STOPS takes a picture down over its release fade.
    const auto stopperId = rig.liveRunOf (stopper)->id;
    rig.send ("strip.press", { osc::Value::string (rig.strips[2]) }, "window");
    rig.tickOnce();
    CHECK (rig.runs.find (stopperId)->state == cue::runState::stopping);
    REQUIRE (rig.tickUntil ([&rig, &stopperId] { return rig.runs.find (stopperId)->isFinished(); }));
}

TEST_CASE ("sampler: a still playing out keeps its strip when another bank takes over, and hands it on at MUTE (§49, ABJ)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto first = rig.group ("First", 3, 0);
    const auto still = pictures.member (first, "picture", "still.png");

    const auto second = rig.group ("Second", 4, 0);
    const auto next = pictures.member (second, "fill");

    rig.arm (first);
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "window");
    rig.tickOnce();
    rig.tickOnce();

    const auto stillId = rig.liveRunOf (still)->id;
    REQUIRE (rig.runs.find (stillId)->state == cue::runState::playing);

    //  THE SECOND BANK ARMS AND TAKES OVER: the still plays on, on its strip.
    REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), second).ok);
    rig.tickOnce();
    rig.send ("go");

    for (int n = 0; n < 20; ++n)
        rig.tickOnce();

    CHECK (rig.runs.find (stillId)->state == cue::runState::playing);
    CHECK (rig.holds (rig.runs.find (stillId), rig.strips[0]));

    const auto* waiting = rig.liveRunOf (next);
    CHECK ((waiting == nullptr || ! rig.holds (waiting, rig.strips[0])));

    //  MUTE: the still is gone, and the second bank's picture lands on the strip.
    rig.send ("run.kill", { osc::Value::string (stillId) }, "surface:DESK");

    REQUIRE (rig.tickUntil ([&rig, &next]
                            {
                                const auto* landed = rig.liveRunOf (next);
                                return landed != nullptr && rig.holds (landed, rig.strips[0]);
                            }));
}

TEST_CASE ("sampler: an armed bank's pictures are read ahead after the focused standby and before another list's, until it closes (§49, ABF)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Pictures", 3, 0);
    const auto still = pictures.member (bank, "picture", "still.png");
    pictures.member (bank, "movie", "clip.mov");
    pictures.member (bank, "fill");

    //  The cue after the bank, where GO leaves the standby: a still of its own.
    REQUIRE (rig.document.createCue (rig.listId, 4, "video", "Next", {},
                                     { { "source", "picture" }, { "file", "next.png" }, { "canvas", pictures.canvas } }).ok);

    //  And another list, its standby a still too.
    const auto other = rig.document.createList ("Other");
    REQUIRE (other.ok);
    const auto elsewhere = rig.document.createCue (other.id, 0, "video", "Elsewhere", {},
                                                   { { "source", "picture" }, { "file", "elsewhere.png" },
                                                     { "canvas", pictures.canvas } });
    REQUIRE (elsewhere.ok);
    rig.set ("/godot/list/" + other.id + "/standby", elsewhere.id);

    const auto paths = [&pictures]
    {
        std::vector<std::string> out;

        for (const auto& item : pictures.sink.preloads)
            out.push_back (item.path);

        return out;
    };

    rig.arm (bank);
    rig.tickOnce();

    /*  THE FOCUSED LIST'S STANDBY FIRST, which GO acts on; then the bank's still
        and movie - a fill has no file - then the other list's. */
    CHECK (paths() == std::vector<std::string> { "next.png", "still.png", "clip.mov", "elsewhere.png" });

    /*  BETWEEN PRESSES: a member's run ends and the next is armed a tick later,
        and the still is never let go in between. */
    const auto sentBefore = pictures.sink.preloadsSent.size();

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "window");
    rig.tickOnce();
    const auto stillId = rig.liveRunOf (still)->id;
    rig.send ("run.kill", { osc::Value::string (stillId) }, "surface:DESK");

    REQUIRE (rig.tickUntil ([&rig, &still, &stillId]
                            {
                                const auto* again = rig.liveRunOf (still);
                                return again != nullptr && again->id != stillId;
                            }));

    for (auto at = sentBefore; at < pictures.sink.preloadsSent.size(); ++at)
    {
        const auto& sent = pictures.sink.preloadsSent[at];
        CHECK (std::any_of (sent.begin(), sent.end(), [] (const video::Preload& item) { return item.path == "still.png"; }));
    }

    /*  ANOTHER BANK TAKES OVER: this one closes, and offers nothing more. */
    rig.arm (rig.bankA);

    REQUIRE (rig.tickUntil ([&paths]
                            {
                                const auto now = paths();
                                return std::find (now.begin(), now.end(), "still.png") == now.end();
                            }));
}

TEST_CASE ("sampler: a held picture pressed and let go in one tick comes up and goes down (§49)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Pictures", 3, 0);
    const auto flash = pictures.member (bank, "fill");
    rig.set ("/godot/cue/" + flash + "/release", "hold");

    rig.arm (bank);
    const auto runId = rig.liveRunOf (flash)->id;

    REQUIRE (rig.engine.submit ("window", "strip.press", { osc::Value::string (rig.strips[0]) }));
    rig.send ("strip.release", { osc::Value::string (rig.strips[0]) }, "window");

    /*  IT ENDS, and its strip is free for the next press: the report that it
        came up, which reaches the run after the stop, does not hand it back to
        playing (RunCommands' `run.started`). */
    REQUIRE (rig.tickUntil ([&rig, &runId] { return rig.runs.find (runId)->isFinished(); }));
    CHECK (pictures.sink.shownFor (runId) != nullptr);

    const auto taken = std::find_if (pictures.sink.removed.begin(), pictures.sink.removed.end(),
                                     [&runId] (const auto& removal) { return removal.first == runId; });
    CHECK (taken != pictures.sink.removed.end());
}

//==============================================================================
/*  A MOVIE'S SOUND IN A BANK (namespace draft §49, ABA, ABH). */
namespace
{
    bool says (const std::vector<std::string>& pending, const char* word)
    {
        return std::find (pending.begin(), pending.end(), word) != pending.end();
    }
}

TEST_CASE ("sampler: a movie's sound is armed with its bank, under its movie, on a voice of its own (§49, ABA)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Movies", 3, 0);
    const auto movie = pictures.member (bank, "movie", "clip.mov");
    const auto sound = pictures.soundOf (bank, movie, "clip.wav");

    rig.arm (bank);
    const auto movieId = rig.liveRunOf (movie)->id;

    REQUIRE (rig.tickUntil ([&rig, &sound] { return rig.liveRunOf (sound) != nullptr; }));
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();

    /*  UNDER ITS MOVIE, ON A VOICE, ARMED AND NOT ASKED FOR - and on no strip:
        the movie holds the strip, the sound only comes with it. */
    const auto* voice = rig.liveRunOf (sound);
    REQUIRE (voice != nullptr);
    CHECK (voice->parent == movieId);
    CHECK (voice->waitsForVoice);
    CHECK (voice->track >= 0);
    CHECK (voice->armConfirmed);
    CHECK (voice->state == cue::runState::armed);
    CHECK_FALSE (voice->launchRequested);
    CHECK (voice->strip.empty());
    CHECK (rig.holds (rig.runs.find (movieId), rig.strips[0]));

    //  Made once: one run of each over a hundred ticks.
    for (int n = 0; n < 100; ++n)
        rig.tickOnce();

    CHECK (rig.runsOf (movie) == 1u);
    CHECK (rig.runsOf (sound) == 1u);
}

TEST_CASE ("sampler: a press on a movie waits until its sound is ready, and the two start on one sample (§49, ABH)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Movies", 3, 0);
    const auto movie = pictures.member (bank, "movie", "clip.mov");
    const auto sound = pictures.soundOf (bank, movie, "clip.wav");

    rig.arm (bank);
    REQUIRE (rig.tickUntil ([&rig, &sound] { return rig.liveRunOf (sound) != nullptr; }));

    /*  THE DISK HAS NOT ANSWERED for the sound: the press is taken, and nothing
        comes up - a picture ahead of its sound would be out of step with it for
        as long as it played. */
    const auto movieId = rig.liveRunOf (movie)->id;
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "window");

    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    CHECK (pictures.sink.shownFor (movieId) == nullptr);
    CHECK (rig.runs.find (movieId)->state == cue::runState::armed);
    CHECK (rig.runs.find (movieId)->launchRequested);
    CHECK (rig.audio.launched.empty());
    CHECK (rig.published ("/godot/slot/" + rig.strips[0] + "/word") == "playing");

    //  IT ANSWERS: the movie comes up, and its sound - the one armed for it - with it.
    rig.audio.completeArms (rig.engine);
    REQUIRE (rig.tickUntil ([&pictures, &movieId] { return pictures.sink.shownFor (movieId) != nullptr; }));
    rig.tickOnce();

    const auto* voice = rig.liveRunOf (sound);
    REQUIRE (voice != nullptr);
    CHECK (voice->parent == movieId);
    CHECK (rig.runsOf (sound) == 1u);
    REQUIRE (voice->launchedAtSample > 0);
    CHECK (rig.audio.launched == std::vector<int> { voice->track });

    //  ON ONE SAMPLE: the picture's first point, and the movie's clock, are the sound's launch.
    const auto& opacity = pictures.sink.points[movieId];
    const auto& times = pictures.sink.geometry[movieId][video::Property::time];
    REQUIRE_FALSE (opacity.empty());
    REQUIRE_FALSE (times.empty());
    CHECK (opacity.front().sample == voice->launchedAtSample);
    CHECK (times.front().sample == voice->launchedAtSample);
}

TEST_CASE ("sampler: a movie whose sound finds no voice reads pending, and its sound takes the next track that frees (§49, ABH)")
{
    Rig rig { 1 };
    Pictures pictures { rig };

    const auto bank = rig.group ("Mixed", 3, 0);
    const auto thunder = rig.document.createCue (bank, 0, "media", "Thunder").id;
    rig.set ("/godot/cue/" + thunder + "/file", "thunder.wav");
    rig.membersOf[bank].push_back (thunder);

    const auto movie = pictures.member (bank, "movie", "clip.mov");
    const auto sound = pictures.soundOf (bank, movie, "clip.wav");

    rig.arm (bank);
    REQUIRE (rig.tickUntil ([&rig, &sound] { return rig.liveRunOf (sound) != nullptr; }));
    rig.tickOnce();

    /*  THE ONE TRACK IS THE SOUND MEMBER'S: the movie's sound waits for a
        voice, and the movie says so, on its row and on its strip. */
    const auto thunderId = rig.liveRunOf (thunder)->id;
    const auto movieId = rig.liveRunOf (movie)->id;
    CHECK (rig.runs.find (thunderId)->track == 0);
    CHECK (rig.liveRunOf (sound)->track < 0);
    CHECK (says (rig.liveRunOf (sound)->pending, "voice"));
    CHECK (says (rig.runs.find (movieId)->pending, "voice"));
    CHECK (rig.published ("/godot/slot/" + rig.strips[1] + "/word") == "pending");
    CHECK (rig.published ("/godot/run/" + movieId + "/pending") == "voice");

    //  PRESSED, it waits for the voice: nothing comes up.
    rig.send ("strip.press", { osc::Value::string (rig.strips[1]) }, "window");

    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    CHECK (pictures.sink.shownFor (movieId) == nullptr);

    /*  MUTE ON THE SOUND MEMBER frees the track, and the movie's sound - waiting
        longest - takes it ahead of the member armed again. Then the movie comes
        up, its sound with it. */
    rig.send ("run.kill", { osc::Value::string (thunderId) }, "surface:DESK");

    REQUIRE (rig.tickUntil ([&rig, &sound]
                            {
                                const auto* voice = rig.liveRunOf (sound);
                                return voice != nullptr && voice->track == 0;
                            }));

    rig.audio.completeArms (rig.engine);
    REQUIRE (rig.tickUntil ([&pictures, &movieId] { return pictures.sink.shownFor (movieId) != nullptr; }));

    CHECK_FALSE (says (rig.runs.find (movieId)->pending, "voice"));
    CHECK (rig.liveRunOf (thunder)->track < 0);
}

TEST_CASE ("sampler: a movie's fader moves its sound too, its meter is its sound's, and letting go fades both (§49, ABA, ABG)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Movies", 3, 0);
    const auto movie = pictures.member (bank, "movie", "clip.mov");
    rig.set ("/godot/cue/" + movie + "/release", "hold");
    const auto sound = pictures.soundOf (bank, movie, "clip.wav");

    rig.arm (bank);
    REQUIRE (rig.tickUntil ([&rig, &sound] { return rig.liveRunOf (sound) != nullptr; }));
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();

    const auto movieId = rig.liveRunOf (movie)->id;
    const auto soundId = rig.liveRunOf (sound)->id;

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }, "window");
    REQUIRE (rig.tickUntil ([&rig, &soundId] { return rig.runs.find (soundId)->launchedAtSample > 0; }));
    rig.tickOnce();

    const auto before = rig.runs.find (soundId)->level;

    //  TWENTY DB DOWN THE MOVIE'S FADER: the picture and its sound together.
    rig.send ("node.set", { osc::Value::string ("/godot/run/" + movieId + "/trim"), osc::Value::float64 (-20.0) },
              "window");
    rig.tickOnce();

    CHECK (rig.runs.find (soundId)->level == doctest::Approx (before - 20.0));
    CHECK (pictures.factorOf (movieId) == doctest::Approx (video::opacityForTrim (-20.0)));

    //  WHAT LEFT THE SOUND'S TRACK LIGHTS THE MOVIE'S METER.
    rig.audio.peaks[rig.runs.find (soundId)->track] = 0.5f;
    rig.tickOnce();
    CHECK (rig.runs.find (movieId)->meter == doctest::Approx (-6.0206).epsilon (1e-3));

    //  LET GO: the picture to black and its sound down with it, over the release fade.
    rig.send ("strip.release", { osc::Value::string (rig.strips[0]) }, "window");
    CHECK (rig.runs.find (movieId)->state == cue::runState::stopping);
    CHECK (rig.runs.find (soundId)->state == cue::runState::stopping);

    REQUIRE (rig.tickUntil ([&rig, &movieId, &soundId]
                            {
                                return rig.runs.find (movieId)->isFinished() && rig.runs.find (soundId)->isFinished();
                            }));
}

TEST_CASE ("sampler: a movie's sound lets its voice go when its idle movie is killed, and when its bank is taken over (§49)")
{
    Rig rig { 2 };
    Pictures pictures { rig };

    const auto bank = rig.group ("Movies", 3, 0);
    const auto movie = pictures.member (bank, "movie", "clip.mov");
    const auto sound = pictures.soundOf (bank, movie, "clip.wav");

    rig.arm (bank);
    REQUIRE (rig.tickUntil ([&rig, &sound] { return rig.liveRunOf (sound) != nullptr; }));

    const auto firstMovie = rig.liveRunOf (movie)->id;
    const auto firstSound = rig.liveRunOf (sound)->id;
    CHECK (rig.runs.find (firstSound)->track >= 0);

    //  MUTE ON THE IDLE MOVIE: its sound goes with it, and both are armed again.
    rig.send ("run.kill", { osc::Value::string (firstMovie) }, "surface:DESK");
    REQUIRE (rig.tickUntil ([&rig, &firstSound] { return rig.runs.find (firstSound)->isFinished(); }));

    REQUIRE (rig.tickUntil ([&rig, &sound, &firstSound]
                            {
                                const auto* again = rig.liveRunOf (sound);
                                return again != nullptr && again->id != firstSound && again->track >= 0;
                            }));

    const auto secondSound = rig.liveRunOf (sound)->id;
    CHECK (rig.runs.find (secondSound)->parent == rig.liveRunOf (movie)->id);
    CHECK (rig.runs.find (secondSound)->parent != firstMovie);

    //  ANOTHER BANK TAKES OVER: this one closes, and the sound's voice is let go.
    rig.arm (rig.bankA);
    REQUIRE (rig.tickUntil ([&rig, &secondSound] { return rig.runs.find (secondSound)->isFinished(); }));
    CHECK (rig.liveRunOf (sound) == nullptr);
}

TEST_CASE ("sampler: M55a, a pad puts a picture up on the sample it would start a sound, a fader's touch and a movie with its sound one tick later (§49)")
{
    Rig rig;
    Pictures pictures { rig };

    const auto bank = rig.group ("Pictures", 3, 0);
    const auto padded = pictures.member (bank, "picture", "still.png");
    const auto touched = pictures.member (bank, "fill");

    const auto thunder = rig.document.createCue (bank, 2, "media", "Thunder").id;
    rig.set ("/godot/cue/" + thunder + "/file", "thunder.wav");
    rig.membersOf[bank].push_back (thunder);

    const auto movie = pictures.member (bank, "movie", "clip.mov");
    const auto sound = pictures.soundOf (bank, movie, "clip.wav");

    rig.arm (bank);
    REQUIRE (rig.tickUntil ([&rig, &sound] { return rig.liveRunOf (sound) != nullptr; }));
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();

    /*  THE AUDIO'S CLOCK MOVING A TICK A TICK, as the device's does, and the
        horizon a picture is put up on: a launch's, two ticks at the least. A
        tick's pass runs before its commands are applied (Console's
        `setBeforeTick`, and the rig's `tickOnce`), so a press applied in one
        tick is acted on in the next - for a sound as for a picture. */
    const auto tickOn = [&rig]
    {
        rig.audio.elapsed += 960;
        rig.tickOnce();
    };

    const auto horizon = static_cast<std::int64_t> (std::max (rig.runner.latencyTicks(), 2)) * 960;
    constexpr std::int64_t aTick = 960;

    const auto firstPoint = [&pictures] (const std::string& runId)
    {
        const auto& points = pictures.sink.points[runId];
        return points.empty() ? std::int64_t { -1 } : points.front().sample;
    };

    /*  A PAD, AND A SOUND'S PAD IN THE SAME TICK: the picture up on the very
        sample the sound starts on, a tick and a horizon from the clock the
        presses were applied at. */
    const auto padRun = rig.liveRunOf (padded)->id;
    const auto thunderRun = rig.liveRunOf (thunder)->id;
    rig.audio.elapsed += aTick;
    const auto padAt = rig.audio.elapsed;
    REQUIRE (rig.engine.submit ("window", "strip.press", { osc::Value::string (rig.strips[0]) }));
    rig.send ("strip.press", { osc::Value::string (rig.strips[2]) }, "window");

    for (int n = 0; n < 4; ++n)
        tickOn();

    CHECK (firstPoint (padRun) - padAt == aTick + horizon);
    CHECK (rig.runs.find (thunderRun)->launchedAtSample == firstPoint (padRun));

    //  A HAND LANDING ON A FADER: its press is the engine's record of the touch, a tick later.
    const auto touchRun = rig.liveRunOf (touched)->id;
    rig.audio.elapsed += aTick;
    const auto touchAt = rig.audio.elapsed;
    rig.send ("node.touch", { osc::Value::string ("/godot/run/" + touchRun + "/trim") }, "surface:DESK");

    for (int n = 0; n < 4; ++n)
        tickOn();

    CHECK (firstPoint (touchRun) - touchAt == 2 * aTick + horizon);

    /*  A MOVIE WITH ITS SOUND READY: let go by the bank's tick, a tick later,
        and its sound on the same sample. */
    const auto movieRun = rig.liveRunOf (movie)->id;
    rig.audio.elapsed += aTick;
    const auto movieAt = rig.audio.elapsed;
    rig.send ("strip.press", { osc::Value::string (rig.strips[3]) }, "window");

    for (int n = 0; n < 4; ++n)
        tickOn();

    CHECK (firstPoint (movieRun) - movieAt == 2 * aTick + horizon);

    const auto* voice = rig.liveRunOf (sound);
    REQUIRE (voice != nullptr);
    CHECK (voice->launchedAtSample == firstPoint (movieRun));

    MESSAGE ("M55a, from the clock a press is applied at to its picture's first sample: a pad ",
             static_cast<double> (aTick + horizon) / 48.0, " ms, as a sound's; a touch and a movie with its sound ",
             static_cast<double> (2 * aTick + horizon) / 48.0, " ms");
}

//==============================================================================
/*  THE CART'S BANKS (namespace draft §74, AQT): a sampler group in a cart is
    armed all show - as the show opens, as it is made, and again at the next
    step after a stop - closes nothing, is closed by nothing, and never takes a
    strip another bank holds. */
namespace
{
    std::string cartBankIn (Rig& rig, const std::string& name, int members)
    {
        const auto cart = rig.document.createList ("Cart", {}, { { "kind", "cart" } }).id;
        REQUIRE_FALSE (cart.empty());

        const auto id = rig.document.createCue (cart, 0, "group", name).id;
        rig.set ("/godot/cue/" + id + "/mode", "sampler");

        for (int i = 0; i < members; ++i)
        {
            const auto member = rig.document.createCue (id, i, "media", name + " " + std::to_string (i)).id;
            rig.set ("/godot/cue/" + member + "/file", "pad" + std::to_string (i) + ".wav");
            rig.membersOf[id].push_back (member);
        }

        return id;
    }

    bool armedOnItsStrips (Rig& rig, const std::string& bank, std::size_t firstStrip = 0)
    {
        const auto& members = rig.membersOf[bank];

        for (std::size_t i = 0; i < members.size(); ++i)
        {
            const auto* run = rig.liveRunOf (members[i]);

            if (run == nullptr || ! rig.holds (run, rig.strips[firstStrip + i]))
                return false;
        }

        return true;
    }
}

TEST_CASE ("cart: its bank is armed as the show opens, with no GO, and GO never meets the cart")
{
    Rig rig;
    const auto pads = cartBankIn (rig, "Pads", 2);

    REQUIRE (rig.tickUntil ([&] { return armedOnItsStrips (rig, pads); }));
    CHECK (rig.liveRunOf (pads) != nullptr);

    //  The show list's pointer never moved, and GO there fires the show's cue alone.
    CHECK (rig.document.getAttribute (cue::standbyAddressOf (rig.listId)).value_or ("x").empty());
    REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), rig.after).ok);
    rig.send ("go");
    CHECK (rig.runsOf (rig.after) == 1u);
    CHECK (rig.runsOf (pads) == 1u);
    CHECK (armedOnItsStrips (rig, pads));
}

TEST_CASE ("cart: a show bank takes the strips it needs from the cart's, which takes them back once free")
{
    Rig rig;
    const auto pads = cartBankIn (rig, "Pads", 2);
    REQUIRE (rig.tickUntil ([&] { return armedOnItsStrips (rig, pads); }));
    rig.audio.completeArms (rig.engine);

    //  Bank A arms over the first four strips, and closes nothing of the cart's.
    rig.arm (rig.bankA);
    REQUIRE (rig.tickUntil ([&] { return armedOnItsStrips (rig, rig.bankA); }));

    const auto* cart = rig.liveRunOf (pads);
    REQUIRE (cart != nullptr);
    CHECK_FALSE (cart->closing);
    CHECK (rig.liveRunOf (rig.membersOf[pads][0]) == nullptr);

    //  Bank A goes; at the next step the cart's pads come back where they were.
    const auto* bankRun = rig.liveRunOf (rig.bankA);
    REQUIRE (bankRun != nullptr);
    rig.send ("run.kill", { osc::Value::string (bankRun->id) });
    REQUIRE (rig.tickUntil ([&] { return rig.liveRunOf (rig.bankA) == nullptr; }));

    REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), rig.after).ok);
    rig.send ("go");
    CHECK (rig.tickUntil ([&] { return armedOnItsStrips (rig, pads); }));
}

TEST_CASE ("cart: a bank made while programming is armed at once, and one Esc took down waits for a step")
{
    Rig rig;
    rig.set ("/godot/audio/panicFade", "0");

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    const auto pads = cartBankIn (rig, "Pads", 2);
    REQUIRE (rig.tickUntil ([&] { return armedOnItsStrips (rig, pads); }));

    rig.send ("run.stopAll");
    REQUIRE (rig.tickUntil ([&] { return rig.liveRunOf (pads) == nullptr; }));

    //  An edit is not a step: the bank stays down.
    rig.set ("/godot/cue/" + rig.after + "/name", "After, renamed");

    for (int n = 0; n < 20; ++n)
        rig.tickOnce();

    CHECK (rig.liveRunOf (pads) == nullptr);

    //  The next GO is.
    REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), rig.after).ok);
    rig.send ("go");
    CHECK (rig.tickUntil ([&] { return armedOnItsStrips (rig, pads); }));
}

//==============================================================================
/*  ANY CUE UNDER A PAD, IN A CART (namespace draft §74, AQN, AQU, AQV): a
    cart's bank holds what a press can start - here a start cue, which fires
    the show list's memo - and a hand that is not a strip presses by name. */
namespace
{
    struct CartPads
    {
        std::string cart, bank, fires, sound, loose;
    };

    CartPads cartPadsIn (Rig& rig)
    {
        CartPads pads;
        pads.cart = rig.document.createList ("Cart", {}, { { "kind", "cart" } }).id;
        pads.bank = rig.document.createCue (pads.cart, 0, "group", "Pads").id;
        rig.set ("/godot/cue/" + pads.bank + "/mode", "sampler");

        pads.fires = rig.document.createCue (pads.bank, 0, "start", "Fires after").id;
        rig.set ("/godot/cue/" + pads.fires + "/target", rig.after);

        pads.sound = rig.document.createCue (pads.bank, 1, "media", "Door").id;
        rig.set ("/godot/cue/" + pads.sound + "/file", "door.wav");

        //  And one at the cart's top level, on no strip.
        pads.loose = rig.document.createCue (pads.cart, 1, "start", "Loose").id;
        rig.set ("/godot/cue/" + pads.loose + "/target", rig.after);

        rig.membersOf[pads.bank] = { pads.fires, pads.sound };
        return pads;
    }
}

TEST_CASE ("cart: a pad fires a cue that is not a sound, and the bank arms it again for the next press")
{
    Rig rig;
    const auto pads = cartPadsIn (rig);

    REQUIRE (rig.tickUntil ([&] { return armedOnItsStrips (rig, pads.bank); }));
    CHECK (rig.document.findById (pads.fires).hasType ("Start"));

    const auto first = rig.liveRunOf (pads.fires)->id;
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    REQUIRE (rig.tickUntil ([&] { return rig.runsOf (rig.after) == 1u; }));

    //  Done at once, and armed again on its strip, a run of its own.
    REQUIRE (rig.tickUntil ([&]
                            {
                                const auto* again = rig.liveRunOf (pads.fires);
                                return again != nullptr && again->id != first && rig.holds (again, rig.strips[0]);
                            }));
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    CHECK (rig.tickUntil ([&] { return rig.runsOf (rig.after) == 2u; }));

    //  A memo is no pad, even in a cart: it starts nothing.
    const auto memo = rig.document.createCue (pads.bank, 2, "memo", "A note");
    CHECK_FALSE (memo.ok);
}

TEST_CASE ("cart: cue.press presses a bank's member at its velocity and fires any other cue, standby still")
{
    Rig rig;
    const auto pads = cartPadsIn (rig);
    rig.set ("/godot/cue/" + pads.sound + "/velocity", "true");

    REQUIRE (rig.tickUntil ([&] { return armedOnItsStrips (rig, pads.bank); }));
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();

    //  A member, at the top of its velocity: nought decibels, asked to start.
    CHECK (rig.send ("cue.press", { osc::Value::string (pads.sound), osc::Value::int32 (127) }).rejected == 0);
    const auto* door = rig.liveRunOf (pads.sound);
    REQUIRE (door != nullptr);
    CHECK (door->launchRequested);
    CHECK (std::abs (door->trim) < 1.0e-9);

    //  A cue on no strip is fired, as cue.fire fires it.
    CHECK (rig.send ("cue.press", { osc::Value::string (pads.loose) }).rejected == 0);
    CHECK (rig.tickUntil ([&] { return rig.runsOf (rig.after) == 1u; }));

    //  A velocity no pad sends is refused; a cue that is not there too.
    CHECK (rig.send ("cue.press", { osc::Value::string (pads.loose), osc::Value::int32 (200) }).rejected == 1);
    CHECK (rig.send ("cue.release", { osc::Value::string ("ZZZZZZZZ") }).rejected == 1);

    //  Letting go of a cue on no strip lets go of nothing, and is no mistake.
    CHECK (rig.send ("cue.release", { osc::Value::string (pads.loose) }).rejected == 0);

    //  Nothing moved the show list's pointer.
    CHECK (rig.document.getAttribute (cue::standbyAddressOf (rig.listId)).value_or ("x").empty());
}

TEST_CASE ("cart: a hold member pressed by name or by a trigger stops when it is let go")
{
    Rig rig;
    const auto pads = cartPadsIn (rig);
    rig.set ("/godot/cue/" + pads.sound + "/release", "hold");

    REQUIRE (rig.tickUntil ([&] { return armedOnItsStrips (rig, pads.bank); }));
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();

    //  By name: pressed, sounding, let go - it is asked to stop.
    rig.send ("cue.press", { osc::Value::string (pads.sound) });
    rig.sound (pads.sound);
    rig.send ("cue.release", { osc::Value::string (pads.sound) });
    REQUIRE (rig.liveRunOf (pads.sound) != nullptr);
    CHECK (rig.liveRunOf (pads.sound)->stopAsked);

    const auto pressed = rig.liveRunOf (pads.sound)->id;
    rig.silence (pads.sound);
    REQUIRE (rig.tickUntil ([&]
                            {
                                const auto* again = rig.liveRunOf (pads.sound);
                                return again != nullptr && again->id != pressed && rig.holds (again, rig.strips[1]);
                            }));
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();

    //  By a trigger, and its key let go.
    const auto trigger = rig.document.createTrigger (pads.sound, "osc");
    REQUIRE (trigger.ok);
    rig.send ("trigger.fire", { osc::Value::string (trigger.id) });
    rig.sound (pads.sound);
    rig.send ("trigger.release", { osc::Value::string (trigger.id) });
    REQUIRE (rig.liveRunOf (pads.sound) != nullptr);
    CHECK (rig.liveRunOf (pads.sound)->stopAsked);
}

TEST_CASE ("dyn: a cue's own dynamics ride its arm, follow an edit while it sounds, and its run says what they took off")
{
    /*  Namespace draft 141, SC.7: the stage's rows read through the schema
        as the EQ's, carried by the arm with their key resolved as an insert's,
        pushed again when an edit moves them under a sounding cue; and
        run/reduction, a meter's readout, published a tick at a time. */
    Rig rig;
    const auto& members = rig.membersOf[rig.bankA];
    const auto cue = members[0];
    const auto input = rig.document.createInput (1).id;

    rig.set ("/godot/cue/" + cue + "/dynOn", "true");
    rig.set ("/godot/cue/" + cue + "/dynThreshold", "-30");
    rig.set ("/godot/cue/" + cue + "/dynGateOn", "true");
    rig.set ("/godot/cue/" + cue + "/dynKey", input);

    rig.arm (rig.bankA);

    const auto armed = std::find_if (rig.audio.everyArm.begin(), rig.audio.everyArm.end(),
                                     [&rig, &cue] (const cue::ArmRequest& request)
                                     {
                                         const auto* run = rig.runs.find (request.runId);
                                         return run != nullptr && run->cue == cue;
                                     });
    REQUIRE (armed != rig.audio.everyArm.end());
    CHECK (armed->dyn.on);
    CHECK (armed->dyn.gateOn);
    CHECK (armed->dyn.thresholdDb == doctest::Approx (-30.0f));
    CHECK (armed->dyn.ratio == doctest::Approx (4.0f));                 // the table's, never written
    CHECK (armed->dynKey.kind == audio::KeySource::Kind::input);

    //  The other members, never touched: off, and no key.
    for (const auto& request : rig.audio.everyArm)
        if (const auto* run = rig.runs.find (request.runId); run != nullptr && run->cue != cue)
        {
            CHECK_FALSE (request.dyn.on);
            CHECK (request.dynKey.isNone());
        }

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]), osc::Value::int32 (100) });
    rig.sound (cue);

    const auto* run = rig.liveRunOf (cue);
    REQUIRE (run != nullptr);
    const auto runId = run->id;
    const auto track = run->track;

    //  An edit under the sounding cue: its numbers and its key pushed.
    rig.set ("/godot/cue/" + cue + "/dynThreshold", "-10");
    rig.set ("/godot/cue/" + cue + "/dynKey", "self");
    rig.tickOnce();
    REQUIRE (rig.audio.dynSet.count (track) == 1);
    CHECK (rig.audio.dynSet[track].thresholdDb == doctest::Approx (-10.0f));
    CHECK (rig.audio.dynKeys[track].kind == audio::KeySource::Kind::self);

    //  What it took off, a tick at a time, to a tenth.
    rig.audio.reductions[track] = -6.54f;
    rig.tickOnce();
    CHECK (rig.runs.find (runId)->reduction == doctest::Approx (-6.54).epsilon (1e-3));
    CHECK (osc::parseDouble (rig.published ("/godot/run/" + runId + "/reduction")).value_or (0.0) == doctest::Approx (-6.5));

    //  dyn.reset: the stage off, every number the table's - and its key kept.
    CHECK (rig.send ("dyn.reset", { osc::Value::string (cue) }).applied == 1);
    CHECK (rig.published ("/godot/cue/" + cue + "/dynOn") == "false");
    CHECK (osc::parseDouble (rig.published ("/godot/cue/" + cue + "/dynThreshold")).value_or (0.0) == doctest::Approx (-20.0));
    CHECK (rig.published ("/godot/cue/" + cue + "/dynGateOn") == "false");
    CHECK (rig.published ("/godot/cue/" + cue + "/dynKey") == "self");
    rig.tickOnce();
    CHECK_FALSE (rig.audio.dynSet[track].on);

    //  (One step of the history: UndoTests, whose rig opens a transaction per command.)

    //  And dyn.reset refuses what has no stage.
    CHECK (rig.send ("dyn.reset", { osc::Value::string (rig.bankA) }).rejected == 1);
}

//==============================================================================
/*  A POOL ON A STRIP (namespace draft §168, BQS-BRE): a group of mode `pool`
    inside a bank, several clips on the one strip it takes. Its own run holds
    the strip, its members wait armed under it, and each press plays the next.
    Sequential only here: a shuffled pool is P.3's. */
namespace
{
    struct PoolBank
    {
        /*  A bank at the end of the list - `before` ordinary members, then the
            pool of `count` sounds - so the pool is on the strip after theirs. */
        PoolBank (Rig& rigToUse, int count, int before = 0) : rig (rigToUse)
        {
            bank = rig.group ("Hits", 3, before);

            const auto made = rig.document.createCue (bank, before, "group", "Pool", {}, { { "mode", "pool" } });
            REQUIRE (made.ok);
            id = made.id;
            strip = rig.strips[static_cast<std::size_t> (before)];

            for (int i = 0; i < count; ++i)
            {
                const auto member = rig.document.createCue (id, i, "media", "Hit " + std::to_string (i));
                REQUIRE (member.ok);
                rig.set ("/godot/cue/" + member.id + "/file", "hit" + std::to_string (i) + ".wav");
                members.push_back (member.id);
            }
        }

        /*  GO on the bank, and every member of the pool armed under its run -
            their arms landed unless the case wants them still on the way. */
        void arm (bool land = true)
        {
            REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), bank).ok);
            rig.tickOnce();
            rig.send ("go");

            REQUIRE (rig.tickUntil ([this]
                                    {
                                        return std::all_of (members.begin(), members.end(),
                                                            [this] (const std::string& m)
                                                            { return rig.liveRunOf (m) != nullptr; });
                                    }));

            if (land)
                rig.audio.completeArms (rig.engine);

            rig.tickOnce();
            rig.tickOnce();
        }

        const cue::Run* run() const { return rig.liveRunOf (id); }

        const cue::Run* member (std::size_t i) const { return rig.liveRunOf (members[i]); }

        bool asked (std::size_t i) const
        {
            const auto* found = member (i);
            return found != nullptr && found->launchRequested;
        }

        Engine::TickResult press (const std::string& from = "cli")
        {
            return rig.send ("strip.press", { osc::Value::string (strip) }, from);
        }

        Engine::TickResult release (const std::string& from)
        {
            return rig.send ("strip.release", { osc::Value::string (strip) }, from);
        }

        /*  Its clip reaches its end, and the member is armed again under the
            pool for the next round. */
        void playedOut (std::size_t i)
        {
            const auto old = member (i)->id;
            rig.silence (members[i]);

            REQUIRE (rig.tickUntil ([this, i, &old]
                                    {
                                        const auto* again = member (i);
                                        return again != nullptr && again->id != old;
                                    }));

            rig.audio.completeArms (rig.engine);
            rig.tickOnce();
            rig.tickOnce();
        }

        Rig& rig;
        std::string bank;
        std::string id;
        std::string strip;
        std::vector<std::string> members;
    };
}

TEST_CASE ("sampler: a pool takes one strip in its place among the members, and its members take none (§168, BQT)")
{
    Rig rig;
    PoolBank pool { rig, 3, 1 };
    const auto single = rig.membersOf[pool.bank][0];

    //  Placed before the bank is armed: the member first, the pool on the strip after it; the pool's own, none.
    CHECK (rig.published ("/godot/cue/" + single + "/stripNow") == rig.strips[0]);
    CHECK (rig.published ("/godot/cue/" + pool.id + "/stripNow") == rig.strips[1]);

    for (const auto& member : pool.members)
        CHECK (rig.published ("/godot/cue/" + member + "/stripNow").empty());

    pool.arm();

    //  THE POOL'S RUN HOLDS THE STRIP, at nought, and is never fired: armed, no job, nothing launched.
    const auto* holder = pool.run();
    REQUIRE (holder != nullptr);
    CHECK (holder->pool.on);
    CHECK (holder->sampler);
    CHECK (rig.holds (holder, rig.strips[1]));
    CHECK (holder->state == cue::runState::armed);
    CHECK (std::abs (holder->trim) < 1.0e-9);
    CHECK (rig.holds (rig.liveRunOf (single), rig.strips[0]));
    CHECK (rig.published ("/godot/slot/" + rig.strips[1] + "/cue") == pool.id);
    CHECK (rig.published ("/godot/slot/" + rig.strips[1] + "/holder") == holder->id);

    //  EVERY MEMBER ARMED UNDER IT, a voice each and no strip (BQX).
    for (std::size_t i = 0; i < pool.members.size(); ++i)
    {
        INFO ("member " << i);
        const auto* member = pool.member (i);
        REQUIRE (member != nullptr);
        CHECK (member->parent == holder->id);
        CHECK (member->sampler);
        CHECK (member->strip.empty());
        CHECK_FALSE (rig.holds (member, rig.strips[1]));
        CHECK (member->track >= 0);
        CHECK (member->state == cue::runState::armed);
    }

    //  A pin on the pool moves it; a pin on a member of it is not read.
    rig.set ("/godot/cue/" + pool.id + "/strip", rig.strips[5]);
    rig.set ("/godot/cue/" + pool.members[0] + "/strip", rig.strips[6]);
    CHECK (rig.published ("/godot/cue/" + pool.id + "/stripNow") == rig.strips[5]);
    CHECK (rig.published ("/godot/cue/" + pool.members[0] + "/stripNow").empty());

    //  And nothing launched itself.
    for (int n = 0; n < 20; ++n)
        rig.tickOnce();

    CHECK (rig.audio.launched.empty());
}

TEST_CASE ("sampler: each press of a pool's strip plays its next member, and after the last the first again (§168, BQT)")
{
    Rig rig;
    PoolBank pool { rig, 3 };
    pool.arm();

    for (const std::size_t expected : { 0u, 1u, 2u, 0u })
    {
        INFO ("press for member " << expected);
        pool.press();

        for (std::size_t i = 0; i < pool.members.size(); ++i)
            CHECK (pool.asked (i) == (i == expected));

        rig.sound (pool.members[expected]);
        pool.playedOut (expected);
    }

    //  The pool's run is the same one throughout: its members come and go under it.
    CHECK (rig.runsOf (pool.id) == 1u);
    CHECK (rig.runsOf (pool.members[0]) == 3u);
}

TEST_CASE ("sampler: a pool's earlier clip plays out under the next, or goes out over its release fade (§168, BQP)")
{
    SUBCASE ("playOut, the default: both sound")
    {
        Rig rig;
        PoolBank pool { rig, 3 };
        pool.arm();

        pool.press();
        rig.sound (pool.members[0]);
        pool.press();
        rig.sound (pool.members[1]);

        CHECK (pool.member (0)->state == cue::runState::playing);
        CHECK (pool.member (1)->state == cue::runState::playing);
    }

    SUBCASE ("release: the earlier one fades as the next starts")
    {
        Rig rig;
        PoolBank pool { rig, 3 };
        rig.set ("/godot/cue/" + pool.id + "/earlier", "release");
        pool.arm();

        pool.press();
        rig.sound (pool.members[0]);
        const auto first = pool.member (0)->id;

        pool.press();
        CHECK (rig.runs.find (first)->state == cue::runState::stopping);
        CHECK (pool.asked (1));

        //  Over its fade, and then gone - and armed again under the pool.
        REQUIRE (rig.tickUntil ([&rig, &first] { return rig.runs.find (first)->isFinished(); }));
        REQUIRE (rig.tickUntil ([&pool, &first]
                                {
                                    const auto* again = pool.member (0);
                                    return again != nullptr && again->id != first;
                                }));
    }
}

TEST_CASE ("sampler: a pool's member picked while it still sounds answers its own second press (§168, BRE)")
{
    Rig rig;
    PoolBank pool { rig, 3 };
    rig.set ("/godot/cue/" + pool.members[1] + "/secondPress", "noop");
    rig.set ("/godot/cue/" + pool.members[2] + "/secondPress", "stop");
    pool.arm();

    for (std::size_t i = 0; i < 3; ++i)
    {
        pool.press();
        rig.sound (pool.members[i]);
    }

    const auto restartRun = pool.member (0)->id;
    const auto stopsBefore = rig.audio.stopped.size();

    //  restart, the default: the same run, from the top.
    pool.press();
    CHECK (pool.member (0)->id == restartRun);
    CHECK (rig.audio.stopped.size() == stopsBefore + 1);

    //  noop: nothing.
    pool.press();
    CHECK (pool.member (1)->state == cue::runState::playing);

    //  stop: its release fade, and the clip goes.
    pool.press();
    CHECK (pool.member (2)->state == cue::runState::stopping);
}

TEST_CASE ("sampler: a pool's hold member is let go by the hand that pressed it, and a play-out member is not (§168)")
{
    Rig rig;
    PoolBank pool { rig, 2 };
    rig.set ("/godot/cue/" + pool.members[0] + "/release", "hold");
    pool.arm();

    pool.press ("window");
    rig.sound (pool.members[0]);
    const auto held = pool.member (0)->id;
    CHECK (rig.runs.find (held)->held);
    CHECK (rig.runs.find (held)->heldBy == "window");

    //  Another hand's release lets go of nothing.
    pool.release ("surface:OTHER");
    CHECK (rig.runs.find (held)->held);
    CHECK (rig.runs.find (held)->state == cue::runState::playing);

    //  The hand that pressed it: its release fade.
    pool.release ("window");
    CHECK (rig.runs.find (held)->state == cue::runState::stopping);

    //  The next press plays the play-out member, and its hand coming up leaves it sounding.
    pool.press ("window");
    rig.sound (pool.members[1]);
    pool.release ("window");
    CHECK (pool.member (1)->state == cue::runState::playing);
    CHECK_FALSE (pool.member (1)->held);
}

TEST_CASE ("sampler: a pool is pressed by name and by its trigger, and its member's own press leaves the pool where it was (§168, BRA)")
{
    Rig rig;
    PoolBank pool { rig, 3 };

    const auto trigger = rig.document.createTrigger (pool.id, "osc");
    REQUIRE (trigger.ok);

    //  No bank armed, no strip: both refused as a member is.
    CHECK (rig.send ("cue.press", { osc::Value::string (pool.id) }).rejected == 1);
    CHECK (rig.engine.lastError().find ("needs-strip") != std::string::npos);
    CHECK (rig.send ("cue.press", { osc::Value::string (pool.members[0]) }).rejected == 1);
    CHECK (rig.engine.lastError().find ("needs-strip") != std::string::npos);

    pool.arm();

    //  A MEMBER'S OWN PRESS PLAYS THAT MEMBER, and the pool does not move on.
    CHECK (rig.send ("cue.press", { osc::Value::string (pool.members[2]) }).rejected == 0);
    CHECK (pool.asked (2));
    CHECK_FALSE (pool.asked (0));
    CHECK (pool.run()->pool.next == 0u);

    //  The pool by name: its next member, the first.
    CHECK (rig.send ("cue.press", { osc::Value::string (pool.id) }).rejected == 0);
    CHECK (pool.asked (0));
    CHECK_FALSE (pool.asked (1));

    //  A trigger on the pool's row: the next after that.
    CHECK (rig.send ("trigger.fire", { osc::Value::string (trigger.id) }).rejected == 0);
    CHECK (pool.asked (1));

    //  Fired by name, the same press: one run each, nothing fired as a macro.
    CHECK (rig.runsOf (pool.id) == 1u);
    CHECK (pool.run()->state == cue::runState::armed);
}

TEST_CASE ("sampler: a pool's strip is a trim over every member it sounds, each at its own level (§168, BQZ)")
{
    Rig rig;
    PoolBank pool { rig, 2 };
    rig.set ("/godot/cue/" + pool.members[0] + "/initialLevel", "-6");
    rig.set ("/godot/cue/" + pool.members[1] + "/initialLevel", "-3");
    pool.arm();

    pool.press ("window");
    rig.sound (pool.members[0]);
    pool.press ("window");
    rig.sound (pool.members[1]);

    rig.send ("node.set", { osc::Value::string ("/godot/run/" + pool.run()->id + "/trim"), osc::Value::float64 (-10.0) },
              "window");
    rig.tickOnce();

    const auto* first = pool.member (0);
    const auto* second = pool.member (1);
    REQUIRE (first != nullptr);
    REQUIRE (second != nullptr);

    CHECK (first->level == doctest::Approx (-16.0));
    CHECK (second->level == doctest::Approx (-13.0));
    CHECK (rig.audio.levels[first->track] == doctest::Approx (-16.0));
    CHECK (rig.audio.levels[second->track] == doctest::Approx (-13.0));

    //  And the strip's meter is the loudest of what sounds under it.
    rig.audio.peaks[second->track] = 0.5f;
    rig.tickOnce();
    CHECK (pool.run()->meter == doctest::Approx (-6.0206).epsilon (1e-3));
}

//==============================================================================
/*  A POOL SHUFFLED, RIDDEN AND READ (namespace draft §168, P.3): the shuffle
    groups already have, drawn ahead by the hook and taken by the presses; the
    pool's fader starting, riding and stopping its clips; what its strip and
    its run say. Then its lifetimes (P.4): takeover, a lost strip and the
    refresh, a cart, Esc and double Esc, Doh!, Pause, a solo. */
namespace
{
    /*  Each of `presses` presses of the pool's strip, sounded: the member it
        played, by its place among the pool's. */
    std::vector<std::size_t> playedBy (Rig& rig, PoolBank& pool, int presses)
    {
        std::vector<std::size_t> played;

        for (int n = 0; n < presses; ++n)
        {
            pool.press();
            const auto* run = pool.run();
            REQUIRE (run != nullptr);

            const auto at = std::find (pool.members.begin(), pool.members.end(), run->pool.lastStartedCue);
            REQUIRE (at != pool.members.end());
            played.push_back (static_cast<std::size_t> (at - pool.members.begin()));
            rig.sound (run->pool.lastStartedCue);
        }

        return played;
    }

    /*  Every round of `played` - `count` presses each - plays every member
        once, and no round begins with the member the one before ended on. */
    void everyOnceARound (const std::vector<std::size_t>& played, std::size_t count)
    {
        for (std::size_t from = 0; from + count <= played.size(); from += count)
        {
            INFO ("round from press " << from);
            std::vector<std::size_t> round (played.begin() + static_cast<std::ptrdiff_t> (from),
                                            played.begin() + static_cast<std::ptrdiff_t> (from + count));
            std::sort (round.begin(), round.end());

            for (std::size_t i = 0; i < count; ++i)
                CHECK (round[i] == i);

            if (from > 0)
                CHECK (played[from] != played[from - 1]);
        }
    }

    /*  `Rig::arm` for a pool's bank, by GO from a pointer parked through the
        command, so a replay is given the pointer too. */
    void armPoolByGo (Rig& rig, PoolBank& pool)
    {
        goOn (rig, pool.bank);

        REQUIRE (rig.tickUntil ([&pool]
                                {
                                    return std::all_of (pool.members.begin(), pool.members.end(),
                                                        [&pool] (const std::string& m)
                                                        { return pool.rig.liveRunOf (m) != nullptr; });
                                }));

        rig.audio.completeArms (rig.engine);
        rig.tickOnce();
        rig.tickOnce();
    }

    const std::map<std::string, double> poolLengths { { "hit0.wav", 30.0 }, { "hit1.wav", 30.0 },
                                                      { "hit2.wav", 30.0 }, { "hit3.wav", 30.0 } };

    /*  A transport cue after the pool's bank, at the foot of the list, aimed
        at `target`: GO on it leaves the pointer past the bank, so nothing
        makes the bank ready again behind the stop. */
    std::string stopAfterPool (Rig& rig, const std::string& target)
    {
        const auto stop = rig.document.createCue (rig.listId, 4, "transport", "Disarm").id;
        rig.set ("/godot/cue/" + stop + "/target", target);
        return stop;
    }
}

TEST_CASE ("sampler: a shuffled pool plays every member once a round, never one twice across a boundary, in its seed's order (§168, BQV)")
{
    const auto playedWith = [] (const char* seed)
    {
        Rig rig;
        PoolBank pool { rig, 4 };
        rig.set ("/godot/cue/" + pool.id + "/selection", "shuffle");
        rig.set ("/godot/cue/" + pool.id + "/seed", seed);
        pool.arm();

        //  A whole round queued ahead of the first press, drawn by the hook and recorded.
        REQUIRE (pool.run() != nullptr);
        CHECK (pool.run()->pool.round.size() == 4u);
        CHECK (pool.run()->iteration == 1);

        auto played = playedBy (rig, pool, 16);

        //  Never more than two rounds queued: one drawn as soon as a press takes the queue below a round.
        CHECK (pool.run()->pool.round.size() >= 4u);
        CHECK (pool.run()->pool.round.size() < 8u);
        return played;
    };

    const auto seven = playedWith ("7");
    everyOnceARound (seven, 4);

    /*  AND EACH ROUND ITS OWN DRAW (2026-12-15): a pool hashes its seed and
        its round apart, so round two is not round one's stream one draw on.
        Of three clips, the four orders a round may have after the one before
        (never its last first) are equally likely: a quarter of 24 seeds
        repeating their first round is six; ten is the bound. */
    auto repeats = 0;

    for (int seed = 1; seed <= 24; ++seed)
    {
        Rig rig;
        PoolBank pool { rig, 3 };
        rig.set ("/godot/cue/" + pool.id + "/selection", "shuffle");
        rig.set ("/godot/cue/" + pool.id + "/seed", std::to_string (seed));
        pool.arm();

        const auto order = playedBy (rig, pool, 6);
        REQUIRE (order.size() == 6u);

        if (std::equal (order.begin(), order.begin() + 3, order.begin() + 3))
            ++repeats;
    }

    INFO ("first round repeated as the second for " << repeats << " seeds of 24");
    CHECK (repeats <= 10);

    //  THE SEED IS THE ORDER: the same seed, the same night; another seed, another.
    CHECK (playedWith ("7") == seven);
    CHECK (playedWith ("11") != seven);

    //  And it is a shuffle, not the members as written.
    CHECK (seven != std::vector<std::size_t> { 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1, 2, 3 });

    //  Unseeded, a fresh order still keeps the rule.
    everyOnceARound (playedWith ("0"), 4);
}

TEST_CASE ("sampler: a shuffled pool's order is read back from its records on replay, nothing drawn (§168, BQV)")
{
    Rig rig;
    rig.runner.setMediaDurations (&poolLengths);
    PoolBank pool { rig, 4 };
    rig.set ("/godot/cue/" + pool.id + "/selection", "shuffle");
    armPoolByGo (rig, pool);

    const auto played = playedBy (rig, pool, 10);
    everyOnceARound (played, 4);

    const auto* session = pool.run();
    REQUIRE (session != nullptr);
    CHECK (session->seed != 0);
    CHECK (lastApplied (rig, "run.round").size() == 6u);     // the run, the seed, four members

    /*  THE SAME SHOW AND ITS RECORDS, no audio and no hooks: the pool's run at
        the same place in the same queue, every press on the same member. */
    const auto show = doc::CanonicalXml::write (rig.document);
    const auto original = LogFile::parse (rig.engine.log().contents());
    REQUIRE (original.errors.empty());

    Rig fresh;
    fresh.runner.setPlayer (nullptr);
    REQUIRE (doc::CanonicalXml::read (show, fresh.document).ok);
    fresh.runner.setMediaDurations (&poolLengths);

    const auto result = replay (fresh.engine, original);

    for (const auto& mismatch : result.mismatches)
        MESSAGE (mismatch);

    CHECK (result.ok);

    const auto* again = fresh.runs.find (session->id);
    REQUIRE (again != nullptr);
    CHECK (again->pool.round == session->pool.round);
    CHECK (again->pool.lastStartedCue == session->pool.lastStartedCue);
    CHECK (again->iteration == session->iteration);
    CHECK (again->seed == session->seed);

    for (const auto& run : rig.runs.all())
        if (run.parent == session->id)
        {
            INFO ("member run " << run.id << " of " << run.cue);
            const auto* member = fresh.runs.find (run.id);
            REQUIRE (member != nullptr);
            CHECK (member->launchRequestedAtTick == run.launchRequestedAtTick);
        }
}

TEST_CASE ("sampler: a pool's fader starts its next clip from a touch, rides while one sounds, and its fader-stop lets a hold clip go (§168, BQZ)")
{
    Rig rig;
    PoolBank pool { rig, 2 };
    rig.set ("/godot/cue/" + pool.members[0] + "/release", "hold");
    pool.arm();

    const auto trim = "/godot/run/" + pool.run()->id + "/trim";

    //  A HAND LANDS ON THE IDLE POOL'S FADER: its next clip starts, held by the fader's hand.
    rig.send ("node.touch", { osc::Value::string (trim) }, "surface:DESK");
    rig.tickOnce();
    CHECK (pool.asked (0));
    CHECK_FALSE (pool.asked (1));
    CHECK (pool.member (0)->held);
    CHECK (pool.member (0)->heldBy == origin::engine);

    rig.sound (pool.members[0]);
    const auto held = pool.member (0)->id;

    //  A RIDE while it sounds: the pool's trim moves, and nothing else starts.
    rig.send ("node.set", { osc::Value::string (trim), osc::Value::float64 (-20.0) }, "surface:DESK");
    rig.tickOnce();
    rig.tickOnce();
    CHECK_FALSE (pool.asked (1));
    CHECK (pool.run()->trim == doctest::Approx (-20.0));
    CHECK (rig.runs.find (held)->state == cue::runState::playing);

    //  A DIP TO THE BOTTOM WHILE TOUCHED is a ride too; LET GO THERE, the fader-stop.
    rig.send ("node.set", { osc::Value::string (trim), osc::Value::float64 (-120.0) }, "surface:DESK");
    rig.tickOnce();
    CHECK (rig.runs.find (held)->state == cue::runState::playing);

    rig.send ("node.release", { osc::Value::string (trim) }, "surface:DESK");
    rig.tickOnce();
    CHECK (rig.runs.find (held)->state == cue::runState::stopping);

    //  Gone, and armed again under the pool; the hand landing again starts the next member.
    REQUIRE (rig.tickUntil ([&] { return rig.runs.find (held)->isFinished(); }));
    REQUIRE (rig.tickUntil ([&] { return pool.member (0) != nullptr; }));
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();

    rig.send ("node.set", { osc::Value::string (trim), osc::Value::float64 (-6.0) }, "window");
    rig.send ("node.touch", { osc::Value::string (trim) }, "surface:DESK");
    rig.tickOnce();
    CHECK (pool.asked (1));
    CHECK_FALSE (pool.asked (0));

    //  A PLAY-OUT CLIP's fader-stop is a mute: it plays on under the closed fader.
    rig.sound (pool.members[1]);
    rig.send ("node.set", { osc::Value::string (trim), osc::Value::float64 (-120.0) }, "surface:DESK");
    rig.send ("node.release", { osc::Value::string (trim) }, "surface:DESK");
    rig.tickOnce();
    rig.tickOnce();
    CHECK (pool.member (1)->state == cue::runState::playing);
}

TEST_CASE ("sampler: a pool's strip and its run say what its clips do, which it last started and which plays next (§168)")
{
    Rig rig;
    PoolBank pool { rig, 3 };
    pool.arm();

    const auto poolRun = pool.run()->id;
    const auto slot = "/godot/slot/" + pool.strip + "/";
    const auto run = "/godot/run/" + poolRun + "/";

    //  Armed, nothing started: every member in order, the first next.
    CHECK (rig.published (slot + "word") == "armed");
    CHECK (rig.published (run + "member").empty());
    CHECK (rig.published (run + "round") == pool.members[0] + " " + pool.members[1] + " " + pool.members[2]);

    //  Pressed: the strip plays, the member is the first, the next is the second.
    pool.press ("window");
    rig.sound (pool.members[0]);
    CHECK (rig.published (slot + "word") == "playing");
    CHECK (rig.published (run + "member") == pool.members[0]);
    CHECK (rig.published (run + "round") == pool.members[1] + " " + pool.members[2] + " " + pool.members[0]);

    //  THE RUN PANE: how many clips, and which plays next, by name.
    const auto rows = client::model::readRuns (*rig.snapshot);
    const auto found = std::find_if (rows.begin(), rows.end(),
                                     [&poolRun] (const client::model::RunRow& row) { return row.id == poolRun; });
    REQUIRE (found != rows.end());
    INFO (found->samplerWords);
    CHECK (says (found->samplerWords, "on 1"));
    CHECK (says (found->samplerWords, "3 clips"));
    CHECK (says (found->samplerWords, "next: "));
    CHECK (says (found->samplerWords, "Hit 1"));

    //  Its clip ended: the strip is armed again, and still says what it played last.
    pool.playedOut (0);
    CHECK (rig.published (slot + "word") == "armed");
    CHECK (rig.published (run + "member") == pool.members[0]);
}

TEST_CASE ("sampler: a pool in a bank another bank takes over lets its strip go at once when idle, and after its clip when sounding (§168, P.4)")
{
    SUBCASE ("idle: ended at once, its strip the new bank's")
    {
        Rig rig;
        PoolBank pool { rig, 2 };
        rig.set ("/godot/cue/" + rig.bankB + "/takeover", "group");
        pool.arm();

        rig.arm (rig.bankB);
        REQUIRE (rig.tickUntil ([&] { return pool.run() == nullptr; }));
        CHECK (rig.tickUntil ([&] { return rig.holds (rig.liveRunOf (rig.membersOf[rig.bankB][0]), rig.strips[0]); }));

        for (const auto& member : pool.members)
            CHECK (rig.liveRunOf (member) == nullptr);
    }

    SUBCASE ("sounding: it plays out, one holder, and hands the strip over when its clip ends")
    {
        Rig rig;
        PoolBank pool { rig, 2 };
        rig.set ("/godot/cue/" + rig.bankB + "/takeover", "group");
        pool.arm();
        pool.press();
        rig.sound (pool.members[0]);

        rig.arm (rig.bankB);

        for (int n = 0; n < 10; ++n)
            rig.tickOnce();

        REQUIRE (pool.run() != nullptr);
        CHECK (rig.holds (pool.run(), rig.strips[0]));
        CHECK (pool.member (0)->state == cue::runState::playing);
        CHECK_FALSE (rig.holds (rig.liveRunOf (rig.membersOf[rig.bankB][0]), rig.strips[0]));

        //  Pressed while closing: nothing new.
        pool.press();
        CHECK_FALSE (pool.asked (1));

        rig.silence (pool.members[0]);
        REQUIRE (rig.tickUntil ([&] { return pool.run() == nullptr; }));
        CHECK (rig.tickUntil ([&] { return rig.holds (rig.liveRunOf (rig.membersOf[rig.bankB][0]), rig.strips[0]); }));
    }
}

TEST_CASE ("sampler: a pool's strip taken by another bank is won back by a refresh where the pool was, and a new arm starts it at its first clip (§168, BQW)")
{
    /*  A clip of its own on the first strip, the pool on the second - so the
        bank still holds a strip when the pool's is taken, and stays armed. */
    Rig rig;
    PoolBank pool { rig, 3, 1 };
    rig.set ("/godot/cue/" + rig.bankB + "/takeover", "strip");
    rig.set ("/godot/cue/" + rig.membersOf[rig.bankB][0] + "/strip", pool.strip);
    rig.set ("/godot/cue/" + rig.membersOf[rig.bankB][1] + "/strip", rig.strips[5]);
    pool.arm();

    for (std::size_t i = 0; i < 2; ++i)
    {
        pool.press();
        rig.sound (pool.members[i]);
        pool.playedOut (i);
    }

    const auto first = pool.run()->id;
    CHECK (pool.run()->pool.next == 2u);

    //  BANK B LANDS ON THE POOL'S STRIP: the idle pool is ended, and the strip is B's.
    rig.arm (rig.bankB);
    REQUIRE (rig.tickUntil ([&] { return pool.run() == nullptr; }));
    REQUIRE (rig.tickUntil ([&] { return rig.holds (rig.liveRunOf (rig.membersOf[rig.bankB][0]), pool.strip); }));
    REQUIRE (rig.liveRunOf (pool.bank) != nullptr);

    //  Nothing of the pool is armed again while the strip is lost.
    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    CHECK (pool.run() == nullptr);

    //  B goes; GO on the pool's bank, still armed, is a refresh: the strip claimed back, the pool where it was.
    rig.send ("run.kill", { osc::Value::string (rig.liveRunOf (rig.bankB)->id) });
    REQUIRE (rig.tickUntil ([&] { return rig.liveRunOf (rig.bankB) == nullptr; }));

    const auto bankRun = rig.liveRunOf (pool.bank)->id;
    REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), pool.bank).ok);
    rig.tickOnce();
    rig.send ("go");

    REQUIRE (rig.tickUntil ([&] { return pool.run() != nullptr && rig.holds (pool.run(), pool.strip); }));
    CHECK (rig.liveRunOf (pool.bank)->id == bankRun);
    CHECK (pool.run()->id != first);
    CHECK (pool.run()->pool.next == 2u);

    REQUIRE (rig.tickUntil ([&] { return pool.member (2) != nullptr; }));
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();
    rig.tickOnce();
    pool.press();
    CHECK (pool.asked (2));

    //  A NEW ARM - the bank stopped and armed again - starts it at its first member.
    rig.send ("run.kill", { osc::Value::string (bankRun) });
    REQUIRE (rig.tickUntil ([&] { return rig.liveRunOf (pool.bank) == nullptr; }));
    pool.arm();
    CHECK (pool.run()->pool.next == 0u);
    pool.press();
    CHECK (pool.asked (0));
}

TEST_CASE ("sampler: a pool in a cart's bank plays its clips a press each, and is never fired as a macro (§168, §74)")
{
    Rig rig;
    const auto cart = rig.document.createList ("Cart", {}, { { "kind", "cart" } }).id;
    REQUIRE_FALSE (cart.empty());
    const auto bank = rig.document.createCue (cart, 0, "group", "Pads").id;
    rig.set ("/godot/cue/" + bank + "/mode", "sampler");

    const auto made = rig.document.createCue (bank, 0, "group", "Pool", {}, { { "mode", "pool" } });
    REQUIRE (made.ok);

    std::vector<std::string> members;

    for (int i = 0; i < 2; ++i)
    {
        const auto member = rig.document.createCue (made.id, i, "media", "Cheer " + std::to_string (i));
        REQUIRE (member.ok);
        rig.set ("/godot/cue/" + member.id + "/file", "cheer" + std::to_string (i) + ".wav");
        members.push_back (member.id);
    }

    //  Armed as the show opens, its pool on the first strip, its members under it.
    REQUIRE (rig.tickUntil ([&]
                            {
                                const auto* pool = rig.liveRunOf (made.id);
                                return pool != nullptr && rig.holds (pool, rig.strips[0])
                                         && rig.liveRunOf (members[0]) != nullptr && rig.liveRunOf (members[1]) != nullptr;
                            }));
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();
    rig.tickOnce();

    for (std::size_t i = 0; i < 2; ++i)
    {
        INFO ("press " << i);
        rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
        CHECK (rig.liveRunOf (members[i])->launchRequested);
        CHECK (rig.liveRunOf (made.id)->state == cue::runState::armed);
    }

    CHECK (rig.runsOf (made.id) == 1u);
}

TEST_CASE ("sampler: Esc and double Esc end a pool with its bank, nothing left sounding, and the next arm starts at its first clip (§168, P.4)")
{
    for (const auto* level : { "run.stopAll", "run.killAll" })
    {
        INFO (level);
        Rig rig;
        PoolBank pool { rig, 3 };
        pool.arm();

        pool.press();
        rig.sound (pool.members[0]);
        pool.press();
        rig.sound (pool.members[1]);

        const auto poolRun = pool.run()->id;
        rig.send (level);

        REQUIRE (rig.tickUntil ([&] { return rig.liveRunOf (pool.bank) == nullptr; }));
        CHECK (rig.runs.find (poolRun)->isFinished());

        for (const auto& member : pool.members)
            CHECK (rig.liveRunOf (member) == nullptr);

        for (int n = 0; n < 10; ++n)
            rig.tickOnce();

        CHECK (rig.published ("/godot/slot/" + pool.strip + "/word") == "free");

        pool.arm();
        CHECK (pool.run()->pool.next == 0u);
        pool.press();
        CHECK (pool.asked (0));
    }
}

TEST_CASE ("go.doh: a bank holding a pool is armed again with the pool at its first clip, and the pool's clips the GO stopped are said, not put back (§168, BRD)")
{
    Rig rig;
    rig.runner.setMediaDurations (&poolLengths);
    PoolBank pool { rig, 3 };
    const auto stop = stopAfterPool (rig, pool.bank);
    armPoolByGo (rig, pool);

    const auto oldBank = liveIdOf (rig, pool.bank);
    const auto oldPool = pool.run()->id;

    pool.press();
    rig.sound (pool.members[0]);
    pool.press();
    rig.sound (pool.members[1]);

    for (int n = 0; n < 20; ++n)
        rig.tickOnce();

    goOn (rig, stop);
    REQUIRE (rig.tickUntil ([&] { return rig.runs.find (oldBank)->isFinished(); }));

    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    REQUIRE (rig.send ("go.doh").rejected == 0);

    //  The bank armed again, and a new pool's run under it, at its first member, nothing of it sounding.
    REQUIRE_FALSE (liveIdOf (rig, pool.bank).empty());
    CHECK (liveIdOf (rig, pool.bank) != oldBank);
    REQUIRE (rig.tickUntil ([&] { return pool.run() != nullptr && rig.holds (pool.run(), pool.strip); }));
    CHECK (pool.run()->id != oldPool);
    CHECK (pool.run()->pool.next == 0u);
    CHECK (pool.run()->pool.lastStarted.empty());

    REQUIRE (rig.tickUntil ([&] { return pool.member (0) != nullptr && pool.member (1) != nullptr; }));

    for (std::size_t i = 0; i < 3; ++i)
        if (const auto* member = pool.member (i))
            CHECK_FALSE (member->launchRequested);

    INFO (reportOf (rig));
    CHECK (says (reportOf (rig), "armed again"));
    CHECK (says (reportOf (rig), "a pool's clip the GO stopped - not put back"));
    CHECK_FALSE (says (reportOf (rig), "put back where it would be now"));

    replaysTheSame (rig, poolLengths);
}

TEST_CASE ("go.doh: a stop cue aimed at a pool's clip, or at the pool, is said and not put back, the pool armed where it was (§168, BRD)")
{
    SUBCASE ("aimed at a clip: it goes out, is armed again under the pool, and the pool stays where it was")
    {
        Rig rig;
        rig.runner.setMediaDurations (&poolLengths);
        PoolBank pool { rig, 3 };
        const auto stop = stopAfterPool (rig, pool.members[0]);
        armPoolByGo (rig, pool);

        pool.press();
        rig.sound (pool.members[0]);
        const auto clip = pool.member (0)->id;
        const auto poolRun = pool.run()->id;

        goOn (rig, stop);
        REQUIRE (rig.tickUntil ([&] { return rig.runs.find (clip)->isFinished(); }));
        REQUIRE (rig.tickUntil ([&] { return pool.member (0) != nullptr; }));
        CHECK (pool.run()->id == poolRun);
        CHECK (pool.run()->pool.next == 1u);

        REQUIRE (rig.send ("go.doh").rejected == 0);
        rig.tickOnce();
        rig.tickOnce();

        INFO (reportOf (rig));
        CHECK (says (reportOf (rig), "a pool's clip the GO stopped - not put back"));
        CHECK (liveRunsOf (rig, pool.members[0]) == 1u);
        CHECK_FALSE (pool.member (0)->launchRequested);
        CHECK (pool.member (0)->parent == poolRun);
        CHECK (pool.run()->id == poolRun);

        replaysTheSame (rig, poolLengths);
    }

    SUBCASE ("aimed at the pool: its clips go out, and its bank arms it again where it was")
    {
        Rig rig;
        rig.runner.setMediaDurations (&poolLengths);
        PoolBank pool { rig, 3 };
        const auto stop = stopAfterPool (rig, pool.id);
        armPoolByGo (rig, pool);

        pool.press();
        rig.sound (pool.members[0]);
        pool.press();
        rig.sound (pool.members[1]);
        const auto poolRun = pool.run()->id;

        goOn (rig, stop);
        REQUIRE (rig.tickUntil ([&] { return rig.runs.find (poolRun)->isFinished(); }));
        REQUIRE (rig.tickUntil ([&] { return pool.run() != nullptr && rig.holds (pool.run(), pool.strip); }));
        CHECK (pool.run()->pool.next == 2u);

        REQUIRE (rig.send ("go.doh").rejected == 0);
        rig.tickOnce();
        rig.tickOnce();

        INFO (reportOf (rig));
        CHECK (says (reportOf (rig), "a pool's clips the GO stopped - not put back"));
        CHECK (liveRunsOf (rig, pool.id) == 1u);
        CHECK (pool.run()->state == cue::runState::armed);

        replaysTheSame (rig, poolLengths);
    }
}

/*  A POOL FADED OUT (proofread 2026-12-28, 01-cues 7): its clips go down under the
    fade and end with it, as a scene's do; they were cut on its second tick, and
    the cue went on fading nothing. */
TEST_CASE ("sampler: a pool a cue fades out goes down over the fade, its clips with it, and is armed again where it was (proofread 2026-12-28, 01-cues 7)")
{
    for (const auto* kind : { "a stop cue", "a fade cue that stops" })
    {
        CAPTURE (std::string (kind));
        const auto byFade = std::string (kind) == "a fade cue that stops";

        Rig rig;
        rig.runner.setMediaDurations (&poolLengths);
        PoolBank pool { rig, 3 };

        const auto out = byFade ? rig.document.createCue (rig.listId, 4, "fade", "Out").id
                                : stopAfterPool (rig, pool.id);

        rig.set ("/godot/cue/" + out + "/target", pool.id);
        rig.set ("/godot/cue/" + out + "/duration", "2");

        if (byFade)
        {
            rig.set ("/godot/cue/" + out + "/level", "-60");
            rig.set ("/godot/cue/" + out + "/stopWhenDone", "true");
        }
        else
        {
            rig.set ("/godot/cue/" + out + "/verb", "fade");
        }

        armPoolByGo (rig, pool);
        pool.press();
        rig.sound (pool.members[0]);
        pool.press();
        rig.sound (pool.members[1]);

        const auto poolRun = pool.run()->id;
        const auto first = pool.member (0)->id;
        const auto second = pool.member (1)->id;

        goOn (rig, out);

        //  Half way: both clips sounding, going down.
        for (int n = 0; n < 50; ++n)
            rig.tickOnce();

        for (const auto& clip : { first, second })
        {
            CHECK (rig.runs.find (clip)->state == cue::runState::playing);
            CHECK (rig.runs.find (clip)->level < -3.0);
            CHECK (rig.audio.isPlaying (rig.runs.find (clip)->track));
        }

        CHECK_FALSE (rig.runs.find (poolRun)->isFinished());
        CHECK (rig.liveRunOf (out) != nullptr);

        //  At the fade's end they are stopped, the cue is over, and the bank arms the pool again where it was.
        REQUIRE (rig.tickUntil ([&] { return rig.runs.find (poolRun)->isFinished(); }, 100));
        CHECK (rig.runs.find (first)->isFinished());
        CHECK (rig.runs.find (second)->isFinished());
        CHECK (rig.liveRunOf (out) == nullptr);
        REQUIRE (rig.tickUntil ([&] { return pool.run() != nullptr && rig.holds (pool.run(), pool.strip); }));
        CHECK (pool.run()->pool.next == 2u);

        replaysTheSame (rig, poolLengths);
    }
}

TEST_CASE ("sampler: a pool being faded out takes no press, on its pad or on a clip of its by name, and keeps its turn for the one after (second reading 2026-12-28, 3)")
{
    /*  WHAT A PRESS STARTED THERE began far down the fade and was cut at its end:
        nobody heard it, and the press after it played the clip after that. */
    Rig rig;
    rig.runner.setMediaDurations (&poolLengths);
    PoolBank pool { rig, 3 };
    const auto stop = stopAfterPool (rig, pool.id);
    rig.set ("/godot/cue/" + stop + "/verb", "fade");
    rig.set ("/godot/cue/" + stop + "/duration", "2");
    armPoolByGo (rig, pool);

    pool.press();
    rig.sound (pool.members[0]);
    const auto poolRun = pool.run()->id;
    goOn (rig, stop);

    for (int n = 0; n < 30; ++n)
        rig.tickOnce();

    REQUIRE (rig.runs.find (poolRun)->state == cue::runState::stopping);
    const auto launched = rig.audio.launched.size();

    //  Applied each of them, and nothing comes of it: the strip goes on saying what sounds.
    for (int n = 0; n < 3; ++n)
    {
        CHECK (pool.press().rejected == 0);
        rig.tickOnce();
    }

    CHECK (rig.send ("cue.fire", { osc::Value::string (pool.members[2]) }).rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    for (std::size_t n = 1; n < pool.members.size(); ++n)
    {
        CHECK_FALSE (pool.asked (n));
        CHECK (pool.member (n)->state == cue::runState::armed);
    }

    CHECK (rig.audio.launched.size() == launched);
    CHECK (rig.runs.find (poolRun)->pool.next == 1u);
    CHECK (rig.published ("/godot/slot/" + pool.strip + "/word") == "playing");

    //  Down, and armed again: the first press plays the clip whose turn it was.
    REQUIRE (rig.tickUntil ([&] { return rig.runs.find (poolRun)->isFinished(); }, 150));
    REQUIRE (rig.tickUntil ([&]
                            {
                                return pool.run() != nullptr && rig.holds (pool.run(), pool.strip) && pool.member (0) != nullptr
                                         && pool.member (1) != nullptr && pool.member (2) != nullptr;
                            }));
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();
    rig.tickOnce();
    pool.press();
    CHECK (pool.asked (1));
    CHECK_FALSE (pool.asked (2));
    CHECK (pool.run()->pool.next == 2u);

    replaysTheSame (rig, poolLengths);
}

TEST_CASE ("sampler: a pool being faded out goes at once under a stop of its bank or a kill, and a Doh! calls the fade off (proofread 2026-12-28, 01-cues 7)")
{
    Rig rig;
    rig.runner.setMediaDurations (&poolLengths);
    rig.set ("/godot/audio/panicFade", "0.2");
    PoolBank pool { rig, 3 };
    const auto stop = stopAfterPool (rig, pool.id);
    rig.set ("/godot/cue/" + stop + "/verb", "fade");
    rig.set ("/godot/cue/" + stop + "/duration", "20");
    armPoolByGo (rig, pool);

    pool.press();
    rig.sound (pool.members[0]);
    const auto poolRun = pool.run()->id;
    const auto clip = pool.member (0)->id;

    goOn (rig, stop);

    for (int n = 0; n < 50; ++n)
        rig.tickOnce();

    REQUIRE_FALSE (rig.runs.find (clip)->isFinished());

    SUBCASE ("its bank's run stopped")
    {
        rig.send ("run.stop", { osc::Value::string (liveIdOf (rig, pool.bank)) });
        CHECK (rig.tickUntil ([&] { return rig.runs.find (clip)->isFinished() && rig.runs.find (poolRun)->isFinished(); }, 25));
    }

    SUBCASE ("a double Esc")
    {
        rig.send ("run.killAll");
        CHECK (rig.tickUntil ([&] { return rig.runs.find (clip)->isFinished() && rig.runs.find (poolRun)->isFinished(); }, 25));
    }

    SUBCASE ("Doh!")
    {
        REQUIRE (rig.runs.find (clip)->level < -1.0);
        REQUIRE (rig.send ("go.doh").rejected == 0);

        for (int n = 0; n < 40; ++n)
            rig.tickOnce();

        INFO (reportOf (rig));
        CHECK_FALSE (says (reportOf (rig), "not put back"));
        CHECK (rig.runs.find (poolRun)->state == cue::runState::armed);
        CHECK (rig.runs.find (clip)->state == cue::runState::playing);
        CHECK (rig.runs.find (clip)->level == doctest::Approx (0.0).epsilon (0.01));

        //  And the stop does not land after all: twenty seconds from the GO are gone.
        for (int n = 0; n < 1000; ++n)
            rig.tickOnce();

        CHECK_FALSE (rig.runs.find (clip)->isFinished());

        replaysTheSame (rig, poolLengths);
    }
}

TEST_CASE ("sampler: a pool is not pressed while the show is paused, and is where it was when Play lets go (§168, PRD §3.34)")
{
    Rig rig;
    PoolBank pool { rig, 3 };
    pool.arm();

    pool.press();
    rig.sound (pool.members[0]);

    rig.send ("run.pauseAll");
    CHECK (pool.press().rejected == 1);
    CHECK (rig.send ("cue.press", { osc::Value::string (pool.id) }).rejected == 1);
    CHECK_FALSE (pool.asked (1));
    CHECK (pool.run()->pool.next == 1u);

    rig.send ("run.playAll");
    rig.tickOnce();
    CHECK (pool.press().rejected == 0);
    CHECK (pool.asked (1));
}

TEST_CASE ("sampler: a solo on a pool's clip holds the bank's other strips, and the pool's own press still plays (§168)")
{
    Rig rig;
    PoolBank pool { rig, 2, 1 };
    const auto single = rig.membersOf[pool.bank][0];
    pool.arm();

    pool.press();
    rig.sound (pool.members[0]);

    CHECK (rig.send ("run.solo", { osc::Value::string (pool.member (0)->id), osc::Value::boolean (true) }).rejected == 0);
    CHECK (pool.member (0)->solo);

    //  Another strip of the bank: applied, and starts nothing.
    CHECK (rig.send ("strip.press", { osc::Value::string (rig.strips[0]) }).rejected == 0);
    CHECK_FALSE (rig.liveRunOf (single)->launchRequested);

    //  The pool's own strip still plays its next.
    pool.press();
    CHECK (pool.asked (1));
}

TEST_CASE ("sampler: a pool's picture is as solid as its own fader and the pool's, multiplied (§168, BQZ)")
{
    Rig rig;
    Pictures pictures { rig };
    PoolBank pool { rig, 0 };

    const auto made = rig.document.createCue (pool.id, 0, "video", "A fill", {},
                                              { { "source", "fill" }, { "canvas", pictures.canvas } });
    REQUIRE (made.ok);
    pool.members.push_back (made.id);
    rig.set ("/godot/cue/" + made.id + "/initialLevel", "-6");
    pool.arm();

    pool.press ("window");
    rig.tickOnce();
    rig.tickOnce();

    const auto* shown = pool.member (0);
    REQUIRE (shown != nullptr);
    CHECK (shown->state == cue::runState::playing);
    const auto picture = shown->id;
    CHECK (pictures.factorOf (picture) == doctest::Approx (video::opacityForTrim (-6.0)));

    //  The pool's fader down ten: the picture's own fader times the pool's.
    rig.send ("node.set", { osc::Value::string ("/godot/run/" + pool.run()->id + "/trim"), osc::Value::float64 (-10.0) },
              "window");
    rig.tickOnce();
    CHECK (pictures.factorOf (picture)
             == doctest::Approx (video::opacityForTrim (-6.0) * video::opacityForTrim (-10.0)));
}

TEST_CASE ("sampler: a pool's press passes over a member still waiting for its voice or its arm (§168, BQY)")
{
    SUBCASE ("no arm landed yet: the press goes to the next in order, and sounds once its load answers")
    {
        /*  As a press on a single clip still loading does (found on a slow CI
            runner: a pool's first press, before any clip had loaded, was lost,
            and every press after it played the clip before the one it meant). */
        Rig rig;
        PoolBank pool { rig, 2 };
        pool.arm (false);

        CHECK (pool.press().rejected == 0);
        CHECK (pool.asked (0));
        CHECK_FALSE (pool.asked (1));
        CHECK (pool.run()->pool.next == 1u);

        rig.audio.completeArms (rig.engine);
        rig.tickOnce();
        rig.tickOnce();
        CHECK_FALSE (pool.asked (0));
        CHECK (pool.member (0)->launchedAtSample > 0);
    }

    SUBCASE ("one track: the second member waits, and its turn goes to the first")
    {
        Rig rig { 1 };
        PoolBank pool { rig, 2 };
        pool.arm();

        const auto* waiting = pool.member (1);
        REQUIRE (waiting != nullptr);
        CHECK (waiting->track < 0);
        CHECK (std::find (waiting->pending.begin(), waiting->pending.end(), "voice") != waiting->pending.end());

        pool.press();
        rig.sound (pool.members[0]);
        const auto first = pool.member (0)->id;
        const auto stopsBefore = rig.audio.stopped.size();

        //  Its turn: passed over to the one that can sound, which answers its second press - a restart.
        pool.press();
        CHECK_FALSE (pool.asked (1));
        CHECK (pool.member (0)->id == first);
        CHECK (rig.audio.stopped.size() == stopsBefore + 1);
    }
}

TEST_CASE ("sampler: a bank holding a pool stops, or is killed, with nothing of the pool left behind (§168)")
{
    Rig rig;
    PoolBank pool { rig, 3 };
    pool.arm();

    pool.press();
    rig.sound (pool.members[0]);
    pool.press();
    rig.sound (pool.members[1]);

    const auto poolRun = pool.run()->id;

    SUBCASE ("a stop cue aimed at the bank")
    {
        const auto stop = rig.document.createCue (rig.listId, 4, "transport", "Disarm").id;
        rig.set ("/godot/cue/" + stop + "/target", pool.bank);
        rig.send ("cue.fire", { osc::Value::string (stop) });
    }

    SUBCASE ("the bank killed")
    {
        rig.send ("run.kill", { osc::Value::string (rig.liveRunOf (pool.bank)->id) });
    }

    REQUIRE (rig.tickUntil ([&rig, &pool] { return rig.liveRunOf (pool.bank) == nullptr; }));
    CHECK (rig.runs.find (poolRun)->isFinished());

    for (const auto& member : pool.members)
        CHECK (rig.liveRunOf (member) == nullptr);

    for (int n = 0; n < 10; ++n)
        rig.tickOnce();

    CHECK (rig.published ("/godot/slot/" + pool.strip + "/word") == "free");
    CHECK (rig.liveRunOf (pool.id) == nullptr);
}

//==============================================================================
/*  A POOL MADE BY A STRIP GIVEN (namespace draft §168, BQQ): `node.set` on a
    member's `strip` - the window's menu, a script, the MCP server - is the
    door. Bank A's four members sit on strips one to four, automatically. The
    rig's `set` writes past the door, as a show opened does, and keeps
    first-wins: the cases above it are P.1's. (One step of the history each:
    UndoTests.) */
namespace
{
    std::string pinOf (Rig& rig, const std::string& cue, const char* row = "strip")
    {
        return rig.document.getAttribute ("/godot/cue/" + cue + "/" + row).value_or ("?");
    }

    std::vector<std::string> cuesIn (Rig& rig, const std::string& parent)
    {
        std::vector<std::string> ids;

        for (const auto& child : rig.document.findById (parent))
            if (child.hasProperty ("id") && ! child.hasType ("Trigger"))
                ids.push_back (child["id"].toString().toStdString());

        return ids;
    }

    Engine::TickResult giveStrip (Rig& rig, const std::string& cue, const std::string& stripId)
    {
        return rig.send ("node.set", { osc::Value::string ("/godot/cue/" + cue + "/strip"),
                                       osc::Value::string (stripId) });
    }
}

TEST_CASE ("sampler: a member given the strip another member is on makes a pool with it, pinned there, and it plays (§168, BQQ)")
{
    Rig rig;
    const auto a = rig.membersOf[rig.bankA];

    //  Strip one is A 0's by automatic placement, not by a pin: where it is played from is what counts.
    REQUIRE (pinOf (rig, a[0]).empty());

    //  And the menu says so before it is chosen.
    rig.published ("/godot/cue/" + a[2] + "/stripNow");
    const std::string dash = "\xe2\x80\x94";
    const auto offered = client::model::stripChoices (*rig.snapshot, a[2]);
    REQUIRE (offered.size() > 1u);
    CHECK (offered[1].first == rig.strips[0]);
    CHECK (offered[1].second == "Panel · fader 1 " + dash + " pools with \"Bank A 0\"");

    REQUIRE (giveStrip (rig, a[2], rig.strips[0]).applied == 1);

    const auto pool = rig.document.findById (a[0]).getParent()["id"].toString().toStdString();
    REQUIRE (pool != rig.bankA);
    CHECK (pinOf (rig, pool, "mode") == "pool");
    CHECK (cuesIn (rig, rig.bankA) == std::vector<std::string> { pool, a[1], a[3] });
    CHECK (cuesIn (rig, pool) == std::vector<std::string> { a[0], a[2] });
    CHECK (pinOf (rig, pool) == rig.strips[0]);
    CHECK (pinOf (rig, a[2]).empty());

    //  The layout: the pool on strip one, the rest after it, the pool's members on none.
    CHECK (rig.published ("/godot/cue/" + pool + "/stripNow") == rig.strips[0]);
    CHECK (rig.published ("/godot/cue/" + a[1] + "/stripNow") == rig.strips[1]);
    CHECK (rig.published ("/godot/cue/" + a[3] + "/stripNow") == rig.strips[2]);
    CHECK (rig.published ("/godot/cue/" + a[2] + "/stripNow").empty());

    //  Armed, strip one plays A 0, then A 2.
    rig.arm (rig.bankA);
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    CHECK (rig.liveRunOf (a[0])->launchRequested);
    CHECK_FALSE (rig.liveRunOf (a[2])->launchRequested);
    rig.sound (a[0]);
    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    CHECK (rig.liveRunOf (a[2])->launchRequested);
}

TEST_CASE ("sampler: a pool's member given another strip leaves its pool, which dissolves at one; given its pool's, stays (§168, BQQ, BRB)")
{
    Rig rig;
    const auto a = rig.membersOf[rig.bankA];

    REQUIRE (giveStrip (rig, a[1], rig.strips[0]).applied == 1);
    const auto pool = rig.document.findById (a[0]).getParent()["id"].toString().toStdString();
    REQUIRE (cuesIn (rig, pool) == std::vector<std::string> { a[0], a[1] });

    //  Its menu: automatic takes it out, and strip one is its own pool's.
    rig.published ("/godot/cue/" + a[1] + "/stripNow");
    const auto inside = client::model::stripChoices (*rig.snapshot, a[1]);
    REQUIRE (inside.size() > 1u);
    CHECK (inside[0].second == "automatic, out of \"Bank A 0 pool\"");
    CHECK (inside[1].second == "Panel · fader 1 \xe2\x80\x94 \"Bank A 0 pool\", its pool");

    //  Its own pool's strip: where it is already.
    CHECK (giveStrip (rig, a[1], rig.strips[0]).applied == 1);
    CHECK (cuesIn (rig, pool) == std::vector<std::string> { a[0], a[1] });

    /*  NONE, AUTOMATIC: A 0 leaves, straight after the pool; the pool, left
        with A 1, is dissolved - A 1 in its place, on its strip. */
    REQUIRE (giveStrip (rig, a[0], "").applied == 1);
    CHECK_FALSE (rig.document.findById (pool).isValid());
    CHECK (cuesIn (rig, rig.bankA) == std::vector<std::string> { a[1], a[0], a[2], a[3] });
    CHECK (pinOf (rig, a[1]) == rig.strips[0]);
    CHECK (pinOf (rig, a[0]).empty());

    //  A 2 onto A 1's strip, then onto A 3's: out of the first pool, which dissolves, into a new one with A 3.
    REQUIRE (giveStrip (rig, a[2], rig.strips[0]).applied == 1);
    const auto first = rig.document.findById (a[2]).getParent()["id"].toString().toStdString();
    REQUIRE (cuesIn (rig, first) == std::vector<std::string> { a[1], a[2] });

    const auto onA3 = rig.published ("/godot/cue/" + a[3] + "/stripNow");
    REQUIRE_FALSE (onA3.empty());
    REQUIRE (giveStrip (rig, a[2], onA3).applied == 1);

    const auto second = rig.document.findById (a[2]).getParent()["id"].toString().toStdString();
    CHECK_FALSE (rig.document.findById (first).isValid());
    CHECK (pinOf (rig, a[1]) == rig.strips[0]);
    CHECK (cuesIn (rig, second) == std::vector<std::string> { a[3], a[2] });
    CHECK (pinOf (rig, second) == onA3);
    CHECK (cuesIn (rig, rig.bankA) == std::vector<std::string> { a[1], a[0], second });
}

TEST_CASE ("sampler: a pool given a member's strip takes it in, and one another pool holds is refused (§168, BQQ)")
{
    Rig rig;
    const auto a = rig.membersOf[rig.bankA];

    REQUIRE (giveStrip (rig, a[1], rig.strips[0]).applied == 1);
    const auto pool = rig.document.findById (a[0]).getParent()["id"].toString().toStdString();
    REQUIRE (rig.published ("/godot/cue/" + a[2] + "/stripNow") == rig.strips[1]);

    //  A 2's strip given to the pool: A 2 joins it, and the pool is pinned there.
    REQUIRE (giveStrip (rig, pool, rig.strips[1]).applied == 1);
    CHECK (cuesIn (rig, pool) == std::vector<std::string> { a[0], a[1], a[2] });
    CHECK (pinOf (rig, pool) == rig.strips[1]);

    //  A second pool: a new sound given A 3's strip.
    const auto lone = rig.document.createCue (rig.bankA, 2, "media", "Lone").id;
    REQUIRE_FALSE (lone.empty());
    const auto onA3 = rig.published ("/godot/cue/" + a[3] + "/stripNow");
    REQUIRE (giveStrip (rig, lone, onA3).applied == 1);
    const auto other = rig.document.findById (lone).getParent()["id"].toString().toStdString();
    REQUIRE (cuesIn (rig, other) == std::vector<std::string> { a[3], lone });

    //  The first pool onto the second's strip: refused, nothing moved. Onto a free strip: a pin.
    const auto before = doc::CanonicalXml::write (rig.document);
    const auto refused = giveStrip (rig, pool, onA3);
    CHECK (refused.rejected == 1);
    CHECK (doc::CanonicalXml::write (rig.document) == before);

    REQUIRE (giveStrip (rig, pool, rig.strips[6]).applied == 1);
    CHECK (pinOf (rig, pool) == rig.strips[6]);
    CHECK (cuesIn (rig, pool) == std::vector<std::string> { a[0], a[1], a[2] });
}

TEST_CASE ("sampler: a strip given past the door, or in a set, keeps first-wins and makes no pool (§168, BQQ, §16.5)")
{
    Rig rig;
    const auto a = rig.membersOf[rig.bankA];

    //  Several values as one edit: its keeping puts back values, never a cue moved, so it pins as before pools.
    REQUIRE (rig.send ("node.setMany", { osc::Value::string ("/godot/cue/" + a[1] + "/strip"),
                                         osc::Value::string (rig.strips[0]) }).applied == 1);
    CHECK (cuesIn (rig, rig.bankA) == a);
    CHECK (rig.published ("/godot/cue/" + a[1] + "/stripNow") == rig.strips[0]);
    CHECK (rig.published ("/godot/cue/" + a[0] + "/stripNow") == rig.strips[1]);

    //  And a sound given a strip a cart's macro is on: a pool cannot hold the macro, so first-wins.
    const auto cart = rig.document.createList ("Cart", {}, { { "kind", "cart" } }).id;
    REQUIRE_FALSE (cart.empty());
    const auto pads = rig.document.createCue (cart, 0, "group", "Pads", {}, { { "mode", "sampler" } }).id;
    REQUIRE_FALSE (pads.empty());
    const auto macro = rig.document.createCue (pads, 0, "osc", "Lights").id;
    const auto clap = rig.document.createCue (pads, 1, "media", "Clap").id;
    REQUIRE_FALSE (macro.empty());
    REQUIRE_FALSE (clap.empty());

    //  A macro has no `strip` row and publishes no `stripNow`: the layout says where it is.
    const auto placed = cue::placeMembers (rig.document, rig.document.findById (pads), cue::samplerStripsOf (rig.document));
    REQUIRE (placed.size() == 2u);
    REQUIRE (placed[0].cue == macro);
    const auto onMacro = placed[0].strip;
    REQUIRE_FALSE (onMacro.empty());
    REQUIRE (giveStrip (rig, clap, onMacro).rejected == 0);
    CHECK (cuesIn (rig, pads) == std::vector<std::string> { macro, clap });
    CHECK (pinOf (rig, clap) == onMacro);
}

//==============================================================================
/*  A SOUND THAT PRESSES A CUE (namespace draft §168, ST.2 and ST.3): a sound
    trigger on a bank's member or pool. The fake audio side says what each
    detector was told and hands the hook whatever crossings a case queues, so
    every case states the crossing it means - which slot, under which serial,
    on which sample, which way. */
namespace
{
    struct SoundTriggered
    {
        /*  A named input, and a sound trigger listening to it on `cueId`, its
            levels the table's: -20 dB to press, -30 dB to let go. */
        SoundTriggered (Rig& rigToUse, const std::string& cueId) : rig (rigToUse), cue (cueId)
        {
            const auto made = rig.document.createInput (1);
            REQUIRE (made.ok);
            input = made.id;

            const auto trigger = rig.document.createTrigger (cueId, cue::triggerKind::sound, {}, { { "source", input } });
            REQUIRE (trigger.ok);
            id = trigger.id;
            REQUIRE (rig.document.findById (id).isValid());
        }

        std::uint32_t serial (int slot = 0) const
        {
            const auto found = rig.audio.soundSets.find (slot);
            return found != rig.audio.soundSets.end() ? found->second.serial : 0u;
        }

        /*  A crossing heard on `sample`, under the slot's levels as they stand
            unless a case names an older serial, taken by the next tick's hook
            and applied in that tick's drain. */
        void hear (bool upwards, std::int64_t sample, int slot = 0, std::uint32_t under = 0)
        {
            rig.audio.soundsQueued.push_back ({ static_cast<std::uint32_t> (slot), under != 0 ? under : serial (slot),
                                                sample, upwards });
            rig.tickOnce();
        }

        void rise (std::int64_t sample) { hear (true, sample); }
        void fall (std::int64_t sample) { hear (false, sample); }

        /*  The records of one command from this trigger's origin, applied or
            refused. */
        std::size_t records (const std::string& command, LogRecord::Kind kind = LogRecord::Kind::applied) const
        {
            const auto log = LogFile::parse (rig.engine.log().contents());
            return static_cast<std::size_t> (std::count_if (log.records.begin(), log.records.end(),
                                                            [this, &command, kind] (const LogRecord& record)
                                                            {
                                                                return record.kind == kind && record.command == command
                                                                         && record.origin == "sound:" + id;
                                                            }));
        }

        Rig& rig;
        std::string cue;
        std::string input;
        std::string id;
    };
}

TEST_CASE ("sound trigger: each one switched on holds a detector in document order, told its source and levels (§168, BRJ)")
{
    Rig rig;
    const auto member = rig.membersOf[rig.bankA][0];
    SoundTriggered first { rig, member };
    rig.set ("/godot/trigger/" + first.id + "/startLevel", "-12");
    rig.set ("/godot/trigger/" + first.id + "/resetLevel", "-24");

    //  One switched off holds nothing, and the next closes up behind it.
    const auto off = rig.document.createTrigger (member, cue::triggerKind::sound, {}, { { "source", first.input } });
    REQUIRE (off.ok);
    rig.set ("/godot/trigger/" + off.id + "/enabled", "false");

    std::vector<std::string> more;

    for (int n = 0; n < 32; ++n)
    {
        const auto made = rig.document.createTrigger (member, cue::triggerKind::sound, {}, { { "source", first.input } });
        REQUIRE (made.ok);
        more.push_back (made.id);
    }

    rig.tickOnce();

    //  Thirty-two told, each its own serial; the thirty-third heard by nobody.
    REQUIRE (rig.audio.soundSets.size() == 32u);
    std::set<std::uint32_t> serials;

    for (const auto& [slot, told] : rig.audio.soundSets)
    {
        INFO ("slot " << slot);
        CHECK (told.serial != 0u);
        CHECK (told.source.kind == audio::KeySource::Kind::input);
        serials.insert (told.serial);
    }

    CHECK (serials.size() == 32u);
    CHECK (rig.audio.soundSets[0].start == doctest::Approx (std::pow (10.0, -12.0 / 20.0)));
    CHECK (rig.audio.soundSets[0].reset == doctest::Approx (std::pow (10.0, -24.0 / 20.0)));
    CHECK (rig.audio.soundSets[1].start == doctest::Approx (0.1));
    CHECK (rig.audio.soundSets[1].reset == doctest::Approx (std::pow (10.0, -30.0 / 20.0)));

    const auto warnings = rig.document.warnings();
    const auto said = [&warnings] (const std::string& part)
    {
        return std::any_of (warnings.begin(), warnings.end(),
                            [&part] (const std::string& line) { return line.find (part) != std::string::npos; });
    };

    CHECK (said ("Trigger[" + more.back() + "]: sound trigger 33 of the show, past the 32"));
    CHECK_FALSE (said ("Trigger[" + more[30] + "]: sound trigger"));

    //  Its levels moved: told again, under a new serial; the others as they were.
    const auto before = rig.audio.soundSets;
    rig.set ("/godot/trigger/" + first.id + "/startLevel", "-6");
    rig.tickOnce();

    CHECK (rig.audio.soundSets[0].serial != before.at (0).serial);
    CHECK (rig.audio.soundSets[0].start == doctest::Approx (std::pow (10.0, -6.0 / 20.0)));
    CHECK (rig.audio.soundSets[1].serial == before.at (1).serial);

    //  Nothing to say, nothing told again.
    const auto settled = rig.audio.soundSets[0].serial;
    rig.tickOnce();
    CHECK (rig.audio.soundSets[0].serial == settled);
}

TEST_CASE ("sound trigger: a rise presses its member, and the clip starts a constant lead after the crossing (§168, BQO)")
{
    Rig rig;
    const auto member = rig.membersOf[rig.bankA][0];
    SoundTriggered sound { rig, member };
    rig.arm (rig.bankA);

    const auto launchesBefore = rig.audio.launchedAt.size();
    sound.rise (5000);

    //  The press, logged from the trigger's own origin with the crossing's sample.
    CHECK (sound.records ("trigger.heard") == 1u);
    const auto* run = rig.liveRunOf (member);
    REQUIRE (run != nullptr);
    CHECK (run->heardSample == 5000);

    /*  Placed by the press's own handler, in the tick that took the crossing
        (§168.3): the crossing and the lead - the latency, one tick and two
        blocks - to the sample. */
    CHECK_FALSE (run->launchRequested);
    REQUIRE (rig.audio.launchedAt.size() == launchesBefore + 1);

    const auto lead = rig.runner.soundLeadSamples();
    CHECK (lead == static_cast<std::int64_t> (rig.runner.latencyTicks() + 1) * 960 + 2 * 128);
    CHECK (rig.audio.launchedAt.back() == 5000 + lead);
    CHECK (run->launchedAtSample == 5000 + lead);

    //  A pad's restart of it is placed as a pad's is: nothing of the sound left on the run.
    rig.audio.playing.insert (rig.liveRunOf (member)->track);
    rig.tickOnce();
    REQUIRE (rig.liveRunOf (member)->state == cue::runState::playing);

    rig.send ("strip.press", { osc::Value::string (rig.strips[0]) });
    CHECK (rig.liveRunOf (member)->launchRequested);
    CHECK (rig.liveRunOf (member)->heardSample == -1);
}

TEST_CASE ("sound trigger: the fall lets a hold member go, and a fall it pressed nothing for lets go of nothing (§168, BRH)")
{
    Rig rig;
    const auto member = rig.membersOf[rig.bankA][0];
    rig.set ("/godot/cue/" + member + "/release", "hold");
    SoundTriggered sound { rig, member };
    rig.arm (rig.bankA);

    //  A source already loud at the arm falls first: no press of the hook's behind it.
    sound.fall (100);
    CHECK (sound.records ("trigger.release") == 0u);

    sound.rise (2000);
    rig.sound (member);

    const auto* held = rig.liveRunOf (member);
    REQUIRE (held != nullptr);
    CHECK (held->held);
    CHECK (held->heldBy == "sound:" + sound.id);

    //  Another hand's release is not the sound's.
    rig.send ("strip.release", { osc::Value::string (rig.strips[0]) }, "window");
    CHECK (rig.liveRunOf (member)->state == cue::runState::playing);

    //  Its own fall: let go, over its release fade.
    sound.fall (60000);
    CHECK (sound.records ("trigger.release") == 1u);
    const auto* letGo = rig.liveRunOf (member);
    REQUIRE (letGo != nullptr);
    CHECK_FALSE (letGo->held);
    CHECK ((letGo->state == cue::runState::stopping || letGo->stopAsked));
}

TEST_CASE ("sound trigger: a pool is pressed by its sound, and each rise plays its next member (§168, BQQ)")
{
    Rig rig;
    PoolBank pool { rig, 3 };
    SoundTriggered sound { rig, pool.id };
    pool.arm();

    const auto lead = rig.runner.soundLeadSamples();

    sound.rise (4000);
    CHECK (pool.member (0)->heardSample == 4000);
    CHECK (pool.member (0)->launchedAtSample == 4000 + lead);
    rig.sound (pool.members[0]);
    sound.fall (9000);

    sound.rise (20000);
    CHECK (pool.member (1)->heardSample == 20000);
    CHECK (pool.member (1)->launchedAtSample == 20000 + lead);
    CHECK (sound.records ("trigger.heard") == 2u);

    //  Placed as a member's is, a lead after its own crossing.
    rig.audio.completeArms (rig.engine);
    rig.tickOnce();
    CHECK (rig.audio.launchedAt.back() == 20000 + rig.runner.soundLeadSamples());
}

TEST_CASE ("sound trigger: a member still sounding answers a second rise as its second press says (§168, BRE)")
{
    SUBCASE ("restart, the default: from the top, placed on the new crossing")
    {
        Rig rig;
        const auto member = rig.membersOf[rig.bankA][0];
        SoundTriggered sound { rig, member };
        rig.arm (rig.bankA);

        sound.rise (3000);
        rig.sound (member);
        sound.fall (6000);

        const auto playing = rig.liveRunOf (member)->id;
        const auto stopsBefore = rig.audio.stopped.size();

        const auto launches = rig.audio.launchedAt.size();
        sound.rise (30000);
        CHECK (rig.liveRunOf (member)->id == playing);
        CHECK (rig.audio.stopped.size() == stopsBefore + 1);
        CHECK (rig.liveRunOf (member)->heardSample == 30000);

        rig.audio.completeArms (rig.engine);
        REQUIRE (rig.tickUntil ([&rig, launches] { return rig.audio.launchedAt.size() > launches; }));
        CHECK (rig.audio.launchedAt.back() == 30000 + rig.runner.soundLeadSamples());
    }

    SUBCASE ("noop: it plays on, and nothing starts")
    {
        Rig rig;
        const auto member = rig.membersOf[rig.bankA][0];
        rig.set ("/godot/cue/" + member + "/secondPress", "noop");
        SoundTriggered sound { rig, member };
        rig.arm (rig.bankA);

        sound.rise (3000);
        rig.sound (member);
        sound.fall (6000);

        const auto launches = rig.audio.launchedAt.size();
        const auto stopsBefore = rig.audio.stopped.size();

        sound.rise (30000);
        rig.tickOnce();
        CHECK (rig.liveRunOf (member)->state == cue::runState::playing);
        CHECK (rig.audio.launchedAt.size() == launches);
        CHECK (rig.audio.stopped.size() == stopsBefore);
    }
}

TEST_CASE ("sound trigger: nothing presses while the show is held, and what was heard before Play presses nothing after (§168, BRG, BRK)")
{
    Rig rig;
    const auto member = rig.membersOf[rig.bankA][0];
    SoundTriggered sound { rig, member };
    rig.arm (rig.bankA);

    rig.send ("run.pauseAll");
    REQUIRE (rig.runner.showPaused());

    //  The hook submits nothing while held...
    sound.rise (1000);
    CHECK (sound.records ("trigger.heard") == 0u);
    CHECK_FALSE (rig.liveRunOf (member)->launchRequested);

    //  ...and the command itself is refused while held, as every press is.
    REQUIRE (rig.engine.submit ("sound:" + sound.id, "trigger.heard",
                                { osc::Value::string (sound.id), osc::Value::int64 (1000) }));
    rig.tickOnce();
    CHECK (sound.records ("trigger.heard", LogRecord::Kind::rejected) == 1u);
    CHECK (rig.engine.lastError().find ("paused") != std::string::npos);
    CHECK_FALSE (rig.liveRunOf (member)->launchRequested);

    //  Play holds every detector high, and a rise still waiting from before it is let go.
    rig.send ("run.playAll");
    CHECK (rig.audio.soundHolds == 1);

    sound.rise (2000);
    CHECK (sound.records ("trigger.heard") == 0u);

    //  The next one, after a fall, presses.
    sound.fall (3000);
    sound.rise (4000);
    CHECK (sound.records ("trigger.heard") == 1u);
    CHECK (rig.liveRunOf (member)->heardSample == 4000);
}

TEST_CASE ("sound trigger: a crossing heard under levels since replaced is let go (§168)")
{
    Rig rig;
    const auto member = rig.membersOf[rig.bankA][0];
    SoundTriggered sound { rig, member };
    rig.arm (rig.bankA);

    const auto old = sound.serial();
    REQUIRE (old != 0u);

    rig.set ("/godot/trigger/" + sound.id + "/startLevel", "-10");
    rig.tickOnce();
    REQUIRE (sound.serial() != old);

    sound.hear (true, 1000, 0, old);
    CHECK (sound.records ("trigger.heard") == 0u);
    CHECK_FALSE (rig.liveRunOf (member)->launchRequested);

    sound.rise (2000);
    CHECK (sound.records ("trigger.heard") == 1u);
}

TEST_CASE ("sound trigger: nothing presses before its bank is armed, and a bank disarmed lets go of a held clip (§168, BRG)")
{
    Rig rig;
    const auto member = rig.membersOf[rig.bankA][0];
    rig.set ("/godot/cue/" + member + "/release", "hold");
    SoundTriggered sound { rig, member };
    rig.tickOnce();

    //  Before the arm: dropped by the hook, nothing logged, nothing refused.
    sound.rise (500);
    CHECK (sound.records ("trigger.heard") == 0u);
    CHECK (sound.records ("trigger.heard", LogRecord::Kind::rejected) == 0u);
    sound.fall (900);

    rig.arm (rig.bankA);
    sound.rise (5000);
    rig.sound (member);
    REQUIRE (rig.liveRunOf (member)->held);

    //  The bank disarmed with the source still loud: the hook lets go of what it pressed.
    const auto stop = rig.document.createCue (rig.listId, 4, "transport", "Disarm").id;
    rig.set ("/godot/cue/" + stop + "/target", rig.bankA);
    rig.send ("cue.fire", { osc::Value::string (stop) });
    rig.tickOnce();
    rig.tickOnce();

    CHECK (sound.records ("trigger.release") == 1u);

    //  And its fall afterwards lets go of nothing more.
    sound.fall (90000);
    CHECK (sound.records ("trigger.release") == 1u);
}

TEST_CASE ("sound trigger: a replay of the records holds each press's crossing, so it places the same launch (§168, BQO)")
{
    Rig rig;
    rig.runner.setMediaDurations (&thirtySeconds);
    const auto member = rig.membersOf[rig.bankA][0];
    rig.set ("/godot/cue/" + member + "/release", "hold");
    SoundTriggered sound { rig, member };
    rig.arm (rig.bankA);

    sound.rise (7000);
    rig.sound (member);
    const auto launched = rig.audio.launchedAt.back();
    CHECK (launched == 7000 + rig.runner.soundLeadSamples());
    sound.fall (50000);

    const auto show = doc::CanonicalXml::write (rig.document);
    const auto original = LogFile::parse (rig.engine.log().contents());
    REQUIRE (original.errors.empty());

    Rig fresh;
    fresh.runner.setPlayer (nullptr);
    REQUIRE (doc::CanonicalXml::read (show, fresh.document).ok);
    fresh.runner.setMediaDurations (&thirtySeconds);

    const auto result = replay (fresh.engine, original);

    for (const auto& mismatch : result.mismatches)
        MESSAGE (mismatch);

    CHECK (result.ok);

    auto pressed = 0;

    for (const auto& run : rig.runs.all())
    {
        INFO ("run " << run.id << " of " << run.cue);
        const auto* again = fresh.runs.find (run.id);
        REQUIRE (again != nullptr);
        CHECK (again->heardSample == run.heardSample);
        CHECK (again->held == run.held);
        CHECK (again->heldBy == run.heldBy);

        if (run.heardSample == 7000)
            ++pressed;
    }

    //  The one the sound pressed, whose launch is that crossing and the same lead on any machine with the same block.
    CHECK (pressed == 1);
}

TEST_CASE ("sound trigger: its meter moves whether or not its bank is armed (§168, BRJ)")
{
    Rig rig;
    SoundTriggered sound { rig, rig.membersOf[rig.bankA][0] };
    rig.tickOnce();

    //  Read through the locale-safe parser: std::stod stops at the point under fr_FR.
    const auto meter = [&rig, &sound]
    {
        rig.state.soundMetersDb = rig.runner.soundMetersDb();
        return osc::parseDouble (rig.published ("/godot/trigger/" + sound.id + "/meter")).value_or (1.0);
    };

    rig.audio.soundPeaks[0] = 0.5f;
    rig.tickOnce();
    CHECK (meter() == doctest::Approx (-6.0206).epsilon (1e-3));

    //  Taken: the next tick with nothing heard is silence.
    rig.tickOnce();
    CHECK (meter() == doctest::Approx (-120.0));

    //  And armed, the same.
    rig.arm (rig.bankA);
    rig.audio.soundPeaks[0] = 0.1f;
    rig.tickOnce();
    CHECK (meter() == doctest::Approx (-20.0).epsilon (1e-3));
}

TEST_CASE ("sampler: a clip whose file is missing is tried again every five seconds, not on every tick (audit 2026-12-26)")
{
    Rig rig;
    const juce::File media = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("wfg-no-such-media");
    media.createDirectory();
    rig.runner.setMediaFolder (media.getFullPathName().toStdString());

    REQUIRE (rig.document.setAttribute (cue::standbyAddressOf (rig.listId), rig.bankA).ok);
    rig.tickOnce();
    rig.send ("go");

    for (int n = 0; n < 100; ++n)
        rig.tickOnce();

    //  Two seconds in: one try each, or two at the most, where there were fifty.
    CHECK (rig.runsOf (rig.membersOf[rig.bankA][0]) <= 2u);
    media.deleteRecursively();
}

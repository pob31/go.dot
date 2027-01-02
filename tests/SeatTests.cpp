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
    A FOLLOWER SEATED AT ITS LEADER'S POSITION, AND WHETHER IT STAYS THERE
    (namespace draft §58, RD.8).

    What is pinned here: a position made from an engine with lists, a bed
    looping in a range, a timeline scene and a sequence going, DCA trims, the
    faders flipped to a cue and the run-name salt reads back as it was written,
    its numbers unmoved by a French locale; seated into an engine that was
    elsewhere, it ends that engine's own runs with no footer, builds the
    leader's under the leader's names at their playheads, writes the standby,
    draws the leader's names from then on, and is one `pair.seat` record a
    replay seats alike; two engines joined by the real stream and receiver, a
    follower that joins late is seated, its run table the leader's on every
    tick for two hundred ticks, in step by the summaries - and a run stopped on
    it by hand puts it out of step, said in a sentence, until a realign seats
    it again; the summary's wire and its sentences; a position of two hundred
    runs in parts and whole again; what it all costs. And (namespace draft
    §60, TG.5) each incoming code's map as a `code` line of its own, moved
    with the ticks, the format bumped and an older one refused in a sentence,
    and handed over by a seat. And (RD.12) the machine followed told what its
    follower judged - not in step, its show not this one's - in its rows and
    its alarm, and nothing known once the follower is silent or gone.

    Every case runs under fr_FR as well as C: a position's numbers are text.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/Engine.h>
#include <wfg/engine/command/Command.h>
#include <wfg/engine/command/Event.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/DcaTable.h>
#include <wfg/engine/cue/LaneTable.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/cue/TextFields.h>
#include <wfg/engine/cue/UndoStep.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>
#include <wfg/engine/log/Replay.h>
#include <wfg/engine/osc/OscCodec.h>
#include <wfg/engine/pair/Follow.h>
#include <wfg/engine/pair/Leadership.h>
#include <wfg/engine/pair/PairSettings.h>
#include <wfg/engine/pair/PeerLink.h>
#include <wfg/engine/pair/Position.h>
#include <wfg/engine/pair/ShowCheck.h>
#include <wfg/engine/pair/Summary.h>
#include <wfg/engine/tree/Mount.h>

#include "FakeVideoSink.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace wfg;

namespace
{
    using Clock = pair::LinkClock;
    using namespace std::chrono_literals;

    osc::Value s (std::string text) { return osc::Value::string (std::move (text)); }

    const Clock::time_point t0 = Clock::time_point {} + std::chrono::hours { 1000 };

    /*  THE AUDIO SIDE WITH NOBODY LISTENING: an arm completes the tick after it
        is asked, a launched voice plays until it is stopped - so a stop, a kill
        and a seat's ending are seen ending, and a bed plays for ever. */
    struct QuietPlayer final : cue::Player
    {
        int trackCount() const override                     { return 64; }

        void requestArm (const cue::ArmRequest& request) override
        {
            /*  A COLD DISK (2026-10-15): the first read of a file named in
                `slowFiles` answers `slowTicks` ticks after it was asked, every
                later one at once - as a file read once is in the cache. */
            const auto cold = std::any_of (slowFiles.begin(), slowFiles.end(), [&request] (const std::string& name)
                                           { return request.mediaFile.find (name) != std::string::npos; })
                              && (warmed.insert (request.mediaFile).second || everyReadSlow);

            arms.push_back (request);
            waits.push_back (cold ? slowTicks : 0);
        }

        int slotCount() const override                      { return 2; }
        void setBeatClock (const cue::BeatClockState& state) override { beatClock = state; }
        cue::BeatClockState beatClock;
        bool launchAtSample (int track, int, std::int64_t) override { playing.insert (track); return true; }
        bool stop (int track) override                      { playing.erase (track); return true; }
        bool stopAtSample (int track, int, std::int64_t) override { playing.erase (track); return true; }
        void setLevelDb (int, double) override              {}
        void setRouting (int, const std::vector<cue::Coefficient>&) override {}
        bool isPlaying (int track) const override           { return playing.count (track) > 0; }
        bool isArmReady (int track) const override          { return ready.count (track) > 0; }
        std::int64_t samplesElapsed() const override        { return samples; }
        int blockSize() const override                      { return 128; }
        int sampleRate() const override                     { return 48000; }
        int channelsPerTrack() const override               { return 2; }

        void completeArms (Engine& engine)
        {
            std::vector<cue::ArmRequest> later;
            std::vector<int> laterWaits;

            for (std::size_t at = 0; at < arms.size(); ++at)
            {
                if (waits[at] > 0)
                {
                    later.push_back (arms[at]);
                    laterWaits.push_back (waits[at] - 1);
                    continue;
                }

                engine.submit (origin::engine, "audio.armed", { s (arms[at].runId), osc::Value::int32 (arms[at].track) });
                ready.insert (arms[at].track);
            }

            arms = std::move (later);
            waits = std::move (laterWaits);
        }

        std::set<std::string> slowFiles, warmed;
        int slowTicks = 0;
        bool everyReadSlow = false;     // a disk that is slow, and not only cold
        std::vector<int> waits;

        /*  A LINE FOR LTC (namespace draft §59, TC.7): every code started on
            it, its program, its first sample and its first frame. */
        struct Code
        {
            std::uint64_t program = 0;
            std::int64_t zero = 0;
            std::int64_t frame = 0;
        };

        bool placeTimecode (std::uint64_t program, std::int64_t zero, std::int64_t frame, timecode::Rate) override
        {
            codes.push_back ({ program, zero, frame });
            return true;
        }

        //  A rack's channels, by their tracks, and each gate opened and shut: the track, its second, the ramp's.
        int rackTrackOf (const std::string& channelId) const override
        {
            const auto found = rack.find (channelId);
            return found != rack.end() ? found->second : -1;
        }

        bool openLive (int track, std::int64_t sample, double seconds) override
        {
            opens.push_back ({ sample, seconds });
            return launchAtSample (track, 0, sample);
        }

        void shutLive (int, double seconds) override        { shuts.push_back ({ samples, seconds }); }

        std::map<std::string, int> rack;
        std::vector<std::pair<std::int64_t, double>> opens, shuts;

        std::vector<cue::ArmRequest> arms;
        std::set<int> ready, playing;
        std::vector<Code> codes;
        std::int64_t samples = 0;
    };

    /*  ONE MACHINE: its own engine, show, run table, sound, DCAs and faders,
        the show read from one text, the undo rule serve's. With no sound, a
        machine as `wfg replay` is. */
    struct Machine
    {
        explicit Machine (const std::string& showText, bool withSound = true)
        {
            engine.log().openInMemory ({});
            REQUIRE (doc::CanonicalXml::read (showText, document).ok);

            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerRunCommands (engine.commands(), runs);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);
            pair::registerPairCommands (engine.commands(), pairing);

            if (withSound)
                runner.setPlayer (&audio);

            runner.setSamplesPerTick (960);
            runner.setDcas (&dcas);
            runner.setLanes (&lanes);

            engine.setBeforeApply ([this] (const Command& command, const Event& event,
                                           const std::vector<osc::Value>& args, std::int64_t tick)
                                   { cue::beginUndoStep (document, nullptr, command, event, args, tick); });
        }

        /*  One tick, as serve runs one - without the Runner's hooks on the tick
            a seat goes in, as serve leaves them out then. `behind` is how many
            samples the count has gone past the tick's own when it is handled. */
        void tickOnce (std::int64_t tick, bool hooks = true, std::int64_t behind = 0)
        {
            audio.samples = tick * 960 + behind;

            if (hooks)
                runner.beforeTick (engine, tick);

            engine.processTick (tick);
            audio.completeArms (engine);
        }

        void go (std::int64_t tick, const std::string& listId, const std::string& cueId)
        {
            REQUIRE (engine.submit (std::string (origin::cli), "node.set", { s (cue::standbyAddressOf (listId)), s (cueId) }));
            tickOnce (tick);
            REQUIRE (engine.submit (std::string (origin::cli), "go"));
            tickOnce (tick + 1);
        }

        /** The live run of a cue, or empty. */
        std::string runOf (const std::string& cueId) const
        {
            for (const auto& run : runs.all())
                if (run.cue == cueId && ! run.isFinished() && ! run.onlyPrepared())
                    return run.id;

            return {};
        }

        std::string standbyOf (const std::string& listId) const
        {
            return document.getAttribute (cue::standbyAddressOf (listId)).value_or (std::string {});
        }

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds { doc::IdRegistry::withSeed (11) };
        cue::Runner runner { document, runs, runIds, focus };
        QuietPlayer audio;
        cue::DcaTable dcas;
        cue::LaneTable lanes;
        pair::Pairing pairing;
    };

    /*  A SHOW WITH EVERYTHING A POSITION CARRIES: a bed looping in a range for
        ever; a timeline scene - a sound at once, another two seconds in, two
        memos at three and six; a sequence of memos that steps on by itself,
        each holding its post-wait, so the engine names its members as it
        goes; a scene with a long member and a footer; a memo after; a DCA. */
    struct Show
    {
        Show()
        {
            doc::ShowDocument show;
            list = show.createList ("Sound").id;

            bed = show.createCue (list, 0, "media", "Bed").id;
            REQUIRE (show.setAttribute ("/godot/cue/" + bed + "/file", "bed.wav").ok);
            const auto range = show.createRange (bed, 2.0, 2.5);
            REQUIRE (range.ok);
            REQUIRE (show.setAttribute ("/godot/range/" + range.id + "/loops", "0").ok);

            scene = show.createCue (list, 1, "group", "Scene").id;
            REQUIRE (show.setAttribute ("/godot/cue/" + scene + "/mode", "timeline").ok);
            rain = show.createCue (scene, 0, "media", "Rain").id;
            REQUIRE (show.setAttribute ("/godot/cue/" + rain + "/file", "rain.wav").ok);
            thunder = show.createCue (scene, 1, "media", "Thunder").id;
            REQUIRE (show.setAttribute ("/godot/cue/" + thunder + "/file", "thunder.wav").ok);
            REQUIRE (show.setAttribute ("/godot/cue/" + thunder + "/preWait", "2").ok);
            lightsA = show.createCue (scene, 2, "memo", "Lights A").id;
            REQUIRE (show.setAttribute ("/godot/cue/" + lightsA + "/preWait", "3").ok);
            lightsB = show.createCue (scene, 3, "memo", "Lights B").id;
            REQUIRE (show.setAttribute ("/godot/cue/" + lightsB + "/preWait", "6").ok);

            walk = show.createCue (list, 2, "group", "Walk").id;
            REQUIRE (show.setAttribute ("/godot/cue/" + walk + "/advance", "auto").ok);

            for (int n = 0; n < 6; ++n)
            {
                const auto step = show.createCue (walk, n, "memo", "Step " + std::to_string (n + 1)).id;
                REQUIRE (show.setAttribute ("/godot/cue/" + step + "/postWait", "1").ok);
                steps.push_back (step);
            }

            other = show.createCue (list, 3, "group", "Other").id;
            REQUIRE (show.setAttribute ("/godot/cue/" + other + "/advance", "auto").ok);
            hold = show.createCue (other, 0, "memo", "Hold").id;
            REQUIRE (show.setAttribute ("/godot/cue/" + hold + "/preWait", "60").ok);
            const auto footer = show.createRole (other, "footer");
            REQUIRE (footer.ok);
            release = show.createCue (footer.id, 0, "memo", "Release").id;

            next = show.createCue (list, 4, "memo", "Next").id;
            after = show.createCue (list, 5, "memo", "After").id;

            dca = show.createDca ("Band").id;
            REQUIRE (! dca.empty());

            REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
            text = doc::CanonicalXml::write (show);
        }

        std::string text, list, bed, scene, rain, thunder, lightsA, lightsB, walk, other, hold, release, next, after, dca;
        std::vector<std::string> steps;
    };

    /*  THE LEADER'S EVENING: the bed, the scene, the walk; a DCA ridden and the
        faders flipped to the bed. */
    void playEvening (Machine& leader, const Show& show, std::int64_t& tick)
    {
        leader.go (tick, show.list, show.bed);
        tick += 20;
        leader.go (tick, show.list, show.scene);
        tick += 20;
        leader.go (tick, show.list, show.walk);
        tick += 2;

        leader.dcas.set (show.dca, -4.5);
        leader.lanes.flip (show.bed);
        leader.lanes.setArmed (cue::levelLaneKey, true);
    }

    struct RunLine
    {
        std::string id, cue, state, parent;

        bool operator== (const RunLine& other) const
        {
            return id == other.id && cue == other.cue && state == other.state && parent == other.parent;
        }
    };

    /** The runs a summary would say: live, and not only made ready. */
    std::map<std::string, RunLine> liveLines (const cue::RunTable& runs)
    {
        std::map<std::string, RunLine> out;

        for (const auto& run : runs.all())
            if (! run.isFinished() && ! run.onlyPrepared())
                out[run.id] = { run.id, run.cue, run.state, run.parent };

        return out;
    }

    std::string spelled (const std::map<std::string, RunLine>& lines)
    {
        std::string out;

        for (const auto& [id, line] : lines)
            out += id + " " + line.cue + " " + line.state + " under " + (line.parent.empty() ? "-" : line.parent) + "\n";

        return out;
    }

    std::vector<LogRecord> recordsOf (Engine& engine, const std::string& command)
    {
        std::vector<LogRecord> out;

        for (auto& record : LogFile::parse (engine.log().contents()).records)
            if (record.command == command)
                out.push_back (std::move (record));

        return out;
    }
}

//==============================================================================
TEST_CASE ("seat: a position reads back as it was written - lists, runs, rounds, fades, trims, faders, names - in any locale")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    const Show show;
    Machine leader { show.text };
    std::int64_t tick = 50;
    playEvening (leader, show, tick);

    for (; tick < 200; ++tick)
        leader.tickOnce (tick);

    const auto at = leader.runner.positionNow (tick, 41);
    const auto text = pair::toText (at);

    //  What it carried: the rows, a list's history, the bed in its slice, the scene, the walk, the trims, the faders.
    CHECK (at.counter == 41u);
    CHECK (at.tick == tick);
    CHECK (std::any_of (at.rows.begin(), at.rows.end(), [&show] (const pair::Position::Row& row)
                        { return row.address == cue::standbyAddressOf (show.list); }));
    CHECK (std::none_of (at.rows.begin(), at.rows.end(), [] (const pair::Position::Row& row)
                         { return row.address.find ("DeviceId") != std::string::npos
                                    || row.address.find ("Settled") != std::string::npos; }));
    REQUIRE (at.lists.size() == 1u);
    CHECK (at.lists.front().history.size() >= 3u);

    const auto* bed = at.runNamed (leader.runOf (show.bed));
    REQUIRE (bed != nullptr);
    CHECK (bed->state == cue::runState::playing);
    CHECK (bed->range == 0);
    CHECK (bed->slicePlayed > 1.0);              // looped round its half second more than twice

    const auto* scene = at.runNamed (leader.runOf (show.scene));
    REQUIRE (scene != nullptr);
    CHECK (scene->kind == "group");
    CHECK (scene->iteration == 1);
    CHECK (! scene->round.empty());
    CHECK (std::any_of (at.groups.begin(), at.groups.end(), [scene] (const cue::GroupJob& job) { return job.run == scene->id; }));

    CHECK (at.dcas.count (show.dca) == 1u);
    CHECK (at.laneCue == show.bed);
    CHECK (at.laneArmed == std::vector<std::string> { cue::levelLaneKey });
    CHECK (at.names.salt == leader.runner.runNames().salt());
    CHECK (! at.names.counts.empty());

    //  AND READ BACK, every value: the same text written again, and the same values.
    std::string why;
    const auto read = pair::readPosition (text, &why);
    INFO (why);
    REQUIRE (read.has_value());
    CHECK (pair::toText (*read) == text);
    CHECK (read->names == at.names);
    CHECK (read->runs.size() == at.runs.size());
    CHECK (read->dcas == at.dcas);
    CHECK (read->runNamed (bed->id)->slicePlayed == doctest::Approx (bed->slicePlayed).epsilon (1e-12));
    CHECK (std::bit_cast<std::uint64_t> (read->dcas.at (show.dca)) == std::bit_cast<std::uint64_t> (-4.5));

    //  A NUMBER WITH A POINT, whatever the locale: never a comma inside a d: atom.
    CHECK (text.find ("d:-4.5") != std::string::npos);
    CHECK (text.find ("d:-4,5") == std::string::npos);

    //  REBASED: every tick moved, nothing else.
    auto moved = *read;
    moved.rebase (1000);
    CHECK (moved.tick == at.tick + 1000);
    CHECK (moved.runNamed (scene->id)->launchTick == scene->launchTick + 1000);
    CHECK (moved.lists.front().history.front().tick == at.lists.front().history.front().tick + 1000);

    //  REFUSED, never half read: a text cut short, a format this build does not write, a line that is not one.
    CHECK_FALSE (pair::readPosition (text.substr (0, text.size() / 2)).has_value());
    const auto format = std::to_string (pair::Position::format);
    CHECK_FALSE (pair::readPosition ("position i:" + std::to_string (pair::Position::format + 1) + " h:1 h:1\nend\n").has_value());
    CHECK_FALSE (pair::readPosition ("position i:" + format + " h:1 h:1\nrun s:\"A\"\nend\n").has_value());
    CHECK (pair::readPosition ("position i:" + format + " h:1 h:1\nend\n").has_value());

    //  THE SHOW HELD (PRD §3.34): said only when it is, and read back.
    CHECK_FALSE (read->showPaused);
    CHECK (text.find ("held") == std::string::npos);
    auto paused = *read;
    paused.showPaused = true;
    const auto again = pair::readPosition (pair::toText (paused));
    REQUIRE (again.has_value());
    CHECK (again->showPaused);
}

//==============================================================================
namespace
{
    /** Every preparation the horizon has made, by name and cue. */
    std::set<std::pair<std::string, std::string>> preparationsOf (const cue::RunTable& runs)
    {
        std::set<std::pair<std::string, std::string>> out;

        for (const auto& run : runs.all())
            if (! run.isFinished() && run.onlyPrepared())
                out.emplace (run.id, run.cue);

        return out;
    }

    std::string differenceAt (Machine& leader, std::int64_t leaderTick, Machine& follower, std::int64_t localTick)
    {
        pair::Labels labels;
        labels.cue = [&follower] (const std::string& id) { return follower.runner.labelOf (id); };

        auto theirs = leader.runner.summaryNow (leaderTick, 0);
        auto ours = follower.runner.summaryNow (localTick, 0);
        return pair::differenceOf (theirs, ours, labels);
    }
}

TEST_CASE ("seat: an engine that was elsewhere is seated where the leader is - its own runs ended with no footer, the leader's made under their names at their playheads, the standby written, the names drawn alike, one record a replay seats alike")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    const Show show;
    Machine leader { show.text }, follower { show.text };

    //  Each machine's own randomness: a salt of its own.
    follower.runIds.drawSeed();
    follower.runner.runNames().setSalt (follower.runner.runNames().salt() ^ 0x5a5a5a5au);
    REQUIRE (follower.runner.runNames().salt() != leader.runner.runNames().salt());

    std::int64_t tick = 50;
    playEvening (leader, show, tick);

    for (; tick < 200; ++tick)
        leader.tickOnce (tick);

    /*  THE FOLLOWER WAS ELSEWHERE: a scene of its own running, its member
        holding and its footer still to come, the standby on another cue. */
    std::int64_t local = 3000;
    follower.go (local, show.list, show.other);
    local += 2;

    for (int n = 0; n < 10; ++n)
        follower.tickOnce (local++);

    const auto ownScene = follower.runOf (show.other);
    REQUIRE (! ownScene.empty());
    REQUIRE (follower.engine.submit (std::string (origin::cli), "node.set",
                                     { s (cue::standbyAddressOf (show.list)), s (show.after) }));
    follower.tickOnce (local++);

    /*  THE LEADER'S POSITION, as its last tick left it, read on the follower's
        clock and applied in the follower's next tick - the slot, so on time. */
    const auto leaderTick = tick - 1;
    auto at = leader.runner.positionNow (leaderTick, 7);
    at.rebase (local - leaderTick);

    REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (at)) }));
    follower.tickOnce (local, false);

    const auto seats = recordsOf (follower.engine, "pair.seat");
    REQUIRE (seats.size() == 1u);
    CHECK (seats.front().kind == LogRecord::Kind::applied);
    CHECK (follower.runner.seatNotes().empty());

    //  ITS OWN SCENE ENDED, no footer, and gone from the table; the standby the leader's.
    CHECK (follower.runs.find (ownScene) == nullptr);
    CHECK (follower.standbyOf (show.list) == leader.standbyOf (show.list));

    //  THE LEADER'S RUNS, UNDER THE LEADER'S NAMES, the scene in its round.
    {
        const auto theirs = liveLines (leader.runs);
        const auto ours = liveLines (follower.runs);
        INFO ("leader:\n" << spelled (theirs) << "follower:\n" << spelled (ours));
        REQUIRE (theirs.size() == ours.size());

        for (const auto& [id, line] : theirs)
        {
            REQUIRE (ours.count (id) == 1u);
            CHECK (ours.at (id).cue == line.cue);
            CHECK (ours.at (id).parent == line.parent);
        }

        const auto* scene = follower.runs.find (leader.runOf (show.scene));
        REQUIRE (scene != nullptr);
        CHECK (scene->iteration == leader.runs.find (scene->id)->iteration);
        CHECK (scene->round == leader.runs.find (scene->id)->round);
    }

    //  TONIGHT'S, AND THE NAMES.
    CHECK (follower.dcas.trimOf (show.dca) == doctest::Approx (-4.5));
    CHECK (follower.lanes.cue() == show.bed);
    CHECK (follower.lanes.isArmed (cue::levelLaneKey));
    CHECK (follower.runner.runNames().salt() == leader.runner.runNames().salt());
    CHECK (follower.runner.runNames().next ("root:" + show.next, show.next)
           == leader.runner.runNames().next ("root:" + show.next, show.next));

    /*  AND FROM THEN ON, TICK FOR TICK: the leader's tick and the follower's a
        seat apart - the scene's memos coming due, the walk stepping on and
        naming its members, the bed looping - and every summary the same, once
        the seated sounds have started. */
    std::string firstDifference;
    std::int64_t compared = 0;

    for (int n = 1; n <= 260; ++n)
    {
        leader.tickOnce (leaderTick + n);
        follower.tickOnce (local + n);

        if (n <= follower.runner.seatSettleTicks())
            continue;

        ++compared;

        if (! firstDifference.empty())
            continue;

        if (const auto difference = differenceAt (leader, leaderTick + n, follower, local + n); ! difference.empty())
            firstDifference = "after " + std::to_string (n) + " ticks: " + difference;
        else if (! (liveLines (leader.runs) == liveLines (follower.runs)))
            firstDifference = "after " + std::to_string (n) + " ticks, the run tables:\n" + spelled (liveLines (leader.runs))
                            + "against\n" + spelled (liveLines (follower.runs));
    }

    CHECK (firstDifference == "");
    CHECK (compared > 240);

    //  NO FOOTER EVER RAN for the scene the seat ended; the walk named the same members on both.
    CHECK (std::none_of (follower.runs.all().begin(), follower.runs.all().end(),
                         [&show] (const cue::Run& run) { return run.cue == show.release; }));
    CHECK (preparationsOf (follower.runs) == preparationsOf (leader.runs));

    //  ONE RECORD, AND A REPLAY OF THE FOLLOWER'S LOG IS SEATED ALIKE.
    Machine replayed { show.text, false };
    const auto result = wfg::replay (replayed.engine, LogFile::parse (follower.engine.log().contents()));

    std::string mismatches;
    for (const auto& mismatch : result.mismatches)
        mismatches += mismatch + "\n";

    INFO (mismatches);
    CHECK (result.ok);
    CHECK (spelled (liveLines (replayed.runs)) == spelled (liveLines (follower.runs)));
    CHECK (replayed.standbyOf (show.list) == follower.standbyOf (show.list));
    CHECK (replayed.runner.runNames().position() == follower.runner.runNames().position());
}

TEST_CASE ("seat: a follower that joined after an agent had begun numbers its steps as the leader does, so the one taken back is the one asked for (proofread 2026-12-28, 07-document 4)")
{
    const Show show;
    std::int64_t tick = 50;

    const auto apply = [] (Machine& machine, std::int64_t at, const std::string& from, const std::string& command,
                           std::vector<osc::Value> args)
    {
        REQUIRE (machine.engine.submit (from, command, std::move (args)));
        machine.tickOnce (at);
    };

    const auto rename = [&apply] (Machine& machine, std::int64_t at, const std::string& from, const std::string& cueId,
                                  const std::string& name)
    {
        apply (machine, at, from, "node.set", { s ("/godot/cue/" + cueId + "/name"), s (name) });
    };

    const auto numbers = [] (const Machine& machine)
    {
        std::vector<std::uint64_t> out;

        for (const auto& step : machine.document.agentSteps())
            out.push_back (step.number);

        return out;
    };

    //  Two of the agent's on the main alone.
    Machine leader { show.text };
    leader.engine.setAfterApply ([&leader] { leader.document.endCommand(); });
    rename (leader, ++tick, "mcp", show.next, "One");
    rename (leader, ++tick, "mcp", show.after, "Two");

    //  The backup opens the show as it is now, follows, and is seated.
    Machine follower { doc::CanonicalXml::write (leader.document) };
    follower.engine.setAfterApply ([&follower] { follower.document.endCommand(); });
    follower.pairing.followBegins = [&follower] { follower.document.clearHistory(); };
    apply (follower, tick, std::string (origin::engine), "pair.hold", { s ("backup"), s ("following"), s ("leader-found") });
    REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat",
                                     { s (pair::toText (leader.runner.positionNow (tick, 2))) }));
    follower.tickOnce (++tick, false);
    CHECK (follower.runner.seatNotes().empty());

    //  Five more, on both.
    for (std::size_t n = 0; n < 5; ++n)
    {
        ++tick;
        rename (leader, tick, "mcp", show.steps[n], "The agent's " + std::to_string (n));
        rename (follower, tick, "main:mcp", show.steps[n], "The agent's " + std::to_string (n));
    }

    CHECK (numbers (leader) == std::vector<std::uint64_t> { 1, 2, 3, 4, 5, 6, 7 });
    CHECK (numbers (follower) == std::vector<std::uint64_t> { 3, 4, 5, 6, 7 });

    ++tick;
    apply (leader, tick, "mcp", "agent.undo", { osc::Value::int32 (4) });
    apply (follower, tick, "main:mcp", "agent.undo", { osc::Value::int32 (4), s ("node.set") });
    CHECK (leader.document.getAttribute ("/godot/cue/" + show.steps[1] + "/name") == "Step 2");
    CHECK (doc::CanonicalXml::write (follower.document) == doc::CanonicalXml::write (leader.document));

    //  One from before it followed is not there to take back, and says so.
    CHECK (follower.document.undoAgentStep (2).reason == "nothing-to-undo");

    //  Seated again, the steps it has keep their numbers; and the count is no run's name.
    REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat",
                                     { s (pair::toText (leader.runner.positionNow (tick, 8))) }));
    follower.tickOnce (++tick, false);
    CHECK (numbers (follower) == std::vector<std::uint64_t> { 3, 4, 5, 6, 7 });
    CHECK (follower.runner.runNames().position() == leader.runner.runNames().position());
}

//==============================================================================
namespace
{
    /*  THE WIRE AS A TCP CONNECTION IS: in order, each frame arriving no sooner
        than the one before it, a random 0 to 15 ms after it left. */
    struct JitteryWire
    {
        struct Frame
        {
            Clock::time_point at;
            osc::Packet packet;
        };

        explicit JitteryWire (unsigned seed) : random (seed) {}

        pair::Stream::Send send()
        {
            return [this] (const std::string&, const std::vector<std::uint8_t>& bytes)
            {
                const auto decoded = osc::decode (bytes.data(), bytes.size());

                if (! decoded.ok)
                    return false;

                auto at = sentAt + std::chrono::microseconds (jitter (random));
                at = std::max (at, lastArrival);
                lastArrival = at;
                frames.push_back ({ at, decoded.packet });
                return true;
            };
        }

        void deliverUpTo (Clock::time_point now, pair::Receiver& receiver)
        {
            while (! frames.empty() && frames.front().at <= now)
            {
                receiver.deliver ("127.0.0.1:5010", frames.front().packet, frames.front().at);
                frames.pop_front();
            }
        }

        std::mt19937 random;
        std::uniform_int_distribution<int> jitter { 0, 15000 };
        Clock::time_point sentAt {}, lastArrival {};
        std::deque<Frame> frames;
    };

    osc::Packet packetOf (const std::vector<std::uint8_t>& bytes)
    {
        const auto decoded = osc::decode (bytes.data(), bytes.size());
        REQUIRE (decoded.ok);
        return decoded.packet;
    }
}

TEST_CASE ("seat: two engines on one show - a follower that joins late is seated, its runs the leader's for two hundred ticks and in step; a run stopped on it by hand puts it out of step until a realign")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    const Show show;
    Machine main { show.text }, backup { show.text };
    backup.runIds.drawSeed();
    backup.runner.runNames().setSalt (backup.runner.runNames().salt() ^ 0x0f0f0f0fu);

    //  THE LEADER'S HALF, as serve wires it: the stream, its position and its summaries.
    pair::Stream stream { "S1" };
    stream.setLeading (true);
    main.engine.setAfterRecord ([&stream] (const LogRecord& record, const Command* command) { stream.keep (record, command); });
    stream.setPositionMaker ([&main] (std::int64_t at, std::uint64_t counter)
                             { return pair::toText (main.runner.positionNow (at, counter)); });
    stream.setSummaryMaker ([&main] (std::int64_t at, std::uint64_t counter)
                            { return pair::summaryBytes (main.runner.summaryNow (at, counter)); });

    unsigned seed = 11;
    SUBCASE ("one evening's jitter")    { seed = 11; }
    SUBCASE ("another evening's")       { seed = 2027; }

    JitteryWire wire { seed };
    stream.setSend (wire.send());

    //  THE FOLLOWER'S, as serve wires it.
    pair::Receiver receiver;
    pair::Follower following { [&backup] (Event event) { return backup.engine.submit (std::move (event)); } };
    pair::InStep inStep;
    pair::Labels labels;
    labels.cue = [&backup] (const std::string& id) { return backup.runner.labelOf (id); };
    labels.list = labels.cue;

    receiver.setOnRecord ([&following] (std::uint64_t, const LogRecord& record) { following.record (record); });
    receiver.setOnBeat ([&following] (std::int64_t mainTick, Clock::time_point at) { following.beat (mainTick, at); });
    receiver.setOnPosition ([&following] (std::uint64_t, std::int64_t mainTick, std::string text)
                            { following.position (mainTick, std::move (text)); });
    receiver.setOnSummary ([&inStep] (pair::Summary summary) { inStep.heard (std::move (summary)); });

    pair::FollowGate gate { backup.engine.commands(), [] (std::vector<std::uint8_t>) { return true; } };
    backup.engine.setGate ([&gate] (Event& event) { return gate.take (event); });
    backup.engine.setAfterRecord ([&following, &inStep, &backup] (const LogRecord& record, const Command*)
                                  {
                                      following.applied (record);

                                      if (record.command == "pair.seat" && record.kind == LogRecord::Kind::applied)
                                          inStep.seated (record.tick + backup.runner.seatSettleTicks());
                                  });

    /*  THE TWO CLOCKS, 7 ms out of phase: the backup's counter far ahead of
        the main's, or behind it - a machine started after its main, whose
        clock reads the main's first sounds as ticks before its own first. */
    std::int64_t clockBase = 2000;
    SUBCASE ("the backup's clock ahead of the main's")  { clockBase = 2000; }
    SUBCASE ("the backup's clock behind the main's")    { clockBase = -150; }

    const auto mainDue = [] (std::int64_t at) { return t0 + 20ms * at; };
    const auto backupDue = [clockBase] (std::int64_t local) { return t0 + 20ms * (local - clockBase) + 7ms; };

    /*  AND A COLD DISK ON THE BACKUP (blackbox.pair-seat on a loaded runner,
        2026-10-15): its first read of Rain's file answers five ticks past the
        seat's lead. The sound is moved into its file by the lateness, once,
        and plays in step - where it used to start late and stay behind until
        somebody pressed Realign. Compared from its moved launch on. */
    auto coldDisk = false;
    SUBCASE ("a backup whose disk answers at once")                         { coldDisk = false; }
    SUBCASE ("a backup whose first read of a sound answers past the seat's lead") { coldDisk = true; }

    if (coldDisk)
    {
        backup.audio.slowFiles = { "rain.wav" };
        backup.audio.slowTicks = cue::Runner::seatLeadTicks + 5;
    }

    const auto coldWait = coldDisk ? backup.audio.slowTicks + cue::Runner::seatLeadTicks + 4 : 0;

    //  THE MAIN'S EVENING, BEFORE THE BACKUP IS THERE.
    std::int64_t mainTick = 50;
    playEvening (main, show, mainTick);

    for (; mainTick < 200; ++mainTick)
    {
        main.tickOnce (mainTick);
        wire.sentAt = mainDue (mainTick) + 2ms;
        stream.afterTick (mainTick, 1.0);
    }

    //  THE BACKUP JOINS: it says hello from now, and follows.
    pair::wire::Hello hello;
    hello.machine = "backup";
    hello.role = "backup";
    hello.lastCounter = pair::wire::fromNow;
    hello.stream = "S1";
    hello.state = "following";
    hello.ownStream = "S2";
    hello.described = true;
    stream.received ("ws:127.0.0.1:50001", packetOf (pair::wire::helloBytes (hello)), mainDue (mainTick));
    receiver.startAfresh ("S1");
    following.start();
    backup.engine.setGated (true);

    /*  TICK BY TICK, each machine on its own clock. On the backup's, after the
        seat has settled, the summaries say whether it is in step, and its run
        table is laid against the main's of the same moment - the main's tick
        the follower's slot names. */
    std::map<std::int64_t, std::map<std::string, RunLine>> mainRuns;
    std::map<std::int64_t, pair::Summary> mainSummaries;
    std::int64_t localTick = clockBase + mainTick + 3;
    std::int64_t seatedAt = -1, compared = 0, inStepTicks = 0;
    std::string firstDifference;

    std::string plantedRun, outOfStep;
    std::int64_t plantedAt = -1, realignedAt = -1, backInStepAt = -1;

    const auto lastMainTick = mainTick + 520 + coldWait;

    while (mainTick <= lastMainTick)
    {
        if (mainDue (mainTick) <= backupDue (localTick))
        {
            main.tickOnce (mainTick);
            wire.sentAt = mainDue (mainTick) + 2ms;
            stream.afterTick (mainTick, 1.0);
            mainRuns[mainTick] = liveLines (main.runs);
            mainSummaries[mainTick] = main.runner.summaryNow (mainTick, 0);
            ++mainTick;
            continue;
        }

        const auto now = backupDue (localTick);
        wire.deliverUpTo (now, receiver);
        receiver.drain (now, 1.0);
        const auto seatsBefore = following.seats();
        following.beforeTick (localTick, now, 0.0004);
        backup.tickOnce (localTick, following.seats() == seatsBefore);

        inStep.afterTick (localTick, following.offset(), following.delayFixed() && ! following.seatHeld(),
                          [&backup, localTick] { return backup.runner.summaryNow (localTick, 0); }, labels);

        if (seatedAt < 0 && following.seats() > 0)
            seatedAt = localTick;

        if (inStep.inStep())
            ++inStepTicks;

        //  THE SEAT SETTLED: two hundred ticks of the main's runs, a delay later.
        const auto settle = backup.runner.seatSettleTicks() + coldWait;

        if (seatedAt >= 0 && plantedAt < 0 && localTick > seatedAt + settle && localTick <= seatedAt + settle + 200)
        {
            if (const auto theirs = mainRuns.find (localTick - following.offset()); theirs != mainRuns.end())
            {
                ++compared;

                if (firstDifference.empty() && ! (liveLines (backup.runs) == theirs->second))
                    firstDifference = "local tick " + std::to_string (localTick) + ", the main's "
                                    + std::to_string (theirs->first) + ":\n" + spelled (theirs->second)
                                    + "against\n" + spelled (liveLines (backup.runs));

                //  AND THE PLAYHEADS, every tick and not every fifth: within two ticks of the main's.
                if (firstDifference.empty())
                    if (const auto difference = pair::differenceOf (mainSummaries.at (theirs->first),
                                                                    backup.runner.summaryNow (localTick, 0), labels);
                        ! difference.empty())
                        firstDifference = "local tick " + std::to_string (localTick) + ": " + difference;
            }
        }

        /*  A DIFFERENCE PLANTED BY HAND: the bed killed on the backup alone, as
            its engine might have decided - the leader's plays on. */
        if (seatedAt >= 0 && plantedAt < 0 && localTick == seatedAt + settle + 210)
        {
            INFO ("differs: " << inStep.differs() << "; run tables: " << firstDifference
                  << "; compared " << inStep.compared() << ", mismatched " << inStep.mismatched());
            REQUIRE (inStep.inStep());
            plantedRun = backup.runOf (show.bed);
            REQUIRE (! plantedRun.empty());
            REQUIRE (backup.engine.submit (std::string (origin::engine), "run.kill", { s (plantedRun) }));
            plantedAt = localTick;
        }

        //  OUT OF STEP, SAID - then a realign asked of the leader, as `pair.realign` asks.
        if (plantedAt >= 0 && realignedAt < 0 && ! inStep.inStep() && ! inStep.differs().empty())
        {
            outOfStep = inStep.differs();
            stream.received ("ws:127.0.0.1:50001", osc::Packet::message (pair::wire::seat, {}), now);
            realignedAt = localTick;
        }

        if (realignedAt >= 0 && backInStepAt < 0 && following.seats() > 1 && inStep.inStep())
            backInStepAt = localTick;

        ++localTick;
    }

    MESSAGE ("offset " << following.offset() << ", delay " << following.delay() << ", seated at local tick "
             << seatedAt << ", seats " << following.seats() << ", run tables compared " << compared
             << ", summaries compared " << inStep.compared() << ", mismatched " << inStep.mismatched()
             << ", out of step: \"" << outOfStep << "\", in step again " << (backInStepAt - realignedAt)
             << " ticks after the realign was asked");

    //  SEATED ONCE ON JOINING, AND THE MAIN'S POSITION SENT FOR IT.
    REQUIRE (seatedAt >= 0);

    //  THE COLD READ: one sound moved into its file by its lateness, and counted.
    if (coldDisk)
        CHECK (backup.runner.lateLaunches() >= 1);
    CHECK (stream.positionsSent() >= 1);
    CHECK (following.seatsDropped() == 0);

    //  ITS RUNS THE MAIN'S, UNDER THE MAIN'S NAMES, FOR TWO HUNDRED TICKS.
    CHECK (firstDifference == "");
    CHECK (compared >= 190);
    CHECK (inStepTicks > 150);

    //  A RUN STOPPED HERE ALONE: OUT OF STEP, IN WORDS - AND A REALIGN SEATS IT AGAIN.
    REQUIRE (plantedAt >= 0);
    CHECK (outOfStep == "cue Bed is running on the main, not here");
    REQUIRE (realignedAt >= 0);
    CHECK (stream.positionsSent() >= 2);
    CHECK (following.seats() >= 2);
    CHECK (backInStepAt >= 0);
    CHECK (backup.runOf (show.bed) == main.runOf (show.bed));
    CHECK (inStep.inStep());
    CHECK (inStep.differs() == "");

    //  THE SEATS ARE THE ENGINE'S RECORDS ON THE FOLLOWER: two, applied.
    const auto seats = recordsOf (backup.engine, "pair.seat");
    CHECK (seats.size() == static_cast<std::size_t> (following.seats()));
    CHECK (std::all_of (seats.begin(), seats.end(), [] (const LogRecord& record)
                        { return record.kind == LogRecord::Kind::applied && record.origin == origin::engine; }));
}

//==============================================================================
/*  RD.12: THE MACHINE FOLLOWED HEARS WHAT ITS FOLLOWER JUDGED. Two engines on
    one show joined by the real stream and receiver, as above, and on the
    follower RD.10's show check beside RD.8's: the follower says its verdicts
    up the link as serve says them (`pair::verdictOf`, `wire::verdictBytes`,
    every half second and on a change), and the leader's rows and alarm are
    read as serve reads them (`Stream::followerVerdict`, `verdictRowsInto`,
    `pair::alarm`). In step and the same show, the leader says nothing; a cue
    killed on the follower alone, and its alarm says so in the follower's words
    with what mends it - on the follower; realigned, in step again; a cue's
    level changed on the follower alone, and the leader's alarm says the show
    differs, naming the cue; the follower silent for the timeout, and the rows
    read not known; a verdict again, then its connection closed - not known at
    once. */
TEST_CASE ("seat: the machine followed hears its follower's verdicts - not in step, a show that differs, said in its rows and its alarm; silent or gone, not known (RD.12)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    const Show show;
    Machine main { show.text }, backup { show.text };
    backup.runIds.drawSeed();
    backup.runner.runNames().setSalt (backup.runner.runNames().salt() ^ 0x0f0f0f0fu);

    //  EACH MACHINE'S SHOW, FINGERPRINTED as its worker would: again whenever its show moves.
    const pair::Fingerprinter mainPrinter { juce::File(), {}, {} };
    const pair::Fingerprinter backupPrinter { juce::File(), {}, {} };
    std::shared_ptr<const pair::ShowState> mainPrint, backupPrint;

    const auto printsNow = [&]
    {
        if (mainPrint == nullptr || mainPrint->print->revision != main.document.showRevision())
            mainPrint = mainPrinter.make (main.document.root(), main.document.showRevision());

        if (backupPrint == nullptr || backupPrint->print->revision != backup.document.showRevision())
            backupPrint = backupPrinter.make (backup.document.root(), backup.document.showRevision());
    };

    printsNow();

    //  THE LEADER'S HALF, as serve wires it: the stream, its position, its summaries with its show, its show check.
    pair::Stream stream { "S1" };
    stream.setLeading (true);
    main.engine.setAfterRecord ([&stream] (const LogRecord& record, const Command* command) { stream.keep (record, command); });
    stream.setPositionMaker ([&main] (std::int64_t at, std::uint64_t counter)
                             { return pair::toText (main.runner.positionNow (at, counter)); });
    stream.setSummaryMaker ([&main, &mainPrint] (std::int64_t at, std::uint64_t counter)
                            {
                                auto summary = main.runner.summaryNow (at, counter);
                                summary.showFingerprint = mainPrint->print->fingerprint;
                                summary.mediaDigest = mainPrint->print->mediaDigest;
                                return pair::summaryBytes (summary);
                            });

    JitteryWire wire { 11 };
    stream.setSend (wire.send());
    pair::ShowCheck leaderCheck;

    //  THE FOLLOWER'S, as serve wires it.
    pair::Receiver receiver;
    pair::Follower following { [&backup] (Event event) { return backup.engine.submit (std::move (event)); } };
    pair::InStep inStep;
    pair::ShowCheck showCheck;
    pair::Labels labels;
    labels.cue = [&backup] (const std::string& id) { return backup.runner.labelOf (id); };
    labels.list = labels.cue;

    receiver.setOnRecord ([&following] (std::uint64_t, const LogRecord& record) { following.record (record); });
    receiver.setOnBeat ([&following] (std::int64_t mainTick, Clock::time_point at) { following.beat (mainTick, at); });
    receiver.setOnPosition ([&following] (std::uint64_t, std::int64_t mainTick, std::string text)
                            { following.position (mainTick, std::move (text)); });
    receiver.setOnSummary ([&inStep, &showCheck] (pair::Summary summary)
                           {
                               showCheck.heard (summary.tick, summary.showFingerprint, summary.mediaDigest);
                               inStep.heard (std::move (summary));
                           });

    pair::FollowGate gate { backup.engine.commands(), [] (std::vector<std::uint8_t>) { return true; } };
    backup.engine.setGate ([&gate] (Event& event) { return gate.take (event); });
    backup.engine.setAfterRecord ([&following, &inStep, &backup] (const LogRecord& record, const Command*)
                                  {
                                      following.applied (record);

                                      if (record.command == "pair.seat" && record.kind == LogRecord::Kind::applied)
                                          inStep.seated (record.tick + backup.runner.seatSettleTicks());
                                  });

    const std::string followerOrigin = "ws:127.0.0.1:50001";
    constexpr std::int64_t clockBase = 2000;
    const auto mainDue = [] (std::int64_t at) { return t0 + 20ms * at; };
    const auto backupDue = [] (std::int64_t local) { return t0 + 20ms * (local - clockBase) + 7ms; };

    //  THE MAIN'S EVENING, then the backup joins and follows from now.
    std::int64_t mainTick = 50;
    playEvening (main, show, mainTick);

    for (; mainTick < 200; ++mainTick)
    {
        main.tickOnce (mainTick);
        printsNow();
        wire.sentAt = mainDue (mainTick) + 2ms;
        stream.afterTick (mainTick, 1.0);
    }

    pair::wire::Hello hello;
    hello.machine = "backup";
    hello.role = "backup";
    hello.lastCounter = pair::wire::fromNow;
    hello.stream = "S1";
    hello.state = "following";
    hello.ownStream = "S2";
    hello.described = true;
    stream.received (followerOrigin, packetOf (pair::wire::helloBytes (hello)), mainDue (mainTick));
    receiver.startAfresh ("S1");
    following.start();
    backup.engine.setGated (true);

    /*  WHAT THE LEADER READS, AS SERVE READS IT: its rows from what the
        follower last said, and its alarm - a main leading a follower that is
        there. */
    pair::Situation linked;
    linked.role = pair::Role::main;
    linked.linked = true;
    linked.peerSeat = pair::Seat::following;
    const pair::Seated leading { pair::Role::main, pair::Seat::leading, "follower-linked" };

    pair::FollowReading rows;
    std::string alarm;

    const auto readLeader = [&] (Clock::time_point now)
    {
        const auto* said = stream.followerVerdict (now, 1.0);
        pair::verdictRowsInto (rows, said);
        alarm = pair::alarm (leading, linked, {}, said != nullptr ? *said : pair::FollowerVerdict {});
    };

    //  WHAT THE FOLLOWER SAYS, AS SERVE SAYS IT - unless it has fallen silent.
    pair::FollowerVerdict said;
    std::int64_t saidAt = -1000000, verdictsSent = 0;
    auto silent = false;

    std::int64_t localTick = clockBase + mainTick + 3;
    const auto lastMainTick = mainTick + 1400;

    //  The milestones, each the main's tick it was read at.
    std::int64_t toldInStep = -1, planted = -1, toldApart = -1, toldBack = -1, edited = -1, toldShow = -1,
                 silentFrom = -1, toldUnknown = -1, spokeAgain = -1, closedAt = -1;
    std::string apartRows, apartAlarm, showRows, showAlarm, followerShowSaid, unknownAlarm = "(never read)";
    std::string rainLevel;

    while (mainTick <= lastMainTick && closedAt < 0)
    {
        if (mainDue (mainTick) <= backupDue (localTick))
        {
            main.tickOnce (mainTick);
            printsNow();
            wire.sentAt = mainDue (mainTick) + 2ms;
            stream.afterTick (mainTick, 1.0);

            //  The follower's questions about the show, answered down the channel they came by.
            leaderCheck.drain();
            leaderCheck.answer (mainPrint.get(), true, [&showCheck] (const std::string&, const std::vector<std::uint8_t>& bytes)
                                {
                                    showCheck.received ("127.0.0.1:5010", packetOf (bytes));
                                    return true;
                                });

            readLeader (mainDue (mainTick));

            //  IN STEP AND THE SAME SHOW: the leader's rows say so, and its alarm nothing.
            if (toldInStep < 0 && rows.peerInStep == "yes" && rows.peerShowMatch == "yes")
            {
                toldInStep = mainTick;
                CHECK (alarm.empty());
                CHECK (rows.peerDiffers.empty());
                CHECK (rows.peerShowDiffers.empty());
            }

            //  OUT OF STEP, SAID ON THE LEADER - and the follower asks to be seated again.
            if (planted >= 0 && toldApart < 0 && rows.peerInStep == "no")
            {
                toldApart = mainTick;
                apartRows = rows.peerDiffers;
                apartAlarm = alarm;
                stream.received (followerOrigin, osc::Packet::message (pair::wire::seat, {}), mainDue (mainTick));
            }

            //  IN STEP AGAIN, SAID ON THE LEADER - and then a cue's level changed on the follower alone.
            if (toldApart >= 0 && toldBack < 0 && following.seats() > 1 && rows.peerInStep == "yes")
            {
                toldBack = mainTick;
                CHECK (alarm.empty());

                const auto rain = "/godot/cue/" + show.rain + "/level";
                REQUIRE (backup.document.setAttribute (rain, "-12").ok);
                rainLevel = backup.document.getAttribute (rain).value_or (std::string {});
                edited = mainTick;
            }

            //  THE SHOW DIFFERS, SAID ON THE LEADER - and the follower then falls silent.
            if (edited >= 0 && toldShow < 0 && rows.peerShowMatch == "no")
            {
                toldShow = mainTick;
                showRows = rows.peerShowDiffers;
                showAlarm = alarm;
                followerShowSaid = showCheck.differs();
                CHECK (rows.peerInStep == "yes");
                silent = true;
                silentFrom = mainTick;
            }

            //  SILENT FOR THE TIMEOUT: nothing known - and then it speaks again.
            if (silentFrom >= 0 && toldUnknown < 0 && rows.peerInStep == "unknown" && rows.peerShowMatch == "unknown")
            {
                toldUnknown = mainTick;
                unknownAlarm = alarm;
                CHECK (rows.peerDiffers.empty());
                CHECK (rows.peerShowDiffers.empty());
                silent = false;
                saidAt = -1000000;
            }

            //  SPEAKING AGAIN, and then its connection closes: nothing known, at once.
            if (toldUnknown >= 0 && spokeAgain < 0 && rows.peerShowMatch == "no")
            {
                spokeAgain = mainTick;
                stream.closed (followerOrigin);
                stream.afterTick (mainTick, 1.0);
                readLeader (mainDue (mainTick));
                closedAt = mainTick;
            }

            ++mainTick;
            continue;
        }

        const auto now = backupDue (localTick);
        wire.deliverUpTo (now, receiver);
        receiver.drain (now, 1.0);
        showCheck.drain();
        const auto seatsBefore = following.seats();
        following.beforeTick (localTick, now, 0.0004);
        backup.tickOnce (localTick, following.seats() == seatsBefore);
        printsNow();

        const auto comparable = following.delayFixed() && ! following.seatHeld();
        inStep.afterTick (localTick, following.offset(), comparable,
                          [&backup, localTick] { return backup.runner.summaryNow (localTick, 0); }, labels);
        showCheck.afterTick (localTick, following.offset(), comparable, { backupPrint.get(), true }, "the main", now);

        if (auto question = showCheck.question (now); ! question.empty())
            leaderCheck.received (followerOrigin, packetOf (question));

        //  THE BED KILLED HERE ALONE, once the leader has been told in step a while.
        if (toldInStep >= 0 && planted < 0 && mainTick > toldInStep + 30)
        {
            const auto bed = backup.runOf (show.bed);
            REQUIRE (! bed.empty());
            REQUIRE (backup.engine.submit (std::string (origin::engine), "run.kill", { s (bed) }));
            planted = mainTick;
        }

        if (! silent)
        {
            auto verdict = pair::verdictOf (inStep, showCheck, true, "following");

            if (verdict != said || localTick - saidAt >= pair::wire::verdictEveryTicks)
            {
                stream.received (followerOrigin, packetOf (pair::wire::verdictBytes (verdict)), now);
                said = std::move (verdict);
                saidAt = localTick;
                ++verdictsSent;
            }
        }

        ++localTick;
    }

    MESSAGE ("verdicts sent " << verdictsSent << "; the leader told in step at its tick " << toldInStep
             << ", apart " << toldApart << " (planted " << planted << "), in step again " << toldBack
             << ", the show differs " << toldShow << " (edited " << edited << "), not known " << toldUnknown
             << " (silent from " << silentFrom << "), closed " << closedAt
             << "; the follower's show sentence: \"" << followerShowSaid << "\"");

    //  IN STEP AND THE SAME SHOW, TOLD.
    REQUIRE (toldInStep >= 0);

    //  NOT IN STEP: the follower's own words in the leader's row, and the leader's alarm saying what mends it, where.
    REQUIRE (toldApart >= 0);
    CHECK (apartRows == "cue Bed is running on the main, not here");
    CHECK (apartAlarm == "The backup is not in step: it says cue Bed is running on the main, not here. Realign on the"
                         " backup to take this machine's position again.");

    //  REALIGNED: in step again, and the alarm quiet.
    REQUIRE (toldBack >= 0);
    CHECK (rainLevel == "-12");

    //  THE SHOW DIFFERS ON THE FOLLOWER ALONE: the cue named, and taking this machine's show there.
    REQUIRE (toldShow >= 0);
    CHECK (showRows == followerShowSaid);
    CHECK (showRows.rfind ("the show differs: ", 0) == 0);
    CHECK (showRows.find ("Rain changed") != std::string::npos);
    CHECK (showAlarm == "The backup says " + showRows + ". Take the main's show on the backup to make the two the same.");

    //  SILENT PAST THE TIMEOUT: not known, never the last thing it said - and no alarm from it.
    REQUIRE (toldUnknown >= 0);
    CHECK (toldUnknown - silentFrom >= 1000 / 20 - 1);
    CHECK (toldUnknown - silentFrom <= 1000 / 20 + pair::wire::verdictEveryTicks + 2);
    CHECK (unknownAlarm.empty());

    //  GONE: not known at once.
    REQUIRE (closedAt >= 0);
    CHECK (rows.peerInStep == "unknown");
    CHECK (rows.peerShowMatch == "unknown");
    CHECK (rows.peerShowDiffers.empty());
    CHECK (alarm.empty());
}

//==============================================================================
TEST_CASE ("in step: a summary's wire, and the one sentence for what differs")
{
    pair::Summary leader;
    leader.tick = 1234;
    leader.counter = 56;
    leader.standby = { { "7K2QM9X4", "B3N8R5TW" } };
    leader.runs = { { "R8M2K4Q1", "C1D2E3F4", "playing", 400, -1, 0 },
                    { "R8M2K4Q2", "G5H6J7K8", "playing", 90, 1, 0 },
                    { "R8M2K4Q3", "M9N8P7Q6", "waiting", -25, -1, 0 } };

    //  THE WIRE: what went is what comes.
    const auto bytes = pair::summaryBytes (leader);
    const auto decoded = osc::decode (bytes.data(), bytes.size());
    REQUIRE (decoded.ok);
    CHECK (pair::wire::boundFor (decoded.packet) == pair::wire::Bound::follower);

    const auto read = pair::readSummary (decoded.packet);
    REQUIRE (read.has_value());
    CHECK (read->tick == 1234);
    CHECK (read->counter == 56u);
    REQUIRE (read->runs.size() == 3u);
    CHECK (read->runs[1].range == 1);
    CHECK (read->runs[2].playhead == -25);
    CHECK (read->runs[0].loop == 0);
    CHECK_FALSE (pair::readSummary (osc::Packet::message (pair::wire::summary, { osc::Value::int64 (1) })).has_value());

    pair::Labels labels;
    labels.cue = [] (const std::string& id) { return id == "C1D2E3F4" ? std::string ("12 Thunder") : std::string {}; };
    labels.list = [] (const std::string& id) { return id == "7K2QM9X4" ? std::string ("Main") : std::string {}; };

    //  THE SAME: nothing to say - two ticks apart is in step.
    auto here = leader;
    here.runs[0].playhead = 402;
    CHECK (pair::differenceOf (leader, here, labels) == "");

    here.runs[0].playhead = 403;
    CHECK (pair::differenceOf (leader, here, labels) == "cue 12 Thunder's playhead is 60 ms apart");

    here = leader;
    here.standby[0].cue = "N6VRA3WB";
    CHECK (pair::differenceOf (leader, here, labels) == "standby differs on list Main");

    here = leader;
    here.runs.erase (here.runs.begin());
    CHECK (pair::differenceOf (leader, here, labels) == "cue 12 Thunder is running on the main, not here");

    here = leader;
    here.runs[0].state = "stopping";
    CHECK (pair::differenceOf (leader, here, labels) == "cue 12 Thunder is playing on the main and stopping here");

    here = leader;
    here.runs[1].range = 0;
    CHECK (pair::differenceOf (leader, here, labels) == "cue G5H6J7K8 plays range 2 on the main and range 1 here");

    /*  ROUND THE LOOP: a slice a follower counts again from the pass it is in
        is the same point of it - the same sound. */
    auto looping = leader;
    looping.runs[1].loop = 25;
    here = looping;
    here.runs[1].playhead = 90 - 3 * 25 + 1;
    CHECK (pair::differenceOf (looping, here, labels) == "");
    here.runs[1].playhead = 90 - 3 * 25 + 10;
    CHECK (pair::differenceOf (looping, here, labels) == "cue G5H6J7K8's playhead is 200 ms apart");

    here = leader;
    here.runs.push_back ({ "R8M2K4Q9", "C1D2E3F4", "playing", 3, -1, 0 });
    labels.leader = "the backup";
    CHECK (pair::differenceOf (leader, here, labels) == "cue 12 Thunder is running here, not on the backup");
}

TEST_CASE ("in step: a summary at its slot, a difference said the second time, a match at once, a record applied otherwise at once")
{
    pair::Labels labels;
    pair::InStep inStep;

    pair::Summary same;
    same.runs = { { "R8M2K4Q1", "C1D2E3F4", "playing", 100, -1, 0 } };

    const pair::Summary missing;

    std::int64_t localTick = 1000;
    const std::int64_t offset = 2;
    auto own = same;

    const auto leaderAt = [] (pair::Summary summary, std::int64_t tick)
    {
        summary.tick = tick;
        return summary;
    };

    const auto runTo = [&] (std::int64_t until)
    {
        for (; localTick <= until; ++localTick)
            inStep.afterTick (localTick, offset, true, [&own] { return own; }, labels);
    };

    CHECK_FALSE (inStep.inStep());

    //  Held to its slot: the leader's tick 1000 is compared at local 1002, not before.
    inStep.heard (leaderAt (same, 1000));
    runTo (1001);
    CHECK (inStep.compared() == 0);
    runTo (1002);
    CHECK (inStep.compared() == 1);
    CHECK (inStep.inStep());

    //  A difference once is a launch a tick apart; twice, it is said.
    own = missing;
    inStep.heard (leaderAt (same, 1005));
    runTo (1007);
    CHECK (inStep.inStep());
    CHECK (inStep.differs() == "");

    inStep.heard (leaderAt (same, 1010));
    runTo (1012);
    CHECK_FALSE (inStep.inStep());
    CHECK (inStep.differs() == "cue C1D2E3F4 is running on the main, not here");

    //  A match says in step at once, and clears the sentence.
    own = same;
    inStep.heard (leaderAt (same, 1015));
    runTo (1017);
    CHECK (inStep.inStep());
    CHECK (inStep.differs() == "");

    //  A record applied otherwise: said at once, cleared by the next match.
    inStep.recordDiffered ("1 record applied otherwise than on the main; the first, go at the main's tick 1016:"
                           " refused there (too-soon), applied here");
    CHECK_FALSE (inStep.inStep());
    CHECK (inStep.differs().rfind ("1 record applied otherwise", 0) == 0);
    inStep.heard (leaderAt (same, 1020));
    runTo (1022);
    CHECK (inStep.inStep());

    //  A summary whose slot has passed is dropped, unread; so is one in a seat's settling.
    inStep.heard (leaderAt (same, 1000));
    runTo (1023);
    CHECK (inStep.waiting() == 0u);

    const auto before = inStep.compared();
    inStep.seated (1040);
    own = missing;
    inStep.heard (leaderAt (same, 1030));
    inStep.heard (leaderAt (same, 1035));
    runTo (1038);
    CHECK (inStep.compared() == before);
    CHECK (inStep.inStep());
}

//==============================================================================
TEST_CASE ("seat: a position of two hundred runs goes in parts of whole lines, and comes back whole, once, whichever path brings it")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    pair::Position at;
    at.counter = 9001;
    at.tick = 77777;
    at.names.salt = 0xfedcba9876543210ull;

    for (int n = 0; n < 200; ++n)
    {
        pair::SeatedRun run;
        run.id = "R" + std::to_string (1000000 + n);
        run.cue = "C" + std::to_string (2000000 + n);
        run.kind = n % 3 == 0 ? "group" : "media";
        run.state = "playing";
        run.launchTick = 70000 + n;
        run.launched = true;
        run.position = 12.345678901234 + n;
        run.ownLevel = -6.5;
        run.round = { "A0000001", "A0000002", "A0000003" };
        run.moved["send/B0000001"] = -3.25;
        at.runs.push_back (std::move (run));
        at.names.counts[{ "root:C" + std::to_string (2000000 + n), "C" + std::to_string (2000000 + n) }] = 3;
    }

    const auto text = pair::toText (at);
    REQUIRE (text.size() > 2 * pair::wire::positionPartBytes);

    const auto parts = pair::wire::positionMessages (at.counter, at.tick, text);
    CHECK (parts.size() >= 3u);

    pair::Receiver receiver;
    std::vector<std::string> handed;
    receiver.setOnPosition ([&handed] (std::uint64_t counter, std::int64_t tick, std::string whole)
                            {
                                CHECK (counter == 9001u);
                                CHECK (tick == 77777);
                                handed.push_back (std::move (whole));
                            });

    //  ONE BUNDLE, AS A TICK SENDS IT; then the same again down a second path.
    std::vector<osc::Packet> elements;

    for (const auto& bytes : parts)
    {
        const auto decoded = osc::decode (bytes.data(), bytes.size());
        REQUIRE (decoded.ok);
        CHECK (pair::wire::boundFor (decoded.packet) == pair::wire::Bound::follower);
        elements.push_back (decoded.packet);
    }

    const auto bundle = osc::Packet::bundle (osc::TimeTag {}, elements);
    receiver.deliver ("10.0.0.1:5010", bundle, t0);
    receiver.deliver ("10.0.0.2:5010", bundle, t0 + 1ms);
    receiver.drain (t0 + 2ms, 1.0);

    REQUIRE (handed.size() == 1u);
    CHECK (handed.front() == text);

    const auto read = pair::readPosition (handed.front());
    REQUIRE (read.has_value());
    CHECK (read->runs.size() == 200u);
    CHECK (read->names == at.names);
    CHECK (read->runs[199].position == doctest::Approx (12.345678901234 + 199).epsilon (1e-15));

    //  A PART OUT OF ITS PLACE STARTS NOTHING: a position missing its middle is never handed on.
    pair::Receiver broken;
    auto brokenHanded = 0;
    broken.setOnPosition ([&brokenHanded] (std::uint64_t, std::int64_t, std::string) { ++brokenHanded; });

    for (std::size_t n = 0; n < elements.size(); ++n)
        if (n != 1)
            broken.deliver ("10.0.0.1:5010", elements[n], t0);

    broken.drain (t0 + 1ms, 1.0);
    CHECK (brokenHanded == 0);
}

//==============================================================================
TEST_CASE ("seat: the leader's position asked for - by a follow from now, by a realign - sent once, after the records it is true at")
{
    pair::Stream stream { "S1" };
    stream.setLeading (true);

    std::int64_t made = 0;
    stream.setPositionMaker ([&made] (std::int64_t tick, std::uint64_t counter)
                             {
                                 ++made;
                                 return "position i:" + std::to_string (pair::Position::format) + " h:" + std::to_string (counter) + " h:" + std::to_string (tick) + "\nend\n";
                             });

    std::vector<osc::Packet> frames;
    stream.setSend ([&frames] (const std::string&, const std::vector<std::uint8_t>& bytes)
                    {
                        const auto decoded = osc::decode (bytes.data(), bytes.size());
                        REQUIRE (decoded.ok);
                        frames.push_back (decoded.packet);
                        return true;
                    });

    const auto addresses = [] (const osc::Packet& frame)
    {
        std::vector<std::string> out;

        for (const auto& element : frame.elements)
            out.push_back (element.address);

        return out;
    };

    //  Three records kept before anybody follows.
    for (int n = 0; n < 3; ++n)
    {
        LogRecord record;
        record.kind = LogRecord::Kind::applied;
        record.origin = "cli";
        record.command = "go";
        stream.keep (record, nullptr);
    }

    //  A FOLLOW FROM NOW: welcomed after the last counter, and told where this machine is.
    pair::wire::Hello hello;
    hello.machine = "backup";
    hello.role = "backup";
    hello.lastCounter = pair::wire::fromNow;
    hello.stream = "S1";
    hello.state = "following";
    hello.described = true;
    const auto helloBytes = pair::wire::helloBytes (hello);
    const auto helloPacket = osc::decode (helloBytes.data(), helloBytes.size());
    REQUIRE (helloPacket.ok);
    stream.received ("ws:a", helloPacket.packet, t0);
    stream.afterTick (100, 1.0);

    REQUIRE (frames.size() == 1u);
    CHECK (addresses (frames[0]) == std::vector<std::string> { pair::wire::welcome, pair::wire::position, pair::wire::beat });
    CHECK (frames[0].elements[1].args[0].getInt64() == 3);
    CHECK (made == 1);

    //  Once: the next tick sends only the beat.
    stream.afterTick (101, 1.0);
    CHECK (addresses (frames[1]) == std::vector<std::string> { pair::wire::beat });

    //  A REALIGN, after a record: the record first, then the position true after it.
    LogRecord record;
    record.kind = LogRecord::Kind::applied;
    record.origin = "cli";
    record.command = "go";
    stream.keep (record, nullptr);
    stream.received ("ws:a", osc::Packet::message (pair::wire::seat, {}), t0 + 50ms);
    stream.afterTick (102, 1.0);
    CHECK (addresses (frames[2]) == std::vector<std::string> { pair::wire::record, pair::wire::position, pair::wire::beat });
    CHECK (frames[2].elements[1].args[0].getInt64() == 4);
    CHECK (stream.positionsSent() == 2);

    //  A RESUME THE RING ANSWERS IS WHERE IT WAS: no position.
    hello.lastCounter = 4;
    const auto resumeBytes = pair::wire::helloBytes (hello);
    const auto resume = osc::decode (resumeBytes.data(), resumeBytes.size());
    stream.received ("ws:b", resume.packet, t0 + 60ms);
    stream.afterTick (103, 1.0);
    CHECK (stream.positionsSent() == 2);

    //  A connection that does not follow asking is nobody's to seat.
    stream.received ("ws:c", osc::Packet::message (pair::wire::seat, {}), t0 + 70ms);
    stream.afterTick (104, 1.0);
    CHECK (stream.positionsSent() == 2);
}

//==============================================================================
TEST_CASE ("seat: what a position and a summary cost - fifty sounds running")
{
    /*  WHAT RD.8 ADDS TO A TICK. On the leader: a summary every fifth tick,
        and a position when a follower starts following or asks again. On the
        follower: the summary compared every fifth tick, and a seat when its
        position's slot comes - the text read, moved onto this machine's clock,
        and every run built. Fifty sounds playing, with a scene: the busy case.
        Loose checks, for a runner busy with other suites; the figures are the
        measurement. */
    std::string text, list;
    std::vector<std::string> sounds;

    {
        doc::ShowDocument show;
        list = show.createList ("Sound").id;

        for (int n = 0; n < 50; ++n)
        {
            const auto id = show.createCue (list, n, "media", "Sound " + std::to_string (n + 1)).id;
            REQUIRE (show.setAttribute ("/godot/cue/" + id + "/file", "sound" + std::to_string (n + 1) + ".wav").ok);
            sounds.push_back (id);
        }

        REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
        text = doc::CanonicalXml::write (show);
    }

    Machine leader { text };
    std::int64_t tick = 10;

    for (const auto& sound : sounds)
        REQUIRE (leader.engine.submit (std::string (origin::cli), "cue.fire", { s (sound) }));

    for (; tick < 40; ++tick)
        leader.tickOnce (tick);

    REQUIRE (leader.runner.summaryNow (tick, 0).runs.size() == 50u);

    std::vector<double> summaryMade, summaryCompared, positionMade, rebased, seatCold, seatWarm;
    std::size_t positionBytes = 0;

    pair::Labels labels;
    labels.cue = [&leader] (const std::string& id) { return leader.runner.labelOf (id); };

    for (int round = 0; round < 30; ++round)
    {
        const auto a = std::chrono::steady_clock::now();
        const auto bytes = pair::summaryBytes (leader.runner.summaryNow (tick, 7));
        const auto b = std::chrono::steady_clock::now();
        const auto decoded = osc::decode (bytes.data(), bytes.size());
        const auto theirs = pair::readSummary (decoded.packet);
        const auto difference = pair::differenceOf (*theirs, leader.runner.summaryNow (tick, 7), labels);
        const auto c = std::chrono::steady_clock::now();
        CHECK (difference == "");

        const auto position = pair::toText (leader.runner.positionNow (tick, 7));
        const auto d = std::chrono::steady_clock::now();
        const auto moved = pair::rebasedText (position, 1000);
        const auto e = std::chrono::steady_clock::now();
        REQUIRE (moved.has_value());
        positionBytes = position.size();

        summaryMade.push_back (std::chrono::duration<double, std::micro> (b - a).count());
        summaryCompared.push_back (std::chrono::duration<double, std::micro> (c - b).count());
        positionMade.push_back (std::chrono::duration<double, std::micro> (d - c).count());
        rebased.push_back (std::chrono::duration<double, std::micro> (e - d).count());
    }

    //  THE SEAT ITSELF: on a machine with nothing, every run built; then again, every run kept.
    for (int round = 0; round < 5; ++round)
    {
        Machine follower { text };
        auto at = leader.runner.positionNow (tick, 7);
        at.rebase (5000 - tick);
        const auto seatText = pair::toText (at);

        for (int again = 0; again < 2; ++again)
        {
            const auto local = 5000 + again;
            REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (seatText) }));
            follower.audio.samples = local * 960;
            const auto a = std::chrono::steady_clock::now();
            follower.engine.processTick (local);
            const auto b = std::chrono::steady_clock::now();
            follower.audio.completeArms (follower.engine);
            (again == 0 ? seatCold : seatWarm).push_back (std::chrono::duration<double, std::micro> (b - a).count());
        }

        CHECK (liveLines (follower.runs).size() == 50u);
    }

    for (auto* figures : { &summaryMade, &summaryCompared, &positionMade, &rebased, &seatCold, &seatWarm })
        std::sort (figures->begin(), figures->end());

    const auto median = [] (const std::vector<double>& figures) { return figures[figures.size() / 2]; };

    MESSAGE ("fifty sounds running: a summary made " << median (summaryMade) << " us (" << pair::summaryBytes (leader.runner.summaryNow (tick, 7)).size()
             << " bytes), read and compared " << median (summaryCompared) << " us; a position made "
             << median (positionMade) << " us (" << positionBytes << " bytes), read and moved onto another clock "
             << median (rebased) << " us; a seat applied, every run built " << median (seatCold)
             << " us, every run kept " << median (seatWarm) << " us");

    CHECK (median (summaryMade) < 5000.0);
    CHECK (median (summaryCompared) < 5000.0);
    CHECK (median (positionMade) < 50000.0);
    CHECK (median (seatCold) < 200000.0);
}

//==============================================================================
TEST_CASE ("seat: a follower seated while the leader's timecode runs starts its own code at the frame the leader's will be at, on the seat's launch sample")
{
    /*  THROUGH `seatPlan`, as a sound is seated (namespace draft §59, TC.7): the
        leader's run under the leader's name, its code started where the leader's
        will have got to when this one starts - a seat's lateness, the launch
        latency and a cold arm's lead on - and from then on the two read alike. */
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    doc::ShowDocument made;
    const auto list = made.createList ("Sound").id;
    REQUIRE (made.createBus ("direct", 2).ok);
    const auto line = made.createBus ("direct", 1);
    REQUIRE (line.ok);
    REQUIRE (made.setAttribute ("/godot/sync/ltcOut", line.id).ok);

    const auto code = made.createCue (list, 0, "timecode", {}, {},
                                      doc::ShowDocument::Attributes { { "format", "ltc" }, { "from", "01:00:00:00" } });
    REQUIRE (code.ok);
    const auto after = made.createCue (list, 1, "memo", "After").id;
    REQUIRE (! after.empty());
    REQUIRE (made.setAttribute ("/godot/list/goDebounce", "0").ok);

    const auto text = doc::CanonicalXml::write (made);
    Machine leader { text }, follower { text };

    follower.runIds.drawSeed();
    follower.runner.runNames().setSalt (follower.runner.runNames().salt() ^ 0x5a5a5a5au);

    std::int64_t tick = 50;
    leader.go (tick, list, code.id);
    tick += 2;

    for (; tick < 200; ++tick)
        leader.tickOnce (tick);

    REQUIRE (leader.audio.codes.size() == 1u);
    const auto theirs = leader.audio.codes.front();
    const auto runId = leader.runOf (code.id);
    REQUIRE (! runId.empty());

    const std::int64_t local = 3000;
    const auto leaderTick = tick - 1;
    auto at = leader.runner.positionNow (leaderTick, 7);
    at.rebase (local - leaderTick);

    REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (at)) }));
    follower.tickOnce (local, false);

    //  The leader's run, under its name, and nothing said: a code is the seat's to make.
    CHECK (follower.runner.seatNotes().empty());
    CHECK (follower.runOf (code.id) == runId);

    //  Placed by the next tick, on the sample a sound seated now would launch
    //  on - the leader's tick and the follower's a seat apart from here.
    leader.tickOnce (leaderTick + 1);
    follower.tickOnce (local + 1);
    REQUIRE (follower.audio.codes.size() == 1u);

    const auto ours = follower.audio.codes.front();
    const auto launchIn = static_cast<std::int64_t> (follower.runner.latencyTicks() + cue::Runner::seatLeadTicks);
    CHECK (ours.zero == (local + launchIn) * 960);

    //  Where the leader's code is at that moment - its tick `leaderTick + launchIn` - by hand.
    const auto leaderSince = (leaderTick + launchIn) * 960 - theirs.zero;
    CHECK (ours.frame == theirs.frame + leaderSince / 1920);

    //  And from then on, tick for tick, the same runs at the same playheads.
    std::string firstDifference;

    for (std::int64_t n = 2; n <= 80; ++n)
    {
        leader.tickOnce (leaderTick + n);
        follower.tickOnce (local + n);

        if (n <= follower.runner.seatSettleTicks() || ! firstDifference.empty())
            continue;

        if (const auto difference = differenceAt (leader, leaderTick + n, follower, local + n); ! difference.empty())
            firstDifference = "after " + std::to_string (n) + " ticks: " + difference;
    }

    CHECK (firstDifference == "");

    const auto* run = follower.runs.find (runId);
    REQUIRE (run != nullptr);
    CHECK (run->state == cue::runState::playing);
    CHECK (run->timecode == leader.runs.find (runId)->timecode);
}

//==============================================================================
TEST_CASE ("seat: a machine behind in its ticks, or whose disk is slow, is seated where the leader's sound and code are, and a realign leaves it there (namespace draft §197)")
{
    /*  THE COUNT AND THE TICK APART (blackbox.pair-seat on hosted Windows, red
        for weeks): a machine that works through late ticks has its sound going
        on meanwhile, so a sample worked out from the tick's number has gone by,
        and a playhead read off the count is not the tick's. Two machines with
        their grids laid on each other; what each plays at one moment is read
        from where it launched and from what second of the file. */
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    std::int64_t leaderBehind = 0, followerBehind = 0;
    auto slowDisk = 0;

    SUBCASE ("both on time")                                       {}
    SUBCASE ("the follower under a tick behind")                   { followerBehind = 700; }
    SUBCASE ("the follower forty ticks behind")                    { followerBehind = 40 * 960 + 200; }
    SUBCASE ("the leader forty ticks behind")                      { leaderBehind = 40 * 960 + 200; }
    SUBCASE ("both behind, the follower the more")                 { leaderBehind = 9 * 960; followerBehind = 95 * 960; }
    SUBCASE ("the follower's disk takes most of a second, always") { slowDisk = 45; }
    SUBCASE ("the follower behind, and its disk slow")             { followerBehind = 40 * 960; slowDisk = 45; }

    doc::ShowDocument made;
    const auto list = made.createList ("Sound").id;
    REQUIRE (made.createBus ("direct", 2).ok);
    const auto line = made.createBus ("direct", 1);
    REQUIRE (line.ok);
    REQUIRE (made.setAttribute ("/godot/sync/ltcOut", line.id).ok);

    const auto rain = made.createCue (list, 0, "media", "Rain").id;
    REQUIRE (made.setAttribute ("/godot/cue/" + rain + "/file", "rain.wav").ok);
    const auto code = made.createCue (list, 1, "timecode", {}, {},
                                      doc::ShowDocument::Attributes { { "format", "ltc" }, { "from", "01:00:00:00" } });
    REQUIRE (code.ok);
    REQUIRE (! made.createCue (list, 2, "memo", "After").id.empty());
    REQUIRE (made.setAttribute ("/godot/list/goDebounce", "0").ok);

    const auto text = doc::CanonicalXml::write (made);
    Machine leader { text }, follower { text };
    follower.runIds.drawSeed();
    follower.runner.runNames().setSalt (follower.runner.runNames().salt() ^ 0x5a5a5a5au);

    //  AS SERVE SAYS IT: where each machine's grid sits is known.
    cue::Runner::LaunchPlacing placing;
    placing.gridKnown = true;
    leader.runner.setLaunchPlacing (placing);
    follower.runner.setLaunchPlacing (placing);

    if (slowDisk > 0)
    {
        follower.audio.slowFiles = { "rain.wav" };
        follower.audio.slowTicks = slowDisk;
        follower.audio.everyReadSlow = true;
    }

    std::int64_t tick = 50;
    leader.go (tick, list, rain);
    tick += 2;
    leader.go (tick, list, code.id);
    tick += 2;

    for (; tick < 300; ++tick)
        leader.tickOnce (tick);

    const auto rainRun = leader.runOf (rain);
    const auto* theirs = leader.runs.find (rainRun);
    REQUIRE (theirs != nullptr);
    REQUIRE (theirs->launchedAtSample > 0);
    REQUIRE (leader.audio.codes.size() == 1u);
    const auto theirCode = leader.audio.codes.front();

    const std::int64_t offset = 3000;

    //  The leader's position at its tick, seated on the follower's same tick.
    const auto seat = [&] (std::int64_t at)
    {
        leader.tickOnce (at, true, leaderBehind);
        auto position = leader.runner.positionNow (at, 7);
        position.rebase (offset);
        REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (position)) }));
        follower.tickOnce (at + offset, false, followerBehind);
    };

    const auto run = [&] (std::int64_t from, std::int64_t to)
    {
        for (auto at = from; at < to; ++at)
        {
            leader.tickOnce (at, true, leaderBehind);
            follower.tickOnce (at + offset, true, followerBehind);
        }
    };

    //  HOW FAR THE FOLLOWER'S SOUND IS AHEAD OF THE LEADER'S, in samples of the file, at any one moment.
    const auto soundApart = [&]
    {
        const auto* ours = follower.runs.find (rainRun);
        REQUIRE (ours != nullptr);
        REQUIRE (ours->launchedAtSample > 0);
        return (ours->positionOrigin - theirs->positionOrigin) * 48000.0
             - static_cast<double> (ours->launchedAtSample - offset * 960 - theirs->launchedAtSample);
    };

    const auto codeApart = [&]
    {
        REQUIRE (! follower.audio.codes.empty());
        const auto ours = follower.audio.codes.back();
        return (ours.frame - theirCode.frame) * 1920 - (ours.zero - offset * 960 - theirCode.zero);
    };

    seat (tick);
    run (tick + 1, tick + 400);
    tick += 400;

    CHECK (follower.runOf (rain) == rainRun);
    CHECK (std::abs (soundApart()) <= 128.0);

    //  A code starts on a whole frame, so a seat is within one of the leader's - 25 a second here.
    CHECK (std::abs (codeApart()) < 1920);

    //  AND SAID SO: the two summaries of one tick agree, however late each was handled.
    CHECK (differenceAt (leader, tick - 1, follower, tick - 1 + offset) == "");

    //  A REALIGN: what is where it should be is kept, and nothing jumps.
    const auto launchedAt = follower.runs.find (rainRun)->launchedAtSample;
    const auto codesPlaced = follower.audio.codes.size();
    seat (tick);
    run (tick + 1, tick + 200);

    CHECK (follower.runs.find (rainRun)->launchedAtSample == launchedAt);
    CHECK (follower.audio.codes.size() == codesPlaced);
    CHECK (std::abs (soundApart()) <= 128.0);
    CHECK (follower.runner.lateLaunches() <= 1);
}

//==============================================================================
/*  AN INCOMING CODE'S MAP IN THE POSITION (namespace draft §60, TG.5; AIP): a
    top-level line of its own, `code`, beside the trims - a new word, never an
    atom on an old line - read back exactly in any locale, its anchor's sample
    moved with the ticks by `rebase`, a position of the format before TG.5
    refused in a sentence; and a seat hands the leader's maps over in place of
    the follower's own. */
TEST_CASE ("seat: each incoming code's map rides the position as a code line - read back exactly, its sample moved with the ticks, another format refused in a sentence, and a seat hands it over")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    const Show show;
    Machine leader { show.text }, follower { show.text };

    const auto heard = [] (const std::string& source, const char* what, const char* rate, std::int64_t frame,
                           std::int64_t sample, double speed)
    {
        return std::vector<osc::Value> { s (source), s (what), s (rate), osc::Value::int64 (frame),
                                         osc::Value::int64 (sample), osc::Value::float64 (speed) };
    };

    //  THE LEADER HEARD TWO CODES: LTC at 29.97 drop-frame a little fast, MTC standing.
    REQUIRE (leader.engine.submit ("ltc:IN000001", "code.heard",
                                   heard ("ltc:IN000001", "jumped", "29.97df", 107'892, 4'800'123, 1.00005)));
    REQUIRE (leader.engine.submit ("mtc:P0000001", "code.heard",
                                   heard ("mtc:P0000001", "stopped", "25", 90'000, 2'400'000, 0.0)));
    leader.tickOnce (100);
    REQUIRE (leader.runner.codeMaps().size() == 2u);

    const auto at = leader.runner.positionNow (100, 3);
    CHECK (at.codes == leader.runner.codeMaps());

    const auto text = pair::toText (at);
    INFO (text);

    //  One line a map, its unit in `code.heard`'s words, a point and never a comma.
    CHECK (text.find ("\ncode s:\"ltc:IN000001\" s:\"running\" s:\"29.97df\" h:107892 h:4800123 d:1.00005 i:48000\n")
             != std::string::npos);
    CHECK (text.find ("\ncode s:\"mtc:P0000001\" s:\"stopped\" s:\"25\" h:90000 h:2400000 d:") != std::string::npos);
    CHECK (text.find ("d:1,00005") == std::string::npos);

    //  READ BACK EXACTLY: the same maps, the speed to the bit.
    std::string why;
    const auto read = pair::readPosition (text, &why);
    INFO (why);
    REQUIRE (read.has_value());
    CHECK (read->codes == at.codes);
    CHECK (pair::toText (*read) == text);

    //  MOVED WITH THE TICKS: a thousand ticks are 960 000 samples at 48 kHz; nothing else of a map moves.
    {
        auto moved = *read;
        moved.rebase (1000);
        const auto& ltc = moved.codes.at ("ltc:IN000001");
        CHECK (ltc.sample == 4'800'123 + 960'000);
        CHECK (ltc.frame == 107'892);
        CHECK (std::bit_cast<std::uint64_t> (ltc.speed) == std::bit_cast<std::uint64_t> (1.00005));
        CHECK (moved.codes.at ("mtc:P0000001").sample == 2'400'000 + 960'000);
        CHECK (pair::ClockMap {}.sampleOnThisClock (2'400'000, -3, 44100) == 2'400'000 - 3 * 882);
    }

    /*  ANOTHER BUILD'S FORMAT, REFUSED WHOLE AND SAID: the format before TG.5
        read no `code` line, and this build reads no position without one's
        format. A word no position says, and a code line that does not read,
        refused too. */
    {
        auto older = text;
        const auto formatAtom = "position i:" + std::to_string (pair::Position::format) + " ";
        REQUIRE (older.rfind (formatAtom, 0) == 0);
        older.replace (0, formatAtom.size(), "position i:1 ");

        std::string refused;
        CHECK_FALSE (pair::readPosition (older, &refused).has_value());
        CHECK (refused == "a position of format 1; this build reads " + std::to_string (pair::Position::format));

        const auto head = "position i:" + std::to_string (pair::Position::format) + " h:1 h:1\n";
        CHECK_FALSE (pair::readPosition (head + "unheard s:\"A\"\nend\n", &refused).has_value());
        CHECK (refused.find ("which no position says") != std::string::npos);

        CHECK_FALSE (pair::readPosition (head + "code s:\"ltc:IN000001\" s:\"paused\" s:\"25\" h:1 h:1 d:1 i:48000\nend\n").has_value());
        CHECK_FALSE (pair::readPosition (head + "code s:\"ltc:IN000001\" s:\"running\" s:\"25\" h:2160000 h:1 d:1 i:48000\nend\n").has_value());
        CHECK (pair::readPosition (head + "code s:\"ltc:IN000001\" s:\"running\" s:\"25\" h:1 h:1 d:1 i:48000\nend\n").has_value());
    }

    /*  A SEAT HANDS THE MAPS OVER: the follower had a map of its own for the
        LTC - its own watcher's, before it followed - and is left with the
        leader's, on its own clock. */
    REQUIRE (follower.engine.submit ("ltc:IN000001", "code.heard",
                                     heard ("ltc:IN000001", "jumped", "25", 5, 77, 1.0)));
    follower.tickOnce (2999);
    REQUIRE (follower.runner.codeMapOf ("ltc:IN000001") != nullptr);

    const std::int64_t local = 3000;
    auto rebased = at;
    rebased.rebase (local - 100);

    REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (rebased)) }));
    follower.tickOnce (local, false);

    CHECK (follower.runner.codeMaps() == rebased.codes);
    REQUIRE (follower.runner.codeMapOf ("ltc:IN000001") != nullptr);
    CHECK (follower.runner.codeMapOf ("ltc:IN000001")->sample == 4'800'123 + (local - 100) * 960);
    CHECK (follower.runner.codeReadout ("mtc:P0000001", local * 960).state == "stopped");
}

//==============================================================================
/*  A TIME GROUP'S CODE IN A POSITION (namespace draft §60, TG.7): its job's
    `crossed` line - the frame the code has crossed and the members it has
    loaded for times still ahead; for a scene the code placed, the sample it
    starts on, that sample's rate and whether it has begun - read back as it
    was written, its sample moved with the ticks, refused when it does not
    read; and a follower seated while the leader's member is loaded and waiting
    fires that member once, on the sample the code gives it on the follower's
    clock, under the leader's name. */
TEST_CASE ("seat: a time group's crossed line rides the position - read back, its scene's sample moved with the ticks - and a follower seated while a member waits fires it once")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    //  BY HAND: a time group's job and a placed scene's, and a plain one with neither.
    {
        pair::Position at;
        at.tick = 40;

        cue::GroupJob time;
        time.run = "R8M2K4Q1";
        time.phase = cue::groupPhase::members;
        time.codeCrossed = 90'249;
        time.codeAhead = { "C0000001", "C0000002" };
        at.groups.push_back (time);

        cue::GroupJob scene;
        scene.run = "R8M2K4Q2";
        scene.phase = cue::groupPhase::members;
        scene.codeSample = 576'000;
        scene.codeRate = 48000;
        scene.codeCommitted = true;
        at.groups.push_back (scene);

        cue::GroupJob plain;
        plain.run = "R8M2K4Q3";
        at.groups.push_back (plain);

        const auto text = pair::toText (at);
        INFO (text);
        CHECK (text.find ("\ncrossed h:90249 h:0 i:0 ") != std::string::npos);
        CHECK (text.find (" s:\"C0000001\" s:\"C0000002\"\n") != std::string::npos);
        CHECK (text.find ("\ncrossed h:-1 h:576000 i:48000 ") != std::string::npos);

        //  One line for each job that has any of it, and none for the plain one.
        auto lines = 0;

        for (auto from = text.find ("\ncrossed "); from != std::string::npos; from = text.find ("\ncrossed ", from + 1))
            ++lines;

        CHECK (lines == 2);

        std::string why;
        const auto read = pair::readPosition (text, &why);
        INFO (why);
        REQUIRE (read.has_value());
        REQUIRE (read->groups.size() == 3u);
        CHECK (read->groups[0].codeCrossed == 90'249);
        CHECK (read->groups[0].codeAhead == time.codeAhead);
        CHECK (read->groups[0].codeSample == 0);
        CHECK (read->groups[1].codeCrossed == -1);
        CHECK (read->groups[1].codeSample == 576'000);
        CHECK (read->groups[1].codeRate == 48000);
        CHECK (read->groups[1].codeCommitted);
        CHECK (read->groups[2].codeCrossed == -1);
        CHECK (read->groups[2].codeSample == 0);
        CHECK (read->groups[2].codeAhead.empty());
        CHECK_FALSE (read->groups[2].codeCommitted);
        CHECK (pair::toText (*read) == text);

        //  MOVED WITH THE TICKS: the scene's sample, never the code's frame.
        auto moved = *read;
        moved.rebase (1000);
        CHECK (moved.groups[1].codeSample == 576'000 + 960'000);
        CHECK (moved.groups[0].codeCrossed == 90'249);
        CHECK (moved.groups[0].codeSample == 0);

        //  A crossed line with no job before it, or that does not read, refused.
        const auto head = "position i:" + std::to_string (pair::Position::format) + " h:1 h:1\n";
        CHECK_FALSE (pair::readPosition (head + "crossed h:1 h:0 i:0 F\nend\n").has_value());
        CHECK_FALSE (pair::readPosition (head + "job s:\"R1\" s:\"members\" h:0 h:0 s:\"\" s:\"\"\ncrossed h:1 h:0\nend\n")
                       .has_value());
        CHECK_FALSE (pair::readPosition (head + "job s:\"R1\" s:\"members\" h:0 h:0 s:\"\" s:\"\"\ncrossed h:1 h:-5 i:0 F\nend\n")
                       .has_value());
        CHECK (pair::readPosition (head + "job s:\"R1\" s:\"members\" h:0 h:0 s:\"\" s:\"\"\ncrossed h:1 h:0 i:0 F\nend\n")
                 .has_value());
    }

    //  END TO END: the leader's group armed, its member loaded for a time still ahead.
    std::string text, listId, group, rain, source;

    {
        doc::ShowDocument show;
        listId = show.createList ("Sound").id;
        const auto input = show.createInput (1);
        REQUIRE (input.ok);
        REQUIRE (show.setAttribute ("/godot/sync/ltcIn", input.id).ok);
        source = "ltc:" + input.id;
        REQUIRE (show.createCue (listId, 0, "memo", "Before").ok);
        group = show.createCue (listId, 1, "group", "On the code", {}, { { "mode", "time" } }).id;
        REQUIRE (! group.empty());
        rain = show.createCue (group, 0, "media", "Rain", {}, { { "at", "01:00:10:00" } }).id;
        REQUIRE (! rain.empty());
        REQUIRE (show.setAttribute ("/godot/cue/" + rain + "/file", "rain.wav").ok);
        REQUIRE (show.createCue (listId, 2, "memo", "After").ok);
        REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
        text = doc::CanonicalXml::write (show);
    }

    Machine leader { text }, follower { text };
    leader.go (10, listId, group);

    for (std::int64_t tick = 12; tick < 520; ++tick)
    {
        if (tick == 100)
            REQUIRE (leader.engine.submit (source, "code.heard",
                                           { s (source), s ("jumped"), s ("25"), osc::Value::int64 (90'000),
                                             osc::Value::int64 (100 * 960), osc::Value::float64 (1.0) }));

        leader.tickOnce (tick);
    }

    const auto loaded = leader.runOf (rain);
    REQUIRE (! loaded.empty());
    REQUIRE (leader.runs.find (loaded)->launchRequestedAtTick == 0);

    const auto at = leader.runner.positionNow (519, 7);
    const auto text519 = pair::toText (at);
    INFO (text519);
    CHECK (text519.find ("\ncrossed h:") != std::string::npos);
    CHECK (text519.find (" s:\"" + rain + "\"\n") != std::string::npos);

    //  SEATED 2481 ticks later on the follower's clock.
    const std::int64_t local = 3000;
    auto rebased = at;
    rebased.rebase (local - 519);
    REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (rebased)) }));
    follower.tickOnce (local, false);
    REQUIRE (follower.runOf (rain) == loaded);

    //  THE LEADER AND THE FOLLOWER EACH FIRE IT ONCE, the follower its offset later.
    const auto start = 100 * 960 + 250 * 1920;

    for (std::int64_t tick = 520; tick < 700; ++tick)
        leader.tickOnce (tick);

    for (std::int64_t tick = local + 1; tick < local + 200; ++tick)
        follower.tickOnce (tick);

    CHECK (leader.runs.find (loaded)->launchedAtSample == start);
    REQUIRE (follower.runs.find (loaded) != nullptr);
    CHECK (follower.runs.find (loaded)->launchedAtSample == start + (local - 519) * 960);

    std::size_t onTheFollower = 0;

    for (const auto& run : follower.runs.all())
        if (run.cue == rain)
            ++onTheFollower;

    CHECK (onTheFollower == 1u);
}

//==============================================================================
/*  A CHASER A LOCATE SEATED, CARRIED BY A SEAT (namespace draft §60, TG.8; RD.8):
    the leader's code locates into the middle of a member that chases, which is
    seated there, under the group; a follower seated from the leader's position
    a while later holds that run under the leader's name, under the leader's
    group, armed at the second the leader's will have reached when it starts -
    as any sound a seat carries. */
TEST_CASE ("seat: a chaser a locate seated is carried by pair.seat - under the leader's name, at the leader's playhead")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    std::string text, listId, group, wind, source;

    {
        doc::ShowDocument show;
        listId = show.createList ("Sound").id;
        const auto input = show.createInput (1);
        REQUIRE (input.ok);
        REQUIRE (show.setAttribute ("/godot/sync/ltcIn", input.id).ok);
        source = "ltc:" + input.id;
        REQUIRE (show.createCue (listId, 0, "memo", "Before").ok);
        group = show.createCue (listId, 1, "group", "On the code", {}, { { "mode", "time" } }).id;
        REQUIRE (! group.empty());
        wind = show.createCue (group, 0, "media", "Wind", {}, { { "at", "01:00:20:00" } }).id;
        REQUIRE (! wind.empty());
        REQUIRE (show.setAttribute ("/godot/cue/" + wind + "/file", "wind.wav").ok);
        REQUIRE (show.setAttribute ("/godot/cue/" + wind + "/chase", "jump").ok);
        REQUIRE (show.createCue (listId, 2, "memo", "After").ok);
        REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
        text = doc::CanonicalXml::write (show);
    }

    const std::map<std::string, double> lengths { { "wind.wav", 60.0 } };

    Machine leader { text }, follower { text };
    leader.runner.setMediaDurations (&lengths);
    follower.runner.setMediaDurations (&lengths);
    leader.go (10, listId, group);

    const auto heard = [&source] (std::int64_t frame, std::int64_t sample)
    {
        return std::vector<osc::Value> { s (source), s ("jumped"), s ("25"), osc::Value::int64 (frame),
                                         osc::Value::int64 (sample), osc::Value::float64 (1.0) };
    };

    //  The code from 01:00:00:00 at tick 100; at 300 it locates to 01:00:30:00, ten seconds into the wind.
    for (std::int64_t tick = 12; tick < 400; ++tick)
    {
        if (tick == 100)
            REQUIRE (leader.engine.submit (source, "code.heard", heard (90'000, 100 * 960)));

        if (tick == 300)
            REQUIRE (leader.engine.submit (source, "code.heard", heard (90'750, 300 * 960)));

        leader.tickOnce (tick);
    }

    const auto seated = leader.runOf (wind);
    REQUIRE (! seated.empty());
    const auto* leaderRun = leader.runs.find (seated);
    REQUIRE (leaderRun->launchedAtSample == 300 * 960 + 10 * 960);
    REQUIRE (leaderRun->startOffset == doctest::Approx (10.2));
    REQUIRE (leaderRun->position > 10.2);

    const auto at = leader.runner.positionNow (399, 9);
    const auto leaderPosition = leaderRun->position;
    const auto leaderParent = leaderRun->parent;

    //  SEATED 2601 ticks later on the follower's clock.
    const std::int64_t local = 3000;
    auto rebased = at;
    rebased.rebase (local - 399);
    REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (rebased)) }));
    follower.tickOnce (local, false);

    REQUIRE (follower.runOf (wind) == seated);
    const auto* carried = follower.runs.find (seated);
    REQUIRE (carried != nullptr);
    CHECK (carried->parent == leaderParent);

    //  At the leader's playhead, as far on as the leader's will be when this one starts: the launch latency and the seat's lead.
    const auto lead = static_cast<double> (follower.runner.latencyTicks() + cue::Runner::seatLeadTicks) / 50.0;
    CHECK (carried->startOffset == doctest::Approx (leaderPosition + lead).epsilon (1e-9));

    std::size_t onTheFollower = 0;

    for (const auto& run : follower.runs.all())
        if (run.cue == wind)
            ++onTheFollower;

    CHECK (onTheFollower == 1u);
}

TEST_CASE ("seat: a text cue's fields ride the position as field lines - read back exactly, a line break and all, untouched by a rebase, and a seat hands them over (§61, AKM)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    const Show show;
    Machine leader { show.text }, follower { show.text };

    cue::TextFields leaderFields, followerFields;
    leader.runner.setTextFields (&leaderFields);
    follower.runner.setTextFields (&followerFields);

    REQUIRE (leaderFields.set ("home", "3") == cue::TextFields::Set::written);
    REQUIRE (leaderFields.set ("line", "Act One\nThe forest, \"night\"") == cue::TextFields::Set::written);

    const auto at = leader.runner.positionNow (100, 3);
    CHECK (at.fields == leaderFields.all());

    const auto text = pair::toText (at);
    INFO (text);
    CHECK (text.find ("\nfield s:\"home\" s:\"3\"\n") != std::string::npos);

    //  READ BACK EXACTLY, the line break and the quotes in a value too.
    std::string why;
    const auto read = pair::readPosition (text, &why);
    INFO (why);
    REQUIRE (read.has_value());
    CHECK (read->fields == at.fields);
    CHECK (pair::toText (*read) == text);

    //  No tick in a field: a rebase leaves them.
    auto moved = *read;
    moved.rebase (1000);
    CHECK (moved.fields == at.fields);

    //  A field line whose name does not read is no position.
    const auto head = "position i:" + std::to_string (pair::Position::format) + " h:1 h:1\n";
    CHECK_FALSE (pair::readPosition (head + "field s:\"two words\" s:\"x\"\nend\n").has_value());
    CHECK (pair::readPosition (head + "field s:\"score\" s:\"x\"\nend\n").has_value());

    /*  A SEAT HANDS THEM OVER: the follower's own - set before it followed -
        give way to the leader's, a field the leader has not got forgotten. */
    REQUIRE (followerFields.set ("away", "9") == cue::TextFields::Set::written);
    follower.tickOnce (2999);

    auto rebased = at;
    rebased.rebase (3000 - 100);

    REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (rebased)) }));
    follower.tickOnce (3000, false);

    CHECK (followerFields.all() == leaderFields.all());
    CHECK (followerFields.valueOf ("away").empty());
}

TEST_CASE ("seat: where a pool is rides the position as a pool line after its run - read back exactly, an older word refused by name (§168, BQW)")
{
    /*  A POOL'S PLACE IS RUNTIME ONLY (namespace draft §168, BQW), so a
        follower seated while the leader's pools have been played is told where
        each is: the member the next press plays, the clip the last press
        started, and a shuffled pool's queue. */
    pair::Position at;
    at.counter = 7;
    at.tick = 120;

    pair::SeatedRun pool;
    pool.id = "POOLRUN1";
    pool.cue = "POOLCUE1";
    pool.kind = "group";
    pool.parent = "BANKRUN1";
    pool.state = cue::runState::armed;
    pool.sampler = true;
    pool.strip = "STRP0001";
    pool.pool = true;
    pool.poolNext = 2;
    pool.poolLastStarted = "HITRUN01";
    pool.poolLastStartedCue = "HITCUE01";
    pool.poolRound = { "HITCUE02", "HITCUE03", "HITCUE01" };
    at.runs.push_back (pool);

    pair::SeatedRun clip;
    clip.id = "CLIPRUN1";
    clip.cue = "CLIPCUE1";
    clip.kind = "media";
    clip.parent = "BANKRUN1";
    clip.state = cue::runState::armed;
    at.runs.push_back (clip);

    const auto text = pair::toText (at);
    CHECK (text.find ("\npool ") != std::string::npos);

    std::string why;
    const auto read = pair::readPosition (text, &why);
    INFO (why);
    REQUIRE (read.has_value());

    const auto* back = read->runNamed ("POOLRUN1");
    REQUIRE (back != nullptr);
    CHECK (back->pool);
    CHECK (back->poolNext == 2u);
    CHECK (back->poolLastStarted == "HITRUN01");
    CHECK (back->poolLastStartedCue == "HITCUE01");
    CHECK (back->poolRound == std::vector<std::string> { "HITCUE02", "HITCUE03", "HITCUE01" });

    //  A run that is no pool's carries no pool line.
    const auto* other = read->runNamed ("CLIPRUN1");
    REQUIRE (other != nullptr);
    CHECK_FALSE (other->pool);
    CHECK (pair::toText (*read) == text);

    //  A pool line with no run before it is no position.
    const auto head = "position i:" + std::to_string (pair::Position::format) + " h:1 h:1\n";
    CHECK_FALSE (pair::readPosition (head + "pool h:1 s:\"\" s:\"\"\nend\n").has_value());
}

TEST_CASE ("in step: a leader's word that keeps coming late is no longer an answer (audit 2026-12-26, B29)")
{
    pair::Labels labels;
    labels.leader = "MAIN";
    pair::InStep inStep;
    pair::Summary same;
    same.runs = { { "R8M2K4Q1", "C1D2E3F4", "playing", 100, -1, 0 } };

    auto say = [&] (std::int64_t leaderTick, std::int64_t localTick)
    {
        auto summary = same;
        summary.tick = leaderTick;
        inStep.heard (summary);
        inStep.afterTick (localTick, 2, true, [&same] { return same; }, labels);
    };

    say (1000, 1002);
    REQUIRE (inStep.inStep());

    //  Late by a few: a hiccup. By a second of them: not known, and why.
    for (int n = 1; n <= 9; ++n)
        say (1000 + 5 * n, 1002 + 5 * n + 4);

    CHECK (inStep.inStep());
    say (1050, 1056);
    CHECK_FALSE (inStep.inStep());
    CHECK (inStep.differs().find ("MAIN") != std::string::npos);

    //  And in time again, compared again.
    say (1060, 1062);
    CHECK (inStep.inStep());
    CHECK (inStep.differs().empty());
}

TEST_CASE ("seat: what is ridden under the lock and what fades moved of an aux ride the position, and a seat hands them over (audit 2026-12-26, B31)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    const Show show;
    Machine leader { show.text }, follower { show.text };
    cue::LiveEdits leaderLive, followerLive;
    leader.runner.setLiveEdits (&leaderLive);
    follower.runner.setLiveEdits (&followerLive);
    follower.runner.setLiveEditsForSeat (&followerLive);

    leaderLive.setRow (show.bed, "eqB3Gain", "-12");
    leaderLive.createSend ("SEND0001", show.bed, "BUS00001", "-6");
    leaderLive.setSendValue ("SEND0001", show.bed, "BUS00001", "pan", "-0.5");
    leaderLive.setFxValue ("FX000001", 3, 0.25);
    followerLive.setRow (show.bed, "eqB1Gain", "6");

    auto at = leader.runner.positionNow (100, 3);
    at.auxMoved["AUX00001"]["level"] = -7.5;

    std::string why;
    const auto text = pair::toText (at);
    const auto read = pair::readPosition (text, &why);
    INFO (why << text);
    REQUIRE (read.has_value());
    CHECK (pair::toText (*read) == text);
    CHECK (read->live.allRows() == leaderLive.allRows());
    CHECK (read->auxMoved == at.auxMoved);
    CHECK (text.find ("d:-7.5") != std::string::npos);

    follower.tickOnce (2999);
    auto rebased = at;
    rebased.rebase (2900);
    REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (rebased)) }));
    follower.tickOnce (3000, false);

    CHECK (followerLive.allRows() == leaderLive.allRows());
    CHECK (followerLive.allFx() == leaderLive.allFx());
    REQUIRE (followerLive.sendOf ("SEND0001") != nullptr);
    CHECK (followerLive.sendOf ("SEND0001")->created);
    CHECK (followerLive.sendOf ("SEND0001")->placement == leaderLive.sendOf ("SEND0001")->placement);
    CHECK (follower.runner.positionNow (3001, 4).auxMoved == at.auxMoved);
}

TEST_CASE ("seat: a picture comes up on the follower where a fade has left it on the leader, a fade under way goes on, and one that stands is left up (BYB; audit 2026-12-26, B120)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    using video::Property;

    doc::ShowDocument show;
    const auto list = show.createList ("Pictures").id;
    const auto canvas = show.createCanvas ("Wall").id;
    REQUIRE (! canvas.empty());
    const auto backdrop = show.createCue (list, 0, "video", "Backdrop").id;
    const auto dim = show.createCue (list, 1, "fade", "Dim").id;
    const auto away = show.createCue (list, 2, "fade", "Away").id;

    const auto set = [&show] (const std::string& cue, const char* row, const std::string& value)
    {
        const auto done = show.setAttribute ("/godot/cue/" + cue + "/" + row, value);
        INFO (row << " " << value << " " << done.reason);
        REQUIRE (done.ok);
    };

    set (backdrop, "source", "fill");
    set (backdrop, "canvas", canvas);
    set (backdrop, "paint", "#204060");
    set (backdrop, "fadeIn", "0");
    set (dim, "target", backdrop);
    set (dim, "duration", "4");
    set (dim, "curve", "linear");
    set (dim, "video", "opacity:20 offsetX:30");
    set (away, "target", backdrop);
    set (away, "duration", "2");
    set (away, "curve", "linear");
    set (away, "stopWhenDone", "true");
    REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
    const auto text = doc::CanonicalXml::write (show);

    Machine leader { text }, follower { text };
    testing::FakeVideoSink leaderSink, followerSink;
    leader.runner.setVideo (&leaderSink);
    follower.runner.setVideo (&followerSink);

    constexpr std::int64_t apart = 5000;
    std::int64_t tick = 10;

    const auto step = [&] (int ticks)
    {
        for (int n = 0; n < ticks; ++n)
        {
            leader.tickOnce (++tick);
            follower.tickOnce (tick + apart);
        }
    };

    const auto seat = [&]
    {
        auto at = leader.runner.positionNow (tick, 100);
        std::string why;
        const auto written = pair::toText (at);
        const auto read = pair::readPosition (written, &why);
        INFO (why << written);
        REQUIRE (read.has_value());
        CHECK (pair::toText (*read) == written);

        auto theirs = *read;
        theirs.rebase (apart);
        REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (theirs)) }));
        ++tick;
        leader.tickOnce (tick);
        follower.tickOnce (tick + apart, false);
    };

    //  Where a value is on a machine now, as its own position says it.
    const auto valueOn = [&] (Machine& machine, std::int64_t at, Property property) -> double
    {
        const auto position = machine.runner.positionNow (at, 1);
        REQUIRE (position.pictures.size() == 1u);
        const auto* value = position.pictures.front().valueOf (static_cast<int> (property));
        REQUIRE (value != nullptr);
        return value->now;
    };

    leader.go (tick, list, backdrop);
    tick += 2;
    leader.tickOnce (tick);
    follower.tickOnce (tick + apart);
    REQUIRE (! leader.runOf (backdrop).empty());

    SUBCASE ("a fade over already: up at what it left, and never at the cue's own")
    {
        leader.go (tick + 1, list, dim);
        tick += 2;
        step (4 * 50 + 10);
        CHECK (leader.runOf (dim).empty());
        CHECK (valueOn (leader, tick, Property::opacity) == doctest::Approx (0.2));

        seat();
        step (3);

        const auto run = follower.runOf (backdrop);
        REQUIRE (run == leader.runOf (backdrop));
        REQUIRE_FALSE (followerSink.points[run].empty());
        CHECK (followerSink.points[run].front().value == doctest::Approx (0.2));
        CHECK (followerSink.geometry[run][Property::offsetX].front().value == doctest::Approx (30.0));
        CHECK (follower.runner.seatNotes().empty());

        //  Realign, with nothing different: the picture is not taken down.
        const auto removedBefore = followerSink.removed.size();
        const auto shownBefore = followerSink.shown.size();
        seat();
        step (3);
        CHECK (followerSink.removed.size() == removedBefore);
        CHECK (followerSink.shown.size() == shownBefore);

        //  Moved on one alone - the follower's own hand on it is nobody's - and it comes up again where the leader's is.
        leader.go (tick + 1, list, away);
        tick += 2;
        step (50);
        seat();
        step (3);
        CHECK (followerSink.shown.size() == shownBefore + 1);
        CHECK (valueOn (follower, tick + apart, Property::opacity)
                 == doctest::Approx (valueOn (leader, tick, Property::opacity)).epsilon (0.02));

        //  And the leader's fade takes it away here too.
        step (2 * 50 + 10);
        CHECK (leader.runOf (backdrop).empty());
        CHECK (follower.runOf (backdrop).empty());
    }

    SUBCASE ("a fade half way: on from where it is, and there together")
    {
        leader.go (tick + 1, list, dim);
        tick += 2;
        step (2 * 50);
        seat();
        step (3);

        for (const auto property : { Property::opacity, Property::offsetX })
        {
            CAPTURE (static_cast<int> (property));
            const auto there = valueOn (leader, tick, property);
            CHECK (valueOn (follower, tick + apart, property) == doctest::Approx (there).epsilon (0.02));
            CHECK (there > (property == Property::opacity ? 0.3 : 5.0));
            CHECK (there < (property == Property::opacity ? 0.9 : 25.0));
        }

        CHECK_FALSE (follower.runOf (dim).empty());
        CHECK (follower.runner.seatNotes().empty());

        step (2 * 50 + 10);
        CHECK (valueOn (follower, tick + apart, Property::opacity) == doctest::Approx (0.2));
        CHECK (valueOn (follower, tick + apart, Property::offsetX) == doctest::Approx (30.0));
        CHECK (follower.runOf (dim).empty());
    }

    SUBCASE ("Esc's own fade-out: black there and here")
    {
        REQUIRE (leader.engine.submit (std::string (origin::cli), "run.stopAll"));
        step (20);
        REQUIRE_FALSE (leader.runOf (backdrop).empty());
        const auto dimmed = valueOn (leader, tick, Property::opacity);
        CHECK (dimmed < 0.95);

        seat();
        step (3);
        const auto run = follower.runOf (backdrop);
        REQUIRE (! run.empty());
        CHECK (followerSink.points[run].front().value <= dimmed + 0.02);
        CHECK (followerSink.points[run].back().value == doctest::Approx (0.0));

        step (60);
        CHECK (leader.runOf (backdrop).empty());
        CHECK (follower.runOf (backdrop).empty());
    }
}

TEST_CASE ("seat: the beat grid rides the position, its anchor moved with the ticks, and each run's place on it (audit 2026-12-26, B121)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    pair::Position at;
    at.tick = 500;
    at.grid.anchored = true;
    at.grid.anchorTick = 400;
    at.grid.anchorSample = 384000;
    at.grid.sampleRate = 48000;
    at.grid.anchorRun = "RUN00001";
    at.grid.clock.bpmFrom = 96.5;
    at.grid.clock.bpmTo = 104.25;
    at.grid.clock.rampLength = 2.5;
    at.grid.clock.beatsPerBar = 3;
    at.onGrid["RUN00001"] = { "bar", -1.0, true, true };
    at.onGrid["RUN00002"] = { "2bars", 12.0, false, false };

    std::string why;
    const auto text = pair::toText (at);
    auto read = pair::readPosition (text, &why);
    INFO (why << text);
    REQUIRE (read.has_value());
    CHECK (pair::toText (*read) == text);
    CHECK (read->grid.clock.bpmTo == doctest::Approx (104.25));
    CHECK (read->grid.clock.beatsPerBar == 3);
    CHECK (read->onGrid.at ("RUN00002").quantise == "2bars");

    read->rebase (50);
    CHECK (read->grid.anchorTick == 450);
    CHECK (read->grid.anchorSample == 384000 + 50 * 960);
}

TEST_CASE ("seat: a film that plays on both and is out is taken to where the leader's is, its own sound with it, and so are curves (audit 2026-12-27, pair-2)")
{
    /*  THE LEADER'S SOUND CLOCK STOOD for half a second - an interface dropped -
        so the backup's film was that far ahead, picture and sound together. The
        seat put the sound right and left the picture: a film out of step with
        its own sound for the rest of it. */
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    using video::Property;

    doc::ShowDocument show;
    const auto list = show.createList ("Film").id;
    const auto canvas = show.createCanvas ("Wall").id;
    const auto movie = show.createCue (list, 0, "video", "Film").id;
    const auto sound = show.createCue (list, 1, "media", "Film sound").id;
    const auto lights = show.createCue (list, 2, "osc", "Sea").id;
    REQUIRE (! show.createCue (list, 3, "memo", "After").id.empty());

    const auto set = [&show] (const std::string& cue, const char* row, const std::string& value)
    {
        const auto done = show.setAttribute ("/godot/cue/" + cue + "/" + row, value);
        INFO (row << " " << value << " " << done.reason);
        REQUIRE (done.ok);
    };

    set (movie, "source", "movie");
    set (movie, "canvas", canvas);
    set (movie, "file", "film.mov");
    set (sound, "file", "film (sound).wav");

    auto looping = false;

    SUBCASE ("the whole file")                  {}
    SUBCASE ("inside a Range that goes round")
    {
        looping = true;
        const auto range = show.createRange (movie, 1.0, 4.0);
        REQUIRE (range.ok);
        REQUIRE (show.setAttribute ("/godot/range/" + range.id + "/loops", "0").ok);
    }

    set (sound, "lockedTo", movie);

    REQUIRE (show.createMount ("/lx", "", "QX7DESK0").ok);
    REQUIRE (show.setAttribute ("/godot/mount/QX7DESK0/port", "9").ok);
    set (lights, "address", "/lx/sea");
    set (lights, "value", "f:0");
    set (lights, "loop", "true");
    set (lights, "duration", "3");
    const auto curve = show.createCurve (lights, 0);
    REQUIRE (curve.ok);
    REQUIRE (show.setAttribute ("/godot/curve/" + curve.id + "/points", "0 0 3 1").ok);
    REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
    const auto text = doc::CanonicalXml::write (show);

    Machine leader { text }, follower { text };
    testing::FakeVideoSink leaderSink, followerSink;
    leader.runner.setVideo (&leaderSink);
    follower.runner.setVideo (&followerSink);
    const std::map<std::string, double> lengths { { "film.mov", 60.0 }, { "film (sound).wav", 60.0 } };
    leader.runner.setMediaDurations (&lengths);
    follower.runner.setMediaDurations (&lengths);

    tree::MountDeclaration desk;
    desk.id = "QX7DESK0";
    desk.prefix = "/lx";
    desk.host = "127.0.0.1";
    desk.port = 9;
    tree::MountTable leaderMounts, followerMounts;
    REQUIRE (leaderMounts.declare (desk).ok);
    REQUIRE (followerMounts.declare (desk).ok);
    leader.runner.setMounts (&leaderMounts, nullptr);
    follower.runner.setMounts (&followerMounts, nullptr);

    std::int64_t apart = 5000;
    std::int64_t tick = 10;

    const auto step = [&] (int ticks)
    {
        for (int n = 0; n < ticks; ++n)
        {
            leader.tickOnce (++tick);
            follower.tickOnce (tick + apart);
        }
    };

    const auto seat = [&]
    {
        auto at = leader.runner.positionNow (tick, 100);
        at.rebase (apart);
        REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (at)) }));
        ++tick;
        leader.tickOnce (tick);
        follower.tickOnce (tick + apart, false);
    };

    for (const auto& cue : { movie, lights })
    {
        leader.go (tick + 1, list, cue);
        tick += 2;
    }

    step (1);
    seat();
    step (100);

    const auto run = leader.runOf (movie);
    REQUIRE (! run.empty());
    REQUIRE (follower.runOf (movie) == run);
    REQUIRE (follower.runOf (sound) == leader.runOf (sound));
    REQUIRE (follower.runOf (lights) == leader.runOf (lights));
    REQUIRE (differenceAt (leader, tick, follower, tick + apart) == "");
    const auto shownBefore = followerSink.shown.size();

    //  THE FOLLOWER GOES ON for twenty-four ticks while the leader's count stands, and the offset moves by as many.
    for (int n = 1; n <= 24; ++n)
        follower.tickOnce (tick + apart + n);

    apart += 24;
    step (30);
    CHECK (differenceAt (leader, tick, follower, tick + apart) != "");

    seat();
    step (30);

    CHECK (follower.runOf (movie) == run);
    CHECK (differenceAt (leader, tick, follower, tick + apart) == "");
    CHECK (follower.runner.seatNotes().empty());
    CHECK (followerSink.shown.size() == shownBefore);       // moved, and never taken down

    const auto secondOf = [] (Machine& machine, const std::string& id)
    {
        const auto* found = machine.runs.find (id);
        REQUIRE (found != nullptr);
        return found->position;
    };

    //  The picture and its own sound at one second of the film, and the leader's.
    const auto round = [looping] (double by) { return looping ? std::min (std::abs (by), std::abs (3.0 - std::abs (by))) : std::abs (by); };
    CHECK (round (secondOf (follower, run) - secondOf (follower, follower.runOf (sound))) <= 0.045);
    CHECK (round (secondOf (follower, run) - secondOf (leader, run)) <= 0.045);
    CHECK (std::abs (secondOf (follower, follower.runOf (lights)) - secondOf (leader, leader.runOf (lights))) <= 0.045);

    //  A REALIGN with nothing out moves nothing.
    const auto points = followerSink.geometry[run][Property::time].size();
    const auto launched = follower.runs.find (follower.runOf (sound))->launchedAtSample;
    seat();
    CHECK (followerSink.geometry[run][Property::time].size() <= points + 1);
    CHECK (follower.runs.find (follower.runOf (sound))->launchedAtSample == launched);
}

/*  A FILM AND ITS OWN SOUND ON A BACKUP THAT JOINS WHILE THEY PLAY (proofread
    2026-12-28, A1 to A3): the leader's sound armed by the standby, as every GO by
    hand has it - its run is older than its film's, and was seated under nothing. */
TEST_CASE ("seat: a film's own sound is seated under its film, where the leader's is, with either held back, and over where it is over (proofread 2026-12-28, A1 to A3)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    for (const auto* how : { "as it is", "in a scene", "over there", "picture held back", "sound held back", "on a later pass", "bouncing" })
    {
        const auto word = std::string (how);
        CAPTURE (word);

        doc::ShowDocument show;
        const auto list = show.createList ("Film").id;
        const auto canvas = show.createCanvas ("Wall").id;
        const auto scene = word == "in a scene" ? show.createCue (list, 0, "group", "Act").id : std::string {};
        const auto movie = show.createCue (scene.empty() ? list : scene, 0, "video", "Film").id;
        const auto sound = show.createCue (list, 1, "media", "Film sound").id;
        REQUIRE (! show.createCue (scene.empty() ? list : scene, 2, "memo", "After").id.empty());

        const auto set = [&show] (const std::string& cue, const char* row, const std::string& value)
        {
            const auto done = show.setAttribute ("/godot/cue/" + cue + "/" + row, value);
            INFO (row << " " << value << " " << done.reason);
            REQUIRE (done.ok);
        };

        set (movie, "source", "movie");
        set (movie, "canvas", canvas);
        set (movie, "file", "film.mov");
        set (sound, "file", "film (sound).wav");

        if (word == "on a later pass" || word == "bouncing")
        {
            const auto range = show.createRange (movie, 1.0, 4.0);
            REQUIRE (range.ok);
            REQUIRE (show.setAttribute ("/godot/range/" + range.id + "/loops", "5").ok);

            if (word == "bouncing")
                REQUIRE (show.setAttribute ("/godot/range/" + range.id + "/pingPong", "true").ok);
        }

        set (sound, "lockedTo", movie);

        if (word == "picture held back" || word == "sound held back")
        {
            set (movie, "delay", word == "picture held back" ? "picture" : "sound");
            set (movie, "delayBy", "500");
        }

        REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
        const auto text = doc::CanonicalXml::write (show);

        Machine leader { text }, follower { text };
        testing::FakeVideoSink leaderSink, followerSink;
        leader.runner.setVideo (&leaderSink);
        follower.runner.setVideo (&followerSink);
        const std::map<std::string, double> lengths { { "film.mov", 60.0 }, { "film (sound).wav", 60.0 } };
        leader.runner.setMediaDurations (&lengths);
        follower.runner.setMediaDurations (&lengths);

        const std::int64_t apart = 5000;
        std::int64_t tick = 10;

        const auto step = [&] (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
            {
                leader.tickOnce (++tick);
                follower.tickOnce (tick + apart);
            }
        };

        const auto seat = [&]
        {
            auto at = leader.runner.positionNow (tick, 100);
            at.rebase (apart);
            REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (at)) }));
            ++tick;
            leader.tickOnce (tick);
            follower.tickOnce (tick + apart, false);
        };

        const auto both = [&] (const std::string& command, std::vector<osc::Value> args)
        {
            for (auto* machine : { &leader, &follower })
                REQUIRE (machine->engine.submit (std::string (origin::cli), command, args));
        };

        REQUIRE (leader.engine.submit (std::string (origin::cli), "node.set", { s (cue::standbyAddressOf (list)), s (movie) }));
        step (31);
        REQUIRE (leader.runs.liveRunOf (sound) != nullptr);          // ready, and nothing plays yet
        REQUIRE (leader.runOf (movie).empty());
        REQUIRE (leader.engine.submit (std::string (origin::cli), "go"));
        step (word == "on a later pass" ? 400 : word == "bouncing" ? 245 : 500);

        const auto film = leader.runOf (movie), heard = leader.runOf (sound);
        REQUIRE_FALSE (film.empty());
        REQUIRE_FALSE (heard.empty());
        REQUIRE (leader.runs.find (heard)->parent == film);

        if (word == "over there")
        {
            REQUIRE (leader.engine.submit (std::string (origin::engine), "run.ended", { s (heard) }));
            step (400);
            REQUIRE (leader.runOf (sound).empty());
            REQUIRE_FALSE (leader.runOf (movie).empty());
        }

        seat();
        step (80);

        const auto secondOf = [] (const Machine& machine, const std::string& id)
        {
            const auto* found = machine.runs.find (id);
            REQUIRE (found != nullptr);
            return found->position;
        };

        REQUIRE (follower.runOf (movie) == film);
        CHECK (std::abs (secondOf (follower, film) - secondOf (leader, film)) <= 0.045);
        CHECK (follower.runs.find (film)->rangeIteration == leader.runs.find (film)->rangeIteration);
        CHECK (follower.runner.seatNotes().empty());
        CHECK (differenceAt (leader, tick, follower, tick + apart) == "");

        if (word == "over there")
        {
            CHECK (follower.runOf (sound).empty());
            continue;
        }

        REQUIRE (follower.runOf (sound) == heard);
        CHECK (follower.runs.find (heard)->parent == film);
        CHECK (std::abs (secondOf (follower, heard) - secondOf (leader, heard)) <= 0.045);
        CHECK (follower.runs.find (heard)->rangeIteration == leader.runs.find (heard)->rangeIteration);

        //  A REALIGN finds both standing, whoever armed the sound, and moves nothing.
        const auto shown = followerSink.shown.size();
        const auto launched = follower.runs.find (heard)->launchedAtSample;
        seat();
        step (5);
        CHECK (followerSink.shown.size() == shown);
        CHECK (follower.runs.find (heard)->launchedAtSample == launched);

        //  And stopped there, the film takes its sound with it.
        both ("run.stop", { s (film) });
        step (100);
        CHECK (leader.runOf (sound).empty());
        CHECK (follower.runOf (movie).empty());
        CHECK (follower.runOf (sound).empty());
    }
}

TEST_CASE ("seat: an aux a fade is moving goes on moving on the follower (proofread 2026-12-28, A12)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    doc::ShowDocument show;
    const auto list = show.createList ("Main").id;
    const auto aux = show.createRackChannel ("stereo").id;
    REQUIRE_FALSE (aux.empty());
    REQUIRE (show.setAttribute ("/godot/slot/" + aux + "/access", "shared").ok);
    REQUIRE (show.setAttribute ("/godot/slot/" + aux + "/level", "-6").ok);
    const auto down = show.createCue (list, 0, "fade", "Reverb down").id;
    REQUIRE (! show.createCue (list, 1, "memo", "After").id.empty());

    for (const auto& [row, value] : { std::pair<const char*, std::string> { "aux", aux }, { "level", "-40" }, { "duration", "8" } })
        REQUIRE (show.setAttribute ("/godot/cue/" + down + "/" + row, value).ok);

    const auto text = doc::CanonicalXml::write (show);
    Machine leader { text }, follower { text };
    const std::int64_t apart = 5000;
    std::int64_t tick = 10;

    const auto step = [&] (int ticks)
    {
        for (int n = 0; n < ticks; ++n)
        {
            leader.tickOnce (++tick);
            follower.tickOnce (tick + apart);
        }
    };

    leader.go (tick + 1, list, down);
    tick += 2;
    step (100);

    auto at = leader.runner.positionNow (tick, 100);
    REQUIRE (at.fades.size() == 1u);
    CHECK (at.fades.front().aux == aux);
    const auto read = pair::readPosition (pair::toText (at));
    REQUIRE (read.has_value());
    REQUIRE (read->fades.size() == 1u);
    CHECK (read->fades.front().aux == aux);
    CHECK (read->fades.front().move == "level");

    at.rebase (apart);
    REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (at)) }));
    ++tick;
    leader.tickOnce (tick);
    follower.tickOnce (tick + apart, false);

    const auto levelOf = [&aux, &tick] (Machine& machine, std::int64_t more) { return machine.runner.positionNow (tick + more, 100).auxMoved[aux]["level"]; };

    step (100);
    CHECK (levelOf (leader, 0) < -10.0);
    CHECK (std::abs (levelOf (follower, apart) - levelOf (leader, 0)) < 0.5);
    step (400);
    CHECK (levelOf (leader, 0) == doctest::Approx (-40.0));
    CHECK (levelOf (follower, apart) == doctest::Approx (-40.0));
    CHECK (follower.runOf (down).empty());
}

//==============================================================================
namespace
{
    /*  TWO MACHINES ON ONE SHOW, the follower's ticks `apart` on from the
        leader's: they run the two ticks of one moment of the record clock
        together, and a seat goes in as serve has it - the leader's position of a
        tick, on the follower's tick of that moment, its hooks left out. */
    struct SeatPair
    {
        SeatPair (const std::string& text, std::map<std::string, double> lengthsToUse)
            : lengths (std::move (lengthsToUse)), leader (text), follower (text)
        {
            leader.runner.setVideo (&leaderSink);
            follower.runner.setVideo (&followerSink);
            leader.runner.setMediaDurations (&lengths);
            follower.runner.setMediaDurations (&lengths);
        }

        void step (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
            {
                leader.tickOnce (++tick);
                follower.tickOnce (tick + apart);
            }
        }

        void seat()
        {
            leader.tickOnce (++tick);
            auto at = leader.runner.positionNow (tick, 100);
            at.rebase (apart);
            REQUIRE (follower.engine.submit (std::string (origin::engine), "pair.seat", { s (pair::toText (at)) }));
            follower.tickOnce (tick + apart, false);
        }

        /*  THE FOLLOWER STARTED LATE (audit 2027-01-02, C20): the leader alone so
            far, and the other's own count beginning `age` ticks before the next
            tick - so what plays here began before this machine did. */
        void leaderAlone (int ticks)
        {
            for (int n = 0; n < ticks; ++n)
                leader.tickOnce (++tick);
        }

        void startFollower (std::int64_t age = 5)
        {
            apart = age - tick;

            for (std::int64_t at = 1; at < age; ++at)
                follower.tickOnce (at);
        }

        void tell (Machine& machine, const std::string& command, const std::vector<osc::Value>& args)
        {
            REQUIRE (machine.engine.submit (std::string (origin::cli), command, args));
        }

        //  What the check says, the follower's playheads read as serve reads them.
        std::string differs()
        {
            pair::Labels labels;
            labels.cue = [this] (const std::string& id) { return follower.runner.labelOf (id); };
            return pair::differenceOf (leader.runner.summaryNow (tick, 0), follower.runner.summaryNow (tick + apart, 0, true), labels);
        }

        static const cue::Run& runOn (const Machine& machine, const std::string& cueId)
        {
            const auto* found = machine.runs.find (machine.runOf (cueId));
            REQUIRE (found != nullptr);
            return *found;
        }

        double secondsApart (const std::string& cueId)
        {
            return std::abs (runOn (follower, cueId).position - runOn (leader, cueId).position);
        }

        std::map<std::string, double> lengths;
        testing::FakeVideoSink leaderSink, followerSink;
        Machine leader, follower;
        std::int64_t apart = 5000, tick = 10;
    };

    void setRow (doc::ShowDocument& show, const std::string& cueId, const char* row, const std::string& value)
    {
        const auto done = show.setAttribute ("/godot/cue/" + cueId + "/" + row, value);
        INFO (row << " " << value << " " << done.reason);
        REQUIRE (done.ok);
    }

    /*  TWO SOUND LINES OF ONE CRYSTAL, the follower's sample nought `earlierMs`
        before the leader's: a trusted map that puts its count that far on. */
    pair::ClockMap mapAhead (double earlierMs)
    {
        pair::SoundLine leaderLine;
        leaderLine.valid = true;
        leaderLine.rate = 48000;
        leaderLine.nanos = 1'000'000'000'000;
        leaderLine.nanosPerSample = 1.0e9 / 48000.0;
        leaderLine.errorNanos = 10.0;
        leaderLine.seconds = 100.0;

        auto followerLine = leaderLine;
        followerLine.nanos -= static_cast<std::int64_t> (earlierMs * 1.0e6);

        pair::OffsetLine hosts;
        hosts.valid = true;
        hosts.at = 1'000'000'000'000;
        hosts.samples = 5;
        hosts.errorNanos = 100.0;

        const auto map = pair::ClockMap::compose (leaderLine, followerLine, hosts, pair::ClockMap::MeasuredBy::follower);
        REQUIRE (map.trusted());
        return map;
    }
}

TEST_CASE ("seat: a seat moves what the check calls out and leaves the rest, on the leader's sample or off it - a sound, a loop, a film, a code (proofread 2026-12-28, 02-pair F3)")
{
    /*  THREE TICKS OUT was said by the check and read as standing by the seat, so
        a Realign cleared nothing: the seat read its playheads a tick short, and a
        sound on the leader's sample with its lag still on it. And with the lag of
        a slow network, a sound that was right was started again at every seat. */
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    doc::ShowDocument made;
    const auto list = made.createList ("Sound").id;
    REQUIRE (made.createBus ("direct", 2).ok);
    const auto line = made.createBus ("direct", 1);
    REQUIRE (line.ok);
    REQUIRE (made.setAttribute ("/godot/sync/ltcOut", line.id).ok);
    const auto canvas = made.createCanvas ("Wall").id;

    const auto bed = made.createCue (list, 0, "media", "Bed").id;
    setRow (made, bed, "file", "bed.wav");
    const auto loop = made.createCue (list, 1, "media", "Loop").id;
    setRow (made, loop, "file", "loop.wav");
    const auto range = made.createRange (loop, 2.0, 5.0);
    REQUIRE (range.ok);
    REQUIRE (made.setAttribute ("/godot/range/" + range.id + "/loops", "0").ok);
    const auto film = made.createCue (list, 2, "video", "Film").id;
    setRow (made, film, "source", "movie");
    setRow (made, film, "canvas", canvas);
    setRow (made, film, "file", "film.mov");
    const auto code = made.createCue (list, 3, "timecode", {}, {},
                                      doc::ShowDocument::Attributes { { "format", "ltc" }, { "from", "01:00:00:00" } }).id;
    REQUIRE_FALSE (code.empty());
    const auto back = made.createCue (list, 4, "media", "Back").id;
    setRow (made, back, "file", "back.wav");
    setRow (made, back, "rate", "-1");
    REQUIRE (! made.createCue (list, 5, "memo", "After").id.empty());
    const auto text = doc::CanonicalXml::write (made);

    for (const int lag : { 0, 2, 4 })
        for (const int out : { -4, -3, -2, 0, 2, 3, 4 })
        {
            CAPTURE (lag);
            CAPTURE (out);
            SeatPair two { text, { { "bed.wav", 600.0 }, { "loop.wav", 600.0 }, { "film.mov", 600.0 }, { "back.wav", 600.0 } } };

            /*  AS SERVE PLACES THEM: the leader on its grid with the follower's
                lag as its extra lead, the follower on the leader's sample. */
            const auto clocks = [&two, lag]
            {
                if (lag == 0)
                    return;

                cue::Runner::LaunchPlacing leads, follows;
                leads.onTicks = true;
                leads.extraLeadTicks = lag;
                follows.mapped = true;
                follows.extraLeadTicks = lag;
                follows.map = mapAhead (static_cast<double> (two.apart - lag) * 20.0);
                follows.offsetTicks = two.apart;
                follows.leaderSamplesPerTick = 960;
                follows.leaderLeadTicks = two.leader.runner.latencyTicks() + lag;
                two.leader.runner.setLaunchPlacing (leads);
                two.follower.runner.setLaunchPlacing (follows);
            };

            two.step (3);
            clocks();

            for (const auto& cueId : { bed, loop, film, code, back })
            {
                two.tell (two.leader, "cue.fire", { s (cueId) });
                two.tell (two.follower, "cue.fire", { s (cueId) });
            }

            two.step (100);

            //  How many ticks the follower is ahead by, as the check reads it.
            const auto ahead = [&two] (const std::string& cueId)
            {
                const auto id = two.leader.runOf (cueId);
                REQUIRE_FALSE (id.empty());
                const auto readOf = [&id] (const pair::Summary& summary)
                {
                    const auto found = std::find_if (summary.runs.begin(), summary.runs.end(),
                                                     [&id] (const pair::Summary::Run& run) { return run.id == id; });
                    REQUIRE (found != summary.runs.end());
                    return *found;
                };

                const auto theirs = readOf (two.leader.runner.summaryNow (two.tick, 0));
                const auto ours = readOf (two.follower.runner.summaryNow (two.tick + two.apart, 0, true));
                auto by = ours.playhead - theirs.playhead;

                if (theirs.loop > 0)
                {
                    by %= theirs.loop;
                    by += by > theirs.loop / 2 ? -theirs.loop : by < -theirs.loop / 2 ? theirs.loop : 0;
                }

                return by;
            };

            const auto launchOf = [&two] (const std::string& cueId) { return SeatPair::runOn (two.follower, cueId).launchedAtSample; };

            //  ONE COUNT GOES ON while the other stands, and the offset moves by as much.
            for (int n = 1; n <= out; ++n)
                two.follower.tickOnce (two.tick + two.apart + n);

            for (int n = 0; n < -out; ++n)
                two.leader.tickOnce (++two.tick);

            two.apart += out;
            clocks();
            two.step (10);

            for (const auto& cueId : { bed, loop, film, code })
            {
                CAPTURE (cueId);
                CHECK (ahead (cueId) == out);
            }

            CHECK (ahead (back) == -out);

            const auto bedAt = launchOf (bed), loopAt = launchOf (loop), backAt = launchOf (back);
            const auto codes = two.follower.audio.codes.size();
            two.seat();
            two.step (40);

            const auto said = std::abs (out) > pair::playheadToleranceTicks;
            CHECK (two.follower.runner.seatNotes().empty());

            for (const auto& cueId : { bed, loop, film })
            {
                CAPTURE (cueId);
                CHECK (ahead (cueId) == (said ? 0 : out));
            }

            CHECK ((launchOf (bed) != bedAt) == said);
            CHECK ((launchOf (loop) != loopAt) == said);
            CHECK ((two.follower.audio.codes.size() != codes) == said);

            //  A code starts on a whole frame, two ticks here.
            CHECK (std::abs (ahead (code) - (said ? 0 : out)) <= (said ? 2 : 0));

            //  A whole file played backwards can only be started from its end: left where it is.
            CHECK (launchOf (back) == backAt);
            CHECK (ahead (back) == -out);
        }
}

TEST_CASE ("seat: a machine started while a song with ranges plays is in the leader's pass, at its second, and goes on to the next range with it (audit 2027-01-02, C20)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    struct Shape { const char* name; double out; const char* loops; const char* speed; };

    for (const auto& shape : { Shape { "once", 20.0, "1", "1" }, Shape { "four passes", 5.0, "4", "1" }, Shape { "for ever", 20.0, "0", "1" },
                               Shape { "once, at a speed", 30.0, "1", "1.5" } })
        for (const std::int64_t age : { std::int64_t { 5 }, std::int64_t { 300 }, std::int64_t { 5000 } })
        {
            CAPTURE (std::string (shape.name));
            CAPTURE (age);

            doc::ShowDocument made;
            const auto list = made.createList ("Sound").id;
            const auto song = made.createCue (list, 0, "media", "Song").id;
            setRow (made, song, "file", "song.wav");
            setRow (made, song, "rate", shape.speed);
            const auto first = made.createRange (song, 0.0, shape.out);
            REQUIRE (first.ok);
            REQUIRE (made.setAttribute ("/godot/range/" + first.id + "/loops", shape.loops).ok);
            REQUIRE (made.createRange (song, shape.out, 60.0).ok);

            SeatPair two { doc::CanonicalXml::write (made), { { "song.wav", 600.0 } } };
            two.leaderAlone (5);
            two.tell (two.leader, "cue.fire", { s (song) });
            two.leaderAlone (600);                              // twelve seconds in
            two.startFollower (age);
            two.seat();
            two.step (40);

            CHECK (two.follower.runner.seatNotes().empty());
            CHECK (two.secondsApart (song) < 0.05);
            CHECK (SeatPair::runOn (two.follower, song).rangeIteration == SeatPair::runOn (two.leader, song).rangeIteration);
            CHECK (two.differs() == "");

            //  Past the end of the first range, and five seconds more: never more than a tick or two apart.
            auto furthest = 0.0;
            auto leaderAt = -1, followerAt = -1;

            for (int n = 0; n < 700; ++n)
            {
                two.step (1);
                furthest = std::max (furthest, two.secondsApart (song));

                if (leaderAt < 0 && SeatPair::runOn (two.leader, song).range == 1)
                    leaderAt = n;

                if (followerAt < 0 && SeatPair::runOn (two.follower, song).range == 1)
                    followerAt = n;
            }

            CHECK (furthest < 0.07);
            CHECK (std::abs (leaderAt - followerAt) <= 2);
            CHECK ((leaderAt >= 0) == (std::string (shape.loops) != "0"));
            CHECK (two.differs() == "");
        }
}

TEST_CASE ("seat: a machine started while clips play on the bar starts the next one on the leader's bar (audit 2027-01-02, C23)")
{
    for (const std::int64_t age : { std::int64_t { 5 }, std::int64_t { 5000 } })
        for (const bool tempoMoves : { false, true })
        {
            CAPTURE (age);
            CAPTURE (tempoMoves);

            doc::ShowDocument made;
            const auto list = made.createList ("Sound").id;
            const auto first = made.createCue (list, 0, "media", "First").id;
            const auto second = made.createCue (list, 1, "media", "Second").id;
            const auto tempo = made.createCue (list, 2, "transport", "Tempo").id;

            for (const auto& clip : { first, second })
            {
                setRow (made, clip, "file", "clip.wav");
                setRow (made, clip, "quantise", "bar");
            }

            setRow (made, tempo, "verb", "tempo");
            setRow (made, tempo, "bpm", "90");

            SeatPair two { doc::CanonicalXml::write (made), { { "clip.wav", 600.0 } } };
            two.leaderAlone (5);
            two.tell (two.leader, "cue.fire", { s (first) });
            two.leaderAlone (1013);
            two.startFollower (age);
            two.seat();
            two.step (40);

            REQUIRE (two.leader.runner.beatGrid().anchored);
            REQUIRE (two.follower.runner.beatGrid().anchored);
            CHECK (two.follower.runner.beatGrid().anchorSample == two.leader.runner.beatGrid().anchorSample + two.apart * 960);

            if (tempoMoves)
            {
                two.tell (two.leader, "cue.fire", { s (tempo) });
                two.tell (two.follower, "cue.fire", { s (tempo) });
                two.step (20);
            }

            two.tell (two.leader, "cue.fire", { s (second) });
            two.tell (two.follower, "cue.fire", { s (second) });
            two.step (200);

            const auto theirs = SeatPair::runOn (two.leader, second).launchedAtSample;
            const auto ours = SeatPair::runOn (two.follower, second).launchedAtSample;
            REQUIRE (theirs > 0);
            CHECK (ours == theirs + two.apart * 960);
            CHECK (two.differs() == "");

            //  And what the plugins are told of the bars.
            CHECK (two.follower.audio.beatClock.anchorSample == two.leader.audio.beatClock.anchorSample + two.apart * 960);
        }
}

TEST_CASE ("seat: two pictures on one layer lie on the follower as on the leader, seated together or one of them again (audit 2027-01-02, C22)")
{
    /*  OF TWO ON ONE LAYER the later one up is on top. The seat fired them in the
        order their runs were made, and nothing ever said that the backdrop covered
        the title. */
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    doc::ShowDocument made;
    const auto list = made.createList ("Pictures").id;
    const auto canvas = made.createCanvas ("Wall").id;
    auto under = list;
    const auto inAScene = [&]
    {
        under = made.createCue (list, 0, "group", "Act").id;
        setRow (made, under, "mode", "timeline");
    };

    auto again = false, threeUp = false;

    SUBCASE ("in a timeline, the title after a wait")       { inAScene(); }
    SUBCASE ("two cues")                                    { }
    SUBCASE ("the backdrop made again at a Realign")        { again = true; }
    SUBCASE ("one between two others made again")           { again = threeUp = true; }

    const auto picture = [&] (const char* name, const char* colour)
    {
        const auto id = made.createCue (under, 99, "video", name).id;
        setRow (made, id, "source", "fill");
        setRow (made, id, "canvas", canvas);
        setRow (made, id, "paint", colour);
        return id;
    };

    const auto title = picture ("Title", "#ffffff"), backdrop = picture ("Backdrop", "#204060"), veil = picture ("Veil", "#808080");
    const auto dim = made.createCue (list, 99, "fade", "Dim").id;
    setRow (made, dim, "target", backdrop);
    setRow (made, dim, "duration", "0.2");
    setRow (made, dim, "video", "opacity:40");

    if (under != list)
    {
        setRow (made, title, "preWait", "2");
        REQUIRE (made.remove (veil).ok);
    }

    SeatPair two { doc::CanonicalXml::write (made), {} };
    two.step (5);

    const auto liesOver = [&two] (Machine& machine, testing::FakeVideoSink& sink, const std::string& over, const std::string& beneath)
    {
        const auto upper = machine.runOf (over), lower = machine.runOf (beneath);
        REQUIRE_FALSE (upper.empty());
        REQUIRE_FALSE (lower.empty());
        REQUIRE (sink.orders.count (upper) == 1u);
        REQUIRE (sink.orders.count (lower) == 1u);
        INFO ("at tick " << two.tick);
        CHECK (sink.orders.at (upper) > sink.orders.at (lower));
    };

    const auto fire = [&] (const std::string& id, bool both)
    {
        two.tell (two.leader, "cue.fire", { s (id) });

        if (both)
            two.tell (two.follower, "cue.fire", { s (id) });

        two.step (20);
    };

    if (under != list)
    {
        fire (under, false);
        two.step (200);
    }
    else
    {
        fire (backdrop, again);
        fire (title, again);

        if (threeUp)
            fire (veil, again);
    }

    liesOver (two.leader, two.leaderSink, title, backdrop);

    //  A fade the follower never had: its backdrop is not where the leader's is, and is made again there.
    const auto before = two.followerSink.shown.size();

    if (again)
        fire (dim, false);

    two.seat();
    two.step (20);
    CHECK (two.follower.runner.seatNotes().empty());
    liesOver (two.follower, two.followerSink, title, backdrop);

    if (again)
        CHECK (two.followerSink.shown.size() == before + 1u);

    if (threeUp)
        liesOver (two.follower, two.followerSink, veil, title);

    //  And a second seat with nothing out of place tells the renderer nothing.
    const auto shown = two.followerSink.shown.size(), restated = two.followerSink.restated.size();
    two.seat();
    two.step (20);
    CHECK (two.followerSink.shown.size() == shown);
    CHECK (two.followerSink.restated.size() == restated);
    liesOver (two.follower, two.followerSink, title, backdrop);
}

TEST_CASE ("seat: a scene that goes twice goes twice on the follower, and a Realign mends one that does not (audit 2027-01-02, C52)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    doc::ShowDocument made;
    const auto list = made.createList ("Sound").id;
    const auto scene = made.createCue (list, 0, "group", "Scene").id;
    setRow (made, scene, "mode", "timeline");
    const auto rain = made.createCue (scene, 0, "media", "Rain").id;
    setRow (made, rain, "file", "rain.wav");
    const auto later = made.createCue (scene, 1, "media", "Later").id;
    setRow (made, later, "file", "later.wav");
    setRow (made, later, "preWait", "8");

    SeatPair two { doc::CanonicalXml::write (made), { { "rain.wav", 600.0 }, { "later.wav", 600.0 } } };
    two.leaderAlone (5);
    two.tell (two.leader, "cue.fire", { s (scene) });
    two.leaderAlone (100);
    two.tell (two.leader, "cue.fire", { s (scene) });
    two.leaderAlone (100);
    REQUIRE (liveLines (two.leader.runs).size() == 6u);

    two.startFollower();
    two.seat();
    two.step (40);
    CHECK (two.follower.runner.seatNotes().empty());
    CHECK (spelled (liveLines (two.follower.runs)) == spelled (liveLines (two.leader.runs)));
    CHECK (two.differs() == "");

    for (const auto& [id, line] : liveLines (two.leader.runs))
        if (line.cue == rain)
        {
            const auto* there = two.follower.runs.find (id);
            REQUIRE (there != nullptr);
            CHECK (std::abs (there->position - two.leader.runs.find (id)->position) < 0.05);
        }

    //  The later members come due where they would have, each under its own scene.
    two.step (400);
    CHECK (spelled (liveLines (two.follower.runs)) == spelled (liveLines (two.leader.runs)));

    SUBCASE ("one of the two lost on the follower")
    {
        std::string second;

        for (const auto& [id, line] : liveLines (two.follower.runs))
            if (line.cue == scene)
                second = id;

        two.tell (two.follower, "run.kill", { s (second) });
        two.step (20);
        CHECK (two.differs() != "");
        two.seat();
        two.step (40);
        CHECK (two.differs() == "");
        CHECK (spelled (liveLines (two.follower.runs)) == spelled (liveLines (two.leader.runs)));
    }
}

TEST_CASE ("seat: what a load has made ready stays ready through a seat, under the names the GO gives it (audit 2027-01-02, C54)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    for (const auto inAScene : { false, true })
        for (const auto* how : { "seated while it waits", "twice", "the leader's GO, which the follower missed" })
        {
            const std::string word { how };
            CAPTURE (word);
            CAPTURE (inAScene);
            doc::ShowDocument made;
            const auto list = made.createList ("Sound").id;
            const auto scene = inAScene ? made.createCue (list, 0, "group", "Scene").id : std::string {};

            if (inAScene)
                setRow (made, scene, "mode", "timeline");

            const auto song = made.createCue (inAScene ? scene : list, 0, "media", "Song").id;
            setRow (made, song, "file", "song.wav");
            REQUIRE (! made.createCue (list, 99, "memo", "After").id.empty());
            REQUIRE (made.setAttribute ("/godot/list/goDebounce", "0").ok);
            const auto aim = inAScene ? scene : song;

            SeatPair two { doc::CanonicalXml::write (made), { { "song.wav", 600.0 } } };
            two.step (5);

            for (auto* machine : { &two.leader, &two.follower })
                two.tell (*machine, "node.set", { s (cue::standbyAddressOf (list)), s (aim) });

            two.step (10);

            //  A record of the leader's as the follower has it: with the names it used.
            const auto both = [&two] (const std::string& command, const std::vector<osc::Value>& args)
            {
                two.tell (two.leader, command, args);
                two.leader.tickOnce (++two.tick);
                const auto records = recordsOf (two.leader.engine, command);
                REQUIRE_FALSE (records.empty());
                two.tell (two.follower, command, records.back().args);
                two.follower.tickOnce (two.tick + two.apart);
            };

            both ("list.aim", { s (list), s (aim), osc::Value::float64 (30.0) });
            both ("list.loadToTime", { s (list) });
            two.step (20);
            REQUIRE (two.leader.runs.liveRunOf (song) != nullptr);
            REQUIRE (two.follower.runs.liveRunOf (song) != nullptr);
            const auto ready = two.leader.runs.liveRunOf (song)->id;
            REQUIRE (two.follower.runs.liveRunOf (song)->id == ready);

            const auto isForgotten = word.rfind ("the leader", 0) == 0;

            if (isForgotten)
            {
                two.tell (two.leader, "go", {});
                two.step (5);
            }
            else if (word == "twice")
            {
                two.seat();
                two.step (10);
            }

            two.seat();
            two.step (10);

            if (! isForgotten)
            {
                REQUIRE (two.follower.runs.liveRunOf (song) != nullptr);
                CHECK (two.follower.runs.liveRunOf (song)->id == ready);

                both ("go", {});
            }

            two.step (40);
            REQUIRE (two.leader.runOf (song) == ready);
            CHECK (SeatPair::runOn (two.leader, song).position > 30.0);
            CHECK (spelled (liveLines (two.follower.runs)) == spelled (liveLines (two.leader.runs)));
            CHECK (two.secondsApart (song) < 0.05);
            CHECK (two.differs() == "");

            //  And the next time it is fired both draw the same names.
            for (auto* machine : { &two.leader, &two.follower })
                two.tell (*machine, "cue.fire", { s (song) });

            two.step (40);
            CHECK (spelled (liveLines (two.follower.runs)) == spelled (liveLines (two.leader.runs)));
        }
}

TEST_CASE ("seat: a microphone being faded out is faded out on a follower that joins during it (audit 2027-01-02, C55)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    doc::ShowDocument made;
    const auto list = made.createList ("Voices").id;
    const auto input = made.createInput (1).id;
    const auto channel = made.createRackChannel ("mono").id;
    const auto mic = made.createCue (list, 0, "mic", "Voice").id;
    setRow (made, mic, "input", input);
    setRow (made, mic, "channel", channel);
    setRow (made, mic, "fadeIn", "3");
    const auto stop = made.createCue (list, 1, "transport", "Out").id;
    setRow (made, stop, "verb", "fade");
    setRow (made, stop, "target", mic);
    setRow (made, stop, "duration", "8");

    SeatPair two { doc::CanonicalXml::write (made), {} };
    two.leader.audio.rack = two.follower.audio.rack = { { channel, 40 } };
    two.leaderAlone (5);
    two.tell (two.leader, "cue.fire", { s (mic) });
    two.leaderAlone (200);
    REQUIRE (two.leader.audio.opens.size() == 1u);
    CHECK (two.leader.audio.opens[0].second == doctest::Approx (3.0));
    two.tell (two.leader, "cue.fire", { s (stop) });
    two.leaderAlone (100);
    REQUIRE (two.leader.audio.shuts.size() == 1u);
    CHECK (two.leader.audio.shuts[0].second == doctest::Approx (8.0));

    two.startFollower();
    two.seat();
    two.step (40);

    //  Open at once, not over its cue's three seconds, and then shut over what is left of the eight.
    REQUIRE (two.follower.audio.opens.size() == 1u);
    CHECK (two.follower.audio.opens[0].second < 0.01);
    REQUIRE (two.follower.audio.shuts.size() == 1u);
    CHECK (two.follower.audio.shuts[0].first > two.follower.audio.opens[0].first);
    CHECK (two.follower.audio.shuts[0].second == doctest::Approx (5.9).epsilon (0.03));

    //  Both over together, and one that plays on is told nothing.
    two.step (320);
    CHECK (two.leader.runOf (mic).empty());
    CHECK (two.follower.runOf (mic).empty());
    CHECK (two.leader.audio.shuts.size() == 1u);
}

TEST_CASE ("seat: a scene put inside its own closing fade is given back its level on a follower that joined there (audit 2027-01-02, C56)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    doc::ShowDocument made;
    const auto list = made.createList ("Sound").id;
    const auto scene = made.createCue (list, 0, "group", "Scene").id;
    setRow (made, scene, "mode", "timeline");
    const auto rain = made.createCue (scene, 0, "media", "Rain").id;
    setRow (made, rain, "file", "rain.wav");
    const auto closing = made.createCue (scene, 1, "fade", "Closing").id;
    setRow (made, closing, "target", scene);
    setRow (made, closing, "duration", "20");
    setRow (made, closing, "stopWhenDone", "true");
    setRow (made, closing, "preWait", "20");

    SeatPair two { doc::CanonicalXml::write (made), { { "rain.wav", 600.0 } } };
    two.leaderAlone (5);
    two.tell (two.leader, "cue.fire", { s (scene) });
    two.leaderAlone (100);

    const auto seek = [&] (double seconds, bool both)
    {
        two.tell (two.leader, "run.seek", { s (two.leader.runOf (scene)), osc::Value::float64 (seconds) });
        two.leader.tickOnce (++two.tick);
        const auto records = recordsOf (two.leader.engine, "run.seek");
        REQUIRE_FALSE (records.empty());

        if (both)
        {
            two.tell (two.follower, "run.seek", records.back().args);
            two.follower.tickOnce (two.tick + two.apart);
            two.step (20);
        }
        else
        {
            two.leaderAlone (20);
        }
    };

    seek (35.0, false);
    REQUIRE (SeatPair::runOn (two.leader, scene).ownLevel < -20.0);

    two.startFollower();
    two.seat();
    two.step (20);
    CHECK (SeatPair::runOn (two.follower, scene).ownLevel == doctest::Approx (SeatPair::runOn (two.leader, scene).ownLevel).epsilon (0.02));

    seek (10.0, true);
    CHECK (SeatPair::runOn (two.leader, scene).ownLevel == doctest::Approx (0.0));
    CHECK (SeatPair::runOn (two.follower, scene).ownLevel == doctest::Approx (0.0));
    CHECK (two.differs() == "");
}

TEST_CASE ("seat: a film played backwards or round a range, and a sound at the end of a slice, are seated where the leader's are (proofread 2026-12-28, 02-pair F6; second reading, 3)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    //  Nine passes, and two: the second is then the last (second reading 2026-12-28, 4).
    for (const auto* passes : { "9", "2" })
    for (const auto* how : { "backwards", "round a range", "backwards round a range", "bouncing", "backwards and bouncing" })
        for (const int later : { 0, 1, 2, 40 })
        {
            const auto word = std::string (how);
            CAPTURE (std::string (passes));
            CAPTURE (word);
            CAPTURE (later);

            doc::ShowDocument show;
            const auto list = show.createList ("Film").id;
            const auto canvas = show.createCanvas ("Wall").id;
            const auto film = show.createCue (list, 0, "video", "Film").id;
            setRow (show, film, "source", "movie");
            setRow (show, film, "canvas", canvas);
            setRow (show, film, "file", "film.mov");

            if (word.find ("backwards") != std::string::npos)
                setRow (show, film, "rate", "-1");

            const auto ranged = word != "backwards";

            if (ranged)
            {
                const auto range = show.createRange (film, 1.0, 4.0);
                REQUIRE (range.ok);
                REQUIRE (show.setAttribute ("/godot/range/" + range.id + "/loops", passes).ok);

                if (word.find ("bouncing") != std::string::npos)
                    REQUIRE (show.setAttribute ("/godot/range/" + range.id + "/pingPong", "true").ok);
            }

            REQUIRE (! show.createCue (list, 1, "memo", "After").id.empty());
            SeatPair two { doc::CanonicalXml::write (show), { { "film.mov", 60.0 } } };
            two.tell (two.leader, "cue.fire", { s (film) });
            two.step (100);

            //  From the tick its second pass is counted, which is a moment before it is on the screen.
            for (int n = 0; ranged && n < 200 && SeatPair::runOn (two.leader, film).rangeIteration < 2; ++n)
                two.step (1);

            two.step (later);
            two.seat();
            two.step (30);

            CHECK (two.secondsApart (film) <= 0.045);
            CHECK (SeatPair::runOn (two.follower, film).rangeIteration == SeatPair::runOn (two.leader, film).rangeIteration);
            CHECK (two.differs() == "");

            //  AND ONE THAT STOOD, half a second out, is moved the same way and not taken down.
            const auto shown = two.followerSink.shown.size();

            for (int n = 1; n <= 24; ++n)
                two.follower.tickOnce (two.tick + two.apart + n);

            two.apart += 24;
            two.step (5);
            CHECK (two.differs() != "");
            two.seat();
            two.step (30);
            CHECK (two.secondsApart (film) <= 0.045);
            CHECK (SeatPair::runOn (two.follower, film).rangeIteration == SeatPair::runOn (two.leader, film).rangeIteration);
            CHECK (two.differs() == "");
            CHECK (two.followerSink.shown.size() == shown);
        }

    //  A SOUND SEVEN TICKS FROM THE END OF ITS FIRST SLICE: past it by the time this machine's starts.
    doc::ShowDocument show;
    const auto list = show.createList ("Sound").id;
    const auto song = show.createCue (list, 0, "media", "Song").id;
    setRow (show, song, "file", "song.wav");
    REQUIRE (show.createRange (song, 1.0, 4.0).ok);
    REQUIRE (show.createRange (song, 10.0, 14.0).ok);
    REQUIRE (! show.createCue (list, 1, "memo", "After").id.empty());

    SeatPair two { doc::CanonicalXml::write (show), { { "song.wav", 60.0 } } };
    two.tell (two.leader, "cue.fire", { s (song) });
    two.step (20);

    for (int n = 0; n < 300 && SeatPair::runOn (two.leader, song).slicePlayed < 2.83; ++n)
        two.step (1);

    REQUIRE (SeatPair::runOn (two.leader, song).range == 0);
    two.seat();
    two.step (40);
    CHECK (SeatPair::runOn (two.leader, song).range == 1);
    CHECK (SeatPair::runOn (two.follower, song).range == 1);
    CHECK (two.secondsApart (song) <= 0.045);
    CHECK (two.differs() == "");
}

TEST_CASE ("seat: a member a sequence has armed ahead of its turn is played once on the follower (proofread 2026-12-28, 02-pair F4)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    for (const auto* how : { "letPlay", "gapless", "crossfade" })
        for (const auto joins : { false, true })
        {
            const auto word = std::string (how);
            CAPTURE (word);
            CAPTURE (joins);

            doc::ShowDocument show;
            const auto list = show.createList ("Songs").id;
            const auto act = show.createCue (list, 0, "group", "Act").id;
            setRow (show, act, "advance", "auto");
            setRow (show, act, "join", word);
            setRow (show, act, "joinLength", "0.5");
            std::vector<std::string> songs;
            std::map<std::string, double> lengths;

            for (int n = 0; n < 3; ++n)
            {
                const auto file = "song" + std::to_string (n + 1) + ".wav";
                songs.push_back (show.createCue (act, n, "media", "Song " + std::to_string (n + 1)).id);
                setRow (show, songs.back(), "file", file);
                lengths[file] = 5.0;
            }

            REQUIRE (! show.createCue (list, 1, "memo", "After").id.empty());
            REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
            SeatPair two { doc::CanonicalXml::write (show), lengths };

            /*  JOINING NOW, or there from the start and seated again: a Realign, or
                the third move of a drifting clock. */
            two.leader.go (two.tick + 1, list, act);
            two.tick += 2;
            two.follower.tickOnce (two.tick + two.apart);

            if (! joins)
                two.seat();

            //  A second and a half from the end of the first.
            for (int n = 0; n < 400 && (two.leader.runOf (songs[0]).empty() || SeatPair::runOn (two.leader, songs[0]).position < 3.5); ++n)
                two.step (1);

            const auto ahead = two.leader.runOf (songs[1]);
            REQUIRE_FALSE (ahead.empty());
            REQUIRE (SeatPair::runOn (two.leader, songs[1]).state == cue::runState::armed);
            two.seat();

            const auto ends = [&two] (const std::string& song)
            {
                for (auto* machine : { &two.leader, &two.follower })
                {
                    const auto id = machine->runOf (song);
                    REQUIRE_FALSE (id.empty());
                    REQUIRE (machine->engine.submit (std::string (origin::engine), "run.ended", { s (id) }));
                }
            };

            two.step (90);
            ends (songs[0]);
            two.step (20);
            CHECK (two.follower.runOf (songs[1]) == ahead);
            CHECK (SeatPair::runOn (two.follower, songs[1]).state == cue::runState::playing);
            CHECK (two.differs() == "");

            //  Not before its turn, though the song before it was still being read as the seat went in; and faded in alike.
            const auto& theirs = SeatPair::runOn (two.leader, songs[1]);
            const auto& ours = SeatPair::runOn (two.follower, songs[1]);
            CHECK (std::abs (ours.launchedAtSample - theirs.launchedAtSample - two.apart * 960) <= 2 * 960);
            CHECK (ours.joinIn == theirs.joinIn);
            CHECK (ours.joinSamples == theirs.joinSamples);

            ends (songs[1]);
            two.step (20);
            CHECK (two.follower.runOf (songs[1]).empty());
            CHECK (two.follower.runOf (songs[2]) == two.leader.runOf (songs[2]));
            CHECK_FALSE (two.follower.runOf (songs[2]).empty());
            CHECK (two.differs() == "");

            //  Each of them once, over or not.
            for (const auto& song : songs)
                CHECK (std::count_if (two.follower.runs.all().begin(), two.follower.runs.all().end(),
                                      [&song] (const cue::Run& run) { return run.cue == song; }) == 1);
        }
}

TEST_CASE ("seat: a picture that came up inside its scene's fade-out goes on rising on the follower (proofread 2026-12-28, 02-pair F7)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    doc::ShowDocument show;
    const auto list = show.createList ("Pictures").id;
    const auto canvas = show.createCanvas ("Wall").id;
    const auto scene = show.createCue (list, 0, "group", "Scene").id;
    setRow (show, scene, "mode", "timeline");
    const auto first = show.createCue (scene, 0, "video", "First").id;
    const auto second = show.createCue (scene, 1, "video", "Second").id;

    for (const auto& picture : { first, second })
    {
        setRow (show, picture, "source", "fill");
        setRow (show, picture, "canvas", canvas);
    }

    setRow (show, first, "fadeIn", "0");
    setRow (show, second, "fadeIn", "2");
    setRow (show, second, "preWait", "2");
    const auto away = show.createCue (list, 1, "fade", "Away").id;
    setRow (show, away, "target", scene);
    setRow (show, away, "duration", "8");
    setRow (show, away, "stopWhenDone", "true");
    REQUIRE (! show.createCue (list, 2, "memo", "After").id.empty());

    SeatPair two { doc::CanonicalXml::write (show), {} };
    two.tell (two.leader, "cue.fire", { s (scene) });
    two.step (50);
    two.tell (two.leader, "cue.fire", { s (away) });
    two.step (82);

    //  How much of a picture shows, as the machine's own position says it.
    const auto shows = [] (Machine& machine, std::int64_t at, const std::string& cueId)
    {
        const auto id = machine.runOf (cueId);
        const auto position = machine.runner.positionNow (at, 1);
        const auto found = std::find_if (position.pictures.begin(), position.pictures.end(),
                                         [&id] (const cue::SeatedPicture& picture) { return picture.run == id; });
        REQUIRE (found != position.pictures.end());
        const auto* value = found->valueOf (static_cast<int> (video::Property::opacity));
        REQUIRE (value != nullptr);
        return value->now;
    };

    REQUIRE (shows (two.leader, two.tick, second) > 0.0);
    REQUIRE (shows (two.leader, two.tick, second) < 0.6 * shows (two.leader, two.tick, first));
    two.seat();

    for (int n = 0; n < 110; ++n)
    {
        two.step (1);

        if (n < 2)
            continue;

        CAPTURE (n);
        CHECK (std::abs (shows (two.follower, two.tick + two.apart, second) - shows (two.leader, two.tick, second)) < 0.011);
        CHECK (std::abs (shows (two.follower, two.tick + two.apart, first) - shows (two.leader, two.tick, first)) < 0.011);
    }

    //  Up as far as the scene by now, and black with it.
    CHECK (shows (two.follower, two.tick + two.apart, second)
             == doctest::Approx (shows (two.follower, two.tick + two.apart, first)).epsilon (0.02));
    two.step (300);
    CHECK (two.leader.runOf (scene).empty());
    CHECK (two.follower.runOf (scene).empty());
    CHECK (two.follower.runOf (second).empty());
}

/*  A SECOND READING OF 5b489440, of the sounds and the films a seat places after
    it has made them (2026-12-28): a movie's own, and those a scene lines up for
    their plugins (§140). */
TEST_CASE ("seat: a sound fading out on the leader is fading out on the follower, a movie's own and one its scene lines up; one still in its delay is not ahead (second reading 2026-12-28, 1 and 2)")
{
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    for (const auto* how : { "a movie, its sound held back", "a movie, its picture held back", "lined up" })
        for (const auto fading : { false, true })
        {
            const auto word = std::string (how);
            CAPTURE (word);
            CAPTURE (fading);

            doc::ShowDocument show;
            const auto list = show.createList ("Main").id;
            const auto canvas = show.createCanvas ("Wall").id;
            plugin::PluginTable plugins;
            std::string fired, film, sound;

            if (word == "lined up")
            {
                //  Its neighbour goes through a plugin half a second late, so it waits as long.
                fired = show.createCue (list, 0, "group", "Scene").id;
                setRow (show, fired, "mode", "timeline");
                setRow (show, fired, "lineUp", "true");
                sound = show.createCue (fired, 0, "media", "Dry").id;
                setRow (show, sound, "file", "dry.wav");
                const auto wet = show.createCue (fired, 1, "media", "Wet").id;
                setRow (show, wet, "file", "wet.wav");
                const auto slow = show.createPlugin ("Slow", "VST3-0badf00d-slow", "VST3", "", "");
                REQUIRE (slow.ok);
                REQUIRE (show.createFx (wet, slow.id, "").ok);
                plugins.setBuilt ({ slow.id });
                plugin::PluginTable::Status up;
                up.state = "loaded";
                up.inputs = 2;
                up.outputs = 2;
                up.latencySamples = 24000;
                plugins.set (slow.id, up);
            }
            else
            {
                film = fired = show.createCue (list, 0, "video", "Film").id;
                setRow (show, film, "source", "movie");
                setRow (show, film, "canvas", canvas);
                setRow (show, film, "file", "film.mov");
                setRow (show, film, "fadeIn", "0");
                setRow (show, film, "startOffset", "10");
                sound = show.createCue (list, 1, "media", "Film sound").id;
                setRow (show, sound, "file", "film (sound).wav");
                setRow (show, sound, "lockedTo", film);
                setRow (show, film, "delay", word == "a movie, its picture held back" ? "picture" : "sound");
                setRow (show, film, "delayBy", "500");
            }

            const auto away = show.createCue (list, 2, "fade", "Away").id;
            setRow (show, away, "target", film.empty() ? sound : film);
            setRow (show, away, "duration", "6");
            setRow (show, away, "stopWhenDone", "true");
            REQUIRE (! show.createCue (list, 3, "memo", "After").id.empty());
            REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);

            SeatPair two { doc::CanonicalXml::write (show),
                           { { "film.mov", 60.0 }, { "film (sound).wav", 60.0 }, { "dry.wav", 60.0 }, { "wet.wav", 60.0 } } };
            two.leader.runner.setPlugins (&plugins);
            two.follower.runner.setPlugins (&plugins);

            two.tell (two.leader, "node.set", { s (cue::standbyAddressOf (list)), s (fired) });
            two.step (31);
            two.tell (two.leader, "go", {});
            two.step (11);

            //  Placed, and half a second from being heard: a member of a scene takes a few ticks longer to be.
            REQUIRE_FALSE (two.leader.runOf (sound).empty());
            REQUIRE (SeatPair::runOn (two.leader, sound).launchedAtSample > 0);

            if (word != "a movie, its picture held back")
                REQUIRE (SeatPair::runOn (two.leader, sound).launchedAtSample > two.leader.audio.samples + 960);

            if (fading)
            {
                two.step (100);
                two.tell (two.leader, "cue.fire", { s (away) });
                two.step (50);
                REQUIRE (SeatPair::runOn (two.leader, sound).state == cue::runState::stopping);
            }

            /*  IN THE ORDER THE TABLE HAS THEM, the sound the standby armed before
                the movie the GO made: a backup of 0.2.14 reads them as they come. */
            const auto carried = two.leader.runner.positionNow (two.tick, 1).runs;

            for (std::size_t n = 1; n < carried.size(); ++n)
            {
                const auto& all = two.leader.runs.all();
                const auto placeOf = [&all] (const std::string& id)
                {
                    return std::find_if (all.begin(), all.end(), [&id] (const cue::Run& run) { return run.id == id; }) - all.begin();
                };

                CHECK (placeOf (carried[n - 1].id) < placeOf (carried[n].id));
            }

            two.seat();
            two.step (50);

            REQUIRE (two.follower.runOf (sound) == two.leader.runOf (sound));
            CHECK (SeatPair::runOn (two.follower, sound).state == SeatPair::runOn (two.leader, sound).state);
            CHECK (two.secondsApart (sound) <= 0.045);
            CHECK (two.differs() == "");

            if (! film.empty())
            {
                CHECK (SeatPair::runOn (two.follower, sound).parent == two.follower.runOf (film));
                CHECK (two.secondsApart (film) <= 0.045);

                //  Up as its cue has it, and not faded up over what was left of its delay.
                if (! fading)
                    for (const auto& point : two.followerSink.points[two.follower.runOf (film)])
                        CHECK (point.value == doctest::Approx (1.0));
            }

            if (fading)
            {
                two.step (300);
                CHECK (two.leader.runOf (sound).empty());
                CHECK (two.follower.runOf (sound).empty());
            }
        }
}

TEST_CASE ("seat: a song armed ahead that cannot be played here is passed by, and the sequence goes on (second reading 2026-12-28, 1)")
{
    /*  THE BACKUP HAS NOT THE NEXT SONG'S FILE, or no voice for it, and joins as
        the song before it nears its end: its run is made by the seat and fails a
        tick later, before that song is heard here. It was waited for for good. */
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    for (const auto* how : { "letPlay", "gapless", "crossfade" })
        for (const auto* why : { cue::runError::mediaMissing, cue::runError::noTrack })
        {
            const auto word = std::string (how);
            const auto reason = std::string (why);
            CAPTURE (word);
            CAPTURE (reason);

            doc::ShowDocument show;
            const auto list = show.createList ("Songs").id;
            const auto act = show.createCue (list, 0, "group", "Act").id;
            setRow (show, act, "advance", "auto");
            setRow (show, act, "join", word);
            setRow (show, act, "joinLength", "0.5");
            std::vector<std::string> songs;
            std::map<std::string, double> lengths;

            for (int n = 0; n < 3; ++n)
            {
                const auto file = "song" + std::to_string (n + 1) + ".wav";
                songs.push_back (show.createCue (act, n, "media", "Song " + std::to_string (n + 1)).id);
                setRow (show, songs.back(), "file", file);
                lengths[file] = 5.0;
            }

            REQUIRE (! show.createCue (list, 1, "memo", "After").id.empty());
            REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
            SeatPair two { doc::CanonicalXml::write (show), lengths };
            two.leader.go (two.tick + 1, list, act);
            two.tick += 2;
            two.follower.tickOnce (two.tick + two.apart);

            for (int n = 0; n < 400 && (two.leader.runOf (songs[0]).empty() || SeatPair::runOn (two.leader, songs[0]).position < 3.5); ++n)
                two.step (1);

            REQUIRE_FALSE (two.leader.runOf (songs[1]).empty());
            two.seat();
            REQUIRE_FALSE (two.follower.runOf (songs[1]).empty());

            //  Every run the follower makes of it fails, as the arm of a file that is not there does.
            const auto stepWithout = [&two, &songs, &reason] (int ticks)
            {
                for (int n = 0; n < ticks; ++n)
                {
                    if (const auto id = two.follower.runOf (songs[1]); ! id.empty())
                        REQUIRE (two.follower.engine.submit (std::string (origin::engine), "run.failed", { s (id), s (reason) }));

                    two.step (1);
                }
            };

            stepWithout (90);

            for (auto* machine : { &two.leader, &two.follower })
            {
                const auto id = machine->runOf (songs[0]);
                REQUIRE_FALSE (id.empty());
                REQUIRE (machine->engine.submit (std::string (origin::engine), "run.ended", { s (id) }));
            }

            stepWithout (30);
            CHECK (SeatPair::runOn (two.leader, songs[1]).state == cue::runState::playing);
            REQUIRE_FALSE (two.follower.runOf (songs[2]).empty());
            CHECK (SeatPair::runOn (two.follower, songs[2]).state == cue::runState::playing);

            //  And a file that is not there is not asked for on every third tick meanwhile.
            if (reason == cue::runError::mediaMissing)
                CHECK (std::count_if (two.follower.runs.all().begin(), two.follower.runs.all().end(),
                                      [&songs] (const cue::Run& run) { return run.cue == songs[1]; }) <= 3);
        }
}

TEST_CASE ("seat: a clip that sounds on its pad and a pool are the bank's own on the follower - playing, fading out, and played on by the next press (second reading 2026-12-28, 2)")
{
    /*  MADE AS ANY SOUND AND ANY SCENE ARE, they were on no strip and not of the
        bank, which armed a second of each beside them; and of a pool not fading
        out, what it was playing was not made at all. */
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    doc::ShowDocument show;
    std::vector<std::string> strips;
    REQUIRE (show.createSurface ("virtual", "Panel", {}, {}, strips).ok);
    REQUIRE (strips.size() >= 2u);
    const auto list = show.createList ("Main").id;
    const auto bank = show.createCue (list, 0, "group", "Hits").id;
    setRow (show, bank, "mode", "sampler");
    const auto kick = show.createCue (bank, 0, "media", "Kick").id;
    setRow (show, kick, "file", "kick.wav");
    const auto pool = show.createCue (bank, 1, "group", "Pool", {}, doc::ShowDocument::Attributes { { "mode", "pool" } }).id;
    REQUIRE_FALSE (pool.empty());
    std::vector<std::string> clips;
    std::map<std::string, double> lengths { { "kick.wav", 60.0 } };

    for (int n = 0; n < 3; ++n)
    {
        const auto file = "clip" + std::to_string (n + 1) + ".wav";
        clips.push_back (show.createCue (pool, n, "media", "Clip " + std::to_string (n + 1)).id);
        setRow (show, clips.back(), "file", file);
        lengths[file] = 60.0;
    }

    const auto out = show.createCue (list, 1, "transport", "Out").id;
    setRow (show, out, "target", pool);
    setRow (show, out, "verb", "fade");
    setRow (show, out, "duration", "6");
    REQUIRE (! show.createCue (list, 2, "memo", "After").id.empty());
    REQUIRE (show.setAttribute ("/godot/list/goDebounce", "0").ok);
    const auto text = doc::CanonicalXml::write (show);

    for (const auto* how : { "sounding", "fading out", "the presses missed" })
    {
        const auto word = std::string (how);
        CAPTURE (word);
        SeatPair two { text, lengths };

        const auto press = [&two] (Machine& machine, const std::string& strip)
        {
            two.tell (machine, "strip.press", { s (strip) });
            two.tell (machine, "strip.release", { s (strip) });
        };

        two.tell (two.leader, "node.set", { s (cue::standbyAddressOf (list)), s (bank) });
        two.step (5);
        two.tell (two.leader, "go", {});
        two.step (20);

        //  There from the start, and armed as the main is: what is pressed next never reached it.
        if (word == "the presses missed")
        {
            two.seat();
            two.step (20);
            REQUIRE (two.differs() == "");
        }

        press (two.leader, strips[0]);
        press (two.leader, strips[1]);
        two.step (20);
        press (two.leader, strips[1]);
        two.step (30);
        REQUIRE (SeatPair::runOn (two.leader, kick).state == cue::runState::playing);
        REQUIRE (SeatPair::runOn (two.leader, clips[1]).state == cue::runState::playing);
        REQUIRE (SeatPair::runOn (two.leader, clips[2]).state == cue::runState::armed);

        if (word == "fading out")
        {
            two.tell (two.leader, "cue.fire", { s (out) });
            two.step (50);
            REQUIRE (SeatPair::runOn (two.leader, pool).state == cue::runState::stopping);
        }

        if (word == "the presses missed")
            CHECK (two.differs() != "");

        two.seat();
        two.step (30);

        const auto alike = [&]
        {
            CHECK (two.differs() == "");

            for (const auto& cueId : { kick, pool, clips[0], clips[1], clips[2] })
            {
                CAPTURE (cueId);
                const auto live = [&cueId] (const Machine& machine)
                {
                    return std::count_if (machine.runs.all().begin(), machine.runs.all().end(),
                                          [&cueId] (const cue::Run& run) { return run.cue == cueId && ! run.isFinished(); });
                };

                CHECK (live (two.leader) == 1);
                CHECK (live (two.follower) == 1);
                REQUIRE (two.follower.runOf (cueId) == two.leader.runOf (cueId));
                CHECK (SeatPair::runOn (two.follower, cueId).state == SeatPair::runOn (two.leader, cueId).state);
                CHECK (two.secondsApart (cueId) <= 0.045);
            }

            for (const auto& strip : { strips[0], strips[1] })
            {
                REQUIRE (two.follower.runs.holderOf (strip) != nullptr);
                CHECK (two.follower.runs.holderOf (strip)->id == two.leader.runs.holderOf (strip)->id);
            }

            CHECK (SeatPair::runOn (two.follower, pool).pool.on);
            CHECK (SeatPair::runOn (two.follower, pool).pool.next == SeatPair::runOn (two.leader, pool).pool.next);
        };

        alike();

        if (word == "fading out")
        {
            //  Down, and armed again on both where the pool was.
            two.step (300);
            CHECK (SeatPair::runOn (two.leader, pool).state == cue::runState::armed);
            alike();
        }

        //  THE NEXT PRESS, ON BOTH: the third clip, and the kick from its top - not a second kick beside it.
        for (auto* machine : { &two.leader, &two.follower })
        {
            press (*machine, strips[1]);
            press (*machine, strips[0]);
        }

        two.step (30);
        CHECK (SeatPair::runOn (two.leader, clips[2]).state == cue::runState::playing);
        CHECK (SeatPair::runOn (two.leader, kick).position < 1.0);
        alike();
    }
}

TEST_CASE ("seat: a scene a cart's pad has started stands at every seat after the first (second reading 2026-12-28)")
{
    /*  WHAT A PAD STARTS THAT IS NO SOUND stays asked for as long as it runs; made by
        a seat it was not, and the next seat took it for one started on one machine
        alone: its sounds stopped and began again a quarter of a second later. */
    INFO ("locale in effect: " << std::string (wfgtest::appliedLocaleName()));

    doc::ShowDocument show;
    std::vector<std::string> strips;
    REQUIRE (show.createSurface ("virtual", "Panel", {}, {}, strips).ok);
    REQUIRE (! strips.empty());
    REQUIRE (! show.createList ("Main").id.empty());
    const auto cart = show.createList ("Cart", {}, { { "kind", "cart" } }).id;
    const auto pads = show.createCue (cart, 0, "group", "Pads").id;
    setRow (show, pads, "mode", "sampler");
    const auto scene = show.createCue (pads, 0, "group", "Storm").id;
    REQUIRE (! scene.empty());
    setRow (show, scene, "mode", "timeline");
    const auto rain = show.createCue (scene, 0, "media", "Rain").id;
    setRow (show, rain, "file", "rain.wav");

    SeatPair two { doc::CanonicalXml::write (show), { { "rain.wav", 60.0 } } };
    two.step (20);
    two.tell (two.leader, "strip.press", { s (strips[0]) });
    two.tell (two.leader, "strip.release", { s (strips[0]) });
    two.step (30);
    REQUIRE (SeatPair::runOn (two.leader, rain).state == cue::runState::playing);

    two.seat();
    two.step (40);
    REQUIRE (two.differs() == "");
    REQUIRE (SeatPair::runOn (two.follower, rain).state == cue::runState::playing);
    const auto began = SeatPair::runOn (two.follower, rain).launchedAtSample;
    const auto sceneRun = two.follower.runOf (scene);

    for (int again = 0; again < 2; ++again)
    {
        two.seat();
        two.step (30);
        CHECK (two.differs() == "");
        CHECK (two.follower.runOf (scene) == sceneRun);
        CHECK (SeatPair::runOn (two.follower, rain).launchedAtSample == began);
    }
}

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

/*  WHAT THE SHOW WOULD BE, AT A POSITION SOMEBODY NAMED.

    PRD §3.13. An operator says "take it back to cue 12" and means a STATE:
    which cues are sounding and how far in, what values the desk should hold,
    which levels a fade left somewhere other than where their cue says. The
    solver reconstructs that from the document alone - no engine, no audio, no
    network - which is why every case here builds a show and asks a question,
    and none of them ticks anything.

    THE COORDINATE IS A CUE AND AN OFFSET, and the two halves of that are worth
    separating: -1 means BEFORE the cue has fired, which is standby on it with
    nothing of it done, and 0 means it has just started. An operator asks for
    both and they are different positions.

    THE CONFUSED LIST IS THE FEATURE (§3.24): "a confused solver that says so is
    better than one that guesses." Four of these cases are about a thing the
    walk cannot know, and each asserts both halves - that it landed somewhere
    stated, and that it SAID it did not know.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/cue/ListState.h>
#include <wfg/engine/cue/ShowWalk.h>
#include <wfg/engine/cue/Solver.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/tree/Mount.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

using namespace wfg;

namespace
{
    /*  A list to point at, with the pieces a solve reasons about: values that
        get overwritten, a level a fade moves, a bed that never ends. */
    struct SolverRig
    {
        SolverRig()
        {
            listId = document.createList ("Main").id;
            durations["tone.wav"] = 4.0;
        }

        std::string osc (int index, const std::string& address, const std::string& atom)
        {
            const auto id = document.createCue (listId, index, "osc", "Desk").id;
            document.setAttribute ("/godot/cue/" + id + "/address", address);
            document.setAttribute ("/godot/cue/" + id + "/value", atom);
            return id;
        }

        std::string media (const std::string& parentId, int index, const std::string& name)
        {
            const auto id = document.createCue (parentId, index, "media", name).id;
            document.setAttribute ("/godot/cue/" + id + "/file", "tone.wav");
            return id;
        }

        cue::Plan solve (const std::string& cueId, double offset)
        {
            return cue::solve (document, &durations, nullptr, { listId, cueId, offset });
        }

        const cue::PlannedValue* valueAt (const cue::Plan& plan, const std::string& address)
        {
            for (const auto& value : plan.values)
                if (value.address == address)
                    return &value;

            return nullptr;
        }

        bool confusedAbout (const cue::Plan& plan, const std::string& cueId,
                            const char* why)
        {
            return std::any_of (plan.confused.begin(), plan.confused.end(),
                                [&cueId, why] (const cue::Confusion& c)
                                {
                                    return c.cue == cueId && c.reason == why;
                                });
        }

        doc::ShowDocument document;
        std::map<std::string, double> durations;
        std::string listId;
    };
}

//==============================================================================
TEST_CASE ("solve: the last writer wins, and the walk does not stop at a group boundary")
{
    /*  §3.13's step 1, and the half of a structural waypoint that is NOT true.

        A group boundary bounds what is RUNNING - the footer has run and nothing
        it started is still going - and bounds nothing at all about what is SET.
        A level somebody chose in act one is still chosen in act three, so the
        value walk is the whole list. Saying so with a test is what stops
        somebody later optimising it to stop at a boundary and quietly losing
        the value. */
    SolverRig rig;

    const auto early = rig.osc (0, "/desk/fader", "f:0.2");

    const auto scene = rig.document.createCue (rig.listId, 1, "group", "Scene").id;
    const auto inside = rig.document.createCue (scene, 0, "osc", "Inside").id;
    rig.document.setAttribute ("/godot/cue/" + inside + "/address", "/desk/other");
    rig.document.setAttribute ("/godot/cue/" + inside + "/value", "f:0.9");

    const auto later = rig.osc (2, "/desk/fader", "f:0.8");
    const auto target = rig.document.createCue (rig.listId, 3, "memo", "Here").id;

    const auto plan = rig.solve (target, -1.0);
    REQUIRE (plan.ok);

    /*  Two addresses, and the fader is the LATER value. */
    const auto* fader = rig.valueAt (plan, "/desk/fader");
    REQUIRE (fader != nullptr);
    CHECK (fader->value == osc::Values { osc::Value::float32 (0.8f) });
    CHECK (fader->writer == later);

    /*  And the one written inside a group that has completed is still set. */
    const auto* other = rig.valueAt (plan, "/desk/other");
    REQUIRE (other != nullptr);
    CHECK (other->value == osc::Values { osc::Value::float32 (0.9f) });

    juce::ignoreUnused (early);
}

TEST_CASE ("solve: -1 is before the cue and 0 is the moment it started")
{
    /*  The two halves of the coordinate, and they are different positions: one
        is standby on a cue with nothing of it done, the other is the cue
        sounding from its first sample. An operator asks for both. */
    SolverRig rig;

    const auto first = rig.osc (0, "/desk/fader", "f:0.2");
    const auto target = rig.osc (1, "/desk/other", "f:0.5");

    const auto before = rig.solve (target, -1.0);
    REQUIRE (before.ok);
    CHECK (rig.valueAt (before, "/desk/fader") != nullptr);
    CHECK (rig.valueAt (before, "/desk/other") == nullptr);   // it has not fired

    const auto after = rig.solve (target, 0.0);
    REQUIRE (after.ok);
    CHECK (rig.valueAt (after, "/desk/other") != nullptr);

    juce::ignoreUnused (first);
}

TEST_CASE ("solve: the pointer lands after the target, positionally")
{
    /*  §3.5. A jump puts the operator where the next GO would take the show on,
        which is what "take it back to cue 12" leaves them wanting. */
    SolverRig rig;

    const auto target = rig.document.createCue (rig.listId, 0, "memo", "Here").id;
    const auto next = rig.document.createCue (rig.listId, 1, "memo", "Next").id;

    CHECK (rig.solve (target, -1.0).standby == next);

    /*  At the end of a list there is nowhere to land, and that is an answer:
        §3.5 has no wrap. */
    CHECK (rig.solve (next, -1.0).standby.empty());
}

TEST_CASE ("solve: an event node is not a value, so a jump does not re-fire it")
{
    /*  §3.13 step 4. A jump is a statement about STATE, and "fire the pyro" has
        no state to restore to - re-sending it on the way past a cue that
        already happened would set the theatre alight. */
    SolverRig rig;

    tree::MountTable mounts;
    tree::MountDeclaration mount;
    mount.id = "K3PV7WRB";
    mount.prefix = "/desk";
    mount.namespaceFile = "namespaces/desk.json";
    mount.host = "127.0.0.1";
    mount.port = 9000;

    REQUIRE (mounts.load (mount, R"JSON({
      "FULL_PATH": "/desk",
      "CONTENTS": {
        "fader": { "FULL_PATH": "/desk/fader", "TYPE": "f", "ACCESS": 3 },
        "go":    { "FULL_PATH": "/desk/go", "TYPE": "f", "ACCESS": 2 }
      }
    })JSON").ok);

    rig.osc (0, "/desk/fader", "f:0.4");
    rig.osc (1, "/desk/go", "f:1");
    const auto target = rig.document.createCue (rig.listId, 2, "memo", "Here").id;

    const auto plan = cue::solve (rig.document, &rig.durations, &mounts,
                                  { rig.listId, target, -1.0 });

    REQUIRE (plan.ok);
    CHECK (rig.valueAt (plan, "/desk/fader") != nullptr);

    /*  Write-only with no value: the mount reader infers an EVENT, and the
        solver leaves it alone. */
    CHECK (rig.valueAt (plan, "/desk/go") == nullptr);
}

TEST_CASE ("solve: a finite cue fired at an earlier manual step is over")
{
    /*  §3.13's end-state rule, which is the only honest reading of a manual
        list: between two GOs there is however long the actor took, so a cue
        with an end has reached it. */
    SolverRig rig;

    const auto earlier = rig.media (rig.listId, 0, "Thunder");
    const auto target = rig.document.createCue (rig.listId, 1, "memo", "Here").id;

    const auto plan = rig.solve (target, -1.0);
    REQUIRE (plan.ok);

    CHECK (plan.runs.empty());
    juce::ignoreUnused (earlier);
}

TEST_CASE ("solve: a bed that plays for ever is still going, and says where it is not sure")
{
    /*  §3.24 as a case. Nought passes is for ever, which is what an ambience
        bed is - so it did NOT end at an earlier step. Which pass it is on, and
        how far into it, is a fact about how long somebody held the scene rather
        than about the show, so the solve lands at the start of the range and
        SAYS SO. */
    SolverRig rig;

    const auto bed = rig.media (rig.listId, 0, "Ambience");
    const auto range = rig.document.createRange (bed, 2.0, 6.0);
    REQUIRE (range.ok);
    rig.document.findById (range.id)
       .setProperty (juce::Identifier ("loops"), 0, nullptr);

    const auto target = rig.document.createCue (rig.listId, 1, "memo", "Here").id;

    const auto plan = rig.solve (target, -1.0);
    REQUIRE (plan.ok);

    REQUIRE (plan.runs.size() == 1);
    CHECK (plan.runs[0].cue == bed);
    CHECK (plan.runs[0].range == 0);
    CHECK (plan.runs[0].pass == 1);
    CHECK (plan.runs[0].offset == doctest::Approx (2.0));

    CHECK (rig.confusedAbout (plan, bed, cue::confusion::endlessRange));
}

TEST_CASE ("solve: a stop cue before the target ends what it names")
{
    /*  A release somebody wrote down. Without it, a bed stopped in act one
        would be planned as sounding in act three - which is the show playing
        something the designer explicitly silenced. */
    SolverRig rig;

    const auto bed = rig.media (rig.listId, 0, "Ambience");
    const auto range = rig.document.createRange (bed, 0.0, 4.0);
    REQUIRE (range.ok);
    rig.document.findById (range.id)
       .setProperty (juce::Identifier ("loops"), 0, nullptr);

    const auto halt = rig.document.createCue (rig.listId, 1, "transport", "Halt").id;
    rig.document.setAttribute ("/godot/cue/" + halt + "/target", bed);

    const auto target = rig.document.createCue (rig.listId, 2, "memo", "Here").id;

    CHECK (rig.solve (target, -1.0).runs.empty());
}

TEST_CASE ("solve: enable, disable and jump stop nothing; a disable reaches only what comes after it")
{
    /*  Namespace draft §27. The three verbs share the stop cue's targeting
        and are not stops (PQ): a bed disabled after it started is still
        playing further on, and the plan says what this run has switched. */
    SolverRig rig;

    const auto bed = rig.media (rig.listId, 0, "Ambience");
    const auto range = rig.document.createRange (bed, 0.0, 4.0);
    REQUIRE (range.ok);
    rig.document.findById (range.id)
       .setProperty (juce::Identifier ("loops"), 0, nullptr);

    //  Ambience, then an enable, a jump and a disable all aimed at it, then a
    //  disable of Later, then Later - a bed too - then Here.
    int index = 1;

    for (const auto* verb : { "enable", "jump", "disable" })
    {
        const auto id = rig.document.createCue (rig.listId, index++, "transport", verb).id;
        rig.document.setAttribute ("/godot/cue/" + id + "/target", bed);
        rig.document.setAttribute ("/godot/cue/" + id + "/verb", verb);
    }

    const auto offLater = rig.document.createCue (rig.listId, index++, "transport", "Later off").id;

    const auto later = rig.media (rig.listId, index++, "Later");
    const auto laterRange = rig.document.createRange (later, 0.0, 4.0);
    REQUIRE (laterRange.ok);
    rig.document.findById (laterRange.id)
       .setProperty (juce::Identifier ("loops"), 0, nullptr);

    rig.document.setAttribute ("/godot/cue/" + offLater + "/target", later);
    rig.document.setAttribute ("/godot/cue/" + offLater + "/verb", "disable");

    const auto target = rig.document.createCue (rig.listId, index, "memo", "Here").id;
    const auto plan = rig.solve (target, -1.0);

    //  The bed was disabled after it started, and plays on; Later was disabled
    //  before its turn came, and never started.
    REQUIRE (plan.runs.size() == 1u);
    CHECK (plan.runs.front().cue == bed);

    //  What the cues before the place switched, the last word for each.
    CHECK (plan.switched.at (bed) == false);
    CHECK (plan.switched.at (later) == false);
}

TEST_CASE ("solve: a fade leaves a trim behind, as base plus what it moved")
{
    /*  PR 3.12's shape. The cue says what somebody chose; the fade says where
        it was taken. The plan carries the DIFFERENCE, because that is the thing
        a level can be trimmed by and the thing a jump has to reproduce. */
    SolverRig rig;

    const auto bed = rig.media (rig.listId, 0, "Ambience");
    rig.document.setAttribute ("/godot/cue/" + bed + "/level", "-6");

    const auto fade = rig.document.createCue (rig.listId, 1, "fade", "Down").id;
    rig.document.setAttribute ("/godot/cue/" + fade + "/target", bed);
    rig.document.setAttribute ("/godot/cue/" + fade + "/level", "-18");

    const auto target = rig.document.createCue (rig.listId, 2, "memo", "Here").id;

    const auto plan = rig.solve (target, -1.0);
    REQUIRE (plan.trims.size() == 1);

    CHECK (plan.trims[0].cue == bed);
    CHECK (plan.trims[0].decibels == doctest::Approx (-12.0));
}

TEST_CASE ("solve: a fade that leaves the level alone trims nothing, read in order or from what happened")
{
    /*  Namespace draft §22.6. Read as a level, a fade that moves only the
        speed is a fade to its `level`'s default, silence, and load-to-time
        would silence its target. Its speed is not solved (EE). */
    SolverRig rig;

    const auto bed = rig.media (rig.listId, 0, "Ambience");

    const auto fade = rig.document.createCue (rig.listId, 1, "fade", "Slower").id;
    rig.document.setAttribute ("/godot/cue/" + fade + "/target", bed);
    rig.document.setAttribute ("/godot/cue/" + fade + "/levelOn", "false");
    rig.document.setAttribute ("/godot/cue/" + fade + "/rateOn", "true");
    rig.document.setAttribute ("/godot/cue/" + fade + "/rate", "0.5");

    const auto target = rig.document.createCue (rig.listId, 2, "memo", "Here").id;

    const std::vector<cue::Step> steps { { 0, bed, 'g' }, { 50, fade, 'g' }, { 100, target, 'g' } };
    const auto fromWhatHappened = [&]
    {
        return cue::solveHistory (rig.document, &rig.durations, nullptr, { rig.listId, target, 0.0 }, steps);
    };

    CHECK (rig.solve (target, -1.0).trims.empty());

    const auto history = fromWhatHappened();
    CHECK (history.how == "history");
    CHECK (history.trims.empty());

    //  The same fade with its level switch on trims as it always did.
    rig.document.setAttribute ("/godot/cue/" + fade + "/levelOn", "true");
    CHECK (rig.solve (target, -1.0).trims.size() == 1u);
    CHECK (fromWhatHappened().trims.size() == 1u);
}

TEST_CASE ("solve: the target's own groups come with it")
{
    /*  A member sounds as part of its scene, so the plan has to say the scene
        is running too - that is what a run tree is, and what a load-to-time has
        to build. Outermost first, which is the order a GO would create them in. */
    SolverRig rig;

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    const auto inner = rig.document.createCue (scene, 0, "group", "Inner").id;
    const auto sound = rig.media (inner, 0, "Thunder");

    const auto plan = rig.solve (sound, 1.5);
    REQUIRE (plan.ok);

    REQUIRE (plan.runs.size() == 3);
    CHECK (plan.runs[0].cue == scene);
    CHECK (plan.runs[1].cue == inner);
    CHECK (plan.runs[2].cue == sound);
    CHECK (plan.runs[2].offset == doctest::Approx (1.5));
    CHECK (plan.runs[2].ancestors == std::vector<std::string> { scene, inner });
}

TEST_CASE ("solve: an offset lands in the right range and the right pass")
{
    /*  A cue with ranges is a playlist over one file (§3.24), so where five
        seconds into it lands is arithmetic over the passes in order. */
    SolverRig rig;

    const auto cueId = rig.media (rig.listId, 0, "Playlist");

    //  Two seconds, played twice; then three seconds, played once.
    const auto first = rig.document.createRange (cueId, 0.0, 2.0);
    REQUIRE (first.ok);
    rig.document.findById (first.id)
       .setProperty (juce::Identifier ("loops"), 2, nullptr);

    const auto second = rig.document.createRange (cueId, 10.0, 13.0);
    REQUIRE (second.ok);

    const auto at = [&rig, &cueId] (double offset)
    {
        const auto plan = rig.solve (cueId, offset);
        REQUIRE (! plan.runs.empty());
        return plan.runs.back();
    };

    CHECK (at (0.5).range == 0);
    CHECK (at (0.5).pass == 1);
    CHECK (at (0.5).offset == doctest::Approx (0.5));

    CHECK (at (2.5).range == 0);
    CHECK (at (2.5).pass == 2);              // the second pass of the first range
    CHECK (at (2.5).offset == doctest::Approx (0.5));

    CHECK (at (5.0).range == 1);
    CHECK (at (5.0).pass == 1);
    CHECK (at (5.0).offset == doctest::Approx (11.0));
}

TEST_CASE ("solve: a media file with no length says it does not know")
{
    /*  A file that is missing, or in a format this build has no reader for, is
        nought seconds and a confused entry - never a refusal and never a guess.
        The same rule as a missing media file, which has failed the ARM and not
        the load since Phase 2. */
    SolverRig rig;

    const auto cueId = rig.document.createCue (rig.listId, 0, "media", "Nowhere").id;
    rig.document.setAttribute ("/godot/cue/" + cueId + "/file", "absent.wav");

    const auto plan = rig.solve (cueId, 1.0);
    REQUIRE (plan.ok);

    CHECK (rig.confusedAbout (plan, cueId, cue::confusion::unknownLength));
}

TEST_CASE ("solve: a shuffled group with no seed says the order is not in the document")
{
    /*  §3.6: a seed of nought means a fresh order drawn when the run starts and
        written into its log - so a shuffled show is different every night AND
        every night reproduces exactly. What it is NOT is in the document, so a
        solve of a group that ran earlier cannot know which members played. */
    SolverRig rig;

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    rig.document.setAttribute ("/godot/cue/" + scene + "/selection", "shuffle");

    const auto sound = rig.media (scene, 0, "Thunder");

    const auto plan = rig.solve (sound, 0.5);
    REQUIRE (plan.ok);

    CHECK (rig.confusedAbout (plan, scene, cue::confusion::drawnOrder));

    /*  And a seed somebody chose is a decision the document holds, so it is not
        confused about it at all. */
    rig.document.setAttribute ("/godot/cue/" + scene + "/seed", "7");
    CHECK_FALSE (rig.confusedAbout (rig.solve (sound, 0.5), scene,
                                    cue::confusion::drawnOrder));
}

TEST_CASE ("solve: a looping group says nothing tells it which round")
{
    /*  Standby says which member; nothing says which round. It takes the first
        and says so, which is §3.24's rule again in a different clothes. */
    SolverRig rig;

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    rig.document.setAttribute ("/godot/cue/" + scene + "/loops", "0");

    const auto sound = rig.media (scene, 0, "Thunder");

    CHECK (rig.confusedAbout (rig.solve (sound, 0.5), scene, cue::confusion::unknownRound));
}

TEST_CASE ("solve: an aim at nothing is not a plan")
{
    /*  A list that is not there, or a cue that is not in it, answers "no" -
        rather than an empty plan that a caller could mistake for "the show is
        silent and every value is at its default". */
    SolverRig rig;

    const auto cueId = rig.document.createCue (rig.listId, 0, "memo", "Here").id;

    CHECK_FALSE (cue::solve (rig.document, &rig.durations, nullptr,
                             { "ZZ999999", cueId, -1.0 }).ok);
    CHECK_FALSE (rig.solve ("ZZ999999", -1.0).ok);
}

TEST_CASE ("solve: an aim spells the same way it reads")
{
    /*  Both nodes carry `"<cue> <offset>"`, and the offset goes through the
        project's own formatter - a `std::to_string` would put a comma in it
        under `fr_FR` and a client would read three fields where there are two. */
    const cue::ListAim aim { "F7HR8TVD", 1.25 };

    const auto spelt = cue::spellAim (aim);
    CHECK (spelt == "F7HR8TVD 1.25");

    const auto read = cue::readAim (spelt);
    CHECK (read.cue == aim.cue);
    CHECK (read.offset == doctest::Approx (aim.offset));

    /*  Half an aim is not an aim: the difference between -1 and nought is the
        difference between standby on a cue and the cue sounding, so it has to
        be written down. */
    CHECK_FALSE (cue::readAim ("F7HR8TVD").isSet());
    CHECK_FALSE (cue::readAim ("").isSet());
    CHECK_FALSE (cue::readAim (" 1.0").isSet());
}

TEST_CASE ("solve: a media cue at its own speed - its time on the clock, and where its file has got to")
{
    /*  Namespace draft §22.5, decision EE. A second on the clock is the cue's
        speed in seconds of its file, and the planned offset is a place in the
        FILE, which is what the arm reads it as. The four-second tone is two
        at twice the speed and eight at half. */
    SolverRig rig;

    const auto tone = rig.media (rig.listId, 0, "Tone");
    const auto address = "/godot/cue/" + tone + "/";

    SUBCASE ("no ranges: the file is the clock times the speed")
    {
        rig.document.setAttribute (address + "rate", "2");

        const auto plan = rig.solve (tone, 1.0);
        REQUIRE (plan.runs.size() == 1u);
        CHECK (plan.runs[0].offset == doctest::Approx (2.0));
    }

    SUBCASE ("ranges are walked in the file's seconds")
    {
        //  A second looped twice, then a second: at twice the speed, 1.25 s is 2.5 s of passes.
        const auto first = rig.document.createRange (tone, 0.0, 1.0);
        REQUIRE (first.ok);
        REQUIRE (rig.document.setAttribute ("/godot/range/" + first.id + "/loops", "2").ok);
        REQUIRE (rig.document.createRange (tone, 2.0, 3.0).ok);
        rig.document.setAttribute (address + "rate", "2");

        const auto plan = rig.solve (tone, 1.25);
        REQUIRE (plan.runs.size() == 1u);
        CHECK (plan.runs[0].range == 1);
        CHECK (plan.runs[0].pass == 1);
        CHECK (plan.runs[0].offset == doctest::Approx (2.5));
    }

    SUBCASE ("at nought the file never moves, and its length is for ever, not unknown")
    {
        rig.document.setAttribute (address + "rate", "0");

        const auto plan = rig.solve (tone, 5.0);
        REQUIRE (plan.runs.size() == 1u);
        CHECK (plan.runs[0].offset == doctest::Approx (0.0));
        CHECK_FALSE (rig.confusedAbout (plan, tone, cue::confusion::unknownLength));

        //  So a cue after it finds it still going, where it started - nothing about it a guess.
        const auto later = rig.document.createCue (rig.listId, 1, "memo", "Later").id;
        const auto after = rig.solve (later, 0.0);
        const auto found = std::find_if (after.runs.begin(), after.runs.end(),
                                         [&tone] (const cue::PlannedRun& run) { return run.cue == tone; });
        REQUIRE (found != after.runs.end());
        CHECK (found->offset == doctest::Approx (0.0));
        CHECK (after.confused.empty());
    }
}

TEST_CASE ("solve: a jump into a cue that starts into its file lands where the cue has got to in the file")
{
    /*  Found while S.6 put the speed here (2026-09-29): the arm reads a
        planned offset as a place in the file (`requestArmOn`), and a cue with
        no ranges was handed the seconds since it began - so a jump into a cue
        that starts two seconds into its file landed two seconds early. */
    SolverRig rig;

    const auto tone = rig.media (rig.listId, 0, "Tone");
    rig.document.setAttribute ("/godot/cue/" + tone + "/startOffset", "2");

    auto plan = rig.solve (tone, 1.0);
    REQUIRE (plan.runs.size() == 1u);
    CHECK (plan.runs[0].offset == doctest::Approx (3.0));

    //  And at half the speed, a second in is half a second of the file past where it starts.
    rig.document.setAttribute ("/godot/cue/" + tone + "/rate", "0.5");
    plan = rig.solve (tone, 1.0);
    REQUIRE (plan.runs.size() == 1u);
    CHECK (plan.runs[0].offset == doctest::Approx (2.5));
}

TEST_CASE ("solve: a timeline places a member at its own speed, and hears it end when it does")
{
    /*  The walk sizes a member by its speed: the four-second tone at twice the
        speed has ended two seconds into the scene, at half it is still going
        at six. What else is sounding is the same arithmetic as ever. */
    SolverRig rig;

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    rig.document.setAttribute ("/godot/cue/" + scene + "/mode", "timeline");

    const auto fast = rig.media (scene, 0, "Fast");
    const auto aim = rig.media (scene, 1, "Aim");
    rig.document.setAttribute ("/godot/cue/" + aim + "/preWait", "3");

    const auto whenOf = [] (const cue::Plan& plan, const std::string& cueId)
    {
        for (const auto& run : plan.runs)
            if (run.cue == cueId)
                return run;

        return cue::PlannedRun {};
    };

    //  At one, the first member is still going three seconds in, at its third second.
    auto plan = rig.solve (aim, 0.0);
    CHECK (whenOf (plan, fast).when == cue::planned::sounding);
    CHECK (whenOf (plan, fast).offset == doctest::Approx (3.0));

    //  At twice the speed it was over at two.
    rig.document.setAttribute ("/godot/cue/" + fast + "/rate", "2");
    plan = rig.solve (aim, 0.0);
    CHECK (whenOf (plan, fast).when == cue::planned::finished);

    //  At half, three seconds in is a second and a half of the file.
    rig.document.setAttribute ("/godot/cue/" + fast + "/rate", "0.5");
    plan = rig.solve (aim, 0.0);
    CHECK (whenOf (plan, fast).when == cue::planned::sounding);
    CHECK (whenOf (plan, fast).offset == doctest::Approx (1.5));
}

TEST_CASE ("solve: read from what happened, a cue at its own speed is over when its file is")
{
    SolverRig rig;

    const auto tone = rig.media (rig.listId, 0, "Tone");
    const auto later = rig.document.createCue (rig.listId, 1, "memo", "Later").id;

    //  The tone fired three seconds before the aim.
    const std::vector<cue::Step> steps { { 0, tone, 'g' }, { 150, later, 'g' } };

    const auto fromWhatHappened = [&]
    {
        return cue::solveHistory (rig.document, &rig.durations, nullptr, { rig.listId, later, 0.0 }, steps);
    };

    const auto toneIn = [&tone] (const cue::Plan& plan) -> const cue::PlannedRun*
    {
        for (const auto& run : plan.runs)
            if (run.cue == tone)
                return &run;

        return nullptr;
    };

    //  Four seconds at twice the speed were over after two.
    rig.document.setAttribute ("/godot/cue/" + tone + "/rate", "2");
    auto plan = fromWhatHappened();
    REQUIRE (plan.how == "history");
    CHECK (toneIn (plan) == nullptr);

    //  At half the speed it has eight, and is a second and a half into its file.
    rig.document.setAttribute ("/godot/cue/" + tone + "/rate", "0.5");
    plan = fromWhatHappened();
    REQUIRE (toneIn (plan) != nullptr);
    CHECK (toneIn (plan)->offset == doctest::Approx (1.5));

    //  At nought it sounds for ever, at its start, and nothing about it is a guess.
    rig.document.setAttribute ("/godot/cue/" + tone + "/rate", "0");
    plan = fromWhatHappened();
    REQUIRE (toneIn (plan) != nullptr);
    CHECK (toneIn (plan)->offset == doctest::Approx (0.0));
    CHECK_FALSE (rig.confusedAbout (plan, tone, cue::confusion::unknownLength));
}

TEST_CASE ("solve: inside a timeline group, what else is sounding is arithmetic")
{
    /*  THE ONE PLACE WHERE "EVERYTHING BEFORE THE TARGET IS OVER" IS FALSE, and
        it is false because there was no GO in between to make it true. A
        timeline group schedules its members at entry, each at its own offset
        (PRD 3.6), so the document knows exactly what else is going when one of
        them is `offset` seconds in.

        A load-to-time into the middle of a scene depends on this entirely:
        without it the jump would land the cue somebody asked for and silence
        everything it was playing against. */
    SolverRig rig;

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    rig.document.setAttribute ("/godot/cue/" + scene + "/mode", "timeline");

    //  Three four-second members, at nought, two and ten seconds in.
    const auto early = rig.media (scene, 0, "One");
    const auto middle = rig.media (scene, 1, "Two");
    const auto late = rig.media (scene, 2, "Three");

    rig.document.setAttribute ("/godot/cue/" + middle + "/preWait", "2");
    rig.document.setAttribute ("/godot/cue/" + late + "/preWait", "10");

    const auto sounding = [] (const cue::Plan& plan)
    {
        std::vector<std::string> out;

        for (const auto& run : plan.runs)
            if (! run.ancestors.empty() && run.when == cue::planned::sounding)
                out.push_back (run.cue);

        std::sort (out.begin(), out.end());
        return out;
    };

    /*  And the whole chain, whatever each member is doing, because a jump has
        to build all of it. */
    const auto planFor = [] (const cue::Plan& plan, const std::string& cueId)
    {
        for (const auto& run : plan.runs)
            if (run.cue == cueId)
                return run.when;

        return std::string {};
    };

    /*  ONE SECOND INTO THE SECOND MEMBER IS THREE INTO THE SCENE: the first is
        still going - it ends at four - and the third has not started. */
    auto expected = std::vector<std::string> { early, middle };
    std::sort (expected.begin(), expected.end());
    CHECK (sounding (rig.solve (middle, 1.0)) == expected);

    /*  Three seconds in is five into the scene, and the first has ended: only
        the second is left. */
    CHECK (sounding (rig.solve (middle, 3.0)) == std::vector<std::string> { middle });

    /*  And the offset a member gets is where IT has got to, not where the aim
        is: the first member is three seconds into its own file when the second
        is one second into its. */
    const auto plan = rig.solve (middle, 1.0);

    for (const auto& run : plan.runs)
        if (run.cue == early)
            CHECK (run.offset == doctest::Approx (3.0));

    /*  AND THE WHOLE CHAIN IS IN THE PLAN, not only the noisy part: the third
        member has not started and the scheduler that takes this tree over will
        look for it. A member that is missing is a member the group spawns a
        second time. */
    CHECK (planFor (plan, late) == cue::planned::due);

    const auto later = rig.solve (middle, 3.0);
    CHECK (planFor (later, early) == cue::planned::finished);
    CHECK (planFor (later, late) == cue::planned::due);

    for (const auto& run : later.runs)
        if (run.cue == late)
            CHECK (run.startsIn == doctest::Approx (5.0));   // ten seconds in, from five
}

//==============================================================================
TEST_CASE ("M20: what a solve costs, over a show nobody wants to find out about on the night")
{
    /*  MEASUREMENT M20 (§13.14). A solve sits behind a dragged finger - the
        live answer of §3.17's dual-touch gesture - so it has to fit inside a
        tick with room. Reported and not gated: a wall-clock threshold on a
        shared CI runner is a flaky test that teaches people to re-run the
        suite, and what this is for is that a client dragging an aim knows what
        it is asking for. */
    SolverRig rig;

    constexpr int cues = 500;

    auto list = rig.document.findById (rig.listId);
    REQUIRE (list.isValid());

    /*  Built straight into the tree, for the reason M18's show is: every write
        door finds its parent with `findById`, which is a walk of the whole
        show, so five hundred cues through the door measures the door. */
    for (int n = 0; n < cues; ++n)
    {
        juce::ValueTree cue { n % 3 == 0 ? "Osc" : "Media" };
        cue.setProperty (juce::Identifier ("id"),
                         juce::String ("SA" + std::to_string (100000 + n)), nullptr);

        if (n % 3 == 0)
        {
            cue.setProperty (juce::Identifier ("address"),
                             juce::String ("/desk/" + std::to_string (n % 40)), nullptr);
            cue.setProperty (juce::Identifier ("value"), "f:0.5", nullptr);
        }
        else
        {
            cue.setProperty (juce::Identifier ("file"), "tone.wav", nullptr);
        }

        list.addChild (cue, -1, nullptr);
    }

    const auto target = "SA" + std::to_string (100000 + cues - 1);

    /*  Warm, then measured: what is wanted is the cost of a drag, and a drag is
        the second solve onwards. */
    rig.solve (target, -1.0);

    constexpr int solves = 20;
    const auto before = juce::Time::getMillisecondCounterHiRes();

    for (int n = 0; n < solves; ++n)
        rig.solve (target, -1.0);

    const auto each = (juce::Time::getMillisecondCounterHiRes() - before) / solves;

    const auto plan = rig.solve (target, -1.0);
    CHECK (plan.ok);

    MESSAGE ("M20  " << cues << " cues: " << each << " ms per solve in a DEBUG build with"
                " iterator debugging on, which is where every number in this suite is taken and"
                " is roughly an order of magnitude above the shipped one; "
             << plan.values.size() << " distinct addresses out of " << (cues / 3 + 1)
             << " network cues, " << plan.runs.size() << " runs, "
             << plan.confused.size() << " confused entries. The node is capped at 5 Hz and a"
                " drag re-solves at the drag's own rate, so what this has to fit inside is a"
                " gesture rather than a tick");
}

//==============================================================================
/*  AN OSC CUE OF SEVERAL MESSAGES (namespace draft 45) places every one of
    them: a jump past it means each address it writes holds what it wrote, the
    later writer of any one address still winning. */
TEST_CASE ("solve: every message of an OSC cue is placed, the last writer of each address winning")
{
    SolverRig rig;

    const auto both = rig.osc (0, "/desk/fader", "f:0.2");
    REQUIRE (rig.document.createMessage (both, "/desk/scene", "i:3").ok);
    REQUIRE (rig.document.createMessage (both, "/desk/xyz", "f:1 f:2 f:3").ok);

    const auto later = rig.osc (1, "/desk/scene", "i:5");
    const auto target = rig.document.createCue (rig.listId, 2, "memo", "Here").id;

    const auto plan = rig.solve (target, -1.0);
    REQUIRE (plan.ok);

    const auto* fader = rig.valueAt (plan, "/desk/fader");
    REQUIRE (fader != nullptr);
    CHECK (fader->writer == both);

    const auto* xyz = rig.valueAt (plan, "/desk/xyz");
    REQUIRE (xyz != nullptr);
    CHECK (xyz->value == osc::Values { osc::Value::float32 (1.0f), osc::Value::float32 (2.0f),
                                       osc::Value::float32 (3.0f) });

    const auto* scene = rig.valueAt (plan, "/desk/scene");
    REQUIRE (scene != nullptr);
    CHECK (scene->value == osc::Values { osc::Value::int32 (5) });
    CHECK (scene->writer == later);
}

//==============================================================================
/*  A CURVE CUE IS PLANNED AT ITS CURVES' END (namespace draft 45, O.4): what it
    holds once it is over. One that loops is never over, and the value its curve
    moves is planned at nothing. */
TEST_CASE ("solve: an OSC cue's curve is placed at its end, and a looping one is not placed")
{
    SolverRig rig;

    const auto ramp = rig.osc (0, "/desk/fader", "f:0");
    const auto made = rig.document.createCurve (ramp, 0);
    REQUIRE (made.ok);
    REQUIRE (rig.document.setAttribute ("/godot/curve/" + made.id + "/points", "0 0 2 0.6").ok);

    const auto circle = rig.osc (1, "/desk/pan", "f:0");
    const auto round = rig.document.createCurve (circle, 0);
    REQUIRE (round.ok);
    REQUIRE (rig.document.setAttribute ("/godot/curve/" + round.id + "/points", "0 -1 1 1").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + circle + "/loop", "true").ok);

    const auto target = rig.document.createCue (rig.listId, 2, "memo", "Here").id;
    const auto plan = rig.solve (target, -1.0);
    REQUIRE (plan.ok);

    const auto* fader = rig.valueAt (plan, "/desk/fader");
    REQUIRE (fader != nullptr);
    CHECK (fader->value == osc::Values { osc::Value::float32 (0.6f) });

    CHECK (rig.valueAt (plan, "/desk/pan") == nullptr);
}

//==============================================================================
TEST_CASE ("solve: a timecode cue in a timeline is planned that far past its start, and one whose length has run is over")
{
    /*  A CODE IS PLANNED WHERE A SOUND IS (namespace draft §59, TC.7): the
        scene's second less where it starts, so a load to time starts it at its
        `from` plus that. One that runs until it is stopped has one end and is
        placed all the same; one whose length the second has passed is over; one
        still to come is due. */
    SolverRig rig;
    rig.durations["long.wav"] = 60.0;

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    rig.document.setAttribute ("/godot/cue/" + scene + "/mode", "timeline");

    const auto song = rig.document.createCue (scene, 0, "media", "Song").id;
    rig.document.setAttribute ("/godot/cue/" + song + "/file", "long.wav");

    const auto make = [&rig, &scene] (int index, const std::string& length, const std::string& preWait)
    {
        doc::ShowDocument::Attributes born { { "format", "ltc" } };

        if (! length.empty())
            born.emplace_back ("length", length);

        const auto made = rig.document.createCue (scene, index, "timecode", {}, {}, born);
        REQUIRE (made.ok);

        if (! preWait.empty())
            REQUIRE (rig.document.setAttribute ("/godot/cue/" + made.id + "/preWait", preWait).ok);

        return made.id;
    };

    const auto endless = make (1, {}, {});
    const auto brief = make (2, "10", {});
    const auto longer = make (3, "30", {});
    const auto late = make (4, {}, "20");
    const auto delayed = make (5, {}, "5");

    const auto rowOf = [] (const cue::Plan& plan, const std::string& cueId) -> const cue::PlannedRun*
    {
        for (const auto& run : plan.runs)
            if (run.cue == cueId)
                return &run;

        return nullptr;
    };

    const auto plan = rig.solve (scene, 12.0);
    REQUIRE (plan.ok);

    for (const auto& [cueId, when, offset] : { std::tuple { song, cue::planned::sounding, 12.0 },
                                               std::tuple { endless, cue::planned::sounding, 12.0 },
                                               std::tuple { brief, cue::planned::finished, 0.0 },
                                               std::tuple { longer, cue::planned::sounding, 12.0 },
                                               std::tuple { delayed, cue::planned::sounding, 7.0 } })
    {
        INFO ("cue " << cueId);
        const auto* row = rowOf (plan, cueId);
        REQUIRE (row != nullptr);
        CHECK (row->when == when);
        CHECK (row->ancestors == std::vector<std::string> { scene });

        if (std::string (when) == cue::planned::sounding)
            CHECK (row->offset == doctest::Approx (offset));
    }

    //  Twenty seconds in, eight from now.
    const auto* due = rowOf (plan, late);
    REQUIRE (due != nullptr);
    CHECK (due->when == cue::planned::due);
    CHECK (due->startsIn == doctest::Approx (8.0));

    //  Nothing guessed: every one of them has a place the document says.
    CHECK (plan.confused.empty());

    //  AIMED AT A CODE THAT RUNS UNTIL STOPPED, three seconds into it: its scene
    //  read at its own second plus three, the code itself three past its start.
    const auto atCode = rig.solve (delayed, 3.0);
    REQUIRE (rowOf (atCode, delayed) != nullptr);
    CHECK (rowOf (atCode, delayed)->offset == doctest::Approx (3.0));
    REQUIRE (rowOf (atCode, song) != nullptr);
    CHECK (rowOf (atCode, song)->offset == doctest::Approx (8.0));
    REQUIRE (rowOf (atCode, endless) != nullptr);
    CHECK (rowOf (atCode, endless)->offset == doctest::Approx (8.0));

    //  AND AIMED PAST ITS OWN LENGTH, a code is over.
    const auto pastIt = rig.solve (brief, 11.0);
    REQUIRE (rowOf (pastIt, brief) != nullptr);
    CHECK (rowOf (pastIt, brief)->when == cue::planned::finished);
}

TEST_CASE ("solve: a timecode cue that runs until stopped, fired at an earlier step, is still going and says it does not know where")
{
    SolverRig rig;

    const auto made = rig.document.createCue (rig.listId, 0, "timecode", {}, {},
                                              doc::ShowDocument::Attributes { { "format", "mtc" } });
    REQUIRE (made.ok);

    const auto timed = rig.document.createCue (rig.listId, 1, "timecode", {}, {},
                                               doc::ShowDocument::Attributes { { "format", "ltc" }, { "length", "5" } });
    REQUIRE (timed.ok);

    const auto later = rig.osc (2, "/later", "1");

    const auto plan = rig.solve (later, 0.0);

    const auto* row = static_cast<const cue::PlannedRun*> (nullptr);

    for (const auto& run : plan.runs)
    {
        if (run.cue == made.id)
            row = &run;

        //  One with a length, fired before a manual step, is over by then.
        CHECK (run.cue != timed.id);
    }

    REQUIRE (row != nullptr);
    CHECK (row->when == cue::planned::sounding);
    CHECK (row->offset == doctest::Approx (0.0));
    CHECK (rig.confusedAbout (plan, made.id, cue::confusion::endlessCode));
}

TEST_CASE ("solve: a timecode cue in the persistent section is never planned")
{
    /*  AHT: a code re-asserted at every step would fight the takeover (AHC) -
        it is ignored there, and the show says so (TC.1's warning). */
    SolverRig rig;

    const auto section = rig.document.createPersistent (rig.listId);
    REQUIRE (section.ok);

    const auto code = rig.document.createCue (section.id, 0, "timecode", {}, {},
                                              doc::ShowDocument::Attributes { { "format", "ltc" } });
    REQUIRE (code.ok);

    const auto bed = rig.media (section.id, 1, "Bed");
    const auto memo = rig.osc (0, "/x", "1");

    const auto plan = cue::solvePersistent (rig.document, &rig.durations, nullptr, rig.listId, memo);

    CHECK (std::none_of (plan.runs.begin(), plan.runs.end(),
                         [&code] (const cue::PlannedRun& run) { return run.cue == code.id; }));
    CHECK (std::any_of (plan.runs.begin(), plan.runs.end(),
                        [&bed] (const cue::PlannedRun& run) { return run.cue == bed; }));
}

//==============================================================================
TEST_CASE ("solve: a time group is never a timed chain, never landed in, never over - and the persistent pass plans it")
{
    /*  A TIME GROUP (namespace draft §60, TG.2): its code starts each member,
        so nothing inside it has a time the document knows, the pointer never
        lands on a member, and armed it runs until it is stopped. Its `advance`
        reads `manual`, so by the old compares it was a manual sequence; made
        `auto`, it was a chain the walk timed member after member. */
    SolverRig rig;

    const auto group = rig.document.createCue (rig.listId, 0, "group", "Clock", {},
                                               { { "mode", "time" }, { "timeSource", "clock" } }).id;
    REQUIRE (! group.empty());
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + group + "/advance", "auto").ok);

    const auto first = rig.media (group, 0, "Rain");
    const auto second = rig.media (group, 1, "Bells");
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + first + "/at", "20:00:00").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + second + "/at", "20:00:10").ok);

    const auto after = rig.osc (1, "/after", "1");

    const auto node = rig.document.findById (group);
    CHECK_FALSE (cue::roundSolvable (node));
    CHECK_FALSE (cue::walkTimes (node));

    const cue::Reader read;
    cue::Walk walk { read, &rig.durations };
    walk.visitList (rig.document.findById (rig.listId));

    for (const auto& entry : walk.placed)
    {
        if (entry.id != first && entry.id != second)
            continue;

        INFO ("member " << entry.id);
        CHECK_FALSE (entry.timed);
        CHECK (entry.chain.empty());
        CHECK_FALSE (entry.mayLandHere);
    }

    //  Armed, it never ends by itself: still going at a later step, its extent never closed.
    CHECK (walk.unbounded[group]);
    REQUIRE (walk.extents.count (group) == 1u);
    CHECK_FALSE (walk.extents[group].endsOnItsOwn);

    //  In a persistent section it is planned, as a bed is; any other group is not.
    const auto section = rig.document.createPersistent (rig.listId);
    REQUIRE (section.ok);

    const auto kept = rig.document.createCue (section.id, 0, "group", "Always", {}, { { "mode", "time" } }).id;
    const auto scene = rig.document.createCue (section.id, 1, "group", "Scene", {}, { { "mode", "timeline" } }).id;
    REQUIRE (! kept.empty());
    REQUIRE (! scene.empty());

    const auto pass = cue::solvePersistent (rig.document, &rig.durations, nullptr, rig.listId, after);
    const auto keptRow = std::find_if (pass.runs.begin(), pass.runs.end(),
                                       [&kept] (const cue::PlannedRun& run) { return run.cue == kept; });
    REQUIRE (keptRow != pass.runs.end());
    CHECK (keptRow->when == cue::planned::sounding);
    CHECK (std::none_of (pass.runs.begin(), pass.runs.end(),
                         [&scene] (const cue::PlannedRun& run) { return run.cue == scene; }));

    //  And a stop before the pointer naming it suspends it, as it suspends a bed.
    const auto stop = rig.document.createCue (rig.listId, 1, "transport", "Stop", {}, { { "target", kept } }).id;
    REQUIRE (! stop.empty());

    const auto stopped = cue::solvePersistent (rig.document, &rig.durations, nullptr, rig.listId, after);
    CHECK (std::none_of (stopped.runs.begin(), stopped.runs.end(),
                         [&kept] (const cue::PlannedRun& run) { return run.cue == kept; }));
}

TEST_CASE ("solve: a sound held back is its delay behind, or still inside it, and the next member follows its later end (namespace draft 70)")
{
    SolverRig rig;

    const auto made = rig.document.createCue (rig.listId, 0, "group", "Chain", {}, { { "advance", "auto" } });
    REQUIRE (made.ok);

    const auto first = rig.media (made.id, 0, "First");
    const auto second = rig.media (made.id, 1, "Second");
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + first + "/delay", "sound").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + first + "/delayBy", "500").ok);

    const auto plannedOf = [] (const cue::Plan& plan, const std::string& cueId) -> cue::PlannedRun
    {
        for (const auto& run : plan.runs)
            if (run.cue == cueId)
                return run;

        FAIL ("not planned: " << cueId);
        return {};
    };

    //  A second and a half after it was fired: a second into its file.
    const auto sounding = rig.solve (made.id, 1.5);
    REQUIRE (sounding.ok);
    CHECK (plannedOf (sounding, first).offset == doctest::Approx (1.0));
    CHECK (plannedOf (sounding, first).heldFor == doctest::Approx (0.0));

    //  A fifth of a second after: still held back, three tenths to go, from its top.
    const auto inside = rig.solve (made.id, 0.2);
    REQUIRE (inside.ok);
    CHECK (plannedOf (inside, first).offset == doctest::Approx (0.0));
    CHECK (plannedOf (inside, first).heldFor == doctest::Approx (0.3));

    /*  FOUR SECONDS OF FILE AND HALF A SECOND HELD BACK: the first ends at four
        and a half (AOP), so at four and a quarter it is still playing and the
        second is a quarter of a second away. */
    const auto late = rig.solve (made.id, 4.25);
    REQUIRE (late.ok);
    CHECK (plannedOf (late, first).offset == doctest::Approx (3.75));
    CHECK (plannedOf (late, second).when == cue::planned::due);
    CHECK (plannedOf (late, second).startsIn == doctest::Approx (0.25));

    //  The second is not held back: past its start, it is where it is.
    const auto after = rig.solve (made.id, 5.5);
    REQUIRE (after.ok);
    CHECK (plannedOf (after, second).offset == doctest::Approx (1.0));
    CHECK (plannedOf (after, second).heldFor == doctest::Approx (0.0));
}

TEST_CASE ("solve: inside an automatic Crossfade both members are sounding, each where it is (namespace draft 69)")
{
    SolverRig rig;

    const auto made = rig.document.createCue (rig.listId, 0, "group", "Chain", {}, { { "advance", "auto" } });
    REQUIRE (made.ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + made.id + "/join", "crossfade").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + made.id + "/joinLength", "1").ok);

    const auto first = rig.media (made.id, 0, "First");
    const auto second = rig.media (made.id, 1, "Second");
    const auto third = rig.media (made.id, 2, "Third");

    //  Four seconds each, crossing for one: the second starts at three, the third at six.
    const auto plan = rig.solve (made.id, 3.5);
    REQUIRE (plan.ok);

    const auto plannedOf = [&plan] (const std::string& cueId) -> const cue::PlannedRun*
    {
        for (const auto& run : plan.runs)
            if (run.cue == cueId)
                return &run;

        return nullptr;
    };

    REQUIRE (plannedOf (first) != nullptr);
    REQUIRE (plannedOf (second) != nullptr);
    CHECK (plannedOf (first)->offset == doctest::Approx (3.5));
    CHECK (plannedOf (second)->offset == doctest::Approx (0.5));

    //  And the third began at six: at nine and a half it is three and a half in, alone.
    const auto later = rig.solve (made.id, 9.5);
    REQUIRE (later.ok);

    const cue::PlannedRun* thirdRun = nullptr;

    for (const auto& run : later.runs)
        if (run.cue == third)
            thirdRun = &run;

    REQUIRE (thirdRun != nullptr);
    CHECK (thirdRun->offset == doctest::Approx (3.5));
}

//==============================================================================
/*  NAMESPACE DRAFT §115 (the author, 2026-10-25): a load to time says what the
    scene's messages had said by the second. The value half used to read the
    rows, which inside a timed chain is the wrong clock: a member listed before
    the target may be due after the instant, one listed after it may have
    spoken before - and aimed at the scene itself, every member's row is after
    the scene's, so nothing of it was sent at all. Each case here was written
    first and failed on fdeaad13. */
namespace
{
    /*  A timeline scene with a long sound and three messages at their seconds,
        WRITTEN OUT OF TIME ORDER so a reading by row and a reading by time
        disagree: the latest message first, the sound, then two on one address. */
    struct SceneRig : SolverRig
    {
        SceneRig()
        {
            durations["long.wav"] = 60.0;

            scene = document.createCue (listId, 0, "group", "Song").id;
            document.setAttribute ("/godot/cue/" + scene + "/mode", "timeline");

            late = messageIn (scene, 0, "/lx/b", "i:2", "12");
            sound = document.createCue (scene, 1, "media", "Song").id;
            document.setAttribute ("/godot/cue/" + sound + "/file", "long.wav");
            early = messageIn (scene, 2, "/lx/a", "i:1", "2");
            middle = messageIn (scene, 3, "/lx/a", "i:3", "6");

            after = document.createCue (listId, 1, "memo", "After").id;
        }

        std::string messageIn (const std::string& parent, int index, const std::string& address,
                               const std::string& atom, const char* preWait)
        {
            const auto id = document.createCue (parent, index, "osc", "Desk").id;
            document.setAttribute ("/godot/cue/" + id + "/address", address);
            document.setAttribute ("/godot/cue/" + id + "/value", atom);
            document.setAttribute ("/godot/cue/" + id + "/preWait", preWait);
            return id;
        }

        std::string midiIn (const std::string& parent, int index, const std::string& port, const char* type,
                            const char* data1, const char* data2, const char* preWait)
        {
            const auto id = document.createCue (parent, index, "midi", "Desk").id;
            document.setAttribute ("/godot/cue/" + id + "/port", port);
            document.setAttribute ("/godot/cue/" + id + "/type", type);
            document.setAttribute ("/godot/cue/" + id + "/data1", data1);
            document.setAttribute ("/godot/cue/" + id + "/data2", data2);
            document.setAttribute ("/godot/cue/" + id + "/preWait", preWait);
            return id;
        }

        const cue::PlannedRun* runOf (const cue::Plan& plan, const std::string& cueId)
        {
            for (const auto& run : plan.runs)
                if (run.cue == cueId)
                    return &run;

            return nullptr;
        }

        std::string scene, sound, early, middle, late, after;
    };

    int intOf (const cue::PlannedValue& value)
    {
        REQUIRE (value.value.size() == 1u);
        return value.value.front().getInt32();
    }
}

TEST_CASE ("solve: a scene's messages are read at the second, not by row (namespace draft 115)")
{
    SceneRig rig;

    SUBCASE ("aimed at the scene, eight seconds in: the two that had spoken, the later winning")
    {
        const auto plan = rig.solve (rig.scene, 8.0);
        REQUIRE (plan.ok);

        const auto* a = rig.valueAt (plan, "/lx/a");
        REQUIRE (a != nullptr);
        CHECK (intOf (*a) == 3);
        CHECK (a->writer == rig.middle);
        CHECK_FALSE (a->live);

        //  The one due at twelve has not spoken, whatever its row says.
        CHECK (rig.valueAt (plan, "/lx/b") == nullptr);
        REQUIRE (rig.runOf (plan, rig.late) != nullptr);
        CHECK (rig.runOf (plan, rig.late)->when == cue::planned::due);
    }

    SUBCASE ("aimed at the scene, four seconds in: only the first had spoken")
    {
        const auto plan = rig.solve (rig.scene, 4.0);
        const auto* a = rig.valueAt (plan, "/lx/a");
        REQUIRE (a != nullptr);
        CHECK (intOf (*a) == 1);
        CHECK (a->writer == rig.early);
    }

    SUBCASE ("aimed at the sound inside it, the same clock")
    {
        const auto plan = rig.solve (rig.sound, 8.0);
        const auto* a = rig.valueAt (plan, "/lx/a");
        REQUIRE (a != nullptr);
        CHECK (intOf (*a) == 3);
        CHECK (rig.valueAt (plan, "/lx/b") == nullptr);

        const auto before = rig.solve (rig.sound, 1.0);
        CHECK (rig.valueAt (before, "/lx/a") == nullptr);
    }

    SUBCASE ("past the whole scene, by row: every message at its end state, the last row winning")
    {
        const auto plan = rig.solve (rig.after, -1.0);
        const auto* a = rig.valueAt (plan, "/lx/a");
        REQUIRE (a != nullptr);
        CHECK (intOf (*a) == 3);
        REQUIRE (rig.valueAt (plan, "/lx/b") != nullptr);
        CHECK (intOf (*rig.valueAt (plan, "/lx/b")) == 2);
    }

    SUBCASE ("read from what happened: the scene fired at a step, its members by the same clock")
    {
        std::vector<cue::Step> steps { { 1000, rig.scene, 'g', 1 } };
        const auto plan = cue::solveHistory (rig.document, &rig.durations, nullptr,
                                             { rig.listId, rig.scene, 8.0 }, steps);
        REQUIRE (plan.ok);
        CHECK (plan.how == "history");

        const auto* a = rig.valueAt (plan, "/lx/a");
        REQUIRE (a != nullptr);
        CHECK (intOf (*a) == 3);
        CHECK (rig.valueAt (plan, "/lx/b") == nullptr);
    }
}

TEST_CASE ("solve: a MIDI cue before the place is state a jump re-sends, and a note is not (namespace draft 115)")
{
    SceneRig rig;
    const auto port = rig.document.createPort ("Desk");
    REQUIRE (port.ok);

    SUBCASE ("by row, before the target: a control change is planned, a note is said")
    {
        const auto control = rig.midiIn (rig.listId, 0, port.id, "controlChange", "7", "100", "0");
        const auto note = rig.midiIn (rig.listId, 1, port.id, "noteOn", "60", "127", "0");
        const auto target = rig.document.createCue (rig.listId, 2, "memo", "Here").id;

        const auto plan = rig.solve (target, -1.0);
        REQUIRE (plan.ok);
        REQUIRE (plan.midi.size() == 1u);
        CHECK (plan.midi[0].port == port.id);
        CHECK (plan.midi[0].spec.type == "controlChange");
        CHECK (plan.midi[0].spec.channel == 1);
        CHECK (plan.midi[0].spec.data1 == 7);
        CHECK (plan.midi[0].spec.data2 == 100);
        CHECK (plan.midi[0].writer == control);
        CHECK (rig.confusedAbout (plan, note, cue::confusion::eventKind));
        CHECK (plan.toJson().find ("\"midi\": [{\"port\": ") != std::string::npos);
    }

    SUBCASE ("inside the scene, by time: the later of two on one controller wins, the one still to come is silent")
    {
        rig.midiIn (rig.scene, 4, port.id, "controlChange", "7", "100", "2");
        const auto later = rig.midiIn (rig.scene, 5, port.id, "controlChange", "7", "50", "6");
        rig.midiIn (rig.scene, 6, port.id, "controlChange", "7", "10", "20");

        const auto at8 = rig.solve (rig.scene, 8.0);
        REQUIRE (at8.midi.size() == 1u);
        CHECK (at8.midi[0].spec.data2 == 50);
        CHECK (at8.midi[0].writer == later);

        const auto at4 = rig.solve (rig.scene, 4.0);
        REQUIRE (at4.midi.size() == 1u);
        CHECK (at4.midi[0].spec.data2 == 100);

        const auto at1 = rig.solve (rig.scene, 1.0);
        CHECK (at1.midi.empty());
    }

    SUBCASE ("a MIDI fade the instant lands inside is where the fade would be, and goes on from there")
    {
        const auto fade = rig.midiIn (rig.scene, 4, port.id, "controlChange", "7", "0", "0");
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade + "/fadeTo", "100").ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade + "/fadeTime", "10").ok);

        const auto inside = rig.solve (rig.scene, 5.0);
        REQUIRE (inside.midi.size() == 1u);
        CHECK (inside.midi[0].spec.data2 == 50);
        CHECK (inside.midi[0].live);
        REQUIRE (rig.runOf (inside, fade) != nullptr);
        CHECK (rig.runOf (inside, fade)->when == cue::planned::sounding);
        CHECK (rig.runOf (inside, fade)->offset == doctest::Approx (5.0));

        const auto past = rig.solve (rig.scene, 12.0);
        REQUIRE (past.midi.size() == 1u);
        CHECK (past.midi[0].spec.data2 == 100);
        CHECK_FALSE (past.midi[0].live);
        CHECK (rig.runOf (past, fade)->when == cue::planned::finished);
    }
}

TEST_CASE ("solve: a curve the instant lands inside is where the curve would be, and its run goes on from there (namespace draft 115)")
{
    SceneRig rig;

    const auto ramp = rig.messageIn (rig.scene, 4, "/desk/fader", "f:0", "0");
    const auto made = rig.document.createCurve (ramp, 0);
    REQUIRE (made.ok);
    REQUIRE (rig.document.setAttribute ("/godot/curve/" + made.id + "/points", "0 0 2 0.6").ok);

    SUBCASE ("inside: the value there, live, the run sounding at that second")
    {
        const auto plan = rig.solve (rig.scene, 1.0);
        const auto* fader = rig.valueAt (plan, "/desk/fader");
        REQUIRE (fader != nullptr);
        REQUIRE (fader->value.size() == 1u);
        CHECK (fader->value.front().getFloat32() == doctest::Approx (0.3f));
        CHECK (fader->live);

        REQUIRE (rig.runOf (plan, ramp) != nullptr);
        CHECK (rig.runOf (plan, ramp)->when == cue::planned::sounding);
        CHECK (rig.runOf (plan, ramp)->offset == doctest::Approx (1.0));
    }

    SUBCASE ("past its end: its last value, over")
    {
        const auto plan = rig.solve (rig.scene, 3.0);
        const auto* fader = rig.valueAt (plan, "/desk/fader");
        REQUIRE (fader != nullptr);
        CHECK (fader->value.front().getFloat32() == doctest::Approx (0.6f));
        CHECK_FALSE (fader->live);
        CHECK (rig.runOf (plan, ramp)->when == cue::planned::finished);
    }

    SUBCASE ("a looping curve inside its chain is placed round its loop - the moment is timed")
    {
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + ramp + "/loop", "true").ok);

        const auto plan = rig.solve (rig.scene, 3.0);     // one round and a second: half way up again
        const auto* fader = rig.valueAt (plan, "/desk/fader");
        REQUIRE (fader != nullptr);
        CHECK (fader->value.front().getFloat32() == doctest::Approx (0.3f));
        CHECK (fader->live);
        CHECK (rig.runOf (plan, ramp)->when == cue::planned::sounding);
    }
}

TEST_CASE ("solve: a fade inside the chain trims by the part of it that had happened (namespace draft 115)")
{
    SceneRig rig;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.sound + "/level", "-6").ok);

    const auto fade = rig.document.createCue (rig.scene, 4, "fade", "Down").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade + "/target", rig.sound).ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade + "/level", "-18").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade + "/duration", "4").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + fade + "/preWait", "2").ok);

    const auto trimOf = [&rig] (double offset) -> std::optional<double>
    {
        const auto plan = rig.solve (rig.scene, offset);

        for (const auto& trim : plan.trims)
            if (trim.cue == rig.sound)
                return trim.decibels;

        return std::nullopt;
    };

    CHECK_FALSE (trimOf (1.0).has_value());                         // not started
    CHECK (trimOf (4.0).value_or (0.0) == doctest::Approx (-6.0));  // half way
    CHECK (trimOf (8.0).value_or (0.0) == doctest::Approx (-12.0)); // whole
}

/*  A STOP INSIDE THE SCENE AIMED AT IS READ BY ITS SECOND (audit 2026-12-27,
    cue-4), as its messages and its trims are: the rows of a timeline are not in
    the order they happen. */
TEST_CASE ("solve: a stop or a fade-out inside the scene aimed at has happened once its second has come, whichever row it is on (audit 2026-12-27, cue-4)")
{
    for (const auto* kind : { "fade", "stop", "stop that fades" })
    {
        CAPTURE (std::string (kind));
        const auto word = std::string (kind);
        SolverRig rig;
        const auto bed = rig.media (rig.listId, 0, "Bed");
        const auto range = rig.document.createRange (bed, 0.0, 4.0);
        REQUIRE (range.ok);
        REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/loops", "0").ok);

        const auto scene = rig.document.createCue (rig.listId, 1, "group", "Scene").id;
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + scene + "/mode", "timeline").ok);

        const auto end = rig.document.createCue (scene, 0, word == "fade" ? "fade" : "transport", "Bed out").id;
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + end + "/target", bed).ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + end + "/preWait", "20").ok);

        if (word == "fade")
            REQUIRE (rig.document.setAttribute ("/godot/cue/" + end + "/stopWhenDone", "true").ok);

        if (word == "stop that fades")
            REQUIRE (rig.document.setAttribute ("/godot/cue/" + end + "/verb", "fade").ok);

        if (word != "stop")
            REQUIRE (rig.document.setAttribute ("/godot/cue/" + end + "/duration", "5").ok);

        const auto member = rig.media (scene, 1, "Thunder");
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + member + "/preWait", "2").ok);
        rig.durations["tone.wav"] = 60.0;

        const auto bedPlays = [&] (const std::string& aimedAt, double offset)
        {
            const auto plan = rig.solve (aimedAt, offset);
            REQUIRE (plan.ok);
            return std::any_of (plan.runs.begin(), plan.runs.end(), [&bed] (const cue::PlannedRun& run) { return run.cue == bed; });
        };

        //  Three seconds into the scene, and just before it lands; and once it has.
        const auto lands = word == "stop" ? 20.0 : 25.0;

        for (const auto second : { 3.0, lands - 0.5 })
        {
            CAPTURE (second);
            CHECK (bedPlays (member, second - 2.0));
            CHECK (bedPlays (scene, second));
        }

        CHECK_FALSE (bedPlays (member, lands + 1.0 - 2.0));
        CHECK_FALSE (bedPlays (scene, lands + 1.0));

        //  And a scene that is over by the place: what it stopped is stopped.
        const auto later = rig.document.createCue (rig.listId, 2, "memo", "Later").id;
        CHECK_FALSE (bedPlays (later, -1.0));
    }
}

/*  A SCENE INSIDE THE SCENE WITH SOMETHING ENDLESS IN IT (audit 2026-12-27,
    cue-5) starts at a known second and ends at none, as the curve that makes it
    so does; it was left out of the place with everything in it. */
TEST_CASE ("solve: a scene inside the scene, holding a curve or a sound that goes round for ever, is placed with its members (audit 2026-12-27, cue-5)")
{
    for (const auto* endless : { "curve", "sound", "rounds" })
    {
        CAPTURE (std::string (endless));
        const auto word = std::string (endless);
        SolverRig rig;
        rig.durations["tone.wav"] = 60.0;

        const auto outer = rig.document.createCue (rig.listId, 0, "group", "Outer").id;
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + outer + "/mode", "timeline").ok);
        const auto bed = rig.media (outer, 0, "Long");
        const auto inner = rig.document.createCue (outer, 1, "group", "Inner").id;
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + inner + "/mode", "timeline").ok);
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + inner + "/preWait", "1").ok);
        const auto rain = rig.media (inner, 0, "Rain");
        std::string sea;

        if (word == "curve")
        {
            sea = rig.document.createCue (inner, 1, "osc", "Sea").id;
            REQUIRE (rig.document.setAttribute ("/godot/cue/" + sea + "/address", "/desk/pan").ok);
            REQUIRE (rig.document.setAttribute ("/godot/cue/" + sea + "/value", "f:0").ok);
            const auto curve = rig.document.createCurve (sea, 0);
            REQUIRE (curve.ok);
            REQUIRE (rig.document.setAttribute ("/godot/curve/" + curve.id + "/points", "0 -1 2 1").ok);
            REQUIRE (rig.document.setAttribute ("/godot/cue/" + sea + "/loop", "true").ok);
        }
        else if (word == "sound")
        {
            sea = rig.media (inner, 1, "Sea");
            const auto range = rig.document.createRange (sea, 0.0, 4.0);
            REQUIRE (range.ok);
            REQUIRE (rig.document.setAttribute ("/godot/range/" + range.id + "/loops", "0").ok);
        }
        else
            REQUIRE (rig.document.setAttribute ("/godot/cue/" + inner + "/loops", "0").ok);

        const auto after = rig.document.createCue (outer, 2, "memo", "Far").id;
        REQUIRE (rig.document.setAttribute ("/godot/cue/" + after + "/preWait", "40").ok);

        const auto runOf = [] (const std::vector<cue::PlannedRun>& runs, const std::string& id) -> const cue::PlannedRun*
        {
            const cue::PlannedRun* found = nullptr;

            for (const auto& run : runs)
                if (run.cue == id)
                {
                    CHECK (found == nullptr);       // and once
                    found = &run;
                }

            return found;
        };

        const auto check = [&] (const std::vector<cue::PlannedRun>& runs)
        {
            const auto* scene = runOf (runs, inner);
            REQUIRE (scene != nullptr);
            CHECK (scene->when == cue::planned::sounding);
            const auto* sounding = runOf (runs, rain);
            REQUIRE (sounding != nullptr);
            CHECK (sounding->when == cue::planned::sounding);
            CHECK (sounding->offset == doctest::Approx (5.0));
            REQUIRE_FALSE (sounding->ancestors.empty());
            CHECK (sounding->ancestors.back() == inner);
            CHECK (runOf (runs, bed)->offset == doctest::Approx (6.0));

            if (! sea.empty())
            {
                REQUIRE (runOf (runs, sea) != nullptr);
                CHECK (runOf (runs, sea)->when == cue::planned::sounding);
            }
        };

        //  A scrub of the running scene to its sixth second.
        const auto group = rig.document.findById (outer);
        check (cue::solveRound (rig.document, &rig.durations, group, { bed, inner, after }, 6.0).runs);

        //  And a load to time there: aimed at the scene, and at its long sound.
        for (const auto& aimed : { outer, bed })
        {
            CAPTURE (aimed);
            const auto plan = rig.solve (aimed, 6.0);
            REQUIRE (plan.ok);
            check (plan.runs);
        }

        //  Before it is due it waits, whole.
        const auto early = rig.solve (outer, 0.4);
        const auto* waits = runOf (early.runs, inner);
        REQUIRE (waits != nullptr);
        CHECK (waits->when == cue::planned::due);
        CHECK (waits->startsIn == doctest::Approx (0.6));
        CHECK (runOf (early.runs, rain) == nullptr);
    }
}

//==============================================================================
/*  WHAT A SCENE HAS GOING AT A SECOND, WHATEVER IT IS (proofread 2026-12-28,
    01-cues 4, 5, 6, 11, 16, and the second reading of that day). Each case fails
    on the solver before it. */
namespace
{
    struct PlaceRig : SolverRig
    {
        PlaceRig()
        {
            durations["minute.wav"] = 60.0;
            durations["film.mov"] = 40.0;
        }

        void set (const std::string& cueId, const char* row, const std::string& value)
        {
            const auto done = document.setAttribute ("/godot/cue/" + cueId + "/" + row, value);
            INFO (row << " " << value << " " << done.reason);
            REQUIRE (done.ok);
        }

        std::string timeline (const std::string& parent, int index, const char* name)
        {
            const auto id = document.createCue (parent, index, "group", name).id;
            set (id, "mode", "timeline");
            return id;
        }

        /** A cue of any kind, `at` seconds after its scene begins. */
        std::string at (const std::string& parent, int index, const char* kind, const char* name, const char* preWait = "0")
        {
            const auto id = document.createCue (parent, index, kind, name).id;
            REQUIRE_FALSE (id.empty());
            set (id, "preWait", preWait);
            return id;
        }

        std::string sound (const std::string& parent, int index, const char* name, const char* preWait = "0")
        {
            const auto id = at (parent, index, "media", name, preWait);
            set (id, "file", "minute.wav");
            return id;
        }

        /** A sound that goes round for ever. */
        std::string bed (const std::string& parent, int index, const char* name, const char* preWait = "0")
        {
            const auto id = sound (parent, index, name, preWait);
            const auto range = document.createRange (id, 0.0, 4.0);
            REQUIRE (range.ok);
            REQUIRE (document.setAttribute ("/godot/range/" + range.id + "/loops", "0").ok);
            return id;
        }

        /** A stop cue on `target`: hard, or over `seconds`. */
        std::string stopOf (const std::string& parent, int index, const std::string& target, const char* preWait = "0",
                            const char* seconds = "")
        {
            const auto id = at (parent, index, "transport", "Out", preWait);
            set (id, "target", target);

            if (std::string (seconds).size() > 0)
            {
                set (id, "verb", "fade");
                set (id, "duration", seconds);
            }

            return id;
        }

        cue::Plan happened (const std::string& cueId, double offset, const std::vector<cue::Step>& steps)
        {
            const auto plan = cue::solveHistory (document, &durations, nullptr, { listId, cueId, offset }, steps);
            REQUIRE (plan.ok);
            CHECK (plan.how == "history");
            return plan;
        }

        /** What the plan says of a cue, "not there", or "twice". */
        static std::string said (const std::vector<cue::PlannedRun>& runs, const std::string& cueId)
        {
            std::string out = "not there";

            for (const auto& run : runs)
                if (run.cue == cueId)
                    out = out == "not there" ? run.when : "twice";

            return out;
        }

        static double offsetOf (const std::vector<cue::PlannedRun>& runs, const std::string& cueId)
        {
            for (const auto& run : runs)
                if (run.cue == cueId)
                    return run.offset;

            return -100.0;
        }
    };
}

TEST_CASE ("solve: whatever has a start in the scene and no end is in the plan, going once it has begun and due before (proofread 2026-12-28, 01-cues 4, and second reading)")
{
    PlaceRig rig;
    const auto scene = rig.timeline (rig.listId, 0, "Scene");
    const auto song = rig.sound (scene, 0, "Song");

    std::vector<std::string> endless;
    int index = 1;

    endless.push_back (rig.bed (scene, index++, "Sea", "5"));

    for (const auto* kind : { "mic", "video", "script", "process", "radio" })
        endless.push_back (rig.at (scene, index++, kind, kind, "5"));

    const auto unread = rig.sound (scene, index++, "Never measured", "5");
    rig.set (unread, "file", "unread.wav");
    endless.push_back (unread);

    const auto bank = rig.at (scene, index++, "group", "Pads", "5");
    rig.set (bank, "mode", "sampler");
    endless.push_back (bank);

    //  Aimed at the scene, at its song, and at each of them: one clock, eight seconds in.
    std::vector<std::pair<std::string, double>> aims { { scene, 8.0 }, { song, 8.0 } };

    for (const auto& id : endless)
        aims.push_back ({ id, id == bank ? 8.0 : 3.0 });

    for (const auto& [aimed, offset] : aims)
    {
        CAPTURE (aimed);
        const auto plan = rig.solve (aimed, offset);
        REQUIRE (plan.ok);
        CHECK (rig.said (plan.runs, song) == cue::planned::sounding);
        CHECK (rig.offsetOf (plan.runs, song) == doctest::Approx (8.0));
        CHECK (rig.said (plan.runs, scene) == cue::planned::sounding);
        CHECK (rig.offsetOf (plan.runs, scene) == doctest::Approx (8.0));

        for (const auto& id : endless)
        {
            CAPTURE (id);
            CHECK (rig.said (plan.runs, id) == cue::planned::sounding);
        }

        CHECK (rig.offsetOf (plan.runs, unread) == doctest::Approx (3.0));
        CHECK (rig.confusedAbout (plan, unread, cue::confusion::unknownLength));
    }

    const auto early = rig.solve (scene, 2.0);

    for (const auto& id : endless)
    {
        CAPTURE (id);
        CHECK (rig.said (early.runs, id) == cue::planned::due);
    }

    //  And a round, as a scrub of a scene that loops asks it.
    std::vector<std::string> round { song };
    round.insert (round.end(), endless.begin(), endless.end());
    const auto solved = cue::solveRound (rig.document, &rig.durations, rig.document.findById (scene), round, 8.0);

    for (const auto& id : round)
    {
        CAPTURE (id);
        CHECK (rig.said (solved.runs, id) == cue::planned::sounding);
    }
}

TEST_CASE ("solve: a scene inside the scene with something endless in it does not hide what is round it (proofread 2026-12-28, 01-cues 4, and second reading)")
{
    PlaceRig rig;
    const auto outer = rig.timeline (rig.listId, 0, "Outer");
    const auto rain = rig.sound (outer, 0, "Rain");
    const auto inner = rig.timeline (outer, 1, "Inner");
    rig.set (inner, "preWait", "2");
    const auto thunder = rig.sound (inner, 0, "Thunder", "1");
    const auto still = rig.at (inner, 1, "video", "Still");
    const auto late = rig.sound (outer, 2, "Late", "30");

    //  Eight seconds into the outer scene, from each: a scene's seconds count its pre-wait, a sound's do not.
    for (const auto& [aimed, offset] : { std::pair<std::string, double> { outer, 8.0 }, { inner, 8.0 }, { thunder, 5.0 }, { still, 6.0 } })
    {
        CAPTURE (aimed);
        const auto plan = rig.solve (aimed, offset);
        REQUIRE (plan.ok);
        CHECK (rig.said (plan.runs, rain) == cue::planned::sounding);
        CHECK (rig.offsetOf (plan.runs, rain) == doctest::Approx (8.0));
        CHECK (rig.said (plan.runs, thunder) == cue::planned::sounding);
        CHECK (rig.offsetOf (plan.runs, thunder) == doctest::Approx (5.0));
        CHECK (rig.said (plan.runs, still) == cue::planned::sounding);
        CHECK (rig.said (plan.runs, late) == cue::planned::due);

        //  A scene before what is in it, whichever was aimed at: that is the order they are made in.
        std::vector<std::string> scenes;

        for (const auto& run : plan.runs)
            if (run.cue == outer || run.cue == inner)
                scenes.push_back (run.cue);

        CHECK (scenes == std::vector<std::string> { outer, inner });
    }
}

TEST_CASE ("solve: a movie in the scene is at its second, its own sound left to it, and what follows it waits for it alone (second reading 2026-12-28)")
{
    PlaceRig rig;
    const auto chain = rig.document.createCue (rig.listId, 0, "group", "Chain", {}, { { "advance", "auto" } }).id;
    const auto film = rig.at (chain, 0, "video", "Film");
    rig.set (film, "source", "movie");
    rig.set (film, "file", "film.mov");
    rig.set (film, "startOffset", "3");
    const auto own = rig.sound (chain, 1, "Film sound");
    rig.set (own, "lockedTo", film);
    const auto after = rig.sound (chain, 2, "After");

    //  Thirty-seven seconds of it.
    auto plan = rig.solve (chain, 10.0);
    CHECK (rig.said (plan.runs, film) == cue::planned::sounding);
    CHECK (rig.offsetOf (plan.runs, film) == doctest::Approx (13.0));
    CHECK (rig.said (plan.runs, own) == "not there");
    CHECK (rig.said (plan.runs, after) == cue::planned::due);

    plan = rig.solve (chain, 40.0);
    CHECK (rig.said (plan.runs, film) == cue::planned::finished);
    CHECK (rig.said (plan.runs, own) == "not there");
    CHECK (rig.said (plan.runs, after) == cue::planned::sounding);
    CHECK (rig.offsetOf (plan.runs, after) == doctest::Approx (3.0));

    //  Its last frame kept up, it is still there, and nothing follows it.
    rig.set (film, "holdLast", "true");
    plan = rig.solve (chain, 40.0);
    CHECK (rig.said (plan.runs, film) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, after) == "not there");
}

TEST_CASE ("solve: a stop inside a scene with a header, rounds or a shuffle is read by its second, for the bed outside it and for the scene's own (proofread 2026-12-28, 01-cues 5)")
{
    for (const auto* shape : { "as written", "header", "loops", "shuffle" })
    {
        const auto word = std::string (shape);
        CAPTURE (word);
        PlaceRig rig;
        const auto outside = rig.bed (rig.listId, 0, "Outside");
        const auto scene = rig.timeline (rig.listId, 1, "Scene");

        if (word == "header")
        {
            const auto header = rig.document.createRole (scene, "header");
            REQUIRE (header.ok);
            REQUIRE_FALSE (rig.document.createCue (header.id, 0, "memo", "Ready").id.empty());
        }
        else if (word == "loops")
            rig.set (scene, "loops", "2");
        else if (word == "shuffle")
            rig.set (scene, "selection", "shuffle");

        rig.stopOf (scene, 0, outside, "20", "5");
        const auto member = rig.sound (scene, 1, "Thunder", "2");
        const auto own = rig.sound (scene, 2, "Own");
        rig.stopOf (scene, 3, own, "10");
        const auto again = rig.sound (scene, 4, "Later", "12");
        rig.stopOf (scene, 5, again, "4");         // before it has begun: nothing to stop

        for (const auto second : { 5.0, 15.0, 24.5, 26.0 })
        {
            CAPTURE (second);

            for (const auto& [aimed, offset] : { std::pair<std::string, double> { scene, second }, { member, second - 2.0 } })
            {
                CAPTURE (aimed);
                const auto plan = rig.solve (aimed, offset);
                REQUIRE (plan.ok);
                CHECK (rig.said (plan.runs, outside) == (second < 25.0 ? cue::planned::sounding : "not there"));
                CHECK (rig.said (plan.runs, own) == (second < 10.0 ? cue::planned::sounding : cue::planned::finished));
                CHECK (rig.said (plan.runs, again) == (second < 12.0 ? cue::planned::due : cue::planned::sounding));
            }
        }

        //  In its second round it had stopped the bed in the first, and plays its own again.
        if (word == "loops")
        {
            const auto plan = rig.solve (scene, 72.0 + 5.0);
            CHECK (rig.said (plan.runs, outside) == "not there");
            CHECK (rig.said (plan.runs, own) == cue::planned::sounding);
        }
    }
}

TEST_CASE ("solve: a scrub of a scene in its round leaves out what the scene has stopped by then (proofread 2026-12-28, 01-cues 5)")
{
    PlaceRig rig;
    const auto scene = rig.timeline (rig.listId, 0, "Scene");
    rig.set (scene, "loops", "0");
    const auto own = rig.sound (scene, 0, "Own");
    const auto out = rig.stopOf (scene, 1, own, "10");
    const auto group = rig.document.findById (scene);

    CHECK (rig.said (cue::solveRound (rig.document, &rig.durations, group, { own, out }, 5.0).runs, own) == cue::planned::sounding);
    CHECK (rig.said (cue::solveRound (rig.document, &rig.durations, group, { own, out }, 15.0).runs, own) == cue::planned::finished);
}

TEST_CASE ("solve: a scene with a header has said its header, and not what is still to come (proofread 2026-12-28, 01-cues 5)")
{
    PlaceRig rig;
    const auto scene = rig.timeline (rig.listId, 0, "Scene");
    const auto header = rig.document.createRole (scene, "header");
    REQUIRE (header.ok);

    const auto message = [&rig] (const std::string& parent, int index, const char* address, const char* preWait)
    {
        const auto id = rig.at (parent, index, "osc", "Desk", preWait);
        rig.set (id, "address", address);
        rig.set (id, "value", "i:1");
    };

    message (header.id, 0, "/lx/ready", "0");
    message (scene, 0, "/lx/late", "20");
    const auto song = rig.sound (scene, 1, "Song");
    message (scene, 2, "/lx/early", "2");

    for (const auto& aimed : { scene, song })
    {
        CAPTURE (aimed);
        const auto plan = rig.solve (aimed, 10.0);
        CHECK (rig.valueAt (plan, "/lx/ready") != nullptr);
        CHECK (rig.valueAt (plan, "/lx/early") != nullptr);
        CHECK (rig.valueAt (plan, "/lx/late") == nullptr);
    }

    //  In its own pre-wait it has said nothing.
    rig.set (scene, "preWait", "3");
    CHECK (rig.valueAt (rig.solve (scene, 1.0), "/lx/ready") == nullptr);
}

TEST_CASE ("solve: a scene fired tonight has stopped and said what the show says it does, over or not (proofread 2026-12-28, 01-cues 6)")
{
    PlaceRig rig;
    const auto outside = rig.bed (rig.listId, 0, "Outside");
    const auto scene = rig.timeline (rig.listId, 1, "Scene");
    const auto thunder = rig.sound (scene, 0, "Thunder");
    rig.stopOf (scene, 1, outside, "20", "5");
    const auto desk = rig.at (scene, 2, "osc", "Desk", "3");
    rig.set (desk, "address", "/lx/a");
    rig.set (desk, "value", "i:1");
    const auto later = rig.sound (rig.listId, 2, "Later");

    //  The bed, ten seconds on the scene, and ninety after that the sound that follows; fifty ticks a second.
    std::vector<cue::Step> steps { { 1000, outside, 'g', 1 }, { 1500, scene, 'g', 2 }, { 6000, later, 'g', 3 } };

    CHECK (rig.said (rig.happened (scene, 24.0, steps).runs, outside) == cue::planned::sounding);
    CHECK (rig.said (rig.happened (scene, 26.0, steps).runs, outside) == "not there");

    //  Over by then, with all it did done.
    auto plan = rig.happened (later, 1.0, steps);
    CHECK (rig.said (plan.runs, scene) == "not there");
    CHECK (rig.said (plan.runs, thunder) == "not there");
    CHECK (rig.said (plan.runs, outside) == "not there");
    CHECK (rig.valueAt (plan, "/lx/a") != nullptr);

    //  A bed a GO started again after the scene had stopped it plays; one started before is the one it stopped.
    steps.insert (steps.end() - 1, cue::Step { 4000, outside, 'g', 4 });
    CHECK (rig.said (rig.happened (later, 1.0, steps).runs, outside) == cue::planned::sounding);
    steps[2].tick = 1500 + 10 * 50;
    CHECK (rig.said (rig.happened (later, 1.0, steps).runs, outside) == "not there");
}

TEST_CASE ("solve: a cue stopped at a step inside a running scene is over in it, not missing from it (proofread 2026-12-28, 01-cues 6)")
{
    PlaceRig rig;
    const auto scene = rig.timeline (rig.listId, 0, "Scene");
    const auto one = rig.sound (scene, 0, "One");
    const auto two = rig.sound (scene, 1, "Two");
    const auto out = rig.stopOf (rig.listId, 1, one);

    const std::vector<cue::Step> steps { { 1000, scene, 'g', 1 }, { 1250, out, 'g', 2 } };
    const auto plan = rig.happened (scene, 10.0, steps);
    CHECK (rig.said (plan.runs, one) == cue::planned::finished);
    CHECK (rig.said (plan.runs, two) == cue::planned::sounding);

    //  Stopped before the scene is fired again, it is in it.
    const std::vector<cue::Step> twice { { 1000, scene, 'g', 1 }, { 1250, out, 'g', 2 }, { 2000, scene, 'g', 3 } };
    CHECK (rig.said (rig.happened (scene, 10.0, twice).runs, one) == cue::planned::sounding);
}

TEST_CASE ("solve: a stop aimed at has stopped nothing before it, nor before a fade-out lands (proofread 2026-12-28, 01-cues 11)")
{
    PlaceRig rig;
    const auto bed = rig.bed (rig.listId, 0, "Bed");
    const auto out = rig.stopOf (rig.listId, 1, bed, "0", "10");
    const auto cut = rig.stopOf (rig.listId, 2, bed);

    CHECK (rig.said (rig.solve (out, -1.0).runs, bed) == cue::planned::sounding);
    CHECK (rig.said (rig.solve (out, 3.0).runs, bed) == cue::planned::sounding);
    CHECK (rig.said (rig.solve (out, 10.0).runs, bed) == "not there");
    CHECK (rig.said (rig.solve (cut, 0.0).runs, bed) == "not there");

    //  And read from what happened.
    const std::vector<cue::Step> steps { { 1000, bed, 'g', 1 }, { 2000, out, 'g', 2 } };
    CHECK (rig.said (rig.happened (out, 3.0, steps).runs, bed) == cue::planned::sounding);
    CHECK (rig.said (rig.happened (out, 10.0, steps).runs, bed) == "not there");
}

TEST_CASE ("solve: an automatic sequence waits for a stop cue's fade as it does for a fade cue's (proofread 2026-12-28, 01-cues 16)")
{
    PlaceRig rig;
    const auto bed = rig.bed (rig.listId, 0, "Bed");
    const auto chain = rig.document.createCue (rig.listId, 1, "group", "Chain", {}, { { "advance", "auto" } }).id;
    rig.stopOf (chain, 0, bed, "0", "5");
    const auto next = rig.sound (chain, 1, "Next");

    CHECK (rig.said (rig.solve (chain, 3.0).runs, next) == cue::planned::due);
    CHECK (rig.said (rig.solve (chain, 3.0).runs, bed) == cue::planned::sounding);
    CHECK (rig.offsetOf (rig.solve (chain, 6.0).runs, next) == doctest::Approx (1.0));
    CHECK (rig.said (rig.solve (chain, 6.0).runs, bed) == "not there");
}

TEST_CASE ("solve: what an earlier step put up is up, unless it was stopped after, with its act, or gave its place (second reading 2026-12-28)")
{
    PlaceRig rig;
    const auto early = rig.at (rig.listId, 0, "video", "Backdrop");
    rig.stopOf (rig.listId, 1, early);
    const auto backdrop = rig.at (rig.listId, 2, "video", "Backdrop again");
    const auto patch = rig.at (rig.listId, 3, "script", "Watch");
    const auto act = rig.document.createCue (rig.listId, 4, "group", "Act").id;
    const auto bed = rig.bed (act, 0, "Bed");
    const auto reset = rig.stopOf (rig.listId, 5, act);
    const auto joined = rig.document.createCue (rig.listId, 6, "group", "Slides").id;
    rig.set (joined, "join", "crossfade");
    const auto first = rig.at (joined, 0, "video", "First");
    const auto second = rig.at (joined, 1, "video", "Second");
    const auto tempo = rig.at (rig.listId, 7, "transport", "Faster");
    rig.set (tempo, "target", backdrop);
    rig.set (tempo, "verb", "tempo");
    const auto here = rig.document.createCue (rig.listId, 8, "memo", "Here").id;

    const auto plan = rig.solve (here, 0.0);
    CHECK (rig.said (plan.runs, early) == "not there");
    CHECK (rig.said (plan.runs, backdrop) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, patch) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, bed) == "not there");
    CHECK (rig.said (plan.runs, first) == cue::planned::finished);      // over, in the act that has the second up
    CHECK (rig.said (plan.runs, second) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, joined) == cue::planned::sounding);

    //  Before the act was stopped its bed plays; and a stop written before what it names has stopped nothing of it.
    CHECK (rig.said (rig.solve (reset, -1.0).runs, bed) == cue::planned::sounding);

    const auto sooner = rig.stopOf (rig.listId, 0, patch);
    CHECK_FALSE (sooner.empty());
    CHECK (rig.said (rig.solve (here, 0.0).runs, patch) == cue::planned::sounding);

    //  And read from what happened, the picture is up and the slide has given its place.
    const std::vector<cue::Step> steps { { 1000, backdrop, 'g', 1 }, { 1100, first, 'g', 2 }, { 1400, second, 'g', 3 }, { 2000, here, 'g', 4 } };
    const auto history = rig.happened (here, 0.0, steps);
    CHECK (rig.said (history.runs, backdrop) == cue::planned::sounding);
    CHECK (rig.said (history.runs, first) == "not there");
    CHECK (rig.said (history.runs, second) == cue::planned::sounding);
}

/*  THE AUDIT OF 2027-01-02, on what a load puts back: C16, C17, C14, C11, C9. */
TEST_CASE ("solve: what goes on in an earlier scene or act goes on in it, and one that goes round for ever is there (audit 2027-01-02, C16)")
{
    PlaceRig rig;
    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene 1", {}, { { "mode", "timeline" } }).id;
    const auto bed = rig.bed (scene, 0, "Bed");
    const auto sting = rig.sound (scene, 1, "Sting");
    const auto act = rig.document.createCue (rig.listId, 1, "group", "Act").id;
    const auto line = rig.sound (act, 0, "Line");
    const auto air = rig.bed (act, 1, "Air");
    const auto playlist = rig.document.createCue (rig.listId, 2, "group", "Playlist", {}, { { "advance", "auto" }, { "loops", "0" } }).id;
    const auto one = rig.sound (playlist, 0, "One");
    const auto two = rig.sound (playlist, 1, "Two");
    const auto chain = rig.document.createCue (rig.listId, 3, "group", "Chain", {}, { { "advance", "auto" } }).id;
    const auto before = rig.sound (chain, 0, "Before");
    const auto vamp = rig.bed (chain, 1, "Vamp");
    const auto never = rig.sound (chain, 2, "Never");
    const auto song = rig.sound (rig.listId, 4, "Song");
    const auto out = rig.stopOf (rig.listId, 5, scene);
    const auto here = rig.document.createCue (rig.listId, 6, "memo", "Here").id;

    const auto plan = rig.solve (song, 0.0);
    CHECK (rig.said (plan.runs, scene) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, bed) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, sting) == cue::planned::finished);
    CHECK (rig.said (plan.runs, act) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, line) == cue::planned::finished);
    CHECK (rig.said (plan.runs, air) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, playlist) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, one) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, two) == cue::planned::due);
    CHECK (rig.said (plan.runs, before) == cue::planned::finished);
    CHECK (rig.said (plan.runs, vamp) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, never) == "not there");

    for (const auto& run : plan.runs)
    {
        CAPTURE (run.cue);
        CHECK (std::count_if (plan.runs.begin(), plan.runs.end(), [&run] (const cue::PlannedRun& other) { return other.cue == run.cue; }) == 1);
    }

    //  Stopped, the scene and its bed are gone together.
    CHECK_FALSE (out.empty());
    CHECK (rig.said (rig.solve (here, 0.0).runs, scene) == "not there");
    CHECK (rig.said (rig.solve (here, 0.0).runs, bed) == "not there");
}

TEST_CASE ("solve: an act aimed at by its row is its first member, in both readings (audit 2027-01-02, C17)")
{
    PlaceRig rig;
    const auto act = rig.document.createCue (rig.listId, 0, "group", "Act").id;
    const auto inner = rig.document.createCue (act, 0, "group", "Inner").id;
    const auto bed = rig.bed (inner, 0, "Bed");
    const auto next = rig.sound (inner, 1, "Next");
    const auto scene = rig.document.createCue (rig.listId, 1, "group", "Scene", {}, { { "mode", "timeline" } }).id;
    const auto song = rig.sound (scene, 0, "Song");

    for (const auto& plan : { rig.solve (act, 0.5), rig.happened (act, 0.5, { { 1000, act, 'g', 1 } }) })
    {
        CAPTURE (plan.how);
        CHECK (rig.said (plan.runs, act) == cue::planned::sounding);
        CHECK (rig.said (plan.runs, inner) == cue::planned::sounding);
        CHECK (rig.said (plan.runs, bed) == cue::planned::sounding);
        CHECK (plan.standby == next);
    }

    const auto later = rig.happened (scene, 1.0, { { 1000, act, 'g', 1 }, { 2000, scene, 'g', 2 } });
    CHECK (rig.said (later.runs, bed) == cue::planned::sounding);
    CHECK (rig.said (later.runs, song) == cue::planned::sounding);
}

TEST_CASE ("solve: read from what happened, an act whose last cue is over has ended, and one still waiting for a cue has not (audit 2027-01-02, C14)")
{
    PlaceRig rig;
    const auto act = rig.document.createCue (rig.listId, 0, "group", "Act").id;
    const auto line = rig.sound (act, 0, "Line");
    const auto bed = rig.bed (act, 1, "Bed");
    const auto out = rig.stopOf (rig.listId, 1, bed);
    const auto song = rig.sound (rig.listId, 2, "Song");

    const auto ended = rig.happened (song, 1.0, { { 1000, line, 'g', 1 }, { 1200, bed, 'g', 2 }, { 1400, out, 'g', 3 }, { 9000, song, 'g', 4 } });
    CHECK (rig.said (ended.runs, line) == "not there");
    CHECK (rig.said (ended.runs, act) == "not there");

    //  With the line still to run, the act has that.
    const auto running = rig.happened (song, 1.0, { { 1000, line, 'g', 1 }, { 1200, bed, 'g', 2 }, { 1400, out, 'g', 3 }, { 2000, song, 'g', 4 } });
    CHECK (rig.said (running.runs, act) == cue::planned::sounding);

    //  And with a cue still to come it waits for it, though nothing in it plays.
    const auto open = rig.document.createCue (rig.listId, 3, "group", "Open").id;
    const auto air = rig.bed (open, 0, "Air");
    rig.sound (open, 1, "Later");
    const auto airOut = rig.stopOf (rig.listId, 4, air);
    const auto waiting = rig.happened (song, 1.0, { { 1000, air, 'g', 1 }, { 1200, airOut, 'g', 2 }, { 9000, song, 'g', 3 } });
    CHECK (rig.said (waiting.runs, open) == cue::planned::sounding);

    const auto going = rig.happened (song, 1.0, { { 1000, line, 'g', 1 }, { 1200, bed, 'g', 2 }, { 2000, song, 'g', 4 } });
    CHECK (rig.said (going.runs, act) == cue::planned::sounding);
    CHECK (rig.said (going.runs, bed) == cue::planned::sounding);
}

TEST_CASE ("solve: read from what happened, a curve and a MIDI fade on their way go on, until something writes over them (audit 2027-01-02, C11)")
{
    PlaceRig rig;
    const auto sunset = rig.document.createCue (rig.listId, 0, "osc", "Sunset").id;
    rig.set (sunset, "address", "/lx/sun");
    rig.set (sunset, "value", "f:0");
    const auto curve = rig.document.createCurve (sunset, 0);
    REQUIRE (curve.ok);
    REQUIRE (rig.document.setAttribute ("/godot/curve/" + curve.id + "/points", "0 0 60 1").ok);

    const auto port = rig.document.createPort ("Desk").id;
    const auto slide = rig.document.createCue (rig.listId, 1, "midi", "Slide").id;
    rig.set (slide, "port", port);
    rig.set (slide, "type", "controlChange");
    rig.set (slide, "data1", "7");
    rig.set (slide, "data2", "0");
    rig.set (slide, "fadeTo", "100");
    rig.set (slide, "fadeTime", "60");

    const auto song = rig.sound (rig.listId, 2, "Song");
    const auto noon = rig.document.createCue (rig.listId, 3, "osc", "Noon").id;
    rig.set (noon, "address", "/lx/sun");
    rig.set (noon, "value", "f:1");

    const auto lx = [] (const cue::Plan& plan)
    {
        for (const auto& value : plan.values)
            if (value.address == "/lx/sun")
                return value;

        return cue::PlannedValue {};
    };

    const std::vector<cue::Step> steps { { 1000, sunset, 'g', 1 }, { 1000, slide, 'g', 2 }, { 1500, song, 'g', 3 } };
    const auto plan = rig.happened (song, 1.0, steps);
    CHECK (rig.said (plan.runs, sunset) == cue::planned::sounding);
    CHECK (rig.offsetOf (plan.runs, sunset) == doctest::Approx (11.0));
    CHECK (lx (plan).live);
    CHECK (rig.said (plan.runs, slide) == cue::planned::sounding);

    //  Over by then, its end is what is set; written over since, it is nobody's.
    auto later = steps;
    later.back().tick = 1000 + 61 * 50;
    const auto over = rig.happened (song, 1.0, later);
    CHECK (rig.said (over.runs, sunset) == "not there");
    CHECK_FALSE (lx (over).live);

    const auto taken = rig.happened (song, 1.0, { { 1000, sunset, 'g', 1 }, { 1200, noon, 'g', 2 }, { 1500, song, 'g', 3 } });
    CHECK (rig.said (taken.runs, sunset) == "not there");
    CHECK (lx (taken).writer == noon);

    //  One that goes round for ever, by itself and as all that is left of a scene.
    rig.set (sunset, "loop", "true");
    const auto round = rig.happened (song, 1.0, later);
    CHECK (rig.said (round.runs, sunset) == cue::planned::sounding);

    const auto scene = rig.document.createCue (rig.listId, 4, "group", "Scene", {}, { { "mode", "timeline" } }).id;
    REQUIRE (rig.document.move (sunset, scene, 0).ok);
    const auto sting = rig.sound (scene, 1, "Sting");
    const auto after = rig.sound (rig.listId, 5, "After");

    for (const auto& whole : { rig.solve (scene, 300.0), rig.happened (scene, 300.0, { { 1000, scene, 'g', 1 } }),
                               rig.happened (after, 1.0, { { 1000, scene, 'g', 1 }, { 20000, after, 'g', 2 } }) })
    {
        CAPTURE (whole.how);
        CAPTURE (whole.aim.cue);
        CHECK (rig.said (whole.runs, scene) == cue::planned::sounding);
        CHECK (rig.said (whole.runs, sunset) == cue::planned::sounding);
        CHECK (rig.said (whole.runs, sting) == cue::planned::finished);
    }
}

TEST_CASE ("solve: after a load read from the order, what it found is what the steps since stand on (audit 2027-01-02, C9)")
{
    PlaceRig rig;
    const auto bed = rig.bed (rig.listId, 0, "Bed");
    const auto lamp = rig.document.createCue (rig.listId, 1, "osc", "Lamp").id;
    rig.set (lamp, "address", "/lx/lamp");
    rig.set (lamp, "value", "f:0.2");
    const auto still = rig.at (rig.listId, 2, "video", "Backdrop");
    const auto out = rig.stopOf (rig.listId, 3, bed);
    const auto brighter = rig.document.createCue (rig.listId, 4, "osc", "Brighter").id;
    rig.set (brighter, "address", "/lx/lamp");
    rig.set (brighter, "value", "f:0.8");
    const auto song = rig.sound (rig.listId, 5, "Song");
    const auto dark = rig.document.createCue (rig.listId, 6, "osc", "Dark").id;
    rig.set (dark, "address", "/lx/lamp");
    rig.set (dark, "value", "f:0");
    const auto after = rig.sound (rig.listId, 7, "After");
    CHECK_FALSE (out.empty());

    const auto lampIn = [] (const cue::Plan& plan)
    {
        for (const auto& value : plan.values)
            if (value.address == "/lx/lamp")
                return value.value.empty() ? -1.0 : value.value.front().asDouble();

        return -1.0;
    };

    //  The bed and the lamp played; then a load past what stops the one and moves the other; then on.
    const std::vector<cue::Step> steps { { 1000, bed, 'g', 1 }, { 1100, lamp, 'g', 2 }, { 1999, song, 'l' }, { 2000, song, 'g', 3 },
                                         { 2100, dark, 'g', 4 }, { 2200, after, 'g', 5 } };

    const auto again = rig.happened (song, 1.0, steps);
    CHECK (again.how == "history");
    CHECK (rig.said (again.runs, bed) == "not there");
    CHECK (rig.said (again.runs, still) == cue::planned::sounding);
    CHECK (rig.said (again.runs, song) == cue::planned::sounding);
    CHECK (lampIn (again) == doctest::Approx (0.8));

    const auto further = rig.happened (after, 1.0, steps);
    CHECK (rig.said (further.runs, still) == cue::planned::sounding);
    CHECK (rig.said (further.runs, bed) == "not there");
    CHECK (lampIn (further) == doctest::Approx (0.0));

    //  And a cue fired before the load is gone back to as it was then.
    const auto back = rig.happened (lamp, 0.0, steps);
    CHECK (rig.said (back.runs, bed) == cue::planned::sounding);
    CHECK (rig.said (back.runs, still) == "not there");
    CHECK (lampIn (back) == doctest::Approx (0.2));
}

TEST_CASE ("solve: read from what happened, a cue is as far in as its own pre-wait leaves it (proofread 2026-12-28, 01-cues 5)")
{
    PlaceRig rig;
    const auto waited = rig.sound (rig.listId, 0, "Waited", "5");
    const auto next = rig.sound (rig.listId, 1, "Next");
    const std::vector<cue::Step> steps { { 1000, waited, 'g', 1 }, { 1100, next, 'g', 2 } };

    //  Two seconds apart: a second into the next, the first has two seconds of its wait to go.
    auto plan = rig.happened (next, 1.0, steps);
    CHECK (rig.said (plan.runs, waited) == cue::planned::due);

    for (const auto& run : plan.runs)
        if (run.cue == waited)
            CHECK (run.startsIn == doctest::Approx (2.0));

    plan = rig.happened (next, 8.0, steps);
    CHECK (rig.offsetOf (plan.runs, waited) == doctest::Approx (5.0));

    //  Aimed at it, its seconds are its own, and the other's follow from there.
    plan = rig.happened (waited, 4.0, steps);
    CHECK (rig.offsetOf (plan.runs, waited) == doctest::Approx (4.0));
    CHECK (rig.offsetOf (plan.runs, next) == doctest::Approx (7.0));
}

TEST_CASE ("solve: a stop part way through its fade at the second is still on its way, with what it stops as far down as it is (proofread 2026-12-28, 01-cues 11, and second reading)")
{
    PlaceRig rig;
    const auto bed = rig.bed (rig.listId, 0, "Bed");
    const auto scene = rig.timeline (rig.listId, 1, "Scene");
    const auto song = rig.sound (scene, 0, "Song");
    const auto out = rig.stopOf (scene, 1, song, "20", "10");
    const auto last = rig.stopOf (rig.listId, 2, bed, "0", "4");

    const auto trimOf = [] (const cue::Plan& plan, const std::string& cueId)
    {
        for (const auto& trim : plan.trims)
            if (trim.cue == cueId)
                return trim.decibels;

        return 0.0;
    };

    auto plan = rig.solve (scene, 25.0);
    CHECK (rig.said (plan.runs, song) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, out) == cue::planned::sounding);
    CHECK (rig.offsetOf (plan.runs, out) == doctest::Approx (5.0));
    CHECK (trimOf (plan, song) == doctest::Approx (-60.0));

    plan = rig.solve (scene, 31.0);
    CHECK (rig.said (plan.runs, song) == cue::planned::finished);
    CHECK (rig.said (plan.runs, out) == cue::planned::finished);

    plan = rig.solve (last, 1.0);
    CHECK (rig.said (plan.runs, last) == cue::planned::sounding);
    CHECK (trimOf (plan, bed) == doctest::Approx (-30.0));

    const std::vector<cue::Step> steps { { 1000, bed, 'g', 1 }, { 2000, last, 'g', 2 } };
    plan = rig.happened (last, 1.0, steps);
    CHECK (rig.said (plan.runs, last) == cue::planned::sounding);
    CHECK (trimOf (plan, bed) == doctest::Approx (-30.0));
}

TEST_CASE ("solve: a picture is where the fades since it came up had taken it, part way through one of them too (second reading 2026-12-28)")
{
    PlaceRig rig;
    const auto dimmed = rig.at (rig.listId, 0, "video", "Backdrop");
    const auto dim = rig.at (rig.listId, 1, "fade", "Dim");
    rig.set (dim, "target", dimmed);
    rig.set (dim, "video", "opacity:30");

    const auto scene = rig.timeline (rig.listId, 2, "Scene");
    const auto still = rig.at (scene, 0, "video", "Still", "1");
    const auto song = rig.sound (scene, 1, "Song");

    const auto fade = [&] (int index, const char* moves, const char* preWait, const char* seconds)
    {
        const auto id = rig.at (scene, index, "fade", "Move", preWait);
        rig.set (id, "target", still);
        rig.set (id, "video", moves);
        rig.set (id, "duration", seconds);
    };

    fade (2, "scale:200 rotation:90", "10", "10");
    fade (3, "opacity:50", "2", "4");
    fade (4, "opacity:0", "0", "0.5");          // before it is up: nothing to move

    const auto movesOf = [] (const cue::Plan& plan, const std::string& cueId)
    {
        std::string out;

        for (const auto& run : plan.runs)
            if (run.cue == cueId)
                for (const auto& move : run.moves)
                    out += move.name + " " + osc::formatDouble (move.to) + " " + osc::formatDouble (move.part) + ", ";

        return out;
    };

    CHECK (movesOf (rig.solve (scene, 1.5), still).empty());
    CHECK (movesOf (rig.solve (scene, 4.0), still) == "opacity " + osc::formatDouble (50.0) + " " + osc::formatDouble (0.5) + ", ");

    for (const auto& [aimed, offset] : { std::pair<std::string, double> { scene, 15.0 }, { song, 15.0 }, { still, 14.0 } })
    {
        CAPTURE (aimed);
        const auto plan = rig.solve (aimed, offset);
        CHECK (movesOf (plan, still) == "opacity " + osc::formatDouble (50.0) + " " + osc::formatDouble (1.0) + ", scale "
                                          + osc::formatDouble (200.0) + " " + osc::formatDouble (0.5) + ", rotation "
                                          + osc::formatDouble (90.0) + " " + osc::formatDouble (0.5) + ", ");
        CHECK (movesOf (plan, dimmed) == "opacity " + osc::formatDouble (30.0) + " " + osc::formatDouble (1.0) + ", ");
    }
}

TEST_CASE ("solve: a cue fired again is at its own level, whatever the fades of its earlier run had made of it (second reading 2026-12-28)")
{
    PlaceRig rig;
    const auto trimOf = [] (const cue::Plan& plan, const std::string& cueId)
    {
        for (const auto& trim : plan.trims)
            if (trim.cue == cueId)
                return trim.decibels;

        return 0.0;
    };

    const auto fadeOn = [&rig] (const std::string& parent, int index, const std::string& target, const char* preWait, const char* level)
    {
        const auto id = rig.at (parent, index, "fade", "Down", preWait);
        rig.set (id, "target", target);
        rig.set (id, "level", level);
        rig.set (id, "duration", "2");
        return id;
    };

    const auto bed = rig.bed (rig.listId, 0, "Bed");
    const auto scene = rig.timeline (rig.listId, 1, "Scene");
    const auto song = rig.sound (scene, 0, "Song");
    rig.set (fadeOn (scene, 1, song, "50", "-120"), "stopWhenDone", "true");
    fadeOn (scene, 2, bed, "20", "-12");

    //  Through once, to its end, and again: ten seconds in, the song is at its level, and the bed where the first time left it.
    const std::vector<cue::Step> twice { { 1000, bed, 'g', 1 }, { 1100, scene, 'g', 2 }, { 10000, scene, 'g', 3 } };
    auto plan = rig.happened (scene, 10.0, twice);
    CHECK (rig.said (plan.runs, song) == cue::planned::sounding);
    CHECK (trimOf (plan, song) == doctest::Approx (0.0));
    CHECK (trimOf (plan, bed) == doctest::Approx (-12.0));

    //  The bed started again since is at its own.
    auto steps = twice;
    steps.insert (steps.end() - 1, cue::Step { 9000, bed, 'g', 4 });
    CHECK (trimOf (rig.happened (scene, 10.0, steps), bed) == doctest::Approx (0.0));

    //  And one a fade cue of the list had taken down.
    const auto down = fadeOn (rig.listId, 2, bed, "0", "-30");
    const std::vector<cue::Step> again { { 1000, bed, 'g', 1 }, { 1500, down, 'g', 2 }, { 3000, bed, 'g', 3 } };
    CHECK (trimOf (rig.happened (bed, 5.0, again), bed) == doctest::Approx (0.0));
    CHECK (trimOf (rig.happened (down, 5.0, again), bed) == doctest::Approx (-30.0));
}

TEST_CASE ("solve: what nobody could have fired on the way is not in the plan, nor what it says, stops or switches (second reading 2026-12-28)")
{
    PlaceRig rig;
    const auto bed = rig.bed (rig.listId, 0, "Bed");
    std::vector<std::string> inside;

    //  A still, a loop, a script, a message and a stop of the bed.
    const auto fill = [&] (const std::string& group, const std::string& word)
    {
        inside.push_back (rig.at (group, 0, "video", "Still"));
        inside.push_back (rig.bed (group, 1, "Loop"));
        inside.push_back (rig.at (group, 2, "script", "Watch"));
        const auto desk = rig.at (group, 3, "osc", "Desk");
        rig.set (desk, "address", "/lx/" + word);
        rig.set (desk, "value", "i:1");
        rig.stopOf (group, 4, bed);
    };

    //  A bank's pads, a scene a clock starts, and an act switched off.
    const auto bank = rig.document.createCue (rig.listId, 1, "group", "Pads").id;
    rig.set (bank, "mode", "sampler");
    inside.push_back (rig.at (bank, 0, "video", "Pad"));
    inside.push_back (rig.bed (bank, 1, "Pad loop"));
    const auto clock = rig.document.createCue (rig.listId, 2, "group", "Clock").id;
    rig.set (clock, "mode", "time");
    const auto timed = rig.document.createCue (clock, 0, "group", "At eight", {}, { { "mode", "timeline" } }).id;
    REQUIRE_FALSE (timed.empty());
    fill (timed, "clock");
    const auto off = rig.document.createCue (rig.listId, 3, "group", "Off").id;
    fill (off, "off");
    rig.set (off, "enabled", "false");

    //  And a scene with an act switched off in it, and one of its own.
    const auto scene = rig.timeline (rig.listId, 4, "Scene");
    const auto song = rig.sound (scene, 0, "Song");
    const auto offInside = rig.timeline (scene, 1, "Off inside");
    fill (offInside, "inside");
    rig.set (offInside, "enabled", "false");

    for (const auto& [aimed, offset] : { std::pair<std::string, double> { scene, 10.0 }, { song, 10.0 }, { scene, -1.0 } })
    {
        CAPTURE (aimed);
        CAPTURE (offset);
        const auto plan = rig.solve (aimed, offset);
        REQUIRE (plan.ok);
        CHECK (rig.said (plan.runs, bed) == cue::planned::sounding);
        CHECK (rig.said (plan.runs, song) == (offset < 0.0 ? "not there" : cue::planned::sounding));

        for (const auto& id : inside)
            CHECK (rig.said (plan.runs, id) == "not there");

        for (const auto* word : { "clock", "off", "inside" })
            CHECK (rig.valueAt (plan, "/lx/" + std::string (word)) == nullptr);
    }

    //  Aimed at in the act that is off, somebody is in it: its script, and the still before it.
    CHECK (rig.said (rig.solve (inside[7], 1.0).runs, inside[5]) == cue::planned::sounding);
}

TEST_CASE ("solve: a patch or a script begun before the second is said not to be started again, and the one aimed at begins (second reading 2026-12-28)")
{
    PlaceRig rig;
    const auto early = rig.at (rig.listId, 0, "script", "Early");
    const auto scene = rig.timeline (rig.listId, 1, "Scene");
    rig.sound (scene, 0, "Song");
    const auto within = rig.at (scene, 1, "process", "Within", "2");
    const auto later = rig.at (scene, 2, "script", "Later", "20");

    auto plan = rig.solve (scene, 10.0);

    for (const auto& id : { early, within })
        CHECK (rig.confusedAbout (plan, id, cue::confusion::eventKind));

    CHECK_FALSE (rig.confusedAbout (plan, later, cue::confusion::eventKind));

    plan = rig.solve (within, 3.0);
    CHECK_FALSE (rig.confusedAbout (plan, within, cue::confusion::eventKind));
    CHECK (rig.offsetOf (plan.runs, within) == doctest::Approx (0.0));
    CHECK (rig.offsetOf (plan.runs, scene) == doctest::Approx (5.0));
}

TEST_CASE ("solve: a scene's stop ends what was going when it landed, and not what somebody has come back to since (second reading 2026-12-28)")
{
    PlaceRig rig;
    const auto act = rig.document.createCue (rig.listId, 0, "group", "Act").id;
    const auto one = rig.sound (act, 0, "One");
    const auto scene = rig.timeline (rig.listId, 1, "Scene");
    rig.sound (scene, 0, "Song");
    rig.stopOf (scene, 1, act, "2");

    const std::vector<cue::Step> steps { { 1000, one, 'g', 1 }, { 2000, scene, 'g', 2 }, { 9000, one, 'g', 3 } };
    auto plan = rig.happened (one, 10.0, steps);
    CHECK (rig.said (plan.runs, one) == cue::planned::sounding);
    CHECK (rig.said (plan.runs, act) == cue::planned::sounding);
    CHECK (rig.offsetOf (plan.runs, one) == doctest::Approx (10.0));

    //  Before it is come back to, it is stopped.
    const std::vector<cue::Step> before { { 1000, one, 'g', 1 }, { 2000, scene, 'g', 2 } };
    CHECK (rig.said (rig.happened (scene, 1.0, before).runs, one) == cue::planned::sounding);
    CHECK (rig.said (rig.happened (scene, 3.0, before).runs, one) == "not there");
    CHECK (rig.said (rig.happened (scene, 3.0, before).runs, act) == "not there");
}

TEST_CASE ("solve: a scene stopped on its way had said what it had by then, and no more (second reading 2026-12-28)")
{
    /*  By a stop cue of the list, by the scene after it, and by itself; read from
        what happened, and from the rows. */
    for (const auto* by : { "a cue", "a scene", "itself" })
    {
        const auto word = std::string (by);
        CAPTURE (word);
        PlaceRig rig;
        const auto bed = rig.bed (rig.listId, 0, "Bed");
        const auto scene = rig.timeline (rig.listId, 1, "Scene");
        rig.sound (scene, 0, "Song");

        const auto message = [&rig] (const std::string& parent, int index, const char* address, const char* preWait)
        {
            const auto id = rig.at (parent, index, "osc", "Desk", preWait);
            rig.set (id, "address", address);
            rig.set (id, "value", "i:1");
        };

        message (scene, 1, "/lx/early", "5");
        message (scene, 2, "/lx/late", "50");
        rig.stopOf (scene, 3, bed, "52");

        //  Its footer runs when it is stopped, as at its end.
        const auto footer = rig.document.createRole (scene, "footer");
        REQUIRE (footer.ok);
        message (footer.id, 0, "/lx/out", "0");
        auto next = std::string {};

        if (word == "itself")
        {
            rig.stopOf (scene, 4, scene, "40");
            next = rig.document.createCue (rig.listId, 2, "memo", "Next").id;
        }
        else
        {
            const auto holder = word == "a scene" ? rig.timeline (rig.listId, 2, "Next") : rig.listId;
            const auto stop = rig.stopOf (holder, holder == rig.listId ? 2 : 0, scene);
            next = holder == rig.listId ? stop : holder;
        }

        const auto after = rig.sound (rig.listId, 3, "After");

        //  Forty seconds of it, and a minute on.
        const std::vector<cue::Step> steps { { 1000, bed, 'g', 1 }, { 1500, scene, 'g', 2 }, { 3500, next, 'g', 3 }, { 6500, after, 'g', 4 } };
        const auto plan = rig.happened (after, 1.0, steps);
        CHECK (rig.said (plan.runs, scene) == "not there");
        CHECK (rig.valueAt (plan, "/lx/early") != nullptr);
        CHECK (rig.valueAt (plan, "/lx/late") == nullptr);
        CHECK (rig.valueAt (plan, "/lx/out") != nullptr);
        CHECK (rig.said (plan.runs, bed) == cue::planned::sounding);

        if (word == "itself")
        {
            const auto aimed = rig.solve (scene, 55.0);
            CHECK (rig.valueAt (aimed, "/lx/early") != nullptr);
            CHECK (rig.valueAt (aimed, "/lx/late") == nullptr);
            CHECK (rig.valueAt (aimed, "/lx/out") != nullptr);
        }
    }
}

TEST_CASE ("solve: a scene another cue stopped has run its footer, and what that stops is over (second reading 2026-12-28)")
{
    PlaceRig rig;
    const auto bed = rig.bed (rig.listId, 0, "Bed");
    const auto slow = rig.bed (rig.listId, 1, "Slow bed");
    const auto scene = rig.timeline (rig.listId, 2, "Scene");
    rig.set (scene, "loops", "0");
    rig.sound (scene, 0, "Song");
    const auto footer = rig.document.createRole (scene, "footer");
    REQUIRE (footer.ok);
    rig.stopOf (footer.id, 0, bed);
    rig.stopOf (footer.id, 1, slow, "0", "10");
    const auto out = rig.stopOf (rig.listId, 3, scene);
    const auto after = rig.sound (rig.listId, 4, "After");

    const std::vector<cue::Step> steps { { 1000, bed, 'g', 1 }, { 1100, slow, 'g', 2 }, { 1500, scene, 'g', 3 }, { 9000, out, 'g', 4 }, { 9200, after, 'g', 5 } };

    //  Going round, it has stopped neither; five seconds after its stop, the one that takes ten is still there.
    CHECK (rig.said (rig.happened (scene, 100.0, steps).runs, bed) == cue::planned::sounding);
    CHECK (rig.said (rig.happened (after, 1.0, steps).runs, bed) == "not there");
    CHECK (rig.said (rig.happened (after, 1.0, steps).runs, slow) == cue::planned::sounding);
    CHECK (rig.said (rig.happened (after, 8.0, steps).runs, slow) == "not there");
}

TEST_CASE ("solve: what a night of scenes costs to read back (second reading 2026-12-28)")
{
    /*  THE HISTORY IS READ AT EVERY GO while the list has an aim, on the tick
        thread, and the aim stays after a load. Sixteen scenes of thirty members,
        some of them messages, a fade and a stop, gone through four times: the
        sixty-four steps the list keeps, every scene but the last over. The figures
        are the measurement; the check is a loose one, for a busy runner. */
    PlaceRig rig;
    std::vector<std::string> scenes;

    for (int n = 0; n < 16; ++n)
    {
        const auto scene = rig.timeline (rig.listId, n, "Scene");
        scenes.push_back (scene);
        const auto song = rig.sound (scene, 0, "Song");

        for (int member = 1; member < 27; ++member)
        {
            const auto wait = std::to_string (member);

            if (member % 2 == 0)
            {
                rig.sound (scene, member, "Sound", wait.c_str());
                continue;
            }

            const auto desk = rig.at (scene, member, "osc", "Desk", wait.c_str());
            rig.set (desk, "address", "/lx/" + std::to_string (n) + "/" + wait);
            rig.set (desk, "value", "f:0.5");
        }

        const auto fade = rig.at (scene, 27, "fade", "Down", "40");
        rig.set (fade, "target", song);
        rig.set (fade, "level", "-20");
        rig.set (fade, "duration", "2");
        rig.stopOf (scene, 28, song, "50");
        rig.at (scene, 29, "memo", "End", "55");
    }

    std::vector<cue::Step> one { { 1000, scenes.back(), 'g', 1 } }, steps;

    for (std::uint64_t n = 0; n < 64; ++n)
        steps.push_back ({ static_cast<std::int64_t> (1000 + n * 6000), scenes[n % 16], 'g', n + 1 });

    const auto best = [&] (const std::vector<cue::Step>& night)
    {
        auto least = 1.0e9;

        for (int round = 0; round < 5; ++round)
        {
            const auto began = std::chrono::steady_clock::now();
            const auto plan = rig.happened (scenes.back(), 10.0, night);
            least = std::min (least, std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - began).count());
            CHECK (plan.ok);
        }

        return least;
    };

    const auto alone = best (one), night = best (steps);
    MESSAGE ("one step " << alone << " ms, sixty-four " << night << " ms");
    CHECK (night < 2000.0);
}

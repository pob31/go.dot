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

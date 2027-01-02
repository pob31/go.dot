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
    A LEADER'S POSITION, MADE AND SEATED (namespace draft §58, RD.8; the
    Runner's, in a file of its own beside Runner.cpp). pair/Position.h says
    what a position is and why it is text; this is where the Runner says what
    it holds and where a follower is seated at it.

    WHAT IS CARRIED AND WHAT IS NOT, decided here run by run:

      - EVERY LIVE RUN, and the finished runs of every live scene, since a
        scene's job counts its members by their runs: a timeline missing the
        runs of its members already over would wait for them for ever.
      - NOT WHAT THE HORIZON ONLY MADE READY: a standby's arm, a scene
        prepared ahead (PRD §3.12). Each machine prepares for itself (AGE) -
        its own disk, its own pre-sends, held on a follower - and the seat
        drops the follower's own and lets its horizon prepare the standby the
        seat put there, under the names the leader's did: the counts carried
        are the leader's less what its horizon made, so the follower's draws
        land on the same names.
      - NOT DOH!'S BOOKS: the GO it would take back, what that GO changed on
        the desks, the cues it paused to carry on. They are the record of a GO
        this machine did not take under this state, and a Doh! applied on
        them here would take back something else; the seat forgets this
        machine's own as a jump forgets them (`forgetGoOnJump`). A Doh! the
        leader takes within its window after a seat is refused here and said
        (RD.6's count), and the summary shows the result; `pair.realign` seats
        again.
      - NOT A PASS RECORDING LANES, which is this machine's hands on its own
        faders; the faders flipped and the lanes armed are carried.
      - A SOUND'S SPEED A FADE OR AN EDIT MOVED is carried as the fade's job
        when one is moving it; a speed left somewhere by one that ended is not,
        and the summary says its playhead drifts.

    HOW THE FOLLOWER'S OWN RUNS ARE ENDED. A run of this machine's the
    position holds as it is - the same name, cue, kind and parent, both live -
    stands, and is corrected: its fields set from the leader's, a sound sought
    to the leader's playhead when it is more than two ticks out. Every other
    run of its own is ended the way a jump ends what it abandons (`endHere`):
    done on the model, no footer, no post-wait, no fade, no value put back -
    a seat is not a stop, and the machine following holds everything meant for
    a device anyway (RD.1), so nothing reaches a device either way - its voice
    stopped, its slots and jobs let go; a picture it showed taken down (AGH:
    video is not held, and the leader is not showing it). And then it is taken
    out of the run table, finished ones with it: the follower holds the
    leader's run table, so the leader's run can be made under the same name and
    every name drawn from then on finds the same names taken on both machines.
*/

#include <wfg/engine/cue/Runner.h>

#include <wfg/engine/Engine.h>
#include <wfg/engine/audio/MediaLocator.h>
#include <wfg/engine/clock/TickClock.h>
#include <wfg/engine/cue/DcaTable.h>
#include <wfg/engine/cue/LaneTable.h>
#include <wfg/engine/cue/ShowWalk.h>
#include <wfg/engine/document/Schema.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace wfg::cue
{
    namespace
    {
        constexpr double tickSeconds = 1.0 / static_cast<double> (TickClock::rateHz);

        /*  THE AGENT'S STEPS ARE COUNTED AMONG THE NAMES (proofread 2026-12-28,
            07-document 4): a step's number is a name this session gave, as a
            run's is, and a follower that counts from the leader's gives the next
            one alike. A `count` line under a cause and a cue nothing is named:
            a build from before it reads the line, keeps it and asks for it
            never, where a word of its own would have been refused with the
            whole position. */
        const std::pair<std::string, std::string> agentSteps { "agent", "step" };

        double secondsOf (std::int64_t ticks) noexcept
        {
            return static_cast<double> (ticks) * tickSeconds;
        }

        /*  THE ROWS `state.xml` HOLDS, as EphemeralState collects them, but
            every one at its value or its default - a standby the leader
            cleared must clear the follower's - and never a row that names this
            machine's hardware (RD.3): a port's identifier, the patch's settled
            flags, a display's identifier are each machine's own. */
        void collectRows (const doc::ShowDocument& document, const juce::ValueTree& node,
                          std::vector<pair::Position::Row>& out)
        {
            const auto elementName = node.getType().toString().toStdString();
            const auto* element = doc::Schema::instance().element (elementName);
            const auto segment = doc::ShowDocument::containerSegmentFor (elementName);
            const auto identified = node.hasProperty (idProperty);

            if (element != nullptr && (identified || ! segment.empty()))
            {
                const auto prefix = ! segment.empty()
                                      ? "/godot/" + std::string (segment)
                                      : "/godot/" + std::string (doc::ShowDocument::ownerForElement (elementName)) + "/"
                                          + node[idProperty].toString().toStdString();

                for (const auto& attribute : element->attributes)
                {
                    if (attribute.persist() != doc::Persist::state || attribute.isMachine())
                        continue;

                    auto address = prefix + "/" + std::string (attribute.name());

                    if (auto value = document.getAttribute (address))
                        out.push_back ({ std::move (address), std::move (*value) });
                }
            }

            for (const auto& child : node)
                collectRows (document, child, out);
        }

        std::vector<std::string> listIdsOf (const doc::ShowDocument& document)
        {
            std::vector<std::string> out;

            for (const auto& list : document.root().getChildWithName ("Lists"))
                if (list.hasType ("List"))
                    out.push_back (list[idProperty].toString().toStdString());

            return out;
        }

        /*  The kinds whose run carries on by a road of its own when seated,
            fired again under the leader's name and sought to its playhead: a
            movie, a patch, an OSC cue's curves. */
        bool refiredKind (const pair::SeatedRun& run)
        {
            return run.kind == "video" || isProcessLike (run.kind) || (run.kind == "osc" && run.curving);
        }

        /*  A run asked for and not yet begun by anything: armed, its launch
            never asked - a member a sequence spawned ahead of its turn, a
            sampler's armed member. Made as its group's job makes one. */
        bool armedAhead (const pair::SeatedRun& run)
        {
            return run.state == runState::armed && ! run.launchRequested && ! run.launched && run.launchTick == 0;
        }

        /*  EACH AFTER THE ONE IT IS UNDER (proofread 2026-12-28, A1). A run
            table is in the order its runs were made, and what the standby armed
            is older than the movie or the scene the GO made to take it: read as
            it came, a movie's own sound was placed before its movie, under
            nothing, and a stop of the movie on this machine left it playing. */
        template <typename Made>
        std::vector<const Made*> parentsFirst (const std::vector<Made>& runs)
        {
            std::map<std::string, const Made*> byName;
            std::set<std::string> taken;
            std::vector<const Made*> out;
            out.reserve (runs.size());

            for (const auto& run : runs)
                byName.emplace (run.id, &run);

            for (const auto& run : runs)
            {
                std::vector<const Made*> above;

                for (const auto* at = &run; at != nullptr && taken.insert (at->id).second;)
                {
                    above.push_back (at);
                    const auto parent = byName.find (at->parent);
                    at = parent != byName.end() ? parent->second : nullptr;
                }

                out.insert (out.end(), above.rbegin(), above.rend());
            }

            return out;
        }

        /*  WHERE A PLAYHEAD WILL BE, `moved` seconds of its material further on:
            inside its slice round the loop, passes and all - the pass it is on
            is the leader's - and with no slice, simply that much later. Its
            slice's last pass over by then, it is in the next one (02-pair F6):
            held at the out-point it started up to a quarter of a second behind. */
        struct FurtherOn
        {
            int range = -1;
            int pass = 1;
            double at = 0.0;
        };

        FurtherOn furtherOn (const std::vector<RangeSpec>& ranges, int range, double played, double position, double moved)
        {
            if (range < 0 || static_cast<std::size_t> (range) >= ranges.size())
                return { -1, 1, position + moved };

            played += moved;

            //  Every pass of a slice: one that plays for ever is never over.
            const auto wholeOf = [&ranges] (std::size_t n)
            {
                const auto length = ranges[n].out - ranges[n].in;
                return ranges[n].loops > 0 && length > 0.0 ? static_cast<double> (ranges[n].loops) * length
                                                           : std::numeric_limits<double>::infinity();
            };

            auto at = static_cast<std::size_t> (range);

            for (; at + 1 < ranges.size() && played >= wholeOf (at); ++at)
                played -= wholeOf (at);

            played = std::min (played, wholeOf (at) - 0.001);

            const auto lasts = ranges[at].out - ranges[at].in;
            const auto passes = lasts > 0.0 ? std::floor (played / lasts) : 0.0;
            return { static_cast<int> (at), static_cast<int> (passes) + 1, ranges[at].in + (played - passes * lasts) };
        }
    }

    //==========================================================================
    SeatedPicture Runner::seatedPictureOf (const VideoJob& job, std::int64_t tick) const
    {
        SeatedPicture out;
        out.run = job.self;
        out.speed = job.rate;
        out.endsAtTick = job.endsAtTick;

        const auto at = videoSampleAhead();

        for (int number = 0; number < video::propertyCount; ++number)
        {
            const auto property = static_cast<video::Property> (number);

            //  A movie's second is its run's to say, and the DCAs are carried as the DCAs.
            if (property == video::Property::time || property == video::Property::dca)
                continue;

            const auto& points = property == video::Property::opacity ? job.points
                                                                      : job.moved[static_cast<std::size_t> (number)];

            if (points.empty())
                continue;

            SeatedPicture::Value value;
            value.property = number;
            value.now = at >= 0 ? videoValueOf (job, property, at) : points.back().value;

            /*  WITH A POINT STILL TO COME, a ramp - but Esc's own, which the tick
                it is black on says. */
            if (at >= 0 && points.back().sample > at && samplesPerTick > 0 && job.endsAtTick < 0)
            {
                value.endTick = tick + std::max<std::int64_t> (1, (points.back().sample - at + samplesPerTick - 1) / samplesPerTick);
                value.end = points.back().value;
            }

            out.values.push_back (value);
        }

        return out;
    }

    SeatedPictureFade Runner::seatedFadeOf (const VideoFade& fade)
    {
        SeatedPictureFade out;
        out.self = fade.self;
        out.target = fade.target;
        out.movesRate = fade.movesRate;
        out.rateFrom = fade.rateFrom;
        out.rateTo = fade.rateTo;
        out.startTick = fade.startTick;
        out.ticks = fade.ticks;
        out.shape = fade.shape;
        out.stopWhenDone = fade.stopWhenDone;
        out.begun = fade.begun;
        out.putBack = fade.putBack;
        out.reports = fade.reports;

        for (const auto& [property, to] : fade.to)
            out.moves.push_back ({ static_cast<int> (property), fade.from[static_cast<std::size_t> (property)], to });

        return out;
    }

    bool Runner::pictureStands (const std::string& runId, const pair::Position& at, std::int64_t tick) const
    {
        const auto mine = std::find_if (showing.begin(), showing.end(), [&runId] (const VideoJob& job) { return job.self == runId; });
        const auto theirs = std::find_if (at.pictures.begin(), at.pictures.end(),
                                          [&runId] (const SeatedPicture& picture) { return picture.run == runId; });

        //  Not up on one of the two: up on neither is the same place.
        if (mine == showing.end() || ! mine->placed || theirs == at.pictures.end())
            return theirs == at.pictures.end() && (mine == showing.end() || ! mine->placed);

        const auto own = seatedPictureOf (*mine, tick);

        if ((own.endsAtTick < 0) != (theirs->endsAtTick < 0) || std::abs (own.speed - theirs->speed) > 1.0e-6)
            return false;

        /*  MOVED BY THE SAME FADES, and neither by one the other has not. What
            such a fade moves is where that fade is, a tick or two apart. */
        std::set<int> moving;
        std::size_t fadesHere = 0, fadesThere = 0;

        for (const auto& fade : videoFades)
            if (! fade.done && fade.target == runId)
                ++fadesHere;

        for (const auto& fade : at.pictureFades)
        {
            if (fade.target != runId)
                continue;

            ++fadesThere;

            if (std::none_of (videoFades.begin(), videoFades.end(), [&fade] (const VideoFade& here)
                              { return ! here.done && here.target == fade.target && here.self == fade.self; }))
                return false;

            for (const auto& move : fade.moves)
                moving.insert (move.property);
        }

        if (fadesHere != fadesThere)
            return false;

        const auto agree = [&] (const SeatedPicture& one, const SeatedPicture& other, std::int64_t otherFrom)
        {
            return std::all_of (one.values.begin(), one.values.end(), [&] (const SeatedPicture::Value& value)
            {
                if (moving.count (value.property) > 0 || value.endTick != 0)
                    return true;

                const auto* against = other.valueOf (value.property);
                const auto opacity = value.property == static_cast<int> (video::Property::opacity);

                //  Moved on one and never on the other: made again, which costs a frame and is right.
                return against != nullptr && std::abs (against->at (tick, otherFrom) - value.now) <= (opacity ? 0.01 : 0.1);
            });
        };

        return agree (own, *theirs, at.tick) && agree (*theirs, own, tick);
    }

    std::vector<const Run*> Runner::carriedRuns() const
    {
        std::vector<const Run*> out;
        std::set<std::string> left, liveGroups;

        for (const auto* made : parentsFirst (runs.all()))
        {
            const auto& run = *made;

            /*  WHAT THE HORIZON MADE READY, AND EVERYTHING UNDER IT: each
                machine prepares for itself. */
            if ((! run.parent.empty() && left.count (run.parent) > 0) || (! run.isFinished() && run.onlyPrepared()))
            {
                left.insert (run.id);
                continue;
            }

            if (! run.isFinished())
            {
                out.push_back (&run);

                if (run.isGroup())
                    liveGroups.insert (run.id);

                continue;
            }

            //  A member a live scene has played, which its job counts.
            if (! run.parent.empty() && liveGroups.count (run.parent) > 0)
                out.push_back (&run);
        }

        /*  SAID IN THE TABLE'S ORDER, as every build has (second reading
            2026-12-28): one of this build sorts them for itself as it is seated,
            and a backup still on 0.2.14, handed a movie before its own sound,
            made the sound under a name of its own and was never in step. */
        std::sort (out.begin(), out.end(), std::less<const Run*> {});
        return out;
    }

    namespace
    {
        /*  A PLAYHEAD READ OFF THE COUNT, PUT BACK TO ITS TICK (namespace draft
            §197, BXN). A machine behind handles a tick after its moment, and a
            sound, a movie or a code has gone on meanwhile; a position and a
            summary say where it was AT the tick. So taken off: how far behind
            the machine was, at the speed it plays. A sound playing backwards or
            bouncing is left as it was read. */
        double atItsTick (const Run& run, double read, double behind) noexcept
        {
            const auto counted = run.kind == "media" || run.kind == "mic" || run.kind == "video" || run.kind == "timecode";

            if (! counted || ! (behind > 0.0) || run.bent || run.isWaiting() || run.isFinished())
                return read;

            //  A film's says which way it goes, on the way back of a bounce too (02-pair F6).
            const auto speed = run.kind == "video" ? run.rateNow
                             : run.kind == "media" ? std::abs (run.rateNow) : 1.0;
            return std::max (std::min (read, 0.0), read - behind * speed);
        }

        /*  WHAT A RUN'S PLACE ON THE LEADER'S SAMPLE PUTS ON ITS PLAYHEAD (RD.9):
            the record lag, the way its playhead goes - a slice's count goes up
            whichever way its file is read, a file read backwards goes down. Read
            by the summary and by the seat, which have to agree: what one calls
            out the other has to move (proofread 2026-12-28, 02-pair F3). A
            picture and curves are placed on this machine's own ticks. */
        double leadOf (const Run& run) noexcept
        {
            const auto placed = run.kind == "timecode" ? run.startedAtTick >= 0
                                                       : (run.kind == "media" || run.kind == "mic") && run.launchedAtSample > 0;

            if (! placed || run.isWaiting())
                return 0.0;

            return run.recordLag * (run.kind == "media" && run.range < 0 ? run.rateNow : std::abs (run.rateNow));
        }
    }

    double Runner::playheadOf (const Run& run, std::int64_t tick) const
    {
        if (run.isWaiting())
            return -secondsOf (std::max<std::int64_t> (0, run.dueTick - tick));

        if (run.kind == "media" && run.range >= 0)
            return atItsTick (run, run.slicePlayed, playheadsBehind);

        return atItsTick (run, run.position, playheadsBehind);
    }

    //==========================================================================
    pair::Position Runner::positionNow (std::int64_t tick, std::uint64_t counter) const
    {
        pair::Position at;
        at.counter = counter;
        at.tick = tick;

        collectRows (document, document.root(), at.rows);

        for (const auto& listId : listIdsOf (document))
            at.lists.push_back ({ listId, lists.aimOf (listId), lists.positionOf (listId), lists.historyOf (listId) });

        at.lastGoTick = lastGoTick;
        at.lastDohTick = lastDohTick;
        at.goCount = goCount;

        const auto carried = carriedRuns();
        std::set<std::string> carriedIds;

        for (const auto* run : carried)
        {
            carriedIds.insert (run->id);

            pair::SeatedRun seated;
            seated.id = run->id;
            seated.cue = run->cue;
            seated.kind = run->kind;
            seated.parent = run->parent;
            seated.state = run->state;
            seated.launchTick = run->launchRequestedAtTick;
            seated.dueTick = run->dueTick;
            seated.postWaitBegan = run->postWaitBegan;
            seated.startedTick = run->startedAtTick;
            seated.endedTick = run->endedAtTick;
            seated.launchRequested = run->launchRequested;
            seated.launched = run->launchedAtSample > 0;
            seated.position = atItsTick (*run, run->position, playheadsBehind);
            seated.slicePlayed = atItsTick (*run, run->slicePlayed, playheadsBehind);
            seated.range = run->range;
            seated.pass = run->rangeIteration;
            seated.rate = run->rateNow;
            seated.ownRate = run->ownRate;
            seated.iteration = run->iteration;
            seated.iterations = run->iterations;
            seated.seed = run->seed;
            seated.round = run->round;
            seated.roundStartedTick = run->roundStartedAtTick;
            seated.firstRoundTick = run->firstRoundAtTick;
            seated.pruned = run->pruned;
            seated.stopAfter = run->stopAfter;
            seated.enterAt = run->enterAt;
            seated.ownLevel = run->ownLevel;
            seated.levelTakenIn = run->levelTakenIn;
            seated.trim = run->trim;
            seated.strip = run->strip;
            seated.sampler = run->sampler;
            seated.held = run->held;
            seated.heldBy = run->heldBy;
            seated.solo = run->solo;
            seated.closing = run->closing;
            seated.lostStrips = run->lostStrips;
            seated.moved = run->moved;
            seated.stopAsked = run->stopAsked;
            seated.stopEndsWait = run->stopEndsWait;
            seated.skipFooter = run->skipFooter;
            seated.killed = run->killed;
            seated.asserted = run->asserted;
            seated.advanceRequested = run->advanceRequested;
            seated.advanceTo = run->advanceTo;
            seated.goSerial = run->goSerial;
            seated.curving = run->kind == "osc" && isCurving (run->id);

            //  Where a pool is (namespace draft §168, BQW): runtime state no show holds.
            seated.pool = run->pool.on;
            seated.poolNext = run->pool.next;
            seated.poolLastStarted = run->pool.lastStarted;
            seated.poolLastStartedCue = run->pool.lastStartedCue;
            seated.poolRound = run->pool.round;
            at.runs.push_back (std::move (seated));
        }

        //  THE JOBS CARRYING THEM ON: each live scene's place, each fade's progress.
        for (const auto& job : scheduled)
            if (! job.retired && carriedIds.count (job.run) > 0)
                at.groups.push_back (job);

        for (const auto& job : running)
        {
            if (job.retired)
                continue;

            const auto held = job.heldRun();

            if (! held.empty() && carriedIds.count (held) == 0)
                continue;

            if (job.reportsSelf && ! job.self.empty() && carriedIds.count (job.self) == 0)
                continue;

            auto copy = job;
            copy.handSerial = 0;        // this machine's count of hands, which means nothing on the other
            at.fades.push_back (std::move (copy));
        }

        /*  THE PICTURES: where each one up is, and what is moving it (BYB). One
            asked for and not up yet comes up from its cue there as it will here. */
        /*  THE PICTURES, AS THEY LIE, the one underneath first (audit 2027-01-02,
            C22): of two on one layer the later one up is on top, which a pre-wait or
            a scrub has in another order than their runs. */
        std::vector<const VideoJob*> lying;

        for (const auto& job : showing)
            if (job.placed && carriedIds.count (job.self) > 0 && (! job.removed || job.endsAtTick > tick))
                lying.push_back (&job);

        std::stable_sort (lying.begin(), lying.end(), [] (const VideoJob* a, const VideoJob* b) { return a->spec.order < b->spec.order; });

        for (const auto* job : lying)
            at.pictures.push_back (seatedPictureOf (*job, tick));

        for (const auto& fade : videoFades)
            if (! fade.done && carriedIds.count (fade.target) > 0 && (fade.putBack || carriedIds.count (fade.self) > 0))
                at.pictureFades.push_back (seatedFadeOf (fade));

        for (const auto& id : finishing)
            if (carriedIds.count (id) > 0)
                at.finishing.push_back (id);

        if (dcas != nullptr)
            at.dcas = dcas->all();

        //  What is ridden over the show, and the auxes' moved values (BXV).
        if (liveLayer != nullptr)
            at.live = *liveLayer;

        /*  THE BEAT GRID, and which runs are on it (audit 2026-12-26, B121): a
            backup seated without it took the next quantised clip for the first,
            and started it at once on a grid of its own. */
        at.grid = { grid.anchored, grid.tempoSet, grid.anchorTick, grid.clock, grid.anchorRun,
                    grid.anchorSample == noSample ? 0 : grid.anchorSample == 0 ? 1 : grid.anchorSample,
                    audio != nullptr ? audio->sampleRate() : 0 };

        for (const auto& run : runs.current())
            if (carriedIds.count (run.id) > 0 && (run.onGrid || run.gridBeat >= 0.0 || run.anchorsGrid || ! run.quantise.empty()))
                at.onGrid[run.id] = { run.quantise, run.gridBeat, run.onGrid, run.anchorsGrid };

        for (const auto& [auxId, state] : auxes)
            if (! state.moved.empty())
                at.auxMoved[auxId] = state.moved;

        /*  EACH INCOMING CODE'S MAP (namespace draft §60, TG.5; AIP), as this
            machine's `code.heard` records left it: a follower seated while a
            code runs is locked to it from the seat, as if it had applied every
            turn the leader heard. */
        at.codes = codesHeard;

        /*  EACH TEXT CUE'S FIELD (namespace draft §61, AKM): tonight's values,
            so a follower seated after a score changed shows the score. */
        if (textFields != nullptr)
            at.fields = textFields->all();

        if (lanes != nullptr && lanes->flipped())
        {
            at.laneCue = lanes->cue();
            at.laneArmed.assign (lanes->armedKeys().begin(), lanes->armedKeys().end());
        }

        at.suspended.assign (suspended.begin(), suspended.end());
        at.liftedAt = liftedAt;
        at.showPaused = lists.paused();

        for (const auto& [cueId, bed] : paused)
            at.paused.push_back ({ cueId, bed.run, bed.resumes, bed.at.from, bed.at.range, bed.media });

        /*  THE NAMES, LESS WHAT THE HORIZON MADE (AGE): the follower's own
            horizon prepares the standby the seat puts there, and draws the
            same names only from the same counts. */
        at.names = namer.position();

        {
            std::set<std::string> left;

            for (const auto& run : runs.all())
            {
                if ((! run.parent.empty() && left.count (run.parent) > 0) || (! run.isFinished() && run.onlyPrepared()))
                {
                    left.insert (run.id);

                    if (auto found = at.names.counts.find ({ RunNames::causeOf (run.parent, run.cue), run.cue });
                        found != at.names.counts.end() && found->second > 0)
                        --found->second;
                }
            }
        }

        at.names.counts[agentSteps] = document.agentStepsNumbered();
        return at;
    }

    //==========================================================================
    pair::Summary Runner::summaryNow (std::int64_t tick, std::uint64_t counter, bool onRecordClock) const
    {
        pair::Summary out;
        out.tick = tick;
        out.counter = counter;

        for (const auto& listId : listIdsOf (document))
            out.standby.push_back ({ listId, document.getAttribute (standbyAddressOf (listId)).value_or (std::string {}) });

        /*  ONE PASS OVER THE LIVE RUNS, every fifth tick: what the horizon only
            made ready left out, and what is under it - rarely anything, so the
            set of them is nearly always empty and never looked in. */
        std::set<std::string> left;
        out.runs.reserve (16);

        for (const auto& run : runs.current())
        {
            if (run.isFinished())
                continue;

            if (run.onlyPrepared() || (! left.empty() && ! run.parent.empty() && left.count (run.parent) > 0))
            {
                left.insert (run.id);
                continue;
            }

            const auto looping = run.kind == "media" && run.range >= 0 && run.passSamples > 0 && samplesPerTick > 0;

            /*  A SOUND PLACED ON THE LEADER'S SAMPLE (RD.9) sounds the record
                lag before the record clock: taken back off, read as a follower
                Δ behind would read it, which is what the leader's summary of
                the same record moment is laid against. */
            auto playhead = playheadOf (run, tick);

            if (onRecordClock)
                playhead -= leadOf (run);

            out.runs.push_back ({ run.id, run.cue, run.state,
                                  static_cast<std::int64_t> (std::llround (playhead / tickSeconds)),
                                  run.kind == "media" ? run.range : -1,
                                  looping ? static_cast<std::int64_t> (std::llround (static_cast<double> (run.passSamples)
                                                                                      / static_cast<double> (samplesPerTick)))
                                          : std::int64_t { 0 } });
        }

        return out;
    }

    //==========================================================================
    void Runner::seatAt (Engine& engine, doc::ShowDocument& editable, std::int64_t tick, const pair::Position& at)
    {
        seatSaid.clear();

        const auto note = [this] (std::string sentence)
        {
            if (std::find (seatSaid.begin(), seatSaid.end(), sentence) == seatSaid.end())
                seatSaid.push_back (std::move (sentence));
        };

        /*  HOW FAR THE LEADER'S WORLD HAS MOVED ON since the position was true:
            nought for a seat applied in its slot, more for one that arrived
            late. And how far a sound seated now has to be ahead of where it
            was then: that, the launch latency, and the lead a seated sound's
            cold arm is given (`seatLeadTicks`), after which it is launched on
            the sample its offset is for. On the record clock, as every record
            of the leader's is applied here - Δ behind the leader in time,
            which RD.9's launch mapping takes up for every sound at once. */
        const auto since = std::max<std::int64_t> (0, tick - at.tick);
        const auto launchIn = static_cast<std::int64_t> (std::max (0, latencyTicks()) + seatLeadTicks);
        const auto lead = since + launchIn;

        /*  HOW MUCH LONGER THE LEADER'S SOUND WILL HAVE PLAYED BY THEN, its own
            delay after that (§70): all of it - or, for one placed and not begun,
            what is left after it begins (second reading 2026-12-28, 2). A
            backup that joined a tenth of a second after the GO of a movie whose
            sound is held back by half of one was half a second ahead with it. */
        const auto playsOnFor = [&] (const pair::SeatedRun& their, double delay)
        {
            const auto all = secondsOf (lead) + delay;

            if (their.startedTick == -1)
                return all;

            const auto begins = their.startedTick + (placingNow.mapped ? placingNow.leaderLeadTicks
                                                                       : std::max (0, latencyTicks()) + placingNow.extraLeadTicks);
            return std::clamp (secondsOf (tick + launchIn - begins), 0.0, all);
        };

        //----------------------------------------------------------------------
        /*  THE ROWS, through the document's own door, so each is checked as a
            client's write would be: one this show cannot take - a standby on a
            cue it does not have - is said and left. */
        for (const auto& row : at.rows)
        {
            if (editable.getAttribute (row.address) == std::optional<std::string> (row.value))
                continue;

            if (const auto edit = editable.setAttribute (row.address, row.value); ! edit.ok)
                note ("this show could not take " + row.address + " (" + edit.reason + ")");
        }

        //----------------------------------------------------------------------
        /*  DOH!'S BOOKS, FORGOTTEN as a jump forgets them: they describe a GO
            this machine did not take under the state it now has. */
        for (const auto& listId : listIdsOf (document))
        {
            forgetGoOnJump (tick, listId);
            lists.setResume (listId, {});
        }

        goRecord = {};
        goChanges = {};
        lists.setDohOffer ({});
        lists.setDohForget ({});
        takenBackSerials.clear();
        leftByGo.clear();
        pendingRelaunches.clear();
        relaunchAsked.clear();
        marks.clear();
        lastDohList.clear();
        playheadsOwed.clear();
        persistentLeft.clear();
        persistentAllLeft = false;

        //----------------------------------------------------------------------
        //  WHAT EACH LIST KEEPS BESIDE ITS ROWS, on this machine's clock.
        for (const auto& list : at.lists)
        {
            lists.aimAt (list.id, list.aim);
            lists.landedAt (list.id, list.landed);
            lists.seatHistory (list.id, list.history);
        }

        lastGoTick = at.lastGoTick;
        lastDohTick = at.lastDohTick;
        goCount = at.goCount;
        currentGo = 0;

        suspended = std::set<std::string> (at.suspended.begin(), at.suspended.end());
        liftedAt = at.liftedAt;

        //  Paused as the leader is, and this machine's sound held with it (PRD §3.34).
        if (at.showPaused)
            pauseShow();
        else
            playShow();
        paused.clear();

        for (const auto& bed : at.paused)
            paused[bed.cue] = { bed.run, bed.resumes, { bed.from, bed.range }, bed.media };

        owed.clear();
        playheads.clear();

        //----------------------------------------------------------------------
        /*  WHICH OF THIS MACHINE'S RUNS STAND: live here and live there, with
            the same name, cue, kind and parent - and a parent that stands. */
        std::map<std::string, const pair::SeatedRun*> theirs;

        for (const auto& run : at.runs)
            theirs.emplace (run.id, &run);

        std::set<std::string> kept;

        for (const auto* mine : parentsFirst (runs.all()))
        {
            const auto& own = *mine;

            if (own.isFinished() || own.onlyPrepared())
                continue;

            const auto found = theirs.find (own.id);

            if (found == theirs.end())
                continue;

            const auto& their = *found->second;

            if (their.isFinished() || their.cue != own.cue || their.kind != own.kind || their.parent != own.parent)
                continue;

            /*  IN THE SAME STATE, a sound on its way to its launch and one
                launched read as one: each machine launches on a tick of its
                own. A run stopping on one and not the other is made again. */
            const auto launching = [] (const std::string& state)
            {
                return state == runState::armed || state == runState::playing;
            };

            if (their.state != own.state && ! (launching (their.state) && launching (own.state)))
                continue;

            /*  NOR ONE STARTED THERE AND ONLY ARMED HERE, or the other way (second
                reading 2026-12-28, 2): a pad's clip waits armed for its press, and
                one that missed it was taken for the one playing, Realign after
                Realign. */
            if ((own.launchRequested || own.launchedAtSample > 0) != (their.launchRequested || their.launched))
                continue;

            if (! own.parent.empty() && kept.count (own.parent) == 0)
                continue;

            //  A PICTURE THAT IS NOT WHERE THE LEADER'S IS comes up again there (BYB).
            if (own.kind == "video" && ! pictureStands (own.id, at, tick))
                continue;

            kept.insert (own.id);
        }

        /*  AND WHAT A LOAD HAS MADE READY HERE, where the leader has it loaded still
            (audit 2027-01-02, C54): the same runs under the same names, which the GO
            that lets go of them names. Ended, it played the sound under a name of this
            machine's own, and what was said of the leader's after that found nothing.
            A load the leader has let go of is forgotten whole. */
        std::set<std::string> loaded;

        for (auto entry = holdings.begin(); entry != holdings.end();)
        {
            const auto& [listId, holding] = *entry;
            const std::set<std::string> ready (holding.runs.begin(), holding.runs.end());
            const auto landed = lists.positionOf (listId);
            const auto isTheirs = landed.cue == holding.cue && std::abs (landed.offset - holding.offset) < 1.0e-6
                                    && document.getAttribute (standbyAddressOf (listId)) == std::optional<std::string> (holding.cue)
                                    && std::all_of (ready.begin(), ready.end(), [&] (const std::string& id)
                                       {
                                           const auto* run = std::as_const (runs).find (id);
                                           return run == nullptr || (theirs.count (id) == 0 && (run->parent.empty() || ready.count (run->parent) > 0
                                                                                                  || kept.count (run->parent) > 0));
                                       });

            if (! isTheirs)
            {
                lists.loadedAt (listId, {});
                entry = holdings.erase (entry);
                continue;
            }

            loaded.insert (ready.begin(), ready.end());
            ++entry;
        }

        //----------------------------------------------------------------------
        /*  EVERY OTHER ENDED, AS A JUMP ENDS WHAT IT ABANDONS, AND TAKEN OUT.
            The jobs that would otherwise find a run of the same name made
            again below - a picture's, a patch's, a curve's, a send's - let go
            of it now; a scene's job is retired by `endHere`, a fade's are all
            replaced below. */
        std::set<std::string> gone;

        for (const auto& own : runs.all())
            if (kept.count (own.id) == 0 && loaded.count (own.id) == 0)
                gone.insert (own.id);

        for (const auto& id : gone)
            endHere (id, tick);

        for (auto& job : showing)
            if (gone.count (job.self) > 0)
            {
                if (job.placed && ! job.removed && videoSink != nullptr)
                    videoSink->remove (job.self, -1);

                job.removed = true;
            }

        std::erase_if (showing, [&gone] (const VideoJob& job) { return gone.count (job.self) > 0; });
        std::erase_if (curving, [&gone] (const CurveJob& job) { return gone.count (job.self) > 0; });
        std::erase_if (processing, [&gone] (const ProcessJob& job) { return gone.count (job.self) > 0; });
        std::erase_if (sending, [&gone] (const OscJob& job) { return gone.count (job.self) > 0; });
        std::erase_if (videoFades, [&gone] (const VideoFade& job)
                       {
                           return gone.count (job.self) > 0 || gone.count (job.target) > 0;
                       });

        /*  AT ONCE, so the table's index is made again once and not once a
            run: an evening's finished runs are all here (2026-10-13, M68). */
        runs.remove (gone);

        //  THE HOOKS' MEMORY OF RUNS NOW GONE, and of the standby they prepared - but for one that is loaded, which is ready.
        if (std::none_of (holdings.begin(), holdings.end(), [this] (const auto& held) { return held.second.cue == armedStandby; }))
            armedStandby.clear();

        blocksToGiveBack.clear();
        owedPutBacks.clear();
        waitingForVoice.clear();
        stripEdges.clear();

        //----------------------------------------------------------------------
        /*  THE LEADER'S RUNS, under the leader's names. Scenes and sounds go
            through `seatPlan`, as a jump's do - each at its playhead, a scene
            at its second, a member in its wait or its post-wait at the tick it
            comes due; what `seatPlan` does not make is made here after it: a
            scene's members over already, a member spawned ahead of its turn,
            a movie, a patch or curves fired again and sought, a fade's run
            carried on by its job. */
        const auto ancestorsOf = [&theirs] (const pair::SeatedRun& run)
        {
            std::vector<std::string> out;

            for (auto parent = run.parent; ! parent.empty();)
            {
                const auto found = theirs.find (parent);

                if (found == theirs.end())
                    break;

                out.insert (out.begin(), parent);
                parent = found->second->parent;
            }

            return out;
        };

        std::vector<PlannedRun> wanted;
        std::map<std::pair<std::string, std::string>, std::deque<std::string>> named;
        std::vector<const pair::SeatedRun*> after;
        std::set<std::string> outsidePlan;

        //  A leader of an earlier build sends them in the order they were made.
        for (const auto* placed : parentsFirst (at.runs))
        {
            const auto& their = *placed;

            if (kept.count (their.id) > 0)
                continue;

            //  Made by its parent when its parent is made - a movie's own sounds - or not at all.
            if (! their.parent.empty() && outsidePlan.count (their.parent) > 0)
            {
                outsidePlan.insert (their.id);
                continue;
            }

            const auto cueNode = document.findById (their.cue);

            if (! cueNode.isValid())
            {
                note ("cue " + their.cue + " runs on the leader and is not in this show");
                outsidePlan.insert (their.id);
                continue;
            }

            /*  IN A WAIT, whatever its kind, `seatPlan` makes it waiting for the
                tick it comes due, as a jump does. Otherwise only a scene, a
                sound and a code (namespace draft §59, TC.7) are its to make. */
            const auto waits = their.state == runState::waiting || their.state == runState::postWait;

            //  A pool is never launched, and is made here with what it plays under it (`ontoItsStrip`).
            if (their.isFinished()
                  || (! waits && ((armedAhead (their) && ! their.pool) || refiredKind (their)
                                    || (their.kind != "group" && their.kind != "media" && their.kind != "mic"
                                          && their.kind != "timecode"))))
            {
                after.push_back (placed);

                if (! their.isFinished())
                    outsidePlan.insert (their.id);

                continue;
            }

            //  By its run and not its cue: a scene fired again while it goes is two (audit 2027-01-02, C52).
            PlannedRun wants;
            wants.cue = their.cue;
            wants.run = their.id;
            wants.ancestors = ancestorsOf (their);

            if (their.state == runState::waiting)
            {
                wants.when = planned::due;
                wants.startsIn = secondsOf (std::max<std::int64_t> (0, their.dueTick - tick));
            }
            else if (their.state == runState::postWait)
            {
                wants.when = planned::postWait;
                wants.startsIn = secondsOf (std::max<std::int64_t> (0, their.dueTick - tick));
            }
            else if (their.kind == "group")
            {
                wants.when = planned::sounding;
                wants.offset = secondsOf (std::max<std::int64_t> (0, tick - their.launchTick));
                wants.round = std::max (1, their.iteration);
                wants.roundFrom = their.iteration >= 1
                                    ? secondsOf (std::max<std::int64_t> (0, their.roundStartedTick - their.launchTick))
                                    : -1.0;
            }
            else
            {
                /*  A SOUND AT ITS PLAYHEAD, as far on as the leader's will be
                    when this one starts: the seat's lateness, and the launch
                    latency and the cold arm's lead it is launched after
                    (`launchNotBefore`, below), at the speed it plays. Inside
                    its slice, passes and all, for one that plays slices. */
                wants.when = planned::sounding;

                /*  A CODE (TC.7) at the frame the leader's will have reached
                    when this one starts, counted from its `run.started` -
                    nothing of a code is a voice launched - and at the speed of
                    the clock, which is the only speed a code has; its
                    position is how far past its start it is. */
                const auto heardThere = their.kind == "timecode" ? their.startedTick != -1 : their.launched;
                const auto speed = their.kind == "timecode" ? 1.0 : std::abs (their.rate);
                const auto moved = heardThere ? playsOnFor (their, 0.0) * speed : 0.0;
                const auto ranges = rangesOf (cueNode);

                const auto then = furtherOn (ranges, their.range, their.slicePlayed, their.position, moved);
                wants.offset = then.at;

                if (then.range >= 0)
                {
                    wants.range = then.range;
                    wants.pass = then.pass;
                }
            }

            wanted.push_back (std::move (wants));
            named[{ their.parent, their.cue }].push_back (their.id);
        }

        std::map<std::string, std::string> runFor;

        for (const auto& own : runs.all())
            if (kept.count (own.id) > 0)
                runFor[own.id] = own.id;

        const NameDraw nextId = [this, &named, &note] (const std::string& under, const std::string& ofCue)
        {
            auto& queue = named[{ under, ofCue }];

            if (! queue.empty())
            {
                auto id = queue.front();
                queue.pop_front();
                return id;
            }

            /*  A RUN THIS MACHINE PLACES UNDER ANOTHER PARENT THAN THE LEADER
                DID - a cue moved since in one of the two shows - takes a name
                of its own, and is said. */
            note ("cue " + ofCue + " is placed otherwise here than on the leader");
            return namer.next (RunNames::causeOf (under, ofCue), ofCue);
        };

        seatPlan (engine, tick, wanted, runFor, nextId);

        /*  AND EACH SOUND IT MADE LAUNCHED ON THE SAMPLE ITS OFFSET IS FOR, not
            as soon as its cold arm answers; its launch asked for then too, so
            one launched on time is not reported late. That sample through the
            one function (RD.9): the leader's own moment once the clock map is
            trusted - where the leader's sound is at that playhead - and this
            machine's tick of the record clock until then, Δ behind it. */
        const auto launchSample = sampleOfTick (tick + launchIn);

        for (const auto& wants : wanted)
            if (wants.when == planned::sounding)
                if (const auto found = runFor.find (wants.key()); found != runFor.end() && kept.count (found->second) == 0)
                    if (auto* sound = runs.find (found->second);
                        sound != nullptr && (sound->kind == "media" || sound->kind == "mic" || sound->kind == "timecode"))
                    {
                        sound->launchNotBefore = launchSample;
                        sound->launchRequestedAtTick = tick + seatLeadTicks;
                        sound->recordLag = recordLagSeconds (tick);
                        sound->recordLagFixed = true;
                        sound->seatSample = sound->kind != "mic";
                        sound->seatTries = 0;
                        sound->seatAskedSample = audio != nullptr ? audio->samplesElapsed() : 0;

                        /*  A CODE (TC.7) on that same sample, and with the sounds
                            of its group seated beside it - waited for when one
                            is slow to arm, so the two still start together. */
                        for (auto& job : timecoding)
                            if (job.self == sound->id)
                                job.firedAtTick = sound->launchRequestedAtTick;
                    }

        /*  WHAT A BANK HAS GOING IS ITS PAD'S AGAIN (second reading 2026-12-28, 2):
            on its strip, and one of the bank's own. Made as any sound or scene
            is, a clip that sounded and a pool were neither, and the bank armed a
            second one beside each: a press then played that one, and a pool began
            again at its first clip. A pool besides has no job of a scene's, and
            is `armed` whatever it plays. */
        const auto ontoItsStrip = [&] (const pair::SeatedRun& their)
        {
            auto* run = runs.find (their.id);

            if (run == nullptr || run->isFinished() || run->sampler || ! their.sampler)
                return;

            run->sampler = true;

            if (their.pool && isPool (groupMode (document.findById (their.cue))))
            {
                run->pool.on = true;
                run->state = their.state;
                run->launchRequestedAtTick = their.launchTick;

                for (auto& job : scheduled)
                    if (job.run == their.id)
                        job.retired = true;
            }

            //  One that sounds holds its strip or has none: it never waits for one, or it would not start.
            if (run->pool.on || runs.holderOf (their.strip) == nullptr)
                claimStripFor (*run, their.strip);
            else
                run->strip = their.strip;
        };

        //  What sounds first, and before anything armed asks for the same strips below.
        for (const auto pools : { false, true })
            for (const auto& their : at.runs)
                if (their.pool == pools)
                    ontoItsStrip (their);

        /*  The second of the leader's film as a step placed now is shown, a horizon
            ahead - and its own delay after that (proofread 2026-12-28, A3): a
            picture held back is placed that much later (§70), so it is that much
            further on by then. Without it the picture was its delay behind the
            leader's and its own sound, and a Realign put it back there. The pass
            of its slice is the leader's too. */
        const auto filmSecondOf = [&] (const pair::SeatedRun& film)
        {
            const auto behind = audio != nullptr && audio->sampleRate() > 0
                                  ? static_cast<double> (samplesBehind (tick)) / static_cast<double> (audio->sampleRate())
                                  : 0.0;
            auto held = 0.0;

            if (auto* run = runs.find (film.id); run != nullptr && samplesPerTick > 0)
            {
                readDelay (*run);
                held = static_cast<double> (run->pictureDelay) * tickSeconds / static_cast<double> (samplesPerTick);
            }

            const auto horizon = std::max (0, latencyTicks());
            const auto ranges = rangesOf (document.findById (film.cue));
            auto position = film.position, rate = film.rate;
            auto range = film.range, pass = std::max (film.pass, 1);
            auto later = secondsOf (since + horizon) + behind + held;

            /*  NOT UP ON THE LEADER YET (second reading 2026-12-28, 2): it comes up
                a horizon and its delay after the tick that followed its GO, and its
                playhead reads nought until then. By the time this one comes up it
                will have played for as long as it is since that GO, and no more,
                from where its cue starts it - where this one has just been put. */
            const auto shown = std::find_if (showing.begin(), showing.end(), [&film] (const VideoJob& job) { return job.self == film.id; });

            if (film.launchTick != 0 && shown != showing.end() && ! shown->placed
                  && secondsOf (at.tick - film.launchTick - 1 - horizon) < held)
            {
                position = shown->moviePosition;
                rate = shown->rate * static_cast<double> (shown->bounce);
                pass = shown->pass + 1;
                range = -1;

                for (std::size_t n = 0; n < ranges.size(); ++n)
                    if (ranges[n].id == shown->rangeId)
                        range = static_cast<int> (n);

                later = secondsOf (std::max<std::int64_t> (0, tick - film.launchTick)) + behind;
            }

            const auto moved = later * std::abs (rate);
            const auto onward = ! (rate < 0.0);

            //  Played backwards it is that much nearer the start of its file (02-pair F6).
            if (range < 0 || static_cast<std::size_t> (range) >= ranges.size())
                return onward ? position + moved : position - moved;

            /*  A range that bounces is played the other way on every even pass
                (§41), and one played backwards is entered from its out-point: what
                the speed says now is the way of this pass. */
            const auto& slice = ranges[static_cast<std::size_t> (range)];
            const auto length = slice.out - slice.in;
            const auto turned = [] (const RangeSpec& one, int ofPass) { return one.pingPong && ofPass % 2 == 0; };
            const auto firstWay = onward != turned (slice, pass);
            auto into = onward ? position - slice.in : slice.out - position;

            /*  ITS RANGE AND ITS PASS ARE COUNTED A HORIZON AHEAD of the frame on the
                screen, where its points are placed: still in the range before, it is
                about to enter this one; and in the last moments of a pass that comes
                round, that pass is the one before. In the last it plays too (second
                reading 2026-12-28, 4), unless that one is what is ending: the film
                is then taken down, its sounds playing on, or holds its last frame. */
            constexpr auto hair = 1.0e-6;
            const auto goesOn = slice.loops == 0 || pass < slice.loops
                                  || (! static_cast<bool> (document.findById (film.cue)[juce::Identifier ("holdLast")])
                                        && std::any_of (at.pictures.begin(), at.pictures.end(),
                                                        [&film] (const SeatedPicture& one) { return one.run == film.id; }));

            if (into < -hair || into > length + hair)
                into = 0.0;
            else if (! slice.pingPong && pass > 1 && goesOn
                       && into + secondsOf (horizon) * std::abs (rate) >= length - hair)
                --pass;

            const auto then = furtherOn (ranges, range, static_cast<double> (pass - 1) * length + into, position, moved);
            const auto& there = ranges[static_cast<std::size_t> (then.range)];

            for (auto& job : showing)
                if (job.self == film.id)
                {
                    job.rangeId = there.id;
                    job.pass = then.pass - 1;
                }

            //  A hair inside its out-point at the turn: the point itself is the next range's to land on (`landingAmong`).
            return firstWay != turned (there, then.pass) ? then.at
                                                         : std::min (there.out - (then.at - there.in), there.out - 0.001);
        };

        /*  A FILM'S OWN SOUNDS ARE PLACED AS EVERY SOUND IS (audit 2026-12-27,
            pair-2), each on the sample its offset is for, below: sought with the
            film, the picture stood until they answered and both were that much
            behind the leader. With it all the same while the leader's are still
            to start. */
        std::set<std::string> filmSounds;

        const auto soundsPlacedApart = [&at, &filmSounds] (const std::string& film)
        {
            std::vector<std::string> own;

            for (const auto& run : at.runs)
                if (run.parent == film && run.kind == "media" && ! run.isFinished())
                {
                    if (! run.launched)
                        return false;

                    own.push_back (run.id);
                }

            filmSounds.insert (own.begin(), own.end());
            return true;
        };

        for (const auto* their : after)
        {
            if (runs.find (their->id) != nullptr)
                continue;

            const auto cueNode = document.findById (their->cue);

            if (their->isFinished())
            {
                createRun (their->id, their->cue, their->kind, their->parent);

                if (auto* made = runs.find (their->id))
                {
                    made->state = their->state;
                    made->endedAtTick = tick - retentionTicks - 1;
                }

                continue;
            }

            if (armedAhead (*their))
            {
                spawnChild (engine, their->parent, their->cue, their->id, tick);
                continue;
            }

            if (refiredKind (*their))
            {
                createRun (their->id, their->cue, their->kind, their->parent);

                if (auto* made = runs.find (their->id))
                {
                    made->preWaitTicks = 0;
                    made->postWaitTicks = ticksFor (numberOf (cueNode, "postWait"));
                }

                /*  ITS OWN SOUNDS UNDER THE LEADER'S NAMES, and only those that
                    still sound there (proofread 2026-12-28, A1, A2). Drawn here
                    they had other names wherever a standby had armed the
                    leader's, so nothing sought them; and one that is over there,
                    while the film goes on, played here from its top. */
                if (their->kind == "video")
                {
                    seatedSounds.emplace();

                    for (const auto& run : at.runs)
                        if (run.parent == their->id && run.kind == "media" && ! run.isFinished())
                            seatedSounds->emplace (run.cue, run.id);
                }

                fireNow (engine, tick, their->id);
                seatedSounds.reset();

                /*  A movie at the second the leader's will be at when its
                    picture comes up, a horizon ahead as a sound's launch is;
                    curves on the tick clock, at the second the leader's are.
                    A movie is placed ahead of the count, so on a machine behind
                    in its ticks that is as much further on (§197, BXN). */
                if (their->kind == "video")
                {
                    seekMovie (engine, tick, their->id, filmSecondOf (*their), true, ! soundsPlacedApart (their->id));

                    /*  AND WHERE A FADE HAS LEFT IT (BYB; audits 2026-12-24, AG4,
                        and 2026-12-26, B120): put up from its cue alone, a
                        backdrop faded out on the leader was up in full here.
                        Esc's own fade-out goes on to black when the leader's
                        does. */
                    const auto picture = std::find_if (at.pictures.begin(), at.pictures.end(),
                                                       [their] (const SeatedPicture& one) { return one.run == their->id; });

                    if (picture != at.pictures.end())
                        for (auto& job : showing)
                            if (job.self == their->id)
                            {
                                job.seated = picture->values;
                                job.seatedTick = at.tick;
                                job.rate = picture->speed;

                                /*  BUT ONE STILL IN ITS DELAY THERE comes up from its
                                    cue, as the leader's is about to (second reading
                                    2026-12-28, 2): what it says of its opacity is
                                    nought, and on its way to where it will be, and
                                    taken so the picture faded up here. */
                                if (const auto* run = runs.find (their->id);
                                    run != nullptr && their->launchTick != 0
                                      && (at.tick - their->launchTick - 1) * samplesPerTick < run->pictureDelay)
                                    std::erase_if (job.seated, [] (const SeatedPicture::Value& value)
                                                   { return value.property == static_cast<int> (video::Property::opacity); });

                                if (picture->endsAtTick >= 0)
                                {
                                    job.endsAtTick = std::max (picture->endsAtTick, tick + 1);
                                    job.fadeOutTicks = static_cast<int> (std::max<std::int64_t> (0, picture->endsAtTick - tick - videoLeadTicks()));
                                }
                            }
                }
                else if (their->kind == "osc")
                    seekCurves (their->id, their->position + secondsOf (since), tick);

                ontoItsStrip (*their);
                continue;
            }

            /*  A FADE OR A STOP CUE'S RUN carries on by its job, carried below;
                a memo, a start cue or a stop cue's own run that ends on the
                next tick ends on this machine's next tick, as the leader's
                does (`finishing`, carried); any other - a MIDI message, an OSC
                cue waiting for its device's answer - has nothing here to end
                it, and is made over and said: the leader's ends in moments,
                and the summary says so meanwhile. */
            const auto drivenByAFade = std::any_of (at.fades.begin(), at.fades.end(),
                                                    [their] (const FadeJob& job) { return job.self == their->id; })
                                         || std::any_of (at.pictureFades.begin(), at.pictureFades.end(),
                                                         [their] (const SeatedPictureFade& fade) { return fade.self == their->id; });
            const auto endsNextTick = std::find (at.finishing.begin(), at.finishing.end(), their->id)
                                        != at.finishing.end();

            createRun (their->id, their->cue, their->kind, their->parent);

            if (auto* made = runs.find (their->id))
            {
                made->preWaitTicks = ticksFor (numberOf (cueNode, "preWait"));
                made->postWaitTicks = ticksFor (numberOf (cueNode, "postWait"));

                if (drivenByAFade || endsNextTick)
                {
                    made->state = their->state;

                    if (endsNextTick)
                        finishing.push_back (their->id);
                }
                else
                {
                    made->state = runState::done;
                    made->endedAtTick = tick;
                    note ("cue " + their->cue + " (" + their->kind + ") is over here and still runs on the leader");
                }
            }

            ontoItsStrip (*their);
        }

        //----------------------------------------------------------------------
        /*  WHAT EACH RUN CARRIES THAT ITS CUE DOES NOT SAY, on every run the
            seat made or kept: its clocks, its rounds, its level, the hand on
            it, a held clip, a stop asked of it - and a sound, a film or curves
            kept, sought to the leader's playhead when more than two ticks out.
            Round the loop, inside a slice or curves that go round: a playhead
            read either side of the point where they do is not out.

            READ AS THE CHECK READS IT (`summaryNow`; proofread 2026-12-28,
            02-pair F3), or a Realign leaves what the check calls out. The hooks
            are left out on the tick a seat goes in, so every playhead here is of
            the tick before: that much added. And a sound on the leader's sample
            is ahead of the record clock by its lag: that taken off. Three ticks
            behind had read as two, for a lag of two; and with a lag of four a
            sound that was right was stopped and placed again at every seat. */
        const auto unread = currentTick > 0 ? std::max<std::int64_t> (0, tick - currentTick) : std::int64_t { 0 };

        const auto isOut = [&] (const Run& run, const pair::SeatedRun& their)
        {
            //  Of its slice, a sound's count goes up whichever way the file is read; anything else goes its own way.
            const auto sliced = run.kind == "media" && run.range >= 0 && run.range == their.range;
            const auto paceOf = [&run, sliced] (double rate)
            {
                return run.kind != "media" && run.kind != "video" ? 1.0 : sliced ? std::abs (rate) : rate;
            };

            const auto there = (sliced ? their.slicePlayed : their.position) + secondsOf (since) * paceOf (their.rate);
            auto here = atItsTick (run, sliced ? run.slicePlayed : run.position, playheadsBehind)
                          + secondsOf (unread) * paceOf (run.rateNow) - leadOf (run);

            //  A sound the record clock has not reached the start of yet is at its start, as the leader's reads.
            if (run.kind == "media" && paceOf (run.rateNow) > 0.0)
                here = std::max (here, sliced ? 0.0 : run.positionOrigin);

            auto out = std::abs (here - there);
            auto length = 0.0;

            if (run.kind == "osc")
            {
                for (const auto& job : curving)
                    if (job.self == run.id && job.loop)
                        length = job.duration;
            }
            else if (run.range >= 0 && run.range == their.range)
            {
                const auto ranges = rangesOf (document.findById (run.cue));

                if (static_cast<std::size_t> (run.range) < ranges.size() && ranges[static_cast<std::size_t> (run.range)].loops != 1)
                    length = sliced && run.passSamples > 0 && samplesPerTick > 0
                               ? static_cast<double> (run.passSamples) * tickSeconds / static_cast<double> (samplesPerTick)
                               : ranges[static_cast<std::size_t> (run.range)].out - ranges[static_cast<std::size_t> (run.range)].in;
            }

            if (length > 0.0)
            {
                out = std::fmod (out, length);
                out = std::min (out, length - out);
            }

            //  Two ticks exactly is not out, whatever the last digit of the sum.
            return out > secondsOf (pair::playheadToleranceTicks) + 1.0e-6;
        };

        for (const auto& their : at.runs)
        {
            auto* run = runs.find (their.id);

            if (run == nullptr || run->isFinished())
                continue;

            const auto sound = run->kind == "media" || run->kind == "mic";

            /*  AND ONE FIRED AGAIN WHICH HAS NO PLACE IN A FILE - a still, a
                title, a colour, a live input, a patch, a script (audit
                2026-12-26, B33): its age is counted from its launch, and from
                the seat's it stayed younger than the leader's for as long as it
                was up, both machines saying "not in step" and Realign changing
                nothing. A movie and curves are sought to theirs. */
            const auto noPlayhead = isProcessLike (run->kind)
                                      || (run->kind == "video" && textOf (document.findById (run->cue), "source") != "movie");

            if (! sound && (! refiredKind (their) || noPlayhead) && their.launchTick != 0)
                run->launchRequestedAtTick = their.launchTick;

            if (run->isWaiting())
            {
                run->dueTick = their.dueTick;
                run->postWaitBegan = their.postWaitBegan;
            }

            /*  WHEN IT WAS HEARD is this machine's own: a sound seated here is
                reported started when its launch is placed here, and a pause
                counts its playhead from that. */

            if (run->isGroup())
            {
                run->iteration = their.iteration;
                run->iterations = their.iterations;
                run->seed = their.seed;
                run->round = their.round;
                run->roundStartedAtTick = their.roundStartedTick;
                run->firstRoundAtTick = their.firstRoundTick;
                run->pruned = their.pruned;
                run->stopAfter = their.stopAfter;
                run->enterAt = their.enterAt;
                run->closing = their.closing;
                run->lostStrips = their.lostStrips;

                if (their.state == runState::stopping || their.state == runState::playing)
                    run->state = their.state;

                /*  AND WHERE A POOL IS (namespace draft §168, BQW), so the
                    follower's next press plays the member the leader's would -
                    the clip last started by its name here, the leader's members
                    being seated under their own names. */
                if (their.pool && run->pool.on)
                {
                    run->pool.next = their.poolNext;
                    run->pool.lastStarted = their.poolLastStarted;
                    run->pool.lastStartedCue = their.poolLastStartedCue;
                    run->pool.round = their.poolRound;
                }
            }

            run->ownLevel = their.ownLevel;
            run->levelTakenIn = their.levelTakenIn;
            run->trim = their.trim;
            run->held = their.held;
            run->heldBy = their.heldBy;
            run->solo = their.solo;
            run->moved = their.moved;
            run->stopAsked = their.stopAsked;
            run->stopEndsWait = their.stopEndsWait;
            run->skipFooter = their.skipFooter;
            run->killed = their.killed;
            run->asserted = their.asserted;
            run->advanceRequested = their.advanceRequested;
            run->advanceTo = their.advanceTo;
            run->goSerial = their.goSerial;

            /*  WHAT A PAD STARTED THAT IS NO SOUND - a scene, a patch, a script -
                stays asked for as long as it runs (`pressRun`): only a sound's launch
                and a picture coming up answer it. Not carried, it was one started on
                one machine and only armed on the other to every seat after the first,
                and was stopped and made again each time (second reading, 2026-12-28). */
            if (run->kind != "media" && run->kind != "mic" && run->kind != "video")
                run->launchRequested = their.launchRequested;

            if (their.state == runState::stopping && ! run->isGroup())
                run->state = runState::stopping;

            /*  A SOUND THAT STOOD, more than two ticks from where the leader's
                will be once the seat is applied: sought there, its voice
                stopped and asked for again on the same track. And one a film just
                made here started with it. Launched its own delay after the sample
                it is placed on (§70), it is sought that much further on. */
            const auto stood = kept.count (their.id) > 0;
            auto placedAfresh = false;

            if (run->kind == "media" && their.launched && ! stood)
            {
                /*  READ BEFORE IT IS COUNTED WITH (proofread 2026-12-28, A3): a
                    film's sound made just now had not been asked for its delay
                    yet, and was late by it. And one its scene lines up (§140) is
                    launched as much after its sample as its plugins are quick. */
                readDelay (*run);
                placedAfresh = filmSounds.count (their.id) > 0 || run->soundDelay > 0;
            }

            if (run->kind == "media" && their.launched && (placedAfresh || (stood && run->launchedAtSample > 0)))
            {
                const auto speed = std::abs (their.rate);
                const auto delay = audio != nullptr && audio->sampleRate() > 0
                                     ? static_cast<double> (run->soundDelay) / static_cast<double> (audio->sampleRate()) : 0.0;
                const auto then = furtherOn (rangesOf (document.findById (their.cue)), their.range, their.slicePlayed,
                                             their.position, playsOnFor (their, delay) * speed);

                /*  ONE THAT PLAYS ITS WHOLE FILE BACKWARDS IS LEFT, and said to
                    be out: a sound starts backwards from its end and nowhere
                    else, so a seek had it play the lot again (02-pair F6). */
                const auto moves = placedAfresh || ((run->direction > 0 || run->range >= 0) && isOut (*run, their));

                //  On the pass the leader's is on, which a seek inside a slice keeps.
                if (moves && then.range >= 0 && ! run->takenBack)
                {
                    run->range = then.range;
                    run->rangeIteration = then.pass;
                }

                if (moves && seekMedia (engine, tick, run->id, then.at, true))
                {
                    run->launchNotBefore = launchSample;
                    run->launchRequestedAtTick = tick + seatLeadTicks;
                    run->recordLag = recordLagSeconds (tick);
                    run->recordLagFixed = true;
                    run->seatSample = true;
                    run->seatTries = 0;
                    run->seatAskedSample = audio != nullptr ? audio->samplesElapsed() : 0;

                    /*  AND STILL ON ITS WAY OUT, or on to its next slice (second
                        reading 2026-12-28, 1). A seek takes back what was asked of
                        a sound, since a hand that moves one wants it there; this
                        one only puts it where the leader's is, and one fading out
                        there read as playing here until it had gone. */
                    run->stopAsked = their.stopAsked;
                    run->stopEndsWait = their.stopEndsWait;
                    run->advanceRequested = their.advanceRequested && then.range == their.range;

                    if (their.state == runState::stopping)
                        run->state = runState::stopping;
                }
            }

            /*  A FILM THAT STOOD (audit 2026-12-27, pair-2), to the second the
                leader's will be at as its step is placed, as one fired again is
                (above); its own sounds stood too, and are judged as sounds. Not
                one at its end, nor one waiting for its sounds since a seek. */
            if (kept.count (their.id) > 0 && run->kind == "video")
            {
                const auto film = std::find_if (showing.begin(), showing.end(), [&their] (const VideoJob& job)
                                                { return job.self == their.id && job.movie; });

                if (film != showing.end() && film->placed && ! film->removed && ! film->movieEnded && film->soundsSought.empty()
                      && isOut (*run, their))
                    seekMovie (engine, tick, run->id, filmSecondOf (their), true, false);
            }

            //  And curves, on the pass the leader's are on.
            if (kept.count (their.id) > 0 && run->kind == "osc" && isCurving (run->id))
                if (isOut (*run, their))
                {
                    auto passes = 0.0;

                    for (const auto& job : curving)
                        if (job.self == run->id && job.loop && their.iteration > 1)
                            passes = static_cast<double> (their.iteration - 1) * job.duration;

                    seekCurves (run->id, passes + their.position + secondsOf (since), tick);
                }

            /*  A CODE THAT STOOD (TC.7), out by as much: moved to the frame the
                leader's will have reached when this one is placed again, on the
                same sample a sound sought here launches on. */
            if (kept.count (their.id) > 0 && run->kind == "timecode" && their.startedTick != -1 && run->startedAtTick >= 0
                  && isOut (*run, their) && seekTimecode (run->id, their.position + secondsOf (lead)))
            {
                run->launchNotBefore = launchSample;
                run->recordLag = recordLagSeconds (tick);
                run->recordLagFixed = true;
                run->seatSample = true;
            }
        }

        //----------------------------------------------------------------------
        /*  THE JOBS, AS THE LEADER'S ARE: each scene's place among its members
            in place of what `seatPlan` worked out - a scene in its header or
            its footer, a sequence awaiting its third member, a round drawn -
            and every fade as far on as the leader's will be. */

        /*  THE MEMBER A SEQUENCE HAS ARMED AHEAD OF ITS TURN (namespace draft
            §69; proofread 2026-12-28, 02-pair F4), which no line of a position
            names though its run is among the runs: under the scene, armed,
            nobody having asked it to start and the scene not having taken it,
            while the member before it is still the one awaited. A seat that did
            not know it had a second one armed, and played the member twice. */
        const auto aheadIn = [&] (const GroupJob& job) -> std::string
        {
            const auto* scene = runs.find (job.run);
            const auto* awaited = job.awaiting.empty() ? nullptr : runs.find (job.awaiting);

            if (scene == nullptr || awaited == nullptr || job.phase != groupPhase::members || job.codeSample != 0
                  || ! isAutoSequence (groupMode (document.findById (scene->cue))))
                return {};

            for (const auto& run : at.runs)
                if (run.parent == job.run && armedAhead (run) && ! job.hasTaken (run.id) && runs.find (run.id) != nullptr
                      && (job.nextMember < job.phaseCues.size() ? run.cue == job.phaseCues[job.nextMember]
                                                                : run.cue != awaited->cue))      // the next round's first
                    return run.cue;

            return {};
        };

        for (const auto& theirJob : at.groups)
        {
            if (runs.find (theirJob.run) == nullptr)
                continue;

            auto job = theirJob;
            job.aheadCue = aheadIn (theirJob);

            GroupJob* mine = nullptr;

            for (auto& candidate : scheduled)
                if (! candidate.retired && candidate.run == job.run)
                {
                    if (mine != nullptr)
                        mine->retired = true;

                    mine = &candidate;
                }

            if (mine == nullptr)
            {
                scheduled.push_back (job);
                continue;
            }

            *mine = job;
            mine->retired = false;
        }

        running.clear();

        for (auto job : at.fades)
        {
            const auto held = job.heldRun();

            /*  A SCENE PUT PART WAY DOWN A FADE OF ITS OWN is at nought without it
                (audit 2027-01-02, C56), as a load into one has it: what a hand moving it
                out of the fade gives back. The fade says so by being shorter than its
                cue's; no line of a position does. */
            if (auto* scene = held.empty() ? nullptr : runs.find (held);
                scene != nullptr && scene->isGroup() && ! job.movesRate && job.move.empty())
                if (const auto* fade = std::as_const (runs).find (job.self); fade != nullptr && fade->parent == held
                      && job.ticksTotal < ticksFor (numberOf (document.findById (fade->cue), "duration")))
                    scene->levelBeforeOwnFade = 0.0;

            if ((! held.empty() && runs.find (held) == nullptr)
                  || (job.reportsSelf && ! job.self.empty() && runs.find (job.self) == nullptr))
                continue;

            job.ticksDone = std::min (job.ticksTotal, job.ticksDone + static_cast<int> (since));

            if (! job.dca.empty() && dcas != nullptr)
                job.handSerial = dcas->handSerialOf (job.dca);

            running.push_back (std::move (job));
        }

        /*  AND EACH FADE OF A PICTURE (BYB), as far on as the leader's: its first
            tick is the leader's on this machine's clock, so it is where that says.
            One this machine has already, on a picture that stood, goes on. */
        for (const auto& theirFade : at.pictureFades)
        {
            const auto mine = std::any_of (videoFades.begin(), videoFades.end(), [&theirFade] (const VideoFade& fade)
                                           { return ! fade.done && fade.target == theirFade.target && fade.self == theirFade.self
                                                      && fade.startTick == theirFade.startTick; })
                                || (kept.count (theirFade.target) > 0
                                      && std::any_of (videoFades.begin(), videoFades.end(), [&theirFade] (const VideoFade& fade)
                                                      { return ! fade.done && fade.target == theirFade.target && fade.self == theirFade.self; }));

            if (mine || runs.find (theirFade.target) == nullptr || (! theirFade.putBack && runs.find (theirFade.self) == nullptr))
                continue;

            VideoFade fade;
            fade.self = theirFade.self;
            fade.target = theirFade.target;
            fade.movesRate = theirFade.movesRate;
            fade.rateFrom = theirFade.rateFrom;
            fade.rateTo = theirFade.rateTo;
            fade.startTick = theirFade.startTick;
            fade.ticks = theirFade.ticks;
            fade.shape = theirFade.shape;
            fade.stopWhenDone = theirFade.stopWhenDone;
            fade.begun = theirFade.begun;
            fade.putBack = theirFade.putBack;
            fade.reports = theirFade.reports;

            for (const auto& move : theirFade.moves)
            {
                const auto property = static_cast<video::Property> (move.property);
                fade.to.push_back ({ property, move.to });
                fade.from[static_cast<std::size_t> (property)] = move.from;
            }

            /*  STILL ON ITS OWN WAY UP (proofread 2026-12-28, 02-pair F7): one that
                came up under its scene's fade-out rises over its fade-in as it goes
                down with it (audit 2026-12-27, cue-7), and no line says so. What
                the leader shows of it, against what the fade alone would leave, is
                how far up it had got: taken for all the way, it jumped here to as
                bright as the scene. */
            const auto shown = std::find_if (showing.begin(), showing.end(),
                                             [&theirFade] (const VideoJob& job) { return job.self == theirFade.target; });
            const auto picture = std::find_if (at.pictures.begin(), at.pictures.end(),
                                               [&theirFade] (const SeatedPicture& one) { return one.run == theirFade.target; });

            if (shown != showing.end() && picture != at.pictures.end() && fade.begun && ! fade.reports && ! fade.putBack
                  && fade.to.size() == 1 && fade.to.front().first == video::Property::opacity)
            {
                const auto* value = picture->valueOf (static_cast<int> (video::Property::opacity));
                const auto over = ticksFor (shown->fadeInSeconds);
                const auto alone = opacityOf (fade, at.tick);

                if (value != nullptr && value->endTick == 0 && over > 0 && alone > 1.0e-6)
                    if (const auto risen = std::llround (value->now / alone * static_cast<double> (over)); risen < over)
                    {
                        fade.risesFrom = at.tick - std::max<std::int64_t> (0, risen);
                        fade.risesOver = over;
                    }
            }

            videoFades.push_back (std::move (fade));
        }

        /*  AND THE PICTURES LIE AS THE LEADER'S DO (audit 2027-01-02, C22), the ones
            just made among those that stood: a backdrop put up again at a Realign came
            up over the title. One the leader has on its way up, and no line says so, is
            over what came up before its GO there. Told to the renderer where a picture
            that is up changes place. */
        {
            const auto launchOf = [&theirs] (const std::string& id)
            {
                const auto found = theirs.find (id);
                return found != theirs.end() && found->second->launchTick != 0 ? found->second->launchTick
                                                                               : std::numeric_limits<std::int64_t>::max();
            };

            //  One that Esc is taking down is still seen.
            const auto isUp = [tick] (const VideoJob& job) { return ! job.removed || job.endsAtTick > tick; };
            std::vector<VideoJob*> lying, others;

            for (const auto& picture : at.pictures)
                for (auto& job : showing)
                    if (job.self == picture.run && isUp (job))
                        lying.push_back (&job);

            for (auto& job : showing)
                if (isUp (job) && std::find (lying.begin(), lying.end(), &job) == lying.end())
                    others.push_back (&job);

            std::stable_sort (others.begin(), others.end(), [] (const VideoJob* a, const VideoJob* b) { return a->spec.order < b->spec.order; });

            for (auto* job : others)
            {
                const auto beneath = std::find_if (lying.rbegin(), lying.rend(),
                                                 [&] (const VideoJob* other) { return launchOf (other->self) <= launchOf (job->self); });
                lying.insert (beneath.base(), job);
            }

            if (std::adjacent_find (lying.begin(), lying.end(), [] (const VideoJob* a, const VideoJob* b)
                                    { return a->spec.order >= b->spec.order; }) != lying.end())
                for (auto* job : lying)
                {
                    job->spec.order = videoOrder += videoOrderStep;

                    if (job->placed && videoSink != nullptr)
                        videoSink->restate (job->spec);
                }
        }

        //  And the cues that end with the last of those: a scene's, with no fade of the scene left (A4).
        endsWithItsPictures.clear();

        for (const auto& theirFade : at.pictureFades)
            if (! theirFade.putBack
                  && std::none_of (at.pictureFades.begin(), at.pictureFades.end(), [&theirFade] (const SeatedPictureFade& other)
                                   { return other.self == theirFade.self && other.reports; })
                  && std::none_of (at.fades.begin(), at.fades.end(), [&theirFade] (const FadeJob& job)
                                   { return job.self == theirFade.self; }))
                endsWithItsPictures.insert (theirFade.self);

        //----------------------------------------------------------------------
        //  TONIGHT'S NUMBERS THAT ARE NOT THE SHOW'S.
        if (dcas != nullptr)
        {
            dcas->clear();

            for (const auto& [dca, trim] : at.dcas)
                dcas->set (dca, trim);
        }

        if (liveLayerToSeat != nullptr)
            liveLayerToSeat->replaceBy (at.live);

        //  The beat grid, the leader's, on this machine's clock already (B121).
        grid.anchored = at.grid.anchored;
        grid.tempoSet = at.grid.tempoSet;
        grid.anchorTick = at.grid.anchorTick;
        grid.clock = at.grid.clock;
        grid.anchorRun = at.grid.anchorRun;
        grid.anchorSample = at.grid.anchorSample == 0 ? noSample : at.grid.anchorSample;

        for (const auto& [runId, place] : at.onGrid)
            if (auto* run = runs.find (runId))
            {
                run->quantise = place.quantise;
                run->gridBeat = place.beat;
                run->onGrid = place.onGrid;
                run->anchorsGrid = place.anchors;
            }

        for (auto& [auxId, state] : auxes)
            if (at.auxMoved.count (auxId) == 0)
                state.moved.clear();

        for (const auto& [auxId, moved] : at.auxMoved)
            auxes[auxId].moved = moved;

        ++auxMovedRevision;

        /*  THE CODES' MAPS, THE LEADER'S (TG.5), their samples on this
            machine's clock already - the follower moved them with the ticks -
            in place of whatever this machine had: its own watchers' turns are
            the gate's while it follows, and the leader's from here on arrive as
            records. */
        codesHeard = at.codes;

        //  THE FIELDS, THE LEADER'S (61), in place of this machine's - a text cue up is drawn again.
        if (textFields != nullptr)
            textFields->replaceAll (at.fields);

        if (lanes != nullptr)
        {
            lanes->free();

            if (! at.laneCue.empty())
            {
                lanes->flip (at.laneCue);

                for (const auto& key : at.laneArmed)
                    lanes->setArmed (key, true);
            }
        }

        //----------------------------------------------------------------------
        /*  AND THE NAMES (AGE): the leader's salt and counts, less what its
            horizon made, which this machine's horizon now makes again under
            the same names. Last, since every run made above was counted. And the
            agent's steps, which a leader from before they were said says nothing
            of. */
        auto names = at.names;

        if (const auto counted = names.counts.extract (agentSteps))
            editable.seatAgentSteps (counted.mapped());

        //  But what a load has ready here was made by its record, and no horizon makes it again: counted, as the leader counts it.
        {
            std::set<std::string> left;

            for (const auto& run : runs.all())
                if (loaded.count (run.id) > 0
                      && ((! run.parent.empty() && left.count (run.parent) > 0) || (! run.isFinished() && run.onlyPrepared())))
                {
                    left.insert (run.id);
                    ++names.counts[{ RunNames::causeOf (run.parent, run.cue), run.cue }];
                }
        }

        namer.seat (std::move (names));

        /*  A SOUND THIS MACHINE CANNOT PLAY, said: its run is made as the
            leader's and fails here, `media-missing`, as `armMedia` judges it -
            the run is the leader's, and the summary says it is not playing. */
        if (audio != nullptr)
            for (const auto& their : at.runs)
                if (const auto* run = runs.find (their.id); run != nullptr && run->kind == "media" && ! their.isFinished())
                {
                    /*  Read from the locator, not asked of the disk (audit 2026-12-24, A7): a seat
                        is a tick. And from the cue where its run has not come to its arm: one still
                        in its wait was said to have no sound, a difference that was none. */
                    const auto file = run->media.empty() ? playedMediaOf (document.findById (run->cue), durations, renders).name : run->media;
                    const auto found = mediaFoundAt (file);

                    if (file.empty() || (! mediaFolder.empty() && found.known && ! found.there))
                        note ("cue " + their.cue + " has no sound to play here");
                }
    }
}

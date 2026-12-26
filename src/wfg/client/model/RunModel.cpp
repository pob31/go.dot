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

#include <wfg/client/model/RunModel.h>

#include <wfg/client/model/Rack.h>
#include <wfg/client/model/Text.h>
#include <wfg/client/model/TimeText.h>
#include <wfg/client/model/Timecode.h>
#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/tree/Node.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <limits>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace wfg::client::model
{
    namespace
    {
        /*  A run's parent chain cannot be longer than the show is deep, but a
            client reading a tree it did not build does not get to assume that:
            the same cap the cue list uses, for the same reason. */
        constexpr int deepestNesting = 64;

        std::string at (const tree::TreeSnapshot& snapshot,
                        const std::string& runId, const char* name)
        {
            return text (snapshot, "/godot/run/" + runId + "/" + name);
        }

        /*  Seconds with one decimal, written by hand rather than through a
            locale - the same rule the cue list's time columns follow, so the
            two panes spell a number the same way. */
        std::string seconds (const std::string& raw)
        {
            if (raw.empty())
                return {};

            const auto value = osc::parseDouble (raw);

            if (! value.has_value())
                return {};

            //  In the show's format (§151, BKM): `12.3`, or `0:12.3`.
            return readingTime (*value);
        }

        //  The separator the pane's words use between two readings: a middle dot, as UTF-8.
        constexpr const char* separator = " \xc2\xb7 ";

        /*  WHICH STRIP A SAMPLER MEMBER IS ON, counted from one as the panel
            and the hardware number it - "on 3" - and what that strip is doing
            when the run's own mark cannot say it (§16.7).

            WAITING IS SAID FIRST, because it is why nothing happens when the
            strip is pressed: a member waiting for its strip, or holding it and
            waiting for a voice, is `pending`, and the voice is named since it
            is the one wait the operator can end, by stopping something. After
            that, only the words a playing or armed mark would hide - held,
            stopping, closing - and only when this run is the strip's holder:
            a strip's word is about whoever holds it. */
        std::string memberWords (const tree::TreeSnapshot& snapshot, const std::string& runId,
                                 const std::string& stripId, const std::string& pending)
        {
            const auto slot = "/godot/slot/" + stripId + "/";
            const auto index = osc::parseDouble (text (snapshot, slot + "index"));

            auto line = index.has_value() ? "on " + std::to_string (static_cast<int> (*index) + 1)
                                          : std::string ("on a strip");

            if (! pending.empty())
            {
                const auto waits = words (pending);
                const auto forVoice = std::find (waits.begin(), waits.end(), "voice") != waits.end();

                /*  SAID AS WHAT IS WRONG, NOT AS A STATE (author, 2026-09-25:
                    "Sampler show 'on 2 - pending voice' No sound"). A member
                    waiting for a voice is waiting for a TRACK, and every one
                    the show has is sounding or held ready for GO - so the
                    words give the show's count, the number to raise (Show
                    settings, Outputs, how many cues can sound at once). A
                    member waiting for its strip is waiting for another
                    group's clip on it to end. */
                if (forVoice)
                {
                    const auto tracks = text (snapshot, "/godot/audio/tracks");

                    return line + separator + "no free track"
                           + (tracks.empty() ? std::string {} : std::string (separator) + "the show has " + tracks);
                }

                return line + separator + "waiting for the strip";
            }

            if (text (snapshot, slot + "holder") == runId)
            {
                const auto word = text (snapshot, slot + "word");

                if (word == "held" || word == "stopping" || word == "closing")
                    return line + separator + word;
            }

            return line;
        }
    }

    namespace
    {
        /*  WHY A PLAYING SCENE WILL NOT SCRUB, said (2026-10-05, namespace draft
            §30.6, S8). Asked only of a scene the engine says a seek would not
            move: the words come from what the cue is and where the run is, and
            the offer stays the engine's (`seekable`, K9). The em dash is UTF-8. */
        std::string refusalOf (const tree::TreeSnapshot& snapshot, const RunRow& row)
        {
            if (row.kind != "group" || row.state != "playing" || row.seekable)
                return {};

            const auto base = "/godot/cue/" + row.cueId + "/";
            const cue::GroupMode group { text (snapshot, base + "mode"), text (snapshot, base + "advance") };

            if (cue::isSampler (group))
                return "A sampler group is played by hand \xe2\x80\x94 it cannot be scrubbed";

            if (cue::isManual (group))
                return "A manual sequence is played by GO \xe2\x80\x94 it cannot be scrubbed";

            /*  A TIME GROUP IS PLAYED BY ITS CODE (namespace draft §60). Its row
                says the code it follows (TG.10), and a sentence for why it will
                not scrub was not among the words the author accepted, so it
                says nothing here rather than that its round never begins. */
            if (cue::isTimeGroup (group))
                return {};

            const auto phase = at (snapshot, row.id, "phase");

            if (phase == "header")
                return "Its header is playing \xe2\x80\x94 it can be scrubbed once the header is over";

            if (phase == "footer")
                return "Its footer is playing \xe2\x80\x94 it can no longer be scrubbed";

            return "It cannot be scrubbed until its round has begun";
        }

        /*  A PROCESS RUN'S WORDS (namespace draft §51): what its patch is doing -
            being opened, running behind, stuck - and when it runs, the last line
            it printed. A run that failed says what that means for Pd. */
        std::string processWords (const tree::TreeSnapshot& snapshot, const RunRow& row)
        {
            const auto base = "/godot/run/" + row.id + "/";

            //  A script stuck is ended (§66, AMQ); a patch holds Pd.
            if (row.error == "process-stuck")
                return row.kind == "script" ? "stuck - ended, and the rest run on"
                                            : "stuck - Pure Data is held until Go.dot starts again";
            if (row.error == "pd-held")
                return "not opened - another patch is stuck";

            const auto state = text (snapshot, base + "processState");

            if (state == "starting")
                return row.kind == "script" ? "starting its script" : "opening its patch";
            if (state == "stuck")
                return "stuck";
            if (state == "late")
                return "late - its last tick ran past the budget";

            if (const auto said = text (snapshot, base + "said"); ! said.empty())
                return said;

            return {};
        }

        /*  A MIC RUN'S WORDS (Phase 9b), read off the tree: its cue's channel
            by the name somebody gave it, its queue, and its state. */
        std::string micWords (const tree::TreeSnapshot& snapshot, const RunRow& row)
        {
            const auto channel = text (snapshot, "/godot/cue/" + row.cueId + "/channel");
            auto called = text (snapshot, "/godot/slot/" + channel + "/name");

            /*  A CHANNEL NOBODY NAMED, in a show from before channels were
                named when made (§143), by the name the Rack tab shows for it -
                never its identifier, which reads as a fault. */
            if (called.empty())
                for (const auto& declared : readRack (snapshot).channels)
                    if (declared.id == channel)
                        called = declared.name;

            if (! row.pending.empty())
                return "waiting for " + called;

            if (row.state == "stopping")
                return "ringing out";

            if (row.state == "playing" && ! called.empty())
                return "on " + called;

            return {};
        }
    }

    std::string samplerCounts (const std::vector<RunRow>& rows, const std::string& groupRunId)
    {
        if (groupRunId.empty())
            return {};

        auto armed = 0;
        auto waiting = 0;
        auto playing = 0;
        auto stopping = 0;

        for (const auto& row : rows)
        {
            if (row.parentRun != groupRunId)
                continue;

            if (! row.pending.empty())
                ++waiting;
            else if (row.state == "armed")
                ++armed;
            else if (row.state == "stopping")
                ++stopping;
            else if (row.state == "waiting" || row.state == "playing" || row.state == "postWait")
                ++playing;
        }

        std::string line;

        const auto count = [&line] (const char* word, int howMany)
        {
            if (howMany == 0)
                return;

            if (! line.empty())
                line += separator;

            line += word;
            line += ' ';
            line += std::to_string (howMany);
        };

        count ("armed", armed);
        count ("pending", waiting);
        count ("playing", playing);
        count ("stopping", stopping);

        return line;
    }

    StripSpan stripSpan (const RunRow& row, double fileLength)
    {
        if (row.kind == "group")
        {
            if (row.roundLength > 0.0)
                return { row.roundFrom, row.roundFrom + row.roundLength };

            return {};
        }

        if (row.playTo > row.playFrom)
            return { row.playFrom, row.playTo };

        return { 0.0, std::max (0.0, fileLength) };
    }

    std::string countWords (const RunRow& row)
    {
        //  For ever, as the PRD's own "N or infinite" writes it.
        const auto ofHowMany = [] (int count)
        {
            return count > 0 ? std::to_string (count) : std::string ("\xe2\x88\x9e");
        };

        if (row.kind == "group")
        {
            if (row.iteration < 1 || row.iterations == 1)
                return {};

            return "round " + std::to_string (row.iteration) + "/" + ofHowMany (row.iterations);
        }

        if (row.rangeIndex < 0 || row.rangeIteration < 1
             || static_cast<std::size_t> (row.rangeIndex) >= row.ranges.size())
            return {};

        const auto loops = row.ranges[static_cast<std::size_t> (row.rangeIndex)].loops;

        if (row.ranges.size() < 2 && loops == 1)
            return {};

        return "R" + std::to_string (row.rangeIndex + 1) + " "
               + std::to_string (row.rangeIteration) + "/" + ofHowMany (loops);
    }

    std::string RunRow::mark() const
    {
        if (state == "playing") return "▶";    // a filled triangle: sounding
        if (state == "armed")   return "○";    // a ring: ready, not let go

        return {};
    }

    bool CueErrorLog::observe (const std::vector<RunRow>& rows)
    {
        bool changed = false;
        std::set<std::string> present;
        for (const auto& row : rows)
        {
            present.insert (row.id);
            if (! row.error.empty() && seen[row.id].insert (row.error).second)
            { entries.push_back (row); changed = true; }
        }
        for (auto it = seen.begin(); it != seen.end();)
            if (present.count (it->first) == 0) it = seen.erase (it);
            else ++it;
        return changed;
    }

    bool RunRow::held() const noexcept
    {
        return seekable && ! launched() && state != "failed";
    }

    bool RunRow::launched() const noexcept
    {
        /*  The four states before a launch, named rather than inferred: a run
            that has not been let go has no position to report, and drawing the
            zero it publishes would be drawing a time nothing happened at. */
        return state != "preparing" && state != "waiting"
            && state != "armed" && state != "failed";
    }

    std::string RunRow::clockWords() const
    {
        /*  THE CODE'S OWN LABEL, never its seconds: an operator reading a
            timecode run is reading what the desk chasing it reads (§59). */
        if (kind == "timecode" && ! timecode.empty() && launched())
            return timecode;

        return position;
    }

    namespace
    {
        struct Count
        {
            double elapsed = 0.0;
            std::optional<double> remaining;
        };

        /*  HOW FAR IT HAS GOT AND HOW FAR IS LEFT, in seconds of its file (§151, BKO). */
        std::optional<Count> countOf (const RunRow& row)
        {
            if (row.isWaiting())
            {
                if (! (row.waitTotal > 0.0))
                    return std::nullopt;

                return Count { std::max (0.0, row.waitTotal - row.remaining), std::max (0.0, row.remaining) };
            }

            if (! row.launched() || row.position.empty())
                return std::nullopt;

            if (row.kind == "timecode")
            {
                Count count { std::max (0.0, row.seconds), std::nullopt };

                if (row.length > 0.0)
                    count.remaining = std::max (0.0, row.length - row.seconds);

                return count;
            }

            if (row.file.empty())
                return std::nullopt;

            if (row.ranges.empty())
            {
                //  BACKWARDS IT STARTS AT THE END (audit 2026-12-26, B160): elapsed is what is above it, remaining what is below.
                if (row.rate < 0.0)
                    return Count { row.playTo > 0.0 ? std::max (0.0, row.playTo - row.seconds) : 0.0,
                                   std::max (0.0, row.seconds - row.playFrom) };

                Count count { std::max (0.0, row.seconds - row.playFrom), std::nullopt };

                if (row.playTo > 0.0)
                    count.remaining = std::max (0.0, row.playTo - row.seconds);

                return count;
            }

            const auto current = row.rangeIndex;

            if (current < 0 || static_cast<std::size_t> (current) >= row.ranges.size())
                return std::nullopt;

            const auto pass = std::max (row.rangeIteration, 1);
            const auto& here = row.ranges[static_cast<std::size_t> (current)];
            const auto length = std::max (0.0, here.length());

            //  A bouncing range goes back on its even passes (§41).
            const auto back = (here.pingPong && pass % 2 == 0) != (row.rate < 0.0);
            const auto into = std::clamp (back ? here.out - row.seconds : row.seconds - here.in, 0.0, length);

            Count count;
            auto forever = false;
            double before = 0.0;
            double after = 0.0;

            for (std::size_t at = 0; at < row.ranges.size(); ++at)
            {
                const auto& range = row.ranges[at];
                const auto whole = std::max (0.0, range.length()) * std::max (range.loops, 1);

                if (static_cast<int> (at) < current)
                    before += whole;
                else if (static_cast<int> (at) > current)
                {
                    forever = forever || range.loops == 0;
                    after += whole;
                }
            }

            count.elapsed = before + static_cast<double> (pass - 1) * length + into;

            if (here.loops == 0 || forever)
                return count;

            count.remaining = static_cast<double> (std::max (here.loops - pass, 0)) * length + (length - into) + after;
            return count;
        }

        //  The run's speed, as a size: a file's seconds over the room's.
        std::optional<double> speedOf (const RunRow& row)
        {
            if (row.isWaiting() || row.kind == "timecode")
                return 1.0;

            const auto size = std::abs (row.rate);
            return size > 0.0 ? std::optional<double> (size) : std::nullopt;
        }
    }

    std::string runWarningWords (const std::string& warning)
    {
        if (warning == "not-sent")          return "not sent: sending is off";
        if (warning == "no-channel")        return "without its rack channel";
        if (warning == "left-to-operator")  return "not sent: left to its operator after Doh!";
        if (warning == "sought")            return "moved to where the code is";
        return {};
    }

    std::optional<double> RunRow::elapsedSeconds() const
    {
        const auto count = countOf (*this);
        const auto speed = speedOf (*this);

        if (! count.has_value() || ! speed.has_value())
            return std::nullopt;

        return count->elapsed / *speed;
    }

    std::optional<double> RunRow::remainingSeconds() const
    {
        const auto count = countOf (*this);
        const auto speed = speedOf (*this);

        if (! count.has_value() || ! speed.has_value() || ! count->remaining.has_value())
            return std::nullopt;

        return *count->remaining / *speed;
    }

    std::string RunRow::elapsedWords() const
    {
        //  A code's own label, never its seconds (§59).
        if (kind == "timecode" && ! timecode.empty() && launched())
            return timecode;

        if (const auto elapsed = elapsedSeconds())
            return readingTime (*elapsed);

        return clockWords();
    }

    std::string RunRow::remainingWords() const
    {
        if (const auto left = remainingSeconds())
            return "\xe2\x88\x92" + readingTime (*left);       // a minus sign, U+2212

        return {};
    }

    bool RunRow::isWaiting() const noexcept
    {
        /*  The two states a run can be counted down in. They are the same
            question from where an operator sits - how long until this does the
            next thing - so they are drawn alike and only the state word says
            which end of the cue it is. */
        return state == "waiting" || state == "postWait";
    }

    /*  THE PANE IN THE ORDER THINGS HAPPENED, with each parent's children
        kept under it. A depth-first walk of the parent chains, siblings
        sorted by when they started and the not-yet-started last, which is
        where the next cue belongs.

        STABLE WITHIN A TIE, so two runs that a single GO started keep the
        order the engine made them in - which is the order their cues are
        written in, and the only tie-break that is not arbitrary. */
    std::vector<RunRow> inShowOrder (const std::vector<RunRow>& rows)
    {
        std::unordered_map<std::string, std::vector<std::size_t>> childrenOfRun;
        std::vector<std::size_t> roots;

        std::unordered_map<std::string, std::size_t> place;

        for (auto index = std::size_t { 0 }; index < rows.size(); ++index)
            place.emplace (rows[index].id, index);

        for (auto index = std::size_t { 0 }; index < rows.size(); ++index)
        {
            const auto parent = rows[index].parentRun;

            /*  A PARENT THAT IS NOT HERE MAKES THIS ROW A ROOT, rather than a
                row nobody walks to. It happens whenever a preparation is
                dropped and something under it is not - and a run left out of
                this pane is a run nobody can kill. */
            if (parent.empty() || place.count (parent) == 0)
                roots.push_back (index);
            else
                childrenOfRun[parent].push_back (index);
        }

        const auto byStart = [&rows] (std::size_t a, std::size_t b)
        {
            /*  Nought is "not started", which sorts LAST rather than first
                - the whole point of the ordering, since that is the next
                cue and the operator's eye goes to the bottom for it. */
            const auto when = [&rows] (std::size_t index)
            {
                return rows[index].started > 0 ? rows[index].started
                                               : std::numeric_limits<std::int64_t>::max();
            };

            return when (a) < when (b);
        };

        std::stable_sort (roots.begin(), roots.end(), byStart);

        for (auto& family : childrenOfRun)
            std::stable_sort (family.second.begin(), family.second.end(), byStart);

        std::vector<RunRow> out;
        out.reserve (rows.size());

        /*  Depth-first, and capped by the row count rather than trusted to
            terminate: a parent chain the engine never makes cyclic is
            still not something a client gets to ASSUME. */
        const auto walk = [&] (auto&& self, std::size_t index) -> void
        {
            if (out.size() >= rows.size())
                return;

            out.push_back (rows[index]);

            if (const auto kids = childrenOfRun.find (rows[index].id); kids != childrenOfRun.end())
                for (const auto child : kids->second)
                    self (self, child);
        };

        for (const auto root : roots)
            walk (walk, root);

        //  Anything a broken chain left out still gets drawn, index the end.
        return out.size() == rows.size() ? out : rows;
    }

    std::vector<RunRow> readRuns (const tree::TreeSnapshot& snapshot, long long clockMilliseconds)
    {
        setShownTimeFormat (timeFormatOf (snapshot));   // §151: the pane's clocks in the show's format

        const auto order = words (text (snapshot, "/godot/run/order"));

        std::vector<RunRow> rows;
        rows.reserve (order.size());

        /*  EVERY RANGE IN THE SHOW, GATHERED ONCE, and only when something
            with a file is actually running. `readRanges` walks the tree per
            cue, and this pass happens twenty-five times a second - so asking
            it per run would be exactly the per-row habit the boundary check
            was written to stop. Built lazily below, at most once per pass, and
            not at all on the ordinary pass where nothing is playing. */
        std::map<std::string, std::vector<RangeRow>> rangesOfCue;
        auto gathered = false;

        //  Parents first, so a depth can be walked without re-reading the tree.
        std::unordered_map<std::string, std::string> parentOf;

        //  The sampler groups' runs, counted once every member has been read.
        std::set<std::string> samplerGroups;

        for (const auto& id : order)
            parentOf.emplace (id, at (snapshot, id, "parent"));

        //  The cue a surface's rotaries are aimed at, read once for the pass.
        const auto aim = text (snapshot, "/godot/surface/aim");

        for (const auto& id : order)
        {
            RunRow row;
            row.id = id;
            row.cueId = at (snapshot, id, "cue");
            row.kind = at (snapshot, id, "kind");
            row.state = at (snapshot, id, "state");
            row.error = at (snapshot, id, "error");
            row.warning = at (snapshot, id, "warning");
            row.round = at (snapshot, id, "round");
            row.pruned = ! at (snapshot, id, "pruned").empty()
                      && at (snapshot, id, "pruned") != "false";
            row.asserted = flag (snapshot, "/godot/run/" + id + "/asserted") == Flag::yes;

            /*  WHETHER A SEEK WOULD MOVE IT, as the ENGINE says (K9, 2026-10-02,
                namespace draft §23.18). This read the cue's mode and offered a
                scrub on every timeline and every sequence that advances by
                itself - and the engine moved none that loops, shuffles, plays
                some of its members or has a header, so the head the hand
                dragged went back. The rule now lives in one place, the
                engine's, and the console reads the same node. */
            row.seekable = flag (snapshot, "/godot/run/" + id + "/seekable") == Flag::yes;

            /*  AND THE ROUND IT IS HELD TO, and which round of how many
                (2026-10-05, namespace draft §30.6, S8). */
            row.roundFrom = osc::parseDouble (at (snapshot, id, "roundFrom")).value_or (0.0);
            row.roundLength = osc::parseDouble (at (snapshot, id, "roundLength")).value_or (0.0);
            row.iteration = static_cast<int> (osc::parseDouble (at (snapshot, id, "iteration")).value_or (0.0));
            row.iterations = static_cast<int> (osc::parseDouble (at (snapshot, id, "iterations")).value_or (1.0));

            if (row.kind == "group" && ! row.cueId.empty()
                 && cue::isSampler (cue::GroupMode { text (snapshot, "/godot/cue/" + row.cueId + "/mode"), {} }))
                samplerGroups.insert (id);

            /*  WHAT IT IS WAITING FOR, and for a sampler member the strip it
                is on - read for every run, since a run is a member of a sampler
                group exactly when the engine has put a strip on it. */
            row.pending = at (snapshot, id, "pending");

            if (const auto strip = at (snapshot, id, "strip"); ! strip.empty())
            {
                row.samplerWords = memberWords (snapshot, id, strip, row.pending);

                /*  A POOL SAYS HOW MANY CLIPS IT HOLDS AND WHICH PLAYS NEXT
                    (namespace draft §168): its run's `round` is every member
                    once, the next first, as the engine reads it. */
                if (row.kind == "group" && ! row.cueId.empty()
                     && cue::isPool (cue::GroupMode { text (snapshot, "/godot/cue/" + row.cueId + "/mode"), {} }))
                    if (const auto upcoming = words (row.round); ! upcoming.empty())
                        row.samplerWords += std::string (separator) + std::to_string (upcoming.size())
                                            + (upcoming.size() == 1 ? " clip" : " clips") + separator
                                            + "next: " + shownCueName (snapshot, upcoming.front());
            }

            if (row.kind == "mic")
                row.liveWords = micWords (snapshot, row);

            if (row.kind == "process" || row.kind == "script")
                row.liveWords = processWords (snapshot, row);

            if (row.kind == "timecode")
                row.timecode = at (snapshot, id, "timecode");

            /*  A TIME GROUP'S RUN SAYS THE CODE IT FOLLOWS, and a member that
                chases how far out of step it is (namespace draft §60, TG.10):
                the source from the group's cue, its readouts from the show's
                `sync` rows - asked only for a time group, so a pane with none
                pays a string test - and the chase from the run's own two. */
            if (row.kind == "group" && ! row.cueId.empty())
            {
                const auto cue = "/godot/cue/" + row.cueId + "/";

                if (cue::isTimeGroup (cue::GroupMode { text (snapshot, cue + "mode"), {} }))
                {
                    const auto source = text (snapshot, cue + "timeSource");
                    const auto heard = source == "clock" ? SyncRow::CodeIn {}
                                                         : readCodeIn (snapshot, source == "mtc" ? "mtc" : "ltc");

                    row.liveWords = followsWords (source, heard, clockMilliseconds);
                }
            }

            if (const auto chase = chaseWords (at (snapshot, id, "chaseState"),
                                               osc::parseDouble (at (snapshot, id, "chaseError")).value_or (0.0));
                ! chase.empty())
                row.liveWords = row.liveWords.empty() ? chase : row.liveWords + separator + chase;

            if (! row.cueId.empty())
                row.scrubRefusal = refusalOf (snapshot, row);

            if (const auto late = osc::parseDouble (at (snapshot, id, "late")); late.has_value())
                row.late = static_cast<int> (*late);

            /*  THE CUE'S NAME, not the run's identifier: a run id is eight
                characters the engine drew and nobody recognises, and what an
                operator is looking for in this pane is which cue that is. */
            if (! row.cueId.empty())
                row.cueName = shownCueName (snapshot, row.cueId);

            row.aimed = ! row.cueId.empty() && row.cueId == aim;

            if (row.launched())
                row.position = seconds (at (snapshot, id, "position"));

            /*  THE NUMBERS THE BARS ARE DRAWN FROM, beside the words the row
                already reads. Asked of the CUE for what the document decided -
                the file's length, the waits somebody wrote - and of the RUN for
                where it has got to, which is the split §4.10 makes everywhere
                else in this tree. */
            if (const auto now = osc::parseDouble (at (snapshot, id, "position")); now.has_value())
                row.seconds = *now;

            if (const auto left = osc::parseDouble (at (snapshot, id, "remaining")); left.has_value())
                row.remaining = *left;

            if (const auto began = osc::parseDouble (at (snapshot, id, "started")); began.has_value())
                row.started = static_cast<std::int64_t> (*began);

            row.parentRun = at (snapshot, id, "parent");

            if (! row.cueId.empty())
            {
                const auto cue = "/godot/cue/" + row.cueId + "/";

                row.file = text (snapshot, cue + "file");

                if (const auto len = osc::parseDouble (text (snapshot, cue + "duration"));
                    len.has_value())
                {
                    row.length = *len;
                }

                /*  A TIMECODE CUE HAS NO `duration` BUT A `length` (§59): how
                    long its code runs, counted from its start as the run's
                    `position` is - so the bar is drawn against the same
                    seconds, a jump's offset and all. Nought runs until it is
                    stopped, and has no bar. */
                if (row.kind == "timecode")
                {
                    row.length = std::max (0.0, osc::parseDouble (text (snapshot, cue + "length")).value_or (0.0));
                    row.codeFrom = text (snapshot, cue + "from");
                    row.codeRate = text (snapshot, "/godot/sync/frameRate");
                }

                /*  AND THE STRETCH OF THE FILE IT PLAYS. Ranges first, and
                    the start offset when it has none: either way this is the
                    span the strip draws and the span the playhead is measured
                    against, so a looping slice is a visible jump rather than a
                    hair's movement at one end of a long picture. */
                if (! row.file.empty())
                {
                    if (! gathered)
                    {
                        rangesOfCue = rangesByCue (snapshot);
                        gathered = true;
                    }

                    if (const auto found = rangesOfCue.find (row.cueId);
                        found != rangesOfCue.end())
                    {
                        row.ranges = found->second;
                        endsAsPlayed (row.ranges, row.length);
                    }

                    row.playFrom = osc::parseDouble (text (snapshot, cue + "startOffset"))
                                     .value_or (0.0);
                    row.playTo = row.length;

                    for (std::size_t at = 0; at < row.ranges.size(); ++at)
                    {
                        const auto& range = row.ranges[at];

                        if (at == 0)
                        {
                            row.playFrom = range.in;
                            row.playTo = range.out;
                            continue;
                        }

                        row.playFrom = std::min (row.playFrom, range.in);
                        row.playTo = std::max (row.playTo, range.out);
                    }

                    /*  A SPAN OF NO LENGTH IS NO SPAN. A document that has a
                        range in-point past its out-point is one the engine
                        already warns about; the strip falls back to whatever
                        it knows rather than dividing by nought. */
                    if (! (row.playTo > row.playFrom))
                    {
                        row.playFrom = 0.0;
                        row.playTo = row.length;
                    }
                }

                if (const auto which = osc::parseDouble (at (snapshot, id, "range"));
                    which.has_value())
                {
                    row.rangeIndex = static_cast<int> (*which);
                }

                if (const auto pass = osc::parseDouble (at (snapshot, id, "rangeIteration"));
                    pass.has_value())
                {
                    row.rangeIteration = static_cast<int> (*pass);
                }

                if (const auto speed = osc::parseDouble (at (snapshot, id, "rate")); speed.has_value())
                    row.rate = *speed;

                /*  The wait it is IN, which is the only one worth a bar: the
                    two are the same question from where an operator sits, and
                    the state node is what tells them apart. */
                const auto which = row.state == "postWait" ? "postWait" : "preWait";

                if (const auto total = osc::parseDouble (text (snapshot, cue + which));
                    total.has_value())
                {
                    row.waitTotal = *total;
                }
            }

            for (auto up = parentOf.find (id);
                 up != parentOf.end() && ! up->second.empty() && row.depth < deepestNesting;
                 up = parentOf.find (up->second))
            {
                ++row.depth;
            }

            /*  A PREPARATION IS DRAWN, ring and all. It was hidden for one
                build and the author asked for it back (2026-09-18: "I don't
                mind seeing the armed, preloaded cues ready to fire"): a voice
                reserved for the next cue is something an operator wants to
                see is there. */
            rows.push_back (std::move (row));
        }

        /*  AND THE COUNTS, now that every member has been read: a group's
            words are about its children, and the children may come after it
            in the engine's order. */
        for (auto& row : rows)
            if (samplerGroups.count (row.id) != 0)
                row.samplerWords = samplerCounts (rows, row.id);

        return inShowOrder (rows);
    }
}

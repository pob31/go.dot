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

#pragma once

/*
    WHERE EVERY CUE SITS, AND WHEN - ONE ANSWER, ASKED BY EVERYTHING.

    Two things in this engine reason about when a cue is live by reading the
    document rather than by running it: PRD §3.9c's edit-time slot analysis,
    which asks whether two claims can overlap, and §3.13's state solver, which
    asks what is playing at a given position. They are the same question, and a
    second implementation of it would be a second thing to keep correct - with
    the failure arriving as a slot warning that disagrees with a load-to-time
    about the same show.

    So this is the walk, and both of them ask it.

    WHAT IT ANSWERS. Every cue in every list gets a ROW - its position in
    document order, header then members then footer - and, where the document
    makes it knowable, a pair of SECONDS from the entry of the chain it is in.
    Groups get an EXTENT, the rows they span, and whether they end on their own.

    THE TWO COORDINATES, AND WHY THERE ARE TWO. A manual cue list has no time in
    it: between one GO and the next there is a person, and a person is not a
    duration. So across a manual boundary the honest coordinate is the row.
    Inside a timeline group or an automatic sequence there is no person, so
    offsets and durations are exact and the walk computes seconds.

    A CHAIN IS TIMED ONLY WHEN NOTHING IN THE WAY OF THE ARITHMETIC IS UNKNOWN:
    a timeline group or an automatic sequence, one round, every member played,
    in the written order, and no header - a header runs before the members and
    blocks, so its length would shift every member after it, and a header is
    exactly where an operator-paced cue turns up. A footer is not in the way: it
    runs after every member.

    AND A LENGTH THAT IS NOT KNOWN MAKES ITS CUE UNTIMED rather than
    instantaneous. An interval with one end is not an interval: compared as
    empty it would prove that nothing ever overlaps it, which is the one thing
    neither caller is allowed to conclude.

    THREADING: none of its own. Built on the tick thread by whoever owns the
    document, or on any thread at all by `wfg validate`, which has no engine.
*/

#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/cue/PlayedMedia.h>
#include <wfg/engine/document/LevelLane.h>
#include <wfg/engine/document/Schema.h>
#include <wfg/engine/osc/OscValue.h>

#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wfg::doc { class ShowDocument; }

namespace wfg::cue
{
    inline const juce::Identifier idProperty { "id" };

    inline bool isCueElement (const juce::String& element) noexcept
    {
        return element == "Cue"  || element == "Group" || element == "Media"
            || element == "Mic"  || element == "Video" || element == "Fade"
            || element == "Transport" || element == "Osc" || element == "Midi"
            || element == "Start" || element == "Process" || element == "Timecode"
            || element == "Script" || element == "Radio";
    }

    //======================================================================
    /*  A value out of the document, or the schema's default where the
        attribute is absent.

        NOT `ShowDocument::getAttribute`, although that gives the same
        answer: it addresses by identifier, and finding an identifier is a
        depth-first walk of the whole show. This analysis is already
        standing on the node, and it reads a dozen attributes per cue over
        hundreds of cues - which through the address door would be a
        quadratic walk of the show every time somebody moved a cue.

        The defaults still come from the parameter table, so a row that
        changes its default there changes it here, and there is no second
        list of what a group's `mode` is when nobody wrote one down. */
    class Reader
    {
    public:
        Reader()
        {
            /*  AND THE ROUTING'S OWNERS, since 2026-09-18. `resolveRouting` read
                a bus's and a slot's width and first channel straight off the
                tree, and the canonical writer omits an attribute that equals
                its default - a slot one channel wide is written with no width
                at all - so a show that had been SAVED and reopened refused
                every feed in it as `bad-route`. Found on a recovered show,
                which is the same writer. The defaults come from here now, as
                every cue's do. */
            for (const auto* owner : { "cue", "group", "sound", "media", "mic", "input", "range", "fx", "plugin", "fade",
                                       "transport", "feed", "insert", "send",
                                       "bus", "processorInput", "rackChannel",
                                       /*  An OSC cue's further messages and its curves
                                           (namespace draft 45): a curve on the first
                                           value carries no `arg` once saved. */
                                       "message", "curve",
                                       //  What a cue's DCA mark carries (namespace draft §50).
                                       "mark",
                                       //  A process cue's patch (namespace draft §51).
                                       "process",
                                       //  A script cue's language and source (namespace draft §66).
                                       "script",
                                       //  A radio cue's receiver and channel (namespace draft §161).
                                       "radio",
                                       //  A timecode cue's start and length (namespace draft §59).
                                       "timecode",
                                       //  A time group's member: its start and its chase (§60).
                                       "timed",
                                       /*  An OSC cue's own row and a MIDI cue's (namespace draft
                                           §115): the solver reads a MIDI cue's channel, its type
                                           and its fade, whose defaults are not nought. */
                                       "osc", "midi",
                                       /*  A movie's speed, whose default is one (second reading
                                           2026-12-28): read as nought, a movie nobody had slowed
                                           had no length, and nothing after it had a second. */
                                       "video" })
                for (const auto* row : doc::Schema::rowsForOwner (owner))
                    defaults[std::string (owner) + "/" + std::string (row->name)]
                        = std::string (row->defaultText);
        }

        std::string text (const juce::ValueTree& node,
                          std::string_view owner, const char* name) const
        {
            const juce::Identifier property { name };

            if (node.hasProperty (property))
                return node[property].toString().toStdString();

            const auto found = defaults.find (std::string (owner) + "/" + name);
            return found != defaults.end() ? found->second : std::string {};
        }

        double number (const juce::ValueTree& node,
                       std::string_view owner, const char* name) const
        {
            const juce::Identifier property { name };

            /*  Straight off the `var` when it is there, because the write
                choke point guarantees the stored type - and a round trip
                through text would be a locale question this project has
                two ctest entries about. */
            if (node.hasProperty (property))
                return static_cast<double> (node[property]);

            return osc::parseDouble (text (node, owner, name)).value_or (0.0);
        }

        int integer (const juce::ValueTree& node,
                     std::string_view owner, const char* name) const
        {
            return static_cast<int> (number (node, owner, name));
        }

        /*  A group's two words, for the questions GroupMode.h names (namespace
            draft §60, TG.2): the walk and the solver ask what a group IS, never
            what its words spell. */
        GroupMode groupMode (const juce::ValueTree& group) const
        {
            return { text (group, "group", "mode"), text (group, "group", "advance") };
        }

        bool flag (const juce::ValueTree& node,
                   std::string_view owner, const char* name) const
        {
            const juce::Identifier property { name };

            if (owner == "cue" && std::string_view (name) == "enabled" && ! switched.empty())
                if (const auto found = switched.find (node[idProperty].toString().toStdString());
                    found != switched.end())
                    return found->second;

            if (node.hasProperty (property))
                return static_cast<bool> (node[property]);

            return text (node, owner, name) == "true";
        }

        /*  WHAT THE ENABLE AND DISABLE CUES A WALK HAS PASSED HAVE SWITCHED
            (namespace draft §27, PK). A solve reads the show and works the
            switches out from it, so it never asks a cue's live `override` mark:
            it is told each cue it walks past, in order, and from then on
            `flag (…, "cue", "enabled")` answers what those cues said, the
            file's `enabled` otherwise.

            IN ORDER, AND NOT THE ANSWER AT THE END. A disable stops nothing
            (PQ): a bed fired at cue 5 and disabled at cue 8 is still playing
            at cue 12, so the pass that asks about cue 5 must ask before it has
            walked past cue 8. Each pass starts from `forgetSwitches`.

            The shared reader of the per-tick questions is never told, so it
            reads the file, as it did. */
        void pass (const juce::ValueTree& node) const
        {
            if (node.getType().toString() != "Transport" || ! flag (node, "cue", "enabled"))
                return;

            const auto verb = text (node, "transport", "verb");

            if (verb != "enable" && verb != "disable")
                return;

            if (const auto target = text (node, "transport", "target"); ! target.empty())
                switched[target] = verb == "enable";
        }

        void forgetSwitches() const { switched.clear(); }

        /** Or as they really stand, for a scene that is running (`Aim::switches`). */
        void startFrom (const std::map<std::string, bool>& asTheyAre) const { switched = asTheyAre; }

        const std::map<std::string, bool>& switches() const noexcept { return switched; }

    private:
        std::map<std::string, std::string> defaults;

        /*  Mutable because the readers are const throughout and this is a
            walk's notebook rather than what the reader is: the defaults are
            the reader, and they never move. */
        mutable std::map<std::string, bool> switched;
    };

    /*  A TRANSPORT CUE THAT STOPS NOTHING (Phase 9c, namespace draft §19.6):
        record, loop, overdub and clear press a take on the sampling channel
        their target sounds through, and the target plays on - so a walk that
        counts what a transport cue has stopped passes these by. */
    inline bool isTakePress (const Reader& read, const juce::ValueTree& transport)
    {
        const auto verb = read.text (transport, "transport", "verb");
        return verb == "record" || verb == "loop" || verb == "overdub" || verb == "clear";
    }

    /*  A TRANSPORT CUE THAT ENDS NOTHING, the take presses and the three of
        namespace draft §27: enable and disable switch their target for this run
        and jump moves standby onto it, and none of them stops it - nor does a
        tempo cue (§122), whose target is what is left of another verb (proofread
        2026-12-28, 01-cues 5). Every walk that counts what a transport cue has
        stopped asks this. */
    inline bool isNotAStop (const Reader& read, const juce::ValueTree& transport)
    {
        if (isTakePress (read, transport))
            return true;

        const auto verb = read.text (transport, "transport", "verb");
        return verb == "enable" || verb == "disable" || verb == "jump" || verb == "tempo";
    }

    /*  THE CUE THIS ONE STOPS, or nothing: a transport cue that is a stop, and a
        fade that stops when done (audit 2026-12-26, B6). Only the first was
        counted, so a bed taken out by a "Fade out and stop" was put back at
        full by the next GO. A fade that names a DCA or an aux stops nothing. */
    inline std::string whatItStops (const Reader& read, const juce::ValueTree& node)
    {
        if (! read.flag (node, "cue", "enabled"))
            return {};

        if (node.hasType ("Transport"))
            return isNotAStop (read, node) ? std::string {} : read.text (node, "transport", "target");

        if (node.hasType ("Fade") && read.flag (node, "fade", "stopWhenDone")
              && read.text (node, "fade", "dca").empty() && read.text (node, "fade", "aux").empty())
            return read.text (node, "fade", "target");

        return {};
    }

    /*  HOW LONG A STOP TAKES TO LAND, seconds after it is fired (proofread
        2026-12-28, 01-cues 11 and 16): a fade's time, and that of a stop cue that
        fades. Until then it has stopped nothing, and its own cue goes on. Any
        other stop is there and then. */
    inline double stopTakes (const Reader& read, const juce::ValueTree& node)
    {
        if (node.hasType ("Fade"))
            return std::max (read.number (node, "fade", "duration"), 0.0);

        if (node.hasType ("Transport") && read.text (node, "transport", "verb") == "fade")
            return std::max (read.number (node, "transport", "duration"), 0.0);

        return 0.0;
    }

    /*  A SOUND LOCKED TO THE MOVIE BESIDE IT (namespace draft §37.5, WJ): the
        movie fires it, seeks it and ends it, so it is no member of the group
        they are in and no plan places it on its own. */
    inline bool followsItsMovie (const juce::ValueTree& cue)
    {
        if (! cue.hasType ("Media"))
            return false;

        const auto movie = cue[juce::Identifier ("lockedTo")].toString();
        return movie.isNotEmpty() && cue.getParent().getChildWithProperty (idProperty, movie).hasType ("Video");
    }

    //======================================================================
    /** Where in the list a cue sits, and when - if when is knowable. */
    struct Placed
    {
        juce::ValueTree node;
        std::string id;
        std::string list;
        std::string element;

        int row = 0;

        /*  The group identifiers containing it, outermost first. A cue at
            the top level of a list has none. */
        std::vector<std::string> ancestors;

        bool timed = false;
        std::string chain;
        double from = 0.0;
        double to = 0.0;

        /*  CURVES THAT GO ROUND: placed, with a start and no end of its own, `to`
            only its start (B91) - and a scene with one in it is not over when its
            last sound is (audit 2027-01-02, C11). */
        bool goesRound = false;

        /*  THE CHAIN ITS START IS COUNTED IN, when its start is known whether
            or not its end is (namespace draft §59, TC.7): a timecode cue that
            runs until it is stopped, inside a timeline or an automatic
            sequence, starts at a known second of that chain and never ends by
            itself - not `timed`, since it has one end, but placed all the
            same. `chain` for every timed cue; empty where the start is not
            known. */
        std::string startChain;

        /*  WHETHER A JUMP MAY LEAVE THE POINTER HERE, which since 2026-09-16 is
            NOT the same question as whether the pointer may STAND here.

            It used to be. `cue::mayStandOn` answered both until the author
            decided that the pointer may be parked on a member of any group
            (decision X): a cue inside a timeline or an automatic scene is now
            a perfectly good place to park, because parking there is how
            somebody auditions that one cue. So residence widened.

            THIS DID NOT, and the distinction is the point rather than an
            oversight. A jump - §3.13's `load to time`, and the solver's plan -
            puts the show where it would be at some moment and then has to
            leave the pointer somewhere the operator can PRESS ON from. The
            next row is the wrong answer when that row is the third member of
            the timeline scene the jump has just landed in: the scene is about
            to fire that member itself, and a press would fire it twice. So a
            jump still lands after the whole scene, which is what it always
            did.

            Deliberately a second, narrower rule, and named for what it decides
            rather than for how it is computed - so the next reader does not
            "fix" it into agreeing with `cue::mayStandOn`. A header or a footer
            is out of both, being a group's own preparation and release rather
            than a place an operator steps through. */
        bool mayLandHere = false;
    };

    /** The rows a group spans, so that "the group has ended" is a row. */
    struct Extent
    {
        int first = 0;
        int last = 0;
        bool endsOnItsOwn = false;
    };

    //======================================================================
    /*  Reading the show once: rows for every cue, extents for every group,
        and seconds wherever a chain makes them knowable.
    */
    class Walk
    {
    public:
        Walk (const Reader& readerToUse,
              const std::map<std::string, double>* durationsToUse)
            : reader (readerToUse), durations (durationsToUse)
        {
        }

        void visitList (const juce::ValueTree& list)
        {
            const auto id = list[idProperty].toString().toStdString();

            if (id.empty())
                return;

            currentList = id;
            nextRow = 0;

            for (const auto& child : list)
                if (isCueElement (child.getType().toString()))
                    place (child, {}, Timing {});

            listExtent[id] = nextRow - 1;
        }

        std::vector<Placed> placed;
        std::map<std::string, Extent> extents;
        std::map<std::string, int> listExtent;

        /*  Which cues never reach an end on their own, by identifier.

            A bed whose range plays for ever, a group looping for ever, a group
            containing either. The slot analysis asks it of GROUPS, to know
            where a claim is given back; the state solver asks it of every cue,
            because a cue that ends on its own is over by the time a later
            manual step is reached and one that does not is still going. One
            answer, two questions. */
        std::map<std::string, bool> unbounded;

    private:
        /*  Where a container's contents begin, when that is known at all.
            `origin` names the group the seconds are counted from. */
        struct Timing
        {
            bool known = false;
            std::string origin;
            double at = 0.0;
        };

        void place (const juce::ValueTree& node,
                    const std::vector<std::string>& ancestors,
                    const Timing& timing,
                    bool insideARole = false)
        {
            const auto element = node.getType().toString().toStdString();
            const auto id = node[idProperty].toString().toStdString();

            const auto length = lengthAt (node, timing);

            Placed entry;
            entry.node = node;
            entry.id = id;
            entry.list = currentList;
            entry.element = element;
            entry.row = nextRow++;
            entry.ancestors = ancestors;

            /*  TIMED MEANS BOTH ENDS ARE KNOWN. A member of an automatic
                sequence whose file this build cannot read the length of
                starts at a known second and ends at an unknown one, and an
                interval with one end is not an interval - it would compare
                as empty and prove that nothing ever overlaps it, which is
                the one direction this analysis is not allowed to be wrong
                in. So it falls back to rows. */
            /*  Every ancestor a manual sequence, and not inside a header or a
                footer. See `Placed::mayLandHere`, which says why this stayed
                narrow while where the pointer may STAND was widened. */
            entry.mayLandHere = ! insideARole;

            for (const auto& groupId : ancestors)
            {
                const auto group = findGroup (groupId);

                /*  Nor inside a sampler group (Phase 6): its members are
                    played by hand from strips, and a pointer landed on one
                    would be a GO with nothing to mean. Nor a time group's
                    (namespace draft §60), which its code starts. */
                if (! group.isValid() || ! isManual (reader.groupMode (group)))
                    entry.mayLandHere = false;
            }

            /*  CURVES THAT LOOP START AT A KNOWN SECOND and end at none (B91):
                the cue is placed, as it was, and what follows it in an
                automatic sequence is not. */
            const auto loops = element == "Osc" && ! length.has_value();

            entry.timed = timing.known && (length.has_value() || loops);
            entry.goesRound = loops;
            entry.chain = entry.timed ? timing.origin : std::string {};
            entry.startChain = timing.known ? timing.origin : std::string {};
            entry.from = timing.at;
            entry.to = timing.at + length.value_or (0.0);
            placed.push_back (entry);

            unbounded[id] = ! endsOnItsOwn (node);

            if (element != "Group")
                return;

            auto inner = ancestors;
            inner.push_back (id);

            /*  HEADER, MEMBERS, FOOTER, which is the order they run in
                (§3.6) and therefore the order their rows are in. A header
                is an ordinary cue list that runs before the members
                whatever the group's own mode is; a footer runs at exit and
                blocks. */
            const auto memberTiming = timingInside (node, entry);

            const auto header = node.getChildWithName (juce::Identifier ("Header"));

            if (header.isValid())
                for (const auto& child : header)
                    if (isCueElement (child.getType().toString()))
                        place (child, inner, Timing {}, true);

            double running = memberTiming.known ? memberTiming.at : 0.0;
            bool chainAlive = memberTiming.known;
            const auto timeline = isTimeline (reader.groupMode (node));

            std::vector<juce::ValueTree> members;

            for (const auto& child : node)
                if (isCueElement (child.getType().toString()))
                    members.push_back (child);

            std::map<std::string, Timing> movies;

            for (std::size_t index = 0; index < members.size(); ++index)
            {
                const auto& child = members[index];

                /*  A SOUND LOCKED TO A MOVIE TAKES NO TURN (second reading
                    2026-12-28): it starts where its movie does, and what comes
                    after the two waits for the movie. Counted as a member of an
                    automatic sequence it put everything after it a whole movie
                    late. */
                if (followsItsMovie (child))
                {
                    place (child, inner, movies[child[juce::Identifier ("lockedTo")].toString().toStdString()], insideARole);
                    continue;
                }

                Timing here;

                if (chainAlive)
                {
                    here.known = true;
                    here.origin = memberTiming.origin;
                    here.at = (timeline ? memberTiming.at : running) + waitOf (child, "preWait");
                }

                if (child.hasType ("Video"))
                    movies[child[idProperty].toString().toStdString()] = here;

                place (child, inner, here, insideARole);

                if (chainAlive && ! timeline)
                {
                    /*  AN AUTOMATIC SEQUENCE IS A SUM, so one unknown
                        length ends the arithmetic for everything after it.
                        The members before it keep their seconds - they were
                        computed before the unknown - and the rest fall back
                        to rows, which is the conservative direction. */
                    const auto memberLength = lengthAt (child, here);

                    if (! memberLength.has_value())
                    {
                        chainAlive = false;
                        continue;
                    }

                    /*  LESS A CROSSFADE INTO THE NEXT (namespace draft §69,
                        GJ.7): the next member starts that much before this one
                        ends, its waits after - as the Runner places it. */
                    running = here.at + *memberLength
                                + waitOf (child, "postWait")
                                - joinOverlap (node, child, nextEnabled (members, index), memberLength);
                }
            }

            const auto footer = node.getChildWithName (juce::Identifier ("Footer"));

            if (footer.isValid())
                for (const auto& child : footer)
                    if (isCueElement (child.getType().toString()))
                        place (child, inner, Timing {}, true);

            Extent extent;
            extent.first = entry.row;
            extent.last = nextRow - 1;
            extent.endsOnItsOwn = endsOnItsOwn (node);
            extents[id] = extent;
        }

        /*  The timing a group's MEMBERS run under, given the group's own
            placement.

            A chain is a timeline group or an automatic sequence, and it is
            computable only when nothing in the way of the arithmetic is
            unknown: one round (`loops` of 1), every member played
            (`play` of nought), in the written order (`sequential`), and no
            header - a header runs before the members and blocks, so its
            length would shift every member after it, and a header is
            exactly the place where an operator-paced cue turns up. A footer
            is not in the way: it runs after every member. */
        Timing timingInside (const juce::ValueTree& group, const Placed& entry) const
        {
            Timing none;

            /*  A SAMPLER GROUP IS NEVER A CHAIN, whatever its `advance` says:
                a hand launches its members, so nothing inside it has a time
                the document could know. Nor a manual sequence: a person stands
                between its members. */
            if (! pacedByMachine (reader.groupMode (group)))
                return none;

            if (reader.integer (group, "group", "loops") != 1
                 || reader.integer (group, "group", "play") != 0
                 || reader.text (group, "group", "selection") != "sequential")
                return none;

            if (hasCuesIn (group, "Header"))
                return none;

            Timing inside;
            inside.known = true;

            /*  The outermost chain is the origin; a nested one keeps its
                parent's, so two cues at different depths of one chain are
                still comparable. */
            inside.origin = entry.timed ? entry.chain : entry.id;

            /*  ITS OWN PRE-WAIT IS ALREADY IN `entry.from` when a parent
                chain placed it - a cue's placed time is when it STARTS -
                and is not when it is the origin, where the seconds are
                counted from the moment the group was entered. §3.6: a
                group's pre-wait runs before its members begin their own. */
            inside.at = entry.timed ? entry.from
                                    : reader.number (group, "cue", "preWait");
            return inside;
        }

        /*  A group already placed, by identifier. A group is placed before it
            recurses into its members, so this never looks forward. */
        juce::ValueTree findGroup (const std::string& groupId) const
        {
            for (const auto& entry : placed)
                if (entry.id == groupId)
                    return entry.node;

            return {};
        }

        static bool hasRanges (const juce::ValueTree& cue)
        {
            for (const auto& child : cue)
                if (child.getType().toString() == "Range")
                    return true;

            return false;
        }

        //  The member after `index` that plays: a disabled one is skipped, and takes no boundary, nor does a movie's own sound.
        juce::ValueTree nextEnabled (const std::vector<juce::ValueTree>& members, std::size_t index) const
        {
            for (auto next = index + 1; next < members.size(); ++next)
                if (reader.flag (members[next], "cue", "enabled") && ! followsItsMovie (members[next]))
                    return members[next];

            return {};
        }

        /*  HOW MUCH OF A MEMBER THE NEXT ONE CROSSES (namespace draft §69,
            GJ.7): an automatic sequence's Crossfade, between two members the
            Runner places - a sound or a movie with no ranges going out,
            anything but a scene coming in, never the same cue - no longer than
            either of them. Nought for every other boundary: Gapless and Let
            play overlap nothing, and the walk counts the gap Let play leaves as
            nought, as it always has. The rule `Runner::joinTick` places by. */
        double joinOverlap (const juce::ValueTree& group, const juce::ValueTree& outgoing,
                            const juce::ValueTree& incoming, std::optional<double> outLength) const
        {
            if (! incoming.isValid() || ! isAutoSequence (reader.groupMode (group))
                  || reader.text (group, "group", "join") != "crossfade")
                return 0.0;

            const auto out = outgoing.getType().toString();
            const auto in = incoming.getType().toString();
            const auto sounding = (out == "Media" || (out == "Video" && reader.text (outgoing, "video", "source") == "movie"))
                                    && ! hasRanges (outgoing);

            if (! sounding || in == "Group" || ! reader.flag (outgoing, "cue", "enabled")
                  || incoming[juce::Identifier ("id")] == outgoing[juce::Identifier ("id")])
                return 0.0;

            auto overlap = std::max (0.1, reader.number (group, "group", "joinLength"));

            if (outLength.has_value())
                overlap = std::min (overlap, *outLength);

            if (in == "Media" || in == "Video")
                if (const auto inLength = lengthOf (incoming); inLength.has_value())
                    overlap = std::min (overlap, *inLength);

            return std::max (0.0, overlap);
        }

        static bool hasCuesIn (const juce::ValueTree& group, const char* role)
        {
            const auto section = group.getChildWithName (juce::Identifier (role));

            if (! section.isValid())
                return false;

            for (const auto& child : section)
                if (isCueElement (child.getType().toString()))
                    return true;

            return false;
        }

        //  One of a member's waits, which a switched-off one has none of: it takes no turn (audit 2027-01-02, C50).
        double waitOf (const juce::ValueTree& member, const char* wait) const
        {
            return reader.flag (member, "cue", "enabled") ? reader.number (member, "cue", wait) : 0.0;
        }

        /*  A STOP THAT FADES TAKES NO TIME OVER WHAT IS OVER (audit 2027-01-02, C50): it
            has nothing to bring down, and ends there and then. Whether that is so at a
            second, where the cue it is aimed at ended before it in the same scene. */
        bool stopsNothing (const juce::ValueTree& node, double at, std::optional<double> itsTargetEnded) const
        {
            return itsTargetEnded.has_value() && *itsTargetEnded <= at + 1.0e-6 && node.hasType ("Transport")
                     && reader.text (node, "transport", "verb") == "fade";
        }

        /** `lengthOf`, of a cue the walk has given a start. */
        std::optional<double> lengthAt (const juce::ValueTree& node, const Timing& timing) const
        {
            if (timing.known && node.hasType ("Transport"))
            {
                const auto target = reader.text (node, "transport", "target");

                for (const auto& entry : placed)
                    if (entry.id == target && entry.timed && ! entry.goesRound && entry.chain == timing.origin
                          && stopsNothing (node, timing.at, entry.to))
                        return 0.0;
            }

            return lengthOf (node);
        }

        /*  How long a cue takes, in seconds, or nothing when the document
            does not say.

            A DISABLED CUE IS NOUGHT AND NOT UNKNOWN: it is skipped rather
            than deleted, so it takes no time and claims nothing. */
        std::optional<double> lengthOf (const juce::ValueTree& node) const
        {
            if (! reader.flag (node, "cue", "enabled"))
                return 0.0;

            const auto element = node.getType().toString();

            /*  A MIDI FADE AND AN OSC CUE'S CURVES TAKE THEIR TIME (audit
                2026-12-26, B91): an automatic sequence waits for either, so the
                walk that places what follows counts them. Curves that loop go
                on until something stops them, and have no length. */
            if (element == "Midi")
            {
                const auto type = reader.text (node, "midi", "type");
                const auto to = reader.integer (node, "midi", "fadeTo");
                const auto fades = (type == "controlChange" || type == "aftertouch" || type == "channelPressure"
                                      || type == "pitchBend")
                                   && to >= 0 && to != reader.integer (node, "midi", "data2");

                return fades ? std::max (reader.number (node, "midi", "fadeTime"), 0.0) : 0.0;
            }

            if (element == "Osc")
            {
                double last = 0.0;
                auto curved = false;

                const auto read = [this, &last, &curved] (const juce::ValueTree& message)
                {
                    for (const auto& child : message)
                        if (child.hasType ("Curve") && reader.number (child, "curve", "arg") >= 0.0)
                        {
                            std::string problem;
                            const auto lane = doc::readLane (reader.text (child, "curve", "points"),
                                                             doc::readLaneRange (reader.text (child, "curve", "range"), problem));

                            for (const auto& point : lane.points)
                            {
                                last = std::max (last, point.seconds);
                                curved = true;
                            }
                        }
                };

                read (node);

                for (const auto& child : node)
                    if (child.hasType ("Message"))
                        read (child);

                if (! curved)
                    return 0.0;

                if (reader.flag (node, "osc", "loop"))
                    return std::nullopt;

                const auto written = reader.number (node, "osc", "duration");
                return written > 0.0 ? written : last;
            }

            if (element == "Cue" || element == "Start")
                return 0.0;

            /*  A STOP CUE THAT FADES TAKES ITS TIME, as a fade cue does (proofread
                2026-12-28, 01-cues 16): an automatic sequence waits for either to
                land. Counted as nothing, it put what follows that much too far in. */
            if (element == "Fade" || element == "Transport")
                return stopTakes (reader, node);

            /*  A STREAM HELD BACK ENDS ITS DELAY LATER (namespace draft §70,
                AOP): the cue lasts until the later of its two. */
            const auto delayed = [this, &node, &element] (std::optional<double> length) -> std::optional<double>
            {
                const auto owner = element == "Media" ? "media" : "video";
                const auto delay = reader.text (node, owner, "delay");

                if (! length.has_value() || (delay != "sound" && delay != "picture"))
                    return length;

                return *length + std::max (reader.number (node, owner, "delayBy"), 0.0) / 1000.0;
            };

            if (element == "Media")
                return delayed (mediaLength (node));

            /*  A MOVIE AS LONG AS IT PLAYS (namespace draft §69, GJ.7), as a
                sound: the file from its start offset, at its speed. A still, a
                fill, a capture or a text holds until something stops it, as a
                movie that keeps its last frame up does (§151.7), and a movie's
                ranges are left unsized. */
            if (element == "Video")
            {
                if (reader.text (node, "video", "source") != "movie" || hasRanges (node)
                      || reader.flag (node, "video", "holdLast"))
                    return std::nullopt;

                const auto length = playedLengthOf (node, durations);
                const auto speed = std::abs (reader.number (node, "video", "rate"));

                if (! length.has_value() || ! (speed > 0.0))
                    return std::nullopt;

                const auto span = *length - reader.number (node, "video", "startOffset");
                return delayed (span > 0.0 ? std::optional<double> (span / speed) : std::nullopt);
            }

            if (element == "Group")
                return groupLength (node);

            /*  A TIMECODE CUE RUNS AS LONG AS IT SAYS, or until something stops
                it (namespace draft §59, AHB): nought is for ever, which has no
                number, as an ambience bed has none. As written - the run rounds
                it up to a whole frame, a part of a frame no walk needs. */
            if (element == "Timecode")
            {
                const auto length = reader.number (node, "timecode", "length");
                return length > 0.0 ? std::optional<double> (length) : std::nullopt;
            }

            return std::nullopt;
        }

        /*  SECONDS OF THE FILE AS SECONDS ON THE CLOCK, at the cue's own speed
            (namespace draft §22.5, decision EE): the walk places members and
            sizes groups in time as it is heard. Nought is for ever, which has
            no number - as an ambience bed has none. */
        std::optional<double> onTheClock (const juce::ValueTree& node, double fileSeconds) const
        {
            //  Its size (namespace draft §41): a piece backwards lasts as long.
            const auto speed = std::abs (reader.number (node, "media", "rate"));

            if (! (speed > 0.0))
                return std::nullopt;

            return fileSeconds / speed;
        }

        std::optional<double> mediaLength (const juce::ValueTree& node) const
        {
            double total = 0.0;
            bool anyRange = false;

            for (const auto& child : node)
            {
                if (child.getType().toString() != "Range")
                    continue;

                anyRange = true;

                const auto passes = reader.integer (child, "range", "loops");

                /*  Nought passes is for ever, which is what an ambience bed
                    is. There is no number for that. */
                if (passes <= 0)
                    return std::nullopt;

                //  Each end as it plays (namespace draft §99): to the end of what the cue plays, no further.
                const auto in = reader.number (child, "range", "in");
                const auto span = playedOutOf (child, in, reader.number (child, "range", "out"),
                                               playedLengthOf (node, durations)) - in;

                if (! (span > 0.0))
                    return std::nullopt;

                total += span * static_cast<double> (passes);

                /*  LESS EACH CROSSFADED WRAP (namespace draft §69, AOJ): a pass
                    then ends a crossfade early, and the last plays to its out
                    point - the rule `Runner::rangeFadeFor` follows, at a speed
                    of one, forwards, not bouncing. */
                if (reader.text (node, "media", "rangeJoin") == "crossfade" && passes > 1
                      && juce::approximatelyEqual (reader.number (node, "media", "rate"), 1.0)
                      && ! reader.flag (child, "range", "pingPong"))
                    total -= std::min (reader.number (node, "media", "rangeJoinLength"), span / 2.0)
                               * static_cast<double> (passes - 1);
            }

            if (anyRange)
                return onTheClock (node, total);

            /*  As long as the cue plays (namespace draft §55): its edit's
                sections put together while the edit is open, else its file.
                Nought is "this build could not read it", which the side table
                is explicit about, and it is exactly the case the solver's
                confused list exists for. Not a length. */
            const auto length = playedLengthOf (node, durations);

            if (! length.has_value())
                return std::nullopt;

            const auto span = *length - reader.number (node, "media", "startOffset");
            return span > 0.0 ? onTheClock (node, span) : std::nullopt;
        }

        std::optional<double> groupLength (const juce::ValueTree& node) const
        {
            if (hasCuesIn (node, "Header") || hasCuesIn (node, "Footer"))
                return std::nullopt;

            const auto mode = reader.groupMode (node);

            if (! pacedByMachine (mode))
                return std::nullopt;

            const auto rounds = reader.integer (node, "group", "loops");

            if (rounds < 1 || reader.integer (node, "group", "play") != 0
                 || reader.text (node, "group", "selection") != "sequential")
                return std::nullopt;

            const auto timeline = isTimeline (mode);
            double running = 0.0;
            double furthest = 0.0;

            std::vector<juce::ValueTree> members;

            for (const auto& child : node)
                if (isCueElement (child.getType().toString()) && ! followsItsMovie (child))
                    members.push_back (child);

            std::map<std::string, double> ends;

            for (std::size_t index = 0; index < members.size(); ++index)
            {
                const auto& child = members[index];
                const auto begins = (timeline ? 0.0 : running) + waitOf (child, "preWait");
                const auto target = child.hasType ("Transport") ? ends.find (reader.text (child, "transport", "target")) : ends.end();
                const auto length = target != ends.end() && stopsNothing (child, begins, target->second) ? std::optional<double> (0.0)
                                                                                                        : lengthOf (child);

                if (! length.has_value())
                    return std::nullopt;

                //  And over once the wait written after its last member has run, as it is when it plays (audit 2027-01-02, C50).
                furthest = std::max (furthest, begins + *length + waitOf (child, "postWait"));
                ends[child[idProperty].toString().toStdString()] = begins + *length;

                if (! timeline)
                    running = begins + *length + waitOf (child, "postWait")
                                - joinOverlap (node, child, nextEnabled (members, index), length);
            }

            /*  THE GROUP'S OWN PRE-WAIT IS NOT PART OF ITS LENGTH, corrected
                2026-09-22. It used to be - `(preWait + furthest) * rounds` -
                and that was wrong twice over.

                ONCE, because `place` has already added it. A member's start is
                `running + preWait(child)` and the next member's is
                `here.at + lengthOf(child) + postWait`, so a length that
                contained the pre-wait counted it a second time and every cue
                after a nested group was placed that much too late. For a MEDIA
                child `mediaLength` excludes it; the asymmetry between the two
                was the fault, whichever side it is fixed on.

                AND AGAIN, because multiplying by `rounds` repeated it. A group
                that loops three times waits once before it starts, not once
                per round - so even read on its own the old answer grew with
                the loop count for a reason nothing in the show says.

                It moves the SOLVER's answers and the slot analysis's seconds
                and nothing a listener hears: the Runner schedules from its own
                tick counts, copied at fire time, and never from this. */
            return furthest * static_cast<double> (rounds);
        }

        /*  Whether this cue reaches an end without anybody stopping it.

            A GROUP IS ONLY AS BOUNDED AS ITS MEMBERS. A group whose
            `loops` is nought runs for ever by construction; one containing
            an ambience bed never advances past it, so it runs for ever
            too, and the fact that the group itself says `loops` of one
            changes nothing. */
        bool endsOnItsOwn (const juce::ValueTree& node) const
        {
            if (! reader.flag (node, "cue", "enabled"))
                return true;

            const auto element = node.getType().toString();

            /*  A LIVE INPUT RUNS UNTIL SOMEBODY STOPS IT (Phase 9b): nothing in
                a microphone ends, so a mic cue fired before an instant is still
                sounding at it unless a stop came between. */
            if (element == "Mic")
                return false;

            //  NOR A TIMECODE CUE WITH NO LENGTH (namespace draft §59, AHB).
            if (element == "Timecode")
                return reader.number (node, "timecode", "length") > 0.0;

            if (element == "Media")
            {
                for (const auto& child : node)
                    if (child.getType().toString() == "Range"
                         && reader.integer (child, "range", "loops") <= 0)
                        return false;

                /*  AND A CUE AT NOUGHT (namespace draft §22.5): its file never
                    reaches its end, a stopped tape or a held instant. */
                return std::abs (reader.number (node, "media", "rate")) > 0.0;
            }

            if (element != "Group")
                return true;

            /*  AN ARMED SAMPLER GROUP RUNS UNTIL SOMEBODY DISARMS IT (PRD
                §3.27): its members are played by hand any number of times, so
                it never reaches an end the document could see coming. AND A
                TIME GROUP THE SAME (namespace draft §60, AIE): armed until it is
                stopped, waiting for a code. */
            if (armedUntilStopped (reader.groupMode (node)))
                return false;

            if (reader.integer (node, "group", "loops") <= 0)
                return false;

            for (const auto& child : node)
            {
                if (isCueElement (child.getType().toString()))
                {
                    if (! endsOnItsOwn (child))
                        return false;

                    continue;
                }

                const auto role = child.getType().toString();

                if (role != "Header" && role != "Footer")
                    continue;

                for (const auto& inner : child)
                    if (isCueElement (inner.getType().toString())
                         && ! endsOnItsOwn (inner))
                        return false;
            }

            return true;
        }

        const Reader& reader;
        const std::map<std::string, double>* durations;
        std::string currentList;
        int nextRow = 0;
    };
}

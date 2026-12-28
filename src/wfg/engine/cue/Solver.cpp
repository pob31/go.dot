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

#include <wfg/engine/cue/Solver.h>

#include <wfg/engine/clock/TickClock.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/CurveJob.h>
#include <wfg/engine/cue/FadeMoves.h>
#include <wfg/engine/cue/PlayedMedia.h>
#include <wfg/engine/cue/ShowWalk.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/tree/Mount.h>

#include <algorithm>
#include <limits>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace wfg::cue
{
    namespace
    {
        /*  THE SPEED A MEDIA CUE PLAYS AT, as its document says (namespace draft
            §22.5, decision EE): a second on the clock is that many seconds of
            the file. A speed FADE is not solved - load-to-time puts a cue whose
            speed was faded where its own speed would have taken it, a named
            limitation. */
        /*  WHAT AN OSC CUE SENDS, as (address, value list) pairs in its order:
            its own address and value first, then each further message
            (namespace draft 45). One helper for the three places a plan reads
            an OSC cue, so a jump, a relaunch and load-to-time all place every
            message of it. */
        struct Written
        {
            std::string address, text;
            CurveTarget target;
            bool curved = false;
        };

        /*  The cue's messages with their curves, and the curves' span: when the
            last of them ends - the cue's duration, or the longest curve's last
            point - and whether they loop. */
        struct ReadMessages
        {
            std::vector<Written> messages;
            double end = 0.0;
            bool loops = false;
            bool curved = false;
        };

        ReadMessages readMessages (const Reader& read, const juce::ValueTree& cue)
        {
            ReadMessages out;

            const auto add = [&read, &out] (const juce::ValueTree& message, const char* owner)
            {
                Written written;
                written.address = read.text (message, owner, "address");
                written.text = read.text (message, owner, "value");
                written.target.base = osc::valuesFromAtoms (written.text).value_or (osc::Values {});

                for (const auto& child : message)
                {
                    if (! child.hasType ("Curve"))
                        continue;

                    const auto arg = osc::parseDouble (read.text (child, "curve", "arg")).value_or (-1.0);

                    if (arg < 0.0)
                        continue;

                    std::string problem;
                    const auto range = doc::readLaneRange (read.text (child, "curve", "range"), problem);

                    CurveLane lane;
                    lane.arg = static_cast<std::size_t> (arg);
                    lane.points = doc::readLane (read.text (child, "curve", "points"), range).points;

                    if (! lane.points.empty())
                        written.curved = true;

                    written.target.lanes.push_back (std::move (lane));
                }

                out.curved = out.curved || written.curved;
                out.messages.push_back (std::move (written));
            };

            add (cue, "osc");

            for (const auto& child : cue)
                if (child.hasType ("Message"))
                    add (child, "message");

            std::vector<CurveTarget> targets;

            for (const auto& message : out.messages)
                targets.push_back (message.target);

            const auto duration = osc::parseDouble (read.text (cue, "osc", "duration")).value_or (0.0);
            out.end = duration > 0.0 ? duration : lastPointOf (targets);
            out.loops = read.flag (cue, "osc", "loop");
            return out;
        }

        /*  WHAT ITS CURVES SAY AT A SECOND, OR AT THEIR END (namespace draft 45,
            O.4; §115). With no second asked, a value a curve moves is planned
            at the curves' last second - what it holds once the cue is over -
            and a message whose curves loop is planned at nothing: where a loop
            is at a moment nobody timed is not a decision anybody wrote. With a
            second - the instant is inside the cue's own chain, so the moment IS
            timed - every message is where its curves put it then, a looping
            one round its loop. */
        std::vector<std::pair<std::string, std::string>> messagesOf (const Reader& read,
                                                                     const juce::ValueTree& cue,
                                                                     std::optional<double> seconds = std::nullopt)
        {
            const auto found = readMessages (read, cue);
            std::vector<std::pair<std::string, std::string>> out;

            for (const auto& message : found.messages)
            {
                if (message.curved && found.loops && ! seconds.has_value())
                    continue;

                auto text = message.text;

                if (message.curved)
                {
                    const auto at = seconds.has_value()
                                      ? placeOnCurves (std::max (*seconds, 0.0), found.end, found.loops).seconds
                                      : found.end;
                    text = osc::atomsOf (valuesAt (message.target, at));
                }

                out.push_back ({ message.address, text });
            }

            return out;
        }

        /*  Whether an OSC cue's curves are still moving `seconds` after it
            fired: for ever when they loop, until their last second otherwise. */
        bool curvesRunningAt (const Reader& read, const juce::ValueTree& cue, double seconds)
        {
            const auto found = readMessages (read, cue);
            return found.curved && (found.loops || seconds < found.end);
        }

        //======================================================================
        /*  A MIDI CUE AS A VALUE (namespace draft §115; the author's choice,
            2026-10-25). The kinds a desk HOLDS - a control change, a programme
            change, a bend, a pressure, a dump - are state, re-sent by a jump as
            an OSC value is. A note is an event: §3.13 step 4 says a jump does
            not re-fire the pyro, and a note on a lighting desk IS the pyro. */
        bool midiStateKind (const std::string& type)
        {
            return type == "controlChange" || type == "programChange" || type == "pitchBend"
                || type == "aftertouch" || type == "channelPressure" || type == "sysex";
        }

        /** The types whose second byte a fade moves (namespace draft §100, AXY). */
        bool midiFadeable (const std::string& type)
        {
            return type == "controlChange" || type == "aftertouch"
                || type == "channelPressure" || type == "pitchBend";
        }

        struct MidiReading
        {
            PlannedMidi message;
            bool fading = false;
            int fadeTo = -1;
            double fadeSeconds = 0.0;
            bool sCurve = false;
        };

        /*  The cue's message as GO would build it (`Runner::fireMidi`): `data2`
            where a fade starts, or where it ends when the fade has no time. */
        MidiReading readMidi (const Reader& read, const juce::ValueTree& cue)
        {
            MidiReading out;
            auto& spec = out.message.spec;

            out.message.port = read.text (cue, "midi", "port");
            spec.type = read.text (cue, "midi", "type");
            spec.channel = read.integer (cue, "midi", "channel");
            spec.data1 = read.integer (cue, "midi", "data1");
            spec.data2 = read.integer (cue, "midi", "data2");
            spec.sysex = read.text (cue, "midi", "sysex");

            out.fadeTo = read.integer (cue, "midi", "fadeTo");
            out.fadeSeconds = read.number (cue, "midi", "fadeTime");
            out.sCurve = read.text (cue, "midi", "fadeCurve") == "sCurve";

            const auto fadeable = midiFadeable (spec.type);
            out.fading = fadeable && out.fadeTo >= 0 && out.fadeTo != spec.data2 && out.fadeSeconds > 0.0;

            if (fadeable && out.fadeTo >= 0 && out.fadeSeconds <= 0.0)
                spec.data2 = out.fadeTo;

            return out;
        }

        /** Whether a MIDI cue's fade is still moving `seconds` after it fired. */
        bool midiFadeRunningAt (const Reader& read, const juce::ValueTree& cue, double seconds)
        {
            const auto found = readMidi (read, cue);
            return found.fading && seconds < found.fadeSeconds;
        }

        /** The message `seconds` into the cue; at its fade's end with no second asked. */
        PlannedMidi midiAt (const MidiReading& found, std::optional<double> seconds)
        {
            auto message = found.message;

            if (found.fading)
                message.spec.data2 = seconds.has_value()
                                       ? midiFadeValueAt (message.spec.data2, found.fadeTo, std::max (*seconds, 0.0),
                                                          found.fadeSeconds, found.sCurve)
                                       : found.fadeTo;

            return message;
        }

        /*  Whether a message cue - an OSC cue's curves, a MIDI cue's fade - is
            still moving `seconds` after it fired. A plan seats one that is as
            SOUNDING, at that second, so it goes on from there. */
        bool messageStillGoing (const Reader& read, const Placed& entry, double seconds)
        {
            if (entry.element == "Osc")
                return curvesRunningAt (read, entry.node, seconds);

            if (entry.element == "Midi")
                return midiFadeRunningAt (read, entry.node, seconds);

            return false;
        }

        //======================================================================
        /*  WHERE A PLAN'S VALUES ARE WRITTEN, last writer winning: the OSC
            values by address, the MIDI messages by port, channel, type and
            number (a dump by its bytes), the trims by the cue they move. One
            of these per plan, carried through every pass that writes it. */
        struct Placing
        {
            Placing (std::vector<PlannedValue>& valuesToFill, std::vector<PlannedMidi>& midiToFill,
                     std::vector<PlannedTrim>* trimsToFill, std::vector<Confusion>& confusedToFill)
                : values (valuesToFill), midi (midiToFill), trims (trimsToFill), confused (confusedToFill)
            {
            }

            std::vector<PlannedValue>& values;
            std::vector<PlannedMidi>& midi;
            std::vector<PlannedTrim>* trims;
            std::vector<Confusion>& confused;

            std::map<std::string, std::size_t> writtenAt, midiAt, trimmedAt;
        };

        std::string midiKeyOf (const PlannedMidi& message)
        {
            const auto& spec = message.spec;
            return message.port + "|" + std::to_string (spec.channel) + "|" + spec.type + "|"
                     + (spec.type == "sysex" ? spec.sysex : std::to_string (spec.data1));
        }

        /*  A MESSAGE CUE'S MESSAGES INTO THE PLAN: an OSC cue's, each at the
            second asked (its end state with none), an event-kind node left out;
            a MIDI cue's one message, a note said in the confused list instead.
            `live` marks a value a seated run is about to write itself. */
        void placeMessages (const Reader& read, const juce::ValueTree& cue, std::optional<double> seconds,
                            bool live, const tree::MountTable* mounts, Placing& into)
        {
            const auto id = cue[idProperty].toString().toStdString();

            if (cue.hasType ("Osc"))
            {
                for (const auto& [address, text] : messagesOf (read, cue, seconds))
                {
                    if (address.empty())
                        continue;

                    /*  AN EVENT IS NOT A VALUE (§3.13 step 4). "Fire the pyro" has
                        no state to restore to, and a jump that re-sent it would set
                        the theatre alight on the way past a cue that already
                        happened. A mount that has not been loaded says nothing about
                        its nodes, so nothing is excluded - which is the direction
                        that fires, and is why a caller with a mount table hands it
                        over. */
                    if (mounts != nullptr)
                        if (const auto* node = mounts->nodeAt (address);
                            node != nullptr && node->kind == tree::Kind::event)
                            continue;

                    const auto value = osc::valuesFromAtoms (text);

                    if (! value.has_value())
                        continue;

                    PlannedValue planned;
                    planned.address = address;
                    planned.value = *value;
                    planned.writer = id;
                    planned.live = live;

                    if (const auto seen = into.writtenAt.find (address); seen != into.writtenAt.end())
                    {
                        into.values[seen->second] = planned;
                        continue;
                    }

                    into.writtenAt[address] = into.values.size();
                    into.values.push_back (planned);
                }

                return;
            }

            if (! cue.hasType ("Midi"))
                return;

            const auto found = readMidi (read, cue);

            if (! midiStateKind (found.message.spec.type))
            {
                into.confused.push_back ({ id, confusion::eventKind, "a note is an event - not sent again" });
                return;
            }

            if (found.message.port.empty())
                return;

            auto planned = midiAt (found, seconds);
            planned.writer = id;
            planned.live = live;

            const auto key = midiKeyOf (planned);

            if (const auto seen = into.midiAt.find (key); seen != into.midiAt.end())
            {
                into.midi[seen->second] = planned;
                return;
            }

            into.midiAt[key] = into.midi.size();
            into.midi.push_back (planned);
        }

        /*  A FADE'S TRIM INTO THE PLAN: base plus what the fade did (PR 3.12).
            Whole once its time has passed - a fade before the target has
            completed, the same end-state rule the runs follow - and the part of
            it that had happened inside it: a fade three seconds into six has
            moved its target half of the way. Linear, which is the shape a
            reading can promise without the curve; the run that is built from
            this plays the real one. What it changed is the difference between
            where it was told to go and what its target cue says, which is the
            one thing a level can be trimmed BY. A fade that leaves the level
            alone trims nothing (namespace draft §22.6): read as a level, a fade
            that moves only the speed would be a fade to its `level`'s default,
            silence. Its speed is not solved (EE). */
        void placeTrim (const Reader& read, const doc::ShowDocument& document, const juce::ValueTree& fade,
                        std::optional<double> seconds, Placing& into)
        {
            if (into.trims == nullptr || ! read.flag (fade, "fade", "levelOn"))
                return;

            const auto targetCue = read.text (fade, "fade", "target");
            const auto cue = document.findById (targetCue);

            if (targetCue.empty() || ! cue.isValid())
                return;

            const auto whole = read.number (fade, "fade", "level") - read.number (cue, "sound", "level");
            const auto duration = read.number (fade, "fade", "duration");
            const auto part = seconds.has_value() && duration > 0.0 && *seconds < duration
                                ? std::max (*seconds, 0.0) / duration
                                : 1.0;
            const auto trim = whole * part;

            if (const auto seen = into.trimmedAt.find (targetCue); seen != into.trimmedAt.end())
            {
                (*into.trims)[seen->second].decibels = trim;
                return;
            }

            into.trimmedAt[targetCue] = into.trims->size();
            into.trims->push_back ({ targetCue, trim });
        }

        /*  WHAT A CHAIN'S MEMBERS HAD SAID BY THE INSTANT (namespace draft
            §115), read off the runs a plan placed from `from` on: each message
            cue and each fade among them that had started - a `finished` run's
            offset is how long before the instant it did - in the order they
            started, the last writer winning. One seated SOUNDING, a curve or a
            fade the instant lands inside, is the last word on what it moves
            and is written by its own run from there: `live`, so the jump does
            not send it. A member still due had not spoken.

            Inside a timed chain the instant is on the chain's own clock, so
            this is arithmetic the document can do; everything OUTSIDE the chain
            is at its end state by row, the caller's pass. */
        void placeRunMessages (const Reader& read, const doc::ShowDocument& document,
                               const tree::MountTable* mounts, const std::vector<PlannedRun>& runs,
                               std::size_t from, Placing& into)
        {
            std::vector<const PlannedRun*> spoken;

            for (auto index = from; index < runs.size(); ++index)
            {
                const auto& run = runs[index];

                if (run.when != planned::finished && run.when != planned::sounding
                      && run.when != planned::postWait)
                    continue;

                const auto node = document.findById (run.cue);

                if (! node.isValid())
                    continue;

                if (! node.hasType ("Osc") && ! node.hasType ("Midi") && ! node.hasType ("Fade"))
                    continue;

                if (! read.flag (node, "cue", "enabled"))
                    continue;

                spoken.push_back (&run);
            }

            std::stable_sort (spoken.begin(), spoken.end(),
                              [] (const PlannedRun* a, const PlannedRun* b) { return a->offset > b->offset; });

            for (const auto* run : spoken)
            {
                const auto node = document.findById (run->cue);

                if (node.hasType ("Fade"))
                    placeTrim (read, document, node, run->offset, into);
                else
                    placeMessages (read, node, run->offset, run->when == planned::sounding, mounts, into);
            }
        }

        /*  How long a sound cue holds its sound back, in seconds on the clock
            (namespace draft §70): its delay, when it says sound. A locked
            sound's is its movie's, and no plan seats one on its own. */
        double heldBackOf (const Reader& read, const juce::ValueTree& cue)
        {
            if (read.text (cue, "media", "delay") != "sound")
                return 0.0;

            return std::max (read.number (cue, "media", "delayBy"), 0.0) / 1000.0;
        }

        double speedOf (const Reader& read, const juce::ValueTree& cue)
        {
            //  Its size (namespace draft §41): backwards takes as long as forwards.
            const auto speed = read.number (cue, "media", "rate");
            return std::isfinite (speed) ? std::clamp (std::abs (speed), 0.0, 20.0) : 1.0;
        }

        /*  Seconds of the file as seconds on the clock, at that speed: for
            ever at nought, which is a length the show KNOWS - not the unknown
            one a file this build cannot read has. */
        double onTheClock (double fileSeconds, double speed)
        {
            return speed > 0.0 ? fileSeconds / speed : std::numeric_limits<double>::infinity();
        }

        /*  What a media cue's own material lasts on the clock, or nothing when
            the document does not say. The same arithmetic the walk does, asked
            of one cue rather than of a chain. */
        std::optional<double> materialOf (const Reader& read, const juce::ValueTree& cue,
                                          const std::map<std::string, double>* durations)
        {
            double total = 0.0;
            auto anyRange = false;
            std::optional<std::optional<double>> played;     // asked once, and only of a cue with ranges

            for (const auto& child : cue)
            {
                if (child.getType().toString() != "Range")
                    continue;

                anyRange = true;

                const auto passes = read.integer (child, "range", "loops");

                if (passes <= 0)
                    return std::nullopt;

                //  Each end as it plays (namespace draft §99): to the end of what the cue plays, no further.
                if (! played.has_value())
                    played = playedLengthOf (cue, durations);

                const auto in = read.number (child, "range", "in");
                const auto span = playedOutOf (child, in, read.number (child, "range", "out"), *played) - in;

                if (! (span > 0.0))
                    return std::nullopt;

                total += span * static_cast<double> (passes);
            }

            //  Held back, it ends its delay later too (namespace draft §70, AOP).
            const auto held = heldBackOf (read, cue);

            if (anyRange)
                return onTheClock (total, speedOf (read, cue)) + held;

            /*  As long as the cue plays (namespace draft §55): its edit's
                sections put together while the edit is open, else its file. */
            const auto length = playedLengthOf (cue, durations);

            if (! length.has_value())
                return std::nullopt;

            const auto span = *length - read.number (cue, "media", "startOffset");
            return span > 0.0 ? std::optional<double> (onTheClock (span, speedOf (read, cue)) + held) : std::nullopt;
        }

        /*  Which range a media cue is in `offset` seconds after it started, and
            which pass of it.

            A CUE WITH RANGES IS A PLAYLIST OVER ONE FILE (§3.24), so this is
            arithmetic over the passes in order rather than a lookup. A range
            that plays for ever swallows everything after it, which is right:
            nothing gets past a bed. */
        void placeInRanges (const Reader& read, const juce::ValueTree& cue, double sinceStart,
                            PlannedRun& out, std::vector<Confusion>& confused,
                            const std::map<std::string, double>* durations)
        {
            /*  ITS DELAY FIRST (namespace draft §70, AOV): a sound held back is
                at `sinceStart` less its delay, and one the instant finds still
                inside it starts the rest of the delay later, from its top. */
            const auto held = heldBackOf (read, cue);
            out.heldFor = held > 0.0 ? std::max (held - sinceStart, 0.0) : 0.0;

            //  Only a sound held back is moved: any other is where it always was, a hair before its start included.
            const auto offset = held > 0.0 ? std::max (sinceStart - held, 0.0) : sinceStart;

            /*  `offset` IS THE CLOCK'S, seconds since the cue started, and the
                file has moved its own speed times as far (§22.5). */
            const auto progress = offset * speedOf (read, cue);

            auto index = 0;
            auto remaining = progress;

            for (const auto& child : cue)
            {
                if (child.getType().toString() != "Range")
                    continue;

                const auto in = read.number (child, "range", "in");
                const auto span = playedOutOf (child, in, read.number (child, "range", "out"),
                                               playedLengthOf (cue, durations)) - in;
                const auto passes = read.integer (child, "range", "loops");

                if (! (span > 0.0))
                {
                    ++index;
                    continue;
                }

                if (passes <= 0)
                {
                    /*  FOR EVER, AND THE POSITION IS OPERATOR-TIMED. Which pass
                        a bed is on, and how far into it, is a fact about how
                        long somebody held the scene - not about the show. §3.24
                        settles this as solve-in-practice: land at the start of
                        the range, pass one, and SAY SO. */
                    out.range = index;
                    out.pass = 1;
                    out.offset = in;

                    confused.push_back ({ out.cue, confusion::endlessRange,
                                          "the start of range " + std::to_string (index)
                                            + ", pass 1" });
                    return;
                }

                const auto whole = span * static_cast<double> (passes);

                if (remaining < whole)
                {
                    const auto pass = static_cast<int> (remaining / span);

                    out.range = index;
                    out.pass = pass + 1;
                    out.offset = in + (remaining - static_cast<double> (pass) * span);
                    return;
                }

                remaining -= whole;
                ++index;
            }

            /*  Past the end of every range: the cue is over, and the caller has
                already decided it is live, so it sits at the last instant it
                had. */
            /*  AND A CUE WITH NO RANGES IS WHERE ITS FILE HAS GOT TO, counted
                from where the cue starts in it. The arm takes a run's offset as
                a place in the FILE (`requestArmOn`), and until 2026-09-29 this
                handed it the seconds since the cue began - so a jump into a cue
                that starts two seconds into its file landed two seconds early. */
            out.range = index > 0 ? index - 1 : -1;
            out.pass = 1;
            out.offset = index > 0 ? progress : read.number (cue, "media", "startOffset") + progress;
        }

        //======================================================================
        /*  Whether a cue is still going when the walk reaches the target.

            EVERYTHING BEFORE THE TARGET IS AT ITS END STATE, which is §3.13's
            step 1 and is the only honest reading of a manual list: a cue fired
            at an earlier GO has had however long the actor took, so a finite
            one is over. What is NOT over is something that never ends on its
            own - a bed, a group looping for ever - and that is exactly what
            `endsOnItsOwn` already answers for the slot analysis. */
        bool stillGoing (const Walk& walk, const Placed& cue)
        {
            const auto found = walk.unbounded.find (cue.id);
            return found != walk.unbounded.end() && found->second;
        }

        /*  ONE READER FOR THE QUESTIONS ASKED EVERY TICK (K9): `walkTimes` and
            `roundSolvable` answer the running pane's `seekable` readout for
            every scene on every tick, and a Reader builds its table of
            defaults from the schema when it is made. Made once, read only. */
        const Reader& sharedReader()
        {
            static const Reader reader;
            return reader;
        }

        /*  Whether a group's header or footer holds a cue - the walk's own
            test, which is private to it. */
        bool hasCuesIn (const juce::ValueTree& group, const char* role)
        {
            const auto section = group.getChildWithName (juce::Identifier (role));

            if (! section.isValid())
                return false;

            for (const auto& child : section)
                if (isCueElement (child.getType().toString()))
                    return true;

            return false;
        }

        /*  A group's members as its first round plays them when nothing drew
            one: every enabled member, in the order they are written - what
            `Runner::membersOf` gives the seat (J1, HU). */
        std::vector<std::string> enabledMembers (const Reader& read, const juce::ValueTree& group)
        {
            std::vector<std::string> out;

            for (const auto& child : group)
                if (isCueElement (child.getType().toString()) && child.hasProperty (idProperty)
                     && read.flag (child, "cue", "enabled"))
                    out.push_back (child[idProperty].toString().toStdString());

            return out;
        }
    }

    RoundPlan planRound (const Reader& read, const doc::ShowDocument& document,
                         const std::map<std::string, double>* durations,
                         const juce::ValueTree& group, const std::vector<std::string>& round,
                         double seconds, const std::string& countedFrom,
                         const std::vector<std::string>& stopped, bool wrap = false);

    void expandInnerRounds (const Reader& read, const doc::ShowDocument& document,
                            const std::map<std::string, double>* durations,
                            std::vector<PlannedRun>& runs, std::size_t from,
                            const std::vector<std::string>& stopped,
                            std::vector<Confusion>& confused);

    std::optional<double> secondInScene (const Reader& read, const doc::ShowDocument& document,
                                         const std::map<std::string, double>* durations,
                                         const std::vector<std::string>& path, std::size_t at,
                                         double offset);

    void planTarget (const Reader& read, const doc::ShowDocument& document,
                     const std::map<std::string, double>* durations,
                     const Walk& walk, const Placed& target, double offset,
                     const std::vector<std::string>& stopped, Plan& plan);

        /*  THE TARGET'S OWN PART OF A PLAN: its groups, outermost first, the
            members sounding beside it in its chain, and itself at the offset.
            One function for the two readings - the order's target and every
            step of the history's - so a scene is built the same way whichever
            clock placed it. `offset` is seconds into the target; the caller
            has decided it has fired. `planTarget`, below, is this and then
            every looping scene it placed with nothing under it given its round
            (K9's review). */
        static void planTargetOnce (const Reader& read, const doc::ShowDocument& document,
                             const std::map<std::string, double>* durations,
                             const Walk& walk, const Placed& target, double offset,
                             const std::vector<std::string>& stopped, Plan& plan)
        {
            const auto wasStopped = [&stopped] (const std::string& cueId)
            {
                return std::find (stopped.begin(), stopped.end(), cueId) != stopped.end();
            };

            /*  A GROUP ALREADY IN THE PLAN IS NOT PUSHED AGAIN: two members of
                one manual scene fired at two GOs share it, and the builder
                would otherwise make the scene twice. */
            const auto planned = [&plan] (const std::string& cueId)
            {
                return std::any_of (plan.runs.begin(), plan.runs.end(),
                                    [&cueId] (const PlannedRun& run) { return run.cue == cueId; });
            };

            //----------------------------------------------------------------------
            /*  AND THE TARGET, if it has fired at all. Its groups come with it,
                outermost first, because a member sounds as part of its scene. */
            {
                for (const auto& groupId : target.ancestors)
                {
                    if (planned (groupId))
                        continue;

                    PlannedRun group;
                    group.cue = groupId;

                    /*  ITS OWN GROUPS, the ones before it in the chain, so that a
                        jump into a scene inside a scene builds the inner group
                        UNDER the outer one. Empty, the builder made every
                        ancestor a top-level run and the scheduler saw two scenes
                        where the show had one inside the other. Found on the way
                        to seating a group at an offset (2026-09-18). */
                    group.ancestors.assign (target.ancestors.begin(),
                                            std::find (target.ancestors.begin(),
                                                       target.ancestors.end(), groupId));
                    plan.runs.push_back (group);

                    const auto node = document.findById (groupId);

                    if (node.isValid() && read.text (node, "group", "selection") == "shuffle"
                         && read.integer (node, "group", "seed") == 0)
                        plan.confused.push_back ({ groupId, confusion::drawnOrder,
                                                   "the order the show is written in" });

                    if (node.isValid() && read.integer (node, "group", "loops") != 1)
                        plan.confused.push_back ({ groupId, confusion::unknownRound,
                                                   "round one" });
                }

                /*  AND THE MEMBERS SOUNDING BESIDE IT.

                    Inside a timeline group or an automatic sequence there is no
                    person between the members - the second starts when the first
                    completes, or at its own offset from the group's entry - so the
                    document knows exactly what else is going when the target is
                    `offset` seconds in. That is the one place where "everything
                    before the target is at its end state" is FALSE, and it is false
                    because there was no GO in between to make it true.

                    A load-to-time into the middle of a scene depends on this
                    entirely: without it the jump would land the cue somebody asked
                    for and silence everything it was playing against.

                    The walk has already done the arithmetic - every cue in a timed
                    chain carries its seconds from that chain's entry - so this is a
                    comparison rather than a second calculation, which is the whole
                    reason that walk is shared with the slot analysis. */
                /*  AND THE TARGET MAY BE THE SCENE ITSELF (2026-09-18). A member
                    is placed inside its chain; a group that IS the chain's origin
                    is not timed - nothing placed it - but its members are, and
                    they are counted from its entry. So "the scene, `offset`
                    seconds in" reads the same members against the same clock,
                    with the offset itself as the instant. This is what lets a
                    running group be re-seated at another second of its own
                    timeline, which is what scrubbing a group in the running pane
                    asks for. */
                /*  AND A CODE THAT RUNS UNTIL IT IS STOPPED (namespace draft §59,
                    TC.7), aimed at inside its chain: not timed, but its start a
                    known second of it, so its scene is read at that second plus
                    the offset as a timed member's is. */
                const auto untilStopped = ! target.timed && target.element == "Timecode"
                                           && ! target.startChain.empty();

                const auto chain = target.timed ? target.chain
                                 : target.element == "Group" ? target.id
                                 : untilStopped ? target.startChain
                                               : std::string {};

                if (! chain.empty())
                {
                    const auto at = (target.timed || untilStopped) ? target.from + offset : offset;

                    /*  WHAT EACH INNER GROUP WAS FOUND TO BE, by identifier, so
                        that its members can follow it: a group that is DUE will
                        spawn its own members when it fires, so planning them too
                        would have each of them twice; one that is FINISHED has
                        had them, whatever their own seconds say. Groups are placed
                        before their members, so the answer is always there. */
                    std::map<std::string, std::string> innerWhen;

                    for (const auto& entry : walk.placed)
                    {
                        /*  AND A CODE THAT RUNS UNTIL IT IS STOPPED (namespace
                            draft §59, TC.7): one end, so not timed, but its
                            start a known second of the chain - sounding from
                            there for as long as the scene is. */
                        /*  AND A SCENE THE MACHINE PACES that never ends, or whose
                            end is not known (audit 2026-12-27, cue-5): what goes
                            round for ever inside it, or its own rounds. Its round
                            is worked out after this, as a looping one's is. */
                        const auto endless = ! entry.timed && entry.startChain == chain
                                               && (entry.element == "Timecode"
                                                     || (entry.element == "Group" && roundSolvable (entry.node)));

                        if (entry.id == target.id || ((! entry.timed || entry.chain != chain) && ! endless))
                            continue;

                        if (! read.flag (entry.node, "cue", "enabled"))
                            continue;

                        /*  Its own groups are already in the plan, above. */
                        if (std::find (target.ancestors.begin(), target.ancestors.end(),
                                       entry.id) != target.ancestors.end())
                            continue;

                        if (entry.element == "Media" && wasStopped (entry.id))
                            continue;

                        std::string inner;

                        for (const auto& groupId : entry.ancestors)
                            if (const auto seen = innerWhen.find (groupId); seen != innerWhen.end())
                                if (seen->second != planned::sounding)
                                    inner = seen->second;

                        if (inner == planned::due)
                            continue;

                        PlannedRun beside;
                        beside.cue = entry.id;
                        beside.ancestors = entry.ancestors;

                        /*  THE WHOLE CHAIN AND NOT ONLY THE NOISY PART. A jump has
                            to build the scene the scheduler is about to take over,
                            and a member missing from it is one the group will spawn
                            a second time - or, missing from the finished end, a
                            group that thinks it has not started.

                            EVERY KIND, not media alone (2026-09-18): a fade due
                            four seconds after the jump has to be waiting there, or
                            the scene the scheduler takes over never fires it. A
                            fade or a message the instant has already passed is
                            over - what it wrote is in the values and the trims. */
                        /*  AND HOW LONG BEFORE THE INSTANT IT STARTED, kept on a
                            run that is over too (namespace draft §115): the order
                            the chain's messages and fades are read in. */
                        const auto since = at - entry.from;

                        if (inner == planned::finished
                              || (! endless && entry.to <= at && ! messageStillGoing (read, entry, since)))
                        {
                            beside.when = planned::finished;
                            beside.offset = std::max (since, 0.0);
                        }
                        else if (at < entry.from)
                        {
                            beside.when = planned::due;
                            beside.startsIn = entry.from - at;
                        }
                        else if (entry.element == "Media")
                            placeInRanges (read, entry.node, since, beside, plan.confused, durations);
                        else if (entry.element == "Group")
                            beside.offset = since;
                        else if (entry.element == "Mic")
                        {
                            /*  A LIVE INPUT BESIDE THE TARGET IS SOUNDING
                                (Phase 9b), with no offset to be at. */
                        }
                        else if (entry.element == "Timecode")
                        {
                            /*  A CODE BESIDE THE TARGET (namespace draft §59,
                                TC.7) is that far past its start, as a sound
                                is that far into its file: the run starts it at
                                its `from` plus that, on the sounds' sample. One
                                whose length the instant has passed is over,
                                above. */
                            beside.offset = since;
                        }
                        else if (entry.element == "Osc" || entry.element == "Midi")
                        {
                            /*  A CURVE OR A FADE THE INSTANT LANDS INSIDE goes
                                on from there (namespace draft §115): seated
                                sounding, `since` seconds in, its run writing
                                the rest. What it holds at the instant is in
                                the values, marked as its run's to write. */
                            beside.offset = since;
                        }
                        else
                        {
                            beside.when = planned::finished;
                            beside.offset = std::max (since, 0.0);
                        }

                        if (entry.element == "Group")
                            innerWhen[entry.id] = beside.when;

                        plan.runs.push_back (beside);
                    }
                }

                /*  A SCENE THE WALK CANNOT TIME, JUMPED INTO, IS SEATED IN ITS
                    FIRST ROUND, WHOLE (K9, 2026-10-02, namespace draft §23.18).

                    A timeline or an automatic sequence that loops, shuffles,
                    plays some of its members or has a header gives its members
                    no seconds (§13.8), so a jump onto it, or onto one of its
                    members, planned the scene and the member aimed at and
                    nothing beside it. The seat made the scene's job over that:
                    a timeline ends a round only when it has a run for every
                    member, and it spawns them only when a round begins - so it
                    waited for ever, as §23.8 recorded. The scene is in round one
                    (`unknown-round`, J1's HU), so round one is solved as if it
                    played once - every enabled member, in the written order,
                    which is what the seat writes as the round - at the second
                    the jump asks for: the aimed member's start in it plus the
                    offset, or the scene's own offset less its pre-wait when the
                    scene itself is aimed at. (Past the round's end it was
                    clamped there, and only the scene the target is, or is a
                    member of, was seated; the review changed both, below.) */
                /*  (K9's review, 2026-10-03:) ANY LOOPING SCENE ON THE TARGET'S
                    PATH, and the scene seated is the outermost the machine
                    paces above it - a timeline holding a looping scene the
                    target is in is seated whole too, or it waited for its other
                    members for ever. The second is the target's in that scene's
                    round one, counted down the path (`secondInScene`), and
                    WRAPPED into its rounds when their length is known: past
                    round one is round two at its second (MN), and past every
                    round the scene is over, seated done - never round one
                    clamped to its end, which then drew the next round (MM).
                    Below nought - aimed into its own pre-wait - its members are
                    due, the rest of the pre-wait still to run (MR). */
                std::vector<std::string> path (target.ancestors.begin(), target.ancestors.end());
                path.push_back (target.id);

                const auto nodeAt = [&document, &path, &target] (std::size_t index)
                {
                    return index + 1 == path.size() ? target.node : document.findById (path[index]);
                };

                const auto looping = [] (const juce::ValueTree& node)
                {
                    return node.isValid() && roundSolvable (node) && ! walkTimes (node);
                };

                auto loopingAt = path.size();

                for (auto index = path.size(); index-- > 0;)
                    if (looping (nodeAt (index)))
                    {
                        loopingAt = index;
                        break;
                    }

                const auto ownGroupOf = [&walk] (const std::string& groupId) -> const Placed*
                {
                    for (const auto& entry : walk.placed)
                        if (entry.id == groupId)
                            return &entry;

                    return nullptr;
                };

                /*  Where the scene's own clock starts, counted the walk's way:
                    from its entry, its pre-wait among it, when nothing placed
                    it; from its start when a chain above did. */
                const auto ownPreWait = [&read, &ownGroupOf] (const std::string& groupId,
                                                             const juce::ValueTree& node)
                {
                    const auto* placed = ownGroupOf (groupId);
                    return placed != nullptr && placed->timed ? 0.0
                                                              : read.number (node, "cue", "preWait");
                };

                if (loopingAt < path.size())
                {
                    auto outer = loopingAt;

                    while (outer > 0 && roundSolvable (nodeAt (outer - 1)))
                        --outer;

                    const auto roundOf = path[outer];
                    const auto roundNode = nodeAt (outer);
                    const auto members = enabledMembers (read, roundNode);
                    const auto lead = ownPreWait (roundOf, roundNode);
                    const auto aimedAtScene = outer + 1 == path.size();

                    /*  A group aimed at counts its offset from its entry, its
                        pre-wait among it; inside a round its start is where its
                        pre-wait ended. */
                    const auto ownOffset = target.element == "Group" && ! aimedAtScene
                                             ? offset - read.number (target.node, "cue", "preWait")
                                             : offset;

                    const auto second = aimedAtScene
                                          ? offset - lead
                                          : secondInScene (read, document, durations, path, outer,
                                                           ownOffset).value_or (0.0);

                    const auto round = planRound (read, document, durations, roundNode, members,
                                                  second, {}, stopped, true);

                    /*  WHAT THE ANCESTORS LOOP PUT BELOW THE SCENE goes: the
                        round places those groups itself, under it. */
                    const auto below = [&path, outer] (const PlannedRun& run)
                    {
                        return std::find (path.begin() + static_cast<std::ptrdiff_t> (outer) + 1,
                                          path.end(), run.cue) != path.end();
                    };

                    plan.runs.erase (std::remove_if (plan.runs.begin(), plan.runs.end(), below),
                                     plan.runs.end());

                    if (aimedAtScene)
                    {
                        PlannedRun run;
                        run.cue = target.id;
                        run.ancestors = target.ancestors;
                        plan.runs.push_back (run);
                    }

                    PlannedRun* sceneRun = nullptr;

                    for (auto& candidate : plan.runs)
                        if (candidate.cue == roundOf)
                            sceneRun = &candidate;

                    if (sceneRun == nullptr)
                        return;

                    if (round.over)
                    {
                        sceneRun->when = planned::finished;
                        return;
                    }

                    /*  The scene's own planned run says how far into it the
                        round is, so its run reads that many seconds in - the
                        convention a walked scene's offset has - and which round
                        that is, and where it began. */
                    const auto before = round.length.has_value() && round.round > 1
                                          ? *round.length * static_cast<double> (round.round - 1)
                                          : 0.0;

                    sceneRun->offset = lead + before + round.at;
                    sceneRun->round = round.round;
                    sceneRun->roundFrom = lead + before;

                    /*  Its members under it, with the scene's own groups above
                        them: the round's runs count their ancestors from the
                        scene down. */
                    const std::vector<std::string> above (path.begin(),
                                                          path.begin() + static_cast<std::ptrdiff_t> (outer));

                    for (auto member : round.runs)
                    {
                        member.ancestors.insert (member.ancestors.begin(), above.begin(), above.end());
                        plan.runs.push_back (member);
                    }

                    plan.confused.insert (plan.confused.end(), round.confused.begin(), round.confused.end());
                    return;
                }

                if (target.element == "Media")
                {
                    PlannedRun run;
                    run.cue = target.id;
                    run.ancestors = target.ancestors;

                    if (! materialOf (read, target.node, durations).has_value()
                         && ! target.node.getChildWithName (juce::Identifier ("Range")).isValid())
                        plan.confused.push_back ({ target.id, confusion::unknownLength,
                                                  "the offset asked for, played from the top" });

                    placeInRanges (read, target.node, offset, run, plan.confused, durations);
                    plan.runs.push_back (run);
                }
                else
                {
                    PlannedRun run;
                    run.cue = target.id;
                    run.ancestors = target.ancestors;
                    run.offset = offset;

                    /*  A CODE AIMED AT PAST ITS LENGTH IS OVER (namespace draft
                        §59, TC.7): it has stopped by itself there (AHB). */
                    if (target.element == "Timecode")
                        if (const auto length = read.number (target.node, "timecode", "length");
                            length > 0.0 && offset >= length)
                            run.when = planned::finished;

                    /*  A MESSAGE CUE AIMED AT (namespace draft §115): sounding
                        while its curves or its fade are still moving at the
                        offset, over otherwise - what it said is in the values. */
                    if ((target.element == "Osc" || target.element == "Midi")
                          && ! messageStillGoing (read, target, offset))
                        run.when = planned::finished;

                    plan.runs.push_back (run);
                }
            }

        }

    //==============================================================================
    bool walkTimes (const juce::ValueTree& group)
    {
        /*  The walk's own gate (`Walk::timingInside`), asked of one group. */
        const auto& read = sharedReader();

        if (! roundSolvable (group))
            return false;

        return read.integer (group, "group", "loops") == 1
                 && read.integer (group, "group", "play") == 0
                 && read.text (group, "group", "selection") == "sequential"
                 && ! hasCuesIn (group, "Header");
    }

    bool roundSolvable (const juce::ValueTree& group)
    {
        /*  The machine paces it: a timeline, or a sequence that advances by
            itself. A sampler bank is played by hand whatever its `advance`
            says, a time group's members wait for a code (namespace draft §60),
            and a manual group has a person between its members. */
        if (! group.isValid() || group.getType().toString() != "Group")
            return false;

        return pacedByMachine (sharedReader().groupMode (group));
    }

    RoundPlan planRound (const Reader& read, const doc::ShowDocument& document,
                         const std::map<std::string, double>* durations,
                         const juce::ValueTree& group, const std::vector<std::string>& round,
                         double seconds, const std::string& countedFrom,
                         const std::vector<std::string>& stopped, bool wrap)
    {
        RoundPlan out;

        const auto groupId = group[idProperty].toString().toStdString();

        /*  THE SCENE AS IF IT PLAYED THIS ROUND ONCE: a copy, off the
            document, with no header and no footer, its members those of the
            round in the round's order, one round, all of them, no pre-wait -
            so the walk times it, and its seconds count from the round's start.
            A copy and not a second walk: whatever the walk and `planTarget`
            do for a scene that plays once - ranges, speeds, nested scenes,
            a fade due later - a round gets, and stays agreeing with. */
        auto copy = group.createCopy();

        for (auto i = copy.getNumChildren(); --i >= 0;)
        {
            const auto type = copy.getChild (i).getType().toString();

            if (type == "Header" || type == "Footer" || isCueElement (type))
                copy.removeChild (i, nullptr);
        }

        for (const auto& cueId : round)
        {
            const auto member = group.getChildWithProperty (idProperty, juce::String (cueId));

            if (member.isValid() && isCueElement (member.getType().toString()))
                copy.appendChild (member.createCopy(), nullptr);
        }

        copy.setProperty ("loops", 1, nullptr);
        copy.setProperty ("play", 0, nullptr);
        copy.setProperty ("selection", "sequential", nullptr);
        copy.setProperty ("preWait", 0.0, nullptr);

        juce::ValueTree list ("List");
        list.setProperty (idProperty, juce::String (groupId), nullptr);
        list.appendChild (copy, nullptr);

        Walk walk { read, durations };
        walk.visitList (list);

        const Placed* scene = nullptr;

        for (const auto& entry : walk.placed)
            if (entry.id == groupId && entry.ancestors.empty())
                scene = &entry;

        if (scene == nullptr)
            return out;

        /*  WHERE EACH MEMBER BEGINS, AND HOW LONG THE ROUND IS, read off the
            walk: a member it timed has both ends; the round is as long as its
            furthest member's end, known only when every member's is. A member
            whose length is unknown still has a start - every member of a
            timeline, and in a sequence the first one whose length stops the
            sum - and the members after that one in a sequence have none. */
        const auto timeline = isTimeline (read.groupMode (copy));
        auto everyLength = true;
        auto furthest = 0.0;
        auto startKnown = true;

        for (const auto& entry : walk.placed)
        {
            if (entry.timed && entry.chain == groupId)
                out.starts[entry.id] = entry.from;

            if (entry.ancestors.size() != 1)
                continue;

            if (startKnown)
                out.starts[entry.id] = entry.from;

            if (! entry.timed)
            {
                everyLength = false;

                if (! timeline)
                    startKnown = false;
            }
            else
                furthest = std::max (furthest, entry.to + read.number (entry.node, "cue", "postWait"));
        }

        if (everyLength)
            out.length = furthest;

        if (const auto from = out.starts.find (countedFrom); from != out.starts.end())
            seconds += from->second;

        /*  WRAPPED INTO THE SCENE'S ROUNDS, when the caller asks and the
            arithmetic allows (K9's review, 2026-10-03, MM/MN): every member
            plays every round (`play` nought, or as many as there are), so the
            rounds are all as long as this one, whatever order a shuffle draws
            - a sum or a furthest end does not depend on it. A second past the
            first round is in a later one, at that second of it; past every
            round the scene has, it is over. A scene that loops for ever only
            wraps. */
        if (wrap && seconds > 0.0 && out.length.has_value() && *out.length > 0.0)
        {
            const auto play = read.integer (group, "group", "play");
            const auto everyMember = play <= 0 || static_cast<std::size_t> (play) >= round.size();

            if (everyMember)
            {
                const auto whole = std::floor (seconds / *out.length);
                const auto loops = read.integer (group, "group", "loops");

                if (loops > 0 && whole >= static_cast<double> (loops))
                {
                    out.over = true;
                    out.round = loops;
                    out.at = *out.length;
                    return out;
                }

                out.round = static_cast<int> (whole) + 1;
                seconds -= whole * *out.length;
            }
        }

        /*  Clamped to the round's end and never to its start (K9's review,
            MR): below nought is a jump into the scene's own pre-wait, and its
            members are due by the rest of it. A seek clamps its own second at
            the round's start before it asks. */
        if (out.length.has_value())
            seconds = std::min (seconds, *out.length);

        out.at = seconds;

        /*  THE ROUND'S OWN SCENE IS NEVER GIVEN ITS ROUND AGAIN (2026-10-05,
            namespace draft §30.6, SU). `planTarget` hands every looping scene
            it placed with nothing under it to `expandInnerRounds` (K9's MP),
            and the scene this copy stands for is one: read off the DOCUMENT,
            it loops, shuffles or has a header. Whenever the walk timed none of
            its members - an automatic sequence whose first file this build
            cannot measure - nothing was under it, and its round was solved
            again, which solved it again, for ever: a seek or a jump on such a
            scene overflowed the stack. So the target is planned once, the
            scene's own run is left out, and only the scenes inside the round
            are expanded. Where any member was placed nothing changes: the
            scene was passed over as having something under it. */
        Plan plan;
        planTargetOnce (read, document, durations, walk, *scene, seconds, stopped, plan);

        plan.runs.erase (std::remove_if (plan.runs.begin(), plan.runs.end(),
                                         [&groupId] (const PlannedRun& made) { return made.cue == groupId; }),
                         plan.runs.end());

        expandInnerRounds (read, document, durations, plan.runs, 0, stopped, plan.confused);

        for (const auto& made : plan.runs)
            out.runs.push_back (made);

        /*  A MEMBER IN THE WAIT WRITTEN AFTER IT (K9's review, MO): over, and
            the round not to go on until the wait has run. Placed over, the
            sequence moved to its next member - or the round ended and the
            next began - the moment the seek landed, the wait lost. */
        for (const auto& entry : walk.placed)
        {
            if (entry.ancestors.size() != 1 || ! entry.timed)
                continue;

            const auto waits = read.number (entry.node, "cue", "postWait");

            if (! (waits > 0.0) || seconds < entry.to || seconds >= entry.to + waits)
                continue;

            for (auto& made : out.runs)
                if (made.cue == entry.id && made.when == planned::finished
                     && made.ancestors.size() == 1)
                {
                    made.when = planned::postWait;
                    made.startsIn = entry.to + waits - seconds;
                }
        }

        /*  A MEMBER WHOSE LENGTH IS NOT KNOWN is placed by its start alone, and
            says so: sounding from as far in as the round has gone if it has
            begun, due if not. In a sequence the members after it have no start
            the walk could give, and its job spawns them when their turn comes,
            as it would have. Without this a timeline with a file this build
            cannot read waited for that member's run for ever. */
        startKnown = true;
        const auto before = out.runs.size();

        for (const auto& entry : walk.placed)
        {
            if (entry.ancestors.size() != 1 || ! startKnown)
                continue;

            if (entry.timed)
                continue;

            if (std::find (stopped.begin(), stopped.end(), entry.id) != stopped.end())
                continue;

            /*  A CODE THAT RUNS UNTIL IT IS STOPPED (namespace draft §59, TC.7)
                is not a length nobody knows: the walk's own placing beside the
                target has it at its second already. In a sequence nothing after
                it has a start, since nothing comes after it until it is
                stopped. */
            if (entry.element == "Timecode")
            {
                if (! timeline)
                    startKnown = false;

                continue;
            }

            //  A scene is there already, placed by its start beside the rest (cue-5).
            if (std::any_of (out.runs.begin(), out.runs.end(), [&entry] (const PlannedRun& made) { return made.cue == entry.id; }))
            {
                if (! timeline)
                    startKnown = false;

                continue;
            }

            PlannedRun run;
            run.cue = entry.id;
            run.ancestors = entry.ancestors;

            if (seconds < entry.from)
            {
                run.when = planned::due;
                run.startsIn = entry.from - seconds;
            }
            else if (entry.element == "Media")
                placeInRanges (read, entry.node, seconds - entry.from, run, plan.confused, durations);
            else if (entry.element == "Group")
                run.offset = seconds - entry.from;
            else if (entry.element != "Mic")
            {
                run.when = planned::finished;
                out.losesOne = true;
            }

            plan.confused.push_back ({ entry.id, confusion::unknownLength,
                                       "placed by its start in the round" });
            out.runs.push_back (run);

            if (! timeline)
                startKnown = false;
        }

        /*  And a looping scene among them placed by its start gets its round. */
        expandInnerRounds (read, document, durations, out.runs, before, stopped, plan.confused);

        /*  AND WHAT THE ROUND'S MEMBERS HAD SAID BY THE SECOND (namespace draft
            §115), for a seek of a scene in its round. No mount table here: an
            event-kind node is the caller's to leave out. */
        Placing placing { out.values, out.midi, nullptr, plan.confused };
        placeRunMessages (read, document, nullptr, out.runs, 0, placing);

        out.confused = plan.confused;
        return out;
    }

    //==============================================================================
    void expandInnerRounds (const Reader& read, const doc::ShowDocument& document,
                            const std::map<std::string, double>* durations,
                            std::vector<PlannedRun>& runs, std::size_t from,
                            const std::vector<std::string>& stopped,
                            std::vector<Confusion>& confused)
    {
        /*  A LOOPING SCENE PLACED SOUNDING WITH NOTHING UNDER IT (K9's review,
            2026-10-03, MP). The walk gives a scene that loops, shuffles or has
            a header no seconds inside it, so a plan that placed one - inside a
            round a seek solved, inside a walked scene, beside a jump's target -
            placed the scene and nothing in it, and the seat made its job over
            no members: a timeline spawns only when a round begins, a sequence
            waits for an armed member, and it - and the scene around it - waited
            for ever. So it gets its round, as a jump onto it does: round one
            as written, solved at its own second (since its pre-wait ended, as a
            chain counts a member's), wrapped into its rounds; over past every
            round. Its own looping scenes come after it in the list and are
            reached by the same loop. */
        for (auto index = from; index < runs.size(); ++index)
        {
            const auto scene = runs[index];

            if (scene.when != planned::sounding)
                continue;

            const auto node = document.findById (scene.cue);

            /*  Whether or not the walk can time it (audit 2026-12-27, cue-5): one
                it times alone, for want of an end, has nothing under it here. */
            if (! node.isValid() || node.getType().toString() != "Group" || ! roundSolvable (node))
                continue;

            const auto underIt = std::any_of (runs.begin(), runs.end(),
                                              [&scene] (const PlannedRun& other)
                                              {
                                                  return ! other.ancestors.empty()
                                                           && other.ancestors.back() == scene.cue;
                                              });

            if (underIt)
                continue;

            const auto inner = planRound (read, document, durations, node, enabledMembers (read, node),
                                          scene.offset, {}, stopped, true);

            /*  BUT NOT WHERE THAT WOULD TAKE DOWN WHAT IT CANNOT PUT BACK (proofread
                2026-12-28, A5): a picture, a patch or a script, up with no end of
                its own, is placed as over. In a scene the walk does time, nothing
                is said under it, as before: one sought stays as it is, and one
                loaded or placed beside another begins from its top. */
            if (inner.losesOne && walkTimes (node))
                continue;

            if (inner.over)
            {
                runs[index].when = planned::finished;
                continue;
            }

            const auto began = inner.length.has_value() && inner.round > 1
                                 ? *inner.length * static_cast<double> (inner.round - 1)
                                 : 0.0;

            runs[index].round = inner.round;
            runs[index].roundFrom = began;

            for (auto member : inner.runs)
            {
                member.ancestors.insert (member.ancestors.begin(), scene.ancestors.begin(),
                                         scene.ancestors.end());
                runs.push_back (member);
            }

            confused.insert (confused.end(), inner.confused.begin(), inner.confused.end());
        }
    }

    std::optional<double> secondInScene (const Reader& read, const doc::ShowDocument& document,
                                         const std::map<std::string, double>* durations,
                                         const std::vector<std::string>& path, std::size_t at,
                                         double offset)
    {
        /*  WHERE THE TARGET IS IN ROUND ONE OF THE SCENE `path[at]`, counted
            down the path (K9's review): the walk of that round times the
            target when every scene between is walked; otherwise the scene on
            the path below this one has a start here, and the target's second
            in it is asked of it the same way. Nothing when a start on the way
            is not known. */
        const auto node = document.findById (path[at]);

        if (! node.isValid())
            return std::nullopt;

        const auto probe = planRound (read, document, durations, node, enabledMembers (read, node),
                                      0.0, {}, {});

        const auto& target = path.back();

        if (const auto found = probe.starts.find (target); found != probe.starts.end())
            return found->second + offset;

        if (at + 1 >= path.size() || path[at + 1] == target)
            return std::nullopt;

        const auto child = probe.starts.find (path[at + 1]);

        if (child == probe.starts.end())
            return std::nullopt;

        const auto inner = secondInScene (read, document, durations, path, at + 1, offset);

        if (! inner.has_value())
            return std::nullopt;

        return child->second + *inner;
    }

    void planTarget (const Reader& read, const doc::ShowDocument& document,
                     const std::map<std::string, double>* durations,
                     const Walk& walk, const Placed& target, double offset,
                     const std::vector<std::string>& stopped, Plan& plan)
    {
        const auto from = plan.runs.size();
        planTargetOnce (read, document, durations, walk, target, offset, stopped, plan);
        expandInnerRounds (read, document, durations, plan.runs, from, stopped, plan.confused);
    }

    RoundPlan solveRound (const doc::ShowDocument& document,
                          const std::map<std::string, double>* durations,
                          const juce::ValueTree& group,
                          const std::vector<std::string>& round,
                          double seconds)
    {
        return planRound (sharedReader(), document, durations, group, round, seconds, {}, {});
    }
    //==============================================================================
    Plan solve (const doc::ShowDocument& document,
                const std::map<std::string, double>* durations,
                const tree::MountTable* mounts,
                const Aim& aim)
    {
        Plan plan;
        plan.aim = aim;

        const Reader read;
        Walk walk { read, durations };

        const auto lists = document.root().getChildWithName (juce::Identifier ("Lists"));
        auto list = juce::ValueTree {};

        for (const auto& candidate : lists)
            if (candidate.getType().toString() == "List"
                 && candidate[idProperty].toString().toStdString() == aim.list)
                list = candidate;

        if (! list.isValid())
            return plan;

        walk.visitList (list);

        const Placed* target = nullptr;

        for (const auto& entry : walk.placed)
            if (entry.id == aim.cue)
                target = &entry;

        if (target == nullptr)
            return plan;

        plan.ok = true;

        /*  THE POINTER LANDS AFTER THE TARGET, positionally (§3.5): a jump puts
            the operator where the next GO would take the show on, which is what
            "take it back to cue 12" leaves them wanting. */
        /*  THE NEXT PLACE THE POINTER MAY STAND, which is not always the next
            row. The pointer may now be PARKED on a member of any group
            (decision X, 2026-09-16), but a jump may not LEAVE it there: a jump
            into the middle of a timeline scene leaves the pointer after the
            SCENE, because the scene is about to fire its third member itself
            and a press landing on it would fire it twice.
            `ShowWalk::Placed::mayLandHere` carries that narrower rule and says
            why it is narrower. */
        for (const auto& entry : walk.placed)
            if (entry.row > target->row && entry.mayLandHere)
            {
                plan.standby = entry.id;
                break;
            }

        /*  Whether the target itself has fired. -1 means the pointer is ON it
            and nothing of it has happened, which is a different position from
            nought seconds in - and the difference is whether its own values are
            set and its own sound is going. */
        const auto fired = aim.offset >= 0.0;

        //----------------------------------------------------------------------
        /*  THE VALUE HALF: one forward pass, last writer wins, the whole list.

            NOT STOPPED AT A STRUCTURAL WAYPOINT, deliberately. A group boundary
            bounds what is RUNNING - the footer has run and nothing it started
            is still going - and bounds nothing at all about what is SET. A
            level somebody chose in act one is still chosen in act three, and a
            walk that stopped at a boundary would quietly lose it.

            AND THE TARGET'S OWN CHAIN BY TIME, NOT BY ROW (namespace draft
            §115). Inside a timeline or an automatic sequence there is no
            person between the members, so the document knows which of them
            had spoken `offset` seconds in - and the rows do not: a member
            listed before the target may be due after the instant, one listed
            after it may have fired before. Read by row, a jump into a scene
            sent the future and lost the past, and aimed at the scene itself
            sent nothing of it at all, every member's row being after the
            scene's. So the chain's timed members are left to the run half,
            which places each at its second, and are read off those runs
            below; everything outside the chain is at its end state, by row,
            as §3.13 says of a manual list. The trims, the same pass. */
        Placing placing { plan.values, plan.midi, &plan.trims, plan.confused };

        const auto untilStopped = ! target->timed && target->element == "Timecode"
                                    && ! target->startChain.empty();
        const auto chain = ! fired ? std::string {}
                         : target->timed ? target->chain
                         : target->element == "Group" ? target->id
                         : untilStopped ? target->startChain
                                        : std::string {};

        const auto inChain = [&chain] (const Placed& entry)
        {
            return ! chain.empty() && entry.timed && entry.chain == chain;
        };

        for (const auto& entry : walk.placed)
        {
            /*  The target itself is read from its run when it has fired -
                at the offset, where a curve or a fade of its own is partway. */
            if (entry.row >= target->row)
                break;

            read.pass (entry.node);

            if (inChain (entry))
                continue;

            if (entry.element != "Osc" && entry.element != "Midi" && entry.element != "Fade")
                continue;

            if (! read.flag (entry.node, "cue", "enabled"))
                continue;

            if (entry.element == "Fade")
                placeTrim (read, document, entry.node, std::nullopt, placing);
            else
                placeMessages (read, entry.node, std::nullopt, false, mounts, placing);
        }

        //----------------------------------------------------------------------
        /*  THE RUN HALF, and it is a much shorter list than the value half.

            Everything before the target is at its end state, so what is still
            going is: whatever never ends on its own and nothing stopped, and
            the target's own chain at the offset. */
        std::vector<std::string> stopped, stoppedInScene;
        read.forgetSwitches();

        for (const auto& entry : walk.placed)
        {
            /*  IN THE TARGET'S OWN CHAIN, BY TIME (audit 2026-12-27, cue-4), as
                its messages and trims are read: a stop written on an earlier
                row may be due long after the second aimed at, and one after the
                scene aimed at long gone. A fade, and a stop that fades, has
                stopped nothing until it lands. */
            const auto here = inChain (entry);

            if (entry.row > target->row && ! here)
                continue;

            if (entry.row <= target->row)
                read.pass (entry.node);

            const auto ended = whatItStops (read, entry.node);

            if (ended.empty())
                continue;

            const auto takes = entry.element == "Fade" ? read.number (entry.node, "fade", "duration")
                             : read.text (entry.node, "transport", "verb") == "fade" ? read.number (entry.node, "transport", "duration")
                             : 0.0;
            const auto second = target->timed || untilStopped ? target->from + aim.offset : aim.offset;

            /*  THE TARGET'S OWN ROW COUNTS A FADE ONLY ONCE IT HAS ARRIVED. */
            const auto arrived = here ? second >= entry.from + takes
                                      : entry.row < target->row || entry.element == "Transport"
                                          || aim.offset >= read.number (entry.node, "cue", "preWait") + takes;

            if (arrived)
                (entry.row <= target->row ? stopped : stoppedInScene).push_back (ended);
        }

        read.forgetSwitches();

        const auto wasStopped = [&stopped, &stoppedInScene] (const std::string& cueId)
        {
            return std::find (stopped.begin(), stopped.end(), cueId) != stopped.end()
                || std::find (stoppedInScene.begin(), stoppedInScene.end(), cueId) != stoppedInScene.end();
        };

        for (const auto& entry : walk.placed)
        {
            if (entry.row >= target->row)
                break;

            read.pass (entry.node);

            if ((entry.element != "Media" && entry.element != "Mic" && entry.element != "Timecode")
                  || ! read.flag (entry.node, "cue", "enabled"))
                continue;

            if (! stillGoing (walk, entry) || wasStopped (entry.id))
                continue;

            /*  NOT A CODE OF THE TARGET'S OWN CHAIN (namespace draft §59, TC.7):
                where that one has got to is arithmetic, not an actor's pace -
                the target's part of the plan places it at its second. */
            if (entry.element == "Timecode" && ! entry.startChain.empty() && fired
                  && (entry.startChain == target->startChain || entry.startChain == target->id))
                continue;

            /*  Still going, and where in it is operator-timed. `placeInRanges`
                lands it at the start of its endless range and says so. A mic
                cue has no range and nothing to place: it is sounding (Phase 9b). */
            PlannedRun run;
            run.cue = entry.id;
            run.ancestors = entry.ancestors;

            if (entry.element == "Media")
                placeInRanges (read, entry.node, 0.0, run, plan.confused, durations);

            /*  A CODE THAT RUNS UNTIL IT IS STOPPED (namespace draft §59,
                TC.7), fired at an earlier manual step: running, and how far it
                has got is however long the actor took. Landed at its start, as
                a bed lands at the start of its endless range, and said. */
            if (entry.element == "Timecode")
                plan.confused.push_back ({ entry.id, confusion::endlessCode, "its start" });

            plan.runs.push_back (run);
        }

        if (fired && read.flag (target->node, "cue", "enabled"))
        {
            const auto from = plan.runs.size();
            planTarget (read, document, durations, walk, *target, aim.offset, stopped, plan);

            /*  AND WHAT THE TARGET'S CHAIN HAD SAID BY THE INSTANT, off the runs
                it placed (namespace draft §115): after the rows outside it, so
                the chain's writers are the later ones. */
            placeRunMessages (read, document, mounts, plan.runs, from, placing);
        }

        /*  WHAT THIS RUN HAS SWITCHED BY THE PLACE (PK): every enable and
            disable cue before it, and the target itself once it has fired. */
        if (fired)
            read.pass (target->node);

        plan.switched = read.switches();

        return plan;
    }

    //==============================================================================
    Plan solveHistory (const doc::ShowDocument& document,
                       const std::map<std::string, double>* durations,
                       const tree::MountTable* mounts,
                       const Aim& aim,
                       const std::vector<Step>& steps)
    {
        /*  WHEN THE AIMED CUE WAS FIRED, most recently. Without that there is
            no clock to read the rest against, and the order is the answer. */
        std::int64_t firedAt = -1;

        /*  NEVER A DOH! STEP (2026-10-01, PRD §3.32): a `d` records that a GO
            was taken back, and the GO's own step is gone with it - read as a
            firing, it would place the cue at the moment it was taken back. */
        for (const auto& step : steps)
            if (step.cue == aim.cue && step.origin != 'd')
                firedAt = step.tick;

        if (firedAt < 0)
            return solve (document, durations, mounts, aim);

        Plan plan;
        plan.aim = aim;
        plan.how = "history";

        const Reader read;
        Walk walk { read, durations };

        const auto lists = document.root().getChildWithName (juce::Identifier ("Lists"));
        auto list = juce::ValueTree {};

        for (const auto& candidate : lists)
            if (candidate.getType().toString() == "List"
                 && candidate[idProperty].toString().toStdString() == aim.list)
                list = candidate;

        if (! list.isValid())
            return plan;

        walk.visitList (list);

        const auto placedOf = [&walk] (const std::string& cueId) -> const Placed*
        {
            for (const auto& entry : walk.placed)
                if (entry.id == cueId)
                    return &entry;

            return nullptr;
        };

        const auto* target = placedOf (aim.cue);

        if (target == nullptr)
            return plan;

        plan.ok = true;

        /** Whether a cue never ends on its own: a bed, a loop for ever. */
        const auto endless = [&walk] (const std::string& cueId)
        {
            const auto found = walk.unbounded.find (cueId);
            return found != walk.unbounded.end() && found->second;
        };

        /*  THE INSTANT: the aimed cue's step plus the offset, in ticks. "Before
            it fired" is the tick before its step, so its own step - and every
            other step on the same tick - is in the future. */
        const auto ticksIn = aim.offset >= 0.0
                               ? static_cast<std::int64_t> (std::llround (aim.offset * static_cast<double> (TickClock::rateHz)))
                               : -1;
        plan.instant = firedAt + ticksIn;

        /*  EVERYTHING THAT HAD HAPPENED BY THEN, oldest first, which is the
            order values and stops resolve in: a stop after a fire ends the
            run, a fire after a stop is a new one. */
        std::vector<Step> past;

        for (const auto& step : steps)
            if (step.tick <= plan.instant)
                past.push_back (step);

        std::stable_sort (past.begin(), past.end(),
                          [] (const Step& a, const Step& b) { return a.tick < b.tick; });

        std::vector<std::string> stopped;
        std::string lastGo;
        Placing placing { plan.values, plan.midi, &plan.trims, plan.confused };

        /*  A CUE FIRED AGAIN REPLACES ITS EARLIER SELF: the runs its earlier
            step planned - itself, and a scene's members - go before the later
            step plans them, so one cue is one run whatever the night did. */
        const auto unplan = [&plan] (const std::string& cueId)
        {
            plan.runs.erase (std::remove_if (plan.runs.begin(), plan.runs.end(),
                                             [&cueId] (const PlannedRun& run)
                                             {
                                                 return run.cue == cueId
                                                     || std::find (run.ancestors.begin(),
                                                                   run.ancestors.end(), cueId)
                                                          != run.ancestors.end();
                                             }),
                             plan.runs.end());
        };

        for (const auto& step : past)
        {
            /*  A PRESS ON A SAMPLER STRIP IS NOT SOLVED BACK INTO (plan
                decision 9): the history keeps it so the live recorder can, and
                a jump re-arms the bank and leaves the hands to play it. */
            if (step.origin == 'p')
                continue;

            /*  NOR A DOH! (2026-10-01): it fired nothing. */
            if (step.origin == 'd')
                continue;

            const auto* entry = placedOf (step.cue);

            if (entry == nullptr || ! read.flag (entry->node, "cue", "enabled"))
                continue;

            const auto seconds = static_cast<double> (plan.instant - step.tick) / static_cast<double> (TickClock::rateHz);

            if (step.origin == 'g')
                lastGo = step.cue;

            if (entry->element == "Transport")
            {
                const auto targetCue = read.text (entry->node, "transport", "target");

                if (! targetCue.empty() && ! isNotAStop (read, entry->node))
                {
                    stopped.push_back (targetCue);
                    unplan (targetCue);
                }

                continue;
            }

            /*  A MESSAGE FIRED AT A STEP IS A VALUE, last writer by time: an OSC
                cue's messages, a MIDI cue's state (namespace draft §115). Over
                by the instant - what it holds is its end state. */
            if (entry->element == "Osc" || entry->element == "Midi")
            {
                placeMessages (read, entry->node, std::nullopt, false, mounts, placing);
                continue;
            }

            if (entry->element == "Fade")
            {
                /*  WHOLE ONCE ITS TIME HAS PASSED, and the part of it that had
                    happened inside it: a fade three seconds into six has moved
                    its target half of the way. */
                placeTrim (read, document, entry->node, seconds, placing);

                //  And its stop, once it has arrived (B6).
                if (const auto ended = whatItStops (read, entry->node); ! ended.empty()
                      && seconds >= read.number (entry->node, "cue", "preWait")
                                      + read.number (entry->node, "fade", "duration"))
                {
                    stopped.push_back (ended);
                    unplan (ended);
                }

                continue;
            }

            if (entry->element != "Media" && entry->element != "Group" && entry->element != "Mic"
                  && entry->element != "Timecode")
                continue;

            /*  A CODE WHOSE LENGTH HAS RUN BY THE INSTANT IS OVER (namespace
                draft §59, TC.7), as a sound that has run out is; one that runs
                until it is stopped is that many seconds past its start. */
            if (entry->element == "Timecode")
                if (const auto length = read.number (entry->node, "timecode", "length");
                    length > 0.0 && seconds >= length)
                {
                    unplan (entry->id);
                    continue;
                }

            /*  A SOUND THAT HAS RUN OUT BY THE INSTANT IS OVER, and is left
                out rather than planned at its last instant: the order reading
                plans a target the operator has DECLARED live, and the history
                reading knows better. A file whose length this build cannot
                read is planned at the offset and said to be a guess, which is
                what the order does for the same case. */
            if (entry->element == "Media")
            {
                const auto material = materialOf (read, entry->node, durations);
                const auto ranged = entry->node.getChildWithName (juce::Identifier ("Range")).isValid();

                if (material.has_value() && seconds >= *material)
                {
                    unplan (entry->id);
                    continue;
                }

                if (! material.has_value() && ! ranged && ! endless (entry->id))
                    plan.confused.push_back ({ entry->id, confusion::unknownLength,
                                              "the seconds since it was fired, played from there" });
            }

            /*  A TIMED SCENE THAT IS WHOLLY OVER is left out too, by the
                same rule; a manual one, or one the walk cannot time, is
                planned at the offset and its members read as the order would. */
            if (entry->element == "Group")
            {
                auto lastEnd = -1.0;
                auto timed = false;

                for (const auto& member : walk.placed)
                    if (member.timed && member.chain == entry->id)
                    {
                        timed = true;
                        lastEnd = std::max (lastEnd, member.to);
                    }

                if (timed && seconds >= lastEnd && ! endless (entry->id))
                {
                    unplan (entry->id);
                    continue;
                }

                /*  AND ONE THAT LOOPS, OR SHUFFLES, ONCE EVERY ROUND IT HAS IS
                    OVER (K9's review, 2026-10-03, MM). Its members have no
                    seconds, but its rounds have a length when every member
                    plays every round and none of their lengths is unknown, and
                    no header is in the way: its pre-wait and that many rounds.
                    Planned at the offset, a scene GO'd ten minutes before the
                    instant was seated at the end of its first round, and drew
                    its second - heard in a moment the show had silent. */
                if (! timed && roundSolvable (entry->node) && ! walkTimes (entry->node)
                      && ! endless (entry->id) && ! hasCuesIn (entry->node, "Header"))
                {
                    const auto members = enabledMembers (read, entry->node);
                    const auto play = read.integer (entry->node, "group", "play");
                    const auto loops = read.integer (entry->node, "group", "loops");

                    if (loops > 0 && (play <= 0 || static_cast<std::size_t> (play) >= members.size()))
                    {
                        const auto probe = planRound (read, document, durations, entry->node, members,
                                                      0.0, {}, {});

                        if (probe.length.has_value()
                              && seconds >= read.number (entry->node, "cue", "preWait")
                                              + *probe.length * static_cast<double> (loops))
                        {
                            unplan (entry->id);
                            continue;
                        }
                    }
                }
            }

            unplan (entry->id);

            const auto from = plan.runs.size();
            planTarget (read, document, durations, walk, *entry, seconds, stopped, plan);

            /*  AND WHAT ITS CHAIN HAD SAID BY THE INSTANT (namespace draft
                §115): a scene fired at this step has had `seconds` of its own
                clock, and its messages and fades are read off the runs just
                placed - after the steps before this one, before the later. */
            placeRunMessages (read, document, mounts, plan.runs, from, placing);
        }

        /*  THE POINTER, where the last GO in the instant's past left it:
            positionally after the cue it fired (§3.5), or after the aimed cue
            when nothing in the past was a GO. */
        const auto* after = placedOf (lastGo.empty() ? aim.cue : lastGo);

        if (after != nullptr)
            for (const auto& entry : walk.placed)
                if (entry.row > after->row && entry.mayLandHere)
                {
                    plan.standby = entry.id;
                    break;
                }

        /*  WHAT THIS RUN HAD SWITCHED BY THE INSTANT (PK), from the enable
            and disable cues that fired before it, in the order they fired.
            Worked out last and on its own, because the steps above are things
            that DID fire: a bed disabled after it started is still playing,
            and asking the switches about its step would have dropped it. */
        for (const auto& step : past)
            if (step.origin != 'p' && step.origin != 'd')
                if (const auto* entry = placedOf (step.cue); entry != nullptr)
                    read.pass (entry->node);

        plan.switched = read.switches();

        return plan;
    }

    Plan solveAim (const doc::ShowDocument& document,
                   const std::map<std::string, double>* durations,
                   const tree::MountTable* mounts,
                   const Aim& aim,
                   const std::vector<Step>* steps)
    {
        if (steps != nullptr)
            return solveHistory (document, durations, mounts, aim, *steps);

        return solve (document, durations, mounts, aim);
    }

    //==============================================================================
    Plan solvePersistent (const doc::ShowDocument& document,
                          const std::map<std::string, double>* durations,
                          const tree::MountTable* mounts,
                          const std::string& listId,
                          const std::string& standbyCue,
                          bool ranOut)
    {
        Plan plan;
        plan.aim = { listId, standbyCue, -1.0 };
        plan.standby = standbyCue;

        const Reader read;
        Walk walk { read, durations };

        const auto lists = document.root().getChildWithName (juce::Identifier ("Lists"));
        auto list = juce::ValueTree {};

        for (const auto& candidate : lists)
            if (candidate.getType().toString() == "List"
                 && candidate[idProperty].toString().toStdString() == listId)
                list = candidate;

        if (! list.isValid())
            return plan;

        plan.ok = true;

        const auto section = list.getChildWithName (juce::Identifier ("Persistent"));
        const auto cart = isCart (list);

        if (! section.isValid() && ! cart)
            return plan;

        /*  WHERE THE POINTER IS, AS A ROW. Everything before it has happened;
            a stop there that names a persistent cue is the decision to end it.
            A pointer on nothing - a list nobody has parked on - is the top of
            the list, so nothing has happened and nothing is suspended.

            UNLESS IT IS EMPTY BECAUSE THE LIST RAN OUT, which is the opposite
            fact and looks exactly the same from here: since 2026-09-18 a GO
            that fires the last cue leaves the pointer nowhere, so the list
            carries `finished` to say which nowhere this is. Past the end,
            EVERYTHING has happened - every stop in the list counts - and a bed
            somebody killed at cue twelve stays killed when the show ends,
            which is the whole reason the flag exists. */
        walk.visitList (list);

        int standbyRow = ranOut ? std::numeric_limits<int>::max() : -1;

        for (const auto& entry : walk.placed)
            if (entry.id == standbyCue)
                standbyRow = entry.row;

        std::vector<std::string> stopped;

        for (const auto& entry : walk.placed)
        {
            if (entry.row >= standbyRow)
                continue;

            /*  An enable or disable cue before the pointer has switched its
                target by now (PK), and a persistent cue switched off is not
                asserted again. */
            read.pass (entry.node);

            if (const auto ended = whatItStops (read, entry.node); ! ended.empty())
                stopped.push_back (ended);
        }

        for (const auto& cue : section)
        {
            const auto id = cue[idProperty].toString().toStdString();
            const auto element = cue.getType().toString();

            if (id.empty() || ! read.flag (cue, "cue", "enabled"))
                continue;

            if (std::find (stopped.begin(), stopped.end(), id) != stopped.end())
                continue;

            /*  A PROCESS CUE IS ASSERTED AS A SOUND IS (namespace draft §51,
                ACL; PRD §3.29): relaunched when it is not running, from its
                patch's beginning. */
            /*  A SOUND LOCKED TO A MOVIE IS ITS MOVIE'S (namespace draft §37.5,
                WJ): the movie fires it, so the section asserts the movie and
                leaves the sound to it (§151, BKK). */
            if (element == "Media")
                if (const auto movie = cue[juce::Identifier ("lockedTo")].toString();
                    movie.isNotEmpty() && document.findById (movie.toStdString()).hasType ("Video"))
                    continue;

            /*  AND A PICTURE (§151, BKK; namespace draft §35.3): put up at the
                first step and again when it is not up - a logo, a mask, a
                background, still or moving. */
            if (element == "Media" || element == "Midi" || element == "Mic" || element == "Process"
                  || element == "Script" || element == "Video" || element == "Radio")
            {
                PlannedRun run;
                run.cue = id;
                run.when = planned::sounding;

                if (element == "Media")
                    placeInRanges (read, cue, 0.0, run, plan.confused, durations);

                plan.runs.push_back (run);
            }
            /*  A TIME GROUP IS ASSERTED TOO (namespace draft §60, AIW): armed
                at the first step and armed again when it is not, so its members
                are ready all show whenever the code reaches them. `sounding`
                is the plan's word for "should be live"; a group has no offset
                into anything, and is armed from its top. The only group the
                section keeps: any other is a lifetime, not a state. */
            else if (element == "Group" && isTimeGroup (read.groupMode (cue)))
            {
                PlannedRun run;
                run.cue = id;
                run.when = planned::sounding;
                plan.runs.push_back (run);
            }
            else if (element == "Osc")
            {
                for (const auto& [address, text] : messagesOf (read, cue))
                {
                    if (address.empty())
                        continue;

                    if (mounts != nullptr)
                        if (const auto* node = mounts->nodeAt (address);
                            node != nullptr && node->kind == tree::Kind::event)
                            continue;

                    const auto value = osc::valuesFromAtoms (text);

                    if (! value.has_value())
                        continue;

                    plan.values.push_back ({ address, *value, id });
                }
            }
        }

        /*  A CART'S SAMPLER GROUPS ARE ARMED ALL SHOW (namespace draft §74,
            AQT): each one at the cart's top level, switched on, is asserted as
            a time group is - armed when it is not, left alone while it is - so
            its pads are there whenever a hand reaches for them. The cart's
            other cues are fired by their triggers and never by this pass. A
            cart has no standby, so nothing in it counts as stopped. */
        if (cart)
            for (const auto& cue : list)
            {
                if (cue.getType().toString() != "Group" || ! read.flag (cue, "cue", "enabled")
                      || ! isSampler (read.groupMode (cue)))
                    continue;

                const auto id = cue[idProperty].toString().toStdString();

                if (id.empty() || std::find (stopped.begin(), stopped.end(), id) != stopped.end())
                    continue;

                PlannedRun run;
                run.cue = id;
                run.when = planned::sounding;
                plan.runs.push_back (run);
            }

        return plan;
    }

    //==============================================================================
    namespace
    {
        std::string quoted (const std::string& text)
        {
            std::string out = "\"";

            for (const auto c : text)
            {
                switch (c)
                {
                    case '"':  out += "\\\""; break;
                    case '\\': out += "\\\\"; break;
                    case '\n': out += "\\n";  break;
                    default:   out += c;      break;
                }
            }

            return out + "\"";
        }
    }

    std::string Plan::toJson() const
    {
        /*  ONE NODE HOLDING A DOCUMENT, rather than a subtree of nodes
            appearing and vanishing under a dragged finger. A solve changes
            shape as the aim moves - three runs, then one - and a namespace that
            grew and shrank at fifty hertz would be a namespace no client could
            subscribe to. */
        std::string out = "{\"ok\": ";
        out += ok ? "true" : "false";
        out += ", \"how\": " + quoted (how) + ", \"instant\": " + std::to_string (instant);
        out += ", \"aim\": {\"cue\": " + quoted (aim.cue)
                 + ", \"offset\": " + osc::formatDouble (aim.offset) + "}";
        out += ", \"standby\": " + quoted (standby);

        out += ", \"runs\": [";

        for (std::size_t n = 0; n < runs.size(); ++n)
        {
            const auto& run = runs[n];

            out += n == 0 ? "" : ", ";
            out += "{\"cue\": " + quoted (run.cue)
                     + ", \"when\": " + quoted (run.when)
                     + ", \"offset\": " + osc::formatDouble (run.offset)
                     + ", \"startsIn\": " + osc::formatDouble (run.startsIn)
                     + ", \"range\": " + std::to_string (run.range)
                     + ", \"pass\": " + std::to_string (run.pass)
                     + ", \"in\": [";

            for (std::size_t a = 0; a < run.ancestors.size(); ++a)
                out += (a == 0 ? "" : ", ") + quoted (run.ancestors[a]);

            out += "]}";
        }

        out += "], \"values\": [";

        for (std::size_t n = 0; n < values.size(); ++n)
        {
            out += n == 0 ? "" : ", ";
            out += "{\"address\": " + quoted (values[n].address)
                     + ", \"value\": " + quoted (osc::atomsOf (values[n].value))
                     + ", \"from\": " + quoted (values[n].writer) + "}";
        }

        out += "], \"midi\": [";

        for (std::size_t n = 0; n < midi.size(); ++n)
        {
            const auto& spec = midi[n].spec;

            out += n == 0 ? "" : ", ";
            out += "{\"port\": " + quoted (midi[n].port)
                     + ", \"type\": " + quoted (spec.type)
                     + ", \"channel\": " + std::to_string (spec.channel)
                     + ", \"data1\": " + std::to_string (spec.data1)
                     + ", \"data2\": " + std::to_string (spec.data2)
                     + ", \"from\": " + quoted (midi[n].writer) + "}";
        }

        out += "], \"trims\": [";

        for (std::size_t n = 0; n < trims.size(); ++n)
        {
            out += n == 0 ? "" : ", ";
            out += "{\"cue\": " + quoted (trims[n].cue)
                     + ", \"dB\": " + osc::formatDouble (trims[n].decibels) + "}";
        }

        out += "], \"confused\": [";

        for (std::size_t n = 0; n < confused.size(); ++n)
        {
            out += n == 0 ? "" : ", ";
            out += "{\"cue\": " + quoted (confused[n].cue)
                     + ", \"why\": " + quoted (confused[n].reason)
                     + ", \"took\": " + quoted (confused[n].took) + "}";
        }

        return out + "]}";
    }
}

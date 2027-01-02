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
#include <functional>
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

            /*  What the fades have moved of the pictures, in the order they began, and
                how long before the instant each did (`giveMoves`). */
            struct Moved
            {
                std::string cue;
                PlannedPictureMove move;
                double since = 0.0;
            };

            std::vector<Moved> moved;

            /*  WHAT ANOTHER READING HAD FOUND, the writers from here on after it. */
            void takeUp (const Plan& before, double since);
        };

        /*  A MOMENT BEFORE THE SCENE THE INSTANT IS IN, where all that is known is
            the row: earlier than anything in the scene, and in the order of the
            rows. */
        double beforeItAll (int row)
        {
            return 1.0e9 - static_cast<double> (row);
        }

        std::string midiKeyOf (const PlannedMidi& message)
        {
            const auto& spec = message.spec;
            return message.port + "|" + std::to_string (spec.channel) + "|" + spec.type + "|"
                     + (spec.type == "sysex" ? spec.sysex : std::to_string (spec.data1));
        }

        void Placing::takeUp (const Plan& before, double since)
        {
            for (const auto& value : before.values)
            {
                writtenAt[value.address] = values.size();
                values.push_back (value);
            }

            for (const auto& message : before.midi)
            {
                midiAt[midiKeyOf (message)] = midi.size();
                midi.push_back (message);
            }

            if (trims != nullptr)
                for (const auto& trim : before.trims)
                {
                    trimmedAt[trim.cue] = trims->size();
                    trims->push_back (trim);
                }

            for (const auto& run : before.runs)
                for (const auto& move : run.moves)
                    moved.push_back ({ run.cue, move, since });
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
            silence. Its speed is not solved (EE).

            ON A PICTURE IT IS WHAT IT MOVES OF IT (second reading 2026-12-28), by
            the same part; `since` is how long before the instant it began, for one
            whose time has passed. AND A STOP CUE THAT FADES IS ONE, to silence or to
            black, while it is on its way (proofread 2026-12-28, 01-cues 11): landed,
            what it was fading is over. */
        void placeTrim (const Reader& read, const doc::ShowDocument& document, const juce::ValueTree& fade,
                        std::optional<double> seconds, Placing& into, double since)
        {
            const auto stops = fade.hasType ("Transport");

            if (stops && (! seconds.has_value() || *seconds >= stopTakes (read, fade)))
                return;

            const auto owner = stops ? "transport" : "fade";

            if (const auto picture = document.findById (read.text (fade, owner, "target")); picture.hasType ("Video"))
            {
                const auto takes = stopTakes (read, fade);
                const auto gone = seconds.has_value() && takes > 0.0 && *seconds < takes ? std::max (*seconds, 0.0) / takes : 1.0;
                const auto moves = stops ? juce::String {} : juce::String (read.text (fade, "fade", "video"));
                const auto pictureId = picture[idProperty].toString().toStdString();

                for (const auto& word : juce::StringArray::fromTokens (moves, " ", ""))
                {
                    const auto name = word.upToFirstOccurrenceOf (":", false, false).toStdString();
                    const auto to = osc::parseDouble (word.fromFirstOccurrenceOf (":", false, false).toStdString());

                    if (to.has_value() && name != "rate")
                        into.moved.push_back ({ pictureId, { name, *to, gone }, seconds.value_or (since) });
                }

                //  One that names nothing and stops is a fade to black (BXS).
                if (moves.trim().isEmpty() && (stops || read.flag (fade, "fade", "stopWhenDone")))
                    into.moved.push_back ({ pictureId, { "opacity", 0.0, gone }, seconds.value_or (since) });

                return;
            }

            if (into.trims == nullptr || (! stops && ! read.flag (fade, "fade", "levelOn")))
                return;

            const auto targetCue = read.text (fade, owner, "target");
            const auto cue = document.findById (targetCue);

            if (targetCue.empty() || ! cue.isValid())
                return;

            constexpr auto silence = -120.0;
            const auto whole = (stops ? silence : read.number (fade, "fade", "level")) - read.number (cue, "sound", "level");
            const auto duration = read.number (fade, owner, "duration");
            const auto part = seconds.has_value() && duration > 0.0 && *seconds < duration
                                ? std::max (*seconds, 0.0) / duration
                                : 1.0;
            PlannedTrim trim { targetCue, whole * part, fade[idProperty].toString().toStdString(), {} };

            if (const auto seen = into.trimmedAt.find (targetCue); seen != into.trimmedAt.end())
            {
                auto& there = (*into.trims)[seen->second];
                trim.before = std::move (there.before);
                trim.before.emplace_back (there.by, there.decibels);
                there = std::move (trim);
                return;
            }

            into.trimmedAt[targetCue] = into.trims->size();
            into.trims->push_back (trim);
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

                //  Over with its scene before it had begun.
                if (run.offset < 0.0)
                    continue;

                const auto node = document.findById (run.cue);

                if (! node.isValid())
                    continue;

                if (! node.hasType ("Osc") && ! node.hasType ("Midi") && ! node.hasType ("Fade") && ! node.hasType ("Transport"))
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

                if (node.hasType ("Fade") || node.hasType ("Transport"))
                    placeTrim (read, document, node, run->offset, into, run->offset);
                else
                    placeMessages (read, node, run->offset, run->when == planned::sounding, mounts, into);
            }
        }

        /*  How long a sound cue holds its sound back, in seconds on the clock
            (namespace draft §70): its delay, when it says sound. A locked
            sound's is its movie's, and no plan seats one on its own. */
        double heldBackOf (const Reader& read, const juce::ValueTree& cue)
        {
            //  A movie's delay is its seat's to keep, for the stream that has it (§70): its second is the show's.
            if (! cue.hasType ("Media") || read.text (cue, "media", "delay") != "sound")
                return 0.0;

            return std::max (read.number (cue, "media", "delayBy"), 0.0) / 1000.0;
        }

        /** Whose rows say where a cue plays in its file: a sound's, or a movie's. */
        const char* playsBy (const juce::ValueTree& cue)
        {
            return cue.hasType ("Video") ? "video" : "media";
        }

        double speedOf (const Reader& read, const juce::ValueTree& cue)
        {
            //  Its size (namespace draft §41): backwards takes as long as forwards.
            const auto speed = read.number (cue, playsBy (cue), "rate");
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

            const auto span = *length - read.number (cue, playsBy (cue), "startOffset");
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

            /*  A MOVIE'S SECOND IS WHERE ITS PICTURE IS (second reading 2026-12-28):
                played backwards it goes from an out-point to an in-point, and on
                the even passes of a range that bounces the other way again. A
                sound's is counted along its passes, whichever way they go. */
            const auto movie = cue.hasType ("Video");
            const auto backwards = movie && read.number (cue, "video", "rate") < 0.0;
            auto lastPoint = 0.0;
            auto lastPass = 1;

            const auto pointIn = [backwards] (double in, double span, double into, bool turned)
            {
                return backwards != turned ? in + span - std::max (into, 0.001) : in + into;
            };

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

                const auto bounces = movie && read.flag (child, "range", "pingPong");
                lastPoint = pointIn (in, span, span - 0.001, bounces && passes % 2 == 0);
                lastPass = std::max (passes, 1);

                if (passes <= 0)
                {
                    /*  FOR EVER, AND THE POSITION IS OPERATOR-TIMED. Which pass
                        a bed is on, and how far into it, is a fact about how
                        long somebody held the scene - not about the show. §3.24
                        settles this as solve-in-practice: land at the start of
                        the range, pass one, and SAY SO. */
                    out.range = index;
                    out.pass = 1;
                    out.offset = pointIn (in, span, 0.0, false);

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
                    out.offset = pointIn (in, span, remaining - static_cast<double> (pass) * span,
                                          bounces && pass % 2 == 1);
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
            out.offset = index > 0 ? progress : read.number (cue, playsBy (cue), "startOffset") + progress;

            //  A movie that keeps its last frame up is at the end of its last range, or of its file the way it is played.
            if (movie && index > 0)
            {
                out.offset = lastPoint;
                out.pass = lastPass;
            }
            else if (const auto length = backwards ? playedLengthOf (cue, durations) : std::nullopt; length.has_value())
            {
                out.offset = std::max (*length - progress, read.number (cue, "video", "startOffset"));
            }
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
            `Runner::membersOf` gives the seat (J1, HU), which leaves a movie's own
            sounds to the movie. */
        std::vector<std::string> enabledMembers (const Reader& read, const juce::ValueTree& group)
        {
            std::vector<std::string> out;

            for (const auto& child : group)
                if (isCueElement (child.getType().toString()) && child.hasProperty (idProperty)
                     && read.flag (child, "cue", "enabled") && ! followsItsMovie (child))
                    out.push_back (child[idProperty].toString().toStdString());

            return out;
        }
    }

    bool hadBegun (const PlannedRun& run) noexcept
    {
        return run.since * static_cast<double> (TickClock::rateHz) > 0.5;
    }

    bool layRound (const Reader& read,
                   const juce::ValueTree& group, const std::vector<std::string>& round,
                   double seconds, bool wrap, Walk& walk, RoundPlan& out);

    RoundPlan planRound (const Reader& read, const doc::ShowDocument& document,
                         const std::map<std::string, double>* durations,
                         const juce::ValueTree& group, const std::vector<std::string>& round,
                         double seconds, const std::map<std::string, double>& ended, bool wrap);

    void expandInnerRounds (const Reader& read, const doc::ShowDocument& document,
                            const std::map<std::string, double>* durations,
                            std::vector<PlannedRun>& runs, std::size_t from,
                            const std::map<std::string, double>& ended,
                            std::vector<Confusion>& confused);

    std::optional<double> secondInScene (const Reader& read, const doc::ShowDocument& document,
                                         const std::map<std::string, double>* durations,
                                         const std::vector<std::string>& path, std::size_t at,
                                         double offset);

    void planTarget (const Reader& read, const doc::ShowDocument& document,
                     const std::map<std::string, double>* durations,
                     const Walk& walk, const Placed& target, double offset,
                     const std::map<std::string, double>& ended, Plan& plan);

    namespace
    {
        //======================================================================
        /*  WHEN A CUE OF A SCENE BEGAN, READ AGAINST THE INSTANT (proofread
            2026-12-28, 01-cues 5 and 6). The rows of a scene the machine paces
            are not the order things happen in, and the walk gives seconds only
            to a scene that plays once, as written, with no header. So the
            scene an instant lands in is laid out round by round, whatever its
            shape, and each cue in it says how long before the instant it began -
            which is what tells a stop that has landed from one still to come,
            and a message said from one that is not. */
        struct Began
        {
            juce::ValueTree node;

            /** Seconds before the instant it last began; below nought, it is still to come. */
            double since = 0.0;

            /** The same of the round before this one, which it had whole; below nought with none. */
            double earlier = -1.0;

            /** In a header, or in a scene that is over: behind, however long it takes. */
            bool behind = false;

            /** How long it ran, in a scene stopped with it on its way; below nought, all it takes. */
            double ran = -1.0;

            /** Its place in the show, for two that begin together. */
            int order = 0;
        };

        using SceneClock = std::map<std::string, Began>;

        /*  A GROUP THE SHOW DOES NOT GO INTO BY ITSELF (second reading 2026-12-28):
            switched off, or a bank or a time group, whose members a hand or a code
            starts. */
        bool shutOff (const Reader& read, const juce::ValueTree& node)
        {
            return node.hasType ("Group")
                     && (! read.flag (node, "cue", "enabled") || armedUntilStopped (read.groupMode (node)));
        }

        /*  WHETHER A CUE IS IN ONE, and so was fired by nobody on the way past: a
            bank's stills stood on the canvas after a load, and the scripts in an act
            somebody had switched off ran. A group switched off that is among
            `inside` is one somebody is in all the same. `scene` is where to stop
            looking up, for a cue read inside its scene; empty, the whole way. */
        bool neverReached (const Reader& read, const juce::ValueTree& cue, const std::vector<std::string>& inside,
                           const std::string& scene = {})
        {
            for (auto up = cue.getParent(); up.isValid(); up = up.getParent())
            {
                const auto id = up[idProperty].toString().toStdString();

                if (! scene.empty() && id == scene)
                    return false;

                if (shutOff (read, up) && (armedUntilStopped (read.groupMode (up))
                                             || std::find (inside.begin(), inside.end(), id) == inside.end()))
                    return true;
            }

            return false;
        }

        /** Whether a cue is in a group's footer, which the group runs when it is stopped too. */
        bool inFooterOf (const juce::ValueTree& cue, const std::string& groupId)
        {
            const auto role = cue.getParent();
            return role.hasType ("Footer") && role.getParent()[idProperty].toString().toStdString() == groupId;
        }

        /** Every cue under a node, at any depth, that the show goes past by itself, in its order. */
        std::vector<juce::ValueTree> cuesUnder (const Reader& read, const juce::ValueTree& node)
        {
            std::vector<juce::ValueTree> out;

            if (shutOff (read, node))
                return out;

            for (const auto& child : node)
            {
                if (isCueElement (child.getType().toString()) && child.hasProperty (idProperty))
                    out.push_back (child);

                const auto below = cuesUnder (read, child);
                out.insert (out.end(), below.begin(), below.end());
            }

            return out;
        }

        /*  A SCENE `seconds` INTO ITS FIRST ROUND, cue by cue, and every scene
            inside it that has a clock of its own. `lapse` is how long before
            this round the one before it was, for a scene inside one that goes
            round; below nought for none. What the document gives no second - a
            member after one of unknown length, a member of an act a person
            steps through - is not here, and is read by its row. True when every
            round it has is over.

            `walked` is the show's own walk, when the caller has it: a scene that
            plays once as written has its seconds there already, and laying it out
            again for each step of a night, on the tick thread, copied every cue in
            it (second reading 2026-12-28). */
        bool reckonScene (const Reader& read, const std::map<std::string, double>* durations,
                          const juce::ValueTree& scene, const std::vector<std::string>& round,
                          double seconds, bool wrap, double lapse, SceneClock& clock, const Walk* walked = nullptr)
        {
            const auto note = [&clock] (const juce::ValueTree& node, double since, double before, bool behind)
            {
                const auto id = node[idProperty].toString().toStdString();

                if (id.empty() || clock.count (id) > 0)
                    return;

                Began began;
                began.node = node;
                began.since = since;
                began.earlier = before > 0.0 ? since + before : -1.0;
                began.behind = behind;
                began.order = static_cast<int> (clock.size());
                clock.emplace (id, began);
            };

            const auto noteUnder = [&note, &read] (const juce::ValueTree& node, double since, double before, bool behind)
            {
                for (const auto& below : cuesUnder (read, node))
                    note (below, since, before, behind);
            };

            note (scene, seconds, lapse, false);

            const auto sceneId = scene[idProperty].toString().toStdString();
            const auto asWalked = walked != nullptr && walkTimes (scene);
            Walk own { read, durations };
            const auto& walk = asWalked ? *walked : own;
            RoundPlan laid;

            //  The show's walk counts the scene from its entry, its pre-wait among it.
            const auto lead = asWalked ? read.number (scene, "cue", "preWait") : 0.0;

            if (asWalked)
            {
                auto length = std::optional<double> { 0.0 };

                for (const auto& entry : walk.placed)
                {
                    if (entry.startChain != sceneId || entry.ancestors.back() != sceneId
                          || ! read.flag (entry.node, "cue", "enabled") || followsItsMovie (entry.node))
                        continue;

                    const auto goesOn = walk.unbounded.find (entry.id);

                    if (! entry.timed || entry.goesRound || (goesOn != walk.unbounded.end() && goesOn->second))
                        length.reset();
                    else if (length.has_value())
                        length = std::max (*length, entry.to - lead + read.number (entry.node, "cue", "postWait"));
                }

                laid.length = length;
                laid.over = length.has_value() && *length > 0.0 && seconds >= *length;
                laid.at = seconds;
            }
            else if (! layRound (read, scene, round, seconds, wrap, own, laid))
            {
                return false;
            }

            //  Its header is over once its first round has begun.
            noteUnder (scene.getChildWithName (juce::Identifier ("Header")), seconds, lapse, seconds >= 0.0);

            const auto length = laid.length.value_or (0.0);
            const auto into = laid.over ? seconds - length * static_cast<double> (laid.round - 1) : laid.at;
            const auto before = laid.round > 1 ? length : lapse;

            for (const auto& entry : walk.placed)
            {
                if (entry.id == sceneId || (entry.timed ? entry.chain : entry.startChain) != sceneId
                      || neverReached (read, entry.node, {}, sceneId))
                    continue;

                const auto since = into + lead - entry.from;
                note (entry.node, since, before, laid.over);

                //  A scene whose members the walk timed with it is in this loop already.
                if (entry.element != "Group" || (entry.timed && walkTimes (entry.node)) || shutOff (read, entry.node))
                    continue;

                if (since >= 0.0 && roundSolvable (entry.node))
                    reckonScene (read, durations, entry.node, enabledMembers (read, entry.node), since, true, before, clock);
                else if (since < 0.0 || laid.over)
                    noteUnder (entry.node, since, before, laid.over);
            }

            //  And its footer runs once its last round is.
            noteUnder (scene.getChildWithName (juce::Identifier ("Footer")), laid.over ? into - length : -1.0,
                       lapse, laid.over);

            return laid.over;
        }

        //======================================================================
        /** A stop that has landed by the instant, inside a scene. */
        struct Stop
        {
            std::string what;           // the cue it stops
            std::string by;             // and the cue that does

            /** Seconds before the instant it was fired, and that it landed. */
            double asked = 0.0;
            double landed = 0.0;

            int order = 0;

            /** One that lets a scene, or a range, reach its next boundary: ended by then, and not there and then. */
            bool atABoundary = false;
        };

        std::vector<Stop> stopsIn (const Reader& read, const doc::ShowDocument& document, const SceneClock& clock)
        {
            std::vector<Stop> out;

            for (const auto& placed : clock)
            {
                const auto& began = placed.second;

                Stop stop;
                stop.what = whatItStops (read, began.node);

                if (stop.what.empty())
                    continue;

                stop.by = placed.first;

                const auto target = document.findById (stop.what);
                const auto verb = began.node.hasType ("Transport") ? read.text (began.node, "transport", "verb")
                                                                   : std::string {};

                stop.order = began.order;
                stop.atABoundary = ((verb == "afterMember" || verb == "afterIteration") && target.hasType ("Group"))
                                     || (verb == "advance" && target.getChildWithName (juce::Identifier ("Range")).isValid());

                const auto takes = stopTakes (read, began.node);

                if (began.behind || began.since >= takes)
                {
                    stop.asked = began.since;
                    stop.landed = std::max (began.since - takes, 0.0);
                    out.push_back (stop);
                }

                if (began.earlier >= 0.0)
                {
                    stop.asked = began.earlier;
                    stop.landed = std::max (began.earlier - takes, 0.0);
                    out.push_back (stop);
                }
            }

            return out;
        }

        constexpr auto sameTick = 0.5 / static_cast<double> (TickClock::rateHz);

        /** Whether one a stop has ended, so long ago, had still been in its wait then, and never began. */
        bool neverBegan (double since, double stoppedAgo) { return since < stoppedAgo - sameTick; }

        /*  WHICH OF ITS OWN CUES A SCENE HAS STOPPED BY THE INSTANT, and how
            long before it: those that were going when the stop was fired. One
            that begins after it - later in the scene, or again in this round -
            is not. Two on one tick are in the order they are written, which is
            the order the scheduler fires them in. */
        std::map<std::string, double> endedIn (const Reader& read, const SceneClock& clock, const std::vector<Stop>& stops)
        {
            std::map<std::string, double> out;

            for (const auto& stop : stops)
            {
                const auto found = clock.find (stop.what);

                if (found == clock.end() || stop.atABoundary)
                    continue;

                /*  OR WAITING, its pre-wait begun and not over when the stop was fired: it
                    never begins, and is there for its scene to count (audit 2027-01-02, C50).
                    A bed a stop had called off was back after a load. */
                const auto& began = found->second;
                const auto waited = read.number (began.node, "cue", "preWait");
                const auto fired = began.since + waited - stop.asked;

                if (waited > 0.0 && began.since < stop.asked - sameTick
                      && (fired > sameTick || (fired >= -sameTick && stop.order > began.order)))
                {
                    out[stop.what] = std::max (out[stop.what], stop.asked);
                    continue;
                }

                if (began.since < 0.0)
                    continue;

                const auto played = found->second.since - stop.asked;

                if (played > sameTick || (played >= -sameTick && stop.order > found->second.order))
                {
                    auto& ago = out[stop.what];
                    ago = std::max (ago, stop.landed);
                }
            }

            return out;
        }

        //======================================================================
        /*  THE SECOND OF EACH TIMED CHAIN A CUE IS IN, with that cue `offset`
            seconds in. A cue the walk timed is in one, counted from its origin;
            and where that origin is itself a scene with no known end - a sound
            goes round for ever in it - it began at a known second of the scene
            round it, whose members are read by that one's clock (proofread
            2026-12-28, 01-cues 4). A group counts its offset from its entry, its
            pre-wait among it, wherever it is. Empty where nothing times the
            cue. */
        std::map<std::string, double> chainsAt (const Reader& read, const Walk& walk, const Placed& target, double offset)
        {
            std::map<std::string, double> out;

            auto chain = target.timed ? target.chain
                       : target.element == "Group" ? target.id
                                                   : target.startChain;
            auto at = target.element != "Group" ? target.from + offset
                    : target.timed ? target.from - read.number (target.node, "cue", "preWait") + offset
                                   : offset;

            while (! chain.empty() && out.count (chain) == 0)
            {
                out[chain] = at;

                const auto scene = std::find_if (walk.placed.begin(), walk.placed.end(),
                                                 [&chain] (const Placed& entry) { return entry.id == chain; });

                if (scene == walk.placed.end())
                    break;

                at += scene->from - read.number (scene->node, "cue", "preWait");
                chain = scene->startChain;
            }

            return out;
        }

        /*  THE OUTERMOST SCENE THE MACHINE PACES ROUND A CUE - the cue itself,
            when it is one - with nobody between them, and where in it the
            instant is. */
        struct SceneRound
        {
            /** The cue's groups, outermost first, and the cue; the scene is `path[outer]`. */
            std::vector<std::string> path;
            std::size_t outer = 0;
            juce::ValueTree node;

            /** Whether the walk times it, and every scene from it down to the cue. */
            bool walked = true;

            /** Seconds into its first round, its own pre-wait behind it. */
            double second = 0.0;
        };

        /** Nothing when no such scene is round the cue, or its second there is not known. */
        std::optional<SceneRound> sceneRound (const Reader& read, const doc::ShowDocument& document,
                                              const std::map<std::string, double>* durations,
                                              const Walk& walk, const Placed& target, double offset)
        {
            SceneRound out;
            out.path = target.ancestors;
            out.path.push_back (target.id);

            const auto nodeAt = [&document, &target, &out] (std::size_t index)
            {
                return index + 1 == out.path.size() ? target.node : document.findById (out.path[index]);
            };

            out.outer = out.path.size() - 1;

            while (out.outer > 0 && roundSolvable (nodeAt (out.outer - 1)))
                --out.outer;

            out.node = nodeAt (out.outer);

            if (! roundSolvable (out.node))
                return std::nullopt;

            for (auto index = out.outer; index < out.path.size(); ++index)
                if (const auto node = nodeAt (index); roundSolvable (node) && ! walkTimes (node))
                    out.walked = false;

            const auto lead = read.number (out.node, "cue", "preWait");

            if (out.walked)
            {
                const auto chains = chainsAt (read, walk, target, offset);
                const auto found = chains.find (out.path[out.outer]);

                if (found == chains.end())
                    return std::nullopt;

                out.second = found->second - lead;
                return out;
            }

            if (out.outer + 1 == out.path.size())
            {
                out.second = offset - lead;
                return out;
            }

            /*  A group aimed at counts its offset from its entry, its pre-wait
                among it; inside a round its start is where its pre-wait ended. */
            const auto second = secondInScene (read, document, durations, out.path, out.outer,
                                               target.element == "Group"
                                                 ? offset - read.number (target.node, "cue", "preWait")
                                                 : offset);

            if (! second.has_value())
                return std::nullopt;

            out.second = *second;
            return out;
        }

        //======================================================================
        /** What the scene the instant lands in had done by then. */
        struct Happened
        {
            SceneClock clock;
            std::vector<Stop> stops;

            /** Its own cues that a stop of its own has ended, and how long before the instant. */
            std::map<std::string, double> ended;

            /** Every round it has is over. */
            bool over = false;
        };

        Happened happenedIn (const Reader& read, const doc::ShowDocument& document,
                             const std::map<std::string, double>* durations,
                             const Walk& walk, const Placed& target, double offset)
        {
            Happened out;

            const auto place = sceneRound (read, document, durations, walk, target, offset);

            if (! place.has_value())
                return out;

            out.over = reckonScene (read, durations, place->node, enabledMembers (read, place->node), place->second, true, -1.0,
                                    out.clock, &walk);

            out.stops = stopsIn (read, document, out.clock);

            const auto findEnded = [&]
            {
                out.ended = endedIn (read, out.clock, out.stops);

                //  A sound aimed at is where the operator says it is, and so are the scenes round it.
                for (const auto& groupId : target.ancestors)
                    out.ended.erase (groupId);

                if (target.element != "Group")
                    out.ended.erase (target.id);
            };

            findEnded();

            //  A stop its own scene was stopped before was never fired (second reading 2026-12-28).
            const auto neverFired = std::erase_if (out.stops, [&] (const Stop& stop)
            {
                return std::any_of (out.ended.begin(), out.ended.end(), [&] (const auto& stopped)
                {
                    return stop.asked < stopped.second
                             && document.findById (stop.by).isAChildOf (document.findById (stopped.first));
                });
            });

            if (neverFired > 0)
                findEnded();

            //  What a scene had said before it was stopped is said, though nothing of it is placed, and its footer - and nothing after.
            for (const auto& stopped : out.ended)
                for (const auto& below : cuesUnder (read, out.clock[stopped.first].node))
                    if (const auto member = out.clock.find (below[idProperty].toString().toStdString()); member != out.clock.end())
                    {
                        //  Nor the footer of one that never began.
                        if (inFooterOf (below, stopped.first) && ! neverBegan (out.clock[stopped.first].since, stopped.second))
                            member->second.since = stopped.second;

                        member->second.behind = member->second.since >= stopped.second;
                    }

            return out;
        }

        /*  WHAT IT HAD SAID THAT NO RUN OF THIS ROUND SAYS (proofread 2026-12-28,
            01-cues 5): its header's messages and fades, the round before this one's,
            all of one that is over - each at its end state, the last writer
            winning. Not a fade on a cue of the scene's own that began after it: it
            moved the run of the round before, or none. */
        void placeSaidBefore (const Reader& read, const doc::ShowDocument& document, const tree::MountTable* mounts,
                              const SceneClock& clock, Placing& into)
        {
            std::vector<std::pair<double, const Began*>> spoken;

            for (const auto& placed : clock)
            {
                const auto& began = placed.second;

                if (! began.node.hasType ("Osc") && ! began.node.hasType ("Midi") && ! began.node.hasType ("Fade"))
                    continue;

                if (! read.flag (began.node, "cue", "enabled") || (! began.behind && began.earlier < 0.0))
                    continue;

                const auto at = began.behind ? began.since : began.earlier;

                if (began.node.hasType ("Fade"))
                    if (const auto moved = clock.find (read.text (began.node, "fade", "target"));
                        moved != clock.end() && at > moved->second.since)
                        continue;

                spoken.push_back ({ at, &began });
            }

            std::sort (spoken.begin(), spoken.end(), [] (const auto& a, const auto& b)
            {
                return a.first > b.first || (! (b.first > a.first) && a.second->order < b.second->order);
            });

            for (const auto& said : spoken)
            {
                const auto ran = said.second->ran >= 0.0 ? std::optional<double> { said.second->ran } : std::nullopt;

                if (said.second->node.hasType ("Fade"))
                    placeTrim (read, document, said.second->node, ran, into, said.first);
                else
                    placeMessages (read, said.second->node, ran, false, mounts, into);
            }
        }

        /*  A CUE FIRED AGAIN STARTS AT ITS OWN LEVEL, and so does what is under it
            (second reading 2026-12-28): what a fade had made of it was that run's.
            A scene gone through twice came up with its song where the fade at the
            end of the first time had left it, silent. `alone` for a group whose
            members are not begun with it, an act a person steps through. */
        void startAfresh (const doc::ShowDocument& document, const juce::ValueTree& cue, bool alone,
                          std::vector<PlannedTrim>& trims)
        {
            for (auto& trim : trims)
                if (const auto moved = document.findById (trim.cue); moved == cue || (! alone && moved.isAChildOf (cue)))
                    trim = { trim.cue, 0.0, {}, {} };
        }

        /*  AND WHAT THE FADES HAD MOVED OF EACH PICTURE THE PLAN HAS UP, those that
            began after it did. */
        void giveMoves (const Placing& from, std::vector<PlannedRun>& runs)
        {
            for (auto& run : runs)
            {
                run.moves.clear();

                if (run.when != planned::sounding || run.since < 0.0)
                    continue;

                for (const auto& moved : from.moved)
                    if (moved.cue == run.cue && moved.since <= run.since)
                        run.moves.push_back (moved.move);
            }
        }

        //======================================================================
        /*  A CUE THAT HAS BEGUN, where it has got to `since` seconds after: over,
            or sounding there. A sound, a movie and a code have a second. What
            has none - a still, a title, a live input, a patch, a script, a bank,
            an act a person steps through - is simply up (second reading
            2026-12-28), and `offset` is its age; a scene's counts from its entry,
            its pre-wait among it, as one aimed at does. A curve or a fade the
            instant lands inside goes on from there, its value the run's to write
            (§115). */
        void placeBegun (const Reader& read, const Walk& walk, const Placed& entry, double since, PlannedRun& run,
                         std::vector<Confusion>& confused, const std::map<std::string, double>* durations)
        {
            run.offset = std::max (since, 0.0);

            if (entry.element == "Group")
            {
                run.offset += read.number (entry.node, "cue", "preWait");
                return;
            }

            if (entry.element == "Media")
            {
                placeInRanges (read, entry.node, since, run, confused, durations);

                if (! entry.timed && ! stillGoing (walk, entry))
                    confused.push_back ({ entry.id, confusion::unknownLength, "placed by its start" });

                return;
            }

            if (entry.element == "Video")
            {
                run.since = since;

                if (read.text (entry.node, "video", "source") != "movie")
                    return;

                //  Its last frame kept up (§151.7), it is over when something stops it.
                const auto lasts = materialOf (read, entry.node, durations);

                if (lasts.has_value() && since >= *lasts && ! read.flag (entry.node, "video", "holdLast"))
                {
                    run.when = planned::finished;
                    return;
                }

                const auto said = confused.size();
                placeInRanges (read, entry.node, since, run, confused, durations);

                if (! lasts.has_value() && confused.size() == said)
                    confused.push_back ({ entry.id, confusion::unknownLength, "placed by its start" });

                return;
            }

            if (entry.element == "Osc" || entry.element == "Midi")
            {
                if (! messageStillGoing (read, entry, since))
                    run.when = planned::finished;

                return;
            }

            //  Begun before the instant, it is only gone on with, never begun again (`sayWhatIsNotBegun`).
            if (entry.element == "Process" || entry.element == "Script")
            {
                run.since = since;
                return;
            }

            //  A code that has a length has stopped by itself there (§59, AHB).
            if (entry.element == "Timecode")
            {
                if (const auto length = read.number (entry.node, "timecode", "length"); length > 0.0 && since >= length)
                    run.when = planned::finished;

                return;
            }

            /*  What did its work as it was fired is in the values, the trims and what is
                stopped. A FADE, OR A STOP THAT FADES, STILL ON ITS WAY goes on for the
                rest of its time (second reading 2026-12-28): left there, what it was
                stopping never stopped, and its scene never ended. */
            if (entry.element == "Cue" || entry.element == "Start"
                  || ((entry.element == "Transport" || entry.element == "Fade") && since >= stopTakes (read, entry.node)))
                run.when = planned::finished;
        }

        /*  WHETHER A CUE GOES ON UNTIL SOMETHING STOPS IT: what the walk says of
            a sound, a live input and a code, and - which the walk does not say,
            the slot analysis having no use for it - a picture that has no end,
            a patch, a script and a mic watched (second reading 2026-12-28). */
        bool staysUntilStopped (const Reader& read, const Walk& walk, const Placed& entry)
        {
            if (entry.element == "Process" || entry.element == "Script" || entry.element == "Radio")
                return true;

            if (entry.element == "Media")
                return stillGoing (walk, entry) && ! followsItsMovie (entry.node);

            if (entry.element == "Mic" || entry.element == "Timecode")
                return stillGoing (walk, entry);

            if (entry.element != "Video")
                return false;

            if (read.text (entry.node, "video", "source") != "movie" || read.flag (entry.node, "video", "holdLast")
                  || ! (speedOf (read, entry.node) > 0.0))
                return true;

            for (const auto& child : entry.node)
                if (child.hasType ("Range") && read.integer (child, "range", "loops") <= 0)
                    return true;

            return false;
        }

        /*  THE ACT WHOSE NEXT MEMBER TAKES THIS ONE'S PLACE (namespace draft
            §69, GJ.4): one a person steps through, joined Gapless or by a
            Crossfade, when this member sounds or shows something. Invalid for
            any other cue. */
        juce::ValueTree actJoining (const Reader& read, const Placed& entry)
        {
            const auto act = entry.node.getParent();

            if (! act.hasType ("Group") || ! isManual (read.groupMode (act))
                  || (entry.element != "Media" && entry.element != "Video" && entry.element != "Mic" && entry.element != "Group"))
                return {};

            const auto join = read.text (act, "group", "join");
            return join == "gapless" || join == "crossfade" ? act : juce::ValueTree {};
        }

        /*  A RUN ALREADY PLANNED IS NOT PLANNED TWICE: what stands for a cue in the
            plan before `from` is it, and one added after is taken out again. */
        void dropTwins (std::vector<PlannedRun>& runs, std::size_t from)
        {
            for (auto index = runs.size(); index > from; --index)
            {
                const auto& twin = runs[index - 1];

                if (std::any_of (runs.begin(), runs.begin() + static_cast<std::ptrdiff_t> (from),
                                 [&twin] (const PlannedRun& run) { return run.cue == twin.cue; }))
                    runs.erase (runs.begin() + static_cast<std::ptrdiff_t> (index - 1));
            }
        }

        /*  THE SCENES AND ACTS ABOVE A CUE THAT GOES ON, when the instant is in none
            of them: each there, its other members over - a sequence's as far as the
            one that goes on, which the rest of it waits for. One that goes on too
            takes the place of its `finished` as its own turn comes. */
        void planAbove (const Reader& read, const doc::ShowDocument& document, const Walk& walk, const Placed& entry,
                        const std::function<bool (const std::string&)>& isTheTargets, std::vector<PlannedRun>& runs)
        {
            std::erase_if (runs, [&entry] (const PlannedRun& run) { return run.cue == entry.id; });

            std::vector<std::string> above;

            for (const auto& groupId : entry.ancestors)
            {
                const auto planned = std::any_of (runs.begin(), runs.end(), [&groupId] (const PlannedRun& run)
                                                  { return run.cue == groupId && run.when != planned::finished; });

                if (! planned && ! isTheTargets (groupId))
                {
                    std::erase_if (runs, [&groupId] (const PlannedRun& run) { return run.cue == groupId; });

                    const auto node = document.findById (groupId);
                    PlannedRun scene;
                    scene.cue = groupId;
                    scene.ancestors = above;

                    //  As old as its members that end took.
                    for (const auto& member : walk.placed)
                        if (member.timed && member.chain == groupId)
                            scene.offset = std::max (scene.offset, member.to);

                    runs.push_back (scene);

                    for (const auto& memberId : enabledMembers (read, node))
                    {
                        const auto goesOn = memberId == entry.id
                                              || std::find (entry.ancestors.begin(), entry.ancestors.end(), memberId) != entry.ancestors.end();

                        if (goesOn && ! isTimeline (read.groupMode (node)) && roundSolvable (node))
                            break;

                        if (goesOn)
                            continue;

                        PlannedRun over;
                        over.cue = memberId;
                        over.ancestors = above;
                        over.ancestors.push_back (groupId);
                        over.when = planned::finished;
                        over.offset = scene.offset;
                        runs.push_back (over);
                    }
                }

                above.push_back (groupId);
            }
        }

        /*  A RUN THE ORDER HAD GOING AT A LOAD, `since` seconds on (C9). */
        void goOnWith (const Reader& read, const Walk& walk, const doc::ShowDocument& document,
                       const std::map<std::string, double>* durations, const Placed& entry, PlannedRun run, double since, Plan& plan)
        {
            const auto inARound = std::any_of (run.ancestors.begin(), run.ancestors.end(), [&] (const std::string& groupId)
            {
                const auto group = document.findById (groupId);
                return roundSolvable (group) && read.integer (group, "group", "loops") <= 0;
            });

            if (inARound)
                return;

            if (entry.element == "Group" && run.when == planned::sounding && roundSolvable (entry.node)
                  && read.integer (entry.node, "group", "loops") <= 0)
            {
                const auto from = plan.runs.size();
                planTarget (read, document, durations, walk, entry, since, {}, plan);
                dropTwins (plan.runs, from);
                return;
            }

            if (run.since >= 0.0)
                run.since += since;

            if (run.when != planned::sounding)
                run.offset = run.offset < 0.0 ? run.offset : run.offset + since;
            else if (entry.element == "Media")
                placeInRanges (read, entry.node, since, run, plan.confused, durations);
            else if (entry.element == "Video" && read.text (entry.node, "video", "source") == "movie")
            {
                const auto lasts = materialOf (read, entry.node, durations).value_or (0.0);
                placeInRanges (read, entry.node, (std::isfinite (lasts) ? lasts : 0.0) + since, run, plan.confused, durations);
            }
            else if (entry.element == "Timecode" || entry.element == "Group")
                run.offset += since;

            plan.runs.push_back (run);
        }

        /*  THE CURVES AND FADES OF MESSAGES A LATER CUE HAS WRITTEN OVER, `by` it: every
            value each was moving has another writer now. */
        std::vector<std::string> overwritten (const doc::ShowDocument& document, const Plan& plan, const std::string& by)
        {
            std::vector<std::string> out;

            for (const auto& run : plan.runs)
            {
                const auto node = document.findById (run.cue);

                if (run.cue == by || run.when != planned::sounding || (! node.hasType ("Osc") && ! node.hasType ("Midi")))
                    continue;

                const auto stillIts = [&run] (const auto& value) { return value.writer == run.cue; };

                if (std::none_of (plan.values.begin(), plan.values.end(), stillIts)
                      && std::none_of (plan.midi.begin(), plan.midi.end(), stillIts))
                    out.push_back (run.cue);
            }

            return out;
        }

        /*  AN ACT WHOSE LAST CUE HAS BEEN FIRED AND IS OVER HAS ENDED, its footer run
            (audit 2027-01-02, C14): it stood in the plan with nothing in it, and the
            GO made a run of it that nothing could end but Esc, which ran the footer
            again. One still waiting for a cue is there for it. */
        void endActsThatAreOver (const Reader& read, const doc::ShowDocument& document, const std::map<std::string, double>& began,
                                 const std::map<std::string, double>& lastFired, Plan& plan)
        {
            //  The innermost first: an act inside one may have been its last.
            for (auto index = plan.runs.size(); index-- > 0;)
            {
                if (index >= plan.runs.size())
                    continue;

                const auto act = plan.runs[index];
                const auto node = document.findById (act.cue);

                if (act.when != planned::sounding || ! node.hasType ("Group") || ! isManual (read.groupMode (node))
                      || read.integer (node, "group", "loops") != 1)
                    continue;

                const auto inIt = [&act] (const PlannedRun& run)
                {
                    return std::find (run.ancestors.begin(), run.ancestors.end(), act.cue) != run.ancestors.end();
                };

                if (std::any_of (plan.runs.begin(), plan.runs.end(), [&] (const PlannedRun& run) { return inIt (run) && run.when != planned::finished; }))
                    continue;

                const auto members = enabledMembers (read, node);

                if (members.empty())
                    continue;

                //  Fired since somebody entered it, by itself or by a cue in it - or over already where a load found it.
                const auto entered = began.find (act.cue);
                const auto& lastOne = members.back();

                const auto hasFired = std::any_of (plan.runs.begin(), plan.runs.end(), [&] (const PlannedRun& run)
                                                   { return run.cue == lastOne && inIt (run); })
                                        || std::any_of (lastFired.begin(), lastFired.end(), [&] (const auto& fired)
                {
                    const auto cue = document.findById (fired.first);
                    const auto last = document.findById (lastOne);
                    return (cue == last || cue.isAChildOf (last)) && (entered == began.end() || fired.second <= entered->second);
                });

                if (! hasFired)
                    continue;

                std::erase_if (plan.runs, [&] (const PlannedRun& run) { return run.cue == act.cue || inIt (run); });
            }
        }

        juce::ValueTree listNamed (const doc::ShowDocument& document, const std::string& listId)
        {
            for (const auto& candidate : document.root().getChildWithName (juce::Identifier ("Lists")))
                if (candidate.hasType ("List") && candidate[idProperty].toString().toStdString() == listId)
                    return candidate;

            return {};
        }

        /*  A PATCH OR A SCRIPT BEGUN BEFORE THE INSTANT IS NOT BEGUN AGAIN BY A LOAD
            (second reading 2026-12-28), for what it sent as it began is an event, as
            a note is (§115): one that is running goes on, and one that is not is
            said here. The one aimed at is what the GO is for, and begins at its
            beginning, which is the only place it has. */
        void sayWhatIsNotBegun (const doc::ShowDocument& document, Plan& plan)
        {
            for (auto& run : plan.runs)
            {
                const auto node = document.findById (run.cue);

                if (run.when != planned::sounding || (! node.hasType ("Process") && ! node.hasType ("Script")))
                    continue;

                if (run.cue == positionOf (listNamed (document, plan.aim.list), plan.aim.cue))
                    run.offset = run.since = 0.0;
                else if (hadBegun (run))
                    plan.confused.push_back ({ run.cue, confusion::eventKind, "it goes on if it is running - not started again" });
            }
        }
    }

        /*  THE TARGET'S OWN PART OF A PLAN: its groups, outermost first, the
            members sounding beside it in its chain, and itself at the offset.
            One function for the two readings - the order's target and every
            step of the history's - so a scene is built the same way whichever
            clock placed it. `offset` is seconds into the target; the caller
            has decided it has fired. `ended` is what the scene has stopped of
            its own by then, and how long before (`Happened`). `planTarget`,
            below, is this and then every looping scene it placed with nothing
            under it given its round (K9's review). */
        static void planTargetOnce (const Reader& read, const doc::ShowDocument& document,
                             const std::map<std::string, double>* durations,
                             const Walk& walk, const Placed& target, double offset,
                             const std::map<std::string, double>& ended, Plan& plan)
        {
            /*  A GROUP ALREADY IN THE PLAN IS NOT PUSHED AGAIN: two members of
                one manual scene fired at two GOs share it, and the builder
                would otherwise make the scene twice. */
            const auto planned = [&plan] (const std::string& cueId)
            {
                return std::any_of (plan.runs.begin(), plan.runs.end(),
                                    [&cueId] (const PlannedRun& run) { return run.cue == cueId; });
            };

            /*  A SCENE THE WALK CANNOT TIME, on the target's path, is seated by
                its round, below; any other by the walk's own seconds, chain by
                chain. */
            const auto place = sceneRound (read, document, durations, walk, target, offset);
            const auto byRound = place.has_value() && ! place->walked;
            const auto chains = byRound ? std::map<std::string, double> {} : chainsAt (read, walk, target, offset);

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

                    /*  AND WHERE ITS OWN CLOCK IS, counted from its entry (proofread
                        2026-12-28, 01-cues 4): its run read nought with its members
                        a minute in. */
                    const auto placed = std::find_if (walk.placed.begin(), walk.placed.end(),
                                                      [&groupId] (const Placed& entry) { return entry.id == groupId; });

                    if (const auto own = chains.find (groupId); own != chains.end())
                        group.offset = own->second;
                    else if (placed != walk.placed.end() && placed->timed)
                        if (const auto round = chains.find (placed->chain); round != chains.end())
                            group.offset = round->second - placed->from + read.number (placed->node, "cue", "preWait");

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

                /*  A SCENE AIMED AT GOES BEFORE WHAT IS IN IT, as the groups above it
                    do (second reading 2026-12-28): after a scene of its own, a load
                    made that one under nothing, and the scene aimed at only at the
                    GO, without it - and it never ended. */
                const auto ownPlace = plan.runs.size();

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
                if (! chains.empty())
                {
                    /*  WHAT EACH INNER GROUP WAS FOUND TO BE, by identifier, so
                        that its members can follow it: a group that is DUE will
                        spawn its own members when it fires, so planning them too
                        would have each of them twice; one that is FINISHED has
                        had them, whatever their own seconds say. Groups are placed
                        before their members, so the answer is always there. */
                    std::map<std::string, std::string> innerWhen;

                    /*  A scene that has stopped itself by then has nothing left going:
                        it ends as it would past its last member, its footer run. */
                    if (target.element == "Group" && ended.count (target.id) > 0)
                        innerWhen[target.id] = planned::finished;

                    //  The groups somebody is in, whose own switch says nothing of their members.
                    auto inside = target.ancestors;
                    inside.push_back (target.id);

                    for (const auto& entry : walk.placed)
                    {
                        /*  WHATEVER HAS A START IN IT, WITH AN END OR WITH NONE
                            (proofread 2026-12-28, 01-cues 4, and its second reading): a
                            code (§59, TC.7) and a scene (cue-5) that go on for ever were
                            placed, and a sound that goes round, a live input, a still,
                            a patch, a bank were left out - silent, or dark, and the
                            scene then waited for ever for a member it had no run for. */
                        const auto chain = chains.find (entry.timed ? entry.chain : entry.startChain);

                        if (entry.id == target.id || chain == chains.end())
                            continue;

                        if (! read.flag (entry.node, "cue", "enabled") || followsItsMovie (entry.node)
                              || neverReached (read, entry.node, inside))
                            continue;

                        /*  Its own groups are already in the plan, above. */
                        if (std::find (target.ancestors.begin(), target.ancestors.end(),
                                       entry.id) != target.ancestors.end())
                            continue;

                        std::string inner;
                        auto stoppedAbove = 0.0;

                        for (const auto& groupId : entry.ancestors)
                        {
                            if (const auto seen = innerWhen.find (groupId); seen != innerWhen.end())
                                if (seen->second != planned::sounding)
                                    inner = seen->second;

                            if (const auto over = ended.find (groupId); over != ended.end())
                                stoppedAbove = std::max (stoppedAbove, over->second);
                        }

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
                        const auto since = chain->second - entry.from;
                        const auto stopped = ended.find (entry.id);

                        const auto calledOff = stopped != ended.end() && neverBegan (since, stopped->second);

                        if (calledOff || inner == planned::finished
                              || (entry.timed && entry.to <= chain->second && ! messageStillGoing (read, entry, since)))
                        {
                            /*  One its scene was stopped before never began, and said
                                nothing (second reading 2026-12-28): below nought. */
                            beside.when = planned::finished;
                            beside.offset = calledOff || since < stoppedAbove ? -1.0 : std::max (since, 0.0);

                            /*  IN THE WAIT WRITTEN AFTER IT, as in a scene that goes round (`planRound`;
                                audit 2027-01-02, C50): one that plays once had lost it, and ended
                                that much too soon. */
                            const auto after = entry.to + read.number (entry.node, "cue", "postWait") - chain->second;

                            if (inner.empty() && stopped == ended.end() && after > 0.0)
                            {
                                beside.when = planned::postWait;
                                beside.startsIn = after;
                            }
                        }
                        else if (since < 0.0)
                        {
                            beside.when = planned::due;
                            beside.startsIn = -since;
                        }
                        else if (stopped != ended.end())
                        {
                            /*  STOPPED BY THE SCENE ITSELF by now (proofread 2026-12-28,
                                01-cues 5): over, and there for its scene to count, as
                                any member that is over. A curve got as far as it had
                                when it was stopped. */
                            beside.when = planned::finished;
                            beside.offset = std::max (since - stopped->second, 0.0);
                        }
                        else
                            placeBegun (read, walk, entry, since, beside, plan.confused, durations);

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
                /*  WHERE THAT SECOND IS NOT KNOWN - a member after one of unknown
                    length - the target is seated with its groups alone, as in a
                    scene the walk times (`sceneRound`): round one from its top had
                    left out the very cue aimed at. */
                if (byRound)
                {
                    const auto& path = place->path;
                    const auto outer = place->outer;
                    const auto roundOf = path[outer];
                    const auto members = enabledMembers (read, place->node);
                    const auto lead = read.number (place->node, "cue", "preWait");
                    const auto aimedAtScene = outer + 1 == path.size();

                    const auto round = planRound (read, document, durations, place->node, members,
                                                  place->second, ended, true);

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

                    /*  A code or a movie aimed at past its end is over, and so is a
                        message whose curves or fade have run (§59, §115). */
                    if (target.element != "Group")
                        placeBegun (read, walk, target, offset, run, plan.confused, durations);

                    plan.runs.insert (target.element == "Group" ? plan.runs.begin() + static_cast<std::ptrdiff_t> (ownPlace)
                                                                : plan.runs.end(), run);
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

    bool layRound (const Reader& read,
                   const juce::ValueTree& group, const std::vector<std::string>& round,
                   double seconds, bool wrap, Walk& walk, RoundPlan& out)
    {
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

        //  An act a person steps through, asked with the one member it starts by itself (`expandInnerRounds`).
        if (isManual (read.groupMode (copy)))
            copy.setProperty ("mode", "timeline", nullptr);

        juce::ValueTree list ("List");
        list.setProperty (idProperty, juce::String (groupId), nullptr);
        list.appendChild (copy, nullptr);

        walk.visitList (list);

        if (std::none_of (walk.placed.begin(), walk.placed.end(),
                          [&groupId] (const Placed& entry) { return entry.id == groupId && entry.ancestors.empty(); }))
            return false;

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

            if (! entry.timed || entry.goesRound)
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
                    return true;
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
        return true;
    }

    RoundPlan planRound (const Reader& read, const doc::ShowDocument& document,
                         const std::map<std::string, double>* durations,
                         const juce::ValueTree& group, const std::vector<std::string>& round,
                         double seconds, const std::map<std::string, double>& ended, bool wrap)
    {
        RoundPlan out;
        Walk walk { read, durations };

        if (! layRound (read, group, round, seconds, wrap, walk, out))
            return out;

        const auto groupId = group[idProperty].toString().toStdString();

        //  Stopped by something in it by then, it is over, whatever rounds it had left (proofread 2026-12-28, 01-cues 5).
        out.over = out.over || ended.count (groupId) > 0;

        if (out.over)
            return out;

        seconds = out.at;

        const auto scene = std::find_if (walk.placed.begin(), walk.placed.end(),
                                         [&groupId] (const Placed& entry)
                                         { return entry.id == groupId && entry.ancestors.empty(); });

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
        planTargetOnce (read, document, durations, walk, *scene, seconds, ended, plan);

        plan.runs.erase (std::remove_if (plan.runs.begin(), plan.runs.end(),
                                         [&groupId] (const PlannedRun& made) { return made.cue == groupId; }),
                         plan.runs.end());

        expandInnerRounds (read, document, durations, plan.runs, 0, ended, plan.confused);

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

        /*  A MEMBER WHOSE LENGTH IS NOT KNOWN is placed by its start alone,
            beside the rest (`planTargetOnce`): sounding from as far in as the
            round has gone if it has begun, due if not. In a sequence the members
            after it have no start the walk could give, and its job spawns them
            when their turn comes, as it would have. It says so here, unless
            something was said of it already; a code that runs until it is
            stopped (§59, TC.7) and a scene given its own round are not lengths
            nobody knows. */
        for (const auto& entry : walk.placed)
        {
            if (entry.ancestors.size() != 1 || entry.timed || entry.startChain != groupId
                  || entry.element == "Timecode" || roundSolvable (entry.node))
                continue;

            if (std::none_of (plan.confused.begin(), plan.confused.end(),
                              [&entry] (const Confusion& why) { return why.cue == entry.id; }))
                plan.confused.push_back ({ entry.id, confusion::unknownLength,
                                           "placed by its start in the round" });
        }

        /*  AND WHAT THE ROUND'S MEMBERS HAD SAID BY THE SECOND (namespace draft
            §115), for a seek of a scene in its round. No mount table here: an
            event-kind node is the caller's to leave out. */
        Placing placing { out.values, out.midi, &out.trims, plan.confused };
        placeRunMessages (read, document, nullptr, out.runs, 0, placing);
        giveMoves (placing, out.runs);

        out.confused = plan.confused;
        return out;
    }

    //==============================================================================
    void expandInnerRounds (const Reader& read, const doc::ShowDocument& document,
                            const std::map<std::string, double>* durations,
                            std::vector<PlannedRun>& runs, std::size_t from,
                            const std::map<std::string, double>& ended,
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
            as written, solved at its own second (less its pre-wait, which its
            offset counts), wrapped into its rounds; over past every round. Its
            own looping scenes come after it in the list and are reached by the
            same loop. */
        for (auto index = from; index < runs.size(); ++index)
        {
            const auto scene = runs[index];

            if (scene.when != planned::sounding)
                continue;

            const auto node = document.findById (scene.cue);

            /*  Whether or not the walk can time it (audit 2026-12-27, cue-5): one
                it times alone, for want of an end, has nothing under it here.

                AND AN ACT A PERSON STEPS THROUGH, WHICH A SCENE HAS STARTED
                (second reading 2026-12-28): the scene starts its first member
                with it, and the operator every other. */
            if (! node.isValid() || node.getType().toString() != "Group")
                continue;

            const auto stepped = ! roundSolvable (node);

            if (stepped && (! isManual (read.groupMode (node)) || scene.ancestors.empty()
                              || ! roundSolvable (document.findById (scene.ancestors.back()))))
                continue;

            const auto underIt = std::any_of (runs.begin(), runs.end(),
                                              [&scene] (const PlannedRun& other)
                                              {
                                                  return ! other.ancestors.empty()
                                                           && other.ancestors.back() == scene.cue;
                                              });

            if (underIt)
                continue;

            auto members = enabledMembers (read, node);

            if (stepped && members.size() > 1)
                members.resize (1);

            const auto lead = read.number (node, "cue", "preWait");
            const auto inner = planRound (read, document, durations, node, members, scene.offset - lead, ended, ! stepped);

            if (inner.over)
            {
                runs[index].when = planned::finished;
                continue;
            }

            const auto began = inner.length.has_value() && inner.round > 1
                                 ? *inner.length * static_cast<double> (inner.round - 1)
                                 : 0.0;

            runs[index].round = inner.round;
            runs[index].roundFrom = lead + began;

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

        Walk walk { read, durations };
        RoundPlan probe;

        if (! layRound (read, node, enabledMembers (read, node), 0.0, false, walk, probe))
            return std::nullopt;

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
                     const std::map<std::string, double>& ended, Plan& plan)
    {
        const auto from = plan.runs.size();
        planTargetOnce (read, document, durations, walk, target, offset, ended, plan);
        expandInnerRounds (read, document, durations, plan.runs, from, ended, plan.confused);
    }

    RoundPlan solveRound (const doc::ShowDocument& document,
                          const std::map<std::string, double>* durations,
                          const juce::ValueTree& group,
                          const std::vector<std::string>& round,
                          double seconds,
                          const std::map<std::string, bool>* switches)
    {
        std::optional<Reader> own;

        if (switches != nullptr)
            own.emplace().startFrom (*switches);

        /*  WHAT THE ROUND HAS STOPPED OF ITS OWN BY THEN is over in it (proofread
            2026-12-28, 01-cues 5), for a scrub as for a load. */
        const auto& read = own.has_value() ? *own : sharedReader();
        SceneClock clock;
        reckonScene (read, durations, group, round, seconds, false, -1.0, clock);

        auto out = planRound (read, document, durations, group, round, seconds,
                              endedIn (read, clock, stopsIn (read, document, clock)), false);

        /*  AND WHAT NO RUN OF THE ROUND SAYS (audit 2027-01-02, C12): the header's
            messages of a scene in it, or its own, all of one that is over. A load
            had them and a scrub did not, so a hand that went past a scene whose
            header opens the lamps left them shut. Before the round's own, which
            are later and win. */
        std::vector<PlannedValue> values;
        std::vector<PlannedMidi> midi;
        std::vector<PlannedTrim> trims;
        std::vector<Confusion> confused;
        Placing before { values, midi, &trims, confused };
        placeSaidBefore (read, document, nullptr, clock, before);

        std::erase_if (values, [&out] (const PlannedValue& said)
                       { return std::any_of (out.values.begin(), out.values.end(),
                                             [&said] (const PlannedValue& later) { return later.address == said.address; }); });
        std::erase_if (midi, [&out] (const PlannedMidi& said)
                       { return std::any_of (out.midi.begin(), out.midi.end(),
                                             [&said] (const PlannedMidi& later) { return midiKeyOf (later) == midiKeyOf (said); }); });

        out.values.insert (out.values.begin(), values.begin(), values.end());
        out.midi.insert (out.midi.begin(), midi.begin(), midi.end());
        return out;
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

        const auto list = listNamed (document, aim.list);

        if (! list.isValid())
            return plan;

        //  Before the walk too: a member written off and switched on since has its place in time.
        if (aim.switches != nullptr)
            read.startFrom (*aim.switches);

        walk.visitList (list);

        /*  AN ACT'S ROW IS ITS FIRST MEMBER (audit 2027-01-02, C17), which is what a
            GO on it plays: planned as the act alone, a load of it had nothing to
            play, and the first press was silent. */
        const Placed* target = nullptr;
        const auto played = positionOf (list, aim.cue);

        for (const auto& entry : walk.placed)
            if (entry.id == played)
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

        /*  WHATEVER THE SHAPE OF THE SCENE (proofread 2026-12-28, 01-cues 5): one
            with a header, rounds or a shuffle is laid out as it is seated, and
            read by its seconds too. It was read by its rows, so a message due
            later was sent, its header's were not when the scene itself was aimed
            at, and a stop not yet due had stopped the bed. Read under the switches
            the cues before the target have made. */
        /*  WHAT A GO ON THE WAY COULD NOT HAVE FIRED IS LEFT OUT of every pass
            here (`neverReached`): its values, its stops, its switches, itself. */
        const auto notReached = [&read, &target] (const Placed& entry)
        {
            return neverReached (read, entry.node, target->ancestors);
        };

        const auto pass = [&read, &notReached, &aim] (const Placed& entry)
        {
            if (aim.switches == nullptr && entry.element == "Transport" && ! notReached (entry))
                read.pass (entry.node);
        };

        //  As they were at the top - or as they are, for a scene that is running.
        const auto switchesAfresh = [&read, &aim]
        {
            read.forgetSwitches();

            if (aim.switches != nullptr)
                read.startFrom (*aim.switches);
        };

        switchesAfresh();

        for (const auto& entry : walk.placed)
            if (entry.row < target->row)
                pass (entry);

        const auto happened = fired ? happenedIn (read, document, durations, walk, *target, aim.offset) : Happened {};
        switchesAfresh();

        const auto inScene = [&happened] (const Placed& entry) { return happened.clock.count (entry.id) > 0; };

        for (const auto& entry : walk.placed)
        {
            /*  The target itself is read from its run when it has fired -
                at the offset, where a curve or a fade of its own is partway. */
            if (entry.row >= target->row)
                break;

            pass (entry);

            if (inScene (entry))
                continue;

            if (entry.element != "Osc" && entry.element != "Midi" && entry.element != "Fade")
                continue;

            if (! read.flag (entry.node, "cue", "enabled") || notReached (entry))
                continue;

            if (entry.element == "Fade")
                placeTrim (read, document, entry.node, std::nullopt, placing, beforeItAll (entry.row));
            else
                placeMessages (read, entry.node, std::nullopt, false, mounts, placing);
        }

        //----------------------------------------------------------------------
        /*  THE RUN HALF, and it is a much shorter list than the value half.

            Everything before the target is at its end state, so what is still
            going is: whatever never ends on its own and nothing stopped, and
            the target's own chain at the offset. */
        /*  WHAT HAS BEEN STOPPED: in the target's own scene by time (audit
            2026-12-27, cue-4), as its messages and trims are read - a stop written
            on an earlier row may be due long after the second aimed at, and one
            after the scene aimed at long gone, and a stop that fades has stopped
            nothing until it lands - and outside it by its row. */
        std::vector<std::pair<std::string, const Placed*>> stopped;
        switchesAfresh();

        for (const auto& entry : walk.placed)
        {
            if (entry.row > target->row)
                break;

            pass (entry);

            const auto what = whatItStops (read, entry.node);

            if (inScene (entry) || what.empty() || notReached (entry))
                continue;

            /*  THE TARGET'S OWN ROW COUNTS A STOP ONLY ONCE IT HAS LANDED, a stop
                cue as a fade (proofread 2026-12-28, 01-cues 11): aimed at before
                it, or part way into the time it takes, what it stops is still
                there. The offset is into the cue, its pre-wait behind it, as a
                sound's is. */
            if (entry.row == target->row && aim.offset < stopTakes (read, entry.node))
                continue;

            stopped.push_back ({ what, &entry });
        }

        switchesAfresh();

        /*  A STOP OF A CUE, OR OF A GROUP IT IS IN, fired after it began. Two in
            one scene the machine paces are in the order of its clock, where it
            has one, and are taken to follow each other where it has none; any
            others are in the order of their rows. */
        const auto wasStopped = [&document, &stopped, &happened] (const Placed& entry)
        {
            const auto names = [&entry] (const std::string& what)
            {
                return what == entry.id
                    || std::find (entry.ancestors.begin(), entry.ancestors.end(), what) != entry.ancestors.end();
            };

            if (std::any_of (happened.stops.begin(), happened.stops.end(),
                             [&names] (const Stop& stop) { return names (stop.what); }))
                return true;

            return std::any_of (stopped.begin(), stopped.end(), [&] (const auto& byRow)
            {
                const auto* stop = byRow.second;

                if (! names (byRow.first))
                    return false;

                if (! entry.startChain.empty() && entry.startChain == stop->startChain)
                    return stop->from > entry.from || (! (stop->from < entry.from) && stop->row > entry.row);

                if (stop->row > entry.row)
                    return true;

                return std::any_of (entry.ancestors.begin(), entry.ancestors.end(), [&] (const std::string& groupId)
                {
                    return std::find (stop->ancestors.begin(), stop->ancestors.end(), groupId) != stop->ancestors.end()
                             && roundSolvable (document.findById (groupId));
                });
            });
        };

        /*  OR ITS PLACE TAKEN by a later member of an act joined Gapless or by a
            Crossfade (namespace draft §69, GJ.4), fired by the place. */
        const auto placeTaken = [&read, &walk, &target, fired] (const Placed& entry)
        {
            const auto act = actJoining (read, entry);

            return act.isValid() && std::any_of (walk.placed.begin(), walk.placed.end(), [&] (const Placed& later)
            {
                return later.row > entry.row && (fired ? later.row <= target->row : later.row < target->row)
                         && later.node.getParent() == act && ! followsItsMovie (later.node)
                         && actJoining (read, later).isValid() && read.flag (later.node, "cue", "enabled");
            });
        };

        /*  A SCENE THAT GOES ROUND FOR EVER BY ITSELF, its sounds ending (audit
            2027-01-02, C16): a pre-show playlist. It was left out, its sounds not
            being beds. From its top, as a bed from the start of its range. */
        std::vector<std::string> goingRound;

        const auto inARound = [&goingRound] (const Placed& entry)
        {
            return std::any_of (entry.ancestors.begin(), entry.ancestors.end(), [&goingRound] (const std::string& groupId)
                                { return std::find (goingRound.begin(), goingRound.end(), groupId) != goingRound.end(); });
        };

        //  The groups above the target are its own part of the plan's to place.
        const auto aboveTarget = [&target] (const std::string& groupId)
        {
            return groupId == target->id || std::find (target->ancestors.begin(), target->ancestors.end(), groupId) != target->ancestors.end();
        };

        for (const auto& entry : walk.placed)
        {
            if (entry.row >= target->row)
                break;

            pass (entry);

            const auto round = entry.element == "Group" && roundSolvable (entry.node) && read.integer (entry.node, "group", "loops") <= 0
                                 && ! aboveTarget (entry.id);

            /*  Not one of the target's own scene: where that one has got to is
                arithmetic, not an actor's pace, and the target's part of the plan
                places it at its second. */
            if ((! round && ! staysUntilStopped (read, walk, entry)) || ! read.flag (entry.node, "cue", "enabled") || inARound (entry)
                  || inScene (entry) || notReached (entry) || wasStopped (entry) || placeTaken (entry))
                continue;

            /*  UNDER ITS SCENE OR ITS ACT (audit 2027-01-02, C16), with what of that
                is over: made a run of its own, the bed of an earlier scene played on
                past the cue that fades the scene out. */
            planAbove (read, document, walk, entry, aboveTarget, plan.runs);

            if (round)
            {
                const auto from = plan.runs.size();
                planTarget (read, document, durations, walk, entry, 0.0, {}, plan);
                dropTwins (plan.runs, from);
                plan.confused.push_back ({ entry.id, confusion::unknownRound, "its start" });
                goingRound.push_back (entry.id);
                continue;
            }

            /*  Still going, and where in it is operator-timed. `placeInRanges`
                lands it at the start of its endless range and says so. A mic
                cue has no range and nothing to place: it is sounding (Phase 9b) -
                and a picture is up (second reading 2026-12-28): a backdrop an earlier
                GO had put up was dark after a load. A patch and a script are going,
                if they are. */
            PlannedRun run;
            run.cue = entry.id;
            run.ancestors = entry.ancestors;

            if (entry.element == "Media")
                placeInRanges (read, entry.node, 0.0, run, plan.confused, durations);

            if (entry.element == "Process" || entry.element == "Script")
                run.since = beforeItAll (entry.row);

            //  A movie whose last frame stays up is at it; one that goes round is at the start of its range.
            if (entry.element == "Video")
            {
                run.since = beforeItAll (entry.row);

                if (read.text (entry.node, "video", "source") == "movie")
                {
                    const auto lasts = materialOf (read, entry.node, durations).value_or (0.0);
                    placeInRanges (read, entry.node, std::isfinite (lasts) ? lasts : 0.0, run, plan.confused, durations);
                }
            }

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
            planTarget (read, document, durations, walk, *target, aim.offset, happened.ended, plan);

            /*  AND WHAT THE TARGET'S CHAIN HAD SAID BY THE INSTANT, off the runs
                it placed (namespace draft §115): after the rows outside it, so
                the chain's writers are the later ones - and before them what none
                of those runs says, its header's and the round's before this one. */
            placeSaidBefore (read, document, mounts, happened.clock, placing);
            placeRunMessages (read, document, mounts, plan.runs, from, placing);
        }

        giveMoves (placing, plan.runs);
        sayWhatIsNotBegun (document, plan);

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
        const auto list = listNamed (document, aim.list);

        /*  WHEN THE AIMED CUE WAS FIRED, most recently. Without that there is
            no clock to read the rest against, and the order is the answer. */
        std::int64_t firedAt = -1;
        auto firing = steps.size();

        /*  NEVER A DOH! STEP (2026-10-01, PRD §3.32): a `d` records that a GO
            was taken back, and the GO's own step is gone with it - read as a
            firing, it would place the cue at the moment it was taken back. NOR
            WHERE A LOAD PUT THE SHOW (`l`). AN ACT'S ROW IS ITS FIRST MEMBER
            (audit 2027-01-02, C17), which is what a GO on it plays. */
        for (std::size_t n = 0; n < steps.size(); ++n)
            if (steps[n].origin != 'd' && steps[n].origin != 'l' && positionOf (list, steps[n].cue) == positionOf (list, aim.cue))
            {
                firedAt = steps[n].tick;
                firing = n;
            }

        if (firing == steps.size())
            return solve (document, durations, mounts, aim);

        /*  FROM THE LOAD THE SHOW WAS PUT SOMEWHERE BY, before that firing, to the
            next one (audit 2027-01-02, C9): what was going and what was set there
            is the order's to say, as it said it then, and no step fired before it
            is in force. */
        auto opening = firing, until = firing;

        while (opening > 0 && steps[opening - 1].origin != 'l')
            --opening;

        while (until < steps.size() && steps[until].origin != 'l')
            ++until;

        Plan plan;
        plan.aim = aim;
        plan.how = "history";

        const Reader read;
        Walk walk { read, durations };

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

        const auto* target = placedOf (positionOf (list, aim.cue));

        if (target == nullptr)
            return plan;

        plan.ok = true;

        /** Whether a cue never ends on its own: a bed, a loop for ever. */
        const auto endless = [&walk] (const std::string& cueId)
        {
            const auto found = walk.unbounded.find (cueId);
            return found != walk.unbounded.end() && found->second;
        };

        /*  HOW LONG A CUE WAITS AFTER IT IS FIRED before anything of it happens. */
        const auto waitBefore = [&read] (const Placed& cue) { return std::max (read.number (cue.node, "cue", "preWait"), 0.0); };

        /*  THE INSTANT: the aimed cue's step plus the offset, in ticks. "Before
            it fired" is the tick before its step, so its own step - and every
            other step on the same tick - is in the future. The offset is into
            the cue, so its own pre-wait comes first - but for a scene, which
            counts from its entry (proofread 2026-12-28, 01-cues 5). */
        const auto lead = target->element == "Group" ? 0.0 : waitBefore (*target);
        const auto ticksIn = aim.offset >= 0.0
                               ? static_cast<std::int64_t> (std::llround ((lead + aim.offset) * static_cast<double> (TickClock::rateHz)))
                               : -1;
        plan.instant = firedAt + ticksIn;

        /*  EVERYTHING THAT HAD HAPPENED BY THEN, oldest first, which is the
            order values and stops resolve in: a stop after a fire ends the
            run, a fire after a stop is a new one. */
        std::vector<Step> past;

        for (auto n = opening; n < until; ++n)
            if (steps[n].tick <= plan.instant)
                past.push_back (steps[n]);

        std::stable_sort (past.begin(), past.end(),
                          [] (const Step& a, const Step& b) { return a.tick < b.tick; });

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

        /*  HOW LONG BEFORE THE INSTANT EACH CUE BEGAN, by the steps read so far: a
            scene's members and the act round a cue among them. */
        std::map<std::string, double> began;

        //  And how long before it each cue of a step was last fired, over since or not.
        std::map<std::string, double> lastFired;

        /*  WHAT THE LOAD BEFORE THEM FOUND, gone on with since (C9). */
        std::map<std::string, bool> switched;

        if (opening > 0)
        {
            const auto& loaded = steps[opening - 1];
            const auto then = solve (document, durations, mounts, { aim.list, loaded.cue, -1.0 });
            const auto since = std::max (static_cast<double> (plan.instant - loaded.tick) / static_cast<double> (TickClock::rateHz), 0.0);
            switched = then.switched;
            placing.takeUp (then, since);

            for (const auto& run : then.runs)
                if (const auto* entry = placedOf (run.cue); entry != nullptr)
                {
                    goOnWith (read, walk, document, durations, *entry, run, since, plan);
                    began[run.cue] = since;
                }
        }

        /*  AND ONE STOPPED GOES THE SAME WAY - unless a scene the machine paces
            has it: that scene counts its members by their runs, and waited for
            ever for one left out, so there it is over (proofread 2026-12-28,
            01-cues 6). */
        const auto end = [&plan, &unplan, &document, &began] (const std::string& cueId)
        {
            //  And what is over has no beginning any more: an act stopped is entered again by the next cue fired in it.
            if (const auto over = document.findById (cueId); over.isValid())
                std::erase_if (began, [&document, &over] (const auto& one)
                {
                    const auto cue = document.findById (one.first);
                    return cue == over || cue.isAChildOf (over);
                });

            const auto member = std::find_if (plan.runs.begin(), plan.runs.end(), [&] (const PlannedRun& run)
            {
                return run.cue == cueId && ! run.ancestors.empty()
                         && roundSolvable (document.findById (run.ancestors.back()));
            });

            if (member == plan.runs.end())
            {
                unplan (cueId);
                return;
            }

            auto over = *member;
            over.when = planned::finished;
            const auto at = member - plan.runs.begin();

            unplan (cueId);
            plan.runs.insert (plan.runs.begin() + std::min<std::ptrdiff_t> (at, static_cast<std::ptrdiff_t> (plan.runs.size())), over);
        };

        /*  WHAT EACH STEP FIRED, and what a scene has done since, which no step says:
            a scene's cues have none (proofread 2026-12-28, 01-cues 6). */
        struct Fired
        {
            const Placed* entry = nullptr;
            char origin = 'g';

            /** Seconds before the instant of the step, and into the cue, its own pre-wait behind it. */
            double ago = 0.0;
            double counted = 0.0;

            Happened happened;

            /** How long before the instant a later cue stopped it, for a scene; below nought, none has. */
            double stoppedAt = -1.0;
        };

        std::vector<Fired> fired;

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

            const auto* entry = placedOf (positionOf (list, step.cue));

            if (entry == nullptr || ! read.flag (entry->node, "cue", "enabled"))
                continue;

            /*  SECONDS INTO THE CUE, its own pre-wait behind it (proofread
                2026-12-28, 01-cues 5): a step says when it was fired. A scene's
                count from there, its pre-wait among them, as the walk's do. */
            Fired one;
            one.entry = entry;
            one.origin = step.origin;
            one.ago = static_cast<double> (plan.instant - step.tick) / static_cast<double> (TickClock::rateHz);
            one.counted = one.ago - (entry->element == "Group" ? 0.0 : waitBefore (*entry));

            if (entry->element == "Group")
            {
                one.happened = happenedIn (read, document, durations, walk, *entry, one.ago);
            }
            else if (entry->element == "Fade" || entry->element == "Transport")
            {
                Began alone;
                alone.node = entry->node;
                alone.since = one.counted;
                one.happened.clock.emplace (entry->id, alone);
                one.happened.stops = stopsIn (read, document, one.happened.clock);
            }

            fired.push_back (std::move (one));
        }

        /*  WHAT THEY HAVE STOPPED OUTSIDE THEMSELVES, in the order it landed (second
            reading 2026-12-28): a scene stopped by a later one had said and stopped
            nothing after that, and an act stopped is entered afresh by the next cue
            fired in it. Read last, all together, a stop from an earlier time through
            took the act somebody had come back to. */
        struct Ending
        {
            Stop stop;
            std::size_t by = 0;

            /** In the footer of a scene something has stopped, which runs then. */
            bool inItsFooter = false;
        };

        std::vector<Ending> endings;

        for (std::size_t n = 0; n < fired.size(); ++n)
            for (const auto& stop : fired[n].happened.stops)
                if (fired[n].happened.clock.count (stop.what) == 0)
                    endings.push_back ({ stop, n, false });

        const auto landedFirst = [] (const Ending& a, const Ending& b) { return a.stop.landed > b.stop.landed; };
        std::stable_sort (endings.begin(), endings.end(), landedFirst);

        //  By number: the footer of a scene stopped here adds its own, after this one.
        for (std::size_t at = 0; at < endings.size(); ++at)
        {
            const auto stop = endings[at].stop;

            //  Its scene had been stopped before it landed, and it with it.
            if (! endings[at].inItsFooter && fired[endings[at].by].stoppedAt > stop.landed)
            {
                endings[at].stop.what.clear();
                continue;
            }

            for (std::size_t n = 0; n < fired.size(); ++n)
            {
                auto& one = fired[n];

                if (stop.atABoundary || one.stoppedAt >= 0.0 || one.ago <= stop.asked || ! roundSolvable (one.entry->node)
                      || (stop.what != one.entry->id
                            && std::find (one.entry->ancestors.begin(), one.entry->ancestors.end(), stop.what) == one.entry->ancestors.end()))
                    continue;

                one.stoppedAt = stop.landed;

                for (const auto& cue : cuesUnder (read, one.entry->node.getChildWithName (juce::Identifier ("Footer"))))
                {
                    Ending last;
                    last.by = n;
                    last.inItsFooter = true;
                    last.stop.what = whatItStops (read, cue);
                    last.stop.asked = stop.landed;
                    last.stop.landed = stop.landed - stopTakes (read, cue);

                    if (! last.stop.what.empty() && last.stop.landed >= 0.0)
                        endings.insert (std::upper_bound (endings.begin() + static_cast<std::ptrdiff_t> (at) + 1, endings.end(),
                                                          last, landedFirst),
                                        last);
                }
            }
        }

        /*  A scene's stop, once it has landed, on what was going when it was fired:
            a bed a later GO started again is left. A step's own is its step's. */
        auto next = endings.begin();

        const auto endBefore = [&] (double ago)
        {
            for (; next != endings.end() && next->stop.landed > ago; ++next)
            {
                const auto& stop = next->stop;

                if (stop.what.empty() || fired[next->by].entry->element != "Group")
                    continue;

                const auto own = began.find (stop.what);
                const auto goingThen = (own != began.end() && own->second >= stop.asked)
                                         || std::any_of (plan.runs.begin(), plan.runs.end(), [&] (const PlannedRun& run)
                {
                    if (run.cue != stop.what
                          && std::find (run.ancestors.begin(), run.ancestors.end(), stop.what) == run.ancestors.end())
                        return false;

                    const auto found = began.find (run.cue);
                    return found == began.end() || found->second >= stop.asked;
                });

                if (goingThen)
                    end (stop.what);
            }
        };

        for (auto& one : fired)
        {
            const auto* entry = one.entry;
            const auto group = entry->element == "Group";
            const auto counted = one.counted;
            const auto seconds = std::max (counted, 0.0);

            endBefore (one.ago);

            if (one.origin == 'g')
                lastGo = entry->id;

            lastFired[entry->id] = one.ago;

            //  It starts at its own level, and an act nobody was in at its own.
            for (const auto& groupId : entry->ancestors)
                if (began.count (groupId) == 0)
                {
                    began[groupId] = one.ago;
                    startAfresh (document, document.findById (groupId), true, plan.trims);
                }

            startAfresh (document, entry->node, false, plan.trims);

            //  Still in that wait, whatever it is: it is due, and fires when it has run.
            if (counted < -0.5 / static_cast<double> (TickClock::rateHz))
            {
                unplan (entry->id);
                planTarget (read, document, durations, walk, *entry, 0.0, {}, plan);

                for (auto& waits : plan.runs)
                    if (waits.cue == entry->id)
                    {
                        waits = PlannedRun {};
                        waits.cue = entry->id;
                        waits.ancestors = entry->ancestors;
                        waits.when = planned::due;
                        waits.startsIn = -counted;
                    }

                continue;
            }

            if (entry->element == "Transport" || entry->element == "Fade")
            {
                /*  WHOLE ONCE ITS TIME HAS PASSED, and the part of it that had
                    happened inside it: a fade three seconds into six has moved
                    its target half of the way. */
                placeTrim (read, document, entry->node, seconds, placing, seconds);

                //  And its stop, once it has landed (B6) - a stop cue's that fades too (proofread 2026-12-28, 01-cues 11).
                if (const auto what = whatItStops (read, entry->node);
                    ! what.empty() && seconds >= stopTakes (read, entry->node))
                    end (what);

                //  Still on its way, it goes on (second reading 2026-12-28).
                if (seconds < stopTakes (read, entry->node) && entry->startChain.empty())
                {
                    unplan (entry->id);
                    planTarget (read, document, durations, walk, *entry, seconds, {}, plan);
                }

                continue;
            }

            /*  A MESSAGE FIRED AT A STEP IS A VALUE, last writer by time: an OSC
                cue's messages, a MIDI cue's state (namespace draft §115). Over
                by the instant, what it holds is its end state; A CURVE OR A FADE
                STILL ON ITS WAY goes on from there (audit 2027-01-02, C11), as one
                in the target's scene does: a sunset of a minute jumped to its end
                at the first load after it, and one that goes round for ever was
                stopped. Unless a later step writes what it was moving. */
            if (entry->element == "Osc" || entry->element == "Midi")
            {
                unplan (entry->id);
                const auto from = plan.runs.size();

                if (entry->startChain.empty() && messageStillGoing (read, *entry, seconds))
                {
                    planTarget (read, document, durations, walk, *entry, seconds, {}, plan);
                    placeRunMessages (read, document, mounts, plan.runs, from, placing);
                }
                else
                {
                    placeMessages (read, entry->node, std::nullopt, false, mounts, placing);
                }

                for (const auto& id : overwritten (document, plan, entry->id))
                    unplan (id);

                continue;
            }

            //  What did its work as it was fired. A picture, a patch, a script and a watched mic are runs (second reading).
            if (entry->element == "Cue" || entry->element == "Start")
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
                what the order does for the same case. A movie the same, unless it
                keeps its last frame up. */
            const auto movie = entry->element == "Video" && read.text (entry->node, "video", "source") == "movie";

            if (entry->element == "Media" || movie)
            {
                const auto material = materialOf (read, entry->node, durations);
                const auto ranged = entry->node.getChildWithName (juce::Identifier ("Range")).isValid();

                if (material.has_value() && seconds >= *material
                      && ! (movie && read.flag (entry->node, "video", "holdLast")))
                {
                    unplan (entry->id);
                    continue;
                }

                if (! movie && ! material.has_value() && ! ranged && ! endless (entry->id))
                    plan.confused.push_back ({ entry->id, confusion::unknownLength,
                                              "the seconds since it was fired, played from there" });
            }

            unplan (entry->id);

            //  What was sounding or showing in an act this one's place takes (§69, GJ.4), once it has crossed.
            if (const auto act = actJoining (read, *entry); act.isValid()
                  && (read.text (act, "group", "join") == "gapless" || seconds >= read.number (act, "group", "joinLength")))
                for (const auto& sibling : walk.placed)
                    if (sibling.id != entry->id && sibling.node.getParent() == act && actJoining (read, sibling).isValid())
                        unplan (sibling.id);

            /*  A SCENE THAT IS OVER, by itself, by a stop of its own or by another's,
                is read for what it had said and had stopped by then, and nothing of
                it is planned. One stopped with a curve or a fade on its way had
                that much of it. */
            if (one.stoppedAt >= 0.0)
            {
                one.happened = happenedIn (read, document, durations, walk, *entry, one.ago - one.stoppedAt);

                for (auto& placed : one.happened.clock)
                {
                    auto& cue = placed.second;

                    if (inFooterOf (cue.node, entry->id))
                    {
                        cue.since = 0.0;
                        cue.behind = true;
                    }

                    if (cue.since >= 0.0 && ! cue.behind)
                    {
                        cue.behind = true;
                        cue.ran = cue.since;
                    }

                    cue.since = cue.since >= 0.0 ? cue.since + one.stoppedAt : -1.0;
                    cue.earlier = cue.earlier >= 0.0 ? cue.earlier + one.stoppedAt : -1.0;
                }
            }

            const auto& happened = one.happened;

            if (group && (one.stoppedAt >= 0.0 || (happened.over && ! endless (entry->id)) || happened.ended.count (entry->id) > 0))
            {
                placeSaidBefore (read, document, mounts, happened.clock, placing);

                for (const auto& placed : happened.clock)
                    if (placed.second.behind)
                        began[placed.first] = placed.second.since;

                began[entry->id] = one.ago;
                continue;
            }

            const auto from = plan.runs.size();
            const auto guessed = plan.confused.size();
            planTarget (read, document, durations, walk, *entry, seconds, happened.ended, plan);

            /*  A SCENE THAT IS WHOLLY OVER is left out too, by the same rule; a
                manual one, or one with a member nobody can time, is planned at the
                offset and its members read as the order would. One that loops, or
                shuffles, is over once every round it has is (K9's review,
                2026-10-03, MM): planned at the offset, a scene GO'd ten minutes
                before the instant was seated at the end of its first round, and
                drew its second - heard in a moment the show had silent. Those are
                gone already, above. Asked of what was placed, for one whose every
                member is over because it has stopped them: a scene with a still up
                is not over when its sounds are. */
            auto over = false;

            if (group)
            {
                auto anyUnder = false, going = false;

                for (auto index = from; index < plan.runs.size(); ++index)
                {
                    const auto& run = plan.runs[index];

                    if (run.cue == entry->id)
                        over = over || run.when == planned::finished;
                    else if (std::find (run.ancestors.begin(), run.ancestors.end(), entry->id) != run.ancestors.end())
                    {
                        anyUnder = true;
                        going = going || (run.when != planned::finished);
                    }
                }

                over = over || (walkTimes (entry->node) && anyUnder && ! going);
            }

            if (over)
                plan.confused.erase (plan.confused.begin() + static_cast<std::ptrdiff_t> (guessed), plan.confused.end());

            /*  AND WHAT ITS CHAIN HAD SAID BY THE INSTANT (namespace draft
                §115): a scene fired at this step has had `seconds` of its own
                clock, and its messages and fades are read off the runs just
                placed - after the steps before this one, before the later. */
            placeSaidBefore (read, document, mounts, happened.clock, placing);
            placeRunMessages (read, document, mounts, plan.runs, from, placing);

            for (const auto& placed : happened.clock)
                if (placed.second.since >= 0.0)
                    began[placed.first] = placed.second.since;

            began[entry->id] = seconds;

            if (over)
                unplan (entry->id);
        }

        endBefore (-1.0);
        endActsThatAreOver (read, document, began, lastFired, plan);
        giveMoves (placing, plan.runs);
        sayWhatIsNotBegun (document, plan);

        /*  THE POINTER, where the last GO in the instant's past left it:
            positionally after the cue it fired (§3.5), or after the aimed cue
            when nothing in the past was a GO. */
        const auto* after = placedOf (lastGo.empty() ? target->id : lastGo);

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
        read.startFrom (switched);

        for (const auto& step : past)
            if (step.origin != 'p' && step.origin != 'd')
                if (const auto* entry = placedOf (positionOf (list, step.cue)); entry != nullptr)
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

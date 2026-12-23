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

#include <wfg/client/model/Inspector.h>

#include <wfg/client/model/Devices.h>
#include <wfg/client/model/DeviceTree.h>
#include <wfg/client/model/Dual.h>
#include <wfg/client/model/MidiPorts.h>
#include <wfg/client/model/DirectOuts.h>
#include <wfg/client/model/FadeMix.h>
#include <wfg/client/model/Fx.h>
#include <wfg/client/model/InputList.h>
#include <wfg/client/model/OutputList.h>
#include <wfg/client/model/Picture.h>
#include <wfg/client/model/Rack.h>
#include <wfg/client/model/Ranges.h>
#include <wfg/client/model/Surfaces.h>
#include <wfg/client/model/Text.h>
#include <wfg/client/model/Timecode.h>
#include <wfg/client/model/Video.h>
#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/tree/Node.h>
#include <wfg/engine/tree/TreeSnapshot.h>
#include <wfg/engine/surface/SurfacePages.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::model
{
    namespace
    {
        /*  THE PAGE'S TABLES, TRANSCRIBED (views/inspector.js:100-116). Data,
            not code: reordering a kind is a line here rather than a change to
            anything, which is what made it cheap to argue about with the page
            open - and the same has to be true with the window open. */
        /*  `flagged` AFTER THE NOTES (namespace draft §63, ALQ): the two
            things somebody leaves on a cue for afterwards, side by side. */
        const std::vector<std::string> saidFirst { "number", "name", "shortName", "colour", "notes", "flagged" };
        const std::vector<std::string> when      { "preWait", "quantise", "duration", "postWait" };
        const std::vector<std::string> saidLast  { "enabled", "preset" };

        /*  WHAT ONLY A HAND ON A STRIP ASKS OF A MEDIA CUE (PRD §3.27): where
            its fader waits, what letting go does, what a second press does,
            how hard it was struck and pressed, and the fade a release ends in.
            `dca` arrived with them and is not one of them - a DCA trims any
            cue, fired or pressed. */
        const std::vector<std::string> samplerRows { "strip", "initialLevel", "release", "secondPress",
                                                     "velocity", "velocityFloor", "pressure",
                                                     "releaseFade" };

        /*  WHAT A SAMPLER GROUP IS NEVER ASKED: how it advances, how a round is
            drawn and how many rounds it plays. The hand launches its members,
            in any order and any number of times, and the Runner spawns nothing
            for one (`beginPhase`), so these are a sequence's questions only. */
        const std::vector<std::string> roundRows { "advance", "selection", "play", "loops", "seed" };

        const std::map<std::string, std::vector<std::string>>& kindOrder()
        {
            static const std::map<std::string, std::vector<std::string>> table
            {
                /*  A SAMPLER MEMBER'S ROWS AFTER EVERYTHING A MEDIA CUE HAS
                    (Phase 6): the DCA it answers to, the strip it is played
                    from (2026-09-25), where its fader waits, then what a hand
                    on its strip does, in the order a press happens - it is let
                    go, it is pressed again, it was struck, it is leant on, it
                    fades. The speed and its mode sit after where the file
                    starts: two more things said about how the file is played
                    (namespace draft §22.7). */
                { "media",   { "file", "take", "lockedTo", "channels", "multichannel", "matrixStart", "directOut",
                               "level", "startOffset", "rate", "rateMode", "followTempo", "delay", "delayBy",
                               "dca", "dcaCurve", "dcaOffset", "strip",
                               "initialLevel", "release",
                               "secondPress", "velocity", "velocityFloor", "pressure",
                               "releaseFade", "rangeJoin", "rangeJoinLength" } },

                /*  A MIC CUE (Phase 9b): what it takes and through what, how it
                    comes in, then where it goes - a media cue's sound rows with
                    the input and the channel where the file was. */
                { "mic",     { "input", "channel", "fadeIn", "directOut",
                               "level", "dca", "dcaCurve", "dcaOffset" } },

                /*  A VIDEO CUE (Phase 8a): what it shows, where, how high in
                    the stack, how solid and in what colour, then how it comes
                    in - and last, as a sound's, what a hand on its strip does
                    (namespace draft §49). */
                { "video",   { "source", "canvas", "videoInput", "file", "words", "font", "fontSize", "bold", "italic",
                               "align", "alignV", "lineSpacing", "wrap", "outlineColour", "outline", "outlineBlur",
                               "fit", "layer", "blend", "opacity", "dca",
                               "dcaCurve", "dcaOffset",
                               "videoInsert", "paint", "fadeIn",
                               "startOffset", "rate", "delay", "delayBy", "holdLast",
                               "scale", "offsetX", "offsetY", "rotation", "flipH", "flipV",
                               "contrast", "saturation", "gamma", "hue",
                               "curveLuma", "curveRed", "curveGreen", "curveBlue",
                               "useAlpha", "key", "keyColour", "keyLevel", "keySoftness", "keyInvert", "keySpill",
                               "blur", "shape", "feather", "invert",
                               "strip", "initialLevel", "release", "secondPress", "velocity", "velocityFloor",
                               "pressure", "releaseFade" } },

                /*  What it moves - a cue, or a DCA instead - then where to and
                    how. Each thing a fade can move is a switch and then where it
                    goes, level then speed (namespace draft §22.7); the curve is
                    both's shape, so it comes after both. */
                { "fade",    { "target", "dca", "aux", "levelOn", "level", "rateOn", "rate", "curve", "curveIntensity",
                               "curveShape", "fallCurve", "fallIntensity", "fallShape", "law", "points", "video",
                               "stopWhenDone" } },
                { "transport", { "target", "verb", "andGo", "range", "thenNext", "duration", "curve", "bpm", "beatsPerBar", "shape" } },
                { "start",   { "target" } },
                //  A process cue (namespace draft §51): its MIDI; its patch is the canvas's (§65, AMY).
                { "process", { "midiIn", "midiOut" } },
                /*  A SCRIPT CUE (namespace draft §66): its language, then its
                    MIDI - its source is the editor's at the foot, not the
                    inspector's (AMO, the author: "No need to show the script
                    content in the inspector"). */
                { "script",  { "language", "midiIn", "midiOut" } },

                /*  A TIMECODE CUE (namespace draft §59): which code, where it
                    starts, how long it runs - the rate and where it goes are
                    the show's (AHA). */
                { "timecode", { "format", "from", "length" } },
                /*  WHAT DOH! DOES WITH WHAT IT SENT last on both (PRD §3.32,
                    2026-10-01): a question about after the send, so it comes
                    after everything the send itself is. */
                /*  The device, then the menus that walk its tree to the address
                    (namespace draft §56, AEP), deepest last. */
                { "osc",     { "device", "path1", "path2", "path3", "path4", "path5", "path6", "path7",
                               "path8", "role", "address", "value", "wait", "timeout", "duration", "loop", "doh",
                               "dohRollback" } },
                /*  ITS FADE BESIDE THE VALUE IT FADES (namespace draft §100): from data2
                    to fadeTo, over fadeTime, with its shape. */
                { "midi",    { "port", "channel", "type", "data1", "data2", "fadeTo", "fadeTime", "fadeCurve", "sysex",
                               "wait", "doh", "dohRollback" } },

                /*  `takeover` BESIDE `mode`, because it is a question only a
                    sampler group is asked and the answer to `mode` is what
                    makes it one; the DCA the whole group answers to last.
                    `timeSource` after it for the same reason, a time group's
                    question (namespace draft §60) - and first of all on a time
                    group itself, which `inspect` moves it to. The join after
                    `advance`, as what happens between two members follows how
                    the next one is started (namespace draft §69). The line-up
                    after the join: a timeline's question as the join is a
                    sequence's (namespace draft §140). A pool's strip and what
                    a press does to the clip before, ahead of the order its
                    clips play in, which it shares with a sequence (§168). */
                { "group",   { "mode", "takeover", "timeSource", "advance", "join", "joinLength", "joinCurve",
                               "lineUp", "strip", "earlier",
                               "selection", "play", "loops", "seed", "dca", "dcaCurve", "dcaOffset" } },
                { "range",   { "name", "in", "out", "loops" } },
                /*  A TRIGGER: what kind and whether it is on, then each kind's
                    rows in the order its message is read. A sound's first
                    (namespace draft §168, BRF): what it listens to, then the
                    level that presses and the lower one it must fall back
                    under - its two thresholds in the order a sound crosses
                    them. A MIDI event's `compare` after its `data`, a key's
                    and a deck's rows last, as they arrived (§74, §104). */
                { "trigger", { "kind", "enabled", "source", "startLevel", "resetLevel",
                               "address", "value", "port", "channel",
                               "type", "number", "data", "compare", "at", "key", "surface", "button" } },
            };

            return table;
        }

        /*  WHAT A ROW IS CALLED ON SCREEN when its own name is not what
            somebody reading it would call it. A short table: an entry is one
            the author asked for while using the panel, or two words the tree
            runs together in camelCase, which reads as code rather than as a
            question - and not a translation layer over the parameter table,
            which would go stale the day a row is added by somebody who never
            opens this file. A name that is not here keeps the tree's own word,
            so nothing can vanish by being forgotten. */
        const std::map<std::string, std::string>& labels()
        {
            static const std::map<std::string, std::string> table
            {
                { "play", "items to play" },
                //  A process cue's two ports (namespace draft §51).
                { "midiIn", "MIDI in" },
                { "midiOut", "MIDI out" },
                { "stopWhenDone", "stop when done" },
                { "andGo", "and Go" },
                //  The beat grid (namespace draft §122). Words mine, owed.
                { "quantise", "starts on" },
                { "bpm", "tempo" },
                { "followTempo", "follows the tempo" },
                //  A multichannel cue's two rows (namespace draft 156). Words mine, owed.
                { "multichannel", "plays" },
                { "matrixStart", "from matrix output" },
                { "beatsPerBar", "beats per bar" },
                { "shortName", "short name" },
                { "secondPress", "second press" },
                { "velocityFloor", "velocity floor" },
                { "releaseFade", "release fade" },
                { "initialLevel", "initial level" },
                /*  NOT "strip": a movie's strip is the row of its pictures at the
                    foot (§47, AAC), and a sampler member's is the fader or the
                    pad it is played from (namespace draft §49, ABI). */
                { "strip", "fader or pad" },
                { "rate", "speed" },
                { "rateMode", "speed mode" },
                //  Which stream starts later, then by how much (namespace draft §70, AON).
                { "delayBy", "delay by" },
                { "levelOn", "moves level" },
                { "rateOn", "moves speed" },
                /*  NOT "colour", which is the cue's tint in the list and is on
                    the same panel (namespace draft 35, VG). */
                { "paint", "colour on canvas" },
                /*  A FADE ON A PICTURE (§36, VS): the values it moves, as pairs. */
                { "video", "moves picture" },
                { "offsetX", "offset right" },
                { "offsetY", "offset up" },
                { "flipH", "flip horizontally" },
                { "flipV", "flip vertically" },
                { "curveLuma", "luminosity curve" },
                { "curveRed", "red curve" },
                { "curveGreen", "green curve" },
                { "curveBlue", "blue curve" },
                /*  ITS OWN ALPHA AND ITS KEY (namespace draft 61): the screen's
                    words are the implementer's, for the author (AKS). */
                { "useAlpha", "use its alpha" },
                { "keyColour", "key colour" },
                { "keyLevel", "key cut at" },
                { "keySoftness", "key softness" },
                { "keyInvert", "key turned round" },
                { "keySpill", "key spill" },
                /*  A TEXT CUE'S (namespace draft 61, AKS). */
                { "fontSize", "letter size" },
                { "alignV", "align vertically" },
                { "lineSpacing", "line spacing" },
                { "wrap", "wrap at" },
                { "outlineColour", "outline colour" },
                { "outlineBlur", "outline blur" },
                { "doh", "on Doh!" },
                /*  A MOVIE'S SOUND (namespace draft 37.5, WJ). */
                { "lockedTo", "locked to movie" },
                //  A movie at its end (§151.7, BKR): the picture stays, the cue holding.
                { "holdLast", "hold last frame" },
                /*  A CAPTURE'S INPUT AND A CUE'S INSERT (namespace draft §44):
                    the author's words, the rows' names kept apart from a
                    sound's `input` and `insert`. */
                { "videoInput", "input" },
                { "videoInsert", "insert" },
                { "dohRollback", "rollback" },
                /*  WHAT THE CUE'S DCA MARK CARRIES (namespace draft §50, ABT):
                    what the knob above its DCA's strip turns. */
                { "dcaCurve", "picture curve" },
                { "dcaOffset", "sound offset" },
                /*  A GROUP'S JOIN (namespace draft §69): the length and the
                    curve are a crossfade's. The words are the implementer's,
                    for the author. */
                { "joinLength", "crossfade length" },
                { "joinCurve", "crossfade curve" },
                /*  A TIMELINE'S LINE-UP (namespace draft §140): the toggle is the
                    author's, the words the implementer's, for the author. */
                { "lineUp", "line up plugin delays" },
                //  A SOUND'S RANGES, HOW THEY WRAP (§69, AOJ): the implementer's words, for the author.
                { "rangeJoin", "range wraps" },
                { "rangeJoinLength", "wrap crossfade" },
                //  A PAD ON THE LIVE TAKE (namespace draft §105, AZR): the implementer's words, for the author.
                { "take", "live take" },
                /*  A SOUND TRIGGER'S TWO LEVELS (namespace draft §168, BRF):
                    the implementer's words, for the author. Its `source` is
                    "listens to" in `inspectTrigger` alone - the same word is
                    a picture's row, where it means what the picture shows. */
                { "startLevel", "presses above" },
                { "resetLevel", "ready again below" },
            };

            return table;
        }

        bool named (const std::vector<std::string>& names, const std::string& name)
        {
            return std::find (names.begin(), names.end(), name) != names.end();
        }

        Field fieldFrom (const tree::Node& node, const std::string& name)
        {
            Field field;
            field.address = node.address;
            field.name = name;
            field.description = node.description();
            field.unit = node.unit();
            field.typeTags = node.typeTags;
            field.options = node.enumValues();
            field.hasMinimum = node.hasMinimum();
            field.hasMaximum = node.hasMaximum();
            field.minimum = node.minimum();
            field.maximum = node.maximum();

            /*  ASKED OF THE NODE AND NEVER OF A LIST OF NAMES: `ACCESS & write`
                is what makes a row a decision rather than a reading, so a row
                that becomes writable moves out of the fold by itself. */
            field.writable = (static_cast<int> (node.access)
                                & static_cast<int> (tree::Access::write)) != 0;

            field.boolean = node.typeTags == "T" || node.typeTags == "F";
            field.value = text (&node);

            /*  A LIST ROW READ WHOLE (namespace draft §47): `text` answers empty
                for one - four numbers have no single text - and a box showing
                nothing for a curve that has points was a box that lied. Its
                values in words, as it is typed. */
            if (node.values.size() > 1)
            {
                field.value.clear();

                for (const auto& value : node.values)
                    field.value += (field.value.empty() ? "" : " ") + text (value);
            }

            /*  A DECIDED NUMBER WITHOUT ITS LONG TAIL (namespace draft §47,
                AAB): what a dial turn, a fade or a sum left as 0.30000000000000004
                reads "0.3". The box still writes what is typed into it. */
            if (node.typeTags == "d")
                if (const auto sole = node.soleValue(); sole.has_value() && sole->type() == osc::Value::Type::float64)
                    field.value = shownNumber (sole->getFloat64(), node.unit());

            if (const auto found = labels().find (name); found != labels().end())
                field.label = found->second;
            else
                field.label = name;

            /*  WHICH CONTROL ASKS THIS BEST. Decided from the node wherever the
                node can say - a `T` row is a switch, a closed set of values is
                a choice - and NAMED only twice, where no property of a row
                could have said it: `loops`, where one integer carries three
                questions and no single control can put them, and `file`, where
                the value is a name on a disk and a machine can be asked to go
                and find it. Both send the same `node.set` a typed answer would.
                A read-only row is never composed: there is nothing to ask. */
            if (! field.writable)          field.control = Control::text;
            else if (field.boolean)        field.control = Control::toggle;
            else if (! field.options.empty()) field.control = Control::choice;
            else if (name == "loops")      field.control = Control::loopCount;
            else if (name == "file")       field.control = Control::file;
            else if (name == "target")     field.control = Control::cueRef;
            else if (name == "notes" || name == "words") field.control = Control::longText;
            else if (name == "curveShape" || name == "fallShape") field.control = Control::shape;   // §158
            else                           field.control = Control::text;

            return field;
        }

        void sortInto (std::vector<Field>& fields, const std::vector<std::string>& order)
        {
            /*  NAMED FIRST IN THE ORDER GIVEN, then everything else
                alphabetically: a row nobody has named turns up at the end of
                its own block rather than vanishing or leading. */
            std::stable_sort (fields.begin(), fields.end(),
                              [&order] (const Field& a, const Field& b)
                              {
                                  const auto at = [&order] (const std::string& name)
                                  {
                                      const auto found = std::find (order.begin(), order.end(), name);
                                      return found == order.end()
                                               ? order.size()
                                               : static_cast<std::size_t> (found - order.begin());
                                  };

                                  if (at (a.name) != at (b.name))
                                      return at (a.name) < at (b.name);

                                  return a.name < b.name;
                              });
        }

        /*  THE MEDIA ROW THAT DEPENDS ON THE SHOW RATHER THAN ON THE TABLE,
            decided after the scan because it needs a fact the scan has to have
            finished gathering: which outputs the rig declares. */
        void fitToTheRig (const tree::TreeSnapshot& snapshot, const std::string& cueId,
                          std::vector<Field>& decided)
        {
            /*  WHICH WAY THE CUE PLAYS (namespace draft 156, BMA): onto its
                direct out and its sends, as every audio cue, mixed down first
                when its file is wider than two - or to the matrix from a start
                channel, where a direct out says nothing. Each row greyed where
                it is the other way's. */
            const auto way = text (snapshot, "/godot/cue/" + cueId + "/multichannel");

            for (auto& field : decided)
            {
                if (field.name == "multichannel")
                {
                    if (field.writable)
                        field.choices = { { "off", "to its direct out and sends" },
                                          { "mixdown", "mixed down, to its direct out and sends" },
                                          { "matrix", "to the matrix" } };

                    continue;
                }

                if (field.name == "matrixStart")
                {
                    field.applies = field.applies && way == "matrix";
                    continue;
                }

                if (field.name != "directOut")
                    continue;

                field.applies = field.applies && way != "matrix";
                field.control = Control::busRef;

                /*  EMPTY IS A CHOICE AND NOT AN ABSENCE. No direct out is
                    what every cue is until somebody picks one, and it has to
                    be possible to go back to. */
                field.choices.push_back ({ "", "(none)" });

                /*  THE DIRECT OUTS ONLY. `bus/kind`'s own description says the
                    word decides which menu a bus appears in: a mix channel is
                    reached through a send, at a level, which is the whole
                    difference between the two.

                    AND EVERY ONE OF THEM, marked rather than filtered (PRD
                    3.9b, amended 2026-09-22): an output that is busy is
                    exactly the one somebody is deciding about, and leaving it
                    out would remove the decision instead of informing it. */
                const auto outputs = readOutputs (snapshot);
                const auto marks = readOutMarks (snapshot, cueId, outputs);

                std::size_t at = 0;

                for (const auto& row : outputs)
                {
                    if (row.kind != "direct")
                        continue;

                    const auto name = row.name.empty() ? row.id : row.name;

                    /*  The marks are the direct outs in the same order, so
                        they walk in step rather than being looked up. */
                    field.choices.push_back (
                        { row.id, at < marks.size()
                                    ? markedLabel (name, row.widthWord(), marks[at])
                                    : name + " · " + row.widthWord() });

                    ++at;
                }
            }
        }

        /*  WHAT THE TWO NUMBERS ON A MIDI CUE ARE FOR, which depends entirely
            on the type and which the panel used to leave somebody to know.

            The author, looking at it: *"There are two number fields in the
            MIDI cue."* They are `number` and `data`, and neither word means
            anything at the keyboard: for a note-on they are the NOTE and the
            VELOCITY, for a control change the CONTROLLER and its VALUE, for a
            program change the program and nothing at all. The row names are
            right - one row carries the payload whatever the payload is, which
            is what stops a bend needing a second place for a number to be
            wrong - and what was missing is the panel saying which is which.

            SO THE LABEL FOLLOWS THE TYPE, and what the type ignores is GREYED
            rather than hidden (the inspector's rule throughout): an
            absence reads as "this program cannot do that", which is the wrong
            thing to say about a field that would work perfectly well if the
            type above it were different.

            The table is `midi::build`'s own, read off it rather than guessed:
            pitch bend is fourteen bits in `data` and has no `number`, program
            change carries its program in `number` and has no `data`, channel
            pressure is the other way round, and sysex uses neither and not the
            channel either. */
        void nameTheNumbers (std::vector<Field>& decided)
        {
            std::string type = "noteOn";

            for (const auto& field : decided)
                if (field.name == "type" && ! field.value.empty())
                    type = field.value;

            const auto note = type == "noteOn" || type == "noteOff" || type == "aftertouch";
            const auto control = type == "controlChange";
            const auto program = type == "programChange";
            const auto bend = type == "pitchBend";
            const auto pressure = type == "channelPressure";
            const auto system = type == "sysex";

            for (auto& field : decided)
            {
                if (field.name == "data1")
                {
                    field.label = note ? "note" : control ? "controller"
                                : program ? "program" : "data1";
                    field.applies = note || control || program;
                }
                else if (field.name == "data2")
                {
                    field.label = note && type != "aftertouch" ? "velocity"
                                : type == "aftertouch" || pressure ? "pressure"
                                : control ? "value" : bend ? "bend" : "data2";
                    field.applies = ! program && ! system;
                }
                else if (field.name == "sysex")
                {
                    field.applies = system;
                }
                else if (field.name == "fadeTo" || field.name == "fadeTime" || field.name == "fadeCurve")
                {
                    //  A value that is a value fades (§100): a controller, a pressure, a bend.
                    field.applies = control || pressure || bend || type == "aftertouch";

                    if (field.name == "fadeTo")
                        field.label = "fade to";
                    else if (field.name == "fadeTime")
                        field.label = "fade time";
                    else
                        field.label = "fade curve";
                }
                else if (field.name == "channel")
                {
                    field.applies = ! system;
                }
            }
        }

        /*  WHAT A FADE'S TWO SWITCHES LEAVE ALONE (namespace draft §22.7):
            the level and its drawn curve while `levelOn` is off, the speed
            while `rateOn` is. Greyed and never hidden - the inspector's
            rule - so turning a switch on finds its row where it already was.
            The curve is the shape of both, and greyed only with neither on. */
        void greyWhatAFadeLeavesAlone (std::vector<Field>& decided, const std::string& aim)
        {
            auto levelOn = true;
            auto rateOn = false;

            /*  AND WHAT ITS TARGET DOES NOT READ (namespace draft §94): a
                picture moves by its `video` pairs alone (§36.5), so its level,
                speed and curve rows say nothing; a sound reads no pairs. */
            const auto picture = aim == "video";

            for (const auto& field : decided)
            {
                if (field.name == "levelOn")
                    levelOn = field.value != "false";
                else if (field.name == "rateOn")
                    rateOn = field.value == "true";
            }

            /*  ITS SHAPES AND ITS LAW (namespace draft §158): the intensity
                only for a parametric curve, the drawing only for a custom one;
                the falling rows only once somebody says the falling side is
                its own; the law only for a level. Words mine, owed. */
            std::string curve = "linear", fall = "same";

            for (const auto& field : decided)
            {
                if (field.name == "curve" && ! field.value.empty())
                    curve = field.value;
                else if (field.name == "fallCurve" && ! field.value.empty())
                    fall = field.value;
            }

            const auto shaped = levelOn || rateOn || picture;

            static const std::map<std::string, std::string> shapeWords
            {
                { "same", "as it rises" }, { "linear", "Linear" }, { "sCurve", "S-curve" },
                { "parametric", "Parametric" }, { "custom", "Custom" },
                { "dB", "Decibels" }, { "slider", "Slider (QLab's)" }, { "gain", "Gain (QLab's Linear)" },
            };

            const auto worded = [] (Field& field)
            {
                if (! field.writable || field.options.empty())
                    return;

                field.choices.clear();

                for (const auto& option : field.options)
                {
                    const auto found = shapeWords.find (option);
                    field.choices.emplace_back (option, found != shapeWords.end() ? found->second : option);
                }
            };

            for (auto& field : decided)
            {
                if (field.name == "level" || field.name == "points")
                    field.applies = levelOn && ! picture;
                else if (field.name == "levelOn" || field.name == "rateOn")
                    field.applies = ! picture;
                else if (field.name == "rate")
                    field.applies = rateOn && ! picture;
                else if (field.name == "curve")
                {
                    field.applies = shaped;
                    field.label = "shape";
                    worded (field);
                }
                else if (field.name == "curveIntensity")
                {
                    field.applies = shaped && curve == "parametric";
                    field.label = "intensity";
                }
                else if (field.name == "curveShape")
                {
                    field.applies = shaped && curve == "custom";
                    field.label = "drawn";
                    field.control = Control::shape;
                }
                else if (field.name == "fallCurve")
                {
                    field.applies = shaped;
                    field.label = "falling";
                    worded (field);
                }
                else if (field.name == "fallIntensity")
                {
                    field.applies = shaped && fall == "parametric";
                    field.label = "falling intensity";
                }
                else if (field.name == "fallShape")
                {
                    field.applies = shaped && fall == "custom";
                    field.label = "falling drawn";
                    field.control = Control::shape;
                }
                else if (field.name == "law")
                {
                    field.applies = levelOn && ! picture;
                    field.label = "law";
                    worded (field);
                }
                else if (field.name == "video")
                    field.applies = picture || aim.empty();
            }
        }

        /*  WHAT A TRANSPORT CUE'S VERB DOES, in words, and WHAT IT LEAVES ALONE
            greyed (2026-10-05, namespace draft §27): the slice only for
            advance, the curve and the length only for a fade, "and Go" only
            for a jump. Greyed and never hidden, the fade's rule, so changing
            the verb finds each row where it was. The stored words are the
            tree's; a verb added later keeps its own word in the menu. */
        void wordTheVerb (std::vector<Field>& decided)
        {
            static const std::map<std::string, std::string> words
            {
                { "hard", "stop at once" },
                { "fade", "fade out and stop" },
                { "afterMember", "stop after this member" },
                { "afterIteration", "stop after this round" },
                { "advance", "advance to the next slice" },
                { "record", "Rec on the take" },
                { "loop", "Loop on the take" },
                { "overdub", "Overdub on the take" },
                { "clear", "Clear the take" },
                { "enable", "enable the target for this run" },
                { "disable", "disable the target for this run" },
                { "jump", "jump standby to the target" },
                { "tempo", "set the beat grid's tempo" },
            };

            std::string verb = "hard";

            for (auto& field : decided)
            {
                if (field.name != "verb")
                    continue;

                verb = field.value.empty() ? std::string ("hard") : field.value;

                if (field.writable && ! field.options.empty())
                {
                    field.choices.clear();

                    for (const auto& option : field.options)
                    {
                        const auto found = words.find (option);
                        field.choices.emplace_back (option, found != words.end() ? found->second : option);
                    }
                }
            }

            for (auto& field : decided)
            {
                if (field.name == "range")
                    field.applies = verb == "advance";
                else if (field.name == "curve")
                    field.applies = verb == "fade";
                //  A length is a fading stop's or a tempo ramp's; a shape the ramp's alone (namespace draft §123, BEL).
                else if (field.name == "duration")
                    field.applies = verb == "fade" || verb == "tempo";
                else if (field.name == "shape")
                    field.applies = verb == "tempo";
                else if (field.name == "andGo")
                    field.applies = verb == "jump";
                else if (field.name == "thenNext")
                {
                    //  The vamp's next cue as its loop ends (namespace draft §100, AYN). Words mine, owed.
                    field.applies = verb == "advance";
                    field.label = "then GO next";
                }
                //  The tempo verb moves the grid and aims at nothing (namespace draft §122, BED).
                else if (field.name == "bpm" || field.name == "beatsPerBar")
                    field.applies = verb == "tempo";
                else if (field.name == "target")
                    field.applies = verb != "tempo";
            }
        }

        /*  A TIMECODE CUE IN WORDS (namespace draft §59, TC.8 - the words were
            the implementer's and the author accepted them as offered,
            2026-10-12, and they are model/Timecode.h's): its three rows named
            as somebody asks them, the format a menu of the two codes saying
            what carries each, the start shown as a reader shows it at the
            show's rate, and a length of nought - a code that runs until it is
            stopped (AHB) - saying so in the box rather than showing a nought
            that reads as "no time at all". That word stands in as Doh!'s
            rollback does: greyed, and committed unchanged it writes nothing;
            a number typed gives the code a length.

            ASKED BY NAME AND ONLY FOR THIS KIND: `format` is a plugin's row
            too, and the label table above is read for every kind. */
        void wordTheCode (const tree::TreeSnapshot& snapshot, std::vector<Field>& decided)
        {
            const auto rate = text (snapshot, "/godot/sync/frameRate");

            for (auto& field : decided)
            {
                if (field.name == "format")
                {
                    field.label = timecodeWords::format;

                    if (! field.writable || field.options.empty())
                        continue;

                    /*  The node's own values, worded - a format the engine
                        grows later keeps its stored word in the menu, as a
                        verb does. */
                    field.choices.clear();

                    for (const auto& option : field.options)
                    {
                        auto word = option;

                        for (const auto& [stored, said] : formatChoices())
                            if (stored == option)
                                word = said;

                        field.choices.emplace_back (option, word);
                    }
                }
                else if (field.name == "from")
                {
                    field.label = timecodeWords::startsAt;

                    if (! field.mixed)
                        field.value = shownLabel (field.value, rate);
                }
                else if (field.name == "length")
                {
                    field.label = timecodeWords::runsFor;

                    if (const auto seconds = osc::parseDouble (field.value);
                        ! field.mixed && seconds.has_value() && ! (*seconds > 0.0))
                    {
                        field.value.clear();
                        field.placeholder = timecodeWords::untilStopped;
                    }
                }
            }
        }

        /*  A CLOSED SET OF STORED WORDS AS A MENU OF SAID ONES: the node's own
            values, each worded where the table knows it, so a value the engine
            grows later keeps its stored word in the menu, as a verb does. */
        void wordTheOptions (Field& field, const std::vector<std::pair<std::string, std::string>>& said)
        {
            if (! field.writable || field.options.empty())
                return;

            field.choices.clear();

            for (const auto& option : field.options)
            {
                auto word = option;

                for (const auto& [stored, shown] : said)
                    if (stored == option)
                        word = shown;

                field.choices.emplace_back (option, word);
            }
        }

        /*  WHERE A CUE STARTS ON THE BEAT GRID (namespace draft §122, BEB), in
            words: the stored words are the grid's, the said ones a person's. */
        void wordTheQuantise (std::vector<Field>& decided)
        {
            static const std::vector<std::pair<std::string, std::string>> said
            {
                { "none", "at once" },
                { "beat", "the next beat" },
                { "bar", "the next bar" },
                { "2bars", "the next 2 bars" },
                { "4bars", "the next 4 bars" },
                { "8bars", "the next 8 bars" },
            };

            for (auto& field : decided)
                if (field.name == "quantise")
                    wordTheOptions (field, said);
        }

        /*  WHAT A CODE ASKS OF THIS CUE (namespace draft §60): whether it is a
            MEMBER of a time group - a sound, a picture or a group whose parent
            is one, and in its members and not its header or footer, which are
            the group's own and no code starts - and then which source its time
            is read under, the group's `timeSource` or the table's `ltc`; and
            whether it IS a time group, which is asked where it follows. Read
            once, for the words, the greying and the order alike. */
        struct CodeAsks
        {
            bool member = false;
            bool group = false;
            std::string source;
        };

        CodeAsks whatACodeAsks (const tree::TreeSnapshot& snapshot, const std::string& cueId,
                                const std::string& kind, const std::vector<Field>& decided)
        {
            CodeAsks asks;

            if (kind != "media" && kind != "video" && kind != "group")
                return asks;

            const auto base = "/godot/cue/" + cueId + "/";
            const auto parent = text (snapshot, base + "parent");
            const auto parentBase = "/godot/cue/" + parent + "/";

            asks.member = text (snapshot, base + "role") == "member" && ! parent.empty()
                            && cue::isTimeGroup (cue::GroupMode { text (snapshot, parentBase + "mode"), {} });

            for (const auto& field : decided)
                if (field.name == "mode")
                    asks.group = kind == "group" && cue::isTimeGroup (cue::GroupMode { field.value, {} });

            if (asks.member)
            {
                asks.source = text (snapshot, parentBase + "timeSource");

                if (asks.source.empty())
                    asks.source = "ltc";
            }

            return asks;
        }

        /*  A TIME GROUP AND ITS MEMBERS IN WORDS (namespace draft §60, TG.10 -
            the implementer's words, accepted by the author as offered, and
            model/Timecode.h's): the group's source is what it "follows", LTC
            in, MTC in or the clock; a member "starts at" its time, shown as
            the list shows it - with its semicolon at drop-frame - and its
            "chase" is a menu of the four ways it keeps up. Worded on every
            sound, picture and group that carries the rows, greyed or not, so
            a cue moved into a time group finds its rows already named.

            ASKED BY NAME AND ONLY FOR THESE KINDS: a clock trigger has an `at`
            too, which is the trigger's and is not a member's time. */
        void wordTheTime (const tree::TreeSnapshot& snapshot, const std::string& kind, const CodeAsks& asks,
                          std::vector<Field>& decided)
        {
            if (kind != "media" && kind != "video" && kind != "group")
                return;

            const auto rate = text (snapshot, "/godot/sync/frameRate");

            for (auto& field : decided)
            {
                if (field.name == "at")
                {
                    field.label = timeGroupWords::startsAt;

                    if (! field.mixed)
                        field.value = memberTime (field.value, asks.source, rate);
                }
                else if (field.name == "chase")
                {
                    field.label = timeGroupWords::chase;
                    wordTheOptions (field, chaseChoices());
                }
                else if (field.name == "timeSource")
                {
                    field.label = timeGroupWords::follows;
                    wordTheOptions (field, timeSourceChoices());
                }
            }
        }

        /*  WHICH PORT A MIDI CUE SENDS ON, as a menu rather than as the eight
            characters of an identifier typed by hand.

            AN IDENTIFIER AND NOT A NAME, which is the row's own rule and the
            reason moving an interface is cheap: the cue names the port, the
            port names the cable, and only the second changes when somebody
            re-patches. So the menu's key is the identifier the row stores and
            its label is what a person reads. */
        void aimAtAPort (const tree::TreeSnapshot& snapshot, std::vector<Field>& decided)
        {
            const auto ports = readPorts (snapshot);

            if (ports.empty())
                return;

            /*  AND A PROCESS CUE'S TWO (namespace draft §51, PC.3): where its
                patch hears MIDI and where it sends it. */
            for (auto& field : decided)
            {
                if ((field.name != "port" && field.name != "midiIn" && field.name != "midiOut") || ! field.writable)
                    continue;

                field.control = Control::portRef;
                field.choices = portChoices (ports);
            }
        }

        /** The cue a row's address is under: `/godot/cue/<id>/<row>`. */
        std::string cueIdOf (const std::string& address)
        {
            const std::string head = "/godot/cue/";

            if (address.rfind (head, 0) != 0)
                return {};

            const auto end = address.find ('/', head.size());
            return address.substr (head.size(), end == std::string::npos ? std::string::npos : end - head.size());
        }

        /*  A CUE'S OWN MESSAGE as the rollback field is typed - the engine's
            `cue::spellMessageOf`, read through the door. */
        std::string spellMessage (const tree::TreeSnapshot& snapshot, const std::string& cueId)
        {
            const auto base = "/godot/cue/" + cueId + "/";
            const auto kind = text (snapshot, base + "kind");

            if (kind == "osc")
                return text (snapshot, base + "address") + " " + text (snapshot, base + "value");

            if (kind != "midi")
                return {};

            const auto or_ = [&snapshot, &base] (const char* name, const char* fallback)
            {
                const auto value = text (snapshot, base + name);
                return value.empty() ? std::string (fallback) : value;
            };

            const auto type = or_ ("type", "noteOn");

            if (type == "sysex")
                return "sysex " + text (snapshot, base + "sysex");

            const auto channel = or_ ("channel", "1");

            if (type == "programChange")
                return type + " " + channel + " " + or_ ("data1", "0");

            if (type == "channelPressure" || type == "pitchBend")
                return type + " " + channel + " " + or_ ("data2", "0");

            return type + " " + channel + " " + or_ ("data1", "0") + " " + or_ ("data2", "0");
        }

        /*  WHAT DOH! DOES WITH WHAT THIS CUE SENT (PRD §3.32; the author,
            2026-10-01: "a default per device that can be overriden at cue
            level"), in words. The row stays the enum the node declares -
            `device`, `takeBack`, `leave`, written as they are - and the menu
            says what each means, the first naming what the cue's device says
            NOW: an OSC cue's by its address, through `deviceOf` - the engine's
            own resolver, longest prefix and the smallest identifier on a tie -
            and a MIDI cue's by its port. Read as the engine reads it: only the
            exact word takes back, and no device leaves. The words are the
            author's (2026-10-02): "Undo(h)" for `takeBack` and "Meh" for
            `leave` - the stored words do not change. */
        void wordTheDoh (const tree::TreeSnapshot& snapshot, const std::string& kind,
                         std::vector<Field>& decided)
        {
            const auto valueOf = [&decided] (const char* name)
            {
                for (const auto& field : decided)
                    if (field.name == name)
                        return field.value;

                return std::string {};
            };

            for (auto& field : decided)
            {
                if (field.name != "doh" || ! field.writable)
                    continue;

                auto deviceTakesBack = false;

                if (kind == "osc")
                {
                    const auto devices = readDevices (snapshot);
                    const auto deviceId = deviceOf (valueOf ("address"), devices);

                    for (const auto& row : devices)
                        if (row.id == deviceId)
                            deviceTakesBack = row.doh == "takeBack";
                }
                else
                {
                    const auto portId = valueOf ("port");

                    for (const auto& row : readPorts (snapshot))
                        if (row.id == portId)
                            deviceTakesBack = row.doh == "takeBack";
                }

                field.choices = { { "device", deviceTakesBack ? "as the device (Undo(h))"
                                                               : "as the device (Meh)" },
                                  { "takeBack", "Undo(h)" },
                                  { "leave", "Meh" } };
                break;
            }

            /*  AND THE ROLLBACK UNDER IT (2026-10-03, OV-OX): live under Undo(h)
                only - Meh never reads it, so it is greyed there, not hidden -
                and an empty box shows what the Doh would send: the device's
                general go-back command, else the previous command. */
            const auto own = valueOf ("doh");
            auto deviceId = std::string {};
            auto general = std::string {};
            auto deviceTakesBack = false;

            if (kind == "osc")
            {
                const auto devices = readDevices (snapshot);
                deviceId = deviceOf (valueOf ("address"), devices);

                for (const auto& row : devices)
                    if (row.id == deviceId)
                    {
                        deviceTakesBack = row.doh == "takeBack";
                        general = row.dohRollback;
                    }
            }
            else
            {
                deviceId = valueOf ("port");

                for (const auto& row : readPorts (snapshot))
                    if (row.id == deviceId)
                    {
                        deviceTakesBack = row.doh == "takeBack";
                        general = row.dohRollback;
                    }
            }

            const auto takesBack = own == "takeBack" || (own != "leave" && deviceTakesBack);

            for (auto& field : decided)
            {
                if (field.name != "dohRollback")
                    continue;

                field.applies = takesBack;

                if (field.value.empty() && ! field.mixed)
                    field.placeholder = ! general.empty()
                                          ? general
                                          : previousCommand (snapshot, kind, deviceId, cueIdOf (field.address));
            }
        }

        /*  WHICH DCA A CUE ANSWERS TO, as a menu rather than as the eight
            characters of an identifier typed by hand: the port row's shape, and
            for its reason - the row stores the identifier, a person reads the
            name, and a DCA renamed must leave every cue marked with it marked.

            ALWAYS A MENU, even before the show has a DCA, when it offers
            "(none)" alone. Unlike the device line, the row is there anyway on
            every media cue, group and fade; the question is only how it is
            asked, and a box would take any eight characters typed from memory -
            a mark naming a DCA that is not there is a warning when the show is
            checked, not a refusal at the door - where a menu of one entry says
            what is true: there is nothing to assign it to yet.

            A SECOND SCAN, and only for a cue that has the row: `readDcas` walks
            the tree its own way, for the reason `fitToTheRig` reads the outputs
            through `readOutputs` rather than gathering them in the scan above. */
        void aimAtADca (const tree::TreeSnapshot& snapshot, std::vector<Field>& decided)
        {
            for (auto& field : decided)
            {
                if (field.name != "dca" || ! field.writable)
                    continue;

                field.control = Control::dcaRef;
                field.choices = dcaChoices (readDcas (snapshot));
                return;
            }
        }

        /*  WHICH STRIP A SAMPLER MEMBER IS PLAYED FROM, as a menu of the
            show's faders and pads that says what each one carries - another
            member of this group, what the list put there before, or free
            (author, 2026-09-25). The words are `stripChoices`'; the rows they
            come from are the engine's. */
        void offerTheStrips (const tree::TreeSnapshot& snapshot, const std::string& cueId,
                             std::vector<Field>& decided)
        {
            for (auto& field : decided)
            {
                if (field.name != "strip" || ! field.writable)
                    continue;

                field.control = Control::stripRef;
                field.choices = stripChoices (snapshot, cueId);
                return;
            }
        }

        /*  WHAT A MIC CUE TAKES AND WHAT IT PLAYS THROUGH (Phase 9b), as two
            menus of what the show declares - its named inputs and its rack
            channels - rather than eight characters typed from memory. The rows
            store identifiers and a person reads names, as for a DCA: renaming
            an input must leave every mic cue on it where it was. Each item
            says the fact the other menu has to agree with - an input's width,
            a channel's class - since a mono channel cannot take a stereo line
            and the run would fail saying so. Always menus, even before the
            show has any, when "(none)" alone says what is true. */
        /*  WHICH CANVAS A VIDEO CUE IS LAID ONTO (Phase 8a), as a menu of the
            show's canvases with their sizes, for the DCA's reason: the row
            stores the identifier and a person reads the name. Always a menu,
            "(none)" alone before the show has a canvas. */
        void offerTheCanvases (const tree::TreeSnapshot& snapshot, std::vector<Field>& decided)
        {
            for (auto& field : decided)
            {
                if (! field.writable)
                    continue;

                if (field.name == "canvas")
                {
                    field.control = Control::canvasRef;
                    field.choices = canvasChoices (readCanvases (snapshot));
                }
                else if (field.name == "videoInput")
                {
                    //  A CAPTURE'S INPUT (§44, YC), from the show's video inputs.
                    field.control = Control::videoInputRef;
                    field.choices = videoInputChoices (readVideoInputs (snapshot));
                }
                else if (field.name == "videoInsert")
                {
                    //  AND THE INSERT ITS PICTURE GOES THROUGH (§44, YE).
                    field.control = Control::videoInsertRef;
                    field.choices = videoInsertChoices (readVideoInserts (snapshot));
                }
            }
        }

        /*  WHICH MOVIE A SOUND IS LOCKED TO (namespace draft 37.5, WJ), as a
            menu of the show's movies, "not locked" first; and while it is,
            what the movie leads - its start offset and speed - drawn but not
            typed into, since the engine would refuse it as locked-to-movie. */
        /*  WHAT EVERY CUE OF A SELECTION WOULD READ ALIKE, read once for all
            of them. The movie menu is the show's movies whichever sound asks,
            and building it is a walk of every cue's rows: once per sound, six
            hundred picked with ctrl/⌘-A made that walk seventy-five times a
            pass (2026-10-20). One cue inspected alone fills it for itself. */
        struct Shared
        {
            std::optional<std::vector<std::pair<std::string, std::string>>> movies;
        };

        std::vector<std::pair<std::string, std::string>> movieChoices (const tree::TreeSnapshot& snapshot)
        {
            std::vector<std::pair<std::string, std::string>> choices { { "", "not locked" } };
            constexpr std::string_view prefix = "/godot/cue/";

            for (const auto* node : snapshot.under (prefix))
            {
                constexpr std::string_view suffix = "/source";
                const std::string_view address = node->address;

                if (address.size() <= prefix.size() + suffix.size()
                      || address.substr (address.size() - suffix.size()) != suffix || text (node) != "movie")
                    continue;

                const auto id = std::string (address.substr (prefix.size(), address.size() - prefix.size() - suffix.size()));
                const auto number = text (snapshot, "/godot/cue/" + id + "/number");
                const auto name = shownCueName (snapshot, id);
                choices.push_back ({ id, (number.empty() ? std::string {} : number + "  ") + (name.empty() ? id : name) });
            }

            return choices;
        }

        void offerTheMovies (const tree::TreeSnapshot& snapshot, Shared& shared, std::vector<Field>& decided)
        {
            Field* lock = nullptr;

            for (auto& field : decided)
                if (field.name == "lockedTo")
                    lock = &field;

            if (lock == nullptr)
                return;

            if (lock->writable)
            {
                lock->control = Control::movieRef;

                if (! shared.movies.has_value())
                    shared.movies = movieChoices (snapshot);

                lock->choices = *shared.movies;
            }

            if (lock->value.empty() || lock->mixed)
                return;

            for (auto& field : decided)
                if (field.name == "startOffset" || field.name == "rate" || field.name == "delay" || field.name == "delayBy")
                {
                    field.writable = false;
                    field.description = "Locked to its movie, which leads: " + field.description;
                }
        }

        void offerTheInputsAndChannels (const tree::TreeSnapshot& snapshot, std::vector<Field>& decided)
        {
            for (auto& field : decided)
            {
                if (! field.writable)
                    continue;

                if (field.name == "input")
                {
                    field.control = Control::inputRef;
                    field.choices = { { "", "(none)" } };

                    for (const auto& input : readInputs (snapshot))
                        field.choices.push_back ({ input.id, input.name + " \xc2\xb7 "
                                                                + input.widthWord()
                                                                + (input.width > 1 ? ", inputs " : ", input ")
                                                                + input.channelWord() });
                }
                else if (field.name == "channel")
                {
                    /*  THE AUTHOR'S WORD FOR IT (namespace draft §105, 2026-10-22):
                        "channel" alone did not say it was the rack of plugins
                        the cue plays through. Here and not in labels(), which a
                        MIDI cue's and a trigger's channel read too. */
                    field.label = "FX rack";
                    field.control = Control::channelRef;
                    field.choices = { { "", "(none)" } };

                    /*  NOT AN AUX (namespace draft §93): a mic cue plays through
                        a channel of its own, and an aux is fed by sends. */
                    for (const auto& channel : readRack (snapshot).channels)
                        if (! channel.aux)
                            field.choices.push_back ({ channel.id, channel.name + " \xc2\xb7 "
                                                                      + channel.classWord() });
                }
                else if (field.name == "take")
                {
                    /*  THE TAKE A PAD PLAYS (namespace draft §105, AZR): every
                        rack channel that records one, by name. */
                    field.control = Control::channelRef;
                    field.choices = { { "", "(none - its file)" } };

                    for (const auto& channel : readRack (snapshot).channels)
                        if (channel.samples() && ! channel.aux)
                            field.choices.push_back ({ channel.id, channel.name + " \xc2\xb7 take" });
                }
                else if (field.name == "aux")
                {
                    /*  THE AUX A FADE MOVES (namespace draft §93), instead of a
                        cue: every aux of the show, by name. */
                    field.control = Control::channelRef;
                    field.choices = { { "", "(none)" } };

                    for (const auto& channel : readRack (snapshot).channels)
                        if (channel.aux)
                            field.choices.push_back ({ channel.id, channel.name + " \xc2\xb7 "
                                                                      + channel.classWord() });
                }
            }
        }

        /*  A GROUP AS A MENU READS IT: number and name, as its row does, else
            whichever of the two it has, else its identifier. */
        std::string groupLabel (const tree::TreeSnapshot& snapshot, const std::string& groupId)
        {
            const auto base = "/godot/cue/" + groupId + "/";
            const auto number = text (snapshot, base + "number");
            const auto name = text (snapshot, base + "name");

            if (! number.empty() && ! name.empty())
                return number + " " + name;

            if (! name.empty())
                return name;

            return number.empty() ? groupId : number;
        }

        /*  WHICH GROUP'S HEADER GETS THIS CUE READY, as a menu of the groups
            around it rather than a box wanting an identifier typed from memory
            (namespace draft §30, decision QZ - the author: "I could not see a
            header/preset toggle in the cues").

            THE PARENTS, WALKED UP AS THE TREE NAMES THEM: a header's or a
            footer's cue has its group as parent too, and the engine prepares a
            preset wherever under the group it sits, so they are offered the
            same groups a member is. Innermost first, the order the ctrl/⌘-arrows
            step them in, and bounded as the new-cue lists' walk is.

            A VALUE NAMING NO GROUP AROUND IT is kept as an item of its own and
            said to be one - a mark the engine ignores with a warning, which
            the menu would otherwise show as nothing picked, a different and
            wrong sentence. */
        void offerTheGroupsAround (const tree::TreeSnapshot& snapshot, const std::string& cueId,
                                   std::vector<Field>& decided)
        {
            for (auto& field : decided)
            {
                if (field.name != "preset" || ! field.writable)
                    continue;

                field.control = Control::groupRef;
                field.choices = { { "", "not prepared ahead" } };

                auto at = text (snapshot, "/godot/cue/" + cueId + "/parent");

                for (int depth = 0; depth < 64 && ! at.empty(); ++depth)
                {
                    if (text (snapshot, "/godot/cue/" + at + "/kind") != "group")
                        break;

                    field.choices.push_back ({ at, groupLabel (snapshot, at) });
                    at = text (snapshot, "/godot/cue/" + at + "/parent");
                }

                const auto& value = field.value;
                const auto known = std::any_of (field.choices.begin(), field.choices.end(),
                                                [&value] (const auto& choice) { return choice.first == value; });

                if (! known)
                    field.choices.push_back ({ value, groupLabel (snapshot, value) + " (not a group it is in)" });

                return;
            }
        }

        /*  WHAT ONLY A HAND ON A STRIP ASKS, greyed where no hand can reach it
            (PRD §3.27). A media cue carries the sampler rows whatever group it
            is in, and they mean something only on a MEMBER of a SAMPLER group:
            anywhere else nothing presses it. Greyed and never hidden - the
            inspector's rule - so a designer who moves a cue into a sampler
            group finds the rows where they already saw them.

            A HEADER'S CUES ARE NOT MEMBERS, though the tree names the group as
            their parent: a header is the group's preparation, fired when it
            starts, and no strip ever holds one. So the cue's `role` is asked as
            well as its parent's `mode`.

            AND TWO THAT DEPEND ON THE ROWS BESIDE THEM. A second press cannot
            reach a hold clip - the hand holding it is still down - so
            `secondPress` means nothing under `release = hold`. And the floor is
            the bottom of the velocity and pressure scale, so it means nothing
            with both of those off.

            A group's `takeover` is the same idea from the other side: what
            arming this group does to the sampler groups already armed, which is
            a question only a sampler group is ever asked. */
        void greyWhatOnlyAHandAsks (const tree::TreeSnapshot& snapshot, const std::string& cueId,
                                    const std::string& kind, std::vector<Field>& decided)
        {
            const auto valueOf = [&decided] (const std::string& name)
            {
                for (const auto& field : decided)
                    if (field.name == name)
                        return field.value;

                return std::string {};
            };

            if (kind == "group")
            {
                const cue::GroupMode mode { valueOf ("mode"), valueOf ("advance") };
                const auto sampler = cue::isSampler (mode);

                /*  A POOL (namespace draft §168) is the hand's too: its strip
                    and what a press does to the clip before are its questions
                    alone, and of a round's rows it is asked only how its clips
                    are ordered and from which seed - it plays one per press,
                    for as long as its bank is armed. */
                const auto pool = cue::isPool (mode);

                for (auto& field : decided)
                {
                    if (field.name == "takeover")
                        field.applies = sampler;
                    else if (field.name == "strip" || field.name == "earlier")
                        field.applies = pool;
                    else if (pool && (field.name == "selection" || field.name == "seed"))
                        field.applies = true;
                    else if ((sampler || pool) && named (roundRows, field.name))
                        field.applies = false;
                }

                return;
            }

            //  A sound's and a picture's alike (namespace draft §49).
            if (kind != "media" && kind != "video")
                return;

            /*  THE PARENT'S MODE, read where it lives. A cue at the top of a
                list has a parent with no `mode` row at all, which is not a
                sampler group and greys the rows as it should. */
            const auto base = "/godot/cue/" + cueId + "/";
            const auto parent = text (snapshot, base + "parent");
            const auto member = text (snapshot, base + "role") == "member";
            const auto pressable = member && ! parent.empty()
                                     && cue::isSampler (cue::GroupMode { text (snapshot, "/godot/cue/" + parent + "/mode"),
                                                                         {} });

            const auto holds = valueOf ("release") == "hold";
            const auto scaled = valueOf ("velocity") == "true" || valueOf ("pressure") == "true";

            for (auto& field : decided)
            {
                if (! named (samplerRows, field.name))
                    continue;

                if (field.name == "secondPress")
                    field.applies = pressable && ! holds;
                else if (field.name == "velocityFloor")
                    field.applies = pressable && scaled;
                else
                    field.applies = pressable;
            }
        }

        /*  A POOL HIDES WHAT IT NEVER USES - THE AUTHOR'S EXCEPTION TO "GREYED,
            NEVER HIDDEN", FOR POOLS ALONE (namespace draft §168; the author,
            2026-12-15: "Hide them on a pool").

            Every other group keeps the house rule: a row its mode does not
            ask is greyed where it stands, so a designer who changes the mode
            finds it where they last saw it. A pool is not a group anybody
            turns into a sequence and back - it is a bank's one strip holding
            several clips, pressed by a hand - and its panel was a column of
            greyed questions it can never be asked, its own few lost among
            them. So it shows what a pool is asked: what it is, its mode, its
            strip, what a press does to the clip before, the order its clips
            play in and from which seed, its DCA, its rows in the list and
            its details. Hidden: the whole of "when" (a hand starts it, never
            a wait or the grid), a bank's takeover, a time group's clock and a
            member's time on it, how a sequence advances, joins and lines up,
            how many it plays and how many rounds, and the three folds - the
            list's own state, kept by a click on the row. The Timeline door
            at the head goes too (`openersFor`'s caller). */
        const std::vector<std::string> poolNeverAsks { "preWait", "quantise", "duration", "postWait",
                                                       "takeover", "timeSource", "advance", "join", "joinLength",
                                                       "joinCurve", "lineUp", "play", "loops", "at", "chase",
                                                       "folded", "headerFolded", "footerFolded" };

        //  Whether these rows are a pool's: a group whose `mode` row says so.
        bool rowsOfAPool (const std::string& kind, const std::vector<Field>& decided)
        {
            if (kind != "group")
                return false;

            for (const auto& field : decided)
                if (field.name == "mode")
                    return ! field.mixed && cue::isPool (cue::GroupMode { field.value, {} });

            return false;
        }

        /*  WHAT ONLY A CODE ASKS (namespace draft §60, TG.2), the twin of the
            above: greyed where no code reaches. A sound, a picture and a group
            carry `at` and `chase` whatever they are in, and they mean
            something only on a MEMBER of a TIME group - its header's and its
            footer's cues are the group's own and no code starts them, so the
            cue's `role` is asked as well as its parent's `mode`. A group's
            `timeSource` is a question only a time group is asked. Greyed and
            never hidden, so a cue moved into a time group shows its time where
            it already was; the rows' words and their place are the window's
            round (TG.10).

            AND A TIME GROUP IS ASKED NO ROUND, as a sampler is not: its code
            starts each member at its own time, so how it advances, how a round
            is drawn and how many it plays mean nothing to it. */
        void greyWhatOnlyACodeAsks (const std::string& kind, const CodeAsks& asks, std::vector<Field>& decided)
        {
            if (kind != "media" && kind != "video" && kind != "group")
                return;

            for (auto& field : decided)
            {
                if (field.name == "at" || field.name == "chase")
                    field.applies = asks.member;
                else if (field.name == "timeSource")
                    field.applies = asks.group;
                else if (asks.group && named (roundRows, field.name))
                    field.applies = false;
            }
        }

        /*  WHAT HAPPENS BETWEEN TWO MEMBERS (namespace draft §69, ANY), in the
            author's words: "Let play", "Gapless", "Crossfade" - the stored words
            `letPlay`, `gapless`, `crossfade` unchanged, as Doh!'s are. Asked of
            a sequence only, automatic or manual: a timeline starts its members
            together, and a sampler's and a time group's are started by a hand
            and a code, so none of the three has a boundary to join. The length
            and the curve are a crossfade's, greyed under the other two - and
            left live on a selection whose joins differ, where one of them may
            be a crossfade. Greyed, never hidden. */
        /*  HOW A SOUND'S RANGES WRAP (namespace draft §69, AOJ), in the words
            its group's join uses, and asked of a sound that has ranges only -
            the length greyed unless the wraps cross. */
        void wordTheRangeJoin (const tree::TreeSnapshot& snapshot, const std::string& cueId,
                               const std::string& kind, std::vector<Field>& decided)
        {
            if (kind != "media")
                return;

            const auto ranged = ! readRanges (snapshot, cueId).empty();
            auto crossfade = true;

            for (const auto& field : decided)
                if (field.name == "rangeJoin" && ! field.mixed)
                    crossfade = field.value == "crossfade";

            for (auto& field : decided)
            {
                if (field.name == "rangeJoin")
                {
                    if (field.writable)
                        field.choices = { { "gapless", "Gapless" }, { "crossfade", "Crossfade" } };

                    field.applies = field.applies && ranged;
                }
                else if (field.name == "rangeJoinLength")
                {
                    field.applies = field.applies && ranged && crossfade;
                }
            }
        }

        void wordTheJoin (const std::string& kind, std::vector<Field>& decided)
        {
            if (kind != "group")
                return;

            const auto fieldOf = [&decided] (const std::string& name) -> const Field*
            {
                for (const auto& field : decided)
                    if (field.name == name)
                        return &field;

                return nullptr;
            };

            const auto* mode = fieldOf ("mode");
            const auto* join = fieldOf ("join");

            const auto sequence = mode == nullptr || mode->mixed || mode->value == "sequence";
            const auto timeline = mode == nullptr || mode->mixed || mode->value == "timeline";
            const auto crossfade = join == nullptr || join->mixed || join->value == "crossfade";

            for (auto& field : decided)
            {
                if (field.name == "join")
                {
                    if (field.writable)
                        field.choices = { { "letPlay", "Let play" },
                                          { "gapless", "Gapless" },
                                          { "crossfade", "Crossfade" } };

                    field.applies = field.applies && sequence;
                }
                else if (field.name == "joinLength" || field.name == "joinCurve")
                {
                    field.applies = field.applies && sequence && crossfade;
                }

                /*  THE LINE-UP IS A TIMELINE'S (namespace draft §140, BHH): its
                    members start together, so there is something to line up;
                    greyed on every other group, live on a selection that may
                    hold one. */
                else if (field.name == "lineUp")
                {
                    field.applies = field.applies && timeline;
                }
            }
        }

        /*  WHICH STREAM STARTS LATER, AND BY HOW MUCH (namespace draft §70, AON,
            the author's shape): "None", "Sound", "Picture" - a sound cue's
            without "Picture" - writing the stored words; the amount greyed
            while nothing is held back, and live on a selection whose choices
            differ. The words are the implementer's, for the author. */
        void wordTheDelay (const std::string& kind, std::vector<Field>& decided)
        {
            if (kind != "media" && kind != "video")
                return;

            const Field* delay = nullptr;

            for (const auto& field : decided)
                if (field.name == "delay")
                    delay = &field;

            const auto holds = delay == nullptr || delay->mixed || delay->value != "none";

            for (auto& field : decided)
            {
                if (field.name == "delay" && field.writable)
                {
                    field.choices = { { "none", "None" }, { "sound", "Sound" } };

                    if (kind == "video")
                        field.choices.push_back ({ "picture", "Picture" });
                }
                else if (field.name == "delayBy")
                {
                    field.applies = field.applies && holds;
                }
            }
        }

        /*  WHAT A DCA MARK CARRIES MEANS SOMETHING ONLY WITH A DCA (namespace
            draft §50, ABT): both rows greyed on a cue marked with none. The
            picture's curve has nothing to shape under a sound or a mic; the
            sound's offset nothing to move under a picture with no sound - a
            movie's sound plays under its movie's run, so a movie keeps it, as a
            group does for whatever it holds. */
        void greyTheMapping (const std::string& kind, std::vector<Field>& decided)
        {
            std::string dca, source;

            for (const auto& field : decided)
            {
                if (field.name == "dca")
                    dca = field.value;
                else if (field.name == "source")
                    source = field.value;
            }

            for (auto& field : decided)
            {
                if (field.name == "dcaCurve")
                    field.applies = ! dca.empty() && (kind == "video" || kind == "group");
                else if (field.name == "dcaOffset")
                    field.applies = ! dca.empty() && (kind != "video" || source == "movie");

                //  A still has no last frame to hold (§151.7, BKR).
                else if (field.name == "holdLast")
                    field.applies = source == "movie";
            }
        }

        /*  WHICH DEVICE A NETWORK CUE IS AIMED AT, as a line of its own above
            the address it is derived from.

            IT IS NOT A ROW. No attribute in the document says a cue's target,
            deliberately: the address carries its device's prefix, and a second
            field naming the device would be a second truth to keep in step
            with the first. So the menu reads the front of the address and
            writes the whole address back, which is why its `address` is the
            cue's `address` row and its choices are whole addresses.

            LABELLED "target" AND NAMED "device", because the row a person
            reads and the key the panel is built from are different questions:
            `target` is already the name of a cueRef row on three other kinds,
            and two rows of one name in one panel would collide in `shapeOf`.

            Only when the show HAS devices. A menu with one entry reading
            "(none)" tells nobody anything and takes a line from a panel that
            is short of them; a show with no device declared is one where the
            address box is the whole answer. */
        /*  NO CUE IDENTIFIER, unlike `fitToTheRig` beside it, and that is the
            shape of the thing rather than an oversight: this line is derived
            from a field the scan has already found, so everything it needs is
            in `decided`. GCC's -Werror=unused-parameter is what said so. */
        void aimAtADevice (const tree::TreeSnapshot& snapshot,
                           std::vector<Field>& decided)
        {
            const auto devices = readDevices (snapshot);

            if (devices.empty())
                return;

            for (const auto& field : decided)
                if (field.name == "device")
                    return;

            for (const auto& found : decided)
            {
                if (found.name != "address" || ! found.writable)
                    continue;

                /*  A COPY, because this body grows `decided` with the path
                    menus and a reference into it would not survive the
                    growth. */
                const Field field = found;

                Field aim;
                aim.address = field.address;
                aim.name = "device";
                aim.label = "target";
                aim.control = Control::deviceRef;
                aim.value = field.value;
                aim.typeTags = field.typeTags;
                aim.writable = true;
                aim.choices = targetChoices (field.value, devices);
                aim.description = "Which of the show's devices this cue writes to."
                                  " Choosing one rewrites the address below it, because"
                                  " the address is where a cue says where it is going.";

                /*  AND EVERY FURTHER MESSAGE WITH IT (namespace draft 45, YV): a
                    cue talks to one device, so a choice rewrites each message's
                    address as it rewrites the cue's - built in the order
                    `targetChoices` builds its keys, none first. */
                const auto cueBase = field.address.substr (0, field.address.size() - std::string ("address").size());

                if (! text (snapshot, cueBase + "messages").empty())
                    aim.alongsideCue = cueBase;

                /*  THEN THE PATH, ONE MENU PER PART (namespace draft §56, AEP,
                    the author's: "Selecting the client then shows a menu with
                    the first item in the path to chose from, then the next
                    depending on the previous selection and so on"). Derived
                    from the address and written back to it, as the target is:
                    a pick is the `node.set` of the same row. A device with no
                    description has no tree, and the address box stays the
                    whole answer. */
                const auto steps = pathSteps (snapshot, devices, field.value);

                for (std::size_t level = 0; level < steps.size(); ++level)
                {
                    Field step;
                    step.address = field.address;
                    step.name = "path" + std::to_string (level + 1);
                    step.label = "path " + std::to_string (level + 1);
                    step.control = Control::pathRef;
                    step.value = steps[level].picked;
                    step.typeTags = field.typeTags;
                    step.writable = true;
                    step.choices = steps[level].choices;
                    step.typable = steps[level].typable;
                    step.typedBefore = steps[level].typedBefore;
                    step.typedAfter = steps[level].typedAfter;
                    step.description = steps[level].typable
                                         ? "Type the number, or pick it: what follows it in the address stays."
                                         : level == 0
                                         ? "The device's own tree, one menu per part of the address: picking here"
                                           " rewrites the address below and clears the menus after it."
                                         : "The next part of the address, among what the part above holds.";
                    decided.push_back (std::move (step));
                }

                /*  AND WHAT THE NODE IS FOR, when its preset says (namespace
                    draft §57, AFM): the role word, read only, under the path -
                    so a cue on "/digico/snapshots/fire" says "scene.recall"
                    in the vocabulary every preset shares. */
                if (const auto* node = snapshot.find (field.value); node != nullptr && ! node->role().empty())
                {
                    Field role;
                    role.address = field.address;
                    role.name = "role";
                    role.label = "role";
                    role.control = Control::text;
                    role.value = node->role();
                    role.typeTags = "s";
                    role.writable = false;
                    role.description = "What this node is for, in the words every preset shares:"
                                       " a scene recall, a strip's level, an object's position.";
                    decided.push_back (std::move (role));
                }

                /*  AND A VALUE THE NODE ENUMERATES IS A MENU OF THEM: a
                    snapshot's name, a preset's number. Only while the value is
                    one of them or nothing, so a value somebody typed that the
                    device does not list - S21_HiJack's recall by identifier,
                    which its menu offers by name - stays theirs to read. */
                if (const auto options = valueOptions (snapshot, field.value); ! options.empty())
                    for (auto& other : decided)
                        if (other.name == "value" && other.writable && ! other.mixed
                            && (other.value.empty()
                                || std::find (options.begin(), options.end(), other.value) != options.end()))
                        {
                            other.control = Control::choice;
                            other.options = options;
                        }

                decided.push_back (std::move (aim));
                return;
            }
        }
    }

    std::vector<Field> openersFor (const std::string& kind, const std::string& cueId,
                                   const std::string& source, const std::string& aim)
    {
        std::vector<Field> out;

        const auto offer = [&out, &cueId] (const char* label, const char* subject)
        {
            Field field;
            field.name = subject;
            field.label = label;
            field.control = Control::opener;
            field.value = subject;          // the SUBJECT, in the words `Subject` uses
            field.address = cueId;          // what the panel would open ON
            out.push_back (std::move (field));
        };

        /*  THE SEND LEVELS TOO, since they joined the bar at the head of the
            panel (2026-09-30): one bar holding every panel a cue has, in the
            order its sound goes - the file, its EQ, its plugins, where it is
            sent. The button beside the direct out stays where the author asked
            for it (2026-09-22); two doors to one room is not a trap. */
        if (kind == "media")
        {
            /*  A PAD ON A LIVE TAKE HAS ITS TAKE WHERE A SOUND HAS ITS
                WAVEFORM (namespace draft 181, BUU): no file to draw, and its
                slice dragged on the take's picture. */
            if (source == "pad")
                offer ("Take, the slice of the live take it plays, and how many times", "take");
            else
                offer ("Waveform, in and out points", "waveform");

            /*  A MULTICHANNEL CUE'S OWN (namespace draft 156): after the file
                and before what shapes it, which is where a mixdown stands on
                the voice. Offered on a cue that plays one of the two ways, or
                whose file is wider than two - `source` says so, a sound having
                none of its own - and not on every audio cue: the inspector's
                shut drawer is how any other is sent to the matrix (BMI). */
            if (source == "multichannel")
                offer ("Channels, how its file is mixed down or sent to the matrix", "channels");

            offer ("EQ, four bands and two filters", "eq");
            offer ("Dyn, the dynamics: compressor, gate and key", "dyn");
            offer ("FX, the signal chain on this cue", "fx");
            offer ("Sends, levels into the show's mix channels", "sends");
        }
        else if (kind == "video")
        {
            /*  A MOVIE'S STRIP (namespace draft §47, AAC): its length across the
                foot, its in and out points and loops dragged on it, as a sound's
                waveform is. The author, 2026-10-09: "Video files should display
                something similar to the waveform with a toggle at the top of the
                inspector ... I couldn't figure out how to do this." The panel
                had edited a movie's Ranges since 37.5; nothing offered it. A
                fill, a picture or a capture has no length to draw. */
            if (source == "movie")
                offer ("Strip, in and out points", "waveform");

            /*  AND ITS PICTURE (namespace draft §47, AAG): the author, "another
                foot panel with all colour and geometry adjustments rather
                listing them in the inspector". */
            offer ("Picture, place, colour and mask", "picture");
        }
        else if (kind == "mic")
        {
            /*  A LIVE INPUT HAS NO WAVEFORM: nothing is recorded to draw - but
                on a sampling channel it has a take (Phase 9c), and the panel
                says in its own notice when the channel records nothing. */
            offer ("EQ, four bands and two filters", "eq");
            offer ("Dyn, the dynamics: compressor, gate and key", "dyn");
            offer ("FX, its channel's plugins on this cue", "fx");
            offer ("Sends, levels into the show's mix channels", "sends");
            offer ("Take, the loop its channel records", "take");
        }
        else if (kind == "aux")
        {
            /*  AN AUX IS NO CUE (namespace draft §93) and the inspector never
                shows one: these are the foot's own head buttons while the panel
                stands on an aux (§147, BJL), `cueId` the aux. In the order its
                sound goes, as a mic cue's - what is sent into it has no file
                to draw. */
            offer ("EQ, four bands and two filters", "eq");
            offer ("Dyn, the dynamics: compressor, gate and key", "dyn");
            offer ("FX, this aux's own plugins", "fx");
            offer ("Sends, its level and where it goes", "sends");
        }
        else if (kind == "fade")
        {
            /*  A FADE'S SECTIONS (namespace draft §155, the author: "sections
                in the fades to avoid overloading the foot panel"), one shown
                at a time, each its target's panel with the fade's changes over
                it (§94): on a sound its Sends - the level, the speed, each
                send's level and place - then its EQ, its dynamics and its
                plug-ins; on a picture its Geometry and, where it has one, its
                Grading; on a DCA or a group the trim. `source` is the
                TARGET's. */
            if (aim == "media" || aim == "mic" || aim == "aux")
            {
                offer ("Sends, the level and each send's level and pan the fade moves", "fade");
                offer ("EQ, the target's bands the fade moves", "eq");
                offer ("Dyn, the target's dynamics the fade moves", "dyn");
                offer ("FX, the target's plugin values the fade moves", "fx");
            }
            else if (aim == "video")
            {
                offer ("Geometry, how solid the fade leaves the picture and where it takes it", "picture");

                if (source == "picture" || source == "movie" || source == "capture")
                    offer ("Grading, the contrast, saturation, gamma and hue the fade moves", "grade");
                else if (source == "fill" || source == "mask")
                    offer ("Grading, the colour the fade takes it to", "grade");
            }
            else
            {
                offer ("Level, what the fade moves and where to", "fade");
            }

            offer ("Curve, the shape of the fade", "curve");
        }
        else if (kind == "group")
        {
            /*  ONLY A GROUP HAS MEMBERS TO ARRANGE, and the panel says in its
                own notice when the group is a sequence rather than a timeline -
                offered either way, because seeing the shape of a sequence is
                worth the look even where nothing can be dragged. */
            offer ("Timeline, members arranged by dragging", "timeline");
        }
        else if (kind == "osc")
        {
            /*  AN OSC CUE'S MESSAGES (namespace draft 45): every message it
                sends, every value of each, and the curves on them. */
            offer ("Messages, what this cue sends and the curves on it", "messages");
        }
        else if (kind == "process")
        {
            /*  A PROCESS CUE'S PATCH (namespace draft §51, PC.5): picking one
                opens it, as a fade's mixer opens - offered so it can be shut. */
            offer ("Patch, the boxes and lines this cue runs", "patch");
        }
        else if (kind == "script")
        {
            /*  A SCRIPT CUE'S CODE (namespace draft §66, AMO): picking one opens
                it, as a patch opens - offered so it can be shut. */
            offer ("Code, the script this cue runs", "code");
        }
        else if (kind == "radio")
        {
            /*  EVERY WATCHED RADIO MIC (namespace draft §161, BOU): not this
                cue's alone - the panel holds them all, pinned until shut. */
            offer ("Radio mics, every one watched now", "radios");
        }

        return out;
    }

    std::vector<Field> openersForMany (const std::vector<std::string>& kinds, const std::string& anchor)
    {
        /*  THE CUES THE TWO PANELS SERVE, media and mic, which both have an EQ
            and sends; a memo, a fade or a group in the selection is passed
            over, and the label says how many are left. */
        const auto served = static_cast<std::size_t> (std::count_if (kinds.begin(), kinds.end(),
                                                                     [] (const std::string& kind)
                                                                     { return kind == "media" || kind == "mic"; }));

        if (served == 0)
            return {};

        const auto onHowMany = served == kinds.size()
                                 ? ", on all " + std::to_string (served) + " cues at once"
                                 : ", on " + std::to_string (served) + " of the " + std::to_string (kinds.size())
                                     + " cues picked - " + (served == 1 ? "the media or mic cue" : "the media and mic cues");

        std::vector<Field> out;

        for (const auto& [label, subject] : { std::pair { "EQ, four bands and two filters", "eq" },
                                              std::pair { "Sends, levels into the show's mix channels", "sends" } })
        {
            Field field;
            field.name = subject;
            field.label = label + onHowMany;
            field.control = Control::opener;
            field.value = subject;
            field.address = anchor;
            out.push_back (std::move (field));
        }

        return out;
    }

    bool mayDial (const Field& field)
    {
        return field.writable && field.applies && ! field.boolean
                 && field.options.empty() && field.choices.empty()
                 && (field.typeTags == "d" || field.typeTags == "i")
                 && (field.control == Control::text || field.control == Control::loopCount);
    }

    std::optional<std::string> wheelTurned (const Field& field, double from, int steps, bool fine)
    {
        /*  A PLAIN NUMBER'S BOX ONLY. The loop control is a number too, and
            the dial may take it, but its box says something else - nought is
            "for ever" - so a notch down from one would be a show looping for
            ever. Its switches and its box stay the way to set it. */
        if (! mayDial (field) || field.control != Control::text || steps == 0 || ! std::isfinite (from))
            return std::nullopt;

        surface::DialRange range;
        range.integer = field.typeTags == "i";
        range.hasMinimum = field.hasMinimum;
        range.minimum = field.minimum;
        range.hasMaximum = field.hasMaximum;
        range.maximum = field.maximum;
        range.unit = field.unit;

        auto next = surface::dialTurned (range, from, steps, surface::FaderLaw::generic);

        /*  A TENTH OF A NOTCH, Shift held: the notch's own move, scaled, so a
            level stays on the fader's law and a frequency on its ratios. Kept
            to a thousandth, so the box does not show the arithmetic's tail. */
        if (fine && ! range.integer)
            next = std::round ((from + (next - from) / 10.0) * 1000.0) / 1000.0;

        if (std::abs (next - from) < 1.0e-9)
            return std::nullopt;

        if (range.integer)
            return std::to_string (std::lround (next));

        /*  As the box shows a number, so a tenth of a second written is "0.6"
            and not the arithmetic's 0.6000000000000001. */
        return writtenNumber (next, field.unit);
    }

    int wheelNotches (float deltaY, float& carried)
    {
        constexpr auto perNotch = 0.25f;

        carried += deltaY / perNotch;

        /*  Whole notches only, towards nought, and what is left carried. A
            hair under a whole notch counts as one: a mouse's notch is not
            always exactly a quarter, and 0.2499 must not wait for the next. */
        const auto whole = static_cast<int> (carried + (carried > 0.0f ? 0.001f : -0.001f));
        carried -= static_cast<float> (whole);
        return whole;
    }

    std::string dialLine (const tree::TreeSnapshot& snapshot)
    {
        const auto address = text (snapshot, "/godot/surface/dial");

        if (address.empty())
            return {};

        //  /godot/<owner>/<id>/<row>
        std::vector<std::string> parts;
        std::string::size_type from = 1;

        while (from <= address.size())
        {
            const auto slash = address.find ('/', from);
            parts.push_back (address.substr (from, slash == std::string::npos ? std::string::npos
                                                                              : slash - from));
            if (slash == std::string::npos)
                break;

            from = slash + 1;
        }

        if (parts.size() != 4)
            return address;

        const auto& owner = parts[1];
        const auto& id = parts[2];
        const auto& row = parts[3];

        const auto nameOf = [&snapshot] (const std::string& kind, const std::string& objectId)
        {
            const auto name = text (snapshot, "/godot/" + kind + "/" + objectId + "/name");
            return name.empty() ? objectId : name;
        };

        /*  A SEND IS NAMED BY ITS CUE AND WHERE IT GOES, which is how the
            send mixer names it; anything else by its own name. */
        std::string who;

        if (owner == "send")
            who = nameOf ("cue", text (snapshot, "/godot/send/" + id + "/cue")) + " to "
                    + nameOf ("bus", text (snapshot, "/godot/send/" + id + "/bus"));
        else
            who = nameOf (owner, id);

        const auto found = labels().find (row);
        auto line = who + ": " + (found != labels().end() ? found->second : row);

        if (const auto* node = snapshot.find (address))
        {
            auto value = text (node);

            if (const auto sole = node->soleValue(); sole.has_value() && sole->type() == osc::Value::Type::float64)
                value = shownNumber (sole->getFloat64(), node->unit());

            if (! value.empty())
                line += " " + value + (node->unit().empty() ? std::string {} : " " + node->unit());
        }

        return line;
    }

    std::string previousCommand (const tree::TreeSnapshot& snapshot, const std::string& kind,
                                 const std::string& deviceId, const std::string& cueId)
    {
        if (deviceId.empty() || cueId.empty())
            return {};

        const auto devices = kind == "osc" ? readDevices (snapshot) : std::vector<DeviceRow> {};

        const auto routedHere = [&] (const std::string& id)
        {
            const auto base = "/godot/cue/" + id + "/";

            if (text (snapshot, base + "kind") != kind)
                return false;

            return (kind == "osc" ? deviceOf (text (snapshot, base + "address"), devices)
                                  : text (snapshot, base + "port")) == deviceId;
        };

        /*  IN PLAY ORDER, as the engine walks the document: a group's header,
            its members, its footer; the last match before the cue wins. */
        std::string found;
        auto reached = false;

        std::function<void (const std::string&, bool)> walk = [&] (const std::string& container, bool isList)
        {
            const auto base = (isList ? "/godot/list/" : "/godot/cue/") + container + "/";

            for (const auto* order : { "headerOrder", "order", "footerOrder" })
            {
                if (isList && std::string (order) != "order")
                    continue;

                for (const auto& id : words (text (snapshot, base + order)))
                {
                    if (reached)
                        return;

                    if (id == cueId)
                    {
                        reached = true;
                        return;
                    }

                    if (routedHere (id))
                        found = spellMessage (snapshot, id);

                    if (text (snapshot, "/godot/cue/" + id + "/kind") == "group")
                        walk (id, false);
                }
            }
        };

        for (const auto& listId : words (text (snapshot, "/godot/list/order")))
        {
            found.clear();
            walk (listId, true);

            if (reached)
                return found;
        }

        return {};
    }

    namespace
    {
        /*  EACH SECTION SAYS HOW MANY THINGS THE FADE MOVES IN IT (namespace
            draft §155) - "EQ · 2" - in words beside the button's lit state, so
            a move made in a section not showing is never hidden, and colour
            never carries it alone (§4.8). The count before the label's comma,
            which is the button's word. */
        void countFadeSections (const tree::TreeSnapshot& snapshot, const std::string& fadeId, std::vector<Field>& panels)
        {
            const auto counts = fadeSectionCounts (snapshot, fadeId);

            for (auto& panel : panels)
                if (const auto count = counts.find (panel.value); count != counts.end())
                {
                    const auto comma = panel.label.find (',');
                    const auto word = panel.label.substr (0, comma);
                    const auto rest = comma == std::string::npos ? std::string {} : panel.label.substr (comma);
                    panel.label = word + " · " + std::to_string (count->second) + rest;
                }
        }

        Inspection inspectSharing (const tree::TreeSnapshot& snapshot, const std::string& cueId, Shared& shared)
        {
            Inspection out;

            if (cueId.empty())
                return out;

            out.cueId = cueId;
            out.cueName = shownCueName (snapshot, cueId);
            out.kind = text (snapshot, "/godot/cue/" + cueId + "/kind");

            /*  THE CUE'S OWN ROWS, FOUND BY ITS PREFIX. Read off the tree rather
                than a table of which attributes a kind has - exactly the table
                §14.2 says a generic inspector must not have.

                NOT `all()`, WHICH THIS WAS (2026-10-20): the window inspects on
                every pass, not only when the pick changes, and once per picked
                cue - so six hundred memos picked with ctrl/⌘-A walked thirteen
                thousand nodes six hundred times, twenty-five times a second.
                `under` is a binary search per half and costs the cue's own rows. */
            const auto prefix = "/godot/cue/" + cueId + "/";

            std::vector<Field> decided, reported;

            for (const auto* node : snapshot.under (prefix))
            {
                const auto name = node->address.substr (prefix.size());

                //  Only this cue's own rows: anything deeper belongs to something else.
                if (name.find ('/') != std::string::npos)
                    continue;

                auto field = fieldFrom (*node, name);

                (field.writable ? decided : reported).push_back (std::move (field));
            }

            /*  WHAT THE SHOW'S OUTPUTS ARE, for the rows that point at one.

                A SECOND SCAN, AND ONLY FOR A MEDIA CUE. `readOutputs` walks the
                tree again rather than this loop gathering buses as it goes, and
                that is a trade taken deliberately: doing it by hand here would be
                a second copy of how a bus is read, and the two would drift the
                first time a column was added to that row. What it costs is one
                more linear pass when somebody clicks a media cue, against the same
                human reaction time the comment above weighs. */
            if (out.kind == "media")
            {
                fitToTheRig (snapshot, cueId, decided);
                offerTheStrips (snapshot, cueId, decided);
                offerTheInputsAndChannels (snapshot, decided);      // its live take (§105)
            }

            //  A picture's strip, a menu as a sound's is (namespace draft §49), and a pool's (§168).
            if (out.kind == "video" || out.kind == "group")
                offerTheStrips (snapshot, cueId, decided);

            //  WHERE ANY CUE STARTS ON THE BEAT GRID, in words (namespace draft §122).
            wordTheQuantise (decided);

            /*  AND WHEN IT IS READ, for a member of a group: the group starts
                its members on its own time, so a member's own `starts on` is
                read only when it is fired alone. Said on the row, not greyed -
                a member fired by name, a start cue, a key or a trigger does
                wait for the grid. */
            if (const auto parent = text (snapshot, "/godot/cue/" + cueId + "/parent");
                  ! parent.empty() && text (snapshot, "/godot/cue/" + parent + "/kind") == "group")
                for (auto& field : decided)
                    if (field.name == "quantise")
                        field.description = "Inside a group: the group starts it on the group's own time, and this is "
                                            "read only when it is fired on its own - by name, a start cue, a key or a "
                                            "trigger. " + field.description;

            /*  A VIDEO CUE'S CANVAS is a menu of the show's (Phase 8a). */
            if (out.kind == "video")
                offerTheCanvases (snapshot, decided);

            /*  A MIC CUE'S OUTPUTS are a media cue's, and its source is two menus
                of its own (Phase 9b). */
            if (out.kind == "mic")
            {
                fitToTheRig (snapshot, cueId, decided);
                offerTheInputsAndChannels (snapshot, decided);
            }

            /*  A FADE'S AUX is a menu of the show's auxes (namespace draft §93). */
            if (out.kind == "fade")
                offerTheInputsAndChannels (snapshot, decided);

            /*  And the same kind of second pass for a network cue, for the same
                reason: which devices exist is a fact about THIS show and cannot
                come from the parameter table. */
            if (out.kind == "osc")
                aimAtADevice (snapshot, decided);

            if (out.kind == "midi")
            {
                aimAtAPort (snapshot, decided);
                nameTheNumbers (decided);
            }

            /*  A PROCESS OR SCRIPT CUE'S MIDI IN AND OUT are the same menu of the
                show's ports (2026-12-03: only a MIDI cue was given it, so on a
                process cue the row was a text box, and a port typed by its name -
                "port 3" - was kept as a word no port answers to; the patch heard
                nothing). */
            if (out.kind == "process" || out.kind == "script")
                aimAtAPort (snapshot, decided);

            if (out.kind == "osc" || out.kind == "midi")
                wordTheDoh (snapshot, out.kind, decided);

            if (out.kind == "fade")
                greyWhatAFadeLeavesAlone (decided, fadeAimKind (snapshot, cueId));

            if (out.kind == "transport")
                wordTheVerb (decided);

            if (out.kind == "timecode")
                wordTheCode (snapshot, decided);

            //  A time group and its members, in words (namespace draft §60, TG.10).
            const auto asks = whatACodeAsks (snapshot, cueId, out.kind, decided);
            wordTheTime (snapshot, out.kind, asks, decided);

            /*  AN UNNAMED CUE'S NAME BOX shows, greyed, what the cue is called
                while it stays unnamed (namespace draft §53): a fade after its
                target, a sound after its file. Typing names it; emptying the box
                gives the automatic name back, and it follows the cue again. */
            for (auto& field : decided)
                if (field.name == "name" && field.value.empty() && ! field.mixed)
                    field.placeholder = text (snapshot, "/godot/cue/" + cueId + "/autoName");

            /*  THE DCA A CUE ANSWERS TO, on the three kinds that carry the row -
                a media cue and a group marked with one, a fade that moves one - and
                asked of the rows rather than of the kind, so that whichever kind
                gains it next gets the menu with no line here. */
            aimAtADca (snapshot, decided);
            offerTheMovies (snapshot, shared, decided);

            //  Which group's header prepares it, on every kind: the row is every cue's (§30, QZ).
            offerTheGroupsAround (snapshot, cueId, decided);

            greyWhatOnlyAHandAsks (snapshot, cueId, out.kind, decided);
            greyWhatOnlyACodeAsks (out.kind, asks, decided);
            wordTheJoin (out.kind, decided);
            wordTheDelay (out.kind, decided);
            wordTheRangeJoin (snapshot, cueId, out.kind, decided);
            greyTheMapping (out.kind, decided);

            //  A pool's: hidden, not greyed - the author's exception (§168, 2026-12-15).
            const auto pool = rowsOfAPool (out.kind, decided);

            if (pool)
                std::erase_if (decided, [] (const Field& field) { return named (poolNeverAsks, field.name); });

            /*  THE EQ'S NINETEEN ROWS HAVE AN EDITOR OF THEIR OWN (Phase 9a), the
                panel at the foot, and are not listed here - by prefix, so a
                twentieth row joins the panel without a name in this file.
                They stay reachable: the opener below is the door. */
            if (out.kind == "media" || out.kind == "mic")
                std::erase_if (decided, [] (const Field& field)
                                        { return field.name.rfind ("eq", 0) == 0; });

            /*  AND THE DYNAMICS STAGE'S EIGHTEEN, for the same reason (namespace
                draft §141): its panel at the foot, the Dynamics opener its door. */
            if (out.kind == "media" || out.kind == "mic")
                std::erase_if (decided, [] (const Field& field)
                                        { return field.name.rfind ("dyn", 0) == 0; });

            /*  AND THE LEVEL LANE IS DRAWN OVER THE WAVEFORM (namespace draft
                §20.5), where its points can be seen against the sound they ride;
                a list of numbers in a text box is not a way to edit a curve. The
                Waveform opener is the door, and the page keeps the row. */
            if (out.kind == "media")
                std::erase_if (decided, [] (const Field& field) { return field.name == "levelLane"; });

            /*  AND THE FOLD IS NOBODY'S TO ASK FOR ANY MORE (2026-10-08): a stereo
                cue onto a mono output is folded by the routing itself, so the
                switch had nothing left to say. Its attribute stays in the schema
                so a show that set it still opens. */
            if (out.kind == "media" || out.kind == "mic")
                std::erase_if (decided, [] (const Field& field) { return field.name == "stereoToMono"; });

            /*  AND A PICTURE'S PLACE, COLOUR AND MASK ARE ITS PANEL'S (namespace
                draft §47, AAG): a frame dragged on its canvas, curves drawn, a mask
                outlined - the inspector keeps what it is, where and how it comes
                in. */
            if (out.kind == "video")
                std::erase_if (decided, [] (const Field& field)
                                        { return std::find (pictureRows().begin(), pictureRows().end(), field.name)
                                                   != pictureRows().end(); });

            /*  AND WHAT ELSE A FADE MOVES IS ITS MIXER'S (namespace draft §26, PG):
                a send, an EQ or dynamics number or a plugin value is a strip, a box or a
                plugin's own knob with a tick box, and a list of pairs in a text box
                is not a way to edit any of them. The Mixer opener is the door. */
            if (out.kind == "fade")
                std::erase_if (decided, [] (const Field& field)
                                        { return field.name == "sends" || field.name == "eq" || field.name == "dyn"
                                                   || field.name == "fx"; });

            /*  AND A SCRIPT'S SOURCE IS ITS EDITOR'S (namespace draft §66, AMO; the
                author, 2026-10-15: "No need to show the script content in the
                inspector"): code is read and written at the foot, where it has
                room, its colours and its lines. The Code opener is the door. */
            if (out.kind == "script")
                std::erase_if (decided, [] (const Field& field) { return field.name == "source"; });

            /*  AND A PATCH IS ITS CANVAS'S (namespace draft §65, AMY; the author,
                2026-10-15: "we can remove in the inspector the preview of the
                content of the text of the patch. I think it's not really
                helping"): read and edited at the foot or in Pd. The Patch opener
                is the door. */
            if (out.kind == "process")
                std::erase_if (decided, [] (const Field& field) { return field.name == "patch"; });

            //  The four blocks, in the order somebody fills them in.
            auto kindRows = [&out]
            {
                const auto found = kindOrder().find (out.kind);
                return found != kindOrder().end() ? found->second : std::vector<std::string> {};
            }();

            /*  WHAT A CODE ASKS FIRST, where a code asks it (namespace draft §60,
                TG.10): a time group's member says when it starts and how it keeps
                up before what it plays - those two are why it is in the group - and
                a time group says what it follows before anything else. Elsewhere
                the rows keep their places, greyed: at the end of what a cue does,
                and `timeSource` beside a group's `mode`. */
            if (asks.member)
                kindRows.insert (kindRows.begin(), { "at", "chase" });

            if (asks.group)
            {
                std::erase (kindRows, std::string ("timeSource"));
                kindRows.insert (kindRows.begin(), "timeSource");
            }

            Block isBlock { "what it is", {} }, whenBlock { "when", {} },
                  doesBlock { "what it does", {} }, listBlock { "in the list", {} },
                  samplerBlock { "sampler", {} };

            for (auto& field : decided)
            {
                if (named (saidFirst, field.name))      isBlock.fields.push_back (std::move (field));
                else if (named (when, field.name))      whenBlock.fields.push_back (std::move (field));
                else if (named (saidLast, field.name))  listBlock.fields.push_back (std::move (field));
                else                                    doesBlock.fields.push_back (std::move (field));
            }

            sortInto (isBlock.fields, saidFirst);
            sortInto (whenBlock.fields, when);
            sortInto (doesBlock.fields, kindRows);
            sortInto (listBlock.fields, saidLast);

            /*  A MEDIA CUE'S SAMPLER ROWS ARE A DRAWER OF THEIR OWN (author,
                2026-09-30: "we can also make more drawers for things"). Eight rows
                that only a hand on a strip asks, greyed on every cue that is not a
                sampler member - which is most of them - and they were the bottom
                half of what a media cue does. Moved whole and in the order they
                had, so a sampler member reads as it did, one heading further down;
                `dca` stays behind, since a DCA trims any cue (see `samplerRows`).
                A video cue's too, since a picture plays from a strip (§49). */
            if (out.kind == "media" || out.kind == "video")
            {
                std::stable_partition (doesBlock.fields.begin(), doesBlock.fields.end(),
                                       [] (const Field& field) { return ! named (samplerRows, field.name); });

                const auto firstSampler = std::find_if (doesBlock.fields.begin(), doesBlock.fields.end(),
                                                        [] (const Field& field)
                                                        { return named (samplerRows, field.name); });

                samplerBlock.fields.assign (std::make_move_iterator (firstSampler),
                                            std::make_move_iterator (doesBlock.fields.end()));
                doesBlock.fields.erase (firstSampler, doesBlock.fields.end());
            }

            /*  A MEDIA CUE, STREAMLINED (the author, 2026-11-20, namespace draft
                §136: "the inspector is a bit daunting with so much information ...
                The direct out and send should be easy to see towards the top of the
                list so the user can quickly get to work on it. There might be more
                foldable containers to tuck away some of the very specific info").
                Where it plays straight under what it is - the sends are the head
                bar's Sends door, not rows (the author: "No need for redundant
                data") - then when; the rest in drawers that start shut. The
                in and out points and the loops are the waveform's and not listed
                here at all; what of the file's timing only the inspector writes -
                the start offset, how slices join - is a shut drawer. */
            std::vector<Block> mediaDrawers;

            if (out.kind == "media")
            {
                const auto take = [&doesBlock] (const std::string& heading, const std::vector<std::string>& names,
                                                bool shut)
                {
                    Block block { heading, {}, shut };

                    for (const auto& name : names)
                        for (auto at = doesBlock.fields.begin(); at != doesBlock.fields.end(); ++at)
                            if (at->name == name)
                            {
                                block.fields.push_back (std::move (*at));
                                doesBlock.fields.erase (at);
                                break;
                            }

                    return block;
                };

                /*  WHICH WAY IT PLAYS, AND FROM WHICH MATRIX OUTPUT (namespace
                    draft 156): where it plays, on a multichannel cue - mixed
                    down or sent to the matrix - and so in the open drawer,
                    above the direct out. On an ordinary audio cue the pair is
                    a shut drawer at the foot: it is how a mono or a stereo
                    file is sent to the matrix (BMI), and nothing most cues
                    are ever asked. */
                auto multichannel = false;

                for (const auto& field : doesBlock.fields)
                    if (field.name == "multichannel")
                        multichannel = field.value == "mixdown" || field.value == "matrix";

                mediaDrawers.push_back (multichannel
                                          ? take ("output", { "multichannel", "matrixStart", "directOut", "level" }, false)
                                          : take ("output", { "directOut", "level" }, false));
                mediaDrawers.push_back (take ("file", { "file", "take", "lockedTo", "channels" }, true));
                mediaDrawers.push_back (take ("timeline", { "startOffset", "rangeJoin", "rangeJoinLength" }, true));
                mediaDrawers.push_back (take ("speed", { "rate", "rateMode", "followTempo", "delay", "delayBy" }, true));
                mediaDrawers.push_back (take ("DCA", { "dca", "dcaCurve", "dcaOffset" }, true));

                if (! multichannel)
                    mediaDrawers.push_back (take ("multichannel", { "multichannel", "matrixStart" }, true));

                //  The short name is for a seven-character display: with the list's rows.
                for (auto at = isBlock.fields.begin(); at != isBlock.fields.end(); ++at)
                    if (at->name == "shortName")
                    {
                        listBlock.fields.insert (listBlock.fields.begin(), std::move (*at));
                        isBlock.fields.erase (at);
                        break;
                    }

                /*  A TIME GROUP'S MEMBER says when it starts and how it keeps up
                    first (§60, TG.10): at the head of when, open. */
                if (asks.member)
                {
                    auto timed = take ("", { "at", "chase" }, false);
                    whenBlock.fields.insert (whenBlock.fields.begin(),
                                             std::make_move_iterator (timed.fields.begin()),
                                             std::make_move_iterator (timed.fields.end()));
                }

                samplerBlock.shut = true;
                listBlock.shut = true;

                //  Whatever no drawer above names - kept, and tucked away. Word mine, owed.
                doesBlock.heading = "more";
                doesBlock.shut = true;
            }

            /*  AND THE PANELS THIS CUE HAS, at the end of what it DOES and after
                the sorts, so an opener never lands in the middle of the rows a
                kind orders. The author asked for them here rather than in a menu
                (2026-09-21: *"the controls to show the waveform, the send levels,
                the EQ, the group timeline ... No hunting in the menus"*), and the
                reasoning is the ordinary one: the inspector is where a cue is
                being worked on, so a longer look at that same cue is a thing to
                ask for from there.

                They are NOT parameters and write nothing. A row here is usually a
                decision the document holds; these are doors. The window draws them
                differently for that reason - §4.8's rule applies to form as well
                as to colour. */
            /*  SINCE 2026-09-30 THEY ARE NOT AMONG THE ROWS AT ALL but in a bar of
                their own at the head of the panel (author: "the toggles for the
                foot panels in the inspector should be at the top to make opening
                the panel really quick"). At the end of what a cue does they were a
                scroll away on any cue with a long list of rows - a media cue in a
                sampler group most of all - and a door is quickest where the eye
                lands first. */
            /*  A FADE'S SECTIONS BY ITS TARGET'S SOURCE (§155), and each
                saying how many things the fade moves in it. */
            const auto sourceOf = out.kind == "fade" ? text (snapshot, "/godot/cue/" + cueId + "/target") : cueId;
            /*  A sound has no `source`: in its place, whether it is a
                multichannel cue - one that plays one of the two ways, or whose
                file is wider than two - which is what has a Channels panel
                (namespace draft 156). */
            const auto wide = out.kind == "media"
                                && (text (snapshot, "/godot/cue/" + cueId + "/multichannel") == "mixdown"
                                      || text (snapshot, "/godot/cue/" + cueId + "/multichannel") == "matrix"
                                      || osc::parseDouble (text (snapshot, "/godot/cue/" + cueId + "/channels")).value_or (0.0) > 2.0);

            /*  And a pad on a live take (namespace draft 181, BUU), which a
                take is never wide enough to be both: its Take where a sound
                has its Waveform. */
            const auto pad = out.kind == "media" && ! text (snapshot, "/godot/cue/" + cueId + "/take").empty();

            out.panels = openersFor (out.kind, cueId,
                                     wide ? std::string ("multichannel")
                                          : pad ? std::string ("pad") : text (snapshot, "/godot/cue/" + sourceOf + "/source"),
                                     out.kind == "fade" ? fadeAimKind (snapshot, cueId) : std::string {});

            if (out.kind == "fade")
                countFadeSections (snapshot, cueId, out.panels);

            /*  NO TIMELINE ON A POOL (§168, 2026-12-15): its clips are pressed
                one at a time by a hand, never laid out in time. */
            if (pool)
                std::erase_if (out.panels, [] (const Field& field) { return field.name == "timeline"; });

            out.panelCue = cueId;

            if (out.kind == "media")
            {
                //  What it is, where it plays, when; then the drawers, shut.
                std::vector<Block*> order { &isBlock, &mediaDrawers[0], &whenBlock };

                for (std::size_t at = 1; at < mediaDrawers.size(); ++at)
                    order.push_back (&mediaDrawers[at]);

                for (auto* block : { &samplerBlock, &doesBlock, &listBlock })
                    order.push_back (block);

                for (auto* block : order)
                    if (! block->fields.empty())
                        out.blocks.push_back (std::move (*block));
            }
            else
                for (auto* block : { &isBlock, &whenBlock, &doesBlock, &samplerBlock, &listBlock })
                    if (! block->fields.empty())
                        out.blocks.push_back (std::move (*block));

            sortInto (reported, {});
            out.details = std::move (reported);
            out.count = 1;

            return out;
        }
    }

    Inspection inspect (const tree::TreeSnapshot& snapshot, const std::string& cueId)
    {
        Shared alone;
        return inspectSharing (snapshot, cueId, alone);
    }

    std::vector<std::pair<std::string, std::string>> soundSourceChoices (const tree::TreeSnapshot& snapshot,
                                                                          const std::string& current)
    {
        /*  "NOTHING" IS A CHOICE AND NOT AN ABSENCE, as a direct out's "(none)"
            is: a trigger listening to nothing is what one is until somebody
            picks, and it has to be possible to go back to. The word is mine,
            owed the author's. */
        std::vector<std::pair<std::string, std::string>> out { { "", "nothing" } };

        //  An effect's key's sources (§141), never "this cue": a sound trigger hears no cue (BRF).
        const auto sources = keySources (snapshot, {});

        for (const auto& source : sources)
            out.emplace_back (source.value, source.label);

        /*  GONE: an input, an aux or an output deleted from under it, kept as
            written and said so - silence until it names something again (BRN). */
        if (! current.empty() && ! keyIsThere (sources, current))
            out.emplace_back (current, keyWords (sources, current));

        return out;
    }

    Inspection inspectTrigger (const tree::TreeSnapshot& snapshot, const std::string& triggerId)
    {
        Inspection out;

        if (triggerId.empty())
            return out;

        const auto prefix = "/godot/trigger/" + triggerId + "/";

        if (snapshot.find (prefix + "kind") == nullptr)
            return out;

        out.cueId = triggerId;
        out.kind = "trigger";
        out.cueName = text (snapshot, prefix + "cue");

        std::vector<Field> decided, reported;

        for (const auto* node : snapshot.under (prefix))
        {
            const auto name = node->address.substr (prefix.size());

            if (name.find ('/') != std::string::npos)
                continue;

            auto field = fieldFrom (*node, name);
            (field.writable ? decided : reported).push_back (std::move (field));
        }

        auto kind = text (snapshot, prefix + "kind");

        if (kind.empty())
            kind = "osc";

        /*  EACH KIND'S OWN ROWS, and every other kind's greyed rather than
            hidden (the inspector's rule throughout): a trigger turned from a
            note into a sound finds its MIDI rows where they were, saying "not
            this kind". `kind` and `enabled` are every trigger's. */
        static const std::vector<std::pair<std::string, std::vector<std::string>>> rowsOfKind
        {
            { "osc",   { "address", "value" } },
            { "midi",  { "port", "channel", "type", "number", "data", "compare" } },
            { "clock", { "at" } },
            { "key",   { "key" } },
            { "deck",  { "surface", "button" } },
            { "sound", { "source", "startLevel", "resetLevel" } },
        };

        for (auto& field : decided)
            for (const auto& [owner, names] : rowsOfKind)
                if (named (names, field.name))
                    field.applies = field.applies && owner == kind;

        aimAtAPort (snapshot, decided);

        /*  WHAT IT LISTENS TO, A MENU (namespace draft §168, BRF): the show's
            inputs, auxes and outputs by name, the identifier written. */
        for (auto& field : decided)
            if (field.name == "source")
            {
                field.label = "listens to";

                if (field.writable)
                {
                    field.control = Control::soundSource;
                    field.choices = soundSourceChoices (snapshot, field.value);
                }
            }

        sortInto (decided, kindOrder().at ("trigger"));
        sortInto (reported, {});

        out.blocks.push_back ({ "trigger", std::move (decided) });
        out.details = std::move (reported);
        out.count = 1;

        return out;
    }

    Inspection inspectDual (const tree::TreeSnapshot& snapshot, const std::string& movie,
                            const std::string& sound, const std::string& picked)
    {
        auto out = inspect (snapshot, movie);
        const auto locked = inspect (snapshot, sound);

        if (out.empty() || locked.empty())
            return inspect (snapshot, picked);

        /*  THE SOUND'S DRAWER: its name, then what it does, as its own
            inspector orders them. Its start offset, speed and mode are the
            movie's, copied onto it in the same edit (37.5), and refused on
            the sound - offered once, on the picture. */
        Block drawer { "the sound", {} };

        const auto dropped = [] (const std::string& name)
        {
            return name == "startOffset" || name == "rate" || name == "rateMode";
        };

        for (const auto& block : locked.blocks)
            for (const auto& field : block.fields)
                if (field.name == "name")
                    drawer.fields.push_back (field);

        /*  What it does is in several drawers on a sound since §136: all of
            them, but what it is, when and its place in the list. */
        for (const auto& block : locked.blocks)
            if (block.heading != "what it is" && block.heading != "when" && block.heading != "in the list"
                  && block.heading != "sampler")
                for (const auto& field : block.fields)
                    if (! dropped (field.name))
                        drawer.fields.push_back (field);

        if (! drawer.fields.empty())
            out.blocks.push_back (std::move (drawer));

        /*  AND THE PANELS OF BOTH, the picture's first - its strip - then the
            sound's EQ, FX and sends, each opening on its own cue. The sound's
            waveform is the movie's strip, which draws it. */
        for (const auto& panel : locked.panels)
            if (panel.value != "waveform")
                out.panels.push_back (panel);

        out.cueId = picked;
        return out;
    }

    //==============================================================================
    std::vector<std::pair<std::string, std::string>> alongsideOf (const tree::TreeSnapshot& snapshot,
                                                                  const Field& target, const std::string& choice)
    {
        std::vector<std::pair<std::string, std::string>> writes;

        if (target.alongsideCue.empty())
            return writes;

        /*  The device the choice names: the one whose rewrite of the cue's
            address is the choice's key - none first, as `targetChoices` builds
            its keys. */
        const auto devices = readDevices (snapshot);
        std::vector<std::string> deviceIds { std::string {} };

        for (const auto& row : devices)
            if (! row.prefixes().empty())
                deviceIds.push_back (row.id);

        for (const auto& deviceId : deviceIds)
        {
            if (retarget (target.value, devices, deviceId) != choice)
                continue;

            for (const auto& id : words (text (snapshot, target.alongsideCue + "messages")))
            {
                const auto row = "/godot/message/" + id + "/address";
                writes.push_back ({ row, retarget (text (snapshot, row), devices, deviceId) });
            }

            break;
        }

        return writes;
    }

    Inspection inspectMany (const tree::TreeSnapshot& snapshot, const std::vector<std::string>& cueIds,
                            const std::string& anchor)
    {
        if (cueIds.empty())
            return {};

        /*  EITHER LINE OF A MOVIE AND ITS SOUND, or both: the two as one
            (namespace draft §47, AAD). */
        if (cueIds.size() <= 2)
        {
            const auto dual = dualOf (snapshot, cueIds.front());
            const auto both = cueIds.size() == 1
                                || (dual.isPair() && (cueIds.back() == dual.movie || cueIds.back() == dual.sound));

            if (dual.isPair() && both)
                return inspectDual (snapshot, dual.movie, dual.sound,
                                    std::find (cueIds.begin(), cueIds.end(), anchor) != cueIds.end() ? anchor
                                                                                                      : cueIds.front());
        }

        if (cueIds.size() == 1)
            return inspect (snapshot, cueIds.front());

        /*  EACH ONE INSPECTED, THEN THE INTERSECTION. A row survives when every
            cue has it by name and it is writable everywhere; its value is the
            one they all give or `mixed`. The first cue's blocks give the order,
            so a selection of two fades reads like one fade with some boxes
            blank - which is honest, and the page's own rule. */
        std::vector<Inspection> each;

        Shared alike;

        for (const auto& id : cueIds)
            each.push_back (inspectSharing (snapshot, id, alike));

        Inspection out;
        out.count = cueIds.size();
        out.cueId = cueIds.front();

        for (std::size_t at = 1; at < cueIds.size(); ++at)
            out.cueId += " " + cueIds[at];

        out.cueName = std::to_string (cueIds.size()) + " cues";

        std::vector<std::string> kinds;

        for (const auto& one : each)
            if (! named (kinds, one.kind))
                kinds.push_back (one.kind);

        for (std::size_t at = 0; at < kinds.size(); ++at)
            out.kind += (at == 0 ? "" : " + ") + kinds[at];

        /*  AND THE PANELS THAT ACT ON ALL OF THEM AT ONCE (namespace draft
            §30.11), opening on the anchor - the cue clicked last on purpose,
            whose values the panel draws. */
        out.panelCue = std::find (cueIds.begin(), cueIds.end(), anchor) != cueIds.end() ? anchor : cueIds.front();

        std::vector<std::string> eachKind;

        for (const auto& one : each)
            eachKind.push_back (one.kind);

        out.panels = openersForMany (eachKind, out.panelCue);

        const auto findField = [] (const Inspection& in, const std::string& name) -> const Field*
        {
            for (const auto& block : in.blocks)
                for (const auto& field : block.fields)
                    if (field.name == name)
                        return &field;

            return nullptr;
        };

        for (const auto& block : each.front().blocks)
        {
            Block shared { block.heading, {}, block.shut };

            for (const auto& first : block.fields)
            {
                /*  THE TARGET MENU IS NOT OFFERED OVER A SELECTION, and it is
                    the one line here that could not be.

                    Every other row writes the same text to N addresses, which
                    is what `addresses` is for. This one writes a REWRITE of
                    each cue's own address, and every cue has a different one -
                    so one value cannot be committed to all of them, and a menu
                    that quietly aimed six cues at one address would be the
                    worst kind of helpful. Aiming several cues at a device is
                    worth having and is a command that does not exist yet;
                    until it does, the honest drawing is no menu. */
                if (first.control == Control::deviceRef || first.control == Control::pathRef)
                    continue;

                auto field = first;
                field.addresses.clear();
                field.addresses.push_back (first.address);

                auto everywhere = true;

                for (std::size_t at = 1; at < each.size() && everywhere; ++at)
                {
                    const auto* other = findField (each[at], first.name);

                    if (other == nullptr || ! other->writable)
                    {
                        everywhere = false;
                        break;
                    }

                    field.addresses.push_back (other->address);

                    if (other->value != field.value)
                        field.mixed = true;

                    /*  GREYED ONLY WHERE IT MEANS NOTHING FOR EVERY ONE OF THEM.
                        A row that applies to one cue of the selection is a row
                        somebody may want to set, and the commit writes it to
                        all of them - where it means nothing, the engine ignores
                        it, exactly as it does for one cue. Taking the first
                        cue's answer, as this did, greyed a sampler row over a
                        selection that happened to start outside the group. */
                    field.applies = field.applies || other->applies;
                }

                if (! everywhere)
                    continue;

                /*  THE GROUPS AROUND EVERY ONE OF THEM, and no others (§30,
                    QZ). Each cue's menu is the groups it sits in, and the one
                    answer is written to all of them - so an item only some of
                    them sit under would mark the rest with a group no header
                    of theirs will ever prepare them in. "Not prepared ahead"
                    is around everything, so the menu is never empty. */
                if (field.control == Control::groupRef)
                    std::erase_if (field.choices, [&each, &findField, &first] (const auto& choice)
                    {
                        for (std::size_t index = 1; index < each.size(); ++index)
                        {
                            const auto* theirs = findField (each[index], first.name);

                            if (theirs == nullptr
                                  || std::none_of (theirs->choices.begin(), theirs->choices.end(),
                                                   [&choice] (const auto& their)
                                                   { return their.first == choice.first; }))
                                return true;
                        }

                        return false;
                    });

                if (field.mixed)
                    field.value.clear();

                shared.fields.push_back (std::move (field));
            }

            if (! shared.fields.empty())
                out.blocks.push_back (std::move (shared));
        }

        return out;
    }
}

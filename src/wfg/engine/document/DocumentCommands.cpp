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

#include <wfg/engine/document/DocumentCommands.h>

#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/cue/FxValues.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wfg::doc
{
    namespace
    {
        /*  An `undo` or a `redo` that moved nothing: there was nothing, or the show
            would not have opened again and it was left as it is, which is said. */
        Outcome notMoved (const ShowDocument& document, const char* nothing)
        {
            if (document.historyRefusal().empty())
                return Outcome::rejected (nothing);

            auto refused = Outcome::rejected (reason::changedSince);
            refused.detail = document.historyRefusal();
            return refused;
        }

        /*  A STATE FILE'S NAME, as the editing helper writes one: `state/`,
            then letters, digits, hyphens and underscores, then `.state`.
            Nothing that could climb out of plugins/ or name a file elsewhere. */
        bool isStateFileName (const std::string& name)
        {
            constexpr std::string_view folder = "state/";
            constexpr std::string_view extension = ".state";

            if (name.size() <= folder.size() + extension.size()
                  || name.compare (0, folder.size(), folder) != 0
                  || name.compare (name.size() - extension.size(), extension.size(), extension) != 0)
                return false;

            const auto stem = std::string_view (name).substr (folder.size(),
                                                              name.size() - folder.size() - extension.size());

            for (const auto c : stem)
                if (! ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
                    return false;

            return true;
        }

        /*  Every create command takes its identifier as an OPTIONAL last
            argument, and returns the one it used. That single convention is
            what makes replay work without randomness: the engine draws an
            identifier, the log records the call WITH it, and replaying that
            record supplies it rather than drawing again.

            So a handler's job is: do the work, then hand back the arguments as
            they were actually applied. */
        /** Space-separated words, as `order` and the paste's ids are spelled. */
        std::vector<std::string> splitWords (const std::string& text)
        {
            std::vector<std::string> words;
            std::string word;

            for (const auto c : text)
            {
                if (c == ' ' || c == '\n' || c == '\t' || c == '\r')
                {
                    if (! word.empty()) { words.push_back (word); word.clear(); }
                    continue;
                }

                word += c;
            }

            if (! word.empty())
                words.push_back (word);

            return words;
        }

        std::vector<osc::Value> withId (std::vector<osc::Value> args,
                                        std::size_t idIndex,
                                        const std::string& id)
        {
            if (args.size() > idIndex)
                args[idIndex] = osc::Value::string (id);
            else
                args.push_back (osc::Value::string (id));

            return args;
        }

        /*  The `attribute value` pairs a create was sent from `first` on, or
            nothing when a value is missing its name - an odd count is a
            message cut short, and guessing which half was meant is how a
            setting lands on the wrong row. */
        std::optional<ShowDocument::Attributes> pairsFrom (const std::vector<osc::Value>& args,
                                                           std::size_t first)
        {
            ShowDocument::Attributes pairs;

            if (args.size() <= first)
                return pairs;

            if ((args.size() - first) % 2 != 0)
                return std::nullopt;

            for (auto at = first; at < args.size(); at += 2)
                pairs.emplace_back (args[at].getString(), args[at + 1].getString());

            return pairs;
        }

        Outcome fromEdit (const EditResult& edit, std::vector<osc::Value> appliedArgs)
        {
            if (! edit.ok)
            {
                auto outcome = Outcome::rejected (edit.reason);
                outcome.detail = edit.detail;
                return outcome;
            }

            return Outcome::ok (std::move (appliedArgs));
        }

        /*  An optional argument, read whatever was sent: empty, or nothing, when
            it was not. */
        std::string stringArg (const std::vector<osc::Value>& args, std::size_t index)
        {
            return args.size() > index && args[index].isString() ? args[index].getString() : std::string {};
        }

        std::optional<double> numberArg (const std::vector<osc::Value>& args, std::size_t index)
        {
            if (args.size() > index && args[index].isNumber())
                return args[index].asDouble();

            return std::nullopt;
        }

        /*  The record keeps what the session drew or knew at `index`, so a
            replay draws nothing and reads it there. */
        std::vector<osc::Value> withArg (std::vector<osc::Value> args, std::size_t index, osc::Value value)
        {
            while (args.size() < index)
                args.push_back (osc::Value::string ({}));

            if (args.size() > index)
                args[index] = std::move (value);
            else
                args.push_back (std::move (value));

            return args;
        }
    }

    //==============================================================================
    namespace
    {
        /*  An OSC value as the canonical text the schema parses.

            Numbers go through the project's own formatter rather than
            std::to_string or a stream, for the reason recorded at length in
            osc/OscValue.cpp: everything else here writes the shortest text that
            reads back as the identical value, and a write path that did not
            would let a client set a number the document could not store.

            Nothing for a blob, a nil, an impulse or a time tag. No row in the
            table is any of those, so a value of one of those types is a type
            mismatch rather than something to be coerced into a string. */
        std::optional<std::string> canonicalText (const osc::Value& value)
        {
            if (value.isString())  return value.getString();
            if (value.isBool())    return std::string (value.getBool() ? "true" : "false");
            if (value.isInt32())   return std::to_string (value.getInt32());
            if (value.isInt64())   return std::to_string (value.getInt64());
            if (value.isFloat32()) return osc::formatFloat (value.getFloat32());
            if (value.isFloat64()) return osc::formatDouble (value.getFloat64());

            return std::nullopt;
        }
    }

    void registerDocumentCommands (CommandRegistry& registry, ShowDocument& document,
                                   ForeignWrite foreign, LiveWrite live, LiveCreate liveSend,
                                   LiveSide many)
    {
        /*  THIS MACHINE'S INTERFACE (namespace draft §58, RD.3, AGC): every row
            it writes is marked `machine`, so a backup is never sent it and it
            is no step of undo. Saved in the show all the same (D3). */
        registry.add (machineLocal ({ "audio.configure", "Set the show's audio interface and channel patches as one edit.",
                        { { "enabled", 'T', false }, { "deviceType", 's', false },
                          { "outputDevice", 's', false }, { "inputDevice", 's', false },
                          { "bufferSize", 'i', false }, { "inputPatch", 's', false },
                          { "outputPatch", 's', false } }, true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            audio::AudioSettings settings;
                            settings.enabled = args[0].getBool();
                            settings.deviceType = args[1].getString();
                            settings.outputDevice = args[2].getString();
                            settings.inputDevice = args[3].getString();
                            settings.bufferSize = args[4].getInt32();
                            settings.inputPatch = args[5].getString();
                            settings.outputPatch = args[6].getString();
                            return fromEdit (document.configureAudio (settings), args);
                        } }));
        //----------------------------------------------------------------------
        /*  AND THE SETTINGS A LIST IS BORN WITH (namespace draft §74), as a
            cue's are: `kind cart` after the identifier makes a cart, one step
            to undo. A log written before them replays as it always did. */
        registry.add ({ "list.create",
                        "Creates a cue list. Generates an identifier if none is given; settings it is"
                        " born with follow as attribute-value pairs - kind cart makes a cart.",
                        { { "name", 's', false }, { "id", 's', true },
                          { "attribute", 's', true, true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto name = args[0].getString();
                            const auto id = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto attributes = pairsFrom (args, 2);

                            if (! attributes)
                                return Outcome::rejected (reason::badValue);

                            const auto edit = document.createList (name, id, *attributes);
                            return fromEdit (edit, withId (args, 1, edit.id));
                        } });

        //----------------------------------------------------------------------
        /*  AND THE SETTINGS IT IS BORN WITH (2026-09-27), as `attribute value`
            pairs after the identifier: a timeline group, a stop aimed at a
            cue, a program change - one click on the window's new-cue lists,
            one step to undo. AFTER the identifier, so a log written before
            them replays as it always did; a client that wants the pairs sends
            an empty identifier and the record carries the drawn one in its
            place, the `send.create` shape. */
        registry.add ({ "cue.create",
                        "Creates a cue or a group inside a list or a group, with any settings it is"
                        " born with given as attribute-value pairs after the id.",
                        { { "parent", 's', false }, { "index", 'i', false },
                          { "kind", 's', false }, { "name", 's', false },
                          { "id", 's', true }, { "attribute", 's', true, true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 4 ? args[4].getString() : std::string {};
                            const auto attributes = pairsFrom (args, 5);

                            if (! attributes)
                                return Outcome::rejected (reason::badValue);

                            const auto edit = document.createCue (args[0].getString(),
                                                                 args[1].getInt32(),
                                                                 args[2].getString(),
                                                                 args[3].getString(),
                                                                 id, *attributes);

                            return fromEdit (edit, withId (args, 4, edit.id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "route.create",
                        "Adds a destination to a media cue: the bus it feeds. The coefficients"
                        " are written afterwards, like any other value.",
                        { { "cue", 's', false }, { "bus", 's', false },
                          { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};

                            const auto edit = document.createRoute (args[0].getString(),
                                                                    args[1].getString(),
                                                                    id);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        /*  AND THE LEVEL IT IS BORN AT, when one is given (2026-09-25). A
            hand raising a silent fader makes the send and sets its level in
            one move, and the send used to be born at the row's default of
            nought and fixed a round trip later - the voice climbed towards
            unity for those ticks, which the author heard: "when moving them
            from -inf play at full level for a brief instant before taking the
            actual level". AFTER the identifier, so a log written before it
            replays as it always did. */
        registry.add ({ "send.create",
                        "Adds a send from a media cue into one mix channel, at the level given -"
                        " the one a hand raising a silent fader asked for - or at the row's default"
                        " when none is. Refuses a second send into a bus this cue already sends to.",
                        { { "cue", 's', false }, { "bus", 's', false },
                          { "id", 's', true }, { "level", 's', true } },
                        true,
                        [&document, sendLive = std::move (liveSend)]
                        (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            /*  A SEND UNDER THE LOCK rides live (2026-09-25),
                                answered in front of the document, which would
                                refuse it. */
                            if (sendLive)
                                if (auto outcome = sendLive (args))
                                    return std::move (*outcome);

                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};
                            const auto level = args.size() > 3 ? args[3].getString() : std::string {};

                            const auto edit = document.createSend (args[0].getString(),
                                                                   args[1].getString(),
                                                                   id, level);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        registry.add ({ "fx.create",
                        "Adds an insert to a media cue: one entry of the show's plugin set switched"
                        " in, its values written afterwards through the p<n> nodes beneath it."
                        " Refuses a second Fx for an entry this cue already has.",
                        { { "cue", 's', false }, { "plugin", 's', false },
                          { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};

                            const auto edit = document.createFx (args[0].getString(),
                                                                 args[1].getString(),
                                                                 id);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        /*  OFF ONE CUE (namespace draft 133): `object.delete` on the Fx would
            leave the set's entry behind for every voice to go on carrying, and
            pruning inside `object.delete` would change what a log written
            before replays to. So the verb is its own. */
        registry.add ({ "fx.remove",
                        "Takes an insert off its cue, with what was set on it. A media cue's takes"
                        " its entry of the show's plugin set with it when no other cue uses that"
                        " entry, in the same step.",
                        { { "fx", 's', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.removeFx (args[0].getString()), args);
                        } });

        registry.add ({ "fx.move",
                        "Puts a media cue's insert at another place in the cue's own chain, counted"
                        " from nought; the others close up round it. The chain sounds in that order.",
                        { { "fx", 's', false }, { "position", 'i', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.moveFx (args[0].getString(), args[1].getInt32()), args);
                        } });

        /*  A PLUGIN'S WHOLE STATE, KEPT WITH A CUE (the author's decision of
            2026-09-25). The editing helper has written the bytes into the
            bundle - a fact about the disk, like a media file copied in - and
            this is the decision: the Fx names that file and holds every
            parameter's value beside it, in ONE transaction, so Undo takes both
            back together. And when it follows a turn of the same insert's knobs
            from the same hand, it joins that turn's step (ShowDocument's
            beginTransaction): a turn and its state are one thing somebody did.

            It never reads the disk - it runs on the tick thread, and a replay
            has no files - so a name that is not in the bundle is `wfg
            validate`'s to say. It refuses a name that could point anywhere but
            plugins/state/. */
        registry.add ({ "fx.capture",
                        "Keeps a plugin's whole state with a cue: the file under the bundle's"
                        " plugins/ folder its editing helper wrote, and every parameter's value"
                        " beside it, in one step.",
                        { { "fx", 's', false }, { "stateFile", 's', false }, { "values", 's', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto fxId = args[0].getString();
                            const auto file = args[1].getString();

                            if (! document.findById (fxId).hasType ("Fx"))
                                return Outcome::rejected (reason::unknownId);

                            if (! isStateFileName (file))
                                return Outcome::rejected (reason::badValue);

                            const auto values = cue::formatFxValues (cue::parseFxValues (args[2].getString()));

                            for (const auto& [row, text] : { std::pair<const char*, std::string> { "stateFile", file },
                                                             std::pair<const char*, std::string> { "values", values } })
                            {
                                const auto edit = document.setAttribute ("/godot/fx/" + fxId + "/" + row, text);

                                if (! edit.ok)
                                    return Outcome::rejected (edit.reason);
                            }

                            return Outcome::ok (args);
                        } });

        /*  The new group's settings follow the identifier as `cue.create`'s
            do (2026-09-27): the window's "+ group" list makes a timeline, a
            shuffle or a sampler around the picked cues in one step. */
        registry.add ({ "group.wrap", "Create a group containing the selected cues in show order, with any"
                                      " settings it is born with given as attribute-value pairs after the id.",
                        { { "cues", 's', false }, { "id", 's', true }, { "attribute", 's', true, true } }, true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto attributes = pairsFrom (args, 2);

                            if (! attributes)
                                return Outcome::rejected (reason::badValue);

                            const auto edit = document.groupSelection (splitWords (args[0].getString()),
                                                                       args.size() > 1 ? args[1].getString() : std::string {},
                                                                       *attributes);
                            return fromEdit (edit, withId (args, 1, edit.id));
                        } });

        /*  POOLS FORMED AND DISSOLVED BY NAME (namespace draft §168, BRB; PRD
            §4.11): a cue dropped onto another member of its bank, and a member
            taken out, each one step to undo. The strip menu reaches the same
            two through `node.set` (BQQ). The pool `cue.pool` makes is named in
            the record, so a replay makes the same one. */
        registry.add ({ "cue.pool", "Puts a sampler group's member on the strip of another of its members: into it"
                                    " when that is a pool, otherwise into a new pool made in its place, named after"
                                    " it, which takes its strip. The record carries the pool's id.",
                        { { "cue", 's', false }, { "onto", 's', false }, { "id", 's', true } }, true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto edit = document.poolCue (args[0].getString(), args[1].getString(),
                                                                stringArg (args, 2));
                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        registry.add ({ "cue.unpool", "Takes a member out of its pool, into its sampler group straight after the pool"
                                      " and on no strip of its own; a pool left with one member is dissolved, that"
                                      " member taking its place, strip and triggers. Given a pool, dissolves it whole.",
                        { { "cue", 's', false } }, true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.unpoolCue (args[0].getString()), args);
                        } });

        registry.add ({ "route.default", "Route an imported media cue to the first output bus, preserving existing assignments.",
                        { { "cue", 's', false }, { "channels", 'i', false }, { "id", 's', true } }, true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto edit = document.defaultMediaRoute (args[0].getString(), args[1].getInt32(),
                                                                          args.size() > 2 ? args[2].getString() : std::string {});
                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        //----------------------------------------------------------------------
        /*  A MULTICHANNEL CUE'S MIXDOWN (namespace draft 156). The grid's
            cells, the way the cue plays and its start on the matrix are
            `node.set`; these two are what fills a grid whole. */
        registry.add ({ "media.mixdown",
                        "Fills a multichannel cue's mixdown from a preset: what its file's channels are -"
                        " ambix, fuma, lcr, quad, lcrs, 5.1, 5.1film, 7.1, 5.1.2, 5.1.4, 7.1.2, 7.1.4 - and"
                        " whether it is mixed down to 2 channels or 1. Sets the cue to be mixed down. One step.",
                        { { "cue", 's', false }, { "layout", 's', false }, { "width", 'i', false } }, true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.presetMixdown (args[0].getString(), args[1].getString(),
                                                                     args[2].getInt32()), args);
                        } });

        registry.add ({ "media.aim",
                        "Turns the mixdown of a cue whose file is an Ambisonic field: where its stereo pair faces,"
                        " or its mono microphone points, in degrees anticlockwise from straight ahead.",
                        { { "cue", 's', false }, { "degrees", 'd', false } }, true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.aimMixdown (args[0].getString(), args[1].getFloat64()), args);
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "range.create",
                        "Adds a range to a media cue: a named region of its file, and one"
                        " entry in the playlist the cue plays instead of the whole thing. `toEnd`"
                        " true says it runs to the end of what the cue plays, however long that"
                        " is, `out` being that length as the window knew it (namespace draft 99)."
                        " `loops` is how many passes it is born with, nought for ever - the cue"
                        " list's Loop for ever on a sound with no range, one step (namespace draft"
                        " 175); left out, one pass, as a range always was.",
                        { { "cue", 's', false }, { "in", 'd', false }, { "out", 'd', false },
                          { "id", 's', true }, { "toEnd", 'T', true }, { "loops", 'i', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 3 ? args[3].getString() : std::string {};
                            const auto toEnd = args.size() > 4 && args[4].isBool() && args[4].getBool();
                            const auto loops = args.size() > 5 ? args[5].getInt32() : -1;

                            const auto edit = document.createRange (args[0].getString(),
                                                                    args[1].getFloat64(),
                                                                    args[2].getFloat64(),
                                                                    id, toEnd, loops);

                            return fromEdit (edit, withId (args, 3, edit.id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "range.split",
                        "Cuts one of a media cue's ranges in two at a second of its file, the"
                        " second half keeping the first's place in the playlist. Refused when"
                        " that second is not strictly inside a range - on a cut, at the top of"
                        " the file or at its end, there is nothing to divide. On a cue with no"
                        " ranges, given the length of what it plays, the whole of it from its"
                        " start offset is made a range under `whole` and cut there: two slices"
                        " in one step (namespace draft 81, the waveform's Add new slice).",
                        { { "cue", 's', false }, { "at", 'd', false }, { "id", 's', true },
                          { "length", 'd', true }, { "whole", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            auto id = stringArg (args, 2);
                            auto whole = stringArg (args, 4);
                            const auto length = numberArg (args, 3).value_or (0.0);

                            const auto edit = document.splitWhole (args[0].getString(), args[1].getFloat64(),
                                                                   length, id, whole);

                            auto applied = withId (args, 2, id);

                            if (! whole.empty())
                            {
                                applied = withArg (std::move (applied), 3, osc::Value::float64 (length));
                                applied = withArg (std::move (applied), 4, osc::Value::string (whole));
                            }

                            return fromEdit (edit, std::move (applied));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "range.span",
                        "Where a media cue starts and ends playing (namespace draft 81: the waveform's"
                        " Set to start, Set to end, Set start and end); a negative second leaves that"
                        " side as it is. With no ranges the start is the start offset, and an end makes"
                        " the cue's first range from it. With ranges it cuts to the point: a range"
                        " wholly before the start or after the end is taken out, one across it"
                        " shortened, and the earliest in point or the furthest out point moved there"
                        " when it stood short. Refused when nothing would be left to play.",
                        { { "cue", 's', false }, { "start", 'd', false }, { "end", 'd', false },
                          { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto side = [&args] (std::size_t index) -> std::optional<double>
                            {
                                const auto value = args[index].getFloat64();
                                return value < 0.0 ? std::nullopt : std::optional<double> { value };
                            };

                            auto id = stringArg (args, 3);
                            const auto edit = document.spanRanges (args[0].getString(), side (1), side (2), id);

                            return fromEdit (edit, withId (args, 3, id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "range.slices",
                        "A span of a media cue made `count` equal ranges (namespace draft 81: the"
                        " waveform's Make new slices), in file order where the ranges it overlapped"
                        " were - those inside it taken out, those across an end cut back to it. A cue"
                        " with no ranges first gets one over the whole of what it plays, from its start"
                        " offset to `length`, so the rest still plays. The identifiers drawn are written"
                        " back in `ids`, space-separated.",
                        { { "cue", 's', false }, { "from", 'd', false }, { "to", 'd', false },
                          { "count", 'i', false }, { "length", 'd', true }, { "ids", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            auto ids = stringArg (args, 5);
                            const auto length = numberArg (args, 4).value_or (0.0);

                            const auto edit = document.sliceSpan (args[0].getString(), args[1].getFloat64(),
                                                                  args[2].getFloat64(), args[3].getInt32(),
                                                                  length, ids);

                            auto applied = withArg (args, 4, osc::Value::float64 (length));
                            applied = withArg (std::move (applied), 5, osc::Value::string (ids));
                            return fromEdit (edit, std::move (applied));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "marker.create",
                        "Marks a point in a sound's or a movie's material (namespace draft 81): a"
                        " named second of what the cue plays, which the waveform draws and snaps to"
                        " and an edit of the cue carries with its material. Moved and renamed by"
                        " node.set, taken away by object.delete.",
                        { { "cue", 's', false }, { "at", 'd', false }, { "name", 's', true },
                          { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto name = stringArg (args, 2);
                            const auto edit = document.createMarker (args[0].getString(), args[1].getFloat64(),
                                                                     name, stringArg (args, 3));

                            return fromEdit (edit, withId (withArg (args, 2, osc::Value::string (name)), 3, edit.id));
                        } });

        //----------------------------------------------------------------------
        /*  PHASE 4'S SLOTS, declared. Four commands rather than one, because
            they are four different objects and §4.11 wants each gesture named:
            a processor input belongs to a mount, a rack channel to the rack,
            and a feed and an insert to a cue. */
        registry.add ({ "slot.create",
                        "Declares one of a processor's inputs on its mount: a slot a cue can"
                        " claim, at an address under that mount's prefix.",
                        { { "mount", 's', false }, { "address", 's', false },
                          { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};

                            const auto edit = document.createSlot (args[0].getString(),
                                                                   args[1].getString(),
                                                                   id);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        //----------------------------------------------------------------------
        /*  THE OUTPUT LAYOUT. Four commands rather than writes to
            `Bus/@firstChannel`, because the channels are the running sum of
            the widths before each output and nothing else may set them: a
            client that could write one could leave two outputs summing into
            the same interface channel, and nobody would hear it until the
            night. `document/OutputLayout.h` holds the arithmetic, including
            what each of these does to `audio/@outputPatch`. */
        registry.add ({ "bus.create",
                        "Adds an output to the show: a direct out, where one cue's channels land,"
                        " a mix channel many cues send into, or the matrix - plain numbered outputs"
                        " after every other, for multichannel cues, one to a show and always last."
                        " Width is 1 for mono and 2 for stereo, or how many outputs the matrix has."
                        " Index is a position in the output list; -1 appends.",
                        /*  `index` IS REQUIRED although -1 is the ordinary
                            answer, because the identifier after it is the
                            optional one: `withId` fills a trailing argument
                            and cannot fill a gap, so a create sent without an
                            index would record its drawn identifier where the
                            index goes and refuse itself on replay. Found by
                            replaying a session rather than by reading. */
                        { { "kind", 's', false }, { "width", 'i', false },
                          { "index", 'i', false }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 3 ? args[3].getString() : std::string {};

                            const auto edit = document.createBus (args[0].getString(),
                                                                  args[1].getInt32(),
                                                                  args[2].getInt32(), id);

                            return fromEdit (edit, withId (args, 3, edit.id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "bus.delete",
                        "Takes an output away and repacks the ones after it. Every route that"
                        " named it goes too, and every processor input that fed from it is left"
                        " feeding from nowhere - all in one undoable step.",
                        { { "bus", 's', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.removeBus (args[0].getString()), args);
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "bus.move",
                        "Puts an output at another place in the list. Index is a position in the"
                        " list as it stands, as object.move's is.",
                        { { "bus", 's', false }, { "index", 'i', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.moveBus (args[0].getString(),
                                                               args[1].getInt32()), args);
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "bus.width",
                        "Makes an output mono, stereo or wider, and repacks the ones after it."
                        " Narrowing drops the channels at its end.",
                        { { "bus", 's', false }, { "width", 'i', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.resizeBus (args[0].getString(),
                                                                 args[1].getInt32()), args);
                        } });

        //----------------------------------------------------------------------
        /*  THE NAMED INPUTS (Phase 9b, namespace draft §18.3): the output
            layout's four for the other side of the interface, for its reason -
            the logical inputs are the running sum of the widths before each
            input and nothing else may set them. `inputPatch` follows the list
            until `inputPatchSettled`, as `outputPatch` follows the buses. The
            index is required for `bus.create`'s reason: the identifier after
            it is the optional one. */
        registry.add ({ "input.create",
                        "Adds a named input to the show: a microphone or a line, one to eight"
                        " channels wide, packed onto the logical inputs. Index is a position in"
                        " the input list; -1 appends.",
                        { { "width", 'i', false }, { "index", 'i', false }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};

                            const auto edit = document.createInput (args[0].getInt32(),
                                                                    args[1].getInt32(), id);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        registry.add ({ "input.delete",
                        "Takes a named input away and repacks the ones after it.",
                        { { "input", 's', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.removeInput (args[0].getString()), args);
                        } });

        registry.add ({ "input.move",
                        "Puts a named input at another place in the list. Index is a position in"
                        " the list as it stands.",
                        { { "input", 's', false }, { "index", 'i', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.moveInput (args[0].getString(),
                                                                 args[1].getInt32()), args);
                        } });

        registry.add ({ "input.width",
                        "Makes a named input mono, stereo or wider, up to eight channels, and"
                        " repacks the ones after it.",
                        { { "input", 's', false }, { "width", 'i', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.resizeInput (args[0].getString(),
                                                                   args[1].getInt32()), args);
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "channel.create",
                        "Adds a channel to the live rack: one position in the pool a cue's insert"
                        " claims. Makes the rack if the show has none. A name, when given, is"
                        " written with it.",
                        { { "class", 's', false }, { "id", 's', true }, { "name", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto name = args.size() > 2 ? args[2].getString() : std::string {};

                            const auto edit = document.createRackChannel (args[0].getString(), id, {}, name);

                            return fromEdit (edit, withId (args, 1, edit.id));
                        } });

        /*  AN AUX (namespace draft §93): a shared rack channel, made in one
            step so its undo is one too. Fed by the cues' sends; its own sound
            is set on it afterwards, as a cue's is. */
        registry.add ({ "aux.create",
                        "Adds an aux to the live rack: a shared channel the cues send into, with a"
                        " chain, a level, a direct out and sends of its own. Class is mono,"
                        " monoToStereo or stereo. Makes the rack if the show has none.",
                        { { "class", 's', false }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 1 ? args[1].getString() : std::string {};

                            const auto edit = document.createRackChannel (args[0].getString(), id, "shared");

                            return fromEdit (edit, withId (args, 1, edit.id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "feed.create",
                        "Adds a destination to a media cue that is a processor input rather than"
                        " a bus: the audio goes there and the cue claims the slot.",
                        { { "cue", 's', false }, { "slot", 's', false },
                          { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};

                            const auto edit = document.createFeed (args[0].getString(),
                                                                   args[1].getString(),
                                                                   id);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "insert.create",
                        "Has a media cue claim a rack channel: an exclusive channel is held while"
                        " the cue plays, so a mic cue fired on it waits, and a channel already held"
                        " leaves the cue playing with a warning. The claim routes no sound - a cue's"
                        " plugins are its own chain.",
                        { { "cue", 's', false }, { "channel", 's', false },
                          { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};

                            const auto edit = document.createInsert (args[0].getString(),
                                                                     args[1].getString(),
                                                                     id);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "trigger.create",
                        "Adds a trigger to a cue: what fires it when nobody presses GO. Settings it"
                        " is born with follow the identifier as attribute-value pairs - key F6.",
                        { { "cue", 's', false }, { "kind", 's', false },
                          { "id", 's', true }, { "attribute", 's', true, true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};
                            const auto attributes = pairsFrom (args, 3);

                            if (! attributes)
                                return Outcome::rejected (reason::badValue);

                            const auto edit = document.createTrigger (args[0].getString(),
                                                                      args[1].getString(),
                                                                      id, *attributes);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        //----------------------------------------------------------------------
        /*  A BINDING (namespace draft §74): a control wired to a number. The
            cue empty for one live while the show is open; its settings follow
            the identifier as a cue's do - source midi, number 7, target level. */
        registry.add ({ "binding.create",
                        "Adds a binding: a MIDI control or an OSC address wired to a number, scaled into"
                        " its range - live while the show is open, or for each run of the cue named."
                        " Settings it is born with follow the identifier as attribute-value pairs.",
                        { { "cue", 's', false }, { "id", 's', true }, { "attribute", 's', true, true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto attributes = pairsFrom (args, 2);

                            if (! attributes)
                                return Outcome::rejected (reason::badValue);

                            const auto edit = document.createBinding (args[0].getString(), id, *attributes);
                            return fromEdit (edit, withId (args, 1, edit.id));
                        } });

        /*  LEARN (namespace draft §74, ARD): the next control that moves becomes
            this binding's endpoint, written by `binding:<id>` as one
            `node.setMany` once it has moved. What listens is serve's bridge,
            which specialises this (binding/BindingBridge.h, `hearCommands`);
            here is the door alone - a binding of this show, which may be
            edited - so a replay and a rig with no inputs answer as serve does.
            Empty, or nothing, stops listening. */
        registry.add ({ "binding.learn",
                        "Listens for the next MIDI control or OSC address that moves, and makes it this"
                        " binding's: its port, channel, kind and number, or its address and argument."
                        " Empty stops listening.",
                        { { "binding", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.empty() ? std::string {} : args.front().getString();

                            if (id.empty())
                                return Outcome::ok (args);

                            if (! document.findById (id).hasType ("Binding"))
                                return Outcome::rejected (reason::unknownId);

                            if (document.isLocked())
                                return Outcome::rejected (reason::locked);

                            return Outcome::ok (args);
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "group.role",
                        "Gives a group its header or its footer - the cue lists that run before"
                        " its members and at its exit. Asking twice answers with the one it has.",
                        { { "group", 's', false }, { "role", 's', false },
                          { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};

                            const auto edit = document.createRole (args[0].getString(),
                                                                   args[1].getString(),
                                                                   id);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "list.persistent",
                        "Gives a list its persistent section - the cues that should be running"
                        " at all times, checked after every trigger. Asking twice answers with the"
                        " one it has.",
                        { { "list", 's', false }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto edit = document.createPersistent (args[0].getString(), id);
                            return fromEdit (edit, withId (args, 1, edit.id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "port.create",
                        "Declares a MIDI port the show can send on.",
                        { { "name", 's', false }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto edit = document.createPort (args[0].getString(), id);

                            return fromEdit (edit, withId (args, 1, edit.id));
                        } });

        //----------------------------------------------------------------------
        /*  A CONTROL SURFACE AND ITS STRIPS, IN ONE COMMAND (PRD §3.16,
            2026-09-23). A surface with no strips is a box nobody can use, and
            making the strips one at a time would be a gesture per fader - so
            the profile says how many and they arrive together.

            THE RECORD CARRIES EVERY IDENTIFIER IT DREW: the profile, the name
            (empty when none was given, so the positions below it hold), the
            surface's, then each strip's in order. A replay draws none of its
            own - the `go` shape, whose record carries every run a press made. */
        registry.add ({ "surface.create",
                        "Declares a control surface of a profile - virtual, mcu, d700, midiPads -"
                        " with the strips that profile has.",
                        { { "profile", 's', false }, { "name", 's', true }, { "id", 's', true },
                          { "strip", 's', true, true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto name = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};

                            std::vector<std::string> stripIds;

                            for (std::size_t i = 3; i < args.size(); ++i)
                                stripIds.push_back (args[i].getString());

                            std::vector<std::string> made;
                            const auto edit = document.createSurface (args[0].getString(), name, id,
                                                                      stripIds, made);

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            std::vector<osc::Value> applied { args[0], osc::Value::string (name),
                                                              osc::Value::string (edit.id) };

                            for (const auto& strip : made)
                                applied.push_back (osc::Value::string (strip));

                            return Outcome::ok (std::move (applied));
                        } });

        //----------------------------------------------------------------------
        /*  AN EXTENSION, AND THE STRIPS ITS FADERS NEED, IN ONE COMMAND
            (namespace draft §172, the author 2026-12-19): one undo step, as
            the surface's own creation is. THE RECORD CARRIES THE STRIPS IT
            MADE, after the surface and the port (empty for none yet), so a
            replay draws none of its own. */
        registry.add ({ "surface.extend",
                        "Adds an extension to a Mackie or a D700 surface: one more line of eight"
                        " faders after its master section, on a port or on none yet, with the"
                        " strips its faders need.",
                        { { "surface", 's', false }, { "port", 's', true }, { "strip", 's', true, true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto surfaceId = args[0].getString();
                            const auto port = args.size() > 1 ? args[1].getString() : std::string {};

                            std::vector<std::string> stripIds;

                            for (std::size_t i = 2; i < args.size(); ++i)
                                stripIds.push_back (args[i].getString());

                            std::vector<std::string> made;
                            const auto edit = document.extendSurface (surfaceId, port, stripIds, made);

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            std::vector<osc::Value> applied { osc::Value::string (surfaceId),
                                                              osc::Value::string (port) };

                            for (const auto& strip : made)
                                applied.push_back (osc::Value::string (strip));

                            return Outcome::ok (std::move (applied));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "strip.create",
                        "Adds a strip at the end of a surface - one more pad, or a strip a"
                        " Mackie's fader banks bring up.",
                        { { "surface", 's', false }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto edit = document.createStrip (args[0].getString(), id);

                            return fromEdit (edit, withId (args, 1, edit.id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "dca.create",
                        "Declares a DCA: a trim that the cues and groups marked with it follow.",
                        { { "name", 's', true }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto name = args.empty() ? std::string {} : args[0].getString();
                            const auto id = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto edit = document.createDca (name, id);

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            return Outcome::ok ({ osc::Value::string (name),
                                                  osc::Value::string (edit.id) });
                        } });

        //----------------------------------------------------------------------
        /*  A SERIAL PORT (namespace draft §51, ACR; PC.10): an Arduino on USB
            and its kind, by the name a person reads. Its path on this machine
            and its speed are said afterwards with `node.set`. The drawn
            identifier rides last, as dca.create's does. */
        registry.add ({ "serial.create",
                        "Declares a serial port: an Arduino or any device on a serial line.",
                        { { "name", 's', true }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto name = args.empty() ? std::string {} : args[0].getString();
                            const auto id = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto edit = document.createSerial (name, id);

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            return Outcome::ok ({ osc::Value::string (name),
                                                  osc::Value::string (edit.id) });
                        } });

        //----------------------------------------------------------------------
        /*  PHASE 8a'S CANVASES AND OUTPUTS (namespace draft 35): what video
            cues are laid onto, and the displays that show it. The drawn
            identifier rides last, as dca.create's does, so a replay makes the
            same object. */
        registry.add ({ "canvas.create",
                        "Declares a canvas: the flat picture video cues are laid onto, 1920 by 1080"
                        " until its size is set.",
                        { { "name", 's', true }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto name = args.empty() ? std::string {} : args[0].getString();
                            const auto id = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto edit = document.createCanvas (name, id);

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            return Outcome::ok ({ osc::Value::string (name),
                                                  osc::Value::string (edit.id) });
                        } });

        registry.add ({ "videoOutput.create",
                        "Declares a video output: a display on this machine showing one canvas"
                        " through its own mapping. The canvas may be empty, and shows black.",
                        { { "name", 's', true }, { "canvas", 's', true }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto name = args.empty() ? std::string {} : args[0].getString();
                            const auto canvas = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};
                            const auto edit = document.createVideoOutput (name, canvas, id);

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            return Outcome::ok ({ osc::Value::string (name),
                                                  osc::Value::string (canvas),
                                                  osc::Value::string (edit.id) });
                        } });

        /*  A VIDEO INPUT (namespace draft 44, YB): a picture another program
            sends, by kind and by the name it sends under; the drawn identifier
            last, as an output's. */
        registry.add ({ "videoInput.create",
                        "Declares a video input: a picture another program sends over NDI, Spout or"
                        " Syphon, or one a device on this machine brings in - a card's input, a camera -"
                        " which a capture cue shows. The sender may be empty and picked after.",
                        { { "name", 's', true }, { "kind", 's', true }, { "sender", 's', true }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto name = args.empty() ? std::string {} : args[0].getString();
                            const auto kind = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto sender = args.size() > 2 ? args[2].getString() : std::string {};
                            const auto id = args.size() > 3 ? args[3].getString() : std::string {};
                            const auto edit = document.createVideoInput (name, kind, sender, id);

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            return Outcome::ok ({ osc::Value::string (name), osc::Value::string (kind),
                                                  osc::Value::string (sender), osc::Value::string (edit.id) });
                        } });

        /*  A VIDEO INSERT (namespace draft 44, YE): a cue's picture to another
            program and back - its kind, the name it is sent under, the name
            it comes back under; the drawn identifier last. */
        registry.add ({ "videoInsert.create",
                        "Declares a video insert: a cue's picture sent to another program over Spout,"
                        " Syphon or NDI, and what comes back shown in its place. A cue switches it in.",
                        { { "name", 's', true }, { "kind", 's', true }, { "sendName", 's', true },
                          { "returnSender", 's', true }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto word = [&args] (std::size_t at)
                            {
                                return args.size() > at ? args[at].getString() : std::string {};
                            };

                            const auto edit = document.createVideoInsert (word (0), word (1), word (2), word (3), word (4));

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            return Outcome::ok ({ osc::Value::string (word (0)), osc::Value::string (word (1)),
                                                  osc::Value::string (word (2)), osc::Value::string (word (3)),
                                                  osc::Value::string (edit.id) });
                        } });

        /*  A ZONE ON AN OUTPUT (namespace draft 40, WY): a further canvas over
            the output's own, through a warp of its own, on top of the zones it
            has. Taken away with `object.delete`, changed with `node.set`. */
        registry.add ({ "zone.create",
                        "Lays a further canvas on a video output, through a warp of its own, over"
                        " what the output already shows. The canvas may be empty.",
                        { { "output", 's', false }, { "canvas", 's', true }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto output = args[0].getString();
                            const auto canvas = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};
                            const auto edit = document.createZone (output, canvas, id);

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            return Outcome::ok ({ osc::Value::string (output),
                                                  osc::Value::string (canvas),
                                                  osc::Value::string (edit.id) });
                        } });

        /*  AN OSC CUE'S FURTHER MESSAGE (namespace draft 45, YP): one more
            address and value list after the cue's own, at the end of its
            messages. Changed with `node.set` at /godot/message/<id>, taken
            away with `object.delete` - or made the cue's own, which is how
            the first message is removed. */
        registry.add ({ "message.create",
                        "Adds a message to an OSC cue, after its own and the messages it has: an address and a"
                        " list of values, either of which may be empty.",
                        { { "cue", 's', false }, { "address", 's', true }, { "value", 's', true },
                          { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto cue = args[0].getString();
                            const auto address = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto value = args.size() > 2 ? args[2].getString() : std::string {};
                            const auto id = args.size() > 3 ? args[3].getString() : std::string {};
                            const auto edit = document.createMessage (cue, address, value, id);

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            return Outcome::ok ({ osc::Value::string (cue), osc::Value::string (address),
                                                  osc::Value::string (value), osc::Value::string (edit.id) });
                        } });

        /*  A CURVE ON ONE VALUE OF A MESSAGE (namespace draft 45): under the
            cue for its own message, under a message for that one. Its points
            are written with `node.set` at /godot/curve/<id>/points. */
        registry.add ({ "curve.create",
                        "Adds a curve to one value of an OSC cue's message - the cue's own, or a further"
                        " message - moving it over the cue's own time.",
                        { { "parent", 's', false }, { "arg", 'i', false }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto parent = args[0].getString();
                            const auto arg = args[1].getInt32();
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};
                            const auto edit = document.createCurve (parent, arg, id);

                            if (! edit.ok)
                                return Outcome::rejected (edit.reason);

                            return Outcome::ok ({ osc::Value::string (parent), osc::Value::int32 (arg),
                                                  osc::Value::string (edit.id) });
                        } });

        registry.add ({ "message.promote",
                        "Makes a message its OSC cue's own - its address and values the cue's - and takes the"
                        " message away, in one edit.",
                        { { "id", 's', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.promoteMessage (args[0].getString()), args);
                        } });

        //----------------------------------------------------------------------
        /*  PHASE 9a'S PLUGIN SET (decision AE): the processors every voice
            carries, declared once as the tracks are. All four words are
            explicit on the record, so a replay on a machine that has never
            scanned makes the same entry; the drawn identifier rides last. */
        registry.add ({ "plugin.create",
                        "Declares a plugin in the show's set: every voice carries it, switched off,"
                        " until a cue switches it in. Name, the scan's identifier, format and path.",
                        { { "name", 's', false }, { "identifier", 's', false },
                          { "format", 's', false }, { "path", 's', false }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 4 ? args[4].getString() : std::string {};
                            const auto edit = document.createPlugin (args[0].getString(),
                                                                     args[1].getString(),
                                                                     args[2].getString(),
                                                                     args[3].getString(), id);

                            return fromEdit (edit, withId (args, 4, edit.id));
                        } });

        /*  PHASE 9b: a plugin at the end of a rack channel's chain (namespace
            draft 18.3). Its own command rather than an argument on
            `plugin.create`, whose identifier is its trailing optional one: a
            log written before would read the channel as the identifier. */
        registry.add ({ "channel.plugin",
                        "Adds a plugin at the end of a rack channel's chain: loaded switched off when"
                        " the graph is built, switched in by the mic cues through the channel. Name,"
                        " the scan's identifier, format and path.",
                        { { "channel", 's', false }, { "name", 's', false }, { "identifier", 's', false },
                          { "format", 's', false }, { "path", 's', false }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 5 ? args[5].getString() : std::string {};
                            const auto edit = document.createChannelPlugin (args[0].getString(),
                                                                            args[1].getString(),
                                                                            args[2].getString(),
                                                                            args[3].getString(),
                                                                            args[4].getString(), id);

                            return fromEdit (edit, withId (args, 5, edit.id));
                        } });

        /*  FROM A CUE'S FX PANEL (namespace draft 105, the author: "add effects
            straight from the FX panel of a cue"): the plugin made where the
            cue's chain lives and switched in on it, one step and one undo. Both
            drawn identifiers ride last, the entry's then the insert's, so a
            replay makes the same two. */
        registry.add ({ "cue.plugin",
                        "Adds a plugin to the chain a cue plays through and switches it in on that cue,"
                        " in one step: an entry of the show's set for a media cue, a plugin at the end"
                        " of its rack channel's chain for a mic cue, one of its own chain's for an aux."
                        " The cue, then name, the scan's identifier, format and path.",
                        { { "cue", 's', false }, { "name", 's', false }, { "identifier", 's', false },
                          { "format", 's', false }, { "path", 's', false },
                          { "plugin", 's', true }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto pluginId = args.size() > 5 ? args[5].getString() : std::string {};
                            const auto fxId = args.size() > 6 ? args[6].getString() : std::string {};
                            std::string made;

                            const auto edit = document.createCuePlugin (args[0].getString(), args[1].getString(),
                                                                        args[2].getString(), args[3].getString(),
                                                                        args[4].getString(), made, pluginId, fxId);

                            return fromEdit (edit, withId (withId (args, 5, made), 6, edit.id));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "mount.create",
                        "Declares a foreign namespace to be mounted at a prefix.",
                        { { "prefix", 's', false }, { "namespace", 's', false },
                          { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};

                            const auto edit = document.createMount (args[0].getString(),
                                                                    args[1].getString(),
                                                                    id);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        //----------------------------------------------------------------------
        /*  One delete for every kind of object, because the identifier says what
            it is and a second command would only give a caller a way to be
            wrong about it. Deleting a group takes its contents with it. */
        registry.add ({ "object.delete",
                        "Deletes an object and everything inside it.",
                        { { "id", 's', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.remove (args[0].getString()), args);
                        } });

        //----------------------------------------------------------------------
        /*  COPY AND PASTE (author, 2026-09-18). Copy is a read that leaves a
            fragment where the tree publishes it (`document/clipboard`); paste
            is the write, one transaction however many cues, its record
            carrying the names it drew so a replay draws none. The fragment
            travels between two windows on the operating system's clipboard,
            which is why it is text and why paste takes it as an argument
            rather than reading the engine's own copy. */
        registry.add ({ "document.copy",
                        "Copies cues, by id, into the clipboard the tree publishes as canonical XML.",
                        { { "ids", 's', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            document.copyToClipboard (splitWords (args[0].getString()));
                            return Outcome::ok (args);
                        } });

        registry.add ({ "document.paste",
                        "Pastes a fragment's cues into a list or group at a member position, under"
                        " new ids; the record carries the ids drawn.",
                        { { "parent", 's', false }, { "index", 'i', false },
                          { "fragment", 's', false }, { "ids", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto ids = args.size() > 3 ? splitWords (args[3].getString())
                                                             : std::vector<std::string> {};

                            const auto edit = document.paste (args[0].getString(), args[1].getInt32(),
                                                              args[2].getString(), ids);

                            return fromEdit (edit, withId (args, 3, edit.id));
                        } });

        //----------------------------------------------------------------------
        /*  PART OF A CUE, COPIED AND PASTED (namespace draft §38, WO): the
            foot panel's Copy and Paste. Copy is a read that leaves the part
            where the tree publishes it (`document/partClipboard`); paste is
            the write, onto every cue named, one transaction however many, its
            record carrying the names of the sends, inserts and Ranges it made
            so a replay draws none. The fragment says which parts it holds, so
            paste takes no part word of its own. */
        registry.add ({ "cue.copyPart",
                        "Copies part of a cue - eq, sends, fx, time, curves (every lane: level, EQ,"
                        " dynamics and each send's), or several, space-separated - into the part"
                        " clipboard the tree publishes.",
                        { { "part", 's', false }, { "cue", 's', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.copyPartToClipboard (args[0].getString(),
                                                                           args[1].getString()),
                                             args);
                        } });

        registry.add ({ "cue.pastePart",
                        "Pastes a part fragment onto cues, by id, each part replaced whole, as one"
                        " edit; the record carries the ids of what it made. `lengths`, one a cue and"
                        " space-separated, is how long each one's file is (namespace draft 173): time"
                        " and loops pasted onto a shorter file leave out the slices past its end and"
                        " run the one across it to the end. Nought, or none, is a length not known.",
                        { { "fragment", 's', false }, { "cues", 's', false }, { "ids", 's', true },
                          { "lengths", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto ids = args.size() > 2 ? splitWords (args[2].getString())
                                                             : std::vector<std::string> {};

                            std::vector<double> lengths;

                            if (args.size() > 3)
                                for (const auto& word : splitWords (args[3].getString()))
                                    lengths.push_back (osc::parseDouble (word).value_or (0.0));

                            const auto edit = document.pastePart (args[0].getString(),
                                                                  splitWords (args[1].getString()), ids, lengths);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        //----------------------------------------------------------------------
        /*  CUE TEMPLATES (namespace draft §38, WP): a set of a cue's settings
            kept under a name - saved from a cue, applied to cues, a cue born
            from one in one step. Stamped, never linked (PRD §4.12). */
        registry.add ({ "cueTemplate.create",
                        "Keeps a media or video cue's settings - everything not bound to its file - as a"
                        " named cue template at the end of the show's.",
                        { { "name", 's', false }, { "cue", 's', false }, { "id", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 2 ? args[2].getString() : std::string {};
                            const auto edit = document.createCueTemplate (args[0].getString(), args[1].getString(), id);
                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        registry.add ({ "cueTemplate.save",
                        "Takes a cue's settings into a cue template already there, a cue of its kind.",
                        { { "template", 's', false }, { "cue", 's', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.saveCueTemplate (args[0].getString(), args[1].getString()), args);
                        } });

        registry.add ({ "cueTemplate.apply",
                        "Stamps a cue template onto cues, by id, each part replaced whole, as one edit;"
                        " the record carries the ids of what it made.",
                        { { "template", 's', false }, { "cues", 's', false }, { "ids", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto ids = args.size() > 2 ? splitWords (args[2].getString())
                                                             : std::vector<std::string> {};

                            const auto edit = document.applyCueTemplate (args[0].getString(),
                                                                         splitWords (args[1].getString()), ids);

                            return fromEdit (edit, withId (args, 2, edit.id));
                        } });

        /*  A CUE BORN FROM A TEMPLATE, as `cue.create` is born with its pairs:
            one step, the pairs after the two identifiers so the record carries
            both - the cue's and its children's. */
        registry.add ({ "cue.createFrom",
                        "Creates a media or video cue from a cue template inside a list or a group, with"
                        " any settings it is born with given as attribute-value pairs, which win over the"
                        " template's.",
                        { { "parent", 's', false }, { "index", 'i', false },
                          { "template", 's', false }, { "name", 's', false },
                          { "id", 's', true }, { "ids", 's', true }, { "attribute", 's', true, true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args.size() > 4 ? args[4].getString() : std::string {};
                            const auto ids = args.size() > 5 ? splitWords (args[5].getString())
                                                             : std::vector<std::string> {};
                            const auto attributes = pairsFrom (args, 6);

                            if (! attributes)
                                return Outcome::rejected (reason::badValue);

                            std::string children;
                            const auto edit = document.createCueFrom (args[0].getString(), args[1].getInt32(),
                                                                      args[2].getString(), args[3].getString(),
                                                                      id, ids, *attributes, children);

                            return fromEdit (edit, withId (withId (args, 4, edit.id), 5, children));
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "object.move",
                        "Moves an object to a new parent and position.",
                        { { "id", 's', false }, { "parent", 's', false },
                          { "index", 'i', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.move (args[0].getString(),
                                                            args[1].getString(),
                                                            args[2].getInt32()),
                                             args);
                        } });

        /*  SEVERAL CUES DRAGGED AT ONCE (namespace draft §111): one record,
            one step to undo, all of them or none. */
        registry.add ({ "object.moveMany",
                        "Moves several cues, space-separated, into a parent at a position, together and in"
                        " that order: all of them or none, one step to undo.",
                        { { "ids", 's', false }, { "parent", 's', false },
                          { "index", 'i', false } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return fromEdit (document.moveMany (splitWords (args[0].getString()),
                                                                args[1].getString(),
                                                                args[2].getInt32()),
                                             args);
                        } });

        //----------------------------------------------------------------------
        /*  The value write, and the only one. PRD §4.11 wants every action to be
            a named command; a property edit is `node.set` against the address
            the parameter tree publishes, so a client that can read the namespace
            can write to it without a second vocabulary.

            THE VALUE IS DECLARED '*', which is the registry's "whatever the
            target says". A write to a `d` node carries a double and a write to
            an `s` node carries a string, and there is no way to know which
            until the address has been resolved - which is the draft's point
            that node.set has no /cmd node because its signature IS the
            target's.

            Nothing is loosened by that. Every value takes the same road it
            always did: it becomes canonical text, and the schema parses that
            text against the row the address resolves to. So a client sending
            the string "3" to an integer node and one sending the integer 3
            produce the identical document, and neither can put a word into a
            number - the check simply happens one layer in, where the type is
            actually known, rather than at a parameter list that cannot know
            it. */
        /*  ONE VALUE THROUGH EVERY DOOR `node.set` HAS, as a function both
            value writes share (namespace draft §30.11): `node.setMany` writes
            each of its pairs through this and nothing else, so a value reaches
            a mount, a live row, the layer a locked show rides in or the
            document by the same road whichever command carried it. Shared by
            pointer because both handlers hold it and the doors it captures are
            moved in once. */
        using WriteOne = std::function<Outcome (const std::vector<osc::Value>&)>;

        const auto writeOne = std::make_shared<const WriteOne> (
            [&document, toForeign = std::move (foreign), toLive = std::move (live)]
            (const std::vector<osc::Value>& args) -> Outcome
            {
                const auto address = args[0].getString();

                /*  THE DOCUMENT FIRST, ALWAYS. `/godot` is Go.dot's and a
                    mount prefix may not be `/`, so the two can never both
                    claim an address - but asking the show first means a mount
                    could never shadow it even if that rule were ever relaxed. */
                if (toForeign && address.rfind ("/godot", 0) != 0)
                    return toForeign (address, osc::Values (args.begin() + 1, args.end()));

                /*  ONE VALUE FOR A ROW OF THE SHOW: the tail `node.set` takes is
                    a device's (namespace draft §45), and a row given three
                    values has been given a list it cannot hold. */
                if (args.size() != 2)
                    return Outcome::rejected (reason::typeMismatch);

                const auto text = canonicalText (args[1]);

                if (! text.has_value())
                    return Outcome::rejected (reason::typeMismatch);

                /*  A ROW A HAND RIDES, answered in front of the document
                    because the document cannot hold it: a fader's trim is
                    `persist=none`. Asked after the text is canonical, so the
                    live door and the document parse a value from the same
                    spelling. */
                if (toLive)
                    if (auto outcome = toLive (address, *text, args))
                        return std::move (*outcome);

                /*  A CUE'S STRIP, GIVEN BY A HAND (namespace draft §168, BQQ):
                    the strip another member of its bank has makes a pool with
                    it, and a pool's member given another strip leaves its
                    pool - here, the door the window's menu, a script and the
                    MCP server all write through, and not in `setAttribute`:
                    a pin written there, as a door's own edit writes one, keeps
                    first-wins (§16.5), as a show opened does. */
                if (auto pooled = document.stripWrite (address, *text))
                    return fromEdit (*pooled, args);

                return fromEdit (document.setAttribute (address, *text), args);
            });

        registry.add ({ "node.set",
                        "Sets one value, by its address in the parameter tree; a device's node of several"
                        " arguments takes them all, the first as the value and the rest after it.",
                        { { "address", 's', false }, { "value", '*', false }, { "more", '*', true, true } },
                        true,
                        [writeOne] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return (*writeOne) (args);
                        } });

        //----------------------------------------------------------------------
        /*  ONE GESTURE OVER SEVERAL ADDRESSES (namespace draft §30.11, the
            author's RA: "one gesture is one undo"). A fader dragged over six
            picked cues, a field typed over a selection, a strip's Role that
            names a DCA: N values that are one decision. As N `node.set`s they
            were N records and N steps of Undo, and a drag over six cues opened
            a step on nearly every write, since a run joins only one address.

            `address value` PAIRS, like `cue.create`'s, written in order through
            `node.set`'s own doors (`writeOne` above) - so a locked show's EQ and
            sends still ride live in its layer, unsaved (AJ-AP), and a value
            the document takes goes through its one write door - as ONE
            command: one record, one transaction, and the same set of addresses
            from the same origin within the window joins it, as one address does
            for `node.set` (`ShowDocument::beginTransaction`).

            ALL OR NONE. Every pair is looked at before any is written - an
            address and a value it can be, no address twice, none that is not
            Go.dot's or is a hand's ride - and then the set is TRIED: written
            pair by pair through the doors on no history at all
            (`ShowDocument::ScopedUndoSuppression`), and put back whatever the
            doors said - the document's values by `ShowDocument::ScopedKeep`,
            the live layer by the live side's own keeping. A pair a door
            refused refuses the set, and nothing has reached the history. Only
            a set every door took is written again, for real, into the step the
            transaction hook opened or joined.

            TRIED, NOT WRITTEN AND TAKEN BACK. The first build wrote the set into
            its step and, on a refusal, took the step off with JUCE's
            `undoCurrentTransactionOnly` - which also hands back, as Redo, a step
            the operator had undone and then replaced, kept aside by JUCE ever
            since; Redo then wrote an old value over the new one, and the new
            one was lost (namespace draft §30.11, the review of 72e5723). A try
            on no history never touches the stack, so a refused set leaves it
            as a refused `node.set` does: no step, and the coalescing key the
            hook set, which a write to another address does not join.

            The refusal is the door's reason, and the address it was refused at
            is said after the command at `/godot/engine/lastError`
            (`Outcome::detail`). */
        registry.add ({ "node.setMany",
                        "Sets several values as one edit, by their addresses, given as address-value pairs:"
                        " all of them or none, one record and one step to undo.",
                        { { "address", 's', false }, { "value", '*', false }, { "more", '*', true, true } },
                        true,
                        [&document, writeOne, several = std::move (many)] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto refusedAt = [] (std::string why, std::string where)
                            {
                                auto outcome = Outcome::rejected (std::move (why));
                                outcome.detail = std::move (where);
                                return outcome;
                            };

                            //  A value missing its address is a message cut short.
                            if (args.size() % 2 != 0)
                                return Outcome::rejected (reason::arity);

                            std::vector<std::string> seen;

                            for (std::size_t at = 0; at < args.size(); at += 2)
                            {
                                if (! args[at].isString())
                                    return Outcome::rejected (reason::typeMismatch);

                                const auto address = args[at].getString();

                                /*  NOT A MOUNT'S NODE, which leaves the machine
                                    the moment it is written and cannot be put
                                    back (TG), and not a hand's ride, which is
                                    no decision and opens no step (TH): both are
                                    `node.set`'s alone. */
                                if (address.rfind ("/godot", 0) != 0 || (several.isRide && several.isRide (address)))
                                    return refusedAt (reason::badAddress, address);

                                //  Twice in one set is two answers to one question.
                                if (std::find (seen.begin(), seen.end(), address) != seen.end())
                                    return refusedAt (reason::badValue, address);

                                if (! canonicalText (args[at + 1]).has_value())
                                    return refusedAt (reason::typeMismatch, address);

                                seen.push_back (address);
                            }

                            /*  ONE PASS OVER THE PAIRS, stopping at the first a
                                door refuses. Unrecorded, it is the try: on no
                                history, and always put back - the document and
                                the live layer as they were, the document's
                                counters too, since the doors write nothing else
                                and nothing reads the show before the tick ends.
                                Recorded, it is the write, put back only if a
                                door refuses. */
                            const auto pass = [&document, &writeOne, &several, &args, &refusedAt]
                                              (bool recorded) -> std::optional<Outcome>
                            {
                                std::optional<ShowDocument::ScopedUndoSuppression> unrecorded;

                                if (! recorded)
                                    unrecorded.emplace (document);

                                ShowDocument::ScopedKeep kept { document };
                                const auto putBackLive = several.keep ? several.keep() : std::function<void()> {};

                                std::optional<Outcome> refusal;

                                for (std::size_t at = 0; at < args.size() && ! refusal.has_value(); at += 2)
                                    if (const auto outcome = (*writeOne) ({ args[at], args[at + 1] }); ! outcome.applied)
                                        refusal = refusedAt (outcome.reason, args[at].getString());

                                if (! recorded || refusal.has_value())
                                {
                                    kept.putBack();

                                    if (putBackLive)
                                        putBackLive();
                                }

                                return refusal;
                            };

                            if (auto refusal = pass (false))
                                return std::move (*refusal);

                            /*  AND NOW FOR REAL, into the step the hook opened or
                                joined. The show and the layer are as the try
                                found them, so every door answers as it did. Were
                                one ever to refuse here, what this pass wrote is put
                                back through the history it went on - writes that
                                cancel inside the step, never a step taken off -
                                and the set is refused all the same. */
                            if (auto refusal = pass (true))
                                return std::move (*refusal);

                            return Outcome::ok (args);
                        } });

        //----------------------------------------------------------------------
        /*  UNDO IS A LOGGED COMMAND, and the alternative is a replay that
            diverges in silence.

            The rejected design was rewinding the tree from a client gesture with
            no record, and it fails for the reason every hook in this engine is a
            submitted command: a replay runs no gestures, only records, so a log
            of `cue.create`, `node.set`, `node.set` would replay into a document
            that still had the edits while the live session's did not - the same
            inputs, a different show, and `wfg replay` exiting 0 because the
            records were identical.

            WHAT STOPS THAT IS THE APPLIED ARGUMENTS. Replay compares one line
            against another and never compares the document or the stack, so the
            record carries the domain AND the name of the transaction that came
            off it: an undo that pops a differently named transaction than the
            recorded session popped writes a different line and fails on that
            record with both names on screen. It is the `go` pattern applied to
            a stack - log what was APPLIED, not what was asked.

            Which is also why the transaction name is a declared parameter and
            not only an output. A command whose own record fails its own arity
            check is a session that cannot reproduce itself; so the name is
            optional on the way in, ignored when it is supplied, and always
            written on the way out.

            THE LOCK IS ASKED IN THE HANDLER and not at a door, because undo
            knocks at none: it writes through JUCE's own actions, underneath the
            four predicates. Asked FIRST, before the domain word is read, for the
            reason `remove` gives about the identifier it has not looked up yet -
            a locked show refuses the corrected command as well, so of the two
            things that can be wrong with an `undo` tonight the lock is the one
            worth reading first. */
        registry.add ({ "undo",
                        "Takes back the last transaction on a domain's history.",
                        { { "domain", 's', true }, { "transaction", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            if (document.isLocked())
                                return Outcome::rejected (reason::locked);

                            const auto word = args.empty()
                                                ? std::string (undoDomainWord (UndoDomain::document))
                                                : args[0].getString();

                            const auto domain = undoDomainForWord (word);

                            if (! domain.has_value())
                                return Outcome::rejected (reason::badValue);

                            const auto undone = document.undo (*domain);

                            if (! undone.has_value())
                                return notMoved (document, reason::nothingToUndo);

                            return Outcome::ok (
                                { osc::Value::string (std::string (undoDomainWord (*domain))),
                                  osc::Value::string (*undone) });
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "redo",
                        "Puts back the last transaction taken off a domain's history.",
                        { { "domain", 's', true }, { "transaction", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            if (document.isLocked())
                                return Outcome::rejected (reason::locked);

                            const auto word = args.empty()
                                                ? std::string (undoDomainWord (UndoDomain::document))
                                                : args[0].getString();

                            const auto domain = undoDomainForWord (word);

                            if (! domain.has_value())
                                return Outcome::rejected (reason::badValue);

                            const auto redone = document.redo (*domain);

                            if (! redone.has_value())
                                return notMoved (document, reason::nothingToRedo);

                            return Outcome::ok (
                                { osc::Value::string (std::string (undoDomainWord (*domain))),
                                  osc::Value::string (*redone) });
                        } });

        //----------------------------------------------------------------------
        /*  ONE OF THE AGENT'S STEPS TAKEN BACK ON ITS OWN (namespace draft
            §159, BNR, BNY): any step of its list, not only the last, and
            refused `changed-since` - with what differs - when something it did
            has been changed since by anyone. From the window's list of what
            the agent did, or from the agent itself. The lock is asked first,
            as `undo` asks it: this writes through the history's own actions,
            underneath the doors. Written on the way out: the step's command,
            so a replay taking back a differently made step fails on this
            record with both on screen. */
        registry.add ({ "agent.undo",
                        "Takes back one of the agent's steps by its number, if nothing it did has been changed since.",
                        { { "step", 'i', false }, { "command", 's', true } },
                        true,
                        [&document] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            if (document.isLocked())
                                return Outcome::rejected (reason::locked);

                            const auto number = args[0].getInt32();

                            if (number <= 0)
                                return Outcome::rejected (reason::badValue);

                            const auto undone = document.undoAgentStep (static_cast<std::uint64_t> (number));

                            if (! undone.ok)
                            {
                                auto refused = Outcome::rejected (undone.reason);
                                refused.detail = undone.detail;
                                return refused;
                            }

                            return Outcome::ok ({ osc::Value::int32 (number),
                                                  osc::Value::string (undone.command) });
                        } });
    }
}

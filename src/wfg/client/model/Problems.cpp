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

#include <wfg/client/model/Problems.h>
#include <wfg/client/model/Bindings.h>
#include <wfg/client/model/Devices.h>
#include <wfg/client/model/Fx.h>
#include <wfg/client/model/InputList.h>
#include <wfg/client/model/MidiPorts.h>
#include <wfg/client/model/OutputList.h>
#include <wfg/client/model/Rack.h>
#include <wfg/client/model/Ranges.h>
#include <wfg/client/model/SerialPorts.h>
#include <wfg/client/model/SettingsPages.h>
#include <wfg/client/model/Surfaces.h>
#include <wfg/client/model/Text.h>
#include <wfg/client/model/Video.h>
#include <wfg/engine/cue/AuxLoops.h>
#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/cue/RangeEnd.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <cstdlib>
#include <set>
#include <utility>

namespace wfg::client::model
{
    namespace
    {
        namespace pageName = settingsPages;

        bool yes (const tree::TreeSnapshot& snapshot, const std::string& address)
        {
            return isYes (flag (snapshot, address));
        }

        int integer (const tree::TreeSnapshot& snapshot, const std::string& address)
        {
            return std::atoi (text (snapshot, address).c_str());
        }

        /*  THE ENGINE'S SENTENCE, without the full stop a sentence of its own
            may end with: it is followed here by where it is put right. */
        std::string clause (std::string words)
        {
            while (! words.empty() && (words.back() == '.' || words.back() == ' '))
                words.pop_back();

            return words;
        }

        void add (std::vector<Problem>& out, const char* page, std::string key, std::string word, const std::string& sentence)
        {
            out.push_back ({ page, std::move (key), std::move (word),
                             clause (sentence) + " - Show settings, " + page + "." });
        }

        void addOnce (std::vector<std::string>& keys, std::string key)
        {
            if (! key.empty() && std::find (keys.begin(), keys.end(), key) == keys.end())
                keys.push_back (std::move (key));
        }

        /*  WHAT ONE CUE NEEDS, by the keys `machineProblems` names things by,
            read by address: its kind decides which of its rows name a thing
            that can go missing. */
        std::vector<std::string> needsOfCue (const tree::TreeSnapshot& snapshot, const std::string& id,
                                             const std::string& kind, const std::string& mode,
                                             const ObjectIndex& index, const std::vector<DeviceRow>& devices,
                                             CueNeeds& needs)
        {
            const auto base = "/godot/cue/" + id + "/";
            std::vector<std::string> keys;

            const auto named = [&snapshot, &base, &keys] (const char* row, const char* prefix)
            {
                if (const auto target = text (snapshot, base + row); ! target.empty())
                    addOnce (keys, prefix + target);
            };

            /*  The plugins its FX switches in, each by the set's identifier - and
                what each listens to (namespace draft §141): an input's own
                problem is the key's, and a key naming what the show has not
                got is a problem of the cue's (BHV). */
            const auto inserts = [&snapshot, &base, &keys, &index, &needs, &id]
            {
                for (const auto& fxId : words (text (snapshot, base + "fx")))
                {
                    const auto fxBase = "/godot/fx/" + fxId + "/";

                    if (const auto plugin = text (snapshot, fxBase + "plugin"); ! plugin.empty())
                        addOnce (keys, "plugin:" + plugin);

                    const auto key = text (snapshot, fxBase + "key");

                    if (key.empty() || key == "self")
                        continue;

                    const auto isTheKey = [&key] (const ObjectIndex::Named& thing) { return thing.id == key; };

                    if (std::any_of (index.inputs.begin(), index.inputs.end(), isTheKey))
                    {
                        addOnce (keys, "input:" + key);
                        continue;
                    }

                    //  An aux is there; so is an output (§141, BIB).
                    if (std::any_of (index.rackChannels.begin(), index.rackChannels.end(),
                                     [&isTheKey] (const auto& channel) { return isTheKey (channel.first); })
                        || std::any_of (index.audioOutputs.begin(), index.audioOutputs.end(), isTheKey))
                        continue;

                    addOnce (keys, "key:" + fxId);

                    //  Once, though a shut group's member is read twice - as its row and under the group.
                    if (std::none_of (needs.lostKeys.begin(), needs.lostKeys.end(),
                                      [&fxId] (const CueNeeds::LostKey& lost) { return lost.fxId == fxId; }))
                        needs.lostKeys.push_back ({ id, fxId, text (snapshot, fxBase + "name"), key });
                }

                /*  AND ITS OWN DYNAMICS' KEY (namespace draft §141), the same
                    way: an input's problems are its own, an aux is there, and a
                    word naming neither is a lost key - its compressor rests and
                    its gate shuts. */
                if (const auto key = text (snapshot, base + "dynKey"); ! key.empty() && key != "self")
                {
                    const auto isTheKey = [&key] (const ObjectIndex::Named& thing) { return thing.id == key; };

                    if (std::any_of (index.inputs.begin(), index.inputs.end(), isTheKey))
                        addOnce (keys, "input:" + key);
                    else if (std::none_of (index.rackChannels.begin(), index.rackChannels.end(),
                                           [&isTheKey] (const auto& channel) { return isTheKey (channel.first); })
                             && std::none_of (index.audioOutputs.begin(), index.audioOutputs.end(), isTheKey))
                    {
                        const auto stage = "dyn:" + id;
                        addOnce (keys, "key:" + stage);

                        if (std::none_of (needs.lostKeys.begin(), needs.lostKeys.end(),
                                          [&stage] (const CueNeeds::LostKey& lost) { return lost.fxId == stage; }))
                            needs.lostKeys.push_back ({ id, stage, "its dynamics", key });
                    }
                }
            };

            const auto file = [&snapshot, &base, &keys, &needs, &id]
            {
                if (const auto name = text (snapshot, base + "file"); ! name.empty())
                {
                    addOnce (keys, "file:" + id);
                    addOnce (keys, "range:" + id);
                    needs.files.emplace_back (id, name);
                }
            };

            if (kind == "media")
            {
                addOnce (keys, "audio");
                addOnce (keys, "slices:" + id);
                addOnce (keys, "matrix:" + id);
                addOnce (keys, "layout:" + id);
                inserts();
                file();
            }
            else if (kind == "mic")
            {
                addOnce (keys, "audio");
                named ("input", "input:");

                //  The rack channel it plays through, and that channel's plugins.
                if (const auto channel = text (snapshot, base + "channel"); ! channel.empty())
                    for (const auto& plugin : words (text (snapshot, "/godot/slot/" + channel + "/plugins")))
                        addOnce (keys, "plugin:" + plugin);

                inserts();
            }
            else if (kind == "video")
            {
                addOnce (keys, "renderer");

                //  Every output its canvas is shown on, as an output's own canvas or a zone's.
                if (const auto canvas = text (snapshot, base + "canvas"); ! canvas.empty())
                    if (const auto found = index.outputsOfCanvas.find (canvas); found != index.outputsOfCanvas.end())
                        for (const auto& output : found->second)
                            addOnce (keys, "videoOutput:" + output);

                named ("videoInput", "videoInput:");
                named ("videoInsert", "videoInsert:");
                file();
            }
            else if (kind == "midi")
            {
                named ("port", "port:");
            }
            else if (kind == "process" || kind == "script")
            {
                named ("midiIn", "port:");
                named ("midiIn", "portIn:");     // it listens: the input alone away is its problem too
                named ("midiOut", "port:");
            }
            else if (kind == "osc")
            {
                if (const auto device = deviceOf (text (snapshot, base + "address"), devices); ! device.empty())
                    addOnce (keys, "device:" + device);

                for (const auto& [cue, clause] : index.unverified)
                    if (cue == id)
                    {
                        addOnce (keys, "verify:" + id);

                        if (std::none_of (needs.unverified.begin(), needs.unverified.end(),
                                          [&id] (const Problem& said) { return said.key == "verify:" + id; }))
                            needs.unverified.push_back ({ {}, "verify:" + id, "no answer",
                                                          "No answer: " + clause + " - GO fails it until its wait, its address"
                                                          " or the device is changed" });
                    }
            }
            else if (kind == "timecode")
            {
                //  MTC leaves on the show's port; LTC is drawn on an output, and so needs the audio.
                if (text (snapshot, base + "format") == "ltc")
                    addOnce (keys, "audio");
                else if (const auto port = text (snapshot, "/godot/sync/mtcOut"); ! port.empty())
                    addOnce (keys, "port:" + port);
            }
            else if (kind == "group" && cue::isTimeGroup (cue::GroupMode { mode, {} }))
            {
                //  What a time group follows: the input LTC comes in on, or the port MTC does.
                const auto source = text (snapshot, base + "timeSource");

                if (source == "ltc" || source.empty())
                {
                    if (const auto input = text (snapshot, "/godot/sync/ltcIn"); ! input.empty())
                        addOnce (keys, "input:" + input);
                }
                else if (source == "mtc")
                {
                    if (const auto port = text (snapshot, "/godot/sync/mtcIn"); ! port.empty())
                    {
                        addOnce (keys, "port:" + port);
                        addOnce (keys, "portIn:" + port);
                    }
                }
            }

            /*  AND WHAT ITS SOUND TRIGGERS SAY (namespace draft §168), on any
                kind - one off a bank is a problem too (BRG): each problem the
                engine says of one, and an input it listens to, whose own
                problems are its, as a key's are (§141). */
            for (const auto& heard : index.soundTriggers)
            {
                if (heard.cue != id)
                    continue;

                if (std::any_of (index.inputs.begin(), index.inputs.end(),
                                 [&heard] (const ObjectIndex::Named& input) { return input.id == heard.source; }))
                    addOnce (keys, "input:" + heard.source);

                for (const auto& problem : heard.problems)
                {
                    addOnce (keys, problem.key);

                    if (std::none_of (needs.soundSaid.begin(), needs.soundSaid.end(),
                                      [&problem] (const Problem& said) { return said.key == problem.key; }))
                        needs.soundSaid.push_back (problem);
                }
            }

            return keys;
        }

        //  A cue's members in every section - header, members, footer - by identifier.
        std::vector<std::string> membersOf (const tree::TreeSnapshot& snapshot, const std::string& groupId)
        {
            std::vector<std::string> out;
            const auto base = "/godot/cue/" + groupId + "/";

            for (const auto* row : { "headerOrder", "order", "footerOrder" })
                for (auto& id : words (text (snapshot, base + row)))
                    out.push_back (std::move (id));

            return out;
        }

        /*  ONE OF THE ENGINE'S LINES ABOUT A SOUND TRIGGER, said as a problem
            (namespace draft §168): `rest` is what follows the trigger's own
            place in the line - "/@source: ...", "/@resetLevel: ...", or ": ..."
            about the trigger whole - and the clause after the colon is the
            engine's, kept. The words before it are mine, owed the author's. */
        Problem soundProblem (const std::string& triggerId, std::string_view rest)
        {
            const auto after = [&rest] (std::string_view head)
            {
                return clause (std::string (rest.substr (head.size())));
            };

            const auto starts = [&rest] (std::string_view head) { return rest.substr (0, head.size()) == head; };
            const auto key = "sound:" + triggerId + ":";

            if (starts ("/@source: "))
                return { {}, key + "source", "hears nothing", "Hears nothing: its sound trigger " + after ("/@source: ") };

            if (starts ("/@resetLevel: "))
                return { {}, key + "reset", "reset above start",
                         "Reset above the start: its sound trigger's reset level of " + after ("/@resetLevel: ") };

            if (starts (": its cue "))
                return { {}, key + "bank", "no bank", "No bank: " + after (": ") };

            //  The only other line the engine says of one: past the thirty-two it hears (BRJ).
            return { {}, key + "past", "not heard", "Not heard: " + after (rest.substr (0, 2) == ": " ? ": " : "") };
        }

        /*  THE CUES TOLD TO WAIT FOR AN ANSWER NOBODY CAN GIVE (namespace draft
            §202), from the engine's own lines about them:
            "/Show/.../Osc[<id>]: it waits to be verified at ...". */
        void indexUnverified (const tree::TreeSnapshot& snapshot, ObjectIndex& out)
        {
            constexpr std::string_view place = "/Show/.../Osc[";
            constexpr std::string_view head = "]: it waits to be verified at ";
            const auto warnings = text (snapshot, "/godot/document/warnings");
            std::string_view all = warnings;

            while (! all.empty())
            {
                const auto end = all.find ('\n');
                const auto line = all.substr (0, end);
                all = end == std::string_view::npos ? std::string_view {} : all.substr (end + 1);

                if (line.substr (0, place.size()) != place)
                    continue;

                const auto close = line.find (head, place.size());

                if (close != std::string_view::npos)
                    out.unverified.emplace_back (std::string (line.substr (place.size(), close - place.size())),
                                                 std::string (line.substr (close + 3)));
            }
        }

        /*  THE SHOW'S SOUND TRIGGERS AND WHAT THE ENGINE SAYS OF EACH
            (namespace draft §168): the triggers by their rows, then one pass
            over the warnings for the lines that name one - "/Show/.../Trigger[<id>]",
            ShowDocument's own spelling of where it is. */
        void indexSoundTriggers (const tree::TreeSnapshot& snapshot, ObjectIndex& out)
        {
            constexpr std::string_view prefix = "/godot/trigger/";
            constexpr std::string_view kindRow = "/kind";

            for (const auto* node : snapshot.under (std::string (prefix)))
            {
                const std::string_view address = node->address;

                if (address.size() <= prefix.size() + kindRow.size()
                      || address.substr (address.size() - kindRow.size()) != kindRow
                      || text (node) != "sound")
                    continue;

                const auto id = std::string (address.substr (prefix.size(), address.size() - prefix.size() - kindRow.size()));

                if (id.find ('/') != std::string::npos)
                    continue;

                const auto base = std::string (prefix) + id + "/";
                out.soundTriggers.push_back ({ id, text (snapshot, base + "cue"), text (snapshot, base + "source") });
            }

            if (out.soundTriggers.empty())
                return;

            constexpr std::string_view place = "/Show/.../Trigger[";
            const auto warnings = text (snapshot, "/godot/document/warnings");
            std::string_view all = warnings;

            while (! all.empty())
            {
                const auto end = all.find ('\n');
                const auto line = all.substr (0, end);
                all = end == std::string_view::npos ? std::string_view {} : all.substr (end + 1);

                if (line.substr (0, place.size()) != place)
                    continue;

                const auto close = line.find (']', place.size());

                if (close == std::string_view::npos)
                    continue;

                const auto id = line.substr (place.size(), close - place.size());

                for (auto& heard : out.soundTriggers)
                    if (heard.id == id)
                        heard.problems.push_back (soundProblem (heard.id, line.substr (close + 1)));
            }
        }
    }

    //==============================================================================
    ObjectIndex indexObjects (const tree::TreeSnapshot& snapshot)
    {
        ObjectIndex out;
        out.revision = text (snapshot, "/godot/document/revision");

        for (const auto& row : readPorts (snapshot))
            out.ports.push_back ({ row.id, row.name, true });

        for (const auto& row : readSerialPorts (snapshot))
            out.serials.push_back ({ row.id, row.name, true });

        for (const auto& row : readInputs (snapshot))
            out.inputs.push_back ({ row.id, row.name, true });

        for (const auto& row : readDevices (snapshot))
            out.devices.push_back ({ row.id, row.name, true });

        for (const auto& row : readSurfaces (snapshot))
            out.surfaces.push_back ({ row.id, row.name, row.enabled });

        for (const auto& row : readVideoOutputs (snapshot))
        {
            out.videoOutputs.push_back ({ row.id, row.label(), row.enabled });

            const auto shows = [&out, &row] (const std::string& canvas)
            {
                if (canvas.empty())
                    return;

                auto& outputs = out.outputsOfCanvas[canvas];

                if (std::find (outputs.begin(), outputs.end(), row.id) == outputs.end())
                    outputs.push_back (row.id);
            };

            shows (row.canvas);

            for (const auto& zone : readZones (snapshot, row.id))
                shows (zone.canvas);
        }

        for (const auto& row : readVideoInputs (snapshot))
            out.videoInputs.push_back ({ row.id, row.label(), row.enabled });

        for (const auto& row : readVideoInserts (snapshot))
            out.videoInserts.push_back ({ row.id, row.label(), true });

        for (const auto& row : readPluginSet (snapshot))
            out.setPlugins.push_back ({ row.id, row.name.empty() ? row.id : row.name, true });

        for (const auto& channel : readRack (snapshot).channels)
        {
            std::vector<ObjectIndex::Named> chain;

            for (const auto& plugin : channel.chain)
                chain.push_back ({ plugin.id, plugin.name.empty() ? plugin.id : plugin.name, true });

            out.rackChannels.push_back ({ { channel.id, channel.name, true }, std::move (chain) });
        }

        /*  THE FEEDBACK LOOPS (namespace draft §176, BUG): each aux's sends, from
            the derived `cue` and `bus` of every send, and each that closes a
            loop said once. Words mine, owed the author's. */
        {
            std::map<std::string, std::string> auxName;

            for (const auto& channel : readRack (snapshot).channels)
                if (channel.aux)
                    auxName[channel.id] = channel.name.empty() ? channel.id : channel.name;

            if (! auxName.empty())
            {
                struct Between { std::string id, from, to; };
                std::vector<Between> between;
                std::vector<wfg::cue::AuxEdge> edges;
                constexpr std::string_view sendPrefix = "/godot/send/";
                constexpr std::string_view cueRow = "/cue";

                for (const auto* node : snapshot.all())
                {
                    const auto& address = node->address;

                    if (address.size() <= sendPrefix.size() + cueRow.size()
                          || address.compare (0, sendPrefix.size(), sendPrefix) != 0
                          || address.compare (address.size() - cueRow.size(), cueRow.size(), cueRow) != 0)
                        continue;

                    const auto id = address.substr (sendPrefix.size(), address.size() - sendPrefix.size() - cueRow.size());
                    const auto from = text (node);
                    const auto to = text (snapshot, std::string (sendPrefix) + id + "/bus");

                    if (id.find ('/') != std::string::npos || ! auxName.count (from) || ! auxName.count (to))
                        continue;

                    between.push_back ({ id, from, to });
                    edges.push_back ({ from, to });
                }

                for (const auto& send : between)
                    if (wfg::cue::closesAuxLoop (edges, send.from, send.to))
                        out.loops.push_back ({ pageName::rack, "loop:" + send.id, "feedback loop",
                                               "Feedback loop: " + auxName[send.from]
                                                 + (send.from == send.to ? " sends into itself"
                                                                         : " sends into " + auxName[send.to]
                                                                             + ", which comes back to it")
                                                 + " - it is heard, and on " + auxName[send.from]
                                                 + "'s sends it can be lowered, switched off or taken away,"
                                                   " never raised" });
            }
        }

        const auto outputs = readOutputs (snapshot);
        out.outputChannels = outputChannelCount (outputs);

        for (const auto& row : outputs)
            out.audioOutputs.push_back ({ row.id, row.name, true });

        /*  THE CUES THAT CAN HAVE OUTGROWN THE GRAPH'S SLOTS: the audio is
            never built with fewer than eight (Console.cpp's `slotFloor`), so
            only a cue past that is kept, and the whole tree is walked once a
            show change, as the rest of the index is. */
        constexpr int fewestSlots = 8;

        for (const auto& [cue, ranges] : rangesByCue (snapshot))
        {
            if (static_cast<int> (ranges.size()) <= fewestSlots)
                continue;

            const auto base = "/godot/cue/" + cue + "/";

            if (text (snapshot, base + "kind") != "media")
                continue;

            auto label = text (snapshot, base + "number");
            auto name = text (snapshot, base + "name");

            if (name.empty())
                name = text (snapshot, base + "autoName");

            if (! name.empty())
                label += (label.empty() ? "" : " ") + name;

            out.sliced.push_back ({ cue, label.empty() ? cue : label, static_cast<int> (ranges.size()) });
        }

        constexpr std::string_view cuePrefix = "/godot/cue/";

        /*  AND THE MULTICHANNEL CUES (namespace draft 156), found by the one
            row that makes a sound cue one, on the same walk-once terms. */
        out.matrixOutputs = matrixOutputCount (outputs);

        {
            constexpr std::string_view wayRow = "/multichannel";

            for (const auto* node : snapshot.all())
            {
                const auto& address = node->address;

                if (address.size() <= cuePrefix.size() + wayRow.size()
                      || address.compare (0, cuePrefix.size(), cuePrefix) != 0
                      || address.compare (address.size() - wayRow.size(), wayRow.size(), wayRow) != 0)
                    continue;

                const auto way = text (node);

                if (way != "matrix" && way != "mixdown")
                    continue;

                const auto cue = address.substr (cuePrefix.size(), address.size() - cuePrefix.size() - wayRow.size());
                const auto base = "/godot/cue/" + cue + "/";

                auto label = text (snapshot, base + "number");
                auto name = text (snapshot, base + "name");

                if (name.empty())
                    name = text (snapshot, base + "autoName");

                if (! name.empty())
                    label += (label.empty() ? "" : " ") + name;

                ObjectIndex::Wide wide;
                wide.id = cue;
                wide.label = label.empty() ? cue : label;
                wide.way = way;
                wide.channels = integer (snapshot, base + "channels");
                wide.start = std::max (1, integer (snapshot, base + "matrixStart"));

                //  A list, so `text` answers nothing for it: asked by how many values it holds.
                if (const auto* grid = snapshot.find (base + "mixdown"))
                    wide.laidOut = ! grid->values.empty();

                out.wide.push_back (std::move (wide));
            }
        }

        /*  WHETHER ANYTHING IN THE SHOW WANTS SOUND: an interface that is not
            running is a problem for a show with sounds or mics, and not for a
            show that has none and never switched one on. */
        constexpr std::string_view kindRow = "/kind";

        for (const auto* node : snapshot.all())
        {
            const auto& address = node->address;

            if (address.size() > cuePrefix.size() + kindRow.size()
                  && address.compare (0, cuePrefix.size(), cuePrefix) == 0
                  && address.compare (address.size() - kindRow.size(), kindRow.size(), kindRow) == 0)
            {
                const auto kind = text (node);

                if (kind == "media" || kind == "mic")
                {
                    out.needsSound = true;
                    break;
                }
            }
        }

        indexSoundTriggers (snapshot, out);
        indexUnverified (snapshot, out);
        return out;
    }

    //==============================================================================
    std::vector<Problem> machineProblems (const tree::TreeSnapshot& snapshot, const ObjectIndex& index)
    {
        std::vector<Problem> out;

        /*  THE COMPUTER ITSELF, HELD BACK BY ITS OWN SYSTEM (namespace draft
            §108): something caps the processor - the Mac's Low Power Mode,
            Windows' Battery saver, its power mode slider, its Power saver
            plan, a processor limited below its full speed - and the engine
            says which, so the sentence names the setting to flip and where
            it lives; a Mac hot enough has slowed it; a laptop runs on its
            battery. Said first and put right in the system's own settings,
            which is what the sentence names; nothing in the show needs any
            of it by key, so no cue wears it - it is every cue's at once. */
        if (yes (snapshot, "/godot/engine/lowPower"))
        {
            const auto by = text (snapshot, "/godot/engine/lowPowerBy");
            const std::string falls = ", and a show heavy with plugins or video can fall behind - ";

            out.push_back ({ pageName::thisComputer, "lowPower", "low power",
                             by == "batterySaver"
                               ? "This computer is in Battery saver: its processor is capped" + falls + "Settings, Power & battery."
                             : by == "bestPowerEfficiency"
                               ? "This computer's power mode is Best power efficiency: its processor is held back" + falls + "Settings, Power & battery."
                             : by == "powerSaverPlan"
                               ? "This computer is on the Power saver plan: its processor is capped" + falls + "Control Panel, Power Options."
                             : by == "processorLimited"
                               ? "This computer's processor is limited below its full speed by its power plan or firmware" + falls
                                   + "Control Panel, Power Options, the plan's processor power management."
                             : by == "powerSaver"
                               ? "This computer's power profile is Power Saver: its processor is capped" + falls + "Settings, Power."
                               : "This computer is in Low Power Mode: its processor is capped" + falls + "System Settings, Battery." });
        }

        /*  AN AGENT MAY RUN THE SHOW (namespace draft §159, BNZ): said in words
            for as long as the operator's switch is open - a GO or an Esc can
            come from a program as well as a hand - and put right where it was
            opened. Not a fault; a fact nobody should forget into a performance. */
        if (yes (snapshot, "/godot/engine/agentRun"))
            out.push_back ({ pageName::agent, "agentRun", "agent may run",
                             "An agent program may run the show - GO, Esc, the standby - until the switch is turned"
                             " off in Show settings, AI Agent." });

        if (yes (snapshot, "/godot/engine/onBattery"))
            out.push_back ({ pageName::thisComputer, "onBattery", "on battery",
                             "This computer is running on its battery: it slows itself as the charge falls, and turns"
                             " Battery saver on by itself - plug it in." });

        if (const auto thermal = text (snapshot, "/godot/engine/thermal"); thermal == "serious" || thermal == "critical")
            out.push_back ({ pageName::thisComputer, "thermal", "too hot",
                             std::string ("This computer is too hot and has slowed its processor")
                               + (thermal == "critical" ? " hard" : "")
                               + ": let it cool, or move it out of the heat - nothing in Go.dot puts this right." });

        /*  THE REAL-TIME CLASS REFUSED (app/RealtimeRights.h, 2026-10-24): the
            tick thread asked on its own rights and, on Linux, through
            RealtimeKit, and got neither - the show's clock, the sound and
            the plugins run at the priority of everything else on the
            machine. Nothing in the show puts it right; on Linux the user's
            limits do, and the sentence says how. Not before the tick thread
            has asked (pending), so a client connecting early sees no flicker. */
        if (text (snapshot, "/godot/engine/realtimeBy") == "none")
            out.push_back ({ pageName::thisComputer, "realtime", "no real-time",
                             std::string ("This computer refused Go.dot real-time scheduling: the show's clock, the sound and the plugins"
                                          " run at the priority of everything else on it, and a busy machine makes them late - ")
                              #if defined (__linux__)
                               + "install rtkit, or give your user real-time rights (on Ubuntu: sudo usermod -aG pipewire $USER, then log in again)." });
                              #else
                               + "close what else is running on it." });
                              #endif

        /*  THE AUDIO INTERFACE: none while it is being applied - which is
            Apply's own "Restarting audio..." - and otherwise any reason it is
            not running, when something needs it to. */
        const auto status = text (snapshot, "/godot/audio/status");
        const auto running = status == "running";

        if (text (snapshot, "/godot/audio/settingsStatus") != "applying")
        {
            const auto error = text (snapshot, "/godot/audio/settingsError");

            if (! error.empty())
                add (out, pageName::audioInterface, "audio", "no audio", "The audio interface did not open: " + error);
            else if (status == "noClock")
                add (out, pageName::audioInterface, "audio", "no audio",
                     "The audio interface is disconnected: cues are paused, waiting for it and its clock");
            else if (! running && (index.needsSound || yes (snapshot, "/godot/audio/enabled")))
                add (out, pageName::audioInterface, "audio", "no audio",
                     "No audio interface is running: sound and mic cues play nothing");
        }

        /*  THE OUTPUTS AND THEIR PATCH past the interface - said only while one
            runs, which is when it has said how many channels it gives. */
        if (const auto hardware = integer (snapshot, "/godot/audio/hardwareOutputs"); running && hardware > 0)
        {
            if (index.outputChannels > hardware)
                add (out, pageName::outputs, "outputs", "outputs",
                     "The show's outputs take " + std::to_string (index.outputChannels) + " channels and the interface"
                       " gives " + std::to_string (hardware) + ": the last are not heard");

            for (const auto& entry : words (text (snapshot, "/godot/audio/outputPatch")))
                if (const auto channel = std::atoi (entry.c_str()); channel >= hardware)
                {
                    add (out, pageName::outputPatch, "outputPatch", "patch",
                         "An output is patched to channel " + std::to_string (channel + 1) + " and the interface gives "
                           + std::to_string (hardware) + ": it is not heard");
                    break;
                }

            /*  AND PAST WHAT THE AUDIO WAS BUILT WITH, which an output added
                since has outgrown (PRD §3.25): the interface has the channels,
                the graph does not reach them yet. */
            if (const auto built = integer (snapshot, "/godot/audio/outputs");
                  built > 0 && index.outputChannels > built && index.outputChannels <= hardware)
                add (out, pageName::audioInterface, "outputs", "outputs",
                     "The show's outputs take " + std::to_string (index.outputChannels) + " channels and the audio was"
                       " built with " + std::to_string (built) + ": the last are not heard until Apply while stopped");
        }

        /*  A SOUND CUE WITH MORE SLICES THAN THE AUDIO WAS BUILT WITH ROOM FOR
            on one cue: GO refuses it whole (`no-slot`) until it is built again. */
        if (const auto slots = integer (snapshot, "/godot/audio/slots"); slots > 0)
            for (const auto& cue : index.sliced)
                if (cue.slices > slots)
                    add (out, pageName::audioInterface, "slices:" + cue.id, "too many slices",
                         "Cue " + cue.label + " has " + std::to_string (cue.slices) + " slices and the audio was built"
                           " with room for " + std::to_string (slots) + " on one cue: GO plays nothing of it until"
                           " Apply while stopped");

        /*  A MULTICHANNEL CUE WITH NOWHERE TO GO, OR NOT ALL OF IT (namespace
            draft 156). Sent to the matrix: a show with none plays nothing of
            it; channels that would land past the last output are not heard
            (BML); and a file wider than the voices were built plays nothing
            until they are built again (BMQ). Mixed down: until somebody has
            said what its channels are, nothing (BMK) - put right on the cue,
            so it names no page. */
        const auto voiceChannels = integer (snapshot, "/godot/audio/voiceChannels");

        for (const auto& cue : index.wide)
        {
            const auto channels = std::to_string (cue.channels);

            if (cue.way == "mixdown")
            {
                if (cue.channels > 2 && ! cue.laidOut)
                    out.push_back ({ {}, "layout:" + cue.id, "no layout",
                                     "Cue " + cue.label + " has " + channels + " channels and nobody has said what they"
                                     " are: GO plays nothing of it until it has a layout to be mixed down by, or is"
                                     " sent to the matrix" });
                continue;
            }

            if (index.matrixOutputs <= 0)
            {
                add (out, pageName::outputs, "matrix:" + cue.id, "no matrix",
                     "Cue " + cue.label + " is sent to the matrix and this show has none: GO plays nothing of it");
                continue;
            }

            //  What fits of it, which is what a voice has to carry.
            const auto fits = std::min (cue.channels, std::max (0, index.matrixOutputs - (cue.start - 1)));

            if (voiceChannels > 0 && fits > voiceChannels)
                add (out, pageName::audioInterface, "matrix:" + cue.id, "too wide",
                     "Cue " + cue.label + " has " + channels + " channels and the audio was built for "
                       + std::to_string (voiceChannels) + " on one voice: GO plays nothing of it until Apply while stopped");
            else if (const auto past = cue.start - 1 + cue.channels - index.matrixOutputs; past > 0)
                add (out, pageName::outputs, "matrix:" + cue.id, "past the matrix",
                     "Cue " + cue.label + " starts at matrix output " + std::to_string (cue.start) + " with " + channels
                       + " channels and the matrix has " + std::to_string (index.matrixOutputs) + " outputs: its last "
                       + std::to_string (std::min (past, cue.channels)) + " are not heard");
        }

        for (const auto& input : index.inputs)
            if (const auto why = text (snapshot, "/godot/input/" + input.id + "/problem"); ! why.empty())
                add (out, pageName::inputs, "input:" + input.id, "no input", "Input " + input.name + ": " + why);

        /*  A PLUGIN MISSING OR FAILED, on a rack channel or in the set. Loading
            and unloaded are not problems: the graph is being built, or there is
            no audio to build one on - which is said once, above. */
        const auto plugin = [&snapshot, &out] (const char* page, const ObjectIndex::Named& entry, const std::string& on)
        {
            const auto base = "/godot/plugin/" + entry.id + "/";
            const auto state = text (snapshot, base + "state");

            /*  NOT KEEPING UP (namespace draft 139, BHE), while it lasts: it
                answers some buffers too late to be played and each of those is
                silent, which is heard as crackle on every cue through it. */
            if (state != "missing" && state != "failed")
            {
                if (const auto late = text (snapshot, base + "late"); ! late.empty())
                    add (out, page, "plugin:" + entry.id, "plugin late", "Plugin " + entry.name + on + " is " + late);

                return;
            }

            const auto why = text (snapshot, base + "problem");
            add (out, page, "plugin:" + entry.id, state == "missing" ? "plugin missing" : "plugin failed",
                 "Plugin " + entry.name + on + (state == "missing" ? " is missing" : " failed")
                   + (why.empty() ? std::string {} : ": " + why));
        };

        for (const auto& [channel, chain] : index.rackChannels)
            for (const auto& entry : chain)
                plugin (pageName::rack, entry, " on rack channel " + channel.name);

        for (const auto& entry : index.setPlugins)
            plugin (pageName::plugins, entry, {});

        /*  THE PICTURES: the renderer failed; or, while it runs, an output not
            on its screen, an input with nothing arriving, an insert with
            nothing coming back. While it starts, nothing is said: every one of
            them says "the renderer not running" until it has. */
        const auto renderer = text (snapshot, "/godot/videoOutput/renderer");

        if (renderer == "failed")
        {
            const auto why = text (snapshot, "/godot/videoOutput/rendererProblem");
            add (out, pageName::video, "renderer", "no picture",
                 "The program that draws the pictures failed" + (why.empty() ? std::string {} : ": " + why));
        }
        else if (renderer == "running")
        {
            for (const auto& output : index.videoOutputs)
                if (const auto why = text (snapshot, "/godot/videoOutput/" + output.id + "/problem");
                      output.enabled && ! why.empty())
                {
                    /*  LIT, AND SAYING SOMETHING ALL THE SAME: on its own display, which
                        another has taken the name of (second reading, 2026-12-28). Its
                        own key, for no cue goes without its picture tonight. */
                    const auto lit = yes (snapshot, "/godot/videoOutput/" + output.id + "/bound");

                    add (out, pageName::video, (lit ? "videoOutputName:" : "videoOutput:") + output.id,
                         lit ? "renamed"
                             : text (snapshot, "/godot/videoOutput/" + output.id + "/kind") == "card" ? "no card" : "no screen",
                         "Output " + output.name + ": " + why);
                }

            for (const auto& input : index.videoInputs)
                if (const auto why = text (snapshot, "/godot/videoInput/" + input.id + "/problem");
                      input.enabled && ! why.empty() && ! yes (snapshot, "/godot/videoInput/" + input.id + "/connected"))
                    add (out, pageName::video, "videoInput:" + input.id, "no source", "Video input " + input.name + ": " + why);

            for (const auto& insert : index.videoInserts)
                if (const auto why = text (snapshot, "/godot/videoInsert/" + insert.id + "/problem");
                      ! why.empty() && ! yes (snapshot, "/godot/videoInsert/" + insert.id + "/connected"))
                    add (out, pageName::video, "videoInsert:" + insert.id, "no return", "Video insert " + insert.name + ": " + why);
        }

        /*  A NETWORK DEVICE that says it cannot be used as declared, or whose
            connection is down and being tried again. Not answering a listen
            is waiting, and is not said. */
        for (const auto& device : index.devices)
        {
            const auto base = "/godot/mount/" + device.id + "/";

            if (const auto why = text (snapshot, base + "problem"); ! why.empty())
                add (out, pageName::network, "device:" + device.id, "no device", "Device " + device.name + ": " + why);
            else if (const auto down = text (snapshot, base + "linkProblem");
                       ! down.empty() && text (snapshot, base + "link") == "retrying")
                add (out, pageName::network, "device:" + device.id, "no device", "Device " + device.name + ": " + down);
        }

        /*  Bound too: `bound` is the output's word, and a port may have lost its input
            alone (audit 2026-12-27, process-1). That one goes by another key, which
            only a cue that listens there needs: a MIDI cue on it is sent all the
            same, and was marked "no port" (proofread 2026-12-28, 05-network 5). */
        for (const auto& port : index.ports)
            if (const auto why = text (snapshot, "/godot/port/" + port.id + "/problem"); ! why.empty())
                add (out, pageName::midi, (yes (snapshot, "/godot/port/" + port.id + "/bound") ? "portIn:" : "port:") + port.id,
                     "no port", "MIDI port " + port.name + ": " + why);

        for (const auto& surface : index.surfaces)
            if (const auto why = text (snapshot, "/godot/surface/" + surface.id + "/problem");
                  surface.enabled && ! why.empty())
                add (out, pageName::surfaces, "surface:" + surface.id,
                     yes (snapshot, "/godot/surface/" + surface.id + "/connected") ? "part missing" : "no surface", "Surface " + surface.name + ": " + why);

        for (const auto& port : index.serials)
            if (const auto why = text (snapshot, "/godot/serial/" + port.id + "/problem");
                  ! why.empty() && text (snapshot, "/godot/serial/" + port.id + "/state") == "retrying")
                add (out, pageName::serial, "serial:" + port.id, "no port", "Serial port " + port.name + ": " + why);

        //  A BINDING THAT MOVES NOTHING (audit 2026-12-26, B116): its target gone, said where it is mended.
        for (const auto& binding : readBindings (snapshot))
            if (const auto why = bindingProblem (binding, snapshot); ! why.empty())
                add (out, pageName::bindings, "binding:" + binding.id, "moves nothing",
                     "Binding " + (binding.name.empty() ? movesWords (binding, snapshot) : binding.name) + ": " + why);

        //  THE PAIR's own sentence (namespace draft §58): its banner says it too.
        if (const auto alarm = text (snapshot, "/godot/pair/alarm"); ! alarm.empty())
            add (out, pageName::redundancy, "pair", {}, alarm);

        //  The feedback loops the show has (§176, BUG), read with the index.
        out.insert (out.end(), index.loops.begin(), index.loops.end());

        return out;
    }

    //==============================================================================
    CueNeeds needsOf (const tree::TreeSnapshot& snapshot, const std::vector<Row>& rows, const ObjectIndex& index)
    {
        CueNeeds out;
        const auto devices = readDevices (snapshot);
        std::set<std::string> shown;

        for (const auto& row : rows)
            if (row.rowKind == RowKind::cue && ! row.derived && ! row.id.empty())
                shown.insert (row.id);

        const auto keep = [&out] (const std::string& id, std::vector<std::string> keys)
        {
            if (! keys.empty())
                out.keysOf[id] = std::move (keys);
        };

        for (const auto& row : rows)
        {
            if (row.rowKind != RowKind::cue || row.derived || row.id.empty() || ! row.runsNow())
                continue;

            keep (row.id, needsOfCue (snapshot, row.id, row.kind, row.mode, index, devices, out));

            if (! row.isGroup)
                continue;

            /*  WHAT A SHUT GROUP HIDES: its members that are not rows, and all
                of theirs - looked through by the order rows, so a fold costs
                no rebuild of the list to read. A member that is a row of its
                own is left to its own row. */
            std::vector<std::string> hidden;
            std::vector<std::string> waiting = membersOf (snapshot, row.id);
            std::set<std::string> seen;

            while (! waiting.empty())
            {
                const auto id = waiting.back();
                waiting.pop_back();

                if (shown.count (id) != 0 || ! seen.insert (id).second)
                    continue;

                const auto base = "/godot/cue/" + id + "/";
                const auto enabled = flag (snapshot, base + "enabled");

                if (enabled == Flag::no)
                    continue;

                const auto kind = text (snapshot, base + "kind");
                hidden.push_back (id);
                keep (id, needsOfCue (snapshot, id, kind, text (snapshot, base + "mode"), index, devices, out));

                if (kind == "group")
                    for (auto& member : membersOf (snapshot, id))
                        waiting.push_back (std::move (member));
            }

            if (! hidden.empty())
                out.hiddenIn[row.id] = std::move (hidden);
        }

        for (const auto& [cue, keys] : out.keysOf)
            for (const auto& key : keys)
                out.cueOf.emplace (key, cue);

        /*  AND THE RANGES OF THE CUES WITH A FILE (§99): one walk of the tree for
            them all, when the rows are built and never on a pass. */
        if (! out.files.empty())
        {
            const auto all = rangesByCue (snapshot);

            for (const auto& [cue, file] : out.files)
                if (const auto found = all.find (cue); found != all.end())
                    out.ranged[cue] = { found->second, ! text (snapshot, "/godot/cue/" + cue + "/lockedTo").empty() };
        }

        return out;
    }

    std::vector<std::pair<std::string, std::string>> missingFilesOf (const tree::TreeSnapshot& snapshot)
    {
        static const std::string cuePrefix = "/godot/cue/";
        static const std::string missingRow = "/missing";

        std::vector<std::pair<std::string, std::string>> out;

        for (const auto* node : snapshot.all())
        {
            const auto& address = node->address;

            if (address.size() <= cuePrefix.size() + missingRow.size()
                  || address.compare (0, cuePrefix.size(), cuePrefix) != 0
                  || address.compare (address.size() - missingRow.size(), missingRow.size(), missingRow) != 0)
                continue;

            const auto cue = address.substr (cuePrefix.size(), address.size() - cuePrefix.size() - missingRow.size());

            if (cue.find ('/') != std::string::npos || ! yes (snapshot, address))
                continue;

            if (const auto file = text (snapshot, cuePrefix + cue + "/file"); ! file.empty())
                out.push_back ({ cue, file });
        }

        return out;
    }

    std::vector<Problem> fileProblems (const tree::TreeSnapshot& snapshot, const CueNeeds& needs)
    {
        std::vector<Problem> out;

        //  A KEY NAMING WHAT THE SHOW HAS NOT GOT (§141, BHV). Words mine, owed the author's.
        for (const auto& lost : needs.lostKeys)
            out.push_back ({ {}, "key:" + lost.fxId, "no key",
                             "No key: " + (lost.plugin.empty() ? std::string ("an insert") : lost.plugin)
                               + " listens to " + lost.key + ", which this show has not got - it hears silence"
                                 " there until its key names an aux or an input" });

        //  A SOUND TRIGGER THAT CANNOT DO WHAT IT SAYS (§168), as the engine says it.
        out.insert (out.end(), needs.soundSaid.begin(), needs.soundSaid.end());

        //  A CUE THAT WAITS FOR AN ANSWER NOBODY CAN GIVE (§202). Words mine, owed the author's.
        out.insert (out.end(), needs.unverified.begin(), needs.unverified.end());

        for (const auto& [cue, file] : needs.files)
        {
            const auto base = "/godot/cue/" + cue + "/";

            if (yes (snapshot, base + "missing"))
            {
                out.push_back ({ {}, "file:" + cue, "missing",
                                 "Missing: " + file + " is not in the show's media, or Go.dot cannot read it - GO will"
                                 " play nothing of it" });
                continue;
            }

            /*  ITS RANGES AGAINST WHAT IT PLAYS (§99, AXT): the first that does
                not fit is the one said, a range outside before one past the end.
                Words mine, owed the author's. */
            const auto found = needs.ranged.find (cue);
            const auto length = osc::parseDouble (text (snapshot, base + "duration")).value_or (0.0);

            if (found == needs.ranged.end() || ! (length > 0.0))
                continue;

            const auto& ranges = found->second.ranges;
            const auto outside = std::find_if (ranges.begin(), ranges.end(),
                                               [length] (const RangeRow& range) { return ! (range.in < length); });

            if (outside != ranges.end())
            {
                out.push_back ({ {}, "range:" + cue, "outside the file",
                                 "Outside the file: range " + std::to_string (outside->index + 1) + " begins at "
                                   + timeText (outside->in) + ", at or past the end of " + file + " ("
                                   + timeText (length) + ") - GO will play nothing of it" });
                continue;
            }

            if (found->second.locked)
                continue;

            for (const auto& range : ranges)
                if (const auto over = wfg::cue::rangeOverrunOf (range.out, range.toEnd, length); over > 0.0)
                {
                    out.push_back ({ {}, "range:" + cue, "past the end",
                                     "Past the end: range " + std::to_string (range.index + 1) + " ends "
                                       + timeText (over) + (over < 60.0 ? " s" : "") + " after the end of " + file
                                       + " - it plays to the end" });
                    break;
                }
        }

        /*  The cue each is on, where its key names something on the cue instead
            (B158). Looked up and not looked for (audit 2026-12-27, window-8): this
            runs on every pass, and a thousand missing files against a thousand
            cues took half of each. */
        for (auto& problem : out)
            if (problem.cue.empty())
                if (const auto at = needs.cueOf.find (problem.key); at != needs.cueOf.end())
                    problem.cue = at->second;

        return out;
    }

    //==============================================================================
    std::map<std::string, Mark> cueProblems (const CueNeeds& needs, const std::vector<Problem>& problems)
    {
        std::map<std::string, const Problem*> byKey;

        for (const auto& problem : problems)
            byKey.emplace (problem.key, &problem);

        const auto found = [&byKey] (const std::vector<std::string>& keys)
        {
            std::vector<const Problem*> out;

            for (const auto& key : keys)
                if (const auto at = byKey.find (key); at != byKey.end())
                    out.push_back (at->second);

            return out;
        };

        const auto sentences = [] (const std::vector<const Problem*>& list)
        {
            std::string out;

            for (const auto* problem : list)
                out += (out.empty() ? "" : "\n") + problem->sentence;

            return out;
        };

        std::map<std::string, Mark> out;

        for (const auto& [cue, keys] : needs.keysOf)
            if (const auto list = found (keys); ! list.empty())
                out[cue] = { Icon::warning, list.front()->word, sentences (list) };

        /*  A SHUT GROUP SAYS WHAT ITS HIDDEN MEMBERS NEED, after anything of its
            own: "inside", and how many. */
        for (const auto& [group, hidden] : needs.hiddenIn)
        {
            std::vector<const Problem*> inside;
            auto cues = 0;

            for (const auto& member : hidden)
                if (const auto keys = needs.keysOf.find (member); keys != needs.keysOf.end())
                    if (const auto list = found (keys->second); ! list.empty())
                    {
                        ++cues;

                        for (const auto* problem : list)
                            if (std::find (inside.begin(), inside.end(), problem) == inside.end())
                                inside.push_back (problem);
                    }

            if (cues == 0)
                continue;

            const auto said = (cues == 1 ? std::string ("A cue inside needs what is missing:\n")
                                         : std::to_string (cues) + " cues inside need what is missing:\n")
                                + sentences (inside);

            if (auto mark = out.find (group); mark != out.end())
                mark->second.meaning += "\n" + said;
            else
                out[group] = { Icon::warning, "inside", said };
        }

        return out;
    }

    std::map<std::string, Mark> withProblems (std::map<std::string, Mark> readiness,
                                              const std::map<std::string, Mark>& problems)
    {
        for (const auto& [cue, mark] : problems)
            readiness[cue] = mark;

        return readiness;
    }

    //==============================================================================
    std::vector<PageProblems> byPage (const std::vector<Problem>& problems)
    {
        //  The computer itself first, then the settings window's own order, the files last.
        static const char* const order[] {
            pageName::thisComputer,
            pageName::playback, pageName::templates, pageName::redundancy,
            pageName::audioInterface, pageName::outputs, pageName::outputPatch, pageName::inputs, pageName::inputPatch,
            pageName::rack, pageName::plugins,
            pageName::video,
            pageName::network, pageName::midi, pageName::surfaces, pageName::timecode, pageName::serial, pageName::bindings,
            pageName::agent
        };

        /*  AND ANY PAGE THE ORDER DOES NOT NAME, before the files (audit
            2026-12-26, B77): the AI Agent's was missing, and its warning - that a
            program may run the show - was made and never shown. */
        std::vector<std::string> pages { std::begin (order), std::end (order) };

        for (const auto& problem : problems)
            if (! problem.page.empty() && std::find (pages.begin(), pages.end(), problem.page) == pages.end())
                pages.push_back (std::string (problem.page));

        pages.emplace_back();

        std::vector<PageProblems> out;

        for (const auto& page : pages)
        {
            PageProblems entry;
            entry.page = page;
            entry.icon = iconForPage (page);

            for (const auto& problem : problems)
            {
                if (problem.page != page)
                    continue;

                if (std::find (entry.sentences.begin(), entry.sentences.end(), problem.sentence) == entry.sentences.end())
                    entry.sentences.push_back (problem.sentence);

                /*  EVERY CUE THAT NEEDS SOMETHING, not a missing file alone
                    (audit 2026-12-26, B158): a range outside its file, a
                    layout nobody picked, a lost key and a deaf trigger were
                    numbered 0, and a press went nowhere. */
                auto cue = problem.cue;

                for (const auto* kind : { "file:", "range:", "layout:" })
                    if (cue.empty() && page.empty() && problem.key.rfind (kind, 0) == 0)
                        cue = problem.key.substr (std::string (kind).size());

                if (! cue.empty() && std::find (entry.cues.begin(), entry.cues.end(), cue) == entry.cues.end())
                    entry.cues.push_back (cue);
            }

            if (! entry.sentences.empty())
                out.push_back (std::move (entry));
        }

        return out;
    }

    Icon iconForPage (std::string_view page)
    {
        const std::pair<std::string_view, Icon> icons[] {
            { pageName::audioInterface, Icon::sound }, { pageName::outputs, Icon::sends },
            { pageName::outputPatch, Icon::sends }, { pageName::inputs, Icon::mic },
            { pageName::inputPatch, Icon::mic }, { pageName::rack, Icon::rack },
            { pageName::plugins, Icon::plugin }, { pageName::video, Icon::video },
            { pageName::network, Icon::osc }, { pageName::midi, Icon::midi },
            { pageName::surfaces, Icon::surface }, { pageName::timecode, Icon::timecode },
            { pageName::serial, Icon::serial }, { pageName::bindings, Icon::warning }, { pageName::redundancy, Icon::warning },
            { pageName::thisComputer, Icon::warning }, { pageName::agent, Icon::warning },
            { "", Icon::missing }
        };

        for (const auto& [name, icon] : icons)
            if (page == name)
                return icon;

        return Icon::none;
    }
}

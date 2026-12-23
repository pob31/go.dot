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

#include <wfg/client/model/RowMenu.h>

#include <wfg/client/model/Ranges.h>
#include <wfg/client/model/Reorder.h>
#include <wfg/client/model/Surfaces.h>
#include <wfg/client/model/Text.h>
#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/osc/OscValue.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::model
{
    namespace
    {
        //  The submenus, by the titles their lines stand under.
        constexpr const char* typeMenu    = "Group type";
        constexpr const char* convertMenu = "Convert to Hap";
        constexpr const char* aimedMenu   = "New cue aimed at it";
        constexpr const char* wrapMenu    = "Put in a new group";
        constexpr const char* dcaMenu     = "DCA";

        /*  WHAT A DCA TRIMS from the cue list (namespace draft §175, BUD): a
            sound, a mic, a picture and a group - the cues whose `dca` is the
            mark they answer to. A fade's `dca` is what the fade moves, not
            what it answers to, and is the inspector's. */
        bool takesADca (const std::string& kind, bool isGroup)
        {
            return isGroup || kind == "media" || kind == "mic" || kind == "video";
        }

        /*  "Label — explanation", as the new-cue lists write a line. */
        std::string lineText (const Choice& choice)
        {
            return choice.explanation.empty() ? choice.label
                                              : choice.label + " — " + choice.explanation;
        }

        /*  A cue's own row: where the cue is, never the header line that reads
            its preset (`Row::derived`), which carries the same identifier. */
        const Row* ownRow (const std::string& cueId, const std::vector<Row>& rows)
        {
            for (const auto& row : rows)
                if (row.rowKind == RowKind::cue && ! row.derived && row.id == cueId)
                    return &row;

            return nullptr;
        }

        bool contains (const std::vector<std::string>& ids, const std::string& id)
        {
            return std::find (ids.begin(), ids.end(), id) != ids.end();
        }

        std::string base (const std::string& cueId)
        {
            return "/godot/cue/" + cueId + "/";
        }

        std::string nameOf (const tree::TreeSnapshot& snapshot, const std::string& cueId, const char* otherwise)
        {
            const auto name = shownCueName (snapshot, cueId);
            return name.empty() ? std::string (otherwise) : name;
        }

        cue::GroupMode modeOf (const tree::TreeSnapshot& snapshot, const std::string& groupId)
        {
            return { text (snapshot, base (groupId) + "mode"), text (snapshot, base (groupId) + "advance") };
        }

        std::string settingOf (const Choice& choice, const char* name)
        {
            for (const auto& [attribute, value] : choice.settings)
                if (attribute == name)
                    return value;

            return {};
        }

        //  The group a line of groupChoices() makes, in the engine's two words.
        cue::GroupMode madeBy (const Choice& choice)
        {
            return { settingOf (choice, "mode"), settingOf (choice, "advance") };
        }

        /*  WHETHER THE ENGINE WOULD LET THIS GROUP BECOME THAT TYPE, asked as
            `ShowDocument::setAttribute` asks it of a write to `mode` or
            `advance`: a member of a time group stays a scene the machine paces;
            a time group holds only what a code can start; a sampler holds
            sounds and pictures; and a bank that holds a pool stays a bank. A
            pool is none of the list's types and is offered none. */
        bool mayBecome (const tree::TreeSnapshot& snapshot, const std::string& groupId, const Choice& type)
        {
            const auto now = modeOf (snapshot, groupId);
            const auto after = madeBy (type);

            if (cue::isPool (now))
                return false;

            const auto parent = text (snapshot, base (groupId) + "parent");

            if (cue::isTimeGroup (modeOf (snapshot, parent)) && ! cue::pacedByMachine (after))
                return false;

            const auto members = words (text (snapshot, base (groupId) + "order"));

            if (members.empty())
                return true;

            if (! cue::isSampler (after))
                for (const auto& member : members)
                    if (cue::isPool (modeOf (snapshot, member)))
                        return false;

            if (cue::isSampler (after) && ! cue::isSampler (now))
            {
                //  What a new sampler would be let hold, the pools of a bank aside.
                const auto held = wrapOf (snapshot, members);

                if (! held.allPlayable)
                    return false;
            }

            if (cue::isTimeGroup (after) && ! cue::isTimeGroup (now) && ! wrapOf (snapshot, members).allTimeable)
                return false;

            return true;
        }

        /*  WHETHER A LINE OF aimedChoices() FITS THE CUE IT WOULD AIM AT: a
            fade something with a level or a picture; "after this member" and
            "after this round" a group; an advance a sound or a movie, which
            are what have slices; a jump a cue the pointer may stand on. */
        bool aimFits (const Choice& choice, const Row& row)
        {
            if (choice.kind == "fade")
                return row.kind == "media" || row.kind == "mic" || row.kind == "video" || row.isGroup;

            const auto verb = settingOf (choice, "verb");

            if (verb == "afterMember" || verb == "afterIteration")
                return row.isGroup;

            if (verb == "advance")
                return row.kind == "media" || row.kind == "video";

            if (verb == "jump")
                return row.mayPark();

            return true;
        }

        /*  WHAT THE HEADER OF A GROUP CAN GET READY AHEAD: a sound armed, a mic's
            channel claimed, a picture read, and an OSC cue of one message
            pre-sent where its target can be asked what it held
            (`Runner::isPreparable`). Anything else marked would be a header
            line that prepares nothing. */
        bool preparable (const Row& row)
        {
            return row.kind == "media" || row.kind == "mic" || row.kind == "video" || row.kind == "osc";
        }

        /*  A member of an ordinary group's body: what a preload mark and a move
            to a header are about. At the top of a list a row's parent is the
            list, which has no row and no header. */
        bool inAGroupsBody (const Row& row, const std::vector<Row>& rows)
        {
            const auto* group = ownRow (row.parent, rows);

            return row.section == Section::member && group != nullptr && group->isGroup
                && ! row.memberOfSampler && ! row.memberOfTimeGroup && ! row.followsMovie;
        }

        //  A sound or a movie whose slices are its own to loop.
        bool canLoop (const tree::TreeSnapshot& snapshot, const std::string& cueId)
        {
            const auto kind = text (snapshot, base (cueId) + "kind");

            /*  A pad on a live take too (namespace draft 181, BUV): its one
                slice takes the count as a sound's does, its voice's to play. */
            if (kind == "media")
                return text (snapshot, base (cueId) + "lockedTo").empty();

            return kind == "video" && text (snapshot, base (cueId) + "source") == "movie";
        }

        //  "Delete", or "Delete the 3 picked cues": the verb alone for the one under the hand.
        std::string counted (const char* verb, std::size_t count)
        {
            return count <= 1 ? std::string (verb)
                              : std::string (verb) + " the " + std::to_string (count) + " picked cues";
        }

        void rule (std::vector<RowMenuLine>& lines)
        {
            if (! lines.empty() && lines.back().kind != RowMenuLine::Kind::separator)
                lines.push_back ({ RowMenuLine::Kind::separator, {}, {}, RowAct::none, -1, {}, false, {} });
        }

        RowMenuLine clickLine (std::string said, RowAct act, std::vector<std::string> cues,
                          std::string argument = {}, bool ticked = false, int choice = -1, std::string under = {})
        {
            return { RowMenuLine::Kind::item, std::move (said), std::move (under), act, choice,
                     std::move (argument), ticked, std::move (cues) };
        }

        RowMenuLine greyLine (std::string said, std::string under = {})
        {
            return { RowMenuLine::Kind::note, std::move (said), std::move (under), RowAct::none, -1, {}, false, {} };
        }
    }

    //==============================================================================
    const std::vector<Choice>& aimedChoices()
    {
        static const std::vector<Choice> choices = []
        {
            std::vector<Choice> made {
                { "Fade", "its level moved, or whatever the fade's panels list", "fade", {}, "Fade", false, true, {} },
                { "Fade out and stop", "to silence, and stopped once there", "fade",
                  { { "stopWhenDone", "true" } }, "Fade", false, true, {} },
            };

            for (const auto& choice : transportChoices())
                if (choice.aimed && choice.section != "On a take")
                    made.push_back (choice);

            return made;
        }();

        return choices;
    }

    int groupTypeOf (const std::string& mode, const std::string& advance, const std::string& selection)
    {
        const auto& choices = groupChoices();
        const auto said = [&] (const std::string& name) -> std::string
        {
            if (name == "mode")       return mode.empty() ? std::string (cue::sequenceMode) : mode;
            if (name == "advance")    return advance.empty() ? std::string ("manual") : advance;
            if (name == "selection")  return selection.empty() ? std::string ("sequential") : selection;
            return {};
        };

        int best = -1;
        std::size_t most = 0;

        for (std::size_t at = 0; at < choices.size(); ++at)
        {
            const auto& settings = choices[at].settings;
            const auto all = std::all_of (settings.begin(), settings.end(),
                                          [&said] (const auto& setting) { return said (setting.first) == setting.second; });

            //  A group in order on GO says nothing of `selection`, which it does not read.
            if (all && settings.size() > most)
            {
                best = static_cast<int> (at);
                most = settings.size();
            }
        }

        return best;
    }

    std::vector<std::pair<std::string, std::string>> groupTypeWrites (const std::vector<std::string>& groups,
                                                                     const Choice& type)
    {
        std::vector<std::pair<std::string, std::string>> writes;

        const auto mode = settingOf (type, "mode");
        const auto advance = settingOf (type, "advance");
        auto selection = settingOf (type, "selection");

        if (advance == cue::autoAdvance && selection.empty())
            selection = "sequential";

        for (const auto& group : groups)
        {
            if (! advance.empty())
                writes.emplace_back (base (group) + "advance", advance);

            if (! selection.empty())
                writes.emplace_back (base (group) + "selection", selection);

            if (! mode.empty())
                writes.emplace_back (base (group) + "mode", mode);
        }

        return writes;
    }

    //==============================================================================
    LoopPlan loopPlan (const tree::TreeSnapshot& snapshot, const std::vector<std::string>& cues, int loops)
    {
        LoopPlan plan;
        std::vector<std::string> done, several, unknown;

        for (const auto& cueId : cues)
        {
            const auto ranges = readRanges (snapshot, cueId);
            const auto name = nameOf (snapshot, cueId, "a cue");

            if (ranges.size() > 1)
            {
                several.push_back (name);
                continue;
            }

            if (ranges.size() == 1)
            {
                if (ranges.front().loops != loops)
                    plan.writes.emplace_back ("/godot/range/" + ranges.front().id + "/loops", std::to_string (loops));

                done.push_back (name);
                continue;
            }

            //  No range, and one pass asked for: what it plays already.
            if (loops == 1)
            {
                done.push_back (name);
                continue;
            }

            /*  A PAD WITH NO SLICE PLAYS THE WHOLE TAKE (namespace draft 181,
                BUV), which has no length a file's would be read from: a range
                from nought to the end - `range.create` is sent with `toEnd` -
                its out the take as long as it is now, or as long as it may
                get while there is none. */
            if (const auto channel = text (snapshot, base (cueId) + "take"); ! channel.empty())
            {
                const auto slot = "/godot/slot/" + channel + "/";
                const auto taken = osc::parseDouble (text (snapshot, slot + "takeLength")).value_or (0.0);
                const auto longest = osc::parseDouble (text (snapshot, slot + "takeSeconds")).value_or (0.0);

                plan.whole.push_back ({ cueId, 0.0, taken > 0.0 ? taken : longest > 0.0 ? longest : 1.0 });
                done.push_back (name);
                continue;
            }

            const auto in = osc::parseDouble (text (snapshot, base (cueId) + "startOffset")).value_or (0.0);
            const auto length = osc::parseDouble (text (snapshot, base (cueId) + "duration")).value_or (0.0);

            if (! (length > in))
            {
                unknown.push_back (name);
                continue;
            }

            plan.whole.push_back ({ cueId, in, length });
            done.push_back (name);
        }

        const auto listed = [] (const std::vector<std::string>& names)
        {
            std::string out;

            for (std::size_t at = 0; at < names.size(); ++at)
                out += (at == 0 ? "" : at + 1 == names.size() ? " and " : ", ") + names[at];

            return out;
        };

        if (! done.empty())
        {
            const auto one = done.size() == 1;
            const auto who = one ? done.front() : std::to_string (done.size()) + " cues";

            plan.said = loops == 0 ? who + (one ? " loops for ever" : " loop for ever")
                      : loops == 1 ? who + (one ? " plays once through" : " play once through")
                                   : who + (one ? " plays " : " play ") + std::to_string (loops) + " times";
        }

        if (! several.empty())
            plan.said += (plan.said.empty() ? "" : "; ") + listed (several)
                           + (several.size() == 1 ? " has several slices and is left as it is"
                                                  : " have several slices and are left as they are")
                           + ": a slice loops from its own right-click on the waveform";

        if (! unknown.empty())
            plan.said += (plan.said.empty() ? "" : "; ") + listed (unknown)
                           + (unknown.size() == 1 ? ": its length is not known yet" : ": their lengths are not known yet");

        return plan;
    }

    //==============================================================================
    std::vector<RowMenuLine> rowMenu (const tree::TreeSnapshot& snapshot, const std::vector<Row>& rows,
                                      const std::string& clicked, const std::vector<std::string>& pickedIds,
                                      const RowMenuFacts& facts)
    {
        std::vector<RowMenuLine> lines;
        const auto* row = ownRow (clicked, rows);

        if (row == nullptr)
            return lines;

        /*  WHAT IS PICKED, the row under the hand among it whatever the caller
            said, and only cues the list draws. */
        std::vector<std::pair<std::string, const Row*>> picked;

        for (const auto& id : pickedIds)
            if (const auto* own = ownRow (id, rows))
                picked.emplace_back (id, own);

        if (std::none_of (picked.begin(), picked.end(), [&clicked] (const auto& each) { return each.first == clicked; }))
            picked.emplace_back (clicked, row);

        const auto those = [&picked] (auto&& fits)
        {
            std::vector<std::string> ids;

            for (const auto& [id, own] : picked)
                if (fits (id, *own))
                    ids.push_back (id);

            return ids;
        };

        const auto kind = row->kind;
        const auto file = text (snapshot, base (clicked) + "file");
        const auto source = kind == "video" ? text (snapshot, base (clicked) + "source") : std::string {};
        const auto movie = kind == "video" && source == "movie";
        const auto hasFile = kind == "media" || (kind == "video" && (movie || source == "picture"));

        //----------------------------------------------------------------------
        //  A group's type, on every picked group that could become it.
        if (facts.editable && row->isGroup && ! cue::isPool (modeOf (snapshot, clicked)))
        {
            const auto groups = those ([&snapshot] (const std::string& id, const Row& own)
                                       { return own.isGroup && ! cue::isPool (modeOf (snapshot, id)); });
            const auto& choices = groupChoices();

            for (std::size_t at = 0; at < choices.size(); ++at)
            {
                const auto isThat = [&] (const std::string& id)
                {
                    return groupTypeOf (text (snapshot, base (id) + "mode"), text (snapshot, base (id) + "advance"),
                                        text (snapshot, base (id) + "selection")) == static_cast<int> (at);
                };

                const auto all = std::all_of (groups.begin(), groups.end(), isThat);
                const auto may = std::all_of (groups.begin(), groups.end(), [&] (const std::string& id)
                                              { return isThat (id) || mayBecome (snapshot, id, choices[at]); });

                if (may)
                    lines.push_back (clickLine (lineText (choices[at]), RowAct::groupType, groups, {}, all,
                                           static_cast<int> (at), typeMenu));
            }
        }

        //----------------------------------------------------------------------
        //  Its file: chosen again, shown where it is, converted.
        if (hasFile)
        {
            rule (lines);

            const auto what = kind == "media" ? "sound file" : movie ? "movie" : "picture";

            if (facts.editable)
                lines.push_back (clickLine ((file.empty() ? std::string ("Choose its ") : std::string ("Change its ")) + what + "…",
                                       RowAct::chooseFile, { clicked }));

            if (! file.empty())
                lines.push_back (clickLine ("Show its file in its folder", RowAct::revealFile, { clicked }));

            if (movie && ! file.empty() && facts.converting)
                lines.push_back (clickLine ("Stop its conversion to Hap", RowAct::stopConversion, { clicked }));
            else if (movie && ! file.empty() && facts.preview && facts.editable)
            {
                if (! facts.ffmpeg)
                    lines.push_back (greyLine ("Convert to Hap: FFmpeg is not on this machine (Show menu, Download FFmpeg…)"));
                else
                    for (const auto& [label, argument] : std::vector<std::pair<const char*, const char*>> {
                             { "The part the cues use, as Hap", "used hap" },
                             { "The whole file, as Hap", "whole hap" },
                             { "The part the cues use, as Hap Q", "used hapq" },
                             { "The whole file, as Hap Q", "whole hapq" },
                             { "The part the cues use, as Hap, fast", "used hapfast" },
                             { "The whole file, as Hap, fast", "whole hapfast" } })
                        lines.push_back (clickLine (label, RowAct::convert, { clicked }, argument, false, -1, convertMenu));
            }
        }

        //----------------------------------------------------------------------
        //  Loop for ever, and repeats: the one slice it has, or the whole of it.
        if (facts.editable && canLoop (snapshot, clicked))
        {
            rule (lines);

            const auto ranges = readRanges (snapshot, clicked);

            if (ranges.size() > 1)
                lines.push_back (greyLine ("It plays " + std::to_string (ranges.size())
                                         + " slices: each loops from its own right-click on the waveform"));
            else
            {
                const auto targets = those ([&snapshot] (const std::string& id, const Row&) { return canLoop (snapshot, id); });
                const auto passes = ranges.empty() ? 1 : ranges.front().loops;

                lines.push_back (clickLine ("Loop for ever", RowAct::loop, targets, passes == 0 ? "1" : "0", passes == 0));
                lines.push_back (clickLine (passes > 1 ? "Repeats… (" + std::to_string (passes) + " now)" : std::string ("Repeats…"),
                                       RowAct::repeats, targets, {}, passes > 1));
            }
        }

        //----------------------------------------------------------------------
        /*  ITS DCA (the author, 2026-12-20, after the first try: "We could also
            have the DCA selection for the relevant cues"; BUD): (none), then
            each DCA by its whole name, as the inspector's menu reads them; the
            one every picked cue it fits answers to ticked. */
        if (facts.editable && takesADca (kind, row->isGroup))
        {
            rule (lines);

            const auto targets = those ([] (const std::string&, const Row& own)
                                        { return takesADca (own.kind, own.isGroup); });
            const auto dcas = readDcas (snapshot);

            for (const auto& [id, label] : dcaChoices (dcas))
            {
                const auto all = std::all_of (targets.begin(), targets.end(), [&snapshot, &id] (const std::string& cue)
                                              { return text (snapshot, base (cue) + "dca") == id; });

                lines.push_back (clickLine (label, RowAct::dca, targets, id, all, -1, dcaMenu));
            }

            if (dcas.empty())
                lines.push_back (greyLine ("No DCA in this show yet: Show settings, Surfaces, ADD DCA", dcaMenu));
        }

        //----------------------------------------------------------------------
        //  Preloaded by a header, moved into one, or into a footer.
        if (facts.editable && inAGroupsBody (*row, rows))
        {
            rule (lines);

            if (preparable (*row))
            {
                const auto targets = those ([&rows] (const std::string&, const Row& own)
                                            { return inAGroupsBody (own, rows) && preparable (own); });

                //  The groups around every one of them, innermost first as the clicked cue sees them.
                for (const auto& group : ancestorsOf (clicked, rows))
                {
                    const auto around = std::all_of (targets.begin(), targets.end(), [&] (const std::string& id)
                                                     { return contains (ancestorsOf (id, rows), group); });

                    if (! around)
                        continue;

                    const auto marked = std::all_of (targets.begin(), targets.end(), [&] (const std::string& id)
                                                     { return text (snapshot, base (id) + "preset") == group; });

                    lines.push_back (clickLine ("Preload in the header of " + nameOf (snapshot, group, "its group"),
                                           RowAct::preload, targets, marked ? std::string {} : group, marked));
                }
            }

            const auto group = nameOf (snapshot, row->parent, "its group");

            lines.push_back (clickLine ("Move into the header of " + group, RowAct::toHeader, { clicked }, row->parent));
            lines.push_back (clickLine ("Move into the footer of " + group, RowAct::toFooter, { clicked }, row->parent));
        }

        //----------------------------------------------------------------------
        //  A fade, a stop, or another cue that does something to this one.
        if (facts.editable && kind != "memo")
        {
            rule (lines);

            const auto& choices = aimedChoices();
            std::string section;

            lines.push_back ({ RowMenuLine::Kind::header,
                               "Aimed at " + nameOf (snapshot, clicked, "this cue") + ", and placed after it",
                               aimedMenu, RowAct::none, -1, {}, false, {} });

            for (std::size_t at = 0; at < choices.size(); ++at)
            {
                if (! aimFits (choices[at], *row))
                    continue;

                if (choices[at].section != section)
                {
                    if (! section.empty())
                        lines.push_back ({ RowMenuLine::Kind::separator, {}, aimedMenu, RowAct::none, -1, {}, false, {} });

                    section = choices[at].section;
                }

                lines.push_back (clickLine (lineText (choices[at]), RowAct::aimed, { clicked }, {}, false,
                                       static_cast<int> (at), aimedMenu));
            }
        }

        //----------------------------------------------------------------------
        //  The picked cues in a new group, as the + group list offers them.
        if (facts.editable)
        {
            std::vector<std::string> ids;

            for (const auto& each : picked)
                ids.push_back (each.first);

            if (const auto around = wrapOf (snapshot, ids); around.possible())
            {
                const auto& choices = groupChoices();

                lines.push_back ({ RowMenuLine::Kind::header,
                                   around.count == 1 ? std::string ("The picked cue in a new…")
                                                     : "The " + std::to_string (around.count) + " picked cues in a new…",
                                   wrapMenu, RowAct::none, -1, {}, false, {} });

                for (std::size_t at = 0; at < choices.size(); ++at)
                {
                    const auto timeGroup = cue::isTimeGroup (madeBy (choices[at]));

                    if ((! choices[at].playableOnly || around.allPlayable) && (! timeGroup || around.allTimeable))
                        lines.push_back (clickLine (lineText (choices[at]), RowAct::wrap, around.cues, {}, false,
                                               static_cast<int> (at), wrapMenu));
                }
            }
        }

        //----------------------------------------------------------------------
        //  Switched off or on, flagged, deleted.
        rule (lines);

        const auto everyOne = those ([] (const std::string&, const Row&) { return true; });

        if (facts.editable)
            lines.push_back (clickLine (counted (row->enabled ? "Disable" : "Enable", everyOne.size()),
                                        RowAct::enable, everyOne, row->enabled ? "false" : "true"));

        if (! facts.flagWords.empty())
            lines.push_back (clickLine (facts.flagWords, RowAct::flag, everyOne));

        if (facts.editable)
            lines.push_back (clickLine (counted ("Delete", everyOne.size()), RowAct::remove, everyOne));

        while (! lines.empty() && lines.back().kind == RowMenuLine::Kind::separator)
            lines.pop_back();

        return lines;
    }
}

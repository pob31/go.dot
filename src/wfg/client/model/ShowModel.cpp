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

#include <wfg/client/model/ShowModel.h>

#include <wfg/client/model/Text.h>
#include <wfg/client/model/TimeText.h>
#include <wfg/client/model/Timecode.h>
#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/tree/Node.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <cmath>
#include <string>
#include <string_view>

namespace wfg::client::model
{
    namespace
    {
        /*  HOW DEEP A SHOW MAY NEST BEFORE THIS STOPS WALKING. Not a limit the
            document has - groups nest as far as anybody wants - but a client
            reading a tree it did not build must not be able to be hung by one,
            and a cycle in `order` would otherwise be an infinite walk with a
            window on the other end of it. A show nested sixty-four deep is not
            a show anybody is running, so the cap costs nothing real. */
        constexpr int deepestNesting = 64;

        std::string attribute (const tree::TreeSnapshot& snapshot,
                               const std::string& cueId, const char* name)
        {
            return text (snapshot, "/godot/cue/" + cueId + "/" + name);
        }

        /*  WHAT NOUGHT IS WRITTEN AS, in either format (§151): "0.0", "0:00.0". */
        bool isNought (const std::string& written)
        {
            return written == "0.0" || written == "-0.0" || written == "0:00.0";
        }

        /*  THE PAGE'S RULE FOR A TIME COLUMN, so the two clients spell the same
            number the same way (didi.js:176-196). One decimal, and a READ-ONLY
            nought is blank - otherwise the column says nothing in two ways: an
            empty box where a fade waits for none, and "0.0" where a media
            cue's file could not be read and its length is unknown. A writable
            nought is a decision somebody made and is shown. */
        std::string timeText (const tree::TreeSnapshot& snapshot,
                              const std::string& cueId, const char* name, double per = 1.0)
        {
            const auto* node = snapshot.find ("/godot/cue/" + cueId + "/" + name);

            if (node == nullptr)
                return {};

            const auto sole = node->soleValue();

            if (! sole.has_value() || ! sole->isNumber())
                return {};

            const auto seconds = sole->asDouble() / per;

            /*  One decimal, written by hand rather than through a locale: a
                stream under fr_FR would put a comma where the page puts a
                point, and the two clients would disagree about a cue's wait.
                In the show's format (§151, BKM): `83.5`, or `1:23.5`. */
            const auto written = readingTime (seconds);

            /*  AND A READ-ONLY NOUGHT IS BLANK, or the column spells nothing in
                two ways: an empty box where a fade waits for none, and "0.0"
                where a media cue's file could not be read and its length is
                unknown.

                THE TEST IS ON THE TEXT, not on the number, and not only to
                keep -Wfloat-equal quiet: what this rule is about is what the
                column SAYS, so asking whether it would say "0.0" is asking the
                question itself. It also takes -0.0 and anything that rounds to
                nothing with it, which an equality against 0.0 would not. */
            const auto writable = (static_cast<int> (node->access)
                                     & static_cast<int> (tree::Access::write)) != 0;

            if (! writable && isNought (written))
                return {};

            return written;
        }

        /*  A MEDIA CUE'S TIME IS ITS FILE'S AT ITS OWN SPEED (namespace draft
            §22.5, decision EE): the column says how long the cue sounds, and
            `duration` stays the file's own length. For ever at nought. */
        std::string mediaTime (const tree::TreeSnapshot& snapshot, const std::string& cueId)
        {
            //  Its size: a piece backwards lasts as long (namespace draft §41).
            const auto speed = std::abs (osc::parseDouble (text (snapshot, "/godot/cue/" + cueId + "/rate")).value_or (1.0));
            const auto written = timeText (snapshot, cueId, "duration", speed > 0.0 ? speed : 1.0);

            if (! (speed > 0.0) && ! written.empty())
                return "\xe2\x88\x9e";

            return written;
        }

        /*  A TIMECODE CUE'S TIME IS ITS `length` (namespace draft §59): how long
            its code runs, written as a fade's duration is - and nothing at all
            for nought, a code that runs until it is stopped, which has no time
            to put in the column. Its row is writable, so the rule above would
            have spelled nought "0.0". */
        std::string codeTime (const tree::TreeSnapshot& snapshot, const std::string& cueId)
        {
            const auto written = timeText (snapshot, cueId, "length");
            return isNought (written) ? std::string {} : written;
        }
    }

    int ShowModel::indexOf (std::string_view cueId) const
    {
        const auto found = indexOfCue.find (std::string (cueId));
        return found != indexOfCue.end() ? found->second : -1;
    }

    bool ShowModel::refresh (const tree::TreeSnapshot& snapshot, std::string_view listIdToDraw)
    {
        std::uint64_t now = 0;

        /*  THE SHOW'S TIME FORMAT (§151, BKM), for every painter of this window
            - a show row, so a change of it moves the revision and the rows are
            written again in it. */
        setShownTimeFormat (timeFormatOf (snapshot));

        if (const auto* node = snapshot.find ("/godot/document/revision"))
            if (const auto sole = node->soleValue(); sole.has_value() && sole->isInt64())
                now = static_cast<std::uint64_t> (sole->getInt64());

        /*  TWO KEYS, because one of them cannot say what the other does. The
            revision moves when the SHOW moves; the focused list is a decision
            about where the operator is standing, which is a state row and
            deliberately does not move it (M0). A model keyed on the revision
            alone would keep drawing the list somebody had just navigated away
            from. */
        /*  A FOLD IS A REASON TO REBUILD that the revision cannot express, for
            the same reason the focused list is: neither is a change to the
            show. */
        if (built && now == revision && listIdToDraw == listId && ! foldsMoved)
            return false;

        foldsMoved = false;
        revision = now;
        listId = std::string (listIdToDraw);
        built = true;
        ++walks;

        drawn.clear();
        indexOfCue.clear();
        cart = ! listId.empty() && text (snapshot, "/godot/list/" + listId + "/kind") == "cart";

        if (! listId.empty())
            walk (snapshot, listId, true, 0);

        /*  THE DUAL CUES (namespace draft 37.5, WM): a sound locked to a movie
            that is there, and, when that movie is the row above it, the pair
            drawn as one cue of two lines. */
        for (std::size_t at = 0; at < drawn.size(); ++at)
        {
            auto& row = drawn[at];

            if (row.kind != "media" || row.lockedTo.empty())
                continue;

            row.followsMovie = text (snapshot, "/godot/cue/" + row.lockedTo + "/kind") == "video";

            if (row.followsMovie && at > 0 && drawn[at - 1].id == row.lockedTo
                  && drawn[at - 1].rowKind == RowKind::cue)
            {
                row.soundOfAbove = true;
                drawn[at - 1].soundBelow = true;
            }
        }

        return true;
    }

    void ShowModel::walk (const tree::TreeSnapshot& snapshot, const std::string& container,
                          bool isList, int depth)
    {
        if (depth > deepestNesting)
            return;

        const auto address = (isList ? "/godot/list/" : "/godot/cue/") + container + "/";

        const auto members = [&snapshot, &address] (const char* name)
        {
            return words (text (snapshot, address + name));
        };

        /*  THE PERSISTENT BAND FIRST, at the top of the list, because it is
            what runs as soon as the show starts - the author's own correction
            to the page, made when they first saw it drawn at the bottom. A
            group has no persistent section; a list has no header or footer of
            its own. */
        /*  Each section's own identifier rides with its rows, so a drop into
            the section has a container to name (`group/header`, `group/footer`,
            `list/persistent`; empty until the section exists). */
        /*  AND THE PERSISTENT BAND IS DRAWN EVEN EMPTY (namespace draft §30,
            S5). The author, 2026-10-05: "Permanent cues have disappeared."
            Nothing had removed them; a show made in the window has no
            `<Persistent>` element until somebody asks for one, so it drew no
            band, and with no band there was nothing to drop a cue on and no
            gesture anywhere that made the section - the feature was there and
            unreachable. A header and a footer are a group's, and the drag
            grows them over the group's title; the persistent section is the
            LIST's, there is one per list, and it is always where it would be,
            so it is simply always drawn. Not for a list the tree does not
            have, which draws nothing at all. */
        if (isList)
        {
            if (snapshot.find (address + "order") != nullptr)
                section (snapshot, container, text (snapshot, address + "persistent"),
                         members ("persistentOrder"), Section::persistent, "persistent", depth,
                         {}, true);
        }
        else
            /*  WRITTEN LINES, THEN DERIVED ONES: the header's own cues, and
                after them every cue whose `preset` names this group, which
                the engine publishes as `headerDerived` (author, 2026-09-18:
                "the headers are not updated when adding an element to them
                for preloading" - they were not read at all). */
            section (snapshot, container, text (snapshot, address + "header"),
                     members ("headerOrder"), Section::header, "header", depth,
                     members ("headerDerived"));

        auto at = 0;

        for (const auto& id : members ("order"))
            append (snapshot, id, Section::member, depth, container, at++);

        if (! isList)
            section (snapshot, container, text (snapshot, address + "footer"),
                     members ("footerOrder"), Section::footer, "footer", depth);
    }

    void ShowModel::section (const tree::TreeSnapshot& snapshot, const std::string& container,
                             const std::string& sectionId,
                             const std::vector<std::string>& ids, Section which,
                             const char* word, int depth,
                             const std::vector<std::string>& derivedIds,
                             bool evenEmpty)
    {
        /*  NOTHING IS FRAMED WHEN THERE IS NOTHING TO FRAME. An empty section
            is not a thing an operator needs told about; the page drops its band
            for the same reason. Except the persistent one (`evenEmpty`, above),
            which is the only door to its section. */
        if (ids.empty() && derivedIds.empty() && ! evenEmpty)
            return;

        Row head;
        head.rowKind = RowKind::band;
        head.section = which;
        head.depth = depth;
        head.parent = container;
        head.name = word;
        head.sectionId = sectionId;
        head.count = ids.size() + derivedIds.size();
        head.bandKey = container + "/" + word;

        /*  SEEDED FROM THE SHOW'S OWN RECORD when the rows are rebuilt (author,
            2026-09-18: "fold state should be recorded in project file"): the
            container's `<word>Folded` flag, a state row the engine keeps in
            state.xml. The set is still what is drawn between rebuilds, so a
            toggle shows at once and the flag catches up a tick later. */
        const auto flagAddress = (container == listId ? "/godot/list/" : "/godot/cue/")
                                   + container + "/" + word + "Folded";

        seedFold (head.bandKey, text (snapshot, flagAddress) == "true");
        head.shut = folded.count (head.bandKey) != 0;

        drawn.push_back (std::move (head));

        if (drawn.back().shut)
            return;

        /*  A SECTION'S ROWS SIT ONE LEVEL IN, like a group's do (author,
            2026-09-18: "I think the header and footer need to have more
            definition visually"). They used to share their band's depth, which
            drew them as though nothing held them - and left the band's twist
            with no rail under its tip, because there was no level for one.
            Indenting them gives the section the same bracket a group has, and
            the same shape means the two read as one idea rather than two. */
        auto at = 0;

        for (const auto& id : ids)
            append (snapshot, id, which, depth + 1, container, at++, false, sectionId);

        for (const auto& id : derivedIds)
            append (snapshot, id, which, depth + 1, container, 0, true, sectionId);
    }

    std::string emptyBandWords (const Row& band)
    {
        if (band.rowKind != RowKind::band || band.section != Section::persistent || band.count != 0)
            return {};

        return "drop media, mic, OSC or MIDI cues here to keep them running all show";
    }

    void ShowModel::toggle (const std::string& bandKey)
    {
        if (folded.count (bandKey) != 0)
            folded.erase (bandKey);
        else
            folded.insert (bandKey);

        foldsMoved = true;
    }

    bool ShowModel::isShut (const std::string& bandKey) const
    {
        return folded.count (bandKey) != 0;
    }

    void ShowModel::seedFold (const std::string& bandKey, bool flag)
    {
        //  Only when the show's record moved: a toggle made here is not undone by its own rebuild.
        const auto seen = flagSeen.find (bandKey);

        if (seen != flagSeen.end() && seen->second == flag)
            return;

        flagSeen[bandKey] = flag;

        if (flag)
            folded.insert (bandKey);
        else
            folded.erase (bandKey);
    }

    std::string ShowModel::foldAddress (const std::string& bandKey) const
    {
        const auto slash = bandKey.find ('/');

        if (slash == std::string::npos)
            return "/godot/cue/" + bandKey + "/folded";

        const auto container = bandKey.substr (0, slash);
        const auto word = bandKey.substr (slash + 1);

        return (container == listId ? "/godot/list/" : "/godot/cue/") + container + "/" + word + "Folded";
    }

    void ShowModel::append (const tree::TreeSnapshot& snapshot, const std::string& cueId,
                            Section section, int depth, const std::string& parent,
                            int indexInParent, bool derived, const std::string& sectionId)
    {
        /*  A CUE DRAWN TWICE IS A DOCUMENT THAT DISAGREES WITH ITSELF, and a
            client that followed it would walk forever. The first placement
            wins and the second is dropped: a row that cannot be reached is
            better than a window that does not come back. */
        if (indexOfCue.count (cueId) != 0)
            return;

        Row row;
        row.id = cueId;
        row.ownName = attribute (snapshot, cueId, "name");
        row.name = row.ownName.empty() ? attribute (snapshot, cueId, "autoName") : row.ownName;
        row.kind = attribute (snapshot, cueId, "kind");
        row.number = attribute (snapshot, cueId, "number");
        row.preset = attribute (snapshot, cueId, "preset");
        row.preWait = timeText (snapshot, cueId, "preWait");
        /*  A MOVIE'S TIME IS AT ITS SPEED TOO (§39, the author's niggle of
            2026-10-07): it plays at `rate` as a sound does, so its column and
            its mark say so. Only a movie - a still has a speed row it ignores. */
        const auto isMovie = row.kind == "video" && attribute (snapshot, cueId, "source") == "movie";
        row.duration = row.kind == "media" || isMovie ? mediaTime (snapshot, cueId)
                     : row.kind == "timecode"         ? codeTime (snapshot, cueId)
                                                      : timeText (snapshot, cueId, "duration");
        row.postWait = timeText (snapshot, cueId, "postWait");
        row.depth = depth;
        row.section = section;
        row.memberOfSampler = section == Section::member && ! parent.empty()
                                && cue::isSampler (cue::GroupMode { attribute (snapshot, parent, "mode"), {} });

        /*  A TIME GROUP'S MEMBER'S TIME IS WHEN ITS CODE STARTS IT (namespace
            draft §60, TG.10): the column says its `at` - a label at the show's
            rate, with its semicolon at drop-frame, or the clock's `HH:MM:SS` -
            in place of how long it plays, which the inspector still says. Only
            on a cue that carries the row: a member a hand-edited file put there
            against the rules keeps its own time. */
        row.memberOfTimeGroup = section == Section::member && ! parent.empty()
                                  && cue::isTimeGroup (cue::GroupMode { attribute (snapshot, parent, "mode"), {} })
                                  && snapshot.find ("/godot/cue/" + cueId + "/at") != nullptr;

        if (row.memberOfTimeGroup)
            row.duration = memberTime (attribute (snapshot, cueId, "at"), attribute (snapshot, parent, "timeSource"),
                                       text (snapshot, "/godot/sync/frameRate"));
        row.parent = parent;
        row.indexInParent = indexInParent;
        row.enabled = flag (snapshot, "/godot/cue/" + cueId + "/enabled") != Flag::no;

        if (const auto word = attribute (snapshot, cueId, "override"); word == "on" || word == "off")
            row.overridden = word;

        /*  WHAT MAKES A ROW A GROUP is that it has members to draw, which is
            the question this file is asking - not that its `kind` reads
            "group". They are the same thing today; asking the structure means
            a kind added later that also holds cues draws correctly without
            this file being edited. */
        row.isGroup = snapshot.find ("/godot/cue/" + cueId + "/order") != nullptr;

        if (row.kind == "transport")
        {
            row.verb = attribute (snapshot, cueId, "verb");
            row.andGo = flag (snapshot, "/godot/cue/" + cueId + "/andGo") == Flag::yes;
        }

        if (row.kind == "timecode")
            row.format = attribute (snapshot, cueId, "format");

        /*  WHAT THE MARKS BESIDE THE NAME ARE READ FROM, by address and only
            for the kinds that carry each row: a handful of binary searches per
            cue, paid at show-change rate like everything else in this walk. */
        row.colour = attribute (snapshot, cueId, "colour");

        if (const auto dcaId = attribute (snapshot, cueId, "dca"); ! dcaId.empty())
        {
            const auto dcaName = text (snapshot, "/godot/dca/" + dcaId + "/name");
            row.dca = dcaName.empty() ? dcaId : dcaName;
        }

        if (row.kind == "media")
        {
            row.lockedTo = attribute (snapshot, cueId, "lockedTo");

            if (const auto way = attribute (snapshot, cueId, "multichannel"); way == "mixdown" || way == "matrix")
                row.multichannel = way;

            row.rate = attribute (snapshot, cueId, "rate");
            row.rateMode = attribute (snapshot, cueId, "rateMode");

            //  A list, so `text` answers nothing for it: asked by how many values it holds.
            if (const auto* lane = snapshot.find ("/godot/cue/" + cueId + "/levelLane"))
                row.lane = ! lane->values.empty();
        }

        if (isMovie)
            row.rate = attribute (snapshot, cueId, "rate");   // no `rateMode`: a movie's speed is its frames'

        if (row.kind == "fade")
        {
            row.rateOn = flag (snapshot, "/godot/cue/" + cueId + "/rateOn") == Flag::yes;
            row.stopWhenDone = flag (snapshot, "/godot/cue/" + cueId + "/stopWhenDone") == Flag::yes;

            if (row.rateOn)
                row.rate = attribute (snapshot, cueId, "rate");
        }

        if (row.isGroup)
        {
            row.mode = attribute (snapshot, cueId, "mode");

            /*  HOW IT BEHAVES, for the two marks a group carries beside its
                name (author, 2026-09-18: "they can have icons showing their
                behaviour, loop, sequential/random"). Read as the tree spells
                them, so a value added to either row turns up here rather than
                being silently read as its opposite. */
            row.selection = attribute (snapshot, cueId, "selection");
            row.loops = attribute (snapshot, cueId, "loops");
            row.advance = attribute (snapshot, cueId, "advance");
            row.play = attribute (snapshot, cueId, "play");
            row.members = words (attribute (snapshot, cueId, "order")).size();
            row.join = attribute (snapshot, cueId, "join");
            row.joinLength = attribute (snapshot, cueId, "joinLength");
        }

        row.joinNote = attribute (snapshot, cueId, "joinNote");

        /*  A GROUP FOLDS LIKE A SECTION DOES, and by its own identifier: it
            holds cues, so an operator reading a long show wants it shut as
            much as they want a footer shut. Its head is its own row rather
            than a band, which is why the key is the cue's id and not a
            container-and-word pair. */
        if (row.isGroup)
        {
            row.bandKey = cueId;

            //  Seeded from the group's own `folded` flag, as a band's is above.
            seedFold (cueId, attribute (snapshot, cueId, "folded") == "true");
            row.shut = folded.count (cueId) != 0;
        }

        /*  A DERIVED LINE IS A READING OF A CUE THAT STANDS ELSEWHERE: not
            walked into when it is a group, and not in the index, so the
            pointer and the pick land on the cue's own row. */
        row.derived = derived;
        row.sectionId = sectionId;

        const auto walkInto = row.isGroup && ! row.shut && ! derived;

        if (! derived)
            indexOfCue.emplace (cueId, static_cast<int> (drawn.size()));

        drawn.push_back (std::move (row));

        if (walkInto)
            walk (snapshot, cueId, false, depth + 1);
    }
}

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

#include <wfg/client/model/Text.h>
#include <wfg/client/model/Reorder.h>
#include <wfg/engine/cue/GroupMode.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <sstream>

namespace wfg::client::model
{
    namespace
    {
        /*  The band of a row that means ON it rather than AFTER it: the middle
            two fifths. Wide enough to hit without aiming, narrow enough that
            a hand sliding down a list of fades is not aiming every one. */
        constexpr double onBandTop = 0.3;
        constexpr double onBandBottom = 0.7;

        bool inOnBand (double fraction) noexcept
        {
            return fraction >= onBandTop && fraction <= onBandBottom;
        }

        bool aimable (const Row& row) noexcept
        {
            return row.kind == "fade" || row.kind == "transport";
        }

        /*  A CUE'S OWN ROW, never a derived line of it: the line carries the
            same identifier and sits under the header of the group it names,
            so reasoning from it would put the cue in the wrong place. */
        const Row* ownRowOf (const std::string& id, const std::vector<Row>& rows)
        {
            for (const auto& row : rows)
                if (row.rowKind == RowKind::cue && row.id == id && ! row.derived)
                    return &row;

            return nullptr;
        }

        /*  WHETHER `cueId` SITS IN THE BODY OF `group`, at any depth. Walking
            up its parents, the row whose parent is the group has to be one of
            the group's MEMBERS: the tree names the group as the parent of its
            header's and its footer's cues too, and neither is in the body.
            Bounded by the row count, as `ancestorsOf` is. */
        bool inBodyOf (const std::string& cueId, const std::string& group, const std::vector<Row>& rows)
        {
            const auto* at = ownRowOf (cueId, rows);

            for (std::size_t steps = 0; at != nullptr && steps < rows.size(); ++steps)
            {
                if (at->parent == group)
                    return at->section == Section::member;

                const auto* parent = ownRowOf (at->parent, rows);

                if (parent == nullptr || ! parent->isGroup)
                    return false;

                at = parent;
            }

            return false;
        }
    }

    std::string dropTone (DropKind kind)
    {
        switch (kind)
        {
            case DropKind::target:      return "drop-aim";
            case DropKind::preset:      return "drop-header";
            case DropKind::header:      return "drop-header";
            case DropKind::footer:      return "drop-footer";
            case DropKind::pool:        return "drop-pool";

            /*  A section made on the way is still a move INTO a section, and
                lights the band as a drop into one that exists does: whether
                the list already had it is not the hand's business. */
            case DropKind::into:
            case DropKind::persistent:
            case DropKind::none:
            case DropKind::after:
            case DropKind::clearPreset: break;
        }

        return "drop-into";
    }

    bool persists (const Row& cue)
    {
        /*  AND WHAT THE SECTION HAS ASSERTED SINCE, which the window went on
            refusing: a Pd patch and a script (§51, §66), a time group (§60) and
            now a picture (§151, BKK). */
        return cue.kind == "media" || cue.kind == "mic" || cue.kind == "osc" || cue.kind == "midi"
                 || cue.kind == "video" || cue.kind == "process" || cue.kind == "script"
                 || (cue.kind == "group" && cue.mode == "time");
    }

    std::string notPersistent (const Row& cue)
    {
        return "only media, mic, video, OSC, MIDI, process and script cues and time groups can be persistent, so "
               + (cue.name.empty() ? cue.id : cue.name) + " stays where it is";
    }

    /*  WHAT A SAMPLER TAKES (§39; since 2026-10-09 §49): a sound, a picture of
        any kind - and a sound locked to a movie never alone, which goes where
        its movie goes (ABE): dragged with its movie, the engine carries it. */
    bool samplerTakes (const Row& cue)
    {
        return (cue.kind == "media" || cue.kind == "video") && cue.lockedTo.empty() && ! cue.isGroup;
    }

    std::string notForASampler (const Row& cue)
    {
        const auto called = cue.name.empty() ? cue.id : cue.name;

        if (cue.kind == "media" && ! cue.lockedTo.empty())
            return "a sound locked to a movie goes where its movie goes, so " + called + " stays where it is";

        return "a sampler plays sounds and pictures, so " + called + " stays where it is";
    }

    namespace
    {
        bool isPoolRow (const Row& row)
        {
            return row.isGroup && cue::isPool (cue::GroupMode { row.mode, row.advance });
        }

        /*  THE SAMPLER BANK A CLIP OR A POOL PLAYS IN, by its own row: its
            parent when that is a bank, its pool's parent when it sits in a
            pool (§168, BQS: a pool stands only directly inside a bank). Empty
            for anything else, a header's or a footer's cue included - neither
            is a member a strip plays. */
        std::string bankOf (const Row& row, const std::vector<Row>& rows)
        {
            if (row.section != Section::member)
                return {};

            const auto* parent = ownRowOf (row.parent, rows);

            if (parent == nullptr || ! parent->isGroup)
                return {};

            if (isPoolRow (*parent))
            {
                if (parent->section != Section::member)
                    return {};

                parent = ownRowOf (parent->parent, rows);

                if (parent == nullptr || ! parent->isGroup)
                    return {};
            }

            return cue::isSampler (cue::GroupMode { parent->mode, parent->advance }) ? parent->id : std::string {};
        }
    }

    std::optional<Drop> poolDropFor (const std::vector<Row>& rows, std::size_t at, const Row& dragged,
                                     double fraction)
    {
        if (at >= rows.size() || ! inOnBand (fraction))
            return std::nullopt;

        const auto& over = rows[at];

        if (over.rowKind != RowKind::cue || over.derived || over.id.empty() || over.id == dragged.id)
            return std::nullopt;

        //  A clip of a bank dragged - never a pool, which a pool does not hold (BQS).
        if (! samplerTakes (dragged))
            return std::nullopt;

        const auto bank = bankOf (dragged, rows);

        if (bank.empty())
            return std::nullopt;

        /*  WHAT THE DROP POOLS ONTO: the pool itself, over its own row or over
            one of its clips; the clip, over a clip of the bank. */
        std::string onto;

        if (isPoolRow (over))
        {
            if (over.section == Section::member && over.parent == bank)
                onto = over.id;
        }
        else if (samplerTakes (over) && bankOf (over, rows) == bank)
        {
            onto = over.parent == bank ? over.id : over.parent;
        }

        //  Already in that pool: reordered there, as before (`dropFor`).
        if (onto.empty() || dragged.parent == onto)
            return std::nullopt;

        Drop drop;

        /*  A MOVIE WITH ITS SOUND LOCKED TO IT IS NOT POOLED (namespace draft
            §168, BRC): the sound goes where the movie goes, and a press of a
            pool starts one clip, never a pair. Said here, as the engine would
            refuse it with no words. */
        if (dragged.soundBelow || (onto == over.id && over.soundBelow))
        {
            const auto& movie = dragged.soundBelow ? dragged : over;
            drop.refused = "a movie with a sound locked to it is not pooled, so "
                           + (movie.name.empty() ? movie.id : movie.name) + " plays on its own strip";
            return drop;
        }

        drop.kind = DropKind::pool;
        drop.cueId = onto;
        return drop;
    }

    std::string poolOneAtATime (std::size_t picked)
    {
        /*  NOT N COMMANDS FOR ONE GESTURE: a pool made from a clip is named by
            the engine, so a second clip could only follow the first once the
            pool had come back, and each `cue.pool` is a step of undo of its
            own where a drag of several is one (§111). Words mine, owed. */
        return "one clip is pooled at a time, and " + std::to_string (picked)
               + " are picked: pick the one to pool";
    }

    std::string containerOf (const Row& row)
    {
        return row.section == Section::member || row.sectionId.empty() ? row.parent : row.sectionId;
    }

    Drop presetLineDropFor (const Row* over, const std::string& cueId, const std::string& current,
                            const std::vector<Row>& rows)
    {
        Drop drop;
        drop.cueId = cueId;

        //  The group under the hand: a group's own row, or a header band's group.
        std::string group;

        if (over != nullptr)
        {
            if (over->rowKind == RowKind::cue && over->isGroup && ! over->derived)
                group = over->id;
            else if (over->rowKind == RowKind::band && over->section == Section::header)
                group = over->parent;
        }

        if (! group.empty())
        {
            if (group == current)
                return {};                                   // where it already is

            const auto ancestors = ancestorsOf (cueId, rows);

            if (std::find (ancestors.begin(), ancestors.end(), group) != ancestors.end())
            {
                drop.kind = DropKind::preset;
                drop.cueId = group;
                return drop;
            }
        }

        //  Anywhere else is out of the header: the mark goes.
        drop.kind = DropKind::clearPreset;
        return drop;
    }

    Drop footerDropFor (const Row& over, const Row& dragged)
    {
        Drop drop;

        if (over.rowKind != RowKind::cue || ! over.isGroup || over.id == dragged.id)
            return drop;

        drop.kind = DropKind::footer;
        drop.cueId = over.id;
        return drop;
    }

    Drop dropFor (const Row& over, const Row& dragged, double fraction)
    {
        Drop drop;

        /*  INTO THE PERSISTENT SECTION ONLY WHAT IT KEEPS RUNNING (namespace
            draft §30, S5), by its band or after one of its rows. Asked before
            anything else, because the answer is the same on either and says
            why. A cue already in the section is reordered there whatever it
            is: moving it changes nothing about what the section asserts, and
            refusing would leave somebody unable to tidy a fixture's mistake
            except by dragging it out. */
        if (over.section == Section::persistent && over.rowKind != RowKind::step && ! persists (dragged)
              && (over.sectionId.empty() || containerOf (dragged) != over.sectionId))
        {
            drop.refused = notPersistent (dragged);
            return drop;
        }

        /*  A SECTION'S BAND TAKES THE CUE INTO THAT SECTION (author,
            2026-09-18: "drag and drop directly in the footer if it already
            exists"): the header, the footer or the persistent section, at
            its end. */
        if (over.rowKind == RowKind::band)
        {
            if (! over.sectionId.empty())
            {
                drop.kind = DropKind::into;
                drop.container = over.sectionId;
                drop.index = -1;
                return drop;
            }

            /*  AND A BAND WITH NO SECTION YET MAKES ONE (author, 2026-09-22:
                "drag and drop to an empty group header or footer is not
                working").

                It used to take nothing, which was right while such a band was
                only ever drawn for a section that had been emptied - there was
                nothing on screen to aim at either way. Now the list grows the
                two bands of whichever group is being dragged over, so the band
                IS the target, and letting go on it has to make the section the
                cue is being put into. The footer already had that path from a
                group title (`moveToFooter`: the role, then the move, queued
                until the section lands); the header now has the same. */
            /*  THE PERSISTENT BAND IS THE LIST'S, and is drawn even before the
                section exists (namespace draft §30, S5). Its parent is the
                list, so the header-or-footer reading below would have asked
                for a footer on a list - which the engine refuses, and is how
                the band offered nothing at all. It asks for the section
                instead: `list.persistent`, then the move, as a footer's is. */
            if (over.section == Section::persistent)
            {
                if (! over.parent.empty())
                {
                    drop.kind = DropKind::persistent;
                    drop.container = over.parent;
                }

                return drop;
            }

            if (! over.parent.empty() && over.parent != dragged.id)
            {
                drop.kind = over.section == Section::header ? DropKind::header
                                                            : DropKind::footer;
                drop.cueId = over.parent;
            }

            return drop;
        }

        if (over.rowKind != RowKind::cue || over.id.empty() || over.id == dragged.id || over.derived)
            return drop;

        if (inOnBand (fraction))
        {
            if (aimable (over))
            {
                drop.kind = DropKind::target;
                drop.cueId = over.id;
                return drop;
            }

            if (over.isGroup)
            {
                if (cue::isSampler (cue::GroupMode { over.mode, over.advance }) && ! samplerTakes (dragged)
                      && dragged.parent != over.id)
                {
                    drop.refused = notForASampler (dragged);
                    return drop;
                }

                drop.kind = DropKind::into;
                drop.container = over.id;
                drop.index = -1;
                return drop;
            }
        }

        //  Nor after one of a sampler's members, unless it is one already (§39).
        if (over.memberOfSampler && ! samplerTakes (dragged) && containerOf (dragged) != over.parent)
        {
            drop.refused = notForASampler (dragged);
            return drop;
        }

        /*  AFTER, in the row's own container: a member's parent, or the
            section a header, footer or persistent row is in - which is a
            container `object.move` names like any other, now that the tree
            says what each section is called. A section row whose section is
            not published takes the cue to the end of the group's members. */
        drop.kind = DropKind::after;
        drop.container = containerOf (over);

        if (over.section != Section::member && over.sectionId.empty())
        {
            drop.index = -1;
            return drop;
        }

        /*  THE POSITION `object.move` WANTS. Within one container the
            dragged cue is still counted: dropped after a member below it,
            asking for that member's own position lands the cue directly after
            it; after a member above it, or from elsewhere, the position after
            the member is the one. */
        const auto sameContainer = containerOf (dragged) == containerOf (over);
        const auto movingLater = sameContainer && dragged.indexInParent < over.indexInParent;

        drop.index = movingLater ? over.indexInParent : over.indexInParent + 1;

        //  Directly after itself already: nothing to move.
        if (sameContainer && dragged.indexInParent == over.indexInParent + 1)
            drop.kind = DropKind::none;

        return drop;
    }

    const Row* endingAt (const std::vector<Row>& rows, std::size_t at, int depth)
    {
        if (at >= rows.size())
            return nullptr;

        const auto& row = rows[at];

        if (depth >= row.depth)
            return &row;

        //  The shallowest the line can reach: the next row's depth, the list's past the end.
        const auto next = at + 1 < rows.size() ? rows[at + 1].depth : 0;

        const Row* chosen = &row;

        for (const auto& id : ancestorsOf (row.id, rows))       // innermost first
        {
            const Row* group = nullptr;

            for (const auto& candidate : rows)
                if (candidate.rowKind == RowKind::cue && candidate.id == id && ! candidate.derived)
                {
                    group = &candidate;
                    break;
                }

            //  A group the next row is still inside does not end here, and nor does any outside it.
            if (group == nullptr || next > group->depth)
                break;

            chosen = group;

            if (group->depth <= depth)
                break;
        }

        return chosen;
    }

    std::optional<Drop> firstPlaceFor (const std::vector<Row>& rows, std::size_t at, const Row& dragged, double fraction)
    {
        if (at >= rows.size())
            return std::nullopt;

        const auto& over = rows[at];

        /*  THE LOWER PART OF A HEADER'S EMPTY BAND - one the list grew while
            the hand is over the group, which a section's own band never is -
            or the upper part of the group's first member. */
        const auto belowEmptyHeader = over.rowKind == RowKind::band && over.section == Section::header
                                      && over.sectionId.empty() && over.count == 0 && fraction > onBandBottom;
        const auto aboveFirstMember = over.rowKind == RowKind::cue && ! over.derived && over.section == Section::member
                                      && over.indexInParent == 0 && fraction < onBandTop;

        if (! belowEmptyHeader && ! aboveFirstMember)
            return std::nullopt;

        const auto* group = ownRowOf (over.parent, rows);

        if (group == nullptr || ! group->isGroup)
            return std::nullopt;

        Drop drop;

        //  Not a group into itself, nor into one it holds; and a sampler only what it takes (§39).
        const auto ancestors = ancestorsOf (group->id, rows);

        if (group->id == dragged.id || std::find (ancestors.begin(), ancestors.end(), dragged.id) != ancestors.end())
            return drop;

        if (cue::isSampler (cue::GroupMode { group->mode, group->advance }) && ! samplerTakes (dragged)
              && dragged.parent != group->id)
        {
            drop.refused = notForASampler (dragged);
            return drop;
        }

        //  Already the first member: nothing to move.
        if (dragged.parent == group->id && dragged.section == Section::member && dragged.indexInParent == 0)
            return drop;

        drop.kind = DropKind::after;
        drop.container = group->id;
        drop.index = 0;
        return drop;
    }

    Drop dropAtDepth (const std::vector<Row>& rows, std::size_t at, const Row& dragged,
                      double fraction, int depth, int* landed)
    {
        if (at >= rows.size())
            return {};

        const auto& over = rows[at];

        //  The gap above a group's members: its first place (2026-10-24).
        if (auto first = firstPlaceFor (rows, at, dragged, fraction))
        {
            if (landed != nullptr)
                *landed = over.depth;

            return *first;
        }

        //  A member on its own group's header band: the mark, and not a move (§30, QZ).
        if (auto mark = headerMarkFor (over, dragged, rows))
        {
            if (landed != nullptr)
                *landed = over.depth;

            return *mark;
        }

        //  A clip on the middle of another clip of its bank, or of a pool: pooled (§168).
        if (auto pooled = poolDropFor (rows, at, dragged, fraction))
        {
            if (landed != nullptr)
                *landed = over.depth;

            return *pooled;
        }

        const auto onIt = inOnBand (fraction) && (aimable (over) || over.isGroup);

        /*  OUT OF THE GROUP WHEN THE HAND IS LEFT OF IT: after the group the
            row ends, in the group's own container - and so also when the row
            is the dragged cue itself, which is how the last member of a group
            is taken out to sit directly below it. */
        if (over.rowKind == RowKind::cue && ! over.derived && ! onIt)
            if (const auto* ending = endingAt (rows, at, depth); ending != nullptr && ending != &over)
            {
                if (landed != nullptr)
                    *landed = ending->depth;

                return dropFor (*ending, dragged, 1.0);
            }

        if (landed != nullptr)
            *landed = over.depth;

        return dropFor (over, dragged, fraction);
    }

    FileDrop fileDropAt (const std::vector<Row>& rows, std::size_t at, double fraction, int depth)
    {
        FileDrop drop;

        if (at >= rows.size())
            return drop;

        const auto& over = rows[at];

        //  A container said by its name: a group's own, or the list's.
        const auto nameOf = [&rows] (const std::string& id)
        {
            for (const auto& row : rows)
                if (row.rowKind == RowKind::cue && row.id == id && ! row.derived)
                    return row.name.empty() ? row.id : row.name;

            return std::string ("the list");
        };

        const auto ownCue = over.rowKind == RowKind::cue && ! over.derived;

        if (ownCue && over.isGroup)
        {
            if (inOnBand (fraction))
            {
                drop.parent = over.id;
                drop.lit = true;
                drop.words = "into " + nameOf (over.id) + ", at the end";
                return drop;
            }

            if (! over.shut)
            {
                drop.parent = over.id;
                drop.index = 0;
                drop.depth = over.depth + 1;
                drop.words = "first in " + nameOf (over.id);
                return drop;
            }
        }

        /*  AFTER A MEMBER, or after the group it ends when the hand is left of
            it. A section row, or a group in a section, has no member position
            to be after, and falls through to the end. */
        const auto* after = ownCue && over.section == Section::member ? endingAt (rows, at, depth) : nullptr;

        if (after != nullptr && after->section == Section::member)
        {
            drop.parent = after->parent;
            drop.index = after->indexInParent + 1;
            drop.depth = after->depth;
            drop.words = "after " + (after->name.empty() ? after->id : after->name);
            return drop;
        }

        const auto& container = after != nullptr ? after->parent : over.parent;

        drop.parent = container;
        drop.words = "at the end of " + nameOf (container);
        return drop;
    }

    std::vector<Row> namesOfList (const tree::TreeSnapshot& snapshot, const std::string& listId)
    {
        std::vector<Row> out;

        //  The list's own order, its groups' and their headers' and footers', as `ShowModel::walk` reads them.
        const std::function<void (const std::string&, int)> walk = [&] (const std::string& address, int depth)
        {
            if (depth > 64)
                return;

            for (const auto* name : { "persistentOrder", "headerOrder", "order", "footerOrder" })
            {
                std::istringstream ids (text (snapshot, address + name));

                for (std::string id; ids >> id;)
                {
                    const auto cue = "/godot/cue/" + id + "/";

                    Row row;
                    row.id = id;
                    row.number = text (snapshot, cue + "number");
                    row.name = text (snapshot, cue + "name");

                    if (row.name.empty())
                        row.name = text (snapshot, cue + "autoName");

                    out.push_back (std::move (row));
                    walk (cue, depth + 1);
                }
            }
        };

        walk ("/godot/list/" + listId + "/", 0);
        return out;
    }

    std::string resolveCueRef (const std::string& text, const std::vector<Row>& rows)
    {
        if (text.empty())
            return {};

        for (const auto& row : rows)
            if (row.rowKind == RowKind::cue && row.id == text)
                return row.id;

        std::string found;

        for (const auto& row : rows)
        {
            if (row.rowKind != RowKind::cue || row.number.empty() || row.number != text)
                continue;

            if (! found.empty() && found != row.id)
                return {};

            found = row.id;
        }

        if (! found.empty())
            return found;

        for (const auto& row : rows)
        {
            if (row.rowKind != RowKind::cue || row.name.empty() || row.name != text)
                continue;

            if (! found.empty() && found != row.id)
                return {};

            found = row.id;
        }

        return found;
    }

    std::vector<std::string> ancestorsOf (const std::string& cueId, const std::vector<Row>& rows)
    {
        /*  THE CUE'S OWN ROW, never a derived line of it: a derived line sits
            under the header of the group it names, and walking up from there
            would skip every group between the cue and that header. */
        const auto rowOf = [&rows] (const std::string& id) -> const Row*
        {
            for (const auto& row : rows)
                if (row.rowKind == RowKind::cue && row.id == id && ! row.derived)
                    return &row;

            return nullptr;
        };

        std::vector<std::string> out;
        const auto* at = rowOf (cueId);

        //  Bounded by the row count, so a cycle nothing publishes cannot hang it.
        for (std::size_t steps = 0; at != nullptr && steps < rows.size(); ++steps)
        {
            const auto* parent = rowOf (at->parent);

            if (parent == nullptr || ! parent->isGroup)
                break;

            out.push_back (parent->id);
            at = parent;
        }

        return out;
    }

    Drop presetDropFor (const Row& over, const Row& dragged, const std::vector<Row>& rows)
    {
        Drop drop;

        if (over.rowKind != RowKind::cue || ! over.isGroup || over.id == dragged.id)
            return drop;

        const auto ancestors = ancestorsOf (dragged.id, rows);

        if (std::find (ancestors.begin(), ancestors.end(), over.id) == ancestors.end())
            return drop;

        drop.kind = DropKind::preset;
        drop.cueId = over.id;
        return drop;
    }

    std::optional<Drop> headerMarkFor (const Row& over, const Row& dragged, const std::vector<Row>& rows)
    {
        if (over.rowKind != RowKind::band || over.section != Section::header || over.parent.empty()
              || over.parent == dragged.id || ! inBodyOf (dragged.id, over.parent, rows))
            return std::nullopt;

        Drop drop;

        /*  WHERE IT ALREADY IS: nothing to write, and said, since a hand that
            lets go on a lit band and sees nothing change reads it as a drop
            that failed. */
        if (dragged.preset == over.parent)
        {
            const auto* group = ownRowOf (over.parent, rows);
            drop.refused = "already prepared in "
                           + (group == nullptr || group->name.empty() ? over.parent : group->name)
                           + "'s header";
            return drop;
        }

        drop.kind = DropKind::preset;
        drop.cueId = over.parent;
        return drop;
    }

    std::optional<std::string> presetStep (const std::string& cueId, const std::string& current,
                                           int direction, const std::vector<Row>& rows)
    {
        const auto ancestors = ancestorsOf (cueId, rows);   // innermost first

        if (ancestors.empty() || direction == 0)
            return std::nullopt;

        const auto found = std::find (ancestors.begin(), ancestors.end(), current);
        const auto at = current.empty() || found == ancestors.end()
                          ? -1
                          : static_cast<int> (found - ancestors.begin());

        if (direction > 0)
        {
            //  Outward: from none to the innermost, then further out; the outermost stays.
            if (at + 1 >= static_cast<int> (ancestors.size()))
                return std::nullopt;

            return ancestors[static_cast<std::size_t> (at + 1)];
        }

        //  Inward: from the innermost to none; none stays none.
        if (at < 0)
            return std::nullopt;

        if (at == 0)
            return std::string {};

        return ancestors[static_cast<std::size_t> (at - 1)];
    }

    std::string editAttributeFor (EditCell cell, const std::string& kind)
    {
        switch (cell)
        {
            case EditCell::number:   return "number";
            case EditCell::name:     return "name";
            case EditCell::preWait:  return "preWait";
            case EditCell::postWait: return "postWait";
            /*  A TIMECODE CUE'S time is its `length` (namespace draft §59): the
                column shows it, so the cell writes it. */
            case EditCell::duration: return kind == "fade" || kind == "transport" ? "duration"
                                          : kind == "timecode"                     ? "length" : "";
            case EditCell::none:     break;
        }

        return {};
    }

    std::string editAttributeFor (EditCell cell, const Row& row)
    {
        if (cell == EditCell::duration && row.memberOfTimeGroup)
            return "at";

        return editAttributeFor (cell, row.kind);
    }

    std::string describe (const Drop& drop, const Row& over, bool intoTimeline)
    {
        /*  THE PERSISTENT BAND IS NAMED FOR WHAT IT IS, whether or not the
            section behind it exists yet: its row's name is the bare word, and
            "into persistent" says less than the sentence the hand is owed. */
        const auto persistentBand = over.rowKind == RowKind::band && over.section == Section::persistent;
        const auto name = persistentBand ? std::string ("the persistent section")
                                         : over.name.empty() ? over.id : over.name;
        const auto timelineNote = intoTimeline
            ? std::string (" - a timeline group: its members start together, each after its own "
                           "pre-wait, whatever their order")
            : std::string {};

        switch (drop.kind)
        {
            case DropKind::none:    return drop.refused;
            /*  A GROUP'S FIRST PLACE (firstPlaceFor) is the one "after" at
                position nought, and is named for the group. */
            case DropKind::after:   return (drop.index == 0 && over.isGroup && over.id == drop.container
                                              ? "first in " : "after ") + name + timelineNote;
            case DropKind::into:    return "into " + name + timelineNote;
            case DropKind::target:  return "aim " + name + " at it";
            /*  A MARK, AND NOT A MOVE, SAID AS ONE (§30, QZ): the author
                dragged cues into a header expecting this and got the other,
                and the band lights the same either way. */
            case DropKind::preset:  return "prepare it in " + name + "'s header, keeping it in its place";
            case DropKind::header:  return "into " + name + "'s header";
            case DropKind::footer:  return "into " + name + "'s footer";
            case DropKind::clearPreset: return "no longer prepared ahead";
            case DropKind::persistent:  return "into " + name;

            /*  POOLED, SAID AS WHAT IS MADE (namespace draft §168): onto a pool
                the clip joins it; onto a clip a new pool takes the clip's place
                and its strip. `over` is the pool's row when the hand is on one
                of its clips (`groupNamedBy`). Words mine, owed. */
            case DropKind::pool:    return over.isGroup ? "into the pool " + name
                                                        : "pool it with " + name + ": a new pool in its place, on its strip";
        }

        return {};
    }

    const Row& groupNamedBy (const Drop& drop, const Row& over, const std::vector<Row>& rows)
    {
        if (drop.kind == DropKind::preset || drop.kind == DropKind::header || drop.kind == DropKind::footer
              || drop.kind == DropKind::pool)
            if (const auto* group = ownRowOf (drop.cueId, rows))
                return *group;

        if (drop.kind == DropKind::after && drop.index == 0)
            if (const auto* group = ownRowOf (drop.container, rows); group != nullptr && group->isGroup)
                return *group;

        return over;
    }
}

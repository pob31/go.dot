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

#include <wfg/client/model/Foot.h>

#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/cue/ParamLanes.h>
#include <wfg/client/model/Dual.h>

#include <wfg/client/model/NewCue.h>

#include <wfg/client/model/Text.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace wfg::client::model
{
    std::string wordFor (Subject::Kind kind)
    {
        switch (kind)
        {
            case Subject::Kind::waveform:  return "waveform";
            case Subject::Kind::sends:     return "sends";
            case Subject::Kind::timeline:  return "timeline";
            case Subject::Kind::curve:     return "curve";
            case Subject::Kind::eq:        return "eq";
            case Subject::Kind::fx:        return "fx";
            case Subject::Kind::take:      return "take";
            case Subject::Kind::fade:      return "fade";
            case Subject::Kind::messages:  return "messages";
            case Subject::Kind::picture:   return "picture";
            case Subject::Kind::patch:     return "patch";
            case Subject::Kind::code:      return "code";
            case Subject::Kind::dyn:       return "dyn";
            case Subject::Kind::grade:     return "grade";
            case Subject::Kind::channels:  return "channels";
            case Subject::Kind::radios:    return "radios";
            case Subject::Kind::none:      break;
        }

        return {};
    }

    Subject::Kind subjectKindFor (const std::string& word)
    {
        for (const auto kind : { Subject::Kind::waveform, Subject::Kind::sends, Subject::Kind::timeline,
                                 Subject::Kind::curve, Subject::Kind::eq, Subject::Kind::fx,
                                 Subject::Kind::take, Subject::Kind::fade, Subject::Kind::messages,
                                 Subject::Kind::picture, Subject::Kind::patch, Subject::Kind::code,
                                 Subject::Kind::dyn, Subject::Kind::grade, Subject::Kind::channels,
                                 Subject::Kind::radios })
            if (wordFor (kind) == word)
                return kind;

        return Subject::Kind::none;
    }

    bool followsPick (Subject::Kind kind)
    {
        switch (kind)
        {
            /*  A WAVEFORM FOLLOWS. Clicking the next cue while looking at one
                file's shape means "show me that one", every time - it is the
                same question asked of a different cue, and making somebody
                shut and reopen the panel to ask it would be the panel getting
                in the way of the work.

                What will NOT follow, when they exist, are the subjects that
                are not about the picked cue at all: a rack channel's plugins
                belong to the rack. Each says so here rather than in its own
                editor, so the rule is one list rather than a habit. */
            /*  AND SO DO THE SENDS, for the same reason: "how much of this
                cue goes to the reverb" is a question about whichever cue is
                in hand, and a mixer that stayed pointed at the last one would
                be a mixer that lies. */
            case Subject::Kind::waveform:  return true;
            case Subject::Kind::sends:     return true;

            /*  AND THE TIMELINE FOLLOWS TOO, but only as far as a group: a
                cue picked inside the group being arranged is not a new
                subject, and re-pointing at it would shut the very thing
                somebody is dragging in. `Client` holds it on the group. */
            case Subject::Kind::timeline:  return true;

            /*  AND A CURVE FOLLOWS, which is what makes it able to open by
                itself: picking a fade is the gesture that asks for it. */
            case Subject::Kind::curve:     return true;

            /*  AND THE EQ FOLLOWS, for the sends' reason: how this cue is
                shaped is a question about whichever cue is in hand. */
            case Subject::Kind::eq:        return true;

            /*  AND THE CHAIN, for the same reason, and so does the plugin's
                own window opened from it (author, 2026-09-25): which inserts
                this cue has is a question about the cue in hand. */
            case Subject::Kind::fx:        return true;

            /*  AND THE TAKE (Phase 9c): which take a mic cue plays through is
                a question about the cue in hand, and a later cue on the same
                channel opens on the same take - which is the point. */
            case Subject::Kind::take:      return true;

            /*  AND A FADE'S MIXER, for the curve's reason: it opens when a
                fade is picked (namespace draft §26, PG). */
            case Subject::Kind::fade:      return true;

            /*  AND AN OSC CUE'S MESSAGES, for the waveform's reason: which
                messages this cue sends is a question about the cue in hand
                (namespace draft 45). */
            case Subject::Kind::messages:  return true;

            /*  AND A PICTURE'S PLACE AND COLOUR (namespace draft §47, AAG): how
                this cue looks is a question about the cue in hand. */
            case Subject::Kind::picture:   return true;

            /*  AND A PROCESS CUE'S PATCH (namespace draft §51): what this cue
                runs is a question about the cue in hand. */
            case Subject::Kind::patch:     return true;

            //  AND A SCRIPT CUE'S CODE (namespace draft §66), as a patch.
            case Subject::Kind::code:      return true;

            //  AND A SOUND'S OWN DYNAMICS (namespace draft §141), for the EQ's reason.
            case Subject::Kind::dyn:       return true;

            //  AND A FADE'S GRADE (namespace draft §155), for the picture's.
            case Subject::Kind::grade:     return true;

            //  AND HOW A MULTICHANNEL CUE PLAYS (namespace draft 156), for the EQ's reason.
            case Subject::Kind::channels:  return true;

            //  NOT THE RADIO PANEL (namespace draft §161, BOU): no cue's, pinned until shut.
            case Subject::Kind::radios:
            case Subject::Kind::none:      break;
        }

        return false;
    }

    bool servesMany (Subject::Kind kind)
    {
        return kind == Subject::Kind::sends || kind == Subject::Kind::eq;
    }

    std::vector<std::string> footCues (const tree::TreeSnapshot& snapshot, Subject::Kind kind,
                                       const std::string& anchor, const std::vector<std::string>& picked)
    {
        if (! servesMany (kind) || picked.size() < 2)
            return {};

        const auto serves = [&snapshot] (const std::string& id)
        {
            const auto kindWord = text (snapshot, "/godot/cue/" + id + "/kind");
            return kindWord == "media" || kindWord == "mic";
        };

        std::vector<std::string> out;

        /*  THE ANCHOR FIRST, when the panel serves it: it is the cue clicked
            last on purpose, and the one whose values the panel draws. */
        if (std::find (picked.begin(), picked.end(), anchor) != picked.end() && serves (anchor))
            out.push_back (anchor);

        for (const auto& id : picked)
            if (id != anchor && serves (id))
                out.push_back (id);

        return out;
    }

    std::string partForPanel (Subject::Kind kind)
    {
        switch (kind)
        {
            case Subject::Kind::waveform:  return "time";
            case Subject::Kind::sends:     return "sends";
            case Subject::Kind::eq:        return "eq";
            case Subject::Kind::fx:        return "fx";
            case Subject::Kind::dyn:       return "dyn";

            //  How a picture lies on its canvas, and its colour (§38's part, §47's panel).
            case Subject::Kind::picture:   return "picture";

            /*  A timeline is a group's members, a curve and a fade's mixer
                are a fade's own, a take is the channel's: none is a part of a
                cue another cue could take. */
            case Subject::Kind::timeline:
            case Subject::Kind::curve:
            case Subject::Kind::take:
            case Subject::Kind::fade:
            case Subject::Kind::messages:
            case Subject::Kind::patch:
            case Subject::Kind::code:
            case Subject::Kind::grade:
            case Subject::Kind::channels:
            case Subject::Kind::radios:
            case Subject::Kind::none:      break;
        }

        return {};
    }

    PartClip readPartClip (const std::string& text)
    {
        /*  READ BY ITS TWO LANDMARKS AND NOTHING MORE, because the engine reads
            the rest and refuses what is wrong: `<Fragment part="…">` and the
            first element after it, which the canonical writer puts on the
            next line with its attributes in name order. */
        PartClip clip;

        const auto start = text.find_first_not_of (" \t\r\n");

        if (start == std::string::npos || text.compare (start, 16, "<Fragment part=\"") != 0)
            return clip;

        const auto wordsFrom = start + 16;
        const auto wordsTo = text.find ('"', wordsFrom);

        if (wordsTo == std::string::npos)
            return clip;

        const auto open = text.find ('<', wordsTo);

        if (open == std::string::npos)
            return clip;

        const auto nameTo = text.find_first_of (" />", open + 1);

        if (nameTo == std::string::npos)
            return clip;

        clip.element = text.substr (open + 1, nameTo - open - 1);

        //  ITS ID, which every cue's element carries.
        const auto tagTo = text.find ('>', open);
        const auto idAt = text.find (" id=\"", open);

        if (idAt != std::string::npos && idAt < tagTo)
        {
            const auto idFrom = idAt + 5;
            const auto idTo = text.find ('"', idFrom);

            if (idTo != std::string::npos)
                clip.sourceId = text.substr (idFrom, idTo - idFrom);
        }

        if (clip.element != "Media" && clip.element != "Mic" && clip.element != "Video")
            return {};

        clip.parts = text.substr (wordsFrom, wordsTo - wordsFrom);
        return clip;
    }

    bool takesPart (const PartClip& clip, const std::string& kind)
    {
        if (! clip.isPart())
            return false;

        //  The kind as the cue's element: "media" is a Media.
        const auto element = kind == "media" ? std::string ("Media")
                            : kind == "mic"   ? std::string ("Mic")
                            : kind == "video" ? std::string ("Video")
                                              : std::string {};

        if (element.empty())
            return false;

        for (const auto& part : words (clip.parts))
        {
            const auto sound = element == "Media" || element == "Mic";
            const auto timed = element == "Media" || element == "Video";

            if ((part == "eq" || part == "sends" || part == "dyn") && ! sound)
                return false;

            //  WU: a chain only between cues of one kind.
            if (part == "fx" && element != clip.element)
                return false;

            if ((part == "time" || part == "speed") && ! timed)
                return false;

            if (part == "play" && ! timed)
                return false;

            if (part == "picture" && element != "Video")
                return false;

            //  Every lane of a sound (namespace draft §174): a media cue's, as it is the only one with lanes.
            if (part == "curves" && element != "Media")
                return false;
        }

        return true;
    }

    std::vector<std::string> pasteTargets (const tree::TreeSnapshot& snapshot, const PartClip& clip,
                                           const std::string& panelCue, const std::vector<std::string>& picked)
    {
        const auto takes = [&snapshot, &clip] (const std::string& id)
        {
            return id != clip.sourceId && takesPart (clip, text (snapshot, "/godot/cue/" + id + "/kind"));
        };

        const auto many = std::find (picked.begin(), picked.end(), panelCue) != picked.end() && picked.size() > 1;

        std::vector<std::string> out;

        if (! many)
        {
            if (! panelCue.empty() && takes (panelCue))
                out.push_back (panelCue);

            return out;
        }

        for (const auto& id : picked)
            if (takes (id))
                out.push_back (id);

        return out;
    }

    std::string manyCuesWords (std::size_t acting, std::size_t picked)
    {
        if (acting >= picked)
            return std::to_string (acting) + " cues";

        return std::to_string (acting) + " of " + std::to_string (picked) + " cues";
    }

    std::string footCueForPick (const tree::TreeSnapshot& snapshot, Subject::Kind kind, const std::string& picked)
    {
        const auto dual = dualOf (snapshot, picked);

        if (! dual.isPair())
            return picked;

        switch (kind)
        {
            case Subject::Kind::eq:
            case Subject::Kind::fx:
            case Subject::Kind::sends:
            case Subject::Kind::dyn:
            case Subject::Kind::channels:
                return dual.sound;

            case Subject::Kind::waveform:
            case Subject::Kind::picture:
            case Subject::Kind::grade:
                return dual.movie;

            case Subject::Kind::none:
            case Subject::Kind::timeline:
            case Subject::Kind::curve:
            case Subject::Kind::take:
            case Subject::Kind::fade:
            case Subject::Kind::messages:
            case Subject::Kind::patch:
            case Subject::Kind::code:
            case Subject::Kind::radios:
                break;
        }

        return picked;
    }

    std::string footTypeOf (const tree::TreeSnapshot& snapshot, const std::string& cueId)
    {
        if (cueId.empty())
            return {};

        const auto dual = dualOf (snapshot, cueId);
        const auto cue = dual.isPair() ? dual.movie : cueId;
        const auto kind = text (snapshot, "/godot/cue/" + cue + "/kind");

        if (kind == "video")
            return kind + ":" + text (snapshot, "/godot/cue/" + cue + "/source");

        /*  A FADE BY WHAT IT MOVES (namespace draft §94): a fade on a picture
            and a fade on a sound have panels of their own, and each its own
            last one. */
        if (kind == "fade")
            return kind + ":" + fadeAimKind (snapshot, cue);

        /*  A MULTICHANNEL CUE IS A TYPE OF ITS OWN ON SCREEN (namespace draft
            156, BMG), and so has its own last panel: its Channels, where an
            audio cue's is its waveform. */
        if (kind == "media")
            if (const auto way = text (snapshot, "/godot/cue/" + cue + "/multichannel"); way == "mixdown" || way == "matrix")
                return kind + ":multichannel";

        /*  AND A PAD ON A LIVE TAKE (namespace draft 181, BUU): it has no file
            to draw and its slice is in its Take panel, so what it was last
            left on is not what a sound with a file was. */
        if (kind == "media" && ! text (snapshot, "/godot/cue/" + cue + "/take").empty())
            return kind + ":pad";

        return kind;
    }

    bool panelFits (const tree::TreeSnapshot& snapshot, Subject::Kind kind, const std::string& picked)
    {
        if (picked.empty())
            return false;

        const auto cue = footCueForPick (snapshot, kind, picked);
        const auto cueKind = text (snapshot, "/godot/cue/" + cue + "/kind");
        const auto sound = cueKind == "media" || cueKind == "mic";

        /*  A FADE HAS ITS TARGET'S PANELS (namespace draft §94): the EQ and
            the chain of what it moves when that sounds, the picture when it
            is a video cue - each with the fade's changes over it. */
        const auto aim = cueKind == "fade" ? fadeAimKind (snapshot, cue) : std::string {};
        const auto fadeOnSound = aim == "media" || aim == "mic" || aim == "aux";

        /*  A PAD ON A LIVE TAKE (namespace draft 181, BUU): a sound with no
            file, whose slice is drawn on the take - so the Take panel is its,
            and the waveform, which would have nothing to draw, is not. */
        const auto pad = cueKind == "media" && ! text (snapshot, "/godot/cue/" + cue + "/take").empty();

        switch (kind)
        {
            case Subject::Kind::waveform:
                return (cueKind == "media" && ! pad)
                    || (cueKind == "video" && text (snapshot, "/godot/cue/" + cue + "/source") == "movie");

            case Subject::Kind::sends:     return sound;
            case Subject::Kind::dyn:
            case Subject::Kind::fx:
            case Subject::Kind::eq:        return sound || fadeOnSound;
            case Subject::Kind::take:      return cueKind == "mic" || pad;
            case Subject::Kind::curve:     return cueKind == "fade";

            /*  A FADE'S MIXER IS ITS SENDS, or a DCA's or a group's trim: a
                fade on a picture has its Geometry instead, which holds how
                solid it is with its place (namespace draft §155). */
            case Subject::Kind::fade:      return cueKind == "fade" && aim != "video";
            case Subject::Kind::messages:  return cueKind == "osc";
            case Subject::Kind::picture:   return cueKind == "video" || aim == "video";

            /*  A FADE'S GRADE (namespace draft §155): on a picture, a movie or
                a capture, what has a grade. */
            case Subject::Kind::grade:
            {
                if (aim != "video")
                    return false;

                /*  And a fill's or a mask's colour, which it moves as a grade
                    is moved. */
                const auto source = text (snapshot, "/godot/cue/" + text (snapshot, "/godot/cue/" + cue + "/target") + "/source");
                return source == "picture" || source == "movie" || source == "capture" || source == "fill" || source == "mask";
            }

            case Subject::Kind::patch:     return cueKind == "process";
            case Subject::Kind::code:      return cueKind == "script";

            //  Any sound cue's file may be mixed down or sent to the matrix (namespace draft 156, BMI).
            case Subject::Kind::channels:  return cueKind == "media";

            /*  A GROUP ONLY (the author, 2026-12-01: "The timeline toggle for
                the groups stays visible for other groups and cues"). It
                followed a cue into the group that holds it, so a sound picked
                inside a group kept the group's timeline where its own waveform
                was wanted; now that cue gets its type's last panel, and the
                timeline comes back on the next group picked. */
            /*  AND NEVER A POOL (namespace draft §168, the author, 2026-12-15):
                its clips are pressed one at a time and its inspector offers no
                Timeline, so an open timeline shuts on a pool for want of a fit
                and comes back on the next group picked. */
            case Subject::Kind::timeline:
                return cueKind == "group"
                    && ! cue::isPool (cue::GroupMode { text (snapshot, "/godot/cue/" + cue + "/mode"), {} });

            //  No cue's: it is opened by a hand, never by a pick (§161, BOU).
            case Subject::Kind::radios:
            case Subject::Kind::none:      break;
        }

        return false;
    }

    Subject footAfterPick (const tree::TreeSnapshot& snapshot, const Subject& open, const std::string& picked,
                           const std::map<std::string, Subject::Kind>& lastOfType, bool shutForFit)
    {
        //  ON THE CUE - a timeline's is the group picked, the only cue it fits.
        const auto onPick = [&snapshot, &picked] (Subject::Kind kind) -> Subject
        {
            return { kind, footCueForPick (snapshot, kind, picked) };
        };

        if (picked.empty())
            return open;

        /*  THE RADIO PANEL IS PINNED UNTIL SHUT (namespace draft §161, BOU; the
            author, 2026-12-02): about every watched mic and no cue, so a pick
            neither moves it nor shuts it. Opening another panel by hand does. */
        if (open.kind == Subject::Kind::radios)
            return open;

        if (open.isOpen() && panelFits (snapshot, open.kind, picked))
            return onPick (open.kind);

        /*  A PAD'S TAKE PANEL SITS WHERE A SOUND'S WAVEFORM DOES (namespace
            draft 181, BUU): each is where its cue's time is drawn and its
            slices are dragged. So a waveform open follows the pick onto a pad
            as its Take panel, and a pad's Take panel follows it onto a sound
            with a file, or a movie, as the waveform - never shut for want of a
            fit between the two. A mic cue's Take panel is left as it was. */
        if (open.kind == Subject::Kind::waveform && panelFits (snapshot, Subject::Kind::take, picked)
              && text (snapshot, "/godot/cue/" + picked + "/kind") == "media")
            return onPick (Subject::Kind::take);

        if (open.kind == Subject::Kind::take && panelFits (snapshot, Subject::Kind::waveform, picked)
              && text (snapshot, "/godot/cue/" + open.objectId + "/kind") == "media")
            return onPick (Subject::Kind::waveform);

        //  Shut by a hand, it stays shut: only a panel shut for want of a fit comes back.
        if (! open.isOpen() && ! shutForFit)
            return open;

        if (const auto last = lastOfType.find (footTypeOf (snapshot, picked));
              last != lastOfType.end() && last->second != Subject::Kind::none && panelFits (snapshot, last->second, picked))
            return onPick (last->second);

        return {};
    }

    FootReading readFoot (const tree::TreeSnapshot& snapshot, const Subject& subject,
                          const std::vector<std::string>& picked)
    {
        FootReading out;
        out.subject = subject;

        if (! subject.isOpen() || subject.objectId.empty())
            return out;

        const auto at = [&snapshot] (const std::string& address)
        {
            return text (snapshot, address);
        };

        /*  SEVERAL CUES AT ONCE (namespace draft §30.11, the author's report:
            "it didn't spread to the complete selection"): a send mixer or an
            EQ over a selection acts on every media and mic cue in it, and
            draws the lead's values - the anchor's, when the anchor is one of
            them. One such cue among several picked is simply that cue. */
        if (const auto acting = footCues (snapshot, subject.kind, subject.objectId, picked); ! acting.empty())
        {
            out.subject.objectId = acting.front();

            if (acting.size() > 1)
            {
                out.cues = acting;
                out.picked = picked.size();
            }
        }

        const auto cue = soundBase (snapshot, out.subject.objectId);
        const auto aux = isAux (snapshot, out.subject.objectId);

        out.base = cue;
        out.cueName = aux ? at (cue + "name") : shownCueName (snapshot, out.subject.objectId);
        out.cueKind = aux ? std::string ("aux") : at (cue + "kind");

        if (subject.kind == Subject::Kind::waveform)
        {
            out.file = at (cue + "file");
            out.startOffset = osc::parseDouble (at (cue + "startOffset")).value_or (0.0);
            out.fileLength = osc::parseDouble (at (cue + "duration")).value_or (0.0);
            out.rate = osc::parseDouble (at (cue + "rate")).value_or (1.0);
            out.rateMode = at (cue + "rateMode");

            /*  THE SHOW'S TEMPO, on a cue that keeps to it (namespace draft
                §173, BTJ): one whose speed follows it, or one whose GO waits
                for its beat. The engine's defaults when the show says nothing. */
            if (const auto quantise = at (cue + "quantise");
                isYes (flag (snapshot, cue + "followTempo")) || (! quantise.empty() && quantise != "none"))
            {
                out.gridBpm = osc::parseDouble (at ("/godot/sync/bpm")).value_or (120.0);
                out.gridBeatsPerBar = static_cast<int> (osc::parseDouble (at ("/godot/sync/beatsPerBar")).value_or (4.0));
            }

            out.ranges = readRanges (snapshot, out.subject.objectId);
            endsAsPlayed (out.ranges, out.fileLength);
            out.markers = readMarkers (snapshot, out.subject.objectId);
            out.launcherSlots = static_cast<int> (osc::parseDouble (at ("/godot/audio/slots")).value_or (0.0));
            out.lane = readLane (snapshot, out.subject.objectId);
            out.locked = isYes (flag (snapshot, "/godot/document/locked"));

            /*  A SOUND LOCKED TO ITS MOVIE takes its Ranges from the movie
                (namespace draft 37.5, WL): drawn, and edited on the movie. */
            if (const auto movie = at (cue + "lockedTo"); ! movie.empty() && at ("/godot/cue/" + movie + "/kind") == "video")
                out.locked = true;

            /*  EVERY MIX AND AUX IS A LANE (§178, the author's choice of
                2026-12-21): one the cue does not send to yet is drawn empty,
                its send made at nought by the first curve written on it - as a
                pass gives one (UQ) - so a flipped strip's SELECT always has a
                lane to show. Its written level is that nought, the engine's. */
            if (out.cueKind == "media")
                for (const auto& strip : readSends (snapshot, out.subject.objectId))
                {
                    if (strip.sendId.empty())
                    {
                        out.sendLanes.push_back ({ {}, strip.name, {}, strip.busId, 0.0, {}, {}, 0.0 });
                        continue;
                    }

                    out.sendLanes.push_back ({ strip.sendId, strip.name,
                                               readLaneAt (snapshot, sendLaneAddress (strip.sendId)),
                                               strip.busId, strip.levelDb,
                                               readLaneAt (snapshot, panLaneAddress (strip.sendId)),
                                               strip.leanRow(), strip.lean() });
                }

            /*  AND ITS EQ'S AND DYNAMICS' LANES (namespace draft 153): each row
                with its range and unit as the tree publishes it, so the axis is
                the parameter table's and not a second copy of it. */
            if (out.cueKind == "media")
                for (const auto& lane : wfg::cue::paramLanes)
                {
                    ParamLaneReading param;
                    param.row = std::string (lane.row);
                    param.family = std::string (lane.family);
                    param.name = std::string (lane.name);
                    param.frequency = lane.frequency;

                    const auto address = cue + param.row;

                    if (const auto* node = snapshot.find (address))
                    {
                        param.unit = node->unit();
                        param.low = node->hasMinimum() ? node->minimum() : 0.0;
                        param.high = node->hasMaximum() ? node->maximum() : 1.0;
                    }

                    param.written = osc::parseDouble (at (address)).value_or (param.low);
                    param.points = readLaneAt (snapshot, cue + wfg::cue::paramLaneRow (lane.row));
                    out.paramLanes.push_back (std::move (param));
                }

            /*  AND THE CUE'S OWN LEVEL, which the level lane is an offset on
                (namespace draft §34): a flipped fader rides the number as
                heard, and the waveform draws its ride on the lane's axis. */
            out.cueLevel = osc::parseDouble (at (cue + "level")).value_or (0.0);
            out.laneRecord = readLaneRecord (snapshot);

            const auto movie = out.cueKind == "video" && at (cue + "source") == "movie";

            /*  A MOVIE'S FACTS (namespace draft §55.5, ADX): what the analyser
                read off its file, and whether it is a movie Go.dot edits. */
            if (movie)
            {
                out.codec = at (cue + "codec");
                out.frameRate = osc::parseDouble (at (cue + "frameRate")).value_or (0.0);
                out.hapMovie = out.codec == "Hap1" || out.codec == "Hap5" || out.codec == "HapY";

                if (out.codec.empty())
                    out.editWords = "Reading the movie - the row wakes once Go.dot has read its frames";
                else if (! out.hapMovie)
                    out.editWords = "Convert the movie to HAP to edit it (Show > Convert the movie to HAP)";
            }

            /*  THE EDIT (namespace draft §55, 55.5): its sections, whether it is
                frozen, the render's state, and whether it may be edited - a
                sound's or a HAP movie's, not locked, not frozen. */
            out.sections = readSections (snapshot, out.subject.objectId);
            out.editSource = at (cue + "editSource");
            out.frozen = ! out.editSource.empty();
            out.render = readEditRender (snapshot, out.subject.objectId);
            out.editable = (out.cueKind == "media" || out.hapMovie) && ! out.locked && ! out.frozen;

            /*  WHY THERE IS NOTHING TO DRAW, when there is nothing to draw, in
                the words that say what to do about it. A panel that just sat
                blank would leave somebody wondering whether the file is silent,
                missing, or still being looked at - three different situations
                with three different answers. */

            /*  A MOVIE'S OWN SOUND, drawn under its time (§47, AAC): the cue
                locked to it on the line below, as the list draws the pair. */
            out.movie = movie;

            if (movie)
                if (const auto sound = dualOf (snapshot, out.subject.objectId).sound; ! sound.empty())
                    out.soundFile = at ("/godot/cue/" + sound + "/file");

            /*  AND A CUE WITH NO SOUND TO DRAW SAYS PLAINLY THAT THE PANEL
                IS NOT FOR IT (author, 2026-10-07: "make it plain obvious that
                for files that don't have anything to show in the foot panel
                this is not relevant to them ... Check of notes, fades and such
                don't have the same notice") - by its kind, and never in words
                that sound like something still being worked on. */
            if (out.cueKind != "media" && ! movie)
            {
                const auto source = out.cueKind == "video" ? at (cue + "source") : std::string {};
                const auto what = ! source.empty() ? source : out.cueKind.empty() ? std::string ("cue")
                                                                                   : kindWord (out.cueKind);
                const auto article = ! what.empty() && std::string_view ("aeiou").find (what[0]) != std::string_view::npos
                                       ? "an " : "a ";

                out.notice = std::string ("Nothing to show here for ") + article + what
                           + ": only an audio cue or a movie has a waveform and ranges.";
            }
            else if (const auto channel = at (cue + "take"); ! channel.empty())
            {
                //  A pad (namespace draft 181): reached only by a panel left open across an edit of its `take`.
                const auto name = at ("/godot/slot/" + channel + "/name");
                out.notice = "This cue plays " + (name.empty() ? channel : name)
                           + "'s live take, not a file: its slice is in its Take panel.";
            }
            else if (out.file.empty())
                out.notice = "This cue names no file yet.";
            else if (! (out.fileLength > 0.0))
                out.notice = "The length of this file is not known yet - it is read when the show "
                             "opens, so a file imported in this session has none until the show is "
                             "reopened.";
        }

        if (subject.kind == Subject::Kind::timeline)
            out.timeline = readTimeline (snapshot, out.subject.objectId);

        if (subject.kind == Subject::Kind::curve)
            out.curve = readCurve (snapshot, out.subject.objectId);

        /*  A VIDEO CUE'S PICTURE (namespace draft §47, AAG), and why there
            is nothing to draw for a cue that has none. */
        if (subject.kind == Subject::Kind::picture || subject.kind == Subject::Kind::grade)
        {
            /*  OR A FADE'S, its pairs over its target's (namespace draft §94):
                its place and how solid, or its grade (§155). */
            std::string notice = "Only a video cue has a picture to place and colour.";
            out.picture = out.cueKind == "fade" ? readFadePicture (snapshot, out.subject.objectId, notice)
                                                : readPicture (snapshot, out.subject.objectId);
            out.picture.fadeSection = subject.kind == Subject::Kind::grade ? "grading" : "geometry";
            out.locked = out.picture.locked;

            if (out.picture.cueId.empty())
                out.notice = notice;
        }

        /*  AN OSC CUE'S MESSAGES (namespace draft 45), with the lock read
            here, as the waveform reads its own: nothing on the table is
            written while the show is. */
        if (subject.kind == Subject::Kind::messages)
        {
            out.oscMessages = sharedOscMessages (snapshot, out.subject.objectId);
            out.oscCurves = readOscCurves (snapshot, out.subject.objectId);
            out.locked = out.oscMessages->locked;

            if (out.oscMessages->rows.empty())
                out.notice = "Not an OSC cue";
        }

        /*  A PROCESS CUE'S PATCH (namespace draft §51, PC.5), the lock with it. */
        if (subject.kind == Subject::Kind::patch)
        {
            out.patch = readPatchFoot (snapshot, out.subject.objectId);
            out.locked = out.patch.locked;

            if (out.patch.cueId.empty())
                out.notice = "Only a process cue has a patch";
        }

        /*  A SCRIPT CUE'S CODE (namespace draft §66, AMT), the lock with it. */
        if (subject.kind == Subject::Kind::code)
        {
            out.code = readCodeFoot (snapshot, out.subject.objectId);
            out.locked = out.code.locked;

            if (out.code.cueId.empty())
                out.notice = "Only a script cue has code";
        }

        if (subject.kind == Subject::Kind::fade)
        {
            out.fadeMix = readFadeMix (snapshot, out.subject.objectId);

            if (! out.fadeMix.present)
                out.notice = out.fadeMix.notice;
        }

        if (subject.kind == Subject::Kind::eq)
        {
            out.eq = out.cueKind == "fade" ? readFadeEq (snapshot, out.subject.objectId)
                                           : readEq (snapshot, out.subject.objectId);

            //  Over several, every one's - the lead's is `eq`, read again here as the first.
            for (const auto& id : out.cues)
                out.eqs.push_back (id == out.subject.objectId ? out.eq : readEq (snapshot, id));

            if (! out.eq.present)
                out.notice = out.eq.notice;
        }

        /*  A SOUND'S OWN DYNAMICS (namespace draft §141); its reduction is read
            with the playhead, below. Or a fade's: its target's, with the numbers
            the fade moves over it (BIF). */
        //  Every watched radio mic (§161, BOU): no cue's, so nothing else here is read for it.
        if (subject.kind == Subject::Kind::radios)
            out.radios = radioTiles (snapshot);

        if (subject.kind == Subject::Kind::dyn)
        {
            out.dyn = out.cueKind == "fade" ? readFadeDyn (snapshot, out.subject.objectId)
                                            : readDyn (snapshot, out.subject.objectId);

            if (! out.dyn.present)
                out.notice = out.dyn.notice;
        }

        /*  HOW A MULTICHANNEL CUE PLAYS (namespace draft 156): its grid and
            where its channels sit, or where it lands on the matrix. */
        if (subject.kind == Subject::Kind::channels)
        {
            out.channels = readChannels (snapshot, out.subject.objectId);

            if (! out.channels.valid)
                out.notice = "This cue plays no file, so it has no channels to mix or to send.";
        }

        if (subject.kind == Subject::Kind::fx)
        {
            /*  OR A FADE'S: its target's chain, each plugin with the values the
                fade moves, and the EQ the fade arrives at (namespace draft §94). */
            const auto onFade = out.cueKind == "fade";
            out.fx = onFade ? readFadeFx (snapshot, out.subject.objectId) : readFx (snapshot, out.subject.objectId);
            out.eq = onFade ? readFadeEq (snapshot, out.subject.objectId) : readEq (snapshot, out.subject.objectId);

            if (! out.fx.present)
                out.notice = out.fx.notice;
        }

        if (subject.kind == Subject::Kind::take)
        {
            out.take = readTake (snapshot, out.subject.objectId);

            if (! out.take.present)
                out.notice = out.take.notice;
        }

        if (subject.kind == Subject::Kind::sends)
        {
            out.cueLevel = osc::parseDouble (at (cue + "level")).value_or (0.0);
            out.sends = out.many() ? readSendsMany (snapshot, out.cues)
                                   : readSends (snapshot, out.subject.objectId);

            for (const auto& id : out.cues)
                out.cueLevels.push_back (osc::parseDouble (at ("/godot/cue/" + id + "/level")).value_or (0.0));

            if (out.cueKind != "media" && out.cueKind != "mic" && out.cueKind != "aux")
                out.notice = "Only an audio cue, a mic cue or an aux has send levels.";
            else if (out.sends.empty())
                out.notice = "This show declares no mix channels yet: add one in Show settings, "
                             "on the Outputs tab.";
        }

        /*  "6 CUES" IN THE HEAD, where one cue's name would stand (§30.11). */
        if (out.many())
            out.cueName = manyCuesWords (out.cues.size(), out.picked);

        /*  AND THE PLAYHEAD, from whichever run is sounding this cue. Read from
            the run half rather than from the document, because where a cue has
            got to is a fact about a performance and not about a show. */
        constexpr std::string_view runs = "/godot/run/";

        for (const auto* node : snapshot.under (runs))
        {
            const auto rest = node->address.substr (runs.size());
            const auto slash = rest.find ('/');

            if (slash == std::string::npos || rest.substr (slash + 1) != "cue")
                continue;

            if (text (node) != out.subject.objectId)
                continue;

            const auto run = "/godot/run/" + rest.substr (0, slash) + "/";
            const auto state = at (run + "state");

            if (state == "playing" || state == "stopping")
            {
                out.running = true;
                out.runId = rest.substr (0, slash);
                out.position = osc::parseDouble (at (run + "position")).value_or (0.0);

                //  A fade's own run takes nothing off: the meter is the stage's, never a fade's.
                if (subject.kind == Subject::Kind::dyn && out.dyn.fadeId.empty())
                {
                    out.dyn.running = true;
                    out.dyn.reductionDb = osc::parseDouble (at (run + "reduction")).value_or (0.0);
                }

                break;
            }
        }

        return out;
    }

    Subject footForSurface (bool pageUp, const std::string& pageWord, const std::string& aim,
                            const std::string& flippedTo)
    {
        if (! pageUp || aim.empty())
            return {};

        /*  WHILE THE FADERS ARE FLIPPED TO A CUE, ITS EQ'S AND ITS DYNAMICS'
            PAGES ARE THE AUTOMATION'S (namespace draft 169; the author,
            2026-12-19: "Pressing again Eq will show the Eq foot page, it does
            not stay on the automation page"): the knobs are riding that cue's
            lanes, the REC toggles and the curve being written are on its
            waveform, and a press of the surface's EQ button must not take
            that panel away. The foot is left where it is. */
        if (! flippedTo.empty() && (pageWord == "eq" || pageWord == "dyn"))
            return {};

        if (pageWord == "eq")
            return { Subject::Kind::eq, aim };

        //  The Dynamics page (namespace draft §141, BIA): the stage at the foot.
        if (pageWord == "dyn")
            return { Subject::Kind::dyn, aim };

        //  The pan and width pages (namespace draft §113) are the sends' too.
        if (pageWord == "send" || pageWord == "pan" || pageWord == "width")
            return { Subject::Kind::sends, aim };

        //  The FX page (2026-09-26): the cue's chain at the foot.
        if (pageWord == "fx")
            return { Subject::Kind::fx, aim };

        //  The Loop page (Phase 9c): the take it rides, at the foot.
        if (pageWord == "loop")
            return { Subject::Kind::take, aim };

        return {};
    }

    std::string pageForFoot (const Subject& subject)
    {
        if (subject.objectId.empty())
            return {};

        switch (subject.kind)
        {
            case Subject::Kind::eq:     return "eq";
            case Subject::Kind::dyn:    return "dyn";
            case Subject::Kind::sends:  return "send";
            case Subject::Kind::fx:     return "fx";
            case Subject::Kind::take:   return "loop";
            case Subject::Kind::none:
            case Subject::Kind::waveform:
            case Subject::Kind::timeline:
            case Subject::Kind::curve:
            case Subject::Kind::fade:
            case Subject::Kind::messages:
            case Subject::Kind::picture:
            case Subject::Kind::patch:
            case Subject::Kind::code:
            case Subject::Kind::grade:
            case Subject::Kind::channels:
            case Subject::Kind::radios:
                break;
        }

        return {};
    }

    std::string pageAskForFoot (const std::string& leftWord, const std::string& nowWord)
    {
        if (! nowWord.empty())
            return nowWord;

        return leftWord.empty() ? std::string {} : std::string { "show" };
    }
}

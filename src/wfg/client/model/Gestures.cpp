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

#include <wfg/client/model/Gestures.h>

#include <wfg/engine/osc/OscValue.h>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wfg::client::gesture
{
    namespace
    {
        Event plain (const char* command)
        {
            return { origin::window, command, {} };
        }
    }

    Event go()   { return plain ("go"); }

    Event stopAll() { return plain ("run.stopAll"); }
    Event killAll() { return plain ("run.killAll"); }
    Event doh()     { return plain ("go.doh"); }
    Event pause()   { return plain ("run.pauseAll"); }
    Event play()    { return plain ("run.playAll"); }
    Event flagLastGo() { return plain ("go.flag"); }
    Event midiRescan() { return plain ("midi.rescan"); }
    Event midiRestartService() { return plain ("midi.restartService"); }
    Event serialRescan() { return plain ("serial.rescan"); }

    Event standbyNext()     { return plain ("standby.next"); }
    Event standbyPrevious() { return plain ("standby.previous"); }

    Event park (const std::string& cueId)
    {
        return { origin::window, "standby.set", { osc::Value::string (cueId) } };
    }

    Event assertPersistent (const std::string& listId)
    {
        return { origin::window, "persistent.assert", { osc::Value::string (listId) } };
    }

    Event stopWatching (const std::string& cueId)
    {
        return { origin::window, "watch.stop", { osc::Value::string (cueId) } };
    }

    Event unmuteReceiver (const std::string& address)
    {
        return { origin::window, "node.set", { osc::Value::string (address), osc::Value::boolean (false) } };
    }

    /*  NO ARGUMENTS, though both take an optional domain: one domain exists
        (`document`), and naming it would be this client deciding what the
        default is rather than the engine. Should a second domain arrive
        (ShowDocument.h's UndoDomain), the window will need somewhere to say
        which - and until then, saying nothing is the honest way to mean "the
        one there is". */
    Event undo() { return plain ("undo"); }
    Event redo() { return plain ("redo"); }

    Event save()            { return plain ("document.save"); }
    Event revert()          { return plain ("document.revert"); }
    Event recover()         { return plain ("document.recover"); }
    Event discardRecovery() { return plain ("document.discardRecovery"); }

    Event createCue (const std::string& parent, int index,
                     const std::string& kind, const std::string& name)
    {
        return { origin::window, "cue.create",
                 { osc::Value::string (parent), osc::Value::int32 (index),
                   osc::Value::string (kind), osc::Value::string (name) } };
    }

    Event createCue (const std::string& parent, int index,
                     const std::string& kind, const std::string& name,
                     const std::vector<std::pair<std::string, std::string>>& settings)
    {
        auto event = createCue (parent, index, kind, name);

        if (settings.empty())
            return event;

        event.args.push_back (osc::Value::string (""));     // the identifier: the engine's to draw

        for (const auto& [attribute, value] : settings)
        {
            event.args.push_back (osc::Value::string (attribute));
            event.args.push_back (osc::Value::string (value));
        }

        return event;
    }

    Event wrapGroup (const std::vector<std::string>& cueIds,
                     const std::vector<std::pair<std::string, std::string>>& settings)
    {
        std::string ids;

        for (const auto& id : cueIds)
            ids += (ids.empty() ? "" : " ") + id;

        Event event { origin::window, "group.wrap", { osc::Value::string (ids) } };

        if (settings.empty())
            return event;

        event.args.push_back (osc::Value::string (""));     // the identifier: the engine's to draw

        for (const auto& [attribute, value] : settings)
        {
            event.args.push_back (osc::Value::string (attribute));
            event.args.push_back (osc::Value::string (value));
        }

        return event;
    }

    Event createSend (const std::string& cueId, const std::string& busId,
                      std::optional<double> level)
    {
        if (! level.has_value())
            return { origin::window, "send.create",
                     { osc::Value::string (cueId), osc::Value::string (busId) } };

        //  The identifier left empty for the engine to draw; the level after it.
        return { origin::window, "send.create",
                 { osc::Value::string (cueId), osc::Value::string (busId), osc::Value::string ({}),
                   osc::Value::string (osc::formatDouble (*level)) } };
    }

    Event createFx (const std::string& cueId, const std::string& pluginId)
    {
        return { origin::window, "fx.create",
                 { osc::Value::string (cueId), osc::Value::string (pluginId) } };
    }

    Event removeFx (const std::string& fxId)
    {
        return { origin::window, "fx.remove", { osc::Value::string (fxId) } };
    }

    Event moveFx (const std::string& fxId, int position)
    {
        return { origin::window, "fx.move", { osc::Value::string (fxId), osc::Value::int32 (position) } };
    }

    Event captureFx (const std::string& fxId, const std::string& stateFile, const std::string& values)
    {
        return { origin::window, "fx.capture",
                 { osc::Value::string (fxId), osc::Value::string (stateFile), osc::Value::string (values) } };
    }

    Event createPlugin (const std::string& name, const std::string& identifier,
                        const std::string& format, const std::string& path)
    {
        return { origin::window, "plugin.create",
                 { osc::Value::string (name), osc::Value::string (identifier),
                   osc::Value::string (format), osc::Value::string (path) } };
    }

    Event restartPlugin (const std::string& pluginId)
    {
        return { origin::window, "plugin.restart", { osc::Value::string (pluginId) } };
    }

    Event scanPlugins (const std::string& formatWord, const std::string& folder)
    {
        if (folder.empty())
            return { origin::window, "plugin.scan", { osc::Value::string (formatWord) } };

        return { origin::window, "plugin.scan", { osc::Value::string (formatWord), osc::Value::string (folder) } };
    }

    Event retryScan (const std::string& file)
    {
        return { origin::window, "plugin.scanRetry", { osc::Value::string (file) } };
    }

    Event loadPlugins()
    {
        return { origin::window, "plugin.load", {} };
    }

    Event createRackChannel (const std::string& channelClass)
    {
        return { origin::window, "channel.create", { osc::Value::string (channelClass) } };
    }

    Event createRackChannel (const std::string& channelClass, const std::string& id, const std::string& name)
    {
        return { origin::window, "channel.create",
                 { osc::Value::string (channelClass), osc::Value::string (id), osc::Value::string (name) } };
    }

    std::string drawnIdentifier()
    {
        static constexpr std::string_view alphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
        static constexpr std::string_view firsts = "ABCDFGHJKMNPQRSTVWXYZ";

        std::random_device entropy;
        std::uniform_int_distribution<std::size_t> anyOf (0, alphabet.size() - 1);
        std::uniform_int_distribution<std::size_t> firstOf (0, firsts.size() - 1);

        std::string drawn;
        drawn += firsts[firstOf (entropy)];

        while (drawn.size() < 8)
            drawn += alphabet[anyOf (entropy)];

        return drawn;
    }

    Event createAux (const std::string& channelClass)
    {
        return { origin::window, "aux.create", { osc::Value::string (channelClass) } };
    }

    Event createChannelPlugin (const std::string& channelId, const std::string& name,
                               const std::string& identifier, const std::string& format,
                               const std::string& path)
    {
        return { origin::window, "channel.plugin",
                 { osc::Value::string (channelId), osc::Value::string (name),
                   osc::Value::string (identifier), osc::Value::string (format),
                   osc::Value::string (path) } };
    }

    Event createCuePlugin (const std::string& cueId, const std::string& name,
                           const std::string& identifier, const std::string& format,
                           const std::string& path)
    {
        return { origin::window, "cue.plugin",
                 { osc::Value::string (cueId), osc::Value::string (name),
                   osc::Value::string (identifier), osc::Value::string (format),
                   osc::Value::string (path) } };
    }

    Event eqReset (const std::string& cueId)
    {
        return { origin::window, "eq.reset", { osc::Value::string (cueId) } };
    }

    Event presetMixdown (const std::string& cueId, const std::string& layout, int width)
    {
        return { origin::window, "media.mixdown",
                 { osc::Value::string (cueId), osc::Value::string (layout), osc::Value::int32 (width) } };
    }

    Event dynReset (const std::string& cueId)
    {
        return { origin::window, "dyn.reset", { osc::Value::string (cueId) } };
    }

    Event takePress (const std::string& verb, const std::string& channelId)
    {
        return { origin::window, "take." + verb, { osc::Value::string (channelId) } };
    }

    Event laneArm (const std::string& cueId)
    {
        return { origin::window, "lane.arm", { osc::Value::string (cueId) } };
    }

    Event laneRec (const std::string& laneKey, bool on)
    {
        return { origin::window, "lane.rec", { osc::Value::string (laneKey), osc::Value::boolean (on) } };
    }

    Event laneFree()
    {
        return { origin::window, "lane.free", {} };
    }

    Event laneRecord (double fromSeconds)
    {
        return { origin::window, "lane.record", { osc::Value::float64 (std::max (fromSeconds, 0.0)) } };
    }

    Event laneStop()
    {
        return { origin::window, "lane.stop", {} };
    }

    Event laneShow (const std::string& laneKey)
    {
        return { origin::window, "lane.show", { osc::Value::string (laneKey) } };
    }

    Event laneWrite (const std::string& cueId, const std::string& busId, const std::string& lane)
    {
        return { origin::window, "lane.write",
                 { osc::Value::string (cueId), osc::Value::string (busId), osc::Value::string (lane),
                   osc::Value::string ({}) } };
    }

    Event takeKeep (const std::string& channelId, bool asCue, const std::string& afterCue)
    {
        return { origin::window, "take.keep",
                 { osc::Value::string (channelId), osc::Value::boolean (asCue), osc::Value::string (afterCue) } };
    }

    Event takePad (const std::string& channelId, const std::string& afterCue)
    {
        return { origin::window, "take.pad", { osc::Value::string (channelId), osc::Value::string (afterCue) } };
    }

    Event aimSurfaces (const std::string& cueId)
    {
        return { origin::window, "surface.aim", { osc::Value::string (cueId) } };
    }

    Event surfacePage (const std::string& word)
    {
        return { origin::window, "surface.page", { osc::Value::string (word) } };
    }

    Event dial (const std::string& address)
    {
        return { origin::window, "surface.dial", { osc::Value::string (address) } };
    }

    Event keepLive()
    {
        return { origin::window, "live.keep", {} };
    }

    Event dropLive()
    {
        return { origin::window, "live.drop", {} };
    }

    Event splitRange (const std::string& cueId, double at)
    {
        return { origin::window, "range.split",
                 { osc::Value::string (cueId), osc::Value::float64 (at) } };
    }

    Event splitWhole (const std::string& cueId, double at, double length)
    {
        return { origin::window, "range.split",
                 { osc::Value::string (cueId), osc::Value::float64 (at), osc::Value::string ({}),
                   osc::Value::float64 (length) } };
    }

    Event spanRanges (const std::string& cueId, double start, double end)
    {
        return { origin::window, "range.span",
                 { osc::Value::string (cueId), osc::Value::float64 (start), osc::Value::float64 (end) } };
    }

    Event sliceSpan (const std::string& cueId, double from, double to, int count, double length)
    {
        return { origin::window, "range.slices",
                 { osc::Value::string (cueId), osc::Value::float64 (from), osc::Value::float64 (to),
                   osc::Value::int32 (count), osc::Value::float64 (length) } };
    }

    Event createMarker (const std::string& cueId, double at, const std::string& name)
    {
        return { origin::window, "marker.create",
                 { osc::Value::string (cueId), osc::Value::float64 (at), osc::Value::string (name) } };
    }

    Event sectionSplit (const std::string& cueId, double at)
    {
        return { origin::window, "section.split",
                 { osc::Value::string (cueId), osc::Value::float64 (at) } };
    }

    Event sectionJoin (const std::string& sectionId)
    {
        return { origin::window, "section.join", { osc::Value::string (sectionId) } };
    }

    Event sectionTrim (const std::string& sectionId, double in, double out)
    {
        return { origin::window, "section.trim",
                 { osc::Value::string (sectionId), osc::Value::float64 (in), osc::Value::float64 (out) } };
    }

    Event sectionMove (const std::string& sectionId, int index)
    {
        return { origin::window, "section.move",
                 { osc::Value::string (sectionId), osc::Value::int32 (index) } };
    }

    Event sectionRemove (const std::string& sectionId, bool leaveGap)
    {
        if (! leaveGap)
            return { origin::window, "section.remove", { osc::Value::string (sectionId) } };

        return { origin::window, "section.remove", { osc::Value::string (sectionId), osc::Value::int32 (1) } };
    }

    Event sectionEdge (const std::string& sectionId, bool inSide, double seconds)
    {
        return { origin::window, "section.edge",
                 { osc::Value::string (sectionId), osc::Value::string (inSide ? "in" : "out"),
                   osc::Value::float64 (seconds) } };
    }

    Event sectionPlace (const std::string& sectionId, double seconds)
    {
        return { origin::window, "section.place", { osc::Value::string (sectionId), osc::Value::float64 (seconds) } };
    }

    Event sectionSlide (const std::string& sectionId, double seconds)
    {
        return { origin::window, "section.slide", { osc::Value::string (sectionId), osc::Value::float64 (seconds) } };
    }

    Event sectionFade (const std::string& sectionId, bool inSide, double seconds, bool alone)
    {
        return { origin::window, "section.fade",
                 { osc::Value::string (sectionId), osc::Value::string (inSide ? "in" : "out"),
                   osc::Value::float64 (seconds), osc::Value::int32 (alone ? 1 : 0) } };
    }

    Event sectionCurve (const std::string& sectionId, bool inSide, double curve, bool alone)
    {
        return { origin::window, "section.curve",
                 { osc::Value::string (sectionId), osc::Value::string (inSide ? "in" : "out"),
                   osc::Value::float64 (curve), osc::Value::int32 (alone ? 1 : 0) } };
    }

    Event sectionSplitSpan (const std::string& cueId, double from, double to)
    {
        return { origin::window, "section.splitSpan",
                 { osc::Value::string (cueId), osc::Value::float64 (from), osc::Value::float64 (to) } };
    }

    Event sectionDeleteSpan (const std::string& cueId, double from, double to, bool ripple)
    {
        return { origin::window, "section.deleteSpan",
                 { osc::Value::string (cueId), osc::Value::float64 (from), osc::Value::float64 (to),
                   osc::Value::int32 (ripple ? 1 : 0) } };
    }

    Event sectionClear (const std::string& cueId)
    {
        return { origin::window, "section.clear", { osc::Value::string (cueId) } };
    }

    Event freezeEdit (const std::string& cueId)
    {
        return { origin::window, "media.freeze", { osc::Value::string (cueId) } };
    }

    Event unfreezeEdit (const std::string& cueId)
    {
        return { origin::window, "media.unfreeze", { osc::Value::string (cueId) } };
    }

    Event carryFont (const std::string& family, bool restricted, bool replace)
    {
        return { origin::window, "fonts.carry", { osc::Value::string (family), osc::Value::boolean (restricted), osc::Value::boolean (replace) } };
    }

    Event addFontFile (const std::string& path, bool restricted, bool replace)
    {
        return { origin::window, "fonts.add", { osc::Value::string (path), osc::Value::boolean (restricted), osc::Value::boolean (replace) } };
    }

    Event removeFont (const std::string& family)
    {
        return { origin::window, "fonts.remove", { osc::Value::string (family) } };
    }

    Event fireCue (const std::string& cueId)
    {
        return { origin::window, "cue.fire", { osc::Value::string (cueId) } };
    }

    Event fireTrigger (const std::string& triggerId)
    {
        return { origin::window, "trigger.fire", { osc::Value::string (triggerId) } };
    }

    Event releaseTrigger (const std::string& triggerId)
    {
        return { origin::window, "trigger.release", { osc::Value::string (triggerId) } };
    }

    Event createList (const std::string& name, bool cart)
    {
        if (! cart)
            return { origin::window, "list.create", { osc::Value::string (name) } };

        return { origin::window, "list.create",
                 { osc::Value::string (name), osc::Value::string (""),
                   osc::Value::string ("kind"), osc::Value::string ("cart") } };
    }

    Event focusList (const std::string& listId)
    {
        return { origin::window, "list.focus", { osc::Value::string (listId) } };
    }

    Event createKeyTrigger (const std::string& cueId, const std::string& key)
    {
        return { origin::window, "trigger.create",
                 { osc::Value::string (cueId), osc::Value::string ("key"), osc::Value::string (""),
                   osc::Value::string ("key"), osc::Value::string (key) } };
    }

    Event createSoundTrigger (const std::string& cueId, const std::string& source)
    {
        return { origin::window, "trigger.create",
                 { osc::Value::string (cueId), osc::Value::string ("sound"), osc::Value::string (""),
                   osc::Value::string ("source"), osc::Value::string (source) } };
    }

    Event createBinding (const std::string& cueId, const std::string& target)
    {
        if (target.empty())
            return { origin::window, "binding.create", { osc::Value::string (cueId) } };

        return { origin::window, "binding.create",
                 { osc::Value::string (cueId), osc::Value::string (""),
                   osc::Value::string ("target"), osc::Value::string (target) } };
    }

    Event learnBinding (const std::string& bindingId)
    {
        return { origin::window, "binding.learn", { osc::Value::string (bindingId) } };
    }

    Event createRange (const std::string& cueId, double in, double out, bool toEnd)
    {
        std::vector<osc::Value> args { osc::Value::string (cueId), osc::Value::float64 (in),
                                       osc::Value::float64 (out) };

        //  The identifier left for the engine to draw, then the end said (§99).
        if (toEnd)
        {
            args.push_back (osc::Value::string ({}));
            args.push_back (osc::Value::boolean (true));
        }

        return { origin::window, "range.create", std::move (args) };
    }

    Event createLoopedRange (const std::string& cueId, double in, double out, int loops)
    {
        //  The identifier left for the engine to draw; to the end of what the cue plays.
        return { origin::window, "range.create",
                 { osc::Value::string (cueId), osc::Value::float64 (in), osc::Value::float64 (out),
                   osc::Value::string ({}), osc::Value::boolean (true), osc::Value::int32 (loops) } };
    }

    Event createSlice (const std::string& cueId, double in, double out, bool toEnd, int loops)
    {
        return { origin::window, "range.create",
                 { osc::Value::string (cueId), osc::Value::float64 (in), osc::Value::float64 (out),
                   osc::Value::string ({}), osc::Value::boolean (toEnd), osc::Value::int32 (loops) } };
    }

    Event moveObject (const std::string& id, const std::string& parent, int index)
    {
        return { origin::window, "object.move",
                 { osc::Value::string (id), osc::Value::string (parent),
                   osc::Value::int32 (index == -1 ? std::numeric_limits<std::int32_t>::max() : index) } };
    }

    Event moveObjects (const std::vector<std::string>& ids, const std::string& parent, int index)
    {
        if (ids.size() == 1)
            return moveObject (ids.front(), parent, index);

        std::string joined;

        for (const auto& id : ids)
            joined += (joined.empty() ? "" : " ") + id;

        return { origin::window, "object.moveMany",
                 { osc::Value::string (joined), osc::Value::string (parent),
                   osc::Value::int32 (index == -1 ? std::numeric_limits<std::int32_t>::max() : index) } };
    }

    Event poolCue (const std::string& cueId, const std::string& onto)
    {
        return { origin::window, "cue.pool", { osc::Value::string (cueId), osc::Value::string (onto) } };
    }

    Event saveAs (const std::string& folder, bool withMedia)
    {
        if (withMedia)
            return { origin::window, "document.saveAs", { osc::Value::string (folder), osc::Value::boolean (true) } };

        return { origin::window, "document.saveAs", { osc::Value::string (folder) } };
    }

    Event copyCues (const std::vector<std::string>& ids)
    {
        std::string joined;

        for (std::size_t at = 0; at < ids.size(); ++at)
            joined += (at == 0 ? "" : " ") + ids[at];

        return { origin::window, "document.copy", { osc::Value::string (joined) } };
    }

    Event pasteCues (const std::string& parent, int index, const std::string& fragment)
    {
        return { origin::window, "document.paste",
                 { osc::Value::string (parent), osc::Value::int32 (index), osc::Value::string (fragment) } };
    }

    Event copyPart (const std::string& part, const std::string& cueId)
    {
        return { origin::window, "cue.copyPart", { osc::Value::string (part), osc::Value::string (cueId) } };
    }

    Event pastePart (const std::string& fragment, const std::vector<std::string>& cueIds,
                     const std::vector<double>& lengths)
    {
        std::string joined;

        for (const auto& id : cueIds)
            joined += (joined.empty() ? "" : " ") + id;

        if (lengths.empty())
            return { origin::window, "cue.pastePart", { osc::Value::string (fragment), osc::Value::string (joined) } };

        //  Each target's file length, in their order (namespace draft §173): `ids` left empty, for the engine to draw.
        std::string said;

        for (const auto length : lengths)
            said += (said.empty() ? "" : " ") + osc::formatDouble (length);

        return { origin::window, "cue.pastePart", { osc::Value::string (fragment), osc::Value::string (joined),
                                                    osc::Value::string (""), osc::Value::string (said) } };
    }

    Event createCueTemplate (const std::string& name, const std::string& cueId)
    {
        return { origin::window, "cueTemplate.create", { osc::Value::string (name), osc::Value::string (cueId) } };
    }

    Event saveCueTemplate (const std::string& templateId, const std::string& cueId)
    {
        return { origin::window, "cueTemplate.save", { osc::Value::string (templateId), osc::Value::string (cueId) } };
    }

    Event applyCueTemplate (const std::string& templateId, const std::vector<std::string>& cueIds)
    {
        std::string joined;

        for (const auto& id : cueIds)
            joined += (joined.empty() ? "" : " ") + id;

        return { origin::window, "cueTemplate.apply", { osc::Value::string (templateId), osc::Value::string (joined) } };
    }

    Event createCueFrom (const std::string& parent, int index, const std::string& templateId,
                         const std::string& name, const std::vector<std::pair<std::string, std::string>>& bornWith)
    {
        /*  BOTH IDENTIFIERS EMPTY, the cue's and its children's: the engine
            draws them and the record carries them (`cue.create`'s shape). */
        std::vector<osc::Value> args { osc::Value::string (parent), osc::Value::int32 (index),
                                       osc::Value::string (templateId), osc::Value::string (name),
                                       osc::Value::string (""), osc::Value::string ("") };

        for (const auto& [row, value] : bornWith)
        {
            args.push_back (osc::Value::string (row));
            args.push_back (osc::Value::string (value));
        }

        return { origin::window, "cue.createFrom", std::move (args) };
    }

    Event groupRole (const std::string& group, const std::string& role)
    {
        return { origin::window, "group.role", { osc::Value::string (group), osc::Value::string (role) } };
    }

    Event listPersistent (const std::string& list)
    {
        return { origin::window, "list.persistent", { osc::Value::string (list) } };
    }

    Event deleteObject (const std::string& id)
    {
        return { origin::window, "object.delete", { osc::Value::string (id) } };
    }

    Event setNode (const std::string& address, const std::string& text)
    {
        /*  A STRING, WHATEVER THE ROW'S TYPE IS. `node.set` declares its value
            parameter as `*` and the engine coerces to the row's declared tag,
            refusing what will not go - which is the right place for that
            decision: a client that parsed "12" into an int here would be a
            second copy of the type rules, and the one that disagreed. */
        return { origin::window, "node.set",
                 { osc::Value::string (address), osc::Value::string (text) } };
    }

    Event setNodes (const std::vector<std::pair<std::string, std::string>>& writes)
    {
        if (writes.size() == 1)
            return setNode (writes.front().first, writes.front().second);

        std::vector<osc::Value> args;
        args.reserve (writes.size() * 2);

        //  As strings, for `setNode`'s reason: the engine parses each against its row.
        for (const auto& [address, text] : writes)
        {
            args.push_back (osc::Value::string (address));
            args.push_back (osc::Value::string (text));
        }

        return { origin::window, "node.setMany", std::move (args) };
    }

    Event setAll (const std::vector<std::string>& addresses, const std::string& text)
    {
        std::vector<std::pair<std::string, std::string>> writes;
        writes.reserve (addresses.size());

        for (const auto& address : addresses)
            writes.emplace_back (address, text);

        return setNodes (writes);
    }

    Event kill (const std::string& runId)
    {
        return { origin::window, "run.kill", { osc::Value::string (runId) } };
    }

    Event seek (const std::string& runId, double seconds)
    {
        return { origin::window, "run.seek",
                 { osc::Value::string (runId), osc::Value::float64 (seconds) } };
    }

    Event aim (const std::string& listId, const std::string& cueId, double offset)
    {
        return { origin::window, "list.aim",
                 { osc::Value::string (listId), osc::Value::string (cueId),
                   osc::Value::float64 (offset) } };
    }

    Event loadToTime (const std::string& listId)
    {
        return { origin::window, "list.loadToTime", { osc::Value::string (listId) } };
    }

    Event recordStart() { return plain ("record.start"); }
    Event recordStop()  { return plain ("record.stop"); }

    Event createDevice (const std::string& prefix)
    {
        /*  The empty second argument is the namespace file, and it is what
            makes this an opaque device. See the header. */
        return { origin::window, "mount.create",
                 { osc::Value::string (prefix), osc::Value::string ({}) } };
    }

    Event createDeviceFromPreset (const std::string& slug)
    {
        return { origin::window, "mount.createFromPreset", { osc::Value::string (slug) } };
    }

    Event refreshPreset (const std::string& deviceId)
    {
        return { origin::window, "mount.refreshPreset", { osc::Value::string (deviceId) } };
    }

    Event savePreset (const std::string& deviceId, const std::string& slug)
    {
        return { origin::window, "preset.save", { osc::Value::string (deviceId), osc::Value::string (slug) } };
    }

    Event rescanPresets() { return plain ("preset.rescan"); }

    Event browseNetwork() { return plain ("network.browse"); }

    Event createDeviceAt (const std::string& host, int queryPort, const std::string& name)
    {
        return { origin::window, "mount.describeAt",
                 { osc::Value::string (host), osc::Value::int32 (queryPort), osc::Value::string (name) } };
    }

    Event createPort (const std::string& name)
    {
        return { origin::window, "port.create", { osc::Value::string (name) } };
    }

    Event createSerial (const std::string& name)
    {
        return { origin::window, "serial.create", { osc::Value::string (name) } };
    }

    Event createSurface (const std::string& profile, const std::string& name)
    {
        /*  NO NAME IS NO ARGUMENT, rather than an empty one: the engine's
            record carries the name in a fixed position either way, and a
            gesture that said "" would be this window deciding what a surface
            nobody named is called. */
        if (name.empty())
            return { origin::window, "surface.create", { osc::Value::string (profile) } };

        return { origin::window, "surface.create",
                 { osc::Value::string (profile), osc::Value::string (name) } };
    }

    Event extendSurface (const std::string& surfaceId)
    {
        return { origin::window, "surface.extend", { osc::Value::string (surfaceId) } };
    }

    Event createStrip (const std::string& surfaceId)
    {
        return { origin::window, "strip.create", { osc::Value::string (surfaceId) } };
    }

    Event createDca (const std::string& name)
    {
        return { origin::window, "dca.create", { osc::Value::string (name) } };
    }

    Event createCanvas (const std::string& name)
    {
        return { origin::window, "canvas.create", { osc::Value::string (name) } };
    }

    Event createVideoOutput (const std::string& name, const std::string& canvasId)
    {
        return { origin::window, "videoOutput.create", { osc::Value::string (name), osc::Value::string (canvasId) } };
    }

    Event createVideoInput (const std::string& name, const std::string& kind)
    {
        return { origin::window, "videoInput.create", { osc::Value::string (name), osc::Value::string (kind) } };
    }

    Event createVideoInsert (const std::string& name, const std::string& kind,
                             const std::string& sendName, const std::string& returnSender)
    {
        std::vector<osc::Value> args { osc::Value::string (name), osc::Value::string (kind) };

        //  Both names written when it is made (§47, AAK), never moved after.
        if (! sendName.empty() || ! returnSender.empty())
        {
            args.push_back (osc::Value::string (sendName));
            args.push_back (osc::Value::string (returnSender));
        }

        return { origin::window, "videoInsert.create", std::move (args) };
    }

    Event createZone (const std::string& outputId, const std::string& canvasId)
    {
        return { origin::window, "zone.create", { osc::Value::string (outputId), osc::Value::string (canvasId) } };
    }

    Event createMessage (const std::string& cueId, const std::string& address, const std::string& value)
    {
        return { origin::window, "message.create",
                 { osc::Value::string (cueId), osc::Value::string (address), osc::Value::string (value) } };
    }

    Event promoteMessage (const std::string& messageId)
    {
        return { origin::window, "message.promote", { osc::Value::string (messageId) } };
    }

    Event createCurve (const std::string& parentId, int arg)
    {
        return { origin::window, "curve.create", { osc::Value::string (parentId), osc::Value::int32 (arg) } };
    }

    Event curveArm (const std::string& cueId)
    {
        return { origin::window, "curve.arm", { osc::Value::string (cueId) } };
    }

    Event curveFree()
    {
        return { origin::window, "curve.free", {} };
    }

    Event curveRec (const std::string& curveId, bool on)
    {
        return { origin::window, "curve.rec", { osc::Value::string (curveId), osc::Value::boolean (on) } };
    }

    Event curveRecord (double fromSeconds)
    {
        return { origin::window, "curve.record", { osc::Value::float64 (std::max (fromSeconds, 0.0)) } };
    }

    Event curveStop()
    {
        return { origin::window, "curve.stop", {} };
    }

    Event spaceMouseCloseDriver()
    {
        return { origin::window, "spacemouse.closeDriver", {} };
    }

    Event streamDeckCloseApp()
    {
        return { origin::window, "streamdeck.closeApp", {} };
    }

    Event pressCue (const std::string& cueId)
    {
        return { origin::window, "cue.press", { osc::Value::string (cueId) } };
    }

    Event pressCue (const std::string& cueId, int velocity)
    {
        return { origin::window, "cue.press", { osc::Value::string (cueId), osc::Value::int32 (velocity) } };
    }

    Event learnDeckKey (const std::string& cueId)
    {
        return { origin::window, "surface.learnKey", { osc::Value::string (cueId) } };
    }

    Event releaseCue (const std::string& cueId)
    {
        return { origin::window, "cue.release", { osc::Value::string (cueId) } };
    }

    Event identifyVideoOutput (const std::string& outputId, bool on)
    {
        return { origin::window, "videoOutput.identify", { osc::Value::string (outputId), osc::Value::boolean (on) } };
    }

    Event gridVideoOutput (const std::string& outputId, bool on)
    {
        return { origin::window, "videoOutput.grid", { osc::Value::string (outputId), osc::Value::boolean (on) } };
    }

    Event findRemote (const std::string& remoteId, const std::string& password)
    {
        if (password.empty())
            return { origin::window, "remote.find", { osc::Value::string (remoteId) } };

        return { origin::window, "remote.find",
                 { osc::Value::string (remoteId), osc::Value::int32 (30), osc::Value::string (password) } };
    }

    Event hideProjectors (bool on)
    {
        return { origin::window, "video.hideProjectors", { osc::Value::boolean (on) } };
    }

    Event cleanAnalysisCache()
    {
        return { origin::window, "media.cleanCache", {} };
    }

    Event lookForMissingAgain()
    {
        return { origin::window, "media.lookAgain", {} };
    }

    Event convertMovie (const std::string& file, const std::string& scope, const std::string& format, bool sound)
    {
        return { origin::window, "media.convert", { osc::Value::string (file), osc::Value::string (scope),
                                                    osc::Value::string (format), osc::Value::boolean (sound) } };
    }

    Event cancelConversion (const std::string& file)
    {
        return { origin::window, "media.convert.cancel", { osc::Value::string (file) } };
    }

    Event installFfmpeg()
    {
        return { origin::window, "ffmpeg.install", {} };
    }

    Event editPatch (const std::string& cueId)
    {
        return { origin::window, "process.edit", { osc::Value::string (cueId) } };
    }

    Event installPd()
    {
        return { origin::window, "pd.install", {} };
    }

    Event patchHelp()
    {
        return { origin::window, "process.help", {} };
    }

    Event editScript (const std::string& cueId)
    {
        return { origin::window, "script.edit", { osc::Value::string (cueId) } };
    }

    Event processSend (const std::string& runId, const std::string& name, const process::Atoms& atoms)
    {
        std::vector<osc::Value> args { osc::Value::string (runId), osc::Value::string (name) };
        for (const auto& atom : atoms)
            args.push_back (atom.isNumber ? osc::Value::float64 (atom.number) : osc::Value::string (atom.word));
        return { origin::window, "process.send", std::move (args) };
    }

    Event pressStrip (const std::string& stripId, int velocity)
    {
        /*  A HAND WITH NO VELOCITY SAYS NONE. The argument is optional because
            not every hand has one - a key, a fader lifted from the bottom - and
            a record carrying a number nobody struck would tell a reader of the
            log that a pad was hit that hard. Left out, the engine starts the
            clip where its strip puts it - unity under a pad or a fader at the
            bottom, the fader's own level once it is lifted - as it does for
            any press without one. */
        if (velocity < 1)
            return { origin::window, "strip.press", { osc::Value::string (stripId) } };

        return { origin::window, "strip.press",
                 { osc::Value::string (stripId), osc::Value::int32 (velocity) } };
    }

    Event releaseStrip (const std::string& stripId)
    {
        return { origin::window, "strip.release", { osc::Value::string (stripId) } };
    }

    Event touchNode (const std::string& address)
    {
        return { origin::window, "node.touch", { osc::Value::string (address) } };
    }

    Event releaseNode (const std::string& address)
    {
        return { origin::window, "node.release", { osc::Value::string (address) } };
    }

    Event createBus (const std::string& kind, int width, int index)
    {
        return { origin::window, "bus.create",
                 { osc::Value::string (kind), osc::Value::int32 (width),
                   osc::Value::int32 (index) } };
    }

    Event deleteBus (const std::string& busId)
    {
        return { origin::window, "bus.delete", { osc::Value::string (busId) } };
    }

    Event moveBus (const std::string& busId, int index)
    {
        return { origin::window, "bus.move",
                 { osc::Value::string (busId), osc::Value::int32 (index) } };
    }

    Event setBusWidth (const std::string& busId, int width)
    {
        return { origin::window, "bus.width",
                 { osc::Value::string (busId), osc::Value::int32 (width) } };
    }

    Event createInput (int width, int index)
    {
        return { origin::window, "input.create",
                 { osc::Value::int32 (width), osc::Value::int32 (index) } };
    }

    Event deleteInput (const std::string& inputId)
    {
        return { origin::window, "input.delete", { osc::Value::string (inputId) } };
    }

    Event moveInput (const std::string& inputId, int index)
    {
        return { origin::window, "input.move",
                 { osc::Value::string (inputId), osc::Value::int32 (index) } };
    }

    Event setInputPatchSettled (bool settled)
    {
        return { origin::window, "node.set",
                 { osc::Value::string ("/godot/audio/inputPatchSettled"),
                   osc::Value::boolean (settled) } };
    }

    Event setPatchSettled (bool settled)
    {
        /*  A boolean rather than the word, as `setLocked` explains: the row is
            a `T` and the value carries its own type. */
        return { origin::window, "node.set",
                 { osc::Value::string ("/godot/audio/patchSettled"),
                   osc::Value::boolean (settled) } };
    }

    Event setLocked (bool locked)
    {
        /*  A BOOLEAN, not the word "true": `node.set` takes its value as a
            wildcard and the row is a `T`, so the value carries its own type
            and nothing has to parse a string back into one. The page sends
            the same two OSC tags. */
        return { origin::window, "node.set",
                 { osc::Value::string ("/godot/document/locked"), osc::Value::boolean (locked) } };
    }

    /*  THE PAIR'S (namespace draft §58.4). Nothing after the operator's five:
        each takes its argument as applied from the engine, which is what lets a
        replay - which sees no other machine - refuse one where the session did. */
    Event takeOver()    { return plain ("pair.takeOver"); }
    Event handOver()    { return plain ("pair.handOver"); }
    Event keepTheShow() { return plain ("pair.keep"); }
    Event realign()     { return plain ("pair.realign"); }
    Event adoptShow()   { return plain ("pair.adoptShow"); }

    Event setPairRole (const std::string& role)
    {
        return { origin::window, "pair.setRole", { osc::Value::string (role) } };
    }

    Event setPairPeers (const std::string& addresses)
    {
        return { origin::window, "pair.setPeers", { osc::Value::string (addresses) } };
    }

    Event setPairTimeout (double seconds)
    {
        return { origin::window, "pair.setTimeout", { osc::Value::float32 (static_cast<float> (seconds)) } };
    }
}

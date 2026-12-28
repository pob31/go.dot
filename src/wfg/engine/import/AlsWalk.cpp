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

#include <wfg/engine/import/AlsWalk.h>

#include <wfg/engine/osc/OscValue.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace wfg::import::als
{
    namespace
    {
        //======================================================================
        //  Numbers.

        bool same (double a, double b, double tolerance = 1.0e-9) noexcept
        {
            return std::abs (a - b) <= tolerance;
        }

        double gainOfDb (double db) noexcept
        {
            return std::pow (10.0, db / 20.0);
        }

        /*  Live's returns are named with their letter in front - "A-Face" - and
            the letter is Live's, not the designer's. */
        std::string withoutLetter (const std::string& name)
        {
            if (name.size() > 2 && name[1] == '-' && std::isupper (static_cast<unsigned char> (name[0])) != 0)
                return name.substr (2);

            return name;
        }

        //======================================================================
        //  An envelope as a curve of decibels against the CLIP's beats.

        /*  WHAT AN ENVELOPE'S POINT IS IN DECIBELS: a volume or a send is a
            gain; a modulation scales the clip from silence at -1 to unity at 1. */
        double pointDb (const Envelope& envelope, double value, const Laws& laws)
        {
            if (envelope.target.what == Parameter::modulation)
            {
                const auto factor = (value + 1.0) * 0.5;
                return factor <= 1.0e-6 ? laws.silenceDb : std::max (laws.silenceDb, 20.0 * std::log10 (factor));
            }

            return decibels (value, laws);
        }

        /*  AN ENVELOPE'S OWN NUMBER at a beat of its clip, straight between its
            points and held beyond its ends - a pan's -1..1 (namespace draft 152).

            AT A STEP - two points at one beat - IT IS THE SECOND (2026-12-04):
            what Live plays from that beat on. A step at the very start of a clip
            was read as the value before it, and a carrier drawn "+6 dB, then
            straight down to the floor" at its first beat opened its sound at
            +6 dB and took seventeen seconds to bring it down to the silence it
            starts in. `sampleBeats` asks a hair either side of every point, so a
            step anywhere else is still the short ramp it was. */
        double envelopeValue (const Envelope& envelope, double beats)
        {
            const auto& points = envelope.points;

            if (points.empty())
                return 0.0;

            if (beats <= points.front().beats)
                return points.front().value;

            for (std::size_t at = 1; at < points.size(); ++at)
            {
                const auto& a = points[at - 1];
                const auto& b = points[at];

                if (beats >= b.beats)
                    continue;

                const auto span = b.beats - a.beats;
                return span > 0.0 ? a.value + (b.value - a.value) * (beats - a.beats) / span : b.value;
            }

            return points.back().value;
        }

        /*  The envelope's level at a beat of its clip, by the law that joins its
            points (QU): before its first point the first's, after its last the
            last's. */
        double envelopeDb (const Envelope& envelope, double beats, const Laws& laws)
        {
            const auto& points = envelope.points;

            if (points.empty())
                return 0.0;

            if (beats <= points.front().beats)
                return pointDb (envelope, points.front().value, laws);

            for (std::size_t at = 1; at < points.size(); ++at)
            {
                const auto& a = points[at - 1];
                const auto& b = points[at];

                if (beats >= b.beats)
                    continue;

                const auto span = b.beats - a.beats;
                const auto fraction = span > 0.0 ? (beats - a.beats) / span : 1.0;

                if (envelope.target.what == Parameter::modulation
                      || laws.volume == Laws::Volume::straightInGain)
                {
                    const auto value = a.value + (b.value - a.value) * fraction;
                    return pointDb (envelope, value, laws);
                }

                const auto from = pointDb (envelope, a.value, laws);
                const auto to = pointDb (envelope, b.value, laws);
                return from + (to - from) * fraction;
            }

            return pointDb (envelope, points.back().value, laws);
        }

        bool moves (const Envelope& envelope)
        {
            for (std::size_t at = 1; at < envelope.points.size(); ++at)
                if (! same (envelope.points[at].value, envelope.points[0].value, 1.0e-7))
                    return true;

            return false;
        }

        /*  A SWITCH HAS NO SLOPE: what the last point before says. */
        double switchAt (const Envelope& envelope, double beats)
        {
            auto value = envelope.points.empty() ? 0.0 : envelope.points.front().value;

            for (const auto& point : envelope.points)
                if (point.beats <= beats + 1.0e-9)
                    value = point.value;

            return value;
        }

        double lastValue (const Envelope& envelope)
        {
            return envelope.points.empty() ? 0.0 : envelope.points.back().value;
        }

        //======================================================================
        //  The graph: which tracks feed which, and where it all comes out.

        /*  ONE FACTOR OF A PATH: a track's volume, or one of its sends. */
        struct Term
        {
            std::string trackId;
            Parameter what = Parameter::volume;
            int send = -1;

            bool operator== (const Term& other) const
            {
                return trackId == other.trackId && what == other.what && send == other.send;
            }
        };

        struct Path
        {
            std::string mix;
            std::vector<Term> terms;
            std::optional<double> pan;  ///< a direct out sent into an owner: its side (BDT)

            /*  IT REACHES THE MIX'S CHANNELS WITHOUT ITS FADER (2026-12-04): a
                track wired straight to interface outputs a return also holds is
                sent into that return's mix (BDT), and the return's fader was
                never on its way - a mic at 0 dB on output 33 came over 9 dB
                down, the level of the return that shares the output. */
            bool straight = false;
        };

        /*  WHAT A PARAMETER STANDS AT, held between the clips that move it
            (QU's third law): a track's volume and sends, by track Id. */
        struct Held
        {
            double volume = 1.0;
            std::vector<double> sends;
            bool active = true;         ///< the track activator, as the scenes leave it
        };

        /*  LIVE'S OWN DYNAMICS (namespace draft §141, BIC): its Compressor and
            Glue Compressor become the cue's compressor, its Gate the gate. */
        bool isLiveCompressor (const std::string& kind)
        {
            return kind == "Compressor2" || kind == "GlueCompressor";
        }

        bool isLiveGate (const std::string& kind)
        {
            return kind == "Gate";
        }

        //  A device as Live's own screen names it: a plugin by its name, Live's dynamics by theirs.
        std::string shownName (const Device& device)
        {
            if (! device.name.empty())  return device.name;
            if (device.kind == "Compressor2")     return "Compressor";
            if (device.kind == "GlueCompressor")  return "Glue Compressor";
            return device.kind;
        }

        //  Whether a device's sidechain is switched on and routed somewhere.
        bool sideChainOn (const Device& device)
        {
            const auto on = device.values.find ("SideChain/OnOff");
            return on != device.values.end() && on->second > 0.5
                     && device.sideChain.kind != Routing::Kind::none && device.sideChain.kind != Routing::Kind::other;
        }

        //  Where on a track Live takes a sidechain, as its menu says it.
        std::string tapWords (const std::string& tap)
        {
            if (tap == "PreFxOut")      return "Pre FX";
            if (tap == "PostFxOut")     return "Post FX";
            if (tap == "PostMixerOut")  return "Post Mixer";
            return tap.empty() ? std::string ("its output") : tap;
        }

        struct Graph
        {
            const LiveSet& set;
            const Laws& laws;
            std::map<std::string, const Track*> byId;
            std::map<std::string, int> returnIndex;
            std::vector<Mix> mixes;
            std::vector<Note>& notes;

            Graph (const LiveSet& setToUse, const Laws& lawsToUse, std::vector<Note>& notesToUse)
                : set (setToUse), laws (lawsToUse), notes (notesToUse)
            {
                for (const auto& track : set.tracks)
                    byId[track.id] = &track;

                for (std::size_t at = 0; at < set.returns.size(); ++at)
                {
                    byId[set.returns[at].id] = &set.returns[at];
                    returnIndex[set.returns[at].id] = static_cast<int> (at);
                }

                buildMixes();
            }

            const Track* track (const std::string& id) const
            {
                const auto found = byId.find (id);
                return found == byId.end() ? nullptr : found->second;
            }

            const Mix* mixOf (const std::string& key) const
            {
                for (const auto& one : mixes)
                    if (one.key == key)
                        return &one;

                return nullptr;
            }

            /*  THE MIXES: each return that reaches the interface, and the master
                when anything is sent to it, in the order of their pairs. A
                return carrying devices or sending into another is an aux
                (namespace draft §93, answering QE). Then every track wired
                straight to the interface, a direct out (§121, BDS), and the
                channels shared out among them (BDT). */
            void buildMixes()
            {
                const auto pairOf = [this] (const Routing& output, bool& mono) -> int
                {
                    mono = false;

                    if (output.kind == Routing::Kind::external)
                    {
                        mono = ! output.stereo;
                        return output.channel;
                    }

                    if (output.kind == Routing::Kind::master && set.master.has_value()
                          && set.master->output.kind == Routing::Kind::external)
                    {
                        mono = ! set.master->output.stereo;
                        return set.master->output.channel;
                    }

                    return -1;
                };

                for (std::size_t at = 0; at < set.returns.size(); ++at)
                {
                    const auto& ret = set.returns[at];

                    Mix mix;
                    mix.key = "return:" + std::to_string (at);
                    mix.name = withoutLetter (ret.name);
                    mix.pair = pairOf (ret.output, mix.mono);
                    mix.levelDb = decibels (ret.volume, laws);

                    /*  ITS DEVICES SORTED: an EQ Eight is the aux's EQ, a
                        plugin of somebody else's is carried onto its chain, and
                        Live's own are noted. A Utility (`StereoGain`) is passed
                        over, as it always was. */
                    for (const auto& device : ret.devices)
                    {
                        const auto called = device.name.empty() ? device.kind : device.name;
                        mix.effects.push_back (called);

                        if (device.kind == "StereoGain")
                            continue;

                        mix.aux = true;

                        if (device.kind == "Eq8" && ! device.on)
                            continue;       //  bypassed: not the one that was heard (B145)

                        if (device.kind == "Eq8")
                            mix.eqs.push_back (&device);
                        else if (isLiveCompressor (device.kind) && mix.dyn.compressor == nullptr && device.on)
                            mix.dyn.compressor = &device;   //  the aux's own stage (§141, BIC)
                        else if (isLiveGate (device.kind) && mix.dyn.gate == nullptr && device.on)
                            mix.dyn.gate = &device;
                        else if (device.plugin.has_value())
                            mix.plugins.push_back (&device);
                        else
                            mix.liveDevices.push_back (called);
                    }

                    if (mix.pair < 0 && ! mix.aux)
                        notes.push_back ({ Note::Kind::dropped, -1, ret.name,
                                           "the return reaches no output of the interface, so nothing sent to it "
                                           "is heard" });

                    if (ret.output.kind == Routing::Kind::master)
                        mix.levelDb += set.master.has_value() ? decibels (set.master->volume, laws) : 0.0;

                    mixes.push_back (std::move (mix));
                }

                if (set.master.has_value())
                {
                    Mix master;
                    master.key = "master";
                    master.name = "Master";
                    master.pair = pairOf (set.master->output, master.mono);
                    master.levelDb = decibels (set.master->volume, laws);
                    mixes.push_back (std::move (master));
                }

                /*  A TRACK WIRED STRAIGHT TO THE INTERFACE (namespace draft
                    §121, BDS): an output of its own, named after it. */
                for (const auto& track : set.tracks)
                {
                    if (track.output.kind != Routing::Kind::external || track.output.channel < 0)
                        continue;

                    Mix direct;
                    direct.key = "direct:" + track.id;
                    direct.name = track.name;
                    direct.direct = true;
                    direct.mono = ! track.output.stereo;
                    direct.pair = track.output.channel;
                    mixes.push_back (std::move (direct));
                }

                /*  A RETURN SENDING INTO ANOTHER (namespace draft §93, AVW): it
                    is an aux, and the send is its own - into an aux at the
                    send's level, into a mix with that mix's fader folded in, as
                    a sound's sends are. Live does not send a return into itself. */
                for (std::size_t at = 0; at < set.returns.size() && at < mixes.size(); ++at)
                    for (std::size_t into = 0; into < set.returns[at].sends.size() && into < set.returns.size(); ++into)
                        if (into != at && decibels (set.returns[at].sends[into], laws) > laws.floorDb + 0.01)
                            mixes[at].aux = true;

                shareChannels();

                /*  A BUS WITH OUTPUTS OF ITS OWN THAT A CLIP MOVES, under a sound
                    that goes elsewhere too (audit 2026-12-27, import-1): a mix and
                    not a direct out. A direct out plays at the cue's level, which
                    is not this fader's to move, and the fade was written on a send
                    the cue had not got: turned down, the bus was heard louder. */
                for (const auto& track : set.tracks)
                    if (movedApart (track))
                        for (auto& mix : mixes)
                            if (mix.key == "direct:" + track.id && mix.direct && mix.pair >= 0 && mix.into.empty())
                            {
                                mix.direct = false;
                                notes.push_back ({ Note::Kind::info, -1, mix.name, "a clip moves its fader or its switch, and what goes "
                                                   "through it is heard another way too: its outputs are a mix the cues send "
                                                   "to, and not a direct out, so that the send is what moves" });
                            }

                for (std::size_t at = 0; at < set.returns.size() && at < mixes.size(); ++at)
                {
                    auto& mix = mixes[at];
                    const auto& ret = set.returns[at];

                    if (! mix.aux)
                    {
                        continue;
                    }

                    for (std::size_t into = 0; into < ret.sends.size() && into < set.returns.size(); ++into)
                    {
                        const auto db = decibels (ret.sends[into], laws);

                        if (into == at || db <= laws.floorDb + 0.01)
                            continue;

                        const auto& target = mixes[into];

                        if (! target.aux && target.pair < 0)
                            continue;

                        SendOut send;
                        send.mix = target.key;
                        send.levelDb = std::clamp (db + (target.aux ? 0.0 : target.levelDb), laws.silenceDb, 12.0);
                        mix.sends.push_back (send);
                    }

                    if (! mix.liveDevices.empty())
                        notes.push_back ({ Note::Kind::approximated, -1, ret.name,
                                           "is an aux in Go.dot, and its " + joined (mix.liveDevices)
                                           + (mix.liveDevices.size() == 1 ? " is" : " are")
                                           + " Live's own: the aux's chain is left for a plugin of yours"
                                             " (Show settings, Rack) - its sends come over on" });

                    for (const auto* plugin : mix.plugins)
                        notes.push_back ({ Note::Kind::info, -1, ret.name,
                                           "its " + (plugin->name.empty() ? plugin->kind : plugin->name)
                                           + " is carried onto the aux's chain, with the state Live saved" });

                    if (mix.eqs.size() > 1)
                        notes.push_back ({ Note::Kind::approximated, -1, ret.name,
                                           std::to_string (mix.eqs.size()) + " EQ Eights on the return; the aux's "
                                           "EQ takes the first" });

                    if (mix.pair < 0 && mix.into.empty() && mix.sends.empty())
                        notes.push_back ({ Note::Kind::info, -1, ret.name,
                                           "the aux reaches no output of the interface itself: only what it sends "
                                           "into another return is heard" });
                }
            }

            /*  TWO ON ONE PAIR (namespace draft §121, BDT; §198, BXX). The owner
                of a set of channels is the widest mix on them, then one with
                nothing of its own on the way out - a mix whose fader is folded
                into what is sent to it - then the first in Live's order. An aux
                never owns channels it shares: everything else on them would
                cross its fader, its EQ and its plugins. Where only auxes and
                direct outs are there, a mix at 0 dB is made for the channels
                and all go into it. Another whose channels all lie inside one owner's gives
                up its output and goes into the owner at 0 dB - a return as an
                aux with a send, a direct out by its track's path - a mono one
                panned to the side it landed on. One straddling two owners
                keeps nothing: Go.dot's patch is one bus a channel. */
            void shareChannels()
            {
                const auto channelsOf = [] (const Mix& one)
                {
                    std::vector<int> out;

                    if (one.pair < 0)
                        return out;

                    if (one.mono)
                        out.push_back (one.pair);
                    else
                        out.insert (out.end(), { 2 * one.pair, 2 * one.pair + 1 });

                    return out;
                };

                std::vector<std::size_t> order;

                for (std::size_t at = 0; at < mixes.size(); ++at)
                    if (mixes[at].pair >= 0)
                        order.push_back (at);

                const auto rank = [this] (std::size_t at)
                {
                    const auto& one = mixes[at];
                    return std::make_pair (one.mono, one.direct ? 2 : one.aux ? 1 : 0);
                };

                std::stable_sort (order.begin(), order.end(), [&rank] (std::size_t a, std::size_t b)
                {
                    return rank (a) < rank (b);
                });

                std::map<int, std::size_t> ownerOf;

                for (const auto at : order)
                {
                    const auto channels = channelsOf (mixes[at]);
                    std::set<std::size_t> owners;

                    for (const auto channel : channels)
                        if (const auto found = ownerOf.find (channel); found != ownerOf.end())
                            owners.insert (found->second);

                    if (owners.empty())
                    {
                        for (const auto channel : channels)
                            ownerOf[channel] = at;

                        continue;
                    }

                    const auto whole = owners.size() == 1
                                         && std::all_of (channels.begin(), channels.end(),
                                                         [&ownerOf] (int channel) { return ownerOf.count (channel) != 0; });

                    //  AN AUX GIVES THE CHANNELS UP to a mix of their own (B60).
                    if (whole && mixes[*owners.begin()].aux)
                    {
                        const auto held = *owners.begin();

                        Mix plain;
                        plain.mono = mixes[held].mono;
                        plain.pair = mixes[held].pair;
                        plain.key = std::string ("out:") + (plain.mono ? "M" : "S") + std::to_string (plain.pair);
                        plain.name = plain.mono ? "Output " + std::to_string (plain.pair + 1)
                                                : "Outputs " + std::to_string (2 * plain.pair + 1) + "/"
                                                    + std::to_string (2 * plain.pair + 2);

                        for (const auto channel : channelsOf (mixes[held]))
                            ownerOf[channel] = mixes.size();

                        owners = { mixes.size() };
                        mixes[held].pair = -1;

                        SendOut into;
                        into.mix = plain.key;
                        mixes[held].sends.push_back (std::move (into));

                        notes.push_back ({ Note::Kind::info, -1, mixes[held].name, "shares its outputs: it goes into \""
                                           + plain.name + "\", a mix made for them at 0 dB, so that nothing else on them"
                                             " crosses its level, its EQ or its plugins (namespace draft §198, BXX)" });
                        mixes.push_back (std::move (plain));
                    }

                    auto& one = mixes[at];

                    if (! whole)
                    {
                        std::string names;

                        for (const auto owner : owners)
                            names += (names.empty() ? "\"" : "\" and \"") + mixes[owner].name;

                        notes.push_back ({ Note::Kind::dropped, -1, one.name, "its outputs lie across " + names
                                           + "\"'s, which Go.dot's patch cannot share: it keeps no output of its own"
                                             " (namespace draft §121, BDT)" });
                        one.pair = -1;
                        continue;
                    }

                    const auto& owner = mixes[*owners.begin()];
                    std::optional<double> pan;

                    if (one.mono && ! owner.mono)
                        pan = channels.front() == 2 * owner.pair ? -1.0 : 1.0;

                    const auto side = pan.has_value() ? std::string (", panned to the side it was on") : std::string();
                    one.pair = -1;

                    if (one.direct)
                    {
                        one.into = owner.key;
                        one.pan = pan;
                        notes.push_back ({ Note::Kind::approximated, -1, one.name, "goes straight to the interface on "
                                           "channels \"" + owner.name + "\" holds: it is sent into that mix instead"
                                           + side + " (BDT)" });
                        continue;
                    }

                    one.aux = true;

                    SendOut send;
                    send.mix = owner.key;
                    send.levelDb = 0.0;     //  the owner's fader is on what is sent to it, not on its outputs (B60)
                    send.pan = pan;
                    one.sends.push_back (std::move (send));

                    notes.push_back ({ Note::Kind::approximated, -1, one.name, "shares its outputs with \"" + owner.name
                                       + "\": it is an aux with no output of its own, sent into that mix at 0 dB"
                                       + side + " (namespace draft §121, BDT)" });
                }
            }

            /*  Whether some clip of the set moves this track's fader, or its switch -
                its own, or a MIDI clip on a controller mapped to it - and a sound it
                carries has another way out. */
            bool movedApart (const Track& bus) const
            {
                const auto movesOf = [] (const Track& track, const std::string& id, Parameter what)
                {
                    return std::any_of (track.slots.begin(), track.slots.end(), [&] (const auto& slot)
                    {
                        return slot.clip.has_value()
                                 && std::any_of (slot.clip->envelopes.begin(), slot.clip->envelopes.end(), [&] (const Envelope& envelope)
                                                 { return envelope.target.trackId == id && envelope.target.what == what; });
                    });
                };

                //  Its switch too (proofread 2026-12-28, B4): a direct out can no more be silenced by a send than turned down.
                const auto moved = std::any_of (set.tracks.begin(), set.tracks.end(), [&] (const Track& track)
                                                { return movesOf (track, bus.id, Parameter::volume) || movesOf (track, bus.id, Parameter::active); })
                                     || std::any_of (set.mappings.begin(), set.mappings.end(), [&bus] (const Mapping& mapping)
                                                     { return ! mapping.note && mapping.target.trackId == bus.id
                                                                && (mapping.target.what == Parameter::volume
                                                                      || mapping.target.what == Parameter::active); });

                return moved && std::any_of (set.tracks.begin(), set.tracks.end(), [&] (const Track& track)
                {
                    const auto carried = (track.output.kind == Routing::Kind::track && track.output.trackId == bus.id)
                                           || (track.output.kind == Routing::Kind::group && track.groupId == bus.id)
                                           || (bus.input.kind == Routing::Kind::track && bus.input.trackId == track.id);

                    return carried && track.id != bus.id
                             && (movesOf (track, track.id, Parameter::send)
                                   || std::any_of (track.sends.begin(), track.sends.end(),
                                                   [this] (double send) { return decibels (send, laws) > laws.floorDb + 0.01; }));
                });
            }

            static std::string joined (const std::vector<std::string>& words)
            {
                std::string out;

                for (const auto& word : words)
                    out += (out.empty() ? "" : ", ") + word;

                return out;
            }

            /*  EVERY PATH FROM A TRACK TO A MIX, each the product of the faders
                and sends it crosses (QH). `prefix` is what the sound has already
                been through. A send before the fader leaves the fader out. */
            void paths (const std::string& trackId, std::vector<Term> prefix, std::vector<Path>& out,
                        int depth) const
            {
                const auto* node = track (trackId);

                if (node == nullptr || depth > 8)
                    return;

                const auto withVolume = [&prefix, &trackId]
                {
                    auto terms = prefix;
                    terms.push_back ({ trackId, Parameter::volume, -1 });
                    return terms;
                };

                /*  A RETURN IS A DESTINATION: what reaches it is its mix. */
                if (const auto found = returnIndex.find (trackId); found != returnIndex.end())
                {
                    out.push_back ({ "return:" + std::to_string (found->second), prefix, {} });
                    return;
                }

                for (std::size_t send = 0; send < node->sends.size() && send < set.returns.size(); ++send)
                {
                    const auto pre = send < set.sendsPre.size() && set.sendsPre[send];
                    auto terms = pre ? prefix : withVolume();
                    terms.push_back ({ trackId, Parameter::send, static_cast<int> (send) });
                    out.push_back ({ "return:" + std::to_string (send), terms, {} });
                }

                switch (node->output.kind)
                {
                    case Routing::Kind::track:
                        paths (node->output.trackId, withVolume(), out, depth + 1);
                        break;

                    case Routing::Kind::group:
                        paths (node->groupId, withVolume(), out, depth + 1);
                        break;

                    case Routing::Kind::master:
                        out.push_back ({ "master", withVolume(), {} });
                        break;

                    case Routing::Kind::external:
                        /*  ITS OWN OUTPUT (BDS), or the mix that holds those
                            channels (BDT). */
                        if (const auto* direct = mixOf ("direct:" + trackId); direct != nullptr)
                        {
                            if (! direct->into.empty())
                                out.push_back ({ direct->into, withVolume(), direct->pan, true });
                            else if (direct->pair >= 0)
                                out.push_back ({ direct->key, withVolume(), {} });
                        }
                        break;

                    case Routing::Kind::none:
                    case Routing::Kind::other:
                        break;
                }
            }
        };

        //======================================================================
        //  A curve's thinning, and its sampling over a clip.

        /*  RAMER-DOUGLAS-PEUCKER over (seconds, decibels), the error measured on
            levels clamped at -60 dB: below that a difference is one nobody
            hears, and a curve diving to silence would otherwise keep every
            sample of its tail. */
        void thinInto (const std::vector<CurvePoint>& points, std::size_t from, std::size_t to, double tolerance,
                       std::vector<bool>& keep)
        {
            if (to <= from + 1)
                return;

            const auto clamp = [] (double db) { return std::max (db, -60.0); };

            const auto& a = points[from];
            const auto& b = points[to];
            const auto span = b.seconds - a.seconds;

            double worst = 0.0;
            std::size_t worstAt = from;

            for (auto at = from + 1; at < to; ++at)
            {
                const auto fraction = span > 0.0 ? (points[at].seconds - a.seconds) / span : 0.0;
                const auto line = clamp (a.db) + (clamp (b.db) - clamp (a.db)) * fraction;
                const auto distance = std::abs (clamp (points[at].db) - line);

                if (distance > worst)
                {
                    worst = distance;
                    worstAt = at;
                }
            }

            if (worst > tolerance)
            {
                keep[worstAt] = true;
                thinInto (points, from, worstAt, tolerance, keep);
                thinInto (points, worstAt, to, tolerance, keep);
            }
        }

        bool flat (const std::vector<CurvePoint>& points, double tolerance = 0.05)
        {
            if (points.empty())
                return true;

            const auto [low, high] = std::minmax_element (points.begin(), points.end(),
                                                          [] (const CurvePoint& a, const CurvePoint& b)
                                                          { return a.db < b.db; });
            return high->db - low->db <= tolerance;
        }

        /*  A FADE'S DRAWING STARTS AT NOUGHT AND ENDS AT ONE, and a point a hair
            from either end is that end's: written to four places it would be
            the end, and the true last point - the silence a fade out arrives
            at - the one left out. */
        void fromNoughtToOne (std::vector<CurvePoint>& points)
        {
            if (points.empty())
                return;

            points.front().seconds = 0.0;
            points.back().seconds = 1.0;

            for (std::size_t at = points.size() - 1; at-- > 1;)
                if (points[at].seconds >= 1.0 - 5.0e-5 || points[at].seconds <= 5.0e-5)
                    points.erase (points.begin() + static_cast<std::ptrdiff_t> (at));
        }

        bool silentThroughout (const std::vector<CurvePoint>& points, const Laws& laws)
        {
            return std::all_of (points.begin(), points.end(),
                                [&laws] (const CurvePoint& point) { return point.db <= laws.floorDb + 0.01; });
        }
    }

    //==========================================================================
    double decibels (double gain, const Laws& laws)
    {
        const auto floorGain = gainOfDb (laws.floorDb);

        if (! (gain > floorGain * 1.0001))
            return laws.floorDb;

        return 20.0 * std::log10 (gain);
    }

    std::vector<CurvePoint> thin (const std::vector<CurvePoint>& points, double tolerance)
    {
        if (points.size() <= 2)
            return points;

        std::vector<bool> keep (points.size(), false);
        keep.front() = keep.back() = true;

        /*  WHERE A CURVE GOES IN OR OUT OF THE QUIET, both sides are kept: below
            -60 dB the error is measured as -60, so a corner there - a ramp
            arriving at the bottom of the fader, the silence it holds after -
            would otherwise be thinned away with the levels nobody hears. */
        for (std::size_t at = 1; at < points.size(); ++at)
            for (const auto quiet : { -60.0, -119.99 })
                if ((points[at].db <= quiet) != (points[at - 1].db <= quiet))
                    keep[at] = keep[at - 1] = true;

        thinInto (points, 0, points.size() - 1, tolerance, keep);

        std::vector<CurvePoint> out;

        for (std::size_t at = 0; at < points.size(); ++at)
            if (keep[at])
                out.push_back (points[at]);

        return out;
    }

    int wholeBeatsPerBar (const TimeSignature& signature) noexcept
    {
        return static_cast<int> (std::clamp<long> (std::lround (signature.beatsPerBar()), 1L, 32L));
    }

    bool sceneDoesSomething (const LiveSet& set, int scene)
    {
        if (scene < 0)
            return false;

        const auto index = static_cast<std::size_t> (scene);

        for (const auto& track : set.tracks)
        {
            if (track.kind == Track::Kind::group || index >= track.slots.size())
                continue;

            const auto& slot = track.slots[index];

            if (slot.clip.has_value() || slot.hasStop)
                return true;
        }

        return false;
    }

    //==========================================================================
    namespace
    {
        /*  WHAT IS PLAYING, AND WHERE EVERYTHING STANDS, as the scenes go by. */
        struct State
        {
            std::map<std::string, std::string> playing;     ///< source track Id to the sound's key
            std::map<std::string, Sound*> sounds;           ///< a sound's key to the sound itself
            std::map<std::string, const Clip*> soundClip;   ///< a sound's key to its clip
            std::map<std::string, Held> held;               ///< track Id to where its mixer stands
            std::map<std::string, double> rate;             ///< a sound's key to the speed it plays at now (BDR)

            /*  WHAT A SOUND'S LEVEL STANDS ON (2026-12-04): the faders every path
                it is heard by crosses, and the cue's level with their decibels
                summing to `sumDb`. A clip that moves one of them later is then a
                fade to `baseDb + (their sum now - sumDb)` - where the sound IS,
                whatever fades came before. The fades used to be reckoned from
                the cue's first level each time, so a second one started by
                jumping back to it: a drone taken 5 dB down by one scene leapt
                5 dB up as the next began its fade out. `buried`: its lane ends
                in silence, which no level lifts. */
            struct Standing
            {
                std::vector<Term> common;
                double baseDb = 0.0;
                double sumDb = 0.0;
                bool buried = false;
            };

            std::map<std::string, Standing> standing;                           ///< by the sound's key

            /*  EVERY FADER A SOUND'S LEVEL CONTAINS (audit 2026-12-27, import-3),
                a live input's and a loop's under a carrier among them: what a
                send's level must not count again. */
            std::map<std::string, std::vector<Term>> onLevel;

            /*  A SOUND SILENT BECAUSE SOMETHING ON ITS WAY IS SWITCHED OFF (import-7),
                and the level it has once that is on. */
            std::map<std::string, double> waitingLevel;
            std::set<std::string> offSaid;                                      ///< what was said to be off, once a set
            std::map<std::string, double> fadedLevel;                           ///< where its last fade left its level
            std::map<std::string, std::map<std::string, double>> fadedSends;    ///< and each send a fade moved
        };

        struct Walker
        {
            const LiveSet& set;
            const WalkOptions& options;
            const Laws& laws;
            Walk out;
            Graph graph;
            State state;

            /*  THE TEMPO AS THE SCENES GO BY (namespace draft §121, BDR): the
                set's, then each scene's that sets one, from that scene on - a
                night runs them in order, and Live keeps the last it was given. */
            double beatsPerRealSecond;

            /*  THE BAR AS THE SCENES GO BY (BEG): the master's time signature,
                then each scene's that sets one. */
            TimeSignature signature;

            /*  THE CONTROLS THE SET'S OWN MIDI CLIPS SEND (namespace draft
                §121, BDX, BDY): channel and controller, from every MIDI clip on
                a track with an output port. A mapping on one of these is driven
                by the set, not by a hand. */
            std::set<std::pair<int, int>> midiFed;
            std::set<std::string> loopbackSaid;
            std::map<const Device*, int> maxDeviceCues;     ///< a Max for Live device to the cues that played through it (§163)

            /*  THE SIDECHAINS (namespace draft §141, BIC): what each keyed device
                listens to, and each track some sidechain listens to - the key
                aux its sounds feed, where on the track Live takes it, and the
                sidechain's own gain. */
            struct KeySourceOut
            {
                std::string mix;
                std::string tap;
                double volumeDb = 0.0;
            };

            std::map<const Device*, KeyOut> keyOfDevice;
            std::map<std::string, KeySourceOut> keySourceOf;

            Walker (const LiveSet& setToUse, const WalkOptions& optionsToUse)
                : set (setToUse), options (optionsToUse), laws (optionsToUse.laws),
                  graph (setToUse, optionsToUse.laws, out.notes),
                  beatsPerRealSecond ((setToUse.tempo > 0.0 ? setToUse.tempo : 120.0) / 60.0),
                  signature (setToUse.timeSignature)
            {
                for (const auto& track : set.tracks)
                    state.held[track.id] = { track.volume, track.sends, track.active };

                for (const auto& ret : set.returns)
                    state.held[ret.id] = { ret.volume, ret.sends, ret.active };

                for (const auto& track : set.tracks)
                {
                    if (track.kind != Track::Kind::midi || track.midiOut.channel <= 0)
                        continue;

                    for (const auto& slot : track.slots)
                        if (slot.clip.has_value())
                            for (const auto& envelope : slot.clip->envelopes)
                                if (const auto cc = controllerOf (envelope); cc >= 0)
                                    midiFed.insert ({ track.midiOut.channel, cc });
                }

                out.mixes = graph.mixes;
                planKeys();
            }

            //==================================================================
            /*  THE SIDECHAINS, before any scene (namespace draft §141, BIC):
                every switched-on sidechain of Live's own dynamics, and of a
                return's plugin, turned into what Go.dot keys from - an input as
                that input; a return as its aux, or as the output it is; the
                master as its output; a track as a KEY AUX made for it, with no
                output, fed by its sounds. A group is not carried. Each said once
                in the report, on the track whose device listens. */
            void planKeys()
            {
                const auto plan = [this] (const Track& owner, const Device& device)
                {
                    if (! sideChainOn (device) || ! (isLiveCompressor (device.kind) || isLiveGate (device.kind)
                                                      || device.plugin.has_value()))
                        return;

                    const auto called = shownName (device);
                    const auto said = [&] (Note::Kind kind, const std::string& text)
                    {
                        out.notes.push_back ({ kind, -1, owner.name, called + "'s sidechain " + text });
                    };

                    if (const auto mix = device.values.find ("SideChain/DryWet");
                          mix != device.values.end() && mix->second < 0.995)
                        said (Note::Kind::approximated, "mixes its key at " + osc::formatDouble (std::round (mix->second * 100.0))
                                                        + " %, where Go.dot's key is the whole of it");

                    const auto& from = device.sideChain;
                    KeyOut key;

                    if (from.kind == Routing::Kind::external && from.channel >= 0)
                    {
                        key.input = from.channel;
                        key.inputStereo = from.stereo;
                        said (Note::Kind::info, "listens to the interface's "
                                                + (from.stereo ? "inputs " + std::to_string (2 * from.channel + 1) + "/"
                                                                   + std::to_string (2 * from.channel + 2)
                                                               : "input " + std::to_string (from.channel + 1))
                                                + ": keyed by that input");
                    }
                    else if (from.kind == Routing::Kind::master)
                    {
                        if (mixNamed ("master") == nullptr)
                        {
                            said (Note::Kind::dropped, "listens to the master, which reaches no output here: not carried");
                            return;
                        }

                        key.mix = "master";
                        said (Note::Kind::info, "listens to the master: keyed by that output, heard a block late "
                                                "(namespace draft §141, BIB)");
                    }
                    else if (from.kind == Routing::Kind::track && graph.returnIndex.count (from.trackId) != 0)
                    {
                        key.mix = "return:" + std::to_string (graph.returnIndex.at (from.trackId));
                        const auto* mix = mixNamed (key.mix);
                        said (Note::Kind::info, "listens to the return \"" + nameOf (from.trackId) + "\": keyed by "
                                                + (mix != nullptr && mix->aux ? std::string ("its aux") : std::string ("its output"))
                                                + ", heard a block late");
                    }
                    else if (from.kind == Routing::Kind::track && graph.track (from.trackId) != nullptr
                               && graph.track (from.trackId)->kind != Track::Kind::group)
                    {
                        key.mix = "key:" + from.trackId;
                        const auto source = nameOf (from.trackId);

                        if (keySourceOf.count (from.trackId) == 0)
                        {
                            Mix aux;
                            aux.key = key.mix;
                            aux.name = source + " key";
                            aux.aux = true;
                            aux.keyAux = true;
                            out.mixes.push_back (std::move (aux));

                            const auto volume = device.values.find ("SideChain/RoutedInput/Volume");
                            keySourceOf[from.trackId] = { key.mix, from.tap,
                                                          volume != device.values.end() ? decibels (volume->second, laws) : 0.0 };
                        }

                        said (Note::Kind::approximated, "listens to \"" + source + "\" (" + tapWords (from.tap) + "): an aux \""
                                                        + source + " key\" with no outputs, fed by that track's cues, keys it "
                                                          "- a block late, as an aux into a cue is (BHP)");
                    }
                    else
                    {
                        said (Note::Kind::dropped, "listens to "
                                                   + (from.kind == Routing::Kind::track ? "the group \"" + nameOf (from.trackId) + "\""
                                                                                        : std::string ("\"") + from.target + "\"")
                                                   + ", which Go.dot cannot key from: it hears its own sound");
                        return;
                    }

                    keyOfDevice[&device] = key;
                };

                for (const auto& track : set.tracks)
                    for (const auto& device : track.devices)
                        plan (track, device);

                for (const auto& ret : set.returns)
                    for (const auto& device : ret.devices)
                        plan (ret, device);

                //  An aux's own stage and its plugins listen to what was planned for them.
                for (auto& mix : out.mixes)
                {
                    if (! mix.aux || mix.keyAux)
                        continue;

                    mix.dyn.key = keyOf (mix.dyn);
                    mix.pluginKeys.clear();

                    for (const auto* plugin : mix.plugins)
                    {
                        const auto found = keyOfDevice.find (plugin);
                        mix.pluginKeys.push_back (found != keyOfDevice.end() ? found->second : KeyOut {});
                    }
                }
            }

            //  A stage's key: its compressor's sidechain first, else its gate's.
            KeyOut keyOf (const DynOut& dyn) const
            {
                for (const auto* device : { dyn.compressor, dyn.gate })
                    if (device != nullptr)
                        if (const auto found = keyOfDevice.find (device); found != keyOfDevice.end())
                            return found->second;

                return {};
            }

            /** The controller an envelope of a MIDI clip sends, or -1. */
            static int controllerOf (const Envelope& envelope)
            {
                if (envelope.target.what != Parameter::controller)
                    return -1;

                const auto number = osc::parseDouble (envelope.target.path).value_or (-1.0);
                return std::isfinite (number) && number >= 0.0 && number <= 127.0 ? static_cast<int> (number) : -1;
            }

            bool fedByClip (const Mapping& mapping) const
            {
                return ! mapping.note && midiFed.count ({ mapping.channel, mapping.number }) != 0;
            }

            /*  A CONTROLLER'S VALUE ON WHAT IT MOVES (namespace draft §121, BDW),
                provisional until the probe set measures it: a fader straight in
                decibels from the mapping's floor to 0 dB at 109 of 127 and on
                to its top at 127 - a control whose top is 0 dB, a send, straight
                from its floor to the top; a switch on at 64; anything else
                straight between the mapping's ends. In the parameter's own
                units: a gain for a fader or a send. */
            double controllerValue (double value, const Mapping& mapping) const
            {
                const auto x = std::clamp (value, 0.0, 127.0);

                switch (mapping.target.what)
                {
                    case Parameter::volume:
                    case Parameter::send:
                    {
                        const auto floorDb = decibels (mapping.rangeMin, laws);
                        const auto topDb = decibels (mapping.rangeMax, laws);
                        double db;

                        if (topDb <= 0.01)
                            db = floorDb + (topDb - floorDb) * x / 127.0;
                        else if (x <= 109.0)
                            db = floorDb + (0.0 - floorDb) * x / 109.0;
                        else
                            db = topDb * (x - 109.0) / 18.0;

                        return db <= laws.floorDb + 0.01 ? gainOfDb (laws.floorDb) : gainOfDb (db);
                    }

                    case Parameter::active:
                        return x >= 64.0 ? 1.0 : 0.0;

                    case Parameter::pan:
                    case Parameter::device:
                    case Parameter::modulation:
                    case Parameter::otherModulation:
                    case Parameter::controller:
                    case Parameter::unknown:
                        return mapping.rangeMin + (mapping.rangeMax - mapping.rangeMin) * x / 127.0;
                }

                return 0.0;
            }

            /*  A LIVE INPUT (namespace draft §121, BDU): a track listening with
                its monitoring In to an input of the interface. Its clips are
                carriers still (isCarrier), shaping what it hears. */
            static bool isLive (const Track& track)
            {
                return track.kind == Track::Kind::audio && track.monitoring == Track::Monitoring::in
                         && track.input.kind == Routing::Kind::external && track.input.channel >= 0;
            }

            const Mix* mixNamed (const std::string& key) const
            {
                for (const auto& mix : out.mixes)
                    if (mix.key == key)
                        return &mix;

                return nullptr;
            }

            /*  A TRACK WHOSE MONITORING IS IN keeps its own clips silent, whatever
                its input says - Lazzi's "6 track in" listens to None and is still
                fed, by track 6's output - so its clips are carriers. */
            static bool isCarrier (const Track& track)
            {
                return track.kind == Track::Kind::audio && track.monitoring == Track::Monitoring::in;
            }

            /*  A CLIP'S LOOP POINTS IN ITS BEATS (namespace draft §121, BDQ):
                Live stores an unwarped clip's as SECONDS of the file - the
                Sturbzep organ's end at 402.55 with its end marker at 912.46
                beats of the markers' 136 BPM, both the file's 402.55 s - and
                the markers' slope, the clip's own tempo, is what turns them
                into the beats its envelopes are drawn in. A warped clip's are
                beats already. */
            static double clipBeats (const Clip& clip, double loopValue)
            {
                if (clip.warped)
                    return loopValue;

                const auto perFileSecond = beatsPerSecond (clip);
                return perFileSecond > 0.0 ? loopValue * perFileSecond : loopValue;
            }

            /** The beat a clip starts playing from. */
            static double startBeatOf (const Clip& clip)
            {
                return clipBeats (clip, clip.loopOn ? clip.loopStart + clip.startRelative : clip.loopStart);
            }

            /*  WHETHER ONE TRACK FEEDS ANOTHER: its output is that track, or that
                track's input is it. */
            static bool feeds (const Track& source, const Track& into)
            {
                return (source.output.kind == Routing::Kind::track && source.output.trackId == into.id)
                         || (into.input.kind == Routing::Kind::track && into.input.trackId == source.id);
            }

            /*  WHETHER SOME CLIP OF THE SET MOVES A TRACK'S FADER, OR SWITCHES IT ON: its
                own, a carrier's, or a MIDI clip whose controller is mapped there
                (audit 2026-12-27, import-7) - the only way a group's is moved, a
                group holding no clips. */
            bool movedByAClip (const std::string& trackId, Parameter what, const std::string& notBy = {}) const
            {
                return std::any_of (set.tracks.begin(), set.tracks.end(), [&] (const Track& mover)
                {
                    return mover.id != notBy && std::any_of (mover.slots.begin(), mover.slots.end(), [&] (const auto& slot)
                    {
                        if (! slot.clip.has_value())
                            return false;

                        if (const auto* own = envelopeOn (*slot.clip, trackId, what); own != nullptr)
                            return what != Parameter::active || lastValue (*own) >= 0.5;

                        return mover.kind == Track::Kind::midi && mover.midiOut.channel > 0
                                 && std::any_of (slot.clip->envelopes.begin(), slot.clip->envelopes.end(), [&] (const Envelope& envelope)
                        {
                            const auto cc = controllerOf (envelope);

                            return cc >= 0 && std::any_of (set.mappings.begin(), set.mappings.end(), [&] (const Mapping& mapping)
                            {
                                return ! mapping.note && mapping.channel == mover.midiOut.channel && mapping.number == cc
                                         && mapping.target.trackId == trackId && mapping.target.what == what
                                         && (what != Parameter::active || controllerValue (lastValue (envelope), mapping) >= 0.5);
                            });
                        });
                    });
                });
            }

            /*  WHETHER A PATH THAT IS SILENT NOW IS SHUT ONLY BY FADERS SOME CLIP OF
                THE SET MOVES (B62): every term of it that is at the bottom is a
                track's volume, and there is a clip whose curve drives it. THE SOUND'S
                OWN TRACK AMONG THEM (proofread 2026-12-28, B6): a live input's by its
                own clips, which shape it and do not replace it - the ordinary way to
                open a microphone - and a file's by a MIDI clip's. */
            template <typename Sources>
            bool opensLater (const Path& path, const Sources& sources, const Track& own) const
            {
                auto any = false;

                for (std::size_t at = 0; at < path.terms.size() && at < sources.size(); ++at)
                {
                    const auto& term = path.terms[at];

                    if (sources[at].heldDb > laws.floorDb + 0.01 && sources[at].envelope == nullptr)
                        continue;

                    if (term.what != Parameter::volume)
                    {
                        if (sources[at].heldDb <= laws.floorDb + 0.01)
                            return false;

                        continue;
                    }

                    //  Its own clip's curve is not shut by where the fader stood.
                    if (term.trackId == own.id && sources[at].heldDb > laws.floorDb + 0.01)
                        continue;

                    if (! movedByAClip (term.trackId, Parameter::volume, term.trackId == own.id && ! isLive (own) ? own.id : std::string()))
                        return false;

                    any = true;
                }

                return any;
            }

            /** The sounding track a carrier shapes, or none. */
            const Track* sourceFor (const Track& carrier) const
            {
                for (const auto& track : set.tracks)
                    if (! isCarrier (track) && track.kind == Track::Kind::audio && feeds (track, carrier))
                        return &track;

                return nullptr;
            }

            static const Envelope* envelopeOn (const Clip& clip, const std::string& trackId, Parameter what,
                                               int send = -1)
            {
                for (const auto& envelope : clip.envelopes)
                    if (envelope.target.trackId == trackId && envelope.target.what == what
                          && ! envelope.target.relative && (send < 0 || envelope.target.sendIndex == send))
                        return &envelope;

                return nullptr;
            }

            /*  ONE TERM'S CURVE OVER THE SOUND: its own clip's envelope, or the
                envelope of the clip launched on that term's track in the same
                scene - shifted onto the sound's beats, both clips running from
                one GO at one tempo - or where its track's mixer stands. */
            struct Source
            {
                const Envelope* envelope = nullptr;
                double beatOffset = 0.0;    ///< added to the sound's beat to give the envelope's clip's

                double heldDb = 0.0;
                bool own = true;            ///< the sound's own clip's, or a held value: not another track's clip

                /*  And the beats of the room a beat of the sound lasts, from where it
                    started (audit 2026-12-27, import-8): an unwarped clip played an
                    octave down is on its own seconds, which last twice as long, and
                    another track's curve is not. */
                double beatScale = 1.0;
                double scaledFrom = 0.0;

                double onItsClip (double beat) const noexcept  { return scaledFrom + (beat - scaledFrom) * beatScale + beatOffset; }
                double onTheSound (double beat) const noexcept { return scaledFrom + (beat - beatOffset - scaledFrom) / beatScale; }
            };

            /*  A fade a sound's own launch made (a carrier's curve over a loop):
                `walkScenes` moves them into the step with the sound. */
            std::vector<FadeOut> shaped;

            Source sourceOf (const Term& term, const Clip& clip, const std::string& soundTrack, double soundStart,
                             const std::map<std::string, std::pair<const Clip*, double>>& launchedHere) const
            {
                Source source;
                const auto& held = state.held.at (term.trackId);
                const auto value = term.what == Parameter::volume ? held.volume
                                 : term.send >= 0 && static_cast<std::size_t> (term.send) < held.sends.size()
                                     ? held.sends[static_cast<std::size_t> (term.send)] : 0.0;
                source.heldDb = decibels (value, laws);

                if (term.trackId == soundTrack)
                {
                    source.envelope = envelopeOn (clip, term.trackId, term.what, term.send);
                    return source;
                }

                if (const auto found = launchedHere.find (term.trackId); found != launchedHere.end())
                {
                    source.envelope = envelopeOn (*found->second.first, term.trackId, term.what, term.send);
                    source.beatOffset = found->second.second - soundStart;
                    source.own = source.envelope == nullptr;

                    /*  And its beats are its own markers', whatever the tempo of the
                        room (proofread 2026-12-28): right by luck where they are one. */
                    if (! clip.warped)
                    {
                        const auto itsOwn = beatsPerSecond (clip);
                        const auto tempi = itsOwn > 0.0 && beatsPerRealSecond > 0.0 ? beatsPerRealSecond / itsOwn : 1.0;
                        source.scaledFrom = soundStart;
                        source.beatScale = tempi * std::pow (2.0, -(clip.pitchCoarse + clip.pitchFine / 100.0) / 12.0);
                    }
                }

                return source;
            }

            double valueOf (const Source& source, double beat) const
            {
                return source.envelope != nullptr ? envelopeDb (*source.envelope, source.onItsClip (beat), laws)
                                                  : source.heldDb;
            }

            /*  A PATH'S LEVEL: its terms' decibels summed - and silence when any
                one of them rests on the bottom of its fader, which in Live is
                minus infinity, not minus seventy. A send at the floor plus a
                fader a little up is no sound at all. */
            double sumDb (const std::vector<Source>& sources, double beat) const
            {
                double db = 0.0;

                for (const auto& source : sources)
                {
                    const auto value = valueOf (source, beat);

                    if (value <= laws.floorDb + 0.01)
                        return laws.floorDb;

                    db += value;
                }

                return db;
            }

            /*  THE BEATS A CURVE IS SAMPLED AT over a sound: every point of every
                envelope that shapes it, either side by a hair so a jump is a
                five-millisecond ramp rather than a lost step, and a grid where
                any of them moves. */
            std::vector<double> sampleBeats (const std::vector<Source>& sources, double from, double to,
                                             bool grid) const
            {
                std::vector<double> beats { from, to };
                const auto hair = 0.0025 * beatsPerRealSecond;

                for (const auto& source : sources)
                {
                    if (source.envelope == nullptr)
                        continue;

                    for (const auto& point : source.envelope->points)
                    {
                        const auto at = source.onTheSound (point.beats);

                        //  The ends too: a step at the clip's last beat stays a hair wide, not a slope up to it.
                        if (at >= from && at <= to)
                        {
                            beats.push_back (std::max (from, at - hair));
                            beats.push_back (at);
                            beats.push_back (std::min (to, at + hair));
                        }
                    }
                }

                if (grid)
                {
                    /*  BOUNDED: a loop end of a million years, or a step of nothing, is a
                        file that lies, and a grid with no end is an import that never
                        returns. At most `maxGrid` points, the step widened to fit; none
                        where the span or the step is not a number. */
                    constexpr double maxGrid = 100000.0;
                    auto step = laws.sampleSeconds * beatsPerRealSecond;

                    if (std::isfinite (from) && std::isfinite (to) && std::isfinite (step) && step > 0.0)
                    {
                        step = std::max (step, (to - from) / maxGrid);

                        for (auto at = from + step; at < to; at += step)
                            beats.push_back (at);
                    }
                }

                std::sort (beats.begin(), beats.end());
                beats.erase (std::unique (beats.begin(), beats.end(),
                                          [] (double a, double b) { return std::abs (a - b) < 1.0e-9; }),
                             beats.end());
                return beats;
            }

            /*  A CURVE OVER THE CLIP'S BEATS, moved onto the FILE's seconds by
                the clip's warp - nothing before the file's start, which a lane
                cannot name, the value there taken for it - and thinned. */
            std::vector<CurvePoint> onFile (const Clip& clip, const std::vector<std::pair<double, double>>& byBeat) const
            {
                std::vector<CurvePoint> points;

                //  A point at no second, or at no level, is no point (tests/fuzz).
                for (const auto& [beat, db] : byBeat)
                    if (const auto seconds = sampleSecondsAt (clip, beat, set.tempo); std::isfinite (seconds) && std::isfinite (db))
                        points.push_back ({ seconds, db });

                std::vector<CurvePoint> kept;

                for (std::size_t at = 0; at < points.size(); ++at)
                {
                    const auto& point = points[at];

                    if (point.seconds < 0.0)
                    {
                        /*  The point where the curve crosses the file's start. */
                        if (at + 1 < points.size() && points[at + 1].seconds > 0.0)
                        {
                            const auto& next = points[at + 1];
                            const auto fraction = -point.seconds / (next.seconds - point.seconds);
                            kept.push_back ({ 0.0, point.db + (next.db - point.db) * fraction });
                        }

                        continue;
                    }

                    if (! kept.empty() && point.seconds <= kept.back().seconds + 0.0005)
                        continue;

                    kept.push_back (point);
                }

                if (kept.empty() && ! points.empty())
                    kept.push_back ({ 0.0, points.back().db });

                return kept;
            }

            /*  A CURVE READY FOR A LANE: silence spelled as Go.dot spells it,
                then thinned. */
            std::vector<CurvePoint> finished (const std::vector<CurvePoint>& points) const
            {
                return thin (withSilence (points), laws.thinningDb);
            }

            static double clampDb (double db, double silenceDb)
            {
                return std::clamp (db, silenceDb, 12.0);
            }

            /*  SILENCE AS GO.DOT SPELLS IT: Live's bottom of the fader, where a
                curve rests on it, is -120 - a true nought - and a curve passing
                through it on a slope keeps the -70 it was joined at. */
            std::vector<CurvePoint> withSilence (std::vector<CurvePoint> points) const
            {
                const auto atFloor = [this] (double db) { return db <= laws.floorDb + 0.01; };
                std::vector<bool> floor;

                for (const auto& point : points)
                    floor.push_back (atFloor (point.db));

                for (std::size_t at = 0; at < points.size(); ++at)
                {
                    const auto before = at == 0 || floor[at - 1];
                    const auto after = at + 1 >= points.size() || floor[at + 1];

                    if (floor[at] && before && after)
                        points[at].db = laws.silenceDb;
                    else
                        points[at].db = clampDb (points[at].db, laws.silenceDb);
                }

                return points;
            }

            //==================================================================
            /*  A NEW SOUND: a clip launched on a track that plays its clips. */
            Sound soundFor (int sceneIndex, const Scene& scene, const Track& track, const Clip& clip,
                            const std::map<std::string, std::pair<const Clip*, double>>& launchedHere)
            {
                Sound sound;
                sound.key = "sound:" + scene.id + ":" + track.id;
                sound.scene = sceneIndex;
                sound.trackId = track.id;
                sound.trackName = track.name;
                sound.name = clip.name.empty() ? clip.file.name : clip.name;
                sound.file = clip.file;
                sound.colour = clip.colour;

                const auto note = [&] (Note::Kind kind, const std::string& text)
                {
                    out.notes.push_back ({ kind, sceneIndex, track.name, text });
                };

                //  --- Where in the file, and how fast ------------------------------
                const auto startBeat = startBeatOf (clip);
                const auto endBeat = clipBeats (clip, clip.loopEnd);
                const auto fileSeconds = clip.file.sampleRate > 0.0 && clip.file.frames > 0
                                           ? static_cast<double> (clip.file.frames) / clip.file.sampleRate : 0.0;

                const auto perFileSecond = beatsPerSecond (clip);

                if (clip.warped && perFileSecond > 0.0)
                {
                    const auto rate = beatsPerRealSecond / perFileSecond;
                    sound.beatsPerFileSecond = perFileSecond;

                    if (std::abs (rate - 1.0) > 0.001)
                    {
                        sound.rate = rate;
                        sound.timestretch = clip.warpMode != 3;
                        note (Note::Kind::info, "warped to play at " + osc::formatDouble (std::round (rate * 1000.0) / 1000.0)
                                                  + " of its speed, "
                                                  + (sound.timestretch ? "pitch held (timestretch)" : "pitch moved (varispeed)"));
                    }

                    if (! warpIsStraight (clip))
                        note (Note::Kind::approximated, "its warp map bends; one speed, the whole map's, is used");
                }
                else if (! clip.warped && std::any_of (clip.envelopes.begin(), clip.envelopes.end(), moves))
                {
                    note (Note::Kind::approximated, "the clip is not warped: its loop points are read as seconds of the "
                                                    "file and its envelopes in its own beats, which the probe set is to "
                                                    "confirm (BDQ)");
                }

                /*  WHAT THE CLIP MOVES THAT THE IMPORT DOES NOT READ, said once. */
                {
                    int unread = 0;

                    for (const auto& envelope : clip.envelopes)
                        if (moves (envelope)
                              && (envelope.target.what == Parameter::unknown || envelope.target.what == Parameter::otherModulation
                                    || (envelope.target.what == Parameter::pan && envelope.target.trackId != track.id)
                                    || (envelope.target.relative && envelope.target.what != Parameter::modulation)))
                            ++unread;

                    /*  Its own track's pan is read since 152 (BLA): into its sends' pan lanes. */
                    if (unread > 0)
                        note (Note::Kind::dropped, std::to_string (unread) + " envelope(s) on the clip move something "
                                                   "the import does not read - another track's pan, a modulation other "
                                                   "than the volume's, or a parameter the set does not name");
                }

                const auto transposed = clip.pitchCoarse != 0 || std::abs (clip.pitchFine) > 0.01;

                /*  NOT WARPED, LIVE TRANSPOSES BY SPEED (audit 2026-12-26, B144),
                    which is what varispeed does here. */
                if (transposed && ! clip.warped)
                {
                    sound.rate = std::pow (2.0, (clip.pitchCoarse + clip.pitchFine / 100.0) / 12.0);
                    sound.timestretch = false;
                    note (Note::Kind::info, "transposed " + osc::formatDouble (std::round ((clip.pitchCoarse + clip.pitchFine / 100.0)
                                                                                              * 100.0) / 100.0)
                                              + " semitones in Live without warping: played at "
                                              + osc::formatDouble (std::round (sound.rate * 1000.0) / 1000.0)
                                              + " of its speed, pitch moved (varispeed)");
                }
                else if (transposed)
                    note (Note::Kind::dropped, "transposed " + std::to_string (clip.pitchCoarse) + " semitones in Live; "
                                               "Go.dot moves pitch only with speed, so it plays untransposed");

                /*  WHERE IT STARTS ON THE BEAT GRID (namespace draft §121, BDZ):
                    Live's launch quantisation, the set's for a clip at Global -
                    0 Global, 1 None, 2 eight bars, 3 four, 4 two, 5 one bar, 6 a
                    half, 8 a quarter, the rest finer or triplets, which the probe
                    set is to confirm. A quarter is a beat; a half and the finer
                    ones become a beat, said. */
                {
                    const auto global = clip.quantisation == 0;
                    const auto index = global ? set.globalQuantisation + 1 : clip.quantisation;   // onto the clip's scale

                    static const std::map<int, const char*> words { { 2, "8bars" }, { 3, "4bars" }, { 4, "2bars" }, { 5, "bar" },
                                                                    { 8, "beat" } };

                    if (const auto found = words.find (index); found != words.end())
                    {
                        sound.quantise = found->second;
                    }
                    else if (index >= 6)
                    {
                        sound.quantise = "beat";
                        note (Note::Kind::approximated, "launched in Live on a division finer than a beat, or a triplet "
                                                        "(quantisation " + std::to_string (index) + "): it starts on the "
                                                        "next beat");
                    }

                    if (! sound.quantise.empty())
                        note (Note::Kind::info, std::string ("starts on the grid's next ") + sound.quantise
                                                + (global ? " (the set's launch quantisation)" : " (the clip's)")
                                                + ", as it does in Live (BDZ)");
                }

                const auto fileStart = sampleSecondsAt (clip, startBeat, set.tempo);
                const auto fileEnd = sampleSecondsAt (clip, endBeat, set.tempo);

                sound.preWait = fileStart < 0.0 ? -fileStart / sound.rate : 0.0;
                sound.in = std::max (0.0, fileStart);
                sound.out = fileSeconds > 0.0 ? std::min (fileEnd, fileSeconds) : fileEnd;

                if (clip.loopOn)
                {
                    sound.loops = true;
                    sound.loopIn = std::max (0.0, sampleSecondsAt (clip, clipBeats (clip, clip.loopStart), set.tempo));
                    sound.loopOut = sound.out;

                    /*  A LOOP DRAWN PAST ITS FILE plays silence to its end in Live
                        (audit 2026-12-26, B66), and there is no looping silence
                        here: it comes round sooner, and is said to. */
                    if (fileSeconds > 0.0 && fileEnd > fileSeconds + 0.005)
                    {
                        const auto seconds = [] (double value) { return osc::formatDouble (std::round (value * 1000.0) / 1000.0); };
                        note (Note::Kind::approximated, "its loop goes on " + seconds (fileEnd - fileSeconds)
                                                        + " s past the end of its file, silent in Live: here it is "
                                                        + seconds (sound.loopOut - sound.loopIn) + " s long and not "
                                                        + seconds (fileEnd - std::max (0.0, sound.loopIn))
                                                        + ", so it comes round sooner - add the silence to the file for the same rhythm");
                    }
                }

                if (sound.preWait > 0.0)
                    note (Note::Kind::info, "starts " + osc::formatDouble (std::round (sound.preWait * 100.0) / 100.0)
                                              + " s before its file does: a pre-wait of silence");

                //  --- Where it goes ------------------------------------------------
                std::vector<Path> every;
                graph.paths (track.id, {}, every, 0);

                const auto from = std::min (startBeat, clip.loopOn ? clipBeats (clip, clip.loopStart) : startBeat);
                const auto to = std::max (endBeat, from + 1.0e-3);

                /*  ONLY THE PATHS EVER HEARD COUNT. A send that stays at the bottom
                    of its fader carries nothing, and leaving it in would keep a
                    fader every heard path shares off the level - Lazzi's sources
                    send nowhere themselves and are heard through their "track in".
                    The sum of curves straight in decibels is loudest at one of its
                    points, so the points are where it is asked. */
                std::vector<Path> routes;

                /*  AND NOT THROUGH WHAT IS SWITCHED OFF (audit 2026-12-26, B65): a
                    group, a bus or a return whose activator is off, unless a clip
                    of this very scene switches it on. Only the sound's own
                    track's was looked at, and what Live kept silent played. */
                std::string switchedOff;

                const auto isOff = [&] (const std::string& id)
                {
                    const auto held = state.held.find (id);

                    if (held == state.held.end() || held->second.active)
                        return false;

                    if (const auto found = launchedHere.find (id); found != launchedHere.end())
                        if (const auto* turned = envelopeOn (*found->second.first, id, Parameter::active);
                              turned != nullptr && ! turned->points.empty() && lastValue (*turned) >= 0.5)
                            return false;

                    return true;
                };

                const auto offOn = [&] (const Path& path) -> std::string
                {
                    for (const auto& term : path.terms)
                        if (term.trackId != track.id && isOff (term.trackId))
                            return term.trackId;

                    if (path.mix.rfind ("return:", 0) == 0)
                        if (const auto at = static_cast<std::size_t> (std::atoi (path.mix.c_str() + 7));
                              at < set.returns.size() && isOff (set.returns[at].id))
                            return set.returns[at].id;

                    return {};
                };

                std::vector<const Path*> closed;    // silent now, by faders a later clip moves
                auto offUntilLater = false;         // or by a switch a later clip turns on
                std::vector<std::pair<std::string, std::string>> leftOut;   // what is off on its way, and its name

                for (const auto& path : every)
                {
                    auto heard = false;
                    std::vector<Source> sources;

                    for (const auto& term : path.terms)
                        sources.push_back (sourceOf (term, clip, track.id, startBeat, launchedHere));

                    for (const auto beat : sampleBeats (sources, from, to, laws.volume != Laws::Volume::straightInDb))
                        if (sumDb (sources, beat) > laws.floorDb + 0.01)
                        {
                            heard = true;
                            break;
                        }

                    if (const auto off = offOn (path); ! off.empty())
                    {
                        /*  SWITCHED ON BY A CLIP OF A LATER SCENE (audit 2026-12-27,
                            import-7), its own or a MIDI one's: kept, silent, as a
                            way a later clip's fader opens is. A return switched on
                            is a mix, which nothing here moves. */
                        const auto opens = path.mix.rfind ("return:", 0) != 0 || std::any_of (path.terms.begin(), path.terms.end(),
                                                                                              [&off] (const Term& term) { return term.trackId == off; });

                        if ((heard || opensLater (path, sources, track)) && opens && movedByAClip (off, Parameter::active))
                        {
                            closed.push_back (&path);
                            offUntilLater = true;
                            continue;
                        }

                        if (heard)
                            leftOut.push_back ({ off, nameOf (off) });

                        switchedOff = nameOf (off);
                        continue;
                    }

                    if (heard)
                        routes.push_back (path);

                    /*  SHUT NOW BY A FADER A CLIP OPENS SOMEWHERE IN THE SET
                        (audit 2026-12-26, B61, B62): kept, its way there silent,
                        for the scene that brings it up to have something to
                        bring up. A send at the bottom is no such way. */
                    if (! heard && opensLater (path, sources, track))
                        closed.push_back (&path);
                }

                if (routes.empty() && ! switchedOff.empty() && closed.empty())
                    note (Note::Kind::dropped, "its way out goes through \"" + switchedOff + "\", which is switched off in Live: "
                                               "imported with no send, silent");

                /*  AND WHERE IT IS STILL HEARD SOME OTHER WAY, what was left out is
                    said all the same (audit 2026-12-27, import-9): once for each
                    group, bus or return that is off, as every sound of a set may
                    go to one reverb. */
                else
                    for (const auto& [id, name] : leftOut)
                        if (state.offSaid.insert (id).second)
                            out.notes.push_back ({ Note::Kind::dropped, -1, name, "is switched off in Live: what is sent there is "
                                                   "not imported, \"" + sound.name + "\"'s the first" });

                const auto heardRoutes = routes.size();
                std::set<std::string> silentWays;

                for (const auto* path : closed)
                    if (std::none_of (routes.begin(), routes.end(), [path] (const Path& heard) { return heard.mix == path->mix; }))
                    {
                        silentWays.insert (path->mix);
                        routes.push_back (*path);
                    }

                /*  WHAT EVERY HEARD PATH SHARES goes on the level; the rest on the
                    sends. */
                std::vector<Term> common;

                if (! routes.empty())
                {
                    for (const auto& term : routes.front().terms)
                    {
                        const auto everywhere = std::all_of (routes.begin(), routes.end(), [&term] (const Path& path)
                        {
                            return std::find (path.terms.begin(), path.terms.end(), term) != path.terms.end();
                        });

                        if (everywhere && term.what == Parameter::volume)
                            common.push_back (term);
                    }
                }

                //  --- The level: the clip's gain, its modulation, the shared faders --
                /*  A LOOP HEARS ITS CARRIER ONCE (2026-12-04). A lane is on the
                    FILE's seconds and plays again with every pass of a range that
                    loops, which is right for the clip's own envelopes - Live
                    loops those with it - and wrong for another track's clip,
                    which runs on past the loop and never comes back: a drone
                    faded in over ten seconds by its carrier faded in again from
                    silence at every pass. So while this clip loops, a shared
                    fader another track's clip moves is left out of the lane and
                    becomes a fade, fired with the sound, on the room's clock. */
                std::vector<Term> carried;
                std::vector<Source> levelSources, carriedSources;

                for (const auto& term : common)
                {
                    auto source = sourceOf (term, clip, track.id, startBeat, launchedHere);

                    if (clip.loopOn && ! source.own && moves (*source.envelope))
                    {
                        carried.push_back (term);
                        source.beatScale = 1.0;         // its fade is on the room's clock already
                        carriedSources.push_back (source);
                    }
                    else
                    {
                        levelSources.push_back (source);
                    }
                }

                Source modulation;
                for (const auto& envelope : clip.envelopes)
                    if (envelope.target.what == Parameter::modulation && envelope.target.trackId == track.id)
                        modulation.envelope = &envelope;

                std::vector<Source> shaping = levelSources;

                if (modulation.envelope != nullptr)
                    shaping.push_back (modulation);

                const auto bends = modulation.envelope != nullptr && moves (*modulation.envelope);
                std::vector<std::pair<double, double>> levelByBeat;

                for (const auto beat : sampleBeats (shaping, from, to, bends || laws.volume != Laws::Volume::straightInDb))
                {
                    auto db = sumDb (levelSources, beat);

                    if (modulation.envelope != nullptr && db > laws.floorDb + 0.01)
                    {
                        const auto modulated = envelopeDb (*modulation.envelope, beat, laws);
                        db = modulated <= laws.silenceDb + 0.01 ? laws.silenceDb : db + modulated;
                    }

                    levelByBeat.emplace_back (beat, db);
                }

                const auto gainDb = decibels (clip.gain, laws);
                auto levelLane = finished (onFile (clip, levelByBeat));

                if (flat (levelLane))
                {
                    sound.levelDb = clampDb (gainDb + (levelLane.empty() ? 0.0 : levelLane.front().db), laws.silenceDb);
                }
                else
                {
                    sound.levelDb = clampDb (gainDb, laws.silenceDb);
                    sound.levelLane = std::move (levelLane);
                }

                /*  WHAT ITS LEVEL STANDS ON, for the clips that move it later:
                    a level that holds still is those faders where they stand; a
                    lane is them where its last point leaves them. */
                {
                    State::Standing stand;
                    stand.common = common;
                    stand.baseDb = sound.levelDb;
                    stand.sumDb = sumDb (levelSources, sound.levelLane.empty() ? from : to);

                    if (stand.sumDb <= laws.floorDb + 0.01)
                    {
                        /*  Launched under a fader at the bottom: silent, and the
                            level a fade lifts it to is the clip's gain and the
                            faders, with nothing to take off. */
                        stand.buried = ! sound.levelLane.empty();
                        stand.baseDb = gainDb;
                        stand.sumDb = 0.0;
                    }

                    if (! carried.empty())
                    {
                        /*  The carrier's curve, from the GO to its last point
                            that moves anything, over what the lane and the
                            level already say. */
                        const auto base = sound.levelDb;
                        double spanBeats = 0.0;
                        std::string named;

                        for (std::size_t at = 0; at < carried.size(); ++at)
                        {
                            const auto& launched = launchedHere.at (carried[at].trackId);
                            const auto end = clipBeats (*launched.first, launched.first->loopEnd);

                            /*  To the point it arrives at where it stays: a tail
                                of points at one value is not part of the move. */
                            const auto& curve = carriedSources[at].envelope->points;
                            auto arrives = curve.size();

                            while (arrives > 1 && same (curve[arrives - 2].value, curve.back().value, 1.0e-7))
                                --arrives;

                            for (std::size_t index = 0; index < arrives; ++index)
                                if (curve[index].beats > launched.second && curve[index].beats <= end)
                                    spanBeats = std::max (spanBeats, curve[index].beats - launched.second);

                            if (named.empty())
                                named = (launched.first->name.empty() ? std::string ("Fade") : launched.first->name)
                                          + " - " + nameOf (carried[at].trackId);
                        }

                        FadeOut fade;
                        fade.key = "fade:" + scene.id + ":" + track.id + ":in";
                        fade.scene = sceneIndex;
                        fade.target = sound.key;
                        fade.name = named;
                        fade.duration = std::max (spanBeats / beatsPerRealSecond, laws.sampleSeconds);

                        std::vector<CurvePoint> points;

                        for (const auto beat : sampleBeats (carriedSources, startBeat, startBeat + std::max (spanBeats, 1.0e-3),
                                                            laws.volume != Laws::Volume::straightInDb))
                        {
                            const auto db = sumDb (carriedSources, beat);
                            points.push_back ({ std::clamp ((beat - startBeat) / beatsPerRealSecond / fade.duration, 0.0, 1.0),
                                                db <= laws.floorDb + 0.01 ? laws.floorDb : base + db });
                        }

                        points = thin (withSilence (points), laws.thinningDb);

                        fromNoughtToOne (points);

                        if (! points.empty())
                        {
                            sound.levelDb = clampDb (points.front().db, laws.silenceDb);
                            fade.levelDb = clampDb (points.back().db, laws.silenceDb);
                        }

                        fade.points = std::move (points);
                        state.fadedLevel[sound.key] = fade.levelDb;
                        shaped.push_back (std::move (fade));

                        stand.common = carried;
                        stand.baseDb = base;
                        stand.sumDb = 0.0;
                        stand.buried = false;

                        note (Note::Kind::info, "it loops, and \"" + nameOf (carried.front().trackId) + "\" shapes its level "
                                                "over the first of the loop: that curve is a fade fired with it, on the "
                                                "room's clock, where a lane would play it again at every pass");
                    }

                    /*  Off until a later clip turns it on, and no other way: silent,
                        and the level it has then kept for the fade that brings it. */
                    state.waitingLevel.erase (sound.key);

                    if (heardRoutes == 0 && offUntilLater && sound.levelDb > laws.silenceDb)
                    {
                        state.waitingLevel[sound.key] = sound.levelDb;
                        sound.levelDb = laws.silenceDb;
                    }

                    state.standing[sound.key] = std::move (stand);
                    state.onLevel[sound.key] = common;
                    state.fadedSends.erase (sound.key);

                    if (carried.empty())
                        state.fadedLevel.erase (sound.key);
                }

                //  --- The sends: what reaches each mix, past the shared faders -----
                std::map<std::string, std::vector<const Path*>> byMix;

                for (const auto& path : routes)
                    byMix[path.mix].push_back (&path);

                for (const auto& [mixKey, mixPaths] : byMix)
                {
                    const auto* mix = mixNamed (mixKey);

                    if (mix == nullptr || (mix->pair < 0 && ! mix->aux))
                        continue;

                    /*  Each path's own terms, the shared ones taken off. */
                    std::vector<std::vector<Source>> pathSources;
                    std::vector<Source> everySource;
                    bool anyMoving = false;

                    for (const auto* path : mixPaths)
                    {
                        std::vector<Source> sources;

                        for (const auto& term : path->terms)
                        {
                            if (std::find (common.begin(), common.end(), term) != common.end())
                                continue;

                            sources.push_back (sourceOf (term, clip, track.id, startBeat, launchedHere));

                            if (sources.back().envelope != nullptr && moves (*sources.back().envelope))
                                anyMoving = true;
                        }

                        everySource.insert (everySource.end(), sources.begin(), sources.end());
                        pathSources.push_back (std::move (sources));
                    }

                    /*  TWO PATHS INTO ONE MIX SUM AS GAINS, sampled on the grid. */
                    const auto summing = pathSources.size() > 1;
                    std::vector<std::pair<double, double>> sendByBeat;

                    for (const auto beat : sampleBeats (everySource, from, to,
                                                        anyMoving && (summing || laws.volume != Laws::Volume::straightInDb)))
                    {
                        double gain = 0.0;

                        /*  AN AUX'S FADER IS ITS OWN LEVEL (§93), not folded in - and
                            a path that reaches the mix's channels straight from its
                            track never crossed the mix's fader. */
                        for (std::size_t at = 0; at < pathSources.size(); ++at)
                            if (const auto db = sumDb (pathSources[at], beat); db > laws.floorDb + 0.01)
                                gain += gainOfDb (db + (mix->aux || mixPaths[at]->straight ? 0.0 : mix->levelDb));

                        sendByBeat.emplace_back (beat, gain > 0.0 ? decibels (gain, laws) : laws.floorDb);
                    }

                    auto lane = onFile (clip, sendByBeat);

                    if (silentThroughout (lane, laws) || (silentWays.count (mixKey) != 0 && offUntilLater && heardRoutes > 0))
                    {
                        //  Shut until a later scene opens it (B62): there, and silent.
                        if (silentWays.count (mixKey) != 0 && ! mix->direct)
                        {
                            SendOut waits;
                            waits.mix = mixKey;
                            waits.on = true;
                            waits.levelDb = laws.silenceDb;
                            sound.sends.push_back (std::move (waits));
                        }

                        continue;
                    }

                    /*  ITS DIRECT OUT (BDS): named on the cue, at the cue's
                        level - a path's own terms beyond the shared faders have
                        nowhere to go there. */
                    if (mix->direct)
                    {
                        sound.directOut = mixKey;

                        if (! flat (finished (lane)) || std::abs (lane.front().db) > 0.05)
                            note (Note::Kind::approximated, "its own output to the interface carries "
                                                            + osc::formatDouble (std::round (lane.front().db * 10.0) / 10.0)
                                                            + " dB beside the cue's level, which a direct out cannot: "
                                                              "it plays there at the cue's level");
                        continue;
                    }

                    if (summing)
                    {
                        int heard = 0;

                        for (const auto& sources : pathSources)
                        {
                            const auto loud = std::any_of (sendByBeat.begin(), sendByBeat.end(), [&] (const auto& point)
                            {
                                return sumDb (sources, point.first) > laws.floorDb + 0.01;
                            });

                            heard += loud ? 1 : 0;
                        }

                        if (heard > 1)
                            note (Note::Kind::info, "reaches \"" + mix->name + "\" by " + std::to_string (heard)
                                                      + " paths at once, summed into one send");
                    }

                    SendOut send;
                    send.mix = mixKey;
                    send.on = true;

                    for (const auto* path : mixPaths)
                        if (path->pan.has_value())
                            send.pan = path->pan;

                    lane = finished (lane);

                    if (flat (lane))
                    {
                        send.levelDb = clampDb (lane.front().db, laws.silenceDb);
                    }
                    else
                    {
                        send.lane = std::move (lane);

                        /*  A SEND ANOTHER TRACK'S CLIP MOVES, OVER A LOOP: the level
                            has its fade for that; a send's curve is still a lane,
                            and said to be - it was said only when the carrier ran
                            past the first pass, and for every clip launched in the
                            scene, on the sound's way or not. */
                        if (clip.loopOn && std::any_of (everySource.begin(), everySource.end(), [] (const Source& source)
                                                        { return ! source.own && moves (*source.envelope); }))
                            note (Note::Kind::approximated, "its send to \"" + mix->name + "\" is moved by another track's "
                                                            "clip while it loops: a send lane is on the file's seconds, so "
                                                            "every pass of the loop hears that move again");
                    }

                    sound.sends.push_back (std::move (send));
                }

                if (sound.sends.empty() && sound.directOut.empty())
                    note (Note::Kind::dropped, "\"" + sound.name + "\" reaches no output of the interface: imported "
                                               "with no send, silent");

                /*  A TRACK A SIDECHAIN LISTENS TO (§141, BIC) feeds the key aux
                    made for it, at the sidechain's gain. Live takes Pre or Post
                    FX before the track's fader, and a Go.dot send follows the
                    cue's level, so that level is taken back off; Post Mixer
                    follows it, as the send does. */
                if (const auto source = keySourceOf.find (track.id); source != keySourceOf.end())
                {
                    SendOut send;
                    send.mix = source->second.mix;
                    send.on = true;
                    const auto beforeFader = source->second.tap != "PostMixerOut";
                    send.levelDb = clampDb (source->second.volumeDb + (beforeFader ? gainDb - sound.levelDb : 0.0),
                                            laws.silenceDb);
                    sound.sends.push_back (std::move (send));
                }

                //  --- Its devices, and the ones on its path ------------------------
                /*  OF THE WAYS IT IS HEARD BY (audit 2026-12-27, import-4): the cue
                    has one EQ and one stage for all its sends, and a bus still shut
                    gave its low-pass to the dry sound from the first GO. Of a way a
                    later scene opens only where there is no other. */
                std::vector<const Track*> along { &track };
                const auto counted = heardRoutes > 0 ? heardRoutes : routes.size();

                for (std::size_t route = 0; route < counted; ++route)
                    for (const auto& term : routes[route].terms)
                        if (const auto* crossed = graph.track (term.trackId);
                              crossed != nullptr && std::find (along.begin(), along.end(), crossed) == along.end())
                            along.push_back (crossed);

                for (std::size_t route = counted; route < routes.size(); ++route)
                    for (const auto& term : routes[route].terms)
                        if (const auto* shut = graph.track (term.trackId);
                              shut != nullptr && std::find (along.begin(), along.end(), shut) == along.end()
                                && std::any_of (shut->devices.begin(), shut->devices.end(), [] (const Device& device)
                                                { return device.on && device.kind != "StereoGain"; }))
                            note (Note::Kind::dropped, "\"" + shut->name + "\" is shut as this starts and a later scene opens "
                                                       "it: its EQ and its devices are not on the cue, which is heard another "
                                                       "way first and has one of each for all its sends");

                for (const auto* crossed : along)
                {
                    for (std::size_t at = 0; at < crossed->devices.size(); ++at)
                    {
                        const auto& device = crossed->devices[at];

                        /*  ONE SWITCHED OFF IS NOT THE EQ THAT WAS HEARD (audit
                            2026-12-26, B145): the first was taken whatever it
                            said, and the one playing behind it left out. */
                        if (device.kind == "Eq8")
                        {
                            if (device.on || deviceSwitchedOn (clip, launchedHere, *crossed, static_cast<int> (at)))
                                sound.eqs.push_back (&device);

                            continue;
                        }

                        const auto switched = deviceSwitchedOn (clip, launchedHere, *crossed, static_cast<int> (at));

                        /*  A MAX FOR LIVE DEVICE ON ITS WAY (namespace draft §163; the
                            author, 2026-12-04: "we can't copy all the Max4Live devices
                            there exists one by one. In the case there are some M4L
                            devices we would let the user know it wasn't imported and
                            they should check out the cues"). Said once for the set
                            (BEA), and on every cue that played through it: in the
                            cue's own notes, the cue flagged - and not a line a cue
                            in the report, which a set with one on each of eight
                            tracks would fill. */
                        if (device.kind.rfind ("MxDevice", 0) == 0)
                        {
                            if (device.on || switched)
                            {
                                sound.effects.push_back (shownName (device) + ", a Max for Live device, on \"" + crossed->name
                                                         + "\" (check this cue: what it did to the sound is not here)");
                                note (Note::Kind::dropped, "a Max for Live device on its way is not imported");
                                out.notes.back().told = true;
                                out.notes.back().quiet = true;
                                ++maxDeviceCues[&device];
                            }

                            continue;
                        }

                        const auto named = shownName (device) + " on \"" + crossed->name + "\"";

                        /*  LIVE'S OWN DYNAMICS ARE THE CUE'S STAGE (namespace draft
                            §141, BIC): the first compressor and the first gate on
                            its path; a second of either is said and left. */
                        if (isLiveCompressor (device.kind) || isLiveGate (device.kind))
                        {
                            if (! device.on && ! switched)
                                continue;

                            auto& slot = isLiveGate (device.kind) ? sound.dyn.gate : sound.dyn.compressor;

                            if (slot == nullptr)
                                slot = &device;
                            else
                                note (Note::Kind::approximated, named + " is a second "
                                                                + (isLiveGate (device.kind) ? "gate" : "compressor")
                                                                + " on its path: the cue's stage has one, the first is "
                                                                  "carried and this one is not");

                            continue;
                        }

                        if (device.on || switched)
                        {
                            sound.effects.push_back (named + (device.on ? "" : ", switched on by the clip"));
                            note (Note::Kind::dropped, named + " is a Live device Go.dot has no equivalent for: "
                                                       "the sound plays without it");
                            out.notes.back().told = true;   // its cue's notes say it already (QM): flagged, not repeated (§157)
                        }
                    }
                }

                sound.dyn.key = keyOf (sound.dyn);

                if (! sound.eqs.empty() && sound.eqs.size() > 1)
                    note (Note::Kind::approximated, std::to_string (sound.eqs.size()) + " EQ Eights on its path; "
                                                    "the first is the cue's EQ, the others are reported");

                /*  ITS PAN RIDES INTO ITS SENDS (namespace draft §113, BCG): a
                    pan on a mono file, a balance on a stereo one - which the
                    build decides, knowing the file. Approximated rather than
                    exact: Live's pan is constant-power, 3 dB down at the
                    centre, and Go.dot's is full there. */
                sound.pan = std::abs (track.pan) > 0.005 ? std::clamp (track.pan, -1.0, 1.0) : 0.0;

                /*  AND WHERE ITS CLIP MOVES THAT PAN (namespace draft 152, BLA): the
                    envelope sampled over the file as the volume's is, thinned to a
                    quarter of a detent. A curve that holds still is that pan, and no
                    lane; one that moves is the lane whole, on a send left at the
                    centre - an offset on a written pan could not reach the far side
                    from it, and the envelope is where Live's pan is anyway. */
                if (const auto* panEnvelope = envelopeOn (clip, track.id, Parameter::pan);
                    panEnvelope != nullptr && moves (*panEnvelope))
                {
                    Source source;
                    source.envelope = panEnvelope;

                    std::vector<std::pair<double, double>> panByBeat;

                    for (const auto beat : sampleBeats ({ source }, from, to, false))
                        panByBeat.emplace_back (beat, std::clamp (envelopeValue (*panEnvelope, beat), -1.0, 1.0));

                    auto lean = thin (onFile (clip, panByBeat), 0.005);

                    if (flat (lean, 0.005))
                    {
                        sound.pan = lean.empty() ? sound.pan : std::clamp (lean.front().db, -1.0, 1.0);
                    }
                    else
                    {
                        sound.pan = 0.0;
                        sound.panLane = std::move (lean);
                        note (Note::Kind::approximated, "its pan moves in Live: its sends carry the curve as a pan lane, "
                                                        "full at the centre where Live's is 3 dB down");
                    }
                }

                /*  AND WHERE IT MOVES ITS OWN EQ EIGHT OR DYNAMICS (namespace draft
                    154, BLL): an envelope on one of the devices the cue's EQ or
                    Dynamics is made from, on its own track, its breakpoints moved
                    onto the file's seconds; the build says which row each became.
                    Another device's - one Go.dot does not carry, or a group's -
                    is left to the notes it already has. */
                for (const auto& envelope : clip.envelopes)
                {
                    if (envelope.target.trackId != track.id || envelope.target.what != Parameter::device
                          || envelope.switches || ! moves (envelope))
                        continue;

                    const auto index = static_cast<std::size_t> (envelope.target.deviceIndex);

                    if (envelope.target.deviceIndex < 0 || index >= track.devices.size())
                        continue;

                    const auto* device = &track.devices[index];
                    const auto onTheCue = (! sound.eqs.empty() && sound.eqs.front() == device)
                                            || sound.dyn.compressor == device || sound.dyn.gate == device;

                    if (! onTheCue)
                        continue;

                    Source source;
                    source.envelope = &envelope;

                    std::vector<std::pair<double, double>> byBeat;

                    for (const auto beat : sampleBeats ({ source }, from, to, false))
                        byBeat.emplace_back (beat, envelopeValue (envelope, beat));

                    auto points = onFile (clip, byBeat);
                    const auto still = std::all_of (points.begin(), points.end(), [&points] (const CurvePoint& point)
                    {
                        return std::abs (point.db - points.front().db) <= 1.0e-9 * std::max (1.0, std::abs (point.db));
                    });

                    if (points.size() >= 2 && ! still)
                        sound.deviceCurves.push_back ({ device, envelope.target.path, std::move (points) });
                }

                /*  WHAT IS LEFT OUT AND WAS PROMISED TO BE SAID (audit 2026-12-26,
                    B146): a clip's follow action and groove, and a pan on
                    anything the sound goes through after its own track. */
                if (clip.followAction)
                    note (Note::Kind::dropped, "the clip has a follow action, which is not imported: what followed it in Live "
                                               "waits for a GO here");

                if (clip.groove)
                    note (Note::Kind::dropped, "the clip has a groove, which is not imported: it plays straight");

                {
                    std::set<std::string> leaning;
                    const auto leans = [&leaning] (const Track* one)
                    {
                        if (one != nullptr && std::abs (one->pan) > 0.01)
                            leaning.insert ("\"" + one->name + "\" (" + osc::formatDouble (std::round (one->pan * 100.0) / 100.0) + ")");
                    };

                    for (const auto& path : routes)
                    {
                        for (const auto& term : path.terms)
                            if (term.trackId != track.id)
                                leans (graph.track (term.trackId));

                        if (path.mix.rfind ("return:", 0) == 0)
                        {
                            if (const auto at = static_cast<std::size_t> (std::atoi (path.mix.c_str() + 7)); at < set.returns.size())
                                leans (&set.returns[at]);
                        }
                        else if (path.mix == "master" && set.master.has_value())
                        {
                            leans (&*set.master);
                        }
                    }

                    for (const auto& one : leaning)
                        note (Note::Kind::dropped, "it goes through " + one + ", panned in Live: that pan is not imported");
                }

                if (std::abs (track.pan) > 0.01)
                    note (Note::Kind::approximated, "panned " + osc::formatDouble (std::round (track.pan * 100.0) / 100.0)
                                                    + " in Live: its sends carry it as a pan (a mono file) or a balance "
                                                      "(a stereo one), full at the centre where Live's is 3 dB down");

                return sound;
            }

            std::string nameOf (const std::string& trackId) const
            {
                const auto* found = graph.track (trackId);
                return found != nullptr ? found->name : trackId;
            }

            //==================================================================
            /*  A LIVE INPUT FIRED (BDU): a sound with no file, read from where
                the track's mixer stands - a clip launched with it shaping it as
                a carrier's would, though a mic cue has no file to draw a lane
                over, so a curve is taken at its first value and said. */
            Sound liveFor (int sceneIndex, const Scene& scene, const Track& track, const Clip* clip,
                           const std::map<std::string, std::pair<const Clip*, double>>& launchedHere)
            {
                Clip silent;
                silent.name = track.name;
                silent.loopEnd = 1.0;

                auto sound = soundFor (sceneIndex, scene, track, clip != nullptr ? *clip : silent, launchedHere);

                /*  A mic has no loop for a carrier to be a fade over, and its
                    level is settled below. */
                /*  BUT ON WHAT IT STANDS (proofread 2026-12-28, B6): from a fader at
                    the bottom there is nothing to take a difference from. */
                const auto stood = state.standing.find (sound.key);

                if (stood != state.standing.end() && shaped.empty())
                {
                    //  No lane here to hold where its curve ends: the level is the gain and the faders, wherever they are.
                    if (! sound.levelLane.empty())
                        stood->second.baseDb += stood->second.sumDb;

                    stood->second.buried = false;
                    state.standing["live:" + track.id] = stood->second;
                }

                state.standing.erase (sound.key);
                shaped.clear();
                state.onLevel["live:" + track.id] = state.onLevel[sound.key];
                state.onLevel.erase (sound.key);

                if (const auto waits = state.waitingLevel.find (sound.key); waits != state.waitingLevel.end())
                {
                    state.waitingLevel["live:" + track.id] = waits->second;
                    state.waitingLevel.erase (sound.key);
                }

                sound.key = "live:" + track.id;
                sound.name = track.name;
                sound.live = true;
                sound.inputChannel = track.input.channel;
                sound.inputStereo = track.input.stereo;
                sound.file = {};
                sound.preWait = sound.in = sound.out = 0.0;
                sound.loops = false;
                sound.rate = 1.0;
                sound.timestretch = false;
                sound.beatsPerFileSecond = 0.0;

                bool flattened = false;

                if (! sound.levelLane.empty())
                {
                    sound.levelDb = clampDb (sound.levelDb + sound.levelLane.front().db, laws.silenceDb);
                    sound.levelLane.clear();
                    flattened = true;
                }

                for (auto& send : sound.sends)
                    if (! send.lane.empty())
                    {
                        send.levelDb = clampDb (send.lane.front().db, laws.silenceDb);
                        send.lane.clear();
                        flattened = true;
                    }

                if (flattened)
                    out.notes.push_back ({ Note::Kind::approximated, sceneIndex, track.name, "the clip launched with the "
                                           "live input draws a curve, which a mic cue has no file to follow: its first "
                                           "value is used" });

                out.notes.push_back ({ Note::Kind::info, sceneIndex, track.name, "a live input on the interface's "
                                       + std::string (track.input.stereo ? "inputs " + std::to_string (2 * track.input.channel + 1)
                                                                              + "/" + std::to_string (2 * track.input.channel + 2)
                                                                          : "input " + std::to_string (track.input.channel + 1))
                                       + ": a mic cue, fired here and kept running (namespace draft §121, BDU)" });
                return sound;
            }

            static bool deviceSwitchedOn (const Clip& clip,
                                          const std::map<std::string, std::pair<const Clip*, double>>& launchedHere,
                                          const Track& track, int device)
            {
                const auto switches = [&] (const Clip& one)
                {
                    return std::any_of (one.envelopes.begin(), one.envelopes.end(), [&] (const Envelope& envelope)
                    {
                        return envelope.target.trackId == track.id && envelope.target.what == Parameter::device
                                 && envelope.target.deviceIndex == device && envelope.target.path == "On"
                                 && std::any_of (envelope.points.begin(), envelope.points.end(),
                                                 [] (const EnvelopePoint& point) { return point.value > 0.5; });
                    });
                };

                if (switches (clip))
                    return true;

                if (const auto found = launchedHere.find (track.id); found != launchedHere.end())
                    return switches (*found->second.first);

                return false;
            }

            //==================================================================
            /*  A CLIP THAT MOVES A TRACK'S MIXER WITHOUT LAUNCHING A SOUND: a
                carrier launched alone (QI), or a MIDI clip's curve landed on a
                mapping (§121, BDV). A fade on each sound the mover reaches - the
                sound its track is hearing for a carrier, its own for a live
                input or a plain track, every sound whose path crosses its
                fader for a group - and the mixer held where the clip leaves it. */
            bool anyPlayingThrough (const Track& mover) const
            {
                return std::any_of (state.playing.begin(), state.playing.end(), [this, &mover] (const auto& playing)
                {
                    std::vector<Path> every;
                    graph.paths (playing.first, {}, every, 0);

                    return std::any_of (every.begin(), every.end(), [&mover] (const Path& path)
                    {
                        return std::any_of (path.terms.begin(), path.terms.end(),
                                            [&mover] (const Term& term) { return term.trackId == mover.id; });
                    });
                });
            }

            std::vector<FadeOut> fadesFor (int sceneIndex, const Scene& scene, const Track& mover, const Clip& clip)
            {
                const auto note = [&] (Note::Kind kind, const std::string& text)
                {
                    out.notes.push_back ({ kind, sceneIndex, mover.name, text });
                };

                //  What it moves of the sounds' ways out is reckoned once the scene is read (`waysOut`).
                movesHere.push_back ({ mover.id, launching.empty() ? mover.id : launching, clip, startBeatOf (clip),
                                       clipBeats (clip, clip.loopEnd) });

                std::vector<Sound*> targets;

                /*  A BUS AS A GROUP (audit 2026-12-26, B63): every sound whose way
                    crosses its fader, buses in a chain included. The first track
                    in the set's order that fed it was the only one moved, and the
                    others played on. */
                if (isCarrier (mover))
                    for (const auto& [trackId, key] : state.playing)
                    {
                        std::vector<Path> every;
                        graph.paths (trackId, {}, every, 0);

                        if (std::any_of (every.begin(), every.end(), [&mover] (const Path& path)
                                         { return std::any_of (path.terms.begin(), path.terms.end(),
                                                               [&mover] (const Term& term) { return term.trackId == mover.id; }); }))
                            targets.push_back (state.sounds.at (key));
                    }

                if (! targets.empty())
                {
                    //  Found above.
                }
                else if (mover.kind == Track::Kind::group)
                {
                    for (const auto& [trackId, key] : state.playing)
                    {
                        std::vector<Path> every;
                        graph.paths (trackId, {}, every, 0);

                        const auto crosses = std::any_of (every.begin(), every.end(), [&mover] (const Path& path)
                        {
                            return std::any_of (path.terms.begin(), path.terms.end(),
                                                [&mover] (const Term& term) { return term.trackId == mover.id; });
                        });

                        if (crosses)
                            targets.push_back (state.sounds.at (key));
                    }
                }
                else
                {
                    const auto* fed = isCarrier (mover) ? sourceFor (mover) : &mover;

                    //  A LIVE INPUT'S OWN CLIP shapes the mic cue it is (BDU).
                    if (fed == nullptr && isLive (mover))
                        fed = &mover;

                    //  A bus that other buses feed is fed.
                    if (fed == nullptr && isCarrier (mover) && carriesSomething (mover))
                        fed = &mover;

                    if (fed == nullptr)
                    {
                        note (Note::Kind::info, "the track listens with its monitoring In and nothing feeds it: its clip is "
                                                "silent in Live, and is not imported");
                        hold (mover.id, clip);
                        return {};
                    }

                    if (const auto playing = state.playing.find (fed->id); playing != state.playing.end())
                        targets.push_back (state.sounds.at (playing->second));
                    else if (mover.kind != Track::Kind::returnTrack || envelopeOn (clip, mover.id, Parameter::active) == nullptr)
                        note (Note::Kind::info, "nothing is playing on \"" + fed->name + "\" for the clip to shape: "
                                                "where it leaves the mixer is kept for what comes after");
                }

                std::vector<FadeOut> fades;

                for (auto* sound : targets)
                    fades.push_back (fadeOnto (sceneIndex, scene, mover, clip, *sound,
                                               mover.kind == Track::Kind::group || targets.size() > 1));

                //  --- And where the clip leaves the mover's mixer ----------------
                hold (mover.id, clip);
                return fades;
            }

            /*  Whether any sound of the set goes through this track. */
            bool carriesSomething (const Track& bus) const
            {
                return std::any_of (set.tracks.begin(), set.tracks.end(), [&] (const Track& track)
                {
                    if (track.id == bus.id || track.kind != Track::Kind::audio || (isCarrier (track) && ! isLive (track)))
                        return false;

                    std::vector<Path> every;
                    graph.paths (track.id, {}, every, 0);
                    return std::any_of (every.begin(), every.end(), [&bus] (const Path& path)
                    {
                        return std::any_of (path.terms.begin(), path.terms.end(), [&bus] (const Term& term) { return term.trackId == bus.id; });
                    });
                });
            }

            /*  WHERE A SOUND'S LEVEL IS, whatever is switched off on its way: where its
                last fade left it, or what waits for a switch, or its cue's own. */
            double levelNow (const Sound& sound) const
            {
                if (const auto faded = state.fadedLevel.find (sound.key); faded != state.fadedLevel.end())
                    return faded->second;

                if (const auto waits = state.waitingLevel.find (sound.key); waits != state.waitingLevel.end())
                    return waits->second;

                return sound.levelDb;
            }

            /*  WHAT A CLIP MOVES OF ONE SOUND BY ITSELF: its level, where the fader is
                one its level contains, and its EQ. Its ways out are `waysOut`'s. */
            FadeOut fadeOnto (int sceneIndex, const Scene& scene, const Track& carrier, const Clip& clip, Sound& soundMoved,
                              bool keyedBySound)
            {
                const auto note = [&] (Note::Kind kind, const std::string& text)
                {
                    out.notes.push_back ({ kind, sceneIndex, carrier.name, text });
                };

                auto* sound = &soundMoved;
                const auto startBeat = startBeatOf (clip);
                const auto endBeat = clipBeats (clip, clip.loopEnd);
                const auto& held = state.held.at (carrier.id);

                FadeOut fade;
                fade.key = "fade:" + scene.id + ":" + carrier.id + (keyedBySound ? ":" + sound->key : std::string());
                fade.scene = sceneIndex;
                fade.target = sound->key;
                fade.name = (clip.name.empty() ? std::string ("Fade") : clip.name) + " - " + carrier.name;

                /*  HOW LONG: to the carrier's last point that moves anything,
                    within the clip. */
                double lastMoving = startBeat;

                for (const auto& envelope : clip.envelopes)
                    if (envelope.target.trackId == carrier.id && moves (envelope))
                        for (const auto& point : envelope.points)
                            if (point.beats > lastMoving && point.beats <= endBeat)
                                lastMoving = point.beats;

                const auto spanBeats = std::max (lastMoving - startBeat, 0.0);
                fade.duration = std::max (spanBeats / beatsPerRealSecond, laws.sampleSeconds);

                //  --- The level: the carrier's volume against where it stood ------
                const auto* volume = envelopeOn (clip, carrier.id, Parameter::volume);
                const auto heldDb = decibels (held.volume, laws);
                double endDb = heldDb;

                /*  WHERE THE SOUND IS (2026-12-04): where its last fade left it,
                    or its cue's level - and, when the carrier's fader is one its
                    level stands on, the level that fader's value makes, from
                    every fader it stands on as they are now. */
                const auto nowDb = levelNow (*sound);
                const auto stood = state.standing.find (sound->key);
                const auto stands = stood != state.standing.end()
                                      && std::any_of (stood->second.common.begin(), stood->second.common.end(),
                                                      [&carrier] (const Term& term)
                                                      { return term.trackId == carrier.id && term.what == Parameter::volume; });

                /*  A SOUND THAT ALSO GOES ANOTHER WAY (B61): its level does not contain
                    this fader, and is not the fader's to move - it took a bed heard
                    dry up with its reverb, by as much as the reverb's bus rose, from
                    the bottom as far as a level goes. Its sends do (`waysOut`). */
                const auto contained = state.onLevel.find (sound->key);
                const auto onItsLevel = contained != state.onLevel.end()
                                          && std::find (contained->second.begin(), contained->second.end(),
                                                        Term { carrier.id, Parameter::volume, -1 }) != contained->second.end();
                fade.levelMoves = volume != nullptr && onItsLevel;

                const auto levelAt = [&] (double carrierDb)
                {
                    //  Never a difference taken from a fader at the bottom.
                    if (! stands)
                        return carrierDb <= laws.floorDb + 0.01 ? laws.floorDb
                             : nowDb + (heldDb <= laws.floorDb + 0.01 ? carrierDb : carrierDb - heldDb);

                    double sum = 0.0;

                    for (const auto& term : stood->second.common)
                    {
                        const auto db = term.trackId == carrier.id ? carrierDb
                                                                   : decibels (state.held.at (term.trackId).volume, laws);

                        if (db <= laws.floorDb + 0.01)
                            return laws.floorDb;

                        sum += db;
                    }

                    return stood->second.baseDb + (sum - stood->second.sumDb);
                };

                if (fade.levelMoves)
                {
                    std::vector<CurvePoint> points;
                    const Source source { volume, startBeat, heldDb };

                    for (const auto beat : sampleBeats ({ source }, 0.0, std::max (spanBeats, 1.0e-3),
                                                        laws.volume != Laws::Volume::straightInDb))
                        points.push_back ({ beat / beatsPerRealSecond, valueOf (source, beat) });

                    endDb = points.empty() ? heldDb : points.back().db;

                    double wanted = laws.silenceDb;

                    for (auto& point : points)
                    {
                        point.seconds = fade.duration > 0.0 ? std::clamp (point.seconds / fade.duration, 0.0, 1.0) : 1.0;
                        point.db = levelAt (point.db);
                        wanted = std::max (wanted, point.db);
                    }

                    /*  WHAT THE CUE CANNOT GIVE IS SAID, not hidden by the clamp. */
                    if (wanted > 12.05)
                        note (Note::Kind::approximated, "the fade would take \"" + sound->name + "\" to "
                                                        + osc::formatDouble (std::round (wanted * 10.0) / 10.0)
                                                        + " dB, and a cue's level stops at +12: it is quieter here than in Live");

                    if (stands && stood->second.buried && wanted > laws.floorDb + 0.01)
                        note (Note::Kind::approximated, "\"" + sound->name + "\"'s lane ends in silence and this clip brings "
                                                        "it back in Live: a level cannot lift a lane's silence, so it stays "
                                                        "silent until the lane's end is redrawn");

                    points = thin (withSilence (points), laws.thinningDb);

                    fromNoughtToOne (points);

                    if (points.size() > 2 || (points.size() == 2 && ! same (points.front().db, points.back().db, 0.05)))
                        fade.points = points;

                    fade.levelDb = points.empty() ? nowDb : points.back().db;
                }
                else
                {
                    fade.levelDb = nowDb;   // a fade of its sends, or its EQ: the level stays where it is
                }

                if (fade.levelMoves && endDb <= laws.floorDb + 0.01)
                {
                    fade.stopWhenDone = true;
                    fade.levelDb = laws.silenceDb;

                    if (! fade.points.empty())
                        fade.points.back().db = laws.silenceDb;
                }

                //  --- The EQ and the devices it moves ----------------------------
                for (const auto& envelope : clip.envelopes)
                {
                    if (envelope.target.trackId != carrier.id || envelope.target.what != Parameter::device || ! moves (envelope))
                        continue;

                    const auto deviceIndex = static_cast<std::size_t> (envelope.target.deviceIndex);

                    if (deviceIndex >= carrier.devices.size())
                        continue;

                    const auto& device = carrier.devices[deviceIndex];
                    const auto& path = envelope.target.path;

                    if (device.kind == "Eq8" && path.rfind ("Bands.", 0) == 0)
                    {
                        const auto band = static_cast<int> (osc::parseDouble (path.substr (6, 1)).value_or (-1.0));
                        const auto what = path.substr (path.find_last_of ('/') + 1);

                        if (band >= 0 && (what == "Freq" || what == "Gain"))
                        {
                            fade.eq.push_back ({ &device, band, what, lastValue (envelope) });
                            continue;
                        }
                    }

                    note (Note::Kind::dropped, (device.name.empty() ? device.kind : device.name) + " " + path
                                               + " on \"" + carrier.name + "\" moves in this fade; Go.dot has no "
                                               "equivalent for the device");
                }

                if (const auto* pan = envelopeOn (clip, carrier.id, Parameter::pan); pan != nullptr && moves (*pan))
                    note (Note::Kind::dropped, "the pan of \"" + carrier.name + "\" moves in this fade, which the "
                                               "import does not carry: it stays where the sound has it");

                if (fade.levelMoves)
                    state.fadedLevel[sound->key] = fade.levelDb;

                return fade;
            }

            //==================================================================
            /*  THE WAYS OUT OF WHAT PLAYS, as the clips of a scene move them (proofread
                2026-12-28, B1 to B5 and B7). A sound reaches a mix by one path or
                several, through faders, sends and switches; what its send there
                should be is their sum as the mixer stands, at each moment of the
                curves - less the faders its level already contains. So that is
                reckoned, and the difference from where the send is becomes its
                fades. It used to be asked of one fader at a time, with a rule for
                each case, and what no rule was for was lost or counted twice: a
                clip that only sets a level, a fader and a send moved together, a
                send before the fader under a switch. */
            struct Move
            {
                std::string track;      ///< whose mixer it moves
                std::string by;         ///< the track whose clip it is: that one, or a MIDI track
                Clip clip;              ///< by value: a MIDI clip's curves are made for the occasion
                double start = 0.0;     ///< the beat it is launched at, and the one it ends at
                double end = 0.0;
            };

            using Moving = std::vector<const Move*>;

            std::vector<Move> movesHere;            ///< of the scene being read
            std::map<std::string, Held> heldBefore; ///< and where its GO found the mixer
            std::string launching;                  ///< the MIDI track whose clip is being read, or none

            //  A fade still to come of a clip's curve, by the track whose clip it is.
            struct Waiting { std::string key, name, sound; };
            std::map<std::string, std::vector<Waiting>> waitingFades;

            static bool movesAWay (const Envelope& envelope)
            {
                return ! envelope.target.relative && ! envelope.points.empty()
                         && (envelope.target.what == Parameter::volume || envelope.target.what == Parameter::send
                               || envelope.target.what == Parameter::active);
            }

            /** The envelope these clips hold for a term, and the beat of it `beats` after the GO. */
            static const Envelope* drivenBy (const Moving& moving, const std::string& trackId, Parameter what, int send, double beats,
                                             double& at)
            {
                for (auto move = moving.rbegin(); move != moving.rend(); ++move)
                    if ((*move)->track == trackId)
                        if (const auto* envelope = envelopeOn ((*move)->clip, trackId, what, send);
                              envelope != nullptr && ! envelope->points.empty())
                        {
                            at = std::min ((*move)->start + beats, (*move)->end);
                            return envelope;
                        }

                return nullptr;
            }

            double termDb (const Term& term, const Moving& moving, double beats) const
            {
                auto at = 0.0;

                if (const auto* envelope = drivenBy (moving, term.trackId, term.what, term.send, beats, at); envelope != nullptr)
                    return envelopeDb (*envelope, at, laws);

                const auto held = heldBefore.find (term.trackId);

                if (held == heldBefore.end())
                    return 0.0;

                if (term.what == Parameter::volume)
                    return decibels (held->second.volume, laws);

                return term.send >= 0 && static_cast<std::size_t> (term.send) < held->second.sends.size()
                         ? decibels (held->second.sends[static_cast<std::size_t> (term.send)], laws) : 0.0;
            }

            bool isOnAt (const std::string& trackId, const Moving& moving, double beats) const
            {
                auto at = 0.0;

                if (const auto* envelope = drivenBy (moving, trackId, Parameter::active, -1, beats, at); envelope != nullptr)
                    return switchAt (*envelope, at) >= 0.5;

                const auto held = heldBefore.find (trackId);
                return held == heldBefore.end() || held->second.active;
            }

            //  The return a path ends in, or none.
            std::string returnOf (const Path& path) const
            {
                if (path.mix.rfind ("return:", 0) != 0)
                    return {};

                const auto at = static_cast<std::size_t> (std::atoi (path.mix.c_str() + 7));
                return at < set.returns.size() ? set.returns[at].id : std::string {};
            }

            //  Whether nothing on a path is switched off.
            bool isOpen (const Path& path, const Moving& moving, double beats) const
            {
                const auto into = returnOf (path);

                return (into.empty() || isOnAt (into, moving, beats))
                         && std::all_of (path.terms.begin(), path.terms.end(),
                                         [&] (const Term& term) { return isOnAt (term.trackId, moving, beats); });
            }

            //  Whether a path is a way at all: a send at the bottom of its fader carries nothing.
            bool isWay (const Path& path, const Moving& moving, double beats) const
            {
                return std::none_of (path.terms.begin(), path.terms.end(), [&] (const Term& term)
                                     { return term.what == Parameter::send && termDb (term, moving, beats) <= laws.floorDb + 0.01; });
            }

            /*  WHAT REACHES A MIX of a sound, in dB, less what its level contains.
                `switchesAside` where every way is off and the level is what is
                silent: the sends stay as they will be wanted. */
            double reachesDb (const std::vector<Path>& every, const Sound& sound, const std::string& mixKey, const Moving& moving,
                              double beats, bool switchesAside) const
            {
                const auto* mix = mixNamed (mixKey);
                const auto level = state.onLevel.find (sound.key);
                auto gain = 0.0;

                for (const auto& path : every)
                {
                    if (path.mix != mixKey || (! switchesAside && ! isOpen (path, moving, beats)))
                        continue;

                    auto sum = path.straight || mix == nullptr || mix->aux ? 0.0 : mix->levelDb;
                    auto shut = false;

                    for (const auto& term : path.terms)
                    {
                        if (level != state.onLevel.end()
                              && std::find (level->second.begin(), level->second.end(), term) != level->second.end())
                            continue;

                        const auto db = termDb (term, moving, beats);
                        shut = shut || db <= laws.floorDb + 0.01;
                        sum += db;
                    }

                    if (! shut)
                        gain += gainOfDb (sum);
                }

                const auto db = gain > 0.0 ? decibels (gain, laws) : laws.floorDb;
                return db <= laws.floorDb + 0.01 ? laws.silenceDb : db;
            }

            /*  THE FADES A CURVE IS (audit 2026-12-27, import-5): one for each way it goes,
                however many points it has, at its second; where it holds still,
                nothing. It begins from where the value IS, which a clip that only
                sets it is all about. A step is a fade of no length. */
            struct Piece
            {
                double start = 0.0, end = 0.0;      ///< seconds after the GO
                double toDb = 0.0;
                bool up = false;
                bool step = false;
                bool bent = false;                  ///< of more than one slope
            };

            static constexpr std::size_t mostPieces = 12;

            std::vector<Piece> piecesOf (std::vector<CurvePoint> curve, double from, bool& wavers) const
            {
                std::vector<Piece> found;

                if (curve.empty())
                    return found;

                curve = thin (std::move (curve), laws.thinningDb);
                auto written = from;
                auto still = 0.0;

                if (! same (curve.front().db, from, 0.05))
                {
                    found.push_back ({ 0.0, 0.0, curve.front().db, curve.front().db > from, true, false });
                    written = curve.front().db;
                }

                for (std::size_t at = 1; at < curve.size(); ++at)
                {
                    const auto& a = curve[at - 1];
                    const auto& b = curve[at];

                    if (same (b.db, written, 0.05))
                    {
                        still = b.seconds;
                        continue;
                    }

                    const auto up = b.db > written;
                    const auto step = b.seconds - a.seconds < 1.0e-4;

                    if (! found.empty() && ! step && ! found.back().step && found.back().up == up && found.back().end >= still - 1.0e-6)
                    {
                        found.back().end = b.seconds;
                        found.back().toDb = b.db;
                        found.back().bent = true;
                    }
                    else
                        found.push_back ({ step ? b.seconds : still, b.seconds, b.db, up, step, false });

                    written = b.db;
                    still = b.seconds;
                }

                /*  From one level nobody hears to another is no move - but for where a
                    rise begins, which is what its slope is drawn from. */
                constexpr auto unheard = -60.0;

                for (std::size_t at = 0; at < found.size();)
                {
                    const auto was = at == 0 ? from : found[at - 1].toDb;
                    const auto rises = at + 1 < found.size() && found[at + 1].toDb > unheard;

                    if (was <= unheard && found[at].toDb <= unheard && ! rises)
                        found.erase (found.begin() + static_cast<std::ptrdiff_t> (at));
                    else
                        ++at;
                }

                //  One that wavers is where it ends: a cue for each turn of a tremolo is no show anybody can read.
                if (found.size() > mostPieces)
                {
                    wavers = true;
                    const Piece whole { found.front().start, found.back().end, written, written > from, false, true };
                    found.clear();

                    if (! same (written, from, 0.05))
                        found.push_back (whole);
                }

                //  Each begins where the one before it has ended.
                auto free = 0.0;

                for (auto& piece : found)
                {
                    piece.start = std::max (piece.start, free);
                    piece.end = std::max (piece.end, piece.start + laws.sampleSeconds);
                    free = piece.end;
                }

                return found;
            }

            /*  A CLIP'S CURVE IS OVER WHEN ITS TRACK LAUNCHES ANOTHER, or is stopped
                (proofread 2026-12-28, B5): the fades of it still waiting for their
                second are called off. A bus dipped by one scene came back up in the
                middle of the next, which had kept it down. */
            void callOffWaiting (int sceneIndex, const Scene& scene,
                                 const std::map<std::string, std::pair<const Clip*, double>>& launchedHere, Step& step)
            {
                const auto endsHere = [&] (const Track& track)
                {
                    const auto at = static_cast<std::size_t> (sceneIndex);
                    return launchedHere.count (track.id) != 0
                             || (at < track.slots.size() && track.slots[at].hasStop && ! track.slots[at].clip.has_value());
                };

                for (const auto& track : set.tracks)
                {
                    const auto waiting = waitingFades.find (track.id);

                    if (waiting == waitingFades.end() || ! endsHere (track))
                        continue;

                    for (const auto& fade : waiting->second)
                    {
                        //  Of a sound that plays on: one stopped by this GO takes its fades with it.
                        const auto on = std::find_if (state.playing.begin(), state.playing.end(),
                                                      [&fade] (const auto& playing) { return playing.second == fade.sound; });

                        if (on == state.playing.end())
                            continue;

                        if (const auto* its = graph.track (on->first); its != nullptr && ! isLive (*its) && endsHere (*its))
                            continue;

                        StopOut stop;
                        stop.key = "stop:" + scene.id + ":" + fade.key;
                        stop.scene = sceneIndex;
                        stop.target = fade.key;
                        stop.name = "Stop " + fade.name;
                        step.stops.push_back (std::move (stop));
                    }

                    waitingFades.erase (waiting);
                }
            }

            void waysOut (int sceneIndex, const Scene& scene, Step& step)
            {
                if (! movesHere.empty())
                    for (const auto& [trackId, key] : state.playing)
                        waysOutOf (sceneIndex, scene, step, trackId, *state.sounds.at (key));
            }

            void waysOutOf (int sceneIndex, const Scene& scene, Step& step, const std::string& trackId, const Sound& sound)
            {
                std::vector<Path> every;
                graph.paths (trackId, {}, every, 0);

                //  --- The clips of this scene that move something on them, and when ---
                Moving moving;
                std::vector<double> instants { 0.0 };
                std::set<std::string> touched;
                auto faders = false;            // a fader the level does not contain
                auto sends = false;
                auto switches = false;
                const Move* longest = nullptr;  // the clip whose curve goes on for longest
                auto longestAt = -1.0;

                for (const auto& move : movesHere)
                {
                    auto mine = false;

                    for (const auto& envelope : move.clip.envelopes)
                    {
                        if (envelope.target.trackId != move.track || ! movesAWay (envelope))
                            continue;

                        const auto what = envelope.target.what;
                        const Term term { move.track, what, what == Parameter::send ? envelope.target.sendIndex : -1 };
                        auto here = false;

                        for (const auto& path : every)
                        {
                            const auto crosses = what == Parameter::active
                                ? returnOf (path) == move.track || std::any_of (path.terms.begin(), path.terms.end(),
                                                                                [&move] (const Term& one) { return one.trackId == move.track; })
                                : std::find (path.terms.begin(), path.terms.end(), term) != path.terms.end();

                            if (crosses)
                            {
                                touched.insert (path.mix);
                                here = true;
                            }
                        }

                        if (! here)
                            continue;

                        mine = true;
                        switches = switches || what == Parameter::active;
                        sends = sends || what == Parameter::send;

                        if (what == Parameter::volume)
                            if (const auto level = state.onLevel.find (sound.key); level == state.onLevel.end()
                                  || std::find (level->second.begin(), level->second.end(), term) == level->second.end())
                                faders = true;

                        const auto until = [&] (double beats)
                        {
                            if (! std::isfinite (beats - move.start) || beats - move.start <= 1.0e-9)
                                return;

                            instants.push_back (beats - move.start);

                            if (beats - move.start > longestAt)
                            {
                                longestAt = beats - move.start;
                                longest = &move;
                            }
                        };

                        for (const auto& point : envelope.points)
                            if (point.beats <= move.end + 1.0e-9)
                                until (point.beats);

                        //  Drawn past the clip's end: as far as the end.
                        if (envelope.points.back().beats > move.end + 1.0e-6)
                            until (move.end);
                    }

                    if (mine)
                        moving.push_back (&move);
                }

                if (moving.empty())
                    return;

                std::sort (instants.begin(), instants.end());
                instants.erase (std::unique (instants.begin(), instants.end(), [] (double a, double b) { return b - a < 1.0e-6; }),
                                instants.end());

                /*  A curve drawn by hand has a few points, one recorded thousands: as many
                    of them as say its shape, and always the last. */
                constexpr std::size_t mostInstants = 1000;

                if (instants.size() > mostInstants)
                {
                    std::vector<double> some;

                    for (std::size_t n = 0; n < mostInstants; ++n)
                        some.push_back (instants[n * (instants.size() - 1) / (mostInstants - 1)]);

                    instants = std::move (some);
                }

                //  A hair before each and a hair after, so that a step is one.
                std::vector<double> beats;

                for (const auto instant : instants)
                {
                    if (instant > 0.0)
                        beats.push_back (instant - 1.0e-6);

                    beats.push_back (instant + 1.0e-9);
                }

                const auto secondsAt = [this] (double beat) { return std::max (0.0, beat - 1.0e-9) / beatsPerRealSecond; };
                const auto openAt = [&] (const Moving& with, double beat)
                {
                    auto ways = false;

                    for (const auto& path : every)
                        if (isWay (path, with, beat))
                        {
                            ways = true;

                            if (isOpen (path, with, beat))
                                return true;
                        }

                    return ! ways;
                };

                const auto note = [&] (Note::Kind kind, const std::string& text)
                {
                    out.notes.push_back ({ kind, sceneIndex, nameOf (moving.front()->track), text });
                };

                //  --- The fades the clips made of its level and its EQ -------------
                const auto itsOwn = [&] (const FadeOut& fade)
                {
                    return fade.scene == sceneIndex && fade.target == sound.key && ! fade.rate.has_value();
                };

                const auto base = std::find_if (step.fades.begin(), step.fades.end(), itsOwn) != step.fades.end()
                                    ? std::find_if (step.fades.begin(), step.fades.end(), itsOwn)->key
                                    : "fade:" + scene.id + ":" + moving.front()->track + ":" + sound.key;
                std::vector<FadeOut> made;

                /*  --- ALL OF IT OFF, OR ON AGAIN (§121, BDV): a fade to silence that
                    keeps the sound running, as Live's mute keeps the track live, and
                    a fade back to the level it has by then. */
                const auto openBefore = openAt ({}, 0.0);
                auto open = openBefore;
                std::vector<std::pair<double, bool>> turns;

                for (const auto beat : beats)
                    if (openAt (moving, beat) != open)
                    {
                        open = ! open;
                        turns.push_back ({ secondsAt (beat), open });
                    }

                if (turns.size() > mostPieces)
                    turns.erase (turns.begin(), turns.end() - (open != openBefore ? 1 : 0));

                const auto level = levelNow (sound);

                if (! openBefore || ! open)
                {
                    /*  What moves the level of a sound that is off is where it will be
                        found: only one that comes on with this GO is seen to move. */
                    const auto atOnce = turns.size() == 1 && open && turns.front().first < 1.0e-6;

                    for (auto& fade : step.fades)
                        if (itsOwn (fade) && fade.levelMoves)
                        {
                            if (atOnce)
                            {
                                fade.name = "Unmute - " + sound.name;
                                turns.clear();
                                note (Note::Kind::info, "switched on by the clip: \"" + sound.name + "\" is faded back to its level (BDV)");
                                continue;
                            }

                            fade.levelMoves = false;
                            fade.points.clear();
                            fade.stopWhenDone = false;
                        }

                    state.fadedLevel[sound.key] = level;
                }

                for (const auto& [second, on] : turns)
                {
                    FadeOut fade;
                    fade.name = (on ? "Unmute - " : "Mute - ") + sound.name;
                    fade.wait = second;
                    fade.duration = laws.sampleSeconds;
                    fade.levelDb = on ? level : laws.silenceDb;
                    made.push_back (std::move (fade));
                    note (Note::Kind::info, on ? "switched on by the clip: \"" + sound.name + "\" is faded back to its level (BDV)"
                                               : "switched off by the clip: \"" + sound.name + "\" is faded to silence and "
                                                 "kept running, as Live's mute keeps the track live (BDV)");
                }

                if (open)
                    state.waitingLevel.erase (sound.key);

                //  A sound that comes on, or goes off, does it by every way it has.
                if (openBefore != open)
                    for (const auto& path : every)
                        touched.insert (path.mix);

                //  --- And each way out ---------------------------------------------
                const auto onlySwitches = switches && ! faders && ! sends;
                const auto firstOfSends = made.size();
                auto bent = false, wavers = false, bySwitch = false;

                for (const auto& mixKey : touched)
                {
                    const auto* mix = mixNamed (mixKey);

                    if (mix == nullptr || (mix->pair < 0 && ! mix->aux))
                        continue;

                    const auto before = reachesDb (every, sound, mixKey, {}, 0.0, ! openBefore);

                    /*  A DIRECT OUT PLAYS AT THE CUE'S LEVEL, and has no send to move
                        (audit 2026-12-27, import-1). */
                    if (mix->direct)
                    {
                        if (! same (reachesDb (every, sound, mixKey, moving, beats.back(), ! open), before, 0.05))
                            note (Note::Kind::approximated, "\"" + sound.name + "\" plays on \"" + mix->name + "\" by a direct out, "
                                                            "at the cue's own level: this move of its fader is not there");
                        continue;
                    }

                    const auto existing = std::find_if (sound.sends.begin(), sound.sends.end(),
                                                        [&mixKey] (const SendOut& one) { return one.mix == mixKey; });
                    const auto laned = existing != sound.sends.end() && ! existing->lane.empty() ? existing->lane.back().db : 0.0;
                    auto& sendsNow = state.fadedSends[sound.key];
                    const auto left = sendsNow.find (mixKey);
                    const auto now = left != sendsNow.end() ? left->second
                                   : existing != sound.sends.end() ? existing->levelDb : laws.silenceDb;

                    if (laned <= laws.floorDb + 0.01)
                    {
                        note (Note::Kind::approximated, "\"" + sound.name + "\"'s send to \"" + mix->name + "\" ends in silence, as its "
                                                        "clip draws it: no fade can lift that, so this move of it is not there");
                        continue;
                    }

                    /*  WHERE THE MIXER PUTS IT, and no difference from where it was: there
                        is none to take from the bottom of a fader. */
                    auto loudest = laws.silenceDb;

                    const auto sendFor = [&] (double reached)
                    {
                        if (reached <= laws.floorDb + 0.01)
                            return laws.silenceDb;

                        const auto wanted = std::round ((reached - laned) * 1000.0) / 1000.0 + 0.0;     // and never "-0"
                        loudest = std::max (loudest, wanted);
                        return clampDb (wanted, laws.silenceDb);
                    };

                    std::vector<CurvePoint> curve;

                    for (const auto beat : beats)
                        curve.push_back ({ secondsAt (beat), sendFor (reachesDb (every, sound, mixKey, moving, beat, ! openAt (moving, beat))) });

                    //  What the cue cannot give is said, as its level's is.
                    if (loudest > 12.05)
                        note (Note::Kind::approximated, "\"" + sound.name + "\"'s send to \"" + mix->name + "\" would go to "
                                                        + osc::formatDouble (std::round (loudest * 10.0) / 10.0)
                                                        + " dB over where its clip leaves it, and a send stops at +12: it is quieter "
                                                          "there than in Live");

                    for (const auto& piece : piecesOf (std::move (curve), now, wavers))
                    {
                        bent = bent || piece.bent;
                        bySwitch = bySwitch || onlySwitches;
                        sendsNow[mixKey] = piece.toDb;

                        const auto together = std::find_if (made.begin() + static_cast<std::ptrdiff_t> (firstOfSends), made.end(), [&] (const FadeOut& fade)
                        {
                            return same (fade.wait, piece.start, 1.0e-6) && same (fade.duration, piece.end - piece.start, 1.0e-6)
                                     && fade.sends.count (mixKey) == 0;
                        });

                        if (together != made.end())
                        {
                            together->sends[mixKey] = piece.toDb;
                            continue;
                        }

                        FadeOut fade;
                        fade.name = onlySwitches ? (piece.up ? "Unmute - " : "Mute - ") + sound.name
                                                 : (moving.front()->clip.name.empty() ? std::string ("Fade") : moving.front()->clip.name)
                                                     + " - " + nameOf (moving.front()->track);
                        fade.wait = piece.start;
                        fade.duration = piece.end - piece.start;
                        fade.levelDb = open ? level : laws.silenceDb;
                        fade.levelMoves = false;
                        fade.sends[mixKey] = piece.toDb;
                        made.push_back (std::move (fade));
                    }
                }

                if (wavers)
                    note (Note::Kind::approximated, "\"" + sound.name + "\" is moved up and down here more often than there are cues "
                                                    "to be made of it: it is taken to where the curve ends, in one move");
                else if (bent)
                    note (Note::Kind::approximated, "\"" + sound.name + "\" is taken along a curve here: a fade moves a send "
                                                    "in a straight line, so each way the curve goes is one fade to where it ends");

                if (bySwitch && openBefore && open)
                    note (Note::Kind::info, "switched by the clip: \"" + sound.name + "\" is heard another way too, so its sends "
                                            "through it are what is faded (BDV)");

                /*  A FADER THAT TAKES THE LAST WAY DOWN ends the sound, as one its level
                    contains does. A send does not: it is as often brought back. */
                if (faders && ! switches && open && made.size() > firstOfSends && sound.directOut.empty())
                {
                    const auto shutByAFader = [&] (const Path& path, const Moving& with, double beat)
                    {
                        return std::any_of (path.terms.begin(), path.terms.end(), [&] (const Term& term)
                                            { return term.what == Parameter::volume && termDb (term, with, beat) <= laws.floorDb + 0.01; });
                    };

                    const auto heard = [&] (const Path& path) { return isWay (path, {}, 0.0) && isOpen (path, {}, 0.0) && ! shutByAFader (path, {}, 0.0); };

                    if (std::any_of (every.begin(), every.end(), heard)
                          && std::all_of (every.begin(), every.end(), [&] (const Path& path)
                                          { return ! isWay (path, moving, beats.back()) ? ! heard (path) : shutByAFader (path, moving, beats.back()); }))
                        std::max_element (made.begin() + static_cast<std::ptrdiff_t> (firstOfSends), made.end(), [] (const FadeOut& a, const FadeOut& b)
                                          { return a.wait + a.duration < b.wait + b.duration; })->stopWhenDone = true;
                }

                //  --- Into the step: with the level's or the EQ's where they are one move --
                std::vector<std::string> keys;

                if (! made.empty())
                    std::erase_if (step.fades, [&] (const FadeOut& fade)
                    {
                        const auto nothing = itsOwn (fade) && ! fade.levelMoves && fade.eq.empty();

                        if (nothing)
                            keys.push_back (fade.key);

                        return nothing;
                    });

                auto number = 0;

                for (auto& fade : made)
                {
                    const auto with = fade.levelMoves ? step.fades.end() : std::find_if (step.fades.begin(), step.fades.end(), [&] (const FadeOut& one)
                    {
                        return itsOwn (one) && one.sends.empty() && same (one.wait, fade.wait, 1.0e-6) && same (one.duration, fade.duration, 1.0e-3);
                    });

                    if (with != step.fades.end())
                    {
                        with->sends = fade.sends;
                        with->stopWhenDone = with->stopWhenDone || fade.stopWhenDone;
                        continue;
                    }

                    fade.key = static_cast<std::size_t> (number) < keys.size() ? keys[static_cast<std::size_t> (number)]
                                                                               : base + ":send" + std::to_string (number);
                    ++number;
                    fade.scene = sceneIndex;
                    fade.target = sound.key;

                    if (fade.wait > 0.0005 && longest != nullptr)
                        waitingFades[longest->by].push_back ({ fade.key, fade.name, sound.key });

                    step.fades.push_back (std::move (fade));
                }

                //  A clip that left everything where it was is a fade to where it is, as it always was.
                for (auto& fade : step.fades)
                    if (itsOwn (fade) && ! fade.levelMoves && fade.eq.empty() && fade.sends.empty())
                    {
                        fade.levelMoves = true;
                        fade.levelDb = open ? level : laws.silenceDb;
                    }
            }


            std::string mixNameOf (const std::string& key) const
            {
                const auto* mix = mixNamed (key);
                return mix != nullptr ? mix->name : key;
            }

            /*  WHERE A CLIP LEAVES ITS TRACK'S MIXER once it has played (QU's
                third law): each envelope's last value. */
            void hold (const std::string& trackId, const Clip& clip)
            {
                auto& held = state.held[trackId];

                for (const auto& envelope : clip.envelopes)
                {
                    if (envelope.target.trackId != trackId || envelope.target.relative || envelope.points.empty())
                        continue;

                    /*  A curve drawn past the clip's end is left where the end cuts it. */
                    const auto end = clipBeats (clip, clip.loopEnd);
                    const auto cut = envelope.points.back().beats > end + 1.0e-6;
                    const auto leaves = cut ? gainOfDb (envelopeDb (envelope, end, laws)) : lastValue (envelope);

                    if (envelope.target.what == Parameter::volume)
                        held.volume = leaves;
                    else if (envelope.target.what == Parameter::send && envelope.target.sendIndex >= 0
                               && static_cast<std::size_t> (envelope.target.sendIndex) < held.sends.size())
                        held.sends[static_cast<std::size_t> (envelope.target.sendIndex)] = leaves;
                    else if (envelope.target.what == Parameter::active)
                        held.active = switchAt (envelope, end) >= 0.5;
                }
            }

            //==================================================================
            /*  A MIDI CLIP LAUNCHED (namespace draft §121, BDV): each of its
                controller curves landed on the mappings it feeds, as a move on
                what they move - the same move a carrier clip makes - and sent
                out as a MIDI cue where the set maps it nowhere. */
            void midiClipFor (int sceneIndex, const Scene& scene, const Track& track, const Clip& clip, Step& step)
            {
                const auto note = [&] (Note::Kind kind, const std::string& text)
                {
                    out.notes.push_back ({ kind, sceneIndex, track.name, text });
                };

                const auto firstBeat = startBeatOf (clip);
                const auto lastBeat = clip.loopEnd;

                /*  A CLIP THAT IS NOTHING BUT ITS NAME (namespace draft §163, BPX;
                    the author, 2026-12-04, of a track of 224 such clips, each
                    named with the line the GO waits for: "They could become
                    notes at best so this information doesn't disappear"): no
                    notes and no curves, so it plays nothing in Live and was
                    nothing here. Its name is kept, under its track's, in the
                    notes of the GO its scene becomes. */
                if (clip.notes == 0 && clip.envelopes.empty())
                {
                    if (! clip.name.empty())
                        step.labels.push_back (track.name + ": " + clip.name);

                    return;
                }

                /*  ITS NOTES (2026-12-04): on a track that sends to a port, a
                    note-on cue each at the second it sounds and a note-off where
                    it ends - Go.dot has had MIDI note cues since §100, and these
                    were still left out as "a later thing" while the controllers
                    beside them came over. On a track that sends to no port they
                    play an instrument or a device of Live's, and stay out. */
                if (clip.notes > 0 && track.midiOut.channel <= 0)
                    note (Note::Kind::dropped, "\"" + clip.name + "\" holds " + std::to_string (clip.notes)
                                               + " note(s) on a track that sends to no MIDI port: they play an instrument "
                                                 "or a device of Live's, and are not imported");

                if (track.midiOut.channel > 0)
                {
                    int sounding = 0;

                    for (const auto& one : clip.noteEvents)
                    {
                        if (one.beats < firstBeat - 1.0e-9 || one.beats >= lastBeat)
                            continue;

                        const auto base = "midi:" + scene.id + ":" + track.id + ":note:" + std::to_string (sounding++);

                        MidiOut on;
                        on.key = base;
                        on.scene = sceneIndex;
                        on.type = "noteOn";
                        on.name = (clip.name.empty() ? std::string ("MIDI") : clip.name) + " note " + std::to_string (one.key);
                        on.port = track.midiOut.port;
                        on.channel = track.midiOut.channel;
                        on.controller = one.key;
                        on.from = on.to = one.velocity;
                        on.wait = std::max (0.0, (one.beats - firstBeat) / beatsPerRealSecond);

                        auto off = on;
                        off.key = base + ":off";
                        off.type = "noteOff";
                        off.name += " off";
                        off.from = off.to = 0;
                        off.wait = on.wait + std::max (0.0, std::min (one.duration, lastBeat - one.beats) / beatsPerRealSecond);

                        step.midi.push_back (std::move (on));
                        step.midi.push_back (std::move (off));
                    }

                    if (sounding > 0)
                        note (Note::Kind::info, "\"" + clip.name + "\" plays " + std::to_string (sounding) + " note(s) on \""
                                                + track.midiOut.port + "\": a note-on cue each at the second it sounds, and "
                                                  "its note-off" + (clip.loopOn ? " - the clip loops in Live, and its first "
                                                                                  "pass is what is sent" : ""));

                    if (sounding < clip.notes)
                        note (Note::Kind::dropped, "\"" + clip.name + "\" holds " + std::to_string (clip.notes - sounding)
                                                   + " note(s) outside the part of the clip that plays, or switched off: "
                                                     "not sent, as Live does not send them");
                }

                if (track.midiOut.channel <= 0)
                {
                    if (std::any_of (clip.envelopes.begin(), clip.envelopes.end(), moves))
                        note (Note::Kind::dropped, "\"" + clip.name + "\" moves controllers, and the track sends to no "
                                                   "MIDI port: they go nowhere");
                    return;
                }

                std::map<std::string, Clip> movesByTrack;   // the target track's Id to the clip of moves on it
                const auto startBeat = firstBeat;

                for (const auto& envelope : clip.envelopes)
                {
                    const auto cc = controllerOf (envelope);

                    if (cc < 0)
                    {
                        if (moves (envelope))
                            note (Note::Kind::dropped, "\"" + clip.name + "\" moves " + (envelope.target.path.empty()
                                                         ? std::string ("a controller the set does not name") : envelope.target.path)
                                                       + ", which the import does not send");
                        continue;
                    }

                    bool landed = false;

                    for (const auto& mapping : set.mappings)
                    {
                        if (mapping.note || mapping.channel != track.midiOut.channel || mapping.number != cc)
                            continue;

                        landed = true;
                        auto& synthetic = movesByTrack[mapping.target.trackId];

                        if (synthetic.envelopes.empty())
                        {
                            synthetic.name = clip.name;
                            synthetic.loopStart = clip.loopStart;
                            synthetic.loopEnd = clip.loopEnd;
                            synthetic.startRelative = clip.startRelative;
                            synthetic.loopOn = clip.loopOn;
                            synthetic.currentStart = clip.currentStart;
                            synthetic.currentEnd = clip.currentEnd;
                            synthetic.warped = true;
                        }

                        Envelope moved;
                        moved.target = mapping.target;
                        moved.switches = mapping.target.what == Parameter::active;

                        for (const auto& point : envelope.points)
                            moved.points.push_back ({ point.beats, controllerValue (point.value, mapping) });

                        synthetic.envelopes.push_back (std::move (moved));

                        if (mapping.target.what == Parameter::volume || mapping.target.what == Parameter::send
                              || mapping.target.what == Parameter::device)
                            note (Note::Kind::approximated, "\"" + clip.name + "\" sends controller " + std::to_string (cc)
                                                            + " to \"" + nameOf (mapping.target.trackId) + "\": its values "
                                                              "are taken along the provisional controller law, 0 dB at 109 "
                                                              "(BDW)");
                    }

                    if (landed)
                        continue;

                    /*  SENT OUT, in case something outside listens (BDV) - AS THE
                        CURVE IS DRAWN (2026-12-04): its value as the clip starts,
                        then each change where it happens. A step is a value sent
                        at its second, a slope a fade from where it starts. The
                        whole curve used to be one fade from its first value to
                        its last over the clip, so a switch drawn "nought, then
                        127 at fourteen seconds" - a desk's mute - crept up from
                        the GO and crossed the desk's threshold seven seconds
                        early. */
                    const auto valueOf7 = [] (double value)
                    {
                        return static_cast<int> (std::clamp (std::round (value), 0.0, 127.0));
                    };

                    const auto& points = envelope.points;
                    int pieces = 0;

                    const auto send = [&] (double beat, int from, int to, double beats)
                    {
                        MidiOut sent;
                        sent.key = "midi:" + scene.id + ":" + track.id + ":" + std::to_string (cc)
                                     + (pieces == 0 ? std::string() : ":" + std::to_string (pieces));
                        sent.scene = sceneIndex;
                        sent.name = (clip.name.empty() ? std::string ("MIDI") : clip.name) + " CC " + std::to_string (cc);
                        sent.port = track.midiOut.port;
                        sent.channel = track.midiOut.channel;
                        sent.controller = cc;
                        sent.from = from;
                        sent.to = to;
                        sent.seconds = std::max (0.0, beats / beatsPerRealSecond);
                        sent.wait = std::max (0.0, (beat - startBeat) / beatsPerRealSecond);

                        if (! std::isfinite (sent.seconds))
                            sent.seconds = 0.0;

                        if (! std::isfinite (sent.wait))
                            sent.wait = 0.0;

                        ++pieces;
                        step.midi.push_back (std::move (sent));
                    };

                    auto now = valueOf7 (envelopeValue (envelope, startBeat));
                    send (startBeat, now, now, 0.0);

                    for (std::size_t at = 1; at < points.size(); ++at)
                    {
                        const auto& a = points[at - 1];
                        const auto& b = points[at];

                        if (b.beats <= startBeat || b.beats > lastBeat)
                            continue;

                        const auto to = valueOf7 (b.value);

                        if (to == now)
                            continue;

                        const auto from = std::max (a.beats, startBeat);

                        if (b.beats - from < 1.0e-6)
                            send (b.beats, to, to, 0.0);
                        else
                            send (from, now, to, b.beats - from);

                        now = to;
                    }

                    note (Note::Kind::info, "\"" + clip.name + "\" sends controller " + std::to_string (cc) + " on channel "
                                            + std::to_string (track.midiOut.channel) + " to nothing the set maps: sent out as "
                                            + (pieces == 1 ? std::string ("a MIDI cue") : std::to_string (pieces) + " MIDI cues, "
                                                                                          "one a change, each at its second,")
                                            + " on \"" + track.midiOut.port + "\", in case something outside listens (BDV)");
                }

                if (! movesByTrack.empty() && loopbackSaid.insert (track.id).second)
                    note (Note::Kind::info, "its controllers land on the set's own mappings over \"" + track.midiOut.port
                                            + "\": taken for a loopback Live reads back, which the set does not say (BDX)");

                for (auto& [targetId, synthetic] : movesByTrack)
                {
                    const auto* target = graph.track (targetId);

                    if (target == nullptr)
                        continue;

                    launching = track.id;

                    for (auto& fade : fadesFor (sceneIndex, scene, *target, synthetic))
                        step.fades.push_back (std::move (fade));

                    launching.clear();
                }
            }

            //==================================================================
            void walkScenes()
            {
                int number = 0;

                for (std::size_t sceneIndex = 0; sceneIndex < set.scenes.size(); ++sceneIndex)
                {
                    const auto index = static_cast<int> (sceneIndex);

                    if (! options.scenes.empty() && options.scenes.count (index) == 0)
                        continue;

                    const auto& scene = set.scenes[sceneIndex];

                    /*  THE TEMPO FROM HERE ON (BDR), set even by a scene that
                        launches nothing: a night fires it, and Live keeps it. */
                    const auto tempoBefore = beatsPerRealSecond;

                    if (scene.tempoEnabled && std::isfinite (scene.tempo) && scene.tempo > 0.0)
                        beatsPerRealSecond = scene.tempo / 60.0;

                    const auto tempoChanges = ! same (beatsPerRealSecond, tempoBefore, 1.0e-6);

                    if (tempoChanges)
                        out.notes.push_back ({ Note::Kind::info, index, {}, "the scene sets the tempo to "
                                               + osc::formatDouble (scene.tempo) + ": a tempo cue leads the GO, what it "
                                               "launches is stretched to it, and a warped sound still playing is "
                                               "re-stretched (BDR, §122)" });

                    /*  AND THE BAR (BEG): a scene's time signature, from here on,
                        as Live keeps it. */
                    const auto signatureBefore = signature;

                    if (scene.timeSignatureEnabled)
                        signature = scene.timeSignature;

                    const auto barChanges = wholeBeatsPerBar (signature) != wholeBeatsPerBar (signatureBefore);

                    if (! (signature == signatureBefore))
                        out.notes.push_back ({ barChanges && ! same (signature.beatsPerBar(), std::round (signature.beatsPerBar()))
                                                 ? Note::Kind::approximated : Note::Kind::info,
                                               index, {}, "the scene sets the time signature to "
                                               + std::to_string (signature.numerator) + "/" + std::to_string (signature.denominator)
                                               + ": a bar of " + osc::formatDouble (signature.beatsPerBar()) + " beats"
                                               + (same (signature.beatsPerBar(), std::round (signature.beatsPerBar()))
                                                    ? std::string() : ", which the grid counts as "
                                                                        + std::to_string (wholeBeatsPerBar (signature))
                                                                        + " - it holds whole beats")
                                               + (barChanges ? ", set by the GO's tempo cue (BEG)" : std::string (", the same bar")) });

                    /*  A SCENE THAT ONLY SETS A TEMPO OR A BAR is a GO once Go.dot
                        has a grid (§122): its tempo cue moves the bars for what
                        follows. */
                    if (! sceneDoesSomething (set, index) && ! tempoChanges && ! barChanges)
                        continue;

                    Step step;
                    step.scene = index;
                    step.sceneId = scene.id;
                    step.name = scene.name;
                    step.notes = scene.annotation;
                    step.colour = scene.colour;
                    step.tempo = tempoChanges ? scene.tempo : 0.0;
                    step.beatsPerBar = barChanges ? wholeBeatsPerBar (signature) : 0;

                    if (scene.followAction)
                        out.notes.push_back ({ Note::Kind::dropped, index, {}, "the scene has a follow action, which is "
                                               "not imported: a GO in Go.dot is a person's" });

                    /*  WHAT IS LAUNCHED HERE, by track: each clip with the beat it
                        starts from - a carrier launched with its sound is read
                        against that sound's beats. */
                    std::map<std::string, std::pair<const Clip*, double>> launchedHere;

                    for (const auto& track : set.tracks)
                    {
                        if (sceneIndex >= track.slots.size() || ! track.slots[sceneIndex].clip.has_value())
                            continue;

                        const auto& clip = *track.slots[sceneIndex].clip;

                        if (clip.deactivated)
                        {
                            out.notes.push_back ({ Note::Kind::dropped, index, track.name, "the clip \"" + clip.name
                                                   + "\" is deactivated in Live, and is not imported" });
                            continue;
                        }

                        launchedHere[track.id] = { &clip, startBeatOf (clip) };
                    }

                    movesHere.clear();
                    heldBefore = state.held;
                    callOffWaiting (index, scene, launchedHere, step);

                    /*  THE MIDI CLIPS FIRST (BDV): what they move - a fader, an
                        activator - is where the sounds launched here and the
                        live inputs fired here read the mixer from. */
                    for (const auto& track : set.tracks)
                        if (track.kind == Track::Kind::midi)
                            if (const auto launched = launchedHere.find (track.id); launched != launchedHere.end())
                                midiClipFor (index, scene, track, *launched->second.first, step);

                    //  --- Sounds first: they decide what the carriers fold into ----
                    std::set<std::string> carriersFolded;

                    /*  A LIVE INPUT NOT YET RUNNING, its track on, is fired here
                        (BDU) - with the clip launched on it, when there is one. */
                    for (const auto& track : set.tracks)
                    {
                        if (! isLive (track) || state.playing.count (track.id) != 0 || ! state.held.at (track.id).active)
                            continue;

                        const auto launched = launchedHere.find (track.id);
                        step.sounds.push_back (liveFor (index, scene, track,
                                                        launched != launchedHere.end() ? launched->second.first : nullptr,
                                                        launchedHere));

                        if (launched != launchedHere.end())
                            carriersFolded.insert (track.id);
                    }

                    for (const auto& track : set.tracks)
                    {
                        if (track.kind != Track::Kind::audio || isCarrier (track))
                            continue;

                        if (sceneIndex >= track.slots.size())
                            continue;

                        const auto& slot = track.slots[sceneIndex];
                        const auto launched = launchedHere.find (track.id);

                        /*  A NEW CLIP OR A STOP BUTTON ends what the track plays. */
                        if (launched != launchedHere.end() || slot.hasStop)
                        {
                            if (const auto playing = state.playing.find (track.id); playing != state.playing.end())
                            {
                                StopOut stop;
                                stop.key = "stop:" + scene.id + ":" + track.id;
                                stop.scene = index;
                                stop.target = playing->second;
                                stop.name = "Stop " + state.sounds.at (playing->second)->name;
                                step.stops.push_back (std::move (stop));
                                state.playing.erase (playing);
                            }
                        }

                        if (launched == launchedHere.end())
                            continue;

                        if (! state.held.at (track.id).active)
                        {
                            out.notes.push_back ({ Note::Kind::dropped, index, track.name, "the track is switched off "
                                                   "in Live; its clip is not imported" });
                            continue;
                        }

                        const auto& clip = *launched->second.first;
                        step.sounds.push_back (soundFor (index, scene, track, clip, launchedHere));

                        //  And the fade its launch made, when it loops under a carrier.
                        for (auto& fade : shaped)
                            step.fades.push_back (std::move (fade));

                        shaped.clear();

                        for (const auto& other : set.tracks)
                            if (isCarrier (other) && feeds (track, other) && launchedHere.count (other.id) != 0)
                                carriersFolded.insert (other.id);
                    }

                    //  --- Then carriers launched without their sound: fades ------
                    for (const auto& track : set.tracks)
                    {
                        if (! isCarrier (track) || launchedHere.count (track.id) == 0)
                            continue;

                        const auto& clip = *launchedHere.at (track.id).first;

                        if (carriersFolded.count (track.id) != 0)
                        {
                            /*  THE OTHERS THROUGH IT ARE STILL ITS TO MOVE (audit
                                2026-12-27, import-6): the sound launched here has the
                                curve, and those already playing had neither the fade
                                nor the stop. The one launched here is not among them
                                yet - it is registered with the step. */
                            if (anyPlayingThrough (track))
                                for (auto& fade : fadesFor (index, scene, track, clip))
                                    step.fades.push_back (std::move (fade));
                            else
                                hold (track.id, clip);

                            continue;
                        }

                        for (auto& fade : fadesFor (index, scene, track, clip))
                            step.fades.push_back (std::move (fade));
                    }

                    //  --- And the ways out of what still plays, as all of them leave the mixer --
                    waysOut (index, scene, step);

                    //  --- A tempo change re-stretches what is still playing (BDR) --
                    if (tempoChanges)
                    {
                        for (const auto& [trackId, key] : state.playing)
                        {
                            auto* sound = state.sounds.at (key);

                            if (sound->beatsPerFileSecond <= 0.0)
                                continue;

                            const auto rate = beatsPerRealSecond / sound->beatsPerFileSecond;
                            const auto was = state.rate.count (key) != 0 ? state.rate.at (key) : sound->rate;

                            if (std::abs (rate - was) <= 0.001)
                                continue;

                            FadeOut fade;
                            fade.key = "tempo:" + scene.id + ":" + trackId;
                            fade.scene = index;
                            fade.target = key;
                            fade.name = "Tempo " + osc::formatDouble (scene.tempo) + " - " + sound->name;
                            fade.duration = laws.sampleSeconds;
                            fade.levelDb = state.fadedLevel.count (key) != 0 ? state.fadedLevel.at (key) : sound->levelDb;
                            fade.rate = rate;
                            step.fades.push_back (std::move (fade));
                            state.rate[key] = rate;

                            out.notes.push_back ({ Note::Kind::info, index, sound->trackName, "\"" + sound->name
                                                   + "\" is still playing when the tempo changes: Live re-stretches it, "
                                                     "so a speed fade takes it to "
                                                   + osc::formatDouble (std::round (rate * 1000.0) / 1000.0)
                                                   + " of its speed (BDR)" });
                        }
                    }

                    if (step.empty() && step.tempo <= 0.0 && step.beatsPerBar <= 0)
                    {
                        /*  A scene that holds only a name makes no GO: the name
                            is kept in the report, where nothing is lost. */
                        for (const auto& label : step.labels)
                            out.notes.push_back ({ Note::Kind::info, index, {}, "the scene holds nothing but the name of a "
                                                   "clip - \"" + label + "\" - and makes no GO: the name is kept here" });

                        continue;
                    }

                    //  And where it makes one, its clips' names are the last lines of the GO's notes (BPX).
                    for (const auto& label : step.labels)
                        step.notes += (step.notes.empty() ? "" : "\n") + label;

                    step.number = ++number;

                    /*  REGISTER THE SOUNDS where the next scenes will find them.
                        Pointers into the step that is about to move into the
                        walk's list are taken after it has moved. */
                    out.steps.push_back (std::move (step));
                    auto& kept = out.steps.back();

                    for (auto& sound : kept.sounds)
                    {
                        state.playing[sound.trackId] = sound.key;
                        state.sounds[sound.key] = &sound;
                        state.rate[sound.key] = sound.rate;

                        //  A live input fired with no clip leaves its mixer where it stood.
                        if (const auto launched = launchedHere.find (sound.trackId); launched != launchedHere.end())
                            hold (sound.trackId, *launched->second.first);
                    }
                }
            }

            /*  THE DCAS AND THE HANDS (QN, QO). */
            void readHands()
            {
                const auto control = [] (const Mapping& mapping)
                {
                    return (mapping.note ? "note " : "CC ") + std::to_string (mapping.number) + ", channel "
                             + std::to_string (mapping.channel);
                };

                for (const auto& mapping : set.mappings)
                {
                    const auto& target = mapping.target;
                    const auto trackName = nameOf (target.trackId);
                    Hand hand;
                    hand.control = control (mapping);

                    /*  DRIVEN BY THE SET'S OWN MIDI CLIPS (§121, BDY): no hand,
                        no DCA - a row of its own, saying what the clips do. */
                    if (fedByClip (mapping))
                    {
                        hand.moved = target.what == Parameter::volume ? "the volume of \"" + trackName + "\""
                                   : target.what == Parameter::send   ? "a send from \"" + trackName + "\""
                                   : target.what == Parameter::active ? "the track activator of \"" + trackName + "\""
                                   : target.what == Parameter::device ? target.deviceKind + " " + target.path + " on \"" + trackName + "\""
                                   : target.what == Parameter::pan    ? "the pan of \"" + trackName + "\""
                                                                      : "a parameter of \"" + trackName + "\"";
                        hand.goDot = target.what == Parameter::volume ? "a fade on each sound it reaches, and the value held for "
                                                                        "the GOs after (BDV)"
                                   : target.what == Parameter::send   ? "a move of that send on each sound it reaches (BDV)"
                                   : target.what == Parameter::active ? "its sounds muted and unmuted - a mic cue fired "
                                                                        "when first switched on (BDV)"
                                   : target.what == Parameter::device ? (target.deviceKind == "Eq8" ? "an EQ move (BDV)"
                                                                                                    : "nothing: Go.dot has no "
                                                                                                      "equivalent for the device")
                                                                      : "nothing";
                        out.clipFed.push_back (std::move (hand));
                        continue;
                    }

                    switch (target.what)
                    {
                        case Parameter::volume:
                            hand.moved = "the volume of \"" + trackName + "\"";
                            hand.goDot = "the DCA \"" + trackName + "\" on a DCA strip: its trim rides every cue "
                                         "from that track, as the fader rode the track";
                            out.dcas[target.trackId] = trackName;
                            break;

                        case Parameter::send:
                        {
                            const auto key = "return:" + std::to_string (target.sendIndex);
                            const auto* mix = mixNamed (key);
                            hand.moved = "the send from \"" + trackName + "\" to \"" + mixNameOf (key) + "\"";
                            hand.goDot = "the D700's Send page on the aimed cue, the \"" + mixNameOf (key)
                                           + "\" rotary - under the lock a ride heard and not saved"
                                           + (mix != nullptr && mix->aux ? std::string (" (an aux)") : std::string());
                            break;
                        }

                        case Parameter::device:
                            hand.moved = target.deviceKind + " " + target.path + " on \"" + trackName + "\"";
                            hand.goDot = target.deviceKind == "Eq8"
                                           ? "the D700's EQ page on the aimed cue"
                                           : "nothing: Go.dot has no equivalent for the device";
                            break;

                        case Parameter::pan:
                            hand.moved = "the pan of \"" + trackName + "\"";
                            hand.goDot = "the D700's Pan page on the aimed cue (namespace draft 113)";
                            break;

                        case Parameter::active:
                            hand.moved = "the track activator of \"" + trackName + "\" - its sounds on and off";
                            hand.goDot = "nothing of its own: a cue's GO and its stop, or Esc, are where Go.dot "
                                         "switches a sound (namespace draft 121, BEA)";
                            break;

                        case Parameter::modulation:
                        case Parameter::otherModulation:
                        case Parameter::controller:
                        case Parameter::unknown:
                            hand.moved = "a parameter of \"" + trackName + "\" the import does not read";
                            hand.goDot = "nothing";
                            break;
                    }

                    out.hands.push_back (std::move (hand));
                }

                if (set.fireScene.has_value())
                    out.hands.push_back ({ control (*set.fireScene), "fire the selected scene", "GO" });
                if (set.sceneUp.has_value())
                    out.hands.push_back ({ control (*set.sceneUp), "select the scene above", "the standby arrow up" });
                if (set.sceneDown.has_value())
                    out.hands.push_back ({ control (*set.sceneDown), "select the scene below", "the standby arrow down" });

                /*  A KEY ON A SCENE ITSELF (§121, BEA): the GO it would fire. A
                    MIDI trigger on that cue does the same, and is not written -
                    the controller arrives knowing nothing (QO, PRD §4.9). */
                for (std::size_t at = 0; at < set.scenes.size(); ++at)
                {
                    const auto& scene = set.scenes[at];

                    if (! scene.key.has_value())
                        continue;

                    const auto step = std::find_if (out.steps.begin(), out.steps.end(), [at] (const Step& one)
                    {
                        return one.scene == static_cast<int> (at);
                    });

                    out.hands.push_back ({ control (*scene.key),
                                           "launches scene " + std::to_string (at + 1)
                                             + (scene.name.empty() ? std::string() : " \"" + scene.name + "\""),
                                           step != out.steps.end()
                                             ? "a GO from cue " + std::to_string (step->number) + " - a MIDI trigger on it "
                                               "would do the same, and is not written (QO)"
                                             : "nothing: the scene is not imported" });
                }

                for (const auto& hand : out.hands)
                    out.notes.push_back ({ Note::Kind::info, -1, {}, hand.control + ": " + hand.moved + " - in Go.dot, "
                                                                     + hand.goDot });

                /*  A SOUND FROM A TRACK WHOSE FADER A HAND RODE answers to its DCA,
                    and where its clip also drew that fader the drawing is kept:
                    the import takes the set as it is stopped, not as a night runs
                    it (the author, QW) - a hand taking over in Live is the show,
                    and the DCA is the hand. Said, so the operator knows where the
                    level starts. */
                for (auto& step : out.steps)
                    for (auto& sound : step.sounds)
                        if (out.dcas.count (sound.trackId) != 0)
                        {
                            sound.dcaTrack = sound.trackId;

                            if (! sound.levelLane.empty())
                                out.notes.push_back ({ Note::Kind::info, sound.scene, sound.trackName,
                                                       "\"" + sound.name + "\" has its fader drawn in Live and a hand "
                                                       "on it too: the drawing is imported, as the set is when stopped, "
                                                       "and the DCA is the hand - its lane starts at "
                                                       + osc::formatDouble (std::round (sound.levelLane.front().db * 10.0) / 10.0)
                                                       + " dB, so a DCA at 0 dB plays the drawing (QW)" });
                        }
            }

            /*  THE RESTING VALUES A HAND MAY HAVE LEFT (QP): a track's volume or
                send mapped to a control, used where no envelope covers it. */
            void flagResting()
            {
                for (const auto& mapping : set.mappings)
                {
                    const auto& target = mapping.target;

                    if ((target.what != Parameter::volume && target.what != Parameter::send) || fedByClip (mapping))
                        continue;

                    const auto* mapped = graph.track (target.trackId);

                    if (mapped == nullptr)
                        continue;

                    bool covered = true;

                    for (const auto& step : out.steps)
                        for (const auto& sound : step.sounds)
                            if (sound.trackId == target.trackId)
                            {
                                /*  TWO TRACKS CAN CARRY ONE ID in a set that was damaged or edited by
                                    hand, and `mapped` is the first of them: its slot for this scene may
                                    be absent or empty. No clip found is no envelope found. */
                                const auto at = static_cast<std::size_t> (sound.scene);
                                const auto* clip = at < mapped->slots.size() && mapped->slots[at].clip.has_value()
                                                     ? &*mapped->slots[at].clip : nullptr;

                                if (clip == nullptr || envelopeOn (*clip, target.trackId, target.what, target.sendIndex) == nullptr)
                                    covered = false;
                            }

                    if (! covered)
                        out.notes.push_back ({ Note::Kind::approximated, -1, mapped->name,
                                               "a hand rode " + std::string (target.what == Parameter::volume ? "its fader" : "a send")
                                               + ", and some of its clips have no envelope on it: the value the set was "
                                               "saved with is used there, which may be where a hand left it "
                                               "(namespace draft §29, QP)" });
                }
            }

            /*  A LIVE INPUT NO SCENE SWITCHED ON (BDU): saved off, and no clip
                of the set turns it on - a hand does, on the night, or nobody.
                No mic cue is made, and the report says so. */
            void noteLivesNeverFired()
            {
                for (const auto& track : set.tracks)
                {
                    if (! isLive (track) || state.playing.count (track.id) != 0)
                        continue;

                    const auto hand = std::any_of (set.mappings.begin(), set.mappings.end(), [&track] (const Mapping& mapping)
                    {
                        return mapping.target.trackId == track.id && mapping.target.what == Parameter::active;
                    });

                    out.notes.push_back ({ Note::Kind::dropped, -1, track.name, "a live input saved switched off, which no "
                                           "scene switches on" + std::string (hand ? " - a hand does, on the night" : "")
                                           + ": no mic cue is made for it; add one if the night needs it (BDU)" });
                }
            }

            void noteTheSet()
            {
                /*  THE SET'S BAR (BEG), the show's `sync/beatsPerBar`: said when
                    it is not a whole number of beats. */
                if (const auto bar = set.timeSignature.beatsPerBar(); ! same (bar, std::round (bar)))
                    out.notes.push_back ({ Note::Kind::approximated, -1, {}, "the set is in "
                                           + std::to_string (set.timeSignature.numerator) + "/"
                                           + std::to_string (set.timeSignature.denominator) + ", a bar of "
                                           + osc::formatDouble (bar) + " beats, which the show's grid counts as "
                                           + std::to_string (wholeBeatsPerBar (set.timeSignature))
                                           + " - it holds whole beats (BEG)" });

                if (set.arrangementClips > 0)
                    out.notes.push_back ({ Note::Kind::dropped, -1, {}, std::to_string (set.arrangementClips)
                                           + " clip(s) in Arrangement view are not imported: Session view only" });

                for (const auto& problem : set.problems)
                    out.notes.push_back ({ Note::Kind::dropped, -1, {}, problem });
            }

            /*  Once the scenes are walked, so the line can say how many cues
                played through each (namespace draft §163). */
            void noteMaxDevices()
            {
                /*  A MAX FOR LIVE DEVICE, wherever it sits (§121, BEA): said once
                    for the set, since the group it is on may be on no path a
                    sound takes - Sturbzep's sits on a group whose output is None. */
                for (const auto& track : set.tracks)
                    for (const auto& device : track.devices)
                        if (device.kind.rfind ("MxDevice", 0) == 0)
                        {
                            const auto played = maxDeviceCues.find (&device);
                            const auto cues = played != maxDeviceCues.end() ? played->second : 0;

                            out.notes.push_back ({ Note::Kind::dropped, -1, track.name, "a Max for Live device, "
                                                   + (device.name.empty() ? device.kind : device.name)
                                                   + ", is not imported: Go.dot has no Max"
                                                   + (cues > 0 ? " - " + std::to_string (cues) + " cue(s) played through it: each "
                                                                 "is flagged and says so in its notes, and is to be checked "
                                                                 "against what the device did"
                                                               : std::string()) });
                        }
            }
        };
    }

    //==========================================================================
    Walk walk (const LiveSet& set, const WalkOptions& options)
    {
        Walker walker (set, options);
        walker.noteTheSet();
        walker.walkScenes();
        walker.noteMaxDevices();
        walker.readHands();
        walker.flagResting();
        walker.noteLivesNeverFired();
        return std::move (walker.out);
    }
}

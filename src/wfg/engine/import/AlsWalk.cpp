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
#include <tuple>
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

        /*  ONE FACTOR OF A PATH: a track's volume, or one of its sends - or, of what
            a clip moves, its switch. */
        struct Term
        {
            std::string trackId;
            Parameter what = Parameter::volume;
            int send = -1;

            bool operator== (const Term& other) const
            {
                return trackId == other.trackId && what == other.what && send == other.send;
            }

            bool operator< (const Term& other) const
            {
                return std::tie (trackId, what, send) < std::tie (other.trackId, other.what, other.send);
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
            (QU's third law): a track's volume and sends in decibels, by track Id,
            the bottom of a fader as -70. */
        struct Held
        {
            double volumeDb = 0.0;
            std::vector<double> sendsDb;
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
                const auto apart = movedApart();

                for (auto& mix : mixes)
                    if (mix.direct && apart.count (mix.key) != 0)
                    {
                        mix.direct = false;
                        notes.push_back ({ Note::Kind::info, -1, mix.name, "a clip moves a fader or a switch on the way to its outputs, "
                                           "and what goes there is heard another way too: they are a mix the cues send "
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

            /*  THE DIRECT OUTS WHOSE WAY A CLIP MOVES AND ANOTHER WAY DOES NOT CROSS. A
                direct out plays at the cue's level, so what moves on the way to it has to
                be on every way the sound has. Asked of every sound and every way out of it
                (audit 2027-01-02, C30), and not only of a send on the track before: a
                microphone's own send before the fader, a group two further down the chain,
                a group's own send before its fader. What moves is a fader, a send or a
                switch some clip has a curve on, its own or by a controller mapped there; what
                only a hand rides is a DCA's or a page's. */
            std::set<std::string> movedApart() const
            {
                std::set<Term> moved;
                std::set<std::pair<int, std::string>> sent;      // the channel and the controller of every MIDI clip's curve

                for (const auto& track : set.tracks)
                    if (track.kind == Track::Kind::midi)
                        for (const auto& slot : track.slots)
                            if (slot.clip.has_value())
                                for (const auto& envelope : slot.clip->envelopes)
                                    if (envelope.target.what == Parameter::controller)
                                        sent.insert ({ track.midiOut.channel, envelope.target.path });

                for (const auto* tracks : { &set.tracks, &set.returns })
                    for (const auto& track : *tracks)
                        for (const auto& slot : track.slots)
                            if (slot.clip.has_value())
                                for (const auto& envelope : slot.clip->envelopes)
                                    if (! envelope.target.relative)
                                        moved.insert ({ envelope.target.trackId, envelope.target.what,
                                                        envelope.target.what == Parameter::send ? envelope.target.sendIndex : -1 });

                for (const auto& mapping : set.mappings)
                    if (! mapping.note && sent.count ({ mapping.channel, std::to_string (mapping.number) }) != 0)
                        moved.insert ({ mapping.target.trackId, mapping.target.what,
                                        mapping.target.what == Parameter::send ? mapping.target.sendIndex : -1 });

                const auto isMoved = [&moved] (const Term& term) { return moved.count (term) != 0; };
                const auto switchOf = [] (const Term& term) { return Term { term.trackId, Parameter::active, -1 }; };

                //  Heard as the set was saved, or for some clip to open.
                const auto isAWay = [&] (const Path& path)
                {
                    const auto* mix = mixOf (path.mix);

                    return mix != nullptr && (mix->pair >= 0 || mix->aux) && std::all_of (path.terms.begin(), path.terms.end(), [&] (const Term& term)
                    {
                        const auto* on = track (term.trackId);

                        if (on == nullptr || ! (on->active || isMoved (switchOf (term))))
                            return false;

                        const auto gain = term.what == Parameter::volume ? on->volume
                                        : term.send >= 0 && static_cast<std::size_t> (term.send) < on->sends.size()
                                            ? on->sends[static_cast<std::size_t> (term.send)] : 0.0;
                        return isMoved (term) || decibels (gain, laws) > laws.floorDb + 0.01;
                    });
                };

                std::set<std::string> apart;

                for (const auto& sounding : set.tracks)
                {
                    //  One that listens with its monitoring In plays no clip: an input of the interface is the sound there.
                    if (sounding.kind != Track::Kind::audio
                          || (sounding.monitoring == Track::Monitoring::in && sounding.input.kind != Routing::Kind::external))
                        continue;

                    std::vector<Path> every;
                    paths (sounding.id, {}, every, 0);
                    std::erase_if (every, [&] (const Path& path) { return ! isAWay (path); });

                    for (const auto& way : every)
                    {
                        const auto* mix = mixOf (way.mix);

                        if (! mix->direct || apart.count (way.mix) != 0)
                            continue;

                        const auto misses = [&] (const Path& other)
                        {
                            return std::any_of (way.terms.begin(), way.terms.end(), [&] (const Term& term)
                            {
                                const auto isOn = [&term] (const Term& one) { return one == term; };
                                const auto isThrough = [&term] (const Term& one) { return one.trackId == term.trackId; };
                                return (isMoved (term) && std::none_of (other.terms.begin(), other.terms.end(), isOn))
                                         || (isMoved (switchOf (term)) && std::none_of (other.terms.begin(), other.terms.end(), isThrough));
                            });
                        };

                        if (std::any_of (every.begin(), every.end(), misses))
                            apart.insert (way.mix);
                    }
                }

                return apart;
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
        void thinInto (const std::vector<CurvePoint>& points, std::size_t first, std::size_t last, double tolerance,
                       std::vector<bool>& keep)
        {
            const auto clamp = [] (double db) { return std::max (db, -60.0); };

            /*  WHAT IS LEFT TO LOOK AT, in a list and not in calls within calls: a curve
                recorded as a zigzag that dies away goes as deep as it has points, and six
                thousand of them were more than a stack holds (second reading 2026-12-28).
                And no longer than `mostLooks`: past that, what is left is kept as it is. */
            constexpr std::size_t mostLooks = 20000000;
            std::size_t looks = 0;
            std::vector<std::pair<std::size_t, std::size_t>> left { { first, last } };

            while (! left.empty())
            {
                const auto [from, to] = left.back();
                left.pop_back();

                if (to <= from + 1)
                    continue;

                looks += to - from;

                if (looks > mostLooks)
                {
                    for (auto at = from + 1; at < to; ++at)
                        keep[at] = true;

                    continue;
                }

                const auto& a = points[from];
                const auto& b = points[to];
                const auto span = b.seconds - a.seconds;

                double worst = 0.0;
                auto worstAt = from;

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
                    left.push_back ({ from, worstAt });
                    left.push_back ({ worstAt, to });
                }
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
            std::map<std::string, Held> held;               ///< track Id to where its mixer stands
            std::map<std::string, double> rate;             ///< a sound's key to the speed it plays at now (BDR)

            /*  WHAT A SOUND'S LEVEL STANDS ON (2026-12-04): the faders every path
                it is heard by crosses, and the cue's level with their decibels
                summing to `sumDb`. Its level later is `baseDb + (their sum now -
                sumDb)` - where the sound IS, whatever fades came before. The fades
                used to be reckoned from the cue's first level each time, so a
                second one started by jumping back to it: a drone taken 5 dB down by
                one scene leapt 5 dB up as the next began its fade out. `buried`: its
                lane ends in silence, which no level lifts. */
            /*  ONE CURVE OF A SOUND'S OWN TIME, as the scenes after its launch find it. */
            struct Found
            {
                double db = 0.0;            ///< where it is for most of the sound: in a sum with another way
                double upDb = 0.0;          ///< the same, above the bottom if it ever is: where nothing else is heard beside it
                double endsDb = 0.0;        ///< and where it ends
                bool goesOn = false;        ///< more of it is to come than a rest
                bool wanders = false;       ///< and it is nowhere for half of the sound
                bool isLoose = false;       ///< no lane carries it: its end is a fade fired with the sound
            };

            struct Standing
            {
                std::vector<Term> common;
                double baseDb = 0.0;
                double sumDb = 0.0;
                bool buried = false;

                /*  AND WHERE A LATER SCENE FINDS THE CURVES THE SOUND ENDS WITH (audit
                    2027-01-02, C28; `foundOf`), by the mix they are read for - none for
                    the level and for a switch - until another clip takes one over. For
                    this sound alone: any other, and one launched later, finds a fader
                    where its curve ENDS. And what each send's own lane says beside its
                    row, there. */
                std::map<std::string, std::map<Term, Found>> found;
                std::map<std::string, double> lanedDb;

                const Found* foundOn (const std::string& mixKey, const Term& term) const
                {
                    const auto of = found.find (mixKey);

                    if (of == found.end())
                        return nullptr;

                    const auto one = of->second.find (term);
                    return one != of->second.end() ? &one->second : nullptr;
                }
            };

            std::map<std::string, Standing> standing;                           ///< by the sound's key

            /*  WHERE ITS LAST FADES LEAVE ITS ROWS: its level under "", each send
                under its mix. */
            std::map<std::string, std::map<std::string, double>> rows;

            /*  AND WHAT THOSE FOLLOWED, where they took any time at all: until the next
                fade of the same row, a scene may find them on their way. */
            std::map<std::string, std::map<std::string, std::vector<Term>>> unsettled;

            /*  A FADE A LATER SCENE MAY HAVE TO CALL OFF: one still waiting for its
                second, or a level's that turns back. */
            struct Flight
            {
                std::string what;           ///< "" the level, or a mix
                std::string fade, name;     ///< its key, and what it is called
                std::set<std::string> by;   ///< the tracks whose clips it is of
                bool waits = false;
                std::vector<Term> itsEnd {};    ///< of what, where it is the end of the sound itself, in silence
                std::vector<Term> toCome {};    ///< and of what it is still on its way as the later scenes are read
                std::size_t ofTerms = 0;        ///< of as many as it is of in all
            };

            std::map<std::string, std::vector<Flight>> flights;                 ///< by the sound's key
            std::set<std::string> offSaid;                                      ///< what was said to be off, once a set
            std::set<std::string> endSaid;                                      ///< and of which sounds' own ends, once a sound
            std::set<std::string> lateSaid;                                     ///< and of which a curve was left where it was

            void forget (const std::string& sound)
            {
                standing.erase (sound);
                rows.erase (sound);
                unsettled.erase (sound);
                flights.erase (sound);
            }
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
                for (const auto* tracks : { &set.tracks, &set.returns })
                    for (const auto& track : *tracks)
                    {
                        auto& held = state.held[track.id];
                        held = { decibels (track.volume, laws), {}, track.active };

                        for (const auto send : track.sends)
                            held.sendsDb.push_back (decibels (send, laws));
                    }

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
                readOpenings();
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

            //==================================================================
            /*  WHAT THE CLIPS OF THE SET MOVE OF A MIXER, read before any scene is
                walked: each fader and send some clip brings up from the bottom, and
                each track one switches on, with the scenes that do it - by the
                track's own clip, a carrier's, or a MIDI clip's whose controller is
                mapped there (audit 2026-12-27, import-7), the only way a group's is
                moved. What a sound has to be ready for, and whether what silences it
                is the end of it, are asked of this. */
            struct Opening
            {
                int scene = -1;
                std::string by;         ///< the track whose clip it is
                double peakDb = 0.0;    ///< how far up
            };

            std::map<Term, std::vector<Opening>> openings;

            static bool movesAWay (const Envelope& envelope)
            {
                return ! envelope.target.relative && ! envelope.points.empty()
                         && (envelope.target.what == Parameter::volume || envelope.target.what == Parameter::send
                               || envelope.target.what == Parameter::active);
            }

            static Term termOf (const Target& target)
            {
                return { target.trackId, target.what, target.what == Parameter::send ? target.sendIndex : -1 };
            }

            static Term switchOf (const std::string& trackId) { return { trackId, Parameter::active, -1 }; }

            //  A controller's curve as the curve of what a mapping turns it into.
            Envelope mapped (const Envelope& envelope, const Mapping& mapping) const
            {
                Envelope moved;
                moved.target = mapping.target;
                moved.switches = mapping.target.what == Parameter::active;
                moved.points.reserve (envelope.points.size());

                for (const auto& point : envelope.points)
                    moved.points.push_back ({ point.beats, controllerValue (point.value, mapping) });

                return moved;
            }

            void readOpenings()
            {
                for (std::size_t at = 0; at < set.scenes.size(); ++at)
                {
                    const auto scene = static_cast<int> (at);

                    if (! isWalked (scene))
                        continue;

                    for (const auto& track : set.tracks)
                    {
                        if (at >= track.slots.size() || ! track.slots[at].clip.has_value() || track.slots[at].clip->deactivated)
                            continue;

                        //  A loop's from where it comes round to, not from where it starts alone.
                        const auto& clip = *track.slots[at].clip;
                        const auto start = clip.loopOn ? std::min (startBeatOf (clip), clipBeats (clip, clip.loopStart)) : startBeatOf (clip);
                        const auto end = clipBeats (clip, clip.loopEnd);

                        const auto note = [&] (const Envelope& envelope)
                        {
                            if (movesAWay (envelope) && risesWithin (envelope, start, end))
                                openings[termOf (envelope.target)].push_back ({ scene, track.id, peakWithin (envelope, start, end) });
                        };

                        if (track.kind != Track::Kind::midi)
                        {
                            for (const auto& envelope : clip.envelopes)
                                if (envelope.target.trackId == track.id)
                                    note (envelope);

                            continue;
                        }

                        if (track.midiOut.channel <= 0)
                            continue;

                        for (const auto& envelope : clip.envelopes)
                            if (const auto cc = controllerOf (envelope); cc >= 0)
                                for (const auto& mapping : set.mappings)
                                    if (! mapping.note && mapping.channel == track.midiOut.channel && mapping.number == cc)
                                        note (mapped (envelope, mapping));
                    }
                }
            }

            /** Whether a clip that plays from one beat to another has a curve off the bottom, or a switch on. */
            bool risesWithin (const Envelope& envelope, double start, double end) const
            {
                const auto peak = peakWithin (envelope, start, end);
                return envelope.target.what == Parameter::active ? peak >= 0.5 : peak > laws.floorDb + 0.01;
            }

            /** The highest it is there: decibels, or one for a switch that is ever on. */
            double peakWithin (const Envelope& envelope, double start, double end) const
            {
                const auto isSwitch = envelope.target.what == Parameter::active;
                auto peak = isSwitch ? switchAt (envelope, start) : envelopeValue (envelope, start);

                for (const auto& point : envelope.points)
                    if (point.beats > start && point.beats <= end + 1.0e-9)
                        peak = std::max (peak, point.value);

                //  And as far up a slope as the end lets it: a rise drawn past it is one (audit 2027-01-02, C32).
                if (! isSwitch && std::isfinite (end) && end > start)
                    peak = std::max (peak, envelopeValue (envelope, end));

                return isSwitch ? peak : decibels (peak, laws);
            }

            /** Whether a clip launched after one scene and before another brings it up, or on, and further than this; not one of `notBy`'s. */
            bool opens (const Term& term, int after, int before, const std::string& notBy, double furtherThanDb = -1000.0) const
            {
                const auto found = openings.find (term);

                return found != openings.end()
                         && std::any_of (found->second.begin(), found->second.end(), [&] (const Opening& one)
                                         { return one.scene > after && one.scene < before && one.by != notBy && one.peakDb > furtherThanDb; });
            }

            static constexpr int never = std::numeric_limits<int>::max();

            /*  THE SCENE THAT ENDS A SOUND: the next one that launches a clip on its
                track or stops it. A live input's own clips shape it and do not
                replace it. */
            int endsAt (const Track& track, int scene) const
            {
                if (isLive (track))
                    return never;

                for (auto at = static_cast<std::size_t> (scene) + 1; at < track.slots.size() && at < set.scenes.size(); ++at)
                    if (isWalked (static_cast<int> (at)) && (track.slots[at].hasStop || (track.slots[at].clip.has_value()
                                                                                           && ! track.slots[at].clip->deactivated)))
                        return static_cast<int> (at);

                return never;
            }

            bool isWalked (int scene) const { return options.scenes.empty() || options.scenes.count (scene) != 0; }

            /*  EVERY WAY FROM A TRACK, once: the set does not change under a walk. */
            const std::vector<Path>& waysFrom (const std::string& trackId) const
            {
                if (const auto known = waysKnown.find (trackId); known != waysKnown.end())
                    return known->second;

                auto& every = waysKnown[trackId];
                graph.paths (trackId, {}, every, 0);
                return every;
            }

            mutable std::map<std::string, std::vector<Path>> waysKnown;

            bool goesThrough (const std::string& trackId, const std::string& busId) const
            {
                const auto& every = waysFrom (trackId);

                return std::any_of (every.begin(), every.end(), [&] (const Path& path)
                {
                    return returnOf (path) == busId || std::any_of (path.terms.begin(), path.terms.end(),
                                                                    [&busId] (const Term& term) { return term.trackId == busId; });
                });
            }

            //  The return a path ends in, or none.
            std::string returnOf (const Path& path) const
            {
                if (path.mix.rfind ("return:", 0) != 0)
                    return {};

                const auto at = static_cast<std::size_t> (std::atoi (path.mix.c_str() + 7));
                return at < set.returns.size() ? set.returns[at].id : std::string {};
            }

            //  Every track whose switch is on a path, the return it ends in among them.
            std::vector<std::string> switchesOn (const Path& path) const
            {
                std::vector<std::string> crossed;

                for (const auto& term : path.terms)
                    if (std::find (crossed.begin(), crossed.end(), term.trackId) == crossed.end())
                        crossed.push_back (term.trackId);

                if (auto into = returnOf (path); ! into.empty())
                    crossed.push_back (std::move (into));

                return crossed;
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

            //==================================================================
            /*  ONE CLIP'S HAND ON ONE FADER, ONE SEND OR ONE SWITCH, from the GO that
                launches it to where the clip's end cuts it (BZC): `seconds` holds
                BEATS after the GO, `db` decibels - or, for a switch, one and nought.

                THE BOTTOM OF A FADER IS TWO THINGS: -70 where a slope arrives at it
                or leaves it, which is what Live's curve is joined at, and silence
                where the curve rests on it. Both are here, one after the other, so
                that a slope keeps its slope and a rest is minus infinity. */
            struct Bend
            {
                std::vector<CurvePoint> points;
                std::vector<double> drawn;      ///< the beats Live has a point at
            };

            /** `scale` is the beats of the room one of the clip's lasts. */
            Bend bendOf (const Envelope& envelope, double start, double end, double scale) const
            {
                const auto isSwitch = envelope.target.what == Parameter::active;
                const auto byGain = ! isSwitch && laws.volume == Laws::Volume::straightInGain;
                std::vector<CurvePoint> raw;
                auto gain = envelopeValue (envelope, start);
                auto startsOnAPoint = false;

                const auto valueAt = [&] (double beats)
                {
                    const auto value = isSwitch ? switchAt (envelope, beats) : envelopeDb (envelope, beats, laws);
                    return std::isfinite (value) ? value : isSwitch ? 0.0 : laws.floorDb;
                };

                const auto add = [&] (double beats, double value, double toGain)
                {
                    //  Straight in the gain, by that law: a few points between two are the bend of it.
                    if (byGain && beats - raw.back().seconds > 1.0e-6)
                    {
                        constexpr int between = 24;
                        const auto from = raw.back().seconds;

                        for (int n = 1; n < between; ++n)
                        {
                            const auto part = static_cast<double> (n) / between;
                            raw.push_back ({ from + (beats - from) * part, decibels (gain + (toGain - gain) * part, laws) });
                        }
                    }

                    gain = toGain;
                    raw.push_back ({ beats, value });
                };

                raw.push_back ({ 0.0, valueAt (start) });

                for (const auto& point : envelope.points)
                {
                    //  Two points a rounding apart are a step, as two at one beat are.
                    const auto drawnAt = point.beats - start;
                    const auto beats = std::abs (drawnAt - raw.back().seconds) < 1.0e-6 ? raw.back().seconds : drawnAt;
                    const auto value = isSwitch ? point.value : pointDb (envelope, point.value, laws);

                    if (! std::isfinite (beats) || ! std::isfinite (value) || beats < -1.0e-9 || point.beats > end + 1.0e-9)
                        continue;

                    //  At a step it is the second, on the first beat as anywhere.
                    if (beats <= 1.0e-9)
                    {
                        raw.back() = { 0.0, value };
                        gain = point.value;
                        startsOnAPoint = true;
                    }
                    else if (beats >= raw.back().seconds)
                        add (beats, value, point.value);
                }

                //  Drawn past the clip's end: as far as the end.
                if (! envelope.points.empty() && envelope.points.back().beats > end + 1.0e-6 && std::isfinite (end - start)
                      && end - start > raw.back().seconds)
                    add (end - start, valueAt (end), envelopeValue (envelope, end));

                /*  DRAWN BY HAND IT IS A FEW POINTS, RECORDED IT IS THOUSANDS, and every
                    sound through a bus is reckoned at each of them. */
                if (! isSwitch && raw.size() > 200)
                    raw = thin (raw, laws.thinningDb * 0.5);

                Bend bend;
                bend.points.reserve (raw.size() + 2);
                bend.drawn.reserve (raw.size());

                /*  WITHIN A NUMBER THAT CAN BE RECKONED WITH: a point at beat 1e250 of a clip
                    three hundred octaves down was at no beat at all, and the level between it
                    and the one before no number (second reading 2026-12-28). */
                const auto inTheRoom = [&] (double beats)
                {
                    constexpr double most = 1.0e12;
                    const auto scaled = std::isfinite (scale) && scale > 0.0 ? beats * scale : beats;
                    return std::isfinite (scaled) ? std::clamp (scaled, 0.0, most) : most;
                };

                const auto put = [&] (double beats, double value)
                {
                    const auto at = inTheRoom (beats);
                    bend.points.push_back ({ bend.points.empty() ? at : std::max (at, bend.points.back().seconds), value });
                };

                const auto low = [&] (std::size_t at) { return raw[at].db <= laws.floorDb + 0.01; };

                for (std::size_t at = 0; at < raw.size(); ++at)
                {
                    const auto beats = raw[at].seconds;

                    if (at > 0 || startsOnAPoint)
                        bend.drawn.push_back (inTheRoom (beats));

                    if (isSwitch || ! low (at))
                    {
                        put (beats, raw[at].db);
                        continue;
                    }

                    const auto restsBefore = at == 0 || low (at - 1) || raw[at - 1].seconds >= beats - 1.0e-9;
                    const auto restsAfter = at + 1 == raw.size() || low (at + 1) || raw[at + 1].seconds <= beats + 1.0e-9;

                    if (restsBefore)
                        put (restsAfter ? beats : std::max (0.0, beats - 1.0e-6), laws.silenceDb);

                    if (! (restsBefore && restsAfter))
                        put (beats, laws.floorDb);

                    if (! restsBefore && restsAfter)
                        put (beats + 1.0e-6, laws.silenceDb);
                }

                return bend;
            }

            /*  WHERE THE SCENES AFTER A SOUND'S LAUNCH FIND A CURVE IT ENDS WITH (audit
                2027-01-02, C28). Each scene is read as fired when the curves of the one
                before it are over. But a curve drawn to the end of a sound is only over when
                the sound is. A song that fades out at its end, the commonest drawing there
                is, was taken for silent from the next GO on, a minute in, and faded to
                nothing or stopped as its bus moved.

                So `db` is where it ends only if it has been there for half of the sound or
                more; and else where it holds longest above the bottom, or its highest where
                it never holds. A loop's is never over, and always the latter. Of another
                clip launched with the sound, on a bus it goes through, it is where that
                stands for half of the sound's time, if it does. And `upDb` is never the
                bottom for one that is ever up: what moves beside a lane that has ended there
                moves nothing anybody hears, and if it has not, it is right.

                `lasts` is the sound's time, in beats of the room; the second of the pair the
                beats it has been where it ends, by then. */
            std::pair<State::Found, double> standsOf (const Bend& read, double lasts, bool isSwitch, bool isItsOwn, bool loops) const
            {
                const auto& points = read.points;
                State::Found found;
                found.db = found.upDb = found.endsDb = points.back().db;

                if (! std::isfinite (lasts) || lasts <= 1.0e-6 || holdsStill (read))
                    return { found, std::max (lasts, 0.0) };

                const auto isUp = [&] (double db) { return isSwitch ? db >= 0.5 : db > unheardDb; };
                const auto isOne = [&] (double a, double b) { return (! isUp (a) && ! isUp (b)) || (isUp (a) && isUp (b) && std::abs (a - b) <= 0.05); };
                const auto until = lasts - 1.0e-6;
                const auto ends = found.endsDb;
                auto longestUp = 0.0, standsUp = ends, longest = 0.0, standsLongest = ends, atTheEnd = 0.0;
                auto highest = points.front().db;
                auto from = points.front().seconds;
                auto held = points.front().db;

                const auto rests = [&] (double to)
                {
                    const auto beats = to - from;

                    if (isUp (held) && beats > longestUp)
                    {
                        longestUp = beats;
                        standsUp = held;
                    }

                    if (beats > longest)
                    {
                        longest = beats;
                        standsLongest = held;
                    }

                    return beats;
                };

                for (std::size_t at = 1; at <= points.size(); ++at)
                {
                    if (at == points.size())
                    {
                        atTheEnd = rests (std::max (from, lasts));
                        break;
                    }

                    const auto& next = points[at];

                    if (isOne (next.db, held))
                    {
                        if (next.seconds < until)
                            continue;

                        /*  WHERE IT STANDS AS THE SOUND ENDS, which is not where the curve
                            does when it goes on past the sound, or steps away on its last
                            beat (C28, read by others): the sound never hears that. A song
                            under a bus that closes after it was silenced at the next GO. */
                        const auto rested = rests (lasts);

                        if (isOne (held, ends))
                            atTheEnd = rested;
                        else
                            found.endsDb = held;

                        break;
                    }

                    //  A switch holds until the next point; a slope has left where it was at the one before.
                    rests (std::min (lasts, isSwitch ? next.seconds : std::max (from, points[at - 1].seconds)));

                    if (next.seconds >= until)
                    {
                        found.endsDb = isSwitch ? held : bendAt (read, lasts);
                        highest = isSwitch ? highest : std::max (highest, found.endsDb);
                        break;
                    }

                    from = next.seconds;
                    held = next.db;
                    highest = std::max (highest, held);
                }

                const auto half = lasts * 0.5;
                const auto up = longestUp > 0.0 ? standsUp : isUp (highest) ? highest : ends;

                if (isItsOwn)
                {
                    if (loops || atTheEnd < half)
                    {
                        found.db = up;
                        found.goesOn = true;
                        found.wanders = loops || longestUp < half;
                    }
                }

                //  One at the bottom for most of it, that rises at the end: still to come, and no reason to call it shut.
                else if (longest >= half && ! isOne (standsLongest, ends))
                {
                    found.db = isUp (standsLongest) ? standsLongest : ends;
                    found.goesOn = true;
                    found.wanders = ! isUp (standsLongest);
                }

                found.upDb = isUp (found.db) ? found.db : up;
                return { found, atTheEnd };
            }

            static double bendAt (const Bend& bend, double beats)
            {
                const auto& points = bend.points;
                const auto after = std::upper_bound (points.begin(), points.end(), beats,
                                                     [] (double value, const CurvePoint& point) { return value < point.seconds; });

                if (after == points.begin())
                    return points.front().db;

                if (after == points.end())
                    return points.back().db;

                const auto& a = *(after - 1);
                const auto span = after->seconds - a.seconds;
                return span > 0.0 ? a.db + (after->db - a.db) * (beats - a.seconds) / span : after->db;
            }

            //  A switch has no slope: what the last point before says.
            static bool onAt (const Bend& bend, double beats)
            {
                const auto after = std::upper_bound (bend.points.begin(), bend.points.end(), beats + 1.0e-9,
                                                     [] (double value, const CurvePoint& point) { return value < point.seconds; });
                return (after == bend.points.begin() ? bend.points.front() : *(after - 1)).db >= 0.5;
            }

            /*  A CLIP LAUNCHED BY THE SCENE BEING READ, as what it does to a mixer: one
                on a track of its own, a carrier's or a sound's, or a MIDI clip's on
                what its controllers are mapped to. */
            struct Move
            {
                std::string track;      ///< whose mixer it moves
                std::string by;         ///< the track whose clip it is: that one, or a MIDI track
                std::string name;       ///< "its name - the track's"
                bool shapes = false;    ///< it moves what others play: not a sound's own clip
                bool loops = false;
                std::vector<std::pair<Term, Bend>> bends;
                std::vector<FadeOut::EqMove> eq;
                double eqSeconds = 0.0;
                std::vector<std::string> unread;    ///< what else it moves, in the report's words
            };

            /** One of a scene's curves: what it is on, and whose. The last clip to have one is the one heard. */
            struct Pull
            {
                Term term;
                const Bend* bend = nullptr;
                const Move* move = nullptr;
            };

            std::set<std::string> endedHere;        ///< the tracks this scene launches a clip on, or stops
            std::vector<Move> movesHere;            ///< of the scene being read
            std::map<Term, Pull> pulled;            ///< and what each fader, send and switch of them follows

            void addMove (const Track& mover, const std::string& by, const Clip& clip)
            {
                Move move;
                move.track = mover.id;
                move.by = by;
                move.name = (clip.name.empty() ? std::string ("Fade") : clip.name) + " - " + mover.name;
                move.shapes = by != mover.id || isCarrier (mover);
                move.loops = clip.loopOn;

                const auto start = startBeatOf (clip);
                const auto end = clipBeats (clip, clip.loopEnd);
                const auto scale = move.shapes ? 1.0 : roomBeatsOf (clip);
                auto lastOfEq = start;

                for (const auto& envelope : clip.envelopes)
                {
                    const auto& target = envelope.target;

                    if (target.trackId != mover.id)
                        continue;

                    if (movesAWay (envelope))
                    {
                        const auto term = termOf (target);

                        if (std::none_of (move.bends.begin(), move.bends.end(), [&term] (const auto& one) { return one.first == term; }))
                            move.bends.emplace_back (term, bendOf (envelope, start, end, scale));
                        continue;
                    }

                    if (target.relative || ! moves (envelope))
                        continue;

                    if (target.what == Parameter::pan)
                        move.unread.push_back ("the pan of \"" + mover.name + "\" moves in this fade, which the import does not "
                                               "carry: it stays where the sound has it");

                    const auto deviceIndex = static_cast<std::size_t> (target.deviceIndex);

                    if (target.what != Parameter::device || target.deviceIndex < 0 || deviceIndex >= mover.devices.size())
                        continue;

                    const auto& device = mover.devices[deviceIndex];

                    if (device.kind == "Eq8" && target.path.rfind ("Bands.", 0) == 0)
                    {
                        const auto band = osc::parseDouble (target.path.substr (6, 1)).value_or (-1.0);
                        const auto what = target.path.substr (target.path.find_last_of ('/') + 1);

                        if (band >= 0.0 && band <= 7.0 && (what == "Freq" || what == "Gain"))
                        {
                            const auto cut = envelope.points.back().beats > end + 1.0e-6;
                            move.eq.push_back ({ &device, static_cast<int> (band), what,
                                                 cut ? envelopeValue (envelope, end) : lastValue (envelope) });
                            auto arrived = envelopeValue (envelope, start);

                            for (const auto& point : envelope.points)
                                if (point.beats <= end)
                                {
                                    lastOfEq = std::max (lastOfEq, point.beats);
                                    arrived = point.beats >= start ? point.value : arrived;
                                }

                            //  Still on its way as the clip ends: it takes as long as that (audit 2027-01-02, C64).
                            if (cut && end > start && ! same (arrived, move.eq.back().value, 1.0e-7))
                                lastOfEq = end;
                            continue;
                        }
                    }

                    move.unread.push_back ((device.name.empty() ? device.kind : device.name) + " " + target.path + " on \"" + mover.name
                                           + "\" moves in this fade; Go.dot has no equivalent for the device");
                }

                move.eqSeconds = std::max ((lastOfEq - start) / beatsPerRealSecond, laws.sampleSeconds);

                if (! std::isfinite (move.eqSeconds))
                    move.eqSeconds = laws.sampleSeconds;

                movesHere.push_back (std::move (move));
            }

            void gatherPulls()
            {
                pulled.clear();

                for (const auto& move : movesHere)
                    for (const auto& [term, bend] : move.bends)
                        pulled[term] = { term, &bend, &move };
            }

            const Pull* pullOn (const Term& term) const
            {
                const auto found = pulled.find (term);
                return found != pulled.end() ? &found->second : nullptr;
            }

            //  Where the last scene left a fader or a send.
            double heldDb (const Term& term) const
            {
                const auto held = state.held.find (term.trackId);

                if (held == state.held.end())
                    return 0.0;

                if (term.what == Parameter::volume)
                    return held->second.volumeDb;

                return term.send >= 0 && static_cast<std::size_t> (term.send) < held->second.sendsDb.size()
                         ? held->second.sendsDb[static_cast<std::size_t> (term.send)] : laws.floorDb;
            }

            bool isHeldOn (const std::string& trackId) const
            {
                const auto held = state.held.find (trackId);
                return held == state.held.end() || held->second.active;
            }

            /** Whether a track is on at some moment of this scene's curves. */
            bool isOnHere (const std::string& trackId) const
            {
                if (const auto* pull = pullOn (switchOf (trackId)); pull != nullptr)
                    return std::any_of (pull->bend->points.begin(), pull->bend->points.end(),
                                        [] (const CurvePoint& point) { return point.db >= 0.5; });

                return isHeldOn (trackId);
            }

            /** Whether a clip of this scene switches something on a way, or it is held off: a lane has no switch in it. */
            bool isSwitched (const Path& path) const
            {
                const auto crossed = switchesOn (path);
                return std::any_of (crossed.begin(), crossed.end(),
                                    [this] (const std::string& id) { return pullOn (switchOf (id)) != nullptr || ! isHeldOn (id); });
            }

            /*  ONE TERM'S CURVE OVER THE SOUND: its own clip's envelope, on that clip's
                beats, or another clip's of the same GO - shifted onto the sound's
                beats, both running from one GO at one tempo - or where its track's
                mixer stands.

                WHAT A LANE CANNOT CARRY IS `loose` (2026-12-04): a fade fired with the
                sound, on the room's clock (`follow`), as a switch always is. A lane is
                on the FILE's seconds: a range that loops plays it again at every pass,
                which is right for the clip's own curves and wrong for another clip's,
                which runs on past the loop and never comes back - and a live input has
                no file at all. Nor can a fade lift the silence a lane ends in, or what
                it ends at by more than +12 dB, so a curve that is raised further while
                the sound plays is on none (proofread 2026-12-28); nor is a MIDI clip's,
                which was taken at its last value from the first beat on.

                A curve that holds still is no curve: another clip's is where the mixer
                stands from the GO on (second reading 2026-12-28). */
            struct Source
            {
                const Envelope* envelope = nullptr;
                const Bend* bend = nullptr;
                const Bend* loose = nullptr;
                double heldDb = 0.0;
                double foundDb = 0.0, foundUpDb = 0.0;      ///< on the lane, where the scenes after this one find it (`State::Found`)
                double start = 0.0;         ///< the beat the sound starts from

                double beatScale = 1.0;     ///< the beats of the room a beat of the sound lasts, from there (`roomBeatsOf`)
            };

            /** A sound being launched, as its curves are read. */
            struct Launch
            {
                const Clip& clip;
                const Track& track;
                double start = 0.0;         ///< the beat it starts from
                int scene = -1, until = 0;  ///< the scenes that launch it and end it

                /*  THE MIXES TWO WAYS LEAD INTO, and whether their curves are on the lane: all of
                    them or none. A sum half on a lane and half in a fade is neither's
                    (second reading 2026-12-28): a sound heard by itself and through a bus that
                    falls was 6 dB down for good once the bus had fallen. */
                std::map<std::string, bool> summed {};

                mutable std::map<const Bend*, std::pair<State::Found, double>> found {};     ///< as they were asked for (`foundOf`)
            };

            /** Where the scenes after its launch find a curve of this one, on the time of this sound. */
            const std::pair<State::Found, double>& foundOf (const Pull& pull, const Launch& sound) const
            {
                if (const auto known = sound.found.find (pull.bend); known != sound.found.end())
                    return known->second;

                const auto isSwitch = pull.term.what == Parameter::active;
                const auto isItsOwn = pull.move->by == sound.track.id && ! isLive (sound.track);
                const auto scale = roomBeatsOf (sound.clip);
                const auto end = clipBeats (sound.clip, sound.clip.loopEnd);
                const auto round = sound.clip.loopOn ? std::min (sound.start, clipBeats (sound.clip, sound.clip.loopStart)) : sound.start;
                const auto* const envelope = isItsOwn && round < sound.start
                                               ? envelopeOn (sound.clip, pull.term.trackId, pull.term.what, pull.term.send) : nullptr;

                //  A loop's own from where it comes round to, whatever beat it starts on.
                return sound.found.emplace (pull.bend, envelope != nullptr
                                                         ? standsOf (bendOf (*envelope, round, end, scale), (end - round) * scale, isSwitch, true, true)
                                                         : standsOf (*pull.bend, (end - sound.start) * scale, isSwitch, isItsOwn, sound.clip.loopOn))
                                  .first->second;
            }

            /*  WHICH OF THEM A SOUND FINDS SO: what is on a lane of its own, which ends with
                it - and there is none for a way that was shut as it started. And of what is
                not, one that is on its way until the sound is over, or all but: a bed that
                loops, a microphone and whatever is launched later play on past it, and find a
                fader where its curve ends. */
            std::optional<State::Found> foundBy (const Pull& pull, const Launch& sound, const std::string& mixKey, bool hasLane) const
            {
                if (isLive (sound.track))
                    return std::nullopt;

                const auto& [found, atTheEnd] = foundOf (pull, sound);

                if (hasLane && pull.term.what != Parameter::active && isOnALane (pull, sound, mixKey))
                    return found;

                const auto lasts = (clipBeats (sound.clip, sound.clip.loopEnd) - sound.start) * roomBeatsOf (sound.clip);

                if (sound.clip.loopOn || ! found.goesOn || ! (atTheEnd <= 0.1 * lasts))
                    return std::nullopt;

                auto loose = found;
                loose.isLoose = true;
                return loose;
            }

            static constexpr double mostAFadeLifts = 12.0;      ///< over where a lane ends: as high as a row goes

            bool isOnALane (const Pull& pull, const Launch& sound, const std::string& mixKey) const
            {
                const auto own = pull.move->by == sound.track.id;

                if (sound.clip.loopOn || isLive (sound.track))
                    return own && ! isLive (sound.track);

                if (const auto together = sound.summed.find (mixKey); together != sound.summed.end())
                    return together->second;

                return pull.move->by == pull.move->track
                         && ! opens (pull.term, sound.scene, sound.until, sound.track.id,
                                     std::min (pull.bend->points.back().db, foundOf (pull, sound).first.db) + mostAFadeLifts);
            }

            /*  Whether a send two ways lead into can have its curves on a lane: none of them a
                MIDI clip's, no switch on either way, and nothing a later clip makes of the two
                of them while the sound plays further up than a fade lifts. */
            bool summedOnALane (const std::string& mixKey, const std::vector<Path>& every, const std::vector<Term>& common, const Launch& sound) const
            {
                auto ends = 0.0, later = 0.0;

                for (const auto& path : every)
                {
                    if (path.mix != mixKey)
                        continue;

                    auto endsAtDb = 0.0, laterDb = 0.0;
                    auto endsOn = true, laterOn = true;

                    for (const auto& id : switchesOn (path))
                    {
                        if (pullOn (switchOf (id)) != nullptr)
                            return false;

                        endsOn = endsOn && isHeldOn (id);
                        laterOn = laterOn && (isHeldOn (id) || opens (switchOf (id), sound.scene, sound.until, sound.track.id));
                    }

                    for (const auto& term : path.terms)
                    {
                        if (std::find (common.begin(), common.end(), term) != common.end())
                            continue;

                        const auto* pull = pullOn (term);

                        if (pull != nullptr && pull->move->by != pull->move->track && ! holdsStill (*pull->bend))
                            return false;

                        const auto endDb = pull != nullptr ? foundOf (*pull, sound).first.db : heldDb (term);
                        const auto topDb = std::max (endDb, peakLater (term, sound));
                        endsOn = endsOn && endDb > laws.floorDb + 0.01;
                        laterOn = laterOn && topDb > laws.floorDb + 0.01;
                        endsAtDb += endDb;
                        laterDb += topDb;
                    }

                    ends += endsOn ? gainOfDb (endsAtDb) : 0.0;
                    later += laterOn ? gainOfDb (laterDb) : 0.0;
                }

                return later <= ends * gainOfDb (mostAFadeLifts);
            }

            /** The highest a later clip takes it while the sound plays. */
            double peakLater (const Term& term, const Launch& sound) const
            {
                auto peak = laws.silenceDb;

                if (const auto found = openings.find (term); found != openings.end())
                    for (const auto& one : found->second)
                        if (one.scene > sound.scene && one.scene < sound.until && one.by != sound.track.id)
                            peak = std::max (peak, one.peakDb);

                return peak;
            }

            static bool holdsStill (const Bend& bend)
            {
                return std::all_of (bend.points.begin(), bend.points.end(),
                                    [&bend] (const CurvePoint& point) { return same (point.db, bend.points.front().db); });
            }

            /** `mixKey` is the send it is read for, or empty for the level. */
            Source sourceOf (const Term& term, const Launch& sound, const std::string& mixKey = {}) const
            {
                const auto& clip = sound.clip;
                Source source;
                source.heldDb = source.foundDb = source.foundUpDb = heldDb (term);
                source.start = sound.start;

                const auto* pull = pullOn (term);

                if (pull == nullptr)
                    return source;

                if ((pull->move->by != sound.track.id || isLive (sound.track)) && holdsStill (*pull->bend))
                {
                    source.heldDb = source.foundDb = source.foundUpDb = pull->bend->points.back().db;
                    return source;
                }

                if (! isOnALane (*pull, sound, mixKey))
                {
                    source.loose = pull->bend;
                    return source;
                }

                source.foundDb = foundOf (*pull, sound).first.db;
                source.foundUpDb = foundOf (*pull, sound).first.upDb;

                if (pull->move->by == sound.track.id)
                {
                    source.envelope = envelopeOn (clip, term.trackId, term.what, term.send);
                    return source;
                }

                source.bend = pull->bend;
                source.beatScale = roomBeatsOf (clip);
                return source;
            }

            /*  The beats of the room one of a clip's lasts: an unwarped clip's are its own
                markers', whatever the tempo (proofread 2026-12-28), and played an octave
                down they last twice as long (audit 2026-12-27, import-8). */
            double roomBeatsOf (const Clip& clip) const
            {
                if (clip.warped)
                    return 1.0;

                const auto itsOwn = beatsPerSecond (clip);
                const auto tempi = itsOwn > 0.0 && beatsPerRealSecond > 0.0 ? beatsPerRealSecond / itsOwn : 1.0;
                return tempi * std::pow (2.0, -(clip.pitchCoarse + clip.pitchFine / 100.0) / 12.0);
            }

            double valueOf (const Source& source, double beat) const
            {
                if (source.envelope != nullptr)
                    return envelopeDb (*source.envelope, beat, laws);

                return source.bend != nullptr ? bendAt (*source.bend, (beat - source.start) * source.beatScale) : source.heldDb;
            }

            /*  A PATH'S LEVEL: its terms' decibels summed - and silence when any
                one of them rests on the bottom of its fader, which in Live is
                minus infinity, not minus seventy. A send at the floor plus a
                fader a little up is no sound at all. What is loose is not in it. */
            double sumDb (const std::vector<Source>& sources, double beat) const
            {
                double db = 0.0;

                for (const auto& source : sources)
                {
                    if (source.loose != nullptr)
                        continue;

                    const auto value = valueOf (source, beat);

                    if (value <= laws.floorDb + 0.01)
                        return laws.floorDb;

                    db += value;
                }

                return db;
            }

            /** The same, where the scenes after this one find it: with another way beside it in one send, or alone. */
            double foundSumDb (const std::vector<Source>& sources, bool isSummed) const
            {
                auto db = 0.0;

                for (const auto& source : sources)
                {
                    if (source.loose != nullptr)
                        continue;

                    const auto value = isSummed ? source.foundDb : source.foundUpDb;

                    if (value <= laws.floorDb + 0.01)
                        return laws.floorDb;

                    db += value;
                }

                return db;
            }

            /*  THE FOOT OF A SLOPE, where one of a path's curves is at the bottom of its fader
                and on its way from it: minus seventy, and what the others take off it. Read as
                minus seventy whatever stood beside it, a fade-in under a bus at -12 was some
                decibels up on the way. A rest there is silence, and stays so. */
            void slopesToTheirFeet (std::vector<std::pair<double, double>>& byBeat, const std::vector<Source>& sources, double besidesDb) const
            {
                std::vector<bool> isLow;

                for (const auto& [beat, db] : byBeat)
                    isLow.push_back (db <= laws.floorDb + 0.01);

                for (std::size_t at = 0; at < byBeat.size(); ++at)
                {
                    if (! isLow[at] || ! ((at > 0 && ! isLow[at - 1]) || (at + 1 < isLow.size() && ! isLow[at + 1])))
                        continue;

                    auto db = besidesDb;

                    for (const auto& source : sources)
                        db += source.loose != nullptr ? 0.0 : std::max (valueOf (source, byBeat[at].first), laws.floorDb);

                    byBeat[at].second = std::clamp (db, laws.silenceDb + 1.0, laws.floorDb);
                }
            }

            /*  What the loose curves of a path come to once they are over: silence where one
                rests at the bottom, or a switch on the way ends off. */
            double endsBesidesDb (const Path& path, const std::vector<Source>& sources) const
            {
                for (const auto& id : switchesOn (path))
                    if (const auto* pull = pullOn (switchOf (id)); ! (pull != nullptr ? onAt (*pull->bend, afterwards) : isHeldOn (id)))
                        return laws.silenceDb;

                auto db = 0.0;

                for (const auto& source : sources)
                    if (source.loose != nullptr)
                    {
                        if (source.loose->points.back().db <= laws.silenceDb + 0.01)
                            return laws.silenceDb;

                        db += source.loose->points.back().db;
                    }

                return std::max (db, laws.silenceDb);
            }

            /*  Whether what is on a path is ever all up at once in this scene: at one
                of the points of its curves, as curves straight in decibels are
                loudest there. */
            bool isEverUp (const std::vector<Source>& sources, double from, double to) const
            {
                for (const auto& source : sources)
                {
                    if (source.loose != nullptr)
                    {
                        if (! risesEver (*source.loose))
                            return false;
                    }
                    else if (source.envelope == nullptr && (source.bend != nullptr ? ! risesEver (*source.bend)
                                                                                   : source.heldDb <= laws.floorDb + 0.01))
                        return false;
                }

                const auto beats = sampleBeats (sources, from, to, laws.volume != Laws::Volume::straightInDb);
                return std::any_of (beats.begin(), beats.end(), [&] (double beat) { return sumDb (sources, beat) > laws.floorDb + 0.01; });
            }

            //  The highest it is in this scene, from one beat of the sound to another.
            double peakOf (const Source& source, double from, double to) const
            {
                if (source.envelope != nullptr)
                    return peakWithin (*source.envelope, from, to);

                auto peak = source.bend != nullptr || source.loose != nullptr ? laws.silenceDb : source.heldDb;

                for (const auto* bend : { source.bend, source.loose })
                    if (bend != nullptr)
                        for (const auto& point : bend->points)
                            peak = std::max (peak, point.db);

                return peak;
            }

            bool risesEver (const Bend& bend) const
            {
                return std::any_of (bend.points.begin(), bend.points.end(),
                                    [this] (const CurvePoint& point) { return point.db > laws.floorDb + 0.01; });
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

                const auto add = [&] (double at)
                {
                    //  The ends too: a step at the clip's last beat stays a hair wide, not a slope up to it.
                    if (at >= from && at <= to)
                    {
                        beats.push_back (std::max (from, at - hair));
                        beats.push_back (at);
                        beats.push_back (std::min (to, at + hair));
                    }
                };

                for (const auto& source : sources)
                {
                    if (source.envelope != nullptr)
                        for (const auto& point : source.envelope->points)
                            add (point.beats);

                    if (source.bend != nullptr)
                        for (const auto at : source.bend->drawn)
                            add (source.start + at / source.beatScale);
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
            /*  A NEW SOUND: a clip launched on a track that plays its clips - or a live
                input, which `liveFor` makes of what this says of its ways out. */
            Sound soundFor (int sceneIndex, const Scene& scene, const Track& track, const Clip& clip,
                            const std::map<std::string, std::pair<const Clip*, double>>& launchedHere, Step& step)
            {
                const auto live = isLive (track);
                Sound sound;
                sound.key = live ? "live:" + track.id : "sound:" + scene.id + ":" + track.id;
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
                const auto& every = waysFrom (track.id);
                const auto from = std::min (startBeat, clip.loopOn ? clipBeats (clip, clip.loopStart) : startBeat);
                const auto to = std::max (endBeat, from + 1.0e-3);
                const auto until = endsAt (track, sceneIndex);
                const auto itsOwn = live ? std::string() : track.id;    // a clip of its own ends a sound, and shapes an input
                Launch riding { clip, track, startBeat, sceneIndex, until };

                /*  ONLY THE PATHS EVER HEARD COUNT. A send that stays at the bottom
                    of its fader carries nothing, and leaving it in would keep a
                    fader every heard path shares off the level - Lazzi's sources
                    send nowhere themselves and are heard through their "track in". */
                std::vector<Path> routes;

                /*  AND THOSE A LATER CLIP OPENS (audit 2026-12-26, B61, B62; 2026-12-27,
                    import-7): shut now by a fader some clip of the set brings up - THE
                    SOUND'S OWN TRACK'S AMONG THEM (proofread 2026-12-28, B6), a live
                    input's by its own clips, the ordinary way to open a microphone -
                    or by a switch one turns on. Kept, silent, for the scene that opens
                    them to have something to bring up. A send at the bottom is no such
                    way: the fade that raises it makes it. */
                std::vector<const Path*> closed;

                /*  BUT IT IS A WAY THE LEVEL HAS TO ANSWER FOR, where a clip raises it
                    while the sound plays (proofread 2026-12-28): what that way does not
                    cross cannot be on the cue's level. A microphone in a group at -12
                    whose own reverb send is opened by its clip was 12 dB too quiet in
                    the reverb; and a bus taken to the bottom under a send before its
                    fader stopped a sound Live still has in the reverb. */
                std::vector<const Path*> toCome;

                std::vector<Path> faint;
                std::string switchedOff;
                std::vector<std::pair<std::string, std::string>> leftOut;   // what is off on its way, and its name

                for (const auto& path : every)
                {
                    std::vector<Source> sources;

                    for (const auto& term : path.terms)
                        sources.push_back (sourceOf (term, riding));

                    const auto heard = isEverUp (sources, from, to);
                    auto opened = true, openedWhileItPlays = true, isShut = false;
                    std::string off;

                    for (std::size_t at = 0; at < sources.size(); ++at)
                    {
                        const auto& source = sources[at];
                        const auto& term = path.terms[at];

                        if (peakOf (source, from, to) <= laws.floorDb + 0.01)
                        {
                            isShut = true;
                            opened = opened && term.what == Parameter::volume && opens (term, -1, never, itsOwn);
                            openedWhileItPlays = openedWhileItPlays && opens (term, sceneIndex, until, itsOwn);
                        }
                    }

                    for (const auto& id : switchesOn (path))
                        if (! isOnHere (id))
                        {
                            off = off.empty() ? id : off;
                            opened = opened && opens (switchOf (id), -1, never, itsOwn);
                            openedWhileItPlays = openedWhileItPlays && opens (switchOf (id), sceneIndex, until, itsOwn);
                        }

                    if (heard && off.empty())
                    {
                        routes.push_back (path);
                        continue;
                    }

                    /*  Nothing shuts it, and all of it together is below the bottom of a fader: no
                        way beside one that is heard, until a clip raises some of it - and where
                        there is no other, the one it has. */
                    if (! isShut && off.empty())
                    {
                        faint.push_back (path);
                        opened = false;
                        openedWhileItPlays = std::any_of (path.terms.begin(), path.terms.end(),
                                                          [&] (const Term& term) { return opens (term, sceneIndex, until, itsOwn); });
                    }

                    if (opened)
                        closed.push_back (&path);
                    else if (openedWhileItPlays)
                        toCome.push_back (&path);

                    if (opened || off.empty())
                        continue;

                    /*  NOT THROUGH WHAT IS SWITCHED OFF (audit 2026-12-26, B65): a group,
                        a bus or a return whose activator is off, and that nothing
                        switches on. */
                    if (heard)
                        leftOut.push_back ({ off, nameOf (off) });

                    switchedOff = nameOf (off);
                }

                if (routes.empty())
                    routes.swap (faint);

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
                std::set<std::string> heardMixes, silentWays;

                for (const auto& path : routes)
                    heardMixes.insert (path.mix);

                /*  EVERY ONE OF THEM INTO A MIX NOTHING ELSE REACHES (second reading 2026-12-28):
                    only the first was, and a microphone shut at first, sent to the reverb at -40
                    and through its group at 0, was opened at -40. */
                for (const auto* path : closed)
                    if (heardMixes.count (path->mix) == 0)
                    {
                        silentWays.insert (path->mix);
                        routes.push_back (*path);
                    }
                    else
                        toCome.push_back (path);

                /*  WHAT EVERY ONE OF THEM SHARES goes on the level; the rest on the
                    sends. */
                std::vector<Term> common;

                if (! routes.empty())
                    for (const auto& term : routes.front().terms)
                    {
                        const auto on = [&term] (const Path& path)
                        {
                            return std::find (path.terms.begin(), path.terms.end(), term) != path.terms.end();
                        };

                        if (term.what == Parameter::volume && std::all_of (routes.begin(), routes.end(), on)
                              && std::all_of (toCome.begin(), toCome.end(), [&on] (const Path* path) { return on (*path); }))
                            common.push_back (term);
                    }

                /*  AND THE FAINT ONES KEEP THEIR SENDS, where it is the level that is low: a
                    sound whose fader was saved at -53 is a sound somebody rides, and its
                    sends at -22 are what is heard once it is up. */
                std::set<std::string> faintWays;

                /*  Beside a louder way into the same mix too, where it is near enough to be heard
                    in the sum: what the level holds down, it holds down of both. */
                const auto peakBeside = [&] (const Path& path)
                {
                    auto db = 0.0;

                    for (const auto& term : path.terms)
                        if (std::find (common.begin(), common.end(), term) == common.end())
                            db += peakOf (sourceOf (term, riding), from, to);

                    return db;
                };

                constexpr double lostInTheSum = 40.0;

                for (const auto& path : faint)
                {
                    if (! std::all_of (common.begin(), common.end(), [&path] (const Term& term)
                                       { return std::find (path.terms.begin(), path.terms.end(), term) != path.terms.end(); }))
                        continue;

                    const auto beside = std::any_of (routes.begin(), routes.end(), [&path] (const Path& one) { return one.mix == path.mix; });

                    if (! beside)
                        faintWays.insert (path.mix);
                    else if (std::none_of (routes.begin(), routes.end(), [&] (const Path& one)
                                           { return one.mix == path.mix && peakBeside (path) > peakBeside (one) - lostInTheSum; }))
                        continue;

                    routes.push_back (path);
                }

                //  --- The level: the clip's gain, its modulation, the shared faders --
                std::vector<Source> levelSources;

                for (const auto& term : common)
                    if (const auto source = sourceOf (term, riding); source.loose == nullptr)
                        levelSources.push_back (source);

                /*  A LIVE INPUT IS NOT ITS CLIP: neither the clip's gain nor its volume
                    is on what comes in. */
                Source modulation;
                for (const auto& envelope : clip.envelopes)
                    if (! live && envelope.target.what == Parameter::modulation && envelope.target.trackId == track.id)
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

                /*  A GAIN PAST +12 dB IS ON THE LANE AS FAR AS THERE IS ROOM, where there is
                    one (audit 2027-01-02, C31): a quiet recording at +18 under a fader drawn
                    from -18 to -12 was 6 dB too quiet all night. */
                const auto gainDb = live ? 0.0 : decibels (clip.gain, laws);
                const auto endsAtDb = levelByBeat.back().second;
                auto highestDb = laws.silenceDb;

                for (const auto& [beat, db] : levelByBeat)
                    highestDb = std::max (highestDb, db);

                const auto onLaneDb = std::max (gainDb - 12.0, std::min (0.0, 12.0 - highestDb));
                std::vector<double> onTheLane;

                slopesToTheirFeet (levelByBeat, levelSources, 0.0);

                //  And the foot of a slope with it: a rest at the bottom is silence, whatever is added.
                for (std::size_t at = 0; at < levelByBeat.size(); ++at)
                    if (const auto isRest = [&] (std::size_t n) { return n >= levelByBeat.size() || levelByBeat[n].second <= laws.floorDb + 0.01; };
                        ! isRest (at) || (at > 0 && ! isRest (at - 1)) || ! isRest (at + 1))
                        onTheLane.push_back (levelByBeat[at].second + onLaneDb);
                    else
                        onTheLane.push_back (levelByBeat[at].second);

                for (std::size_t at = 0; at < levelByBeat.size(); ++at)
                    levelByBeat[at].second = onTheLane[at];

                auto levelLane = finished (onFile (clip, levelByBeat));
                auto rowDb = gainDb - onLaneDb;     // as it would be, whatever a cue can give

                if (flat (levelLane))
                {
                    rowDb = levelLane.empty() ? gainDb : endsAtDb <= laws.floorDb + 0.01 ? laws.silenceDb : gainDb + endsAtDb;
                    sound.levelDb = clampDb (rowDb, laws.silenceDb);
                }
                else
                {
                    sound.levelDb = clampDb (rowDb, laws.silenceDb);
                    sound.levelLane = std::move (levelLane);
                }

                if (gainDb + highestDb > (sound.levelLane.empty() ? 12.05 : 24.05))
                    note (Note::Kind::approximated, "its clip's gain and its faders come to "
                                                    + osc::formatDouble (std::round ((gainDb + highestDb) * 10.0) / 10.0)
                                                    + " dB, and a cue's level stops at +12: it is quieter here than in Live");

                /*  A WAY SHUT AS THE SOUND STARTS HAS NOTHING OF ITS OWN CLIP'S CURVE: nothing
                    was written of it. Opened by a later scene while that goes round, or is
                    still on its way, it stands where the curve ends: said once. */
                const auto losesItsCurve = [&] (const Path& path)
                {
                    const auto isItsOwn = [&] (const Term& term)
                    {
                        const auto* pull = pullOn (term);
                        return pull != nullptr && pull->move->by == track.id;
                    };

                    const auto isToCome = [&] (const Term& term)
                    {
                        return isItsOwn (term) && ! holdsStill (*pullOn (term)->bend)
                                 && (clip.loopOn || pullOn (term)->bend->points.back().seconds > 0.1 * (to - from) * roomBeatsOf (clip));
                    };

                    const auto isShut = [&] (const Term& term)
                    {
                        const auto* pull = pullOn (term);
                        return pull == nullptr ? heldDb (term) <= laws.floorDb + 0.01
                                               : std::all_of (pull->bend->points.begin(), pull->bend->points.end(), [this] (const CurvePoint& point)
                                                              { return point.db <= laws.floorDb + 0.01; });
                    };

                    if (std::none_of (path.terms.begin(), path.terms.end(), isToCome))
                        return false;

                    const auto endsWith = endsAt (track, sceneIndex);
                    auto shut = false;

                    for (const auto& term : path.terms)
                        if (isShut (term))
                        {
                            shut = true;

                            if (! opens (term, sceneIndex, endsWith, track.id))
                                return false;
                        }

                    //  Or one this scene switches off: what is left of its curve is not written either.
                    for (const auto& id : switchesOn (path))
                        if (const auto* pull = pullOn (switchOf (id)); pull != nullptr ? pull->bend->points.back().db < 0.5 : ! isHeldOn (id))
                        {
                            shut = true;

                            if (! opens (switchOf (id), sceneIndex, endsWith, track.id))
                                return false;
                        }

                    return shut;
                };

                if (! live && std::any_of (every.begin(), every.end(), losesItsCurve))
                    note (Note::Kind::approximated, "it is shut off one way or all in this scene, and a later one opens that: its own clip's curve "
                                                    "there is not on the cue, which stands where that curve ends, before Live's is there");

                /*  WHAT ITS LEVEL STANDS ON, for the clips that move it: a level that
                    holds still is those faders where they stand; a lane is them where
                    its last point leaves them; and what is loose is on neither. */
                {
                    State::Standing stand;
                    stand.common = common;
                    stand.baseDb = rowDb;
                    stand.sumDb = sound.levelLane.empty() ? sumDb (levelSources, from) : foundSumDb (levelSources, false);

                    if (stand.sumDb <= laws.floorDb + 0.01)
                    {
                        /*  Launched under a fader at the bottom: silent, and the
                            level a fade lifts it to is the clip's gain and the
                            faders, with nothing to take off. */
                        stand.buried = ! sound.levelLane.empty();
                        stand.baseDb = sound.levelLane.empty() ? gainDb : rowDb;
                        stand.sumDb = 0.0;
                    }

                    //  What the scenes after it find of its curves: the shared faders, and every switch. A send's, below.
                    for (const auto& term : common)
                        if (const auto* pull = pullOn (term))
                            if (const auto found = foundBy (*pull, riding, {}, ! sound.levelLane.empty()))
                                stand.found[{}][term] = *found;

                    for (const auto& path : every)
                        for (const auto& id : switchesOn (path))
                            if (const auto* pull = pullOn (switchOf (id)))
                                if (const auto found = foundBy (*pull, riding, {}, false))
                                    stand.found[{}][switchOf (id)] = *found;

                    state.standing[sound.key] = std::move (stand);
                    state.rows.erase (sound.key);
                    state.unsettled.erase (sound.key);
                    state.flights.erase (sound.key);
                }

                const auto keyLevelDb = sound.levelDb;

                //  --- The sends: what reaches each mix, past the shared faders -----
                std::map<std::string, std::vector<const Path*>> byMix;

                for (const auto& path : routes)
                    byMix[path.mix].push_back (&path);

                /*  None on the lane either where one of them is held off, kept for the scene that
                    opens it: a shut bus's own send fell to -40 on a lane that had a muted bus's
                    in it all along, at -6 (second reading 2026-12-28). */
                if (! live && ! clip.loopOn)
                    for (const auto& [mixKey, mixPaths] : byMix)
                        if (mixPaths.size() > 1)
                            riding.summed[mixKey] = std::none_of (mixPaths.begin(), mixPaths.end(), [this] (const Path* path) { return isSwitched (*path); })
                                                      && summedOnALane (mixKey, every, common, riding);

                /*  THE BEAT EACH SEND IS LOUDEST AT, and what it is there: what `follow`
                    takes a move that is on no lane from. */
                std::map<std::string, std::pair<double, double>> loudest;

                for (const auto& [mixKey, mixPaths] : byMix)
                {
                    const auto* mix = mixNamed (mixKey);

                    if (mix == nullptr || (mix->pair < 0 && ! mix->aux))
                        continue;

                    /*  Each path's own terms, the shared ones taken off. */
                    std::vector<std::vector<Source>> pathSources;
                    std::vector<Source> everySource;
                    bool anyMoving = false, anyLoose = false;

                    for (const auto* path : mixPaths)
                    {
                        std::vector<Source> sources;

                        for (const auto& term : path->terms)
                        {
                            if (std::find (common.begin(), common.end(), term) != common.end())
                                continue;

                            sources.push_back (sourceOf (term, riding, mixKey));
                            const auto& last = sources.back();
                            anyLoose = anyLoose || last.loose != nullptr;
                            anyMoving = anyMoving || (last.envelope != nullptr && moves (*last.envelope))
                                                  || (last.bend != nullptr && last.bend->points.size() > 1);
                        }

                        anyLoose = anyLoose || isSwitched (*path);
                        everySource.insert (everySource.end(), sources.begin(), sources.end());
                        pathSources.push_back (std::move (sources));
                    }

                    /*  TWO PATHS INTO ONE MIX SUM AS GAINS, sampled on the grid. */
                    const auto summing = pathSources.size() > 1;

                    /*  A LOOP'S OWN CURVE AND ANOTHER CLIP'S, one on each of two ways into one mix:
                        the lane is their sum with that clip's where it ends, which is where it is
                        for all the passes but the first (second reading 2026-12-28). Taken at 0 dB,
                        a bus held at -40 was heard at -6 in every gap of a loop that pulses. */
                    const auto mixed = summing && anyMoving && anyLoose;
                    std::vector<double> besidesDb (pathSources.size(), 0.0);

                    if (mixed)
                    {
                        for (std::size_t at = 0; at < pathSources.size(); ++at)
                            besidesDb[at] = endsBesidesDb (*mixPaths[at], pathSources[at]);

                        if (std::all_of (besidesDb.begin(), besidesDb.end(), [this] (double db) { return db <= laws.silenceDb + 0.01; }))
                            std::fill (besidesDb.begin(), besidesDb.end(), 0.0);
                    }

                    std::vector<std::pair<double, double>> sendByBeat;

                    for (const auto beat : sampleBeats (everySource, from, to,
                                                        anyMoving && (summing || laws.volume != Laws::Volume::straightInDb)))
                    {
                        double gain = 0.0;

                        /*  AN AUX'S FADER IS ITS OWN LEVEL (§93), not folded in - and
                            a path that reaches the mix's channels straight from its
                            track never crossed the mix's fader. */
                        for (std::size_t at = 0; at < pathSources.size(); ++at)
                            if (const auto db = sumDb (pathSources[at], beat); db > laws.floorDb + 0.01 && besidesDb[at] > laws.silenceDb + 0.01)
                                gain += gainOfDb (db + besidesDb[at] + (mix->aux || mixPaths[at]->straight ? 0.0 : mix->levelDb));

                        const auto db = gain > 0.0 ? decibels (gain, laws) : laws.floorDb;
                        sendByBeat.emplace_back (beat, db);

                        if (const auto known = loudest.find (mixKey); known == loudest.end() || db > known->second.second)
                            loudest[mixKey] = { beat, db };
                    }

                    if (pathSources.size() == 1)
                        slopesToTheirFeet (sendByBeat, pathSources.front(), besidesDb.front() + (mix->aux || mixPaths.front()->straight ? 0.0 : mix->levelDb));

                    auto lane = onFile (clip, sendByBeat);

                    if (silentThroughout (lane, laws) || (faintWays.count (mixKey) != 0 && loudest.at (mixKey).second <= unheardDb))
                    {
                        loudest.erase (mixKey);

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

                        for (std::size_t at = 0; at < pathSources.size(); ++at)
                        {
                            const auto& sources = pathSources[at];
                            const auto loud = std::any_of (sendByBeat.begin(), sendByBeat.end(), [&] (const auto& point)
                            {
                                return sumDb (sources, point.first) > laws.floorDb + 0.01;
                            });

                            const auto crossed = switchesOn (*mixPaths[at]);
                            const auto isOn = std::all_of (crossed.begin(), crossed.end(), [this] (const std::string& id) { return isOnHere (id); });
                            heard += loud && isOn ? 1 : 0;
                        }

                        if (heard > 1)
                            note (Note::Kind::info, "reaches \"" + mix->name + "\" by " + std::to_string (heard)
                                                      + " paths at once, summed into one send");

                        if (heard > 1 && mixed)
                            note (Note::Kind::approximated, "its loop moves one of those paths to \"" + mix->name + "\" and another clip "
                                                            "the other: their sum here is Live's once that clip's curve is over, and near it elsewhere");
                    }

                    SendOut send;
                    send.mix = mixKey;
                    send.on = true;

                    for (const auto* path : mixPaths)
                        if (path->pan.has_value())
                            send.pan = path->pan;

                    lane = finished (lane);

                    if (const auto wantedDb = loudest.at (mixKey).second; wantedDb > 12.05)
                        note (Note::Kind::approximated, "its send to \"" + mix->name + "\" comes to "
                                                        + osc::formatDouble (std::round (wantedDb * 10.0) / 10.0)
                                                        + " dB, and a send stops at +12: it is quieter there than in Live");

                    if (flat (lane))
                    {
                        send.levelDb = clampDb (lane.front().db, laws.silenceDb);
                        loudest[mixKey].second = 0.0;       // on the row, and not on a lane beside it
                    }
                    else
                    {
                        send.lane = std::move (lane);

                        //  And what the lane says where the scenes after this one find it.
                        auto gain = 0.0;

                        //  Every way into it counted, as they are when a later scene asks (`outsOf`): one that is shut now may be opened.
                        const auto isSummed = std::count_if (every.begin(), every.end(), [&mixKey] (const Path& path) { return path.mix == mixKey; }) > 1;

                        for (std::size_t at = 0; at < pathSources.size(); ++at)
                            if (const auto db = foundSumDb (pathSources[at], isSummed); db > laws.floorDb + 0.01 && besidesDb[at] > laws.silenceDb + 0.01)
                                gain += gainOfDb (db + besidesDb[at] + (mix->aux || mixPaths[at]->straight ? 0.0 : mix->levelDb));

                        state.standing[sound.key].lanedDb[mixKey] = gain > 0.0 ? decibels (gain, laws) : laws.silenceDb;
                    }

                    sound.sends.push_back (std::move (send));
                }

                if (sound.sends.empty() && sound.directOut.empty())
                {
                    //  Not lost where a clip raises a way of it while it plays (audit 2027-01-02, C66).
                    if (toCome.empty())
                        note (Note::Kind::dropped, "\"" + sound.name + "\" reaches no output of the interface: imported "
                                                   "with no send, silent");
                    else
                        note (Note::Kind::info, "\"" + sound.name + "\" goes nowhere as it starts: silent until a later scene "
                                                "raises one of its sends, as in Live");
                }

                /*  AND WHAT IS LOOSE, and every switch: what they are as it starts on the
                    cue's own rows, and the rest of them fades fired with it. */
                {
                    const auto laid = [&] (const Term& term, const std::string& mixKey) -> std::optional<double>
                    {
                        const auto source = sourceOf (term, riding, mixKey);

                        if (source.loose != nullptr)
                            return std::nullopt;

                        //  On its level already, whatever it is: only the bottom is still to say.
                        if (mixKey.empty())
                            return source.envelope == nullptr && source.bend == nullptr && source.heldDb <= laws.floorDb + 0.01
                                     ? laws.floorDb : 0.0;

                        const auto at = loudest.find (mixKey);
                        return valueOf (source, at != loudest.end() ? at->second.first : from);
                    };

                    auto outs = outsOf (track.id, common, laid, nullptr);
                    outs.level.fixedDb = rowDb;

                    for (const auto& path : every)
                        for (const auto& term : path.terms)
                            if (const auto* pull = pullOn (term); pull != nullptr && std::find (common.begin(), common.end(), term) == common.end())
                            {
                                const auto* const send = sendOf (sound, path.mix);

                                if (const auto found = foundBy (*pull, riding, path.mix, send != nullptr && ! send->lane.empty()))
                                    state.standing[sound.key].found[path.mix][term] = *found;
                            }

                    for (const auto& [mixKey, terms] : state.standing[sound.key].found)
                        for (const auto& [term, found] : terms)
                            if (const auto* pull = pullOn (term); pull != nullptr && found.isLoose)
                                outs.later.emplace (pull->bend, found);

                    for (const auto& [mixKey, at] : loudest)
                        outs.lanedDb[mixKey] = at.second;

                    const auto fadesBefore = step.fades.size();
                    follow (sceneIndex, scene, track, sound, outs, true, step);

                    if (clip.loopOn && step.fades.size() > fadesBefore)
                        note (Note::Kind::info, "it loops, and another track's clip shapes it from the GO on: that curve is a fade "
                                                "fired with it, on the room's clock, where a lane would play it again at every pass");
                }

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
                    send.levelDb = clampDb (source->second.volumeDb + (beforeFader ? (sound.levelLane.empty() ? gainDb : rowDb) - keyLevelDb : 0.0),
                                            laws.silenceDb);
                    sound.sends.push_back (std::move (send));
                }

                //  A curve on a lane is one of those a later scene is read after.
                curvesSeen = curvesSeen || ! sound.levelLane.empty()
                               || std::any_of (sound.sends.begin(), sound.sends.end(), [] (const SendOut& send) { return ! send.lane.empty(); });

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
                    for (const auto& term : faintWays.count (routes[route].mix) != 0 ? std::vector<Term> {} : routes[route].terms)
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
                the track's mixer stands. A clip launched with it shapes it as any
                later one does, from the GO on: what a mic cue has no file to draw a
                lane over is a fade fired with it (`follow`). It was taken at its
                first value, so a microphone opened by the clip it came with was
                never heard (proofread 2026-12-28). */
            Sound liveFor (int sceneIndex, const Scene& scene, const Track& track,
                           const std::map<std::string, std::pair<const Clip*, double>>& launchedHere, Step& step)
            {
                Clip silent;
                silent.name = track.name;
                silent.loopEnd = 1.0;

                auto sound = soundFor (sceneIndex, scene, track, silent, launchedHere, step);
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
            /*  WHAT A SCENE'S CLIPS DO TO A SOUND (QI; §121, BDV; proofread
                2026-12-28, one rule for all of it): a carrier's launched alone, a
                live input's own, a MIDI clip's landed on what its controllers are
                mapped to - or one launched with the sound that no lane can carry.

                A sound reaches a mix by one path or several, through faders, sends
                and switches. ITS LEVEL is the faders every one of them crosses, and
                ITS SEND to a mix the sum of what is left on its paths there, both as
                Live's mixer has them at every moment of the scene's curves, all the
                clips of the scene together. The difference from where each stands
                is its fades. It used to be asked of one clip and one fader at a
                time, with a rule for each case, and what no rule was for was lost,
                or counted twice. */
            struct Way
            {
                double fixedDb = 0.0;                   ///< what stands still on it
                bool sendShut = false, faderShut = false;   ///< and at the bottom
                bool off = false;                       ///< switched off, and nothing here switches it on
                std::vector<const Pull*> sends, faders, switches;

                bool heardBefore = false;               ///< as the scene found it: heard,
                bool wayBefore = false, onBefore = false;   ///< a way at all, and switched on
                bool isOver = false;                    ///< closed by then by the sound's own clip, on its lane
            };

            struct Outs
            {
                Way level;                              ///< the faders its level contains
                std::vector<Way> ways;
                std::map<std::string, std::vector<std::size_t>> byMix;
                std::map<std::string, double> lanedDb;  ///< what a send's own lane says beside its row
                std::map<const Bend*, State::Found> later;  ///< of a sound launched here, what no lane carries and ends with it
            };

            void place (Way& way, const Term& term, const std::optional<double>& laid, double standsDb) const
            {
                const auto isSend = term.what == Parameter::send;

                if (! laid.has_value())
                    if (const auto* pull = pullOn (term); pull != nullptr)
                    {
                        (isSend ? way.sends : way.faders).push_back (pull);
                        return;
                    }

                if (const auto db = laid.has_value() ? *laid : standsDb; db <= laws.floorDb + 0.01)
                    (isSend ? way.sendShut : way.faderShut) = true;
                else
                    way.fixedDb += db;
            }

            /** Where a playing sound finds a term no clip of this scene moves: `isSummed` with another way beside it. */
            double foundDb (const State::Standing* stood, const std::string& mixKey, const Term& term, bool isSummed) const
            {
                const auto* const found = stood != nullptr ? stood->foundOn (mixKey, term) : nullptr;
                return found == nullptr ? heldDb (term) : isSummed ? found->db : found->upDb;
            }

            bool isFoundOn (const State::Standing* stood, const std::string& trackId) const
            {
                const auto* const found = stood != nullptr ? stood->foundOn ({}, switchOf (trackId)) : nullptr;
                return found == nullptr ? isHeldOn (trackId) : found->db >= 0.5;
            }

            /*  `laid` is what a term is on the cue already, by its lane, or nothing where it is
                still to be followed. `stood`, of a sound that plays, is what it stands on. */
            template <typename Laid>
            Outs outsOf (const std::string& trackId, const std::vector<Term>& common, const Laid& laid, const State::Standing* stood) const
            {
                Outs outs;

                for (const auto& term : common)
                    place (outs.level, term, laid (term, std::string()), foundDb (stood, {}, term, false));

                std::map<std::string, int> into;

                for (const auto& path : waysFrom (trackId))
                    ++into[path.mix];

                for (const auto& path : waysFrom (trackId))
                {
                    const auto* mix = mixNamed (path.mix);

                    if (mix == nullptr || (mix->pair < 0 && ! mix->aux))
                        continue;

                    Way way;
                    way.heardBefore = way.wayBefore = way.onBefore = true;

                    /*  AN AUX'S FADER IS ITS OWN LEVEL (§93), and a path straight to the
                        mix's channels never crossed the mix's. */
                    if (! mix->aux && ! path.straight)
                    {
                        way.fixedDb = mix->levelDb;
                        way.faderShut = mix->levelDb <= laws.floorDb + 0.01;
                    }

                    for (const auto& term : path.terms)
                    {
                        const auto isCommon = std::find (common.begin(), common.end(), term) != common.end();
                        const auto key = isCommon ? std::string() : path.mix;
                        const auto isSummed = into[path.mix] > 1;
                        const auto up = foundDb (stood, key, term, true) > laws.floorDb + 0.01;
                        way.heardBefore = way.heardBefore && up;
                        way.wayBefore = way.wayBefore && (up || term.what != Parameter::send);
                        way.isOver = way.isOver || (! up && pullOn (term) == nullptr && stood != nullptr && stood->foundOn (key, term) != nullptr);

                        if (! isCommon)
                            place (way, term, laid (term, path.mix), foundDb (stood, key, term, isSummed));
                    }

                    for (const auto& id : switchesOn (path))
                    {
                        way.onBefore = way.onBefore && isFoundOn (stood, id);

                        if (const auto* pull = pullOn (switchOf (id)); pull != nullptr)
                            way.switches.push_back (pull);
                        else
                            way.off = way.off || ! isFoundOn (stood, id);
                    }

                    way.heardBefore = way.heardBefore && way.onBefore;
                    outs.byMix[path.mix].push_back (outs.ways.size());
                    outs.ways.push_back (std::move (way));
                }

                return outs;
            }

            //  What is on a way at a beat after the GO, in dB: silence where any of it rests at the bottom.
            double throughDb (const Way& way, double beats) const
            {
                if (way.sendShut || way.faderShut)
                    return laws.silenceDb;

                auto db = way.fixedDb;

                for (const auto* pulls : { &way.faders, &way.sends })
                    for (const auto* pull : *pulls)
                    {
                        const auto value = bendAt (*pull->bend, beats);

                        if (value <= laws.silenceDb + 0.01)
                            return laws.silenceDb;

                        db += value;
                    }

                return std::max (db, laws.silenceDb);
            }

            //  The same, where the scenes after the one that launches a sound find it (`Outs::later`).
            double laterDb (const Outs& outs, const Way& way, bool isSummed) const
            {
                if (way.sendShut || way.faderShut)
                    return laws.silenceDb;

                auto db = way.fixedDb;

                for (const auto* pulls : { &way.faders, &way.sends })
                    for (const auto* pull : *pulls)
                    {
                        const auto later = outs.later.find (pull->bend);
                        const auto value = later == outs.later.end() ? pull->bend->points.back().db : isSummed ? later->second.db : later->second.upDb;

                        if (value <= laws.floorDb + 0.01)
                            return laws.silenceDb;

                        db += value;
                    }

                return std::max (db, laws.silenceDb);
            }

            static bool isOnLater (const Outs& outs, const Way& way)
            {
                return ! way.off && std::all_of (way.switches.begin(), way.switches.end(), [&outs] (const Pull* pull)
                {
                    const auto later = outs.later.find (pull->bend);
                    return (later == outs.later.end() ? pull->bend->points.back().db : later->second.db) >= 0.5;
                });
            }

            static bool isOnAt (const Way& way, double beats)
            {
                return ! way.off && std::all_of (way.switches.begin(), way.switches.end(),
                                                 [beats] (const Pull* pull) { return onAt (*pull->bend, beats); });
            }

            //  Whether it is a way at all: a send resting at the bottom of its fader carries nothing.
            bool isWayAt (const Way& way, double beats) const
            {
                return ! way.sendShut && std::none_of (way.sends.begin(), way.sends.end(), [&] (const Pull* pull)
                                                       { return bendAt (*pull->bend, beats) <= laws.silenceDb + 0.01; });
            }

            //  After every curve of the scene.
            static constexpr double afterwards = std::numeric_limits<double>::max();

            /*  WHEN EVERY WAY IT HAS IS SWITCHED OFF, and when one is on again: the
                beats after the GO it changes at, the first of them nought. A sound
                that is off is silent by its level, which keeps it running as Live's
                mute keeps the track live (BDV). */
            struct Turn
            {
                double beats = 0.0;
                bool off = false;
            };

            std::vector<Turn> turnsOf (const Outs& outs) const
            {
                const auto offAt = [&] (double beats)
                {
                    auto ways = false;

                    for (const auto& way : outs.ways)
                        if (isWayAt (way, beats))
                        {
                            if (isOnAt (way, beats))
                                return false;

                            ways = true;
                        }

                    return ways;
                };

                std::vector<Turn> turns { { 0.0, false } };

                if (std::none_of (outs.ways.begin(), outs.ways.end(), [] (const Way& way) { return way.off || ! way.switches.empty(); }))
                    return turns;

                std::set<const Bend*> bends;

                for (const auto& way : outs.ways)
                    for (const auto* pulls : { &way.switches, &way.sends })
                        for (const auto* pull : *pulls)
                            bends.insert (pull->bend);

                std::vector<double> beats;

                for (const auto* bend : bends)
                    beats.insert (beats.end(), bend->drawn.begin(), bend->drawn.end());

                std::sort (beats.begin(), beats.end());
                turns.front().off = offAt (0.0);

                //  There, and just after: a send that arrives at the bottom rests on it from then on.
                for (const auto at : beats)
                    for (const auto later : { 0.0, 1.0e-5 })
                        if (const auto off = offAt (at + later); off != turns.back().off)
                            turns.push_back ({ at, off });

                return turns;
            }

            static bool isOffAt (const std::vector<Turn>& turns, double beats)
            {
                auto off = false;

                for (const auto& turn : turns)
                    if (turn.beats <= beats + 1.0e-9)
                        off = turn.off;

                return off;
            }

            /*  A CURVE AS A SCENE DRAWS IT, on the seconds after the GO. `marks` are the
                seconds something is drawn at: a move begins and ends at one, not a
                hair beside it. */
            struct Drawing
            {
                std::vector<CurvePoint> points;
                std::vector<double> marks;
                double rests = 0.0;         ///< where it is once all of it is over

                double snapped (double seconds) const
                {
                    const auto after = std::lower_bound (marks.begin(), marks.end(), seconds - 1.0e-9);

                    if (after != marks.end() && *after <= seconds + stepSeconds * 1.5)
                        return *after;

                    return after != marks.begin() && *(after - 1) >= seconds - stepSeconds * 1.5 ? *(after - 1) : seconds;
                }
            };

            static constexpr double stepSeconds = 0.0025;   ///< a step is this wide
            static constexpr double unheardDb = -60.0;

            static bool alike (double a, double b) noexcept
            {
                return std::abs (a - b) <= 0.05 || (a <= unheardDb && b <= unheardDb);
            }

            //  Never past thirty years, which a file that lies can ask for.
            double secondsOf (double beats) const
            {
                const auto seconds = beats / beatsPerRealSecond;
                return std::isfinite (seconds) ? std::clamp (seconds, 0.0, 1.0e9) : 1.0e9;
            }

            /** The beats after the GO a curve is read at, and the ones something is drawn at. */
            struct Moments
            {
                std::vector<double> beats;      ///< the last of them `afterwards`
                std::vector<double> marks;
            };

            Moments momentsOf (const std::set<const Bend*>& bends, const std::vector<Turn>& turns, bool summed) const
            {
                std::vector<double> marks { 0.0 };

                for (const auto* bend : bends)
                    marks.insert (marks.end(), bend->drawn.begin(), bend->drawn.end());

                for (const auto& turn : turns)
                    marks.push_back (turn.beats);

                const auto tidy = [] (std::vector<double>& beats)
                {
                    std::sort (beats.begin(), beats.end());
                    beats.erase (std::unique (beats.begin(), beats.end(), [] (double a, double b) { return b - a < 1.0e-9; }), beats.end());
                };

                tidy (marks);

                /*  As many of them as say its shape, and always the last. */
                constexpr std::size_t most = 1000;

                if (marks.size() > most)
                {
                    std::vector<double> some;

                    for (std::size_t n = 0; n < most; ++n)
                        some.push_back (marks[n * (marks.size() - 1) / (most - 1)]);

                    marks = std::move (some);
                }

                const auto wide = stepSeconds * beatsPerRealSecond;
                std::vector<double> beats;

                for (const auto mark : marks)
                    beats.insert (beats.end(), { std::max (0.0, mark - wide), mark, mark + wide });

                /*  TWO PATHS INTO ONE MIX SUM AS GAINS, which is no straight line between
                    the points of either. */
                if (summed)
                {
                    constexpr double between = 200.0;
                    const auto step = std::max (laws.sampleSeconds * beatsPerRealSecond, marks.back() / between);

                    if (std::isfinite (step) && step > 0.0)
                        for (auto at = step; at < marks.back(); at += step)
                            beats.push_back (at);
                }

                tidy (beats);

                while (beats.back() > marks.back() + 1.0e-9)
                    beats.pop_back();

                beats.push_back (afterwards);
                return { std::move (beats), std::move (marks) };
            }

            /** `valueAt` answers for the nth of the moments, in dB. */
            template <typename ValueAt>
            Drawing drawn (const Moments& moments, const ValueAt& valueAt) const
            {
                Drawing drawing;
                const auto last = moments.beats.size() - 1;

                for (std::size_t n = 0; n < last; ++n)
                    drawing.points.push_back ({ secondsOf (moments.beats[n]), valueAt (n) });

                //  And after the last of them, where that is not where it arrived.
                drawing.rests = valueAt (last);

                if (! alike (drawing.rests, drawing.points.back().db))
                    drawing.points.push_back ({ secondsOf (moments.marks.back()) + stepSeconds, drawing.rests });

                drawing.points = thin (drawing.points, laws.thinningDb);

                for (const auto mark : moments.marks)
                    drawing.marks.push_back (secondsOf (mark));

                return drawing;
            }

            /*  A FADE THIS SCENE MAKES, and what a later one has to know of it: whose
                clips it is of, what of them it follows, and what it moves - "" the
                level, or a mix. */
            struct Made
            {
                FadeOut fade;
                std::string what;
                std::set<std::string> by;
                std::vector<Term> terms;
                bool turns = false;         ///< a level that goes one way and then another
                bool rises = false;         ///< a send that goes up
            };

            /*  THE LEVEL'S FADE: one, whatever the curve, for a fade's level has a
                drawing of its own - from where it leaves where it is to where it
                stays. `forced`: what an earlier scene left moving it is cut short
                here, and where it has got to nobody knows. */
            std::optional<FadeOut> levelFade (const Drawing& drawing, double from, bool forced, bool& turns) const
            {
                const auto& curve = drawing.points;
                const auto last = curve.size() - 1;
                std::size_t first = 0;
                const auto jumps = forced || ! alike (curve.front().db, from);

                while (! jumps && first < last && alike (curve[first + 1].db, from))
                    ++first;

                if (! jumps && first == last)
                    return std::nullopt;

                auto arrived = last;

                while (arrived > first && alike (curve[arrived - 1].db, curve[last].db))
                    --arrived;

                const auto start = jumps ? 0.0 : drawing.snapped (curve[first].seconds);

                //  From what is drawn at that second, and not a hair beside it.
                while (first > 0 && curve[first].seconds > start + 1.0e-9)
                    --first;

                while (first < arrived && curve[first + 1].seconds <= start + 1.0e-9)
                    ++first;

                const auto end = std::max (start, drawing.snapped (curve[arrived].seconds));

                FadeOut fade;
                fade.levelDb = curve[last].db <= laws.floorDb + 0.01 || drawing.rests <= laws.silenceDb + 0.01 ? laws.silenceDb : curve[last].db;
                fade.duration = laws.sampleSeconds;
                fade.wait = start;

                //  A step is a fade of no length, at its second.
                if (end - start <= stepSeconds * 1.5)
                {
                    fade.wait = jumps && arrived == first ? 0.0 : end;
                    return fade;
                }

                fade.duration = std::max (end - start, laws.sampleSeconds);

                /*  THE DRAWING, on fractions of the fade that four places can write: what lies
                    nearer than that to either end is put where it can be told from it. */
                const auto lead = std::clamp (stepSeconds / fade.duration, 2.0e-4, 0.05);
                auto& points = fade.points;
                auto rose = false, fell = false;
                points.push_back ({ 0.0, curve[first].db });

                const auto put = [&] (double part, double db)
                {
                    if (! alike (db, points.back().db))
                        (db > points.back().db ? rose : fell) = true;

                    if (points.size() > 1 && part <= points.back().seconds + 1.0e-9)
                        points.back().db = db;
                    else
                        points.push_back ({ part, db });
                };

                /*  WHERE IT BEGINS ELSEWHERE THAN IT IS, it goes there first: a drawing's
                    first level is where it starts on the page, and the fade starts where
                    the sound is. Left to itself a rise from silence began at -120 and not
                    at the bottom of Live's fader. */
                if (forced || std::abs (from - points.front().db) > 0.05)
                    put (lead, points.front().db);

                auto arrival = points.front().db;

                for (auto at = first + 1; at < curve.size() && curve[at].seconds <= end + 1.0e-9; ++at)
                {
                    arrival = curve[at].db;

                    if (curve[at].seconds < end - 1.0e-9)
                        put (std::clamp ((curve[at].seconds - start) / fade.duration, lead, 1.0 - lead), arrival);
                }

                //  A slope to the bottom is one to where it arrives, and silence from there.
                if (fade.levelDb < arrival - 0.05 && points.back().seconds < 1.0 - lead * 1.5)
                    put (1.0 - lead, arrival);

                put (1.0, fade.levelDb);
                turns = rose && fell;
                return fade;
            }

            /*  HOW FAR ALONG a send is at each point of a curve that goes one way, both as
                fractions of the whole - or nothing, where a straight line is within a
                quarter of a decibel of it wherever it is heard. */
            static std::vector<std::pair<double, double>> alongOf (const std::vector<CurvePoint>& line, double start, double end)
            {
                const auto fromDb = line.front().db, toDb = line.back().db;
                std::vector<std::pair<double, double>> along;
                auto bends = false;
                auto partBefore = 0.0, alongBefore = 0.0;

                for (std::size_t at = 1; at < line.size(); ++at)
                {
                    const auto isLast = at + 1 == line.size();
                    const auto part = isLast ? 1.0 : std::clamp ((line[at].seconds - start) / (end - start), 0.001, 0.999);
                    const auto far = isLast ? 1.0 : std::clamp ((line[at].db - fromDb) / (toDb - fromDb), 0.0, 1.0);

                    //  Along the piece and not at its ends alone: a slope that starts below hearing is heard later.
                    for (const auto within : { 0.25, 0.5, 0.75, 1.0 })
                    {
                        const auto there = fromDb + (toDb - fromDb) * (alongBefore + (far - alongBefore) * within);
                        const auto straight = fromDb + (toDb - fromDb) * (partBefore + (part - partBefore) * within);
                        bends = bends || std::abs (std::max (there, unheardDb) - std::max (straight, unheardDb)) > 0.25;
                    }

                    //  Two points at one place, written to four, are one.
                    if (! isLast && (along.empty() || part - along.back().first > 1.5e-4 || std::abs (far - along.back().second) > 1.0e-3))
                        along.push_back ({ part, far });

                    partBefore = part;
                    alongBefore = far;
                }

                if (! bends)
                    along.clear();

                return along;
            }

            /*  THE FADES OF A SEND: one for each way its curve goes (audit 2026-12-27,
                import-5), at its second; where it holds still, nothing. A send's fade
                has no drawing in decibels, but it has a shape - how far along at each
                moment - and one that goes one way is drawn with it. */
            std::vector<FadeOut> sendFades (const Drawing& drawing, const std::string& mix, double from, bool forced, bool& wavers) const
            {
                struct Run
                {
                    std::vector<CurvePoint> line;       ///< from where the send is, to where it goes
                    bool up = false;
                };

                constexpr std::size_t mostRuns = 12;
                const auto& curve = drawing.points;

                const auto runsOf = [&] (bool overStills)
                {
                    std::vector<Run> runs;
                    auto written = from, now = curve.front().db;
                    auto moving = false;

                    if (forced || ! alike (now, from))
                    {
                        runs.push_back ({ { { 0.0, from }, { 0.0, now } }, now > from });
                        written = now;
                        moving = ! forced;      // cut short, it is put there first, and goes on from there
                    }

                    for (std::size_t at = 1; at < curve.size(); ++at)
                    {
                        const auto& a = curve[at - 1];
                        const auto& b = curve[at];

                        //  The end of a slope is still the slope, though nobody hears it or it is a hair long.
                        const auto trails = moving && ! same (b.db, a.db, 1.0e-9) && (b.db > a.db) == runs.back().up
                                              && b.db > laws.silenceDb + 0.01
                                              && (b.db <= unheardDb || b.seconds - a.seconds <= stepSeconds * 1.5);

                        if (alike (b.db, now) && ! trails)
                        {
                            moving = moving && overStills;
                            now = now <= unheardDb ? b.db : now;
                            continue;
                        }

                        const auto up = b.db > now;

                        if (moving && runs.back().up == up)
                        {
                            if (overStills && a.seconds > runs.back().line.back().seconds)
                                runs.back().line.push_back ({ a.seconds, runs.back().line.back().db });
                        }
                        else
                        {
                            runs.push_back ({ { { a.seconds, written } }, up });

                            if (std::abs (a.db - written) > 0.05)
                                runs.back().line.push_back (a);
                        }

                        runs.back().line.push_back (b);
                        moving = true;
                        now = written = b.db;
                    }

                    return runs;
                };

                auto runs = runsOf (false);

                if (runs.size() > mostRuns)
                    runs = runsOf (true);

                //  One that wavers is where it ends: a cue for each turn of a tremolo is no show anybody can read.
                if (runs.size() > mostRuns)
                {
                    wavers = true;
                    const CurvePoint begins { runs.front().line.front().seconds, from }, ends = runs.back().line.back();
                    runs.clear();

                    if (forced || ! alike (ends.db, from))
                        runs.push_back ({ { begins, ends }, ends.db > from });
                }

                std::vector<FadeOut> fades;
                auto free = 0.0;        // each begins where the one before it has ended

                for (const auto& run : runs)
                {
                    const auto fromDb = run.line.front().db, toDb = run.line.back().db;
                    auto start = drawing.snapped (run.line.front().seconds);
                    const auto end = std::max (start, drawing.snapped (run.line.back().seconds));
                    const auto isStep = end - start <= stepSeconds * 1.5;

                    if (isStep)
                        start = end;

                    FadeOut fade;
                    fade.levelMoves = false;
                    fade.wait = std::max (start, free);
                    fade.duration = std::max (end - fade.wait, laws.sampleSeconds);
                    fade.sends[mix] = clampDb (std::round (toDb * 1000.0) / 1000.0 + 0.0, laws.silenceDb);    // and never "-0"
                    free = fade.wait + fade.duration;

                    if (! isStep && std::abs (toDb - fromDb) > 0.05)
                        fade.along = alongOf (run.line, start, end);

                    fades.push_back (std::move (fade));
                }

                return fades;
            }

            /*  WHAT AN EARLIER SCENE LEFT TO COME OF A CLIP'S CURVE IS CALLED OFF (BZB;
                proofread 2026-12-28, B5) when its track launches another clip or is
                stopped, as Live cuts it there - and when this scene moves the same
                thing: a bus dipped by one scene came back up in the middle of the next,
                which had kept it down. A curve two clips have a hand in goes on while
                either does.

                BUT NOT THE END OF THE SOUND ITSELF, where that is silence (audit 2027-01-02,
                C28): whatever its level is moved to meanwhile, it still fades out there,
                unless a clip of this scene has what it follows. */
            void callOff (int sceneIndex, const Scene& scene, const Sound& sound, const std::vector<Made>& made, Step& step)
            {
                const auto waiting = state.flights.find (sound.key);

                if (waiting == state.flights.end())
                    return;

                std::erase_if (waiting->second, [&] (const State::Flight& flight)
                {
                    const auto ended = [&] (const std::string& by) { return endedHere.count (by) != 0; };
                    const auto again = std::any_of (made.begin(), made.end(), [&flight] (const Made& one) { return one.what == flight.what; });
                    const auto isTaken = [this] (const Term& term) { return pullOn (term) != nullptr; };

                    //  Or every fader it is of is another clip's from here on (C28, read by others).
                    const auto over = std::all_of (flight.by.begin(), flight.by.end(), ended)
                                        || (! flight.toCome.empty() && flight.toCome.size() == flight.ofTerms
                                              && std::all_of (flight.toCome.begin(), flight.toCome.end(), isTaken));

                    const auto isItsEnd = ! over && ! flight.itsEnd.empty()
                                            && std::none_of (flight.itsEnd.begin(), flight.itsEnd.end(), isTaken);

                    if (isItsEnd)
                        return false;

                    //  One that ends elsewhere than in silence is not taken up again past the move that follows it: said.
                    if (again && ! over && ! flight.toCome.empty() && ! std::all_of (flight.toCome.begin(), flight.toCome.end(), isTaken)
                          && state.lateSaid.insert (sound.key).second)
                        out.notes.push_back ({ Note::Kind::approximated, sceneIndex, sound.trackName, "\"" + sound.name + "\" is still on its way along "
                                               "a curve of an earlier scene as this one moves it: Live goes on with that curve, and here it stays "
                                               "where this scene puts it" });

                    //  One already on its way is taken over by the fade that follows it.
                    if (over || (again && flight.waits))
                    {
                        StopOut stop;
                        stop.key = "stop:" + scene.id + ":" + flight.fade;
                        stop.scene = sceneIndex;
                        stop.target = flight.fade;
                        stop.name = "Stop " + flight.name + (flight.name.find (sound.name) == std::string::npos ? " on " + sound.name : std::string());
                        step.stops.push_back (std::move (stop));
                    }
                    else if (! again && std::any_of (flight.by.begin(), flight.by.end(), ended))
                    {
                        out.notes.push_back ({ Note::Kind::approximated, sceneIndex, sound.trackName, "\"" + sound.name + "\" is still "
                                               "being moved by two clips of an earlier scene as this one, and this scene ends one of them: "
                                               "Live cuts that one's curve where it is, and here both go on to their ends" });
                    }

                    return over || again;
                });
            }

            /*  Whether what silences a sound at the end of this scene is undone by a clip
                of a later one, while the sound still plays in Live. */
            bool comesBack (const Track& track, int sceneIndex, const State::Standing* stood) const
            {
                const auto until = endsAt (track, sceneIndex);
                const auto itsOwn = isLive (track) ? std::string() : track.id;
                const auto& every = waysFrom (track.id);

                return std::any_of (every.begin(), every.end(), [&] (const Path& path)
                {
                    const auto* mix = mixNamed (path.mix);

                    if (mix == nullptr || (mix->pair < 0 && ! mix->aux))
                        return false;

                    for (const auto& term : path.terms)
                    {
                        const auto* pull = pullOn (term);
                        const auto isShared = stood != nullptr && std::find (stood->common.begin(), stood->common.end(), term) != stood->common.end();

                        if ((pull != nullptr ? pull->bend->points.back().db : foundDb (stood, isShared ? std::string() : path.mix, term, true)) <= laws.floorDb + 0.01
                              && ! opens (term, sceneIndex, until, itsOwn))
                            return false;
                    }

                    for (const auto& id : switchesOn (path))
                    {
                        const auto* pull = pullOn (switchOf (id));

                        if (! (pull != nullptr ? onAt (*pull->bend, afterwards) : isFoundOn (stood, id))
                              && ! opens (switchOf (id), sceneIndex, until, itsOwn))
                            return false;
                    }

                    return true;
                });
            }

            void follow (int sceneIndex, const Scene& scene, const Track& track, Sound& sound, const Outs& outs, bool launched, Step& step)
            {
                const auto note = [&] (Note::Kind kind, const std::string& text)
                {
                    out.notes.push_back ({ kind, sceneIndex, sound.trackName, text });
                };

                auto& rows = state.rows[sound.key];
                auto& unsettled = state.unsettled[sound.key];
                const auto turns = turnsOf (outs);
                const auto offAfter = turns.back().off;
                const auto offBefore = launched ? turns.front().off
                                                : std::any_of (outs.ways.begin(), outs.ways.end(), [] (const Way& way) { return way.wayBefore; })
                                                    && std::none_of (outs.ways.begin(), outs.ways.end(),
                                                                     [] (const Way& way) { return way.wayBefore && way.onBefore; });
                const auto itTurns = offBefore != turns.front().off || turns.size() > 1;
                std::vector<Made> made;

                //  What a curve is of: its bends, their terms, and the tracks whose clips they are.
                const auto collect = [] (const std::vector<const Pull*>& pulls, std::set<const Bend*>& bends, Made& one)
                {
                    for (const auto* pull : pulls)
                        if (bends.insert (pull->bend).second)
                        {
                            one.terms.push_back (pull->term);
                            one.by.insert (pull->move->by);
                        }
                };

                const auto collectSwitches = [&] (std::set<const Bend*>& bends, Made& one)
                {
                    for (const auto& way : outs.ways)
                    {
                        collect (way.switches, bends, one);

                        if (! way.switches.empty())
                            collect (way.sends, bends, one);
                    }
                };

                /*  CUT SHORT where a clip here takes over what one of an earlier scene was
                    still moving: Live jumps to the new clip's first value, and the show is
                    wherever that curve had got to. Taken for finished, a clip that holds a
                    bus where the last one was to leave it wrote nothing, and the bus stayed
                    where it had been caught. */
                const auto isCutShort = [&unsettled] (const Made& one)
                {
                    const auto open = unsettled.find (one.what);

                    return open != unsettled.end()
                             && std::any_of (one.terms.begin(), one.terms.end(), [&open] (const Term& term)
                                             { return std::find (open->second.begin(), open->second.end(), term) != open->second.end(); });
                };

                const auto stands = state.standing.find (sound.key);
                const auto* const stood = launched || stands == state.standing.end() ? nullptr : &stands->second;

                //  What of its own time is still to come, and what of that another clip takes over here.
                auto fadesOut = false, hasLooseEnd = false, isTakenOver = false;

                if (stood != nullptr)
                    for (const auto& [mixKey, terms] : stood->found)
                        for (const auto& [term, found] : terms)
                            if (found.goesOn)
                            {
                                fadesOut = fadesOut || found.endsDb <= (term.what == Parameter::active ? 0.5 : laws.floorDb + 0.01);
                                hasLooseEnd = hasLooseEnd || found.isLoose;
                                isTakenOver = isTakenOver || (! found.isLoose && pullOn (term) != nullptr);
                            }

                if (fadesOut && ! sound.loops && state.endSaid.insert (sound.key).second)
                    note (Note::Kind::info, "\"" + sound.name + "\" fades out at its very end: this scene, and any after it, is read as fired "
                                            "before that" + (hasLooseEnd ? ", and where one of them moves it, its end may be cut short there" : ""));

                /*  A LANE IS THE SOUND'S FOR AS LONG AS IT PLAYS: where another clip takes over
                    what it draws, Live lets go of it and the show does not. */
                if (isTakenOver)
                    note (Note::Kind::approximated, "another clip takes over a fader \"" + sound.name + "\" has a curve of its own on: Live lets go of "
                                                    "the curve there, and here the cue keeps it, " + (sound.loops ? "at every pass" : "to its end"));

                //  Brought up by this scene, where its own lane has taken it to the bottom for good.
                const auto isLifted = [&] (const std::string& mixKey)
                {
                    if (stood == nullptr)
                        return false;

                    const auto of = stood->found.find (mixKey);

                    return of != stood->found.end() && std::any_of (of->second.begin(), of->second.end(), [this] (const auto& one)
                    {
                        return one.first.what != Parameter::active && ! one.second.goesOn && one.second.endsDb <= laws.floorDb + 0.01
                                 && pullOn (one.first) != nullptr;
                    });
                };

                //  --- Its level: the faders every way crosses, and silence where every way is off --
                {
                    Made one;
                    std::set<const Bend*> bends;
                    collect (outs.level.faders, bends, one);
                    const auto byFader = ! bends.empty();
                    auto wanted = laws.silenceDb;

                    /*  A SWITCH CAUGHT BEFORE ITS SECOND (audit 2027-01-02, C29): a clip that
                        holds it where the last one was to turn it turns nothing by the
                        mixer's word, and the turn was called off with the clip it was of.
                        A microphone to be closed eight seconds after one GO stayed open for
                        good when the next, which keeps it closed, came after five. */
                    Made bySwitches;
                    std::set<const Bend*> ofSwitches;
                    collectSwitches (ofSwitches, bySwitches);
                    const auto isCaught = ! launched && ! itTurns && isCutShort (bySwitches);

                    if (itTurns || isCaught)
                        collectSwitches (bends, one);

                    if (byFader || itTurns || isCaught || (launched && offBefore))
                    {
                        const auto moments = momentsOf (bends, turns, false);
                        const auto drawing = drawn (moments, [&] (std::size_t n)
                        {
                            const auto beats = moments.beats[n];
                            const auto db = isOffAt (turns, beats) ? laws.silenceDb : throughDb (outs.level, beats);
                            wanted = std::max (wanted, db);
                            return clampDb (db, laws.silenceDb);
                        });

                        //  What it starts at is the cue's own, where the cue starts here.
                        if (launched)
                            sound.levelDb = drawing.points.front().db;

                        const auto now = levelNow (sound);

                        //  What the cue cannot give is said, not hidden by the clamp.
                        if (wanted > 12.05)
                            note (Note::Kind::approximated, "the fade would take \"" + sound.name + "\" to "
                                                            + osc::formatDouble (std::round (wanted * 10.0) / 10.0)
                                                            + " dB, and a cue's level stops at +12: it is quieter here than in Live");

                        if (stood != nullptr && (stood->buried || isLifted ({})) && wanted > laws.floorDb + 0.01)
                            note (Note::Kind::approximated, "\"" + sound.name + "\"'s lane ends in silence and this clip brings "
                                                            "it back in Live: a level cannot lift a lane's silence, so it stays "
                                                            "silent until the lane's end is redrawn");

                        const auto forced = ! launched && (isCutShort (one) || offBefore != turns.front().off);

                        if (auto fade = levelFade (drawing, now, forced, one.turns); fade.has_value())
                        {
                            rows[one.what] = fade->levelDb;

                            //  Or where the scenes after this one find it, which is not the end of the sound.
                            if (std::any_of (bends.begin(), bends.end(), [&outs] (const Bend* bend) { return outs.later.count (bend) != 0; }))
                            {
                                const auto isAWay = [] (const Way& way) { return ! way.sendShut; };
                                const auto isOff = std::any_of (outs.ways.begin(), outs.ways.end(), isAWay)
                                                     && std::none_of (outs.ways.begin(), outs.ways.end(), [&] (const Way& way) { return isAWay (way) && isOnLater (outs, way); });
                                rows[one.what] = isOff ? laws.silenceDb : clampDb (laterDb (outs, outs.level, false), laws.silenceDb);
                            }

                            one.fade = std::move (*fade);

                            if (isCaught && ! byFader)
                                one.fade.name = (offAfter ? "Mute - " : "Unmute - ") + sound.name;
                            else if (! itTurns)
                                one.fade.name = nameFrom (one.terms);
                            else if (offAfter)
                                one.fade.name = "Mute - " + sound.name;
                            else if (offBefore)
                                one.fade.name = "Unmute - " + sound.name;
                            else
                                one.fade.name = nameFrom (one.terms);

                            made.push_back (std::move (one));
                        }
                    }

                    if (itTurns)
                        note (Note::Kind::info, offAfter ? "switched off by the clip: \"" + sound.name + "\" is faded to silence and "
                                                           "kept running, as Live's mute keeps the track live (BDV)"
                                                         : "switched on by the clip: \"" + sound.name + "\" is faded back to its level (BDV)");
                }

                //  --- And each way out ---------------------------------------------
                auto wavers = false, bySwitch = false;
                Readings readings;

                for (const auto& [mixKey, at] : outs.byMix)
                {
                    Made one;
                    one.what = mixKey;
                    std::set<const Bend*> bends;

                    //  Of a way that stays shut whatever they do, nothing.
                    std::vector<const Way*> ways;

                    for (const auto index : at)
                        if (isOpenWay (outs.ways[index]) && ! outs.ways[index].off)
                            ways.push_back (&outs.ways[index]);

                    for (const auto* way : ways)
                        for (const auto* pulls : { &way->faders, &way->sends })
                            collect (*pulls, bends, one);

                    const auto byFader = ! bends.empty();

                    for (const auto* way : ways)
                        collect (way->switches, bends, one);

                    /*  Where every way is off, the level is what is silent, and the sends
                        wait: they are put where they are wanted once a way is on. */
                    if (bends.empty() && ! itTurns && ! (launched && std::any_of (at.begin(), at.end(), [&] (std::size_t index) { return outs.ways[index].off; })))
                        continue;

                    const auto* mix = mixNamed (mixKey);
                    const auto lane = outs.lanedDb.find (mixKey);
                    const auto lanedDb = lane != outs.lanedDb.end() ? lane->second : 0.0;
                    auto loudest = laws.silenceDb;

                    const auto valueAt = [&] (double beats)
                    {
                        //  Off, and on again later in the scene: as the switches will be.
                        auto when = beats;

                        if (isOffAt (turns, beats))
                            for (const auto& turn : turns)
                                if (turn.beats > beats && ! turn.off)
                                {
                                    when = turn.beats;
                                    break;
                                }

                        auto db = laws.silenceDb, gain = 0.0;
                        auto heard = 0;

                        for (const auto* way : ways)
                            if (isOnAt (*way, when))
                                if (const auto through = throughDb (*way, beats); through > laws.silenceDb + 0.01)
                                {
                                    ++heard;
                                    gain += gainOfDb (through);
                                    db = through;
                                }

                        if (heard > 1)
                            db = 20.0 * std::log10 (gain);

                        if (db <= laws.silenceDb + 0.01)
                            return laws.silenceDb;

                        loudest = std::max (loudest, db - lanedDb);
                        return clampDb (db - lanedDb, laws.silenceDb);
                    };

                    //  A DIRECT OUT PLAYS AT THE CUE'S LEVEL, and has no send to move (audit 2026-12-27, import-1).
                    if (mix->direct)
                    {
                        if (! offAfter && ! bends.empty() && ! alike (valueAt (afterwards), launched ? valueAt (0.0) : directBefore (outs, at)))
                            note (Note::Kind::approximated, "\"" + sound.name + "\" plays on \"" + mix->name + "\" by a direct out, "
                                                            "at the cue's own level: this move of its fader is not there");
                        continue;
                    }

                    if (lanedDb <= laws.floorDb + 0.01 || (ways.size() == 1 && isLifted (mixKey)))
                    {
                        if (byFader || ! bends.empty())
                            note (Note::Kind::approximated, "\"" + sound.name + "\"'s send to \"" + mix->name + "\" ends in silence, as "
                                                            "its clip draws it: no fade can lift that, so this move of it is not there");
                        continue;
                    }

                    if (offAfter && turns.size() == 1)
                        continue;

                    const auto noSwitches = std::all_of (ways.begin(), ways.end(), [] (const Way* way) { return way->switches.empty(); });
                    Drawing drawing;

                    if (byFader && ! itTurns && ! offBefore && noSwitches)
                    {
                        drawing = drawnOpen (ways, lanedDb, readingOf (bends, ways.size() > 1, readings), loudest);
                    }
                    else
                    {
                        const auto moments = momentsOf (bends, turns, ways.size() > 1 && byFader);
                        drawing = drawn (moments, [&] (std::size_t n) { return valueAt (moments.beats[n]); });
                    }

                    //  As far as the scene leaves a way on.
                    if (offAfter)
                        std::erase_if (drawing.points, [offFrom = secondsOf (turns.back().beats)] (const CurvePoint& point)
                                       { return point.seconds > offFrom - stepSeconds && point.seconds > 0.0; });

                    const auto madeBefore = made.size();
                    makeSends (one, drawing, sound, rows, launched, isCutShort (one) && ! launched, wavers, made);

                    //  And where the scenes after this one find it, which is not always where it ends.
                    if (made.size() > madeBefore && std::any_of (bends.begin(), bends.end(), [&outs] (const Bend* bend) { return outs.later.count (bend) != 0; }))
                    {
                        auto db = laws.silenceDb, gain = 0.0;
                        auto heard = 0;

                        for (const auto* way : ways)
                            if (const auto later = laterDb (outs, *way, ways.size() > 1); isOnLater (outs, *way) && later > laws.silenceDb + 0.01)
                            {
                                ++heard;
                                gain += gainOfDb (later);
                                db = later;
                            }

                        rows[mixKey] = heard == 0 ? laws.silenceDb
                                                  : clampDb ((heard > 1 ? 20.0 * std::log10 (gain) : db) - lanedDb, laws.silenceDb);
                    }

                    //  Nor what a loop's own lane, playing on, makes of a sum of two paths - or any curve still to come to its end.
                    if (stood != nullptr && (ways.size() > 1 || (at.size() > 1 && made.size() > madeBefore)))
                    {
                        auto isToCome = false, wanders = false;

                        if (const auto of = stood->found.find (mixKey); of != stood->found.end())
                            for (const auto& [term, found] : of->second)
                                if (found.goesOn)
                                {
                                    isToCome = true;
                                    wanders = wanders || found.wanders;
                                }

                        if (isToCome)
                            note (wanders ? Note::Kind::approximated : Note::Kind::info,
                                  "\"" + sound.name + "\" " + (sound.loops ? "loops with" : "has") + " a curve that goes on, on one of its paths to \""
                                  + mix->name + "\", and another clip moves the other: their sum here is Live's "
                                  + (wanders ? "where that curve rests, and near it elsewhere" : "until the end of that curve, and near it there"));
                    }

                    //  What the cue cannot give is said, as its level's is.
                    if (loudest > 12.05)
                        note (Note::Kind::approximated, "\"" + sound.name + "\"'s send to \"" + mix->name + "\" would go to "
                                                        + osc::formatDouble (std::round (loudest * 10.0) / 10.0)
                                                        + " dB over where its clip leaves it, and a send stops at +12: it is quieter "
                                                          "there than in Live");

                    for (auto& each : made)
                        if (each.what == mixKey)
                        {
                            each.fade.levelDb = levelNow (sound);
                            each.fade.name = byFader ? nameFrom (each.terms)
                                                     : (each.rises ? "Unmute - " : "Mute - ") + sound.name;
                            bySwitch = bySwitch || ! byFader;
                        }
                }

                if (wavers)
                    note (Note::Kind::approximated, "\"" + sound.name + "\" is moved up and down here more often than there are cues "
                                                    "to be made of it: it is taken to where the curve ends, in one move");

                if (bySwitch && ! itTurns)
                    note (Note::Kind::info, "switched by the clip: \"" + sound.name + "\" is heard another way too, so its sends "
                                            "through it are what is faded (BDV)");

                /*  A FADER THAT TAKES THE LAST WAY DOWN ENDS THE SOUND (QI) - unless a clip
                    of a later scene brings one back while it plays (proofread 2026-12-28):
                    Live plays on, silent, and a microphone closed by one clip and opened by
                    the next was a cue that had ended. A send does not, nor a switch: they
                    are as often brought back. */
                if (! launched && ! made.empty())
                {
                    const auto shutByAFader = [&] (const Way& way)
                    {
                        return way.faderShut || std::any_of (way.faders.begin(), way.faders.end(), [&] (const Pull* pull)
                                                             { return pull->bend->points.back().db <= laws.floorDb + 0.01; });
                    };

                    const auto levelShut = shutByAFader (outs.level);
                    auto moved = ! outs.level.faders.empty(), switched = false;

                    for (const auto& way : outs.ways)
                    {
                        moved = moved || ! way.faders.empty();
                        switched = switched || ! way.switches.empty();
                    }

                    /*  One closed by its own clip long before is closed (audit 2027-01-02, C28),
                        though nobody knows that it got there: said. */
                    const auto isClosed = [&] (const Way& way)
                    { return way.isOver || (isWayAt (way, afterwards) && ! way.off ? levelShut || shutByAFader (way) : ! way.heardBefore); };

                    if (moved && ! switched && (levelShut || sound.directOut.empty())
                          && std::any_of (outs.ways.begin(), outs.ways.end(), [] (const Way& way) { return way.heardBefore; })
                          && std::all_of (outs.ways.begin(), outs.ways.end(), isClosed)
                          && ! comesBack (track, sceneIndex, stood))
                    {
                        if (std::any_of (outs.ways.begin(), outs.ways.end(), [] (const Way& way) { return way.isOver; }))
                            note (Note::Kind::info, "\"" + sound.name + "\" is stopped as its last way out closes: its own clip has closed another by then, "
                                                    "and this scene is read as fired after that");

                        std::max_element (made.begin(), made.end(), [] (const Made& a, const Made& b)
                                          { return a.fade.wait + a.fade.duration < b.fade.wait + b.fade.duration; })->fade.stopWhenDone = true;
                    }
                }

                if (! launched)
                    callOff (sceneIndex, scene, sound, made, step);

                //  And what this scene has taken over is found where its clips leave it.
                if (! launched && stands != state.standing.end())
                    for (auto& [mixKey, terms] : stands->second.found)
                        std::erase_if (terms, [this] (const auto& one) { return pullOn (one.first) != nullptr; });

                //  --- Into the step ------------------------------------------------
                const auto base = launched ? "fade:" + scene.id + ":" + track.id + ":in" : keyFor (scene, track.id, sound);
                const auto hasLevel = ! made.empty() && made.front().what.empty();
                std::stable_sort (made.begin() + (hasLevel ? 1 : 0), made.end(),
                                  [] (const Made& a, const Made& b) { return a.fade.wait < b.fade.wait; });

                for (const auto& one : made)
                    unsettled.erase (one.what);

                auto number = 0;

                for (auto& one : made)
                {
                    auto& fade = one.fade;
                    fade.key = ownKey (one.what.empty() || (number == 0 && ! hasLevel) ? base : base + ":send" + std::to_string (number));
                    number += one.what.empty() ? 0 : 1;
                    fade.scene = sceneIndex;
                    fade.target = sound.key;

                    if (const auto waits = fade.wait > 0.0005; waits || one.turns)
                    {
                        const auto isItsEnd = launched && waits && ((one.what.empty() && fade.levelDb <= laws.silenceDb + 0.01)
                                                                      || (! one.what.empty() && fade.sends.at (one.what) <= laws.floorDb + 0.01))
                                                && ! one.terms.empty()
                                                && std::all_of (one.terms.begin(), one.terms.end(), [&] (const Term& term)
                                                                { const auto* pull = pullOn (term); return pull != nullptr && outs.later.count (pull->bend) != 0; });
                        std::vector<Term> toCome;

                        for (const auto& term : one.terms)
                            if (const auto* pull = pullOn (term); launched && pull != nullptr && outs.later.count (pull->bend) != 0)
                                toCome.push_back (term);

                        state.flights[sound.key].push_back ({ one.what, fade.key, fade.name, one.by, waits, isItsEnd ? one.terms : std::vector<Term> {},
                                                              std::move (toCome), one.terms.size() });
                    }

                    if (fade.wait + fade.duration > laws.sampleSeconds + 1.0e-6)
                    {
                        curvesSeen = true;

                        for (const auto& term : one.terms)
                            unsettled[one.what].push_back (term);
                    }

                    step.fades.push_back (std::move (fade));
                }
            }

            static bool isOpenWay (const Way& way) { return ! way.sendShut && ! way.faderShut; }

            /*  THE SENDS OF ONE BUS GO DOWN AS ONE, a dozen of them under a recorded fader:
                the curves they share are read once for all of them, at the moments of
                those curves. */
            struct Reading
            {
                Moments moments;
                std::map<const Bend*, std::vector<double>> values;      ///< in step with the moments' beats
            };

            using Readings = std::map<std::pair<std::set<const Bend*>, bool>, Reading>;

            const Reading& readingOf (const std::set<const Bend*>& bends, bool summed, Readings& known) const
            {
                auto& reading = known[{ bends, summed }];

                if (reading.moments.beats.empty())
                {
                    reading.moments = momentsOf (bends, {}, summed);

                    for (const auto* bend : bends)
                    {
                        auto& values = reading.values[bend];
                        values.reserve (reading.moments.beats.size());

                        for (const auto beats : reading.moments.beats)
                            values.push_back (bendAt (*bend, beats));
                    }
                }

                return reading;
            }

            static const SendOut* sendOf (const Sound& sound, const std::string& mixKey)
            {
                const auto found = std::find_if (sound.sends.begin(), sound.sends.end(), [&mixKey] (const SendOut& one) { return one.mix == mixKey; });
                return found != sound.sends.end() ? &*found : nullptr;
            }

            /** What the open ways into one mix make of its send, where no switch has a hand in it. */
            Drawing drawnOpen (const std::vector<const Way*>& ways, double lanedDb, const Reading& reading, double& loudest) const
            {
                struct Line
                {
                    double fixedDb = 0.0, gain = 0.0;
                    std::vector<const double*> moving;
                };

                std::vector<Line> lines;

                for (const auto* way : ways)
                {
                    lines.push_back ({ way->fixedDb, gainOfDb (way->fixedDb), {} });

                    for (const auto* pulls : { &way->faders, &way->sends })
                        for (const auto* pull : *pulls)
                            lines.back().moving.push_back (reading.values.at (pull->bend).data());
                }

                return drawn (reading.moments, [&] (std::size_t n)
                {
                    auto db = laws.silenceDb, gain = 0.0;
                    auto heard = 0;

                    for (const auto& line : lines)
                    {
                        auto through = line.fixedDb;
                        auto rests = false;

                        for (const auto* values : line.moving)
                        {
                            rests = rests || values[n] <= laws.silenceDb + 0.01;
                            through += values[n];
                        }

                        if (rests || through <= laws.silenceDb + 0.01)
                            continue;

                        ++heard;
                        db = through;
                        gain += line.moving.empty() ? line.gain : ways.size() > 1 ? gainOfDb (through) : 0.0;
                    }

                    if (heard == 0)
                        return laws.silenceDb;

                    db = (heard > 1 ? 20.0 * std::log10 (gain) : db) - lanedDb;
                    loudest = std::max (loudest, db);
                    return clampDb (db, laws.silenceDb);
                });
            }

            //  Where a sound's level is: where its last fade leaves it, or its cue's own.
            double levelNow (const Sound& sound) const
            {
                if (const auto rows = state.rows.find (sound.key); rows != state.rows.end())
                    if (const auto level = rows->second.find (std::string()); level != rows->second.end())
                        return level->second;

                return sound.levelDb;
            }

            //  Where a direct out stood before the scene, as its ways do.
            double directBefore (const Outs& outs, const std::vector<std::size_t>& at) const
            {
                auto db = laws.silenceDb;

                for (const auto index : at)
                    if (const auto& way = outs.ways[index]; way.heardBefore)
                    {
                        db = way.fixedDb;

                        for (const auto* pulls : { &way.faders, &way.sends })
                            for (const auto* pull : *pulls)
                                db += heldDb (pull->term);
                    }

                return std::max (db, laws.silenceDb);
            }

            void makeSends (const Made& of, const Drawing& drawing, Sound& sound, std::map<std::string, double>& rows, bool launched,
                            bool forced, bool& wavers, std::vector<Made>& made) const
            {
                if (drawing.points.empty())
                    return;

                const auto existing = std::find_if (sound.sends.begin(), sound.sends.end(),
                                                    [&of] (const SendOut& one) { return one.mix == of.what; });

                //  What it starts at is the cue's own, where the cue starts here.
                if (launched && existing != sound.sends.end())
                    existing->levelDb = drawing.points.front().db;

                const auto left = rows.find (of.what);
                const auto now = left != rows.end() ? left->second
                               : existing != sound.sends.end() ? existing->levelDb : laws.silenceDb;
                auto from = now;

                for (auto& fade : sendFades (drawing, of.what, now, forced, wavers))
                {
                    auto one = of;
                    const auto to = fade.sends.at (of.what);
                    one.rises = to > from;
                    from = rows[of.what] = to;
                    one.fade = std::move (fade);
                    made.push_back (std::move (one));
                }
            }

            //  The clip a curve is named after: the first of the scene to have a hand in it, on a fader before a switch.
            std::string nameFrom (const std::vector<Term>& terms) const
            {
                for (const auto switches : { false, true })
                    for (const auto& move : movesHere)
                        for (const auto& term : terms)
                            if (const auto* pull = pullOn (term); pull != nullptr && pull->move == &move
                                  && (term.what == Parameter::active) == switches)
                                return move.name;

                return "Fade";
            }

            /*  A FADE'S KEY: the scene's and the track's whose mixer moved, the sound's too
                where it moved others, as it always was - so that a set imported again
                is the same show. */
            std::string keyFor (const Scene& scene, const std::string& trackId, const Sound& sound) const
            {
                for (const auto& move : movesHere)
                    if (move.shapes && goesThrough (trackId, move.track))
                        return keyOfMove (scene, move, sound);

                return "fade:" + scene.id + ":" + trackId + ":" + sound.key;
            }

            std::string keyOfMove (const Scene& scene, const Move& move, const Sound& sound) const
            {
                const auto* mover = graph.track (move.track);
                const auto through = std::count_if (state.playing.begin(), state.playing.end(),
                                                    [&] (const auto& playing) { return goesThrough (playing.first, move.track); });
                const auto shared = through > 1 || (mover != nullptr && mover->kind == Track::Kind::group);
                return "fade:" + scene.id + ":" + move.track + (shared ? ":" + sound.key : std::string());
            }

            /*  AND NO TWO ALIKE in a scene: two clips with a hand on one track - its own and
                a MIDI clip's - made two fades of one key, and the show refused the second
                (proofread 2026-12-28): a sound muted for ten seconds never came back. */
            std::set<std::string> keysHere;         ///< of the scene being read
            bool curvesSeen = false;                ///< whether any scene left a curve that takes time

            std::string ownKey (const std::string& wanted)
            {
                auto key = wanted;

                for (auto n = 2; ! keysHere.insert (key).second; ++n)
                    key = wanted + ":" + std::to_string (n);

                return key;
            }

            /*  AND THE EQ OF A SOUND, where a clip of the scene moves the one the cue has: a
                bus's own is not it. */
            void followEq (int sceneIndex, const Scene& scene, const std::string& trackId, const Sound& sound, Step& step)
            {
                for (const auto& move : movesHere)
                {
                    if (! move.shapes || move.eq.empty() || ! goesThrough (trackId, move.track))
                        continue;

                    FadeOut fade;
                    fade.levelMoves = false;

                    for (const auto& one : move.eq)
                        if (! sound.eqs.empty() && sound.eqs.front() == one.device)
                            fade.eq.push_back (one);

                    if (fade.eq.size() < move.eq.size())
                        out.notes.push_back ({ Note::Kind::dropped, sceneIndex, nameOf (move.track), "\"" + move.name + "\" moves an EQ "
                                               "Eight that is not the one \"" + sound.name + "\" has: a cue has one, and it is left out" });

                    if (fade.eq.empty())
                        continue;

                    fade.levelDb = levelNow (sound);
                    fade.key = ownKey (keyOfMove (scene, move, sound));
                    fade.name = move.name;
                    fade.scene = sceneIndex;
                    fade.target = sound.key;
                    fade.duration = move.eqSeconds;
                    step.fades.push_back (std::move (fade));
                }
            }

            /*  WHAT THE REPORT SAYS OF A CLIP THAT MOVES A MIXER, whatever became of it:
                what else it moves, and that nothing is there to be moved. */
            void sayOf (int sceneIndex, const Move& move, bool foldsIntoASound)
            {
                const auto note = [&] (Note::Kind kind, const std::string& text)
                {
                    out.notes.push_back ({ kind, sceneIndex, nameOf (move.track), text });
                };

                const auto* mover = graph.track (move.track);

                if (mover != nullptr && mover->kind == Track::Kind::returnTrack
                      && std::any_of (move.bends.begin(), move.bends.end(), [] (const auto& one) { return one.first.what != Parameter::active; }))
                    note (Note::Kind::dropped, "\"" + move.name + "\" moves the return's own fader or its sends, which the import does not "
                                               "follow: what goes there is at the level the set was saved with");

                const auto heard = std::any_of (state.playing.begin(), state.playing.end(),
                                                [&] (const auto& playing) { return goesThrough (playing.first, move.track); });

                if (heard || foldsIntoASound)
                {
                    if (heard || (mover != nullptr && isLive (*mover)))
                        for (const auto& unread : move.unread)
                            note (Note::Kind::dropped, unread);

                    //  Live plays its curve again at every pass, for as long as the clip is on.
                    if (move.loops && std::any_of (move.bends.begin(), move.bends.end(), [] (const auto& one)
                                                   { return ! alike (one.second.points.front().db, one.second.points.back().db)
                                                              || one.second.points.size() > 2; }))
                        note (Note::Kind::approximated, "\"" + move.name + "\" loops in Live, its curve with it: the first pass of it is "
                                                        "what is imported");
                    return;
                }

                if (mover == nullptr || mover->kind == Track::Kind::group)
                    return;

                const auto* fed = isCarrier (*mover) && ! isLive (*mover) ? sourceFor (*mover) : mover;

                //  A bus that other buses feed is fed.
                if (fed == nullptr && carriesSomething (*mover))
                    fed = mover;

                if (fed == nullptr)
                    note (Note::Kind::info, "the track listens with its monitoring In and nothing feeds it: its clip is "
                                            "silent in Live, and is not imported");
                else if (mover->kind != Track::Kind::returnTrack
                           || std::none_of (move.bends.begin(), move.bends.end(), [] (const auto& one) { return one.first.what == Parameter::active; }))
                    note (Note::Kind::info, "nothing is playing on \"" + fed->name + "\" for the clip to shape: "
                                            "where it leaves the mixer is kept for what comes after");
            }

            /*  Whether any sound of the set goes through this track. */
            bool carriesSomething (const Track& bus) const
            {
                return std::any_of (set.tracks.begin(), set.tracks.end(), [&] (const Track& track)
                {
                    return track.id != bus.id && track.kind == Track::Kind::audio && (! isCarrier (track) || isLive (track))
                             && goesThrough (track.id, bus.id);
                });
            }

            std::string mixNameOf (const std::string& key) const
            {
                const auto* mix = mixNamed (key);
                return mix != nullptr ? mix->name : key;
            }

            /*  WHERE A SCENE LEAVES THE MIXER once its clips have played (QU's third
                law): each curve's last value, or where the clip's end cuts it. */
            void settle()
            {
                for (const auto& [term, pull] : pulled)
                {
                    auto& held = state.held[term.trackId];
                    const auto value = pull.bend->points.back().db;

                    if (term.what == Parameter::volume)
                        held.volumeDb = std::max (value, laws.floorDb);
                    else if (term.what == Parameter::send && term.send >= 0 && static_cast<std::size_t> (term.send) < held.sendsDb.size())
                        held.sendsDb[static_cast<std::size_t> (term.send)] = std::max (value, laws.floorDb);
                    else if (term.what == Parameter::active)
                        held.active = value >= 0.5;
                }
            }

            /*  A SOUND ALREADY PLAYING, under the clips of this scene. */
            void followPlaying (int sceneIndex, const Scene& scene, const std::string& trackId, Sound& sound, Step& step)
            {
                const auto* track = graph.track (trackId);

                if (track == nullptr)
                    return;

                const auto& every = waysFrom (trackId);
                const auto touched = ! pulled.empty() && std::any_of (every.begin(), every.end(), [&] (const Path& path)
                {
                    const auto on = switchesOn (path);
                    return std::any_of (path.terms.begin(), path.terms.end(), [&] (const Term& term) { return pullOn (term) != nullptr; })
                             || std::any_of (on.begin(), on.end(), [&] (const std::string& id) { return pullOn (switchOf (id)) != nullptr; });
                });

                if (! touched)
                {
                    callOff (sceneIndex, scene, sound, {}, step);
                }
                else if (const auto stood = state.standing.find (sound.key); stood != state.standing.end())
                {
                    auto outs = outsOf (trackId, stood->second.common, [] (const Term&, const std::string&) { return std::optional<double> {}; },
                                        &stood->second);
                    outs.level.fixedDb += stood->second.baseDb - stood->second.sumDb;

                    //  A lane holds a level of its own, beside the row a fade moves.
                    outs.lanedDb = stood->second.lanedDb;
                    follow (sceneIndex, scene, *track, sound, outs, false, step);
                }

                followEq (sceneIndex, scene, trackId, sound, step);
            }

            /*  ONE CUE WHERE ONE WILL DO, once the whole set is walked: moves of one sound
                that begin together, last as long, go alike and are called off by the same
                scenes. Kept apart until then, for only a later scene says which of them it
                calls off. */
            void gather()
            {
                std::map<std::string, std::vector<std::size_t>> stopped;

                for (std::size_t at = 0; at < out.steps.size(); ++at)
                    for (const auto& stop : out.steps[at].stops)
                        stopped[stop.target].push_back (at);

                //  Whether a fade's shape is heard: a level with a drawing follows that.
                const auto hasShape = [] (const FadeOut& fade)
                {
                    return ! fade.sends.empty() || ! fade.eq.empty() || (fade.levelMoves && fade.points.size() < 2);
                };

                //  How far along a shape is, straight where it is none.
                const auto farAt = [] (const std::vector<std::pair<double, double>>& along, double part)
                {
                    std::pair<double, double> before { 0.0, 0.0 };

                    for (const auto& point : along)
                    {
                        if (point.first >= part)
                            return point.first > before.first ? before.second + (point.second - before.second) * (part - before.first)
                                                                                  / (point.first - before.first)
                                                              : point.second;
                        before = point;
                    }

                    return before.first < 1.0 ? before.second + (1.0 - before.second) * (part - before.first) / (1.0 - before.first) : 1.0;
                };

                const auto within = [&farAt] (const FadeOut& a, const FadeOut& b)
                {
                    return std::all_of (a.along.begin(), a.along.end(), [&] (const auto& point) { return same (farAt (b.along, point.first), point.second, 4.0e-3); });
                };

                const auto joins = [&hasShape, &within] (const FadeOut& a, const FadeOut& b)
                {
                    return ! (a.levelMoves && b.levelMoves) && ((within (a, b) && within (b, a)) || ! hasShape (a) || ! hasShape (b))
                             && std::none_of (b.sends.begin(), b.sends.end(), [&a] (const auto& send) { return a.sends.count (send.first) != 0; });
                };

                std::set<std::string> joined;

                for (auto& step : out.steps)
                {
                    std::vector<FadeOut> kept;
                    std::map<std::tuple<std::string, double, double, std::vector<std::size_t>>, std::vector<std::size_t>> together;

                    for (auto& fade : step.fades)
                    {
                        if (fade.rate.has_value())
                        {
                            kept.push_back (std::move (fade));
                            continue;
                        }

                        const auto by = stopped.find (fade.key);
                        auto& others = together[{ fade.target, std::round (fade.wait * 1.0e4), std::round (fade.duration * 1.0e3),
                                                  by != stopped.end() ? by->second : std::vector<std::size_t> {} }];
                        const auto with = std::find_if (others.begin(), others.end(), [&] (std::size_t at) { return joins (kept[at], fade); });

                        if (with == others.end())
                        {
                            others.push_back (kept.size());
                            kept.push_back (std::move (fade));
                            continue;
                        }

                        auto& one = kept[*with];

                        if (! hasShape (one))
                            one.along = fade.along;

                        if (fade.levelMoves)
                        {
                            one.levelMoves = true;
                            one.levelDb = fade.levelDb;
                            one.points = fade.points;
                        }

                        one.sends.insert (fade.sends.begin(), fade.sends.end());
                        one.eq.insert (one.eq.end(), fade.eq.begin(), fade.eq.end());
                        one.stopWhenDone = one.stopWhenDone || fade.stopWhenDone;
                        joined.insert (fade.key);
                    }

                    step.fades = std::move (kept);
                }

                for (auto& step : out.steps)
                    std::erase_if (step.stops, [&joined] (const StopOut& stop) { return joined.count (stop.target) != 0; });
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

                        if (b.beats <= startBeat || (b.beats > lastBeat && a.beats >= lastBeat))
                            continue;

                        //  A slope the clip's end cuts goes as far as that (audit 2027-01-02, C64).
                        const auto until = std::min (b.beats, lastBeat);
                        const auto to = valueOf7 (b.beats > lastBeat ? envelopeValue (envelope, lastBeat) : b.value);

                        if (to == now)
                            continue;

                        const auto from = std::max (a.beats, startBeat);

                        if (until - from < 1.0e-6)
                            send (until, to, to, 0.0);
                        else
                            send (from, now, to, until - from);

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

                for (const auto& [targetId, synthetic] : movesByTrack)
                    if (const auto* target = graph.track (targetId); target != nullptr)
                        addMove (*target, track.id, synthetic);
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
                        against that sound's beats. And whose last clip that ends, as
                        an empty slot with a stop button does. */
                    std::map<std::string, std::pair<const Clip*, double>> launchedHere;
                    endedHere.clear();

                    for (const auto& track : set.tracks)
                    {
                        if (sceneIndex >= track.slots.size())
                            continue;

                        const auto& slot = track.slots[sceneIndex];

                        if (! slot.clip.has_value())
                        {
                            if (slot.hasStop)
                                endedHere.insert (track.id);
                            continue;
                        }

                        const auto& clip = *slot.clip;

                        if (clip.deactivated)
                        {
                            out.notes.push_back ({ Note::Kind::dropped, index, track.name, "the clip \"" + clip.name
                                                   + "\" is deactivated in Live, and is not imported" });
                            continue;
                        }

                        launchedHere[track.id] = { &clip, startBeatOf (clip) };
                        endedHere.insert (track.id);
                    }

                    /*  AND WHAT ALL OF THEM DO TO THE MIXER, the MIDI clips' first (BDV) and
                        the tracks' own over them: what the sounds launched here, the live
                        inputs fired here and the sounds still playing are all read from. */
                    movesHere.clear();
                    pulled.clear();
                    keysHere.clear();

                    for (const auto& track : set.tracks)
                        if (track.kind == Track::Kind::midi)
                            if (const auto launched = launchedHere.find (track.id); launched != launchedHere.end())
                                midiClipFor (index, scene, track, *launched->second.first, step);

                    for (const auto& track : set.tracks)
                        if (track.kind != Track::Kind::midi)
                            if (const auto launched = launchedHere.find (track.id); launched != launchedHere.end())
                                addMove (track, track.id, *launched->second.first);

                    gatherPulls();

                    /*  A LIVE INPUT NOT YET RUNNING, its track on, is fired here
                        (BDU) - with the clip launched on it, when there is one. */
                    for (const auto& track : set.tracks)
                        if (isLive (track) && state.playing.count (track.id) == 0 && isOnHere (track.id))
                        {
                            step.sounds.push_back (liveFor (index, scene, track, launchedHere, step));
                            followEq (index, scene, track.id, step.sounds.back(), step);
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
                                state.forget (playing->second);
                                state.playing.erase (playing);
                            }
                        }

                        if (launched == launchedHere.end())
                            continue;

                        //  Off, and nothing switches it on while its clip plays.
                        if (! isOnHere (track.id) && ! opens (switchOf (track.id), index, endsAt (track, index), track.id))
                        {
                            out.notes.push_back ({ Note::Kind::dropped, index, track.name, "the track is switched off "
                                                   "in Live; its clip is not imported" });
                            continue;
                        }

                        step.sounds.push_back (soundFor (index, scene, track, *launched->second.first, launchedHere, step));
                    }

                    //  --- And what plays on: its level, its ways out, its EQ -------
                    for (const auto& [trackId, key] : state.playing)
                        followPlaying (index, scene, trackId, *state.sounds.at (key), step);

                    for (const auto& move : movesHere)
                    {
                        if (! move.shapes)
                            continue;

                        sayOf (index, move, std::any_of (step.sounds.begin(), step.sounds.end(), [&] (const Sound& sound)
                                                         { return goesThrough (sound.trackId, move.track); }));

                        /*  A GO IN LIVE IS A GO HERE, though its clips leave everything they
                            move where it is. */
                        step.still = step.still || std::any_of (state.playing.begin(), state.playing.end(), [&] (const auto& playing)
                                                                { return goesThrough (playing.first, move.track); });
                    }

                    settle();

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
                            fade.levelDb = levelNow (*sound);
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
                    }
                }

                gather();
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

            /*  WHAT NO SHOW CAN KNOW, said once: when the next GO is pressed. */
            void noteTheCurves()
            {
                if (curvesSeen)
                    out.notes.push_back ({ Note::Kind::info, -1, {}, "each scene is read as fired once the curves of the one before it "
                                           "are over: fired sooner, a fader its clips leave alone is in Live where its curve was cut, "
                                           "and here on its way to where that curve ends" });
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
        walker.noteTheCurves();
        walker.noteMaxDevices();
        walker.readHands();
        walker.flagResting();
        walker.noteLivesNeverFired();
        return std::move (walker.out);
    }
}

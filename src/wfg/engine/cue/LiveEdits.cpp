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

#include <wfg/engine/cue/LiveEdits.h>
#include <wfg/engine/cue/FxRows.h>
#include <wfg/engine/cue/LiveRows.h>

#include <wfg/engine/document/Schema.h>
#include <wfg/engine/document/ShowDocument.h>

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace wfg::cue
{
    namespace
    {
        /*  `/godot/<owner>/<id>/<row>`, the one shape the rows here have. */
        struct Parts
        {
            std::string owner;
            std::string id;
            std::string row;
        };

        std::optional<Parts> partsOf (const std::string& address)
        {
            constexpr std::string_view prefix = "/godot/";

            if (address.rfind (prefix, 0) != 0)
                return std::nullopt;

            const auto ownerEnd = address.find ('/', prefix.size());

            if (ownerEnd == std::string::npos)
                return std::nullopt;

            const auto idEnd = address.find ('/', ownerEnd + 1);

            if (idEnd == std::string::npos || address.find ('/', idEnd + 1) != std::string::npos)
                return std::nullopt;

            Parts parts;
            parts.owner = address.substr (prefix.size(), ownerEnd - prefix.size());
            parts.id = address.substr (ownerEnd + 1, idEnd - ownerEnd - 1);
            parts.row = address.substr (idEnd + 1);

            if (parts.id.empty() || parts.row.empty())
                return std::nullopt;

            return parts;
        }

        bool isEqRow (const Parts& parts)
        {
            return parts.owner == "cue" && parts.row.rfind ("eq", 0) == 0;
        }

        /*  THE DYNAMICS STAGE RIDES AS THE EQ DOES (namespace draft §141,
            BIE): its numbers, its switches, its detector and its key - the
            stage after the EQ, turned by the same hands in a show. Its reset
            already rode; a single turn of it did not. */
        bool isDynRow (const Parts& parts)
        {
            return parts.owner == "cue" && parts.row.rfind ("dyn", 0) == 0;
        }

        bool isSendRow (const Parts& parts)
        {
            return parts.owner == "send"
                   && (parts.row == "level" || parts.row == "on"
                       || parts.row == "pan" || parts.row == "width"
                       || parts.row == "balance" || parts.row == "swap");
        }

        /** Whether this row of a send is the one the layer holds. */
        bool sendRides (const LiveEdits::Send& send, const std::string& row)
        {
            if (row == "level") return send.level.has_value();
            if (row == "on")    return send.on.has_value();
            return send.placement.count (row) > 0;
        }

        /*  WHAT A CUE'S DCA MARK CARRIES rides live under the lock as its EQ
            does (namespace draft §50, ABQ): the knob above a DCA strip turned in
            a show is heard and seen at once, and kept or let go on unlock. And
            what that knob moves on an output and a canvas the DCA rides - the
            output's trim, the canvas's curve (§109, BBN) - by the same rule. */
        bool isMarkRow (const Parts& parts)
        {
            return (parts.owner == "cue" && (parts.row == "dcaCurve" || parts.row == "dcaOffset"))
                   || (parts.owner == "bus" && parts.row == "trim")
                   || (parts.owner == "canvas" && parts.row == "dcaCurve");
        }

        /*  The owner word a row held live is kept under, from what its
            identifier names now: identifiers are the show's, one space for
            every object, so the layer keys its rows by them alone.

            THE DOCUMENT'S OWN WORD (audit 2026-12-02). This knew a bus and a
            canvas and called everything else a cue, so an aux's dynamics reset
            under the lock - a Channel, addressed as `slot` - was kept to
            /godot/cue/<aux>/..., which the show refuses: Keep cleared the layer
            and the aux went back to its old dynamics. */
        std::string ownerOf (const juce::ValueTree& node)
        {
            const auto owner = doc::ShowDocument::addressOwnerFor (node.getType().toString().toStdString());

            return owner.empty() ? std::string ("cue") : std::string (owner);
        }

        //  An object's own row held live: a cue's EQ's, its dynamics' or its DCA mark's, an output's trim, a canvas's curve.
        bool isCueRow (const Parts& parts)
        {
            return isEqRow (parts) || isDynRow (parts) || isMarkRow (parts);
        }

        const doc::AttributeRow* rowFor (std::string_view owner, std::string_view name)
        {
            for (const auto* row : doc::Schema::rowsForOwner (owner))
                if (row->name == name)
                    return row;

            return nullptr;
        }

        /*  A send's value as the document would take it: parsed against the
            `send` row, in the text the writer would put in a file. */
        std::optional<std::string> sendText (const std::string& row, std::string_view text)
        {
            const auto* found = rowFor ("send", row);

            if (found == nullptr)
                return std::nullopt;

            const doc::Attribute attribute { "Send", found };
            doc::Value value;

            if (! doc::Schema::parseValue (attribute, text, value).ok)
                return std::nullopt;

            return doc::Schema::formatValue (attribute, value);
        }

        std::vector<osc::Value> withId (std::vector<osc::Value> args, std::size_t at, const std::string& id)
        {
            if (args.size() > at)
                args[at] = osc::Value::string (id);
            else
                args.push_back (osc::Value::string (id));

            return args;
        }

        /*  The Send a cue already has into a bus, by identifier, or empty. */
        std::string sendOfCueInto (const juce::ValueTree& cue, const std::string& busId)
        {
            for (const auto& child : cue)
                if (child.hasType ("Send") && child.getProperty ("bus").toString().toStdString() == busId)
                    return child.getProperty ("id").toString().toStdString();

            return {};
        }
    }

    //==========================================================================
    const std::string* LiveEdits::rowOf (const std::string& cueId, const std::string& row) const
    {
        const auto cue = rows.find (cueId);

        if (cue == rows.end())
            return nullptr;

        const auto found = cue->second.find (row);
        return found != cue->second.end() ? &found->second : nullptr;
    }

    std::string LiveEdits::rowsOf (const std::string& cueId) const
    {
        std::string out;
        const auto cue = rows.find (cueId);

        if (cue == rows.end())
            return out;

        for (const auto& [row, text] : cue->second)
        {
            if (! out.empty())
                out.push_back (' ');

            out += row;
        }

        return out;
    }

    const LiveEdits::Send* LiveEdits::sendOf (const std::string& sendId) const
    {
        const auto found = sends.find (sendId);
        return found != sends.end() ? &found->second : nullptr;
    }

    std::vector<std::string> LiveEdits::createdSendsOf (const std::string& cueId) const
    {
        std::vector<std::string> out;

        for (const auto& [id, send] : sends)
            if (send.created && send.cue == cueId)
                out.push_back (id);

        return out;
    }

    bool LiveEdits::sendsInto (const std::string& cueId, const std::string& busId) const
    {
        for (const auto& [id, send] : sends)
            if (send.created && send.cue == cueId && send.bus == busId)
                return true;

        return false;
    }

    std::size_t LiveEdits::size() const noexcept
    {
        std::size_t count = 0;

        for (const auto& [cue, riding] : rows)
            count += riding.size();

        for (const auto& [id, send] : sends)
            count += send.created ? 1u : (send.level.has_value() ? 1u : 0u) + (send.on.has_value() ? 1u : 0u)
                                            + send.placement.size();

        for (const auto& [id, values] : fx)
            count += values.size();

        return count;
    }

    const std::map<int, double>* LiveEdits::fxValuesOf (const std::string& fxId) const
    {
        const auto found = fx.find (fxId);
        return found != fx.end() ? &found->second : nullptr;
    }

    void LiveEdits::setFxValue (const std::string& fxId, int index, double value)
    {
        fx[fxId][index] = value;
        ++rev;
    }

    void LiveEdits::dropFxValue (const std::string& fxId, int index)
    {
        const auto insert = fx.find (fxId);

        if (insert == fx.end() || insert->second.erase (index) == 0)
            return;

        if (insert->second.empty())
            fx.erase (insert);

        ++rev;
    }

    void LiveEdits::setRow (const std::string& cueId, const std::string& row, std::string text)
    {
        rows[cueId][row] = std::move (text);
        ++rev;
    }

    void LiveEdits::dropRow (const std::string& cueId, const std::string& row)
    {
        const auto cue = rows.find (cueId);

        if (cue == rows.end() || cue->second.erase (row) == 0)
            return;

        if (cue->second.empty())
            rows.erase (cue);

        ++rev;
    }

    void LiveEdits::setSendValue (const std::string& sendId, const std::string& cueId, const std::string& busId,
                                  const std::string& row, std::string text)
    {
        auto& send = sends[sendId];

        if (! send.created)
        {
            send.cue = cueId;
            send.bus = busId;
        }

        if (row == "level")     send.level = std::move (text);
        else if (row == "on")   send.on = std::move (text);
        else                    send.placement[row] = std::move (text);

        ++rev;
    }

    void LiveEdits::dropSendValue (const std::string& sendId, const std::string& row)
    {
        const auto found = sends.find (sendId);

        if (found == sends.end() || found->second.created)
            return;

        if (row == "level")     found->second.level.reset();
        else if (row == "on")   found->second.on.reset();
        else                    found->second.placement.erase (row);

        if (! found->second.level.has_value() && ! found->second.on.has_value()
              && found->second.placement.empty())
            sends.erase (found);

        ++rev;
    }

    void LiveEdits::createSend (const std::string& sendId, const std::string& cueId, const std::string& busId,
                                std::string level)
    {
        Send send;
        send.cue = cueId;
        send.bus = busId;
        send.level = std::move (level);
        send.created = true;
        sends[sendId] = std::move (send);
        ++rev;
    }

    void LiveEdits::clear()
    {
        if (empty())
            return;

        rows.clear();
        sends.clear();
        fx.clear();
        ++rev;
    }

    void LiveEdits::replaceBy (const LiveEdits& theirs)
    {
        if (empty() && theirs.empty())
            return;

        rows = theirs.rows;
        sends = theirs.sends;
        fx = theirs.fx;
        ++rev;
    }

    void LiveEdits::putBack (const LiveEdits& kept)
    {
        /*  NOTHING CHANGED SINCE THE COPY - every change moves the revision -
            is nothing to put back, and no news for a reader: a set that rode
            nothing live does not make the Runner look at the layer again. */
        if (rev == kept.rev)
            return;

        rows = kept.rows;
        sends = kept.sends;
        fx = kept.fx;
        ++rev;
    }

    //==========================================================================
    doc::LiveWrite liveEditFor (LiveEdits& live, doc::ShowDocument& document)
    {
        return [&live, &document] (const std::string& address, const std::string& text,
                                   const std::vector<osc::Value>& args) -> std::optional<Outcome>
        {
            const auto parts = partsOf (address);

            if (! parts.has_value())
                return std::nullopt;

            /*  A ROW THE LAYER HOLDS THOUGH ITS ADDRESS IS NOT ONE THAT RIDES
                (proofread 2026-12-02): an aux's dynamics after a reset under
                the lock - a reset rides for whatever it is asked of, a single
                turn only for a cue. Unlocked, a write to such a row went to
                the show and left the layer's value over it: the turn was not
                heard, and Keep then wrote the reset's default over what had
                just been decided. It is edited like any row that rides: the
                show written, the live value gone. */
            const auto heldOnly = ! isCueRow (*parts) && ! isSendRow (*parts) && ! document.isLocked()
                                    && live.rowOf (parts->id, parts->row) != nullptr;

            if (! isCueRow (*parts) && ! isSendRow (*parts) && ! heldOnly)
                return std::nullopt;

            const auto* riding = isSendRow (*parts) ? live.sendOf (parts->id) : nullptr;

            /*  A SEND MADE LIVE has no <Send> in the show, so its level and its
                switch are the layer's whatever the lock says - until Keep makes
                it real, or Discard lets it go. */
            if (riding != nullptr && riding->created)
            {
                const auto canonical = sendText (parts->row, text);

                if (! canonical.has_value())
                    return Outcome::rejected (reason::typeMismatch);

                live.setSendValue (parts->id, riding->cue, riding->bus, parts->row, *canonical);
                return Outcome::ok (args);
            }

            /*  UNLOCKED, A ROW THAT RIDES LIVE IS EDITED LIKE ANY OTHER: the
                show is written - an undo step, as always - and the live value
                is gone, the new decision replacing it. One that does not ride
                is the document's alone. */
            if (! document.isLocked())
            {
                const auto isRiding = (isCueRow (*parts) || heldOnly)
                                        ? live.rowOf (parts->id, parts->row) != nullptr
                                        : riding != nullptr && sendRides (*riding, parts->row);

                if (! isRiding)
                    return std::nullopt;

                const auto edit = document.setAttribute (address, text);

                if (! edit.ok)
                    return Outcome::rejected (edit.reason);

                if (isCueRow (*parts) || heldOnly)
                    live.dropRow (parts->id, parts->row);
                else
                    live.dropSendValue (parts->id, parts->row);

                return Outcome::ok (args);
            }

            /*  LOCKED: the show's own row, resolved and parsed exactly as its
                door would - the same refusals - and held here instead. */
            const auto target = document.resolve (address);

            if (! target.isValid())
                return Outcome::rejected (reason::badAddress);

            if (target.isDerived || target.attribute->access() == doc::Access::read)
                return Outcome::rejected (reason::readOnly);

            doc::Value value;

            if (! doc::Schema::parseValue (*target.attribute, text, value).ok)
                return Outcome::rejected (reason::typeMismatch);

            const auto canonical = doc::Schema::formatValue (*target.attribute, value);

            //  Nor a feedback loop made or raised live (namespace draft §176, BUF): the door's own refusal.
            if (document.raisesALoop (target.node, target.attribute->name(), canonical))
                return Outcome::rejected (reason::feedbackLoop);

            /*  WHAT THE SHOW ALREADY SAYS IS NO CHANGE: a knob turned back to
                where the cue was saved leaves nothing riding, so the count the
                window shows is of what really differs. */
            const auto saved = document.getAttribute (address).value_or (std::string {});

            if (isCueRow (*parts))
            {
                if (canonical == saved)
                    live.dropRow (parts->id, parts->row);
                else
                    live.setRow (parts->id, parts->row, canonical);
            }
            else if (canonical == saved)
            {
                live.dropSendValue (parts->id, parts->row);
            }
            else
            {
                const auto owner = target.node.getParent();
                live.setSendValue (parts->id, owner.getProperty ("id").toString().toStdString(),
                                   target.node.getProperty ("bus").toString().toStdString(),
                                   parts->row, canonical);
            }

            return Outcome::ok (args);
        };
    }

    doc::LiveCreate liveSendFor (LiveEdits& live, doc::ShowDocument& document)
    {
        return [&live, &document] (const std::vector<osc::Value>& args) -> std::optional<Outcome>
        {
            const auto cueId = args[0].getString();
            const auto busId = args[1].getString();

            /*  UNLOCKED, the show makes its sends - unless a send made live
                already goes there, which Keep would then make twice. */
            if (! document.isLocked())
            {
                if (live.sendsInto (cueId, busId))
                    return Outcome::rejected (reason::badValue);

                return std::nullopt;
            }

            const auto cue = document.findById (cueId);

            if (! cue.isValid())
                return Outcome::rejected (reason::unknownId);

            if (! cue.hasType ("Media"))
                return Outcome::rejected (reason::typeMismatch);

            const auto bus = document.findById (busId);

            /*  OR AN AUX (namespace draft §145): a shared rack channel takes a
                send as a mix channel does, and the voices already play one
                made live into it (Runner's `sendTargetNamed`). A surface's Send
                page walks the auxes after the mixes, so a turn there under the
                lock is a send made live like any other. */
            const auto aux = bus.isValid() && bus.hasType ("Channel") && bus.getParent().hasType ("Rack")
                               && bus["access"].toString() == "shared";

            if (! bus.isValid() || ! (bus.hasType ("Bus") || aux))
                return Outcome::rejected (reason::unknownId);

            //  A MIX CHANNEL, which is what a send is into; a direct out is a cue's own.
            if (! aux && document.getAttribute ("/godot/bus/" + busId + "/kind").value_or (std::string {}) != "mix")
                return Outcome::rejected (reason::badValue);

            //  ONE SEND PER BUS PER CUE, the show's rule, across the show and the layer together.
            if (! sendOfCueInto (cue, busId).empty() || live.sendsInto (cueId, busId))
                return Outcome::rejected (reason::badValue);

            std::string level = "0";

            if (args.size() > 3 && ! args[3].getString().empty())
            {
                const auto canonical = sendText ("level", args[3].getString());

                if (! canonical.has_value())
                    return Outcome::rejected (reason::typeMismatch);

                level = *canonical;
            }

            /*  AN IDENTIFIER OF THE SHOW'S OWN, drawn here or handed back by a
                replay, and reserved so nothing else takes it before Keep gives
                it to the real Send. */
            auto id = args.size() > 2 ? args[2].getString() : std::string {};

            if (id.empty())
                id = document.ids().generate();
            else if (! document.ids().reserve (id))
                return Outcome::rejected (reason::badValue);

            live.createSend (id, cueId, busId, level);
            return Outcome::ok (withId (args, 2, id));
        };
    }

    bool isLiveEdit (const std::string& commandName, const std::vector<osc::Value>& args,
                     const doc::ShowDocument& document, const LiveEdits& live)
    {
        if (commandName == "send.create" || commandName == "eq.reset" || commandName == "dyn.reset")
            return document.isLocked();

        /*  A SET OF VALUES (namespace draft §30.11) rides when every one of
            them does - a drag over six cues' sends under the lock is no step
            of the history either. One that rides beside one that edits is an
            edit, and opens its step; the riding pairs put nothing on it. */
        if (commandName == "node.setMany")
        {
            if (args.size() < 2)
                return false;

            for (std::size_t at = 0; at + 1 < args.size(); at += 2)
                if (! isLiveEdit ("node.set", { args[at], args[at + 1] }, document, live))
                    return false;

            return true;
        }

        if (commandName != "node.set" || args.empty() || ! args[0].isString())
            return false;

        //  A plugin's parameter rides live under the lock too (2026-09-26).
        if (isFxParameterAddress (args[0].getString()))
            return document.isLocked();

        const auto parts = partsOf (args[0].getString());

        if (! parts.has_value())
            return false;

        if (isCueRow (*parts))
            return document.isLocked();

        if (isSendRow (*parts))
        {
            const auto* riding = live.sendOf (parts->id);
            return document.isLocked() || (riding != nullptr && riding->created);
        }

        return false;
    }

    doc::LiveSide liveSideFor (LiveEdits& live)
    {
        doc::LiveSide side;

        side.isRide = [] (const std::string& address) { return isLiveAddress (address); };

        /*  A WHOLE COPY, taken once a set, on the tick thread: the layer is a
            few rows of text at most, and a copy is the one keeping that cannot
            miss a door - EQ, sends, a send made live, a plugin's values. */
        side.keep = [&live]
        {
            return std::function<void()> ([&live, kept = live] { live.putBack (kept); });
        };

        return side;
    }

    //==========================================================================
    void registerLiveCommands (CommandRegistry& registry, doc::ShowDocument& document, LiveEdits& live)
    {
        /*  KEEP: what rode live under the lock, written into the show - one
            command, so one transaction, so one undo step. A send made live
            becomes a real Send with the identifier it rode under, so a client
            that was looking at it is still looking at it; if the show has
            since been given a send into that bus, that one takes the values. A
            cue or a bus deleted since is skipped. */
        registry.add ({ "live.keep",
                        "Writes the EQ, send, plugin and DCA mark changes, and the output trims and canvas curves,"
                        " ridden live while the show was locked into the show, as one undo step. Refused while the"
                        " show is locked.",
                        {},
                        true,
                        [&document, &live] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            if (document.isLocked())
                                return Outcome::rejected (reason::locked);

                            /*  A ROW THE SHOW REFUSES IS NOT LOST (audit
                                2026-12-02): it stays in the live layer, still
                                heard and still offered to Keep, rather than
                                being cleared with the rest as if it had been
                                written. */
                            std::vector<std::tuple<std::string, std::string, std::string>> refused;

                            for (const auto& [id, riding] : live.allRows())
                            {
                                const auto node = document.findById (id);

                                if (! node.isValid())
                                    continue;

                                const auto owner = ownerOf (node);

                                for (const auto& [row, text] : riding)
                                    if (! document.setAttribute ("/godot/" + owner + "/" + id + "/" + row, text).ok)
                                        refused.emplace_back (id, row, text);
                            }

                            for (const auto& [sendId, send] : live.allSends())
                            {
                                auto target = sendId;

                                if (send.created)
                                {
                                    const auto cue = document.findById (send.cue);
                                    document.ids().release (sendId);

                                    if (! cue.isValid())
                                        continue;

                                    if (const auto existing = sendOfCueInto (cue, send.bus); ! existing.empty())
                                    {
                                        target = existing;
                                    }
                                    else
                                    {
                                        const auto made = document.createSend (send.cue, send.bus, sendId,
                                                                               send.level.value_or (std::string {}));

                                        if (! made.ok)
                                            continue;

                                        if (send.on.has_value())
                                            document.setAttribute ("/godot/send/" + sendId + "/on", *send.on);

                                        for (const auto& [row, text] : send.placement)
                                            document.setAttribute ("/godot/send/" + sendId + "/" + row, text);

                                        continue;
                                    }
                                }

                                if (! document.findById (target).isValid())
                                    continue;

                                if (send.level.has_value())
                                    document.setAttribute ("/godot/send/" + target + "/level", *send.level);

                                if (send.on.has_value())
                                    document.setAttribute ("/godot/send/" + target + "/on", *send.on);

                                //  And its place (namespace draft §113), row by row.
                                for (const auto& [row, text] : send.placement)
                                    document.setAttribute ("/godot/send/" + target + "/" + row, text);
                            }

                            /*  A PLUGIN'S PARAMETERS (2026-09-26): merged into
                                the insert's values row, as the p<n> door writes
                                them; an insert deleted since is skipped. */
                            for (const auto& [fxId, riding] : live.allFx())
                            {
                                const auto insert = document.findById (fxId);

                                if (! insert.isValid() || ! insert.hasType ("Fx"))
                                    continue;

                                auto values = parseFxValues (insert.getProperty ("values").toString().toStdString());

                                for (const auto& [index, value] : riding)
                                    values[index] = value;

                                document.setAttribute ("/godot/fx/" + fxId + "/values", formatFxValues (values));
                            }

                            live.clear();

                            for (auto& [id, row, text] : refused)
                                live.setRow (id, row, std::move (text));

                            return Outcome::ok (args);
                        } });

        /*  DISCARD: the cues back to their saved sound. Whatever the lock
            says - letting go of a live change is never an edit. The
            identifiers the sends made live had reserved are given back. */
        registry.add ({ "live.drop",
                        "Lets go of the EQ, send and plugin changes ridden live while the show was locked,"
                        " so every cue sounds as it is saved.",
                        {},
                        true,
                        [&document, &live] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            for (const auto& [sendId, send] : live.allSends())
                                if (send.created)
                                    document.ids().release (sendId);

                            live.clear();
                            return Outcome::ok (args);
                        } });
    }
}

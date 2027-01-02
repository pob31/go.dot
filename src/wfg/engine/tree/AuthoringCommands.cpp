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

#include <wfg/engine/tree/AuthoringCommands.h>

#include <wfg/engine/command/Event.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/document/Sequence.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/osc/UdpEndpoint.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/TreeCommands.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace wfg::tree
{
    namespace
    {
        const juce::Identifier idKey { "id" };
        const juce::Identifier numberKey { "number" };
        const juce::Identifier nameKey { "name" };

        std::string textOf (const juce::ValueTree& node, const juce::Identifier& key)
        {
            return node.getProperty (key).toString().toStdString();
        }

        std::string attributeOr (const doc::ShowDocument& document, const std::string& address)
        {
            return document.getAttribute (address).value_or (std::string {});
        }

        /** One of this computer's own addresses, the one it calls itself by among them. */
        bool isOwnAddress (const std::string& address)
        {
            if (address.rfind ("127.", 0) == 0)
                return true;

            for (const auto& own : juce::IPAddress::getAllAddresses (false))
                if (own.toString().toStdString() == address)
                    return true;

            return false;
        }

        /*  THE ADDRESS A DEVICE HAS FOR A MACHINE, when it is this computer under
            another of its names (audit 2027-01-02, C77). A processor beside Go.dot is
            heard from 127.0.0.1, and its backup knows it by its place on the network:
            taken for a third machine, that one was written over the first, and in a
            show locked since then the main could not lead again. Said by the address
            the show has, and recorded so. Asked of the system only where one of the two
            is 127's, and only by the machine that heard the processor: a backup of
            Go.dot, or a replay, is another computer, and takes the record's word.

            NOR ARE TWO ON ONE COMPUTER ONE: where the port is said, the machine is the one
            the show has at that port, and the one of a pair that speaks is not the one it
            speaks of (`isNot`). */
        std::string asTheDeviceHasIt (const doc::ShowDocument& document, const std::string& deviceId, const std::string& address,
                                      int port, const std::string& isNot, const std::function<bool (const std::string&)>& isThisMachine)
        {
            const auto declared = mountDeclarationFor (document, deviceId);

            if (! declared || address.empty())
                return address;

            const auto loops = [] (const std::string& one) { return one.rfind ("127.", 0) == 0; };
            std::vector<std::string> its;

            for (const auto& [one, at] : { std::pair { declared->host, declared->port }, std::pair { declared->secondHost, declared->secondPortOrFirst() } })
            {
                if (one.empty() || one == isNot || (port != 0 && port != at))
                    continue;

                if (one == address)
                    return address;

                if ((loops (one) || loops (address)) && isThisMachine (one) && isThisMachine (address))
                    its.push_back (one);
            }

            //  An address it has is that machine whatever its port, when nothing else is at the port said.
            return its.size() == 1 ? its.front() : address;
        }

        //  Heard on a socket of this Go.dot's, and not told by the other one of a pair.
        bool isHeardHere (const CommandContext& context)
        {
            return context.origin != nullptr && wfg::origin::firstOrigin (*context.origin) == *context.origin;
        }

        std::vector<std::string> wordsOf (const std::string& text)
        {
            std::vector<std::string> words;
            std::string word;

            for (const auto c : text)
            {
                if (c == ' ')
                {
                    if (! word.empty())
                        words.push_back (word);
                    word.clear();
                    continue;
                }

                word += c;
            }

            if (! word.empty())
                words.push_back (word);

            return words;
        }

        std::string joined (const std::vector<std::string>& words)
        {
            std::string out;

            for (const auto& word : words)
                out += (out.empty() ? "" : " ") + word;

            return out;
        }

        //  `isUsableRoot` and `mountWithRoot` are TreeCommands.h's since §76 (UD.8), shared with discovery.

        /*  WHO ASKED (namespace draft §56.6, ARQ): the devices a capture's
            answer goes to, from the sender's address and port and the device
            the cue aims at.

            An address alone does not say: WFS-DIY and S21_HiJack on one laptop
            are two devices at one host, and until 2026-10-17 the first of them
            in the document heard every answer meant for either. So, among the
            devices answerable at the sender's host:
              - the one whose port the datagram left from - exact, for a
                processor that sends from the socket it receives on;
              - else the one the cue aims at - a processor writing a cue for
                its own root, which is nearly every capture;
              - else the only one;
              - else every one of them: S21_HiJack's console capture aims at
                the desk, it sends from a fresh socket each time, and the
                processor beside it cannot be told from it. Each ignores an
                identifier it did not send, so the one that asked hears and
                the others drop it - better than an answer nobody waits for.
            None at the sender's host - a script, a sender that never declared
            - and the device the cue aims at hears, as before. */
        std::vector<std::string> answeredMounts (const doc::ShowDocument& document, const std::string& host,
                                                 std::optional<int> port, const std::string& aimed,
                                                 const MountLeaders* leaders)
        {
            std::vector<std::string> atHost;
            std::string atPort;

            if (! host.empty())
                for (const auto& mountId : declaredMountIds (document))
                    if (const auto to = answerAddressOf (document, mountId, leaders); to && to->host == host)
                    {
                        atHost.push_back (mountId);

                        if (atPort.empty() && port == to->port)
                            atPort = mountId;
                    }

            if (atHost.empty())
                return aimed.empty() ? std::vector<std::string> {} : std::vector<std::string> { aimed };

            if (! atPort.empty())
                return { atPort };

            if (std::find (atHost.begin(), atHost.end(), aimed) != atHost.end())
                return { aimed };

            return atHost;
        }

        /*  Every declared device and its prefix, read off the document: see
            the header. */
        std::vector<std::pair<std::string, std::string>> declaredRoots (const doc::ShowDocument& document)
        {
            std::vector<std::pair<std::string, std::string>> roots;

            for (const auto& mountId : declaredMountIds (document))
                if (const auto declaration = mountDeclarationFor (document, mountId))
                    roots.emplace_back (mountId, declaration->prefix);

            return roots;
        }

        /*  The device among `roots` whose prefix covers `address` the furthest,
            or empty. */
        std::string coveringIn (const std::vector<std::pair<std::string, std::string>>& roots,
                                const std::string& address)
        {
            std::string best;
            std::size_t bestLength = 0;

            for (const auto& [mountId, prefix] : roots)
                if (const auto length = prefixMatchLength (address, prefix); length > bestLength)
                {
                    best = mountId;
                    bestLength = length;
                }

            return best;
        }

        std::string mountCovering (const doc::ShowDocument& document, const std::string& address)
        {
            return coveringIn (declaredRoots (document), address);
        }

        /*  The cue numbered `number`, anywhere in the show's lists, the focused
            list first - the rule `cue.fireNumber` uses too. Exact text: "12" is
            not "12.0". */
        juce::ValueTree cueNumbered (const doc::ShowDocument& document, const std::string& number)
        {
            if (number.empty())
                return {};

            juce::ValueTree found;

            const std::function<void (const juce::ValueTree&)> walk = [&] (const juce::ValueTree& node)
            {
                for (const auto& child : node)
                {
                    if (found.isValid())
                        return;

                    if (doc::ShowDocument::ownerForElement (child.getType().toString().toStdString()) == "cue"
                        && textOf (child, numberKey) == number)
                    {
                        found = child;
                        return;
                    }

                    walk (child);
                }
            };

            const auto focused = cue::Focus {}.list (document);

            if (focused.isValid())
                walk (focused);

            for (const auto& list : document.root().getChildWithName ("Lists"))
                if (! found.isValid() && list != focused)
                    walk (list);

            return found;
        }

        /*  Where a new cue lands, as `createCue` takes it: a parent identifier
            and a member position. */
        struct Landing
        {
            std::string parent;
            int index = doc::endOfSequence;
        };

        /*  ONE MEMBER AFTER A CUE, in the cue's own parent (namespace draft §92):
            where a cue made by hand lands when that cue is picked. A sampler
            holds sounds and pictures only (§39, §49), so a cue picked among its
            members puts an OSC cue just after the sampler instead, as the
            window's own buttons do. Nothing for a cue the show does not have. */
        std::optional<Landing> afterCue (const doc::ShowDocument& document, const std::string& cueId)
        {
            if (cueId.empty())
                return std::nullopt;

            auto cue = document.findById (cueId);

            if (! cue.isValid() || cue.hasType ("List") || ! cue.getParent().isValid())
                return std::nullopt;

            auto parent = cue.getParent();

            if (parent.hasType ("Group") && cue::isSampler (cue::GroupMode { textOf (parent, "mode"), {} })
                  && parent.getParent().isValid())
            {
                cue = parent;
                parent = parent.getParent();
            }

            const auto parentId = textOf (parent, idKey);

            if (parentId.empty())
                return std::nullopt;

            int position = 0;

            for (const auto& sibling : parent)
            {
                if (sibling == cue)
                    break;

                if (doc::isSequenceChild (sibling))
                    ++position;
            }

            return Landing { parentId, position + 1 };
        }

        /*  The end of a list named by identifier or by name; the focused list
            when `target` is empty. */
        std::optional<Landing> endOfList (const doc::ShowDocument& document, const std::string& target)
        {
            if (target.empty())
            {
                const auto list = cue::Focus {}.list (document);
                return list.isValid() ? std::optional<Landing> (Landing { textOf (list, idKey), doc::endOfSequence })
                                      : std::nullopt;
            }

            if (const auto byId = document.findById (target); byId.isValid() && byId.hasType ("List"))
                return Landing { target, doc::endOfSequence };

            for (const auto& list : document.root().getChildWithName ("Lists"))
                if (list.hasType ("List") && textOf (list, nameKey) == target)
                    return Landing { textOf (list, idKey), doc::endOfSequence };

            return std::nullopt;
        }

        osc::Packet answerPacket (const std::string& address, std::vector<std::string> words)
        {
            std::vector<osc::Value> values;

            for (auto& word : words)
                values.push_back (osc::Value::string (std::move (word)));

            return osc::Packet::message (address, std::move (values));
        }
    }

    //==========================================================================
    std::string originHost (const std::string& stamped)
    {
        /*  AS THE MACHINE IT AROSE ON SPELLED IT (namespace draft §58, RD.6): a
            following backup applies the main's `udp:10.0.0.7:9000` as
            `main:udp:10.0.0.7:9000`, and one of its own clients' commands comes
            back as `main:peer:ws:...` - and a processor that declared itself
            must be found at the same host on both machines, or the two shows
            part at the first `mount.declare`. */
        const auto spelled = wfg::origin::firstOrigin (stamped);
        const auto isUdp = spelled.substr (0, 4) == "udp:";
        const auto isWs = spelled.substr (0, 3) == "ws:";

        if (! isUdp && ! isWs)
            return {};

        const auto first = spelled.find (':');
        const auto last = spelled.rfind (':');

        if (last == first)
            return std::string (spelled.substr (first + 1));

        return std::string (spelled.substr (first + 1, last - first - 1));
    }

    std::optional<int> originPort (const std::string& stamped)
    {
        //  The same spellings as `originHost`, and only those: after its last colon.
        if (originHost (stamped).empty())
            return std::nullopt;

        const auto spelled = wfg::origin::firstOrigin (stamped);
        const auto first = spelled.find (':');
        const auto last = spelled.rfind (':');

        if (last == first)
            return std::nullopt;

        int port = 0;
        const auto digits = spelled.substr (last + 1);
        const auto* const end = digits.data() + digits.size();
        const auto [stoppedAt, error] = std::from_chars (digits.data(), end, port);

        if (digits.empty() || error != std::errc {} || stoppedAt != end || port < 1 || port > 65535)
            return std::nullopt;

        return port;
    }

    std::optional<AnswerAddress> answerAddressOf (const doc::ShowDocument& document, const std::string& mountId,
                                                  const MountLeaders* leaders)
    {
        auto declaration = mountDeclarationFor (document, mountId);

        if (declaration)
            declaration = asReached (*declaration, leaders != nullptr && leaders->secondLeads (mountId));

        if (! declaration || ! declaration->serial.empty() || declaration->port < 1 || declaration->port > 65535
            || declaration->host.empty())
            return std::nullopt;

        return AnswerAddress { declaration->host, declaration->port };
    }

    //==========================================================================
    void registerAuthoringCommands (CommandRegistry& registry, doc::ShowDocument& document, RawSender& answers,
                                    DescribeRequest describe, HandsPlaceRead handsPlace, MountLeading leading,
                                    std::function<bool (const std::string& address)> isThisMachine)
    {
        if (isThisMachine == nullptr)
            isThisMachine = isOwnAddress;

        //----------------------------------------------------------------------
        /*  THE PROCESSOR BECOMES A DEVICE (namespace draft §56, AEJ).

            Matched by its ROOT, which is what every cue aimed at it carries and
            what an operator would recognise: a device already holding `/wfs`
            is WFS-DIY whatever it is called. Found, only where it is moves -
            host, port, query port - because those are facts about the rig
            tonight and the processor knows them better than the show does;
            its name, rx and tx are the operator's once the row exists. Not
            found, it is made with rx and tx on: a processor that declares
            itself means to be heard and spoken to.

            THE HOST IS THE DATAGRAM'S, recorded. A processor rarely knows
            which of its addresses Go.dot sees, and the one the packet came
            from is the one that reached; written into the applied record, it
            is what a replay uses, which has no packet to read. */
        registry.add ({ "mount.declare",
                        "A processor declares itself as a device: made at its root the first time, its host and"
                        " ports moved after. Answers /godot/declared <id> <outcome> at host:port.",
                        { { "prefix", 's', false }, { "port", 'i', false }, { "queryPort", 'i', false },
                          { "name", 's', false }, { "id", 's', true }, { "host", 's', true },
                          { "bundles", 'i', true } },
                        true,
                        [&document, &answers, describe, leading, isThisMachine] (CommandContext& context, const std::vector<osc::Value>& args)
                        {
                            const auto prefix = args[0].getString();
                            const auto port = args[1].getInt32();
                            const auto queryPort = args[2].getInt32();
                            const auto deviceName = args[3].getString();
                            const auto wantedId = args.size() > 4 ? args[4].getString() : std::string {};
                            auto host = args.size() > 5 ? args[5].getString() : std::string {};

                            /*  WHETHER IT READS BUNDLES, when it says (namespace draft
                                §88, AUW): switched ON by any declare that says so,
                                never off (AVE, the author, 2026-10-18, overturning
                                AUZ's "when it is made"). A device made by an older
                                sender, or by one that fell back to the short form
                                when nobody answered, is put right by the next
                                declare; an operator who wants it off on a sender
                                that reads bundles has no reason the sender cannot
                                hear. */
                            const auto saysBundles = args.size() > 6;
                            const auto takesBundles = saysBundles && args[6].getInt32() != 0;

                            if (host.empty() && context.origin != nullptr)
                            {
                                host = originHost (*context.origin);

                                if (const auto known = mountWithRoot (document, prefix); ! known.empty() && isHeardHere (context))
                                    host = asTheDeviceHasIt (document, known, host, port, {}, isThisMachine);
                            }

                            const auto answer = [&answers, &host, port] (const std::string& deviceId,
                                                                         const std::string& outcome)
                            {
                                answers.queue (host, port, answerPacket ("/godot/declared", { deviceId, outcome }));
                            };

                            if (host.empty() || ! isUsableRoot (prefix) || deviceName.empty()
                                || port < 1 || port > 65535 || queryPort < 0 || queryPort > 65535)
                            {
                                answer (wantedId, reason::badValue);
                                return Outcome::rejected (reason::badValue);
                            }

                            auto deviceId = mountWithRoot (document, prefix);
                            const auto creating = deviceId.empty();

                            /*  THE DEVICE'S OTHER MACHINE DECLARING (namespace draft
                                §208): the backup of a pair, sending now that its
                                main does not. The show already says this address
                                is the device - `mount.pair` wrote it - so nothing
                                of the show moves, the lock has nothing to refuse,
                                and what changes is which of the two leads. A
                                declare from the first host says the same of the
                                first; from an address the device has not got, it
                                is the device moved, as before §208. */
                            const auto fromSecond = [&document, &deviceId, &host, creating]
                            {
                                if (creating)
                                    return false;

                                const auto base = "/godot/mount/" + deviceId + "/";
                                return attributeOr (document, base + "secondHost") == host
                                         && attributeOr (document, base + "host") != host;
                            }();

                            /*  Each row only when it differs, so a declare that
                                changes nothing - a processor reconnecting, or
                                saying its snapshots changed - is an empty step
                                rather than writes of what was already there. */
                            std::vector<std::pair<std::string, std::string>> writes {
                                { "host", host }, { "port", std::to_string (port) },
                                { "queryPort", std::to_string (queryPort) } };

                            if (fromSecond)
                            {
                                /*  Its ports are the second's, and written only
                                    where they are not what the rows already come
                                    to: a nought there is "the first's". */
                                const auto declared = mountDeclarationFor (document, deviceId);
                                writes.clear();

                                if (declared && declared->secondPortOrFirst() != port)
                                    writes.push_back ({ "secondPort", std::to_string (port) });

                                if (declared && queryPort > 0 && declared->secondQueryPortOrFirst() != queryPort)
                                    writes.push_back ({ "secondQueryPort", std::to_string (queryPort) });
                            }

                            if (creating)
                            {
                                writes.push_back ({ "name", deviceName });
                                writes.push_back ({ "rx", "true" });
                                writes.push_back ({ "tx", "true" });
                            }

                            if (takesBundles)
                                writes.push_back ({ "bundles", "true" });

                            if (! creating)
                            {
                                const auto base = "/godot/mount/" + deviceId + "/";
                                std::erase_if (writes, [&document, &base] (const auto& write)
                                                       { return attributeOr (document, base + write.first) == write.second; });
                            }

                            /*  UNDER THE LOCK ONLY WHAT EDITS THE SHOW IS REFUSED:
                                a new device or one that moved. A declare that
                                changes nothing is answered and its description
                                fetched again, so a snapshot stored during a locked
                                show still reaches the menus. */
                            /*  WHICH OF ITS TWO MACHINES LEADS is said before the
                                lock is asked (namespace draft §208): it is not
                                the show's, and a backup whose port the locked
                                show has wrong has still taken over. Only by one
                                of the two: an address the device has not got,
                                refused below, moves nothing. */
                            if (fromSecond
                                || (! creating && attributeOr (document, "/godot/mount/" + deviceId + "/host") == host))
                                leading.set (deviceId, fromSecond);

                            if (document.isLocked() && (creating || ! writes.empty()))
                            {
                                answer (creating ? wantedId : deviceId, reason::locked);
                                return Outcome::rejected (reason::locked);
                            }

                            if (creating)
                            {
                                const auto made = document.createMount (prefix, {}, wantedId);

                                if (! made.ok)
                                {
                                    answer (wantedId, made.reason);
                                    return Outcome::rejected (made.reason);
                                }

                                deviceId = made.id;
                            }

                            const auto base = "/godot/mount/" + deviceId + "/";

                            for (const auto& [row, text] : writes)
                                if (const auto edit = document.setAttribute (base + row, text); ! edit.ok)
                                {
                                    answer (deviceId, edit.reason);
                                    return Outcome::rejected (edit.reason);
                                }

                            //  The one that declares is the one that sends: it leads. A device just made has one host.
                            leading.set (deviceId, fromSecond);

                            answer (deviceId, creating ? "created" : "updated");

                            if (queryPort > 0 && describe)
                                describe (deviceId, host, queryPort, prefix);

                            auto applied = args;
                            applied.resize (saysBundles ? 7 : 6, osc::Value::string ({}));
                            applied[4] = osc::Value::string (deviceId);
                            applied[5] = osc::Value::string (host);
                            return Outcome::ok (std::move (applied));
                        } });

        //----------------------------------------------------------------------
        /*  THE PROCESSOR IS ONE OF TWO (namespace draft §208).

            Sent by the processor that sends, after each declare and every ten
            seconds: its root, whether it is the main or the backup, and where
            the other one is. The other one's address becomes the device's
            second host - or its first, when it is the backup that sends and
            the show knew this one as the second - which is an edit of the
            show, one undo step, and refused under the lock. Which of the two
            leads is not an edit: it is said even where the rows could not be
            written, so a takeover in a locked show still moves the questions
            and the answers to the machine that took over.

            THE SENDER'S HOST IS THE DATAGRAM'S, recorded, as a declare's is.
            A sender the device does not have at either host is refused: the
            declare that comes just before it would have made it the device's,
            unless the lock refused that too. */
        registry.add ({ "mount.pair",
                        "A processor says it is one of two, a main and its backup: the other one's address becomes"
                        " the device's second host, and this one leads. Answers /godot/paired <id> <outcome>.",
                        { { "prefix", 's', false }, { "role", 's', false }, { "peerHost", 's', false },
                          { "peerPort", 'i', false }, { "peerQueryPort", 'i', false }, { "host", 's', true } },
                        true,
                        [&document, &answers, leading, isThisMachine] (CommandContext& context, const std::vector<osc::Value>& args)
                        {
                            const auto prefix = args[0].getString();
                            const auto role = args[1].getString();
                            auto peerHost = args[2].getString();
                            const auto peerPort = args[3].getInt32();
                            const auto peerQueryPort = args[4].getInt32();
                            auto host = args.size() > 5 ? args[5].getString() : std::string {};

                            const auto isDatagram = host.empty() && context.origin != nullptr;

                            if (isDatagram)
                                host = originHost (*context.origin);

                            const auto deviceId = mountWithRoot (document, prefix);

                            //  No device at this root: nobody declared, and there is no port to answer at.
                            if (deviceId.empty())
                                return Outcome::rejected (reason::unknownId);

                            if (isDatagram && isHeardHere (context))
                            {
                                peerHost = asTheDeviceHasIt (document, deviceId, peerHost, peerPort, {}, isThisMachine);
                                host = asTheDeviceHasIt (document, deviceId, host, 0, peerHost, isThisMachine);
                            }

                            const auto declared = mountDeclarationFor (document, deviceId);

                            if (! declared)
                                return Outcome::rejected (reason::unknownId);

                            const auto isFirst = declared->host == host;
                            const auto isSecond = ! isFirst && declared->secondHost == host;

                            const auto answer = [&] (const std::string& outcome)
                            {
                                //  At its own port: the first's, unless it is the second and has one of its own.
                                const auto port = isSecond ? declared->secondPortOrFirst() : declared->port;

                                if (! host.empty() && port >= 1 && port <= 65535)
                                    answers.queue (host, port, answerPacket ("/godot/paired", { deviceId, outcome }));
                            };

                            if (host.empty() || (role != "main" && role != "backup") || ! osc::isIpv4Literal (peerHost)
                                || peerHost == host || peerPort < 1 || peerPort > 65535
                                || peerQueryPort < 0 || peerQueryPort > 65535
                                || (! isFirst && ! isSecond))
                            {
                                answer (reason::badValue);
                                return Outcome::rejected (reason::badValue);
                            }

                            //  Which of the two sends is said first, and whatever the lock says below.
                            leading.set (deviceId, isSecond);

                            /*  The other one's rows, each only when it differs,
                                and a port only when it is not what the rows
                                already come to. */
                            std::vector<std::pair<std::string, std::string>> writes;

                            if (isFirst)
                            {
                                if (declared->secondHost != peerHost)
                                    writes.push_back ({ "secondHost", peerHost });

                                if (declared->secondPortOrFirst() != peerPort)
                                    writes.push_back ({ "secondPort", std::to_string (peerPort) });

                                if (peerQueryPort > 0 && declared->secondQueryPortOrFirst() != peerQueryPort)
                                    writes.push_back ({ "secondQueryPort", std::to_string (peerQueryPort) });
                            }
                            else
                            {
                                if (declared->host != peerHost)
                                    writes.push_back ({ "host", peerHost });

                                if (declared->port != peerPort)
                                {
                                    /*  The second's own port is written out first
                                        where it was "the first's", or moving the
                                        first's would move it too. */
                                    if (declared->secondPort == 0)
                                        writes.push_back ({ "secondPort", std::to_string (declared->port) });

                                    writes.push_back ({ "port", std::to_string (peerPort) });
                                }

                                if (peerQueryPort > 0 && declared->queryPort != peerQueryPort)
                                {
                                    if (declared->secondQueryPort == 0 && declared->queryPort > 0)
                                        writes.push_back ({ "secondQueryPort", std::to_string (declared->queryPort) });

                                    writes.push_back ({ "queryPort", std::to_string (peerQueryPort) });
                                }
                            }

                            if (document.isLocked() && ! writes.empty())
                            {
                                answer (reason::locked);
                                return Outcome::rejected (reason::locked);
                            }

                            const auto base = "/godot/mount/" + deviceId + "/";

                            for (const auto& [row, text] : writes)
                                if (const auto edit = document.setAttribute (base + row, text); ! edit.ok)
                                {
                                    answer (edit.reason);
                                    return Outcome::rejected (edit.reason);
                                }

                            answer ("updated");

                            auto applied = args;
                            applied.resize (6, osc::Value::string ({}));
                            applied[2] = osc::Value::string (peerHost);
                            applied[5] = osc::Value::string (host);
                            return Outcome::ok (std::move (applied));
                        } });

        //----------------------------------------------------------------------
        /*  ONE CUE, MADE OR UPDATED (namespace draft §56, AEK).

            `where` says where a NEW cue lands: after the standby, at the end of
            a list, in place of a cue named by identifier or number, or - for a
            capture too long for one datagram - appended to the cue the first
            chunk made. The IDENTIFIER WINS over it: a cue that already holds
            `id` is updated where it stands, which is how a processor's second
            export of a snapshot replaces the first instead of adding to it.

            The first pair is the cue's own message, the rest its further
            messages in order, all under ONE declared device (the one-device
            rule of §45, YV). Every address and every value is checked before
            anything is written, so the only refusal that can arrive half way
            is a door's - and the lock, the one that could, is asked first.

            THE SENDER NAMES ITSELF (namespace draft §56.7, ARR): the first
            argument is the root of the processor that asks - `/wfs`, `/s21` -
            and the answer goes to the device holding it, at its declared port,
            like the answers to its declare. A capture in the form before
            2026-10-17 begins with `where` instead, and is told apart by that
            alone: a root is empty or begins with a slash, and `where` is one of
            four words. Its answer, and one naming a root no device holds, goes
            where `answeredMounts` finds the sender. Either form is recorded as
            it came, so an older log replays as it was written. */
        registry.add ({ "cue.capture",
                        "A processor writes one OSC cue: where a cue made by hand would land (standby), after a"
                        " named cue, at the end of a list, in place of a cue, or appended to one; the same cue"
                        " updated when its id already exists. Answers /godot/captured <id> <outcome> <number>"
                        " <name> to the device whose root is `from`.",
                        { { "from", 's', false }, { "where", 's', false }, { "target", 's', false },
                          { "id", 's', false }, { "name", 's', false }, { "number", 's', false },
                          { "notes", 's', false }, { "messageIds", 's', false }, { "pair", 's', true, true } },
                        true,
                        [&document, &answers, handsPlace, leading] (CommandContext& context, const std::vector<osc::Value>& args)
                        {
                            const auto first = args[0].getString();
                            const auto namesSender = first.empty() || first.front() == '/';
                            const std::size_t head = namesSender ? 1 : 0;

                            const auto from = namesSender ? first : std::string {};
                            const auto where = args[head].getString();
                            const auto target = args[head + 1].getString();
                            auto cueId = args[head + 2].getString();
                            const auto cueName = args[head + 3].getString();
                            const auto cueNumber = args[head + 4].getString();
                            const auto cueNotes = args[head + 5].getString();
                            const auto recordedIds = wordsOf (args[head + 6].getString());
                            const auto firstPair = head + 7;

                            std::vector<std::pair<std::string, std::string>> pairs;

                            for (std::size_t at = firstPair; at + 1 < args.size(); at += 2)
                                pairs.emplace_back (args[at].getString(), args[at + 1].getString());

                            const auto senderHost = context.origin != nullptr ? originHost (*context.origin)
                                                                               : std::string {};
                            const auto senderPort = context.origin != nullptr ? originPort (*context.origin)
                                                                               : std::nullopt;

                            /*  WHERE THE ANSWER GOES: the device the sender named
                                itself as; else, as far as its address, its port
                                and the cue's own device tell (`answeredMounts`),
                                the device that asked - S21_HiJack's console
                                capture aims at the desk, and the answer still
                                belongs to S21_HiJack. Nobody to answer: the `R`
                                record and lastError are where a refusal is read. */
                            const auto answer = [&] (const std::string& outcome)
                            {
                                const auto named = from.empty() ? std::string {} : mountWithRoot (document, from);
                                const auto aimed = pairs.empty() ? std::string {}
                                                                 : mountCovering (document, pairs.front().first);
                                const auto answered = ! named.empty() && answerAddressOf (document, named, leading.leaders)
                                                          ? std::vector<std::string> { named }
                                                          : answeredMounts (document, senderHost, senderPort, aimed,
                                                                            leading.leaders);
                                const auto landed = outcome == "created" || outcome == "updated" || outcome == "appended";
                                const auto base = "/godot/cue/" + cueId + "/";
                                std::vector<std::pair<std::string, int>> sentTo;

                                for (const auto& deviceId : answered)
                                {
                                    const auto to = answerAddressOf (document, deviceId, leading.leaders);

                                    //  Two rows naming one socket hear it once.
                                    if (! to || std::find (sentTo.begin(), sentTo.end(),
                                                           std::pair { to->host, to->port }) != sentTo.end())
                                        continue;

                                    sentTo.emplace_back (to->host, to->port);
                                    answers.queue (to->host, to->port,
                                                   answerPacket ("/godot/captured",
                                                                 { cueId, outcome,
                                                                   landed ? attributeOr (document, base + "number") : std::string {},
                                                                   landed ? attributeOr (document, base + "name") : std::string {} }));
                                }
                            };

                            const auto refuse = [&] (const std::string& why)
                            {
                                answer (why);
                                return Outcome::rejected (why);
                            };

                            if (document.isLocked())
                                return refuse (reason::locked);

                            //--------------------------------------------------
                            // Everything checked before anything is written.

                            if (where != "standby" && where != "list" && where != "cue" && where != "more"
                                  && where != "after")
                                return refuse (reason::badValue);

                            if (pairs.empty() || (args.size() - firstPair) % 2 != 0)
                                return refuse (reason::badValue);

                            for (const auto& [address, value] : pairs)
                                if (address.empty() || address.front() != '/' || ! osc::valuesFromAtoms (value))
                                    return refuse (reason::badValue);

                            /*  THE DEVICES READ ONCE, every pair matched against
                                them in memory (namespace draft §88). Read for each
                                pair, as they were, a capture of 5,300 pairs read
                                every device's two dozen rows 5,300 times - each
                                a walk of a show growing by the pair, before
                                `findById` had its index - and one export cost the
                                tick fourteen seconds. */
                            const auto roots = declaredRoots (document);
                            const auto device = coveringIn (roots, pairs.front().first);

                            if (device.empty())
                                return refuse (reason::unknownId);

                            for (const auto& [address, value] : pairs)
                            {
                                const auto other = coveringIn (roots, address);

                                if (other.empty())
                                    return refuse (reason::unknownId);

                                if (other != device)
                                    return refuse (reason::badAddress);
                            }

                            //--------------------------------------------------
                            // Which cue: the one `id` names, else where `where` says.

                            juce::ValueTree existing = cueId.empty() ? juce::ValueTree {} : document.findById (cueId);

                            if (where == "more" && ! existing.isValid())
                            {
                                existing = document.findById (target);
                                cueId = target;
                            }

                            if (where == "cue" && ! existing.isValid())
                            {
                                existing = document.findById (target);

                                if (! existing.isValid())
                                    existing = cueNumbered (document, target);

                                if (existing.isValid())
                                    cueId = textOf (existing, idKey);
                            }

                            if ((where == "more" || where == "cue") && ! existing.isValid())
                                return refuse (reason::unknownId);

                            /*  `after` names the cue a new one follows (§92) - what a
                                `standby` capture is recorded as - and a cue the show
                                does not have is refused before anything is written. */
                            if (where == "after" && ! existing.isValid() && ! afterCue (document, target))
                                return refuse (reason::unknownId);

                            if (existing.isValid() && ! existing.hasType ("Osc"))
                                return refuse (reason::typeMismatch);

                            std::vector<std::string> madeIds;
                            std::size_t nextRecorded = 0;

                            //  Where a new cue went, as the record says it (§92): `standby` resolved.
                            auto recordedWhere = where;
                            auto recordedTarget = target;

                            const auto addMessage = [&] (const std::string& address, const std::string& value)
                            {
                                const auto wanted = nextRecorded < recordedIds.size() ? recordedIds[nextRecorded] : std::string {};
                                ++nextRecorded;

                                const auto made = document.createMessage (cueId, address, value, wanted);

                                if (made.ok)
                                    madeIds.push_back (made.id);

                                return made;
                            };

                            std::string outcome;

                            if (where == "more")
                            {
                                for (const auto& [address, value] : pairs)
                                    if (const auto made = addMessage (address, value); ! made.ok)
                                        return refuse (made.reason);

                                outcome = "appended";
                            }
                            else if (existing.isValid())
                            {
                                /*  IN PLACE: the further messages taken away, the
                                    cue's own message and its head rewritten, the
                                    rest made again - one step, where it stands. */
                                std::vector<std::string> oldMessages;

                                for (const auto& child : existing)
                                    if (child.hasType ("Message"))
                                        oldMessages.push_back (textOf (child, idKey));

                                for (const auto& messageId : oldMessages)
                                    if (const auto removed = document.remove (messageId); ! removed.ok)
                                        return refuse (removed.reason);

                                const auto base = "/godot/cue/" + cueId + "/";

                                std::vector<std::pair<std::string, std::string>> rows {
                                    { "address", pairs.front().first }, { "value", pairs.front().second } };

                                if (! cueName.empty())   rows.push_back ({ "name", cueName });
                                if (! cueNumber.empty()) rows.push_back ({ "number", cueNumber });
                                if (! cueNotes.empty())  rows.push_back ({ "notes", cueNotes });

                                for (const auto& [row, text] : rows)
                                    if (const auto edit = document.setAttribute (base + row, text); ! edit.ok)
                                        return refuse (edit.reason);

                                for (std::size_t at = 1; at < pairs.size(); ++at)
                                    if (const auto made = addMessage (pairs[at].first, pairs[at].second); ! made.ok)
                                        return refuse (made.reason);

                                outcome = "updated";
                            }
                            else
                            {
                                /*  WHERE A CUE MADE BY HAND WOULD LAND (the author,
                                    2026-10-19: "after the pick like creating any other
                                    cue manually. And at the end if no cue is picked";
                                    namespace draft §92): after the cue picked in the
                                    window, else at the end of the list it shows - or,
                                    with no window, of the focused list. The word stays
                                    `standby`, which every processor already sends.
                                    RECORDED AS THE PLACE IT CHOSE, `after` a cue or the
                                    end of a `list`, so a replay - which has no window -
                                    lands it there again. */
                                std::optional<Landing> landing;

                                if (where == "list")
                                {
                                    landing = endOfList (document, target);
                                }
                                else if (where == "after")
                                {
                                    landing = afterCue (document, target);
                                }
                                else
                                {
                                    const auto place = handsPlace ? handsPlace() : HandsPlace {};

                                    if (const auto afterPick = afterCue (document, place.picked))
                                    {
                                        landing = afterPick;
                                        recordedWhere = "after";
                                        recordedTarget = place.picked;
                                    }
                                    else
                                    {
                                        const auto shown = document.findById (place.list);
                                        landing = endOfList (document, shown.isValid() && shown.hasType ("List")
                                                                         ? place.list : std::string {});

                                        if (landing)
                                        {
                                            recordedWhere = "list";
                                            recordedTarget = landing->parent;
                                        }
                                    }
                                }

                                if (! landing)
                                    return refuse (reason::unknownId);

                                doc::ShowDocument::Attributes born {
                                    { "address", pairs.front().first }, { "value", pairs.front().second } };

                                if (! cueNumber.empty()) born.push_back ({ "number", cueNumber });
                                if (! cueNotes.empty())  born.push_back ({ "notes", cueNotes });

                                const auto made = document.createCue (landing->parent, landing->index, "osc",
                                                                      cueName, cueId, born);

                                if (! made.ok)
                                    return refuse (made.reason);

                                cueId = made.id;

                                for (std::size_t at = 1; at < pairs.size(); ++at)
                                    if (const auto added = addMessage (pairs[at].first, pairs[at].second); ! added.ok)
                                        return refuse (added.reason);

                                outcome = "created";
                            }

                            answer (outcome);

                            auto applied = args;
                            applied[head] = osc::Value::string (recordedWhere);
                            applied[head + 1] = osc::Value::string (recordedTarget);
                            applied[head + 2] = osc::Value::string (cueId);
                            applied[head + 6] = osc::Value::string (joined (madeIds));
                            return Outcome::ok (std::move (applied));
                        } });

        //----------------------------------------------------------------------
        /*  FIRING AND PARKING BY NUMBER (namespace draft §56, AEN, the author's
            pick): what a console's "GO cue 12" asks for, and what QLab's
            `/go "12"` does. The number is found - the focused list first, then
            the others, exact text - and the verb that already exists is asked
            to do the rest, by name, so there is one `cue.fire` and one
            `standby.set` and these two are only the lookup in front of them.
            The record keeps the NUMBER: a replay finds the same cue in the same
            show, and the log says what was asked for. */
        const auto byNumber = [&registry, &document] (const char* verb)
        {
            return [&registry, &document, verb] (CommandContext& context, const std::vector<osc::Value>& args)
            {
                const auto cue = cueNumbered (document, args[0].getString());

                if (! cue.isValid())
                    return Outcome::rejected (reason::unknownId);

                const auto* command = registry.find (verb);

                if (command == nullptr || ! command->handler)
                    return Outcome::rejected (reason::unknownCommand);

                auto byName = args;
                byName[0] = osc::Value::string (textOf (cue, idKey));

                auto outcome = command->handler (context, byName);

                if (outcome.applied && ! outcome.appliedArgs.empty())
                    outcome.appliedArgs[0] = args[0];

                return outcome;
            };
        };

        registry.add ({ "cue.fireNumber",
                        "Fires the cue with this number without touching standby, as cue.fire does by"
                        " identifier: the focused list first, then the others; the number as written.",
                        { { "number", 's', false }, { "run", 's', true }, { "cause", 'h', true }, { "held", 's', true, true } },
                        true,
                        byNumber ("cue.fire") });

        registry.add ({ "standby.setNumber",
                        "Parks the focused list's standby on the cue with this number, as standby.set does"
                        " by identifier. With go after it, in one bundle, it is GO at that cue.",
                        { { "number", 's', false } },
                        true,
                        byNumber ("standby.set") });
    }

    //==========================================================================
    void registerDescriptionCommands (CommandRegistry& registry, doc::ShowDocument& document, MountTable& mounts,
                                      const juce::File& bundleFolder, RawSender& answers, const MountLeaders* leaders)
    {
        /*  A FETCHED DESCRIPTION ADOPTED (namespace draft §56, AEM): submitted
            by serve's MountFetcher once the file is on disk, or with the
            problem that kept it from being. The device's `namespace` row is
            pointed at the file - which makes it a described device - and the
            file is loaded here, on this tick, as `mount.load` loads one: the
            after-tick refresh reloads only when the file's NAME changes, and a
            replay refreshes nothing, so either would leave a re-fetched menu
            stale.

            UNDER THE LOCK only what edits the show is refused: a device that
            already names this file is reloaded, which changes nothing anybody
            decided. */
        registry.add ({ "mount.described",
                        "A device's fetched description, adopted: its namespace row set to the file and the"
                        " file loaded, or the fetch's problem shown on the device. Sent by the engine."
                        " Answers /godot/described <id> <nodeCount> <problem>.",
                        { { "mount", 's', false }, { "file", 's', false }, { "nodeCount", 'i', false },
                          { "problem", 's', false } },
                        true,
                        [&document, &mounts, &bundleFolder, &answers, leaders] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto deviceId = args[0].getString();
                            const auto file = args[1].getString();
                            const auto problem = args[3].getString();

                            if (! mountDeclarationFor (document, deviceId))
                                return Outcome::rejected (reason::unknownId);

                            const auto to = answerAddressOf (document, deviceId, leaders);

                            const auto answer = [&answers, &to, &deviceId] (int nodeCount, const std::string& why)
                            {
                                if (to)
                                    answers.queue (to->host, to->port,
                                                   osc::Packet::message ("/godot/described",
                                                                         { osc::Value::string (deviceId),
                                                                           osc::Value::int32 (nodeCount),
                                                                           osc::Value::string (why) }));
                            };

                            if (! problem.empty())
                            {
                                /*  WHAT IT HAD IT KEEPS: a description that could
                                    not be read again is not a reason to forget the
                                    one that was. The problem cell says so. */
                                mounts.setProblem (deviceId, "description: " + problem);
                                answer (0, problem);
                                return Outcome::ok (args);
                            }

                            const auto row = "/godot/mount/" + deviceId + "/namespace";

                            if (attributeOr (document, row) != file)
                            {
                                if (document.isLocked())
                                {
                                    answer (0, reason::locked);
                                    return Outcome::rejected (reason::locked);
                                }

                                if (const auto edit = document.setAttribute (row, file); ! edit.ok)
                                {
                                    answer (0, edit.reason);
                                    return Outcome::rejected (edit.reason);
                                }
                            }

                            const auto loaded = loadMountFromBundle (document, mounts, bundleFolder, deviceId);

                            if (loaded.ok)
                                answer (static_cast<int> (mounts.nodeCount (deviceId)), {});
                            else
                                answer (0, loaded.problems.empty() ? std::string ("the description did not load")
                                                                   : loaded.problems.front());

                            return Outcome::ok (args);
                        } });
    }
}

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

#include <wfg/engine/tree/TreeCommands.h>

#include <wfg/engine/mqtt/Packet.h>

#include <algorithm>
#include <functional>

#include <wfg/engine/command/Event.h>
#include <wfg/engine/document/Bundle.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/osc/UdpEndpoint.h>

#include <optional>
#include <string>

namespace wfg::tree
{
    namespace
    {
        /*  The origin the transport stamped on the event.

            An event with no origin at all is an engine-internal one, and those
            do not touch anything - so a touch without an origin is refused
            rather than filed under the empty string, where it would silence a
            node for every client that also has no origin.

            ON A BACKUP FOLLOWING ITS MAIN (namespace draft §58, RD.6), filed
            under the client on THIS machine that gave it: a hand on a fader of
            the backup's page is passed on to the main and comes back as
            `main:peer:<its origin>`, and the touch is still that client's, so
            the push it gates is the one the backup would have sent it
            (`origin::localClientOf`; anything else is itself). */
        std::optional<std::string> originOf (const CommandContext& context)
        {
            if (context.origin == nullptr || context.origin->empty())
                return std::nullopt;

            return std::string (origin::localClientOf (*context.origin));
        }

        /*  A DEVICE THE ENGINE'S OWN SOCKET SENDS TO, GIVEN A NAME FOR AN
            ADDRESS (audit 2026-12-24, A38; namespace draft §183). The table has
            always said `mount/host` is a number and why - a name is looked up
            on every send, on the tick thread - and only the network's list of
            what answered checked it. A connection, a broker and a Sennheiser
            receiver's own socket are opened on threads of their own, where a
            name costs nobody a GO, so those keep theirs. */
        bool namesItsUdpHost (const MountDeclaration& declaration)
        {
            return declaration.transport == "udp" && declaration.wire != "ssc"
                     && ! osc::isIpv4Literal (declaration.host);
        }
    }

    //==============================================================================
    std::vector<std::string> declaredMountIds (const doc::ShowDocument& document)
    {
        std::vector<std::string> ids;

        const juce::Identifier idProperty { "id" };

        for (const auto& container : document.root())
        {
            if (container.getType().toString() != "Mounts")
                continue;

            for (const auto& mount : container)
                if (mount.hasProperty (idProperty))
                    ids.push_back (mount[idProperty].toString().toStdString());
        }

        return ids;
    }

    bool isUsableRoot (const std::string& prefix)
    {
        if (prefix.size() < 2 || prefix.front() != '/' || prefix.back() == '/')
            return false;

        if (prefix.find (' ') != std::string::npos || prefix.find ("//") != std::string::npos)
            return false;

        for (const std::string reserved : { "/godot", "/ui", "/media" })
            if (prefix == reserved || prefix.rfind (reserved + "/", 0) == 0)
                return false;

        return true;
    }

    std::string mountWithRoot (const doc::ShowDocument& document, const std::string& root)
    {
        for (const auto& mountId : declaredMountIds (document))
            if (const auto declaration = mountDeclarationFor (document, mountId))
                for (const auto& each : prefixesOf (declaration->prefix))
                    if (each == root)
                        return mountId;

        return {};
    }

    std::optional<MountDeclaration> mountDeclarationFor (const doc::ShowDocument& document,
                                                         const std::string& mountId)
    {
        const auto base = "/godot/mount/" + mountId + "/";
        const auto prefix = document.getAttribute (base + "prefix");

        if (! prefix.has_value())
            return std::nullopt;

        MountDeclaration declaration;
        declaration.id = mountId;
        declaration.prefix = *prefix;
        declaration.namespaceFile = document.getAttribute (base + "namespace").value_or (std::string {});
        declaration.panic = document.getAttribute (base + "panic").value_or (std::string ("park"));

        if (const auto rateCap = document.getAttribute (base + "rateCap"))
            if (const auto parsed = osc::parseDouble (*rateCap))
                declaration.rateCap = *parsed;

        declaration.anticipatable =
            document.getAttribute (base + "anticipatable").value_or (std::string ("false")) == "true";

        /*  WHAT A PERSON CALLS IT, AND WHETHER IT IS HEARD OR SPOKEN TO
            (2026-09-22). The name moves no cue and the two flags are read
            elsewhere - `rx` by the sender gate, `tx` by the runner - but they
            arrive here because this is the one place the document becomes a
            declaration, and a second reader would be a second chance to
            disagree with it. */
        declaration.name = document.getAttribute (base + "name").value_or (std::string {});

        declaration.rx =
            document.getAttribute (base + "rx").value_or (std::string ("false")) == "true";
        declaration.tx =
            document.getAttribute (base + "tx").value_or (std::string ("true")) == "true";
        declaration.bundles =
            document.getAttribute (base + "bundles").value_or (std::string ("false")) == "true";
        declaration.removePrefix =
            document.getAttribute (base + "removePrefix").value_or (std::string ("false")) == "true";

        /*  WHERE IT SENDS. `transport` was declared in Phase 1 and read by
            nobody; from Phase 2 it decides whether anything can be sent at all,
            and a mount naming a transport Go.dot cannot speak is refused when
            the show loads (loadMountFromBundle) rather than going quiet during
            it.

            `port` has no default, so an absent one stays 0 and is refused the
            same way. That is the whole of what makes a mistyped destination a
            load-time problem instead of a show-time mystery. */
        declaration.host = document.getAttribute (base + "host").value_or (std::string ("127.0.0.1"));
        declaration.transport = document.getAttribute (base + "transport").value_or (std::string ("udp"));
        declaration.serial = document.getAttribute (base + "serial").value_or (std::string {});
        declaration.framing = document.getAttribute (base + "framing").value_or (std::string ("length"));
        declaration.wire = document.getAttribute (base + "wire").value_or (std::string ("osc"));
        declaration.login = document.getAttribute (base + "login").value_or (std::string {});
        declaration.topics = document.getAttribute (base + "topics").value_or (std::string ("#"));
        declaration.midiPort = document.getAttribute (base + "midiPort").value_or (std::string {});

        const auto integer = [&document, &base] (const char* row, int otherwise)
        {
            if (const auto text = document.getAttribute (base + row))
                if (const auto parsed = osc::parseDouble (*text))
                    return static_cast<int> (*parsed);
            return otherwise;
        };
        declaration.midiChannel = integer ("midiChannel", 1);
        declaration.mscDevice = integer ("mscDevice", 127);
        declaration.mscFormat = integer ("mscFormat", 127);

        //  What it is given a tick (namespace draft §88, AUT).
        declaration.perTick = integer ("perTick", 20);

        if (const auto port = document.getAttribute (base + "port"))
            if (const auto parsed = osc::parseDouble (*port))
                declaration.port = static_cast<int> (*parsed);

        /*  And whether anything can be asked of it. Read here rather than
            inferred from the presence of a query port, because "it has a port"
            and "it will answer" are different claims and the second is the one
            a verified cue rests on. */
        declaration.readback = document.getAttribute (base + "readback")
                                 .value_or (std::string ("none"));

        if (const auto queryPort = document.getAttribute (base + "queryPort"))
            if (const auto parsed = osc::parseDouble (*queryPort))
                declaration.queryPort = static_cast<int> (*parsed);

        /*  ITS OTHER HOST, when it is two machines (namespace draft §208). An
            address that does not read as one is no second host at all rather
            than a refusal of the device: the first still works, and
            `mount/problem` has no sentence to spare for half a device. */
        declaration.secondHost = document.getAttribute (base + "secondHost").value_or (std::string {});

        if (! declaration.secondHost.empty() && ! osc::isIpv4Literal (declaration.secondHost))
            declaration.secondHost.clear();

        if (const auto secondPort = document.getAttribute (base + "secondPort"))
            if (const auto parsed = osc::parseDouble (*secondPort); parsed && *parsed >= 0.0 && *parsed <= 65535.0)
                declaration.secondPort = static_cast<int> (*parsed);

        if (const auto secondQueryPort = document.getAttribute (base + "secondQueryPort"))
            if (const auto parsed = osc::parseDouble (*secondQueryPort); parsed && *parsed >= 0.0 && *parsed <= 65535.0)
                declaration.secondQueryPort = static_cast<int> (*parsed);

        return declaration;
    }

    //==============================================================================
    MountResult loadMountFromBundle (const doc::ShowDocument& document, MountTable& mounts,
                                     const juce::File& bundleFolder, const std::string& mountId)
    {
        const auto declaration = mountDeclarationFor (document, mountId);

        if (! declaration.has_value())
            return MountResult::failed ("no mount " + mountId + " in this show");


        /*  WHERE IT SENDS, CHECKED WHEN THE SHOW OPENS, and refusing the whole
            mount rather than letting it load and fail one cue at a time.

            The reasoning is about which morning somebody finds out. A mount
            with no port loads perfectly well and then every network cue aimed
            at it does nothing, silently, because UDP has no way of telling
            anybody that nobody was listening. Refusing here puts the problem in
            front of whoever opened the file, alongside every other thing wrong
            with the bundle, which is the moment it costs least. */
        const auto refuse = [&mounts, &mountId] (std::string why)
        {
            /*  THE SENTENCE GOES WHERE A CLIENT CAN READ IT, not only to the
                terminal the caller prints on. Until 2026-09-22 these refusals
                were a line at startup and nothing else, so a device that could
                never work looked exactly like one that works - in the page, in
                the window, everywhere - until a cue failed during the show. */
            mounts.setProblem (mountId, why);
            return MountResult::failed (mountId + ": " + why);
        };

        /*  THE WIRE, before the transport (namespace draft §57, AFJ): the
            rcp wire (DP.7) and the line wire (DP.8) are lines of text on a
            connection and nothing else can carry them; the midi wire (DP.9)
            rides a MIDI port, a connection or a datagram, never a serial
            line; a word the schema lacks never reaches here. */
        if (declaration->wire != "osc" && declaration->wire != "rcp" && declaration->wire != "line"
              && declaration->wire != "midi" && declaration->wire != "mqtt" && declaration->wire != "shure"
              && declaration->wire != "ssc" && declaration->wire != "sscv2")
            return refuse ("wire \"" + declaration->wire + "\" is not one Go.dot renders - osc, rcp, line, midi, mqtt, shure, ssc"
                           " or sscv2");

        /*  THE MQTT WIRE AND TRANSPORT ARE ONE THING SEEN TWICE (namespace
            draft §67, ANA): a publish on a topic is what a broker takes and
            all it takes, so each is refused without the other. */
        if (declaration->wire == "mqtt" && declaration->transport != "mqtt")
            return refuse ("the mqtt wire rides the mqtt transport only - set the transport to mqtt");

        if ((declaration->wire == "rcp" || declaration->wire == "line") && declaration->transport != "tcp")
            return refuse ("the " + declaration->wire + " wire is lines of text on a connection - set the transport to tcp");

        //  A Shure receiver's command strings ride its TCP port 2202 (§124, BER).
        if (declaration->wire == "shure" && declaration->transport != "tcp")
            return refuse ("the shure wire is a receiver's command strings on a connection - set the transport to tcp");

        //  And Sennheiser's SSC a datagram each, on a socket of the device's own (§124, BES).
        if (declaration->wire == "ssc" && declaration->transport != "udp")
            return refuse ("the ssc wire is a Sennheiser receiver's JSON, a datagram each - set the transport to udp");

        //  And version 2 over TLS, which carries nothing else (§124, BET).
        if (declaration->wire == "sscv2" && declaration->transport != "https")
            return refuse ("the sscv2 wire is a Sennheiser base station's REST over TLS - set the transport to https");

        if (declaration->transport == "https" && declaration->wire != "sscv2")
            return refuse ("an https device speaks Sennheiser's version 2 only - set the wire to sscv2");

        if (declaration->wire == "midi" && declaration->transport == "serial")
            return refuse ("the midi wire does not ride a serial port - a MIDI port, a connection or a datagram");

        /*  HOW IT IS HEARD BACK (namespace draft §57, AFL; DP.10): each word
            belongs to a wire, and a word on the wrong one would wait for an
            answer that cannot come. */
        if ((declaration->readback == "get" || declaration->readback == "xremote" || declaration->readback == "subscribe")
              && declaration->wire != "osc"
              && ! (declaration->readback == "subscribe" && (declaration->wire == "ssc" || declaration->wire == "sscv2")))
            return refuse ("readback " + declaration->readback + " is an OSC device's way - set the wire to osc");

        if (declaration->readback == "notify" && declaration->wire != "rcp" && declaration->wire != "shure")
            return refuse ("readback notify is a Yamaha console's NOTIFY on the rcp wire, or a Shure receiver's REP on"
                           " the shure wire - set the wire to rcp or shure");

        if (declaration->readback == "midi" && declaration->wire != "midi")
            return refuse ("readback midi is a console's echoes on the midi wire - set the wire to midi");

        /*  A MIDI PORT (DP.9): one of the show's, bound or not - an unbound
            port fails the cue as a MIDI cue's does, `no-port` - and nothing
            but the midi wire goes down it. */
        if (declaration->transport == "midi")
        {
            if (declaration->wire != "midi")
                return refuse ("a MIDI port carries the midi wire only - set the wire to midi");

            if (declaration->midiPort.empty())
                return refuse ("it is reached over a MIDI port and names none");

            if (! document.getAttribute ("/godot/port/" + declaration->midiPort + "/name").has_value())
                return refuse ("it names MIDI port " + declaration->midiPort + ", which this show does not have");
        }

        /*  OSC OVER SLIP ON A SERIAL PORT (namespace draft §51, PC.11): the port
            has to be one of the show's, and reading packets rather than lines -
            a device on a port that reads lines would be sent packets it prints
            and heard as lines no device sent. */
        if (declaration->transport == "serial")
        {
            if (declaration->serial.empty())
                return refuse ("it is reached over a serial line and names no serial port");

            const auto framing = document.getAttribute ("/godot/serial/" + declaration->serial + "/framing");

            if (! framing.has_value())
                return refuse ("it names serial port " + declaration->serial + ", which this show does not have");

            if (*framing != "slip")
                return refuse ("its serial port reads lines; a device on a serial port needs OSC over SLIP"
                               " - set the port's framing to slip");
        }
        /*  OSC OVER A CONNECTION (namespace draft §57, AFJ; DP.6): a host and
            a port, as a datagram's, and a framing the link can cut the stream
            by. The connection itself is the links table's to open and keep,
            on a thread of its own; what fails there is on `mount/link` and
            is a fact about tonight, not about the declaration. */
        else if (declaration->transport == "tcp")
        {
            if (declaration->framing != "length" && declaration->framing != "slip")
                return refuse ("framing \"" + declaration->framing
                               + "\" is not one a connection carries - length, a size before each"
                                 " packet, or slip");

            if (declaration->host.empty())
                return refuse ("it is reached over a connection and names no host");
        }
        /*  A DEVICE ON AN MQTT BROKER (namespace draft §67, ANA, AND, ANE):
            the mqtt wire, filters a broker takes, no readback - it is heard
            by its topics - and a broker: a host and a port, 1883 when the
            port is left at nought, or Go.dot's own broker when the host is
            empty, which the show must have on. */
        else if (declaration->transport == "mqtt")
        {
            if (declaration->wire != "mqtt")
                return refuse ("an mqtt transport carries the mqtt wire only - set the wire to mqtt");

            if (declaration->readback != "none")
                return refuse ("readback " + declaration->readback
                               + " is a described device's way; an MQTT device is heard by its topics - set it to none");

            for (const auto& filter : prefixesOf (declaration->topics))
                if (! mqtt::validFilter (filter))
                    return refuse ("topic filter \"" + filter
                                   + "\" is not one a broker takes - + alone in its level, # alone and last");

            if (prefixesOf (declaration->topics).empty())
                return refuse ("it subscribes to nothing - name a topic filter, # for everything");

            if (declaration->host.empty()
                  && document.getAttribute ("/godot/network/broker").value_or (std::string ("false")) != "true")
                return refuse ("it is on Go.dot's broker, which the show has off"
                               " - turn it on in Show settings > Network, or name a broker");

            if (declaration->port < 0 || declaration->port > 65535)
                return refuse ("no usable port. A broker listens on 1883 unless it says otherwise");
        }
        /*  A BASE STATION OVER TLS (namespace draft §124, BET): a host to reach
            and a port, 443 unless it says another; whether its certificate is
            trusted is the link's to say, tonight, not the declaration's. */
        else if (declaration->transport == "https")
        {
            if (declaration->host.empty())
                return refuse ("it is reached over HTTPS and names no host");
        }
        else if (declaration->transport != "udp" && declaration->transport != "midi")
            return refuse ("transport \"" + declaration->transport
                           + "\" is declared but not implemented -"
                             " Go.dot speaks udp, tcp, serial, midi, mqtt and https to a mount today");

        if ((declaration->transport == "udp" || declaration->transport == "tcp" || declaration->transport == "https")
              && (declaration->port <= 0 || declaration->port > 65535))
            return refuse ("no usable port. A device has to say which port it listens"
                           " on; nothing can be inferred and UDP will never tell you it"
                           " was wrong");

        /*  AND AN ADDRESS THAT IS A NUMBER. Whatever was loaded under this
            name goes first: a device moved from a connection onto datagrams
            with a name still in its address would otherwise stay the device
            it was, and the show would say one thing and send another. */
        if (namesItsUdpHost (*declaration))
        {
            mounts.unload (mountId);

            return refuse (declaration->host.empty()
                             ? std::string ("no address. A device reached by UDP is reached by its IP address,"
                                            " four numbers with dots between, such as 192.168.1.20")
                             : "\"" + declaration->host + "\" is a name, and a device reached by UDP is reached by"
                               " its IP address, four numbers with dots between, such as 192.168.1.20 - a name is"
                               " looked up before every message, and a slow answer would hold GO");
        }

        /*  A DEVICE THAT DESCRIBES NOTHING IS DECLARED AND NOT READ.

            This used to be the first refusal in this function, and it made the
            description file the price of having a device at all. Most desks
            have no such file and never will (PRD 3.22): what a show knows
            about an X32 is where it is and what to send it. So an empty
            namespace now means an OPAQUE device - see `MountDeclaration::
            opaque` for what that costs - and the checks above still apply,
            because a device with no port is useless whether or not anybody
            described it. */
        if (declaration->opaque())
        {
            mounts.setProblem (mountId, {});
            return mounts.declare (*declaration);
        }

        /*  Bundle-relative, and it has to STAY inside the bundle. A namespace
            path of "../../etc/passwd" is not a threat model Phase 1 has, but a
            show that reads a file from outside its own folder is not a show
            anybody can hand to somebody else and expect to work. */
        const auto file = bundleFolder.getChildFile (juce::String (declaration->namespaceFile));

        if (! file.isAChildOf (bundleFolder))
            return refuse ("\"" + declaration->namespaceFile
                           + "\" points outside the bundle");

        /*  THE DESCRIPTION IN HAND (audit 2026-12-24, A45): the table holds
            the text of a file a preset's command gave it
            (`MountTable::holdDescription`), and the bundle is not read for
            what is known - on the tick, and before the file is there. */
        juce::MemoryBlock bytes;
        const auto* described = mounts.heldDescription (declaration->namespaceFile);

        if (described == nullptr)
        {
            if (! file.existsAsFile())
                return refuse ("no " + declaration->namespaceFile + " in this bundle");

            if (! file.loadFileAsData (bytes))
                return refuse ("cannot read " + declaration->namespaceFile);
        }

        auto result = mounts.load (*declaration,
                                   described != nullptr
                                     ? std::string_view (*described)
                                     : std::string_view (static_cast<const char*> (bytes.getData()), bytes.getSize()));

        /*  The problems a namespace has are already sentences naming this
            mount; the first is what a one-line readout shows. */
        mounts.setProblem (mountId, result.ok || result.problems.empty()
                                      ? std::string {} : result.problems.front());

        return result;
    }

    std::vector<std::string> loadAllMountsFromBundle (const doc::ShowDocument& document,
                                                      MountTable& mounts,
                                                      const juce::File& bundleFolder)
    {
        std::vector<std::string> problems;

        for (const auto& id : declaredMountIds (document))
        {
            const auto result = loadMountFromBundle (document, mounts, bundleFolder, id);

            for (const auto& problem : result.problems)
                problems.push_back (problem);

            /*  AND WHAT DID NOT STOP IT LOADING (2026-10-02, K1), marked as
                such, so the lines a show prints as it opens say it too. A
                client reads the same sentences from `/godot/document/warnings`
                (`MountTable::warnings`). */
            if (result.ok)
                for (const auto& warning : result.warnings)
                    problems.push_back ("warning: " + warning);
        }

        return problems;
    }


    //==============================================================================
    void refreshMountDeclarations (const doc::ShowDocument& document, MountTable& mounts,
                                   const juce::File& bundleFolder)
    {
        const auto declared = declaredMountIds (document);

        for (const auto& id : declared)
        {
            const auto wanted = mountDeclarationFor (document, id);

            if (! wanted.has_value())
                continue;

            const auto* held = mounts.declarationOf (id);

            /*  NEW, OR MOVED TO ANOTHER ADDRESS SPACE: read it properly. The
                prefix decides every mounted node's address and the namespace
                file decides which nodes there are, so either one changing
                means what is loaded is about a different thing. */
            if (held == nullptr
                  || held->prefix != wanted->prefix
                  || held->namespaceFile != wanted->namespaceFile
                  || held->transport != wanted->transport
                  || held->serial != wanted->serial)
            {
                loadMountFromBundle (document, mounts, bundleFolder, id);
                continue;
            }

            /*  EVERYTHING ELSE KEEPS THE NODES. A retyped port is a different
                destination for the same device, not a different device. */
            /*  As the table holds it, turned to the machine that leads (audit
                2027-01-02, C76): compared with the rows, which never say that, a
                device whose backup leads differed at every edit of the show, and the
                tree of every device was made again fifty times a second in a drag. */
            if (! (*held == asReached (*wanted, held->secondLeads)))
            {
                /*  BUT NOT INTO A DECLARATION THE LOADER REFUSES FOR ITS ADDRESS
                    (audit 2026-12-24, A38): an address retyped as a name came
                    this way and was taken, where the same show opened afresh
                    was refused. The device stops being one until its address
                    is a number again, and says why on its line, as a show
                    opened with that name in it does. */
                if (namesItsUdpHost (*wanted))
                {
                    loadMountFromBundle (document, mounts, bundleFolder, id);
                    continue;
                }

                mounts.updateDeclaration (*wanted);
            }
        }

        /*  AND A DEVICE SOMEBODY DELETED STOPS BEING ONE. Without this its
            nodes would answer for the rest of the session and its prefix would
            go on claiming addresses, so a cue re-aimed at its replacement
            would still be matched to the ghost. */
        for (const auto& id : mounts.ids())
            if (std::find (declared.begin(), declared.end(), id) == declared.end())
                mounts.unload (id);
    }

    //==============================================================================
    void registerMountCommands (CommandRegistry& registry, const doc::ShowDocument& document,
                                MountTable& mounts, const juce::File& bundleFolder)
    {
        /*  WHAT A TARGET SAID, arriving as a command like everything else the
            machine learns (§3.15). Origin `mount:<id>`, applied on the tick it
            reached the tick thread, and in the log - which is what lets a
            verified cue replay on a laptop with no network: the answer is
            re-injected from the record and the comparison comes out the same.

            It is written by MountProbe's thread and by nothing else in
            production. There is no origin check on it, for the same reason
            there is none on `run.started` or `audio.armed` - the namespace
            draft calls for one and no engine-origin command has ever had it, so
            adding it to this one alone would be a rule with one member. */
        /*  WHAT A CONSOLE ANSWERED to a line it was sent (namespace draft §57,
            AFJ; DP.7): OK, OKm or ERROR with the line, logged as a serial
            port's lines are and kept as the device's last reply for the
            Network tab. Engine origin `link:<id>`; a replay holds the same
            answers on the same ticks. */
        registry.add ({ "mount.replied",
                        "A line a console answered to one it was sent: OK, OKm or ERROR, and the line whole.",
                        { { "mount", 's', false }, { "word", 's', false }, { "line", 's', false } },
                        true,
                        [&mounts] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            mounts.noteReply (args[0].getString(), args[1].getString(), args[2].getString());
                            return Outcome::ok (args);
                        } });

        registry.add ({ "mount.readback",
                        "What a mounted target said one of its nodes currently holds.",
                        { { "mount", 's', false }, { "address", 's', false },
                          { "value", '*', false }, { "observed", 'T', true },
                          { "writes", 'h', true }, { "more", '*', true, true } },
                        true,
                        [&mounts] (CommandContext& context, const std::vector<osc::Value>& args)
                        {
                            /*  ONE RECORD, TWO STORES. A cue waiting on this
                                node consumes a read-back; an observation is
                                what the target says when nobody asked on a
                                cue's behalf, and the two are kept apart so that
                                a periodic sweep cannot make a verification pass
                                by construction (Mount.h says it at length).

                                The flag is trailing and optional, so every log
                                written before observations existed replays as
                                what it was: a verify.

                                AND AN OBSERVATION SAYS HOW MANY WRITES IT WAS
                                ASKED AFTER (2026-10-03, namespace draft §24.13,
                                OU): the table drops one asked before its last
                                write of the address. Only hooks read the store,
                                and a replay runs none, so what this keeps
                                changes nothing a replay reproduces; the record
                                is applied as it came either way. */
                            /*  AND THE REST OF A NODE OF SEVERAL ARGUMENTS
                                after the two flags (namespace draft §45), so a
                                record of one value reads as it always did. */
                            osc::Values values { args[2] };

                            if (args.size() > 5)
                                values.insert (values.end(), args.begin() + 5, args.end());

                            if (args.size() > 3 && args[3].getBool())
                                mounts.noteObservation (args[1].getString(), values,
                                                        context.tick,
                                                        args.size() > 4 && args[4].isInt64()
                                                          ? args[4].getInt64() : -1);
                            else
                                mounts.noteReadback (args[1].getString(), values);

                            return Outcome::ok (args);
                        } });

        /*  WHAT A DEVICE SAID, heard (namespace draft 45, O.8, YZ): a report a
            device with `rx` on sent under its own prefix, taken on the tick
            from the socket thread's box - origin `mount:<id>`, and in the log,
            so a replay keeps the same account of the device. Kept as an
            observation, the store the sweep's answers go to; never written to
            the node and never sent back. Any number of values, none included. */
        registry.add ({ "mount.heard",
                        "What a device with rx on reported one of its addresses holds.",
                        { { "mount", 's', false }, { "address", 's', false }, { "values", '*', true, true } },
                        true,
                        [&mounts] (CommandContext& context, const std::vector<osc::Value>& args)
                        {
                            const osc::Values values (args.begin() + 2, args.end());
                            mounts.noteObservation (args[1].getString(), values, context.tick, -1);
                            mounts.noteHeard (args[0].getString(), args[1].getString(), context.tick);
                            return Outcome::ok (args);
                        } });

        registry.add ({ "mount.load",
                        "Re-reads a mount's OSCQuery description from the bundle.",
                        { { "id", 's', false } },
                        true,
                        [&document, &mounts, &bundleFolder]
                        (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto& id = args[0].getString();
                            const auto result = loadMountFromBundle (document, mounts,
                                                                     bundleFolder, id);

                            if (result.ok)
                                return Outcome::ok (args);

                            /*  bad-namespace rather than unknown-id, because the
                                mount was named correctly and what failed is the
                                file it points at - which is somebody else's, and
                                is the thing to go and look at. */
                            return Outcome::rejected (mountDeclarationFor (document, id).has_value()
                                                        ? reason::badNamespace
                                                        : reason::unknownId);
                        } });
    }

    //==============================================================================
    void registerTreeCommands (CommandRegistry& registry, TouchTable& touches)
    {
        //----------------------------------------------------------------------
        registry.add ({ "node.touch",
                        "Holds a node for this origin: it stops receiving pushes for it until"
                        " it releases.",
                        { { "address", 's', false } },
                        true,
                        [&touches] (CommandContext& context, const std::vector<osc::Value>& args)
                        {
                            const auto origin = originOf (context);

                            if (! origin.has_value())
                                return Outcome::rejected (reason::badAddress);

                            const auto& address = args[0].getString();

                            if (address.empty())
                                return Outcome::rejected (reason::badAddress);

                            /*  Touching something already held is applied, not
                                rejected. A surface that sends touch on every
                                movement rather than only on the first is doing
                                something reasonable, and an R record per frame
                                would bury the log in noise about nothing. */
                            touches.touch (*origin, address);
                            return Outcome::ok (args);
                        } });

        //----------------------------------------------------------------------
        registry.add ({ "node.release",
                        "Gives a node back: this origin receives its current value once, and"
                        " pushes for it resume.",
                        { { "address", 's', false } },
                        true,
                        [&touches] (CommandContext& context, const std::vector<osc::Value>& args)
                        {
                            const auto origin = originOf (context);

                            if (! origin.has_value())
                                return Outcome::rejected (reason::badAddress);

                            const auto& address = args[0].getString();

                            if (address.empty())
                                return Outcome::rejected (reason::badAddress);

                            /*  Releasing something not held is applied too, and
                                for a sturdier reason than the one above: a
                                surface reconnecting after a drop has no idea
                                what the engine still thinks it holds, and the
                                honest thing for it to do is release everything
                                it might have. Refusing would punish exactly the
                                client that is trying to get back in step. */
                            touches.release (*origin, address);
                            return Outcome::ok (args);
                        } });

        //----------------------------------------------------------------------
        /*  Everything this origin holds, in one command, because a DISCONNECT
            is one event and not a list of them.

            PRD 3.16 requires it: a surface that crashed mid-gesture must not
            leave a node gated against everybody for the rest of the show. The
            server calls it when a WebSocket closes.

            IT IS A NAMED COMMAND rather than the server reaching into the touch
            table, and for two reasons that both matter. The table belongs to
            the tick thread and a disconnect arrives on a socket thread, so a
            direct call would be the one place in the engine where a server
            thread writes to the model - and it would race the flush that reads
            the same table. And PRD 3.15 wants the log to record what happened:
            a surface dropping mid-show IS what happened, and a replay that
            skipped it would diverge from the session it claims to reproduce.

            Applied even when the origin held nothing. A client reconnecting
            after a drop has no idea what the engine still thinks it holds, and
            refusing would punish exactly the client trying to get back in
            step - the same reasoning as node.release above. */
        registry.add ({ "node.releaseAll",
                        "Gives back everything one origin is holding. Sent when it disconnects.",
                        {},
                        true,
                        [&touches] (CommandContext& context, const std::vector<osc::Value>& args)
                        {
                            const auto origin = originOf (context);

                            if (! origin.has_value())
                                return Outcome::rejected (reason::badAddress);

                            touches.releaseAll (*origin);
                            return Outcome::ok (args);
                        } });
    }
}

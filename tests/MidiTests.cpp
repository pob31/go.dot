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

/*  THE SEAM BETWEEN JUCE'S MIDI AND THE ENGINE'S.

    One function - `eventFrom` - and it is the only place in the engine that
    knows what a `juce::MidiMessage` is. Everything above it works on the
    engine's own `MidiEvent`, which is what lets the matching be tested on a
    machine with no MIDI interface.

    So this file tests the conversion, which needs no port either: a
    `juce::MidiMessage` can be built from bytes. What cannot be tested without
    hardware is opening a real device, and that is on the hardware checklist.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/Engine.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/cue/TriggerIndex.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Schema.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>
#include <wfg/engine/midi/MidiInputs.h>
#include <wfg/engine/midi/MidiService.h>
#include <wfg/engine/midi/PortBinder.h>
#include <wfg/engine/midi/PortTable.h>

#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <vector>

using namespace wfg;

TEST_CASE ("midi: a message becomes the event the matchers take")
{
    const auto noteOn = midi::eventFrom (juce::MidiMessage::noteOn (3, 60, (juce::uint8) 100),
                                         "Desk");

    CHECK (noteOn.port == "Desk");
    CHECK (noteOn.type == cue::triggerType::noteOn);
    CHECK (noteOn.channel == 3);
    CHECK (noteOn.number == 60);
    CHECK (noteOn.data == 100);

    const auto noteOff = midi::eventFrom (juce::MidiMessage::noteOff (3, 60, (juce::uint8) 64),
                                          "Desk");

    CHECK (noteOff.type == cue::triggerType::noteOff);
    CHECK (noteOff.number == 60);

    const auto controller = midi::eventFrom (juce::MidiMessage::controllerEvent (7, 11, 64),
                                             "Desk");

    CHECK (controller.type == cue::triggerType::controlChange);
    CHECK (controller.channel == 7);
    CHECK (controller.number == 11);
    CHECK (controller.data == 64);

    const auto program = midi::eventFrom (juce::MidiMessage::programChange (2, 12), "Desk");

    CHECK (program.type == cue::triggerType::programChange);
    CHECK (program.channel == 2);
    CHECK (program.number == 12);
}

TEST_CASE ("midi: a note-on of velocity nought is reported as a note-ON")
{
    /*  WHICH IS NOT WHAT JUCE SAYS BY DEFAULT, and the difference matters here.

        `MidiMessage::isNoteOn()` answers false for a note-on carrying velocity
        nought, because on a synthesiser that message means "release" - and for
        a synthesiser that is the right answer. Here it is the wrong one: §3.7
        lets a trigger ask for a velocity, and matching `data = 0` on a `noteOn`
        is precisely how somebody catches the release from the very many
        surfaces that spell it that way.

        So the classification is by the status byte. What the wire said is what
        is reported; what it MEANS is the trigger's business. */
    const auto message = juce::MidiMessage::noteOn (1, 60, (juce::uint8) 0);

    REQUIRE_FALSE (message.isNoteOn());          // JUCE's reading
    REQUIRE (message.isNoteOff());

    const auto event = midi::eventFrom (message, "Desk");

    CHECK (event.type == cue::triggerType::noteOn);
    CHECK (event.data == 0);
}

TEST_CASE ("midi: an event nothing listens for has no type, and fires nothing")
{
    /*  Clock, active sensing, pitch bend, aftertouch, system exclusive: a
        surface sends a great deal that is not a trigger, and the four types
        §3.7 lists are the four a surface uses to say "this button". Anything
        else converts to an event with no type, and the caller drops it before
        the matcher is troubled - which matters at MIDI clock's twenty-four
        messages a beat. */
    for (const auto& message : { juce::MidiMessage::midiClock(),
                                 juce::MidiMessage::midiStart(),
                                 juce::MidiMessage::pitchWheel (1, 8192),
                                 juce::MidiMessage::aftertouchChange (1, 60, 64),
                                 juce::MidiMessage::channelPressureChange (1, 64) })
    {
        const auto event = midi::eventFrom (message, "Desk");
        CHECK (event.type.empty());
    }

    /*  AND ALL NOTES OFF IS NOT ONE OF THEM, which is worth knowing rather than
        guessing: on the wire it is controller 123, so it converts to a control
        change and a trigger listening for controller 123 matches it. That is
        the wire's truth and it is the right answer - a desk's panic button is a
        perfectly reasonable thing to hang a cue on. */
    const auto panic = midi::eventFrom (juce::MidiMessage::allNotesOff (1), "Desk");

    CHECK (panic.type == cue::triggerType::controlChange);
    CHECK (panic.number == 123);
}

TEST_CASE ("midi: two interfaces of one name on two ports are stamped each with its own, and letting go of one leaves the other (audit 2026-12-24, A39)")
{
    /*  The audit: "Two MIDI inputs of the same name can be routed as one."
        The table was kept by the device's name: the second X-Touch to open
        took the first one's entry, and both were stamped with its port. */
    midi::DevicePorts ports;
    ports.claim ("usb-1-touch", "PT000001");
    ports.claim ("usb-2-touch", "PT000002");

    CHECK (ports.portOf ("usb-1-touch", "X-Touch") == "PT000001");
    CHECK (ports.portOf ("usb-2-touch", "X-Touch") == "PT000002");

    //  A device no port claimed is stamped with its own name, as a bare --midi-in is.
    CHECK (ports.portOf ("usb-3-keys", "Keys") == "Keys");

    //  One port let go of: its device only, the namesake still its own port's.
    CHECK (ports.release ("PT000001") == std::vector<std::string> { "usb-1-touch" });
    CHECK (ports.portOf ("usb-1-touch", "X-Touch") == "X-Touch");
    CHECK (ports.portOf ("usb-2-touch", "X-Touch") == "PT000002");
    CHECK (ports.release ("PT000001").empty());

    //  A port moved onto another device holds that one from then on, and the first no longer.
    ports.claim ("usb-1-touch", "PT000002");
    CHECK (ports.portOf ("usb-1-touch", "X-Touch") == "PT000002");
    CHECK (ports.release ("PT000002").size() == 2u);
}

/*  WHAT THAT TABLE STANDS ON, ASKED OF THE MACHINE'S OWN INTERFACES: a device
    is claimed by the identifier it is listed and opened by, and found again by
    the identifier it says once open. Were the two not the same text, no bound
    port would be stamped and no surface would move a strip. Skipped unless
    WFG_MIDI_HARDWARE is set: it opens every MIDI input the machine has, which
    a Go.dot running beside it may be holding, and no CI runner has one. */
TEST_CASE ("midi: an input says, once open, the identifier it was listed and opened by (audit 2026-12-24, A39)")
{
    if (juce::SystemStats::getEnvironmentVariable ("WFG_MIDI_HARDWARE", {}).isEmpty())
        return;

    struct Deaf : juce::MidiInputCallback
    {
        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override {}
    };

    Deaf deaf;
    int opened = 0;

    for (const auto& listed : juce::MidiInput::getAvailableDevices())
    {
        auto input = juce::MidiInput::openDevice (listed.identifier, &deaf);

        if (input == nullptr)
        {
            MESSAGE ("  not opened (held elsewhere?): " << listed.name.toStdString());
            continue;
        }

        ++opened;
        MESSAGE ("  " << listed.name.toStdString() << ": listed as " << listed.identifier.toStdString()
                 << ", says " << input->getIdentifier().toStdString());
        CHECK (input->getIdentifier() == listed.identifier);
        CHECK (input->getName() == listed.name);
    }

    MESSAGE ("opened " << opened << " MIDI input(s)");
}

TEST_CASE ("midi: this machine's ports are a list, and an empty one is an answer")
{
    /*  A port list is a fact about the machine. An empty one is a fact too, and
        making it an error would mean the only build that could run this is one
        with hardware plugged into it - which is no CI runner. */
    const auto inputs = midi::availableInputs();
    const auto outputs = midi::availableOutputs();

    MESSAGE ("this machine has " << inputs.size() << " MIDI input(s) and "
             << outputs.size() << " output(s)");

    for (const auto& name : inputs)
        MESSAGE ("  in:  " << name);

    for (const auto& name : outputs)
        MESSAGE ("  out: " << name);

    CHECK (true);
}

TEST_CASE ("midi: a device that is not there is refused, and the message names what is")
{
    /*  A trigger that never fires because a cable is in the wrong socket is the
        failure this exists to make loud, and the moment to say so is while
        somebody is still looking at the terminal they typed it into. The answer
        is almost always one of the names this machine does have, spelled
        differently - so they are in the message. */
    midi::MidiInputs inputs;

    CHECK_FALSE (inputs.open ("no such port, surely"));
    REQUIRE (inputs.problems().size() == 1u);
    CHECK (inputs.problems().front().find ("--midi-in") != std::string::npos);
    CHECK (inputs.problems().front().find ("no such port, surely") != std::string::npos);
    CHECK (inputs.count() == 0u);
}

//==============================================================================
/*  MIDI CUES: THE BYTES, AND THE CUE THAT SENDS THEM.

    §3.10 asks for every MIDI event type, which means the interesting half of a
    MIDI cue is arithmetic on seven document fields - a status byte, a channel
    that is one-based on the page and nought-based on the wire, and a pitch bend
    that is fourteen bits in two halves. All of that is a pure function and is
    checked here byte for byte.

    THE OTHER HALF IS THAT NOTHING REAL IS NEEDED TO CHECK IT. JUCE makes
    virtual MIDI ports on macOS and Linux and not on Windows, so a test that
    wanted to HEAR a cue would run on two platforms of three - and on no CI
    runner, none of which has a MIDI interface. A recording sink runs
    everywhere, and what it records is exactly what would have left.
*/
#include <wfg/engine/midi/MidiMessages.h>

namespace
{
    /** The sink as a notebook: what was sent, to which port, in order. */
    struct RecordingSink final : midi::MidiSink
    {
        std::string send (const std::string& port, const midi::Bytes& bytes) override
        {
            if (! bound.empty() && bound.find (port) == std::string::npos)
                return midi::sendError::noPort;

            sent.push_back ({ port, bytes });
            return {};
        }

        struct Message
        {
            std::string port;
            midi::Bytes bytes;
        };

        /** Empty accepts any port; otherwise only this one. */
        std::string bound;
        std::vector<Message> sent;
    };

    /** A cue's bytes as a readable string, for a failure message worth having. */
    std::string hexOf (const midi::Bytes& bytes)
    {
        static const char* digits = "0123456789ABCDEF";
        std::string out;

        for (const auto byte : bytes)
        {
            if (! out.empty())
                out += ' ';

            out += digits[byte >> 4];
            out += digits[byte & 0x0f];
        }

        return out;
    }

    /*  Declares a <Port> and answers with its identifier, which is what a cue
        carries. Hand-built because there is no `port.create` command: a show's
        ports are authored, not made by a client at half past seven. */
    std::string declarePort (doc::ShowDocument& document, const std::string& name)
    {
        auto ports = document.root().getChildWithName ("MidiPorts");

        if (! ports.isValid())
        {
            ports = juce::ValueTree { "MidiPorts" };
            document.root().appendChild (ports, nullptr);
        }

        const auto id = document.ids().generate();

        juce::ValueTree port { "Port" };
        port.setProperty (juce::Identifier ("id"), juce::String (id), nullptr);
        port.setProperty (juce::Identifier ("name"), juce::String (name), nullptr);
        ports.appendChild (port, nullptr);

        return id;
    }

    midi::Bytes bytesFor (const midi::MessageSpec& spec)
    {
        const auto built = midi::messageFor (spec);
        INFO ("problem: " << built.problem);
        REQUIRE (built.ok());
        return built.bytes;
    }
}

TEST_CASE ("midi cue: every event type PRD 3.10 lists comes out as its own bytes")
{
    /*  The whole table, and each row is a different way to be wrong: a status
        nibble, a channel that is one-based on the page and nought-based on the
        wire, a type with one data byte rather than two, and a bend that is
        neither. */
    struct Case
    {
        const char* type;
        int channel, number, data;
        midi::Bytes expected;
    };

    const Case cases[] = {
        { "noteOn",          1,  60, 100, { 0x90, 0x3c, 0x64 } },
        { "noteOn",         16,  60, 100, { 0x9f, 0x3c, 0x64 } },
        { "noteOff",         2,  60,   0, { 0x81, 0x3c, 0x00 } },
        { "controlChange",   3,   7, 127, { 0xb2, 0x07, 0x7f } },
        { "aftertouch",      4,  60,  64, { 0xa3, 0x3c, 0x40 } },
        { "programChange",   5,  12,   0, { 0xc4, 0x0c } },
        { "channelPressure", 6,   0,  90, { 0xd5, 0x5a } },

        /*  FOURTEEN BITS IN TWO SEVEN-BIT HALVES, least significant first, and
            8192 is the centre - which is the one number in MIDI that everybody
            gets the wrong way round at least once. */
        { "pitchBend",       7,   0, 8192, { 0xe6, 0x00, 0x40 } },
        { "pitchBend",       7,   0,    0, { 0xe6, 0x00, 0x00 } },
        { "pitchBend",       7,   0, 16383, { 0xe6, 0x7f, 0x7f } },
    };

    for (const auto& one : cases)
    {
        midi::MessageSpec spec;
        spec.type = one.type;
        spec.channel = one.channel;
        spec.data1 = one.number;
        spec.data2 = one.data;

        const auto bytes = bytesFor (spec);

        INFO (one.type << " ch " << one.channel << ": got " << hexOf (bytes)
               << ", wanted " << hexOf (one.expected));
        CHECK (bytes == one.expected);
    }
}

TEST_CASE ("midi cue: a note-on of velocity nought is a note-on, because that is what was asked for")
{
    /*  JUCE's own factory turns this into a note-off, which is right for a
        synthesiser and wrong for a cue engine: the document said noteOn and a
        show that quietly sent something else would be a show nobody could debug
        from the file. The same rule the INPUT side follows for the same
        reason - see MidiInputs' eventFrom. */
    midi::MessageSpec spec;
    spec.type = "noteOn";
    spec.channel = 1;
    spec.data1 = 60;
    spec.data2 = 0;

    CHECK (bytesFor (spec) == midi::Bytes { 0x90, 0x3c, 0x00 });
}

TEST_CASE ("midi cue: a value outside its range is refused rather than clamped")
{
    /*  Clamping is how a show goes out wrong quietly: somebody meant something
        this cue cannot do, and the nearest legal message is not it. The schema
        already refuses each of these when the document is written, so this is
        the second net - the one that catches a value that arrived over the
        wire. */
    const auto refused = [] (const char* type, int channel, int number, int data)
    {
        midi::MessageSpec spec;
        spec.type = type;
        spec.channel = channel;
        spec.data1 = number;
        spec.data2 = data;

        INFO (type << " ch " << channel << " n " << number << " d " << data);
        CHECK_FALSE (midi::messageFor (spec).ok());
    };

    refused ("noteOn", 0, 60, 100);           // channels are one-based
    refused ("noteOn", 17, 60, 100);
    refused ("noteOn", 1, 128, 100);          // seven bits
    refused ("noteOn", 1, 60, 128);
    refused ("pitchBend", 1, 0, 16384);       // fourteen
    refused ("programChange", 1, 128, 0);
    refused ("nonsense", 1, 60, 100);         // a type nothing sends
}

TEST_CASE ("midi cue: sysex is read as hex the way a manual prints it")
{
    midi::MessageSpec spec;
    spec.type = "sysex";
    spec.sysex = "F0 7E 00 06 01 F7";

    CHECK (bytesFor (spec) == midi::Bytes { 0xf0, 0x7e, 0x00, 0x06, 0x01, 0xf7 });

    /*  Case and spacing are what somebody's fingers did, not what they meant. */
    spec.sysex = "f07e0006 01f7";
    CHECK (bytesFor (spec) == midi::Bytes { 0xf0, 0x7e, 0x00, 0x06, 0x01, 0xf7 });

    /*  THE FRAMING IS ADDED WHEN IT IS ABSENT, because a person copying the
        middle of a table out of a manual has the payload and not the envelope. */
    spec.sysex = "7E 00 06 01";
    CHECK (bytesFor (spec) == midi::Bytes { 0xf0, 0x7e, 0x00, 0x06, 0x01, 0xf7 });
}

TEST_CASE ("midi cue: a sysex that is not a sysex is refused")
{
    const auto refused = [] (const char* hex)
    {
        midi::MessageSpec spec;
        spec.type = "sysex";
        spec.sysex = hex;

        INFO ("sysex \"" << hex << "\"");
        CHECK_FALSE (midi::messageFor (spec).ok());
    };

    refused ("");                        // nothing to send
    refused ("F0 7E 0");                 // half a byte is not a byte
    refused ("F0 7E ZZ F7");             // not hex
    refused ("F0 7E 00 06");             // opened and never closed
    refused ("7E 00 06 F7");             // closed and never opened
    refused ("F0 7E 90 06 F7");          // a status byte inside the dump
    refused ("7E 90 06");                // and inside one the author did not frame (audit 2026-12-02)
    refused ("7E F7 06");
}

TEST_CASE ("midi cue: hexBytes is where a typed-in dump is judged")
{
    midi::Bytes out;

    CHECK (midi::hexBytes ("00 7F FF", out));
    CHECK (out == midi::Bytes { 0x00, 0x7f, 0xff });

    CHECK (midi::hexBytes ("", out));
    CHECK (out.empty());

    CHECK_FALSE (midi::hexBytes ("0", out));
    CHECK_FALSE (midi::hexBytes ("0G", out));
}

//==============================================================================
/*  WHICH CABLE A PORT IS ON, AND WHAT SURVIVES MOVING IT (2026-09-22).

    The author's question was "what is best if switching USB ports?" and the
    answer has two halves, because the two things a MIDI device can be named by
    fail in opposite directions. An identifier is operating-system formatted
    and carries the device's instance path on Windows, so a cable in another
    socket usually has a new one - and it is the only thing that can tell two
    identical interfaces apart. A name survives the move and cannot.

    `PortTable::match` is that rule in one function, so both sides of the cable
    ask the same thing and a case can hand it a list with no hardware in the
    room.
*/
TEST_CASE ("midi: a port matches its device by identifier first and by name second")
{
    const std::vector<midi::Device> machine {
        { "MIDIMATE II", "USB/VID_0763&PID_1001/5&1a2b3c&0&1" },
        { "Dante Midi Port 1", "dante-1" },
    };

    std::string why;

    SUBCASE ("the identifier wins when it is there")
    {
        const auto* found = midi::PortTable::match (machine, "Dante Midi Port 1",
                                                    "USB/VID_0763&PID_1001/5&1a2b3c&0&1", why, false);

        REQUIRE (found != nullptr);
        CHECK (found->name == "MIDIMATE II");
        CHECK (why.empty());
    }

    SUBCASE ("and the name catches a cable that moved to another socket")
    {
        /*  The identifier it was bound to last time is gone, because the
            device instance path changed with the port. The name is still the
            device's own, so the port finds it. */
        const auto* found = midi::PortTable::match (machine, "MIDIMATE II",
                                                    "USB/VID_0763&PID_1001/5&9z8y7x&0&4", why);

        REQUIRE (found != nullptr);
        CHECK (found->name == "MIDIMATE II");
    }

    SUBCASE ("a name nothing answers to is a sentence and not a guess")
    {
        CHECK (midi::PortTable::match (machine, "A desk nobody owns", {}, why) == nullptr);
        CHECK (why.find ("A desk nobody owns") != std::string::npos);
    }

    SUBCASE ("and two devices of one name are refused rather than picked between")
    {
        /*  THE CASE THE IDENTIFIER EXISTS FOR, and where it has been lost the
            honest answer is none: a MIDI cue arriving at the wrong desk is
            worse than one that does not arrive. */
        const std::vector<midi::Device> twins {
            { "MIDIMATE II", "one" }, { "MIDIMATE II", "two" } };

        CHECK (midi::PortTable::match (twins, "MIDIMATE II", {}, why) == nullptr);
        CHECK (why.find ("2 devices") != std::string::npos);

        //  With the identifier remembered, the same pair is unambiguous.
        const auto* found = midi::PortTable::match (twins, "MIDIMATE II", "two", why);
        REQUIRE (found != nullptr);
        CHECK (found->identifier == "two");
    }

    SUBCASE ("a port that asks for nothing is bound to nothing, and that is not a fault")
    {
        CHECK (midi::PortTable::match (machine, {}, {}, why) == nullptr);
        CHECK (why.empty());
    }

    SUBCASE ("an identifier alone, once the device has gone, says so")
    {
        CHECK (midi::PortTable::match (machine, {}, "a device that left", why) == nullptr);
        CHECK_FALSE (why.empty());
    }
}

TEST_CASE ("midi: where an identifier is only a place, a port does not take the device that is there now (proofread 2026-12-28, 05-network 9)")
{
    /*  Linux: "24-0" is the first sound card's, whoever that is tonight. The
        system's rule is passed in, so the case runs on all three. */
    using midi::PortBinder;
    using midi::PortWish;
    using Devices = std::vector<midi::Device>;

    const auto wish = [] (std::string id, std::string device, std::string place)
    {
        PortWish made;
        made.id = std::move (id);
        made.outputDevice = std::move (device);
        made.outputDeviceId = std::move (place);
        return made;
    };

    const auto matched = [] (const Devices& there, const PortWish& wanted, bool places)
    {
        std::string why;
        const auto* found = midi::PortTable::match (there, wanted.outputDevice, wanted.outputDeviceId, why, places);
        return found != nullptr ? found->name + " " + found->identifier : std::string {};
    };

    const auto lights = wish ("PORTONE1", "Lights", "24-0");
    const auto keys = wish ("PORTTWO2", "Keys", "28-0");
    const Devices otherWayRound { { "Keys", "24-0" }, { "Lights", "28-0" } };

    //  The rule alone: its own by its name, elsewhere by the identifier, and by that alone where no name is asked for.
    CHECK (matched (otherWayRound, lights, true) == "Lights 28-0");
    CHECK (matched (otherWayRound, lights, false) == "Keys 24-0");
    CHECK (matched (otherWayRound, wish ("PORTONE1", "", "24-0"), true) == "Keys 24-0");
    CHECK (matched ({ { "Keys", "24-0" } }, lights, true) == "");
    CHECK (matched ({ { "Lights", "24-0" }, { "Lights", "28-0" } }, lights, true) == "Lights 24-0");

    //  And as the ports are looked for, each from what the look before saw.
    PortBinder::Beside beside;
    const auto look = [&] (const std::vector<PortWish>& all, const Devices& there)
    {
        PortBinder::noteBeside (all, {}, there, beside, true);
        return matched (there, PortBinder::lookedForBy (all, all.front(), {}, there, beside, true), true);
    };

    CHECK (look ({ lights, keys }, { { "Lights", "24-0" }, { "Keys", "28-0" } }) == "Lights 24-0");
    CHECK (look ({ lights, keys }, otherWayRound) == "Lights 28-0");
    CHECK (look ({ lights, keys }, { { "Keys", "24-0" } }) == "");

    //  Its own out, its place taken by the keyboard, and another port's of its make here: neither.
    const auto more = wish ("PORTTHR3", "Lights", "32-0");
    CHECK (look ({ lights, more }, { { "Keys", "24-0" }, { "Lights", "32-0" } }) == "");

    //  A port open on a device whose place another has taken is let go of.
    CHECK (PortBinder::portsToRetry ({ lights }, { { "PORTONE1", true } }, {}, { { "Keys", "24-0" } }, {}, true)
             == std::vector<std::string> { "PORTONE1" });
    CHECK (PortBinder::portsToRetry ({ lights }, { { "PORTONE1", true } }, {}, { { "Lights", "24-0" } }, {}, true).empty());
}

TEST_CASE ("midi: the show declares a port and the machine says which cable it is")
{
    doc::ShowDocument document;

    const auto made = document.createPort ("Lights");
    REQUIRE (made.ok);

    const auto base = "/godot/port/" + made.id + "/";

    /*  THE NAME IS THE SHOW'S AND TRAVELS; the identifier is this machine's
        and does not dirty the show, which is what `persist=state` buys. */
    REQUIRE (document.setAttribute (base + "outputDevice", "MIDIMATE II").ok);

    const auto before = document.showRevision();
    REQUIRE (document.setAttribute (base + "outputDeviceId", "usb-1").ok);

    CHECK (document.showRevision() == before);
    CHECK (document.getAttribute (base + "outputDeviceId") == std::string ("usb-1"));

    /*  AND A LOCKED SHOW STILL LETS THE ENGINE WRITE IT DOWN, which is what
        makes the write-back work during a performance: the lock refuses what
        somebody DECIDES, and where the cable is is not that. */
    REQUIRE (document.setAttribute ("/godot/document/locked", "true").ok);

    CHECK (document.setAttribute (base + "outputDeviceId", "usb-2").ok);
    CHECK_FALSE (document.setAttribute (base + "outputDevice", "Another desk").ok);
}

//==============================================================================
TEST_CASE ("midi cue: firing one puts its bytes on the port the show named")
{
    /*  Through the whole cue layer: a document, a GO, and what a cable would
        have carried. */
    Engine engine;
    doc::ShowDocument document;
    cue::RunTable runs;
    cue::Focus focus;
    auto runIds = doc::IdRegistry::withSeed (31);
    cue::Runner runner { document, runs, runIds, focus };

    RecordingSink sink;
    runner.setMidiSink (&sink);

    doc::registerDocumentCommands (engine.commands(), document);
    cue::registerCueCommands (engine.commands(), document, focus);
    cue::registerRunCommands (engine.commands(), runs);
    cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

    const auto listId = document.createList ("Show").id;
    const auto cueId = document.createCue (listId, 0, "midi", "House lights").id;

    REQUIRE_FALSE (cueId.empty());

    /*  THE CUE NAMES THE PORT BY IDENTIFIER, the way a route names its bus:
        the name is what a person reads and what `--midi-out` is given, and
        renaming a port must not silence every cue that used it. */
    const auto portId = declarePort (document, "Lights");

    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/port", portId).ok);
    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/type", "programChange").ok);
    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/channel", "3").ok);
    /*  `data1` AND NOT `number` (2026-09-22). This line said `number` until the
        two rows were told apart, and it worked by accident: `cue,number` and
        `midi,number` were one attribute, so writing the cue's place in the
        list also wrote the program. Now they are separate and this writes the
        program, which is what the case is about. */
    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/data1", "12").ok);

    REQUIRE (engine.submit (origin::cli, "cue.fire", { osc::Value::string (cueId) }));
    engine.processTick (0);

    REQUIRE (sink.sent.size() == 1u);
    CHECK (sink.sent.front().port == portId);
    CHECK (sink.sent.front().bytes == midi::Bytes { 0xc2, 0x0c });

    /*  AND ITS RUN IS A MIDI RUN, so a client watching /godot/run sees which
        kind of thing is happening rather than a cue of no sort at all. */
    REQUIRE (runs.all().size() == 1u);
    CHECK (runs.all().front().kind == "midi");
}

TEST_CASE ("midi cue: a port nothing was bound to fails the run and not the load")
{
    /*  §4.10 again: which cable "Lights" is on is a fact about the building, so
        a show travels to a rig that has not been patched yet and still opens.
        What fails is the cue, at the moment it is fired, saying `no-port`. */
    Engine engine;
    doc::ShowDocument document;
    cue::RunTable runs;
    cue::Focus focus;
    auto runIds = doc::IdRegistry::withSeed (37);
    cue::Runner runner { document, runs, runIds, focus };

    RecordingSink sink;
    runner.setMidiSink (&sink);

    doc::registerDocumentCommands (engine.commands(), document);
    cue::registerCueCommands (engine.commands(), document, focus);
    cue::registerRunCommands (engine.commands(), runs);
    cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

    const auto listId = document.createList ("Show").id;
    const auto cueId = document.createCue (listId, 0, "midi", "House lights").id;

    const auto declared = declarePort (document, "Lights");
    const auto bound = declarePort (document, "The desk");

    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/port", declared).ok);

    /*  Bound to the OTHER port, so the cue's own is declared and unpatched -
        which is a rig that has not been patched yet rather than a broken show. */
    sink.bound = bound;

    REQUIRE (engine.submit (origin::cli, "cue.fire", { osc::Value::string (cueId) }));
    engine.processTick (0);

    /*  The document loaded and the cue was fired: it is the RUN that failed. */
    CHECK (document.validate().empty());
    CHECK (sink.sent.empty());

    /*  THE FAILURE IS REPORTED FROM THE TICK HOOK, like every other report,
        because a handler that submitted one would produce it twice on replay.
        So the hook has to run for the run to hear about it. */
    runner.beforeTick (engine, 1);
    engine.processTick (1);

    REQUIRE (runs.all().size() == 1u);
    CHECK (runs.all().front().error == cue::runError::noPort);
    CHECK (runs.all().front().state == cue::runState::failed);
}

TEST_CASE ("midi cue: a port switched off sends nothing, and its run ends saying not-sent")
{
    /*  THE PROMISE THE PORT'S ROW HAS MADE ALL ALONG (2026-10-01, J3, namespace
        draft §23.7): "Off, the cue still runs and finishes carrying the warning
        not-sent, exactly as a network device's tx does". A network device kept
        it; a MIDI port did not, and a cue on a bound port switched off went out
        on the cable. Doh! asks whether a MIDI cue reached a synth, and a port
        that sends whatever its switch says would answer that wrongly. */
    Engine engine;
    doc::ShowDocument document;
    cue::RunTable runs;
    cue::Focus focus;
    auto runIds = doc::IdRegistry::withSeed (41);
    cue::Runner runner { document, runs, runIds, focus };

    RecordingSink sink;
    runner.setMidiSink (&sink);

    doc::registerDocumentCommands (engine.commands(), document);
    cue::registerCueCommands (engine.commands(), document, focus);
    cue::registerRunCommands (engine.commands(), runs);
    cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

    const auto listId = document.createList ("Show").id;
    const auto cueId = document.createCue (listId, 0, "midi", "House lights").id;
    const auto portId = declarePort (document, "Lights");

    REQUIRE_FALSE (cueId.empty());
    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/port", portId).ok);
    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/type", "programChange").ok);
    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/data1", "12").ok);

    const auto fireAndSettle = [&]
    {
        REQUIRE (engine.submit (origin::cli, "cue.fire", { osc::Value::string (cueId) }));
        engine.processTick (0);

        runner.beforeTick (engine, 1);
        engine.processTick (1);

        REQUIRE (runs.all().size() == 1u);
        return runs.all().front();
    };

    SUBCASE ("off: nothing reaches the cable, and the run ends done carrying not-sent")
    {
        REQUIRE (document.setAttribute ("/godot/port/" + portId + "/tx", "false").ok);

        const auto run = fireAndSettle();

        CHECK (sink.sent.empty());
        CHECK (run.state == cue::runState::done);
        CHECK (run.warning == cue::runWarning::notSent);
        CHECK (run.error.empty());
    }

    SUBCASE ("on, said: one message, and no warning")
    {
        REQUIRE (document.setAttribute ("/godot/port/" + portId + "/tx", "true").ok);

        const auto run = fireAndSettle();

        CHECK (sink.sent.size() == 1u);
        CHECK (run.state == cue::runState::done);
        CHECK (run.warning.empty());
    }

    SUBCASE ("on, unsaid - the row's default: one message, and no warning")
    {
        const auto run = fireAndSettle();

        CHECK (sink.sent.size() == 1u);
        CHECK (run.state == cue::runState::done);
        CHECK (run.warning.empty());
    }

    SUBCASE ("a message that cannot be built still fails bad-message on a port switched off")
    {
        /*  As a network cue's failed write comes before its `tx` test: what
            is wrong with the cue is said whatever the switch says. */
        REQUIRE (document.setAttribute ("/godot/port/" + portId + "/tx", "false").ok);
        REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/type", "sysex").ok);

        const auto run = fireAndSettle();

        CHECK (sink.sent.empty());
        CHECK (run.state == cue::runState::failed);
        CHECK (run.error == cue::runError::badMessage);
    }
}

TEST_CASE ("midi cue: a show that asks to be verified is refused when it is read")
{
    /*  There is no read-back on a MIDI cable, so nothing would ever answer and
        the cue would wait for its timeout and fail - every time, at half past
        seven. Refused at load, like an OSC trigger listening inside /godot and
        a start offset beside a range. */
    doc::ShowDocument document;

    const auto listId = document.createList ("Show").id;
    const auto cueId = document.createCue (listId, 0, "midi", "House lights").id;

    CHECK (document.validate().empty());

    /*  The row's own enum refuses it, which is the first net. */
    CHECK_FALSE (document.setAttribute ("/godot/cue/" + cueId + "/wait", "verified").ok);

    /*  And a hand-edited file gets the second one. */
    auto cue = document.findById (cueId);
    cue.setProperty (juce::Identifier ("wait"), "verified", nullptr);

    const auto problems = document.validate();

    /*  TWO COMPLAINTS AND NOT ONE, which is right: the row's enum does not
        carry `verified` either, so the general check and the specific one both
        answer. The specific one is what a person can act on. */
    REQUIRE_FALSE (problems.empty());

    const auto said = std::any_of (problems.begin(), problems.end(),
                                   [] (const std::string& problem)
                                   {
                                       return problem.find ("no read-back") != std::string::npos;
                                   });

    INFO ("problems: " << problems.size());
    CHECK (said);
}

TEST_CASE ("midi cue: the show declares its ports and the document says nothing about devices")
{
    /*  A <Port> holds a name somebody chose and nothing else. Which cable it is
        is --midi-out's answer, and the two are separate for the reason a bus is
        separate from a hardware channel: a show moved to another rig re-points
        the ports rather than every cue. */
    doc::ShowDocument document;

    auto ports = document.root().getChildWithName ("MidiPorts");

    if (! ports.isValid())
    {
        ports = juce::ValueTree { "MidiPorts" };
        document.root().appendChild (ports, nullptr);
    }

    juce::ValueTree port { "Port" };
    port.setProperty (juce::Identifier ("id"), "PRT00001", nullptr);
    port.setProperty (juce::Identifier ("name"), "Lights", nullptr);
    ports.appendChild (port, nullptr);

    CHECK (document.validate().empty());
    CHECK (doc::ShowDocument::ownerForElement ("Port") == "port");

    /*  And a Port has a name and nothing that could name a device. */
    const auto& schema = doc::Schema::instance();

    REQUIRE (schema.element ("Port") != nullptr);
    CHECK (schema.attribute ("Port", "name") != nullptr);
    CHECK (schema.attribute ("Port", "device") == nullptr);
}

//==============================================================================
TEST_CASE ("midi: a surface's port is the surface's, and every other port still reaches the triggers")
{
    /*  PHASE 6'S SEAM, and the test door beside it. A control surface's port
        is offered to a consumer - the bridge - before any trigger sees it, so a
        D700 moving a fader never fires a cue that listens for pitch bend; and
        `inject` puts a message on the same road an arriving one takes, which is
        what lets a surface be tested with no hardware in the room. */
    doc::ShowDocument document;
    const auto listId = document.createList ("Main").id;
    const auto cueId = document.createCue (listId, 0, "memo", "Doors").id;

    const auto keys = document.createPort ("Keys").id;
    const auto desk = document.createPort ("Desk").id;

    const auto trigger = document.createTrigger (cueId, "midi").id;
    REQUIRE (document.setAttribute ("/godot/trigger/" + trigger + "/type", "noteOn").ok);
    REQUIRE (document.setAttribute ("/godot/trigger/" + trigger + "/number", "60").ok);

    Engine engine;
    midi::MidiInputs inputs;
    inputs.sendTo (engine);
    inputs.publishTriggers (cue::TriggerIndex::build (document));

    std::vector<std::string> taken;

    inputs.setConsumer ([&taken, &desk] (const std::string& portId, const midi::Bytes&)
                        {
                            if (portId != desk)
                                return false;

                            taken.push_back (portId);
                            return true;
                        });

    const midi::Bytes noteOn { 0x90, 60, 100 };

    /*  THE DESK'S NOTE IS THE DESK'S: taken, and no trigger fires. */
    inputs.inject (desk, noteOn);
    CHECK (taken.size() == 1u);

    auto result = engine.processTick (1);
    CHECK (result.applied + result.rejected + result.dropped == 0u);

    /*  THE KEYS' NOTE IS A TRIGGER'S, as it always was. `trigger.fire` is not
        registered on this engine, so it arrives and is refused - which is
        enough to say it was sent. */
    inputs.inject (keys, noteOn);
    CHECK (taken.size() == 1u);

    result = engine.processTick (2);
    CHECK (result.applied + result.rejected + result.dropped == 1u);

    /*  AND WITH NO CONSUMER, every port is the triggers'. */
    inputs.setConsumer ({});
    inputs.inject (desk, noteOn);

    result = engine.processTick (3);
    CHECK (result.applied + result.rejected + result.dropped == 1u);
}

//==============================================================================
#include <wfg/engine/midi/MidiSender.h>
#include <wfg/engine/midi/PortBinder.h>

TEST_CASE ("midi: a port changed while the show runs is put on its device then, not at the next start")
{
    /*  Found by the author on 2026-09-25, with the D700 on the desk: two ports
        added in the MIDI tab, both set to the D700, read "unbound" for the rest
        of the session - with no sentence, because nothing had been tried. The
        binding runs again for what the show changed, and only for that.

        NO HARDWARE: every device named here is one no machine has, so what is
        checked is which ports are tried again and what each one says - the
        sentence a real device would have replaced. */
    midi::MidiInputs inputs;
    midi::MidiSender outputs;
    midi::PortBinder binder { inputs, outputs };

    const auto wish = [] (std::string id, std::string label, std::string device)
    {
        midi::PortWish made;
        made.id = std::move (id);
        made.label = std::move (label);
        made.inputDevice = device;
        made.outputDevice = std::move (device);
        return made;
    };

    std::vector<midi::PortWish> show { wish ("PORT0001", "Desk", "no such desk, surely") };

    const auto atStart = binder.bindAll (show);
    REQUIRE (atStart.size() == 1u);
    CHECK_FALSE (atStart.front().binding.bound);
    CHECK (atStart.front().binding.problem.find ("no such desk, surely") != std::string::npos);

    //  The same show again: nothing to do, and nothing asked of the message thread.
    CHECK_FALSE (binder.want (show));
    CHECK (binder.take().empty());

    /*  THE IDENTIFIER OF WHAT A PORT IS ON, WRITTEN DOWN SINCE IT WAS CHOSEN (audit
        2027-01-02, C33), is the wish it was, and its device stays open. Another
        name, another identifier, or one taken away, is another. */
    {
        auto chosen = wish ("PORT0009", "Synth", "X"), written = chosen;
        written.inputDeviceId = "id-1";
        CHECK (midi::PortBinder::sameSide (chosen, written, false, "id-1"));
        CHECK (midi::PortBinder::sameSide (written, written, false, "id-1"));
        CHECK_FALSE (midi::PortBinder::sameSide (chosen, written, false, "id-2"));
        CHECK_FALSE (midi::PortBinder::sameSide (written, chosen, false, "id-1"));
        CHECK (midi::PortBinder::sameSide (chosen, written, true, ""));

        auto other = written;
        other.inputDevice = "X-2";
        CHECK_FALSE (midi::PortBinder::sameSide (written, other, false, "id-1"));
    }

    CHECK (atStart.front().inputFor == "no such desk, surely");

    SUBCASE ("a look at the devices says what each was looked for by, as a start does")
    {
        binder.rescan();

        const auto found = binder.take();
        REQUIRE (found.size() == 1u);
        CHECK (found.front().inputFor == "no such desk, surely");
        CHECK (found.front().outputFor == show.front().outputDevice);
    }

    SUBCASE ("a port added is tried, and the one already there is left alone")
    {
        show.push_back (wish ("PORT0002", "Surface", "no such surface, surely"));
        REQUIRE (binder.want (show));
        CHECK (binder.take().empty());      // nothing until the message thread has done it

        binder.rebind();

        const auto done = binder.take();
        REQUIRE (done.size() == 1u);
        CHECK (done.front().id == "PORT0002");
        CHECK_FALSE (done.front().gone);
        CHECK_FALSE (done.front().binding.bound);
        CHECK (done.front().binding.problem.find ("no such surface, surely") != std::string::npos);

        CHECK (binder.take().empty());      // taken once
    }

    SUBCASE ("a port put on another device is tried on that one")
    {
        show.front().outputDevice = "another desk, surely";
        REQUIRE (binder.want (show));
        binder.rebind();

        const auto done = binder.take();
        REQUIRE (done.size() == 1u);
        CHECK (done.front().id == "PORT0001");
        CHECK (done.front().binding.problem.find ("another desk, surely") != std::string::npos);
    }

    SUBCASE ("a port only renamed keeps what it had")
    {
        show.front().label = "Lighting desk";
        REQUIRE (binder.want (show));
        binder.rebind();
        CHECK (binder.take().empty());
    }

    SUBCASE ("a port that is on nothing is tried again when its device is picked again, though it is the one it had (second reading 2026-12-28)")
    {
        Engine engine;
        engine.log().openInMemory ({});
        doc::ShowDocument document;
        doc::registerDocumentCommands (engine.commands(), document);
        midi::hearPicks (engine.commands(), binder);

        const auto id = document.createPort ("Desk").id;
        show = { wish (id, "Desk", "no such desk, surely") };
        REQUIRE (binder.want (show));
        binder.rebind();
        REQUIRE (binder.take().size() == 2u);       // the new one, and the old one gone
        CHECK_FALSE (binder.want (show));

        //  Its name says nothing of its device.
        std::int64_t tick = 0;
        engine.submit ("cli", "node.set", { osc::Value::string ("/godot/port/" + id + "/name"), osc::Value::string ("Lights") });
        engine.processTick (tick++);
        CHECK_FALSE (binder.want (show));

        engine.submit ("cli", "node.set", { osc::Value::string ("/godot/port/" + id + "/outputDevice"), osc::Value::string ("no such desk, surely") });
        engine.processTick (tick++);
        REQUIRE (binder.want (show));
        CHECK_FALSE (binder.want (show));           // once

        binder.rebind();
        const auto done = binder.take();
        REQUIRE (done.size() == 1u);
        CHECK (done.front().id == id);
        CHECK_FALSE (done.front().binding.bound);
    }

    SUBCASE ("a port the show no longer declares is forgotten")
    {
        show.clear();
        REQUIRE (binder.want (show));
        binder.rebind();

        const auto done = binder.take();
        REQUIRE (done.size() == 1u);
        CHECK (done.front().id == "PORT0001");
        CHECK (done.front().gone);
    }

    SUBCASE ("two edits before the message thread gets there are one rebinding, of the last")
    {
        show.front().outputDevice = "first try";
        REQUIRE (binder.want (show));
        show.front().outputDevice = "second try";
        REQUIRE (binder.want (show));

        binder.rebind();
        binder.rebind();                    // the second has nothing left to do

        const auto done = binder.take();
        REQUIRE (done.size() == 1u);
        CHECK (done.front().binding.problem.find ("second try") != std::string::npos);
    }
}

//==============================================================================
/*  DOH! AND MIDI (PRD §3.32, namespace draft §24; the author, 2026-10-01).

    Two things the show says about a port, read from the document: whether it
    PLAYS SOUND - a synth, not a desk - which makes a scene that sent to it
    heard, and so paused rather than handed back; and its Doh! setting, which
    leaves what reached it to its operator unless it says take back. Each case
    failed before D1: `go.doh` was an unknown command, and neither row existed. */
namespace
{
    struct MidiDohRig
    {
        MidiDohRig()
        {
            engine.log().openInMemory ({});
            runner.setMidiSink (&sink);

            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerRunCommands (engine.commands(), runs);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

            listId = document.createList ("Show").id;
            port = declarePort (document, "Keys");
            REQUIRE (document.setAttribute ("/godot/list/goDebounce", "0").ok);
        }

        std::string midiCue (const std::string& parent, int index)
        {
            const auto id = document.createCue (parent, index, "midi", "Note").id;
            REQUIRE (document.setAttribute ("/godot/cue/" + id + "/port", port).ok);
            REQUIRE (document.setAttribute ("/godot/cue/" + id + "/type", "programChange").ok);
            REQUIRE (document.setAttribute ("/godot/cue/" + id + "/data1", "5").ok);
            return id;
        }

        void tickOnce()
        {
            runner.beforeTick (engine, tick);
            engine.processTick (tick++);
        }

        Engine::TickResult press (const char* command)
        {
            engine.submit ("cli", command, {});
            runner.beforeTick (engine, tick);
            return engine.processTick (tick++);
        }

        void park (const std::string& cueId)
        {
            REQUIRE (document.setAttribute (cue::standbyAddressOf (listId), cueId).ok);
            tickOnce();
        }

        std::size_t revocations()
        {
            const auto parsed = LogFile::parse (engine.log().contents());
            return static_cast<std::size_t> (std::count_if (parsed.records.begin(), parsed.records.end(),
                                                            [] (const auto& record) { return record.command == "run.revoke"; }));
        }

        const cue::Run* newestRunOf (const std::string& cueId) const
        {
            const cue::Run* out = nullptr;

            for (const auto& run : runs.all())
                if (run.cue == cueId)
                    out = &run;

            return out;
        }

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds = doc::IdRegistry::withSeed (43);
        cue::Runner runner { document, runs, runIds, focus };
        RecordingSink sink;

        std::string listId, port;
        std::int64_t tick = 0;
    };
}

TEST_CASE ("midi: a rescan tries a port with no device again and leaves a bound one alone (§64)")
{
    /*  The author, 2026-10-15: "Can the screen detection, MIDI detection,
        Audio device detection happen in the Show Settings panel when clicking
        on the drop down menu again and not just when the program starts?" A
        rescan lists the devices again and tries again what that could change:
        a port with no device, and a bound port whose device has gone. A bound
        port whose device is there is never closed - not even when a second
        device of the same name has been plugged in beside it. */
    using midi::Device;
    using midi::PortBinder;
    using midi::PortWish;
    using Ids = std::vector<std::string>;

    const auto wish = [] (std::string id, std::string in, std::string out, std::string outId = {})
    {
        PortWish made;
        made.id = std::move (id);
        made.label = made.id;
        made.inputDevice = std::move (in);
        made.outputDevice = std::move (out);
        made.outputDeviceId = std::move (outId);
        return made;
    };

    const std::vector<PortWish> show {
        wish ("PORTNONE", "", ""),                             // names nothing: never tried
        wish ("PORTWAIT", "", "D700"),                         // unbound, names a device: tried
        wish ("PORTHERE", "Keys", "Keys"),                     // bound, both there by name: left
        wish ("PORTIDED", "", "Desk", "usb#7"),                // bound, there by identifier only: left
        wish ("PORTGONE", "", "Synth"),                        // bound, its device gone: tried
        wish ("PORTHALF", "Pads", "Pads"),                     // bound, its input gone: tried
    };

    const std::map<std::string, bool> bound {
        { "PORTNONE", false }, { "PORTWAIT", false }, { "PORTHERE", true },
        { "PORTIDED", true }, { "PORTGONE", true }, { "PORTHALF", true },
    };

   #if defined (__linux__)
    const std::string desk = "Desk";            // an identifier is a place there: the name has to agree
   #else
    const std::string desk = "Desk renamed";
   #endif

    const std::vector<Device> ins { { "Keys", "in#1" } };
    const std::vector<Device> outs { { "Keys", "out#1" }, { "Keys", "out#2" }, { desk, "usb#7" },
                                     { "Pads", "out#3" } };

    CHECK (PortBinder::portsToRetry (show, bound, ins, outs) == Ids { "PORTWAIT", "PORTGONE", "PORTHALF" });

    //  A port never heard of counts as not bound: tried.
    CHECK (PortBinder::portsToRetry ({ wish ("PORTNEW1", "", "D700") }, {}, ins, outs) == Ids { "PORTNEW1" });

    /*  WHICH SIDE IS TRIED (proofread 2026-12-02). A port naming both keeps
        the side it holds on a device that is there, whichever side that is:
        `bound` is the output's word, so with the output unplugged the input
        was kept at the first rescan only and closed and reopened at every one
        after. Arguments: names input, names output, input open, output bound,
        input there, output there. */
    using Sides = PortBinder::RetrySides;
    CHECK (PortBinder::sidesToRetry (true, true, true, true, false, true) == Sides::input);     // input unplugged
    CHECK (PortBinder::sidesToRetry (true, true, true, true, true, false) == Sides::output);    // output unplugged
    CHECK (PortBinder::sidesToRetry (true, true, true, false, true, false) == Sides::output);   // ... and at the next rescan
    CHECK (PortBinder::sidesToRetry (true, true, false, true, false, true) == Sides::input);    // the same for the input
    CHECK (PortBinder::sidesToRetry (true, true, false, true, true, true) == Sides::input);     // the input is back: it alone
    CHECK (PortBinder::sidesToRetry (true, true, true, false, true, true) == Sides::output);    // the output is back: it alone
    CHECK (PortBinder::sidesToRetry (true, true, false, false, true, true) == Sides::both);     // holds neither
    CHECK (PortBinder::sidesToRetry (true, true, true, true, false, false) == Sides::both);     // both gone
    CHECK (PortBinder::sidesToRetry (true, false, true, false, true, false) == Sides::both);    // one side by design
    CHECK (PortBinder::sidesToRetry (false, true, false, true, false, true) == Sides::both);

    //  A bound port whose input came back is tried - for that input; one whose input is open is left.
    const std::vector<Device> padsBack { { "Keys", "in#1" }, { "Pads", "in#2" } };
    CHECK (PortBinder::portsToRetry (show, bound, padsBack, outs, { { "PORTHALF", false }, { "PORTHERE", true } })
             == Ids { "PORTWAIT", "PORTGONE", "PORTHALF" });
    CHECK (PortBinder::portsToRetry (show, bound, padsBack, outs, { { "PORTHALF", true }, { "PORTHERE", true } })
             == Ids { "PORTWAIT", "PORTGONE" });
    CHECK (PortBinder::portsToRetry (show, bound, padsBack, outs) == Ids { "PORTWAIT", "PORTGONE" });

    /*  TWO INTERFACES OF ONE NAME, each bound by its identifier (audit
        2026-12-26, B48): the one unplugged is tried again though its twin is
        there, and the twin is left alone; one name and one device, moved to
        another socket, is found by the name as ever. */
    {
        const std::vector<PortWish> twins { wish ("PORTONE1", "", "Desk", "usb#1"), wish ("PORTTWO2", "", "Desk", "usb#2") };
        const std::map<std::string, bool> both { { "PORTONE1", true }, { "PORTTWO2", true } };
        CHECK (PortBinder::portsToRetry (twins, both, {}, { { "Desk", "usb#1" }, { "Desk", "usb#2" } }).empty());
        CHECK (PortBinder::portsToRetry (twins, both, {}, { { "Desk", "usb#2" } }) == Ids { "PORTONE1" });

        /*  AND WHERE THE TWIN IS ONE THE SHOW DOES NOT USE (audit 2026-12-27,
            process-3): its handle is dead all the same, and it is let go of -
            to be looked for by its name where the interface has moved. */
        CHECK (PortBinder::portsToRetry ({ twins.front() }, both, {}, { { "Desk", "usb#9" } }) == Ids { "PORTONE1" });
        CHECK (PortBinder::portsToRetry ({ twins.front() }, both, {}, { { "Desk", "usb#1" }, { "Desk", "usb#9" } }).empty());

        //  WHAT EACH IS LOOKED FOR BY, at a start, an edit and a rescan alike (process-2).
        const PortBinder::Beside none;
        const auto names = [&] (const std::vector<PortWish>& all, const std::vector<Device>& there, const PortBinder::Beside& beside)
        { return PortBinder::lookedForBy (all, all.front(), {}, there, beside).outputDevice; };

        CHECK (names (twins, { { "Desk", "usb#1" }, { "Desk", "usb#2" } }, none) == "Desk");
        CHECK (names (twins, { { "Desk", "usb#2" } }, none) == "");                  // the other port's
        CHECK (names (twins, { { "Desk", "usb#9" } }, none) == "Desk");             // moved to another socket
        CHECK (names (twins, {}, none) == "Desk");                                   // away, and said by its name
        CHECK (PortBinder::lookedForBy (twins, twins.front(), {}, { { "Desk", "usb#2" } }, none).outputDeviceId == "usb#1");

        //  A twin that was here beside it is another unit, whether a port uses it or not.
        PortBinder::Beside seen;
        seen.outputs["PORTONE1"] = { "usb#9" };
        CHECK (names ({ twins.front() }, { { "Desk", "usb#9" } }, seen) == "");
        CHECK (names ({ twins.front() }, { { "Desk", "usb#5" } }, seen) == "Desk");

        /*  AND WHAT IT SAYS THEN (second reading 2026-12-28): to pick the name
            again, where that puts it on the one that is here; not where another
            port is on that one, and both would play into it. */
        const auto says = [&] (const std::vector<PortWish>& all, const std::vector<Device>& there, const PortBinder::Beside& beside)
        { return PortBinder::lookedForBy (all, all.front(), {}, there, beside).outputWhy; };

        CHECK (says ({ twins.front() }, { { "Desk", "usb#9" } }, seen) == midi::PortTable::anotherIsHere ("Desk"));
        CHECK (says (twins, { { "Desk", "usb#2" } }, none) == midi::PortTable::othersAreHere ("Desk", "PORTTWO2"));
        CHECK (says (twins, {}, none) == "");
        CHECK (says (twins, { { "Desk", "usb#1" }, { "Desk", "usb#2" } }, none) == "");

        seen.outputs["PORTONE1"] = { "usb#8", "usb#9" };
        CHECK (says ({ twins.front() }, { { "Desk", "usb#8" }, { "Desk", "usb#9" } }, seen) == midi::PortTable::othersAreHere ("Desk", {}));
    }

    /*  AND AS EACH SYSTEM LISTS THEM (proofread 2026-12-28, C1): two of a make are
        "Desk" and "Desk-2" on Windows, numbered at each look, and the one left is
        "Desk" whichever it is - so a port whose interface was pulled out went
        onto the other one, and stayed. */
    {
       #if defined (_WIN32)
        const std::string second = "Desk-2";
       #else
        const std::string second = "Desk";
       #endif

        const auto own = wish ("PORTONE1", "", "Desk", "usb#1");
        PortBinder::Beside beside;

        //  The unit it is put on, "" for none.
        const auto look = [&] (const std::vector<Device>& there)
        {
            PortBinder::noteBeside ({ own }, {}, there, beside);
            const auto wanted = PortBinder::lookedForBy ({ own }, own, {}, there, beside);
            std::string why;
            const auto* found = midi::PortTable::match (there, wanted.outputDevice, wanted.outputDeviceId, why);
            return found != nullptr ? found->identifier : std::string {};
        };

        CHECK (look ({ { "Desk", "usb#1" }, { second, "usb#2" }, { "Keys", "usb#3" } }) == "usb#1");
        CHECK (look ({ { "Desk", "usb#2" }, { "Keys", "usb#3" } }) == "");              // its own is out
        CHECK (look ({ { "Desk", "usb#1" }, { second, "usb#2" } }) == "usb#1");         // and back

        //  In another socket, listed after the other or before it: its own all the same.
        CHECK (look ({ { "Desk", "usb#2" }, { second, "usb#7" } }) == "usb#7");
        CHECK (look ({ { "Desk", "usb#7" }, { second, "usb#2" } }) == "usb#7");

        //  Two nobody knows: neither is guessed at.
        CHECK (look ({ { "Desk", "usb#2" }, { second, "usb#7" }, { second == "Desk" ? second : "Desk-3", "usb#8" } }) == "");

       #if ! defined (__linux__)
        //  The other out for a while, then its own, and only the other back.
        CHECK (look ({ { "Desk", "usb#1" } }) == "usb#1");
        CHECK (look ({ { "Desk", "usb#2" } }) == "");
       #endif

        //  Not one of a make: a name that ends in a number of its own.
        const auto port = wish ("PORTONE1", "", "Port-1", "usb#1");
        PortBinder::Beside none;
        PortBinder::noteBeside ({ port }, {}, { { "Port-1", "usb#1" } }, none);
        CHECK (PortBinder::lookedForBy ({ port }, port, {}, { { "Port-2", "usb#2" } }, none).outputDeviceId == "usb#1");
    }

    /*  TWO PORTS LOOKED FOR IN ONE PASS, both identifiers of another day and one
        of the two units on (proofread 2026-12-28, 05-network 6): it is the
        first port's, and the second has the other when that is on. Both opened
        the one, and both wrote it down. */
    {
        const std::vector<PortWish> twins { wish ("PORTONE1", "", "Desk", "usb#1"), wish ("PORTTWO2", "", "Desk", "usb#2") };

        //  The unit each came to be on, "" for none; what it is on is what it asks for at the next.
        const auto pass = [] (std::vector<PortWish>& ports, const std::vector<Device>& there)
        {
            PortBinder::Beside beside;
            PortBinder::noteBeside (ports, {}, there, beside);
            const auto opening = ports;

            const auto results = PortBinder::openInTurn (ports, opening, {}, there, beside, [&there] (const midi::LookedFor& lookedFor)
            {
                midi::PortBound out;
                out.id = lookedFor.id;
                std::string why;

                if (const auto* found = midi::PortTable::match (there, lookedFor.outputDevice, lookedFor.outputDeviceId, why); found != nullptr)
                    out.outputMatched = found->identifier;

                return out;
            });

            Ids units;

            for (const auto& result : results)
                units.push_back (result.outputMatched);

            return units;
        };

        auto ports = twins;
        CHECK (pass (ports, { { "Desk", "usb#8" } }) == Ids { "usb#8", "" });

       #if defined (_WIN32)
        const std::string second = "Desk-2";
       #else
        const std::string second = "Desk";
       #endif

        CHECK (pass (ports, { { "Desk", "usb#8" }, { second, "usb#9" } }) == Ids { "usb#8", "usb#9" });

        //  Two ports the show has put on one device go to its new socket together.
        ports = { wish ("PORTONE1", "", "Desk", "usb#1"), wish ("PORTTWO2", "", "Desk", "usb#1") };
        CHECK (pass (ports, { { "Desk", "usb#8" } }) == Ids { "usb#8", "usb#8" });

        /*  And with one of them picked again since, its identifier not written down
            yet, in whichever row (second reading, 2026-12-28): the other was told
            that the device was the first one's, for good. */
        ports = { wish ("PORTONE1", "", "Desk", ""), wish ("PORTTWO2", "", "Desk", "usb#1") };
        CHECK (pass (ports, { { "Desk", "usb#8" } }) == Ids { "usb#8", "usb#8" });
        ports = { wish ("PORTONE1", "", "Desk", "usb#1"), wish ("PORTTWO2", "", "Desk", "") };
        CHECK (pass (ports, { { "Desk", "usb#8" } }) == Ids { "usb#8", "usb#8" });
    }

    /*  AND THE LOOK ITSELF, WITH NO HARDWARE: a port whose device no machine
        has is tried again and says why again; the lists the look found are
        handed over once. */
    midi::MidiInputs inputs;
    midi::MidiSender outputs;
    PortBinder binder { inputs, outputs };

    const auto atStart = binder.bindAll ({ wish ("PORT0001", "", "no such desk, surely") });
    REQUIRE (atStart.size() == 1u);
    CHECK_FALSE (atStart.front().binding.bound);

    CHECK_FALSE (binder.takeDevices().has_value());     // nothing until the message thread has looked

    binder.rescan();

    const auto tried = binder.take();
    REQUIRE (tried.size() == 1u);
    CHECK (tried.front().id == "PORT0001");
    CHECK_FALSE (tried.front().binding.bound);
    CHECK (tried.front().binding.problem.find ("no such desk, surely") != std::string::npos);

    /*  AND WITH THE IDENTIFIER WRITTEN DOWN FROM AN EARLIER START, as every port
        that once found its device has (audit 2026-12-27, process-1): it said
        nothing at all, and dropped off the list of problems. */
    {
        midi::MidiInputs keyInputs;
        midi::MidiSender keyOutputs;
        PortBinder keys { keyInputs, keyOutputs };
        auto known = wish ("PORT0003", "no such keys, surely", "no such desk, surely", "usb#gone");
        known.inputDeviceId = "usb#away";
        REQUIRE (keys.bindAll ({ known }).size() == 1u);
        keys.rescan();
        const auto again = keys.take();
        REQUIRE (again.size() == 1u);
        CHECK_FALSE (again.front().binding.bound);
        CHECK (again.front().binding.problem.find ("no such keys, surely") != std::string::npos);
        CHECK (again.front().binding.problem.find ("no such desk, surely") != std::string::npos);
    }

    CHECK (binder.takeDevices().has_value());
    CHECK_FALSE (binder.takeDevices().has_value());     // taken once
    CHECK (binder.take().empty());

    /*  AND THE SYSTEM SAYING ITS DEVICES CHANGED (audit 2026-12-24, A40;
        namespace draft §186, BWJ): a look only when the lists differ from the
        last one's - here they do not, the rescan above having just read them -
        so opening a port, which some systems announce as a change, cannot ask
        for the next try of a port that will not open. */
    binder.devicesChanged();
    CHECK_FALSE (binder.takeDevices().has_value());
    CHECK (binder.take().empty());

    //  A binder nobody has looked through yet looks at the first word of a change.
    midi::MidiInputs freshInputs;
    midi::MidiSender freshOutputs;
    PortBinder fresh { freshInputs, freshOutputs };
    REQUIRE (fresh.bindAll ({ wish ("PORT0002", "", "no such desk, surely") }).size() == 1u);
    fresh.devicesChanged();
    CHECK (fresh.takeDevices().has_value());
    CHECK (fresh.take().size() == 1u);
    fresh.devicesChanged();
    CHECK_FALSE (fresh.takeDevices().has_value());
}

TEST_CASE ("go.doh: a MIDI cue to a port that plays sound makes its scene heard; to any other port it does not")
{
    MidiDohRig rig;

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + scene + "/advance", "auto").ok);
    rig.midiCue (scene, 0);
    const auto wait = rig.document.createCue (scene, 1, "memo", "Hold").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + wait + "/preWait", "10").ok);

    auto heard = false;
    auto txOff = false;

    SUBCASE ("plays sound: heard, so its job ends it, nothing given back")
    {
        heard = true;
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/audible", "true").ok);
    }

    SUBCASE ("plays sound, and the port's own Doh! setting says take back: still heard")
    {
        heard = true;
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/audible", "true").ok);
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);
    }

    SUBCASE ("does not play sound: not heard, so the scene is given back") {}

    SUBCASE ("plays sound but switched off: nothing left the machine, so nothing was heard")
    {
        txOff = true;
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/audible", "true").ok);
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/tx", "false").ok);
    }

    rig.park (scene);
    REQUIRE (rig.press ("go").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    CHECK (rig.sink.sent.size() == (txOff ? 0u : 1u));

    const auto sceneRun = rig.newestRunOf (scene)->id;
    REQUIRE (rig.press ("go.doh").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    /*  (2026-10-02, D2: a scene nobody heard, the block the standby made ready
        and the GO adopted, is handed back exactly - prepared again, nothing
        revoked - where D1 gave it back the way a preparation is given back.) */
    if (heard)
        CHECK (rig.runs.find (sceneRun)->isFinished());
    else
        CHECK (rig.runs.find (sceneRun)->state == cue::runState::preparing);

    CHECK (rig.revocations() == 0u);
}

TEST_CASE ("go.doh: a MIDI port left to its operator gets the cue once in all")
{
    MidiDohRig rig;
    const auto note = rig.midiCue (rig.listId, 0);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    rig.park (note);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    REQUIRE (rig.sink.sent.size() == 1u);

    REQUIRE (rig.press ("go.doh").rejected == 0);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    CHECK (rig.sink.sent.size() == 1u);
    CHECK (rig.newestRunOf (note)->warning == std::string (cue::runWarning::leftToOperator));
}

TEST_CASE ("go.doh: a MIDI port that takes back gets the cue again from the corrected GO")
{
    MidiDohRig rig;
    REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);

    const auto note = rig.midiCue (rig.listId, 0);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    rig.park (note);
    REQUIRE (rig.press ("go").rejected == 0);
    REQUIRE (rig.press ("go.doh").rejected == 0);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();

    CHECK (rig.sink.sent.size() == 2u);
    CHECK (rig.newestRunOf (note)->warning.empty());
}

TEST_CASE ("go.doh: the Doh's own persistent pass sends a port left to its operator nothing; the next step asserts it as ever")
{
    /*  The design's test 47, its persistent-MIDI SUBCASE (namespace draft
        §24.10's tests still owed; D5, 2026-10-03; HN, L39). A persistent MIDI
        cue cannot be asked what it holds, so every step asserts it. The Doh's
        `d` step opens a pass of its own, and that pass skips what a port left
        to its operator would be sent - the operator of that synth or desk was
        left the GO's world - while one that takes back is asserted as ever.
        The corrected GO is a step like any other: it asserts the cue again. A
        net: D1 built the skip. */
    MidiDohRig rig;

    const auto section = rig.document.createPersistent (rig.listId);
    REQUIRE (section.ok);
    rig.midiCue (section.id, 0);

    const auto eleven = rig.document.createCue (rig.listId, 0, "memo", "Eleven").id;
    const auto twelve = rig.document.createCue (rig.listId, 1, "memo", "Twelve").id;
    rig.document.createCue (rig.listId, 2, "memo", "After");

    auto takeBack = false;

    SUBCASE ("left to its operator, the default: not asserted at the Doh") {}

    SUBCASE ("a port that takes back: asserted at the Doh as on every step")
    {
        takeBack = true;
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);
    }

    const auto settle = [&rig]
    {
        for (int n = 0; n < 5; ++n)
            rig.tickOnce();
    };

    rig.park (eleven);
    REQUIRE (rig.press ("go").rejected == 0);               // eleven: a step, the cue asserted
    settle();
    const auto afterEleven = rig.sink.sent.size();
    REQUIRE (afterEleven >= 1u);

    REQUIRE (rig.press ("go").rejected == 0);               // twelve, too soon: asserted again
    settle();
    const auto afterTwelve = rig.sink.sent.size();
    REQUIRE (afterTwelve == afterEleven + 1u);
    REQUIRE (rig.newestRunOf (twelve) != nullptr);

    REQUIRE (rig.press ("go.doh").rejected == 0);
    settle();
    CHECK (rig.sink.sent.size() == afterTwelve + (takeBack ? 1u : 0u));

    REQUIRE (rig.press ("go").rejected == 0);               // twelve, the corrected GO: a step
    settle();
    CHECK (rig.sink.sent.size() == afterTwelve + (takeBack ? 2u : 1u));
}

TEST_CASE ("go.doh: a MIDI cue that found no port sent nothing, so the corrected GO sends it")
{
    MidiDohRig rig;
    const auto note = rig.midiCue (rig.listId, 0);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    //  Bound to nothing of this port's at the early GO: `no-port`.
    rig.sink.bound = "SOMEWHERE";

    rig.park (note);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    REQUIRE (rig.newestRunOf (note)->error == cue::runError::noPort);
    REQUIRE (rig.sink.sent.empty());

    //  The cable plugged back in - the live rebind - before the corrected GO.
    rig.sink.bound = rig.port;

    REQUIRE (rig.press ("go.doh").rejected == 0);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();

    CHECK (rig.sink.sent.size() == 1u);
    CHECK (rig.newestRunOf (note)->warning.empty());
}

TEST_CASE ("go.doh: a scene heard through a synth is carried on - what it sent goes again only where its port takes back")
{
    /*  Doh! D2 (2026-10-02, namespace draft §24.12; the design's test 26, and
        the MIDI half of its test 7). A scene whose only sound so far was a MIDI
        cue to a port that plays sound was heard: paused, and the next GO carries
        it on - the line it was waiting on waits only what was left of its wait.
        What the note sent went to a port left to its operator, so it is not sent
        again; to one that takes back, the corrected GO sends it again, as a
        first GO would. On a port that does not play sound nothing was heard, and
        the scene is handed back exactly - the block the horizon made ready, as
        it was - and the corrected GO runs the note again, sending nothing. */
    MidiDohRig rig;

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + scene + "/advance", "auto").ok);
    const auto note = rig.midiCue (scene, 0);
    const auto hold = rig.document.createCue (scene, 1, "memo", "Hold").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + hold + "/preWait", "10").ok);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    auto heard = true;
    auto takeBack = false;

    SUBCASE ("plays sound, left to its operator: carried on, the note not sent again")
    {
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/audible", "true").ok);
    }

    SUBCASE ("plays sound, and takes back: carried on, the note sent again")
    {
        takeBack = true;
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/audible", "true").ok);
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);
    }

    SUBCASE ("does not play sound: handed back as it was, the note left")
    {
        heard = false;
    }

    rig.park (scene);
    REQUIRE (rig.press ("go").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    REQUIRE (rig.sink.sent.size() == 1u);

    const auto sceneRun = rig.newestRunOf (scene)->id;
    const auto* waiting = rig.newestRunOf (hold);
    REQUIRE (waiting != nullptr);
    REQUIRE (waiting->state == cue::runState::waiting);
    const auto dueBefore = waiting->dueTick;

    const auto dohTick = rig.tick;
    REQUIRE (rig.press ("go.doh").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    if (! heard)
    {
        CHECK (rig.runs.find (sceneRun)->state == cue::runState::preparing);
        CHECK (rig.revocations() == 0u);
    }

    const auto goTick = rig.tick;
    REQUIRE (rig.press ("go").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    CHECK (rig.sink.sent.size() == (takeBack ? 2u : 1u));

    if (heard)
    {
        CHECK (rig.newestRunOf (scene)->id != sceneRun);

        const auto* again = rig.newestRunOf (hold);
        REQUIRE (again != nullptr);
        CHECK (again->state == cue::runState::waiting);
        CHECK (again->dueTick == goTick + (dueBefore - dohTick));
        return;
    }

    //  The same block, adopted again; the note run again, sending nothing.
    CHECK (rig.newestRunOf (scene)->id == sceneRun);
    CHECK (rig.newestRunOf (note)->warning == std::string (cue::runWarning::leftToOperator));
}

//==============================================================================
/*  A DOUBLE ESC AND THE MIDI CABLE (2026-10-02, H4, namespace draft §23.10).

    PRD §4.4's immediate level "drops all actions": a cue's message still in the
    sender's queue is dropped. And the author's rule for what was already played
    (2026-09-30): a note-off for each note Go.dot started and has not ended -
    nothing else, no all-notes-off, and nothing to a synth Go.dot never played.
    The surface bridge's traffic shares the queue and is never dropped. Every
    case failed on the code before H4 but the last, a net: there was no queue to
    ask, no drop, and no note-off anywhere in the engine. */
#include <wfg/engine/midi/SendQueue.h>

namespace
{
    /*  The sending thread, by hand: what `MidiSender::run` does with a message
        whose port has a device - taken, shown to the note record, sent. */
    void leaves (midi::SendQueue& queue, midi::Outgoing item)
    {
        queue.push (std::move (item));

        midi::Outgoing next;
        REQUIRE (queue.pop (next));
        queue.markLeaving (next);
    }

    midi::Outgoing cueMessage (const std::string& port, midi::Bytes bytes, const std::string& run = "RUN00001")
    {
        return { port, std::move (bytes), run, true };
    }

    midi::Outgoing noteOffFor (const std::string& port, std::uint8_t status, std::uint8_t key)
    {
        return { port, { status, key, 0 }, {}, false };
    }

    bool same (const midi::Outgoing& a, const midi::Outgoing& b)
    {
        return a.port == b.port && a.bytes == b.bytes && a.run == b.run && a.cue == b.cue;
    }
}

TEST_CASE ("midi send queue: a double Esc drops the cues' messages and ends every note that left, once")
{
    midi::SendQueue queue;
    const std::string port = "PRT00001";

    SUBCASE ("a note that left is ended, and the cue message still waiting is dropped")
    {
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));
        queue.push (cueMessage (port, { 0xB1, 7, 90 }));
        REQUIRE (queue.notes().sounding() == 1u);

        CHECK (queue.dropQueued() == 1u);

        REQUIRE (queue.waiting().size() == 1u);
        CHECK (same (queue.waiting().front(), noteOffFor (port, 0x81, 60)));

        midi::Outgoing next;
        REQUIRE (queue.pop (next));
        CHECK (queue.empty());
        CHECK (queue.notes().sounding() == 0u);
    }

    SUBCASE ("a note a cue already ended gets nothing more - by a note-off, or a note-on at velocity nought")
    {
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));

        SUBCASE ("note-off") { leaves (queue, cueMessage (port, { 0x81, 60, 0 })); }
        SUBCASE ("note-on at nought") { leaves (queue, cueMessage (port, { 0x91, 60, 0 })); }

        CHECK (queue.notes().sounding() == 0u);
        CHECK (queue.dropQueued() == 0u);
        CHECK (queue.waiting().empty());
    }

    SUBCASE ("a note-on that never left is dropped, and gets no note-off")
    {
        queue.push (cueMessage (port, { 0x91, 60, 100 }));

        CHECK (queue.dropQueued() == 1u);
        CHECK (queue.waiting().empty());
        CHECK (queue.notes().sounding() == 0u);
    }

    SUBCASE ("a cue's own note-off still waiting is dropped, and the record's one goes in its place")
    {
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));
        queue.push (cueMessage (port, { 0x81, 60, 0 }));

        CHECK (queue.dropQueued() == 1u);
        REQUIRE (queue.waiting().size() == 1u);
        CHECK (same (queue.waiting().front(), noteOffFor (port, 0x81, 60)));
    }

    SUBCASE ("a surface's traffic is never dropped, and its note-ons are no note of the show's")
    {
        /*  A D700's LED colour is a note-on (PRD §3.16). */
        leaves (queue, { port, { 0x90, 0x5D, 0x7F }, {}, false });
        queue.push ({ port, { 0x90, 0x5E, 0x7F }, {}, false });

        CHECK (queue.dropQueued() == 0u);
        REQUIRE (queue.waiting().size() == 1u);
        CHECK (queue.waiting().front().bytes == midi::Bytes { 0x90, 0x5E, 0x7F });
        CHECK (queue.notes().sounding() == 0u);
    }

    SUBCASE ("the note-offs go ahead of what is still waiting")
    {
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));
        queue.push ({ port, { 0xF0, 0x7E, 0x7F, 0xF7 }, {}, false });   // a surface's SysEx

        CHECK (queue.dropQueued() == 0u);
        REQUIRE (queue.waiting().size() == 2u);
        CHECK (same (queue.waiting().front(), noteOffFor (port, 0x81, 60)));
    }

    SUBCASE ("a second double Esc before they have gone neither drops nor repeats them")
    {
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));
        leaves (queue, cueMessage (port, { 0x91, 64, 100 }));

        CHECK (queue.dropQueued() == 0u);
        REQUIRE (queue.waiting().size() == 2u);

        CHECK (queue.dropQueued() == 0u);
        REQUIRE (queue.waiting().size() == 2u);
        CHECK (same (queue.waiting()[0], noteOffFor (port, 0x81, 60)));
        CHECK (same (queue.waiting()[1], noteOffFor (port, 0x81, 64)));
    }

    SUBCASE ("one note-off per port, channel and key - however many cues pressed it")
    {
        const std::string other = "PRT00002";

        leaves (queue, cueMessage (port, { 0x91, 60, 100 }, "RUN00001"));
        leaves (queue, cueMessage (port, { 0x91, 60, 80 }, "RUN00002"));     // the same key again
        leaves (queue, cueMessage (port, { 0x92, 60, 100 }));                // channel 3
        leaves (queue, cueMessage (other, { 0x91, 60, 100 }));
        leaves (queue, cueMessage (other, { 0x9F, 60, 100 }));               // channel 16

        CHECK (queue.notes().sounding() == 4u);
        CHECK (queue.notes().runsOf (port, 1, 60) == std::vector<std::string> { "RUN00001", "RUN00002" });

        CHECK (queue.dropQueued() == 0u);
        REQUIRE (queue.waiting().size() == 4u);
        CHECK (same (queue.waiting()[0], noteOffFor (port, 0x81, 60)));
        CHECK (same (queue.waiting()[1], noteOffFor (port, 0x82, 60)));
        CHECK (same (queue.waiting()[2], noteOffFor (other, 0x81, 60)));
        CHECK (same (queue.waiting()[3], noteOffFor (other, 0x8F, 60)));
    }

    SUBCASE ("a cue's All Notes Off or All Sound Off ends that port and channel's notes")
    {
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));
        leaves (queue, cueMessage (port, { 0x91, 64, 100 }));
        leaves (queue, cueMessage (port, { 0x92, 67, 100 }));

        SUBCASE ("All Notes Off") { leaves (queue, cueMessage (port, { 0xB1, 123, 0 })); }
        SUBCASE ("All Sound Off") { leaves (queue, cueMessage (port, { 0xB1, 120, 0 })); }

        CHECK (queue.notes().sounding() == 1u);
        CHECK (queue.dropQueued() == 0u);
        REQUIRE (queue.waiting().size() == 1u);
        CHECK (same (queue.waiting().front(), noteOffFor (port, 0x82, 67)));
    }

    SUBCASE ("a port given another device forgets what the old one was playing")
    {
        const std::string other = "PRT00002";

        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));
        leaves (queue, cueMessage (other, { 0x91, 62, 100 }));

        queue.forgetPort (port);

        CHECK (queue.dropQueued() == 0u);
        REQUIRE (queue.waiting().size() == 1u);
        CHECK (same (queue.waiting().front(), noteOffFor (other, 0x81, 62)));
    }
}

//==============================================================================
/*  A NOTE STILL DOWN WHEN THE SHOW CLOSES (2026-10-02, K4, namespace draft
    §23.15, closing H4's named limit IX). The sending thread's last delivery is
    what is still queued, then one note-off - `0x8n key 0`, as the double Esc's
    - for every key a cue started and nothing ended, the queued messages that
    will leave counted first; nothing to a synth Go.dot never played. With the
    call declared and doing what the close did before - the queue, and nothing
    after it - every subcase with a note left to end failed; those with none
    are guards. */
TEST_CASE ("midi send queue: the show closing ends every note a cue started, once, and nothing else")
{
    midi::SendQueue queue;
    const std::string port = "PRT00001";
    const std::string unbound = "PRT00002";
    const auto everyPort = [] (const std::string&) { return true; };

    SUBCASE ("a held note gets exactly one note-off")
    {
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));

        const auto last = queue.takeAllForClose (everyPort);

        REQUIRE (last.size() == 1u);
        CHECK (same (last.front(), noteOffFor (port, 0x81, 60)));
        CHECK (queue.empty());
        CHECK (queue.notes().sounding() == 0u);
    }

    SUBCASE ("a note a cue ended gets nothing")
    {
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));
        leaves (queue, cueMessage (port, { 0x81, 60, 0 }));

        CHECK (queue.takeAllForClose (everyPort).empty());
    }

    SUBCASE ("a surface's note-on is no note of the show's")
    {
        leaves (queue, { port, { 0x90, 0x5D, 0x7F }, {}, false });

        CHECK (queue.takeAllForClose (everyPort).empty());
    }

    SUBCASE ("a note-on still waiting leaves, and its note-off follows it")
    {
        queue.push (cueMessage (port, { 0x91, 62, 100 }));

        const auto last = queue.takeAllForClose (everyPort);

        REQUIRE (last.size() == 2u);
        CHECK (same (last[0], cueMessage (port, { 0x91, 62, 100 })));
        CHECK (same (last[1], noteOffFor (port, 0x81, 62)));
    }

    SUBCASE ("a cue's own note-off still waiting ends its note: nothing more")
    {
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));
        queue.push (cueMessage (port, { 0x81, 60, 0 }));

        const auto last = queue.takeAllForClose (everyPort);

        REQUIRE (last.size() == 1u);
        CHECK (same (last[0], cueMessage (port, { 0x81, 60, 0 })));
    }

    SUBCASE ("a note-on waiting for a port with no device goes nowhere, and is owed nothing")
    {
        queue.push (cueMessage (unbound, { 0x91, 60, 100 }));

        const auto last = queue.takeAllForClose ([&unbound] (const std::string& p) { return p != unbound; });

        REQUIRE (last.size() == 1u);                        // the sender passes it over
        CHECK (last.front().bytes == midi::Bytes { 0x91, 60, 100 });
    }

    SUBCASE ("one note-off a key, after the cues' messages still waiting")
    {
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }, "RUN00001"));
        leaves (queue, cueMessage (port, { 0x91, 60, 80 }, "RUN00002"));
        leaves (queue, cueMessage (port, { 0x92, 64, 100 }));
        queue.push (cueMessage (port, { 0xB1, 7, 0 }));                  // a cue's blackout

        const auto last = queue.takeAllForClose (everyPort);

        REQUIRE (last.size() == 3u);
        CHECK (same (last[0], cueMessage (port, { 0xB1, 7, 0 })));
        CHECK (same (last[1], noteOffFor (port, 0x81, 60)));
        CHECK (same (last[2], noteOffFor (port, 0x82, 64)));
    }

    SUBCASE ("a surface's traffic still waiting is dropped, so nothing holds the note-offs back")
    {
        /*  The review of K4: a surface's display SysEx can hold the thread for
            as long as JUCE waits for its port, and the surface is closing with
            the show. A cue's message still goes. */
        leaves (queue, cueMessage (port, { 0x91, 60, 100 }));
        queue.push ({ port, { 0xF0, 0x00, 0x00, 0x66, 0x14, 0x12, 0x00, 0x41, 0xF7 }, {}, false });
        queue.push ({ port, { 0x90, 0x5D, 0x7F }, {}, false });

        const auto last = queue.takeAllForClose (everyPort);

        REQUIRE (last.size() == 1u);
        CHECK (same (last[0], noteOffFor (port, 0x81, 60)));
    }
}

//==============================================================================
namespace
{
    /*  A sink built on the real queue, with the sending thread done by hand
        (`drain`), so a case can stop between what was handed over and what
        left. */
    struct QueueingSink final : midi::MidiSink
    {
        std::string send (const std::string& port, const midi::Bytes& bytes) override
        {
            outbox.push ({ port, bytes, {}, false });
            return {};
        }

        std::string sendForRun (const std::string& runId, const std::string& port,
                                const midi::Bytes& bytes) override
        {
            outbox.push ({ port, bytes, runId, true });
            return {};
        }

        std::size_t dropQueued() override
        {
            ++drops;
            return outbox.dropQueued();
        }

        void drain()
        {
            midi::Outgoing next;

            while (outbox.pop (next))
            {
                outbox.markLeaving (next);
                wire.push_back (next);
            }
        }

        /*  The sending thread's last delivery, when the sender stops: what is
            still queued, then the note-offs the show closing owes. */
        void close()
        {
            for (auto& message : outbox.takeAllForClose ([] (const std::string&) { return true; }))
                wire.push_back (std::move (message));
        }

        midi::SendQueue outbox;
        std::vector<midi::Outgoing> wire;
        int drops = 0;
    };

    struct MidiStopRig
    {
        MidiStopRig()
        {
            runner.setMidiSink (&sink);

            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerRunCommands (engine.commands(), runs);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

            listId = document.createList ("Show").id;
            port = declarePort (document, "Synth");
        }

        /*  A MIDI cue on channel 2 of the synth. */
        std::string midiCue (const std::string& parent, int index, const char* type, int data1, int data2)
        {
            const auto id = document.createCue (parent, index, "midi", "Synth").id;
            const auto base = "/godot/cue/" + id + "/";

            REQUIRE (document.setAttribute (base + "port", port).ok);
            REQUIRE (document.setAttribute (base + "type", type).ok);
            REQUIRE (document.setAttribute (base + "channel", "2").ok);
            REQUIRE (document.setAttribute (base + "data1", std::to_string (data1)).ok);
            REQUIRE (document.setAttribute (base + "data2", std::to_string (data2)).ok);
            return id;
        }

        void tickOnce()
        {
            runner.beforeTick (engine, tick);
            engine.processTick (tick++);
        }

        void press (const char* command, std::vector<osc::Value> args = {})
        {
            REQUIRE (engine.submit ("cli", command, std::move (args)));
            tickOnce();
        }

        void fire (const std::string& cueId) { press ("cue.fire", { osc::Value::string (cueId) }); }

        const cue::Run* runOf (const std::string& cueId) const
        {
            for (const auto& run : runs.all())
                if (run.cue == cueId)
                    return &run;

            return nullptr;
        }

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds = doc::IdRegistry::withSeed (47);
        cue::Runner runner { document, runs, runIds, focus };
        QueueingSink sink;

        std::string listId, port;
        std::int64_t tick = 0;
    };
}

TEST_CASE ("midi cue: double Esc sends exactly one note-off for a note a cue started, and Esc sends none")
{
    MidiStopRig rig;
    const auto note = rig.midiCue (rig.listId, 0, "noteOn", 60, 100);
    const auto swell = rig.midiCue (rig.listId, 1, "controlChange", 7, 90);

    rig.fire (note);
    rig.sink.drain();

    REQUIRE (rig.sink.wire.size() == 1u);
    CHECK (rig.sink.wire[0].bytes == midi::Bytes { 0x91, 60, 100 });

    /*  THE RUN RIDES WITH IT: what Doh! will ask the note record for. */
    REQUIRE (rig.runOf (note) != nullptr);
    CHECK (rig.sink.wire[0].run == rig.runOf (note)->id);
    CHECK (rig.sink.wire[0].cue);

    SUBCASE ("double Esc: the waiting message dropped, one note-off for the note")
    {
        rig.fire (swell);                                   // handed over, not yet gone
        REQUIRE (rig.sink.outbox.size() == 1u);

        rig.press ("run.killAll");

        CHECK (rig.sink.drops == 1);
        REQUIRE (rig.sink.outbox.size() == 1u);
        CHECK (rig.sink.outbox.waiting().front().port == rig.port);
        CHECK (rig.sink.outbox.waiting().front().bytes == midi::Bytes { 0x81, 60, 0 });

        rig.sink.drain();

        REQUIRE (rig.sink.wire.size() == 2u);
        CHECK (rig.sink.wire.back().bytes == midi::Bytes { 0x81, 60, 0 });
        CHECK (rig.sink.outbox.notes().sounding() == 0u);

        for (const auto& message : rig.sink.wire)
            CHECK (message.bytes.front() != 0xB1);           // the swell never left
    }

    SUBCASE ("double Esc after the cue's own note-off: nothing more")
    {
        const auto release = rig.midiCue (rig.listId, 2, "noteOff", 60, 0);
        rig.fire (release);
        rig.sink.drain();
        REQUIRE (rig.sink.wire.size() == 2u);

        rig.press ("run.killAll");

        CHECK (rig.sink.drops == 1);
        CHECK (rig.sink.outbox.empty());
        rig.sink.drain();
        CHECK (rig.sink.wire.size() == 2u);
    }

    SUBCASE ("Esc drops nothing and ends no note")
    {
        rig.fire (swell);
        REQUIRE (rig.sink.outbox.size() == 1u);

        rig.press ("run.stopAll");

        CHECK (rig.sink.drops == 0);
        REQUIRE (rig.sink.outbox.size() == 1u);
        CHECK (rig.sink.outbox.waiting().front().bytes == midi::Bytes { 0xB1, 7, 90 });
        CHECK (rig.sink.outbox.notes().sounding() == 1u);
    }
}

TEST_CASE ("midi cue: a member a killed scene was about to launch sends nothing after the press")
{
    /*  DROP ALL ACTIONS REACHES WHAT WAS STILL TO BE ASKED FOR (namespace draft
        §23.10). A killed scene ends its members a tick after the press, from its
        own job - and in the press's tick that job had already asked for its
        next member's launch, which drains after the press. The member fired:
        its note-on left after the note-offs, and rang with nothing to end it. */
    MidiStopRig rig;

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + scene + "/advance", "auto").ok);
    rig.document.createCue (scene, 0, "memo", "Count in");
    const auto note = rig.midiCue (scene, 1, "noteOn", 60, 100);

    rig.fire (scene);

    for (int n = 0; n < 20 && rig.runOf (note) == nullptr; ++n)
        rig.tickOnce();

    /*  Spawned, and its launch asked for in the next tick's hook - the press's. */
    REQUIRE (rig.runOf (note) != nullptr);
    REQUIRE (rig.runOf (note)->state == cue::runState::armed);
    const auto noteRun = rig.runOf (note)->id;

    rig.press ("run.killAll");

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    rig.sink.drain();

    CHECK (rig.sink.wire.empty());
    CHECK (rig.sink.outbox.notes().sounding() == 0u);
    CHECK (rig.runs.find (noteRun)->isFinished());
    CHECK (rig.runs.find (noteRun)->launchRequestedAtTick == 0);
}

TEST_CASE ("midi cue: closing the show sends exactly one note-off for a note a cue started, and none for one it ended")
{
    /*  K4 (2026-10-02, namespace draft §23.15): through the Runner, the
        sending thread's last delivery done by hand as `MidiSender::run` does
        it when the sender stops. */
    MidiStopRig rig;
    const auto note = rig.midiCue (rig.listId, 0, "noteOn", 60, 100);

    rig.fire (note);
    rig.sink.drain();
    REQUIRE (rig.sink.wire.size() == 1u);

    SUBCASE ("held")
    {
        rig.sink.close();

        REQUIRE (rig.sink.wire.size() == 2u);
        CHECK (rig.sink.wire.back().port == rig.port);
        CHECK (rig.sink.wire.back().bytes == midi::Bytes { 0x81, 60, 0 });
    }

    SUBCASE ("ended by its own note-off")
    {
        rig.fire (rig.midiCue (rig.listId, 1, "noteOff", 60, 0));
        rig.sink.drain();
        REQUIRE (rig.sink.wire.size() == 2u);

        rig.sink.close();

        CHECK (rig.sink.wire.size() == 2u);
    }

    SUBCASE ("ended by a double Esc's note-off: the close owes nothing more")
    {
        rig.press ("run.killAll");
        rig.sink.drain();
        REQUIRE (rig.sink.wire.size() == 2u);

        rig.sink.close();

        CHECK (rig.sink.wire.size() == 2u);
    }
}

TEST_CASE ("midi: a double Esc on a sender with nothing bound is harmless")
{
    /*  The real sender, with no device and no thread - every CI runner's
        machine. A net: it compiled only once the two calls existed, and
        nothing bound leaves nothing to drop. */
    midi::MidiSender outputs;

    CHECK (outputs.sendForRun ("RUN00001", "PRT00001", { 0x90, 60, 100 }) == midi::sendError::noPort);
    CHECK (outputs.dropQueued() == 0u);
}

//==============================================================================
/*  THE SENDING THREAD ITSELF, STARTED AND STOPPED (2026-10-02, the review of
    K4, namespace draft §23.15). `midi::Output` is the seam: the sender's own
    thread sends to a fake port, so the close is driven through `start` and
    `stop` as the product drives it - not by hand. */
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>

namespace
{
    /*  A port that records what reached it, and can be made slow: each send
        holds the sending thread for `delayMs`, as a driver retrying a port
        that says it is not ready does. */
    struct FakePort final : midi::Output
    {
        void sendNow (const midi::Bytes& bytes) override
        {
            if (const auto ms = delayMs.load(); ms > 0)
                std::this_thread::sleep_for (std::chrono::milliseconds (ms));

            const std::lock_guard<std::mutex> lock { wireLock };
            received.push_back (bytes);
        }

        std::string name() const override { return "Fake synth"; }

        std::vector<midi::Bytes> wire() const
        {
            const std::lock_guard<std::mutex> lock { wireLock };
            return received;
        }

        std::size_t count (const midi::Bytes& bytes) const
        {
            const auto all = wire();
            return static_cast<std::size_t> (std::count (all.begin(), all.end(), bytes));
        }

        std::atomic<int> delayMs { 0 };
        mutable std::mutex wireLock;
        std::vector<midi::Bytes> received;
    };

    /*  Until the sending thread has sent `wanted` messages, or five seconds. */
    bool waitForSent (const midi::MidiSender& outputs, std::size_t wanted)
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (5);

        while (outputs.sent() < wanted)
        {
            if (std::chrono::steady_clock::now() > until)
                return false;

            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }

        return true;
    }
}

TEST_CASE ("midi sender: stopping it ends a note a cue left down, once, and sends nothing a synth never played")
{
    midi::MidiSender outputs;
    const auto synth = std::make_shared<FakePort>();
    const auto other = std::make_shared<FakePort>();
    outputs.attach ("PRT00001", synth);
    outputs.attach ("PRT00002", other);
    outputs.start();

    REQUIRE (outputs.sendForRun ("RUN00001", "PRT00001", { 0x91, 60, 100 }).empty());   // held
    REQUIRE (outputs.sendForRun ("RUN00002", "PRT00001", { 0x91, 62, 100 }).empty());
    REQUIRE (outputs.sendForRun ("RUN00002", "PRT00001", { 0x81, 62, 0 }).empty());     // ended
    REQUIRE (outputs.send ("PRT00001", { 0x90, 0x5D, 0x7F }).empty());                 // a surface's LED
    REQUIRE (waitForSent (outputs, 4));

    outputs.stop();

    const auto wire = synth->wire();
    REQUIRE (wire.size() == 5u);
    CHECK (wire.back() == midi::Bytes { 0x81, 60, 0 });
    CHECK (synth->count ({ 0x81, 60, 0 }) == 1u);
    CHECK (synth->count ({ 0x81, 62, 0 }) == 1u);                  // the cue's own, and no more
    CHECK (synth->count ({ 0x80, 0x5D, 0 }) == 0u);
    CHECK (other->wire().empty());

    //  A second stop - the destructor's - sends nothing more.
    outputs.stop();
    CHECK (synth->wire().size() == 5u);
}

TEST_CASE ("midi sender: a slow port still gets every note-off at the close")
{
    /*  A port that takes 45 ms a message is slow, not dead: the review's case
        against K4's first cap, which took any short message over 40 ms as a
        dead port and sent it nothing more - one note-off of three. */
    midi::MidiSender outputs;
    const auto synth = std::make_shared<FakePort>();
    outputs.attach ("PRT00001", synth);
    outputs.start();

    /*  Two notes, not three: a 45 ms sleep can last twice that on a shared
        macOS runner, and three of those overran the 250 ms budget (CI,
        2026-10-02). Two still fail the old cap, which sent one. */
    for (const std::uint8_t key : { std::uint8_t { 60 }, std::uint8_t { 64 } })
        REQUIRE (outputs.sendForRun ("RUN00001", "PRT00001", { 0x91, key, 100 }).empty());

    REQUIRE (waitForSent (outputs, 2));
    synth->delayMs = 45;

    outputs.stop();

    CHECK (synth->count ({ 0x81, 60, 0 }) == 1u);
    CHECK (synth->count ({ 0x81, 64, 0 }) == 1u);
}

TEST_CASE ("midi sender: a port that does not take messages holds the close for a bounded time")
{
    /*  Ten notes held on a port that now takes 100 ms a message: the close
        gives that port its budget and moves on, rather than a second. */
    midi::MidiSender outputs;
    const auto synth = std::make_shared<FakePort>();
    outputs.attach ("PRT00001", synth);
    outputs.start();

    for (std::uint8_t key = 60; key < 70; ++key)
        REQUIRE (outputs.sendForRun ("RUN00001", "PRT00001", { 0x91, key, 100 }).empty());

    REQUIRE (waitForSent (outputs, 10));
    synth->delayMs = 100;

    const auto began = std::chrono::steady_clock::now();
    outputs.stop();
    const auto took = std::chrono::steady_clock::now() - began;

    const auto offs = synth->wire().size() - 10u;
    CHECK (offs >= 1u);
    CHECK (offs < 10u);
    CHECK (took < std::chrono::milliseconds (700));
}

TEST_CASE ("midi sender: started and stopped with nothing to send, it always returns")
{
    /*  THE LOST WAKE-UP (the review of K4). `stop` used to clear `running`
        and notify without the queue lock, while the sending thread reads
        `running` under it before it waits: a clear landing between that read
        and the wait was never heard, and the join waited for ever. A net -
        the window is a few instructions wide and no loop of this length is
        sure to hit it; what makes it impossible is the lock (MidiSender.cpp). */
    for (int round = 0; round < 200; ++round)
    {
        midi::MidiSender outputs;
        outputs.attach ("PRT00001", std::make_shared<FakePort>());
        outputs.start();
        outputs.stop();
    }

    midi::MidiSender never;
    never.stop();                                   // never started: returns
    CHECK (never.sent() == 0u);
}

//==============================================================================
/*  DOH! D3 AND MIDI (2026-10-03, PRD §3.32, namespace draft §24.13): the
    report names a port left to its operator by the name the show gives it; a
    MIDI member the GO stopped in its pre-wait is put back with the rest of
    that wait, under the act the Doh brings back to life. Each case was run on
    the engine sources of 5fd0e76 with it, and failed there. */
TEST_CASE ("go.doh: a MIDI cue to a port left to its operator is named by the port's name")
{
    /*  The design's test 25, its MIDI SUBCASE. */
    MidiDohRig rig;
    const auto note = rig.midiCue (rig.listId, 0);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    rig.park (note);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    REQUIRE (rig.sink.sent.size() == 1u);

    REQUIRE (rig.press ("go.doh").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    const auto& report = rig.runner.listState().dohReport().text;
    INFO (report);
    CHECK (report.find ("Keys: Note - left to its operator, not sent again") != std::string::npos);
}

TEST_CASE ("go.doh: a MIDI member of a running act the GO stopped in its pre-wait is put back under the act with the rest of its wait")
{
    /*  The design's test 29, its MIDI SUBCASE (red team C minor 3). The act's
        line, then its MIDI member - four seconds of pre-wait - GO'd; the GO a
        Doh! takes back is a stop cue after the act, aimed at the member while
        it waits. The act, its last member ended, is brought back to life (HE),
        and the member put back under it with what was left of its wait: it
        sends at its time, whatever its port says, since nothing of it had left. */
    MidiDohRig rig;
    const auto act = rig.document.createCue (rig.listId, 0, "group", "Act").id;
    const auto line = rig.document.createCue (act, 0, "memo", "Line").id;
    const auto note = rig.midiCue (act, 1);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + note + "/preWait", "4").ok);

    const auto stop = rig.document.createCue (rig.listId, 1, "transport", "Hold the note").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + stop + "/target", note).ok);
    rig.document.createCue (rig.listId, 2, "memo", "After");

    rig.park (line);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    REQUIRE (rig.press ("go").rejected == 0);               // the note, waiting
    rig.tickOnce();

    const auto old = rig.newestRunOf (note)->id;
    const auto due = rig.newestRunOf (note)->dueTick;
    REQUIRE (rig.newestRunOf (note)->state == cue::runState::waiting);

    for (int n = 0; n < 50; ++n)
        rig.tickOnce();

    REQUIRE (rig.press ("go").rejected == 0);               // the stop, early
    rig.tickOnce();
    rig.tickOnce();
    REQUIRE (rig.runs.find (old)->isFinished());

    REQUIRE (rig.press ("go.doh").rejected == 0);

    const auto* again = rig.newestRunOf (note);
    REQUIRE (again->id != old);
    CHECK (again->state == cue::runState::waiting);
    CHECK (again->dueTick == due);
    CHECK (again->parent == rig.newestRunOf (act)->id);
    CHECK (rig.newestRunOf (act)->state == cue::runState::playing);

    while (rig.tick < due + 3)
        rig.tickOnce();

    CHECK (rig.sink.sent.size() == 1u);
}

//==============================================================================
/*  DOH! D4 AND MIDI (2026-10-03, PRD §3.32, namespace draft §24.14): what a
    GO sent to a port that TAKES BACK cannot be called back off the cable - a
    message is an event - so the report names it, and the next GO sends it
    again, as a first GO would (the author, 2026-09-30, (a)). What went to a
    port left to its operator is D3's item, by the port's name. Each case was
    run on the engine of bd25dd5 (D3) first. */
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/log/Replay.h>

namespace
{
    std::size_t sentOn (const RecordingSink& sink, const std::string& port)
    {
        return static_cast<std::size_t> (std::count_if (sink.sent.begin(), sink.sent.end(),
                                                        [&port] (const auto& message) { return message.port == port; }));
    }

    bool reportSays (const MidiDohRig& rig, const std::string& part)
    {
        return rig.runner.listState().dohReport().text.find (part) != std::string::npos;
    }
}

TEST_CASE ("go.doh: a MIDI cue the GO sent to a port that takes back is named as not taken back, and the next GO sends it again")
{
    /*  The design's test 1. The corrected GO is a first GO for it: it sends,
        and its run carries no warning. */
    MidiDohRig rig;
    REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);

    const auto note = rig.midiCue (rig.listId, 0);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    rig.park (note);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    REQUIRE (rig.sink.sent.size() == 1u);

    REQUIRE (rig.press ("go.doh").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    INFO (rig.runner.listState().dohReport().text);
    CHECK (reportSays (rig, "Note: MIDI to Keys could not be taken back - the next GO sends it again"));
    CHECK_FALSE (reportSays (rig, "left to its operator"));

    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    CHECK (rig.sink.sent.size() == 2u);
    CHECK (rig.newestRunOf (note)->warning.empty());

    /*  (2026-10-03, D4's review, OM: and the next GO, on any list, retires the
        report - it no longer stands on the readout for ever.) */
    CHECK (rig.runner.listState().dohReport().text.empty());
}

TEST_CASE ("go.doh: a MIDI cue on a port that takes back is rolled back on the port - the previous command, or the port's")
{
    /*  The rollback (2026-10-03, OV-OX, namespace draft §24.5): what a message
        cannot do - be called back off the cable - a message written ahead can,
        sent on the tick after the press, once; the corrected GO sends the cue
        again. A port switched off sends nothing, as a cue on it would not. */
    MidiDohRig rig;
    REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);

    const auto previous = rig.midiCue (rig.listId, 0);                  // programChange 1 5
    const auto note = rig.midiCue (rig.listId, 1);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + note + "/data1", "6").ok);
    rig.document.createCue (rig.listId, 2, "memo", "After");
    juce::ignoreUnused (previous);

    midi::Bytes expected { 0xc0, 0x05 };
    std::string words = "Keys: rolled back with programChange 1 5 (Note)";

    SUBCASE ("the previous command") {}

    SUBCASE ("the port's general go-back command")
    {
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/dohRollback",
                                            "sysex F0 7F 01 02 01 0B F7").ok);
        expected = { 0xf0, 0x7f, 0x01, 0x02, 0x01, 0x0b, 0xf7 };
        words = "Keys: rolled back with sysex F0 7F 01 02 01 0B F7 (Note)";
    }

    rig.park (note);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    REQUIRE (rig.sink.sent.size() == 1u);

    REQUIRE (rig.press ("go.doh").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    INFO (rig.runner.listState().dohReport().text);
    CHECK (reportSays (rig, words));
    CHECK_FALSE (reportSays (rig, "could not be taken back"));
    REQUIRE (rig.sink.sent.size() == 2u);
    CHECK (rig.sink.sent.back().port == rig.port);
    CHECK (hexOf (rig.sink.sent.back().bytes) == hexOf (expected));

    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    REQUIRE (rig.sink.sent.size() == 3u);
    CHECK (hexOf (rig.sink.sent.back().bytes) == hexOf ({ 0xc0, 0x06 }));
}

TEST_CASE ("go.doh: a MIDI cue that put nothing on a cable is not named as sent")
{
    /*  What counts as sent is what left (HQ): a cue that found no port, or a
        port switched off, put nothing on a cable, so the report has nothing to
        say of it - the next GO sends it as the first GO it is. A net: D3 said
        nothing of MIDI at all. */
    MidiDohRig rig;
    REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);

    const auto note = rig.midiCue (rig.listId, 0);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    SUBCASE ("no port bound")
    {
        rig.sink.bound = "SOMEWHERE";
    }

    SUBCASE ("the port switched off")
    {
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/tx", "false").ok);
    }

    rig.park (note);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();
    REQUIRE (rig.sink.sent.empty());

    REQUIRE (rig.press ("go.doh").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    INFO (rig.runner.listState().dohReport().text);
    CHECK_FALSE (reportSays (rig, "Note: MIDI"));
}

TEST_CASE ("go.doh: a heard scene's MIDI member to a port that takes back is named, and sent again at the resume")
{
    /*  The design's test 3: the resume half is D2's (the scene carried on, the
        note sent again where its port takes back); this adds the naming. */
    MidiDohRig rig;
    REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/audible", "true").ok);
    REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + scene + "/advance", "auto").ok);
    rig.midiCue (scene, 0);
    const auto hold = rig.document.createCue (scene, 1, "memo", "Hold").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + hold + "/preWait", "10").ok);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    rig.park (scene);
    REQUIRE (rig.press ("go").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    REQUIRE (rig.sink.sent.size() == 1u);
    const auto sceneRun = rig.newestRunOf (scene)->id;

    REQUIRE (rig.press ("go.doh").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    INFO (rig.runner.listState().dohReport().text);
    CHECK (reportSays (rig, "Note: MIDI to Keys could not be taken back - the next GO sends it again"));

    REQUIRE (rig.press ("go").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    //  Carried on - a new run of the scene, seated - and the note sent again.
    CHECK (rig.newestRunOf (scene)->id != sceneRun);
    CHECK (rig.sink.sent.size() == 2u);
}

TEST_CASE ("go.doh: the report is one engine record, and a replay rebuilds the same readout - MIDI sent again and MIDI left")
{
    /*  The design's test 4. One scene, two ports: Keys takes back, Lights is
        left to its operator (the default). The report names both - the left
        one by its port - and reaches the readout as ONE engine record,
        `list.dohReport`, which a replay re-injects: the same sentence on the
        same list at the same tick, with no sink and no hook. */
    MidiDohRig rig;
    REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);
    const auto lights = declarePort (rig.document, "Lights");

    const auto scene = rig.document.createCue (rig.listId, 0, "group", "Scene").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + scene + "/advance", "auto").ok);
    rig.midiCue (scene, 0);
    const auto cueToLights = rig.midiCue (scene, 1);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + cueToLights + "/port", lights).ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + cueToLights + "/name", "Q12").ok);
    const auto hold = rig.document.createCue (scene, 2, "memo", "Hold").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + hold + "/preWait", "10").ok);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    //  Parked by a record, so the replay below stands where the session stood.
    REQUIRE (rig.engine.submit ("cli", "standby.set", { osc::Value::string (scene) }));
    rig.tickOnce();
    rig.tickOnce();
    REQUIRE (rig.press ("go").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    REQUIRE (sentOn (rig.sink, rig.port) == 1u);
    REQUIRE (sentOn (rig.sink, lights) == 1u);

    REQUIRE (rig.press ("go.doh").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    const auto report = rig.runner.listState().dohReport();
    INFO (report.text);
    CHECK (report.list == rig.listId);
    CHECK (reportSays (rig, "Note: MIDI to Keys could not be taken back - the next GO sends it again"));
    CHECK (reportSays (rig, "Lights: Q12 - left to its operator, not sent again"));

    /*  (2026-10-03, D4's review, OL: what was left to an operator comes FIRST,
        composed so by the engine - the client no longer reorders.) */
    CHECK (report.text.rfind ("Lights: Q12 - left to its operator, not sent again", 0) == 0);

    const auto logged = LogFile::parse (rig.engine.log().contents());
    REQUIRE (logged.errors.empty());
    CHECK (std::count_if (logged.records.begin(), logged.records.end(),
                          [] (const auto& record) { return record.command == "list.dohReport"; }) == 1);

    /*  The session again, from its log alone, with no sink: `wfg replay`'s
        shape - taken before the corrected GO, which retires the report (OM). */
    const auto show = doc::CanonicalXml::write (rig.document);
    const auto original = LogFile::parse (rig.engine.log().contents());
    REQUIRE (original.errors.empty());

    MidiDohRig fresh;
    fresh.runner.setMidiSink (nullptr);
    REQUIRE (doc::CanonicalXml::read (show, fresh.document).ok);

    const auto result = replay (fresh.engine, original);

    for (const auto& mismatch : result.mismatches)
        MESSAGE (mismatch);

    CHECK (result.ok);

    for (const auto& run : rig.runs.all())
    {
        INFO ("run " << run.id << " of " << run.cue);
        const auto* again = fresh.runs.find (run.id);
        REQUIRE (again != nullptr);
        CHECK (again->state == run.state);
        CHECK (again->takenBack == run.takenBack);
        CHECK (again->sendsLeft == run.sendsLeft);
    }

    CHECK (fresh.runner.listState().dohReport().text == report.text);
    CHECK (fresh.runner.listState().dohReport().list == report.list);
    CHECK (fresh.runner.listState().dohReport().tick == report.tick);

    //  The corrected GO: Keys gets the note again, Lights nothing more.
    REQUIRE (rig.press ("go").rejected == 0);

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    CHECK (sentOn (rig.sink, rig.port) == 2u);
    CHECK (sentOn (rig.sink, lights) == 1u);
}

TEST_CASE ("go.doh: the MIDI named is the port's at the Doh - a setting changed since, a port deleted, a cue sent elsewhere now")
{
    /*  Doh! D4's review (2026-10-03). The setting is read once, at the Doh
        (L35): changed between the GO and the press, the report says what the
        press decided. A port deleted since is left (a device gone reads leave)
        and named by the identifier the run kept. And a cue whose port was
        changed since the GO is sent again by the next GO to its port NOW -
        which the item names. The first three are nets (the walk reads the
        setting at the Doh); the last failed on 204ac69, which named only the
        port the GO had sent to. */
    MidiDohRig rig;
    const auto note = rig.midiCue (rig.listId, 0);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    std::string expected;
    std::function<void()> between;

    SUBCASE ("left at the GO, take back at the Doh")
    {
        expected = "Note: MIDI to Keys could not be taken back - the next GO sends it again";
        between = [&rig] { REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok); };
    }

    SUBCASE ("take back at the GO, left at the Doh")
    {
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);
        expected = "Keys: Note - left to its operator, not sent again";
        between = [&rig] { REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "leave").ok); };
    }

    SUBCASE ("the port deleted since")
    {
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);
        expected = rig.port + ": Note - left to its operator, not sent again";
        between = [&rig]
        {
            auto ports = rig.document.root().getChildWithName ("MidiPorts");
            ports.removeChild (ports.getChildWithProperty (juce::Identifier ("id"), juce::String (rig.port)), nullptr);
        };
    }

    SUBCASE ("the cue sent to another port now")
    {
        REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);
        expected = "Note: MIDI to Keys could not be taken back - the next GO sends it again, to Lights";
        between = [&rig, &note]
        {
            const auto lights = declarePort (rig.document, "Lights");
            REQUIRE (rig.document.setAttribute ("/godot/port/" + lights + "/doh", "takeBack").ok);
            REQUIRE (rig.document.setAttribute ("/godot/cue/" + note + "/port", lights).ok);
        };
    }

    rig.park (note);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    REQUIRE (rig.sink.sent.size() == 1u);

    between();

    REQUIRE (rig.press ("go.doh").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    INFO (rig.runner.listState().dohReport().text);
    CHECK (reportSays (rig, expected));
}

TEST_CASE ("go.doh: MIDI an act's footer sent, the act not brought back, is named as sent again when the act ends again")
{
    /*  Doh! D4's review (2026-10-03), nit 8. An act the GO ended inside an
        automatic sequence cannot come back (L27): the next GO enters it again
        from its header, and its footer - which sent its MIDI because the GO
        ended the act - sends again only when the act ends again, not at that
        GO. The item says so. Failed on 204ac69: "the next GO sends it again". */
    MidiDohRig rig;
    REQUIRE (rig.document.setAttribute ("/godot/port/" + rig.port + "/doh", "takeBack").ok);

    const auto outer = rig.document.createCue (rig.listId, 0, "group", "Sequence").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + outer + "/advance", "auto").ok);
    const auto act = rig.document.createCue (outer, 0, "group", "Act").id;
    const auto one = rig.document.createCue (act, 0, "memo", "One").id;
    rig.document.createCue (act, 1, "memo", "Two");
    const auto hold = rig.document.createCue (outer, 1, "memo", "Hold").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + hold + "/preWait", "30").ok);

    const auto footer = rig.document.createRole (act, "footer").id;
    const auto release = rig.midiCue (footer, 0);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + release + "/name", "Release").ok);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    REQUIRE (rig.engine.submit ("cli", "cue.fire", { osc::Value::string (outer) }));

    for (int n = 0; n < 5; ++n)
        rig.tickOnce();

    REQUIRE (rig.newestRunOf (act) != nullptr);
    rig.park (one);

    for (int press = 0; press < 2; ++press)
    {
        REQUIRE (rig.press ("go").rejected == 0);

        for (int n = 0; n < 8; ++n)
            rig.tickOnce();
    }

    REQUIRE (rig.newestRunOf (act)->isFinished());
    REQUIRE (rig.sink.sent.size() == 1u);

    REQUIRE (rig.press ("go.doh").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    INFO (rig.runner.listState().dohReport().text);
    CHECK (reportSays (rig, "Release: MIDI to Keys could not be taken back - sent again when Act ends again"));
    CHECK_FALSE (reportSays (rig, "Release: MIDI to Keys could not be taken back - the next GO sends it again"));
}

//==============================================================================
/*  RD.1: THE MACHINE'S HOLD AND MIDI (namespace draft §58, AGG, AGH). A held
    machine puts nothing on a cable and answers every send as taken, before the
    port is asked whether anything is behind it - a backup with none of the
    main's cables plugged in still ends its MIDI cues as the main does - except
    on a control surface's port, which is a client's and passes. */
#include <wfg/engine/pair/Hold.h>

TEST_CASE ("hold: a MIDI cue on a port nothing is bound to ends done on a held machine - held, not no-port")
{
    Engine engine;
    doc::ShowDocument document;
    cue::RunTable runs;
    cue::Focus focus;
    auto runIds = doc::IdRegistry::withSeed (47);
    cue::Runner runner { document, runs, runIds, focus };

    midi::MidiSender outputs;               // nothing bound, and never started
    pair::Hold hold { true };
    outputs.setHold (&hold);
    runner.setMidiSink (&outputs);
    runner.setHold (&hold);

    doc::registerDocumentCommands (engine.commands(), document);
    cue::registerCueCommands (engine.commands(), document, focus);
    cue::registerRunCommands (engine.commands(), runs);
    cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

    const auto listId = document.createList ("Show").id;
    const auto cueId = document.createCue (listId, 0, "midi", "House lights").id;
    const auto portId = declarePort (document, "Lights");

    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/port", portId).ok);
    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/type", "programChange").ok);
    REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/data1", "12").ok);

    REQUIRE (engine.submit (origin::cli, "cue.fire", { osc::Value::string (cueId) }));
    engine.processTick (0);
    runner.beforeTick (engine, 1);
    engine.processTick (1);

    REQUIRE (runs.all().size() == 1u);
    const auto& run = runs.all().front();
    INFO ("state " << run.state << ", error " << run.error);
    CHECK (run.state == cue::runState::done);
    CHECK (run.error.empty());
    CHECK (run.warning.empty());
    CHECK (outputs.sent() == 0u);

    //  A message that cannot be built is the cue's fault, held or not.
    CHECK (outputs.sendForRun ("RUN00001", portId, {}) == midi::sendError::badMessage);

    //  And the hold let go, the same port refuses as it always did.
    hold.set (false);
    CHECK (outputs.sendForRun ("RUN00001", portId, { 0xc2, 0x0c }) == midi::sendError::noPort);
}

TEST_CASE ("hold: a surface's port passes while held; a cue's MIDI on another port does not, and leaves no note to end")
{
    midi::MidiSender outputs;
    const auto surface = std::make_shared<FakePort>();
    const auto synth = std::make_shared<FakePort>();
    outputs.attach ("PRT00001", surface);
    outputs.attach ("PRT00002", synth);
    outputs.setSurfacePorts ({ "PRT00001" });

    pair::Hold hold { true };
    outputs.setHold (&hold);
    outputs.start();

    CHECK (outputs.send ("PRT00001", { 0x90, 0x5D, 0x7F }).empty());                 // the surface's LED: passes
    CHECK (outputs.sendForRun ("RUN00001", "PRT00002", { 0x91, 60, 100 }).empty());  // a cue's note: held, taken
    CHECK (outputs.send ("PRT00002", { 0xC1, 5 }).empty());                          // a rollback: held, taken
    CHECK (outputs.sendForRun ("RUN00001", "PRT00009", { 0x91, 61, 100 }).empty());  // a port with nothing: held, taken

    REQUIRE (waitForSent (outputs, 1));
    std::this_thread::sleep_for (std::chrono::milliseconds (60));
    CHECK (outputs.sent() == 1u);

    //  A double Esc and the close find no note of the cue's to end: it never left.
    CHECK (outputs.dropQueued() == 0u);
    outputs.stop();

    CHECK (surface->wire() == std::vector<midi::Bytes> { midi::Bytes { 0x90, 0x5D, 0x7F } });
    CHECK (synth->wire().empty());
}

TEST_CASE ("hold: Doh! counts a held MIDI send as sent - a port left to its operator is not sent the cue again")
{
    /*  `Runner::countsAsSent`: the case above it, "a MIDI cue that found no
        port sent nothing, so the corrected GO sends it", is the main's account
        of a port with nothing behind it. A held machine's account is the
        other: its send was held, held is sent, and a port left to its operator
        is not sent the cue again by the corrected GO - as on the main, whose
        cable was plugged in. */
    MidiDohRig rig;
    midi::MidiSender outputs;               // nothing bound: the backup's cable is not here
    pair::Hold hold { true };
    outputs.setHold (&hold);
    rig.runner.setMidiSink (&outputs);
    rig.runner.setHold (&hold);

    const auto note = rig.midiCue (rig.listId, 0);
    rig.document.createCue (rig.listId, 1, "memo", "After");

    rig.park (note);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    REQUIRE (rig.newestRunOf (note) != nullptr);
    CHECK (rig.newestRunOf (note)->error.empty());
    CHECK (rig.newestRunOf (note)->state == cue::runState::done);

    REQUIRE (rig.press ("go.doh").rejected == 0);
    REQUIRE (rig.press ("go").rejected == 0);
    rig.tickOnce();
    rig.tickOnce();

    CHECK (rig.newestRunOf (note)->warning == std::string (cue::runWarning::leftToOperator));
    CHECK (outputs.sent() == 0u);
}

//==============================================================================
/*  MIDI TIME CODE'S LANE (namespace draft §59, TC.5; AHO, AHP, AHQ, AHR, AHV):
    the thread inside the MIDI sender that sends each MTC message at its moment.
    Driven by hand on a clock of the test's own - `pump (now)` is everything the
    thread does once it has woken - so what leaves, and when, is exact; one
    case at the end runs the real thread on the real clock.

    THE LINE IS FED 1:1 - sample `s` at `s / 48000` seconds - so a sample's
    moment is arithmetic the test can do itself, and the output latency is
    added on top of it (AHP). */
#include <wfg/engine/midi/MtcLane.h>
#include <wfg/engine/monitor/TrafficTap.h>
#include <wfg/engine/timecode/FrameClock.h>
#include <wfg/engine/timecode/MtcSchedule.h>
#include <wfg/engine/timecode/Timecode.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace
{
    std::int64_t steadyNow()
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds> (
                   std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    //  A clock moved by hand: what `now` says is what the test last set.
    struct HandClock final : midi::MtcLane::Clock
    {
        std::int64_t now() const noexcept override { return at.load (std::memory_order_relaxed); }
        void sleepUntil (std::int64_t) const noexcept override {}

        std::atomic<std::int64_t> at { 0 };
    };

    /*  A port that writes down each message with when it left (on the hand
        clock, or the steady one) and when it was due, and the order in which
        each send began and ended - so a quarter frame landing inside a SysEx
        would show. A SysEx longer than a full frame can be made slow, as a
        hundred bytes are on Windows. */
    struct TimedPort final : midi::Output
    {
        struct Sent
        {
            std::int64_t at = 0;
            std::int64_t due = 0;
            midi::Bytes bytes;
        };

        explicit TimedPort (const HandClock* handToRead = nullptr) : hand (handToRead) {}

        void sendNow (const midi::Bytes& bytes) override                            { record (bytes, 0); }
        void sendWithDue (const midi::Bytes& bytes, std::int64_t dueNanos) override { record (bytes, dueNanos); }
        std::string name() const override { return "Fake desk"; }

        std::vector<Sent> wire() const
        {
            const std::lock_guard<std::mutex> lock { wireLock };
            return sent;
        }

        std::vector<std::string> runs() const
        {
            const std::lock_guard<std::mutex> lock { wireLock };
            return order;
        }

        std::atomic<int> sysexMs { 0 };
        std::atomic<bool> inSysex { false };

    private:
        void record (const midi::Bytes& bytes, std::int64_t due)
        {
            const auto slow = bytes.size() > static_cast<std::size_t> (timecode::mtcFullFrameSize);
            const auto tag = slow ? std::string ("SX") : hexOf ({ bytes.front() });

            {
                const std::lock_guard<std::mutex> lock { wireLock };
                order.push_back ("<" + tag);
            }

            if (slow)
            {
                inSysex = true;
                std::this_thread::sleep_for (std::chrono::milliseconds (sysexMs.load()));
            }

            const auto when = hand != nullptr ? hand->now() : steadyNow();

            {
                const std::lock_guard<std::mutex> lock { wireLock };
                order.push_back (tag + ">");
                sent.push_back ({ when, due, bytes });
            }

            inSysex = false;
        }

        const HandClock* hand = nullptr;
        mutable std::mutex wireLock;
        std::vector<Sent> sent;
        std::vector<std::string> order;
    };

    /*  A sender with one port, PRT00001, a hand clock for its lane - whose
        thread is then never started - and the line fed 1:1 from (0, 0). */
    struct MtcRig
    {
        static constexpr int sampleRate = 48000;

        explicit MtcRig (int latencySamples = 0)
            : latencyNanos (static_cast<std::int64_t> (latencySamples) * 1'000'000'000LL / sampleRate)
        {
            outputs.setTimecodeClock (clock);
            outputs.attach ("PRT00001", desk);
            outputs.feedClock (0, 0, sampleRate);
            outputs.setTimecodeOutputLatency (latencySamples);
        }

        //  The moment a sample is heard: on the line, and the latency after it.
        std::int64_t momentOf (std::int64_t sample) const
        {
            return static_cast<std::int64_t> (std::llround (static_cast<double> (sample) * 1.0e9 / sampleRate)) + latencyNanos;
        }

        std::string start (std::uint64_t program, timecode::Rate frameRate, const timecode::Label& from,
                           std::int64_t zero, const std::string& port = "PRT00001")
        {
            return outputs.startTimecode ("RUN0000" + std::to_string (program), port, program, frameRate, sampleRate,
                                          timecode::frameOf (from, frameRate), zero);
        }

        void pumpAt (std::int64_t nanos)
        {
            clock->at = nanos;
            outputs.timecodeLane().pump (nanos);
        }

        //  Every `step` from where the clock is to `until`, both included.
        void runTo (std::int64_t until, std::int64_t step = 100'000)
        {
            for (auto t = clock->at.load(); t <= until; t += step)
                pumpAt (t);
        }

        std::shared_ptr<HandClock> clock = std::make_shared<HandClock>();
        std::shared_ptr<TimedPort> desk = std::make_shared<TimedPort> (clock.get());
        std::int64_t latencyNanos = 0;
        midi::MidiSender outputs;
    };

    //  What MtcSchedule says a run sends, up to a sample - the bytes the lane must send.
    std::vector<timecode::MtcMessage> scheduleOf (timecode::Rate frameRate, const timecode::Label& from,
                                                  std::int64_t zero, std::int64_t untilSample)
    {
        timecode::MtcCursor cursor { frameRate, MtcRig::sampleRate, timecode::frameOf (from, frameRate), zero };
        std::vector<timecode::MtcMessage> out;

        for (auto next = cursor.next(); next.dueSample <= untilSample; next = cursor.next())
        {
            out.push_back (next);
            cursor.advance();
        }

        return out;
    }

    midi::Bytes bytesOf (const timecode::MtcMessage& message)
    {
        return { message.bytes.begin(), message.bytes.begin() + message.size };
    }

    midi::Bytes fullFrameOf (const timecode::Label& label, timecode::Rate frameRate)
    {
        const auto bytes = timecode::fullFrame (label, frameRate);
        return { bytes.begin(), bytes.end() };
    }

    /*  THE LABELS THE QUARTER FRAMES CARRY, written from MTC's description and
        sharing nothing with the schedule: each run of pieces 0 to 7, in order,
        put together - frames, seconds, minutes, hours, low nibble first - and
        the rate's code from the last. A run broken part way is not a label. */
    struct Heard
    {
        timecode::Label label;
        int code = -1;
    };

    std::vector<Heard> cyclesOf (const std::vector<TimedPort::Sent>& wire)
    {
        std::vector<Heard> heard;
        std::array<int, 8> nibbles {};
        int expected = 0;

        for (const auto& message : wire)
        {
            if (message.bytes.size() != 2u || message.bytes[0] != 0xF1)
                continue;

            const auto piece = message.bytes[1] >> 4;

            if (piece != expected)
            {
                expected = 0;

                if (piece != 0)
                    continue;
            }

            nibbles[static_cast<std::size_t> (piece)] = message.bytes[1] & 0x0F;
            expected = piece + 1;

            if (expected == 8)
            {
                heard.push_back ({ { nibbles[6] | ((nibbles[7] & 0x01) << 4),
                                     nibbles[4] | ((nibbles[5] & 0x03) << 4),
                                     nibbles[2] | ((nibbles[3] & 0x03) << 4),
                                     nibbles[0] | ((nibbles[1] & 0x01) << 4) },
                                   (nibbles[7] >> 1) & 0x03 });
                expected = 0;
            }
        }

        return heard;
    }

    timecode::Label labelOfFullFrame (const midi::Bytes& bytes)
    {
        REQUIRE (bytes.size() == 10u);
        return { bytes[5] & 0x1F, bytes[6], bytes[7], bytes[8] };
    }
}

TEST_CASE ("mtc lane: the full frame, then a quarter frame every 10 ms at 25, each sent at its sample's moment plus the output latency")
{
    monitor::TrafficTap tap;
    tap.setListening (true);

    MtcRig rig { 480 };                         // ten milliseconds of output latency
    rig.outputs.setTap (&tap);
    const timecode::Label from { 1, 0, 0, 0 };

    REQUIRE (rig.start (1, timecode::Rate::fps25, from, 4800).empty());

    //  The zero is 100 ms of samples in, heard 10 ms after that: nothing before.
    rig.runTo (109'900'000);
    CHECK (rig.desk->wire().empty());
    CHECK (rig.outputs.timecodeProgram() == 0u);

    rig.runTo (300'000'000);

    const auto wire = rig.desk->wire();
    const auto wanted = scheduleOf (timecode::Rate::fps25, from, 4800, (300'000'000 - rig.latencyNanos) * 48 / 1'000'000);

    REQUIRE (wanted.size() == 21u);
    REQUIRE (wire.size() == wanted.size());

    for (std::size_t n = 0; n < wire.size(); ++n)
    {
        INFO ("message " << n << ": " << hexOf (wire[n].bytes));
        CHECK (wire[n].bytes == bytesOf (wanted[n]));
        CHECK (wire[n].due == rig.momentOf (wanted[n].dueSample));
        CHECK (wire[n].at == wire[n].due);
    }

    CHECK (wire[0].bytes == midi::Bytes { 0xF0, 0x7F, 0x7F, 0x01, 0x01, 0x21, 0x00, 0x00, 0x00, 0xF7 });
    CHECK (wire[0].due == 110'000'000);
    CHECK (wire[1].bytes == midi::Bytes { 0xF1, 0x00 });
    CHECK (wire[1].due == 110'000'000);
    CHECK (wire[2].due - wire[1].due == 10'000'000);
    CHECK (wire.back().due == 300'000'000);

    CHECK (rig.outputs.timecodeProgram() == 1u);
    CHECK (rig.outputs.timecodeLate() == 0u);
    CHECK (rig.outputs.sent() == wire.size());

    //  THE MONITOR SEES THE FULL FRAME, not the quarters (AHQ).
    std::vector<monitor::Capture> captures;
    tap.drain (captures);
    REQUIRE (captures.size() == 1u);
    CHECK (captures[0].size == 10u);
    CHECK (captures[0].bytes[0] == 0xF0);
    CHECK (captures[0].road == monitor::Road::midi);
}

TEST_CASE ("mtc lane: each quarter frame on its own sample at 29.97 and 24, through a dropped minute and through midnight")
{
    struct Case
    {
        timecode::Rate frameRate;
        timecode::Label from;
        std::vector<timecode::Label> cycles;
    };

    const std::vector<Case> cases {
        //  00:01:00;00 and ;01 are names 29.97 drop-frame leaves out: the second cycle says ;02.
        { timecode::Rate::fps2997df, { 0, 0, 59, 28 }, { { 0, 0, 59, 28 }, { 0, 1, 0, 2 }, { 0, 1, 0, 4 } } },
        { timecode::Rate::fps2997,   { 1, 0, 0, 0 },   { { 1, 0, 0, 0 }, { 1, 0, 0, 2 }, { 1, 0, 0, 4 } } },
        { timecode::Rate::fps24,     { 2, 0, 0, 0 },   { { 2, 0, 0, 0 }, { 2, 0, 0, 2 }, { 2, 0, 0, 4 } } },
        { timecode::Rate::fps23976,  { 2, 0, 0, 22 },  { { 2, 0, 0, 22 }, { 2, 0, 1, 0 }, { 2, 0, 1, 2 } } },
        //  The frame after 23:59:59:24 at 25 is 00:00:00:00.
        { timecode::Rate::fps25,     { 23, 59, 59, 24 }, { { 23, 59, 59, 24 }, { 0, 0, 0, 1 }, { 0, 0, 0, 3 } } },
    };

    for (const auto& c : cases)
    {
        INFO ("rate " << timecode::wordOf (c.frameRate));

        MtcRig rig;
        REQUIRE (rig.start (1, c.frameRate, c.from, 0).empty());
        rig.runTo (260'000'000);

        const auto wire = rig.desk->wire();
        const auto wanted = scheduleOf (c.frameRate, c.from, 0, 260'000'000LL * 48 / 1'000'000);

        REQUIRE (wire.size() == wanted.size());

        for (std::size_t n = 0; n < wire.size(); ++n)
        {
            INFO ("message " << n << ": " << hexOf (wire[n].bytes));
            CHECK (wire[n].bytes == bytesOf (wanted[n]));
            CHECK (wire[n].due == rig.momentOf (wanted[n].dueSample));

            //  Sent at the first look at or after its moment, a tenth of a millisecond apart.
            CHECK (wire[n].at >= wire[n].due);
            CHECK (wire[n].at - wire[n].due < 100'000);

            //  And due on FrameClock's one rule, quarter by quarter.
            if (n > 0)
                CHECK (wanted[n].dueSample == timecode::quarterDueSample (static_cast<std::int64_t> (n - 1), 48000, c.frameRate));
        }

        CHECK (labelOfFullFrame (wire.front().bytes) == c.from);

        const auto heard = cyclesOf (wire);
        REQUIRE (heard.size() >= c.cycles.size());

        for (std::size_t n = 0; n < c.cycles.size(); ++n)
        {
            INFO ("cycle " << n);
            CHECK (heard[n].label == c.cycles[n]);
            CHECK (heard[n].code == timecode::mtcCodeOf (c.frameRate));
        }
    }
}

TEST_CASE ("mtc lane: a second start takes over on its own zero sample with a full frame; what the first had due before it still leaves")
{
    MtcRig rig;
    const timecode::Label first { 1, 0, 0, 0 };
    const timecode::Label second { 2, 0, 0, 0 };

    REQUIRE (rig.start (1, timecode::Rate::fps25, first, 0).empty());
    rig.runTo (50'000'000);

    //  Placed ahead, inside a frame of the first: 4900 samples, 102.08 ms.
    REQUIRE (rig.start (2, timecode::Rate::fps25, second, 4900).empty());
    rig.runTo (102'000'000);
    CHECK (rig.outputs.timecodeProgram() == 1u);

    rig.runTo (250'000'000);
    CHECK (rig.outputs.timecodeProgram() == 2u);

    const auto wire = rig.desk->wire();
    const auto fromFirst = scheduleOf (timecode::Rate::fps25, first, 0, 4899);
    const auto fromSecond = scheduleOf (timecode::Rate::fps25, second, 4900, 250'000'000LL * 48 / 1'000'000);

    REQUIRE (wire.size() == fromFirst.size() + fromSecond.size());

    for (std::size_t n = 0; n < fromFirst.size(); ++n)
        CHECK (wire[n].bytes == bytesOf (fromFirst[n]));

    //  The first's last: its piece at 4800, 100 ms. Nothing of it at or after 4900.
    CHECK (wire[fromFirst.size() - 1].due == 100'000'000);

    const auto& takeover = wire[fromFirst.size()];
    CHECK (takeover.bytes == fullFrameOf (second, timecode::Rate::fps25));
    CHECK (takeover.due == rig.momentOf (4900));

    for (std::size_t n = 0; n < fromSecond.size(); ++n)
    {
        CHECK (wire[fromFirst.size() + n].bytes == bytesOf (fromSecond[n]));
        CHECK (wire[fromFirst.size() + n].due == rig.momentOf (fromSecond[n].dueSample));
    }
}

TEST_CASE ("mtc lane: a program started again from another frame - a jump - takes itself over on its new zero with a full frame, and outlives its old length")
{
    /*  TC.7: `run.seek` starts a code's OWN program again from another frame.
        Its first placement's length had posted a stop for frames the code no
        longer runs; the new placement is a new program on the lane as far as
        that stop goes, and a stop posted after it - an Esc - reaches both. */
    const timecode::Label from { 1, 0, 0, 0 };
    const timecode::Label jumped { 1, 0, 20, 0 };

    {
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 0).empty());
        rig.outputs.stopTimecode (1, 10 * 1920, false);         // ten frames: ends at 400 ms
        rig.runTo (50'000'000);

        REQUIRE (rig.start (1, timecode::Rate::fps25, jumped, 4900).empty());
        rig.runTo (600'000'000);

        const auto wire = rig.desk->wire();
        const auto fromFirst = scheduleOf (timecode::Rate::fps25, from, 0, 4899);
        const auto fromJump = scheduleOf (timecode::Rate::fps25, jumped, 4900, 600'000'000LL * 48 / 1'000'000);

        REQUIRE (wire.size() == fromFirst.size() + fromJump.size());

        for (std::size_t n = 0; n < fromFirst.size(); ++n)
            CHECK (wire[n].bytes == bytesOf (fromFirst[n]));

        const auto& jump = wire[fromFirst.size()];
        CHECK (jump.bytes == fullFrameOf (jumped, timecode::Rate::fps25));
        CHECK (jump.due == rig.momentOf (4900));

        for (std::size_t n = 0; n < fromJump.size(); ++n)
            CHECK (wire[fromFirst.size() + n].bytes == bytesOf (fromJump[n]));

        //  Still sending at the end, long past where the old length ended at 19200.
        CHECK (fromJump.back().dueSample > 25000);
        CHECK (wire.back().due == rig.momentOf (fromJump.back().dueSample));
        CHECK (rig.outputs.timecodeProgram() == 1u);
        CHECK (rig.outputs.timecodeLate() == 0u);
    }

    {
        //  AN ESC WHILE THE JUMP WAITS FOR ITS ZERO: one stop of the program ends
        //  the code sending at its next frame boundary, and the jump never begins.
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 0).empty());
        rig.runTo (50'000'000);
        REQUIRE (rig.desk->wire().size() == 7u);                // the full frame and quarters 0 to 5

        REQUIRE (rig.start (1, timecode::Rate::fps25, jumped, 4900).empty());
        rig.outputs.stopTimecode (1, 0, false);
        rig.runTo (300'000'000);

        const auto wire = rig.desk->wire();
        REQUIRE (wire.size() == 9u);                            // 6 and 7, frame 1's last two
        CHECK (wire.back().due == rig.momentOf (7 * 480));
        CHECK (rig.outputs.timecodeProgram() == 0u);
    }
}

TEST_CASE ("mtc lane: a stop waits for the frame, a cut does not, and a stop before the zero takes the start back")
{
    //  Frames of 1920 samples at 25 and 48 kHz: frame 3 is 5760 to 7679.
    const timecode::Label from { 1, 0, 0, 0 };

    {
        //  PLACED INSIDE FRAME 3: the code ends where frame 4 begins.
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 0).empty());
        rig.outputs.stopTimecode (1, 3 * 1920 + 100, false);
        rig.runTo (300'000'000);

        const auto wire = rig.desk->wire();
        REQUIRE (wire.size() == 17u);                           // the full frame and quarters 0 to 15
        CHECK (wire.back().due == rig.momentOf (15 * 480));
        CHECK (rig.outputs.timecodeProgram() == 0u);
        CHECK (rig.outputs.timecodeLate() == 0u);
    }

    {
        //  PLACED ON A BOUNDARY: that boundary.
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 0).empty());
        rig.outputs.stopTimecode (1, 3 * 1920, false);
        rig.runTo (300'000'000);
        CHECK (rig.desk->wire().size() == 13u);                 // quarters 0 to 11
    }

    {
        //  AS SOON AS CAN BE, mid-frame (an Esc): the frame finishes, and nothing is late.
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 0).empty());
        rig.runTo (50'000'000);
        REQUIRE (rig.desk->wire().size() == 7u);                // the full frame and quarters 0 to 5

        rig.outputs.stopTimecode (1, 0, false);
        rig.runTo (300'000'000);

        const auto wire = rig.desk->wire();
        REQUIRE (wire.size() == 9u);                            // 6 and 7, frame 1's last two
        CHECK (wire.back().due == rig.momentOf (7 * 480));
        CHECK (rig.outputs.timecodeProgram() == 0u);
        CHECK (rig.outputs.timecodeLate() == 0u);
    }

    {
        //  A CUT (a double Esc): nothing more.
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 0).empty());
        rig.runTo (50'000'000);
        rig.outputs.stopTimecode (1, 0, true);
        rig.runTo (300'000'000);
        CHECK (rig.desk->wire().size() == 7u);
        CHECK (rig.outputs.timecodeProgram() == 0u);
    }

    {
        //  BEFORE THE ZERO (an Esc inside the launch horizon): the start taken back.
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 4800).empty());
        rig.runTo (50'000'000);
        rig.outputs.stopTimecode (1, 0, false);
        rig.runTo (300'000'000);
        CHECK (rig.desk->wire().empty());
        CHECK (rig.outputs.timecodeProgram() == 0u);
    }

    {
        //  PLACED, AND ARRIVING AFTER ITS FRAME HAD GONE: late, and nothing more leaves.
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 0).empty());
        rig.runTo (100'000'000);
        const auto before = rig.desk->wire().size();

        rig.outputs.stopTimecode (1, 1920, false);
        rig.runTo (300'000'000);
        CHECK (rig.desk->wire().size() == before);
        CHECK (rig.outputs.timecodeLate() == 1u);
    }
}

TEST_CASE ("mtc lane: tx off sends nothing, and tx back on picks the code up at the next cycle with a full frame")
{
    MtcRig rig;
    REQUIRE (rig.start (1, timecode::Rate::fps25, { 1, 0, 0, 0 }, 0).empty());
    rig.runTo (20'000'000);
    REQUIRE (rig.desk->wire().size() == 4u);                    // the full frame and quarters 0 to 2

    rig.outputs.muteTimecode (true);
    rig.runTo (105'000'000);
    CHECK (rig.desk->wire().size() == 4u);
    CHECK (rig.outputs.timecodeProgram() == 1u);                // muted, still running

    //  Back on at 105 ms: the next quarter, at 110, is part way through a cycle;
    //  the next cycle begins on frame 4, 160 ms.
    rig.outputs.muteTimecode (false);
    rig.runTo (200'000'000);

    const auto wire = rig.desk->wire();
    REQUIRE (wire.size() > 6u);
    CHECK (wire[4].bytes == fullFrameOf ({ 1, 0, 0, 4 }, timecode::Rate::fps25));
    CHECK (wire[4].due == rig.momentOf (4 * 1920));
    CHECK (wire[5].bytes == midi::Bytes { 0xF1, 0x04 });
    CHECK (wire[5].due == rig.momentOf (4 * 1920));
    CHECK (rig.outputs.timecodeLate() == 0u);
}

TEST_CASE ("mtc lane: held, nothing leaves and nothing is late; let go, a full frame at the next cycle; a surface's port passes")
{
    {
        MtcRig rig;
        pair::Hold hold { true };
        rig.outputs.setHold (&hold);

        REQUIRE (rig.start (1, timecode::Rate::fps25, { 1, 0, 0, 0 }, 0).empty());
        rig.runTo (35'000'000);
        CHECK (rig.desk->wire().empty());
        CHECK (rig.outputs.timecodeProgram() == 1u);            // held is sent (AGG): the code runs

        //  A lane 265 ms behind, held: nothing it held was late, since nothing left.
        rig.pumpAt (300'000'000);
        CHECK (rig.desk->wire().empty());
        CHECK (rig.outputs.timecodeLate() == 0u);

        /*  LET GO at 300 ms: the next quarter, at 310, is part way through a
            cycle; the next begins on frame 8, 320 ms, with a full frame. */
        hold.set (false);
        rig.runTo (400'000'000);

        const auto wire = rig.desk->wire();
        REQUIRE (wire.size() > 2u);
        CHECK (wire[0].bytes == fullFrameOf ({ 1, 0, 0, 8 }, timecode::Rate::fps25));
        CHECK (wire[0].due == rig.momentOf (8 * 1920));
        CHECK (wire[1].bytes == midi::Bytes { 0xF1, 0x08 });
        CHECK (rig.outputs.timecodeLate() == 0u);
    }

    {
        //  A SURFACE'S PORT PASSES THE HOLD (AGH) - which is why §59 warns of an MTC port that is one (AHX).
        MtcRig rig;
        pair::Hold hold { true };
        rig.outputs.setHold (&hold);
        rig.outputs.setSurfacePorts ({ "PRT00001" });

        REQUIRE (rig.start (1, timecode::Rate::fps25, { 1, 0, 0, 0 }, 0).empty());
        rig.runTo (35'000'000);
        CHECK (rig.desk->wire().size() == 5u);
    }
}

TEST_CASE ("mtc lane: the show held, nothing due past where it stands leaves and nothing is late; Play, a full frame at the next cycle on the new line")
{
    /*  PRD §3.34 (Pause / Play). The count stands at 100 ms of show time while
        the steady clock goes on: the lane must not run its line on past it and
        send what nobody hears, and after Play the line starts again where the
        count went on - 300 ms of wall time later - with a full frame, since a
        desk chasing the code has heard nothing meanwhile. */
    MtcRig rig;
    REQUIRE (rig.start (1, timecode::Rate::fps25, { 1, 0, 0, 0 }, 0).empty());
    rig.runTo (35'000'000);

    //  The way down begins at 40 ms; the count will stand at 4800, 100 ms.
    rig.outputs.feedClock (1920, 40'000'000, MtcRig::sampleRate, 4800);
    rig.runTo (300'000'000);

    std::size_t before = 0;

    for (const auto& sent : rig.desk->wire())
    {
        ++before;
        CHECK (sent.due < rig.momentOf (4800));
    }

    CHECK (before == 11u);                                      // the full frame and quarters 0 to 9: 0..90 ms
    CHECK (rig.outputs.timecodeLate() == 0u);

    //  Play at 300 ms: the count goes on from 4800. The next cycle is frame 4, 160 ms, 7680.
    rig.outputs.feedClock (4800, 300'000'000, MtcRig::sampleRate, -1);
    rig.runTo (400'000'000);

    const auto wire = rig.desk->wire();
    REQUIRE (wire.size() > before + 2);
    CHECK (wire[before].bytes == fullFrameOf ({ 1, 0, 0, 4 }, timecode::Rate::fps25));
    CHECK (wire[before].due == 300'000'000 + (7680 - 4800) * 1'000'000'000LL / MtcRig::sampleRate);
    CHECK (wire[before + 1].bytes == midi::Bytes { 0xF1, 0x04 });
    CHECK (rig.outputs.timecodeLate() == 0u);
}

TEST_CASE ("mtc lane: a quarter more than a quarter late is dropped and the code resumes at the next piece 0; a late full frame or a stall brings a full frame")
{
    const timecode::Label from { 1, 0, 0, 0 };

    {
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 0).empty());
        rig.pumpAt (0);
        rig.pumpAt (10'000'000);
        REQUIRE (rig.desk->wire().size() == 3u);

        //  5 ms late: sent, and counted - more than 2 ms.
        rig.pumpAt (25'000'000);
        REQUIRE (rig.desk->wire().size() == 4u);
        CHECK (rig.outputs.timecodeLate() == 1u);
        CHECK (std::abs (rig.outputs.timecodeWorstMs() - 5.0) < 0.001);

        /*  15 ms late, more than a quarter frame: dropped, and the code
            resumes at the next cycle after now - frame 2, 80 ms - with no full
            frame, the code simply picking up (AHQ). */
        rig.pumpAt (45'000'000);
        CHECK (rig.desk->wire().size() == 4u);
        CHECK (rig.outputs.timecodeLate() == 2u);
        CHECK (std::abs (rig.outputs.timecodeWorstMs() - 15.0) < 0.001);

        rig.runTo (79'900'000);
        CHECK (rig.desk->wire().size() == 4u);

        rig.runTo (80'000'000);
        const auto wire = rig.desk->wire();
        REQUIRE (wire.size() == 5u);
        CHECK (wire[4].bytes == midi::Bytes { 0xF1, 0x02 });    // piece 0 of the cycle on frame 2
        CHECK (wire[4].due == 80'000'000);
    }

    {
        //  THE FULL FRAME ITSELF LATE: the code still opens with one, a cycle on.
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 0).empty());
        rig.pumpAt (15'000'000);
        CHECK (rig.desk->wire().empty());
        CHECK (rig.outputs.timecodeLate() == 1u);

        rig.runTo (80'000'000);
        const auto wire = rig.desk->wire();
        REQUIRE (wire.size() == 2u);
        CHECK (wire[0].bytes == fullFrameOf ({ 1, 0, 0, 2 }, timecode::Rate::fps25));
        CHECK (wire[0].due == 80'000'000);
        CHECK (wire[1].bytes == midi::Bytes { 0xF1, 0x02 });
    }

    {
        //  A STALL of more than a quarter of a second: a full frame, as a receiver that lost lock wants.
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, from, 0).empty());
        rig.runTo (10'000'000);
        REQUIRE (rig.desk->wire().size() == 3u);

        rig.pumpAt (400'000'000);
        const auto wire = rig.desk->wire();
        REQUIRE (wire.size() == 5u);
        CHECK (wire[3].bytes == fullFrameOf ({ 1, 0, 0, 10 }, timecode::Rate::fps25));
        CHECK (wire[3].due == 400'000'000);
        CHECK (wire[4].bytes == midi::Bytes { 0xF1, 0x0A });
        CHECK (rig.outputs.timecodeLate() == 1u);
        CHECK (std::abs (rig.outputs.timecodeWorstMs() - 380.0) < 0.001);
    }
}

TEST_CASE ("mtc lane: a port with no device is no-port unless held; one unbound part way drops and counts, and the code runs on")
{
    {
        MtcRig rig;
        CHECK (rig.start (1, timecode::Rate::fps25, { 1, 0, 0, 0 }, 0, "PRT00009") == midi::sendError::noPort);
        CHECK (rig.start (2, timecode::Rate::fps25, { 1, 0, 0, 0 }, 0, "") == midi::sendError::noPort);

        //  HELD: taken - held is sent (AGG) - even with nothing behind the port.
        pair::Hold hold { true };
        rig.outputs.setHold (&hold);
        CHECK (rig.start (3, timecode::Rate::fps25, { 1, 0, 0, 0 }, 0, "PRT00009").empty());

        //  A surface's port passes the hold, so with nothing behind it, it is still no-port.
        rig.outputs.setSurfacePorts ({ "PRT00008" });
        CHECK (rig.start (4, timecode::Rate::fps25, { 1, 0, 0, 0 }, 0, "PRT00008") == midi::sendError::noPort);
    }

    {
        MtcRig rig;
        REQUIRE (rig.start (1, timecode::Rate::fps25, { 1, 0, 0, 0 }, 0).empty());
        rig.runTo (20'000'000);
        REQUIRE (rig.desk->wire().size() == 4u);

        rig.outputs.unbind ("PRT00001");
        rig.runTo (60'000'000);
        CHECK (rig.desk->wire().size() == 4u);
        CHECK (rig.outputs.timecodeLane().unsentCount() == 4u);    // quarters 3 to 6
        CHECK (rig.outputs.timecodeProgram() == 1u);

        //  Bound again: the code picks up where it has got to.
        rig.outputs.attach ("PRT00001", rig.desk);
        rig.runTo (100'000'000);
        const auto wire = rig.desk->wire();
        REQUIRE (wire.size() == 8u);
        CHECK (wire[4].bytes == midi::Bytes { 0xF1, static_cast<std::uint8_t> (0x70 | timecode::quarterNibble ({ 1, 0, 0, 0 }, timecode::Rate::fps25, 7)) });
        CHECK (wire[4].due == 70'000'000);
    }
}

TEST_CASE ("mtc lane: a quarter frame waits for a SysEx on its port to end, and never lands inside it")
{
    /*  THE PORT'S GATE (AHQ): the queue's thread holds it for the whole of a
        thirty-millisecond SysEx; the lane, its moment come, waits for it. F1
        is a System Common message: sent inside a SysEx, it would end it. */
    MtcRig rig;
    rig.desk->sysexMs = 30;
    rig.outputs.start();            // the queue's thread; the lane's is the test, on its hand clock

    REQUIRE (rig.start (1, timecode::Rate::fps25, { 1, 0, 0, 0 }, 0).empty());
    rig.pumpAt (0);
    REQUIRE (rig.desk->wire().size() == 2u);

    midi::Bytes dump (100, 0x10);
    dump.front() = 0xF0;
    dump.back() = 0xF7;
    REQUIRE (rig.outputs.sendForRun ("RUN00002", "PRT00001", dump).empty());

    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (5);

    while (! rig.desk->inSysex.load() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for (std::chrono::microseconds (200));

    REQUIRE (rig.desk->inSysex.load());

    const auto began = std::chrono::steady_clock::now();
    rig.pumpAt (10'000'000);                                    // quarter 1's moment, the dump on the port
    const auto waited = std::chrono::steady_clock::now() - began;

    rig.outputs.stop();

    CHECK (waited >= std::chrono::milliseconds (15));
    CHECK (rig.desk->runs() == std::vector<std::string> { "<F0", "F0>", "<F1", "F1>", "<SX", "SX>", "<F1", "F1>" });

    const auto wire = rig.desk->wire();
    REQUIRE (wire.size() == 4u);
    CHECK (wire[2].bytes == dump);
    CHECK (wire[3].bytes[0] == 0xF1);
    CHECK ((wire[3].bytes[1] >> 4) == 1);
}

TEST_CASE ("mtc lane: an MTC cue the Runner places reaches the port - the full frame, then the quarters, each at its moment")
{
    /*  TC.6 END TO END, short of a cable: the Runner's hook puts the cue on
        the real sender's lane - with no audio side, on the tick's own count
        at 960 samples a tick, the clock serve feeds the lane then - and the
        lane, pumped on the hand clock with that count fed 1:1, sends the full
        frame and the quarters MtcSchedule says, each at its sample's moment.
        Esc then ends the code at the frame boundary after the next message. */
    Engine engine;
    doc::ShowDocument document;
    cue::RunTable runs;
    cue::Focus focus;
    auto runIds = doc::IdRegistry::withSeed (63);
    cue::Runner runner { document, runs, runIds, focus };

    doc::registerDocumentCommands (engine.commands(), document);
    cue::registerCueCommands (engine.commands(), document, focus);
    cue::registerRunCommands (engine.commands(), runs);
    cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

    MtcRig rig;
    runner.setMidiSink (&rig.outputs);
    runner.setSamplesPerTick (960);

    const auto listId = document.createList ("Show").id;
    REQUIRE (document.setAttribute ("/godot/list/goDebounce", "0").ok);

    const auto port = document.createPort ("Desk");
    REQUIRE (port.ok);
    rig.outputs.attach (port.id, rig.desk);
    REQUIRE (document.setAttribute ("/godot/sync/mtcOut", port.id).ok);

    const auto cue = document.createCue (listId, 0, "timecode", {}, {},
                                         doc::ShowDocument::Attributes { { "format", "mtc" } });
    REQUIRE (cue.ok);

    //  Fired on tick 1, placed by the hook of tick 2 on (2 + 2) * 960.
    REQUIRE (engine.submit (origin::cli, "cue.fire", { osc::Value::string (cue.id) }));
    engine.processTick (1);
    runner.beforeTick (engine, 2);
    engine.processTick (2);

    REQUIRE (runs.all().size() == 1u);
    const auto runId = runs.all().front().id;
    CHECK (runs.all().front().state == cue::runState::playing);
    CHECK (runs.all().front().error.empty());
    CHECK (runs.all().front().startedAtTick == 2);

    const std::int64_t zero = 4 * 960;
    const timecode::Label from { 1, 0, 0, 0 };

    //  Nothing before the zero's moment, 80 ms on the line.
    rig.runTo (79'900'000);
    CHECK (rig.desk->wire().empty());

    rig.runTo (150'000'000);

    const auto wire = rig.desk->wire();
    const auto wanted = scheduleOf (timecode::Rate::fps25, from, zero, 150'000'000LL * 48 / 1'000'000);

    REQUIRE (wanted.size() == 9u);                  // the full frame, and a cycle of quarters
    REQUIRE (wire.size() == wanted.size());

    for (std::size_t n = 0; n < wire.size(); ++n)
    {
        INFO ("message " << n << ": " << hexOf (wire[n].bytes));
        CHECK (wire[n].bytes == bytesOf (wanted[n]));
        CHECK (wire[n].due == rig.momentOf (wanted[n].dueSample));
        CHECK (wire[n].at == wire[n].due);
    }

    CHECK (wire[0].bytes == midi::Bytes { 0xF0, 0x7F, 0x7F, 0x01, 0x01, 0x21, 0x00, 0x00, 0x00, 0xF7 });
    CHECK (wire[0].due == 80'000'000);
    CHECK (wire[1].bytes == midi::Bytes { 0xF1, 0x00 });
    CHECK (wire.back().due == 150'000'000);
    CHECK (rig.outputs.timecodeProgram() != 0u);

    /*  ESC: the run stopping on tick 3, ended by the sweep of tick 4, whose
        hook posts the stop - as soon as can be, so at the first frame
        boundary at or after the next message still to go, 160 ms, which is
        frame 2's: nothing more leaves. */
    REQUIRE (engine.submit (origin::cli, "run.stopAll", {}));
    runner.beforeTick (engine, 3);
    engine.processTick (3);
    runner.beforeTick (engine, 4);
    engine.processTick (4);

    CHECK (runs.find (runId)->state == cue::runState::done);

    rig.runTo (300'000'000);
    CHECK (rig.desk->wire().size() == wanted.size());
}

TEST_CASE ("mtc lane: its own thread on the real clock sends in order near each moment, and stops cleanly")
{
    /*  ~400 ms of real time. The bounds are loose and looser on CI, whose
        runners share their cores: the order is the claim, the punctuality
        only a sanity check (M63 measures it properly). */
    const auto onCi = juce::SystemStats::getEnvironmentVariable ("GITHUB_ACTIONS", {}) == "true";

    midi::MidiSender outputs;
    const auto desk = std::make_shared<TimedPort>();
    outputs.attach ("PRT00001", desk);
    outputs.start();

    const auto origin = steadyNow();

    outputs.feedClock (0, origin, 48000);
    REQUIRE (outputs.startTimecode ("RUN00001", "PRT00001", 7, timecode::Rate::fps25, 48000,
                                    timecode::frameOf ({ 1, 0, 0, 0 }, timecode::Rate::fps25), 4800).empty());

    for (int tick = 0; tick < 20; ++tick)
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (20));
        const auto now = steadyNow();
        outputs.feedClock ((now - origin) * 48 / 1'000'000, now, 48000);
    }

    outputs.stopTimecode (7, 0, false);
    std::this_thread::sleep_for (std::chrono::milliseconds (100));
    CHECK (outputs.timecodeProgram() == 0u);

    outputs.stop();

    const auto wire = desk->wire();
    REQUIRE (wire.size() >= 10u);
    CHECK (wire.front().bytes.size() == 10u);                   // a full frame first
    CHECK (std::llabs (wire.front().due - (origin + 100'000'000)) < 2'000'000);

    std::vector<std::int64_t> lateness;
    int expected = 0;

    for (std::size_t n = 1; n < wire.size(); ++n)
    {
        INFO ("message " << n << ": " << hexOf (wire[n].bytes));
        CHECK (wire[n].due >= wire[n - 1].due);
        CHECK (wire[n].at >= wire[n - 1].at);

        //  Pieces in order; a late one dropped starts again at piece 0 (or a full frame).
        if (wire[n].bytes.size() == 2u)
        {
            const auto piece = wire[n].bytes[1] >> 4;
            CHECK ((piece == expected || piece == 0));
            expected = (piece + 1) % 8;
        }
        else
        {
            expected = 0;
        }

        lateness.push_back (wire[n].at - wire[n].due);
    }

    std::sort (lateness.begin(), lateness.end());
    const auto median = lateness[lateness.size() / 2];
    INFO ("median " << median << " ns, worst " << lateness.back() << " ns");
    CHECK (median < (onCi ? 20'000'000 : 3'000'000));
    CHECK (lateness.back() < (onCi ? 200'000'000 : 30'000'000));
}

TEST_CASE ("midi render: a port's messages written one a line, when they left, when they were due, their bytes")
{
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("godot-midi-render-" + juce::String (juce::Random::getSystemRandom().nextInt64()) + ".txt");

    {
        midi::RenderOutput render { file.getFullPathName().toStdString() };
        REQUIRE (render.isOpen());

        render.sendNow ({ 0x90, 0x3C, 0x64 });
        render.sendWithDue ({ 0xF1, 0x12 }, 123'456'789);
        render.finish();
    }

    {
        juce::StringArray lines;
        lines.addLines (file.loadFileAsString());
        lines.removeEmptyStrings();
        REQUIRE (lines.size() == 2);

        const auto first = juce::StringArray::fromTokens (lines[0], " ", "");
        REQUIRE (first.size() == 5);
        CHECK (first[0].getLargeIntValue() > 0);
        CHECK (first[1] == "0");
        CHECK (first[2] == "90");
        CHECK (first[3] == "3C");
        CHECK (first[4] == "64");

        const auto second = juce::StringArray::fromTokens (lines[1], " ", "");
        REQUIRE (second.size() == 4);
        CHECK (second[1] == "123456789");
        CHECK (second[2] == "F1");
        CHECK (second[3] == "12");
    }

    file.deleteFile();
}

//==============================================================================
/*  MIDI TIME CODE COMING IN (namespace draft §60, TG.4; AIL, AIM, AIR, AIZ):
    the reader that turns quarter frames and full frames into observations -
    this frame, at this moment, this way, at this rate - the inbox that takes
    them off the input before anything else on the port sees them, the port's
    `rx`, the arrival stamp, and `--midi-play`.

    THE SENDING SIDE IS THE REFERENCE. Go.dot's own MtcCursor (TC.2) says what
    each message is and on which sample it is due; the reader must read what
    it sends, as it must read any sender. Arrivals are those due samples on a
    made-up clock - sample `s` at `base + s / 48000` seconds - and the reader's
    clock line is fed pairs on the same line, so a piece's sample can be held
    to the sample it was due on. */
#include <wfg/engine/midi/MidiPlay.h>
#include <wfg/engine/midi/MtcInbox.h>
#include <wfg/engine/timecode/MtcReader.h>

namespace
{
    constexpr std::int64_t mtcInBase = 1'000'000'000'000;      // a thousand seconds into the machine's day

    //  The 1:1 line: sample `s` at 48 kHz is this many nanoseconds past the base.
    std::int64_t nanosOfSample (std::int64_t sample)
    {
        return mtcInBase + static_cast<std::int64_t> (std::llround (static_cast<double> (sample) * 1.0e9 / 48000.0));
    }

    //  What the reader must say of one message the cursor sent.
    struct Expected
    {
        std::int64_t frame = 0;
        int quarter = 0;
        bool locate = false;
        std::int64_t arrival = 0;
        std::int64_t sample = 0;
    };

    //  One message as it arrives: its bytes, its moment, and what it must be read as.
    struct Arrival
    {
        midi::Bytes bytes;
        std::int64_t nanos = 0;
        Expected expected;
    };

    /*  `count` messages a cursor sends from `from` at `rate`, zero on sample
        `zero`, each with what it says: the frame and quarter it was sent on
        (a full frame, the frame it names, standing). */
    std::vector<Arrival> mtcArrivals (timecode::Rate rate, const timecode::Label& from, std::int64_t zero, int count)
    {
        const auto first = timecode::frameOf (from, rate);
        const auto day = timecode::framesPerDay (rate);
        timecode::MtcCursor cursor { rate, 48000, first, zero };
        std::vector<Arrival> out;

        for (int n = 0; n < count; ++n)
        {
            const auto message = cursor.next();
            const auto quarter = cursor.quarter();

            Arrival arrival;
            arrival.bytes = { message.bytes.begin(), message.bytes.begin() + message.size };
            arrival.nanos = nanosOfSample (message.dueSample);
            arrival.expected.locate = message.isFullFrame();
            arrival.expected.frame = (first + quarter / timecode::mtcQuartersPerFrame) % day;
            arrival.expected.quarter = message.isFullFrame() ? 0 : static_cast<int> (quarter % timecode::mtcQuartersPerFrame);
            arrival.expected.arrival = arrival.nanos;
            arrival.expected.sample = message.dueSample;
            out.push_back (std::move (arrival));
            cursor.advance();
        }

        return out;
    }

    //  A reader on the 1:1 line, fed everything in order.
    std::vector<timecode::MtcObservation> readAll (timecode::MtcReader& reader, const std::vector<Arrival>& arrivals)
    {
        reader.feedClock (0, nanosOfSample (0), 48000);
        reader.feedClock (480000, nanosOfSample (480000), 48000);

        std::vector<timecode::MtcObservation> seen;

        for (const auto& arrival : arrivals)
            reader.read (arrival.bytes.data(), arrival.bytes.size(), arrival.nanos, seen);

        return seen;
    }

    void checkSeen (const std::vector<timecode::MtcObservation>& seen, const std::vector<Expected>& wanted,
                    timecode::Rate rate, bool reverse)
    {
        REQUIRE (seen.size() == wanted.size());

        for (std::size_t n = 0; n < seen.size(); ++n)
        {
            INFO ("observation " << n << " of " << seen.size() << ", " << timecode::wordOf (rate));
            CHECK (seen[n].frame == wanted[n].frame);
            CHECK (seen[n].quarter == wanted[n].quarter);
            CHECK (seen[n].locate == wanted[n].locate);
            CHECK (seen[n].reverse == (reverse && ! wanted[n].locate));
            CHECK (seen[n].rateCode == timecode::mtcCodeOf (rate));
            CHECK (seen[n].label == timecode::labelOf (wanted[n].frame, timecode::rateOfMtcCode (seen[n].rateCode)));
            CHECK (seen[n].arrivalNanos == wanted[n].arrival);
            CHECK (std::llabs (seen[n].sample - wanted[n].sample) <= 1);
        }
    }

    std::vector<Expected> expectationsOf (const std::vector<Arrival>& arrivals)
    {
        std::vector<Expected> out;

        for (const auto& arrival : arrivals)
            out.push_back (arrival.expected);

        return out;
    }

    constexpr std::array<timecode::Rate, 6> everyRate { timecode::Rate::fps23976, timecode::Rate::fps24, timecode::Rate::fps25,
                                                        timecode::Rate::fps2997df, timecode::Rate::fps2997, timecode::Rate::fps30 };
}

TEST_CASE ("mtc in: what Go.dot's own cursor sends is read back at every rate - each piece's frame and quarter, at its moment, the rate's code")
{
    /*  Three seconds from 00:00:59:10 - across a minute, which drops two
        labels at 29.97 drop-frame - and at 25 from 23:59:59:10, across
        midnight. A full frame first (a locate), then every piece of every
        whole cycle, in the order sent. 23.976 and 29.97 non-drop come as 24
        and 30 (AIL): the code cannot say otherwise, and their labels count
        alike. */
    for (const auto rate : everyRate)
    {
        const auto arrivals = mtcArrivals (rate, { 0, 0, 59, 10 }, 4800, 1 + 8 * 45);

        timecode::MtcReader reader;
        const auto seen = readAll (reader, arrivals);

        checkSeen (seen, expectationsOf (arrivals), rate, false);
        CHECK (reader.cyclesRead() == 45u);
        CHECK (reader.cyclesBroken() == 0u);
    }

    const auto midnight = mtcArrivals (timecode::Rate::fps25, { 23, 59, 59, 10 }, 0, 1 + 8 * 20);
    timecode::MtcReader reader;
    const auto seen = readAll (reader, midnight);
    checkSeen (seen, expectationsOf (midnight), timecode::Rate::fps25, false);

    //  Past midnight: frame 0 onwards, never a frame of a day and more.
    CHECK (seen.back().frame < 40);
    CHECK (seen.back().label.hours == 0);
}

TEST_CASE ("mtc in: a code running backwards is read with its pieces descending, reverse set, its frames descending")
{
    /*  The cursor's stream played backwards in time: the pieces arrive 7 to
        0, each at the mirror of its moment, and each still stands where it
        was sent - the frames come out descending, the same frames and
        quarters as forwards. */
    for (const auto rate : { timecode::Rate::fps25, timecode::Rate::fps2997df, timecode::Rate::fps24 })
    {
        auto forwards = mtcArrivals (rate, { 1, 0, 0, 0 }, 0, 1 + 8 * 12);
        forwards.erase (forwards.begin());                     // no full frame in a tape played backwards

        const auto last = forwards.back().expected.sample;
        std::vector<Arrival> backwards (forwards.rbegin(), forwards.rend());

        for (auto& arrival : backwards)
        {
            const auto mirrored = last - arrival.expected.sample;
            arrival.nanos = nanosOfSample (mirrored);
            arrival.expected.arrival = arrival.nanos;
            arrival.expected.sample = mirrored;
        }

        timecode::MtcReader reader;
        const auto seen = readAll (reader, backwards);

        checkSeen (seen, expectationsOf (backwards), rate, true);

        for (std::size_t n = 1; n < seen.size(); ++n)
        {
            const auto before = seen[n - 1].frame * 4 + seen[n - 1].quarter;
            const auto now = seen[n].frame * 4 + seen[n].quarter;
            CHECK (now == before - 1);
        }
    }
}

TEST_CASE ("mtc in: a full frame mid-stream is a locate, standing, and the quarter frames after it read from the new frame")
{
    /*  Five whole cycles from 01:00:00:00 and three pieces of a sixth, then
        a jump: a full frame for 02:00:00:00 and the code from there. The
        part-read cycle says nothing - its pieces belong to before the jump -
        and is not counted broken: a locate is the code saying where it is. */
    const auto rate = timecode::Rate::fps25;
    auto before = mtcArrivals (rate, { 1, 0, 0, 0 }, 0, 1 + 8 * 5 + 3);
    const auto after = mtcArrivals (rate, { 2, 0, 0, 0 }, 48000, 1 + 8 * 6);

    std::vector<Expected> wanted;

    for (std::size_t n = 0; n < 1 + 8 * 5; ++n)
        wanted.push_back (before[n].expected);

    for (const auto& arrival : after)
        wanted.push_back (arrival.expected);

    before.insert (before.end(), after.begin(), after.end());

    timecode::MtcReader reader;
    const auto seen = readAll (reader, before);

    checkSeen (seen, wanted, rate, false);
    CHECK (reader.cyclesBroken() == 0u);

    //  The locate: standing on 02:00:00:00, no direction, on the sample the full frame came on.
    const auto locate = std::find_if (seen.begin() + 1, seen.end(), [] (const auto& one) { return one.locate; });
    REQUIRE (locate != seen.end());
    CHECK ((locate->label == timecode::Label { 2, 0, 0, 0 }));
    CHECK (locate->quarter == 0);
    CHECK (! locate->reverse);
    CHECK (locate->sample == 48000);

    //  And what follows it is the new code, from its own frame.
    CHECK ((locate + 1)->frame == timecode::frameOf ({ 2, 0, 0, 0 }, rate));
    CHECK ((locate + 1)->quarter == 0);
}

TEST_CASE ("mtc in: a cycle with a piece missing says nothing and the reader resyncs at the next piece 0; a duplicate and a pause do the same")
{
    const auto rate = timecode::Rate::fps30;
    const auto whole = mtcArrivals (rate, { 0, 10, 0, 0 }, 0, 1 + 8 * 8);

    //  Piece 3 of cycle 2 lost (message 1 + 16 + 3).
    {
        auto broken = whole;
        broken.erase (broken.begin() + 1 + 16 + 3);

        std::vector<Expected> wanted;

        for (std::size_t n = 0; n < whole.size(); ++n)
            if (n < 1 + 16 || n >= 1 + 24)
                wanted.push_back (whole[n].expected);

        timecode::MtcReader reader;
        checkSeen (readAll (reader, broken), wanted, rate, false);
        CHECK (reader.cyclesBroken() == 1u);
        CHECK (reader.cyclesRead() == 7u);
    }

    //  Piece 5 of cycle 4 sent twice.
    {
        auto doubled = whole;
        doubled.insert (doubled.begin() + 1 + 32 + 5, whole[1 + 32 + 5]);

        std::vector<Expected> wanted;

        for (std::size_t n = 0; n < whole.size(); ++n)
            if (n < 1 + 32 || n >= 1 + 40)
                wanted.push_back (whole[n].expected);

        timecode::MtcReader reader;
        checkSeen (readAll (reader, doubled), wanted, rate, false);
        CHECK (reader.cyclesBroken() == 1u);
    }

    //  A pause of half a second inside cycle 3, the code going on where it was: not a cycle.
    {
        auto paused = whole;

        for (std::size_t n = 1 + 24 + 4; n < paused.size(); ++n)
        {
            paused[n].nanos += 500'000'000;
            paused[n].expected.arrival = paused[n].nanos;
            paused[n].expected.sample += 24000;
        }

        std::vector<Expected> wanted;

        for (std::size_t n = 0; n < paused.size(); ++n)
            if (n < 1 + 24 || n >= 1 + 32)
                wanted.push_back (paused[n].expected);

        timecode::MtcReader reader;
        checkSeen (readAll (reader, paused), wanted, rate, false);
        CHECK (reader.cyclesBroken() == 1u);
    }
}

TEST_CASE ("mtc in: a code joined part way through a cycle is read from the next whole one")
{
    const auto rate = timecode::Rate::fps24;
    const auto whole = mtcArrivals (rate, { 0, 0, 10, 0 }, 0, 1 + 8 * 4);

    //  From piece 5 of the first cycle, no full frame: nothing until cycle 1 is whole.
    const std::vector<Arrival> joined (whole.begin() + 1 + 5, whole.end());
    std::vector<Expected> wanted;

    for (std::size_t n = 1 + 8; n < whole.size(); ++n)
        wanted.push_back (whole[n].expected);

    timecode::MtcReader reader;
    const auto seen = readAll (reader, joined);
    checkSeen (seen, wanted, rate, false);
    CHECK (reader.cyclesBroken() == 0u);
    CHECK (seen.front().frame == timecode::frameOf ({ 0, 0, 10, 2 }, rate));

    //  Backwards from piece 3 of the last cycle: nothing until a piece 7 begins one.
    const std::vector<Arrival> backwards (whole.rbegin(), whole.rend() - 1);
    const std::vector<Arrival> joinedBack (backwards.begin() + 4, backwards.end());

    timecode::MtcReader backReader;
    const auto seenBack = readAll (backReader, joinedBack);
    REQUIRE (seenBack.size() == 8u * 3);                       // cycles 2, 1 and 0, each read from its 7
    CHECK (seenBack.front().reverse);
    CHECK (seenBack.front().frame == timecode::frameOf ({ 0, 0, 10, 5 }, rate));
    CHECK (seenBack.front().quarter == 3);
    CHECK (backReader.cyclesBroken() == 0u);
}

TEST_CASE ("mtc in: a SysEx that is not a full frame, a note and a clock between the pieces are ignored and break nothing")
{
    const auto rate = timecode::Rate::fps25;
    const auto whole = mtcArrivals (rate, { 10, 20, 30, 0 }, 0, 1 + 8 * 5);

    const std::vector<midi::Bytes> noise {
        { 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 },                                                    // an identity request
        { 0xF0, 0x7F, 0x7F, 0x01, 0x02, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0xF7 },    // MTC's user bits
        { 0xF0, 0x7F, 0x7F, 0x01, 0x01, 0x18, 0x00, 0x00, 0x00, 0xF7 },                            // hour 24: no such frame
        { 0xF0, 0x7F, 0x7F, 0x01, 0x01, 0x40, 0x01, 0x00, 0x00, 0xF7 },                            // 00:01:00:00 at 29.97 drop: a name it drops
        { 0xF0, 0x7F, 0x7F, 0x01, 0x01, 0x20, 0x00, 0x00, 0x1B, 0xF7 },                            // frame 27 at 25
        { 0xF0, 0x7F, 0x7F, 0x01, 0x01, 0x20, 0x3C, 0x00, 0x00, 0xF7 },                            // minute 60
        { 0x90, 0x3C, 0x64 },                                                                      // a note
        { 0xF8 },                                                                                  // a clock
        { 0xF1 },                                                                                  // a quarter frame cut short
        { 0xF1, 0x80 },                                                                            // one whose data byte is not data
    };

    std::vector<Arrival> noisy;

    for (std::size_t n = 0; n < whole.size(); ++n)
    {
        noisy.push_back (whole[n]);

        Arrival extra;
        extra.bytes = noise[n % noise.size()];
        extra.nanos = whole[n].nanos + 1000;
        noisy.push_back (extra);
    }

    timecode::MtcReader reader;
    checkSeen (readAll (reader, noisy), expectationsOf (whole), rate, false);
    CHECK (reader.cyclesBroken() == 0u);

    /*  AND A WHOLE CYCLE NAMING A FRAME ITS RATE DOES NOT HAVE - frame 26 at
        25 - is no observation, and counted broken: a sender to disbelieve,
        not a label to round up. */
    timecode::MtcReader strict;
    std::vector<timecode::MtcObservation> seen;
    const std::array<std::uint8_t, 8> pieces { 0x0A, 0x11, 0x20, 0x30, 0x40, 0x50, 0x60, 0x72 };

    for (std::size_t p = 0; p < pieces.size(); ++p)
    {
        const std::array<std::uint8_t, 2> quarter { 0xF1, pieces[p] };
        strict.read (quarter.data(), quarter.size(), mtcInBase + static_cast<std::int64_t> (p) * 10'000'000, seen);
    }

    CHECK (seen.empty());
    CHECK (strict.cyclesRead() == 0u);
    CHECK (strict.cyclesBroken() == 1u);
}

TEST_CASE ("mtc in: observations' samples follow the clock line fed, 1:1 and with Go.dot's clock 50 ppm fast")
{
    /*  Ten seconds at 25. The code's own moments are the steady clock's;
        Go.dot's samples run `ppm` fast against it, and the reader's line is
        fed the tick's pair every 20 ms - before the pieces that arrived since
        the last tick are read, as serve's hook does - so each piece's sample
        is the line's, read back for a moment up to a tick old. */
    for (const auto ppm : { 0.0, 50.0 })
    {
        INFO (ppm << " ppm");

        const auto goDotSample = [ppm] (std::int64_t nanos)
        {
            return static_cast<double> (nanos - mtcInBase) * 48000.0e-9 * (1.0 + ppm * 1.0e-6);
        };

        const auto arrivals = mtcArrivals (timecode::Rate::fps25, { 1, 0, 0, 0 }, 0, 1 + 8 * 125);

        timecode::MtcReader reader;
        std::vector<timecode::MtcObservation> seen;
        std::size_t next = 0;

        for (std::int64_t tick = mtcInBase; next < arrivals.size(); tick += 20'000'000)
        {
            reader.feedClock (static_cast<std::int64_t> (std::llround (goDotSample (tick))), tick, 48000);

            for (; next < arrivals.size() && arrivals[next].nanos <= tick; ++next)
                reader.read (arrivals[next].bytes.data(), arrivals[next].bytes.size(), arrivals[next].nanos, seen);
        }

        REQUIRE (seen.size() == arrivals.size());

        double worst = 0.0;

        for (const auto& one : seen)
            if (one.arrivalNanos > mtcInBase + 2'000'000'000)
                worst = std::max (worst, std::abs (static_cast<double> (one.sample) - goDotSample (one.arrivalNanos)));

        INFO ("worst " << worst << " samples");
        CHECK (worst <= (ppm > 0.0 ? 2.0 : 1.0));
    }
}

TEST_CASE ("mtc in: a count the engine moved and says so is followed at once; one the reader finds moved for itself is held two seconds first")
{
    /*  Three seconds of pairs every 20 ms on the 1:1 line, then Go.dot's count
        ten seconds back - an interface opened again, the session's clock
        rebased (TG.11's faults, part 2: serve tells the reader through the flag
        the clock triggers forget by). */
    constexpr std::int64_t moved = 480'000;
    constexpr std::int64_t zero = 10'000'000;

    const auto settle = [] (timecode::MtcReader& reader)
    {
        for (std::int64_t ms = 0; ms <= 3000; ms += 20)
            reader.feedClock (zero + ms * 48, mtcInBase + ms * 1'000'000, 48000);

        CHECK (reader.sampleAt (mtcInBase + 3'000'000'000) == zero + 144'000);
    };

    //  Told: the next pair starts the line, and a moment just after it is on the new count.
    timecode::MtcReader told;
    settle (told);
    told.forgetClock();
    told.feedClock (zero + 3020 * 48 - moved, mtcInBase + 3'020'000'000, 48000);
    CHECK (std::llabs (told.sampleAt (mtcInBase + 3'030'000'000) - (zero + 3030 * 48 - moved)) <= 1);

    //  Untold: a slip, which a late count looks like, held two seconds on the old line, then followed.
    timecode::MtcReader untold;
    settle (untold);
    std::int64_t followedAt = 0;

    for (std::int64_t ms = 3020; ms <= 6000 && followedAt == 0; ms += 20)
    {
        untold.feedClock (zero + ms * 48 - moved, mtcInBase + ms * 1'000'000, 48000);

        if (std::llabs (untold.sampleAt (mtcInBase + ms * 1'000'000) - (zero + ms * 48 - moved)) <= 1)
            followedAt = ms;
    }

    INFO ("followed at " << followedAt << " ms");
    CHECK (followedAt >= 3020 + 2000);
    CHECK (followedAt <= 3020 + 2200);
}

TEST_CASE ("mtc in: quarter frames and full frames on sync/mtcIn are taken into the inbox before a surface's consumer; other ports and messages go on as before")
{
    Engine engine;
    midi::MidiInputs inputs;
    inputs.sendTo (engine);

    std::vector<std::pair<std::string, midi::Bytes>> consumed;

    //  A consumer that claims everything on the MTC port, as a surface claims its own.
    inputs.setConsumer ([&consumed] (const std::string& portId, const midi::Bytes& message)
                        {
                            consumed.push_back ({ portId, message });
                            return portId == "PRTMTC01";
                        });

    const midi::Bytes quarter { 0xF1, 0x23 };
    const midi::Bytes full { 0xF0, 0x7F, 0x7F, 0x01, 0x01, 0x21, 0x00, 0x00, 0x00, 0xF7 };
    const midi::Bytes otherSysex { 0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7 };
    const midi::Bytes note { 0x90, 0x3C, 0x64 };

    //  No port named yet: nothing taken, and the consumer sees all.
    inputs.inject ("PRTMTC01", quarter, 10);
    std::vector<midi::MtcEntry> taken;
    inputs.mtcInbox().takeAll (taken);
    CHECK (taken.empty());
    CHECK (consumed.size() == 1u);
    consumed.clear();

    inputs.listenForMtcOn ("PRTMTC01");

    inputs.inject ("PRTMTC01", quarter, 100);
    inputs.inject ("PRTMTC01", full, 200);
    inputs.inject ("PRTMTC01", otherSysex, 300);
    inputs.inject ("PRTMTC01", note, 400);
    inputs.inject ("PRTOTHER", quarter, 500);
    inputs.inject ("PRTOTHER", full, 600);

    inputs.mtcInbox().takeAll (taken);
    REQUIRE (taken.size() == 2u);
    CHECK (taken[0].portId == "PRTMTC01");
    CHECK (taken[0].size == 2u);
    CHECK (taken[0].bytes[0] == 0xF1);
    CHECK (taken[0].bytes[1] == 0x23);
    CHECK (taken[0].arrivalNanos == 100);
    CHECK (taken[1].size == 10u);
    CHECK (taken[1].bytes[5] == 0x21);
    CHECK (taken[1].arrivalNanos == 200);

    //  The surface never saw the code on its port; it saw the rest, and every other port's.
    REQUIRE (consumed.size() == 4u);
    CHECK (consumed[0].second == otherSysex);
    CHECK (consumed[1].second == note);
    CHECK (consumed[2].first == "PRTOTHER");
    CHECK (consumed[3].first == "PRTOTHER");

    //  The triggers' road is untouched: nothing reached the engine's queue.
    const auto result = engine.processTick (1);
    CHECK (result.applied + result.rejected + result.dropped == 0u);

    //  Named away: nothing more taken.
    inputs.listenForMtcOn ({});
    inputs.inject ("PRTMTC01", quarter, 700);
    inputs.mtcInbox().takeAll (taken);
    CHECK (taken.empty());
}

TEST_CASE ("mtc in: a full inbox drops the oldest and counts each one")
{
    midi::MtcInbox inbox;
    const std::array<std::uint8_t, 2> quarter { 0xF1, 0x00 };

    for (std::size_t n = 0; n < midi::MtcInbox::capacity + 5; ++n)
        inbox.push ("PRTMTC01", quarter.data(), quarter.size(), static_cast<std::int64_t> (n));

    CHECK (inbox.droppedCount() == 5u);

    std::vector<midi::MtcEntry> taken;
    taken.reserve (midi::MtcInbox::capacity);
    inbox.takeAll (taken);

    REQUIRE (taken.size() == midi::MtcInbox::capacity);
    CHECK (taken.front().arrivalNanos == 5);
    CHECK (taken.back().arrivalNanos == static_cast<std::int64_t> (midi::MtcInbox::capacity + 4));

    //  What was taken is gone; a message longer than a full frame is never kept.
    inbox.takeAll (taken);
    CHECK (taken.empty());

    const std::array<std::uint8_t, 11> tooLong {};
    inbox.push ("PRTMTC01", tooLong.data(), tooLong.size(), 1);
    inbox.takeAll (taken);
    CHECK (taken.empty());
}

TEST_CASE ("mtc in: the code is read only while the port's rx is on; off, it is taken and dropped; on again, read")
{
    doc::ShowDocument document;
    const auto port = document.createPort ("Timecode in").id;
    const auto other = document.createPort ("Desk").id;

    midi::MidiInputs inputs;
    midi::MtcInput input;

    //  What serve's hook does at each show revision.
    const auto retell = [&]
    {
        const auto setting = midi::mtcInOf (document);
        inputs.listenForMtcOn (setting.port);
        input.configure (setting);
    };

    //  Nothing named: none.
    retell();
    CHECK (input.setting().port.empty());
    CHECK (! input.setting().listening);

    REQUIRE (document.setAttribute ("/godot/sync/mtcIn", port).ok);
    retell();
    CHECK (input.setting().port == port);
    CHECK (input.setting().listening);

    const auto cycles = mtcArrivals (timecode::Rate::fps25, { 1, 0, 0, 0 }, 0, 1 + 8 * 2);
    const auto play = [&] (std::size_t from, std::size_t to)
    {
        for (auto n = from; n < to; ++n)
            inputs.inject (port, cycles[n].bytes, cycles[n].nanos);
    };

    input.feedClock (0, nanosOfSample (0), 48000);

    play (0, 1 + 8);
    input.drain (inputs.mtcInbox());
    REQUIRE (input.observations().size() == 9u);
    CHECK (input.observations().front().locate);
    CHECK (std::llabs (input.observations().back().sample - cycles[8].expected.sample) <= 1);

    //  rx off: taken off the input, and read by nobody.
    REQUIRE (document.setAttribute ("/godot/port/" + port + "/rx", "false").ok);
    retell();
    CHECK (! input.setting().listening);

    play (1 + 8, 1 + 16);
    input.drain (inputs.mtcInbox());
    CHECK (input.observations().empty());
    CHECK (input.ignoredCount() == 8u);

    //  On again: read from what comes now - what came while it was off is not read late.
    REQUIRE (document.setAttribute ("/godot/port/" + port + "/rx", "true").ok);
    retell();
    CHECK (input.setting().listening);

    const auto more = mtcArrivals (timecode::Rate::fps25, { 1, 0, 0, 4 }, 7680, 1 + 8);

    for (const auto& arrival : more)
        inputs.inject (port, arrival.bytes, arrival.nanos);

    input.drain (inputs.mtcInbox());
    REQUIRE (input.observations().size() == 9u);                  // a full frame, then a whole cycle
    CHECK (input.observations().front().locate);
    CHECK (input.observations().back().frame == timecode::frameOf ({ 1, 0, 0, 5 }, timecode::Rate::fps25));
    CHECK (input.readCount() == 9u + 9u);

    //  Another port named: its own rx, and the first port's code no longer read.
    REQUIRE (document.setAttribute ("/godot/sync/mtcIn", other).ok);
    retell();
    CHECK (input.setting().port == other);
    CHECK (input.setting().listening);

    play (0, 1 + 8);
    input.drain (inputs.mtcInbox());
    CHECK (input.observations().empty());
}

TEST_CASE ("mtc in: inject keeps the arrival it is given, and without one stamps now; JUCE's hold is taken off, within 0 and 100 ms")
{
    midi::MidiInputs inputs;
    inputs.listenForMtcOn ("PRTMTC01");

    inputs.inject ("PRTMTC01", { 0xF1, 0x00 }, 123'456'789);

    const auto before = midi::steadyNanosNow();
    inputs.inject ("PRTMTC01", { 0xF1, 0x10 });
    const auto after = midi::steadyNanosNow();

    std::vector<midi::MtcEntry> taken;
    inputs.mtcInbox().takeAll (taken);
    REQUIRE (taken.size() == 2u);
    CHECK (taken[0].arrivalNanos == 123'456'789);
    CHECK (taken[1].arrivalNanos >= before);
    CHECK (taken[1].arrivalNanos <= after);

    //  The stamp: the steady reading, less JUCE's counter now less the message's own stamp.
    CHECK (midi::arrivalStamp (10'000'000'000, 5000.0, 4.997) == 10'000'000'000 - 3'000'000);
    CHECK (midi::arrivalStamp (10'000'000'000, 5000.0, 5.0) == 10'000'000'000);
    CHECK (midi::arrivalStamp (10'000'000'000, 5000.0, 5.002) == 10'000'000'000);             // a stamp ahead of now
    CHECK (midi::arrivalStamp (10'000'000'000, 5000.0, 4.5) == 10'000'000'000 - 100'000'000);  // held more than 100 ms
    CHECK (midi::arrivalStamp (10'000'000'000, 5000.0, 1.0e9) == 10'000'000'000);             // a stamp that is no time
}

TEST_CASE ("mtc in: a render file is read line by line - its moments, its bytes - and a line that is not one is refused by number")
{
    std::string why;

    const auto lines = midi::parseRender ("100 0 90 3C 64\r\n\n  200 250 F1 12\n300 0 f0 7f 7f 01 01 00 00 00 00 f7\n", why);
    REQUIRE (lines.has_value());
    REQUIRE (lines->size() == 3u);
    CHECK ((*lines)[0].moment == 100);
    CHECK (((*lines)[0].bytes == midi::Bytes { 0x90, 0x3C, 0x64 }));
    CHECK ((*lines)[1].moment == 250);                          // its due, not when it left
    CHECK ((*lines)[2].moment == 300);
    CHECK ((*lines)[2].bytes.size() == 10u);

    CHECK ((midi::offsetsOf (*lines) == std::vector<std::int64_t> { 0, 150, 200 }));
    CHECK (midi::loopGapOf (*lines) == 50);

    //  Moments that step back play in their order, at once.
    const std::vector<midi::PlayLine> stepBack { { 500, { 0xF8 } }, { 400, { 0xF8 } }, { 450, { 0xF8 } } };
    CHECK ((midi::offsetsOf (stepBack) == std::vector<std::int64_t> { 0, 0, 50 }));
    CHECK (midi::loopGapOf ({ { 7, { 0xF8 } } }) == 1'000'000'000);

    CHECK (! midi::parseRender ("1 2\n", why).has_value());
    CHECK (why.find ("line 1") != std::string::npos);
    CHECK (! midi::parseRender ("1 2 F1 00\n1 2 F1 ZZ\n", why).has_value());
    CHECK (why.find ("line 2") != std::string::npos);
    CHECK (why.find ("ZZ") != std::string::npos);
    CHECK (! midi::parseRender ("1,5 2 F1\n", why).has_value());
    CHECK (! midi::parseRender ("1 2 1F1\n", why).has_value());

    CHECK (! midi::loadRender ("no such render, surely.txt", why).has_value());
    CHECK (why.find ("does not exist") != std::string::npos);
}

TEST_CASE ("mtc in: --midi-play plays a render file into a port's input, in order, at about its spacing, and loops when asked")
{
    /*  Real threads on the real clock: the order is the claim, the spacing a
        sanity check with loose bounds, looser on CI, whose runners share
        their cores. LATE IS COUNTED FROM THE FIRST LINE'S ARRIVAL, early from
        before start(): the play takes its own start when its thread first
        runs, and a loaded runner can keep a new thread off a core for a fifth
        of a second (195 ms on Windows CI, 2026-10-15) - a wait that moves
        every line alike and says nothing of the spacing. The start has a bound
        of its own, generous: the first line is played at once, not at a gap. */
    const auto onCi = juce::SystemStats::getEnvironmentVariable ("GITHUB_ACTIONS", {}) == "true";
    const std::int64_t slack = onCi ? 150'000'000 : 15'000'000;
    const std::int64_t startSlack = onCi ? 1'000'000'000 : 100'000'000;

    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("godot-midi-play-" + juce::String (juce::Random::getSystemRandom().nextInt64()) + ".txt");

    //  Six quarter frames 20 ms apart; the fourth a queue's line, due nought, timed by when it left.
    juce::String text;

    for (int n = 0; n < 6; ++n)
    {
        const auto moment = 5'000'000'000LL + n * 20'000'000LL;
        const auto due = n == 3 ? 0LL : moment;
        text << juce::String (n == 3 ? moment : moment + 300'000) << " " << juce::String (due) << " F1 "
             << juce::String::toHexString (n << 4).paddedLeft ('0', 2).toUpperCase() << "\n";
    }

    REQUIRE (file.replaceWithText (text));

    std::string why;
    const auto lines = midi::loadRender (file.getFullPathName().toStdString(), why);
    INFO (why);
    REQUIRE (lines.has_value());
    REQUIRE (lines->size() == 6u);

    midi::MidiInputs inputs;
    inputs.listenForMtcOn ("PRTMTC01");

    const auto inject = [&inputs] (const midi::Bytes& bytes, std::int64_t at) { inputs.inject ("PRTMTC01", bytes, at); };

    {
        const auto began = midi::steadyNanosNow();
        midi::MidiPlayer player { *lines, false, inject };
        player.start();

        for (int wait = 0; wait < 400 && ! player.finished(); ++wait)
            std::this_thread::sleep_for (std::chrono::milliseconds (5));

        REQUIRE (player.finished());
        CHECK (player.playedCount() == 6u);

        std::vector<midi::MtcEntry> taken;
        inputs.mtcInbox().takeAll (taken);
        REQUIRE (taken.size() == 6u);
        CHECK (taken.front().arrivalNanos - began <= startSlack);    // the first line at once

        for (std::size_t n = 0; n < taken.size(); ++n)
        {
            INFO ("line " << n);
            CHECK (taken[n].bytes[1] == static_cast<std::uint8_t> (n << 4));

            //  Never before its moment - the play began after `began` - and not long after the first line's.
            const auto wanted = static_cast<std::int64_t> (n) * 20'000'000;
            CHECK (taken[n].arrivalNanos - began >= wanted);
            CHECK (taken[n].arrivalNanos - taken.front().arrivalNanos <= wanted + slack);
        }
    }

    {
        const auto began = midi::steadyNanosNow();
        midi::MidiPlayer looped { *lines, true, inject };
        looped.start();

        for (int wait = 0; wait < 400 && looped.playedCount() < 15; ++wait)
            std::this_thread::sleep_for (std::chrono::milliseconds (5));

        looped.stop();
        CHECK (! looped.finished());

        std::vector<midi::MtcEntry> taken;
        inputs.mtcInbox().takeAll (taken);
        REQUIRE (taken.size() >= 15u);
        CHECK (taken.front().arrivalNanos - began <= startSlack);

        /*  The file again and again, in order, each pass 120 ms after the
            one before - its last line at 100 ms, and one spacing after it. */
        for (std::size_t n = 0; n < taken.size(); ++n)
        {
            INFO ("message " << n);
            CHECK (taken[n].bytes[1] == static_cast<std::uint8_t> ((n % 6) << 4));

            const auto wanted = static_cast<std::int64_t> (n / 6) * 120'000'000 + static_cast<std::int64_t> (n % 6) * 20'000'000;
            CHECK (taken[n].arrivalNanos - began >= wanted);
            CHECK (taken[n].arrivalNanos - taken.front().arrivalNanos <= wanted + slack);
        }
    }

    file.deleteFile();
}

//==============================================================================
/*  A MIDI CUE'S FADE (namespace draft §100, AXY; the author's pick: QLab's MIDI
    fades come over as they are). Hécube's desk faders: a control change from
    data2 to fadeTo over fadeTime, sent each tick its value changes, the cue
    done as the last value leaves; Esc ends it where it is. */
namespace
{
    struct FadeRig
    {
        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds = doc::IdRegistry::withSeed (41);
        cue::Runner runner { document, runs, runIds, focus };
        RecordingSink sink;
        std::int64_t tick = 0;
        std::string cueId;

        FadeRig (const std::string& type, int from, int to, const std::string& seconds, const std::string& curve = "linear")
        {
            runner.setMidiSink (&sink);
            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerRunCommands (engine.commands(), runs);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

            const auto listId = document.createList ("Show").id;
            cueId = document.createCue (listId, 0, "midi", "Elsa fader").id;
            const auto base = "/godot/cue/" + cueId + "/";
            const auto portId = declarePort (document, "Desk");

            REQUIRE (document.setAttribute (base + "port", portId).ok);
            REQUIRE (document.setAttribute (base + "type", type).ok);
            REQUIRE (document.setAttribute (base + "channel", "1").ok);
            REQUIRE (document.setAttribute (base + "data1", "14").ok);
            REQUIRE (document.setAttribute (base + "data2", std::to_string (from)).ok);
            REQUIRE (document.setAttribute (base + "fadeTo", std::to_string (to)).ok);
            REQUIRE (document.setAttribute (base + "fadeTime", seconds).ok);      // text: std::to_string writes 1,000000 in fr_FR
            REQUIRE (document.setAttribute (base + "fadeCurve", curve).ok);
        }

        void tickOnce()
        {
            runner.beforeTick (engine, tick);
            engine.processTick (tick++);
        }

        void fire()
        {
            REQUIRE (engine.submit (origin::cli, "cue.fire", { osc::Value::string (cueId) }));
            tickOnce();
        }

        const cue::Run* run() const
        {
            return runs.all().empty() ? nullptr : &runs.all().front();
        }

        std::vector<int> values() const
        {
            std::vector<int> out;
            for (const auto& message : sink.sent)
                out.push_back (message.bytes.back());
            return out;
        }
    };
}

TEST_CASE ("midi cue: a fade sends its value from data2 to fadeTo over fadeTime, as it changes, and is done at the end (§100)")
{
    FadeRig rig ("controlChange", 0, 100, "1");
    rig.fire();

    REQUIRE_FALSE (rig.sink.sent.empty());
    CHECK (rig.sink.sent.front().bytes == midi::Bytes { 0xB0, 14, 0 });

    for (int n = 0; n < 24; ++n)
        rig.tickOnce();

    //  Half a second in: half way, and still playing.
    REQUIRE (rig.run() != nullptr);
    CHECK (rig.run()->state == cue::runState::playing);
    CHECK (rig.values().back() == doctest::Approx (50).epsilon (0.05));

    for (int n = 0; n < 40; ++n)
        rig.tickOnce();

    const auto values = rig.values();
    CHECK (values.back() == 100);
    CHECK (std::is_sorted (values.begin(), values.end()));
    CHECK (std::adjacent_find (values.begin(), values.end()) == values.end());   // never the same value twice
    CHECK (values.size() <= 51u);
    CHECK (rig.run()->isFinished());

    //  And nothing once it holds.
    const auto sent = rig.sink.sent.size();
    for (int n = 0; n < 10; ++n)
        rig.tickOnce();
    CHECK (rig.sink.sent.size() == sent);
}

TEST_CASE ("midi cue: an S-curve eases out of the start; a pitch bend fades its fourteen bits (§100)")
{
    FadeRig eased ("controlChange", 0, 100, "1", "sCurve");
    eased.fire();

    for (int n = 0; n < 10; ++n)
        eased.tickOnce();

    //  A fifth of the way in, an S-curve has gone about a tenth of the way.
    CHECK (eased.values().back() < 15);

    FadeRig bend ("pitchBend", 8192, 16383, "0.5");
    bend.fire();

    for (int n = 0; n < 40; ++n)
        bend.tickOnce();

    const auto& last = bend.sink.sent.back().bytes;
    CHECK (last == midi::Bytes { 0xE0, 0x7F, 0x7F });
}

TEST_CASE ("midi cue: Esc ends a fade where it is; no time sends the end at once; a note does not fade (§100)")
{
    SUBCASE ("Esc")
    {
        FadeRig rig ("controlChange", 0, 100, "4");
        rig.fire();

        for (int n = 0; n < 50; ++n)
            rig.tickOnce();

        REQUIRE (rig.engine.submit ("cli", "run.stopAll", {}));

        for (int n = 0; n < 6; ++n)
            rig.tickOnce();

        CHECK (rig.run()->isFinished());
        const auto held = rig.values().back();
        CHECK (held > 0);
        CHECK (held < 50);

        const auto sent = rig.sink.sent.size();
        for (int n = 0; n < 20; ++n)
            rig.tickOnce();
        CHECK (rig.sink.sent.size() == sent);
    }

    SUBCASE ("no time")
    {
        FadeRig rig ("controlChange", 0, 100, "0");
        rig.fire();
        rig.tickOnce();

        REQUIRE (rig.sink.sent.size() == 1u);
        CHECK (rig.sink.sent.front().bytes == midi::Bytes { 0xB0, 14, 100 });
    }

    SUBCASE ("a note")
    {
        FadeRig rig ("noteOn", 60, 100, "1");
        rig.fire();

        for (int n = 0; n < 60; ++n)
            rig.tickOnce();

        REQUIRE (rig.sink.sent.size() == 1u);
        CHECK (rig.sink.sent.front().bytes == midi::Bytes { 0x90, 14, 60 });
    }
}

TEST_CASE ("midi: Windows' MIDI service stuck is told from a cable pulled (2026-12-01)")
{
    /*  A port wants "MIDIIN2 (D 700)" and has nothing; Windows says a "D 700"
        is plugged in and working: that is the service, not the cable. An
        interface that is no part of any wanted name says nothing, and nothing
        plugged in says nothing. */
    const std::vector<std::string> wanted { "D 700", "MIDIIN2 (D 700)", "" };

    CHECK (midi::stuckAmong (wanted, { "RME Digiface Dante USB 3.0", "D 700" })
             == std::vector<std::string> { "D 700" });

    //  Case ignored, and each device once however many ports want it.
    CHECK (midi::stuckAmong ({ "x-touch", "MIDIIN2 (X-Touch)" }, { "X-TOUCH" })
             == std::vector<std::string> { "X-TOUCH" });

    CHECK (midi::stuckAmong (wanted, { "RME Digiface Dante USB 3.0" }).empty());
    CHECK (midi::stuckAmong (wanted, {}).empty());
    CHECK (midi::stuckAmong ({}, { "D 700" }).empty());

    //  A name too short to mean anything matches nothing.
    CHECK (midi::stuckAmong (wanted, { "D", " " }).empty());

    const auto said = midi::stuckSentence ("D 700");
    CHECK (said.find ("the D 700 is plugged in") != std::string::npos);
    CHECK (said.find ("Windows' MIDI service") != std::string::npos);
}

//==============================================================================
/*  WINDOWS' MIDI SERVICE RESTARTED, AND THE QUIT (audit 2026-12-24, A46;
    namespace draft §191). The restart waits for Windows' prompt, which waits
    for a person; the holder of its thread waited for it as it went. */
#include <condition_variable>

TEST_CASE ("midi service: a restart still waiting for its answer does not hold its holder back, and touches nothing once the holder is gone (audit 2026-12-24, A46)")
{
    //  A restart that takes as long as it is held: Windows' prompt with nobody answering it.
    struct Prompt
    {
        std::mutex lock;
        std::condition_variable moved;
        bool held = true;
        std::atomic<bool> began { false };
        std::atomic<bool> ended { false };
    };

    const auto prompt = std::make_shared<Prompt>();
    const auto called = std::make_shared<std::atomic<int>> (0);

    const auto within = [] (const std::function<bool()>& done)
    {
        for (int waited = 0; waited < 2000 && ! done(); ++waited)
            std::this_thread::sleep_for (std::chrono::milliseconds (5));

        return done();
    };

    const auto began = std::chrono::steady_clock::now();

    {
        midi::ServiceRestart restart ([prompt]
        {
            prompt->began = true;
            std::unique_lock<std::mutex> l (prompt->lock);
            prompt->moved.wait (l, [&prompt] { return ! prompt->held; });
            prompt->ended = true;
            return true;
        });

        CHECK (restart.word().empty());
        REQUIRE (restart.ask ([called] { ++*called; }));
        CHECK (restart.word() == "restarting");

        //  A second press while Windows asks is the same ask.
        CHECK_FALSE (restart.ask ([called] { ++*called; }));
        REQUIRE (within ([&prompt] { return prompt->began.load(); }));
    }

    //  Gone, with the prompt still up: not waited for - it would not have come back.
    CHECK (std::chrono::steady_clock::now() - began < std::chrono::seconds (10));
    CHECK_FALSE (prompt->ended.load());

    //  Answered after the quit: the restart ends, and nobody is told to look for the devices.
    {
        const std::lock_guard<std::mutex> l (prompt->lock);
        prompt->held = false;
    }

    prompt->moved.notify_all();
    REQUIRE (within ([&prompt] { return prompt->ended.load(); }));
    std::this_thread::sleep_for (std::chrono::milliseconds (50));
    CHECK (*called == 0);

    /*  AND THE ORDINARY WAY, its holder there throughout: done, and then told;
        asked again once it is over; refused says so and tells nobody. */
    {
        midi::ServiceRestart restart ([] { return true; });
        REQUIRE (restart.ask ([called] { ++*called; }));
        REQUIRE (within ([&restart] { return restart.word() == "done"; }));
        REQUIRE (within ([&called] { return *called == 1; }));

        REQUIRE (restart.ask ([called] { ++*called; }));
        REQUIRE (within ([&called] { return *called == 2; }));

        midi::ServiceRestart refused ([] { return false; });
        REQUIRE (refused.ask ([called] { ++*called; }));
        REQUIRE (within ([&refused] { return refused.word() == "refused"; }));
        std::this_thread::sleep_for (std::chrono::milliseconds (50));
        CHECK (*called == 2);
    }
}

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

/*
    Part of a cue, copied and pasted (namespace draft §38): the fragment holds
    that part and nothing else; a paste REPLACES the part whole on every cue
    named (WO) - rows back to their defaults, sends matched by bus with their
    lanes kept (WV), the effects chain swapped in order, the playlist replaced;
    every refusal is asked before the first write; and the whole paste is one
    step of undo whose record a replay follows to the same names.

    A serialisation surface, so every case here runs under fr_FR as well as C.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/Engine.h>
#include <wfg/engine/command/Command.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/CueParts.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>

#include <juce_data_structures/juce_data_structures.h>

#include <set>
#include <string>
#include <vector>

using namespace wfg;

namespace
{
    /*  Three sounds set three ways, a mic, and a movie with its sound locked
        to it. A: EQ, a send into the reverb, a chain of two, a Range. B: other
        EQ, a send into the reverb with a lane and one into the delay, the
        verb alone. C: nothing at all. Hand-written, as every fixture of the
        document's is. */
    const char* const show =
        "<Show>\n"
        "  <Lists>\n"
        "    <List id=\"CP000001\" name=\"Main\">\n"
        "      <Media eqB1Gain=\"6\" eqHpf=\"true\" file=\"a.wav\" id=\"CP000002\" name=\"A\">\n"
        "        <Send bus=\"CP000090\" id=\"CP000010\" level=\"-6\" pan=\"-0.5\" swap=\"true\"/>\n"
        "        <Fx id=\"CP000011\" key=\"self\" plugin=\"CP000080\" values=\"0:0.25\"/>\n"
        "        <Fx enabled=\"false\" id=\"CP000012\" plugin=\"CP000081\"/>\n"
        "        <Range id=\"CP000013\" in=\"1\" loops=\"2\" name=\"Verse\" out=\"4\"/>\n"
        "      </Media>\n"
        "      <Media eqB2Gain=\"-3\" file=\"b.wav\" id=\"CP000003\" name=\"B\">\n"
        "        <Send bus=\"CP000090\" id=\"CP000020\" levelLane=\"0 0 4 -12\" on=\"false\"/>\n"
        "        <Send bus=\"CP000091\" id=\"CP000021\" level=\"-10\"/>\n"
        "        <Fx id=\"CP000022\" plugin=\"CP000081\"/>\n"
        "      </Media>\n"
        "      <Media file=\"c.wav\" id=\"CP000004\" name=\"C\"/>\n"
        "      <Mic channel=\"CP000031\" id=\"CP000005\" input=\"CP000030\" name=\"Voice\"/>\n"
        "      <Video file=\"m.mov\" id=\"CP000006\" name=\"Movie\" source=\"movie\"/>\n"
        "      <Media file=\"m.wav\" id=\"CP000007\" lockedTo=\"CP000006\" name=\"Movie sound\"/>\n"
        "    </List>\n"
        "  </Lists>\n"
        "  <Mounts/>\n"
        "  <Audio tracks=\"4\">\n"
        "    <Bus id=\"CP000090\" kind=\"mix\" name=\"Reverb\" width=\"2\"/>\n"
        "    <Bus id=\"CP000091\" kind=\"mix\" name=\"Delay\" width=\"2\"/>\n"
        "    <Inputs>\n"
        "      <Input id=\"CP000030\" name=\"Voix\"/>\n"
        "    </Inputs>\n"
        "    <Plugins>\n"
        "      <Plugin format=\"VST3\" id=\"CP000080\" identifier=\"VST3-gain\" name=\"Gain\" path=\"C:/gain.vst3\"/>\n"
        "      <Plugin format=\"VST3\" id=\"CP000081\" identifier=\"VST3-verb\" name=\"Verb\" path=\"C:/verb.vst3\"/>\n"
        "    </Plugins>\n"
        "    <Rack>\n"
        "      <Channel class=\"monoToStereo\" id=\"CP000031\" name=\"Vox 1\"/>\n"
        "    </Rack>\n"
        "  </Audio>\n"
        "</Show>\n";

    void open (doc::ShowDocument& document)
    {
        const auto result = doc::CanonicalXml::read (show, document);

        for (const auto& problem : result.problems)
            INFO (problem);

        REQUIRE (result.ok);
    }

    std::string at (const doc::ShowDocument& document, const std::string& address)
    {
        return document.getAttribute (address).value_or ("<none>");
    }

    /*  The children of one kind under a cue, as identifiers in document order. */
    std::vector<juce::ValueTree> childrenOf (const doc::ShowDocument& document, const std::string& cueId,
                                             const char* type)
    {
        std::vector<juce::ValueTree> out;

        for (const auto& child : document.findById (cueId))
            if (child.hasType (type))
                out.push_back (child);

        return out;
    }

    std::string idOf (const juce::ValueTree& node)
    {
        return node.getProperty ("id").toString().toStdString();
    }

    /*  The engine wired as `serve` wires it, for the cases about the record
        and the step: UndoTests' rig, the part of it these need. */
    struct Rig
    {
        Rig()
        {
            engine.log().openInMemory ({});
            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            runner.setSamplesPerTick (960);

            engine.setBeforeApply ([this] (const Command& appliedCommand, const Event& submitted,
                                           const std::vector<osc::Value>& coerced, std::int64_t tickIndex)
                                   {
                                       document.beginTransaction (appliedCommand.name, tickIndex,
                                                                  submitted.origin, coerced);
                                   });
            open (document);
        }

        Engine::TickResult apply (const std::string& command, std::vector<osc::Value> args)
        {
            REQUIRE (engine.submit (std::string (origin::cli), command, std::move (args)));
            return engine.processTick (tick++);
        }

        std::string lastAppliedArg (std::size_t index)
        {
            const auto parsed = LogFile::parse (engine.log().contents());
            REQUIRE (! parsed.records.empty());
            const auto& last = parsed.records.back();
            REQUIRE (last.kind == LogRecord::Kind::applied);
            REQUIRE (last.args.size() > index);
            return last.args[index].getString();
        }

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds { doc::IdRegistry::withSeed (11) };
        cue::Runner runner { document, runs, runIds, focus };
        std::int64_t tick = 1;
    };

    osc::Value text (const std::string& s) { return osc::Value::string (s); }
}

//==============================================================================
TEST_CASE ("cue parts: the words, and which kinds of cue each part fits")
{
    using doc::parts::Part;

    CHECK (doc::parts::partsForWords ("eq sends").value() == std::vector<Part> { Part::eq, Part::sends });
    CHECK_FALSE (doc::parts::partsForWords ("eq eq").has_value());
    CHECK_FALSE (doc::parts::partsForWords ("eq loudness").has_value());
    CHECK_FALSE (doc::parts::partsForWords ("").has_value());
    CHECK (doc::parts::wordsFor ({ Part::time, Part::fx }) == "time fx");

    CHECK (doc::parts::fits (Part::eq, "Mic"));
    CHECK_FALSE (doc::parts::fits (Part::eq, "Video"));
    CHECK (doc::parts::fits (Part::time, "Video"));
    CHECK_FALSE (doc::parts::fits (Part::time, "Mic"));
    CHECK (doc::parts::fits (Part::picture, "Video"));

    //  How a strip plays it, a sound's or a picture's (namespace draft §49).
    CHECK (doc::parts::fits (Part::play, "Video"));
    CHECK_FALSE (doc::parts::fits (Part::play, "Mic"));

    /*  The 23 EQ rows, every one a row the schema gives a sound. */
    CHECK (doc::parts::rowsOf (Part::eq).size() == 23);

    for (const auto row : doc::parts::rowsOf (Part::eq))
        CHECK (doc::Schema::instance().attribute ("Media", row) != nullptr);

    /*  Every row of every part is one some kind it fits carries, and writable:
        a misspelt row would be passed over in silence where it is used. */
    for (const auto part : { Part::eq, Part::sends, Part::fx, Part::time, Part::speed,
                             Part::mix, Part::play, Part::picture, Part::dyn })
    {
        for (const auto row : doc::parts::rowsOf (part))
        {
            INFO (doc::parts::wordFor (part) << "/" << row);
            bool carried = false;

            for (const auto* element : { "Media", "Mic", "Video" })
                if (doc::parts::fits (part, element))
                    if (const auto* attribute = doc::Schema::instance().attribute (element, row))
                        carried = carried || attribute->access() == doc::Access::readWrite;

            CHECK (carried);
        }

        const auto child = doc::parts::childOf (part);

        for (const auto row : doc::parts::childRowsOf (part))
        {
            INFO (child << "/" << row);
            CHECK (doc::Schema::instance().attribute (child, row) != nullptr);
        }
    }

    /*  WP: a template carries everything but what is bound to the file. */
    CHECK (doc::parts::templatePartsFor ("Media").size() == 7);       // with the dynamics (§141)
    CHECK (doc::parts::rowsOf (Part::dyn).size() == 18);
    CHECK (doc::parts::templatePartsFor ("Video").size() == 4);
    CHECK (doc::parts::templatePartsFor ("Mic").empty());
}

TEST_CASE ("cue parts: a copied part is that part of the cue and nothing else")
{
    doc::ShowDocument document;
    open (document);

    const auto eq = document.partFragmentOf ("eq", "CP000002");
    CHECK (eq.rfind ("<Fragment part=\"eq\">", 0) == 0);
    CHECK (eq.find ("eqB1Gain=\"6\"") != std::string::npos);
    CHECK (eq.find ("eqHpf=\"true\"") != std::string::npos);
    CHECK (eq.find ("file=") == std::string::npos);
    CHECK (eq.find ("name=") == std::string::npos);
    CHECK (eq.find ("<Send") == std::string::npos);

    /*  A send's lane stays behind (WV): it is drawn in its file's seconds. */
    const auto sends = document.partFragmentOf ("sends", "CP000003");
    CHECK (sends.find ("<Send") != std::string::npos);
    CHECK (sends.find ("on=\"false\"") != std::string::npos);
    CHECK (sends.find ("levelLane") == std::string::npos);
    CHECK (sends.find ("<Fx") == std::string::npos);

    const auto both = document.partFragmentOf ("time fx", "CP000002");
    CHECK (both.find ("<Range") != std::string::npos);
    CHECK (both.find ("<Fx") != std::string::npos);
    CHECK (both.find ("<Send") == std::string::npos);

    /*  A part the cue has not got, a word that is no part, a cue not there. */
    CHECK (document.partFragmentOf ("eq", "CP000006").empty());
    CHECK (document.partFragmentOf ("loudness", "CP000002").empty());
    CHECK (document.partFragmentOf ("eq", "CP0000ZZ").empty());

    /*  Read back as it was written. */
    const auto read = doc::CanonicalXml::readPartFragment (eq);
    REQUIRE (read.ok);
    CHECK (read.parts == "eq");
    CHECK (read.node.hasType ("Media"));

    CHECK_FALSE (doc::CanonicalXml::readPartFragment ("<Fragment part=\"eq\"><Video id=\"CP000006\"/></Fragment>").ok);
    CHECK_FALSE (doc::CanonicalXml::readPartFragment ("<Fragment><Media id=\"CP000006\"/></Fragment>").ok);
    CHECK_FALSE (doc::CanonicalXml::readPartFragment ("<Fragment part=\"eq\"></Fragment>").ok);

    /*  Kept apart from the clipboard of cues. */
    REQUIRE (document.copyPartToClipboard ("eq", "CP000002").ok);
    CHECK (document.partClipboardText() == eq);
    CHECK (document.clipboardText().empty());
    CHECK (document.copyPartToClipboard ("eq", "CP000006").reason == std::string (reason::typeMismatch));
    CHECK (document.copyPartToClipboard ("eq", "CP0000ZZ").reason == std::string (reason::unknownId));
    CHECK (document.copyPartToClipboard ("eq", "CP000002").ok);
}

TEST_CASE ("cue parts: an EQ pasted replaces the target's EQ whole, on every cue named")
{
    doc::ShowDocument document;
    open (document);

    const auto fragment = document.partFragmentOf ("eq", "CP000002");
    const auto pasted = document.pastePart (fragment, { "CP000003", "CP000004" }, {});
    REQUIRE (pasted.ok);
    CHECK (pasted.id.empty());

    for (const auto* cue : { "CP000003", "CP000004" })
    {
        INFO (cue);
        const std::string base = std::string ("/godot/cue/") + cue + "/";
        CHECK (at (document, base + "eqB1Gain") == "6");
        CHECK (at (document, base + "eqHpf") == "true");

        /*  What the source left at its default is the default again. */
        CHECK (at (document, base + "eqB2Gain") == "0");
    }

    /*  The rest of the cue is its own. */
    CHECK (childrenOf (document, "CP000003", "Send").size() == 2);
    CHECK (at (document, "/godot/cue/CP000003/file") == "b.wav");
    CHECK (document.validate().empty());
}

TEST_CASE ("cue parts: the mix carries what a DCA mark carries, onto a sound, a mic and a movie (§50, ACB)")
{
    doc::ShowDocument document;
    open (document);

    REQUIRE (document.setAttribute ("/godot/cue/CP000002/dcaCurve", "-40").ok);
    REQUIRE (document.setAttribute ("/godot/cue/CP000002/dcaOffset", "-6").ok);

    const auto fragment = document.partFragmentOf ("mix", "CP000002");
    CHECK (fragment.find ("dcaCurve=\"-40\"") != std::string::npos);
    CHECK (fragment.find ("dcaOffset=\"-6\"") != std::string::npos);

    REQUIRE (document.pastePart (fragment, { "CP000004", "CP000005", "CP000006" }, {}).ok);

    for (const auto* cue : { "CP000004", "CP000005", "CP000006" })
    {
        INFO (cue);
        const std::string base = std::string ("/godot/cue/") + cue + "/";
        CHECK (at (document, base + "dcaCurve") == "-40");
        CHECK (at (document, base + "dcaOffset") == "-6");
    }

    CHECK (document.validate().empty());
}

TEST_CASE ("cue parts: sends pasted match by bus, keep the target's lane, and take away the rest")
{
    doc::ShowDocument document;
    open (document);

    const auto fragment = document.partFragmentOf ("sends", "CP000002");
    REQUIRE (document.pastePart (fragment, { "CP000003" }, {}).ok);

    const auto sends = childrenOf (document, "CP000003", "Send");
    REQUIRE (sends.size() == 1);
    CHECK (idOf (sends[0]) == "CP000020");
    CHECK (at (document, "/godot/send/CP000020/level") == "-6");
    CHECK (at (document, "/godot/send/CP000020/on") == "true");
    CHECK (at (document, "/godot/send/CP000020/levelLane") == "0 0 4 -12");
    CHECK_FALSE (document.findById ("CP000021").isValid());

    //  Its place goes with it (namespace draft §113): the rows, whether the shape hears them or not.
    CHECK (at (document, "/godot/send/CP000020/pan") == "-0.5");
    CHECK (at (document, "/godot/send/CP000020/swap") == "true");
    CHECK (at (document, "/godot/send/CP000020/width") == "1");

    /*  Onto a cue that sends nowhere: made, and named in the answer. */
    const auto made = document.pastePart (fragment, { "CP000004" }, {});
    REQUIRE (made.ok);
    const auto fresh = childrenOf (document, "CP000004", "Send");
    REQUIRE (fresh.size() == 1);
    CHECK (made.id == idOf (fresh[0]));
    CHECK (at (document, "/godot/send/" + made.id + "/level") == "-6");

    /*  A mic takes a media cue's sends: a send is a level at a mix. */
    REQUIRE (document.pastePart (fragment, { "CP000005" }, {}).ok);
    CHECK (childrenOf (document, "CP000005", "Send").size() == 1);

    /*  A mix the show has not got is passed over. */
    const std::string elsewhere = "<Fragment part=\"sends\"><Media id=\"CP000002\">"
                                  "<Send bus=\"CP0000ZZ\" id=\"CP000010\" level=\"-3\"/></Media></Fragment>";
    REQUIRE (document.pastePart (elsewhere, { "CP000004" }, {}).ok);
    CHECK (childrenOf (document, "CP000004", "Send").empty());
    CHECK (document.validate().empty());
}

TEST_CASE ("cue parts: an effects chain pasted is swapped whole, in the source's order, and only between kinds that match")
{
    doc::ShowDocument document;
    open (document);

    const auto fragment = document.partFragmentOf ("fx", "CP000002");
    const auto pasted = document.pastePart (fragment, { "CP000003" }, {});
    REQUIRE (pasted.ok);

    const auto chain = childrenOf (document, "CP000003", "Fx");
    REQUIRE (chain.size() == 2);
    CHECK (chain[0].getProperty ("plugin").toString() == "CP000080");
    CHECK (chain[1].getProperty ("plugin").toString() == "CP000081");
    CHECK (at (document, "/godot/fx/" + idOf (chain[0]) + "/values") == "0:0.25");
    CHECK (at (document, "/godot/fx/" + idOf (chain[1]) + "/enabled") == "false");

    //  And what each insert listens to (namespace draft 141): the key goes with the chain.
    CHECK (at (document, "/godot/fx/" + idOf (chain[0]) + "/key") == "self");
    CHECK (at (document, "/godot/fx/" + idOf (chain[1]) + "/key").empty());
    CHECK_FALSE (document.findById ("CP000022").isValid());
    CHECK (pasted.id == idOf (chain[0]) + " " + idOf (chain[1]));

    /*  WU: a media cue's chain is entries of the show's set; a mic's is its
        rack channel's. */
    CHECK (document.pastePart (fragment, { "CP000005" }, {}).reason == std::string (reason::typeMismatch));
    CHECK (childrenOf (document, "CP000005", "Fx").empty());
    CHECK (document.validate().empty());
}

TEST_CASE ("cue parts: time and loops pasted replace the playlist, and a movie takes its locked sound along")
{
    doc::ShowDocument document;
    open (document);

    REQUIRE (document.setAttribute ("/godot/cue/CP000002/rate", "0.5").ok);
    const auto fragment = document.partFragmentOf ("time", "CP000002");

    REQUIRE (document.pastePart (fragment, { "CP000004" }, {}).ok);
    const auto ranges = childrenOf (document, "CP000004", "Range");
    REQUIRE (ranges.size() == 1);
    CHECK (at (document, "/godot/range/" + idOf (ranges[0]) + "/name") == "Verse");
    CHECK (at (document, "/godot/range/" + idOf (ranges[0]) + "/loops") == "2");
    CHECK (at (document, "/godot/range/" + idOf (ranges[0]) + "/out") == "4");
    CHECK (at (document, "/godot/cue/CP000004/rate") == "0.5");

    /*  A sound locked to its movie takes its time from the movie, and is
        refused alone. */
    CHECK (document.pastePart (fragment, { "CP000007" }, {}).reason == std::string (reason::lockedToMovie));
    CHECK (childrenOf (document, "CP000007", "Range").empty());

    /*  The movie and its sound together: the movie takes the paste, and the
        sound the movie. */
    REQUIRE (document.pastePart (fragment, { "CP000007", "CP000006" }, {}).ok);
    CHECK (childrenOf (document, "CP000006", "Range").size() == 1);
    CHECK (childrenOf (document, "CP000007", "Range").size() == 1);
    CHECK (at (document, "/godot/cue/CP000006/rate") == "0.5");
    CHECK (at (document, "/godot/cue/CP000007/rate") == "0.5");
    CHECK (document.validate().empty());
}

TEST_CASE ("cue parts: slices pasted onto a shorter file leave out what is past its end and run the one across it to the end; a ping-pong goes with them (namespace draft 173)")
{
    /*  The author, 2026-12-19: "copy/paste slices times and looping from one
        media to another as best as possible. The destination may be too small
        or longer than the original one". */
    Rig rig;

    REQUIRE (rig.document.setAttribute ("/godot/range/CP000013/pingPong", "true").ok);
    REQUIRE (rig.document.createRange ("CP000002", 4.0, 9.0, "CP000014").ok);
    REQUIRE (rig.document.createRange ("CP000002", 9.0, 12.0, "CP000015").ok);
    const auto fragment = rig.document.partFragmentOf ("time", "CP000002");

    //  Onto C, a seven-second file: 1-4 as it was, 4-9 cut at seven and running to the end, 9-12 left out.
    REQUIRE (rig.apply ("cue.pastePart", { text (fragment), text ("CP000004"), text (""), text ("7") }).applied == 1);

    const auto ranges = childrenOf (rig.document, "CP000004", "Range");
    REQUIRE (ranges.size() == 2);
    const auto row = [&] (std::size_t k, const char* name) { return at (rig.document, "/godot/range/" + idOf (ranges[k]) + "/" + name); };

    CHECK (row (0, "in") == "1");
    CHECK (row (0, "out") == "4");
    CHECK (row (0, "pingPong") == "true");
    CHECK (row (1, "in") == "4");
    CHECK (row (1, "out") == "7");
    CHECK (row (1, "toEnd") == "true");

    //  The length is in the record, so a replay lays them down the same.
    CHECK (rig.lastAppliedArg (3) == "7");

    //  A length not said, or a longer file, keeps every slice as it was.
    REQUIRE (rig.apply ("cue.pastePart", { text (fragment), text ("CP000003"), text (""), text ("30") }).applied == 1);
    CHECK (childrenOf (rig.document, "CP000003", "Range").size() == 3);
    CHECK (rig.document.validate().empty());
}

TEST_CASE ("cue parts: every curve pasted replaces the target's whole, a send's matched by its mix and none made (namespace draft 174)")
{
    /*  The author, 2026-12-19: "copy/paste ... all curves from one cue to
        another cue", and his picks: replaced whole (BTO), a send the target
        has not got passed over (BTP). */
    doc::ShowDocument document;
    open (document);

    //  A: a level curve, a band's gain curve, and a curve on its send to the reverb.
    REQUIRE (document.setAttribute ("/godot/cue/CP000002/levelLane", "0 0 4 -12").ok);
    REQUIRE (document.setAttribute ("/godot/cue/CP000002/eqB1GainLane", "0 0 2 6").ok);
    REQUIRE (document.setAttribute ("/godot/send/CP000010/levelLane", "1 -6 3 -20").ok);

    //  B: curves of its own - on its delay send's pan, and its own band 2 - which A has not got.
    REQUIRE (document.setAttribute ("/godot/send/CP000021/panLane", "0 -1 2 1").ok);
    REQUIRE (document.setAttribute ("/godot/cue/CP000003/eqB2GainLane", "0 3").ok);

    const auto fragment = document.partFragmentOf ("curves", "CP000002");
    REQUIRE (! fragment.empty());
    CHECK (fragment.find ("<Range") == std::string::npos);    // the curves and nothing else
    CHECK (fragment.find ("eqB1Gain=") == std::string::npos);

    REQUIRE (document.pastePart (fragment, { "CP000003", "CP000004" }, {}).ok);

    CHECK (at (document, "/godot/cue/CP000003/levelLane") == at (document, "/godot/cue/CP000002/levelLane"));
    CHECK (at (document, "/godot/cue/CP000003/eqB1GainLane") == at (document, "/godot/cue/CP000002/eqB1GainLane"));
    CHECK (at (document, "/godot/send/CP000020/levelLane") == at (document, "/godot/send/CP000010/levelLane"));

    //  Replaced whole: what A has not got is taken off B.
    CHECK (at (document, "/godot/send/CP000021/panLane").empty());
    CHECK (at (document, "/godot/cue/CP000003/eqB2GainLane").empty());

    //  C sends nowhere: its own curves written, and no send made for the reverb's.
    CHECK (at (document, "/godot/cue/CP000004/levelLane") == at (document, "/godot/cue/CP000002/levelLane"));
    CHECK (childrenOf (document, "CP000004", "Send").empty());

    //  Only a sound has curves: a mic and a movie are refused, nothing written.
    CHECK (document.pastePart (fragment, { "CP000005" }, {}).reason == std::string (reason::typeMismatch));
    CHECK (document.pastePart (fragment, { "CP000006" }, {}).reason == std::string (reason::typeMismatch));
    CHECK (document.validate().empty());
}

TEST_CASE ("cue parts: a delay goes with the time part, and a picture held back is nothing held back on a sound (namespace draft 70)")
{
    doc::ShowDocument document;
    open (document);

    REQUIRE (document.setAttribute ("/godot/cue/CP000002/delay", "sound").ok);
    REQUIRE (document.setAttribute ("/godot/cue/CP000002/delayBy", "12").ok);

    REQUIRE (document.pastePart (document.partFragmentOf ("time", "CP000002"), { "CP000004", "CP000006" }, {}).ok);
    CHECK (at (document, "/godot/cue/CP000004/delay") == "sound");
    CHECK (at (document, "/godot/cue/CP000004/delayBy") == "12");
    CHECK (at (document, "/godot/cue/CP000006/delay") == "sound");
    CHECK (at (document, "/godot/cue/CP000006/delayBy") == "12");

    //  The movie's picture held back, onto a sound: there is no picture there.
    REQUIRE (document.setAttribute ("/godot/cue/CP000006/delay", "picture").ok);
    REQUIRE (document.pastePart (document.partFragmentOf ("time", "CP000006"), { "CP000004" }, {}).ok);
    CHECK (at (document, "/godot/cue/CP000004/delay") == "none");

    //  The locked sound keeps the movie's say, so its own stays at rest.
    CHECK (at (document, "/godot/cue/CP000007/delay") == "none");
    CHECK (document.validate().empty());
}

TEST_CASE ("cue parts: every refusal comes before the first write, and a part is never pasted as a cue")
{
    doc::ShowDocument document;
    open (document);

    const auto eq = document.partFragmentOf ("eq", "CP000002");

    /*  The first target fits, the second is not there: neither is touched. */
    CHECK (document.pastePart (eq, { "CP000003", "CP0000ZZ" }, {}).reason == std::string (reason::unknownId));
    CHECK (at (document, "/godot/cue/CP000003/eqB2Gain") == "-3");

    CHECK (document.pastePart (eq, { "CP000003", "CP000006" }, {}).reason == std::string (reason::typeMismatch));
    CHECK (at (document, "/godot/cue/CP000003/eqB2Gain") == "-3");

    CHECK (document.pastePart ("hello", { "CP000003" }, {}).reason == std::string (reason::badValue));
    CHECK (document.pastePart (eq, {}, {}).reason == std::string (reason::badValue));

    /*  A fragment of cues is not part of one, and the other way round. */
    CHECK (document.paste ("CP000001", 0, eq, {}).reason == std::string (reason::badValue));
    CHECK (document.pastePart (document.fragmentOf ({ "CP000002" }), { "CP000003" }, {}).reason
             == std::string (reason::badValue));

    /*  A locked show refuses it. */
    REQUIRE (document.setAttribute ("/godot/document/locked", "true").ok);
    CHECK (document.pastePart (eq, { "CP000003" }, {}).reason == std::string (reason::locked));
}

TEST_CASE ("cue parts: a paste onto several cues is one step of undo, and its record replays to the same names")
{
    Rig rig;

    REQUIRE (rig.apply ("cue.copyPart", { text ("sends fx"), text ("CP000002") }).applied == 1);
    const auto fragment = rig.document.partClipboardText();
    REQUIRE (! fragment.empty());

    REQUIRE (rig.apply ("cue.pastePart", { text (fragment), text ("CP000003 CP000004") }).applied == 1);
    CHECK (rig.document.history (doc::UndoDomain::document).getUndoDescription() == "cue.pastePart");

    const auto recorded = rig.lastAppliedArg (2);
    CHECK (! recorded.empty());

    const auto afterB = childrenOf (rig.document, "CP000003", "Fx").size();
    const auto afterC = childrenOf (rig.document, "CP000004", "Fx").size();
    CHECK (afterB == 2);
    CHECK (afterC == 2);
    CHECK (childrenOf (rig.document, "CP000004", "Send").size() == 1);

    /*  ONE STEP takes the whole paste back, from both cues. */
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (childrenOf (rig.document, "CP000003", "Fx").size() == 1);
    CHECK (childrenOf (rig.document, "CP000003", "Send").size() == 2);
    CHECK (childrenOf (rig.document, "CP000004", "Fx").empty());
    CHECK (childrenOf (rig.document, "CP000004", "Send").empty());
    CHECK (rig.document.findById ("CP000021").isValid());

    /*  A REPLAY handed the recorded names makes the same objects. */
    doc::ShowDocument replayed;
    open (replayed);
    std::vector<std::string> ids;

    for (const auto& word : juce::StringArray::fromTokens (juce::String (recorded), " ", ""))
        ids.push_back (word.toStdString());

    const auto again = replayed.pastePart (fragment, { "CP000003", "CP000004" }, ids);
    REQUIRE (again.ok);
    CHECK (again.id == recorded);
}

//==============================================================================
TEST_CASE ("cue templates: a cue's settings kept under a name, stamped into a cue born from it and onto cues")
{
    /*  Namespace draft §38, WP: a template carries everything not bound to
        the file - here A's level, EQ, send and chain, never its file, name or
        Range - and is STAMPED: saved again, it changes no cue already made. */
    doc::ShowDocument document;
    open (document);

    REQUIRE (document.setAttribute ("/godot/cue/CP000002/level", "-4").ok);
    REQUIRE (document.setAttribute ("/godot/cue/CP000002/rate", "0.75").ok);

    const auto made = document.createCueTemplate ("Voice", "CP000002");
    REQUIRE (made.ok);

    const auto parts = document.getAttribute ("/godot/cueTemplate/" + made.id + "/parts").value_or ("");
    CHECK (parts.rfind ("<Fragment part=\"mix play eq dyn sends fx speed\">", 0) == 0);
    CHECK (parts.find ("file=") == std::string::npos);
    CHECK (parts.find ("<Range") == std::string::npos);
    CHECK (document.getAttribute ("/godot/cueTemplate/" + made.id + "/kind") == std::string ("media"));
    CHECK (document.getAttribute ("/godot/cueTemplate/" + made.id + "/name") == std::string ("Voice"));

    /*  A movie's kind is its source; a mic is no template's. */
    const auto movie = document.createCueTemplate ("Projection", "CP000006");
    REQUIRE (movie.ok);
    CHECK (document.getAttribute ("/godot/cueTemplate/" + movie.id + "/kind") == std::string ("movie"));
    CHECK (document.createCueTemplate ("Mic", "CP000005").reason == std::string (reason::typeMismatch));

    /*  BORN FROM IT, in one step, its file and channels given - and a pair
        given wins over the template. */
    std::string children;
    const auto born = document.createCueFrom ("CP000001", 0, made.id, "New voice", {}, {},
                                              { { "file", "voice.wav" }, { "channels", "1" } }, children);
    REQUIRE (born.ok);
    const std::string base = "/godot/cue/" + born.id + "/";
    CHECK (at (document, base + "file") == "voice.wav");
    CHECK (at (document, base + "name") == "New voice");
    CHECK (at (document, base + "level") == "-4");
    CHECK (at (document, base + "rate") == "0.75");
    CHECK (at (document, base + "eqB1Gain") == "6");
    CHECK (childrenOf (document, born.id, "Send").size() == 1);
    CHECK (childrenOf (document, born.id, "Fx").size() == 2);
    CHECK (childrenOf (document, born.id, "Range").empty());
    CHECK (! children.empty());

    std::string unused;
    const auto picture = document.createCueFrom ("CP000001", 0, movie.id, "Clip", {}, {},
                                                 { { "file", "clip.mov" } }, unused);
    REQUIRE (picture.ok);
    CHECK (at (document, "/godot/cue/" + picture.id + "/source") == "movie");

    /*  REFUSED BEFORE ANYTHING IS MADE (audit 2026-12-02, B4): a sound born
        locked to a movie from a template carrying its speed, which the movie
        owns, was made and then refused by the paste - a cue the command was
        said not to have made. */
    REQUIRE (document.findById (picture.id).hasType ("Video"));
    const auto before = document.findById ("CP000001").getNumChildren();
    std::string none;
    const auto locked = document.createCueFrom ("CP000001", 0, made.id, "Locked voice", {}, {},
                                                { { "file", "locked.wav" }, { "lockedTo", picture.id } }, none);
    CHECK_FALSE (locked.ok);
    CHECK (locked.reason == std::string (reason::lockedToMovie));
    CHECK (document.findById ("CP000001").getNumChildren() == before);

    /*  AND SO IS AN IDENTIFIER HANDED IN FOR A SEND OR AN INSERT that is taken,
        malformed, given twice or the cue's own (proofread 2026-12-02): the
        door that makes the send refused it, with the cue already made. The
        row given twice is read as the cue is born with it - its last. */
    for (const auto& childIds : std::vector<std::vector<std::string>> { { "CP000002" }, { "not an id" },
                                                                       { "CQ000001", "CQ000001" }, { "CQ000009" } })
    {
        std::string made2;
        const auto refused = document.createCueFrom ("CP000001", 0, made.id, "Bad child", "CQ000009", childIds,
                                                     { { "file", "voice.wav" } }, made2);
        CHECK_FALSE (refused.ok);
        CHECK (refused.reason == std::string (reason::unknownId));
        CHECK (document.findById ("CP000001").getNumChildren() == before);
        CHECK_FALSE (document.findById ("CQ000009").isValid());
    }

    const auto twice = document.createCueFrom ("CP000001", 0, made.id, "Locked twice", {}, {},
                                               { { "file", "locked.wav" }, { "lockedTo", "" }, { "lockedTo", picture.id } }, none);
    CHECK (twice.reason == std::string (reason::lockedToMovie));
    CHECK (document.findById ("CP000001").getNumChildren() == before);

    //  A paste onto cues that are there asks the same before its first write.
    const auto levelBefore = at (document, "/godot/cue/CP000003/level");
    CHECK (document.applyCueTemplate (made.id, { "CP000003" }, { "CP000002" }).reason == std::string (reason::unknownId));
    CHECK (at (document, "/godot/cue/CP000003/level") == levelBefore);

    /*  STAMPED, NOT LINKED: the template saved again from another cue leaves
        the cue born from it as it was. */
    REQUIRE (document.saveCueTemplate (made.id, "CP000004").ok);
    CHECK (at (document, base + "level") == "-4");
    CHECK (document.saveCueTemplate (made.id, "CP000006").reason == std::string (reason::typeMismatch));

    /*  APPLIED onto a cue that has its own: replaced whole. */
    REQUIRE (document.applyCueTemplate (movie.id, { "CP000006" }, {}).ok);
    REQUIRE (document.applyCueTemplate (made.id, { "CP000003" }, {}).ok);
    CHECK (childrenOf (document, "CP000003", "Send").empty());
    CHECK (childrenOf (document, "CP000003", "Fx").empty());
    CHECK (at (document, "/godot/cue/CP000003/eqB2Gain") == "0");

    /*  Written into the show, read back the same. */
    const auto written = doc::CanonicalXml::write (document);
    CHECK (written.find ("<CueTemplates>") != std::string::npos);
    doc::ShowDocument again;
    const auto reread = doc::CanonicalXml::read (written, again);

    for (const auto& problem : reread.problems)
        INFO (problem);

    REQUIRE (reread.ok);
    CHECK (doc::CanonicalXml::write (again) == written);
    CHECK (document.validate().empty());
}

TEST_CASE ("cue templates: a cue born from a template is one step of undo, and replays to the same names")
{
    Rig rig;

    REQUIRE (rig.apply ("cueTemplate.create", { text ("Voice"), text ("CP000002") }).applied == 1);
    const auto templateId = rig.lastAppliedArg (2);

    REQUIRE (rig.apply ("cue.createFrom", { text ("CP000001"), osc::Value::int32 (0), text (templateId),
                                            text ("New"), text (""), text (""), text ("file"), text ("new.wav") }).applied == 1);
    CHECK (rig.document.history (doc::UndoDomain::document).getUndoDescription() == "cue.createFrom");

    const auto cueId = rig.lastAppliedArg (4);
    const auto childIds = rig.lastAppliedArg (5);
    REQUIRE (rig.document.findById (cueId).isValid());
    CHECK (! childIds.empty());

    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK_FALSE (rig.document.findById (cueId).isValid());

    REQUIRE (rig.document.redo (doc::UndoDomain::document).has_value());
    CHECK (rig.document.findById (cueId).isValid());
}

TEST_CASE ("cue parts: a send to an aux is pasted as a send to a mix is, and sends are a sound's and never an aux's (audits 2026-12-26, B22, and 2026-12-27, document-11)")
{
    doc::ShowDocument document;
    open (document);

    const auto reverb = document.createRackChannel ("stereo", {}, "shared", "Reverb");
    REQUIRE (reverb.ok);
    const auto made = document.createSend ("CP000002", reverb.id);
    REQUIRE (made.ok);
    REQUIRE (document.setAttribute ("/godot/send/" + made.id + "/level", "-9").ok);

    const auto fragment = document.partFragmentOf ("sends", "CP000002");

    const auto into = [&document, &reverb] (const std::string& cue)
    {
        std::string level = "none";

        for (const auto& send : childrenOf (document, cue, "Send"))
            if (send["bus"].toString().toStdString() == reverb.id)
                level = at (document, "/godot/send/" + idOf (send) + "/level");

        return level;
    };

    REQUIRE (document.pastePart (fragment, { "CP000004" }, {}).ok);
    CHECK (into ("CP000004") == "-9");
    CHECK (childrenOf (document, "CP000004", "Send").size() == childrenOf (document, "CP000002", "Send").size());

    //  And over one that is there: its level follows.
    REQUIRE (document.setAttribute ("/godot/send/" + made.id + "/level", "-3").ok);
    REQUIRE (document.pastePart (document.partFragmentOf ("sends", "CP000002"), { "CP000004" }, {}).ok);
    CHECK (into ("CP000004") == "-3");
    CHECK (document.validate().empty());

    //  Onto the aux itself: refused before anything is written.
    const auto before = doc::CanonicalXml::write (document);
    const auto refused = document.pastePart (document.partFragmentOf ("sends", "CP000002"), { reverb.id }, {});
    CHECK_FALSE (refused.ok);
    CHECK (refused.reason == "type-mismatch");
    CHECK (doc::CanonicalXml::write (document) == before);
}

TEST_CASE ("cue parts: sends and curves copied together are one clip a paste takes (audit 2026-12-26, B107)")
{
    doc::ShowDocument document;
    open (document);

    const auto both = document.partFragmentOf ("sends curves", "CP000003");
    REQUIRE_FALSE (both.empty());

    //  Each send once, however many parts keep something on it.
    std::set<std::string> ids;
    auto sends = 0;

    for (auto at = both.find ("<Send id=\""); at != std::string::npos; at = both.find ("<Send id=\"", at + 1))
    {
        ++sends;
        ids.insert (both.substr (at, 19));
    }

    CHECK (sends > 0);
    CHECK (ids.size() == static_cast<std::size_t> (sends));
}

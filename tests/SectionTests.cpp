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

/*  A SOUND CUE'S EDIT: ITS SECTIONS (namespace draft §55).

    A sound may be cut into sections - pieces of its file, each with an in and
    an out point, a trim, a fade at each end and a gap before it - and the sections
    in their order are the edited timeline the cue plays. This file is the
    document half of that: what a section IS, where it may sit, what it is
    published as, and the show a section makes impossible. The math of the
    timeline, the commands and the render have files of their own.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/Engine.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/SectionCommands.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/video/Conversion.h>
#include <wfg/engine/tree/ParameterTree.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#include <limits>

using namespace wfg;

namespace
{
    /*  A show with one sound cue and however many sections a case wants.

        The RangeRig's shape: a tree is published beside the document because
        `cue` and `index` are derived and refused storage, so the tree is the
        only place they can be read from. The sections are appended by hand,
        as a show read from disk holds them; the door that makes one is the
        commands' and has its own file. */
    struct SectionRig
    {
        SectionRig()
        {
            listId = document.createList ("Main").id;
            cueId = document.createCue (listId, 0, "media", "Rain").id;
        }

        std::string add (double in, double out, const std::string& id, const std::string& onCue = {})
        {
            juce::ValueTree section { "Section" };
            section.setProperty (juce::Identifier ("id"), juce::String (id), nullptr);
            section.setProperty (juce::Identifier ("in"), in, nullptr);
            section.setProperty (juce::Identifier ("out"), out, nullptr);
            document.findById (onCue.empty() ? cueId : onCue).appendChild (section, nullptr);
            return id;
        }

        /** A stored row, from the document. */
        std::string stored (const std::string& sectionId, const char* name) const
        {
            return document.getAttribute ("/godot/section/" + sectionId + "/" + name)
                     .value_or ("(absent)");
        }

        /** A published node, stored or derived, from the tree. */
        std::string published (const std::string& address)
        {
            parameters.markStale();

            tree::EngineState state;
            state.version = "test";

            const auto snapshot = parameters.publish (0, state);
            const auto* node = snapshot->find (address);

            if (node == nullptr || ! node->soleValue().has_value())
                return "(absent)";

            /*  A number spelled as the row would be read back: an index as
                "1", a fade as "0.01", in every locale. */
            return node->soleValue()->isString()
                     ? node->soleValue()->getString()
                     : osc::formatDouble (node->soleValue()->asDouble());
        }

        std::string published (const std::string& sectionId, const char* name)
        {
            return published ("/godot/section/" + sectionId + "/" + name);
        }

        static std::size_t saying (const std::vector<std::string>& sentences, const char* words)
        {
            return static_cast<std::size_t> (std::count_if (sentences.begin(), sentences.end(),
                                                            [words] (const std::string& sentence)
                                                            {
                                                                return sentence.find (words) != std::string::npos;
                                                            }));
        }

        Engine engine;
        doc::ShowDocument document;
        tree::MountTable mounts;
        cue::RunTable runs;
        tree::ParameterTree parameters { document, engine.commands(), mounts, runs };

        std::string listId, cueId;
    };
}

//==============================================================================
TEST_CASE ("section: it is published at an address of its own, with the cue and the position derived")
{
    /*  As a range is: flat, so a client watching one section watches one
        node, and positional, because the order of the sections IS the edited
        timeline. The index counts sections alone, so a range between two of
        them does not move the second. */
    SectionRig rig;

    const auto first = rig.add (0.0, 4.0, "SEC00001");
    REQUIRE (rig.document.createRange (rig.cueId, 1.0, 2.0).ok);
    const auto second = rig.add (10.0, 12.5, "SEC00002");

    CHECK (rig.published (first, "cue") == rig.cueId);
    CHECK (rig.published (second, "cue") == rig.cueId);
    CHECK (rig.published (first, "index") == "0");
    CHECK (rig.published (second, "index") == "1");

    CHECK (rig.stored (first, "in") == "0");
    CHECK (rig.stored (first, "out") == "4");
    CHECK (rig.stored (second, "in") == "10");
    CHECK (rig.stored (second, "out") == "12.5");

    /*  The rows a section gets by default: no trim, the click suppressor's
        fade at each end, a straight curve, no gap (55.9). */
    CHECK (rig.published (first, "trim") == "0");
    CHECK (rig.published (first, "fadeIn") == "0.01");
    CHECK (rig.published (first, "fadeOut") == "0.01");
    CHECK (rig.published (first, "fadeInCurve") == "0");
    CHECK (rig.published (first, "gap") == "0");

    /*  The cue lists them in order: the containment read back. */
    CHECK (rig.published ("/godot/cue/" + rig.cueId + "/sections") == "SEC00001 SEC00002");
}

TEST_CASE ("section: a cue with no sections lists none, and a memo lists nothing at all")
{
    SectionRig rig;

    CHECK (rig.published ("/godot/cue/" + rig.cueId + "/sections").empty());

    const auto memo = rig.document.createCue (rig.listId, 1, "memo", "House to half").id;
    CHECK (rig.published ("/godot/cue/" + memo + "/sections") == "(absent)");
}

TEST_CASE ("section: a section under a movie reads; under a still it is kept, and asleep")
{
    /*  A child of Media and of a movie's Video (namespace draft §55.5). A still
        has no time to cut, but a cut movie whose Source was changed is one with
        sections, and a show that did not open again until 2026-12-26 (BXR):
        kept, and no cut of the picture's. */
    SectionRig rig;

    const auto movie = rig.document.createCue (rig.listId, 1, "video", "Clip").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie + "/source", "movie").ok);
    rig.add (0.0, 2.0, "SEC00003", movie);

    auto xml = doc::CanonicalXml::write (rig.document);
    REQUIRE (xml.find ("<Section") != std::string::npos);

    doc::ShowDocument reopened;
    CHECK (doc::CanonicalXml::read (xml, reopened).ok);
    CHECK (reopened.getAttribute ("/godot/section/SEC00003/out").value_or ("?") == "2");

    const auto still = rig.document.createCue (rig.listId, 2, "video", "Title").id;
    rig.add (0.0, 2.0, "SEC00004", still);
    xml = doc::CanonicalXml::write (rig.document);

    doc::ShowDocument kept;
    CHECK (doc::CanonicalXml::read (xml, kept).ok);
    CHECK (kept.sectionsOf (kept.findById (still)).empty());
    CHECK (kept.sectionsOf (kept.findById (movie)).size() == 1);
    CHECK (doc::CanonicalXml::write (kept) == xml);
}

TEST_CASE ("validate: a section that ends before it begins is a problem; a lock to a movie takes the sound's own away")
{
    SectionRig rig;

    const auto id = rig.add (3.0, 3.0, "SEC00001");
    CHECK (SectionRig::saying (rig.document.validate(), "ends before it begins") == 1u);

    REQUIRE (rig.document.setAttribute ("/godot/section/" + id + "/out", "5").ok);
    CHECK (SectionRig::saying (rig.document.validate(), "ends before it begins") == 0);
    CHECK (rig.document.validate().empty());

    /*  A sound locked to a movie plays on the movie's time (WL): its own
        sections give way to copies of the movie's - none here, the movie
        uncut - and the validator has nothing to say of it (55.5, ADT). */
    const auto movie = rig.document.createCue (rig.listId, 1, "video", "Title").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie + "/source", "movie").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/lockedTo", movie).ok);
    CHECK (rig.document.sectionsOf (rig.document.findById (rig.cueId)).empty());
    CHECK (rig.document.validate().empty());

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/lockedTo", "").ok);
    CHECK (rig.document.validate().empty());
}

TEST_CASE ("validate: an edit source with no sections is a warning, never a refusal")
{
    /*  A frozen edit is its sections, kept for Unfreeze. A bounce a cue was
        pointed at by hand plays; it just has nothing to unfreeze to. */
    SectionRig rig;

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/editSource", "rain.wav").ok);
    CHECK (rig.document.validate().empty());
    CHECK (SectionRig::saying (rig.document.warnings(), "@editSource") == 1u);

    rig.add (0.0, 4.0, "SEC00001");
    CHECK (SectionRig::saying (rig.document.warnings(), "@editSource") == 0);
}

TEST_CASE ("section: it survives a save and a reload, being show state")
{
    /*  §4.10: a section is a decision - which piece of the recording, at what
        trim, joined how - so it is in the show file; `cue` and `index` are
        not, being facts the structure already carries. */
    SectionRig rig;

    const auto id = rig.add (12.0, 30.5, "SEC00001");
    REQUIRE (rig.document.setAttribute ("/godot/section/" + id + "/trim", "-6").ok);
    REQUIRE (rig.document.setAttribute ("/godot/section/" + id + "/fadeIn", "0.25").ok);
    REQUIRE (rig.document.setAttribute ("/godot/section/" + id + "/fadeOutCurve", "-0.5").ok);
    REQUIRE (rig.document.setAttribute ("/godot/section/" + id + "/gap", "1.5").ok);

    const auto xml = doc::CanonicalXml::write (rig.document);

    CHECK (xml.find ("<Section") != std::string::npos);
    CHECK (xml.find ("index=") == std::string::npos);

    doc::ShowDocument reopened;
    REQUIRE (doc::CanonicalXml::read (xml, reopened).ok);

    CHECK (reopened.getAttribute ("/godot/section/" + id + "/in").value_or ("?") == "12");
    CHECK (reopened.getAttribute ("/godot/section/" + id + "/out").value_or ("?") == "30.5");
    CHECK (reopened.getAttribute ("/godot/section/" + id + "/trim").value_or ("?") == "-6");
    CHECK (reopened.getAttribute ("/godot/section/" + id + "/fadeIn").value_or ("?") == "0.25");
    CHECK (reopened.getAttribute ("/godot/section/" + id + "/fadeOutCurve").value_or ("?") == "-0.5");
    CHECK (reopened.getAttribute ("/godot/section/" + id + "/gap").value_or ("?") == "1.5");
    CHECK (reopened.validate().empty());
}

//==============================================================================
/*  THE EDIT'S COMMANDS, AND THE CARRY (namespace draft §55, ADO).

    The methods are driven directly where the question is what they do to the
    document, and through the engine where the question is the record, the
    step or the road: `node.set`, `object.move` and `object.delete` must carry
    exactly as `section.*` does, since a client using the generic verbs must
    never leave a lane behind.
*/
namespace
{
    struct EditRig : SectionRig
    {
        EditRig()
        {
            REQUIRE (document.setAttribute ("/godot/cue/" + cueId + "/file", "rain.wav").ok);

            /*  The hook serve sets: one transaction per applied command, which
                is what makes a carry one undo step with the edit it followed. */
            engine.setBeforeApply ([this] (const Command& appliedCommand, const Event& submitted,
                                           const std::vector<osc::Value>& coerced, std::int64_t tickIndex)
                                   {
                                       document.beginTransaction (appliedCommand.name, tickIndex,
                                                                  submitted.origin, coerced);
                                   });

            doc::registerDocumentCommands (engine.commands(), document);
            /*  What the session knows of its two files: the sound's length,
                and the movie's length, frame rate and codec - the last two a
                case's to change (55.5, ADT, ADX). */
            doc::MediaFacts facts;
            facts.lengthOf = [] (const std::string& file) { return file == "rain.wav" || file == "clip.mov" ? 30.0 : 0.0; };
            facts.frameRateOf = [this] (const std::string& file) { return file == "clip.mov" ? movieFps : 0.0; };
            facts.codecOf = [this] (const std::string& file) { return file == "clip.mov" ? movieCodec : std::string {}; };
            doc::registerSectionCommands (engine.commands(), document, std::move (facts));
            engine.log().openInMemory ({});
        }

        /** One command through the engine; how many it applied. */
        std::size_t apply (const std::string& command, std::vector<osc::Value> args)
        {
            REQUIRE (engine.submit (origin::cli, command, std::move (args)));
            return engine.processTick (++tick).applied;
        }

        std::string split (double at)
        {
            const auto edit = document.splitSection (cueId, at, 30.0, {});
            REQUIRE (edit.ok);
            return edit.id;
        }

        std::vector<std::string> ids() const
        {
            std::vector<std::string> out;

            for (const auto& section : document.sectionsOf (document.findById (cueId)))
                out.push_back (section.id);

            return out;
        }

        std::string lane() const
        {
            return document.getAttribute ("/godot/cue/" + cueId + "/levelLane").value_or ("?");
        }

        double seconds (const std::string& address) const
        {
            return osc::parseDouble (document.getAttribute (address).value_or ("x")).value_or (-1.0);
        }

        std::int64_t tick = 0;
        double movieFps = 25.0;
        std::string movieCodec = "Hap1";
    };
}

TEST_CASE ("section.split: the first cut makes the whole file first, then cuts it; a cut, the top and the end divide nothing")
{
    EditRig rig;

    const auto second = rig.split (10.0);
    auto ids = rig.ids();

    REQUIRE (ids.size() == 2);
    CHECK (ids[1] == second);
    CHECK (doc::Id::isValid (ids[0]));
    CHECK (rig.stored (ids[0], "in") == "0");
    CHECK (rig.stored (ids[0], "out") == "10");
    CHECK (rig.stored (second, "in") == "10");
    CHECK (rig.stored (second, "out") == "30");

    CHECK (rig.document.splitSection (rig.cueId, 10.0, 30.0, {}).reason == "bad-value");
    CHECK (rig.document.splitSection (rig.cueId, 0.0, 30.0, {}).reason == "bad-value");
    CHECK (rig.document.splitSection (rig.cueId, 30.0, 30.0, {}).reason == "bad-value");
    CHECK (rig.document.splitSection (rig.cueId, 31.0, 30.0, {}).reason == "bad-value");

    /*  The second half lands directly after the piece it was cut from, with
        its trim. */
    REQUIRE (rig.document.setAttribute ("/godot/section/" + second + "/trim", "-6").ok);
    const auto third = rig.split (20.0);
    ids = rig.ids();

    REQUIRE (ids.size() == 3);
    CHECK (ids[1] == second);
    CHECK (ids[2] == third);
    CHECK (rig.stored (second, "out") == "20");
    CHECK (rig.stored (third, "in") == "20");
    CHECK (rig.stored (third, "trim") == "-6");

    /*  No length known and no section yet: nothing to make the whole from. */
    const auto other = rig.document.createCue (rig.listId, 1, "media", "Wind").id;
    CHECK (rig.document.splitSection (other, 1.0, 0.0, {}).reason == "bad-value");

    const auto memo = rig.document.createCue (rig.listId, 2, "memo", "Note").id;
    CHECK (rig.document.splitSection (memo, 1.0, 10.0, {}).reason == "type-mismatch");
    CHECK (rig.document.splitSection ("NOTACUE1", 1.0, 10.0, {}).reason == "unknown-id");
}

TEST_CASE ("section.split: the record carries the identifier drawn and the length the session knew")
{
    EditRig rig;

    CHECK (rig.apply ("section.split", { osc::Value::string (rig.cueId), osc::Value::float64 (12.0) }) == 1u);

    const auto parsed = LogFile::parse (rig.engine.log().contents());

    REQUIRE (parsed.records.size() == 1u);
    REQUIRE (parsed.records[0].kind == LogRecord::Kind::applied);
    REQUIRE (parsed.records[0].args.size() == 4);

    const auto ids = rig.ids();
    REQUIRE (ids.size() == 2);
    CHECK (parsed.records[0].args[2].getString() == ids[1]);
    CHECK (parsed.records[0].args[3].asDouble() == doctest::Approx (30.0));
    CHECK (rig.stored (ids[0], "out") == "12");
}

TEST_CASE ("section.join: only a cut that is still one in the file can be taken back")
{
    EditRig rig;

    const auto second = rig.split (10.0);
    const auto first = rig.ids()[0];

    CHECK (rig.document.joinSection (second).reason == "bad-value");   // nothing after it

    REQUIRE (rig.document.joinSection (first).ok);
    auto ids = rig.ids();
    REQUIRE (ids.size() == 1u);
    CHECK (ids[0] == first);
    CHECK (rig.stored (first, "out") == "30");
    CHECK_FALSE (rig.document.findById (second).isValid());

    /*  Parted by a move, the two are no longer one in the file. */
    const auto again = rig.split (10.0);
    REQUIRE (rig.document.moveSection (again, 0).ok);
    CHECK (rig.document.joinSection (again).reason == "bad-value");
}

TEST_CASE ("section.move: the lane, the ranges and the fades go with the sound, in one step")
{
    EditRig rig;

    rig.split (10.0);
    rig.split (20.0);
    const auto ids = rig.ids();   // the intro, the verse, the chorus
    REQUIRE (ids.size() == 3);

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/levelLane", "12 0 14 -20 16 -20 18 0").ok);
    const auto inVerse = rig.document.createRange (rig.cueId, 12.0, 18.0).id;
    const auto across = rig.document.createRange (rig.cueId, 5.0, 25.0).id;
    REQUIRE (rig.document.setAttribute ("/godot/section/" + ids[2] + "/fadeIn", "0.5").ok);
    REQUIRE (rig.document.setAttribute ("/godot/section/" + ids[0] + "/fadeIn", "0.3").ok);

    CHECK (rig.apply ("section.move", { osc::Value::string (ids[2]), osc::Value::int32 (0) }) == 1u);

    CHECK (rig.ids() == std::vector<std::string> { ids[2], ids[0], ids[1] });
    CHECK (rig.lane() == "22 0 24 -20 26 -20 28 0");
    CHECK (rig.seconds ("/godot/range/" + inVerse + "/in") == doctest::Approx (22.0));
    CHECK (rig.seconds ("/godot/range/" + inVerse + "/out") == doctest::Approx (28.0));
    CHECK_FALSE (rig.document.findById (across).isValid());   // the two sides of the move

    /*  The intro now follows the chorus, and its in point is the file's
        start: nothing before it for a fade centred on the join, so it is a
        hard cut. The chorus's own fade in is kept - at the front, a fade
        from silence inside it (55.9). */
    CHECK (rig.seconds ("/godot/section/" + ids[0] + "/fadeIn") == doctest::Approx (0.0));
    CHECK (rig.seconds ("/godot/section/" + ids[2] + "/fadeIn") == doctest::Approx (0.5));

    /*  One undo puts all of it back. */
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.ids() == ids);
    CHECK (rig.lane() == "12 0 14 -20 16 -20 18 0");
    CHECK (rig.document.findById (across).isValid());
    CHECK (rig.seconds ("/godot/range/" + inVerse + "/in") == doctest::Approx (12.0));
    CHECK (rig.seconds ("/godot/section/" + ids[0] + "/fadeIn") == doctest::Approx (0.3));
}

TEST_CASE ("section.move: the start offset goes with the sound, and nought stays nought")
{
    EditRig rig;

    rig.split (10.0);
    rig.split (20.0);
    const auto ids = rig.ids();

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/startOffset", "22").ok);
    REQUIRE (rig.document.moveSection (ids[2], 0).ok);
    CHECK (rig.seconds ("/godot/cue/" + rig.cueId + "/startOffset") == doctest::Approx (2.0));

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/startOffset", "0").ok);
    REQUIRE (rig.document.moveSection (ids[2], 2).ok);
    CHECK (rig.seconds ("/godot/cue/" + rig.cueId + "/startOffset") == doctest::Approx (0.0));
    CHECK (rig.ids() == ids);
}

TEST_CASE ("section.remove: what sat on the removed material goes with it, and the last one gone is the file again")
{
    EditRig rig;

    rig.split (10.0);
    rig.split (20.0);
    const auto ids = rig.ids();

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/levelLane", "5 0 12 -20 18 -20 25 0").ok);
    const auto inVerse = rig.document.createRange (rig.cueId, 12.0, 18.0).id;
    const auto across = rig.document.createRange (rig.cueId, 5.0, 25.0).id;

    REQUIRE (rig.document.removeSection (ids[1]).ok);
    CHECK (rig.ids() == std::vector<std::string> { ids[0], ids[2] });
    CHECK (rig.lane() == "5 0 15 0");
    CHECK_FALSE (rig.document.findById (inVerse).isValid());
    CHECK (rig.seconds ("/godot/range/" + across + "/in") == doctest::Approx (5.0));
    CHECK (rig.seconds ("/godot/range/" + across + "/out") == doctest::Approx (15.0));

    /*  The intro gone too: the chorus is the whole edit, its point at five,
        the range what was left of it over the chorus. */
    REQUIRE (rig.document.removeSection (ids[0]).ok);
    CHECK (rig.lane() == "5 0");
    CHECK (rig.seconds ("/godot/range/" + across + "/in") == doctest::Approx (0.0));
    CHECK (rig.seconds ("/godot/range/" + across + "/out") == doctest::Approx (5.0));

    /*  The last one gone: the cue plays its file, and the points are carried
        back to the file's own time - the chorus's point to the chorus. */
    REQUIRE (rig.document.removeSection (ids[2]).ok);
    CHECK (rig.ids().empty());
    CHECK (rig.lane() == "25 0");
    CHECK (rig.seconds ("/godot/range/" + across + "/in") == doctest::Approx (20.0));
    CHECK (rig.seconds ("/godot/range/" + across + "/out") == doctest::Approx (25.0));
}

TEST_CASE ("section.clear: everything carried back to the file's own time")
{
    EditRig rig;

    rig.split (10.0);
    rig.split (20.0);
    const auto ids = rig.ids();
    REQUIRE (rig.document.moveSection (ids[2], 0).ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/levelLane", "2 -6 12 0").ok);

    CHECK (rig.document.clearSections (rig.cueId).ok);
    CHECK (rig.ids().empty());
    CHECK (rig.lane() == "2 0 22 -6");
    CHECK (rig.document.clearSections (rig.cueId).reason == "bad-value");
}

TEST_CASE ("section: every road carries - node.set on an edge, object.move and object.delete")
{
    EditRig rig;

    rig.split (10.0);
    rig.split (20.0);
    const auto ids = rig.ids();
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/levelLane", "5 0 9 -3 15 -6").ok);

    /*  An out point written as a node is an edge moved: the point on the
        sliver cut away goes, the rest shifts. And the record is the one
        node.set that was sent. */
    CHECK (rig.apply ("node.set", { osc::Value::string ("/godot/section/" + ids[0] + "/out"), osc::Value::string ("8") }) == 1u);
    CHECK (rig.stored (ids[0], "out") == "8");
    CHECK (rig.lane() == "5 0 13 -6");

    const auto parsed = LogFile::parse (rig.engine.log().contents());
    REQUIRE (parsed.records.size() == 1u);
    CHECK (parsed.records[0].command == "node.set");

    /*  The generic move and delete carry as the section verbs do. */
    REQUIRE (rig.document.move (ids[2], rig.cueId, 0).ok);
    CHECK (rig.ids() == std::vector<std::string> { ids[2], ids[0], ids[1] });
    CHECK (rig.lane() == "15 0 23 -6");

    REQUIRE (rig.document.remove (ids[2]).ok);
    CHECK (rig.ids() == std::vector<std::string> { ids[0], ids[1] });
    CHECK (rig.lane() == "5 0 13 -6");

    /*  Into another cue a section goes nowhere. */
    const auto other = rig.document.createCue (rig.listId, 1, "media", "Wind").id;
    CHECK (rig.document.move (ids[0], other, 0).reason == "bad-address");
}

TEST_CASE ("section: a fade written is held to the material, and a trim and a curve are plain writes")
{
    EditRig rig;

    /*  The verse taken out, closing up: the chorus (in at twenty) now meets
        the intro at a real join. */
    rig.split (10.0);
    rig.split (20.0);
    REQUIRE (rig.document.removeSection (rig.ids()[1]).ok);
    const auto ids = rig.ids();
    REQUIRE (ids.size() == 2u);

    /*  Twice the in point would allow forty; the chorus's ten seconds hold
        half of it centred, so twenty. */
    REQUIRE (rig.document.setAttribute ("/godot/section/" + ids[1] + "/fadeIn", "25").ok);
    CHECK (rig.seconds ("/godot/section/" + ids[1] + "/fadeIn") == doctest::Approx (20.0));
    CHECK (rig.document.setAttribute ("/godot/section/" + ids[1] + "/fadeIn", "-1").reason == "bad-value");
    CHECK (rig.document.setAttribute ("/godot/section/" + ids[1] + "/fadeIn", "soon").reason == "type-mismatch");

    REQUIRE (rig.document.setAttribute ("/godot/section/" + ids[1] + "/fadeInCurve", "0.4").ok);
    CHECK (rig.stored (ids[1], "fadeInCurve") == "0.4");
    CHECK (rig.document.setAttribute ("/godot/section/" + ids[1] + "/fadeInCurve", "2").reason == "type-mismatch");

    REQUIRE (rig.document.setAttribute ("/godot/section/" + ids[1] + "/trim", "-4.5").ok);
    CHECK (rig.stored (ids[1], "trim") == "-4.5");
    CHECK (rig.document.setAttribute ("/godot/section/" + ids[1] + "/trim", "13").reason == "type-mismatch");   // the row's range, as every row's
}

TEST_CASE ("media.frozen and media.unfreeze: the file swapped, the sections kept, every edit refused in between")
{
    EditRig rig;

    rig.split (10.0);
    const auto ids = rig.ids();
    const auto base = "/godot/cue/" + rig.cueId + "/";

    /*  Only an open edit, onto the file it was made from. */
    CHECK (rig.document.freezeEdit (rig.cueId, "wind.wav", "rain (edit).wav").reason == "bad-value");
    CHECK (rig.document.unfreezeEdit (rig.cueId).reason == "bad-value");

    CHECK (rig.apply ("media.frozen", { osc::Value::string (rig.cueId), osc::Value::string ("rain.wav"),
                                        osc::Value::string ("rain (edit).wav") }) == 1u);

    CHECK (rig.document.getAttribute (base + "file").value_or ("?") == "rain (edit).wav");
    CHECK (rig.document.getAttribute (base + "editSource").value_or ("?") == "rain.wav");
    CHECK (rig.ids() == ids);
    CHECK (rig.document.isFrozenEdit (rig.document.findById (rig.cueId)));
    CHECK_FALSE (rig.document.hasOpenEdit (rig.document.findById (rig.cueId)));

    CHECK (rig.document.splitSection (rig.cueId, 5.0, 30.0, {}).reason == "frozen");
    CHECK (rig.document.moveSection (ids[1], 0).reason == "frozen");
    CHECK (rig.document.removeSection (ids[1]).reason == "frozen");
    CHECK (rig.document.trimSection (ids[1], 10.0, 20.0).reason == "frozen");
    CHECK (rig.document.joinSection (ids[0]).reason == "frozen");
    CHECK (rig.document.clearSections (rig.cueId).reason == "frozen");
    CHECK (rig.document.setAttribute ("/godot/section/" + ids[1] + "/trim", "-3").reason == "frozen");
    CHECK (rig.document.setAttribute ("/godot/section/" + ids[1] + "/in", "11").reason == "frozen");
    CHECK (rig.document.freezeEdit (rig.cueId, "rain (edit).wav", "x.wav").reason == "bad-value");

    /*  Undone, the swap is undone whole. */
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.document.getAttribute (base + "file").value_or ("?") == "rain.wav");
    CHECK (rig.document.getAttribute (base + "editSource").value_or ("?").empty());
    CHECK (rig.document.hasOpenEdit (rig.document.findById (rig.cueId)));

    REQUIRE (rig.document.freezeEdit (rig.cueId, "rain.wav", "rain (edit).wav").ok);
    CHECK (rig.apply ("media.unfreeze", { osc::Value::string (rig.cueId) }) == 1u);
    CHECK (rig.document.getAttribute (base + "file").value_or ("?") == "rain.wav");
    CHECK (rig.document.getAttribute (base + "editSource").value_or ("?").empty());
    CHECK (rig.ids() == ids);
    REQUIRE (rig.document.splitSection (rig.cueId, 5.0, 30.0, {}).ok);
}

TEST_CASE ("section: a sound locked to a movie and a locked show refuse every section edit")
{
    EditRig rig;

    rig.split (10.0);
    const auto ids = rig.ids();

    /*  Locked to a movie, the sound's own cut gives way to the movie's
        sections, copied - none, the movie uncut - and every verb on the
        sound answers that the movie leads (55.5). */
    const auto movie = rig.document.createCue (rig.listId, 1, "video", "Title").id;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + movie + "/source", "movie").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/lockedTo", movie).ok);
    CHECK (rig.ids().empty());
    CHECK (rig.document.findById (ids[1]).isValid() == false);
    CHECK (rig.document.splitSection (rig.cueId, 5.0, 30.0, {}).reason == "locked-to-movie");
    CHECK (rig.document.clearSections (rig.cueId).reason == "locked-to-movie");
    CHECK (rig.document.freezeEdit (rig.cueId, "rain.wav", "rain (edit).wav").reason == "locked-to-movie");
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/lockedTo", "").ok);

    /*  Unlocked, the sound is its own to cut again. */
    rig.split (10.0);
    const auto fresh = rig.ids();
    REQUIRE (fresh.size() == 2u);

    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
    CHECK (rig.document.splitSection (rig.cueId, 5.0, 30.0, {}).reason == "locked");
    CHECK (rig.document.removeSection (fresh[1]).reason == "locked");
    CHECK (rig.document.setAttribute ("/godot/section/" + fresh[1] + "/in", "11").reason == "locked");
    CHECK (rig.document.freezeEdit (rig.cueId, "rain.wav", "rain (edit).wav").reason == "locked");
    CHECK (rig.document.unfreezeEdit (rig.cueId).reason == "locked");
}

//==============================================================================
/*  A MOVIE'S EDIT, AND ITS SOUND IN STEP (namespace draft §55.5). */

namespace
{
    struct MovieRig : EditRig
    {
        MovieRig()
        {
            movieId = document.createCue (listId, 2, "video", "Clip").id;
            REQUIRE (document.setAttribute ("/godot/cue/" + movieId + "/source", "movie").ok);
            REQUIRE (document.setAttribute ("/godot/cue/" + movieId + "/file", "clip.mov").ok);

            soundId = document.createCue (listId, 3, "media", "Clip (sound)").id;
            REQUIRE (document.setAttribute ("/godot/cue/" + soundId + "/file", "clip (sound).wav").ok);
            REQUIRE (document.setAttribute ("/godot/cue/" + soundId + "/lockedTo", movieId).ok);

            video::registerConversionCommands (engine.commands(), document, nullptr);
        }

        std::string splitMovie (double at)
        {
            const auto edit = document.splitSection (movieId, at, 30.0, {});
            REQUIRE (edit.ok);
            return edit.id;
        }

        std::vector<doc::Section> of (const std::string& cue) const
        {
            return document.sectionsOf (document.findById (cue));
        }

        std::string text (const std::string& address) const
        {
            return document.getAttribute (address).value_or ("?");
        }

        std::string movieId, soundId;
    };
}

TEST_CASE ("section: a movie's sections are copied onto its locked sound, which refuses a direct edit")
{
    MovieRig rig;

    rig.splitMovie (10.0);
    rig.splitMovie (20.0);

    auto movie = rig.of (rig.movieId);
    auto sound = rig.of (rig.soundId);
    REQUIRE (movie.size() == 3u);
    REQUIRE (sound.size() == 3u);

    for (std::size_t i = 0; i < 3; ++i)
    {
        CHECK (sound[i].in == doctest::Approx (movie[i].in));
        CHECK (sound[i].out == doctest::Approx (movie[i].out));
        CHECK (doc::Id::isValid (sound[i].id));
        CHECK (sound[i].id != movie[i].id);
    }

    /*  A trim typed on the movie's section lands on the sound's; a move and a
        removal on the movie are followed. */
    REQUIRE (rig.document.setAttribute ("/godot/section/" + movie[1].id + "/trim", "-6").ok);
    CHECK (rig.of (rig.soundId)[1].trimDb == doctest::Approx (-6.0));

    REQUIRE (rig.document.moveSection (movie[2].id, 0).ok);
    movie = rig.of (rig.movieId);
    sound = rig.of (rig.soundId);
    CHECK (movie[0].in == doctest::Approx (20.0));
    CHECK (sound[0].in == doctest::Approx (20.0));
    CHECK (sound[1].in == doctest::Approx (0.0));

    REQUIRE (rig.document.removeSection (movie[1].id).ok);
    CHECK (rig.of (rig.soundId).size() == 2u);

    /*  A split taken back on the movie: the sound's copies become one too. */
    rig.splitMovie (5.0);
    REQUIRE (rig.of (rig.soundId).size() == 3u);
    movie = rig.of (rig.movieId);
    REQUIRE (rig.document.joinSection (movie[0].id).ok);
    CHECK (rig.of (rig.soundId).size() == 2u);

    /*  The sound's copies are the movie's to change. */
    const auto copy = rig.of (rig.soundId)[0].id;
    CHECK (rig.document.trimSection (copy, 1.0, 2.0).reason == "locked-to-movie");
    CHECK (rig.document.moveSection (copy, 1).reason == "locked-to-movie");
    CHECK (rig.document.removeSection (copy).reason == "locked-to-movie");
    CHECK (rig.document.setAttribute ("/godot/section/" + copy + "/in", "1").reason == "locked-to-movie");
    CHECK (rig.document.splitSection (rig.soundId, 5.0, 30.0, {}).reason == "locked-to-movie");
    CHECK (rig.document.clearSections (rig.soundId).reason == "locked-to-movie");

    /*  The movie's edit cleared: the copies go. A still has no time to cut. */
    REQUIRE (rig.document.clearSections (rig.movieId).ok);
    CHECK (rig.of (rig.soundId).empty());

    const auto still = rig.document.createCue (rig.listId, 4, "video", "Title").id;
    CHECK (rig.document.splitSection (still, 5.0, 30.0, {}).reason == "type-mismatch");
}

TEST_CASE ("section: a movie's sound keeps its own lane on the one timeline, and its ranges are the movie's")
{
    MovieRig rig;

    rig.splitMovie (10.0);
    rig.splitMovie (20.0);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.soundId + "/levelLane", "12 0 14 -20 16 -20 18 0").ok);
    const auto range = rig.document.createRange (rig.movieId, 12.0, 18.0).id;

    const auto movie = rig.of (rig.movieId);
    REQUIRE (rig.document.moveSection (movie[2].id, 0).ok);

    CHECK (rig.text ("/godot/cue/" + rig.soundId + "/levelLane") == "22 0 24 -20 26 -20 28 0");
    CHECK (rig.seconds ("/godot/range/" + range + "/in") == doctest::Approx (22.0));
    CHECK (rig.seconds ("/godot/range/" + range + "/out") == doctest::Approx (28.0));

    /*  The sound's range is the movie's, copied by position. */
    const auto sound = rig.document.findById (rig.soundId);
    std::vector<juce::ValueTree> soundRanges;

    for (const auto& child : sound)
        if (child.hasType ("Range"))
            soundRanges.push_back (child);

    REQUIRE (soundRanges.size() == 1u);
    CHECK (static_cast<double> (soundRanges[0].getProperty ("in")) == doctest::Approx (22.0));
}

TEST_CASE ("media.frozen and media.unfreeze: a movie and its sound as one pair, in one step")
{
    MovieRig rig;
    rig.splitMovie (10.0);

    const auto movieBase = "/godot/cue/" + rig.movieId + "/";
    const auto soundBase = "/godot/cue/" + rig.soundId + "/";

    /*  A movie whose sound has sections freezes with it, or not at all; the
        sound alone never. */
    CHECK (rig.document.freezeEdit (rig.movieId, "clip.mov", "clip (edit).mov").reason == "bad-value");
    CHECK (rig.document.freezeEdit (rig.soundId, "clip (sound).wav", "x.wav").reason == "locked-to-movie");
    CHECK (rig.document.freezeEdit (rig.movieId, "clip.mov", "clip (edit).mov",
                                    rig.cueId, "rain.wav", "rain (edit).wav").reason == "bad-value");   // not its sound

    CHECK (rig.apply ("media.frozen", { osc::Value::string (rig.movieId), osc::Value::string ("clip.mov"),
                                        osc::Value::string ("clip (edit).mov"), osc::Value::string (rig.soundId),
                                        osc::Value::string ("clip (sound).wav"), osc::Value::string ("clip (sound) (edit).wav") }) == 1u);

    CHECK (rig.text (movieBase + "file") == "clip (edit).mov");
    CHECK (rig.text (movieBase + "editSource") == "clip.mov");
    CHECK (rig.text (soundBase + "file") == "clip (sound) (edit).wav");
    CHECK (rig.text (soundBase + "editSource") == "clip (sound).wav");
    CHECK (rig.of (rig.movieId).size() == 2u);
    CHECK (rig.of (rig.soundId).size() == 2u);
    CHECK (rig.document.splitSection (rig.movieId, 5.0, 30.0, {}).reason == "frozen");

    /*  One undo puts all four back. */
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.text (movieBase + "file") == "clip.mov");
    CHECK (rig.text (movieBase + "editSource").empty());
    CHECK (rig.text (soundBase + "file") == "clip (sound).wav");
    CHECK (rig.text (soundBase + "editSource").empty());

    REQUIRE (rig.document.freezeEdit (rig.movieId, "clip.mov", "clip (edit).mov",
                                      rig.soundId, "clip (sound).wav", "clip (sound) (edit).wav").ok);
    CHECK (rig.document.unfreezeEdit (rig.soundId).reason == "locked-to-movie");

    CHECK (rig.apply ("media.unfreeze", { osc::Value::string (rig.movieId) }) == 1u);
    CHECK (rig.text (movieBase + "file") == "clip.mov");
    CHECK (rig.text (soundBase + "file") == "clip (sound).wav");
    CHECK (rig.text (soundBase + "editSource").empty());
    REQUIRE (rig.document.splitSection (rig.movieId, 5.0, 30.0, {}).ok);
}

TEST_CASE ("media.converted: a cut moves a movie's sections and its sound's copies back, and leaves the ranges on the edited timeline")
{
    MovieRig rig;
    rig.splitMovie (10.0);

    //  Its first six seconds trimmed away, so what it plays of the file begins at 6.
    REQUIRE (rig.document.setAttribute ("/godot/section/" + rig.of (rig.movieId)[0].id + "/in", "6").ok);
    const auto range = rig.document.createRange (rig.movieId, 12.0, 18.0).id;

    /*  THE PART IT USES IS ITS SECTIONS' (audit 2026-12-27, beside gpu-8), ten
        seconds either side, and not its ranges': 12 to 18 of the edit are not 12 to
        18 of the file. */
    CHECK (video::usedSpanOf (rig.document, "clip.mov").start == doctest::Approx (0.0));
    CHECK (video::usedSpanOf (rig.document, "clip.mov").end == doctest::Approx (40.0));

    CHECK (rig.apply ("media.converted", { osc::Value::string ("clip.mov"), osc::Value::string ("clip (Hap).mov"),
                                           osc::Value::float64 (5.0) }) == 1u);

    CHECK (rig.text ("/godot/cue/" + rig.movieId + "/file") == "clip (Hap).mov");

    const auto movie = rig.of (rig.movieId);
    const auto sound = rig.of (rig.soundId);
    REQUIRE (movie.size() == 2u);
    REQUIRE (sound.size() == 2u);
    CHECK (movie[0].in == doctest::Approx (1.0));
    CHECK (movie[0].out == doctest::Approx (5.0));
    CHECK (movie[1].in == doctest::Approx (5.0));
    CHECK (movie[1].out == doctest::Approx (25.0));
    CHECK (sound[1].in == doctest::Approx (5.0));
    CHECK (sound[1].out == doctest::Approx (25.0));

    /*  The range is on the edited timeline, which the cut does not move. */
    CHECK (rig.seconds ("/godot/range/" + range + "/in") == doctest::Approx (12.0));
    CHECK (rig.seconds ("/godot/range/" + range + "/out") == doctest::Approx (18.0));

    //  And one whose edit by now reaches past what was kept stays on the original.
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    REQUIRE (rig.text ("/godot/cue/" + rig.movieId + "/file") == "clip.mov");
    CHECK (rig.apply ("media.converted", { osc::Value::string ("clip.mov"), osc::Value::string ("clip (Hap).mov"),
                                           osc::Value::float64 (5.0), osc::Value::string (""), osc::Value::int32 (1),
                                           osc::Value::string (""), osc::Value::float64 (20.0) }) == 1u);
    CHECK (rig.text ("/godot/cue/" + rig.movieId + "/file") == "clip.mov");
    CHECK (rig.of (rig.movieId)[1].in == doctest::Approx (10.0));
}

TEST_CASE ("validate: a sound's sections that are not its movie's are a problem")
{
    MovieRig rig;
    rig.splitMovie (10.0);
    CHECK (rig.document.validate().empty());

    /*  A section of the sound's own, appended by hand: not the movie's. */
    juce::ValueTree extra { "Section" };
    extra.setProperty (juce::Identifier ("id"), juce::String ("SEC00009"), nullptr);
    extra.setProperty (juce::Identifier ("in"), 1.0, nullptr);
    extra.setProperty (juce::Identifier ("out"), 2.0, nullptr);
    rig.document.findById (rig.soundId).appendChild (extra, nullptr);

    CHECK (SectionRig::saying (rig.document.validate(), "not the movie's section 3") == 1);
}

//==============================================================================
/*  THE GRID AT THE VERBS, AND THE HAP REFUSAL (namespace draft §55.5, ADT,
    ADX): a movie's cut lands on its nearest frame, the snapped number and the
    rate written back on the record; a session that knows the file refuses a
    movie that is not HAP, or not read yet, in words. */

namespace
{
    std::vector<LogRecord> appliedRecords (Engine& engine)
    {
        std::vector<LogRecord> out;

        for (const auto& record : LogFile::parse (engine.log().contents()).records)
            if (record.kind == LogRecord::Kind::applied)
                out.push_back (record);

        return out;
    }
}

TEST_CASE ("section.split and section.trim: a movie's cut lands on its nearest frame, written back with the rate; a sound's does not")
{
    MovieRig rig;   // clip.mov at 25 a second, Hap1

    /*  1.01 s x 25 is frame 25.25: frame 25, one second. 1.03 x 25 is 25.75:
        frame 26, 1.04 s. */
    REQUIRE (rig.apply ("section.split", { osc::Value::string (rig.movieId), osc::Value::float64 (1.01) }) == 1u);
    auto movie = rig.of (rig.movieId);
    REQUIRE (movie.size() == 2u);
    CHECK (movie[0].out == doctest::Approx (1.0));
    CHECK (movie[1].in == doctest::Approx (1.0));
    CHECK (rig.of (rig.soundId)[1].in == doctest::Approx (1.0));

    REQUIRE (rig.apply ("section.split", { osc::Value::string (rig.movieId), osc::Value::float64 (1.03) }) == 1u);
    movie = rig.of (rig.movieId);
    REQUIRE (movie.size() == 3u);
    CHECK (movie[1].out == doctest::Approx (1.04));
    CHECK (movie[2].in == doctest::Approx (1.04));

    /*  Within half a frame of the top, and of a cut: nothing to divide. */
    CHECK (rig.apply ("section.split", { osc::Value::string (rig.movieId), osc::Value::float64 (0.01) }) == 0u);
    CHECK (rig.engine.lastError().find ("bad-value") != std::string::npos);
    CHECK (rig.apply ("section.split", { osc::Value::string (rig.movieId), osc::Value::float64 (0.99) }) == 0u);
    CHECK (rig.engine.lastError().find ("bad-value") != std::string::npos);

    /*  A trim's two edges snap too: 1.013 is frame 25.3, 2.98 is 74.5 - up. */
    REQUIRE (rig.apply ("section.trim", { osc::Value::string (movie[1].id), osc::Value::float64 (1.013),
                                          osc::Value::float64 (2.98) }) == 1u);
    CHECK (rig.stored (movie[1].id, "in") == "1");
    CHECK (rig.stored (movie[1].id, "out") == "3");
    CHECK (rig.of (rig.soundId)[1].out == doctest::Approx (3.0));

    /*  A sound is cut where it was asked. */
    REQUIRE (rig.apply ("section.split", { osc::Value::string (rig.cueId), osc::Value::float64 (1.02) }) == 1u);
    CHECK (rig.stored (rig.ids()[0], "out") == "1.02");

    /*  THE RECORD: the snapped seconds and the rate, after the arguments the
        verb already wrote back; the sound's record as it was. */
    const auto records = appliedRecords (rig.engine);
    REQUIRE (records.size() == 4u);

    REQUIRE (records[0].args.size() == 5u);
    CHECK (records[0].args[1].asDouble() == doctest::Approx (1.0));
    CHECK (records[0].args[3].asDouble() == doctest::Approx (30.0));
    CHECK (records[0].args[4].asDouble() == doctest::Approx (25.0));
    CHECK (records[1].args[1].asDouble() == doctest::Approx (1.04));

    REQUIRE (records[2].args.size() == 4u);
    CHECK (records[2].args[1].asDouble() == doctest::Approx (1.0));
    CHECK (records[2].args[2].asDouble() == doctest::Approx (3.0));
    CHECK (records[2].args[3].asDouble() == doctest::Approx (25.0));

    REQUIRE (records[3].args.size() == 4u);
    CHECK (records[3].args[1].asDouble() == doctest::Approx (1.02));
}

TEST_CASE ("section.*: a movie that is not read yet, or not HAP, refuses every verb in words; read and HAP, it goes on")
{
    MovieRig rig;
    rig.splitMovie (10.0);
    const auto movie = rig.of (rig.movieId);

    const auto refused = [&rig] (const std::string& command, std::vector<osc::Value> args, const char* words)
    {
        if (rig.apply (command, std::move (args)) != 0u)
            return false;

        const auto error = rig.engine.lastError();
        return error.find ("bad-value") != std::string::npos && error.find (words) != std::string::npos;
    };

    rig.movieCodec = "";
    CHECK (refused ("section.split", { osc::Value::string (rig.movieId), osc::Value::float64 (5.0) }, "not read yet"));
    CHECK (refused ("section.join", { osc::Value::string (movie[0].id) }, "not read yet"));

    rig.movieCodec = "avc1";
    CHECK (refused ("section.split", { osc::Value::string (rig.movieId), osc::Value::float64 (5.0) }, "convert the movie to HAP first"));
    CHECK (refused ("section.trim", { osc::Value::string (movie[1].id), osc::Value::float64 (11.0), osc::Value::float64 (30.0) },
                    "convert the movie to HAP first"));
    CHECK (refused ("section.move", { osc::Value::string (movie[1].id), osc::Value::int32 (0) }, "Show > Convert the movie to HAP"));
    CHECK (refused ("section.remove", { osc::Value::string (movie[1].id) }, "convert the movie to HAP first"));
    CHECK (refused ("section.clear", { osc::Value::string (rig.movieId) }, "convert the movie to HAP first"));
    CHECK (rig.of (rig.movieId).size() == 2u);

    /*  HAP but its frames not counted yet: the same words. */
    rig.movieCodec = "HapY";
    rig.movieFps = 0.0;
    CHECK (refused ("section.split", { osc::Value::string (rig.movieId), osc::Value::float64 (5.0) }, "not read yet"));

    /*  The sound beside it was never in question. */
    REQUIRE (rig.apply ("section.split", { osc::Value::string (rig.cueId), osc::Value::float64 (5.0) }) == 1u);

    rig.movieFps = 25.0;
    REQUIRE (rig.apply ("section.split", { osc::Value::string (rig.movieId), osc::Value::float64 (5.0) }) == 1u);
    CHECK (rig.of (rig.movieId).size() == 3u);
    REQUIRE (rig.apply ("section.clear", { osc::Value::string (rig.movieId) }) == 1u);
    CHECK (rig.of (rig.movieId).empty());
}

TEST_CASE ("section.*: a movie's records replay with no facts to the same show, the rate read off each record")
{
    MovieRig rig;
    const auto before = doc::CanonicalXml::write (rig.document);

    REQUIRE (rig.apply ("section.split", { osc::Value::string (rig.movieId), osc::Value::float64 (1.02) }) == 1u);
    REQUIRE (rig.apply ("section.split", { osc::Value::string (rig.movieId), osc::Value::float64 (3.03) }) == 1u);
    auto movie = rig.of (rig.movieId);
    REQUIRE (movie.size() == 3u);
    REQUIRE (rig.apply ("section.trim", { osc::Value::string (movie[1].id), osc::Value::float64 (1.013),
                                          osc::Value::float64 (2.98) }) == 1u);
    REQUIRE (rig.apply ("section.move", { osc::Value::string (movie[2].id), osc::Value::int32 (0) }) == 1u);
    REQUIRE (rig.apply ("media.frozen", { osc::Value::string (rig.movieId), osc::Value::string ("clip.mov"),
                                          osc::Value::string ("clip (edit).mov"), osc::Value::string (rig.soundId),
                                          osc::Value::string ("clip (sound).wav"),
                                          osc::Value::string ("clip (sound) (edit).wav") }) == 1u);
    const auto after = doc::CanonicalXml::write (rig.document);
    CHECK (after != before);

    /*  A SECOND ENGINE WITH NO FACTS - the replay's - fed the records. */
    doc::ShowDocument replayed;
    REQUIRE (doc::CanonicalXml::read (before, replayed).ok);

    Engine again;
    again.setBeforeApply ([&replayed] (const Command& appliedCommand, const Event& submitted,
                                       const std::vector<osc::Value>& coerced, std::int64_t tickIndex)
                          {
                              replayed.beginTransaction (appliedCommand.name, tickIndex, submitted.origin, coerced);
                          });
    doc::registerDocumentCommands (again.commands(), replayed);
    doc::registerSectionCommands (again.commands(), replayed);
    again.log().openInMemory ({});

    std::int64_t tick = 0;

    for (const auto& record : appliedRecords (rig.engine))
    {
        REQUIRE (again.submit (origin::cli, record.command, record.args));
        INFO (record.command);
        REQUIRE (again.processTick (++tick).applied == 1u);
    }

    CHECK (doc::CanonicalXml::write (replayed) == after);
}

//==============================================================================
/*  THE HANDLES (namespace draft §55.9-55.11): removal leaving silence, an edge
    moved with its material in place, a join's two fades and curves together or
    alone, the silence before a section, a selection split and deleted. */

TEST_CASE ("section.remove: Backspace leaves silence where the section was, Shift+Backspace closes up, and the silence before it stays")
{
    EditRig rig;
    rig.split (10.0);
    rig.split (20.0);
    const auto ids = rig.ids();
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/levelLane", "5 0 15 -10 25 -20").ok);

    //  LEFT AS SILENCE: the chorus stays at twenty, the verse's point goes.
    CHECK (rig.apply ("section.remove", { osc::Value::string (ids[1]), osc::Value::int32 (1) }) == 1u);
    CHECK (rig.ids() == std::vector<std::string> { ids[0], ids[2] });
    CHECK (rig.seconds ("/godot/section/" + ids[2] + "/gap") == doctest::Approx (10.0));
    CHECK (rig.lane() == "5 0 25 -20");
    CHECK (doc::editedLength (rig.document.sectionsOf (rig.document.findById (rig.cueId))) == doctest::Approx (30.0));

    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.ids() == ids);

    //  CLOSED UP: the chorus ten seconds earlier, its point with it.
    CHECK (rig.apply ("section.remove", { osc::Value::string (ids[1]) }) == 1u);
    CHECK (rig.seconds ("/godot/section/" + ids[2] + "/gap") == doctest::Approx (0.0));
    CHECK (rig.lane() == "5 0 15 -20");
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());

    /*  THE SILENCE BEFORE IT STAYS: two seconds before the verse and three
        before the chorus; the verse closed up leaves five before the chorus. */
    REQUIRE (rig.document.setSectionGap (ids[1], 2.0).ok);
    REQUIRE (rig.document.setSectionGap (ids[2], 3.0).ok);
    REQUIRE (rig.document.removeSection (ids[1]).ok);
    CHECK (rig.seconds ("/godot/section/" + ids[2] + "/gap") == doctest::Approx (5.0));
}

TEST_CASE ("section.edge: at a join the cut rolls, beside silence the silence gives, and the material stays where it was")
{
    EditRig rig;
    rig.split (10.0);
    auto ids = rig.ids();
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/levelLane", "1 0 5 -3 15 -10").ok);

    /*  A ROLL: the cut from ten to twelve, the first section longer and the
        second shorter, every point where it was. */
    CHECK (rig.apply ("section.edge", { osc::Value::string (ids[1]), osc::Value::string ("in"), osc::Value::float64 (12.0) }) == 1u);
    CHECK (rig.seconds ("/godot/section/" + ids[0] + "/out") == doctest::Approx (12.0));
    CHECK (rig.seconds ("/godot/section/" + ids[1] + "/in") == doctest::Approx (12.0));
    CHECK (rig.lane() == "1 0 5 -3 15 -10");

    //  The same from the other side, one undo step each.
    CHECK (rig.apply ("section.edge", { osc::Value::string (ids[0]), osc::Value::string ("out"), osc::Value::float64 (11.0) }) == 1u);
    CHECK (rig.seconds ("/godot/section/" + ids[1] + "/in") == doctest::Approx (11.0));
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.seconds ("/godot/section/" + ids[1] + "/in") == doctest::Approx (12.0));

    /*  BESIDE SILENCE: the first section trimmed two seconds into the file -
        its material where it was, two seconds of silence before it, the point
        over the second cut away gone. */
    CHECK (rig.apply ("section.edge", { osc::Value::string (ids[0]), osc::Value::string ("in"), osc::Value::float64 (2.0) }) == 1u);
    CHECK (rig.seconds ("/godot/section/" + ids[0] + "/gap") == doctest::Approx (2.0));
    CHECK (rig.lane() == "5 -3 15 -10");

    //  Back into the silence, as far as it goes and no further.
    REQUIRE (rig.document.edgeSection (ids[0], true, 0.5).ok);
    CHECK (rig.seconds ("/godot/section/" + ids[0] + "/gap") == doctest::Approx (0.5));
    CHECK (rig.document.edgeSection (ids[0], true, 0.0).ok);
    CHECK (rig.seconds ("/godot/section/" + ids[0] + "/gap") == doctest::Approx (0.0));

    //  Refused: an edge past the other, a roll leaving a section nothing, no side, no number.
    CHECK (rig.document.edgeSection (ids[1], true, 30.0).reason == "bad-value");
    CHECK (rig.document.edgeSection (ids[1], true, 0.0005).reason == "bad-value");
    CHECK (rig.apply ("section.edge", { osc::Value::string (ids[1]), osc::Value::string ("up"), osc::Value::float64 (12.0) }) == 0u);

    /*  A FREE OUT POINT before silence: the first section's end eats into the
        gap after it, nothing after moving, and no further than the gap. */
    REQUIRE (rig.document.setSectionGap (ids[1], 3.0).ok);
    REQUIRE (rig.document.edgeSection (ids[0], false, 14.0).ok);
    CHECK (rig.seconds ("/godot/section/" + ids[1] + "/gap") == doctest::Approx (1.0));
    CHECK (rig.document.edgeSection (ids[0], false, 16.0).reason == "bad-value");
}

TEST_CASE ("section.fade and section.curve: a join's two ends move together keeping a difference, Shift moves one, both held")
{
    EditRig rig;
    rig.split (10.0);
    rig.split (20.0);
    auto ids = rig.ids();

    //  The chorus between the intro and the verse: two real joins.
    REQUIRE (rig.document.moveSection (ids[2], 1).ok);
    const auto intro = ids[0], chorus = ids[2], verse = ids[1];
    const auto fade = [&rig] (const std::string& id, const char* side) { return rig.seconds ("/godot/section/" + id + "/" + side); };

    CHECK (rig.apply ("section.fade", { osc::Value::string (chorus), osc::Value::string ("in"), osc::Value::float64 (0.4) }) == 1u);
    CHECK (fade (chorus, "fadeIn") == doctest::Approx (0.4));
    CHECK (fade (intro, "fadeOut") == doctest::Approx (0.4));

    //  Alone (Shift): the other side stays.
    CHECK (rig.apply ("section.fade", { osc::Value::string (chorus), osc::Value::string ("in"), osc::Value::float64 (0.6),
                                        osc::Value::int32 (1) }) == 1u);
    CHECK (fade (chorus, "fadeIn") == doctest::Approx (0.6));
    CHECK (fade (intro, "fadeOut") == doctest::Approx (0.4));

    //  Together again, from the other side: the difference kept.
    CHECK (rig.apply ("section.fade", { osc::Value::string (intro), osc::Value::string ("out"), osc::Value::float64 (0.5) }) == 1u);
    CHECK (fade (intro, "fadeOut") == doctest::Approx (0.5));
    CHECK (fade (chorus, "fadeIn") == doctest::Approx (0.7));

    /*  HELD: the verse's in at ten allows twenty, its ten seconds less its
        fade out to silence allow a little under; the chorus's fade out, by as
        much, is held to what the chorus leaves beside its fade in. One step
        undoes both. */
    CHECK (rig.apply ("section.fade", { osc::Value::string (verse), osc::Value::string ("in"), osc::Value::float64 (50.0) }) == 1u);
    CHECK (fade (verse, "fadeIn") == doctest::Approx (2.0 * (10.0 - 0.01)));
    CHECK (fade (chorus, "fadeOut") == doctest::Approx (2.0 * (10.0 - 0.35)));
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (fade (verse, "fadeIn") == doctest::Approx (0.01));
    CHECK (fade (chorus, "fadeOut") == doctest::Approx (0.0));

    CHECK (rig.apply ("section.fade", { osc::Value::string (verse), osc::Value::string ("sideways"), osc::Value::float64 (1.0) }) == 0u);
    CHECK (rig.apply ("section.fade", { osc::Value::string (verse), osc::Value::string ("in"), osc::Value::float64 (-1.0) }) == 0u);

    //  THE CURVES the same way, -1..1.
    CHECK (rig.apply ("section.curve", { osc::Value::string (chorus), osc::Value::string ("in"), osc::Value::float64 (0.5) }) == 1u);
    CHECK (fade (chorus, "fadeInCurve") == doctest::Approx (0.5));
    CHECK (fade (intro, "fadeOutCurve") == doctest::Approx (0.5));
    CHECK (rig.apply ("section.curve", { osc::Value::string (chorus), osc::Value::string ("in"), osc::Value::float64 (-0.3),
                                         osc::Value::int32 (1) }) == 1u);
    CHECK (fade (chorus, "fadeInCurve") == doctest::Approx (-0.3));
    CHECK (fade (intro, "fadeOutCurve") == doctest::Approx (0.5));
    CHECK (rig.apply ("section.curve", { osc::Value::string (chorus), osc::Value::string ("in"), osc::Value::float64 (1.5) }) == 0u);

    //  At a free edge there is no partner: the intro's fade in from silence.
    CHECK (rig.apply ("section.fade", { osc::Value::string (intro), osc::Value::string ("in"), osc::Value::float64 (2.0) }) == 1u);
    CHECK (fade (intro, "fadeIn") == doctest::Approx (2.0));
}

TEST_CASE ("section gap: silence before a section moves everything after it, carried")
{
    EditRig rig;
    rig.split (10.0);
    const auto ids = rig.ids();
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/levelLane", "5 0 15 -10").ok);
    const auto range = rig.document.createRange (rig.cueId, 12.0, 18.0).id;

    CHECK (rig.apply ("node.set", { osc::Value::string ("/godot/section/" + ids[1] + "/gap"), osc::Value::string ("3") }) == 1u);
    CHECK (rig.lane() == "5 0 18 -10");
    CHECK (rig.seconds ("/godot/range/" + range + "/in") == doctest::Approx (15.0));
    CHECK (doc::editedLength (rig.document.sectionsOf (rig.document.findById (rig.cueId))) == doctest::Approx (33.0));

    //  Under a millisecond is none.
    REQUIRE (rig.document.setSectionGap (ids[1], 0.0004).ok);
    CHECK (rig.stored (ids[1], "gap") == "0");
    CHECK (rig.document.setSectionGap (ids[1], -1.0).reason == "bad-value");
}

TEST_CASE ("section.splitSpan: a selection's two ends cut in one step, an end on a cut passed over")
{
    EditRig rig;

    CHECK (rig.apply ("section.splitSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (5.0), osc::Value::float64 (12.0) }) == 1u);
    auto ids = rig.ids();
    REQUIRE (ids.size() == 3u);
    CHECK (rig.stored (ids[1], "in") == "5");
    CHECK (rig.stored (ids[2], "in") == "12");

    CHECK (rig.apply ("section.splitSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (5.0), osc::Value::float64 (20.0) }) == 1u);
    CHECK (rig.ids().size() == 4u);

    //  Both ends on cuts: nothing to cut.
    CHECK (rig.apply ("section.splitSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (12.0), osc::Value::float64 (5.0) }) == 0u);

    /*  THE RECORDS carry the identifiers made - none for an end passed over -
        and the length the whole file was cut from. */
    const auto parsed = LogFile::parse (rig.engine.log().contents());
    std::vector<LogRecord> applied;

    for (const auto& record : parsed.records)
        if (record.kind == LogRecord::Kind::applied)
            applied.push_back (record);

    REQUIRE (applied.size() == 2u);
    REQUIRE (applied[0].args.size() >= 6u);
    CHECK (applied[0].args[3].getString() == ids[1]);
    CHECK (applied[0].args[4].getString() == ids[2]);
    CHECK (applied[0].args[5].asDouble() == doctest::Approx (30.0));
    CHECK (applied[1].args[3].getString().empty());
    CHECK_FALSE (applied[1].args[4].getString().empty());
}

TEST_CASE ("section.deleteSpan: a selection taken out as silence, or closed up with ripple, what sat on it with it")
{
    EditRig rig;
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/levelLane", "3 0 8 -10 20 -20").ok);
    const auto length = [&rig] { return doc::editedLength (rig.document.sectionsOf (rig.document.findById (rig.cueId))); };

    //  AS SILENCE: five to twelve gone, everything after where it was.
    CHECK (rig.apply ("section.deleteSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (5.0), osc::Value::float64 (12.0) }) == 1u);
    auto ids = rig.ids();
    REQUIRE (ids.size() == 2u);
    CHECK (rig.stored (ids[0], "out") == "5");
    CHECK (rig.stored (ids[1], "in") == "12");
    CHECK (rig.seconds ("/godot/section/" + ids[1] + "/gap") == doctest::Approx (7.0));
    CHECK (length() == doctest::Approx (30.0));
    CHECK (rig.lane() == "3 0 20 -20");

    //  Over silence alone there is nothing to take, unless it closes up.
    CHECK (rig.document.findById (ids[0]).isValid());
    CHECK (rig.apply ("section.deleteSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (6.0), osc::Value::float64 (10.0) }) == 0u);
    CHECK (rig.apply ("section.deleteSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (6.0), osc::Value::float64 (10.0),
                                              osc::Value::int32 (1) }) == 1u);
    CHECK (rig.seconds ("/godot/section/" + ids[1] + "/gap") == doctest::Approx (3.0));
    CHECK (rig.lane() == "3 0 16 -20");

    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.ids().empty());

    //  CLOSED UP: everything after seven seconds earlier.
    CHECK (rig.apply ("section.deleteSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (5.0), osc::Value::float64 (12.0),
                                              osc::Value::int32 (1) }) == 1u);
    ids = rig.ids();
    REQUIRE (ids.size() == 2u);
    CHECK (rig.seconds ("/godot/section/" + ids[1] + "/gap") == doctest::Approx (0.0));
    CHECK (length() == doctest::Approx (23.0));
    CHECK (rig.lane() == "3 0 13 -20");

    //  Nothing left would be the whole file again: refused.
    CHECK (rig.apply ("section.deleteSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (0.0), osc::Value::float64 (23.0) }) == 0u);
}

TEST_CASE ("section.*: a movie's edges and a selection's ends land on its frame grid, and its sound's copies take the gaps and the fades")
{
    MovieRig rig;   // clip.mov at 25 a second, Hap1
    rig.splitMovie (10.0);
    auto movie = rig.of (rig.movieId);

    /*  10.03 is frame 250.75: 10.04, the rate written back on the record. */
    REQUIRE (rig.apply ("section.edge", { osc::Value::string (movie[1].id), osc::Value::string ("in"), osc::Value::float64 (10.03) }) == 1u);
    movie = rig.of (rig.movieId);
    CHECK (movie[0].out == doctest::Approx (10.04));
    CHECK (movie[1].in == doctest::Approx (10.04));
    CHECK (rig.of (rig.soundId)[1].in == doctest::Approx (10.04));

    REQUIRE (rig.apply ("section.splitSpan", { osc::Value::string (rig.movieId), osc::Value::float64 (1.01), osc::Value::float64 (2.03) }) == 1u);
    movie = rig.of (rig.movieId);
    REQUIRE (movie.size() == 4u);
    CHECK (movie[1].in == doctest::Approx (1.0));
    CHECK (movie[2].in == doctest::Approx (2.04));

    //  The gaps and the fades are the sound's too.
    REQUIRE (rig.document.setSectionGap (movie[3].id, 2.0).ok);
    REQUIRE (rig.document.fadeSection (movie[3].id, true, 0.5, false).ok);
    const auto sound = rig.of (rig.soundId);
    REQUIRE (sound.size() == 4u);
    CHECK (sound[3].gap == doctest::Approx (2.0));
    CHECK (sound[3].fadeIn == doctest::Approx (0.5));

    const auto parsed = LogFile::parse (rig.engine.log().contents());
    std::vector<LogRecord> applied;

    for (const auto& record : parsed.records)
        if (record.kind == LogRecord::Kind::applied)
            applied.push_back (record);

    REQUIRE (applied.size() == 2u);
    CHECK (applied[0].args[2].asDouble() == doctest::Approx (10.04));
    CHECK (applied[0].args[3].asDouble() == doctest::Approx (25.0));
    CHECK (applied[1].args[1].asDouble() == doctest::Approx (1.0));
    CHECK (applied[1].args[2].asDouble() == doctest::Approx (2.04));
}

TEST_CASE ("section: a show saved with the morning's crossfade reads it as the fade into its section and the fade out of the one before")
{
    SectionRig rig;
    rig.add (0.0, 10.0, "SEC00001");
    rig.add (20.0, 30.0, "SEC00002");

    auto xml = doc::CanonicalXml::write (rig.document);
    const auto at = xml.find ("id=\"SEC00002\"");
    REQUIRE (at != std::string::npos);
    xml.insert (at, "crossfade=\"0.3\" ");

    doc::ShowDocument reopened;
    const auto read = doc::CanonicalXml::read (xml, reopened);
    INFO (xml);
    REQUIRE (read.ok);
    CHECK (reopened.getAttribute ("/godot/section/SEC00002/fadeIn").value_or ("?") == "0.3");
    CHECK (reopened.getAttribute ("/godot/section/SEC00001/fadeOut").value_or ("?") == "0.3");
    CHECK (doc::CanonicalXml::write (reopened).find ("crossfade") == std::string::npos);
    CHECK (doc::CanonicalXml::write (reopened).find ("wfg-legacy") == std::string::npos);
}

TEST_CASE ("section.*: the handles' records replay with no facts to the same show")
{
    EditRig rig;
    const auto before = doc::CanonicalXml::write (rig.document);

    REQUIRE (rig.apply ("section.splitSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (5.0), osc::Value::float64 (12.0) }) == 1u);
    const auto ids = rig.ids();
    REQUIRE (ids.size() == 3u);
    REQUIRE (rig.apply ("section.move", { osc::Value::string (ids[2]), osc::Value::int32 (0) }) == 1u);
    REQUIRE (rig.apply ("section.fade", { osc::Value::string (ids[0]), osc::Value::string ("in"), osc::Value::float64 (0.3) }) == 1u);
    REQUIRE (rig.apply ("section.curve", { osc::Value::string (ids[0]), osc::Value::string ("in"), osc::Value::float64 (-0.4),
                                           osc::Value::int32 (1) }) == 1u);
    REQUIRE (rig.apply ("section.edge", { osc::Value::string (ids[1]), osc::Value::string ("out"), osc::Value::float64 (11.0) }) == 1u);
    REQUIRE (rig.apply ("section.remove", { osc::Value::string (ids[0]), osc::Value::int32 (1) }) == 1u);
    REQUIRE (rig.apply ("section.deleteSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (20.0), osc::Value::float64 (22.0),
                                                osc::Value::int32 (1) }) == 1u);
    REQUIRE (rig.apply ("section.place", { osc::Value::string (ids[1]), osc::Value::float64 (22.0) }) == 1u);
    const auto after = doc::CanonicalXml::write (rig.document);

    doc::ShowDocument replayed;
    REQUIRE (doc::CanonicalXml::read (before, replayed).ok);

    Engine again;
    again.setBeforeApply ([&replayed] (const Command& appliedCommand, const Event& submitted,
                                       const std::vector<osc::Value>& coerced, std::int64_t tickIndex)
                          {
                              replayed.beginTransaction (appliedCommand.name, tickIndex, submitted.origin, coerced);
                          });
    doc::registerDocumentCommands (again.commands(), replayed);
    doc::registerSectionCommands (again.commands(), replayed);
    again.log().openInMemory ({});

    std::int64_t tick = 0;

    for (const auto& record : LogFile::parse (rig.engine.log().contents()).records)
    {
        if (record.kind != LogRecord::Kind::applied)
            continue;

        INFO (record.command);
        REQUIRE (again.submit (origin::cli, record.command, record.args));
        REQUIRE (again.processTick (++tick).applied == 1u);
    }

    CHECK (doc::CanonicalXml::write (replayed) == after);
}

//==============================================================================
/*  A SECTION SLID ALONG THE TIMELINE (namespace draft §55.13): the lower
    half's drag, as section.place. */

TEST_CASE ("section.place: a section slid along the timeline, its material and its points with it, everything else where it was; it stops at its neighbours")
{
    EditRig rig;
    rig.split (10.0);
    rig.split (20.0);
    const auto ids = rig.ids();
    const auto length = [&rig] { return doc::editedLength (rig.document.sectionsOf (rig.document.findById (rig.cueId))); };

    //  The verse taken out, leaving ten seconds of silence before the chorus.
    REQUIRE (rig.document.removeSection (ids[1], true).ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/levelLane", "5 0 25 -10").ok);

    //  THE CHORUS THREE SECONDS EARLIER: its point with it, the cue shorter.
    CHECK (rig.apply ("section.place", { osc::Value::string (ids[2]), osc::Value::float64 (17.0) }) == 1u);
    CHECK (rig.seconds ("/godot/section/" + ids[2] + "/gap") == doctest::Approx (7.0));
    CHECK (rig.lane() == "5 0 22 -10");
    CHECK (length() == doctest::Approx (27.0));

    //  THE INTRO FOUR SECONDS LATER: the silence before and after it giving and taking, the chorus where it was.
    REQUIRE (rig.document.placeSection (ids[0], 4.0).ok);
    CHECK (rig.seconds ("/godot/section/" + ids[0] + "/gap") == doctest::Approx (4.0));
    CHECK (rig.seconds ("/godot/section/" + ids[2] + "/gap") == doctest::Approx (3.0));
    CHECK (rig.lane() == "9 0 22 -10");

    //  Into its neighbour, or before the cue's start: refused. Under a millisecond from it: the two meet.
    CHECK (rig.document.placeSection (ids[0], 7.5).reason == "bad-value");
    CHECK (rig.document.placeSection (ids[0], -1.0).reason == "bad-value");
    REQUIRE (rig.document.placeSection (ids[0], 6.9995).ok);
    CHECK (rig.seconds ("/godot/section/" + ids[0] + "/gap") == doctest::Approx (7.0));
    CHECK (rig.seconds ("/godot/section/" + ids[2] + "/gap") == doctest::Approx (0.0));
    CHECK (doc::isJoin (rig.document.sectionsOf (rig.document.findById (rig.cueId)), 1));

    //  One undo puts it back.
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
}

TEST_CASE ("section.slide: to the right silence opens and what follows is pushed on; to the left it goes beneath the one before, kept, and comes out again (§82)")
{
    /*  The author, 2026-10-18: "When moving an object left ... it should slide
        beneath the previous one, shortening the whole clip ... it refuses to
        move if there's another segment to its right. In this case the left
        segment pushes back the right following segments." */
    EditRig rig;
    rig.split (10.0);
    rig.split (20.0);
    const auto ids = rig.ids();     // the intro 0-10, the verse 10-20, the chorus 20-30
    const auto length = [&rig] { return doc::editedLength (rig.document.sectionsOf (rig.document.findById (rig.cueId))); };
    const auto at = [&rig, &ids] (std::size_t k, const char* row) { return rig.seconds ("/godot/section/" + ids[k] + "/" + row); };

    //  A point on the chorus's material.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + rig.cueId + "/levelLane", "25 0 28 -10").ok);

    //  THE VERSE TWO SECONDS LATER: silence opens before it, the chorus and its points are pushed on.
    CHECK (rig.apply ("section.slide", { osc::Value::string (ids[1]), osc::Value::float64 (2.0) }) == 1u);
    CHECK (at (1, "gap") == doctest::Approx (2.0));
    CHECK (at (2, "gap") == doctest::Approx (0.0));
    CHECK (length() == doctest::Approx (32.0));
    CHECK (rig.lane() == "27 0 30 -10");

    //  FIVE BACK: the silence closes, then three seconds go BENEATH the intro - kept, not heard, the cue shorter.
    REQUIRE (rig.document.slideSection (ids[1], -5.0).ok);
    CHECK (at (1, "gap") == doctest::Approx (0.0));
    CHECK (at (1, "under") == doctest::Approx (3.0));
    CHECK (at (1, "in") == doctest::Approx (13.0));
    CHECK (at (1, "out") == doctest::Approx (20.0));
    CHECK (length() == doctest::Approx (27.0));
    CHECK (rig.lane() == "22 0 25 -10");
    CHECK (doc::isJoin (rig.document.sectionsOf (rig.document.findById (rig.cueId)), 1));

    //  BACK THREE: the covered part comes out first, and no silence opens.
    REQUIRE (rig.document.slideSection (ids[1], 3.0).ok);
    CHECK (at (1, "under") == doctest::Approx (0.0));
    CHECK (at (1, "in") == doctest::Approx (10.0));
    CHECK (at (1, "gap") == doctest::Approx (0.0));
    CHECK (length() == doctest::Approx (30.0));
    CHECK (rig.lane() == "25 0 28 -10");

    //  As far left as it goes, a hundredth of it is still heard.
    REQUIRE (rig.document.slideSection (ids[1], -50.0).ok);
    CHECK (at (1, "under") == doctest::Approx (9.99));
    CHECK (at (1, "in") == doctest::Approx (19.99));
    CHECK (length() == doctest::Approx (20.01));

    //  The first slides beneath the cue's start the same way; nothing is refused but a number that is none.
    REQUIRE (rig.document.slideSection (ids[0], -4.0).ok);
    CHECK (at (0, "under") == doctest::Approx (4.0));
    CHECK (at (0, "in") == doctest::Approx (4.0));
    CHECK (rig.document.slideSection (ids[0], std::numeric_limits<double>::quiet_NaN()).reason == "bad-value");

    //  One undo takes one slide back.
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (std::max (0.0, at (0, "under")) == doctest::Approx (0.0));    // gone, or nought
    CHECK (at (0, "in") == doctest::Approx (0.0));
}

TEST_CASE ("section.place: a movie's section lands on its frame grid, the rate written back, and its sound's copy slides with it")
{
    MovieRig rig;   // clip.mov at 25 a second
    rig.splitMovie (10.0);
    auto movie = rig.of (rig.movieId);
    REQUIRE (rig.document.setSectionGap (movie[1].id, 2.0).ok);

    //  11.03 is frame 275.75: 11.04.
    REQUIRE (rig.apply ("section.place", { osc::Value::string (movie[1].id), osc::Value::float64 (11.03) }) == 1u);
    movie = rig.of (rig.movieId);
    CHECK (movie[1].gap == doctest::Approx (1.04));
    CHECK (rig.of (rig.soundId)[1].gap == doctest::Approx (1.04));

    std::vector<LogRecord> applied;

    for (const auto& record : LogFile::parse (rig.engine.log().contents()).records)
        if (record.kind == LogRecord::Kind::applied)
            applied.push_back (record);

    REQUIRE (applied.size() == 1u);
    CHECK (applied[0].args[1].asDouble() == doctest::Approx (11.04));
    CHECK (applied[0].args[2].asDouble() == doctest::Approx (25.0));
}

TEST_CASE ("section.deleteSpan: a marker goes with its material, and one whose material went stays at the cut")
{
    /*  Namespace draft §81 (AUA): a marker is a point in what the cue plays,
        carried by an edit as its ranges are - and kept when what it marked is
        gone, at the cut, where an undo would look for it. */
    EditRig rig;
    const auto inside = rig.document.createMarker (rig.cueId, 8.0, "Inside", {});
    const auto later = rig.document.createMarker (rig.cueId, 20.0, "Later", {});
    REQUIRE (inside.ok);
    REQUIRE (later.ok);

    CHECK (rig.apply ("section.deleteSpan", { osc::Value::string (rig.cueId), osc::Value::float64 (5.0), osc::Value::float64 (12.0),
                                              osc::Value::int32 (1) }) == 1u);

    CHECK (rig.seconds ("/godot/marker/" + later.id + "/at") == doctest::Approx (13.0));
    CHECK (rig.seconds ("/godot/marker/" + inside.id + "/at") == doctest::Approx (5.0));

    //  One undo: the cut and the carry together.
    REQUIRE (rig.document.undo (doc::UndoDomain::document).has_value());
    CHECK (rig.seconds ("/godot/marker/" + later.id + "/at") == doctest::Approx (20.0));
    CHECK (rig.seconds ("/godot/marker/" + inside.id + "/at") == doctest::Approx (8.0));
}

TEST_CASE ("section.split: a sound cut, cleared and cut again has the same first slice on a machine that opened the show in between (audit 2026-12-27, document-3)")
{
    for (const auto undone : { false, true })
    {
        CAPTURE (undone);
        EditRig main;
        main.document.beginTransaction ("section.split", 10, std::string (origin::window), {});
        main.split (10.0);

        if (undone)
            REQUIRE (main.document.undo (doc::UndoDomain::document).has_value());
        else
        {
            main.document.beginTransaction ("section.clear", 500, std::string (origin::window), {});
            REQUIRE (main.document.clearSections (main.cueId).ok);
        }

        //  The backup starts here, on the same bytes; the record carries the second half's name alone.
        const auto bytes = doc::CanonicalXml::write (main.document);
        doc::ShowDocument backup;
        REQUIRE (doc::CanonicalXml::read (bytes, backup).ok);

        main.document.beginTransaction ("section.split", 1000, std::string (origin::window), {});
        const auto second = main.document.splitSection (main.cueId, 12.0, 30.0, {});
        REQUIRE (second.ok);
        REQUIRE (backup.splitSection (main.cueId, 12.0, 30.0, second.id).ok);
        CHECK (doc::CanonicalXml::write (backup) == doc::CanonicalXml::write (main.document));
    }
}

TEST_CASE ("section: a sound copied before its movie was cut is pasted with the movie's cuts, and one born locked has them (audit 2026-12-27, document-4)")
{
    MovieRig rig;
    const auto opens = [&rig]
    {
        doc::ShowDocument again;
        const auto read = doc::CanonicalXml::read (doc::CanonicalXml::write (rig.document), again);
        INFO ((read.problems.empty() ? std::string() : read.problems.front()));
        CHECK (read.ok);
    };

    rig.document.copyToClipboard ({ rig.soundId });
    rig.splitMovie (10.0);

    const auto pasted = rig.document.paste (rig.listId, 4, rig.document.clipboardText(), {});
    REQUIRE (pasted.ok);
    CHECK (rig.of (pasted.id.substr (0, 8)).size() == 2u);
    opens();

    //  Copied while cut, and pasted once the movie is whole again.
    rig.document.copyToClipboard ({ rig.soundId });
    REQUIRE (rig.document.clearSections (rig.movieId).ok);
    const auto whole = rig.document.paste (rig.listId, 5, rig.document.clipboardText(), {});
    REQUIRE (whole.ok);
    CHECK (rig.of (whole.id.substr (0, 8)).empty());
    opens();

    //  And made with the lock already on it, in one step.
    rig.splitMovie (12.0);
    const auto born = rig.document.createCue (rig.listId, 6, "media", "Second sound", {}, { { "lockedTo", rig.movieId } });
    REQUIRE (born.ok);
    CHECK (rig.of (born.id).size() == 2u);
    opens();
}

/* Go.dot — Copyright (C) 2026 Pierre-Olivier Boulant
   SPDX-License-Identifier: GPL-3.0-or-later */
#include <3rd_party/doctest/tracktion_doctest.hpp>
#include <wfg/engine/audio/AudioSettings.h>
#include <wfg/engine/command/Command.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/OutputLayout.h>
#include <wfg/engine/document/ShowDocument.h>

#include <string>
#include <vector>

using namespace wfg;

namespace
{
    std::vector<doc::BusShape> layout (std::initializer_list<std::pair<const char*, int>> buses)
    {
        std::vector<doc::BusShape> out;
        auto next = 0;

        for (const auto& [id, width] : buses)
        {
            out.push_back ({ id, width, next });
            next += width;
        }

        return out;
    }

    doc::LayoutEdit added (int width, int index)
    {
        doc::LayoutEdit edit;
        edit.kind = doc::LayoutEdit::Kind::create;
        edit.width = width;
        edit.index = index;
        return edit;
    }

    doc::LayoutEdit dropped (std::string id)
    {
        doc::LayoutEdit edit;
        edit.kind = doc::LayoutEdit::Kind::remove;
        edit.id = std::move (id);
        return edit;
    }

    doc::LayoutEdit movedTo (std::string id, int index)
    {
        doc::LayoutEdit edit;
        edit.kind = doc::LayoutEdit::Kind::move;
        edit.id = std::move (id);
        edit.index = index;
        return edit;
    }

    doc::LayoutEdit widened (std::string id, int width)
    {
        doc::LayoutEdit edit;
        edit.kind = doc::LayoutEdit::Kind::resize;
        edit.id = std::move (id);
        edit.width = width;
        return edit;
    }

    std::string channels (const doc::OutputLayout& result)
    {
        std::string out;

        for (const auto& bus : result.buses)
        {
            if (! out.empty()) out += ' ';
            out += (bus.id.empty() ? std::string ("new") : bus.id)
                     + ":" + std::to_string (bus.firstChannel)
                     + "+" + std::to_string (bus.width);
        }

        return out;
    }
}

//==============================================================================
TEST_CASE ("output layout: a fresh show's patch follows the list and is never written")
{
    const auto before = layout ({ { "a", 1 }, { "b", 2 } });

    /*  The whole point of the fresh regime: a stereo mix inserted at the top
        moves everything below it, and the patch stays empty so the interface
        follows. Nobody has heard the rig yet, so nothing is being re-patched -
        the designer is still arranging it. */
    const auto grown = doc::applyLayoutEdit (before, {}, false, added (2, 0));
    REQUIRE (grown.problem.empty());
    CHECK (channels (grown) == "new:0+2 a:2+1 b:3+2");
    CHECK (grown.outputPatch.empty());
    CHECK_FALSE (grown.patchChanged);

    for (const auto& edit : { dropped ("a"), movedTo ("b", 0), widened ("a", 2) })
    {
        const auto result = doc::applyLayoutEdit (before, {}, false, edit);
        REQUIRE (result.problem.empty());
        CHECK (result.outputPatch.empty());
        CHECK_FALSE (result.patchChanged);
    }
}

TEST_CASE ("output layout: every edit repacks the channels behind it")
{
    const auto before = layout ({ { "a", 2 }, { "b", 1 }, { "c", 2 } });

    CHECK (channels (doc::applyLayoutEdit (before, {}, false, added (1, 1))) == "a:0+2 new:2+1 b:3+1 c:4+2");
    CHECK (channels (doc::applyLayoutEdit (before, {}, false, added (2, -1))) == "a:0+2 b:2+1 c:3+2 new:5+2");
    CHECK (channels (doc::applyLayoutEdit (before, {}, false, dropped ("a"))) == "b:0+1 c:1+2");
    CHECK (channels (doc::applyLayoutEdit (before, {}, false, widened ("a", 1))) == "a:0+1 b:1+1 c:2+2");
    CHECK (channels (doc::applyLayoutEdit (before, {}, false, widened ("b", 2))) == "a:0+2 b:2+2 c:4+2");

    /*  A move's index is a position in the list AS IT STANDS, the moved output
        still counted, which is `juce::ValueTree::moveChild`'s rule and
        therefore `ShowDocument::move`'s. One convention, or a row dragged in
        the output list would land somewhere else than the same drag in the cue
        list. */
    CHECK (channels (doc::applyLayoutEdit (before, {}, false, movedTo ("a", 2))) == "b:0+1 c:1+2 a:3+2");
    CHECK (channels (doc::applyLayoutEdit (before, {}, false, movedTo ("c", 0))) == "c:0+2 a:2+2 b:4+1");
    CHECK (channels (doc::applyLayoutEdit (before, {}, false, movedTo ("b", 99))) == "a:0+2 c:2+2 b:4+1");
}

TEST_CASE ("output layout: a settled show keeps every output on the channels it is plugged into")
{
    const auto before = layout ({ { "a", 2 }, { "b", 1 }, { "c", 2 } });

    /*  Settled by the flag, with the patch still empty: the identity it has
        been running on is materialised first, and only then repacked. */
    const auto moved = doc::applyLayoutEdit (before, {}, true, movedTo ("c", 0));
    REQUIRE (moved.problem.empty());
    CHECK (channels (moved) == "c:0+2 a:2+2 b:4+1");
    CHECK (moved.patchChanged);

    /*  c was on interface 3 and 4 and stays there; a was on 0 and 1 and stays
        there. The LIST has changed and the RIG has not, which is the whole of
        what settling means. */
    CHECK (moved.outputPatch == std::vector<int> { 3, 4, 0, 1, 2 });

    const auto gone = doc::applyLayoutEdit (before, {}, true, dropped ("a"));
    REQUIRE (gone.problem.empty());
    CHECK (gone.outputPatch == std::vector<int> { 2, 3, 4 });

    /*  A new output takes the next interface channels past everything in use -
        WFS-DIY's "diagonal-continue" - rather than the lowest free one. */
    const auto grown = doc::applyLayoutEdit (before, {}, true, added (2, 0));
    REQUIRE (grown.problem.empty());
    CHECK (channels (grown) == "new:0+2 a:2+2 b:4+1 c:5+2");
    CHECK (grown.outputPatch == std::vector<int> { 5, 6, 0, 1, 2, 3, 4 });
}

TEST_CASE ("output layout: widening finds a channel and narrowing gives one back")
{
    const auto before = layout ({ { "a", 1 }, { "b", 2 } });

    const auto wider = doc::applyLayoutEdit (before, {}, true, widened ("a", 2));
    REQUIRE (wider.problem.empty());
    CHECK (channels (wider) == "a:0+2 b:2+2");

    /*  a keeps interface 0 and finds a right past everything used; b keeps 1
        and 2. Mono to stereo must not move what was already plugged in. */
    CHECK (wider.outputPatch == std::vector<int> { 0, 3, 1, 2 });

    const auto narrower = doc::applyLayoutEdit (before, {}, true, widened ("b", 1));
    REQUIRE (narrower.problem.empty());
    CHECK (channels (narrower) == "a:0+1 b:1+1");
    CHECK (narrower.outputPatch == std::vector<int> { 0, 1 });
}

TEST_CASE ("output layout: a hand-written layout is a rig, and is preserved rather than repacked")
{
    /*  `tests/fixtures/bundles/slots`, which is why this case exists: a
        twelve-wide processor send at channel 8 and a foldback at 0, out of
        document order with a hole between them. Repacking that silently would
        move a processor feed to channels nobody wired. */
    std::vector<doc::BusShape> slots { { "foldback", 2, 0 }, { "wfs", 12, 8 } };

    CHECK_FALSE (doc::isPacked (slots));

    /*  Unpacked counts as settled even with the flag false and no patch: the
        channels move out of `firstChannel`, where a packed list can no longer
        say them, and into the patch, which is where they belong. */
    const auto result = doc::applyLayoutEdit (slots, {}, false, added (2, -1));
    REQUIRE (result.problem.empty());
    CHECK (channels (result) == "foldback:0+2 wfs:2+12 new:14+2");
    REQUIRE (result.outputPatch.size() == 16);
    CHECK (result.outputPatch[0] == 0);
    CHECK (result.outputPatch[1] == 1);
    CHECK (result.outputPatch[2] == 8);     // the WFS send still starts at interface 8
    CHECK (result.outputPatch[13] == 19);   // and still ends at 19
    CHECK (result.outputPatch[14] == 20);   // the new output takes what is past it
    CHECK (result.outputPatch[15] == 21);

    /*  The mutation that catches a lost materialise step: without it the WFS
        send would come out on interface 2, which is the failure this whole
        branch exists to prevent. */
    CHECK (result.outputPatch[2] != 2);
}

TEST_CASE ("output layout: a disconnected channel stays disconnected, and rows nobody feeds are kept")
{
    const auto before = layout ({ { "a", 2 }, { "b", 2 } });

    /*  -1 is somebody saying "this output goes nowhere", which an edit to the
        list must not quietly undo. The tail - patch rows past the outputs the
        show has - is a row count the designer declared in the matrix, and is
        carried through too. */
    const std::vector<int> patch { 5, -1, 6, 7, 20, 21 };

    const auto moved = doc::applyLayoutEdit (before, patch, true, movedTo ("b", 0));
    REQUIRE (moved.problem.empty());
    CHECK (moved.outputPatch == std::vector<int> { 6, 7, 5, -1, 20, 21 });

    const auto grown = doc::applyLayoutEdit (before, patch, true, added (1, 0));
    REQUIRE (grown.problem.empty());
    CHECK (grown.outputPatch == std::vector<int> { 22, 5, -1, 6, 7, 20, 21 });
}

TEST_CASE ("output layout: it refuses what it cannot do, and changes nothing when it does")
{
    const auto before = layout ({ { "a", 2 } });

    CHECK_FALSE (doc::applyLayoutEdit (before, {}, false, added (0, -1)).problem.empty());
    CHECK_FALSE (doc::applyLayoutEdit (before, {}, false, widened ("a", -1)).problem.empty());
    CHECK_FALSE (doc::applyLayoutEdit (before, {}, false, dropped ("nobody")).problem.empty());
    CHECK_FALSE (doc::applyLayoutEdit (before, {}, false, movedTo ("nobody", 0)).problem.empty());
    CHECK_FALSE (doc::applyLayoutEdit (before, {}, false, added (audio::maximumPatchChannels, -1))
                   .problem.empty());

    const auto refused = doc::applyLayoutEdit (before, {}, false, dropped ("nobody"));
    CHECK (refused.buses.empty());
    CHECK (refused.outputPatch.empty());
}

TEST_CASE ("output layout: applying the same edit twice lands in the same place")
{
    const auto before = layout ({ { "a", 2 }, { "b", 1 } });
    const std::vector<int> patch { 4, 5, 6 };

    const auto once = doc::applyLayoutEdit (before, patch, true, movedTo ("b", 0));
    const auto twice = doc::applyLayoutEdit (once.buses, once.outputPatch, true, movedTo ("b", 0));

    CHECK (channels (once) == channels (twice));
    CHECK (once.outputPatch == twice.outputPatch);
    CHECK_FALSE (twice.patchChanged);
}

//==============================================================================
TEST_CASE ("bus commands: the four of them keep the channels packed and the list in order")
{
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
        "<Audio tracks=\"2\"/></Show>", document).ok);

    document.beginTransaction ("bus.create", 0, "test", {});
    const auto first = document.createBus ("direct", 1);
    REQUIRE (first.ok);
    const auto second = document.createBus ("mix", 2);
    REQUIRE (second.ok);
    const auto third = document.createBus ("direct", 1);
    REQUIRE (third.ok);

    CHECK (document.getAttribute ("/godot/bus/" + first.id + "/firstChannel") == "0");
    CHECK (document.getAttribute ("/godot/bus/" + second.id + "/firstChannel") == "1");
    CHECK (document.getAttribute ("/godot/bus/" + third.id + "/firstChannel") == "3");

    /*  Named on arrival, and counted per kind: an output list of rows reading
        "Bus" would be no list at all. */
    CHECK (document.getAttribute ("/godot/bus/" + first.id + "/name") == "Direct 1");
    CHECK (document.getAttribute ("/godot/bus/" + second.id + "/name") == "Mix 1");
    CHECK (document.getAttribute ("/godot/bus/" + third.id + "/name") == "Direct 2");

    /*  Nothing has played and nobody has patched, so the interface is still
        following the list and the patch is not written at all. */
    CHECK (document.getAttribute ("/godot/audio/outputPatch") == "");

    REQUIRE (document.moveBus (third.id, 0).ok);
    CHECK (document.getAttribute ("/godot/bus/" + third.id + "/firstChannel") == "0");
    CHECK (document.getAttribute ("/godot/bus/" + first.id + "/firstChannel") == "1");
    CHECK (document.getAttribute ("/godot/bus/" + second.id + "/firstChannel") == "2");

    /*  The document's own order follows, so the file reads the way the list
        does and the next reader of either finds the same show. */
    const auto audio = document.root().getChildWithName ("Audio");
    CHECK (audio.getChild (0)["id"].toString().toStdString() == third.id);
    CHECK (audio.getChild (1)["id"].toString().toStdString() == first.id);

    REQUIRE (document.resizeBus (first.id, 2).ok);
    CHECK (document.getAttribute ("/godot/bus/" + second.id + "/firstChannel") == "3");

    REQUIRE (document.removeBus (first.id).ok);
    CHECK (document.getAttribute ("/godot/bus/" + second.id + "/firstChannel") == "1");
    CHECK_FALSE (document.findById (first.id).isValid());
}

TEST_CASE ("bus commands: deleting an output takes its routes with it, in one undo step")
{
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\">"
        "<Media id=\"B3N8R5TW\" file=\"a.wav\"><Route id=\"F7HR8TVD\" bus=\"J3MT5XYA\" gains=\"1 0 0 1\"/>"
        "<Route id=\"P9XKC2WR\" bus=\"K4NV6ZB1\" gains=\"1 0 0 1\"/></Media></List></Lists>"
        "<Mounts><Mount id=\"M1000001\" namespace=\"namespaces/wfs.json\" port=\"9000\" prefix=\"/wfs\">"
        "<Slot id=\"S1000001\" address=\"/wfs/input/1\" bus=\"J3MT5XYA\"/></Mount></Mounts>"
        "<Audio tracks=\"2\"><Bus id=\"J3MT5XYA\" name=\"Main\" width=\"2\"/>"
        "<Bus id=\"K4NV6ZB1\" firstChannel=\"2\" name=\"Foldback\" width=\"2\"/></Audio></Show>",
        document).ok);

    const auto before = doc::CanonicalXml::write (document);

    document.beginTransaction ("bus.delete", 0, "test", {});
    REQUIRE (document.removeBus ("J3MT5XYA").ok);

    /*  The route that named it is gone rather than left dangling: a dangling
        destination is a run that fails `bad-route` at GO, months after the
        delete that caused it. */
    CHECK_FALSE (document.findById ("F7HR8TVD").isValid());
    CHECK (document.findById ("P9XKC2WR").isValid());

    /*  A processor input keeps its address and its width and loses the bus it
        fed from - there is an address and a width somebody typed in there. */
    CHECK (document.findById ("S1000001").isValid());
    CHECK (document.getAttribute ("/godot/slot/S1000001/bus") == "");

    CHECK (document.getAttribute ("/godot/bus/K4NV6ZB1/firstChannel") == "0");

    /*  ONE STEP, which is what makes the delete safe to offer: the bus, its
        routes and every repacked channel come back together. */
    REQUIRE (document.undo (doc::UndoDomain::document).has_value());
    CHECK (doc::CanonicalXml::write (document) == before);

    /*  AND `object.delete` IS THE SAME DELETE (proofread 2026-12-02): it took
        the bus out alone, leaving the route that named it to fail bad-route
        at GO and the outputs after it where they were. */
    document.beginTransaction ("object.delete", 0, "test", {});
    REQUIRE (document.remove ("J3MT5XYA").ok);
    CHECK_FALSE (document.findById ("J3MT5XYA").isValid());
    CHECK_FALSE (document.findById ("F7HR8TVD").isValid());
    CHECK (document.findById ("P9XKC2WR").isValid());
    CHECK (document.getAttribute ("/godot/slot/S1000001/bus") == "");
    CHECK (document.getAttribute ("/godot/bus/K4NV6ZB1/firstChannel") == "0");

    REQUIRE (document.undo (doc::UndoDomain::document).has_value());
    CHECK (doc::CanonicalXml::write (document) == before);
}

TEST_CASE ("bus commands: a settled show keeps its channels when the list is edited")
{
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
        "<Audio tracks=\"2\"><Bus id=\"J3MT5XYA\" name=\"Main\" width=\"2\"/>"
        "<Bus id=\"K4NV6ZB1\" firstChannel=\"2\" name=\"Foldback\" width=\"2\"/></Audio></Show>",
        document).ok);

    document.beginTransaction ("node.set", 0, "test", {});
    REQUIRE (document.setAttribute ("/godot/audio/patchSettled", "true").ok);

    REQUIRE (document.createBus ("mix", 2, 0).ok);

    /*  The two outputs that existed keep interface 0-1 and 2-3; the new one
        takes 4-5 although it now sits first in the list. */
    CHECK (document.getAttribute ("/godot/audio/outputPatch") == "4 5 0 1 2 3");
    CHECK (document.getAttribute ("/godot/bus/J3MT5XYA/firstChannel") == "2");

    /*  And the flag is state, not show: it belongs to this rig on this night
        rather than to the show, so it lands in state.xml and leaves the saved
        document alone. */
    CHECK (doc::CanonicalXml::write (document).find ("patchSettled") == std::string::npos);
}

TEST_CASE ("a new show arrives able to play something")
{
    /*  THE FAULT THIS PINS. A document built by the constructor declares
        `tracks` nought and has no outputs, which is right for a scratch
        document and was what File - New wrote to disk: a show that looked
        complete, armed every dropped file against a polyphony ceiling of
        nought, and ended every GO `no-track`. No command could set the count,
        because the row was read-only.  */
    doc::ShowDocument empty;
    CHECK (empty.getAttribute ("/godot/audio/tracks") == "0");

    doc::ShowDocument fresh;
    fresh.beginTransaction ("new", 0, "test", {});
    REQUIRE (fresh.startNewShow().ok);

    //  Somewhere to put cues.
    const auto lists = fresh.root().getChildWithName ("Lists");
    REQUIRE (lists.getNumChildren() == 1);

    //  Room for some of them to sound at once: thirty-two (author, 2026-09-25).
    CHECK (fresh.getAttribute ("/godot/audio/tracks") == "32");

    /*  AND SOMEWHERE FOR THE SOUND TO GO. Both halves or neither: the engine
        refuses to start a show that has tracks and no bus ("there is nowhere
        for them to go"), so tracks alone would be worse than nothing. */
    const auto audio = fresh.root().getChildWithName ("Audio");
    auto buses = 0;

    for (const auto& child : audio)
        if (child.hasType ("Bus"))
        {
            ++buses;
            const auto id = child["id"].toString().toStdString();
            CHECK (fresh.getAttribute ("/godot/bus/" + id + "/width") == "2");
            CHECK (fresh.getAttribute ("/godot/bus/" + id + "/firstChannel") == "0");
            //  A mix every cue can send into (the author, 2026-11-20).
            CHECK (fresh.getAttribute ("/godot/bus/" + id + "/kind") == "mix");
            CHECK (fresh.getAttribute ("/godot/bus/" + id + "/name") == "Main L/R");
        }

    CHECK (buses == 1);

    //  And it is still following its list: nothing has been heard yet.
    CHECK (fresh.getAttribute ("/godot/audio/outputPatch") == "");
}

TEST_CASE ("a new show takes the interface from this machine's defaults, and not their patches")
{
    /*  THE AUTHOR'S ROUND OF 2026-11-23: a new show, then mono and stereo mixes,
        then direct outs - and Main L/R was found pushed down the interface.
        The defaults had been taken from another show, and with them its
        patch: here Main would have landed on interface 9-10, the show would
        have counted as patched by hand, and every output added after it would
        have gone past channel 10. */
    audio::AudioSettings defaults;
    defaults.enabled = true;
    defaults.deviceType = "ASIO";
    defaults.outputDevice = "MADIface USB";
    defaults.bufferSize = 128;
    defaults.inputPatch = "4 5";
    defaults.outputPatch = "8 9 0 1 2 3 4 5 6 7";

    const auto taken = audio::forNewShow (defaults);
    CHECK (taken.deviceType == "ASIO");
    CHECK (taken.outputDevice == "MADIface USB");
    CHECK (taken.bufferSize == 128);
    CHECK (taken.enabled);
    CHECK (taken.inputPatch.empty());
    CHECK (taken.outputPatch.empty());

    //  Made as File - New makes it (Console's openWindow): the defaults, then the show.
    doc::ShowDocument document;
    document.beginTransaction ("new", 0, "test", {});
    REQUIRE (document.configureAudio (taken).ok);
    REQUIRE (document.startNewShow().ok);

    std::vector<std::string> made;

    for (const auto& child : document.root().getChildWithName ("Audio"))
        if (child.hasType ("Bus"))
            made.push_back (child["id"].toString().toStdString());

    REQUIRE (made.size() == 1u);

    const std::pair<const char*, int> adds[] { { "mix", 1 }, { "mix", 2 }, { "mix", 1 }, { "mix", 2 },
                                               { "direct", 1 }, { "direct", 2 }, { "direct", 1 } };

    for (const auto& [kind, width] : adds)
    {
        document.beginTransaction ("bus.create", 0, "test", {});
        const auto bus = document.createBus (kind, width, -1);
        REQUIRE (bus.ok);
        made.push_back (bus.id);
    }

    //  Main on the first two channels, each output after it on the next ones, and no patch written.
    auto expected = 0;

    for (std::size_t at = 0; at < made.size(); ++at)
    {
        CAPTURE (at);
        CHECK (document.getAttribute ("/godot/bus/" + made[at] + "/firstChannel") == std::to_string (expected));
        expected += std::stoi (*document.getAttribute ("/godot/bus/" + made[at] + "/width"));
    }

    CHECK (document.getAttribute ("/godot/audio/outputPatch") == "");
    CHECK (document.getAttribute ("/godot/audio/inputPatch") == "");
}

TEST_CASE ("how many cues can sound at once is a decision, so a client can state it")
{
    /*  It was `access=r` with no command behind it, which is a decision nobody
        could take. The graph is built from it when the audio settings are
        applied, so a write lands at the next apply - the same moment a changed
        buffer size lands - and never under a running show. */
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
        "<Audio tracks=\"2\"><Bus id=\"J3MT5XYA\" name=\"Main\" width=\"2\"/></Audio></Show>",
        document).ok);

    CHECK (document.setAttribute ("/godot/audio/tracks", "16").ok);
    CHECK (document.getAttribute ("/godot/audio/tracks") == "16");

    //  Nought is legal and means a show with no audio, as it always did.
    CHECK (document.setAttribute ("/godot/audio/tracks", "0").ok);

    //  And it is a show decision, so the lock refuses it like any other.
    REQUIRE (document.setAttribute ("/godot/document/locked", "true").ok);
    CHECK (document.setAttribute ("/godot/audio/tracks", "4").reason == reason::locked);
}

TEST_CASE ("bus commands: firstChannel and width refuse every client that is not a layout command")
{
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
        "<Audio tracks=\"2\"><Bus id=\"J3MT5XYA\" name=\"Main\" width=\"2\"/></Audio></Show>",
        document).ok);

    /*  The reason the four commands exist: a client that could write these
        could leave two outputs summing into one interface channel, and nobody
        would hear it until the night. */
    CHECK (document.setAttribute ("/godot/bus/J3MT5XYA/firstChannel", "8").reason == reason::readOnly);
    CHECK (document.setAttribute ("/godot/bus/J3MT5XYA/width", "1").reason == reason::readOnly);
    CHECK (document.setAttribute ("/godot/bus/J3MT5XYA/name", "Renamed").ok);
    CHECK (document.setAttribute ("/godot/bus/J3MT5XYA/kind", "mix").ok);
}

TEST_CASE ("matrix: a show has one, after every other output, whatever is made or moved")
{
    /*  NAMESPACE DRAFT 156, BMJ. The matrix is the block of plain outputs at
        the end of the show's outputs: what is made after it lands before it,
        nothing is moved past it, and it is neither made twice nor moved. */
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
        "<Audio tracks=\"2\"/></Show>", document).ok);

    document.beginTransaction ("bus.create", 0, "test", {});
    const auto main = document.createBus ("mix", 2);
    REQUIRE (main.ok);
    const auto matrix = document.createBus ("matrix", 6);
    REQUIRE (matrix.ok);

    CHECK (document.getAttribute ("/godot/bus/" + matrix.id + "/name") == "Matrix");
    CHECK (document.getAttribute ("/godot/bus/" + matrix.id + "/kind") == "matrix");
    CHECK (document.getAttribute ("/godot/bus/" + matrix.id + "/firstChannel") == "2");
    CHECK (document.getAttribute ("/godot/bus/" + matrix.id + "/width") == "6");

    //  Not twice.
    CHECK (document.createBus ("matrix", 4).reason == reason::badValue);

    //  An output added at the end, and one asked for past the matrix: both before it.
    const auto voice = document.createBus ("direct", 1);
    REQUIRE (voice.ok);
    const auto side = document.createBus ("direct", 1, 9);
    REQUIRE (side.ok);

    CHECK (document.getAttribute ("/godot/bus/" + voice.id + "/firstChannel") == "2");
    CHECK (document.getAttribute ("/godot/bus/" + side.id + "/firstChannel") == "3");
    CHECK (document.getAttribute ("/godot/bus/" + matrix.id + "/firstChannel") == "4");

    //  The matrix is not moved, and nothing is moved past it.
    CHECK (document.moveBus (matrix.id, 0).reason == reason::badValue);
    REQUIRE (document.moveBus (main.id, 3).ok);
    CHECK (document.getAttribute ("/godot/bus/" + main.id + "/firstChannel") == "2");
    CHECK (document.getAttribute ("/godot/bus/" + matrix.id + "/firstChannel") == "4");

    const auto audio = document.root().getChildWithName ("Audio");
    CHECK (audio.getChild (3)["id"].toString().toStdString() == matrix.id);

    //  Its word is made and never become, either way.
    CHECK (document.setAttribute ("/godot/bus/" + matrix.id + "/kind", "mix").reason == reason::badValue);
    CHECK (document.setAttribute ("/godot/bus/" + voice.id + "/kind", "matrix").reason == reason::badValue);
    CHECK (document.setAttribute ("/godot/bus/" + voice.id + "/kind", "mix").ok);

    //  Made wider and narrower at the end: no other output's channels move.
    REQUIRE (document.resizeBus (matrix.id, 16).ok);
    CHECK (document.getAttribute ("/godot/bus/" + main.id + "/firstChannel") == "2");
    CHECK (document.getAttribute ("/godot/bus/" + matrix.id + "/width") == "16");

    //  And nothing a show validates is said of it.
    for (const auto& problem : document.validate())
        CHECK (problem.find ("matri") == std::string::npos);

    //  Removed, a second can be made.
    REQUIRE (document.removeBus (matrix.id).ok);
    CHECK (document.createBus ("matrix", 2).ok);
}

TEST_CASE ("matrix: a trim for each of its outputs, no more of them than it has, and none of its own on a mix")
{
    /*  NAMESPACE DRAFT 156, BMH. `bus/trims` is the matrix's: a number an
        output, in order, the rest at nought - through a save and a load in
        whatever locale, and cut to the matrix when it is made narrower. It
        takes no DCA. */
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
        "<Audio tracks=\"2\"><Bus id=\"J3MT5XYA\" name=\"Main\" kind=\"mix\" width=\"2\"/></Audio></Show>",
        document).ok);

    document.beginTransaction ("bus.create", 0, "test", {});
    const auto matrix = document.createBus ("matrix", 4);
    REQUIRE (matrix.ok);

    const auto trims = "/godot/bus/" + matrix.id + "/trims";

    CHECK (document.getAttribute (trims) == "");
    REQUIRE (document.setAttribute (trims, "-3 0 1.5").ok);
    CHECK (document.getAttribute (trims) == "-3 0 1.5");

    CHECK (document.setAttribute (trims, "0 0 0 0 -6").reason == reason::badValue);
    CHECK_FALSE (document.setAttribute (trims, "0 13").ok);
    CHECK (document.setAttribute ("/godot/bus/J3MT5XYA/trims", "-3").reason == reason::badValue);
    CHECK (document.getAttribute (trims) == "-3 0 1.5");

    //  Saved and read back, the same show.
    const auto written = doc::CanonicalXml::write (document);
    CHECK (written.find ("trims=\"-3 0 1.5\"") != std::string::npos);

    doc::ShowDocument again;
    REQUIRE (doc::CanonicalXml::read (written, again).ok);
    CHECK (again.getAttribute (trims) == "-3 0 1.5");
    CHECK (doc::CanonicalXml::write (again) == written);

    //  Narrower: the trims of the outputs it lost go with them.
    REQUIRE (document.resizeBus (matrix.id, 2).ok);
    CHECK (document.getAttribute (trims) == "-3 0");

    //  No DCA on the matrix; a mix still takes one.
    CHECK (document.setAttribute ("/godot/bus/" + matrix.id + "/dca", "D3MT5XYA").reason == reason::badValue);
}

//==============================================================================
/*  THE NAMED INPUTS (Phase 9b, namespace draft §18.2): the output layout's four
    commands for the other side of the interface. One arithmetic, a container
    of their own, and `inputPatch` with `inputPatchSettled` in place of the
    outputs' pair. */
TEST_CASE ("input commands: the four of them keep the logical inputs packed, in a container after the buses")
{
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
        "<Audio tracks=\"2\"><Bus id=\"J3MT5XYA\" name=\"Main\" width=\"2\"/></Audio></Show>",
        document).ok);

    document.beginTransaction ("input.create", 0, "test", {});
    const auto voice = document.createInput (1);
    REQUIRE (voice.ok);
    const auto keys = document.createInput (2);
    REQUIRE (keys.ok);
    const auto spare = document.createInput (1);
    REQUIRE (spare.ok);

    CHECK (document.getAttribute ("/godot/input/" + voice.id + "/firstChannel") == "0");
    CHECK (document.getAttribute ("/godot/input/" + keys.id + "/firstChannel") == "1");
    CHECK (document.getAttribute ("/godot/input/" + spare.id + "/firstChannel") == "3");

    /*  Named on arrival, as an output is, and counted over the inputs there
        are: "Input 3" is renamed by somebody who knows it is Voix solo. */
    CHECK (document.getAttribute ("/godot/input/" + voice.id + "/name") == "Input 1");
    CHECK (document.getAttribute ("/godot/input/" + spare.id + "/name") == "Input 3");

    /*  THEIR OWN SPACE: the buses' first channels are the outputs' and never
        moved by an input, and the patch the fresh show follows is not written. */
    CHECK (document.getAttribute ("/godot/bus/J3MT5XYA/firstChannel") == "0");
    CHECK (document.getAttribute ("/godot/audio/inputPatch") == "");

    /*  IN A CONTAINER, AFTER THE BUSES, so an input's position counts from
        nought whatever the outputs are doing. */
    const auto audio = document.root().getChildWithName ("Audio");
    const auto container = audio.getChildWithName ("Inputs");
    REQUIRE (container.isValid());
    CHECK (audio.indexOf (container) == 1);
    CHECK (container.getNumChildren() == 3);

    REQUIRE (document.moveInput (spare.id, 0).ok);
    CHECK (document.getAttribute ("/godot/input/" + spare.id + "/firstChannel") == "0");
    CHECK (document.getAttribute ("/godot/input/" + voice.id + "/firstChannel") == "1");
    CHECK (container.getChild (0)["id"].toString().toStdString() == spare.id);

    REQUIRE (document.resizeInput (voice.id, 2).ok);
    CHECK (document.getAttribute ("/godot/input/" + keys.id + "/firstChannel") == "3");

    REQUIRE (document.removeInput (voice.id).ok);
    CHECK (document.getAttribute ("/godot/input/" + keys.id + "/firstChannel") == "1");
    CHECK_FALSE (document.findById (voice.id).isValid());
}

TEST_CASE ("input commands: a width outside one to eight, or an input nobody declared, is refused and changes nothing")
{
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
        "<Audio tracks=\"2\"><Bus id=\"J3MT5XYA\" name=\"Main\" width=\"2\"/></Audio></Show>",
        document).ok);

    const auto before = doc::CanonicalXml::write (document);

    document.beginTransaction ("input.create", 0, "test", {});
    CHECK (document.createInput (0).reason == reason::badValue);
    CHECK (document.createInput (9).reason == reason::badValue);

    /*  A refused create leaves no empty container behind. */
    CHECK_FALSE (document.root().getChildWithName ("Audio").getChildWithName ("Inputs").isValid());
    CHECK (doc::CanonicalXml::write (document) == before);

    CHECK (document.removeInput ("NQNQNQNQ").reason == reason::unknownId);
    CHECK (document.moveInput ("NQNQNQNQ", 0).reason == reason::unknownId);

    const auto made = document.createInput (2);
    REQUIRE (made.ok);
    CHECK (document.resizeInput (made.id, 9).reason == reason::badValue);
    CHECK (document.getAttribute ("/godot/input/" + made.id + "/width") == "2");

    /*  And a bus is not an input, whatever the command is asked. */
    CHECK (document.removeInput ("J3MT5XYA").reason == reason::unknownId);
}

TEST_CASE ("input commands: a settled show keeps every input on the channels it is plugged into")
{
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
        "<Audio tracks=\"2\"><Inputs><Input id=\"N1000001\" name=\"Voix\"/>"
        "<Input firstChannel=\"1\" id=\"N1000002\" name=\"Keys\" width=\"2\"/></Inputs></Audio></Show>",
        document).ok);

    document.beginTransaction ("node.set", 0, "test", {});
    REQUIRE (document.setAttribute ("/godot/audio/inputPatchSettled", "true").ok);

    REQUIRE (document.createInput (1, 0).ok);

    /*  The two inputs that existed keep interface 0 and 1-2; the new one takes
        3 although it now sits first in the list. */
    CHECK (document.getAttribute ("/godot/audio/inputPatch") == "3 0 1 2");
    CHECK (document.getAttribute ("/godot/input/N1000001/firstChannel") == "1");

    /*  State, not show, as the outputs' flag is. */
    CHECK (doc::CanonicalXml::write (document).find ("inputPatchSettled") == std::string::npos);
}

TEST_CASE ("input commands: firstChannel and width refuse every client that is not a layout command")
{
    doc::ShowDocument document;
    REQUIRE (doc::CanonicalXml::read (
        "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
        "<Audio tracks=\"2\"><Inputs><Input id=\"N1000001\" name=\"Voix\"/></Inputs></Audio></Show>",
        document).ok);

    CHECK (document.setAttribute ("/godot/input/N1000001/firstChannel", "4").reason == reason::readOnly);
    CHECK (document.setAttribute ("/godot/input/N1000001/width", "2").reason == reason::readOnly);
    CHECK (document.setAttribute ("/godot/input/N1000001/name", "Voix solo").ok);
}

TEST_CASE ("input commands: the inputs and the plugin set land in one place whichever came first")
{
    /*  The canonical bytes of a show must not depend on the order two creates
        happened in: the inputs' container after the buses, the set's after the
        buses and the inputs. */
    const auto made = [] (bool inputsFirst)
    {
        doc::ShowDocument document;
        REQUIRE (doc::CanonicalXml::read (
            "<Show><Lists><List id=\"7K2QM9X4\"/></Lists><Mounts/>"
            "<Audio tracks=\"2\"><Bus id=\"J3MT5XYA\" name=\"Main\" width=\"2\"/></Audio></Show>",
            document).ok);

        document.beginTransaction ("create", 0, "test", {});

        if (inputsFirst)
        {
            REQUIRE (document.createInput (1, -1, "N1000001").ok);
            REQUIRE (document.createPlugin ("Comp", "VST3-Comp-1", "VST3", "", "PG7N0001").ok);
        }
        else
        {
            REQUIRE (document.createPlugin ("Comp", "VST3-Comp-1", "VST3", "", "PG7N0001").ok);
            REQUIRE (document.createInput (1, -1, "N1000001").ok);
        }

        return doc::CanonicalXml::write (document);
    };

    const auto inputsFirst = made (true);
    CHECK (inputsFirst == made (false));
    CHECK (inputsFirst.find ("<Inputs>") < inputsFirst.find ("<Plugins>"));
}

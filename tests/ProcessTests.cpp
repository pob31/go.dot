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
    Process cues (namespace draft 51): Pd's text, and a patch run on a thread of
    its own.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/Engine.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/document/Bundle.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/log/EventLog.h>
#include <wfg/engine/midi/MidiSink.h>
#include <wfg/engine/osc/OscCodec.h>
#include <wfg/engine/osc/UdpEndpoint.h>
#include <wfg/engine/process/PatchEditor.h>
#include <wfg/engine/process/ScriptEditing.h>
#include <wfg/engine/tree/AuthoringCommands.h>
#include <wfg/engine/tree/RawSender.h>
#include <wfg/engine/process/PatchText.h>
#include <wfg/engine/process/PdInstance.h>
#include <wfg/engine/process/PatchThread.h>
#include <wfg/engine/process/ProcessHost.h>
#include <wfg/engine/process/JsLanguage.h>
#include <wfg/engine/process/LuaLanguage.h>
#include <wfg/engine/process/ScriptInstance.h>
#include <wfg/engine/serial/SerialTable.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/MountSender.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <clocale>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <thread>
#include <string>
#include <system_error>
#include <vector>

using namespace wfg::process;
using namespace std::chrono_literals;

namespace
{
    /*  A patch made in Pd 0.56: a subpatch, a message box with escapes, a
        number box with names, a box given a width, a comment with a comma. */
    const char* const madeInPd =
        "#N canvas 312 140 527 410 12;\n"
        "#X obj 40 40 r /wfs/source/1/x;\n"
        "#X obj 40 80 * 2.5;\n"
        "#X obj 40 120 s /wfs/source/2/x;\n"
        "#X msg 200 40 \\; /godot/cmd/cue/fire F7HR8TVD \\; local 1;\n"
        "#X floatatom 200 120 5 0 0 0 - /godot/dca/D1/trim /out/level 0;\n"
        "#N canvas 0 50 450 300 inner 0;\n"
        "#X obj 20 20 inlet;\n"
        "#X obj 20 60 outlet;\n"
        "#X connect 0 0 1 0;\n"
        "#X restore 40 200 pd inner;\n"
        "#X obj 40 160 metro 100, f 20;\n"
        "#X text 200 200 a comment\\, with a comma \\$1;\n"
        "#X obj 300 300 tgl 15 0 /tgl/out /tgl/in empty 17 7 0 10 #fcfcfc #000000 #000000 0 1;\n"
        "#X connect 0 0 1 0;\n"
        "#X connect 1 0 2 0;\n"
        "#X connect 5 0 2 0;\n";

    /*  ONE FOLDER PER RUN OF THIS BINARY: ctest runs it under C and fr-FR at
        once, and two processes writing one patch file would open each other's.
        The locale alone named it until 2026-10-13, which held while there was
        one process a locale; a number drawn once per process as well, so a
        second ctest on the same machine - another build tree, a shard run by
        hand beside the whole suite - has a folder of its own too. Taken away
        when the process ends, since no later run will reuse it. */
    struct ScratchRoot
    {
        std::filesystem::path path;

        ~ScratchRoot()
        {
            std::error_code ignored;
            std::filesystem::remove_all (path, ignored);
        }
    };

    std::filesystem::path scratch (const std::string& name)
    {
        static const ScratchRoot root = []
        {
            std::string run = wfgtest::appliedLocaleName();
            std::replace_if (run.begin(), run.end(), [] (char c) { return ! std::isalnum (static_cast<unsigned char> (c)); }, '-');
            return ScratchRoot { std::filesystem::temp_directory_path()
                                   / ("wfg-process-tests-" + run + "-" + std::to_string (std::random_device {}())) };
        }();

        return root.path / name;
    }

    PdInstance::Settings settingsFor (const std::string& name)
    {
        PdInstance::Settings settings;
        settings.patchFile = (scratch (name) / (name + ".pd")).string();
        return settings;
    }

    /*  Make and open, each waited for: a test with one instance is a quiet point. */
    void makeAndOpen (PdInstance& pd, const std::string& text)
    {
        REQUIRE (pd.make());
        REQUIRE (pd.finished (5s));
        REQUIRE (pd.made());
        REQUIRE (pd.open (text));
        REQUIRE (pd.finished (5s));
        INFO (pd.problem());
        REQUIRE (pd.opened());
    }

    Outbox tickOnce (PdInstance& pd, std::vector<Input> inputs = {})
    {
        REQUIRE (pd.tick (std::move (inputs)));
        REQUIRE (pd.finished (5s));
        return pd.takeOutbox();
    }

    std::vector<double> numbersSentTo (const Outbox& outbox, const std::string& to)
    {
        std::vector<double> out;
        for (const auto& sent : outbox.sent)
            if (sent.to == to)
                for (const auto& atom : sent.atoms)
                    if (atom.isNumber)
                        out.push_back (atom.number);
        return out;
    }

    bool sameNumber (double a, double b)
    {
        return std::abs (a - b) < 1e-6;
    }
}

TEST_CASE ("process: Pd's text is read and written back byte for byte")
{
    const auto patch = parsePatch (madeInPd);
    CHECK (patch.problem.empty());
    CHECK (writePatch (patch) == madeInPd);

    REQUIRE (patch.canvases.size() == 2);
    CHECK_FALSE (patch.canvases[0].parent.has_value());
    CHECK (patch.canvases[1].parent == std::optional<std::size_t> (0));
    CHECK (patch.canvases[1].name == "pd inner");

    const auto top = patch.boxesOn (0);
    REQUIRE (top.size() == 9);
    CHECK (patch.boxes[top[0]].text == "r /wfs/source/1/x");
    CHECK (patch.boxes[top[0]].x == 40);
    CHECK (patch.boxes[top[0]].y == 40);
    CHECK (patch.boxes[top[3]].kind == BoxKind::message);
    CHECK (patch.boxes[top[4]].kind == BoxKind::number);
    CHECK (patch.boxes[top[5]].kind == BoxKind::subpatch);
    CHECK (patch.boxes[top[5]].text == "pd inner");
    CHECK (patch.boxes[top[6]].text == "metro 100");
    CHECK (patch.boxes[top[6]].width == 20);
    CHECK (patch.boxes[top[7]].kind == BoxKind::comment);
    CHECK (unescaped (patch.boxes[top[7]].text) == "a comment, with a comma $1");

    // The subpatch's own boxes are numbered from nought on their canvas.
    CHECK (patch.boxesOn (1).size() == 2);

    REQUIRE (patch.lines.size() == 4);
    CHECK (patch.lines[0].canvas == 1);
    CHECK (patch.lines[3].canvas == 0);
    CHECK (patch.lines[3].fromBox == 5);
    CHECK (patch.lines[3].toBox == 2);
}

TEST_CASE ("process: a patch saved with Windows line endings is read and written back the same")
{
    std::string crlf;
    for (const char c : std::string (madeInPd))
    {
        if (c == '\n')
            crlf += '\r';
        crlf += c;
    }
    const auto patch = parsePatch (crlf);
    CHECK (patch.problem.empty());
    CHECK (patch.boxesOn (0).size() == 9);
    CHECK (writePatch (patch) == crlf);
}

TEST_CASE ("process: what is not a patch says why and is still written back")
{
    CHECK (parsePatch ("hello there").problem == "the text holds no canvas");
    CHECK (writePatch (parsePatch ("hello there")) == "hello there");
    CHECK (parsePatch ("#N canvas 0 0 450 300 12;\n#N canvas 0 0 10 10 sub 0;\n").problem
           == "a subpatch is opened and never closed");
    CHECK (parsePatch ("").problem.empty());
}

TEST_CASE ("process: the names a patch sends to and hears that Go.dot answers")
{
    const auto names = namesIn (parsePatch (madeInPd));
    CHECK (names.sends == std::vector<std::string> { "/wfs/source/2/x", "/godot/cmd/cue/fire", "/out/level", "/tgl/out" });
    CHECK (names.receives == std::vector<std::string> { "/wfs/source/1/x", "/godot/dca/D1/trim", "/tgl/in" });

    const auto catchAll = namesIn (parsePatch ("#N canvas 0 0 450 300 12;\n#X obj 10 10 r in;\n#X obj 10 40 s out;\n"
                                               "#X obj 10 70 s local;\n"));
    CHECK (catchAll.sends == std::vector<std::string> { "out" });
    CHECK (catchAll.receives == std::vector<std::string> { "in" });
}

TEST_CASE ("process: a record made here is written as Pd writes one, a comma after its word")
{
    const auto record = recordOf ({ "#X", "obj", "10", "20", "metro", "100", ",", "f", "20" });
    CHECK (record.raw == "#X obj 10 20 metro 100, f 20;\n");
    CHECK (escaped ("a b;c,d$1\\") == "a\\ b\\;c\\,d\\$1\\\\");
    CHECK (unescaped (escaped ("a b;c,d$1\\")) == "a b;c,d$1\\");
    CHECK (splitWords ("a\\ b c, d") == std::vector<std::string> { "a\\ b", "c", ",", "d" });
}

TEST_CASE ("process: a new cue's patch opens empty but for its comment")
{
    const auto patch = parsePatch (starterPatch());
    CHECK (patch.problem.empty());
    REQUIRE (patch.boxes.size() == 1);
    CHECK (patch.boxes[0].kind == BoxKind::comment);
    CHECK (namesIn (patch).sends.empty());
}

TEST_CASE ("process: a patch doubles what it hears, on a thread of its own")
{
    PdInstance pd (settingsFor ("double"));
    makeAndOpen (pd, "#N canvas 0 0 450 300 12;\n"
                     "#X obj 10 10 r /a;\n"
                     "#X obj 10 40 * 2;\n"
                     "#X obj 10 70 s /b;\n"
                     "#X connect 0 0 1 0;\n"
                     "#X connect 1 0 2 0;\n");
    CHECK (pd.sends() == std::vector<std::string> { "/b" });
    CHECK (pd.receives() == std::vector<std::string> { "/a" });

    const auto outbox = tickOnce (pd, { { "/a", { Atom::of (21.0) } } });
    const auto doubled = numbersSentTo (outbox, "/b");
    REQUIRE (doubled.size() == 1);
    CHECK (sameNumber (doubled[0], 42.0));

    // Nothing heard, nothing sent; and a name the patch does not hear is passed by.
    CHECK (tickOnce (pd).sent.empty());
    CHECK (tickOnce (pd, { { "/nobody", { Atom::of (1.0) } } }).sent.empty());
}

TEST_CASE ("process: Pd's clock is the tick - a metro of 100 ms bangs every fifth tick, ten a second")
{
    PdInstance pd (settingsFor ("metro"));
    makeAndOpen (pd, "#N canvas 0 0 450 300 12;\n"
                     "#X obj 10 10 loadbang;\n"
                     "#X obj 10 40 metro 100;\n"
                     "#X obj 10 70 s /tick;\n"
                     "#X connect 0 0 1 0;\n"
                     "#X connect 1 0 2 0;\n");

    // The loadbang's first bang is sent as the patch opens.
    const auto atOpen = pd.takeOutbox();
    CHECK (std::count_if (atOpen.sent.begin(), atOpen.sent.end(), [] (const Sent& s) { return s.to == "/tick"; }) == 1);

    int bangs = 0;
    std::vector<int> ticksOfBangs;
    for (int tick = 0; tick < 50; ++tick)
    {
        const auto outbox = tickOnce (pd);
        for (const auto& sent : outbox.sent)
            if (sent.to == "/tick" && sent.selector == "bang")
            {
                ++bangs;
                ticksOfBangs.push_back (tick);
            }
    }
    // A clock runs in the tick its time falls strictly before the end of: the
    // bangs at 100 to 900 ms land in ticks 5 to 45, the one at 1000 ms in the
    // next second's first tick - nine here, and the tenth was the one at open.
    CHECK (bangs == 9);
    REQUIRE (ticksOfBangs.size() >= 2);
    CHECK (ticksOfBangs[0] == 5);
    CHECK (ticksOfBangs[1] - ticksOfBangs[0] == 5);
}

TEST_CASE ("process: Pd reads 2.5 as 2.5 under any locale, and leaves this thread's alone")
{
    const std::string pointBefore = std::localeconv()->decimal_point;

    PdInstance pd (settingsFor ("locale"));
    makeAndOpen (pd, "#N canvas 0 0 450 300 12;\n"
                     "#X obj 10 10 r /a;\n"
                     "#X obj 10 40 * 2.5;\n"
                     "#X obj 10 70 s /b;\n"
                     "#X connect 0 0 1 0;\n"
                     "#X connect 1 0 2 0;\n");
    const auto out = numbersSentTo (tickOnce (pd, { { "/a", { Atom::of (2.0) } } }), "/b");
    REQUIRE (out.size() == 1);
    CHECK (sameNumber (out[0], 5.0));

    CHECK (std::string (std::localeconv()->decimal_point) == pointBefore);
    if (wfgtest::runningUnderFrenchLocale())
        CHECK (pointBefore == ",");
}

TEST_CASE ("process: a patch cannot end Go.dot - pd quit and pd exit are refused, and clocks run on")
{
    PdInstance pd (settingsFor ("quit"));
    makeAndOpen (pd, "#N canvas 0 0 450 300 12;\n"
                     "#X obj 10 10 loadbang;\n"
                     "#X msg 10 40 \\; pd quit \\; pd exit;\n"
                     "#X obj 100 10 loadbang;\n"
                     "#X obj 100 40 metro 20;\n"
                     "#X obj 100 70 s /tick;\n"
                     "#X connect 0 0 1 0;\n"
                     "#X connect 2 0 3 0;\n"
                     "#X connect 3 0 4 0;\n");

    // Still here, and the refusals said in Pd's console.
    const auto atOpen = pd.takeOutbox();
    const auto said = [&] (const char* what)
    {
        return std::any_of (atOpen.printed.begin(), atOpen.printed.end(),
                            [&] (const std::string& line) { return line.find (what) != std::string::npos; });
    };
    CHECK (said ("[pd quit( is refused"));
    CHECK (said ("[pd exit( is refused"));

    // A metro of one tick bangs in every tick after the first.
    int bangs = 0;
    for (int tick = 0; tick < 10; ++tick)
        bangs += static_cast<int> (tickOnce (pd).sent.size());
    CHECK (bangs == 9);
}

TEST_CASE ("process: everything a patch could hear reaches its catch-all as /address atoms")
{
    PdInstance pd (settingsFor ("catchall"));
    makeAndOpen (pd, "#N canvas 0 0 450 300 12;\n"
                     "#X obj 10 10 r in;\n"
                     "#X obj 10 40 route /x;\n"
                     "#X obj 10 70 s /y;\n"
                     "#X connect 0 0 1 0;\n"
                     "#X connect 1 0 2 0;\n");
    const auto outbox = tickOnce (pd, { { "/x", { Atom::of (1.0), Atom::of (2.0) } },
                                        { "/z", { Atom::of (9.0) } } });
    const auto heard = numbersSentTo (outbox, "/y");
    REQUIRE (heard.size() == 2);
    CHECK (sameNumber (heard[0], 1.0));
    CHECK (sameNumber (heard[1], 2.0));
}

TEST_CASE ("process: words, lists and messages leave a patch as Pd sent them")
{
    PdInstance pd (settingsFor ("shapes"));
    makeAndOpen (pd, "#N canvas 0 0 450 300 12;\n"
                     "#X obj 10 10 r /go;\n"
                     "#X msg 10 40 \\; /w symbol left \\; /l 1 2 3 \\; out /dev/x 0.5 up;\n"
                     "#X connect 0 0 1 0;\n");
    const auto outbox = tickOnce (pd, { { "/go", {} } });
    REQUIRE (outbox.sent.size() == 3);
    CHECK (outbox.sent[0].to == "/w");
    CHECK (outbox.sent[0].selector == "symbol");
    CHECK (outbox.sent[0].atoms == Atoms { Atom::of (std::string ("left")) });
    CHECK (outbox.sent[1].to == "/l");
    CHECK (outbox.sent[1].selector == "list");
    CHECK (outbox.sent[1].atoms.size() == 3);
    CHECK (outbox.sent[2].to == "out");
    CHECK (outbox.sent[2].selector == "/dev/x");
    CHECK (outbox.sent[2].atoms == Atoms { Atom::of (0.5), Atom::of (std::string ("up")) });
}

TEST_CASE ("process: a patch's sends past the cap are counted, not kept")
{
    auto settings = settingsFor ("cap");
    settings.maxSent = 5;
    PdInstance pd (settings);
    makeAndOpen (pd, "#N canvas 0 0 450 300 12;\n"
                     "#X obj 10 10 r /go;\n"
                     "#X obj 10 40 until;\n"
                     "#X obj 10 70 s /many;\n"
                     "#X connect 0 0 1 0;\n"
                     "#X connect 1 0 2 0;\n");
    const auto outbox = tickOnce (pd, { { "/go", { Atom::of (12.0) } } });
    CHECK (outbox.sent.size() == 5);
    CHECK (outbox.dropped == 7);
}

TEST_CASE ("process: a job asked for while the last is running is refused, and none before make")
{
    PdInstance pd (settingsFor ("order"));
    CHECK_FALSE (pd.open ("#N canvas 0 0 450 300 12;\n"));
    CHECK_FALSE (pd.tick ({}));
    REQUIRE (pd.make());
    REQUIRE (pd.finished (5s));
    CHECK_FALSE (pd.make());
    CHECK_FALSE (pd.tick ({}));    // nothing open yet
    REQUIRE (pd.open ("#N canvas 0 0 450 300 12;\n"));
    REQUIRE (pd.finished (5s));
    CHECK (pd.tick ({}));
    REQUIRE (pd.finished (5s));
    CHECK (pd.close());
    REQUIRE (pd.finished (5s));
    CHECK_FALSE (pd.made());
}

TEST_CASE ("process: a number Pd works out leaves as the shortest decimal it is, not a float's tail")
{
    PdInstance pd (settingsFor ("shortest"));
    makeAndOpen (pd, "#N canvas 0 0 450 300 12;\n"
                     "#X obj 10 10 r /a;\n"
                     "#X obj 10 40 * 2;\n"
                     "#X obj 10 70 s /b;\n"
                     "#X connect 0 0 1 0;\n"
                     "#X connect 1 0 2 0;\n");
    const auto out = numbersSentTo (tickOnce (pd, { { "/a", { Atom::of (0.05) } } }), "/b");
    REQUIRE (out.size() == 1);

    // Pd holds 0.1 as the float 0.100000001490116; Go.dot is handed 0.1.
    const bool exactlyATenth = ! (out[0] < 0.1) && ! (0.1 < out[0]);
    CHECK (exactlyATenth);
}

//==============================================================================
/*  PC.2: THE PROCESS CUE. A show with one device and the cues a patch plays
    with; everything below the command is real - a mount table with a parsed
    namespace, a sender on a loopback socket, the Runner's hook and a host
    running Pd instances on threads of their own. */
namespace
{
    constexpr const char* deviceJson = R"JSON({
      "FULL_PATH": "/",
      "CONTENTS": {
        "in":  { "FULL_PATH": "/in",  "TYPE": "f", "ACCESS": 3 },
        "out": { "FULL_PATH": "/out", "TYPE": "f", "ACCESS": 3 }
      }
    })JSON";

    constexpr const char* deviceId = "K3PV7WRB";

    wfg::tree::MountDeclaration deviceMount (int port)
    {
        wfg::tree::MountDeclaration mount;
        mount.id = deviceId;
        mount.prefix = "/dev";
        mount.namespaceFile = "namespaces/dev.json";
        mount.host = "127.0.0.1";
        mount.port = port;
        return mount;
    }

    /*  A socket that keeps what it was sent. */
    struct Listener
    {
        Listener()
        {
            const auto started = endpoint.start (0, [this] (wfg::osc::Datagram datagram)
                                                    {
                                                        const std::lock_guard<std::mutex> lock { guard };
                                                        received.push_back (std::move (datagram));
                                                    });
            REQUIRE (started);
        }

        ~Listener() { endpoint.stop(); }

        int port() const { return endpoint.boundPort(); }

        std::vector<wfg::osc::Packet> packets() const
        {
            const std::lock_guard<std::mutex> lock { guard };
            std::vector<wfg::osc::Packet> out;
            for (const auto& datagram : received)
            {
                const auto decoded = wfg::osc::decode (datagram.bytes.data(), datagram.bytes.size());
                if (decoded.ok)
                    out.push_back (decoded.packet);
            }
            return out;
        }

        /*  The first value sent to `address`, waited for. */
        std::optional<double> valueAt (const std::string& address, int millisecondsAtMost = 3000) const
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds (millisecondsAtMost);
            while (std::chrono::steady_clock::now() < deadline)
            {
                for (const auto& packet : packets())
                    if (packet.address == address && ! packet.args.empty())
                        return packet.args.front().asDouble();
                std::this_thread::sleep_for (std::chrono::milliseconds (2));
            }
            return std::nullopt;
        }

        void clear()
        {
            const std::lock_guard<std::mutex> lock { guard };
            received.clear();
        }

        mutable std::mutex guard;
        std::vector<wfg::osc::Datagram> received;
        wfg::osc::UdpEndpoint endpoint;
    };

    /*  What a patch sent on its MIDI port, kept. */
    struct RecordingSink : wfg::midi::MidiSink
    {
        std::string send (const std::string& port, const wfg::midi::Bytes& bytes) override
        {
            sent.emplace_back (port, bytes);
            return {};
        }

        std::vector<std::pair<std::string, wfg::midi::Bytes>> sent;
    };

    wfg::process::ProcessHost::Settings hostSettings (const std::string& name)
    {
        wfg::process::ProcessHost::Settings settings;
        settings.cacheFolder = scratch (name).string();
        return settings;
    }

    struct ProcessRig
    {
        explicit ProcessRig (const std::string& name, bool withHost = true)
            : sender (listener.endpoint),
              host (hostSettings (name))
        {
            REQUIRE (mounts.load (deviceMount (listener.port()), deviceJson).ok);

            engine.log().openInMemory ({});
            wfg::doc::registerDocumentCommands (engine.commands(), document, foreignWrite());
            wfg::cue::registerCueCommands (engine.commands(), document, focus);
            wfg::cue::registerRunCommands (engine.commands(), runs);
            wfg::cue::registerGoCommands (engine.commands(), engine, runner, document, focus);

            runner.setMounts (&mounts, &sender);
            runner.setMidiSink (&midiSink);
            runner.setProcessMidi (&midiInbox);
            if (withHost)
                runner.setProcesses (&host);

            listId = document.createList ("Sound").id;

            //  A Debug build makes a Pd instance slower than a show's budget.
            document.setAttribute ("/godot/list/processBudget", "20");
            document.setAttribute ("/godot/list/goDebounce", "0");
        }

        wfg::doc::ForeignWrite foreignWrite()
        {
            return [this] (const std::string& address, const wfg::osc::Values& values)
            {
                const auto written = wfg::tree::writeToDevice (mounts, sender, address, values);
                if (! written.ok)
                    return wfg::Outcome::rejected (written.reason);
                std::vector<wfg::osc::Value> applied { wfg::osc::Value::string (address) };
                applied.insert (applied.end(), written.values.begin(), written.values.end());
                return wfg::Outcome::ok (std::move (applied));
            };
        }

        std::string makeProcess (const std::string& patch, const std::string& parent = {})
        {
            const auto id = document.createCue (parent.empty() ? listId : parent,
                                                parent.empty() ? index++ : 0, "process", "Patch").id;
            REQUIRE (! id.empty());
            document.setAttribute ("/godot/cue/" + id + "/patch", patch);
            return id;
        }

        /*  A script cue (namespace draft §66, SC.4), JavaScript unless said. */
        std::string makeScript (const std::string& source, const std::string& language = "javascript",
                                const std::string& parent = {})
        {
            const auto made = document.createCue (parent.empty() ? listId : parent,
                                                  parent.empty() ? index++ : 0, "script", "Script", {},
                                                  { { "language", language } });
            REQUIRE (made.ok);
            REQUIRE (document.setAttribute ("/godot/cue/" + made.id + "/source", source).ok);
            return made.id;
        }

        std::string makeMemo (const std::string& name)
        {
            const auto id = document.createCue (listId, index++, "memo", name).id;
            REQUIRE (! id.empty());
            return id;
        }

        void tickOnce()
        {
            runner.beforeTick (engine, tick);
            engine.processTick (tick++);
            sender.flush();
        }

        void submit (const std::string& name, std::vector<wfg::osc::Value> args = {})
        {
            REQUIRE (engine.submit ("cli", name, std::move (args)));
            tickOnce();
        }

        void fire (const std::string& cueId)
        {
            submit ("cue.fire", { wfg::osc::Value::string (cueId) });
        }

        /*  What a device with rx on reports, as `mount.heard`'s handler keeps
            it: on the tick just run, so the next tick's hook hands it on. */
        void hear (const std::string& address, float value)
        {
            mounts.noteObservation (address, { wfg::osc::Value::float32 (value) }, tick - 1, -1);
            mounts.noteHeard (deviceId, address, tick - 1);
        }

        const wfg::cue::Run* runOf (const std::string& cueId) const
        {
            const wfg::cue::Run* last = nullptr;
            for (const auto& run : runs.all())
                if (run.cue == cueId)
                    last = &run;
            return last;
        }

        std::size_t runsOf (const std::string& cueId) const
        {
            return static_cast<std::size_t> (std::count_if (runs.all().begin(), runs.all().end(),
                                                            [&] (const auto& run) { return run.cue == cueId; }));
        }

        bool tickUntil (const std::function<bool()>& done, int ticks = 300)
        {
            for (int n = 0; n < ticks; ++n)
            {
                if (done())
                    return true;
                tickOnce();
            }
            return done();
        }

        /*  A PATCH OPENS ON ITS OWN THREAD, IN REAL TIME, and three hundred of
            this rig's ticks pass in tens of milliseconds - which a starved CI
            runner's patch outlasted (Windows, 2026-10-17: two cases failed this
            on their first REQUIRE after 0.065 s, the patch not yet open). So
            past them the rig ticks on a millisecond apart, as a show's clock
            would while the patch opens, for up to ten seconds. A quick machine
            never gets that far, and the counted waits elsewhere - a run ended
            within five ticks - keep their count. */
        /*  A PATCH'S ANSWER AT `address`, waited for as `running` waits for a
            patch to open: the patches answer on their own thread, and a slow
            runner's one tick comes before they have (macOS CI, 0c6e82b3, twice). */
        bool answers (const std::string& address)
        {
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (10);

            while (! listener.valueAt (address).has_value() && std::chrono::steady_clock::now() < until)
            {
                tickOnce();
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
            }

            return listener.valueAt (address).has_value();
        }

        bool running (const std::string& cueId)
        {
            const auto isRunning = [&] { const auto* run = runOf (cueId); return run != nullptr && run->processState == "running"; };

            if (tickUntil (isRunning))
                return true;

            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds (10);

            while (std::chrono::steady_clock::now() < until)
            {
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
                tickOnce();

                if (isRunning())
                    return true;
            }

            return false;
        }

        std::vector<wfg::LogRecord> records()
        {
            return wfg::LogFile::parse (engine.log().contents()).records;
        }

        Listener listener;
        wfg::tree::MountTable mounts;
        wfg::tree::MountSender sender;
        wfg::process::ProcessHost host;
        wfg::process::MidiInbox midiInbox;
        RecordingSink midiSink;

        wfg::Engine engine;
        wfg::doc::ShowDocument document;
        wfg::cue::RunTable runs;
        wfg::cue::Focus focus;
        wfg::doc::IdRegistry runIds = wfg::doc::IdRegistry::withSeed (17);
        wfg::cue::Runner runner { document, runs, runIds, focus };

        std::string listId;
        int index = 0;
        std::int64_t tick = 1;
    };

    std::string doubling (const char* times = "2")
    {
        return std::string ("#N canvas 0 0 450 300 12;\n"
                            "#X obj 10 10 r /dev/in;\n"
                            "#X obj 10 40 * ") + times + ";\n"
               "#X obj 10 70 s /dev/out;\n"
               "#X connect 0 0 1 0;\n"
               "#X connect 1 0 2 0;\n";
    }
}

TEST_CASE ("process cue: a patch doubles what a device reports, on the wire the tick it is heard")
{
    ProcessRig rig ("pc2-double");
    const auto cue = rig.makeProcess (doubling());

    rig.fire (cue);
    REQUIRE (rig.runOf (cue) != nullptr);
    CHECK (rig.runOf (cue)->kind == "process");
    CHECK (rig.runOf (cue)->state == wfg::cue::runState::playing);
    REQUIRE (rig.running (cue));

    rig.listener.clear();
    rig.hear ("/dev/in", 0.25f);
    rig.tickOnce();

    const auto sent = rig.listener.valueAt ("/dev/out");
    REQUIRE (sent.has_value());
    CHECK (sameNumber (*sent, 0.5));

    // In the tree as a cue's write would be.
    const auto* value = rig.mounts.valueOf ("/dev/out");
    REQUIRE (value != nullptr);
    CHECK (sameNumber (value->front().asDouble(), 0.5));

}

TEST_CASE ("process cue: a patch fires a cue by name, under its own origin, and self is its own")
{
    ProcessRig rig ("pc2-fire");
    const auto bell = rig.makeMemo ("Bell");
    const auto cue = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                      "#X obj 10 10 r /dev/in;\n"
                                      "#X msg 10 40 \\; /godot/cmd/cue/fire " + bell + ";\n"
                                      "#X connect 0 0 1 0;\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    const auto processRun = rig.runOf (cue)->id;

    CHECK (rig.runsOf (bell) == 0u);
    rig.hear ("/dev/in", 1.0f);
    rig.tickOnce();
    rig.tickOnce();
    CHECK (rig.runsOf (bell) == 1u);

    const auto records = rig.records();
    const auto fired = std::find_if (records.begin(), records.end(), [&] (const auto& r)
    {
        return r.command == "cue.fire" && ! r.args.empty() && r.args.front().getString() == bell;
    });
    REQUIRE (fired != records.end());
    CHECK (fired->origin == "process:" + processRun);
}

TEST_CASE ("process cue: a patch fires a cue by its number too, as Pd writes the number (namespace draft §65, AML)")
{
    ProcessRig rig ("pc2-number");
    wfg::tree::RawSender nowhere;
    wfg::tree::registerAuthoringCommands (rig.engine.commands(), rig.document, nowhere);

    const auto bell = rig.makeMemo ("Bell");
    const auto gong = rig.makeMemo ("Gong");
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + bell + "/number", "3.1").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + gong + "/number", "12").ok);

    //  3.1 travels as Pd's float, 12 as a whole one, Z9 as a word no cue is numbered.
    const auto cue = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                      "#X obj 10 10 r /dev/in;\n"
                                      "#X msg 10 40 \\; /godot/cmd/cue/fire 3.1 \\; /godot/cmd/cue/fire 12"
                                      " \\; /godot/cmd/cue/fire Z9;\n"
                                      "#X connect 0 0 1 0;\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    rig.hear ("/dev/in", 1.0f);
    rig.tickOnce();
    rig.tickOnce();
    CHECK (rig.runsOf (bell) == 1u);
    CHECK (rig.runsOf (gong) == 1u);

    //  Logged as the number it was, under the patch's own origin; the word no cue has is refused.
    const auto records = rig.records();
    const auto said = [&records] (const std::string& number)
    {
        return std::find_if (records.begin(), records.end(), [&] (const auto& r)
        {
            return r.command == "cue.fireNumber" && ! r.args.empty() && r.args.front().isString()
                     && r.args.front().getString() == number;
        });
    };
    REQUIRE (said ("3.1") != records.end());
    CHECK (said ("3.1")->origin.rfind ("process:", 0) == 0);
    REQUIRE (said ("12") != records.end());
    REQUIRE (said ("Z9") != records.end());
    CHECK (said ("Z9")->kind == wfg::LogRecord::Kind::rejected);
}

TEST_CASE ("process cue: a patch ends its own run with self, and that is its completion")
{
    ProcessRig rig ("pc2-self");
    const auto cue = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                      "#X obj 10 10 r /dev/in;\n"
                                      "#X msg 10 40 \\; /godot/cmd/run/stop self;\n"
                                      "#X connect 0 0 1 0;\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    rig.hear ("/dev/in", 1.0f);
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue)->isFinished(); }, 10));
    CHECK (rig.runOf (cue)->state == wfg::cue::runState::done);
}

TEST_CASE ("process cue: a disable cue a patch fires switches its target off for this run")
{
    ProcessRig rig ("pc2-disable");
    const auto bell = rig.makeMemo ("Bell");
    const auto off = rig.document.createCue (rig.listId, rig.index++, "transport", "Off").id;
    rig.document.setAttribute ("/godot/cue/" + off + "/verb", "disable");
    rig.document.setAttribute ("/godot/cue/" + off + "/target", bell);

    const auto cue = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                      "#X obj 10 10 r /dev/in;\n"
                                      "#X msg 10 40 \\; /godot/cmd/cue/fire " + off + ";\n"
                                      "#X connect 0 0 1 0;\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    rig.hear ("/dev/in", 1.0f);
    rig.tickOnce();
    rig.tickOnce();

    // The bell is off: a fire by name is refused, and said so.
    REQUIRE (rig.engine.submit ("cli", "cue.fire", { wfg::osc::Value::string (bell) }));
    rig.tickOnce();
    const auto records = rig.records();
    CHECK (std::any_of (records.begin(), records.end(), [&] (const auto& r)
    {
        return r.kind == wfg::LogRecord::Kind::rejected && r.command == "cue.fire" && r.reason == "disabled";
    }));
    CHECK (rig.runsOf (bell) == 0u);
}

TEST_CASE ("process cue: Esc ends the run at once and its patch is closed; a second GO does nothing")
{
    ProcessRig rig ("pc2-esc");
    const auto cue = rig.makeProcess (doubling());
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    rig.fire (cue);
    CHECK (rig.runsOf (cue) == 1u);
    CHECK (rig.host.instances() == 1u);

    rig.submit ("run.stopAll");
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue)->isFinished(); }, 5));
    REQUIRE (rig.tickUntil ([&] { return rig.host.instances() == 0u; }, 20));

    // Nothing it would have sent leaves now.
    rig.listener.clear();
    rig.hear ("/dev/in", 0.25f);
    rig.tickOnce();
    CHECK_FALSE (rig.listener.valueAt ("/dev/out", 100).has_value());
}

TEST_CASE ("process cue: an edit opens the running patch again")
{
    ProcessRig rig ("pc2-edit");
    const auto cue = rig.makeProcess (doubling());
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    rig.document.setAttribute ("/godot/cue/" + cue + "/patch", doubling ("3"));

    std::optional<double> seen;
    for (int n = 0; n < 50 && ! (seen.has_value() && sameNumber (*seen, 0.75)); ++n)
    {
        rig.listener.clear();
        rig.hear ("/dev/in", 0.25f);
        rig.tickOnce();
        seen = rig.listener.valueAt ("/dev/out", 200);
    }
    REQUIRE (seen.has_value());
    CHECK (sameNumber (*seen, 0.75));
    CHECK (rig.runsOf (cue) == 1u);
}

TEST_CASE ("process cue: in the persistent section it is started again at the next step")
{
    ProcessRig rig ("pc2-persistent");
    const auto memo = rig.makeMemo ("Scene");
    const auto section = rig.document.createPersistent (rig.listId);
    REQUIRE (section.ok);
    const auto cue = rig.makeProcess (doubling(), section.id);

    const auto step = [&]
    {
        rig.submit ("standby.set", { wfg::osc::Value::string (memo) });
        rig.submit ("go");
        rig.tickOnce();
    };

    step();
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue) != nullptr; }, 40));
    const auto first = rig.runOf (cue)->id;
    REQUIRE (rig.running (cue));

    // Esc stops it; the next step puts it back - a new run, from its beginning.
    rig.submit ("run.stopAll");
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue)->isFinished(); }, 5));
    step();
    REQUIRE (rig.tickUntil ([&] { const auto* run = rig.runOf (cue); return run != nullptr && run->id != first; }, 40));
    REQUIRE (rig.running (cue));

    rig.listener.clear();
    rig.hear ("/dev/in", 0.25f);
    rig.tickOnce();
    const auto sent = rig.listener.valueAt ("/dev/out");
    REQUIRE (sent.has_value());
    CHECK (sameNumber (*sent, 0.5));
}

TEST_CASE ("process cue: with no host - a replay - the run plays and ends as the log says")
{
    ProcessRig rig ("pc2-replay", false);
    const auto cue = rig.makeProcess (doubling());
    rig.fire (cue);
    REQUIRE (rig.runOf (cue) != nullptr);
    CHECK (rig.runOf (cue)->state == wfg::cue::runState::playing);
    CHECK (rig.runOf (cue)->processState == "starting");

    rig.hear ("/dev/in", 0.25f);
    rig.tickOnce();
    CHECK_FALSE (rig.listener.valueAt ("/dev/out", 100).has_value());

    rig.submit ("run.stopAll");
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue)->isFinished(); }, 5));
}

TEST_CASE ("process cue: a stuck patch fails its run and holds Pd, and the show never waits on it")
{
    using clock = std::chrono::steady_clock;
    {
        ProcessRig rig ("pc2-stuck");

        const auto steady = rig.makeProcess (doubling());
        rig.fire (steady);
        REQUIRE (rig.running (steady));

        /*  Passes of [until] for seconds of Pd, far past five ticks and their
            hundred milliseconds: fifty million here, twenty times that where Pd
            is optimised, which runs fifty in a hundred and twenty milliseconds -
            in time, and rightly not stuck (audit 2026-12-26, B177). */
       #if defined (NDEBUG)
        const std::string passes = "1000000000";
       #else
        const std::string passes = "50000000";
       #endif

        const auto loop = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                           "#X obj 10 10 r /dev/in;\n"
                                           "#X msg 10 40 " + passes + ";\n"
                                           "#X obj 10 70 until;\n"
                                           "#X connect 0 0 1 0;\n"
                                           "#X connect 1 0 2 0;\n");
        rig.fire (loop);
        REQUIRE (rig.running (loop));

        /*  STUCK AFTER FIVE TICKS ONLY ONCE BOTH PATCHES ARE OPEN. A patch late
            as it opens is stuck too, by the same count, and with five set
            before the first was fired a runner that took a tenth of a second
            to open it had it stuck: `running (steady)` false after its ten
            seconds (macOS CI, 4e626076; seen here with the open slowed). */
        rig.document.setAttribute ("/godot/list/processStuckAfter", "5");
        rig.document.setAttribute ("/godot/list/processBudget", "2");

        rig.hear ("/dev/in", 1.0f);
        auto longest = clock::duration::zero();
        // Ticks a couple of milliseconds apart, as a show's are twenty: stuck is
        // late for five ticks and as long in time.
        for (int n = 0; n < 500 && ! rig.runOf (loop)->isFinished(); ++n)
        {
            const auto started = clock::now();
            rig.tickOnce();
            longest = std::max (longest, clock::now() - started);
            std::this_thread::sleep_for (2ms);
        }

        const auto* stuck = rig.runOf (loop);
        CHECK (stuck->state == wfg::cue::runState::failed);
        CHECK (stuck->error == "process-stuck");

        // The tick waited for the patches at most the budget, never the loop.
        CHECK (longest < std::chrono::milliseconds (200));

        // A patch already running carries on.
        rig.listener.clear();
        rig.hear ("/dev/in", 0.25f);
        REQUIRE (rig.answers ("/dev/out"));
        const auto sent = rig.listener.valueAt ("/dev/out");
        REQUIRE (sent.has_value());
        CHECK (sameNumber (*sent, 0.5));

        // And nothing new is opened: it would wait for ever, and stop every patch.
        const auto late = rig.makeProcess (doubling());
        rig.fire (late);
        REQUIRE (rig.tickUntil ([&] { return rig.runOf (late)->isFinished(); }, 10));
        CHECK (rig.runOf (late)->error == "pd-held");
    }

    // The loop does end, and Pd is free again: a new instance can be made.
    PdInstance after (settingsFor ("after-stuck"));
    REQUIRE (after.make());
    CHECK (after.finished (60s));
}

//==============================================================================
/*  PC.3: MIDI, what a patch says, the ports readout, process.send, the puck. */

TEST_CASE ("process cue: a note on the port its cue listens on reaches [notein]")
{
    ProcessRig rig ("pc3-notein");
    const auto cue = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                      "#X obj 10 10 notein;\n"
                                      "#X obj 10 40 s /dev/out;\n"
                                      "#X connect 0 0 1 0;\n");
    rig.document.setAttribute ("/godot/cue/" + cue + "/midiIn", "PORTA001");
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    rig.listener.clear();
    rig.midiInbox.push ("PORTB002", { 0x90, 61, 100 });   // another port: not heard
    rig.midiInbox.push ("PORTA001", { 0x90, 60, 100 });
    rig.tickOnce();

    const auto pitch = rig.listener.valueAt ("/dev/out");
    REQUIRE (pitch.has_value());
    CHECK (sameNumber (*pitch, 60.0));
    CHECK (rig.listener.packets().size() == 1u);
}

TEST_CASE ("process cue: a controller and a note reach number boxes named to send, and the run's ports say their values")
{
    /*  2026-12-03: the author's Lightpad patch showed nothing on the canvas at
        the foot. The canvas draws a box's value from the run's ports, which
        hold what its send name carried - this patch, as it stood. */
    ProcessRig rig ("pc3-nbx");
    const auto cue = rig.makeProcess ("#N canvas 0 50 640 400 12;\n"
                                      "#X obj 30 70 ctlin;\n"
                                      "#X obj 30 120 nbx 5 14 -1e+37 1e+37 0 0 cc-value empty value 0 -8 0 10 -262144 -1 -1 0 256;\n"
                                      "#X obj 100 120 nbx 5 14 -1e+37 1e+37 0 0 cc-number empty cc 0 -8 0 10 -262144 -1 -1 0 256;\n"
                                      "#X obj 320 70 notein;\n"
                                      "#X obj 320 120 nbx 5 14 -1e+37 1e+37 0 0 note-pitch empty note 0 -8 0 10 -262144 -1 -1 0 256;\n"
                                      "#X obj 30 170 hsl 128 15 0 127 0 0 cc-slider empty empty -2 -8 0 10 -262144 -1 -1 0 1;\n"
                                      "#X connect 0 0 1 0;\n"
                                      "#X connect 0 1 2 0;\n"
                                      "#X connect 3 0 4 0;\n"
                                      "#X connect 0 0 5 0;\n");
    rig.document.setAttribute ("/godot/cue/" + cue + "/midiIn", "PORTA001");
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    rig.midiInbox.push ("PORTA001", { 0xB0, 74, 90 });
    rig.midiInbox.push ("PORTA001", { 0x91, 60, 100 });
    rig.tickOnce();

    const auto* run = rig.runOf (cue);
    REQUIRE (run != nullptr);
    INFO (run->processPorts);
    CHECK (run->processPorts.find ("cc-value 90\n") != std::string::npos);
    CHECK (run->processPorts.find ("cc-number 74\n") != std::string::npos);
    CHECK (run->processPorts.find ("note-pitch 60\n") != std::string::npos);
    CHECK (run->processPorts.find ("cc-slider 90\n") != std::string::npos);
}

TEST_CASE ("process cue: [noteout] sends on the port its cue names, as a cue's message")
{
    ProcessRig rig ("pc3-noteout");
    const auto cue = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                      "#X obj 10 10 r /dev/in;\n"
                                      "#X msg 10 40 60 100;\n"
                                      "#X obj 10 70 noteout 2;\n"
                                      "#X connect 0 0 1 0;\n"
                                      "#X connect 1 0 2 0;\n");
    rig.document.setAttribute ("/godot/cue/" + cue + "/midiOut", "PORTA001");
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    rig.hear ("/dev/in", 1.0f);
    rig.tickOnce();

    REQUIRE (rig.midiSink.sent.size() == 1u);
    CHECK (rig.midiSink.sent[0].first == "PORTA001");
    CHECK (rig.midiSink.sent[0].second == wfg::midi::Bytes { 0x91, 60, 100 });
}

TEST_CASE ("process cue: what a patch prints is the run's said line, and its ports their last values")
{
    ProcessRig rig ("pc3-said");
    const auto cue = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                      "#X obj 10 10 r /dev/in;\n"
                                      "#X obj 10 40 * 2;\n"
                                      "#X obj 10 70 s /dev/out;\n"
                                      "#X obj 100 40 print level;\n"
                                      "#X connect 0 0 1 0;\n"
                                      "#X connect 1 0 2 0;\n"
                                      "#X connect 0 0 3 0;\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    rig.hear ("/dev/in", 0.25f);
    rig.tickOnce();

    const auto* run = rig.runOf (cue);
    CHECK (run->processSaid == "level: 0.25");
    CHECK (run->processPorts.find ("/dev/out 0.5\n") != std::string::npos);
    CHECK (run->processPorts.find ("/dev/in 0.25\n") != std::string::npos);
}

TEST_CASE ("process cue: process.send hands atoms to a name the patch hears")
{
    ProcessRig rig ("pc3-send");
    const auto cue = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                      "#X obj 10 10 r /knob;\n"
                                      "#X obj 10 40 s /dev/out;\n"
                                      "#X connect 0 0 1 0;\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    const auto runId = rig.runOf (cue)->id;

    rig.listener.clear();
    rig.submit ("process.send", { wfg::osc::Value::string (runId), wfg::osc::Value::string ("/knob"),
                                  wfg::osc::Value::float64 (0.75) });
    rig.tickOnce();
    const auto sent = rig.listener.valueAt ("/dev/out");
    REQUIRE (sent.has_value());
    CHECK (sameNumber (*sent, 0.75));

    // Refused for a run that is not a running process.
    REQUIRE (rig.engine.submit ("cli", "process.send", { wfg::osc::Value::string ("NONEXIST"),
                                                         wfg::osc::Value::string ("/knob") }));
    rig.tickOnce();
    const auto records = rig.records();
    CHECK (std::any_of (records.begin(), records.end(), [] (const auto& r)
    {
        return r.kind == wfg::LogRecord::Kind::rejected && r.command == "process.send";
    }));
}

TEST_CASE ("process cue: a patch hearing /godot/puck asks for the SpaceMouse and hears its axes")
{
    ProcessRig rig ("pc3-puck");
    const auto cue = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                      "#X obj 10 10 r /godot/puck;\n"
                                      "#X obj 10 40 unpack f f f f f f;\n"
                                      "#X obj 10 70 s /dev/out;\n"
                                      "#X connect 0 0 1 0;\n"
                                      "#X connect 1 2 2 0;\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    rig.tickOnce();
    CHECK (rig.runner.processesWantPuck());

    rig.listener.clear();
    rig.runner.notePuck (std::array<double, 6> { 0.1, 0.2, -0.5, 0.0, 0.0, 0.0 });
    rig.tickOnce();
    const auto z = rig.listener.valueAt ("/dev/out");
    REQUIRE (z.has_value());
    CHECK (sameNumber (*z, -0.5));

    // Not live: nothing heard.
    rig.listener.clear();
    rig.runner.notePuck (std::nullopt);
    rig.tickOnce();
    CHECK_FALSE (rig.listener.valueAt ("/dev/out", 100).has_value());
}

//==============================================================================
/*  SC.4: A SCRIPT CUE ON THE RUNNER (namespace draft §66, AMM). Every road a
    patch's run takes, with the script written in JavaScript: what it hears and
    sends, what it fires and under which origin, Esc, an edit, the persistent
    section, a replay, stuck, MIDI, its said line and ports, process.send, the
    SpaceMouse. */
namespace
{
    const std::string jsDoubling = "godot.hear('/dev/in', (x) => godot.send('/dev/out', x * 2));\n";
}

TEST_CASE ("script cue: a script doubles what a device reports, on the wire the tick it is heard")
{
    ProcessRig rig ("sc4-double");
    const auto cue = rig.makeScript (jsDoubling);

    rig.fire (cue);
    REQUIRE (rig.runOf (cue) != nullptr);
    CHECK (rig.runOf (cue)->kind == "script");
    CHECK (rig.runOf (cue)->state == wfg::cue::runState::playing);
    REQUIRE (rig.running (cue));

    rig.listener.clear();
    rig.hear ("/dev/in", 0.25f);
    rig.tickOnce();

    const auto sent = rig.listener.valueAt ("/dev/out");
    REQUIRE (sent.has_value());
    CHECK (sameNumber (*sent, 0.5));
}

TEST_CASE ("script cue: a script fires a cue by id and by number, under its own origin, and ends its own run with self")
{
    ProcessRig rig ("sc4-fire");
    wfg::tree::RawSender nowhere;
    wfg::tree::registerAuthoringCommands (rig.engine.commands(), rig.document, nowhere);

    const auto bell = rig.makeMemo ("Bell");
    const auto gong = rig.makeMemo ("Gong");
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + gong + "/number", "3.1").ok);

    const auto cue = rig.makeScript ("godot.hear('/dev/in', () => {\n"
                                     "    godot.fire('" + bell + "');\n"
                                     "    godot.fire(3.1);\n"
                                     "    godot.command('run/stop', godot.self);\n"
                                     "});\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    const auto scriptRun = rig.runOf (cue)->id;

    rig.hear ("/dev/in", 1.0f);
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue)->isFinished(); }, 10));
    CHECK (rig.runOf (cue)->state == wfg::cue::runState::done);
    CHECK (rig.runsOf (bell) == 1u);
    CHECK (rig.runsOf (gong) == 1u);

    const auto records = rig.records();
    const auto fired = std::find_if (records.begin(), records.end(), [&] (const auto& r)
    {
        return r.command == "cue.fire" && ! r.args.empty() && r.args.front().getString() == bell;
    });
    REQUIRE (fired != records.end());
    CHECK (fired->origin == "script:" + scriptRun);
    CHECK (std::any_of (records.begin(), records.end(), [&] (const auto& r)
    {
        return r.command == "cue.fireNumber" && r.origin == "script:" + scriptRun;
    }));
}

TEST_CASE ("script cue: a script sets a row of the show, as a node.set under its own origin")
{
    ProcessRig rig ("sc4-set");
    const auto bell = rig.makeMemo ("Bell");
    const auto cue = rig.makeScript ("godot.hear('/dev/in', () => godot.set('cue/" + bell + "/name', 'Rung'));\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    rig.hear ("/dev/in", 1.0f);
    rig.tickOnce();
    rig.tickOnce();
    CHECK (rig.document.getAttribute ("/godot/cue/" + bell + "/name") == std::optional<std::string> ("Rung"));
}

TEST_CASE ("script cue: Esc ends the run at once and its script is closed; a second GO does nothing")
{
    ProcessRig rig ("sc4-esc");
    const auto cue = rig.makeScript (jsDoubling);
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    rig.fire (cue);
    CHECK (rig.runsOf (cue) == 1u);
    CHECK (rig.host.instances() == 1u);

    rig.submit ("run.stopAll");
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue)->isFinished(); }, 5));
    REQUIRE (rig.tickUntil ([&] { return rig.host.instances() == 0u; }, 20));

    rig.listener.clear();
    rig.hear ("/dev/in", 0.25f);
    rig.tickOnce();
    CHECK_FALSE (rig.listener.valueAt ("/dev/out", 100).has_value());
}

TEST_CASE ("script cue: an edit opens the running script again, from its beginning")
{
    ProcessRig rig ("sc4-edit");
    const auto cue = rig.makeScript ("let n = 0;\n"
                                     "godot.hear('/dev/in', (x) => godot.send('/dev/out', x * 2 + 0 * ++n));\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    REQUIRE (rig.document.setAttribute ("/godot/cue/" + cue + "/source",
                                        "godot.hear('/dev/in', (x) => godot.send('/dev/out', x * 3));\n").ok);

    std::optional<double> seen;
    for (int n = 0; n < 50 && ! (seen.has_value() && sameNumber (*seen, 0.75)); ++n)
    {
        rig.listener.clear();
        rig.hear ("/dev/in", 0.25f);
        rig.tickOnce();
        seen = rig.listener.valueAt ("/dev/out", 200);
    }
    REQUIRE (seen.has_value());
    CHECK (sameNumber (*seen, 0.75));
    CHECK (rig.runsOf (cue) == 1u);
}

TEST_CASE ("script cue: in the persistent section it is started again at the next step")
{
    ProcessRig rig ("sc4-persistent");
    const auto memo = rig.makeMemo ("Scene");
    const auto section = rig.document.createPersistent (rig.listId);
    REQUIRE (section.ok);
    const auto cue = rig.makeScript (jsDoubling, "javascript", section.id);

    const auto step = [&]
    {
        rig.submit ("standby.set", { wfg::osc::Value::string (memo) });
        rig.submit ("go");
        rig.tickOnce();
    };

    step();
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue) != nullptr; }, 40));
    const auto first = rig.runOf (cue)->id;
    REQUIRE (rig.running (cue));

    rig.submit ("run.stopAll");
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue)->isFinished(); }, 5));
    step();
    REQUIRE (rig.tickUntil ([&] { const auto* run = rig.runOf (cue); return run != nullptr && run->id != first; }, 40));
    REQUIRE (rig.running (cue));
}

TEST_CASE ("script cue: with no host - a replay - the run plays and ends as the log says")
{
    ProcessRig rig ("sc4-replay", false);
    const auto cue = rig.makeScript (jsDoubling);
    rig.fire (cue);
    REQUIRE (rig.runOf (cue) != nullptr);
    CHECK (rig.runOf (cue)->state == wfg::cue::runState::playing);
    CHECK (rig.runOf (cue)->processState == "starting");

    rig.hear ("/dev/in", 0.25f);
    rig.tickOnce();
    CHECK_FALSE (rig.listener.valueAt ("/dev/out", 100).has_value());

    rig.submit ("run.stopAll");
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue)->isFinished(); }, 5));
}

TEST_CASE ("script cue: a stuck script fails its run and is freed; patches open and run beside it")
{
    using clock = std::chrono::steady_clock;
    ProcessRig rig ("sc4-stuck");

    const auto steady = rig.makeProcess (doubling());
    rig.fire (steady);
    REQUIRE (rig.running (steady));

    const auto loop = rig.makeScript ("godot.hear('/dev/in', () => { for (;;) {} });\n");
    rig.fire (loop);
    REQUIRE (rig.running (loop));
    //  Five ticks only once both are open, as in the stuck patch's case above.
    rig.document.setAttribute ("/godot/list/processStuckAfter", "5");
    rig.document.setAttribute ("/godot/list/processBudget", "2");

    rig.hear ("/dev/in", 1.0f);
    auto longest = clock::duration::zero();
    for (int n = 0; n < 500 && ! rig.runOf (loop)->isFinished(); ++n)
    {
        const auto started = clock::now();
        rig.tickOnce();
        longest = std::max (longest, clock::now() - started);
        std::this_thread::sleep_for (2ms);
    }

    CHECK (rig.runOf (loop)->state == wfg::cue::runState::failed);
    CHECK (rig.runOf (loop)->error == "process-stuck");
    CHECK (longest < std::chrono::milliseconds (200));
    CHECK_FALSE (rig.host.anyStuck());

    //  Interrupted, closed and freed: only the patch is left.
    REQUIRE (rig.tickUntil ([&] { return rig.host.instances() == 1u; }, 50));

    //  The patch runs on, and a patch asked for now opens.
    rig.listener.clear();
    rig.hear ("/dev/in", 0.25f);
    REQUIRE (rig.answers ("/dev/out"));

    //  The count back to a show's own first: this patch has to open, however
    //  long a runner takes over it.
    rig.document.setAttribute ("/godot/list/processStuckAfter", "50");
    const auto later = rig.makeProcess (doubling ("3"));
    rig.fire (later);
    REQUIRE (rig.running (later));
    CHECK (rig.runOf (later)->error.empty());
}

TEST_CASE ("script cue: a Lua script doubles what a device reports, and a stuck one is interrupted and freed")
{
    ProcessRig rig ("sc9-lua");
    const auto cue = rig.makeScript ("godot.hear('/dev/in', function (x)\n"
                                     "    if x > 0.9 then while true do end end\n"
                                     "    godot.send('/dev/out', x * 2)\n"
                                     "end)\n", "lua");
    rig.fire (cue);
    REQUIRE (rig.runOf (cue)->kind == "script");
    REQUIRE (rig.running (cue));

    rig.listener.clear();
    rig.hear ("/dev/in", 0.25f);
    rig.tickOnce();
    const auto sent = rig.listener.valueAt ("/dev/out");
    REQUIRE (sent.has_value());
    CHECK (sameNumber (*sent, 0.5));

    //  Five ticks only once it is open, as in the stuck patch's case above.
    rig.document.setAttribute ("/godot/list/processStuckAfter", "5");
    rig.document.setAttribute ("/godot/list/processBudget", "2");
    rig.hear ("/dev/in", 1.0f);
    for (int n = 0; n < 500 && ! rig.runOf (cue)->isFinished(); ++n)
    {
        rig.tickOnce();
        std::this_thread::sleep_for (2ms);
    }
    CHECK (rig.runOf (cue)->error == "process-stuck");
    REQUIRE (rig.tickUntil ([&] { return rig.host.instances() == 0u; }, 50));
}

TEST_CASE ("script cue: a running script whose language changes is opened again in the new one")
{
    ProcessRig rig ("sc9-language");
    const auto cue = rig.makeScript (jsDoubling);
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    //  Lua's words for the same, and the language with them: one edit, then the other.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + cue + "/source",
                                        "godot.hear('/dev/in', function (x) godot.send('/dev/out', x * 3) end)\n").ok);
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + cue + "/language", "lua").ok);

    std::optional<double> seen;
    for (int n = 0; n < 80 && ! (seen.has_value() && sameNumber (*seen, 0.75)); ++n)
    {
        rig.listener.clear();
        rig.hear ("/dev/in", 0.25f);
        rig.tickOnce();
        seen = rig.listener.valueAt ("/dev/out", 200);
    }
    REQUIRE (seen.has_value());
    CHECK (sameNumber (*seen, 0.75));
    CHECK (rig.runsOf (cue) == 1u);
    CHECK (rig.host.instances() == 1u);
}

TEST_CASE ("script cue: an object handed to send, a loop of them included, is said and sends nothing, and lists still go (audit 2026-12-26, B56)")
{
    /*  An object that leads back to itself was walked for ever on the way out,
        and Go.dot ended with it. */
    ProcessRig rig ("sc4-object");
    const auto cue = rig.makeScript ("const show = { cues: [] };\n"
                                     "show.cues.push({ parent: show });\n"
                                     "const ring = [1]; ring.push(ring);\n"
                                     "godot.hear('/dev/in', (x) => {\n"
                                     "    for (const bad of [show, ring, () => 1])\n"
                                     "        for (const way of [(v) => godot.send('/dev/bad', v), (v) => godot.set('/dev/bad', v),\n"
                                     "                           (v) => godot.command('go', v), (v) => godot.fire(v), (v) => godot.midi.send(v)])\n"
                                     "            try { way(bad); print('sent'); } catch (e) { if (! (e instanceof TypeError)) print('other'); }\n"
                                     "    godot.send('/dev/out', [x]);\n"
                                     "    godot.send('/dev/bad', show);\n"
                                     "});\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    rig.listener.clear();
    rig.hear ("/dev/in", 0.5f);
    rig.tickOnce();

    CHECK (rig.listener.valueAt ("/dev/out").has_value());
    CHECK_FALSE (rig.listener.valueAt ("/dev/bad").has_value());
    CHECK (rig.listener.packets().size() == 1u);
    CHECK (rig.runOf (cue)->state == wfg::cue::runState::playing);
    INFO ("said: " << rig.runOf (cue)->processSaid);
    CHECK (rig.runOf (cue)->processSaid.find ("an object") != std::string::npos);
}

TEST_CASE ("script cue: two lines of one serial port in one tick are both heard, in order (audit 2026-12-26, B55)")
{
    ProcessRig rig ("sc-serial-two");
    const auto cue = rig.makeScript ("const heard = [];\n"
                                     "godot.hear('/godot/serial/SR000001/in', (...w) => { heard.push(w.join(' ')); print(heard.join(',')); });\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    for (const auto* line : { "pot 1", "button 1", "pot 2" })
        REQUIRE (rig.engine.submit (std::string (wfg::origin::engine), "serial.heard",
                                    { wfg::osc::Value::string ("SR000001"), wfg::osc::Value::string (line) }));

    rig.tickOnce();
    rig.tickOnce();
    CHECK (rig.runOf (cue)->processSaid == "pot 1,button 1,pot 2");
}

TEST_CASE ("script cue: MIDI on the port its cue listens on reaches midi.hear, and midi.send leaves on the port it names")
{
    ProcessRig rig ("sc4-midi");
    const auto cue = rig.makeScript ("godot.midi.hear((status, note, velocity) => {\n"
                                     "    godot.send('/dev/out', note);\n"
                                     "    godot.midi.send(0x91, note, velocity);\n"
                                     "});\n");
    rig.document.setAttribute ("/godot/cue/" + cue + "/midiIn", "PORTA001");
    rig.document.setAttribute ("/godot/cue/" + cue + "/midiOut", "PORTB002");
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    rig.listener.clear();
    rig.midiInbox.push ("PORTB002", { 0x90, 61, 100 });   // another port: not heard
    rig.midiInbox.push ("PORTA001", { 0x90, 60, 100 });
    rig.tickOnce();

    const auto pitch = rig.listener.valueAt ("/dev/out");
    REQUIRE (pitch.has_value());
    CHECK (sameNumber (*pitch, 60.0));
    CHECK (rig.listener.packets().size() == 1u);

    REQUIRE (rig.midiSink.sent.size() == 1u);
    CHECK (rig.midiSink.sent[0].first == "PORTB002");
    CHECK (rig.midiSink.sent[0].second == wfg::midi::Bytes { 0x91, 60, 100 });
}

TEST_CASE ("script cue: what a script prints is the run's said line, a failure with its line, and its ports their last values")
{
    ProcessRig rig ("sc4-said");
    const auto cue = rig.makeScript ("godot.hear('/dev/in', (x) => {\n"
                                     "    godot.send('/dev/out', x * 2);\n"
                                     "    print('level:', x);\n"
                                     "});\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    rig.hear ("/dev/in", 0.25f);
    rig.tickOnce();

    const auto* run = rig.runOf (cue);
    CHECK (run->processSaid == "level: 0.25");
    CHECK (run->processPorts.find ("/dev/out 0.5\n") != std::string::npos);
    CHECK (run->processPorts.find ("/dev/in 0.25\n") != std::string::npos);

    //  A script that does not read says so on the run, with its line.
    REQUIRE (rig.document.setAttribute ("/godot/cue/" + cue + "/source", "godot.hear('/dev/in',\n").ok);
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (cue)->processSaid.find ("(line") != std::string::npos; }, 50));
}

TEST_CASE ("script cue: process.send hands values to an address the script hears")
{
    ProcessRig rig ("sc4-send");
    const auto cue = rig.makeScript ("godot.hear('/knob', (v) => godot.send('/dev/out', v));\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    const auto runId = rig.runOf (cue)->id;

    rig.listener.clear();
    rig.submit ("process.send", { wfg::osc::Value::string (runId), wfg::osc::Value::string ("/knob"),
                                  wfg::osc::Value::float64 (0.75) });
    rig.tickOnce();
    const auto sent = rig.listener.valueAt ("/dev/out");
    REQUIRE (sent.has_value());
    CHECK (sameNumber (*sent, 0.75));
}

TEST_CASE ("script cue: a script hearing /godot/puck asks for the SpaceMouse and hears its axes")
{
    ProcessRig rig ("sc4-puck");
    const auto cue = rig.makeScript ("godot.hear('/godot/puck', (x, y, z) => godot.send('/dev/out', z));\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));
    rig.tickOnce();
    CHECK (rig.runner.processesWantPuck());

    rig.listener.clear();
    rig.runner.notePuck (std::array<double, 6> { 0.1, 0.2, -0.5, 0.0, 0.0, 0.0 });
    rig.tickOnce();
    const auto z = rig.listener.valueAt ("/dev/out");
    REQUIRE (z.has_value());
    CHECK (sameNumber (*z, -0.5));
}

//==============================================================================
/*  PC.7: A PATCH OPENED IN PLUGDATA OR PD, as a program of its own; each save
    noticed and handed back. No program is started here: the watch is given
    none, and the commands nothing to open. */

TEST_CASE ("process editor: a patch written out for editing, and each save there noticed once")
{
    const auto folder = scratch ("pc7-watch");
    std::filesystem::remove_all (folder);
    wfg::process::editor::Watch watch (folder.string());

    const std::string patch = "#N canvas 0 50 450 300 12;\n#X obj 10 10 r /a;\n";
    CHECK (watch.open ({}, "PRCS0001", patch).empty());
    CHECK (watch.watching() == 1u);

    const auto file = std::filesystem::path (watch.fileFor ("PRCS0001"));
    REQUIRE (std::filesystem::exists (file));
    CHECK (watch.saved().empty());

    //  A save: new words, and a later time on the file.
    const std::string saved = "#N canvas 0 50 450 300 12;\n#X obj 10 10 r /b;\n";
    {
        std::ofstream out (file, std::ios::binary | std::ios::trunc);
        out << saved;
    }
    std::filesystem::last_write_time (file, std::filesystem::last_write_time (file) + std::chrono::seconds (2));

    const auto changes = watch.saved();
    REQUIRE (changes.size() == 1u);
    CHECK (changes[0].first == "PRCS0001");
    CHECK (changes[0].second == saved);
    CHECK (watch.saved().empty());

    //  A save of the same words is not a change.
    std::filesystem::last_write_time (file, std::filesystem::last_write_time (file) + std::chrono::seconds (2));
    CHECK (watch.saved().empty());
}

TEST_CASE ("process editor: a save made while the show is locked is taken once it is unlocked, and never written over (audit 2026-12-26, B59)")
{
    const auto save = [] (const std::filesystem::path& file, const std::string& words)
    {
        const auto before = std::filesystem::last_write_time (file);
        {
            std::ofstream out (file, std::ios::binary | std::ios::trunc);
            out << words;
        }
        std::filesystem::last_write_time (file, before + std::chrono::seconds (2));
    };

    const std::string first = "#N canvas 0 50 450 300 12;\n#X obj 10 10 r /a;\n";
    const std::string mine = "#N canvas 0 50 450 300 12;\n#X obj 10 10 r /mine;\n";

    const auto check = [&] (auto& watch, const std::filesystem::path& file, auto&& reopen)
    {
        save (file, mine);

        //  Offered once under the lock, to be refused and said; and again once it is off.
        CHECK (watch.saved (true).size() == 1u);
        CHECK (watch.saved (true).empty());

        //  Edit pressed again: the words saved there stand.
        reopen();
        std::ifstream in (file, std::ios::binary);
        const std::string there { std::istreambuf_iterator<char> (in), {} };
        CHECK (there == mine);

        const auto taken = watch.saved (false);
        REQUIRE (taken.size() == 1u);
        CHECK (taken.front().second == mine);
        CHECK (watch.saved (false).empty());
    };

    const auto patches = scratch ("b59-patch");
    std::filesystem::remove_all (patches);
    wfg::process::editor::Watch patch (patches.string());
    REQUIRE (patch.open ({}, "PRCS0001", first).empty());
    check (patch, patch.fileFor ("PRCS0001"), [&] { CHECK (patch.open ({}, "PRCS0001", first).empty()); });

    const auto scripts = scratch ("b59-script");
    std::filesystem::remove_all (scripts);
    wfg::process::scriptedit::Watch script (scripts.string(), [] (const std::string&) { return std::string {}; });
    REQUIRE (script.open ("SCRP0001", "javascript", first).empty());
    check (script, script.fileFor ("SCRP0001", "javascript"), [&] { CHECK (script.open ("SCRP0001", "javascript", first).empty()); });
}

TEST_CASE ("process editor: process.edit is refused on what is not a process cue and under the lock, taken in a replay")
{
    ProcessRig rig ("pc7-edit", false);
    wfg::process::editor::registerCommands (rig.engine.commands(), rig.document, nullptr, nullptr);

    const auto cue = rig.makeProcess (doubling());
    const auto memo = rig.makeMemo ("Not a patch");

    const auto refusedWith = [&] (const std::string& id) -> std::string
    {
        REQUIRE (rig.engine.submit ("cli", "process.edit", { wfg::osc::Value::string (id) }));
        rig.tickOnce();
        const auto records = rig.records();
        for (auto at = records.rbegin(); at != records.rend(); ++at)
            if (at->command == "process.edit")
                return at->kind == wfg::LogRecord::Kind::rejected ? at->reason : std::string ("applied");
        return "missing";
    };

    CHECK (refusedWith (memo) == "unknown-id");
    CHECK (refusedWith (cue) == "applied");

    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
    CHECK (refusedWith (cue) == "locked");

    //  pd.install with nothing to download: taken and ignored.
    REQUIRE (rig.engine.submit ("cli", "pd.install", {}));
    rig.tickOnce();
}

#include <wfg/engine/process/EditorDesk.h>

TEST_CASE ("editors' desk: opening is another thread's, a failure said under the origin that asked, a save taken once (audit 2026-12-26, B87)")
{
    using wfg::process::EditorDesk;

    struct Sent
    {
        std::string origin, command;
        std::vector<wfg::osc::Value> args;
    };

    std::mutex guard;
    std::vector<Sent> sent;
    const auto submit = [&] (std::string origin, std::string command, std::vector<wfg::osc::Value> args)
    {
        const std::lock_guard<std::mutex> held { guard };
        sent.push_back ({ std::move (origin), std::move (command), std::move (args) });
    };
    const auto count = [&] { const std::lock_guard<std::mutex> held { guard }; return sent.size(); };

    const auto patchFolder = scratch ("b87-patch"), scriptFolder = scratch ("b87-script");
    std::filesystem::remove_all (patchFolder);
    std::filesystem::remove_all (scriptFolder);
    wfg::process::editor::Watch patches (patchFolder.string());
    wfg::process::scriptedit::Watch scripts (scriptFolder.string(), [] (const std::string&) { return std::string ("nothing edits it"); });

    SUBCASE ("asked, it answers at once however long the program takes to be found")
    {
        std::atomic<bool> letGo { false };
        EditorDesk desk (patches, scripts, submit, [&letGo] () -> std::optional<wfg::process::editor::Found>
        {
            while (! letGo.load())
                std::this_thread::sleep_for (5ms);
            return std::nullopt;
        });
        desk.start();

        const auto began = std::chrono::steady_clock::now();
        desk.editPatch ("window", "PRCS0001", doubling());
        desk.setLocked (false);
        CHECK (desk.patchEditor().empty());
        CHECK (std::chrono::steady_clock::now() - began < 200ms);
        CHECK (count() == 0u);

        letGo.store (true);
        for (int n = 0; n < 1000 && count() == 0u; ++n)
            std::this_thread::sleep_for (5ms);
        desk.stop();

        REQUIRE (sent.size() == 1u);
        CHECK (sent[0].origin == "window");
        CHECK (sent[0].command == "editor.notOpened");
        CHECK (sent[0].args == std::vector<wfg::osc::Value> { wfg::osc::Value::string ("PRCS0001"), wfg::osc::Value::string ("pd-missing") });
    }

    SUBCASE ("each failure by its own word, and a save handed back as the cue's")
    {
        EditorDesk desk (patches, scripts, submit, [] { return std::optional<wfg::process::editor::Found> { std::in_place }; });

        desk.editScript ("ws:1", "SCRP0001", "javascript", "print(1);");
        desk.openHelp ("window");
        desk.editPatch ("window", "PRCS0001", doubling());
        desk.pass (false);
        REQUIRE (sent.size() == 2u);
        CHECK (sent[0].args[1] == wfg::osc::Value::string ("editor-missing"));
        CHECK (sent[1].args[1] == wfg::osc::Value::string ("help-missing"));
        CHECK (patches.watching() == 1u);

        const auto file = std::filesystem::path (patches.fileFor ("PRCS0001"));
        const auto before = std::filesystem::last_write_time (file);
        const std::string saved = "#N canvas 0 50 450 300 12;\n#X obj 10 10 r /b;\n";
        {
            std::ofstream out (file, std::ios::binary | std::ios::trunc);
            out << saved;
        }
        std::filesystem::last_write_time (file, before + std::chrono::seconds (2));

        sent.clear();
        desk.pass (true);
        REQUIRE (sent.size() == 1u);
        CHECK (sent[0].origin == "pd");
        CHECK (sent[0].command == "node.set");
        CHECK (sent[0].args[0] == wfg::osc::Value::string ("/godot/cue/PRCS0001/patch"));
        desk.pass (true);
        CHECK (sent.size() == 1u);
    }

    SUBCASE ("and it is refused with that word, which lastError then says")
    {
        ProcessRig rig ("b87-refused", false);
        wfg::process::registerEditorDesk (rig.engine.commands());
        REQUIRE (rig.engine.submit ("window", "editor.notOpened",
                                    { wfg::osc::Value::string ("PRCS0001"), wfg::osc::Value::string ("pd-missing") }));
        rig.tickOnce();
        CHECK (rig.engine.lastError().find ("window pd-missing editor.notOpened") != std::string::npos);
    }
}

/*  SC.7: A SCRIPT OPENED IN THIS MACHINE'S EDITOR (namespace draft §66, AMU).
    Nothing is opened here: the watch is handed an opener that only counts. */
#include <wfg/engine/process/ScriptEditing.h>

TEST_CASE ("script editor: script.edit is refused on what is not a script cue and under the lock, taken in a replay")
{
    ProcessRig rig ("sc7-edit", false);
    wfg::process::scriptedit::registerCommands (rig.engine.commands(), rig.document, nullptr);

    const auto script = rig.makeScript ("print(1);\n");
    const auto patch = rig.makeProcess (doubling());

    const auto refusedWith = [&] (const std::string& id) -> std::string
    {
        REQUIRE (rig.engine.submit ("cli", "script.edit", { wfg::osc::Value::string (id) }));
        rig.tickOnce();
        const auto records = rig.records();
        for (auto at = records.rbegin(); at != records.rend(); ++at)
            if (at->command == "script.edit")
                return at->kind == wfg::LogRecord::Kind::rejected ? at->reason : std::string ("applied");
        return "missing";
    };

    CHECK (refusedWith (patch) == "unknown-id");
    CHECK (refusedWith (script) == "applied");

    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);
    CHECK (refusedWith (script) == "locked");
}

TEST_CASE ("script editor: a script written out in its language's file, each save there noticed once")
{
    std::vector<std::string> opened;
    const auto folder = scratch ("sc7-watch").string();
    wfg::process::scriptedit::Watch watch (folder, [&opened] (const std::string& path)
    {
        opened.push_back (path);
        return std::string {};
    });

    CHECK (watch.open ("SCRP0001", "javascript", "print(1);\n").empty());
    CHECK (watch.open ("SCRP0002", "lua", "").empty());
    REQUIRE (opened.size() == 2u);
    CHECK (opened[0] == watch.fileFor ("SCRP0001", "javascript"));
    CHECK (opened[0].size() > 3);
    CHECK (opened[0].substr (opened[0].size() - 3) == ".js");
    CHECK (opened[1].substr (opened[1].size() - 4) == ".lua");
    CHECK (juce::File (opened[0]).loadFileAsString() == "print(1);\n");
    CHECK (juce::File (opened[1]).existsAsFile());
    CHECK (watch.saved().empty());

    //  A save there: noticed once, with its text.
    std::this_thread::sleep_for (20ms);
    REQUIRE (juce::File (opened[0]).replaceWithText ("print(2);\n", false, false, nullptr));
    juce::File (opened[0]).setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::seconds (2.0));
    const auto saved = watch.saved();
    REQUIRE (saved.size() == 1u);
    CHECK (saved[0].first == "SCRP0001");
    CHECK (saved[0].second == "print(2);\n");
    CHECK (watch.saved().empty());

    /*  SAVED AGAIN INSIDE THE SAME SECOND (audit 2026-12-26, B140), with the look
        between the two: both are read. JUCE's time is whole seconds on Linux,
        and the second save had the first one's. */
    for (const auto* text : { "a = 1\n", "a = 2\n", "a = 3\n" })
    {
        std::this_thread::sleep_for (20ms);
        REQUIRE (juce::File (opened[1]).replaceWithText (text, false, false, nullptr));
        const auto again = watch.saved();
        REQUIRE (again.size() == 1u);
        CHECK (again[0].second == text);
        CHECK (watch.saved().empty());
    }

    //  An opener that cannot: said.
    wfg::process::scriptedit::Watch nowhere (folder, [] (const std::string& path) { return "no program edits " + path; });
    CHECK_FALSE (nowhere.open ("SCRP0003", "javascript", "print(3);\n").empty());
}

TEST_CASE ("process editor: Pd is started looking where the show's patches look (the author, 2026-10-15)")
{
    using wfg::process::editor::commandFor;
    using wfg::process::editor::Found;

    const std::string file = "C:/cache/edit/PRCS0001.pd";
    const std::vector<std::string> paths { "/ready/pd", "C:\\the show" };

    //  plugdata is handed the file alone.
    CHECK (commandFor (Found { "plugdata.exe", "plugdata" }, file, paths)
           == std::vector<std::string> { "plugdata.exe", file });

    //  Pd looks where Go.dot's own Pd looks, each folder with forward slashes as Pd writes them.
    const auto pd = commandFor (Found { "pd.exe", "Pd 0.56-5" }, file, paths);
    REQUIRE (pd.size() == 6u);
    CHECK (pd[1] == "-path");
    CHECK (pd[2] == "/ready/pd");
    CHECK (pd[3] == "-path");
    CHECK (pd[4].find ('\\') == std::string::npos);
    CHECK (pd[5] == file);

    //  The plugins Pd's window loads from there: one fits it to a scaled
    //  screen, one listens for the next patch so every patch shares one Pd.
    const auto read = [] (const char* name)
    {
        std::ifstream in (std::filesystem::path (std::string (WFG_REPO_ROOT)) / "pd" / name, std::ios::binary);
        return std::string ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>());
    };
    const auto screen = read ("godot-screen-plugin.tcl");
    CHECK (screen.find ("font configure menufont") != std::string::npos);
    CHECK (screen.find ("zoom 2") != std::string::npos);
    const auto open = read ("godot-open-plugin.tcl");
    CHECK (open.find ("GODOT_PD_EDITOR") != std::string::npos);
    CHECK (open.find ("-myaddr 127.0.0.1") != std::string::npos);

    //  And the help patch the canvas's ? opens: a patch Pd reads whole, naming
    //  each way in and out, and MQTT as not yet.
    const auto help = read ("godot-help.pd");
    CHECK (parsePatch (help).problem.empty());
    for (const auto* named : { "r /wfs/source/1/x", "/godot/cmd/cue/fire 3.1", "notein", "ctlout",
                               "r /godot/serial/", "r /godot/puck", "r in", "s out", "MQTT" })
    {
        INFO (named);
        CHECK (help.find (named) != std::string::npos);
    }
}

TEST_CASE ("process editor: a save from Pd keeps the patch's own window place and size, and the rest as saved")
{
    using wfg::process::editor::keepWindow;
    const std::string before = "#N canvas 0 50 640 400 12;\n#X obj 20 20 r /a;\n";

    //  A zoomed window, grown and moved, saved with a new box and a new font.
    CHECK (keepWindow ("#N canvas 312 140 1280 800 16;\n#X obj 20 20 r /a;\n#X obj 20 60 print;\n", before)
           == "#N canvas 0 50 640 400 16;\n#X obj 20 20 r /a;\n#X obj 20 60 print;\n");

    //  Nothing to keep, or nothing to keep it from: as saved.
    CHECK (keepWindow ("#X obj 20 20 r /a;\n", before) == "#X obj 20 20 r /a;\n");
    CHECK (keepWindow ("#N canvas 9 9 99 99 10;\n", "") == "#N canvas 9 9 99 99 10;\n");
    CHECK (keepWindow ("#N canvas 9 9 99 99 10;\n", before) == "#N canvas 0 50 640 400 10;\n");

    //  A first line still being written, no semicolon yet: nothing kept, and nothing thrown (audit 2026-12-02).
    CHECK (keepWindow ("#N canvas 9 9 99 99 10", before).empty());
    CHECK (keepWindow ("#N canvas 9 9 99 99 1", before).empty());
}

TEST_CASE ("process editor: process.help is taken even under the lock, and in a replay opens nothing")
{
    ProcessRig rig ("pc7-help", false);
    wfg::process::editor::registerCommands (rig.engine.commands(), rig.document, nullptr, nullptr);
    REQUIRE (rig.document.setAttribute ("/godot/document/locked", "true").ok);

    REQUIRE (rig.engine.submit ("cli", "process.help", {}));
    rig.tickOnce();
    const auto records = rig.records();
    const auto last = std::find_if (records.rbegin(), records.rend(), [] (const auto& r) { return r.command == "process.help"; });
    REQUIRE (last != records.rend());
    CHECK (last->kind == wfg::LogRecord::Kind::applied);
}

TEST_CASE ("process editor: a child is started with a name set in its environment beside what it inherits")
{
    /*  How the one Pd learns where Go.dot will ask it for the next patch: the
        system's shell writes what it was given to a file. */
    const auto folder = scratch ("pc7-environment");
    std::filesystem::create_directories (folder);
    const auto file = folder / "said.txt";
    std::filesystem::remove (file);

    //  The file is named by a second name, so no quoting stands between the
    //  shell and it (the system's temporary folder, here and on CI, has no space).
    wfg::plugin::ChildLaunch child;
   #if JUCE_WINDOWS
    const std::vector<std::string> command { "cmd.exe", "/c", "echo", "%GODOT_TEST_SAID%>%GODOT_TEST_FILE%" };
   #else
    const std::vector<std::string> command { "/bin/sh", "-c", "echo \"$GODOT_TEST_SAID\" > \"$GODOT_TEST_FILE\"" };
   #endif
    REQUIRE (child.start (command, { { "GODOT_TEST_SAID", "4711 word" }, { "GODOT_TEST_FILE", file.string() } }));

    for (int wait = 0; wait < 200 && (child.isRunning() || ! std::filesystem::exists (file)); ++wait)
        std::this_thread::sleep_for (std::chrono::milliseconds (25));

    std::ifstream in (file, std::ios::binary);
    std::string said;
    std::getline (in, said);
    if (! said.empty() && said.back() == '\r')
        said.pop_back();
    CHECK (said == "4711 word");
}

//==============================================================================
/*  PC.9: GO.DOT'S READY-MADE PATCHES (namespace draft §51, ACU), each played
    through a patch that uses it - [r /in] and [r /right] into its inlets, a
    `reset` from [r /reset], its outlets to /out and /out2 - a value a tick,
    and every help patch opened with nothing printed against it. A tick is
    20 ms of Pd's time. */
namespace
{
    std::filesystem::path readyMadeFolder()
    {
        return std::filesystem::path (std::string (WFG_REPO_ROOT)) / "pd";
    }

    PdInstance::Settings withReadyMade (const std::string& name)
    {
        auto settings = settingsFor (name);
        settings.searchPaths.push_back (readyMadeFolder().string());
        return settings;
    }

    std::string around (const std::string& box, int inlets, int outlets)
    {
        std::string text = "#N canvas 0 0 450 300 12;\n"
                           "#X obj 10 10 r /in;\n"
                           "#X obj 200 10 r /right;\n"
                           "#X obj 300 10 r /reset;\n"
                           "#X msg 300 40 reset;\n"
                           "#X obj 10 80 " + box + ";\n"
                           "#X obj 10 140 s /out;\n"
                           "#X obj 200 140 s /out2;\n"
                           "#X connect 0 0 4 0;\n"
                           "#X connect 2 0 3 0;\n"
                           "#X connect 3 0 4 0;\n"
                           "#X connect 4 0 5 0;\n";
        if (inlets > 1)
            text += "#X connect 1 0 4 1;\n";
        if (outlets > 1)
            text += "#X connect 4 1 6 0;\n";
        return text;
    }

    /*  What Pd printed that says something did not work. */
    std::vector<std::string> troubleIn (const Outbox& outbox)
    {
        std::vector<std::string> out;
        for (const auto& line : outbox.printed)
            for (const char* word : { "error", "couldn't", "no method", "failed", "bad ", "unknown", "can't" })
                if (line.find (word) != std::string::npos)
                {
                    out.push_back (line);
                    break;
                }
        return out;
    }

    std::string joined (const std::vector<std::string>& lines)
    {
        std::string out;
        for (const auto& line : lines)
            out += line + "\n";
        return out;
    }

    int bangsTo (const Outbox& outbox, const std::string& to)
    {
        return static_cast<int> (std::count_if (outbox.sent.begin(), outbox.sent.end(),
                                                [&to] (const Sent& s) { return s.to == to && s.selector == "bang"; }));
    }

    std::vector<std::string> wordsSentTo (const Outbox& outbox, const std::string& to)
    {
        std::vector<std::string> out;
        for (const auto& sent : outbox.sent)
            if (sent.to == to)
                for (const auto& atom : sent.atoms)
                    if (! atom.isNumber)
                        out.push_back (atom.word);
        return out;
    }

    struct Played
    {
        PdInstance pd;

        Played (const std::string& name, const std::string& box, int inlets, int outlets)
            : pd (withReadyMade (name))
        {
            makeAndOpen (pd, around (box, inlets, outlets));
            const auto opened = pd.takeOutbox();
            INFO (joined (opened.printed));
            CHECK (troubleIn (opened).empty());
        }

        Outbox tick (std::vector<Input> inputs = {}) { return tickOnce (pd, std::move (inputs)); }
        Outbox in (double value) { return tick ({ { "/in", { Atom::of (value) } } }); }
        Outbox in (Atoms atoms) { return tick ({ { "/in", std::move (atoms) } }); }
        Outbox right (double value) { return tick ({ { "/right", { Atom::of (value) } } }); }
        Outbox reset() { return tick ({ { "/reset", {} } }); }

        /*  The one number a value in sends to /out, or nothing. */
        std::optional<double> out (double value)
        {
            const auto sent = numbersSentTo (in (value), "/out");
            if (sent.empty())
                return std::nullopt;
            CHECK (sent.size() == 1u);
            return sent.front();
        }
    };

    bool is (std::optional<double> got, double expected)
    {
        return got.has_value() && sameNumber (*got, expected);
    }
}

TEST_CASE ("ready-made: go.avg - the average of the last values, forgotten on reset, a new window from the right")
{
    Played avg ("go-avg", "go.avg 4", 2, 1);
    CHECK (is (avg.out (1.0), 1.0));
    CHECK (is (avg.out (2.0), 1.5));
    CHECK (is (avg.out (3.0), 2.0));
    CHECK (is (avg.out (4.0), 2.5));
    CHECK (is (avg.out (5.0), 3.5));      // 1 has left the window of four
    CHECK (is (avg.out (6.0), 4.5));

    avg.reset();
    CHECK (is (avg.out (10.0), 10.0));

    CHECK (numbersSentTo (avg.right (2.0), "/out").empty());
    CHECK (is (avg.out (4.0), 4.0));
    CHECK (is (avg.out (6.0), 5.0));
    CHECK (is (avg.out (8.0), 7.0));
}

TEST_CASE ("ready-made: go.avg in ms - the values that came in the window's time")
{
    Played avg ("go-avg-ms", "go.avg 100 ms", 2, 1);
    CHECK (is (avg.out (10.0), 10.0));    // at 0 ms
    CHECK (is (avg.out (20.0), 15.0));    // at 20
    CHECK (is (avg.out (30.0), 20.0));    // at 40
    for (int tick = 3; tick < 7; ++tick)
        CHECK (numbersSentTo (avg.tick(), "/out").empty());
    CHECK (is (avg.out (40.0), 35.0));    // at 140: what came at 0 and 20 is older than 100 ms
    for (int tick = 8; tick < 20; ++tick)
        avg.tick();
    CHECK (is (avg.out (50.0), 50.0));    // at 400: alone
}

TEST_CASE ("ready-made: go.minmax - the smallest and the largest of the last values")
{
    Played minmax ("go-minmax", "go.minmax 3", 2, 2);
    const auto both = [&minmax] (double value)
    {
        const auto outbox = minmax.in (value);
        const auto low = numbersSentTo (outbox, "/out");
        const auto high = numbersSentTo (outbox, "/out2");
        REQUIRE (low.size() == 1u);
        REQUIRE (high.size() == 1u);
        return std::pair { low[0], high[0] };
    };
    CHECK (both (5.0) == std::pair { 5.0, 5.0 });
    CHECK (both (1.0) == std::pair { 1.0, 5.0 });
    CHECK (both (9.0) == std::pair { 1.0, 9.0 });
    CHECK (both (7.0) == std::pair { 1.0, 9.0 });
    CHECK (both (8.0) == std::pair { 7.0, 9.0 });    // 5 and 1 have left
    minmax.reset();
    CHECK (both (-3.0) == std::pair { -3.0, -3.0 });
}

TEST_CASE ("ready-made: go.minmax in ms - over the window's time")
{
    Played minmax ("go-minmax-ms", "go.minmax 60 ms", 2, 2);
    CHECK (numbersSentTo (minmax.in (9.0), "/out2") == std::vector<double> { 9.0 });   // at 0
    minmax.in (2.0);                                                                      // at 20
    for (int tick = 2; tick < 4; ++tick)
        minmax.tick();
    const auto outbox = minmax.in (5.0);                                                  // at 80: 9 is gone
    CHECK (numbersSentTo (outbox, "/out") == std::vector<double> { 2.0 });
    CHECK (numbersSentTo (outbox, "/out2") == std::vector<double> { 5.0 });
}

TEST_CASE ("ready-made: go.smooth - each value part of the way, the first whole")
{
    Played smooth ("go-smooth", "go.smooth 0.5", 2, 1);
    CHECK (is (smooth.out (10.0), 10.0));
    CHECK (is (smooth.out (20.0), 15.0));
    CHECK (is (smooth.out (20.0), 17.5));
    smooth.reset();
    CHECK (is (smooth.out (4.0), 4.0));
    smooth.right (0.0);
    CHECK (is (smooth.out (8.0), 8.0));

    Played byDefault ("go-smooth-default", "go.smooth", 2, 1);
    CHECK (is (byDefault.out (0.0), 0.0));
    CHECK (is (byDefault.out (100.0), 25.0));       // three quarters kept
}

TEST_CASE ("ready-made: go.scale - one range onto another, clipped when asked, changed by message")
{
    Played scale ("go-scale", "go.scale 0 10 100 200", 1, 1);
    CHECK (is (scale.out (5.0), 150.0));
    CHECK (is (scale.out (20.0), 300.0));
    CHECK (numbersSentTo (scale.in ({ Atom::of (std::string ("clip")), Atom::of (1.0) }), "/out").empty());
    CHECK (is (scale.out (20.0), 200.0));
    scale.in ({ Atom::of (std::string ("out")), Atom::of (1.0), Atom::of (0.0) });
    CHECK (is (scale.out (5.0), 0.5));               // upside down
    scale.in ({ Atom::of (std::string ("in")), Atom::of (0.0), Atom::of (100.0) });
    CHECK (is (scale.out (25.0), 0.75));

    Played plain ("go-scale-plain", "go.scale", 1, 1);
    CHECK (is (plain.out (0.25), 0.25));

    Played clipped ("go-scale-clip", "go.scale 0 1 -90 90 clip", 1, 1);
    CHECK (is (clipped.out (2.0), 90.0));
    CHECK (is (clipped.out (0.5), 0.0));
}

TEST_CASE ("ready-made: go.deadband - a value passes only once it has moved past the band")
{
    Played band ("go-deadband", "go.deadband 4", 2, 1);
    CHECK (is (band.out (100.0), 100.0));
    CHECK_FALSE (band.out (102.0).has_value());
    CHECK (is (band.out (105.0), 105.0));
    CHECK_FALSE (band.out (101.0).has_value());     // four is not past a band of four
    CHECK (is (band.out (100.0), 100.0));
    band.reset();
    CHECK (is (band.out (100.0), 100.0));            // the first after reset
    band.right (0.0);
    CHECK_FALSE (band.out (100.0).has_value());
    CHECK (is (band.out (101.0), 101.0));
}

TEST_CASE ("ready-made: go.change - a number or a word that is not the last one")
{
    Played change ("go-change", "go.change", 2, 1);
    CHECK (is (change.out (3.0), 3.0));
    CHECK_FALSE (change.out (3.0).has_value());
    CHECK (is (change.out (4.0), 4.0));

    const auto word = [&change] (const char* w) { return wordsSentTo (change.in ({ Atom::of (std::string (w)) }), "/out"); };
    CHECK (word ("open") == std::vector<std::string> { "open" });
    CHECK (word ("open").empty());
    CHECK (word ("shut") == std::vector<std::string> { "shut" });

    change.reset();
    CHECK (is (change.out (4.0), 4.0));
    CHECK (word ("shut") == std::vector<std::string> { "shut" });

    change.tick ({ { "/right", {} } });               // a bang on the right forgets too
    CHECK (is (change.out (4.0), 4.0));
}

TEST_CASE ("ready-made: go.edge - a bang going up past the band, another going down")
{
    Played edge ("go-edge", "go.edge 50 10", 2, 2);
    const auto crossed = [&edge] (double value)
    {
        const auto outbox = edge.in (value);
        return std::pair { bangsTo (outbox, "/out"), bangsTo (outbox, "/out2") };
    };
    CHECK (crossed (40.0) == std::pair { 0, 0 });    // the first says where it is
    CHECK (crossed (52.0) == std::pair { 0, 0 });    // inside the band
    CHECK (crossed (60.0) == std::pair { 1, 0 });
    CHECK (crossed (70.0) == std::pair { 0, 0 });
    CHECK (crossed (50.0) == std::pair { 0, 0 });
    CHECK (crossed (44.0) == std::pair { 0, 1 });
    CHECK (crossed (30.0) == std::pair { 0, 0 });
    edge.reset();
    CHECK (crossed (60.0) == std::pair { 0, 0 });
    CHECK (crossed (40.0) == std::pair { 0, 1 });
    edge.right (20.0);                                // a new threshold
    CHECK (crossed (30.0) == std::pair { 1, 0 });
}

TEST_CASE ("ready-made: go.hold - a value held for its time, then the resting value")
{
    Played hold ("go-hold", "go.hold 100", 2, 1);
    std::vector<std::pair<int, double>> seen;
    const auto at = [&] (int tick, Outbox outbox)
    {
        for (const auto value : numbersSentTo (outbox, "/out"))
            seen.emplace_back (tick, value);
    };
    for (int tick = 0; tick < 30; ++tick)
    {
        if (tick == 0 || tick == 8 || tick == 10 || tick == 20)
            at (tick, hold.in (1.0));
        else if (tick == 22)
            at (tick, hold.in (0.0));                 // the resting value: it passes, and the hold ends
        else
            at (tick, hold.tick());
    }
    const std::vector<std::pair<int, double>> expected {
        { 0, 1.0 }, { 5, 0.0 },                       // 100 ms after 0
        { 8, 1.0 }, { 10, 1.0 }, { 15, 0.0 },         // held again from 200 ms
        { 20, 1.0 }, { 22, 0.0 } };
    CHECK (seen == expected);
}

TEST_CASE ("ready-made: go.ratelimit - one message every so often, the newest of those that waited")
{
    Played limit ("go-ratelimit", "go.ratelimit 100", 2, 1);
    std::vector<std::pair<int, std::vector<double>>> seen;
    for (int tick = 0; tick < 25; ++tick)
    {
        Outbox outbox;
        if (tick <= 2)
            outbox = limit.in (static_cast<double> (tick + 1));
        else if (tick == 12)
            outbox = limit.in (4.0);
        else if (tick == 13)
            outbox = limit.in ({ Atom::of (5.0), Atom::of (6.0) });
        else
            outbox = limit.tick();
        if (const auto sent = numbersSentTo (outbox, "/out"); ! sent.empty())
            seen.emplace_back (tick, sent);
    }
    const std::vector<std::pair<int, std::vector<double>>> expected {
        { 0, { 1.0 } },                                // the first at once
        { 5, { 3.0 } },                                // 2 was overtaken by 3
        { 12, { 4.0 } },                               // idle again since 200 ms
        { 17, { 5.0, 6.0 } } };                        // a list, 100 ms after 4
    CHECK (seen == expected);
}

TEST_CASE ("ready-made: every help patch opens with nothing printed against it")
{
    int opened = 0;
    for (const auto& entry : std::filesystem::directory_iterator (readyMadeFolder()))
    {
        const auto file = entry.path().filename().string();
        if (file.size() < 8 || file.substr (file.size() - 8) != "-help.pd")
            continue;

        INFO (file);
        std::ifstream in (entry.path(), std::ios::binary);
        const std::string text ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>());
        CHECK (parsePatch (text).problem.empty());

        PdInstance pd (withReadyMade ("help-" + file.substr (0, file.size() - 3)));
        makeAndOpen (pd, text);
        const auto outbox = pd.takeOutbox();
        INFO (joined (outbox.printed));
        CHECK (troubleIn (outbox).empty());
        ++opened;
    }
    CHECK (opened == 10);       // the nine ready-made patches' and godot-help.pd, the canvas's ?
}

TEST_CASE ("ready-made: the example show opens, its two patches play with the ready-made ones found, and its script")
{
    const auto bundle = juce::File (juce::String (std::string (WFG_REPO_ROOT))).getChildFile ("packaging/Examples/Process examples");
    wfg::doc::ShowDocument document;
    REQUIRE (wfg::doc::Bundle::open (bundle, document).ok);

    const auto patchOf = [&document] (const char* id)
    {
        const auto patch = document.getAttribute (std::string ("/godot/cue/") + id + "/patch");
        REQUIRE (patch.has_value());
        return *patch;
    };

    //  SENSOR TO CUES: a light coming up fires Lights up once, going down Lights down once.
    PdInstance sensor (withReadyMade ("example-sensor"));
    makeAndOpen (sensor, patchOf ("PXSENS0R"));
    {
        const auto opened = sensor.takeOutbox();
        INFO (joined (opened.printed));
        CHECK (troubleIn (opened).empty());
    }
    std::vector<std::string> fired;
    const auto light = [&] (double value)
    {
        for (const auto& sent : tickOnce (sensor, { { "/sensor/light", { Atom::of (value) } } }).sent)
            if (sent.to == "/godot/cmd/cue/fire")
                fired.push_back (sent.selector);
    };
    light (0.0);
    for (int tick = 0; tick < 10; ++tick)
        light (1000.0);
    CHECK (fired == std::vector<std::string> { "PXSHN001" });
    for (int tick = 0; tick < 10; ++tick)
        light (0.0);
    CHECK (fired == std::vector<std::string> { "PXSHN001", "PXDARK01" });

    //  SLIDER TO DESK: the slider's 64 goes to the desk as 64/127.
    PdInstance slider (withReadyMade ("example-slider"));
    makeAndOpen (slider, patchOf ("PXFADER1"));
    {
        const auto opened = slider.takeOutbox();
        INFO (joined (opened.printed));
        CHECK (troubleIn (opened).empty());
    }
    const auto desk = numbersSentTo (tickOnce (slider, { { "/slider", { Atom::of (64.0) } } }), "/desk/fader/1");
    REQUIRE (desk.size() == 1u);
    CHECK (std::abs (desk[0] - 64.0 / 127.0) < 1e-5);

    //  SENSOR TO CUES, IN A SCRIPT (namespace draft §66): the same two cues, once each.
    const auto source = document.getAttribute ("/godot/cue/PXSCRPT1/source");
    REQUIRE (source.has_value());
    CHECK (document.getAttribute ("/godot/cue/PXSCRPT1/language") == std::optional<std::string> ("javascript"));
    wfg::process::ScriptInstance script (wfg::process::makeJavascript, {});
    REQUIRE (script.make());
    REQUIRE (script.finished (5s));
    REQUIRE (script.open (*source));
    REQUIRE (script.finished (5s));
    INFO (script.problem());
    REQUIRE (script.opened());

    std::vector<std::string> scripted;
    const auto lightToScript = [&] (double value)
    {
        REQUIRE (script.tick ({ { "/sensor/light", { Atom::of (value) } } }));
        REQUIRE (script.finished (5s));
        for (const auto& sent : script.takeOutbox().sent)
            if (sent.to == "/godot/cmd/cue/fire")
                scripted.push_back (sent.atoms.front().word);
    };
    lightToScript (0.0);
    for (int tick = 0; tick < 20; ++tick)
        lightToScript (1000.0);
    CHECK (scripted == std::vector<std::string> { "PXSHN001" });
    for (int tick = 0; tick < 20; ++tick)
        lightToScript (0.0);
    CHECK (scripted == std::vector<std::string> { "PXSHN001", "PXDARK01" });

    //  AND IN LUA: the same two cues, once each.
    const auto luaSource = document.getAttribute ("/godot/cue/PXSCRPT2/source");
    REQUIRE (luaSource.has_value());
    CHECK (document.getAttribute ("/godot/cue/PXSCRPT2/language") == std::optional<std::string> ("lua"));
    wfg::process::ScriptInstance luaScript (wfg::process::makeLua, {});
    REQUIRE (luaScript.make());
    REQUIRE (luaScript.finished (5s));
    REQUIRE (luaScript.open (*luaSource));
    REQUIRE (luaScript.finished (5s));
    INFO (luaScript.problem());
    REQUIRE (luaScript.opened());

    std::vector<std::string> luaFired;
    const auto lightToLua = [&] (double value)
    {
        REQUIRE (luaScript.tick ({ { "/sensor/light", { Atom::of (value) } } }));
        REQUIRE (luaScript.finished (5s));
        for (const auto& sent : luaScript.takeOutbox().sent)
            if (sent.to == "/godot/cmd/cue/fire")
                luaFired.push_back (sent.atoms.front().word);
    };
    lightToLua (0.0);
    for (int tick = 0; tick < 20; ++tick)
        lightToLua (1000.0);
    CHECK (luaFired == std::vector<std::string> { "PXSHN001" });
    for (int tick = 0; tick < 20; ++tick)
        lightToLua (0.0);
    CHECK (luaFired == std::vector<std::string> { "PXSHN001", "PXDARK01" });
}

//==============================================================================
/*  PC.10: A SERIAL PORT IN A PATCH - a line heard as a `serial.heard` record
    reaches [r /godot/serial/<id>/in] the next tick, and a line a patch sends
    to [s /godot/serial/<id>/out] reaches the port. The port is a fake: what
    is written to it is kept, and it says nothing of its own. */
namespace
{
    struct WrittenDown final : wfg::serial::Link
    {
        explicit WrittenDown (std::shared_ptr<std::pair<std::mutex, std::string>> into) : kept (std::move (into)) {}

        std::optional<std::string> read (std::chrono::milliseconds) override
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
            return std::string {};
        }

        bool write (const std::string& bytes) override
        {
            const std::lock_guard<std::mutex> held (kept->first);
            kept->second += bytes;
            return true;
        }

        std::string problem() const override { return {}; }

        std::shared_ptr<std::pair<std::mutex, std::string>> kept;
    };
}

TEST_CASE ("serial port: a line heard reaches the patch the next tick, and a line it sends reaches the port")
{
    ProcessRig rig ("pc10-serial");

    auto written = std::make_shared<std::pair<std::mutex, std::string>>();
    wfg::serial::SerialTable ports ([written] (const std::string&, int, std::string&) -> std::unique_ptr<wfg::serial::Link>
    {
        return std::make_unique<WrittenDown> (written);
    });
    wfg::serial::Wanted arduino;
    arduino.id = "SR000001";
    arduino.path = "COM3";
    ports.reconcile ({ arduino });
    const auto until = std::chrono::steady_clock::now() + 2s;
    while (ports.stateOf ("SR000001").state != "open" && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for (2ms);
    REQUIRE (ports.stateOf ("SR000001").state == "open");
    rig.runner.setSerialPorts (&ports);

    const auto cue = rig.makeProcess ("#N canvas 0 0 450 300 12;\n"
                                      "#X obj 10 10 r /godot/serial/SR000001/in;\n"
                                      "#X obj 10 40 * 2;\n"
                                      "#X obj 10 70 s /dev/out;\n"
                                      "#X msg 100 40 led \\$1;\n"
                                      "#X obj 100 70 s /godot/serial/SR000001/out;\n"
                                      "#X connect 0 0 1 0;\n"
                                      "#X connect 1 0 2 0;\n"
                                      "#X connect 0 0 3 0;\n"
                                      "#X connect 3 0 4 0;\n");
    rig.fire (cue);
    REQUIRE (rig.running (cue));

    rig.listener.clear();
    rig.submit ("serial.heard", { wfg::osc::Value::string ("SR000001"), wfg::osc::Value::string ("21") });
    CHECK (rig.runner.heardLines().lastLine ("SR000001") == "21");
    rig.tickOnce();

    const auto doubled = rig.listener.valueAt ("/dev/out");
    REQUIRE (doubled.has_value());
    CHECK (sameNumber (*doubled, 42.0));

    const auto deadline = std::chrono::steady_clock::now() + 2s;
    std::string seen;
    while (std::chrono::steady_clock::now() < deadline)
    {
        {
            const std::lock_guard<std::mutex> held (written->first);
            seen = written->second;
        }
        if (! seen.empty())
            break;
        std::this_thread::sleep_for (2ms);
    }
    CHECK (seen == "led 21\n");

    //  Every line, not only a changed one: the same line twice is heard twice.
    rig.listener.clear();
    rig.submit ("serial.heard", { wfg::osc::Value::string ("SR000001"), wfg::osc::Value::string ("21") });
    CHECK (rig.answers ("/dev/out"));

    //  In the log as the port said it.
    const auto records = rig.records();
    CHECK (std::count_if (records.begin(), records.end(), [] (const wfg::LogRecord& r)
                          { return r.command == "serial.heard" && r.kind == wfg::LogRecord::Kind::applied; }) == 2);
}

//==============================================================================
/*  PC.12: WHAT PATCHES COST (namespace draft §51.6). M56, a tick of a patch of
    fifty objects with a value in and out; M58, ten of them at once, each on its
    own thread, against the budget a tick gives them. Measured and said; held
    only loosely, since a Debug build on a CI machine is not a show machine -
    what is held is that the patches answer and none is stuck. */
namespace
{
    /*  [r /in], forty-eight [+ 1] in a row, [s /out]: fifty objects. */
    std::string fiftyObjects()
    {
        std::string text = "#N canvas 0 0 450 300 12;\n#X obj 10 10 r /in;\n";
        for (int i = 0; i < 48; ++i)
            text += "#X obj 10 " + std::to_string (30 + 20 * i) + " + 1;\n";
        text += "#X obj 10 1000 s /out;\n";
        for (int i = 0; i < 49; ++i)
            text += "#X connect " + std::to_string (i) + " 0 " + std::to_string (i + 1) + " 0;\n";
        return text;
    }
}

TEST_CASE ("M56: a tick of a patch of fifty objects, a value in and out")
{
    PdInstance pd (settingsFor ("m56"));
    makeAndOpen (pd, fiftyObjects());

    constexpr int ticks = 500;
    double last = 0.0;
    const auto start = std::chrono::steady_clock::now();

    for (int tick = 0; tick < ticks; ++tick)
    {
        const auto out = numbersSentTo (tickOnce (pd, { { "/in", { Atom::of (static_cast<double> (tick)) } } }), "/out");
        REQUIRE (out.size() == 1u);
        last = out[0];
    }

    const auto micros = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - start).count() / ticks;
    CHECK (sameNumber (last, 499.0 + 48.0));
    MESSAGE ("M56: a tick of a fifty-object patch, a value in and out, " << micros
             << " us on average, the hand-off to its thread and back included");
    CHECK (micros < 20000.0);
}

TEST_CASE ("M58: ten patches of fifty objects at once, each on its own thread, against the budget")
{
    wfg::process::ProcessHost host (hostSettings ("m58"));
    std::vector<wfg::process::WantedProcess> wanted;
    for (int i = 0; i < 10; ++i)
        wanted.push_back ({ "RUN" + std::to_string (i), "CUE" + std::to_string (i), fiftyObjects() });

    double value = 0.0;
    const auto inputs = [&value] (const std::string&, const std::vector<std::string>&)
    {
        wfg::process::TickInputs in;
        in.heard.push_back ({ "/in", { Atom::of (value) } });
        return in;
    };
    constexpr auto budget = std::chrono::microseconds (20000);

    /*  Made and opened, one step a tick at a quiet point. Ticked at the
        engine's own rate and waited for by the clock, not by a count: a tick
        returns at once while a step is out, so two hundred of them back to
        back could end before a loaded machine had opened every patch - six of
        ten on GitHub's Windows runner, more than once. A patch late on the
        tick it is counted is open all the same. */
    int opened = 0;
    std::string states;
    const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds (30);
    while (opened < 10 && std::chrono::steady_clock::now() < giveUp)
    {
        const auto tickStart = std::chrono::steady_clock::now();
        opened = 0;
        states.clear();
        for (const auto& result : host.tick (wanted, inputs, budget, 50))
        {
            opened += result.state == "running" || result.state == "late" ? 1 : 0;
            states += result.run + " " + result.state + "; ";
        }
        std::this_thread::sleep_until (tickStart + std::chrono::milliseconds (20));
    }
    INFO ("after opening: " << states);
    REQUIRE (opened == 10);

    constexpr int ticks = 250;
    double worst = 0.0, total = 0.0;
    int answered = 0, late = 0;

    for (int tick = 0; tick < ticks; ++tick)
    {
        value = tick;
        const auto start = std::chrono::steady_clock::now();
        const auto results = host.tick (wanted, inputs, budget, 50);
        const auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
        worst = std::max (worst, ms);
        total += ms;

        for (const auto& result : results)
        {
            late += result.state == "late" ? 1 : 0;
            for (const auto& sent : result.sent)
                answered += sent.to == "/out" ? 1 : 0;
        }
    }

    MESSAGE ("M58: ten fifty-object patches at once, a tick in " << total / ticks << " ms on average, "
             << worst << " ms at worst, " << late << " late of " << ticks * 10 << ", "
             << answered << " answers");

    /*  A late patch is not handed the next value until it is back, and is
        handed the newest then: on a slow machine some values are passed over,
        never the patch. */
    CHECK (answered >= ticks * 10 / 2);
    CHECK_FALSE (host.anyStuck());
}

/*  SC.1: THE HOST DRIVES AN INTERFACE (namespace draft §66, AMP). A run in a
    language the host does not run is said, and fails nothing else: the patch
    beside it opens and answers as ever. */
TEST_CASE ("process host: a run in a language Go.dot does not run says so, and a patch beside it runs")
{
    wfg::process::ProcessHost host (hostSettings ("sc1-language"));
    std::vector<wfg::process::WantedProcess> wanted;
    wanted.push_back ({ "RUNA", "CUEA", fiftyObjects() });
    wanted.push_back ({ "RUNB", "CUEB", "whatever", "cobol" });

    const auto inputs = [] (const std::string&, const std::vector<std::string>&)
    {
        wfg::process::TickInputs in;
        in.heard.push_back ({ "/in", { Atom::of (1.0) } });
        return in;
    };

    std::string said;
    bool patchRunning = false;
    const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds (30);
    while (! (patchRunning && ! said.empty()) && std::chrono::steady_clock::now() < giveUp)
    {
        for (const auto& result : host.tick (wanted, inputs, std::chrono::microseconds (20000), 50))
        {
            if (result.run == "RUNA")
                patchRunning = patchRunning || result.state == "running";
            if (result.run == "RUNB")
                for (const auto& line : result.printed)
                    said = line;
        }
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
    CHECK (patchRunning);
    CHECK (said == "Go.dot does not run cobol");
    CHECK (host.instances() == 2u);
    CHECK_FALSE (host.anyStuck());
}

/*  SC.3: A STUCK SCRIPT HOLDS NOTHING (namespace draft §66, AMP, AMQ). A
    script in an endless loop is stuck as a patch would be, and its run fails
    process-stuck; but it is interrupted, closed and freed, and Pd's gate stays
    open: the patch beside it runs on, and a patch asked for afterwards opens. */
TEST_CASE ("process host: a stuck script is interrupted and freed, and patches open and run beside it")
{
    wfg::process::ProcessHost host (hostSettings ("sc3-stuck-script"));
    std::vector<wfg::process::WantedProcess> wanted;
    wanted.push_back ({ "RUNA", "CUEA", fiftyObjects() });
    wanted.push_back ({ "RUNS", "CUES", "godot.hear('/loop', () => { for (;;) {} });\n", "javascript" });

    bool loop = false;
    const auto inputs = [&loop] (const std::string& run, const std::vector<std::string>&)
    {
        wfg::process::TickInputs in;
        in.heard.push_back ({ "/in", { Atom::of (1.0) } });
        if (loop && run == "RUNS")
            in.heard.push_back ({ "/loop", {} });
        return in;
    };

    const auto states = [&] (const std::vector<wfg::process::ProcessResult>& results, const std::string& run)
    {
        for (const auto& result : results)
            if (result.run == run)
                return result.state;
        return std::string {};
    };

    constexpr auto budget = std::chrono::microseconds (20000);
    constexpr int stuckAfter = 5;
    const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds (30);

    //  Both open.
    bool bothRunning = false;
    while (! bothRunning && std::chrono::steady_clock::now() < giveUp)
    {
        const auto results = host.tick (wanted, inputs, budget, stuckAfter);
        bothRunning = states (results, "RUNA") == "running" && states (results, "RUNS") == "running";
        std::this_thread::sleep_for (std::chrono::milliseconds (20));
    }
    REQUIRE (bothRunning);

    //  The script stuck: failed process-stuck, and nothing of Pd held.
    loop = true;
    std::string failure;
    while (failure.empty() && std::chrono::steady_clock::now() < giveUp)
    {
        for (const auto& result : host.tick (wanted, inputs, budget, stuckAfter))
            if (result.run == "RUNS" && ! result.failure.empty())
                failure = result.failure;
        std::this_thread::sleep_for (std::chrono::milliseconds (20));
    }
    CHECK (failure == "process-stuck");
    CHECK_FALSE (host.anyStuck());

    //  Its run ended, as the Runner ends a failed one: closed and freed.
    loop = false;
    wanted.pop_back();
    while (host.instances() > 1 && std::chrono::steady_clock::now() < giveUp)
    {
        host.tick (wanted, inputs, budget, stuckAfter);
        std::this_thread::sleep_for (std::chrono::milliseconds (20));
    }
    CHECK (host.instances() == 1u);

    //  A patch asked for now opens - no pd-held - and the first one runs on.
    wanted.push_back ({ "RUNB", "CUEB", fiftyObjects() });
    bool opened = false;
    while (! opened && std::chrono::steady_clock::now() < giveUp)
    {
        const auto results = host.tick (wanted, inputs, budget, stuckAfter);
        for (const auto& result : results)
            CHECK (result.failure.empty());
        opened = states (results, "RUNB") == "running" && states (results, "RUNA") == "running";
        std::this_thread::sleep_for (std::chrono::milliseconds (20));
    }
    CHECK (opened);
}

//==============================================================================
/*  M69-M71: WHAT A SCRIPT COSTS (namespace draft §66.6), beside M56 and M58's
    patches: the same work - a value in, forty-eight additions, a value out -
    written in JavaScript; ten at once against the budget; and an endless loop
    from its first late tick to its instance freed. */
namespace
{
    std::string fortyEightAdditions()
    {
        return "godot.hear('/in', (x) => {\n"
               "    let v = x;\n"
               "    for (let i = 0; i < 48; ++i)\n"
               "        v = v + 1;\n"
               "    godot.send('/out', v);\n"
               "});\n";
    }
}

TEST_CASE ("M69: a tick of a JavaScript script doing a fifty-object patch's work, a value in and out")
{
    wfg::process::ScriptInstance js (wfg::process::makeJavascript, {});
    REQUIRE (js.make());
    REQUIRE (js.finished (5s));
    REQUIRE (js.open (fortyEightAdditions()));
    REQUIRE (js.finished (5s));
    REQUIRE (js.opened());

    constexpr int ticks = 500;
    double last = 0.0;
    const auto start = std::chrono::steady_clock::now();
    for (int tick = 0; tick < ticks; ++tick)
    {
        REQUIRE (js.tick ({ { "/in", { Atom::of (static_cast<double> (tick)) } } }));
        REQUIRE (js.finished (5s));
        const auto out = numbersSentTo (js.takeOutbox(), "/out");
        REQUIRE (out.size() == 1u);
        last = out[0];
    }
    const auto micros = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - start).count() / ticks;
    CHECK (sameNumber (last, 499.0 + 48.0));
    MESSAGE ("M69: a tick of a JavaScript script doing a fifty-object patch's work, a value in and out, " << micros
             << " us on average, the hand-off to its thread and back included");
    CHECK (micros < 20000.0);
}

TEST_CASE ("M69: a tick of a Lua script doing the same work")
{
    wfg::process::ScriptInstance script (wfg::process::makeLua, {});
    REQUIRE (script.make());
    REQUIRE (script.finished (5s));
    REQUIRE (script.open ("godot.hear('/in', function (x)\n"
                          "    local v = x\n"
                          "    for i = 1, 48 do v = v + 1 end\n"
                          "    godot.send('/out', v)\n"
                          "end)\n"));
    REQUIRE (script.finished (5s));
    REQUIRE (script.opened());

    constexpr int ticks = 500;
    double last = 0.0;
    const auto start = std::chrono::steady_clock::now();
    for (int tick = 0; tick < ticks; ++tick)
    {
        REQUIRE (script.tick ({ { "/in", { Atom::of (static_cast<double> (tick)) } } }));
        REQUIRE (script.finished (5s));
        const auto out = numbersSentTo (script.takeOutbox(), "/out");
        REQUIRE (out.size() == 1u);
        last = out[0];
    }
    const auto micros = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - start).count() / ticks;
    CHECK (sameNumber (last, 499.0 + 48.0));
    MESSAGE ("M69: a tick of a Lua script doing a fifty-object patch's work, a value in and out, " << micros
             << " us on average, the hand-off to its thread and back included");
    CHECK (micros < 20000.0);
}

TEST_CASE ("M70: ten scripts at once, each on its own thread, against the budget")
{
    std::string language = "javascript", source = fortyEightAdditions(), word = "JavaScript";
    SUBCASE ("JavaScript") {}
    SUBCASE ("Lua")
    {
        language = "lua";
        word = "Lua";
        source = "godot.hear('/in', function (x) local v = x for i = 1, 48 do v = v + 1 end godot.send('/out', v) end)\n";
    }

    wfg::process::ProcessHost host (hostSettings ("m70-" + language));
    std::vector<wfg::process::WantedProcess> wanted;
    for (int i = 0; i < 10; ++i)
        wanted.push_back ({ "RUN" + std::to_string (i), "CUE" + std::to_string (i), source, language });

    double value = 0.0;
    const auto inputs = [&value] (const std::string&, const std::vector<std::string>&)
    {
        wfg::process::TickInputs in;
        in.heard.push_back ({ "/in", { Atom::of (value) } });
        return in;
    };
    constexpr auto budget = std::chrono::microseconds (20000);

    int opened = 0;
    const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds (30);
    while (opened < 10 && std::chrono::steady_clock::now() < giveUp)
    {
        const auto tickStart = std::chrono::steady_clock::now();
        opened = 0;
        for (const auto& result : host.tick (wanted, inputs, budget, 50))
            opened += result.state == "running" || result.state == "late" ? 1 : 0;
        std::this_thread::sleep_until (tickStart + std::chrono::milliseconds (20));
    }
    REQUIRE (opened == 10);

    constexpr int ticks = 250;
    double worst = 0.0, total = 0.0;
    int answered = 0, late = 0;
    for (int tick = 0; tick < ticks; ++tick)
    {
        value = tick;
        const auto start = std::chrono::steady_clock::now();
        const auto results = host.tick (wanted, inputs, budget, 50);
        const auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
        worst = std::max (worst, ms);
        total += ms;
        for (const auto& result : results)
        {
            late += result.state == "late" ? 1 : 0;
            for (const auto& sent : result.sent)
                answered += sent.to == "/out" ? 1 : 0;
        }
    }

    MESSAGE ("M70: ten " << word << " scripts at once, a tick in " << total / ticks << " ms on average, "
             << worst << " ms at worst, " << late << " late of " << ticks * 10 << ", " << answered << " answers");
    CHECK (answered >= ticks * 10 / 2);
    CHECK_FALSE (host.anyStuck());
}

TEST_CASE ("M71: a script in an endless loop, from its first late tick to its instance freed")
{
    std::string language = "javascript", source = "godot.hear('/loop', () => { for (;;) {} });\n", word = "JavaScript";
    SUBCASE ("JavaScript") {}
    SUBCASE ("Lua")
    {
        language = "lua";
        word = "Lua";
        source = "godot.hear('/loop', function () while true do end end)\n";
    }

    wfg::process::ProcessHost host (hostSettings ("m71-" + language));
    std::vector<wfg::process::WantedProcess> wanted { { "RUNS", "CUES", source, language } };

    bool loop = false;
    const auto inputs = [&loop] (const std::string&, const std::vector<std::string>&)
    {
        wfg::process::TickInputs in;
        if (loop)
            in.heard.push_back ({ "/loop", {} });
        return in;
    };
    constexpr auto budget = std::chrono::microseconds (2000);

    const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds (30);
    bool running = false;
    while (! running && std::chrono::steady_clock::now() < giveUp)
    {
        for (const auto& result : host.tick (wanted, inputs, budget, 50))
            running = result.state == "running";
        std::this_thread::sleep_for (std::chrono::milliseconds (20));
    }
    REQUIRE (running);

    //  At the show's own rate, a tick each 20 ms, as the show's threshold - fifty ticks and a second - says.
    loop = true;
    const auto looped = std::chrono::steady_clock::now();
    std::optional<std::chrono::steady_clock::time_point> failed, freed;
    while (! freed.has_value() && std::chrono::steady_clock::now() < giveUp)
    {
        const auto tickStart = std::chrono::steady_clock::now();
        for (const auto& result : host.tick (wanted, inputs, budget, 50))
            if (result.failure == "process-stuck" && ! failed.has_value())
            {
                failed = std::chrono::steady_clock::now();
                wanted.clear();     // the Runner ends a failed run
                loop = false;
            }
        if (failed.has_value() && host.instances() == 0u)
            freed = std::chrono::steady_clock::now();
        std::this_thread::sleep_until (tickStart + std::chrono::milliseconds (20));
    }
    REQUIRE (failed.has_value());
    REQUIRE (freed.has_value());

    const auto ms = [] (auto a, auto b) { return std::chrono::duration<double, std::milli> (b - a).count(); };
    MESSAGE ("M71: an endless " << word << " loop failed process-stuck " << ms (looped, *failed) << " ms after it began, and its"
             " instance was freed " << ms (*failed, *freed) << " ms after that");
    CHECK_FALSE (host.anyStuck());
    CHECK (ms (*failed, *freed) < 1000.0);
}

//==============================================================================
/*  RD.1: A PATCH'S OWN [netsend] HELD WITH THE MACHINE (namespace draft §58,
    AGG). Pd's x_net.c is amended by the build to ask a hook before it sends;
    `NetsendHold` points the hook at a hold while it lives. Held, the send is
    reported done - the object stays connected, its outlet says nothing - and
    nothing reaches the socket; let go, or the hook gone, it leaves. */
#include <wfg/engine/pair/Hold.h>

#include <cstdint>

TEST_CASE ("hold: a patch's own [netsend] sends nothing while the machine holds, and stays connected")
{
    std::mutex guard;
    std::vector<std::vector<std::uint8_t>> heard;
    wfg::osc::UdpEndpoint listener;
    REQUIRE (listener.start (0, [&guard, &heard] (wfg::osc::Datagram datagram)
                                {
                                    const std::lock_guard<std::mutex> lock { guard };
                                    heard.push_back (std::move (datagram.bytes));
                                }));

    const auto heardCount = [&guard, &heard]
    {
        const std::lock_guard<std::mutex> lock { guard };
        return heard.size();
    };

    const auto waitForHeard = [&heardCount] (std::size_t wanted, std::chrono::milliseconds limit)
    {
        const auto until = std::chrono::steady_clock::now() + limit;
        while (heardCount() < wanted && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for (2ms);
        return heardCount() >= wanted;
    };

    /*  [r /connect] -> connect 127.0.0.1 $1 -> [netsend -u -b] -> [s /state], and
        [r /go] -> the eight bytes of the OSC message /a -> the same [netsend]. */
    PdInstance pd (settingsFor ("netsend"));
    makeAndOpen (pd, "#N canvas 0 0 450 300 12;\n"
                     "#X obj 10 10 r /connect;\n"
                     "#X msg 10 40 connect 127.0.0.1 \\$1;\n"
                     "#X obj 10 120 netsend -u -b;\n"
                     "#X obj 200 10 r /go;\n"
                     "#X msg 200 40 send 47 97 0 0 44 0 0 0;\n"
                     "#X obj 10 160 s /state;\n"
                     "#X connect 0 0 1 0;\n"
                     "#X connect 1 0 2 0;\n"
                     "#X connect 3 0 4 0;\n"
                     "#X connect 4 0 2 0;\n"
                     "#X connect 2 0 5 0;\n");

    const auto connected = tickOnce (pd, { { "/connect", { Atom::of (static_cast<double> (listener.boundPort())) } } });
    REQUIRE (numbersSentTo (connected, "/state") == std::vector<double> { 1.0 });

    wfg::pair::Hold hold { true };

    {
        const NetsendHold hook { hold };

        const auto held = tickOnce (pd, { { "/go", {} } });
        CHECK (numbersSentTo (held, "/state").empty());       // no failure, so no disconnect
        CHECK_FALSE (waitForHeard (1, 200ms));

        hold.set (false);
        tickOnce (pd, { { "/go", {} } });
        CHECK (waitForHeard (1, 2000ms));
    }

    //  The object that set the hook gone, the hold no longer reaches Pd.
    hold.set (true);
    tickOnce (pd, { { "/go", {} } });
    CHECK (waitForHeard (2, 2000ms));

    listener.stop();
}

//==============================================================================
/*  PD'S LOAD LIST, ITS LOAD STACK, AND THE STACK ITS THREADS RUN ON (namespace
    draft §51.9, found 2026-10-13).

    Pd keeps a list of the abstractions it has loaded, so that none is loaded
    twice, and it is one list for the process, as the classes it mirrors are.
    Pd 0.56-5 kept each entry as the address of the symbol the loading
    instance made for the name, and compared addresses: once that instance was
    freed, and its symbols with it, the list held dead addresses, and a later
    instance's NEW name could be given one of them - read as loaded, nothing
    registered, asked again, a thousand deep (Linux's depth message) or off
    the end of the thread's stack (macOS, Windows). The runs it reddened met
    it by chance, in the ready-made cases; the first case below meets it on
    purpose. The build's copy of s_loader.c keeps the names themselves. */
namespace
{
    /*  An abstraction where the instance's search path finds it: [inlet],
        each of `boxes` in a row, [outlet]. */
    void writeAbstraction (const std::filesystem::path& folder, const std::string& name, const std::vector<std::string>& boxes)
    {
        std::filesystem::create_directories (folder);
        std::string text = "#N canvas 0 0 450 300 12;\n#X obj 10 10 inlet;\n";
        for (std::size_t i = 0; i < boxes.size(); ++i)
            text += "#X obj 10 " + std::to_string (40 + 30 * i) + " " + boxes[i] + ";\n";
        text += "#X obj 10 " + std::to_string (40 + 30 * boxes.size()) + " outlet;\n";
        for (std::size_t i = 0; i <= boxes.size(); ++i)
            text += "#X connect " + std::to_string (i) + " 0 " + std::to_string (i + 1) + " 0;\n";

        std::ofstream out (folder / (name + ".pd"), std::ios::binary | std::ios::trunc);
        out << text;
        REQUIRE (out.good());
    }

    /*  [r /in] -> [box] -> [s /out]. */
    std::string through (const std::string& box)
    {
        return "#N canvas 0 0 450 300 12;\n"
               "#X obj 10 10 r /in;\n"
               "#X obj 10 40 " + box + ";\n"
               "#X obj 10 70 s /out;\n"
               "#X connect 0 0 1 0;\n"
               "#X connect 1 0 2 0;\n";
    }

    bool onCi()
    {
        return juce::SystemStats::getEnvironmentVariable ("GITHUB_ACTIONS", {}) == "true";
    }
}

TEST_CASE ("process: an abstraction a freed instance loaded never stands for a later instance's new one")
{
    /*  One instance after another, each opening an abstraction no instance of
        this process has opened before, and freed before the next is made -
        the order that leaves a freed instance's addresses on the list - three
        hundred times. A new name read as loaded prints the depth message and
        "couldn't create", and its patch answers nothing. */
    const auto folder = scratch ("fresh-abstractions");
    constexpr int patches = 300;
    int answered = 0;
    std::string firstTrouble;

    for (int i = 0; i < patches && firstTrouble.empty(); ++i)
    {
        const auto name = "wfgfresh" + std::to_string (i);
        writeAbstraction (folder, name, { "+ " + std::to_string (i) });

        auto settings = settingsFor ("fresh");
        settings.searchPaths.push_back (folder.string());
        PdInstance pd (settings);
        makeAndOpen (pd, through (name));

        const auto opened = pd.takeOutbox();
        if (! troubleIn (opened).empty())
        {
            firstTrouble = "patch " + std::to_string (i) + ", " + name + ":\n" + joined (opened.printed);
            break;
        }

        const auto out = numbersSentTo (tickOnce (pd, { { "/in", { Atom::of (1.0) } } }), "/out");
        if (out.size() == 1u && sameNumber (out[0], 1.0 + i))
            ++answered;
        else
            firstTrouble = "patch " + std::to_string (i) + ", " + name + ", answered nothing";
    }

    INFO (firstTrouble);
    CHECK (firstTrouble.empty());
    CHECK (answered == patches);
}

TEST_CASE ("process: a patch's thread has eight megabytes of stack, whatever a thread is given here")
{
    struct Seen
    {
        std::mutex lock;
        std::condition_variable done;
        bool ran = false;
        std::size_t bytes = 0;
    };
    const auto seen = std::make_shared<Seen>();

    REQUIRE (startPatchThread ([seen]
    {
        const auto bytes = stackBytesOfThisThread();
        const std::lock_guard<std::mutex> held (seen->lock);
        seen->bytes = bytes;
        seen->ran = true;
        seen->done.notify_all();
    }));
    {
        std::unique_lock<std::mutex> held (seen->lock);
        REQUIRE (seen->done.wait_for (held, 5s, [&seen] { return seen->ran; }));
    }

    std::size_t plain = 0;
    std::thread ([&plain] { plain = stackBytesOfThisThread(); }).join();
    MESSAGE ("a patch's thread has " << seen->bytes << " bytes of stack; a std::thread here has " << plain);

    CHECK (patchThreadStackBytes >= std::size_t { 8 } * 1024 * 1024);
   #if defined (_WIN32) || defined (__APPLE__) || defined (__linux__)
    CHECK (seen->bytes >= patchThreadStackBytes);
   #endif
}

TEST_CASE ("process: a patch nesting abstractions deep opens on its thread, where a plain thread's stack would end")
{
    /*  Abstraction 0 holds 1, which holds 2, and so on: each level a patch
        read inside the reading of the one above, which is Pd's own recursion,
        well inside its guard of a thousand - and deeper than a std::thread's
        stack holds on macOS or Windows, so this case ends the test program
        if a patch's thread is ever made the plain way again. Measured
        2026-10-13 (MSVC, Debug): about 6 kB of stack a level, a std::thread's
        megabyte ending between 150 and 200 deep; three hundred is about two
        megabytes of the eight. */
    const auto folder = scratch ("deep-abstractions");
    constexpr int depth = 300;
    for (int level = 0; level < depth; ++level)
        writeAbstraction (folder, "wfgdeep" + std::to_string (level),
                          { level + 1 < depth ? "wfgdeep" + std::to_string (level + 1) : std::string ("+ 1") });

    auto settings = settingsFor ("deep");
    settings.searchPaths.push_back (folder.string());
    PdInstance pd (settings);
    makeAndOpen (pd, through ("wfgdeep0"));
    const auto opened = pd.takeOutbox();
    INFO (joined (opened.printed));
    CHECK (troubleIn (opened).empty());
    CHECK (numbersSentTo (tickOnce (pd, { { "/in", { Atom::of (41.0) } } }), "/out") == std::vector<double> { 42.0 });
}

TEST_CASE ("process: two patches loading abstractions and making objects at once never take each other's place")
{
    /*  PD'S LOAD STACK - which canvas is loading, so that what is read lands
        in it - was one for the process in Pd 0.56-5, and each instance's
        thread pushes and pops it: whenever a patch opens, and whenever an
        object is made, at a tick too. Two patches did that at once whenever a
        first load let go of Pd's shared lock part-way, as it does, and
        whenever two ticks made objects, which they do under the read lock
        both hold - each could pop the other's canvas. The build's copy of
        m_pd.c keeps it per thread.

        Two instances, each round both opening at once a patch whose
        abstraction holds another, both new to the process, beside a
        ready-made one; then both ticked at once, each tick making and
        clearing a hundred pairs of objects in a subpatch, and a value sent
        through the abstractions. Fewer rounds on CI, whose machines are
        slower and where the case is a guard rather than a hunt. */
    const int rounds = onCi() ? 10 : 40;
    constexpr int ticksPerRound = 5;
    const auto folder = scratch ("together-abstractions");

    const auto settingsOf = [&folder] (const std::string& side)
    {
        auto settings = settingsFor ("together-" + side);
        settings.searchPaths.push_back (folder.string());
        settings.searchPaths.push_back (readyMadeFolder().string());
        return settings;
    };
    PdInstance a (settingsOf ("a"));
    PdInstance b (settingsOf ("b"));
    REQUIRE (a.make());
    REQUIRE (b.make());
    REQUIRE (a.finished (10s));
    REQUIRE (b.finished (10s));
    REQUIRE (a.made());
    REQUIRE (b.made());

    const auto patchFor = [&folder] (const std::string& side, int round)
    {
        const auto outer = "wfgtogether" + side + std::to_string (round);
        const auto inner = outer + "in";
        writeAbstraction (folder, inner, { "+ 1" });
        writeAbstraction (folder, outer, { inner, inner });
        return "#N canvas 0 0 450 300 12;\n"
               "#X obj 10 10 r /in;\n"
               "#X obj 10 40 " + outer + ";\n"
               "#X obj 10 70 go.change;\n"
               "#X obj 10 100 s /out;\n"
               "#X obj 200 10 r /make;\n"
               "#X obj 200 40 until;\n"
               "#X msg 200 70 \\; pd-sub clear \\; pd-sub obj 10 10 f \\; pd-sub obj 10 40 + 1;\n"
               "#N canvas 0 0 450 300 sub 0;\n"
               "#X restore 200 100 pd sub;\n"
               "#X connect 0 0 1 0;\n"
               "#X connect 1 0 2 0;\n"
               "#X connect 2 0 3 0;\n"
               "#X connect 4 0 5 0;\n"
               "#X connect 5 0 6 0;\n";
    };

    std::string firstTrouble;
    const auto look = [&firstTrouble] (const char* side, int round, const char* when, const Outbox& outbox)
    {
        if (firstTrouble.empty() && ! troubleIn (outbox).empty())
            firstTrouble = std::string (side) + ", round " + std::to_string (round) + ", " + when + ":\n" + joined (outbox.printed);
    };
    int answered = 0;

    for (int round = 0; round < rounds && firstTrouble.empty(); ++round)
    {
        REQUIRE (a.open (patchFor ("a", round)));
        REQUIRE (b.open (patchFor ("b", round)));
        REQUIRE (a.finished (10s));
        REQUIRE (b.finished (10s));
        INFO ("round " << round << ": " << a.problem() << " / " << b.problem());
        REQUIRE (a.opened());
        REQUIRE (b.opened());
        look ("a", round, "opening", a.takeOutbox());
        look ("b", round, "opening", b.takeOutbox());

        for (int tick = 0; tick < ticksPerRound; ++tick)
        {
            const auto value = static_cast<double> (round * 100 + tick);
            const std::vector<Input> inputs { { "/in", { Atom::of (value) } }, { "/make", { Atom::of (100.0) } } };
            REQUIRE (a.tick (inputs));
            REQUIRE (b.tick (inputs));
            REQUIRE (a.finished (10s));
            REQUIRE (b.finished (10s));

            for (auto* side : { &a, &b })
            {
                const auto outbox = side->takeOutbox();
                look (side == &a ? "a" : "b", round, "ticking", outbox);
                const auto out = numbersSentTo (outbox, "/out");
                answered += out.size() == 1u && sameNumber (out[0], value + 2.0) ? 1 : 0;
            }
        }
    }

    INFO (firstTrouble);
    CHECK (firstTrouble.empty());
    CHECK (answered == rounds * ticksPerRound * 2);
}

/*  PURE DATA DOWNLOADED ON FIRST USE (namespace draft §65, §187): fetched from
    Go.dot's own copy, or from its author's address, held to its fingerprint
    (audit 2026-12-24, A26), unpacked and put in place - into a folder of the
    test's own, never the machine's `Go.dot/pd`. Skipped unless WFG_PD_DOWNLOAD
    is set: it is thirteen megabytes from servers CI does not own. */
TEST_CASE ("process: Pure Data downloaded, held to its fingerprint, unpacked and put in place")
{
    if (juce::SystemStats::getEnvironmentVariable ("WFG_PD_DOWNLOAD", {}).isEmpty()
          || ! wfg::process::editor::canDownload())
        return;

    const auto folder = std::filesystem::temp_directory_path()
                          / ("wfg-pd-install-" + std::to_string (std::random_device {}()));
    const auto into = folder / "pd";
    REQUIRE (std::filesystem::create_directories (folder));

    {
        wfg::process::editor::Installer installer { into.string() };
        REQUIRE (installer.start());

        auto status = installer.status();

        for (int waited = 0; waited < 1200 && status.state != "done" && status.state != "failed"; ++waited)
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (500));
            status = installer.status();
        }

        MESSAGE ("Pure Data from " << wfg::process::editor::downloadSource() << ": " << status.state << " "
                 << status.problem);
        REQUIRE (status.state == "done");
    }

    //  A program in it, and nothing of the download left beside it.
    auto programs = 0;

    for (const auto& entry : std::filesystem::recursive_directory_iterator (into))
    {
        const auto name = entry.path().filename().string();

        if (name == "pd.exe" || name == "pd.com" || name == "Pd")
            ++programs;
    }

    CHECK (programs >= 1);
    CHECK_FALSE (std::filesystem::exists (folder / "pd-downloading"));

    std::error_code ignored;
    std::filesystem::remove_all (folder, ignored);
}

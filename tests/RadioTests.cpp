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
    The radio cue (namespace draft §161, BOR, BOS; RW.3): a wireless mic
    watched from its GO until it is stopped. In the document - its receiver and
    its channel, written and read back - and on the Runner: playing at once and
    until stopped, Esc and watch.stop ending it, the persistent section putting
    it back at the next step, and never a byte sent to the receiver.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include "TestSupport.h"

#include <wfg/engine/Engine.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/Ids.h>
#include <wfg/engine/document/Schema.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/osc/UdpEndpoint.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/MountSender.h>

#include <fstream>
#include <functional>
#include <sstream>
#include <string>

using namespace wfg;

namespace
{
    std::string presetText (const std::string& slug)
    {
        std::ifstream in (std::string (WFG_REPO_ROOT) + "/presets/devices/" + slug + ".json", std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }

    struct RadioRig
    {
        RadioRig()
        {
            REQUIRE (socket.start (0, [] (osc::Datagram) {}));

            tree::MountDeclaration receiver;
            receiver.id = mountId;
            receiver.prefix = "/shure1";
            receiver.namespaceFile = "presets/shure-axient-digital.json";
            receiver.host = "127.0.0.1";
            receiver.port = 9;   // nobody: a byte sent would be counted, never answered
            receiver.transport = "tcp";
            receiver.wire = "shure";
            REQUIRE (mounts.load (receiver, presetText ("shure-axient-digital")).ok);

            engine.log().openInMemory ({});
            doc::registerDocumentCommands (engine.commands(), document);
            cue::registerCueCommands (engine.commands(), document, focus);
            cue::registerRunCommands (engine.commands(), runs);
            cue::registerGoCommands (engine.commands(), engine, runner, document, focus, runIds);
            runner.setMounts (&mounts, &sender);

            listId = document.createList ("Sound").id;
            document.setAttribute ("/godot/list/goDebounce", "0");
        }

        ~RadioRig() { socket.stop(); }

        std::string makeRadio (const std::string& channel, const std::string& parent = {})
        {
            const auto made = document.createCue (parent.empty() ? listId : parent, parent.empty() ? index++ : 0,
                                                  "radio", "Lead", {},
                                                  { { "device", mountId }, { "channel", channel } });
            REQUIRE (made.ok);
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

        void submit (const std::string& name, std::vector<osc::Value> args = {})
        {
            REQUIRE (engine.submit ("cli", name, std::move (args)));
            tickOnce();
        }

        const cue::Run* runOf (const std::string& cueId) const
        {
            const cue::Run* last = nullptr;
            for (const auto& run : runs.all())
                if (run.cue == cueId)
                    last = &run;
            return last;
        }

        bool watching (const std::string& cueId) const
        {
            const auto* run = runOf (cueId);
            return run != nullptr && run->state == cue::runState::playing;
        }

        bool tickUntil (const std::function<bool()>& done, int ticks = 60)
        {
            for (int n = 0; n < ticks; ++n)
            {
                if (done())
                    return true;
                tickOnce();
            }
            return done();
        }

        const std::string mountId = "SHURE001";
        osc::UdpEndpoint socket;
        tree::MountTable mounts;
        tree::MountSender sender { socket };

        Engine engine;
        doc::ShowDocument document;
        cue::RunTable runs;
        cue::Focus focus;
        doc::IdRegistry runIds = doc::IdRegistry::withSeed (17);
        cue::Runner runner { document, runs, runIds, focus };

        std::string listId;
        int index = 0;
        std::int64_t tick = 1;
    };
}

//==============================================================================
TEST_CASE ("radio cue: made with its receiver and channel, written and read back as it was")
{
    doc::ShowDocument document;
    const auto listId = document.createList ("Main").id;

    const auto made = document.createCue (listId, 0, "radio", "Lead", {},
                                          { { "device", "SHURE001" }, { "channel", "2" } });
    REQUIRE (made.ok);
    CHECK (document.findById (made.id).getType().toString() == "Radio");

    const auto base = "/godot/cue/" + made.id + "/";
    CHECK (document.getAttribute (base + "device") == std::optional<std::string> ("SHURE001"));
    CHECK (document.getAttribute (base + "channel") == std::optional<std::string> ("2"));

    //  A radio cue has no file, no level and no message: it writes nothing.
    const auto& schema = doc::Schema::instance();
    CHECK (schema.attribute ("Radio", "device") != nullptr);
    CHECK (schema.attribute ("Radio", "file") == nullptr);
    CHECK (schema.attribute ("Radio", "address") == nullptr);

    const auto written = doc::CanonicalXml::write (document);
    CHECK (written.find ("<Radio ") != std::string::npos);

    doc::ShowDocument again;
    const auto read = doc::CanonicalXml::read (written, again);
    INFO ((read.problems.empty() ? std::string {} : read.problems.front()));
    REQUIRE (read.ok);
    CHECK (again.getAttribute (base + "channel") == std::optional<std::string> ("2"));
    CHECK (doc::CanonicalXml::write (again) == written);
}

TEST_CASE ("radio cue: a sampler takes none as a member - a press would only watch a mic")
{
    doc::ShowDocument document;
    const auto listId = document.createList ("Main").id;
    const auto group = document.createCue (listId, 0, "group", "Bank", {}, { { "mode", "sampler" } });
    REQUIRE (group.ok);
    CHECK_FALSE (document.createCue (group.id, 0, "radio", {}).ok);
}

TEST_CASE ("radio cue: its GO watches until it is stopped, and the receiver is sent nothing")
{
    RadioRig rig;
    const auto radio = rig.makeRadio ("2");

    rig.submit ("cue.fire", { osc::Value::string (radio) });
    REQUIRE (rig.runOf (radio) != nullptr);
    CHECK (rig.runOf (radio)->kind == "radio");
    CHECK (rig.watching (radio));

    //  It does not end by itself, as a memo does the next tick.
    for (int n = 0; n < 20; ++n)
        rig.tickOnce();
    CHECK (rig.watching (radio));
    CHECK (rig.sender.sentFor (rig.mountId) == 0);

    //  Esc ends it, as it ends every run - and still sends the receiver nothing (BEU).
    rig.submit ("run.stopAll");
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (radio)->isFinished(); }, 10));
    CHECK (rig.sender.sentFor (rig.mountId) == 0);
}

TEST_CASE ("radio cue: watch.stop ends one watch and leaves the others; on another kind it is refused")
{
    RadioRig rig;
    const auto lead = rig.makeRadio ("1");
    const auto band = rig.makeRadio ("2");
    const auto memo = rig.makeMemo ("Scene");

    rig.submit ("cue.fire", { osc::Value::string (lead) });
    rig.submit ("cue.fire", { osc::Value::string (band) });
    REQUIRE (rig.watching (lead));
    REQUIRE (rig.watching (band));

    rig.submit ("watch.stop", { osc::Value::string (lead) });
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (lead)->isFinished(); }, 10));
    CHECK (rig.watching (band));

    //  A second stop of the same mic does nothing, and a memo is no radio.
    CHECK (rig.engine.submit ("cli", "watch.stop", { osc::Value::string (lead) }));
    rig.tickOnce();
    CHECK (rig.engine.submit ("cli", "watch.stop", { osc::Value::string (memo) }));
    rig.tickOnce();
    CHECK (rig.watching (band));
    CHECK (rig.sender.sentFor (rig.mountId) == 0);
}

TEST_CASE ("radio cue: in the persistent section - watched from the first step, through Esc, back after a double Esc, off after watch.stop")
{
    RadioRig rig;
    const auto memo = rig.makeMemo ("Scene");
    const auto later = rig.makeMemo ("Next scene");
    const auto section = rig.document.createPersistent (rig.listId);
    REQUIRE (section.ok);
    const auto radio = rig.makeRadio ("3", section.id);

    const auto step = [&] (const std::string& from)
    {
        rig.submit ("standby.set", { osc::Value::string (from) });
        rig.submit ("go");
        rig.tickOnce();
    };

    step (memo);
    REQUIRE (rig.tickUntil ([&] { return rig.watching (radio); }, 40));
    const auto first = rig.runOf (radio)->id;

    //  Esc leaves it watching: a watch originates nothing, and after an Esc is when a dead pack matters.
    CHECK (rig.runOf (radio)->asserted);
    rig.submit ("run.stopAll");
    for (int n = 0; n < 10; ++n)
        rig.tickOnce();
    CHECK (rig.watching (radio));
    CHECK (rig.runOf (radio)->id == first);

    //  A double Esc drops it with everything; the next step puts it back - a new run.
    rig.submit ("run.killAll");
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (radio)->isFinished(); }, 10));
    step (later);
    REQUIRE (rig.tickUntil ([&] { return rig.watching (radio) && rig.runOf (radio)->id != first; }, 40));

    //  Taken off the list by hand: the next step leaves it off.
    rig.submit ("watch.stop", { osc::Value::string (radio) });
    REQUIRE (rig.tickUntil ([&] { return rig.runOf (radio)->isFinished(); }, 10));
    const auto stopped = rig.runOf (radio)->id;
    step (memo);
    for (int n = 0; n < 20; ++n)
        rig.tickOnce();
    CHECK (rig.runOf (radio)->id == stopped);
    CHECK_FALSE (rig.watching (radio));

    //  Asked again by hand, the section watches it again.
    rig.submit ("persistent.assert", { osc::Value::string (rig.listId) });
    REQUIRE (rig.tickUntil ([&] { return rig.watching (radio); }, 40));
    CHECK (rig.sender.sentFor (rig.mountId) == 0);
}

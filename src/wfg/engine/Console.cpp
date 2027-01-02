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

#include <wfg/engine/Console.h>

#include <wfg/engine/Engine.h>
#include <wfg/engine/app/Associate.h>
#include <wfg/engine/app/FolderIcon.h>
#include <wfg/engine/app/MachinePower.h>
#include <wfg/engine/app/OpenShows.h>
#include <wfg/engine/app/Raise.h>
#include <wfg/engine/app/RecentShows.h>
#include <wfg/engine/app/Utf8Arguments.h>
#include <wfg/engine/app/StartupReport.h>
#include <wfg/engine/app/WindowApplication.h>
#include <wfg/engine/document/Bundle.h>
#include <wfg/engine/document/Template.h>
#include <wfg/engine/import/AlsImport.h>
#include <wfg/engine/import/QlabImport.h>
#include <wfg/engine/json/JsonValue.h>
#include <wfg/engine/net/SscV2.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/cue/AutoName.h>
#include <wfg/engine/cue/InsertChain.h>
#include <wfg/engine/cue/DcaTable.h>
#include <wfg/engine/cue/PictureSpec.h>
#include <wfg/engine/cue/LiveEdits.h>
#include <wfg/engine/cue/LiveRows.h>
#include <wfg/engine/cue/CurveCommands.h>
#include <wfg/engine/cue/CurveTable.h>
#include <wfg/engine/cue/LaneCommands.h>
#include <wfg/engine/cue/LaneTable.h>
#include <wfg/engine/cue/CueCommands.h>
#include <wfg/engine/cue/FxRows.h>
#include <wfg/engine/cue/FadeMoveRows.h>
#include <wfg/engine/cue/RunCommands.h>
#include <wfg/engine/cue/TakeCommands.h>
#include <wfg/engine/cue/TextFields.h>
#include <wfg/engine/cue/UndoStep.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/cue/TriggerIndex.h>
#include <wfg/engine/binding/BindingBridge.h>
#include <wfg/engine/pair/Follow.h>
#include <wfg/engine/pair/Hold.h>
#include <wfg/engine/pair/Leadership.h>
#include <wfg/engine/pair/MachineLocal.h>
#include <wfg/engine/pair/PairSettings.h>
#include <wfg/engine/pair/PeerLink.h>
#include <wfg/engine/pair/Position.h>
#include <wfg/engine/pair/Presence.h>
#include <wfg/engine/pair/SavePump.h>
#include <wfg/engine/pair/ShowCheck.h>
#include <wfg/engine/pair/Summary.h>
#include <wfg/engine/process/PatchEditor.h>
#include <wfg/engine/process/ScriptEditing.h>
#include <wfg/engine/process/EditorDesk.h>
#include <wfg/engine/process/PdInstance.h>
#include <wfg/engine/process/ProcessHost.h>
#include <wfg/engine/serial/SerialTable.h>
#include <wfg/engine/serial/TcpLink.h>
#include <wfg/engine/serial/UdpLink.h>
#include <wfg/engine/mqtt/Broker.h>
#include <wfg/engine/mqtt/Packet.h>
#include <wfg/engine/mqtt/Session.h>
#include <wfg/engine/tree/Wires.h>
#include <wfg/engine/tree/MidiEchoes.h>
#include <wfg/engine/surface/DeckBridge.h>
#include <wfg/engine/surface/SurfaceBridge.h>
#include <wfg/engine/surface/SurfaceCommands.h>
#include <wfg/engine/surface/SurfaceProfile.h>
#include <wfg/engine/plugin/Catalogue.h>
#include <wfg/engine/plugin/ChildLaunch.h>
#include <wfg/engine/plugin/KnownList.h>
#include <wfg/engine/plugin/PluginCommands.h>
#include <wfg/engine/plugin/PluginEditorChild.h>
#include <wfg/engine/plugin/PluginHostChild.h>
#include <wfg/engine/plugin/PluginMeasure.h>
#include <wfg/engine/plugin/PluginScan.h>
#include <wfg/engine/plugin/PluginTable.h>
#include <wfg/engine/plugin/ScanJob.h>
#include <wfg/engine/video/Conversion.h>
#include <wfg/engine/video/VideoProbe.h>
#include <wfg/engine/video/FfmpegInstall.h>
#include <wfg/engine/video/InstalledFonts.h>
#include <wfg/engine/video/Movie.h>
#include <wfg/engine/video/ShowFonts.h>
#include <wfg/engine/video/TextRaster.h>
#include <wfg/engine/video/VideoCommands.h>
#include <wfg/engine/video/VideoHost.h>
#include <wfg/engine/video/VideoRenderChild.h>
#include <wfg/engine/surface/SurfaceTable.h>
#include <wfg/engine/midi/MidiService.h>
#include <wfg/engine/mcp/AgentCommands.h>
#include <wfg/engine/mcp/AgentHub.h>
#include <wfg/engine/mcp/AgentServer.h>
#include <wfg/engine/midi/MidiInputs.h>
#include <wfg/engine/midi/MidiPlay.h>
#include <wfg/engine/midi/MidiSender.h>
#include <wfg/engine/midi/MtcInbox.h>
#include <wfg/engine/midi/PortBinder.h>
#include <wfg/engine/command/CommandClass.h>
#include <wfg/engine/command/RescanCommands.h>
#include <wfg/engine/timecode/ClockWatch.h>
#include <wfg/engine/timecode/CodeWatch.h>
#include <wfg/engine/document/DocumentCommands.h>
#include <wfg/engine/document/SectionCommands.h>
#include <wfg/engine/audio/EditRenderer.h>
#include <wfg/engine/cue/PlayedMedia.h>
#include <wfg/engine/cue/RangeEnd.h>
#include <wfg/engine/document/DocumentSession.h>
#include <wfg/engine/document/DocumentWriter.h>
#include <wfg/engine/document/RelaxNg.h>
#include <wfg/engine/surface/SpaceMouse.h>
#include <wfg/engine/surface/StreamDeck.h>
#include <wfg/engine/tree/MountListener.h>
#include <wfg/engine/tree/MountFetcher.h>
#include <wfg/engine/tree/MountProbe.h>
#include <wfg/engine/tree/MountSender.h>
#include <wfg/engine/tree/PresetCommands.h>
#include <wfg/engine/tree/DiscoveryCommands.h>
#include <wfg/engine/tree/PresetScanner.h>
#include <wfg/engine/tree/PresetTable.h>
#include <wfg/engine/tree/RawSender.h>
#include <wfg/engine/tree/OscQueryJson.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/SlotAnalysis.h>
#include <wfg/engine/tree/ParameterTree.h>

#include <wfg/engine/audio/AudioCommands.h>
#include <wfg/engine/rt/RtCheck.h>
#include <wfg/engine/audio/MediaAnalyser.h>
#include <wfg/engine/audio/MediaInfo.h>
#include <wfg/engine/audio/MediaLocator.h>
#include <wfg/engine/audio/HostPlayer.h>
#include <wfg/engine/audio/DeviceLayer.h>
#include <wfg/engine/audio/SettingsPump.h>
#include <wfg/engine/audio/TakePictures.h>
#include <wfg/engine/audio/CardSound.h>
#include <wfg/engine/audio/HostedAudioDriver.h>
#include <wfg/engine/audio/InputCapture.h>
#include <wfg/engine/clock/DummyAudioClock.h>
#include <wfg/engine/clock/ShowHold.h>
#include <wfg/engine/clock/TickThread.h>
#include <wfg/engine/osc/SenderGate.h>
#include <wfg/engine/tree/HeardBox.h>
#include <wfg/engine/monitor/TrafficTap.h>
#include <wfg/engine/osc/UdpEndpoint.h>
#include <wfg/engine/oscquery/EngineNamespace.h>
#include <wfg/engine/oscquery/Discovery.h>
#include <wfg/engine/oscquery/OscQueryServer.h>
#include <wfg/engine/oscquery/RemoteCommands.h>
#include <wfg/engine/oscquery/TimbreRoute.h>
#include <wfg/engine/tree/TreeCommands.h>
#include <wfg/engine/tree/AuthoringCommands.h>
#include <wfg/engine/log/Replay.h>

/*  juce_core and juce_events are named directly even though tracktion_engine.h
    would drag both in: an explicit include survives a Tracktion header
    reshuffle, an implicit one does not.

    TWO NAMING TRAPS, recorded where someone would first reach for either name:
      * tracktion_engine.h:72 does a bare  #undef __TEXT .
      * tracktion_engine_playback.cpp:124-153 #undefs and redefines VERSION
        mid-translation-unit. Never call one of our macros VERSION; ours are
        WFG_-prefixed for exactly this reason.
*/
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <tracktion_engine/tracktion_engine.h>
#include <spatcore/rt/AudioWorkgroupCoordinator.h>

#include <algorithm>
#include <clocale>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <atomic>
#include <future>
#include <memory>
#include <chrono>
#include <thread>
#include <csignal>

#if ! defined (_WIN32)
 #include <unistd.h>         // sysconf, close: a helper's inherited descriptors (A37)
#endif
#include <iostream>
#include <functional>
#include <map>
#include <set>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

/*  Where this machine's engine keeps its files, plugins/known.xml among them -
    defined further down, and asked by the Live import above it (§93). */
juce::File engineCacheFolder();

namespace
{
    //==============================================================================
    /*  WHERE A WINDOW'S ENGINE LOG GOES: the user's Go.dot/logs folder, named
        for the show and the second the session began. A window opened beside
        another passes it as `--log`; since 2026-10-06 the first window keeps
        one too, so a session the operator lived through leaves a record of it
        whoever started it (the author's morning of a clock that stopped and
        went had none). */
    juce::File sessionLogFor (const juce::File& show)
    {
        const auto logs = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                            .getChildFile ("Go.dot").getChildFile ("logs");
        logs.createDirectory();

        const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
        return logs.getChildFile (show.getFileName() + "-" + stamp + ".wfglog");
    }

    //==============================================================================
    /*  THE LENGTHS A LOG'S HEADER RECORDS, read back: `media <name> <bytes>
        <seconds>`, written by `serve` for every file the show references.
        Parsed from the end so a name with spaces in it survives. One parser,
        for the replay and - since Doh! D2 (2026-10-02, namespace draft §24, GM)
        - for the session that wrote them, whose Doh! decisions read the same
        numbers its replay will. */
    std::map<std::string, double> lengthsFromHeader (const std::vector<std::string>& lines)
    {
        std::map<std::string, double> lengths;

        for (const auto& line : lines)
        {
            if (line.rfind ("media ", 0) != 0)
                continue;

            const auto bytesAt = line.rfind (' ', line.rfind (' ') - 1);

            if (bytesAt == std::string::npos || bytesAt <= 6)
                continue;

            const auto name = line.substr (6, bytesAt - 6);
            const auto seconds = wfg::osc::parseDouble (line.substr (line.rfind (' ') + 1));

            if (! name.empty() && seconds.has_value())
                lengths[name] = *seconds;
        }

        return lengths;
    }

    //==============================================================================
    /*  --wfg-locale=<name> is stripped before JUCE's argument parser sees it,
        so every verb accepts it and no verb has to declare it.

        In-process setlocale rather than an environment variable: it is the only
        reading of the locale rule that behaves identically on glibc, the macOS
        libc and the Windows UCRT, and it is the same reading tests/TestMain.cpp
        makes. A locale the platform rejects is a HARD failure, exit 2 - a
        serialisation test that quietly runs under "C" while claiming to run
        under fr_FR is exactly the premiere-night bug the rule exists to prevent.

        The guard is only as strong as the platform underneath it, and the
        Windows UCRT is the lenient one: measured, it ACCEPTS "xx_XX" (parsing it
        as language xx, country XX) and rejects only names it cannot parse at
        all, such as "definitely-not-a-locale". glibc rejects both. That is why
        no test invents a locale name: WFG_LOCALE_FR carries the one spelling
        each platform really has, and it is the only name ever passed here.
    */
    constexpr const char* localeFlag = "--wfg-locale=";

    int applyLocaleAndStrip (int& argc, char** argv)
    {
        const auto flagLength = std::strlen (localeFlag);
        const char* requested = nullptr;
        int out = 0;

        for (int i = 0; i < argc; ++i)
        {
            if (i > 0 && std::strncmp (argv[i], localeFlag, flagLength) == 0)
                requested = argv[i] + flagLength;
            else
                argv[out++] = argv[i];
        }

        argc = out;

        if (requested != nullptr && std::setlocale (LC_ALL, requested) == nullptr)
        {
            std::cerr << "wfg: locale \"" << requested
                      << "\" is not available on this system" << std::endl;
            return 2;
        }

        return 0;
    }

    //==============================================================================
    /*  `wfg --version` - three lines, exit 0.

        Line 3 is the Tracktion Engine LINK PROOF and half the reason this
        command exists. Engine::getVersion() is an out-of-line static, so calling
        it forces the linker to pull that translation unit out of
        wfg_thirdparty. It constructs nothing: a tracktion Engine instance builds
        fifteen subsystems and writes PropertyStorage into the user's
        application-data directory, which has no place in a version string.

        DO NOT assert on the number it returns. At the develop (3.5.0) tag it
        still reports "Tracktion Engine v3.1.0" - measured, not inferred. The
        tests assert the prefix only; see tests/ToolchainTests.cpp.
    */
    void printVersion()
    {
        std::cout << WFG_PRODUCT_NAME " (wfg) " WFG_VERSION "\n"
                  << "juce: "      << juce::SystemStats::getJUCEVersion().toStdString()     << "\n"
                  << "tracktion: " << tracktion::engine::Engine::getVersion().toStdString() << std::endl;
    }

    //==============================================================================
    /*  `wfg selftest` - exit 0, and the LAST line of stdout is exactly
        "selftest: ok". ctest matches on the exit code; the fixed last line is
        there so a human running the binary by hand gets the same answer.
    */
    void runSelftest()
    {
        // Proves the JUCE message thread stands up in a headless process. This
        // opens no X display on Linux: ScopedJuceInitialiser_GUI only reaches
        // MessageManager::getInstance(), which is why the Linux CI job installs
        // no xvfb.
        const juce::ScopedJuceInitialiser_GUI juceInitialiser;

        // Proves tracktion_core's header-only time types compile and are usable
        // in our own translation unit. These are the types the tick clock and
        // Phase 2's transport are built on.
        //
        // The numbers are arbitrary arithmetic. They are NOT a sample rate, a
        // buffer size or a track count: those three are open author decisions
        // and appear nowhere in this build system.
        const auto start  = tracktion::TimePosition::fromSeconds (2.5);
        const auto length = tracktion::TimeDuration::fromSeconds (0.75);
        const auto end    = start + length;

        // And proves the engine itself boots, takes an event, applies it on a
        // tick and records it - the whole Phase 1 skeleton in four lines.
        wfg::Engine engine;
        engine.log().openInMemory ({});
        engine.submit (wfg::origin::cli, "noop");
        const auto tickResult = engine.processTick (0);

        std::cout << "product: "   << WFG_PRODUCT_NAME " " WFG_VERSION                     << "\n"
                  << "juce: "      << juce::SystemStats::getJUCEVersion().toStdString()    << "\n"
                  << "tracktion: " << tracktion::engine::Engine::getVersion().toStdString()<< "\n"
                  << "time: " << start.inSeconds() << " s + " << length.inSeconds()
                  << " s = " << end.inSeconds() << " s\n"
                  << "message thread: up" << "\n"
                  << "commands: " << engine.commands().size() << "\n"
                  << "tick 0: applied " << tickResult.applied
                  << ", rejected " << tickResult.rejected
                  << ", dropped " << tickResult.dropped << "\n";

        std::cout << "selftest: ok" << std::endl;
    }

    //==============================================================================
    /*  `wfg commands` - the named command set, one per line, in registration
        order. This is the same list the OSCQuery namespace publishes under
        /godot/cmd, printed for a human: PRD 4.11 says every action is a named
        command, and a list nobody can read is a promise nobody can check.
    */
    void listCommands()
    {
        /*  THE WHOLE SET, REGISTERED AGAINST AN EMPTY SHOW.

            A bare Engine knows `noop` and nothing else, and this verb printed
            exactly that until Phase 1's close-out - which made PRD 4.11's
            promise the one thing nobody could check, in the verb that exists to
            check it. ctest runs `wfg commands` under both locales for that
            reason, and it was passing on a list of one.

            Registering against an empty document is honest rather than a
            workaround: the registry is construction-time (CommandRegistry has
            no unregister), and WHICH commands exist does not depend on what is
            in the show. Only whether they would succeed does, and this verb
            does not run them.

            document.save is registered against a folder that is deliberately
            not written to. It appears in the list, which is the point, and
            nothing here invokes it. */
        wfg::Engine engine;

        wfg::doc::ShowDocument document;
        wfg::tree::TouchTable touches;
        wfg::tree::MountTable mounts;
        wfg::tree::RawSender answers;   // a processor's answers (namespace draft §56); no socket but serve's
        wfg::cue::RunTable runs;

        /*  What each DCA is trimming by tonight (PRD §3.28): not the show's, so
            beside the run table rather than in the document, and nought again
            every time a show opens. */
        wfg::cue::DcaTable dcas;
        wfg::cue::TakeTable takes;
        takes.setQueueing (false);    // no hook here to place a press

        /*  Runs draw from their own registry rather than the document's.
            A run is not an object in the show - it is what the machine is
            doing - and the identifier it draws is written into the log as
            the argument the caller left out, so a replay re-supplies it
            rather than having to draw the same number again. */
        auto runIds = wfg::doc::IdRegistry::withSystemEntropy();

        wfg::cue::Focus focus;
        /*  The Runner with no Player until something gives it one. That is a
            complete configuration, not a degraded one: `wfg replay` and
            `wfg tree` have no audio side at all and must still create runs,
            advance standby and produce the same log. */
        wfg::cue::Runner runner { document, runs, runIds, focus };
        runner.setDcas (&dcas);
        runner.setTakes (&takes);

        /*  A LANE BEING RECORDED FROM A FADER (namespace draft §20.9): tonight's,
            moved by `lane.*` and read by the Runner's hook and the tree. */
        wfg::cue::LaneTable lanes;
        runner.setLanes (&lanes);
        wfg::cue::CurveTable curveTable;
        runner.setCurves (&curveTable);

        /*  A TEXT CUE'S FIELDS (namespace draft 61, AKM): tonight's values,
            written through their own door and read by the Runner and the tree. */
        wfg::cue::TextFields textFields;
        runner.setTextFields (&textFields);
        wfg::audio::AudioState audioState;
        wfg::surface::SurfaceTable surfaceTable;  // what `surface.aim` writes; nothing reads it here

        const auto nowhere = juce::File::getCurrentWorkingDirectory();

        /*  A session only because `document.save` needs somewhere to stamp a
            revision; nothing here invokes it, so nothing is ever stamped. It is
            declared beside the document because the handler holds it by
            reference, and a reference into a block that had closed would be a
            trap left for the first person who did invoke it. */
        wfg::doc::DocumentSession session { nowhere, document.showRevision() };

        /*  And a writer for the same reason, synchronous and never started:
            there is no clock here to keep a disk away from, and nothing is
            ever handed to it. */
        wfg::doc::DocumentWriter writer;

        wfg::doc::registerDocumentCommands (engine.commands(), document);
        wfg::cue::registerCueCommands (engine.commands(), document, focus);
        wfg::surface::registerSurfaceCommands (engine.commands(), document, surfaceTable);
        wfg::cue::LiveEdits liveEdits;  // what `live.keep` and `live.drop` act on; nothing rides here
        wfg::cue::registerLiveCommands (engine.commands(), document, liveEdits);
        wfg::cue::registerRunCommands (engine.commands(), runs, [&audioState] { wfg::audio::stopOutputTest (audioState); });
        wfg::cue::registerTakeCommands (engine.commands(), takes, runs, document, &runner.runNames());
        wfg::cue::registerGoCommands (engine.commands(), engine, runner, document, focus);
        wfg::cue::registerLaneCommands (engine.commands(), engine, runner, document, lanes);
        wfg::cue::registerCurveCommands (engine.commands(), engine, runner, document, curveTable);
        wfg::video::registerVideoCommands (engine.commands(), nullptr);
        wfg::oscquery::registerRemoteCommands (engine.commands(), nullptr);
        wfg::video::registerConversionCommands (engine.commands(), document, nullptr, &runner.runNames());
        wfg::audio::registerAnalyserCommands (engine.commands(), nullptr);
        wfg::video::registerFontCommands (engine.commands(), nullptr);
        wfg::doc::registerSectionCommands (engine.commands(), document);
        wfg::audio::registerEditRenderCommands (engine.commands(), nullptr, document);
        wfg::video::ffmpeg::registerInstallCommands (engine.commands(), nullptr);
        wfg::process::editor::registerCommands (engine.commands(), document, nullptr, nullptr);
        wfg::process::scriptedit::registerCommands (engine.commands(), document, nullptr);   // as serve has it (audit 2026-12-02, B3)
        wfg::process::registerEditorDesk (engine.commands());
        wfg::registerRescanCommands (engine.commands(), {}, {});
        wfg::mcp::registerAgentCommands (engine.commands(), {}, {});

        /*  The sandbox's two records, with no host to restart: a replay and a
            listing apply them to a table of their own (Phase 9a). */
        wfg::plugin::PluginTable pluginTable;
        {
            wfg::plugin::PluginCommandHooks hooks;
            hooks.knows = wfg::plugin::pluginKnownBy (document);
            hooks.locked = wfg::plugin::showLockedBy (document);
            wfg::plugin::registerPluginCommands (engine.commands(), pluginTable, std::move (hooks));
        }
        wfg::tree::registerTreeCommands (engine.commands(), touches);
        wfg::tree::registerAuthoringCommands (engine.commands(), document, answers);
        wfg::tree::registerMountCommands (engine.commands(), document, mounts, nowhere);
        wfg::tree::registerDescriptionCommands (engine.commands(), document, mounts, nowhere, answers);
        wfg::tree::registerPresetCommands (engine.commands(), document, mounts, nowhere, nullptr);
        wfg::tree::registerDiscoveryCommands (engine.commands(), document, mounts, nowhere);
        wfg::doc::registerBundleCommands (engine.commands(), document, session, writer);
        wfg::audio::registerAudioCommands (engine.commands(), audioState);
        wfg::audio::registerAudioSettingsCommands (engine, document, runner, runs, audioState);

        /*  THE MACHINE'S PAIRING (namespace draft §58, RD.4): listed against a
            machine that is not paired, with no file to write. */
        wfg::pair::Pairing pairing;
        wfg::pair::registerPairCommands (engine.commands(), pairing);

        for (const auto& command : engine.commands().all())
        {
            std::string signature;

            for (const auto& p : command.params)
            {
                signature += ' ';
                signature += p.optional ? '[' : '<';
                signature += p.name;
                signature += ':';
                signature += p.typeTag;

                //  "as many more of these as you have", spelled the way a shell
                //  usage line spells it.
                if (p.variadic)
                    signature += "...";

                signature += p.optional ? ']' : '>';
            }

            std::cout << command.name << signature << "\n    " << command.description << "\n";
        }

        std::cout << std::flush;

        /*  EVERY COMMAND HAS A CLASS FOR AGENTS (namespace draft §159, BNX):
            read, edit, run, operator, machine or engine. A command added
            without one would be refused to an agent and described to it as
            nothing - so the verb that lists them all refuses to finish
            instead, and ctest runs it in both locales. */
        std::string unclassified;

        for (const auto& command : engine.commands().all())
            if (! wfg::commandClassOf (command.name).has_value())
                unclassified += " " + command.name;

        if (! unclassified.empty())
            juce::ConsoleApplication::fail ("commands with no class for agents (command/CommandClass.cpp):"
                                            + unclassified, 1);
    }

    //==============================================================================
    /*  `wfg replay <log>` - read a log, feed it back into a fresh engine, and
        require the engine to write the same log again.

        Exit 0 when it matches, 1 when it diverges (with the first divergences
        named), 2 when the log cannot be read at all - or, since PR 5.5, when it
        records a session that adopted a recovery, whose show is in neither the
        log nor the bundle and so cannot be replayed past that point. The
        distinction matters: "the replay could not run" and "the engine is not
        deterministic" are different failures with different remedies.
    */
    /*  `wfg devices` - what this machine can play through, and what to type.

        EXITS 0 WITH NOTHING TO SAY on a machine with no sound card, which is
        every CI runner, and that is why the verb is testable at all. A device
        list is a fact about the machine; an empty one is a fact too, and making
        it an error would mean the only assertion CI could make about this verb
        is that it fails.

        It is SLOW, deliberately. A device type will list a name without knowing
        anything about its channels or its rates - only the device object knows,
        and creating one means touching the driver. Printing a name and no
        numbers would be printing the half that is easy, and the numbers are the
        half somebody actually needs before they can write --buffer=.
    */
    /*  `wfg midi` - what this machine can listen to and talk to.

        EXITS 0 WITH NOTHING TO SAY on a machine with no MIDI interface, which
        is every CI runner and is why the verb is testable at all. A port list
        is a fact about the machine; an empty one is a fact too, and making it
        an error would mean the only build that could run this test is one with
        hardware plugged into it.

        The names are the ones `--midi-in=` and `--midi-out=` take, so this is
        also the answer to "what do I type". */
    void listMidi()
    {
        const auto inputs = wfg::midi::availableInputs();
        const auto outputs = wfg::midi::availableOutputs();

        if (inputs.empty() && outputs.empty())
        {
            std::cout << "wfg midi: this machine has no MIDI ports" << std::endl;
            return;
        }

        std::cout << "inputs" << (inputs.empty() ? "   (none)" : "") << std::endl;

        for (const auto& name : inputs)
            std::cout << "    " << name << std::endl;

        std::cout << "outputs" << (outputs.empty() ? "   (none)" : "") << std::endl;

        for (const auto& name : outputs)
            std::cout << "    " << name << std::endl;

        std::cout << std::flush;
    }

    void listDevices()
    {
        const auto devices = wfg::audio::availableDevices();

        if (devices.empty())
        {
            std::cout << "wfg devices: this machine has no audio devices" << std::endl;
            return;
        }

        std::string currentType;

        for (const auto& device : devices)
        {
            if (device.type != currentType)
            {
                currentType = device.type;
                std::cout << currentType
                          << (device.isDefaultType ? "   (default)" : "") << std::endl;
            }

            std::cout << "    " << device.name << std::endl;
            std::cout << "        " << device.outputChannels << " out, "
                      << device.inputChannels << " in" << std::endl;

            /*  Both lists are what the DEVICE claims, not what it will grant.
                A driver may decline a rate it advertises, and the only way to
                find out is to open it - which `serve` does, and then reports
                what it actually got. */
            if (! device.sampleRates.empty())
            {
                std::cout << "        rates";

                for (const auto rate : device.sampleRates)
                    std::cout << " " << static_cast<long long> (rate);

                std::cout << std::endl;
            }

            if (! device.bufferSizes.empty())
            {
                std::cout << "        buffers";

                for (const auto size : device.bufferSizes)
                    std::cout << " " << size;

                std::cout << std::endl;
            }
        }
    }

    //==============================================================================
    int runReplay (const juce::ArgumentList& args)
    {
        const auto path = args.arguments.size() > 1 ? args.arguments[1].text : juce::String();

        if (path.isEmpty())
        {
            std::cerr << "wfg replay: give me a log file to replay" << std::endl;
            return 2;
        }

        const auto logFile = wfg::LogFile::read (path.toStdString());

        if (! logFile)
        {
            std::cerr << "wfg replay: cannot read " << path.toStdString() << std::endl;
            return 2;
        }

        if (! logFile->errors.empty())
        {
            std::cerr << "wfg replay: " << path.toStdString() << " has unreadable lines:" << std::endl;

            for (const auto& e : logFile->errors)
                std::cerr << "    " << e << std::endl;

            return 2;
        }

        /*  A SESSION THAT ADOPTED A RECOVERY IS REFUSED, AND SAYS SO (§14.10,
            as the author decided it on 2026-09-11).

            The recovered bytes are in neither the log nor the bundle its header
            hashes, so from the moment a session adopted them it was running a
            show this replay does not have - and replayed anyway, it would build
            a different one and report the difference as divergence, which
            sends somebody hunting for non-determinism in an engine that has
            none. `Bundle::replayBoundary` says where that moment is: before the
            first record for a session started with `--recover`, which its
            header marks, and at the applied `document.recover` for one that
            recovered while it ran.

            EXIT 2, "could not run", and not 1. The three codes are distinct so
            that "the log is unreadable" and "the engine is not deterministic"
            are never mistaken for each other, because they have different
            remedies; this is the first kind - what is missing is an input, and
            the remedy is about the files, never about the engine. A session
            that recovered part-way is replayed up to the record, so a real
            divergence before it is still reported as one, with exit 1, and the
            refusal after it. Refused here, before the bundle is even opened,
            when not one record could be replayed. */
        const auto boundary = wfg::doc::Bundle::replayBoundary (*logFile);

        if (! boundary.refusal.empty() && boundary.replayable == 0)
        {
            std::cerr << "wfg replay: " << boundary.refusal << std::endl;
            return 2;
        }

        /*  THE ENGINE NEEDS THE SAME COMMANDS THE SESSION HAD, or every record
            replays as `unknown-command` and the comparison is meaningless.

            A bare Engine knows `noop` and nothing else. Replaying a real
            session against one produced a tidy, confident report that six
            applied records had become rejections - which is exactly what it
            would look like if the engine had genuinely stopped being
            deterministic, and it was instead the replay tool holding no show.
            The black-box driver is what surfaced it.

            So `--bundle=` is how a session log is replayed: load the show, wire
            the same command set `serve` wires, and re-execute against that. The
            single-argument form still works and is still worth having - the
            committed skeleton fixture is a log of `noop`s, and it tests the
            log format rather than the document.

            The bundle is opened READ-ONLY as far as the disk is concerned:
            document.save is registered against a folder the caller names with
            --out, or refused. A replay that silently overwrote the show it was
            handed would destroy the evidence it was asked to check. */
        wfg::Engine engine;

        wfg::doc::ShowDocument document;
        wfg::tree::TouchTable touches;
        wfg::tree::MountTable mounts;
        wfg::tree::RawSender answers;   // a processor's answers (namespace draft §56); no socket but serve's
        wfg::cue::RunTable runs;

        /*  What each DCA is trimming by tonight (PRD §3.28): not the show's, so
            beside the run table rather than in the document, and nought again
            every time a show opens. */
        wfg::cue::DcaTable dcas;
        wfg::cue::TakeTable takes;
        takes.setQueueing (false);    // no hook here to place a press

        /*  Runs draw from their own registry rather than the document's.
            A run is not an object in the show - it is what the machine is
            doing - and the identifier it draws is written into the log as
            the argument the caller left out, so a replay re-supplies it
            rather than having to draw the same number again. */
        auto runIds = wfg::doc::IdRegistry::withSystemEntropy();

        wfg::cue::Focus focus;
        /*  The Runner with no Player until something gives it one. That is a
            complete configuration, not a degraded one: `wfg replay` and
            `wfg tree` have no audio side at all and must still create runs,
            advance standby and produce the same log. */
        wfg::cue::Runner runner { document, runs, runIds, focus };
        runner.setDcas (&dcas);
        runner.setTakes (&takes);

        /*  A LANE BEING RECORDED FROM A FADER (namespace draft §20.9): tonight's,
            moved by `lane.*` and read by the Runner's hook and the tree. */
        wfg::cue::LaneTable lanes;
        runner.setLanes (&lanes);
        wfg::cue::CurveTable curveTable;
        runner.setCurves (&curveTable);

        /*  A TEXT CUE'S FIELDS (namespace draft 61, AKM): tonight's values,
            written through their own door and read by the Runner and the tree. */
        wfg::cue::TextFields textFields;
        runner.setTextFields (&textFields);
        wfg::audio::AudioState audioState;
        wfg::surface::SurfaceTable surfaceTable;  // what `surface.aim` writes; nothing reads it here

        /*  WHAT A LOCKED SHOW RODE LIVE (2026-09-25), replayed through the same
            doors the session wrote it through, so the runs arm with what was
            heard and a `live.keep` keeps what was kept. */
        wfg::cue::LiveEdits liveEdits;
        runner.setLiveEdits (&liveEdits);
        runner.setLiveEditsForSeat (&liveEdits);

        /*  REGISTERED WHETHER OR NOT A BUNDLE WAS GIVEN, unlike everything
            below. `audio.editBuilt` needs no document - it is the machine
            reporting the shape of a graph - and a log carrying one must replay
            as applied on a machine with no sound card and no show, which is
            exactly the guarantee the event exists to provide. */
        wfg::audio::registerAudioCommands (engine.commands(), audioState);
        wfg::audio::registerAudioSettingsCommands (engine, document, runner, runs, audioState);

        /*  THE MACHINE'S PAIRING (namespace draft §58, RD.4), applied to a
            pairing of the replay's own and never written: a replay reproduces
            what the session's records did, and `pairing.xml` belongs to the
            machine that wrote it - its `pair.saved` is in the log as heard. */
        wfg::pair::Pairing replayedPairing;
        wfg::pair::registerPairCommands (engine.commands(), replayedPairing);

        /*  AND A FOLLOW THAT BEGAN FORGETS THE STEPS BEFORE IT (RD.10, AFY), at
            the record where the session forgot them, so an `undo` after it is
            refused here as it was there. */
        replayedPairing.followBegins = [&document] { document.clearHistory(); };

        /*  The run lifecycle, unconditionally and for the same reason. Only
            `audio.arm` reads the document, and it answers unknown-id against an
            empty one - which is the right answer. Everything else is the
            machine reporting what happened to a run, and a log of a performance
            has to replay on a laptop with no show open. */
        wfg::cue::registerRunCommands (engine.commands(), runs, [&audioState] { wfg::audio::stopOutputTest (audioState); });
        wfg::cue::registerTakeCommands (engine.commands(), takes, runs, document, &runner.runNames());
        wfg::cue::registerGoCommands (engine.commands(), engine, runner, document, focus);
        wfg::cue::registerLaneCommands (engine.commands(), engine, runner, document, lanes);
        wfg::cue::registerCurveCommands (engine.commands(), engine, runner, document, curveTable);
        wfg::video::registerVideoCommands (engine.commands(), nullptr);
        wfg::oscquery::registerRemoteCommands (engine.commands(), nullptr);
        wfg::video::registerConversionCommands (engine.commands(), document, nullptr, &runner.runNames());
        wfg::audio::registerAnalyserCommands (engine.commands(), nullptr);
        wfg::video::registerFontCommands (engine.commands(), nullptr);
        wfg::doc::registerSectionCommands (engine.commands(), document);
        wfg::audio::registerEditRenderCommands (engine.commands(), nullptr, document);
        wfg::video::ffmpeg::registerInstallCommands (engine.commands(), nullptr);
        wfg::process::editor::registerCommands (engine.commands(), document, nullptr, nullptr);
        wfg::process::scriptedit::registerCommands (engine.commands(), document, nullptr);   // as serve has it (audit 2026-12-02, B3)
        wfg::process::registerEditorDesk (engine.commands());
        wfg::registerRescanCommands (engine.commands(), {}, {});
        wfg::mcp::registerAgentCommands (engine.commands(), {}, {});

        /*  The sandbox's two records, with no host to restart: a replay and a
            listing apply them to a table of their own (Phase 9a). */
        wfg::plugin::PluginTable pluginTable;
        {
            wfg::plugin::PluginCommandHooks hooks;
            hooks.knows = wfg::plugin::pluginKnownBy (document);
            hooks.locked = wfg::plugin::showLockedBy (document);
            wfg::plugin::registerPluginCommands (engine.commands(), pluginTable, std::move (hooks));
        }

        /*  The mounts, and deliberately no sender. A network cue replayed
            reaches the same tree it reached live and puts nothing on any wire -
            see the note in the bundle branch below. */
        runner.setMounts (&mounts, nullptr);

        /*  HOW LONG EVERY MEDIA FILE WAS, TAKEN FROM THE LOG ITSELF.

            A jump is one record whose handler SOLVES: `list.loadToTime` asks
            what the show would be at a position and builds the run tree from
            the answer, and that answer depends on how long each cue's material
            lasts. A replay with no lengths therefore solves a different show
            and creates a different set of runs - which is precisely what the
            Phase 4 driver caught, with five identifiers in the record and three
            created on the way back.

            FROM THE LOG AND NOT FROM THE FOLDER, and the difference is the
            whole point of the `# media` lines PR 4.1 started writing. The
            bundle's media may have been replaced, re-rendered or lost since the
            session; the log says how long they were THAT NIGHT, which is the
            only thing a replay is entitled to believe. A bundle-side read would
            reproduce today's files rather than yesterday's performance.

            Filled below, once the log is parsed. Declared here so it outlives
            the Runner that borrows it. */
        std::map<std::string, double> durations;
        runner.setMediaDurations (&durations);

        /*  WHERE A REPLAYED `document.save` WRITES, and the revision it stamps.

            Declared HERE, in the verb's own scope, and not beside the `--out`
            that fills it in below: the save handler holds it by reference, and
            the replay that invokes that handler runs after the bundle block
            has closed. Declared inside it, every replayed save would stamp a
            session that no longer existed.

            Nothing in a replay reads the stamp - there is no after-tick and no
            published `dirty` - so an empty folder and a nought are what it
            holds until `--out` gives it a folder. */
        wfg::doc::DocumentSession replayed;

        /*  AND THE WRITER, BESIDE IT AND FOR THE SAME REASON - SYNCHRONOUS, AND
            NEVER STARTED (§14.14). A replay has no GO path to keep a disk away
            from, and a thread here would only add nondeterminism: a replayed
            `document.revert` would then have to drain it to read what a
            replayed save wrote, and a replay is exactly where the order of
            events must not depend on a scheduler. Synchronous, every write
            happens inside the handler that asked, in record order. The records
            are identical either way, because the `A` of a save means "taken
            and handed over" whether or not anything was waiting on the other
            side. */
        wfg::doc::DocumentWriter writer;

        /*  AND THE BUNDLE ITSELF, HERE AND FOR THE SAME REASON (2026-10-10):
            `mount.load` and `mount.described` hold it by reference and run in
            the replay below, after the bundle block has closed. Declared inside
            it, the first replayed `mount.described` read a destroyed File, and
            the replay reproduced every record and then would not exit. */
        juce::File bundle;

        const auto bundlePath = args.containsOption ("--bundle")
                                  ? args.getValueForOption ("--bundle")
                                  : juce::String();

        if (bundlePath.isNotEmpty())
        {
            bundle = juce::File::getCurrentWorkingDirectory().getChildFile (bundlePath);

            if (! bundle.isDirectory())
            {
                std::cerr << "wfg replay: not a bundle folder: "
                          << bundle.getFullPathName() << std::endl;
                return 2;
            }

            const auto opened = wfg::doc::Bundle::open (bundle, document);

            if (! opened.ok)
            {
                std::cerr << "wfg replay: cannot load " << bundle.getFullPathName()
                          << std::endl;

                for (const auto& problem : opened.problems)
                    std::cerr << "    " << problem << std::endl;

                return 2;
            }

            /*  A WRITE TO A MOUNTED NODE, REPLAYED, AND ON NO ACCOUNT SENT.

                The write has to happen: a session where somebody moved a
                console fader must reach the same tree it reached live, and
                without this the record replays as `bad-address` and a perfectly
                good log looks like a divergence.

                The datagram must NOT happen, and that is the more important
                half. `wfg replay` is what somebody runs at three in the morning
                to find out why a cue misfired, on a laptop that may well be on
                the show network. A replay that also sent would move the rig. So
                there is no sender here, and the absence is the feature. */
            wfg::doc::registerDocumentCommands (
                engine.commands(), document,
                [&mounts] (const std::string& address, const wfg::osc::Values& values)
                {
                    const auto written = mounts.write (address, values);

                    if (! written.ok)
                        return wfg::Outcome::rejected (written.reason);

                    std::vector<wfg::osc::Value> applied { wfg::osc::Value::string (address) };
                    applied.insert (applied.end(), written.values.begin(), written.values.end());
                    return wfg::Outcome::ok (std::move (applied));
                },
                /*  AND A RIDE ON A LIVE ROW, replayed through the same door the
                    session wrote it through - a fader's trim or a DCA's - so the
                    record applies as it did rather than being refused by a
                    document that cannot hold it. */
                wfg::cue::eitherOf (wfg::cue::textFieldWriteFor (textFields),
                                    wfg::cue::eitherOf (wfg::cue::liveWriteFor (runs, dcas, document, &takes, &lanes),
                                    wfg::cue::eitherOf (wfg::cue::liveEditFor (liveEdits, document),
                                                        wfg::cue::eitherOf (wfg::cue::fxWriteFor (document, nullptr, &liveEdits),
                                                                            wfg::cue::fadeMoveWriteFor (document, nullptr))))),
                wfg::cue::liveSendFor (liveEdits, document),
                /*  AND A SET OF VALUES PUT BACK WHOLE when one is refused
                    (`node.setMany`, namespace draft §30.11), as `serve` has it. */
                wfg::cue::liveSideFor (liveEdits));

            wfg::cue::registerCueCommands (engine.commands(), document, focus, &liveEdits);
            wfg::cue::letGoOfLeftLoads (engine.commands(), runner);
            wfg::surface::registerSurfaceCommands (engine.commands(), document, surfaceTable);
            wfg::cue::registerLiveCommands (engine.commands(), document, liveEdits);
            wfg::tree::registerTreeCommands (engine.commands(), touches);
            wfg::tree::registerAuthoringCommands (engine.commands(), document, answers);
            wfg::tree::registerMountCommands (engine.commands(), document, mounts, bundle);
            wfg::tree::registerDescriptionCommands (engine.commands(), document, mounts, bundle, answers);
            wfg::tree::registerPresetCommands (engine.commands(), document, mounts, bundle, nullptr);
            wfg::tree::registerDiscoveryCommands (engine.commands(), document, mounts, bundle);

            /*  AND THE TRANSACTION HOOK, which `serve` also installs and which
                a replay is the reason to be careful about.

                Inside the bundle block, beside the commands it belongs to: a
                replay with no --bundle registers no document commands at all,
                so there is no `undo` to reproduce and no document being edited
                to transact on. Forgetting it altogether is the bug that takes a
                week to find, because every existing fixture replays perfectly
                without it - what a replay compares is records, and coalescing
                shows up in the records of nothing anybody has recorded yet. */
            /*  THE RULE IS ONE FUNCTION, the serve's (cue::beginUndoStep): a
                ride opens nothing, what is this machine's opens nothing
                (RD.3), the engine's own record opens a step only when it
                writes the show (RD.6), everything else is a transaction. */
            engine.setBeforeApply ([&document, &liveEdits, &touches] (const wfg::Command& appliedCommand,
                                                const wfg::Event& submitted,
                                                const std::vector<wfg::osc::Value>& coerced,
                                                std::int64_t tickIndex)
                                   {
                                       wfg::cue::beginUndoStep (document, &liveEdits, appliedCommand,
                                                                submitted, coerced, tickIndex, &touches);
                                   });

            //  And its other end: an agent's step is whole when its command is (§159, BNY).
            engine.setAfterApply ([&document] { document.endCommand(); });

            /*  Saving goes to --out, never to the bundle that was handed in.
                Absent, document.save is not registered at all and replays as a
                rejection - which is loud, and better than a replay that wrote
                over the show it was checking.

                SINCE PR 5.5 THE SAME CALL REGISTERS EVERY COMMAND THAT KNOWS
                WHERE A BUNDLE IS: `document.autosave`, whose replay writes
                `<out>/recovery/` as a side effect of reproducing the session -
                a fact about the destination and not a fault (§14.8) - and
                `document.recover`, `.discardRecovery`, `.revert` and `.saveAs`.
                So a log from any session since then needs both flags, and every
                driver that replays one passes them by name.

                `--out` STANDS IN FOR THE FOLDER THE SESSION OPENED, so it starts
                out holding what that folder held: the bundle as loaded, written
                by `save`, which is byte-identical to the files it read. Without
                that, a replayed `document.revert` that came before the session's
                first save would find an empty folder where the live one found a
                show, answer `bad-address`, and turn a good log into a
                divergence. And a `document.saveAs` lands inside `--out` rather
                than at the path it names, because that path is somebody's
                archive on the machine that recorded the log and a replay must
                never write outside the folder it was given. */
            const auto outPath = args.containsOption ("--out")
                                   ? args.getValueForOption ("--out")
                                   : juce::String();

            if (outPath.isNotEmpty())
            {
                const juce::File out {
                    juce::File::getCurrentWorkingDirectory().getChildFile (outPath) };

                if (const auto seeded = wfg::doc::Bundle::save (out, document); ! seeded.ok)
                {
                    std::cerr << "wfg replay: cannot write --out at "
                              << out.getFullPathName() << std::endl;

                    for (const auto& problem : seeded.problems)
                        std::cerr << "    " << problem << std::endl;

                    return 2;
                }

                replayed.folder = out;
                replayed.savedRevision = document.showRevision();
                replayed.savedShow = wfg::doc::Bundle::snapshotOf (document).show;
                wfg::doc::registerBundleCommands (engine.commands(), document, replayed, writer, out);
            }

            for (const auto& problem :
                   wfg::tree::loadAllMountsFromBundle (document, mounts, bundle))
                std::cerr << "    " << problem << std::endl;
        }

        /*  AND THE LENGTHS THE SESSION SAW, off its own header lines.

            `media <name> <bytes> <seconds>`, written by `serve` for every file
            the show references. Parsed from the end so a name with spaces in it
            survives, and taken as authoritative: a file replaced since the
            session is not the file the session played, and the solver is
            entitled to the night's own numbers. A log with no `media` lines -
            every one written before PR 4.1 - leaves the table empty, which is
            the behaviour every such log already replayed with. */
        for (const auto& [name, seconds] : lengthsFromHeader (logFile->headerLines))
            durations[name] = seconds;

        /*  UP TO A RECOVERY AND NO FURTHER: the records before it ran against
            the bundle the header names, and are held to reproducing exactly
            like any others. */
        const auto* toReplay = &*logFile;
        wfg::LogFile beforeTheRecovery;

        if (! boundary.refusal.empty())
        {
            beforeTheRecovery = *logFile;
            beforeTheRecovery.records.resize (boundary.replayable);
            toReplay = &beforeTheRecovery;
        }

        const auto result = wfg::replay (engine, *toReplay);

        /*  WHAT THE WRITER COULD NOT PUT IN --out, said and not counted. The
            records reproduced - a save's `A` means "handed to the writer", and
            it was - so this changes no exit code; but a replay whose `--out` is
            short of a file somebody is about to compare against should not be
            quiet about it. The session this replays reported the same kind of
            failure at /godot/document/writeError, and this is where the replay
            reports its own. */
        for (const auto& problem : wfg::doc::settle (replayed, writer))
            std::cerr << "wfg replay: a write into --out did not land - " << problem << std::endl;

        if (! result.ok)
        {
            std::cerr << "wfg replay: FAILED - the replay did not reproduce the log" << std::endl;

            for (const auto& m : result.mismatches)
                std::cerr << "    " << m << std::endl;

            if (! boundary.refusal.empty())
                std::cerr << "wfg replay: and it could not have gone further: "
                          << boundary.refusal << std::endl;

            return 1;
        }

        if (! boundary.refusal.empty())
        {
            std::cout << "replay: " << result.recordsReplayed
                      << " record(s) reproduced exactly, and the rest cannot be" << std::endl;
            std::cerr << "wfg replay: " << boundary.refusal << std::endl;
            return 2;
        }

        std::cout << "replay: ok - " << result.recordsReplayed
                  << " record(s) reproduced exactly" << std::endl;
        return 0;
    }

    //==============================================================================
    /*  `wfg canon <file>` - read a show document, write it back canonically.

        The point is that canonical form is REACHABLE by hand. Someone editing a
        show file in a text editor, or generating one from a spreadsheet, can run
        this and get the spelling the engine would have produced - so a later
        diff shows what they changed rather than how they typed it.

        It also refuses. An unknown attribute, a number out of range, a duplicate
        identifier: each is reported with the element it is in, and nothing is
        written. A file that half-canonicalises would be worse than one that did
        not, because the parts that failed would look like the parts that worked.

        --in-place rewrites the file; without it the result goes to stdout, which
        is what makes `wfg canon a.xml | diff - a.xml` a one-line check.
    */
    int runCanon (const juce::ArgumentList& args)
    {
        const auto path = args.arguments.size() > 1 ? args.arguments[1].text : juce::String();

        if (path.isEmpty())
        {
            std::cerr << "wfg canon: give me a show document to canonicalise" << std::endl;
            return 2;
        }

        const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (path) };

        if (! file.existsAsFile())
        {
            std::cerr << "wfg canon: cannot read " << file.getFullPathName().toStdString() << std::endl;
            return 2;
        }

        wfg::doc::ReadResult result;
        const auto canonical = wfg::doc::CanonicalXml::canonicalise (
            file.loadFileAsString().toStdString(), result);

        if (! result.ok)
        {
            std::cerr << "wfg canon: " << file.getFileName().toStdString()
                      << " is not a valid show document:" << std::endl;

            for (const auto& problem : result.problems)
                std::cerr << "    " << problem << std::endl;

            return 1;
        }

        if (args.containsOption ("--in-place"))
        {
            /*  Written as raw bytes, not with juce::File::replaceWithText: that
                would translate newlines on Windows and the canonical form says
                "
" everywhere. A show file that differs between platforms is
                not canonical. */
            juce::FileOutputStream stream { file };

            if (! stream.openedOk())
            {
                std::cerr << "wfg canon: cannot write " << file.getFullPathName().toStdString() << std::endl;
                return 2;
            }

            stream.setPosition (0);
            stream.truncate();
            stream.write (canonical.data(), canonical.size());
            return 0;
        }

        std::cout << canonical << std::flush;
        return 0;
    }

    //==============================================================================
    /*  Where two files that must match stop matching.

        "They differ" is not a useful thing to tell someone at the end of a CI
        log. The line number and the two spellings of that line usually make the
        cause obvious - a description edited in the CSV, a row moved, a range
        widened - without anybody having to run a diff locally to find out. */
    void reportFirstDifference (const std::string& committed, const std::string& generated)
    {
        const auto split = [] (const std::string& text)
        {
            std::vector<std::string> out;
            std::string current;

            for (const char c : text)
            {
                if (c == '\n')
                {
                    out.push_back (current);
                    current.clear();
                }
                else
                {
                    current += c;
                }
            }

            if (! current.empty())
                out.push_back (current);

            return out;
        };

        const auto left = split (committed);
        const auto right = split (generated);

        for (std::size_t i = 0; i < std::max (left.size(), right.size()); ++i)
        {
            const auto a = i < left.size()  ? left[i]  : std::string ("(end of file)");
            const auto b = i < right.size() ? right[i] : std::string ("(end of file)");

            if (a != b)
            {
                std::cerr << "    first difference at line " << (i + 1) << ':' << std::endl
                          << "      committed: " << a << std::endl
                          << "      generated: " << b << std::endl;
                return;
            }
        }
    }

    /*  `wfg schema [--out=<file>] [--check=<file>]`

        Bare, it writes the bundle's RELAX NG grammar to stdout, for reading.
        With --out it writes that grammar to a file, which is how
        docs/schema/show.rng is produced. With --check it compares a committed
        file against what the parameter table generates NOW and fails if the two
        have drifted apart.

        The gate is the reason the verb exists. A grammar generated at build
        time would always agree with the code and would prove nothing; a
        committed one is a promise to everybody outside this repository about
        what a show file may contain, and this is what keeps that promise
        checkable.
    */
    /*  WHERE THE DEVICE PRESETS ARE (namespace draft §57, AFN): the folder an
        option names, else `presets/devices` beside the binary - where the build
        and the installer put it, as they put `pd` - else the bundle's Resources
        on macOS. The last is answered even when it is not there, so that what
        was looked for can be said. */
    juce::File presetsFolder (const juce::ArgumentList& args, const juce::String& option)
    {
        if (args.containsOption (option))
            return juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption (option));

        const auto program = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();

        for (const auto& folder : { program.getChildFile ("presets").getChildFile ("devices"),
                                    program.getSiblingFile ("Resources").getChildFile ("presets").getChildFile ("devices") })
            if (folder.isDirectory())
                return folder;

        return program.getChildFile ("presets").getChildFile ("devices");
    }

    /*  WHERE YOUR PRESETS ARE (namespace draft §76, ART): the folder an option
        names, else `Documents/Go.dot/Device presets` - a folder a person can
        see, open and share, which nothing creates until the first preset is
        saved there. A driver names its own (ASB): the developer's presets are
        no test's business. */
    juce::File userPresetsFolder (const juce::ArgumentList& args)
    {
        if (args.containsOption ("--user-presets"))
            return juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--user-presets"));

        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                 .getChildFile ("Go.dot").getChildFile ("Device presets");
    }

    /*  `wfg presets [--check] [--folder=<dir>] [--user-presets=<dir>]`: one line
        per installed preset - its slug, the device, the transport and wire, the
        port, how many nodes, its roots, whose it is (§76: `shipped`, or `yours`
        with the shipped version it hides), and what is wrong with it when
        something is. With --check, exit 1 when any cannot be used: the ctest
        gate over the source tree, which reads your folder only when it is
        named (ASB) - a broken file of the developer's is not the tree's fault. */
    int runPresets (const juce::ArgumentList& args)
    {
        const auto folder = presetsFolder (args, "--folder");
        const auto check = args.containsOption ("--check");
        const auto yours = check && ! args.containsOption ("--user-presets")
                             ? std::string {}
                             : userPresetsFolder (args).getFullPathName().toStdString();
        wfg::tree::PresetTable presets;

        //  The gate reads every file whole; a listing reads the heads, as serve does (DP.11).
        if (check)
            presets.scan (folder.getFullPathName().toStdString(), yours);
        else
            presets.scanQuickly (folder.getFullPathName().toStdString(), yours);

        if (presets.all().empty())
        {
            std::cerr << "wfg presets: nothing under " << folder.getFullPathName().toStdString() << std::endl;
            return 1;
        }

        int problems = 0;

        for (const auto& preset : presets.all())
        {
            std::cout << preset.slug << '\t' << preset.vendor << ' ' << preset.model
                      << '\t' << preset.transport << '/' << preset.wire
                      << (preset.transport == "tcp" && preset.wire == "osc" ? "/" + preset.framing : std::string {})
                      << '\t' << preset.port << '\t' << preset.nodeCount << " nodes"
                      << '\t' << preset.rootRow()
                      << '\t' << preset.origin
                      << (preset.shadows > 0 ? " (in place of version " + std::to_string (preset.shadows) + ")"
                                             : std::string {});

            if (! preset.usable())
            {
                std::cout << '\t' << preset.problem;
                ++problems;
            }

            std::cout << '\n';
        }

        if (args.containsOption ("--check") && problems > 0)
        {
            std::cerr << "wfg presets: " << problems << " of " << presets.all().size() << " cannot be used" << std::endl;
            return 1;
        }

        return 0;
    }

    int runSchema (const juce::ArgumentList& args)
    {
        const auto generated = wfg::doc::RelaxNg::generate();

        /*  --out rather than a shell redirect, and the reason is Windows.
            stdout is a TEXT stream there, so `wfg schema > show.rng` turns every
            LF into CRLF and produces a file that --check then rejects on the
            machine that just wrote it. Writing the bytes ourselves is the same
            fix `canon --in-place` makes, for the same reason. */
        if (args.containsOption ("--out"))
        {
            const auto outPath = args.getValueForOption ("--out");

            if (outPath.isEmpty())
            {
                std::cerr << "wfg schema: --out=<file> needs a file to write" << std::endl;
                return 2;
            }

            const juce::File out { juce::File::getCurrentWorkingDirectory().getChildFile (outPath) };

            if (const auto created = out.getParentDirectory().createDirectory(); created.failed())
            {
                std::cerr << "wfg schema: cannot create "
                          << out.getParentDirectory().getFullPathName().toStdString() << std::endl;
                return 2;
            }

            juce::FileOutputStream stream { out };

            if (! stream.openedOk())
            {
                std::cerr << "wfg schema: cannot write " << out.getFullPathName().toStdString()
                          << std::endl;
                return 2;
            }

            stream.setPosition (0);
            stream.truncate();
            stream.write (generated.data(), generated.size());
            return 0;
        }

        if (! args.containsOption ("--check"))
        {
            std::cout << generated << std::flush;
            return 0;
        }

        const auto path = args.getValueForOption ("--check");

        if (path.isEmpty())
        {
            std::cerr << "wfg schema: --check=<file> needs the file to compare against" << std::endl;
            return 2;
        }

        const juce::File file { juce::File::getCurrentWorkingDirectory().getChildFile (path) };

        /*  Raw bytes, not loadFileAsString: this is a byte comparison, and a
            reader that normalised line endings would report a match between a
            CRLF file and an LF one. The whole point is that they are the same
            bytes on all three platforms. */
        juce::MemoryBlock raw;

        if (! file.existsAsFile() || ! file.loadFileAsData (raw))
        {
            std::cerr << "wfg schema: cannot read " << file.getFullPathName().toStdString()
                      << std::endl;
            return 2;
        }

        const std::string committed { static_cast<const char*> (raw.getData()), raw.getSize() };

        if (committed == generated)
            return 0;

        std::cerr << "wfg schema: " << file.getFileName().toStdString()
                  << " is not what the parameter table generates." << std::endl;

        reportFirstDifference (committed, generated);

        std::cerr << "    the table is the source; regenerate with:  wfg schema --out="
                  << file.getFileName().toStdString() << std::endl;

        return 1;
    }

    /*  `wfg tree <bundle-or-file> [--address=<addr>]`

        The parameter tree as OSCQuery JSON, without a server in the way.

        The same reasoning as `wfg canon` and `wfg schema`: the thing the engine
        will put on a socket in PR 1.9 is worth being able to look at now, from
        a shell, with no client to install and no port to guess. It is also what
        makes the namespace reviewable - a diff of this output between two
        commits says exactly what a client would see change.

        --address narrows it to a subtree, which is the difference between
        reading one cue and reading four thousand lines.
    */
    int runTree (const juce::ArgumentList& args)
    {
        const auto path = args.arguments.size() > 1 ? args.arguments[1].text : juce::String();

        if (path.isEmpty())
        {
            std::cerr << "wfg tree: give me a bundle folder or a show document" << std::endl;
            return 2;
        }

        const juce::File target { juce::File::getCurrentWorkingDirectory().getChildFile (path) };

        wfg::doc::ShowDocument document;
        wfg::doc::ReadResult result;

        if (target.isDirectory())
            result = wfg::doc::Bundle::open (target, document);
        else if (target.existsAsFile())
            result = wfg::doc::CanonicalXml::read (target.loadFileAsString().toStdString(), document);
        else
        {
            std::cerr << "wfg tree: cannot read " << target.getFullPathName().toStdString()
                      << std::endl;
            return 2;
        }

        if (! result.ok)
        {
            std::cerr << "wfg tree: " << target.getFileName().toStdString()
                      << " could not be loaded:" << std::endl;

            for (const auto& problem : result.problems)
                std::cerr << "    " << problem << std::endl;

            return 1;
        }

        /*  THE SHOW HALF AS IT WAS READ, taken the instant the load succeeded,
            which is when `serve` stamps its session. This verb registers no
            `document.save` and applies nothing, so it has no session to keep -
            but it does publish `/godot/document/dirty`, and a published value
            is a claim. Made by the same comparison `serve` makes rather than
            left at the struct's `false`, so that if anything between here and
            the publish ever did write the show, the dump would say so instead
            of repeating what every client was told for four phases. */
        const auto loadedShowRevision = document.showRevision();

        /*  Wired exactly as `serve` will wire it, so what this prints is what a
            client would get rather than an approximation of it. */
        wfg::Engine engine;
        wfg::tree::TouchTable touches;
        wfg::tree::MountTable mounts;
        wfg::tree::RawSender answers;   // a processor's answers (namespace draft §56); no socket but serve's
        wfg::cue::RunTable runs;

        /*  What each DCA is trimming by tonight (PRD §3.28): not the show's, so
            beside the run table rather than in the document, and nought again
            every time a show opens. */
        wfg::cue::DcaTable dcas;
        wfg::cue::TakeTable takes;
        takes.setQueueing (false);    // no hook here to place a press

        /*  Runs draw from their own registry rather than the document's.
            A run is not an object in the show - it is what the machine is
            doing - and the identifier it draws is written into the log as
            the argument the caller left out, so a replay re-supplies it
            rather than having to draw the same number again. */
        auto runIds = wfg::doc::IdRegistry::withSystemEntropy();

        wfg::cue::Focus focus;
        /*  The Runner with no Player until something gives it one. That is a
            complete configuration, not a degraded one: `wfg replay` and
            `wfg tree` have no audio side at all and must still create runs,
            advance standby and produce the same log. */
        wfg::cue::Runner runner { document, runs, runIds, focus };
        runner.setDcas (&dcas);
        runner.setTakes (&takes);

        /*  A LANE BEING RECORDED FROM A FADER (namespace draft §20.9): tonight's,
            moved by `lane.*` and read by the Runner's hook and the tree. */
        wfg::cue::LaneTable lanes;
        runner.setLanes (&lanes);
        wfg::cue::CurveTable curveTable;
        runner.setCurves (&curveTable);

        /*  A TEXT CUE'S FIELDS (namespace draft 61, AKM): tonight's values,
            written through their own door and read by the Runner and the tree. */
        wfg::cue::TextFields textFields;
        runner.setTextFields (&textFields);
        wfg::audio::AudioState audioState;
        wfg::surface::SurfaceTable surfaceTable;  // what `surface.aim` writes; nothing reads it here

        wfg::doc::registerDocumentCommands (engine.commands(), document);
        wfg::cue::registerCueCommands (engine.commands(), document, focus);
        wfg::surface::registerSurfaceCommands (engine.commands(), document, surfaceTable);
        wfg::cue::LiveEdits liveEdits;  // what `live.keep` and `live.drop` act on; nothing rides here
        wfg::cue::registerLiveCommands (engine.commands(), document, liveEdits);
        wfg::cue::registerRunCommands (engine.commands(), runs, [&audioState] { wfg::audio::stopOutputTest (audioState); });
        wfg::cue::registerTakeCommands (engine.commands(), takes, runs, document, &runner.runNames());
        wfg::cue::registerGoCommands (engine.commands(), engine, runner, document, focus);
        wfg::cue::registerLaneCommands (engine.commands(), engine, runner, document, lanes);
        wfg::cue::registerCurveCommands (engine.commands(), engine, runner, document, curveTable);
        wfg::video::registerVideoCommands (engine.commands(), nullptr);
        wfg::oscquery::registerRemoteCommands (engine.commands(), nullptr);
        wfg::video::registerConversionCommands (engine.commands(), document, nullptr, &runner.runNames());
        wfg::audio::registerAnalyserCommands (engine.commands(), nullptr);
        wfg::video::registerFontCommands (engine.commands(), nullptr);
        wfg::doc::registerSectionCommands (engine.commands(), document);
        wfg::audio::registerEditRenderCommands (engine.commands(), nullptr, document);
        wfg::video::ffmpeg::registerInstallCommands (engine.commands(), nullptr);
        wfg::process::editor::registerCommands (engine.commands(), document, nullptr, nullptr);
        wfg::process::scriptedit::registerCommands (engine.commands(), document, nullptr);   // as serve has it (audit 2026-12-02, B3)
        wfg::process::registerEditorDesk (engine.commands());
        wfg::registerRescanCommands (engine.commands(), {}, {});
        wfg::mcp::registerAgentCommands (engine.commands(), {}, {});

        /*  The sandbox's two records, with no host to restart: a replay and a
            listing apply them to a table of their own (Phase 9a). */
        wfg::plugin::PluginTable pluginTable;
        {
            wfg::plugin::PluginCommandHooks hooks;
            hooks.knows = wfg::plugin::pluginKnownBy (document);
            hooks.locked = wfg::plugin::showLockedBy (document);
            wfg::plugin::registerPluginCommands (engine.commands(), pluginTable, std::move (hooks));
        }
        wfg::tree::registerTreeCommands (engine.commands(), touches);
        wfg::tree::registerAuthoringCommands (engine.commands(), document, answers);
        wfg::tree::registerMountCommands (engine.commands(), document, mounts, target);
        wfg::tree::registerDescriptionCommands (engine.commands(), document, mounts, target, answers);
        wfg::tree::registerPresetCommands (engine.commands(), document, mounts, target, nullptr);
        wfg::tree::registerDiscoveryCommands (engine.commands(), document, mounts, target);
        wfg::audio::registerAudioCommands (engine.commands(), audioState);
        wfg::audio::registerAudioSettingsCommands (engine, document, runner, runs, audioState);

        /*  THE BUNDLE'S COMMANDS, so the tree lists them (audit 2026-12-24,
            A77): `document.save`, `saveAs`, `autosave`, `recover`, `revert` and
            `discardRecovery` were in what a serve publishes and not in what
            this prints, the list written out here having missed one line of
            serve's. A session with nowhere to stamp and a writer never
            started, as the commands listing has them: nothing here invokes
            one. tests/blackbox/tree_commands.py holds the two lists together. */
        const juce::File unsaved;
        wfg::doc::DocumentSession treeSession { unsaved, document.showRevision() };
        wfg::doc::DocumentWriter treeWriter;
        wfg::doc::registerBundleCommands (engine.commands(), document, treeSession, treeWriter);

        //  The pairing's commands, so the tree lists them; a machine not paired (RD.4).
        wfg::pair::Pairing pairing;
        wfg::pair::registerPairCommands (engine.commands(), pairing);

        /*  The mounts are loaded before the first publish, so what this prints
            includes somebody else's namespace at its own prefix. A mount that
            fails is reported and costs only that target: an unreadable
            description of one processor must not stop a person reading the
            rest of their show. */
        if (target.isDirectory())
            for (const auto& problem :
                   wfg::tree::loadAllMountsFromBundle (document, mounts, target))
                std::cerr << "    " << problem << std::endl;

        /*  HOW LONG EVERY MEDIA FILE IS, read once, here, on the thread that
            opened the show - before the first snapshot is published and long
            before any audio exists. §3.13's solver cannot answer "is this cue
            still playing" without it, and nothing in Go.dot has ever known.

            It outlives `parameters` because it is declared before it, and the
            tree only borrows it. A `MediaInfo` rather than a bare map since PR
            5.6, and the address handed over is `durations()`, which is the same
            address for as long as this object lives - the slot analysis caches
            on exactly that (`audio/MediaInfo.h`). */
        const wfg::audio::MediaInfo mediaInfo {
            document,
            target.isDirectory() ? target.getChildFile ("media").getFullPathName().toStdString()
                                 : std::string() };

        wfg::tree::ParameterTree parameters { document, engine.commands(), mounts, runs };

        /*  The records half too, so a tree dump carries every `cue/<id>/hash`
            a session would publish - empty, since nothing here analyses. */
        parameters.setMediaInfo (&mediaInfo);
        parameters.setListState (&runner.listState());
        /*  THE OWNER AND NOT THE MAP. A length learned after the show opened
            swaps it, so both of these ask for it where they use it. */
        runner.setMediaInfo (&mediaInfo);

        wfg::tree::EngineState state;
        state.version = WFG_VERSION;
        state.documentPath = target.getFullPathName().toStdString();
        state.documentName = target.getFileNameWithoutExtension().toStdString();
        state.documentDirty = document.showRevision() != loadedShowRevision;

        /*  And `recovery` as `serve` would publish it at open, for the reason
            `dirty` is: a published value is a claim, and a dump that said
            "nothing to recover" over a bundle carrying an afternoon somebody
            never saved would be a false one. This verb PRINTS nothing about it -
            of the four that open a bundle only `validate` says the word
            (§14.10) - so the node is the whole of what it says, and it says only
            what a client connecting to `serve` on this folder would read - which
            since PR 5.5's second half includes an afternoon an earlier session
            moved aside into a `recovery.previous.N/`, because that is what
            `serve` would offer. */
        state.documentRecovery = target.isDirectory()
                              && wfg::doc::Bundle::offeredRecovery (target) != juce::File();

        const auto snapshot = parameters.publish (0, state);

        const auto address = args.containsOption ("--address")
                               ? args.getValueForOption ("--address").toStdString()
                               : std::string ("/");

        const auto json = wfg::tree::OscQueryJson::describe (*snapshot, address);

        if (json.empty())
        {
            std::cerr << "wfg tree: no node at " << address << std::endl;
            return 1;
        }

        std::cout << json << std::flush;
        return 0;
    }

    /*  `wfg validate <bundle-or-file>`

        Takes a bundle folder or a bare show document, because both are things
        someone has on disk and wants an opinion about.

        Three exit codes, distinct on purpose and matching `wfg replay`:
        0 nothing to say, 1 it loaded but something is wrong (or it did not
        load), 2 there was nothing there to read. A script that treats "invalid
        show" and "wrong path" the same way will eventually report a green build
        for a directory that does not exist.

        This is the INSIDE opinion, and it is only half the check: it runs the
        engine's own schema against a document the engine's own reader parsed,
        so it cannot catch a mistake both halves share. scripts/validate-show.py
        runs the generated grammar through lxml for the other half.
    */
    /*  `wfg associate [--remove]`: LINUX, .wfg SHOWS OPEN WITH THIS COPY OF
        GO.DOT (app/Associate.h) - or no longer do. For this user only, under
        $XDG_DATA_HOME, pointing at the folder this wfg is in, so it wants the
        test build's folder with go.dot.sh beside it. Elsewhere it says who
        does it instead, and fails: a verb that exits 0 having done nothing
        is the one the ConsoleApplication comment at the bottom warns about. */
    /*  `wfg template diff|update|make <performance>`: A PERFORMANCE AND ITS
        SHOW'S TEMPLATE (namespace draft §25, document/Template.h) - the named
        form of what the window's "Update the show's template..." does (§4.11).

            diff                           one line per change, its id in brackets
            update --pick=<id>[:<field>,...]... [--all] [--copy-sounds]
            make                           a show with none gets this performance as its template

        Nothing is picked unless named: `update` with no --pick and no --all
        changes nothing, and says so. */
    int runTemplate (const juce::ArgumentList& args)
    {
        const auto verb = args.arguments.size() > 1 ? args.arguments[1].text : juce::String();
        const auto path = args.arguments.size() > 2 ? args.arguments[2].text : juce::String();

        if (verb.isEmpty() || path.isEmpty() || path.startsWith ("-"))
        {
            std::cerr << "wfg template: diff|update|make <performance>" << std::endl;
            return 2;
        }

        const auto performance = wfg::doc::Bundle::folderFor (juce::File::getCurrentWorkingDirectory().getChildFile (path));

        if (performance == juce::File())
        {
            std::cerr << "wfg template: not a show folder or a .wfg: " << path << std::endl;
            return 2;
        }

        if (verb == "make")
        {
            const auto made = wfg::doc::Template::makeTemplate (performance);
            (made.ok ? std::cout : std::cerr) << "wfg template: " << made.said << std::endl;
            return made.ok ? 0 : 2;
        }

        const auto comparison = wfg::doc::Template::compare (performance);

        if (! comparison.ok)
        {
            std::cerr << "wfg template: " << comparison.problem << std::endl;
            return 2;
        }

        if (verb == "diff")
        {
            for (const auto& line : wfg::doc::Template::describe (comparison))
                std::cout << line << std::endl;

            if (comparison.changes.empty())
                std::cout << "the performance and the template agree" << std::endl;

            return 0;
        }

        if (verb != "update")
        {
            std::cerr << "wfg template: diff|update|make, not " << verb << std::endl;
            return 2;
        }

        std::vector<wfg::TemplatePick> picks;

        if (args.containsOption ("--all"))
            for (const auto& change : comparison.changes)
                picks.push_back ({ change.id, {} });

        for (const auto& argument : args.arguments)
        {
            if (! argument.text.startsWith ("--pick="))
                continue;

            const auto value = argument.text.fromFirstOccurrenceOf ("=", false, false);
            wfg::TemplatePick pick { value.upToFirstOccurrenceOf (":", false, false).toStdString(), {} };

            juce::StringArray fields;
            fields.addTokens (value.fromFirstOccurrenceOf (":", false, false), ",", {});
            fields.removeEmptyStrings();

            for (const auto& field : fields)
                pick.fields.push_back (field.toStdString());

            picks.push_back (std::move (pick));
        }

        const auto updated = wfg::doc::Template::update (performance, picks, args.containsOption ("--copy-sounds"));
        (updated.ok ? std::cout : std::cerr) << "wfg template: " << updated.said << std::endl;
        return updated.ok ? 0 : 2;
    }

    /*  THE WINDOW'S IMPORT (namespace draft §29): the scenes of the template
        set - the newest of those picked - for its list, each ticked as
        `defaultScenes` ticks it, and the import, one set as a show and several
        as a tour. */
    wfg::ImportScenes readImportScenes (const std::vector<std::string>& sets)
    {
        wfg::ImportScenes out;

        if (sets.empty())
        {
            out.error = "no set";
            return out;
        }

        auto newest = juce::File (juce::String::fromUTF8 (sets.front().c_str()));

        for (const auto& path : sets)
        {
            const juce::File file { juce::String::fromUTF8 (path.c_str()) };

            if (file.getLastModificationTime() > newest.getLastModificationTime())
                newest = file;
        }

        const auto read = wfg::import::als::readSet (newest);

        if (! read.set.has_value())
        {
            out.error = newest.getFileName().toStdString() + ": " + read.error;
            return out;
        }

        const auto& set = *read.set;
        const auto ticked = wfg::import::als::defaultScenes (set);
        out.creator = set.creator;

        for (std::size_t at = 0; at < set.scenes.size(); ++at)
        {
            const auto index = static_cast<int> (at);
            const auto& scene = set.scenes[at];

            wfg::ImportScene row;
            row.index = index;
            row.name = scene.name;
            row.firstLine = juce::String::fromUTF8 (scene.annotation.c_str())
                              .upToFirstOccurrenceOf ("\n", false, false).trim().substring (0, 90).toStdString();
            row.doesSomething = wfg::import::als::sceneDoesSomething (set, index);
            row.ticked = ticked.count (index) != 0;
            out.scenes.push_back (std::move (row));
        }

        return out;
    }

    /*  A SET'S FILES LOOKED FOR (2026-12-04), as a QLab workspace's are (namespace
        draft §100, AXX): where the set says, then in each folder given, walked
        once. The newest of the sets picked, whose scenes the window lists; every
        scene's clips, so the count does not move as scenes are ticked. */
    wfg::ImportFiles findAlsFiles (const std::vector<std::string>& sets, const std::vector<std::string>& folders)
    {
        wfg::ImportFiles out;

        if (sets.empty())
        {
            out.error = "no set";
            return out;
        }

        auto newest = juce::File (juce::String::fromUTF8 (sets.front().c_str()));

        for (const auto& path : sets)
            if (const juce::File file { juce::String::fromUTF8 (path.c_str()) };
                  file.getLastModificationTime() > newest.getLastModificationTime())
                newest = file;

        const auto read = wfg::import::als::readSet (newest);

        if (! read.set.has_value())
        {
            out.error = newest.getFileName().toStdString() + ": " + read.error;
            return out;
        }

        std::vector<wfg::import::FolderIndex> indexes;

        for (const auto& folder : folders)
            indexes.emplace_back (juce::File (juce::String::fromUTF8 (folder.c_str())));

        const auto scan = wfg::import::als::scanMedia (*read.set, newest.getParentDirectory(), indexes);
        out.total = scan.total;
        out.missing = scan.missing;
        return out;
    }

    wfg::ImportResult importSets (const wfg::ImportRequest& request,
                                  const std::function<void (const std::string&)>& progress)
    {
        wfg::ImportResult result;

        wfg::import::als::ImportOptions options;
        options.into = juce::File (juce::String::fromUTF8 (request.into.c_str()));

        /*  A RETURN'S PLUGINS ARE LOOKED FOR IN THIS MACHINE'S SCAN (§93, AVX). */
        options.knownPlugins = wfg::plugin::knownPlugins (engineCacheFolder().getFullPathName().toStdString());
        options.scenes = std::set<int> (request.scenes.begin(), request.scenes.end());
        options.progress = progress;

        for (const auto& folder : request.searchFolders)
            options.searchFolders.push_back (juce::File (juce::String::fromUTF8 (folder.c_str())));

        /*  NO SCENE TICKED IS NO SHOW, said rather than made: an empty
            selection would otherwise mean "the defaults" to the importer. */
        if (options.scenes.empty())
        {
            result.said = "no scene was ticked, so there is nothing to import";
            return result;
        }

        std::vector<juce::File> sets;

        for (const auto& path : request.sets)
            sets.push_back (juce::File (juce::String::fromUTF8 (path.c_str())));

        const auto told = [&result] (const wfg::import::als::ImportOutcome& outcome)
        {
            result.ok = true;
            result.show = outcome.show.getFullPathName().toStdString();
            result.report = outcome.report.getFullPathName().toStdString();
            result.said = "imported " + std::to_string (outcome.gos) + " GO(s) into " + outcome.show.getFileName().toStdString()
                          + (outcome.approximated + outcome.dropped > 0 || ! outcome.missingMedia.empty()
                               ? " - the report beside it says what did not come over as it was"
                               : "");
        };

        if (sets.size() == 1)
        {
            const auto outcome = wfg::import::als::importSet (sets.front(), options);

            if (! outcome.ok)
                result.said = "the set was not imported: " + outcome.error;
            else
                told (outcome);

            return result;
        }

        const auto tour = wfg::import::als::importTour (sets, juce::File (juce::String::fromUTF8 (request.templateSet.c_str())),
                                                         options);

        if (! tour.show.ok)
        {
            result.said = "the sets were not imported: " + tour.show.error;
            return result;
        }

        told (tour.show);

        for (const auto& performance : tour.performances)
            result.performances += performance.ok ? 1 : 0;

        result.said += ", with " + std::to_string (result.performances) + " performance(s)";
        return result;
    }

    /*  THE WINDOW'S QLAB IMPORT (namespace draft §46.3): a workspace's cue lists
        for the window's list, each ticked and an empty one greyed, and the
        import into a new show. */
    wfg::ImportScenes readQlabLists (const std::string& path)
    {
        wfg::ImportScenes out;
        const juce::File file { juce::String::fromUTF8 (path.c_str()) };
        const auto read = wfg::import::qlab::readWorkspace (file);

        if (! read.workspace.has_value())
        {
            out.error = file.getFileName().toStdString() + ": " + read.error;
            return out;
        }

        const auto& workspace = *read.workspace;
        out.creator = "QLab " + workspace.version;
        out.title = "Import QLab workspace";
        out.intro = "One workspace becomes one show: " + file.getFileNameWithoutExtension().toStdString() + " (QLab "
                    + workspace.version + "). Tick the cue lists to import - each becomes a cue list of the show. What "
                    "the import cannot carry is written in a report beside the show and in the notes of the cue it concerns "
                    "- a cue with something left out flagged - and a cue that cannot come over at all is a memo where it "
                    "was. Below, what each output becomes: check it before the import.";

        for (std::size_t at = 0; at < workspace.lists.size(); ++at)
        {
            const auto& list = workspace.lists[at];
            const auto cues = wfg::import::qlab::countCues (list);

            wfg::ImportScene row;
            row.index = static_cast<int> (at);
            row.name = list.name;
            row.firstLine = std::to_string (cues) + " cue(s)" + (list.groupMode == 5 ? std::string (", a cart") : std::string {});
            row.doesSomething = cues > 0;
            row.ticked = cues > 0;
            out.scenes.push_back (std::move (row));
        }

        return out;
    }

    /*  A WORKSPACE'S FILES LOOKED FOR (namespace draft §100, AXX): where it
        says, then in each folder given, walked once. Every list's files, so
        the count does not move as lists are ticked. */
    wfg::ImportFiles findQlabFiles (const std::string& path, const std::vector<std::string>& folders)
    {
        wfg::ImportFiles out;
        const juce::File file { juce::String::fromUTF8 (path.c_str()) };
        const auto read = wfg::import::qlab::readWorkspace (file);

        if (! read.workspace.has_value())
        {
            out.error = read.error;
            return out;
        }

        std::vector<wfg::import::FolderIndex> indexes;

        for (const auto& folder : folders)
            indexes.emplace_back (juce::File (juce::String::fromUTF8 (folder.c_str())));

        for (const auto& each : wfg::import::qlab::scanMedia (*read.workspace, file, {}, indexes))
        {
            ++out.total;

            if (each.found == juce::File())
                out.missing.push_back (each.name);
        }

        return out;
    }

    /*  A WORKSPACE'S OUTPUTS, AS THE IMPORT WOULD MAKE THEM (namespace draft
        §157): for the window to offer, each with its reason, before the import. */
    wfg::ImportOutputs findQlabOutputs (const std::string& path, const std::vector<int>& lists,
                                        const std::vector<std::string>& folders)
    {
        wfg::ImportOutputs out;
        const juce::File file { juce::String::fromUTF8 (path.c_str()) };
        const auto read = wfg::import::qlab::readWorkspace (file);

        if (! read.workspace.has_value())
        {
            out.error = read.error;
            return out;
        }

        std::vector<wfg::import::FolderIndex> indexes;

        for (const auto& folder : folders)
            indexes.emplace_back (juce::File (juce::String::fromUTF8 (folder.c_str())));

        for (const auto& each : wfg::import::qlab::proposeOutputs (*read.workspace, file,
                                                                   std::set<int> (lists.begin(), lists.end()), indexes))
            out.outputs.push_back ({ each.patch, each.outputs, each.mix, each.name, each.why, each.doubt });

        return out;
    }

    wfg::ImportResult importQlab (const wfg::ImportRequest& request,
                                  const std::function<void (const std::string&)>& progress)
    {
        wfg::ImportResult result;

        if (request.sets.empty())
        {
            result.said = "no workspace to import";
            return result;
        }

        /*  NO LIST TICKED IS NO SHOW, said rather than made: an empty selection
            would otherwise mean "every list" to the importer. */
        if (request.scenes.empty())
        {
            result.said = "no cue list was ticked, so there is nothing to import";
            return result;
        }

        wfg::import::qlab::ImportOptions options;
        options.into = juce::File (juce::String::fromUTF8 (request.into.c_str()));
        options.lists = std::set<int> (request.scenes.begin(), request.scenes.end());
        options.pairOutputs = request.pairOutputs;
        options.progress = progress;

        for (const auto& output : request.outputs)
            options.layout.push_back ({ output.patch, output.outputs, output.mix, output.name, output.why, false });

        for (const auto& folder : request.searchFolders)
            options.searchFolders.push_back (juce::File (juce::String::fromUTF8 (folder.c_str())));

        const auto outcome = wfg::import::qlab::importWorkspace (juce::File (juce::String::fromUTF8 (request.sets.front().c_str())),
                                                                 options);

        if (! outcome.ok)
        {
            result.said = "the workspace was not imported: " + outcome.error;
            return result;
        }

        result.ok = true;
        result.show = outcome.show.getFullPathName().toStdString();
        result.report = outcome.report.getFullPathName().toStdString();
        result.said = "imported " + std::to_string (outcome.cues) + " cue(s) into " + outcome.show.getFileName().toStdString()
                      + (outcome.approximated + outcome.dropped > 0 || ! outcome.missingMedia.empty()
                           ? " - the report beside it says what did not come over as it was"
                           : "");
        return result;
    }

    /*  AN ABLETON LIVE SET IMPORTED INTO A NEW SHOW (namespace draft §29.3).
        Exit codes: 0 imported with nothing to report, 1 imported with
        approximations or something not imported - the report says which - and
        2 a set that could not be read or a show that could not be written. */
    int runImportAls (const juce::ArgumentList& args)
    {
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        std::vector<juce::File> sets;

        for (int at = 1; at < args.size(); ++at)
            if (! args.arguments[at].text.startsWith ("-"))
                sets.push_back (cwd.getChildFile (args.arguments[at].text));

        if (sets.empty() || ! args.containsOption ("--into"))
        {
            std::cerr << "wfg import-als: <set.als>... --into=<folder> [--template=<set.als>] [--scenes=1-14,16]"
                         " [--no-media] [--search=<folder>]..." << std::endl;
            return 2;
        }

        wfg::import::als::ImportOptions options;
        options.into = cwd.getChildFile (args.getValueForOption ("--into"));
        options.copyMedia = ! args.containsOption ("--no-media");

        /*  EACH FOLDER TO LOOK IN for a file not where the set says (2026-12-04),
            as a workspace's are: as many as given, in their order. */
        for (int at = 1; at < args.size(); ++at)
            if (const auto& text = args.arguments[at].text; text.startsWith ("--search="))
                options.searchFolders.push_back (cwd.getChildFile (text.fromFirstOccurrenceOf ("=", false, false).unquoted()));
        options.knownPlugins = wfg::plugin::knownPlugins (engineCacheFolder().getFullPathName().toStdString());
        options.progress = [] (const std::string& sentence) { std::cout << "wfg import-als: " << sentence << std::endl; };

        if (args.containsOption ("--scenes"))
        {
            const auto scenes = wfg::import::als::parseScenes (args.getValueForOption ("--scenes").toStdString());

            if (! scenes.has_value())
            {
                std::cerr << "wfg import-als: --scenes takes scene numbers and ranges, such as 1-14,16" << std::endl;
                return 2;
            }

            options.scenes = *scenes;
        }

        const auto told = [] (const wfg::import::als::ImportOutcome& outcome)
        {
            std::cout << "wfg import-als: " << outcome.gos << " GO(s), " << outcome.sounds << " sound(s) into "
                      << outcome.show.getFullPathName() << "; " << outcome.approximated << " approximated, "
                      << outcome.dropped << " not imported, " << outcome.missingMedia.size()
                      << " sound(s) not found - see " << outcome.report.getFullPathName() << std::endl;

            return outcome.approximated + outcome.dropped > 0 || ! outcome.missingMedia.empty();
        };

        /*  ONE SET IS A SHOW; SEVERAL ARE A TOUR - a show with a performance
            per set, the template the newest unless one is named (QF). */
        if (sets.size() == 1)
        {
            const auto outcome = wfg::import::als::importSet (sets.front(), options);

            if (! outcome.ok)
            {
                std::cerr << "wfg import-als: " << outcome.error << std::endl;
                return 2;
            }

            return told (outcome) ? 1 : 0;
        }

        const auto templateSet = args.containsOption ("--template")
                                   ? cwd.getChildFile (args.getValueForOption ("--template")) : juce::File();

        const auto tour = wfg::import::als::importTour (sets, templateSet, options);

        if (! tour.show.ok)
        {
            std::cerr << "wfg import-als: " << tour.show.error << std::endl;
            return 2;
        }

        auto anything = told (tour.show);

        for (const auto& performance : tour.performances)
        {
            if (! performance.ok)
            {
                std::cerr << "wfg import-als: a performance was not written: " << performance.error << std::endl;
                anything = true;
                continue;
            }

            anything = told (performance) || anything;
        }

        return anything ? 1 : 0;
    }

    /*  A QLAB WORKSPACE IMPORTED INTO A NEW SHOW (namespace draft §46.3). Exit
        codes: 0 imported with nothing to report, 1 imported with something to
        read - the report says what - and 2 a workspace that could not be read,
        a version neither 4 nor 5 among them, or a show that could not be
        written. */
    int runImportQlab (const juce::ArgumentList& args)
    {
        const auto cwd = juce::File::getCurrentWorkingDirectory();
        juce::File workspace;

        for (int at = 1; at < args.size(); ++at)
            if (! args.arguments[at].text.startsWith ("-"))
                workspace = cwd.getChildFile (args.arguments[at].text);

        if (workspace == juce::File() || ! args.containsOption ("--into"))
        {
            std::cerr << "wfg import-qlab: <workspace.qlab4|.qlab5> --into=<folder> [--lists=1-2,4] [--no-media]"
                         " [--no-pairs] [--search=<folder>]..." << std::endl;
            return 2;
        }

        wfg::import::qlab::ImportOptions options;
        options.into = cwd.getChildFile (args.getValueForOption ("--into"));
        options.copyMedia = ! args.containsOption ("--no-media");

        //  Outputs as stereo pairs unless asked otherwise (namespace draft §113, BCF).
        options.pairOutputs = ! args.containsOption ("--no-pairs");
        options.progress = [] (const std::string& sentence) { std::cout << "wfg import-qlab: " << sentence << std::endl; };

        /*  EACH FOLDER TO LOOK IN for a file not where the workspace says
            (namespace draft §100, AXX), as many as given, in their order. */
        for (int at = 1; at < args.size(); ++at)
            if (const auto& text = args.arguments[at].text; text.startsWith ("--search="))
                options.searchFolders.push_back (cwd.getChildFile (text.fromFirstOccurrenceOf ("=", false, false).unquoted()));

        if (args.containsOption ("--lists"))
        {
            const auto lists = wfg::import::qlab::parseLists (args.getValueForOption ("--lists").toStdString());

            if (! lists.has_value())
            {
                std::cerr << "wfg import-qlab: --lists takes cue list numbers and ranges, such as 1-2,4" << std::endl;
                return 2;
            }

            options.lists = *lists;
        }

        const auto outcome = wfg::import::qlab::importWorkspace (workspace, options);

        if (! outcome.ok)
        {
            std::cerr << "wfg import-qlab: " << outcome.error << std::endl;
            return 2;
        }

        std::cout << "wfg import-qlab: " << outcome.lists << " cue list(s), " << outcome.cues << " cue(s) into "
                  << outcome.show.getFullPathName() << "; " << outcome.placeholders << " memo(s) in place of a kind "
                  << "Go.dot has not got, " << outcome.approximated << " approximated, " << outcome.dropped
                  << " not imported, " << outcome.missingMedia.size() << " sound(s) not found - see "
                  << outcome.report.getFullPathName() << std::endl;

        return outcome.approximated + outcome.dropped > 0 || ! outcome.missingMedia.empty() ? 1 : 0;
    }

    int runAssociate (const juce::ArgumentList& args)
    {
       #if JUCE_LINUX
        const auto program = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
        const auto result = wfg::app::associate (args.containsOption ("--remove"), program,
                                                 wfg::app::defaultDataHome());

        (result.ok ? std::cout : std::cerr) << "wfg associate: " << result.said << std::endl;
        return result.ok ? 0 : 2;
       #else
        (void) args;
        std::cerr << "wfg associate: this is Linux's. On Windows the installer makes .wfg a Go.dot show;"
                     " on the Mac, Go.dot.app does." << std::endl;
        return 2;
       #endif
    }

    int runValidate (const juce::ArgumentList& args)
    {
        const auto path = args.arguments.size() > 1 ? args.arguments[1].text : juce::String();

        if (path.isEmpty())
        {
            std::cerr << "wfg validate: give me a bundle folder or a show document" << std::endl;
            return 2;
        }

        const juce::File target { juce::File::getCurrentWorkingDirectory().getChildFile (path) };

        wfg::doc::ShowDocument document;
        wfg::doc::ReadResult result;
        std::string what;

        if (target.isDirectory())
        {
            what = "bundle " + target.getFileName().toStdString();
            result = wfg::doc::Bundle::open (target, document);

            /*  UNSAVED WORK IN THE BUNDLE, SAID ONCE AND NOT CHECKED (§14.10).

                Of the four verbs that open a bundle through `Bundle::open` -
                `serve`, `tree`, `replay --bundle` and this one - only this one
                mentions `recovery/`, because this is what somebody runs on a
                bundle they suspect, and a bundle carrying an afternoon nobody
                saved is exactly what they would want to be told about. A tree
                dump and a replay are not asking about unfinished work.

                ONE LINE, FIRST, AND NOT A PROBLEM. It is not a fault in the
                bundle - it is the autosave doing its job after a session that
                did not end cleanly - so it changes no exit code; and it was not
                validated, so it is said up front that nothing below speaks for
                it. `wfg serve` offers it, and `document.recover` or
                `document.discardRecovery` answers it. */
            if (wfg::doc::Bundle::hasRecovery (target))
                std::cerr << "    recovery/ holds unsaved work from a session that did not end"
                             " cleanly, and was not validated" << std::endl;

            /*  AND EVERY AFTERNOON MOVED ASIDE, beside it and in the same voice
                (§14.10, as the author decided it on 2026-09-11). A session that
                found an unanswered recovery renames it to a
                `recovery.previous.N/` before its own first autosave, and
                nothing but an answer deletes one - a discard at once, a
                recovery once the work it held has landed somewhere safe - so a
                bundle can carry several, and somebody validating it is exactly
                the person who should know they are there. Lowest N first;
                `serve` offers the highest, when there is no `recovery/`. */
            for (const auto& aside : wfg::doc::Bundle::previousRecoveries (target))
                std::cerr << "    " << aside.getFileName()
                          << "/ holds unsaved work an earlier session moved aside and nobody"
                             " answered, and was not validated" << std::endl;
        }
        else if (target.existsAsFile())
        {
            what = target.getFileName().toStdString();
            result = wfg::doc::CanonicalXml::read (target.loadFileAsString().toStdString(),
                                                  document);
        }
        else
        {
            std::cerr << "wfg validate: cannot read "
                      << target.getFullPathName().toStdString() << std::endl;
            return 2;
        }

        /*  A cue that asks for something its target cannot give is no longer
            asked about here: it is a load refusal now, so the read above has
            already failed and `result.ok` says so. This verb sees it in the
            problems it already carries.

            AND THE POINTERS THAT POINT AT NOTHING, which are warnings rather
            than refusals: PRD §3.8 makes a stop aimed at a cue that is not
            there a silent no-op during tech, and `object.delete` repairs
            nothing referential by design. The show loads and runs; what fails
            is the cue, if it is ever fired.

            Reported HERE because this is the verb somebody runs when they have
            time to fix it, and because a dangling target is exactly the kind of
            thing that is invisible until the night it matters. */
        /*  A DOCUMENT THAT DID NOT LOAD IS NOT A SHOW TO LOOK AT, so nothing
            below is asked of it. What it already carries is what the read
            found, and that is the whole of what can honestly be said. */
        if (! result.ok)
        {
            for (const auto& problem : result.problems)
                std::cerr << "    " << problem << std::endl;

            std::cerr << "wfg validate: " << what << " could not be loaded" << std::endl;
            return 1;
        }

        /*  ONE WALK FOR BOTH ANSWERS. `SlotAnalysis` holds the show's dangling
            references beside its overlaps because both are functions of
            the document at one revision, and asking `warnings()` here as well
            would be the same depth-first walk of the whole show a second time
            for the same list. */
        wfg::cue::SlotAnalysis analysis;
        analysis.ensureBuilt (document, nullptr);

        for (const auto& problem : analysis.referenceWarnings())
            result.problems.push_back (problem);

        /*  AND A CUE'S WHOLE PLUGIN STATE THAT IS NOT THERE (the author's
            decision of 2026-09-25: a plugin's whole state kept per cue, as a
            file under the bundle's plugins/). The engine never reads the disk
            for it - `fx.capture` runs on the tick thread, and a replay has no
            files - so a state that went missing, a folder copied without its
            plugins/, is found here or on the night. The show still runs: that
            voice plays the preset with the cue's own values, which is what
            each line says. */
        if (target.isDirectory())
        {
            std::function<void (const juce::ValueTree&)> walk = [&] (const juce::ValueTree& node)
            {
                if (! node.hasType ("Fx"))
                {
                    for (const auto& child : node)
                        walk (child);

                    return;
                }

                const auto file = node.getProperty ("stateFile").toString();

                if (file.isEmpty())
                    return;

                const auto cue = node.getParent();
                const auto entry = document.findById (node.getProperty ("plugin").toString().toStdString());
                const auto label = "cue " + cue.getProperty ("number").toString() + " \""
                                     + juce::String (wfg::cue::AutoNames { cue.getRoot() }.shownAs (cue)) + "\": its "
                                     + (entry.isValid() ? entry.getProperty ("name").toString()
                                                        : node.getProperty ("plugin").toString())
                                     + " insert names ";
                const auto climbs = file.contains ("..") || file.containsChar (':')
                                      || file.startsWithChar ('/') || file.startsWithChar ('\\');

                if (climbs)
                    result.problems.push_back ((label + "a state outside the bundle's plugins/ folder - that voice"
                                                        " will play the preset with the cue's own values").toStdString());
                else if (! target.getChildFile ("plugins").getChildFile (file).existsAsFile())
                    result.problems.push_back ((label + "plugins/" + file + ", which this bundle does not have -"
                                                        " that voice will play the preset with the cue's own values")
                                                   .toStdString());
            };

            walk (document.root());
        }

        /*  A CUE'S RANGES AGAINST THE FILE IT PLAYS (namespace draft §99, AXV),
            asked of the files in this bundle - the document never reads one.
            A range that BEGINS at or past the end plays nothing and its cue is
            refused at the arm (`range-outside`): a problem. One that only ENDS
            past it by more than a millisecond plays to the end, and somebody
            may want to know its number says more: said, and no exit code - and
            not for a sound locked to a movie, which takes the movie's ranges
            and is often a few frames shorter by nature. A length that does not
            read is the missing-file warning's business, not this one's. */
        if (target.isDirectory())
        {
            const auto mediaFolder = target.getChildFile ("media").getFullPathName().toStdString();

            std::function<void (const juce::ValueTree&)> walk = [&] (const juce::ValueTree& node)
            {
                for (const auto& child : node)
                    walk (child);

                if (! (node.hasType ("Media") || node.hasType ("Video")) || ! node.getChildWithName ("Range").isValid())
                    return;

                auto length = wfg::cue::editedLengthOf (node).value_or (0.0);

                if (! (length > 0.0))
                {
                    const auto named = node.getProperty ("file").toString().toStdString();
                    const auto onDisk = wfg::audio::resolveMediaPath (mediaFolder, named);
                    length = node.hasType ("Video") ? wfg::video::movie::durationOf (onDisk)
                                                    : wfg::audio::mediaDurationSeconds (onDisk);
                }

                if (! (length > 0.0))
                    return;

                const auto label = "cue " + node.getProperty ("number").toString() + " \""
                                     + juce::String (wfg::cue::AutoNames { node.getRoot() }.shownAs (node)) + "\": ";
                const auto locked = node.getProperty ("lockedTo").toString().isNotEmpty();
                int index = 0;

                for (const auto& range : node)
                {
                    if (! range.hasType ("Range"))
                        continue;

                    ++index;
                    const auto in = static_cast<double> (range.getProperty ("in", 0.0));
                    const auto out = static_cast<double> (range.getProperty ("out", 0.0));
                    const auto which = "its range " + juce::String (index) + " ";

                    if (! (in < length))
                        result.problems.push_back ((label + which + "begins at " + juce::String (in, 3)
                                                    + " s, at or past the end of what it plays (" + juce::String (length, 3)
                                                    + " s) - GO will play nothing").toStdString());
                    else if (const auto over = wfg::cue::rangeOverrunOf (out, static_cast<bool> (range.getProperty ("toEnd", false)),
                                                                          length);
                             over > 0.0 && ! locked)
                        std::cerr << "    " << label << which << "ends " << juce::String (over, 3)
                                  << " s past the end of what it plays - it plays to the end" << std::endl;
                }
            };

            walk (document.root());
        }

        /*  A TEXT CUE'S FONT THIS MACHINE HAS NOT GOT (namespace draft 61,
            AKL): its words draw in the system's sans-serif instead. Asked here,
            of the machine the show is validated on, and never by the document,
            which knows no machine - a main and a backup can differ, and each is
            validated where it runs. A family the show carries in its fonts/
            folder is had wherever the show goes (§62, ALC); a style it has no
            face for is drawn by Go.dot, which is said, and changes no exit
            code; a file there that does not read is a problem. */
        {
            const auto carried = wfg::video::ShowFonts::scan (target.isDirectory() ? target : target.getParentDirectory());

            for (const auto& unread : carried.unreadable())
                result.problems.push_back ("fonts/" + unread);

            std::vector<std::pair<juce::ValueTree, std::string>> texts;
            std::function<void (const juce::ValueTree&)> find = [&] (const juce::ValueTree& node)
            {
                if (node.hasType ("Video") && node.getProperty ("source").toString() == "text")
                    texts.emplace_back (node, node.getProperty ("font").toString().toStdString());

                for (const auto& child : node)
                    find (child);
            };

            find (document.root());

            std::vector<std::string> families;

            for (const auto& [cue, family] : texts)
                if (! carried.carries (family))
                    families.push_back (family);

            const auto missing = wfg::video::fontsNotInstalled (families);

            for (const auto& [cue, family] : texts)
            {
                const auto named = "cue " + cue.getProperty ("number").toString().toStdString() + " \""
                                 + wfg::cue::AutoNames { cue.getRoot() }.shownAs (cue) + "\": its font " + family;

                if (std::find (missing.begin(), missing.end(), family) != missing.end())
                    result.problems.push_back (named + " is neither carried by the show nor installed on this machine"
                                                       " - its words draw in the system's sans-serif");

                //  As the cue is read when it plays: through the document, a switch written "true".
                const auto row = [&document, &cue] (const char* name)
                {
                    return document.getAttribute ("/godot/cue/" + cue.getProperty ("id").toString().toStdString() + "/" + name)
                               .value_or (std::string {});
                };
                const auto bold = row ("bold") == "true";
                const auto italic = row ("italic") == "true";

                if (const auto choice = carried.choose (family, bold, italic); choice && (choice->embolden || choice->slant))
                    std::cerr << "    " << named << " has no "
                              << (choice->embolden && choice->slant ? "bold italic" : (choice->embolden ? "bold" : "italic"))
                              << " face in the show - Go.dot "
                              << (choice->embolden && choice->slant ? "thickens and slants"
                                                                    : (choice->embolden ? "thickens" : "slants"))
                              << " the one it has" << std::endl;
            }
        }

        for (const auto& problem : result.problems)
            std::cerr << "    " << problem << std::endl;

        /*  AND THE THIRD OUTCOME, which is neither of the two above.

            PRD §3.9c's liveness analysis reports which cues can be holding one
            slot at once, and it is CONSERVATIVE BY DESIGN: it proves possible
            overlap and can never prove impossible, so a show with an ambience
            looping for ever and two cues on one processor input reports an
            overlap that is correct, unavoidable and completely fine.

            A check that fails a build on findings it is designed to over-report
            is a check somebody turns off inside a week - and the dangling
            references above, which ARE mistakes somebody can fix by fixing
            them, would go out with it. So an overlap is printed, and the exit
            code is left alone. `shared` on either cue's `Feed` or `Insert` is
            how a designer says of one pair that they meant it, permanently and
            in the document, where the next person reading the show can see that
            somebody considered it. */
        for (const auto& overlap : analysis.overlapWarnings())
            std::cerr << "    " << overlap << std::endl;

        if (! result.problems.empty())
        {
            std::cerr << "wfg validate: " << what
                      << " loaded, but the problems above need attention" << std::endl;
            return 1;
        }

        const auto overlaps = analysis.overlapWarnings().size();

        if (overlaps != 0)
        {
            /*  NOT "slot overlaps" any more: the same analysis now reports
                direct outs as well, and a count that named one kind while
                counting two would send somebody looking in the wrong place.
                The sentences above say which each one is. */
            std::cout << what << " is valid, with " << overlaps
                      << (overlaps == 1 ? " overlap" : " overlaps")
                      << " reported above" << std::endl;
            return 0;
        }

        std::cout << what << " is valid" << std::endl;
        return 0;
    }

    /*  WHAT A SHOW'S MEDIA LOOKS LIKE, worked out now and written down (PR 5.7,
        namespace draft §14.12) - and what it cost, which is M22's instrument.

        A VERB AND NOT A COMMAND, for the reason `validate` and `replay` are
        verbs (plan decision 12): a cache rebuild is not a document action, it
        takes no decision the show records, and it must run on a machine with
        no audio and no socket. It runs the function `wfg serve`'s analyser
        thread runs, in the same order, synchronously - so what it prints is
        what a session would have paid, on this machine, for this material.

        ONE LINE PER FILE, its fields apart by spaces and the path LAST,
        because a path is the one field that may hold a space. The header line
        names the fields. Then the summary: the two figures M22 asks for -
        seconds of analysis per minute of audio, and bytes of cache per minute -
        counted over the files BUILT this time, since a file read from the
        cache did no analysis to divide. Every number is formatted without the
        locale: this verb is run under fr_FR by the suite, and a comma where a
        driver expects a point is a parse failure nobody would look for here.

        EXIT 0 when every file the show names has a cache on disk afterwards;
        1 when one has none - missing, not audio, or a cache that could not be
        written - each on its own line; 2 when there was nothing to analyse
        with: no bundle, or a show that does not open. */
    int runAnalyse (const juce::ArgumentList& args)
    {
        juce::String path;

        for (int i = 1; i < args.arguments.size(); ++i)
        {
            if (! args.arguments[i].isOption())
            {
                path = args.arguments[i].text;
                break;
            }
        }

        if (path.isEmpty())
        {
            std::cerr << "wfg analyse: give me a bundle folder" << std::endl;
            return 2;
        }

        const juce::File target { juce::File::getCurrentWorkingDirectory().getChildFile (path) };

        if (! target.isDirectory())
        {
            std::cerr << "wfg analyse: " << target.getFullPathName().toStdString()
                      << " is not a bundle folder, and a cache lives in a bundle's media/"
                      << std::endl;
            return 2;
        }

        wfg::doc::ShowDocument document;
        const auto opened = wfg::doc::Bundle::open (target, document);

        if (! opened.ok)
        {
            std::cerr << "wfg analyse: the show in " << target.getFileName().toStdString()
                      << " does not open" << std::endl;

            for (const auto& problem : opened.problems)
                std::cerr << "    " << problem << std::endl;

            return 2;
        }

        const auto force = args.containsOption ("--force");
        const auto mediaFolder = target.getChildFile ("media").getFullPathName().toStdString();

        const auto fixed = [] (double value, int decimals)
        {
            return juce::String (value, decimals).toStdString();
        };

        std::cout << "# status hash seconds frames levels hash-ms analysis-ms bytes path" << std::endl;

        std::size_t files = 0;
        std::size_t built = 0;
        std::size_t cached = 0;
        std::size_t withoutCache = 0;
        double builtSeconds = 0.0;
        double builtMilliseconds = 0.0;
        double hashMilliseconds = 0.0;
        std::int64_t builtBytes = 0;

        for (const auto& named : wfg::audio::mediaFilesNamedBy (document))
        {
            const auto analysis = wfg::audio::analyseMediaFile (mediaFolder, named, force);

            ++files;
            hashMilliseconds += analysis.hashMilliseconds;

            if (analysis.outcome == wfg::audio::MediaAnalysis::Outcome::built)
            {
                ++built;
                builtSeconds += analysis.seconds;
                builtMilliseconds += analysis.analysisMilliseconds;
                builtBytes += analysis.bytesOnDisk;
            }
            else if (analysis.outcome == wfg::audio::MediaAnalysis::Outcome::cached)
            {
                ++cached;
            }

            if (analysis.bytesOnDisk <= 0)
                ++withoutCache;

            std::cout << wfg::audio::describe (analysis.outcome)
                      << ' ' << (analysis.contentHash.empty() ? std::string ("-") : analysis.contentHash)
                      << ' ' << fixed (analysis.seconds, 3)
                      << ' ' << std::to_string (analysis.frames)
                      << ' ' << std::to_string (analysis.levels)
                      << ' ' << fixed (analysis.hashMilliseconds, 1)
                      << ' ' << fixed (analysis.analysisMilliseconds, 1)
                      << ' ' << std::to_string (analysis.bytesOnDisk)
                      << ' ' << named << std::endl;
        }

        std::cout << "# " << std::to_string (files) << " files: " << std::to_string (built)
                  << " built, " << std::to_string (cached) << " cached, "
                  << std::to_string (withoutCache) << " without a cache on disk; hashing "
                  << fixed (hashMilliseconds, 1) << " ms" << std::endl;

        if (built > 0 && builtSeconds > 0.0)
        {
            const auto minutes = builtSeconds / 60.0;

            std::cout << "# built: " << fixed (builtSeconds, 3) << " s of audio in "
                      << fixed (builtMilliseconds, 1) << " ms, "
                      << fixed (builtMilliseconds / 1000.0 / minutes, 3)
                      << " s per minute of audio; " << std::to_string (builtBytes)
                      << " bytes of cache, "
                      << std::to_string (std::llround (static_cast<double> (builtBytes) / minutes))
                      << " bytes per minute" << std::endl;
        }

        return withoutCache == 0 ? 0 : 1;
    }
}

    //==========================================================================
    /*  Ctrl-C, and the one flag a signal handler may touch.

        `volatile sig_atomic_t` is not superstition here: it is the only type
        the C standard permits a handler to write and the rest of the program to
        read. Everything else - a std::atomic, a mutex, a call into JUCE - is
        undefined behaviour inside a signal handler, however well it appears to
        work. The handler sets this; the message loop notices. */
    volatile std::sig_atomic_t interrupted = 0;

    extern "C" { static void onInterrupt (int) { interrupted = 1; } }   // C linkage for std::signal, private to the console

#if JUCE_MAC
    /*  DECLARED HERE because JUCE does not declare it in a header.
        juce_ApplicationBase.cpp:195 has it as a bare `extern` inside its own
        translation unit, and JUCEApplicationBase::main calls it (:243) before
        running the loop. Without it, runDispatchLoop - which is [NSApp run]
        (juce_MessageManager_mac.mm:323-351) - runs against an NSApplication
        that was never created.

        A console binary that never shows a window still needs it, because the
        run loop itself is NSApplication's. */
    namespace juce { void initialiseNSApplication(); }
#endif

    /*  The JUCE dispatch loop on the MAIN thread, until interrupted.

        Phase 2 needs a message thread - plugin scanning and device callbacks
        are message-thread work - so it is stood up now rather than retrofitted
        around a loop of our own later. Nothing in Phase 1 posts to it; it waits.

        RUN, NOT runUntil. runDispatchLoopUntil is inside
        `#if JUCE_MODAL_LOOPS_PERMITTED` (juce_MessageManager.h:99-106) and this
        build sets that to 0 on purpose - a modal loop in a show engine is a
        hang. runDispatchLoop itself is not gated, so that is what runs.

        WHICH MAKES THE WATCHDOG NECESSARY, and it is not ceremony. A signal
        handler may do exactly one thing portably: write a
        `volatile sig_atomic_t`. It may not call stopDispatchLoop, allocate, or
        touch a mutex, however reliably that appears to work. So the handler
        sets the flag, an ordinary thread notices it and calls stopDispatchLoop
        - which is thread-safe, and posts the quit message the loop is waiting
        for. */
    static void runMessageLoopUntilInterrupted()
    {
        /*  initialiseNSApplication() used to be called here. It is called at
            the top of runServe now, so that it precedes a window rather than
            following one; the declaration above says why it is needed at all. */

        std::signal (SIGINT, onInterrupt);
        std::signal (SIGTERM, onInterrupt);

        auto* manager = juce::MessageManager::getInstance();

        std::atomic<bool> watching { true };

        std::thread watchdog { [manager, &watching]
                               {
                                   while (watching.load (std::memory_order_relaxed))
                                   {
                                       if (interrupted != 0)
                                       {
                                           manager->stopDispatchLoop();
                                           return;
                                       }

                                       std::this_thread::sleep_for (
                                           std::chrono::milliseconds { 50 });
                                   }
                               } };

        manager->runDispatchLoop();

        watching.store (false, std::memory_order_relaxed);
        watchdog.join();
    }

    /*  What shape the show's audio is, read off the document rather than
        guessed at.

        The track count is Show/Audio/@tracks - the polyphony ceiling, required
        and with no default anywhere, because a new show must say. The rig's
        width is the furthest channel any bus reaches, because a bus is where
        the author declared that a channel exists: PRD §3.9b says a width is
        stated and never inferred, and this is that statement being read back.

        A show with tracks and no buses is refused rather than given a silent
        stereo rig. It is a show that says "play audio" and does not say where,
        and the honest answer to that is a message, not a guess. */
    /*  Where the engine keeps what is its own rather than the show's:
        Tracktion's settings, and the silent placeholder WAV that every resident
        clip sits on until a cue is armed onto it. Per user, shared between
        runs, and outside every bundle. */
    static juce::File& engineFolderOverride()
    {
        static juce::File folder;
        return folder;
    }

    juce::File engineCacheFolder()
    {
        if (engineFolderOverride() != juce::File())
            return engineFolderOverride();

        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile ("Go.dot")
                 .getChildFile ("engine");
    }

    /*  `--engine-folder=<dir>` (2026-09-26): the machine's own folder somewhere
        else - for a test, which must never scan into or read from the
        developer's real list, and for a second installation on one machine.
        `serve` and `plugins` take it; everything under the engine folder
        follows it, and so does the sibling audio-defaults file. */
    static void useEngineFolderOption (const juce::ArgumentList& args)
    {
        if (args.containsOption ("--engine-folder"))
            engineFolderOverride() = juce::File::getCurrentWorkingDirectory()
                                       .getChildFile (args.getValueForOption ("--engine-folder"));
    }

    /*  THE SHOW TO REOPEN (author, 2026-10-08: "Can the app reload the last
        opened show?"): one line in Go.dot's own folder, beside the engine
        folder and following `--engine-folder` as the audio defaults do - a
        fact about this machine, never about a show (PRD §4.10). Written by a
        window started with `--remember`, which only the launchers pass, so a
        driver opening a fixture in a window never becomes the show the
        author's next launch opens. */
    static juce::File lastShowFile()
    {
        return engineCacheFolder().getSiblingFile ("last-show.txt");
    }

    //  And the ten before it, newest first, for File > Open recent (app/RecentShows.h).
    static juce::File recentShowsFile()
    {
        return engineCacheFolder().getSiblingFile ("recent-shows.txt");
    }

    /*  WHICH MACHINE THIS IS IN A PAIR (namespace draft §58, RD.4, AGC): its
        role, the other machine's addresses and the link's timeout, beside the
        show to reopen and following `--engine-folder` as it does - a fact
        about this computer, so never in a show a folder copy would carry to
        the other one (pair/PairSettings.h). */
    static juce::File pairingFile()
    {
        return engineCacheFolder().getSiblingFile ("pairing.xml");
    }

    /*  WHETHER AN AGENT MAY CONNECT TO THIS MACHINE (namespace draft §159, BNZ):
        `allowed` on one line, or anything else for no - beside the pairing, a
        fact about this computer and never about a show. The switch that lets
        an agent RUN the show is never written anywhere (BNU). */
    static juce::File agentFile()
    {
        return engineCacheFolder().getSiblingFile ("agent.txt");
    }

    /*  The remembered show, when it is still a show this launch can open:
        there, not open in another window, and loading - checked by loading
        it, so a show that has gone bad sends the launch to the start window
        rather than to an alert and an exit, which the next launch would meet
        again. Empty otherwise, said in the log. */
    static juce::File lastShowToReopen()
    {
        const auto said = lastShowFile().loadFileAsString().trim();

        if (said.isEmpty() || ! juce::File::isAbsolutePath (said))
            return {};

        const auto folder = wfg::doc::Bundle::folderFor (juce::File (said));

        if (folder == juce::File())
        {
            std::cerr << "wfg: the last show is no longer at " << said.toStdString() << std::endl;
            return {};
        }

        if (wfg::app::OpenShow::heldElsewhere (folder))
        {
            std::cerr << "wfg: the last show is open in another window; the start window instead" << std::endl;
            return {};
        }

        wfg::doc::ShowDocument probe;

        if (! wfg::doc::Bundle::open (folder, probe).ok)
        {
            std::cerr << "wfg: the last show, " << folder.getFullPathName().toStdString()
                      << ", does not load; the start window instead" << std::endl;
            return {};
        }

        return folder;
    }

    /*  `wfg plugins`: what this machine has, and finding out (Phase 9a, §17.7).
        --scan[=vst3|au|lv2] [--path=<dir>] scans out of process and keeps the
        result where serve reads it; --list prints it; nothing scanned is a
        sentence and exit 0, because a machine with no plugins is not an
        error. A file that hangs the child past the deadline is skipped and
        named, and stays skipped until --retry-skipped. --catalogue=<identifier>
        arrives with the child that can host one (PR 9a.7). */
    /*  `wfg plugins --catalogue=<identifier>`: the plugin brought up once, in
        a child of its own with no region, its parameters read off the
        instance and kept in the machine's cache (§17.7) - so a show can be
        edited on a machine that will not play it, with the names and the
        value text in front of the person editing. The child talks JSON on
        its stdout, and this is the one child that is given a pipe: there is
        no audio and no socket in this verb for it to inherit. */
    static int runPluginCatalogue (const std::string& identifier, const std::string& storage)
    {
        wfg::plugin::CatalogueStore store {
            juce::File (juce::String (storage)).getChildFile ("plugins").getChildFile ("catalogue")
                .getFullPathName().toStdString() };

        juce::StringArray command;
        command.add (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName());
        command.add (wfg::plugin::pluginHostVerb);
        command.add ("--catalogue-only");
        command.add ("--plugin=" + juce::String (identifier));

        juce::File descriptionFile;

        if (! wfg::plugin::Catalogue::isTestIdentifier (identifier))
        {
            const auto xml = wfg::plugin::describePlugin (storage, identifier);

            if (xml.empty())
            {
                std::cerr << "wfg plugins: this machine's scan does not know " << identifier
                          << "; run wfg plugins --scan" << std::endl;
                return 2;
            }

            descriptionFile = juce::File::createTempFile ("plugin.xml");
            descriptionFile.replaceWithText (juce::String (xml), false, false, "\n");
            command.add ("--description=" + descriptionFile.getFullPathName());
        }

        juce::ChildProcess child;

        if (! child.start (command, juce::ChildProcess::wantStdOut))
        {
            std::cerr << "wfg plugins: could not start the plugin host" << std::endl;
            descriptionFile.deleteFile();
            return 2;
        }

        const auto text = child.readAllProcessOutput();
        child.waitForProcessToFinish (30000);
        descriptionFile.deleteFile();

        wfg::plugin::Catalogue catalogue;
        std::string problem;

        if (child.getExitCode() != 0 || ! wfg::plugin::Catalogue::fromJson (text.toStdString(), catalogue, problem))
        {
            std::cerr << "wfg plugins: the plugin host could not read " << identifier
                      << (problem.empty() ? "" : ": " + problem) << std::endl;
            return 2;
        }

        store.put (catalogue);

        std::cout << "# " << catalogue.name << " | " << catalogue.params.size() << " parameter(s) | latency "
                  << catalogue.latencySamples << " samples | cached at " << store.fileFor (identifier) << std::endl;
        std::cout << "# n | name | short | unit | default | steps | bipolar | text at 0 .. 1" << std::endl;

        for (std::size_t n = 0; n < catalogue.params.size(); ++n)
        {
            const auto& p = catalogue.params[n];
            std::cout << n << " | " << p.name << " | " << p.shortName << " | " << p.unit << " | "
                      << p.defaultValue << " | " << (p.discrete ? p.steps : 0) << " | " << (p.bipolar ? "yes" : "no")
                      << " | " << p.text.front() << " .. " << p.text.back() << std::endl;
        }

        return 0;
    }

    static int runPlugins (const juce::ArgumentList& args)
    {
        useEngineFolderOption (args);
        const auto storage = engineCacheFolder().getFullPathName().toStdString();

        if (args.containsOption ("--catalogue"))
            return runPluginCatalogue (args.getValueForOption ("--catalogue").toStdString(), storage);

        /*  `wfg plugins --measure=<identifier>` (namespace draft §149): one
            plugin measured again by hand, as the scan measures each, and
            kept; and what that makes of it at the usual buffers. */
        if (args.containsOption ("--measure"))
        {
            const auto identifier = args.getValueForOption ("--measure").toStdString();
            std::string why;
            const auto micros = wfg::plugin::measurePlugin (storage, identifier, why);

            if (micros == 0)
            {
                std::cerr << "wfg plugins: " << identifier << ": " << why << std::endl;
                return 2;
            }

            wfg::plugin::PluginMeasure measured;
            measured.workMicros = micros;
            measured.by = "scan";
            wfg::plugin::measure::keep (storage, identifier, measured, false);

            std::cout << "# " << identifier << " | longest block " << micros << " us (128 frames, 48 kHz) | kept in "
                      << wfg::plugin::measure::fileIn (storage).getFullPathName() << std::endl;
            std::cout << "# frames at 48 kHz | played later by (samples)" << std::endl;

            for (const auto block : { 64, 128, 256, 512, 1024 })
                std::cout << block << " | " << wfg::plugin::measure::lateSamplesFor (micros, 48000, block) << std::endl;

            return 0;
        }

        std::vector<wfg::plugin::KnownPlugin> known;

        if (args.containsOption ("--scan"))
        {
            /*  --progress, --stop-file and --retry are what the app hands a
                scan it launches (2026-09-26): where to say how far it is,
                what to look for between two plugins, and one skipped file to
                try again alone. By hand they mean the same. */
            const auto optionText = [&args] (const char* name)
            {
                return args.containsOption (name) ? args.getValueForOption (name).toStdString() : std::string {};
            };

            wfg::plugin::ScanOptions options;
            options.formatWord = args.getValueForOption ("--scan").toLowerCase().toStdString();
            options.extraFolder = optionText ("--path");
            options.retrySkipped = args.containsOption ("--retry-skipped");
            options.retryFile = optionText ("--retry");
            options.progressFile = optionText ("--progress");
            options.stopFile = optionText ("--stop-file");
            options.measure = ! args.containsOption ("--no-measure");

            std::string problem;
            std::vector<std::string> skipped;
            known = wfg::plugin::scanPlugins (storage, options, skipped, problem);

            if (! problem.empty())
            {
                std::cerr << "wfg plugins: " << problem << std::endl;
                return 2;
            }

            std::cout << "# scanned; " << known.size() << " plugin(s) known" << std::endl;

            for (const auto& file : skipped)
                std::cout << "# skipped, no answer in " << wfg::plugin::perFileSeconds
                          << " s (wfg plugins --scan --retry-skipped to try again): " << file << std::endl;
        }
        else
        {
            known = wfg::plugin::knownPlugins (storage);

            for (const auto& file : wfg::plugin::skippedPlugins (storage))
                std::cout << "# skipped by an earlier scan (wfg plugins --scan --retry-skipped to try again): "
                          << file << std::endl;
        }

        if (known.empty())
        {
            std::cout << "no plugins scanned; run wfg plugins --scan" << std::endl;
            return 0;
        }

        std::cout << "# name | format | manufacturer | identifier | path" << std::endl;

        for (const auto& plugin : known)
            std::cout << plugin.name << " | " << plugin.format << " | " << plugin.manufacturer
                      << " | " << plugin.identifier << " | " << plugin.path << std::endl;

        return 0;
    }

    struct AudioShape
    {
        int tracks = 0;
        int outputs = 0;

        /*  CHANNELS PER TRACK, which is the widest cue this show can play.
            Said by the document since 2026-09-22 rather than assumed to be
            two: `media/channels` accepts up to 512 and anything above the
            track width fails its arm, so the number a show is refused against
            has to be one somebody can see and change. */
        int channelsPerTrack = 2;

        /*  HOW WIDE A VOICE IS BUILT (namespace draft 156, BMQ): the number
            above, or the widest file a cue sends to the matrix when that is
            more. The plugin places keep the number above. */
        int voiceChannels = 2;

        /*  SLOTS PER TRACK: the widest range count of any media cue in the
            show, plus room to work in. A property of the SHOW, like the track
            count, because §3.25 fixes the graph's shape when it is built and
            never after - and a range added beyond this has no slot until the
            graph is built again, by Apply while stopped or Load now
            (`no-slot`). */
        int slots = 1;

        /** The show's plugin set, in document order (Phase 9a). */
        std::vector<wfg::audio::PluginSpec> plugins;

        /*  HOW MANY INSERT PLACES A VOICE GETS (namespace draft 133, stage 4):
            four, or as many as the show's longest chain, eight at most. */
        int insertPlaces = 4;

        /*  The live rack's channels, each with its own chain, in document
            order (Phase 9b): a track each, after the voices. */
        std::vector<wfg::audio::RackChannelSpec> rack;

        std::string problem;
    };

    /*  ROOM TO WORK IN, and it is measured rather than guessed.

        Until 2026-09-21 the graph was built with exactly the widest range
        count in the show, which is the tightest shape that can play it - and
        that was right while ranges were something a show arrived with. Then
        the waveform panel got a button that CUTS one in two, and the tightest
        shape became the one that refuses the second slice of every cue the
        moment somebody makes it: a show with no ranges loads with one slot, a
        single split needs two, and the cue stops playing until the show is
        reloaded. A gesture whose ordinary use breaks the thing it edits is not
        a gesture anybody can work with.

        SO THE SHAPE IS GENEROUS, and what makes that affordable is that an
        empty slot costs the callback very little. Measured on this box (Debug,
        8 output channels, 480 frames at 48 kHz - a 10 ms budget), microseconds
        per block after a warm-up:

            tracks \ slots      1       8      12
                  8           614     627     694
                 32          2096    2174    2138
                 64          3819    4181    4269

        THE TRACK COUNT IS WHAT COSTS, and by a factor of six; the slots add
        about a tenth on top of it at the widest shape a show is likely to
        have, and everything here is inside budget in a DEBUG build. The
        resident clips are real - one per slot per track - but a launcher node
        with nothing playing does no work, and what the callback spends its
        time on is the cue that IS sounding.

        The author chose this over rebuilding the graph on an edit (a device
        close and reopen, so a gap in the clock) and over leaving §3.25 to
        refuse with a better message. §3.25 is untouched: the shape is still
        fixed when the graph is built and never after. It is simply cut with
        enough cloth that ordinary editing does not reach the edge.

        A show that genuinely has more ranges than the headroom still gets
        them, because the headroom is added ON TOP of the widest count rather
        than being a ceiling. */
    constexpr int slotHeadroom = 4;
    constexpr int slotFloor = 8;

    /*  How many ranges the widest media cue in the show carries.

        WALKED RATHER THAN STORED, and never written into the document: it is a
        fact ABOUT the ranges, and a second copy of it in <Audio> would be one
        more thing to keep in step with a list somebody edits. The walk happens
        once, at load, on the thread that opens the show. */
    static int widestRangeCount (const juce::ValueTree& node)
    {
        int widest = 0;

        if (node.getType().toString() == "Media")
        {
            int here = 0;

            for (const auto& child : node)
                if (child.getType().toString() == "Range")
                    ++here;

            widest = here;
        }

        for (const auto& child : node)
            widest = std::max (widest, widestRangeCount (child));

        return widest;
    }

    /*  WHAT THE SHOW SAYS EACH OF ITS MIDI PORTS SHOULD BE PUT ON, read the
        same way at start and after every show edit. */
    /*  THE SERIAL PORTS AS THE SHOW DECLARES THEM (namespace draft §51, ACR):
        what SerialTable::reconcile opens, closes and opens again. */
    static std::vector<wfg::serial::Wanted> serialWantedOf (const wfg::doc::ShowDocument& document)
    {
        std::vector<wfg::serial::Wanted> wanted;
        const auto ports = document.root().getChildWithName ("SerialPorts");

        for (const auto& port : ports)
        {
            wfg::serial::Wanted wish;
            wish.id = port[juce::Identifier ("id")].toString().toStdString();

            if (wish.id.empty())
                continue;

            const auto base = "/godot/serial/" + wish.id + "/";
            const auto reads = [&document, &base] (const char* row, const char* otherwise)
            { return document.getAttribute (base + row).value_or (std::string (otherwise)); };

            wish.path = reads ("path", "");
            wish.baud = static_cast<int> (wfg::osc::parseDouble (reads ("baud", "115200")).value_or (115200.0));
            wish.framing = reads ("framing", "lines");
            wish.rx = reads ("rx", "true") != "false";
            wish.tx = reads ("tx", "true") != "false";
            wanted.push_back (std::move (wish));
        }

        return wanted;
    }

    /*  THE CONNECTIONS AS THE SHOW DECLARES THEM (namespace draft §57, AFJ;
        DP.6): one per device whose transport is tcp, keyed by the device, at
        its host and port, cut by its framing - what the links table opens,
        keeps and opens again. A device with no port yet has no path, which
        the table reads as nothing to open. */
    static std::vector<wfg::serial::Wanted> linkWantedOf (const wfg::doc::ShowDocument& document)
    {
        std::vector<wfg::serial::Wanted> wanted;

        for (const auto& mountId : wfg::tree::declaredMountIds (document))
        {
            const auto base = "/godot/mount/" + mountId + "/";
            const auto reads = [&document, &base] (const char* row, const char* otherwise)
            { return document.getAttribute (base + row).value_or (std::string (otherwise)); };

            if (reads ("transport", "udp") != "tcp")
                continue;

            wfg::serial::Wanted wish;
            wish.id = mountId;

            const auto host = reads ("host", "127.0.0.1");
            const auto port = static_cast<int> (wfg::osc::parseDouble (reads ("port", "0")).value_or (0.0));

            if (! host.empty() && port > 0 && port <= 65535)
                wish.path = wfg::serial::hostPortOf (host, port);

            /*  A WIRE OF LINES - rcp, line - reads lines whatever the framing
                row says (DP.7, DP.8): the framing is OSC's, a size or SLIP.
                And a device on the line wire says its login as the connection
                opens. */
            const auto wire = reads ("wire", "osc");
            wish.framing = wire == "rcp" || wire == "line" ? std::string ("lines")
                         : wire == "midi" ? std::string ("raw")
                         : wire == "shure" ? std::string ("angles")
                                          : reads ("framing", "length");

            if (wire == "line")
                wish.greeting = reads ("login", "");
            wish.rx = reads ("rx", "false") == "true";

            /*  A SHURE RECEIVER HEARD (namespace draft §124, BER): asked for
                everything it knows and for its meters once a second, on every
                opening, while Rx is on - it tells every change after that. */
            if (wire == "shure" && wish.rx)
                wish.greeting = "< GET 0 ALL >< SET 0 METER_RATE 01000 >";
            wish.tx = reads ("tx", "true") != "false";
            wanted.push_back (std::move (wish));
        }

        return wanted;
    }

    /*  THE DEVICES WITH A DATAGRAM SOCKET OF THEIR OWN (namespace draft §124,
        BES): a Sennheiser receiver on the ssc wire, at its host and port - 45
        when the port says nothing - every datagram one packet. While Rx is on,
        its first datagram is the file's subscription (the root's SUBSCRIBE,
        a JSON message whole), which the cadence renews before its ten
        seconds run out. */
    static std::vector<wfg::serial::Wanted> datagramWantedOf (const wfg::doc::ShowDocument& document,
                                                       const wfg::tree::MountTable& mounts)
    {
        std::vector<wfg::serial::Wanted> wanted;

        for (const auto& mountId : wfg::tree::declaredMountIds (document))
        {
            const auto base = "/godot/mount/" + mountId + "/";
            const auto reads = [&document, &base] (const char* row, const char* otherwise)
            { return document.getAttribute (base + row).value_or (std::string (otherwise)); };

            if (reads ("transport", "udp") != "udp" || reads ("wire", "osc") != "ssc")
                continue;

            wfg::serial::Wanted wish;
            wish.id = mountId;
            wish.framing = "raw";

            const auto host = reads ("host", "127.0.0.1");
            const auto port = static_cast<int> (wfg::osc::parseDouble (reads ("port", "45")).value_or (45.0));

            if (! host.empty() && port > 0 && port <= 65535)
                wish.path = wfg::serial::hostPortOf (host, port);

            wish.rx = reads ("rx", "false") == "true";
            wish.tx = reads ("tx", "true") != "false";

            if (wish.rx && reads ("readback", "none") == "subscribe")
                wish.greeting = mounts.subscribeTemplateOf (mountId);

            wanted.push_back (std::move (wish));
        }

        return wanted;
    }

    /*  THE BASE STATIONS OVER HTTPS AS THE SHOW DECLARES THEM (namespace draft
        §124, BET): each device on the sscv2 wire, at its host and port - 443
        when the port says nothing - its login the user and the password,
        space-separated, its pin the certificate trusted, and what it watches
        the file's SUBSCRIBE, a JSON array of resource paths. */
    static std::vector<wfg::net::SscV2Wanted> sscV2WantedOf (const wfg::doc::ShowDocument& document,
                                                      const wfg::tree::MountTable& mounts)
    {
        std::vector<wfg::net::SscV2Wanted> wanted;

        for (const auto& mountId : wfg::tree::declaredMountIds (document))
        {
            const auto base = "/godot/mount/" + mountId + "/";
            const auto reads = [&document, &base] (const char* row, const char* otherwise)
            { return document.getAttribute (base + row).value_or (std::string (otherwise)); };

            if (reads ("transport", "udp") != "https" || reads ("wire", "osc") != "sscv2")
                continue;

            wfg::net::SscV2Wanted wish;
            wish.id = mountId;
            wish.host = reads ("host", "");
            wish.port = static_cast<int> (wfg::osc::parseDouble (reads ("port", "443")).value_or (443.0));
            wish.pin = reads ("pin", "");
            wish.rx = reads ("rx", "false") == "true";
            wish.tx = reads ("tx", "true") != "false";

            const auto login = reads ("login", "");
            const auto space = login.find (' ');
            wish.user = login.substr (0, space);
            wish.password = space == std::string::npos ? std::string {} : login.substr (space + 1);

            if (reads ("readback", "none") == "subscribe")
                if (const auto parsed = wfg::json::parse (mounts.subscribeTemplateOf (mountId)); parsed.ok() && parsed.value->isArray())
                    for (const auto& path : parsed.value->asArray())
                        if (path.isString())
                            wish.subscribe.push_back (path.asString());

            wanted.push_back (std::move (wish));
        }

        return wanted;
    }

    /*  THE DEVICES ON MQTT BROKERS AS THE SHOW DECLARES THEM (namespace
        draft §67, ANE; MQ.3): one link per device whose transport is mqtt,
        at its broker's host and port - 1883 when the port says nothing -
        cut by the packets' own length, and beside it what its session
        needs: the prefix its topics land under, the filters, the login, the
        client id with this machine's name in it so a main and a backup on
        one broker never evict each other. An empty host is Go.dot's own
        broker (AND): no path yet, until MQ.5 gives the table a link to it.
        The session word carries the login and the client id, so a change
        of either opens the connection again - the only way a CONNECT can
        carry it. */
    static std::vector<std::pair<wfg::serial::Wanted, wfg::mqtt::SessionWanted>> mqttWantedOf (const wfg::doc::ShowDocument& document,
                                                                                         const std::string& machine)
    {
        std::vector<std::pair<wfg::serial::Wanted, wfg::mqtt::SessionWanted>> wanted;

        for (const auto& mountId : wfg::tree::declaredMountIds (document))
        {
            const auto base = "/godot/mount/" + mountId + "/";
            const auto reads = [&document, &base] (const char* row, const char* otherwise)
            { return document.getAttribute (base + row).value_or (std::string (otherwise)); };

            if (reads ("transport", "udp") != "mqtt")
                continue;

            wfg::mqtt::SessionWanted session;
            session.id = mountId;
            session.prefix = reads ("prefix", "");
            session.topics = reads ("topics", "#");
            session.login = reads ("login", "");
            session.clientId = "godot-" + mountId + "-" + machine;

            wfg::serial::Wanted link;
            link.id = mountId;
            const auto host = reads ("host", "127.0.0.1");
            auto port = static_cast<int> (wfg::osc::parseDouble (reads ("port", "0")).value_or (0.0));
            if (port <= 0)
                port = 1883;

            /*  AN EMPTY HOST IS GO.DOT'S OWN BROKER (AND): the word the
                opener reads as "no socket, the broker in this process". */
            if (host.empty())
                link.path = "broker";
            else if (port <= 65535)
                link.path = wfg::serial::hostPortOf (host, port);

            link.framing = "mqtt";
            link.rx = reads ("rx", "false") == "true";
            link.tx = reads ("tx", "true") != "false";
            link.session = session.login + "\n" + session.clientId;
            wanted.emplace_back (std::move (link), std::move (session));
        }

        return wanted;
    }

    static std::vector<wfg::midi::PortWish> portWishesOf (const wfg::doc::ShowDocument& document)
    {
        std::vector<wfg::midi::PortWish> wishes;

        for (const auto& ports : document.root())
        {
            if (ports.getType().toString() != "MidiPorts")
                continue;

            for (const auto& port : ports)
            {
                wfg::midi::PortWish wish;
                wish.id = port[juce::Identifier ("id")].toString().toStdString();

                if (wish.id.empty())
                    continue;

                const auto base = "/godot/port/" + wish.id + "/";

                const auto reads = [&document, &base] (const char* row)
                { return document.getAttribute (base + row).value_or (std::string {}); };

                wish.label = document.getAttribute (base + "name").value_or (wish.id);
                wish.inputDevice = reads ("inputDevice");
                wish.inputDeviceId = reads ("inputDeviceId");
                wish.outputDevice = reads ("outputDevice");
                wish.outputDeviceId = reads ("outputDeviceId");
                wishes.push_back (std::move (wish));
            }
        }

        return wishes;
    }

    static AudioShape audioShapeOf (const wfg::doc::ShowDocument& document)
    {
        AudioShape shape;

        const auto audio = document.root().getChildWithName ("Audio");

        if (! audio.isValid())
        {
            shape.problem = "the show has no <Audio> element";
            return shape;
        }

        shape.tracks = static_cast<int> (audio["tracks"]);

        /*  Through the schema's default rather than the raw property, because
            the canonical writer omits an attribute equal to its default and a
            show saved and reopened would otherwise read nought channels. */
        if (const auto declared = static_cast<int> (audio.getProperty ("channelsPerTrack", 2));
            declared > 0)
            shape.channelsPerTrack = declared;

        shape.voiceChannels = std::max (shape.channelsPerTrack, wfg::cue::voiceChannelsFor (document.root()));
        shape.slots = std::max (slotFloor, widestRangeCount (document.root()) + slotHeadroom);

        /*  A BUS'S WIDTH THROUGH ITS DEFAULT TOO (found 2026-09-26): the
            canonical writer leaves out a width of one, which read raw is
            nought - so a mono bus last in a saved show was built no output
            at all, and whatever was sent to it went nowhere. Buses only: the
            set and the rack sit among them and have no channels. */
        for (const auto bus : audio)
        {
            if (! bus.hasType ("Bus"))
                continue;

            const auto first = static_cast<int> (bus.getProperty ("firstChannel", 0));
            const auto width = static_cast<int> (bus.getProperty ("width", 1));

            shape.outputs = std::max (shape.outputs, first + width);
        }

        /*  THE RACK (Phase 9b, decision BX): every Channel under Audio/Rack in
            document order, each with its own Plugin children in the order of
            its chain. A track each, after the voices. */
        for (const auto rack : audio)
            if (rack.hasType ("Rack"))
                for (const auto channel : rack)
                    if (channel.hasType ("Channel"))
                    {
                        wfg::audio::RackChannelSpec spec;
                        spec.id = channel["id"].toString().toStdString();
                        spec.name = channel["name"].toString().toStdString();

                        /*  THE RECORDER (Phase 9c, §19.2), through the schema's
                            defaults - the canonical writer leaves out a value
                            equal to its default, the width lesson above. */
                        spec.takeSeconds = static_cast<double> (channel.getProperty ("takeSeconds", 0.0));
                        spec.layers = static_cast<int> (channel.getProperty ("layers", 4));

                        /*  AN AUX (namespace draft §93) is a SHARED channel: its
                            input is what the tracks send it, one channel wide
                            or two as its class takes in (cue::sourceChannelsOf's
                            rule). Not said here until 2026-11-18, so a served
                            show built every aux as a live-input channel and a
                            send into one went nowhere; only the host's own
                            tests, which fill the spec by hand, had an aux. */
                        spec.aux = channel.getProperty ("access", "exclusive").toString() == "shared";
                        spec.auxWidth = channel.getProperty ("class", "mono").toString() == "stereo" ? 2 : 1;

                        for (const auto entry : channel)
                            if (entry.hasType ("Plugin"))
                            {
                                wfg::audio::PluginSpec plugin;
                                plugin.id = entry["id"].toString().toStdString();
                                plugin.identifier = entry["identifier"].toString().toStdString();
                                plugin.name = entry["name"].toString().toStdString();
                                plugin.presetPath = entry["preset"].toString().toStdString();
                                plugin.beforeRecorder = entry.getProperty ("side", "after").toString() == "before";
                                spec.plugins.push_back (std::move (plugin));
                            }

                        shape.rack.push_back (std::move (spec));
                    }

        /*  THE SET (Phase 9a, decision AE): every Plugin under Audio/Plugins in
            document order, which is the chain's order on every voice. The
            preset is the row's word here; serve resolves it under the bundle. */
        for (const auto plugins : audio)
            if (plugins.hasType ("Plugins"))
                for (const auto entry : plugins)
                    if (entry.hasType ("Plugin"))
                    {
                        wfg::audio::PluginSpec plugin;
                        plugin.id = entry["id"].toString().toStdString();
                        plugin.identifier = entry["identifier"].toString().toStdString();
                        plugin.name = entry["name"].toString().toStdString();
                        plugin.presetPath = entry["preset"].toString().toStdString();
                        shape.plugins.push_back (std::move (plugin));
                    }

        /*  THE LONGEST CHAIN A CUE HAS (namespace draft 133, stage 4): a voice
            is built with that many insert places - four at least, so a show
            takes its first plugins with no graph rebuilt, and eight at most,
            which is as many as a cue may have. */
        {
            auto longest = 0;

            const auto walk = [&longest] (const juce::ValueTree& at, auto&& recurse) -> void
            {
                for (const auto child : at)
                {
                    if (child.hasType ("Media"))
                        longest = std::max (longest, static_cast<int> (wfg::cue::ownChainOf (child).size()));

                    recurse (child, recurse);
                }
            };

            walk (document.root().getChildWithName ("Lists"), walk);
            shape.insertPlaces = std::clamp (longest, 4, wfg::cue::insertPlacesAtMost);
        }

        if (shape.tracks > 0 && shape.outputs <= 0)
        {
            shape.problem = "the show has audio tracks and no buses, so there is"
                            " nowhere for them to go";
            return shape;
        }

        /*  A show with no audio still needs an interface to exist, because the
            hosted device is what advances the clock. Two channels, carrying
            silence, is what a show with nothing to play sounds like. */
        if (shape.outputs <= 0)
            shape.outputs = 2;

        return shape;
    }

    /*  THE GRAPH A SHOW ASKS FOR, the same for every path that builds one
        (2026-09-26). It had been assembled twice, and the two had drifted: the
        device path left a set entry's preset as the bare name the show stores
        (so no preset loaded on a real interface) and dropped
        --proxy-deadline-us; the hosted path left the show's channels per
        track at two. A preset is a file under the bundle's plugins/ folder,
        by name (§17.7); the child gets the whole path. */
    static wfg::audio::EditSpec editSpecOf (const AudioShape& shape, const juce::File& bundle,
                                     std::int64_t proxyDeadlineMicroseconds)
    {
        wfg::audio::EditSpec spec;
        spec.tracks = shape.tracks;
        spec.channelsPerTrack = shape.voiceChannels;
        spec.pluginChannels = shape.channelsPerTrack;
        spec.slots = shape.slots;
        spec.plugins = shape.plugins;
        spec.insertPlaces = shape.insertPlaces;
        spec.rack = shape.rack;
        spec.proxyDeadlineMicroseconds = proxyDeadlineMicroseconds;

        const auto resolve = [&bundle] (wfg::audio::PluginSpec& plugin)
        {
            if (! plugin.presetPath.empty())
                plugin.presetPath = bundle.getChildFile ("plugins")
                                        .getChildFile (juce::String (plugin.presetPath))
                                        .getFullPathName().toStdString();
        };

        for (auto& plugin : spec.plugins)
            resolve (plugin);

        for (auto& channel : spec.rack)
            for (auto& plugin : channel.plugins)
                resolve (plugin);

        return spec;
    }

    static wfg::audio::DeviceAudioDriver::Request deviceRequestFor (
        const wfg::audio::AudioSettings& settings, const AudioShape& shape,
        const juce::File& bundle, std::int64_t proxyDeadlineMicroseconds)
    {
        wfg::audio::DeviceAudioDriver::Request request;
        request.deviceName = settings.outputDevice;
        request.deviceType = settings.deviceType;
        request.inputDeviceName = settings.inputDevice;
        request.blockSize = settings.bufferSize;
        request.edit = editSpecOf (shape, bundle, proxyDeadlineMicroseconds);
        wfg::audio::readPatch (settings.inputPatch, request.inputPatch);
        wfg::audio::readPatch (settings.outputPatch, request.outputPatch);
        request.logicalOutputs = std::max (shape.outputs, static_cast<int> (request.outputPatch.size()));
        return request;
    }

    /*  WHERE THE LAUNCHERS KEPT THEIR EMPTY SHOW until §167: Go.dot's own
        folder in the place each system keeps an application's data, and
        hides - %APPDATA%\Go.dot, ~/Library/Application Support/Go.dot,
        $XDG_DATA_HOME/Go.dot (packaging/windows/launcher.c, macos/launch.sh,
        go.dot.sh). Not the engine folder's on the Mac or Linux, which JUCE
        puts in ~/Library and ~/.config. */
    static juce::File launchersDataFolder()
    {
       #if JUCE_MAC
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile ("Application Support").getChildFile ("Go.dot");
       #elif JUCE_WINDOWS
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Go.dot");
       #else
        const auto xdg = juce::SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {});
        const auto data = juce::File::isAbsolutePath (xdg)
                            ? juce::File (xdg)
                            : juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".local/share");
        return data.getChildFile ("Go.dot");
       #endif
    }

    /*  Go.dot's own folder when `show` is inside it - the launchers' or the
        engine's - or no folder at all (§167). */
    static juce::File goDotsOwnFolderAround (const juce::File& show)
    {
        for (const auto& own : { launchersDataFolder(), engineCacheFolder().getParentDirectory() })
            if (show.isAChildOf (own))
                return own;

        return {};
    }

    /*  THE EMPTY SHOW OF EARLIER VERSIONS, when work was left in it (§167):
        a cue in it, a file in its media/, or a recovery on offer. The start
        window lists it rather than lose it; nothing copies it any more, and
        one with nothing in it is not worth a line. */
    static juce::File olderEmptyShowWithWork()
    {
        const auto folder = launchersDataFolder().getChildFile ("Untitled");

        if (! wfg::doc::Bundle::manifestFile (folder).existsAsFile())
            return {};

        if (wfg::doc::Bundle::offeredRecovery (folder) != juce::File())
            return folder;

        if (const auto media = folder.getChildFile ("media");
              media.isDirectory() && media.getNumberOfChildFiles (juce::File::findFilesAndDirectories) > 0)
            return folder;

        //  Read as text, as the shipped one is plain: a cue is a `<Cue` element.
        if (wfg::doc::Bundle::showFile (folder).loadFileAsString().contains ("<Cue "))
            return folder;

        return {};
    }

    /*  ANOTHER SHOW IN ANOTHER WINDOW (Console.h, `openWindow`): a
        second PROCESS on the folder asked for, started with THIS
        serve's own arguments - the same clock, buffer, theme and
        client directory - and its own ports and log. One engine holds
        one document, and `document.load` was ruled out in Phase 5 as
        a process restart; a window per show is that restart, beside
        this one rather than instead of it.

        THE PORTS ARE FOUND, NOT GUESSED: a listener bound to nought
        is given a free one by the system, and that number is what the
        child is told. The log goes where the operating system keeps a
        user's application data, named after the show and the moment,
        because every window session gets a log and a log inside the
        bundle would be a file the bundle never declared.

        `--recover` is not carried: the child finds any recovery for
        itself and offers it, as this one did.

        AND THE START WINDOW'S (§167), which has no show of its own:
        `target` is then no folder at all, and the show opens as it
        would from File > Open show... or New show... */
    static std::string launchShowWindow (const juce::ArgumentList& args, const juce::File& target,
                                         const std::string& folderPath, bool createNew)
    {
        /*  Open takes the show's `.wfg` as well as its folder, which
            is the one an Open dialog lets a person pick inside it;
            New wants the folder it will fill, as it is. */
        const juce::File chosen { juce::String (folderPath) };
        const auto folder = createNew ? chosen : wfg::doc::Bundle::folderFor (chosen);

        if (folder == juce::File())
            return chosen.getFileName().toStdString() + " is not a show folder or a .wfg";

        /*  ONE WINDOW PER SHOW: this one's, or another's brought
            forward, never a second engine on it (app/OpenShows.h). */
        if (! createNew)
        {
            const auto name = folder.getFileName().toStdString();

            if (folder == target)
                return name + " is the show in this window";

            if (wfg::app::OpenShow::heldElsewhere (folder))
                return wfg::app::OpenShow::raiseHolder (folder)
                         ? name + " is already open: its window is in front"
                         : name + " is already open in another window";
        }

        if (createNew)
        {
            if (folder.existsAsFile())
                return folderPath + " is a file, not a folder";

            if (folder.isDirectory() && folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) > 0)
                return "a new show wants an empty folder, and " + folder.getFileName().toStdString()
                         + " is not empty";

            wfg::doc::ShowDocument fresh;
            wfg::audio::AudioSettings defaults;
            if (wfg::audio::loadAudioDefaults (engineCacheFolder().getSiblingFile ("audio-defaults.xml")
                                               .getFullPathName().toStdString(), defaults))
                fresh.configureAudio (wfg::audio::forNewShow (defaults));

            /*  A LIST, AN OUTPUT AND SOME TRACKS: `startNewShow` says
                why all three, and why a show with one of them and not
                the others is worse than an empty one. */
            if (const auto made = fresh.startNewShow(); ! made.ok)
                return "could not start the new show: " + made.reason;

            if (const auto saved = wfg::doc::Bundle::save (folder, fresh); ! saved.ok)
                return "could not write the new show: "
                         + (saved.problems.empty() ? std::string ("unknown") : saved.problems.front());

            //  Saved, so it looks like a show from the start (app/FolderIcon.h).
            wfg::app::markShowFolder (folder);
        }
        else if (! wfg::doc::Bundle::manifestFile (folder).existsAsFile())
        {
            return folder.getFileName().toStdString() + " is not a show: no manifest in it";
        }
        else
        {
            /*  LOADED HERE FIRST (audit 2026-12-26, B171), as the last show is
                before a launch reopens it: one that will not load is said in the
                window it was asked from. The process started for it said so
                where nobody was reading, and the start window had gone. */
            wfg::doc::ShowDocument probe;

            if (const auto loaded = wfg::doc::Bundle::open (folder, probe); ! loaded.ok)
            {
                auto said = folder.getFileName().toStdString() + " could not be loaded";

                for (std::size_t n = 0; n < loaded.problems.size() && n < 3; ++n)
                    said += (n == 0 ? ": " : "; ") + loaded.problems[n];

                if (loaded.problems.size() > 3)
                    said += "; and " + std::to_string (loaded.problems.size() - 3) + " more";

                return said;
            }
        }

        auto freeTcpPort = []
        {
            juce::StreamingSocket tcpProbe;
            return tcpProbe.createListener (0) ? tcpProbe.getBoundPort() : 0;
        };

        auto freeUdpPort = []
        {
            juce::DatagramSocket udpProbe;
            return udpProbe.bindToPort (0) ? udpProbe.getBoundPort() : 0;
        };

        /*  FROM THE START WINDOW NO PORT IS NAMED (audit 2026-12-26, B49): there
            is no show of this process holding the usual ones, so the new window
            asks for itself, as any Go.dot started with one does - 5010 and 8010
            unless another Go.dot has them. Given free ports it did not need, a
            new install's first show was on ports nobody had been told, and the
            web page, the remote and a backup all knocked at 5010. */
        const auto besideAShow = target != juce::File();
        const auto httpPort = besideAShow ? freeTcpPort() : 0;
        const auto oscPort = besideAShow ? freeUdpPort() : 0;

        if (besideAShow && (httpPort <= 0 || oscPort <= 0))
            return std::string ("could not find free ports for another window");

        const auto log = sessionLogFor (folder);

        juce::StringArray command;
        command.add (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName());
        command.add ("serve");
        command.add (folder.getFullPathName());

        /*  Every flag this serve was given, except the ones that name
            THIS session: its bundle, its ports, its log, its recovery. */
        auto bundleSeen = false;

        for (const auto& argument : args.arguments)
        {
            const auto& text = argument.text;

            if (text == "serve")
                continue;

            if (! text.startsWith ("-"))
            {
                if (! bundleSeen) { bundleSeen = true; continue; }   // the bundle positional
            }

            /*  NOR `--show-settings`, which was about THIS show's
                first moment: a show opened from here has its settings
                already, and a new one is given the flag below. Nor
                `--start`, which was about this launch (§167). NOR
                what this process writes or holds alone (audit
                2026-12-02): its capture, its render, its MIDI render
                and play files, its agent port - two processes wrote
                over one take.wav, and the second could not bind the
                port; without it, the new window's agent goes through
                the hub. `--render=` and not `--render`, which would
                catch `--renderer`. And `--mqtt-port`, the broker's
                port on this machine, which this process holds
                (proofread 2026-12-02): the new window's broker takes
                its show's own. */
            //  A port somebody named for the start window is the show's it opens (B49).
            if ((text.startsWith ("--http-port") || text.startsWith ("--osc-port")) && ! besideAShow)
            {
                command.add (text);
                continue;
            }

            if (text.startsWith ("--http-port") || text.startsWith ("--osc-port")
                  || text.startsWith ("--log") || text.startsWith ("--messages") || text == "--recover"
                  || text == "--show-settings" || text == "--start"
                  || text.startsWith ("--capture") || text.startsWith ("--render=") || text == "--render"
                  || text.startsWith ("--midi-render") || text.startsWith ("--midi-play")
                  || text.startsWith ("--mcp-port") || text.startsWith ("--mqtt-port"))
                continue;

            command.add (text);
        }

        //  A show that did not exist a moment ago opens on its settings.
        if (createNew)
            command.add ("--show-settings");

        if (besideAShow)
        {
            command.add ("--http-port=" + juce::String (httpPort));
            command.add ("--osc-port=" + juce::String (oscPort));
        }

        command.add ("--log=" + log.getFullPathName());

        //  And what it has to say, which a launch writes to its terminal or its log: beside the session's (B171).
        command.add ("--messages=" + log.withFileExtension ("log").getFullPathName());

        /*  STARTED INHERITING NOTHING (2026-12-01), as a plugin's child
            is (plugin/ChildLaunch.h). JUCE's ChildProcess hands the new
            window every inheritable handle this one holds, and on
            Windows a socket is one: the launcher's empty show opened a
            show, gave way to it and quit, and the show it left behind
            held a copy of the agent server's listener on 7410 that
            nobody answered - so its own agent server found the port
            taken, by itself. Letting the launch go leaves the window
            running; only a kill would end it. */
        std::vector<std::string> words;

        for (const auto& word : command)
            words.push_back (word.toStdString());

        wfg::plugin::ChildLaunch child;

        if (! child.start (words))
            return std::string ("could not start another window");

        child.allowForeground();
        return {};
    }

    /*  THE START WINDOW (namespace draft §167; Console.h, `StartHost`): what a
        launch with no show to open shows. No engine and no audio: there is no
        show yet. The show chosen opens in a window of its own, through the
        door File > Open show... and New show... use (launchShowWindow), and
        this process ends once that window has claimed its show - so the screen
        is never left with nothing on it while the show loads.

        The recent shows are the ones still there (Open recent keeps a missing
        one listed; a first screen offering a show that is gone is a refusal
        waiting to happen), and the empty show of earlier versions joins them
        when work was left in it. */
    static int runStartWindow (const juce::ArgumentList& args, const wfg::StartFactory& makeStart,
                               std::optional<wfg::app::WindowApplication>& application, bool remember)
    {
        if (! makeStart)
        {
            std::cerr << "wfg serve --start: this build has no start window" << std::endl;
            return 2;
        }

        wfg::StartHost host;

        if (args.containsOption ("--theme"))
        {
            const juce::File themeFile { juce::File::getCurrentWorkingDirectory()
                                           .getChildFile (args.getValueForOption ("--theme")) };

            if (! themeFile.existsAsFile())
            {
                std::cerr << "wfg serve: --theme wants a file, and "
                          << themeFile.getFullPathName() << " is not one" << std::endl;
                return 2;
            }

            host.themePath = themeFile.getFullPathName().toStdString();
        }

        //  Where New and Open start: beside the last show, as in a show's window, or Documents.
        host.startIn = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getFullPathName().toStdString();

        if (remember)
        {
            for (const auto& show : wfg::app::recent::read (recentShowsFile()))
                if (wfg::doc::Bundle::manifestFile (show).existsAsFile())
                    host.recentShows.push_back (show.getFullPathName().toStdString());

            if (const auto said = lastShowFile().loadFileAsString().trim(); juce::File::isAbsolutePath (said))
                if (const auto beside = juce::File (said).getParentDirectory(); beside.isDirectory())
                    host.startIn = beside.getFullPathName().toStdString();

            if (const auto older = olderEmptyShowWithWork(); older != juce::File())
                host.olderEmptyShow = older.getFullPathName().toStdString();
        }

        /*  THE SHOW ON ITS WAY: this window stays until the new one has
            claimed it (app/OpenShows.h) - a second or two of engine start -
            and goes after fifteen seconds whatever happens, the new window's
            own log saying the rest. */
        struct Waiting final : juce::Timer
        {
            juce::File folder;
            juce::Time since;

            void timerCallback() override
            {
                if (wfg::app::OpenShow::heldElsewhere (folder)
                      || (juce::Time::getCurrentTime() - since).inSeconds() > 15.0)
                    interrupted = 1;
            }
        } waiting;

        host.open = [&args, &waiting] (const std::string& folderPath, bool createNew) -> std::string
        {
            const auto refused = launchShowWindow (args, juce::File(), folderPath, createNew);

            if (refused.empty())
            {
                const juce::File chosen { juce::String::fromUTF8 (folderPath.c_str()) };
                waiting.folder = createNew ? chosen : wfg::doc::Bundle::folderFor (chosen);
                waiting.since = juce::Time::getCurrentTime();
                waiting.startTimer (200);
                std::cerr << "wfg: the start window opens " << waiting.folder.getFullPathName().toStdString() << std::endl;
            }

            return refused;
        };

        host.quit = [] { interrupted = 1; };

        auto window = makeStart (host);

        if (window == nullptr)
            return 2;   // the factory has already said why

        //  WHAT THE SYSTEM ASKS: a show double-clicked opens as one picked here would; quitting is the close.
        if (! application.has_value())
            application.emplace();

        application->onOpen = [&host] (const juce::String& opened)
        {
            if (! juce::File::isAbsolutePath (opened))
                return;

            if (const auto refused = host.open (opened.toStdString(), false); ! refused.empty())
                std::cerr << "wfg serve: " << refused << std::endl;
        };

        application->onQuit = [&window] { window->requestClose(); };

        std::cerr << "wfg: no show to open; the start window" << std::endl;
        wfg::app::StartupReport::windowIsUp();
        runMessageLoopUntilInterrupted();

        application->onOpen = nullptr;
        application->onQuit = nullptr;
        waiting.stopTimer();
        return 0;
    }

    /*  `wfg serve <bundle> --sample-rate=N --buffer=N [--hosted [--render=<wav>]]`
        `                     [--http-port=N] [--osc-port=N] [--log=<file>]`

        A show running: a document loaded, a tree published every tick, an
        OSCQuery server answering, a UDP socket taking OSC, and an event log
        recording every one of it - and, with `--device` or `--window`, an audio
        interface, a window and everything else this verb has grown since.

        THE CLOCK PARAMETERS HAVE NO DEFAULTS, deliberately, exactly as the
        spikes had none. A sample rate Go.dot picked for itself is a sample rate
        nobody chose. They are asked for only when nothing else gives a rate:
        with `--device` or `--window` the interface's own rate is used, and a
        default here would be a number silently disagreeing with the hardware.

        PORT 0 IS THE INTERESTING CASE and the reason a fix went upstream: both
        ports accept 0, bind an ephemeral one, and PRINT THE NUMBER THEY GOT.
        That is what lets the black-box harness run several instances at once,
        and what lets a second Go.dot start on a machine already running one.
        The two lines are written to stdout in a fixed shape because a driver
        parses them:

            wfg: http 51234
            wfg: osc 51235

        `--hosted` PUTS THE AUDIO GRAPH UNDER THE CLOCK. Without it the blocks
        come from the dummy clock, which advances a counter and makes no
        sound. With it they come from a real Tracktion playback graph, generated
        from this show's own <Audio> element, paced on the same schedule -
        `--render=<wav>` then writes what came out, which is how a machine with
        no audio interface can be shown that a cue made a sound. The width of
        the imaginary rig is not a flag: it is the furthest channel the show's
        buses reach, because that is where the author said a channel exists.

        `--recover` ADOPTS WHAT A PREVIOUS SESSION LEFT IN `recovery/`, before
        the first publish. Without it the verb only says the folder is there -
        `wfg: recovery available`, beside the port lines - and leaves the
        decision to whoever is using the show, because a headless engine has
        nobody to ask. The flag is for somebody with nobody to click on their
        behalf: a restart script, the black-box driver. (The lines at the top
        of this comment are the first flags only; the usage string in
        `runConsole` is the whole list, and is the one to keep current.)

        THE MAIN THREAD RUNS THE JUCE DISPATCH LOOP and nothing else: plugin
        scanning, device callbacks and the window are message-thread work. The
        model belongs to the tick thread; this one waits.
    */
    static int runServe (const juce::ArgumentList& args, const wfg::ClientFactory& makeClient,
                         const wfg::AgentKnowledge& agentKnowledge, const wfg::StartFactory& makeStart)
    {
        /*  JUCE FIRST, so that it is the last thing to go. Two reasons, and
            the window brought both.

            The message thread is whichever thread first reaches
            MessageManager::getInstance(), and until this line that was the
            loop helper at the bottom of this verb - AFTER the point where a
            window would be constructed, and a Component built off the
            message thread is an assertion. This pins it to the main thread
            before anything else runs.

            And a scoped initialiser is destroyed in reverse order of
            declaration: declared first, it is destroyed last, after every
            Tracktion object, every driver and every component below it - none
            of which may outlive the MessageManager. tests/TestMain.cpp:77
            holds one for the whole suite for the same reason.

            Headless is untouched: this reaches MessageManager::getInstance()
            and nothing else, opens no display, and the Linux job runs it with
            no xvfb - the selftest verb has done exactly this since Phase 0. */
        /*  A WINDOWED SERVE IS AN APPLICATION, and JUCE has to be told before
            it starts, not after (app/WindowApplication.h). Headless is not. */
        if (args.containsOption ("--window"))
            wfg::app::WindowApplication::declareStandalone();

       #if JUCE_MAC
        /*  NSApp BEFORE JUCE, as JUCE's own main() has it. Starting JUCE makes
            its application delegate and hands it to NSApp - `[NSApp
            setDelegate:]` in juce_MessageManager_mac.mm - and before this line
            NSApp is nil, so the delegate went nowhere and nothing macOS says
            to an application reached Go.dot: a double-clicked .wfg was
            refused ("cannot open files in the Go.dot show format") and Cmd-Q
            quit on the spot, running show or not (the author's Mac mini,
            2026-09-30). It also has to be before the window, which wants NSApp.

            And before NSApp's launch finishes - in the launch step below, or
            in the loop - AppKit is told that wfg's own arguments are not files
            to open (app/WindowApplication.h, `keepArgumentsFromAppKit`): every
            serve, headless ones too, since every one runs NSApp's loop. */
        juce::initialiseNSApplication();
        wfg::app::WindowApplication::keepArgumentsFromAppKit();

        /*  A SERVE WITH NO WINDOW IS NO APP TO SWITCH TO (namespace draft
            §138): started from inside Go.dot.app it would be a "Go.dot" in
            the Dock and in Cmd+Tab with nothing in it. A windowed serve shows
            its icon where its window is made (client/ui/Client.cpp). */
        if (! args.containsOption ("--window"))
            juce::Process::setDockIconVisible (false);
       #endif

        const juce::ScopedJuceInitialiser_GUI juceForTheVerb;

        /*  LATENCY-CRITICAL TO THE SYSTEM for as long as it serves (namespace
            draft §108, app/MachinePower.h): never napped, its timers never
            coalesced, and the computer not put to sleep under a show that is
            only waiting for its next GO. The Mac's, Windows' and, through
            power-profiles-daemon and logind, Linux's. */
        const wfg::app::LatencyCritical latencyCritical { "Go.dot is running a show" };

        useEngineFolderOption (args);

        /*  `--start` (namespace draft §167): NO SHOW NAMED - the launchers'
            launch with nothing to open. A show the system hands over opens,
            or the last show; failing both, the start window asks (below).

            Not const: either of those takes its place. A flag in the place of
            the bundle is no bundle. */
        const auto startWanted = args.containsOption ("--start");
        auto path = args.arguments.size() > 1 && ! args.arguments[1].text.startsWith ("-")
                      ? args.arguments[1].text : juce::String();

        if (startWanted && ! path.isEmpty())
        {
            std::cerr << "wfg serve: --start is for a launch with no show; give it one or the other" << std::endl;
            return 2;
        }

        if (startWanted && ! args.containsOption ("--window"))
        {
            std::cerr << "wfg serve: --start is the window's; give --window too" << std::endl;
            return 2;
        }

        if (path.isEmpty() && ! startWanted)
        {
            std::cerr << "wfg serve: give me a bundle folder" << std::endl;
            return 2;
        }

        if (! args.containsOption ("--window") && ! args.containsOption ("--device")
            && (! args.containsOption ("--sample-rate") || ! args.containsOption ("--buffer")))
        {
            std::cerr << "wfg serve: --sample-rate=N and --buffer=N are both required\n"
                         "    without --device or --window. They have no defaults on purpose:\n"
                         "    a rate Go.dot chose for itself is a rate nobody chose. With\n"
                         "    --device=<name> or --window, the interface's own rate is used."
                      << std::endl;
            return 2;
        }

        auto sampleRate = args.containsOption ("--sample-rate")
                            ? args.getValueForOption ("--sample-rate").getIntValue() : 48000;
        auto blockSize = args.containsOption ("--buffer")
                            ? args.getValueForOption ("--buffer").getIntValue() : 256;
        const auto hosted = args.containsOption ("--hosted");

        /*  `--input-wav=<file>`: a WAV fed into the hosted interface's logical
            inputs, looped, one channel an input (Phase 9b, namespace draft
            §18.10). How a machine with no interface - CI, a driver, a replay
            fixture being recorded - hears a live input. The hosted interface's
            alone: a device has inputs of its own. */
        const auto inputWav = args.containsOption ("--input-wav")
                                ? args.getValueForOption ("--input-wav").toStdString()
                                : std::string();

        /*  `--capture=<wav> [--capture-inputs=<first>-<last>]` (namespace draft
            §58, RD.9b; audio/InputCapture.h): what the interface's inputs heard,
            block by block, written to a 32-bit float WAV, and beside it a
            sidecar tying the WAV's first frame to the count launches are placed
            on - which `/godot/run/<id>/launchSample` reads. M61's evidence: a
            click from each machine of a pair heard back on one interface, on
            one clock. The inputs 1-based, as the interface numbers them, and
            all of them when the range is left off; an interface's under
            `--device`, the `--input-wav` channels under `--hosted`. A range
            typed wrong stops the start, as any value typed wrong does. */
        const auto capturePath = args.containsOption ("--capture")
                                   ? args.getValueForOption ("--capture").toStdString()
                                   : std::string();
        wfg::audio::InputCapture::Settings captureSettings;
        captureSettings.file = capturePath;

        if (args.containsOption ("--capture-inputs"))
        {
            const auto range = args.getValueForOption ("--capture-inputs").trim();
            const auto from = range.upToFirstOccurrenceOf ("-", false, false).trim();
            const auto to = range.contains ("-") ? range.fromFirstOccurrenceOf ("-", false, false).trim() : from;
            const auto digits = juce::String ("0123456789");

            if (capturePath.empty() || from.isEmpty() || to.isEmpty()
                  || ! from.containsOnly (digits) || ! to.containsOnly (digits)
                  || from.length() > 4 || to.length() > 4
                  || from.getIntValue() < 1 || to.getIntValue() < from.getIntValue())
            {
                std::cerr << "wfg serve: --capture-inputs wants <first>-<last>, 1-based, with --capture, and \""
                          << range << "\" is not that" << std::endl;
                return 2;
            }

            captureSettings.firstInput = from.getIntValue();
            captureSettings.lastInput = to.getIntValue();
        }

        /*  The proxies' spin limit, for a measurement (M31); nought is the
            rule - the smaller of 250 µs and a quarter of the block. */
        const auto proxyDeadlineUs = args.containsOption ("--proxy-deadline-us")
                                       ? args.getValueForOption ("--proxy-deadline-us").getLargeIntValue()
                                       : static_cast<juce::int64> (0);

        /*  `--window`: the compiled client, in this process (namespace draft
            §14.16). OFF BY DEFAULT, and that is the design rather than a
            caution: every black-box driver, every headless deployment and a
            suspect client on show night are all unchanged by its existence,
            and the page stays live as the redundancy path a crashed window
            would need. A build whose main() handed over no factory answers
            with a sentence now rather than a blank at the end. */
        const auto wantWindow = args.containsOption ("--window");

        if (wantWindow && ! makeClient)
        {
            std::cerr << "wfg serve: this build has no window" << std::endl;
            return 2;
        }

        /*  The application the system talks to (app/WindowApplication.h):
            made where the show is claimed, below, or here when the launch
            has to be finished first. */
        std::optional<wfg::app::WindowApplication> application;

        /*  `--start`: NO SHOW NAMED, AND A SHOW THE SYSTEM HANDS OVER AT LAUNCH
            IS THE ONE THAT OPENS. The Mac app's launcher passes it
            (packaging/macos/launch.sh), as the other two do. Finder starts an
            app and only then says which file it was double-clicked for, once
            the app's loop has begun. So the launch is finished first, with the
            application listening, and the show chosen after: the one handed
            over, the last show, or the one the start window is asked for.

            More than one handed over: the first here, the rest as Open show...
            opens them, once there is a window to open them from. Elsewhere
            than the Mac there is nothing to finish here. */
        auto showSettingsAtStart = args.containsOption ("--show-settings");
        std::vector<juce::String> openedAtLaunch;
        std::size_t openedAtLaunchCount = 0;

        if (startWanted)
        {
            application.emplace();
            /*  Full paths only: a file macOS hands over is always one, and a
                word from the command line never is (keepArgumentsFromAppKit). */
            application->onOpen = [&openedAtLaunch] (const juce::String& opened)
            {
                if (juce::File::isAbsolutePath (opened))
                    openedAtLaunch.push_back (opened);
            };
            wfg::app::WindowApplication::finishLaunching();
            application->onOpen = nullptr;

            //  For the log: whether a double-click's file reached Go.dot is otherwise invisible.
            if (openedAtLaunch.empty())
                std::cerr << "wfg: nothing handed over at launch" << std::endl;

            for (const auto& opened : openedAtLaunch)
                std::cerr << "wfg: handed over at launch: " << opened.toStdString() << std::endl;

            openedAtLaunchCount = openedAtLaunch.size();

            if (! openedAtLaunch.empty())
            {
                path = openedAtLaunch.front();
                openedAtLaunch.erase (openedAtLaunch.begin());
                showSettingsAtStart = false;
            }
        }

        /*  `--remember`: THE LAST SHOW (author, 2026-10-08: "Can the app reload
            the last opened show?"). A launch with no show opens the show a
            window of this machine last opened (lastShowFile), as the
            handed-over one does, settings and all. */
        const auto remember = wantWindow && args.containsOption ("--remember");

        if (remember && startWanted && openedAtLaunchCount == 0)
        {
            if (const auto last = lastShowToReopen(); last != juce::File())
            {
                path = last.getFullPathName();
                showSettingsAtStart = false;
                std::cerr << "wfg: reopening the last show" << std::endl;
            }
        }

        /*  AND FAILING BOTH, THE START WINDOW (§167): New show..., Open
            show..., the recent shows. It runs in this process with no engine
            behind it, opens the show chosen in a window of its own, as File >
            Open show... does, and ends. */
        if (path.isEmpty())
            return runStartWindow (args, makeStart, application, remember);

        /*  `--midi-in=<device>`, repeatable, because a rig has a surface and a
            foot switch and they are two devices.

            THE PORTS ARE A FACT ABOUT THIS MACHINE and never a thing the
            document says - the same rule the audio device follows (§4.9: the
            controller arrives knowing nothing). A show that named its
            interfaces would be a show that only ran in one building.

            Read out of the raw arguments rather than through
            `getValueForOption`, which answers with the first of a repeated
            option and would silently open one device of the two. */
        std::vector<std::string> midiInputNames;

        for (const auto& argument : args.arguments)
            if (argument.text.startsWith ("--midi-in="))
                midiInputNames.push_back (argument.text.fromFirstOccurrenceOf ("=", false, false)
                                            .toStdString());

        /*  `--midi-out=<port>=<device>`, repeatable, and TWO names rather than
            one because they are two different kinds of fact.

            The port is the SHOW'S - "Lights", "The desk" - and lives in the
            document because it is what somebody decided (§4.10). The device is
            this BUILDING'S, and lives on the command line beside the audio
            interface for the same reason. Binding them is what makes a show
            travel: the same file at the next venue is the same file, and the
            patch is one line of the command that starts it. */
        std::vector<std::pair<std::string, std::string>> midiOutputBindings;

        for (const auto& argument : args.arguments)
        {
            if (! argument.text.startsWith ("--midi-out="))
                continue;

            const auto pair = argument.text.fromFirstOccurrenceOf ("=", false, false);
            const auto port = pair.upToFirstOccurrenceOf ("=", false, false).toStdString();
            const auto device = pair.fromFirstOccurrenceOf ("=", false, false).toStdString();

            if (port.empty() || device.empty() || ! pair.contains ("="))
            {
                std::cerr << "wfg serve: --midi-out wants <port>=<device>, and \""
                          << pair << "\" is not that" << std::endl;
                return 2;
            }

            midiOutputBindings.push_back ({ port, device });
        }

        /*  `--midi-render=<port>=<file>`, repeatable (namespace draft §59,
            AHV): what the port would have sent, one line a message - when it
            left, when it was due, its bytes - written to a file in place of a
            device. How a driver on a machine with no MIDI port, a CI runner,
            sees what MTC did and when. The port is the show's name for it, as
            `--midi-out`'s is. */
        std::vector<std::pair<std::string, std::string>> midiRenderBindings;

        for (const auto& argument : args.arguments)
        {
            if (! argument.text.startsWith ("--midi-render="))
                continue;

            const auto pair = argument.text.fromFirstOccurrenceOf ("=", false, false);
            const auto port = pair.upToFirstOccurrenceOf ("=", false, false).toStdString();
            const auto file = pair.fromFirstOccurrenceOf ("=", false, false).toStdString();

            if (port.empty() || file.empty() || ! pair.contains ("="))
            {
                std::cerr << "wfg serve: --midi-render wants <port>=<file>, and \""
                          << pair << "\" is not that" << std::endl;
                return 2;
            }

            midiRenderBindings.push_back ({ port, file });
        }

        /*  `--midi-play=<port>=<file>`, and `--midi-play-loop=<port>=<file>`
            to play it again and again, repeatable (namespace draft §60, TG.4,
            AIZ): a `--midi-render` file played into the port's INPUT, each
            line at its moment, down the road a message from a cable takes -
            how a driver on a machine with no MIDI port feeds MTC to a time
            group. The port is the show's name for it, as `--midi-render`'s
            is; the file is read once the show is, below. */
        struct MidiPlayWish
        {
            std::string port;
            std::string file;
            bool loop = false;
        };

        std::vector<MidiPlayWish> midiPlayWishes;

        for (const auto& argument : args.arguments)
        {
            const auto looped = argument.text.startsWith ("--midi-play-loop=");

            if (! looped && ! argument.text.startsWith ("--midi-play="))
                continue;

            const auto option = looped ? "--midi-play-loop" : "--midi-play";
            const auto pair = argument.text.fromFirstOccurrenceOf ("=", false, false);
            const auto port = pair.upToFirstOccurrenceOf ("=", false, false).toStdString();
            const auto file = pair.fromFirstOccurrenceOf ("=", false, false).toStdString();

            if (port.empty() || file.empty() || ! pair.contains ("="))
            {
                std::cerr << "wfg serve: " << option << " wants <port>=<file>, and \""
                          << pair << "\" is not that" << std::endl;
                return 2;
            }

            midiPlayWishes.push_back ({ port, file, looped });
        }

        /*  WHICH MACHINE THIS IS IN A PAIR (namespace draft §58, RD.4, AGC):
            `pairing.xml` in Go.dot's own folder, read leniently - a file that
            cannot be read is a machine not paired, said once here, never a
            refusal to start - and then, for this run only and never written,
            `--role=main|backup|none`, `--peer=<host[:port]>` and
            `--link-timeout=<seconds>`: a launcher's, and a test's, which must
            not touch the real folder.

            `--peer` IS REPEATABLE, read out of the raw arguments as
            `--midi-in` is, since `getValueForOption` answers with the first of
            a repeated option; one `--peer` may also hold several addresses
            separated by commas. A value typed wrong stops the start with a
            sentence, as a mistyped `--midi-out` does: somebody is at the
            keyboard, and a backup that came up unpaired because of a typo
            would be found out at the moment it was needed.

            THE LINK READS THEM (RD.5, below beside the server): a main listens,
            a backup dials its peers, and both report whether they are linked.
            What the machine then is - alone, leading, following, waiting, both
            sending - is pair/Leadership.h's (RD.7), decided at the head of every
            tick and logged; a backup holds from the moment it starts, since
            one that has never found its main sends nothing (AGK). */
        wfg::pair::Pairing pairing;
        {
            const auto loaded = wfg::pair::load (pairingFile().getFullPathName().toStdString());

            if (! loaded.problem.empty())
                std::cerr << "wfg: " << loaded.problem << std::endl;

            pairing.stored = loaded.settings;
            pairing.inForce = loaded.settings;

            std::vector<std::string> overridden;

            if (args.containsOption ("--role"))
            {
                const auto role = args.getValueForOption ("--role").toStdString();

                if (! wfg::pair::isRole (role))
                {
                    std::cerr << "wfg serve: --role wants main, backup or none, and \"" << role
                              << "\" is none of them" << std::endl;
                    return 2;
                }

                pairing.inForce.role = role;
                overridden.push_back ("role");
            }

            std::string peersGiven;
            auto anyPeer = false;

            for (const auto& argument : args.arguments)
            {
                if (! argument.text.startsWith ("--peer="))
                    continue;

                peersGiven += ' ';
                peersGiven += argument.text.fromFirstOccurrenceOf ("=", false, false).toStdString();
                anyPeer = true;
            }

            if (anyPeer)
            {
                const auto peers = wfg::pair::peerAddresses (peersGiven);

                if (! peers.has_value() || peers->empty())
                {
                    std::cerr << "wfg serve: --peer wants <host> or <host>:<port>, and \""
                              << peersGiven.substr (1) << "\" is not that" << std::endl;
                    return 2;
                }

                pairing.inForce.peers = *peers;
                overridden.push_back ("peers");
            }

            if (args.containsOption ("--link-timeout"))
            {
                const auto given = args.getValueForOption ("--link-timeout").toStdString();
                const auto seconds = wfg::osc::parseDouble (given);

                if (! seconds.has_value() || ! wfg::pair::isTimeout (*seconds))
                {
                    std::cerr << "wfg serve: --link-timeout wants seconds from "
                              << wfg::osc::formatDouble (wfg::pair::shortestTimeout) << " to "
                              << wfg::osc::formatDouble (wfg::pair::longestTimeout) << ", written with a point, and \""
                              << given << "\" is not that" << std::endl;
                    return 2;
                }

                pairing.inForce.timeout = *seconds;
                overridden.push_back ("timeout");
            }

            if (pairing.inForce.role != "none" || ! overridden.empty())
            {
                std::cout << "wfg: paired as " << pairing.inForce.role
                          << ", peers " << (pairing.inForce.peers.empty() ? std::string ("none")
                                                                           : wfg::pair::peersText (pairing.inForce.peers))
                          << ", link lost after " << wfg::osc::formatDouble (pairing.inForce.timeout) << " s";

                if (! overridden.empty())
                {
                    std::cout << " (";

                    for (std::size_t i = 0; i < overridden.size(); ++i)
                        std::cout << (i == 0 ? "" : ", ") << overridden[i];

                    std::cout << " from the command line, for this run only)";
                }

                std::cout << std::endl;
            }
        }

        /*  `--ui=<directory>` serves a client from `/ui` on the OSCQuery port.

            A DIRECTORY RATHER THAN A COPY IN THE BINARY, while the layout is
            being designed: the author edits the page and presses refresh. A
            page compiled in would mean a rebuild per adjustment, which is the
            wrong loop for the one part of this project that is decided by
            looking at it.

            It is checked here rather than at the first request, because a
            mistyped path should be a sentence on the terminal the moment
            somebody starts the engine and not a 404 twenty minutes later. */
        juce::File clientDirectory;

        if (args.containsOption ("--ui"))
        {
            const auto given = args.getValueForOption ("--ui");
            clientDirectory = juce::File::getCurrentWorkingDirectory()
                                .getChildFile (given);

            if (! clientDirectory.isDirectory())
            {
                std::cerr << "wfg serve: --ui wants a directory, and "
                          << clientDirectory.getFullPathName() << " is not one" << std::endl;
                return 2;
            }

            if (! clientDirectory.getChildFile ("index.html").existsAsFile())
            {
                std::cerr << "wfg serve: no index.html in "
                          << clientDirectory.getFullPathName() << std::endl;
                return 2;
            }
        }

        /*  `--theme=<file>`: the window's look, read at start and again on
            F5, so that a change to it costs a keypress and not a build. The
            same eager check as `--ui`, for the same reason: a mistyped path
            is a sentence now, not a default palette twenty minutes later. */
        std::string themePath;

        if (args.containsOption ("--theme"))
        {
            if (! wantWindow)
            {
                std::cerr << "wfg serve: --theme is the window's; give --window too" << std::endl;
                return 2;
            }

            const juce::File themeFile { juce::File::getCurrentWorkingDirectory()
                                           .getChildFile (args.getValueForOption ("--theme")) };

            if (! themeFile.existsAsFile())
            {
                std::cerr << "wfg serve: --theme wants a file, and "
                          << themeFile.getFullPathName() << " is not one" << std::endl;
                return 2;
            }

            themePath = themeFile.getFullPathName().toStdString();
        }

        //  `--show-settings`: the show settings window, opened with the window (Console.h).
        if (args.containsOption ("--show-settings") && ! wantWindow)
        {
            std::cerr << "wfg serve: --show-settings is the window's; give --window too" << std::endl;
            return 2;
        }

        /*  A FOLDER OR ITS `.wfg`: the manifest is what a double-click and a
            file association hand over, and the show is the folder around it
            (Bundle.h, `folderFor`). */
        const juce::File given { juce::File::getCurrentWorkingDirectory().getChildFile (path) };
        const auto target = wfg::doc::Bundle::folderFor (given);

        if (target == juce::File())
        {
            std::cerr << "wfg serve: not a show folder or a .wfg: "
                      << given.getFullPathName() << std::endl;
            return 2;
        }

        /*  ONE WINDOW PER SHOW (app/OpenShows.h): claimed before anything is
            loaded or opened, so a second serve on it costs a lock and not an
            audio device. The one that finds it taken brings the holder's
            window forward and goes, having done what was asked of it - or,
            where the system will not say which window that is, says so.

            And the application the system talks to (app/WindowApplication.h),
            made here and given its jobs once there is a window to do them. */
        std::unique_ptr<wfg::app::OpenShow> openShow;

        if (wantWindow)
        {
            openShow = wfg::app::OpenShow::claim (target);

            if (openShow == nullptr)
            {
                const auto name = target.getFileName().toStdString();

                if (wfg::app::OpenShow::raiseHolder (target))
                {
                    std::cout << "wfg serve: " << name << " is already open; its window is in front" << std::endl;
                    return 0;
                }

                std::cerr << "wfg serve: " << name << " is already open in another Go.dot window" << std::endl;
                return 2;
            }

            if (! application.has_value())
                application.emplace();

            /*  FOR THE LOG, which on a double-click is the only witness: the
                show this window is for, and on the Mac who macOS talks to -
                JUCE's delegate, or nobody, in which case neither "open this
                file" nor "quit" can reach Go.dot (app/WindowApplication.h). */
           #if JUCE_MAC
            std::cerr << "wfg: macOS delegate " << wfg::app::WindowApplication::describeSystemDelegate() << std::endl;
           #endif
            std::cerr << "wfg: show " << target.getFullPathName().toStdString() << std::endl;
        }

        //  --- the document -----------------------------------------------
        wfg::doc::ShowDocument document;
        const auto result = wfg::doc::Bundle::open (target, document);

        if (! result.ok)
        {
            std::cerr << "wfg serve: " << target.getFileName().toStdString()
                      << " could not be loaded:" << std::endl;

            for (const auto& problem : result.problems)
                std::cerr << "    " << problem << std::endl;

            return 2;
        }

        /*  THE SHOW THE NEXT LAUNCH REOPENS (lastShowFile): this one, once it
            has loaded - the last a window opened, whichever closes last.

            Whether one was remembered BEFORE this one is kept for the window:
            a first install's first show asks about FFmpeg (§166, BQD), and
            since the start window (§167) that first show writes the line
            itself before its window can look. */
        const auto showRememberedBefore = remember && lastShowFile().existsAsFile();

        if (remember)
        {
            /*  AND FIRST IN OPEN RECENT (§106). A machine that never had the
                list starts it from the show it last opened, read before this
                one takes that line's place. */
            if (! recentShowsFile().existsAsFile())
                if (const auto said = lastShowFile().loadFileAsString().trim(); juce::File::isAbsolutePath (said))
                    wfg::app::recent::remember (recentShowsFile(), juce::File (said));

            wfg::app::recent::remember (recentShowsFile(), target);

            lastShowFile().getParentDirectory().createDirectory();
            lastShowFile().replaceWithText (target.getFullPathName());
        }

        /*  THE SESSION: which folder `document.save` writes to, and which
            revision of the show that folder holds.

            STAMPED NOW, AFTER THE LOAD AND NOT BEFORE IT. `adopt` counts a load
            as the largest change there is, so a session stamped first would
            report unsaved changes at the instant the document matched the
            disk; stamped here, the folder holds exactly this. state.xml's
            restored standby and focus were applied inside `open` too, and move
            nothing a stamp compares - they are the operator's position, not
            the show.

            In the serve scope, beside the document, because two things hold
            it by reference for the life of the process: the save handler,
            which stamps it, and the after-tick below, which compares against
            it. Captured by value, the stamp would land on a copy and the dot
            would never go out. */
        wfg::doc::DocumentSession session { target, document.showRevision() };
        session.savedShow = wfg::doc::Bundle::snapshotOf (document).show;   // §39, before `--recover`

        /*  AND THE THREAD THAT WRITES, beside the session and for the same
            reason: every handler that writes a byte holds both by reference for
            the life of the process (DocumentWriter.h, and §14.14's M23 for why
            the bytes are not written on the tick thread at all). BACKGROUND,
            started below with the other workers and before the clock, and
            stopped - drained - after the clock has been joined.

            Declared before the engine, so it is destroyed after it: the
            engine's registry holds the handlers that hold this. And before
            `--recover`, because adopting a recovery at open tells it which
            folder that consumed. */
        wfg::doc::DocumentWriter writer { wfg::doc::DocumentWriter::Mode::background };

        /*  UNFINISHED WORK FROM A SESSION THAT DID NOT END, announced and not
            adopted (§14.10).

            A `recovery/show.xml` beside the show means an earlier engine had
            unsaved work in this bundle and did not get to a clean exit - a
            crash, a pulled plug, a laptop lid. This engine is headless and has
            nobody to ask whether that afternoon was worth keeping, so it says
            the folder is there, publishes `/godot/document/recovery`, and does
            NOTHING ELSE. Adopting it here would be wrong three times over: the
            show on screen would differ from the file the operator opened with
            no gesture in between; it would take the one decision autosave
            exists to leave open; and `adopt` replaces the root wholesale, lock
            included, so a show locked at 20:40 could come back unlocked because
            a file on disk said so.

            AND WITH NO `recovery/`, THE NEWEST AFTERNOON MOVED ASIDE (§14.10,
            as the author decided it on 2026-09-11): a session that found an
            unanswered recovery renamed it to a `recovery.previous.N/` before
            its own first autosave, and nothing but an answer deletes one - so
            an afternoon nobody answered is offered again here, highest N
            first. The notice says the same words either way, so a reader
            looking for "recovery available" finds it, and names the folder
            when it is not `recovery/`.

            ON STDOUT, AS A `wfg:` LINE, AND BEFORE THE PORTS. It is a notice and
            not a fault, so it goes where the ports and the client address go,
            and in time for anybody - a person at a terminal, a harness reading
            the start-up lines until the port lines arrive - to have read it
            before the engine is reachable.

            `--recover` IS THE GESTURE FOR SOMEBODY WITH NO PERSON TO CLICK: a
            script, the black-box driver. It is applied HERE, before the mounts
            are loaded and before the first publish, so the mounts, the media
            lengths and the first snapshot all describe the show that is actually
            being served. The session's stamp above is left where it is, taken
            over the AUTHORED show, so a recovered session opens dirty - which
            is `document.recover`'s rule, and the truth: the recovered work is
            not on disk as the show.

            A RECOVERY THAT CANNOT BE READ STOPS THE START, like every other
            flag this verb cannot honour. The show on disk is fine, but it is
            not the show that was asked for, and a script that asked for its
            afternoon back and was quietly handed the morning instead would find
            out at the worst moment. The same flag on a bundle with nothing to
            recover is not an error: "start, recovering if there is anything" is
            the shape a restart script has, and on the ordinary morning there is
            nothing.

            THE SAME ADOPTION `document.recover` MAKES, through the same
            function, so the two cannot come to mean different things: from a
            `recovery.previous.N/` it consumes that folder, which the writer
            deletes once the first autosave or save has put the work somewhere
            safe. The writer has not started, so it is idle, as that function
            requires.

            AND THE LOG IS TOLD (§14.10, as the author decided it on
            2026-09-11). This adoption happens before the first record, so no
            record could ever point at it; the header line written below from
            `adoptedAtOpen` is the only thing that lets `wfg replay` refuse this
            session in a sentence instead of diverging from tick nought. */
        /*  AN OFFER THAT IS THE SAVED SHOW IS NO LOST WORK (§39): a session
            whose edits cancelled out and was closed before its autosave turned
            into a save left the very bytes this folder opened with. Deleted
            before anything reads the offer, and said on the start-up lines. */
        if (const auto gone = wfg::doc::Bundle::discardRecoveriesHolding (target, session.savedShow); gone > 0)
            std::cout << "wfg: " << gone << (gone == 1 ? " recovery" : " recoveries")
                      << " holding the saved show, discarded" << std::endl;

        session.offeredRecovery = wfg::doc::Bundle::offeredRecovery (target);

        if (wfg::doc::hasRecoveryOffer (session))
        {
            if (session.offeredRecovery == wfg::doc::Bundle::recoveryFolder (target))
                std::cout << "wfg: recovery available" << std::endl;
            else
                std::cout << "wfg: recovery available in "
                          << session.offeredRecovery.getFileName() << "/" << std::endl;
        }

        juce::File adoptedAtOpen;

        if (args.containsOption ("--recover"))
        {
            if (wfg::doc::hasRecoveryOffer (session))
            {
                const auto offered = session.offeredRecovery;
                const auto recovered = wfg::doc::Bundle::adoptOfferedRecovery (document, session,
                                                                               writer);

                for (const auto& problem : recovered.problems)
                    std::cerr << "    " << problem << std::endl;

                if (! recovered.ok)
                {
                    std::cerr << "wfg serve --recover: the recovery in "
                              << offered.getFullPathName()
                              << " could not be read, and nothing was adopted" << std::endl;
                    return 2;
                }

                adoptedAtOpen = offered;
                std::cout << "wfg: recovery adopted" << std::endl;
            }
            else
            {
                std::cout << "wfg: nothing to recover" << std::endl;
            }
        }

        //  --- the engine and everything it needs --------------------------
        /*  THE MACHINE'S HOLD (namespace draft §58, RD.1; pair/Hold.h): while it
            is on nothing leaves for a device and every held send counts as
            sent. `--hold` turns it on at start - a spare that runs the show
            beside a rehearsal and says nothing to anybody - and holds whatever
            the pair decides; otherwise the pair's seat turns it on and off
            (RD.6, RD.7). A BACKUP STARTS HOLDING (AGK): it waits for its main,
            and the connections to devices a console may allow one of are never
            opened by a machine that has not been told it sends. FIRST, so it
            outlives everything handed a pointer to it below; and Pd's
            [netsend] hook pointed at it for as long as this verb runs, declared
            before the patches' host so the patches have stopped before the
            hook lets go. */
        const auto forcedHold = args.containsOption ("--hold");
        wfg::pair::Hold machineHold { forcedHold || pairing.inForce.role == "backup" };
        const wfg::process::NetsendHold netsendHold { machineHold };

        if (machineHold.held())
            std::cout << "wfg: holding - nothing is sent to devices, and every held send counts as sent" << std::endl;

        wfg::Engine engine;
        wfg::tree::TouchTable touches;
        wfg::tree::MountTable mounts;

        /*  WHICH HOST OF A DEVICE THAT IS TWO MACHINES LEADS (namespace draft
            §208): said by the processor's own commands, read by the table
            (where a device is asked and sent to) and by the senders' gate
            (whose reports are heard), which is built again when one moved. */
        wfg::tree::MountLeaders mountLeaders;
        bool mountLeaderMoved = false;
        mounts.follow (&mountLeaders);
        wfg::tree::RawSender answers;   // a processor's answers (namespace draft §56); no socket but serve's
        answers.setHold (&machineHold);
        wfg::cue::RunTable runs;

        /*  WHO ASKS THE DISK WHERE A FILE IS (audit 2026-12-24, A7; namespace
            draft §188, BWW): a thread of its own, so that the Runner - at an
            arm, at the GO of a picture, reading ahead of the standby - reads an
            answer and never waits on a share that has stopped giving one.
            Before the Runner, which is handed it, and so let go of after it. */
        wfg::audio::MediaLocator mediaLocator;

        /*  What each DCA is trimming by tonight (PRD §3.28): not the show's, so
            beside the run table rather than in the document, and nought again
            every time a show opens. */
        wfg::cue::DcaTable dcas;
        wfg::cue::TakeTable takes;

        /*  Runs draw from their own registry rather than the document's.
            A run is not an object in the show - it is what the machine is
            doing - and the identifier it draws is written into the log as
            the argument the caller left out, so a replay re-supplies it
            rather than having to draw the same number again. */
        auto runIds = wfg::doc::IdRegistry::withSystemEntropy();

        wfg::cue::Focus focus;
        /*  The Runner with no Player until something gives it one. That is a
            complete configuration, not a degraded one: `wfg replay` and
            `wfg tree` have no audio side at all and must still create runs,
            advance standby and produce the same log. */
        wfg::cue::Runner runner { document, runs, runIds, focus };
        runner.setDcas (&dcas);
        runner.setTakes (&takes);

        /*  A LANE BEING RECORDED FROM A FADER (namespace draft §20.9): tonight's,
            moved by `lane.*` and read by the Runner's hook and the tree. */
        wfg::cue::LaneTable lanes;
        runner.setLanes (&lanes);
        wfg::cue::CurveTable curveTable;
        runner.setCurves (&curveTable);

        /*  A TEXT CUE'S FIELDS (namespace draft 61, AKM): tonight's values,
            written through their own door and read by the Runner and the tree. */
        wfg::cue::TextFields textFields;
        runner.setTextFields (&textFields);

        /*  THE SPACEMOUSE (namespace draft 45, O.11): read by a thread of its
            own, opened only while a curve with a movement is armed. Serve only:
            a replay has no puck, and its pushes are `curve.ride` records. */
        wfg::surface::SpaceMouse spaceMouse;

        /*  THE STREAM DECKS (namespace draft §95): read and drawn by a thread of
            their own, opened only while the show declares a surface on one.
            Serve only: a replay has no deck, and its presses are commands. */
        wfg::surface::StreamDecks streamDecks;

        /*  The touch table, for the fader edges (PRD 3.9a): a fader-start
            counts only from a fader released at the bottom, and released is
            what this table knows. Serve only - a replay runs no hooks, and the
            edges it would read are records in its log. */
        runner.setTouches (&touches);
        wfg::audio::AudioState audioState;

        /*  THE OUTBOUND SIDE OF A MOUNT, which is what stops it being a stub.

            It is declared here, before the socket exists, because the command
            handler below has to capture it and `wfg serve` cannot open its port
            until the OSCQuery namespace is built - and the namespace needs the
            engine, which needs the commands. setSocket closes that loop further
            down; until it is called this sender queues, coalesces and reports
            exactly as it will afterwards, and sends nothing. */
        /*  THE SHOW'S SERIAL PORTS (namespace draft §51, ACR; PC.10), each
            opened on a thread of its own as the show declares it, and opened
            again, closed or left alone as edits come. Serve only: a replay
            opens no port and reads what they said from the log. Before the
            sender, which hands a device on a SLIP port its packets (PC.11) and
            so must not outlive it. */
        wfg::serial::SerialTable serialPorts;

        /*  AND THE CONNECTIONS TO DEVICES (namespace draft §57, AFJ; DP.6): the
            same table opening TCP links, keyed by the device whose transport
            is tcp, so an Eos on 3032 is kept open, read, written and opened
            again as an Arduino's port is. Before the sender, as the ports
            are, and for the same reason. */
        wfg::serial::SerialTable links { wfg::serial::openTcpLink };
        serialPorts.setHold (&machineHold);
        links.setHold (&machineHold);

        /*  AND A DEVICE'S OWN DATAGRAM SOCKET (namespace draft §124, BES): a
            Sennheiser receiver answers JSON to the port it was asked from,
            which the one OSC socket cannot read. Held as the connections are:
            the subscription is a send. */
        wfg::serial::SerialTable datagramLinks { wfg::serial::openUdpLink };
        datagramLinks.setHold (&machineHold);

        /*  AND THE BASE STATIONS OVER HTTPS (namespace draft §124, BET): a
            worker each, its TLS connections its own. Held as the connections
            are: a held machine opens none, so asks nothing and sends no login. */
        wfg::net::SscV2Table sscV2;
        sscV2.setHold (&machineHold);

        /*  AND THE DEVICES ON MQTT BROKERS (namespace draft §67, ANE, ANH;
            MQ.3): a third table, its links cut by MQTT's own framing, and a
            session per device on the tick thread speaking the protocol over
            it. NO HOLD on this table: a held machine stays connected and
            subscribed - what arrives is the show's input, as a serial port's
            lines are (AGH) - and the CONNECT, SUBSCRIBE and PINGREQ that keep
            it so must go out; what the show publishes is held before it
            reaches here, by the sender (AGG). */
        /*  GO.DOT'S OWN BROKER (namespace draft §67, AND, ANG; MQ.5), before
            the table whose local links hold its clients - destroyed after it,
            so a link never outlives the hub it reads. On and off by the show's
            rows, the port overridden on this machine by --mqtt-port. */
        wfg::mqtt::Broker broker;
        const auto requestedMqtt = args.containsOption ("--mqtt-port")
                                     ? args.getValueForOption ("--mqtt-port").getIntValue()
                                     : 0;
        bool brokerOnNow = false;
        int brokerPortNow = 0;
        std::string brokerLoginNow;
        /*  WAITED FOR AS THE SHOW OPENS, NEVER ON A TICK (audit 2026-12-24,
            A19; namespace draft §190, BXA): stopping the broker waits for its
            listener and its clients, a fifth of a second, and an edit of its
            rows did that on the tick. At the open the links below want it
            listening when they are first opened, and nothing ticks yet; from
            then on the wish is left to the broker's own thread. */
        const auto reconcileBroker = [&broker, &document, &requestedMqtt, &brokerOnNow, &brokerPortNow, &brokerLoginNow]
                                     (bool waitedFor)
        {
            const bool on = document.getAttribute ("/godot/network/broker").value_or (std::string ("false")) == "true";
            const auto rowPort = static_cast<int> (wfg::osc::parseDouble (document.getAttribute ("/godot/network/brokerPort")
                                                                            .value_or (std::string ("1883"))).value_or (1883.0));
            const auto port = requestedMqtt > 0 ? requestedMqtt : rowPort;
            const auto login = document.getAttribute ("/godot/network/brokerLogin").value_or (std::string {});

            if (on == brokerOnNow && port == brokerPortNow && login == brokerLoginNow)
                return;

            brokerOnNow = on;
            brokerPortNow = port;
            brokerLoginNow = login;

            if (! waitedFor)
            {
                broker.want (on, port, login);
                return;
            }

            if (! on)
            {
                broker.stop();
                return;
            }

            if (! broker.start (port, login))
                std::cerr << "wfg serve: the MQTT broker cannot listen on port " << port
                          << " - " << broker.stateNow().problem << std::endl;
        };

        /*  The opener: a word for the broker in this process, else a host
            and a port over TCP. */
        const auto openMqttLink = [&broker] (const std::string& where, int baud, std::string& problem)
                                    -> std::unique_ptr<wfg::serial::Link>
        {
            if (where == "broker")
                return broker.localLink (problem);
            return wfg::serial::openTcpLink (where, baud, problem);
        };
        wfg::serial::SerialTable mqttLinks { openMqttLink };
        std::map<std::string, wfg::mqtt::Session> mqttSessions;
        const auto mqttMachine = juce::SystemStats::getComputerName().toStdString();
        const auto reconcileMqtt = [&mqttLinks, &mqttSessions, &document, &mqttMachine]
        {
            std::vector<wfg::serial::Wanted> wantedLinks;
            std::vector<std::string> kept;

            for (auto& [wantedLink, wantedSession] : mqttWantedOf (document, mqttMachine))
            {
                kept.push_back (wantedSession.id);
                wantedLinks.push_back (wantedLink);

                if (const auto found = mqttSessions.find (wantedSession.id); found != mqttSessions.end())
                    found->second.want (wantedSession);
                else
                    mqttSessions.emplace (wantedSession.id, wfg::mqtt::Session (wantedSession));
            }

            for (auto at = mqttSessions.begin(); at != mqttSessions.end();)
                at = std::find (kept.begin(), kept.end(), at->first) == kept.end() ? mqttSessions.erase (at) : std::next (at);

            mqttLinks.reconcile (wantedLinks);
        };

        /*  WHAT THE CONNECTIONS ARE TOLD TO BE, AND WHETHER THE HOLD WAS ON
            WHEN THEY WERE (RD.1, AGW): a held machine keeps them closed - a
            console that takes one session gives it to the machine that sends,
            and a login (the line wire's greeting) is a send - and opens them
            again as the show declares them once the hold lets go. Serial ports
            are this machine's own hardware and stay open; only what is written
            to them is held. */
        bool linksReconciledHeld = false;
        const auto reconcileLinks = [&links, &datagramLinks, &sscV2, &document, &mounts, &machineHold, &linksReconciledHeld]
        {
            linksReconciledHeld = machineHold.held();
            links.reconcile (linksReconciledHeld ? std::vector<wfg::serial::Wanted> {} : linkWantedOf (document));
            datagramLinks.reconcile (linksReconciledHeld ? std::vector<wfg::serial::Wanted> {}
                                                         : datagramWantedOf (document, mounts));
            sscV2.reconcile (linksReconciledHeld ? std::vector<wfg::net::SscV2Wanted> {} : sscV2WantedOf (document, mounts));
        };

        /*  AND WHAT A MIDI CONSOLE SAYS BACK (namespace draft §57, AFL; DP.10):
            its echoes decoded by the shapes its nodes declared, learned again
            whenever the mount table changes shape, fed from the link's raw
            packets on the tick and from a MIDI port's input on its own thread. */
        wfg::tree::MidiEchoes echoes;
        std::uint64_t echoesLearnedAt = 0;
        auto echoPorts = std::make_shared<const std::map<std::string, std::vector<std::string>>>();
        std::mutex echoPortsGuard;

        /*  THE DEVICE PRESETS beside the binary (namespace draft §57, AFN), read
            once at start: what the Network tab's ADD menu offers, and what
            mount.createFromPreset copies into the show. Serve only: a replay
            makes no device and a tree dump offers none. */
        wfg::tree::PresetTable presets;

        /*  THE QUICK READ (DP.11): twenty-four files, twenty megabytes of them,
            took the Debug binary fifteen seconds to read whole into nodes, and
            serve was that long coming up; read on a thread of its own instead,
            the parsing starved the tick through the Debug heap's one lock. The
            rows want the files' heads, which the quick read walks in a moment;
            the whole read stays the gate's. */
        presets.scanQuickly (presetsFolder (args, "--presets").getFullPathName().toStdString(),
                             userPresetsFolder (args).getFullPathName().toStdString());

        /*  AND YOUR FOLDER READ AGAIN WHEN ASKED (namespace draft §76, ARZ), on
            a thread of its own; the tick takes what it read. */
        wfg::tree::PresetScanner presetScanner;
        presetScanner.setFolder (userPresetsFolder (args).getFullPathName().toStdString());
        std::uint64_t presetStatusSeen = 0;

        /*  OSCQUERY SERVERS FOUND ON THE NETWORK (namespace draft §76, ARU,
            ASA): multicast DNS on 5353, shared with the system's responder,
            started once the HTTP port is known so this Go.dot leaves itself
            out. `--no-mdns` asks nobody - every black-box driver passes it
            unless it is about discovery; `--mdns-port=0` binds a port of the
            system's choosing and joins no group, and `--mdns-peer=<host:port>`
            (several, comma-separated) names responders asked directly: a test
            touches no part of the network's 5353. */
        wfg::oscquery::Discovery discovery;
        wfg::oscquery::Discovery::Options discoveryOptions;
        const auto discoveryOff = args.containsOption ("--no-mdns");
        std::uint64_t discoverySeen = 0;

        /*  WHAT BECAME OF THE LAST PICK (ARX): written by mount.discovered on
            the tick, read beside the discovery's own problem on the next. */
        std::string discoveryPick;
        std::string discoveryPickSeen;

        if (args.containsOption ("--mdns-port"))
            discoveryOptions.port = args.getValueForOption ("--mdns-port").getIntValue();

        if (args.containsOption ("--mdns-peer"))
            for (const auto& peer : juce::StringArray::fromTokens (args.getValueForOption ("--mdns-peer"), ",", {}))
                if (peer.containsChar (':'))
                    discoveryOptions.peers.emplace_back (peer.upToLastOccurrenceOf (":", false, false).trim().toStdString(),
                                                         peer.fromLastOccurrenceOf (":", false, false).getIntValue());

        wfg::tree::MountSender sender;
        sender.setHold (&machineHold);
        sender.setSerialSink ([&serialPorts] (const std::string& port, const std::vector<std::uint8_t>& packet)
                              {
                                  return serialPorts.sendPacket (port, packet);
                              });
        sender.setLinkSink ([&links, &datagramLinks, &sscV2, &mqttLinks, &mqttSessions] (const std::string& mountId, const std::vector<std::uint8_t>& packet)
                            {
                                //  A datagram of its own, for a device on the ssc wire (§124, BES).
                                if (datagramLinks.sendPacket (mountId, packet))
                                    return true;

                                //  A request to a base station's worker, on the sscv2 wire (§124, BET).
                                if (sscV2.request (mountId, std::string (packet.begin(), packet.end())))
                                    return true;

                                /*  A packet to a link cut by packets; a line to one
                                    reading lines - the rcp wire (DP.7) - its newline
                                    added by the table. Exactly one of the two takes
                                    it, by the link's framing. */
                                if (links.sendPacket (mountId, packet)
                                      || links.send (mountId, std::string (packet.begin(), packet.end())))
                                    return true;

                                /*  OR A PUBLISH TO A BROKER (namespace draft §67,
                                    MQ.4): down the mqtt table's link, and only once
                                    its session is connected - a publish before the
                                    CONNACK is what gets a client dropped. Not
                                    connected, the run fails as to a closed link. */
                                const auto found = mqttSessions.find (mountId);
                                return found != mqttSessions.end() && found->second.connected()
                                    && mqttLinks.sendPacket (mountId, packet);
                            });

        /*  AND THE THREAD THAT ASKS. A verified cue reads a value back off the
            target's own OSCQuery server, which is an HTTP exchange with a
            deadline on it - seconds, when a device has gone away. The tick
            thread cannot wait for that, so it does not: the question goes to
            this thread and the answer comes back as a `mount.readback` command,
            applied and logged like everything else the machine learns. */
        wfg::tree::MountProbe probe { engine };
        probe.setHold (&machineHold);

        /*  AND WHAT FETCHES A PROCESSOR'S DESCRIPTION when it declares itself
            (namespace draft §56, AEM): the probe's shape, a GET off the tick
            thread, the answer back as `mount.described`. Serve only. */
        wfg::tree::MountFetcher fetcher { engine };
        fetcher.setHold (&machineHold);

        /*  THE MACHINE'S CATALOGUE CACHE, declared here because the FX door
            below asks it whether a parameter exists (Phase 9a); filled for
            the show's set once the tree is wired, further down. */
        wfg::plugin::CatalogueStore catalogues {
            engineCacheFolder().getChildFile ("plugins").getChildFile ("catalogue")
                .getFullPathName().toStdString() };

        /*  AND WHAT THIS MACHINE'S SCAN FOUND, read from known.xml now,
            whatever the audio turns out to be (2026-09-26): it used to be read
            off the hosted engine alone, so a show served on a real interface
            offered nothing in its Plugins tab. A file read and nothing more. */
        wfg::plugin::KnownList knownList;
        knownList.set (wfg::plugin::knownPlugins (engineCacheFolder().getFullPathName().toStdString()),
                       wfg::plugin::skippedPlugins (engineCacheFolder().getFullPathName().toStdString()));

        /*  THE SURFACES' RUNTIME STATE, declared here rather than beside the
            bridge further down because `surface.aim` writes it and is
            registered below (2026-09-25). The bridge fills the rest of it. */
        wfg::surface::SurfaceTable surfaceTable;

        /*  WHAT A LOCKED SHOW IS RIDING LIVE - a cue's EQ and sends, the
            author's decision of 2026-09-25 - declared before the doors that
            write it and handed to the Runner and the tree below. */
        wfg::cue::LiveEdits liveEdits;

        wfg::doc::registerDocumentCommands (
            engine.commands(), document,
            [&mounts, &sender] (const std::string& address, const wfg::osc::Values& values)
            {
                /*  A WRITE TO SOMEBODY ELSE'S NODE, arriving through the same
                    command as a write to one of ours (PRD 4.11) - one named
                    action, one log record, one refusal vocabulary, whether the
                    address turns out to be a cue's level or a console's fader.

                    Two things happen and they are separate on purpose: the
                    value lands in the mount table, which is what a client reads
                    back and what a replay reproduces; and it is queued for the
                    end of this tick, which is what the other box hears. */
                /*  AND NOTHING IS QUEUED FOR A DEVICE SWITCHED OFF (2026-10-03,
                    Doh! D3, namespace draft §24.13): the tree takes the value,
                    the wire does not - a cue's own write never went out to a
                    device with its `tx` off, and a client's write, a scene's
                    restore and Doh!'s put-back now keep the same promise. */
                const auto written = wfg::tree::writeToDevice (mounts, sender, address, values);

                if (! written.ok)
                    return wfg::Outcome::rejected (written.reason);

                /*  Logged AS APPLIED, so the record carries the values that
                    actually landed rather than the ones that were offered - an
                    integer 1 written to a float node is `f:1` in the log, and a
                    replay puts the same bytes on the wire. Every one of them,
                    for a node of several (namespace draft §45). */
                std::vector<wfg::osc::Value> applied { wfg::osc::Value::string (address) };
                applied.insert (applied.end(), written.values.begin(), written.values.end());
                return wfg::Outcome::ok (std::move (applied));
            },
            /*  A RIDE ON A LIVE ROW (Phase 6): a strip's fader on the run it
                holds, or a DCA's. What a hand is doing tonight, so answered in
                front of the document, which cannot hold it. */
            /*  AND A CUE'S INSERT PARAMETER, through the document (Phase 9a,
                PR 9a.8): the p<n> nodes rewrite the cue's values row, so the
                lock, the transaction and the coalescing apply. The two doors
                as one: a live row is answered first, in front of the
                document; an FX parameter through it. */
            /*  AND UNDER THE LOCK, A CUE'S EQ AND SENDS, ridden live in front
                of the document that would refuse them (2026-09-25) - and its
                plugins' parameters, held by the FX door (2026-09-26). AND
                FIRST A TEXT CUE'S FIELD (namespace draft 61, AKM): tonight's,
                accepted under the lock, never the document's. */
            wfg::cue::eitherOf (wfg::cue::textFieldWriteFor (textFields),
                                wfg::cue::eitherOf (wfg::cue::liveWriteFor (runs, dcas, document, &takes, &lanes),
                                wfg::cue::eitherOf (wfg::cue::liveEditFor (liveEdits, document),
                                                    wfg::cue::eitherOf (wfg::cue::fxWriteFor (document, &catalogues, &liveEdits),
                                                                        wfg::cue::fadeMoveWriteFor (document, &catalogues))))),
            wfg::cue::liveSendFor (liveEdits, document),
            /*  AND ONE GESTURE OVER SEVERAL ADDRESSES, all or none (namespace
                draft §30.11): `node.setMany` refuses a hand's ride and puts
                the live layer back when a later pair of its set is refused. */
            wfg::cue::liveSideFor (liveEdits));

        wfg::cue::registerCueCommands (engine.commands(), document, focus, &liveEdits);
        wfg::surface::registerSurfaceCommands (engine.commands(), document, surfaceTable, &streamDecks);
        wfg::cue::registerLiveCommands (engine.commands(), document, liveEdits);
        runner.setLiveEdits (&liveEdits);
        runner.setLiveEditsForSeat (&liveEdits);
        wfg::cue::registerRunCommands (engine.commands(), runs, [&audioState] { wfg::audio::stopOutputTest (audioState); });
        wfg::cue::registerTakeCommands (engine.commands(), takes, runs, document, &runner.runNames());

        /*  THE SANDBOX'S TABLE AND ITS TWO COMMANDS (Phase 9a, §17.3). The
            restart reaches the audio host once there is one - the hook is
            filled in where the graph is built - and answers with a sentence
            until then. What the proxies need from outside is gathered here
            too, and handed to whichever driver builds the graph. */
        wfg::plugin::PluginTable pluginTable;
        std::function<bool (const std::string&, std::string&)> restartPlugin;

        /*  And the runner sends a cue's inserts by the graph's slots, which
            the audio host writes into this table when it builds (2026-09-26). */
        runner.setPlugins (&pluginTable);
        runner.setCatalogues (&catalogues);

        /*  THE APP'S PLUGIN SCAN (2026-09-26, the author's decision): the
            command line's own scan run as a child (plugin/ScanJob.h), on the
            message thread, reporting into a table the tree publishes. When it
            is over the machine's list is read again from known.xml, any entry
            of the set that read `missing` is asked again - a scan may just
            have found it - and `plugin.scanned` ends the scan in the log. The
            graph's own entries are the audio host's, filled in where it is
            built. */
        wfg::plugin::ScanTable scanTable;
        std::function<void()> startMissingPlugins;
        wfg::plugin::ScanJob::Launch scanLaunch;
        scanLaunch.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                                    .getFullPathName().toStdString();

        wfg::plugin::ScanJob scanJob {
            engineCacheFolder().getFullPathName().toStdString(), scanLaunch, scanTable,
            [&engine, &knownList, &startMissingPlugins] (int found, int skipped, const std::string& problem)
            {
                const auto storage = engineCacheFolder().getFullPathName().toStdString();
                knownList.set (wfg::plugin::knownPlugins (storage), wfg::plugin::skippedPlugins (storage));

                if (startMissingPlugins)
                    startMissingPlugins();

                engine.submit (wfg::origin::engine, "plugin.scanned",
                               { wfg::osc::Value::int32 (found), wfg::osc::Value::int32 (skipped),
                                 wfg::osc::Value::string (problem) });
            } };

        {
            wfg::plugin::PluginCommandHooks hooks;
            hooks.restart = [&restartPlugin] (const std::string& id, std::string& problem)
            {
                if (restartPlugin)
                    return restartPlugin (id, problem);

                problem = "no audio graph holds the plugin tonight";
                return false;
            };
            hooks.knows = wfg::plugin::pluginKnownBy (document);
            hooks.locked = wfg::plugin::showLockedBy (document);
            hooks.scans = &scanTable;

            /*  Applied on the tick thread; launched on the message thread,
                which is where the job and its timer live. */
            hooks.scan = [&scanJob] (const std::string& formatWord, const std::string& retryFile,
                                     const std::string& folder)
            {
                juce::MessageManager::callAsync ([&scanJob, formatWord, retryFile, folder]
                {
                    scanJob.start (formatWord, retryFile, folder);
                });
            };
            wfg::plugin::registerPluginCommands (engine.commands(), pluginTable, std::move (hooks));
        }

        /*  EVERY FIELD FILLED HERE, before any driver is handed a copy: the
            device path takes its copy a few hundred lines down, long before
            the tree is wired, and a field set afterwards never reached it -
            which is how children on a real interface came to report their
            catalogues into nothing (found 2026-09-26). The children report
            into the machine's catalogue cache (PR 9a.7) and make their
            plugins from the same list the tree publishes. */
        wfg::audio::ProxyServices proxyServices;
        proxyServices.table = &pluginTable;
        proxyServices.catalogues = &catalogues;
        proxyServices.describe = [&knownList] (const std::string& identifier)
        {
            return knownList.describe (identifier);
        };
        proxyServices.onFailed = [&engine] (const std::string& id, const std::string& problem)
        {
            /*  ONE record per failure, never per miss: the queue is finite
                and a miss is a number, not an event. */
            engine.submit (wfg::origin::engine, "plugin.failed",
                           { wfg::osc::Value::string (id), wfg::osc::Value::string (problem) });
        };
        proxyServices.onLate = [&engine] (const std::string& id, std::uint32_t blocks, const std::string& words)
        {
            /*  AND TWO a spell of late blocks (namespace draft §139, BHE): one
                when it begins, one when two seconds have gone by without
                another - the count as it stands, so the log of an evening
                says which plugin did not keep up, and when. */
            engine.submit (wfg::origin::engine, "plugin.late",
                           { wfg::osc::Value::string (id),
                             wfg::osc::Value::int32 (static_cast<std::int32_t> (std::min<std::uint32_t> (blocks, 0x7fffffffu))),
                             wfg::osc::Value::string (words) });
        };
        proxyServices.onLateNote = [&engine] (const std::string& note)
        {
            /*  AND WHY, once the spell is over (namespace draft §148): a note
                beside the record, which a replay passes over - how long the
                plugin's thread kept a buffer waiting and how long the plugin
                then took, so the next reading of a log says which it was. */
            engine.log().note (note);
        };
        wfg::cue::registerGoCommands (engine.commands(), engine, runner, document, focus);
        wfg::cue::registerLaneCommands (engine.commands(), engine, runner, document, lanes);
        wfg::cue::registerCurveCommands (engine.commands(), engine, runner, document, curveTable, &spaceMouse);
        wfg::tree::registerTreeCommands (engine.commands(), touches);
        /*  WHERE THE WINDOW WOULD PUT A NEW CUE (namespace draft §92): written on
            the message thread when its pick or its list changes, read by a
            capture on the tick thread under a lock held for a copy. */
        struct WindowPlace
        {
            std::mutex lock;
            wfg::tree::HandsPlace place;
        };

        WindowPlace windowPlace;

        wfg::tree::registerAuthoringCommands (engine.commands(), document, answers,
                                               [&fetcher, &target] (const std::string& mountId, const std::string& host,
                                                                    int queryPort, const std::string& prefix)
                                               { fetcher.fetch ({ mountId, host, queryPort, prefix, target }); },
                                               [&windowPlace]
                                               {
                                                   const std::lock_guard<std::mutex> hold { windowPlace.lock };
                                                   return windowPlace.place;
                                               },
                                               { &mountLeaders,
                                                 [&mounts, &mountLeaderMoved] (const std::string& mountId)
                                                 {
                                                     mounts.leaderMoved (mountId);
                                                     mountLeaderMoved = true;
                                                 } });
        wfg::tree::registerMountCommands (engine.commands(), document, mounts, target);
        wfg::tree::registerDescriptionCommands (engine.commands(), document, mounts, target, answers, &mountLeaders);
        wfg::tree::registerPresetCommands (engine.commands(), document, mounts, target, &presets,
                                           { [&presetScanner] { presetScanner.rescan(); },
                                             [&presetScanner] (wfg::tree::PresetSave job)
                                             { presetScanner.save (std::move (job)); },
                                             [&presetScanner] (wfg::tree::PresetKeep job)
                                             { presetScanner.keep (std::move (job)); } });
        wfg::tree::registerDiscoveryCommands (engine.commands(), document, mounts, target,
                                              { [&discovery] { discovery.browse(); },
                                                [&fetcher, &target] (const std::string& mountId, const std::string& host,
                                                                     int queryPort, const std::string& named)
                                                { fetcher.discover ({ mountId, host, queryPort, named, target }); },
                                                [&discoveryPick] (const std::string& problem) { discoveryPick = problem; } });
        wfg::doc::registerBundleCommands (engine.commands(), document, session, writer);
        wfg::audio::registerAudioCommands (engine.commands(), audioState);
        wfg::audio::registerAudioSettingsCommands (engine, document, runner, runs, audioState);

        /*  THE MACHINE'S PAIRING (RD.4): its three commands and the report of
            its file, on the settings read at start; the file is written by the
            pump made beside the audio settings' (below, `pairSaves`). */
        wfg::pair::registerPairCommands (engine.commands(), pairing);

        /*  RD.10's (namespace draft §58, AFU, AFY): a follow that begins
            forgets this machine's own undo steps, as a replay does at the same
            record; and `pair.adoptShow` is refused while a cue runs here - one
            started and not ended, never what the horizon only made ready. Its
            act is set beside the link below, where the leader's show is held. */
        pairing.followBegins = [&document] { document.clearHistory(); };
        pairing.busyNow = [&runs]
        {
            for (const auto& run : runs.current())
                if (! run.isFinished() && run.state != wfg::cue::runState::preparing && run.prepare.empty())
                    return true;

            return false;
        };

        /*  ONE APPLIED COMMAND, ONE UNDO TRANSACTION, opened here and nowhere
            else - so a command added next year is on the stack without knowing
            the stack exists (namespace draft §14.9).

            THE SAME LINE IS IN THE REPLAY VERB, and it has to be. What a replay
            compares is records, so a replay running no hook reproduces every
            fixture there is and diverges only where coalescing mattered: a log
            of thousands of drags, and a failure nobody would think to look for
            here. */
        /*  The rule itself is one function, which the replay verb's hook and
            every test that wants this undo call too (cue/UndoStep.h): a ride
            opens nothing (§14.9's reserved domain); what is this machine's
            opens nothing, ends no drag and lands on no open step (RD.3, AGC);
            the engine's own record opens a step only at its first write to
            the show, so a sound reported ready on one machine of a pair and a
            tick later on the other ends nobody's drag (RD.6); everything else
            is a transaction, or joins the one open. */
        engine.setBeforeApply ([&document, &liveEdits, &touches] (const wfg::Command& appliedCommand,
                                            const wfg::Event& submitted,
                                            const std::vector<wfg::osc::Value>& coerced,
                                            std::int64_t tickIndex)
                               {
                                   wfg::cue::beginUndoStep (document, &liveEdits, appliedCommand,
                                                            submitted, coerced, tickIndex, &touches);
                               });

        //  And its other end: an agent's step is whole when its command is (§159, BNY).
        engine.setAfterApply ([&document] { document.endCommand(); });

        runner.setMounts (&mounts, &sender, &probe);
        runner.setHold (&machineHold);

        /*  THE PROCESS CUES' PATCHES (namespace draft §51): a Pure Data instance
            per running process cue, each on a thread of its own, its patch
            written to the engine's cache to be opened, finding abstractions in
            Go.dot's own `pd` folder - beside the binary, or in the bundle's
            Resources on macOS - and in the show's folder. Serve only: a replay
            runs no patch, and what a patch made Go.dot do is in the log. */
        const auto patchSearchPaths = [&path]
        {
            std::vector<std::string> folders;
            const auto program = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
            for (const auto& folder : { program.getChildFile ("pd"),
                                        program.getSiblingFile ("Resources").getChildFile ("pd") })
                if (folder.isDirectory())
                    folders.push_back (folder.getFullPathName().toStdString());

            folders.push_back (juce::File (path).getFullPathName().toStdString());
            return folders;
        }();

        wfg::process::ProcessHost processes ([&patchSearchPaths]
        {
            wfg::process::ProcessHost::Settings settings;
            settings.cacheFolder = engineCacheFolder().getChildFile ("process").getFullPathName().toStdString();
            settings.searchPaths = patchSearchPaths;
            return settings;
        }());
        runner.setProcesses (&processes);
        wfg::process::MidiInbox processMidi;
        runner.setProcessMidi (&processMidi);

        //  The serial ports, opened as the show declares them (declared above).
        serialPorts.reconcile (serialWantedOf (document));
        reconcileLinks();
        reconcileBroker (true);
        reconcileMqtt();
        runner.setSerialPorts (&serialPorts);
        sender.setMounts (&mounts);

        for (const auto& problem : wfg::tree::loadAllMountsFromBundle (document, mounts, target))
            std::cerr << "    " << problem << std::endl;

        /*  HOW LONG EVERY MEDIA FILE IS, read once, here, on the thread that
            opened the show - before the first snapshot is published and long
            before any audio exists. §3.13's solver cannot answer "is this cue
            still playing" without a duration, and nothing in Go.dot has ever
            known one. The log header below writes the same numbers down.

            It outlives `parameters` because it is declared before it; the tree
            only borrows it.

            A `MediaInfo` since PR 5.6, so that the analyser below has somewhere
            to put a file's hash and pyramid - but what the tree and the runner
            are handed is `durations()`, one address for this object's whole
            life, into numbers nothing changes after this line. The slot
            analysis decides whether to rebuild, every publish, by comparing
            that address (`audio/MediaInfo.h`). Not const since PR 5.7: the
            analyser publishes into its other half. */
        const auto mediaFolder = target.isDirectory()
                                   ? target.getChildFile ("media").getFullPathName().toStdString()
                                   : std::string();

        wfg::audio::MediaInfo mediaInfo { document, mediaFolder };

        //  The locator's folder, the one the Runner is given where there is an audio side (A7).
        mediaLocator.setFolder (mediaFolder);
        runner.setMediaLocator (&mediaLocator);

        /*  AND WHAT EACH OF THOSE FILES SOUNDS LIKE, worked out on a thread of
            its own (PR 5.7, namespace draft §14.12). Declared here, after the
            table it publishes into, so it is destroyed - and stopped - before
            that table is; started with the other workers, after the first
            publish, so show load never waits for a hash. It produces no record
            and no command: a pyramid is arithmetic over bytes that already
            exist, and nothing a replay could need. */
        wfg::audio::MediaAnalyser analyser { mediaInfo, mediaFolder };

        /*  AND THE FONTS THE SHOW CARRIES (namespace draft §62): its fonts/
            folder and the one around it, read now, and read again after each
            of the fonts.* commands - which the shelf does on a thread of its
            own, never the tick's. */
        wfg::video::FontShelf fontShelf { target.isDirectory() ? target : juce::File(),
                                          wfg::video::installed::filesOfFamily };

        /*  AND THE RENDERS OF THE OPEN EDITS (namespace draft §55, ADM): what
            a sound cue cut into sections plays until it is frozen, made on a
            thread of its own after every change; a freeze's bounce too, which
            then becomes `media.frozen`, the document's swap, in the log like
            any other edit. Declared here for the analyser's reason. */
        wfg::audio::EditRenderer renderer { mediaInfo, mediaFolder };

        /*  THE OPEN EDITS, as jobs: every sound cue - and every movie cue, and
            the sound cut in step with it (§55.5) - whose sections are live and
            not the whole file as recorded. Walked at open and after every
            show edit, as the analyser is handed the files the show names. */
        const auto openEditJobs = [&document, &mediaInfo]
        {
            std::vector<wfg::audio::RenderJob> jobs;
            const auto lengths = mediaInfo.durations();

            std::function<void (const juce::ValueTree&)> visit = [&] (const juce::ValueTree& node)
            {
                if (document.hasOpenEdit (node))
                {
                    const auto file = node["file"].toString().toStdString();
                    const auto sections = wfg::cue::sectionsIn (node);
                    const auto known = lengths->find (file);
                    const auto identity = known != lengths->end() && wfg::doc::isIdentityEdit (sections, known->second);

                    if (! file.empty() && ! identity)
                        jobs.push_back ({ node["id"].toString().toStdString(), file, sections });
                }

                for (const auto& child : node)
                    visit (child);
            };

            visit (document.root());
            return jobs;
        };

        /*  The runner follows what the renderer has made, a snapshot a tick. */
        runner.setEditRenders ([&renderer] { return renderer.snapshot(); });

        wfg::tree::ParameterTree parameters { document, engine.commands(), mounts, runs };

        /*  AND THE OTHER HALF OF THE SAME OBJECT, for `run/timbre` and
            `cue/<id>/hash` (PR 5.8, §14.5): the records the analyser publishes
            late, read through one snapshot per publish. The durations above
            stay a separate pointer on purpose: the slot analysis caches on
            that address. */
        parameters.setMediaInfo (&mediaInfo);
        parameters.setListState (&runner.listState());
        /*  THE OWNER AND NOT THE MAP. A length learned after the show opened
            swaps it, so both of these ask for it where they use it. */
        runner.setMediaInfo (&mediaInfo);

        wfg::tree::EngineState state;
        state.version = WFG_VERSION;
        state.documentPath = target.getFullPathName().toStdString();
        state.documentName = target.getFileNameWithoutExtension().toStdString();
        state.documentDirty = wfg::doc::isDirty (document, session);
        state.presetsFolder = presetScanner.folder();

        /*  WHAT HOLDS THIS COMPUTER BACK, asked of the system once a second
            on this thread (namespace draft §108) and read by the tick thread
            into the state above: two atomics between them. Declared with the
            state, so it lives as long as what reads it. */
        struct PowerWatch final : juce::Timer
        {
            PowerWatch() { timerCallback(); startTimer (1000); }
            ~PowerWatch() override { stopTimer(); }

            void timerCallback() override
            {
                const auto power = wfg::app::readMachinePower();
                lowPower.store (power.lowPowerMode, std::memory_order_relaxed);
                cappedBy.store (static_cast<int> (power.cappedBy), std::memory_order_relaxed);
                onBattery.store (power.onBattery, std::memory_order_relaxed);
                thermal.store (static_cast<int> (power.thermal), std::memory_order_relaxed);
            }

            std::atomic<bool> lowPower { false };
            std::atomic<int> cappedBy { 0 };
            std::atomic<bool> onBattery { false };
            std::atomic<int> thermal { 0 };
        } powerWatch;

        /*  In the FIRST snapshot and not only from the first tick on, because
            the first snapshot is what a client reads the moment the port
            opens - and a client that reads "nothing to recover" at connect and
            "recovery available" twenty milliseconds later has been shown a
            flicker rather than an answer. */
        state.documentRecovery = wfg::doc::hasRecoveryOffer (session);
        state.documentWriteError = session.writeError;

        //  And whether this machine sends to devices, in the first snapshot too (RD.1).
        state.pairSending = ! machineHold.held();

        /*  And which machine it is (RD.4), copied again only on a tick a
            pairing command moved it - a string and a list, never every tick. */
        state.pairSettings = pairing.inForce;
        auto pairingPublished = pairing.revision;

        /*  THE CLOCK IS CHECKED AND THE TREE PUBLISHED BEFORE ANY SOCKET OPENS,
            and the order is load-bearing rather than tidy.

            Published after the server had started, there was a window - short,
            but a black-box driver hit it on its first request - in which
            `GET /` returned 404 from a process that had already printed its
            port. An empty tree is indistinguishable from a wrong address, so a
            client's honest reaction is to conclude the node does not exist.

            The rate is validated here for the same reason: refusing 44101 Hz
            before anything binds means the failure is a message on stderr and
            an exit code, rather than a server that answers for a while and then
            stops. */
        auto selectedAudio = wfg::audio::audioSettingsOf (document);
        const auto onDevice = args.containsOption ("--device") || (selectedAudio.enabled && ! hosted);

        /*  THE CAPTURE (RD.9b), made before either driver so it outlives both:
            the device's callback and the hosted pump write into it until they
            stop, and it is stopped after them. Nothing to listen to without an
            interface - the dummy clock has no inputs - so that is refused. */
        std::unique_ptr<wfg::audio::InputCapture> capture;

        if (! capturePath.empty())
        {
            if (! onDevice && ! hosted)
            {
                std::cerr << "wfg serve: --capture needs inputs to listen to: --device, or --hosted with --input-wav"
                          << std::endl;
                return 2;
            }

            capture = std::make_unique<wfg::audio::InputCapture> (captureSettings);
        }

        /*  Said once the interface is up, or the start stopped: a capture
            asked for and not taken is the command line's mistake. */
        const auto captureTaken = [&capture]
        {
            if (capture == nullptr)
                return true;

            if (! capture->isPrepared())
            {
                std::cerr << "wfg serve: --capture: " << capture->lastError() << std::endl;
                return false;
            }

            const auto taken = capture->inputs();
            std::cout << "wfg: capture " << capture->settings().file << " inputs "
                      << taken.front() << "-" << taken.back() << std::endl;
            return true;
        };

        /*  THE INTERFACE'S AUDIO WORKGROUP, held for the session and handed to
            every device driver this session opens and to the tick thread, which
            joins whatever the running device published (macOS; empty
            elsewhere; 2026-10-06). Declared before both, so it outlives them. */
        spatcore::rt::AudioWorkgroupCoordinator workgroups;

        /*  THE SOUND DECKLINK CARDS EMBED (namespace draft §71, APJ): the ring
            every audio host copies into and the renderer reads, made before
            any driver so that it outlives every block they run. */
        wfg::audio::cardsound::File cardSound { juce::File::getSpecialLocation (juce::File::tempDirectory)
                                                    .getChildFile ("godot-video").getFullPathName().toStdString() };

        /*  THE SHOW HELD (PRD §3.34, Pause / Play): what every block source
            asks before every block, made before any of them so that it
            outlives them all - a pause outlasts a device reopened, and Play
            is the run.playAll handler's, never a new driver's. */
        wfg::ShowHold showHold;

        std::unique_ptr<wfg::audio::DeviceAudioDriver> deviceDriver;

        /*  THE DEVICE'S CALLBACK THREAD RAISED (Linux; app/RealtimeRights.h,
            2026-10-24): once a second on this thread, the driver gives the
            thread that called it the real-time class if it has not yet - a
            restarted device is a new thread. The reference outlives the
            driver it watches, which may not exist yet or any more. */
        struct CallbackRaise final : juce::Timer
        {
            explicit CallbackRaise (std::unique_ptr<wfg::audio::DeviceAudioDriver>& d) : driver (d) { startTimer (1000); }
            ~CallbackRaise() override { stopTimer(); }
            void timerCallback() override { if (driver != nullptr) driver->raiseCallbackThread(); }
            std::unique_ptr<wfg::audio::DeviceAudioDriver>& driver;
        } callbackRaise { deviceDriver };

        audioState.sendTest = [&deviceDriver] (const wfg::audio::OutputTestSettings& settings)
        { if (deviceDriver) deviceDriver->setOutputTest (settings); };
        wfg::audio::DeviceAudioDriver::Request activeDeviceRequest;
        if (onDevice && hosted)
        {
            std::cerr << "wfg serve: --device and --hosted cannot be combined" << std::endl;
            return 2;
        }
        if (onDevice)
        {
            const auto shape = audioShapeOf (document);
            if (! shape.problem.empty()) { std::cerr << shape.problem << std::endl; return 2; }
            activeDeviceRequest = deviceRequestFor (selectedAudio, shape, target,
                                                    static_cast<std::int64_t> (proxyDeadlineUs));
            if (args.containsOption ("--device"))
            {
                activeDeviceRequest.deviceName = args.getValueForOption ("--device").toStdString();
                if (! selectedAudio.enabled) activeDeviceRequest.inputDeviceName.reset();
            }
            if (args.containsOption ("--device-type"))
                activeDeviceRequest.deviceType = args.getValueForOption ("--device-type").toStdString();
            if (args.containsOption ("--buffer")) activeDeviceRequest.blockSize = blockSize;
            activeDeviceRequest.inputCapture = capture.get();
            deviceDriver = std::make_unique<wfg::audio::DeviceAudioDriver> (
                engineCacheFolder().getFullPathName().toStdString());
            deviceDriver->host().setHold (&showHold);
            deviceDriver->host().setProxyServices (proxyServices);
            deviceDriver->host().setCardSound (cardSound.region());
            deviceDriver->setWorkgroups (&workgroups);
            restartPlugin = [&deviceDriver] (const std::string& id, std::string& problem)
            {
                if (deviceDriver == nullptr)
                {
                    problem = "no audio interface is open tonight";
                    return false;
                }

                return deviceDriver->host().restartProxy (id, problem);
            };
            if (! deviceDriver->open (activeDeviceRequest))
            {
                const auto error = deviceDriver->lastError();
                if (! wantWindow) { std::cerr << error << std::endl; return 2; }
                audioState.settingsStatus = "error";
                audioState.settingsError = error;
                deviceDriver.reset(); // keep the window available to select a replacement
            }
            else
            {
                const auto actual = deviceDriver->settings();
                if (args.containsOption ("--sample-rate") && sampleRate != actual.sampleRate)
                {
                    std::cerr << "wfg serve: device opened at " << actual.sampleRate
                              << " Hz, not the requested " << sampleRate << " Hz" << std::endl;
                    return 2;
                }
                sampleRate = actual.sampleRate;
                blockSize = actual.blockSize;
                audioState.sampleRate = sampleRate;
                audioState.bufferSize = blockSize;
                audioState.inputs = deviceDriver->inputChannels();
                audioState.hardwareOutputs = deviceDriver->outputChannels();
                audioState.availableBufferSizes = deviceDriver->availableBufferSizes();

                /*  AND ITS OWN DELAYS, as its driver reported them at the open
                    (found by RD.9b's bench): until now only an Apply's
                    `audio.settingsReady` carried them, so an interface opened
                    at launch read nought at `audio/inputLatency` and
                    `audio/outputLatency` - and so at `pair/outputLatency`,
                    which AGQ publishes from it - until somebody pressed Apply. */
                audioState.inputLatency = deviceDriver->inputLatency();
                audioState.outputLatency = deviceDriver->outputLatency();

                if (! captureTaken())
                    return 2;
            }
        }
        const auto schedule = wfg::TickClock::create (sampleRate);

        if (! schedule.has_value())
        {
            std::cerr << "wfg serve: " << sampleRate
                      << " Hz does not divide into 50 ticks a second, so a tick"
                         " would not sit on an exact sample."
                      << std::endl;
            return 2;
        }

        state.sampleRate = sampleRate;
        state.blockSize = blockSize;
        state.samplesPerTick = schedule->samplesPerTick();

        auto previous = parameters.publish (0, state);

        //  --- the log ------------------------------------------------------
        /*  A WINDOW WITH NO `--log` KEEPS ONE ANYWAY (2026-10-06): the
            launchers start the first window without one, and that is the
            session an operator reports from. A headless serve with none still
            keeps its log in memory, as every driver expects. */
        const auto windowLog = wantWindow && ! args.containsOption ("--log");
        const auto logPath = args.containsOption ("--log")
                               ? args.getValueForOption ("--log").toStdString()
                               : windowLog ? sessionLogFor (target).getFullPathName().toStdString()
                                           : std::string();

        /*  THE HEADER THE DOCUMENTS DRAW, which until now was one line.

            §7's own example shows a `clock` line and §11.6 asks for a `media`
            line per file, and neither was written by anything. The clock one is
            the one that matters beyond tidiness: §11.5 calls the launch tick "a
            pure function of the log header", and the header did not carry the
            numbers that function needs, so a replay could not have recomputed a
            launch instant even in principle.

            WRITTEN HERE RATHER THAN IN `Bundle`, because only this scope knows
            them. `logHeaderLines` is handed a folder and can hash what is in it;
            it cannot know the sample rate, and it cannot know which media files
            the SHOW references as against which files happen to sit in the
            folder. Both of those are right here, nineteen lines after the
            clock was made and a hundred after the document was read.

            The rate and block size are what was ASKED for. A device that grants
            a different rate refuses to start at all, so the two agree or there
            is no session; a device may grant a different BLOCK size, and this
            says so rather than pretending. */
        auto headerLines = wfg::doc::Bundle::logHeaderLines (target);

        /*  THE MARK A `--recover` SESSION CARRIES, beside the bundle line it
            qualifies: the show this session ran is not the one that line
            hashes, and `wfg replay` refuses it up front on reading this. */
        if (adoptedAtOpen != juce::File())
            headerLines.push_back (wfg::doc::Bundle::recoveredLogHeaderLine (target, adoptedAtOpen));

        headerLines.push_back ("clock sampleRate=" + std::to_string (sampleRate)
                                 + " blockSize=" + std::to_string (blockSize)
                                 + " samplesPerTick=" + std::to_string (schedule->samplesPerTick()));

        /*  One line per media file the show references, with its size and its
            length - so a replay can see what was read without hashing a show's
            media on every open, and so a log read a year later says how long
            the sounds were even if the sounds have gone. A file that is missing
            is written with nought bytes and nought seconds rather than skipped:
            that it was named and absent is the interesting part. */
        for (const auto& [named, seconds] : *mediaInfo.durations())
        {
            const juce::File file { juce::String (wfg::audio::resolveMediaPath (
                                      target.isDirectory() ? target.getChildFile ("media").getFullPathName().toStdString()
                                                           : std::string(),
                                      named)) };

            /*  TO THE NANOSECOND (namespace draft §99): a range that runs to the
                end is stopped at the length read here, by the session and its
                replay alike, and three decimals put that stop up to half a
                millisecond past a loop's end - its first moments heard again. */
            headerLines.push_back ("media " + named + " "
                                     + std::to_string (file.existsAsFile() ? file.getSize() : 0)
                                     + " " + juce::String (seconds, 9).toStdString());
        }

        if (! logPath.empty() && engine.log().open (logPath, headerLines))
        {
            if (windowLog)
                std::cerr << "wfg: log " << logPath << std::endl;
        }
        else if (! logPath.empty() && ! windowLog)
        {
            std::cerr << "wfg serve: cannot write the log at " << logPath << std::endl;
            return 2;
        }
        else
        {
            /*  A log the window chose and could not write - a full disk, a
                profile it may not write to - is said and the show goes on: the
                operator did not ask for it, and a show that will not open for
                want of its own diary is the worse night. */
            if (windowLog)
                std::cerr << "wfg: cannot write the log at " << logPath << "; this session keeps it in memory"
                          << std::endl;

            /*  A few megabytes and no more (proofread 2026-12-02): nothing reads
                this log while the show runs, and unbounded it was every record
                of the evening in one string, grown on the tick thread. */
            engine.log().openInMemory (headerLines, 4u * 1024u * 1024u);
        }

        /*  AND THE SAME NUMBERS FOR DOH!'S DECISIONS (2026-10-02, D2, namespace
            draft §24, GM): read back from the lines just written with the
            replay's own parser, so the session and its replay hold a paused
            sound against the same length to the bit. A file imported after this
            is unknown to both. */
        runner.setLoggedDurations (lengthsFromHeader (headerLines));

        //  --- the transports ------------------------------------------------
        auto requestedOsc = args.containsOption ("--osc-port")
                              ? args.getValueForOption ("--osc-port").getIntValue()
                              : 8010;
        auto requestedWeb = args.containsOption ("--http-port")
                              ? args.getValueForOption ("--http-port").getIntValue()
                              : 5010;

        /*  A SECOND GO.DOT ON THIS COMPUTER OPENS A SECOND WINDOW (the author,
            2026-10-19: "A second session will show an error message ... Allow
            for a second window so a user can for instance copy from one to the
            other"; namespace draft §92). A show double-clicked, or Go.dot
            started again, while another Go.dot already listens on the usual
            ports took the same ports and stopped with "could not open the
            show". With a window and no port named, a port held by another
            listener now means another Go.dot: this one takes free ports, as a
            show opened from the File menu always has (`launchAnother`), and
            carries on beside it. Remotes and processors keep reaching the
            first, on the usual ports. Asked of the web port, and only with
            no port named, so a port somebody chose is never moved. HELD is
            asked two ways: a bind of our own refused, or a connection on this
            machine answered - the server listens on IPv6 where a plain probe
            binds IPv4, and on Windows the two do not refuse each other. */
        if (wantWindow && ! args.containsOption ("--osc-port") && ! args.containsOption ("--http-port"))
        {
            const auto heldElsewhere = [port = requestedWeb]
            {
                juce::StreamingSocket usualPort;

                if (! usualPort.createListener (port))
                    return true;

                usualPort.close();

                juce::StreamingSocket knock;
                return knock.connect ("localhost", port, 300);
            };

            if (heldElsewhere())
            {
                juce::StreamingSocket freeTcp;
                juce::DatagramSocket freeUdp;

                if (freeTcp.createListener (0) && freeUdp.bindToPort (0))
                {
                    std::cerr << "wfg serve: another Go.dot holds port " << requestedWeb << "; this window takes ports "
                              << freeTcp.getBoundPort() << " (web) and " << freeUdp.getBoundPort() << " (OSC)" << std::endl;
                    requestedWeb = freeTcp.getBoundPort();
                    requestedOsc = freeUdp.getBoundPort();
                }
            }
        }

        /*  Constructed, then wired, then started, in that order. The namespace
            is built between the endpoint's construction and its start, which is
            what lets the handler hold it and the namespace hold the endpoint
            without either waiting on the other. */
        /*  WHO THIS SHOW WILL HEAR FROM, when it has been told to be careful
            (2026-09-22). Off by default, so an engine that nobody has
            configured behaves exactly as it always has. Published from the
            after-tick below, read on the socket thread; see SenderGate.h.

            DECLARED BEFORE THE ENDPOINT THAT READS IT, and that is the whole
            reason it is up here rather than beside the handler it belongs to.
            The receive thread holds a reference to both of these, and the
            orderly shutdown below joins that thread with `udp.stop()` - but
            the early returns between here and there do not, and destructors
            run in reverse. Declared after the endpoint, these two would be
            destroyed while a socket thread was still reading them, on exactly
            the paths nobody exercises twice. */
        wfg::osc::SenderGate senders;
        std::atomic<std::uint64_t> refusedDatagrams { 0 };

        /*  WHAT A DEVICE SAYS (namespace draft 45, O.8): its reports kept by the
            socket thread and taken as `mount.heard` on the tick. Before the
            endpoint for the gate's reason. */
        wfg::tree::HeardBox heardBox;

        /*  AND WHAT A DEVICE THAT CAN BE ASKED PUSHES (O.10): LISTEN on its
            OSCQuery socket, for the curves armed on it, into the same box.
            Declared after the box, so it stops first. */
        wfg::tree::MountListener listener { heardBox };

        /*  THE NETWORK MONITOR'S TAP (monitor/TrafficTap.h), declared before
            every socket and port that records into it for the reason given
            above: each has a thread of its own, and the tap must outlive them
            all. It records nothing until a window listens. */
        wfg::monitor::TrafficTap traffic;

        wfg::osc::UdpEndpoint udp;
        udp.setTap (&traffic);

        /*  THE BINDINGS (namespace draft §74, BD.9): what a control in the
            room moves, heard on the MIDI and OSC threads and written by the
            tick. Made before the namespace and the MIDI inputs, which hand it
            what they hear, so it outlives both - and a double Esc lets go of
            what it holds (ARB) and Learn listens (ARD), which only this
            process has to hear. */
        wfg::binding::BindingBridge bindingBridge;
        wfg::binding::hearCommands (engine.commands(), bindingBridge);

        wfg::oscquery::EngineNamespace nameSpace { engine, parameters, touches, udp };
        nameSpace.hearFrom (heardBox);
        nameSpace.bindTo (bindingBridge);

        /*  The triggers, rebuilt on the tick thread whenever the document moves
            and held here so the clock read below has one too. */
        std::shared_ptr<const wfg::cue::TriggerIndex> triggerIndex;

        /*  THE MIDI INPUTS, opened before the clock starts so that a mistyped
            device name is a sentence on the terminal somebody is still looking
            at rather than a trigger that never fires.

            FATAL, like `--ui` pointed at nothing. A cue that can be fired from
            a foot switch and silently cannot is the failure this whole feature
            exists to avoid, and "the device is not there" is almost always a
            name spelled differently - so the message lists what this machine
            does have, and the remedy is to read it. */
        wfg::midi::MidiInputs midiIn;
        midiIn.sendTo (engine);
        midiIn.setTap (&traffic);

        /*  THE TRIGGERS KNOWN BEFORE ANY INPUT IS: built and published here,
            before a MIDI port or the OSC socket is opened, rather than on the
            first tick. The tick rebuilds it whenever the document moves, but it
            only ever BUILT it there - and the tree a client reads is served
            from the start, so a client that read a trigger and sent its
            datagram before the first tick ran had it matched against no
            triggers at all, and dropped. On a loaded CI runner the first tick
            comes late: blackbox.triggers failed on Linux, both locales, in
            run 38350416745, the cue never run and no trigger.fire logged. */
        triggerIndex = wfg::cue::TriggerIndex::build (document);
        nameSpace.publishTriggers (triggerIndex);
        midiIn.publishTriggers (triggerIndex);
        bindingBridge.publish (wfg::binding::BindingIndex::build (document));

        for (const auto& name : midiInputNames)
            midiIn.open (name);

        if (! midiIn.problems().empty())
        {
            for (const auto& problem : midiIn.problems())
                std::cerr << "wfg serve: " << problem << std::endl;

            return 2;
        }

        if (midiIn.count() > 0)
            std::cout << "wfg: listening on " << midiIn.count()
                      << " MIDI input(s)" << std::endl;

        /*  THE OUTPUT SIDE, and its failure is fatal for the reason the input
            side's is: a cue that cannot reach the desk and does not say so is
            worse than a show that refuses to start. A port that is DECLARED and
            not bound is a different thing and is not fatal - that cue fails its
            run with `no-port` while the rest of the show runs, because a rig
            that has not been patched yet is a rehearsal. */
        wfg::midi::MidiSender midiOut;

        //  A binding's feedback goes out as a surface's does: queued, never dropped (§74, ARC).
        bindingBridge.sendTo (&midiOut);
        midiOut.setTap (&traffic);
        midiOut.setHold (&machineHold);

        /*  WHAT EACH PORT TURNED OUT TO BE PLUGGED INTO, published from here
            and stored nowhere (§4.10). Declared before the bindings below so
            every one of them can record its answer. */
        wfg::midi::PortTable midiPorts;
        midiPorts.setDevices (wfg::midi::MidiInputs::availableDevices(),
                              wfg::midi::MidiSender::availableDevices());
        midiPorts.setPlugged (wfg::midi::pluggedSoundDevices());
        midiPorts.countScan();
        parameters.setMidiPorts (&midiPorts);

        /*  AND WHAT PUTS EACH DECLARED PORT ON ITS DEVICES - at start, below,
            and again whenever the show changes a port while it runs (found by
            the author on 2026-09-25: ports added in the MIDI tab stayed
            "unbound" until the next start). */
        wfg::midi::PortBinder portBinder { midiIn, midiOut };
        wfg::midi::hearPicks (engine.commands(), portBinder);

        /*  AND A DEVICE ON A MIDI PORT (namespace draft §57, DP.9) sends through
            the same sender a MIDI cue does, in its run's name. */
        sender.setMidiSink (&midiOut);
        parameters.setDcas (&dcas);
        parameters.setTakes (&takes);
        parameters.setPlugins (&pluginTable);
        parameters.setLiveEdits (&liveEdits);

        /*  WHAT THIS MACHINE KNOWS OF THE PLUGINS THE SHOW DECLARES (Phase 9a,
            §17.7): the catalogue cache, one file per identifier under the
            engine's own folder, read here for every entry of the set - at
            start and again when the show changes - and never on a tick that
            edits nothing. */
        parameters.setCatalogues (&catalogues);
        parameters.setKnownList (&knownList);
        parameters.setScans (&scanTable);

        const auto loadShowCatalogues = [&catalogues, &document]
        {
            auto loaded = false;
            const auto plugins = document.root().getChildWithName ("Audio").getChildWithName ("Plugins");

            for (const auto& entry : plugins)
                if (entry.hasType ("Plugin"))
                    if (const auto identifier = entry[juce::Identifier ("identifier")].toString().toStdString();
                        ! identifier.empty() && catalogues.find (identifier) == nullptr)
                        loaded = catalogues.ensureLoaded (identifier) || loaded;

            return loaded;
        };

        loadShowCatalogues();

        /*  THE SHOW'S OWN BINDINGS FIRST (2026-09-22). A port says which
            device it wants and the engine finds it: the NAME because that is
            what somebody decided and what reads at the next venue, and the
            IDENTIFIER remembered from last time because it is the only thing
            that tells two identical interfaces apart. Identifier first, name
            as the fallback - see `PortTable::match`.

            NOT FATAL, unlike a command line that names a device this machine
            does not have. A show travels to a rig nobody has patched yet, and
            a port with nothing behind it fails its own cues with `no-port`
            while the rest of the show runs (§4.10). What it must not do is go
            quiet: the sentence lands on `/godot/port/<id>/problem`, which the
            settings window draws. */
        for (const auto& bound : portBinder.bindAll (portWishesOf (document)))
        {
            const auto base = "/godot/port/" + bound.id + "/";

            const auto reads = [&document, &base] (const char* row)
            { return document.getAttribute (base + row).value_or (std::string {}); };

            /*  AND THE IDENTIFIER IS WRITTEN DOWN, so the next start is exact
                rather than by name. A state row: what the machine matched is
                not what anybody decided, so it does not dirty the show and is
                writable under the edit lock, which is what lets it happen
                during a locked session. Here, before the tick thread runs; a
                port rebound while the show runs waits for the next start
                (PortBinder.h says why). */
            if (! bound.inputMatched.empty() && bound.inputMatched != reads ("inputDeviceId"))
                document.setAttribute (base + "inputDeviceId", bound.inputMatched);

            if (! bound.outputMatched.empty() && bound.outputMatched != reads ("outputDeviceId"))
                document.setAttribute (base + "outputDeviceId", bound.outputMatched);

            midiPorts.setBinding (bound.id, bound.binding);
        }

        /*  AND THE TREE IS TOLD TO LOOK AGAIN. `bound` and `problem` are
            published from the port table on the DOCUMENT side, beside the rows
            they belong to - and that side is cached, so without this the first
            snapshot would hold the table as it was before a single port was
            bound, and an idle show would never correct it. A binding is not a
            document edit, so nothing else here would say so.

            The same is owed by anything that rebinds later. */
        parameters.markStale();

        /*  AND THE COMMAND LINE OVERRIDES IT, because which cable is in which
            socket is a fact about this building and the person at the keyboard
            has just said so. */
        for (const auto& binding : midiOutputBindings)
        {
            /*  THE NAME ON THE COMMAND LINE, THE IDENTIFIER IN THE CUE. A cue
                carries the <Port>'s id, so that renaming a port does not
                silence every cue that used it; a person types the name,
                because that is what the show file says out loud and what is
                written on the patch panel. This is where the two meet. */
            std::string portId;

            for (const auto& ports : document.root())
            {
                if (ports.getType().toString() != "MidiPorts")
                    continue;

                for (const auto& port : ports)
                    if (port[juce::Identifier ("name")].toString().toStdString()
                          == binding.first)
                        portId = port[juce::Identifier ("id")].toString().toStdString();
            }

            if (portId.empty())
            {
                std::cerr << "wfg serve: this show declares no MIDI port called \""
                          << binding.first << "\"" << std::endl;
                return 2;
            }

            std::string matched, why;

            if (midiOut.bind (portId, binding.first, binding.second, {}, matched, why))
                midiPorts.setBinding (portId, { true, {}, matched });
            else
                midiPorts.setBinding (portId, { false, why, {} });
        }

        /*  AND A RENDER IN PLACE OF A DEVICE (AHV), last, so it is what the
            port has whatever the show or `--midi-out` put behind it. A file
            that cannot be written is the command line's mistake, and fatal as
            a device it names and this machine lacks is. */
        const auto declaredPortNamed = [&document] (const std::string& name)
        {
            std::string portId;

            for (const auto& ports : document.root())
            {
                if (ports.getType().toString() != "MidiPorts")
                    continue;

                for (const auto& port : ports)
                    if (port[juce::Identifier ("name")].toString().toStdString() == name)
                        portId = port[juce::Identifier ("id")].toString().toStdString();
            }

            return portId;
        };

        for (const auto& binding : midiRenderBindings)
        {
            const auto portId = declaredPortNamed (binding.first);

            if (portId.empty())
            {
                std::cerr << "wfg serve: this show declares no MIDI port called \""
                          << binding.first << "\"" << std::endl;
                return 2;
            }

            auto render = std::make_shared<wfg::midi::RenderOutput> (binding.second);

            if (! render->isOpen())
            {
                std::cerr << "wfg serve: --midi-render could not write \"" << binding.second << "\"" << std::endl;
                return 2;
            }

            midiOut.attach (portId, std::move (render));
            midiPorts.setBinding (portId, { true, {}, "render" });
        }

        /*  AND WHAT `--midi-play` PLAYS, read now and played once the ticks
            run (AIZ). A port the show does not declare, or a file that cannot
            be read, is the command line's mistake and fatal, as a render's
            is; the port needs no device - the bytes go into its input as if a
            cable had brought them. */
        struct MidiPlayJob
        {
            std::string portId;
            std::vector<wfg::midi::PlayLine> lines;
            bool loop = false;
        };

        std::vector<MidiPlayJob> midiPlayJobs;

        for (const auto& wish : midiPlayWishes)
        {
            const auto option = wish.loop ? "--midi-play-loop" : "--midi-play";
            const auto portId = declaredPortNamed (wish.port);

            if (portId.empty())
            {
                std::cerr << "wfg serve: " << option << ": this show declares no MIDI port called \""
                          << wish.port << "\"" << std::endl;
                return 2;
            }

            std::string why;
            auto lines = wfg::midi::loadRender (wish.file, why);

            if (! lines.has_value())
            {
                std::cerr << "wfg serve: " << option << ": " << why << std::endl;
                return 2;
            }

            midiPlayJobs.push_back ({ portId, std::move (*lines), wish.loop });
        }

        if (! midiOut.problems().empty())
        {
            for (const auto& problem : midiOut.problems())
                std::cerr << "wfg serve: " << problem << std::endl;

            /*  FATAL ONLY FOR WHAT THE COMMAND LINE ASKED FOR. A device named
                on the command line and not there is somebody's typo, and they
                are still looking at the terminal. A device the SHOW asks for
                and this machine lacks is a show that travelled, which is the
                ordinary case and must open - the port says why on its own row
                and its cues fail `no-port` if anybody fires them. */
            if (! midiOutputBindings.empty())
                return 2;
        }

        midiOut.start();
        runner.setMidiSink (&midiOut);

        /*  THE CONTROL SURFACES (PRD §3.16, Phase 6): the bridge between the
            show's declared surfaces and the ports they are on. It turns what
            arrives from a surface into commands in the before-tick hook, and
            the published tree into motor moves, displays, LEDs and colour in
            the after-tick - through `midiOut`'s worker, so a slow port never
            holds the tick.

            OWNED BY A SHARED POINTER THE INPUT THREAD HOLDS TOO. `midiIn` was
            declared first and outlives everything after it, and its callback
            calls the consumer outside its lock - so a bridge that died with this
            scope could be called from a message already in flight. The consumer
            keeps the bridge alive for as long as it can be called, and
            `arrived` touches nothing but the bridge's own inbox, so nothing it
            refers to has to outlive it. */
        const auto surfaceBridge = std::make_shared<wfg::surface::SurfaceBridge> (midiOut, surfaceTable);

        /*  A SURFACE'S FADER AS A BINDING'S CONTROL (§162): its hand to the
            binding, its motor from the binding's value, and Learn through it. */
        surfaceBridge->bindTo ({ [&bindingBridge] (const std::string& binding, double travel)
                                 { bindingBridge.stripMoved (binding, travel); },
                                 [&bindingBridge] (const std::string& binding)
                                 { return bindingBridge.stripTravel (binding); },
                                 [&bindingBridge] { return bindingBridge.learning(); } });

        /*  AND THE STREAM DECKS' (namespace draft §95): surfaces of the show,
            driven over USB by a bridge of their own on the tick thread. */
        const auto deckBridge = std::make_shared<wfg::surface::DeckBridge> (streamDecks, surfaceTable);
        parameters.setSurfaces (&surfaceTable);
        parameters.setLanes (&lanes);
        parameters.setCurves (&curveTable);
        parameters.setTextFields (&textFields);
        parameters.setListenStatus ([&listener] (const std::string& mountId) { return listener.statusOf (mountId); });

        /*  THE PICTURES (Phase 8a, namespace draft 35.4): the region the scene
            lives in, made now and held for the session, and a renderer kept
            running beside the engine while the show has an output switched on.
            `--no-video-window` runs it with no window - a machine with no
            screen, and the black-box driver - which still reads the scene and
            says what each canvas shows. */
        wfg::video::HostSpec videoSpec;
        videoSpec.workFolder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                   .getChildFile ("godot-video").getFullPathName().toStdString();
        videoSpec.headless = args.containsOption ("--no-video-window");
        videoSpec.cardSound = cardSound.region();
        videoSpec.cardSoundPath = cardSound.region() != nullptr ? cardSound.path() : std::string {};

        wfg::video::VideoHost videoHost { std::move (videoSpec) };
        wfg::video::registerVideoCommands (engine.commands(), &videoHost);
        runner.setVideo (&videoHost.sink());
        parameters.setVideo (&videoHost);

        /*  MOVIES CONVERTED TO HAP IN THE BACKGROUND (namespace draft 37.5,
            WF-WJ): one at a time, on the converter's thread; a finished one
            becomes the command that makes the edit, in the log like any
            other, so it is undoable and a replay makes it without FFmpeg. */
        wfg::video::Converter converter { [&engine] (const wfg::video::ConversionRequest& request,
                                                     const wfg::video::ConversionStatus& status)
                                          {
                                              if (status.state != "done")
                                                  return;

                                              engine.submit (wfg::origin::engine, "media.converted",
                                                             { wfg::osc::Value::string (request.sourceName),
                                                               wfg::osc::Value::string (request.targetName),
                                                               wfg::osc::Value::float64 (request.start),
                                                               wfg::osc::Value::string (request.soundName),
                                                               wfg::osc::Value::int32 (std::max (1, request.soundChannels)),
                                                               wfg::osc::Value::string (""),
                                                               wfg::osc::Value::float64 (request.length) });
                                          } };
        wfg::video::registerConversionCommands (engine.commands(), document, &converter, &runner.runNames());

        /*  A BOUNCE THAT LANDED (namespace draft §55, ADN) becomes `media.frozen`,
            the swap of the cue's file, as a conversion that is done becomes
            `media.converted`: one undoable record, which a replay makes without
            a renderer. A copy that failed says so on the readout and nothing
            else. */
        renderer.setOnFrozen ([&engine] (const wfg::audio::EditRenderer::FreezeJob& job,
                                         const std::string& bounce, const std::string& soundBounce,
                                         const std::string& problem)
                              {
                                  if (! problem.empty())
                                      return;

                                  std::vector<wfg::osc::Value> frozen { wfg::osc::Value::string (job.cue),
                                                                        wfg::osc::Value::string (job.source),
                                                                        wfg::osc::Value::string (bounce) };

                                  /*  A MOVIE'S PAIR (namespace draft §55.5, ADW): its sound's
                                      swap in the same record. */
                                  if (! soundBounce.empty())
                                  {
                                      frozen.push_back (wfg::osc::Value::string (job.soundCue));
                                      frozen.push_back (wfg::osc::Value::string (job.soundSource));
                                      frozen.push_back (wfg::osc::Value::string (soundBounce));
                                  }

                                  engine.submit (wfg::origin::engine, "media.frozen", std::move (frozen));
                              });
        wfg::audio::registerEditRenderCommands (engine.commands(), &renderer, document);

        /*  AND THE ANALYSIS CACHE SWEPT when somebody asks (namespace draft §52). */
        wfg::audio::registerAnalyserCommands (engine.commands(), &analyser);

        /*  AND THE SHOW'S FONTS CARRIED, ADDED AND REMOVED (namespace draft §62, ALA). */
        wfg::video::registerFontCommands (engine.commands(), &fontShelf);

        /*  AND A SOUND'S EDIT (namespace draft §55): the first split of a cue
            with no sections needs its file's length, which the session knows
            and writes back on the record for a replay to read. */
        {
            wfg::doc::MediaFacts facts;
            facts.lengthOf = [&mediaInfo] (const std::string& file)
            {
                const auto lengths = mediaInfo.durations();
                const auto found = lengths->find (file);
                return found == lengths->end() ? 0.0 : found->second;
            };

            /*  AND A MOVIE'S FRAME RATE AND CODEC (namespace draft §55.5), off the
                record the analyser published for it. */
            facts.frameRateOf = [&mediaInfo] (const std::string& file)
            {
                const auto records = mediaInfo.snapshot();
                const auto found = records->find (file);
                return found == records->end() ? 0.0 : found->second.frameRate;
            };
            facts.codecOf = [&mediaInfo] (const std::string& file)
            {
                const auto records = mediaInfo.snapshot();
                const auto found = records->find (file);
                return found == records->end() ? std::string {} : found->second.codec;
            };

            wfg::doc::registerSectionCommands (engine.commands(), document, std::move (facts));
        }
        parameters.setConverter (&converter);

        /*  AND FFMPEG ITSELF, downloaded on first use when nothing has it
            (namespace draft 37.5, WN). */
        wfg::video::ffmpeg::Installer ffmpegInstaller;
        wfg::video::ffmpeg::registerInstallCommands (engine.commands(), &ffmpegInstaller);
        parameters.setInstaller (&ffmpegInstaller);
        parameters.setSerial (&serialPorts, &runner.heardLines());
        parameters.setLinks (&links);
        parameters.setMqttLinks (&mqttLinks);
        parameters.setDatagramLinks (&datagramLinks);
        parameters.setSscV2 (&sscV2);
        parameters.setPresets (&presets);

        /*  A PROCESS CUE'S PATCH OPENED IN PLUGDATA OR PD (namespace draft §51,
            ACN, ACO): its file in the engine's cache, watched for saves, and Pd
            downloaded on first use where neither is on the machine. Pd looks
            where the show's own patches look. */
        wfg::process::editor::Watch patchEditing (engineCacheFolder().getChildFile ("process")
                                                     .getChildFile ("edit").getFullPathName().toStdString(),
                                                  patchSearchPaths);
        wfg::process::editor::Installer pdInstaller;

        /*  AND A SCRIPT CUE'S SOURCE OPENED IN THIS MACHINE'S EDITOR (namespace
            draft §66, AMU): its file beside the patches', watched for saves. */
        wfg::process::scriptedit::Watch scriptEditing (engineCacheFolder().getChildFile ("process")
                                                          .getChildFile ("scripts").getFullPathName().toStdString());

        /*  BOTH ON A THREAD OF THEIR OWN (audit 2026-12-26, B87): files, other
            programs and their windows are no business of the tick thread's. */
        wfg::process::EditorDesk editorDesk (patchEditing, scriptEditing,
                                             [&engine] (std::string origin, std::string command, std::vector<wfg::osc::Value> submitArgs)
                                             { engine.submit (std::move (origin), std::move (command), std::move (submitArgs)); });
        wfg::process::editor::registerCommands (engine.commands(), document, &editorDesk, &pdInstaller);
        wfg::process::scriptedit::registerCommands (engine.commands(), document, &editorDesk);
        wfg::process::registerEditorDesk (engine.commands());
        std::uint32_t mediaCacheSweepSeen = 0;
        std::uint32_t fontsSeen = 0;
        std::uint32_t editRenderSeen = 0;
        bool rendersHeld = false;           // a replaced render a run still plays, asked again each tick
        std::string serialPortsFound;

        /*  THIS MACHINE'S DEVICES LOOKED FOR AGAIN WHEN A MENU ASKS (author,
            2026-10-15; namespace draft §64). MIDI on the message thread, where
            ports have always been bound and enumerating may block; what came
            of it is taken on a later tick, below, as a rebind's is. Serial at
            the next tick's look rather than the next five-second one - the
            same look, on the same thread, it has always had. */
        bool serialLookAgain = false;
        int serialScans = 0;

        /*  WINDOWS' MIDI SERVICE RESTARTED WHEN SOMEBODY ASKS (midi/
            MidiService.h, the author, 2026-12-01). On a thread of its own:
            Windows' prompt waits for the person as long as they take, which
            neither the message thread nor the tick may. The devices are looked
            for again after, on the message thread, as a rescan's are - unless
            the show is closing, which its `alive` says. And not waited for at
            the quit (audit 2026-12-24, A46; `midi::ServiceRestart` says why). */
        wfg::midi::ServiceRestart midiServiceRestart;

        wfg::registerRescanCommands (engine.commands(),
                                     [&portBinder]
                                     {
                                         juce::MessageManager::callAsync ([&portBinder] { portBinder.rescan(); });
                                     },
                                     [&serialLookAgain] { serialLookAgain = true; },
                                     [&midiServiceRestart, &portBinder]
                                     {
                                         juce::MessageManager::callAsync ([&midiServiceRestart, &portBinder]
                                         {
                                             /*  One at a time: a second press while Windows asks is
                                                 the same ask. The binder is reached on the message
                                                 thread only, and only while `alive` says the show is
                                                 still open. */
                                             midiServiceRestart.ask ([binder = &portBinder, alive = midiServiceRestart.alive()]
                                             {
                                                 juce::MessageManager::callAsync ([binder, alive]
                                                 {
                                                     if (alive->load())
                                                         binder->rescan();
                                                 });
                                             });
                                         });
                                     });

        /*  AND THE SYSTEM'S OWN WORD THAT ITS MIDI DEVICES CHANGED (audit
            2026-12-24, A40; namespace draft §186, BWJ; PortBinder.h says why).
            §64 left the devices unwatched - "JUCE's device-list callback could
            do it unasked" - and an interface unplugged and plugged back with no
            look in between stayed dead and shown as bound. The callback comes
            on this thread, the message thread, where ports have always been
            bound; made after the binder and gone before it. */
        const auto midiDevicesWatch = juce::MidiDeviceListConnection::make ([&portBinder] { portBinder.devicesChanged(); });

        /*  AN AGENT ON THE SHOW (namespace draft §159, MCP.5): the MCP server on
            127.0.0.1, a client like any other - its commands go through the
            queue under the origin `mcp`, onto the agent's own history - reading
            the snapshot every client reads. Built here, beside the commands
            that switch it; listening once the show is open, when this machine
            allows it (`agent.txt`) or `--mcp` says so. Nothing on a backup
            following its main (BNV): that machine's show is the main's. */
        const auto agentPort = args.containsOption ("--mcp-port")
                                 ? args.getValueForOption ("--mcp-port").getIntValue()
                                 : wfg::mcp::defaultPort;
        wfg::mcp::AgentServer agentServer { engine, [&nameSpace] { return nameSpace.snapshot(); }, WFG_VERSION,
                                            agentKnowledge };
        agentServer.setRefusal ([&engine]
        {
            return engine.isGated()
                     ? std::string ("This machine is a backup following its main: its show is the main's."
                                    " Connect to the agent server on the main.")
                     : std::string {};
        });

        /*  0 not listening, 1 listening, 2 asked to and the port was taken,
            3 the hub is on its way. */
        std::atomic<int> agentListening { 0 };

        /*  THE ADDRESS IS GO.DOT'S, NOT THIS SHOW'S (the author, 2026-12-01;
            mcp/AgentHub.h). A windowed show listens on a private port, offers
            it beside its claim, and leaves 127.0.0.1:7410 to the hub - which
            it starts when there is none. `--mcp-port`, and a serve with no
            window (no claim to offer it beside), keep the old way: this show
            binds the port itself. That is what the tests and scripts use, each
            on a port of its own, so one run never reaches another's show. */
        const auto agentThroughHub = openShow != nullptr && ! args.containsOption ("--mcp-port");
        bool agentWanted = false;
        std::unique_ptr<wfg::plugin::ChildLaunch> hubLaunch;

        /*  Where the hub stands, once a second while the switch is on: up
            (its lock is held), on its way, or kept out by another program
            holding the port. Starts it when the port is free and no hub
            holds it; a second show doing the same at the same moment starts
            one that finds the lock taken and goes. */
        const auto followTheHub = [&agentWanted, &agentListening, &hubLaunch, agentPort]
        {
            if (! agentWanted)
                return;

            if (wfg::mcp::hubIsRunning())
            {
                agentListening.store (1);
                hubLaunch.reset();
                return;
            }

            if (hubLaunch != nullptr && hubLaunch->isRunning())
            {
                agentListening.store (3);
                return;
            }

            juce::StreamingSocket addressProbe;

            if (! addressProbe.createListener (agentPort, "127.0.0.1"))
            {
                agentListening.store (2);
                return;
            }

            addressProbe.close();

            hubLaunch = std::make_unique<wfg::plugin::ChildLaunch>();
            const auto started = hubLaunch->start ({ juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                                                       .getFullPathName().toStdString(),
                                                     "agent-hub",
                                                     "--port=" + std::to_string (agentPort) });
            agentListening.store (started ? 3 : 2);
        };

        const auto listenForAgents = [&agentServer, &agentListening, &agentWanted, &openShow, &followTheHub,
                                      agentThroughHub, agentPort] (bool on)
        {
            if (! agentThroughHub)
            {
                if (on)
                    agentListening.store (agentServer.start (agentPort) ? 1 : 2);
                else
                {
                    agentServer.stop();
                    agentListening.store (0);
                }

                return;
            }

            agentWanted = on;

            if (! on)
            {
                agentServer.stop();
                openShow->offerAgent (0);
                agentListening.store (0);
                return;
            }

            //  A free port of this show's own, found as another window's are (launchAnother).
            if (! agentServer.isRunning())
                for (int attempt = 0; attempt < 3 && ! agentServer.isRunning(); ++attempt)
                {
                    juce::StreamingSocket privateProbe;
                    const auto privatePort = privateProbe.createListener (0, "127.0.0.1") ? privateProbe.getBoundPort() : 0;
                    privateProbe.close();

                    if (privatePort > 0 && agentServer.start (privatePort))
                        openShow->offerAgent (privatePort);
                }

            followTheHub();
        };

        /*  THE SWITCH IS THIS COMPUTER'S (agent.txt): turned on or off in one
            show's window, every other open show follows within a second. */
        struct AgentFollow final : juce::Timer
        {
            std::function<void()> step;
            ~AgentFollow() override { stopTimer(); }
            void timerCallback() override { step(); }
        } agentFollow;

        if (agentThroughHub)
        {
            agentFollow.step = [&agentWanted, &listenForAgents, &followTheHub, &args]
            {
                const auto allowed = args.containsOption ("--mcp")
                                       || agentFile().loadFileAsString().trim() == "allowed";

                if (allowed != agentWanted)
                    listenForAgents (allowed);
                else
                    followTheHub();
            };

            agentFollow.startTimer (1000);
        }

        /*  The switches, from the tick thread: they only post. A bind and a
            thread joined belong on the message thread, never on the show's
            clock; the run switch is one atomic. */
        wfg::mcp::registerAgentCommands (engine.commands(),
                                         [listenForAgents] (bool on)
                                         {
                                             juce::MessageManager::callAsync ([listenForAgents, on]
                                             {
                                                 agentFile().replaceWithText (on ? "allowed\n" : "off\n");
                                                 listenForAgents (on);
                                             });
                                         },
                                         [&agentServer] (bool on) { agentServer.setRunAllowed (on); });
        videoHost.configure (document);

        /*  The show's revision the video configuration was last read at: the
            canvases and outputs are read again when the show changes, and
            only then. */
        std::uint64_t videoRevisionSeen = document.showRevision();

        /*  The interface's output latency the MIDI sender's MTC lane was last
            told (namespace draft §59, AHP): told again only when it moves. */
        int mtcLatencyTold = -1;

        /*  WHAT THE WINDOW WANTS OF THE PICKED CUE'S TILE (namespace draft §47,
            AAH): a cue and a second, written on the message thread when they
            change and read by the tick under a lock held for a copy. The tick
            reads the cue off the document - which only the tick may - and asks
            the renderer for it, again whenever the show moves. */
        struct TileWish
        {
            std::mutex lock;
            std::string cue;
            double seconds = 0.0;
            std::uint64_t serial = 0;
        };

        TileWish tileWish;
        std::uint64_t tileWishSeen = 0;
        std::uint64_t tileRevisionSeen = 0;

        /*  AND THE RENDERS IT WAS DRAWN FROM, and the one it shows (§55.13): a
            render landing is no revision of the show, and a render the tile
            shows is not let go of under it. */
        std::uint32_t tileRendersSeen = 0;

        //  And the fields' revision: a text cue's tile drawn again when a value moves (61, AKN).
        std::uint64_t tileFieldsSeen = 0;
        std::uint32_t tileFontsSeen = 0;
        std::string tileFileShown;

        /*  And the lock it was read under: a projector put away while the show
            is unlocked comes back when it is locked (§39), and the lock is
            engine state, which moves no show revision. */
        bool videoLockSeen = document.isLocked();

        /*  WHAT THE SHOW DECLARES ABOUT ITS SURFACES, read off the document -
            at start and whenever the show changes - and what this machine has
            behind each port they name. */
        const auto declareSurfaces = [&document, &midiPorts, &surfaceBridge, &deckBridge, &midiOut]
        {
            std::vector<wfg::surface::SurfaceSpec> declared;
            std::vector<wfg::surface::DeckSurfaceSpec> decks;

            /*  THE NOTES A BINDING OR A MIDI TRIGGER LISTENS FOR (§162; the
                author, 2026-12-03): taken from a pad surface on their port,
                whose strips fill the pads left. Switched-off ones take none. */
            std::vector<wfg::surface::PadClaim> padClaims;

            /*  EACH INDEX HELD FOR ITS LOOP: a range over a member of the
                temporary `build` hands back outlives that temporary only from
                C++23 on - under C++20 the index is freed before the first
                binding is read (found 2026-12-15, §168's sound triggers). */
            const auto boundNow = wfg::binding::BindingIndex::build (document);
            const auto triggersNow = wfg::cue::TriggerIndex::build (document);

            for (const auto& binding : boundNow->bindings)
                if (binding.enabled && binding.source == wfg::binding::Source::midi
                      && binding.type == wfg::binding::MidiType::noteVelocity)
                    padClaims.push_back ({ binding.port, binding.channel, binding.number });

            for (const auto& trigger : triggersNow->triggers)
                if (trigger.enabled && trigger.kind == wfg::cue::triggerKind::midi
                      && (trigger.type == wfg::cue::triggerType::noteOn || trigger.type == wfg::cue::triggerType::noteOff))
                    padClaims.push_back ({ trigger.port, trigger.channel, trigger.number });

            for (const auto& surfaceNode : document.root().getChildWithName ("Surfaces"))
            {
                if (surfaceNode.getType().toString() != "Surface")
                    continue;

                wfg::surface::SurfaceSpec surfaceSpec;
                surfaceSpec.id = surfaceNode[juce::Identifier ("id")].toString().toStdString();

                const auto surfaceRow = [&document, &surfaceSpec] (const char* row)
                {
                    return document.getAttribute ("/godot/surface/" + surfaceSpec.id + "/" + row)
                               .value_or (std::string {});
                };

                surfaceSpec.profile = surfaceRow ("profile");
                surfaceSpec.enabled = surfaceRow ("enabled") != "false";

                /*  A STREAM DECK IS THE DECK BRIDGE'S (§95): no ports, no strips. */
                if (surfaceSpec.profile == "streamDeck")
                {
                    wfg::surface::DeckSurfaceSpec deck;
                    deck.id = surfaceSpec.id;
                    deck.enabled = surfaceSpec.enabled;
                    deck.device = surfaceRow ("device");
                    deck.cart = surfaceRow ("cart");
                    deck.showKeys = surfaceRow ("showKeys") == "true";

                    if (const auto bright = surfaceRow ("brightness"); ! bright.empty())
                        deck.brightness = juce::String (bright).getIntValue();

                    decks.push_back (std::move (deck));
                    continue;
                }

                surfaceSpec.channel = juce::String (surfaceRow ("channel")).getIntValue();
                surfaceSpec.firstNote = juce::String (surfaceRow ("firstNote")).getIntValue();

                for (const auto& portWord : juce::StringArray::fromTokens (juce::String (surfaceRow ("ports")),
                                                                          " ", ""))
                    if (portWord.isNotEmpty())
                        surfaceSpec.ports.push_back (portWord.toStdString());

                for (const auto& stripNode : surfaceNode)
                    if (stripNode.getType().toString() == "Strip")
                        surfaceSpec.strips.push_back (stripNode[juce::Identifier ("id")].toString().toStdString());

                if (surfaceSpec.profile == "midiPads")
                    surfaceSpec.claims = padClaims;

                declared.push_back (std::move (surfaceSpec));
            }

            /*  THE PORTS THE SURFACES ARE ON, which the hold lets by (namespace
                draft §58, RD.1; AGH): a surface is a client, driven by the
                machine it is plugged into whichever machine sends to the
                devices. Every declared surface's, read again with the rest. */
            std::vector<std::string> surfacePorts;

            for (const auto& spec : declared)
                for (const auto& port : spec.ports)
                    if (port != wfg::surface::unsetPort)    // a line with no port yet (§172)
                        surfacePorts.push_back (port);

            midiOut.setSurfacePorts (std::move (surfacePorts));

            const auto decksMoved = deckBridge->declare (std::move (decks));

            const auto surfacesMoved = surfaceBridge->declare (std::move (declared),
                                           [&document, &midiPorts] (const std::string& portId)
                                           {
                                               const auto portRow = [&document, &portId] (const char* row)
                                               {
                                                   return document.getAttribute ("/godot/port/" + portId + "/" + row)
                                                              .value_or (std::string {});
                                               };

                                               wfg::surface::PortState known;
                                               known.bound = midiPorts.isBound (portId);
                                               known.rx = portRow ("rx") != "false";
                                               known.tx = portRow ("tx") != "false";
                                               known.name = portRow ("name");
                                               return known;
                                           });
            return surfacesMoved || decksMoved;
        };

        declareSurfaces();

        /*  A SURFACE'S PORT IS THE SURFACE'S: nothing arriving on it is a trigger.
            And what the surfaces decline is kept for the process cues whose patch
            listens on that port (namespace draft §51, PC.3) - a copy, so the
            triggers still hear it. */
        midiIn.setConsumer ([bridge = surfaceBridge, &processMidi, &echoes, &echoPorts, &echoPortsGuard, &heardBox,
                             &bindingBridge]
                            (const std::string& portId, const wfg::midi::Bytes& message)
                            {
                                /*  LEARN FIRST (§162): while a binding listens, the
                                    next control is its, a surface's pad included. */
                                if (! bridge->learnsThroughStrips (portId)
                                      && bindingBridge.learnFrom (portId, message))
                                    return true;

                                if (bridge->arrived (portId, message))
                                    return true;

                                /*  A BINDING HEARS IT (namespace draft §74,
                                    BD.9) and takes nothing from anybody: a
                                    trigger on the same controller fires as it
                                    always did. */
                                bindingBridge.midiArrived (portId, message);

                                /*  A CONSOLE ON THIS PORT WITH RX ON (DP.10) is
                                    heard: its echoes, by its shapes, kept as
                                    its reports for the tick to log. */
                                std::shared_ptr<const std::map<std::string, std::vector<std::string>>> ports;
                                {
                                    const std::lock_guard<std::mutex> held (echoPortsGuard);
                                    ports = echoPorts;
                                }

                                if (const auto found = ports->find (portId); found != ports->end())
                                    for (const auto& mountId : found->second)
                                        for (const auto& heard : echoes.feed (mountId, message))
                                            heardBox.takeFrom (mountId, heard.address, heard.values);

                                processMidi.push (portId, message);
                                return false;
                            });

        if (! midiOutputBindings.empty())
            std::cout << "wfg: sending on " << midiOutputBindings.size()
                      << " MIDI port(s)" << std::endl;

        /*  The loop closed. From here a mounted write reaches a socket; before
            it, the same write reached the tree and the log and stopped. */
        sender.setSocket (udp);
        answers.setSocket (udp);
        parameters.setSender (&sender);
        probe.start();
        fetcher.start();
        presetScanner.start();
        editorDesk.start();
        listener.start();
        spaceMouse.start();
        streamDecks.start();

        /*  A SAVED SHOW LOOKS LIKE ONE (app/FolderIcon.h): after a save or a
            copy lands, on the writer's thread, its folder gets the show icon.
            The window's alone - a headless serve's folders are a script's. */
        if (wantWindow)
            writer.setAfterLanding ([] (const juce::File& folder) { wfg::app::markShowFolder (folder); });

        /*  The writer with the other workers, and before the clock: the tick
            thread is the only thing that hands it work, so from the first tick
            there is a thread to take it. */
        writer.start();

        /*  And the analyser, handed every file the show names, in the order
            the show names them - so cue 1's sound has its colours before cue
            90's. The first snapshot has been published and nothing waits for
            this: a record without a pyramid is published as nothing, which is
            what a client draws grey. The tick thread hands it any file a show
            edit introduces, below. */
        analyser.start();

        /*  And the renderer, handed the open edits and then a sweep of the
            renders under media/.edits that none of them has. */
        renderer.start();

        for (const auto& job : openEditJobs())
            renderer.offer (job);

        renderer.sweep (openEditJobs());

        for (const auto& named : wfg::audio::mediaFilesNamedBy (document))
            analyser.queue (named);

        //  And every file a video cue names: a movie's length and size, a picture's size (§47, AAG).
        for (const auto& named : wfg::audio::pictureFilesNamedBy (document))
            analyser.queue (named);

        //  AND WHERE EACH IS, looked for now so the first arm and the first GO find it known (A7).
        mediaLocator.warm (wfg::audio::mediaFilesNamedBy (document));
        mediaLocator.warm (wfg::audio::pictureFilesNamedBy (document));

        /*  AND THEN THE ANALYSIS OF FILES THAT ARE GONE TAKEN AWAY (namespace
            draft §52, the author's, 2026-10-10: "Autosweep at launch"), once
            those files are done, saying nothing. */
        analyser.sweep (false);

        if (! udp.start (requestedOsc,
                         [&engine, &nameSpace, &senders, &refusedDatagrams]
                         (wfg::osc::Datagram datagram)
                         {
                             /*  BEFORE THE BYTES ARE EVEN LOOKED AT, because
                                 what this refuses is a SENDER and not a
                                 message: decoding first would spend the work
                                 and, worse, would make a malformed packet from
                                 a stranger report the wrong reason.

                                 A refusal is a record and never a silence. The
                                 whole failure mode of a filter like this is a
                                 surface that does nothing with no way to find
                                 out why, so what arrives goes into the log
                                 with the address that sent it, and the count
                                 below is what somebody watches while they
                                 press the button again. */
                             if (! senders.allows (datagram.senderIp))
                             {
                                 refusedDatagrams.fetch_add (1, std::memory_order_relaxed);

                                 wfg::Drop refused;
                                 refused.origin = datagram.origin();
                                 refused.reason = wfg::reason::unlistedSender;
                                 refused.payload = std::move (datagram.bytes);
                                 engine.submit (std::move (refused));
                                 return;
                             }

                             const auto decoded = wfg::osc::decode (datagram.bytes.data(),
                                                                    datagram.bytes.size());

                             /*  A packet that never became a command is an `X`
                                 record carrying who sent it, which guard refused
                                 it and the bytes themselves. Dropping it silently
                                 would leave an operator with a surface that does
                                 nothing and no way to find out why. */
                             if (! decoded.ok)
                             {
                                 wfg::Drop drop;
                                 drop.origin = datagram.origin();
                                 drop.reason = decoded.reason;
                                 drop.payload = std::move (datagram.bytes);
                                 engine.submit (std::move (drop));
                                 return;
                             }

                             /*  Not applied here. This is a socket thread; the
                                 tick thread owns the model, and this hands it an
                                 event like every other producer - through the
                                 same seam the WebSocket writes go through, so
                                 one address means one thing on both transports. */
                             nameSpace.write (datagram.origin(), decoded.packet);
                         }))
        {
            std::cerr << "wfg serve: cannot bind the OSC port " << requestedOsc
                      << ": another program on this computer may be using it" << std::endl;
            return 2;
        }

        const auto requestedHttp = requestedWeb;

        /*  THE REDUNDANCY LINK (namespace draft §58, RD.5-RD.7): this machine's
            stream - every record it writes that a follower will apply, kept
            as the log writes it, and a heartbeat at the end of every tick -
            the receiver of the other machine's, the dialler a backup reaches
            its main with, and the presence that says whether the other
            machine is there and what it is. All exist on every serve and idle
            unless the role in force and the seat ask for them.

            Declared before the server, which hands them what the other machine
            says on its own thread and is stopped before any goes; the stream's
            identity is drawn here, once a session - not by the engine, whose
            one source of randomness is for the show (AGE), and not from the
            show, which the two machines share: it is what tells a follower
            that the leader it finds is not the one it followed. */
        wfg::pair::Stream linkStream { juce::Uuid().toString().toStdString() };
        wfg::pair::Receiver linkReceiver;
        wfg::pair::Presence presence;
        const auto machineName = juce::SystemStats::getComputerName().toStdString();
        wfg::pair::Dialler dialler { linkReceiver, machineName };

        /*  THE SAME SAMPLE (namespace draft §58, RD.9; AFS, AGI, AGQ;
            pair/ClockMap.h), the tick thread's: this machine's sound line,
            fitted through the audio side's own block stamps and forgotten when
            the audio side is another; the other host clock as this machine's
            pings measure it, when it dials - a link lost forgets it; the
            leader's sound line and its measure of this machine's host clock
            (when the leader dials), as it last said them; the map composed of
            them each tick a machine follows, and whether it was trusted; the
            late launches counted before this follow began; the other
            machine's output latency as it last said it; and when this machine
            last said its own clocks. */
        wfg::pair::SoundLineFit soundLine;
        const wfg::SampleClock* soundLineSource = nullptr;
        wfg::pair::HostOffset hostOffset;
        wfg::pair::SoundLine leaderLine;

        /*  When the leader last said its line, when both counts last stood - a
            pause - and how often this machine's own has started again, said to
            a follower as it does (audit 2026-12-26, B119). */
        wfg::pair::LinkClock::time_point leaderLineAt {}, countsStoodAt {};
        std::int64_t soundLineStarts = 0, clockSaidStarts = 0;
        wfg::pair::OffsetLine leaderMeasured;
        wfg::pair::ClockMap clockMap;
        auto clockTrusted = false;
        std::int64_t lateLaunchesBefore = 0;
        double peerOutputLatency = 0.0;
        std::int64_t clockSaidAt = -1000000;
        int clockSaidLead = -1, clockSaidDelay = -1;
        auto clockSaidOnTicks = false, clockSaidHosts = false;
        std::int64_t lateRelaysSaid = 0;

        /*  THE SAME SHOW, CHECKED (namespace draft §58, RD.10; the author's AFU;
            pair/ShowCheck.h): the worker that fingerprints this machine's show
            from a copy the tick hands it, off the tick - the autosave writer's
            seam - and reads the analyser's hashes for the media; what it last
            made, as the tick thread holds it; and the questions, answers and
            comparison of the two machines' shows. The worker idles on a machine
            that is not paired: nothing is handed to it. */
        wfg::pair::ShowCheck showCheck;
        wfg::pair::Fingerprinter printer { target, mediaFolder, [&mediaInfo] { return mediaInfo.snapshot(); } };
        std::shared_ptr<const wfg::pair::ShowState> printState;
        std::uint64_t printSeen = 0;
        std::uint64_t printOffered = 0;
        std::int64_t printOfferedAt = 0;
        printer.start();

        //  Whether what the worker last made is of the show this machine has now.
        const auto printCurrent = [&printState, &document]
        {
            return printState != nullptr && printState->print != nullptr
                && printState->print->revision == document.showRevision();
        };

        //  The server, once it exists: what a follower at the server's end relays and says hello down (RD.7).
        wfg::oscquery::OscQueryServer* linkServer = nullptr;

        /*  The role in force, read again on the tick a pairing command moved it:
            a backup dials its peers, a main listens, a machine not paired does
            neither. */
        auto pairRole = wfg::pair::roleNamed (pairing.inForce.role);
        dialler.want (pairRole == wfg::pair::Role::backup ? pairing.inForce.peers : std::vector<std::string> {});

        /*  WHAT THIS MACHINE SAYS IT IS (RD.7), the hello's nine arguments: kept
            under a lock because the dialler makes the hello a path opens with
            on that path's thread; the tick thread changes it when the seat, the
            role, freshness, the cues running or the salt change, and says it
            again. What the receiver holds of the stream it follows is read as
            the hello is made, so a path dialled again resumes exactly. */
        std::mutex selfLock;
        wfg::pair::wire::Hello self;
        self.machine = machineName;
        self.role = wfg::pair::wordOf (pairRole);
        self.state = wfg::pair::wordOf (pairing.seated.seat);
        self.ownStream = linkStream.id();
        self.fresh = true;
        self.salt = runner.runNames().salt();
        self.described = true;

        const auto helloNow = [&selfLock, &self, &linkReceiver]
        {
            wfg::pair::wire::Hello hello;

            {
                const std::lock_guard<std::mutex> held { selfLock };
                hello = self;
            }

            const auto [counter, followed] = linkReceiver.resumePoint();
            hello.lastCounter = counter;
            hello.stream = followed;
            return wfg::pair::wire::helloBytes (hello);
        };

        /*  WHERE WHAT THE OTHER MACHINE SAYS GOES, whichever socket brought it:
            presence hears all of it, the leader's half takes a hello, a ping, a
            relay, the follower's half a tick's stream and a pong (PeerLink.h). */
        const auto routeLink = [&linkStream, &linkReceiver, &presence, &showCheck]
            (const std::string& channel, const wfg::osc::Packet& message, wfg::pair::LinkClock::time_point arrival)
        {
            presence.heard (channel, message, arrival);

            /*  A PONG SAYS HOW LATE ITS CONNECTION RUNS, as a ping does (audit
                2026-12-26, B118): a backup that leads dials and is not pinged,
                and had nothing to judge a main's relays by. */
            if (! message.isBundle() && message.address == wfg::pair::wire::pong && message.args.size() == 4
                  && message.args[3].isInt64())
                linkStream.notePong (channel, message.args[3].getInt64(), arrival);

            switch (wfg::pair::wire::boundFor (message))
            {
                case wfg::pair::wire::Bound::leader:   linkStream.received (channel, message, arrival); break;
                case wfg::pair::wire::Bound::follower: linkReceiver.deliver (channel, message, arrival); break;
                case wfg::pair::wire::Bound::show:     showCheck.received (channel, message); break;
                case wfg::pair::wire::Bound::neither:  break;
            }
        };

        dialler.setRoute (routeLink);
        dialler.setHello (helloNow);
        dialler.setOnOpened ([&linkStream] (const std::string& opened) { linkStream.opened (opened); });
        dialler.start();

        /*  WHETHER THIS MACHINE IS WHERE ITS LEADER IS (namespace draft §58,
            RD.8; pair/Summary.h): the leader's summaries held to their slot and
            compared there; a seat asked of the leader - a follow begun, a
            `pair.realign` - and not yet applied; one applied this tick; and
            RD.6's count of records applied otherwise, as last read. */
        wfg::pair::InStep inStep;
        auto seatAsked = false;
        auto seatLanded = false;
        std::int64_t differencesRead = 0;

        /*  WHAT THIS MACHINE LAST SAID OF ITSELF TO ITS LEADER, AND WHEN
            (namespace draft §58, RD.12): its two verdicts, said again every half
            second and on the tick either moves. */
        wfg::pair::FollowerVerdict verdictSaid;
        std::int64_t verdictSaidAt = -1000000;

        //  How the sentence names a cue and a list: as the operator reads them.
        wfg::pair::Labels inStepLabels;
        inStepLabels.cue = [&runner] (const std::string& id) { return runner.labelOf (id); };
        inStepLabels.list = inStepLabels.cue;

        /*  A MESSAGE FOR THE LEADER, down one path: a dialled one when this
            machine dials, else the connection the leader dialled it on. What a
            follower passes on goes this way, and a `pair.realign`'s ask (RD.8). */
        const auto toLeader = [&dialler, &presence, &linkServer] (std::vector<std::uint8_t> bytes)
        {
            if (dialler.openPaths() > 0)
                return dialler.relay (std::move (bytes));

            const auto via = presence.relayChannel();
            return linkServer != nullptr && via.rfind ("ws:", 0) == 0
                     && linkServer->sendTo (via, bytes.data(), bytes.size());
        };

        /*  A MACHINE THAT FOLLOWS (namespace draft §58, RD.6, RD.7; pair/Follow.h):
            the follower holds the leader's records to their slot and submits
            them at the head of the tick; the gate in front of the engine's
            queue passes this machine's clients' commands on to the leader -
            down the dialler on a backup, down the connection the leader dialled
            on a main that follows a backup that took over - with a ticket each
            (AGJ), and ignores what its devices say. All idle while the seat
            does not follow: the gate behind one acquire load in
            `Engine::submit`, the follower behind a test on the tick. Tickets
            start where nothing of an earlier session could answer them. */
        wfg::pair::Follower follower { [&engine] (wfg::Event event) { return engine.submit (std::move (event)); } };
        wfg::pair::FollowGate followGate {
            engine.commands(),
            toLeader,
            (static_cast<std::uint64_t> (juce::Time::getHighResolutionTicks()) & 0x3fffffffu) << 32 | 1u };
        engine.setGate ([&followGate] (wfg::Event& event) { return followGate.take (event); });

        /*  EACH RECORD THE OTHER MACHINE STREAMS, once: an answer to a relay of
            this machine's is an answer whatever this machine does with it now
            (AGJ); a stream this machine no longer applies - it took over, and
            what was on the wire meanwhile still comes - is let go; and two
            machines both sending apply only each other's operators' commands,
            since each heard its own devices (AFQ, AGD). */
        linkReceiver.setOnRecord ([&followGate, &follower, &pairing] (std::uint64_t, const wfg::LogRecord& leaderRecord)
        {
            followGate.confirm (leaderRecord.ticket);

            const auto seat = pairing.seated.seat;

            if (! wfg::pair::follows (seat))
                return;

            if (seat == wfg::pair::Seat::bothSending
                  && wfg::pair::gateFor (leaderRecord.origin, nullptr, {}) != wfg::pair::Gate::passOn)
                return;

            follower.record (leaderRecord);
        });
        linkReceiver.setOnBeat ([&follower] (std::int64_t leaderTick, wfg::pair::LinkClock::time_point arrival)
                                {
                                    if (follower.isFollowing())
                                        follower.beat (leaderTick, arrival);
                                });

        /*  THE LEADER'S POSITION AND ITS SUMMARIES (RD.8), taken only by a
            machine that follows: two machines both sending apply each other's
            operators' commands and are each where they are. */
        linkReceiver.setOnPosition ([&follower, &pairing] (std::uint64_t, std::int64_t leaderTick, std::string text)
                                    {
                                        if (pairing.seated.seat == wfg::pair::Seat::following)
                                            follower.position (leaderTick, std::move (text));
                                    });
        /*  THE LEADER'S WORD ON ITS CLOCKS (RD.9), in the stream's order: its
            sound line and its measure of this machine's host clock taken at
            once - a line is true at any tick - and its lead held to the slot
            of the tick it is true of (`Follower::clockSaid`); and every pong's
            four stamps, which a machine that dials measures the other host
            clock by, whichever leads. */
        linkReceiver.setOnClock ([&follower, &pairing, &leaderLine, &leaderLineAt, &leaderMeasured, &peerOutputLatency]
                                 (const wfg::pair::wire::ClockSaid& said)
                                 {
                                     peerOutputLatency = said.outputLatency;

                                     if (pairing.seated.seat != wfg::pair::Seat::following)
                                         return;

                                     leaderLine = said.line;
                                     leaderLineAt = wfg::pair::LinkClock::now();
                                     leaderMeasured = said.hosts;
                                     follower.clockSaid (said);
                                 });
        linkReceiver.setOnHostSample ([&hostOffset] (const wfg::pair::HostSample& sample) { hostOffset.add (sample); });

        linkReceiver.setOnSummary ([&inStep, &pairing, &showCheck] (wfg::pair::Summary summary)
                                   {
                                       if (pairing.seated.seat == wfg::pair::Seat::following)
                                       {
                                           //  Its show (RD.10), held to the same slot as the rest of it.
                                           showCheck.heard (summary.tick, summary.showFingerprint, summary.mediaDigest);
                                           inStep.heard (std::move (summary));
                                       }
                                   });

        /*  AND ON THE MACHINE THAT LEADS, A COMMAND ITS FOLLOWER PASSED ON (AFT),
            applied as `peer:<origin>` with the follower's ticket - submitted
            from the thread it arrived on, as a client's own is, so it lands on
            the next tick - and streamed back down like anything else applied
            here, the ticket beside it. */
        linkStream.setRelayed ([&engine] (const wfg::LogRecord& passedOn)
        {
            wfg::Event event;
            event.origin.reserve (wfg::origin::fromPeer.size() + passedOn.origin.size());
            event.origin.append (wfg::origin::fromPeer);
            event.origin.append (passedOn.origin);
            event.command = passedOn.command;
            event.args = passedOn.args;
            event.ticket = passedOn.ticket;
            engine.submit (std::move (event));
        });

        /*  AND WHERE IT IS (RD.8): its position for a follower that starts
            following or asks again, and every fifth tick a summary, both made on
            the tick thread at the end of the tick, true after the stream's last
            record. */
        linkStream.setPositionMaker ([&runner] (std::int64_t tick, std::uint64_t counter)
                                     {
                                         return wfg::pair::toText (runner.positionNow (tick, counter));
                                     });
        linkStream.setSummaryMaker ([&runner, &printState, &printCurrent] (std::int64_t tick, std::uint64_t counter)
                                    {
                                        auto summary = runner.summaryNow (tick, counter);

                                        /*  AND ITS SHOW (RD.10), only when what the worker
                                            last made is of the show this machine has now:
                                            a fingerprint a tick behind an edit would read
                                            as a show that differs. */
                                        if (printCurrent())
                                        {
                                            summary.showFingerprint = printState->print->fingerprint;
                                            summary.mediaDigest = printState->print->mediaDigest;
                                        }

                                        return wfg::pair::summaryBytes (summary);
                                    });

        /*  WHETHER THIS MACHINE HAS RUN ANYTHING SINCE IT STARTED (AGA): a GO
            applied, or a cue run (counted at the end of every tick, below) - a
            machine that has not follows straight away the one it finds sending
            (AFR). And whether a waiting backup's own clients changed it
            meanwhile, which leaves it out of step when it follows (RD.8 seats it). */
        auto ranNothing = true;
        auto changedWhileWaiting = false;

        /*  EVERY RECORD, AS THE LOG WROTE IT, on the tick thread: the stream
            keeps the ones that travel and nothing else (pair::travels), and a
            follower compares each of the leader's it applied with what the
            leader made of it (RD.6). */
        engine.setAfterRecord ([&linkStream, &follower, &ranNothing, &changedWhileWaiting, &pairing,
                                &inStep, &seatAsked, &seatLanded, &runner]
                               (const wfg::LogRecord& written, const wfg::Command* writtenBy)
                               {
                                   linkStream.keep (written, writtenBy);
                                   follower.applied (written);

                                   /*  THE SEAT LANDED (RD.8): its sounds start a
                                       launch latency later, and a summary of
                                       the moments before that is passed over; a
                                       position this build could not read is said. */
                                   if (written.command == "pair.seat")
                                   {
                                       seatAsked = false;

                                       if (written.kind == wfg::LogRecord::Kind::applied)
                                       {
                                           seatLanded = true;
                                           inStep.seated (written.tick + runner.seatSettleTicks());
                                       }
                                       else
                                       {
                                           inStep.recordDiffered ("the leader's position could not be read here ("
                                                                  + written.reason + (written.detail.empty() ? "" : ": ")
                                                                  + written.detail + ")");
                                       }
                                   }

                                   if (written.kind != wfg::LogRecord::Kind::applied)
                                       return;

                                   if (ranNothing && (written.command == "go" || written.command == "go.from"))
                                       ranNothing = false;

                                   if (pairing.seated.seat == wfg::pair::Seat::waiting && writtenBy != nullptr
                                         && wfg::pair::gateFor (written.origin, writtenBy, written.args)
                                              == wfg::pair::Gate::passOn)
                                       changedWhileWaiting = true;
                               });

        /*  What the other machine says on the server's thread - a hello, a
            ping, a relay, a tick's stream when it leads - goes to the link and
            never to the namespace: no event, no record. */
        struct LinkDoor final : public wfg::oscquery::PeerDoor
        {
            using Route = std::function<void (const std::string&, const wfg::osc::Packet&, wfg::pair::LinkClock::time_point)>;

            LinkDoor (Route routeToUse, wfg::pair::Stream& streamToTell, wfg::pair::Presence& presenceToTell)
                : route (std::move (routeToUse)), stream (streamToTell), presence (presenceToTell) {}

            void peerMessage (const std::string& origin, const wfg::osc::Packet& message) override
            {
                route (origin, message, wfg::pair::LinkClock::now());
            }

            void peerClosed (const std::string& origin) override
            {
                stream.closed (origin);
                presence.closed (origin);
            }

            Route route;
            wfg::pair::Stream& stream;
            wfg::pair::Presence& presence;
        };

        LinkDoor linkDoor { routeLink, linkStream, presence };

        wfg::oscquery::OscQueryServer server;
        server.setTap (&traffic);
        server.setPeerDoor (std::string (wfg::pair::wire::prefix), &linkDoor);
        linkServer = &server;

        /*  `remote.find` (namespace draft §68, ANT) reaches the remotes through
            the server their connections are on. */
        wfg::oscquery::registerRemoteCommands (engine.commands(), &server);

        /*  A LEADER'S STREAM GOES DOWN WHICHEVER CONNECTION ITS FOLLOWER IS AT
            THE END OF (RD.7): one the server took - `ws:` - or a path this
            machine dialled, a backup that took over leading the main it dials. */
        const auto sendLink = [&server, &dialler] (const std::string& origin, const std::vector<std::uint8_t>& bytes)
        {
            if (origin.rfind ("ws:", 0) == 0)
                return server.sendTo (origin, bytes.data(), bytes.size());

            return dialler.sendTo (origin, bytes);
        };

        linkStream.setSend (sendLink);

        /*  WHAT THIS MACHINE IS, SAID TO THE OTHER (RD.7): down one connection
            the server took from it, or down all of them and every dialled path
            when it changes. And an operator's choice told to it, the same way. */
        const auto sayHelloTo = [&server, &helloNow] (const std::string& channel)
        {
            if (channel.rfind ("ws:", 0) == 0)
            {
                const auto bytes = helloNow();
                server.sendTo (channel, bytes.data(), bytes.size());
            }
        };

        /*  WHEN THIS MACHINE, FOLLOWING, LAST ASKED FOR A STREAM IT WAS NOT HEARING
            (2026-10-12; read beside the tick below). */
        wfg::pair::LinkClock::time_point streamAskedAt {};

        const auto announce = [&presence, &dialler, &sayHelloTo]
        {
            for (const auto& channel : presence.channels())
                sayHelloTo (channel);

            dialler.announce();
        };

        const auto tellOther = [&presence, &dialler, &server] (wfg::pair::Order order, const std::string& reason)
        {
            const auto bytes = wfg::pair::orderBytes (order, reason);

            for (const auto& channel : presence.channels())
                if (channel.rfind ("ws:", 0) == 0)
                    server.sendTo (channel, bytes.data(), bytes.size());

            dialler.sendAll (bytes);
        };

        /*  WHAT THE PAIR'S SEAT HAS SEEN AND DONE, the tick thread's (RD.7): the
            situation as last read, the move recorded and not yet acted on, the
            seat acted on last, and what a follow that began is not in step with. */
        wfg::pair::Situation situation;
        situation.role = pairRole;
        situation.stream = linkStream.id();
        std::uint64_t peerSaidSeen = 0;
        std::optional<wfg::pair::Move> inFlight;
        std::uint64_t seatActedOn = pairing.seatCount;
        auto actedSeat = pairing.seated.seat;
        std::string followedStream;
        wfg::pair::LinkClock::time_point followSince {};
        wfg::pair::LinkClock::time_point seatTakenAt {};    // what the other machine said before is not news of it (§211)
        wfg::pair::NotInStep behind;
        const std::string noDifference;
        const wfg::pair::FollowerVerdict noVerdict;
        std::int64_t liveRunsSaid = 0;
        auto freshSaid = true;

        /*  The stream keeps records while this machine sends, and a machine not
            paired keeps none (RD.5's one test per record). */
        linkStream.setLeading (pairRole != wfg::pair::Role::none && wfg::pair::sends (pairing.seated.seat));

        /*  THE OTHER MACHINE'S SEAT AS THIS ONE SEES IT, for an operator's
            `pair.takeOver`, `pair.handOver` or `pair.keep` to be applied with -
            its argument as applied, so a replay refuses where this did. */
        pairing.peerNow = [&situation]
        {
            return situation.linked && situation.peerSeat.has_value() ? std::string (wfg::pair::wordOf (*situation.peerSeat))
                                                                      : std::string {};
        };

        /*  `pair.adoptShow`'S ACT (namespace draft §58, RD.10; AFU, AFY): the
            leader's show as the show check holds it - fetched as soon as the two
            were found to differ, and the one the leader last said - written over
            this machine's, its own machine rows kept and its own files set aside
            in a dated folder of the show, the show reloaded and its history
            cleared (`doc::Bundle::adoptShow`). On the tick thread, as a revert
            is; the command has found the seat following and nothing running.
            The folder is named by the wall clock, which no replay reaches: a
            replay stops at this record (`Bundle::replayBoundary`). */
        pairing.adoptShow = [&showCheck, &document, &session, &writer] (wfg::CommandContext&) -> wfg::Outcome
        {
            const auto* package = showCheck.package();

            if (package == nullptr)
                return wfg::Outcome::rejected (wfg::reason::notFetched);

            //  `set-aside.2026-10-14.21-30-05`: digits only, whatever the locale spells a date with.
            const auto now = juce::Time::getCurrentTime();
            const auto two = [] (int value) { return (value < 10 ? std::string ("0") : std::string()) + std::to_string (value); };
            const auto name = "set-aside." + std::to_string (now.getYear()) + "-" + two (now.getMonth() + 1) + "-"
                            + two (now.getDayOfMonth()) + "." + two (now.getHours()) + "-" + two (now.getMinutes()) + "-"
                            + two (now.getSeconds());

            const auto fingerprint = package->fingerprint;
            std::string aside;
            const auto taken = wfg::doc::Bundle::adoptShow (document, session, writer, package->text,
                                                            package->descriptions, name, aside);

            if (! taken.ok)
            {
                /*  A TEXT OR A NAME THAT DOES NOT READ HERE is the other machine's
                    to mend; anything that failed on this machine's disk is a
                    write that failed. */
                const auto problem = taken.problems.empty() ? std::string() : taken.problems.front();
                auto refused = wfg::Outcome::rejected (aside.empty() && problem.rfind ("the other machine's", 0) == 0
                                                         ? wfg::reason::badValue
                                                         : wfg::reason::writeFailed);
                refused.detail = problem;
                return refused;
            }

            showCheck.adopted();
            return wfg::Outcome::ok ({ wfg::osc::Value::string (fingerprint), wfg::osc::Value::string (aside) });
        };

        if (clientDirectory != juce::File())
            server.serveClientFrom (clientDirectory);

        /*  THE PYRAMIDS, on the same port and not in the tree (PR 5.8,
            §14.5): kilobytes of frames that never change for a given file
            would otherwise ride on every poll a client makes. Answered from
            the records the analyser has published, in memory, on the HTTP
            thread - which is shared with the WebSocket, so nothing on this
            route may wait for a disk. `mediaInfo` outlives the server: it is
            declared first, and `server.stop()` runs before either goes. */
        server.serveRoute (wfg::oscquery::mediaRoutePrefix,
                           [&mediaInfo] (const std::string& requestPath, const std::string& requestQuery)
                           {
                               return wfg::oscquery::answerTimbreRoute (mediaInfo, requestPath,
                                                                        requestQuery);
                           });

        if (! server.start (requestedHttp, nameSpace))
        {
            std::cerr << "wfg serve: cannot bind the HTTP port " << requestedHttp << std::endl;
            return 2;
        }

        //  And an agent's, when this machine allows one (§159, BNZ). A port taken is said, not fatal.
        if (args.containsOption ("--mcp") || agentFile().loadFileAsString().trim() == "allowed")
            listenForAgents (true);

        /*  AN ADDRESS, NOT A PORT NUMBER, when there is a page to open.

            "wfg: http 5010" is a fact and it is not an instruction. The obvious
            thing to do with a client that is sitting in the repository is to
            double-click it, which opens it as a `file:` URL with no engine
            behind it - and that is exactly what happened the first time
            somebody tried (2026-09-06). So the terminal says what to open,
            spelled the way it has to be typed, ending in `/ui`.

            AND THE ADDRESSES OF THIS MACHINE ON ITS NETWORK, because the whole
            reason the page is served from the engine's own port is that a
            tablet can reach it without anybody configuring anything - and to do
            that somebody has to know the number. Loopback is filtered out; it
            is already on the line above.

            BEFORE THE PORT NUMBERS, and not only because the thing to do
            reads better above the details it is made of: the black-box harness
            stops reading this stream the moment it has both ports, so a line
            printed after them is a line no test can see.

            The three-token shape `wfg: <word> <value>` is kept, because that
            harness reads the ports by splitting on spaces and looking at the
            second token. `client` is neither `http` nor `osc`, so it is passed
            over. */
        if (clientDirectory != juce::File())
        {
            std::cout << "wfg: client http://localhost:" << server.boundPort() << "/ui"
                      << std::endl;

            for (const auto& address : juce::IPAddress::getAllAddresses())
            {
                if (address.isNull() || address.isIPv6 || address == juce::IPAddress::local())
                    continue;

                /*  ONLY THE ONES SOMEBODY COULD TYPE INTO A TABLET. Windows
                    hands back rather more than the machine's addresses:
                    multicast groups (224.0.0.0 to 239.255.255.255, which is
                    where mDNS and SSDP live) and link-local self-assignments
                    (169.254.x.x, which is what an interface with no DHCP gives
                    itself). Neither is an address anything can reach this
                    machine at, and eleven lines of them buries the one that
                    works. */
                const auto first = address.address[0];
                const auto second = address.address[1];

                if (first >= 224 || (first == 169 && second == 254))
                    continue;

                std::cout << "wfg: client http://" << address.toString() << ":"
                          << server.boundPort() << "/ui" << std::endl;
            }
        }

        /*  AND THE TWO LINES A DRIVER PARSES. Flushed, because a harness
            reading them is blocked until they arrive and a buffered stdout
            would hang it until the process exits.

            OUTSIDE THE BLOCK ABOVE, which is where they were before somebody
            moved the address ahead of them and took the closing brace along by
            mistake.

            An engine started without `--ui` then printed no ports at all, and
            every black-box driver that does not serve a page sat waiting for
            two lines that were never coming, until its timeout. Four of them,
            five and ten minutes each. The suite is what noticed; nothing about
            the engine looked wrong, because from the terminal's point of view
            it had started perfectly. */
        std::cout << "wfg: http " << server.boundPort() << std::endl;
        std::cout << "wfg: osc " << udp.boundPort() << std::endl;

        /*  The network asked, and this Go.dot announced on it (namespace draft
            §76, ARU), once its own ports are known - to leave out of what it
            finds, and to say where it answers. */
        if (! discoveryOff)
        {
            discoveryOptions.ownPort = server.boundPort();
            discoveryOptions.oscPort = udp.boundPort();
            discoveryOptions.announceAs = wfg::oscquery::Discovery::instanceName (
                juce::SystemStats::getComputerName().toStdString(), server.boundPort());

            if (! discovery.start (discoveryOptions))
                std::cerr << "wfg serve: OSCQuery discovery: " << discovery.problem() << std::endl;
        }

        //  --- the clock ------------------------------------------------------
        /*  TWO BLOCK SOURCES, ONE COUNTER, AND NOTHING ABOVE THEM KNOWS WHICH.

            Phase 1's dummy clock advances a sample counter on a paced thread
            and produces no audio. `--hosted` advances the SAME counter by
            running a real block through a real playback graph, on the same
            schedule, and can write what comes out to a WAV - which is the only
            way a runner with no audio interface can be shown that a cue made a
            sound. TickThread takes a SampleClock either way and cannot tell
            them apart, which is what makes the hosted mode a rehearsal of the
            device mode rather than a simulation of it. */
        std::unique_ptr<wfg::DummyAudioClock> dummy;
        std::unique_ptr<wfg::audio::HostedAudioDriver> driver;

        /*  Whichever graph there is tonight, once a scan is over: the entries
            that read `missing` asked again. */
        startMissingPlugins = [&deviceDriver, &driver]
        {
            if (deviceDriver != nullptr)
                deviceDriver->host().startMissingProxies();
            else if (driver != nullptr)
                driver->host().startMissingProxies();
        };

        /*  THE TAKES' PICTURES (Phase 9c, stage 9c.4), off whichever graph
            there is tonight, for the window's third door. Declared before the
            window, so it outlives it. */
        const wfg::audio::TakePictures takePictures { [&deviceDriver, &driver]
        {
            if (deviceDriver != nullptr)
                return deviceDriver->host().allTakes();

            if (driver != nullptr)
                return driver->host().allTakes();

            return std::vector<std::pair<std::string, std::shared_ptr<const wfg::audio::Looper>>> {};
        } };
        std::unique_ptr<wfg::audio::HostPlayer> player;
        const wfg::SampleClock* blockSource = nullptr;

        if (deviceDriver != nullptr)
        {
            const auto shape = audioShapeOf (document);

            if (const auto duplicates = deviceDriver->host().inspectNodeIds();
                ! duplicates.ok())
            {
                std::cerr << "wfg serve --device: the playback graph has "
                          << duplicates.duplicates << " duplicated node identities out of "
                          << duplicates.nodes << std::endl;
                return 2;
            }

            const auto ids = deviceDriver->host().inspectNodeIds();
            const auto granted = deviceDriver->settings();

            /*  REPORTED WITH THE DEVICE'S NAME, and the numbers it GRANTED
                rather than the ones that were asked for. A driver is entitled
                to open at a rate and a block size of its own choosing - this
                machine answers a request for 256 frames with 480 - and PRD §6.2
                is that the rate is observed, never set. Everything downstream
                is computed from what came back. */
            engine.submit ("engine", "audio.editBuilt",
                           { wfg::osc::Value::string (deviceDriver->deviceName()),
                             wfg::osc::Value::int32 (shape.tracks),
                             wfg::osc::Value::int32 (granted.outputChannels),
                             wfg::osc::Value::int32 (ids.nodes) });

            std::cout << "wfg: audio device \"" << deviceDriver->deviceName() << "\" "
                      << granted.sampleRate << " Hz " << granted.blockSize << " frames "
                      << granted.outputChannels << " outputs " << ids.nodes << " nodes"
                      << std::endl;

            player = std::make_unique<wfg::audio::HostPlayer> (deviceDriver->host(), engine);
            runner.setPlayer (player.get());
            runner.setMediaFolder (target.getChildFile ("media")
                                     .getFullPathName().toStdString());
            converter.setMediaFolder (target.getChildFile ("media").getFullPathName().toStdString());
            runner.setPluginsFolder (target.getChildFile ("plugins").getFullPathName().toStdString());

            blockSource = &deviceDriver->host().clock();
        }
        else if (hosted)
        {
            const auto shape = audioShapeOf (document);

            if (! shape.problem.empty())
            {
                std::cerr << "wfg serve --hosted: " << shape.problem << std::endl;
                return 2;
            }

            /*  THE PER-USER CACHE, NEVER THE BUNDLE. Tracktion keeps its own
                settings here and Go.dot writes the silent placeholder every
                resident clip starts on. Neither is anything the author
                decided, so neither belongs in the show folder: a bundle is
                copied between machines, hashed, and put under version control,
                and a directory that appeared inside it the first time somebody
                pressed play would travel with it. */
            driver = std::make_unique<wfg::audio::HostedAudioDriver> (
                         engineCacheFolder().getFullPathName().toStdString());
            driver->host().setHold (&showHold);

            wfg::audio::HostedAudioDriver::Settings hostSettings;
            hostSettings.sampleRate = sampleRate;
            hostSettings.blockSize = blockSize;
            hostSettings.outputChannels = shape.outputs;
            hostSettings.renderFile = args.containsOption ("--render")
                                        ? args.getValueForOption ("--render").toStdString()
                                        : std::string();
            hostSettings.inputFile = inputWav;
            hostSettings.capture = capture.get();

            if (! driver->open (hostSettings))
            {
                std::cerr << "wfg serve --hosted: " << driver->lastError() << std::endl;
                return 2;
            }

            if (! captureTaken())
                return 2;

            /*  THE EDIT IS BUILT HERE, and again only by Load now, stopped.
                PRD §3.25: the graph is fixed when it is built, and this is
                show load. It happens before a single block goes through,
                because building it while the pump ran would be a structural
                edit racing the graph that reads it. */
            const auto spec = editSpecOf (shape, target, static_cast<std::int64_t> (proxyDeadlineUs));

            driver->host().setProxyServices (proxyServices);
            driver->host().setCardSound (cardSound.region());

            if (! driver->host().buildEdit (spec))
            {
                std::cerr << "wfg serve --hosted: " << driver->host().lastError() << std::endl;
                return 2;
            }

            /*  Asked once, at load, about the graph that will play. A duplicate
                is a defect rather than a warning - two nodes sharing an id
                adopt one another's state across a rebuild - so it stops the
                show here instead of during it. */
            if (const auto duplicates = driver->host().inspectNodeIds(); ! duplicates.ok())
            {
                std::cerr << "wfg serve --hosted: the playback graph has "
                          << duplicates.duplicates << " duplicated node identities out of "
                          << duplicates.nodes << std::endl;
                return 2;
            }

            /*  THE GRAPH EXISTS, AND THAT IS AN EVENT, not a variable being
                set. State transitions enter the model as logged commands
                applied on the tick they were observed (PRD §3.15, §4.11); a
                replay of this session re-injects this one at the same tick,
                with no engine and no sound card, and produces the same
                `/godot/audio` a client saw live. Setting the fields here
                instead would make the tree depend on when a message thread
                happened to run, and leave nothing in the log to reproduce. */
            const auto ids = driver->host().inspectNodeIds();

            engine.submit ("engine", "audio.editBuilt",
                           { wfg::osc::Value::string ("hosted"),
                             wfg::osc::Value::int32 (shape.tracks),
                             wfg::osc::Value::int32 (shape.outputs),
                             wfg::osc::Value::int32 (ids.nodes) });

            std::cout << "wfg: audio hosted " << shape.tracks << " tracks "
                      << shape.outputs << " outputs " << ids.nodes << " nodes" << std::endl;

            /*  THE CUE LAYER MEETS THE AUDIO SIDE, here and nowhere else.
                Everything above this line is a graph; everything below it is a
                show. The Runner holds a Player and has never heard of
                Tracktion. */
            player = std::make_unique<wfg::audio::HostPlayer> (driver->host(), engine);
            runner.setPlayer (player.get());
            runner.setMediaFolder (target.getChildFile ("media").getFullPathName().toStdString());
            converter.setMediaFolder (target.getChildFile ("media").getFullPathName().toStdString());
            runner.setPluginsFolder (target.getChildFile ("plugins").getFullPathName().toStdString());

            /*  And the restart, now there is a graph to restart in. */
            restartPlugin = [&driver] (const std::string& id, std::string& problem)
            {
                return driver->host().restartProxy (id, problem);
            };

            for (std::size_t slot = 0; slot < spec.plugins.size(); ++slot)
            {
                const auto& plugin = spec.plugins[slot];
                /*  POOLED (namespace draft 133, stage 3): the entry's plugin has
                    a few copies in a child, lent to the voices as cues need
                    them, and no longer one a voice. */
                const auto* proxy = driver->host().proxyOfSlot (static_cast<int> (slot));

                std::cout << "wfg: plugin " << plugin.name << " (" << plugin.id << ") hosted as "
                          << plugin.identifier << ", " << driver->host().pooledCopies (static_cast<int> (slot))
                          << " copies for " << shape.tracks << " voices, child pid "
                          << (proxy != nullptr ? proxy->childPid() : 0) << std::endl;
            }

            state.launchLatencyTicks = runner.latencyTicks();

            std::cout << "wfg: audio launch latency " << state.launchLatencyTicks
                      << " ticks" << std::endl;

            blockSource = &driver->clock();
        }
        else
        {
            dummy = std::make_unique<wfg::DummyAudioClock> (sampleRate, blockSize);
            dummy->setHold (&showHold);
            blockSource = &dummy->clock();
        }

        /*  WHICH CLOCK IS ACTUALLY COUNTING, published rather than assumed.

            The row has said `dummy|device` since Phase 1 and nothing ever wrote
            to it, so it read `dummy` on a machine with a real interface open -
            which is the one question a client asks this node, answered wrongly
            for as long as there has been a device layer to answer it about.

            Only `--device` is a device clock. `--hosted` builds a Tracktion
            graph and drives it from a dummy clock of its own, which is what
            makes a render reproducible and is exactly not a card. */
        state.clock = deviceDriver != nullptr ? "device" : "dummy";
        // All block sources use the same cue launch arithmetic. A zero value
        // prevents launchIfDue from placing clips even with a running device.
        runner.setSamplesPerTick (schedule->samplesPerTick());
        state.launchLatencyTicks = runner.latencyTicks();

        wfg::audio::SessionAudioClock sessionClock (*blockSource);
        wfg::TickThread ticks { engine, sessionClock, *schedule };
        ticks.setWorkgroups (&workgroups);

        /*  THE INTERFACE'S CALLS, AS MEASURED (2026-10-06): kept by the
            settings pump's maintenance on the message thread from what the
            device driver counted, and read into `/godot/engine` by the tick
            thread below. Since the engine started, in samples. */
        std::atomic<std::int64_t> audioGapsSeen { 0 }, audioGapMaxSeen { 0 }, audioCallbackMaxSeen { 0 };

        /*  Publish then flush, on the tick thread, once per tick, in that
            order. The snapshot has to be the finished answer to the tick that
            just ran; a push carrying a value from a tick still in progress is a
            push of something nobody decided. */
        /*  BEFORE the tick's commands are drained, so a cue that started or
            ended is applied on the tick it was observed rather than the one
            after. See TickThread::setBeforeTick. */
        /*  THE WALL CLOCK, read here and nowhere inside the engine.

            `Engine.h` states it as an invariant: "nothing in here reads a wall
            clock, which is what makes a replay reproducible". A clock trigger
            needs one, so it is read OUTSIDE - in the serve wiring, on the tick
            thread, once per tick - and a crossing becomes a `trigger.fire`
            record like any other input. A replay re-injects that record and
            consults nothing: the same session reproduces on a machine where it
            is a different time of day, in a different year.

            "What the clocks read last time" is machine state and lives here,
            never in the document (§4.10). It starts unread, which is what makes
            the FIRST tick cross nothing: a show opened at 19:30:00 must not
            fire the 19:30:00 cue because it happened to be started then.

            WITH THE STEADY CLOCK BESIDE IT (2026-10-12, namespace draft §60,
            AIY), so a step of the wall clock - the night summer time ends, a
            time-sync step, a hand on the clock - is told from time passing and
            fires nothing, where a step back used to fire every clock trigger
            in the show; and with what each trigger last fired on, so none
            fires twice on one date. The rule is `cue::clockCrossings` and
            `cue::ClockDays`, pure and tested; this reads the clocks and
            submits.

            FORGOTTEN AT AN OUTAGE'S END by whoever ends it, through the flag
            and not the reading itself: the settings pump ends one on the
            message thread, an `audio.connection` another inside a tick, and
            the reading belongs to this hook. The flag is raised before the
            ticks are let go, so the first tick after an outage crosses
            nothing - the triggers it slept through are not all fired at once
            (decision DI) - while the dates fired are kept. */
        wfg::cue::ClockReading previousClock;
        wfg::cue::ClockDays clockDays;
        std::atomic<bool> clockForget { false };
        const wfg::cue::TriggerIndex noTriggers;

        /*  AND THE CODES COMING IN FORGOTTEN AT PLAY (PRD §3.34): Go.dot's
            count stood while a desk's LTC or MTC went on, so the line the
            watchers drew through them is a line no more, and a time group
            chasing one seats again from the first code after (§60). */
        std::atomic<bool> codeForget { false };

        /*  THE SHOW HELD, ASKED OF THE BLOCK SOURCE (PRD §3.34): the
            `run.pauseAll` and `run.playAll` handlers' request, on the tick
            thread, made into the hold every block asks. During an outage
            nothing sounds, so the hold is taken at once rather than ramped
            over blocks that do not come (the runner says so, `atOnce`). Play
            forgets the clocks' lines, as an outage's end does: the clock
            triggers it slept through are not all fired at once (decision DI). */
        runner.setHoldRequest ([&showHold, &clockForget, &codeForget]
                               (wfg::ShowHold::Want want, bool atOnce)
        {
            showHold.want (want, atOnce);

            if (want == wfg::ShowHold::Want::open)
            {
                clockForget.store (true);
                codeForget.store (true);
            }
        });

        /*  MIDI TIME CODE COMING IN (namespace draft §60, TG.4): the tick's
            reader and its clock line, and the show revision its port and `rx`
            were last read at - the tick thread's alone, as the clock's
            reading above is. Nothing read until the first tick reads the
            show. */
        wfg::midi::MtcInput mtcInput;
        std::optional<std::uint64_t> mtcRevisionSeen;

        /*  AND EACH CODE COMING IN, WATCHED (namespace draft §60, TG.5): a
            watcher a source, the source as its records name it - `ltc:<input>`,
            `mtc:<port>`, empty while the show names none - the frames the audio
            side read, taken each tick into a vector reserved once, and whether
            a machine that has just stopped following owes its own state (AIP).
            The tick thread's alone; the flag is raised by the after-tick hook,
            on the same thread. */
        wfg::timecode::CodeWatch ltcWatch { wfg::timecode::CodeWatch::Kind::ltc };
        wfg::timecode::CodeWatch mtcWatch { wfg::timecode::CodeWatch::Kind::mtc };
        std::string ltcSource, mtcSource;

        /*  And whether the show holds a time group on each, read once a show
            revision with the sources: only then are its turns written
            (namespace draft §60.7, TG.11's faults, part 2). */
        bool ltcWritten = false;
        bool mtcWritten = false;
        std::vector<wfg::timecode::LtcHeard> ltcHeard;
        ltcHeard.reserve (64);
        bool codeResayOwed = false;

        /*  AND THE WALL CLOCK, WATCHED AS A CODE (namespace draft §60, TG.6):
            its watcher, and whether the show holds a time group on the clock
            - read once a show revision, beside the codes' sources, and nothing
            watched or written while it holds none. The tick thread's alone. */
        wfg::timecode::ClockWatch clockWatch;
        bool clockWatched = false;
        const std::string clockOrigin { "clock" };

        /*  The pass a hold began at, for the autosave's quiet; -1 while the
            show runs. And, in passes since then, the last save asked and the
            last edit seen, and the revision it was seen at. */
        std::int64_t heldFromPass = -1, heldSavedAt = 0, heldChangedAt = -1;
        std::uint64_t heldRevision = 0;

        /*  WHERE THE SHOW WILL STAND ONCE HELD (PRD §3.34), on whichever count
            a reader is fed: the hold says it on the block source's own count,
            and what is left of the way down carries over to any other - -1
            while the show is not being held. */
        const auto heldAtOnCount = [&showHold, &sessionClock] (std::int64_t sampleNow)
        {
            const auto closes = showHold.closesAt();

            return closes < 0 || sampleNow < 0
                     ? std::int64_t { -1 }
                     : sampleNow + (closes - sessionClock.counting().samplesElapsed());
        };

        const auto beforeEachTick = [&] (std::int64_t tickIndex, bool held)
                             {
                                 /*  A CADENCE THAT KEEPS MOVING while the tick stands (PRD
                                     §3.34): what is done every so many ticks is done
                                     every so many passes while frozen, so a frozen
                                     tick that happens to divide is not every pass. */
                                 const auto cadence = held ? ticks.passCount() : tickIndex;

                                 /*  AND THE AUTOSAVE'S QUIET, counted on through a
                                     hold in passes from the tick it froze at: an
                                     edit made while the show is paused is as safe
                                     from a crash as one made while it runs (PRD
                                     §4.3). Machine state, like the decision. */
                                 if (! held)
                                     heldFromPass = -1;
                                 else if (heldFromPass < 0)
                                 {
                                     heldFromPass = ticks.passCount();
                                     heldSavedAt = 0;
                                     heldChangedAt = -1;
                                     heldRevision = document.showRevision();
                                 }

                                 const auto heldFor = held ? ticks.passCount() - heldFromPass : 0;

                                 /*  The record's tick and the session's stamps all
                                     stand at the frozen tick, so while held the
                                     quiet and the ceiling are measured here, in
                                     passes since the hold began: an edit while
                                     paused waits its quiet as one while playing
                                     does, and a fader dragged is not a save a pass. */
                                 if (held && document.showRevision() != heldRevision)
                                 {
                                     heldRevision = document.showRevision();
                                     heldChangedAt = heldFor;
                                 }

                                 const auto autosaveHeldDue = held && wfg::doc::isDirty (document, session)
                                     && session.autosavedRevision != document.showRevision()
                                     && ((heldChangedAt >= 0 && heldFor - heldChangedAt >= wfg::doc::autosaveQuietTicks)
                                           || heldFor - heldSavedAt >= wfg::doc::autosaveCeilingTicks);

                                 /*  THE PAIR BEFORE ANYTHING (namespace draft §58,
                                     RD.6, RD.7; AGF). What the other machine sent
                                     since the last tick is read here rather than
                                     after the tick, so a record that arrived a
                                     moment ago can make this tick's slot. A
                                     machine whose seat follows starts following
                                     once the leader's heartbeat comes, and every
                                     record whose slot is this tick goes in, at
                                     the head of the queue this tick drains, ahead
                                     of the hands and the Runner's own - as `wfg
                                     replay` puts a log's tick back. Then the seat:
                                     an operator's command applied last tick, else
                                     the other machine's operator's, else what the
                                     situation calls for (pair/Leadership.h) - one
                                     move a tick, recorded as `pair.lead` or
                                     `pair.hold` and acted on once applied, at the
                                     end of this tick. */
                                 const auto seatsBefore = follower.seats();

                                 {
                                     const auto now = wfg::pair::LinkClock::now();
                                     const auto timeout = pairing.inForce.timeout;
                                     linkReceiver.drain (now, timeout);
                                     presence.drain();
                                     dialler.setTick (ticks.passCount());

                                     //  What this machine is, said down a connection the other machine just opened.
                                     for (const auto& channel : presence.opened())
                                         sayHelloTo (channel);

                                     const auto& seated = pairing.seated;

                                     if (wfg::pair::follows (seated.seat) && ! follower.isFollowing()
                                           && linkReceiver.isLinked (now, timeout))
                                     {
                                         if (ticks.sampleRate() > 0)
                                             follower.setTickSeconds (static_cast<double> (ticks.samplesPerTick())
                                                                        / static_cast<double> (ticks.sampleRate()));

                                         follower.start();
                                     }

                                     /*  A FOLLOW THAT HEARS NO STREAM ASKS FOR IT AGAIN (2026-10-12).
                                         Linked is the other machine's tick heard moving (RD.7's
                                         presence), not its beats, so a follower whose leader had
                                         dropped it - RD.7's first CI run, Linux only, read a main
                                         leading with nothing sent and a backup following with nothing
                                         received, while both read linked - waited for a stream that
                                         would never come: it says its hello only when its seat moves.
                                         A leader sends a beat every tick, so half a second of none
                                         from a leader still alive is a stream lost, and the hello is
                                         said again, at most once a second - the leader takes it as it
                                         takes any, from the counter this machine holds, a record that
                                         comes twice dropped by its counter, and a follow that started
                                         from now seated afresh. In the log, for the post-mortem. */
                                     if (wfg::pair::follows (seated.seat) && presence.linked (now, timeout)
                                           && ! linkReceiver.isLinked (now, 0.5)
                                           && now - streamAskedAt >= std::chrono::seconds (1))
                                     {
                                         streamAskedAt = now;
                                         engine.log().note ("pair: following a live leader and no beat for half a second - hello said again");
                                         announce();
                                     }

                                     const auto roundTrip = std::max (linkReceiver.roundTripToSay(),
                                                                      presence.roundTrip (now, timeout));

                                     /*  THIS MACHINE'S SOUND LINE (RD.9): the audio side's
                                         last block stamp on its own count - the count the
                                         Runner places launches on - fed once a tick, a
                                         stamp seen before not twice; forgotten when the
                                         audio side is another, whose count starts again.
                                         And the other host clock forgotten with the link,
                                         so a link that comes back measures afresh. */
                                     {
                                         const auto& counting = sessionClock.counting();

                                         if (&counting != soundLineSource)
                                         {
                                             soundLine.forget();
                                             soundLineSource = &counting;
                                             ++soundLineStarts;
                                         }

                                         /*  A COUNT THAT STANDS (audit 2026-12-26, B119):
                                             while the show is held no launch is mapped by a
                                             line drawn before it. */
                                         if (runner.showPaused())
                                             countsStoodAt = now;

                                         wfg::BlockStamp::Reading stamp;

                                         if (counting.lastBlock (stamp) && soundLine.feed (stamp, ticks.sampleRate()))
                                             ++soundLineStarts;

                                         if (! presence.linked (now, timeout) && hostOffset.line().valid)
                                             hostOffset.forget();
                                     }

                                     /*  THE MAP FROM THE LEADER'S SAMPLES TO THIS MACHINE'S,
                                         composed before the leader's records of this tick go
                                         in, so a `code.heard` and a seat are moved through it:
                                         the host clocks as this machine measured them when it
                                         dials, as the leader measured them when it is the
                                         one that dialled. Trusted or not by ClockMap's rules,
                                         held once trusted until its error doubles. */
                                     if (seated.seat == wfg::pair::Seat::following && follower.isFollowing())
                                     {
                                         const auto mine = hostOffset.line().valid;

                                         /*  THE LEADER'S LINE ONLY IF IT WAS SAID SINCE
                                             THE COUNTS STOOD (audit 2026-12-26, B119): a pause
                                             breaks both, and this machine's was drawn again
                                             before the leader's next word - so for a few
                                             tenths of a second after Play a launch read as
                                             late by the whole pause, and its sound was moved
                                             that far into its file. A PAUSE ALONE: this machine's
                                             own slip, or its audio side coming up, says nothing of
                                             the leader's clock, and with its line put aside for one
                                             a seat was placed a delay behind and stayed there - the
                                             hosted Windows runner, the same day. */
                                         clockMap = wfg::pair::ClockMap::compose (
                                             leaderLineAt > countsStoodAt ? leaderLine : wfg::pair::SoundLine {},
                                             soundLine.line(), mine ? hostOffset.line() : leaderMeasured,
                                             mine ? wfg::pair::ClockMap::MeasuredBy::follower
                                                  : wfg::pair::ClockMap::MeasuredBy::leader,
                                             clockTrusted);
                                     }
                                     else
                                     {
                                         clockMap = {};
                                     }

                                     clockTrusted = clockMap.trusted();
                                     follower.setClockMap (clockMap);

                                     if (follower.isFollowing())
                                     {
                                         //  The samples a main's code map is moved onto this clock at (TG.5).
                                         follower.setSampleRate (ticks.sampleRate());

                                         /*  WHEN THIS TICK WAS DUE, not when it ran: a
                                             tick run late reads the beats against
                                             the clock's own tick, not its lateness. */
                                         const auto lateBy = ticks.sampleRate() > 0
                                                               ? static_cast<double> (ticks.lateness())
                                                                   / static_cast<double> (ticks.sampleRate())
                                                               : 0.0;

                                         /*  AND WHERE THE MAP PUTS THE LEADER'S TICKS (BXU;
                                             audit 2026-12-26, B28): a sound clock that stood -
                                             an Apply, an outage, a dropped buffer - moves the
                                             two tick counts apart for good. */
                                         if (clockTrusted && ! held)
                                             if (const auto* said = follower.leaderClock();
                                                 said != nullptr && said->samplesPerTick > 0 && ticks.samplesPerTick() > 0)
                                             {
                                                 const auto theirTick = static_cast<double> (tickIndex - follower.offset());
                                                 const auto theirs = static_cast<double> (said->tickZero)
                                                                       + theirTick * static_cast<double> (said->samplesPerTick);
                                                 const auto zero = static_cast<double> (ticks.sampleForTick (0)
                                                                                          - sessionClock.sessionOffset());
                                                 follower.tickOffsetMapped ((clockMap.followerSampleOf (theirs) - zero)
                                                                              / static_cast<double> (ticks.samplesPerTick())
                                                                              - theirTick);
                                             }

                                         follower.setBothSending (seated.seat == wfg::pair::Seat::bothSending);
                                         follower.beforeTick (tickIndex,
                                                              now - std::chrono::duration_cast<wfg::pair::LinkClock::duration> (
                                                                        std::chrono::duration<double> (lateBy)),
                                                              roundTrip, held);

                                         if (const auto movedBy = follower.takeMoved(); movedBy != 0)
                                             engine.log().note ("pair: the two machines' ticks are "
                                                                  + std::to_string (movedBy)
                                                                  + " further apart than they were - followed at the new distance");

                                         /*  MOVED BY MORE THAN A SOUND IS EVER SAID TO BE OUT
                                             BY, all together since the last seat: the leader is
                                             asked where it is, as Realign asks, so what plays
                                             already is put right too. */
                                         if (! seatAsked && follower.wantsSeat (inStep.inStep()))
                                             pairing.realignAsked = true;

                                         //  And one asked for that has not come, again (proofread 2026-12-28, 02-pair F9).
                                         if (follower.seatOverdue (now, seatAsked && follower.seats() == seatsBefore))
                                             pairing.realignAsked = true;

                                         /*  A cleared ledger: relays the leader never
                                             answered while the link stayed up are no
                                             takeover's to settle (AGJ). */
                                         if (seated.seat == wfg::pair::Seat::following)
                                             followGate.expire (now, 2.0 * timeout);
                                     }

                                     /*  WHERE THIS TICK'S LAUNCHES GO (RD.9, AFS;
                                         cue::Runner::LaunchPlacing), said to the Runner
                                         before its hooks run: on this machine's tick grid
                                         with the follower's Δ added while it leads a
                                         follower (one until the follower has said it); on
                                         the leader's samples while it follows with the map
                                         trusted and the leader's lead of this slot known;
                                         else as they always were - a follower not yet
                                         mapped adding the extra lead its leader adds, so
                                         its sounds stay on the record clock. The tick grid
                                         on the count the launches are placed on. */
                                     {
                                         wfg::cue::Runner::LaunchPlacing placing;
                                         placing.tickZero = ticks.sampleForTick (0) - sessionClock.sessionOffset();
                                         placing.gridKnown = true;

                                         if (seated.seat == wfg::pair::Seat::following && follower.isFollowing()
                                               && follower.delayFixed())
                                         {
                                             if (const auto* said = follower.leaderClock(); said != nullptr && said->onTicks)
                                             {
                                                 placing.extraLeadTicks = said->extraTicks;

                                                 if (clockTrusted && said->samplesPerTick > 0)
                                                 {
                                                     placing.mapped = true;
                                                     placing.map = clockMap;
                                                     placing.offsetTicks = follower.offset();
                                                     placing.leaderTickZero = said->tickZero;
                                                     placing.leaderSamplesPerTick = said->samplesPerTick;
                                                     placing.leaderLeadTicks = said->leadTicks;
                                                 }
                                             }
                                         }
                                         else if (seated.seat == wfg::pair::Seat::leading && linkStream.followerCount() > 0)
                                         {
                                             const auto& heard = linkStream.followerClock();
                                             placing.onTicks = true;
                                             placing.extraLeadTicks = heard.has_value() && heard->delay > 0 ? heard->delay : 1;
                                         }

                                         runner.setLaunchPlacing (placing);
                                     }

                                     //  WHAT THIS MACHINE KNOWS THIS TICK.
                                     situation.role = pairRole;
                                     situation.linked = pairRole != wfg::pair::Role::none && presence.linked (now, timeout);
                                     situation.fresh = ranNothing;
                                     situation.peerHeardHere = presence.heardSince (seatTakenAt);
                                     situation.peerToldToHold = wfg::pair::byAnOperator (seated.reason)
                                                                  && std::chrono::duration<double> (now - seatTakenAt).count() <= timeout;

                                     if (presence.saidCount() != peerSaidSeen)
                                     {
                                         peerSaidSeen = presence.saidCount();
                                         const auto& peer = presence.peer();

                                         situation.peerSeat = peer.described ? wfg::pair::seatNamed (peer.state)
                                                                             : std::optional<wfg::pair::Seat> {};
                                         situation.peerFresh = peer.fresh;
                                         situation.peerRole = wfg::pair::roleNamed (peer.role);
                                         situation.peerStream = peer.ownStream;
                                     }

                                     situation.streamLive = linkReceiver.isLinked (now, timeout)
                                                              || std::chrono::duration<double> (now - followSince).count() <= timeout;
                                     situation.leaderChanged = ! followedStream.empty() && ! situation.peerStream.empty()
                                                                 && situation.peerStream != followedStream;

                                     /*  ONE MOVE AT A TIME: none while the last one's
                                         record is on its way (it is applied this
                                         very tick, and acted on at its end). */
                                     auto orders = presence.takeOrders();

                                     if (pairing.seatCount == seatActedOn && ! inFlight.has_value())
                                     {
                                         std::optional<wfg::pair::Move> move;

                                         if (pairing.asked.has_value())
                                             move = wfg::pair::asked (seated, *pairing.asked, situation);
                                         else if (! orders.empty())
                                             move = wfg::pair::ordered (seated, orders.back(), situation);
                                         else
                                             move = wfg::pair::decide (seated, situation);

                                         pairing.asked.reset();

                                         if (move.has_value())
                                         {
                                             /*  A FOLLOWER THAT STOPS FOLLOWING applies
                                                 what it holds of the leader first, at
                                                 once and still holding: the leader sent
                                                 those to the devices before its stream
                                                 carried them (RD.6). */
                                             if (wfg::pair::follows (seated.seat) && ! wfg::pair::follows (move->to))
                                                 follower.stop();

                                             engine.submit (wfg::origin::engine, move->command(),
                                                            { wfg::osc::Value::string (wfg::pair::wordOf (move->role)),
                                                              wfg::osc::Value::string (wfg::pair::wordOf (move->to)),
                                                              wfg::osc::Value::string (move->reason) });
                                             inFlight = std::move (move);
                                         }
                                     }

                                     /*  SEATED AGAIN, AS AN OPERATOR ASKED (RD.8,
                                         `pair.realign`): the leader is asked where
                                         it is, down the one path relays take; its
                                         position comes in the stream's order, and
                                         the alarm says a seat is on its way. */
                                     if (pairing.realignAsked)
                                     {
                                         pairing.realignAsked = false;

                                         if (seated.seat == wfg::pair::Seat::following
                                               && toLeader (wfg::pair::wire::encode (wfg::pair::wire::seat, {})))
                                             seatAsked = true;
                                     }
                                 }

                                 /*  THE HANDS FIRST (plan decision 13): what the
                                     surfaces did since the last tick reaches the
                                     queue before the Runner's hook reads the
                                     trims and the touches it decides edges from,
                                     so a fader's write and the edge it causes
                                     land in the same order every time. */
                                 /*  ON THE PASS COUNT, NOT THE TICK (PRD §3.34): a
                                     double Stop's window, a kill's flash and a
                                     blink are the surfaces' own time, never a
                                     record's, and must keep moving while the show
                                     is held - two Stops a minute apart while
                                     paused are two Esc, not a double Esc. */
                                 if (surfaceBridge->beforeTick ([&engine] (wfg::Event event)
                                                                {
                                                                    return engine.submit (std::move (event));
                                                                },
                                                                ticks.passCount()))
                                     parameters.markStale();

                                 /*  AND THE STREAM DECKS' HANDS (namespace draft
                                     §95), beside the surfaces' and for their reason. */
                                 if (deckBridge->beforeTick ([&engine] (wfg::Event event)
                                                             {
                                                                 return engine.submit (std::move (event));
                                                             },
                                                             ticks.passCount()))
                                     parameters.markStale();

                                 /*  AND WHAT THE BINDINGS HEARD (namespace draft
                                     §74, BD.9), one write a binding, beside the
                                     surfaces' and for the same reason. */
                                 bindingBridge.beforeTick ([&engine] (wfg::Event event)
                                                           {
                                                               return engine.submit (std::move (event));
                                                           });

                                 /*  WHAT THE DEVICES SAID since the last tick
                                     (namespace draft 45, O.8): the newest value
                                     per address, a tick's worth at most - so a
                                     device's stream never crowds out a GO - as
                                     logged records a replay applies again. */
                                 for (auto& said : heardBox.drain (256))
                                 {
                                     std::vector<wfg::osc::Value> heardArgs {
                                         wfg::osc::Value::string (said.mountId),
                                         wfg::osc::Value::string (said.address) };
                                     heardArgs.insert (heardArgs.end(), said.values.begin(), said.values.end());

                                     /*  AND THE ANSWER SOMEBODY WAITS FOR (namespace
                                         draft §57, AFL; DP.10): a device asked on
                                         the wire answers as a report of its own,
                                         and the one a verified cue is waiting on is
                                         the read-back too - both logged, so a
                                         replay reaches the same verdict. */
                                     if (runner.awaitsReadback (said.mountId, said.address))
                                         engine.submit ("mount:" + said.mountId, "mount.readback", heardArgs);

                                     engine.submit ("mount:" + said.mountId, "mount.heard", std::move (heardArgs));
                                 }

                                 /*  AND WHAT THE BROKERS SENT (namespace draft §67,
                                     ANE, ANI; MQ.3): each device's packets to its
                                     session - a publish comes back as what the show
                                     hears, written into the namespace under the
                                     origin `mqtt:<id>` as a connection's are under
                                     `link:<id>`, so the hearing rule gives it to the
                                     device and the log holds it; then the session's
                                     own tick, its packets to the link, a broker gone
                                     silent opened again, its sentence noted. */
                                 for (auto& [mountId, packets] : mqttLinks.takePackets (64))
                                 {
                                     const auto found = mqttSessions.find (mountId);
                                     if (found == mqttSessions.end())
                                         continue;

                                     for (const auto& bytes : packets)
                                     {
                                         const auto decoded = wfg::mqtt::decode (bytes);
                                         if (! decoded.ok)
                                             continue;

                                         if (const auto heard = found->second.feed (decoded.packet, ticks.passCount()))
                                             nameSpace.write ("mqtt:" + mountId,
                                                              wfg::osc::Packet::message (heard->address, heard->values));
                                     }
                                 }

                                 for (auto& [mountId, mqttSession] : mqttSessions)
                                 {
                                     /*  The keepalive on the cadence (PRD §3.34): a
                                         broker drops a session it has not heard
                                         from, paused or not. */
                                     for (const auto& packet : mqttSession.tick (mqttLinks.stateOf (mountId), ticks.passCount()))
                                     {
                                         std::string problem;
                                         if (const auto bytes = wfg::mqtt::encode (packet, problem))
                                             mqttLinks.sendPacket (mountId, *bytes);
                                     }

                                     if (mqttSession.takeReopenWish())
                                         mqttLinks.reopen (mountId);

                                     if (! mqttSession.problem().empty())
                                         mqttLinks.note (mountId, mqttSession.problem());
                                 }

                                 /*  WHAT THE DEVICES THAT TELL NEED TOLD (DP.10):
                                     every nine seconds, an X32's /xremote, which
                                     it keeps for ten, and a subscription the
                                     file spells; a MIDI console's shapes learned
                                     again when the table changed. */
                                 /*  NONE WHILE THE MACHINE HOLDS (RD.1, AGG): a
                                     keep-alive is a send, and the console keeps
                                     its feedback for the machine that sends. */
                                 if (cadence % 450 == 0 && ! machineHold.held())
                                     for (const auto& mountId : wfg::tree::declaredMountIds (document))
                                     {
                                         const auto* declaration = mounts.declarationOf (mountId);

                                         if (declaration == nullptr || ! declaration->rx || ! mounts.isLoaded (mountId))
                                             continue;

                                         if (declaration->readback == "xremote")
                                             sender.queue (mountId, wfg::tree::MountSender::destinationFor (*declaration), "/xremote", wfg::osc::Values {});
                                         else if (declaration->readback == "subscribe" && declaration->wire == "ssc")
                                         {
                                             //  A Sennheiser subscription, the file's JSON whole (§124, BES).
                                             const auto text = mounts.subscribeTemplateOf (mountId);
                                             if (! text.empty())
                                                 datagramLinks.sendPacket (mountId, std::vector<std::uint8_t> (text.begin(), text.end()));
                                         }
                                         else if (declaration->readback == "subscribe")
                                             if (const auto line = mounts.subscribeTemplateOf (mountId); ! line.empty())
                                                 if (const auto parsed = wfg::tree::wire::parseSubscribe (line))
                                                     sender.queue (mountId, wfg::tree::MountSender::destinationFor (*declaration),
                                                                   parsed->first, parsed->second);
                                     }

                                 if (echoesLearnedAt != mounts.revision())
                                 {
                                     echoesLearnedAt = mounts.revision();

                                     for (const auto& mountId : wfg::tree::declaredMountIds (document))
                                         if (const auto* declaration = mounts.declarationOf (mountId);
                                             declaration != nullptr && declaration->wire == "midi" && mounts.isLoaded (mountId))
                                             echoes.learn (mountId, mounts.nodesOf (mountId), declaration->midiChannel);
                                         else
                                             echoes.forget (mountId);
                                 }

                                 /*  WHAT TO LISTEN TO, from what is armed: the
                                     listener's thread connects and tells the
                                     devices, and lets them go when nothing is.
                                     Nothing while the machine holds (RD.1, AGG):
                                     a LISTEN is a request put to a device. */
                                 listener.want (machineHold.held() ? wfg::tree::MountListener::Wanted {}
                                                                   : runner.listenWanted());

                                 /*  WHAT THE SERIAL PORTS READ since the last tick
                                     (namespace draft §51, PC.10): a line a record,
                                     at most 64 a port a tick - the rest the next
                                     tick - origin `serial:<id>`, as a device's
                                     report is `mount:<id>`. */
                                 for (auto& [port, lines] : serialPorts.takeLines (64))
                                     for (auto& line : lines)
                                         engine.submit ("serial:" + port, "serial.heard",
                                                        { wfg::osc::Value::string (port),
                                                          wfg::osc::Value::string (std::move (line)) });

                                 /*  AND THE OSC A DEVICE ON A SLIP PORT SENT
                                     (PC.11), taken as a datagram is - its own
                                     report heard as `mount.heard`, anything else
                                     written or fired - under the origin
                                     `serial:<id>`. A packet that does not decode
                                     is dropped, as a datagram that does not is. */
                                 for (auto& [port, packets] : serialPorts.takePackets (64))
                                     for (const auto& bytes : packets)
                                         if (const auto decoded = wfg::osc::decode (bytes.data(), bytes.size()); decoded.ok)
                                             nameSpace.write ("serial:" + port, decoded.packet);

                                 /*  AND WHAT A DEVICE OVER A CONNECTION SENT
                                     (namespace draft §57, DP.6), the same way,
                                     under the origin `link:<id>`. */
                                 for (auto& [mountId, packets] : links.takePackets (64))
                                 {
                                     /*  A MIDI CONSOLE'S ECHOES down its link (DP.10),
                                         raw bytes, by its shapes; an OSC packet as
                                         before. */
                                     const auto* declaration = mounts.declarationOf (mountId);

                                     if (declaration != nullptr && declaration->wire == "midi")
                                     {
                                         if (declaration->rx)
                                             for (const auto& bytes : packets)
                                                 for (const auto& heard : echoes.feed (mountId, bytes))
                                                     heardBox.takeFrom (mountId, heard.address, heard.values);
                                         continue;
                                     }

                                     for (const auto& bytes : packets)
                                         if (const auto decoded = wfg::osc::decode (bytes.data(), bytes.size()); decoded.ok)
                                             nameSpace.write ("link:" + mountId, decoded.packet);
                                 }

                                 /*  AND WHAT A SENNHEISER RECEIVER ANSWERED (namespace
                                     draft §124, BES): a JSON message a datagram, every
                                     property it holds heard at its path under the
                                     prefix, valued as the node is typed; an error the
                                     device's last reply. One that does not parse is
                                     dropped, as an OSC datagram that does not decode. */
                                 for (auto& [mountId, packets] : datagramLinks.takePackets (64))
                                 {
                                     const auto* declaration = mounts.declarationOf (mountId);
                                     const auto roots = declaration != nullptr ? wfg::tree::prefixesOf (declaration->prefix)
                                                                               : std::vector<std::string> {};
                                     if (roots.empty())
                                         continue;

                                     const auto root = roots.front() == "/" ? std::string {} : roots.front();

                                     for (const auto& bytes : packets)
                                     {
                                         const auto parsed = wfg::json::parse (std::string_view (reinterpret_cast<const char*> (bytes.data()),
                                                                                                 bytes.size()));
                                         if (! parsed.ok())
                                             continue;

                                         if (const auto error = wfg::tree::wire::sscErrorOf (*parsed.value); ! error.empty())
                                             engine.submit ("link:" + mountId, "mount.replied",
                                                            { wfg::osc::Value::string (mountId),
                                                              wfg::osc::Value::string ("error"),
                                                              wfg::osc::Value::string (error) });

                                         for (const auto& [relative, value] : wfg::tree::wire::sscLeavesOf (*parsed.value))
                                             if (const auto* node = mounts.nodeAt (root + relative); node != nullptr)
                                                 if (auto values = wfg::tree::wire::sscValuesOf (value, node->typeTags); ! values.empty())
                                                     nameSpace.write ("link:" + mountId,
                                                                      wfg::osc::Packet::message (root + relative, std::move (values)));
                                     }
                                 }

                                 /*  AND WHAT A BASE STATION SAID (namespace draft §124,
                                     BET): an event, an object keyed by resource path; a
                                     reply, the resource a request asked for; each heard
                                     field by field under the prefix - a pack under its
                                     identifier, typed by its node where the file has
                                     one and by its JSON where it cannot (a pack's id is
                                     the base station's, not the file's). An error is the
                                     device's last reply. */
                                 for (const auto& said : sscV2.take (64))
                                 {
                                     const auto* declaration = mounts.declarationOf (said.id);
                                     const auto roots = declaration != nullptr ? wfg::tree::prefixesOf (declaration->prefix)
                                                                               : std::vector<std::string> {};
                                     if (roots.empty())
                                         continue;

                                     if (said.kind == "error")
                                     {
                                         engine.submit ("link:" + said.id, "mount.replied",
                                                        { wfg::osc::Value::string (said.id),
                                                          wfg::osc::Value::string ("error"),
                                                          wfg::osc::Value::string (said.path + ": " + said.text) });
                                         continue;
                                     }

                                     const auto parsed = wfg::json::parse (said.text);
                                     if (! parsed.ok())
                                         continue;

                                     const auto root = roots.front() == "/" ? std::string {} : roots.front();
                                     const auto ids = mounts.collectionIdsOf (said.id);
                                     std::vector<std::pair<std::string, wfg::json::Value>> leaves;

                                     if (said.kind == "event" && parsed.value->isObject())
                                     {
                                         for (const auto& [resource, entities] : parsed.value->asObject())
                                             for (auto& leaf : wfg::tree::wire::sscV2LeavesOf (resource, entities, ids))
                                                 leaves.push_back (std::move (leaf));
                                     }
                                     else if (said.kind == "reply")
                                     {
                                         leaves = wfg::tree::wire::sscV2LeavesOf (said.path, *parsed.value, ids);
                                     }

                                     for (const auto& [where, entity] : leaves)
                                     {
                                         const auto* node = mounts.nodeAt (root + where);
                                         auto values = wfg::tree::wire::sscValuesOf (entity, node != nullptr ? node->typeTags : std::string {});
                                         if (! values.empty())
                                             nameSpace.write ("link:" + said.id, wfg::osc::Packet::message (root + where, std::move (values)));
                                     }
                                 }

                                 /*  AND THE LINES A CONSOLE SAID DOWN ITS LINK (the
                                     rcp wire, namespace draft §57, DP.7): NOTIFY is
                                     the device reporting a parameter - heard, as its
                                     datagram would be, at the node the preset
                                     spells for it, the first of the addresses it
                                     might be that the mount has; OK, OKm and ERROR
                                     answer a line it was sent, logged as
                                     mount.replied. */
                                 for (auto& [mountId, lines] : links.takeLines (64))
                                     for (const auto& line : lines)
                                     {
                                         /*  A CONSOLE ON THE LINE WIRE (DP.8)
                                             answers in its own words - a telnet
                                             prompt, an echo, a sentence - kept as
                                             the last reply, printable only, under
                                             the word `line`. */
                                         if (document.getAttribute ("/godot/mount/" + mountId + "/wire")
                                               .value_or (std::string ("osc")) == "line")
                                         {
                                             if (const auto said = wfg::tree::wire::printableLine (line); ! said.empty())
                                                 engine.submit ("link:" + mountId, "mount.replied",
                                                                { wfg::osc::Value::string (mountId),
                                                                  wfg::osc::Value::string ("line"),
                                                                  wfg::osc::Value::string (said) });
                                             continue;
                                         }

                                         /*  A SHURE RECEIVER (namespace draft §124,
                                             BER): a REP is the receiver telling, heard
                                             at the first of its addresses the device
                                             has, under its prefix, valued as the node
                                             spells it; a SAMPLE its meters, field by
                                             field through the file's layouts; REP ERR
                                             a command it refused, the last reply. */
                                         if (const auto* declaration = mounts.declarationOf (mountId);
                                             declaration != nullptr && declaration->wire == "shure")
                                         {
                                             const auto said = wfg::tree::wire::parseShureFrame (line);
                                             const auto roots = wfg::tree::prefixesOf (declaration->prefix);

                                             if (! said.has_value() || roots.empty())
                                                 continue;

                                             const auto root = roots.front() == "/" ? std::string {} : roots.front();
                                             const auto hear = [&] (const std::string& relative,
                                                                    const std::vector<wfg::tree::wire::ShureToken>& tokens)
                                             {
                                                 const auto* node = mounts.nodeAt (root + relative);
                                                 if (node == nullptr)
                                                     return false;

                                                 const wfg::tree::wire::ShureSpec spec { node->shureOffset(), node->shureBraces(), node->shurePad() };
                                                 nameSpace.write ("link:" + mountId,
                                                                  wfg::osc::Packet::message (root + relative,
                                                                                             wfg::tree::wire::shureValuesOf (tokens, spec, node->typeTags)));
                                                 return true;
                                             };

                                             if (said->word == "REP" && said->parameter == "ERR")
                                                 engine.submit ("link:" + mountId, "mount.replied",
                                                                { wfg::osc::Value::string (mountId),
                                                                  wfg::osc::Value::string ("ERR"),
                                                                  wfg::osc::Value::string (said->text) });
                                             else if (said->word == "REP")
                                             {
                                                 for (const auto& [relative, tokens] : wfg::tree::wire::shureAddressesOf (*said))
                                                     if (hear (relative, tokens))
                                                         break;
                                             }
                                             else if (said->word == "SAMPLE")
                                             {
                                                 for (const auto& [relative, token] : wfg::tree::wire::shureSampleOf (*said, mounts.sampleLayoutsOf (mountId)))
                                                     hear (relative, { token });
                                             }

                                             continue;
                                         }

                                         if (const auto said = wfg::tree::wire::parseRcpLine (line))
                                         {
                                             /*  A NOTIFY is the console reporting; an
                                                 OK to a get is its answer, the same
                                                 report with the value after the
                                                 indexes (DP.10). */
                                             if (said->word == "NOTIFY" || (said->word == "OK" && said->verb == "get"))
                                             {
                                                 for (const auto& address : wfg::tree::wire::rcpAddressesOf (*said))
                                                     if (mounts.nodeAt (address) != nullptr)
                                                     {
                                                         nameSpace.write ("link:" + mountId,
                                                                          wfg::osc::Packet::message (address, said->values));
                                                         break;
                                                     }
                                             }
                                             else if (said->word == "OK" || said->word == "OKm" || said->word == "ERROR")
                                             {
                                                 engine.submit ("link:" + mountId, "mount.replied",
                                                                { wfg::osc::Value::string (mountId),
                                                                  wfg::osc::Value::string (said->word),
                                                                  wfg::osc::Value::string (said->text) });
                                             }
                                         }
                                     }

                                 /*  A SAVE IN PLUGDATA, IN PD OR IN THE SYSTEM'S EDITOR
                                     comes from the editors' own thread, a `node.set`
                                     from `pd` or `editor` (namespace draft §51, ACN;
                                     §66, AMU): told here only whether the show takes one. */
                                 editorDesk.setLocked (document.isLocked());

                                 /*  THE PUCK, wanted while a curve with a
                                     movement is armed, and during a pass each
                                     push stepped into one logged `curve.ride` -
                                     the hardware read there, decided here. */
                                 spaceMouse.want (wfg::cue::puckWanted (document, curveTable)
                                                    || runner.processesWantPuck());

                                 /*  AND ITS AXES FOR A PROCESS CUE'S PATCH that
                                     hears `/godot/puck` (namespace draft §51, PC.3). */
                                 {
                                     const auto puck = spaceMouse.read();
                                     runner.notePuck (puck.live ? std::optional<std::array<double, 6>> (puck.state.axes)
                                                                : std::nullopt);
                                 }

                                 if (curveTable.recording)
                                     if (const auto puck = spaceMouse.read(); puck.live)
                                         if (auto pushed = wfg::cue::puckRides (document, &mounts, curveTable,
                                                                                puck.state.axes, 1.0 / 50.0);
                                             ! pushed.empty())
                                             engine.submit ("surface:spacemouse", "curve.ride", std::move (pushed));

                                 /*  THE SHOW'S OWN TIME, and only while it runs (PRD §3.34): a
                                     frozen pass - an outage, the show held - hears everything
                                     above and moves nothing below. No Runner hook, no renderer
                                     or MTC clock fed from a count that stands, no code read and
                                     no clock trigger crossed; Play goes on from where this stood. */
                                 if (! held)
                                 {
                                     /*  NOT ON THE TICK A SEAT GOES IN (RD.8): what the
                                         Runner's hooks would decide now they would
                                         decide on the state the seat replaces, and
                                         it would be applied after the seat, on the
                                         leader's state - a member spawned under a
                                         scene the seat ended, a standby prepared
                                         under names drawn before the seat. The seat
                                         is the leader's tick, its hooks and all, and
                                         this machine's own hooks go on from the next. */
                                     if (audioState.settingsStatus != "applying" && follower.seats() == seatsBefore)
                                         runner.beforeTick (engine, tickIndex);

                                     /*  THE RENDERER'S CLOCK, every tick and
                                         whatever the audio settings are doing - the
                                         clock the points were placed on - and the
                                         show's canvases and outputs when they
                                         changed. Stores into the region; nothing
                                         waits. */
                                     videoHost.tick (runner.videoClockNow(), runner.videoSampleRate(),
                                                     heldAtOnCount (runner.videoClockNow()));

                                     /*  AND MTC'S (namespace draft §59, TC.5): the
                                         same pair - the audio's samples when there
                                         is audio, the tick's count without, so MTC
                                         runs on a machine with no interface - for
                                         the MIDI sender's lane to draw its own line
                                         from, and the interface's output latency it
                                         holds the code back by (AHP): the
                                         `audio/outputLatency` the audio side's
                                         record writes, handed over when it changes
                                         (TC.6). A store each; nothing waits. */
                                     const auto clockSample = runner.videoClockNow();
                                     const auto clockNanos = std::chrono::duration_cast<std::chrono::nanoseconds> (
                                                                 std::chrono::steady_clock::now().time_since_epoch()).count();
                                     const auto clockRate = runner.videoSampleRate();

                                     midiOut.feedClock (clockSample, clockNanos, clockRate, heldAtOnCount (clockSample));

                                     /*  AND MTC COMING IN (namespace draft §60, TG.4;
                                         AIM): the port `sync/mtcIn` names and whether
                                         its `rx` is on, read once a show revision -
                                         the input told which port to take the code
                                         off, the reader whether to read it - then the
                                         reader's own clock line fed the very pair the
                                         lane was, and everything the input took since
                                         the last tick read in order, each moment a
                                         sample on that line. TG.4 keeps what it read
                                         and does nothing more with it: TG.5's watcher
                                         fits its line through it. Nothing is logged,
                                         and nothing waits but for the inbox's one
                                         take. */
                                     if (const auto revision = document.showRevision(); revision != mtcRevisionSeen)
                                     {
                                         mtcRevisionSeen = revision;
                                         const auto setting = wfg::midi::mtcInOf (document);
                                         midiIn.listenForMtcOn (setting.port);
                                         mtcInput.configure (setting);

                                         /*  AND THE SOURCES THE WATCHERS NAME (TG.5): the
                                             input `sync/ltcIn` names when it is an
                                             `<Input>`, the port MTC is read on; a source
                                             changed starts its watcher afresh. And the
                                             show's rate, which a code is read at when
                                             nothing better says (AIL). */
                                         const auto ltcIn = document.getAttribute ("/godot/sync/ltcIn").value_or (std::string {});
                                         const auto input = ltcIn.empty() ? juce::ValueTree {} : document.findById (ltcIn);
                                         const auto ltcNow = input.isValid() && input.hasType ("Input") ? "ltc:" + ltcIn : std::string {};
                                         const auto mtcNow = setting.port.empty() ? std::string {} : "mtc:" + setting.port;

                                         if (ltcNow != ltcSource)
                                         {
                                             ltcSource = ltcNow;
                                             ltcWatch.forget();
                                         }

                                         if (mtcNow != mtcSource)
                                         {
                                             mtcSource = mtcNow;
                                             mtcWatch.forget();
                                         }

                                         const auto showRate = wfg::timecode::rateFromWord (
                                                                   document.getAttribute ("/godot/sync/frameRate").value_or (std::string {}))
                                                                   .value_or (wfg::timecode::Rate::fps25);
                                         ltcWatch.setShowRate (showRate);
                                         mtcWatch.setShowRate (showRate);

                                         /*  AND WHETHER ANYTHING READS EACH CODE (TG.11's
                                             faults, part 2): a time group on `ltc` or on
                                             `mtc` anywhere in the show, as the clock's is
                                             read below. Only then are a watcher's turns
                                             written: a code arriving at a show that reads
                                             none is what the machine happened to hear,
                                             not anything somebody decided (PRD §4.10), and
                                             TG.11 measured MTC's watcher writing every
                                             second or two with no MTC group at all. The
                                             watcher goes on all the same - the decoding,
                                             the line, the readouts (below, in the after
                                             hook), a backup's too (redundancy constraint
                                             2) - and a group appearing is said at once:
                                             `jumped` on the line it kept while the code
                                             runs, `stopped` where it stopped, as when a
                                             code appears. */
                                         ltcWritten = document.holdsTimeGroupOn ("ltc");
                                         mtcWritten = document.holdsTimeGroupOn ("mtc");
                                         ltcWatch.setWriting (ltcWritten);
                                         mtcWatch.setWriting (mtcWritten);

                                         /*  AND WHETHER THE WALL CLOCK IS A SOURCE (TG.6):
                                             a time group on `clock` anywhere in the show.
                                             One that goes is forgotten, so the clock's
                                             first reading after one comes back is a
                                             `jumped` - nothing about the clock is in the
                                             log of a show that never used it. */
                                         if (const auto watchedNow = document.holdsTimeGroupOn ("clock");
                                             watchedNow != clockWatched)
                                         {
                                             clockWatched = watchedNow;
                                             clockWatch.forget();
                                         }
                                     }

                                     /*  A COUNT THAT MOVED UNDER THE STEADY CLOCK -
                                         an outage's end, an apply that opened another
                                         interface, the session's clock rebased: the
                                         flag the clock triggers below forget by, taken
                                         here so MTC's reader forgets its count's line
                                         on the same tick (TG.11's faults, part 2).
                                         That line holds a slip two seconds before it
                                         believes it, since a count running late looks
                                         like one (timecode/CountLine.h); a count that
                                         moved for a reason the engine knows is no
                                         guess. */
                                     const auto countMoved = clockForget.exchange (false);

                                     if (countMoved)
                                         mtcInput.forgetClock();

                                     if (codeForget.exchange (false))
                                     {
                                         ltcWatch.forget();
                                         mtcWatch.forget();
                                     }

                                     mtcInput.feedClock (clockSample, clockNanos, clockRate);
                                     mtcInput.drain (midiIn.mtcInbox());

                                     /*  THE CODES COMING IN, WATCHED, AND THEIR TURNS
                                         SAID (namespace draft §60, TG.5; AIO, AIQ,
                                         AIR). What the audio side read of LTC since
                                         the last tick, and what the MTC reader made of
                                         its port, fed to their watchers in order, each
                                         on Go.dot's own samples; then each says its
                                         turn, if this tick has one, as `code.heard`
                                         from the source's own origin - submitted here,
                                         where the clock triggers are, so it is applied
                                         in the tick it was decided at. Latency as the
                                         audio side's logged record says it: an LTC
                                         frame is heard the input's and the output's
                                         latency before the sample it came in on, an
                                         MTC piece the output's (AIQ). The grace a
                                         silence is given is a tick and a block: how
                                         late a frame can reach this hook. A machine
                                         that has just stopped following says its own
                                         state first, whatever it last said, so a
                                         takeover finds the codes locked (AIP). A show
                                         naming no source pays an empty take of the
                                         audio side's frames and two string tests. */
                                     {
                                         const auto rate = runner.videoSampleRate();
                                         const auto grace = static_cast<std::int64_t> (ticks.samplesPerTick())
                                                              + (runner.player() != nullptr ? runner.player()->blockSize() : 0);

                                         ltcWatch.setSampleRate (rate);
                                         ltcWatch.setGrace (grace);
                                         ltcWatch.setLatency (static_cast<std::int64_t> (audioState.inputLatency)
                                                                + static_cast<std::int64_t> (audioState.outputLatency));
                                         mtcWatch.setSampleRate (rate);
                                         mtcWatch.setGrace (grace);
                                         mtcWatch.setLatency (static_cast<std::int64_t> (audioState.outputLatency));

                                         if (auto* const audioSide = runner.player(); audioSide != nullptr)
                                         {
                                             audioSide->takeHeardLtc (ltcHeard);

                                             if (! ltcSource.empty())
                                                 for (const auto& ltcFrame : ltcHeard)
                                                     ltcWatch.hear (ltcFrame);
                                         }

                                         if (! mtcSource.empty())
                                         {
                                             for (const auto& observation : mtcInput.observations())
                                                 mtcWatch.hear (observation);

                                             mtcWatch.heardAt (mtcInput.lastHeardSample());
                                         }

                                         const auto say = [&engine] (const std::string& source,
                                                                     const std::optional<wfg::timecode::CodeSaid>& said)
                                         {
                                             if (said.has_value())
                                                 engine.submit (source, wfg::timecode::codeheard::command,
                                                                wfg::timecode::codeHeardArgs (source, *said));
                                         };

                                         if (codeResayOwed)
                                         {
                                             codeResayOwed = false;

                                             if (! ltcSource.empty())
                                                 say (ltcSource, ltcWatch.resay());

                                             if (! mtcSource.empty())
                                                 say (mtcSource, mtcWatch.resay());

                                             //  The clock's line as this machine reads it, from last tick (TG.6).
                                             if (clockWatched)
                                                 say (clockOrigin, clockWatch.resay());
                                         }

                                         if (! ltcSource.empty())
                                             say (ltcSource, ltcWatch.update (clockSample));

                                         if (! mtcSource.empty())
                                             say (mtcSource, mtcWatch.update (clockSample));
                                     }

                                     if (audioState.outputLatency != mtcLatencyTold)
                                     {
                                         midiOut.setTimecodeOutputLatency (audioState.outputLatency);
                                         mtcLatencyTold = audioState.outputLatency;
                                     }

                                     if (const auto revision = document.showRevision();
                                         revision != videoRevisionSeen || document.isLocked() != videoLockSeen)
                                     {
                                         videoRevisionSeen = revision;
                                         videoLockSeen = document.isLocked();
                                         videoHost.configure (document);
                                     }

                                     /*  THE PICKED CUE'S TILE (§47, AAH): asked again
                                         when the window wants another cue or second,
                                         and when the show moved - an edit is seen in
                                         the tile as it is on a projector. */
                                     {
                                         std::string tileCue;
                                         double tileSeconds = 0.0;
                                         std::uint64_t tileSerial = 0;

                                         {
                                             const std::lock_guard<std::mutex> hold { tileWish.lock };
                                             tileCue = tileWish.cue;
                                             tileSeconds = tileWish.seconds;
                                             tileSerial = tileWish.serial;
                                         }

                                         const auto revision = document.showRevision();

                                         const auto rendersNow = renderer.changes();
                                         const auto fieldsNow = textFields.revision();
                                         const auto fontsNow = fontShelf.changes();

                                         if (tileSerial != tileWishSeen
                                               || (! tileCue.empty() && (revision != tileRevisionSeen || rendersNow != tileRendersSeen
                                                                            || fieldsNow != tileFieldsSeen || fontsNow != tileFontsSeen)))
                                         {
                                             tileWishSeen = tileSerial;
                                             tileRevisionSeen = revision;
                                             tileRendersSeen = rendersNow;
                                             tileFieldsSeen = fieldsNow;
                                             tileFontsSeen = fontsNow;

                                             const auto carried = fontShelf.current();
                                             auto spec = tileCue.empty() ? wfg::video::LayerSpec {}
                                                                         : wfg::cue::pictureSpecOf (document, tileCue, mediaFolder,
                                                                                                    nullptr, &textFields, carried.get(),
                                                                                                    &mediaLocator);

                                             if (spec.source.empty())
                                             {
                                                 videoHost.hideTile();
                                                 tileFileShown.clear();
                                             }
                                             else
                                             {
                                                 spec.id = tileCue;
                                                 const auto opacity = wfg::osc::parseDouble (document.getAttribute ("/godot/cue/" + tileCue + "/opacity")
                                                                                                 .value_or (std::string {})).value_or (100.0);

                                                 /*  A MOVIE BEING EDITED (namespace draft §55.13, ADV
                                                     amended): its render at the window's second -
                                                     the dissolves as they play - or, while there is
                                                     none yet, the source's frame where the edit maps
                                                     it, nothing in its silence. The window never knows. */
                                                 const auto frame = wfg::cue::tileFrameOf (document.findById (tileCue), tileSeconds,
                                                                                         mediaInfo.durations().get(),
                                                                                         renderer.snapshot().get());

                                                 if (spec.source == "movie" && ! frame.file.empty())
                                                     spec.file = mediaFolder.empty()
                                                                   ? wfg::audio::resolveMediaPath (mediaFolder, frame.file)
                                                                   : mediaLocator.locate (frame.file).path;

                                                 tileFileShown = spec.source == "movie" ? frame.file : std::string {};
                                                 videoHost.showTile (spec, frame.seconds, frame.shown ? opacity / 100.0 : 0.0);
                                             }
                                         }
                                     }

                                     {
                                         /*  Both clocks, the steady one read either
                                             side of the wall clock. The microseconds
                                             between the reads are nothing beside the
                                             two seconds a trigger's step has to
                                             exceed; the bracket's middle is the
                                             moment the wall clock was read, which the
                                             clock's watcher measures it against to its
                                             millisecond (TG.6). */
                                         const auto steadyBefore = std::chrono::steady_clock::now();
                                         const auto wall = juce::Time::getCurrentTime();
                                         const auto steadyAfter = std::chrono::steady_clock::now();
                                         const auto bracket = std::chrono::duration_cast<std::chrono::nanoseconds> (steadyAfter - steadyBefore).count();
                                         const auto steadyNanos = std::chrono::duration_cast<std::chrono::nanoseconds> (
                                                                      steadyBefore.time_since_epoch()).count()
                                                                  + bracket / 2;

                                         wfg::cue::ClockReading reading;
                                         reading.date = wall.getYear() * 10000 + (wall.getMonth() + 1) * 100
                                                          + wall.getDayOfMonth();
                                         reading.millisecondOfDay = ((static_cast<std::int64_t> (wall.getHours()) * 60
                                                                        + wall.getMinutes()) * 60 + wall.getSeconds()) * 1000
                                                                      + wall.getMilliseconds();
                                         reading.steadyMilliseconds = static_cast<std::int64_t> (steadyNanos / 1'000'000);

                                         /*  An outage's end forgets the clock's line too:
                                             Go.dot's samples stood while the wall clock
                                             went on, and the next reading is a first. The
                                             flag was taken above, for MTC's reader too. */
                                         if (countMoved)
                                         {
                                             previousClock = {};
                                             clockWatch.forget();
                                         }

                                         const auto index = triggerIndex;
                                         const auto& triggers = index != nullptr ? *index : noTriggers;
                                         const auto crossings = wfg::cue::clockCrossings (triggers, previousClock, reading);

                                         /*  SAID ONCE, IN THE LOG: a step is a thing
                                             the machine did that nobody decided, as
                                             an interface going quiet is, and the
                                             reading it moved to is the next one's
                                             previous, so the next tick sees time
                                             passing again. Never stderr (the
                                             maintenance below says why). */
                                         if (crossings.stepped)
                                             engine.log().note (wfg::cue::clockStepNote (previousClock, reading,
                                                                                        crossings.stepMilliseconds)
                                                                  + ", by tick " + std::to_string (tickIndex));

                                         if (! crossings.crossed.empty())
                                             for (const auto& id : clockDays.admit (triggers, crossings.crossed))
                                                 engine.submit ({ "clock", "trigger.fire",
                                                                  { wfg::osc::Value::string (id) } });

                                         previousClock = reading;

                                         /*  THE WALL CLOCK AS A TIME GROUP'S SOURCE
                                             (namespace draft §60, TG.6; AIO, AIQ): only
                                             while the show holds a time group on it.
                                             The watcher is fed the tick's clock pair -
                                             the one the MTC lane and reader were fed -
                                             then this reading, and says its turn, if
                                             this tick has one, as `code.heard` from
                                             origin `clock`, which a following backup's
                                             gate drops (AGD): the wall clock is the
                                             main's alone. A reading the thread was
                                             interrupted in - more than a millisecond
                                             between the two steady reads - is not
                                             heard: its wall clock is anywhere in that
                                             gap, and the next tick reads again. The
                                             heard sample is the output latency before
                                             the one read, as MTC's is (AIQ). */
                                         if (clockWatched)
                                         {
                                             clockWatch.feedClock (clockSample, clockNanos, clockRate);
                                             clockWatch.setLatency (static_cast<std::int64_t> (audioState.outputLatency));

                                             if (bracket <= 1'000'000)
                                                 clockWatch.hear ({ reading.millisecondOfDay, steadyNanos });

                                             if (const auto said = clockWatch.update())
                                                 engine.submit (clockOrigin, wfg::timecode::codeheard::command,
                                                                wfg::timecode::codeHeardArgs (clockOrigin, *said));
                                         }
                                     }
                                 }

                                 /*  THE AUTOSAVE, DECIDED HERE, SNAPSHOTTED BY
                                     ITS HANDLER, AND WRITTEN BY THE WRITER
                                     (§14.8, §14.10, §14.14).

                                     IN THE BEFORE HOOK AND NOT THE AFTER ONE,
                                     which is §14.8's correction to the plan:
                                     what is submitted here is drained by the
                                     tick it runs in front of, so the record's
                                     tick is the tick the decision was taken
                                     at. From the after hook it would join the
                                     queue the NEXT tick drains, and the log
                                     would say the save happened one tick after
                                     it did - unobservable to anyone, which is
                                     exactly why it is not allowed to pass.

                                     LAST IN THIS HOOK, so it joins the queue
                                     behind every datagram already waiting and
                                     behind the runner's and the clock's own
                                     submits above. A GO already in the queue is
                                     applied before the snapshot is taken.

                                     AND WHAT IT COSTS PRD §4.1 IS NOW THE
                                     SNAPSHOT AND NOTHING ELSE. M23 timed the
                                     handler, bytes and all, at 21 ms at the
                                     median - a full tick - and 1.4 ms of that
                                     was serialising; since PR 5.5's second half
                                     the handler serialises, hands the bytes to
                                     the writer thread and returns, so a GO
                                     arriving during an autosave waits for a
                                     serialisation and a queue push, and never
                                     for a disk.

                                     Engine origin, and no arguments: a save
                                     that happened is an event, and the bytes
                                     it wrote are not. */
                                 if (held ? autosaveHeldDue : wfg::doc::autosaveDue (document, session, tickIndex))
                                 {
                                     if (held)
                                     {
                                         heldSavedAt = heldFor;
                                         heldChangedAt = -1;
                                     }

                                     engine.submit (wfg::origin::engine, "document.autosave");
                                 }
                             };

        /*  EVERY TICK, and every frozen pass in its stead (TickThread::
            setWhileHeld): one hook, told which, so what hears the pair, the
            hands and the devices is the same code on both. */
        ticks.setBeforeTick ([&beforeEachTick] (std::int64_t tickIndex) { beforeEachTick (tickIndex, false); });
        ticks.setWhileHeld ([&beforeEachTick] (std::int64_t tickIndex) { beforeEachTick (tickIndex, true); });

        /*  THE SHOW REVISION THE LAST TICK ENDED ON, which is what lets the
            after-tick say "the show moved during this one" - and so stamp
            `session.lastChangeTick`, the quiet the autosave waits for.

            Machine state and not the document's, like `previousClock` above;
            and a revision rather than "was anything applied", because a GO is
            applied and moves only the operator's position. A quiet timer that
            restarted on every GO would never run out during a show, and the
            one afternoon it was needed would be the one it never wrote. */
        std::uint64_t showRevisionSeen = document.showRevision();

        /*  WHO MAY BE HEARD FROM, AND WHOSE REPORTS ARE HEARD, published once
            here and again at each edit of the show. Only at an edit until
            PC.11 found it (namespace draft §51): a show opened with a device
            whose rx is on heard nothing from it, and strict senders let
            everyone in, until somebody edited something. */
        const auto publishHearing = [&document, &senders, &heardBox, &echoPorts, &echoPortsGuard, &mountLeaders]
        {
            auto rule = std::make_shared<wfg::osc::Allowed>();
            auto portsOfEchoes = std::make_shared<std::map<std::string, std::vector<std::string>>>();
            rule->strict = document.getAttribute (
                               "/godot/network/strictSenders")
                             .value_or (std::string ("false")) == "true";

            /*  AND WHOSE REPORTS ARE HEARD (namespace
                draft 45, O.8): the same devices, each
                under its own prefixes. */
            auto hearing = std::make_shared<wfg::tree::HeardRule>();

            for (const auto& mountId : wfg::tree::declaredMountIds (document))
            {
                const auto base = "/godot/mount/" + mountId + "/";

                if (document.getAttribute (base + "rx")
                      .value_or (std::string ("false")) != "true")
                    continue;

                /*  A DEVICE ON A SLIP PORT is known by its
                    port, not a host (PC.11), and takes no
                    part in the senders' gate. */
                if (document.getAttribute (base + "transport").value_or (std::string ("udp")) == "serial")
                {
                    const auto port = document.getAttribute (base + "serial").value_or (std::string {});
                    if (! port.empty())
                        hearing->byHost["serial:" + port].push_back (
                            { mountId, document.getAttribute (base + "prefix")
                                           .value_or (std::string {}) });
                    continue;
                }

                /*  AND ONE OVER A CONNECTION by its link (DP.6):
                    what arrives down it is the device's. So too a
                    Sennheiser receiver on the ssc wire, whose
                    socket is its own (§124, BES). */
                if (document.getAttribute (base + "transport").value_or (std::string ("udp")) == "tcp"
                      || document.getAttribute (base + "transport").value_or (std::string ("udp")) == "https"
                      || document.getAttribute (base + "wire").value_or (std::string ("osc")) == "ssc")
                {
                    hearing->byHost["link:" + mountId].push_back (
                        { mountId, document.getAttribute (base + "prefix")
                                       .value_or (std::string {}) });
                    continue;
                }

                /*  AND ONE ON A BROKER (namespace draft §67, ANI) by its
                    session: what its session heard is the device's. */
                if (document.getAttribute (base + "transport").value_or (std::string ("udp")) == "mqtt")
                {
                    hearing->byHost["mqtt:" + mountId].push_back (
                        { mountId, document.getAttribute (base + "prefix")
                                       .value_or (std::string {}) });
                    continue;
                }

                /*  AND ONE ON A MIDI PORT (DP.10) by its port: its
                    echoes are its reports, the consumer's to keep. */
                if (document.getAttribute (base + "transport").value_or (std::string ("udp")) == "midi")
                {
                    const auto port = document.getAttribute (base + "midiPort").value_or (std::string {});
                    if (! port.empty())
                        (*portsOfEchoes)[port].push_back (mountId);
                    continue;
                }

                const auto host = document.getAttribute (base + "host")
                                    .value_or (std::string ("127.0.0.1"));

                /*  A DEVICE THAT IS TWO MACHINES (namespace draft §208): either
                    may speak to Go.dot - the one that takes over declares from
                    the second host - and the reports heard are the one's that
                    leads. The other holds its tongue while it follows, and
                    what it might still say is not the device's word. */
                const auto second = document.getAttribute (base + "secondHost").value_or (std::string {});

                if (! host.empty())
                    rule->hosts.insert (host);

                if (! second.empty())
                    rule->hosts.insert (second);

                const auto& heardAt = ! second.empty() && mountLeaders.secondLeads (mountId) ? second : host;

                if (! heardAt.empty())
                    hearing->byHost[heardAt].push_back (
                        { mountId, document.getAttribute (base + "prefix")
                                       .value_or (std::string {}) });
            }

            senders.publish (std::move (rule));
            heardBox.publish (std::move (hearing));
            {
                const std::lock_guard<std::mutex> held (echoPortsGuard);
                echoPorts = std::move (portsOfEchoes);
            }
        };
        publishHearing();

        ticks.setAfterTick ([&] (const wfg::Engine::TickResult& outcome)
                            {
                                /*  THE SHOW'S OWN TRAFFIC FIRST, ahead of the
                                    diagnostics and the client push below it.

                                    Everything this tick wrote to a mounted node
                                    leaves here, together, which is what makes
                                    the twelve messages of one GO one gesture
                                    rather than a dribble (PRD 3.4). It goes
                                    first because what follows is a full tree
                                    rebuild and a diff, and a console should not
                                    wait behind a client's screen refresh. */
                                sender.flush();

                                /*  AND A PROCESSOR'S ANSWERS (namespace draft §56, AEI), after the
                                    cue's first send, never before it. */
                                answers.flush();

                                /*  THE PAIR'S SEAT, ACTED ON (namespace draft
                                    §58, RD.7) on the tick its record was
                                    applied, and after this tick's sends have
                                    left: what a machine taking over applied of
                                    its leader's this tick stayed held, as the
                                    leader had sent it already, and what a
                                    machine that starts following did this tick
                                    went out, as it was still the sender. */
                                if (pairing.seatCount != seatActedOn)
                                {
                                    const auto seatBefore = actedSeat;
                                    const auto& seated = pairing.seated;
                                    seatActedOn = pairing.seatCount;
                                    actedSeat = seated.seat;
                                    seatTakenAt = wfg::pair::LinkClock::now();

                                    machineHold.set (forcedHold || ! wfg::pair::sends (seated.seat));
                                    machineHold.setAnswersFromElsewhere (seated.seat == wfg::pair::Seat::following);
                                    engine.setGated (wfg::pair::gated (seated.seat));
                                    linkStream.setLeading (seated.role != wfg::pair::Role::none
                                                             && wfg::pair::sends (seated.seat));

                                    /*  A MACHINE WHOSE GATE OPENS - it stopped
                                        following - says what its own watchers
                                        hear of the codes on its next tick, in
                                        place of the leader's last word: they
                                        watched all along, their records dropped
                                        by the gate (namespace draft §60, AIP). */
                                    if (wfg::pair::gated (seatBefore) && ! wfg::pair::gated (seated.seat))
                                        codeResayOwed = true;

                                    /*  AND A MACHINE THAT NOW FOLLOWS AND DID NOT
                                        (RD.8) is seated where its leader is: one
                                        that both sent until an operator kept the
                                        show on the other has been running its own
                                        show meanwhile, and starts its follow
                                        afresh too, so the leader's position comes
                                        with the welcome. */
                                    const auto seatBegins = seated.seat == wfg::pair::Seat::following
                                                              && seatBefore != wfg::pair::Seat::following;

                                    if ((wfg::pair::follows (seated.seat) && ! wfg::pair::follows (seatBefore)) || seatBegins)
                                    {
                                        /*  A FOLLOW BEGINS: from now on in the
                                            leader's stream, never what it kept
                                            before - the leader sends where it is
                                            with the welcome, and this machine is
                                            seated there (RD.8); the leader's
                                            run-name salt adopted by a machine
                                            that has run nothing, so the runs the
                                            engine names by itself are named alike
                                            from the first GO (RD.2); and what
                                            this machine is not in step with, said
                                            in the alarm until it is seated. */
                                        const auto& leader = presence.peer();
                                        followedStream = leader.ownStream;
                                        followSince = wfg::pair::LinkClock::now();
                                        linkReceiver.startAfresh (followedStream);

                                        if (ranNothing && leader.described)
                                            runner.runNames().setSalt (leader.salt);

                                        behind.leaderRuns = leader.described ? leader.liveRuns : 0;
                                        behind.changedWhileWaiting = seatBefore == wfg::pair::Seat::waiting && changedWhileWaiting;
                                    }

                                    /*  THE SAME SAMPLE (RD.9): a follow that begins
                                        knows nothing of its leader's clocks until
                                        it says them, and counts its late launches
                                        from here; a seat that moves at all says its
                                        clocks again on the next tick. */
                                    if (seated.seat != seatBefore)
                                    {
                                        leaderLine = {};
                                        leaderMeasured = {};
                                        clockTrusted = false;
                                        lateLaunchesBefore = runner.lateLaunches();
                                        clockSaidAt = -1000000;
                                    }

                                    /*  And nothing known of the leader's show (RD.10)
                                        until it is compared again. */
                                    if (seatBegins)
                                    {
                                        seatAsked = true;
                                        inStep.reset();
                                        showCheck.reset();
                                        differencesRead = 0;
                                    }
                                    else if (seated.seat != wfg::pair::Seat::following)
                                    {
                                        seatAsked = false;
                                        inStep.reset();
                                        showCheck.reset();
                                    }

                                    if (! wfg::pair::follows (seated.seat))
                                    {
                                        if (follower.isFollowing())
                                            follower.stop();

                                        followedStream.clear();
                                        behind = {};
                                    }

                                    /*  AGJ: what a follower that now sends had
                                        passed on and never saw answered - Esc and
                                        double Esc applied here, through the gate
                                        open now, the rest dropped and counted. */
                                    if (seatBefore == wfg::pair::Seat::following && wfg::pair::sends (seated.seat))
                                    {
                                        auto settled = wfg::pair::settle (followGate.takeUnconfirmed (
                                            wfg::pair::LinkClock::now(), 2.0 * pairing.inForce.timeout));

                                        for (auto& stop : settled.applied)
                                            engine.submit (std::move (stop));

                                        followGate.countDropped (settled.dropped);
                                    }

                                    if (seated.seat != wfg::pair::Seat::waiting)
                                        changedWhileWaiting = false;

                                    //  What this machine now is, said to the other one, and its operator's choice told.
                                    {
                                        const std::lock_guard<std::mutex> held { selfLock };
                                        self.role = wfg::pair::wordOf (seated.role);
                                        self.state = wfg::pair::wordOf (seated.seat);
                                        self.salt = runner.runNames().salt();
                                    }

                                    announce();

                                    if (inFlight.has_value() && inFlight->tell.has_value())
                                        tellOther (*inFlight->tell, inFlight->reason);
                                }

                                inFlight.reset();

                                /*  THE CUES RUNNING HERE, said in every beat and
                                    hello (RD.7) - a machine that has run one is
                                    no longer fresh (AGA), and says so at once -
                                    and a follower that joined while its leader
                                    ran some is in step once they have ended. */
                                {
                                    std::int64_t live = 0;

                                    for (const auto& run : runs.current())
                                        if (! run.isFinished() && run.state != wfg::cue::runState::preparing
                                              && run.prepare.empty())
                                            ++live;

                                    linkStream.setLiveRuns (live);

                                    if (live > 0)
                                        ranNothing = false;

                                    if (behind.leaderRuns > 0 && follower.isFollowing() && linkReceiver.leaderLiveRuns() == 0)
                                        behind.leaderRuns = 0;

                                    if (live != liveRunsSaid || ranNothing != freshSaid)
                                    {
                                        const auto freshMoved = ranNothing != freshSaid;
                                        liveRunsSaid = live;
                                        freshSaid = ranNothing;

                                        {
                                            const std::lock_guard<std::mutex> held { selfLock };
                                            self.liveRuns = live;
                                            self.fresh = ranNothing;
                                        }

                                        if (freshMoved)
                                            announce();
                                    }
                                }

                                /*  THE LINK'S HEARTBEAT (namespace draft §58,
                                    RD.5; AFV), next: on a machine that leads,
                                    what each follower has not had of this
                                    tick's records, then the beat that says this
                                    tick happened - from here, so a leader whose
                                    tick hangs falls silent and is lost, and
                                    before the publish below, which a follower
                                    does not wait behind. It queues and returns:
                                    a send is the server's or the dialler's to
                                    write, never the tick's to wait for. A
                                    follower reads what its leader sent at the
                                    head of every tick (RD.6), and here as well:
                                    a tick the audio settings suspended runs no
                                    before-tick hook, and the link must not read
                                    lost for an interface restarting. What
                                    arrived waits in the follower for the next
                                    tick that has one. */
                                /*  WHAT THE WORKER LAST MADE OF THIS MACHINE'S
                                    SHOW (RD.10), first: taken when it moved - an
                                    acquire load on every other tick - so the
                                    summary below carries it, and said in the
                                    hello from then on. */
                                if (printer.published() != printSeen)
                                {
                                    printSeen = printer.published();
                                    printState = printer.latest();

                                    if (printState != nullptr && printState->print != nullptr)
                                    {
                                        const std::lock_guard<std::mutex> held { selfLock };
                                        self.showFingerprint = printState->print->fingerprint;
                                        self.mediaDigest = printState->print->mediaDigest;
                                    }
                                }

                                /*  WHAT THIS MACHINE SAYS OF ITS CLOCKS (RD.9,
                                    `/godot/pair/clock`): a leader in this tick's
                                    bundle - its grid, the lead its launches were
                                    placed at this tick, its sound line, its output
                                    latency, and the follower's host clock when it
                                    dials - a follower to its leader down the path
                                    relays take, with its Δ. Every half second, and
                                    on the tick the lead or Δ moves. */
                                {
                                    const auto& placing = runner.launchPlacing();
                                    const auto rate = ticks.sampleRate();
                                    const auto seat = pairing.seated.seat;
                                    const auto leads = seat == wfg::pair::Seat::leading;
                                    const auto follows = seat == wfg::pair::Seat::following && follower.isFollowing();

                                    if (leads || follows)
                                    {
                                        wfg::pair::wire::ClockSaid said;
                                        said.tick = outcome.tick;
                                        said.samplesPerTick = ticks.samplesPerTick();
                                        said.tickZero = placing.tickZero;
                                        said.leadTicks = runner.latencyTicks() + (leads ? placing.extraLeadTicks : 0);
                                        said.onTicks = leads && placing.onTicks;
                                        said.extraTicks = leads ? placing.extraLeadTicks : 0;
                                        said.delay = follows ? follower.delay() : 0;
                                        said.outputLatency = rate > 0 ? static_cast<double> (audioState.outputLatency) / rate : 0.0;

                                        /*  AND ON THE TICK ITS MEASURE OF THE OTHER HOST CLOCK
                                            BECOMES ONE TO MAP BY - a leader that dials, whose
                                            follower listens and never pings, so the follower's
                                            map waits on it. */
                                        const auto hostsUsable = hostOffset.line().valid
                                                                   && hostOffset.line().samples >= wfg::pair::ClockMap::fewestExchanges;
                                        const auto moved = said.leadTicks != clockSaidLead || said.onTicks != clockSaidOnTicks
                                                             || said.delay != clockSaidDelay || hostsUsable != clockSaidHosts
                                                             || (soundLineStarts != clockSaidStarts && soundLine.line().valid);

                                        if (moved || outcome.tick - clockSaidAt >= 25)
                                        {
                                            said.line = soundLine.line();

                                            if (hostOffset.line().valid)
                                                said.hosts = hostOffset.line();

                                            clockSaidAt = outcome.tick;
                                            clockSaidLead = said.leadTicks;
                                            clockSaidOnTicks = said.onTicks;
                                            clockSaidDelay = said.delay;
                                            clockSaidHosts = hostsUsable;

                                            if (said.line.valid)
                                                clockSaidStarts = soundLineStarts;

                                            if (leads)
                                                linkStream.sayClock (wfg::pair::wire::clockBytes (said));
                                            else
                                                toLeader (wfg::pair::wire::clockBytes (said));
                                        }
                                    }
                                }

                                linkStream.setPass (ticks.passCount());
                                linkStream.afterTick (outcome.tick, pairing.inForce.timeout);

                                /*  WHAT THE BACKUP PASSED ON AND THIS MACHINE DID
                                    NOT PLAY, SAID (audit 2026-12-24, AG7; BWO): a
                                    command refused for coming down a connection
                                    running later than the link's timeout was
                                    counted and read by nobody, and it is the
                                    main's log the morning after is read in. */
                                if (const auto refused = linkStream.relaysLate(); refused > lateRelaysSaid)
                                {
                                    engine.log().note ("pair: " + std::to_string (refused - lateRelaysSaid)
                                                       + " command(s) the backup passed on arrived later than the link's"
                                                         " timeout and were not played");
                                    lateRelaysSaid = refused;
                                }
                                linkReceiver.drain (wfg::pair::LinkClock::now(), pairing.inForce.timeout);

                                /*  THE OTHER MACHINE'S QUESTIONS ABOUT THIS ONE'S
                                    SHOW, AND ITS ANSWERS ABOUT ITS OWN (RD.10):
                                    read, and each question answered down the
                                    channel it came by once what the worker made
                                    is of the show this machine has now - bytes
                                    made on the worker, only queued here. */
                                showCheck.drain();
                                showCheck.answer (printState.get(), printCurrent(), sendLink);

                                /*  IN STEP (RD.8; pair/Summary.h), on a machine
                                    that follows: a seat applied this tick
                                    clears what the follow began without, and
                                    says what it could not make as the leader
                                    has it; a record of the leader's applied
                                    otherwise here is said at once (RD.6); and
                                    the leader's summary whose slot this tick
                                    is, laid against what this machine has now
                                    - this tick having run, as the leader's had
                                    when it made it. */
                                if (seatLanded)
                                {
                                    seatLanded = false;
                                    behind.leaderRuns = 0;
                                    behind.changedWhileWaiting = false;

                                    if (! runner.seatNotes().empty())
                                        inStep.recordDiffered (runner.seatNotes().front());

                                    //  Every note in the log, which the first summary that matches clears from the row.
                                    for (const auto& note : runner.seatNotes())
                                        engine.log().note ("pair: seated, and " + note);
                                }

                                if (pairing.seated.seat == wfg::pair::Seat::following && follower.isFollowing())
                                {
                                    if (follower.differences() > differencesRead)
                                        inStep.recordDiffered (follower.differs());

                                    //  A position of another version's, which no record of this one's says (audit 2027-01-02, C57).
                                    if (follower.isPositionUnread() && inStep.differs().empty())
                                        inStep.recordDiffered ("the two are not the same version of Go.dot, and the other"
                                                               " machine's position cannot be read here");

                                    differencesRead = follower.differences();
                                    inStepLabels.leader = pairRole == wfg::pair::Role::backup ? "the main" : "the backup";
                                    const auto comparable = follower.delayFixed() && ! seatAsked && ! follower.seatHeld();
                                    /*  THIS MACHINE'S OWN ON THE RECORD CLOCK (RD.9): a sound
                                        placed on the leader's sample has the record lag taken
                                        back off, so it is laid against the leader's summary of
                                        the same record moment as a sound Δ behind would be. */
                                    inStep.afterTick (outcome.tick, follower.offset(), comparable,
                                                      [&runner, &outcome] { return runner.summaryNow (outcome.tick, 0, true); },
                                                      inStepLabels);

                                    /*  THE SAME SHOW (RD.10, AFU): the leader's
                                        fingerprint and digest at the same slot,
                                        laid against this machine's when both are
                                        of the show each has; and, twice apart,
                                        the leader asked for what says where -
                                        down the path relays take. */
                                    const auto now = wfg::pair::LinkClock::now();
                                    showCheck.afterTick (outcome.tick, follower.offset(), comparable,
                                                         { printState.get(), printCurrent() }, inStepLabels.leader, now);

                                    if (auto question = showCheck.question (now); ! question.empty())
                                        toLeader (std::move (question));

                                    /*  AND WHAT IT JUDGED, SAID TO THE LEADER (RD.12):
                                        the main's operator is otherwise never told
                                        that this machine would not be a safe
                                        changeover. Down the path relays take, as its
                                        clocks go; on the tick a verdict or its
                                        sentence moves, and every half second so a
                                        leader can tell a verdict still given from
                                        one a follower stopped giving. */
                                    auto verdict = wfg::pair::verdictOf (inStep, showCheck, printCurrent(),
                                                                         wfg::pair::wordOf (pairing.seated.seat));

                                    if (verdict != verdictSaid || outcome.tick - verdictSaidAt >= wfg::pair::wire::verdictEveryTicks)
                                    {
                                        toLeader (wfg::pair::wire::verdictBytes (verdict));
                                        verdictSaid = std::move (verdict);
                                        verdictSaidAt = outcome.tick;
                                    }
                                }

                                /*  The runtime half of the state, refreshed
                                    before the publish that carries it. Left
                                    out, `/godot/engine/tick` reads 0 for the
                                    life of the process - which is what the
                                    first hand-run of this verb did, and it
                                    looks exactly like a stopped clock. */
                                state.tick = outcome.tick;

                                /*  The audio side's own model, as the tick
                                    thread left it. Both are read here, on that
                                    thread, and go into the same snapshot. */
                                state.audioDevice = audioState.device;
                                state.audioOutputs = audioState.outputs;
                                state.audioSlots = runner.player() != nullptr ? runner.player()->slotCount() : 0;
                                state.audioVoiceChannels = runner.player() != nullptr ? runner.player()->channelsPerTrack() : 0;
                                state.audioStatus = audioState.status;
                                state.audioSettingsStatus = audioState.settingsStatus;
                                state.clock = deviceDriver != nullptr ? "device" : "dummy";
                                state.audioSettingsRevision = audioState.settingsRevision;
                                state.audioAvailableBufferSizes = audioState.availableBufferSizes;
                                state.audioTest = audioState.test;
                                state.audioSettingsError = audioState.settingsError;
                                state.audioRateMoved = audioState.rateMoved;
                                state.audioRateMovedTick = audioState.rateMovedTick;
                                state.audioSampleRate = audioState.sampleRate;
                                state.audioBufferSize = audioState.bufferSize;
                                state.hardwareInputs = audioState.inputs;
                                state.hardwareOutputs = audioState.hardwareOutputs;

                                /*  THE INPUTS' SIDE (Phase 9b): the interface's
                                    delays as the logged record carried them,
                                    and each logical input's meter as the runner
                                    took it this tick - which also says how many
                                    logical inputs there are. */
                                state.inputLatency = audioState.inputLatency;
                                state.outputLatency = audioState.outputLatency;
                                state.inputMetersDb = runner.inputMetersDb();
                                state.logicalInputs = static_cast<int> (state.inputMetersDb.size());

                                //  And each sound trigger's, armed or not (namespace draft §168, BRJ).
                                state.soundMetersDb = runner.soundMetersDb();
                                state.sampleRate = ticks.sampleRate();
                                state.samplesPerTick = ticks.samplesPerTick();
                                if (audioState.bufferSize > 0) state.blockSize = audioState.bufferSize;
                                state.launchLatencyTicks = runner.latencyTicks();
                                state.sampleZeroAt = soundLine.line().sampleZeroNanos();

                                state.lateness = ticks.lateness();
                                state.latenessMax = ticks.latenessMax();
                                state.tickRealtime = ticks.hasElevatedPriority();

                                //  The agent's server and the run switch (§159, BNZ, BNU).
                                switch (agentListening.load())
                                {
                                    case 1:  state.agent = "listening 127.0.0.1:" + std::to_string (agentPort); break;
                                    case 2:  state.agent = "port " + std::to_string (agentPort) + " is taken"; break;
                                    case 3:  state.agent = "starting 127.0.0.1:" + std::to_string (agentPort); break;
                                    default: state.agent = "off"; break;
                                }

                                state.agentRun = agentServer.isRunAllowed();
                                state.realtimeBy = wfg::app::wordOf (ticks.priorityBy());
                                state.lowPowerMode = powerWatch.lowPower.load (std::memory_order_relaxed);
                                state.lowPowerBy = wfg::app::wordOf (static_cast<wfg::app::PowerCap> (
                                                        powerWatch.cappedBy.load (std::memory_order_relaxed)));
                                state.onBattery = powerWatch.onBattery.load (std::memory_order_relaxed);
                                state.thermal = wfg::app::wordOf (static_cast<wfg::app::Thermal> (
                                                    powerWatch.thermal.load (std::memory_order_relaxed)));
                                state.audioGaps = audioGapsSeen.load (std::memory_order_relaxed);
                                state.audioGapMax = audioGapMaxSeen.load (std::memory_order_relaxed);
                                state.audioCallbackMax = audioCallbackMaxSeen.load (std::memory_order_relaxed);
                                state.logPending = engine.log().pending();
                                state.spaceMouse = spaceMouse.status();
                                state.spaceMouseName = spaceMouse.name();
                                state.streamDecks = deckBridge->pluggedText();
                                state.streamDeckApp = streamDecks.appRunning();

                                /*  THE HOLD, AS IT IS NOW (RD.1): published, and
                                    the device connections closed or opened again
                                    on the tick it moved - a relaxed load and a
                                    comparison on every other. */
                                state.pairSending = ! machineHold.held();

                                if (machineHold.held() != linksReconciledHeld)
                                    reconcileLinks();

                                if (pairing.revision != pairingPublished)
                                {
                                    state.pairSettings = pairing.inForce;
                                    pairingPublished = pairing.revision;

                                    /*  And the link follows the role and the
                                        peers in force (RD.5): a backup dials, a
                                        main listens; the seat follows the role
                                        at the head of the next tick (RD.7). */
                                    pairRole = wfg::pair::roleNamed (pairing.inForce.role);
                                    dialler.want (pairRole == wfg::pair::Role::backup ? pairing.inForce.peers
                                                                                      : std::vector<std::string> {});
                                }

                                /*  WHAT THE LINK SAYS (RD.5, RD.7), read into the
                                    reading kept in the state: the records and
                                    gaps off the half this seat uses - received
                                    while following, sent while leading - and
                                    whether the other machine is there, its
                                    round trip and who it is off the presence,
                                    which hears it whichever leads. */
                                {
                                    const auto now = wfg::pair::LinkClock::now();
                                    const auto timeout = pairing.inForce.timeout;
                                    const auto seat = pairing.seated.seat;
                                    auto& link = state.pairLink;

                                    if (pairRole == wfg::pair::Role::none)
                                    {
                                        link.linked = false;
                                        link.roundTrip = 0.0;
                                    }
                                    else
                                    {
                                        if (wfg::pair::follows (seat) || seat == wfg::pair::Seat::waiting)
                                            linkReceiver.readInto (link, now, timeout);
                                        else
                                            linkStream.readInto (link, now, timeout);

                                        link.linked = presence.linked (now, timeout);
                                        link.roundTrip = link.linked ? std::max (linkReceiver.roundTripToSay(),
                                                                                 presence.roundTrip (now, timeout))
                                                                     : 0.0;

                                        if (! presence.latest().empty() && link.peer != presence.latest())
                                            link.peer = presence.latest();
                                    }
                                }

                                /*  AND WHAT THE SEAT SAYS (RD.6, RD.7): the seat
                                    the log last said, the alarm in front of the
                                    operator, the delay, what came late and what
                                    came out otherwise, what the gate passed on
                                    and ignored, and what was passed on and never
                                    answered. Copied only when it moved. */
                                {
                                    auto& follow = state.pairFollow;
                                    const auto* const word = wfg::pair::wordOf (pairing.seated.seat);

                                    if (follow.state != word)
                                        follow.state = word;

                                    /*  IN STEP OR NOT (RD.8), a follower's alone:
                                        the one sentence of what differs, the most
                                        recent cause, and a seat on its way. */
                                    const auto followingNow = pairing.seated.seat == wfg::pair::Seat::following;
                                    const auto& differsNow = followingNow ? inStep.differs() : noDifference;

                                    behind.isUnread = followingNow && follower.isPositionUnread();
                                    behind.seating = followingNow && ! behind.isUnread && (seatAsked || follower.seatHeld());

                                    if (behind.differs != differsNow)
                                        behind.differs = differsNow;

                                    /*  AND WHETHER ITS SHOW IS THE LEADER'S (RD.10),
                                        a follower's alone too: the sentence, in the
                                        alarm as well, and whether taking the
                                        leader's show would mend it. */
                                    const auto& showDiffersNow = followingNow ? showCheck.differs() : noDifference;

                                    if (behind.showDiffers != showDiffersNow)
                                        behind.showDiffers = showDiffersNow;

                                    behind.showTextDiffers = followingNow && showCheck.showDiffers();

                                    if (follow.showDiffers != showDiffersNow)
                                        follow.showDiffers = showDiffersNow;

                                    follow.showMatch = followingNow && showCheck.matches();

                                    /*  AND ON THE MACHINE IT FOLLOWS, WHAT THE
                                        FOLLOWER SAID OF ITSELF (RD.12): published, and
                                        its bad news in this machine's alarm - none,
                                        and nothing known, unless a follower is linked
                                        and said it within the timeout. */
                                    const auto* const peerSaid
                                        = state.pairLink.linked
                                            ? linkStream.followerVerdict (wfg::pair::LinkClock::now(), pairing.inForce.timeout)
                                            : nullptr;
                                    wfg::pair::verdictRowsInto (follow, peerSaid);

                                    auto sentence = wfg::pair::alarm (pairing.seated, situation, behind,
                                                                      peerSaid != nullptr ? *peerSaid : noVerdict);

                                    if (follow.alarm != sentence)
                                        follow.alarm = std::move (sentence);

                                    /*  THE SAME SAMPLE (RD.9): Δ on a follower, the extra
                                        lead its launches are placed at on a leader; the
                                        late records and the late launches; whether this
                                        machine's launches are on its leader's samples, the
                                        two sound clocks' drift and how well the map is
                                        known, while it follows; each side's output
                                        latency, as information (AGQ). */
                                    const auto& placing = runner.launchPlacing();
                                    follow.delay = placing.onTicks ? placing.extraLeadTicks : follower.delay();
                                    follow.late = follower.late() + (followingNow ? runner.lateLaunches() - lateLaunchesBefore : 0);
                                    follow.mapped = followingNow && placing.mapped;
                                    follow.drift = followingNow && clockMap.residualMicroseconds() > 0.0
                                                     ? clockMap.driftPartsPerMillion() : 0.0;
                                    follow.clockResidual = followingNow ? clockMap.residualMicroseconds() : 0.0;
                                    follow.outputLatency = ticks.sampleRate() > 0
                                                             ? static_cast<double> (audioState.outputLatency) / ticks.sampleRate()
                                                             : 0.0;
                                    if (! followingNow)
                                        if (const auto& heard = linkStream.followerClock(); heard.has_value())
                                            peerOutputLatency = heard->outputLatency;

                                    follow.peerOutputLatency = peerOutputLatency;

                                    if (follow.differs != differsNow)
                                        follow.differs = differsNow;

                                    follow.inStep = followingNow && inStep.inStep();

                                    follow.relayed = followGate.passedOn();
                                    follow.dropped = followGate.ignored();
                                    follow.unconfirmed = followGate.unconfirmed();
                                }

                                /*  THE REFUSAL ITSELF, and not only the count
                                    of them.

                                    OSC has no reply channel: a client that
                                    writes a word to a number gets no answer at
                                    all, and `/godot/engine/lastError` is the
                                    whole of what it can read back instead. The
                                    count was published here and the TEXT was
                                    not - so every refusal in a running engine
                                    arrived as an empty string, and a client
                                    doing the right thing with it showed
                                    nothing. The console client is what found
                                    it, on its first edit.

                                    READ ONLY WHEN THE COUNT HAS MOVED, which
                                    is a mutex and a string copy avoided fifty
                                    times a second for the whole of a show that
                                    is going well. */
                                const auto errorCount = engine.errorCount();

                                if (errorCount != state.errorCount)
                                    state.lastError = engine.lastError();

                                state.errorCount = errorCount;

                                /*  WHAT THE WRITER HAS FINISHED, TURNED INTO
                                    STAMPS, before anything below reads the
                                    session (PR 5.5, second half). A save that
                                    landed during this tick stamps
                                    `savedRevision` here, with the revision its
                                    snapshot was taken at, so the dot below goes
                                    out in this tick's snapshot and not the
                                    next; an autosave that moved an earlier
                                    session's recovery aside moves the offer
                                    here; a write that failed sets `writeError`
                                    here. On this thread and nowhere else, so
                                    the tick thread stays the only writer of the
                                    session - the writer thread never touches
                                    it. When nothing has finished, which is
                                    almost every tick, this is one relaxed
                                    atomic read and no lock. */
                                wfg::doc::settle (session, writer);

                                /*  WHETHER THERE IS ANYTHING TO SAVE, true for
                                    the first time since the node was published
                                    in Phase 1 - every client until now was told
                                    the show was saved, continuously.

                                    Here and not in the save handler, because an
                                    edit lights it as surely as a save puts it
                                    out, and the after-tick is the one place that
                                    sees both: `settle` stamps the session, this
                                    compares. BEFORE the publish below, for the
                                    reason `state.tick` is: assigned after it, a
                                    client would read every edit's dot and every
                                    save's clearing one tick late. And every tick
                                    rather than only when something was applied,
                                    because it is one comparison of two integers
                                    - cheaper than the test that would skip it. */
                                state.documentDirty = wfg::doc::isDirty (document, session);

                                /*  AND THE COUNT THAT DOT IS DERIVED FROM, published
                                    as `/godot/document/revision` so a client can key
                                    a cached picture of the show on it rather than on
                                    a snapshot that `markStale` below rebuilds at
                                    every applied command, GO included. Read once
                                    here and shared with the observation that
                                    follows. */
                                const auto showRevisionNow = document.showRevision();
                                state.documentRevision = showRevisionNow;

                                /*  WHEN THE SHOW LAST MOVED, for the autosave's
                                    two seconds of quiet (§14.10). Stamped here
                                    because this is the one place that sees the
                                    show revision on both sides of a tick's
                                    commands; read by the BEFORE hook, which is
                                    where the decision is taken. The two halves
                                    split by what they are: this one observes,
                                    that one decides and submits. */
                                /*  WHAT THE MESSAGE THREAD FINISHED BINDING,
                                    into the table the tree and the surfaces
                                    read - on this thread, their only writer. A
                                    surface on a port that has just found its
                                    device connects and is painted whole here.
                                    One relaxed atomic on every other tick. */
                                if (auto rebound = portBinder.take(); ! rebound.empty())
                                {
                                    /*  A PORT OPENED AGAIN IS A NEW UNIT to the
                                        surface on it (2026-11-03): another device
                                        put behind it, or its own back after it
                                        went. Told before the declaration, which
                                        would otherwise see the same port, as
                                        connected as before, and keep what the
                                        last unit was sent. */
                                    std::vector<std::string> reopened;

                                    for (auto& port : rebound)
                                    {
                                        /*  AND A RATE CONTROL PUSHED ON A PORT
                                            WHOSE INPUT HAS GONE IS LET GO OF
                                            (audit 2026-12-24, A44; BWK): its
                                            interface unplugged mid-push sends
                                            no word that the stick came back. */
                                        if (port.gone || ! port.inputOpen)
                                            bindingBridge.inputClosed (port.id);

                                        if (port.gone)
                                            midiPorts.forget (port.id);
                                        else
                                        {
                                            //  What is on it now has been told nothing, and may be another (audit 2027-01-02, C35).
                                            bindingBridge.portReopened (port.id, ! port.inputKept, ! port.outputKept);

                                            /*  AND A DEVICE JUST CHOSEN IS WRITTEN DOWN by the
                                                identifier it was found by (audit 2027-01-02, C33), as
                                                at start: a state row, so on no history and nothing to
                                                save. Only where the show has none, and still names it. */
                                            const auto row = [&document, base = "/godot/port/" + port.id + "/"] (const char* name)
                                            { return document.getAttribute (base + name).value_or (std::string {}); };

                                            if (! port.inputMatched.empty() && row ("inputDeviceId").empty()
                                                  && row ("inputDevice") == port.inputFor)
                                                document.setAttribute ("/godot/port/" + port.id + "/inputDeviceId", port.inputMatched);

                                            if (! port.outputMatched.empty() && row ("outputDeviceId").empty()
                                                  && row ("outputDevice") == port.outputFor)
                                                document.setAttribute ("/godot/port/" + port.id + "/outputDeviceId", port.outputMatched);

                                            reopened.push_back (port.id);
                                            midiPorts.setBinding (port.id, std::move (port.binding));
                                        }
                                    }

                                    surfaceBridge->portsRebound (reopened);
                                    declareSurfaces();
                                    parameters.markStale();
                                }

                                /*  AND WHAT A `midi.rescan` FOUND (§64): the
                                    devices the menus offer, and one look more
                                    counted, which is what a window waiting to
                                    open its menu watches. Published from the
                                    runtime half, so nothing is marked stale. */
                                if (auto looked = portBinder.takeDevices())
                                {
                                    midiPorts.setDevices (std::move (looked->inputs), std::move (looked->outputs));
                                    midiPorts.countScan();

                                    /*  And what Windows says is plugged in: a
                                        port's sentence, on the show's half,
                                        says whether its device is unplugged
                                        or Windows' MIDI service is stuck. */
                                    if (midiPorts.setPlugged (std::move (looked->plugged)))
                                        parameters.markStale();
                                }

                                //  Where a restart of Windows' MIDI service stands (midi.restartService).
                                midiPorts.setRestart (midiServiceRestart.word());

                                const auto rebindPorts = [&portBinder, &document]
                                {
                                    if (portBinder.want (portWishesOf (document)))
                                        juce::MessageManager::callAsync ([&portBinder] { portBinder.rebind(); });
                                };

                                //  A port's own device picked again changes nothing in the show (second reading, 2026-12-28).
                                if (showRevisionNow == showRevisionSeen && portBinder.pickWaits())
                                    rebindPorts();

                                if (showRevisionNow != showRevisionSeen)
                                {
                                    showRevisionSeen = showRevisionNow;
                                    session.lastChangeTick = outcome.tick;

                                    /*  AND ANY FILE THE EDIT INTRODUCED goes
                                        to the analyser (PR 5.7), so a sound
                                        imported mid-session has its colours
                                        now rather than at the next open. A
                                        walk of the document's names and no
                                        file opened; every file already asked
                                        for is dropped inside `queue`, under a
                                        short lock each. Only on a SHOW edit -
                                        a GO moves standby, which is a state
                                        row, and walks nothing. */
                                    for (const auto& named : wfg::audio::mediaFilesNamedBy (document))
                                        analyser.queue (named);

                                    for (const auto& named : wfg::audio::pictureFilesNamedBy (document))
                                        analyser.queue (named);

                                    //  And looked for, a name the show has just gained (A7); one known is left be.
                                    mediaLocator.warm (wfg::audio::mediaFilesNamedBy (document));
                                    mediaLocator.warm (wfg::audio::pictureFilesNamedBy (document));

                                    /*  AND THE OPEN EDITS to the renderer
                                        (namespace draft §55): a cut, a move,
                                        a trim is a render; an edit that is
                                        gone or frozen is forgotten. */
                                    {
                                        std::set<std::string> open;

                                        for (const auto& job : openEditJobs())
                                        {
                                            open.insert (job.cue);
                                            renderer.offer (job);
                                        }

                                        /*  A FROZEN EDIT KEEPS ITS RENDER, for an
                                            unfreeze to find again; a cue whose
                                            sections are gone, or that is gone, is
                                            forgotten and its render let go of. */
                                        for (const auto& [cueId, render] : *renderer.snapshot())
                                            if (open.count (cueId) == 0)
                                                if (const auto node = document.findById (cueId);
                                                    ! node.isValid() || wfg::cue::sectionsIn (node).empty())
                                                    renderer.forget (cueId);
                                    }

                                    /*  AND WHAT THE SHOW NOW SAYS ABOUT ITS
                                        DEVICES reaches the table that talks to
                                        them (2026-09-22).

                                        Mounts were read once, when the bundle
                                        opened, and never again - which was
                                        right while the only way to change a
                                        host was to edit the file and reopen
                                        the show. Now that a person can retype
                                        a port during a tech rehearsal, this is
                                        what carries it to the socket. A dozen
                                        attribute reads per declared device, on
                                        a show edit only: a GO writes the
                                        standby, which is a state row and moves
                                        no revision at all. */
                                    wfg::tree::refreshMountDeclarations (document, mounts,
                                                                         target);

                                    /*  AND ITS SURFACES (Phase 6), for the same
                                        reason: a surface added, a port renamed
                                        or a strip made a DCA strip during a tech
                                        rehearsal reaches the bridge here. */
                                    /*  AND ITS MIDI PORTS (2026-09-25): a port
                                        added, or put on another device, is put
                                        on it now. The document is read here, on
                                        the tick thread; the devices are opened
                                        on the message thread, which is where
                                        enumerating them may block. What came of
                                        it is taken below, on a later tick. */
                                    /*  THE SERIAL PORTS AS THE EDIT LEFT THEM:
                                        a new path or speed opens the port
                                        again, on its own thread; the tick
                                        never waits for one. */
                                    serialPorts.reconcile (serialWantedOf (document));
                                    reconcileLinks();
                                    reconcileBroker (false);
                                    reconcileMqtt();

                                    rebindPorts();

                                    if (declareSurfaces())
                                        parameters.markStale();

                                    /*  AND THE CATALOGUES OF ANY PLUGIN JUST
                                        DECLARED (Phase 9a): a file read on a
                                        show edit, as the mounts are. */
                                    if (loadShowCatalogues())
                                        parameters.markStale();

                                    /*  AND WHO MAY BE HEARD FROM, built here
                                        for the same reason the trigger index
                                        is: the socket thread cannot read a
                                        document, so the tick thread hands it
                                        something immutable. */
                                    publishHearing();
                                    mountLeaderMoved = false;
                                }

                                /*  A DEVICE'S OTHER MACHINE TOOK OVER (namespace
                                    draft §208), with nothing of the show
                                    edited: whose reports are heard moved all
                                    the same. */
                                if (mountLeaderMoved)
                                {
                                    mountLeaderMoved = false;
                                    publishHearing();
                                }

                                /*  THE SHOW HANDED TO ITS FINGERPRINT'S WORKER
                                    (namespace draft §58, RD.10; pair/ShowCheck.h)
                                    on a machine that is paired: a deep copy of the
                                    tree, the tick's whole share - the canonical
                                    text, its hashes and its units are the
                                    worker's. One copy at a time, taken only while
                                    the worker is idle, and only once the show has
                                    been quiet for three ticks or a second has
                                    passed since the last, so a fader dragged over
                                    a show row costs a copy a second at most. */
                                if (pairRole != wfg::pair::Role::none && showRevisionNow != printOffered
                                      && (outcome.tick - session.lastChangeTick >= 3 || outcome.tick - printOfferedAt >= 50)
                                      && printer.idle())
                                {
                                    printer.offer (document.root().createCopy(), showRevisionNow);
                                    printOffered = showRevisionNow;
                                    printOfferedAt = outcome.tick;
                                }

                                /*  And whether an earlier session's afternoon is
                                    still waiting for an answer - the offer the
                                    open found, which only the two answers,
                                    `document.recover` and
                                    `document.discardRecovery`, withdraw. Before
                                    the publish, with the dot, or a client's
                                    offer to restore lingers one tick after the
                                    operator took it. */
                                state.documentRecovery = wfg::doc::hasRecoveryOffer (session);

                                /*  AND WHAT THE WRITER LAST FAILED TO DO, beside
                                    them and for the same reason. A failure on
                                    the writer has no record to be quoted at
                                    `/godot/engine/lastError` - its command was
                                    applied - so this is where a client that
                                    pressed save and still sees the dot lit
                                    finds out why (DocumentSession.h). */
                                state.documentWriteError = session.writeError;

                                /*  AND WHAT THE UNDO STACK LOOKS LIKE, read
                                    here for the reason the dot beside it is
                                    read here: before the publish below, or a
                                    client greys its Undo item one tick after
                                    the edit that ungreyed it.

                                    READ AND NEVER SUBSCRIBED TO. An
                                    UndoManager is a ChangeBroadcaster, and a
                                    listener on it would post to the message
                                    manager from this thread once per applied
                                    edit; namespace draft §14.9 makes that a
                                    rule. Four cheap reads a tick is the price
                                    of not having one. */
                                const auto& undoHistory =
                                    document.history (wfg::doc::UndoDomain::document);

                                state.documentCanUndo = undoHistory.canUndo();
                                state.documentCanRedo = undoHistory.canRedo();
                                state.documentUndoName = undoHistory.getUndoDescription().toStdString();
                                state.documentRedoName = undoHistory.getRedoDescription().toStdString();
                                state.documentUndoHistory =
                                    undoHistory.getUndoDescriptions().joinIntoString (" ").toStdString();
                                state.documentRedoHistory =
                                    undoHistory.getRedoDescriptions().joinIntoString (" ").toStdString();

                                //  The agent's own steps (§159), newest first, as the history beside them.
                                {
                                    std::string steps;
                                    const auto agent = document.agentSteps();

                                    for (auto at = agent.rbegin(); at != agent.rend(); ++at)
                                    {
                                        if (! steps.empty())
                                            steps += ' ';

                                        steps += std::to_string (at->number) + ":" + at->command
                                                 + (at->undone ? ":undone" : "");
                                    }

                                    state.documentAgentSteps = std::move (steps);
                                }
                                state.documentClipboard = document.clipboardText();
                                state.documentPartClipboard = document.partClipboardText();

                                /*  Published every tick, from the tick thread,
                                    like the lateness beside it. The audio
                                    thread only ever increments them. */
                                state.rtViolations = wfg::rt::violations();
                                state.rtForeignAllocations = wfg::rt::foreignAllocations();

                                /*  ANYTHING APPLIED MEANS THE DOCUMENT MAY HAVE
                                    MOVED, so the projection is rebuilt.

                                    Without this the whole serve loop is a
                                    read-only window: ParameterTree caches its
                                    document part and reuses it until told
                                    otherwise, so a write landed in the model,
                                    was logged as applied, was saved to disk -
                                    and was invisible to every client, for ever,
                                    with no error anywhere. The black-box driver
                                    is what found it; nothing in the unit suite
                                    could, because each of those tests publishes
                                    once.

                                    COARSER THAN THE PLAN'S LISTENER, which
                                    would rebuild only the affected subtree.
                                    This rebuilds on any applied command,
                                    including ones that touch no document node
                                    at all - a node.touch costs a full rebuild.
                                    It is correct and it is cheap where it
                                    matters: a tick with nothing in its queue
                                    does no work, and that is almost every tick.
                                    A listener is the refinement to reach for if
                                    a show is ever large enough for the
                                    difference to be measurable. */
                                if (outcome.applied > 0)
                                    parameters.markStale();

                                /*  AND THE TRIGGERS, republished with the tree
                                    and for the same reason: the matching
                                    happens on whichever thread the input
                                    arrived on - a socket thread for a datagram,
                                    this one for the clock - and none of them
                                    may read a document. So the tick thread
                                    reads it once, here, and publishes something
                                    immutable that anybody can hold. */
                                if (outcome.applied > 0 || triggerIndex == nullptr)
                                {
                                    triggerIndex =
                                        wfg::cue::TriggerIndex::build (document);
                                    nameSpace.publishTriggers (triggerIndex);
                                    midiIn.publishTriggers (triggerIndex);
                                    bindingBridge.publish (wfg::binding::BindingIndex::build (document));
                                }

                                state.refusedDatagrams =
                                    refusedDatagrams.load (std::memory_order_relaxed);

                                /*  AND WHAT GO.DOT'S BROKER IS DOING (namespace
                                    draft §67, AND; MQ.5), for its three rows. */
                                state.bindingLearn = bindingBridge.learning();

                                {
                                    const auto brokerNow = broker.stateNow();
                                    state.brokerState = brokerNow.state;
                                    state.brokerProblem = brokerNow.problem;
                                    state.brokerClients = brokerNow.clients;
                                }

                                /*  AND WHO IS CONNECTED AS A REMOTE (namespace
                                    draft §68, ANT), for network/remotes. */
                                state.remotes = server.remotesText();

                                /*  YOUR PRESETS, READ AGAIN (namespace draft §76,
                                    ARZ): taken when a reading has finished - one
                                    relaxed load every other tick - and the rows
                                    made again, since the table's revision alone
                                    does not move the show's half of the tree. */
                                if (auto yours = presetScanner.take())
                                {
                                    presets.adoptYours (std::move (*yours), presetScanner.folder());
                                    parameters.markStale();
                                }

                                if (const auto stamp = presetScanner.statusRevision(); stamp != presetStatusSeen)
                                {
                                    presetStatusSeen = stamp;
                                    auto said = presetScanner.status();
                                    state.presetsProblem = std::move (said.problem);
                                    state.presetsSaved = std::move (said.saved);
                                }

                                /*  AND WHAT THE NETWORK ANSWERED (namespace draft
                                    §76, ARW), copied only when it moved. */
                                if (const auto heardNow = discovery.revision();
                                    heardNow != discoverySeen || discoveryPick != discoveryPickSeen)
                                {
                                    discoverySeen = heardNow;
                                    discoveryPickSeen = discoveryPick;
                                    state.found = discovery.foundText();
                                    state.discovery = discovery.mode();
                                    state.discoveryProblem = discoveryPick.empty() ? discovery.problem() : discoveryPick;
                                }

                                /*  HOW LATE THE SHOW'S TIMECODE HAS BEEN
                                    (namespace draft §59): MTC as its lane
                                    counts it, LTC as the audio side's generator
                                    does - relaxed loads, nothing waits. */
                                state.mtcLate = midiOut.timecodeLate();
                                state.mtcWorstMs = midiOut.timecodeWorstMs();
                                state.ltcLate = runner.player() != nullptr ? runner.player()->timecodeLate() : 0u;

                                /*  AND WHAT THE CODES COMING IN ARE DOING
                                    (namespace draft §60, TG.5), from the maps
                                    `code.heard` keeps, at the sample now: at
                                    rest, `none`, for a source the show does
                                    not name - no map is looked for then. A code
                                    no time group reads is written nowhere
                                    (TG.11's faults, part 2), and is read off its
                                    watcher's own map instead: the Timecode tab
                                    shows a code arriving whether or not anything
                                    in the show reads it. */
                                {
                                    const auto now = runner.videoClockNow();
                                    const auto readout = [&runner, now] (const std::string& source, bool written,
                                                                         const wfg::timecode::CodeWatch& watch)
                                    {
                                        if (source.empty() || written)
                                            return runner.codeReadout (source, now);

                                        const auto own = watch.map();
                                        return wfg::timecode::readoutOf (&own, now);
                                    };

                                    state.ltcIn = readout (ltcSource, ltcWritten, ltcWatch);
                                    state.mtcIn = readout (mtcSource, mtcWritten, mtcWatch);
                                }

                                if (outcome.tick % 250 == 0 || outcome.tick < 2 || std::exchange (serialLookAgain, false))
                                {
                                    ++serialScans;

                                    /*  The serial ports this machine has, for
                                        the Devices tab's path menu (PC.10). */
                                    serialPortsFound.clear();
                                    for (const auto& port : wfg::serial::systemPorts())
                                        serialPortsFound += (serialPortsFound.empty() ? "" : "\n") + port.path + "\t" + port.about;
                                }
                                state.serialPorts = serialPortsFound;
                                state.serialScans = serialScans;

                                /*  WHAT A PATCH IS EDITED IN, as the editors' thread last
                                    found it (§51, ACO): a Pd installed or downloaded
                                    meanwhile within five seconds. */
                                state.patchEditor = editorDesk.patchEditor();

                                /*  THE ANALYSIS CACHE'S LAST SWEEP (§52), looked at
                                    under the analyser's lock only when it moved. */
                                /*  THE RENDERS (namespace draft §55): the readout
                                    when they moved, and a render a newer one
                                    replaced let go of once no run plays it - a
                                    sounding run keeps its file until its next
                                    run (ADP), so what it names waits.

                                    AND WHAT WAITS IS ASKED AGAIN EVERY TICK
                                    UNTIL IT GOES (2026-10-13). It was asked only
                                    when the renders moved, so a render held for
                                    the run playing it was kept until some later
                                    edit happened to move them - after the run
                                    had ended, and in a show edited no further,
                                    until the next open swept it: the edit made
                                    while a cue sounds, the case ADP is for. The
                                    held ones are few and the walk is the runs',
                                    and only while one is held. */
                                if (const auto moved = renderer.changes(); moved != editRenderSeen || rendersHeld)
                                {
                                    if (moved != editRenderSeen)
                                    {
                                        editRenderSeen = moved;
                                        state.editRender = wfg::audio::EditRenderer::readoutText (*renderer.snapshot());
                                    }

                                    rendersHeld = false;

                                    for (const auto& file : renderer.takeStale())
                                    {
                                        auto named = false;

                                        for (const auto& run : runs.all())
                                            named = named || (! run.isFinished() && run.media == file);

                                        //  Or a picture up on it (§55.5), or the monitor's tile (§55.13).
                                        named = named || runner.namesMovieFile (file) || (! tileFileShown.empty() && file == tileFileShown);

                                        if (named)
                                        {
                                            renderer.stale (file);
                                            rendersHeld = true;
                                        }
                                        else
                                        {
                                            renderer.discard (file);
                                        }
                                    }
                                }

                                if (const auto moved = analyser.sweepChanges(); moved != mediaCacheSweepSeen)
                                {
                                    mediaCacheSweepSeen = moved;
                                    state.mediaCacheSweep = wfg::audio::MediaAnalyser::sweepText (analyser.sweepStatus());
                                }

                                /*  THE SHOW'S FONTS READ AGAIN (namespace draft §62): the
                                    Runner draws its text cues from them, and the two
                                    readouts say what is carried and what was last done. */
                                if (const auto moved = fontShelf.changes(); moved != fontsSeen)
                                {
                                    fontsSeen = moved;
                                    const auto carried = fontShelf.current();
                                    runner.setFonts (carried);
                                    state.fonts = carried->listing();
                                    state.fontsJob = fontShelf.jobText();
                                }
                                if (const auto install = pdInstaller.status(); ! install.state.empty())
                                    state.patchEditorInstall = install.state + "\t" + std::to_string (install.percent)
                                                             + "\t" + install.problem + "\t"
                                                             + wfg::process::editor::downloadSource();

                                auto current = parameters.publish (outcome.tick, state);

                                /*  WHAT THE SURFACES SHOULD SHOW, from the tree
                                    just published - motors, displays, LEDs,
                                    rings and colour, the differences only. */
                                if (current != nullptr)
                                    surfaceBridge->afterTick (current, touches, ticks.passCount());

                                //  And what the Stream Decks show (§95), from the same tree.
                                if (current != nullptr)
                                    deckBridge->afterTick (current, ticks.passCount());

                                //  And which runs the bindings of a cue are live for (AQY).
                                if (current != nullptr)
                                    bindingBridge.afterTick (current);

                                /*  And the rows of the show a process cue's patch
                                    hears, read off it next tick (namespace draft §51). */
                                runner.noteSnapshot (current);

                                /*  THE CLIENT THAT CAUSED IT, ON THIS MACHINE:
                                    on a following backup a client's command
                                    comes back as `main:peer:<its origin>`, and
                                    is still that client's - its own fader is
                                    not pushed back at it a link's delay late
                                    (RD.6, origin::localClientOf). */
                                if (previous != nullptr && current != nullptr)
                                {
                                    const auto causedBy = wfg::origin::localClientOf (outcome.soleOrigin);
                                    server.publishChanges (wfg::tree::diff (*previous, *current), *current,
                                                           causedBy.size() == outcome.soleOrigin.size()
                                                             ? outcome.soleOrigin
                                                             : std::string (causedBy));
                                }

                                previous = std::move (current);
                            });

        wfg::audio::SettingsPump settingsPump ([&] (const wfg::audio::AudioSettings& settings, bool defaultsOnly)
        {
            if (defaultsOnly)
            {
                const auto error = wfg::audio::saveAudioDefaults (
                    engineCacheFolder().getSiblingFile ("audio-defaults.xml").getFullPathName().toStdString(), settings);
                engine.submit ("engine", "audio.defaultsReady", { wfg::osc::Value::string (error) });
                return;
            }

            // Joining the sole model owner also prevents a queued GO from racing
            // device teardown. The admission check holds gestures until ready.
            ticks.stop();

            /*  A CAPTURE IS ONE STRETCH OF ONE CLOCK (RD.9b): the interface
                opened again counts again, and the file ends here, saying so. */
            if (capture != nullptr)
                capture->end ("the audio settings were applied and the interface opened again");

            const auto hadDevice = deviceDriver != nullptr;
            if (deviceDriver) deviceDriver->close();
            if (driver) driver->stop();
            if (dummy) dummy->stop();
            player.reset();
            runner.setPlayer (nullptr);
            std::string error;
            const auto shape = audioShapeOf (document);
            auto wanted = deviceRequestFor (settings, shape, target, static_cast<std::int64_t> (proxyDeadlineUs));
            if (settings.enabled)
            {
                if (! deviceDriver)
                    deviceDriver = std::make_unique<wfg::audio::DeviceAudioDriver> (
                        engineCacheFolder().getFullPathName().toStdString());

                deviceDriver->host().setHold (&showHold);
                deviceDriver->host().setProxyServices (proxyServices);
                deviceDriver->host().setCardSound (cardSound.region());
                deviceDriver->setWorkgroups (&workgroups);
                if (! shape.problem.empty()) error = shape.problem;
                else if (! deviceDriver->open (wanted)) error = deviceDriver->lastError();
                else if (! wfg::TickClock::create (deviceDriver->settings().sampleRate))
                    error = "The device sample rate does not support the 50 Hz show clock";
                else if (! deviceDriver->host().inspectNodeIds().ok())
                    error = "The audio graph contains duplicate node identities";
            }
            if (! error.empty())
            {
                deviceDriver->close();
                if (! hadDevice || ! deviceDriver->open (activeDeviceRequest))
                {
                    if (hadDevice) error += "; the previous interface could not be restored";
                    deviceDriver.reset();
                }
                else error += "; the previous interface was restored";
            }
            else if (! settings.enabled) deviceDriver.reset();
            else activeDeviceRequest = wanted;

            int rate = ticks.sampleRate(), buffer = blockSize, inputs = 0, outputs = 0;
            if (deviceDriver)
            {
                const auto granted = deviceDriver->settings();
                rate = granted.sampleRate;
                buffer = granted.blockSize;
                inputs = deviceDriver->inputChannels();
                outputs = deviceDriver->outputChannels();
                player = std::make_unique<wfg::audio::HostPlayer> (deviceDriver->host(), engine);
                blockSource = &deviceDriver->host().clock();
            }
            else if (driver && [&]
                     {
                         /*  A `--HOSTED` SERVE GETS ITS HOSTED GRAPH BACK whenever
                             Apply leaves it no interface (audit 2026-12-02), as
                             the rebuild does - not only after an error, and
                             opened again first: stop() took its engine down, so
                             start() alone always failed, and the serve fell to a
                             silent dummy clock with no player. */
                         /*  AND WHEN IT CANNOT COME BACK, THAT IS SAID (proofread
                             2026-12-02), in the words the rebuild uses: a
                             failure here fell to the same silent dummy with
                             the error left empty. An error from the interface
                             above is kept; this one is added to it. */
                         const auto say = [&error] (const std::string& why)
                         {
                             error += (error.empty() ? "" : "; ") + (why.empty() ? std::string ("the hosted graph could not be built again") : why);
                             return false;
                         };

                         if (! shape.problem.empty())
                             return error.empty() ? say (shape.problem) : false;    // said above, when an interface was asked for

                         auto reopen = driver->openedWith();
                         reopen.outputChannels = shape.outputs;

                         if (! driver->open (reopen))
                             return say (driver->lastError());

                         driver->host().setProxyServices (proxyServices);
                         driver->host().setCardSound (cardSound.region());

                         if (! driver->host().buildEdit (editSpecOf (shape, target, static_cast<std::int64_t> (proxyDeadlineUs))))
                             return say (driver->host().lastError());

                         return driver->start() || say (driver->lastError());
                     }())
            {
                player = std::make_unique<wfg::audio::HostPlayer> (driver->host(), engine);
                blockSource = &driver->clock();
                rate = driver->host().settings().sampleRate;
                buffer = driver->host().settings().blockSize;
                outputs = driver->host().settings().outputChannels;
            }
            else
            {
                dummy = std::make_unique<wfg::DummyAudioClock> (rate, buffer);
                dummy->setHold (&showHold);
                blockSource = &dummy->clock();
                dummy->start();
            }
            runner.setPlayer (player.get());
            runner.setMediaFolder (target.getChildFile ("media").getFullPathName().toStdString());
            converter.setMediaFolder (target.getChildFile ("media").getFullPathName().toStdString());
            runner.setPluginsFolder (target.getChildFile ("plugins").getFullPathName().toStdString());
            sessionClock.use (*blockSource, ticks.rebaseAudio (rate));
            engine.submit ("engine", "audio.settingsReady",
                { wfg::osc::Value::string (error), wfg::osc::Value::int32 (rate),
                  wfg::osc::Value::int32 (buffer), wfg::osc::Value::int32 (inputs),
                  wfg::osc::Value::int32 (outputs), wfg::osc::Value::string (
                      deviceDriver ? deviceDriver->availableBufferSizes() : std::string {}),
                  wfg::osc::Value::int32 (deviceDriver ? deviceDriver->inputLatency() : 0),
                  wfg::osc::Value::int32 (deviceDriver ? deviceDriver->outputLatency() : 0) });
            if (deviceDriver)
                engine.submit ("engine", "audio.editBuilt",
                    { wfg::osc::Value::string (deviceDriver->deviceName()),
                      wfg::osc::Value::int32 (activeDeviceRequest.edit.tracks),
                      wfg::osc::Value::int32 (deviceDriver->settings().outputChannels),
                      wfg::osc::Value::int32 (deviceDriver->host().inspectNodeIds().nodes) });

            /*  AN APPLY MADE DURING AN OUTAGE ENDS IT (decision DI): the
                interface it was waiting for is closed, whatever opened in its
                place, so the show's clock runs again - and the second-resolution
                triggers it slept through are not all fired at once. */
            if (ticks.isSuspended())
            {
                clockForget.store (true);
                ticks.setSuspended (false);
            }

            ticks.start();
        });
        audioState.requestSettings = [&settingsPump] (const wfg::audio::AudioSettings& settings, bool defaultsOnly)
        { settingsPump.post (settings, defaultsOnly); };

        /*  AND `pairing.xml` (namespace draft §58, RD.4), the audio defaults'
            shape: a pairing command asks on the tick thread, this writes on the
            message thread, and `pair.saved` says what came of it - written, or
            refused `write-failed` with the reason, which a client reads at
            `/godot/engine/lastError`. What the command line overrode is never
            in what is written: the commands write `stored`, the file's own
            (pair/PairSettings.h). Before the ticks start, so no command can
            ask before there is somebody to answer. */
        wfg::pair::SavePump pairSaves ([&engine] (const wfg::pair::PairSettings& settings)
        {
            const auto error = wfg::pair::save (pairingFile().getFullPathName().toStdString(), settings);
            engine.submit ("engine", "pair.saved", { wfg::osc::Value::string (error) });
        });
        pairing.requestSave = [&pairSaves] (const wfg::pair::PairSettings& settings) { pairSaves.post (settings); };

        /*  LOAD NOW (2026-09-26): the graph built again from the show as it
            stands - a plugin added to the set, taken out or moved - on exactly
            what plays now: the same interface, rate, block and patches, or the
            same hosted driver. The clock is gapped as for audio.apply, and the
            same two records say what came of it. A failed rebuild on an
            interface falls back to the graph it had. With no graph at all
            there is nothing to rebuild, and it says so as ready. */
        settingsPump.rebuild = [&]
        {
            ticks.stop();

            if (capture != nullptr)
                capture->end ("the graph was built again (Load now)");

            player.reset();
            runner.setPlayer (nullptr);
            const auto hadDevice = deviceDriver != nullptr;

            std::string error;
            const auto shape = audioShapeOf (document);
            const auto edit = editSpecOf (shape, target, static_cast<std::int64_t> (proxyDeadlineUs));

            if (! shape.problem.empty())
            {
                error = shape.problem;
            }
            else if (deviceDriver)
            {
                auto wanted = activeDeviceRequest;
                wanted.edit = edit;
                wanted.logicalOutputs = std::max (shape.outputs, static_cast<int> (wanted.outputPatch.size()));
                deviceDriver->close();

                if (deviceDriver->open (wanted))
                {
                    activeDeviceRequest = wanted;
                }
                else
                {
                    error = deviceDriver->lastError();
                    deviceDriver->close();

                    if (deviceDriver->open (activeDeviceRequest))
                        error += "; the graph it had was put back";
                    else
                    {
                        error += "; the graph it had could not be put back";
                        deviceDriver.reset();
                    }
                }
            }
            else if (driver)
            {
                /*  Stopping the hosted driver takes its engine down with it,
                    so it is opened again the way it was - with the show's
                    output count as it stands - and the graph built on that. */
                auto reopen = driver->openedWith();
                reopen.outputChannels = shape.outputs;
                driver->stop();

                if (! driver->open (reopen))
                    error = driver->lastError();
                else
                {
                    driver->host().setProxyServices (proxyServices);
                    driver->host().setCardSound (cardSound.region());

                    if (! driver->host().buildEdit (edit))
                        error = driver->host().lastError();
                }
            }

            int rate = ticks.sampleRate(), buffer = blockSize, inputs = 0, outputs = 0;

            if (deviceDriver)
            {
                const auto granted = deviceDriver->settings();
                rate = granted.sampleRate;
                buffer = granted.blockSize;
                inputs = deviceDriver->inputChannels();
                outputs = deviceDriver->outputChannels();
                player = std::make_unique<wfg::audio::HostPlayer> (deviceDriver->host(), engine);
                blockSource = &deviceDriver->host().clock();
            }
            else if (driver && driver->start())
            {
                player = std::make_unique<wfg::audio::HostPlayer> (driver->host(), engine);
                blockSource = &driver->clock();
                rate = driver->host().settings().sampleRate;
                buffer = driver->host().settings().blockSize;
                outputs = driver->host().settings().outputChannels;
            }
            else if (hadDevice)
            {
                /*  THE INTERFACE COULD NOT BE PUT BACK, and the clock the show
                    was reading went with it: `blockSource` still pointed into
                    the driver just destroyed (found 2026-09-28). A steady
                    clock of the same shape keeps the control plane ticking,
                    as audio.apply's own failure does. */
                dummy = std::make_unique<wfg::DummyAudioClock> (rate, buffer);
                dummy->setHold (&showHold);
                blockSource = &dummy->clock();
                dummy->start();
            }

            runner.setPlayer (player.get());
            sessionClock.use (*blockSource, ticks.rebaseAudio (rate));
            engine.submit ("engine", "audio.settingsReady",
                { wfg::osc::Value::string (error), wfg::osc::Value::int32 (rate),
                  wfg::osc::Value::int32 (buffer), wfg::osc::Value::int32 (inputs),
                  wfg::osc::Value::int32 (outputs), wfg::osc::Value::string (
                      deviceDriver ? deviceDriver->availableBufferSizes() : std::string {}),
                  wfg::osc::Value::int32 (deviceDriver ? deviceDriver->inputLatency() : 0),
                  wfg::osc::Value::int32 (deviceDriver ? deviceDriver->outputLatency() : 0) });

            if (deviceDriver)
                engine.submit ("engine", "audio.editBuilt",
                    { wfg::osc::Value::string (deviceDriver->deviceName()),
                      wfg::osc::Value::int32 (activeDeviceRequest.edit.tracks),
                      wfg::osc::Value::int32 (deviceDriver->settings().outputChannels),
                      wfg::osc::Value::int32 (deviceDriver->host().inspectNodeIds().nodes) });

            ticks.start();
        };
        audioState.requestRebuild = [&settingsPump] { settingsPump.postRebuild(); };

        /*  THE INTERFACE'S CLOCK MOVED, AND THE SHOW FOLLOWS IT (PRD §6.2,
            2026-09-28). `audio.clockMoved` has stopped what played; this
            brings the engine up again on the interface as it runs now, with
            the graph it had - Load now stays the door for a plugin set not
            yet applied (decision DJ). The clock is gapped as for audio.apply,
            the same two records say what came of it, and the outage ends
            with them: the show's clock runs again, and the second-resolution
            triggers it slept through are not all fired at once.

            Nothing to follow any more - the interface went away again, or
            came back as it was - leaves the paused show exactly as it stood,
            waiting, on the graph and the player it still has. A follow that
            fails is opened again from the start, as an Apply would; and
            failing that, the steady clock keeps the control plane up and the
            error says why there is no sound. */
        settingsPump.follow = [&]
        {
            if (! deviceDriver) return;

            ticks.stop();
            const auto outcome = deviceDriver->followClock (activeDeviceRequest);

            if (outcome == wfg::audio::DeviceAudioDriver::Follow::nothing)
            {
                ticks.start();
                return;
            }

            if (capture != nullptr)
                capture->end ("the interface's clock moved and the show followed it");

            player.reset();
            runner.setPlayer (nullptr);
            std::string error;

            if (outcome == wfg::audio::DeviceAudioDriver::Follow::failed)
            {
                error = "The interface's clock moved and the show could not follow it: "
                      + deviceDriver->lastError();

                if (deviceDriver->open (activeDeviceRequest))
                    error += "; the interface was opened again from the start";
                else
                {
                    error += "; the interface could not be opened again";
                    deviceDriver.reset();
                }
            }

            if (deviceDriver && ! wfg::TickClock::create (deviceDriver->settings().sampleRate))
            {
                error = "The interface's new rate does not support the 50 Hz show clock";
                deviceDriver.reset();
            }

            int rate = ticks.sampleRate(), buffer = blockSize, inputs = 0, outputs = 0;

            if (deviceDriver)
            {
                const auto granted = deviceDriver->settings();
                rate = granted.sampleRate;
                buffer = granted.blockSize;
                inputs = deviceDriver->inputChannels();
                outputs = deviceDriver->outputChannels();
                player = std::make_unique<wfg::audio::HostPlayer> (deviceDriver->host(), engine);
                blockSource = &deviceDriver->host().clock();
            }
            else
            {
                dummy = std::make_unique<wfg::DummyAudioClock> (rate, buffer);
                dummy->setHold (&showHold);
                blockSource = &dummy->clock();
                dummy->start();
            }

            runner.setPlayer (player.get());
            sessionClock.use (*blockSource, ticks.rebaseAudio (rate));
            clockForget.store (true);
            ticks.setSuspended (false);

            engine.submit ("engine", "audio.settingsReady",
                { wfg::osc::Value::string (error), wfg::osc::Value::int32 (rate),
                  wfg::osc::Value::int32 (buffer), wfg::osc::Value::int32 (inputs),
                  wfg::osc::Value::int32 (outputs), wfg::osc::Value::string (
                      deviceDriver ? deviceDriver->availableBufferSizes() : std::string {}),
                  wfg::osc::Value::int32 (deviceDriver ? deviceDriver->inputLatency() : 0),
                  wfg::osc::Value::int32 (deviceDriver ? deviceDriver->outputLatency() : 0) });

            if (deviceDriver)
                engine.submit ("engine", "audio.editBuilt",
                    { wfg::osc::Value::string (deviceDriver->deviceName()),
                      wfg::osc::Value::int32 (activeDeviceRequest.edit.tracks),
                      wfg::osc::Value::int32 (deviceDriver->settings().outputChannels),
                      wfg::osc::Value::int32 (deviceDriver->host().inspectNodeIds().nodes) });

            ticks.start();
        };
        audioState.followClock = [&settingsPump] { settingsPump.postFollow(); };

        bool connectionLost = false;
        std::atomic<bool> reconnectRequested { false };
        audioState.reconnect = [&] { reconnectRequested.store (true); };
        double resumeRequestedAt = 0, clockMovedAt = 0;
        audioState.resumePlayback = [&]
        {
            if (! deviceDriver || ! deviceDriver->resumeConnection()) return false;
            // Clock triggers missed during an outage must not all fire on return.
            clockForget.store (true);
            ticks.setSuspended (false);
            return true;
        };
        /*  WHAT THE MAINTENANCE BELOW HAS SEEN AND NOT YET NOTED: the worst
            late tick and the interface's gaps since the last note, held so a
            burst is one line a second rather than one every 40 ms. The message
            thread's only. */
        std::int64_t lateHeld = 0, gapsHeld = 0;
        double gapLongestHeldMs = 0.0, answerLongestHeldMs = 0.0, notedAt = 0.0;

        settingsPump.maintenance = [&]
        {
            /*  WHAT THE MACHINE DID THAT NOBODY DECIDED, noted in the engine
                log (2026-10-06, after a morning of a clock that stopped and
                went with no record of it anywhere): a tick two or more late,
                an interface that left a gap between its calls for sound, and
                the device stopping and starting. The first two tell apart a
                show's clock held up on its own thread - the cursors stall, the
                sound plays on - from one stopped because the sound stopped.

                THE LOG ONLY, NEVER STDERR. A pipe nobody reads fills, and a
                write to a full one waits for ever - on this thread, which
                Tracktion needs to start a sound: the black-box drivers read a
                server's stderr only when they stop it, and a Debug build late
                every few ticks stopped its runs dead within seconds. The log's
                writer never makes its caller wait. */
            {
                const auto rate = std::max (1, ticks.sampleRate());
                const auto ms = [] (double value) { return juce::String (value, 1).toStdString(); };
                const auto say = [&engine] (const std::string& text) { engine.log().note (text); };
                const auto atTick = [&ticks] { return ", by tick " + std::to_string (ticks.lastTick()); };

                lateHeld = std::max (lateHeld, ticks.takeWorstLateness());

                if (deviceDriver)
                {
                    const auto timing = deviceDriver->takeCallbackTiming();
                    const auto samplesOf = [rate] (double milliseconds)
                    {
                        return static_cast<std::int64_t> (std::llround (milliseconds * rate / 1000.0));
                    };

                    if (const auto answer = samplesOf (timing.longestCallbackMs);
                        answer > audioCallbackMaxSeen.load (std::memory_order_relaxed))
                        audioCallbackMaxSeen.store (answer, std::memory_order_relaxed);

                    if (timing.gaps > 0)
                    {
                        /*  The longest answer in the same 40 ms as the gap: what
                            says whether Go.dot held the interface up. */
                        answerLongestHeldMs = std::max (answerLongestHeldMs, timing.longestCallbackMs);
                        audioGapsSeen.fetch_add (timing.gaps, std::memory_order_relaxed);

                        if (const auto gap = samplesOf (timing.longestGapMs);
                            gap > audioGapMaxSeen.load (std::memory_order_relaxed))
                            audioGapMaxSeen.store (gap, std::memory_order_relaxed);

                        gapsHeld += timing.gaps;
                        gapLongestHeldMs = std::max (gapLongestHeldMs, timing.longestGapMs);
                    }

                    /*  THE DEVICE STOPPED OR STARTED, whoever did it - its
                        driver's own reset, an outage's reopen, an Apply - with
                        the rate and block it came back at; rare, so said when
                        seen. The session's first start is noted too, which
                        dates the log's clock. */
                    if (timing.stops > 0 || timing.errors > 0)
                        say ("audio interface stopped" + std::string (timing.errors > 0 ? " with an error" : "")
                             + (timing.stops + timing.errors > 1
                                  ? " (" + std::to_string (timing.stops + timing.errors) + " times)" : std::string())
                             + atTick());

                    if (timing.starts > 0)
                        say ("audio interface started at " + std::to_string (deviceDriver->settings().sampleRate)
                             + " Hz, " + std::to_string (deviceDriver->settings().blockSize) + " samples"
                             + (timing.starts > 1 ? " (" + std::to_string (timing.starts) + " times)" : std::string())
                             + atTick());
                }

                const auto now = juce::Time::getMillisecondCounterHiRes();
                const auto lateEnough = lateHeld >= 2 * ticks.samplesPerTick();

                if ((lateEnough || gapsHeld > 0) && now - notedAt >= 1000.0)
                {
                    notedAt = now;

                    if (lateEnough)
                        say ("tick thread up to " + ms (1000.0 * static_cast<double> (lateHeld) / rate) + " ms late"
                             + atTick());

                    if (gapsHeld > 0)
                        say ("audio interface quiet for up to " + ms (gapLongestHeldMs) + " ms"
                             + (gapsHeld > 1 ? " (" + std::to_string (gapsHeld) + " gaps)" : std::string())
                             + "; Go.dot's longest answer " + ms (answerLongestHeldMs) + " ms against a block of "
                             + ms (deviceDriver ? 1000.0 * deviceDriver->settings().blockSize / rate : 0.0) + " ms"
                             + atTick());

                    lateHeld = 0;
                    gapsHeld = 0;
                    gapLongestHeldMs = 0.0;
                    answerLongestHeldMs = 0.0;
                }
            }

            if (! deviceDriver) return;
            if (reconnectRequested.exchange (false)) deviceDriver->reconnect();
            const auto recovery = deviceDriver->serviceRecovery();
            if (! deviceDriver->recoveryPaused()) { connectionLost = false; clockMovedAt = 0; return; }
            if (! connectionLost)
            {
                connectionLost = true;
                ticks.setSuspended (true);
                engine.submit ("engine", "audio.connection", { wfg::osc::Value::boolean (false) });
            }
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (recovery.ready && now - resumeRequestedAt >= 250.0)
            {
                resumeRequestedAt = now;
                engine.submit ("engine", "audio.connection", { wfg::osc::Value::boolean (true) });
            }

            /*  THE SAME INTERFACE ON ANOTHER CLOCK, asked back and refused
                (PRD §6.2): the engine is told, at most every two seconds while
                it stands, and its handler stops what plays and asks for the
                follow above - which, done, ends the outage and this with it. */
            else if (recovery.moved && now - clockMovedAt >= 2000.0)
            {
                clockMovedAt = now;
                engine.submit ("engine", "audio.clockMoved",
                    { wfg::osc::Value::int32 (recovery.sampleRate),
                      wfg::osc::Value::int32 (recovery.blockSize) });
            }
        };

        {
            /*  THE WINDOW, IF ASKED FOR, and this scope is its whole life.
                Built BEFORE THE CLOCK RUNS, and that ordering is a measurement
                rather than a preference.

                M25 put it after the audio start and before `ticks.start()`,
                which read as two and a half seconds of worst-case lateness on
                a five-hundred-cue show - against sixteen milliseconds with no
                window - and the instrument dutifully called it RED. It was not
                the GUI competing with the tick thread: the median and the 95th
                percentile were bit-identical with the window open. It was
                CATCH-UP. The sample clock had been running for as long as the
                window took to build - peer, fonts, five hundred rows - and the
                tick thread, started afterwards, inherited a hundred and
                twenty-five ticks of backlog and reported exactly that while it
                worked through them in four hundred milliseconds.

                So the window is built while nothing is counting samples, and
                the clock and the thread that consumes it start together. A
                window that cannot open still fails before any audio has begun,
                which is the other reason this is early.

                Destroyed after the clock has stopped and the loop has
                returned, so no timer can fire and no tick can be in flight
                while it goes - and before the session is finished and the
                servers stopped below, which is everything it ever read out of
                a snapshot still standing.

                The doors it is handed are the only ones it has (§14.16):
                the engine to submit to, the tree to read, and the analyser's
                table to draw a waveform from - which is the same table the
                HTTP route serves the page from, handed over rather than asked
                for through a socket this process would be opening to itself.
                `quit` is the flag SIGINT sets, so the watchdog ends the loop
                the one way it already knows, inside fifty milliseconds. */
            std::unique_ptr<wfg::Client> client;

            const auto launchAnother = [&args, &target] (const std::string& folderPath, bool createNew)
            {
                return launchShowWindow (args, target, folderPath, createNew);
            };

            if (wantWindow)
            {
                wfg::ClientHost clientHost { engine, parameters, &mediaInfo,
                                             [] { interrupted = 1; }, themePath, launchAnother, {}, {} };

                /*  A PLUGIN'S DESCRIPTION, for its editing helper: off this
                    machine's scan, the same list the voices' children are
                    made from, whatever the audio is doing. */
                clientHost.describePlugin = [&knownList] (const std::string& identifier)
                {
                    return knownList.describe (identifier);
                };

                clientHost.pluginWorkFolder = engineCacheFolder().getChildFile ("editor")
                                                                 .getFullPathName().toStdString();

                clientHost.pluginTap = [&deviceDriver, &driver] (const std::string& fxId)
                {
                    if (deviceDriver != nullptr)
                        return deviceDriver->host().tapFor (fxId);

                    if (driver != nullptr)
                        return driver->host().tapFor (fxId);

                    return wfg::plugin::region::TapView {};
                };

                /*  THE TAKES' PICTURES, off whichever audio host is current:
                    asked on the window's thread, which is the one an interface
                    is changed on, so the host cannot go from under it. */
                clientHost.takes = &takePictures;
                clientHost.openSettingsAtStart = showSettingsAtStart;

                /*  A SHOW INSIDE GO.DOT'S OWN FOLDER IS SAID TO BE THERE (§167,
                    the author's "say so, do not move"): a performance made from
                    the empty show of earlier versions lives there, and every
                    movie converted for it. A launch's only - `--remember` - so
                    a driver's scratch folder beside its engine folder is not. */
                if (remember)
                    clientHost.hiddenFolder = goDotsOwnFolderAround (target).getFullPathName().toStdString();

                clientHost.showRememberedBefore = showRememberedBefore;

                //  Where the window remembers the folder sounds were last picked from.
                if (remember)
                {
                    clientHost.rememberIn = lastShowFile().getParentDirectory().getFullPathName().toStdString();

                    //  File > Open recent (§106), from the same folder.
                    clientHost.recentShows = []
                    {
                        std::vector<std::string> shows;

                        for (const auto& show : wfg::app::recent::read (recentShowsFile()))
                            shows.push_back (show.getFullPathName().toStdString());

                        return shows;
                    };

                    clientHost.forgetRecentShows = [] { wfg::app::recent::forget (recentShowsFile()); };
                }

                /*  FILE > CLOSE OTHER SHOWS (§106): the windows that hold a show
                    on this computer, asked through the files beside their claims
                    (app/OpenShows.h) - never over the network. */
                if (openShow != nullptr)
                {
                    clientHost.otherShows = []
                    {
                        std::vector<std::string> shows;

                        for (const auto& other : wfg::app::OpenShow::othersOpen())
                            shows.push_back (other.show.getFullPathName().toStdString());

                        return shows;
                    };

                    clientHost.askOtherShowsToClose = []
                    {
                        auto asked = 0;

                        for (const auto& other : wfg::app::OpenShow::othersOpen())
                        {
                            //  Granted first, while this window is the one in front (app/Raise.h).
                            wfg::app::letComeForward (other.processId);

                            if (wfg::app::OpenShow::askToClose (other))
                                ++asked;
                        }

                        return asked;
                    };

                    clientHost.closeAsked = [&openShow] { return openShow->closeAsked(); };

                    //  Which show an agent works on: the one last in front (mcp/AgentHub.h).
                    clientHost.inFront = [&openShow] { openShow->agentInFront(); };
                }

                //  Where a newer Go.dot is asked about (§78): GitHub's, unless a test names another.
                if (args.containsOption ("--update-url"))
                    clientHost.updateUrl = args.getValueForOption ("--update-url").toStdString();

                clientHost.traffic = &traffic;

                //  The fifth door (Console.h): the canvases, small, for the video monitor.
                clientHost.monitorCanvases = [&videoHost] (bool wanted) { videoHost.setMonitoring (wanted); };

                //  And the picked cue alone (§47, AAH): asked of the tick, read back from the renderer.
                clientHost.previewCue = [&tileWish] (const std::string& cueId, double seconds)
                {
                    const std::lock_guard<std::mutex> hold { tileWish.lock };

                    if (cueId == tileWish.cue && std::abs (seconds - tileWish.seconds) < 1.0e-6)
                        return;

                    tileWish.cue = cueId;
                    tileWish.seconds = seconds;
                    ++tileWish.serial;
                };

                //  And where a new cue would land (§92): what a capture asking for `standby` reads.
                clientHost.handsPlace = [&windowPlace] (const std::string& picked, const std::string& list)
                {
                    const std::lock_guard<std::mutex> hold { windowPlace.lock };
                    windowPlace.place = wfg::tree::HandsPlace { picked, list };
                };

                clientHost.cueTile = [&videoHost]
                {
                    auto tile = videoHost.cueTile();
                    return wfg::ClientHost::CueTile { tile.serial, tile.width, tile.height,
                                                      std::vector<unsigned char> (tile.rgb.begin(), tile.rgb.end()) };
                };
                clientHost.canvasPictures = [&videoHost]
                {
                    std::vector<wfg::ClientHost::CanvasPicture> out;

                    for (auto& picture : videoHost.canvasPictures())
                        out.push_back ({ std::move (picture.canvasId), picture.width, picture.height,
                                         static_cast<long long> (picture.sample),
                                         std::vector<unsigned char> (picture.rgb.begin(), picture.rgb.end()) });

                    return out;
                };

                //  The show's template (§25), for this window's document.
                clientHost.compareWithTemplate = [&target] { return wfg::doc::Template::compare (target); };
                clientHost.updateTemplate = [&target] (const std::vector<wfg::TemplatePick>& picks, bool copySounds)
                {
                    return wfg::doc::Template::update (target, picks, copySounds);
                };
                clientHost.makeTemplate = [&target] { return wfg::doc::Template::makeTemplate (target); };

                //  An Ableton Live set, imported into a new show (§29).
                /*  A SET NEVER TAKES THE APP WITH IT EITHER (audit 2026-12-24),
                    as a workspace below does not: the scenes are read on the
                    message thread and the import on a thread of its own with
                    nothing above it, and what either throws on somebody
                    else's file - no memory left for it, above all - is a set
                    not read, said in the window. */
                clientHost.readImportScenes = [] (const std::vector<std::string>& sets)
                {
                    try
                    {
                        return readImportScenes (sets);
                    }
                    catch (const std::exception& problem)
                    {
                        wfg::ImportScenes out;
                        out.error = std::string ("the set could not be read: ") + problem.what();
                        return out;
                    }
                };
                clientHost.findAlsFiles = [] (const std::vector<std::string>& sets, const std::vector<std::string>& folders)
                {
                    try
                    {
                        return findAlsFiles (sets, folders);
                    }
                    catch (const std::exception& problem)
                    {
                        wfg::ImportFiles out;
                        out.error = std::string ("the set could not be read: ") + problem.what();
                        return out;
                    }
                };
                clientHost.importSets = [] (const wfg::ImportRequest& request,
                                            const std::function<void (const std::string&)>& progress)
                {
                    try
                    {
                        return importSets (request, progress);
                    }
                    catch (const std::exception& problem)
                    {
                        wfg::ImportResult failed;
                        failed.said = std::string ("the set was not imported: ") + problem.what();
                        return failed;
                    }
                };

                //  A QLab workspace, imported into a new show (§46).
                clientHost.readQlabLists = [] (const std::string& workspace) { return readQlabLists (workspace); };
                /*  A WORKSPACE NEVER TAKES THE APP WITH IT (audit 2026-12-02,
                    A6): whatever reading somebody else's file throws is a
                    workspace not read, said in the window, and not
                    std::terminate with a show open beside it. */
                clientHost.findQlabOutputs = [] (const std::string& workspace, const std::vector<int>& lists,
                                                 const std::vector<std::string>& folders)
                {
                    try
                    {
                        return findQlabOutputs (workspace, lists, folders);
                    }
                    catch (const std::exception& problem)
                    {
                        wfg::ImportOutputs out;
                        out.error = std::string ("the workspace could not be read: ") + problem.what();
                        return out;
                    }
                };
                clientHost.findQlabFiles = [] (const std::string& workspace, const std::vector<std::string>& folders)
                {
                    return findQlabFiles (workspace, folders);
                };
                clientHost.importQlab = [] (const wfg::ImportRequest& request,
                                            const std::function<void (const std::string&)>& progress)
                {
                    try
                    {
                        return importQlab (request, progress);
                    }
                    catch (const std::exception& problem)
                    {
                        wfg::ImportResult failed;
                        failed.said = std::string ("the workspace was not imported: ") + problem.what();
                        return failed;
                    }
                };

               #if JUCE_LINUX
                /*  Not once the .deb is installed: it has told the desktop
                    for everybody (scripts/package-linux-deb.sh), and a copy
                    of it for one user would only shadow it. */
                if (! juce::File ("/usr/share/applications/go.dot.desktop").existsAsFile())
                {
                    clientHost.associate = []
                    {
                        const auto program = juce::File::getSpecialLocation (juce::File::currentExecutableFile)
                                               .getParentDirectory();
                        return wfg::app::associate (false, program, wfg::app::defaultDataHome()).said;
                    };
                }
               #endif

                client = makeClient (clientHost);

                if (client == nullptr)
                    return 2;   // the factory has already said why

                /*  WHAT THE SYSTEM ASKS, to the window. A file to open is this
                    window's show, which comes forward, or another, which opens
                    as Open show... opens it; quitting is the window's own close,
                    which asks first and refuses in show mode. */
                if (application.has_value())
                {
                    application->onOpen = [&client, &target, &launchAnother] (const juce::String& opened)
                    {
                        if (! juce::File::isAbsolutePath (opened))
                            return;

                        if (wfg::doc::Bundle::folderFor (juce::File (opened)) == target)
                        {
                            client->bringToFront();
                            return;
                        }

                        if (const auto refused = launchAnother (opened.toStdString(), false); ! refused.empty())
                            std::cerr << "wfg serve: " << refused << std::endl;
                    };

                    application->onQuit = [&client] { client->requestClose(); };

                    for (const auto& opened : openedAtLaunch)
                        application->onOpen (opened);
                }
            }

            /*  THREE CLOCKS, AND ALL THREE ANSWERED FOR.

                `--device` opens a real interface, `--hosted` builds a Tracktion
                graph under a dummy clock, and neither means a plain dummy. This
                was written as a pair - hosted, or else the dummy - and the
                device path fell down the `else`, where `dummy` is a null
                unique_ptr and `dummy->start()` is a segmentation fault.

                It was invisible because of WHERE it lands: the whole banner has
                already been printed by then, ports, client URL and the granted
                device settings, so the terminal says the engine is up and the
                engine is gone. A browser opening the address it was just handed
                gets a refused connection, and the only clue is an exit code
                nobody was looking at.

                The device driver starts its own callback inside `open()` -
                which is why there is nothing to start here - and that asymmetry
                is exactly what made a two-branch decision look complete. */
            if (deviceDriver != nullptr)
            {
                //  Already running: `open()` built the graph and started the
                //  callback, and its failure was reported where it happened.
            }
            else if (driver != nullptr)
            {
                if (! driver->start())
                {
                    std::cerr << "wfg serve --hosted: " << driver->lastError() << std::endl;
                    return 2;
                }
            }
            else
            {
                dummy->start();
            }

            // Device callbacks may already have run while the UI was built.
            // Start session time here rather than catching up those samples.
            sessionClock.use (*blockSource, 0);

            /*  THE PORT MTC COMES IN ON, told to the input before anything is
                played into it (§60, TG.4): the first tick tells it too, but a
                quarter frame `--midi-play` sent before that tick would take
                the triggers' road and be lost. Read here, before the ticks
                start, while the document is still this thread's to read. */
            if (! midiPlayJobs.empty())
                midiIn.listenForMtcOn (wfg::midi::mtcInOf (document).port);

            ticks.start();

            /*  AND WHAT `--midi-play` PLAYS, from now (AIZ): each file on a
                thread of its own, into its port's input as if a cable had
                brought it, stamped as it goes in. Stopped before the ticks
                are, and before anything it reaches through the input goes. */
            std::vector<std::unique_ptr<wfg::midi::MidiPlayer>> midiPlayers;

            for (auto& job : midiPlayJobs)
            {
                midiPlayers.push_back (std::make_unique<wfg::midi::MidiPlayer> (
                    std::move (job.lines), job.loop,
                    [&midiIn, port = job.portId] (const wfg::midi::Bytes& bytes, std::int64_t arrivalNanos)
                    {
                        midiIn.inject (port, bytes, arrivalNanos);
                    }));

                midiPlayers.back()->start();
            }

            /*  STARTED: whatever goes wrong from here is said in the window,
                not in a box after it (app/StartupReport.h). */
            wfg::app::StartupReport::windowIsUp();

            /*  The main thread from here on is JUCE's, and only JUCE's. Phase 2
                needs a message thread for plugin scanning and device callbacks, so
                it is stood up now rather than retrofitted around a loop of our own. */
            runMessageLoopUntilInterrupted();

            //  The window goes with this scope; the application outlives it.
            if (application.has_value())
            {
                application->onOpen = nullptr;
                application->onQuit = nullptr;
            }

            for (auto& playing : midiPlayers)
                playing->stop();

            ticks.stop();

            /*  THE NOTES A CUE LEFT DOWN ARE ENDED NOW (2026-10-02, the review
                of K4, namespace draft §23.15), not when `midiOut` goes out of
                scope: the tick thread that feeds it has just stopped, and what
                follows - the save settled, the audio device closed, the
                servers stopped - can take seconds a held note would ring
                through. The destructor's own `stop` then does nothing. */
            midiOut.stop();
        }

        /*  A CLEAN EXIT TIDIES `recovery/` AWAY ONLY WHEN THERE IS NOTHING IN IT
            ANYBODY COULD WANT (§14.10).

            AFTER `ticks.stop()`, because that has joined the only thread that
            writes the document or the session or hands the writer work, so
            what is read here is final and nothing can autosave behind this
            line.

            AND AFTER THE WRITER HAS BEEN DRAINED (PR 5.5, second half), which
            `finishSession` does first: a save queued at Ctrl-C lands, and is
            settled, before anybody asks whether the document is dirty - asked
            a moment earlier, the answer would be "yes" about a show that was on
            its way to the disk. A kill loses what was queued, and that is
            accepted: every file is either old and whole or new and whole.

            NOT DIRTY, because a tidy shutdown with unsaved work is precisely
            the case the folder exists for: an operator who closes the engine
            without saving and then wishes they had is the same person as one
            whose laptop died, a few seconds later. And ONLY THIS SESSION'S OWN
            `recovery/`: while it still holds an earlier session's unanswered
            offer it is that session's afternoon, which a clean exit of THIS one
            has no business deciding about, and a `recovery.previous.N/` is
            never touched here at all - the next start offers it.

            A folder that will not delete is left, silently: the next start
            offers it, and the offer is the honest description of what is on
            the disk. */
        wfg::doc::finishSession (document, session, writer);

        if (deviceDriver != nullptr)
            deviceDriver->close();
        if (driver != nullptr)
            driver->stop();
        if (dummy != nullptr)
            dummy->stop();

        /*  THE CAPTURE LAST, with nothing left to write into it: the ring
            drained, the WAV's header whole, the sidecar saying it closed. */
        if (capture != nullptr)
            capture->stop();

        /*  THE GATE OPEN BEFORE ANYTHING IT PASSES TO GOES (RD.6): the tick
            thread that closed it has stopped, and a datagram or a patch still
            submitting while the dialler and the gate are taken down is then
            queued for an engine that will not tick again, never handed to them. */
        engine.setGated (false);

        editorDesk.stop();

        /*  THE OSC PORT BEFORE THE WEB PORT (namespace draft §209). A Go.dot
            started while this one closes asks the web port whether the usual
            two are free, and the OSC port is not shared: let go last, it was
            still held when the other was found free. Only the tick thread sends
            from this socket, and it has stopped. */
        udp.stop();
        server.stop();
        fetcher.stop();
        presetScanner.stop();
        discovery.stop();
        probe.stop();
        listener.stop();
        dialler.stop();
        spaceMouse.stop();
        streamDecks.stop();

        /*  The renderer between two blocks, its part file left for the next
            open's sweep; then the analyser. */
        renderer.stop();

        /*  Between two frames, or a few kilobytes into a hash: a Ctrl-C does
            not sit through a gigabyte of WAV. What it had not reached is
            analysed again at the next open, or read from the cache. */
        analyser.stop();

        //  The show's fingerprint worker (RD.10), after the fingerprint it may be making.
        printer.stop();

        engine.log().close();

        return 0;
    }

//==============================================================================
int wfg::runConsole (int argc, char** argv, ClientFactory makeClient, AgentKnowledge agentKnowledge, StartFactory makeStart)
{
    /*  THE ARGUMENTS AS UTF-8 BEFORE ANYTHING READS THEM (audit 2026-12-02,
        A10): Windows hands a plain `main` the ANSI code page, and every child
        dispatched below reads its paths as UTF-8 - a user named Hélène had a
        renderer that could never find its own region, and no picture. */
    const wfg::app::Utf8Arguments utf8 { argc, argv };

    /*  A PEER THAT HANGS UP DOES NOT END THE SHOW (namespace draft §129, BFU;
        found in the OSCQuery Automation Plugin, 2026-11-11).
        On macOS and Linux, a write to a TCP connection the other end has
        closed raises SIGPIPE, and SIGPIPE ends a process that has not said
        otherwise: at once, with no crash report and nothing in the log.
        juce::StreamingSocket::write is a plain send() with no flag against it,
        and the MQTT broker, a TCP serial link, every TLS stream, the OSCQuery
        GET and the Pd editor's question all write that way - a phone leaving
        the broker while a message was queued for it would have stopped the
        show dead. Ignored, the write fails with EPIPE, which each of them
        already takes as the connection gone. Process-wide and first, so every
        child dispatched below is covered too, and anything written later.
        Windows has no such signal. */
#ifdef SIGPIPE
    std::signal (SIGPIPE, SIG_IGN);
#endif

    /*  BEFORE ANYTHING MAKES AN LV2 FORMAT (plugin/PluginScan.h): on Windows
        a set LV2_PATH crashes JUCE's LV2 host, so it is forgotten here - and
        by every child launched from here - and said so once, on stderr. */
    if (const auto setAside = wfg::plugin::setAsideLv2PathOnWindows(); ! setAside.empty())
        std::cerr << "wfg: LV2_PATH (" << setAside << ") is set aside: JUCE reads it with Unix separators,"
                     " which a Windows drive letter breaks; scan an LV2 folder by name instead" << std::endl;

    /*  A HELPER KEEPS NOTHING ITS PARENT HAD OPEN (audit 2026-12-24, A37;
        namespace draft §185). On Windows the child is made with inheritance
        off (plugin/ChildLaunch.h). Elsewhere it is forked, and ChildLaunch.h
        said the sockets carry close-on-exec; they do not - the server's are
        asio's and JUCE's, which set no such flag - so the plugin host, a
        plugin's window and the renderer each held the engine's listening
        port, and one of them hung after a crash of the engine kept the port
        from the next start. A helper is handed nothing by descriptor - its
        region and its ring are named by path - so the first thing it does is
        close every one above the three it was started with. */
   #if ! defined (_WIN32)
    if (argc > 1)
    {
        const std::string_view helper { argv[1] };

        if (helper == "plugin-host" || helper == "plugin-editor" || helper == "video-render")
        {
            auto most = ::sysconf (_SC_OPEN_MAX);

            if (most <= 0 || most > 4096)
                most = 4096;

            for (int descriptor = 3; descriptor < static_cast<int> (most); ++descriptor)
                ::close (descriptor);
        }
    }
   #endif

    /*  TRACKTION'S SCAN CHILD, dispatched before any verb is read (Phase 9a,
        §17.7): a plugin scan launches this same binary with a pipe option,
        and that process is the scan and nothing else. */
    if (wfg::plugin::runScanChildIfAsked (argc, argv))
        return 0;

    /*  AND THE PLUGIN HOST CHILD (Phase 9a, §17.6): `wfg plugin-host …` is
        one plugin's sandbox and nothing else, dispatched before the locale
        and the verbs for the same reason. */
    if (int childExit = 0; wfg::plugin::runPluginHostIfAsked (argc, argv, childExit))
        return childExit;

    /*  AND A PLUGIN'S EDITING HELPER (author, 2026-09-25): `wfg plugin-editor
        …` is one plugin's own window, in a process of its own so a crash in
        it takes down a window and never a voice. */
    if (int childExit = 0; wfg::plugin::runPluginEditorIfAsked (argc, argv, childExit))
        return childExit;

    /*  AND `wfg video-render …` is the pictures, in a process of their own so a
        graphics driver's fault takes away a picture and never the show (Phase
        8a, namespace draft 35.4). Before the locale too: it reads the region's
        numbers as numbers and no document text. */
    if (int childExit = 0; wfg::video::runVideoRenderIfAsked (argc, argv, childExit))
        return childExit;

    if (const auto localeFailure = applyLocaleAndStrip (argc, argv); localeFailure != 0)
        return localeFailure;

    juce::ConsoleApplication app;

    /*  No default command and no help command, and that is a scope decision
        rather than an omission: a default command makes ConsoleApplication
        return 0 for ANY unrecognised argument, and a binary that exits 0 on
        nonsense is worse than one with no help text. `wfg` with no arguments,
        or with an argument we do not know, prints "Unrecognised arguments" to
        stderr and returns 1.

        Handlers that return void take the success path: findAndRunCommand wraps
        the call in invokeCatchingFailures and returns 0 unless fail() was
        called. The ones that need a real exit code call fail() with it. */
    app.addCommand ({ "--version|-v",
                      "--version",
                      "Prints the Go.dot version and the linked JUCE and Tracktion Engine versions",
                      {},
                      [] (const juce::ArgumentList&) { printVersion(); } });

    app.addCommand ({ "selftest",
                      "selftest",
                      "Boots the message thread and the engine, applies one command, exits 0",
                      {},
                      [] (const juce::ArgumentList&) { runSelftest(); } });

    app.addCommand ({ "commands",
                      "commands",
                      "Lists every named command the engine exposes",
                      {},
                      [] (const juce::ArgumentList&) { listCommands(); } });

    app.addCommand ({ "devices",
                      "devices",
                      "Lists the audio devices this machine can play through",
                      {},
                      [] (const juce::ArgumentList&) { listDevices(); } });

    app.addCommand ({ "midi",
                      "midi",
                      "Lists the MIDI ports this machine has, by the names --midi-in takes",
                      {},
                      [] (const juce::ArgumentList&) { listMidi(); } });

    app.addCommand ({ wfg::video::videoProbeVerb,
                      "video-probe [--run] [--card=<id>] [--mode=1080p50] [--seconds=60] [--key] [--sound] [--ten-bit] [--report=<file>]",
                      "Lists the video cards and cameras this machine has; with --run, plays bars, a flash and a beep to a card and says what happened",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          std::vector<std::string> words;

                          for (int i = 1; i < args.size(); ++i)
                              words.push_back (args[i].text.toStdString());

                          if (const auto code = wfg::video::runVideoProbe (wfg::video::card::system(), words, std::cout); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "canon",
                      "canon <file> [--in-place]",
                      "Rewrites a show document in canonical form, or reports why it cannot",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runCanon (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "template",
                      "template diff|update|make <performance> [--pick=<id>[:<field>,...]]... [--all] [--copy-sounds]",
                      "A performance and its show's template cue list: what differs, bring picks into it, or make one",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runTemplate (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "import-als",
                      "import-als <set.als>... --into=<folder> [--template=<set.als>] [--scenes=1-14,16] [--no-media] [--search=<folder>]...",
                      "Ableton Live sets imported into a new show: one GO per scene, its sounds copied into media/;"
                      " several sets are a tour, a performance each",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runImportAls (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "import-qlab",
                      "import-qlab <workspace.qlab4|.qlab5> --into=<folder> [--lists=1-2,4] [--no-media] [--no-pairs]",
                      "A QLab 4 or 5 workspace imported into a new show: its cue lists, groups, sounds, fades and"
                      " network cues, its sounds copied into media/",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runImportQlab (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "associate",
                      "associate [--remove]",
                      "Linux: makes .wfg shows open with this copy of Go.dot, for this user - or takes that back",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runAssociate (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "validate",
                      "validate <bundle-or-file>",
                      "Checks a bundle or a show document against the schema and reports every problem",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runValidate (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "analyse",
                      "analyse <bundle> [--force]",
                      "Works out the spectral colour of every media file a bundle names, and caches it beside them",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runAnalyse (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "tree",
                      "tree <bundle-or-file> [--address=<addr>]",
                      "Prints the parameter tree as OSCQuery JSON, with no server in the way",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runTree (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "schema",
                      "schema [--out=<file>] [--check=<file>]",
                      "Writes the bundle's RELAX NG grammar, or checks a committed copy against it",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runSchema (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "presets",
                      "presets [--check] [--folder=<dir>] [--user-presets=<dir>]",
                      "Lists the device presets installed beside the binary and your own, or checks that every one loads and names its sources",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runPresets (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    /*  THE USAGE STRING IS WHAT AN OPERATOR READS AT 04:12, so every flag the
        verb parses is in it. `--device` and `--device-type` were parsed for a
        phase and appeared in no usage line (§14.10 found it); they are here now
        beside `--hosted`, with the bar saying what the parser already enforces -
        the two are different block sources and the verb refuses both at once.
        `--device` alone opens the default device, and `--device-type` takes
        the heading `wfg devices` prints above each group of names. */
    app.addCommand ({ "plugins",
                      "plugins [--scan[=vst3|au|lv2]] [--path=<dir>] [--retry-skipped] [--retry=<file>]"
                      " [--progress=<file>] [--stop-file=<file>] [--list] [--catalogue=<identifier>]"
                      " [--engine-folder=<dir>]",
                      "Scans this machine for plugins, out of process, or lists what the last scan found",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runPlugins (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "serve",
                      "serve <bundle> --sample-rate=N --buffer=N [--proxy-deadline-us=N]"
                      " [--hosted [--render=<wav>] [--input-wav=<wav>] | --device[=<name>] [--device-type=<type>]]"
                      " [--capture=<wav> [--capture-inputs=<first>-<last>]]"
                      " [--ui=<dir>] [--midi-in=<device>] [--midi-out=<port>=<device>] [--midi-render=<port>=<file>]"
                      " [--midi-play=<port>=<file>] [--midi-play-loop=<port>=<file>]"
                      " [--http-port=N] [--osc-port=N] [--log=<file>] [--messages=<file>] [--recover]"
                      " [--window [--theme=<file>] [--show-settings] [--start] [--remember] [--update-url=<url>]]"
                      " [--engine-folder=<dir>] [--no-video-window] [--presets=<dir>] [--user-presets=<dir>] [--hold]"
                      " [--no-mdns | --mdns-port=N [--mdns-peer=<host>:<port>[,...]]]"
                      " [--role=main|backup|none] [--peer=<host>[:<port>]]... [--link-timeout=<seconds>]"
                      " [--mcp] [--mcp-port=N]",
                      "Serves a bundle over OSCQuery and OSC until interrupted",
                      {},
                      [&makeClient, &agentKnowledge, &makeStart] (const juce::ArgumentList& args)
                      {
                          /*  A window asked for and never reached says why in
                              a box, for whoever double-clicked a show and has
                              no terminal to read (app/StartupReport.h). Held
                              out here so that every thread runServe started
                              has stopped before std::cerr gets its buffer back. */
                          if (args.containsOption ("--messages"))
                              wfg::app::messagesInto (args.getValueForOption ("--messages").toStdString());

                          std::optional<wfg::app::StartupReport> report;

                          if (args.containsOption ("--window"))
                              report.emplace();

                          const auto code = runServe (args, makeClient, agentKnowledge, makeStart);

                          if (report.has_value())
                              report->showIfFailed (code);

                          if (code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    /*  THE AI AGENT'S ADDRESS, held for every open show (mcp/AgentHub.h):
        started by the first show whose AI Agent switch is on, and gone a few
        seconds after the last. Not for typing; a show starts it. */
    app.addCommand ({ "agent-hub",
                      "agent-hub [--port=N]",
                      "Holds the AI agent's address for every open show and passes each request to one",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          const auto port = args.containsOption ("--port")
                                              ? args.getValueForOption ("--port").getIntValue()
                                              : wfg::mcp::defaultPort;

                          if (const auto code = wfg::mcp::runAgentHub (port, wfg::app::OpenShow::defaultEntries());
                              code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    app.addCommand ({ "replay",
                      "replay <log> [--bundle=<dir>] [--out=<dir>]",
                      "Replays an event log into a fresh engine and checks it reproduces it exactly",
                      {},
                      [] (const juce::ArgumentList& args)
                      {
                          if (const auto code = runReplay (args); code != 0)
                              juce::ConsoleApplication::fail ({}, code);
                      } });

    /*  THE ARGUMENTS AS UTF-8, which is what macOS and Linux hand a program:
        JUCE's own reading takes each one as seven-bit text, so a path through
        "Histoire(s) du Théâtre" arrived as "ThÃ©Ã¢tre" and no file of that name
        was found (found importing a QLab workspace, namespace draft §46).
        Windows's too, now that Utf8Arguments has rebuilt them from the wide
        command line at the top of this function. */
    juce::StringArray arguments;

    for (int at = 1; at < argc; ++at)
        arguments.add (juce::String::fromUTF8 (argv[at]));

    return app.findAndRunCommand (juce::ArgumentList (juce::String::fromUTF8 (argv[0]), arguments));
}

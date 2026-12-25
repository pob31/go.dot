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
    PHASE 0 SCAFFOLD — four assertions, each about something a green compile
    does NOT prove.

    Every one of these would still pass trivially if it were checking that the
    build compiled, which is why none of them does. They check that the pinned
    versions are the ones actually LINKED, that the compile definitions from
    wfg::deps actually ARRIVED at this target, and that the vendor code is
    reachable at run time rather than merely present on a link line.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <juce_core/juce_core.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <tracktion_engine/tracktion_engine.h>

#include <atomic>
#include <concepts>
#include <memory>
#include <string>
#include <thread>

//==============================================================================
TEST_CASE ("toolchain: the linked JUCE is the pinned JUCE")
{
    /*  A RUNTIME pin assertion, and that is the whole value of it.

        scripts/check-pins.py already checks the gitlink SHA, but a git-level
        gate cannot see a stale ccache entry or a .lib left over from before a
        submodule bump. This one can: SystemStats::getJUCEVersion() is compiled
        into juce_core's object code, so if the string here disagrees with
        WFG_PIN_JUCE, what is linked is not what is checked out.

        WFG_PIN_JUCE arrives from cmake/WfgOptions.cmake through wfg::deps.
    */
    const std::string reported = juce::SystemStats::getJUCEVersion().toStdString();

    INFO ("linked JUCE reports: " << reported << ", pin is " << WFG_PIN_JUCE);
    CHECK (reported.find (WFG_PIN_JUCE) != std::string::npos);
}

//==============================================================================
TEST_CASE ("toolchain: Tracktion Engine's compiled code is linked")
{
    /*  Engine::getVersion() is an out-of-line static (tracktion_Engine.cpp:120),
        so this call cannot be satisfied by headers alone — it forces the linker
        to pull that translation unit out of wfg_thirdparty. It constructs
        nothing: an Engine builds fifteen subsystems and writes PropertyStorage
        into the user's application-data directory, which has no business
        running in a unit test on a CI runner.

        DO NOT ASSERT THE NUMBER. At the develop (3.5.0) tag this returns
        "Tracktion Engine v3.1.0" — measured on 2026-09-04, and it disagrees
        with TE's own VERSION.md. Asserting "3.2.0" here would fail today;
        asserting "3.1.0" would silently pass through a future bump that fixed
        the string. The prefix is the part that means something, and
        WFG_PIN_TE stays a documented pin only, checked at the git level by
        scripts/check-pins.py.
    */
    const std::string reported = tracktion::engine::Engine::getVersion().toStdString();

    INFO ("linked Tracktion Engine reports: " << reported);
    CHECK_FALSE (reported.empty());
    CHECK (reported.rfind ("Tracktion Engine", 0) == 0);
}

//==============================================================================
TEST_CASE ("toolchain: the wfg::deps compile definitions reached this target")
{
    /*  A compile-time assertion inside a test case on purpose: if wfg::deps
        did not reach wfg_tests, this file does not build, and the failure names
        the flag that went missing instead of producing a link error or — far
        worse — a second, differently-configured copy of the JUCE headers.

        These four are the module-configuration decisions with consequences
        outside the compiler:
          JUCE_USE_CURL=0                 keeps libcurl4-openssl-dev off the apt line
          JUCE_WEB_BROWSER=0              keeps libwebkit2gtk-4.1-dev off it
          JUCE_MODAL_LOOPS_PERMITTED=0    a modal loop in a show engine is a hang
          JUCE_STRICT_REFCOUNTEDPOINTER=1 hygiene, and TE's own reference sets it
    */
    static_assert (JUCE_USE_CURL == 0,
                   "JUCE_USE_CURL must be 0 - see cmake/WfgThirdParty.cmake and the Linux apt line");
    static_assert (JUCE_WEB_BROWSER == 0,
                   "JUCE_WEB_BROWSER must be 0 - see cmake/WfgThirdParty.cmake and the Linux apt line");
    static_assert (JUCE_MODAL_LOOPS_PERMITTED == 0,
                   "JUCE_MODAL_LOOPS_PERMITTED must be 0 - a modal loop in a show engine is a hang");
    static_assert (JUCE_STRICT_REFCOUNTEDPOINTER == 1,
                   "JUCE_STRICT_REFCOUNTEDPOINTER must be 1");

    /*  Phase 9a: the one hosting switch, compiled in on every platform so the
        scan child and the sandbox can load a VST3. Asserted so a build that
        lost it fails here rather than at the first plugin nobody can find. */
    static_assert (JUCE_PLUGINHOST_VST3 == 1,
                   "JUCE_PLUGINHOST_VST3 must be 1 - see cmake/WfgThirdParty.cmake (Phase 9a)");

    /*  And LV2 beside it on every platform (2026-09-26), the SDK being
        JUCE's own vendored copy. */
    static_assert (JUCE_PLUGINHOST_LV2 == 1,
                   "JUCE_PLUGINHOST_LV2 must be 1 - see cmake/WfgThirdParty.cmake (2026-09-26)");

   #if JUCE_MAC
    /*  And AU where there is such a thing (2026-09-26). */
    static_assert (JUCE_PLUGINHOST_AU == 1,
                   "JUCE_PLUGINHOST_AU must be 1 on macOS - see cmake/WfgThirdParty.cmake (2026-09-26)");
   #endif

    // Our own definitions travel the same path, so proving one of them arrives
    // as a usable string literal proves the mechanism, not just the flags.
    CHECK (std::string (WFG_PRODUCT_NAME) == "Go.dot");
    CHECK_FALSE (std::string (WFG_VERSION).empty());
}

//==============================================================================
namespace
{
    /*  Asked through a template so that an UNPATCHED Tracktion answers false,
        with the static_assert's own sentence, instead of failing somewhere
        inside a requires-expression on a non-dependent type - which the
        language makes a hard error with nothing of ours in it. */
    template <typename Behaviour>
    constexpr bool carriesPatch0001 = requires (Behaviour& behaviour)
    {
        { behaviour.autoTempoClipsUseDefaultTimeStretcher() } -> std::same_as<bool>;
    };
}

TEST_CASE ("toolchain: Tracktion carries Go.dot's patches, and Signalsmith is compiled in")
{
    /*  Namespace draft §22.3, decision DQ: the build applies
        patches/tracktion_engine/series to the Tracktion checkout before a line
        of it compiles (cmake/WfgTracktionPatches.cmake). A build that somehow
        compiled the pin WITHOUT them - a tree reset after the configure, a
        cached object from before - would still link, and every cue in
        varispeed would go through a stretcher with nothing to say so. This
        file does not build against that tree.

        And the stretcher itself (DZ): the define is what makes Signalsmith
        Tracktion's default mode, so it has to reach this target exactly as it
        reaches Tracktion's own. */
    static_assert (TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH == 1,
                   "TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH must be 1 - see cmake/WfgThirdParty.cmake (2026-09-28)");
    static_assert (tracktion::engine::TimeStretcher::defaultMode == tracktion::engine::TimeStretcher::signalsmithDefault,
                   "Signalsmith must be Tracktion's default stretcher, which the define decides");
    static_assert (carriesPatch0001<tracktion::engine::EngineBehaviour>,
                   "Tracktion does not carry patches/tracktion_engine/0001 - configure again "
                   "(cmake/WfgTracktionPatches.cmake applies the series)");

    /*  The patch changes nothing for anybody who does not ask: its default is
        what Tracktion has always done. Go.dot's own engine behaviour is the
        one that says no, and AudioTests asks what that does to a cue. */
    tracktion::engine::EngineBehaviour defaults;
    CHECK (defaults.autoTempoClipsUseDefaultTimeStretcher());
}

//==============================================================================
TEST_CASE ("toolchain: JUCE carries Go.dot's patches - a malformed WAV is refused, an XML document reads only itself")
{
    /*  patches/JUCE/0002 and 0003: JUCE's own fixes from 8.0.17 and 9.0.5, carried
        on the JUCE Tracktion pins by the author's decision of 2026-11-02
        (cmake/WfgJucePatches.cmake). Each check below is one an unpatched JUCE
        fails quietly, without reading past anything: the faults themselves are
        not reproduced here. 0004 (zip) and 0005 (PNG, GIF) have no such quiet
        check; check-pins (g) and the configure's stamp say they are on. */

    // 0002: a reader is made only for a format that holds together. A 12-bit
    // PCM WAV was taken before - any depth up to 32 was - and is refused now.
    juce::MemoryOutputStream wav;
    wav.write ("RIFF", 4);
    wav.writeInt (36 + 4);
    wav.write ("WAVEfmt ", 8);
    wav.writeInt (16);
    wav.writeShort (1);            // PCM
    wav.writeShort (1);            // one channel
    wav.writeInt (44100);
    wav.writeInt (44100 * 2);
    wav.writeShort (2);
    wav.writeShort (12);           // bits per sample
    wav.write ("data", 4);
    wav.writeInt (4);
    wav.writeInt (0);

    juce::WavAudioFormat format;
    const std::unique_ptr<juce::AudioFormatReader> reader (
        format.createReaderFor (new juce::MemoryInputStream (wav.getMemoryBlock(), true), true));
    CHECK_MESSAGE (reader == nullptr,
                   "a 12-bit WAV was opened: is patches/JUCE/0002-wav-aiff-malformed.patch on?");

    // 0003: elements nested past 256 deep are refused, where the parser used
    // to recurse once a level for as deep as the document went.
    juce::String deep;

    for (int i = 0; i < 300; ++i)
        deep << "<e>";

    for (int i = 0; i < 300; ++i)
        deep << "</e>";

    juce::XmlDocument deepDocument (deep);
    CHECK (deepDocument.getDocumentElement() == nullptr);
    CHECK_MESSAGE (deepDocument.getLastParseError().contains ("nested too deeply"),
                   "is patches/JUCE/0003-xml-entities-depth.patch on?");

    // 0003: a document read from a file no longer reads the external DTD it
    // names, which could be any file on the machine. The folder is named apart
    // for each run, as the two locales' runs go side by side.
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getNonexistentChildFile ("wfg-toolchain-xml-" + juce::Uuid().toString().substring (0, 8), {});
    REQUIRE (folder.createDirectory());
    REQUIRE (folder.getChildFile ("outside.dtd").replaceWithText ("<!ENTITY secret \"from outside\">"));
    const auto show = folder.getChildFile ("show.xml");
    REQUIRE (show.replaceWithText ("<!DOCTYPE doc SYSTEM \"outside.dtd\"><doc>&secret;</doc>"));

    juce::XmlDocument fromFile (show);
    const auto element = fromFile.getDocumentElement();
    CHECK_MESSAGE ((element == nullptr || ! element->getAllSubText().contains ("from outside")),
                   "the document read outside.dtd: is patches/JUCE/0003-xml-entities-depth.patch on?");
    folder.deleteRecursively();
}

//==============================================================================
TEST_CASE ("toolchain: JUCE carries Go.dot's own changes - a touch source may exist on macOS (§125)")
{
    /*  patches/JUCE-local/0001 (namespace draft §125, BFD): Go.dot's own change
        to JUCE, so the Mac's USB touch panel reader can hand JUCE a finger as a
        touch source of its own. Applied on every platform, so every tree says
        so; the file compiles on macOS alone, where JUCE is then asked. */
    const auto source = juce::File (WFG_REPO_ROOT)
                            .getChildFile ("ThirdParty/JUCE/modules/juce_gui_basics/native/juce_NSViewComponentPeer_mac.mm")
                            .loadFileAsString();
    REQUIRE (source.isNotEmpty());

    const auto at = source.indexOf ("bool detail::MouseInputSourceList::canUseTouch() const");
    REQUIRE (at >= 0);

    const auto body = source.substring (at, source.indexOf (at, "}") + 1);
    CHECK (body.contains ("patches/JUCE-local/0001-macos-touch-sources.patch"));
    CHECK (body.contains ("return true;"));
    CHECK_FALSE (body.contains ("return false;"));

   #if JUCE_MAC
    /*  AND JUCE MAKES ONE: a finger handed to a window's peer at index 1 is a
        touch source of its own. The source is made before anything is hit,
        so no window needs to be under the point. */
    juce::Component window;
    window.setSize (8, 8);
    window.addToDesktop (0);
    auto* peer = window.getPeer();
    REQUIRE (peer != nullptr);

    const auto down = juce::ModifierKeys().withFlags (juce::ModifierKeys::leftButtonModifier);
    peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::touch, { 2.0f, 2.0f }, down,
                            juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                            juce::Time::currentTimeMillis(), {}, 1);

    auto made = false;

    for (const auto& each : juce::Desktop::getInstance().getMouseSources())
        made = made || (each.isTouch() && each.getIndex() == 1);

    CHECK_MESSAGE (made, "JUCE made no touch source for a finger: is patches/JUCE-local on?");

    peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::touch, { 2.0f, 2.0f }, {}, 0.0f,
                            juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis(), {}, 1);
    window.removeFromDesktop();
   #endif
}

//==============================================================================
TEST_CASE ("toolchain: the WFG_RT_CHECKS switch is threaded through")
{
    /*  devplan:336 makes RT-safety instrumentation a permanent build
        configuration. WFG_RT_CHECKS turns on the allocator hook and the
        real-time scopes (rt/RtCheck.h), and the §4.2 checks lean on them, so
        this case keeps the switch from rotting: it asserts that when the
        option is ON the define actually reaches a compiled target.

        KNOWN LIMIT, recorded rather than papered over. This translation unit
        cannot distinguish "the option was turned OFF deliberately" from "the
        option is ON and the define failed to arrive" — both look like
        #ifndef WFG_RT_CHECKS from in here, because there is no second define
        carrying the option's state. The #else branch therefore reports rather
        than fails, and the guarantee we actually have is that every CI preset
        leaves the option at its ON default. Closing the gap properly means
        adding a WFG_RT_CHECKS_REQUESTED define in cmake/WfgOptions.cmake, which
        is AUTHOR-A's file and outside this pass's contract.
    */
   #ifdef WFG_RT_CHECKS
    CHECK (WFG_RT_CHECKS == 1);
   #else
    MESSAGE ("WFG_RT_CHECKS is not defined - expected only in a build configured with -DWFG_RT_CHECKS=OFF");
   #endif
}

//==============================================================================
#if JUCE_WINDOWS && JUCE_64BIT
namespace
{
    /*  Milliseconds each new thread of this process is held as it starts, while
        Windows holds the loader lock for it: a machine too busy to start a thread
        quickly, made on purpose. Nought but for the case below. */
    std::atomic<int> threadStartHeldMs { 0 };

    void __stdcall holdThreadStart (void*, unsigned long reason, void*)
    {
        constexpr unsigned long threadAttach = 2;   // DLL_THREAD_ATTACH

        if (const auto held = threadStartHeldMs.load(); reason == threadAttach && held > 0)
            juce::Thread::sleep (held);
    }
}

#pragma comment (linker, "/INCLUDE:_tls_used")
#pragma comment (linker, "/INCLUDE:wfgHoldThreadStart")
#pragma section (".CRT$XLW", long, read)
extern "C" __declspec (allocate (".CRT$XLW")) void (__stdcall* const wfgHoldThreadStart) (void*, unsigned long, void*);
extern "C" __declspec (allocate (".CRT$XLW")) void (__stdcall* const wfgHoldThreadStart) (void*, unsigned long, void*) = holdThreadStart;

TEST_CASE ("toolchain: a thread pool that goes while its threads are still starting leaves the process able to start another (§196)")
{
    /*  patches/JUCE-local/0003 (namespace draft §196, BXM). JUCE gives a pool's
        thread half a second to end, then kills it. A thread killed as it starts
        holds the loader lock, and after that no thread of the process starts. */
    threadStartHeldMs = 700;

    /*  One thread, so that the one killed is the one holding the lock. Of two,
        the first may only be waiting for it, and nothing would be seen. */
    {
        juce::ThreadPool pool { juce::ThreadPoolOptions{}.withNumberOfThreads (1) };
    }

    threadStartHeldMs = 0;

    /*  Held by both, and the thread let go of: where the fault is back it never
        starts, and joining it would stand here for ever. */
    const auto ran = std::make_shared<std::atomic<bool>> (false);
    std::thread ([ran] { ran->store (true); }).detach();

    for (auto waited = 0; waited < 5000 && ! ran->load(); waited += 10)
        juce::Thread::sleep (10);

    REQUIRE_MESSAGE (ran->load(), "no thread starts any more: is patches/JUCE-local/0003 on?");
}
#endif

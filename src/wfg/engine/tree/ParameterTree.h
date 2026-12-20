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

#pragma once

/*
    The `/godot` namespace, built from the parameter table and published once
    per tick.

    IT IS A PROJECTION. Nothing here owns a value. A node under `/godot/cue`
    reads an attribute of show.xml, a node under `/godot/engine` reads a counter
    the tick thread keeps, and a node under `/godot/cmd` describes a command the
    registry already holds. Writing to one is the `node.set` command, which goes
    through the document's single write path like every other mutation.

    OBJECTS ARE ADDRESSED BY IDENTITY, never by position: a cue lives at
    `/godot/cue/<id>` whatever list contains it and wherever it sits in the
    order. So a client's subscription survives a reorder, and the address an
    operator reads off the screen is the address a Choufleur pointer resolves
    (PRD §3.23). Order is a separate read-only node on the container.

    DERIVED VALUES ARE COMPUTED HERE, not stored. A cue's `kind`, `parent`,
    `index` and a container's `order` are `persist=none` in the table: the
    structure already says them, so storing them would be a second copy that
    eventually disagrees with the first. The document drops those rows
    entirely; this is what puts them back on the wire.

    WHAT IS REBUILT AND WHEN. The document side is the big one and changes only
    when someone edits the show, so it is built once, shared between snapshots
    by pointer, and thrown away when markStale() says the show moved. The
    engine's own counters are a dozen nodes that change every tick and are
    rebuilt every tick. Phase 1 rebuilds the document side on ANY applied
    mutation rather than working out which subtree was affected - the fixtures
    are small, and the property that has to be right now is that a published
    snapshot never changes afterwards, not that publishing is cheap. When there
    is a show big enough to measure, measure it.
*/

#include <wfg/engine/command/CommandRegistry.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/cue/ListState.h>
#include <wfg/engine/cue/SamplerLayout.h>
#include <wfg/engine/cue/SlotAnalysis.h>
#include <wfg/engine/pair/LinkReading.h>
#include <wfg/engine/pair/PairSettings.h>
#include <wfg/engine/plugin/Catalogue.h>
#include <wfg/engine/plugin/KnownList.h>
#include <wfg/engine/plugin/ScanTable.h>
#include <wfg/engine/plugin/PluginScan.h>
#include <wfg/engine/plugin/PluginTable.h>
#include <wfg/engine/timecode/CodeMap.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/MountSender.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

/*  Named and not included: the tree reads a MediaInfo only through a pointer
    here, and the .cpp is where it is dereferenced. */
namespace wfg::audio { class MediaInfo; }

namespace wfg::midi { class PortTable; }

namespace wfg::surface { class SurfaceTable; }
namespace wfg::tree { class PresetTable; }

namespace wfg::cue { class CurveTable; class DcaTable; class LaneTable; class LiveEdits; class TakeTable; class TextFields; }

namespace wfg::video { class VideoHost; class Converter; }
namespace wfg::video::ffmpeg { class Installer; }
namespace wfg::net { class SscV2Table; }
namespace wfg::serial { class SerialTable; class HeardLines; }

namespace wfg::tree
{
    /*  The engine's own numbers, handed to the tree each tick because the tree
        has no way to ask for them: Engine.h is deliberately vendor-free and
        knows nothing about a parameter tree, and the clock lives on a thread of
        its own. Whoever wires the three together fills this in. */
    struct EngineState
    {
        std::string product = "Go.dot";
        std::string version;

        std::int64_t tick = 0;
        int sampleRate = 0;
        int blockSize = 0;
        int samplesPerTick = 0;
        std::int64_t lateness = 0;
        std::int64_t latenessMax = 0;

        /*  WHAT KEEPS THE SOUND AND THE CLOCK STEADY, measured (2026-10-06):
            whether the tick thread got real-time priority, the interface's
            gaps between calls for sound and the longest Go.dot took to answer
            one (both in samples), and the engine log's lines not yet on disk. */
        bool tickRealtime = false;
        /** And how it got it (app/RealtimeRights.h): pending, none, system, rtkit. */
        std::string realtimeBy = "pending";
        std::int64_t audioGaps = 0, audioGapMax = 0, audioCallbackMax = 0;
        std::int64_t logPending = 0;

        /*  WHAT THE SYSTEM SAYS HOLDS THIS COMPUTER BACK (namespace draft
            §108): something caps the processor - the Mac's Low Power Mode,
            Windows' Battery saver, its slider at Best power efficiency, the
            Power saver plan, a processor limited below its full speed - and
            `lowPowerBy` names which (app/MachinePower.h's words); the Mac's
            thermal state - nominal, fair, serious, critical - says it has
            been slowed for heat from `serious`; and Windows says whether it
            runs on its battery; Linux says all three. Unhindered where it
            cannot be asked. */
        bool lowPowerMode = false;
        std::string lowPowerBy = "none";
        bool onBattery = false;
        std::string thermal = "nominal";

        /** The SpaceMouse reader's word and the puck's name (O.11). */
        std::string spaceMouse = "off";
        std::string spaceMouseName;

        /*  THE STREAM DECKS (namespace draft §95): those plugged in, a line
            each - model and serial - and whether Elgato's app holds them. */
        std::string streamDecks {};
        bool streamDeckApp = false;

        /*  WHAT A PROCESS CUE'S PATCH IS EDITED IN (namespace draft §51, ACN):
            plugdata, Pd, or empty; and Pd's download, as ffmpegInstall is said. */
        std::string patchEditor;
        std::string patchEditorInstall;

        /*  AN AGENT ON THE SHOW (namespace draft §159): whether the MCP server
            listens - `off`, `listening 127.0.0.1:7410`, or `port 7410 is
            taken` - and whether an agent may run the show. */
        std::string agent { "off" };
        bool agentRun = false;

        /*  THE ANALYSIS CACHE'S LAST SWEEP (namespace draft §52), as
            `MediaAnalyser::sweepText` writes it; empty before any. */
        std::string mediaCacheSweep;

        /*  THE FONTS THE SHOW CARRIES (namespace draft §62), as
            `ShowFonts::listing` writes them, and what the last of the fonts.*
            commands did, as `FontShelf::jobText` says it. */
        std::string fonts;
        std::string fontsJob;

        /*  The renders of the open edits (namespace draft §55), one a line:
            cue, state, percent, problem. A readout, never stored. */
        std::string editRender;

        /*  THE SERIAL PORTS THIS MACHINE HAS (namespace draft §51, ACR), a
            path, a tab and a few words a line; looked for by serve. */
        std::string serialPorts;

        /*  And how many times they were looked for - every five seconds and at
            once on `serial.rescan` (namespace draft §64). */
        int serialScans = 0;

        /** `dummy` in Phase 1, `hosted` or `device` from Phase 2. */
        std::string clock = "dummy";

        /*  WHETHER THIS MACHINE SENDS TO DEVICES (namespace draft §58, RD.1):
            `pair/sending`, false while its hold is on (`pair::Hold`). The
            machine's, so here and never in the show; true wherever nothing
            holds - a replay, a rig, a serve not told to. */
        bool pairSending = true;

        /*  AND WHICH MACHINE THIS IS (RD.4): `pair/role`, `pair/peers` and
            `pair/timeout`, the settings in force - `pairing.xml` with this
            run's command-line overrides on top - as serve copies them from
            its `pair::Pairing` on the tick they changed. Unpaired wherever
            nobody set them: a replay, a rig, a serve with no file. */
        pair::PairSettings pairSettings;

        /*  AND WHAT THE LINK SAYS ABOUT ITSELF (RD.5): `pair/linked`,
            `pair/peer`, `pair/roundTrip`, `pair/received` and `pair/gaps`, as
            serve reads them off its stream on a main and off its receiver on a
            backup, every tick. Unlinked wherever there is no link. */
        pair::LinkReading pairLink;

        /*  AND WHAT FOLLOWING SAYS (RD.6): `pair/state`, `pair/delay`,
            `pair/late`, `pair/differs`, `pair/relayed` and `pair/dropped`, as
            serve reads them off its follower and its gate every tick - and
            RD.7's `pair/alarm` and `pair/unconfirmed`. Alone, and nought,
            wherever nothing follows or leads. */
        pair::FollowReading pairFollow;

        //======================================================================
        /*  What the audio actually is right now, as against what the document
            decided (PRD §4.10). `/godot/audio/tracks` and every bus node under
            `/godot/bus` are the document's; these three are the machine's, and
            they read
            their table defaults - no device, no outputs, stopped - until
            something opens one. Saying "stopped" with nothing open is the
            truthful answer rather than a placeholder. */
        std::string audioDevice;
        int audioOutputs = 0;
        int audioSlots = 0;     ///< ranges one cue can play, fixed when the graph was built (namespace draft 81)
        int audioVoiceChannels = 0; ///< channels one voice carries, fixed when the graph was built (namespace draft 156)
        std::string audioStatus = "stopped";
        std::string audioSettingsStatus = "ready", audioSettingsError;
        std::string audioAvailableBufferSizes;
        audio::OutputTestSettings audioTest;
        int audioSampleRate = 0, audioBufferSize = 0, hardwareInputs = 0, hardwareOutputs = 0;
        int audioSettingsRevision = 0;

        /*  The last time the show followed the interface onto another clock
            (PRD §6.2, 2026-09-28): the sentence, and the tick it happened at. */
        std::string audioRateMoved;
        std::int64_t audioRateMovedTick = 0;

        /*  THE INPUTS' SIDE (Phase 9b, namespace draft §18.2). How many logical
            inputs the open interface hands the graph, the interface's own two
            delays as its driver reported them, and the loudest sample on each
            logical input over the last tick in decibels - the soundcheck's
            meter, published per named input. Machine facts, so runtime: they
            read nought, nought, nought and nothing until something opens one. */
        int logicalInputs = 0;
        int inputLatency = 0, outputLatency = 0;
        std::vector<double> inputMetersDb;

        /*  EACH SOUND TRIGGER'S METER (namespace draft §168, BRJ): the trigger,
            and its detector's loudest over the last tick in decibels - only
            those that hold a detector; every other sound trigger reads -120.
            The Runner's `soundMetersDb`, copied once a tick. */
        std::vector<std::pair<std::string, double>> soundMetersDb;

        std::uint64_t errorCount = 0;
        std::string lastError;

        /*  The lipogram, as a number a client can read (PRD §4.2). Violations
            is Go.dot's own code allocating on the audio thread and must be
            zero; the foreign count is Tracktion's, published beside it rather
            than folded in, because our rule cannot honestly cover code we did
            not write. Both read zero in a build with the checks compiled out -
            which is why `wfg_tests` asks whether anybody was looking before it
            believes a zero. */
        /*  How many ticks pass between a GO being applied and the sound
            starting. Not a preference: the smallest delay that guarantees a
            launch is never placed in the past, which would make the cue late
            AND put a hole in it. */
        int launchLatencyTicks = 0;

        /*  WHERE THIS ENGINE'S SAMPLE NOUGHT SITS ON THE STEADY CLOCK, in
            nanoseconds (`engine/sampleZeroAt`; namespace draft §58, RD.9): read
            off the line through the audio side's own block stamps. A
            diagnostic; nought until the line has three stamps. */
        std::int64_t sampleZeroAt = 0;

        std::uint64_t rtViolations = 0;
        std::uint64_t rtForeignAllocations = 0;

        //======================================================================
        // Which bundle is open. Runtime, not document: PRD §4.10.
        std::string documentPath;
        std::string documentName;
        bool documentDirty = false;

        /*  THE UNDO HISTORY, READ IN THE AFTER-TICK like every other readout
            here, and never subscribed to.

            juce::UndoManager is a ChangeBroadcaster whose every mutation sends a
            change message, inert only while nobody has added a listener. A
            desktop client attaching one to grey out its Undo menu item would put
            a post to the message manager on the tick thread once per applied
            edit - so these four are read, not pushed, and namespace draft §14.9
            makes that a rule rather than an accident. */
        bool documentCanUndo = false;
        bool documentCanRedo = false;
        std::string documentUndoName;
        std::string documentRedoName;

        /*  THE WHOLE STACK, as names (2026-09-19): what Undo would unmake
            newest first, and what Redo would put back nearest first, each
            space-separated - a transaction is named after its command, and
            no command has a space in it. Read from the manager in the
            after-tick like the four above, for the same reason. */
        std::string documentUndoHistory;
        std::string documentRedoHistory;

        /*  THE AGENT'S STEPS (namespace draft §159): `number:command`, with
            `:undone` after one taken back, newest first, space-separated. */
        std::string documentAgentSteps;

        /*  THE LAST THING `document.copy` COPIED, as the fragment text a paste
            takes. A client puts it on the operating system's clipboard when it
            changes, which is how two windows that are two processes hand cues
            to each other; the page pastes it straight back. Empty until a
            copy. */
        std::string documentClipboard;

        /** And the last PART `cue.copyPart` copied (namespace draft §38). */
        std::string documentPartClipboard;

        /*  HOW MANY TIMES THE SHOW HALF HAS CHANGED since the bundle was
            opened - `ShowDocument::showRevision()`, copied here each tick so
            the tree publishes it beside the dot that is derived from the same
            counter. A GO, a standby move, a focus change and every run leave
            it alone; an edit, an undo, a revert and a recovery move it. Its
            first reader is the desktop client's cue list, which rebuilds its
            rows when this moves and not otherwise: the document half of a
            snapshot is rebuilt whenever ANY command applies (`markStale`), so
            a chain of runs would otherwise have a 500-row model rebuilt
            several times a second for a show nobody edited. Never zero once
            published - the counter starts at 1 - so a client can keep 0 for
            "no picture built yet". */
        std::uint64_t documentRevision = 0;

        /*  WHETHER A PREVIOUS SESSION LEFT WORK BEHIND: a `recovery/show.xml`,
            or failing that a `recovery.previous.N/`, found when this bundle was
            opened, and neither adopted nor discarded since (namespace draft
            §14.10).

            It is a record carried on the session and never a look at the disk,
            and the reason is this session's own autosave: `recovery/` appears
            two seconds after the first edit of any show, so a node that asked
            the filesystem would offer every unsaved show back to the operator
            who was in the middle of writing it.

            Read here from `doc::DocumentSession` for the same reason the dot
            beside it is read here - before the publish, or a client draws the
            offer one tick after the engine printed it. */
        bool documentRecovery = false;

        /*  WHAT THE WRITER THREAD LAST FAILED TO DO, in the writer's own
            sentence, and empty when nothing is outstanding (PR 5.5, second
            half). Not `lastError`, which quotes a rejected record: a write
            that fails on the writer belongs to a command that was applied.
            `doc::DocumentSession::writeError` says when it goes out. */
        std::string documentWriteError;

        /*  HOW MANY DATAGRAMS THE SENDER GATE HAS DROPPED since the show
            opened, and nought when strict senders is off - which is not the
            same as nought when it is on, and is why this is published rather
            than inferred. A surface that has gone quiet is the case it is for:
            a number that climbs as somebody presses a button says the message
            is arriving and being refused. Counted on the socket thread and
            read here once a tick, like everything else in this struct. */
        std::uint64_t refusedDatagrams = 0;

        /*  WHAT GO.DOT'S OWN MQTT BROKER IS DOING (namespace draft §67, AND;
            MQ.5): `network/brokerState`, `brokerProblem` and `brokerClients`,
            copied here from the broker once a tick as the count above is. */
        /*  THE BINDING LISTENING FOR LEARN (namespace draft §74, ARD):
            `engine/bindingLearn`, empty when none is, copied from the binding
            bridge once a tick. */
        std::string bindingLearn;

        std::string brokerState = "off";
        std::string brokerProblem;
        std::uint64_t brokerClients = 0;

        /*  WHO IS CONNECTED AS A REMOTE (namespace draft §68, ANT):
            `network/remotes`, one a line, copied from the OSCQuery server's
            connections once a tick as the broker's rows are. */
        std::string remotes;

        /*  YOUR PRESETS (namespace draft §76): `network/presetsFolder`, where
            they are read from and saved to; `presetsProblem`, the last save's
            or reading's sentence when it failed; `presetsSaved`, the last one
            saved, `<slug>@<version>`. Copied from the scanner when it moved. */
        std::string presetsFolder;
        std::string presetsProblem;
        std::string presetsSaved;

        /*  WHAT THE NETWORK ANSWERED (namespace draft §76, ARW): `network/found`,
            a line an OSCQuery server; `discovery`, how Go.dot is asking;
            `discoveryProblem`, why it is not asking as it should. */
        std::string found;
        std::string discovery = "off";
        std::string discoveryProblem;

        /*  HOW LATE THE SHOW'S TIMECODE HAS BEEN (namespace draft §59.3):
            `sync/mtcLate` and `sync/mtcWorst` as the MIDI sender's MTC lane
            counts them, `sync/ltcLate` as the audio side's LTC generator does.
            The machine's, so here; nought wherever nothing has sent a code. */
        std::uint32_t mtcLate = 0;
        double mtcWorstMs = 0.0;
        std::uint32_t ltcLate = 0;

        /*  WHAT THE INCOMING CODES ARE DOING (namespace draft §60, TG.5):
            `sync/ltcIn{State,Code,Rate,Speed}` and the MTC four, from the
            Runner's maps, which serve copies here each tick for a source the
            show names - and leaves at rest, `none`, for one it does not, so a
            show with no code in publishes what it always did. */
        timecode::CodeReadout ltcIn;
        timecode::CodeReadout mtcIn;
    };

    /*  WHAT THE LAST SORT OF ONE HALF OF THE TREE CAME TO (2026-10-11, §31.5):
        the question - the addresses it was handed, in the order it was handed
        them, what the other half owned and whether the root was wanted - and
        the answer, the order it put them in and the containers it added.
        ParameterTree's own, kept from one publish to the next; read by
        `sortWithContainers` in ParameterTree.cpp. */
    struct TreeSortMemo
    {
        bool valid = false;
        bool root = false;
        std::vector<std::string> made;
        std::vector<std::string> elsewhere;
        std::vector<std::size_t> order;
        std::vector<std::string> containers;
    };

    /*  THE ROWS OF THE SHOW'S OSC MESSAGES AND CURVES (namespace draft §88, AUV),
        kept apart from the rest of the show's half and made again only where an
        edit touched them.

        The author's question, asked of the show's half being rebuilt on every
        tick that applied a command: "Is it possible to rebuild partly? Skip
        large ones for stopped rebuilds? And only allow small items to rebuild
        instantly the part where it sits?" What makes a show large is an OSC
        cue's further messages - a spatial processor's snapshot of seventy
        inputs is 5,300 of them, six rows each - and a message's rows depend on
        nothing but its own node, its cue's identifier and its place among the
        cue's messages. So they are kept here, message by message: an edit of a
        message's value makes that message's rows again, a message added or taken
        away makes again the cue it sits in (its places may move), and a GO, a
        stop or a run ending makes nothing. The half is put together again only
        when one of them moved, and a snapshot shares it by pointer otherwise.

        WHAT MOVED IS HEARD, NOT ASKED: this listens to the show's root as the
        document does, and keeps the cues and the messages a change touched until
        the next `refresh`. A show taken over (`adopt`) is a new root, noticed at
        the next refresh, and everything is made again from it. Tick thread, as
        every edit of the document is. */
    class MessageRows final : private juce::ValueTree::Listener
    {
    public:
        explicit MessageRows (const doc::ShowDocument& documentToWatch);
        ~MessageRows() override;

        MessageRows (const MessageRows&) = delete;
        MessageRows& operator= (const MessageRows&) = delete;

        /*  Brought up to date with the show, before the show's half is walked.
            True when anything in the half moved. */
        bool refresh();

        /** The rows, sorted with their containers, as `refresh` last made them. */
        std::shared_ptr<const std::vector<Node>> half() const noexcept { return built; }

        /*  A cue's `messages` and `curves` rows as the cue's own walk would have
            made them: its further messages' identifiers in their order, and the
            curves on its own message. Empty for a cue that holds none. */
        const std::string& messagesOf (const std::string& cueId) const;
        const std::string& curvesOf (const std::string& cueId) const;

        /*  Counts, for the tests that hold this to making only what moved: how
            many messages' (or a cue's own curve's) rows have been made, and how
            many times the half has been put together. */
        std::size_t rowsMade() const noexcept { return made; }
        std::size_t halvesBuilt() const noexcept { return builds; }

    private:
        void valueTreePropertyChanged (juce::ValueTree& node, const juce::Identifier& property) override;
        void valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child) override;
        void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int) override;
        void valueTreeChildOrderChanged (juce::ValueTree& parent, int, int) override;
        void valueTreeRedirected (juce::ValueTree&) override { everything = true; }

        /*  Every OSC cue at or under `node`, touched; and the cue or the message
            a change at `node` belongs to. */
        void touchCuesUnder (const juce::ValueTree& node);
        void touchChild (const juce::ValueTree& parent, const juce::ValueTree& child);

        void remakeCue (const std::string& cueId);
        bool remakeRows (const std::string& rowId);
        void assemble();

        struct CueEntry
        {
            std::vector<std::string> messages;
            std::vector<std::string> curves;
            std::string messagesText;
            std::string curvesText;
        };

        /*  A message's rows and its curves', or a curve on a cue's own message:
            the cue it sits in, its place among the cue's messages (-1 for a
            curve), and the rows. */
        struct Rows
        {
            std::string cue;
            int index = -1;
            std::vector<Node> nodes;
        };

        const doc::ShowDocument& document;
        juce::ValueTree watched;
        bool everything = true;

        std::set<std::string> touchedCues;
        std::set<std::string> touchedRows;

        std::map<std::string, CueEntry> cues;
        std::map<std::string, Rows> rows;
        std::shared_ptr<const std::vector<Node>> built;
        TreeSortMemo sort;

        std::size_t made = 0;
        std::size_t builds = 0;
    };

    class ParameterTree
    {
    public:
        /*  None of the four references may outlive the tree.

            The mounts are the part of the namespace Go.dot did not write: they
            arrive at their own prefixes rather than under /godot, because
            /godot/mount holds the DECLARATION and /wfs holds the target.

            The runs are the only one read on the RUNTIME side. Mounts and the
            document are rebuilt when the show changes; a run changes several
            times a second while nothing about the show does, so publishing it
            from the cached half would have frozen every run at whatever it read
            the last time somebody edited a cue. */
        ParameterTree (const doc::ShowDocument& documentToProject,
                       const CommandRegistry& commandsToDescribe,
                       const MountTable& mountsToPublish,
                       const cue::RunTable& runsToPublish);

        /*  Tick thread only. Rebuilds the document side if it has been marked
            stale, then publishes an immutable snapshot and returns it. */
        std::shared_ptr<const TreeSnapshot> publish (std::int64_t tick, const EngineState& state);

        /*  The sender whose counts `mount/<id>/sent` publishes, if there is
            one. Absent - `wfg tree`, a replay, any test - every mount reads
            zero, which is the truth: nothing was sent because there was
            nowhere to send it. */
        void setSender (const MountSender* senderToRead) noexcept { sender = senderToRead; }

        /*  What each declared MIDI port turned out to be plugged into, and
            what this machine has to plug one into. The same shape as the
            sender above and absent for the same kind of reason: a replay or a
            tree dump has opened no device, so every port reads unbound, which
            is the truth rather than a placeholder. */
        void setMidiPorts (const midi::PortTable* portsToRead) noexcept { ports = portsToRead; }

        /*  What each declared control surface turned out to be - talked to or
            not, and why - for `/godot/surface/<id>/connected`, `problem` and
            `serial`. The port table's shape and its reason: a replay or a tree
            dump drives no surface, so every hardware surface reads not
            connected, which is the truth. A virtual one reads connected
            whatever this says, being the client's own panel. */
        void setSurfaces (const surface::SurfaceTable* surfacesToRead) noexcept
        {
            surfaces = surfacesToRead;
        }

        /*  THE EQ AND SENDS A LOCKED SHOW IS RIDING (cue/LiveEdits.h,
            2026-09-25): published at the addresses the saved values are, in
            their place, with `media/live`, `send/live` and `document/live`
            saying what rides. Its revision rebuilds the document half. */
        void setLiveEdits (const cue::LiveEdits* layer) noexcept
        {
            liveEdits = layer;
        }

        /*  What each DCA is trimming by tonight, for `/godot/dca/<id>/trim`.
            Absent - a tree dump, a test that declares no DCAs - every trim
            reads nought, its resting value, which is also the truth. */
        void setDcas (const cue::DcaTable* dcasToRead) noexcept { dcas = dcasToRead; }

        /*  What each sampling channel's take is doing (Phase 9c), for the
            take's rows under /godot/slot/<id>. Absent - a tree dump - every
            take reads empty, which is the truth of a show nobody is playing. */
        void setTakes (const cue::TakeTable* takesToRead) noexcept { takes = takesToRead; }

        /*  A lane being recorded from a fader (namespace draft §20.9), for
            `/godot/surface/lane…` and the taken strip's target. Absent - a tree
            dump - no lane is armed, which is the truth. */
        void setLanes (const cue::LaneTable* lanesToRead) noexcept { lanes = lanesToRead; }

        /*  The OSC curves armed for recording (namespace draft 45, O.9), read
            for `/godot/curves/` and each armed curve's `ride`. */
        void setCurves (const cue::CurveTable* curvesToRead) noexcept { curveTable = curvesToRead; }

        /*  A text cue's fields (namespace draft 61, AKM), for `/godot/text/<name>`:
            every blank the show's words hold and every name written, with its
            value tonight. Absent - a tree dump - the blanks are there, empty. */
        void setTextFields (const cue::TextFields* fieldsToRead) noexcept { textFields = fieldsToRead; }

        /*  What each device's LISTEN is doing (O.10), for `mount/listen`: the
            listener's word, asked every publish since it moves with no command.
            Unset, every device is `off`. */
        void setListenStatus (std::function<std::string (const std::string&)> statusOf)
        {
            listenStatusOf = std::move (statusOf);
        }

        /*  WHAT THE RENDERER FOUND (Phase 8a): the displays, whether each video
            output is bound, how its frames are going. Absent - a replay, a tree
            dump - and the outputs read unbound, the renderer stopped. */
        void setVideo (const video::VideoHost* hostToRead) noexcept { videoHost = hostToRead; }

        /*  The movies being converted to HAP (namespace draft 37.6, F.3), for
            the Video readouts; none in every verb but serve. */
        void setConverter (const video::Converter* converterToRead) noexcept { converter = converterToRead; }

        /*  FFmpeg being downloaded on first use (namespace draft 37.5, WN). */
        void setInstaller (const video::ffmpeg::Installer* installerToRead) noexcept { installer = installerToRead; }

        /*  THE SERIAL PORTS (namespace draft §51, PC.10): how each is tonight -
            open, retrying and why - from the table serve opens them with, and
            the last line each said, from what `serial.heard` noted. Either may
            be absent: a replay has the lines and no ports, a tree dump neither. */
        void setSerial (const serial::SerialTable* table, const serial::HeardLines* heard) noexcept
        {
            serialTable = table;
            serialHeard = heard;
        }

        /*  THE CONNECTIONS TO DEVICES (namespace draft §57, AFJ; DP.6): the
            table serve opens a TCP link on for each device whose transport
            is tcp, keyed by the device, for `mount/link` and
            `mount/linkProblem`. Absent - a replay, a tree dump - every
            device's link reads off. */
        void setLinks (const serial::SerialTable* table) noexcept { links = table; }

        /*  AND THE LINKS TO MQTT BROKERS (namespace draft §67, ANE): the
            table serve opens one on for each device whose transport is
            mqtt, for the same two rows. */
        void setMqttLinks (const serial::SerialTable* table) noexcept { mqttLinks = table; }

        /*  AND A DEVICE'S OWN DATAGRAM SOCKET (namespace draft §124, BES):
            the table serve opens one on for each device on the ssc wire. */
        void setDatagramLinks (const serial::SerialTable* table) noexcept { datagramLinks = table; }

        /*  AND THE BASE STATIONS OVER HTTPS (namespace draft §124, BET): the
            link rows and the certificate each last presented. */
        void setSscV2 (const net::SscV2Table* table) noexcept { sscV2 = table; }

        /*  THE DEVICE PRESETS installed beside the binary (namespace draft
            §57, AFN): what the Network tab's ADD menu offers, published
            under /godot/preset/<slug>. Absent in a replay and a tree dump,
            which offer none and make no device. */
        void setPresets (const PresetTable* table) noexcept
        {
            presets = table;
            stale = true;   // the rows live in the show half since DP.11
        }

        /*  What each plugin of the show's set turned out to be tonight - up,
            missing, failed, late by how much, how many parameters - for the
            four `none` rows under /godot/plugin/<id>. The surface table's
            shape and its reason: a replay or a tree dump loads no plugin, so
            every entry reads unloaded, which is the truth. */
        void setPlugins (const plugin::PluginTable* tableToRead) noexcept { pluginTable = tableToRead; }

        /*  What is known of each plugin's parameters without an instance (§17.7):
            the machine's catalogue cache, for the `param/<n>` nodes under every
            entry of the set and for `paramCount` when the child has not
            answered. Whoever loads a catalogue marks the tree stale. */
        void setCatalogues (const plugin::CatalogueStore* storeToRead) noexcept { catalogues = storeToRead; }

        /*  What this machine's last scan found, for `/godot/plugin/known/<n>`,
            so a client can offer them. Absent - a tree dump, a replay - nothing
            is listed, which is the truth. Its revision is compared at every
            publish, as the plugin table's is: a scan finishing on the
            message thread refills it (2026-09-26). */
        void setKnownList (const plugin::KnownList* listToRead) noexcept { knownList = listToRead; }

        /*  Where the app's plugin scan is, for `/godot/plugin/scan/...` on
            the runtime half - read at every publish, since it moves while a
            scan runs and nothing in the show changes. Absent, a scan that
            never ran reads idle. */
        void setScans (const plugin::ScanTable* tableToRead) noexcept { scans = tableToRead; }

        /*  How long each media file is, read once when the show was opened, for
            `/godot/cue/<id>/duration`. Keyed by the `file` the document names.

            The same shape as the sender above, and absent for the same kind of
            reason: a caller that never read any media - a replay, a test, a
            tree dump of a bundle with no media folder - leaves every duration
            at nought, which is what nought means anyway (`audio/MediaInfo.h`).

            Held by pointer and not owned; the map must outlive the tree. Marks
            the document half stale, because that is the half a cue lives in. */
        /*  THE LENGTHS ARE ASKED FOR EACH PUBLISH and not held by address
            (2026-09-22). They used to be frozen at open, so an address was
            safe and a file imported since read a length of nought for the rest
            of the session; now one is LEARNED when the analyser reads it, the
            map is swapped, and a holder of the old address would go on
            publishing the old answer. `publish` takes the pointer for the
            length of a pass and lets it go.

            Kept as a setter so a test can hand in a map of its own without a
            `MediaInfo` at all. */
        void setMediaDurations (const std::map<std::string, double>* durationsToPublish) noexcept
        {
            fixedDurations = durationsToPublish;
            stale = true;
        }

        /*  WHAT THE ANALYSER HAS LEARNT ABOUT EACH FILE, for
            `/godot/cue/<id>/hash` and `/godot/run/<id>/timbre` (namespace draft
            §14.5): the late half of `audio::MediaInfo`, the hash and the
            pyramid, read through ONE `snapshot()` per publish - a pointer copy
            under that object's own short lock, however many runs are playing.

            BESIDE `setMediaDurations` AND NOT INSTEAD OF IT: the slot analysis
            reads the durations by ADDRESS, so they stay a pointer of their own
            into the frozen half (`audio/MediaInfo.h`). Absent - a tree built
            without this, as a test builds one - every hash and every timbre
            reads empty, the answer §3.30 gives for a clip whose colours have
            not arrived. (`wfg replay` builds no tree at all: its runner is
            handed the lengths its log recorded, and nothing it does is
            published.)

            MARKS NOTHING STALE, and that is the difference from the durations
            above. Both nodes this feeds are published by the runtime half,
            which is built on every publish, because a hash and a pyramid
            arrive from the analyser's thread while nothing about the show
            moves - a cached half would have frozen them empty.

            Held by pointer and not owned; the MediaInfo must outlive the
            tree's last publish. */
        void setMediaInfo (const audio::MediaInfo* mediaToRead) noexcept { mediaInfo = mediaToRead; }

        /*  WHERE EACH LIST IS BEING POINTED, for `list/aim`, `list/solve` and
            `list/statePosition`.

            Held by pointer and not owned, like the sender and the durations,
            and absent for the same kind of reason: `wfg tree` and a replay
            point at nothing, so every list reads an empty aim - which is the
            truth about a session in which nobody has asked what the show would
            be, not a placeholder standing in for one. */
        void setListState (const cue::ListState* stateToPublish) noexcept
        {
            lists = stateToPublish;
        }

        /** The show changed; rebuild before the next publish. */
        /*  The SHOW moved. The mounted half is not touched by this: it has a
            cache of its own, invalidated by the mount table's own revision
            counter, because M9 measured it at twenty-nine times the cost of
            everything else and a cue rename must not pay it. */
        void markStale() noexcept { stale = true; }

        /** How many times the mounted half has been rebuilt. See the member. */
        std::size_t mountRebuilds() const noexcept { return mountRebuildCount; }

        /*  The messages half's counts (namespace draft §88, AUV): rows made,
            and halves put together. See `MessageRows`. */
        std::size_t messageRowsMade() const noexcept { return messageRows.rowsMade(); }
        std::size_t messageHalvesBuilt() const noexcept { return messageRows.halvesBuilt(); }

        /*  How many times the edit-time liveness analysis has been rebuilt.
            The same shape and the same argument as the count above: what the
            cache guarantees is countable and exact - a hundred publishes with
            nothing edited rebuild it no times at all - and a wall clock on a
            shared CI runner is a flaky test. M18 asserts it. */
        std::size_t analysisRebuilds() const noexcept { return analysis.rebuilds(); }


        /*  Any thread. The most recently published snapshot, or an empty one
            before the first publish - never nullptr, so a caller never has to
            check. */
        std::shared_ptr<const TreeSnapshot> snapshot() const;

    private:
        void rebuildDocumentPart();
        void rebuildMountPart();

        const doc::ShowDocument& document;
        const CommandRegistry& commands;
        const MountTable& mounts;
        const MountSender* sender = nullptr;

        /*  The show's OSC messages and curves, a half of their own (namespace
            draft §88, AUV). */
        MessageRows messageRows { document };
        std::shared_ptr<const std::vector<Node>> messagePart;
        const midi::PortTable* ports = nullptr;
        const surface::SurfaceTable* surfaces = nullptr;
        const cue::DcaTable* dcas = nullptr;
        const cue::TakeTable* takes = nullptr;
        const cue::LaneTable* lanes = nullptr;
        const cue::CurveTable* curveTable = nullptr;
        const cue::TextFields* textFields = nullptr;

        /*  THE BLANKS THE SHOW'S WORDS HOLD (61), found once a revision: a walk
            of the document is not a thing to do fifty times a second. */
        std::uint64_t blanksRevision = ~std::uint64_t { 0 };
        std::vector<std::string> blankNames;
        std::function<std::string (const std::string&)> listenStatusOf;
        const video::VideoHost* videoHost = nullptr;
        const video::Converter* converter = nullptr;
        const video::ffmpeg::Installer* installer = nullptr;
        const serial::SerialTable* serialTable = nullptr;
        const serial::HeardLines* serialHeard = nullptr;
        const serial::SerialTable* links = nullptr;
        const serial::SerialTable* mqttLinks = nullptr;
        const serial::SerialTable* datagramLinks = nullptr;
        const net::SscV2Table* sscV2 = nullptr;
        const PresetTable* presets = nullptr;

        /*  THE PRESET ROWS, MADE ONCE PER TABLE (DP.11): two hundred and forty
            leaves built every publish - a dozen rows for each of twenty-four
            presets - cost the Windows Debug build a tick's worth of string
            work fifty times a second, and the first-sound driver saw the tick
            fall a second behind its clock. Made when the table or its revision
            changes, copied in otherwise. */
        mutable std::vector<Node> presetLeaves;
        mutable const PresetTable* presetLeavesOf = nullptr;
        mutable std::uint64_t presetLeavesStamp = 0;

        /*  THE COMMAND NODES, MADE ONCE PER REGISTRY REVISION (§31.5): the
            registry does not move after the engine starts, and its two hundred
            nodes were made again on every applied command. */
        std::vector<Node> commandLeaves;
        std::uint64_t commandLeavesStamp = 0;
        bool commandLeavesMade = false;

        const plugin::PluginTable* pluginTable = nullptr;
        const plugin::CatalogueStore* catalogues = nullptr;
        const plugin::KnownList* knownList = nullptr;
        const plugin::ScanTable* scans = nullptr;
        /*  What a test handed in, when one did. Otherwise the lengths come
            from `mediaInfo` at the top of every publish. */
        const std::map<std::string, double>* fixedDurations = nullptr;

        /*  Held for the length of one publish so the map cannot be swapped out
            from under the walk, and released with the next one. */
        std::shared_ptr<const std::map<std::string, double>> durationsHeld;
        const std::map<std::string, double>* durations = nullptr;
        const audio::MediaInfo* mediaInfo = nullptr;

        /*  Every declared slot, in document order, as the document half last
            saw them. The runtime half publishes `holder` and `pending` against
            this rather than walking the show again: those two change with every
            run and the document half is a cache. */
        std::vector<std::string> declaredSlots;

        /*  The rack channels among them, whose take's playhead the runtime
            half publishes for the same reason (Phase 9c). */
        std::vector<std::string> declaredRackChannels;

        /*  Every cue the show holds, in document order, as the document half
            last saw them - the same shape and the same reason as the slot
            roster above.

            `/godot/cue/<id>/prepare` cannot come from the cached half: how far
            ahead a cue has been got ready changes as the pointer moves and as
            a horizon works, while nothing about the show does, so published
            from there it would freeze at whatever it was when somebody last
            edited a cue. And it cannot be published for SOME cues only, or a
            client polling a cue would watch its node list change shape. So
            every cue gets one, out of the half that is rebuilt every tick. */
        std::vector<std::string> declaredCues;

        /*  Every MEDIA cue, in document order, with the `file` it named when
            the document half last walked it: the roster `/godot/cue/<id>/hash`
            is published against, the `prepare` shape exactly (§14.5).

            The file comes WITH the identifier because the hash is looked up by
            file - the path the document writes, which is the key MediaInfo
            files its records under - and the runtime half has no document to
            read it from. It cannot go stale: an edit to a cue's `file` is an
            edit to the show, and rebuilds this with everything else.

            And only media cues, which is the one way this differs from the
            roster above. A memo has no file to hash, so it has no hash node at
            all, which is `duration`'s rule - and a media cue has one from the
            moment it exists, empty until the analyser answers, so no client
            watches a cue's node list change shape. */
        std::vector<std::pair<std::string, std::string>> declaredMedia;

        /** Every cue list, in document order. See `declaredCues`. */
        std::vector<std::string> declaredLists;

        /*  Every DCA, in document order: the roster `/godot/dca/<id>/trim` is
            published against from the runtime half, because a trim is what a
            fader is doing tonight and the document half is a cache. */
        std::vector<std::string> declaredDcas;

        /*  Every canvas and every video output, in document order (Phase 8a):
            the rosters the renderer's readouts are published against. */
        std::vector<std::string> declaredCanvases;
        std::vector<std::string> declaredVideoOutputs;

        /*  And every video input (namespace draft §44, YB), for what the
            renderer found of it tonight. */
        std::vector<std::string> declaredVideoInputs;
        std::vector<std::string> declaredVideoInserts;

        /*  And every serial port (§51, PC.10), for how it is tonight. */
        std::vector<std::string> declaredSerials;

        /** Every plugin of the set, in document order - the chain's order. */
        std::vector<std::string> declaredPlugins;

        /*  Every named input, in the order the list reads them, with the logical
            inputs it takes (Phase 9b): the roster its meter and its problem are
            published against from the runtime half, because a meter moves fifty
            times a second while nothing about the show does. */
        struct DeclaredInput
        {
            std::string id;
            int firstChannel = 0;
            int width = 1;
        };

        std::vector<DeclaredInput> declaredInputs;

        /*  Every sound trigger, in document order (namespace draft §168): the
            runtime half publishes each one's `meter`, which moves every tick. */
        std::vector<std::string> declaredSoundTriggers;

        /*  Every strip, in document order, with the two decisions its live rows
            are read against - its role, and the DCA a dca strip rides. The
            runtime half publishes what the strip is riding, its word and the
            cue on it against this, because those change with every press and
            every handover while nothing about the show does. */
        struct DeclaredStrip
        {
            std::string id;
            std::string role;
            std::string dca;
            std::string binding;        ///< a binding strip's binding (§162)

            /*  Where it is on its surface, from nought, and whether that
                surface is pads - what a flip reads (namespace draft §34, UN):
                strip k of a fader surface shows lane k, and a pad has none. */
            int index = 0;
            bool pad = false;
        };

        std::vector<DeclaredStrip> declaredStrips;

        /*  THE LANES A FLIP PUTS ON THE FADERS, in strip order (§34, UN): the
            level, then the show's mixes - a reading of the show, so the
            document half's, and read against by the runtime half's strips. */
        std::vector<std::string> declaredLaneKeys;

        /*  And the auxes among them (§177), whose rides live under their slot. */
        std::vector<std::string> declaredAuxLaneKeys;

        bool isDeclaredAuxLane (const std::string& key) const
        {
            return std::find (declaredAuxLaneKeys.begin(), declaredAuxLaneKeys.end(), key) != declaredAuxLaneKeys.end();
        }

        /*  Every surface, in document order: the roster its page rows are
            published against from the runtime half (2026-09-25), because a
            page moves with no command and the document half is a cache. */
        std::vector<std::string> declaredSurfaces;

        /** The devices the show declares, for the runtime half's `listen`. */
        std::vector<std::string> declaredMounts;
        const cue::RunTable& runs;

        /*  Which cues can be holding one slot at once, and every dangling
            reference the show has - both functions of the document at one
            revision, so both out of one cache asked by that revision. */
        cue::SlotAnalysis analysis;

        /*  Which strip each sampler member is played from, and what the list
            put on each strip before it - a function of the document at one
            revision too, cached the same way. */
        cue::SamplerLayout samplerLayout;

        const cue::ListState* lists = nullptr;

        /*  THE LAST SOLVE, AND WHAT IT WAS A SOLVE OF.

            A solve is a walk of a list and it is published at five hertz, so it
            is computed when the question changes rather than fifty times a
            second for an answer nobody moved. The question is the aim and the
            document: the same aim over an edited show is a different answer,
            which is why the revision is half the key. */
        mutable std::map<std::string, std::string> solves;
        mutable std::map<std::string, std::string> solvedFor;

        std::shared_ptr<const std::vector<Node>> documentPart;

        /*  SOMEBODY ELSE'S NAMESPACE, CACHED APART FROM THE SHOW'S.

            M9's answer. With WFS-DIY's own capture mounted - 2487 nodes of a
            megabyte of JSON - one applied mutation cost 3.24 ms in a Release
            build, of which 3.13 ms was re-materialising and re-sorting the
            mounted half. That is 16% of a twenty-millisecond tick spent
            rebuilding a namespace that had not changed, every time a cue was
            renamed; and Phase 3 adds mutation RATE, because a trigger can fire
            forty times a minute.

            So it has a cache of its own, and the thing that invalidates it is
            the mount table's own revision counter rather than a flag anybody
            has to remember to set. */
        std::shared_ptr<const std::vector<Node>> mountPart;
        std::uint64_t mountRevision = 0;

        /*  THE MOUNTED NODES WRITTEN SINCE THE HALF ABOVE WAS BUILT, copied
            from the table (namespace draft 45, ZC), and the value revision they
            were copied at. Read over the half by the snapshot. */
        std::shared_ptr<const std::vector<Node>> mountWritten;
        std::uint64_t mountValueRevision = 0;
        void copyMountWritten();

        /*  THE RADIO MICS AS LAST HEARD (namespace draft §161, BOW), a half of
            their own under /godot/watch, made again only when the mount table's
            watch revision moved: a receiver's meters arrive once a second, the
            tree publishes fifty times. */
        std::shared_ptr<const std::vector<Node>> watchPart;
        std::uint64_t watchRevisionSeen = 0;
        void rebuildWatchPart();

        /*  The plugin table's revision the document half was built from: the
            proxy host writes that table on the message thread, which must not
            mark the tree stale, so the tree asks instead (Phase 9a). */
        std::uint64_t pluginRevision = 0;

        /** The catalogue store's revision the document half was built from. */
        std::uint64_t catalogueRevision = 0;

        const cue::LiveEdits* liveEdits = nullptr;
        std::uint64_t liveRevision = 0;

        /** The known list's revision the document half was built from. */
        std::uint64_t knownRevision = 0;

        /*  How many times the mounted half has actually been rebuilt.

            PUBLISHED SO THE SPLIT CAN BE ASSERTED RATHER THAN TIMED. M9's
            numbers are a wall clock, and a wall-clock threshold on a shared CI
            runner is a flaky test that teaches people to re-run the suite. What
            the split guarantees is countable and exact: a hundred edits to the
            SHOW rebuild the mounted half no times at all. Put back the way it
            was, that count is a hundred. */
        std::size_t mountRebuildCount = 0;
        bool stale = true;

        /*  How many nodes the last runtime half held, and the last show half,
            which the next of each is made room for at once (§31.5). */
        std::size_t runtimeNodesSeen = 0;
        std::size_t documentNodesSeen = 0;

        /*  How the last show half and the last runtime half were sorted: a
            tick or a command that moved no address sorts as they did (§31.5). */
        TreeSortMemo documentSort;
        TreeSortMemo runtimeSort;

        /*  A plain mutex rather than the RtSnapshot spin lock, and the
            difference is which threads are involved. Neither side here is the
            audio thread: the tick thread publishes and the server threads read,
            and both are allowed to block for the few nanoseconds a pointer swap
            takes. When Phase 2 puts a READER on the audio callback, that reader
            gets the spin-lock treatment - the lipogram (PRD §4.2) is about that
            thread, not about this one. */
        mutable std::mutex publishMutex;
        std::shared_ptr<const TreeSnapshot> published;
    };
}

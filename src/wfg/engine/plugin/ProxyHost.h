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

#include <wfg/engine/plugin/Catalogue.h>
#include <wfg/engine/plugin/PluginTable.h>
#include <wfg/engine/plugin/ProxyLane.h>
#include <wfg/engine/plugin/SharedRegion.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

/*
    ONE PLUGIN OF THE SET, ALIVE: the child process that hosts it on every
    voice, the region they share, and the judgement of whether it is answering
    (Phase 9a, §17.6). The message thread's object; nothing here is on the
    audio thread, which sees only the lanes.

    ITS LIFE. start() makes the region file, lays it out, binds every voice's
    lane to its part and launches the child; the entry is `loading`. poll(),
    every ten milliseconds, reads what the child has said - ready, and the
    entry is `loaded` with its latency and parameter count in the table; failed
    with a sentence, and it is `failed` - and watches the lanes: EIGHT
    CONSECUTIVE MISSES ON ANY LANE, OR A DEAD CHILD, MARKS THE ENTRY FAILED
    (plan decision 12) - every lane's call switched off so the proxy stops
    calling, the table told, and one `plugin.failed` handed to whoever asked
    to hear of it. So the cost of a failure is bounded: eight deadlines once,
    and nothing after. Then ONE RESTART ON ITS OWN, two seconds later, with a
    fresh child on the same region, the lanes' shadowed values re-sent and each
    lane given back the whole state it held (CU), silent until it holds it; a
    second failure inside a minute stays failed until restart() is asked for.

    THE REGION OUTLIVES THE CHILD. A relaunch maps nothing anew: the lanes stay
    bound, the audio thread keeps its pointers, and the new child finds the
    same file. stop() is what takes the region away, and it is called before
    the plugins that hold the lanes are destroyed and with the audio stopped.

    NAMES NO JUCE TYPE IN THIS HEADER. The mapping, the child process and the
    clock are JUCE's, behind the Impl.
*/
namespace wfg::plugin
{
    /** How to start the child: which executable, and the words before the
        child's own options. Empty executable means this process's own. */
    struct ProxyLaunch
    {
        std::string executable;
        std::vector<std::string> leadingArgs { "plugin-host" };
    };

    struct ProxySpec
    {
        /** The document's Plugin id: what the table is keyed by. */
        std::string pluginId;

        /*  THE OTHER ENTRIES ONE CHILD SERVES (Phase 9b, decision CL): the
            rack's plugins are hosted one child per distinct plugin and preset,
            a lane for each channel that has one, so a child can stand for
            several of the document's entries. Each is written the same status
            and hears of the same failure. Empty for an entry of the set. */
        std::vector<std::string> alsoIds;

        /*  WHAT A LANE IS CALLED in a sentence - "channel Vox 1" - and what
            failing costs, said the same way: "Vox 1 and Vox 2 are silent until
            it is back". Empty for the set's, which are voices by number and
            "every voice using it is silent until it is back" (CU). */
        std::vector<std::string> laneWords;
        std::string silentWords;

        /** JUCE's identifier, or `godot:test-gain`. */
        std::string identifier;
        std::string name;

        /** A preset file, or empty for the plugin's own defaults. */
        std::string presetPath;

        /*  The plugin's description as the scan recorded it, as XML, for the
            child to instantiate from (PR 9a.7). Empty for the test child;
            empty for anything else means this machine's scan does not know
            the identifier, and the entry reads `missing`. */
        std::string descriptionXml;

        /*  Asked for the description again at each start when the one above
            is empty (2026-09-26): so an entry that read `missing` comes up
            after a scan finds its plugin, without the show being reopened.
            May be empty; then `descriptionXml` is all there is. */
        std::function<std::string (const std::string& identifier)> describe;

        /** Where a child's catalogue report goes once it arrives; may be null. */
        CatalogueStore* catalogues = nullptr;

        /** One lane per voice. */
        int lanes = 0;
        int channels = 2;

        /** The widest block the graph will send: the block size. */
        int maxSamples = 0;
        int sampleRate = 48000;

        /** The spin's limit; nought means the rule - the smaller of 250 µs
            and a quarter of the block period. */
        std::int64_t deadlineMicroseconds = 0;

        /*  HOW MANY REQUESTS A LANE MAY HAVE OUT AT ONCE (namespace draft
            §149): the slots of its queue, for a plugin played later than it
            is sent. `region::queueSlotsMost` unless the plugin is never to be
            played later, and then none - a region with none is today's. */
        int queueSlots = region::queueSlotsMost;

        /*  HOW MUCH LATER ITS LANES ARE PLAYED FROM THE START (§149, BJU): what
            this machine's measure of the plugin says it needs at this rate and
            block (PluginMeasure.h), nought for a plugin that fits its buffer
            or was never measured. And the engine's folder, where that measure
            is kept: a spell of late blocks that the plugin's own work explains
            raises it there, so the next build starts where this one ended.
            Empty, and nothing is kept. */
        int lateSamples = 0;
        std::string engineFolder;

        /** Where the region file goes: the engine's own folder. */
        std::string regionFolder;

        /*  A SECOND CHILD FOR THE SAME ENTRY (namespace draft §133, stage 3):
            the pool makes more copies of a plugin in another child, never in
            one that may be sounding, and the two regions must not share a
            file. Added to the file's name after the entry's id; empty for the
            first, so its name is what it always was. */
        std::string regionTag;

        ProxyLaunch launch;
    };

    class ProxyHost
    {
    public:
        using FailureHandler = std::function<void (const std::string& pluginId, const std::string& problem)>;
        using ChangeHandler = std::function<void()>;

        /*  A SPELL OF LATE BLOCKS BEGAN, OR ENDED (namespace draft §139, BHE):
            the entry, how many blocks it has been late for since it loaded,
            and the words for it - empty when the spell is over. Twice a
            spell, never once a block. */
        using LateHandler = std::function<void (const std::string& pluginId, std::uint32_t blocks, const std::string& words)>;

        /*  WHAT A SPELL WAS, ONCE IT IS OVER (namespace draft §148). A count
            says a plugin was late and not why, and there are two whys with
            two different mends: the plugin took longer over a buffer than a
            buffer allows, or its thread was kept from the processor while the
            request waited. So the child notes both times for every request
            (SharedRegion.h) and the spell keeps the longest of each: blocks
            the plugin was late for and blocks the callback's end cut short,
            apart; from the first late block seen to the last, in seconds; the
            longest wait before the worker took a request, and the longest it
            then took; the processor it was on (one more than its number, or
            nought); and what a lane was allowed. */
        struct LateSpell
        {
            std::uint32_t missed = 0;
            std::uint32_t starved = 0;
            double seconds = 0.0;
            std::uint32_t pickupMicros = 0;
            std::uint32_t workMicros = 0;
            std::uint32_t core = 0;
            std::int64_t allowedMicros = 0;

            /*  PLAYED LATER FOR IT (namespace draft §149): how many samples
                later the lane the spell moved is played now, nought when the
                spell moved none - a plugin that may not be given more, or one
                already as late as a lane goes. */
            int laterSamples = 0;
        };

        /*  The spell in one line, for the session's log - a note, which a
            replay passes over: "plugin Likyu (YK90V10R): 12 late, in 3.1 s;
            longest wait for its thread 2.30 ms, longest in the plugin 0.05 ms,
            against 0.79 ms allowed; its thread was on a performance core".
            `coreKind` is "performance", "efficiency" or empty
            (app/RealtimeRights.h), and empty leaves the last part out. A
            spell that moved the plugin later ends "; played 256 samples
            later from now" (§149). */
        using LateNoteHandler = std::function<void (const std::string& note)>;
        static std::string lateNoteOf (const std::string& name, const std::string& pluginId, const LateSpell& spell,
                                       const std::string& coreKind);

        /*  Milliseconds a child has to say it is ready: thirty, as the
            plugin's own window has (the author, 2026-12-19). Five was too
            few for a large plugin's first load of the day - 7th Heaven and
            smartEQ4 from a cold disk went past it twice and stayed down,
            then loaded at once when added again. A child that dies while
            loading is still seen at once; only a hung load waits this long. */
        static constexpr int readyTimeoutMs = 30000;

        /** Milliseconds before the one automatic restart. */
        static constexpr int restartDelayMs = 2000;

        /** A second failure inside this many milliseconds stays failed. */
        static constexpr int failureWindowMs = 60000;

        /** A spell of late blocks is over this long after the last of them (BHE). */
        static constexpr int lateSpellEndsAfterMs = 2000;

        /** What the entry says while it is not keeping up. */
        static constexpr const char* lateWords = "not keeping up: a buffer it answers late is silent";

        /*  HOW LONG A RUN OF LATE BLOCKS MUST HAVE LASTED before it fails the
            plugin (namespace draft §139, BHD), beside its eight blocks: at a
            small buffer eight blocks are ten milliseconds, and a process the
            system kept off the processor that long - which a Mac was measured
            doing to one in twenty blocks (M86) - is a hole in the sound, not a
            plugin to be put down, relaunched and left silent two seconds. */
        static constexpr int failureAfterMs = 100;

        /*  `lanes` are the voices' lanes for this plugin, track order; the
            table is where the entry's state is written. Neither may go away
            before stop(). */
        ProxyHost (ProxySpec spec, std::vector<ProxyLane*> lanes, PluginTable* table);
        ~ProxyHost();

        ProxyHost (const ProxyHost&) = delete;
        ProxyHost& operator= (const ProxyHost&) = delete;

        /** Called once per failure, after the table has been written. */
        void onFailed (FailureHandler handler);

        /** Called when a spell of late blocks begins and when it ends, on the polling thread. */
        void onLate (LateHandler handler);

        /** Called once a spell of late blocks is over, with its note, on the polling thread (§148). */
        void onLateNote (LateNoteHandler handler);

        /** The last spell that ended, as it was said; all nought before any has. */
        LateSpell lastLateSpell() const;

        /*  The longest wait and the longest work of any lane since this was
            last asked, late or not - what a bench reads a row from. The
            polling thread's. */
        ProxyLane::Worst takeWorstSeen();

        /** Called whenever the table entry changed, so the tree can look again. */
        void onChanged (ChangeHandler handler);

        //======================================================================
        /** Makes the region, binds the lanes, launches the child. False, with
            a sentence, when the region could not be made or the child not
            started - and the entry reads `failed` with that sentence. */
        bool start (std::string& problem);

        /** Message thread, every ten milliseconds. */
        void poll();

        /** `plugin.restart`: a fresh child, from any state. */
        bool restart (std::string& problem);

        /** Tells the child to leave, waits a moment, ends it, unbinds the
            lanes and removes the region. Idempotent. */
        void stop();

        //======================================================================
        const std::string& pluginId() const noexcept;

        /*  Whether this child stands for the entry: its own id, or one of the
            others it serves (Phase 9b). */
        bool serves (const std::string& id) const noexcept;

        /*  ONE MORE ENTRY THIS CHILD STANDS FOR (namespace draft §133, stage
            4): a plugin added on another cue is another entry of the set and
            the same plugin, played through the child that is already there.
            Written the state at once. Message thread. */
        void alsoServe (const std::string& id);

        /** What the table holds for this entry. */
        PluginTable::Status status() const;

        std::string regionPath() const;
        bool childIsRunning() const;

        /** The child's pid, for the console's line; nought where the launcher
            does not say (not Windows) or before start(). */
        std::int64_t childPid() const noexcept;

        /** Ends the child as a task manager would: what a driver does to see
            the failed path. */
        void killChild();

        std::int64_t deadlineMicroseconds() const noexcept;

        /** The region's header, for a test to read the child's report. Null
            before start() and after stop(). */
        region::Header* header() noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };

    /** The deadline rule (plan decision 12). */
    std::int64_t proxyDeadlineFor (int sampleRate, int blockSize, std::int64_t requestedMicroseconds) noexcept;

    /** The least a lane is given however late in the callback it is asked:
        the smaller of 250 microseconds and a quarter of the block - the whole
        rule until 2026-11-20 (namespace draft §139, BHB). */
    std::int64_t proxyFloorFor (int sampleRate, int blockSize) noexcept;
}

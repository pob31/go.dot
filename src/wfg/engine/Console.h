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
    The `wfg` command line.

    Replaces the Phase 0 Boot.h, whose job was to prove the toolchain; this one
    drives the engine. The surface grows one verb per subphase - `serve`,
    `validate`, `canon` and `schema` arrive with the document and the OSCQuery
    server - and every verb that writes anything a human or a diff will read
    accepts --wfg-locale, so the same binary can be run twice under two locales
    and the results compared (the cross-cutting rule in the development plan).

    Vendor-free, like Engine.h, and for the same reason.

    THE WINDOW IS HANDED IN, NOT LINKED. `wfg serve <bundle> --window` opens
    the compiled client over the engine it runs inside (namespace draft
    §14.16), and the client library links this one - so this one cannot link
    the client back without the arrow pointing both ways. Instead main() hands
    runConsole a factory, and a build that hands none answers `--window` with
    a sentence. The factory gets the two doors the client is allowed - the
    engine to submit to, the tree to read snapshots from - and a way to end
    the loop; nothing it is not.
*/

#include <wfg/engine/mcp/AgentKnowledge.h>
#include <wfg/engine/ImportChanges.h>
#include <wfg/engine/TemplateChanges.h>
#include <wfg/engine/plugin/SharedRegion.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wfg
{
    class Engine;
    namespace tree { class ParameterTree; }
    namespace audio { class MediaInfo; class TakePictures; }
    namespace monitor { class TrafficTap; }

    /** What a compiled client is, seen from here: something alive while the loop runs. */
    struct Client
    {
        virtual ~Client() = default;

        /*  The system asked Go.dot to quit - ⌘Q, the Dock, a Windows shutdown:
            the window's own close, which asks first and refuses in show mode,
            rather than the end of the process there and then. */
        virtual void requestClose() {}

        /*  This window's show was asked for again - a double-click on it, or
            Open show... on it from another window: come forward. */
        virtual void bringToFront() {}
    };

    /** What the console hands the client: the doors, and the way out. */
    struct ClientHost
    {
        Engine& engine;                         ///< the write door: submit (origin::window, …)
        const tree::ParameterTree& parameters;  ///< the read door: snapshot()

        /*  THE SECOND READ DOOR, and it is the SAME one the page uses.

            What a file sounds like is not in the parameter tree and never will
            be: a pyramid is tens of kilobytes of bytes per file, which is what
            `GET /media/<hash>/timbre` exists to serve and what §3.30 designed
            it for. A page must fetch that over a socket. A client in the same
            process does not have to, and asking it to would be a socket opened
            to talk to itself.

            IT IS NOT A REACH PAST THE TICK THREAD, which is what §14.16's
            second rule is actually about. `MediaInfo::snapshot()` is an
            immutable table published by the ANALYSER thread under a short
            mutex, for any reader - the HTTP thread reads exactly this, on every
            request, and has since PR 5.8. A window reading it is one more
            reader of a table built to have several, not a new way into
            anything the tick thread owns.

            Null when the console has none, which no configuration does today
            but a future verb might; every reader checks. */
        const audio::MediaInfo* media = nullptr;

        std::function<void()> quit;             ///< ends the loop the way SIGINT does
        std::string themePath;                  ///< `--theme=<file>`, resolved; empty when not given

        /*  ANOTHER SHOW IN ANOTHER WINDOW (author, 2026-09-18: "there can be
            several windows, each one for an individual project at the same
            time"). One engine holds one document, and `document.load` was
            ruled out in Phase 5 as a process restart - so a second show is a
            second PROCESS, started with this one's own flags and its own
            ports, and this is the console's to do: it has the flags, and a
            client should not know what a command line looks like.

            `createNew` makes an empty show in the folder first, which must
            then be empty or absent. Without it, `folder` may be the show's
            `.wfg` as well as its folder. Answers a sentence for the reader when it
            could not, and nothing when the window is on its way. */
        std::function<std::string (const std::string& folder, bool createNew)> openWindow;

        /*  A PLUGIN'S OWN WINDOW (author, 2026-09-25) is opened by the client
            in a helper process, and the helper makes its plugin from the
            description this machine's scan wrote - which the engine has and
            the tree does not carry, being tens of lines of XML a plugin.
            Empty when the scan does not know the identifier. */
        std::function<std::string (const std::string& identifier)> describePlugin;

        /** Where the helpers' shared regions go: the engine's cache, under editor/. */
        std::string pluginWorkFolder;

        /*  THE VOICE PLAYING AN INSERT NOW (namespace draft §146), for its
            plugin's window to hear: off whichever audio host is current,
            asked on the window's thread, which is the one an interface is
            changed on. Null lane when none holds it. */
        std::function<plugin::region::TapView (const std::string& fxId)> pluginTap {};

        /*  FILE > OPEN RECENT (namespace draft §106): the show folders this
            machine opened last, newest first, ten at most (app/RecentShows.h),
            and the list emptied. Null when the launch remembers nothing
            (`--remember`, below), so a driver's window offers no list. */
        std::function<std::vector<std::string>()> recentShows {};
        std::function<void()> forgetRecentShows {};

        /*  FILE > CLOSE OTHER SHOWS (§106): the shows other Go.dot windows on
            this computer hold now - a folder each, or an empty string for a
            Go.dot that does not say - and the asking, which answers how many
            were asked. Each closes in its own window (`closeAsked`). Null
            when this window holds no claim (app/OpenShows.h). */
        std::function<std::vector<std::string>()> otherShows {};
        std::function<int()> askOtherShowsToClose {};

        /*  Whether another window has asked this show to close since the last
            asking: true once per request. Asked by the window's timer. */
        std::function<bool()> closeAsked {};

        /*  This show's window came in front of every other program's: the show
            an AI agent works on unless it names another (mcp/AgentHub.h, the
            author's pick, 2026-12-01). Told by the window's timer on the
            moment it comes in front, not while it stays there. Null when this
            window holds no claim. */
        std::function<void()> inFront {};

        /*  THE THIRD READ DOOR (Phase 9c, stage 9c.4): each sampling channel's
            take as a picture - its peaks and every layer's, for the take panel
            at the foot. The media table's shape and its argument: an immutable
            set, built from the recorders' peaks, which are atomics the audio
            thread writes and any thread reads, never anything the tick thread
            owns. Built on the thread that asks, at most every forty
            milliseconds (audio/TakePictures.h). Null with no audio side; every
            reader checks. */
        const audio::TakePictures* takes = nullptr;

        /*  OPEN THE SHOW SETTINGS AS SOON AS THERE IS A WINDOW (author,
            2026-09-30: "On a new project or a app start with no project to
            load I would open the show settings window"): `--show-settings`,
            given by New - File > New show... or the start window's (§167) -
            for the show it has just made, where the first thing anybody needs
            is the interface to play through. Never carried to another show,
            which already has one. */
        bool openSettingsAtStart = false;

        /*  GO.DOT'S OWN FOLDER, WHEN THIS SHOW IS INSIDE IT (namespace draft
            §167, the author, 2026-12-09: "say so, do not move"): the hidden
            folder an earlier version's empty show lived in, and a performance
            made from it with it. Said once the window is up; empty for a show
            anywhere else. */
        std::string hiddenFolder {};

        /*  A SHOW WAS REMEMBERED ON THIS MACHINE BEFORE THIS ONE (§166 BQD,
            §167): not a first install. Read by the launch before this window's
            own show takes `last-show.txt`, which since the start window it
            always has by the time the window looks. */
        bool showRememberedBefore = false;

        /*  GO.DOT'S OWN FOLDER, WHERE THIS WINDOW REMEMBERS (`--remember`,
            author, 2026-10-08): the folder sounds were last picked from, which
            the media dialogs start in when the show's own media folder is no
            place to send anybody - a show with none yet. Empty when the launch
            asked for nothing to be remembered:
            only the launchers pass the flag, so a driver's window never writes
            the author's. */
        std::string rememberIn {};

        /*  WHERE A NEWER GO.DOT IS ASKED ABOUT (namespace draft §78): empty for
            GitHub's own `latest`; `--update-url=<url>` names another, for a test -
            a `file:` URL is read as a file. The window asks at launch only when
            `rememberIn` is set, which only the launchers make so (ASS). */
        std::string updateUrl {};

        /*  THE FOURTH DOOR (author, 2026-09-30: a network monitor "similar to
            the one in WFS-DIY"): what crossed the wire, OSC and MIDI, in and
            out. Not a reach past the tick thread either - it is a ring the
            socket, page, MIDI and sending threads write bytes into and nothing
            the model owns, drained by the window alone and only while it
            listens (monitor/TrafficTap.h). Null with no engine sockets; every
            reader checks. */
        monitor::TrafficTap* traffic = nullptr;

        /*  LINUX: .wfg SHOWS OPEN WITH THIS COPY (app/Associate.h) - the File
            menu's "Open .wfg files with this Go.dot", which is `wfg associate`
            from the window. Answers a sentence for the foot. Empty elsewhere:
            Windows has its installer and the Mac its app. */
        std::function<std::string()> associate {};

        /*  A PERFORMANCE AND ITS SHOW'S TEMPLATE (namespace draft §25): what
            this window's performance has that the template has not, bringing
            picks of it back, and giving a show with no template this
            performance as one. All three read the documents from the disk
            (document/Template.h) - what is not saved is not compared - and are
            the window's form of `wfg template` (§4.11). */
        std::function<TemplateComparison()> compareWithTemplate {};
        std::function<TemplateUpdate (const std::vector<TemplatePick>&, bool copySounds)> updateTemplate {};
        std::function<TemplateUpdate()> makeTemplate {};

        /*  AN ABLETON LIVE SET IMPORTED (namespace draft §29): the scenes of the
            sets picked, read for the window's list - the template's, the
            newest set's unless one is named - and the import itself, the
            window's form of `wfg import-als` (§4.11). Both read files and the
            import writes a new folder; neither touches this window's show, so
            either may run on whichever thread asks, and the import is asked
            off the message thread, saying where it has got to as it goes. */
        std::function<ImportScenes (const std::vector<std::string>& sets)> readImportScenes {};
        std::function<ImportResult (const ImportRequest&, const std::function<void (const std::string&)>& progress)>
            importSets {};

        /*  A QLAB WORKSPACE IMPORTED (namespace draft §46.3): its cue lists, read
            for the window's list - each ticked, an empty one greyed - and the
            import itself, the window's form of `wfg import-qlab`, the workspace
            the request's one set and the lists its scenes. As the Live set's,
            neither touches this window's show, and the import is asked off the
            message thread. */
        std::function<ImportScenes (const std::string& workspace)> readQlabLists {};

        /*  A LIVE SET'S FILES LOOKED FOR (2026-12-04), as a workspace's below:
            the newest of the sets picked, every scene's clips, where the set
            says and then in the folders given - asked off the message thread. */
        std::function<ImportFiles (const std::vector<std::string>& sets, const std::vector<std::string>& folders)>
            findAlsFiles {};

        /*  ITS FILES LOOKED FOR (namespace draft §100, AXX), in the folders given
            too: each folder walked once, so asked off the message thread. */
        std::function<ImportFiles (const std::string& workspace, const std::vector<std::string>& folders)>
            findQlabFiles {};

        /*  ITS OUTPUTS AS THE IMPORT WOULD MAKE THEM (namespace draft §157), for
            somebody to confirm: the lists ticked, their files found as the
            import finds them - in the folders given too - so asked off the
            message thread. */
        std::function<ImportOutputs (const std::string& workspace, const std::vector<int>& lists,
                                     const std::vector<std::string>& folders)>
            findQlabOutputs {};
        std::function<ImportResult (const ImportRequest&, const std::function<void (const std::string&)>& progress)>
            importQlab {};

        /*  THE FIFTH DOOR: THE CANVASES AS THEY ARE (namespace draft 40, the
            author's video monitor). While a monitor window is open the
            renderer draws every canvas small, about ten times a second, and
            the window reads the latest of each here - a picture of what is up,
            like the network monitor's lines, and nothing the show decided, so
            no command and no record. Either may be called from the message
            thread; both are empty when the engine has no video. */
        struct CanvasPicture
        {
            std::string canvasId;
            int width = 0, height = 0;
            long long sample = -1;
            std::vector<unsigned char> rgb;     ///< rows from the top-left, three bytes a pixel
        };

        std::function<void (bool wanted)> monitorCanvases {};
        std::function<std::vector<CanvasPicture>()> canvasPictures {};

        /*  AND THE PICKED CUE, ALONE (namespace draft §47, AAH): the author,
            2026-10-09, "We need to open the monitor window for the media when
            adjusting". The window asks for a cue at a second of its file - the
            playhead, or the frame under an in point being dragged - and the
            renderer draws it as it would look on its canvas, playing or not;
            an empty cue lets it go. Read back with the request it answers. As
            the canvases are: a picture of a cue, nothing the show decided, so
            no command and no record. Message thread; empty with no video. */
        struct CueTile
        {
            unsigned serial = 0;
            int width = 0, height = 0;
            std::vector<unsigned char> rgb;     ///< rows from the top-left, three bytes a pixel
        };

        std::function<void (const std::string& cueId, double seconds)> previewCue {};
        std::function<CueTile()> cueTile {};

        /*  WHERE A CUE MADE BY HAND WOULD LAND (namespace draft §92): the cue
            picked in the window, empty for none, and the list it shows - told
            when either changes, so a cue a processor captures with `standby`
            lands where the window's own buttons would put one (the author,
            2026-10-19). What somebody has picked is still not a decision about
            the show: no command, no record - the capture's own record names the
            place it chose. Message thread. */
        std::function<void (const std::string& picked, const std::string& list)> handsPlace {};
    };

    /** Builds the client, or returns nullptr having said why on stderr. */
    using ClientFactory = std::function<std::unique_ptr<Client> (const ClientHost&)>;

    /*  THE START WINDOW (namespace draft §167, the author, 2026-12-09): what a
        launch with no show to open shows, in place of the empty show that used
        to open from Go.dot's own folder - where a performance made from it, and
        every movie converted for it, went with it, out of anybody's sight.

        A show is made where somebody chose, and saved there, before anything is
        put in it: New show... asks for a folder and writes the show into it, as
        File > New show... does; Open show... and the recent shows open one. The
        show opens in a window of its own (`open`, the same door `openWindow` is),
        and this window goes. Closing it quits. No engine runs behind it: there
        is no show yet for one to run. */
    struct StartHost
    {
        std::string themePath;                  ///< `--theme`, as the show's window has it; empty for the defaults
        std::vector<std::string> recentShows;   ///< newest first, each one still there
        std::string olderEmptyShow;             ///< earlier versions' empty show, when work was left in it; else empty
        std::string startIn;                    ///< where New and Open's dialogs start

        /*  A show folder or its .wfg - or, with `createNew`, the empty folder a
            new show is written into - opened in a window of its own. Empty
            when it is on its way, and this process is then ending; otherwise
            why not, in words, and nothing has changed. */
        std::function<std::string (const std::string& folder, bool createNew)> open {};

        std::function<void()> quit {};          ///< the window's close: the end of this process
    };

    /** Builds the start window, or returns nullptr having said why on stderr. */
    using StartFactory = std::function<std::unique_ptr<Client> (const StartHost&)>;

    /*  Runs the Go.dot console front end. Returns the process exit code.
        `knowledge` is what the window lends an agent (namespace draft §159.6):
        handed over by main() beside the window, for the same reason; `start`,
        the window a launch with no show opens (§167), likewise. */
    int runConsole (int argc, char** argv, ClientFactory makeClient = {}, AgentKnowledge knowledge = {},
                    StartFactory start = {});
}

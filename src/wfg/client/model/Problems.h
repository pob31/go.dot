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
    WHAT IS MISSING, SAID WHERE IT IS USED (namespace draft §64; the author,
    2026-10-15: "when a cue is missing something (screen is not connected for a
    video output, audio interface for a audio/mic cue, missing plugin, video
    insert etc...) mark the cues in the cue list", "Add warnings in the main
    window for each type of error. Clicking on one of these icons opens the
    show settings to the relevant tab", "In the Show settings, mark sections or
    tabs with problems").

    WHAT COUNTS (the author's choice, offered as "Missing or failed"): a thing
    a cue needs that is absent or broken tonight - no audio interface running,
    a screen an output was given and is not there, a MIDI or serial port not
    found, a plugin missing or failed, a named input past the interface, a
    video input or insert with nothing arriving, a network device that says it
    cannot be used, a sound or a movie whose file is missing. Waiting is not a
    problem: timecode not arriving, a device not answering, plugins waiting for
    Load now, a renderer starting, a port opening.

    THE ENGINE KEEPS THE FACTS; THIS JOINS THEM. Every one of those states is
    already published on the object it is about - `port/<id>/problem`,
    `videoOutput/<id>/bound`, `plugin/<id>/state` and the rest - and never on
    the cues that use it. The join is here, in the client, as the read-ahead's
    marks are: what each cue names is read when the show changes, what each
    object says is read by address on every pass, and nothing walks the whole
    tree on a pass. No JUCE: the snapshot's words in, problems and marks out.
*/

#include <wfg/client/model/Icons.h>
#include <wfg/client/model/Ranges.h>
#include <wfg/client/model/ShowModel.h>

#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace wfg::tree { class TreeSnapshot; }

namespace wfg::client::model
{
    /*  ONE THING MISSING OR FAILED. `page` is the Show settings page it is put
        right on (model/SettingsPages.h), empty for a cue's own file; `key` is
        what a cue's needs name it by - "audio", "port:<id>" ("portIn:<id>" for
        one that has lost its input and still sends), "plugin:<id>",
        "videoOutput:<id>", "file:<cue>", "slices:<cue>" and the like; `word`
        is what a cue row says in a few letters; `sentence` says what is wrong
        and where it is put right, whole, for a tooltip. */
    struct Problem
    {
        std::string page;
        std::string key;
        std::string word;
        std::string sentence;
        std::string cue {};         ///< the cue it is about, for one no page of the settings mends (audit 2026-12-26, B158)

        bool operator== (const Problem&) const = default;
    };

    /*  WHAT THE SHOW DECLARES THAT CAN GO MISSING, by identifier and name, read
        when the show changes and never on a pass: the readers that list
        objects walk the whole tree, which is a cost to pay once per edit. */
    struct ObjectIndex
    {
        struct Named
        {
            std::string id;
            std::string name;
            bool enabled = true;

            bool operator== (const Named&) const = default;
        };

        std::string revision;       ///< `/godot/document/revision` it was read at

        std::vector<Named> ports, serials, inputs, devices, surfaces;
        std::vector<Named> audioOutputs {}; ///< the show's outputs, each a key an effect may hear (§141, BIB)
        std::vector<Named> videoOutputs, videoInputs, videoInserts;

        //  The plugins of the set, and those of each rack channel, with the channel's name.
        std::vector<Named> setPlugins;
        std::vector<std::pair<Named, std::vector<Named>>> rackChannels;

        //  A canvas, by identifier, and the outputs it is shown on - as an output's canvas or a zone's.
        std::map<std::string, std::vector<std::string>> outputsOfCanvas;

        int outputChannels = 0;     ///< the channels the show's outputs take
        bool needsSound = false;    ///< a cue somewhere in the show plays sound or takes a mic

        /*  THE SOUND CUES WITH MORE SLICES THAN THE FEWEST THE AUDIO IS EVER
            BUILT WITH (eight, PRD §3.25), by identifier, with how many and
            what the row is called: the only ones that can have gone past
            `audio/slots` since the graph was built. */
        struct Sliced
        {
            std::string id;
            std::string label;
            int slices = 0;

            bool operator== (const Sliced&) const = default;
        };

        std::vector<Sliced> sliced;

        /*  THE MULTICHANNEL CUES (namespace draft 156): every sound cue that
            is mixed down or sent to the matrix, with which, how many channels
            its file has, the matrix output it starts at (from one) and whether
            a layout has been said - and how many outputs the show's matrix
            has, nought for none. What a cue sent to the matrix can lack is
            the matrix, room on it, or voices built wide enough; a cue mixed
            down, its layout. */
        struct Wide
        {
            std::string id;
            std::string label;
            std::string way;
            int channels = 0;
            int start = 1;
            bool laidOut = false;

            bool operator== (const Wide&) const = default;
        };

        std::vector<Wide> wide;
        int matrixOutputs = 0;

        /*  THE SHOW'S SOUND TRIGGERS (namespace draft §168), each with the cue
            it presses, what it listens to and what the engine says is wrong
            with it: a source that names nothing it could hear, a reset above
            the start, a cue no bank plays, a trigger past the thirty-two the
            host hears. THE ENGINE'S VERDICTS, READ AND NOT RE-DERIVED: they
            are lines of `/godot/document/warnings`, and only the engine knows
            the document order that makes one trigger the thirty-third. Read
            when the show changes, as the rest of the index. Each problem is
            keyed `sound:<trigger>:<what>`, its page empty - said on the cue's
            row, as a lost key is (§141). */
        struct Heard
        {
            std::string id;
            std::string cue;
            std::string source;
            std::vector<Problem> problems {};

            bool operator== (const Heard&) const = default;
        };

        std::vector<Heard> soundTriggers {};

        //  The cues told to wait for an answer nobody can give, and what the engine says of each (§202).
        std::vector<std::pair<std::string, std::string>> unverified {};

        /*  THE FEEDBACK LOOPS THE SHOW ALREADY HAS (namespace draft §176, BUG):
            every send between auxes that makes an aux hear itself - saved before
            they were refused, or brought in from a Live set - one problem each,
            keyed `loop:<send>`, on the Rack page. Kept, heard, and said. */
        std::vector<Problem> loops {};

        bool operator== (const ObjectIndex&) const = default;
    };

    ObjectIndex indexObjects (const tree::TreeSnapshot&);

    /*  EVERYTHING THE MACHINE LACKS TONIGHT, in the order of the pages that put
        each right, read by address on every pass. */
    std::vector<Problem> machineProblems (const tree::TreeSnapshot&, const ObjectIndex&);

    /*  WHAT EACH CUE OF THE LIST SHOWN NEEDS, by the keys `Problem` uses - read
        when the rows are built again. A shut group's members are not rows, so
        what they need is kept under the group as well, which carries their
        marks while it is shut ("inside"). `files` are the cues whose file is
        looked at on every pass, in the list's order, the hidden ones with them. */
    struct CueNeeds
    {
        std::map<std::string, std::vector<std::string>> keysOf;
        std::unordered_map<std::string, std::string> cueOf;         ///< and the first cue to need each key
        std::map<std::string, std::vector<std::string>> hiddenIn;
        std::vector<std::pair<std::string, std::string>> files;     ///< cue, its file

        /*  THE RANGES OF THOSE CUES, as written (namespace draft §99): set
            against what each plays on every pass, which is what a length
            learned after the rows were built needs. `locked` is a sound
            locked to its movie, which takes the movie's ranges. */
        struct Ranged
        {
            std::vector<RangeRow> ranges;
            bool locked = false;

            bool operator== (const Ranged&) const = default;
        };

        std::map<std::string, Ranged> ranged;

        /*  AN INSERT'S KEY THAT NAMES WHAT THE SHOW HAS NOT GOT (namespace
            draft §141, BHV): the cue, the insert, the plugin's name and the
            word the key holds. Silent, and said on the cue's row. */
        struct LostKey
        {
            std::string cue;
            std::string fxId;
            std::string plugin;
            std::string key;

            bool operator== (const LostKey&) const = default;
        };

        std::vector<LostKey> lostKeys;

        /*  WHAT IS WRONG WITH A SOUND TRIGGER ON A CUE OF THE LIST (namespace
            draft §168), the index's problems for the cues read here - each
            once, though a shut group's member is read twice. */
        std::vector<Problem> soundSaid {};

        /*  AND A CUE TOLD TO WAIT FOR AN ANSWER NOBODY CAN GIVE (namespace draft
            §202), keyed `verify:<cue>`. */
        std::vector<Problem> unverified {};

        bool operator== (const CueNeeds&) const = default;
    };

    CueNeeds needsOf (const tree::TreeSnapshot&, const std::vector<Row>&, const ObjectIndex&);

    /*  The cues of the list whose file was looked for and is not there
        (`cue/<id>/missing`, namespace draft §64), one problem each, page empty.
        AND THOSE WHOSE RANGES DO NOT FIT WHAT THEY PLAY (namespace draft §99,
        AXT), keyed `range:<cue>`: a range that begins at or past the end plays
        nothing ("outside the file"); one that only ends past it by more than a
        millisecond plays to the end, and says so ("past the end") - never for
        a sound locked to its movie, a few frames shorter by nature. AND AN
        INSERT'S KEY THAT NAMES WHAT THE SHOW HAS NOT GOT (namespace draft
        §141, BHV), keyed `key:<fx>`: it listens to silence ("no key"). AND A
        SOUND TRIGGER THAT CANNOT DO WHAT IT SAYS (namespace draft §168),
        keyed `sound:<trigger>:<what>`: `CueNeeds::soundSaid`. */
    std::vector<Problem> fileProblems (const tree::TreeSnapshot&, const CueNeeds&);

    /*  EVERY CUE OF THE SHOW WHOSE FILE IS MISSING, every list and every depth
        (namespace draft §100, AXX): the cue and the file it names, for File >
        Find missing files in a folder..., in the tree's order. */
    std::vector<std::pair<std::string, std::string>> missingFilesOf (const tree::TreeSnapshot&);

    /*  EVERY CUE THAT NEEDS SOMETHING MISSING, marked: the warning shape, the
        first problem's word ("inside" on a shut group whose hidden members
        need one), and every sentence for the tooltip. */
    std::map<std::string, Mark> cueProblems (const CueNeeds&, const std::vector<Problem>&);

    /*  THE ROW'S ONE CELL: a problem wins over how ready a cue is - "ready"
        is untrue of a cue whose screen is missing. */
    std::map<std::string, Mark> withProblems (std::map<std::string, Mark> readiness,
                                              const std::map<std::string, Mark>& problems);

    /*  BY PAGE, for the main window's warnings and the settings window's marks:
        one entry per page with a problem, in the settings window's order, the
        missing files last with an empty page. `cues` are the cues a missing
        file names, in the list's order, for the warning that reveals them. */
    struct PageProblems
    {
        std::string page;
        Icon icon = Icon::none;
        std::vector<std::string> sentences;
        std::vector<std::string> cues;

        bool operator== (const PageProblems&) const = default;
    };

    std::vector<PageProblems> byPage (const std::vector<Problem>&);

    /*  The icon a page's warning wears: a cue kind's where one fits (the audio
        interface a sound, MIDI its socket, the network an OSC message), its own
        otherwise; the missing files the read-ahead's struck ring. */
    Icon iconForPage (std::string_view page);
}

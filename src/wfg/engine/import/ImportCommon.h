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
    WHAT EVERY IMPORTER SHARES (namespace draft §46, QL.2): the parts the Live
    set's importer had alone until a second importer needed them - an
    identifier drawn from a key, a sound found on this disk and copied into the
    bundle, the show validated and saved where it goes, and the note a report
    is made of.

    Nothing here knows what a Live set or a QLab workspace is. Each importer
    keeps its reader, its walk and its report; these are the pieces that would
    otherwise be written twice and drift.
*/

#include <juce_core/juce_core.h>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace wfg::doc { class ShowDocument; }

namespace wfg::import
{
    /*  A NOTE FOR THE REPORT: what was seen and what was done about it, where.
        `approximated` is something that came over changed; `dropped` is
        something that did not come over; `info` is a fact a designer should
        know. `scene` and `track` say where - a Live set's scene and track, a
        QLab workspace's cue list (-1 for the whole) and cue. */
    struct Note
    {
        enum class Kind { info, approximated, dropped };

        /*  CONSTRUCTED, NOT AGGREGATE: the importers write `{ kind, scene,
            track, text }` in some sixty places, and the two rows after them
            (§157) are left out there - which an aggregate would have the
            strict build call a missing initializer each time. */
        Note() = default;

        Note (Kind kindToUse, int sceneToUse, std::string trackToUse, std::string textToUse,
              std::string cueToUse = {}, bool toldToUse = false)
            : kind (kindToUse), scene (sceneToUse), track (std::move (trackToUse)), text (std::move (textToUse)),
              cue (std::move (cueToUse)), told (toldToUse)
        {
        }

        Kind kind = Kind::info;
        int scene = -1;             ///< where in the source, -1 for the source as a whole
        std::string track;          ///< what in it, empty for nothing in particular
        std::string text;

        /*  THE CUE IT IS ABOUT, as the importer keys it before the show has
            identifiers - a QLab cue's "cue:<UUID>" - empty for none or where
            the importer finds the cue another way (namespace draft §157). */
        std::string cue;

        /*  ALREADY SAID IN THAT CUE'S OWN NOTES - a memo standing in for a QLab
            cue says why in its notes - so not written there twice, though it
            still flags the cue. */
        bool told = false;

        /*  AND NOT A LINE OF ITS OWN IN THE REPORT (namespace draft §163): it
            flags its cue and is counted, and one line for the source says
            what it is about and how many cues - a Max for Live device on
            every cue of a set. */
        bool quiet = false;
    };

    /*  THE REPORT ON THE CUES THEMSELVES (namespace draft §157; the author,
        2026-12-01: "Flag cues which are not completely imported. Please add
        to the notes whatever was not resolved by the importer. Same as in the
        report."). Each cue's lines of the report, by its identifier in the
        show, are written into its notes AFTER its own, under "Import:", a
        line each, in the report's words and order - not imported, then
        approximated, then to know (his picks, both offered as recommended:
        every line in the notes, after the cue's own); and a cue with something
        not imported is flagged (namespace draft §63), as F flags a cue to be
        looked at afterwards. The flag is a state row: it goes to state.xml
        with the show. */
    void markCues (doc::ShowDocument&, const std::vector<std::pair<std::string, const Note*>>& lines);

    /*  ROUNDED BEFORE THEY ARE WRITTEN: `decimals` places, through the
        engine's own formatter, so the file reads and no locale moves a digit. */
    std::string number (double value, int decimals);

    std::uint64_t fnv1a (const std::string& text);

    /*  "1-3, 5" AS {0, 1, 2, 4}: numbers from one, turned to indices from
        nought - QLab's lists, Live's scenes. Nothing above `largestRange`
        is expanded, so a typo of `1-2000000000` is refused rather than built
        (audit 2026-12-02); nullopt for anything else that is not a range. */
    constexpr int largestRange = 99999;
    std::optional<std::set<int>> numberRanges (const std::string& text);

    /** An identifier drawn from `salt` and a key: eight characters of Crockford base32. */
    std::string idFor (const std::string& salt, const std::string& key);

    /*  IDENTIFIERS, ONE PER KEY, NEVER TWO ALIKE: a key that hashes onto one
        already given takes the next of its own line, so the answer is still
        the same every time the same source is imported. */
    struct Identities
    {
        explicit Identities (std::string saltToUse) : salt (std::move (saltToUse)) {}

        std::string of (const std::string& key);

        std::string salt;
        std::map<std::string, std::string> given;
        std::set<std::string> taken;
    };

    /*  A FILE NAME WITH ITS ACCENTS FOLDED AWAY, for comparing two spellings of
        one name: macOS writes a name decomposed, a copy made elsewhere
        composed. */
    juce::String folded (const juce::String& name);

    /*  WHAT A SEARCH UNDER `root` PASSES OVER: Live's analysis files (.asd),
        and anything inside a folder named Backup BELOW `root` - Live keeps a
        project's old sets there. Below the root, and a whole folder name: the
        test was "Backup" anywhere in the absolute path, so media kept on a
        drive called "Backup Drive", or a file named BackupVocals.wav, was
        never found (audit 2026-12-02, A12). */
    bool passedOverInSearch (const juce::File& file, const juce::File& root);

    /** The names a `:` in a Mac file name becomes on a copy that left the Mac. */
    std::vector<std::string> spellings (const std::string& name);

    /*  A FILE AS ITS SOURCE NAMED IT: a path relative to a folder, the absolute
        path it had where it was saved, its own name, and its size when known. */
    struct FileSought
    {
        std::string relativePath;   ///< folders joined with '/'
        std::string absolutePath;
        std::string name;
        std::int64_t size = 0;      ///< nought when not said
    };

    /*  WHERE IT IS ON THIS DISK: its relative path from each of `folders` in
        turn, a folder at a time so a `:` is tried as its spellings; its
        absolute path; then a search of the first folder by name - accents
        folded - and size. An empty File when none of those is there. */
    juce::File findFile (const FileSought&, const std::vector<juce::File>& folders);

    /** The channels of a sound file, nought when it cannot be read. */
    int channelsOf (const juce::File&);

    /*  THE SOUNDS OF ONE IMPORT, copied into one `media/` once each: a source
        file to the name it has there, and the names taken. */
    struct MediaBook
    {
        std::map<juce::String, std::string> copied;
        std::set<std::string> namesUsed;
    };

    struct PlacedFile
    {
        std::string name;           ///< its name in `media/`
        int channels = 0;
        bool copyFailed = false;
        std::string copyWhy;        ///< with `copyFailed`: what the converter said, when it said anything
    };

    /*  ONE FILE PLACED: copied into `mediaFolder` under its own name - or
        another, when a different file took it - unless the same size is there
        already, and read for its channels. A source copied before keeps the
        name it was given. */
    PlacedFile placeFile (const juce::File& source, const juce::File& mediaFolder, bool copy, MediaBook&,
                          const std::function<void (const std::string&)>& say);

    /** A folder that already holds a show, which no import writes over. */
    bool holdsAShow (const juce::File& folder);

    /*  THE FOLDER AN IMPORT MADE GOES WITH AN IMPORT THAT FAILS (audit
        2026-12-26, B148): its copies were left behind, and the window then
        refused the name. One that was there before is never touched. */
    class MadeFolder
    {
    public:
        explicit MadeFolder (juce::File folderToWatch)
            : folder (std::move (folderToWatch)), wasThere (folder.exists()) {}

        ~MadeFolder()
        {
            if (! wasThere && ! kept && folder.isDirectory())
                folder.deleteRecursively();
        }

        MadeFolder (const MadeFolder&) = delete;
        MadeFolder& operator= (const MadeFolder&) = delete;

        void keep() noexcept { kept = true; }

    private:
        juce::File folder;
        bool wasThere = false, kept = false;
    };

    struct SavedShow
    {
        bool ok = false;
        std::string error;
        std::vector<std::string> problems;  ///< what the document's own validation said
    };

    /*  THE SHOW VALIDATED AND SAVED: refused, and nothing written, when the
        document does not validate. `what` names the source in the sentence. */
    SavedShow saveShow (doc::ShowDocument&, const juce::File& folder, const std::string& what);
}

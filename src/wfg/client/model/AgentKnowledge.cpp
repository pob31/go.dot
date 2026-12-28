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

#include <wfg/client/model/AgentKnowledge.h>
#include <wfg/client/model/Problems.h>
#include <wfg/client/model/Radios.h>
#include <wfg/client/model/SettingsPages.h>
#include <wfg/client/model/ShowModel.h>
#include <wfg/client/model/Text.h>

#include <string_view>
#include <utility>

namespace wfg::embedded
{
    extern const char tryItOutEnglish[];
    extern const unsigned long tryItOutEnglishSize;
    extern const char tryItOutFrench[];
    extern const unsigned long tryItOutFrenchSize;
}

namespace wfg::client::model
{
    std::string windowMap()
    {
        std::string out =
            "# Go.dot's window, for showing somebody where things are\n\n"
            "Say where a thing is in the window's own words - a menu and its item, a page of Show settings, a"
            " panel - and what the person will see when it has worked. On a Mac, Ctrl is the Command key (⌘).\n\n"

            "## The main window\n\n"
            "- **The title line** names the show, and on a pair of computers says whether this one is the main"
            " or the backup.\n"
            "- **The transport** at the top: the **GO** button - yellow once the audio interface is running -"
            " with the name of the standby cue beside it, **Pause** / **Play**, **Doh!** and **PANIC**.\n"
            "- **The cue list** fills the middle. Parallel lists show as tabs above it. The grey column at its"
            " far left holds the pointer: the cue marked ▶ there is the standby, the one GO fires next, and its"
            " row is lit amber. A click in that column moves the ▶; a click on a row picks the cue to edit it.\n"
            "- **The Add row** above the list makes new cues: memo, media, mic, video, fade, transport, osc,"
            " midi, process, script, radio, group; those with a ▾ open a short menu of kinds - radio lists each"
            " receiver's mics. Sound files dragged onto"
            " the list become media cues.\n"
            "- **The inspector** on the right edits the picked cue: name, number, waits, follow, level and the"
            " rest of its kind. The buttons along its top open **panels at the foot of the window** - for a"
            " sound Waveform, EQ, Dyn, FX, Sends, Curve; for a group Timeline - each pressed again to shut.\n"
            "- **The running pane** lists what is playing now, with time gone and time left, and stop and kill"
            " for each.\n"
            "- **The foot of the window** says what the last command did or why it was refused, and the"
            " warnings: what the show lacks tonight, each pointing at where it is put right.\n"
            "- **Radio mics**: while any wireless mic is watched (by a radio cue), a button beside the clock on"
            " the title line shows how many and wears the worst one's colour - green, orange, red, with a tick,"
            " a battery with one bar or a pack struck through. It opens the **radio panel** at the foot: a tile"
            " per mic with its pack's battery (Tx) and each antenna's signal (Rx); the panel stays open whatever"
            " cue is picked, until shut; the × on a tile stops watching that mic, and UNMUTE Rx, on a mic whose"
            " receiver output is muted, unmutes it. A watched radio cue's row"
            " wears the same mark and word (OK, LOW, NO PACK, NO RX). While the show is locked, a thin strip"
            " under the transport shows them instead.\n\n"

            "## The menus\n\n"
            "- **File**: New show..., New performance..., Open show... and the recent shows, Import Ableton Live"
            " set..., Import QLab workspace..., Find missing files in a folder..., Save, Save as..., Revert to"
            " saved..., Close other shows.\n"
            "- **Edit**: Undo, Redo, Undo history..., Cut / Copy / Paste cues, Save as template..., Apply"
            " template, Select all cues, Delete cue, Remove the cue list.\n"
            "- **Show**: Lock the show / Unlock the show, Doh! - take back the last GO, Pause / Play, flagging"
            " cues, Redundancy, Load to time..., Waveform..., Radio mics, Convert the movie to HAP, Clean up the analysis"
            " cache, Start the live recorder, **Show settings...**, Surfaces..., the cart's pads, Big elapsed"
            " time and Big remaining time, Network and MIDI monitor..., Video monitor..., Hide the projectors"
            " while unlocked.\n"
            "- **Help**: About Go.dot, Look for a newer Go.dot, Go.dot's releases on GitHub.\n\n"

            "## The keys\n\n"
            "| Key | What it does |\n"
            "| --- | --- |\n"
            "| Space | GO: fire the standby cue |\n"
            "| ↑ / ↓ | Move the standby; after a click on a row, pick the previous or next cue |\n"
            "| Esc | Stop everything gracefully: a fade out, the groups' endings |\n"
            "| Esc twice | Drop everything at once |\n"
            "| F9 | Doh!: take back the last GO |\n"
            "| F8 | Pause / Play |\n"
            "| F / Shift+F | Flag the picked cues / the cue the last GO fired |\n"
            "| Ctrl+Z / Ctrl+Shift+Z | Undo / Redo |\n"
            "| Ctrl+S | Save |\n"
            "| Ctrl+L | Lock the show |\n"
            "| Ctrl+T | Load to time |\n\n"

            "## Show settings (Show > Show settings...)\n\n"
            "Its pages are listed down its left side, in sections. What each is for:\n";

        const char* section = "";

        for (const auto& page : settingsPages::pageTable)
        {
            if (page.what == nullptr)
                continue;

            if (std::string (section) != page.section)
            {
                section = page.section;
                out += std::string ("\n### ") + section + "\n\n";
            }

            out += std::string ("- **") + page.name + "**: " + page.what + "\n";
        }

        out += "\nGetting started, the last page, walks through them for somebody who does not know which"
               " page they want.\n";

        return out;
    }

    std::vector<GuidePage> agentPages()
    {
        return {
            { "godot://guide/window",
              "Go.dot's window: where everything is",
              "The main window's parts, the menus and their items, the keys, and every page of Show settings"
              " with what it is for. Read before telling somebody where to click.",
              windowMap() },
            { "godot://guide/try-it-out",
              "Go.dot - Try it out (the tester's guide)",
              "The guide written for people trying Go.dot: a first show in ten minutes, the keys, and"
              " everything that is built, each with where it is in the window.",
              std::string (embedded::tryItOutEnglish, embedded::tryItOutEnglishSize) },
            { "godot://guide/try-it-out-fr",
              "Go.dot - Essayez-le (le guide des testeurs, en français)",
              "The same guide in French, for somebody who would rather read French; the window's own names stay"
              " in English, in italics.",
              std::string (embedded::tryItOutFrench, embedded::tryItOutFrenchSize) },
        };
    }

    namespace
    {
        /** `12 "Rain"`: a cue as a person finds it. */
        std::string cueWords (const tree::TreeSnapshot& snapshot, const std::string& cue)
        {
            const auto number = text (snapshot, "/godot/cue/" + cue + "/number");
            return (number.empty() ? std::string {} : number + " ") + "\"" + shownCueName (snapshot, cue) + "\"";
        }

        /*  EVERY CUE OF THE SHOW AS A ROW, whichever list it is in and however
            deep: what `needsOf` reads of one, and no more. */
        std::vector<Row> everyCue (const tree::TreeSnapshot& snapshot)
        {
            constexpr std::string_view prefix = "/godot/cue/";
            constexpr std::string_view kindRow = "/kind";
            std::vector<Row> rows;

            for (const auto* node : snapshot.under (prefix))
            {
                const std::string_view address = node->address;

                if (address.size() <= prefix.size() + kindRow.size()
                      || address.substr (address.size() - kindRow.size()) != kindRow)
                    continue;

                const auto id = std::string (address.substr (prefix.size(), address.size() - prefix.size() - kindRow.size()));

                if (id.find ('/') != std::string::npos)
                    continue;

                const auto base = std::string (prefix) + id + "/";
                Row row;
                row.id = id;
                row.kind = text (node);
                row.mode = text (snapshot, base + "mode");
                row.enabled = flag (snapshot, base + "enabled") != Flag::no;

                if (const auto word = text (snapshot, base + "override"); word == "on" || word == "off")
                    row.overridden = word;

                rows.push_back (std::move (row));
            }

            return rows;
        }
    }

    std::vector<ShowProblem> agentProblems (const tree::TreeSnapshot& snapshot)
    {
        std::vector<ShowProblem> out;
        const auto index = indexObjects (snapshot);

        //  The machine's and the show's own, each with its page (Problems.h).
        for (const auto& problem : machineProblems (snapshot, index))
            out.push_back ({ problem.page.empty() ? std::string {}
                                                  : problem.page == settingsPages::thisComputer
                                                      ? problem.page + " (the computer's own settings, not Go.dot's)"
                                                      : "Show settings > " + problem.page,
                             problem.word, problem.sentence, {} });

        /*  AND EVERY CUE WHOSE FILE IS MISSING, every list and every depth -
            what File > Find missing files in a folder... looks for. */
        for (const auto& [cue, file] : missingFilesOf (snapshot))
            out.push_back ({ "File > Find missing files in a folder..., or a file dropped on the cue",
                             "missing file",
                             "Cue " + cueWords (snapshot, cue) + " plays "
                               + file + ", which is not where the show expects it: it will not play.",
                             { cue } });

        /*  AND WHAT ELSE A CUE'S OWN ROW IS MARKED FOR (proofread 2026-12-28,
            07-document 8): an answer nobody can give, a key the show has not
            got, a sound trigger that hears nothing, a range outside its file.
            Asked what was wrong, the agent said nothing was, beside a marked
            cue. In every list, where the window says it of the one it shows. */
        for (const auto& problem : fileProblems (snapshot, needsOf (snapshot, everyCue (snapshot), index)))
            if (problem.key.rfind ("file:", 0) != 0)        // those are the missing files, just said
                out.push_back ({ {}, problem.word,
                                 "Cue " + cueWords (snapshot, problem.cue) + " - " + problem.sentence + ".",
                                 { problem.cue } });

        /*  AND EVERY WATCHED RADIO MIC THAT IS NOT WELL (namespace draft §161):
            what the title line's radio button and the panel say, in words. */
        for (const auto& tile : radioTiles (snapshot))
        {
            if (tile.status.level == RadioLevel::ok)
                continue;

            std::string said = "Radio mic " + (tile.number.empty() ? std::string {} : tile.number + " ") + "\""
                                 + tile.name + "\" on " + tile.device + " (watched, " + whyText (tile.watched.why)
                                 + "):";
            for (const auto& reason : tile.status.reasons)
                said += " " + reason;

            out.push_back ({ "the radio panel: the button beside the clock, or Show > Radio mics",
                             tile.status.word, said, { tile.watched.cueId } });
        }

        return out;
    }
}

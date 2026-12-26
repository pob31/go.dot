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

#include <wfg/engine/process/ScriptEditing.h>
#include <wfg/engine/process/EditorDesk.h>
#include <wfg/engine/plugin/ChildLaunch.h>
#include <wfg/engine/command/CommandRegistry.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/process/ScriptText.h>

#include <juce_core/juce_core.h>


#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <shellapi.h>
#endif

namespace wfg::process::scriptedit
{
    namespace
    {
        juce::File fileOf (const std::string& path)
        {
            return juce::File (juce::String::fromUTF8 (path.c_str()));
        }

        std::int64_t modifiedOf (const std::string& file)
        {
            const auto f = fileOf (file);
            return f.existsAsFile() ? f.getLastModificationTime().toMilliseconds() : 0;
        }

        std::string read (const std::string& file)
        {
            juce::MemoryBlock bytes;
            if (! fileOf (file).loadFileAsData (bytes))
                return {};
            return { static_cast<const char*> (bytes.getData()), bytes.getSize() };
        }
    }

    std::string openInTextEditor (const std::string& path)
    {
       #if defined (_WIN32)
        /*  THE STRING KEPT, NAMED, for as long as its wide copy is read
            (audit 2026-12-02, A9): toWideCharPointer() points into the
            String's own buffer, and taken from a temporary it pointed at
            freed memory by the time ShellExecuteW read it. */
        const auto text = juce::String::fromUTF8 (path.data(), static_cast<int> (path.size()));
        const auto wide = text.toWideCharPointer();

        //  "edit" first: a .js file's "open" would RUN it (Windows Script Host).
        auto done = reinterpret_cast<std::intptr_t> (::ShellExecuteW (nullptr, L"edit", wide, nullptr, nullptr, SW_SHOWNORMAL));
        if (done > 32)
            return {};

        if (done == SE_ERR_NOASSOC)
        {
            done = reinterpret_cast<std::intptr_t> (::ShellExecuteW (nullptr, L"open", wide, nullptr, nullptr, SW_SHOWNORMAL));
            if (done > 32)
                return {};
        }
        return "no program on this machine edits " + path;
       #else
        juce::ChildProcess child;
       #if defined (__APPLE__)
        const juce::StringArray command { "open", "-t", juce::String::fromUTF8 (path.data(), static_cast<int> (path.size())) };
       #else
        const juce::StringArray command { "xdg-open", juce::String::fromUTF8 (path.data(), static_cast<int> (path.size())) };
       #endif
        plugin::inheritNothing();

        if (! child.start (command, 0))
            return "no program on this machine edits " + path;
        return {};
       #endif
    }

    std::string Watch::fileFor (const std::string& cueId, const std::string& language) const
    {
        return fileOf (files).getChildFile (juce::String (cueId) + (isLua (language) ? ".lua" : ".js"))
                             .getFullPathName().toStdString();
    }

    std::string Watch::open (const std::string& cueId, const std::string& language, const std::string& text)
    {
        const auto file = fileFor (cueId, language);

        /*  WORK SAVED THERE AND NOT TAKEN YET IS NOT WRITTEN OVER (B59): the
            editor is brought up on it, and `saved` hands it over. */
        if (const auto known = out.find (cueId);
            known != out.end() && known->second.file == file && modifiedOf (file) != 0
              && modifiedOf (file) != known->second.modified && read (file) != known->second.text)
            return opening ? opening (file) : std::string {};

        (void) fileOf (files).createDirectory();
        //  JUCE deletes a file replaced with no bytes: an empty script is a file made empty.
        const auto written = text.empty() ? (fileOf (file).deleteFile() && fileOf (file).create().wasOk())
                                          : fileOf (file).replaceWithData (text.data(), text.size());
        if (! written)
            return "the script could not be written to " + file;

        out[cueId] = Out { file, modifiedOf (file), text, 0 };

        if (! opening)
            return {};
        return opening (file);
    }

    std::vector<std::pair<std::string, std::string>> Watch::saved (bool locked)
    {
        std::vector<std::pair<std::string, std::string>> changed;

        for (auto& [cue, one] : out)
        {
            const auto now = modifiedOf (one.file);
            if (now == 0 || now == one.modified)
                continue;

            if (locked)
            {
                if (one.refusedAt == now)
                    continue;

                one.refusedAt = now;

                if (auto text = read (one.file); text != one.text)
                    changed.emplace_back (cue, std::move (text));

                continue;
            }

            auto text = read (one.file);

            /*  EMPTIED AND NOT WRITTEN YET, as some editors save (audit
                2026-12-26, B140): looked at once more, its time not taken. */
            if (text.empty() && ! one.text.empty() && one.emptyAt != now)
            {
                one.emptyAt = now;
                continue;
            }

            one.modified = now;
            if (text == one.text)
                continue;

            one.text = text;
            changed.emplace_back (cue, std::move (text));
        }
        return changed;
    }

    void registerCommands (CommandRegistry& registry, const doc::ShowDocument& document, EditorDesk* desk)
    {
        registry.add (machineLocal ({ "script.edit",
                        "Opens a script cue's source in this machine's own editor for its language - edited, never"
                        " run; each save there comes back as the cue's source (namespace draft 66, AMU). Refused"
                        " while the show is locked; editor.notOpened says editor-missing where no program edits such"
                        " a file.",
                        { { "cue", 's', false } },
                        false,
                        [&document, desk] (CommandContext& context, const std::vector<osc::Value>& args)
                        {
                            const auto cueId = args[0].getString();
                            const auto cue = document.findById (cueId);

                            if (! cue.isValid() || cue.getType().toString() != "Script")
                                return Outcome::rejected (reason::unknownId);

                            if (document.isLocked())
                                return Outcome::rejected (reason::locked);

                            if (desk == nullptr)
                                return Outcome::ok (args);

                            const auto base = "/godot/cue/" + cueId + "/";
                            const auto language = document.getAttribute (base + "language").value_or (std::string {});
                            const auto text = document.getAttribute (base + "source").value_or (std::string {});

                            //  Nothing of the disk or of another program here (audit 2026-12-26, B87).
                            desk->editScript (context.origin != nullptr ? *context.origin : std::string {}, cueId, language, text);
                            return Outcome::ok (args);
                        } }));
    }
}

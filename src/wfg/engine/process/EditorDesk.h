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
    THE EDITORS' OWN THREAD (audit 2026-12-26, B87; namespace draft §198.14).

    `process.edit`, `process.help` and `script.edit` open a file of a cue's in a
    program of this machine's, and each save there comes back to the cue. All of
    it - looking for the program, writing the file, starting the program,
    reaching a Pure Data that is still starting, looking for its window by name,
    reading each file's time - was done on the tick thread, and a GO pressed
    meanwhile waited for it: a quarter of a second at a time while Pd came up.

    So the command hands over what is to be opened and is done, and this thread
    does the rest, twice a second and as it is asked. What was saved it submits
    as it always was, `node.set` from `pd` or `editor`; what could not be opened
    it says by `editor.notOpened`, under the origin of whoever asked, which is
    refused with the reason - so `lastError` says it as it said the command's.
*/

#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/process/PatchEditor.h>
#include <wfg/engine/process/ScriptEditing.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace wfg::process
{
    class EditorDesk
    {
    public:
        using Submit = std::function<void (std::string origin, std::string command, std::vector<osc::Value> args)>;
        using Find = std::function<std::optional<editor::Found>()>;

        /** The two watches are this thread's from `start` to `stop`, and nobody else's. */
        EditorDesk (editor::Watch& patchesToWatch, scriptedit::Watch& scriptsToWatch, Submit submitter,
                    Find finder = editor::find);
        ~EditorDesk();

        EditorDesk (const EditorDesk&) = delete;
        EditorDesk& operator= (const EditorDesk&) = delete;

        void start();
        void stop();

        //  Any thread, and never waits on a file, a program or a window.
        void editPatch (std::string origin, std::string cueId, std::string text);
        void openHelp (std::string origin);
        void editScript (std::string origin, std::string cueId, std::string language, std::string text);

        /** Whether the show is locked, told once a tick: a save is then offered and refused (B59). */
        void setLocked (bool nowLocked) noexcept { locked.store (nowLocked, std::memory_order_relaxed); }

        /** What a patch is edited in on this machine, looked for every five seconds; empty for nothing. */
        std::string patchEditor() const;

        /*  WHAT THE THREAD DOES EACH TIME ROUND, for a test that has none: what
            was asked, and when `look` the windows, the saves and the program. */
        void pass (bool look);

    private:
        struct Asked
        {
            enum class What { patch, help, script } what = What::patch;
            std::string origin, cueId, language, text;
        };

        void ask (Asked asked);
        void open (const Asked& asked);
        void run();

        editor::Watch& patches;
        scriptedit::Watch& scripts;
        Submit submit;
        Find find;

        mutable std::mutex guard;
        std::condition_variable wake;
        std::deque<Asked> waiting;
        std::string foundName;
        bool stopping = false;

        std::atomic<bool> locked { false };
        std::thread worker;
    };

    /** `editor.notOpened`, which is the desk's to say and refuses with the reason it was given. */
    void registerEditorDesk (CommandRegistry& registry);
}

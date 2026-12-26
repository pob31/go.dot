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

#include <wfg/engine/command/CommandRegistry.h>
#include <wfg/engine/process/EditorDesk.h>
#include <wfg/engine/video/render/Card.h>

#include <chrono>
#include <utility>

namespace wfg::process
{
    EditorDesk::EditorDesk (editor::Watch& patchesToWatch, scriptedit::Watch& scriptsToWatch, Submit submitter, Find finder)
        : patches (patchesToWatch), scripts (scriptsToWatch), submit (std::move (submitter)), find (std::move (finder))
    {
    }

    EditorDesk::~EditorDesk()
    {
        stop();
    }

    void EditorDesk::start()
    {
        if (! worker.joinable())
            worker = std::thread ([this] { run(); });
    }

    void EditorDesk::stop()
    {
        {
            const std::lock_guard<std::mutex> held { guard };
            stopping = true;
        }

        wake.notify_all();

        if (worker.joinable())
            worker.join();
    }

    void EditorDesk::editPatch (std::string origin, std::string cueId, std::string text)
    {
        ask ({ Asked::What::patch, std::move (origin), std::move (cueId), {}, std::move (text) });
    }

    void EditorDesk::openHelp (std::string origin)
    {
        ask ({ Asked::What::help, std::move (origin), {}, {}, {} });
    }

    void EditorDesk::editScript (std::string origin, std::string cueId, std::string language, std::string text)
    {
        ask ({ Asked::What::script, std::move (origin), std::move (cueId), std::move (language), std::move (text) });
    }

    std::string EditorDesk::patchEditor() const
    {
        const std::lock_guard<std::mutex> held { guard };
        return foundName;
    }

    void EditorDesk::ask (Asked asked)
    {
        {
            const std::lock_guard<std::mutex> held { guard };
            waiting.push_back (std::move (asked));
        }

        wake.notify_all();
    }

    void EditorDesk::open (const Asked& asked)
    {
        std::string why;

        if (asked.what == Asked::What::script)
        {
            if (! scripts.open (asked.cueId, asked.language, asked.text).empty())
                why = "editor-missing";
        }
        else if (const auto program = find ? find() : std::nullopt; ! program.has_value())
        {
            why = "pd-missing";
        }
        else if (asked.what == Asked::What::help)
        {
            //  The patch not found is one answer, the program not starting another.
            if (const auto problem = patches.openHelp (*program); ! problem.empty())
                why = problem == editor::helpNotBeside ? "help-missing" : "editor-failed";
        }
        else if (! patches.open (*program, asked.cueId, asked.text).empty())
        {
            /*  An editor was found, so a failure here is the patch's file or the
                program's start, never a missing Pd (audit 2026-12-02). */
            why = "editor-failed";
        }

        if (! why.empty() && submit)
            submit (asked.origin, "editor.notOpened", { osc::Value::string (asked.cueId), osc::Value::string (why) });
    }

    void EditorDesk::pass (bool look)
    {
        for (;;)
        {
            Asked asked;

            {
                const std::lock_guard<std::mutex> held { guard };

                if (waiting.empty() || stopping)
                    break;

                asked = std::move (waiting.front());
                waiting.pop_front();
            }

            open (asked);
        }

        if (! look)
            return;

        /*  A window just opened brought in front, and a patch handed to the one
            Pd once it listens; then what was saved, one `node.set` each. */
        patches.tend();

        const auto refused = locked.load (std::memory_order_relaxed);

        for (auto& [cue, text] : patches.saved (refused))
            if (submit)
                submit ("pd", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/patch"), osc::Value::string (std::move (text)) });

        for (auto& [cue, text] : scripts.saved (refused))
            if (submit)
                submit ("editor", "node.set", { osc::Value::string ("/godot/cue/" + cue + "/source"), osc::Value::string (std::move (text)) });
    }

    void EditorDesk::run()
    {
        //  Windows opens a file by its type through COM, which each thread enters for itself.
        const video::card::ThreadScope apartment;

        using Clock = std::chrono::steady_clock;
        auto nextLook = Clock::now(), nextFind = nextLook;

        for (;;)
        {
            {
                std::unique_lock<std::mutex> held { guard };
                wake.wait_until (held, nextLook, [this] { return stopping || ! waiting.empty(); });

                if (stopping)
                    return;
            }

            const auto now = Clock::now();

            if (now >= nextFind)
            {
                const auto found = find ? find() : std::nullopt;
                nextFind = now + std::chrono::seconds (5);

                const std::lock_guard<std::mutex> held { guard };
                foundName = found.has_value() ? found->name : std::string {};
            }

            const auto look = now >= nextLook;
            pass (look);

            if (look)
                nextLook = Clock::now() + std::chrono::milliseconds (500);
        }
    }

    void registerEditorDesk (CommandRegistry& registry)
    {
        registry.add (machineLocal ({ "editor.notOpened",
                        "A cue's patch or script, or the help patch, that this machine could not open in an editor"
                        " (namespace draft 198). Sent by Go.dot under the origin that asked, and refused with the"
                        " reason: pd-missing with neither plugdata nor Pure Data, help-missing when the help patch is"
                        " not beside Go.dot, editor-missing where no program edits a script, editor-failed when the"
                        " file could not be written or the program would not start.",
                        { { "cue", 's', false }, { "reason", 's', false } },
                        false,
                        [] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            return Outcome::rejected (args[1].getString());
                        } }));
    }
}

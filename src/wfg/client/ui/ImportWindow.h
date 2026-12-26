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
    WHICH SCENES OF AN ABLETON LIVE SET BECOME GOs, and where the show goes
    (namespace draft §29, QS): a tick box a scene - its number, its name, the
    first line of its annotation - the named ones that do something ticked to
    start, so a rehearsal stash stays out unless somebody wants it; a scene
    that does nothing is listed, greyed, so the numbers read as Live's do.

    Its own window, as the template review is, so the cue list stays in view
    beside it.
*/

#include <wfg/client/model/Theme.h>
#include <wfg/engine/ImportChanges.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wfg::client::ui
{
    class ImportWindow final : public juce::DocumentWindow
    {
    public:
        struct Actions
        {
            /*  "Import": the scenes ticked, the folder to make, the folders added
                to look in, and what the outputs are as confirmed (§157) - empty
                where the window has no Outputs part. */
            std::function<void (const std::vector<int>& scenes, const juce::File& into,
                                const std::vector<std::string>& searchFolders,
                                const std::vector<ImportOutput>& outputs)> import;

            /*  THE OUTPUTS THE IMPORT WOULD MAKE (namespace draft §157), for the
                lists ticked and with the folders given - asked off the message
                thread, `answer` called back on it. Unset, the window has no
                Outputs part: a Live set's returns are already what they are. */
            std::function<void (const std::vector<int>& lists, const std::vector<std::string>& folders,
                                std::function<void (const ImportOutputs&)> answer)> findOutputs;

            /*  THE FILES LOOKED FOR (namespace draft §100, AXX), in the folders
                given too - asked off the message thread, `answer` called back on
                it. Unset, the window has no Files part. A Live set's window has
                it too since 2026-12-04 (namespace draft §163). */
            std::function<void (const std::vector<std::string>& folders,
                                std::function<void (const ImportFiles&)> answer)> findFiles;

            /** Cancel, or the close button: nothing is written. */
            std::function<void()> cancel;

            /** The show's Esc, from here too (audit 2026-12-26, B150). */
            std::function<void()> panic {};
        };

        /*  `sets` is what was picked, for the sentence at the top; `scenes`
            the template's; `parent` and `name` where the show goes to start. */
        ImportWindow (const model::Theme& theme, const juce::StringArray& sets, const ImportScenes& scenes,
                      const juce::File& parent, const juce::String& name, Actions actions);
        ~ImportWindow() override;

        void closeButtonPressed() override;
        bool keyPressed (const juce::KeyPress& key) override;

    private:
        class Content;
        std::unique_ptr<Content> content;
        Actions actions;
    };
}

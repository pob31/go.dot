/* Go.dot — Copyright (C) 2026 Pierre-Olivier Boulant
   SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <wfg/engine/audio/AudioSettings.h>
#include <wfg/engine/command/Event.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <string>
#include <vector>

namespace wfg::tree { class TreeSnapshot; }
namespace wfg::client::model { struct Theme; struct PageProblems; }
namespace wfg::client::ui
{
    /*  SHOW SETTINGS, ONE PER SHOW (the author, 2026-11-23, with more than
        one show open: "It's confusing when there is more than one"): named
        after its show in the title bar, and kept above that show's window
        alone - associate it with the window (`setAssociatedComponent`) and the
        system keeps it there, as it keeps a window's dialogs, rather than above
        every window on the screen. */
    class ShowSettingsWindow final : public juce::DocumentWindow
    {
    public:
        /*  `above`: the show's window it stays above, associated before it
            first reaches the desktop - associated after, JUCE made its native
            window twice, a flash and a taskbar button (audit 2026-12-02). */
        ShowSettingsWindow (const model::Theme&, const tree::TreeSnapshot&,
                             std::function<void (Event)> send, std::function<void()> panic = {},
                             juce::Component* above = nullptr);
        ~ShowSettingsWindow() override;
        void refresh (const tree::TreeSnapshot&);

        /** Shows the page of that name (model/SettingsPages.h); a name it has not is ignored. */
        void showPage (const std::string& name);

        /** Marks the pages, and their sections, that have a problem (model/Problems.h, namespace draft §64). */
        void showProblems (const std::vector<model::PageProblems>& pages);
        void closeButtonPressed() override;
        bool keyPressed (const juce::KeyPress&) override;
        void visibilityChanged() override;
    private:
        void nameAfter (const tree::TreeSnapshot&);
        class Panel;
        std::unique_ptr<Panel> panel;
        std::function<void()> panic;
        std::string titledFor;
        bool titled = false;
        bool closed = false;     ///< shut by the operator: its pages not read until it opens again
    };
}

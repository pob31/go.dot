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

#include <wfg/client/ui/StartWindow.h>
#include <wfg/client/model/Theme.h>
#include <wfg/client/ui/Look.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstddef>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::ui
{
    namespace
    {
        /*  A LINE OF THE LIST: the show's name, and where it is in a fainter
            ink, so two shows with one name - a show and its copy - are told
            apart without a tooltip. */
        struct Entry
        {
            juce::File folder;
            juce::String name;
            juce::String where;
        };

        class StartContent final : public juce::Component,
                                   private juce::ListBoxModel
        {
        public:
            StartContent (const StartHost& hostToUse, const model::Theme& themeToUse)
                : host (hostToUse), theme (themeToUse)
            {
                const auto type = static_cast<float> (theme.type);

                title.setText ("Go.dot " + juce::String (WFG_VERSION), juce::dontSendNotification);
                title.setFont (Look::font (theme, 22.0f * type));
                title.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
                addAndMakeVisible (title);

                newShow.setButtonText ("New show...");
                newShow.setTooltip ("Choose an empty folder: the show is written there at once, then opens on its settings");
                newShow.onClick = [this] { choose (true); };
                addAndMakeVisible (newShow);

                openShow.setButtonText ("Open show...");
                openShow.setTooltip ("Choose a show's folder or its .wfg");
                openShow.onClick = [this] { choose (false); };
                addAndMakeVisible (openShow);

                for (const auto& shown : host.recentShows)
                {
                    const juce::File folder { juce::String::fromUTF8 (shown.c_str()) };
                    entries.push_back ({ folder, folder.getFileName(), folder.getParentDirectory().getFullPathName() });
                }

                /*  THE EMPTY SHOW OF EARLIER VERSIONS, when work was left in it:
                    listed rather than lost, and said to be where it is (§167,
                    the author's "say so, do not move"). */
                if (! host.olderEmptyShow.empty())
                {
                    const juce::File folder { juce::String::fromUTF8 (host.olderEmptyShow.c_str()) };
                    entries.push_back ({ folder, folder.getFileName(),
                                         "in Go.dot's own folder, which is hidden: an earlier version kept its empty show there" });
                }

                recentHeading.setText (entries.empty() ? "No shows opened on this computer yet."
                                                       : "Opened on this computer",
                                       juce::dontSendNotification);
                recentHeading.setFont (Look::font (theme, 13.0f * type));
                recentHeading.setColour (juce::Label::textColourId, Look::colour (theme, "ink-faint"));
                addAndMakeVisible (recentHeading);

                list.setModel (this);
                list.setRowHeight (juce::roundToInt (40 * type));
                list.setColour (juce::ListBox::backgroundColourId, Look::colour (theme, "panel"));
                list.setColour (juce::ListBox::outlineColourId, Look::colour (theme, "rule"));
                list.setOutlineThickness (1);
                list.setVisible (! entries.empty());
                addChildComponent (list);

                notice.setFont (Look::font (theme, 13.0f * type));
                notice.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
                notice.setJustificationType (juce::Justification::centredLeft);
                addAndMakeVisible (notice);

                setSize (juce::roundToInt (560 * type), juce::roundToInt (420 * type));
            }

            ~StartContent() override
            {
                list.setModel (nullptr);
            }

            void paint (juce::Graphics& g) override
            {
                g.fillAll (Look::colour (theme, "ground"));
            }

            void resized() override
            {
                const auto type = static_cast<float> (theme.type);
                const auto unit = juce::roundToInt (8 * type);
                auto area = getLocalBounds().reduced (unit * 3);

                title.setBounds (area.removeFromTop (unit * 5));
                area.removeFromTop (unit * 2);

                auto buttons = area.removeFromTop (unit * 5);
                newShow.setBounds (buttons.removeFromLeft (unit * 20));
                buttons.removeFromLeft (unit * 2);
                openShow.setBounds (buttons.removeFromLeft (unit * 20));

                notice.setBounds (area.removeFromBottom (unit * 4));
                area.removeFromBottom (unit);

                area.removeFromTop (unit * 3);
                recentHeading.setBounds (area.removeFromTop (unit * 3));
                area.removeFromTop (unit);
                list.setBounds (area);
            }

            //  ListBoxModel
            int getNumRows() override
            {
                return static_cast<int> (entries.size());
            }

            void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
            {
                if (row < 0 || row >= getNumRows())
                    return;

                const auto& entry = entries[static_cast<std::size_t> (row)];
                const auto type = static_cast<float> (theme.type);
                const auto margin = juce::roundToInt (10 * type);

                if (selected)
                    g.fillAll (Look::colour (theme, "panel-high"));

                auto area = juce::Rectangle<int> (0, 0, width, height).reduced (margin, juce::roundToInt (3 * type));

                g.setColour (Look::colour (theme, "ink"));
                g.setFont (Look::font (theme, 15.0f * type));
                g.drawFittedText (entry.name, area.removeFromTop (area.getHeight() / 2), juce::Justification::bottomLeft, 1);

                g.setColour (Look::colour (theme, "ink-faint"));
                g.setFont (Look::font (theme, 11.0f * type));
                g.drawFittedText (entry.where, area, juce::Justification::topLeft, 1, 1.0f);
            }

            void listBoxItemClicked (int row, const juce::MouseEvent&) override
            {
                openRow (row);
            }

            void returnKeyPressed (int row) override
            {
                openRow (row);
            }

            juce::String getTooltipForRow (int row) override
            {
                return row >= 0 && row < getNumRows() ? entries[static_cast<std::size_t> (row)].folder.getFullPathName()
                                                      : juce::String();
            }

        private:
            void openRow (int row)
            {
                if (row >= 0 && row < getNumRows())
                    open (entries[static_cast<std::size_t> (row)].folder, false);
            }

            /*  THE SAME DIALOGS AS FILE > NEW SHOW... AND OPEN SHOW... in a
                show's window (Client.cpp, `chooseShowFolder`): an empty folder
                for a new show, and for an existing one its folder or its .wfg -
                a file picker on Windows, whose own picker chooses folders or
                files and never both. */
            void choose (bool createNew)
            {
               #if JUCE_WINDOWS
                const auto openFlags = juce::FileBrowserComponent::canSelectFiles;
               #else
                const auto openFlags = juce::FileBrowserComponent::canSelectDirectories
                                         | juce::FileBrowserComponent::canSelectFiles;
               #endif

                const juce::File startIn { juce::String::fromUTF8 (host.startIn.c_str()) };

                chooser = std::make_unique<juce::FileChooser> (
                            createNew ? "Choose an empty folder for the new show"
                                      : "Choose a show (its folder or its .wfg)",
                            startIn,
                            createNew ? juce::String() : juce::String ("*.wfg"));

                chooser->launchAsync (juce::FileBrowserComponent::openMode
                                        | (createNew ? juce::FileBrowserComponent::canSelectDirectories : openFlags),
                                      [safe = juce::Component::SafePointer<StartContent> (this), createNew] (const juce::FileChooser& answered)
                                      {
                                          if (safe == nullptr || answered.getResult() == juce::File())
                                              return;

                                          safe->open (answered.getResult(), createNew);
                                      });
            }

            void open (const juce::File& folder, bool createNew)
            {
                if (! host.open)
                    return;

                const auto refused = host.open (folder.getFullPathName().toStdString(), createNew);
                const auto name = folder.hasFileExtension ("wfg") ? folder.getFileNameWithoutExtension() : folder.getFileName();

                /*  On its way, this process is ending: the line is there for the
                    moment the show's window takes to appear. Refused, the
                    window stays, and says why. */
                notice.setText (refused.empty() ? (createNew ? "making " : "opening ") + name + "..."
                                                : juce::String::fromUTF8 (refused.c_str()),
                                juce::dontSendNotification);
                notice.setColour (juce::Label::textColourId, Look::colour (theme, refused.empty() ? "ink" : "failed"));
            }

            const StartHost& host;
            const model::Theme& theme;

            juce::Label title, recentHeading, notice;
            juce::TextButton newShow, openShow;
            juce::ListBox list;
            std::vector<Entry> entries;
            std::unique_ptr<juce::FileChooser> chooser;
        };

        class StartFrame final : public juce::DocumentWindow
        {
        public:
            StartFrame (const model::Theme& theme, std::function<void()> quitToUse)
                : DocumentWindow ("Go.dot", Look::colour (theme, "ground"),
                                  juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
                  quit (std::move (quitToUse))
            {
                setUsingNativeTitleBar (true);
                setResizable (true, false);
            }

            void closeButtonPressed() override
            {
                if (quit)
                    quit();
            }

        private:
            std::function<void()> quit;
        };

        class StartWindow final : public wfg::Client
        {
        public:
            StartWindow (StartHost hostToUse, model::Theme themeToUse)
                : host (std::move (hostToUse)), theme (std::move (themeToUse)), look (theme)
            {
                juce::Desktop::getInstance().setDefaultLookAndFeel (&look);

                content = std::make_unique<StartContent> (host, theme);
                frame = std::make_unique<StartFrame> (theme, host.quit);
                frame->setContentNonOwned (content.get(), true);
                frame->setResizeLimits (content->getWidth(), content->getHeight() / 2, 4096, 4096);
                frame->centreWithSize (content->getWidth(), content->getHeight());
                frame->setVisible (true);
                frame->toFront (true);
            }

            ~StartWindow() override
            {
                frame->clearContentComponent();
                frame.reset();
                content.reset();
                juce::Desktop::getInstance().setDefaultLookAndFeel (nullptr);
            }

            //  ⌘Q, the Dock, a shutdown: nothing to ask about, there is no show.
            void requestClose() override
            {
                if (host.quit)
                    host.quit();
            }

            void bringToFront() override
            {
                frame->toFront (true);
            }

        private:
            StartHost host;
            model::Theme theme;
            Look look;                                  // before the window: destroyed after it
            std::unique_ptr<StartContent> content;
            std::unique_ptr<StartFrame> frame;
        };
    }

    std::unique_ptr<wfg::Client> makeStartWindow (const StartHost& host)
    {
       #if JUCE_MAC
        //  As the show's window does (Client.cpp, `factory`): an unbundled binary is a background process to macOS.
        juce::Process::setDockIconVisible (true);
        juce::Process::makeForegroundProcess();
       #endif

        model::Theme theme;

        if (! host.themePath.empty())
        {
            const auto refused = theme.apply (juce::File (juce::String::fromUTF8 (host.themePath.c_str()))
                                                .loadFileAsString().toStdString());

            if (! refused.empty())
            {
                std::cerr << "wfg serve --start: " << refused << " - opening with the defaults" << std::endl;
                theme = model::Theme {};
            }
        }

        return std::make_unique<StartWindow> (host, std::move (theme));
    }
}

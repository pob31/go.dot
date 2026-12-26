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

#include <wfg/client/ui/ImportWindow.h>

#include <wfg/client/ui/Look.h>
#include <wfg/client/ui/ShowKeys.h>

#include <algorithm>
#include <map>
#include <utility>
#include <vector>

namespace wfg::client::ui
{
    namespace
    {
        constexpr int rowHeight = 26;

        /*  WHAT AN OUTPUT CAN BE MADE AS (namespace draft §157): a pair a stereo
            mix or direct out, or split into two of either; one output a mono
            mix or a direct out. The menu's items, in this order. */
        const juce::StringArray pairKinds { "Stereo mix", "Stereo direct out", "Two mono mixes", "Two direct outs" };
        const juce::StringArray singleKinds { "Mono mix", "Direct out" };

        std::string keyOf (const ImportOutput& output)
        {
            std::string key = output.patch + ":";

            for (const auto one : output.outputs)
                key += std::to_string (one) + "-";

            return key;
        }

        juce::String outputNumbers (const std::vector<int>& outputs)
        {
            juce::String words;

            for (std::size_t at = 0; at < outputs.size(); ++at)
                words << (at == 0 ? "" : (outputs.size() == 2 && outputs[1] == outputs[0] + 1 ? "-" : ", ")) << outputs[at];

            return words;
        }
    }

    //==========================================================================
    class ImportWindow::Content final : public juce::Component
    {
    public:
        Content (const model::Theme& themeToUse, const juce::StringArray& sets, const ImportScenes& scenes,
                 const juce::File& parentToUse, const juce::String& name,
                 std::function<void (const std::vector<int>&, const juce::File&, const std::vector<std::string>&,
                                     const std::vector<ImportOutput>&)> onImport,
                 std::function<void()> onCancel,
                 std::function<void (const std::vector<std::string>&, std::function<void (const ImportFiles&)>)> findFilesToUse,
                 std::function<void (const std::vector<int>&, const std::vector<std::string>&,
                                     std::function<void (const ImportOutputs&)>)> findOutputsToUse)
            : theme (themeToUse), parent (parentToUse), findFiles (std::move (findFilesToUse)),
              findOutputs (std::move (findOutputsToUse)),
              source (scenes.title.empty() ? "set" : "workspace")     // a Live set's window has no title of its own
        {
            const auto what = sets.size() == 1
                                ? "One set becomes one show: " + sets[0] + "."
                                : juce::String (sets.size()) + " sets become one show, a performance each, the newest "
                                  "the show's template. The scenes are the template's.";

            intro.setText (! scenes.intro.empty()
                             ? juce::String::fromUTF8 (scenes.intro.c_str())
                             : what + " Tick the scenes that become GOs - each becomes one, numbered in order. "
                                      "What the import cannot carry is written in a report beside the show, and in "
                                      "the notes of the cue it concerns - a cue with something left out flagged.",
                           juce::dontSendNotification);
            intro.setFont (Look::font (theme, 15.0f));
            intro.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
            addAndMakeVisible (intro);

            viewport.setViewedComponent (&rows, false);
            viewport.setScrollBarsShown (true, false);
            addAndMakeVisible (viewport);

            for (const auto& scene : scenes.scenes)
            {
                juce::String words;
                words << scene.index + 1 << "   " << (scene.name.empty() ? juce::String ("(no name)")
                                                                          : juce::String::fromUTF8 (scene.name.c_str()));

                if (! scene.firstLine.empty())
                    words << "  -  " << juce::String::fromUTF8 (scene.firstLine.c_str());

                if (! scene.doesSomething)
                    words << "   (does nothing)";

                auto box = std::make_unique<juce::ToggleButton> (words);
                box->setToggleState (scene.ticked, juce::dontSendNotification);
                box->setEnabled (scene.doesSomething);
                box->setColour (juce::ToggleButton::textColourId,
                                Look::colour (theme, scene.doesSomething ? "ink" : "ink-off"));
                box->setColour (juce::ToggleButton::tickColourId, Look::colour (theme, "picked"));

                //  The outputs follow the lists ticked (§157): a list unticked may be the only one using one.
                if (findOutputs)
                    box->onClick = [this] { askOutputs(); };

                rows.addAndMakeVisible (box.get());
                boxes.push_back ({ scene.index, std::move (box) });
            }

            rows.setSize (rows.getWidth(), static_cast<int> (boxes.size()) * rowHeight + 8);

            /*  ALL OF THEM, OR NONE (the author, 2026-12-04, with a set of 252
                scenes of which most have no name and so start unticked: "Can we
                add a 'select all' button on the import list?"). All is every
                line that does something: one that does nothing stays greyed
                and unticked, as it is by hand. */
            allButton.setButtonText ("Select all");
            allButton.setTooltip ("Tick every line of the list that does something");
            allButton.onClick = [this] { tickAll (true); };
            addAndMakeVisible (allButton);

            noneButton.setButtonText ("Select none");
            noneButton.setTooltip ("Untick every line of the list");
            noneButton.onClick = [this] { tickAll (false); };
            addAndMakeVisible (noneButton);

            where.setText ("Into", juce::dontSendNotification);
            where.setFont (Look::font (theme, 14.0f));
            where.setColour (juce::Label::textColourId, Look::colour (theme, "ink-dim"));
            addAndMakeVisible (where);

            folderLabel.setFont (Look::font (theme, 14.0f));
            folderLabel.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
            addAndMakeVisible (folderLabel);
            sayWhere();

            nameBox.setText (name, false);
            nameBox.setTooltip ("The show's name: a new folder of that name is made in the folder on the left");
            addAndMakeVisible (nameBox);

            chooseButton.setButtonText ("Folder...");
            chooseButton.onClick = [this] { chooseFolder(); };
            addAndMakeVisible (chooseButton);

            /*  THE OUTPUTS (namespace draft §157; the author, 2026-12-01: "When
                importing it might be good to clarify this with the user"): each
                output or pair the import would make, what it would be made as
                and why - its name, or its place - each changeable here, the
                ones its name leaves open marked. */
            if (findOutputs)
            {
                outputsSaid.setFont (Look::font (theme, 14.0f));
                outputsSaid.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
                addAndMakeVisible (outputsSaid);

                outputsView.setViewedComponent (&outputRows, false);
                outputsView.setScrollBarsShown (true, false);
                addAndMakeVisible (outputsView);
                askOutputs();
            }

            /*  THE FILES (namespace draft §100, AXX): how many were found, the
                ones that were not, and a folder to look in - as many as it
                takes, each looked through once. */
            if (findFiles)
            {
                filesSaid.setFont (Look::font (theme, 14.0f));
                filesSaid.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
                addAndMakeVisible (filesSaid);

                missingList.setMultiLine (true, false);
                missingList.setReadOnly (true);
                missingList.setScrollbarsShown (true);
                missingList.setCaretVisible (false);
                missingList.setFont (Look::font (theme, 13.0f));
                addChildComponent (missingList);

                addFolderButton.setButtonText ("Add a folder to search...");
                addFolderButton.setTooltip ("Look for the files not found in a folder of this computer, and every folder "
                                            "inside it - by their names. Add as many as it takes.");
                addFolderButton.onClick = [this] { chooseSearchFolder(); };
                addAndMakeVisible (addFolderButton);

                lookAgain();
            }

            importButton.setButtonText ("Import");
            importButton.onClick = [this, onImport]
            {
                std::vector<int> ticked;

                for (const auto& entry : boxes)
                    if (entry.box->getToggleState())
                        ticked.push_back (entry.index);

                const auto named = juce::File::createLegalFileName (nameBox.getText().trim());

                if (onImport && ! named.isEmpty())
                    onImport (ticked, parent.getChildFile (named), searchFolders, chosenOutputs());
            };
            cancelButton.setButtonText ("Cancel");
            cancelButton.onClick = [onCancel] { if (onCancel) onCancel(); };
            addAndMakeVisible (importButton);
            addAndMakeVisible (cancelButton);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Look::colour (theme, "ground"));
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (14);
            intro.setBounds (area.removeFromTop (64));

            auto buttons = area.removeFromBottom (32);
            cancelButton.setBounds (buttons.removeFromRight (110));
            buttons.removeFromRight (10);
            importButton.setBounds (buttons.removeFromRight (130));
            area.removeFromBottom (10);

            auto destination = area.removeFromBottom (28);
            where.setBounds (destination.removeFromLeft (44));
            chooseButton.setBounds (destination.removeFromRight (90));
            destination.removeFromRight (8);
            nameBox.setBounds (destination.removeFromRight (juce::jmin (220, destination.getWidth() / 2)));
            destination.removeFromRight (8);
            folderLabel.setBounds (destination);
            area.removeFromBottom (10);

            if (findOutputs)
            {
                const auto wanted = static_cast<int> (outputs.size()) * rowHeight + 8;
                outputsView.setBounds (area.removeFromBottom (juce::jmin (wanted, juce::jmax (rowHeight * 2, area.getHeight() / 3))));
                outputsSaid.setBounds (area.removeFromBottom (24));
                area.removeFromBottom (8);
                outputRows.setSize (outputsView.getMaximumVisibleWidth(), wanted);

                int y = 4;
                const auto width = outputRows.getWidth();

                for (auto& row : outputs)
                {
                    auto line = juce::Rectangle<int> (6, y, width - 12, rowHeight - 2);
                    row.label->setBounds (line.removeFromLeft (juce::jmin (240, line.getWidth() / 3)));
                    line.removeFromLeft (6);
                    row.kind->setBounds (line.removeFromLeft (170));
                    line.removeFromLeft (8);
                    row.why->setBounds (line);
                    y += rowHeight;
                }
            }

            if (findFiles)
            {
                if (missingList.isVisible())
                {
                    missingList.setBounds (area.removeFromBottom (juce::jmin (110, area.getHeight() / 3)));
                    area.removeFromBottom (6);
                }

                auto files = area.removeFromBottom (28);
                addFolderButton.setBounds (files.removeFromRight (200));
                files.removeFromRight (8);
                filesSaid.setBounds (files);
                area.removeFromBottom (10);
            }

            auto ticks = area.removeFromTop (26);
            allButton.setBounds (ticks.removeFromLeft (110));
            ticks.removeFromLeft (8);
            noneButton.setBounds (ticks.removeFromLeft (110));
            area.removeFromTop (6);

            viewport.setBounds (area);
            rows.setSize (viewport.getMaximumVisibleWidth(), rows.getHeight());

            int y = 4;

            for (auto& entry : boxes)
            {
                entry.box->setBounds (6, y, rows.getWidth() - 10, rowHeight);
                y += rowHeight;
            }
        }

    private:
        /*  EVERY LINE TICKED, OR NONE: the boxes are set without their clicks,
            so the outputs are asked for once and not once a line (§157). */
        void tickAll (bool on)
        {
            for (auto& entry : boxes)
                entry.box->setToggleState (on && entry.box->isEnabled(), juce::dontSendNotification);

            if (findOutputs)
                askOutputs();
        }

        /*  THE OUTPUTS ASKED FOR AGAIN (§157), for the lists ticked now and with
            every folder added: a list or a file found may bring an output. What
            somebody changed is kept for any output still there. */
        void askOutputs()
        {
            std::vector<int> ticked;

            for (const auto& entry : boxes)
                if (entry.box->getToggleState())
                    ticked.push_back (entry.index);

            outputsSaid.setText ("Reading what each output becomes...", juce::dontSendNotification);

            findOutputs (ticked, searchFolders, [safe = juce::Component::SafePointer<Content> (this)] (const ImportOutputs& found)
            {
                if (safe != nullptr)
                    safe->showOutputs (found);
            });
        }

        void showOutputs (const ImportOutputs& found)
        {
            //  What somebody picked, by output, before the rows go.
            for (const auto& row : outputs)
            {
                if (row.kind->getSelectedItemIndex() != row.proposed)
                    pickedKinds[keyOf (row.offer)] = row.kind->getSelectedItemIndex();
                else
                    pickedKinds.erase (keyOf (row.offer));
            }

            outputs.clear();

            if (! found.error.empty())
            {
                outputsSaid.setText (juce::String::fromUTF8 (found.error.c_str()), juce::dontSendNotification);
                resized();
                return;
            }

            auto doubts = 0;

            for (const auto& offer : found.outputs)
            {
                Row row;
                row.offer = offer;
                const auto pair = offer.outputs.size() == 2;
                doubts += offer.doubt ? 1 : 0;

                juce::String words;
                words << outputNumbers (offer.outputs) << "   " << juce::String::fromUTF8 (offer.name.c_str());

                row.label = std::make_unique<juce::Label>();
                row.label->setText (words, juce::dontSendNotification);
                row.label->setFont (Look::font (theme, 14.0f));
                row.label->setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
                row.label->setMinimumHorizontalScale (1.0f);
                row.label->setTooltip ("QLab's cue output" + juce::String (pair ? "s " : " ") + outputNumbers (offer.outputs)
                                       + ", on the interface output" + (pair ? "s" : "") + " of the same number");

                row.kind = std::make_unique<juce::ComboBox>();
                row.kind->addItemList (pair ? pairKinds : singleKinds, 1);
                row.proposed = offer.mix ? 0 : 1;

                const auto kept = pickedKinds.find (keyOf (offer));
                row.kind->setSelectedItemIndex (kept != pickedKinds.end() ? kept->second : row.proposed, juce::dontSendNotification);

                /*  ITS REASON, and a mark where the name leaves it open - the
                    word, not only the colour (PRD §4.8). */
                row.why = std::make_unique<juce::Label>();
                row.why->setText ((offer.doubt ? "(?) " : "") + juce::String::fromUTF8 (offer.why.c_str()), juce::dontSendNotification);
                row.why->setFont (Look::font (theme, 13.0f));
                row.why->setColour (juce::Label::textColourId, Look::colour (theme, offer.doubt ? "standby" : "ink-dim"));
                row.why->setTooltip (row.why->getText());
                row.why->setMinimumHorizontalScale (1.0f);     // cut short with "...", never squeezed: the tooltip has it whole

                outputRows.addAndMakeVisible (row.label.get());
                outputRows.addAndMakeVisible (row.kind.get());
                outputRows.addAndMakeVisible (row.why.get());
                outputs.push_back (std::move (row));
            }

            juce::String said;

            if (outputs.empty())
                said = "The lists ticked send no sound to an output.";
            else
                said << "What each output becomes" << (doubts == 0 ? juce::String (" - change any that is not right:")
                                                                     : " - check the " + juce::String (doubts) + " marked (?):");

            outputsSaid.setText (said, juce::dontSendNotification);
            outputsSaid.setColour (juce::Label::textColourId, Look::colour (theme, doubts > 0 ? "standby" : "ink"));
            resized();
        }

        /*  THE OUTPUTS AS THEY STAND, for the import: a pair split into two
            singles where somebody split it; the reason kept where nobody
            changed it. */
        std::vector<ImportOutput> chosenOutputs() const
        {
            std::vector<ImportOutput> out;

            for (const auto& row : outputs)
            {
                const auto index = row.kind->getSelectedItemIndex();
                auto one = row.offer;
                one.doubt = false;

                if (index != row.proposed)
                    one.why = "chosen at the import";

                if (one.outputs.size() == 2 && index >= 2)
                {
                    for (const auto output : row.offer.outputs)
                    {
                        auto half = one;
                        half.outputs = { output };
                        half.mix = index == 2;
                        out.push_back (half);
                    }

                    continue;
                }

                one.mix = index == 0;
                out.push_back (one);
            }

            return out;
        }

        /*  THE FILES LOOKED FOR AGAIN, in every folder added so far; what is
            said meanwhile, and the answer when it comes. */
        void lookAgain()
        {
            filesSaid.setText (searchFolders.empty() ? "Looking for the " + source + (source == "set" ? "'s sounds..." : "'s sounds and pictures...")
                                                     : "Looking in " + juce::String (searchFolders.size())
                                                       + (searchFolders.size() == 1 ? " folder..." : " folders..."),
                               juce::dontSendNotification);
            addFolderButton.setEnabled (false);

            findFiles (searchFolders, [safe = juce::Component::SafePointer<Content> (this)] (const ImportFiles& files)
            {
                if (safe != nullptr)
                    safe->showFiles (files);
            });
        }

        void showFiles (const ImportFiles& files)
        {
            addFolderButton.setEnabled (true);

            if (! files.error.empty())
            {
                filesSaid.setText (juce::String::fromUTF8 (files.error.c_str()), juce::dontSendNotification);
                return;
            }

            const auto missing = static_cast<int> (files.missing.size());

            if (files.total == 0)
                filesSaid.setText ("The " + source + " plays no file.", juce::dontSendNotification);
            else if (missing == 0)
                filesSaid.setText (files.total == 1 ? "Its one file was found." : "All " + juce::String (files.total)
                                                                                    + " of its files were found.",
                                   juce::dontSendNotification);
            else
                filesSaid.setText (juce::String (missing) + " of its " + juce::String (files.total) + " files "
                                   + (missing == 1 ? "was" : "were") + " not found - imported, they play nothing:",
                                   juce::dontSendNotification);

            filesSaid.setColour (juce::Label::textColourId, Look::colour (theme, missing > 0 ? "standby" : "ink"));

            juce::String lines;

            for (const auto& name : files.missing)
                lines << juce::String::fromUTF8 (name.c_str()) << "\n";

            for (const auto& folder : searchFolders)
                lines << "\n" << "Also looked in " << juce::String::fromUTF8 (folder.c_str());

            missingList.setText (lines.trimEnd(), false);
            missingList.setVisible (missing > 0 || ! searchFolders.empty());
            resized();
        }

        void chooseSearchFolder()
        {
            chooser = std::make_unique<juce::FileChooser> ("Choose a folder the missing files may be in", parent);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [safe = juce::Component::SafePointer<Content> (this)] (const juce::FileChooser& answered)
                                  {
                                      if (safe == nullptr || answered.getResult() == juce::File())
                                          return;

                                      const auto picked = answered.getResult().getFullPathName().toStdString();

                                      if (std::find (safe->searchFolders.begin(), safe->searchFolders.end(), picked)
                                            == safe->searchFolders.end())
                                          safe->searchFolders.push_back (picked);

                                      safe->lookAgain();

                                      if (safe->findOutputs)
                                          safe->askOutputs();
                                  });
        }

        void sayWhere()
        {
            folderLabel.setText (parent.getFullPathName() + juce::File::getSeparatorString(), juce::dontSendNotification);
        }

        void chooseFolder()
        {
            chooser = std::make_unique<juce::FileChooser> ("Choose the folder the show is made in", parent);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [safe = juce::Component::SafePointer<Content> (this)] (const juce::FileChooser& answered)
                                  {
                                      if (safe == nullptr || answered.getResult() == juce::File())
                                          return;

                                      safe->parent = answered.getResult();
                                      safe->sayWhere();
                                  });
        }

        struct Entry
        {
            int index = 0;
            std::unique_ptr<juce::ToggleButton> box;
        };

        const model::Theme& theme;
        juce::File parent;
        juce::Label intro;
        juce::Viewport viewport;
        juce::Component rows;
        std::vector<Entry> boxes;
        juce::Label where, folderLabel;
        juce::TextEditor nameBox;
        juce::TextButton allButton, noneButton, chooseButton, importButton, cancelButton;
        std::unique_ptr<juce::FileChooser> chooser;

        std::function<void (const std::vector<std::string>&, std::function<void (const ImportFiles&)>)> findFiles;
        std::vector<std::string> searchFolders;
        juce::Label filesSaid;
        juce::TextEditor missingList;
        juce::TextButton addFolderButton;

        /*  The outputs (§157): a row each, and what somebody picked by output. */
        struct Row
        {
            ImportOutput offer;
            int proposed = 0;
            std::unique_ptr<juce::Label> label;
            std::unique_ptr<juce::ComboBox> kind;
            std::unique_ptr<juce::Label> why;
        };

        std::function<void (const std::vector<int>&, const std::vector<std::string>&,
                            std::function<void (const ImportOutputs&)>)> findOutputs;
        const juce::String source;      ///< what is being imported, for the Files part's sentences: "set" or "workspace"
        juce::Label outputsSaid;
        juce::Viewport outputsView;
        juce::Component outputRows;
        std::vector<Row> outputs;
        std::map<std::string, int> pickedKinds;
    };

    //==========================================================================
    ImportWindow::ImportWindow (const model::Theme& theme, const juce::StringArray& sets, const ImportScenes& scenes,
                                const juce::File& parent, const juce::String& name, Actions actionsToUse)
        : DocumentWindow (scenes.title.empty() ? juce::String ("Import Ableton Live set") : juce::String::fromUTF8 (scenes.title.c_str()),
                          Look::colour (theme, "ground"), juce::DocumentWindow::closeButton),
          actions (std::move (actionsToUse))
    {
        content = std::make_unique<Content> (theme, sets, scenes, parent, name,
                                             [this] (const std::vector<int>& ticked, const juce::File& into,
                                                     const std::vector<std::string>& folders,
                                                     const std::vector<ImportOutput>& chosen)
                                             { if (actions.import) actions.import (ticked, into, folders, chosen); },
                                             [this] { if (actions.cancel) actions.cancel(); },
                                             actions.findFiles, actions.findOutputs);
        setUsingNativeTitleBar (true);
        setResizable (true, false);
        setResizeLimits (520, 360, 2400, 2000);
        setContentNonOwned (content.get(), true);
        centreWithSize (actions.findOutputs ? 860 : 760, actions.findOutputs ? 760 : 620);
    }

    ImportWindow::~ImportWindow()
    {
        clearContentComponent();
    }

    bool ImportWindow::keyPressed (const juce::KeyPress& key)
    {
        /*  ESC, SPACE, F8 AND F9 ARE THE SHOW'S HERE TOO, as in every window
            (audit 2026-12-26, B150; ShowKeys.h). */
        if (key != juce::KeyPress (juce::KeyPress::escapeKey))
            return showKeys::pass (key);

        if (actions.panic)
            actions.panic();

        return true;
    }

    void ImportWindow::closeButtonPressed()
    {
        if (actions.cancel)
            actions.cancel();
    }
}

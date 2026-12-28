/* Go.dot — Copyright (C) 2026 Pierre-Olivier Boulant
   SPDX-License-Identifier: GPL-3.0-or-later */

/*
    WHAT IS BEING TYPED, WRITTEN BEFORE A SAVE (proofread 2026-12-28, 09-window W1
    and W10): each kind of box, its words passed to its own reader and the box left
    open. Nothing here has the keyboard: a label is found by its editor being open,
    which is what the window asks too. The boxes found by the keyboard alone -
    notes, a text cue's words, a patch's box - are as they were (RunPaneUiTests).

    AND NO SAVE SHUTS ONE (second reading 2026-12-28): with the box gone the keys are
    the window's, and the next Space typed is GO.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/client/model/Foot.h>
#include <wfg/client/model/Inspector.h>
#include <wfg/client/model/OscMessages.h>
#include <wfg/client/model/SettingsPages.h>
#include <wfg/client/model/ShowModel.h>
#include <wfg/client/model/Theme.h>
#include <wfg/client/ui/ChannelsPanelComponent.h>
#include <wfg/client/ui/CueListComponent.h>
#include <wfg/client/ui/DynPanelComponent.h>
#include <wfg/client/ui/EqPanelComponent.h>
#include <wfg/client/ui/InspectorComponent.h>
#include <wfg/client/ui/OscGridWindow.h>
#include <wfg/client/ui/PicturePanelComponent.h>
#include <wfg/client/ui/RangeTableComponent.h>
#include <wfg/client/ui/Shell.h>
#include <wfg/client/ui/ShowSettingsWindow.h>
#include <wfg/client/ui/TypedBox.h>

#include <wfg/engine/Engine.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/ParameterTree.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

using namespace wfg::client;

namespace wfg::test
{
    void pumpWindowMessages (int milliseconds);     // UiPump.cpp
}

namespace
{
    using Writes = std::vector<std::pair<std::string, std::string>>;

    //  The first component of a kind, however deep, that answers yes.
    template <typename Kind>
    Kind* findUnder (juce::Component& root, const std::function<bool (Kind&)>& isIt)
    {
        for (auto* child : root.getChildren())
        {
            if (auto* found = dynamic_cast<Kind*> (child); found != nullptr && isIt (*found))
                return found;

            if (auto* found = findUnder<Kind> (*child, isIt))
                return found;
        }

        return nullptr;
    }

    juce::Label* labelSaying (juce::Component& root, const juce::String& words)
    {
        return findUnder<juce::Label> (root, [&words] (juce::Label& label) { return label.getText() == words; });
    }

    juce::MouseEvent pressOn (juce::Component& on, juce::Point<float> at, int clicks)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at,
                                 juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                                 juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                                 &on, &on, now, at, now, clicks, false);
    }
}

TEST_CASE ("typed box: a save writes the inspector's half-typed number and leaves its box open where it was (proofread 2026-12-28, 09-window W10)")
{
    Writes written;
    ui::InspectorComponent::Actions actions;
    actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

    ui::Shell shell (model::Theme {}, {}, {}, {}, actions, {}, {}, {}, {});
    shell.setSize (1200, 800);

    const auto field = [] (const char* name, const char* tags, const char* value)
    {
        model::Field made;
        made.address = std::string ("/godot/cue/CUE00001/") + name;
        made.name = name;
        made.label = name;
        made.typeTags = tags;
        made.value = value;
        made.writable = true;
        return made;
    };

    model::Inspection inspection;
    inspection.cueId = "CUE00001";
    inspection.cueName = "The bed";
    inspection.kind = "media";
    inspection.count = 1;
    inspection.blocks.push_back ({ "what it is", { field ("name", "s", "The bed"), field ("level", "d", "-12") } });
    shell.inspector.show (inspection);

    auto* level = labelSaying (shell.inspector, "-12");
    REQUIRE (level != nullptr);

    //  Nothing open, and a box opened and not typed in: nothing is written, and the box stays.
    CHECK_FALSE (ui::typedBox::typing());
    shell.commitTyping();
    level->showEditor();
    CHECK (ui::typedBox::openLabel() == level);
    CHECK (ui::typedBox::typing());
    shell.commitTyping();
    CHECK (written.empty());
    REQUIRE (level->isBeingEdited());

    //  Half typed, the caret after the comma.
    level->getCurrentTextEditor()->setText ("-3,5", false);
    level->getCurrentTextEditor()->setHighlightedRegion ({ 3, 3 });
    shell.commitTyping();
    CHECK (written == Writes { { "/godot/cue/CUE00001/level", "-3.5" } });
    REQUIRE (level->isBeingEdited());
    CHECK (level->getCurrentTextEditor()->getText() == "-3,5");
    CHECK (level->getCurrentTextEditor()->getCaretPosition() == 3);
    CHECK (level->getCurrentTextEditor()->getHighlightedRegion().isEmpty());

    //  Saved again with nothing more typed: said once.
    shell.commitTyping();
    CHECK (written.size() == 1u);

    //  The number arrives, the box on the master dial: it is the one written, and shuts nothing.
    shell.inspector.showDial ("/godot/cue/CUE00001/level");
    inspection.blocks[0].fields[1].value = "-3.5";
    shell.inspector.show (inspection);
    CHECK (level->isBeingEdited());

    //  The dial turned after that: the box follows it, as it always has.
    inspection.blocks[0].fields[1].value = "-3";
    shell.inspector.show (inspection);
    CHECK_FALSE (level->isBeingEdited());
    CHECK (level->getText() == "-3");
    CHECK (written.size() == 1u);
}

TEST_CASE ("typed box: words a reader refuses are gone from the box, and one put away with its words comes back or is not written")
{
    /*  As Return leaves each: what stands in a box after a save is what it took. */
    juce::StringArray read;

    juce::Label count;
    count.setText ("3", juce::dontSendNotification);
    count.onTextChange = [&]
    {
        read.add (count.getText());

        if (! count.getText().containsOnly ("0123456789"))
            count.setText ("3", juce::dontSendNotification);
    };

    count.showEditor();
    count.getCurrentTextEditor()->setText ("three", false);
    ui::typedBox::write (count);
    CHECK (read == juce::StringArray { "three" });
    REQUIRE (count.isBeingEdited());
    CHECK (count.getCurrentTextEditor()->getText() == "3");

    //  What it says now is what it holds: nothing more to write.
    ui::typedBox::write (count);
    CHECK (read.size() == 1);
    count.hideEditor (true);

    //  A cell of a table in Show settings, whose label is laid over it while it is typed in.
    ui::typedBox::CellLabel cell;
    juce::String over = "OUT00001";
    juce::StringArray taken;
    cell.setText ("Front", juce::dontSendNotification);
    cell.onEditorHide = [&]
    {
        if (over.isNotEmpty() && ! cell.untouched())
            taken.add (over + " " + cell.getText());

        over.clear();
        cell.setVisible (false);
    };

    //  Nobody says how it is put back: open still, and unwritten.
    cell.showEditor();
    cell.getCurrentTextEditor()->setText ("Cyclo", false);
    ui::typedBox::write (cell);
    CHECK (taken.isEmpty());
    REQUIRE (cell.isBeingEdited());
    CHECK (cell.getCurrentTextEditor()->getText() == "Cyclo");

    //  Said: written, and open over the same cell, the caret where it was.
    cell.stay = [&] { return [&over, was = over] { over = was; }; };
    cell.getCurrentTextEditor()->setHighlightedRegion ({ 2, 2 });
    ui::typedBox::write (cell);
    CHECK (taken == juce::StringArray { "OUT00001 Cyclo" });
    REQUIRE (cell.isBeingEdited());
    CHECK (cell.isVisible());
    CHECK (over == "OUT00001");
    CHECK (cell.getCurrentTextEditor()->getText() == "Cyclo");
    CHECK (cell.getCurrentTextEditor()->getCaretPosition() == 2);

    //  Left as it was saved, nothing more; and put away.
    static_cast<juce::Component&> (cell).inputAttemptWhenModal();
    CHECK (taken.size() == 1);
    CHECK_FALSE (cell.isVisible());
}

TEST_CASE ("typed box: in every table of Show settings a save writes the open cell and leaves it open over the same row (second reading 2026-12-28)")
{
    struct Table
    {
        const char* page;
        std::function<std::string (wfg::doc::ShowDocument&)> make;      // one row, and the address its cell is written to
        float x = 60.0f;                                                // where that cell is along the row
        bool twice = false;                                             // opened by a double click
    };

    const auto named = [] (const char* owner, const wfg::doc::EditResult& made, const char* cell = "name")
    {
        REQUIRE (made.ok);
        return std::string ("/godot/") + owner + "/" + made.id + "/" + cell;
    };

    namespace page = model::settingsPages;
    using Show = wfg::doc::ShowDocument;

    const std::vector<Table> tables {
        { page::outputs,   [&named] (Show& show) { return named ("bus", show.createBus ("direct", 1)); } },
        { page::inputs,    [&named] (Show& show) { return named ("input", show.createInput (1)); } },
        { page::midi,      [&named] (Show& show) { return named ("port", show.createPort ("Lights")); } },
        { page::serial,    [&named] (Show& show) { return named ("serial", show.createSerial ("Arduino")); } },
        { page::bindings,  [&named] (Show& show) { return named ("binding", show.createBinding ({}), "target"); }, 8.0f + 160.0f + 260.0f + 20.0f },
        { page::network,   [&named] (Show& show) { return named ("mount", show.createMount ("/desk", ""), "prefix"); } },
        { page::surfaces,  [&named] (Show& show) { return named ("dca", show.createDca ("Band")); } },
        { page::rack,      [&named] (Show& show) { return named ("slot", show.createRackChannel ("mono")); }, 60.0f, true },
        { page::video,     [&named] (Show& show) { return named ("canvas", show.createCanvas ("Wall")); } },
        { page::templates, [&named] (Show& show)
                           {
                               const auto list = show.createList ("Main");
                               const auto cue = show.createCue (list.id, 0, "media", "Voice");
                               return named ("cueTemplate", show.createCueTemplate ("Voice", cue.id));
                           } },
    };

    for (const auto& table : tables)
    {
        INFO (std::string (table.page));

        wfg::doc::ShowDocument document;
        wfg::Engine engine;
        wfg::cue::RunTable runs;
        wfg::tree::MountTable mounts;
        wfg::tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
        wfg::tree::EngineState state;
        const model::Theme theme;

        const auto address = table.make (document);
        parameters.markStale();

        std::vector<wfg::Event> sent;
        ui::ShowSettingsWindow window (theme, *parameters.publish (0, state), [&sent] (wfg::Event event) { sent.push_back (std::move (event)); });
        window.setSize (1400, 800);

        auto* tabs = findUnder<juce::TabbedComponent> (window, [] (juce::TabbedComponent&) { return true; });
        REQUIRE (tabs != nullptr);
        REQUIRE (tabs->getTabNames().contains (table.page));
        tabs->setCurrentTabIndex (tabs->getTabNames().indexOf (table.page));

        auto* list = findUnder<juce::ListBox> (*tabs->getCurrentContentComponent(), [] (juce::ListBox& one)
                                               { return one.getListBoxModel() != nullptr && one.getListBoxModel()->getNumRows() == 1; });
        REQUIRE (list != nullptr);

        const auto press = pressOn (*list, { table.x, 10.0f }, table.twice ? 2 : 1);

        if (table.twice)
            list->getListBoxModel()->listBoxItemDoubleClicked (0, press);
        else
            list->getListBoxModel()->listBoxItemClicked (0, press);

        auto* cell = ui::typedBox::openLabel();
        REQUIRE (cell != nullptr);
        sent.clear();

        const auto writes = [&sent, &address]
        {
            juce::StringArray out;

            for (const auto& event : sent)
                if (event.command == "node.set" && event.args.size() == 2 && event.args[0].getString() == address)
                    out.add (juce::String (event.args[1].getString()));

            return out;
        };

        //  In the middle of a word.
        cell->getCurrentTextEditor()->setText ("Rai", false);
        cell->getCurrentTextEditor()->setHighlightedRegion ({ 3, 3 });
        ui::typedBox::write (*cell);

        std::string said;

        for (const auto& event : sent)
            said += event.command + " " + (event.args.empty() ? std::string() : event.args[0].getString()) + "; ";

        INFO (address << " wanted; sent: " << said);
        CHECK (writes() == juce::StringArray { "Rai" });
        REQUIRE (ui::typedBox::openLabel() == cell);
        CHECK (cell->isVisible());
        CHECK (cell->getCurrentTextEditor()->getText() == "Rai");
        CHECK (cell->getCurrentTextEditor()->getCaretPosition() == 3);

        //  The key held down, or pressed again: said once.
        ui::typedBox::write (*cell);
        CHECK (writes().size() == 1);

        //  The rest of it, on the same row; then the cell left as it stands.
        cell->getCurrentTextEditor()->setText ("Rain", false);
        ui::typedBox::write (*cell);
        CHECK (writes() == juce::StringArray { "Rai", "Rain" });
        static_cast<juce::Component&> (*cell).inputAttemptWhenModal();
        CHECK (ui::typedBox::openLabel() == nullptr);
        CHECK (writes().size() == 2);
    }
}

TEST_CASE ("typed box: a cell of the messages' grid is written by a save and stays open (second reading 2026-12-28)")
{
    Writes written;
    ui::OscGridWindow::Actions actions;
    actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

    ui::OscGridWindow window (model::Theme {}, actions);

    const auto readingOf = [] (const char* payload)
    {
        const auto row = [] (const std::string& id, const std::string& address, const std::string& value)
        {
            model::OscMessageRow made;
            made.id = id;
            made.base = id.empty() ? std::string ("/godot/cue/OSC00001/") : "/godot/message/" + id + "/";
            made.address = address;
            made.value = "f:" + value;

            model::OscArgument arg;
            arg.tag = 'f';
            arg.payload = value;
            arg.number = true;
            made.args.push_back (arg);
            return made;
        };

        model::OscMessagesReading reading;
        reading.cueId = "OSC00001";
        reading.rows = { row ({}, "/wfs/input/1/positionX", payload), row ("MSG00001", "/wfs/input/2/positionX", "1") };
        return reading;
    };

    window.show (readingOf ("0.5"), "Snapshot");

    auto& grid = window.gridViewForTest();
    grid.mouseDoubleClick (pressOn (grid, window.cellBoundsForTest (0, 0, 0).getCentre().toFloat(), 2));

    auto* box = findUnder<juce::TextEditor> (grid, [] (juce::TextEditor&) { return true; });
    REQUIRE (box != nullptr);
    auto* own = dynamic_cast<ui::typedBox::StaysOpen*> (box);
    REQUIRE (own != nullptr);

    //  Not its type: said, unwritten, and still there to be put right.
    box->setText ("loud", false);
    own->writeAndStay();
    CHECK (written.empty());
    CHECK (window.statusForTest().contains ("loud"));
    CHECK (box->getParentComponent() == &grid);

    box->setText ("0.75", false);
    own->writeAndStay();
    own->writeAndStay();
    CHECK (written == Writes { { "/godot/cue/OSC00001/value", "f:0.75" } });
    CHECK (box->getParentComponent() == &grid);
    CHECK (box->getText() == "0.75");

    //  The show's answer leaves it, and Return after it has nothing left to write.
    window.show (readingOf ("0.75"), "Snapshot");
    CHECK (box->getParentComponent() == &grid);
    CHECK (box->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    CHECK (box->getParentComponent() == nullptr);
    CHECK (written.size() == 1u);

    //  Put back to what it was before the save, it is written again.
    window.show (readingOf ("0.75"), "Snapshot");
    grid.mouseDoubleClick (pressOn (grid, window.cellBoundsForTest (0, 0, 0).getCentre().toFloat(), 2));
    box->setText ("1", false);
    own->writeAndStay();
    box->setText ("0.75", false);
    CHECK (box->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    REQUIRE (written.size() == 3u);
    CHECK (written.back().second == "f:0.75");
}

TEST_CASE ("typed box: the save key held in another window's box writes the same words once, and the polyphony only when it changed (second reading 2026-12-28)")
{
    ui::Shell shell (model::Theme {}, {}, {}, {}, {}, {}, {}, {}, {});

    auto left = 0;
    juce::TextEditor box;
    box.onFocusLost = [&left] { ++left; };

    //  Refused or not answered yet, it is the same words: once, however long the key is held.
    box.setText ("999", false);
    shell.writeBox (box);
    shell.writeBox (box);
    shell.writeBox (box);
    CHECK (left == 1);

    box.setText ("99", false);
    shell.writeBox (box);
    CHECK (left == 2);

    //  The keyboard gone and back: the next save writes it, whatever it holds.
    shell.globalFocusChanged (nullptr);
    shell.writeBox (box);
    CHECK (left == 3);

    //  THE POLYPHONY, which was written each time it was asked, changed or not.
    wfg::doc::ShowDocument document;
    wfg::Engine engine;
    wfg::cue::RunTable runs;
    wfg::tree::MountTable mounts;
    wfg::tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
    wfg::tree::EngineState state;
    const model::Theme theme;
    REQUIRE (document.setAttribute ("/godot/audio/tracks", "12").ok);
    parameters.markStale();

    std::vector<wfg::Event> sent;
    ui::ShowSettingsWindow window (theme, *parameters.publish (0, state), [&sent] (wfg::Event event) { sent.push_back (std::move (event)); });
    window.setSize (1400, 800);

    auto* tabs = findUnder<juce::TabbedComponent> (window, [] (juce::TabbedComponent&) { return true; });
    REQUIRE (tabs != nullptr);
    tabs->setCurrentTabIndex (tabs->getTabNames().indexOf (model::settingsPages::outputs));

    auto* polyphony = findUnder<juce::TextEditor> (*tabs->getCurrentContentComponent(), [] (juce::TextEditor& one) { return one.getText() == "12"; });
    REQUIRE (polyphony != nullptr);
    REQUIRE (polyphony->onFocusLost != nullptr);

    sent.clear();
    polyphony->onFocusLost();
    CHECK (sent.empty());

    polyphony->setText ("16", false);
    polyphony->onFocusLost();
    REQUIRE (sent.size() == 1u);
    CHECK (sent.back().args[1].getString() == "16");
}

TEST_CASE ("typed box: a number whose box is open is not shut by the answer to what a save wrote from it, and gives way to anybody else (second reading 2026-12-28)")
{
    //  What is typed in the open box, saved.
    const auto save = [] (juce::Label& label, const char* words)
    {
        label.showEditor();
        label.getCurrentTextEditor()->setText (words, false);
        ui::typedBox::write (label);
    };

    const auto boxOf = [] (juce::Slider& slider)
    {
        auto* label = findUnder<juce::Label> (slider, [] (juce::Label&) { return true; });
        REQUIRE (label != nullptr);
        return label;
    };

    SUBCASE ("the equaliser on the master dial, typed with a comma and with a unit")
    {
        Writes written;
        ui::EqPanelComponent::Actions actions;
        actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

        ui::EqPanelComponent panel (model::Theme {}, actions);
        panel.setSize (720, 220);

        model::FootReading reading;
        reading.subject = { model::Subject::Kind::eq, "CUE00001" };
        reading.cueKind = "media";
        reading.eq.present = true;
        reading.eq.settings.band[1] = { wfg::audio::EqSettings::Shape::peak, 1000.0f, 6.0f, 1.0f };
        panel.show (reading);

        auto* gain = labelSaying (panel, "6");
        auto* frequency = labelSaying (panel, "1000");
        REQUIRE (gain != nullptr);
        REQUIRE (frequency != nullptr);

        panel.showDial ("/godot/cue/CUE00001/eqB2Gain");
        save (*gain, "-3,5");
        REQUIRE (written.size() == 1u);
        CHECK (written.back() == std::pair<std::string, std::string> { "/godot/cue/CUE00001/eqB2Gain", "-3.5" });

        //  A pass before the show has answered, then the answer, then a pass of nothing new.
        panel.show (reading);
        CHECK (gain->isBeingEdited());
        reading.eq.settings.band[1].gain = -3.5f;
        panel.show (reading);
        panel.show (reading);
        REQUIRE (gain->isBeingEdited());
        CHECK (gain->getCurrentTextEditor()->getText() == "-3,5");

        //  The dial turned: the box follows it, as it always has.
        reading.eq.settings.band[1].gain = -3.0f;
        panel.show (reading);
        CHECK_FALSE (gain->isBeingEdited());
        CHECK (gain->getText() == "-3");

        panel.showDial ("/godot/cue/CUE00001/eqB2Freq");
        save (*frequency, "2.5 kHz");
        panel.show (reading);
        CHECK (frequency->isBeingEdited());
        reading.eq.settings.band[1].freq = 2500.0f;
        panel.show (reading);
        CHECK (frequency->isBeingEdited());
        frequency->hideEditor (true);
        CHECK (written.size() == 2u);
    }

    SUBCASE ("a dynamics number, and one undone after Return")
    {
        Writes written;
        ui::DynPanelComponent::Actions actions;
        actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

        ui::DynPanelComponent panel (model::Theme {}, actions);
        panel.setSize (1400, 240);

        model::FootReading reading;
        reading.subject = { model::Subject::Kind::dyn, "CUE00001" };
        reading.cueKind = "media";
        reading.dyn.present = true;
        reading.dyn.base = "/godot/cue/CUE00001/";
        reading.dyn.settings.on = true;
        reading.dyn.settings.thresholdDb = -24.0f;
        panel.show (reading);

        auto* knob = panel.knobFor ("dynThreshold");
        REQUIRE (knob != nullptr);
        auto* box = boxOf (*knob);

        save (*box, "-20,5");
        REQUIRE (written.size() == 1u);
        panel.show (reading);
        CHECK (box->isBeingEdited());
        reading.dyn.settings.thresholdDb = -20.5f;
        panel.show (reading);
        CHECK (box->isBeingEdited());

        //  Left, and taken back by an undo: the number on the screen goes with it.
        box->hideEditor (true);
        panel.show (reading);
        reading.dyn.settings.thresholdDb = -24.0f;
        panel.show (reading);
        CHECK (knob->getValue() == doctest::Approx (-24.0));

        //  Typed, Return, then refused: the show's own is back on the next pass, not the one typed.
        box->showEditor();
        box->getCurrentTextEditor()->setText ("-10", false);
        static_cast<juce::Component&> (*box).inputAttemptWhenModal();
        CHECK (knob->getValue() == doctest::Approx (-10.0));
        panel.show (reading);
        CHECK (knob->getValue() == doctest::Approx (-24.0));
    }

    SUBCASE ("the matrix output a cue starts at")
    {
        Writes written;
        ui::ChannelsPanelComponent::Actions actions;
        actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

        ui::ChannelsPanelComponent panel (model::Theme {}, actions);
        panel.setSize (1200, 260);

        model::FootReading reading;
        reading.channels.valid = true;
        reading.channels.cueId = "CUE00001";
        reading.channels.way = "matrix";
        reading.channels.fileChannels = 2;
        reading.channels.matrixOutputs = 16;
        reading.channels.matrixStart = 3;
        panel.show (reading);

        auto* box = boxOf (panel.startBar());
        save (*box, "5");
        REQUIRE (written.size() == 1u);
        CHECK (written.back() == std::pair<std::string, std::string> { "/godot/cue/CUE00001/matrixStart", "5" });
        panel.show (reading);
        CHECK (box->isBeingEdited());
        reading.channels.matrixStart = 5;
        panel.show (reading);
        CHECK (box->isBeingEdited());

        box->hideEditor (true);
        reading.channels.matrixStart = 3;
        panel.show (reading);
        CHECK (panel.startBar().getValue() == doctest::Approx (3.0));
    }

    SUBCASE ("a picture's number, whose last digits come back others")
    {
        Writes written;
        ui::PicturePanelComponent::Actions actions;
        actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

        ui::PicturePanelComponent panel (model::Theme {}, actions);
        panel.setSize (960, 230);

        model::FootReading reading;
        reading.subject = { model::Subject::Kind::picture, "CUE00001" };
        reading.cueKind = "video";
        reading.picture.cueId = "CUE00001";
        reading.picture.source = "picture";
        reading.picture.canvas = "CANVAS01";
        reading.picture.rotation = 33.0;
        panel.show (reading, nullptr);

        auto* turn = findUnder<juce::Slider> (panel, [] (juce::Slider& one) { return one.getValue() > 32.9 && one.getValue() < 33.1; });
        REQUIRE (turn != nullptr);
        auto* box = boxOf (*turn);

        save (*box, "12.3");
        REQUIRE (written.size() == 1u);
        CHECK (written.back() == std::pair<std::string, std::string> { "/godot/cue/CUE00001/rotation", "12.3" });
        panel.show (reading, nullptr);
        CHECK (box->isBeingEdited());
        reading.picture.rotation = 12.3;
        panel.show (reading, nullptr);
        CHECK (box->isBeingEdited());

        box->hideEditor (true);
        panel.show (reading, nullptr);
        CHECK (turn->getValue() == doctest::Approx (12.3));
    }

    SUBCASE ("a time in the inspector, typed as a clock and on the dial")
    {
        Writes written;
        ui::InspectorComponent::Actions actions;
        actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

        ui::InspectorComponent inspector (model::Theme {}, actions);
        inspector.setSize (320, 240);

        model::Field wait;
        wait.address = "/godot/cue/CUE00001/preWait";
        wait.name = wait.label = "preWait";
        wait.typeTags = "d";
        wait.unit = "s";
        wait.value = "7";
        wait.writable = true;

        model::Inspection inspection;
        inspection.cueId = "CUE00001";
        inspection.kind = "media";
        inspection.count = 1;
        inspection.blocks.push_back ({ "when", { wait } });
        inspector.show (inspection);
        inspector.showDial (wait.address);

        auto* box = labelSaying (inspector, "7");
        REQUIRE (box != nullptr);
        save (*box, "1:30");
        CHECK (written == Writes { { "/godot/cue/CUE00001/preWait", "90" } });

        inspector.show (inspection);
        CHECK (box->isBeingEdited());
        inspection.blocks[0].fields[0].value = "90";
        inspector.show (inspection);
        CHECK (box->isBeingEdited());

        inspection.blocks[0].fields[0].value = "91";
        inspector.show (inspection);
        CHECK_FALSE (box->isBeingEdited());
    }

    SUBCASE ("the number of times a cue loops, in the inspector and on the dial")
    {
        Writes written;
        ui::InspectorComponent::Actions actions;
        actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

        ui::InspectorComponent inspector (model::Theme {}, actions);
        inspector.setSize (320, 240);

        model::Field loops;
        loops.address = "/godot/cue/CUE00001/loops";
        loops.name = loops.label = "loops";
        loops.typeTags = "i";
        loops.control = model::Control::loopCount;
        loops.value = "3";
        loops.writable = true;

        model::Inspection inspection;
        inspection.cueId = "CUE00001";
        inspection.kind = "group";
        inspection.count = 1;
        inspection.blocks.push_back ({ "round", { loops } });
        inspector.show (inspection);
        inspector.showDial (loops.address);

        auto* box = labelSaying (inspector, "3");
        REQUIRE (box != nullptr);
        save (*box, "5");
        CHECK (written == Writes { { "/godot/cue/CUE00001/loops", "5" } });

        inspection.blocks[0].fields[0].value = "5";
        inspector.show (inspection);
        CHECK (box->isBeingEdited());
    }
}

TEST_CASE ("typed box: a box in a panel built again under it is open after it, with what was typed and what was written (second reading 2026-12-28)")
{
    SUBCASE ("the inspector, a row come from somewhere")
    {
        Writes written;
        ui::InspectorComponent::Actions actions;
        actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

        ui::InspectorComponent inspector (model::Theme {}, actions);
        inspector.setSize (320, 400);

        const auto field = [] (const char* name, const char* value)
        {
            model::Field made;
            made.address = std::string ("/godot/cue/CUE00001/") + name;
            made.name = made.label = name;
            made.typeTags = "s";
            made.value = value;
            made.writable = true;
            return made;
        };

        model::Inspection inspection;
        inspection.cueId = "CUE00001";
        inspection.kind = "osc";
        inspection.count = 1;
        inspection.blocks.push_back ({ "what it is", { field ("name", "Fly"), field ("address", "/desk") } });
        inspector.show (inspection);

        auto* box = labelSaying (inspector, "/desk");
        REQUIRE (box != nullptr);
        box->showEditor();
        box->getCurrentTextEditor()->setText ("/desk/ch", false);
        ui::typedBox::write (*box);
        REQUIRE (written.size() == 1u);

        //  A letter more, and the write has brought a row.
        ui::typedBox::openLabel()->getCurrentTextEditor()->setText ("/desk/ch/", false);
        inspection.blocks[0].fields[1].value = "/desk/ch";
        inspection.blocks[0].fields.insert (inspection.blocks[0].fields.begin(), field ("value", "1"));
        inspector.show (inspection);

        auto* again = ui::typedBox::openLabel();
        REQUIRE (again != nullptr);
        CHECK (inspector.isParentOf (again));
        CHECK (again->getText() == "/desk/ch");
        CHECK (again->getCurrentTextEditor()->getText() == "/desk/ch/");

        static_cast<juce::Component&> (*again).inputAttemptWhenModal();
        REQUIRE (written.size() == 2u);
        CHECK (written.back() == std::pair<std::string, std::string> { "/godot/cue/CUE00001/address", "/desk/ch/" });

        //  Another cue's rows are another matter: no box of the last one's is opened there.
        labelSaying (inspector, "Fly")->showEditor();
        inspection.cueId = "CUE00002";
        inspection.blocks[0].fields.pop_back();
        inspector.show (inspection);
        CHECK (ui::typedBox::openLabel() == nullptr);
    }

    SUBCASE ("the whole file's row, which becomes a range's")
    {
        Writes written;
        juce::StringArray made;
        ui::RangeTableComponent::Actions actions;
        actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
        actions.createRange = [&made] (const std::string& cueId, double, double) { made.add (cueId); };

        ui::RangeTableComponent table (model::Theme {}, actions);
        table.setSize (table.wantedWidth(), 160);

        model::FootReading reading;
        reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
        reading.cueKind = "media";
        reading.file = "bed.wav";
        reading.fileLength = 30.0;
        table.show (reading);
        CHECK_FALSE (table.stillWriting());

        auto* name = labelSaying (table, "whole file");
        REQUIRE (name != nullptr);
        name->showEditor();
        name->getCurrentTextEditor()->setText ("Verse", false);
        ui::typedBox::write (*name);

        //  The range first, the name once it is there: a save waits for the two.
        CHECK (made == juce::StringArray { "CUE00001" });
        CHECK (written.empty());
        CHECK (table.stillWriting());

        reading.ranges = { { "RNG00001", "", 0.0, 30.0, 1, 0 } };
        table.show (reading);
        CHECK (written == Writes { { model::rangeAddress ("RNG00001", "name"), "Verse" } });
        CHECK_FALSE (table.stillWriting());

        auto* again = ui::typedBox::openLabel();
        REQUIRE (again != nullptr);
        CHECK (table.isParentOf (again));
        CHECK (again->getCurrentTextEditor()->getText() == "Verse");

        static_cast<juce::Component&> (*again).inputAttemptWhenModal();
        CHECK (written.size() == 1u);
    }
}

TEST_CASE ("typed box: a slider's text and a menu that takes typing are written too, the menu's before anything posted after it")
{
    juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    slider.setSize (200, 24);
    slider.setRange (0.0, 10.0, 0.0);
    slider.setNumDecimalPlacesToDisplay (1);

    auto turned = 0;
    slider.onValueChange = [&turned] { ++turned; };

    auto* text = findUnder<juce::Label> (slider, [] (juce::Label&) { return true; });
    REQUIRE (text != nullptr);
    text->showEditor();
    text->getCurrentTextEditor()->setText ("7.5", false);
    ui::typedBox::write (*text);
    CHECK (turned == 1);
    CHECK (slider.getValue() == doctest::Approx (7.5));
    REQUIRE (text->isBeingEdited());
    CHECK (text->getCurrentTextEditor()->getText() == "7.5");
    text->hideEditor (true);

    /*  THE MENU SAYS SO BY A MESSAGE OF ITS OWN, which is why the window posts its
        save and does not send it: the save has to come after the words. */
    juce::StringArray heard;
    juce::ComboBox menu;
    menu.setSize (200, 24);
    menu.addItem ("1", 1);
    menu.setEditableText (true);
    menu.onChange = [&] { heard.add (menu.getText()); };

    auto* typed = findUnder<juce::Label> (menu, [] (juce::Label&) { return true; });
    REQUIRE (typed != nullptr);
    typed->showEditor();
    typed->getCurrentTextEditor()->setText ("12", false);
    ui::typedBox::write (*typed);
    juce::MessageManager::callAsync ([&heard] { heard.add ("the save"); });

    wfg::test::pumpWindowMessages (0);
    CHECK (heard == juce::StringArray { "12", "the save" });
    CHECK (typed->isBeingEdited());
    typed->hideEditor (true);
}

TEST_CASE ("typed box: a cell open in the cue list is written by a save and stays open, and its letting go writes nothing more (proofread 2026-12-28, 09-window W10)")
{
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto sound = document.createCue (list.id, 0, "memo", "Thunder").id;

    wfg::Engine engine;
    wfg::cue::RunTable runs;
    wfg::tree::MountTable mounts;
    wfg::tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
    parameters.markStale();
    wfg::tree::EngineState state;
    const auto snapshot = parameters.publish (0, state);
    REQUIRE (snapshot != nullptr);

    model::ShowModel show;
    REQUIRE (show.refresh (*snapshot, list.id));

    auto row = -1;

    for (std::size_t at = 0; at < show.rows().size(); ++at)
        if (show.rows()[at].id == sound && show.rows()[at].rowKind == model::RowKind::cue)
            row = static_cast<int> (at);

    REQUIRE (row >= 0);

    Writes written;
    ui::CueListComponent::Actions actions;
    actions.setValue = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

    ui::CueListComponent cues (model::Theme {}, actions);
    cues.setSize (900, 200);
    cues.show (show, {}, {});

    auto* box = findUnder<juce::ListBox> (cues, [] (juce::ListBox&) { return true; });
    REQUIRE (box != nullptr);

    //  The name's cell, found along the row by the words its box opens with.
    juce::TextEditor* editor = nullptr;

    for (auto x = 40.0f; x < 860.0f && editor == nullptr; x += 20.0f)
    {
        box->getListBoxModel()->listBoxItemDoubleClicked (row, pressOn (*box, { x, 4.0f }, 2));
        editor = findUnder<juce::TextEditor> (cues, [] (juce::TextEditor& one) { return one.isVisible() && one.getText() == "Thunder"; });
    }

    REQUIRE (editor != nullptr);
    CHECK (written.empty());

    editor->setText ("Rain", false);
    cues.commitTyping();
    CHECK (written == Writes { { "/godot/cue/" + sound + "/name", "Rain" } });
    CHECK (editor->isVisible());
    CHECK (editor->getText() == "Rain");

    cues.commitTyping();
    CHECK (written.size() == 1u);

    //  Return after it shuts the cell, and has nothing left to say.
    REQUIRE (editor->onReturnKey != nullptr);
    editor->onReturnKey();
    CHECK_FALSE (editor->isVisible());
    CHECK (written.size() == 1u);
}

TEST_CASE ("typed box: a level open in the channels' grid is written by a save and stays open, and what is no level is put back")
{
    Writes written;
    juce::StringArray said;
    ui::ChannelsPanelComponent::Actions actions;
    actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.say = [&said] (const juce::String& words) { said.add (words); };

    ui::ChannelsPanelComponent panel (model::Theme {}, actions);
    panel.setSize (1200, 260);

    model::FootReading reading;
    reading.channels.valid = true;
    reading.channels.cueId = "CUE00001";
    reading.channels.way = "mixdown";
    reading.channels.fileChannels = 2;
    reading.channels.width = 2;
    reading.channels.laidOut = true;

    for (const auto* name : { "L", "R" })
    {
        model::ChannelRow row;
        row.label = name;
        row.left = 1.0;
        row.right = 1.0;
        reading.channels.rows.push_back (row);
    }

    panel.show (reading);

    auto* grid = findUnder<juce::Component> (panel, [] (juce::Component& one)
    {
        auto* tips = dynamic_cast<juce::SettableTooltipClient*> (&one);
        return tips != nullptr && tips->getTooltip().startsWith ("Click a level to type it");
    });
    REQUIRE (grid != nullptr);

    for (auto y = 30.0f; y < 120.0f && ui::typedBox::openLabel() == nullptr; y += 6.0f)
        grid->mouseDown (pressOn (*grid, { 90.0f, y }, 1));

    auto* cell = ui::typedBox::openLabel();
    REQUIRE (cell != nullptr);
    CHECK (cell->getText() == "0");

    cell->getCurrentTextEditor()->setText ("-6", false);
    panel.commitTyping();
    REQUIRE (written.size() == 1u);
    CHECK (written[0].first == "/godot/cue/CUE00001/mixdown");
    REQUIRE (cell->isBeingEdited());
    CHECK (cell->getCurrentTextEditor()->getText() == "-6");

    panel.commitTyping();
    CHECK (written.size() == 1u);

    //  No level: said, and the box is back to what the cue has.
    cell->getCurrentTextEditor()->setText ("loud", false);
    panel.commitTyping();
    CHECK (written.size() == 1u);
    CHECK (said.size() == 1);
    REQUIRE (cell->isBeingEdited());
    CHECK (cell->getCurrentTextEditor()->getText() == "0");

    //  Let go of: nothing more.
    cell->hideEditor (true);
    CHECK (written.size() == 1u);
    CHECK (said.size() == 1);
}
